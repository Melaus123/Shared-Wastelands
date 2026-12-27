/* src/common/personrec.h - ONE PERSON'S RECORD AND THE SQUAD SHELL.
 *
 * A squad file (0x6BD220's bytes, a .platoon: a header of three ints - save version, the container's id counter, the record
 * count - then the records, the squad record 0x1E last) is cut into
 *   - one PERSON file per member: a one-person squad file in a FIXED FORM (PersonCut), so that a person whose data did not
 *     change gives the same bytes whatever squad or member position it was cut from;
 *   - one SHELL: the squad file with every member stripped (char count 0, the engine's own shape for a squad with nobody
 *     in it) plus the members' uid list in member order (ShellCut);
 * and assembled back into one squad file (Assemble) by the byte tools in ownrec.h (GdcStripChar / GdcAdder).
 * Also: a checksum of a fixed-form person, the codec of one record set (shell + changed persons + gone list), the
 * judges a store uses on shells (which shell owns a uid; a shell that drops a uid nobody else holds), the world
 * server's store of a set (the stored shell, a person's own file, the person index, what a game is sent), and a game's
 * side of a set (the cut it sends, the person it keeps, the set laid into its squad file).
 *
 * Pure: byte vectors in and out, no engine call, no disk, no clock, no global state. C++03 (VS2010 v100).
 *
 * Names: the engine names the records it writes "<n>-<rest>-INGAME" from a per-container counter (the header's second
 * int; 0x6C0800 resets the counter to 0 at a load and ends it at max(counter, header value), decomp_6c0800.txt:259-260 /
 * :1118-1122; in the store copies read the header equals the highest record number). A record's head also holds that
 * number as its third int. Both are renumbered together here.
 */
#ifndef SW_PERSONREC_H
#define SW_PERSONREC_H

#include <string>
#include <vector>
#include <map>
#include <set>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include "ownrec.h"
#include "uidkeep.h"

namespace personrec {

namespace gdc = ::coopown;

/* results: 0 = done; 1..11 = the strip / add tools' own refusal (gdc::StripWhyName names them) passed through */
const int kOk = 0;
const int kCutNoMember = 20;   /* no member of that index or uid (or the file lists no uids when asked by uid) */
const int kCutNotOne   = 21;   /* the cut did not leave exactly the one person (a self-check) */
const int kAsmWaiting  = 30;   /* a listed person has no bytes yet: keep the previous file */
const int kAsmDoubled  = 31;   /* a person listed twice, two person entries under one uid, or one person under two uids */
const int kAsmPersonBad = 32;  /* a person's bytes are not one person in the fixed layout */
const int kAsmShellBad = 33;   /* the shell is not a squad file with nobody in it */
const int kAsmAddRefused = 34; /* GdcAdder refused a person (*detail its code) */
const int kAsmNoUid    = 35;   /* the list holds a 0 (a member with no uid) */

inline const char* WhyName(int w)
{
    switch (w)
    {
    case kCutNoMember:   return "no-such-member";
    case kCutNotOne:     return "cut-selfcheck";
    case kAsmWaiting:    return "waiting";
    case kAsmDoubled:    return "person-doubled";
    case kAsmPersonBad:  return "person-bad";
    case kAsmShellBad:   return "shell-bad";
    case kAsmAddRefused: return "add-refused";
    case kAsmNoUid:      return "uid-missing";
    default:             return gdc::StripWhyName(w);
    }
}

/* the number of a container-made name ("<digits>-<rest>-INGAME", rest possibly empty); 0 = not such a name */
inline unsigned long long MadeNumber(const std::string& s)
{
    const size_t d = gdc::GdcLeadDigits(s);
    if (d == 0 || s.size() < d + 8 || s[d] != '-' || s.compare(s.size() - 7, 7, "-INGAME") != 0) return 0;
    unsigned long long v = 0;
    for (size_t i = 0; i < d; ++i) v = v * 10ULL + (unsigned long long)(s[i] - '0');
    return v;
}
inline std::string MadeName(unsigned long long k)
{
    char b[40];
    std::sprintf(b, "%llu--INGAME", k);
    return std::string(b);
}
/* the highest made-name number in a file: every record's own name and every entry's own name */
inline unsigned long long TopMade(const std::vector<gdc::GdcRecSpan>& rs)
{
    unsigned long long top = 0;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        const unsigned long long v = MadeNumber(rs[i].sid);
        if (v > top) top = v;
        for (size_t k = 0; k < rs[i].inst.size(); ++k)
        {
            const unsigned long long w = MadeNumber(rs[i].inst[k].name);
            if (w > top) top = w;
        }
    }
    return top;
}
inline int I32At(const char* p)
{
    const unsigned char* q = (const unsigned char*)p;
    return (int)((unsigned int)q[0] | ((unsigned int)q[1] << 8) | ((unsigned int)q[2] << 16) | ((unsigned int)q[3] << 24));
}
inline void SetI32At(char* p, int v)
{
    const unsigned int u = (unsigned int)v;
    p[0] = (char)(u & 0xFF); p[1] = (char)((u >> 8) & 0xFF); p[2] = (char)((u >> 16) & 0xFF); p[3] = (char)((u >> 24) & 0xFF);
}
/* the header's id counter (its second int); -1 = no header */
inline int HeaderCounter(const std::vector<char>& f) { return f.size() >= 12 ? I32At(&f[4]) : -1; }

/* one record copied with every name in `ren` replaced where it names a record or an entry (the record's own name, its
   reference lists' entries, its entries' own names, targets and states); the head's id int follows its own name when it
   held that name's number. Field keys and values are copied as they are. false = the span does not parse as one record. */
inline bool CopyRecRenamed(const char* data, const gdc::GdcRecSpan& s, const std::map<std::string, std::string>& ren, std::vector<char>* o)
{
    static const int kWidth[7] = { 1, 4, 4, 12, 16, 0, 0 };   /* as GdcSpans */
    gdc::GdcCur c; c.p = (const unsigned char*)data; c.n = s.to; c.at = s.from; c.bad = false;
    gdc::GdcCopyBytes(&c, 8, o);
    const int id = gdc::GdcI32(&c);
    if (c.bad) return false;
    int nid = id;
    std::map<std::string, std::string>::const_iterator f = ren.find(s.sid);
    if (f != ren.end() && id > 0 && (unsigned long long)id == MadeNumber(s.sid))
    {
        const unsigned long long v = MadeNumber(f->second);
        if (v > 0x7FFFFFFFULL) return false;
        nid = (int)v;
    }
    gdc::GdcPutI32(o, nid);
    gdc::GdcCopyName(&c, ren, false, o);   /* the record's label */
    gdc::GdcCopyName(&c, ren, true, o);    /* its own name */
    gdc::GdcCopyBytes(&c, 4, o);
    for (int m = 0; m < 7 && !c.bad; ++m)
    {
        const int cnt = gdc::GdcCopyCount(&c, 4, o);
        for (int e = 0; e < cnt && !c.bad; ++e)
        {
            gdc::GdcCopyName(&c, ren, false, o);
            if (kWidth[m] == 0) gdc::GdcCopyName(&c, ren, false, o);
            else gdc::GdcCopyBytes(&c, (size_t)kWidth[m], o);
        }
    }
    const int lists = gdc::GdcCopyCount(&c, 8, o);
    for (int l = 0; l < lists && !c.bad; ++l)
    {
        gdc::GdcCopyName(&c, ren, false, o);
        const int ne = gdc::GdcCopyCount(&c, 16, o);
        for (int e = 0; e < ne && !c.bad; ++e) { gdc::GdcCopyName(&c, ren, true, o); gdc::GdcCopyBytes(&c, 12, o); }
    }
    const int inst = gdc::GdcCopyCount(&c, 40, o);
    for (int i = 0; i < inst && !c.bad; ++i)
    {
        gdc::GdcCopyName(&c, ren, true, o);   /* the entry's own name */
        gdc::GdcCopyName(&c, ren, true, o);   /* its target */
        gdc::GdcCopyBytes(&c, 28, o);
        const int ns = gdc::GdcCopyCount(&c, 4, o);
        for (int k = 0; k < ns && !c.bad; ++k) gdc::GdcCopyName(&c, ren, true, o);
    }
    return !c.bad && c.at == s.to;
}

/* every container-made name of the file renamed "<k>--INGAME", k counting up from `first` in file order (each record's own
   name, then its entries' own names); every place naming one follows (CopyRecRenamed). The header's counter becomes the
   last k given (unchanged when nothing was renamed); *last = that k, 0 when nothing was renamed. false = not the verified
   layout. */
inline bool Renumber(const char* data, size_t n, unsigned long long first, std::vector<char>* out, unsigned long long* last)
{
    std::vector<gdc::GdcRecSpan> rs;
    size_t end = 0;
    if (!data || n < 12 || !gdc::GdcSpans(data, n, &end, &rs) || end != n || first == 0) return false;
    std::map<std::string, std::string> ren;
    unsigned long long k = first;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (MadeNumber(rs[i].sid) != 0 && ren.count(rs[i].sid) == 0) ren[rs[i].sid] = MadeName(k++);
        for (size_t j = 0; j < rs[i].inst.size(); ++j)
            if (MadeNumber(rs[i].inst[j].name) != 0 && ren.count(rs[i].inst[j].name) == 0) ren[rs[i].inst[j].name] = MadeName(k++);
    }
    if (k - 1 > 0x7FFFFFFFULL) return false;
    std::vector<char> o(data, data + 12);
    if (k != first) SetI32At(&o[4], (int)(k - 1));
    for (size_t i = 0; i < rs.size(); ++i) if (!CopyRecRenamed(data, rs[i], ren, &o)) return false;
    *last = k != first ? k - 1 : 0;   /* 0: no made name in the file */
    out->swap(o);
    return true;
}

/* the members' hands (GdcScan's id - T-1575 F2495: "S=<serial>;T=<type>;I=<index>", the full id; a hand written without its index
   "S=<serial>;T=<type>") in member order: the order of the squad record's entries */
inline int MemberHands(const char* data, size_t n, std::vector<std::string>* hands)
{
    return gdc::GdcMemberHands(data, n, hands);   /* T-1575 F2495 review fold 4: one member order for the split and the strip (ownrec.h) */
}
inline bool HandParts(const std::string& h, unsigned int* serial, unsigned int* type)
{
    int s = 0, t = 0, i = 0;
    bool hi = false;
    if (!gdc::HandIdParse(h, &s, &t, &i, &hi)) return false;   /* T-1575 F2495: the full id or the old one */
    *serial = (unsigned int)s; *type = (unsigned int)t;
    return true;
}
/* T-1575 F2495: a member's key from its hand id - an entry of K (serial, type, index) for a full id, an old entry (no index) for an id
   written without the index; uid 0. false = not a hand id */
inline bool HandKey(const std::string& h, uidkeep::Entry* k)
{
    int s = 0, t = 0, i = 0;
    bool hi = false;
    if (!gdc::HandIdParse(h, &s, &t, &i, &hi)) return false;
    *k = hi ? uidkeep::Keyed((unsigned int)s, (unsigned int)t, (unsigned int)i, 0) : uidkeep::Entry((unsigned int)s, (unsigned int)t, 0);
    return true;
}
/* T-1575 F2495: the members' keys in member order (HandKey); false = a hand is not a hand id */
inline bool MemberKeys(const std::vector<std::string>& hands, std::vector<uidkeep::Entry>* keys)
{
    keys->clear();
    for (size_t i = 0; i < hands.size(); ++i)
    {
        uidkeep::Entry k;
        if (!HandKey(hands[i], &k)) return false;
        keys->push_back(k);
    }
    return true;
}
/* the file's members' list (uidkeep), empty when it carries none or the text does not decode */
inline std::vector<uidkeep::Entry> ListedUids(const char* data, size_t n)
{
    std::vector<uidkeep::Entry> e;
    std::string text;
    if (gdc::RecordUidKeepOf(data, n, &text) != gdc::kRecUidKeepCarried || !uidkeep::Decode(text, &e)) e.clear();
    return e;
}

/* every record a squad record's entry k names, transitively (GdcStripChar's walk), by record index */
inline int TakeOf(const std::vector<gdc::GdcRecSpan>& rs, size_t sq, size_t k, std::set<size_t>* take)
{
    std::map<std::string, size_t> bySid;
    for (size_t i = 0; i < rs.size(); ++i) if (!rs[i].sid.empty()) bySid[rs[i].sid] = i;
    std::vector<size_t> todo;
    const std::vector<std::string>& names = rs[sq].inst[k].states;
    for (size_t j = 0; j < names.size(); ++j)
    {
        std::map<std::string, size_t>::const_iterator f = bySid.find(names[j]);
        if (f == bySid.end() || f->second == sq) return gdc::kStripShared;
        if (take->insert(f->second).second) todo.push_back(f->second);
    }
    while (!todo.empty())
    {
        const gdc::GdcRecSpan& g = rs[todo.back()];
        todo.pop_back();
        std::vector<std::string> refs = g.listRefs;
        for (size_t i = 0; i < g.inst.size(); ++i)
        {
            refs.push_back(g.inst[i].target);
            refs.insert(refs.end(), g.inst[i].states.begin(), g.inst[i].states.end());
        }
        for (size_t j = 0; j < refs.size(); ++j)
        {
            std::map<std::string, size_t>::const_iterator f = bySid.find(refs[j]);
            if (f == bySid.end()) continue;   /* a game-data name: not in this file */
            if (f->second == sq) return gdc::kStripShared;
            if (take->insert(f->second).second) todo.push_back(f->second);
        }
    }
    return gdc::kStripOk;
}

/* ONE MEMBER'S FIXED FORM from a parsed squad file (p, rs; sq its squad record, k his entry, take his own records): the header, his records
   in file order, a plain squad record holding his entry alone, every container-made name renumbered from 1 and the header's counter set
   to the last; kCutNotOne when it does not scan as the one character `who` */
inline int PersonFixedForm(const char* p, const std::vector<gdc::GdcRecSpan>& rs, size_t sq, size_t k, const std::set<size_t>& take,
                           const std::string& who, std::vector<char>* out)
{
    std::vector<char> mid(p, p + 8);
    gdc::GdcPutI32(&mid, (int)take.size() + 1);
    for (std::set<size_t>::const_iterator t = take.begin(); t != take.end(); ++t)
    {
        if (rs[*t].type == 0x1E) return kCutNotOne;
        mid.insert(mid.end(), p + rs[*t].from, p + rs[*t].to);
    }
    const gdc::GdcRecSpan& s = rs[sq];
    gdc::GdcPutI32(&mid, 0);
    gdc::GdcPutI32(&mid, 0x1E);
    gdc::GdcPutI32(&mid, I32At(p + s.from + 8));   /* its id int (renumbered with its name) */
    gdc::GdcPutI32(&mid, 1); mid.push_back('0');
    gdc::GdcPutI32(&mid, (int)s.sid.size()); mid.insert(mid.end(), s.sid.begin(), s.sid.end());
    gdc::GdcPutI32(&mid, 0);
    gdc::GdcPutI32(&mid, 0); gdc::GdcPutI32(&mid, 0);   /* no bool, no float field */
    gdc::GdcPutI32(&mid, 1);
    static const char kCount[] = "char count";
    gdc::GdcPutI32(&mid, (int)(sizeof(kCount) - 1)); mid.insert(mid.end(), kCount, kCount + sizeof(kCount) - 1);
    gdc::GdcPutI32(&mid, 1);
    for (int m = 0; m < 4; ++m) gdc::GdcPutI32(&mid, 0);   /* no vector, rotation, string, file field */
    gdc::GdcPutI32(&mid, 0);   /* no reference list */
    gdc::GdcPutI32(&mid, 1);
    mid.insert(mid.end(), p + s.inst[k].from, p + s.inst[k].to);
    std::vector<char> fixedForm;
    unsigned long long last = 0;
    if (!Renumber(&mid[0], mid.size(), 1, &fixedForm, &last)) return kCutNotOne;
    gdc::GdcScanOut so;
    if (!gdc::GdcScan(&fixedForm[0], fixedForm.size(), "cut", &so) || so.chars.size() != 1 || so.chars[0] != who) return kCutNotOne;
    out->swap(fixedForm);
    return kOk;
}
/* ONE PERSON IN THE FIXED FORM: every other member stripped (GdcStripChar, its refusals returned: kStripHandRef - a kept
   record holds a stripped member's hand, as when one carries the other; kStripShared - records shared between members),
   then a file of the person's own records (those his squad entry names, transitively, in file order) and a plain squad
   record (label "0", only "char count" = 1, his entry), every container-made name renumbered from 1 in file order and the
   header's counter set to the last. The squad record's other fields (money, anchor, settings, members' list) belong to the
   shell and are left out, so an unchanged person gives the same bytes from any squad and any position. Assemble takes only
   his records and his entry from it (GdcAdder), so the plain squad record never reaches a game. */
inline int PersonCutWho(const char* data, size_t n, const std::string& who, std::vector<char>* out)
{
    out->clear();
    std::vector<std::string> hands;
    const int mh = MemberHands(data, n, &hands);
    if (mh != gdc::kStripOk) return mh;
    int seen = 0;
    for (size_t i = 0; i < hands.size(); ++i) if (hands[i] == who) ++seen;
    if (seen != 1 || who.empty()) return kCutNoMember;
    std::vector<char> cur(data, data + n), next;
    for (size_t i = 0; i < hands.size(); ++i)
    {
        if (hands[i] == who) continue;
        next.clear();
        const int r = gdc::GdcStripChar(&cur[0], cur.size(), hands[i], &next, true);
        if (r != gdc::kStripOk) return r;
        cur.swap(next);
    }
    std::vector<gdc::GdcRecSpan> rs;
    size_t end = 0, sq = 0;
    if (!gdc::GdcSpans(&cur[0], cur.size(), &end, &rs) || end != cur.size() || gdc::GdcSquadLayout(rs, &sq) != gdc::kStripOk || rs[sq].inst.size() != 1) return kCutNotOne;
    std::set<size_t> take;
    const int tk = TakeOf(rs, sq, 0, &take);
    if (tk != gdc::kStripOk) return tk;
    return PersonFixedForm(&cur[0], rs, sq, 0, take, who, out);
}
/* by member position (the squad record's entry order, 0 first) */
inline int PersonCutAt(const char* data, size_t n, size_t index, std::vector<char>* out)
{
    out->clear();
    std::vector<std::string> hands;
    const int mh = MemberHands(data, n, &hands);
    if (mh != gdc::kStripOk) return mh;
    if (index >= hands.size()) return kCutNoMember;
    return PersonCutWho(data, n, hands[index], out);
}
/* by uid: the squad record's members' list gives the entry, the entry the member (T-1575 F2495: the member whose key the list matches
   to that entry - uidkeep::MatchMembers, rule 1: an entry of K its exact member; an old entry the one member of its serial + type, the first
   twin when there are twins; an old entry that names no member alone gives kCutNoMember) */
inline int PersonCutUid(const char* data, size_t n, unsigned int uid, std::vector<char>* out)
{
    out->clear();
    if (uid == 0) return kCutNoMember;
    const std::vector<uidkeep::Entry> e = ListedUids(data, n);
    if (!uidkeep::HasUid(e, uid)) return kCutNoMember;
    std::vector<std::string> hands;
    const int mh = MemberHands(data, n, &hands);
    if (mh != gdc::kStripOk) return mh;
    std::vector<uidkeep::Entry> keys;
    if (!MemberKeys(hands, &keys)) return kCutNoMember;
    const std::vector<uidkeep::Entry> m = uidkeep::MatchMembers(keys, e);
    size_t at = hands.size();
    for (size_t i = 0; i < m.size(); ++i)
        if (m[i].uid == uid) { if (at != hands.size()) return kCutNoMember; at = i; }   /* two members under one uid: none */
    if (at == hands.size()) return kCutNoMember;
    return PersonCutWho(data, n, hands[at], out);
}

/* THE SHELL: the squad file with every member stripped (GdcStripChar in member order, the members' list field kept as it
   is) - char count 0 and no entry, every other record and field unchanged - and the members in member order with the uid
   the list gives each (uid 0: not listed). A strip refusal is returned (*out untouched). */
struct Shell
{
    std::vector<char>            bytes;
    std::vector<uidkeep::Entry>  members;
};
inline int ShellCut(const char* data, size_t n, Shell* out)
{
    std::vector<std::string> hands;
    const int mh = MemberHands(data, n, &hands);
    if (mh != gdc::kStripOk) return mh;
    const std::vector<uidkeep::Entry> listed = ListedUids(data, n);
    Shell sh;
    std::vector<uidkeep::Entry> keys;   /* T-1575 F2495: each member by its key K, matched to the list by rule 1 (twins keep their own uids) */
    if (!MemberKeys(hands, &keys)) return gdc::kStripNoChar;
    sh.members = uidkeep::MatchMembers(keys, listed);
    std::vector<char> cur(data, data + n), next;
    for (size_t i = 0; i < hands.size(); ++i)
    {
        next.clear();
        const int r = gdc::GdcStripChar(&cur[0], cur.size(), hands[i], &next, true);
        if (r != gdc::kStripOk) return r;
        cur.swap(next);
    }
    std::vector<gdc::GdcRecSpan> rs;
    size_t end = 0, sq = 0;
    if (!gdc::GdcSpans(&cur[0], cur.size(), &end, &rs) || end != cur.size() || gdc::GdcSquadLayout(rs, &sq) != gdc::kStripOk || rs[sq].charCount != 0)
        return gdc::kStripCheck;
    sh.bytes.swap(cur);
    *out = sh;
    return kOk;
}

/* THE SHELL AND EVERY MEMBER'S PERSON FROM ONE PARSE (CutForSend). The file is parsed once (GdcSpans); each member's own records - those
   his squad entry names, transitively (TakeOf) - go into his fixed form (PersonFixedForm), every other record into the shell, whose squad
   record has char count 0 and no entry (the members' list field kept). The bytes are ShellCut's and PersonCutWho's. The return is what
   ShellCut refuses (its strips go in member order, so a member's records leave the file before a later member goes): kStripShared - two
   records under one name, a member's records reaching the squad record, a record outside the file, another character or another member's
   record, a record still in the file naming one of his; kStripHandRef - a record still in the file when he goes holding his hand;
   kStripNoChar / kStripNoInstance - his character twice, or not named by one entry; kStripCheck - the shell does not scan as the file less
   its members. *shell is untouched on a refusal. *personWhy = what the first member's own cut in member order refuses (a record of his, or
   his entry, naming a later member's record or holding his hand; a fixed form that is not him: kCutNotOne); *persons then empty, else his
   fixed form per member in member order. */
inline int CutAll(const char* data, size_t n, Shell* shell, std::vector<std::vector<char> >* persons, int* personWhy)
{
    persons->clear(); *personWhy = kOk;
    std::vector<gdc::GdcRecSpan> rs;
    size_t end = 0, sq = 0;
    if (!data || !gdc::GdcSpans(data, n, &end, &rs)) return gdc::kStripParse;
    if (end != n) return gdc::kStripLayout;
    const int lay = gdc::GdcSquadLayout(rs, &sq);
    if (lay != gdc::kStripOk) return lay;
    const gdc::GdcRecSpan& s = rs[sq];
    std::map<std::string, size_t> bySid;
    bool twice = false;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (rs[i].sid.empty()) continue;
        if (bySid.count(rs[i].sid) != 0) twice = true;
        bySid[rs[i].sid] = i;
    }
    std::vector<std::string> hands;   /* the members in entry order, each entry's one character (MemberHands) */
    std::vector<size_t> mains;
    for (size_t k = 0; k < s.inst.size(); ++k)
    {
        size_t m = rs.size();
        for (size_t j = 0; j < s.inst[k].states.size(); ++j)
        {
            const std::map<std::string, size_t>::const_iterator f = bySid.find(s.inst[k].states[j]);
            if (f == bySid.end() || rs[f->second].type != 0x24) continue;
            if (m != rs.size()) return gdc::kStripShared;   /* two characters under one entry */
            m = f->second;
            if (rs[m].hand.empty()) return gdc::kStripNoChar;
        }
        if (m == rs.size()) return gdc::kStripNoInstance;
        hands.push_back(rs[m].hand);
        mains.push_back(m);
    }
    const std::vector<uidkeep::Entry> listed = ListedUids(data, n);
    Shell sh;
    std::vector<uidkeep::Entry> keys;   /* T-1575 F2495: each member by its key K, matched to the list by rule 1 (twins keep their own uids) */
    if (!MemberKeys(hands, &keys)) return gdc::kStripNoChar;
    sh.members = uidkeep::MatchMembers(keys, listed);
    if (hands.empty())
    {   /* nobody in it: the file is its own shell */
        if (s.charCount != 0) return gdc::kStripCheck;
        sh.bytes.assign(data, data + n);
        *shell = sh;
        return kOk;
    }
    if (twice) return gdc::kStripShared;
    std::map<std::string, int> named, byHand;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (rs[i].type == 0x24) ++byHand[rs[i].hand];
        for (size_t k = 0; k < rs[i].inst.size(); ++k)
            for (size_t j = 0; j < rs[i].inst[k].states.size(); ++j) ++named[rs[i].inst[k].states[j]];
    }
    std::vector<int> owner(rs.size(), -1);   /* the member whose own records hold record i; -1 none */
    std::vector<std::set<size_t> > takes(hands.size());
    std::map<std::string, size_t> memberOf;
    for (size_t m = 0; m < hands.size(); ++m)
    {
        memberOf[hands[m]] = m;
        if (byHand[hands[m]] != 1) return gdc::kStripNoChar;   /* the same person twice in one file (T-1575 F2495: the full id - serial, type and index - twice; twins of one serial differ by index) */
        if (named[rs[mains[m]].sid] != 1) return gdc::kStripNoInstance;
        const int tk = TakeOf(rs, sq, m, &takes[m]);
        if (tk != gdc::kStripOk) return tk;
        for (std::set<size_t>::const_iterator t = takes[m].begin(); t != takes[m].end(); ++t)
        {
            if (rs[*t].type == 0x24 && *t != mains[m]) return gdc::kStripShared;   /* another character would go with him */
            if (owner[*t] >= 0) return gdc::kStripShared;   /* a record two members' entries reach */
            owner[*t] = (int)m;
        }
    }
    /* a reference across members: refused by the shell cut when the record that holds it is still in the file as the other member goes
       (no member's, or a later member's), else by the holder's own cut (it strips every other member) */
    size_t cutAt = hands.size();
    int cutWhy = kOk;
    for (size_t i = 0; i < rs.size(); ++i)
    {
        for (size_t h = 0; h < rs[i].handIds.size(); ++h)
        {
            const std::map<std::string, size_t>::const_iterator b = memberOf.find(rs[i].handIds[h]);
            if (b == memberOf.end() || owner[i] == (int)b->second) continue;
            if (owner[i] < 0 || owner[i] > (int)b->second) return gdc::kStripHandRef;
            if ((size_t)owner[i] < cutAt) { cutAt = (size_t)owner[i]; cutWhy = gdc::kStripHandRef; }
        }
        for (size_t k = 0; k <= rs[i].inst.size(); ++k)
        {
            std::vector<std::string> refs;
            int from = owner[i];
            if (k == rs[i].inst.size()) refs = rs[i].listRefs;
            else
            {
                refs.push_back(rs[i].inst[k].target);
                refs.insert(refs.end(), rs[i].inst[k].states.begin(), rs[i].inst[k].states.end());
                if (i == sq) from = (int)k;   /* the squad record's entry k is member k's */
            }
            for (size_t j = 0; j < refs.size(); ++j)
            {
                const std::map<std::string, size_t>::const_iterator f = bySid.find(refs[j]);
                if (f == bySid.end() || owner[f->second] < 0 || owner[f->second] == from) continue;
                if (from < 0 || from > owner[f->second]) return gdc::kStripShared;
                if ((size_t)from < cutAt) { cutAt = (size_t)from; cutWhy = gdc::kStripShared; }
            }
        }
    }
    size_t taken = 0;
    for (size_t i = 0; i < rs.size(); ++i) if (owner[i] >= 0) ++taken;
    std::vector<char> o(data, data + 8);
    gdc::GdcPutI32(&o, (int)(rs.size() - taken));
    for (size_t i = 0; i < rs.size(); ++i)
    {
        if (owner[i] >= 0) continue;
        const gdc::GdcRecSpan& g = rs[i];
        if (i != sq) { o.insert(o.end(), data + g.from, data + g.to); continue; }
        o.insert(o.end(), data + g.from, data + g.charCountAt);
        gdc::GdcPutI32(&o, 0);
        o.insert(o.end(), data + g.charCountAt + 4, data + g.instCountAt);
        gdc::GdcPutI32(&o, 0);
    }
    /* the shell must scan as the file less its members (GdcStripChar's check, once) and be a squad file with nobody in it */
    gdc::GdcScanOut before, after;
    if (!gdc::GdcScan(data, n, "strip", &before) || !gdc::GdcScan(&o[0], o.size(), "strip", &after) || after.chars.size() + hands.size() != before.chars.size())
        return gdc::kStripCheck;
    std::multiset<std::string> going(hands.begin(), hands.end());
    std::vector<std::string> want, got;
    for (size_t j = 0; j < before.chars.size(); ++j)
    {
        const std::multiset<std::string>::iterator g = going.find(before.chars[j]);
        if (g != going.end()) { going.erase(g); continue; }
        if (before.chars[j].empty() || before.chars[j][0] != '?') want.push_back(before.chars[j]);
    }
    for (size_t j = 0; j < after.chars.size(); ++j)
    {
        if (memberOf.count(after.chars[j]) != 0) return gdc::kStripCheck;
        if (after.chars[j].empty() || after.chars[j][0] != '?') got.push_back(after.chars[j]);
    }
    if (!going.empty() || want != got) return gdc::kStripCheck;
    std::vector<gdc::GdcRecSpan> os;
    size_t oend = 0, osq = 0;
    if (!gdc::GdcSpans(&o[0], o.size(), &oend, &os) || oend != o.size() || gdc::GdcSquadLayout(os, &osq) != gdc::kStripOk || os[osq].charCount != 0)
        return gdc::kStripCheck;
    std::vector<std::vector<char> > ps(hands.size());
    for (size_t m = 0; m < hands.size(); ++m)
    {
        const int r = m == cutAt ? cutWhy : PersonFixedForm(data, rs, sq, m, takes[m], hands[m], &ps[m]);
        if (r != kOk) { *personWhy = r; ps.clear(); break; }
    }
    sh.bytes.swap(o);
    *shell = sh;
    persons->swap(ps);
    return kOk;
}

/* 1 = f is a whole squad file with nobody in it (char count 0): a shell */
inline int EmptySquadFile(const std::vector<char>& f)
{
    if (f.size() < 12) return 0;
    std::vector<gdc::GdcRecSpan> rs;
    size_t end = 0, sq = 0;
    return gdc::GdcSpans(&f[0], f.size(), &end, &rs) && end == f.size() && gdc::GdcSquadLayout(rs, &sq) == gdc::kStripOk && rs[sq].charCount == 0 ? 1 : 0;
}

/* one person's stored part: its uid, when it was written, its fixed-form bytes (empty = not here yet) */
struct SetPerson
{
    unsigned int      uid;
    long long         writtenAt;
    std::vector<char> bytes;
    SetPerson() : uid(0), writtenAt(0) {}
};

/* ONE SQUAD FILE FROM A SHELL AND ITS PERSONS, in one pass (gdc::GdcAdder: the shell is read once, however many people the squad has): each
   uid of `order` (the shell's list, the leader first) has its person's bytes added in that order, each person's made names first
   renumbered above every made name already in the file so that no name clashes and none is renamed inside the add; the header's counter is then raised to the highest
   made name when it is below it (the engine keeps max(counter, header) at a load). Refused, *out empty: a uid listed twice,
   two entries under one uid or one person under two uids (kAsmDoubled, *which the uid); a listed uid with no bytes
   (kAsmWaiting, *which the first such uid in list order - the caller keeps the previous file); a 0 uid (kAsmNoUid); a shell
   that is not an empty squad file (kAsmShellBad); a person's bytes not one person (kAsmPersonBad); an add refused
   (kAsmAddRefused, *detail its code). *newest = the newest writtenAt of the persons used. */
/* what one Assemble read (a test's count): whole squad files, and every byte of them and of the people */
struct AsmWork
{
    unsigned int       fileReads;
    unsigned long long bytesRead;
    AsmWork() : fileReads(0), bytesRead(0) {}
};
/* the same work in parts, so that a big squad can be put together over several frames: Begin, AddNext for each person while More, Finish.
   shell, order and persons stay where they are, unchanged, until Finish. Each part answers kOk or why the squad file cannot be made
   (which, detail) */
struct AsmRun
{
    const std::vector<unsigned int>* order;
    const std::vector<SetPerson>*    persons;
    std::vector<size_t>              at;       /* order's entry i is persons[at[i]] */
    gdc::GdcAdder                    frame;    /* the shell read once, everybody added to it, and written once in Finish */
    unsigned long long               top;
    long long                        late;     /* the newest writtenAt of the persons added */
    size_t                           next;
    unsigned int                     which;
    int                              detail;
    AsmRun() : order(0), persons(0), top(0), late(0), next(0), which(0), detail(0) {}
    int Begin(const std::vector<char>& shell, const std::vector<unsigned int>& o, const std::vector<SetPerson>& ps, AsmWork* work = 0)
    {
        order = &o; persons = &ps; top = 0; late = 0; next = 0; which = 0; detail = 0;
        std::set<unsigned int> seen;
        for (size_t i = 0; i < o.size(); ++i)
        {
            if (o[i] == 0) return kAsmNoUid;
            if (!seen.insert(o[i]).second) { which = o[i]; return kAsmDoubled; }
        }
        at.assign(o.size(), ps.size());
        for (size_t i = 0; i < o.size(); ++i)
            for (size_t j = 0; j < ps.size(); ++j)
            {
                if (ps[j].uid != o[i]) continue;
                if (at[i] != ps.size()) { which = o[i]; return kAsmDoubled; }
                at[i] = j;
            }
        for (size_t i = 0; i < o.size(); ++i)
            if (at[i] == ps.size() || ps[at[i]].bytes.empty()) { which = o[i]; return kAsmWaiting; }
        if (shell.size() < 12) return kAsmShellBad;
        frame.Begin(&shell[0], shell.size());
        if (work != 0) { ++work->fileReads; work->bytesRead += shell.size(); }
        if (!frame.parsed || frame.end != shell.size() || frame.lay != gdc::kStripOk || frame.ds[frame.dAt].charCount != 0) return kAsmShellBad;   /* EmptySquadFile's rule */
        top = TopMade(frame.ds);
        return kOk;
    }
    bool More() const { return order != 0 && next < order->size(); }
    int AddNext(AsmWork* work = 0)
    {
        const unsigned int uid = (*order)[next];
        const SetPerson& p = (*persons)[at[next]];
        if (next == 0 || p.writtenAt > late) late = p.writtenAt;
        gdc::GdcScanOut so;
        if (!gdc::GdcScan(&p.bytes[0], p.bytes.size(), "asm", &so) || so.chars.size() != 1 || so.chars[0].empty() || so.chars[0][0] == '?')
        { which = uid; return kAsmPersonBad; }
        unsigned long long last = 0;
        std::vector<char> ren;
        if (!Renumber(&p.bytes[0], p.bytes.size(), top + 1, &ren, &last)) { which = uid; return kAsmPersonBad; }
        if (last > top) top = last;
        const int r = frame.Add(&ren[0], ren.size(), so.chars[0]);
        if (work != 0) work->bytesRead += 2 * p.bytes.size() + ren.size();   /* the scan, the renumbering, the add */
        if (r == gdc::kAddPresent) { which = uid; return kAsmDoubled; }
        if (r != gdc::kStripOk) { which = uid; detail = r; return kAsmAddRefused; }
        ++next;
        return kOk;
    }
    int Finish(std::vector<char>* out, AsmWork* work = 0)
    {
        if (top > 0x7FFFFFFFULL) return kAsmShellBad;
        std::vector<char> cur;
        frame.Write(&cur);
        /* the file the engine loads is read back once: it must hold exactly the people of the list */
        gdc::GdcScanOut made;
        if (work != 0) { ++work->fileReads; work->bytesRead += cur.size(); }
        if (!gdc::GdcScan(&cur[0], cur.size(), "asm", &made) || made.chars.size() != order->size())
        { if (!order->empty()) which = order->back(); detail = gdc::kStripCheck; return kAsmAddRefused; }
        if ((long long)HeaderCounter(cur) < (long long)top) SetI32At(&cur[4], (int)top);
        out->swap(cur);
        return kOk;
    }
};
inline int Assemble(const std::vector<char>& shell, const std::vector<unsigned int>& order, const std::vector<SetPerson>& persons,
                    std::vector<char>* out, unsigned int* which = 0, int* detail = 0, long long* newest = 0, AsmWork* work = 0)
{
    out->clear();
    AsmRun a;
    int r = a.Begin(shell, order, persons, work);
    while (r == kOk && a.More()) r = a.AddNext(work);
    if (r == kOk) r = a.Finish(out, work);
    if (which != 0) *which = a.which;
    if (detail != 0) *detail = a.detail;
    if (r == kOk && newest != 0) *newest = a.late;
    return r;
}

/* a fixed-form person's checksum: FNV-1a 64 over its bytes */
inline unsigned long long Fnv1a64(const char* p, size_t n)
{
    unsigned long long h = 14695981039346656037ULL;
    for (size_t i = 0; i < n; ++i) { h ^= (unsigned long long)(unsigned char)p[i]; h *= 1099511628211ULL; }
    return h;
}
inline unsigned long long PersonSum(const std::vector<char>& b) { return Fnv1a64(b.empty() ? "" : &b[0], b.size()); }

/* ONE RECORD SET: the shell's bytes, its uid list in member order, the persons sent with it and the uids
   gone (dead or left for good). Bytes: version byte; u32 shell length + shell; u32 uid count + u32 each; u32 person count
   + each {u32 uid, i64 writtenAt, u32 length + bytes}; u32 gone count + u32 each; nothing after. Little-endian. */
const unsigned char kSetVersion = 1;
const unsigned int kSetMaxUids = uidkeep::kMaxEntries;
const unsigned int kSetMaxBytes = 64u * 1024u * 1024u;   /* one shell or one person: far above any squad file */
struct RecordSet
{
    std::vector<char>          shell;
    std::vector<unsigned int>  shellUids;
    std::vector<SetPerson>     persons;
    std::vector<unsigned int>  gone;
};
/* T-1629 (F2634) lay fix: THE TEMPLATE A SET'S LAY JUDGES LISTED PERSON x BY - the record being laid, not the squad file it replaces (a
   person new to that file has no template there, and 'not read' keeps the handle-only match: the false match the gate refuses survived
   and the listed person was left out as alive elsewhere). In order: x's person as the set carries him (his part under x.uid - the squad
   instance naming his record, whose target is his template: gdc::GdcCharTemplates, gdc::EntryTemplateIn); else keptBytes, the part of
   him this game keeps (the one LaySet lays when the set carries none; 0 none); else oldFile, the template the squad file here stored
   before the lay ("" not read). *from: 1 the arriving set, 2 the kept part, 3 the old file, 0 none - "" then, and the handle alone
   decides (uidkeep::ListedOther). The compare itself stays uidkeep::TemplateSame / ListedOther, one rule for every road */
inline std::string LayEntryTemplate(const RecordSet& s, const uidkeep::Entry& x, const std::vector<char>* keptBytes, const std::string& oldFile, int* from)
{
    *from = 0;
    std::map<std::string, std::string> byHand;
    for (size_t i = 0; x.uid != 0 && i < s.persons.size(); ++i)
    {
        const SetPerson& p = s.persons[i];
        if (p.uid != x.uid || p.bytes.empty() || !gdc::GdcCharTemplates(&p.bytes[0], p.bytes.size(), &byHand)) continue;
        const std::string t = gdc::EntryTemplateIn(byHand, x);
        if (!t.empty()) { *from = 1; return t; }
    }
    if (keptBytes != 0 && !keptBytes->empty() && gdc::GdcCharTemplates(&(*keptBytes)[0], keptBytes->size(), &byHand))
    {
        const std::string t = gdc::EntryTemplateIn(byHand, x);
        if (!t.empty()) { *from = 2; return t; }
    }
    if (!oldFile.empty()) *from = 3;
    return oldFile;
}
inline void PutU32(std::vector<char>* o, unsigned int v) { gdc::GdcPutI32(o, (int)v); }
inline void PutBytes(std::vector<char>* o, const std::vector<char>& b) { PutU32(o, (unsigned int)b.size()); o->insert(o->end(), b.begin(), b.end()); }
/* false = a count or a length past its cap (nothing written) */
inline bool EncodeSet(const RecordSet& s, std::vector<char>* out)
{
    out->clear();
    if (s.shell.size() > kSetMaxBytes || s.shellUids.size() > kSetMaxUids || s.persons.size() > kSetMaxUids || s.gone.size() > kSetMaxUids) return false;
    for (size_t i = 0; i < s.persons.size(); ++i) if (s.persons[i].bytes.size() > kSetMaxBytes) return false;
    std::vector<char> o;
    o.push_back((char)kSetVersion);
    PutBytes(&o, s.shell);
    PutU32(&o, (unsigned int)s.shellUids.size());
    for (size_t i = 0; i < s.shellUids.size(); ++i) PutU32(&o, s.shellUids[i]);
    PutU32(&o, (unsigned int)s.persons.size());
    for (size_t i = 0; i < s.persons.size(); ++i)
    {
        PutU32(&o, s.persons[i].uid);
        const unsigned long long w = (unsigned long long)s.persons[i].writtenAt;
        PutU32(&o, (unsigned int)(w & 0xFFFFFFFFULL));
        PutU32(&o, (unsigned int)(w >> 32));
        PutBytes(&o, s.persons[i].bytes);
    }
    PutU32(&o, (unsigned int)s.gone.size());
    for (size_t i = 0; i < s.gone.size(); ++i) PutU32(&o, s.gone[i]);
    out->swap(o);
    return true;
}
struct SetCur
{
    const unsigned char* p;
    size_t n, at;
    bool bad;
    unsigned int U32()
    {
        if (bad || n - at < 4) { bad = true; return 0; }
        const unsigned char* q = p + at;
        at += 4;
        return (unsigned int)q[0] | ((unsigned int)q[1] << 8) | ((unsigned int)q[2] << 16) | ((unsigned int)q[3] << 24);
    }
    /* a count of entries at least minEach bytes each that the rest could hold, at most cap */
    unsigned int Count(size_t minEach, unsigned int cap)
    {
        const unsigned int k = U32();
        if (bad || k > cap || (size_t)k > (n - at) / minEach) { bad = true; return 0; }
        return k;
    }
    void Bytes(std::vector<char>* b)
    {
        const unsigned int len = U32();
        if (bad || len > kSetMaxBytes || (size_t)len > n - at) { bad = true; return; }
        b->assign((const char*)p + at, (const char*)p + at + len);
        at += len;
    }
};
/* false = not one whole set of this version (a short or long input, a count or length past the bytes or its cap) */
inline bool DecodeSet(const char* data, size_t n, RecordSet* out)
{
    *out = RecordSet();
    if (!data || n < 1 || (unsigned char)data[0] != kSetVersion) return false;
    SetCur c;
    c.p = (const unsigned char*)data; c.n = n; c.at = 1; c.bad = false;
    RecordSet s;
    c.Bytes(&s.shell);
    const unsigned int nu = c.Count(4, kSetMaxUids);
    for (unsigned int i = 0; i < nu && !c.bad; ++i) s.shellUids.push_back(c.U32());
    const unsigned int np = c.Count(16, kSetMaxUids);
    for (unsigned int i = 0; i < np && !c.bad; ++i)
    {
        SetPerson p;
        p.uid = c.U32();
        const unsigned long long lo = c.U32(), hi = c.U32();
        p.writtenAt = (long long)(lo | (hi << 32));
        c.Bytes(&p.bytes);
        s.persons.push_back(p);
    }
    const unsigned int ng = c.Count(4, kSetMaxUids);
    for (unsigned int i = 0; i < ng && !c.bad; ++i) s.gone.push_back(c.U32());
    if (c.bad || c.at != n) return false;
    *out = s;
    return true;
}
/* T-1629 (F2634) sibling 'else': THE TEMPLATES A COPY OF A SQUAD'S RECORD STORES FOR ITS LIST ENTRIES - the copy the list itself was read
   from (store.cpp keeps a copy from the world server when the list held here does not read: g_ukFetched), so a list entry is never
   judged by a template from another copy. data / n the copy's bytes (isSet: a set - each entry's person as LayEntryTemplate reads him,
   the shell last; else a whole squad file); e the list read from those bytes. *out: EntryHandId(entry) -> its template (an entry whose
   template does not read is left out - "" to the reader). false = the bytes do not read */
inline bool CopyEntryTemplates(const char* data, size_t n, int isSet, const std::vector<uidkeep::Entry>& e, std::map<std::string, std::string>* out)
{
    out->clear();
    if (data == 0 || n == 0) return false;
    std::map<std::string, std::string> all;
    if (isSet != 0)
    {
        RecordSet s;
        if (!DecodeSet(data, n, &s)) return false;
        if (!s.shell.empty()) (void)gdc::GdcCharTemplates(&s.shell[0], s.shell.size(), &all);
        for (size_t i = 0; i < e.size(); ++i)
        {
            int from = 0;
            const std::string t = LayEntryTemplate(s, e[i], 0, gdc::EntryTemplateIn(all, e[i]), &from);
            if (!t.empty()) (*out)[gdc::EntryHandId(e[i])] = t;
        }
        return true;
    }
    if (!gdc::GdcCharTemplates(data, n, &all)) return false;
    for (size_t i = 0; i < e.size(); ++i)
    {
        const std::string t = gdc::EntryTemplateIn(all, e[i]);
        if (!t.empty()) (*out)[gdc::EntryHandId(e[i])] = t;
    }
    return true;
}
/* T-1552g fold (F2534 review, world-server protocol 205): SET_GONE (kMsgSetGone) up - a game that does not write squad `id` saw one of
   its listed people die, leave by a hire or a recruit, or be deleted by the engine: {u32 id length + id | u32 uid | u32 why}. The world
   server drops him from the squad's stored list (personrec.h SetKeep goneElse) - his squad's writer may never see it. */
const unsigned int kMsgSetGone = 110u;
enum { kSetGoneDeath = 1, kSetGoneLeft = 2, kSetGoneDeleted = 3, kSetGoneWhys = 4 };
const size_t kSetGoneIdMax = 255;
inline std::vector<char> EncodeSetGone(const std::string& id, unsigned int uid, unsigned int why)
{
    std::vector<char> b;
    PutU32(&b, (unsigned int)id.size()); b.insert(b.end(), id.begin(), id.end());
    PutU32(&b, uid); PutU32(&b, why);
    return b;
}
/* 1 = one whole SET_GONE (an id of 1 - kSetGoneIdMax bytes, a uid, a known why); 0 = malformed */
inline int DecodeSetGone(const std::vector<char>& b, std::string* id, unsigned int* uid, unsigned int* why)
{
    SetCur c;
    c.p = b.empty() ? 0 : (const unsigned char*)&b[0]; c.n = b.size(); c.at = 0; c.bad = b.empty();
    std::vector<char> s;
    c.Bytes(&s);
    *uid = c.U32(); *why = c.U32();
    if (c.bad || c.at != c.n || s.empty() || s.size() > kSetGoneIdMax || *uid == 0 || *why == 0 || *why >= (unsigned int)kSetGoneWhys) return 0;
    id->assign(s.begin(), s.end());
    return 1;
}
/* T-1552g fold (F2534 re-check M2): WHO SENDS A SET_GONE - never the squad's writer (its own set's gone list carries him), and a death
   only from the game that runs the person: a copy of another game's person that dies here is that game's to report. 1 = send. */
inline int SetGoneSends(int writesSquad, unsigned int why, int runsPerson)
{
    if (writesSquad != 0) return 0;
    if (why == (unsigned int)kSetGoneDeath && runsPerson == 0) return 0;
    return 1;
}
/* A PERSON ANOTHER GAME RUNS IS NOT GONE. Only a death or a departure (a hire, a recruit) ends a listing: a person this game's engine
   deleted here (kSetGoneDeleted) whom another game runs is alive in the squad there. 1 = off the gone list, he stays on the squad's list;
   0 = the reason stands. Listed he is like any listed person with no body here: his runner's word (a SET_GONE for a death, a hire or a
   delete there) takes him off the world server's list, and with no such word the squad's next build from its record makes him. */
inline int GoneStaysListed(unsigned int why, int runsElsewhere) { return (why == (unsigned int)kSetGoneDeleted && runsElsewhere != 0) ? 1 : 0; }
/* a person of a squad awake here whom the engine deleted ("wandered out of zone"): the other games hear his UNLOAD, and one that has him
   from its own save takes him over, at once or as its last resort, or puts him to sleep, which it tells nobody. All of that ends within
   twinsleep.h kBoundSec of the UNLOAD: his gone reason waits longer than that and only then goes on the squad's gone list, so no write in
   between leaves him out. Taken over by then: he stays listed. A body of him here at the end (he came back): the same. ageMs: the wait
   so far (GoneWanderAge). othersHere 0: no other game is in the world, nobody can take him - no wait. */
const unsigned int kGoneWanderMs = 80000u;
const unsigned int kGoneWanderAloneMs = 10000u;   /* this game alone in the world this long: nobody takes him (games come back one by one after an outage) */
/* the wait after another look, sinceMs after the last one: it stands still while the world server's link is down, as no answer can come.
   A look counts for 5 s at most (a frozen or loading game): the store's tick comes every 118 frames, 4 to 6 s at 30 to 20 frames a second */
inline unsigned int GoneWanderAge(unsigned int ageMs, unsigned int sinceMs, int linkUp) { return linkUp != 0 ? ageMs + (sinceMs < 5000u ? sinceMs : 5000u) : ageMs; }
enum { kGoneWanderWait = 0, kGoneWanderRunElsewhere = 1, kGoneWanderBack = 2, kGoneWanderGone = 3 };
inline int GoneWanderStep(unsigned int ageMs, int runsElsewhere, int bodyHere, int othersHere)
{
    if (runsElsewhere != 0) return kGoneWanderRunElsewhere;
    if (ageMs < kGoneWanderMs && othersHere != 0) return kGoneWanderWait;
    return bodyHere != 0 ? kGoneWanderBack : kGoneWanderGone;
}
/* T-1552g fold (F2534 re-check M1): THE SET_GONES A GAME TOLD, sent again at each relink - a reliable send queued when the link fell is
   lost with it. `told`: squad id -> uid -> why, each SET_GONE that passed SetGoneSends, at most kSetMaxUids a squad (SetGoneToldAdd: 1 =
   noted). SetGoneAgainPick: each told row of a squad not in `writesNow` into *again (squad order, then uid order); a squad this game
   writes now leaves the book (its own set's gone list carries him). */
struct SetGoneAgain
{
    std::string id;
    unsigned int uid, why;
    SetGoneAgain() : uid(0), why(0) {}
};
typedef std::map<std::string, std::map<unsigned int, unsigned int> > SetGoneTold;
inline int SetGoneToldAdd(SetGoneTold* told, const std::string& id, unsigned int uid, unsigned int why)
{
    if (id.empty() || uid == 0) return 0;
    std::map<unsigned int, unsigned int>& m = (*told)[id];
    if (m.count(uid) == 0 && m.size() >= (size_t)kSetMaxUids) return 0;
    m[uid] = why;
    return 1;
}
inline void SetGoneAgainPick(SetGoneTold* told, const std::set<std::string>& writesNow, std::vector<SetGoneAgain>* again)
{
    again->clear();
    for (SetGoneTold::iterator it = told->begin(); it != told->end(); )
    {
        if (writesNow.count(it->first) != 0 || it->second.empty()) { told->erase(it++); continue; }
        for (std::map<unsigned int, unsigned int>::const_iterator u = it->second.begin(); u != it->second.end(); ++u)
        {
            SetGoneAgain a;
            a.id = it->first; a.uid = u->first; a.why = u->second;
            again->push_back(a);
        }
        ++it;
    }
}
/* T-1429 (T3671, F2616): A SQUAD WRITTEN WHOLE TELLS THE WORLD SERVER WHO LEFT IT (store.cpp SetGoneWholeMark / SetGoneWholeEcho). A
   whole squad write carries no gone list (CutForSend answers whole before it reads one). So when this game - the squad's writer, running
   it - sends the squad WHOLE, each person on the squad's gone list (store.cpp g_setGone) that the whole file's members' list does not name
   and who has no body in this game is marked with that write's stamp; nothing is sent then. Only when the world server's RECORD_SEQ
   confirm of that very write comes (it stored this game's write - a write it refuses gets a SQUAD_WRITER refusal, never a confirm) does
   one SET_GONE go for each marked person, with the reason kept when he was noted, and he leaves the gone list then. A person whose
   SET_GONE could not go stays on the list for the next whole write's confirm. WholeGoneBook: squad id -> uid -> his kept reason and the
   stamps of the whole writes that left him out and wait for their confirm (the newest kWholeGoneWaitMax). WholeGoneKeepWhy: a death
   replaces any reason, otherwise the first reason noted stays (1 = kept; 0 = no squad, no uid or not a known reason). */
const size_t kWholeGoneWaitMax = 8;
struct WholeGoneRow
{
    unsigned int why;
    std::vector<long long> waits;
    WholeGoneRow() : why(0) {}
};
typedef std::map<std::string, std::map<unsigned int, WholeGoneRow> > WholeGoneBook;
inline int WholeGoneKeepWhy(WholeGoneBook* book, const std::string& id, unsigned int uid, unsigned int why)
{
    if (book == 0 || id.empty() || uid == 0 || why == 0 || why >= (unsigned int)kSetGoneWhys) return 0;
    WholeGoneRow& r = (*book)[id][uid];
    if (r.why == 0 || why == (unsigned int)kSetGoneDeath) r.why = why;
    return 1;
}
/* the reason kept for uid of squad id; none kept: a leave */
inline unsigned int WholeGoneWhyOf(const WholeGoneBook& book, const std::string& id, unsigned int uid)
{
    const WholeGoneBook::const_iterator b = book.find(id);
    if (b == book.end()) return (unsigned int)kSetGoneLeft;
    const std::map<unsigned int, WholeGoneRow>::const_iterator r = b->second.find(uid);
    return (r == b->second.end() || r->second.why == 0) ? (unsigned int)kSetGoneLeft : r->second.why;
}
/* 1 = uid of squad id waits for the confirm of the whole write stamped `stamp` */
inline int WholeGoneWaitsFor(const WholeGoneBook& book, const std::string& id, unsigned int uid, long long stamp)
{
    const WholeGoneBook::const_iterator b = book.find(id);
    if (b == book.end()) return 0;
    const std::map<unsigned int, WholeGoneRow>::const_iterator r = b->second.find(uid);
    if (r == b->second.end()) return 0;
    for (size_t i = 0; i < r->second.waits.size(); ++i) if (r->second.waits[i] == stamp) return 1;
    return 0;
}
/* 1 = this road marks and, at the confirm, sends: the squad's record went WHOLE (sentWhole), this game writes the squad (writes: the hire
   road's writer test, uidkeep::LeftWriter) and its copy is bound here (runsHere). SetGoneSends' writer refusal is not asked on this road
   alone: the writer's whole write carries no gone list. */
inline int WholeGoneSends(int sentWhole, int writes, int runsHere)
{
    return (sentWhole != 0 && writes != 0 && runsHere != 0) ? 1 : 0;
}
/* the people a whole write of squad id leaves out: each uid on its gone list (`noted`) that the file's members' list does not name and
   that is not in `bodyHere`, with his kept reason, in uid order. 1 = the list read (*out filled, maybe empty); 0 = the file carries no
   members' list that reads - nobody is picked (a list that does not read cannot say who left). */
inline int WholeGonePick(const std::set<unsigned int>& noted, const WholeGoneBook& book, const std::string& id, const char* data, size_t n,
                         const std::set<unsigned int>& bodyHere, std::vector<SetGoneAgain>* out)
{
    out->clear();
    std::string text;
    std::vector<uidkeep::Entry> e;
    if (data == 0 || n == 0 || gdc::RecordUidKeepOf(data, n, &text) != gdc::kRecUidKeepCarried || !uidkeep::Decode(text, &e)) return 0;
    std::set<unsigned int> listed;
    for (size_t i = 0; i < e.size(); ++i) listed.insert(e[i].uid);
    for (std::set<unsigned int>::const_iterator u = noted.begin(); u != noted.end(); ++u)
    {
        if (*u == 0 || listed.count(*u) != 0 || bodyHere.count(*u) != 0) continue;
        SetGoneAgain a;
        a.id = id; a.uid = *u; a.why = WholeGoneWhyOf(book, id, *u);
        out->push_back(a);
    }
    return 1;
}
/* uid of squad id left out by the whole write stamped `stamp`: he waits for its confirm (a stamp already marked is not marked twice; the
   oldest mark goes past kWholeGoneWaitMax). Nothing is sent here. */
inline void WholeGoneWaitMark(WholeGoneBook* book, const std::string& id, unsigned int uid, long long stamp)
{
    if (book == 0 || id.empty() || uid == 0 || stamp <= 0) return;
    WholeGoneRow& r = (*book)[id][uid];
    if (r.why == 0) r.why = (unsigned int)kSetGoneLeft;
    for (size_t i = 0; i < r.waits.size(); ++i) if (r.waits[i] == stamp) return;
    r.waits.push_back(stamp);
    if (r.waits.size() > kWholeGoneWaitMax) r.waits.erase(r.waits.begin());
}
/* the world server's RECORD_SEQ confirm of this game's write of squad id stamped `stamp` (a full write's: posEcho 0; a position note's or
   a confirm with no stamp picks nobody): each person still on the squad's gone list (lists) who waits for exactly that write is picked
   (*out, with his kept reason, in uid order) and that stamp leaves his waits. He stays on the list and the book until WholeGoneDone (his
   SET_GONE went). The number picked. */
inline int WholeGoneConfirm(WholeGoneBook* book, const std::map<std::string, std::set<unsigned int> >& lists, const std::string& id, long long stamp, int posEcho,
                            std::vector<SetGoneAgain>* out)
{
    out->clear();
    if (book == 0 || posEcho != 0 || stamp <= 0) return 0;
    const WholeGoneBook::iterator b = book->find(id);
    const std::map<std::string, std::set<unsigned int> >::const_iterator g = lists.find(id);
    if (b == book->end() || g == lists.end()) return 0;
    for (std::map<unsigned int, WholeGoneRow>::iterator r = b->second.begin(); r != b->second.end(); ++r)
    {
        std::vector<long long>& w = r->second.waits;
        const std::vector<long long>::iterator f = std::find(w.begin(), w.end(), stamp);
        if (f == w.end()) continue;
        w.erase(f);
        if (g->second.count(r->first) == 0) continue;
        SetGoneAgain a;
        a.id = id; a.uid = r->first; a.why = r->second.why != 0 ? r->second.why : (unsigned int)kSetGoneLeft;
        out->push_back(a);
    }
    return (int)out->size();
}
/* uid of squad id was told to the world server: off the book and off the squad's gone list (*lists); an emptied squad entry goes */
inline void WholeGoneDone(WholeGoneBook* book, std::map<std::string, std::set<unsigned int> >* lists, const std::string& id, unsigned int uid)
{
    if (book != 0)
    {
        const WholeGoneBook::iterator b = book->find(id);
        if (b != book->end()) { b->second.erase(uid); if (b->second.empty()) book->erase(b); }
    }
    if (lists != 0)
    {
        const std::map<std::string, std::set<unsigned int> >::iterator g = lists->find(id);
        if (g != lists->end()) { g->second.erase(uid); if (g->second.empty()) lists->erase(g); }
    }
}
/* uids of squad id off the book (a set's gone list carried them: CutForSend's goneSent) */
inline void WholeGoneForget(WholeGoneBook* book, const std::string& id, const std::vector<unsigned int>& uids)
{
    if (book == 0) return;
    const WholeGoneBook::iterator b = book->find(id);
    if (b == book->end()) return;
    for (size_t i = 0; i < uids.size(); ++i) b->second.erase(uids[i]);
    if (b->second.empty()) book->erase(b);
}
/* another game took squad id over: each person on its gone list here not in `bodyHere` is handed to the road of a game that does not
   write the squad (*tell, with his kept reason, in uid order: store.cpp SetGoneTellOthers sends each - the new writer's whole writes
   keep a listed person with no body there away, so nobody else would tell of him); then its gone list and book here go. The number of
   people the gone list held. */
inline int WholeGoneTakenOver(WholeGoneBook* book, std::map<std::string, std::set<unsigned int> >* lists, const std::string& id,
                              const std::set<unsigned int>& bodyHere, std::vector<SetGoneAgain>* tell)
{
    int n = 0;
    if (tell != 0) tell->clear();
    if (lists != 0)
    {
        const std::map<std::string, std::set<unsigned int> >::iterator g = lists->find(id);
        if (g != lists->end())
        {
            n = (int)g->second.size();
            for (std::set<unsigned int>::const_iterator u = g->second.begin(); tell != 0 && u != g->second.end(); ++u)
            {
                if (*u == 0 || bodyHere.count(*u) != 0) continue;
                SetGoneAgain a;
                a.id = id; a.uid = *u; a.why = book != 0 ? WholeGoneWhyOf(*book, id, *u) : (unsigned int)kSetGoneLeft;
                tell->push_back(a);
            }
            lists->erase(g);
        }
    }
    if (book != 0) book->erase(id);
    return n;
}
/* THE WORLD SERVER, a SET_GONE taken for a WHOLE squad record (store_main.cpp SetGoneTake): no set rewrite lands for it, so no gone list
   or orphan rule would ever end his person file. 1 = put him in the orphan book (OrphanBook; recycled by its age rule, OrphanBook::Sweep,
   unless a stored shell lists him again first): the record is whole (wholeRecord), the person index listed him there (wasListed) and no
   other stored shell lists him (listedElsewhere 0). */
inline int SetGoneWholeOrphans(int wholeRecord, int wasListed, int listedElsewhere)
{
    return (wholeRecord != 0 && wasListed != 0 && listedElsewhere == 0) ? 1 : 0;
}
/* T-1552g fold (F2534 re-check H1): A SET_GONE TAKEN AT ONCE - the stored set shell `stored` written again without uid (his list entry,
   his person stamp, his away mark), so a world-server restart before the squad's next write cannot bring him back. 1 = *out the shell
   without him; 0 = it does not list him (nothing to write); -1 = not one whole set. */
inline int StoredSetWithout(const std::vector<char>& stored, unsigned int uid, std::vector<char>* out)
{
    out->clear();
    RecordSet s;
    if (stored.empty() || !DecodeSet(&stored[0], stored.size(), &s)) return -1;
    std::vector<unsigned int> list, gone;
    for (size_t i = 0; i < s.shellUids.size(); ++i) if (s.shellUids[i] != uid) list.push_back(s.shellUids[i]);
    if (uid == 0 || list.size() == s.shellUids.size()) return 0;
    std::vector<SetPerson> ps;
    for (size_t i = 0; i < s.persons.size(); ++i) if (s.persons[i].uid != uid) ps.push_back(s.persons[i]);
    for (size_t i = 0; i < s.gone.size(); ++i) if (s.gone[i] != uid) gone.push_back(s.gone[i]);
    s.shellUids.swap(list); s.persons.swap(ps); s.gone.swap(gone);
    return EncodeSet(s, out) ? 1 : -1;
}

/* THE STORE'S JUDGES over shells, as small views: a shell's key, its stamp (when written) and its uid list */
struct ShellView
{
    std::string               key;
    long long                 stamp;
    std::vector<unsigned int> uids;
    std::set<unsigned int>    away;   /* T-1552g fold (F2534): the listed people kept AWAY - no part in the write that listed them */
    int                       whole;   /* 1 = the record is a whole squad file (WholeView): its people's data is inside it, no person's own file is its */
    ShellView() : stamp(0), whole(0) {}
};
inline bool Lists(const ShellView& s, unsigned int uid)
{
    for (size_t i = 0; i < s.uids.size(); ++i) if (s.uids[i] == uid) return true;
    return false;
}
/* the shell that owns uid: of those listing it, one listing him present (not kept away) before one keeping him away - a record that
   keeps a person away holds no part of his from its own write, so it never owns his part over one that lists him present; then the
   newest stamp (an equal stamp: the smaller key, so every reader picks the same); -1 = none lists it */
inline int OwnerOf(const std::vector<ShellView>& shells, unsigned int uid)
{
    int best = -1;
    for (size_t i = 0; i < shells.size(); ++i)
    {
        if (uid == 0 || !Lists(shells[i], uid)) continue;
        if (best >= 0)
        {
            const bool iPresent = shells[i].away.count(uid) == 0, bPresent = shells[best].away.count(uid) == 0;
            if (iPresent != bPresent) { if (iPresent) best = (int)i; continue; }
        }
        if (best < 0 || shells[i].stamp > shells[best].stamp || (shells[i].stamp == shells[best].stamp && shells[i].key < shells[best].key)) best = (int)i;
    }
    return best;
}
/* an incoming shell against the stored one of its key: each uid the stored shell lists and the incoming one does not, that
   no other shell lists and no gone entry names, would be in no stored shell - an orphan; kOrphan = refuse the write
   (*orphans the uids, in the stored list's order), kNoOrphan = take it. A shell of the same key among `others` is skipped. */
const int kNoOrphan = 0, kOrphan = 1;
inline int OrphanJudge(const ShellView& stored, const ShellView& incoming, const std::vector<ShellView>& others,
                       const std::vector<unsigned int>& gone, std::vector<unsigned int>* orphans)
{
    orphans->clear();
    for (size_t i = 0; i < stored.uids.size(); ++i)
    {
        const unsigned int u = stored.uids[i];
        if (u == 0 || Lists(incoming, u)) continue;
        bool held = false;
        for (size_t g = 0; g < gone.size() && !held; ++g) if (gone[g] == u) held = true;
        for (size_t s = 0; s < others.size() && !held; ++s) if (others[s].key != incoming.key && Lists(others[s], u)) held = true;
        if (!held) orphans->push_back(u);
    }
    return orphans->empty() ? kNoOrphan : kOrphan;
}

/* THE PERSON INDEX: each stored shell's view, and for each uid the shells that list him. His owning shell is OwnerOf's (the newest
   stamp, then the smaller key). The world server builds it at its start from the stored shells (PersonIndexBuild) and keeps it as a
   shell lands (Put) or its record goes or turns whole (Drop). */
struct PersonIndex
{
    std::map<std::string, ShellView> shells;
    std::map<unsigned int, std::set<std::string> > listers;
    void Drop(const std::string& key)
    {
        const std::map<std::string, ShellView>::iterator s = shells.find(key);
        if (s == shells.end()) return;
        for (size_t i = 0; i < s->second.uids.size(); ++i)
        {
            const std::map<unsigned int, std::set<std::string> >::iterator l = listers.find(s->second.uids[i]);
            if (l == listers.end()) continue;
            l->second.erase(key);
            if (l->second.empty()) listers.erase(l);
        }
        shells.erase(s);
    }
    /* the shell `key` dropped; the uids it listed that no other stored shell lists (their files belong to nobody now) */
    std::vector<unsigned int> DropListedOnly(const std::string& key)
    {
        std::vector<unsigned int> only;
        const std::map<std::string, ShellView>::const_iterator s = shells.find(key);
        if (s == shells.end()) return only;
        const std::vector<unsigned int> uids = s->second.uids;
        Drop(key);
        for (size_t i = 0; i < uids.size(); ++i) if (uids[i] != 0 && listers.count(uids[i]) == 0) only.push_back(uids[i]);
        return only;
    }
    /* T-1552g fold (F2534): ONE LIST PER PERSON - a person `in` keeps away whom another stored record lists present has left it (not
       listed); a person `in` lists present leaves every other list that keeps him away */
    void Put(const ShellView& in)
    {
        Drop(in.key);
        ShellView v = in;
        std::vector<unsigned int> stay;
        std::set<unsigned int> awayStay;
        for (size_t i = 0; i < v.uids.size(); ++i)
        {
            const unsigned int u = v.uids[i];
            const bool isAway = v.away.count(u) != 0;
            if (isAway && PresentElsewhere(u, v.key)) continue;
            stay.push_back(u);
            if (isAway) awayStay.insert(u);
        }
        v.uids.swap(stay); v.away.swap(awayStay);
        for (size_t i = 0; i < v.uids.size(); ++i) if (v.uids[i] != 0 && v.away.count(v.uids[i]) == 0) LeaveAwayLists(v.uids[i], v.key);
        shells[v.key] = v;
        for (size_t i = 0; i < v.uids.size(); ++i) if (v.uids[i] != 0) listers[v.uids[i]].insert(v.key);
    }
    /* true = a stored record other than `key` lists uid present (not kept away there) */
    bool PresentElsewhere(unsigned int uid, const std::string& key) const
    {
        const std::map<unsigned int, std::set<std::string> >::const_iterator l = listers.find(uid);
        if (uid == 0 || l == listers.end()) return false;
        for (std::set<std::string>::const_iterator k = l->second.begin(); k != l->second.end(); ++k)
        {
            if (*k == key) continue;
            const std::map<std::string, ShellView>::const_iterator s = shells.find(*k);
            if (s != shells.end() && s->second.away.count(uid) == 0) return true;
        }
        return false;
    }
    /* uid leaves each list other than `key` that keeps him away */
    void LeaveAwayLists(unsigned int uid, const std::string& key)
    {
        const std::map<unsigned int, std::set<std::string> >::const_iterator l = listers.find(uid);
        if (l == listers.end()) return;
        const std::vector<std::string> ks(l->second.begin(), l->second.end());
        for (size_t i = 0; i < ks.size(); ++i)
        {
            if (ks[i] == key) continue;
            const std::map<std::string, ShellView>::const_iterator s = shells.find(ks[i]);
            if (s != shells.end() && s->second.away.count(uid) != 0) Unlist(ks[i], uid);
        }
    }
    /* uid off the view of `key` (its list, its away mark, its lister row); 1 = the view listed him */
    int Unlist(const std::string& key, unsigned int uid)
    {
        const std::map<std::string, ShellView>::iterator s = shells.find(key);
        if (s == shells.end()) return 0;
        std::vector<unsigned int> rest;
        for (size_t i = 0; i < s->second.uids.size(); ++i) if (s->second.uids[i] != uid) rest.push_back(s->second.uids[i]);
        const int had = rest.size() != s->second.uids.size() ? 1 : 0;
        s->second.uids.swap(rest);
        s->second.away.erase(uid);
        const std::map<unsigned int, std::set<std::string> >::iterator l = listers.find(uid);
        if (l != listers.end()) { l->second.erase(key); if (l->second.empty()) listers.erase(l); }
        return had;
    }
    /* 1 = the stored shell `key` lists uid present (listed, not kept away) */
    int ListsPresent(const std::string& key, unsigned int uid) const
    {
        const std::map<std::string, ShellView>::const_iterator s = shells.find(key);
        return (s != shells.end() && Lists(s->second, uid) && s->second.away.count(uid) == 0) ? 1 : 0;
    }
    /* true = the stored record `key` is a whole squad file */
    bool WholeFile(const std::string& key) const
    {
        const std::map<std::string, ShellView>::const_iterator s = shells.find(key);
        return s != shells.end() && s->second.whole != 0;
    }
    /* the key of uid's owning shell; "" = no stored shell lists him */
    std::string Owner(unsigned int uid) const
    {
        const std::map<unsigned int, std::set<std::string> >::const_iterator l = listers.find(uid);
        if (l == listers.end()) return std::string();
        std::vector<ShellView> vs;
        for (std::set<std::string>::const_iterator k = l->second.begin(); k != l->second.end(); ++k)
        {
            const std::map<std::string, ShellView>::const_iterator s = shells.find(*k);
            if (s != shells.end()) vs.push_back(s->second);
        }
        const int o = OwnerOf(vs, uid);
        return o < 0 ? std::string() : vs[o].key;
    }
};
/* T-1552g fold (F2534 review): THE LIST A SQUAD WRITE STORES - the world server always wins and refuses nothing. `incoming` the write's
   list, `carried` the uids it carries a part for, `gone` its gone list and the gone reasons other games sent for this squad (SET_GONE).
   *list = each incoming uid, less one `gone` names or one with no part (away from the writer) whom another stored record lists present
   (he left: one list per person) - those in *left; then each uid the stored view of `key` lists that the incoming list drops, kept AWAY
   (his stored part kept) unless `gone` names him or another stored record lists him present (a real leave: death, hire, recruit, a move
   to another squad, a prisoner move), in the stored view's order, up to kSetMaxUids - those in *kept. *away = the uids of *list with no
   part in this write. No stored view of `key`: nothing kept. */
inline void KeepAwayList(const PersonIndex& index, const std::string& key, const std::vector<unsigned int>& incoming, const std::set<unsigned int>& carried,
                         const std::set<unsigned int>& gone, std::vector<unsigned int>* list, std::set<unsigned int>* away,
                         std::vector<unsigned int>* kept = 0, std::vector<unsigned int>* left = 0)
{
    list->clear(); away->clear();
    if (kept != 0) kept->clear();
    if (left != 0) left->clear();
    std::set<unsigned int> in;
    for (size_t i = 0; i < incoming.size(); ++i)
    {
        const unsigned int u = incoming[i];
        if (u == 0 || !in.insert(u).second) continue;
        const bool part = carried.count(u) != 0;
        if (gone.count(u) != 0 || (!part && index.PresentElsewhere(u, key))) { if (left != 0) left->push_back(u); continue; }
        list->push_back(u);
        if (!part) away->insert(u);
    }
    const std::map<std::string, ShellView>::const_iterator st = index.shells.find(key);
    if (st == index.shells.end()) return;
    for (size_t i = 0; i < st->second.uids.size() && list->size() < kSetMaxUids; ++i)
    {
        const unsigned int u = st->second.uids[i];
        if (u == 0 || in.count(u) != 0 || gone.count(u) != 0 || index.PresentElsewhere(u, key)) continue;
        list->push_back(u); away->insert(u);
        if (kept != 0) kept->push_back(u);
    }
}
/* what SetForStore's keep is given and answers: goneElse in (SET_GONE's gone reasons for this squad); kept / left as KeepAwayList's;
   goneHeld = the goneElse uids the incoming list still names (the world server keeps them noted until a write of the squad drops them) */
struct SetKeep
{
    std::set<unsigned int>    goneElse;
    std::set<unsigned int>    hold;   /* in: people on their way to a player (personholder.h): reported gone or not, they stay listed until his record holds them */
    std::vector<unsigned int> kept, left, goneHeld;
    int lineCopied, lineMissing, lineCut;   /* T-1552v (F2589): KeptLinesCopy's counts for this write; lines KeptLinesCut took off */
    /* in: the whole squad file this set replaces and its stamp (0: none stored, or a set is); part: 1 = a file of that person's part is
       stored or may be (*bytes its bytes when asked for and read), 0 = there is none; 0 (no function): not asked.
       out: the people cut out of the whole file into files of their own; those in it that no cut can take out; the listed people nobody
       has any data of (off the list: a listed person without data would keep the squad from ever being put together); noUid: the members
       of the whole file its list gives no uid whom the set does not carry. The stuck and the noUid are lost with the file. The set is
       taken all the same: its sender has forgotten the gone people the moment it was sent and waits for the stored echo, so a refusal
       would keep the dead alive in the stored file and hold back the squads split off this one */
    const std::vector<char>*  wholeFile;
    long long                 wholeAt;
    int                       (*part)(unsigned int uid, std::vector<char>* bytes);
    std::vector<unsigned int> cut, stuck, noPart;
    int                       noUid;
    SetKeep() : lineCopied(0), lineMissing(0), lineCut(0), wholeFile(0), wholeAt(0), part(0), noUid(0) {}
};
/* the hand of a person's own file; "" = it does not read as one person */
inline std::string PersonHand(const std::vector<char>& b)
{
    gdc::GdcScanOut so;
    return !b.empty() && gdc::GdcScan(&b[0], b.size(), "person", &so) && so.chars.size() == 1 ? so.chars[0] : std::string();
}
/* THE PEOPLE OF A WHOLE SQUAD FILE, each as the file of his own a set has for him, by the uid the file's list gives him (CutAll; when it
   refuses the file, one at a time: PersonCutWho). *stuck = the listed people no cut can take out: they are in the file, or the file's layout
   is not known here. *nameless = the hand of each member with no uid: no file can be named after him. */
inline void WholePersons(const char* data, size_t n, std::map<unsigned int, std::vector<char> >* persons, std::vector<unsigned int>* stuck, std::vector<std::string>* nameless)
{
    persons->clear(); stuck->clear(); nameless->clear();
    Shell sh;
    std::vector<std::vector<char> > cuts;
    int pc = kOk;
    if (CutAll(data, n, &sh, &cuts, &pc) == kOk && pc == kOk)
    {
        for (size_t i = 0; i < sh.members.size() && i < cuts.size(); ++i)
            if (sh.members[i].uid != 0) (*persons)[sh.members[i].uid].swap(cuts[i]); else nameless->push_back(PersonHand(cuts[i]));
        return;
    }
    const std::vector<uidkeep::Entry> listed = ListedUids(data, n);
    std::vector<std::string> hands;
    std::vector<uidkeep::Entry> keys;
    if (MemberHands(data, n, &hands) != gdc::kStripOk || !MemberKeys(hands, &keys))
    {
        for (size_t i = 0; i < listed.size(); ++i) if (listed[i].uid != 0) stuck->push_back(listed[i].uid);
        return;
    }
    const std::vector<uidkeep::Entry> m = uidkeep::MatchMembers(keys, listed);
    for (size_t i = 0; i < m.size() && i < hands.size(); ++i)
    {
        if (m[i].uid == 0) { nameless->push_back(hands[i]); continue; }
        std::vector<char> one;
        if (PersonCutWho(data, n, hands[i], &one) == kOk && !one.empty()) (*persons)[m[i].uid].swap(one);
        else stuck->push_back(m[i].uid);
    }
}
/* THE DATA OF THE PEOPLE A SET KEEPS AWAY. A stored set has a file per person; a whole squad file has its people inside, and the set that
   replaces it would take the data of everyone it does not carry with it. So each person of `list` that `away` names is cut out of the whole
   file and written with the set (*found, the whole file's stamp); one who is not in it keeps the part stored for him, sent with the
   set when it replaces a whole file (no game was sent it as a part). He goes off the list when nobody has data of him, or when his body in
   the whole file has the hand of a person the set carries under another uid (the same man: he would be in the squad twice). */
inline void AwayParts(const RecordSet& in, SetKeep* k, std::vector<unsigned int>* list, std::set<unsigned int>* away, std::map<unsigned int, SetPerson>* found)
{
    found->clear(); k->cut.clear(); k->stuck.clear(); k->noPart.clear(); k->noUid = 0;
    std::map<unsigned int, std::vector<char> > inWhole;
    std::vector<unsigned int> stuck;
    std::set<std::string> here;
    if (k->wholeFile != 0 && !k->wholeFile->empty())
    {
        std::vector<std::string> nameless;
        WholePersons(&(*k->wholeFile)[0], k->wholeFile->size(), &inWhole, &stuck, &nameless);
        for (size_t i = 0; i < in.persons.size(); ++i) { const std::string h = PersonHand(in.persons[i].bytes); if (!h.empty()) here.insert(h); }
        for (size_t i = 0; i < nameless.size(); ++i) if (here.count(nameless[i]) == 0) ++k->noUid;
    }
    if (away->empty()) return;
    std::vector<unsigned int> stay;
    for (size_t i = 0; i < list->size(); ++i)
    {
        const unsigned int u = (*list)[i];
        if (away->count(u) == 0) { stay.push_back(u); continue; }
        SetPerson p;
        p.uid = u; p.writtenAt = k->wholeAt;
        const std::map<unsigned int, std::vector<char> >::iterator w = inWhole.find(u);
        if (w != inWhole.end())
        {
            if (here.count(PersonHand(w->second)) != 0) { away->erase(u); k->noPart.push_back(u); continue; }
            p.bytes.swap(w->second);
            (*found)[u] = p;
            k->cut.push_back(u); stay.push_back(u);
            continue;
        }
        if (std::find(stuck.begin(), stuck.end(), u) != stuck.end()) k->stuck.push_back(u);
        if (k->part == 0) { stay.push_back(u); continue; }
        if (k->part(u, k->wholeFile != 0 ? &p.bytes : 0) == 0) { away->erase(u); k->noPart.push_back(u); continue; }
        if (!p.bytes.empty()) (*found)[u] = p;
        stay.push_back(u);
    }
    list->swap(stay);
    std::vector<unsigned int> kept;
    for (size_t i = 0; i < k->kept.size(); ++i) if (away->count(k->kept[i]) != 0) kept.push_back(k->kept[i]);
    k->kept.swap(kept);
}
/* T-1552v (F2589): THE KEPT MEN'S LINES. A writer's file lists by id only the men it holds (its members' list, the kRecUidKeep field),
   while the stored people list keeps a man it dropped with no leave reason away (KeepAwayList) - and a rebuild of the record (SetLay /
   LaySet / Assemble) then finds no line for his body and gives him a new id. So each man on `people` that `away` names (no part in this
   write) and the file `shell`'s list does not name gets his WHOLE line - handle, index, lock key and its index - from `prior`, the list of
   the stored file this write replaces: the writer's earlier file, or the file this rule filled at the last write, so the line is carried
   forward at every write while he is kept. A line `prior` does not hold, one the list refuses (uidkeep::AddEntry: his handle listed for
   another man, the list full), a file whose list is missing or does not read, or a line the text has no room for is counted missing and
   never made up; the file is then left as it is for him. Once he is no longer kept (another stored record lists him present, or a gone
   list names him) `away` no longer names him and his line leaves with him. *copied / *missing: the lines added / not found. */
inline void KeptLinesCopy(std::vector<char>* shell, const std::vector<unsigned int>& people, const std::set<unsigned int>& away,
                          const std::vector<uidkeep::Entry>& prior, int* copied, int* missing)
{
    *copied = 0; *missing = 0;
    std::vector<unsigned int> want;
    std::string text;
    const int k = shell->empty() ? gdc::kRecUidKeepUnread : gdc::RecordUidKeepOf(&(*shell)[0], shell->size(), &text);
    std::vector<uidkeep::Entry> cur;
    const bool listRead = k == gdc::kRecUidKeepCarried && uidkeep::Decode(text, &cur);
    for (size_t i = 0; i < people.size(); ++i)
    {
        const unsigned int u = people[i];
        if (u == 0 || away.count(u) == 0 || (listRead && uidkeep::HasUid(cur, u))) continue;
        want.push_back(u);
    }
    if (want.empty()) return;
    if (!listRead) { *missing = (int)want.size(); return; }
    std::vector<unsigned int> added;
    for (size_t i = 0; i < want.size(); ++i)
    {
        const uidkeep::Entry* p = 0;
        for (size_t j = 0; j < prior.size(); ++j) if (prior[j].uid == want[i]) { p = &prior[j]; break; }
        if (p != 0 && uidkeep::AddEntry(&cur, *p) == 1) added.push_back(want[i]); else ++*missing;
    }
    if (added.empty()) return;
    std::vector<char> out;
    if (gdc::RecordUidKeepReplace(&(*shell)[0], shell->size(), uidkeep::Encode(cur), &out) != gdc::kRecUidKeepCarried || out.empty()) { *missing += (int)added.size(); return; }
    const std::vector<uidkeep::Entry> now = ListedUids(&out[0], out.size());
    for (size_t i = 0; i < added.size(); ++i) if (uidkeep::HasUid(now, added[i])) ++*copied; else ++*missing;   /* Encode stops before its text cap */
    if (*copied > 0) shell->swap(out);   /* nothing landed: the file stays the writer's */
}
/* T-1552v review D1: THE FILE'S LIST IS THE PEOPLE LIST. Each line of the file `shell`'s members' list whose id `people` (the stored
   people list) does not name is taken off - a man KeepAwayList let go (a gone list names him, or another stored record lists him present)
   whom the writer's file still lists, so two squads' files never both name him. A list that is missing or does not read is left as it is.
   Returns the lines taken off. */
inline int KeptLinesCut(std::vector<char>* shell, const std::vector<unsigned int>& people)
{
    std::string text;
    std::vector<uidkeep::Entry> cur, keep;
    if (shell->empty() || gdc::RecordUidKeepOf(&(*shell)[0], shell->size(), &text) != gdc::kRecUidKeepCarried || !uidkeep::Decode(text, &cur)) return 0;
    const std::set<unsigned int> on(people.begin(), people.end());
    for (size_t i = 0; i < cur.size(); ++i) if (on.count(cur[i].uid) != 0) keep.push_back(cur[i]);
    if (keep.size() == cur.size()) return 0;
    std::vector<char> out;
    if (gdc::RecordUidKeepReplace(&(*shell)[0], shell->size(), uidkeep::Encode(keep), &out) != gdc::kRecUidKeepCarried || out.empty()) return 0;
    shell->swap(out);
    return (int)(cur.size() - keep.size());
}
/* a WHOLE squad record in the person index (MED 3): its view is the file's members' list (ListedUids), every uid present, with the
   people its stored view lists that this list drops kept away by KeepAwayList's rule (a whole write has no gone list) - so a whole
   take-over write never orphans the rest of the squad. *kept = those kept. */
inline ShellView WholeView(const PersonIndex& index, const std::string& key, long long stamp, const char* data, size_t n, std::vector<unsigned int>* kept = 0)
{
    ShellView v;
    v.key = key; v.stamp = stamp; v.whole = 1;
    const std::vector<uidkeep::Entry> e = (data != 0 && n > 0) ? ListedUids(data, n) : std::vector<uidkeep::Entry>();
    std::vector<unsigned int> uids;
    std::set<unsigned int> all;
    for (size_t i = 0; i < e.size(); ++i) if (e[i].uid != 0 && all.insert(e[i].uid).second) uids.push_back(e[i].uid);
    KeepAwayList(index, key, uids, all, std::set<unsigned int>(), &v.uids, &v.away, kept, 0);
    return v;
}
/* T-1552g fold (F2534 re-check): THE WHOLE RECORDS' AWAY MARKS ON DISK - a whole squad record is the game's own file and carries no away
   mark, so the world server keeps them in a book of its own (wholeaway.txt): one line per whole record that keeps anyone away,
   "<key> <uid>,<uid>,..." in its view's order (WholeAwayText; `wholeKeys` the keys of the whole records). Read back at the start
   (WholeAwayParse; *bad = lines that do not read, skipped) and laid on that record's view (WholeViewKeep: each uid the file does not list
   joins the view away, up to kSetMaxUids), so a restart never drops them from the list - nor leaves their files to nobody. */
inline std::string WholeAwayText(const PersonIndex& index, const std::set<std::string>& wholeKeys)
{
    std::string t;
    for (std::map<std::string, ShellView>::const_iterator s = index.shells.begin(); s != index.shells.end(); ++s)
    {
        if (s->second.away.empty() || wholeKeys.count(s->first) == 0) continue;
        std::string row;
        for (size_t i = 0; i < s->second.uids.size(); ++i)
        {
            const unsigned int u = s->second.uids[i];
            if (u == 0 || s->second.away.count(u) == 0) continue;
            char b[16]; std::sprintf(b, "%u", u);
            if (!row.empty()) row += ",";
            row += b;
        }
        if (!row.empty()) t += s->first + " " + row + "\n";
    }
    return t;
}
inline std::map<std::string, std::set<unsigned int> > WholeAwayParse(const std::string& text, long long* bad = 0)
{
    std::map<std::string, std::set<unsigned int> > out;
    if (bad != 0) *bad = 0;
    size_t at = 0;
    while (at < text.size())
    {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at);
        at = e + 1;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        if (line.empty()) continue;
        const size_t sp = line.rfind(' ');
        bool ok = sp != std::string::npos && sp > 0 && sp + 1 < line.size();
        std::set<unsigned int> uids;
        unsigned long long v = 0;
        bool digit = false;
        for (size_t i = ok ? sp + 1 : line.size() + 1; ok && i <= line.size(); ++i)
        {
            if (i == line.size() || line[i] == ',') { if (!digit || v == 0) ok = false; else uids.insert((unsigned int)v); v = 0; digit = false; continue; }
            if (line[i] < '0' || line[i] > '9') { ok = false; break; }
            v = v * 10 + (unsigned long long)(line[i] - '0'); digit = true;
            if (v > 0xFFFFFFFFULL) ok = false;
        }
        if (!ok || uids.empty()) { if (bad != 0) ++*bad; continue; }
        std::set<unsigned int>& k = out[line.substr(0, sp)];
        k.insert(uids.begin(), uids.end());
    }
    return out;
}
inline void WholeViewKeep(ShellView* v, const std::set<unsigned int>& away)
{
    std::set<unsigned int> has(v->uids.begin(), v->uids.end());
    for (std::set<unsigned int>::const_iterator u = away.begin(); u != away.end() && v->uids.size() < kSetMaxUids; ++u)
        if (*u != 0 && has.insert(*u).second) { v->uids.push_back(*u); v->away.insert(*u); }
}
/* T-1552g fold (F2534 re-check L2): a whole squad write and its squad's SET_GONE notes - a noted uid the file's members' list no longer
   names is done (the writer caught up) and leaves *noted; the rest stay noted. */
inline void WholeGoneNotes(std::set<unsigned int>* noted, const char* data, size_t n)
{
    const std::vector<uidkeep::Entry> e = (data != 0 && n > 0) ? ListedUids(data, n) : std::vector<uidkeep::Entry>();
    std::set<unsigned int> listed, stay;
    for (size_t i = 0; i < e.size(); ++i) listed.insert(e[i].uid);
    for (std::set<unsigned int>::const_iterator u = noted->begin(); u != noted->end(); ++u) if (listed.count(*u) != 0) stay.insert(*u);
    noted->swap(stay);
}
/* T-1575 D-orphan (F2456): WHAT BECOMES OF A PERSON'S FILE (chr.<uid>) on the world server. A person's file is RECYCLED only when
   something reports him gone: his squad wiped out (a RECORD_GONE naming a town - everyone died) or put away (the DISCARD word - an area
   unload), or his uid in a set's gone list (dead, or left for good - a hire or a recruit). Every other way a stored shell stops listing
   him - an emptied squad's delete (neither town nor discard), a whole-file write over the shell, a set rewrite without him, an unreadable
   set write - leaves his file as an ORPHAN: kept on disk, sent to nobody (no stored shell lists him), ADOPTED the moment a stored shell
   lists him again (SetWireBytes then reads it). Orphans nothing ever reports are bounded by the world (a reset starts a new folder) and by
   OrphanSweep at the world server's start: an orphan row older than kOrphanKeepSec is recycled. Pure: the server keeps the index and
   this book, queues the recycles and logs (store_main.cpp PersonFateApply). */
enum { kShellEmptied = 0, kShellWipe = 1, kShellDiscard = 2, kShellWhole = 3, kShellRewrite = 4, kShellReasons = 5 };
inline int ShellGoneRecycles(int why) { return (why == kShellWipe || why == kShellDiscard) ? 1 : 0; }
inline const char* ShellGoneWhy(int why)
{
    switch (why)
    {
    case kShellEmptied: return "its squad's record was deleted emptied (no town, no discard)";
    case kShellWipe:    return "its squad was wiped out";
    case kShellDiscard: return "its squad was put away at an area unload";
    case kShellWhole:   return "its squad's record was written as one whole file";
    case kShellRewrite: return "its squad's record was written again without him";
    default:            return "?";
    }
}
const long long kOrphanKeepSec = 30LL * 24 * 3600;   /* 30 days on the world server's clock: any later write listing him carries his part */
struct PersonFate
{
    std::vector<unsigned int> recycled, orphaned, adopted, goneListed;   /* goneListed: a gone uid a stored shell still lists - kept */
};
struct OrphanBook
{
    std::map<unsigned int, long long> at;   /* orphan uid -> when he became one (unix seconds); the first time is kept */
    void Orphan(unsigned int u, long long now, PersonFate* f)
    {
        if (u == 0) return;
        if (at.find(u) == at.end()) at[u] = now;
        f->orphaned.push_back(u);
    }
    /* the shell `key` left the index (its record deleted, or written whole / unreadable): each person no other stored shell lists is
       recycled when `why` reports him gone (ShellGoneRecycles), else orphaned */
    void ShellGone(PersonIndex* ix, const std::string& key, int why, long long now, PersonFate* f)
    {
        const std::vector<unsigned int> only = ix->DropListedOnly(key);
        for (size_t i = 0; i < only.size(); ++i)
        {
            if (ShellGoneRecycles(why) != 0) { at.erase(only[i]); f->recycled.push_back(only[i]); }
            else Orphan(only[i], now, f);
        }
    }
    /* a stored shell landed (v): it replaces its key's view; an orphan it lists is adopted; a person its old view listed that no stored
       shell lists now is orphaned; each `gone` uid no stored shell lists is recycled, one still listed (a corpse kept in a squad, or a
       person another shell holds) is kept and counted goneListed */
    void Landed(PersonIndex* ix, const ShellView& v, const std::vector<unsigned int>& gone, long long now, PersonFate* f)
    {
        std::vector<unsigned int> old;
        const std::map<std::string, ShellView>::const_iterator o = ix->shells.find(v.key);
        if (o != ix->shells.end()) old = o->second.uids;
        ix->Put(v);
        std::set<unsigned int> goneSet(gone.begin(), gone.end());
        for (size_t i = 0; i < v.uids.size(); ++i) if (v.uids[i] != 0 && at.erase(v.uids[i]) != 0) f->adopted.push_back(v.uids[i]);
        for (size_t i = 0; i < old.size(); ++i)
            if (old[i] != 0 && goneSet.count(old[i]) == 0 && ix->listers.count(old[i]) == 0) Orphan(old[i], now, f);
        for (std::set<unsigned int>::const_iterator g = goneSet.begin(); g != goneSet.end(); ++g)
        {
            if (*g == 0) continue;
            if (ix->listers.count(*g) != 0) { f->goneListed.push_back(*g); continue; }
            at.erase(*g); f->recycled.push_back(*g);
        }
    }
    /* AT THE WORLD SERVER'S START, over the book read back (orphans.txt) and the index built from the stored shells: a row a stored shell
       lists is adopted (dropped); a row older than keepSec is recycled (dropped); the rest stay */
    void Sweep(const PersonIndex& ix, long long now, long long keepSec, PersonFate* f)
    {
        for (std::map<unsigned int, long long>::iterator it = at.begin(); it != at.end(); )
        {
            if (ix.listers.count(it->first) != 0) { f->adopted.push_back(it->first); at.erase(it++); }
            else if (now - it->second > keepSec) { f->recycled.push_back(it->first); at.erase(it++); }
            else ++it;
        }
    }
    /* orphans.txt: one row a person, "<uid>\t<unix seconds>"; a line that does not read is skipped (counted) */
    std::string Text() const
    {
        std::string t;
        char b[48];
        for (std::map<unsigned int, long long>::const_iterator it = at.begin(); it != at.end(); ++it) { std::sprintf(b, "%u\t%lld\n", it->first, it->second); t += b; }
        return t;
    }
    int ParseLine(const std::string& line)
    {
        unsigned int u = 0; long long t = 0; char extra = 0;
        if (std::sscanf(line.c_str(), "%u\t%lld %c", &u, &t, &extra) != 2 || u == 0 || t <= 0) return 0;
        std::map<unsigned int, long long>::iterator it = at.find(u);
        if (it == at.end() || t < it->second) at[u] = t;
        return 1;
    }
};
/* THE WORLD SERVER'S STORE OF A SET (world-server protocol 189). A RECORD whose flags byte carries kRecSet holds one record set
   (EncodeSet) under the shell's id - the squad's own id - in place of a whole squad file. The server keeps under that id the STORED
   SHELL (SetForStore: the set with no person's bytes in it - each listed uid with the stamp of his newest part - and an empty gone
   list) and each person's bytes in a file of his own, keyed PersonId(uid). The set is judged once, as the squad record of the shell's
   id. A game is sent the stored shell with the bytes of each listed person whose owning shell it is (SetServe, PersonIndex). A RECORD
   without kRecSet is a whole squad file, stored and served as it is; a whole write over a stored shell makes the record whole again. */
const unsigned int kRecSet = 8u;   /* bit 3 of the RECORD flags byte (bit 0: factionkey.h kRecFacCode; bits 1-2: squadbirth.h kRecBirthMask) */
/* T-1552h (T3407): bit 4 of the RECORD flags byte - set only by the world server, on the stored set it sends back to the game whose set
   write just landed (WriterBackSends). A game never sets it; the world server takes it off any RECORD that arrives with it, so it is never
   stored and never forwarded. The game takes such a record at the same stamp as its own write (RecvStampTakes) and keeps its file for
   its squad's next wake (coopsquad::WakeRecordTakes). */
const unsigned int kRecToWriter = 16u;
/* T-1552h: 1 = the world server sends the stored set of a squad back to the game whose set write just landed - the stored view keeps at
   least one listed person away (no part in that write: listed without data, or dropped with no leave reason) whose part this world
   server holds, and that game is still connected. Sent once per such write, as the write lands (an event); the game never answers it. */
inline int WriterBackSends(int isSet, int awayHeld, int writerHere) { return (isSet != 0 && awayHeld > 0 && writerHere != 0) ? 1 : 0; }
inline std::string PersonId(unsigned int uid) { char b[24]; std::sprintf(b, "chr.%u", uid); return b; }
/* 1 = a record of this id would be stored in a person's file ("chr." in any case: the folder's names do not tell case apart) - the
   world server refuses such a RECORD, so a person's file is written only from inside his squad's set */
inline int IsPersonKey(const std::string& id)
{
    return id.size() >= 4 && (id[0] == 'c' || id[0] == 'C') && (id[1] == 'h' || id[1] == 'H') && (id[2] == 'r' || id[2] == 'R') && id[3] == '.' ? 1 : 0;
}
/* the flags a stored record takes from a write: a write with bytes says what its bytes are, kRecSet with the rest; a position update
   leaves the stored bytes, so it keeps the stored record's kRecSet */
inline unsigned int SetFlagAfter(unsigned int stored, unsigned int arriving, int hasBytes)
{
    return hasBytes != 0 ? arriving : ((arriving & ~kRecSet) | (stored & kRecSet));
}

/* the store's answers on an arriving set */
const int kStoreSetOk        = 0;
const int kStoreSetUnread    = 50;   /* not one whole set (DecodeSet) */
const int kStoreSetShellBad  = 51;   /* the shell is not a squad file with nobody in it */
const int kStoreSetListBad   = 52;   /* the list holds a 0 or one uid twice */
const int kStoreSetPersonBad = 53;   /* a person with no uid or no bytes, one the list does not name, or one carried twice */
const int kStoreSetNotSquad  = 54;   /* the record's id is not a squad's */
inline std::string SetPersonRefusedLine(unsigned int uid, const std::string& other)
{
    char b[24];
    std::sprintf(b, "%u", uid);
    return std::string("[SET] person ") + b + " refused: listed by " + other;
}
inline const char* StoreSetWhy(int w)
{
    switch (w)
    {
    case kStoreSetOk: return "taken";
    case kStoreSetUnread: return "not one whole set";
    case kStoreSetShellBad: return "its shell is not a squad file with nobody in it";
    case kStoreSetListBad: return "its list holds a 0 or one uid twice";
    case kStoreSetPersonBad: return "a person with no uid or no bytes, not listed, or carried twice";
    case kStoreSetNotSquad: return "its id is not a squad's";
    default: return "?";
    }
}
/* THE STORED SHELL of an arriving set (data, n): its shell and list, one entry per listed uid in list order with the stamp of the part
   this set carries for him, else the stamp `stored` (this id's stored shell; 0 = none, or a whole record: the first set write replaces
   it) keeps for him, else 0 - and no bytes; no gone list (*gone: the uids the arriving set reports gone that it does not list). *writes = the set's persons in list order, each for a file of his own. A
   listed person the set does not carry whose data AwayParts found is written too, with that data's stamp. A
   carried person whose owner in `index` is another stored shell (one that lists him, OwnerOf) is not taken: not written, his entry the
   stamp `stored` keeps for him, *refused his uid and that shell's key; the rest of the set is. One whose owner is a WHOLE file is taken:
   that record has its copy of him inside, his own file is not its data, and once its next set drops him this part is all there is of him.
   A stored shell that does not decode gives no stamps. A refusal leaves *shellFile and *writes empty. */
inline int SetForStore(const char* data, size_t n, const std::vector<char>* stored, std::vector<char>* shellFile, std::vector<SetPerson>* writes,
                       const std::string& key = std::string(), const PersonIndex* index = 0, std::vector<std::pair<unsigned int, std::string> >* refused = 0,
                       std::vector<unsigned int>* gone = 0, SetKeep* keepAway = 0)
{
    shellFile->clear(); writes->clear();
    if (refused != 0) refused->clear();
    if (gone != 0) gone->clear();
    RecordSet in;
    if (!DecodeSet(data, n, &in)) return kStoreSetUnread;
    if (EmptySquadFile(in.shell) == 0) return kStoreSetShellBad;
    std::set<unsigned int> listed;
    for (size_t i = 0; i < in.shellUids.size(); ++i)
        if (in.shellUids[i] == 0 || !listed.insert(in.shellUids[i]).second) return kStoreSetListBad;
    std::map<unsigned int, size_t> carried;
    for (size_t j = 0; j < in.persons.size(); ++j)
    {
        const SetPerson& p = in.persons[j];
        if (p.uid == 0 || p.bytes.empty() || listed.count(p.uid) == 0 || !carried.insert(std::make_pair(p.uid, j)).second) return kStoreSetPersonBad;
    }
    RecordSet old;
    if (stored != 0 && !stored->empty() && !DecodeSet(&(*stored)[0], stored->size(), &old)) old = RecordSet();
    RecordSet keep;
    std::map<unsigned int, SetPerson> found;   /* AwayParts: the people kept away whose data is written with this set */
    keep.shell.swap(in.shell);
    keep.shellUids = in.shellUids;
    if (keepAway != 0 && index != 0)
    {   /* T-1552g fold (F2534 review): the world server always wins and refuses nothing - KeepAwayList; the away marks ride the stored
           shell's gone slot (a stored shell's own gone list is always empty, and SetServe never sends it) */
        std::set<unsigned int> part, goneAll(in.gone.begin(), in.gone.end()), awaySet;
        for (std::map<unsigned int, size_t>::const_iterator c = carried.begin(); c != carried.end(); ++c) part.insert(c->first);
        goneAll.insert(keepAway->goneElse.begin(), keepAway->goneElse.end());
        for (std::set<unsigned int>::const_iterator h = keepAway->hold.begin(); h != keepAway->hold.end(); ++h) goneAll.erase(*h);
        KeepAwayList(*index, key, in.shellUids, part, goneAll, &keep.shellUids, &awaySet, &keepAway->kept, &keepAway->left);
        AwayParts(in, keepAway, &keep.shellUids, &awaySet, &found);
        for (size_t i = 0; i < keep.shellUids.size(); ++i) if (awaySet.count(keep.shellUids[i]) != 0) keep.gone.push_back(keep.shellUids[i]);
        /* T-1552v (F2589): each man kept away keeps his line in the file's members' list, from the stored file this write replaces */
        const std::vector<char>* const oldList = !old.shell.empty() ? &old.shell : keepAway->wholeFile;   /* a whole file has its list too */
        KeptLinesCopy(&keep.shell, keep.shellUids, awaySet, (oldList == 0 || oldList->empty()) ? std::vector<uidkeep::Entry>() : ListedUids(&(*oldList)[0], oldList->size()),
                      &keepAway->lineCopied, &keepAway->lineMissing);
        keepAway->lineCut = KeptLinesCut(&keep.shell, keep.shellUids);   /* review D1: and no line for a man the people list let go */
        keepAway->goneHeld.clear();
        for (std::set<unsigned int>::const_iterator g = keepAway->goneElse.begin(); g != keepAway->goneElse.end(); ++g) if (listed.count(*g) != 0) keepAway->goneHeld.push_back(*g);
    }
    std::vector<SetPerson> w;
    for (size_t i = 0; i < keep.shellUids.size(); ++i)
    {
        SetPerson e;
        e.uid = keep.shellUids[i];
        std::map<unsigned int, size_t>::const_iterator c = carried.find(e.uid);
        const std::string other = c != carried.end() && index != 0 ? index->Owner(e.uid) : std::string();
        if (!other.empty() && other != key && !index->WholeFile(other) && index->ListsPresent(other, e.uid) != 0)   /* a record keeping him only away never owns his part over this write, which lists him present with one */
        {
            if (refused != 0) refused->push_back(std::make_pair(e.uid, other));
            c = carried.end();
        }
        const std::map<unsigned int, SetPerson>::const_iterator fw = found.find(e.uid);
        if (c != carried.end()) { e.writtenAt = in.persons[c->second].writtenAt; w.push_back(in.persons[c->second]); }
        else if (fw != found.end()) { e.writtenAt = fw->second.writtenAt; w.push_back(fw->second); }
        else for (size_t k = 0; k < old.persons.size(); ++k) if (old.persons[k].uid == e.uid) { e.writtenAt = old.persons[k].writtenAt; break; }
        keep.persons.push_back(e);
    }
    std::vector<char> o;
    if (!EncodeSet(keep, &o)) return kStoreSetUnread;
    shellFile->swap(o);
    writes->swap(w);
    if (gone != 0)   /* T-1575 D-orphan: the uids the set reports gone that its own list does not hold (OrphanBook::Landed recycles them) */
        for (size_t i = 0; i < in.gone.size(); ++i) if (in.gone[i] != 0 && listed.count(in.gone[i]) == 0 && (keepAway == 0 || keepAway->hold.count(in.gone[i]) == 0)) gone->push_back(in.gone[i]);
    if (gone != 0 && keepAway != 0)   /* T-1552g fold: a gone reason another game sent, off the stored list now - recycled as a gone uid */
    {
        const std::set<unsigned int> now(keep.shellUids.begin(), keep.shellUids.end()), had(gone->begin(), gone->end());
        for (std::set<unsigned int>::const_iterator g = keepAway->goneElse.begin(); g != keepAway->goneElse.end(); ++g)
            if (*g != 0 && now.count(*g) == 0 && had.count(*g) == 0) gone->push_back(*g);
    }
    return kStoreSetOk;
}
/* a stored shell as the index sees it: its key, its stamp and its list; false = not one whole set */
inline bool StoredShellView(const std::string& key, long long stamp, const std::vector<char>& storedFile, ShellView* out)
{
    RecordSet s;
    if (storedFile.empty() || !DecodeSet(&storedFile[0], storedFile.size(), &s)) return false;
    out->key = key; out->stamp = stamp; out->uids = s.shellUids; out->whole = 0;
    out->away.clear(); out->away.insert(s.gone.begin(), s.gone.end());   /* T-1552g fold: the away marks (SetForStore's keep) */
    return true;
}
inline void PersonIndexBuild(const std::vector<ShellView>& shells, PersonIndex* out)
{
    *out = PersonIndex();
    for (size_t i = 0; i < shells.size(); ++i) out->Put(shells[i]);
}
/* WHAT A GAME IS SENT FOR THE STORED SHELL `key`: one set - the shell, its list and, in list order, each listed person `files` holds
   bytes for (his own file, or the part a write carried) with the stamp the stored shell keeps for him, left out when `index` names
   another shell his owner; a listed person without bytes is left out (the game keeps what it has). The shell and its persons are one
   payload, so no road that sends one RECORD can part them. false = the stored shell is not one whole set (*out empty). *sent = the
   persons put in. */
inline bool SetServe(const std::string& key, const std::vector<char>& storedFile, const PersonIndex* index,
                     const std::map<unsigned int, std::vector<char> >& files, std::vector<char>* out, unsigned int* sent = 0)
{
    out->clear();
    if (sent != 0) *sent = 0;
    RecordSet s;
    if (storedFile.empty() || !DecodeSet(&storedFile[0], storedFile.size(), &s)) return false;
    if (index != 0)
    {   /* T-1552g fold (F2534): the list as the index holds it - one who left (listed present by another record, or reported gone by
           another game) is not served on this list */
        const std::map<std::string, ShellView>::const_iterator iv = index->shells.find(key);
        if (iv != index->shells.end())
        {
            std::vector<unsigned int> served;
            for (size_t i = 0; i < s.shellUids.size(); ++i) if (Lists(iv->second, s.shellUids[i])) served.push_back(s.shellUids[i]);
            s.shellUids.swap(served);
        }
    }
    std::vector<SetPerson> ps;
    for (size_t i = 0; i < s.persons.size(); ++i)
    {
        const std::map<unsigned int, std::vector<char> >::const_iterator f = files.find(s.persons[i].uid);
        if (f == files.end() || f->second.empty()) continue;
        if (index != 0 && index->Owner(s.persons[i].uid) != key) continue;
        SetPerson p = s.persons[i];
        p.bytes = f->second;
        ps.push_back(p);
    }
    s.persons.swap(ps);
    s.gone.clear();
    if (!EncodeSet(s, out)) return false;
    if (sent != 0) *sent = (unsigned int)s.persons.size();
    return true;
}
/* ONE STORED RECORD AS THE PERSON INDEX READS IT AT A START - the world server's at its own start (store_main.cpp PersonIndexLoad) and
   the host game's at its index step (store.cpp SetHostRebuild) both build the index from these views, in key order (PersonIndexBuild).
   isSet: the record's file is a stored shell; readable: its file was read (file its bytes). A whole squad record gives its members' list
   with the people wholeaway.txt keeps away for it (wholeAway: WholeAwayParse of that file) - none with no readable file or an empty list
   (kViewNone); a stored shell gives its list (StoredShellView), or kViewShellUnread when it is not one whole set. The caller passes squad
   records only. */
const int kViewNone = 0, kViewTaken = 1, kViewShellUnread = 2;
inline int StoredRecordView(const std::string& key, long long stamp, int isSet, int readable, const std::vector<char>& file,
                            const std::map<std::string, std::set<unsigned int> >& wholeAway, ShellView* v)
{
    *v = ShellView();
    if (isSet == 0)
    {
        if (readable == 0 || file.empty()) return kViewNone;
        *v = WholeView(PersonIndex(), key, stamp, &file[0], file.size());
        const std::map<std::string, std::set<unsigned int> >::const_iterator wk = wholeAway.find(key);
        if (wk != wholeAway.end()) WholeViewKeep(v, wk->second);
        return v->uids.empty() ? kViewNone : kViewTaken;
    }
    if (readable != 0 && StoredShellView(key, stamp, file, v)) return kViewTaken;
    *v = ShellView();
    return kViewShellUnread;
}
/* a record the host's index step read from the world server's folder: its id, its stamp, 1 = its line marks it a stored set; lineLen /
   lineCrc: the length and checksum a v5+ line gives its file (lineLen -1: a line below v5, which gives none) */
struct StoredRecordKey
{
    std::string key;
    long long stamp;
    int isSet;
    long long lineLen;
    unsigned int lineCrc;
    StoredRecordKey() : stamp(0), isSet(0), lineLen(-1), lineCrc(0) {}
    StoredRecordKey(const std::string& k, long long s, int set, long long len = -1, unsigned int crc = 0) : key(k), stamp(s), isSet(set), lineLen(len), lineCrc(crc) {}
};
/* THE HOST'S COPY OF A STORED SET (T-1552, F2576). The game on the computer of the world server reads its record index straight from the
   server's folder (store.cpp LoadIndex). There a record stored as a set is a stored shell (<key>.platoon: the empty squad and its list)
   with each listed person in a file of his own (PersonId). HostSetFromPieces builds from those pieces the set the world server sends a
   game for the key (SetServe with `index`, the person index built as the world server builds it, StoredRecordView), with each listed
   person `index` names another record's owner taken off the list as well: his body loads with that record, and the game laying this one
   has no part of him to wait for. *missing = each uid left on the list (this record owns him) that no person's file gave bytes for (no
   file, or an empty one): the set is not built then. kHostSetShellUnread: the stored shell is not one whole set. *otherOwned = the uids
   taken off the list. */
const int kHostSetOk = 0, kHostSetShellUnread = 1, kHostSetPieceMissing = 2;
inline int HostSetFromPieces(const std::string& key, const std::vector<char>& shellFile, const PersonIndex& index,
                             const std::map<unsigned int, std::vector<char> >& files, std::vector<char>* out, std::vector<unsigned int>* missing,
                             std::vector<unsigned int>* otherOwned = 0)
{
    out->clear(); missing->clear();
    if (otherOwned != 0) otherOwned->clear();
    std::vector<char> served;
    RecordSet s;
    if (!SetServe(key, shellFile, &index, files, &served) || served.empty() || !DecodeSet(&served[0], served.size(), &s)) return kHostSetShellUnread;
    std::set<unsigned int> carried;
    for (size_t i = 0; i < s.persons.size(); ++i) carried.insert(s.persons[i].uid);
    std::vector<unsigned int> list;
    for (size_t i = 0; i < s.shellUids.size(); ++i)
    {
        const unsigned int u = s.shellUids[i];
        const std::string owner = index.Owner(u);
        if (carried.count(u) == 0 && !owner.empty() && owner != key) { if (otherOwned != 0) otherOwned->push_back(u); continue; }
        if (carried.count(u) == 0) missing->push_back(u);
        list.push_back(u);
    }
    if (!missing->empty()) return kHostSetPieceMissing;
    if (list.size() == s.shellUids.size()) { out->swap(served); return kHostSetOk; }
    s.shellUids.swap(list);
    if (!EncodeSet(s, out)) { out->clear(); return kHostSetShellUnread; }
    return kHostSetOk;
}
inline const char* HostSetWhy(int w) { return w == kHostSetOk ? "built" : w == kHostSetShellUnread ? "the stored shell does not read" : w == kHostSetPieceMissing ? "a listed person has no file" : "?"; }
/* the file the host's record names after its rebuild: the new copy (built, laid and written), else the copy an earlier rebuild left
   when HostSetOldCopyUsable allows it (oldCopy), else the world server's own file as before */
const int kHostFileNewCopy = 0, kHostFileOldCopy = 1, kHostFileServer = 2;
inline int HostSetFileAfter(int newCopyWritten, int oldCopy) { return newCopyWritten != 0 ? kHostFileNewCopy : oldCopy != 0 ? kHostFileOldCopy : kHostFileServer; }
/* 1 = a copy an earlier rebuild left may stand for the record: it was written (or found to hold the laid bytes) in THIS launch
   (madeHere) for the record's very version (madeFor == recordAt), and it is there, read and not empty (fileThere). Any other copy -
   one from an earlier launch (the copy folder can be the kept one, carried between launches) or one built for another version - may
   hold people dead or gone since, under the newer record's stamp: it is deleted and the record names the server's file. */
inline int HostSetOldCopyUsable(int madeHere, long long madeFor, long long recordAt, int fileThere)
{
    return madeHere != 0 && madeFor == recordAt && fileThere != 0 ? 1 : 0;
}
/* 1 = a record index line marks the record's file a stored shell: field 18 of a v7 line is "set" (storemeta.cpp MetaParse's rule; a
   trailing CR or LF is not part of it); anything else is a whole record */
inline int MetaLineMarksSet(const std::string& line)
{
    std::vector<std::string> f;
    size_t at = 0;
    while (at <= line.size()) { const size_t t = line.find('\t', at); if (t == std::string::npos) { f.push_back(line.substr(at)); break; } f.push_back(line.substr(at, t - at)); at = t + 1; }
    if (f.size() < 18 || f[0] != "v7") return 0;
    std::string v = f[17];
    while (!v.empty() && (v[v.size() - 1] == '\r' || v[v.size() - 1] == '\n')) v.erase(v.size() - 1);
    return v == "set" ? 1 : 0;
}
/* the log line of one host copy laid (capped at the call) */
inline std::string SetHostRebuiltLine(const std::string& key, unsigned int persons, size_t bytes, int written, long long rebuilt, long long same)
{
    char b[128];
    std::sprintf(b, " persons=%u bytes=%lu %s (rebuilt=%lld, same=%lld)", persons, (unsigned long)bytes, written != 0 ? "written" : "same", rebuilt, same);
    return "[SETHOST] rebuilt " + key + b;
}

/* WHAT A GAME SENDS FOR A SQUAD RECORD (world-server protocol 189): the whole squad file cut into one set - the shell, its uid list in
   member order and every member's person, cut in one parse (CutAll: ShellCut's and PersonCutUid's bytes), each stamped `stamp`; the gone list each `gone` uid the set does not list (*goneSent). A cut that cannot be made answers
   why and the whole file goes as it is: kSendWholeUid0 - a member the members' list does not number (the list never holds one uid
   twice: uidkeep::Decode refuses a repeat); kSendWholeShell - the shell cut refused (*detail its refusal); kSendWholeCut - a person's cut refused (*detail); kSendWholeEncode
   - the set past a cap. *out is empty on a whole answer; *persons = the persons put in. */
const int kSendSet = 0, kSendWholeUid0 = 1, kSendWholeShell = 2, kSendWholeCut = 3, kSendWholeEncode = 4;
const int kSendWholePlayer = 5;   /* a member is a player's character (isPlayer): a player's people are never cut into a set */
const int kSendAnswers = 6;
inline const char* SendWhyName(int w)
{
    switch (w)
    {
    case kSendSet:          return "set";
    case kSendWholeUid0:    return "uid0";
    case kSendWholeShell:   return "shell";
    case kSendWholeCut:     return "cut";
    case kSendWholeEncode:  return "encode";
    case kSendWholePlayer:  return "player";
    default:                return "?";
    }
}
/* the reason word of a [SET] whole line: the answer, and the refusal behind a shell or cut answer ("shell:hand-reference") */
inline std::string SendWhyWord(int w, const std::string& detail) { return detail.empty() ? std::string(SendWhyName(w)) : std::string(SendWhyName(w)) + ":" + detail; }
/* T-1552g (F2534): THE SET'S LIST WITH THE PEOPLE AWAY - the members in member order, then each uid the squad file's own list (listed)
   names that no member holds and `gone` does not name, in the list's order, up to kSetMaxUids: he goes with no person, and the world
   server keeps his stored part (SetForStore). *away = how many were added. */
inline std::vector<unsigned int> SetListWithAway(const std::vector<unsigned int>& members, const std::vector<uidkeep::Entry>& listed,
                                                 const std::vector<unsigned int>* gone, unsigned int* away = 0)
{
    if (away != 0) *away = 0;
    std::vector<unsigned int> all(members);
    std::set<unsigned int> have(members.begin(), members.end());
    if (gone != 0) have.insert(gone->begin(), gone->end());
    for (size_t i = 0; i < listed.size() && all.size() < kSetMaxUids; ++i)
    {
        const unsigned int u = listed[i].uid;
        if (u == 0 || !have.insert(u).second) continue;
        all.push_back(u);
        if (away != 0) ++*away;
    }
    return all;
}
inline int CutForSend(const char* data, size_t n, long long stamp, std::vector<char>* out, unsigned int* persons, std::string* detail, bool (*isPlayer)(unsigned int) = 0,
                      const std::vector<unsigned int>* gone = 0, std::vector<unsigned int>* goneSent = 0, unsigned int* awaySent = 0)
{
    out->clear(); *persons = 0; detail->clear();
    if (goneSent != 0) goneSent->clear();
    if (awaySent != 0) *awaySent = 0;
    Shell sh;
    std::vector<std::vector<char> > cuts;
    int pc = kOk;
    const int sc = CutAll(data, n, &sh, &cuts, &pc);
    if (sc != kOk) { *detail = WhyName(sc); return kSendWholeShell; }
    RecordSet s;
    for (size_t i = 0; i < sh.members.size(); ++i)
    {
        if (sh.members[i].uid == 0) return kSendWholeUid0;
        if (isPlayer != 0 && isPlayer(sh.members[i].uid)) return kSendWholePlayer;
        s.shellUids.push_back(sh.members[i].uid);
    }
    if (pc != kOk) { *detail = WhyName(pc); return kSendWholeCut; }
    for (size_t i = 0; i < s.shellUids.size(); ++i)
    {
        SetPerson p;
        p.uid = s.shellUids[i];
        p.writtenAt = stamp;
        p.bytes.swap(cuts[i]);
        s.persons.push_back(p);
    }
    s.shell.swap(sh.bytes);
    s.shellUids = SetListWithAway(s.shellUids, ListedUids(data, n), gone, awaySent);   /* T-1552g (F2534): listed people with no body in the file stay listed */
    if (gone != 0)
    {   /* T-1575 D-orphan: the gone list - each reported uid this set no longer lists, once (a uid still listed stays with the caller) */
        std::set<unsigned int> listed(s.shellUids.begin(), s.shellUids.end()), put;
        for (size_t i = 0; i < gone->size() && s.gone.size() < kSetMaxUids; ++i)
            if ((*gone)[i] != 0 && listed.count((*gone)[i]) == 0 && put.insert((*gone)[i]).second) s.gone.push_back((*gone)[i]);
    }
    std::vector<char> o;
    if (!EncodeSet(s, &o)) return kSendWholeEncode;
    out->swap(o);
    *persons = (unsigned int)s.persons.size();
    if (goneSent != 0) *goneSent = s.gone;
    return kSendSet;
}

/* A GAME'S KEPT PERSON: the last part this game was sent for one person, in a file of his own beside its mirror files (chr.<uid>) - one
   set with no shell, no list and no gone list, holding that person with his stamp. false = not such a file (or nothing to keep). */
inline bool KeptEncode(const SetPerson& p, std::vector<char>* out)
{
    out->clear();
    if (p.uid == 0 || p.bytes.empty()) return false;
    RecordSet s;
    s.persons.push_back(p);
    return EncodeSet(s, out);
}
inline bool KeptDecode(const char* data, size_t n, SetPerson* p)
{
    RecordSet s;
    if (!DecodeSet(data, n, &s) || !s.shell.empty() || !s.shellUids.empty() || !s.gone.empty() || s.persons.size() != 1 || s.persons[0].uid == 0 || s.persons[0].bytes.empty()) return false;
    *p = s.persons[0];
    return true;
}
/* 1 = an arriving part replaces the kept one: none kept, or the arriving part is not older */
inline int KeptTakes(int haveKept, long long keptAt, long long arrivingAt) { return haveKept == 0 || arrivingAt >= keptAt ? 1 : 0; }
/* 1 = an arriving part is written over the kept one: KeptTakes, unless the kept one has the same stamp and the same bytes */
inline int KeptWrites(int haveKept, const SetPerson& kept, const SetPerson& arriving)
{
    if (KeptTakes(haveKept, kept.writtenAt, arriving.writtenAt) == 0) return 0;
    return haveKept != 0 && kept.writtenAt == arriving.writtenAt && kept.bytes == arriving.bytes ? 0 : 1;
}

/* ONE SET LAID INTO A GAME'S SQUAD FILE: the shell with, in list order, each listed person's bytes added (Assemble) - the part the set
   carries, else the one this game keeps (`kept`). A listed uid in `elsewhere` (alive on this game in another squad) is left out, so no
   person is in two squads. A listed person with no bytes anywhere: kAsmWaiting, *missing every such uid in list order, *out empty (the
   caller keeps the previous file). Otherwise Assemble's answer. The laid file is the arriving record's and keeps its stamp: a person's stamp
   only decides which copy of him is kept (KeptWrites). *count: persons carried, kept, left out. */
struct LayCount
{
    unsigned int carried, kept, leftOut;
    LayCount() : carried(0), kept(0), leftOut(0) {}
};
/* LaySet's first half: who is laid, in list order, and each one's bytes; kAsmWaiting with *missing when a listed person has none */
inline int LayOrder(const RecordSet& s, const std::map<unsigned int, SetPerson>& kept, const std::set<unsigned int>& elsewhere,
                    std::vector<unsigned int>* orderOut, std::vector<SetPerson>* psOut, LayCount* count, std::vector<unsigned int>* missing, unsigned int* which = 0)
{
    std::vector<unsigned int>& order = *orderOut;
    std::vector<SetPerson>& ps = *psOut;
    order.clear(); ps.clear(); *count = LayCount(); missing->clear();
    for (size_t i = 0; i < s.shellUids.size(); ++i)
    {
        const unsigned int u = s.shellUids[i];
        if (u != 0 && elsewhere.count(u) != 0) { ++count->leftOut; continue; }
        order.push_back(u);
        if (u == 0) continue;   /* Assemble refuses it (kAsmNoUid) */
        const SetPerson* got = 0;
        for (size_t j = 0; j < s.persons.size() && got == 0; ++j) if (s.persons[j].uid == u && !s.persons[j].bytes.empty()) got = &s.persons[j];
        if (got != 0) { ps.push_back(*got); ++count->carried; continue; }
        const std::map<unsigned int, SetPerson>::const_iterator k = kept.find(u);
        if (k != kept.end() && !k->second.bytes.empty()) { SetPerson p = k->second; p.uid = u; ps.push_back(p); ++count->kept; continue; }
        missing->push_back(u);
    }
    if (!missing->empty()) { if (which != 0) *which = (*missing)[0]; return kAsmWaiting; }
    return kOk;
}
inline int LaySet(const RecordSet& s, const std::map<unsigned int, SetPerson>& kept, const std::set<unsigned int>& elsewhere,
                  std::vector<char>* out, LayCount* count, std::vector<unsigned int>* missing,
                  unsigned int* which = 0, int* detail = 0)
{
    out->clear();
    std::vector<unsigned int> order;
    std::vector<SetPerson> ps;
    const int r = LayOrder(s, kept, elsewhere, &order, &ps, count, missing, which);
    return r != kOk ? r : Assemble(s.shell, order, ps, out, which, detail);
}

/* the [SET] lines a game logs (one per squad, rate-limited) */
inline std::string SetSentLine(const std::string& wid, unsigned int persons, size_t bytes)
{
    char b[64];
    std::sprintf(b, " persons=%u bytes=%lu", persons, (unsigned long)bytes);
    return "[SET] sent " + wid + b;
}
inline std::string SetCutLine(const std::string& wid, unsigned int persons, double ms)
{
    char b[64];
    std::sprintf(b, " persons=%u ms=%.1f", persons, ms);
    return "[SET] cut " + wid + b;
}
inline std::string SetWholeLine(const std::string& wid, const std::string& why) { return "[SET] whole " + wid + " why=" + why; }
inline std::string SetAssembledLine(const std::string& wid, const LayCount& c, size_t bytes)
{
    char b[96];
    std::sprintf(b, " persons=%u carried=%u kept=%u bytes=%lu", c.carried + c.kept, c.carried, c.kept, (unsigned long)bytes);
    return "[SET] assembled " + wid + b;
}
inline std::string SetWaitingLine(const std::string& wid, const std::vector<unsigned int>& missing)
{
    std::string s = "[SET] waiting " + wid + " missing=";
    for (size_t i = 0; i < missing.size(); ++i)
    {
        char b[16];
        std::sprintf(b, "%s%u", i == 0 ? "" : ",", missing[i]);
        s += b;
    }
    return s;
}

/* THE ROUND TRIP THE TEST-ONLY persontrip check VERB RUNS: a whole squad file cut into its shell and one fixed-form file per
   listed member, then assembled again. kTripAssembled = *out the assembled file; otherwise *out is empty and the caller keeps
   the whole file: kTripUid0 - a member the members' list does not number (no uid to key his part by); kTripRefused - a cut
   or the assembly refused (*why names the step and its refusal); kTripWaiting - the assembly found a person missing (cannot
   happen when every member was cut, kept as its own answer). *members = the squad's member count (0 when the shell cut
   refused). */
const int kTripAssembled = 0, kTripUid0 = 1, kTripRefused = 2, kTripWaiting = 3;
inline int PersonTrip(const char* data, size_t n, std::vector<char>* out, int* members, std::string* why)
{
    out->clear(); *members = 0; why->clear();
    Shell sh;
    const int sc = ShellCut(data, n, &sh);
    if (sc != kOk) { *why = std::string("shell ") + WhyName(sc); return kTripRefused; }
    *members = (int)sh.members.size();
    std::vector<unsigned int> order;
    std::vector<SetPerson> ps;
    for (size_t i = 0; i < sh.members.size(); ++i)
    {
        if (sh.members[i].uid == 0) { *why = "uid0"; return kTripUid0; }
        SetPerson p;
        p.uid = sh.members[i].uid;
        const int c = PersonCutUid(data, n, p.uid, &p.bytes);
        if (c != kOk) { *why = std::string("cut ") + WhyName(c); return kTripRefused; }
        order.push_back(p.uid);
        ps.push_back(p);
    }
    unsigned int which = 0;
    int detail = 0;
    const int a = Assemble(sh.bytes, order, ps, out, &which, &detail);
    if (a == kAsmWaiting) { *why = "waiting"; out->clear(); return kTripWaiting; }
    if (a != kOk)
    {
        *why = std::string("assemble ") + WhyName(a) + (detail != 0 ? std::string("/") + WhyName(detail) : std::string());
        out->clear();
        return kTripRefused;
    }
    return kTripAssembled;
}
/* the first offset where the assembled file and the whole one differ; -1 = byte-identical (the round trip changed nothing) */
inline long long PersonTripDiffAt(const std::vector<char>& made, const std::vector<char>& whole)
{
    return gdc::FirstDiff(made.empty() ? "" : &made[0], made.size(), whole.empty() ? "" : &whole[0], whole.size());
}
/* the one line per squad: "[PTRIP] <wid> members=<n> assembled bytes=<a> (whole <w>) sum=<FNV-1a 64 of the assembled file>
   whole=<FNV-1a 64 of the whole one> differs=<0|1> at=<first differing offset, -1 none>" (both sums 16 hex digits), or
   "[PTRIP] <wid> members=<n> fallback <why> (whole <w>)" */
inline std::string PersonTripLine(const std::string& wid, int members, int result, const std::vector<char>& made, const std::vector<char>& whole, const std::string& why)
{
    char b[160];
    std::string s = "[PTRIP] " + wid;
    std::sprintf(b, " members=%d", members);
    s += b;
    if (result == kTripAssembled) { std::sprintf(b, " assembled bytes=%lu", (unsigned long)made.size()); s += b; }
    else s += " fallback " + why;
    std::sprintf(b, " (whole %lu)", (unsigned long)whole.size());
    s += b;
    if (result != kTripAssembled) return s;
    const long long at = PersonTripDiffAt(made, whole);
    std::sprintf(b, " sum=%016llx whole=%016llx differs=%d at=%lld", PersonSum(made), PersonSum(whole), at >= 0 ? 1 : 0, at);
    return s + b;
}

/* one record's fields as "<kind>:<key>" -> the value's bytes (kind 0..6 in 0x6BD220's order: bool, float, int, vector,
   rotation, string, file), and its links (reference lists and entries) as one byte string. false = the span does not parse. */
inline bool RecFields(const char* data, const gdc::GdcRecSpan& s, std::map<std::string, std::string>* f, std::string* links)
{
    static const int kWidth[7] = { 1, 4, 4, 12, 16, 0, 0 };
    f->clear(); links->clear();
    gdc::GdcCur c; c.p = (const unsigned char*)data; c.n = s.to; c.at = s.from; c.bad = false;
    gdc::GdcSkip(&c, 12); gdc::GdcStr(&c, 0); gdc::GdcStr(&c, 0); gdc::GdcSkip(&c, 4);
    for (int m = 0; m < 7 && !c.bad; ++m)
    {
        const int cnt = gdc::GdcCount(&c, 4);
        for (int e = 0; e < cnt && !c.bad; ++e)
        {
            std::string k;
            gdc::GdcStr(&c, &k);
            const size_t at = c.at;
            if (kWidth[m] == 0) gdc::GdcStr(&c, 0); else gdc::GdcSkip(&c, (size_t)kWidth[m]);
            if (c.bad) break;
            const char kind[3] = { (char)('0' + m), ':', 0 };
            (*f)[std::string(kind) + k] = std::string(data + at, data + c.at);
        }
    }
    if (c.bad || c.at > s.to) return false;
    links->assign(data + c.at, data + s.to);
    return true;
}
/* THE CHECK OF ONE ROUND TRIP: a whole squad file against the file assembled from it, field by field - the characters and
   items (GdcScan), the member order, the squad record's fields (money, anchor, settings, members' list - every field but
   "char count"'s place), and every member's records (each member cut from both files into the fixed form, then each record's
   fields and links compared). *chars = the whole file's characters, *fields = the fields compared, *diffs = one text per
   difference. */
inline void PersonTripCompare(const char* w, size_t wn, const char* a, size_t an, int* chars, int* fields, std::vector<std::string>* diffs)
{
    *chars = 0; *fields = 0; diffs->clear();
    gdc::GdcScanOut sw, sa;
    if (!w || !a || !gdc::GdcScan(w, wn, "whole", &sw) || !gdc::GdcScan(a, an, "made", &sa)) { diffs->push_back("a file does not scan"); return; }
    *chars = (int)sw.chars.size();
    std::vector<std::string> cw = sw.chars, ca = sa.chars;
    std::sort(cw.begin(), cw.end()); std::sort(ca.begin(), ca.end());
    if (cw != ca) diffs->push_back("characters");
    if (sw.items != sa.items) diffs->push_back("items");
    std::vector<std::string> hw, ha;
    const int mw = MemberHands(w, wn, &hw), ma = MemberHands(a, an, &ha);
    if (mw != gdc::kStripOk || ma != gdc::kStripOk) { diffs->push_back(std::string("member list unread: ") + WhyName(mw != gdc::kStripOk ? mw : ma)); return; }
    if (hw != ha) diffs->push_back("member order");
    std::vector<gdc::GdcRecSpan> rw, ra;
    size_t ew = 0, ea = 0, qw = 0, qa = 0;
    if (gdc::GdcSpans(w, wn, &ew, &rw) && gdc::GdcSpans(a, an, &ea, &ra) && gdc::GdcSquadLayout(rw, &qw) == gdc::kStripOk && gdc::GdcSquadLayout(ra, &qa) == gdc::kStripOk)
    {
        std::map<std::string, std::string> fw, fa;
        std::string lw, la;
        if (!RecFields(w, rw[qw], &fw, &lw) || !RecFields(a, ra[qa], &fa, &la)) diffs->push_back("squad record unread");
        else
        {
            *fields += (int)fw.size();
            for (std::map<std::string, std::string>::const_iterator it = fw.begin(); it != fw.end(); ++it)
            {
                std::map<std::string, std::string>::const_iterator o = fa.find(it->first);
                if (o == fa.end() || o->second != it->second) diffs->push_back("squad record field " + it->first.substr(2));
            }
            for (std::map<std::string, std::string>::const_iterator it = fa.begin(); it != fa.end(); ++it)
                if (fw.count(it->first) == 0) diffs->push_back("squad record field " + it->first.substr(2) + " (only assembled)");
        }
    }
    else diffs->push_back("squad record unread");
    for (size_t i = 0; i < hw.size(); ++i)
    {
        std::vector<char> pw, pa;
        const int cw2 = PersonCutWho(w, wn, hw[i], &pw), ca2 = PersonCutWho(a, an, hw[i], &pa);
        if (cw2 != kOk || ca2 != kOk) { diffs->push_back("member " + hw[i] + " does not cut: " + WhyName(cw2 != kOk ? cw2 : ca2)); continue; }
        std::vector<gdc::GdcRecSpan> sw2, sa2;
        size_t e1 = 0, e2 = 0;
        if (!gdc::GdcSpans(&pw[0], pw.size(), &e1, &sw2) || !gdc::GdcSpans(&pa[0], pa.size(), &e2, &sa2)) { diffs->push_back("member " + hw[i] + " unread"); continue; }
        if (sw2.size() != sa2.size()) { diffs->push_back("member " + hw[i] + " record count"); continue; }
        for (size_t r = 0; r < sw2.size(); ++r)
        {
            char rn[48];
            std::sprintf(rn, " record %lu type 0x%X", (unsigned long)r, (unsigned int)sw2[r].type);
            std::map<std::string, std::string> fw, fa;
            std::string lw, la;
            if (sw2[r].type != sa2[r].type || !RecFields(&pw[0], sw2[r], &fw, &lw) || !RecFields(&pa[0], sa2[r], &fa, &la)) { diffs->push_back("member " + hw[i] + rn + " unread or other type"); continue; }
            *fields += (int)fw.size();
            for (std::map<std::string, std::string>::const_iterator it = fw.begin(); it != fw.end(); ++it)
            {
                std::map<std::string, std::string>::const_iterator o = fa.find(it->first);
                if (o == fa.end() || o->second != it->second) diffs->push_back("member " + hw[i] + rn + " field " + it->first.substr(2));
            }
            for (std::map<std::string, std::string>::const_iterator it = fa.begin(); it != fa.end(); ++it)
                if (fw.count(it->first) == 0) diffs->push_back("member " + hw[i] + rn + " field " + it->first.substr(2) + " (only assembled)");
            if (lw != la) diffs->push_back("member " + hw[i] + rn + " links");
        }
    }
}

}   /* namespace personrec */

#endif

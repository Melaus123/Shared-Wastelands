/* src/common/personholder.h - THE PERSON HOLDER TABLE: where a person belongs who once left a player's squad by a dismissal or a gift.
 * Pure: no engine memory, no files, no sockets. The world server (src/coop-store/store_main.cpp) keeps the table and is its only
 * writer; the games (src/coop-plugin/store.cpp) report transfers and read the rows; the offline suite drives the same code.
 *
 * A ROW: the person's uid, his holder (the world, a player's profile, dead, gone), the holder's number (one counter for the whole
 * table: a higher number is a later holder), whether the holder's STORED records are known to hold him with his body (held), and at
 * most one pending transfer (its target, its number, and the highest number its sender had heard). A person with no row is under the
 * rules that hold for everybody else; only a dismissal or a gift makes a row.
 *
 * A TRANSFER takes effect only when a stored record of its target holds the person with his body and was written by a game that knew
 * of the transfer (Evidence). Until then he belongs to the holder the row names. A transfer back to that holder drops the pending one
 * and gives the row a new number, so a record written for the dropped one never counts later.
 *
 * THE RECORD FIELD (coopown::kRecHolderKey, Stamp): only a squad record with a member who has a row or an unanswered transfer carries
 * it. heard = the highest number the writing game had heard; claims = members the writer holds by that knowledge; marked = copies of
 * people who left, kept in the record until their transfer took effect.
 *
 * A NUMBER IS USED ONCE: the number a pending transfer got is told to every game at once, so a game that still counts him as its own
 * can write a record with it. The row therefore gets a new number at the moment a transfer takes effect.
 *
 * THE LOAD (LoadVerdict): a copy is taken out only when another holder is confirmed (held) and this record does not claim the person
 * with a number at or above the row's. In doubt the copy stays.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for. */
#pragma once

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace swholder {

typedef unsigned long long Num;
const unsigned char kMsgHolder = 115;   /* the world-server link's message number (store_main.cpp MSG_HOLDER) */
const unsigned char kWireVersion = 1;
const size_t kMaxRows = 4096;           /* rows kept; past it dead and gone rows go first, oldest number first, never a pending one */
const size_t kMaxText = 200;            /* a profile id or a faction id */
const size_t kMaxStampUids = 512;       /* people named in one record's field */

/* the holder, or a pending transfer's target */
enum { kNone = 0, kWorld = 1, kPlayer = 2, kDead = 3, kGone = 4 };
inline const char* KindWord(int k) { return k == kWorld ? "world" : k == kPlayer ? "player" : k == kDead ? "dead" : k == kGone ? "gone" : "none"; }

inline bool TextOk(const std::string& s)
{
    if (s.size() > kMaxText) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 32) return false;
    return true;
}

struct Row
{
    unsigned int uid;
    int          kind;       /* kWorld, kPlayer, kDead (prof: whose he was), kGone */
    std::string  prof;       /* the player's profile id */
    std::string  faction;    /* the world faction he joined (its string id), "" not known */
    Num          num;
    int          held;       /* 1 = a stored record of the holder holds him with his body */
    int          pend;       /* kNone, kWorld or kPlayer */
    std::string  pendProf, pendFaction;
    Num          pendNum, pendBase;   /* pendBase: the highest number the transfer's sender had heard */
    Row() : uid(0), kind(kNone), num(0), held(0), pend(kNone), pendNum(0), pendBase(0) {}
};
struct Table
{
    std::map<unsigned int, Row> rows;
    Num top;
    Table() : top(0) {}
};
inline const Row* Find(const Table& t, unsigned int uid)
{
    const std::map<unsigned int, Row>::const_iterator it = t.rows.find(uid);
    return it != t.rows.end() ? &it->second : 0;
}
inline void PendDrop(Row* r) { r->pend = kNone; r->pendProf.clear(); r->pendFaction.clear(); r->pendNum = 0; r->pendBase = 0; }

/* ---- the table's file: "sw-holders 1 <top>" and one tab-separated line per row ---- */
inline std::string NumText(Num v) { char b[32]; std::sprintf(b, "%llu", v); return b; }
inline std::string TableText(const Table& t)
{
    std::string o = "sw-holders\t1\t" + NumText(t.top) + "\n";
    for (std::map<unsigned int, Row>::const_iterator it = t.rows.begin(); it != t.rows.end(); ++it)
    {
        const Row& r = it->second;
        o += "row\t" + NumText(r.uid) + "\t" + NumText((Num)r.kind) + "\t" + r.prof + "\t" + r.faction + "\t" + NumText(r.num) + "\t" + NumText((Num)r.held)
           + "\t" + NumText((Num)r.pend) + "\t" + r.pendProf + "\t" + r.pendFaction + "\t" + NumText(r.pendNum) + "\t" + NumText(r.pendBase) + "\tend\n";
    }
    return o;
}
inline bool NumParse(const std::string& s, Num* v)
{
    if (s.empty() || s.size() > 20) return false;
    Num o = 0;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] < '0' || s[i] > '9') return false;
        const Num d = (Num)(s[i] - '0');
        if (o > (~(Num)0 - d) / 10) return false;
        o = o * 10 + d;
    }
    *v = o;
    return true;
}
inline void SplitTabs(const std::string& line, std::vector<std::string>* f)
{
    f->clear();
    size_t at = 0;
    for (;;)
    {
        const size_t e = line.find('\t', at);
        if (e == std::string::npos) { f->push_back(line.substr(at)); return; }
        f->push_back(line.substr(at, e - at)); at = e + 1;
    }
}
inline bool RowOk(const Row& r)
{
    if (r.uid == 0 || r.kind < kWorld || r.kind > kGone || r.held < 0 || r.held > 1 || r.pend < kNone || r.pend > kPlayer) return false;
    if (!TextOk(r.prof) || !TextOk(r.faction) || !TextOk(r.pendProf) || !TextOk(r.pendFaction)) return false;
    if ((r.kind == kPlayer && r.prof.empty()) || (r.pend == kPlayer && r.pendProf.empty())) return false;
    return true;
}
/* false = the head line is not this file's (nothing is taken); a line that does not parse is counted in *bad and skipped. The counter
   is raised to the highest number any row holds */
inline bool TableParse(const std::string& text, Table* out, int* bad)
{
    Table t;
    *bad = 0;
    size_t at = 0;
    bool head = false;
    std::vector<std::string> f;
    while (at < text.size())
    {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at);
        at = e + 1;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        if (line.empty()) continue;
        SplitTabs(line, &f);
        if (!head)
        {
            if (f.size() != 3 || f[0] != "sw-holders" || f[1] != "1" || !NumParse(f[2], &t.top)) return false;
            head = true;
            continue;
        }
        Row r; Num uid = 0, kind = 0, held = 0, pend = 0;
        if (f.size() != 13 || f[0] != "row" || f[12] != "end" || !NumParse(f[1], &uid) || !NumParse(f[2], &kind) || !NumParse(f[5], &r.num) || !NumParse(f[6], &held)
            || !NumParse(f[7], &pend) || !NumParse(f[10], &r.pendNum) || !NumParse(f[11], &r.pendBase) || uid > 0xFFFFFFFFULL || kind > 9 || held > 1 || pend > 9) { ++*bad; continue; }
        r.uid = (unsigned int)uid; r.kind = (int)kind; r.held = (int)held; r.pend = (int)pend;
        r.prof = f[3]; r.faction = f[4]; r.pendProf = f[8]; r.pendFaction = f[9];
        if (!RowOk(r) || t.rows.count(r.uid) != 0 || t.rows.size() >= kMaxRows) { ++*bad; continue; }
        if (r.num > t.top) t.top = r.num;
        if (r.pendNum > t.top) t.top = r.pendNum;
        t.rows[r.uid] = r;
    }
    if (!head) return false;
    *out = t;
    return true;
}

/* ---- the table's changes ---- */
/* room for one more row: at the cap the dead and gone row with the lowest number goes, else the lowest-numbered row with nothing
   pending. A row that leaves returns the person to the rules everybody else is under. false = every row is pending */
inline bool MakeRoom(Table* t, unsigned int* dropped)
{
    *dropped = 0;
    if (t->rows.size() < kMaxRows) return true;
    std::map<unsigned int, Row>::iterator best = t->rows.end();
    for (int pass = 0; pass < 2 && best == t->rows.end(); ++pass)
        for (std::map<unsigned int, Row>::iterator it = t->rows.begin(); it != t->rows.end(); ++it)
        {
            const Row& r = it->second;
            if (r.pend != kNone || (pass == 0 && r.kind != kDead && r.kind != kGone)) continue;
            if (best == t->rows.end() || r.num < best->second.num) best = it;
        }
    if (best == t->rows.end()) return false;
    *dropped = best->first;
    t->rows.erase(best);
    return true;
}
/* A TRANSFER REPORTED. sender: the reporting game's profile. to: kWorld (a dismissal) or kPlayer (he is the sender's now: a gift taken
   when giver is a profile, else a hire or somebody who is back in the sender's squad). heard: the highest number the sender had heard */
enum { kMvNoRow = 0, kMvPended = 1, kMvSame = 2, kMvBack = 3, kMvHere = 4, kMvStale = 5, kMvFull = 6, kMvBad = 7 };
inline const char* MoveWord(int m)
{
    return m == kMvNoRow ? "no row (a hire of a person without one: the usual rules)" : m == kMvPended ? "pending" : m == kMvSame ? "already pending" : m == kMvBack ? "back: the pending transfer is dropped"
         : m == kMvHere ? "already his holder" : m == kMvStale ? "older than the row: refused" : m == kMvFull ? "the table is full: refused" : "malformed: refused";
}
inline bool MoveChanged(int m) { return m == kMvPended || m == kMvBack; }
inline int Move(Table* t, unsigned int uid, int to, const std::string& faction, const std::string& sender, const std::string& giver, Num heard, unsigned int* dropped)
{
    *dropped = 0;
    if (uid == 0 || sender.empty() || (to != kWorld && to != kPlayer) || !TextOk(sender) || !TextOk(giver) || !TextOk(faction)) return kMvBad;
    std::map<unsigned int, Row>::iterator it = t->rows.find(uid);
    if (it == t->rows.end())
    {
        const std::string from = to == kWorld ? sender : giver;
        if (from.empty() || (to == kPlayer && giver == sender)) return kMvNoRow;
        if (!MakeRoom(t, dropped)) return kMvFull;
        Row n; n.uid = uid; n.kind = kPlayer; n.prof = from; n.num = ++t->top;
        it = t->rows.insert(std::make_pair(uid, n)).first;
    }
    else if (heard < it->second.num) return kMvStale;
    Row& r = it->second;
    const std::string prof = to == kPlayer ? sender : std::string();
    if (r.kind == to && r.prof == prof)
    {
        if (r.pend == kNone) return kMvHere;
        PendDrop(&r); r.num = ++t->top; r.held = 0;   /* the records stored so far are from before he left: he is held again once one written after this has him */
        if (to == kWorld && !faction.empty()) r.faction = faction;
        return kMvBack;
    }
    if (r.pend == to && r.pendProf == prof) return kMvSame;
    PendDrop(&r);
    r.pend = to; r.pendProf = prof; r.pendFaction = to == kWorld ? faction : std::string(); r.pendNum = ++t->top; r.pendBase = heard;
    return kMvPended;
}
/* A STORED RECORD of kind / prof holds the person with his body and claims him, written by a game that had heard `heard` */
enum { kEvNone = 0, kEvEffect = 1, kEvConfirmed = 2 };
inline int Evidence(Table* t, unsigned int uid, int kind, const std::string& prof, Num heard)
{
    if (uid == 0 || (kind != kWorld && kind != kPlayer) || (kind == kPlayer && (prof.empty() || !TextOk(prof)))) return kEvNone;
    std::map<unsigned int, Row>::iterator it = t->rows.find(uid);
    if (it == t->rows.end())
    {   /* the receiver's record came and his transfer never did. A full table takes nobody in this way: a row that left it would come back
           with his next record and push another out */
        if (kind != kPlayer || t->rows.size() >= kMaxRows) return kEvNone;
        Row n; n.uid = uid; n.kind = kPlayer; n.prof = prof; n.num = ++t->top; n.held = 1;
        t->rows[uid] = n;
        return kEvEffect;
    }
    Row& r = it->second;
    const std::string p = kind == kPlayer ? prof : std::string();
    if (r.pend == kind && r.pendProf == p && heard >= r.pendBase)
    {
        r.kind = kind; r.prof = p; r.faction = r.pendFaction; r.num = ++t->top; r.held = 1; PendDrop(&r);   /* a number no record can carry yet */
        return kEvEffect;
    }
    if (r.kind == kind && r.prof == p)
    {
        if (r.held != 0 || heard < r.num) return kEvNone;
        r.held = 1;
        return kEvConfirmed;
    }
    if (kind == kPlayer && heard >= r.num && r.pend == kNone)
    {   /* his own record names him, written by a game that knew the row: the transfer message was lost */
        r.kind = kPlayer; r.prof = p; r.faction.clear(); r.num = ++t->top; r.held = 1;
        return kEvEffect;
    }
    return kEvNone;
}
/* no stored record of the row's holder has him with his body any more: not confirmed until one does, so no other copy of him is taken
   out meanwhile. The number stays: nobody else holds him by this */
inline bool Unhold(Table* t, unsigned int uid)
{
    std::map<unsigned int, Row>::iterator it = t->rows.find(uid);
    if (it == t->rows.end() || it->second.held == 0 || (it->second.kind != kWorld && it->second.kind != kPlayer)) return false;
    it->second.held = 0;
    return true;
}
/* he died: the row stays, so no older record brings him back in another player's squad. reporter: the profile whose game saw it - only
   the holder's, or the one he is on his way to, is believed; prof becomes the reporter's, whose records hold his body. inWorld 1: he died
   in the world before a world record written since he came there held him (a dismissal on its way, or the world has him again and he is not
   confirmed) - nobody's record brings him back (prof "") */
inline bool Died(Table* t, unsigned int uid, const std::string& reporter, int inWorld)
{
    std::map<unsigned int, Row>::iterator it = t->rows.find(uid);
    if (it == t->rows.end() || it->second.kind == kDead || reporter.empty()) return false;
    Row& r = it->second;
    const bool holder = r.kind == kPlayer && r.prof == reporter, receiver = r.pend == kPlayer && r.pendProf == reporter;
    const bool world = (holder && r.pend == kWorld) || (r.kind == kWorld && r.held == 0 && r.pend == kNone);
    if (inWorld != 0 ? !world : (!holder && !receiver)) return false;
    r.kind = kDead; r.prof = inWorld != 0 ? std::string() : reporter; r.num = ++t->top; r.held = 1; PendDrop(&r);
    return true;
}
/* the game itself discarded the world squad he stood in. Only a transfer to the world that took effect: a pending one leaves him where
   he stood */
inline bool Discarded(Table* t, unsigned int uid)
{
    std::map<unsigned int, Row>::iterator it = t->rows.find(uid);
    if (it == t->rows.end() || it->second.kind != kWorld || it->second.held == 0 || it->second.pend != kNone) return false;
    it->second.kind = kGone; it->second.num = ++t->top;
    return true;
}
/* a player's records were deleted with the player: people he held are gone with them, transfers to him are dropped. Returns the rows changed */
inline int ProfileDeleted(Table* t, const std::string& prof)
{
    int n = 0;
    for (std::map<unsigned int, Row>::iterator it = t->rows.begin(); it != t->rows.end(); ++it)
    {
        Row& r = it->second;
        if (r.pend == kPlayer && r.pendProf == prof) { PendDrop(&r); r.num = ++t->top; if (r.kind == kWorld) r.held = 0; ++n; }   /* no world squad has written him since he left it */
        if (r.kind == kPlayer && r.prof == prof)
        {
            if (r.pend != kNone) continue;   /* the transfer still decides: his records may hold him already */
            r.kind = kGone; r.prof.clear(); r.held = 1; r.num = ++t->top; ++n;
        }
    }
    return n;
}
/* 1 = a stored world record written with `heard` that still lists him is older than his confirmed player holder: he is taken off it */
inline int WorldDrops(const Row* r, Num heard) { return (r != 0 && r->kind == kPlayer && r->held != 0 && r->pend != kWorld && heard < r->num) ? 1 : 0; }

/* ---- a world squad's delete that waits: somebody it lists is on his way to a player ---- */
/* 1 = this listed person's row (0: he has none) makes the delete wait: he is on his way to a player, or he is back in the world, not
   confirmed there, and no other stored record lists him (elsewhere 0) - this record is the only one that has him. The wait ends when a
   record that has him lands (confirmed), when his death is reported, or when the squad is written again (DeleteStep) */
inline int DeleteWaitsFor(const Row* r, int elsewhere)
{
    if (r == 0) return 0;
    if (r->pend == kPlayer) return 1;
    return (r->kind == kWorld && r->held == 0 && elsewhere == 0) ? 1 : 0;
}
/* a delete just came: 1 = it reports this listed person's death. wipe: it says that the squad was wiped out and everybody its game lists is
   gone. claimed: the squad's stored record says he stood in it - one the server alone kept on the list while he was on his way to a player
   may live in another squad. Never somebody on his way to a player, nor one another record lists */
inline int DiedInWipe(const Row* r, int wipe, int elsewhere, int claimed)
{
    return (r != 0 && r->pend == kNone && wipe != 0 && claimed != 0 && DeleteWaitsFor(r, elsewhere) != 0) ? 1 : 0;
}
/* what becomes of a waiting delete now. It is carried out only while the table was read and the squad's stored list is known: with either
   missing nobody can say that nobody waits. out 1 = it is being carried out - its landing settles it, so its line stays till then. Dropped:
   the squad's record is gone already, or was written since the delete was judged (stale) */
enum { kDelWait = 0, kDelCarryOut = 1, kDelDrop = 2 };
inline int DeleteStep(int tableRead, int recordHere, int stale, int listKnown, int waits, int out)
{
    if (recordHere == 0) return out != 0 ? kDelWait : kDelDrop;
    if (stale != 0) return kDelDrop;
    return (out != 0 || tableRead == 0 || listKnown == 0 || waits != 0) ? kDelWait : kDelCarryOut;
}
struct HeldDelete { std::string fromName; std::vector<char> payload; };   /* payload: the delete, its base the version the record had when it was judged */
typedef std::map<std::string, HeldDelete> HeldDeletes;                    /* by squad record id */
const size_t kMaxHeldPayload = 4096;
inline std::string HeldText(const HeldDeletes& d)
{
    static const char* const kHex = "0123456789abcdef";
    std::string o = "sw-holder-deletes\t1\n";
    for (HeldDeletes::const_iterator it = d.begin(); it != d.end(); ++it)
    {
        o += "del\t" + it->first + "\t" + (TextOk(it->second.fromName) ? it->second.fromName : std::string()) + "\t";
        for (size_t i = 0; i < it->second.payload.size(); ++i) { const unsigned char c = (unsigned char)it->second.payload[i]; o += kHex[c >> 4]; o += kHex[c & 15]; }
        o += "\tend\n";
    }
    return o;
}
/* false = the head line is not this file's; a line that does not parse is counted in *bad and skipped */
inline bool HeldParse(const std::string& text, HeldDeletes* out, int* bad)
{
    HeldDeletes d;
    *bad = 0;
    size_t at = 0;
    bool head = false;
    std::vector<std::string> f;
    while (at < text.size())
    {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at);
        at = e + 1;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        if (line.empty()) continue;
        SplitTabs(line, &f);
        if (!head) { if (f.size() != 2 || f[0] != "sw-holder-deletes" || f[1] != "1") return false; head = true; continue; }
        if (f.size() != 5 || f[0] != "del" || f[4] != "end" || f[1].empty() || f[3].empty() || f[3].size() % 2 != 0 || f[3].size() > 2 * kMaxHeldPayload || d.count(f[1]) != 0) { ++*bad; continue; }
        HeldDelete h; h.fromName = f[2];
        bool ok = true;
        for (size_t i = 0; i < f[3].size() && ok; i += 2)
        {
            int v = 0;
            for (size_t k = 0; k < 2; ++k)
            {
                const char c = f[3][i + k];
                const int n = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
                if (n < 0) ok = false; else v = v * 16 + n;
            }
            h.payload.push_back((char)v);
        }
        if (!ok) { ++*bad; continue; }
        d[f[1]] = h;
    }
    if (!head) return false;
    out->swap(d);
    return true;
}

/* ---- the record field ---- */
struct Stamp
{
    Num heard;
    std::set<unsigned int> marked, claims;
    Stamp() : heard(0) {}
    bool Empty() const { return marked.empty() && claims.empty(); }
};
inline std::string StampText(const Stamp& s)
{
    std::string o = "h1;" + NumText(s.heard) + ";m";
    int k = 0;
    for (std::set<unsigned int>::const_iterator it = s.marked.begin(); it != s.marked.end(); ++it) o += (k++ ? "," : "") + NumText(*it);
    o += ";c"; k = 0;
    for (std::set<unsigned int>::const_iterator it = s.claims.begin(); it != s.claims.end(); ++it) o += (k++ ? "," : "") + NumText(*it);
    return o;
}
inline bool UidListParse(const std::string& s, std::set<unsigned int>* out)
{
    size_t at = 0;
    while (at < s.size())
    {
        size_t e = s.find(',', at);
        if (e == std::string::npos) e = s.size();
        Num v = 0;
        if (!NumParse(s.substr(at, e - at), &v) || v == 0 || v > 0xFFFFFFFFULL || out->size() >= kMaxStampUids) return false;
        out->insert((unsigned int)v);
        at = e + 1;
        if (e + 1 == s.size()) return false;   /* a comma with nothing after it */
    }
    return true;
}
/* false = not this field's form: *out is left empty, which claims nobody and marks nobody */
inline bool StampParse(const std::string& t, Stamp* out)
{
    *out = Stamp();
    Stamp s;
    if (t.compare(0, 3, "h1;") != 0) return false;
    const size_t a = t.find(';', 3);
    if (a == std::string::npos || !NumParse(t.substr(3, a - 3), &s.heard) || a + 1 >= t.size() || t[a + 1] != 'm') return false;
    const size_t b = t.find(';', a + 1);
    if (b == std::string::npos || b + 1 >= t.size() || t[b + 1] != 'c') return false;
    if (!UidListParse(t.substr(a + 2, b - a - 2), &s.marked) || !UidListParse(t.substr(b + 2), &s.claims)) return false;
    *out = s;
    return true;
}
inline int Claims(const Stamp& s, unsigned int uid) { return (s.claims.count(uid) != 0 && s.marked.count(uid) == 0) ? 1 : 0; }

/* ---- what one game sees of a row: no other player's profile id travels ---- */
enum { kSeeNone = 0, kSeeWorld = 1, kSeeYou = 2, kSeeOther = 3, kSeeDead = 4, kSeeGone = 5 };
enum { kFlagHeld = 1, kFlagReceiverHas = 2, kFlagWasYours = 4, kFlagReceiverGone = 8 };
struct View
{
    unsigned int uid;
    int          holder, pend;   /* kSee* */
    int          flags;
    Num          num;
    std::string  faction;
    View() : uid(0), holder(kSeeNone), pend(kSeeNone), flags(0), num(0) {}
    int Held() const { return (flags & kFlagHeld) != 0 ? 1 : 0; }
};
/* receiverHas: the pending receiver's game reported him on the connection it still has and began no load since; receiverGone: no game of
   the pending receiver is connected */
inline View ViewOf(const Row& r, const std::string& viewer, int receiverHas, int receiverGone = 0)
{
    View v;
    v.uid = r.uid; v.num = r.num; v.faction = r.faction;
    v.holder = r.kind == kWorld ? kSeeWorld : r.kind == kPlayer ? (r.prof == viewer ? kSeeYou : kSeeOther) : r.kind == kDead ? kSeeDead : r.kind == kGone ? kSeeGone : kSeeNone;
    v.pend = r.pend == kWorld ? kSeeWorld : r.pend == kPlayer ? (r.pendProf == viewer ? kSeeYou : kSeeOther) : kSeeNone;
    if (r.held != 0) v.flags |= kFlagHeld;
    if (receiverHas != 0 && v.pend == kSeeOther) v.flags |= kFlagReceiverHas;
    if (receiverGone != 0 && v.pend == kSeeOther) v.flags |= kFlagReceiverGone;
    if (r.kind == kDead && r.prof == viewer) v.flags |= kFlagWasYours;
    return v;
}
typedef std::map<unsigned int, View> Views;
inline const View* ViewIn(const Views& v, unsigned int uid) { const Views::const_iterator it = v.find(uid); return it != v.end() ? &it->second : 0; }
inline std::string ViewText(const View& v)
{
    static const char* kWord[6] = { "nobody", "the world", "this player", "another player", "dead", "gone" };
    char b[160];
    std::sprintf(b, "uid %u holder %s number %llu%s%s%s", v.uid, kWord[v.holder >= 0 && v.holder < 6 ? v.holder : 0], v.num, v.Held() ? " (held)" : "",
                 v.pend != kSeeNone ? ", on his way to " : "", v.pend != kSeeNone ? kWord[v.pend >= 0 && v.pend < 6 ? v.pend : 0] : "");
    return b;
}

/* ---- the load ---- */
/* 1 = another of this player's records of this load is the better claim on uid: it claims him with a number at or above the row's, or he is
   this player's and it claims him while this record does not, or with a later number. Only a record whose squad stands in this load is asked */
inline int BetterClaim(const View* v, const Stamp& mine, const Stamp& other, unsigned int uid)
{
    if (v == 0 || Claims(other, uid) == 0) return 0;
    if (other.heard >= v->num) return 1;
    return (v->holder == kSeeYou && (Claims(mine, uid) == 0 || other.heard > mine.heard)) ? 1 : 0;
}
/* one of this player's own squad records holds uid: kLoadKeep, kLoadTakeOut, or kLoadTakeOutMark (taken out of the load, and the copy
   goes on in this squad's record until the receiver's own record holds him).
   freshElsewhere: another of this player's records of this load is the better claim (BetterClaim) */
enum { kLoadKeep = 0, kLoadTakeOut = 1, kLoadTakeOutMark = 2 };
inline int LoadVerdict(const View* v, const Stamp& s, unsigned int uid, int freshElsewhere)
{
    if (v == 0 || v->holder == kSeeNone) return kLoadKeep;
    const int fresh = (Claims(s, uid) != 0 && s.heard >= v->num) ? 1 : 0;
    if (fresh != 0) return kLoadKeep;
    if (freshElsewhere != 0) return kLoadTakeOut;   /* below: a transfer to this player that no record of his claims by leaves him with the holder */
    if (v->holder == kSeeGone && v->pend == kSeeYou) return kLoadKeep;   /* this player's game reported him after his world squad was put away: no other record has him */
    if (v->holder == kSeeDead && s.marked.count(uid) != 0) return kLoadTakeOut;   /* the copy kept for a transfer is from before his death */
    if (v->holder == kSeeYou || (v->holder == kSeeDead && (v->flags & kFlagWasYours) != 0))
        return (v->holder == kSeeYou && v->pend == kSeeOther && (v->flags & kFlagReceiverHas) != 0) ? kLoadTakeOutMark : kLoadKeep;
    return v->Held() != 0 ? kLoadTakeOut : kLoadKeep;
}
/* what each own squad record of a load claims, by squad key. VerdictAt: LoadVerdict for the record of squad key among them */
typedef std::map<std::string, Stamp> Stamps;
inline int VerdictAt(const View* v, const Stamps& stamps, const std::string& key, unsigned int uid)
{
    if (uid == 0 || v == 0) return kLoadKeep;
    const Stamps::const_iterator own = stamps.find(key);
    const Stamp mine = own != stamps.end() ? own->second : Stamp();
    int fresh = 0;
    for (Stamps::const_iterator it = stamps.begin(); it != stamps.end(); ++it)
        if (it->first != key && BetterClaim(v, mine, it->second, uid) != 0) fresh = 1;
    return LoadVerdict(v, mine, uid, fresh);
}
/* the claims of every squad that does not stand in the load are dropped. The number dropped (0 = nothing changes) */
inline int StandsOnly(Stamps* stamps, const std::set<std::string>& stand)
{
    int n = 0;
    for (Stamps::iterator it = stamps->begin(); it != stamps->end(); )
        if (stand.count(it->first) == 0 && !it->second.claims.empty()) { stamps->erase(it++); ++n; } else ++it;
    return n;
}

/* ---- a game's transfers on their way ---- */
struct Out
{
    unsigned int uid;
    int          to;        /* kWorld, kPlayer (this player's), or kNone: he was given away - only his copy is kept, the receiver's game reports */
    std::string  faction;   /* the world faction he joined */
    int          giver;     /* a gift taken: the giver's slot; -1 none */
    Num          base;      /* the highest number heard when it was made */
    std::string  squad;     /* the own squad record his kept copy stands in, "" none */
    std::vector<char> copy; /* that record as it was with him */
    Out() : uid(0), to(kNone), giver(-1), base(0) {}
};
typedef std::map<unsigned int, Out> Outs;
/* the row answers the entry. Joined (kPlayer): he is this player's, nothing is pending AND a stored record of this player holds him - until
   then the kept copy of his old squad goes on - or he died. A row that says he is gone with his world squad does not answer: the report
   is sent again (OutAgain). Given away (kNone): another holder's stored record holds him, whatever number
   was heard when he left (the receiver's transfer is often heard first). Left for the world: the same by a later number */
inline int OutDone(const Out& o, const View& v)
{
    if (o.to == kPlayer)
        return ((v.holder == kSeeYou && v.pend == kSeeNone && v.Held() != 0) || (v.holder == kSeeDead && v.pend == kSeeNone && v.num > o.base)) ? 1 : 0;
    if (o.to == kNone) return (v.holder != kSeeYou && v.holder != kSeeNone && v.pend != kSeeYou && v.Held() != 0) ? 1 : 0;
    return (v.holder != kSeeYou && v.holder != kSeeNone && v.Held() != 0 && v.num > o.base) ? 1 : 0;
}
/* the server refused a transfer as older than a row this game had not heard, and the row still says otherwise: 1 = sent once more under
   the number heard now */
inline int OutAgain(const Out& o, const View& v)
{
    if (v.num <= o.base) return 0;
    if (o.to == kWorld) return (v.holder == kSeeYou && v.pend == kSeeNone) ? 1 : 0;
    return (o.to == kPlayer && v.holder != kSeeYou && v.pend != kSeeYou) ? 1 : 0;
}
/* he was given away (or a load kept him out for the receiver) and the receiver does not have him: 1 = this game puts him back from his kept
   copy - the receiver's game is gone before its record held him, or the transfer was dropped after he left */
inline int BackDue(const Out& o, const View& v)
{
    if (o.to != kNone || o.copy.empty() || v.holder != kSeeYou) return 0;
    return ((v.pend == kSeeOther && (v.flags & kFlagReceiverGone) != 0) || (v.pend == kSeeNone && v.num > o.base)) ? 1 : 0;
}
/* a person this game runs in its player's own squad: 1 = "he is this player's" is reported. o: his entry; first: the first look at him
   since he came into the squad or since the load */
inline int ReportMine(const View* v, const Out* o, int first)
{
    if (o != 0) return o->to != kPlayer ? 1 : 0;
    if (first == 0 || v == 0 || v->holder == kSeeNone) return 0;
    return (v->holder == kSeeYou && v->pend == kSeeNone) ? 0 : 1;
}
/* a row just heard about somebody who lives in this player's squad and whose hire nobody reported: 1 = it is reported now. The world holds
   him by the whole table (hired while this game had none), or his world squad was put away after he left it and he counts as gone */
inline int HireUnheard(const View& v, const Out* o, int whole)
{
    if (v.holder != kSeeGone && (v.holder != kSeeWorld || whole == 0)) return 0;
    return ReportMine(&v, o, 1);
}
/* a person left a world squad for this player: kMineNot = his holder is not the world (the usual road takes him off its list), kMineList = he
   was dismissed and no world record held him yet (reported; the usual road takes him off), kMineKept = reported, and the world record keeps
   him until the transfer took effect */
enum { kMineNot = 0, kMineList = 1, kMineKept = 2 };
inline int MineNow(const View* v, const Out* o)
{
    if (v != 0 && v->holder == kSeeWorld) return kMineKept;
    return (o != 0 && o->to == kWorld) ? kMineList : kMineNot;
}
/* the claims a record carries for a member who is there with his body: own 1 = this player's own squad, 0 = a world squad */
inline int ClaimedBy(int own, const View* v, const Out* o)
{
    if (o != 0) return own != 0 ? (o->to == kPlayer ? 1 : 0) : (o->to == kWorld ? 1 : 0);
    if (v == 0) return 0;
    const int me = own != 0 ? kSeeYou : kSeeWorld;
    return (v->holder == me || v->pend == me) ? 1 : 0;
}

/* THE FIELD OF A RECORD ABOUT TO BE WRITTEN. here: the uids in the squad with their bodies; mine: those of them this game runs as its
   player's; own 1 = this player's squad key, whose kept copies are marked too: bodyIn(entry) answers whether the entry's copy has him, and
   *kept takes the uids marked. A person who is here is never marked: he is written as a member */
template <class BodyIn>
inline Stamp StampMake(int own, const std::string& key, const std::vector<unsigned int>& here, const std::set<unsigned int>& mine, const Views& rows, const Outs& outs, Num heard,
                       const BodyIn& bodyIn, std::vector<unsigned int>* kept)
{
    Stamp s; s.heard = heard;
    for (size_t i = 0; i < here.size(); ++i)
    {
        const unsigned int u = here[i];
        const Outs::const_iterator o = outs.find(u);
        if (u != 0 && s.claims.size() < kMaxStampUids && (own == 0 || mine.count(u) != 0) && ClaimedBy(own, ViewIn(rows, u), o != outs.end() ? &o->second : 0) != 0) s.claims.insert(u);
    }
    for (Outs::const_iterator o = outs.begin(); own != 0 && o != outs.end(); ++o)
    {
        if (o->second.squad != key || o->second.copy.empty() || std::find(here.begin(), here.end(), o->first) != here.end() || s.marked.size() >= kMaxStampUids || !bodyIn(o->second)) continue;
        s.marked.insert(o->first);
        if (kept != 0) kept->push_back(o->first);
    }
    return s;
}

/* ---- the wire (little-endian), one message number both ways ---- */
/* up: a transfer; the whole table asked for; this game began a load (it has nobody until it says so again); a person this player dismissed
   died before a world record held him */
enum { kUpMove = 1, kUpAsk = 2, kDnRows = 3, kDnTable = 4, kUpLoad = 5, kUpDied = 6 };
struct Up { int kind; unsigned int uid; int to, giver; Num heard; std::string faction; Up() : kind(0), uid(0), to(0), giver(-1), heard(0) {} };
inline void PutB(std::vector<char>* b, unsigned int v) { b->push_back((char)(v & 0xFF)); }
inline void PutD(std::vector<char>* b, unsigned int v) { for (int i = 0; i < 4; ++i) PutB(b, v >> (8 * i)); }
inline void PutQ(std::vector<char>* b, Num v) { PutD(b, (unsigned int)(v & 0xFFFFFFFFULL)); PutD(b, (unsigned int)(v >> 32)); }
inline void PutT(std::vector<char>* b, const std::string& s) { const size_t n = s.size() <= kMaxText ? s.size() : 0; PutB(b, (unsigned int)n); b->insert(b->end(), s.begin(), s.begin() + (long)n); }
struct Cur
{
    const char* p; size_t n, at; bool bad;
    Cur(const char* d, size_t len) : p(d), n(len), at(0), bad(false) {}
    unsigned int B() { if (bad || at >= n) { bad = true; return 0; } return (unsigned char)p[at++]; }
    unsigned int D() { unsigned int v = 0; for (int i = 0; i < 4; ++i) v |= B() << (8 * i); return bad ? 0 : v; }
    Num Q() { const Num lo = D(); const Num hi = D(); return bad ? 0 : (lo | (hi << 32)); }
    std::string T() { const size_t k = B(); if (bad || k > kMaxText || n - at < k) { bad = true; return std::string(); } const std::string s(p + at, k); at += k; return s; }
};
inline std::vector<char> EncodeUp(const Up& u)
{
    std::vector<char> b;
    PutB(&b, kWireVersion); PutB(&b, (unsigned int)u.kind); PutD(&b, u.uid); PutB(&b, (unsigned int)u.to); PutB(&b, u.giver < 0 ? 255u : (unsigned int)u.giver); PutQ(&b, u.heard); PutT(&b, u.faction);
    return b;
}
inline bool DecodeUp(const char* p, size_t n, Up* out)
{
    Cur c(p, n);
    Up u;
    if (c.B() != kWireVersion) return false;
    u.kind = (int)c.B(); u.uid = c.D(); u.to = (int)c.B();
    const unsigned int g = c.B();
    u.giver = g == 255u ? -1 : (int)g; u.heard = c.Q(); u.faction = c.T();
    if (c.bad || c.at != n || !TextOk(u.faction)) return false;
    if (u.kind == kUpAsk || u.kind == kUpLoad) { if (u.uid != 0) return false; }
    else if (u.kind == kUpDied) { if (u.uid == 0 || u.to != 0 || u.giver >= 0) return false; }
    else if (u.kind != kUpMove || u.uid == 0 || (u.to != kWorld && u.to != kPlayer) || (u.to == kWorld && u.giver >= 0)) return false;
    *out = u;
    return true;
}
/* rows with the table's highest number; whole 1 = every row there is (kDnTable), 0 = changed rows. An index answer carries the same
   block as its tail */
inline void PutViews(std::vector<char>* b, const Views& v, Num top)
{
    PutQ(b, top); PutD(b, (unsigned int)v.size());
    for (Views::const_iterator it = v.begin(); it != v.end(); ++it)
    {
        const View& w = it->second;
        PutD(b, w.uid); PutB(b, (unsigned int)w.holder); PutB(b, (unsigned int)w.pend); PutB(b, (unsigned int)w.flags); PutQ(b, w.num); PutT(b, w.faction);
    }
}
inline bool GetViews(Cur* c, Views* out, Num* top)
{
    Views v;
    const Num t = c->Q();
    const unsigned int n = c->D();
    if (c->bad || n > kMaxRows) return false;
    for (unsigned int i = 0; i < n; ++i)
    {
        View w;
        w.uid = c->D(); w.holder = (int)c->B(); w.pend = (int)c->B(); w.flags = (int)c->B(); w.num = c->Q(); w.faction = c->T();
        if (c->bad || w.uid == 0 || w.holder > kSeeGone || w.pend > kSeeOther || w.flags > 15 || w.num > t || !TextOk(w.faction) || v.count(w.uid) != 0) return false;
        v[w.uid] = w;
    }
    *out = v; *top = t;
    return true;
}
inline std::vector<char> EncodeRows(const Views& v, Num top, int whole)
{
    std::vector<char> b;
    PutB(&b, kWireVersion); PutB(&b, whole != 0 ? (unsigned int)kDnTable : (unsigned int)kDnRows);
    PutViews(&b, v, top);
    return b;
}
inline bool DecodeRows(const char* p, size_t n, Views* v, Num* top, int* whole)
{
    Cur c(p, n);
    if (c.B() != kWireVersion) return false;
    const unsigned int k = c.B();
    if (c.bad || (k != (unsigned int)kDnRows && k != (unsigned int)kDnTable)) return false;
    if (!GetViews(&c, v, top) || c.at != n) return false;
    *whole = k == (unsigned int)kDnTable ? 1 : 0;
    return true;
}
/* what a game knows: the rows and the highest number heard. The number rises with changed rows only once the whole table was heard on
   this connection, so a row lost with an earlier one is never counted as heard */
struct Known
{
    Views rows;
    Num   top;
    int   whole;
    Known() : top(0), whole(0) {}
    void Take(const Views& v, Num t, int all)
    {
        if (all != 0) { rows = v; top = t; whole = 1; return; }
        for (Views::const_iterator it = v.begin(); it != v.end(); ++it)
        {
            const Views::const_iterator had = rows.find(it->first);
            if (had == rows.end() || had->second.num <= it->second.num) rows[it->first] = it->second;
        }
        if (whole != 0 && t > top) top = t;
    }
};

/* a log line's budget: the first 200 of a kind, then every 50th */
inline bool SayThis(long long n) { return n <= 200 || n % 50 == 0; }

}   /* namespace swholder */

#pragma once
// T-1429 s17: A CHARACTER KEEPS ITS IDENTITY NUMBER (the mod's uid) THROUGH ITS SQUAD'S SLEEP AND WAKE, A
// RELAUNCH AND ON EVERY GAME. The number travels INSIDE the squad's own stored record (the engine's .platoon file the world server
// keeps): at every write of that record the squad-state record (type 0x1E) carries one string field (coopown::kRecUidKeepKey, ownrec.h)
// listing, per member, the member's engine handle (serial + type - the handle the file gives the body on every game that loads it,
// identity.h) and its uid. When a body is adopted, a game that is the squad's registered writer (the world server's per-squad writer
// register, squadwriterreg.h) and finds the body's handle listed gives it the listed uid; otherwise the body waits, with no uid, until an
// event decides it: the record's arrival, a write of the squad here, the writer register's answer, the link going down or up, the end of
// the link's list, a game leaving, another game's UNLOAD, or the other game's SPAWN making the body its copy (or building a fresh copy,
// which retires the body) - never a clock (AdoptDecide, WaitBook, EventEndsWait).
//
// The pure half: the list's text form and its bounds, the list a write stores, the writer verdict and the adoption decision. No clock,
// no disk, no engine, no plugin state - the plugin (store.cpp, spawn.cpp) and the offline suite compile this same code.
//
// THE TEXT: "<serial>.<type>=<uid>;" per member, or "<serial>.<type>=<uid>@<keySerial>.<keyType>;" when the member's dialogue lock key
// (T-1575 F2495: "@<keySerial>.<keyType>.<keyIndex>" for a key minted with the handle's index, "S=;T=;I=" - the two-number form still reads)
// is known - the "S=<keySerial>;T=<keyType>" key its lock rows are filed under (dlglockwire.h KeyBook: the handle of the body the
// person's first game took from its world, which a later game's copy of the person need not share). Decimal, at most kMaxEntries
// members and kMaxText bytes. The key part is optional: an entry without it is whole, so a list written without key parts reads as it
// always did. No entry has a zero serial, a zero uid or a key part with a zero key serial; no handle and no uid is listed twice. A text
// that breaks any of that is not used at all (Decode false -> mint).
// T-1575 F2495 (design D3): the engine can give two members of one squad the same serial and type and tell them apart by the handle's
// index (a refugee step's move, T3357: serial 3136352512 at index 9 and 10). The member's key is therefore K = (serial, type, index)
// (container and container serial stay out - review-mmo2 item 7). An entry is written "<serial>.<type>.<index>=<uid>[@<ks>.<kt>];", in
// the members' order; the old form "<serial>.<type>=<uid>..." (no index) still reads, and a list may hold both. Rule 1: an old entry
// matches only the first member in scope with its serial + type (the only one, or the first twin in member order; a later twin is not
// listed and gets a uid of its own); an indexed entry matches only its exact K - one whose serial + type match and whose index differs is
// refused (kHowIndexDiffers: the body gets a new uid, never another person's). No K is listed twice, and an old entry is never listed
// beside another entry of the same serial + type.
#include <string>
#include <vector>
#include <cstdio>
#include <map>
#include <set>

namespace uidkeep {

const unsigned int kMaxEntries = 256;    // a squad's members (the plugin reads at most 512; a list past this is cut, never read past)
const size_t       kMaxText    = 19712;  // 256 entries of seven 10-digit numbers and their seven marks (77 bytes each); Encode stops before it (T-1575 F2495: was 14080, five numbers; the index and the key's index)
const unsigned int kNoKeyIndex = 0xFFFFFFFFu;   // T-1575 F2495: a key part without the index (an old key "S=;T=" - dlglockwire.h kNoKeyIndex)
const size_t       kWaitCap    = 256;    // bodies waiting with a row at once; past it a body waits without a row (WaitBook::fullHold)

struct Entry
{
    unsigned int serial, type, uid;
    unsigned int keySerial, keyType;   // the member's dialogue lock key (keySerial 0 = none listed)
    unsigned int index;   // T-1575 F2495: the handle's index (K = serial, type, index); read only when hasIndex
    int          hasIndex;   // 1 = an entry of K; 0 = an old entry (serial + type only, rule 1)
    unsigned int keyIndex;   // T-1575 F2495: the lock key's index ("@ks.kt.ki"); kNoKeyIndex = an old key "@ks.kt" (or no key)
    int          placeholder;   // T-1575 F2495 review fold 3: 1 = a member read only for the twins' places (a copy another game runs) - never written, never looked up
    Entry() : serial(0), type(0), uid(0), keySerial(0), keyType(0), index(0), hasIndex(0), keyIndex(kNoKeyIndex), placeholder(0) {}
    Entry(unsigned int s, unsigned int t, unsigned int u) : serial(s), type(t), uid(u), keySerial(0), keyType(0), index(0), hasIndex(0), keyIndex(kNoKeyIndex), placeholder(0) {}
    Entry(unsigned int s, unsigned int t, unsigned int u, unsigned int ks, unsigned int kt) : serial(s), type(t), uid(u), keySerial(ks), keyType(ks != 0 ? kt : 0), index(0), hasIndex(0), keyIndex(kNoKeyIndex), placeholder(0) {}
};
// T-1575 F2495: an entry of the full key K = (serial, type, index)
inline Entry Keyed(unsigned int s, unsigned int t, unsigned int i, unsigned int u, unsigned int ks = 0, unsigned int kt = 0, unsigned int ki = kNoKeyIndex)
{
    Entry x(s, t, u, ks, kt);
    x.index = i; x.hasIndex = 1;
    x.keyIndex = ks != 0 ? ki : kNoKeyIndex;
    return x;
}
inline bool SameK(const Entry& a, const Entry& b) { return a.serial == b.serial && a.type == b.type && a.hasIndex != 0 && b.hasIndex != 0 && a.index == b.index; }
inline bool SameST(const Entry& a, const Entry& b) { return a.serial == b.serial && a.type == b.type; }
// THE MEMBER'S PLACE AMONG ITS TWINS (rule 1): members in scope order; *rivals the members sharing member i's serial + type (itself
// included), the return how many of them come before it (0 = the first, or the only one)
inline size_t TwinPos(const std::vector<Entry>& members, size_t i, size_t* rivals)
{
    size_t before = 0, all = 0;
    for (size_t j = 0; j < members.size(); ++j)
    {
        if (!SameST(members[j], members[i])) continue;
        ++all;
        if (j < i) ++before;
    }
    if (rivals != 0) *rivals = all;
    return before;
}
// how a member's key met the list (Find): kHowExact its K listed; kHowOld an old entry and no twin; kHowOldTwinFirst an old entry, the
// first of two or more twins; kHowOldTwinLater an old entry, a later twin (not listed: a uid of its own); kHowIndexDiffers an entry of
// its serial + type under another index (refused: a uid of its own, never another person's); kHowNone nothing of its serial + type
// kHowIndexShift (review fold 1): an indexed entry under another index, but the list and the squad each hold ONE person of its serial + type -
// the same person, his index shifted (a reload or a load on another game): bound as the code before the index did (counted, said)
enum { kHowNone = 0, kHowExact = 1, kHowOld = 2, kHowOldTwinFirst = 3, kHowOldTwinLater = 4, kHowIndexDiffers = 5, kHowIndexShift = 6 };
inline const char* HowName(int h)
{
    return h == kHowExact ? "exact" : h == kHowOld ? "old" : h == kHowOldTwinFirst ? "old-twin-first" : h == kHowOldTwinLater ? "old-twin-later"
         : h == kHowIndexDiffers ? "index-differs-refused" : h == kHowIndexShift ? "index-shift" : h == kHowNone ? "none" : "?";
}
// THE ENTRY LISTED FOR A MEMBER (rule 1): k the member's key (k.hasIndex 0: its index is not known), pos / rivals as TwinPos gives them in
// the member's scope. Its exact K first; else an old entry of its serial + type, only for the first twin (pos 0); a member whose index is
// not known takes the one entry of its serial + type, only as the first twin. An indexed entry of its serial + type under another index
// is refused (0, *how kHowIndexDiffers). 0 = not listed.
inline const Entry* Find(const std::vector<Entry>& e, const Entry& k, size_t pos, size_t rivals, int* how = 0)
{
    if (how != 0) *how = kHowNone;
    if (k.serial == 0) return 0;
    const Entry* old = 0; const Entry* one = 0;
    int olds = 0, indexed = 0;
    for (size_t i = 0; i < e.size(); ++i)
    {
        if (!SameST(e[i], k)) continue;
        if (e[i].hasIndex == 0) { old = &e[i]; ++olds; continue; }
        if (k.hasIndex != 0 && e[i].index == k.index) { if (how != 0) *how = kHowExact; return &e[i]; }
        one = &e[i]; ++indexed;
    }
    if (k.hasIndex == 0 && old == 0 && indexed == 1) { old = one; olds = 1; indexed = 0; }   // the member's index unknown: the one entry, as an old one
    if (old != 0 && olds == 1)
    {
        if (pos != 0) { if (how != 0) *how = kHowOldTwinLater; return 0; }
        if (how != 0) *how = rivals > 1 ? kHowOldTwinFirst : kHowOld;
        return old;
    }
    if (k.hasIndex != 0 && old == 0 && indexed == 1 && rivals <= 1 && pos == 0) { if (how != 0) *how = kHowIndexShift; return one; }   // review fold 1: one listed, one member - his index shifted
    if (indexed != 0 && how != 0) *how = kHowIndexDiffers;
    return 0;
}
// T-1429 (F2601): THE ENTRY ANOTHER SQUAD'S LIST NAMES FOR A BODY'S HANDLE (store.cpp StoreUidListedElsewhere): k the body's full key
// (k.hasIndex 1). Its exact K; else an old entry (serial + type only) when it is the ONE entry of that serial + type in the list (rule 1:
// the only one is the first). Two or more entries of its serial + type (a placeholder twin counted), or only an indexed one under another
// index, name nobody. An entry of uid 0 or a placeholder is never taken. 0 = not listed.
inline const Entry* ElseFind(const std::vector<Entry>& e, const Entry& k)
{
    if (k.serial == 0 || k.hasIndex == 0) return 0;
    const Entry* old = 0;
    int same = 0;
    for (size_t i = 0; i < e.size(); ++i)
    {
        const Entry& x = e[i];
        if (!SameST(x, k)) continue;
        ++same;
        if (x.uid == 0 || x.placeholder != 0) continue;
        if (SameK(x, k)) return &x;
        if (x.hasIndex == 0) old = &x;
    }
    return (old != 0 && same == 1) ? old : 0;
}
// T-1629 (F2634): THE STORED TEMPLATE AGAINST A BODY'S. stored - the template a squad record stores for a list entry's person; body - the
// live body's template. 1 the same, 0 different, -1 either did not read
inline int TemplateSame(const std::string& stored, const std::string& body)
{
    return (stored.empty() || body.empty()) ? -1 : (stored == body ? 1 : 0);
}
// T-1629 (F2634): 1 = another squad's list entry matched to a body by its handle (serial + type, and the index for an entry that has one)
// names ANOTHER person - its stored template is not the body's (templateSame 0, TemplateSame). The game reuses serials, and serial +
// index together too, for people it makes at run time, so a handle match is not enough: the caller treats the entry as not listing the
// body (no hold, no adoption, no 'alive elsewhere', no 'listed elsewhere'), and the body takes the road of a body no record lists. A
// template that did not read on either side (-1) keeps the handle match
inline int ListedOther(int templateSame)
{
    return templateSame == 0 ? 1 : 0;
}
// T-1429 (F2601): 1 = a live body of save handle (s, t, i) is the person entry x names: an entry of K its exact K, an old entry (serial +
// type only) its serial + type (every twin matches; the caller counts them)
inline int HandleMatch(const Entry& x, unsigned int s, unsigned int t, unsigned int i)
{
    if (s == 0 || x.serial != s || x.type != t) return 0;
    return (x.hasIndex == 0 || x.index == i) ? 1 : 0;
}
// THE LINE OF A CORPSE WITH NO UID (store.cpp StoreDeadBodyNoUid): the caller takes that person off his squad's list for good, so whatever leaves
// a doubt names nobody. k the corpse's full key, others the squad's other members now. The one line of k's serial + type in the whole list - a
// second one, under another index or a placeholder, may be the person meant, as an index can shift at a load - that has a uid and matches k, and
// only while no other member has that serial + type. 0 = none
inline const Entry* DeadBodyLine(const std::vector<Entry>& e, const std::vector<Entry>& others, const Entry& k)
{
    if (k.serial == 0 || k.hasIndex == 0) return 0;
    for (size_t i = 0; i < others.size(); ++i) if (SameST(others[i], k)) return 0;
    const Entry* one = 0;
    for (size_t i = 0; i < e.size(); ++i)
    {
        if (!SameST(e[i], k)) continue;
        if (one != 0) return 0;
        one = &e[i];
    }
    if (one == 0 || one->uid == 0 || one->placeholder != 0) return 0;
    return HandleMatch(*one, k.serial, k.type, k.index) != 0 ? one : 0;
}
// 1 = that line's person is the corpse: the squad's record stores him with the corpse's template (templateSame 1, TemplateSame) and stores him
// dead (storedDead 1, ownrec.h RecordEntryDead). Different or not read, either one: 0, he stays listed. The template alone does not tell: a whole
// squad can be of one template
inline int DeadBodyTakes(int templateSame, int storedDead)
{
    return (templateSame == 1 && storedDead == 1) ? 1 : 0;
}
// T-1429 (F2601) review fold: 1 = list e (the squad record of a body found by its save handle) holds person u: an entry of uid u, or the
// entry for the body's full key k (its exact K, or the one entry of its serial + type) that is u's own - uid u, or a placeholder or uid 0
// (nobody else's). An entry of k under another uid is another person's: 0
inline int HandleListedFor(const std::vector<Entry>& e, const Entry& k, unsigned int u)
{
    if (u == 0) return 0;
    for (size_t i = 0; i < e.size(); ++i) if (e[i].uid == u && e[i].placeholder == 0) return 1;
    if (k.serial == 0 || k.hasIndex == 0) return 0;
    const Entry* old = 0;
    int same = 0;
    for (size_t i = 0; i < e.size(); ++i)
    {
        const Entry& x = e[i];
        if (!SameST(x, k)) continue;
        ++same;
        if (SameK(x, k)) return (x.uid == 0 || x.placeholder != 0) ? 1 : 0;
        if (x.hasIndex == 0) old = &x;
    }
    return (old != 0 && same == 1 && (old->uid == 0 || old->placeholder != 0)) ? 1 : 0;
}
// T-1575 F2495 (slave review MED): the index a uid list names person `uid` under when it is another index of the same serial + type than the
// body's live one - his index shifted, by his own identity (the uid the list binds him by). kNoShiftFrom none (not listed, the same index,
// another serial / type, an old entry, or uid 0)
const unsigned int kNoShiftFrom = 0xFFFFFFFFu;
inline unsigned int ShiftedFrom(const std::vector<Entry>& e, unsigned int uid, unsigned int serial, unsigned int type, unsigned int index)
{
    if (uid == 0) return kNoShiftFrom;
    for (size_t i = 0; i < e.size(); ++i)
        if (e[i].uid == uid) return (e[i].hasIndex != 0 && e[i].serial == serial && e[i].type == type && e[i].index != index) ? e[i].index : kNoShiftFrom;
    return kNoShiftFrom;
}
// the uid an entry of k's exact K names (an old k: the old entry of its serial + type) - no rule-1 reach, no index shift. 0 none
inline unsigned int ExactUid(const std::vector<Entry>& e, const Entry& k)
{
    for (size_t i = 0; i < e.size(); ++i)
        if (SameK(e[i], k) || (k.hasIndex == 0 && e[i].hasIndex == 0 && SameST(e[i], k))) return e[i].uid;
    return 0;
}
// the uid listed for a member (Find), 0 = not listed
inline unsigned int Lookup(const std::vector<Entry>& e, const Entry& k, size_t pos, size_t rivals)
{
    const Entry* x = Find(e, k, pos, rivals);
    return x != 0 ? x->uid : 0;
}
inline bool HasUid(const std::vector<Entry>& e, unsigned int uid)
{
    for (size_t i = 0; i < e.size(); ++i) if (e[i].uid == uid) return true;
    return false;
}
// appends x when it is whole, its uid is not listed yet (repeatUid 1: a former-members list, where one uid may stand under several
// handles - its uid may be listed), the list has room and its key is not listed: an entry of K is refused when its K is listed or an old
// entry of its serial + type is; an old entry is refused when any entry of its serial + type is. 1 = appended
inline int AddEntry(std::vector<Entry>* e, const Entry& x, int repeatUid = 0)
{
    if (x.serial == 0 || x.uid == 0 || e->size() >= kMaxEntries) return 0;
    if (repeatUid == 0 && HasUid(*e, x.uid)) return 0;
    for (size_t i = 0; i < e->size(); ++i)
    {
        const Entry& y = (*e)[i];
        if (!SameST(y, x)) continue;
        if (x.hasIndex == 0 || y.hasIndex == 0 || y.index == x.index) return 0;
    }
    e->push_back(x);
    if (x.keySerial == 0) { e->back().keyType = 0; e->back().keyIndex = kNoKeyIndex; }   // no key: no key type or key index either
    if (x.hasIndex == 0) e->back().index = 0;
    return 1;
}
// the members matched to the list (rule 1, Find in member order): each member's entry, else the member with uid 0 (*indexDiffers, when
// given, counts the members refused for an index that differs)
inline std::vector<Entry> MatchMembers(const std::vector<Entry>& members, const std::vector<Entry>& listed, int* indexDiffers = 0)
{
    std::vector<Entry> out;
    if (indexDiffers != 0) *indexDiffers = 0;
    for (size_t i = 0; i < members.size(); ++i)
    {
        size_t rivals = 0;
        const size_t pos = TwinPos(members, i, &rivals);
        int how = kHowNone;
        const Entry* f = Find(listed, members[i], pos, rivals, &how);
        Entry m = members[i];
        if (f != 0) { m.uid = f->uid; m.keySerial = f->keySerial; m.keyType = f->keyType; m.keyIndex = f->keyIndex; }
        else m.uid = 0;
        if (how == kHowIndexDiffers && indexDiffers != 0) ++*indexDiffers;
        out.push_back(m);
    }
    return out;
}

inline std::string Encode(const std::vector<Entry>& in, int repeatUid = 0)   // repeatUid: AddEntry's
{
    std::vector<Entry> e;
    for (size_t i = 0; i < in.size(); ++i) AddEntry(&e, in[i], repeatUid);
    std::string s;
    for (size_t i = 0; i < e.size(); ++i)
    {
        char b[96], h[40];
        if (e[i].hasIndex != 0) _snprintf(h, 39, "%u.%u.%u", e[i].serial, e[i].type, e[i].index);   // T-1575 F2495: K
        else _snprintf(h, 39, "%u.%u", e[i].serial, e[i].type);
        h[39] = 0;
        if (e[i].keySerial != 0 && e[i].keyIndex != kNoKeyIndex) _snprintf(b, 95, "%s=%u@%u.%u.%u;", h, e[i].uid, e[i].keySerial, e[i].keyType, e[i].keyIndex);   // T-1575 F2495: the key's index
        else if (e[i].keySerial != 0) _snprintf(b, 95, "%s=%u@%u.%u;", h, e[i].uid, e[i].keySerial, e[i].keyType);
        else _snprintf(b, 95, "%s=%u;", h, e[i].uid);
        b[95] = 0;
        if (s.size() + std::string(b).size() > kMaxText) break;   // never a text Decode refuses
        s += b;
    }
    return s;
}

// one decimal number at s[*at] up to the mark `end` or `alt` (alt 0 = `end` only; *got the mark found); false = no digits, more
// than 10, past 0xFFFFFFFF or not followed by either mark
inline bool NumAtOr(const std::string& s, size_t* at, char end, char alt, unsigned int* out, char* got)
{
    unsigned long long v = 0;
    size_t n = 0;
    while (*at < s.size() && s[*at] >= '0' && s[*at] <= '9')
    {
        if (++n > 10) return false;
        v = v * 10u + (unsigned long long)(s[*at] - '0');
        ++*at;
    }
    if (n == 0 || v > 0xFFFFFFFFull || *at >= s.size() || (s[*at] != end && (alt == 0 || s[*at] != alt))) return false;
    *got = s[*at];
    ++*at;
    *out = (unsigned int)v;
    return true;
}
// one decimal number at s[*at] up to the mark `end` (NumAtOr with no second mark)
inline bool NumAt(const std::string& s, size_t* at, char end, unsigned int* out)
{
    char got = 0;
    return NumAtOr(s, at, end, 0, out, &got);
}
// true = the text is a whole list (an empty text is an empty list); false = not used (out emptied). repeatUid: AddEntry's
inline bool Decode(const std::string& s, std::vector<Entry>* out, int repeatUid = 0)
{
    out->clear();
    if (s.size() > kMaxText) return false;
    size_t at = 0;
    while (at < s.size())
    {
        Entry x;
        char got = 0;
        char tg = 0;
        if (!NumAt(s, &at, '.', &x.serial) || !NumAtOr(s, &at, '=', '.', &x.type, &tg)) { out->clear(); return false; }
        if (tg == '.') { if (!NumAt(s, &at, '=', &x.index)) { out->clear(); return false; } x.hasIndex = 1; }   // T-1575 F2495: an entry of K; without it the old form
        if (!NumAtOr(s, &at, ';', '@', &x.uid, &got)) { out->clear(); return false; }
        char kg = 0;
        if (got == '@' && (!NumAt(s, &at, '.', &x.keySerial) || !NumAtOr(s, &at, ';', '.', &x.keyType, &kg) || x.keySerial == 0)) { out->clear(); return false; }   // a key part is whole or the list is not used
        if (got == '@' && kg == '.' && (!NumAt(s, &at, ';', &x.keyIndex) || x.keyIndex == kNoKeyIndex)) { out->clear(); return false; }   // T-1575 F2495: "@ks.kt.ki" - the key's index
        if (AddEntry(out, x, repeatUid) != 1) { out->clear(); return false; }   // a zero, a repeat or past the cap: the list is not this game's to guess at
    }
    return true;
}

// A PERSON LEFT THE SQUAD (a hire or a recruit took them into a player's squad): the stored list's text without the entry for uid.
// 1 = removed (*out the list without it, empty when it was the only entry; *gone, when given, the removed entry - its handle names the
// person's character in the record); 0 = uid 0 or not listed; -1 = the text is not a whole list (Decode false). On 0 and -1 *out is the
// text unchanged and *gone is left as it was.
inline int RemoveUid(const std::string& text, unsigned int uid, std::string* out, Entry* gone = 0)
{
    *out = text;
    std::vector<Entry> e;
    if (!Decode(text, &e)) return -1;
    if (uid == 0 || !HasUid(e, uid)) return 0;
    std::vector<Entry> kept;
    for (size_t i = 0; i < e.size(); ++i)
    {
        if (e[i].uid != uid) kept.push_back(e[i]);
        else if (gone != 0) *gone = e[i];
    }
    *out = Encode(kept);
    return 1;
}

// MAY THIS GAME WRITE THE PERSON WHO LEFT OUT OF THE SQUAD'S RECORD HERE (store.cpp StoreUidKeepLeft): 1 = yes - this game's owner field
// is known (meKnown), the record's owner field is this game's (ownerMine), no other game runs the squad (otherRuns 0) and the world server
// has not refused this game's writes of it (refusedHere 0). 0 = no: the record is left to its writer, whose next write lists only the
// members it runs (ForWrite).
inline int LeftWriter(int meKnown, int ownerMine, int otherRuns, int refusedHere)
{
    return (meKnown != 0 && ownerMine != 0 && otherRuns == 0 && refusedHere == 0) ? 1 : 0;
}

// THE SQUAD'S GONE LIST (store.cpp g_setGone): uid goes on squad wid's list. 1 = on it (now, *added 1, or before), 0 = refused - no name,
// no uid, or cap people already listed. The list rides the next set THIS game sends of the squad.
inline int GoneListAdd(std::map<std::string, std::set<unsigned int> >* lists, const std::string& wid, unsigned int uid, size_t cap, int* added)
{
    if (added != 0) *added = 0;
    if (lists == 0 || wid.empty() || uid == 0) return 0;
    std::set<unsigned int>& g = (*lists)[wid];
    if (g.count(uid) != 0) return 1;
    if (g.size() >= cap) return 0;
    g.insert(uid);
    if (added != 0) *added = 1;
    return 1;
}
// A GONE PERSON'S ROAD to the world server (store.cpp StoreSetGoneNote), by the same writer test as a person who left by a hire (LeftWriter):
// kGoneWriter - this game writes the squad's record: its next write no longer lists him and carries his gone entry, so the world server
// recycles him. kGoneNotWriter - the record is left to its writer, as the hire road leaves it: that game's next write lists only the members
// it runs, so the world server books him an orphan (personrec.h Landed / Orphan, recycled after kOrphanKeepSec); the entry stays filed here
// and goes with any later set this game sends of the squad. kGoneRefused - not filed (no name, no uid, or the list full).
enum { kGoneRefused = 0, kGoneWriter = 1, kGoneNotWriter = 2 };
inline int GoneRoute(int filed, int writer) { return filed == 0 ? (int)kGoneRefused : (writer != 0 ? (int)kGoneWriter : (int)kGoneNotWriter); }

// THE STAMP A REWRITE OF A SQUAD'S RECORD CARRIES - the heartbeat's rule (store.cpp, the heartbeat's record build: max(now, last + 1)):
// now, or one past the stamp the record here has (hadLast 1) when that stamp is now or later. The world server keeps a record only when
// its stamp is newer than the one it holds, and the stamp here never moves back.
inline long long StampAfter(long long now, int hadLast, long long last)
{
    return (hadLast != 0 && last >= now) ? last + 1 : now;
}

// THE LIST A WRITE STORES. live: the squad's members as read now (handle and uid; uid 0 = not numbered here yet); membersRead 0 = the
// squad's people could not be read (asleep, or the read failed) - the list the record had goes on unchanged. Otherwise one entry per
// member: its uid here, else the uid the record listed for its handle (a body woken but not adopted yet - waiting - keeps its number), and its
// lock key: the key the record listed for its handle, else the key this game holds for it (live) - the key is minted once, by the
// person's first game, and kept: a game that adopted the body before the list reached it holds the body's own handle as its key, and
// that key never replaces the listed one (the person's rows stay under the key they were filed under); members gone from the squad
// drop out.
inline std::vector<Entry> ForWrite(const std::vector<Entry>& live, int membersRead, const std::vector<Entry>& prior)
{
    std::vector<Entry> e;
    if (membersRead == 0) { for (size_t i = 0; i < prior.size(); ++i) AddEntry(&e, prior[i]); return e; }
    for (size_t i = 0; i < live.size(); ++i)
    {
        if (live[i].placeholder != 0) continue;   // review fold 3: a copy another game runs - its place counted, never written
        size_t rivals = 0;
        const size_t pos = TwinPos(live, i, &rivals);
        const Entry* p = Find(prior, live[i], pos, rivals);   // T-1575 F2495: rule 1 - twins keep their own entries
        const unsigned int u = live[i].uid != 0 ? live[i].uid : (p != 0 ? p->uid : 0);
        const bool keyListed = p != 0 && p->keySerial != 0;
        Entry x = live[i];
        x.uid = u;
        x.keySerial = keyListed ? p->keySerial : live[i].keySerial;
        x.keyType = keyListed ? p->keyType : live[i].keyType;
        x.keyIndex = keyListed ? p->keyIndex : live[i].keyIndex;   // T-1575 F2495: the key keeps its own form (an old key stays "S=;T=")
        AddEntry(&e, x);
    }
    return e;
}

// T-1552g (F2534): A LISTED PERSON WITH NO BODY HERE STAYS ON THE SQUAD'S LIST. A person the stored list names whom no member read now
// takes is kept (kListKeep) unless a body of his is in this game (bodyHere 1: he stands in another squad here) or the squad's gone list
// names him (gone 1: he died, or left for good by a hire or a recruit) - kListDrop. Group membership lives in the stored record, apart
// from who runs each member: a game that sees only some of the squad (a take-over, a partial copy) never drops the rest.
enum { kListDrop = 0, kListKeep = 1 };
inline int ListedKeep(unsigned int uid, int bodyHere, int gone) { return (uid != 0 && bodyHere == 0 && gone == 0) ? (int)kListKeep : (int)kListDrop; }
// THE LIST A SQUAD WRITE STORES WITH THE PEOPLE AWAY KEPT (store.cpp UkWriteList): ForWrite, then each prior entry its result does not
// hold that ListedKeep keeps, in the prior list's order after the members (his entry as the list had it). bodyHere: the listed uids with
// a body in this game; gone: the squad's gone list. *kept = the uids added back. Members not read (membersRead 0): ForWrite's carried list.
inline std::vector<Entry> ForWriteKeep(const std::vector<Entry>& live, int membersRead, const std::vector<Entry>& prior,
                                       const std::set<unsigned int>& bodyHere, const std::set<unsigned int>& gone, std::vector<unsigned int>* kept = 0)
{
    if (kept != 0) kept->clear();
    std::vector<Entry> e = ForWrite(live, membersRead, prior);
    if (membersRead == 0) return e;
    for (size_t i = 0; i < prior.size(); ++i)
    {
        const unsigned int u = prior[i].uid;
        if (u == 0 || HasUid(e, u)) continue;
        if (ListedKeep(u, bodyHere.count(u) != 0 ? 1 : 0, gone.count(u) != 0 ? 1 : 0) != kListKeep) continue;
        if (AddEntry(&e, prior[i]) == 1 && kept != 0) kept->push_back(u);
    }
    return e;
}

// IS THIS GAME THE SQUAD'S WRITER - the world server's writer register (squadwriterreg.h) granted it the squad on this link:
// kWriterGranted; kWriterOther - another game is listed as running it or the world server refused this game's writes; kWriterNobody -
// the world server holds no writer for it (nothing to grant: a record only this game has) or no world-server link (no grant can come);
// kWriterUnknown - not known yet (this game's take is out or not sent yet - the caller sends it - or this link's list of other games'
// squads has not ended)
enum { kWriterOther = 0, kWriterGranted = 1, kWriterNobody = 2, kWriterUnknown = -1 };
inline int WriterVerdict(int granted, int otherRuns, int refusedHere, int noWriter, int linkUp)
{
    if (otherRuns != 0 || refusedHere != 0) return kWriterOther;
    if (linkUp == 0 || noWriter != 0) return kWriterNobody;
    return granted != 0 ? kWriterGranted : kWriterUnknown;
}
// THE WRITER WHEN THIS GAME CAN SEND NO TAKE FOR THE SQUAD (store.cpp StoreUidKeepListed: not a world NPC squad, or no take basis):
// otherRuns - the writer register lists another game running it; otherHolds - another game runs people of it here or holds its recorded
// area (store.cpp SwOtherHolds). Another game: kWriterOther (that game's SPAWN or the register's answer ends the wait); else no game
// writes it: kWriterNobody
inline int NoTakeWriter(int otherRuns, int otherHolds)
{
    return (otherRuns != 0 || otherHolds != 0) ? kWriterOther : kWriterNobody;
}
// THE LIST READ WHILE THE RECORDS MAY STILL COME (a fresh joiner): listRead as UkListOf reads it (0: no record here or no list in it);
// recordHere: the squad has a record here; listWhole: this link's record feed has finished (store.cpp UkListWhole: its last PAGE_END,
// g_feedDoneLinkGen == g_linkGen; reset at each WELCOME and world load - not the squad notes' LIST END, which comes before any record);
// offlineLong: the feed not finished and the world-server link down longer than the list's grace (sqwreg::kOtherListGraceMs - no feed
// will finish on that link: the game plays on without one). No record here, the list not whole and not offline long: kListAwaited - the
// body waits for the record (its arrival, the feed's end or going offline long decides it). Once the list is whole an absent record is a
// new person; offline long before that it is a new person too, counted mintOfflineNoList (ListOfflineMint)
const int kListAwaited = -2;
inline int ListReadNow(int listRead, int recordHere, int listWhole, int offlineLong)
{
    return (listRead == 0 && recordHere == 0 && listWhole == 0 && offlineLong == 0) ? kListAwaited : listRead;
}
// 1 = the read is an absent record minted only because the game went offline long before the record feed finished (counted mintOfflineNoList)
inline int ListOfflineMint(int listRead, int recordHere, int listWhole, int offlineLong)
{
    return (listRead == 0 && recordHere == 0 && listWhole == 0 && offlineLong != 0) ? 1 : 0;
}

// WHAT MAKES THE LISTED UID ANOTHER BODY'S HERE, first match: a live registered body other than the one being decided, a uid table row
// not destroyed whose body is not that one (a retired body that may come back), another game runs the uid now. kBusyNone: none
enum { kBusyNone = 0, kBusyLiveBody = 1, kBusyMirrorRow = 2, kBusyOtherOwner = 3 };
inline int BusyWhy(int liveBody, int mirrorRow, int otherOwner)
{
    return liveBody != 0 ? kBusyLiveBody : mirrorRow != 0 ? kBusyMirrorRow : otherOwner != 0 ? kBusyOtherOwner : kBusyNone;
}
inline const char* BusyName(int k)
{
    return k == kBusyLiveBody ? "live body" : k == kBusyMirrorRow ? "mirror row" : k == kBusyOtherOwner ? "other owner" : k == kBusyNone ? "none" : "?";
}

enum { kUseListed = 1, kWait = 2, kMintNotListed = 10, kMintBusy = 11, kMintPlayer = 12, kMintUnreadFresh = 13 };   /* 13: owner 2110 (AdoptDecideFresh) */
const int kMintKinds = 4;   // the mint answers, kMintNotListed .. kMintUnreadFresh, in order
// THE ADOPTION DECISION - each person keeps one uid, and no body gets a uid before the event that decides it. playerFaction: the body is
// this game's own player's (0 no; anything else - also unreadable - keeps its own road). listRead: 1 the squad's record list was read
// (listed: the uid it lists for the body, 0 none), 0 no list or no record, -1 the record's bytes or its list did not read (store.cpp
// UkListOf; a body whose handle or squad id does not read is AdoptDecideRead's kNotYet and never comes here). writer:
// WriterVerdict. busyWhy: BusyWhy for the listed uid.
// A player's own person and a person the record does not list (a new person) are minted, never wait; another body here holding the listed
// uid: minted (counted). A record not here yet while the records may still come (kListAwaited, ListReadNow): the body waits for it. An
// unread record: the body waits for it, whoever writes the squad - this game too when it is granted the squad (owner decision 2104: never
// minted as a new person); the record's next arrival, this game's next write of it, the link and the end of the records list make the
// wait due (EventEndsWait, kWaitForRecord), and it is decided again then - until a fresh copy from the world server does not read either
// (owner decision 2110, AdoptDecideFresh: then a new person). The listed uid is taken when this game writes the squad, and when the
// world server says no game writes it (no body here uses the uid - the busy cases are decided first). The body waits while another game
// runs the person or writes the squad (that game's SPAWN makes this body its copy) and while the writer register has not answered.
inline int AdoptDecide(int playerFaction, int listRead, unsigned int listed, int writer, int busyWhy)
{
    if (playerFaction != 0) return kMintPlayer;
    if (listRead == kListAwaited) return kWait;
    if (listRead < 0) return kWait;
    if (listRead == 0 || listed == 0) return kMintNotListed;
    if (busyWhy == kBusyLiveBody || busyWhy == kBusyMirrorRow) return kMintBusy;
    if (busyWhy != kBusyNone) return kWait;
    if (writer == kWriterGranted || writer == kWriterNobody) return kUseListed;
    return kWait;
}
// A BODY WHOSE SQUAD DOES NOT READ (T-1552 T3294): a body not of this game's player (playerFaction 0) whose squad id did not read
// (squadRead 0: its handle, its squad or the squad's world id) - no event of a squad can end a wait for it, so it opens none: kNotYet,
// not adopted and no wait row; the sweep meets it again at its next tick and decides it once its squad reads. Else AdoptDecide
enum { kNotYet = 4 };   /* not 3: kUseListedOwn (F2440) is 3 */
inline int AdoptDecideRead(int playerFaction, int squadRead, int listRead, unsigned int listed, int writer, int busyWhy)
{
    if (playerFaction == 0 && squadRead == 0) return kNotYet;
    return AdoptDecide(playerFaction, listRead, listed, writer, busyWhy);
}
// T-1552s, OWNER DECISION 2110: THE WAIT FOR AN UNREAD RECORD ENDS AT A FRESH COPY THAT DOES NOT READ EITHER. how: AdoptDecideRead's
// answer; listRead: as AdoptDecide (-1 the record here does not read - not kListAwaited, a record still coming); freshUnread: a copy of
// the squad's record arrived from the world server after its people's wait began (a new arrival, or the copy the link's record feed
// delivered - store.cpp's RECV road, spawn.cpp UidKeepRecordArrived). writer: WriterVerdict for the squad. Both, and this game is the
// squad's registered writer or no game writes it: the body is minted as a new person (kMintUnreadFresh), so it saves and syncs again.
// Another game writes it, or the answer is on its way: it keeps waiting and takes the uids that game's new record lists when it
// arrives (a second set of uids is never made). No fresh copy yet: it waits (decision 2104). Any other answer stands.
// Re-check fold 1: "no game writes it" counts here only as the world server's own answer on a live link (linkUp 1 - WriterVerdict also
// gives kWriterNobody for a link that is down, and that is no answer); offline the body keeps waiting, and the link's return or the
// register's answer makes the wait due again (WaitBook events).
inline int AdoptDecideFresh(int how, int listRead, int freshUnread, int writer, int linkUp)
{
    return (how == kWait && listRead == -1 && freshUnread != 0 && (writer == kWriterGranted || (writer == kWriterNobody && linkUp != 0))) ? (int)kMintUnreadFresh : how;
}
// Re-check folds 2 / 3: THE ANSWER TO THE RECORD ASK (store.cpp HoFetchEnd for a key UkFetchAsk asked). judged: preload.h HoJudgeKeys's
// answer for the key (0 answered - a record came, 1 not held - the world server holds none, 2 cut - not covered, 3 the count did not
// add up); copyCame: a copy of the record was taken here since the ask. kAskNoCopy - only the world server's own "not held" (it holds no
// copy): no copy will come, so it stands for a fresh copy that does not read (the squad's writer mints, AdoptDecideFresh); kAskAgain - the
// key was cut: asked again; kAskDone - a copy came (its bytes were decided at receipt, FetchedDecide, parked or not, any version), or the
// answer is not trusted: the people keep waiting (asked again on the next link). "Answered with no copy taken" is not "no copy".
enum { kAskDone = 0, kAskNoCopy = 1, kAskAgain = 2 };
inline int AskAnswer(int judged, int copyCame)
{
    if (copyCame != 0) return kAskDone;
    if (judged == 2) return kAskAgain;
    return judged == 1 ? (int)kAskNoCopy : (int)kAskDone;
}
// A COPY FROM THE WORLD SERVER IS DECIDED FROM ITS BYTES AT RECEIPT (store.cpp UkFetchedFromBytes, at ApplyRemoteRecord's start - before
// a set is parked for a person another squad owns, and before the 'not newer' drop). heldListRead: UkListOf for the copy held here (1
// reads, 0 none, -1 does not read); fetchedRead: the arrived record's own list (a set's: its shell's) - 1 reads, 0 the record carries
// none, -1 does not read. While the held list reads the arrival takes the ordinary road (kFetchedNone). Else the arrival, at any
// version, is the fresh copy: its list read (or no list) is used for the waiting people now (kFetchedUseList - parking delays only the
// set's other data), one that does not read lets the squad's writer mint them (kFetchedUnread, AdoptDecideFresh)
enum { kFetchedNone = 0, kFetchedUseList = 1, kFetchedUnread = 2 };
inline int FetchedDecide(int heldListRead, int fetchedRead)
{
    if (heldListRead != -1) return kFetchedNone;
    return fetchedRead < 0 ? (int)kFetchedUnread : (int)kFetchedUseList;
}
// T-1552s: AN ASKED COPY AT THE VERSION HELD MENDS AN UNREAD LIST. asked: this game asked the world server for the squad's record because
// its list here does not read while people of it wait (store.cpp UkFetchAsk, the records FETCH); heldListRead: UkListOf for the copy held;
// arrSeq / heldSeq: the version the copy arrived with and the version held (0 unknown). 1 = the copy is taken though it is not newer:
// asked, the held list does not read, and the copy is not older by version - the file here is damaged at the world server's own version.
inline int AskedCopyTakes(int asked, int heldListRead, unsigned long long arrSeq, unsigned long long heldSeq)
{
    return (asked != 0 && heldListRead == -1 && arrSeq != 0 && arrSeq >= heldSeq) ? 1 : 0;
}
inline const char* WhyName(int k)
{
    return k == kUseListed ? "listed" : k == kWait ? "waits" : k == kNotYet ? "not yet - its squad does not read" : k == kMintNotListed ? "the squad record does not list the body"
         : k == kMintBusy ? "the listed uid names another body here" : k == kMintPlayer ? "a player's own character"
         : k == kMintUnreadFresh ? "its record does not read, nor a fresh copy from the world server" : "?";
}
// T-1575 F2440: A PLAYER'S OWN CHARACTER KEEPS ITS UID ACROSS LAUNCHES, COMPUTERS AND RESTARTS. The player's own squad records
// (pp.squad.<part>, the records store that follows the player to any computer) carry the same list an NPC squad's record carries (Encode;
// ForWrite against the list the record carried before). OwnIndex holds, per own squad record, the list it carries: built from the records
// store when the records are taken before a load (store.cpp OwnUkIndexLoad) and replaced at each own write of the squad (OwnUkPut). The
// key is the engine handle (serial + type): a loaded body takes its handle from the file at every load, on any computer, and a body keeps
// its handle while it lives and while it lies dead; a bring-back (resurrect.cpp) makes a new character with a new handle - a new person
// here. Only the game that loads this player's own records reads the list, so a listed uid is taken only by the owning player's game (owner
// rule 1867); a listed uid another game runs now is refused and minted (kMintOwnOther).
enum { kUseListedOwn = 3, kMintOwnNotListed = 14, kMintOwnBusy = 15, kMintOwnUnread = 16, kMintOwnOther = 17 };
const int kMintOwnKinds = 4;   // the own mint answers, kMintOwnNotListed .. kMintOwnOther, in order
// THE ADOPTION DECISION FOR A BODY OF THIS GAME'S OWN PLAYER FACTION - never a wait. indexRead: OwnIndex::ReadState (1 every own record
// read, -1 at least one did not, 0 no index for this load). listed: the uid the index lists for the body's handle (0 none). busyWhy:
// BusyWhy for the listed uid. Listed and free: taken. Listed and another game runs it: refused, minted. Listed and another body here holds
// it: minted. Not listed: minted - a new person when every own record read, else counted unread (never guessed).
inline int AdoptDecidePlayer(int indexRead, unsigned int listed, int busyWhy)
{
    if (listed != 0)
    {
        if (busyWhy == kBusyOtherOwner) return kMintOwnOther;
        if (busyWhy != kBusyNone) return kMintOwnBusy;
        return kUseListedOwn;
    }
    return indexRead == 1 ? kMintOwnNotListed : kMintOwnUnread;
}
// the answer takes the listed uid (a squad record's, or the player's own records')
inline bool TakesListed(int how) { return how == kUseListed || how == kUseListedOwn; }
inline const char* OwnWhyName(int k)
{
    return k == kUseListedOwn ? "listed in the player's own records" : k == kMintOwnNotListed ? "the player's own records do not list the body"
         : k == kMintOwnBusy ? "the listed uid names another body here" : k == kMintOwnUnread ? "the player's own records did not all read"
         : k == kMintOwnOther ? "another game runs the listed uid" : "?";
}
// THE FORMER MEMBERS OF AN OWN SQUAD: the handle each person had in this squad when he left it, and his uid - carried by the squad's record
// beside its list (ownrec.h kRecFormerKey, the list's text form) so that a load of a save made before he left can tell that the person the
// save holds under that handle is the person a newer record holds under another (coopown::RosterLoadsElsewhere). A squad move can draw the
// person a new handle (F2509): his old handle is then in no record. At each write of the squad: an entry of the prior list whose handle
// the written list no longer gives to that uid (he left, or his handle changed) becomes a former entry; a former entry whose handle the
// written list gives, or whose handle a newer former entry takes, goes. One uid may hold several former entries under different handles
// (he left this squad twice, under two handles): a save made before his first leaving holds him under the oldest. Newest last; past
// kMaxFormer the oldest go. A death leaves a former entry too - it says only which uid that handle was, never where he is.
// FormerPrior gives the former members a write starts from; FormerFieldText the field's text it puts.
const size_t kMaxFormer = 64;
// the former members' text form (ownrec.h kRecFormerKey): the list's, one uid allowed under several handles
inline std::string EncodeFormer(const std::vector<Entry>& in) { return Encode(in, 1); }
inline bool DecodeFormer(const std::string& s, std::vector<Entry>* out) { return Decode(s, out, 1); }
inline std::vector<Entry> FormerForWrite(const std::vector<Entry>& priorFormer, const std::vector<Entry>& prior, const std::vector<Entry>& written)
{
    std::vector<Entry> left;
    for (size_t i = 0; i < prior.size(); ++i)
    {
        const Entry& p = prior[i];
        if (p.serial == 0 || p.uid == 0 || p.placeholder != 0 || HasUid(left, p.uid)) continue;
        bool stays = false;
        for (size_t j = 0; j < written.size() && !stays; ++j)
            if (written[j].uid == p.uid && SameST(written[j], p) && written[j].hasIndex == p.hasIndex && (p.hasIndex == 0 || written[j].index == p.index)) stays = true;
        if (!stays) left.push_back(p);
    }
    std::vector<Entry> out;
    for (int part = 0; part < 2; ++part)
    {
        const std::vector<Entry>& v = part == 0 ? priorFormer : left;
        for (size_t i = 0; i < v.size(); ++i)
        {
            const Entry& f = v[i];
            if (f.serial == 0 || f.uid == 0 || f.placeholder != 0) continue;
            bool drop = false;
            for (size_t j = 0; j < written.size() && !drop; ++j)   // the handle a member holds now
                if (SameST(written[j], f) && (written[j].hasIndex == 0 || f.hasIndex == 0 || written[j].index == f.index)) drop = true;
            if (part == 0)
                for (size_t j = 0; j < left.size() && !drop; ++j)   // a newer former entry of the same handle (the same uid under another handle stays)
                    if (SameST(left[j], f) && (left[j].hasIndex == 0 || f.hasIndex == 0 || left[j].index == f.index)) drop = true;
            if (drop) continue;
            Entry x = f;
            x.keySerial = 0; x.keyType = 0; x.keyIndex = kNoKeyIndex;   // the handle and the uid only
            out.push_back(x);
        }
    }
    if (out.size() > kMaxFormer) out.erase(out.begin(), out.begin() + (std::ptrdiff_t)(out.size() - kMaxFormer));
    return out;
}
// THE FORMER MEMBERS A WRITE STARTS FROM (store.cpp OwnUkPut): the index's (`index`) when this load read the record's field, or a write
// put it (known 1); else the field the record file carries now (fileText, "" none or not read), decoded - a load that did not read the
// record, or read a field that did not decode, must not have the next write drop the people it names. Returns 1 when fileText does not
// decode (*out empty): FormerFieldText then carries it unchanged while nobody new leaves.
inline int FormerPrior(int known, const std::vector<Entry>& index, const std::string& fileText, std::vector<Entry>* out)
{
    out->clear();
    if (known != 0 || fileText.empty()) { *out = index; return 0; }
    if (DecodeFormer(fileText, out)) return 0;
    out->clear();
    return 1;
}
// THE FORMER FIELD'S TEXT A WRITE PUTS: the former list's text; with nobody listed, the record file's field that did not decode
// (FormerPrior 1) unchanged; else "" (no field)
inline std::string FormerFieldText(const std::vector<Entry>& former, int bad, const std::string& fileText)
{
    if (!former.empty()) return EncodeFormer(former);
    return bad != 0 ? fileText : std::string();
}
// THE OWN INDEX: own squad record key -> the list it carries. Find asks the body's own squad's list first, then the others; two other
// lists naming the handle under two uids answer none (*conflict 1) - never a pick between them.
struct OwnIndex
{
    std::map<std::string, std::vector<Entry> > bySquad;
    std::map<std::string, std::vector<Entry> > formerBySquad;   // each own squad record's former members (FormerForWrite) as read or last written
    int built;            // 1 = built for this load (store.cpp OwnUkIndexLoad)
    long long unread;     // own squad records of this load that did not read, or whose list did not decode
    int fetchUnfinished;  // 1 = this load's fetch of the own records from the world server ended without finishing (the records here may be older or missing)
    std::set<std::string> readKeys;    // own squad records whose list read at the load (one carried, or none)
    std::set<std::string> diskAsked;   // own squad records whose stored list a write read from the records store (the index not built: AskDisk)
    std::set<std::string> formerKnown; // own squad records whose former members this load read (carried and decoded, or none) or a write put (SetFormer)
    OwnIndex() : built(0), unread(0), fetchUnfinished(0) {}
    void Reset() { bySquad.clear(); formerBySquad.clear(); built = 0; unread = 0; fetchUnfinished = 0; readKeys.clear(); diskAsked.clear(); formerKnown.clear(); }
    int ReadState() const { return built == 0 ? 0 : (unread != 0 || fetchUnfinished != 0) ? -1 : 1; }
    // 1 = a write of key keeps the uid its prior list names over a member's uid here (OwnForWrite priorStands): this load did not read key's
    // list - the index not built, the fetch unfinished, or key's record unread - so a member minted here was minted unread, never decided
    // against the list
    int PriorStands(const std::string& key) const { return (built == 0 || fetchUnfinished != 0 || (unread != 0 && readKeys.count(key) == 0)) ? 1 : 0; }
    // 1 = a write of key reads key's stored list from the records store first, once per load (store.cpp OwnUkPut): the index was not built
    // this load and holds no list for key
    int AskDisk(const std::string& key)
    {
        if (built != 0 || bySquad.count(key) != 0 || diskAsked.count(key) != 0) return 0;
        diskAsked.insert(key);
        return 1;
    }
    void SetSquad(const std::string& key, const std::vector<Entry>& e) { if (e.empty()) bySquad.erase(key); else bySquad[key] = e; }
    void Drop(const std::string& key) { bySquad.erase(key); formerBySquad.erase(key); }
    void SetFormer(const std::string& key, const std::vector<Entry>& e) { formerKnown.insert(key); if (e.empty()) formerBySquad.erase(key); else formerBySquad[key] = e; }
    int FormerKnown(const std::string& key) const { return formerKnown.count(key) != 0 ? 1 : 0; }
    const std::vector<Entry>& FormerOf(const std::string& key) const
    {
        static const std::vector<Entry> none;
        std::map<std::string, std::vector<Entry> >::const_iterator it = formerBySquad.find(key);
        return it != formerBySquad.end() ? it->second : none;
    }
    const std::vector<Entry>& Of(const std::string& key) const
    {
        static const std::vector<Entry> none;
        std::map<std::string, std::vector<Entry> >::const_iterator it = bySquad.find(key);
        return it != bySquad.end() ? it->second : none;
    }
    size_t Entries() const
    {
        size_t n = 0;
        for (std::map<std::string, std::vector<Entry> >::const_iterator it = bySquad.begin(); it != bySquad.end(); ++it) n += it->second.size();
        return n;
    }
    // T-1575 F2495: k the body's key, pos / rivals its place among its twins in its squad (TwinPos). Its exact K in its own squad's
    // list, then its exact K in the others (two others under two uids: none, *conflict 1); an old entry only when it is the one person
    // (one uid) of the body's serial + type across every list - its own squad's too; two uids: none, *conflict 1 - and the body is the
    // first twin (rule 1); an indexed entry under another index is refused (*how kHowIndexDiffers)
    const Entry* Find(const std::string& key, const Entry& k, size_t pos, size_t rivals, int* conflict, int* how = 0) const
    {
        if (conflict) *conflict = 0;
        if (how) *how = kHowNone;
        if (k.serial == 0) return 0;
        const std::vector<Entry>& mine = Of(key);
        if (k.hasIndex != 0)
            for (size_t i = 0; i < mine.size(); ++i) if (SameK(mine[i], k)) { if (how) *how = kHowExact; return &mine[i]; }
        const Entry* got = 0;
        if (k.hasIndex != 0)
            for (std::map<std::string, std::vector<Entry> >::const_iterator it = bySquad.begin(); it != bySquad.end(); ++it)
            {
                if (it->first == key) continue;
                for (size_t i = 0; i < it->second.size(); ++i)
                {
                    const Entry& x = it->second[i];
                    if (!SameK(x, k)) continue;
                    if (got != 0 && got->uid != x.uid) { if (conflict) *conflict = 1; return 0; }
                    if (got == 0) got = &x;
                }
            }
        if (got != 0) { if (how) *how = kHowExact; return got; }
        const Entry* old = 0;
        const Entry* one = 0;
        int indexed = 0;
        bool two = false, oneTwo = false, oneMine = false;
        for (std::map<std::string, std::vector<Entry> >::const_iterator it = bySquad.begin(); it != bySquad.end(); ++it)
            for (size_t i = 0; i < it->second.size(); ++i)
            {
                const Entry& x = it->second[i];
                if (!SameST(x, k)) continue;
                if (x.hasIndex == 0 || k.hasIndex == 0) { if (old != 0 && old->uid != x.uid) two = true; if (old == 0) old = &x; }
                else { if (one != 0 && one->uid != x.uid) oneTwo = true; if (one == 0) { one = &x; oneMine = it->first == key; } ++indexed; }
            }
        if (two) { if (conflict) *conflict = 1; return 0; }   /* two lists name the serial + type under two uids: none (the conflict rule) */
        if (k.hasIndex != 0 && indexed != 0)
        {   /* review fold 2: an indexed entry of its serial + type in any own squad - no old-entry fallback (that entry may be the other twin's) */
            if (old == 0 && !oneTwo && oneMine && rivals <= 1 && pos == 0) { if (how) *how = kHowIndexShift; return one; }   /* review fold 1: one person listed, one here - his index shifted; re-check N1: only from the body's OWN squad's list (another squad's entry may be his twin's - rivals counts only this squad) */
            if (how) *how = kHowIndexDiffers;
            return 0;
        }
        if (old != 0)
        {
            if (pos != 0) { if (how) *how = kHowOldTwinLater; return 0; }
            if (how) *how = rivals > 1 ? kHowOldTwinFirst : kHowOld;
            return old;
        }
        if (indexed != 0 && how) *how = kHowIndexDiffers;
        return 0;
    }
};
// THE LIST AN OWN WRITE STORES (store.cpp OwnUkPut): ForWrite, then a member whose handle the prior list names under another uid keeps the
// listed uid when priorStands 1 (OwnIndex::PriorStands - the member was minted unread, not decided against the list) or when heldHere names
// the listed uid for the member's handle (another body here with the same handle holds it: the member was minted kMintOwnBusy). A uid the
// list already carries for another handle is never written twice.
inline std::vector<Entry> OwnForWrite(const std::vector<Entry>& live, int membersRead, const std::vector<Entry>& prior, int priorStands, const std::vector<Entry>& heldHere)
{
    std::vector<Entry> e = ForWrite(live, membersRead, prior);
    if (membersRead == 0) return e;
    for (size_t i = 0; i < live.size(); ++i)
    {   /* review fold 3: the twins' places over the whole member list (placeholders included), as the bind counts them */
        if (live[i].placeholder != 0) continue;
        size_t rivals = 0;
        const size_t pos = TwinPos(live, i, &rivals);
        const Entry* p = Find(prior, live[i], pos, rivals);   // T-1575 F2495: rule 1
        size_t j = e.size();
        for (size_t q = 0; q < e.size() && j == e.size(); ++q) if (SameST(e[q], live[i]) && e[q].hasIndex == live[i].hasIndex && e[q].index == live[i].index) j = q;
        if (j == e.size() || p == 0 || p->uid == 0 || p->uid == e[j].uid) continue;
        const bool held = ExactUid(heldHere, live[i]) == p->uid;   /* heldHere names the member by its exact K (store.cpp OwnUkPut) */
        if ((priorStands == 0 && !held) || HasUid(e, p->uid)) continue;
        e[j].uid = p->uid;
    }
    return e;
}

// WHY A BODY WAITS (AdoptDecide kWait): for the record to read (or to arrive), for the writer register's answer, or for another game (it
// runs the person or writes the squad)
enum { kWaitForRecord = 1, kWaitForWriter = 2, kWaitForOtherGame = 3 };
inline int WaitWhyOf(int listRead, int writer, int busyWhy)
{
    if (listRead < 0) return kWaitForRecord;
    if (busyWhy != kBusyNone || writer == kWriterOther) return kWaitForOtherGame;
    return kWaitForWriter;
}
inline const char* WaitWhyName(int w)
{
    return w == kWaitForRecord ? "the record" : w == kWaitForWriter ? "the writer register's answer" : w == kWaitForOtherGame ? "another game (it runs the person or writes the squad)" : "?";
}
// THE EVENTS THAT MAKE A WAITING BODY DUE (WaitBook::Due): the squad's record arrived or this game wrote it, or the writer register answered
// for the squad (a grant, no writer, a refusal, another game runs it, ask again); kDueAll (WaitBook::AllDue): an event that can change the
// answer for any squad - the world-server link went down or came up, its list after the WELCOME ended, a game left the world (SLOT GONE),
// another game put a person away (UNLOAD), a destroyed body's note was lost (the queue full)
enum { kDueNone = 0, kDueRecord = 1, kDueWriter = 2, kDueAll = 3 };
// HOW A WAIT ENDED: decided after the record's event, decided after the writer's answer, adopted as the other game's copy (its SPAWN), or
// another end - the body turned a player's, was decided after an event of every squad (kDueAll) or with no event since its last wait, its
// squad went to sleep, the body was destroyed, another game's fresh copy retired it, another body took the address, the world ended
enum { kEndRecord = 0, kEndWriter = 1, kEndCopy = 2, kEndOther = 3 };
const int kEndKinds = 4;
// a wait ended by a decision (how != kWait): dueBy the event that made the row due (kDue*)
inline int WaitEndOf(int dueBy, int how)
{
    if (how == kMintPlayer) return kEndOther;
    return dueBy == kDueRecord ? kEndRecord : dueBy == kDueWriter ? kEndWriter : kEndOther;
}
inline const char* WaitEndName(int e)
{
    return e == kEndRecord ? "the squad's record" : e == kEndWriter ? "the writer register's answer" : e == kEndCopy ? "the other game's SPAWN (adopted as its copy)" : e == kEndOther ? "other" : "?";
}
// EVERY WAIT HAS AN EVENT THAT ENDS IT - the events, and which reasons each one can decide (EventEndsWait). The plugin's roads:
// kEvRecord - the squad's record arrived or this game wrote it (store.cpp: UidKeepWaitDue kDueRecord); kEvWriterAnswer - the writer
// register answered for the squad (SquadWriterArrive: kDueWriter); kEvLink - the world-server link went down or came up (SwOtherLinkTick,
// SwLinkNew: kDueAll); kEvListEnd - the records list became whole, this link's record feed finished (StoreFeedMarkerApply, its last
// PAGE_END: kDueAll), or the squad notes' LIST END made the writer list whole (SwNoteArrive: kDueAll); kEvSlotGone - a game left the
// world (SwNoteArrive SLOT GONE: kDueAll); kEvUnload - another game put a person away (net/session.cpp OnUnload: kDueAll); kEvSleep -
// the squad went to sleep here, on the main thread or off it (UidKeepWaitEndSquad, SwOffPutAwayDrainTick); kEvDestroyed - the engine
// destroyed the body (spawn.cpp RetireOnDestroy -> UidKeepNoteDestroyed); kEvCopy - the other game's SPAWN made the body its copy, or
// built a fresh copy and the body is retired (spawn.cpp AdoptExistingTwin, UkNoteCopyBuilt); kEvWorldEnd - the world's end; kEvRedecide -
// the body turned this game's player's or moved to another squad (SweepSkip: decided again at once)
enum { kEvRecord = 0, kEvWriterAnswer = 1, kEvLink = 2, kEvListEnd = 3, kEvSlotGone = 4, kEvUnload = 5, kEvSleep = 6, kEvDestroyed = 7,
       kEvCopy = 8, kEvWorldEnd = 9, kEvRedecide = 10 };
const int kEvKinds = 11;
// 1 = the event can end a wait for reason why (kWaitFor*): the record's wait ends on the record (its arrival or a write), the end of the
// list (a record still absent is a new person) and the link (down: nothing more comes); the writer's wait on the register's answer, the
// link and the end of the list; another game's wait on that game's SPAWN, its UNLOAD of the person, its leaving (SLOT GONE), the
// register's answer and the link. A body's sleep, its destruction, the world's end and its re-decision end any wait.
inline int EventEndsWait(int ev, int why)
{
    if (ev == kEvSleep || ev == kEvDestroyed || ev == kEvWorldEnd || ev == kEvRedecide) return (why >= kWaitForRecord && why <= kWaitForOtherGame) ? 1 : 0;
    if (why == kWaitForRecord) return (ev == kEvRecord || ev == kEvListEnd || ev == kEvLink) ? 1 : 0;
    if (why == kWaitForWriter) return (ev == kEvWriterAnswer || ev == kEvLink || ev == kEvListEnd || ev == kEvRecord) ? 1 : 0;
    if (why == kWaitForOtherGame) return (ev == kEvCopy || ev == kEvUnload || ev == kEvSlotGone || ev == kEvWriterAnswer || ev == kEvLink) ? 1 : 0;
    return 0;
}
// the due mark an event leaves on the rows it reaches (kDue*), kDueNone = the event ends the row instead (sleep, destruction, copy,
// world end) or decides it at once (re-decision)
// T-1552s, owner decision 2104: A SQUAD'S RECORD IS NOT WRITTEN WHILE IT WOULD DROP ITS PEOPLE'S UIDS. A write here builds the list from
// the people this game has numbered and the list the record carries (store.cpp UkPut); while the record does not read that list is empty.
// listRead: UkListOf for the squad (1 read, 0 no record or no list, -1 unread); membersRead: the write reads its live members (0: an
// asleep write - the created and lend saves - carries the record's list instead); recordWaiters: the bodies here waiting for the record
// (WaitBook::RecordWaiters); membersNoUid: live members of this game's with no uid yet (a body waiting without a row - the book full).
// kWriteRefusedCarry - the list it would carry does not read: the write would erase it and every member would be minted at the next wake;
// kWriteHeldWaiters - people wait for the record: held until they are decided (a record that reads again still holds until then);
// kWriteHeldUnnumbered - the record does not read and a live member has no uid; kWriteGoes - written. A record that never reads keeps the
// squad's changes unsaved here (StuckUnread says it).
enum { kWriteGoes = 0, kWriteHeldWaiters = 1, kWriteHeldUnnumbered = 2, kWriteRefusedCarry = 3 };
inline int RecordWriteHold(int listRead, int membersRead, int recordWaiters, int membersNoUid)
{
    if (listRead < 0 && membersRead == 0) return kWriteRefusedCarry;
    if (recordWaiters > 0) return kWriteHeldWaiters;
    if (listRead < 0 && membersNoUid > 0) return kWriteHeldUnnumbered;
    return kWriteGoes;
}
// 1 = a person without a number is known as somebody one other squad's record lists: exactly one record names his handle (records), that
// record does not store another template for him (templateSame: TemplateSame; ListedOther), and is of his squad's faction (factionSame). A
// template that did not read (-1) keeps him known: a squad's write stores a character only for the people who stand there, so the record goes
// on listing the others with no template
inline int ListedOnce(int records, int templateSame, int factionSame) { return (records == 1 && ListedOther(templateSame) == 0 && factionSame == 1) ? 1 : 0; }
// the words of the first record look line for one person: in - the record that lists him, seen - "uid@record" of each that does, stored - the
// template it stores for him, body - his own; refused - "uid@record=template" of the records whose entry for his handle is another person's,
// told when no record lists him. An empty template between the quotes did not read
inline std::string FirstLookWords(const std::string& in, const std::string& seen, const std::string& refused, const std::string& stored, const std::string& body)
{
    std::string i = in, s = seen, t = stored;
    const size_t at = refused.find('@'), eq = at == std::string::npos ? at : refused.find('=', at);
    if (seen.empty() && eq != std::string::npos) { i = refused.substr(at + 1, eq - at - 1); s = refused.substr(0, eq); t = refused.substr(eq + 1); }
    return "listed by " + (i.empty() ? std::string("-") : i) + ", records=" + (s.empty() ? std::string("none") : s) + ", stored template='" + t + "' body='" + body + "'";
}
// THE TEMPLATES KNOWN HERE FOR LISTED PEOPLE WHOM THE SQUAD'S FILE STORES NO CHARACTER OF (store.cpp g_ukKnown): squad id -> number -> his list
// entry and template, noted from the file before a write that leaves his character out. Asked only where the stored template does not read. A
// person goes when his squad's list, read again, does not name him by the same number and handle (Listed), with his squad's record (Drop) and
// with the world (Clear): never more rows than people on the lists here
struct KnownTemplates
{
    struct Row { Entry who; std::string tmpl; Row(const Entry& w, const std::string& t) : who(w), tmpl(t) {} };
    typedef std::map<unsigned int, Row> Rows;
    std::map<std::string, Rows> by;
    static bool Same(const Entry& a, const Entry& b) { return a.uid == b.uid && SameST(a, b) && a.hasIndex == b.hasIndex && (a.hasIndex == 0 || a.index == b.index); }
    std::string Of(const std::string& squad, const Entry& x) const   // "" not known
    {
        const std::map<std::string, Rows>::const_iterator s = by.find(squad);
        if (s == by.end()) return std::string();
        const Rows::const_iterator r = s->second.find(x.uid);
        return (r != s->second.end() && Same(r->second.who, x)) ? r->second.tmpl : std::string();
    }
    void Note(const std::string& squad, const Entry& x, const std::string& tmpl)
    {
        if (x.uid == 0 || x.placeholder != 0 || tmpl.empty()) return;
        Rows& r = by[squad];
        r.erase(x.uid); r.insert(std::make_pair(x.uid, Row(x, tmpl)));
    }
    void Listed(const std::string& squad, const std::vector<Entry>& e)
    {
        const std::map<std::string, Rows>::iterator s = by.find(squad);
        if (s == by.end()) return;
        for (Rows::iterator r = s->second.begin(); r != s->second.end(); )
        {
            bool on = false;
            for (size_t i = 0; i < e.size() && !on; ++i) on = Same(e[i], r->second.who);
            if (on) ++r; else s->second.erase(r++);
        }
        if (s->second.empty()) by.erase(s);
    }
    void Drop(const std::string& squad) { by.erase(squad); }
    void Clear() { by.clear(); }
};
// 1 = a squad's FIRST record is not written yet: there is no full record of it (hasRecord 0), NONE of its living people has a number, and
// every one is ListedOnce - second bodies of another squad's people, about to be removed: a record written now would keep a squad nobody is
// in. One person with a number, or one who is on no other record or on two: written - a squad nobody else's record holds must not go
// unsaved because a number never comes. living -1: the members did not read - written as well
inline int FirstWriteHold(int hasRecord, int living, int numbered, int listedOnce) { return (hasRecord == 0 && living > 0 && numbered == 0 && listedOnce == living) ? 1 : 0; }
// T-1552s review fold 1: A SQUAD STUCK ON AN UNREAD RECORD - its record here does not read (-1, not a record still coming) and this game
// is its granted writer: no write of this game can mend it and its people wait while they are awake. 1 = say it (once per squad), asked
// only while no fresh copy has come (a fresh copy that does not read either ends the wait - AdoptDecideFresh, owner 2110)
inline int StuckUnread(int listRead, int writer) { return (listRead == -1 && writer == kWriterGranted) ? 1 : 0; }
inline int EventDue(int ev)
{
    return ev == kEvRecord ? kDueRecord : ev == kEvWriterAnswer ? kDueWriter : (ev == kEvLink || ev == kEvListEnd || ev == kEvSlotGone || ev == kEvUnload) ? kDueAll : kDueNone;
}
// A LISTED HANDLE ALIVE HERE UNDER ANOTHER UID (store.cpp, each write of a squad's record): live as ForWrite reads it, prior the list the
// record carried. The count.
inline int ListedUnderOther(const std::vector<Entry>& live, const std::vector<Entry>& prior)
{
    int n = 0;
    for (size_t i = 0; i < live.size(); ++i)
    {
        if (live[i].uid == 0 || live[i].placeholder != 0) continue;
        size_t rivals = 0;
        const size_t pos = TwinPos(live, i, &rivals);
        const unsigned int l = Lookup(prior, live[i], pos, rivals);   // T-1575 F2495: rule 1
        if (l != 0 && l != live[i].uid) ++n;
    }
    return n;
}

// THE WAIT BOOK: the bodies waiting for an event, by address, with the handle serial they had when their wait began, their squad's id and
// a due flag. No row ends by time. A row is made due by an event of its squad (Due: the record's arrival, a write of it here, the writer
// register's answer); a row whose squad id did not read is made due by any squad's event; every row by an event of every squad (AllDue).
// A row ends at the body's decision, at its adoption as another game's copy (or its retirement for a fresh copy), at its squad's sleep
// (on the main thread or off it), at the body's destruction, at the world's end, and when the address holds a body with another handle.
// A full book never mints: a body that must wait and finds no room waits without a row (fullHold), and bodies without a row are decided
// again after the next event of any squad, or as soon as the book has room.
enum { kNoteFull = 0, kNoteNew = 1, kNoteAgain = 2 };
struct WaitBook
{
    struct Row { unsigned int serial, uid, since; int why, due; std::string wid; unsigned int index; std::string standsIn; Row() : serial(0), uid(0), since(0), why(0), due(0), index(0) {} };   /* T-1575 F2495: index - the handle's index; one handle is serial + index (sameHandle) */   /* uid: the uid the squad's record lists (the load gap asks by uid); since: the wait's start (the REPORT's oldest wait only); why: WaitWhyOf at its last wait; due: kDue* since its last wait */   /* T-1586 (T3452): standsIn - the squad the body stands in when its wait is noted under ANOTHER squad's id (wid: the record listing it, spawn.cpp AdoptExisting's else road); "" - wid is its own squad */
    std::map<const void*, Row> rows;
    int fullHold;   /* 1 = a body waits without a row (the book was full) and no event has come since */
    WaitBook() : fullHold(0) {}
    bool Full() const { return rows.size() >= kWaitCap; }
    // the body waits (again): its row is noted, not due. kNoteNew - a new row (*replaced 1 when a row of another handle at the address
    // ended); kNoteAgain - its row, re-armed; kNoteFull - no room: no row (fullHold set)
    int Note(const void* body, unsigned int serial, unsigned int index, const std::string& wid, unsigned int listedUid, int why, unsigned int nowMs, int* replaced = 0, const std::string& standsIn = std::string())
    {
        if (replaced != 0) *replaced = 0;
        std::map<const void*, Row>::iterator it = rows.find(body);
        if (it != rows.end() && it->second.serial == serial && it->second.index == index)
        { it->second.why = why; it->second.due = kDueNone; it->second.wid = wid; it->second.uid = listedUid; it->second.standsIn = standsIn; return kNoteAgain; }
        if (it != rows.end()) { rows.erase(it); if (replaced != 0) *replaced = 1; }
        if (Full()) { fullHold = 1; return kNoteFull; }
        Row r; r.serial = serial; r.index = index; r.since = nowMs; r.uid = listedUid; r.why = why; r.due = kDueNone; r.wid = wid; r.standsIn = standsIn; rows[body] = r;
        return kNoteNew;
    }
    // an event of squad wid (kind kDue*): its rows - and the rows whose squad did not read - are due; the bodies without a row are
    // decided again. The rows marked.
    int Due(const std::string& wid, int kind)
    {
        fullHold = 0;
        int n = 0;
        for (std::map<const void*, Row>::iterator it = rows.begin(); it != rows.end(); ++it)
            if (it->second.wid.empty() || it->second.wid == wid) { it->second.due = kind; ++n; }
        return n;
    }
    // an event of every squad (kDueAll): every row is due; the bodies without a row are decided again. The rows marked.
    int AllDue(int kind)
    {
        fullHold = 0;
        for (std::map<const void*, Row>::iterator it = rows.begin(); it != rows.end(); ++it) it->second.due = kind;
        return (int)rows.size();
    }
    // 1 = the row at this address is of this handle (serial + index, T-1575 F2495)
    bool SameHandle(const void* body, unsigned int serial, unsigned int index) const
    {
        std::map<const void*, Row>::const_iterator it = rows.find(body);
        return it != rows.end() && it->second.serial == serial && it->second.index == index;
    }
    // why the body at this address with this handle (serial + index) last waited, 0 = it has no row
    int WhyOf(const void* body, unsigned int serial, unsigned int index) const
    {
        std::map<const void*, Row>::const_iterator it = rows.find(body);
        return SameHandle(body, serial, index) ? it->second.why : 0;
    }
    // the event that made the body's row due, kDueNone = none since its last wait (or no row)
    int DueOf(const void* body, unsigned int serial, unsigned int index) const
    {
        std::map<const void*, Row>::const_iterator it = rows.find(body);
        return SameHandle(body, serial, index) ? it->second.due : kDueNone;
    }
    int Erase(const void* body) { return rows.erase(body) != 0 ? 1 : 0; }
    // the squad went to sleep here: its rows end - also the rows of bodies standing in it whose wait is noted under another squad's id
    // (standsIn, T-1586 T3452). The rows ended
    int EndSquad(const std::string& wid)
    {
        int n = 0;
        if (wid.empty()) return 0;
        for (std::map<const void*, Row>::iterator it = rows.begin(); it != rows.end(); )
            if (it->second.wid == wid || it->second.standsIn == wid) { rows.erase(it++); ++n; } else ++it;
        return n;
    }
    int Clear() { const int n = (int)rows.size(); rows.clear(); fullHold = 0; return n; }
    // 1 when a body waits to be registered under uid on this game's own road - the uid's body is on its way here. A body waiting because
    // another game runs the person (or writes its squad) does not: that game's SPAWN is what ends its wait, and holding it would deadlock
    int WaitingFor(unsigned int uid) const
    {
        if (uid == 0) return 0;
        for (std::map<const void*, Row>::const_iterator it = rows.begin(); it != rows.end(); ++it)
            if (it->second.uid == uid && it->second.why != kWaitForOtherGame) return 1;
        return 0;
    }
    // T-1552s (owner 2104): the bodies here waiting for squad wid's record to read (kWaitForRecord) - RecordWriteHold's count
    int RecordWaiters(const std::string& wid) const
    {
        int n = 0;
        if (wid.empty()) return 0;
        for (std::map<const void*, Row>::const_iterator it = rows.begin(); it != rows.end(); ++it) if (it->second.wid == wid && it->second.why == kWaitForRecord) ++n;
        return n;
    }
    // 1 when any body here waits with uid listed for it
    int HasUid(unsigned int uid) const
    {
        if (uid == 0) return 0;
        for (std::map<const void*, Row>::const_iterator it = rows.begin(); it != rows.end(); ++it) if (it->second.uid == uid) return 1;
        return 0;
    }
    // the longest wait now, ms (the REPORT; nothing decides by it)
    unsigned int OldestMs(unsigned int nowMs) const
    {
        unsigned int m = 0;
        for (std::map<const void*, Row>::const_iterator it = rows.begin(); it != rows.end(); ++it) { const unsigned int a = nowMs - it->second.since; if (a > m) m = a; }
        return m;
    }
};
// THE SWEEP'S SKIP (worldsync.cpp, the candidate scan): a body is not a candidate - and spends none of the sweep's passes - while it waits
// and no event has made it due. hasRow: a WaitBook row at its address; sameHandle: with its handle (another handle: another body, not
// waiting - the row ends); rowDue: the row is due; fullHold / bookFull: WaitBook's; ownFaction: this game's own player faction now (never
// waits: a waiting body recruited or bought is decided again at once); squadMoved: the body's squad now is not the squad its row was
// noted under (decided again at once: its new squad's record and writer decide it). A body with no row is skipped only while bodies wait
// without a row (the book full, no event since) - it is not this game's player's. 1 = skip
inline int SweepSkip(int hasRow, int sameHandle, int rowDue, int fullHold, int bookFull, int ownFaction, int squadMoved)
{
    if (hasRow != 0 && sameHandle != 0) return (rowDue != 0 || ownFaction != 0 || squadMoved != 0) ? 0 : 1;
    if (hasRow != 0) return 0;
    return (fullHold != 0 && bookFull != 0 && ownFaction == 0) ? 1 : 0;
}
// THE WAITING BODY WHEN ANOTHER GAME'S SPAWN BUILT A FRESH COPY OF ITS LISTED UID (spawn.cpp UkNoteCopyBuilt): the copy is the person here,
// so the waiting body is retired by the clean-up's own removal (kCopyRetire) - one person, one body. Kept: another handle at the address
// now (another body), a player's (this game's player faction, the watched character, or unreadable - never removed), a body registered
// under a uid by now, a body in a conversation this game's window shows (its owner, target or stored character, or unreadable:
// speech.cpp TalkWindowHolds), a body in a bed or a cage, carried or carrying (the pose unreadable too) - its wait ends all the same, counted.
enum { kCopyRetire = 1, kCopyKeepOther = 2, kCopyKeepPlayer = 3, kCopyKeepRegistered = 4, kCopyKeepPose = 5, kCopyKeepTalk = 6 };
inline int CopyRetiresWaiting(int sameHandle, int playerTied, int registered, int poseBusy, int talking)
{
    if (sameHandle == 0) return kCopyKeepOther;
    if (playerTied != 0) return kCopyKeepPlayer;
    if (registered != 0) return kCopyKeepRegistered;
    if (talking != 0) return kCopyKeepTalk;
    return poseBusy != 0 ? kCopyKeepPose : kCopyRetire;
}

// THE SET LAY'S HANDLE CHECK (store.cpp SetLay): what a body here waiting for its uid, with a handle the arriving set's shell lists, says about the listed person.
// kind: kHereNone no body here waiting for its uid with the handle; kHereWaiting one. hereWid: the squad that body is in here (empty: unknown).
// kLayElsewhere - it is in a squad other than the set's: the person is left out of the set's file, as a uid alive elsewhere is. 0 - he is laid.
enum { kHereNone = 0, kHereWaiting = 2 };
enum { kLayElsewhere = 1 };
inline int LayHandle(unsigned int listedUid, int kind, const std::string& hereWid, const std::string& setWid)
{
    if (kind == kHereNone || listedUid == 0) return 0;
    return (!hereWid.empty() && hereWid != setWid) ? kLayElsewhere : 0;
}

// THE YIELD (net/session.cpp OnSpawn): another game's SPAWN of a uid this game once ran is taken as a copy's when this game holds no body of
// it - none live under it and no retired row that may come back. 1 = yield
inline int SpawnYields(int ownedHere, int liveBody, int retiredMayReturn)
{
    return (ownedHere != 0 && liveBody == 0 && retiredMayReturn == 0) ? 1 : 0;
}

// T-1586 fold 2, re-check D1 (spawn.cpp UidKeepRowsHere): what one row held under a uid says of the person's body here. dead: marked retired;
// destroyed: its identity is finished; current: its object is the one the uid's map entry names now (SpawnedRawObject). A destroyed row
// says nothing; a retired one is put away; an unretired one is another row only when it is the current object - an old row at an earlier
// address is not the person's body.
enum { kRowKindNone = 0, kRowKindPutAway = 1, kRowKindOther = 2 };
inline int RowKind(int dead, int destroyed, int current)
{
    if (destroyed != 0) return kRowKindNone;
    if (dead != 0) return kRowKindPutAway;
    return current != 0 ? kRowKindOther : kRowKindNone;
}

// THE RELEASE ON THE RUNNER'S SPAWN (T-1508, net/session.cpp UidKeepReleaseOnWord, called from OnSpawn only): ownership changes on a
// SPAWN, never on a data message. ownedHere: the uid is in this game's own set; noBodyHere: the yield's 'no body here' (SpawnYields: none
// live, no put-away body that may come back); wasPlayer: the uid was ever this game's player character this session (spawn.cpp
// UidWasPlayerChar - owner 1867: a player's character is never handed to another game); reRegistered: LoadReRegistered for this uid.
// Not this game's: nothing to decide (OnSpawn goes on as any copy's); a body here: kept (the SPAWN is refused); a player character: kept,
// counted apart; not re-registered yet: the load gap - kept, the SPAWN held for its replay; else released - the sender is its owner.
enum { kWordNotOwn = 0, kWordKeep = 1, kWordRelease = 2, kWordLoadGap = 3, kWordPlayerKept = 4 };
inline int ReleaseOnWord(int ownedHere, int noBodyHere, int wasPlayer, int reRegistered)
{
    if (ownedHere == 0) return kWordNotOwn;
    if (noBodyHere == 0) return kWordKeep;
    if (wasPlayer != 0) return kWordPlayerKept;
    return reRegistered != 0 ? kWordRelease : kWordLoadGap;
}
// T-1586: the same words answer a TAKEN (net/session.cpp OnTaken, through the SPAWN's own release, UidKeepReleaseApply) - named for its line
inline const char* ReleaseWordName(int word)
{
    switch (word)
    {
    case kWordNotOwn: return "not this game's";
    case kWordKeep: return "a body of it is here";
    case kWordRelease: return "released";
    case kWordLoadGap: return "this world load has not re-registered this game's people yet";
    case kWordPlayerKept: return "it was this game's player character";
    default: return "unknown";
    }
}
// THE END OF A WORLD LOAD'S RE-REGISTRATION, FOR ONE UID (spawn.cpp UidKeepLoadReRegistered): gapClosed: the load gap has closed
// (LoadGapCloses); waitingForUid: a body waits to be registered under this very uid on this game's own road (WaitBook::WaitingFor - a body
// waiting for another game is not counted).
inline int LoadReRegistered(int gapClosed, int waitingForUid)
{
    return (gapClosed != 0 && waitingForUid == 0) ? 1 : 0;
}
// THE LOAD GAP CLOSES (worldsync.cpp, the adoption sweep): open from the process start and from each world teardown; closed at the first
// sweep pass that finds nothing left to adopt while a world is up and no load or teardown runs (worldUpNoLoad: !EngineWritesBlocked() -
// gameplay frames advance, the load depth is 0 - store.cpp g_loadDepth, raised across loadGame and resetGame -, no teardown). One rule for a
// save load, a new game, a new-game join and the first world of a process; a load that adopts nothing closes it too; an empty pass inside a
// load does not. 1 = it closes now.
inline int LoadGapCloses(int worldUpNoLoad, int nothingLeft, int closedAlready)
{
    return (closedAlready == 0 && worldUpNoLoad != 0 && nothingLeft != 0) ? 1 : 0;
}
// A SPAWN refused in the load gap is kept (one per uid, the newest wins) and, at each sweep pass that finds nothing left once the gap
// closed (net/session.cpp UidKeepHeldSpawnRetry), asked again: still the gap - kept; released or no longer this game's - queued again; a
// body here or a player character - dropped (its replay would only be refused, and spawnUidOwnRefused must read 0).
enum { kHeldSpawnKeep = 0, kHeldSpawnRequeue = 1, kHeldSpawnDrop = 2 };
inline int HeldSpawnAct(int word)
{
    return word == kWordLoadGap ? kHeldSpawnKeep : (word == kWordRelease || word == kWordNotOwn) ? kHeldSpawnRequeue : kHeldSpawnDrop;
}
// THE NEVER-RELEASE LIST (spawn.cpp g_everPlayerChar, owner 1867): mine: this game runs the uid; ownFaction: its body's faction is THIS
// game's own player faction (1), another faction (0), unreadable (-1); listed: the uid is on the list. Added when this game's own player
// faction holds it; removed when this game sees its body in another faction (a dismissal); else unchanged.
enum { kEverNone = 0, kEverAdd = 1, kEverLeave = 2 };
inline int EverPlayerStep(int mine, int ownFaction, int listed)
{
    if (ownFaction == 1) return (mine != 0 && listed == 0) ? kEverAdd : kEverNone;
    return (ownFaction == 0 && listed != 0) ? kEverLeave : kEverNone;
}
// THE HELD CONTEXT (T-1508 fold, F2359): the relayed-stream gate's answer for a message about a person this game still counts as its
// own. A CONTEXT (squad, town, house) for one it has no body of is HELD - not refused, not applied - one per uid, the newest wins, with
// its sender; every other kind, and any kind for a person with a body here, is refused as before. 1 = hold.
inline int GateHoldsContext(int isContext, int ownedHere, int noBodyHere)
{
    return (isContext != 0 && ownedHere != 0 && noBodyHere != 0) ? 1 : 0;
}
// What a SPAWN does with the CONTEXT held for its uid. haveHeld: one is held; sameSender: the SPAWN's sender is the held one's;
// word: ReleaseOnWord's answer for this SPAWN. Another sender's SPAWN: dropped. The sender's SPAWN released the person: applied (before
// the copy's squad is built). The load gap: kept for the SPAWN's replay. A body here or a player character: dropped - the person is this
// game's. Not this game's any more (left the own set by another road since): dropped as stale - the sender's later CONTEXTs pass the gate.
enum { kHeldNone = 0, kHeldApply = 1, kHeldKeep = 2, kHeldDropOurs = 3, kHeldDropOther = 4, kHeldDropStale = 5 };
inline int HeldContextAtSpawn(int haveHeld, int sameSender, int word)
{
    if (haveHeld == 0) return kHeldNone;
    if (sameSender == 0) return kHeldDropOther;
    return word == kWordRelease ? kHeldApply : word == kWordLoadGap ? kHeldKeep : (word == kWordKeep || word == kWordPlayerKept) ? kHeldDropOurs : kHeldDropStale;
}
inline const char* HeldActName(int a)
{
    return a == kHeldApply ? "applied - its sender's SPAWN released the person" : a == kHeldKeep ? "kept - the SPAWN came in the load gap"
         : a == kHeldDropOurs ? "dropped - the person is this game's (a body here, or a player character)" : a == kHeldDropOther ? "dropped - another sender's SPAWN"
         : a == kHeldDropStale ? "dropped - the person is no longer this game's" : "none";
}

// ANOTHER GAME RUNS THE UID NOW (net/session.cpp UidRunsElsewhereNow, the busy check's third answer). The owner record (g_owner) keeps its
// row through its owner's UNLOAD; a per-uid mark (g_ownerRunsNowhere) says the owner's last word put the person away. mine: this game
// runs the uid; ownerSlot: the recorded owner's player slot (-1 = no record or no player's slot); marked: the mark is on; mySlot: this
// game's own player slot (-1 = not known) - an owner record naming this player's own slot is never another game's. 1 = runs elsewhere
inline int RunsElsewhere(int mine, int ownerSlot, int marked, int mySlot = -1)
{
    return (mine == 0 && ownerSlot >= 0 && ownerSlot != mySlot && marked == 0) ? 1 : 0;
}
// WHAT A WORD DOES TO THE MARK
enum { kMarkKeep = 0, kMarkSet = 1, kMarkClear = 2 };
// the owner's UNLOAD: one that runs the person nowhere (cooplo::UnloadClearsGiven 1 - put away asleep, reloaded, retired) sets the mark;
// any other (the owner still runs the person) clears it
inline int MarkAfterUnload(int unloadClearsGiven) { return unloadClearsGiven == 1 ? kMarkSet : kMarkClear; }
// an owner record written: a NEW owner (a SPAWN, a release, this game taking it, an OWNER_MOVED hand-over, a ROSTER re-key) runs the
// person, so the mark clears; the SAME owner's record re-keyed (its link number to its player slot: PEER_SLOT) keeps it
inline int MarkAfterOwnerRecord(int sameOwner) { return sameOwner != 0 ? kMarkKeep : kMarkClear; }

/* WHICH SQUADS' LISTS TO ASK ABOUT A PERSON, so that a question about a few people does not look at every squad's file. byUid: a listed uid ->
   the squads whose list named it at a read or a write of this game. unread: the squads whose list did not read - each may name anybody, so they
   are asked every time; so a record that is no squad's (a box, a price list, a door), whose bytes never read as a squad's, may not come in
   here: src.Here leaves it out, or every question would look at each of those files. A squad is never taken out of byUid: whoever asks
   reads the list itself, so a squad too many costs one look and a squad too few would be a wrong answer. due: the squads whose list is
   still to be read again. squadOf: a squad file -> its squad */
struct ListIndex
{
    std::map<unsigned int, std::set<std::string> > byUid;
    std::set<std::string> unread, due;
    std::map<std::string, std::string> squadOf;
    /* the people a list names, a placeholder's uid too: the reader decides what a placeholder is to it */
    void Note(const std::string& id, const std::vector<Entry>& e) { for (size_t i = 0; i < e.size(); ++i) if (e[i].uid != 0) byUid[e[i].uid].insert(id); }
    /* the list in `file` was read for squad id: read < 0 it did not read */
    void Read(const std::string& id, const std::string& file, int read) { squadOf[file] = id; if (read < 0) unread.insert(id); else unread.erase(id); }
    /* the file was written, or a set that waited for it went: its squad's list is read again */
    void Written(const std::string& file) { const std::map<std::string, std::string>::const_iterator s = squadOf.find(file); if (s != squadOf.end()) due.insert(s->second); }
    /* the squads to ask about `uids`, in the order of their ids */
    void Listing(const std::set<unsigned int>& uids, std::set<std::string>* ids) const
    {
        *ids = unread;
        for (std::set<unsigned int>::const_iterator u = uids.begin(); u != uids.end(); ++u)
        {
            const std::map<unsigned int, std::set<std::string> >::const_iterator b = byUid.find(*u);
            if (b != byUid.end()) ids->insert(b->second.begin(), b->second.end());
        }
    }
    /* the lists still to be read, `most` of them at most and until src.Late() says that the time is up: one at least. src: Here(id) 1 = id is
       a squad and has a record with a file, Ask(id) asks for its list (ListAsk) */
    template<class Src> void ReadDue(size_t most, Src& src)
    {
        while (most != 0 && !due.empty())
        {
            const std::string id = *due.begin();
            due.erase(due.begin());
            if (src.Here(id) == 0) { unread.erase(id); continue; }   /* no record: no list */
            --most; src.Ask(id);
            if (src.Late() != 0) return;
        }
    }
    void Clear() { byUid.clear(); unread.clear(); due.clear(); squadOf.clear(); }
};
/* the list held for one squad: read 1 (e, maybe empty), 0 its record carries none, -1 it does not read; stamp and file: what it was read from */
struct ListHeld { unsigned long long stamp; std::string file; int read; std::vector<Entry> e; ListHeld() : stamp(~0ULL), read(0) {} };
/* THE LIST OF SQUAD id, whose record lies in `file`: read only when the file or its stamp is another than at the last read, and the index told.
   src: Stamp(file), 0 = none given; Load(id, k) reads k.file's list into k.read and k.e, 1 = the file's bytes came; Gone(file) 1 = there is no such
   file. Bytes that did not come from a file that is not gone: the list did not read - the answer is -1 and never 'no list', the squad is asked
   about everybody, and its file is read again at the next question */
template<class Src> int ListAsk(ListHeld& k, const std::string& id, const std::string& file, ListIndex& ix, Src& src)
{
    const unsigned long long stamp = src.Stamp(file);
    if (k.stamp == stamp && k.file == file) return k.read;
    k.stamp = stamp; k.file = file; k.read = 0; k.e.clear();
    const int came = src.Load(id, k);
    const int lost = (came == 0 && (stamp != 0ULL || src.Gone(file) == 0)) ? 1 : 0;
    if (lost != 0) { k.stamp = ~0ULL; k.read = -1; k.e.clear(); }
    if (k.read == 1) ix.Note(id, k.e);
    ix.Read(id, file, k.read);
    return k.read;
}
/* 1 = the last answer was -1 because the file gave no bytes, not because its list is damaged: the next question can have it */
inline int ListLost(const ListHeld& k) { return (k.read == -1 && k.stamp == ~0ULL) ? 1 : 0; }
/* RecordWriteHold for a list held so: a write now would build the list without the people who have no body here, though the file still names
   them. Such a write waits, whoever its members are; a list damaged in its file is written over, as RecordWriteHold says */
inline int LostListHold(int listRead, int lost, int hold) { return (listRead < 0 && lost != 0) ? (int)kWriteRefusedCarry : hold; }

}  // namespace uidkeep

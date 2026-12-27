#pragma once
/* src/common/slaveblock.h - T-1557 (F2395 design A): A SLAVE'S OWNER SURVIVES ITS GAME'S RELOAD, ON EVERY GAME.
 *
 * WHY. The engine saves a slave's owner as 'slaver' - a handle (type, container, index, serial) that names one object in one running
 * game (Character::serialise 0x627610 -> 0x625AF0) - and its load puts the saved handle straight back at Character +0x328 without
 * changeSlaveOwner (0x6270A0:49-50, Read). In single player that is enough: the save keeps every object's handle and the load gives it
 * back, so the handle names the owner again (F2395; Read). Here the owner is often another game's character, whose copy on the slave's
 * game gets a fresh handle at every load: after B's reload the handle names nobody on A and on B (T3252, Confirmed: ownerUid=4294967295).
 *
 * WHAT. The squad record of the squad a slave belongs to (the squad-state record, type 0x1E - beside "mp uid keep", ownrec.h) carries one
 * string field, kRecSlaveKey, listing per slave member: the member's engine handle (serial + type: the handle the file gives the body on
 * every game that loads it, identity.h), its slave state (0..3, SlaveStateEnum), its chained mark (Character +0x320) and its OWNER'S KEY -
 * the key every game already shares for a character (dlglockwire.h ChooseKey: a named character's "U=<template stringID>", any other
 * character's lasting key "S=<serial>;T=<type>", which travels in CONTEXT). The shackle lock is not listed: it rides in the engine's own
 * save bytes of the squad (0x761360 -> 0x29FF90, F2395 design read; T3252 locked=1 after both reloads, Confirmed).
 *
 * ONE WRITER. Only the game that runs the slave (its uid is this game's) lists it, read live off the body; an entry of a member another
 * game runs is carried from the record as it was (never re-judged by a game whose copy only mirrors it). An owner hand that names nobody
 * here keeps the key the record had: a gap the mod made never empties the key.
 *
 * APPLY. When a body is adopted, a copy built or a key learnt, each game resolves the listed key to its own live character and restores
 * the owner through the engine's own Character::changeSlaveOwner 0x32E3F0 (which also lists the slave in the owner's Ownerships slave
 * set - decomp_32e3f0). A key that resolves to nobody yet WAITS for that character (an event: its body or its key arriving), and while
 * it waits the engine's own AUTOMATIC 1 -> 2 'no owner' escape is refused - only the two engine roads that ask it on their own:
 * StateBroadcastData::periodicUpdate 0x5A44C0 and AI::updateStateBroadcast 0x5A4050 (both through setSlaveState 0x5A3EB0; EscapeCallerOf).
 * Every other 1 -> 2 passes: a cage walk-out 0x355450, a dialogue effect 0x67FAD0, the rescues 0x8587B0 / 0x853E40 (fold D2).
 *
 * THE TEXT (format 2, fold D1): "v2;" then per slave "<serial>.<type>:<state>:<chained>:<n>:<owner squad><owner key>|" - <n> the byte
 * length of the owner squad's world id (the id of the squad record the owner stood in when the writer last named it, "" none known), the
 * owner key may be empty (an owner no game can name). Format 1 (no "v2;", "<serial>.<type>:<state>:<chained>:<owner key>|", this branch's protocol 189, never released; folded into 194)
 * is still read, its owner squads unknown. Decimal, at most kMaxEntries entries and kMaxText bytes.
 * FORMAT 3 (T-1575 F2495, store protocol 199 on effort/t1575b): "v3;" then per slave "<serial>.<type>.<index>:<state>:<chained>:<n>:<owner
 * squad><owner key>|" - the slave keyed by its handle's serial, type AND index (twins of one serial and type in one squad - F2495 - each
 * keep their own entry: owner squad, owner key, state). An entry without the index ("<serial>.<type>:", carried from a format 1 / 2 text)
 * may still stand in a format-3 text. Format 1 and 2 are still read; their entries match by the old-entry rule of uidkeep.h (rule 1): the
 * one member of that serial + type, else the first twin in member order (Find). A repeat of a listed handle K - or an old entry beside one
 * of its serial + type - is refused, as uidkeep's AddEntry refuses it (Add; a write counts each, store.cpp slaveBlock dupRefused).
 * The owner key may be a full key "S=;T=;I=" or an old one "S=;T=" (dlglockwire.h KeyMatch matches the two by rule 1). An owner key never holds '|'
 * (dlglockwire.h), nor does a squad id kept here (SquadIdOk). A text that breaks any rule is not used.
 *
 * THE OWNER IS A SQUAD (F2433, parity). The engine keeps a slave's owner as "a member of the owning squad": its set-handle 0x622E90
 * points every slave on the squad's slave list at each member given a handle, and 0x5A4050 hands a slave whose owner died to the
 * squad's leader. So an entry's owner squad is its identity and the owner key only a preference: the writer reads the squad off the
 * live owner (Character +0x658) whether or not that person has a shared key, and the apply restores once a living member of that
 * squad is here - the saved person when alive in it, else the squad's leader (ResolveSquadDecide, OwnerPick). An entry with no owner
 * squad (format 1, or one written with none) takes the squad of the record listing its owner's lasting key, else waits for that person.
 * The text keeps the format-2 layout: the owner squad field already rides in it, so no game refuses the block.
 *
 * Pure: no engine, no Windows, no clock. The plugin (store.cpp, items.cpp, spawn.cpp) and the offline suite compile this same header.
 * C++03 (VS2010 v100).
 */
#include <string>
#include <vector>
#include <map>
#include <set>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include "dlglockwire.h"   /* NpcKeyOk: the shared character key */

namespace slaveblk {

const char* const kRecSlaveKey = "mp slaves";   /* the squad-state record's string field (no engine field has this name) */
const unsigned int kMaxEntries = 256;
const size_t       kMaxSquad   = 160;            /* an owner squad's world id: "<faction>_<n>" (store.cpp SplitGroupId) */
const size_t       kMaxText    = 76544;          /* 256 entries of a 97-byte key, a 160-byte squad id and six numbers (T-1575 F2495: was 73728, five - the index) */
const char* const  kFormat2    = "v2;";          /* fold D1: the text's format mark (format 1 has none) */
const unsigned int kNoShift    = 0xFFFFFFFFu;    /* slave review MED: no index shift confirmed by the person's identity (uidkeep::kNoShiftFrom) */
const size_t       kPosUnknown = (size_t)-1;     /* review L3: a member's place among his twins not read - exact entries only */
const char* const  kFormat3    = "v3;";          /* T-1575 F2495: the format with the handle's index (format 2 is still read) */
const int          kStateMax   = 3;              /* EX_SLAVE */
const size_t       kMaxWaits   = 4096;           /* slaves waiting for their owner at once; past it a slave does not wait (counted) */

struct Entry
{
    unsigned int serial, type;   /* the slave's own handle */
    int state;                   /* 0..3 */
    int chained;                 /* 0 / 1 */
    std::string owner;           /* the owner's shared key, "" none */
    std::string squad;           /* fold D1: the world id of the owner's squad record, "" not known */
    unsigned int index;          /* T-1575 F2495: the handle's index - read only when hasIndex */
    int hasIndex;                /* 1 = an entry of K (serial, type, index); 0 = an old entry (format 1 / 2: serial + type, rule 1) */
    Entry() : serial(0), type(0), state(0), chained(0), index(0), hasIndex(0) {}
    Entry(unsigned int s, unsigned int t, int st, int ch, const std::string& o, const std::string& q = std::string())
        : serial(s), type(t), state(st), chained(ch), owner(o), squad(q), index(0), hasIndex(0) {}
};
/* T-1575 F2495: a member another game runs, carried from the record - its handle K and its place among its twins (member order) */
struct Carry
{
    unsigned int serial, type, index;
    size_t pos, rivals;   /* rivals: the members of its serial + type (itself included) - review H1 */
    unsigned int uid;         /* the member's uid here (0 none) */
    unsigned int shiftFrom;   /* slave review MED: the index the uid list names this person under when his index shifted (kNoShift none) */
    Carry() : serial(0), type(0), index(0), pos(0), rivals(1), uid(0), shiftFrom(kNoShift) {}
    Carry(unsigned int s, unsigned int t, unsigned int i, size_t p, size_t r = 1) : serial(s), type(t), index(i), pos(p), rivals(r), uid(0), shiftFrom(kNoShift) {}
};

inline bool OwnerKeyOk(const std::string& k) { return k.empty() || dlglk::NpcKeyOk(k) != 0; }
/* a squad record's world id "<faction>_<n>": a faction part, '_', 1..7 digits; no '|' and no control byte; "" is "none" */
inline bool SquadIdOk(const std::string& q)
{
    if (q.empty()) return true;
    if (q.size() > kMaxSquad) return false;
    for (size_t i = 0; i < q.size(); ++i) if ((unsigned char)q[i] < 0x20 || q[i] == '|' || q[i] == 0x7F) return false;
    const size_t u = q.rfind('_');
    if (u == std::string::npos || u == 0 || u + 1 >= q.size() || q.size() - u - 1 > 7) return false;
    for (size_t i = u + 1; i < q.size(); ++i) if (q[i] < '0' || q[i] > '9') return false;
    return true;
}
inline bool EntryOk(const Entry& e)
{
    return e.serial != 0 && e.state >= 0 && e.state <= kStateMax && (e.chained == 0 || e.chained == 1) && OwnerKeyOk(e.owner) && SquadIdOk(e.squad);
}
/* T-1575 F2495: the entry of the member with handle K (serial, type, index) at place pos among his twins (member order, 0 the first or the
   only one; kPosUnknown not read - review L3: the exact K only), rivals the members of his serial + type (himself included): its exact K;
   else an old entry of its serial + type (format 1 / 2), only for the first twin (rule 1, as uidkeep::Find); else (review H1, uidkeep's
   index shift) the one entry of his serial + type under another index when he is the one member of it - his index shifted across a save or
   a load; twins never - and (slave review MED) only when the person's own identity agrees: shiftFrom, the index his uid list entry names
   him under (uidkeep::ShiftedFrom), is that entry's index. The slave block lists slaves only, so one SLAVE entry is not one PERSON: without
   the identity a non-slave twin would take an absent slave's entry. *how kFind*. 0 none */
enum { kFindNone = 0, kFindExact = 1, kFindOld = 2, kFindShift = 3 };
inline const Entry* Find(const std::vector<Entry>& v, unsigned int serial, unsigned int type, unsigned int index, size_t pos, size_t rivals = 1, int* how = 0,
                         unsigned int shiftFrom = kNoShift)
{
    if (how != 0) *how = kFindNone;
    if (serial == 0) return 0;
    const Entry* old = 0; const Entry* one = 0;
    int indexed = 0;
    for (size_t i = 0; i < v.size(); ++i)
    {
        if (v[i].serial != serial || v[i].type != type) continue;
        if (v[i].hasIndex == 0) { old = &v[i]; continue; }
        if (v[i].index == index) { if (how != 0) *how = kFindExact; return &v[i]; }
        one = &v[i]; ++indexed;
    }
    if (pos != 0) return 0;   /* a later twin, or a place not read (kPosUnknown) */
    if (old != 0) { if (how != 0) *how = kFindOld; return old; }
    if (indexed == 1 && rivals <= 1 && shiftFrom != kNoShift && one->index == shiftFrom) { if (how != 0) *how = kFindShift; return one; }
    return 0;
}
/* two entries name the same member: one K, or an old entry beside any entry of its serial + type (uidkeep AddEntry's rule) */
inline bool Clash(const Entry& a, const Entry& b) { return a.serial == b.serial && a.type == b.type && (a.hasIndex == 0 || b.hasIndex == 0 || a.index == b.index); }
/* appends a whole entry whose handle is not listed yet; 1 = appended. *dup (when given) counts a whole entry refused as a repeat */
inline int Add(std::vector<Entry>* v, const Entry& e, long long* dup = 0)
{
    if (!EntryOk(e) || v->size() >= kMaxEntries) return 0;
    for (size_t i = 0; i < v->size(); ++i) if (Clash((*v)[i], e)) { if (dup != 0) ++*dup; return 0; }
    v->push_back(e);
    return 1;
}

inline std::string Encode(const std::vector<Entry>& in, long long* dup = 0)
{
    std::vector<Entry> v;
    for (size_t i = 0; i < in.size(); ++i) Add(&v, in[i], dup);
    std::string s;
    for (size_t i = 0; i < v.size(); ++i)
    {
        char b[96];
        if (v[i].hasIndex != 0) _snprintf(b, 95, "%u.%u.%u:%d:%d:%u:", v[i].serial, v[i].type, v[i].index, v[i].state, v[i].chained, (unsigned)v[i].squad.size());   /* T-1575 F2495 */
        else _snprintf(b, 95, "%u.%u:%d:%d:%u:", v[i].serial, v[i].type, v[i].state, v[i].chained, (unsigned)v[i].squad.size());
        b[95] = 0;
        const std::string one = (s.empty() ? std::string(kFormat3) : std::string()) + std::string(b) + v[i].squad + v[i].owner + "|";
        if (s.size() + one.size() > kMaxText) break;   /* never a text Decode refuses */
        s += one;
    }
    return s;
}

inline bool ParseU(const std::string& s, unsigned int* out)
{
    if (s.empty() || s.size() > 10) return false;
    unsigned long long v = 0;
    for (size_t i = 0; i < s.size(); ++i) { if (s[i] < '0' || s[i] > '9') return false; v = v * 10 + (unsigned)(s[i] - '0'); }
    if (v > 0xFFFFFFFFULL) return false;
    *out = (unsigned int)v;
    return true;
}
/* false (and *out empty) for any text that breaks a rule: the whole list is then not used */
inline bool Decode(const std::string& text, std::vector<Entry>* out)
{
    out->clear();
    if (text.size() > kMaxText) return false;
    const size_t fl = std::string(kFormat2).size();   /* kFormat3 is as long */
    const bool v3 = text.size() >= fl && text.compare(0, fl, kFormat3) == 0;   /* T-1575 F2495: entries may carry the handle's index */
    const bool v2 = v3 || (text.size() >= fl && text.compare(0, fl, kFormat2) == 0);   /* format 3 keeps format 2's squad field */
    if (v2 && text.size() == fl) return false;   /* a mark with no entry is never written */
    size_t at = v2 ? fl : 0;
    while (at < text.size())
    {
        const size_t bar = text.find('|', at);
        if (bar == std::string::npos) { out->clear(); return false; }
        const std::string one = text.substr(at, bar - at);
        at = bar + 1;
        const size_t c1 = one.find(':');
        const size_t dot = (c1 == std::string::npos) ? std::string::npos : one.substr(0, c1).find('.');
        const size_t dot2 = (v3 && dot != std::string::npos) ? one.substr(0, c1).find('.', dot + 1) : std::string::npos;   /* format 3: "<serial>.<type>.<index>" */
        const size_t c2 = (c1 == std::string::npos) ? std::string::npos : one.find(':', c1 + 1);
        const size_t c3 = (c2 == std::string::npos) ? std::string::npos : one.find(':', c2 + 1);
        if (dot == std::string::npos || c1 == std::string::npos || c2 == std::string::npos || c3 == std::string::npos || dot > c1) { out->clear(); return false; }
        Entry e;
        unsigned int st = 0, ch = 0;
        if (dot2 != std::string::npos) { if (!ParseU(one.substr(dot2 + 1, c1 - dot2 - 1), &e.index)) { out->clear(); return false; } e.hasIndex = 1; }
        if (!ParseU(one.substr(0, dot), &e.serial) || !ParseU(one.substr(dot + 1, (dot2 != std::string::npos ? dot2 : c1) - dot - 1), &e.type)
            || !ParseU(one.substr(c1 + 1, c2 - c1 - 1), &st) || !ParseU(one.substr(c2 + 1, c3 - c2 - 1), &ch)) { out->clear(); return false; }
        e.state = st > (unsigned)kStateMax ? -1 : (int)st;
        e.chained = ch > 1u ? -1 : (int)ch;
        if (!v2) e.owner = one.substr(c3 + 1);
        else
        {   /* format 2: "<n>:" then n bytes of the owner squad, then the owner key */
            const size_t c4 = one.find(':', c3 + 1);
            unsigned int qn = 0;
            if (c4 == std::string::npos || !ParseU(one.substr(c3 + 1, c4 - c3 - 1), &qn) || qn > kMaxSquad || c4 + 1 + qn > one.size()) { out->clear(); return false; }
            e.squad = one.substr(c4 + 1, qn);
            e.owner = one.substr(c4 + 1 + qn);
        }
        if (Add(out, e) != 1) { out->clear(); return false; }   /* a bad or repeated entry */
    }
    return true;
}

/* ---- THE WRITER: what one live member puts in the list ----
   mine: this game runs the member (its uid is this game's). state: the member's slave state read now (-1 unread). ownerHand: the owner
   hand as read now - kHandEmpty (the empty hand: no owner), kHandNamed (it names a character whose shared key is ownerKeyNow),
   kHandUnnamed (it names somebody this game cannot name by a key: not found here, not a character, or no key yet) or kHandUnread. */
enum { kHandUnread = -1, kHandEmpty = 0, kHandNamed = 1, kHandUnnamed = 2 };
enum { kWriteListed = 1, kWriteCarried = 2, kWriteNotSlave = 3, kWriteUnread = 4 };
/* *out the member's entry; the answer says how it was made. A member this game does not run is the caller's carry (CarryOf).
   ownerSquadNow (fold D1): the world id of the squad the named owner stands in now ("" unread or none) - a named owner whose squad is not
   read now keeps the squad the record had for that same key. */
inline int MemberEntry(unsigned int serial, unsigned int type, int state, int chained, int ownerHand, const std::string& ownerKeyNow,
                       const Entry* prior, Entry* out, const std::string& ownerSquadNow = std::string())
{
    *out = Entry();
    if (state < 0 || state > kStateMax || serial == 0) return kWriteUnread;
    if (state == 0) return kWriteNotSlave;   /* not a slave: no entry (a freed slave's entry goes with the next write) */
    out->serial = serial; out->type = type; out->state = state; out->chained = chained == 1 ? 1 : 0;
    if (ownerHand == kHandNamed && OwnerKeyOk(ownerKeyNow) && !ownerKeyNow.empty())
    {
        out->owner = ownerKeyNow;
        out->squad = (!ownerSquadNow.empty() && SquadIdOk(ownerSquadNow)) ? ownerSquadNow
                   : ((prior != 0 && prior->owner == ownerKeyNow) ? prior->squad : std::string());
        return kWriteListed;
    }
    if (ownerHand == kHandEmpty) { out->owner.clear(); out->squad.clear(); return state == 0 ? kWriteNotSlave : kWriteListed; }
    if (ownerHand == kHandUnnamed && !ownerSquadNow.empty() && SquadIdOk(ownerSquadNow))
    {   /* a live owner with no shared key (F2433): the squad read off it is the identity; the record's key stays as the preference only
           while it names that same squad */
        out->squad = ownerSquadNow;
        out->owner = (prior != 0 && prior->squad == ownerSquadNow) ? prior->owner : std::string();
        return kWriteListed;
    }
    /* the hand names somebody this game cannot name now (its copy not made yet after a load), or did not read: the key the record had */
    out->owner = (prior != 0) ? prior->owner : std::string();
    out->squad = (prior != 0) ? prior->squad : std::string();
    return kWriteCarried;
}
/* the list a write stores. live: the entries this game made now for the members it runs; carried: the handles of members another game
   runs (their entries are taken from prior unchanged); membersRead 0: no member was read (an asleep squad's write) - prior goes on whole */
/* T-1575 F2495: carried by handle K, place and rivals among the twins (Find); *dup (when given) counts the entries refused as a repeat (Add),
   *shifts the carried entries found by an index shift. A carried entry found as an old entry or by a shift is stamped with the carried
   member's own index (review L1: an old entry of the first twin never clashes with the second twin's own entry). absent (when given): the
   handles (serial, type, index) of the people the squad's list keeps who have no body here - their prior entries stay as they are, after the
   members', so a slave this game does not have keeps his owner */
inline std::vector<Entry> ForWrite(const std::vector<Entry>& live, const std::vector<Carry>& carried, int membersRead, const std::vector<Entry>& prior,
                                   long long* dup = 0, long long* shifts = 0, const std::vector<Entry>* absent = 0)
{
    std::vector<Entry> v;
    if (membersRead == 0) { for (size_t i = 0; i < prior.size(); ++i) Add(&v, prior[i], dup); return v; }
    for (size_t i = 0; i < live.size(); ++i) Add(&v, live[i], dup);
    for (size_t i = 0; i < carried.size(); ++i)
    {
        int how = kFindNone;
        const Entry* p = Find(prior, carried[i].serial, carried[i].type, carried[i].index, carried[i].pos, carried[i].rivals, &how, carried[i].shiftFrom);
        if (p == 0) continue;
        Entry x = *p;
        if (how == kFindOld || how == kFindShift) { x.index = carried[i].index; x.hasIndex = 1; }
        if (how == kFindShift && shifts != 0) ++*shifts;
        Add(&v, x, dup);
    }
    for (size_t i = 0; absent != 0 && i < prior.size(); ++i)
        for (size_t j = 0; j < absent->size(); ++j)
            if (Clash(prior[i], (*absent)[j])) { Add(&v, prior[i]); break; }   /* Add refuses one whose handle a member here holds */
    return v;
}

/* ---- THE APPLY: resolve or wait, for one slave body this game holds ----
   e: the body's entry in its squad's record (0 none). mine: this game runs the slave. ownerFound: 1 the key resolves to a live character
   here, 0 not (yet), -1 the lookup could not run. ownerIsCurrent: the slave's owner hand already names that character. */
enum { kResNone = 0, kResRestore = 1, kResAlready = 2, kResWait = 3, kResNotMine = 4, kResNoKey = 5, kResNotSlave = 6, kResLookupFault = 7, kResCount = 8 };
/* T-1575 F2495 (slave review LOW): the member an owner squad's saved key names - keys / living over EVERY member in member order (a dead
   member's, or one with no uid here, is still counted: rule 1's first twin is the first in member order, not the first living one). The
   saved key exactly, else an old saved key the first twin of its serial + type (dlglk::KeyPick); that member only when living with a uid.
   -1 none */
inline int SavedOwnerAt(const std::vector<std::string>& keys, const std::vector<int>& living, const std::string& want)
{
    if (want.empty()) return -1;
    const int at = dlglk::KeyPick(keys, want, true);
    return (at >= 0 && (size_t)at < living.size() && living[(size_t)at] != 0) ? at : -1;
}
inline int ResolveDecide(const Entry* e, bool mine, int ownerFound, bool ownerIsCurrent)
{
    if (e == 0) return kResNone;
    if (e->state != 1 && e->state != 2) return kResNotSlave;   /* not a slave now (none, or an ex-slave): no owner to restore */
    if (e->owner.empty()) return kResNoKey;                    /* an owner no game could name: the engine's own hand stands */
    if (!mine) return kResNotMine;                             /* the slave's own game restores it; MSG_SLAVE carries the owner to copies */
    if (ownerFound < 0) return kResLookupFault;
    if (ownerFound == 0) return kResWait;
    return ownerIsCurrent ? kResAlready : kResRestore;
}
inline const char* ResolveName(int r)
{
    switch (r)
    {
    case kResNone: return "no entry"; case kResRestore: return "restore"; case kResAlready: return "already the owner";
    case kResWait: return "wait for the owner"; case kResNotMine: return "another game runs the slave"; case kResNoKey: return "no owner key";
    case kResNotSlave: return "not a slave"; case kResLookupFault: return "the lookup could not run"; default: return "?";
    }
}

/* ---- THE OWNER SQUAD'S APPLY (F2433) ----
   e: the slave's entry, its owner squad known. squadHere: 1 a living numbered member of the owner squad is here, 0 none yet, -1 the
   squad could not be read. ownerIsMember: the slave's owner hand already names a living member of that squad - the engine's own
   re-point to another member stands (parity). No owner key is needed: the squad is the identity. */
inline int ResolveSquadDecide(const Entry* e, bool mine, int squadHere, bool ownerIsMember)
{
    if (e == 0) return kResNone;
    if (e->state != 1 && e->state != 2) return kResNotSlave;
    if (!mine) return kResNotMine;
    if (squadHere < 0) return kResLookupFault;
    if (squadHere == 0) return kResWait;
    return ownerIsMember ? kResAlready : kResRestore;
}
/* the member the restore names: the saved person when alive in the squad, else the squad's leader (the engine's own fallback, 0x5A4050
   -> 0x791FF0), else any living member (the leader not read). The uids are of living members of the owner squad only (0 none). */
enum { kPickNone = 0, kPickSaved = 1, kPickLeader = 2, kPickMember = 3, kPickCount = 4 };
inline int OwnerPick(unsigned int savedUid, unsigned int leaderUid, unsigned int anyUid, unsigned int* out)
{
    *out = 0;
    if (savedUid != 0) { *out = savedUid; return kPickSaved; }
    if (leaderUid != 0) { *out = leaderUid; return kPickLeader; }
    if (anyUid != 0) { *out = anyUid; return kPickMember; }
    return kPickNone;
}
inline const char* PickName(int p)
{
    switch (p)
    {
    case kPickSaved: return "saved person"; case kPickLeader: return "leader"; case kPickMember: return "a member - the leader not read";
    default: return "none";
    }
}
/* the wait book's key of a slave waiting for its owner SQUAD: a control byte no person key or squad id holds, then the squad id */
inline std::string SquadWaitKey(const std::string& squad) { return std::string(1, '\x01') + squad; }
inline bool IsSquadWaitKey(const std::string& k) { return !k.empty() && k[0] == '\x01'; }

/* ---- A COPY'S OWNER THAT LANDS BEFORE THE OWNER'S COPY (F2432 D-b) ----
   The owner a slave's state message names is kept until applied: tried at once when it is the empty hand, nobody this game can name
   (ownerUnknown), or its copy is here; kept when its copy is not here yet - and tried again when that copy is made. */
enum { kPoTry = 0, kPoKeep = 1 };
inline int PendingOwnerDecide(unsigned int ownerUid, bool ownerHere, unsigned int ownerUnknown)
{
    if (ownerUid == 0 || ownerUid == ownerUnknown || ownerHere) return kPoTry;
    return kPoKeep;
}

/* ---- THE WAIT: slaves whose owner's key resolves to nobody here yet ----
   One entry per slave uid. A key's arrival (its character's body made or adopted here, or its key learnt) takes every slave waiting on
   it; a slave that stops being this game's, is destroyed, or is restored leaves. Never a timer. */
struct WaitBook
{
    std::map<unsigned int, std::string> byUid;   /* slave uid -> the owner key it waits for */
    long long full;
    WaitBook() : full(0) {}
    /* 1 added or changed, 0 already so, -1 full */
    int Add(unsigned int uid, const std::string& key)
    {
        if (uid == 0 || key.empty()) return 0;
        std::map<unsigned int, std::string>::iterator it = byUid.find(uid);
        if (it != byUid.end()) { if (it->second == key) return 0; it->second = key; return 1; }
        if (byUid.size() >= kMaxWaits) { ++full; return -1; }
        byUid[uid] = key;
        return 1;
    }
    bool Waiting(unsigned int uid) const { return byUid.find(uid) != byUid.end(); }
    int Drop(unsigned int uid) { return byUid.erase(uid) != 0 ? 1 : 0; }
    /* the slaves waiting on `key`, left in the book (the caller drops each it restores) */
    std::vector<unsigned int> On(const std::string& key) const
    {
        std::vector<unsigned int> v;
        for (std::map<unsigned int, std::string>::const_iterator it = byUid.begin(); it != byUid.end(); ++it)
            if (dlglk::KeyNames(it->second, key) != 0) v.push_back(it->first);   /* review M1: a slave waiting under an old key "S=;T=" wakes for its owner's full key */
        return v;
    }
    void Clear() { byUid.clear(); }
};

/* ---- THE ESCAPE HOLD (fold D2: only the engine's own automatic escape) ----
   The engine's 1 -> 2 is refused for a slave of this game that waits for its owner - or whose body is queued for its first judgement
   (fold R4: PendBook) - only when it is the engine's AUTOMATIC 'no owner' escape: StateBroadcastData::periodicUpdate 0x5A44C0 (the
   owner hand resolves to nobody; its detour marks its own thread while it runs - inPeriodic) or AI::updateStateBroadcast 0x5A4050
   (45 s with no owner squad; its two calls of the setter, 0x5A4300 / 0x5A4404 in Steam 1.0.65, return INSIDE it - the setter's
   return address lies between the setter's own entry 0x5A3EB0 and periodicUpdate's 0x5A44C0, where 0x5A4050 is the only function
   that calls the setter (build/xrefs_5a3eb0.txt); both builds keep the three at the same distances, 1.0.68 0x5A4940 / 0x5A4F50).
   A cage walk-out 0x355450, a dialogue effect 0x67FAD0, a rescue 0x8587B0 / 0x853E40 and every other caller pass: the player or the
   world freed the slave, which no missing owner explains. */
enum { kEscOther = 0, kEscPeriodic = 1, kEscUpdateSb = 2 };
inline int EscapeCallerOf(bool inPeriodic, unsigned long long ret, unsigned long long setEntry, unsigned long long periodicEntry)
{
    if (inPeriodic) return kEscPeriodic;
    if (setEntry != 0 && periodicEntry > setEntry && ret > setEntry && ret < periodicEntry) return kEscUpdateSb;
    return kEscOther;
}
/* waiting: the slave waits for its owner, or its body is queued for its first judgement (fold R4) */
inline bool EscapeHeld(int cur, int want, bool waiting, int caller) { return cur == 1 && want == 2 && waiting && caller != kEscOther; }

/* ---- THE QUEUE OF ARRIVALS (fold R4) ----
   A body made or adopted here (or its key learnt) is queued on any thread and judged at the next slave tick (main thread: it reads its
   squad's record). Until its judgement has registered its wait, the uid stays PENDING - the setter holds the automatic escape for a
   pending uid as for a waiting one, so an engine escape between the body's load and its judgement is refused, never let through. The
   tick takes a COPY (Peek), judges each, and only then removes what it judged (Done): a uid is pending or waiting at every moment. */
const size_t kMaxPend = 8192;
struct PendBook
{
    std::vector<unsigned int> q;
    long long full;
    PendBook() : full(0) {}
    int Push(unsigned int uid) { if (uid == 0) return 0; if (q.size() >= kMaxPend) { ++full; return -1; } q.push_back(uid); return 1; }
    bool Pending(unsigned int uid) const { for (size_t i = 0; i < q.size(); ++i) if (q[i] == uid) return true; return false; }
    std::vector<unsigned int> Peek() const { return q; }
    void Done(size_t n) { if (n > q.size()) n = q.size(); q.erase(q.begin(), q.begin() + (std::vector<unsigned int>::difference_type)n); }
    void Clear() { q.clear(); }
};

/* ---- THE HOLD'S END: THE OWNER IS GONE FOR GOOD (decision 2022 b, owner 2026-12-04) ----
   "When the world server records a saved slave's owner dead or its squad deleted, the slave escape hold ends, so the character escapes
   and goes free as in single player." The wait (and with it the hold) ends when, read at the moment of the hold check:
   - the world server's row for the named character the owner key names ("U=<stringID>") says dead (state 0) and is CONFIRMED - a row
     received from the world server or this game's own accepted send; a row of the world creator's WORLD_START list the world server has
     not confirmed yet (swuniq::WorldVal::provisional) does not count (fold R2); or
   - the owner's squad record (the entry's owner squad - fold D1; for a format-1 entry the record found listing the owner's lasting key)
     carries the world's permanent deleted mark AND its wiped-out mark (fold R1: the delete was a death road's - the squad died out; a
     squad discarded with its people alive, hired or merged away, carries the deleted mark alone, and its owner lives on).
   Anything else holds, as built: an owner alive and not here, a death row of somebody else, an owner whose squad is not known (never a
   guess from absence). The engine's own escape then runs at its next ask (0x5A44C0 re-asks at every periodic update while the owner
   hand names nobody: escape at once, as single player).
   ownerKey: the key the slave waits for. deadSid / deadState / deadConfirmed: the world server's row read now, the string id it is for
   (deadState 0 dead, 1 alive, 2 imprisoned, -1 no row or unread) and whether it is confirmed (1) or provisional (0). ownerSquad: the
   world id of the owner's squad record ("" none known). squadDeleted / squadWiped: 1 that id carries the deleted / wiped-out mark, 0 not,
   -1 unread. */
enum { kRelHold = 0, kRelOwnerDead = 1, kRelSquadDeleted = 2, kRelSquadAway = 3, kRelHeldTooLong = 4, kRelCount = 5 };
/* the named character's string id a key names ("U=<stringID>"); "" for a lasting key or none */
inline std::string OwnerSidOf(const std::string& key) { return (key.size() > 2 && key.compare(0, 2, "U=") == 0) ? key.substr(2) : std::string(); }
inline int ReleaseDecide(const std::string& ownerKey, const std::string& deadSid, int deadState, int deadConfirmed, const std::string& ownerSquad,
                         int squadDeleted, int squadWiped)
{
    if (ownerKey.empty() && ownerSquad.empty()) return kRelHold;   /* neither a person nor a squad: nothing to end */
    if (deadState == 0 && deadConfirmed == 1 && !deadSid.empty() && OwnerSidOf(ownerKey) == deadSid) return kRelOwnerDead;
    if (!ownerSquad.empty() && squadDeleted == 1 && squadWiped == 1) return kRelSquadDeleted;
    return kRelHold;
}
inline const char* ReleaseName(int r)
{
    switch (r)
    {
    case kRelHold: return "hold"; case kRelOwnerDead: return "the world server records the owner dead";
    case kRelSquadDeleted: return "the owner's squad record is deleted, its people died out";
    case kRelSquadAway: return "the owner squad is not loaded here and no other game runs it awake";
    case kRelHeldTooLong: return "the owner squad runs awake on another game but has not come here";
    default: return "?";
    }
}
/* fold R2: a world-server row counts as the owner's death only when it says dead and is confirmed (not a provisional WORLD_START row) */
inline int DeadRowConfirmed(bool have, int state, int provisional) { return (have && state == 0 && provisional == 0) ? 1 : 0; }
/* the squad road's last look: the owner may have moved to another squad before its old one died out. rel: ReleaseDecide's answer;
   squad: the owner squad the entry names; seenIn: a live squad record here other than that one that lists the owner's lasting key ("" none
   seen). A squad-road release with the owner seen elsewhere holds, and *squadOut is that record (the slave's owner squad from now on);
   anything else stands as decided, *squadOut = squad. */
inline int OwnerMovedDecide(int rel, const std::string& squad, const std::string& seenIn, std::string* squadOut)
{
    *squadOut = squad;
    if (rel != kRelSquadDeleted || seenIn.empty() || seenIn == squad) return rel;
    *squadOut = seenIn;
    return kRelHold;
}
/* a squad wait (the owner squad is the identity): its squad record is deleted while its people live on (merged, hired) or died out - when
   a live squad record here lists the saved owner's lasting key, the wait moves to that squad (*squadOut) and holds; else as decided */
inline int SquadMovedDecide(int rel, int squadDeleted, const std::string& squad, const std::string& seenIn, std::string* squadOut)
{
    *squadOut = squad;
    if (squadDeleted != 1 || seenIn.empty() || seenIn == squad) return rel;
    *squadOut = seenIn;
    return kRelHold;
}

/* ---- THE OWNER SQUAD NOT LOADED HERE (parity, F2433) ----
   The engine's AI::updateStateBroadcast 0x5A4050 lets a loaded slave escape about 45 s after its owner squad stops being loaded. A squad
   wait therefore ends kSquadAwayGraceMs after it began when no other live game runs the owner squad awake - it sleeps (its record here or
   nowhere) or nobody runs it - and the engine's own escape runs at its next ask. While another game runs it awake its copy may still be
   made here, so the hold lasts, but never past kSquadAwayCapMs. waitedMs: since the wait began. otherRuns: another live game runs the
   squad now, or this link's list of who runs which squad has not ended yet. */
const unsigned int kSquadAwayGraceMs = 45000;    /* the engine's own no-owner-squad escape delay (about 45 s, Inferred) */
const unsigned int kSquadAwayCapMs   = 300000;   /* an awake squad near the slave is copied here within seconds; five minutes without it is a
                                                    squad far from the slave, which single player would hold unloaded */
inline int SquadAwayDecide(unsigned int waitedMs, bool otherRuns)
{
    if (otherRuns) return waitedMs >= kSquadAwayCapMs ? kRelHeldTooLong : kRelHold;
    return waitedMs >= kSquadAwayGraceMs ? kRelSquadAway : kRelHold;
}
/* a CAGED slave does not go free because his owner squad is not loaded: 0x5A4050 leaves a caged slave alone. Only the squad's end frees him
   (squadEnded: its record gone or deleted). inSomething: Character +0x2F8 (2 = in a cage; -1 unread: held, read again at the next ask). */
inline bool CagedOrUnread(int inSomething) { return inSomething == 2 || inSomething < 0; }   /* a word that could not be read is not 'in no cage' */
inline bool CagedAwayHeld(int inSomething, bool squadEnded) { return CagedOrUnread(inSomething) && !squadEnded; }
/* a caged slave's owner whose squad died out is looked for in the other squad records (rel kRelSquadDeleted: found in none); while one of
   them could not be read he may be listed there: held */
inline bool ElsewhereUnreadHeld(int rel, bool unread, bool caged) { return rel == kRelSquadDeleted && unread && caged; }
/* ---- THE OWNER SQUAD FAR AWAY (decision 2034) ----
   A captive its player left a slave whose owner squad is not loaded here is moved to that squad's position in the world server's squad
   record, so its owner squad can be built around it here; the loaded-owner road (ReturnRestoreSteps) then restores, arms and places it.
   Judged at its squad wait's start and at each escape the engine asks while it waits. saved: the state its player left it in (1 slave,
   2 escaping, 3 freed, -1 none kept); live: its state now (-1 unread); haveRecord: a squad record here with a position, neither deleted
   nor gone; ownerGone: the record gone or its died-out mark set; areaLoadedHere: the record's area is loaded here; copyCurrent: this
   game's copy of the record is kept current (its area within one ring of an area loaded here - the world server's live delivery) or was
   asked for in this wait. kFarRelease: today's road (the not-loaded grace, SquadAwayDecide); kFarMove: moved to the record's position;
   kFarFetch: the record asked for first; kFarHold: kept waiting, its escape still refused. A saved slave with a live record is never
   kFarRelease while it is a slave or unread. */
enum { kFarMove = 0, kFarFetch = 1, kFarRelease = 2, kFarHold = 3, kFarCount = 4 };
inline int FarOwnerDecide(int saved, int live, bool haveRecord, bool ownerGone, bool areaLoadedHere, bool copyCurrent)
{
    if (saved != 1 || ownerGone) return kFarRelease;
    if (live < 0) return kFarHold;
    if (live != 1 || !haveRecord) return kFarRelease;
    if (areaLoadedHere) return kFarHold;
    return copyCurrent ? kFarMove : kFarFetch;
}
/* what ran the far decision (T-1557 F2450 b): the engine's escape ask, the squad wait's start, or the answer to the record ask arriving
   (the answer is the event the fetch waits for - the decision runs again then, not at the next escape ask). At the start and at the
   answer only a move or a fetch acts; anything else waits for the engine's escape ask, as before. */
enum { kFarCauseEscape = 0, kFarCauseStart = 1, kFarCauseAnswer = 2 };
inline bool FarStepActs(int cause, int d) { return cause == kFarCauseEscape || d == kFarMove || d == kFarFetch; }
inline const char* FarCauseText(int cause)
{
    return cause == kFarCauseStart ? " (its wait began)" : (cause == kFarCauseAnswer ? " (its record's answer arrived)" : " (the engine asked its escape)");
}
/* T-1557 F2450 (b) review fold 1: a captive held at its captors' last known position (it was moved to the record's position time it
   holds now and the area did not load) keeps following: at each escape the engine asks for it, the record is asked for again when its
   area lies outside this game's areas plus one ring (inside it the world server's live delivery keeps the copy current). An ask still
   open holds it as 'asked' before this is reached, so it is one ask per attempt at most. No timer: the engine's escape ask is the event. */
inline bool FarFollowAsk(int cause, bool heldAtLast, bool inRing) { return cause == kFarCauseEscape && heldAtLast && !inRing; }
/* review fold 3: a move at the answer runs without the engine asking - a captive the engine has busy is held instead and the next escape
   ask or answer decides again. carried: Character +0x3D4 (replicate.cpp CharCarried; 1 carried, 0 not, -1 unread); inSomething:
   Character +0x2F8 (replicate.cpp CharInSomething: non-zero = attached - cage, bed, seat or building slot; 0 none; -1 unread).
   Re-check fold F1: read as replicate.cpp reads them everywhere else (PathEligible, the catch-up gate, StaleCopyKeep's input) - ANY
   non-zero word, or a word that could not be read, is attached: held. At the wait's start and at an escape ask only a cage (2) or an
   unread word holds: a move would take him out of the cage he is locked in. */
enum { kFarBusyNone = 0, kFarBusyCarried = 1, kFarBusyCaged = 2, kFarBusyUnread = 3 };
inline int FarAnswerBusy(int cause, int carried, int inSomething)
{
    if (cause != kFarCauseAnswer) return inSomething == 2 ? kFarBusyCaged : (inSomething < 0 ? kFarBusyUnread : kFarBusyNone);
    if (carried < 0 || inSomething < 0) return kFarBusyUnread;
    if (carried != 0) return kFarBusyCarried;
    if (inSomething != 0) return kFarBusyCaged;
    return kFarBusyNone;
}
inline const char* FarBusyText(int b)
{
    return b == kFarBusyCarried ? "it is being carried" : (b == kFarBusyCaged ? "it is in a cage, bed, seat or building slot"
         : (b == kFarBusyUnread ? "its carried / cage word could not be read" : ""));
}
inline const char* FarName(int d)
{
    switch (d) { case kFarMove: return "move"; case kFarFetch: return "fetch"; case kFarRelease: return "release"; case kFarHold: return "hold"; default: return "?"; }
}
/* the review fold of decision 2034's far road. FarCopyState: is this game's copy of the owner squad's record current for a move?
   inRing: its area within one ring of an area loaded here (the world server's live delivery keeps it current); asked: the record was
   asked for in this wait, askedStamp the record's position time when the ask was sent; answered: the ask's answer came (T-1557 F2450 b:
   the world server's FETCH_END for it - it sends the record it holds and a later position only when it has one, and this game drops a
   record not newer than its copy, so an answer that brings nothing newer says the copy IS the latest). The ask being sent is not the
   answer: the copy counts as current once answered or once its position time differs from the one the ask saw; until then kCopyAsked. */
enum { kCopyStale = 0, kCopyAsked = 1, kCopyCurrent = 2 };
inline int FarCopyState(bool inRing, bool asked, long long askedStamp, long long posAt, bool answered)
{
    if (inRing) return kCopyCurrent;
    if (!asked) return kCopyStale;
    return (answered || posAt != askedStamp) ? kCopyCurrent : kCopyAsked;
}
/* FarStep: FarOwnerDecide's d (called with copyCurrent = copy == kCopyCurrent) narrowed. ownerHere: a squad of that id has a living
   numbered member here (the loaded-owner road owns the captive); mismatch: the record disagrees with the slave block's saved owner;
   tries: the moves tried for this captive in this wait. A move or a fetch becomes kFarHold (its escape still refused) for each;
   *why names the hold. Release and hold pass unchanged. */
const int kFarMoveTries = 5;
enum { kFarWhyNone = 0, kFarWhyAsked = 1, kFarWhyOwnerHere = 2, kFarWhyMismatch = 3, kFarWhyGaveUp = 4 };
inline int FarStep(int d, int copy, bool ownerHere, bool mismatch, int tries, int* why)
{
    *why = kFarWhyNone;
    if (d != kFarMove && d != kFarFetch) return d;
    if (ownerHere) { *why = kFarWhyOwnerHere; return kFarHold; }
    if (mismatch) { *why = kFarWhyMismatch; return kFarHold; }
    if (d == kFarFetch)
    {
        if (copy == kCopyAsked) { *why = kFarWhyAsked; return kFarHold; }
        return kFarFetch;
    }
    if (tries >= kFarMoveTries) { *why = kFarWhyGaveUp; return kFarHold; }
    return kFarMove;
}
/* the record checked against the saved owner: recFaction / idFaction the factions the record's own faction and its world id's faction
   part name here (0 = not found here, not judged); keyRead: the record's character list was read, keyListed: it lists the saved
   owner's lasting key (judged only for a key a record can list). true = they disagree. */
inline bool FarOwnerMismatch(const void* recFaction, const void* idFaction, bool keyJudged, bool keyRead, bool keyListed)
{
    if (recFaction != 0 && idFaction != 0 && recFaction != idFaction) return true;
    return keyJudged && keyRead && !keyListed;
}

/* ---- TWO AWAKE SQUADS UNDER ONE ID ----
   A copy of another player's squad keeps that player's id beside this game's own player squad of the same id, so the owner squad's id
   can name more than one awake squad here (one per faction). Each is read as SquadSeen: the living member holding the saved owner's key
   (saved), the leader, any living member (uids, 0 none), whether the slave's owner hand names a living member (member), and how many
   living members this game runs (mine). The one holding the saved person, else the one the owner hand already names a member of, else
   the one with most of this game's people (the slave is this game's), else the first with a living member; -1 none. */
struct SquadSeen { unsigned int saved, leader, any; int member, mine; SquadSeen() : saved(0), leader(0), any(0), member(0), mine(0) {} };
inline int SquadChoose(const std::vector<SquadSeen>& v)
{
    for (size_t i = 0; i < v.size(); ++i) if (v[i].saved != 0) return (int)i;
    for (size_t i = 0; i < v.size(); ++i) if (v[i].member != 0) return (int)i;
    int best = -1;
    for (size_t i = 0; i < v.size(); ++i) if (v[i].any != 0 && (best < 0 || v[i].mine > v[(size_t)best].mine)) best = (int)i;
    return best;
}
const int kFaultRetries = 30;   /* an owner squad read that faulted is judged again at the next slave tick, this many times at most */

/* ---- THE WIPED-OUT MARK (fold R1) ----
   Beside the world's permanent deleted mark of "<faction>_<n>" (one bit of the faction's deleted bitmap, store.cpp DeletedBitSet - sent
   to the world server, OR-merged, pushed to every game at its join), a death road's delete (store.cpp DeleteEntryHere townLoss: the squad
   died out) also sets the same number's bit in the bitmap of the faction "<faction>#wiped" - the same bitmap machinery, so the mark
   reaches every game when it joins with no new message. A discard of a living squad sets the deleted mark alone. "" for an id that is no
   group id. */
const char* const kWipedSuffix = "#wiped";
inline std::string WipedMarkId(const std::string& wid)
{
    const size_t u = wid.rfind('_');
    if (u == std::string::npos || u == 0 || u + 1 >= wid.size()) return std::string();
    for (size_t i = u + 1; i < wid.size(); ++i) if (wid[i] < '0' || wid[i] > '9') return std::string();
    const std::string fac = wid.substr(0, u);
    if (fac.size() >= std::string(kWipedSuffix).size() && fac.compare(fac.size() - std::string(kWipedSuffix).size(), std::string::npos, kWipedSuffix) == 0)
        return std::string();   /* a wiped mark's own id has no wiped mark */
    return fac + kWipedSuffix + wid.substr(u);
}
/* THE WORLD SERVER'S JUDGEMENT OF A WIPED-OUT MARK (store_main.cpp OnDeletedBitsFrom). A "<faction>#wiped_<n>" number has no record of
   its own: it is judged by its base squad "<faction>_<n>". It is taken only when the base's deleted mark is set on the world server (that
   delete passed the writer judgement, or had no squad record to judge); it waits while the base delete is held, and is let through when
   that delete is taken; it is dropped when the base delete was refused or has not come (the game sends the base's bits before the wiped
   bits, store.cpp DeleteEntryHere; a refused base delete takes the game's wiped mark back with it, DeletedBitClearNow). The join push and
   the forwarding carry only what was taken. */
enum { kWipedTake = 0, kWipedWait = 1, kWipedDrop = 2 };
/* the base faction of a wiped-out mark's faction "<faction>#wiped"; "" for any other faction */
inline std::string WipedBaseFaction(const std::string& fac)
{
    const std::string sfx(kWipedSuffix);
    if (fac.size() <= sfx.size() || fac.compare(fac.size() - sfx.size(), std::string::npos, sfx) != 0) return std::string();
    return fac.substr(0, fac.size() - sfx.size());
}
/* baseSet: the base number's bit is set in the world server's bitmap; baseHeld: the base delete is held there now */
inline int WipedBitDecide(int baseSet, int baseHeld) { return baseSet != 0 ? kWipedTake : (baseHeld != 0 ? kWipedWait : kWipedDrop); }
inline bool WipedBaseBitSet(const std::vector<char>& bits, unsigned int n)
{
    const size_t byte = (size_t)(n >> 3);
    return byte < bits.size() && ((((unsigned char)bits[byte]) >> (n & 7)) & 1u) != 0;
}
const size_t kWipedWaitMax = 4096;
struct WipedWait { std::string baseFac; unsigned int n; WipedWait() : n(0) {} };
/* the wiped-out marks waiting for their base squad's held delete, by base squad id */
struct WipedWaitBook
{
    std::map<std::string, WipedWait> byBase;
    long long full;
    WipedWaitBook() : full(0) {}
    /* 1 added, 0 already waiting, -1 the book is full (the mark is dropped: the slave holds) */
    int Add(const std::string& baseId, const std::string& baseFac, unsigned int n)
    {
        if (byBase.find(baseId) != byBase.end()) return 0;
        if (byBase.size() >= kWipedWaitMax) { ++full; return -1; }
        WipedWait w; w.baseFac = baseFac; w.n = n; byBase[baseId] = w;
        return 1;
    }
    /* the base delete was refused or dropped: its wiped mark never goes through. 1 one was waiting */
    int Drop(const std::string& baseId) { return (int)byBase.erase(baseId); }
    /* the waits of baseFac whose base number is set in baseBits now: taken out of the book and returned (let through) */
    std::vector<WipedWait> Ready(const std::string& baseFac, const std::vector<char>& baseBits)
    {
        std::vector<WipedWait> out;
        for (std::map<std::string, WipedWait>::iterator it = byBase.begin(); it != byBase.end(); )
        {
            if (it->second.baseFac == baseFac && WipedBaseBitSet(baseBits, it->second.n)) { out.push_back(it->second); byBase.erase(it++); }
            else ++it;
        }
        return out;
    }
};

/* ---- THE FALLBACK FOR A FORMAT-1 ENTRY (fold D1 / R3) ----
   An entry with no owner squad (written by this branch's protocol 189, never released; folded into 194) finds the record listing the owner's lasting key by scanning record files.
   RecLog notes every record add, replace and delete here (store.cpp, at each write of g_records); seq rises at each. A key's scan runs
   only when seq moved since its last scan, and then reads only the records changed since (kScanChanged) - every record only at its
   first scan in a world or when the log no longer reaches back (kScanFull). Never a full scan per tick. */
const size_t kRecLogMax = 65536;
enum { kScanNone = 0, kScanChanged = 1, kScanFull = 2 };
struct RecLog
{
    unsigned long long seq;    /* changes noted (rises at each) */
    unsigned long long base;   /* the seq before ids[0]: base + ids.size() == seq */
    std::vector<std::string> ids;
    RecLog() : seq(0), base(0) {}
    void Note(const std::string& id)
    {
        ++seq;
        if (ids.size() >= kRecLogMax) { const size_t h = ids.size() / 2; ids.erase(ids.begin(), ids.begin() + (std::vector<std::string>::difference_type)h); base += h; }
        ids.push_back(id);
    }
    /* scanned: the key was scanned before, at seq `at`. *out the ids changed since (kScanChanged, each once) */
    int Due(bool scanned, unsigned long long at, std::vector<std::string>* out) const
    {
        out->clear();
        if (!scanned || at < base || at > seq) return kScanFull;
        if (at == seq) return kScanNone;
        std::set<std::string> seen;
        for (size_t i = (size_t)(at - base); i < ids.size(); ++i) if (seen.insert(ids[i]).second) out->push_back(ids[i]);
        return kScanChanged;
    }
    void Clear() { ids.clear(); base = seq; }   /* a world's end: every key's next scan is a full one (its scan memory is cleared too) */
};
/* what one look reads. due: RecLog::Due's answer, *ids its changed records; unread: the records whose file could not be read at the look
   before - read again though nothing changed */
inline int DueWithUnread(int due, const std::set<std::string>& unread, std::vector<std::string>* ids)
{
    if (due == kScanFull || unread.empty()) return due;
    for (std::set<std::string>::const_iterator u = unread.begin(); u != unread.end(); ++u) if (std::find(ids->begin(), ids->end(), *u) == ids->end()) ids->push_back(*u);
    return kScanChanged;
}

/* ---- A RETURNING CAPTIVE (decision 2034 = A, F2436 design c) ----
   A captive whose owner this game restored (ResolveSquadDecide's or ResolveDecide's restore) stands where its player left it, while
   its owner's squad may have moved on in another game; the engine's periodic check StateBroadcastData::periodicUpdate 0x5A44C0
   frees a slave whose owner stands past squared distance 12,500,000 (about 3,535 units, F2435). The captive is ARMED at the restore,
   before its wait ends, so the setter detour finds it waiting or armed at every instant; only when it was saved a slave (state 1) and
   is one live (ReturnArmDecide): saved escaping (2) or freed (3), it is never moved. An armed captive's escape from the periodic
   check is HELD and a placement QUEUED (ReturnHeld); every other road - 0x5A4050, a cage walk-out, a dialogue release, a rescue -
   passes. The slave tick re-reads both positions at the move (ReturnPlaceDecide: one already within the limit is not moved) and
   places it kReturnGap from the owner the engine names now, on the near side (ReturnPlacePoint), at the height ReturnHeightPick
   chooses. The move's result is read back from the character's own position +0x48 (ReturnLandDecide): off the target, the return
   ends (the engine decides from then on); unread, the mark stays and the next slave tick reads it again. The return is OPEN from the
   restore until a slave tick reads the captive within the limit of its owner after a periodic check left it a slave
   (ReturnClearDecide); then it SETTLES - the row goes, and nothing marks it again until its next return (its player leaves and comes
   back). While it is open, an owner-squad member arriving re-arms a captive disarmed because its owner was not here. The row also
   goes when the captive leaves state 1, is no longer this game's, its owner squad's record is gone, its own squad is put away or a
   placement did not land. The book holds kMaxWaits rows; a restore that finds it full keeps the captive's owner wait
   (ReturnRestoreSteps). */
const float  kReturnGap     = 50.0f;
const int    kReturnLimit   = 3535;          /* the periodic check's distance: the square root of 12,500,000 */
const double kReturnLimitSq = 12500000.0;    /* the periodic check's own squared distance (F2435) */
const float  kReturnRaised  = 5.0f;          /* an owner more than 0.5 m above the terrain under it stands on something (combat.cpp kGlRaised) */
const float  kReturnLandTol = 10.0f;         /* a move landed: its position read back within 1 m of the target on the map */
inline bool ReturnArmDecide(int savedState, int liveState) { return savedState == 1 && liveState == 1; }
/* the state the roads that move a captive read (FarOwnerDecide, ReturnArmDecide). Only a captive who came back into the world is moved to his
   owner; one this game took over while he stood here is held while his owner is looked for, never moved: no saved state */
inline int MovingSavedState(int listedState, bool takenOver) { return takenOver ? -1 : listedState; }
inline bool ReturnHeld(int cur, int want, bool armed, int caller) { return cur == 1 && want == 2 && armed && caller == kEscPeriodic; }
inline double ReturnDist2(double dx, double dy, double dz) { return dx * dx + dy * dy + dz * dz; }
/* a periodic check left it a slave: its return settles only when its distance to its owner was read and is within the limit; unread, it stays armed */
inline bool ReturnClearDecide(bool distRead, double d2) { return distRead && d2 >= 0.0 && d2 < kReturnLimitSq; }
/* the point `gap` from the owner (ox, oz) toward the captive (sx, sz); a captive standing on its owner: `gap` along +x */
inline void ReturnPlacePoint(float ox, float oz, float sx, float sz, float gap, float* px, float* pz)
{
    const double dx = (double)sx - ox, dz = (double)sz - oz;
    const double d = std::sqrt(dx * dx + dz * dz);
    if (!(d > 0.001)) { *px = ox + gap; *pz = oz; return; }
    *px = (float)(ox + dx / d * gap);
    *pz = (float)(oz + dz / d * gap);
}
/* a queued placement at the slave tick, on the positions read at the moment of the move: placed, or why not */
enum { kRetPlace = 0, kRetNotOurs = 1, kRetNotSlave = 2, kRetSquadGone = 3, kRetOwnerGone = 4, kRetNotQueued = 5, kRetWithin = 6, kRetCaged = 7, kRetCount = 8 };
inline int ReturnPlaceDecide(bool queued, bool ours, int liveState, bool ownerSquadGone, bool ownerRead, double d2, bool caged = false)   /* caged: CagedOrUnread */
{
    if (!queued) return kRetNotQueued;   /* disarmed, ended or placed since the queue was read */
    if (!ours) return kRetNotOurs;
    if (liveState != 1) return kRetNotSlave;
    if (ownerSquadGone) return kRetSquadGone;
    if (!ownerRead) return kRetOwnerGone;
    if (d2 < kReturnLimitSq) return kRetWithin;
    if (caged) return kRetCaged;   /* he stays in his cage, a slave: armed, not moved */
    return kRetPlace;
}
/* a refusal that ends the return (the row goes); kRetOwnerGone only disarms - an arriving owner-squad member re-arms it */
inline bool ReturnRefusalDrops(int d) { return d == kRetNotOurs || d == kRetNotSlave || d == kRetSquadGone; }
inline const char* ReturnWhyName(int d)
{
    switch (d)
    {
    case kRetPlace:     return "placed";
    case kRetNotOurs:   return "not ours";
    case kRetNotSlave:  return "state";
    case kRetSquadGone: return "owner squad record gone";
    case kRetOwnerGone: return "owner gone";
    case kRetNotQueued: return "not queued";
    case kRetWithin:    return "already within";
    case kRetCaged:     return "in a cage";
    default:            return "?";
    }
}
/* the placement's height. kHtOwner: the owner stands above the terrain under it (a floor, a raised area) - the owner's own height,
   as PlayerTeleportPeer places a player by its target; kHtTerrain: the owner stands on the terrain - the terrain's height at the
   point, as AdminMoveCharacter; kHtAtOwner: a terrain height did not read - the owner's own position (the owner stands somewhere
   valid), *y its height */
enum { kHtTerrain = 0, kHtOwner = 1, kHtAtOwner = 2 };
inline int ReturnHeightPick(bool ownerGroundRead, float ownerGround, float ownerY, bool pointGroundRead, float pointGround, float* y)
{
    *y = ownerY;
    if (!ownerGroundRead) return kHtAtOwner;
    if (ownerY > ownerGround + kReturnRaised) return kHtOwner;
    if (!pointGroundRead) return kHtAtOwner;
    *y = pointGround;
    return kHtTerrain;
}
/* the move's result: the position read back is the target on the map, within kReturnLandTol */
inline bool ReturnLanded(float tx, float tz, float nx, float nz)
{
    const double dx = (double)nx - tx, dz = (double)nz - tz;
    return dx * dx + dz * dz <= (double)kReturnLandTol * kReturnLandTol;
}
/* the move's result, read back from the character's own position +0x48 (the teleport writes it; worldPosition() follows it only while
   the character is animated, F1236): `moved` MoveCharacterAt's result (1 moved, 2 knocked out, else refused), its position read back
   or not. Unread: the mark stays and the next slave tick reads it again */
enum { kLandPlaced = 0, kLandFailed = 1, kLandUnread = 2, kLandKo = 3 };
inline int ReturnLandDecide(int moved, bool readBack, float tx, float tz, float nx, float nz)
{
    if (moved == 2) return kLandKo;
    if (moved != 1) return kLandFailed;
    if (!readBack) return kLandUnread;
    return ReturnLanded(tx, tz, nx, nz) ? kLandPlaced : kLandFailed;
}
/* the restore's two steps, in the order the setter detour needs (it reads the wait set, then the return book, so one of the two holds
   the captive at every instant): s.Arm() - ReturnBook::Arm's result - first, then s.EndWait() ends its owner wait, only when the mark
   was taken or not wanted; a full book (-1) keeps the wait. Returns s.Arm()'s result */
template <class S> int ReturnRestoreSteps(S& s)
{
    const int a = s.Arm();
    if (a >= 0) s.EndWait();
    return a;
}
struct ReturnRow
{
    bool armed, queued, land;
    int placed;
    float tx, tz;                       /* land: the target of a move whose result did not read back - read again at the next slave tick */
    std::string ownerSquad, ownSquad;   /* world ids: the squad its owner was restored from, the squad the captive stands in */
    ReturnRow() : armed(false), queued(false), land(false), placed(0), tx(0.0f), tz(0.0f) {}
};
struct ReturnBook
{
    std::map<unsigned int, ReturnRow> byUid;
    long long full;
    ReturnBook() : full(0) {}
    /* the restore: 1 armed (a fresh return), 0 not armed (any row of the uid goes), -1 the book is full */
    int Arm(unsigned int uid, int savedState, int liveState, const std::string& ownerSquad, const std::string& ownSquad)
    {
        if (uid == 0 || !ReturnArmDecide(savedState, liveState)) { byUid.erase(uid); return 0; }
        if (byUid.find(uid) == byUid.end() && byUid.size() >= kMaxWaits) { ++full; return -1; }
        ReturnRow r; r.armed = true; r.ownerSquad = ownerSquad; r.ownSquad = ownSquad;
        byUid[uid] = r;
        return 1;
    }
    bool Armed(unsigned int uid) const { std::map<unsigned int, ReturnRow>::const_iterator it = byUid.find(uid); return it != byUid.end() && it->second.armed; }
    bool QueuedNow(unsigned int uid) const { std::map<unsigned int, ReturnRow>::const_iterator it = byUid.find(uid); return it != byUid.end() && it->second.armed && it->second.queued; }
    /* the engine asks the captive's 1 -> 2: true held, and its placement queued */
    bool HoldAsk(unsigned int uid, int cur, int want, int caller)
    {
        std::map<unsigned int, ReturnRow>::iterator it = byUid.find(uid);
        if (it == byUid.end() || !ReturnHeld(cur, want, it->second.armed, caller)) return false;
        it->second.queued = true;
        return true;
    }
    std::vector<unsigned int> Queued() const
    {
        std::vector<unsigned int> v;
        for (std::map<unsigned int, ReturnRow>::const_iterator it = byUid.begin(); it != byUid.end(); ++it) if (it->second.queued) v.push_back(it->first);
        return v;
    }
    /* one placement landed: still armed until a periodic check reads it within the limit; the placements of this return so far */
    int Placed(unsigned int uid)
    {
        std::map<unsigned int, ReturnRow>::iterator it = byUid.find(uid);
        if (it == byUid.end()) return 0;
        ++it->second.placed; it->second.queued = false; it->second.land = false;
        return it->second.placed;
    }
    /* the placement waits for the captive's next periodic escape (knocked out, or already within the limit): armed, not queued */
    void Unqueue(unsigned int uid) { std::map<unsigned int, ReturnRow>::iterator it = byUid.find(uid); if (it != byUid.end()) it->second.queued = false; }
    /* its owner is not here: disarmed, its return stays open (an owner-squad member arriving re-arms it); true it was armed */
    bool Disarm(unsigned int uid)
    {
        std::map<unsigned int, ReturnRow>::iterator it = byUid.find(uid);
        if (it == byUid.end() || !it->second.armed) return false;
        it->second.armed = false; it->second.queued = false;
        return true;
    }
    /* read within the limit of its owner after a periodic check left it a slave: its return settles - the row goes, and nothing marks
       it again until its next restore. true a row went */
    bool Settle(unsigned int uid) { return byUid.erase(uid) != 0; }
    /* a move's result (ReturnLandDecide) at the target (tx, tz): placed - counted, still armed; failed - the row goes; unread - kept,
       read again at the next slave tick; knocked out - unchanged. The queued flag is the caller's. The placements of this return so
       far (0 when there is no row) */
    int LandSeen(unsigned int uid, int land, float tx, float tz)
    {
        std::map<unsigned int, ReturnRow>::iterator it = byUid.find(uid);
        if (it == byUid.end()) return 0;
        if (land == kLandFailed) { byUid.erase(it); return 0; }
        ReturnRow& r = it->second;
        if (land == kLandUnread) { r.land = true; r.tx = tx; r.tz = tz; }
        else if (land == kLandPlaced) { r.land = false; ++r.placed; }
        return r.placed;
    }
    /* a move whose result did not read back: its target */
    bool LandTarget(unsigned int uid, float* tx, float* tz) const
    {
        std::map<unsigned int, ReturnRow>::const_iterator it = byUid.find(uid);
        if (it == byUid.end() || !it->second.land) return false;
        *tx = it->second.tx; *tz = it->second.tz;
        return true;
    }
    std::vector<unsigned int> LandWaits() const
    {
        std::vector<unsigned int> v;
        for (std::map<unsigned int, ReturnRow>::const_iterator it = byUid.begin(); it != byUid.end(); ++it) if (it->second.land) v.push_back(it->first);
        return v;
    }
    /* a member of `squad` arrived here: each disarmed captive of that owner squad whose return is open (its row: from the restore
       until it settles) is armed again (*out) */
    int OwnerArrived(const std::string& squad, std::vector<unsigned int>* out)
    {
        out->clear();
        if (squad.empty()) return 0;
        for (std::map<unsigned int, ReturnRow>::iterator it = byUid.begin(); it != byUid.end(); ++it)
            if (!it->second.armed && it->second.ownerSquad == squad) { it->second.armed = true; out->push_back(it->first); }
        return (int)out->size();
    }
    /* the captive's live state: anything but 1 ends the return. true the row went */
    bool StateSeen(unsigned int uid, int liveState) { if (liveState == 1) return false; return byUid.erase(uid) != 0; }
    int Drop(unsigned int uid) { return byUid.erase(uid) != 0 ? 1 : 0; }
    /* the squad `own` was put away here: the returns of the captives standing in it go */
    std::vector<unsigned int> DropOwnSquad(const std::string& own)
    {
        std::vector<unsigned int> v;
        if (own.empty()) return v;
        for (std::map<unsigned int, ReturnRow>::iterator it = byUid.begin(); it != byUid.end(); )
        {
            if (it->second.ownSquad == own) { v.push_back(it->first); byUid.erase(it++); }
            else ++it;
        }
        return v;
    }
    size_t ArmedCount() const
    {
        size_t n = 0;
        for (std::map<unsigned int, ReturnRow>::const_iterator it = byUid.begin(); it != byUid.end(); ++it) if (it->second.armed) ++n;
        return n;
    }
    void Clear() { byUid.clear(); }
};

}   // namespace slaveblk

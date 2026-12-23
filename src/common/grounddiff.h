#pragma once
/* THE AREA HOLDER'S SHARED-GROUND COMPARE (F2309 / F2310: an item the engine makes on a held area's ground without passing one of the
   mod's drop hooks - a nest's eggs - reached no other game, and no record).
   The holder keeps, per held area, the items it has SHARED: those on the ground when this holding applied the stored ground record (the
   base), and every item a GROUND ADD sent or received there. It compares the area's live ground with that list and sends the
   difference on the existing GROUND ADD / GONE roads (no new message).
   - What goes in the difference (DiffDecide): an item that carries a shared name is known to the other games already - skipped; an
     item announced moments ago (a drop hook's own ADD) - skipped; an item in the shared list - skipped; an item this game is still
     handling (a drop not confirmed, a removal waiting, a spill to be removed, a shop spot's item) - skipped; anything else is sent.
   - The shared-list match (SharedMatchAll, one whole walk at a time): first by address, while the item is of the row's sid within
     kAddrWindowTenths flat of the row's key - the name table's own address-reuse guard (coopgname::NameRowFits; the engine gives a
     freed ground item's address to a new object); then, for the items left, by the exact key. A row stands for one live item at
     most, so a row whose own item matched by address is never taken by a twin lying at its key. A matched row takes the item's
     address and current key, so an item that drifts slowly stays matched however far it goes in all.
   - The rows (RowStep): a row whose item kGoneMisses whole walks in a row missed leaves the list - a row the compare itself announced
     with its GONE; every other row (the base, a drop hook's ADD, an ADD taken here) without one: the area file, or the road that took
     the item, tells the other games. A walk that was not whole counts nothing.
   - The base (BaseStep / BaseDue): listed from a whole walk only; after a cut walk the area is tried again at the next pass.
     Items lying on the area at that first whole walk become base rows: taken as shared, they are never announced - except the loose
     items a camp step of this load made here (BaseLists): no area file, record or message has told another game of them, so they are
     left out and the next compare sends them. Such an item is known by what it carries, not by when or where it is seen: no shared
     name and no id from a record, and the engine's own link to the town whose step laid here (LinkIsLaid). The town's own area was
     loaded without a saved area file then; a neighbouring area the items can land in (LaidAreas) may have one. An item out of that file
     has its record's id when a ground record was written before the file; one without an id is sent as well, and a game that read the
     same file adopts its own copy by the exact key or the near match below: no second copy. An item the map places without that
     town's link stays a base row.
   - The mark (IsDiffAdd): the compare's GROUND ADD carries kDiffAddMark in the message's slot column (ItemMoveMsg::x) - every other
     ground ADD writes 0 there and no receiving road of a ground move reads it, so no message or protocol changes.
   - The receiving game's near match (NearAdopt): for a MARKED ADD only (a drop hook's ADD keeps the exact-key road), after the name and
     exact-key matches found nothing: an item carrying no name, of the same sid, the same count and the same quality, within
     coopground::kGroundNearTenths flat and kNearDyTenths in height - the two games' keys of one world item differ by rounding, so the
     exact key alone built a second copy.
   - The name row a GONE forgets by address (GoneRowAt): only a row that still stands for the item being removed.
   Header-only and pure; no engine and no Windows types; C++03. */

#include <map>
#include <string>
#include <vector>
#include "groundkey.h"
#include "groundname.h"

namespace coopgdiff {

const long long kAddrWindowTenths = 50;   /* 5 units flat: the name table's own address window (coopgname::kAddrWindowTenths) */
const int kGoneMisses = 2;                /* whole walks in a row that missed a row's item before the row leaves (a compare row with its GONE) */
const int kSharedCap = 4096;              /* rows per area; the oldest is dropped (counted) when a new one needs room */
const int kBatchCap = 64;                 /* ADDs (and, apart, GONEs) one compare sends; the rest go at the next compare */
const int kDiffAddMark = 0x47524446;      /* ItemMoveMsg::x of the compare's GROUND ADD; every other ground ADD writes 0 there */
/* 2 units in height: one world item's copies on two games lie at one saved place and differ by key rounding (a tenth seen), while a
   different item of the same kind, count and quality within 0.5 flat lies on another level - a shelf, a floor above - well over it */
const long long kNearDyTenths = 20;

const int kDiffSkipNamed = 1, kDiffSkipHooked = 2, kDiffSkipShared = 3, kDiffSkipBusy = 4, kDiffSend = 5;
const int kRowKeep = 0, kRowGone = 1, kRowDrop = 2;
const int kBaseListed = 0, kBaseListedRetried = 1, kBaseCut = 2;

struct SharedRow
{
    const void* addr;                     /* compared only, never dereferenced; 0 = not known */
    coopground::GroundKeyParts key;       /* the key the item lay at when last matched */
    int fromDiff;                         /* 1 = the compare announced it (the only rows that leave with a GONE) */
    int missed;                           /* whole walks in a row that did not find it */
    int qty;
    char name[coopground::kGroundKeyCap]; /* its shared name when it was listed ("" = none) */
};
/* one live ground item of the walk: its address (compared only) and its current key */
struct LiveRef
{
    const void* addr;
    coopground::GroundKeyParts cur;
};

/* one live ground item of a held area: what the compare does with it */
inline int DiffDecide(int named, int hookAnnounced, int inShared, int busy)
{
    if (named != 0) return kDiffSkipNamed;
    if (hookAnnounced != 0) return kDiffSkipHooked;
    if (inShared != 0) return kDiffSkipShared;
    if (busy != 0) return kDiffSkipBusy;
    return kDiffSend;
}
inline const char* DiffWhy(int d)
{
    switch (d)
    {
    case kDiffSkipNamed: return "carries a shared name";
    case kDiffSkipHooked: return "announced moments ago";
    case kDiffSkipShared: return "in the shared list";
    case kDiffSkipBusy: return "still handled here";
    case kDiffSend: return "new: sent";
    default: return "?";
    }
}

/* the address-reuse guard: row `r` stands for the live item at `addr` lying at `cur` by address only while it is of the row's sid
   within kAddrWindowTenths flat of the row's key */
inline int SharedAddrFits(const SharedRow& r, const void* addr, const coopground::GroundKeyParts& cur)
{
    if (addr == 0 || r.addr != addr) return 0;
    const long long d = coopground::GroundKeyDist2XZ(r.key, cur);
    return (d >= 0 && d <= kAddrWindowTenths * kAddrWindowTenths) ? 1 : 0;
}
/* the order of keys for the keyed lookup; two keys are equivalent exactly when coopground::GroundKeySame */
struct KeyLess
{
    bool operator()(const coopground::GroundKeyParts& a, const coopground::GroundKeyParts& b) const
    {
        int i = 0;
        for (; a.sid[i] != 0 && a.sid[i] == b.sid[i]; ++i) {}
        if (a.sid[i] != b.sid[i]) return (unsigned char)a.sid[i] < (unsigned char)b.sid[i];
        if (a.sx != b.sx) return a.sx < b.sx;
        if (a.sy != b.sy) return a.sy < b.sy;
        if (a.x10 != b.x10) return a.x10 < b.x10;
        if (a.z10 != b.z10) return a.z10 < b.z10;
        return a.y10 < b.y10;
    }
};
/* THE SHARED-LIST MATCH of one walk: (*rowOfLive)[i] = the row live item i stands for, -1 none. By address first (the reuse guard),
   then by the exact key among the rows no item took; one row per live item. A matched row takes the item's address and current key;
   another row naming that address named a freed object - its address is cleared. Returns the rows matched. */
inline int SharedMatchAll(std::vector<SharedRow>* v, const std::vector<LiveRef>& live, std::vector<int>* rowOfLive)
{
    typedef std::multimap<coopground::GroundKeyParts, int, KeyLess> KeyMap;
    rowOfLive->assign(live.size(), -1);
    std::vector<char> taken(v->size(), 0);
    std::map<const void*, int> byAddr;
    KeyMap byKey;
    for (size_t j = 0; j < v->size(); ++j)
    {
        if ((*v)[j].addr != 0) byAddr.insert(std::make_pair((*v)[j].addr, (int)j));
        byKey.insert(std::make_pair((*v)[j].key, (int)j));
    }
    for (size_t i = 0; i < live.size(); ++i)
    {
        std::map<const void*, int>::const_iterator f = byAddr.find(live[i].addr);
        if (f == byAddr.end() || taken[(size_t)f->second] != 0) continue;
        if (SharedAddrFits((*v)[(size_t)f->second], live[i].addr, live[i].cur) == 0) continue;
        (*rowOfLive)[i] = f->second; taken[(size_t)f->second] = 1;
    }
    for (size_t i = 0; i < live.size(); ++i)
    {
        if ((*rowOfLive)[i] >= 0) continue;
        std::pair<KeyMap::const_iterator, KeyMap::const_iterator> r = byKey.equal_range(live[i].cur);
        for (KeyMap::const_iterator k = r.first; k != r.second; ++k)
            if (taken[(size_t)k->second] == 0) { (*rowOfLive)[i] = k->second; taken[(size_t)k->second] = 1; break; }
    }
    int matched = 0;
    for (size_t i = 0; i < live.size(); ++i)
    {
        const int j = (*rowOfLive)[i];
        if (j < 0) continue;
        std::map<const void*, int>::const_iterator f = byAddr.find(live[i].addr);
        if (f != byAddr.end() && f->second != j && taken[(size_t)f->second] == 0) (*v)[(size_t)f->second].addr = 0;
        (*v)[(size_t)j].addr = live[i].addr; (*v)[(size_t)j].key = live[i].cur;
        ++matched;
    }
    return matched;
}
/* a new row at the end; 1 = added, 2 = added after the oldest row was dropped (the cap) */
inline int SharedAppend(std::vector<SharedRow>* v, const void* addr, const coopground::GroundKeyParts& key, const char* name, int qty, int fromDiff)
{
    int dropped = 0;
    if ((int)v->size() >= kSharedCap) { v->erase(v->begin()); dropped = 1; }
    SharedRow r;
    r.addr = addr; r.key = key; r.fromDiff = fromDiff != 0 ? 1 : 0; r.missed = 0; r.qty = qty; r.name[0] = 0;
    if (name != 0 && name[0] != 0) coopgname::NameCopy(r.name, (int)sizeof r.name, name);
    v->push_back(r);
    return dropped != 0 ? 2 : 1;
}
/* one address, one row: every row but `keep` (-1 = none) still naming `addr` named a freed object (the engine gives a freed ground
   item's address to a new object) - its address is cleared. 0 is never an address. The rows cleared. */
inline int SharedClearAddr(std::vector<SharedRow>* v, const void* addr, int keep)
{
    if (addr == 0) return 0;
    int n = 0;
    for (size_t i = 0; i < v->size(); ++i) if ((int)i != keep && (*v)[i].addr == addr) { (*v)[i].addr = 0; ++n; }
    return n;
}
/* the item at `addr` lying at `key` is shared: its row - by address (the reuse guard), else by the exact key when the row names no
   other address - is refreshed (fromDiff 1 marks it as the compare's; fromDiff 0 keeps a mark it has), else a row is added. Another
   row naming `addr` named a freed object: its address is cleared. 0 = refreshed, 1 = added, 2 = added after the cap dropped the oldest */
inline int SharedAdd(std::vector<SharedRow>* v, const void* addr, const coopground::GroundKeyParts& key, const char* name, int qty, int fromDiff)
{
    int at = -1;
    for (size_t i = 0; i < v->size() && at < 0; ++i) if (SharedAddrFits((*v)[i], addr, key) != 0) at = (int)i;
    for (size_t i = 0; i < v->size() && at < 0; ++i)
    {
        const SharedRow& r = (*v)[i];
        if (coopground::GroundKeySame(r.key, key) != 0 && (r.addr == 0 || addr == 0 || r.addr == addr)) at = (int)i;
    }
    SharedClearAddr(v, addr, at);
    if (at < 0) return SharedAppend(v, addr, key, name, qty, fromDiff);
    SharedRow& r = (*v)[(size_t)at];
    if (addr != 0) r.addr = addr;
    r.key = key; r.qty = qty; r.missed = 0;
    if (fromDiff != 0) r.fromDiff = 1;
    if (name != 0 && name[0] != 0) coopgname::NameCopy(r.name, (int)sizeof r.name, name);
    return 0;
}
/* `name` left the ground by a road that tells the other games itself (a pick, a destroy, a GONE taken): its rows go. The count removed. */
inline int SharedForgetName(std::vector<SharedRow>* v, const char* name)
{
    if (name == 0 || name[0] == 0) return 0;
    int n = 0;
    for (size_t i = 0; i < v->size();)
    {
        if (coopgname::NameStrEq((*v)[i].name, name) != 0) { v->erase(v->begin() + (long)i); ++n; }
        else ++i;
    }
    return n;
}
/* one walk's verdict on a shared row: kRowKeep; kRowGone = a compare-announced row (with its name) whose item kGoneMisses whole walks
   in a row missed - it leaves with its GONE; kRowDrop = any other row so missed - it leaves without one. A walk not whole counts nothing. */
inline int RowStep(SharedRow* r, int present, int walkWhole)
{
    if (r == 0 || walkWhole == 0) return kRowKeep;
    if (present != 0) { r->missed = 0; return kRowKeep; }
    ++r->missed;
    if (r->missed < kGoneMisses) return kRowKeep;
    return (r->fromDiff != 0 && r->name[0] != 0) ? kRowGone : kRowDrop;
}
/* the words of a town's own handle (type, container, stamp, index, serial): the engine copies them into the link of every loose item the
   town's camp step makes */
struct LinkWords { int w[5]; };
const int kLinkNone = 0xB;   /* a link's type word when the item is tied to nothing (every item made during play) */
/* 1 = an item's link names one of the towns whose camp step laid in the area during this load */
inline int LinkIsLaid(const int* link, const std::vector<LinkWords>& laid)
{
    if (link == 0 || link[0] == kLinkNone || (link[1] | link[2] | link[3] | link[4]) == 0) return 0;
    for (size_t i = 0; i < laid.size(); ++i)
    {
        int same = 1;
        for (int k = 0; k < 5; ++k) if (laid[i].w[k] != link[k]) same = 0;
        if (same != 0) return 1;
    }
    return 0;
}
/* one town once; 1 = added */
inline int LaidAdd(std::vector<LinkWords>* laid, const int* town)
{
    if (town == 0 || town[0] == kLinkNone || (town[1] | town[2] | town[3] | town[4]) == 0 || LinkIsLaid(town, *laid) != 0) return 0;
    LinkWords t;
    for (int k = 0; k < 5; ++k) t.w[k] = town[k];
    laid->push_back(t);
    return 1;
}
/* the areas a camp step's loose items can land in: its point's own area (px, py), always, and each of the eight around it that is loaded
   on this game. loaded[(dx + 1) * 3 + (dy + 1)] for the neighbour at (dx, dy); out = up to 9 area numbers (x * 64 + y), the own one
   first. Returns the count */
inline int LaidAreas(int px, int py, const unsigned char* loaded, int* out)
{
    if (px < 0 || px >= 64 || py < 0 || py >= 64) return 0;
    int n = 0;
    out[n++] = px * 64 + py;
    for (int dx = -1; dx <= 1; ++dx)
        for (int dy = -1; dy <= 1; ++dy)
        {
            const int x = px + dx, y = py + dy;
            if ((dx == 0 && dy == 0) || x < 0 || x >= 64 || y < 0 || y >= 64 || loaded[(dx + 1) * 3 + (dy + 1)] == 0) continue;
            out[n++] = x * 64 + y;
        }
    return n;
}
/* one item the base listing meets that no shared row stands for: 1 = it becomes a base row (taken as shared), 0 = left out for the next
   compare to send. named: it carries a shared name or an id a record gave it; laid: LinkIsLaid */
inline int BaseLists(int named, int laid) { return (named != 0 || laid == 0) ? 1 : 0; }
/* 1 = a synced holding whose base is not listed yet: its base is tried (again) at this pass */
inline int BaseDue(int synced, int baseHave)
{
    return (synced != 0 && baseHave == 0) ? 1 : 0;
}
/* THE SCAN'S COMPARE OF ONE HELD AREA: the engine lays a camp step's loose items one at a time, up to seconds after the step, so some land
   after the area's base was listed and its asked compare ran - over a border no other compare is asked. DiffScanWhy: due = the compare asked
   for; otherLoaded 1 = another game has the area loaded; campNoted 1 = a camp step of this load is noted in the area. kDiffScanLook = compared
   only when a loose item of that camp lies there that no other game was told of (once told it is named, so it asks for no more). */
enum { kDiffScanNone = 0, kDiffScanCompare = 1, kDiffScanLook = 2 };
inline int DiffScanWhy(int due, int otherLoaded, int campNoted) { return (due != 0 || otherLoaded == 1) ? kDiffScanCompare : campNoted != 0 ? kDiffScanLook : kDiffScanNone; }
/* the look ends once this many in a row (one a second) told nothing new; a new camp step in the area, or an item told, starts the count again.
   An item landing after that goes out at the area's next compare: another game loading it, the leave, or the area file's write */
const int kDiffLookQuiet = 60;
inline int DiffLookOpen(int noted, int quiet) { return (noted != 0 && quiet < kDiffLookQuiet) ? 1 : 0; }
/* the base listing of one pass: a cut walk lists nothing (kBaseCut, *cuts counted - tried again at the next pass); a whole walk lists
   it - kBaseListedRetried when earlier passes were cut (its one line), else kBaseListed; *cuts starts again */
inline int BaseStep(int walkWhole, int* cuts)
{
    if (walkWhole == 0) { ++*cuts; return kBaseCut; }
    const int retried = (*cuts > 0) ? 1 : 0;
    *cuts = 0;
    return retried != 0 ? kBaseListedRetried : kBaseListed;
}
/* 1 = a GROUND ADD the holder's compare sent (its mark in the slot column) */
inline int IsDiffAdd(int op, int slotX)
{
    return (op == 0 && slotX == kDiffAddMark) ? 1 : 0;
}
/* the receiving game, after the name and exact-key matches found nothing: 1 = adopt the item coopgname::NameLookup (exactOnly 0)
   returned - only for a marked ADD, only its near answer (an exact-key answer was the exact road's, which passed it over), only an
   item carrying no name and not about to be removed, of the ADD's count and quality, within kGroundNearTenths flat (d2Flat, tenths
   squared) and kNearDyTenths in height (dy, tenths) */
inline int NearAdopt(int marked, int idx, int how, int named, int spillPending, int qty, int q100, int wantQty, int wantQ100,
                     long long d2Flat, long long dy)
{
    if (marked == 0 || idx < 0 || how != coopgname::kHowNear || named != 0 || spillPending != 0) return 0;
    if (qty != wantQty || q100 != wantQ100) return 0;
    if (d2Flat < 0 || d2Flat > (long long)coopground::kGroundNearTenths * coopground::kGroundNearTenths) return 0;
    return (dy >= 0 && dy <= kNearDyTenths) ? 1 : 0;
}
/* the name table's rows by address, built once per compare (coopgname::NameAtAddr walks every row): the first row of each address */
inline void NameAddrIndex(const coopgname::NameTable& t, std::map<const void*, int>* out)
{
    out->clear();
    for (int i = 0; i < coopgname::kNameCap; ++i)
        if (t.row[i].used != 0 && t.row[i].addr != 0) out->insert(std::make_pair(t.row[i].addr, i));
}
/* coopgname::NameAt through the index: the row naming the item at `addr` lying at `cur` (the reuse guard), -1 = it carries no name */
inline int NameAtIndexed(const coopgname::NameTable& t, const std::map<const void*, int>& idx, const void* addr, const coopground::GroundKeyParts& cur)
{
    std::map<const void*, int>::const_iterator f = idx.find(addr);
    if (f == idx.end()) return -1;
    return coopgname::NameRowFits(t.row[f->second], cur) != 0 ? f->second : -1;
}
/* the name row a GROUND GONE of `key` (the item's name, its key when it carries none) forgets by the address `addr`: the row at that
   address while it carries that name, or its last key is of the key's sid within the address window of it - the engine reuses a freed
   item's address, and the row may then name another live item. -1 = no such row (the row there is left alone). */
inline int GoneRowAt(const coopgname::NameTable& t, const void* addr, const char* key)
{
    const int i = coopgname::NameAtAddr(t, addr);
    if (i < 0 || key == 0 || key[0] == 0) return -1;
    if (coopgname::NameStrEq(t.row[i].name, key) != 0) return i;
    coopground::GroundKeyParts p;
    if (coopground::GroundKeyParse(key, &p) != 1) return -1;
    return coopgname::NameRowFits(t.row[i], p) != 0 ? i : -1;
}

}   /* namespace coopgdiff */

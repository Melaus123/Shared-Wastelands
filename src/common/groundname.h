#pragma once
/* SHARED NAMES FOR GROUND ITEMS.
   A ground key (groundkey.h) is worked out from where the item lies NOW, and each game's physics settles a dropped item on its own,
   so two games can key one item differently (seen: 10.5 units flat). An item's NAME is its first PUBLISHED ground key - the key
   its first GROUND ADD or first PUT carried - frozen from then on; same text grammar as a key, so routing by the key's sector, the
   holder test and "build at the key's tenths" are unchanged. Every game keeps, per item it knows by name, the object's address,
   the name and the item's current key (refreshed while it is seen). A TAKE, a GONE, the kept row, the undo's ADD, the ledger and
   the ground catch-up carry the name; an item nobody named (world loot, a game started again, a row dropped from a full table) is
   carried by its current key, as before.
   THE LOOKUP on a receiving game (NameLookup): the items carrying the name exactly (several = a small bag, GroundBagPick); else,
   for items carrying NO name only, the exact current key, then the nearest of the same sid within kGroundNearTenths flat - a near
   match never lands on an item that carries a different name. A TAKE and a GONE say whether their id is a published NAME or a
   BARE current key (the sender knows no name for the item - it started again, or never saw it named): a BARE id may land on a
   named item too, by exact key, then near, items carrying no name first; the matched item's name then names it from there on.
   THE REMOVED-NAME MEMORY (GoneMemory): the names (and unnamed keys) this game removed or announced gone in the last 10 minutes.
   A holder whose TAKE lookup misses answers reason 2 "not found" only when the name is remembered there (the item really left);
   otherwise reason 5 "name not known here" (coopground::kGroundReasonUnknownName), which the picker asks again and then keeps -
   never removed.
   T-1533 D1: A NAME CARRIES THE ITEM'S OWN ID (groundkey.h "<key>^<16 hex>", groundid.h). NameLookup and NameFindName match by the
   id first - the one item that carries it; two packs of one type in one tenth have two ids and are never confused. The bag match by
   quantity / quality (GroundBagPick) is kept ONLY for names with no id: an item named before ids (an old record's row, an old
   game's message), the carry-over of such an old name to the same item's id name (GroundNameSame: the same key part, one side with
   no id), and an item carrying no name at all (world loot its holder has not published yet, a game started again) - never between
   two items that both carry ids.
   Header-only, no engine and no Windows types, no globals; the table functions allocate nothing (the pickup detour reads the table
   off the main thread under the ground lock). NameRebindPlan alone allocates and runs on the main thread outside that lock. */

#include <vector>
#include <string>
#include <utility>
#include <algorithm>
#include "groundkey.h"

namespace coopgname {

const int kNameCap = 4096;                 /* rows; the oldest is dropped (counted) when a new one needs room */
const long long kAddrWindowTenths = 50;    /* an address names its row while the item lies within 5 units flat of the row's key */
const int kGoneCap = 512;
const int kBindCap = 256;   /* T-1533 D1 re-check 2026-12-05 (LOW 5): key bindings kept (NameTable::bindKey) */
const unsigned int kGoneKeepMs = 600000u;  /* 10 minutes */
const int kHowNone = 0, kHowName = 1, kHowKey = 2, kHowNear = 3;

struct NameRow
{
    const void* addr;   /* compared only, never dereferenced */
    int used;
    int frozen;         /* 1 = published: the name never changes again */
    int unloaded;       /* 1 = its item went missing while a zone was taken apart: it may come back at a new address (an orphan) */
    unsigned int orphanAt;   /* when it became an orphan (NameApply's now): forgotten kOrphanKeepMs later (NameExpireOrphans) */
    unsigned int seq;   /* insertion order */
    char name[coopground::kGroundKeyCap];
    coopground::GroundKeyParts cur;   /* the item's key as last seen on this game */
    coopground::ObjId obj;            /* the object itself (NameRowIs): it keeps its name however far it slides */
};
struct NameTable
{
    NameRow row[kNameCap];
    int n;                  /* rows in use */
    unsigned int nextSeq;
    long long dropped;      /* rows dropped to make room */
    long long idBound;      /* T-1533 D1: frozen rows named before ids that took their item's id (the carry-over, NameBind) */
    /* T-1533 D1 re-check 2026-12-05 (LOW 5): THE KEY BINDINGS - a name with no id (a key, K) that this game saw take an id (K -> K^x,
       NameBind) is noted here, so a name with no id matches only names with no id or an id its key was bound to (groundsync.h
       GsSameNameB). A ring of kBindCap (the oldest goes); bindNext = the next slot written. */
    char bindKey[kBindCap][coopground::kGroundKeyCap];
    unsigned long long bindId[kBindCap];
    int bindNext;
    long long bindNoted;
    unsigned int bindRev;   /* counts every change of the bindings, the clear too - never set back, so a reader can tell that they changed */
};

inline int NameStrEq(const char* a, const char* b)
{
    int i = 0;
    for (; a[i] != 0 && b[i] != 0; ++i) if (a[i] != b[i]) return 0;
    return a[i] == b[i] ? 1 : 0;
}
/* 1 copied whole, 0 empty or too long (out is then "") */
inline int NameCopy(char* out, int cap, const char* src)
{
    if (out == 0 || cap <= 0) return 0;
    out[0] = 0;
    if (src == 0 || src[0] == 0) return 0;
    int i = 0;
    for (; src[i] != 0; ++i) { if (i >= cap - 1) { out[0] = 0; return 0; } out[i] = src[i]; }
    out[i] = 0;
    return 1;
}

inline void NameClear(NameTable* t)
{
    for (int i = 0; i < kNameCap; ++i) { t->row[i].used = 0; t->row[i].addr = 0; t->row[i].frozen = 0; t->row[i].unloaded = 0; t->row[i].orphanAt = 0; t->row[i].name[0] = 0; t->row[i].obj = coopground::ObjId(); }
    t->n = 0; t->nextSeq = 1; t->idBound = 0;
    for (int i = 0; i < kBindCap; ++i) { t->bindKey[i][0] = 0; t->bindId[i] = 0; }
    t->bindNext = 0; t->bindNoted = 0; ++t->bindRev;
}
/* T-1533 D1 re-check 2026-12-05 (LOW 5): note that the name with no id `plain` (its key part) was bound to `id` (once per pair) */
inline void NameKeyBindNote(NameTable* t, const char* plain, unsigned long long id)
{
    if (plain == 0 || id == 0) return;
    const int b = coopground::GroundNameBaseLen(plain);
    if (b <= 0 || b >= coopground::kGroundKeyCap) return;
    for (int i = 0; i < kBindCap; ++i)
        if (t->bindId[i] == id && (int)std::char_traits<char>::length(t->bindKey[i]) == b && std::char_traits<char>::compare(t->bindKey[i], plain, (size_t)b) == 0) return;
    const int at = ((t->bindNext % kBindCap) + kBindCap) % kBindCap;
    for (int i = 0; i < b; ++i) t->bindKey[at][i] = plain[i];
    t->bindKey[at][b] = 0;
    t->bindId[at] = id;
    t->bindNext = at + 1;
    ++t->bindNoted; ++t->bindRev;
}
/* T-1636 (F2637): 1 = the name with no id `plain` (its key part) was bound to `id` on this game (NameKeyBindNote) */
inline int NameKeyBoundTo(const NameTable& t, const char* plain, unsigned long long id)
{
    if (plain == 0 || id == 0) return 0;
    const int b = coopground::GroundNameBaseLen(plain);
    if (b <= 0 || b >= coopground::kGroundKeyCap) return 0;
    for (int i = 0; i < kBindCap; ++i)
        if (t.bindId[i] == id && (int)std::char_traits<char>::length(t.bindKey[i]) == b && std::char_traits<char>::compare(t.bindKey[i], plain, (size_t)b) == 0) return 1;
    return 0;
}
/* T-1636 (F2637): THE TEXT MATCH of NameLookup - a row's name and the wanted name, at least one of them with no id, the same key part.
   A wanted name WITH NO ID never matches a row whose name carries an id by its text: two items in one tenth (one this game named with
   an id, one it never named) are never one item by their key text (T3754: a holder's removal keyed by the other game's own unnamed
   egg took the shared egg beside it). oldName 1 (a TAKE by a published name - the requester may still know the item by its name
   from before ids): it matches when this game bound that key to that id (the carry-over NameBind noted). A wanted name with an id
   against a row with none (an item here named before ids, the carry-over to its id name) matches by the text, as before. */
inline int NameTextMatch(const NameTable& t, const char* rowName, const char* want, int oldName)
{
    const unsigned long long rid = coopground::GroundNameIdOf(rowName), wid = coopground::GroundNameIdOf(want);
    if (rid != 0 && wid != 0) return 0;   /* two ids: only the id decides (NameLookup's id hit) */
    if (coopground::GroundNameSame(rowName, want) == 0) return 0;
    if (wid == 0 && rid != 0) return (oldName != 0 && NameKeyBoundTo(t, want, rid) != 0) ? 1 : 0;
    return 1;
}
/* the row at `addr` whatever it lies at, -1 none */
inline int NameAtAddr(const NameTable& t, const void* addr)
{
    if (addr == 0) return -1;
    for (int i = 0; i < kNameCap; ++i) if (t.row[i].used != 0 && t.row[i].addr == addr) return i;
    return -1;
}
/* 1 = the row stands for an item of key `cur`: the same sid within kAddrWindowTenths flat (an address reused by another object
   names something else) */
inline int NameRowFits(const NameRow& r, const coopground::GroundKeyParts& cur)
{
    const long long d2 = coopground::GroundKeyDist2XZ(r.cur, cur);
    return (d2 >= 0 && d2 <= kAddrWindowTenths * kAddrWindowTenths) ? 1 : 0;
}
/* the same for a row at the item's own address, `obj` (0 = not read) its own words: also the very object the row was bound to, of the same
   sid, however far it slid since, and never another object - words that differ - at a reused address, however near. Without the words only
   the window decides; so it does for a row whose zone went (unloaded), whose item comes back as a new object. */
inline int NameRowIs(const NameRow& r, const coopground::GroundKeyParts& cur, const coopground::ObjId* obj)
{
    if (obj != 0 && r.unloaded == 0 && coopground::ObjIdDiffer(r.obj, *obj) != 0) return 0;
    if (NameRowFits(r, cur) != 0) return 1;
    return (obj != 0 && r.unloaded == 0 && coopground::ObjIdSame(r.obj, *obj) != 0 && coopground::GroundSidEqual(r.cur.sid, cur.sid) != 0) ? 1 : 0;
}
/* the row naming the item at `addr` lying at `cur`, -1 = the item carries no name */
inline int NameAt(const NameTable& t, const void* addr, const coopground::GroundKeyParts& cur, const coopground::ObjId* obj = 0)
{
    const int i = NameAtAddr(t, addr);
    return (i >= 0 && NameRowIs(t.row[i], cur, obj) != 0) ? i : -1;
}
/* THE DETOUR'S READ (any thread, the caller holds the ground lock): the item's name into out; 1 named, 0 not (out = ""). */
inline int NameOf(const NameTable& t, const void* addr, const coopground::GroundKeyParts& cur, char* out, int cap)
{
    if (out != 0 && cap > 0) out[0] = 0;
    const int i = NameAt(t, addr, cur);
    if (i < 0) return 0;
    return NameCopy(out, cap, t.row[i].name);
}
/* the same, and *frozenOut 1 = that name is published (frozen) - a TAKE then names the item by it, else by its bare key */
inline int NameOfEx(const NameTable& t, const void* addr, const coopground::GroundKeyParts& cur, char* out, int cap, int* frozenOut, const coopground::ObjId* obj = 0)
{
    if (frozenOut != 0) *frozenOut = 0;
    if (out != 0 && cap > 0) out[0] = 0;
    const int i = NameAt(t, addr, cur, obj);
    if (i < 0) return 0;
    if (frozenOut != 0) *frozenOut = t.row[i].frozen;
    return NameCopy(out, cap, t.row[i].name);
}
inline void NameForgetRow(NameTable* t, int i)
{
    if (i < 0 || i >= kNameCap || t->row[i].used == 0) return;
    t->row[i].used = 0; t->row[i].addr = 0; t->row[i].name[0] = 0; t->row[i].frozen = 0; t->row[i].unloaded = 0; t->row[i].obj = coopground::ObjId();
    if (t->n > 0) --t->n;
}
inline int NameForgetAddr(NameTable* t, const void* addr)
{
    const int i = NameAtAddr(*t, addr);
    if (i < 0) return 0;
    NameForgetRow(t, i);
    return 1;
}
/* the rows carrying `name` exactly (at most cap indices written); returns how many there are */
inline int NameFindName(const NameTable& t, const char* name, int* idxOut, int cap)
{
    int n = 0;
    if (name == 0 || name[0] == 0) return 0;
    for (int i = 0; i < kNameCap; ++i)
    {
        if (t.row[i].used == 0 || coopground::GroundNameSame(t.row[i].name, name) == 0) continue;   /* T-1533 D1: by the id; an old name by its text */
        if (idxOut != 0 && n < cap) idxOut[n] = i;
        ++n;
    }
    return n;
}
/* one row carrying `name` forgotten (the first found), 1 = one was */
inline int NameForgetName(NameTable* t, const char* name)
{
    int at = -1;
    if (NameFindName(*t, name, &at, 1) == 0) return 0;
    NameForgetRow(t, at);
    return 1;
}
/* BIND the item at `addr` (lying at `cur`) to `name`. A row at that address standing for another object (another sid, or past the
   address window) is replaced. An existing row keeps a FROZEN name whatever `name` says (an area handover, a re-send, a re-announce
   never renames); an unfrozen one follows `name` (an own drop before its first PUT). freeze 1 = published now. A new row takes a
   free slot, else the oldest row's (counted dropped). Returns the row, -1 = `name` empty or too long. obj (0 = not read): the item's own
   words - the row of the same object stays its row however far it slid (NameRowIs), and keeps them. */
inline int NameBind(NameTable* t, const void* addr, const char* name, const coopground::GroundKeyParts& cur, int freeze, const coopground::ObjId* obj = 0)
{
    if (addr == 0 || name == 0 || name[0] == 0) return -1;
    char tmp[coopground::kGroundKeyCap];
    if (NameCopy(tmp, (int)sizeof tmp, name) == 0) return -1;
    int i = NameAtAddr(*t, addr);
    if (i >= 0 && NameRowIs(t->row[i], cur, obj) == 0) { NameForgetRow(t, i); i = -1; }
    if (i >= 0)
    {
        NameRow& r = t->row[i];
        const unsigned long long rid = coopground::GroundNameIdOf(r.name), nid = coopground::GroundNameIdOf(tmp);
        if (r.frozen == 0)
        {   /* T-1533 D1: an unfrozen row follows `name` - and keeps the id minted at the drop when `name` is a bare key */
            if (rid != 0 && nid == 0)
            {
                char withId[coopground::kGroundKeyCap];
                const int at = coopground::GroundNameAppendId(withId, (int)sizeof withId, coopground::GroundAppendStr(withId, (int)sizeof withId, 0, tmp), rid);
                if (at >= 0) NameCopy(r.name, (int)sizeof r.name, withId);
            }
            else
            {
                if (rid == 0 && nid != 0 && coopground::GroundNameSame(r.name, tmp) != 0) NameKeyBindNote(t, r.name, nid);   /* re-check 2026-12-05 (LOW 5) */
                NameCopy(r.name, (int)sizeof r.name, tmp);
            }
        }
        else if (rid == 0 && nid != 0 && coopground::GroundNameSame(r.name, tmp) != 0)
        {   /* T-1533 D1 THE CARRY-OVER: a frozen name from before ids takes its item's id - the only change a frozen name ever takes */
            NameKeyBindNote(t, r.name, nid);   /* re-check 2026-12-05 (LOW 5): the key K is bound to this id */
            NameCopy(r.name, (int)sizeof r.name, tmp);
            ++t->idBound;
        }
        if (freeze != 0) r.frozen = 1;
        r.cur = cur;
        if (obj != 0 && obj->ok != 0) r.obj = *obj;
        r.unloaded = 0;
        return i;
    }
    int at = -1, oldest = -1;
    for (int k = 0; k < kNameCap; ++k)
    {
        if (t->row[k].used == 0) { at = k; break; }
        if (oldest < 0 || (int)(t->row[k].seq - t->row[oldest].seq) < 0) oldest = k;
    }
    if (at < 0) { at = oldest; NameForgetRow(t, at); ++t->dropped; }
    NameRow& r = t->row[at];
    r.used = 1; r.addr = addr; r.frozen = (freeze != 0) ? 1 : 0; r.unloaded = 0; r.seq = t->nextSeq++;
    NameCopy(r.name, (int)sizeof r.name, tmp);
    r.cur = cur;
    r.obj = (obj != 0) ? *obj : coopground::ObjId();
    ++t->n;
    return at;
}
/* this game moved the item itself (same object): its current key is refreshed, its name kept */
inline void NameRefresh(NameTable* t, int i, const coopground::GroundKeyParts& cur)
{
    if (i < 0 || i >= kNameCap || t->row[i].used == 0) return;
    t->row[i].cur = cur;
}

/* ---- the items built here that the engine does not list yet ----
   The engine's loader thread puts a built item on its ground list some time after the build (0.75 s seen while an area loads), and every
   lookup reads that list. Until a walk has seen the item, this list is what knows its id: an ADD of that id builds nothing, a GONE of it is
   carried out when the item is listed. An entry is one object (addr, compared only) and ends when a walk sees it, when its address is
   forgotten (picked up, destroyed, a fresh object there), at the unload of its area and with the world. */
struct BuiltItem { const void* addr; unsigned long long id; coopground::GroundKeyParts at; int area; int leaving; std::string name; BuiltItem() : addr(0), id(0), area(-1), leaving(0) {} };   /* at: where it was built */
inline int BuiltForgetAddr(std::vector<BuiltItem>* v, const void* addr)
{
    int n = 0;
    for (size_t i = v->size(); i-- > 0;) if ((*v)[i].addr == addr) { v->erase(v->begin() + (long)i); ++n; }
    return n;
}
/* a name with no id is not kept: only an id says that two ADDs are one item */
inline void BuiltNote(std::vector<BuiltItem>* v, const void* addr, const std::string& name, const coopground::GroundKeyParts& at, int area)
{
    BuiltForgetAddr(v, addr);
    BuiltItem b; b.addr = addr; b.id = coopground::GroundNameIdOf(name.c_str()); b.at = at; b.area = area; b.name = name;
    if (addr != 0 && b.id != 0) v->push_back(b);
}
/* the item of `id` built here and not leaving, 0 = none */
inline const void* BuiltWaiting(const std::vector<BuiltItem>& v, unsigned long long id)
{
    for (size_t i = 0; i < v.size() && id != 0; ++i) if (v[i].id == id && v[i].leaving == 0) return v[i].addr;
    return 0;
}
/* the name the waiting item of `id` was built or renamed under, "" = none waits */
inline std::string BuiltName(const std::vector<BuiltItem>& v, unsigned long long id)
{
    for (size_t i = 0; i < v.size() && id != 0; ++i) if (v[i].id == id && v[i].leaving == 0) return v[i].name;
    return std::string();
}
/* the item at `addr` goes by `name` now: the name it is given again when the engine lists it */
inline void BuiltRekey(std::vector<BuiltItem>* v, const void* addr, const std::string& name)
{
    for (size_t i = 0; i < v->size(); ++i) if ((*v)[i].addr == addr && (*v)[i].leaving == 0) (*v)[i].name = name;
}
/* the holder's GONE of `id`: its item leaves as soon as it is listed - a new ADD of the id is a new item from now on. Its address, 0 = none */
inline const void* BuiltLeave(std::vector<BuiltItem>* v, unsigned long long id)
{
    for (size_t i = 0; i < v->size() && id != 0; ++i) if ((*v)[i].id == id && (*v)[i].leaving == 0) { (*v)[i].leaving = 1; return (*v)[i].addr; }
    return 0;
}
/* 1 = the item listed at the entry's address is the one built: its kind, within the address window of where it was built. Anything else is
   another item at a reused address */
inline int BuiltIsIt(const BuiltItem& b, const coopground::GroundKeyParts& cur)
{
    const long long d2 = coopground::GroundKeyDist2XZ(b.at, cur);
    return (d2 >= 0 && d2 <= kAddrWindowTenths * kAddrWindowTenths) ? 1 : 0;
}
inline int BuiltIsLeaving(const std::vector<BuiltItem>& v, const void* addr)
{
    for (size_t i = 0; i < v.size(); ++i) if (v[i].addr == addr && v[i].leaving != 0) return 1;
    return 0;
}
inline void BuiltEndArea(std::vector<BuiltItem>* v, int area)
{
    for (size_t i = v->size(); i-- > 0;) if ((*v)[i].area == area) v->erase(v->begin() + (long)i);
}
/* ---- the lookup on a receiving game ---- */
struct LiveItem
{
    const void* addr;
    coopground::GroundKeyParts cur;
    int qty, q100;
    coopground::ObjId obj;   /* its own words, when read */
};
/* The live ground item `name` stands for: items carrying that name (the bag match among several). A NAME id (bare 0): else, among
   items carrying NO name, the exact current key (the bag match), then - unless exactOnly - the nearest of the same sid within
   kGroundNearTenths flat (match rank, then height difference, then flat distance: coopground::GroundNearBetter); an item carrying
   a different name is never returned. A BARE id (bare 1, the sender knows no name): else the exact current key, then - unless
   exactOnly - the nearest within kGroundNearTenths flat, each among the items carrying no name first and then the named ones (the
   lookup before names). Only the first 16 of a bag are weighed. Returns the index into live[], -1 none; *howOut kHow*.
   T-1636 (F2637): the name match without an id goes through NameTextMatch - a name with no id never lands on an item whose name
   carries an id by its text (oldName 1: unless this game bound that key to that id - a TAKE by a published old name); a BARE key
   still reaches such an item by its exact key or near, after every item carrying no name. */
inline int NameLookup(const NameTable& t, const LiveItem* live, int n, const char* name, int wantQty, int wantQ100, int exactOnly, int* howOut, int bare = 0, int oldName = 0)
{
    if (howOut != 0) *howOut = kHowNone;
    coopground::GroundKeyParts want;
    if (name == 0 || coopground::GroundKeyParse(name, &want) != 1) return -1;
    const unsigned long long wantId = coopground::GroundNameIdOf(name);   /* T-1533 D1: the id, when the name carries one */
    int idHit = -1;
    int qty[16], q100[16], idx[16];
    int nn = 0;
    int kqty[2][16], kq100[2][16], kidx[2][16];
    int nk[2] = { 0, 0 };   /* the exact current key: [0] items carrying no name, [1] named items (a BARE id only) */
    int best[2] = { -1, -1 }, bestRank[2] = { 0, 0 };
    long long bestD[2] = { 0, 0 }, bestDy[2] = { 0, 0 };
    const long long nearMax = (long long)coopground::kGroundNearTenths * coopground::kGroundNearTenths;
    for (int i = 0; i < n; ++i)
    {
        if (coopground::GroundSidEqual(live[i].cur.sid, want.sid) == 0) continue;   /* a name is always of the item's own sid */
        const int row = NameAt(t, live[i].addr, live[i].cur, &live[i].obj);
        int g = 0;
        if (row >= 0)
        {
            const unsigned long long rid = coopground::GroundNameIdOf(t.row[row].name);
            if (wantId != 0 && rid == wantId) { if (idHit < 0) idHit = i; continue; }   /* T-1533 D1: the one item carrying the id */
            if ((wantId == 0 || rid == 0) && NameTextMatch(t, t.row[row].name, name, oldName) != 0)
            {   /* the same name with no id on one side at least: an old name (the bag match), or the carry-over of an old name to its id name
                   (T-1636: a wanted name with no id never takes a row with an id here, unless oldName and the key was bound to that id) */
                if (nn < 16) { qty[nn] = live[i].qty; q100[nn] = live[i].q100; idx[nn] = i; ++nn; }
                continue;
            }
            if (bare == 0) continue;   /* named otherwise: never a key or near match for a NAME */
            g = 1;                     /* a BARE id may land on it, after every item carrying no name */
        }
        if (coopground::GroundKeySame(live[i].cur, want) != 0)
        {
            if (nk[g] < 16) { kqty[g][nk[g]] = live[i].qty; kq100[g][nk[g]] = live[i].q100; kidx[g][nk[g]] = i; ++nk[g]; }
            continue;
        }
        if (exactOnly != 0) continue;
        const long long d = coopground::GroundKeyDist2XZ(live[i].cur, want);
        if (d < 0 || d > nearMax) continue;
        const int rk = coopground::GroundBagRank(live[i].qty, live[i].q100, wantQty, wantQ100);
        const long long dy = coopground::GroundKeyDy(live[i].cur, want);
        if (best[g] < 0 || coopground::GroundNearBetter(rk, dy, d, bestRank[g], bestDy[g], bestD[g]) != 0) { best[g] = i; bestRank[g] = rk; bestDy[g] = dy; bestD[g] = d; }
    }
    if (idHit >= 0) { if (howOut != 0) *howOut = kHowName; return idHit; }
    if (nn > 0)
    {
        const int k = coopground::GroundBagPick(qty, q100, 0, nn, wantQty, wantQ100);
        if (howOut != 0) *howOut = kHowName;
        return idx[k];
    }
    for (int g = 0; g < 2; ++g)
        if (nk[g] > 0)
        {
            const int k = coopground::GroundBagPick(kqty[g], kq100[g], 0, nk[g], wantQty, wantQ100);
            if (howOut != 0) *howOut = kHowKey;
            return kidx[g][k];
        }
    for (int g = 0; g < 2; ++g)
        if (best[g] >= 0) { if (howOut != 0) *howOut = kHowNear; return best[g]; }
    return -1;
}

/* ---- re-binding after a zone is taken apart and loads again (new addresses, the same places on THIS game) ----
   An ORPHAN is a row whose item went missing while a zone was taken apart (unloaded 1), or a row detached from an address another
   object now holds (addr 0). Only orphans are ever handed to another live item: a row whose item left this ground any other way
   (picked up, taken, destroyed) is never one - every such road forgets its row, and one it missed is left alone, never re-bound. */
const int kChRebind = 0, kChForget = 1, kChDetach = 2, kChMark = 3;
struct NameChange { int row; const void* addr; coopground::GroundKeyParts cur; int act; coopground::ObjId obj; };   /* act kCh* */
inline int NameIsOrphan(const NameRow& r) { return (r.used != 0 && (r.addr == 0 || r.unloaded != 0)) ? 1 : 0; }
inline int NameOrphanCount(const NameTable& t)
{
    int c = 0;
    for (int i = 0; i < kNameCap; ++i) c += NameIsOrphan(t.row[i]);
    return c;
}
struct NameSidRow { std::string sid; int row; };
inline bool NameSidRowLess(const NameSidRow& a, const NameSidRow& b) { return (a.sid != b.sid) ? (a.sid < b.sid) : (a.row < b.row); }
struct NamePair { long long dy; long long d; int live; int row; };   /* dy: height difference, d: flat distance squared (tenths) */
/* the near order (coopground::GroundNearBetter; an orphan row keeps no quantity or quality, so every pair has the same match rank):
   the smaller height difference first - a pile's items share one flat spot at different heights - then the smaller flat distance,
   then the live item and the row in list order */
inline bool NamePairLess(const NamePair& a, const NamePair& b)
{
    if (a.dy != b.dy || a.d != b.d) return coopground::GroundNearBetter(0, a.dy, a.d, 0, b.dy, b.d) != 0;
    return (a.live != b.live) ? (a.live < b.live) : (a.row < b.row);
}
/* MAIN THREAD, outside the ground lock (it allocates): what to change so the table follows the live ground list. unloadedNow 1 = a
   zone was taken apart since the previous pass. skip[]: addresses never re-bound and never orphans - a pending drop's item, an
   overflow drop not yet PUT, a removal waiting for its claim, an item held for a granted TAKE or kept in escrow.
   - a row whose address is live and fits refreshes its key (fit: within kAddrWindowTenths flat; within kGroundNearTenths for an
     orphan whose own address went missing and is live again - the address may then be another object's); the same sid past the
     window, no zone taken apart: left;
   - a row whose address is live but holds another object (another sid, or past the fit while it was an orphan or a zone was taken
     apart) is detached (an orphan) and that item is offered an orphan like any item carrying no name;
   - a row whose address is not live becomes an orphan only when a zone was taken apart (marked); otherwise it is left as it is;
   - the orphans, grouped by sid, are handed to the live items carrying no name: every (item, orphan) pair of one sid within
     kGroundNearTenths flat, in the near order (NamePairLess: the smaller height difference first, then the smaller flat
     distance), each item and each orphan once.
   Returns the number of re-binds planned. */
inline int NameRebindPlan(const NameTable& t, const LiveItem* live, int n, const void* const* skip, int nSkip, int unloadedNow, std::vector<NameChange>* out)
{
    out->clear();
    std::vector<const void*> la;
    la.reserve((size_t)(n > 0 ? n : 0));
    for (int i = 0; i < n; ++i) la.push_back(live[i].addr);
    std::sort(la.begin(), la.end());
    std::vector<const void*> sk;
    for (int i = 0; i < nSkip; ++i) sk.push_back(skip[i]);
    std::sort(sk.begin(), sk.end());
    std::vector<std::pair<const void*, int> > byAddr;
    std::vector<NameSidRow> orphan;
    for (int i = 0; i < kNameCap; ++i)
    {
        const NameRow& r = t.row[i];
        if (r.used == 0) continue;
        if (r.addr != 0 && std::binary_search(la.begin(), la.end(), r.addr)) { byAddr.push_back(std::make_pair(r.addr, i)); continue; }
        if (r.addr != 0 && std::binary_search(sk.begin(), sk.end(), r.addr)) continue;   /* held, in escrow or pending here */
        if (NameIsOrphan(r) == 0)
        {
            if (unloadedNow == 0) continue;   /* missing while no zone was taken apart: its item left this ground - never handed on */
            NameChange c; c.row = i; c.addr = r.addr; c.cur = r.cur; c.act = kChMark;
            out->push_back(c);
        }
        NameSidRow o; o.sid = std::string(r.cur.sid); o.row = i;
        orphan.push_back(o);
    }
    std::sort(byAddr.begin(), byAddr.end());
    const long long fitNear = (long long)coopground::kGroundNearTenths * coopground::kGroundNearTenths;
    const long long fitWin = kAddrWindowTenths * kAddrWindowTenths;
    std::vector<int> cand;   /* live items carrying no name: indices into live[] */
    for (int i = 0; i < n; ++i)
    {
        std::vector<std::pair<const void*, int> >::const_iterator it =
            std::lower_bound(byAddr.begin(), byAddr.end(), std::make_pair(live[i].addr, -1));
        if (it != byAddr.end() && it->first == live[i].addr)
        {
            const NameRow& r = t.row[it->second];
            const int strict = (r.unloaded != 0) ? 1 : 0;   /* its own address went missing: it may now hold another object - the 0.5 fit */
            const int reload = (strict != 0 || unloadedNow != 0) ? 1 : 0;
            const long long d2 = coopground::GroundKeyDist2XZ(r.cur, live[i].cur);   /* -1 = another sid */
            const int other = coopground::ObjIdDiffer(r.obj, live[i].obj);
            if (other != 0 && reload == 0) continue;   /* another object at a reused address: the row is not its, and keeps its last place */
            NameChange c; c.row = it->second; c.addr = live[i].addr; c.cur = live[i].cur; c.act = kChRebind; c.obj = live[i].obj;
            if (d2 >= 0 && d2 <= (strict != 0 ? fitNear : fitWin))
            {
                if (coopground::GroundKeySame(r.cur, live[i].cur) == 0 || r.unloaded != 0 || other != 0) out->push_back(c);
                continue;
            }
            if (d2 >= 0 && reload == 0) continue;   /* the same sid past the window, no zone taken apart: left as it is */
            c.act = kChDetach; c.addr = 0;
            out->push_back(c);
            NameSidRow o; o.sid = std::string(r.cur.sid); o.row = it->second;
            orphan.push_back(o);
        }
        if (std::binary_search(sk.begin(), sk.end(), live[i].addr)) continue;
        cand.push_back(i);
    }
    if (orphan.empty() || cand.empty()) return 0;
    std::sort(orphan.begin(), orphan.end(), NameSidRowLess);
    std::vector<NamePair> pairs;
    for (size_t c = 0; c < cand.size(); ++c)
    {
        const LiveItem& li = live[cand[c]];
        NameSidRow key; key.sid = std::string(li.cur.sid); key.row = -1;
        std::vector<NameSidRow>::const_iterator o = std::lower_bound(orphan.begin(), orphan.end(), key, NameSidRowLess);
        for (; o != orphan.end() && o->sid == key.sid; ++o)
        {
            const long long d = coopground::GroundKeyDist2XZ(t.row[o->row].cur, li.cur);
            if (d < 0 || d > fitNear) continue;
            NamePair p; p.dy = coopground::GroundKeyDy(t.row[o->row].cur, li.cur); p.d = d; p.live = cand[c]; p.row = o->row;
            pairs.push_back(p);
        }
    }
    std::sort(pairs.begin(), pairs.end(), NamePairLess);
    std::vector<char> liveTaken((size_t)n, 0), rowTaken((size_t)kNameCap, 0);
    int rebinds = 0;
    for (size_t p = 0; p < pairs.size(); ++p)
    {
        if (liveTaken[(size_t)pairs[p].live] != 0 || rowTaken[(size_t)pairs[p].row] != 0) continue;
        liveTaken[(size_t)pairs[p].live] = 1; rowTaken[(size_t)pairs[p].row] = 1;
        NameChange c; c.row = pairs[p].row; c.addr = live[pairs[p].live].addr; c.cur = live[pairs[p].live].cur; c.act = kChRebind; c.obj = live[pairs[p].live].obj;
        out->push_back(c);
        ++rebinds;
    }
    return rebinds;
}
/* under the ground lock: the planned changes, in order (allocates nothing); `now` stamps a row that becomes an orphan */
inline void NameApply(NameTable* t, const NameChange* c, int n, unsigned int now = 0)
{
    for (int i = 0; i < n; ++i)
    {
        if (c[i].row < 0 || c[i].row >= kNameCap || t->row[c[i].row].used == 0) continue;
        NameRow& r = t->row[c[i].row];
        if (c[i].act == kChForget) { NameForgetRow(t, c[i].row); continue; }
        if (c[i].act == kChDetach) { if (r.unloaded == 0) r.orphanAt = now; r.addr = 0; r.unloaded = 1; continue; }
        if (c[i].act == kChMark) { if (r.unloaded == 0) r.orphanAt = now; r.unloaded = 1; continue; }
        r.addr = c[i].addr;
        r.cur = c[i].cur;
        r.obj = c[i].obj;
        r.unloaded = 0;
    }
}
/* AN ITEM THAT MOVES BY ITSELF KEEPS ITS NAME (a severed limb sliding down a slope). MAIN THREAD, outside the ground lock (it allocates), after
   a walk of the ground: each row whose own item the walk saw at its address takes the item's place, so the next look measures the window
   from there. The item is the row's when it lies within the window (NameRowFits) or is the very object the row was bound to (NameRowIs),
   however far it went between two looks. A row whose item went missing with its zone is left to NameRebindPlan. *past: the rows followed
   past the window. Returns the changes planned (kChRebind, applied by NameApply). */
inline int NameFollowPlan(const NameTable& t, const LiveItem* live, int n, std::vector<NameChange>* out, int* past)
{
    out->clear();
    if (past != 0) *past = 0;
    if (t.n == 0 || n <= 0) return 0;
    std::vector<std::pair<const void*, int> > at;
    for (int i = 0; i < kNameCap; ++i) if (t.row[i].used != 0 && t.row[i].addr != 0 && t.row[i].unloaded == 0) at.push_back(std::make_pair(t.row[i].addr, i));
    std::sort(at.begin(), at.end());
    for (int i = 0; i < n; ++i)
    {
        const std::vector<std::pair<const void*, int> >::const_iterator f = std::lower_bound(at.begin(), at.end(), std::make_pair(live[i].addr, -1));
        if (f == at.end() || f->first != live[i].addr) continue;
        const NameRow& r = t.row[f->second];
        if (NameRowIs(r, live[i].cur, &live[i].obj) == 0) continue;   /* another object at a reused address */
        const int learn = (live[i].obj.ok != 0 && coopground::ObjIdSame(r.obj, live[i].obj) == 0) ? 1 : 0;
        if (learn == 0 && coopground::GroundKeySame(r.cur, live[i].cur) != 0) continue;
        if (past != 0 && NameRowFits(r, live[i].cur) == 0) ++*past;
        NameChange c; c.row = f->second; c.addr = live[i].addr; c.cur = live[i].cur; c.act = kChRebind; c.obj = (live[i].obj.ok != 0) ? live[i].obj : r.obj;
        out->push_back(c);
    }
    return (int)out->size();
}

/* ---- orphans nobody takes back ---- */
const unsigned int kOrphanKeepMs = 600000u;   /* 10 minutes: an orphan whose zone never loads again is not kept for the session */
/* under the ground lock (allocates nothing): the rows that became orphans kOrphanKeepMs or more before `now` are forgotten; returns
   how many */
inline int NameExpireOrphans(NameTable* t, unsigned int now)
{
    int n = 0;
    for (int i = 0; i < kNameCap; ++i)
        if (NameIsOrphan(t->row[i]) != 0 && (unsigned int)(now - t->row[i].orphanAt) >= kOrphanKeepMs) { NameForgetRow(t, i); ++n; }
    return n;
}
/* T-1561: the rows whose name carries the id `id` (never 0), the row at `addr` aside: *orphan = the first orphan row's index (-1 = none),
   *live = 1 when a row that is not an orphan carries it at another address. Allocates nothing (read on the main thread, which alone
   writes the table). */
inline void NameIdRows(const NameTable& t, unsigned long long id, const void* addr, int* orphan, int* live)
{
    *orphan = -1; *live = 0;
    if (id == 0) return;
    for (int i = 0; i < kNameCap; ++i)
    {
        const NameRow& r = t.row[i];
        if (r.used == 0 || coopground::GroundNameIdOf(r.name) != id) continue;
        if (NameIsOrphan(r) != 0) { if (*orphan < 0) *orphan = i; }
        else if (r.addr != addr) *live = 1;
    }
}
/* T-1129: 1 = `name` is in keep[] (this game's own drops not yet confirmed - their PUT still stands for them, so their orphan
   rows are never forgotten or passed over by the helpers below) */
inline int NameKeptIn(const char* name, const char* const* keep, int nKeep)
{
    if (name == 0 || keep == 0) return 0;
    for (int k = 0; k < nKeep; ++k) if (keep[k] != 0 && NameStrEq(name, keep[k]) != 0) return 1;
    return 0;
}
/* T-1129, under the ground lock (allocates nothing): area square (sx, sy) is loaded and settled here and a re-bind pass has run
   since - every item back at a new address has taken its name back - so the orphans whose item was last seen in that square are
   names nobody here took back: forgotten, never offered to a later re-bind. The caller runs this BEFORE the square's ground
   listing goes out (re-bind, then forget, then list). A name in keep[] is kept. Returns how many were forgotten. */
inline int NameForgetOrphansIn(NameTable* t, int sx, int sy, const char* const* keep, int nKeep)
{
    int n = 0;
    for (int i = 0; i < kNameCap; ++i)
    {
        const NameRow& r = t->row[i];
        if (NameIsOrphan(r) == 0 || r.cur.sx != sx || r.cur.sy != sy) continue;
        if (NameKeptIn(r.name, keep, nKeep) != 0) continue;
        NameForgetRow(t, i);
        ++n;
    }
    return n;
}
/* T-1129, under the ground lock: the orphans carrying `name` exactly are forgotten (the catch-up gave that name to a live item
   here - one name, one row); a name in keep[] forgets nothing. Returns how many. */
inline int NameForgetOrphansNamed(NameTable* t, const char* name, const char* const* keep = 0, int nKeep = 0)
{
    int n = 0;
    if (name == 0 || name[0] == 0) return 0;
    if (NameKeptIn(name, keep, nKeep) != 0) return 0;
    for (int i = 0; i < kNameCap; ++i)
        if (NameIsOrphan(t->row[i]) != 0 && NameStrEq(t->row[i].name, name) != 0) { NameForgetRow(t, i); ++n; }
    return n;
}

/* ---- the catch-up's NAME FOR on the asker, and a repeated TAKE's match ---- */
const int kNfOk = 0, kNfSkipped = 1, kNfOtherName = 2, kNfNameTaken = 3, kNfUnreadable = 4;
inline int NameAddrIn(const void* const* list, int n, const void* addr)
{
    if (list == 0 || addr == 0) return 0;
    for (int i = 0; i < n; ++i) if (list[i] == addr) return 1;
    return 0;
}
/* May the item at `addr` (lying at `cur`), found for the listed id `idFor`, take `name`? Never: an address on the re-bind skip list
   (skip[]) or this game's own unconfirmed drop (ownDrop 1); an item carrying a name other than idFor and other than `name`; a name a
   row at another address already carries (one name, one row). T-1129: an ORPHAN carrying the name (a waiting name nobody here took
   back) does not hold it - the catch-up's list is the holder's fact; the caller forgets that orphan (NameForgetOrphansNamed) when it
   gives the name - unless the name is in keep[] (this game's own drop not yet confirmed: its orphan still holds it). Returns kNf*. */
inline int NameForCheck(const NameTable& t, const void* addr, const coopground::GroundKeyParts& cur, const char* name, const char* idFor,
                        const void* const* skip, int nSkip, int ownDrop, const char* const* keep = 0, int nKeep = 0)
{
    if (ownDrop != 0 || NameAddrIn(skip, nSkip, addr) != 0) return kNfSkipped;
    const int own = NameAt(t, addr, cur);
    /* review 2026-12-04 (item 5): one name = the same key part with one side carrying no id, or the same id (GroundNameSame, as GsGoneFind) -
       a row frozen as 'K' before ids is not another name than 'K^<id>' */
    if (own >= 0 && coopground::GroundNameSame(t.row[own].name, name) == 0 && (idFor == 0 || coopground::GroundNameSame(t.row[own].name, idFor) == 0)) return kNfOtherName;
    const int self = NameAtAddr(t, addr);
    for (int i = 0; i < kNameCap; ++i)
    {   /* another row carrying the name holds it - unless that row is an orphan */
        if (t.row[i].used == 0 || i == self || coopground::GroundNameSame(t.row[i].name, name) == 0) continue;
        if (NameIsOrphan(t.row[i]) != 0 && NameKeptIn(t.row[i].name, keep, nKeep) == 0) continue;
        return kNfNameTaken;
    }
    return kNfOk;
}
inline const char* NameForWhy(int nf)
{
    return nf == kNfSkipped ? "the item is this game's own drop not yet confirmed, a removal waiting, or an item held for a granted TAKE"
         : nf == kNfOtherName ? "the item carries another name"
         : nf == kNfNameTaken ? "another item here already carries that name"
         : nf == kNfUnreadable ? "the item cannot be read" : "ok";
}
/* a repeated TAKE's id names the kept row: its kept name, or the TAKE's own id (a bare key that landed on a named item; "" = none) */
inline int KeptIdMatch(const char* askId, const char* keptName, const char* keptAskId)
{
    if (askId == 0) return 0;
    if (keptName != 0 && NameStrEq(askId, keptName) != 0) return 1;
    return (keptAskId != 0 && keptAskId[0] != 0 && NameStrEq(askId, keptAskId) != 0) ? 1 : 0;
}

/* ---- the id's kind on the wire (game-to-game protocol 149) ----
   ITEM_MOVE with owner uid 0, right after the box id, and ITEM_REQUEST with owner uid 0, right after the owner box id: u8 kind -
   kIdBare 0 (the sender's current key: the item carries no published name there), kIdName 1 (a published name), kIdNameFor 2
   (ITEM_MOVE op 0 only: a published name, then u32 length + bytes - the id the RECEIVER listed for that item in its ground
   catch-up listing; that item takes the name, nothing is built; with a mark in the slot columns the id is instead the item's place
   now on the holder's ground - grounddiff.h IsMoveTold, IsPlacedAdd). A storage box's move or request carries 0. */
const int kIdBare = 0, kIdName = 1, kIdNameFor = 2;
inline void IdKindPut(std::vector<char>* b, int kind, const std::string& listedAs)
{
    int k = (kind == kIdName || kind == kIdNameFor) ? kIdName : kIdBare;
    if (kind == kIdNameFor && !listedAs.empty() && listedAs.size() < (size_t)coopground::kGroundKeyCap) k = kIdNameFor;
    b->push_back((char)(unsigned char)k);
    if (k != kIdNameFor) return;
    const unsigned int len = (unsigned int)listedAs.size();
    for (int i = 0; i < 4; ++i) b->push_back((char)(unsigned char)((len >> (8 * i)) & 0xFFu));
    b->insert(b->end(), listedAs.begin(), listedAs.end());
}
/* 1 = read (*at moved past it); 0 = malformed: cut, an unknown kind, or a NAME FOR whose listed id is empty or too long */
inline int IdKindGet(const std::vector<char>& b, size_t* at, int* kind, std::string* listedAs)
{
    *kind = kIdBare;
    listedAs->clear();
    if (*at >= b.size()) return 0;
    const int k = (int)(unsigned char)b[*at];
    if (k != kIdBare && k != kIdName && k != kIdNameFor) return 0;
    size_t p = *at + 1;
    if (k == kIdNameFor)
    {
        if (b.size() < p + 4) return 0;
        unsigned int len = 0;
        for (int i = 0; i < 4; ++i) len |= (unsigned int)(unsigned char)b[p + (size_t)i] << (8 * i);
        p += 4;
        if (len == 0 || len >= (unsigned int)coopground::kGroundKeyCap || (size_t)len > b.size() - p) return 0;
        listedAs->assign(&b[p], (size_t)len);
        p += (size_t)len;
    }
    *kind = k;
    *at = p;
    return 1;
}

/* ---- made during play, on the wire ----
   ITEM_MOVE with owner uid 0 and ITEM_REQUEST with owner uid 0, right after the id kind: u8 made - 1 = the item was made during
   play on the game where it is real (Item+0x1A0 == 0xB; groundrec.h kGrMade), 0 = not, or not known. Any other value refuses the
   message. A storage box's move or request carries 0. */
inline void MadePut(std::vector<char>* b, int made) { b->push_back((char)(unsigned char)(made != 0 ? 1 : 0)); }
/* 1 = read (*at moved past it); 0 = cut, or a value other than 0 / 1 (*made 0, *at unchanged) */
inline int MadeGet(const std::vector<char>& b, size_t* at, int* made)
{
    *made = 0;
    if (*at >= b.size()) return 0;
    const int v = (int)(unsigned char)b[*at];
    if (v != 0 && v != 1) return 0;
    *made = v;
    *at += 1;
    return 1;
}

/* ---- the removed-name memory ---- */
/* open: 0 = this game's own word (its pickup, a TAKE it served, a removal) - it stands; 1 = another game's pickup whose bag is not stored
   yet: the area's stored record may still list the item, and then that record decides (GoneHas, GoneExactAt and GoneAfter do not count the
   note); 2 = another game's first word that the item is gone: it stands against a record that arrived before it; kGoneFinal = a further word that
   the item is gone for good: it stands against every record, at any age, until an ADD of that name (GoneBack). Only a name with an id gets that:
   a bare place key may name another item later */
const int kGoneFinal = 3;
struct GoneRow { int used; int named; int open; unsigned int at; char name[coopground::kGroundKeyCap]; };
struct GoneMemory { GoneRow row[kGoneCap]; int head; long long overwritten; };
inline void GoneClear(GoneMemory* m)
{
    for (int i = 0; i < kGoneCap; ++i) { m->row[i].used = 0; m->row[i].name[0] = 0; }
    m->head = 0; m->overwritten = 0;
}
/* `name` left this game's ground at `now`. named 1 = a published name (matched exactly); 0 = an unnamed item's key (its position) */
inline void GoneNote(GoneMemory* m, const char* name, int named, unsigned int now)
{
    if (name == 0 || name[0] == 0) return;
    for (int i = 0; i < kGoneCap; ++i)
        if (m->row[i].used != 0 && NameStrEq(m->row[i].name, name) != 0) { m->row[i].at = now; if (m->row[i].open != kGoneFinal) m->row[i].open = 0; if (named != 0) m->row[i].named = 1; return; }
    GoneRow& r = m->row[m->head];
    if (r.used != 0) ++m->overwritten;
    if (NameCopy(r.name, (int)sizeof r.name, name) == 0) return;
    r.used = 1; r.named = (named != 0) ? 1 : 0; r.open = 0; r.at = now;
    m->head = (m->head + 1) % kGoneCap;
}
/* another game's word about the note of `name`: held 1 = its pickup waits for its bag, 0 = the item is gone for good. made 1 = the note was
   just made from that word; made 0 = the word as it arrives: a note this game made of itself stands. further 1 = the word is marked as one
   about a pickup told before: only that makes a note final, never a second plain one (a holder that serves a TAKE sends a plain one and may
   take it back). 1 = the note took it */
inline int GoneTold(GoneMemory* m, const char* name, int held, int made, int further)
{
    if (name == 0 || name[0] == 0) return 0;
    for (int i = 0; i < kGoneCap; ++i)
    {
        GoneRow& r = m->row[i];
        if (r.used == 0 || NameStrEq(r.name, name) == 0) continue;
        if (made == 0 && r.open == 0 && (held != 0 || further == 0)) return 0;
        const int last = (coopground::GroundNameIdOf(name) != 0 && (further != 0 || r.open == kGoneFinal)) ? 1 : 0;
        r.open = (held != 0) ? 1 : (last != 0 ? kGoneFinal : 2);
        return 1;
    }
    return 0;
}
/* a GONE as it arrives, whatever lies here. A further word that the item is gone for good is kept by a game that has no note of it too: it had
   the area not loaded at the first one, and may load it later */
inline int GoneHeard(GoneMemory* m, const char* name, int held, int further, unsigned int now)
{
    if (GoneTold(m, name, held, 0, further) != 0)
    {
        for (int i = 0; held == 0 && i < kGoneCap; ++i) if (m->row[i].used != 0 && NameStrEq(m->row[i].name, name) != 0) m->row[i].at = now;
        return 1;
    }
    if (held != 0 || further == 0 || name == 0 || coopground::GroundNameIdOf(name) == 0) return 0;
    GoneNote(m, name, 1, now);
    return GoneTold(m, name, 0, 1, 1);
}
/* an ADD of `name`: the item is on the ground again, so another game's word that it left is over. 1 = there was one */
inline int GoneBack(GoneMemory* m, const char* name)
{
    if (name == 0 || name[0] == 0) return 0;
    for (int i = 0; i < kGoneCap; ++i)
        if (m->row[i].used != 0 && m->row[i].open != 0 && NameStrEq(m->row[i].name, name) != 0) { m->row[i].used = 0; m->row[i].open = 0; m->row[i].name[0] = 0; return 1; }
    return 0;
}
/* the item of an open note lies on this ground again: the note goes. 1 = there was one */
inline int GoneOpenEnd(GoneMemory* m, const char* name)
{
    if (name == 0 || name[0] == 0) return 0;
    for (int i = 0; i < kGoneCap; ++i)
        if (m->row[i].used != 0 && m->row[i].open == 1 && NameStrEq(m->row[i].name, name) != 0) { m->row[i].used = 0; m->row[i].open = 0; m->row[i].name[0] = 0; return 1; }
    return 0;
}
/* 1 = `name` itself left within kGoneKeepMs; 2 = an UNNAMED item of its sid within kGroundNearTenths flat left (an unnamed key is
   only a position, matched near as before names); 0 = neither */
inline int GoneHas(const GoneMemory& m, const char* name, unsigned int now)
{
    if (name == 0 || name[0] == 0) return 0;
    coopground::GroundKeyParts want;
    const int parsed = (coopground::GroundKeyParse(name, &want) == 1) ? 1 : 0;
    int nearHit = 0;
    const long long nearMax = (long long)coopground::kGroundNearTenths * coopground::kGroundNearTenths;
    for (int i = 0; i < kGoneCap; ++i)
    {
        const GoneRow& r = m.row[i];
        if (r.used == 0 || r.open == 1 || (unsigned int)(now - r.at) > kGoneKeepMs) continue;
        if (NameStrEq(r.name, name) != 0) return 1;
        if (r.named != 0 || parsed == 0 || nearHit != 0) continue;
        coopground::GroundKeyParts gp;
        if (coopground::GroundKeyParse(r.name, &gp) != 1) continue;
        const long long d = coopground::GroundKeyDist2XZ(gp, want);
        if (d >= 0 && d <= nearMax) nearHit = 2;
    }
    return nearHit;
}
/* T-697 step 2 fold 2 (item 3): 1 = `name` ITSELF (an exact name, never the near-unnamed answer 2) left within kGoneKeepMs; *at
   (may be 0) when. A record apply asks it with the time its record arrived: only a name that left AFTER that is "gone" for the row. */
inline int GoneExactAt(const GoneMemory& m, const char* name, unsigned int now, unsigned int* at)
{
    if (name == 0 || name[0] == 0) return 0;
    for (int i = 0; i < kGoneCap; ++i)
    {
        const GoneRow& r = m.row[i];
        if (r.used == 0 || r.open == 1 || (unsigned int)(now - r.at) > kGoneKeepMs) continue;
        if (NameStrEq(r.name, name) != 0) { if (at) *at = r.at; return 1; }
    }
    return 0;
}
/* 1 = `name` left at or after `since`, the time an area's stored record arrived, or is gone for good: that record's row of it is not laid out */
inline int GoneAfter(const GoneMemory& m, const char* name, unsigned int now, unsigned int since)
{
    for (int i = 0; name != 0 && name[0] != 0 && i < kGoneCap; ++i)
    {
        const GoneRow& r = m.row[i];
        if (r.used == 0 || r.open == 1 || NameStrEq(r.name, name) == 0) continue;
        return (r.open == kGoneFinal || ((unsigned int)(now - r.at) <= kGoneKeepMs && (int)(r.at - since) >= 0)) ? 1 : 0;
    }
    return 0;
}
/* THE HOLDER'S ANSWER when a TAKE's name matches nothing on its ground: "not found" (the requester's copy goes) only when the item
   is known to have left; otherwise "name not known here" (asked again, then kept - never removed). */
inline int TakeMissReason(int goneHas)
{
    return (goneHas != 0) ? coopground::kGroundReasonNotFound : coopground::kGroundReasonUnknownName;
}

/* ---- TEST-ONLY lever `groundtest unhookedtwin` (T-1636, F2637): its decisions ----
   NameTwinSpot: where an unnamed item must lie so that its own key is exactly the key part of `name`, an item's shared name with an
   id. 1 = xyz and *parts are filled and that spot composes to that very key text; 0 = the name has no id, does not parse, or its
   spot rounds to another key. */
inline int NameTwinSpot(const char* name, float* xyz, coopground::GroundKeyParts* parts)
{
    if (name == 0 || xyz == 0 || parts == 0 || coopground::GroundNameIdOf(name) == 0) return 0;
    if (coopground::GroundKeyParse(name, parts) != 1) return 0;
    coopground::GroundKeyPos(*parts, xyz);
    char k[coopground::kGroundKeyCap]; k[0] = 0;
    if (coopground::GroundKeyCompose(k, (int)sizeof k, parts->sid, parts->sx, parts->sy, xyz[0], xyz[1], xyz[2], 0) == 0) return 0;
    return ((int)std::char_traits<char>::length(k) == coopground::GroundNameBaseLen(name) && coopground::GroundNameSame(k, name) != 0) ? 1 : 0;
}
/* how far along z the shared items, whose spots span minZ..maxZ, move aside (`unhookedtwin <sid> aside`): past the whole span and
   kTwinAside more, so no moved item lies on another's spot; towards larger z when that keeps kTwinEdge from the area's edge
   (areaLoZ..areaHiZ), else towards smaller z; 0 = neither fits. */
const float kTwinAside = 20.0f, kTwinEdge = 10.0f;
inline float TwinAsideDz(float minZ, float maxZ, float areaLoZ, float areaHiZ)
{
    const float d = (maxZ - minZ) + kTwinAside;
    if (maxZ + d + kTwinEdge < areaHiZ) return d;
    return (minZ - d - kTwinEdge > areaLoZ) ? -d : 0.0f;
}
/* 1 = an item at `at` lies within kTwinClear flat of `spot`: a twin put down there would be pushed off its key (T3771: 7.5 units up) */
const float kTwinClear = 10.0f;
inline int TwinSpotBlocked(const float* spot, const float* at)
{
    const float dx = at[0] - spot[0], dz = at[2] - spot[2];
    return (dx * dx + dz * dz < kTwinClear * kTwinClear) ? 1 : 0;
}
/* why the area's arrival compare cannot be asked again now, 0 = it can: it runs only on a game that has the area loaded while another
   game holds it, and only once its own arrival compare has gone out (settled, nothing waiting) */
inline const char* TwinCompareWhyNot(int heldByOther, int loadedHere, int settledHere, int arrivalWaiting)
{
    if (heldByOther == 0) return "no other game holds the area (send it to the game that is not the holder)";
    if (loadedHere == 0) return "the area is not loaded here";
    if (arrivalWaiting != 0 || settledHere == 0) return "the area's own arrival compare has not gone out yet - try again";
    return 0;
}

}   /* namespace coopgname */

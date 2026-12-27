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
   - An item that moves by itself (a severed limb on a slope) is the same item: its row is matched by the object's own words too
     (coopground::ObjId), however far it slid between two looks, so it never leaves the list as gone and comes back as new. MoveStep: its
     new place is told once, when it has come to rest more than kMoveTellTenths from the place the other games were told last (MoveTold,
     once the message went). A receiving game puts its own copy there (PlaceDecide), or waits while that copy is being handled.
   - An item lying in another area than its name says went over the border (CrossDecide). It is the same item and keeps its id; only the
     key part of its name changes (CrossName), because every message about it goes to the area its name says. The other games are told
     the ADD under the new name first, then the GONE of the old one: a game that has the item renames its copy and puts it there, and
     the GONE of a name its copy no longer carries removes nothing (GoneIsOld); a game with only the first area loaded removes it.
   - One id, one item: a game about to put an item on its ground looks for its id among all the ground items it has first. Two stored
     records can list one id after a crash between their writes; neither is judged by the other, as this game's copy of a record can
     be old: the item lying here decides (IdPlace).
   - A map item that comes back to an area whose gone row names it is written as one made in play from then on (BackNote, BackMade):
     only such a row ends the gone row, a map row would be taken out by it.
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
#include <set>
#include <string>
#include <vector>
#include "groundkey.h"
#include "groundname.h"
#include "groundid.h"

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
    coopground::ObjId obj;                /* the object itself, when read */
    int made;                             /* 1 = seen here made during play: its GONE needs no gone row in the record */
    coopground::GroundKeyParts told;      /* the place the other games were told last */
    coopground::GroundKeyParts rest;      /* where the last looks found it, and how many in a row (MoveStep) */
    int restLooks;
    SharedRow() : addr(0), fromDiff(0), missed(0), qty(0), made(0), restLooks(0) { name[0] = 0; }
};
/* one live ground item of the walk: its address (compared only) and its current key */
struct LiveRef
{
    const void* addr;
    coopground::GroundKeyParts cur;
    coopground::ObjId obj;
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
   within kAddrWindowTenths flat of the row's key - or, obj (0 = not read) being the row's own object, however far it slid */
inline int SharedAddrFits(const SharedRow& r, const void* addr, const coopground::GroundKeyParts& cur, const coopground::ObjId* obj = 0)
{
    if (addr == 0 || r.addr != addr) return 0;
    const long long d = coopground::GroundKeyDist2XZ(r.key, cur);
    if (d < 0 || (obj != 0 && coopground::ObjIdDiffer(r.obj, *obj) != 0)) return 0;   /* another sid, or another object */
    return (d <= kAddrWindowTenths * kAddrWindowTenths || (obj != 0 && coopground::ObjIdSame(r.obj, *obj) != 0)) ? 1 : 0;
}
const long long kMoveTellTenths = 50;   /* 5 units flat or in height from the place told last */
const long long kMoveRestTenths = 5;    /* at rest: within 0.5 units of where the looks before found it */
const int kMoveRestLooks = 3;           /* looks in a row, one a second */
inline int PlaceWithin(const coopground::GroundKeyParts& a, const coopground::GroundKeyParts& b, long long tenths)
{
    const long long d = coopground::GroundKeyDist2XZ(a, b);
    return (d >= 0 && d <= tenths * tenths && coopground::GroundKeyDy(a, b) <= tenths) ? 1 : 0;
}
/* one look at a shared item lying at `cur`: 1 = it rests at a new place the other games are to be told of. MoveTold: they were - until then
   the same rest is answered again, kMoveRestLooks looks later */
inline int MoveStep(SharedRow* r, const coopground::GroundKeyParts& cur)
{
    if (PlaceWithin(r->told, cur, kMoveTellTenths) != 0) { r->restLooks = 0; return 0; }
    if (r->restLooks == 0 || PlaceWithin(r->rest, cur, kMoveRestTenths) == 0) { r->rest = cur; r->restLooks = 1; return 0; }
    if (++r->restLooks < kMoveRestLooks) return 0;
    r->restLooks = 0;
    return 1;
}
inline void MoveTold(SharedRow* r, const coopground::GroundKeyParts& cur) { r->told = cur; r->restLooks = 0; }
/* 1 = an item named at `name`'s place lies too far from it, in the same area, for its name to say where it is */
inline int OffNamePlace(const coopground::GroundKeyParts& name, const coopground::GroundKeyParts& cur)
{
    return (name.sx == cur.sx && name.sy == cur.sy && coopground::GroundKeyDist2XZ(name, cur) >= 0 && PlaceWithin(name, cur, kMoveTellTenths) == 0) ? 1 : 0;
}
/* the area a key or a name lies in, -1 = not a key */
inline int AreaOfName(const std::string& name)
{
    coopground::GroundKeyParts p;
    return (coopground::GroundKeyParse(name.c_str(), &p) == 1 && p.sx >= 0 && p.sx < 64 && p.sy >= 0 && p.sy < 64) ? p.sx * 64 + p.sy : -1;
}
/* AN ITEM OVER AN AREA'S BORDER. nameArea: the area its name (the place the other games know, when it has none) lies in; liesArea: where it
   lies; holdsName 1 = this game holds nameArea and its stored record is applied; busy 1 = this game still handles it (a drop not confirmed,
   a TAKE, a removal, a spot); readable 1 = its fields read, so its new message can be made; there: who speaks for liesArea - another game,
   this one, or this one once its ground is ready; travels 1 = what is inside it can be sent to another holder.
   kCrossNone: nothing to do, or another game's word; kCrossWait: nothing is said, looked at again; kCrossAdd: a GROUND ADD
   under the new name, then GONE under the old one; kCrossPut: the item is PUT to the holder of the area it lies in, as a drop there. */
enum { kCrossNone = 0, kCrossWait = 1, kCrossAdd = 2, kCrossPut = 3 };
enum { kThereOther = 0, kThereMine = 1, kThereLater = 2 };
inline int CrossStep(int nameArea, int liesArea, int holdsName, int busy, int readable, int there, int travels)
{
    if (nameArea < 0 || liesArea < 0 || nameArea == liesArea || holdsName == 0) return kCrossNone;
    if (busy != 0 || readable == 0 || there == kThereLater || (there == kThereOther && travels == 0)) return kCrossWait;
    return there == kThereMine ? kCrossAdd : kCrossPut;
}
/* the item's name in the area it lies in: its key there with the id it has. back: a name it had in that area before ("" = none) - it is
   taken again, so the area file's copy at that place is still known as this item. "" = `old` has no id */
inline std::string CrossName(const std::string& old, const std::string& key, const std::string& back)
{
    const unsigned long long id = coopgid::NameId(old);
    if (id != 0 && coopgid::NameId(back) == id && AreaOfName(back) == AreaOfName(key)) return back;
    return coopgid::NameWithId(key, id);
}
struct CrossIn
{
    std::string old, key, back;  /* its name so far (with its id), its key where it lies, CrossName's back */
    int holdsName, busy, readable, there, travels;
    CrossIn() : holdsName(0), busy(0), readable(0), there(0), travels(0) {}
};
/* the crossing of one item: the step, and its name from now on ("" while it waits). No id yet: it waits */
inline int CrossDecide(const CrossIn& c, std::string* now)
{
    const int step = CrossStep(AreaOfName(c.old), AreaOfName(c.key), c.holdsName, c.busy, c.readable, c.there, c.travels);
    now->clear();
    if (step == kCrossNone || step == kCrossWait) return step;
    *now = CrossName(c.old, c.key, step == kCrossAdd ? c.back : std::string());   /* a holder builds a PUT at its name's place */
    return now->empty() ? kCrossWait : step;
}
/* AN ITEM IS PUT ON AN AREA'S GROUND under `name`, goneNamed 1 = a gone row of that area names it. A map item that came back this way keeps
   the engine's map mark, so its id is kept in `back`: its rows and messages say made in play until it leaves again */
inline int BackNote(std::set<unsigned long long>* back, const std::string& name, int goneNamed)
{
    const unsigned long long id = coopgid::NameId(name);
    if (id == 0 || goneNamed == 0) return 0;
    back->insert(id);
    return 1;
}
/* the made mark of the item `name`, whose own mark is `mark` */
inline int BackMade(const std::set<unsigned long long>& back, const std::string& name, int mark)
{
    return (mark == 0 && !back.empty() && back.count(coopgid::NameId(name)) != 0) ? 1 : mark;
}
/* a GONE of `gone` reached the item that carries `carried`: 1 = one id, and the item goes by a name of another area now - nothing is removed */
inline int GoneIsOld(const std::string& gone, const std::string& carried)
{
    const unsigned long long id = coopgid::NameId(gone);
    return (id != 0 && id == coopgid::NameId(carried) && AreaOfName(gone) != AreaOfName(carried)) ? 1 : 0;
}
/* AN ADD OF AN ITEM THIS GAME IS PICKING UP: `asked` is the name its open TAKE says, took of qty units went into the inventory. The TAKE says
   the ADD's name from now on, so a second ask goes to the holder there. 1 = nothing is built: the item is not on the ground here */
inline int AddMeetsTake(const std::string& add, std::string* asked, int took, int qty)
{
    const unsigned long long id = coopgid::NameId(add);
    if (id == 0 || coopgid::NameId(*asked) != id) return 0;
    *asked = add;
    return took >= qty ? 1 : 0;
}
/* THE ANSWER "NO" TO SUCH A PICK-UP. heldBack 1 = an ADD came while it was under way; noSuch 1 = "no such item here"; stays 1 = the pick-up
   would end with the item in the inventory; asked: the name that was asked for, now: the name of the ADD. kHeldNot: as every other answer;
   kHeldAsk: the old name was asked for, so the item is asked for again under the new one; kHeldBack: the holder keeps the item, so it goes
   back on this ground at the place the ADD said. */
enum { kHeldNot = 0, kHeldAsk = 1, kHeldBack = 2 };
inline int HeldAnswer(int heldBack, int noSuch, int stays, const std::string& asked, const std::string& now)
{
    if (heldBack == 0) return kHeldNot;
    if (noSuch != 0) return asked != now ? kHeldAsk : kHeldNot;
    return stays != 0 ? kHeldBack : kHeldNot;
}
/* TWO HOLDERS EACH HAVE THE ITEM ON THEIR OWN GROUND: 1 = this game's, in area `mine`, stays. Both games ask with the same two areas. */
inline int CopyStays(int mine, int theirs) { return mine < theirs ? 1 : 0; }
/* THE RECORD OF `area` LISTS AN ID: found 1 = an item of that id lies on this game's ground outside `area`, foundArea = the area its name says
   (-1 = it carries none), foundSure 1 = that ground is known now: this game holds it with its record applied, or another game holds it and
   gave the item its name. kIdHere: as every row; kIdBring: that item is this row's - it is brought here, never a second one built;
   kIdElsewhere: the item belongs to the other area - none is built, and this area's row ends. */
enum { kIdHere = 0, kIdBring = 1, kIdElsewhere = 2 };
inline int IdPlace(int area, int found, int foundArea, int foundSure)
{
    if (found == 0) return kIdHere;
    return (foundArea < 0 || foundArea == area || foundSure == 0) ? kIdBring : kIdElsewhere;
}
/* 1 = a ground record leaves this item out: this game's copy of an item of ANOTHER held area rolled over the border by itself - that area's
   record lists the item. One the area's own stored record lists already is written on. */
inline int RowIsStray(int nameArea, int area, int otherHolds, int recordLists)
{
    return (nameArea >= 0 && nameArea != area && otherHolds != 0 && recordLists == 0) ? 1 : 0;
}
/* A RECEIVING GAME PUTS ITS COPY WHERE THE HOLDER SAYS THE ITEM LIES. loaded 1 = that place is loaded here; mine 1 = this game holds it (its
   own ground is the word); have 0 = no copy here now, 1 = here, 2 = built, the engine does not list it yet; busy 1 = this game still
   handles the copy; near 1 = it lies there. kPlaceWait is looked at again once a second (PlaceEnds) until what held it up is over;
   the item leaving this ground ends it, a newer word replaces it, and an area loaded later is told by the answer to its listing. */
enum { kPlaceDone = 0, kPlacePut = 1, kPlaceWait = 2, kPlaceDrop = 3 };
const int kPlaceTries = 120;
inline int PlaceDecide(int loaded, int mine, int have, int busy, int isNear)
{
    if (loaded == 0 || mine != 0) return kPlaceDrop;
    if (have != 1 || busy != 0) return kPlaceWait;
    return isNear != 0 ? kPlaceDone : kPlacePut;
}
/* 1 = the entry ends after this look */
inline int PlaceEnds(int decided, int* tries) { return (decided != kPlaceWait || ++*tries >= kPlaceTries) ? 1 : 0; }
/* 1 = a stored record's row sets the place of the item kept for it: the item lies elsewhere, nothing here guards it, and this ground is not
   newer than the record (written by this game itself, with the area loaded here ever since) */
inline int RecordPlaces(int within, int guarded, int writerMine, int keptLoaded)
{
    return (within == 0 && guarded == 0 && (writerMine == 0 || keptLoaded == 0)) ? 1 : 0;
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
        if (SharedAddrFits((*v)[(size_t)f->second], live[i].addr, live[i].cur, &live[i].obj) == 0) continue;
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
        if (live[i].obj.ok != 0 || f == byAddr.end() || f->second != j) (*v)[(size_t)j].obj = live[i].obj;
        if (f == byAddr.end() || f->second != j) (*v)[(size_t)j].made = 0;   /* another object stands for the row now: how the last one was made says nothing of it */
        ++matched;
    }
    return matched;
}
/* a new row at the end; 1 = added, 2 = added after the oldest row was dropped (the cap) */
inline int SharedAppend(std::vector<SharedRow>* v, const void* addr, const coopground::GroundKeyParts& key, const char* name, int qty, int fromDiff,
                        const coopground::ObjId* obj = 0, int made = 0)
{
    int dropped = 0;
    if ((int)v->size() >= kSharedCap) { v->erase(v->begin()); dropped = 1; }
    SharedRow r;
    r.addr = addr; r.key = key; r.fromDiff = fromDiff != 0 ? 1 : 0; r.missed = 0; r.qty = qty; r.name[0] = 0;
    r.told = key; r.made = made != 0 ? 1 : 0; if (obj != 0) r.obj = *obj;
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
   row naming `addr` named a freed object: its address is cleared. 0 = refreshed, 1 = added, 2 = added after the cap dropped the oldest.
   The other games know it at `key` from now on. obj: the object's own words (0 = not read); made 1: it is made during play. */
inline int SharedAdd(std::vector<SharedRow>* v, const void* addr, const coopground::GroundKeyParts& key, const char* name, int qty, int fromDiff,
                     const coopground::ObjId* obj = 0, int made = 0)
{
    int at = -1;
    for (size_t i = 0; i < v->size() && at < 0; ++i) if (SharedAddrFits((*v)[i], addr, key, obj) != 0) at = (int)i;
    for (size_t i = 0; i < v->size() && at < 0; ++i)
    {
        const SharedRow& r = (*v)[i];
        if (coopground::GroundKeySame(r.key, key) != 0 && (r.addr == 0 || addr == 0 || r.addr == addr)) at = (int)i;
    }
    SharedClearAddr(v, addr, at);
    if (at < 0) return SharedAppend(v, addr, key, name, qty, fromDiff, obj, made);
    SharedRow& r = (*v)[(size_t)at];
    if (addr != 0) r.addr = addr;
    r.key = key; r.qty = qty; r.missed = 0; r.told = key; r.restLooks = 0;
    if (obj != 0 && obj->ok != 0) r.obj = *obj;
    if (made != 0) r.made = 1;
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
/* 1 = the holder tells where an item that moved by itself rests now: the compare's mark on a GROUND ADD that names an item by its shared name
   and says a key beside it - the item's place. A catch-up answer's naming ADD has the same form without the mark (0 in that column). */
inline int IsMoveTold(int op, int slotX, int idKind, int slotY = 0)
{
    return (op == 0 && slotX == kDiffAddMark && slotY == 0 && idKind == coopgname::kIdNameFor) ? 1 : 0;   /* a second mark: IsPlacedAdd - the compare's ADD of a new item may carry both */
}
/* 1 = a GROUND ADD that says beside the item's name the place it lies at now (OffNamePlace): the item is built, or this game's copy put, there.
   Its mark is in the second slot column, 0 in every other ground ADD */
const int kPlacedMark = 1;
inline int IsPlacedAdd(int op, int slotY, int idKind)
{
    return (op == 0 && slotY == kPlacedMark && idKind == coopgname::kIdNameFor) ? 1 : 0;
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
inline int NameAtIndexed(const coopgname::NameTable& t, const std::map<const void*, int>& idx, const void* addr, const coopground::GroundKeyParts& cur,
                         const coopground::ObjId* obj = 0)
{
    std::map<const void*, int>::const_iterator f = idx.find(addr);
    if (f == idx.end()) return -1;
    const coopgname::NameRow& r = t.row[f->second];   /* a row changed since the index was made names nothing here */
    return (r.used != 0 && r.addr == addr && coopgname::NameRowIs(r, cur, obj) != 0) ? f->second : -1;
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

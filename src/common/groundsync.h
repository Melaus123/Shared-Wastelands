#pragma once
/* src/common/groundsync.h - T-697 STEP 2: WHAT A GAME DOES WITH AN AREA'S GROUND RECORD (groundrec.h).
 *
 * The area's holder writes the area's whole ground as one record; a game keeps the newest record of each area it is told of; the
 * holder of a loaded, settled area applies the stored record to its ground before it writes (after a restart the record is the only
 * memory of which items lay there). These are the decisions, without the engine:
 *
 *   GsKeepArrived    - an arriving record replaces the kept copy unless its generation is lower
 *   GsApplyNeeded    - the stored record is newer than the ground this game has (applied or written)
 *   GsWriteChoice    - seed (this game holds no copy) or update (known generation + 1)
 *   GsRefuseAnswer   - what a game does with the world server's GROUND_REFUSE (message 71)
 *   GsStoredWait     - wait for the stored record the world server named, or give the area up after a bounded wait (fold 1, L1)
 *   GsKnownAfterRefuse, GsStaleHolderTake, GsHolderStep, GsChangedAfter - T-1100 (a hand-over's changes on the previous holder)
 *   GsApplyPlan      - per record row: keep / take over / build; per local item no row lists: remove (only after a whole walk of a
 *                      record that lists every item, or a map item a gone row names; never a guarded item)
 *   GsGoneCarry, GsGoneFold - T-1587 (protocol 218): the gone lists' union (game and world server) and the world server's fold of a
 *                      reported gone row (GROUND_GONE); GsGoneUnfold its END
 *   GsRowSeesAgain   - the only row that ends a gone row: a MADE row of its name (a map row is an area file's copy)
 *   GsGoneTake       - the world server's take of a holder's write: its held gone rows kept, their map rows taken out
 *   GsGoneOnlyChange - the record the take sent back to its writer is an entry merge, not a lost write
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <string>
#include <vector>
#include "groundrec.h"
#include "groundname.h"

namespace coopgsync {

/* ---- generations ---- */
/* 1 = the arriving record (generation newGen) is kept: this game has no copy of the area's record, or newGen is not lower than the
   kept copy's (an equal generation is the writer's own echo, or the same record again) */
inline int GsKeepArrived(int haveCopy, unsigned int copyGen, unsigned int newGen)
{
    if (haveCopy == 0) return 1;
    return newGen >= copyGen ? 1 : 0;
}
/* 1 = the stored record must be applied to this game's ground: one is stored, and this game's ground is not already that record or a
   newer one (haveMine 0: nothing applied or written here since the start - a restarted game always applies) */
inline int GsApplyNeeded(int haveStored, unsigned int storedGen, int haveMine, unsigned int mineGen)
{
    if (haveStored == 0) return 0;
    if (haveMine == 0) return 1;
    return storedGen > mineGen ? 1 : 0;
}
/* The next write: a SEED (generation 1) when this game knows of no record of the area, else an UPDATE at known + 1. Returns 1 = seed,
   0 = update; *genOut the generation to write. */
const unsigned int kGsSeedGen = 1u;
inline int GsWriteChoice(int haveCopy, unsigned int knownGen, unsigned int* genOut)
{
    if (haveCopy == 0) { if (genOut) *genOut = kGsSeedGen; return 1; }
    if (genOut) *genOut = knownGen + 1u;
    return 0;
}

/* ---- the world server's refusal (GROUND_REFUSE) ---- */
/* fold 1 (M3): an OLDER or SAME-GENERATION refusal means another holder's record is stored past this game's ground - it is applied
   (waited for when not here yet) before this game writes again; re-sending stored + 1 from this game's own ground would erase that
   holder's changes. There is no "write again" answer any more. */
const int kGsActApplyStored = 2;  /* a seed but a record exists, older, or the same generation with other bytes: apply the stored
                                     record first (wait for it), then write an update */
const int kGsActSeed = 3;         /* an update, but no record exists: forget the copy, write a seed */
const int kGsActDrop = 4;         /* not the holder, or a write that can never be taken: nothing is resent */
inline int GsRefuseAnswer(int reason, unsigned int storedGen, unsigned int* knownOut)
{
    if (knownOut) *knownOut = storedGen;
    if (reason == coopgrec::kGrRefuseOlder || reason == coopgrec::kGrRefuseSameGen || reason == coopgrec::kGrRefuseSeedExists) return kGsActApplyStored;
    if (reason == coopgrec::kGrRefuseNoRecord) return kGsActSeed;
    return kGsActDrop;   /* kGrRefuseNotHolder, and the reasons a correct writer never earns (id, bytes, area, writer slot, position) */
}
inline const char* GsActName(int act)
{
    return act == kGsActApplyStored ? "the stored record is applied first, then an update is written"
         : act == kGsActSeed ? "the copy is forgotten and a seed is written"
         : act == kGsActDrop ? "dropped (nothing resent)" : "?";
}

/* ---- waiting for the stored record (fold 1, L1) ---- */
/* The holder must apply the record the world server named (knownGen) before it writes; it waits while that record has not arrived
   here (none kept, or the kept one is older). A record that never arrives - it was unreadable here, or its message was lost - would
   hold the area forever, so the wait is BOUNDED: past kGsStoredWaitMs the area is given up (no apply, no write - writing past a record
   this game cannot read would erase its contents) until a readable record arrives, the link is renewed or the world is torn down.
   Returns kGsWaitNo (nothing to wait for), kGsWaitYes, kGsWaitGiveUp. */
const unsigned int kGsStoredWaitMs = 30000u;
const int kGsWaitNo = 0, kGsWaitYes = 1, kGsWaitGiveUp = 2;
inline int GsStoredWait(int knownHave, unsigned int knownGen, int haveMine, unsigned int mineGen, int srvHave, unsigned int srvGen,
                        unsigned int waitedMs)
{
    if (knownHave == 0 || knownGen <= (haveMine != 0 ? mineGen : 0u)) return kGsWaitNo;
    if (srvHave != 0 && srvGen >= knownGen) return kGsWaitNo;
    return waitedMs >= kGsStoredWaitMs ? kGsWaitGiveUp : kGsWaitYes;
}
/* 1 = the area's stored record is not on this game's ground yet: one is kept here and not applied, or the world server named a newer one
   than this ground is (still awaited, or given up). An item named and sent before that record is applied never pairs with its row, so the
   row would be built as a second item, and a gone row would leave it as just added */
inline int GsStoredPending(int knownHave, unsigned int knownGen, int srvHave, unsigned int srvGen, int haveMine, unsigned int mineGen)
{
    if (GsApplyNeeded(srvHave, srvGen, haveMine, mineGen) != 0) return 1;
    return (knownHave != 0 && knownGen > (haveMine != 0 ? mineGen : 0u)) ? 1 : 0;
}
/* T-1100: a write raises the known generation to the written one before the world server answers. When the answer refuses this game's
   LATEST write, the world server never held that generation: the known generation goes back to what it was just before the write
   (sentKnownHave / sentKnownGen), never below a record of the area that arrived meanwhile (srvHave / srvGen) - else GsStoredWait would
   wait for a record that does not exist and give the area up. */
inline void GsKnownAfterRefuse(int sentKnownHave, unsigned int sentKnownGen, int srvHave, unsigned int srvGen, int* knownHaveOut, unsigned int* knownGenOut)
{
    unsigned int g = (sentKnownHave != 0) ? sentKnownGen : 0u;
    if (srvHave != 0 && srvGen > g) g = srvGen;
    if (knownHaveOut) *knownHaveOut = (sentKnownHave != 0 || srvHave != 0) ? 1 : 0;
    if (knownGenOut) *knownGenOut = g;
}

/* ---- T-1100: a change the area's previous holder made inside the hand-over window ---- */
/* The area moved to this game while the previous holder still believed it held it: that game's drop / pick-up went out as a plain ground
   ADD / GONE (a holder's own send - never a catch-up's naming ADD) and reached this game after it became the holder. This game takes it
   onto its ground and its record (as it takes another game's drop / pick-up request) when the sender is the game this game's area map
   named holder just before it named this game. Every input is a fact this game has: iHold (its own holder verdict), catchUp (the
   message is a catch-up naming ADD), senderSlot (the slot of the game the message came from), holderBefore (the holder this game's
   area map named just before this game, -1 none). 1 = taken; 0 = refused, as before. */
inline int GsStaleHolderTake(int iHold, int catchUp, int senderSlot, int holderBefore)
{
    if (iHold == 0 || catchUp != 0) return 0;
    return (senderSlot >= 0 && holderBefore >= 0 && senderSlot == holderBefore) ? 1 : 0;
}
/* The area map's holder sequence per area: *last is the last real holder (a slot >= 0) a map named, *before the one named before it.
   A map naming nobody or no row (named < 0) changes neither; the same holder again changes neither. */
inline void GsHolderStep(int* last, int* before, int named)
{
    if (named < 0 || named == *last) return;
    *before = *last;
    *last = named;
}
/* The order rule of the apply guard (replaces the ~10 s clock): an item added or changed here (noted at notedAt) is newer than the
   stored record when it was noted at or after the record arrived (since). GetTickCount values, unsigned difference. 1 = newer. */
inline int GsChangedAfter(int noted, unsigned int notedAt, unsigned int since)
{
    return (noted != 0 && (int)(notedAt - since) >= 0) ? 1 : 0;
}
/* T-1100 fold 1 (MED-1): the apply guard is EITHER rule - the order rule above, or the clock it replaced (noted within windowMs of now):
   an older record can arrive AFTER a fresh change (the writer's record goes through the world server, its ADD game to game), and the
   order rule alone would let that record remove the fresh drop. 1 = guarded. */
inline int GsRecentGuard(int noted, unsigned int notedAt, unsigned int since, unsigned int now, unsigned int windowMs)
{
    if (noted == 0) return 0;
    if (GsChangedAfter(noted, notedAt, since) != 0) return 1;
    return (now - notedAt < windowMs) ? 1 : 0;
}

/* ---- fold 2 (item 4): the same generation, other bytes ---- */
/* A record arrives at the very generation this game's ground is (mineGen) but with rows other than this game's last write of it
   (lastTail, kept through a link loss): that write was lost and another holder stored the same number. Without this the stored
   record would never be applied (stored > mine is false) and this game's next write would replace it. 1 = apply it (forced). */
inline int GsSameGenOther(int haveMine, unsigned int mineGen, unsigned int newGen, const std::vector<char>& lastTail, const std::vector<char>& newTail)
{
    if (haveMine == 0 || newGen != mineGen || lastTail.empty()) return 0;
    return newTail == lastTail ? 0 : 1;
}
/* ---- fold 2 (item 7): one write in flight per area ---- */
/* A write is answered by the world server's RECORD_SEQ echo (taken) or GROUND_REFUSE; until then (bounded by kGsFlightMaxMs - a write
   the server could not store gets neither) the area is not written again, so a second write cannot undo a refusal's answer. 1 = held. */
const unsigned int kGsFlightMaxMs = 10000u;
inline int GsFlightHolds(int inFlight, unsigned int ageMs) { return (inFlight != 0 && ageMs < kGsFlightMaxMs) ? 1 : 0; }

/* ---- fold 3 (MED-1): an area written with items left out while unconfirmed stays owed ---- */
/* A write that left out notConfirmed items keeps the area marked, so the next write (no sooner than kGsUnconfRetryMs) carries them
   once they settle. Bounded: past kGsUnconfMaxMs (longer than the drop re-send and claim limits) an item that never settles stops
   re-marking the area (a real change still marks it). sinceMs: how long items have been left out. 1 = keep the area marked. */
const unsigned int kGsUnconfRetryMs = 3000u;
const unsigned int kGsUnconfMaxMs = 90000u;
inline int GsUnconfKeep(unsigned int notConfirmed, unsigned int sinceMs)
{
    if (notConfirmed == 0) return 0;
    return sinceMs < kGsUnconfMaxMs ? 1 : 0;
}
/* fold 4 (item 2): the clock restarts when the count of left-out items FALLS (one settled - the rest are newer or still settling);
   a rise keeps it. 1 = restart (and a give-up is lifted). */
inline int GsUnconfRestart(unsigned int prevCount, unsigned int nowCount) { return nowCount < prevCount ? 1 : 0; }
/* fold 4 (item 1): how an unconfirmed item is written. Before the give-up: left out and counted in the cut (an apply of the record
   removes nothing). After it (kGsUnconfMaxMs): an item that is LEAVING this ground (a removal waiting for its claim, an item held for a
   TAKE) is left out WITHOUT a cut - it is going, and a row would bring it back on a later apply; any other (a drop never confirmed -
   it lies on this holder's ground) is written as a normal row, so the record is whole again and applies can remove. */
const int kGsUnconfCut = 1, kGsUnconfOmit = 2, kGsUnconfRow = 3;
inline int GsUnconfHow(int gaveUp, int leaving)
{
    if (gaveUp == 0) return kGsUnconfCut;
    return leaving != 0 ? kGsUnconfOmit : kGsUnconfRow;
}

/* ---- the apply plan ---- */
const int kGsGuardSpill = 1;    /* a spill / copy item still to be removed here: never kept, taken over or removed by the plan */
const int kGsGuardOwn = 2;      /* this game's own unconfirmed or pending drop, a removal waiting for its claim, an item held for a TAKE:
                                   never taken over or removed (a name it already carries still keeps it) */
const int kGsGuardRecent = 4;   /* fold 1 (M6): added to (fold 2: or changed on) this ground after the stored record arrived or in the last
                                   ~10 s (T-1100 fold 1: GsRecentGuard - either rule; a record from around a holder change can be older than it):
                                   never removed, its quantity never set (it may still be kept or taken over) */
const int kGsGuardSpot = 8;     /* T-1129: an item a shop spot holds here - the area file is its source: never removed, its quantity never
                                   set (it may still be kept or taken over, so a record row of it builds nothing beside it). T-1587: the one
                                   exception - a gone entry names it (GsSpotGoneYield): it was taken after the area file was saved */
struct GsLocal
{
    std::string name;   /* the name the item carries here, "" = none */
    std::string key;    /* its current key */
    int qty, q100, guard;
    int made;           /* T-1429 s16 (F1796 design b): 1 = made during play (groundrec.h GrMadeRule), 0 = a MAP item - removed only by a
                           gone row. Default 1 = the rule before s16 (an unlisted item is removed); the game sets it from the item's read */
    long long fileStamp;   /* T-1587: a spot item - the stamp of the area file loaded here (unix s, its writer's clock), 0 = not known */
    int fileWriter;        /* T-1587: that file's writer slot, -1 = not known */
    int keptLoaded;        /* T-1587 review fold 2: this game kept the area loaded since before the applied record arrived (GsLoadedBefore) */
    unsigned long long recId;   /* T-1561: an item carrying no name: the id this game knows for it (read back from its own saved record, or
                                   kept apart by a record write - items.cpp g_grRecId), 0 = none */
    GsLocal() : qty(1), q100(0), guard(0), made(1), fileStamp(0), fileWriter(-1), keptLoaded(0), recId(0) {}
};
struct GsRow
{
    std::string name;   /* the record row's name */
    std::string key;    /* the key the row's item has at the row's position (the caller composes it), "" = none */
    int qty, q100;
    int gone;           /* fold 1 (M6): the row's name left this ground recently (the removed-name memory): never built */
    int made;           /* the row's item was made during play (groundrec.h kGrMade): built back when it is missing here, unless a gone entry names it (T-1587) */
    int closed;         /* T-1587 fold 3: this game's own area close dropped this record's made rows unwritten (GsClosedDropsGone) - a made row is not built */
    int taken;          /* units of the row's item this game's own pickup took off the ground (GsTakenRows: a TAKE still out, or one this game's
                           holding just ended) - 0 = none. The row stands for qty - taken here: not built when nothing is left */
    GsRow() : qty(1), q100(0), gone(0), made(0), closed(0), taken(0) {}
};
const int kGsKeep = 1, kGsTakeOver = 2, kGsBuild = 3, kGsSkipGone = 4;   /* kGsSkipGone: no item here, and its name left recently - not built */
const int kGsSkipMade = 5;   /* T-1587: no item here, the row's item was made during play and a gone entry names it - it left this ground: not built */
const int kGsSkipTaken = 6;  /* no item here, and this game's own pickup took the whole row (GsRow.taken) - it is in that picker's inventory: not built */
/* the units a row stands for on this game's ground: its quantity less what this game's own pickup took (never below 0) */
inline int GsRowWant(const GsRow& row) { return (row.taken > 0) ? (row.taken >= row.qty ? 0 : row.qty - row.taken) : row.qty; }
/* T-1533 D1 fix (T3320): WHERE THE CARRY-OVER PUTS A ROW'S CARRIED ID on this game's live item (items.cpp, the record apply's
   carry-over). act / local: the plan's for the row; liveName: the name the live item carries here ("" = none). An item taken over
   binds the row's name (the apply binds it there anyway); an item kept that carries a name binds it (a name K takes K^id - NameBind's
   carry-over - or the id name it already has); an item kept that carries NO name (world loot never announced) keeps the id apart from
   the name table (RecIdPut, as the keep path and the record write do) - naming is not publishing. A row with no live item: none. */
const int kGsCarryNone = 0, kGsCarryBind = 1, kGsCarryRecId = 2;
inline int GsCarryHow(int act, int local, const std::string& liveName)
{
    if (local < 0) return kGsCarryNone;
    if (act == kGsTakeOver) return kGsCarryBind;
    if (act != kGsKeep) return kGsCarryNone;
    return liveName.empty() ? kGsCarryRecId : kGsCarryBind;
}
struct GsPlan
{
    std::vector<int> act;            /* per row: kGsKeep / kGsTakeOver / kGsBuild / kGsSkipGone / kGsSkipMade / kGsSkipTaken */
    std::vector<int> local;          /* per row: the local item it keeps or takes over, -1 = built or skipped */
    std::vector<int> fixQty;         /* fold 1 (M5): per row, 1 = the kept / taken-over item's quantity is not the row's - set it to the row's */
    std::vector<size_t> remove;      /* local items no row lists, to remove */
    std::vector<int> removeGone;     /* T-1429 s16: per remove entry, the gone row that removes a map item (-1 = an item made during play) */
    std::vector<size_t> keptMap;     /* T-1429 s16: unlisted MAP items kept - no gone row names them */
    int kept, taken, built, removeHeld, guarded, skippedGone, skippedMade, qtyFixes, qtyGuarded;   /* removeHeld: unlisted items left alone because the walk or the record was not whole; qtyGuarded: quantity fixes left out on a guarded item */
    int mapKept, goneRemoved;        /* T-1429 s16: keptMap.size(); map items removed by a gone row */
    std::vector<int> removeSpot;     /* T-1587: per remove entry, 1 = a spot item removed by its gone entry (GsSpotGoneYield) */
    int spotGoneRemoved;             /* T-1587: removeSpot entries that are 1 */
    int spotKeptNewer, spotKeptClock, spotKeptUsed;   /* T-1587: spot items a gone entry names but kept - the file is newer; not one clock; the entry removed another */
    int liveMadeKept;                /* T-1587 review fold 2: unlisted made items kept - this game kept the area loaded the whole time (GsUnlistedMadeKept) */
    int skippedTaken, takenPart;     /* rows this game's own pickup took whole (kGsSkipTaken); rows it took part of - built or kept at qty - taken */
    int byRecId, byKey, byKeyIdRow;  /* T-1561: rows matched to an unnamed item by the id it knows (GsPick mode 0); rows matched by the key
                                        (modes 1 and 2 - the position fallback); of those, rows that carry an id */
    GsPlan() : kept(0), taken(0), built(0), removeHeld(0), guarded(0), skippedGone(0), skippedMade(0), qtyFixes(0), qtyGuarded(0), mapKept(0), goneRemoved(0), spotGoneRemoved(0),
               spotKeptNewer(0), spotKeptClock(0), spotKeptUsed(0), liveMadeKept(0), skippedTaken(0), takenPart(0), byRecId(0), byKey(0), byKeyIdRow(0) {}
};
/* T-1533 D1: one item's name on both sides - the same id, or (a name from before ids on one side) the same key part */
inline int GsSameName(const std::string& a, const std::string& b) { return coopground::GroundNameSame(a.c_str(), b.c_str()); }
/* T-1533 D1 re-check 2026-12-05 (LOW 5): THE GONE LIST'S MATCH. The key bindings this game knows (a name with no id, K, that took
   the id x here: groundname.h NameKeyBindNote) - key[i] was bound to id[i]. GsSameNameB: two names with ids - the same id; two with
   none - the same key; one with none (K) and one with an id (K^x) - only when K was bound to x here (two items in one tenth, one with
   an id and one without, are never one item by their key text alone). */
struct GsBinds { std::vector<std::string> key; std::vector<unsigned long long> id; };
inline int GsKeyBoundTo(const GsBinds* b, const std::string& plain, unsigned long long id)
{
    if (b == 0 || id == 0) return 0;
    const int n = coopground::GroundNameBaseLen(plain.c_str());
    for (size_t i = 0; i < b->key.size() && i < b->id.size(); ++i)
        if (b->id[i] == id && b->key[i].size() == (size_t)n && plain.compare(0, (size_t)n, b->key[i]) == 0) return 1;
    return 0;
}
inline int GsSameNameB(const std::string& a, const std::string& b, const GsBinds* binds)
{
    const unsigned long long ia = coopground::GroundNameIdOf(a.c_str()), ib = coopground::GroundNameIdOf(b.c_str());
    if (ia != 0 && ib != 0) return ia == ib ? 1 : 0;
    if (GsSameName(a, b) == 0) return 0;   /* the key parts differ */
    if (ia == 0 && ib == 0) return 1;
    return ia == 0 ? GsKeyBoundTo(binds, a, ib) : GsKeyBoundTo(binds, b, ia);
}
/* a name (with or without its id tail) is this unnamed item's key: its key part is the key */
inline int GsNameIsKey(const std::string& name, const std::string& key)
{
    const int b = coopground::GroundNameBaseLen(name.c_str());
    return (!key.empty() && (size_t)b == key.size() && name.compare(0, (size_t)b, key) == 0) ? 1 : 0;
}
/* ---- ONE LOOKUP FOR THE LISTS OF NAMES ----
   An area's gone list only grows, so a pass that compares every row of one list with every row of another costs more each time an item
   leaves the ground. Each pass below parses every name once and looks it up here instead. The rules are the ones above, unchanged:
   GsIxFirst answers the first row GsSameName (loose 1) or GsSameNameB (loose 0) would find in list order.
   GsNameIndex: names in list order (Add), found by id, by id and key part (id 0 = a name with none), or by key part alone; the entries of
   one lookup are chained in list order. row: the caller's number for the entry. GsNameWork counts what was done (the tests' limit). */
struct GsNameWork { unsigned long parses, compares; GsNameWork() : parses(0), compares(0) {} };
struct GsNamePart { unsigned long long id; std::string base; unsigned int hash; GsNamePart() : id(0), hash(0) {} };
inline void GsPartSet(GsNamePart* p, unsigned long long id, const std::string& base)
{
    unsigned int h = 2166136261u;
    for (size_t i = 0; i < base.size(); ++i) h = (h ^ (unsigned int)(unsigned char)base[i]) * 16777619u;
    p->id = id; p->base = base; p->hash = h;
}
inline void GsPartOf(const std::string& name, GsNamePart* p, GsNameWork* w)
{
    if (w != 0) ++w->parses;
    GsPartSet(p, coopground::GroundNameIdOf(name.c_str()), name.substr(0, (size_t)coopground::GroundNameBaseLen(name.c_str())));
}
const int kGsIxId = 0, kGsIxName = 1, kGsIxBase = 2;
class GsNameIndex
{
public:
    explicit GsNameIndex(GsNameWork* w = 0) : work(w) {}
    void Clear() { ent.clear(); for (int k = 0; k < 3; ++k) slot[k].clear(); }
    size_t Size() const { return ent.size(); }
    int Row(int e) const { return ent[(size_t)e].row; }
    unsigned long long IdOf(int e) const { return ent[(size_t)e].p.id; }
    int Next(int kind, int e) const { return ent[(size_t)e].next[kind]; }
    void Add(const GsNamePart& p, int row)
    {
        Ent n; n.p = p; n.row = row;
        ent.push_back(n);
        if (ent.size() * 2 > slot[0].size()) { Grow(ent.size() * 4); return; }
        for (int k = 0; k < 3; ++k) Link(k, (int)ent.size() - 1);
    }
    /* the first entry with that id / that id and key part / that key part, -1 none */
    int First(int kind, const GsNamePart& p) const { return First(kind, p.id, p.base, p.hash); }
    int First(int kind, unsigned long long id, const std::string& base, unsigned int hash) const
    {
        if (ent.empty() || Keyed(kind, id, base) == 0) return -1;
        return slot[kind][Find(kind, id, base, hash)];
    }
private:
    struct Ent
    {
        GsNamePart p; int row; int next[3], tail[3];   /* tail: the chain's last entry, kept at its first one */
        Ent() : row(0) { for (int k = 0; k < 3; ++k) { next[k] = -1; tail[k] = -1; } }
    };
    std::vector<Ent> ent;
    std::vector<int> slot[3];
    GsNameWork* work;
    static int Keyed(int kind, unsigned long long id, const std::string& base) { return (kind == kGsIxId) ? (id != 0 ? 1 : 0) : (base.empty() ? 0 : 1); }
    size_t Find(int kind, unsigned long long id, const std::string& base, unsigned int hash) const
    {
        const std::vector<int>& t = slot[kind];
        const size_t mask = t.size() - 1;
        unsigned long long m = (kind == kGsIxBase) ? 0ULL : id;
        if (kind != kGsIxId) m ^= (unsigned long long)hash << 7;
        m *= 0x9E3779B97F4A7C15ULL;
        size_t at = (size_t)(m >> 40) & mask;
        for (; t[at] >= 0; at = (at + 1) & mask)
        {
            const GsNamePart& e = ent[(size_t)t[at]].p;
            if (work != 0) ++work->compares;
            if (kind != kGsIxBase && e.id != id) continue;
            if (kind != kGsIxId && (e.hash != hash || e.base != base)) continue;
            break;
        }
        return at;
    }
    void Link(int kind, int e)
    {
        const GsNamePart& p = ent[(size_t)e].p;
        if (Keyed(kind, p.id, p.base) == 0) return;
        int& head = slot[kind][Find(kind, p.id, p.base, p.hash)];
        if (head < 0) { head = e; ent[(size_t)e].tail[kind] = e; return; }
        ent[(size_t)ent[(size_t)head].tail[kind]].next[kind] = e;
        ent[(size_t)head].tail[kind] = e;
    }
    void Grow(size_t want)
    {
        size_t n = 64;
        while (n < want) n *= 2;
        for (int k = 0; k < 3; ++k) slot[k].assign(n, -1);
        for (size_t i = 0; i < ent.size(); ++i) for (int k = 0; k < 3; ++k) { ent[i].next[k] = -1; ent[i].tail[k] = -1; }
        for (size_t i = 0; i < ent.size(); ++i) for (int k = 0; k < 3; ++k) Link(k, (int)i);
    }
};
/* the key bindings as an index: entry = the key K with the id it was bound to */
inline void GsBindIndex(const GsBinds* b, GsNameIndex* out)
{
    out->Clear();
    if (b == 0) return;
    GsNamePart p;
    for (size_t i = 0; i < b->key.size() && i < b->id.size(); ++i) { if (b->id[i] == 0) continue; GsPartSet(&p, b->id[i], b->key[i]); out->Add(p, (int)i); }
}
inline int GsIxMin(int a, int b) { return a < 0 ? b : (b < 0 ? a : (a < b ? a : b)); }
/* the first entry of `ix` that names the item `p` names: loose 1 as GsSameName, loose 0 as GsSameNameB with `binds` (0 = none known) */
inline int GsIxFirst(const GsNameIndex& ix, const GsNamePart& p, const GsNameIndex* binds, int loose)
{
    if (p.id != 0)
    {
        const int byId = ix.First(kGsIxId, p);
        if (loose == 0 && (binds == 0 || binds->First(kGsIxName, p) < 0)) return byId;
        return GsIxMin(byId, ix.First(kGsIxName, 0, p.base, p.hash));
    }
    if (loose != 0) return ix.First(kGsIxBase, p);
    int at = ix.First(kGsIxName, p);
    for (int b = (binds != 0) ? binds->First(kGsIxBase, p) : -1; b >= 0; b = binds->Next(kGsIxBase, b)) at = GsIxMin(at, ix.First(kGsIxName, binds->IdOf(b), p.base, p.hash));
    return at;
}
template <class T> inline void GsIxAddNames(const std::vector<T>& v, GsNameIndex* ix, GsNameWork* w)
{
    GsNamePart p;
    for (size_t i = 0; i < v.size(); ++i) { GsPartOf(v[i].name, &p, w); ix->Add(p, (int)i); }
}
/* the MADE rows of a record (map 0), or its map rows (map 1) */
inline void GsIxAddRows(const std::vector<coopgrec::GroundRow>& rows, int map, GsNameIndex* ix, GsNameWork* w)
{
    GsNamePart p;
    for (size_t r = 0; r < rows.size(); ++r) if ((rows[r].made == 0 ? 1 : 0) == map) { GsPartOf(rows[r].name, &p, w); ix->Add(p, (int)r); }
}
/* does a gone row name this item (GsSameNameB)? names: the gone lists' names, binds: the key bindings - each filled by its owner when it changed */
struct GsGoneLook
{
    GsNameIndex names, binds;
    explicit GsGoneLook(GsNameWork* w = 0) : names(w), binds(w) {}
    int Named(const std::string& name) const { GsNamePart p; GsPartOf(name, &p, 0); return GsIxFirst(names, p, &binds, 0) >= 0 ? 1 : 0; }
};
/* 1 = the two lists name the same items in the same order */
inline int GsGoneSameNames(const std::vector<coopgrec::GroundGone>& a, const std::vector<coopgrec::GroundGone>& b)
{
    if (a.size() != b.size()) return 0;
    for (size_t i = 0; i < a.size(); ++i) if (a[i].name != b[i].name) return 0;
    return 1;
}
/* T-1429 s16 (F1796 design b): the gone row naming local item l - its name, else its current key - or -1 */
inline int GsGoneFind(const std::vector<coopgrec::GroundGone>& gone, const GsLocal& l, const GsBinds* binds = 0)
{
    for (size_t i = 0; i < gone.size(); ++i)
    {
        if (!l.name.empty() && GsSameNameB(gone[i].name, l.name, binds) != 0) return (int)i;   /* re-check 2026-12-05 (LOW 5) */
        if (!l.key.empty() && GsNameIsKey(gone[i].name, l.key) != 0) return (int)i;
    }
    return -1;
}
/* T-1429 s16: what an apply does with a local item no row used (not guarded): a MAP item (made 0) is removed only when a gone row
   names it (goneIdx >= 0) - an absent row means 'untouched', never 'gone'; an item made during play keeps the rule before s16 (removed). */
/* T-1429 s16 fold (review of ab86b2b6b): THE GONE LIST'S RULES. GsGoneNoteAdd: a name that left the ground is noted unless the record
   apply itself removed it (applying 1), the item was made during play (madeHint 1: its mark as it lay, read before the pickup; or
   srvRowMade 1: the kept record's row of that name says made) - an unlisted made item is removed anyway, so its note would only fill
   the cap - or it is noted already (the first note stands). T-1587 (protocol 218): a note never ages out and no note is dropped to
   make room - at kGrMaxGone (the hard bound, groundrec.h) the NEW note is refused (kGsNoteFull, *refused += 1; the caller logs it).
   flags: groundrec.h kGrGoneSpot for a spot item.
   GsGoneEnd: an ADD of the name here ends its note. GsGoneEndListed: a note whose name is written as a MADE row again ends (counted;
   T-1587 review fold 2: a map row of that name ends nothing - GsRowSeesAgain). Those two - the item seen on the ground again - and a
   spot row's upload echo (GsSpotGoneEnds) are the only ends of a note. */
const int kGsNoteAdded = 1, kGsNoteSkipApply = 2, kGsNoteSkipMade = 3, kGsNoteDup = 4, kGsNoteBadName = 5, kGsNoteFull = 6;
/* T-1636 (F2637): WHICH REMOVAL WRITES A GONE ROW. The road an item left this game's ground by:
   - kGsRoadPick: this game's own pick-up or destroy (a real pickup) - a row;
   - kGsRoadServedTake: a TAKE this game served as the area's holder - a row;
   - kGsRoadStaleHolder: this game, the holder now, taking the previous holder's pick-up (GsStaleHolderTake) - a row;
   - kGsRoadHolderApply: a removal APPLIED FROM THE HOLDER'S MESSAGE (its GROUND GONE, its answer to this game's ground compare) on a
     game that does not hold the area - NO row: the holder writes its own row when the removal is its own (its pick, a TAKE it
     served), and a compare answer is a correction of this game's ground, never an item leaving the world (T3754: 27 such rows
     named the holder's own eggs, and its gone-only pass deleted them);
   - kGsRoadRecordApply: a record apply's own removals - NO row (the record already decided them).
   Only kGsRoadHolderApply is ever set (items.cpp, around the holder-GONE apply's notes); a record apply is kept out by
   g_grcApplyingRemovals in GrcGoneRowNote, not by a road value. 1 = the road writes a gone row, 0 = it does not; an unknown road writes one (as before). */
const int kGsRoadPick = 0, kGsRoadServedTake = 1, kGsRoadStaleHolder = 2, kGsRoadHolderApply = 3, kGsRoadRecordApply = 4;
inline int GsRoadWritesGone(int road) { return (road == kGsRoadHolderApply || road == kGsRoadRecordApply) ? 0 : 1; }
inline int GsGoneNoteAdd(std::vector<coopgrec::GroundGone>* list, const std::string& name, unsigned int slot, unsigned int stamp, int applying,
                         int madeHint, int srvRowMade, unsigned int* refused, const GsBinds* binds = 0, unsigned int flags = 0)
{
    if (applying != 0) return kGsNoteSkipApply;
    if (!coopgrec::GrNameOk(name)) return kGsNoteBadName;
    if (madeHint == 1 || srvRowMade != 0) return kGsNoteSkipMade;
    for (size_t i = 0; i < list->size(); ++i) if (GsSameNameB((*list)[i].name, name, binds) != 0) return kGsNoteDup;   /* review 2026-12-04 (item 5): key part + id, as GsGoneFind */
    if (list->size() >= (size_t)coopgrec::kGrMaxGone) { if (refused) ++*refused; return kGsNoteFull; }   /* T-1587: the hard bound refuses the new note; no older note is dropped */
    coopgrec::GroundGone g; g.name = name; g.slot = slot; g.stamp = stamp; g.flags = flags & coopgrec::kGrGoneSpot;
    list->push_back(g);
    return kGsNoteAdded;
}
/* T-1587 (protocol 218): THE GONE LISTS' UNION. GsGoneCarry adds to *dst every row of src that *dst does not hold already and that no
   row of `rows` (0 = none) lists - a listed name lies on the ground again, so its row has ended. loose 0: names compared as the game
   compares them (GsSameNameB with the key bindings it knows); loose 1 (the world server, which knows no binding): an id, or a key part
   when one side carries no id (GsSameName) - the looser compare, so the world server never re-adds a row the game ended. skipSpot 1:
   rows flagged kGrGoneSpot are not carried (they keep the spot rule). Past kGrMaxGone a row is refused (*refused += 1), never one
   already held dropped. Returns the rows added. Used where a list meets another: an apply (the kept record's rows and this game's),
   a write (the kept record's rows the game's own list lacks), this game's own echoed write (the kept record's rows it lacked), and
   the world server's take of a write (its stored rows the write lacks). */
inline int GsGoneHeld(const std::vector<coopgrec::GroundGone>& list, const std::string& name, const GsBinds* binds, int loose)
{
    for (size_t i = 0; i < list.size(); ++i) if ((loose != 0 ? GsSameName(list[i].name, name) : GsSameNameB(list[i].name, name, binds)) != 0) return 1;
    return 0;
}
/* SEEN AGAIN (review fold 2): a row ends a gone row only when it is a MADE row of that name - the engine marks any item picked up into
   an inventory made during play and keeps the mark after a drop (F2567, Confirmed in the 1.0.68 instructions), so a picked-up item
   that is back on the ground is always a made row. A MAP row of that name is the area file's own copy (an older file loaded, a holder
   that has not yet taken another game's GONE): it never ends the gone row. The other end is the noting game's own ADD (GROUND_GONE
   with kGrGoneEnd: a drop-back, an undone pick, a partial pick's rest). */
inline int GsRowSeesAgain(const coopgrec::GroundRow& r, const std::string& name, const GsBinds* binds, int loose)
{
    if (r.made == 0) return 0;
    return (loose != 0 ? GsSameName(r.name, name) : GsSameNameB(r.name, name, binds)) != 0 ? 1 : 0;
}
inline int GsGoneCarry(std::vector<coopgrec::GroundGone>* dst, const std::vector<coopgrec::GroundGone>& src, const std::vector<coopgrec::GroundRow>* rows,
                       const GsBinds* binds, int loose, int skipSpot, unsigned int* refused, GsNameWork* work = 0)
{
    if (src.empty()) return 0;
    GsNameIndex held(work), made(work), bx(work);
    GsBindIndex(binds, &bx);
    GsIxAddNames(*dst, &held, work);
    if (rows != 0) GsIxAddRows(*rows, 0, &made, work);   /* only a made row ends a gone row (GsRowSeesAgain) */
    int added = 0;
    GsNamePart p;
    for (size_t i = 0; i < src.size(); ++i)
    {
        const coopgrec::GroundGone& g = src[i];
        if (skipSpot != 0 && (g.flags & coopgrec::kGrGoneSpot) != 0) continue;
        GsPartOf(g.name, &p, work);
        if (GsIxFirst(held, p, &bx, loose) >= 0 || GsIxFirst(made, p, &bx, loose) >= 0) continue;
        if (dst->size() >= (size_t)coopgrec::kGrMaxGone) { if (refused) ++*refused; continue; }
        dst->push_back(g);
        held.Add(p, (int)dst->size() - 1);
        ++added;
    }
    return added;
}
/* AN ENTRY MERGE: the rows of `src` (the record the world server's take sent back) that this game's list `dst` does not name join it, and
   each such name joins *names - its map item is taken off this ground. Past kGrMaxGone the row is refused, its name still said. Returns
   the rows refused. */
inline unsigned int GsGoneMergeNew(std::vector<coopgrec::GroundGone>* dst, const std::vector<coopgrec::GroundGone>& src, const GsBinds* binds,
                                   std::vector<std::string>* names, GsNameWork* work = 0)
{
    if (src.empty()) return 0;
    GsNameIndex held(work), bx(work);
    GsBindIndex(binds, &bx);
    GsIxAddNames(*dst, &held, work);
    unsigned int refused = 0;
    GsNamePart p;
    for (size_t i = 0; i < src.size(); ++i)
    {
        GsPartOf(src[i].name, &p, work);
        if (GsIxFirst(held, p, &bx, 0) >= 0) continue;
        if (dst->size() < (size_t)coopgrec::kGrMaxGone) { dst->push_back(src[i]); held.Add(p, (int)dst->size() - 1); } else ++refused;
        names->push_back(src[i].name);
    }
    return refused;
}
/* T-1587 (protocol 218): THE WORLD SERVER FOLDS A REPORTED GONE ROW (GROUND_GONE) INTO A STORED RECORD. A game that picked up an item
   reports its gone row at once, so a holder cut off before its next write cannot lose it. The fold: every row of the record carrying
   that exact name (GsSameNameB with no binding: the same id, or the same key when neither carries one) leaves the rows (the record
   was written before the pick), and the gone row joins the list unless it holds that name already. kGsFoldAdded: the record changed
   (*rowsOut counts the rows taken out); kGsFoldHave: nothing to change (the name is held and no row lists it); kGsFoldFull: the list is
   at kGrMaxGone - refused (the caller logs it), the record unchanged. */
const int kGsFoldAdded = 1, kGsFoldHave = 2, kGsFoldFull = 3, kGsFoldMadeRow = 4;
/* review fold 7: an END (GROUND_GONE kGrGoneEnd) takes the gone row of that exact name out of a list. 1 = one was taken out. */
inline int GsGoneUnfold(std::vector<coopgrec::GroundGone>* gone, const std::string& name)
{
    for (size_t i = 0; i < gone->size(); ++i) if (GsSameNameB((*gone)[i].name, name, 0) != 0) { gone->erase(gone->begin() + (long)i); return 1; }
    return 0;
}
/* ---- T-1587 review fold C: THE WORLD SERVER'S ENDS, in its own order ----
   An END (GROUND_GONE kGrGoneEnd) leaves a mark of its exact name (the item's id with it) stamped with the world server's own
   arrival count. Every gone row of that name that reaches the world server after it - a pick report, a row a holder's write carries
   - is late (the pick it reports came before the END: a game that applied the picker's GONE after the picker put the item back) and
   is refused, until a write lists the item as a row (it lies on the holder's ground again: a pick after that is a new pick and is
   taken). One mark per name; at kGrMaxGone the oldest goes (the caller counts and logs it). No PC clock is read. */
struct GsTomb { std::string name; unsigned long long seq; GsTomb() : seq(0) {} };
inline int GsTombHas(const std::vector<GsTomb>& t, const std::string& name)
{
    for (size_t i = 0; i < t.size(); ++i) if (GsSameNameB(t[i].name, name, 0) != 0) return 1;
    return 0;
}
/* 1 = the oldest mark went to make room */
inline int GsTombAdd(std::vector<GsTomb>* t, const std::string& name, unsigned long long seq)
{
    for (size_t i = 0; i < t->size(); ++i) if (GsSameNameB((*t)[i].name, name, 0) != 0) { if (seq > (*t)[i].seq) (*t)[i].seq = seq; return 0; }
    int dropped = 0;
    if (t->size() >= (size_t)coopgrec::kGrMaxGone)
    {
        size_t o = 0;
        for (size_t i = 1; i < t->size(); ++i) if ((*t)[i].seq < (*t)[o].seq) o = i;
        t->erase(t->begin() + (long)o);
        dropped = 1;
    }
    GsTomb m; m.name = name; m.seq = seq;
    t->push_back(m);
    return dropped;
}
/* the marks a write's rows name (any row, made or the map's) are lifted. Out: how many. */
inline unsigned int GsTombLift(std::vector<GsTomb>* t, const std::vector<coopgrec::GroundRow>& rows, GsNameWork* work = 0)
{
    if (t->empty() || rows.empty()) return 0;
    GsNameIndex listed(work);
    GsIxAddNames(rows, &listed, work);
    std::vector<GsTomb> keep;
    unsigned int n = 0;
    GsNamePart p;
    for (size_t i = 0; i < t->size(); ++i)
    {
        GsPartOf((*t)[i].name, &p, work);
        if (GsIxFirst(listed, p, 0, 0) >= 0) ++n; else keep.push_back((*t)[i]);
    }
    if (n != 0) t->swap(keep);
    return n;
}
/* GROUND_GONE's arrival at the world server: `g` (a pick report, or an END) joins the rows waiting for the area (pend) in arrival
   order. An END takes the waiting reports of its name out, marks the name (seq: the world server's arrival count) and waits itself
   (one per name). A report of a marked name is late (refused). Results: kGsArriveAdded / Have (already waiting) / Late / End (taken)
   / Full (the waiting rows are at kGrMaxGone: refused, nothing dropped - an END refused is not answered, so its game sends it again). */
const int kGsArriveAdded = 1, kGsArriveHave = 2, kGsArriveLate = 3, kGsArriveEnd = 4, kGsArriveFull = 5;
inline int GsGoneArrive(std::vector<coopgrec::GroundGone>* pend, std::vector<GsTomb>* tombs, const coopgrec::GroundGone& g, unsigned long long seq, unsigned int* tombDropped)
{
    const int isEnd = (g.flags & coopgrec::kGrGoneEnd) != 0 ? 1 : 0;
    if (isEnd == 0 && GsTombHas(*tombs, g.name) != 0) return kGsArriveLate;
    int haveSame = 0;
    for (size_t i = 0; i < pend->size();)
    {
        const int same = GsSameNameB((*pend)[i].name, g.name, 0);
        const int iEnd = ((*pend)[i].flags & coopgrec::kGrGoneEnd) != 0 ? 1 : 0;
        if (same != 0 && isEnd != 0 && iEnd == 0) { pend->erase(pend->begin() + (long)i); continue; }
        if (same != 0 && iEnd == isEnd) haveSame = 1;
        ++i;
    }
    if (haveSame == 0 && pend->size() >= (size_t)coopgrec::kGrMaxGone) return kGsArriveFull;
    if (isEnd != 0) { if (GsTombAdd(tombs, g.name, seq) != 0 && tombDropped) ++*tombDropped; }
    if (haveSame != 0) return isEnd != 0 ? kGsArriveEnd : kGsArriveHave;
    pend->push_back(g);
    return isEnd != 0 ? kGsArriveEnd : kGsArriveAdded;
}
/* ---- T-1587 review fold B: A GAME'S ENDS ARE SENT UNTIL THE WORLD SERVER ANSWERS ----
   Each END this game sends is owed until the world server sends the same GROUND_GONE back (it has kept it on disk); while owed it
   is sent again every kGsEndAgainMs (and at once when the link comes back). At kGrMaxGone a new END is refused (the caller counts
   and logs it; the made row of the item's next write is the other end). */
const unsigned int kGsEndAgainMs = 5000u;
struct GsEndOwed { std::string id; coopgrec::GroundGone g; unsigned int sentAt; int sent; GsEndOwed() : sentAt(0), sent(0) {} };
/* 1 owed now, 0 owed already, -1 refused (the bound) */
inline int GsEndOwe(std::vector<GsEndOwed>* o, const std::string& id, const coopgrec::GroundGone& g)
{
    for (size_t i = 0; i < o->size(); ++i) if ((*o)[i].id == id && GsSameNameB((*o)[i].g.name, g.name, 0) != 0) return 0;
    if (o->size() >= (size_t)coopgrec::kGrMaxGone) return -1;
    GsEndOwed e; e.id = id; e.g = g; e.g.flags |= coopgrec::kGrGoneEnd;
    o->push_back(e);
    return 1;
}
/* the world server's answer: 1 = that END is no longer owed */
inline int GsEndAcked(std::vector<GsEndOwed>* o, const std::string& id, const coopgrec::GroundGone& g)
{
    if ((g.flags & coopgrec::kGrGoneEnd) == 0) return 0;
    for (size_t i = 0; i < o->size(); ++i) if ((*o)[i].id == id && GsSameNameB((*o)[i].g.name, g.name, 0) != 0) { o->erase(o->begin() + (long)i); return 1; }
    return 0;
}
/* the owed ENDs to send now (never sent, or sent kGsEndAgainMs ago or more; tick counts wrap) */
inline std::vector<size_t> GsEndDue(const std::vector<GsEndOwed>& o, unsigned int now)
{
    std::vector<size_t> d;
    for (size_t i = 0; i < o.size(); ++i) if (o[i].sent == 0 || (unsigned int)(now - o[i].sentAt) >= kGsEndAgainMs) d.push_back(i);
    return d;
}
/* review folds 1 and 2: THE WORLD SERVER'S TAKE OF A WRITE. `held` is every gone row the world server holds for the area (the stored
   record's, not a spot row, and the reported rows waiting for a write, ENDs already taken out). Each row of held and of the write's
   own gone list: a MADE row of the write naming it (loose compare) ends it - the item is back; otherwise every MAP row naming it is
   taken out of the write's rows (an area file's copy of a picked-up item: an older file, or a holder that had not yet taken the
   GONE) and the row joins the write's list if it is not there (past kGrMaxGone refused, counted). The writer's own spot rows are
   kept as written. Out: rows taken out, rows ended, rows added. */
struct GsTakeCounts { unsigned int rowsOut, ended, added, refused, late, lifted; GsTakeCounts() : rowsOut(0), ended(0), added(0), refused(0), late(0), lifted(0) {} };
/* review fold C: tombs (0 = none) - a gone row of a marked name (late: before its END) is left out first; then the marks the write's
   rows name are lifted (counted in late / lifted). */
inline void GsTakeOut(const GsNameIndex& ix, int kind, int e, std::vector<char>* done, std::vector<char>* out, unsigned int* n)
{
    const char bit = (char)(1 << kind);
    if (e < 0 || ((*done)[(size_t)e] & bit) != 0) return;   /* that chain's rows went with an earlier gone row */
    (*done)[(size_t)e] = (char)((*done)[(size_t)e] | bit);
    for (; e >= 0; e = ix.Next(kind, e)) if ((*out)[(size_t)ix.Row(e)] == 0) { (*out)[(size_t)ix.Row(e)] = 1; ++*n; }
}
inline int GsGoneTake(std::vector<coopgrec::GroundRow>* rows, std::vector<coopgrec::GroundGone>* gone, const std::vector<coopgrec::GroundGone>& held, GsTakeCounts* c,
                      std::vector<GsTomb>* tombs = 0, GsNameWork* work = 0)
{
    GsTakeCounts n;
    GsNameIndex kept(work), late(work), made(work), map(work);
    GsIxAddRows(*rows, 0, &made, work);
    GsIxAddRows(*rows, 1, &map, work);
    if (tombs != 0) GsIxAddNames(*tombs, &late, work);
    std::vector<char> out(rows->size(), 0), done(map.Size(), 0);
    std::vector<coopgrec::GroundGone> keep;
    const size_t own = gone->size(), all = own + held.size();
    GsNamePart p;
    for (size_t i = 0; i < all; ++i)
    {
        const coopgrec::GroundGone& g = (i < own) ? (*gone)[i] : held[i - own];
        GsPartOf(g.name, &p, work);
        if (GsIxFirst(kept, p, 0, 1) >= 0) continue;   /* one row per item */
        if (GsIxFirst(late, p, 0, 0) >= 0) { ++n.late; continue; }   /* review fold C: older than its END */
        if (i < own && (g.flags & coopgrec::kGrGoneSpot) != 0) { keep.push_back(g); kept.Add(p, 0); continue; }   /* the writer's spot row: the spot rule ends it (GsSpotGoneEnds), kept as written */
        if (GsIxFirst(made, p, 0, 1) >= 0) { ++n.ended; continue; }
        if (p.id != 0)
        {
            GsTakeOut(map, kGsIxId, map.First(kGsIxId, p), &done, &out, &n.rowsOut);
            GsTakeOut(map, kGsIxName, map.First(kGsIxName, 0, p.base, p.hash), &done, &out, &n.rowsOut);
        }
        else GsTakeOut(map, kGsIxBase, map.First(kGsIxBase, p), &done, &out, &n.rowsOut);
        if (keep.size() >= (size_t)coopgrec::kGrMaxGone) { ++n.refused; continue; }
        keep.push_back(g); kept.Add(p, 0);
        if (i >= own) ++n.added;
    }
    if (n.rowsOut != 0)
    {
        std::vector<coopgrec::GroundRow> rk;
        for (size_t r = 0; r < rows->size(); ++r) if (out[r] == 0) rk.push_back((*rows)[r]);
        rows->swap(rk);
    }
    gone->swap(keep);
    if (tombs != 0) n.lifted = GsTombLift(tombs, *rows, work);
    if (c) *c = n;
    return (n.rowsOut != 0 || n.ended != 0 || n.added != 0 || n.late != 0) ? 1 : 0;
}
/* review fold 4: THE RECORD SENT BACK TO ITS WRITER BY THE WORLD SERVER'S TAKE. 1 = the arriving record of this game's own ground
   generation (another tail than this game wrote) holds exactly this game's written rows (`lastRows`, as decoded from its write) less
   the map rows its gone rows name - the take only added gone rows and took their area-file rows out: an entry merge (the new gone
   rows are taken as removals by name), never a lost write to apply again. Rows are compared as they encode (header `h`, no gone block). */
inline int GsGoneOnlyChange(int haveMine, unsigned int mineGen, const coopgrec::GroundHeader& h, const std::vector<char>& lastTail, const std::vector<char>& newTail,
                            const std::vector<coopgrec::GroundRow>& lastRows, const std::vector<coopgrec::GroundRow>& newRows, const std::vector<coopgrec::GroundGone>& newGone,
                            GsNameWork* work = 0)
{
    if (haveMine == 0 || h.generation != mineGen || lastTail.empty() || newTail == lastTail) return 0;
    std::vector<coopgrec::GroundRow> want;
    GsNameIndex goneIx(work);
    GsIxAddNames(newGone, &goneIx, work);
    GsNamePart p;
    for (size_t r = 0; r < lastRows.size(); ++r)
    {
        if (lastRows[r].made == 0) { GsPartOf(lastRows[r].name, &p, work); if (GsIxFirst(goneIx, p, 0, 1) >= 0) continue; }
        want.push_back(lastRows[r]);
    }
    const std::vector<coopgrec::GroundGone> none;
    std::vector<char> a, b;
    coopgrec::GrEncodeStats sa, sb;
    if (!coopgrec::EncodeGroundRecord(&a, h, want, none, &sa) || !coopgrec::EncodeGroundRecord(&b, h, newRows, none, &sb)) return 0;
    return a == b ? 1 : 0;
}
inline int GsGoneFold(std::vector<coopgrec::GroundRow>* rows, std::vector<coopgrec::GroundGone>* gone, const coopgrec::GroundGone& g, unsigned int* rowsOut)
{
    std::vector<coopgrec::GroundRow> keep;
    unsigned int out = 0;
    for (size_t r = 0; r < rows->size(); ++r)
    {
        if (GsSameNameB((*rows)[r].name, g.name, 0) == 0) { keep.push_back((*rows)[r]); continue; }
        if ((*rows)[r].made != 0) return kGsFoldMadeRow;   /* review fold C: the item is back on the ground (a made row) - the report is older than that, nothing changes */
        ++out;
    }
    const int held = GsGoneHeld(*gone, g.name, 0, 0);
    if (held == 0 && gone->size() >= (size_t)coopgrec::kGrMaxGone) return kGsFoldFull;
    if (held != 0 && out == 0) return kGsFoldHave;
    rows->swap(keep);
    if (held == 0) gone->push_back(g);
    if (rowsOut) *rowsOut = out;
    return kGsFoldAdded;
}
inline int GsGoneEnd(std::vector<coopgrec::GroundGone>* list, const std::string& name, const GsBinds* binds = 0)
{
    for (size_t i = 0; i < list->size(); ++i) if (GsSameNameB((*list)[i].name, name, binds) != 0) { list->erase(list->begin() + (long)i); return 1; }
    return 0;
}
inline unsigned int GsGoneEndListed(std::vector<coopgrec::GroundGone>* list, const std::vector<coopgrec::GroundRow>& rows, const GsBinds* binds = 0, GsNameWork* work = 0)
{
    GsNameIndex made(work), bx(work);
    GsIxAddRows(rows, 0, &made, work);   /* review fold 2: a made row only (GsRowSeesAgain) */
    if (made.Size() == 0 || list->empty()) return 0;
    GsBindIndex(binds, &bx);
    std::vector<coopgrec::GroundGone> keep;
    unsigned int ended = 0;
    GsNamePart p;
    for (size_t g = 0; g < list->size(); ++g)
    {
        GsPartOf((*list)[g].name, &p, work);
        if (GsIxFirst(made, p, &bx, 0) >= 0) ++ended; else keep.push_back((*list)[g]);
    }
    if (ended != 0) list->swap(keep);
    return ended;
}
/* A RECORD WRITE KEEPS THE ROWS OF ITEMS THE RECORD'S APPLY JUST BUILT HERE: the engine puts a built item on its ground list a little later,
   so a write right after the apply would list only the first few and a crash before the next write would lose the rest. Only built items:
   any other name the walk lacks may be an item that moved and is listed under a new name, and its old row beside that one would double it.
   GsBuilt: the row as built (its quantity: the units the apply put down), the item's address (compared only) and when. GsBuiltAdd: a row of
   the same name is replaced. GsBuiltTook: `units` of it were picked up (0 = it left this ground) - a rest keeps its row with less. */
struct GsBuilt { coopgrec::GroundRow row; const void* addr; unsigned int at; GsBuilt() : addr(0), at(0) {} };
inline void GsBuiltAdd(std::vector<GsBuilt>* built, const coopgrec::GroundRow& row, const void* addr, unsigned int now)
{
    GsBuilt b; b.row = row; b.addr = addr; b.at = now;
    for (size_t i = 0; i < built->size(); ++i) if ((*built)[i].row.name == row.name) { (*built)[i] = b; return; }
    built->push_back(b);
}
inline void GsBuiltTook(std::vector<GsBuilt>* built, const std::string& name, unsigned int units)
{
    for (size_t i = 0; i < built->size(); ++i)
    {
        if ((*built)[i].row.name != name) continue;
        if (units != 0 && units < (*built)[i].row.qty) (*built)[i].row.qty -= units;
        else built->erase(built->begin() + (long)i);
        return;
    }
}
/* the write: seen = the addresses on a walk of every loaded ground item (the item may have rolled into the next area). An item seen, or
   built keepMs ago, is forgotten for good; each other one not listed yet joins *rows (leaveMade 1 = not a made-in-play one). Returns how many. */
inline unsigned int GsCarryBuilt(std::vector<GsBuilt>* built, const std::vector<const void*>& seen, unsigned int now, unsigned int keepMs, int leaveMade, std::vector<coopgrec::GroundRow>* rows)
{
    unsigned int n = 0;
    std::vector<GsBuilt> keep;
    for (size_t i = 0; i < built->size(); ++i)
    {
        const GsBuilt& b = (*built)[i];
        int want = ((unsigned int)(now - b.at) < keepMs) ? 1 : 0;
        for (size_t k = 0; k < seen.size() && want != 0; ++k) if (seen[k] == b.addr) want = 0;
        if (want == 0) continue;
        keep.push_back(b);
        if (leaveMade != 0 && b.row.made != 0) continue;
        for (size_t r = 0; r < rows->size() && want != 0; ++r) if ((*rows)[r].name == b.row.name) want = 0;
        if (want != 0) { rows->push_back(b.row); ++n; }
    }
    built->swap(keep);
    return n;
}
/* THE BAG BEFORE THE MARK. An item a character of this game picked up is told to the world server as taken only once the squad record that
   holds it is stored; until then a write of the area's record still says it lies there, so a crash leaves it where it lay.
   GsHeld: one such pickup. haveMark / mark: its gone row, not sent yet. haveRow / row: the area's stored row of it. part 1: `units` were
   taken off a stack that still lies there; part 0: the whole stack, `units` of it. */
struct GsHeld
{
    std::string name; coopgrec::GroundGone mark; coopgrec::GroundRow row; int haveMark, haveRow, part; unsigned int units;
    GsHeld() : haveMark(0), haveRow(0), part(0), units(0) {}
};
/* the index of the row of that name, -1 = none */
inline int GsRowNamed(const std::vector<coopgrec::GroundRow>& rows, const std::string& name, const GsBinds* binds)
{
    for (size_t r = 0; r < rows.size(); ++r) if (GsSameNameB(rows[r].name, name, binds) != 0) return (int)r;
    return -1;
}
/* the gone rows a write may carry: *out = gone less the held marks. look: its names begin with those of `gone`, in list order - each held name
   is looked up there (GsSameNameB with the look's bindings), so a long list costs no comparison a row */
inline void GsIxTake(const GsNameIndex& ix, int kind, int e, std::vector<char>* take)
{
    for (; e >= 0 && (size_t)e < take->size(); e = ix.Next(kind, e)) (*take)[(size_t)e] = 1;   /* the chain is in list order */
}
inline void GsGoneLessHeld(const std::vector<coopgrec::GroundGone>& gone, const std::vector<GsHeld>& held, const GsGoneLook& look, std::vector<coopgrec::GroundGone>* out,
                           GsNameWork* work = 0)
{
    std::vector<char> wait(gone.size(), 0);
    GsNamePart p;
    for (size_t h = 0; h < held.size(); ++h)
    {
        if (held[h].haveMark == 0) continue;
        GsPartOf(held[h].name, &p, work);
        GsIxTake(look.names, kGsIxName, look.names.First(kGsIxName, p), &wait);
        if (p.id != 0)
        {
            GsIxTake(look.names, kGsIxId, look.names.First(kGsIxId, p), &wait);
            if (look.binds.First(kGsIxName, p) >= 0) GsIxTake(look.names, kGsIxName, look.names.First(kGsIxName, 0, p.base, p.hash), &wait);
        }
        else for (int b = look.binds.First(kGsIxBase, p); b >= 0; b = look.binds.Next(kGsIxBase, b))
            GsIxTake(look.names, kGsIxName, look.names.First(kGsIxName, look.binds.IdOf(b), p.base, p.hash), &wait);
    }
    out->clear();
    for (size_t g = 0; g < gone.size(); ++g) if (wait[g] == 0) out->push_back(gone[g]);
}
/* the rows of a write with the held pickups still on the ground: a whole stack's stored row joins (leaveMade 1 = not a made-in-play one),
   a part goes back onto the row of its stack. Returns how many rows were added or raised. */
inline unsigned int GsRowsWithHeld(std::vector<coopgrec::GroundRow>* rows, const std::vector<GsHeld>& held, int leaveMade, const GsBinds* binds)
{
    unsigned int n = 0;
    for (size_t h = 0; h < held.size(); ++h)
    {
        if (held[h].units == 0) continue;
        const int at = GsRowNamed(*rows, held[h].name, binds);
        if (held[h].part != 0) { if (at >= 0) { (*rows)[(size_t)at].qty += held[h].units; ++n; } continue; }
        if (held[h].haveRow == 0 || at >= 0 || (leaveMade != 0 && held[h].row.made != 0)) continue;
        rows->push_back(held[h].row);
        rows->back().qty = held[h].units;
        ++n;
    }
    return n;
}
/* the last record sent, less the pickups whose bag is stored: *rows as they are to be sent again when nothing can walk the ground any more
   (the world is being left). Returns how many rows went or shrank. */
inline unsigned int GsRowsLessTaken(std::vector<coopgrec::GroundRow>* rows, const std::vector<GsHeld>& done, const GsBinds* binds)
{
    unsigned int n = 0;
    for (size_t h = 0; h < done.size(); ++h)
    {
        const int at = GsRowNamed(*rows, done[h].name, binds);
        if (at < 0 || (done[h].part != 0 && done[h].units == 0)) continue;
        if (done[h].part != 0 && (*rows)[(size_t)at].qty > done[h].units) (*rows)[(size_t)at].qty -= done[h].units;
        else rows->erase(rows->begin() + at);
        ++n;
    }
    return n;
}
/* what a waiting pickup, or a waiting PLACED, does now - by what happened to the record that holds the item, never by time (while PLACED
   waits this game answers the holder's question "ask again", handrec.h WaitingVerdict, and the holder keeps the item). stored: 1 = it is
   stored, 0 = not yet, kGsBagNoWriter = this game writes no record of that squad. */
const int kGsBagNoWriter = -1;
const int kGsHoldWait = 0, kGsHoldStored = 1, kGsHoldNoRecord = 2;
const unsigned int kGsHoldAskMs = 5000u;   /* the squad's record is asked for at once after this long (its next write was refused, failed or held) */
inline int GsHoldStep(int stored) { return stored > 0 ? kGsHoldStored : stored == kGsBagNoWriter ? kGsHoldNoRecord : kGsHoldWait; }
/* 1 = the game that took the area over is asked for the item now (its TAKE), once a take-over: it built the item from the record. own 1 = a
   character of this player took it; part 1 = only some units of a stack, which a TAKE cannot ask for (it hands the whole stack over);
   again 1 = it was dropped here since. */
inline int GsHoldAskHolder(int heldByOther, int askedAlready, int own, int part, int again)
{
    return (heldByOther != 0 && askedAlready == 0 && own != 0 && part == 0 && again == 0) ? 1 : 0;
}
/* the TAKE that asks the area's new holder: 1 = its "no such item" leaves the pickup standing. laid 1 = that holder's record lists the item,
   haveRow 1 = this game knows that row: then the item is not there because the holder's own player took it, and the pickup here goes back. */
inline int GsHoldOwnDrop(int laid, int haveRow) { return (laid != 0 && haveRow != 0) ? 0 : 1; }
/* 1 = the wait may end now: a part of a stack has no mark, so its units go with this game's next record of the area (mine 1) or by a message
   to the game that holds it (heldByOther 1). With neither it waits on. */
inline int GsHoldMayEnd(int part, int mine, int heldByOther) { return (part == 0 || mine != 0 || heldByOther != 0) ? 1 : 0; }
/* ItemMoveMsg::x of the GROUND GONE of a pickup that waited or waits for its bag; every other GROUND GONE writes 0 there. held 1: the bag is
   not stored yet - a game that takes the message notes the item as gone until the area's stored record says otherwise (groundname.h GoneRow
   open). later 1: a further word about a pickup told before - it takes only the item of exactly that name, never one near its place. laid 1:
   the item lies at another place of the same area, or in a box there: told by an ADD or a box change that only a game with the area loaded
   takes. */
const int kGsGoneSlotBase = 0x48454C40;
inline int GsGoneSlot(int held, int later, int laid = 0) { return kGsGoneSlotBase | (held != 0 ? 1 : 0) | (later != 0 ? 2 : 0) | (laid != 0 ? 4 : 0); }
inline int GsGoneHeld(int op, int slotX) { return (op == 1 && (slotX & ~7) == kGsGoneSlotBase) ? (slotX & 1) : 0; }
inline int GsGoneLater(int op, int slotX) { return (op == 1 && (slotX & ~7) == kGsGoneSlotBase && (slotX & 2) != 0) ? 1 : 0; }
inline int GsGoneLaid(int op, int slotX) { return (op == 1 && (slotX & ~7) == kGsGoneSlotBase && (slotX & 4) != 0) ? 1 : 0; }
/* A whole pickup that ran here as the area holder's own, asked again when it is told: 1 = it is told and noted as the holder's (this game
   is the holder, or nothing fresh says who is: no answer, no fresh area map); 0 = another game is named, or nobody. */
inline int GsPickStaysHolders(int mine, int noAnswer, int noNotebook) { return (mine != 0 || noAnswer != 0 || noNotebook != 0) ? 1 : 0; }
/* such a GONE from the game that held the area just before this one (stale 1): 1 = the item stays here - that game asks for it with a TAKE as
   soon as it learns of the hand-over, and a game that ends before that has no bag with the item stored */
inline int GsGoneKeepsItem(int stale, int held) { return (stale != 0 && held != 0) ? 1 : 0; }
/* a ground move of `name` as it arrives, for this game's removed-name memory. op 0: an ADD ends another game's word that the item left, that
   area loaded here or not. op 1: a GONE by its slot number - one that says the item lies elsewhere in its area is taken only with that area
   loaded (loaded 1), else the item would be nowhere once this game applies the area's stored record. 1 = the memory changed */
inline int GsGoneWord(coopgname::GoneMemory* m, const char* name, int op, int slotX, int loaded, unsigned int now)
{
    if (op == 0) return coopgname::GoneBack(m, name);
    if (op != 1 || (GsGoneLaid(op, slotX) != 0 && loaded == 0)) return 0;
    return coopgname::GoneHeard(m, name, GsGoneHeld(op, slotX), GsGoneLater(op, slotX), now);
}
/* the rows of an area's stored record that name a pickup told as final (groundname.h kGoneFinal) go out of *rows before the apply, each with a
   gone row in *gone (a made row needs none): the picker's own mark may never have come. *out: their names. Returns how many gone rows were
   added; *full: how many did not fit */
inline unsigned int GsFinalRowsOut(const coopgname::GoneMemory& told, unsigned int slot, unsigned int when, const GsBinds* binds, std::vector<coopgrec::GroundRow>* rows,
                                   std::vector<coopgrec::GroundGone>* gone, std::vector<std::string>* out, unsigned int* full)
{
    unsigned int added = 0;
    for (int i = 0; i < coopgname::kGoneCap; ++i)
    {
        if (told.row[i].used == 0 || told.row[i].open != coopgname::kGoneFinal) continue;
        for (size_t r = rows->size(); r-- > 0;)
        {
            if ((*rows)[r].name != told.row[i].name) continue;
            unsigned int refused = 0;
            if (GsGoneNoteAdd(gone, (*rows)[r].name, slot, when, 0, 0, (*rows)[r].made, &refused, binds) == kGsNoteAdded) ++added;
            *full += refused;
            out->push_back((*rows)[r].name);
            rows->erase(rows->begin() + (long)r);
        }
    }
    return added;
}
/* `went` units of a waiting pickup's kind left the picker's bag for another place (another player, a box). 0 = the wait goes on as it was (less
   than was picked up, a part of a stack, or known already); 1 = this game asks no holder for the item any more; 2 and 3 = and the other games
   are told that the item is gone for good: it is with them (withThem 1), or in a box of the item's own area (withThem 2; that word has GsGoneLaid) */
inline int GsHoldWentOn(int part, int known, int withThem, unsigned int units, int went)
{
    if (part != 0 || known != 0 || went <= 0 || (unsigned int)went < units) return 0;
    return 1 + withThem;
}
/* UNITS OFF A STACK (items.cpp GrUnitsOff). One pickup is the pair (slot of the game that made it, that game's number for it). A pair is kept
   while its units are off the count that lies here: noted where they were taken off - by the pickup itself or by its message - and forgotten
   when an applied record decides that stack's count (GsSerialsAfterApply). The oldest pair goes past the cap. */
struct GsSerial { int slot; unsigned int serial; std::string name; };
const size_t kGsSerialCap = 512;
inline int GsSerialSeen(const std::vector<GsSerial>& seen, int slot, unsigned int serial)
{
    for (size_t i = 0; i < seen.size(); ++i) if (seen[i].slot == slot && seen[i].serial == serial) return 1;
    return 0;
}
inline void GsSerialNote(std::vector<GsSerial>* seen, int slot, unsigned int serial, const std::string& name)
{
    if (GsSerialSeen(*seen, slot, serial) != 0) return;
    if (seen->size() >= kGsSerialCap) seen->erase(seen->begin());
    GsSerial s; s.slot = slot; s.serial = serial; s.name = name;
    seen->push_back(s);
}
/* the holder applied the area's record: a stack that stands at its row's count now has no pair any more - a message that reaches the holder
   means that row still counted the units. A stack the apply left at another count (guarded) keeps its pairs. */
inline void GsSerialsAfterApply(std::vector<GsSerial>* seen, const std::vector<GsRow>& rows, const std::vector<GsLocal>& locals, const GsPlan& plan, const GsBinds* binds)
{
    for (size_t r = 0; r < rows.size() && !seen->empty(); ++r)
    {
        const int k = plan.local[r];
        const int stands = (k < 0) ? (plan.act[r] == kGsBuild ? 1 : 0) : ((plan.fixQty[r] != 0 || locals[(size_t)k].qty == GsRowWant(rows[r])) ? 1 : 0);
        for (size_t i = 0; stands != 0 && i < seen->size(); )
            if (GsSameNameB((*seen)[i].name, rows[r].name, binds) != 0) seen->erase(seen->begin() + (long)i); else ++i;
    }
}
/* What this game does with `units` taken off a stack of which `lying` lie here (0 = it does not). mine: this game holds the area; applied: the
   area's record is applied here (before that the apply would set the stored count again); busy: a pickup has the item, or the engine does not
   list it yet; seen: the units are off that count already. *left = the count to write (kGsOffLess).
   A game that does not hold the area never empties a stack: the holder's GONE does. */
const int kGsOffWait = 0, kGsOffNothing = 1, kGsOffLess = 2, kGsOffAll = 3;
inline int GsUnitsOff(int mine, int loaded, int applied, int busy, int seen, int lying, int units, int* left)
{
    *left = lying;
    if (mine != 0 && (loaded == 0 || applied == 0)) return kGsOffWait;
    if (loaded == 0 || seen != 0) return kGsOffNothing;
    if (busy != 0) return kGsOffWait;
    if (lying <= 0 || units <= 0) return kGsOffNothing;
    if (units < lying) { *left = lying - units; return kGsOffLess; }
    *left = (mine != 0) ? 0 : 1;
    return mine != 0 ? kGsOffAll : (lying > 1 ? kGsOffLess : kGsOffNothing);
}
/* how long the leave may still wait for the records writer: one budget for all its steps. spentMs: what the earlier steps waited */
inline unsigned int GsLeaveWaitLeft(unsigned int budgetMs, unsigned int spentMs) { return spentMs < budgetMs ? budgetMs - spentMs : 0u; }
/* the world is being left: 1 = the mark goes. An own squad's record must be stored. Another squad's must have been sent: the mark follows it
   on the same ordered link, so the world server has the record first. */
inline int GsHoldLeaves(int ownSquad, int stored, int sent) { return ownSquad != 0 ? (stored > 0 ? 1 : 0) : ((stored > 0 || sent != 0) ? 1 : 0); }
/* review 2026-12-04 (HIGH 1): THE GROUND CATCH-UP NEVER OFFERS AN ITEM THIS GAME HAS NOT PUBLISHED - the holder sends GONE for a
   listed item it lacks. listed: the catch-up's listable items (addresses, compared only); own: this game's drops not published yet
   (pending, in the event ring, in its overflow list). Each listed item that is one of them is marked in *leaveOut (sized as listed).
   Returns the items newly marked. */
inline int GsLeaveOutOwn(const std::vector<const void*>& listed, const std::vector<const void*>& own, std::vector<unsigned char>* leaveOut)
{
    int n = 0;
    for (size_t j = 0; j < listed.size() && j < leaveOut->size(); ++j)
    {
        if ((*leaveOut)[j] != 0 || listed[j] == 0) continue;
        for (size_t k = 0; k < own.size(); ++k) if (own[k] == listed[j]) { (*leaveOut)[j] = 1; ++n; break; }
    }
    return n;
}
const int kGsUnlistedRemove = 1, kGsUnlistedKeepMap = 2;
inline int GsUnlistedRule(int made, int goneIdx)
{
    if (made == 0 && goneIdx < 0) return kGsUnlistedKeepMap;
    return kGsUnlistedRemove;
}
/* T-1587 (protocol 218): a MAP item a gone row names is removed by the apply even when the walk or the record is cut - the gone row
   says it left this ground; only a made row of its name ends a gone row (GsRowSeesAgain), so a map row of it in a cut part is an area
   file's copy, never the item back. A made item (and a map item no gone row names) keeps the cut hold. */
inline int GsGoneNamedMapRemoves(int made, int goneIdx) { return (made == 0 && goneIdx >= 0) ? 1 : 0; }
/* ---- T-1587 (F2515, design D + E): A SPOT ITEM A GONE ENTRY NAMES IS REMOVED AT THE APPLY ----
   A spot item lies in no record row (the area file is its only source - T-1129), so after a crash the last area file brings back
   every spot item taken since it was saved, while the taker still carries it (T3379). The pick's gone entry reaches the world
   server with the ground record; the apply's spot guard now yields to it.
   GsGoneFindSpot: the gone entry naming spot item l - an item that carries a name only by that name (its id: a spot rolls a new
   item at the same place under a new id, and the key alone would name it too); an item with no name (the area file restored it -
   restored items carry none, T3379 log-A.txt:5972) by its key, the name's key part. -1 = none.
   THE STAMP RULE (review of the first attempt): a key names a template and a place, so a LATER roll of the same template on the same
   spot, saved in a later area file, has the old entry's key too. A gone entry therefore removes a restored spot item only when the
   entry is not older than the area file the item was restored from. GsSpotGoneJudge: the entry's stamp (unix s, the noting game's
   clock - GrcGoneRowNote's std::time(0)) against the loaded file's stamp (unix s, its WRITER's clock - the save's ZoneStampFor), read
   only when one game's clock made both (the entry's slot is the file's writer); otherwise the item is kept, as before this fix. The
   file counts as newer only when it was saved more than kGsSpotFileNewerS after the pick (the spot lets a taken item go at its next
   update, not at the pick).
   GsSpotGoneYield: 1 = the guard yields - the ONLY guard reason is the spot's (a spill, this game's own unconfirmed item, an item
   held for a TAKE or a just-changed one still skip), a gone entry names it, the stamp rule says remove, and that entry has not
   already removed another item in this apply (at most one item per entry). A spot item made during play is removed as a map item
   is: GsUnlistedRule keeps only a MAP item that NO gone entry names ('untouched', never 'gone'), and that reason is unchanged. */
inline int GsGoneFindSpot(const std::vector<coopgrec::GroundGone>& gone, const GsLocal& l, const GsBinds* binds = 0)
{
    for (size_t i = 0; i < gone.size(); ++i)
    {
        if (!l.name.empty()) { if (GsSameNameB(gone[i].name, l.name, binds) != 0) return (int)i; continue; }
        if (!l.key.empty() && GsNameIsKey(gone[i].name, l.key) != 0) return (int)i;
    }
    return -1;
}
const long long kGsSpotFileNewerS = 5;
const int kGsSpotRemove = 1, kGsSpotNewerFile = 2, kGsSpotOtherClock = 3;
inline int GsSpotGoneJudge(unsigned int goneStamp, unsigned int goneSlot, long long fileStamp, int fileWriter)
{
    if (fileStamp <= 0 || fileWriter < 0 || goneStamp == 0u || goneSlot != (unsigned int)fileWriter) return kGsSpotOtherClock;
    return fileStamp > (long long)goneStamp + kGsSpotFileNewerS ? kGsSpotNewerFile : kGsSpotRemove;
}
inline int GsSpotGoneYield(int guard, int goneIdx, int judge, int entryUsed)
{
    return (guard == kGsGuardSpot && goneIdx >= 0 && judge == kGsSpotRemove && entryUsed == 0) ? 1 : 0;
}
/* THE HOLDER'S OWN SPOT ROWS (this life only - hygiene and the held-at-save case; the stamp rule above decides what is removed).
   At each main-thread area save that is sent (stamp fileStamp, this game's clock - the rows are this game's notes):
   GsSpotGoneAtSave: a row whose spot still holds the taken item (its hand words unchanged since the pick) moves its stamp up to the
   file's (*stamp) - that file holds the item, so it must not count as newer than the row (returns kGsSpotSaveHeld); a released
   row is covered by the upload when the file is newer than it by the stamp rule (kGsSpotSaveCovered, *cover = fileStamp); else
   kGsSpotSaveWait. GsSpotGoneEnds: the world server's echo of this game's upload with stamp echoStamp ends a row that upload
   covers (only that one) - the row leaves the gone lists and the next record write; a crash first leaves it in the record, where
   the stamp rule keeps it from removing anything the newer file holds. */
const int kGsSpotSaveWait = 0, kGsSpotSaveHeld = 1, kGsSpotSaveCovered = 2;
inline int GsSpotGoneAtSave(int stillHeld, unsigned int* stamp, long long fileStamp, long long* cover)
{
    if (fileStamp <= 0) return kGsSpotSaveWait;
    if (stillHeld != 0) { if ((long long)*stamp < fileStamp) *stamp = (unsigned int)fileStamp; return kGsSpotSaveHeld; }
    if (fileStamp > (long long)*stamp + kGsSpotFileNewerS) { *cover = fileStamp; return kGsSpotSaveCovered; }
    return kGsSpotSaveWait;
}
inline int GsSpotGoneEnds(long long cover, long long echoStamp) { return (cover != 0 && echoStamp == cover) ? 1 : 0; }
/* ---- T-1587 rule 12 (F2567 design B): THE SERVER'S GROUND IS LOADED BACK ----
   B. GsCloseLeavesMade: the holder's ground record written just before the engine's AREA CLOSE save (saveLevelData flag 0 - the save
      that leaves made-in-play items out of the area file and then destroys the area's ground) leaves the made-in-play rows out too,
      as the plain game drops them - only when the live area map says no other game has the area loaded (otherLoaded 0; 1 = another
      game still shows them; -1 = no fresh map: kept, the safe direction - nothing the server holds is dropped on a doubt).
      GsMadeRowBuilds: a listed made row that is missing here is built (the world server holds it - a crash or quit before the area
      closed), unless a gone entry names it (it left this ground). A map row is unchanged (built when missing). GsGoneNamesRow: 1 = a
      gone entry names the row's name (an id, or a key and the id it was bound to - GsSameNameB).
      GsClosedDropsGone (fold 3): this game's own area close wrote no record (it did not hold the area then, or the write was put off)
      while no other game had the area loaded - noted with the stored record's generation then (noteGen); an apply of that same
      generation (recGen) builds none of its made rows: the close dropped them, as the plain game's does. GsMadeRowBuilds' closedHere. */
inline int GsCloseLeavesMade(int areaClose, int otherLoaded) { return (areaClose != 0 && otherLoaded == 0) ? 1 : 0; }
inline int GsMadeRowBuilds(int made, int goneNames, int closedHere = 0) { return (made != 0 && (goneNames != 0 || closedHere != 0)) ? 0 : 1; }
inline int GsClosedDropsGone(int noted, unsigned int noteGen, unsigned int recGen) { return (noted != 0 && noteGen == recGen) ? 1 : 0; }
/* T-1587 (F2577): the world server marked the stored record closed (groundrec.h kGrFlagClosed, areaaway.h: the last game with the area
   open was cut off and not back within the reconnect window) - like GsClosedDropsGone, its made rows are not built (closedHere) */
inline int GsRecordClosed(unsigned int flags) { return (flags & coopgrec::kGrFlagClosed) != 0 ? 1 : 0; }
/* T-1587 (T3453): THE CLOSE RECORD IS WRITTEN AT THE LEAVE. A game's area report names only the areas the engine keeps (decision 1556,
   zones.cpp), so the world server ends this game's holding the moment the engine starts the area's close countdown - seconds before
   the engine's close save, where the holder-only write can no longer go. The holder therefore writes the close record at the report
   that first leaves the area out, BEFORE that report is sent (same ordered channel: the world server takes the record while this game
   still holds the area), with the same rule as the close (GsCloseLeavesMade on the live area map). GsLeaveWriteDue: 1 = write now -
   the area is left out as leaving, not written at this leave yet, and this game holds it loaded and settled. GsLeaveBack: 1 = the area
   is named again after a leave write (the countdown renewed: it did not close) - it is owed a write, so its drops are listed again. */
inline int GsLeaveWriteDue(int leaving, int written, int holder) { return (leaving != 0 && written == 0 && holder != 0) ? 1 : 0; }
inline int GsLeaveBack(int leaving, int written) { return (leaving == 0 && written != 0) ? 1 : 0; }
/* the leave-written mark after a ground write: the engine's close (areaClose 1, not at the leave) or the area's unload ends it whatever
   happened; a leave write that went sets it; anything else keeps it. */
inline int GsLeaveWrittenAfter(int areaClose, int atLeave, int wroteNow, int flag)
{
    if (areaClose != 0 && atLeave == 0) return 0;
    if (atLeave != 0 && wroteNow != 0) return 1;
    return flag;
}
/* T-1587 (review fold 2): ANOTHER GAME'S CLOSE COUNTDOWN. A game whose engine counts an area down leaves it out of its report, so the
   holder's leave write reads 'no other game' and leaves the drops out - while that game still shows them, and may turn back and take
   the hold. A game that kept the area loaded since before the stored record arrived here (keptLoaded: its loaded stretch began before
   the record's arrival - the engine's zone-loaded state, groundsync's caller g_grSecLoadedAt) has been simulating that ground the whole
   time: an apply of that record removes no made-in-play item lying here that no gone entry names (it is this ground's live truth, and
   the next write lists it again). Rows are still built and map items still removed as before, so a normal hand-over (its live ground
   already matches the record) is unchanged. GsLoadedBefore: wrap-safe tick compare, 0 when either is not known. */
inline int GsLoadedBefore(unsigned int loadedAt, unsigned int recordAt) { return (loadedAt != 0u && recordAt != 0u && (int)(recordAt - loadedAt) > 0) ? 1 : 0; }
inline int GsUnlistedMadeKept(int made, int keptLoaded, int goneIdx) { return (made != 0 && keptLoaded != 0 && goneIdx < 0) ? 1 : 0; }
/* T-1587 (T3463): THIS GAME'S OWN WRITE BECOMES ITS KEPT RECORD, AND AN UNLOAD ENDS "MY GROUND IS THAT RECORD". The world server sends
   a record to the games that did not write it; the writer gets only an echo (RECORD_SEQ). So the kept record stayed the last one
   ANOTHER game wrote, while the engine reloads the area from its own area file - which may be older than this game's last write (its
   close save refused as stale) - and the ground state survived the unload, so the reload applied nothing. Mirrors the box records
   (an echoed write is the box's record; an unload drops the mark).
   GsOwnEchoKeeps: 1 = the echo answers the write in flight (stamp match - an echo with no stamp keeps nothing) and that write is not
   older than the kept record (GsKeepArrived) - it becomes the kept record.
   GsUnloadForget: at the unload, this game's ground is no longer any record (haveMine / mineGen / lastTail cleared), so the next load
   applies the kept record (GsApplyNeeded with haveMine 0); a load before the echo waits for it (GsStoredWait: the known generation is
   the written one). Returns 1 when the area had a ground generation here. */
inline int GsOwnEchoKeeps(int hasStamp, long long stamp, long long flightStamp, int srvHave, unsigned int srvGen, unsigned int flightGen)
{
    if (hasStamp == 0 || stamp != flightStamp) return 0;
    return GsKeepArrived(srvHave, srvGen, flightGen);
}
inline int GsUnloadForget(int* haveMine, unsigned int* mineGen, std::vector<char>* lastTail)
{
    const int had = (*haveMine != 0) ? 1 : 0;
    *haveMine = 0; *mineGen = 0u; lastTail->clear();
    return had;
}
/* T-1587 (T3463 review fold 1): EVERY SENT WRITE IS PENDING UNTIL ITS OWN ANSWER. A send raises the known generation to the written
   one; only the world server's answer to THAT write says whether it is stored - its echo (kept: GsOwnEchoKeeps) or its refusal (the
   known generation goes back to what it was before that write - GsKnownAfterRefuse with the entry's sentKnown). The write in flight
   alone is not enough: a timed-out write's late echo, or a first write's echo after a leave / close write was sent past it, must still
   be kept, else the known generation stays raised with nothing kept and a reload waits for a record this game never receives.
   The world server answers one game's writes in order on one ordered channel, and a stamp is whole seconds (two writes may share
   one), so an answer is matched to the OLDEST pending write with its stamp (echo) or generation (refusal): GsPendEcho / GsPendRefuse
   return its index (-1 = none) and GsPendDrop drops it with every older one (answered before it). Bounded: kGsPendMax, oldest dropped. */
struct GsPendWrite
{
    unsigned int gen;
    long long stamp;
    int sentKnownHave; unsigned int sentKnownGen;   /* the known generation just before this write */
    std::vector<char> bytes;                        /* the record sent - exactly what the world server stores */
    GsPendWrite() : gen(0), stamp(0), sentKnownHave(0), sentKnownGen(0) {}
};
const size_t kGsPendMax = 8;
inline void GsPendAdd(std::vector<GsPendWrite>* l, const GsPendWrite& w)
{
    l->push_back(w);
    while (l->size() > kGsPendMax) l->erase(l->begin());
}
inline int GsPendEcho(const std::vector<GsPendWrite>& l, int hasStamp, long long stamp)
{
    if (hasStamp == 0) return -1;
    for (size_t i = 0; i < l.size(); ++i) if (l[i].stamp == stamp) return (int)i;
    return -1;
}
inline int GsPendRefuse(const std::vector<GsPendWrite>& l, unsigned int sentGen)
{
    for (size_t i = 0; i < l.size(); ++i) if (l[i].gen == sentGen) return (int)i;
    return -1;
}
inline void GsPendDrop(std::vector<GsPendWrite>* l, int i)
{
    if (i >= 0 && (size_t)i < l->size()) l->erase(l->begin(), l->begin() + i + 1);
}
/* the refusal of a pending write after an unload cleared this game's ground generation (haveMine 0): when it is the newest generation
   known, the known generation goes back to before it (else the reload waits for it) */
inline int GsPendRefuseLowers(int pendIdx, int haveMine, unsigned int sentGen, unsigned int knownGen)
{
    return (pendIdx >= 0 && haveMine == 0 && sentGen == knownGen) ? 1 : 0;
}
inline int GsGoneNamesRow(const std::vector<coopgrec::GroundGone>& gone, const std::string& rowName, const GsBinds* binds = 0)
{
    for (size_t i = 0; i < gone.size(); ++i) if (GsSameNameB(gone[i].name, rowName, binds) != 0) return 1;
    return 0;
}
/* the candidate among locals[] (not used, matching `want`) best for the row: same quantity and quality, then same quantity, then the
   first. -1 = none. mode 0: carries the row's name, or (T-1561) carries no name and knows the row's id (recId); 1: carries no name
   and its key is the row's name; 2: carries no name, its key is the row's key, and it is not guarded. A spill is never a candidate.
   T-1561: modes 1 and 2 are the position fallback for items with no id - an item that knows another id than the row's is never
   that row by its key. */
struct GsLocalIndex { GsNameIndex name, rec, key; };   /* the items by the name they carry; those carrying none by the id they know, and by their key */
inline void GsLocalsIndex(const std::vector<GsLocal>& locals, GsLocalIndex* x, GsNameWork* work)
{
    GsNamePart p;
    for (size_t i = 0; i < locals.size(); ++i)
    {
        const GsLocal& l = locals[i];
        if ((l.guard & kGsGuardSpill) != 0) continue;
        if (!l.name.empty()) { GsPartOf(l.name, &p, work); x->name.Add(p, (int)i); continue; }
        if (l.recId != 0) { GsPartSet(&p, l.recId, std::string()); x->rec.Add(p, (int)i); }
        if (!l.key.empty()) { GsPartSet(&p, 0, l.key); x->key.Add(p, (int)i); }
    }
}
inline void GsPickIn(const std::vector<GsLocal>& locals, const std::vector<int>& used, const GsRow& row, unsigned long long rowId, int mode,
                     const GsNameIndex& ix, int kind, int e, int* best, int* bestRank)
{
    for (; e >= 0; e = ix.Next(kind, e))
    {
        const int i = ix.Row(e);
        const GsLocal& l = locals[(size_t)i];
        if (used[(size_t)i] != 0) continue;
        if (mode != 0 && rowId != 0 && l.recId != 0 && l.recId != rowId) continue;
        if (mode == 2 && (l.guard & kGsGuardOwn) != 0) continue;
        const int rank = (l.qty == row.qty) ? ((l.q100 == row.q100) ? 2 : 1) : 0;
        if (rank > *bestRank || (rank == *bestRank && i < *best)) { *best = i; *bestRank = rank; }
        if (rank == 2) return;   /* the chain is in list order: nothing after it is better */
    }
}
inline int GsPick(const std::vector<GsLocal>& locals, const GsLocalIndex& x, const std::vector<int>& used, const GsRow& row, const GsNamePart& rowName, int mode)
{
    int best = -1, bestRank = -1;
    if (mode == 0)
    {   /* T-1533 D1: by the id (the quantity rank only weighs names with no id) */
        if (rowName.id == 0) GsPickIn(locals, used, row, 0, mode, x.name, kGsIxBase, x.name.First(kGsIxBase, rowName), &best, &bestRank);
        else
        {
            GsPickIn(locals, used, row, rowName.id, mode, x.name, kGsIxId, x.name.First(kGsIxId, rowName), &best, &bestRank);
            GsPickIn(locals, used, row, rowName.id, mode, x.name, kGsIxName, x.name.First(kGsIxName, 0, rowName.base, rowName.hash), &best, &bestRank);
            GsPickIn(locals, used, row, rowName.id, mode, x.rec, kGsIxId, x.rec.First(kGsIxId, rowName), &best, &bestRank);
        }
        return best;
    }
    GsNamePart p;
    if (mode == 2) GsPartSet(&p, 0, row.key);
    GsPickIn(locals, used, row, rowName.id, mode, x.key, kGsIxBase, x.key.First(kGsIxBase, mode == 2 ? p : rowName), &best, &bestRank);
    return best;
}
/* The plan for `rows` (one record) over `locals` (every keyed ground item of the area here). wholeWalk: the walk of this game's ground
   was not cut; recordCut: the record's header says rows were left out. Names win over keys: every row first keeps an item carrying
   its name, then an unnamed item whose key is its name, then takes over an unnamed item of its key; the rest are built, except a row
   whose name just left this ground (skipped) and a row whose item was made during play that a gone entry names or this game's own
   unwritten area close dropped (skipped - T-1587:
   any other listed made row is built: the world server holds it, and the holder's last write at the engine's area close leaves made
   rows out, as the plain game drops them - GsCloseLeavesMade). A kept or taken-over item whose quantity is not the row's is marked to be set to the
   row's. An item no row used is removed only when the walk and the record are whole, and never when guarded (counted in `guarded`).
   T-1429 s16 (F1796 design b): and a MAP item (locals[i].made 0) only when a row of `gone` (0 = none) names it (GsUnlistedRule) - else it
   is kept (keptMap, counted before the whole / cut hold). */
/* THIS GAME'S OWN PICKUPS AGAINST A RECORD IT APPLIES. A non-holder's pickup puts the item in the picker's inventory at once and asks
   the holder (a shown TAKE); when this game takes the area over (the holder crashed or left) before that TAKE is answered, the record it
   applies still lists the item. takes: name and units of each such pickup (a TAKE still out, or one ended because this game holds the
   area now). Each take marks at most one row's `taken`: first a row of its very name (GsSameNameB - an id, or a key bound to it), then
   a row whose key part is the take's (a bare-key pickup of an item the record names with an id) - among those, a row no live item here
   matched first (noLocal[r] 1, from a plan made before; 0 = not known): its item is the one that left this ground. Takes of one name
   are one pickup of that stack (their units summed). A row is marked by one pickup only. Returns the rows marked. */
struct GsTake { std::string name; int took; GsTake() : took(0) {} };
inline int GsTakenRows(std::vector<GsRow>* rows, const std::vector<GsTake>& takesIn, const GsBinds* binds = 0, const std::vector<int>* noLocal = 0)
{
    std::vector<GsTake> takes;
    for (size_t i = 0; i < takesIn.size(); ++i)
    {
        if (takesIn[i].took <= 0 || takesIn[i].name.empty()) continue;
        size_t k = 0;
        while (k < takes.size() && takes[k].name != takesIn[i].name) ++k;
        if (k < takes.size()) takes[k].took += takesIn[i].took; else takes.push_back(takesIn[i]);
    }
    std::vector<int> claimed(rows->size(), 0), done(takes.size(), 0);
    int marked = 0;
    for (int pass = 0; pass < 3; ++pass)
        for (size_t t = 0; t < takes.size(); ++t)
        {
            if (done[t] != 0 || takes[t].took <= 0 || takes[t].name.empty()) continue;
            for (size_t r = 0; r < rows->size(); ++r)
            {
                if (claimed[r] != 0) continue;
                const std::string& rn = (*rows)[r].name;
                if (pass == 0) { if (GsSameNameB(takes[t].name, rn, binds) == 0) continue; }
                else if (GsSameName(takes[t].name, rn) == 0) continue;
                if (pass == 1 && (noLocal == 0 || r >= noLocal->size() || (*noLocal)[r] == 0)) continue;
                (*rows)[r].taken = takes[t].took; claimed[r] = 1; done[t] = 1; ++marked;
                break;
            }
        }
    return marked;
}
inline void GsApplyPlan(const std::vector<GsRow>& rows, const std::vector<GsLocal>& locals, int wholeWalk, unsigned int recordCut,
                        const std::vector<coopgrec::GroundGone>* gone, GsPlan* out, const GsBinds* binds = 0, GsNameWork* work = 0)
{
    GsLocalIndex at;
    GsLocalsIndex(locals, &at, work);
    std::vector<GsNamePart> rowName(rows.size());
    for (size_t r = 0; r < rows.size(); ++r) GsPartOf(rows[r].name, &rowName[r], work);
    GsNameIndex goneIx(work), bx(work);   /* the gone rows, looked up as GsGoneNamesRow, GsGoneFind and GsGoneFindSpot do */
    if (gone != 0) { GsIxAddNames(*gone, &goneIx, work); GsBindIndex(binds, &bx); }
    GsPlan p;
    p.act.assign(rows.size(), kGsBuild);
    p.local.assign(rows.size(), -1);
    p.fixQty.assign(rows.size(), 0);
    std::vector<int> used(locals.size(), 0);
    std::vector<int> goneUsed(gone != 0 ? gone->size() : 0, 0);   /* T-1587: a gone entry removes at most one spot item */
    for (int mode = 0; mode < 3; ++mode)
        for (size_t r = 0; r < rows.size(); ++r)
        {
            if (p.local[r] >= 0) continue;
            const int k = GsPick(locals, at, used, rows[r], rowName[r], mode);
            if (k < 0) continue;
            used[(size_t)k] = 1;
            p.local[r] = k;
            p.act[r] = (mode == 2) ? kGsTakeOver : kGsKeep;
            if (mode == 0) { if (locals[(size_t)k].name.empty()) ++p.byRecId; }
            else { ++p.byKey; if (rowName[r].id != 0) ++p.byKeyIdRow; }
        }
    for (size_t r = 0; r < rows.size(); ++r)
    {
        if (p.act[r] == kGsBuild && rows[r].gone != 0) p.act[r] = kGsSkipGone;   /* M6: never rebuild a name that just left this ground */
        else if (p.act[r] == kGsBuild && GsMadeRowBuilds(rows[r].made, GsIxFirst(goneIx, rowName[r], &bx, 0) >= 0 ? 1 : 0, rows[r].closed) == 0) p.act[r] = kGsSkipMade;   /* T-1587 */
        else if (p.act[r] == kGsBuild && rows[r].taken > 0 && GsRowWant(rows[r]) == 0) p.act[r] = kGsSkipTaken;   /* this game's own pickup holds it: never built back */
        if (rows[r].taken > 0 && GsRowWant(rows[r]) > 0) ++p.takenPart;
        if (p.act[r] == kGsKeep) ++p.kept;
        else if (p.act[r] == kGsTakeOver) ++p.taken;
        else if (p.act[r] == kGsSkipGone) ++p.skippedGone;
        else if (p.act[r] == kGsSkipMade) ++p.skippedMade;
        else if (p.act[r] == kGsSkipTaken) ++p.skippedTaken;
        else ++p.built;
        /* a kept or taken-over item is set to the units the row stands for here (GsRowWant): the units this game's pickup took are never put back */
        if (p.local[r] >= 0 && locals[(size_t)p.local[r]].qty != GsRowWant(rows[r]) && GsRowWant(rows[r]) > 0)
        {   /* M5; fold 2 (item 1): never for a guarded item - one held for a TAKE or a pick in flight, this game's own unconfirmed drop, or
               one added or changed here in the last seconds (a record older than that change would put picked units back) */
            if (locals[(size_t)p.local[r]].guard != 0) ++p.qtyGuarded;
            else { p.fixQty[r] = 1; ++p.qtyFixes; }
        }
    }
    for (size_t i = 0; i < locals.size(); ++i)
    {
        if (used[i] != 0) continue;
        int byName = -1, byKey = -1;
        if (gone != 0)
        {
            GsNamePart q;
            if (!locals[i].name.empty()) { GsPartOf(locals[i].name, &q, work); byName = GsIxFirst(goneIx, q, &bx, 0); }
            if (!locals[i].key.empty()) { GsPartSet(&q, 0, locals[i].key); byKey = goneIx.First(kGsIxBase, q); }
        }
        if (locals[i].guard != 0)
        {   /* T-1587: a spot item a gone entry newer than its area file names is removed - not held by a cut walk or record (no row ever
               lists a spot item) */
            const int gs = (gone != 0 && locals[i].guard == kGsGuardSpot) ? (locals[i].name.empty() ? byKey : byName) : -1;
            const int judge = (gs >= 0) ? GsSpotGoneJudge((*gone)[(size_t)gs].stamp, (*gone)[(size_t)gs].slot, locals[i].fileStamp, locals[i].fileWriter) : 0;
            const int used = (gs >= 0 && (size_t)gs < goneUsed.size()) ? goneUsed[(size_t)gs] : 0;
            if (GsSpotGoneYield(locals[i].guard, gs, judge, used) == 0)
            {
                if (judge == kGsSpotNewerFile) ++p.spotKeptNewer;
                else if (judge == kGsSpotOtherClock) ++p.spotKeptClock;
                else if (judge == kGsSpotRemove && used != 0) ++p.spotKeptUsed;
                ++p.guarded;
                continue;
            }
            goneUsed[(size_t)gs] = 1;
            p.remove.push_back(i); p.removeGone.push_back(gs); p.removeSpot.push_back(1); ++p.spotGoneRemoved;
            continue;
        }
        const int gi = GsIxMin(byName, byKey);
        if (GsUnlistedRule(locals[i].made, gi) == kGsUnlistedKeepMap) { p.keptMap.push_back(i); ++p.mapKept; continue; }   /* T-1429 s16 */
        if (GsUnlistedMadeKept(locals[i].made, locals[i].keptLoaded, gi) != 0) { ++p.liveMadeKept; continue; }   /* T-1587 review fold 2: this ground's live drop */
        if ((wholeWalk == 0 || recordCut != 0) && GsGoneNamedMapRemoves(locals[i].made, gi) == 0) { ++p.removeHeld; continue; }   /* T-1587: a gone row's map item is removed even so */
        p.remove.push_back(i);
        p.removeGone.push_back(locals[i].made == 0 ? gi : -1);
        p.removeSpot.push_back(0);
        if (locals[i].made == 0) ++p.goneRemoved;
    }
    if (out) *out = p;
}
inline void GsApplyPlan(const std::vector<GsRow>& rows, const std::vector<GsLocal>& locals, int wholeWalk, unsigned int recordCut, GsPlan* out)
{
    GsApplyPlan(rows, locals, wholeWalk, recordCut, 0, out);
}

/* ---- T-1429 s16 (F1789): log-only helpers for the ground record's write and apply lines (they decide nothing the game does) ----
   GsRemoveWhy: why the plan removed local item l (an item no row used): the record lists no row at all; no row carries its name or
   key; or a row carries its name or key but did not take it (another item matched that row first, or the item carries another name).
   GsFirstWriteSay: 1 = the write gets its one-line timing note - every seed (the area's first record in the world) and the first
   write of the area in this load. GsCapStep: a per-life line cap - 1 say, 2 say as the LAST line, 0 muted (count it); *said counts.
   GsSinceMs: ms from `at` to `now` on the tick clock (wrap-safe), -1 = `at` not known (0). */
const int kGsWhyRecordEmpty = 1, kGsWhyNoRowNamesIt = 2, kGsWhyRowNotMatched = 3;
inline int GsRemoveWhy(const std::vector<GsRow>& rows, const GsLocal& l)
{
    if (rows.empty()) return kGsWhyRecordEmpty;
    for (size_t r = 0; r < rows.size(); ++r)
    {
        if (!l.name.empty() && GsSameName(rows[r].name, l.name) != 0) return kGsWhyRowNotMatched;
        if (!l.key.empty() && (GsNameIsKey(rows[r].name, l.key) != 0 || rows[r].key == l.key)) return kGsWhyRowNotMatched;
    }
    return kGsWhyNoRowNamesIt;
}
inline const char* GsRemoveWhyName(int w)
{
    if (w == kGsWhyRecordEmpty) return "the record lists no item at all";
    if (w == kGsWhyNoRowNamesIt) return "no row of the record names it or its key";
    if (w == kGsWhyRowNotMatched) return "a row names it or its key but another item or name took that row";
    return "?";
}
inline int GsFirstWriteSay(int seed, int writesThisLoad) { return (seed != 0 || writesThisLoad == 0) ? 1 : 0; }
inline int GsCapStep(int* said, int cap)
{
    if (*said >= cap) return 0;
    ++*said;
    return (*said == cap) ? 2 : 1;
}
inline long long GsSinceMs(unsigned int now, unsigned int at) { return at == 0u ? -1LL : (long long)(unsigned int)(now - at); }

/* ---- T-1129: a shop spot's item has ONE source, the area file the holder writes ----
   The engine's spot load-from-save (0x5562A0) restores the item from that file and links it both ways: item+0x188 = the spot, and the
   spot's held hand (five id words from +0x148, type 0xB = none) names the item. The spot update releases a picked-up item without
   clearing item+0x188, so a set +0x188 alone does not mean held. SpotHeldJudge is the verdict from those reads: 1 held, 0 not held
   (no spot, a stale +0x188 - the spot's hand is none or names another item), -1 a read faulted (callers handle it as 0, counted).
   SpotRowDecide is what the ground road does with an item at each site: a held item is never sent by the holder's catch-up answer
   (ADD, world-loot ADD or pairing), never listed by the asker, never a row of the ground record, and never removed by a record
   apply unless a gone entry names it (T-1587, GsSpotGoneYield; it may still be kept or taken over by a row); a GONE still matches it, so a live pick-up on the holder removes the other
   game's restored copy. An item not held (or unreadable) is handled as any ground item. */
const unsigned int kSpotHandNone = 0xBu;   /* the hand type of an empty hand */
const int kSpotSiteServe = 0, kSpotSiteList = 1, kSpotSiteWrite = 2, kSpotSiteApply = 3, kSpotSiteGone = 4;
const int kSpotRowPass = 0, kSpotRowSkip = 1, kSpotRowGuard = 2;
inline int SpotHeldJudge(int readOk, int spotSet, unsigned int handType, int handNamesItem)
{
    if (readOk == 0) return -1;
    if (spotSet == 0 || handType == kSpotHandNone || handNamesItem == 0) return 0;
    return 1;
}
inline int SpotRowDecide(int spotHeld, int site)
{
    if (spotHeld != 1) return kSpotRowPass;
    if (site == kSpotSiteApply) return kSpotRowGuard;
    if (site == kSpotSiteGone) return kSpotRowPass;
    return kSpotRowSkip;
}

}   /* namespace coopgsync */

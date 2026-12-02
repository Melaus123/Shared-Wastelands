#pragma once
/* THE END ORDER: WHERE AN ITEM THAT MUST GO BACK INTO A CONTAINER GOES - one decision for every put-back road.
   In order, from the container's live contents at the moment of the put-back: the exact cell it left -> a stack of the same item it
   merges onto (the stack's limit read first) -> any free cell -> the ground at that container. A step the engine then refuses is
   closed and the order asked again with it shut. The item is never destroyed. A road that may not put it on the ground yet
   (groundNow 0: a hold's item kept with no room waits kHdKeptGroundMs; an escrowed take waits for its third refusal) KEEPS it and
   asks again later - each road bounds that wait. One wait has no end this game can reach without a new message: a hold's box that
   this game neither writes nor has loaded (its ground step needs the box here); such an item is lost at the next save or teardown
   (the saved-escrow stage).
   The roads (RoadName: the [ENDORDER] line's first word and the REPORT row endOrder):
     take        a TAKE put back into this game's own container (ItRollbackTake and the escrow's refusals): a refused or lapsed
                 take, the taker's own half failing (its PLACED ok=0), the escrow's return
     hold        a hold's kept item handed back into the container it came out of (HdPutBack): edges, saves, zone writes, retries
     landRefused a hold whose LAND was refused for good (holdwire.h LandRefusalFinal): the writer's row ends by this order
     areaMoved   a take whose box's patch of map changed hands meanwhile: on the ground at the box, as a hold's item is when its
                 box's writer changes
   Header-only, no engine types; shared by items.cpp and the offline suite. C++03. */

namespace endorder {

const int kCell = 0, kStack = 1, kAny = 2, kGround = 3, kKeep = 4, kStepCount = 5;
const int kRoadTake = 0, kRoadHold = 1, kRoadLandRefused = 2, kRoadAreaMoved = 3, kRoadCount = 4;

/* THE DECISION. cellOk: the cell it left takes it now; stackOk: a stack of the same item in that container has room for all its
   units; anyOk: some free cell takes it; groundNow: this road may put it on the ground at the container now. */
inline int Next(int cellOk, int stackOk, int anyOk, int groundNow)
{
    if (cellOk != 0) return kCell;
    if (stackOk != 0) return kStack;
    if (anyOk != 0) return kAny;
    return (groundNow != 0) ? kGround : kKeep;
}
/* STACK ROOM: a stack of `have` units takes `units` more when it is the same item and its limit (read live) is above 1 and not passed. */
inline int StackRoom(int sameItem, int have, int units, int stackMax)
{
    return (sameItem != 0 && units > 0 && have > 0 && stackMax > 1 && have + units <= stackMax) ? 1 : 0;
}
inline const char* StepName(int s)
{
    switch (s)
    {
    case kCell: return "cell";
    case kStack: return "stack";
    case kAny: return "any";
    case kGround: return "ground";
    case kKeep: return "kept";
    default: return "?";
    }
}
inline const char* RoadName(int r)
{
    switch (r)
    {
    case kRoadTake: return "take";
    case kRoadHold: return "hold";
    case kRoadLandRefused: return "landRefused";
    case kRoadAreaMoved: return "areaMoved";
    default: return "?";
    }
}
/* A TAKE WHOSE BOX CHANGED HANDS while it was out (the owner's put-back finds another game, or none, holds the box's patch of map).
   The taker shows the item back in ITS copy of the box when its half ends; when the taker writes the box now, that copy is the item
   and the old writer must not end it a second time. So the old writer puts it on the ground at the box only when nobody writes the
   box (unowned), or a known third game does (both slots known and different). An escrowed row (its ok answer sent, no PLACED yet) is
   never dropped - a late PLACED still settles it. 1 = the ground at the box; 0 = the arms that keep it or leave it alone. */
inline int AreaMovedGround(int escrow, int unowned, int writerSlot, int askerSlot)
{
    if (escrow != 0) return 0;
    if (unowned != 0) return 1;
    return (writerSlot >= 0 && askerSlot >= 0 && writerSlot != askerSlot) ? 1 : 0;
}
/* The [ENDORDER] lines: the first kLogFirst decisions, then one in kLogEvery (the REPORT counters count them all). */
const long long kLogFirst = 40, kLogEvery = 100;
inline int LogSay(long long n) { return (n <= kLogFirst || (n % kLogEvery) == 0) ? 1 : 0; }

}   /* namespace endorder */

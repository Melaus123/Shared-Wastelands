#pragma once
/* T-1223: A LIVING PERSON WHO SAYS HE IS IN A CAGE OR A BED STANDS ON THAT BUILDING'S OWN LIST. The engine lets him fall off it: a new
   handle for one person there (Character::setHandle, the squad split) empties the whole list, and a second body of him that was seated
   first takes the place with it when it is removed. The place then counts as free and the next prisoner is put in beside him. The watch
   (spawn.cpp CageOccupantWatch) asks OffStep on each of its passes; the safe point (SeatBackDrain) asks SafePoint on fresh reads. No
   engine types: the offline suite (coop-test) compiles this header. */

namespace swseatkeep {

const int kOffPasses = 2;       /* off the list on so many passes in a row (500 ms each) before the safe point is asked: a put-in under way is over by then */
const int kFullSayPasses = 6;   /* a full list is said from this pass on: a second body about to be removed fills it for a moment */

/* The passes in a row he has been off the list of the same building, this one included. there = alive and in a building; listed 1 on the
   list, 0 not, -1 unreadable */
inline int OffStep(int before, int there, int sameBuilding, int listed)
{
    if (there == 0 || listed != 0) return 0;
    if (sameBuilding == 0 || before < 0) return 1;
    return before < 1000000 ? before + 1 : before;
}
/* K2, everything read again: kPutBack = the building's own take is called for him; kFull = nobody is added */
enum { kNothing = 0, kPutBack = 1, kFull = 2 };
inline int SafePoint(int there, int sameBuilding, int listed, long long size, int limit)
{
    if (there == 0 || sameBuilding == 0 || listed != 0 || size < 0 || limit <= 0) return kNothing;
    return size < limit ? kPutBack : kFull;
}

/* A caged slave stays in his cage: whether the engine's search for a free cage of his master answers 'none' (farm.cpp detour_freeCage).
   Only in a multiplayer world, for a person this game runs who sits in a cage (+0x2F8 == 2) that still stands: his job is done there
   ('none' is also the engine's own answer when no cage is free). crowdedOut = he is off its list and others fill it (SafePoint kFull): the
   place is another's, so he may look for a free cage. Everyone else gets the engine's answer. */
inline int StaysInCage(int single, int copy, int inSomething, int cageStands, int crowdedOut)
{ return (single == 0 && copy == 0 && inSomething == 2 && cageStands != 0 && crowdedOut == 0) ? 1 : 0; }
/* T-1692: whether the put-back is for this building. counted = a building whose places the runner of the machine hands out (farm.cpp's
   worker spots), torture = it is a torture building (a Peeler Machine), ins = his +0x2F8. A cage or bed: the take as it is. A torture
   building: only for its PRISONER (ins 2, written by the put-in alone), by the engine's take without the runner's gate - he is in the
   machine already. Its worker (ins 0) and every other counted building are passed by. */
enum { kPassBy = 0, kOwnTake = 1, kPastTheGate = 2 };
inline int PlaceKind(int counted, int torture, int ins)
{
    if (counted == 0) return kOwnTake;
    return (torture != 0 && ins == 2) ? kPastTheGate : kPassBy;
}
/* A torture building's most: the engine's take compares it unsigned (0xF7FF0), so a negative one never fills. */
inline int PlaceLimit(int kind, int limit) { return (kind == kPastTheGate && limit < 0) ? 0x7FFFFFFF : limit; }

}   /* namespace swseatkeep */

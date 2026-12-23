/* src/common/houserow.h - WHICH HOUSE A PLAYER'S PIECE BELONGS TO, as its registry row, its piece record and pp.build name it.
 * The engine's own fact decides (the layout a piece was made from, else its inside-building hand: bedmatch.h OuterAskOf).
 * Pure rules; the engine reads are the plugin's (build.cpp BdHouseOf, BdHouseHealRow, BdHouseSettle, BdLooseAt). */
#ifndef COOP_HOUSEROW_H
#define COOP_HOUSEROW_H

namespace houserow {

/* where a piece stands. ask: 0 = the engine names no house, 1 = it names one that answers here, anything else = a house is named and
   does not answer, or the read failed. houseReady: that house is standing, has an inside and gives a key, a position and a rotation. */
const int kHrFree   = 0;   /* free-standing */
const int kHrInside = 1;   /* inside the house found */
const int kHrWait   = 2;   /* not known now: never written as free-standing */
inline int HouseOfPiece(int ask, int houseReady)
{
    if (ask == 0) return kHrFree;
    return (ask == 1 && houseReady != 0) ? kHrInside : kHrWait;
}

/* a row that exists already, against the house the piece stands in. sameHouse: the row's house key names that house. rowHouseGone: a
   complete search finds no building at the row's house key (an upgrade gives a house another key). */
const int kHhNone  = 0;    /* nothing to do */
const int kHhFill  = 1;    /* the row names no house: it is filled in */
const int kHhMove  = 2;    /* the row names a house that is not here any more: it takes the piece's own */
const int kHhOther = 3;    /* both houses stand here: the row is left as its placement wrote it, and counted */
inline int HouseHeal(int house, int rowHasHouse, int sameHouse, int rowHouseGone)
{
    if (house != kHrInside) return kHhNone;
    if (rowHasHouse == 0) return kHhFill;
    if (sameHouse != 0) return kHhNone;
    return (rowHouseGone != 0) ? kHhMove : kHhOther;
}

/* a row read from the live piece (a scan or a restore made it, or filled its house in), against its placement's stored records - the
   shared piece record, else the player's own pp.build row. A body can stand loose because another game made it from a row that named no
   house and saved the area: the record that names a house decides, never that body. known: the records that could name one are read (the
   area's list applied, pp.build handed over). recHouse: one of them names a house. sameHouse: the row's own one. */
const int kRhKeep = 0;     /* the row stands as read from the live piece */
const int kRhTake = 1;     /* the record's whole placement: house, form, floor, outside, place */
const int kRhWait = 2;     /* not known yet: the row is written nowhere */
inline int RowHouse(int known, int recHouse, int rowHasHouse, int sameHouse)
{
    if (known == 0) return kRhWait;
    if (recHouse == 0) return kRhKeep;
    return (rowHasHouse == 0 || sameHouse != 0) ? kRhTake : kRhKeep;   /* another house: the engine's own answer stands */
}

/* before a piece named inside a house is made: is its body here already? insideFound: the house's own list holds it. insideDone: that
   list was read whole. loose: 1 a building stands at the key outside that list, 0 none does, -1 not known (its area is not loaded). */
const int kBsInside = 0;   /* it stands in the house: taken on */
const int kBsStands = 1;   /* it stands here outside the list: taken on where it stands, under the house its record names */
const int kBsMake   = 2;   /* none stands here: made in the house */
const int kBsWait   = 3;   /* not known yet: nothing made */
inline int BodyStands(int insideFound, int insideDone, int loose)
{
    if (insideFound != 0) return kBsInside;
    if (loose > 0) return kBsStands;
    return (insideDone != 0 && loose == 0) ? kBsMake : kBsWait;
}

/* several bodies at one key: the one whose hand names the house, else the nearest to the key's place, else the first listed. -1 = none */
inline int PickBody(const int* namesHouse, const float* dist2, int n)
{
    int best = -1;
    for (int i = 0; i < n; ++i)
    {
        if (best < 0) { best = i; continue; }
        const int a = namesHouse[i] != 0 ? 1 : 0, b = namesHouse[best] != 0 ? 1 : 0;
        if (a > b || (a == b && dist2[i] < dist2[best])) best = i;
    }
    return best;
}

/* the 'outside' flag of a row: a set one is kept, and the live piece's sets it */
inline int OutsideOf(int rowOutside, int liveOutside) { return (rowOutside != 0 || liveOutside != 0) ? 1 : 0; }

}   /* namespace houserow */
#endif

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

/* the pieces of a house within a tenth of a row's place, in x and z, when none stands at its exact key: which is the row's own? A key's height
   can change by any amount over a reload, so the height alone never refuses a player's piece. others[i]: the piece is known under its own
   key as another one (it is never taken); players[i]: a player owns the live piece; dy10[i]: its height against the row's, in tenths. A
   piece off the row's own height that no player owns is the house's own furniture: another one too. One left = it is the piece. Several
   left (the same kind on two floors): the only one at the row's own height, else none is named. */
const int kPnNone = -1, kPnUnsure = -2;
const long kPnLevel10 = 15;   /* heights this near are one floor */
inline int PickNear(const int* others, const int* players, const long* dy10, int n)
{
    int one = kPnNone, level = kPnNone, left = 0, levels = 0;
    for (int i = 0; i < n; ++i)
    {
        const int atLevel = (dy10[i] <= kPnLevel10 && dy10[i] >= -kPnLevel10) ? 1 : 0;
        if (others[i] != 0 || (atLevel == 0 && players[i] == 0)) continue;
        ++left; one = i;
        if (atLevel != 0) { ++levels; level = i; }
    }
    if (left <= 1) return one;
    return levels == 1 ? level : kPnUnsure;
}

/* A TURRET ON A HOUSE'S GROUND FLOOR comes back from the save lower than it was built, and a piece's key holds its height: the key its body
   gives after a load is another one than the name its records have. One body = one name.
   At the scan of a loaded area, for a turret whose own key has no row: ownKnown = the world has this very key as a piece of this game (or
   says it was taken down); bodies = the turrets of its record at its spot (x and z within a tenth) on that floor, itself among them;
   names / gone = this game's other names there that stand, and those taken down whose removal is still kept. */
const int kTsOwn    = 0;   /* it goes under its own key */
const int kTsPlaced = 1;   /* it is the one piece named there: it goes under that name */
const int kTsGone   = 2;   /* it is an older save's copy of the one taken down there */
inline int TurretScanName(int ownKnown, int bodies, int names, int gone)
{
    if (ownKnown != 0 || bodies != 1) return kTsOwn;
    if (names != 0) return names == 1 ? kTsPlaced : kTsOwn;
    return gone == 1 ? kTsGone : kTsOwn;
}
/* At the restore of a name whose spot holds such a turret. sameKey: the body's own key is the restored name. holder: whose row holds the
   body now. bodyKnown: the world has the body's own key as a piece of this game. placeThis / placeOther: the placement numbers of the
   restored name and of the other one (0 = not known); two different numbers are two pieces. A name the world does not have yet gives
   way to the placed one; of two names the world has, the body's own key stays, because by it the other games tell that the ended name's
   removal is not the turret's. */
const int kThNone = 0, kThThis = 1, kThBody = 2, kThOther = 3;   /* no row, the restored name's, the row at the body's own key, a third name's */
const int kTwNone       = 0;   /* one name: the restore goes on */
const int kTwDropBody   = 1;   /* the row at the body's own key goes, nothing of it was shared: the restore goes on and takes the body */
const int kTwEndThis    = 2;   /* the restored name ends */
const int kTwEndOther   = 3;   /* the name that holds the body ends: the restore goes on and takes the body */
inline int TurretTwin(int bodies, int sameKey, int holder, int bodyKnown, unsigned int placeThis, unsigned int placeOther)
{
    if (bodies != 1 || (placeThis != 0u && placeOther != 0u && placeThis != placeOther)) return kTwNone;
    if (sameKey != 0) return holder == kThOther ? kTwEndOther : kTwNone;
    if (bodyKnown != 0 || holder == kThOther) return kTwEndThis;
    return holder == kThBody ? kTwDropBody : kTwNone;
}

/* the 'outside' flag of a row: a set one is kept, and the live piece's sets it */
inline int OutsideOf(int rowOutside, int liveOutside) { return (rowOutside != 0 || liveOutside != 0) ? 1 : 0; }

/* the 'outside' flag a piece is made with when no placing of a player says it (a test lever, another player's kept piece): the house's own
   answer, as the game's placing asks it - a ruin shows its furniture at once, because its inside is never opened. read 0 = the house could
   not be asked: not outside */
inline int MadeOutside(int read, int ruin) { return (read != 0 && ruin != 0) ? 1 : 0; }

}   /* namespace houserow */
#endif

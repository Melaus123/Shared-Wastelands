#ifndef SW_ADMINDELETE_H
#define SW_ADMINDELETE_H
/* AN ADMIN DELETES A BUILDING (the Level Editor window's 'Delete building', admincmd::kVerbDeleteBuilding).
 *
 * The admin's game names the building by its key and says whether a player or a town owns it; the world server checks the admin and
 * picks the game that carries it out (TargetSlot); that game judges the building again (JudgeHere). A player's piece it takes down by
 * its removal mark. A town's building it only marks (the 'removed' flag of its building record, bldgrec.h) and answers done, with the
 * building standing; the world server makes the deletion final and sends that record to every game, and it takes the building down
 * on each of them alike, the game that answered included (RemoveStep). An order that never ends so leaves it standing everywhere.
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */
#include <string>
#include "admintool.h"
#include "piecerec.h"

namespace admindelete {

enum Kind { kKindNone = 0, kKindPlayer = 1, kKindTown = 2 };
/* what a game reads of one building. Every value is 1 / 0; townOwned is -1 when the owner is not readable. */
struct Facts
{
    int row;        /* a player's piece, furniture and machines included: a live row in the list of players' pieces */
    int top;        /* the building stands by itself, in no other building */
    int door;       /* a door */
    int wall;       /* a wall piece */
    int gate;       /* a gate */
    int interior;   /* it has an inside */
    int townOwned;  /* a town, and no player, owns it */
    Facts() : row(0), top(0), door(0), wall(0), gate(0), interior(0), townOwned(-1) {}
};
/* what an admin may delete: any piece a player placed or bought - a building, a wall, a gate, a machine, furniture; a town's building
   nobody bought that has an inside. Doors, and a town's furniture, signs, walls, gates and outdoor machines: no. */
inline int DeletableKind(const Facts& f)
{
    if (f.door != 0) return kKindNone;
    if (f.row != 0) return kKindPlayer;
    if (f.top == 0 || f.townOwned != 1 || f.wall != 0 || f.gate != 0 || f.interior == 0) return kKindNone;
    return kKindTown;
}
/* the building a click means. A door is a part: it means the building it hangs on (a gate's door: the gate), and nothing when no
   building lists it. Everything else means itself: a house's walls, roof and stairs are the house to the engine; a bed or a machine is
   a piece of its own. door: the clicked one is a door; parentLists: the building it names as its parent has it in its door list */
enum ClickMeaning { kClickNothing = 0, kClickItself = 1, kClickParent = 2 };
inline int ClickMeans(int door, int parentLists) { return door == 0 ? kClickItself : (parentLists != 0 ? kClickParent : kClickNothing); }
/* the buy window's answer (2 = buy, every other value does nothing) for a building; waits: it is deleted and waits for its removal */
inline int BuyAnswer(int result, int waits) { return (result == 2 && waits != 0) ? 0 : result; }
/* the slot of the game that carries it out, -1 = none: a town's building - the holder of its area; a player's piece - the game that
   writes it (piecerec::PieceWriterSlotOf: its owner's while that game has the area loaded, else the area's holder) */
inline int TargetSlot(int town, int ownerSlot, int ownerLoaded, int holderSlot)
{
    if (town != 0) return holderSlot >= 0 ? holderSlot : -1;
    const int s = piecerec::PieceWriterSlotOf(ownerSlot, ownerLoaded, holderSlot);
    return s >= 0 ? s : -1;
}
/* that game's judgement at the moment of the removal: kDoneOk = go on. standing: the building resolves by its key; mine: this game
   writes it; deletable: DeletableKind still says the kind asked; inside: someone who is not dead is in it (-1 = not readable);
   wallWhole: 1 = no wall, or every joined piece is loaded */
inline int JudgeHere(int standing, int mine, int deletable, int inside, int wallWhole)
{
    if (standing == 0 || mine == 0 || deletable == 0) return admintool::kDoneFailed;
    if (inside > 0) return admintool::kDoneInside;
    if (inside < 0) return admintool::kDoneFailed;
    if (wallWhole == 0) return admintool::kDoneWall;
    return admintool::kDoneOk;
}
/* a town's building whose record says removed, once nothing else stops it here. ordered: an admin's order for it is open on this game;
   orderOpen: the record says that its order is not ended; hold: 1 this game holds its area, 0 another game, below 0 not known (the
   world server is not heard). The holder alone removes the records of what stood inside, so the building goes only while it is known
   who that is. */
enum RemoveDo { kRemoveWait = 0, kRemoveAnswer = 1, kRemoveTakeDown = 2 };
inline int RemoveStep(int ordered, int orderOpen, int hold)
{
    if (ordered != 0) return kRemoveAnswer;
    return (orderOpen != 0 || hold < 0) ? kRemoveWait : kRemoveTakeDown;
}
/* the people inside, looked at right before that step, on every game. ordered: this game carries out an admin's open order; players:
   players' characters inside, by their own games' word; living: living characters counted inside here, one that cannot be read counted
   too (-1 = none could be read); waitedMs: how long the removal has waited here for people. An order is refused; without one the
   removal waits: for a player's character as long as it takes, for others kPeopleWaitMs (people who live there never leave). */
enum People { kPeopleGo = 0, kPeopleWait = 1, kPeopleRefuse = 2 };
const unsigned kPeopleWaitMs = 60000u;
inline int PeopleRule(int ordered, int players, int living, unsigned waitedMs)
{
    if (players <= 0 && living == 0) return kPeopleGo;
    if (ordered != 0) return kPeopleRefuse;
    if (players > 0) return kPeopleWait;
    return waitedMs < kPeopleWaitMs ? kPeopleWait : kPeopleGo;
}
/* since when people are inside, as the removal here has seen it (0 = nobody inside): it starts anew once the building was empty, so whoever
   walks in later has the whole time again */
inline unsigned PeopleSince(unsigned since, int players, int living, unsigned nowMs)
{
    if (players <= 0 && living == 0) return 0u;
    return since != 0u ? since : (nowMs != 0u ? nowMs : 0xFFFFFFFFu);
}
/* the owner a player's piece had when the world server handed the order out (Do.num = slot + 1, 0 = not said) is still its owner */
inline int OwnerStands(unsigned num, int ownerNow) { return (num == 0u || (int)num - 1 == ownerNow) ? 1 : 0; }

/* the ray o + t * d against the box centre c, half size h: 1 = hit, *t = where it enters (0 when it starts inside) */
inline int RayBox(const float* o, const float* d, const float* c, const float* h, float* t)
{
    float lo = 0.0f, hi = 1.0e9f;
    for (int i = 0; i < 3; ++i)
    {
        if (!(h[i] >= 0.0f)) return 0;
        const float a = c[i] - h[i] - o[i], b = c[i] + h[i] - o[i];
        if (d[i] > -1.0e-7f && d[i] < 1.0e-7f) { if (a > 0.0f || b < 0.0f) return 0; continue; }
        float n = a / d[i], f = b / d[i];
        if (n > f) { const float s = n; n = f; f = s; }
        if (n > lo) lo = n;
        if (f < hi) hi = f;
        if (lo > hi) return 0;
    }
    *t = lo;
    return 1;
}

}   /* namespace admindelete */
#endif

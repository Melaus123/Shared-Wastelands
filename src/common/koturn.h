/* src/common/koturn.h - A COPY MADE KNOCKED OUT TAKES THE ENGINE'S NEXT TURN.
 *
 * ONE RULE, ownedmirror.h's: nothing in here reads engine memory, reads a global, calls the operating system or includes a header,
 * so the offline suite drives it directly.
 *
 * WHY. A copy whose owner says knocked out is built standing. The owner's knocked-out flag and wake-up clock are laid on it
 * (medical.cpp ApplyLatch), and the copy's own engine lets it fall at its next turn. The engine gives 8 people a turn per frame, so
 * among some hundred people that turn is seconds away. The engine also keeps a queue of people whose turn comes first (it uses it for
 * orders) and serves 2 of them a frame. A new knocked-out copy goes into that queue once: the turn is the engine's own, taken on the
 * engine's own thread, and whether the copy falls is decided there as at any other turn.
 *
 * WHAT A PLAYER'S ORDER CAN LOSE. An order a player gives stands in the same queue, and ours go in at its head. Room() hands over 2
 * only when nobody waits, and 1 when somebody does, so one of the 2 turns of every frame is left to those who wait: a single order
 * loses nothing, but many waiting orders take up to twice as long while ours drain (ten of them ten frames instead of five).
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#ifndef SW_KOTURN_H
#define SW_KOTURN_H

namespace koturn {

const int kServedAFrame = 2;                /* the engine's own number of queued turns a frame */
const int kQueueLong    = 100;              /* that many wait already: none of ours is added (the engine refuses an entry past 150 / 200) */
const unsigned long kBirthMs  = 30000;      /* a copy not handed over this long after it was made keeps its ordinary turn */
const unsigned long kHandedMs = 10000;      /* how long a copy handed over is watched for its fall */

/* How many copies may be handed over this frame. queued: the people waiting in the engine's queue now, -1 unreadable. */
inline int Room(int queued)
{
    if (queued < 0 || queued >= kQueueLong) return 0;
    if (queued >= kServedAFrame) return 1;
    return kServedAFrame - queued;
}

enum { kKeep = 0, kHand, kLimp, kGone, kMine, kDead, kAwake, kCarried, kLate, kSteps };

/* What is read of one copy each frame. */
struct See
{
    bool here;              /* the same character is still registered under its uid */
    bool mine;              /* this game runs it now */
    bool dead;
    bool ownerKo;           /* the owner's last word says knocked out */
    bool carried;
    int limp;               /* its ragdoll bit: 1 on, 0 off, -1 unreadable */
    bool latched;           /* the owner's flag and clock have been laid on it */
    bool ready;             /* its parts are there and no body rebuild is queued on it */
    bool handed;            /* it was handed over already */
    unsigned long madeMs;   /* since it was made */
    unsigned long handedMs; /* since it was handed over */
};

/* kKeep = look again next frame; kHand = into the engine's queue now; anything else ends the watch, by that reason. A copy is never
   handed over twice, nor before the owner's flag and clock are on it, nor once it is awake, limp, dead, carried or this game's own. */
inline int Step(const See& s, int room)
{
    if (!s.here) return kGone;
    if (s.mine) return kMine;
    if (s.dead) return kDead;
    if (!s.ownerKo) return kAwake;
    if (s.carried) return kCarried;
    if (s.limp == 1) return kLimp;
    if (s.handed) return s.handedMs >= kHandedMs ? kLate : kKeep;
    if (s.madeMs >= kBirthMs) return kLate;
    if (!s.latched || !s.ready || s.limp != 0 || room <= 0) return kKeep;
    return kHand;
}

inline const char* StepText(int step)
{
    switch (step)
    {
    case kLimp:    return "limp";
    case kGone:    return "gone";
    case kMine:    return "ours now";
    case kDead:    return "dead";
    case kAwake:   return "awake";
    case kCarried: return "carried";
    case kLate:    return "not limp in time";
    default:       return "?";
    }
}

}   /* namespace koturn */

#endif

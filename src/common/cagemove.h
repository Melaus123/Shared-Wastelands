/* src/common/cagemove.h - A COPY IN ANOTHER CAGE THAN THE ONE ITS OWN GAME NAMES IS MOVED TO THE NAMED ONE.
 *
 * The game that runs a prisoner names the cage he sits in; every other game holds its copy of him in that cage. When he changes cage,
 * a copy that is already caged is moved: taken out and seated in the named cage in one step at the safe point. Slave poles, prisoner
 * posts and the peeler are named and entered the same way, so "cage" below means any of them. A copy lying in another bed than the one
 * its own game names is moved by the same rules (settle, plan, return, end); only what keeps it where it is differs (BedHandsOff).
 *
 * All waiting moves are judged together (CageMovePlan): a full cage counts as free when everyone in it is leaving in the same step,
 * so two prisoners who swapped cages both get through, and nobody is taken out for a place that stays taken. When a cage refuses one of
 * them after all, he goes back, and so does everyone who was seated in a cage that is needed for that (CageReturnPlan).
 *
 * Pure: no engine memory, no globals, no Windows; the offline suite drives it. C++03 (VS2010 v100).
 */
#pragma once

namespace cagemove {

const unsigned int kCageSettleMs = 1500;   /* prisoners hop between cages several times a second at first: the named cage and the copy's
                                              own both stand unchanged this long before a move */
const unsigned int kCageQuietMs = 30000;   /* a cage opened here holds its prisoner until nobody was seen at the lock or at him for this long */
const int kCagePutBackMax = 3;             /* put-backs for one named cage before the copy stays where it is until the name changes */

const int kCageStay     = 0;   /* nothing to do: not caged, no named cage found here, or already in it */
const int kCageWait     = 1;   /* a move is wanted, but the name has not settled or something else is acting on the copy */
const int kCageWaitRoom = 2;   /* a move is wanted, but the named cage stays full */
const int kCageGo       = 3;   /* moved in this step */

inline bool CageNamedSettled(unsigned int msUnchanged) { return msUnchanged >= kCageSettleMs; }

/* At the step, some time after the move was noted: handSeen - the copy's own cage hand was seen under the word standing now; handSame -
   it still is that hand; msUnchanged - how long word and hand have stood together. A word that went to another cage and back starts anew. */
inline bool CageStepSettled(bool handSeen, bool handSame, unsigned int msUnchanged) { return handSeen && handSame && CageNamedSettled(msUnchanged); }

/* The jobs that work on a cage's lock or free its prisoner (the engine's task types): pick a lock 76, unlock 78 / 80 / 140, release a
   prisoner 110; pick, cut or force shackles 201 / 185 / 186; cut or force a lock 285 / 286. Each names the prisoner himself or the
   building he is in: the shackle jobs turn a building into its first prisoner, the lock jobs a prisoner into his cage's lock. */
inline bool CageLockJob(int task)
{
    return task == 76 || task == 78 || task == 80 || task == 110 || task == 140 || task == 185 || task == 186 || task == 201 || task == 285 || task == 286;
}

/* the lock's own bytes say it was undone (its level plays no part: a cage of level 0 is not "opened" by locking it) */
inline bool CageLockUndone(bool locked, bool broken) { return !locked || broken; }

/* A read of the lock is an opening made here: wasUndone - what the read before it found for the same prisoner in the same cage (0 shut,
   1 undone, -1 no such read); undone - what it finds now; ours - the change is this game's, not a record laid on the cage. A changed
   level on a cage that already stood unlocked is no opening. */
inline bool CageOpenedNow(int wasUndone, bool undone, bool ours) { return wasUndone == 0 && undone && ours; }

/* how long ago `at` was; 0 when it lies after `now` (an opening noted while a step that began earlier still runs) */
inline unsigned int CageQuietFor(unsigned int now, unsigned int at) { return (int)(now - at) > 0 ? now - at : 0u; }

/* Who or what is acting on a copy that waits to be moved. */
struct CageActs
{
    bool carried, dead;
    bool guardArrest, guardAsk;     /* this game's guard caged him; that caging is asked of his own game */
    bool bailWaits, releaseHeld;    /* a bail or a release told to his own game, not answered yet */
    bool putInHeld, stepQueued;     /* a put-in is owed; another cage step for him is queued */
    bool leftOpenCage, shackleAsk;  /* he just left an open cage; his own game was asked to open shackles picked here */
    bool lockJob;                   /* a character of this game has a job on his cage's lock or on him now (CageLockJob) */
    bool openedHere;                /* his cage's lock was undone on this game while he sat in it, and is not shut again */
    bool sameNamed;                 /* his own game still names the cage it named at that opening */
    unsigned int quietMs;           /* since that opening, or since a lock job was last seen on him or his cage (CageQuietFor) */
    CageActs() : carried(false), dead(false), guardArrest(false), guardAsk(false), bailWaits(false), releaseHeld(false), putInHeld(false), stepQueued(false),
                 leftOpenCage(false), shackleAsk(false), lockJob(false), openedHere(false), sameNamed(false), quietMs(0) {}
};

/* True = he is not moved now. A cage opened here holds him in it until the lock is shut, he leaves it, his own game names another cage
   than at the opening (that word is newer than the rescue), or nobody was seen acting for kCageQuietMs: whoever opened it walked off or
   the freeing was refused, and the copy would else stay in the opened cage for good. A cage that merely stands unlocked (a town's) holds
   nobody. */
inline bool CageHandsOff(const CageActs& a)
{
    if (a.carried || a.dead || a.guardArrest || a.guardAsk || a.bailWaits || a.releaseHeld || a.putInHeld || a.stepQueued) return true;
    if (a.leftOpenCage || a.shackleAsk || a.lockJob) return true;
    return a.openedHere && a.sameNamed && a.quietMs < kCageQuietMs;
}

const int kBedWordAfterMs = 1500;   /* a word is taken as said after a bed change made here only when it came this much later: one that was
                                      on its way at that moment still tells of the time before */

/* Does his own game's bed word speak about the bed the copy lies in now? laidByWord: that word (or the one before it) put him there, or named
   that bed. Otherwise somebody on this game laid him there, and only a word that came wordAfterMs (kBedWordAfterMs or more) later counts. */
inline bool BedWordCounts(bool laidByWord, int wordAfterMs) { return laidByWord || wordAfterMs >= kBedWordAfterMs; }

/* May he be set on his owner's streamed spot? Only a fresh one that lies nearer the named bed than the one he is in: an older spot is still
   beside the old bed, and a copy held in a bed is not put right later. hasOld: he is in a bed that resolves here. A distance below 0 could
   not be read. */
inline bool BedSpotReady(bool fresh, bool hasOld, float toNamed, float toOld)
{
    if (!fresh || !(toNamed >= 0.0f)) return false;
    return !hasOld || (toOld >= 0.0f && toNamed < toOld);
}

/* True = a copy in a bed is not moved to another one now: someone carries him, he is dead, his body is limp (a limp body enters a bed only
   by the ordinary put-in's slower road), a rescuer here laid him in this bed and his own game has not answered yet, the word is older than
   the bed he lies in (BedWordCounts), or there is no spot to set him on (BedSpotReady). */
inline bool BedHandsOff(bool carried, bool dead, bool limp, bool askOpen, bool wordCounts, bool spotReady)
{
    return carried || dead || limp || askOpen || !wordCounts || !spotReady;
}

/* room: the engine's own free-place answer (1 free, 0 full, -1 unreadable); users: how many sit in the named cage; leaving: how many of
   them move out in this step. A full cage has room only when every user of it leaves. */
inline bool CageHasRoom(int room, int users, int leaving)
{
    if (room == 1) return true;
    return room == 0 && users > 0 && leaving >= users;
}

/* sameBuilding: the building the copy is in is the building the owner's word names (resolved objects). A copy that is caged with no
   cage in hand is in no building: sameBuilding false. */
inline int CageMoveDecide(bool caged, bool namedFound, bool sameBuilding, bool settled, bool handsOff, int room, int users, int leaving)
{
    if (!caged || !namedFound || sameBuilding) return kCageStay;
    if (!settled || handsOff) return kCageWait;
    return CageHasRoom(room, users, leaving) ? kCageGo : kCageWaitRoom;
}

const int kSeatKept = 0;   /* not taken out: he did not go, or the take-out failed */
const int kSeatIn   = 1;   /* the named cage took him */
const int kSeatOut  = 2;   /* taken out, and the named cage refused him */

struct CageMover
{
    const void* from;   /* the building the copy is in, 0 = none */
    const void* to;     /* the named building, 0 = not found here */
    bool caged, settled, handsOff;
    int room, users;    /* of `to` (CageHasRoom) */
    int out;            /* CageMovePlan's answer: kCage* */
    int seat;           /* what his seating gave: kSeat* */
    bool back;          /* CageReturnPlan's answer: he leaves the named cage (or never got in) and goes back to `from` */
    CageMover() : from(0), to(0), caged(false), settled(false), handsOff(false), room(-1), users(0), out(kCageStay), seat(kSeatKept), back(false) {}
};

inline int CageMoverDecide(const CageMover& m, int room, int users, int leaving)
{
    return CageMoveDecide(m.caged, m.to != 0, m.from != 0 && m.from == m.to, m.settled, m.handsOff, room, users, leaving);
}

/* Fills each mover's `out`; returns how many go. Everyone starts as going, then those whose place is not coming free are taken off the
   list until nothing changes (someone who stays keeps his own cage taken). One newcomer a cage and step: a second waits for the next. */
inline int CageMovePlan(CageMover* m, int n)
{
    for (int i = 0; i < n; ++i) m[i].out = CageMoverDecide(m[i], 1, 0, 0);
    for (int pass = 0; pass < 2; ++pass)
    {
        if (pass == 1)
            for (int i = 0; i < n; ++i)
                for (int j = 0; j < i && m[i].out == kCageGo; ++j)
                    if (m[j].out == kCageGo && m[j].to == m[i].to) m[i].out = kCageWaitRoom;
        bool changed = true;
        while (changed)
        {
            changed = false;
            for (int i = 0; i < n; ++i)
            {
                if (m[i].out != kCageGo) continue;
                int leaving = 0;
                for (int j = 0; j < n; ++j) if (m[j].out == kCageGo && m[j].from == m[i].to) ++leaving;
                const int d = CageMoverDecide(m[i], m[i].room, m[i].users, leaving);
                if (d != kCageGo) { m[i].out = d; changed = true; }
            }
        }
    }
    int go = 0;
    for (int i = 0; i < n; ++i) if (m[i].out == kCageGo) ++go;
    return go;
}

/* Once every seating was tried: who goes back. Each one refused does, and each one seated in the cage somebody going back came from,
   so every old cage is empty of newcomers again before its own prisoner returns to it. Fills each mover's `back`; returns how many. */
inline int CageReturnPlan(CageMover* m, int n)
{
    int back = 0;
    for (int i = 0; i < n; ++i) { m[i].back = m[i].seat == kSeatOut; if (m[i].back) ++back; }
    bool changed = back != 0;
    while (changed)
    {
        changed = false;
        for (int i = 0; i < n; ++i)
        {
            if (m[i].seat != kSeatIn || m[i].back) continue;
            for (int j = 0; j < n && !m[i].back; ++j)
                if (m[j].back && m[j].from != 0 && m[j].from == m[i].to) { m[i].back = true; ++back; changed = true; }
        }
    }
    return back;
}

const int kAtOut = 0, kAtNamed = 1, kAtOld = 2;   /* where he is when the step ends: in no cage, in the named one, in the one he came from */

const int kEndMoved    = 0;
const int kEndPutBack  = 1;   /* refused, and back in his old cage */
const int kEndReturned = 2;   /* was seated, and gave the place back to one who was refused */
const int kEndLoose    = 3;   /* in no cage: the ordinary put-in takes him from there */
const int kEndKept     = 4;   /* the take-out failed: where he was */

inline int CageMoveEnd(int seat, int at)
{
    if (seat == kSeatKept) return kEndKept;
    if (at == kAtNamed) return kEndMoved;
    if (at == kAtOld) return seat == kSeatIn ? kEndReturned : kEndPutBack;
    return kEndLoose;
}

/* counted against kCagePutBackMax: not for one moved, nor for one who only made way - his own named cage did not refuse him */
inline bool CageEndCounts(int end) { return end != kEndMoved && end != kEndReturned; }

}   /* namespace cagemove */

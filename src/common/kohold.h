/* src/common/kohold.h - T-540 fix D1: a knocked-out character's COPY stays down until its OWNER's game says it is up.
 *
 * The copy (this game's stand-in for a character another game drives) runs its own engine's medical tick. The tick counts the
 * wake clock (MedicalSystem +0xA0) down by the frame time and, at 0, the engine's collapse check (0x648890) stops keeping the
 * character unconscious; the get-up decision (Character 0x5CF620, threadedUpdatePeriodic) then stands the limp body, or plays
 * dead when 'safe to get up' (0x5C99C0) answers no. Both were the copy's own decisions (F1882 / F1883): it stood before its
 * owner, and while its owner played dead it stood again after every STATE.
 *
 *   HoldRaise         - before the engine's tick on a copy: while the owner's latest word says knocked out and the copy is in
 *                       a running knockout (clock > 0), the clock is raised so this tick's countdown leaves it above 0. It
 *                       never STARTS a knockout (clock <= 0 = nothing), so the knockdown guards stay the only road down.
 *   SafeToGetUpAnswer - the copy's 'safe to get up' answer: its owner playing dead (prone 3) = not safe (the copy plays
 *                       dead too); otherwise the engine's own answer.
 *   StarveRollAnswer  - what the starvation roll (0x643890) answers for a character: a copy never starts to collapse from hunger by
 *                       its own game's roll; while its owner says knocked out, the roll may keep it down.
 *
 * Pure decisions, no engine types: the plugin (medical.cpp) and the offline suite compile this same header. C++03.
 */
#ifndef SW_KOHOLD_H
#define SW_KOHOLD_H

namespace kohold {

const float kHoldFloor    = 0.1f;      /* the clock left after the tick while held: the copy wakes at most this long after the owner's awake word */
/* The one bound on a wake clock, in seconds: a day. The engine itself caps none: 0x643D40 starts from the game data's 'knockout time
   base' and adds up to 'knockout mult 1' (4 in Kenshi's own data) x 100 s for each full measure of damage on each body part, and for the
   blood lost, so a badly beaten character passes an hour. A day is far above any such sum and low enough that the engine's own
   countdown still works: a float this large still loses a frame's time (from 131072 s on, a frame of 7 ms rounds away). At or above it,
   infinite, negative or not a number = garbage. */
const float kClockMax     = 86400.0f;
const float kFrameTimeMax = 60.0f;     /* a frame time outside 0..60 s is not trusted: no raise */
const int   kPronePlayingDead = 3;     /* Character +0xE0 PLAYING_DEAD */

/* A wake clock that is running: the character is knocked out for that long. */
inline bool ClockRuns(float clock) { return clock > 0.0f && clock < kClockMax; }
/* A wake clock that may be written into a copy: a running one, or 0 = none. */
inline bool ClockWritable(float clock) { return clock >= 0.0f && clock < kClockMax; }

/* true = write *raiseTo into the copy's wake clock before the engine's tick. isCopy: a replicated character this game does
   not drive (checked by the caller first). */
inline bool HoldRaise(bool isCopy, bool ownerSaysKo, bool dead, float clock, float frameTime, float* raiseTo)
{
    if (!isCopy || !ownerSaysKo || dead) return false;
    if (!ClockRuns(clock)) return false;                                        /* not in a running knockout: never start one */
    if (!(frameTime >= 0.0f) || !(frameTime <= kFrameTimeMax)) return false;   /* NaN / absurd frame time: leave the engine alone */
    const float need = frameTime + kHoldFloor;
    if (clock >= need) return false;                                            /* this tick leaves it above the floor anyway */
    if (raiseTo != 0) *raiseTo = need;
    return true;
}

/* The answer 'safe to get up' gives for this character. ownerProne: the owner's latest STATE prone (0 = none heard). */
inline bool SafeToGetUpAnswer(bool isCopy, bool engineSafe, int ownerProne)
{
    if (!isCopy) return engineSafe;
    if (ownerProne == kPronePlayingDead) return false;
    return engineSafe;
}

/* The answer the starvation roll gives for this character: true = it collapses from hunger now. ownerGone: a copy whose owner's
   game is gone, left to this game's engine. rebuildInFlight: the copy's body is being rebuilt, no knockout may reach it now. */
inline bool StarveRollAnswer(bool isCopy, bool engineYes, bool ownerGone, bool rebuildInFlight, bool ownerSaysKo)
{
    if (!engineYes) return false;
    if (!isCopy || ownerGone) return true;
    return ownerSaysKo && !rebuildInFlight;
}

}   /* namespace kohold */

#endif

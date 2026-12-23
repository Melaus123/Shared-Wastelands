/* src/common/medrebase.h - T-1569 (F2423, design D3): THE JOIN CLOCK JUMP MOVES THE MEDICAL FED-CHECK STAMP AS A LOAD DOES.
 * The pure decision only: no engine memory, no Windows, no globals. The plugin (medical.cpp, the detour of the medical
 * update 0x64CFE0) and the offline suite (coop-test) compile the same functions. C++03 (VS2010 v100).
 *
 * WHAT THE GAME DOES. MedicalSystem keeps a 'last fed-check' stamp at +0x68 (a double, in-game hours, a copy of the clock's
 * `now` at clock+0xA0). Its periodic update 0x64CFE0 (1.0.68 0x64DA70; MedicalSystem vtable slot +0x10) lowers hunger by
 * (now - stamp) x the rate with no cap, then sets the stamp to now. The stamp is never saved: MedicalSystem::init 0x64D980
 * sets it to now at every creation and every load, so a load never bills the time a character was away.
 *
 * WHAT THE MOD DOES WITH IT. The join jump (store.cpp ClockJoinJumpIfOwed) writes the clock directly, after this game's
 * characters exist, so their stamps are on the far side of the jump. The jump publishes its 'before' and 'after' clock
 * values (state kWriting just before the write, kLanded just after); the detour of 0x64CFE0 then sets a stale stamp to now,
 * as init does, for every character in this game - copies of other games' characters included: the stamp is this game's
 * own bookkeeping (never sent, never saved), and a copy's update would otherwise bill the gap before its owner's hunger is
 * put back (that happens in 0x651570, after 0x64CFE0's own hunger tests have acted).
 *
 * A STALE STAMP is one set on the old side of the jump:
 *   forward jump (after > before): stamp below the midpoint of before and after - every stamp set after the jump is at
 *     or above `after`, every stamp set before it at or below `before` plus the few microseconds of the write;
 *   backward jump (after < before): stamp ahead of the clock's now - the engine never stamps ahead of its own clock.
 * The stamp itself records that the re-base was done (it becomes now), so each character is re-based once.
 *
 * THE UPDATE THAT STRADDLES THE WRITE. The detour decides before the engine's update reads the clock. When the jump lands
 * in between (the state was not yet kLanded when the detour looked), the engine bills the whole gap in that one update.
 * Crossed() spots it afterwards: the stamp went from the old side of the midpoint (before the update) to the new side
 * (the engine's own restamp at its end). The plugin then puts hunger and stomach back to their values before that update.
 * It never writes MedicalSystem +0x163 - the blood-loss shock latch (0x648890 / 0x651570), a real blood state (T3330).
 * The stamp the engine wrote is already on the new side.
 */
#ifndef COOP_COMMON_MEDREBASE_H
#define COOP_COMMON_MEDREBASE_H

namespace medrebase {

/* The jump's published state. */
const int kOff = 0;       /* no join jump in this world, or the write failed */
const int kWriting = 1;   /* the clock write is about to happen or happening */
const int kLanded = 2;    /* the clock has been written; it stays so until the world goes */

/* What the detour does with one character before the engine's update. */
const int kNone = 0;
const int kRebase = 1;    /* set the stamp to now */

/* A copy is a replicated character (uid != 0) that another game runs; it is re-based like any other and counted apart.
   uid 0 (a character never replicated) and this game's own uids are this game's. */
inline int IsCopy(unsigned int uid, int mine) { return (uid != 0 && !mine) ? 1 : 0; }

/* 1 when the stamp was set on the old side of a landed jump. Off / writing, no jump (before == after) or values that
   are not numbers: 0. */
inline int Stale(int state, double before, double after, double stamp, double now)
{
    if (state != kLanded) return 0;
    if (!(before == before) || !(after == after) || !(stamp == stamp) || !(now == now)) return 0;
    if (after > before) return (stamp < before + (after - before) * 0.5) ? 1 : 0;
    if (after < before) return (stamp > now) ? 1 : 0;
    return 0;
}

/* The detour's act for one character before the engine's update; *newStamp = now on kRebase (not written otherwise). */
inline int PreAct(int state, double before, double after, double stamp, double now, double* newStamp)
{
    if (!Stale(state, before, after, stamp, now)) return kNone;
    if (newStamp) *newStamp = now;
    return kRebase;
}

/* 1 when an update the detour let through without a re-base billed across the jump: the jump is published (writing or
   landed, read after the update) and the stamp went from the old side of the midpoint to the new side during it. */
inline int Crossed(int state, double before, double after, double stampBefore, double stampAfter)
{
    if (state == kOff) return 0;
    if (!(before == before) || !(after == after) || !(stampBefore == stampBefore) || !(stampAfter == stampAfter)) return 0;
    const double mid = before + (after - before) * 0.5;
    if (after > before) return (stampBefore < mid && stampAfter >= mid) ? 1 : 0;
    if (after < before) return (stampBefore > mid && stampAfter <= mid) ? 1 : 0;
    return 0;
}

}   /* namespace medrebase */

#endif

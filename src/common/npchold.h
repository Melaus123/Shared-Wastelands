/* src/common/npchold.h - T-1552 (TEST-ONLY lever `platoonnudge hold <x> <z> name <Name>` / `platoonnudge hold off`): ONE NON-PLAYER
 * CHARACTER THIS GAME DRIVES IS KEPT ON A SPOT, SO ITS OWN AI (A SQUAD LEADER'S PATROL) CANNOT WALK IT AWAY.
 *
 * Why (T3388, Confirmed): a roaming squad's leader ignores the engine's Move order - `moveorder .. name SWa` answered ok=1 and the
 * leader's goal read 'Patrolling' again 10 s later, walking about 15 units a second wherever its patrol went - so a run could not stand
 * a squad across an area line on purpose. The lever first gives the character the engine's own 'Holding position' order (task 30) at
 * the spot; because an AI goal can replace that order, the store's per-frame tick (PlatoonNudgeTick) also looks at each held character
 * twice a second and puts it back on its spot (the engine's own Character::teleport) when it stands farther than kHoldNear from it,
 * at most kHoldReplaceCap times per hold. When the held character is its squad's leader, the squad's own stored spot is kept on the
 * hold spot too (the spot every game decides the squad by). A hold ends on `platoonnudge hold off`, at the world teardown, when the
 * character is gone or no longer driven here, or when its cap is spent.
 *
 * Pure: nothing here reads engine memory, a global or the clock; the offline suite drives it directly.
 */
#pragma once

namespace coopnpchold {

const int kHoldMax = 8;                  /* characters held at once */
const float kHoldNear = 150.0f;          /* within this of its spot a held character is left where it stands */
const unsigned kHoldLookMs = 500u;       /* the tick looks at the held characters at most this often */
const int kHoldReplaceCap = 600;         /* re-placings per hold; one more ends the hold */
const int kHoldOrderTask = 30;           /* the engine's 'Holding position' task (.modding/03-systems/taskdata-table.md) */

/* the per-frame tick: 1 = look now (some hold is on and kHoldLookMs passed since the last look; the clock may wrap) */
inline int LookDue(int anyOn, unsigned nowMs, unsigned lastMs)
{
    return (anyOn != 0 && (unsigned)(nowMs - lastMs) >= kHoldLookMs) ? 1 : 0;
}

enum { kActKeep = 0, kActReplace = 1, kActEnd = 2 };
/* one look at one held character: found = this game has the character, mine = this game drives it, readable = its position read;
   dx, dz = its offset from the spot; replaced = re-placings so far. Gone, not driven here or unreadable -> end; near the spot -> keep;
   away from it -> put back, unless the cap is spent -> end. */
inline int LookAct(int found, int mine, int readable, float dx, float dz, int replaced)
{
    if (found == 0 || mine == 0 || readable == 0) return kActEnd;
    if (dx * dx + dz * dz <= kHoldNear * kHoldNear) return kActKeep;
    return replaced < kHoldReplaceCap ? kActReplace : kActEnd;
}

/* the arming's row: the row already holding uid (it is aimed again), else the first free row (uid 0), else -1 (refused: all full).
   uid 0 is never held (-1). */
inline int ArmRow(const unsigned* uids, int n, unsigned uid)
{
    if (uid == 0u || uids == 0) return -1;
    for (int i = 0; i < n; ++i) if (uids[i] == uid) return i;
    for (int i = 0; i < n; ++i) if (uids[i] == 0u) return i;
    return -1;
}

/* the squad's stored spot follows the hold only for the squad's leader (the spot the squad is decided by) */
inline int KeepSquadSpot(int isLeader, int squadRead) { return (isLeader != 0 && squadRead != 0) ? 1 : 0; }

}   /* namespace coopnpchold */

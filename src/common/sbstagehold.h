/* src/common/sbstagehold.h - T-1575 TEST-ONLY lever `sbstage sweephold gone | after <s>`: when the build hold lets go.
 *
 * ONE RULE, the one twinsquad.h keeps: nothing in here reads engine memory, reads a global or calls the operating system,
 * and it includes only <string>.  A pure function of its arguments, so the offline suite drives every branch.
 *
 * WHY.  T3400 (runs/T3400.md): `sweephold gone` lets go at the next PLAYER_GONE, and the take-over that PLAYER_GONE starts
 * decided the copy squad 0.45 s later - before the other squad's write listing the taken person was sent (17 s later), so the
 * build read "build only" and the write-ahead cut wait was not reached.  `sweephold after <s>` keeps the hold on for s seconds
 * AFTER the next PLAYER_GONE: the first PLAYER_GONE starts the timer (a later one does not restart it); the hold then lets go
 * as `gone` does.  The 180 s cap still counts from the arm and comes first; the world's teardown ends either form (store.cpp).
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for, no lambdas.
 */
#ifndef SBSTAGEHOLD_H_INCLUDED
#define SBSTAGEHOLD_H_INCLUDED

#include <string>

namespace sbshold {

const int kAfterMaxS = 120;              /* sweephold after 1..120 s */
const unsigned int kCapMs = 180000u;     /* the hold's cap, counted from the arm */

/* at a PLAYER_GONE */
const int kGoneNothing = 0;      /* the hold is off */
const int kGoneRelease = 1;      /* `gone`: let go now */
const int kGoneStartTimer = 2;   /* `after`: the first PLAYER_GONE - start the s-second timer */
const int kGoneTimerRuns = 3;    /* `after`: the timer runs already - not restarted */

/* at a tick */
const int kTickKeep = 0;
const int kTickCap = 1;          /* the 180 s cap from the arm */
const int kTickAfter = 2;        /* s seconds after the PLAYER_GONE that started the timer */

/* the words after `sbstage sweephold`: "gone" -> *afterS = 0; "after <1..120>" -> *afterS = s; true. Anything else false (*afterS
   untouched). w1 / w2 / w3 are the first three words; w3 must be empty. */
inline bool ParseSweepHold(const std::string& w1, const std::string& w2, const std::string& w3, int* afterS)
{
    if (afterS == 0 || !w3.empty()) return false;
    if (w1 == "gone") { if (!w2.empty()) return false; *afterS = 0; return true; }
    if (w1 != "after" || w2.empty() || w2.size() > 3) return false;
    int v = 0;
    for (size_t i = 0; i < w2.size(); ++i) { if (w2[i] < '0' || w2[i] > '9') return false; v = v * 10 + (w2[i] - '0'); }
    if (v < 1 || v > kAfterMaxS) return false;
    *afterS = v;
    return true;
}

/* on: the hold is on; afterS: 0 = `gone`, else `after <s>`; timerOn: a PLAYER_GONE started the timer already */
inline int AtPlayerGone(int on, int afterS, int timerOn)
{
    if (on == 0) return kGoneNothing;
    if (afterS <= 0) return kGoneRelease;
    return timerOn != 0 ? kGoneTimerRuns : kGoneStartTimer;
}

/* sinceArmMs: since the arm; sinceGoneMs: since the PLAYER_GONE that started the timer (read only when timerOn). The cap first. */
inline int AtTick(int on, unsigned int sinceArmMs, int afterS, int timerOn, unsigned int sinceGoneMs)
{
    if (on == 0) return kTickKeep;
    if (sinceArmMs >= kCapMs) return kTickCap;
    if (afterS > 0 && timerOn != 0 && sinceGoneMs >= (unsigned int)afterS * 1000u) return kTickAfter;
    return kTickKeep;
}

} // namespace sbshold

#endif

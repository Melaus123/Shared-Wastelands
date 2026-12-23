#pragma once
/* T-1576 (F2445) - WHY A GAME'S AREA REPORT NEVER REACHED THE WORLD SERVER, NAMED IN THE RELEASE LOG. Log only: nothing here changes
 * what any game or the world server does. Three places write a line, each once and then once a minute while it holds (60 s gap):
 *   - the joining game (zones.cpp ZonesTick): with a session role and the world running, its once-a-second report stopped at a gate
 *     - no area manager, no watched character and no last known spot, or StoreSendAreas refused (link down, a bad count, the
 *     TEST-ONLY reportpause, the send failed) - for 30 s without a break (the world server's own 30 s), counted from the first
 *     stopped tick (a load's stop is normal and says nothing: 2 s in T3623, 10.7 s on the host in T3628). The watched-character
 *     pick's refusal counts go on the line. "Goes again" follows only a stop that wrote a line.
 *   - the world server (store_main.cpp): a slot 30 s in the world with no area report taken, and again when it leaves the world.
 *   - the host (worldsync.cpp AnnouncePass): one of its own characters is not announced because no other game's report lists its
 *     area, while the roster has shown another slot in the world for 30 s or more (the world server's own rule; the roster carries
 *     no in-world time, so counted from when this game first saw the slot there) and that slot has no row in the world server's
 *     player-area table (T3623: a slot that has just entered has not reported yet).
 * Pure: no engine, no Windows, no logging - walked by the offline suite (t1576_areawatch). */
#include <map>
#include <string>
#include <vector>

namespace areawatch {

const unsigned long kRepeatMs = 60000;      /* once, then once a minute while it holds */
const unsigned long kJoinerStopMs = 30000;      /* the joiner writes only after a stop of 30 s without a break (T3628) */
const unsigned long kHostSlotInWorldMs = 30000; /* the host names a slot only after 30 s seen in the world (as the world server) */
const double kServerSilentSec = 30.0;       /* the world server's line: 30 s in the world with no area report taken */

/* the joiner's gates, in the order the tick meets them */
enum Gate { kGateNone = 0, kGateNoZoneManager = 1, kGateNoPlayer = 2, kGateLinkDown = 3, kGateBadCount = 4, kGateReportPause = 5, kGateSendFailed = 6 };

inline const char* GateText(int g)
{
    switch (g)
    {
    case kGateNoZoneManager: return "no area manager (zones.cpp ZonesTick: the tick stops before any report)";
    case kGateNoPlayer:      return "no watched character and no last known spot (zones.cpp ZonesTick: the tick stops before any report)";
    case kGateLinkDown:      return "the world-server link is down (StoreSendAreas refused)";
    case kGateBadCount:      return "the area count is out of range (StoreSendAreas refused)";
    case kGateReportPause:   return "the TEST-ONLY reportpause holds every report (StoreSendAreas refused)";
    case kGateSendFailed:    return "the link refused the send (StoreSendAreas)";
    default:                 return "none";
    }
}

/* once, then once every gapMs while the condition holds; `*said` 0 = not yet written. Call only while the condition holds; Reset when
   it ends, so the next spell writes at once. GetTickCount wrap is harmless (unsigned subtraction). */
inline bool OnceThenEvery(int* said, unsigned long* lastMs, unsigned long nowMs, unsigned long gapMs)
{
    if (*said == 0 || nowMs - *lastMs >= gapMs) { *said = 1; *lastMs = nowMs; return true; }
    return false;
}
inline void Reset(int* said, unsigned long* lastMs) { *said = 0; *lastMs = 0; }

/* the joiner's line, one once-a-second tick at a time. A stopped tick (gate != kGateNone) counts only with a session role and the
   world running; any other tick of that kind (no role, a load) breaks the stop, and the next stopped tick starts it again. The first
   line once the stop has lasted kJoinerStopMs (30 s), then at most once every kRepeatMs (across stops, as before); "goes again" only when a
   report goes after a stop that wrote a line. */
enum JoinerSay { kJoinerQuiet = 0, kJoinerSayStop = 1, kJoinerSayAgain = 2 };
struct JoinerWatch
{
    int stopOn, said, logged; unsigned long stopFromMs, lastMs;
    JoinerWatch() : stopOn(0), said(0), logged(0), stopFromMs(0), lastMs(0) {}
};
inline int JoinerStep(JoinerWatch* w, int sessionRole, int worldRunning, int gate, unsigned long nowMs)
{
    if (gate == kGateNone) { const int again = w->logged != 0 ? kJoinerSayAgain : kJoinerQuiet; w->stopOn = 0; w->logged = 0; return again; }
    if (sessionRole == 0 || worldRunning == 0) { w->stopOn = 0; return kJoinerQuiet; }
    if (w->stopOn == 0) { w->stopOn = 1; w->stopFromMs = nowMs; }
    if (nowMs - w->stopFromMs < kJoinerStopMs) return kJoinerQuiet;
    if (!OnceThenEvery(&w->said, &w->lastMs, nowMs, kRepeatMs)) return kJoinerQuiet;
    w->logged = 1;
    return kJoinerSayStop;
}

/* the watched-character pick's refusals in words, from its counters (ai_spike.cpp PickCounts: updates, roleSingle, writesBlocked,
   notPlayer, busy) and whether a character is held */
inline std::string PickWhyText(int held, long long updates, long long roleSingle, long long writesBlocked, long long notPlayer, long long busy,
                               long long deadPassed, long long notLive)
{
    if (held != 0) return "a character is held (unreadable)";
    if (updates == 0) return "no update (the pick never ran: no character update came with nothing held)";
    std::string s;
    if (roleSingle > 0)    s += std::string(s.empty() ? "" : ", ") + "role single";
    if (writesBlocked > 0) s += std::string(s.empty() ? "" : ", ") + "writes blocked";
    if (notPlayer > 0)     s += std::string(s.empty() ? "" : ", ") + "not a player";
    if (busy > 0)          s += std::string(s.empty() ? "" : ", ") + "busy";
    if (deadPassed > 0)    s += std::string(s.empty() ? "" : ", ") + "dead, a living one is awaited";
    if (notLive > 0)       s += std::string(s.empty() ? "" : ", ") + "destroyed";
    return s.empty() ? std::string("no refusal counted") : s;
}

/* the world server: write the 30 s line for this slot now? (once per spell in the world - `said` set by the caller) */
inline int ServerSilentDue(double inWorldSec, long long taken, int said)
{
    return (inWorldSec >= kServerSilentSec && taken == 0 && said == 0) ? 1 : 0;
}

/* the host: is `slot` one its own characters are held back from? in the world on the roster for kHostSlotInWorldMs or more (seenMs:
   since this game first saw it there), not this game, no player-area row */
inline int HostHeldBackFrom(int rosterInWorld, int slot, int mySlot, int hasPlayerRow, unsigned long seenMs)
{
    return (rosterInWorld == 1 && slot >= 0 && slot != mySlot && hasPlayerRow == 0 && seenMs >= kHostSlotInWorldMs) ? 1 : 0;
}

/* the host's clock per slot: when this game first saw it IN_WORLD on the roster. A slot not in `inWorld` (left, or no roster on the
   link) is forgotten, so its next spell in the world counts from its own start. */
inline void HostSeenUpdate(std::map<int, unsigned long>* seen, const std::vector<int>& inWorld, unsigned long nowMs)
{
    for (std::map<int, unsigned long>::iterator it = seen->begin(); it != seen->end(); )
    {
        int still = 0;
        for (size_t i = 0; i < inWorld.size(); ++i) if (inWorld[i] == it->first) { still = 1; break; }
        if (still) ++it; else seen->erase(it++);
    }
    for (size_t i = 0; i < inWorld.size(); ++i) if (seen->find(inWorld[i]) == seen->end()) (*seen)[inWorld[i]] = nowMs;
}

}   // namespace areawatch

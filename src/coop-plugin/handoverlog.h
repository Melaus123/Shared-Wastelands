/* src/coop-plugin/handoverlog.h - the game's [HANDOVER] lines (the text and the cap are ../common/handoverline.h).
 *
 * Include it after <windows.h>. Any thread may write a line: the per-road count is one interlocked step, and DebugLog takes its
 * own lock. The counts live in one function-local array, shared by every file that includes this header.
 */
#ifndef SW_HANDOVERLOG_H
#define SW_HANDOVERLOG_H

#include <string>
#include "../common/handoverline.h"
#include "coop_log.h"

namespace handover {

/* the lines asked for per road since this game started (written ones and those past the cap) */
inline volatile LONG64* GameAttempts() { static volatile LONG64 s_attempts[kRoads]; return s_attempts; }
/* GetTickCount64, looked up at run time: this build's Windows target does not declare it, and its count is the machine's own, so the
   games' and the world server's lines on one machine line up. GetTickCount only where it is missing. */
inline unsigned long long NowMs()
{
    typedef unsigned long long (WINAPI* TickFn)(void);
    static TickFn s_fn = 0; static volatile LONG s_looked = 0;
    if (s_looked == 0) { s_fn = (TickFn)::GetProcAddress(::GetModuleHandleA("kernel32.dll"), "GetTickCount64"); ::InterlockedExchange(&s_looked, 1); }
    return s_fn != 0 ? s_fn() : (unsigned long long)::GetTickCount();
}
/* one [HANDOVER] line: inCharge is what this game believes right after the change (a slot, kSlotNone, kSlotMe or kSlotOther) */
inline void GameSay(int road, const std::string& key, int mySlot, int inCharge, const std::string& why, unsigned long long gen, const std::string& tail = std::string())
{
    if (road < 0 || road >= kRoads) return;
    const int d = CapDecide((long long)::InterlockedIncrement64(&GameAttempts()[road]));
    if (d == kCapWrite) DebugLog(GameLine(road, key, mySlot, inCharge, why, gen, NowMs(), tail));
    else if (d == kCapSayCap) DebugLog(CapLine(road, 0));
}
/* the REPORT line's handover[...] token */
inline std::string GameReportToken()
{
    long long a[kRoads];
    for (int r = 0; r < kRoads; ++r) a[r] = (long long)GameAttempts()[r];
    return ReportToken(a);
}

}   /* namespace handover */

#endif

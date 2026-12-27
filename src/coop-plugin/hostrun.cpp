/* hostrun.cpp - after a reconnect, this game's own log says why the host's side was silent: the host's game was started again, it
 * stood still, or it ran on and only the connection was lost. Log lines only.
 *
 * Every game measures its own frames, whatever links it has. A hosting game (it hosts on this PC, as the Steam bridge asks) sends its
 * numbers to its world server at every WELCOME and in the frame that ends a stand-still. Every other game writes one [RECONNECT] line
 * for each WELCOME, never held back by a limit. The decisions, the message and the text are src/common/hostrun.h.
 */
#include <windows.h>
#include <string>
#include <vector>
#include "coop_log.h"
#include "config.h"
#include "store.h"
#include "handoverlog.h"   /* handover::NowMs, a 64-bit millisecond count */
#include "../common/relaybridge.h"
#include "../common/hostrun.h"
#include "hostrun.h"

namespace coop {
namespace {

hostrun::Meter g_frames;
hostrun::Book  g_book;
bool g_tellOwed = false;   /* a stand-still ended with no welcomed link: the next WELCOME tells it */

/* how long this process has run already (its own computer's clock against its own start), 0 when Windows does not say */
unsigned long long ProcessMs()
{
    FILETIME made, gone, kernel, user, now;
    if (!::GetProcessTimes(::GetCurrentProcess(), &made, &gone, &kernel, &user)) return 0;
    ::GetSystemTimeAsFileTime(&now);
    const unsigned long long a = ((unsigned long long)made.dwHighDateTime << 32) | made.dwLowDateTime;
    const unsigned long long b = ((unsigned long long)now.dwHighDateTime << 32) | now.dwLowDateTime;
    return b > a ? (b - a) / 10000ull : 0;
}
void MeterStart()
{
    if (g_frames.Started()) return;
    LARGE_INTEGER c; c.QuadPart = 0; ::QueryPerformanceCounter(&c);
    FILETIME ft; ::GetSystemTimeAsFileTime(&ft);
    g_frames.Start(hostrun::StartId((unsigned long long)c.QuadPart, ((unsigned long long)ft.dwHighDateTime << 32) | ft.dwLowDateTime, ::GetCurrentProcessId()),
                   handover::NowMs(), ProcessMs());
}
bool Hosting() { return ConfigRole() == kRoleHost && relaybridge::IsLoopbackHost(ConfigStoreAddr()); }
void Tell()
{
    std::vector<char> b;
    g_tellOwed = !(hostrun::UpEncode(g_frames.Say(handover::NowMs()), &b) && StoreSendHostRun(b));
}
void Say(const std::string& line) { if (!line.empty()) DebugLog(line); }

}   /* namespace */

void HostRunFrame()
{
    MeterStart();
    const unsigned long long now = handover::NowMs();
    if (g_frames.Tick(now)) g_tellOwed = true;
    if (Hosting()) { if (g_tellOwed) Tell(); }
    else Say(g_book.Tick(now));
}

void HostRunPolled(bool up, bool heard, unsigned int packetSilenceMs) { g_book.Polled(handover::NowMs(), up, heard, packetSilenceMs); }

void HostRunLost(bool welcomed, bool byThisGame)
{
    if (Hosting()) return;
    Say(g_book.Lost(handover::NowMs(), welcomed, byThisGame));
}

void HostRunWelcomed(const std::string& where)
{
    MeterStart();
    if (Hosting()) Tell();
    else g_book.Welcomed(handover::NowMs(), where);
}

void HostRunArrived(const std::vector<char>& payload)
{
    if (Hosting()) return;
    Say(g_book.Arrived(handover::NowMs(), payload.empty() ? 0 : &payload[0], payload.size()));
}

#ifdef SW_DEV_BUILD
static long g_stallS = 0;
std::string HostRunStallAsk(long seconds)
{
    g_stallS = 0;
    if (hostrun::GameStallSeconds(seconds) < 0) return "error gamestall: usage gamestall <seconds 1-90>";
    g_stallS = seconds;
    return "ok gamestall: this game's main thread stands still for " + hostrun::Sec((unsigned int)seconds * 1000u) + " now";
}
void HostRunStallNow()
{
    if (g_stallS <= 0) return;
    const long s = g_stallS;
    g_stallS = 0;
    DebugLog("[RECONNECT] TEST gamestall: this game's main thread stands still for " + hostrun::Sec((unsigned int)s * 1000u) + " from now");
    ::Sleep((DWORD)s * 1000);
    DebugLog("[RECONNECT] TEST gamestall: over, this game runs again");
}
#endif

}   /* namespace coop */

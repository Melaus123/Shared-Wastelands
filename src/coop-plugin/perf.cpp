/* Owner 2041 (2026-12-04) - THE FRAME-COST METER's plugin side (perf.h). One QueryPerformanceCounter read per call; the window,
   the histogram and the summaries are fixed arrays (src/common/perfmeter.h) - nothing is allocated per frame. Once a minute the
   line is built and written with the plain DebugLog (release and test builds alike). MAIN THREAD only. */
#include "perf.h"
#include "coop_log.h"
#include <Windows.h>
#include <sstream>

namespace {
swperf::Meter g_perf;
std::string g_perfLast;   /* the latest [PERF] REPORT line, for report.txt */

long long PerfNow()
{
    LARGE_INTEGER t;
    ::QueryPerformanceCounter(&t);
    return t.QuadPart;
}
}

namespace coop {

void PerfFrameStart()
{
    if (g_perf.Freq() == 0)
    {
        LARGE_INTEGER f;
        if (!::QueryPerformanceFrequency(&f) || f.QuadPart <= 0) return;
        g_perf.SetFreq(f.QuadPart);
    }
    const long long now = PerfNow();
    g_perf.FrameStart(now);
    if (!g_perf.LineDue(now)) return;
    g_perfLast = swperf::Line(g_perf.Current(), g_perf.Freq(), g_perf.WindowTicks(now));
    g_perf.CloseWindow(now);
    DebugLog(g_perfLast);
}

void PerfLap(int part)
{
    if (!g_perf.InFrame()) return;   /* the title screen's pump: no clock read */
    g_perf.Lap(part, PerfNow());
}

void PerfFrameEnd(int lastPart)
{
    if (!g_perf.InFrame()) return;
    g_perf.FrameEnd(PerfNow(), lastPart);
}

std::string PerfReportText()
{
    return "Frame time (the [PERF] meter, its latest 60 s line): "
           + (g_perfLast.empty() ? std::string("none yet (the first is written after 60 s in a world)") : g_perfLast) + "\r\n"
           + swperf::TenMinuteText(g_perf) + "\r\n";
}

#ifdef SW_DEV_BUILD
/* TEST-ONLY lever `slowframes <ms per frame 20-500> <seconds 1-600>` (DEV build), `slowframes 0` ends it: this game's frames last at
   least that long, as on a slower computer. The main thread waits at the top of the in-world frame, before anything of the engine's
   or the mod's runs in it, for what is left of the time since the last top. It ends by itself; the closing line gives the frames
   really drawn. */
namespace {
int       g_slowMs = 0;                                                  /* 0 = off */
long long g_slowFrom = 0, g_slowEnd = 0, g_slowTop = 0, g_slowFrames = 0;   /* in counter ticks; the frames since the start */

long long PerfFreq()
{
    LARGE_INTEGER f;
    return (::QueryPerformanceFrequency(&f) && f.QuadPart > 0) ? f.QuadPart : 0;
}

void PerfSlowClose(long long now, long long freq)
{
    const double secs = (double)(now - g_slowFrom) / (double)freq;
    std::ostringstream o;
    o << "[PERF] slowframes ended: " << g_slowFrames << " frames in " << secs << " s, fps=" << (secs > 0.0 ? (double)g_slowFrames / secs : 0.0);
    g_slowMs = 0;
    DebugLog(o.str());
}
}

std::string PerfSlowFramesCommand(long ms, long secs)
{
    const long long freq = PerfFreq(), now = PerfNow();
    if (freq == 0) return "error slowframes: this computer has no frame clock";
    if (ms == 0)
    {
        if (g_slowMs == 0) return "ok slowframes was off";
        PerfSlowClose(now, freq);
        return "ok slowframes off";
    }
    if (ms < 20 || ms > 500 || secs < 1 || secs > 600) return "error slowframes: usage slowframes <ms per frame 20-500> <seconds 1-600> | slowframes 0";
    g_slowMs = (int)ms; g_slowFrom = now; g_slowEnd = now + freq * secs; g_slowTop = now; g_slowFrames = 0;
    std::ostringstream o;
    o << "slowframes: every frame lasts at least " << ms << " ms for " << secs << " s";
    DebugLog("[PERF] " + o.str());
    return "ok " + o.str();
}

void PerfSlowFramesTick()
{
    if (g_slowMs == 0) return;
    const long long freq = PerfFreq(), now = PerfNow();
    if (freq == 0) { g_slowMs = 0; return; }
    if (now >= g_slowEnd) { PerfSlowClose(now, freq); return; }
    const long long due = g_slowTop + freq * g_slowMs / 1000;
    if (now < due) ::Sleep((DWORD)((due - now) * 1000 / freq));   /* at most g_slowMs: the last top is never in the future */
    g_slowTop = PerfNow();
    ++g_slowFrames;
}
#endif

}

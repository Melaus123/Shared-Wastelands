/* Owner 2041 (2026-12-04) - THE FRAME-COST METER's plugin side (perf.h). One QueryPerformanceCounter read per call; the window,
   the histogram and the summaries are fixed arrays (src/common/perfmeter.h) - nothing is allocated per frame. Once a minute the
   line is built and written with the plain DebugLog (release and test builds alike). MAIN THREAD only. */
#include "perf.h"
#include "coop_log.h"
#include <Windows.h>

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

}

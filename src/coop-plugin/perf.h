#pragma once
/* Owner 2041 (2026-12-04) - THE FRAME-COST METER (src/common/perfmeter.h is the arithmetic): the game's frame rate and the mod's
   own main-thread time per frame by part, one [PERF] REPORT line a minute in the log, the latest line and a 10-minute summary in
   the bug report's report.txt. Log only - no game state is read or changed. MAIN THREAD only (no lock). */
#include <string>
#include "../common/perfmeter.h"

namespace coop {
void PerfFrameStart();               /* top of the in-world frame hook: the frame interval; writes the [PERF] line once a minute */
void PerfLap(int part);              /* the time since the last lap goes to `part` (swperf::Part); dropped outside a frame */
void PerfFrameEnd(int lastPart);     /* the last lap of the frame, then the frame's part times are folded in */
std::string PerfReportText();        /* report.txt's lines: the latest [PERF] line and the 10-minute summary (CRLF-ended) */
#ifdef SW_DEV_BUILD
std::string PerfSlowFramesCommand(long ms, long secs);   /* TEST-ONLY `slowframes <ms per frame> <seconds>`: the command's answer */
void PerfSlowFramesTick();                               /* TEST-ONLY: the wait at the top of a frame while the lever is on */
#endif
}

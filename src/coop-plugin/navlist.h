#pragma once
#include <stddef.h>   /* size_t */
/* navlist.h - T-1480 (owner 1892 c): the [NAVLIST] release log lines (navlist.cpp). LOG ONLY: every hook calls the engine's
   function unchanged and changes nothing. They name which engine road empties or frees a walking-map piece that is still on
   the walking-map manager's waiting list (+0x270, the background add loop 0x3AE350 then reads it - 05-findings F2049 / F2051),
   and who asked for the jobs (the mod, the game, another module). ONE HOOK CHANGES WHAT THE ENGINE DOES: the filer's entry check
   (common/navrefile.h, 05-findings F2580) - a piece that reaches the filer still holding a map is emptied first. */

namespace coop {
/* Once, at plugin start before any world (coop.cpp, after InstallBuild): the six hooks (rows NavPieceEmpty, NavResultFile,
   NavJobRemoveBuilding, NavJobUnloadArea, NavInteriorJobMake - all optional:navlist - and WalkMapDeferInterior); one
   [NAVLIST] line says which took. */
void InstallNavList();
/* MAIN THREAD, every tick (build.cpp BdWalkMapHeldTick): writes the [NAVLIST] asks line of each building whose 5 s window
   closed with 2+ asks or 2+ jobs. */
void NavListTick();
/* MAIN THREAD (build.cpp BdWalkMapHostNote): the asks THIS MOD made for building b in its current 5 s window, the one just
   made included (1 = the first); -1 when the ask hook is not installed (the caller logs as before). */
int NavListModAsksInWindow(void* b);
#ifdef SW_DEV_BUILD
/* TEST-ONLY lever, MAIN THREAD (command_channel.cpp `navtest stitchrace <on|off>`): when on, right after a Stitch job the engine
   queues for a piece, a Partial job for the same zone and box and then a second Stitch job for the same piece are queued (Stitch,
   Partial, Stitch), once per area id, at most 20 times per game life. `loaded`: Stitch, Partial queued, the second Stitch held
   until the add loop has loaded the piece the Partial result filed (the player's form, F2324), one piece at a time; a [NAVLIST]
   stitchrace line per step. The status text ("ok ..." / "error ...") into out. */
void NavTestStitchRace(const char* arg, char* out, size_t cap);
/* TEST-ONLY switch, MAIN THREAD (command_channel.cpp `navtest refile <off|on>`, default on): off skips the filer's entry check's
   empty-first step - a piece filed still holding a map is filed as it is and noted by a [NAVLIST] line, every one. For the bench
   run that tries to reproduce the crash the check prevents. The status text ("ok ..." / "error ...") into out. */
void NavTestRefile(const char* arg, char* out, size_t cap);
#endif
}

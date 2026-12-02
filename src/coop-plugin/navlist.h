#pragma once
/* navlist.h - T-1480 (owner 1892 c): the [NAVLIST] release log lines (navlist.cpp). LOG ONLY: every hook calls the engine's
   function unchanged and changes nothing. They name which engine road empties or frees a walking-map piece that is still on
   the walking-map manager's waiting list (+0x270, the background add loop 0x3AE350 then reads it - 05-findings F2049 / F2051),
   and who asked for the jobs (the mod, the game, another module). */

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
/* PROBE-START: P343 (T-1480) - for crashwatch.cpp's crash note; safe inside a crash handler (no lock, no allocation, no C
   runtime call). The pass count; the latest pass in which an object at the address `piece` (it may be a reused address)
   was filed while that same object was still on the waiting list (the last 16 such filings) PLUS ONE, 0 = not among them; the row NavEmptyRetAddLoop's RVA (0 = no row). */
long NavListP343Pass();
long NavListP343FreedPass(const void* piece);
unsigned long long NavListAddLoopRetRva();
/* PROBE-END: P343 */
}

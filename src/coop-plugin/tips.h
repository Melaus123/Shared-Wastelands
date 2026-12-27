/* tips.h - the mod's four tips in Kenshi's own tutorial list (tips.cpp; the words and the choices are common/tips.h). */
#pragma once
#include <string>

namespace coop {
/* START, once: the hook on the list's own removal of a row. A row of the address table missing: no tips, one log line. */
void InstallTips();
/* MAIN THREAD, every frame behind the engine's own loop: in a multiplayer world the tips the player has not closed stand at the top
   of the list while Kenshi's tutorials are on; a tip the player closed is written to tips.cfg. */
void TipsTick();
/* MAIN THREAD, every title frame: the tips of the world just left are taken out. */
void TipsTitleTick();
#ifdef SW_DEV_BUILD
/* TEST-ONLY lever, MAIN THREAD (command_channel.cpp `tips <what>`), the status text back:
     list          one [TIPS] line: every row of the list from the top, its title, and which are the mod's; the page that is open
     x <row>       the mouse click on that row's X (rows as `list` numbers them, 1 = the top), through the click tool's screen point
     open <row>    the same on the row itself
     forget        the closed tips are forgotten (tips.cfg too); they are back within a quarter of a second */
std::string TipsCommand(const std::string& args);
#endif
}

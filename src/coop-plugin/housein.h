#pragma once
#include <string>
#include "../common/housein.h"
/* housein.h - the [HOUSEIN] lines: this game's own player character was sent into a house and stopped outside it, with what the game's
   walking map, the house and its doors show at that moment, and a line when it gets in later (housein.cpp; the rules and the text are
   common/housein.h). LOG ONLY: reads, no order, no move, no change of the map. MAIN THREAD, all of it. */

namespace coop {
/* one look at one of this game's own player characters (replicate.cpp HouseInWatch). l->in is filled here. building: the one the
   engine says the character is in, 0 = none; whereRead 0 = the engine's word could not be read. pathFailed: its 'last route failed',
   -1 unread */
void HouseInLook(unsigned int uid, void* character, housein::Look* l, void* building, int whereRead, int pathFailed);
/* the counts for a REPORT line */
std::string HouseInCounts();
}

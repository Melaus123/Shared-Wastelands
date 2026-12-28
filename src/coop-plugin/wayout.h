#pragma once
#include <string>
#include "../common/wayout.h"
#include "../common/housein.h"
/* wayout.h - whether a character is trapped by the game's own walking map or locked in behind doors this player may not open, and the
   nearest open ground it can be put on (wayout.cpp; the choices and the search are common/wayout.h), and /unstuck. One search runs at a
   time, a part of it every frame. It moves nothing: the caller does, in `done`, when the search says ready, or later when it looks at the
   character and the map again. */

namespace coop {
/* MAIN THREAD, once, in the frame the search ends for any reason (wayout::Search::end). character = 0 unless end is kEndDone: only then
   it is known to be the same live character in this frame. s.ready: put it on s.again.at now, in this call. A new search is not
   started from here (WayOutStart answers 0). */
typedef void (*WayOutDone)(void* character, const wayout::Search& s);
/* MAIN THREAD. Starts the search for one loaded character; one still running is dropped first (its done: kEndReplaced). use = the
   character is to be moved: the search then reads it a second time and asks the spot again. 1 = started, 0 = no such live character, no
   running world, or called from inside a done, -1 = the map calls are off: this executable has no address for one of them, or one faulted earlier in this game's
   life. With 0 and -1 done is not called. */
int WayOutStart(void* character, bool use, WayOutDone done);
/* MAIN THREAD, every frame (command_channel.cpp CommandChannelTick, outside the command poll, on the title screen too): one frame's part
   of the search; nothing when none runs. */
void WayOutTick();
/* MAIN THREAD (admin.cpp, the chat line /unstuck) for one of this game's own player characters: moves it to the nearest open ground with a
   way out when the walking map shows none where it is, or only ways through another player's locked doors
   (base access Owner only). One line (wayout::SayLine with `name`) goes to `say`, now or when the search and the
   move are over; none when the world is left first, or for a second call about the same character while one runs. */
typedef void (*WayOutSay)(const std::string& line);
void WayOutUnstuck(void* character, const std::string& name, WayOutSay say);
/* MAIN THREAD, the K2 safe point (admin.cpp AdminSafePointDrain): the move of a running /unstuck. */
void WayOutSafePointDrain();
/* MAIN THREAD, reads only (housein.cpp). What the walking map holds of a house: goal 3 floats inside it, box its middle and half size
   (common/housein.h MapRead). 1 = the map was there to be read */
int WayOutHouseRead(void* character, const float* goal, const float* box, housein::MapRead* m);
/* 1 = the character stands on a building's inside, 0 = on open ground, -1 = on nothing, or unread */
int WayOutStandsInside(const void* character);
/* 1 = it is held captive, in a fight, knocked out, carried or lying or sitting in something, 0 = none of it, -1 = unread */
int WayOutHeldNow(const void* character);
#ifdef SW_DEV_BUILD
/* TEST-ONLY lever, MAIN THREAD (command_channel.cpp `waytest [label] [watched | go | spot <x> <y> <z>]`): starts the search for the first selected character
   (none selected: this game's first player character), or with `watched` for the character `playerteleport` and `moveorder` act on. When it
   ends, one [WAYOUT] block; a dropped search writes one line. go: the watched character with `use`, put on the spot after the block when
   the search says ready. place (3 floats, 0 = none): the search for the spot alone, from that place as if somebody were
   trapped there; nothing is moved. The status text in out. */
void WayOutTest(const std::string& label, bool watched, bool go, const float* place, std::string* out);
#endif
}

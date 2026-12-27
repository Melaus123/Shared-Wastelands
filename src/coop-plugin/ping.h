// ping.h - T-1393 (owner decisions 1725 / 1726 a / 1728, approved mock-up build/pages/ping-mockup.html): PINGS. G pings the spot
// under the mouse (the world map's spot when the map is open, else the ground); the player's teammates - never a hostile player -
// see a marker with the name, an edge arrow when it is off screen, the map marker and a chat line. The pure half (the bytes, the
// rate limit, the life, the filter, the words, the sums, the shapes) is src/common/pingwire.h.
#pragma once
#include <string>
namespace MyGUI { class Widget; }
namespace coop {
// The mod's own keys on Kenshi's Controls page - Ping, Chat, Name tags (common/modkeys.h) - are all added by this file: InstallPing
// and PingTitleTick below set up the three of them.
// PLUGIN START (coop.cpp): T-1437 - the post-hook on InputHandler::initialise (the game's key defaults, re-run by Controls >
// Defaults: the actions added again with their default keys) and the hook on the Controls list's spacer (their rows at the end of the key rows).
void InstallPing();
// MAIN THREAD, the title screen's tick (coop.cpp), once: the Ping action added to Kenshi's key list, its key from controls.cfg's
// `sw_ping=` lines (the game's own loadConfig ran before the plugin and skipped the name), none -> G.
void PingTitleTick();
// MAIN THREAD, every in-world frame after the engine's main loop (coop.cpp): the Ping key (its down byte), then every live ping's world marker or
// edge arrow placed, faded and, when its life is over, taken down.
void PingTick();
// MAIN THREAD, the world map window's frame while the map is open (teammap.cpp FrameWork, after the game's own work): the map's
// widgets and sums for this frame - the G key's map spot is read from them - and every live ping's map marker placed.
void PingMapFrame(MyGUI::Widget* windowW, MyGUI::Widget* page, MyGUI::Widget* image, MyGUI::Widget* parent,
                  float originX, float originZ, float spanX, float spanZ);
// MAIN THREAD (the store layer's road-local LIVE): one SPOT_PING (cooplive::kInnerSpotPing) from the player in `originSlot`.
// Checked (bytes, teammate, hostility, the rate) and kept; no widget is touched here.
void PingLiveIn(int originSlot, const void* p, unsigned n);
// MAIN THREAD: the world is being torn down - every ping taken down and forgotten.
void PingWorldTeardown();
/* T-1481: this game's camera eye (world space) and its four screen-corner directions (common/camview.h). MAIN THREAD. 1 read, 0 not
   now (no camera, row, export or scene origin), -1 faulted. */
int PingCameraCorners(float* eye, float* dir12);
/* the mouse's ray in world space (o + t * d, d not a unit): MAIN THREAD. 1 read, 0 not now. */
int PingMouseRay(float* o, float* d);
/* THE MOD'S KEYS (common/modkeys.h), MAIN THREAD. The game keys bound to an action now, at most two, read from the game's own key
   list: how many (0 = the player left it without a key). When that list cannot be used, the action's default key. */
int ModActionKeys(int action, unsigned* keys);
/* a game key's name for the player: "Enter", else the name the Controls page shows */
std::string ModKeyShown(unsigned key);
/* the names of the keys bound to an action now, for the log: "Enter", "T and Enter", "none" */
std::string ModActionKeyNames(int action);
/* THE CHAT KEY'S NAME for a text the player reads: "Enter" until the player changes it, the first of two, empty when Chat has no key.
   Plain text: a caption needs playerstab::EscapeHash. */
std::string ChatKeyName();
#ifdef SW_DEV_BUILD
bool ModKeyTestDown(unsigned key);   /* TEST-ONLY `pingtest key`: 1 = that game key counts as held down now (0 = any) */
#endif
// TEST-ONLY lever (DEV build; command_channel `pingtest ...`): world <x> <z> | map <x> <z> | burst <n> world|map <x> <z> [nogate]
// | press | show. Returns "ok pingtest ..." or "error pingtest ...". MAIN THREAD.
std::string PingTestCommand(const std::string& args);
}

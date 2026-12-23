// playerstab.h - THE PLAYERS TAB (T-545) and other players' factions on the FACTION tab.
// A PLAYERS tab in Kenshi's management window, after AI: a table of every other player of this world (online or not)
// and this player's stance towards each (ALLY / NEUTRAL / HOSTILE through relations.cpp RelateSet; HOSTILE asks first). Every
// other player's faction is also made known to this game (the engine's own known-set insert), so the FACTION tab lists it
// with its number. The pure decisions are src/common/playerstab.h; see playerstab.cpp for how the pieces run.
#pragma once

#include <string>

namespace coop {

// Every in-world frame (coop.cpp detour_mainLoop): other players' factions made known; the PLAYERS tab added to the management
// window once that window exists in a world with other players (no hook: the tab control is found by its layout name), and
// the table and the line under it kept current while the tab shows. MAIN THREAD.
void PlayersTabTick();

// Every title-screen frame (coop.cpp detour_titleUpdate): a HOSTILE box left up from the world is taken down. MAIN THREAD.
void PlayersTabTitleTick();

// The world is being torn down (store.cpp, beside RelationsForgetQueue): every faction pointer this module holds dies with it.
// MAIN THREAD.
void PlayersTabForgetWorld();

// TEST-ONLY lever `playerstab [faction | open | select <slot> | stance ally|neutral|hostile | action invite|remove|disband|leave
// | confirm | cancel | shown]`: each step fires the control's own handler, as a click would (faction: the game's FACTION tab;
// action: the bottom line's button showing that action; confirm / cancel: the right / left button of whichever box is up);
// shown: one [PLAYERS] SHOWN line - every word and button the tab, the box and the FACTION NAME box show now; bare = the report
// line. MAIN THREAD (the command channel). Returns the status.
std::string PlayersTabCommand(const std::string& args);

// T-1406 (the right-click 'Invite to faction' entry, policy.cpp): 1 = the PLAYERS tab's own rule would show INVITE TO FACTION for
// player `slot` now (teamscreens.h ViewFor .right == kActInvite, read live). MAIN THREAD.
int PlayersTabInvites(int slot);
// T-1406 (T2524 L4): the stance the PLAYERS tab shows for player `slot` (nametag levels; unread = neutral, as shown): this player's
// towards them, theirs towards this player, and whether that player is a teammate. 0 = no row for `slot`. MAIN THREAD.
int PlayersTabStance(int slot, int* you, int* them, int* teammate);
// T-1406: the entry's click - the tab's own invitation request for `slot` while that rule still holds; team.cpp's answer, or why
// nothing was sent. MAIN THREAD.
std::string PlayersTabInviteSend(int slot);

// MAIN THREAD (the chat, chat.cpp): a player's name as the PLAYERS tab shows it (the roster's, else the one given earlier this
// session, else "Player N") and the faction line under it (its faction of players' name when in one, else its Kenshi faction;
// "" when this game has not seen that player's faction). false = nothing could be read.
bool PlayersTabPlayerWords(int slot, std::string* name, std::string* faction);

// MAIN THREAD (team.cpp, when a removal or a disband made while this player was away has been written back with the world
// loaded): the FACTION box `box` (teamscreens.h kBoxAway "You were removed from <team> while you were away. ..." or kBoxAwayDisband
// "<team> was disbanded while you were away. ...") is owed - shown once, when no other box is up.
void PlayersTabOwedWhileAway(int box, const std::string& teamName);

// The `report` verb's [PLAYERS] line and the ui[] readout's counters.
void ReportPlayersTab();
// The PLAYERS tab's item in the management window's tab control (a MyGUI::TabItem*), 0 while it is not in.
void* PlayersTabItemPtr();
// The PLAYERS tab's table (a MyGUI::MultiListBox*), 0 while it is not made or after MyGUI destroyed it. MAIN THREAD (fontguard.cpp:
// its column headers are set to their font again after each font rebuild).
void* PlayersTabListPtr();
// PROBE-START: P381 - log only, MAIN THREAD: the [PROBE] FONTSTALE lines for a tab page (a MyGUI::TabItem*) just opened - its texts
// whose drawn texture is not their font's current one (playerstab.cpp P381Probe). `tab` names the page in the lines.
void PlayersTabFontStaleProbe(void* tabItem, const char* tab, long long open);
// PROBE-END: P381
// p47d - the TEST-ONLY UI driver's `uipick players slot <n>` (ui.cpp UiDrivePick): the table's row showing player slot `slot` as the
// table was last filled, or -1 (no table, or no row for that slot). MAIN THREAD.
int PlayersTabRowOfSlot(int slot);
// The management window's tab strip (a MyGUI::TabControl*), called before and after the mod adds or removes a tab of it: the
// game's own button width is noted while the control holds its seven, and the seven and the mod's tabs (PLAYERS, FALLEN) share
// the strip the seven filled - each button sized to its caption measured on the game's own tab buttons (src/common/fallentab.h
// StripWidths) while the window is open, equal widths filling the strip exactly (EqualWidths) until then. MAIN THREAD.
void MgmtTabsFit(void* tabControl);
// Each frame while a mod tab is in (PLAYERS and FALLEN both call it with their control): while the window is open and no fit
// with measured captions has been applied at the control's tab count and width, MgmtTabsFit again - at once when the window
// opens or the width changes, else at most every kFitEveryMs. A measured fit is the exit (noted on the control). MAIN THREAD.
void MgmtTabsFitTick(void* tabControl);
long long PlayersTabOpened();
long long PlayersTabStanceSet();
long long PlayersTabHostileConfirmed();
// T-1580 piece 2 (relations.cpp's player block, MAIN THREAD): 1 = this game's PlayerInterface names its player faction back and,
// for a faction (a ::Faction*; 0 = only that asked), the engine's own encounterFaction (makeKnown) put it in the known set;
// 0 = no address or no such interface; -1 = a fault.
int PlayersTabMakeKnown(void* faction);

}

// ui.h - E43 / P7z: the plugin's first player-facing control.
//
// One button on the title screen. See ui.cpp for the lifetime rule that governs everything here.
#pragma once

#include <string>

namespace MyGUI { class Widget; }

namespace coop {

// Called from detour_titleUpdate (coop.cpp) on EVERY title frame, and cheap in the steady state:
// one lookup by exact name and nothing else once the button exists. Never call it from any other
// thread - MyGUI is not thread-safe and the title pump is the menu-time main thread (P005).
void UiTitleTick();
/* TITLE PUMP, before the links are opened: when a hook of this mod on top of another mod's jump was erased (addresses.h AddrHookWatch),
   MULTIPLAYER ends for this run: what is hosted, joined or prepared is left, the panel closes and the button is greyed, as on a refused game. */
void UiHookLostTick();
// T-220: the live TitleScreen, noted by detour_titleUpdate each title frame BEFORE the command channel runs - the TEST-ONLY
// `uiclick escape` makes the engine's ESC-arm call (TitleScreen::closeTheOtherBits) with it. Title pump only.
void UiTitleScreenNote(void* title);

// P8i-b (review-p8i H-1): detour TitleScreen::closeTheOtherBits so ESC at the title screen closes the
// Multiplayer panel instead of raising the engine's quit byte. Called ONCE from startPlugin, before any
// title screen exists. Safe when the panel has never been opened: the detour calls the original first
// and only widens its answer. See ui.cpp for the decompile this rests on.
void InstallUiTitleClose();
// 1 when InstallUiTitleClose hooked closeTheOtherBits, so an Escape quit at the title screen writes its [EXIT] quit route line
// (src/common/crashkeep.h; store.cpp prints the start-up's marker from it). ANY THREAD.
int UiTitleEscGateOn();
std::string UiLeaveForTitle();   /* MAIN THREAD (store.cpp StoreTitleReturnTick): the leave after a return to the title, host or joined player; how it ended, for the log */
int UiStartedServerGone();   /* T-1586 gap 1 (F2563): MAIN THREAD - 1 this game started the world server and it has ended, 0 it runs, -1 none started here */

// One token for the [TITLE] periodic title-pump line. Locale-safe: RE_Kenshi imbues a process-wide
// locale that inserts digit-group separators into numbers (F030).
std::string UiReportToken();
// mmo5 (e47-mmo-design.md 6): the host-left window, drawn in a RUNNING WORLD. MAIN THREAD only (store.cpp OwnHostLeftTick).
// Built on the first call, updated after. 1 shown/updated, 0 refused (no Gui, a null create or cast, no client area),
// -1 a C++ throw inside MyGUI, -2 a fault. The caller falls back to the game's message line on anything but 1.
int UiHostLeftShow(const char* title, const char* line, int buttonEnabled);   /* ui1: the DISCONNECTED dialog (Kenshi's message-box style) */
// 1 once per click of the window's one button, Exit game (MyGUI calls the delegate on the main thread).
int UiHostLeftExitClicked();
// mmo5 fold: take the host-left window down (the host came back). 1 closed, 0 none, -1 a MyGUI throw, -2 a fault.
int UiHostLeftClose();
// ui1: the layer the dialog was built on - "Info", or "Popup" when Info is unknown; "none" before the first build.
const char* UiHostLeftLayer();
// T-246 (owner 199 b / 200): the MODS DON'T MATCH notice, drawn in a RUNNING WORLD (the host-left window's recipe, one OK that
// only closes it, no pause). MAIN THREAD only (store.cpp ModsWarnTick). Show: 1 built (T-246 fold 2: always anew - a window
// already there is stale and dropped first), 0 refused, -1 a MyGUI throw, -2 a fault. OkClicked: 1 once per click. Close: 1
// closed, 0 none, -1 / -2 as Show. Hide (T-246 fold 2 item 4, after a failed Close): 1 hidden, 0 none, -1 / -2 as Show.
int UiModsWarnShow(const char* text);
// T-1634 (owner 2171 / 2173 / 2178): THE MODS QUESTION, in the notice's place for an admin or the host (the same window name, so Close
// and Hide serve both): title, two lines, the tick box "Don't ask again for this world", NO, YES and the title bar's X. MAIN THREAD
// (store.cpp ModsWarnTick). Show as UiModsWarnShow. Poll: once a tick while it is up - the answer pressed since the last call
// (coopmods::ModsAskAnswer: 0 none, 1 NO, 2 YES, 3 the X) and the tick box's state. Ticked / TickStore: is this world's id in
// mods-ask.cfg on this computer (common/modsask.h); 1 = it is there now, 0 = it could not be kept.
int UiModsAskShow(const char* title, const char* line1, const char* line2);
int UiModsAskPoll(int* ticked);
int UiModsAskTicked(const std::string& worldId);
int UiModsAskTickStore(const std::string& worldId);
int UiModsWarnOkClicked();
// The same question on HOST GAME, before the world is started (ui.cpp ModsTitleAskStart): taken down unanswered when it is still up. MAIN THREAD.
void UiModsTitleAskDrop(const char* why);
// The mod's own windows open on the title screen now, read from the windows themselves (swtitle::TitleWindow bits; REPORT A BUG's own
// are bugreport.cpp's to add). 0 = none. TITLE PUMP.
int UiTitleWindowsUp();
int UiModsWarnClose();
int UiResetBoxShow(const char* title, const char* text);   /* T-36: the reset box in the reset world, MAIN THREAD (store.cpp ResetBoxTick) - 1 built */
int UiResetBoxOkClicked();                                  /* T-36: 1 = its OK was pressed since the last ask */
int UiResetBoxClose();                                      /* T-36: taken down - 1 = it was there */
// THE WORLD WENT BACK TO A SAVE: this player is told once, "<world>" was set back to <when>, with OK, as soon as the world runs in front of
// them. savedAtUnix = when the loaded SAVE was made (not when it was loaded), 0 = not known (nothing is shown). inSave 0 = the player was
// not in the world yet when that save was made. The caller
// decides that this player has not been told yet; a game that hosts shows nothing. MAIN THREAD.
void UiWorldSetBackNotice(const std::string& world, long long savedAtUnix, int inSave);
void UiWorldSetBackForget();   /* a line not shown yet is dropped: the player picked again. MAIN THREAD */
int UiModsWarnHide();
// ui1 (connection trouble step 2): the small non-blocking notice - on 1 shows `text`, on 0 takes it down. 1 done, 0 refused,
// -1 a MyGUI throw, -2 a fault. MAIN THREAD only.
int UiQuietNotice(const char* text, int on);
// T-1390: the loading screen's progress panel above Kenshi's LOADING box - on 1 shows `text` over a bar (fill 0-100, or
// coopui::kLoadFillSliding / kLoadFillHidden; what follows a line break in `text` goes on a line below the bar), on 0 takes it down. 1 done, 0 refused, -1 a MyGUI throw, -2 a fault. MAIN THREAD only.
int UiLoadPanel(const char* text, int fill, int on);
// T-1390: MAIN THREAD, each held frame - moves the sliding piece (the drawing only). 1 moved, 0 nothing to move, -1 / -2 as above.
int UiLoadPanelTick();
// T-1279 fold: MAIN THREAD - a held title load refused (the world server's link down, no dial pending): the existing CAN'T JOIN
// box (joining = 1) or CAN'T HOST box (0), as the one press's failure when that press started the load.
void UiPreloadRefusedBox(int joining);
// ui1: log the host-left dialog's and the notice's on-screen rectangles when they changed ([UI] rect ...). MAIN THREAD.
int UiDialogRectPoll();
// T-514 (owner 448): the pause menu's NEW GAME / SAVE GAME / LOAD GAME are hidden and disabled on every open while HandSaveBlocked()
// and the rows below close up (a hook on the menu's show 0x913250); in single player the menu is left alone. Install once, after the address table. Opens in a
// multiplayer world -> the [SAVE] hb line's handSave[].
void InstallUiPauseMenuArrange();
// T-1457 (owner decision 1824): the switched-off game's pause menu - instead of InstallUiPauseMenuArrange, a report-only post-hook on
// the menu's show: REPORT A BUG on its own row and the menu arranged (never a multiplayer world); nothing of another feature. 1 = hooked.
int InstallUiPauseMenuReportOnly();
long long UiHandSaveHiddenOpens();
/* T-927: the game menu's panel (the object its show 0x913250 and hide 0x916190 take) - 1 shown, 0 hidden, -1 a fault reading
   it, -2 no panel / no widget. MAIN THREAD. */
int UiPauseMenuPanelVisible(void* panel);
/* T-927: 1 = the menu's show is hooked (InstallUiPauseMenuArrange), so its opens are seen (store.cpp ClockGameMenuVisible) */
int UiPauseMenuShowHooked();
// T-514: in a multiplayer world (or a switched-off game) shows / hides the three and places every row of the pause menu `panel` (the
// engine's MainMenuPopup) from Kenshi's own positions - the same answer whoever calls and however often. T-1666: in single player it
// touches nothing, but takes the mod's changes back once when the menu still carries them. >= 0 done (ui.cpp's result bits), < 0 not done. MAIN THREAD.
int UiPauseMenuArrange(void* panel);
// uishot (owner 2026-09-27, option a) - TEST-ONLY `uipreview <what>` from the command channel (MAIN THREAD: the title or the
// in-game pump). Shows one co-op screen through the code that shows it for real, with sample text, so the harness can
// screenshot it; `uipreview off` takes down what the preview put up. true = done or queued, false = refused (logged).
bool UiPreviewCommand(const std::string& args);
// pp1 (player-path-plan 1a) - TEST-ONLY `uiclick <name>` / `uipick <list> <row text>` / `uitype <field> <text>` / `uistate` from
// the command channel (MAIN THREAD). They drive the REAL widgets through their own handlers (the click delegate, the list's
// change event, the box's caption + change event) and REFUSE a hidden or disabled one - a mouse could not reach it either.
// true = fired / said, false = refused (logged `[UI] <verb> ... REFUSED - <why>`).
bool UiDriveCommand(const std::string& verb, const std::string& args);
// T-290 - TEST-ONLY: the `joinpw` lever just set the join password (MAIN THREAD). JOIN GAME's next JOIN press keeps it instead of
// starting the join with no password; one press only.
void UiJoinPasswordFromLeverOnce();
// MAIN THREAD: 1 = this game hosts a world now (the rule that shows HOSTING); *world = that world's name as listed. Read by the Steam
// rich presence (net/steam_friends.cpp).
int  UiHostingNow(std::string* world);
// MAIN THREAD: the log file of the world server this game started in this launch (it may have ended since); "" when this game
// started none. The bug report packs it when it is there (bugreport.cpp).
std::string UiServerLogPath();
std::string UiWalkSlowLever(const std::string& args);   /* T-1403 TEST ONLY: walkslow - the next world server started gets --walk-slow-sec / --walk-hold-at */
// MAIN THREAD: CAN'T JOIN drawn in a RUNNING WORLD (the MODS DON'T MATCH notice's recipe, one OK) for a Steam join request that came
// while in a world. 1 shown, 0 refused, -1 a MyGUI throw, -2 a fault. The tick closes it on its OK or when the world goes.
int  UiJoinRefuseShow(const char* text);
void UiJoinRefuseTick();
// T-510 - TEST-ONLY `hostaddr fake <ip>` | `hostaddr show` | `hostaddr hide` from the command channel (MAIN THREAD): the HOSTING
// screen's INTERNET ADDRESS row as if the router had reported <ip>, and SHOW / HIDE without a click. true = done, false = refused.
bool UiHostAddrCommand(const std::string& args);
// T-461: the first widget at or under `root` whose name ends in "_<suffix>" after Kenshi's per-instance layout prefix (the match
// the title column uses), or 0. MAIN THREAD, inside the caller's SEH frame.
MyGUI::Widget* UiFindLayoutSuffix(MyGUI::Widget* root, const char* suffix);
// T-1393 (G after the map): true when the player is typing - the widget holding MyGUI's key focus is a shown, enabled, writable
// text box (a MyGUI EditBox, by its type; src/common/typingfocus.h). Not MyGUI's isFocusKey(), which is true for ANY focus widget
// (the world map keeps it after a click). The guard of the game keys we add (ping.cpp G, tags.cpp Insert). MAIN THREAD.
bool UiPlayerTyping();
// RESET POPULATION in a multiplayer world: the Level Editor's button greyed with its hover note. UiEditorPanelShown is called after
// the engine's LevelEditor::setVisible (1 shown, 0 hidden), UiEditorResetTick each in-world frame, UiEditorForgetWorld at world
// teardown. UiEditorResetCount(k): k 0 greyed, 1 lit again, 2 button not found, 3 notes shown, 4 faults. MAIN THREAD.
void UiEditorPanelShown(int shown);
void UiEditorResetTick();
void UiEditorForgetWorld();
long long UiEditorResetCount(int k);
// T-1462 (owner 1838): THE LEVEL EDITOR WINDOW in a multiplayer world - opened by store.cpp's close of the real editor (1 built, else not
// built); UiEditorToolTick each in-world frame acts on its buttons ('Regenerate sector' -> build.cpp BdRegenSectorPress, 'Close') and keeps
// its hover note; UiEditorToolForget drops it at world teardown. MAIN THREAD.
int  UiEditorToolShow();
void UiEditorToolTick();
void UiEditorToolForget();
// T-461: Kenshi's in-game pause menu through the engine's own getter and show (the ESC route): Visible 1 open / 0 closed / < 0 not
// read; Reshow opens it again (1 open now, 0 the engine declined, < 0 not done). MAIN THREAD, in a world.
int UiPauseMenuVisible();
int UiPauseMenuReshow();
// T-228 (1) - TEST-ONLY `uimenu ingame` from the command channel (MAIN THREAD: the in-game pump). Opens Kenshi's in-game menu
// (Kenshi_MainMenuPopupPanel) through the engine's own getter and show function - the route the in-game ESC key takes (F537(a):
// 0x47A0B0 -> 0x9164F0 -> show 0x913250) - no injected input (F010). Refused (logged) at the title screen. true = the menu is open.
bool UiMenuCommand(const std::string& args);
// T-1154 TEST-ONLY `mpesc`: the ESC key as MyGUI hands it to the pause menu's MULTIPLAYER window (its own key handler). true = the
// window was open and its handler ran (it closes at the next in-world tick). MAIN THREAD.
bool UiMpEscCommand();
bool UiFactionTabCaption(const std::string& name, bool* kept);   // T-368, MAIN THREAD: the FACTION tab's name box shows the name the world gave this game's player faction; *kept = the box written is the FACTION screen's own (kept), not one the search found
int  UiFactionTabCaptionNow(std::string* text);   // MAIN THREAD, read only: the FACTION tab's name box text (1 read, 0 no box made yet, -1 a C++ exception)
bool UiFactionTabBoxMade(void* box);   // MAIN THREAD, the FACTION screen builder's hook and the FACTION tab's handler: the screen's name box (screen+0x48), kept for the two above
void UiFactionTabBoxForget();          // MAIN THREAD: a world torn down - the kept box is dropped (the search finds the box, or the next builder call keeps a new one)
void UiFactionTabBoxHooked();         // MAIN THREAD, at start: the FACTION screen's builder is hooked - no FACTION screen exists until it runs (no box search before it)
int  UiFactionTabShow(const std::string& name, bool* kept);   // MAIN THREAD: the box found once and shows `name` - 2 written, 1 showed it already, 0 no box yet, -2 none until the builder or the FACTION tab's handler hands one, -1 not written; *kept as UiFactionTabCaption's
int  UiEditBoxText(void* box, std::string* text);           // MAIN THREAD, read only: a live text box the caller holds (the FACTION tab's handler: its screen's box) - 1 read, 0 not a text box, -1 a C++ exception
bool UiEditBoxSetText(void* box, const std::string& text);  // MAIN THREAD: that box shows `text`; false = not a text box or a C++ exception
bool UiFactionTabRename(const std::string& name);   // T-368, TEST-ONLY `renamemyfaction tab <name>`: the FACTION tab's name box gets the name and its Enter (the engine's own handler runs)
// pp1b (review 2026-09-27) - an accepted `uiclick engine:<Suffix>` (T-903: and `uiclick point:<x>,<y>`, MyGUI's own mouse input) is QUEUED and fired here, at the TAIL of the pump that ran the
// command (coop.cpp: after orig_titleUpdate / after orig_mainLoop and TagsTick). The status was written `ok uiclick` first; a
// click that refuses here (the widget is gone or covered by then) writes `error uiclick`, as quitmenu does.
void UiDriveEngineClickFlush(int atTitle);   /* T-201 PP6' fold: 1 = after the title's update (the one-press load may post), 0 = the in-world tail */
// T-1055 (owner 1363), MAIN THREAD, log-only: the NEW GAME window's start name noted at BEGIN (settings.cpp's SaveManager::newGame pre-hook),
// and the [WORLD] started line's "start='<name>' prepared=<...>" fields (store.cpp ClockNoteEpoch; newGame 0 = start '-'), cleared once said.
void UiNewGameStartNote();
std::string UiWorldStartFacts(int newGame);
// command_channel.cpp - the harness status file, written late (UiDriveEngineClickFlush's refusal after `ok uiclick`).
void CommandStatusLate(const std::string& text);

}

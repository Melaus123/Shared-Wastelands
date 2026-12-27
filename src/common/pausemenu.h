/* src/common/pausemenu.h - T-514 (owner 448): WHERE THE PAUSE MENU'S ROWS GO.
 *
 * Kenshi's pause menu (data/gui/layout/Kenshi_MainMenuPopupPanel.layout) is a panel holding NEW GAME, SAVE GAME, LOAD GAME,
 * OPTIONS and EXIT GAME at one row pitch, then a gap, then RESUME. In single player the mod leaves the menu alone (OpenStep). In
 * a multiplayer world, and in a game in which the mod switched itself off, it adds REPORT A BUG (owner 378 d): its own row set
 * apart by that same gap below EXIT GAME, RESUME one more pitch-plus-gap further down. In a multiplayer world NEW GAME, SAVE
 * GAME and LOAD GAME are hidden and the rows below them close up to where NEW GAME stands; in a switched-off game every other row
 * is where Kenshi put it. The game that hosts a multiplayer world also gets HOSTING (owner 454): the top row, every row below it one
 * pitch further down, the panel one pitch taller, and directly below HOSTING its own SAVE GAME (the mod's button in the place of Kenshi's,
 * which stays hidden), placed the same way. In a multiplayer world (host and joiner alike) MULTIPLAYER (owner 1245) stands
 * directly below OPTIONS: EXIT GAME and every row below it one pitch further down, the panel one pitch taller.
 *
 * Every placement is computed from Kenshi's own positions (recorded before the mod's first change to the menu) and the panel's CURRENT
 * centre, never from where a row stands now - so the answer is the same whichever caller asks first, and asking again on the
 * same menu moves nothing. Pure integer arithmetic, no MyGUI; swept by src/coop-test/test_main.cpp.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#pragma once

namespace pausemenu {

/* REPORT A BUG's button on the panel (bugreport.cpp makes it; ui.cpp places it). */
const char* const kBugButtonName = "BugReportPauseButton";
/* HOSTING's button on the panel (ui.cpp makes and places it). */
const char* const kHostingButtonName = "SWHostingPauseButton";
/* SAVE GAME's button on the hosting game's panel (ui.cpp makes and places it; its click asks the world server for a save). */
const char* const kSaveButtonName = "SWSaveGamePauseButton";
/* MULTIPLAYER's button on the panel (ui.cpp makes and places it; its click opens the MULTIPLAYER window). */
const char* const kMultiplayerButtonName = "SWMultiplayerPauseButton";

/* What the mod does with the menu now. */
enum
{
    kLeave = 0,              /* nothing: no widget looked up, added, moved, shown or hidden */
    kPutBack = 1,            /* the mod's own changes are taken back, once */
    kRecordAndArrange = 2,   /* the menu as it stands is recorded, then arranged */
    kArrange = 3             /* arranged again from the positions already recorded */
};
/* `switchedOff` = the mod switched itself off in this game (its menu keeps REPORT A BUG, owner 1824); `mpWorld` = this game is in
   a multiplayer world; `holdsOurs` = the menu still carries the mod's changes. Kenshi keeps one menu for the whole launch, so a
   menu arranged in a multiplayer world is still arranged when a single-player world opens it. */
inline int OpenStep(bool switchedOff, bool mpWorld, bool holdsOurs)
{
    if (switchedOff || mpWorld) return holdsOurs ? kArrange : kRecordAndArrange;
    return holdsOurs ? kPutBack : kLeave;
}
inline bool StepArranges(int step) { return step == kRecordAndArrange || step == kArrange; }

/* One coordinate at kPutBack: what stood there before the mod's first change, but only while it is still the one the mod set; a
   coordinate anything else has set since stays. */
inline int PutBackTo(int now, int ours, int before) { return now == ours ? before : now; }

/* Kenshi's layout as the engine built it: each button's top inside the panel, and the panel's height. */
struct KenshiRows
{
    int newGame, saveGame, loadGame, options, exitGame, resume;
    int panelHeight;
};

/* Where everything goes: each button's top inside the panel (bug only meaningful when there is a REPORT A BUG row, hosting
   only when there is a HOSTING row, save only when the mod's SAVE GAME row is there - saveGame is Kenshi's own -, multiplayer only when there is a MULTIPLAYER row), and the panel's own top and height in its
   parent. */
struct Placement
{
    int hosting, save, newGame, saveGame, loadGame, options, multiplayer, exitGame, bug, resume;
    int panelTop, panelHeight;
    int pitch, gap;
};

/* The pitch is SAVE GAME's top less NEW GAME's; the gap is what RESUME stands below EXIT GAME beyond one pitch. A layout whose
   rows do not run downward in Kenshi's order (no pitch, OPTIONS not below NEW GAME, EXIT GAME not below OPTIONS, RESUME not a
   full pitch below EXIT GAME) is refused. */
inline bool RowsUsable(const KenshiRows& k)
{
    const int pitch = k.saveGame - k.newGame;
    return pitch > 0 && k.options > k.newGame && k.exitGame > k.options && k.resume - k.exitGame >= pitch && k.panelHeight > 0;
}

/* The top that keeps a panel's centre where it is when its height goes from curHeight to newHeight. Going there and back
   returns the same top: (curHeight/2 - newHeight/2) + (newHeight/2 - curHeight/2) is 0 in integers too. */
inline int CentredTop(int curTop, int curHeight, int newHeight)
{
    return curTop + curHeight / 2 - newHeight / 2;
}

/* The placement for this open. `closeUp` = a multiplayer world (the three rows hidden); `hasBug` = REPORT A BUG is on the
   panel; `hasHosting` = HOSTING is on the panel (the top row, where NEW GAME stands; everything below it one pitch lower);
   `hasSave` = the mod's SAVE GAME is on the panel (below HOSTING, or at the top without it; everything below it one pitch lower);
   `hasMultiplayer` = MULTIPLAYER is on the panel (one pitch below OPTIONS; EXIT GAME and everything below it one pitch lower);
   curPanelTop / curPanelHeight = the panel as it stands now. false (and *out untouched) when the rows are refused. */
inline bool Place(const KenshiRows& k, bool closeUp, bool hasBug, bool hasHosting, bool hasSave, bool hasMultiplayer, int curPanelTop, int curPanelHeight,
                  Placement* out)
{
    if (!RowsUsable(k)) return false;
    Placement p;
    p.pitch = k.saveGame - k.newGame;
    p.gap = k.resume - k.exitGame - p.pitch;
    const int step = p.pitch + p.gap;
    const int lift = closeUp ? k.options - k.newGame : 0;   /* the three rows' height, taken out */
    const int grow = hasBug ? step : 0;                     /* REPORT A BUG's row and its gap, put in */
    const int host = hasHosting ? p.pitch : 0;              /* HOSTING's row, put in at the top */
    const int down = host + (hasSave ? p.pitch : 0);        /* and SAVE GAME's below it */
    const int mp = hasMultiplayer ? p.pitch : 0;            /* MULTIPLAYER's row, put in below OPTIONS */
    p.hosting = k.newGame;
    p.save = k.newGame + host;
    p.newGame = k.newGame + down;
    p.saveGame = k.saveGame + down;
    p.loadGame = k.loadGame + down;
    p.options = k.options - lift + down;
    p.multiplayer = p.options + p.pitch;
    p.exitGame = k.exitGame - lift + down + mp;
    p.bug = p.exitGame + step;
    p.resume = k.resume - lift + grow + down + mp;
    p.panelHeight = k.panelHeight - lift + grow + down + mp;
    p.panelTop = CentredTop(curPanelTop, curPanelHeight, p.panelHeight);
    *out = p;
    return true;
}
/* The same placement with no SAVE GAME row of the mod's. */
inline bool Place(const KenshiRows& k, bool closeUp, bool hasBug, bool hasHosting, bool hasMultiplayer, int curPanelTop, int curPanelHeight, Placement* out)
{
    return Place(k, closeUp, hasBug, hasHosting, false, hasMultiplayer, curPanelTop, curPanelHeight, out);
}
/* The same placement with no MULTIPLAYER row either. */
inline bool Place(const KenshiRows& k, bool closeUp, bool hasBug, bool hasHosting, int curPanelTop, int curPanelHeight, Placement* out)
{
    return Place(k, closeUp, hasBug, hasHosting, false, false, curPanelTop, curPanelHeight, out);
}

}   /* namespace pausemenu */

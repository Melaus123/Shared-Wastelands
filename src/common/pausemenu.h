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
 * Every placement of Kenshi's rows and the mod's is computed from Kenshi's own positions (recorded before the mod's first change to the
 * menu) and the panel's CURRENT centre - so the answer is the same whichever caller asks first, and asking again on the same menu moves
 * nothing. A FOREIGN ROW (a button another mod put into the same column, IsForeignRow) keeps its order and its distance below the row it
 * stands under now, and the rows below it move down for it (MakeRoom); a menu that was arranged so is left as it is by the next
 * arranging. Pure integer arithmetic, no MyGUI; swept by src/coop-test.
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

/* ---- ROWS OF OTHER MODS ---- */

/* Every row the mod knows, in the order they stand on the menu (kRowSave is the mod's SAVE GAME, kRowSaveGame Kenshi's). */
enum
{
    kRowHosting = 0, kRowSave, kRowNewGame, kRowSaveGame, kRowLoadGame, kRowOptions, kRowMultiplayer, kRowExitGame, kRowBug, kRowResume,
    kRows
};
const int kMaxForeign = 16;   /* foreign rows given a place; any beyond these stay where their mod put them */

/* The menu as it stands before anything on it is hidden, shown or moved. */
struct MenuNow
{
    int top[kRows];
    bool seen[kRows];                /* on the panel and visible */
    int rowHeight;                   /* OPTIONS' height */
    int panelTop, panelHeight;
    int foreigns;
    int foreignTop[kMaxForeign], foreignHeight[kMaxForeign];
    int sideBottom;                  /* the lowest edge of the foreign buttons that are no rows and lie inside the panel; 0 = none */
};
inline void MenuNowClear(MenuNow* m)
{
    for (int i = 0; i < kRows; ++i) { m->top[i] = 0; m->seen[i] = false; }
    for (int i = 0; i < kMaxForeign; ++i) { m->foreignTop[i] = 0; m->foreignHeight[i] = 0; }
    m->rowHeight = 0; m->panelTop = 0; m->panelHeight = 0; m->foreigns = 0; m->sideBottom = 0;
}

/* A button parked away from the menu. The panel cuts off what lies outside it, so its mod does not want it seen: wholly above the panel,
   where no row ever comes to stand, or further down than a menu full of rows reaches. One that is below the panel by less is a row: it
   may have stood in a menu that was taller, or its mod did not grow the panel. Told by the pitch, not by the panel's height now, so
   arranging the menu does not change the answer. */
inline bool IsParked(int pitch, int top, int height) { return top + height <= 0 || top > (kRows + 2 * kMaxForeign) * pitch; }
/* A visible button on the panel that is none of the known rows is a foreign ROW when its centre lies in OPTIONS' column, it is at least
   half as wide as OPTIONS, between half a pitch and two pitches high and not parked. Any other foreign button is a side button: never
   moved. */
inline bool IsForeignRow(int optionsLeft, int optionsWidth, int pitch, int left, int top, int width, int height)
{
    const int centre2 = 2 * left + width;
    return pitch > 0 && centre2 >= 2 * optionsLeft && centre2 <= 2 * (optionsLeft + optionsWidth) && 2 * width >= optionsWidth
        && 2 * height >= pitch && height <= 2 * pitch && !IsParked(pitch, top, height);
}
/* The row pitch of a menu not recorded yet: the least step between two neighbours of NEW GAME .. EXIT GAME, so a foreign row between two
   of them does not count into it. 0 = the rows do not run downward. */
inline int PitchNow(const MenuNow& now)
{
    static const int kStep[5] = { kRowNewGame, kRowSaveGame, kRowLoadGame, kRowOptions, kRowExitGame };
    int pitch = 0;
    for (int i = 0; i < 4; ++i)
    {
        const int d = now.top[kStep[i + 1]] - now.top[kStep[i]];
        if (d <= 0) return 0;
        if (pitch == 0 || d < pitch) pitch = d;
    }
    return pitch;
}

/* The step between two neighbouring rows of Kenshi's without the foreign rows that stand between them: `step` as it is now, `off` how far
   the last foreign row reaches below the upper one beyond a row's height, `count` how many there are. A step that was not widened for
   them (what is left would be less than a pitch) is Kenshi's own. */
inline int StepWithout(int step, int off, int count, int pitch)
{
    if (step - off >= pitch) return step - off;
    if (step - count * pitch >= pitch) return step - count * pitch;
    return step;
}
/* Kenshi's rows and panel height as they are recorded before the mod's first change: as they stand, less the space foreign rows take. */
inline KenshiRows RecordRows(const MenuNow& now)
{
    static const int kRow[6] = { kRowNewGame, kRowSaveGame, kRowLoadGame, kRowOptions, kRowExitGame, kRowResume };
    int t[6];
    for (int i = 0; i < 6; ++i) t[i] = now.top[kRow[i]];
    int height = now.panelHeight;
    bool downward = true;
    for (int i = 0; i < 5; ++i) if (t[i + 1] <= t[i]) downward = false;
    if (now.foreigns > 0 && downward)
    {
        /* the foreign rows by the gap they stand in: 0..4 below that row, 5 below RESUME, 6 above NEW GAME */
        int count[7], off[7], first = 0, low = t[5] + now.rowHeight;
        for (int g = 0; g < 7; ++g) { count[g] = 0; off[g] = 0; }
        for (int f = 0; f < now.foreigns; ++f)
        {
            const int top = now.foreignTop[f], over = now.foreignHeight[f] - now.rowHeight;
            int g = 6;
            for (int i = 0; i < 6; ++i) if (t[i] <= top) g = i;
            const int reach = g == 6 ? 0 : top - t[g] + (over > 0 ? over : 0);
            if (g == 6 && (count[6] == 0 || top < first)) first = top;
            if (reach > off[g]) off[g] = reach;
            ++count[g];
            if (top + now.foreignHeight[f] > low) low = top + now.foreignHeight[f];
        }
        const int margin = now.panelHeight >= low ? now.panelHeight - low : now.panelHeight - t[5] - now.rowHeight;   /* below the lowest row; a panel not grown for a foreign row is Kenshi's */
        int pitch = 0;
        for (int i = 0; i < 4; ++i) if (count[i] == 0 && (pitch == 0 || t[i + 1] - t[i] < pitch)) pitch = t[i + 1] - t[i];
        for (int i = 0; i < 4 && pitch == 0; ++i) pitch = StepWithout(t[i + 1] - t[i], off[i], count[i], now.rowHeight);   /* a foreign row in every gap */
        int own[6];
        own[0] = count[6] > 0 && t[0] - first >= now.rowHeight ? (first > 0 ? first : 0) : t[0];   /* NEW GAME moved down for a row above it */
        for (int i = 0; i < 5; ++i)
        {
            int step = t[i + 1] - t[i];
            if (count[i] > 0 && i < 4) step = step < pitch ? step : pitch;
            else if (count[i] > 0) step = StepWithout(step, off[i], count[i], pitch);
            own[i + 1] = own[i] + step;
        }
        for (int i = 0; i < 6; ++i) t[i] = own[i];
        height = t[5] + now.rowHeight + margin;
    }
    KenshiRows k;
    k.newGame = t[0]; k.saveGame = t[1]; k.loadGame = t[2]; k.options = t[3]; k.exitGame = t[4]; k.resume = t[5];
    k.panelHeight = height;
    return k;
}

/* The place of a foreign row: the known row it stands under, and its distance below whatever stands right above it (0 = nothing does). */
const int kAboveAll = -1;      /* `row`: it stands above every known row */
const int kNotRecorded = -2;   /* `row`: its place before the mod's first change is not known, or its mod has moved it since the last arranging */
struct ForeignPlace { int row, away; };
/* The foreign rows' places on the menu as it stands, each under the nearest visible known row above it that `stays`; `place` in now's
   order, `order` = their indices from the top down. */
inline void ForeignPlaces(const MenuNow& now, const bool* stays, int* order, ForeignPlace* place)
{
    const int n = now.foreigns;
    for (int i = 0; i < n; ++i)
    {
        int at = i;
        for (; at > 0 && now.foreignTop[order[at - 1]] > now.foreignTop[i]; --at) order[at] = order[at - 1];
        order[at] = i;
    }
    for (int i = 0; i < n; ++i)
    {
        const int top = now.foreignTop[order[i]];
        int above = 0, row = kAboveAll;
        bool has = false;
        for (int r = 0; r < kRows; ++r)
        {
            if (!now.seen[r] || now.top[r] > top) continue;
            if (!has || now.top[r] > above) { above = now.top[r]; has = true; }
            if (stays[r] && (row < 0 || now.top[r] > now.top[row])) row = r;
        }
        if (i > 0 && (!has || now.foreignTop[order[i - 1]] > above)) { above = now.foreignTop[order[i - 1]]; has = true; }
        place[order[i]].row = row;
        place[order[i]].away = has ? top - above : 0;
    }
}

/* Room for the foreign rows in a placement made without them. Each belongs to the nearest visible known row above it that `stays` on the
   menu (none: it stands first) and keeps its order and its distance below whatever stands right above it now; one that would overlap that,
   or stands further below it than two pitches and the gap (the rows between closed up while it was hidden), gets one pitch. `was` (0 = none;
   in now's order) = the places recorded before the mod's first change, which count instead where they are known: a row that stood under one
   the mod hid goes back under it. Every known row below a foreign row moves down for it. The panel reaches Kenshi's margin below the lowest row and always holds
   the side buttons that were inside it; its top does not go above the screen's top. The current tops decide, not an earlier
   placement, so what another mod moved meanwhile counts. With no foreign button that needs room the placement is unchanged.
   foreignTop gets each foreign row's new top, in now's order. */
inline void MakeRoom(const KenshiRows& k, const MenuNow& now, const bool* stays, const ForeignPlace* was, Placement* p, int* foreignTop)
{
    int height = p->panelHeight;
    const int n = now.foreigns;
    if (n > 0)
    {
        int* const slot[kRows] = { &p->hosting, &p->save, &p->newGame, &p->saveGame, &p->loadGame, &p->options, &p->multiplayer, &p->exitGame, &p->bug, &p->resume };
        int order[kMaxForeign];   /* from the top down */
        ForeignPlace place[kMaxForeign];
        ForeignPlaces(now, stays, order, place);
        for (int f = 0; f < n && was != 0; ++f)
        {
            if (was[f].row == kNotRecorded) continue;
            place[f] = was[f];
            while (place[f].row >= 0 && !stays[place[f].row]) --place[f].row;   /* that row is not shown now: the one before it */
        }
        int margin = k.panelHeight - k.resume - now.rowHeight, shift = 0, resumeShift = 0, low = 0;
        if (margin < 0) margin = 0;
        for (int r = kAboveAll; r < kRows; ++r)   /* kAboveAll: the foreign rows that stand first */
        {
            if (r >= 0 && !stays[r]) continue;
            int prevTop = 0, prevHeight = 0, from = 0;
            bool any = false;
            if (r >= 0)
            {
                *slot[r] += shift;
                if (r == kRowResume) resumeShift = shift;
                from = prevTop = *slot[r];
                prevHeight = now.rowHeight;
            }
            for (int i = 0; i < n; ++i)
            {
                const int f = order[i], over = prevHeight > now.rowHeight ? prevHeight - now.rowHeight : 0, away = place[f].away;
                if (place[f].row != r) continue;
                int top = prevTop + (away < prevHeight || away > 2 * p->pitch + p->gap + over ? p->pitch + over : away);
                if (r < 0 && !any)
                {
                    int lead = 0;
                    while (lead < kRows - 1 && !stays[lead]) ++lead;
                    from = top = *slot[lead];
                }
                foreignTop[f] = top;
                any = true;
                prevTop = top;
                prevHeight = now.foreignHeight[f];
                if (top + prevHeight + margin > low) low = top + prevHeight + margin;
            }
            if (any) shift += prevTop - from + (prevHeight > now.rowHeight ? prevHeight - now.rowHeight : 0) + (r < 0 ? p->pitch : 0);
        }
        height += stays[kRowResume] ? resumeShift : shift;
        if (low > height) height = low;
    }
    if (now.sideBottom > height) height = now.sideBottom;
    if (n == 0 && height == p->panelHeight) return;
    p->panelHeight = height;
    p->panelTop = CentredTop(now.panelTop, now.panelHeight, height);
    if (p->panelTop < 0) p->panelTop = 0;
}

/* Place for the menu as it stands, foreign rows and all: what an open of a multiplayer world's (or a switched-off game's) menu applies. */
inline bool PlaceMenu(const KenshiRows& k, const MenuNow& now, bool closeUp, bool hasBug, bool hasHosting, bool hasSave, bool hasMultiplayer,
                      Placement* out, int* foreignTop)
{
    Placement p;
    if (!Place(k, closeUp, hasBug, hasHosting, hasSave, hasMultiplayer, now.panelTop, now.panelHeight, &p)) return false;
    bool stays[kRows];
    stays[kRowHosting] = hasHosting; stays[kRowSave] = hasSave; stays[kRowMultiplayer] = hasMultiplayer; stays[kRowBug] = hasBug;
    stays[kRowNewGame] = stays[kRowSaveGame] = stays[kRowLoadGame] = !closeUp;
    stays[kRowOptions] = now.seen[kRowOptions]; stays[kRowExitGame] = now.seen[kRowExitGame]; stays[kRowResume] = now.seen[kRowResume];
    MakeRoom(k, now, stays, 0, &p, foreignTop);
    *out = p;
    return true;
}
/* kPutBack on a menu that holds foreign rows: Kenshi's rows and panel as recorded (panelTop included), with room for the foreign rows.
   `shown` = NEW GAME, SAVE GAME, LOAD GAME shown before the mod's first change; `was` = the foreign rows' places then (MakeRoom). */
inline bool PlacePutBack(const KenshiRows& k, int kenshiPanelTop, const MenuNow& now, const bool* shown, const ForeignPlace* was, Placement* out,
                         int* foreignTop)
{
    Placement p;
    if (!Place(k, false, false, false, false, false, kenshiPanelTop, k.panelHeight, &p)) return false;
    bool stays[kRows];
    stays[kRowHosting] = stays[kRowSave] = stays[kRowMultiplayer] = stays[kRowBug] = false;
    stays[kRowNewGame] = shown[0]; stays[kRowSaveGame] = shown[1]; stays[kRowLoadGame] = shown[2];
    stays[kRowOptions] = now.seen[kRowOptions]; stays[kRowExitGame] = now.seen[kRowExitGame]; stays[kRowResume] = now.seen[kRowResume];
    MenuNow kenshi = now;   /* the panel grows around Kenshi's own centre */
    kenshi.panelTop = kenshiPanelTop;
    kenshi.panelHeight = k.panelHeight;
    MakeRoom(k, kenshi, stays, was, &p, foreignTop);
    *out = p;
    return true;
}

}   /* namespace pausemenu */

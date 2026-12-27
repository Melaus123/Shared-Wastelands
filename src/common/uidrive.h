/* uidrive.h - pp1 (player-path-plan section 1a): THE NAME TABLE of the TEST-ONLY UI driver verbs.

   `uiclick <name>`, `uipick <list> <row text>`, `uitype <field> <text>` and `uistate` drive the REAL panel and the Kenshi title
   buttons through their own handlers (ui.cpp UiDriveCommand): a click fires the widget's own eventMouseButtonClick delegate, a
   pick sets the list's selected row and fires its own eventListChangePosition, a type sets the box's caption and fires its own
   eventEditTextChange - and the panel then reads the box through the same UiTextOf / CfgSanitiseTyped path a keypress feeds.
   A hidden or disabled widget (itself or any parent) is REFUSED, because a player's mouse could not reach it either.

   This header is PURE (no MyGUI, no Windows): the friendly name -> widget name table and the argument split, so the offline
   suite (src/coop-test/test_main.cpp) can pin every row. The widget names are ui.cpp's UiNames strings; the suite asserts each
   row literally, and a row whose widget is not on screen logs `REFUSED - not found` in the game rather than guessing.
   `engine:<LayoutSuffix>` names one of KENSHI'S OWN widgets by the suffix after its layout prefix (the same match the U3 column
   code uses, ui.cpp NameCarriesLayoutSuffix), e.g. `engine:NewGameButton`. T-903: `uiclick point:<x>,<y>` is a real mouse
   click at a screen point through MyGUI's own input (another mod's window, which has no name we know). C++03, header-only. */
#ifndef COOP_UIDRIVE_H
#define COOP_UIDRIVE_H

#include <string>
#include <cstring>
#include <cstddef>

namespace coopui {

enum UiDriveKind { kDriveButton = 1, kDriveList = 2, kDriveEdit = 3,
                   kDriveWindowClose = 4,   /* T-220: the panel window's title-bar X (its own eventWindowButtonPressed "close") */
                   kDriveEscape = 5,        /* T-220: the engine's ESC arm at the title (TitleScreen::closeTheOtherBits) */
                   kDriveTab = 6 };         /* p47d: a tab of a tab control - the tab whose page holds w1 (the PLAYERS tab) */

/* One friendly name. `w2` is a second widget for a name the player sees as ONE control that the panel builds twice (BACK:
   the Host / Join / Hosting screens' Back and the Multiplayer screen's own Back - only one is ever visible); the driver takes
   the first of the two that is visible. */
struct UiDriveName { const char* name; int kind; const char* w1; const char* w2; const char* caption; };
/* pp1b (review 2026-09-27): `caption` = the text the button must READ for this name to press it (0 = any) - the one dialog
   confirm button reads CREATE, DELETE WORLD, RESET WORLD or DELETE PROFILE, and `create` must never press a delete. */

inline const UiDriveName* UiDriveTable(size_t* count)
{
    static const UiDriveName t[] = {
        /* the title screen's MULTIPLAYER button (ours) */
        { "multiplayer",   kDriveButton, "CoopMultiplayerButton", 0 },
        /* the Multiplayer screen */
        { "host",          kDriveButton, "CoopModeHost",          0 },
        { "join",          kDriveButton, "CoopModeJoin",          0 },
        /* the action button: HOST on Host a game, JOIN on Join a game */
        { "go",            kDriveButton, "CoopGoBtn",             0 },
        { "hostgo",        kDriveButton, "CoopGoBtn",             0 },
        { "joingo",        kDriveButton, "CoopGoBtn",             0 },
        { "back",          kDriveButton, "CoopCloseBtn",          "CoopLandBackBtn" },
        { "paste",         kDriveButton, "CoopPasteBtn",          0 },
        { "copy",          kDriveButton, "CoopCopyAddrBtn",       0 },
        /* T-510: HOSTING's INTERNET ADDRESS row - SHOW / HIDE (one button) and its own COPY */
        { "hostaddrshow",  kDriveButton, "SWNetAddrShowBtn",      0 },
        { "hosting",       kDriveButton, "SWHostingPauseButton",  0 },   /* T-524: HOSTING on the host's pause menu */
        /* T-1154: MULTIPLAYER on the pause menu (a multiplayer world) and its window: the three tick boxes, their three labels (a
           click on the words ticks the box), DONE - ui.cpp kMultiplayerButtonName, kMpTickName, kMpLabelName, kMpDoneName */
        { "pausemultiplayer",  kDriveButton, "SWMultiplayerPauseButton",       0 },
        { "tagplayer",         kDriveButton, "SWMultiplayerTagPlayer",         0 },
        { "tagcharacter",      kDriveButton, "SWMultiplayerTagCharacter",      0 },
        { "tagfaction",        kDriveButton, "SWMultiplayerTagFaction",        0 },
        { "tagplayerlabel",    kDriveButton, "SWMultiplayerTagPlayerLabel",    0 },
        { "tagcharacterlabel", kDriveButton, "SWMultiplayerTagCharacterLabel", 0 },
        { "tagfactionlabel",   kDriveButton, "SWMultiplayerTagFactionLabel",   0 },
        { "tagsdone",          kDriveButton, "SWMultiplayerDone",              0 },
        { "mpgameoptions",     kDriveButton, "SWMultiplayerGameOptions",       0 },   /* GAME OPTIONS, left of DONE: screen 6 for this world */
        { "hostaddrcopy",  kDriveButton, "SWNetAddrCopyBtn",      0 },
        { "hostvpncopy",   kDriveButton, "SWVpnAddrCopyBtn",      0 },   /* T-631: the RADMIN / HAMACHI ADDRESS row's COPY */
        { "hostpwshow",    kDriveButton, "SWHostPwShowBtn",       0 },   /* T-290: HOST GAME's PASSWORD row SHOW / HIDE (one button) */
        { "startinc",      kDriveButton, "SWStartIncBtn",         0 },   /* T-1096: the profile window's START WITH row, next choice */
        { "startdec",      kDriveButton, "SWStartDecBtn",         0 },   /* T-1096: the profile window's START WITH row, previous choice */
        /* JOIN GAME's friends list REFRESH; HOSTING's INVITE FRIENDS; INVITE FRIENDS' INVITE and its BACK (the panel's one BACK) */
        { "refresh",       kDriveButton, "SWFriendRefreshBtn",    0 },
        { "invitefriends", kDriveButton, "SWInviteOpenBtn",       0 },
        { "invite",        kDriveButton, "SWInviteSendBtn",       0 },
        { "inviteback",    kDriveButton, "CoopCloseBtn",          0 },
        /* Host a game: the worlds list's buttons and the New world / Delete world? dialog */
        { "newworld",      kDriveButton, "CoopNewWorldBtn",       0 },
        { "deleteworld",   kDriveButton, "CoopDeleteWorldBtn",    0 },
        { "resetworld",    kDriveButton, "SWResetWorldBtn",       0 },
        { "renameworld",   kDriveButton, "SWRenameWorldBtn",      0 },   /* T-1505: HOST GAME's RENAME WORLD */
        { "renameok",      kDriveButton, "CoopDlgOkBtn",          0, "RENAME" },   /* T-1505: RENAME WORLD's RENAME, pressed only while it reads that */
        /* HOST GAME's SAVES, the list window's LOAD and DELETE, and the two questions' LOAD and DELETE - each question's button pressed only
           while it reads that (CANCEL is `cancel`, BACK is `back`) */
        { "saves",         kDriveButton, "SWSavesBtn",            0 },
        { "saveload",      kDriveButton, "SWSaveLoadBtn",         0 },
        { "savedelete",    kDriveButton, "SWSaveDeleteBtn",       0 },
        { "loadsaveok",    kDriveButton, "CoopDlgOkBtn",          0, "LOAD" },
        { "deletesaveok",  kDriveButton, "CoopDlgOkBtn",          0, "DELETE" },
        { "savegame",      kDriveButton, "SWSaveGamePauseButton", 0 },   /* SAVE GAME on the host's pause menu (pausemenu::kSaveButtonName) */
        /* the RESET WORLD? dialog's CANCEL and RESET WORLD - each pressed only while it reads that - and its keep-buildings tick box */
        { "resetcancel",   kDriveButton, "CoopDlgCancelBtn",      0, "CANCEL" },
        { "resetok",       kDriveButton, "CoopDlgOkBtn",          0, "RESET" },   /* T-1383 fold: the approved page v3's confirm word */
        { "resetkeep",     kDriveButton, "SWResetKeepTick",       0 },
        { "resetdead",     kDriveButton, "SWResetDeadTick",       0 },   /* T-1383: "Keep named characters who died" */
        { "resetrel",      kDriveButton, "SWResetRelTick",        0 },   /* T-1383: "Keep how the factions feel about each other" */
        /* T-1383: IMPORT FROM SINGLE PLAYER's creator tick boxes (shown only for the world's first profile) and its IMPORT (only while
           it reads that) */
        { "impdead",       kDriveButton, "SWImpDeadTick",         0 },
        { "imprel",        kDriveButton, "SWImpRelTick",          0 },
        { "impok",         kDriveButton, "CoopDlgOkBtn",          0, "IMPORT" },
        /* HOST GAME's "Keep this world running for others" tick box, and the STOP WORLD? dialog's STOP WORLD - pressed only while it
           reads that, so a world that is no longer running (DELETE WORLD? in its place) is never deleted by it */
        { "keeprun",       kDriveButton, "SWKeepRunTick",         0 },
        { "stopok",        kDriveButton, "CoopDlgOkBtn",          0, "STOP WORLD" },
        { "options",      kDriveButton, "CoopGameOptionsBtn",    0 },
        { "optdefaults",   kDriveButton, "CoopOptDefaultsBtn",    0 },
        { "optdone",       kDriveButton, "CoopOptDoneBtn",        0 },
        { "dlgok",         kDriveButton, "CoopDlgOkBtn",          0 },            /* the dialog's confirm, whatever it reads */
        { "create",        kDriveButton, "CoopDlgOkBtn",          0, "CREATE" },  /* only while it reads CREATE (new world / profile) */
        { "cancel",        kDriveButton, "CoopDlgCancelBtn",      "CoopCloseBtn", "CANCEL" },   /* T-201 N1: also BACK while it reads CANCEL (a HOST / JOIN in progress) */
        { "boxok",         kDriveButton, "CoopNoticeOk",          0 },            /* T-201 N1: the error box's OK (CAN'T HOST / CAN'T JOIN) */
        { "boxadmin",      kDriveButton, "CoopNoticeAdmin",       0 },            /* T-247 (owner 1692): the MODS DON'T MATCH box's JOIN AS ADMIN */
        { "boxorder",      kDriveButton, "CoopNoticeOrder",       0 },            /* T-1375: the MODS DON'T MATCH box's PUT MY MODS IN THE WORLD'S ORDER */
        { "boxyes",        kDriveButton, "CoopNoticeYes",         0 },            /* T-1375: the MOD ORDER box's YES (its NO is boxok) */
        { "opttabd",       kDriveButton, "CoopOptTab3",           0 },            /* T-1375: GAME OPTIONS' fourth tab, MODS */
        { "modsorder",     kDriveButton, "SWOptModsOrder",        0 },            /* T-1375: GAME OPTIONS' MODS tab's PUT MY MODS IN THE WORLD'S ORDER */
        { "modsyes",       kDriveButton, "SWOptModsYes",          0 },            /* the MODS tab's question box's YES (WORLD'S MODS / MOD ORDER) */
        { "modsno",        kDriveButton, "SWOptModsNo",           0 },            /* ... its NO (OK on the after-YES MOD ORDER box) */
        { "modsaskno",     kDriveButton, "SWModsAskNo",           0 },            /* the mods question, on HOST GAME or in the world - NO, YES, its tick box */
        { "modsaskyes",    kDriveButton, "SWModsAskYes",          0 },
        { "modsasktick",   kDriveButton, "SWModsAskTick",         0 },
        /* T-290: PASSWORD REQUIRED's own JOIN and CANCEL (a JOIN refused for its password) */
        { "pwjoin",        kDriveButton, "SWPwJoinBtn",           0 },
        { "pwcancel",      kDriveButton, "SWPwCancelBtn",         0 },
        /* Hosting and Your profiles */
        { "chooseprofile", kDriveButton, "CoopChooseProfileBtn",  0 },
        { "play",          kDriveButton, "CoopProfPlayBtn",       0 },
        { "select",        kDriveButton, "CoopProfPlayBtn",       0, "SELECT" },  /* T-201 PP6': PROFILES' main button while CHANGE opened it */
        { "changeprofile", kDriveButton, "CoopHostProfChangeBtn", 0 },            /* T-201 PP6': HOST GAME's PROFILE row CHANGE */
        { "newprofile",    kDriveButton, "CoopProfNewBtn",        0 },
        { "deleteprofile", kDriveButton, "CoopProfDeleteBtn",     0 },
        /* in a world: the host-left window's EXIT GAME */
        { "exitgame",      kDriveButton, "CoopHostLeftExit",      0 },
        /* T-1462: in a multiplayer world, the Level Editor window's 'Regenerate sector' and 'Close' */
        { "edregen",       kDriveButton, "SWLevelEditorRegen",    0 },
        { "edclose",       kDriveButton, "SWLevelEditorClose",    0 },
        /* ... an admin's 'Delete building', and its question's 'Cancel' and 'Delete' */
        { "eddelete",      kDriveButton, "SWLevelEditorDelete",   0 },
        { "edaskno",       kDriveButton, "SWLevelEditorAskNo",    0 },
        { "edaskyes",      kDriveButton, "SWLevelEditorAskYes",   0 },
        /* T-220: GAME OPTIONS - its three tabs (a DIFFICULTY, b WORLD, c CO-OP) and each shown row's < / > (rows a..i = slots 0..8
           of the tab on screen, top to bottom) */
        { "opttaba",       kDriveButton, "CoopOptTab0",           0 },
        { "opttabb",       kDriveButton, "CoopOptTab1",           0 },
        { "opttabc",       kDriveButton, "CoopOptTab2",           0 },
        { "optdeca",       kDriveButton, "CoopOptDec0",           0 },
        { "optdecb",       kDriveButton, "CoopOptDec1",           0 },
        { "optdecc",       kDriveButton, "CoopOptDec2",           0 },
        { "optdecd",       kDriveButton, "CoopOptDec3",           0 },
        { "optdece",       kDriveButton, "CoopOptDec4",           0 },
        { "optdecf",       kDriveButton, "CoopOptDec5",           0 },
        { "optdecg",       kDriveButton, "CoopOptDec6",           0 },
        { "optdech",       kDriveButton, "CoopOptDec7",           0 },
        { "optdeci",       kDriveButton, "CoopOptDec8",           0 },
        { "optinca",       kDriveButton, "CoopOptInc0",           0 },
        { "optincb",       kDriveButton, "CoopOptInc1",           0 },
        { "optincc",       kDriveButton, "CoopOptInc2",           0 },
        { "optincd",       kDriveButton, "CoopOptInc3",           0 },
        { "optince",       kDriveButton, "CoopOptInc4",           0 },
        { "optincf",       kDriveButton, "CoopOptInc5",           0 },
        { "optincg",       kDriveButton, "CoopOptInc6",           0 },
        { "optinch",       kDriveButton, "CoopOptInc7",           0 },
        { "optinci",       kDriveButton, "CoopOptInc8",           0 },
        /* T-1202: the tenth row (the MULTIPLAYER tab's IMPORT INCLUDES RESEARCH) - its < and > (ui.cpp kActOptDec9 / kActOptInc9) */
        { "optdecj",       kDriveButton, "CoopOptDec9",           0 },
        { "optincj",       kDriveButton, "CoopOptInc9",           0 },
        /* T-556: each shown row's tick box (rows a..i as above; MULTIPLAYER's RESURRECTION is row e) */
        { "optticka",      kDriveButton, "CoopOptTick0",          0 },
        { "opttickb",      kDriveButton, "CoopOptTick1",          0 },
        { "opttickc",      kDriveButton, "CoopOptTick2",          0 },
        { "opttickd",      kDriveButton, "CoopOptTick3",          0 },
        { "optticke",      kDriveButton, "CoopOptTick4",          0 },
        { "opttickf",      kDriveButton, "CoopOptTick5",          0 },
        { "opttickg",      kDriveButton, "CoopOptTick6",          0 },
        { "opttickh",      kDriveButton, "CoopOptTick7",          0 },
        { "optticki",      kDriveButton, "CoopOptTick8",          0 },
        { "opttickj",      kDriveButton, "CoopOptTick9",          0 },   /* T-1202: the tenth row's tick box */
        /* T-1392: the eleventh row (the MULTIPLAYER tab while MENUS AND BUILDING is shown: IMPORT INCLUDES RESEARCH moves there) */
        { "optdeck",       kDriveButton, "CoopOptDec10",          0 },
        { "optinck",       kDriveButton, "CoopOptInc10",          0 },
        { "opttickk",      kDriveButton, "CoopOptTick10",         0 },
        /* T-1550: the twelfth row (the MULTIPLAYER tab while MENUS AND BUILDING and LOADING AREAS are shown) */
        { "optdecl",       kDriveButton, "CoopOptDec11",          0 },
        { "optincl",       kDriveButton, "CoopOptInc11",          0 },
        { "opttickl",      kDriveButton, "CoopOptTick11",         0 },
        /* T-220: the panel's two close routes that are not a button of ours - the title-bar X and the Escape key */
        { "close",         kDriveWindowClose, "CoopPanel",         0 },
        { "escape",        kDriveEscape,      "CoopPanel",         0 },
        /* the two lists */
        { "worlds",        kDriveList,   "CoopWorldList",         0 },
        { "profiles",      kDriveList,   "CoopProfList",          0 },
        { "savelist",      kDriveList,   "SWSaveList",            0 },   /* SAVES OF <WORLD>: a row by its MADE text */
        { "friends",       kDriveList,   "SWFriendList",          0 },   /* JOIN GAME's friends list: a row by the friend's name */
        { "invitelist",    kDriveList,   "SWInviteList",          0 },   /* INVITE FRIENDS' list: a row by the friend's name */
        /* the typed boxes (New world and New profile share the one dialog box) */
        { "name",          kDriveEdit,   "CoopNameEdit",          0 },   /* T-201 N1b: PLAYER NAME - ONE box, on HOST GAME and JOIN GAME */
        { "address",       kDriveEdit,   "CoopJoinAddrEdit",      0 },
        { "port",          kDriveEdit,   "CoopHostPortEdit",      0 },
        { "joinport",      kDriveEdit,   "CoopJoinPortEdit",      0 },   /* T-793: JOIN BY ADDRESS's PORT box */
        { "worldname",     kDriveEdit,   "CoopDlgNameEdit",       0 },
        { "profilename",   kDriveEdit,   "CoopDlgNameEdit",       0 },
        { "fee",           kDriveEdit,   "SWOptFeeEdit",          0 },   /* T-556: GAME OPTIONS' RESURRECTION FEE box */
        { "password",      kDriveEdit,   "SWPwEdit",              0 },   /* T-290: PASSWORD REQUIRED's box (UiDriveTypedHidden) */
        { "hostpassword",  kDriveEdit,   "SWHostPwEdit",          0 },   /* T-290: HOST GAME's PASSWORD box (UiDriveTypedHidden) */
        /* p47d (owner 938): the PLAYERS tab (playerstab.cpp), the team flow a player takes - the tab in Kenshi's management window
           (the tab whose page holds the table), the table (`uipick players <name>` or `uipick players slot <n>`), INVITE TO FACTION
           (the bottom line's right button, only while it reads that) and the FACTION INVITATION box's ACCEPT / DECLINE (its right /
           left button, only while they read that - the same two buttons read LEAVE / CANCEL, REMOVE / CANCEL ... on other boxes) */
        { "playerstab",     kDriveTab,    "SWPlayersList",        0 },
        { "invitefaction",  kDriveButton, "SWPlayersRightActBtn", 0, "INVITE TO FACTION" },
        { "factionaccept",  kDriveButton, "SWFactionBoxRightBtn", 0, "ACCEPT" },
        { "factiondecline", kDriveButton, "SWFactionBoxLeftBtn",  0, "DECLINE" },
        { "players",        kDriveList,   "SWPlayersList",        0 },
        /* the bug report window (bugreport.cpp): REPORT A BUG on the title screen, or in the Esc menu */
        { "bugreport",     kDriveButton, "BugReportTitleButton",  "BugReportPauseButton" },
        { "bugsend",       kDriveButton, "BugReportSend",         0 },
        { "bugcancel",     kDriveButton, "BugReportCancel",       0 },
        { "bugok",         kDriveButton, "BugReportSentOk",       0 },
        { "bugback",       kDriveButton, "BugReportFailBack",     0 },
        { "bugretry",      kDriveButton, "BugReportFailRetry",    0 },
        { "bugtext",       kDriveEdit,   "BugReportText",         0 },
        /* T-1395 (owner 1732 a): the controls no run had pressed - GAME OPTIONS' USE MY MODS FOR THIS WORLD; the PLAYERS tab's MESSAGE,
           GIVE <characters>, GIVE MONEY and MAKE / REMOVE ADMIN, the boxes they open and the offer box (each button pressed only while it
           reads its word); the chat's typing line, and chatsend, the Enter in it (chatlogin = the same box for a typed /login, its text never logged); the MULTIPLAYER
           window's ADMIN PASSWORD box and SHOW; the in-world boxes' OK; the save list of IMPORT FROM SINGLE PLAYER */
        { "optusemods", kDriveButton, "SWOptModsUse", 0 },
        { "playermsg", kDriveButton, "SWPlayersMessageBtn", 0 },
        { "givechars", kDriveButton, "SWPlayersGiveCharsBtn", 0 },
        { "giveok", kDriveButton, "SWFactionBoxLeftBtn", 0, "GIVE" },
        { "giveaccept", kDriveButton, "SWFactionBoxLeftBtn", 0, "ACCEPT" },
        { "giverefuse", kDriveButton, "SWFactionBoxRightBtn", 0, "REFUSE" },
        { "givemoney", kDriveButton, "SWPlayersGiveMoneyBtn", 0 },
        { "moneysend", kDriveButton, "SWFactionBoxRightBtn", 0, "SEND" },
        { "makeadmin", kDriveButton, "SWPlayersAdminBtn", 0 },
        /* an admin's KICK and BAN in the PLAYERS tab, and the right button of the box each opens, only while it reads that word */
        { "kick", kDriveButton, "SWPlayersKickBtn", 0 },
        { "ban", kDriveButton, "SWPlayersBanBtn", 0 },
        { "kickok", kDriveButton, "SWFactionBoxRightBtn", 0, "KICK" },
        { "banok", kDriveButton, "SWFactionBoxRightBtn", 0, "BAN" },
        { "chatsend", kDriveButton, "SWChatEdit", 0 },   /* no button: its Enter (UiDriveSendsLine) */
        { "adminpwshow", kDriveButton, "SWMultiplayerAdminPwShow", 0 },
        { "joinrefuseok", kDriveButton, "SWJoinRefuseOk", 0 },
        { "resetboxok", kDriveButton, "SWResetBoxOk", 0 },
        { "wentbackok", kDriveButton, "SWWentBackOk", 0 },   /* the line a player sees after the world was set back to a save: its OK */
        { "modswarnok", kDriveButton, "CoopModsWarnOk", 0 },
        /* the FALLEN tab's list, BRING BACK and REMOVE with the box they open, and the trade window's ACCEPT and CANCEL */
        { "fallentab", kDriveTab, "SWFallenList", 0 },
        { "fallen", kDriveList, "SWFallenList", 0 },
        { "fallenbring", kDriveButton, "SWFallenBringBtn", 0 },
        { "fallenremove", kDriveButton, "SWFallenRemoveBtn", 0 },
        { "fallenok", kDriveButton, "SWFallenBringOkBtn", 0 },
        { "fallencancel", kDriveButton, "SWFallenCancelBtn", 0 },
        { "tradeaccept", kDriveButton, "SWTradeAcceptBtn", 0 },
        { "tradecancel", kDriveButton, "SWTradeCancelBtn", 0 },
        { "imports", kDriveList, "SWImpList", 0 },
        { "chat", kDriveEdit, "SWChatEdit", 0 },
        { "chatlogin", kDriveEdit, "SWChatEdit", 0 },
        { "moneyamount", kDriveEdit, "SWGiveMoneyAmount", 0 },
        { "adminpassword", kDriveEdit, "SWMultiplayerAdminPwEdit", 0 },
    };
    if (count != 0) *count = sizeof(t) / sizeof(t[0]);
    return t;
}

/* T-1401 2c (F1287 review): 1 for a click that SENDS a bug report - SEND, and TRY AGAIN (which posts the report again). The driver
   refuses it on a game whose cfg has no TEST-ONLY bugrelay=test / test503 / test404, so a test run never posts to the real report
   service (Discord); the test tools give every bench game bugrelay=test (write-cfg.ps1). A player's own mouse is never refused. */
inline int UiDriveSendsReport(const std::string& name)
{
    return (name == "bugsend" || name == "bugretry") ? 1 : 0;
}

/* 1 for a "button" that is the Enter in a typing line: the driver raises the line's own accept event, not a click. */
inline int UiDriveSendsLine(const std::string& name) { return name == "chatsend" ? 1 : 0; }

/* The row for `name` of `kind`, or 0. Exact, case-sensitive: the harness writes lower case. */
inline const UiDriveName* UiDriveFind(const std::string& name, int kind)
{
    size_t n = 0;
    const UiDriveName* t = UiDriveTable(&n);
    for (size_t i = 0; i < n; ++i)
        if (t[i].kind == kind && name == t[i].name) return &t[i];
    return 0;
}

/* The engine layout suffix of `engine:<Suffix>`: 1..48 of [A-Za-z0-9]; 0 when `name` is not that shape. */
inline int UiDriveEngineName(const std::string& name, std::string* suffix)
{
    static const char kPre[] = "engine:";
    const size_t pre = sizeof(kPre) - 1;
    if (name.size() <= pre || name.size() > pre + 48 || name.compare(0, pre, kPre) != 0) return 0;
    for (size_t i = pre; i < name.size(); ++i)
    {
        const char c = name[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) return 0;
    }
    if (suffix != 0) *suffix = name.substr(pre);
    return 1;
}

/* T-906 (T1348 / T1349: Kenshi's management window, opened for the PLAYERS tab, stays over the in-game menu's EXIT GAME and the
   driver had no way to close it) - `uiclick closewindow:<LayoutSuffix>`: the engine widget whose name ends in _<LayoutSuffix> (the
   `engine:` match), its nearest MyGUI Window ancestor, and that window's own eventWindowButtonPressed "close" - the event its X raises
   (ui.cpp UiDriveCloseWindowFire). The suffix is 1..48 of [A-Za-z0-9], as engine:. UiDriveCloseWindowLike: it starts with
   `closewindow:`. 1 (and the suffix) when `name` is that shape, else 0. */
inline int UiDriveCloseWindowLike(const std::string& name) { return name.compare(0, 12, "closewindow:") == 0 ? 1 : 0; }
inline int UiDriveCloseWindowName(const std::string& name, std::string* suffix)
{
    if (UiDriveCloseWindowLike(name) == 0) return 0;
    return UiDriveEngineName("engine:" + name.substr(12), suffix);
}

/* T-903 (T1343: RE_Kenshi 0.3.5's own settings window opens over the title and covers MULTIPLAYER; a player closes it with its
   X, a widget that is neither ours nor an engine: layout name) - `uiclick point:<x>,<y>`: a mouse click at screen pixels x, y
   (the game window's client area, MyGUI's own coordinates), delivered through MyGUI's InputManager as the player's mouse is
   (ui.cpp UiDrivePointFire). Each number is 1..5 decimal digits and at most kDrivePointMax; no sign, no blank, nothing after
   the second number. 1 (and the two numbers) when `name` is that shape, else 0. UiDrivePointLike: it starts with `point:`. */
const int kDrivePointMax = 16383;
inline int UiDrivePointLike(const std::string& name) { return name.compare(0, 6, "point:") == 0 ? 1 : 0; }
inline int UiDrivePointName(const std::string& name, int* x, int* y)
{
    if (UiDrivePointLike(name) == 0) return 0;
    int v[2] = { 0, 0 };
    size_t i = 6;
    for (int k = 0; k < 2; ++k)
    {
        size_t digits = 0;
        while (i < name.size() && name[i] >= '0' && name[i] <= '9')
        {
            if (++digits > 5) return 0;
            v[k] = v[k] * 10 + (name[i] - '0');
            ++i;
        }
        if (digits == 0 || v[k] > kDrivePointMax) return 0;
        if (k == 0)
        {
            if (i >= name.size() || name[i] != ',') return 0;
            ++i;
        }
    }
    if (i != name.size()) return 0;
    if (x != 0) *x = v[0];
    if (y != 0) *y = v[1];
    return 1;
}

/* T-1622 (owner 2150: the REPORT A BUG window's size grip) - TEST-ONLY `uiclick drag:<x1>,<y1>,<x2>,<y2>`: a REAL mouse drag through
   MyGUI's InputManager, as `point:` clicks (ui.cpp UiDriveDragFire): a move to x1,y1, the left button pressed there, kDriveDragMoves
   moves in even steps to x2,y2 with the button held (MyGUI raises the pressed widget's eventMouseDrag on each), the release at x2,y2.
   Each point is a `point:` point (1..5 digits, at most kDrivePointMax, no sign, no blank). 1 (and the four numbers) when `name` is
   that shape, else 0. UiDriveDragLike: it starts with `drag:`. */
const int kDriveDragMoves = 8;
inline int UiDriveDragLike(const std::string& name) { return name.compare(0, 5, "drag:") == 0 ? 1 : 0; }
inline int UiDriveDragName(const std::string& name, int* x1, int* y1, int* x2, int* y2)
{
    if (UiDriveDragLike(name) == 0) return 0;
    const size_t c1 = name.find(',', 5);
    if (c1 == std::string::npos) return 0;
    const size_t c2 = name.find(',', c1 + 1);
    if (c2 == std::string::npos) return 0;
    int a = 0, b = 0, c = 0, d = 0;
    if (UiDrivePointName("point:" + name.substr(5, c2 - 5), &a, &b) == 0) return 0;
    if (UiDrivePointName("point:" + name.substr(c2 + 1), &c, &d) == 0) return 0;
    if (x1 != 0) *x1 = a;
    if (y1 != 0) *y1 = b;
    if (x2 != 0) *x2 = c;
    if (y2 != 0) *y2 = d;
    return 1;
}
/* The k-th (1..n) of n even steps from x1,y1 to x2,y2; the n-th is x2,y2 exactly. */
inline void UiDriveDragStep(int x1, int y1, int x2, int y2, int k, int n, int* x, int* y)
{
    if (n < 1) n = 1;
    if (k < 0) k = 0;
    if (k > n) k = n;
    *x = x1 + (x2 - x1) * k / n;
    *y = y1 + (y2 - y1) * k / n;
}

/* T-1622 (owner 2149: the report box holds kDescMaxChars) - TEST-ONLY `uitype bugtext fill:<n>`: the box emptied, then n characters
   of numbered lines KEYED into it one by one through MyGUI's InputManager, as a player's keystrokes reach it (ui.cpp
   UiDriveFillKeys), so the box's own length limit and line breaks apply as for typing. Only for the bugtext box; n is 1..5 digits,
   1..kDriveFillMax. 1 (and n) when `field` / `text` are that shape, else 0. UiDriveFillLike: the bugtext box and a text starting
   `fill:` (a malformed one is a usage error, never typed as words). */
const int kDriveFillMax = 20000;
inline int UiDriveFillLike(const std::string& field, const std::string& text)
{
    return (field == "bugtext" && text.compare(0, 5, "fill:") == 0) ? 1 : 0;
}
inline int UiDriveFillCount(const std::string& field, const std::string& text, int* n)
{
    if (UiDriveFillLike(field, text) == 0 || text.size() < 6 || text.size() > 10) return 0;
    int v = 0;
    for (size_t i = 5; i < text.size(); ++i)
    {
        if (text[i] < '0' || text[i] > '9') return 0;
        v = v * 10 + (text[i] - '0');
    }
    if (v < 1 || v > kDriveFillMax) return 0;
    if (n != 0) *n = v;
    return 1;
}
/* The fill's text: lines of kDriveFillLine characters, the line break counted - "L0001 " (the line's number, at least 4 digits),
   plain words to 59 characters, then '\n' - cut to exactly n characters. */
const int kDriveFillLine = 60;
inline std::string UiDriveFillText(int n)
{
    static const char kWords[] = "the bug report box scrolls and keeps the caret row in view ";
    std::string s;
    if (n < 1) return s;
    s.reserve((size_t)n + kDriveFillLine);
    int line = 0;
    while ((int)s.size() < n)
    {
        ++line;
        std::string num;
        for (int v = line; v > 0; v /= 10) num.insert(num.begin(), (char)('0' + v % 10));
        while (num.size() < 4) num.insert(num.begin(), '0');
        std::string row = "L" + num + " ";
        size_t i = 0;
        while ((int)row.size() < kDriveFillLine - 1) row += kWords[i++ % (sizeof(kWords) - 1)];
        row += '\n';
        s += row;
    }
    s.resize((size_t)n);
    return s;
}

/* The four driver verbs. They are NOT counted as harness verbs (player-path-plan section 0 item 6: g_cmdVerbsRun). */
/* T-290: a box whose typed text is a password - `uitype`'s log line names the box and shows <hidden> in place of the text. */
inline int UiDriveTypedHidden(const std::string& field) { return (field == "password" || field == "hostpassword" || field == "adminpassword" || field == "chatlogin") ? 1 : 0; }
inline int UiDriveIsVerb(const std::string& verb)
{
    return (verb == "uiclick" || verb == "uipick" || verb == "uitype" || verb == "uistate") ? 1 : 0;
}

/* pp1b (review 2026-09-27): the read-only OBSERVATION verbs. Each body in command_channel.cpp only reads and prints (its own
   comment says read-only, or it calls a report / list reader), so - like the driver verbs - they do not mark this game as
   harness-driven (g_cmdVerbsRun): a player-path run that observes still runs the player's own host-left path. NOT in it, on
   purpose: ping (sends a packet), buildings / towns (not audited), every on|off switch and every lever. */
inline int CmdIsObservationVerb(const std::string& verb)
{
    static const char* const k[] = { "report", "netstat", "roster", "relation", "snapshot", "boxlist", "boxdigest", "researchlist",
        "settingsdump", "captlist", "buildlist", "nearlist", "shoplist", "townlist", "recruitlist", "tasks", "health", "look",
        "handle", "factions", "templates", "townnear" };   /* T-795 step 4: townnear reads the town list and the player's position */
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); ++i) if (verb == k[i]) return 1;
    return 0;
}
/* The verbs that count toward g_cmdVerbsRun: everything but the driver verbs, the observation verbs and `uimenu` (T-228). */
inline int CmdMarksHarness(const std::string& verb)
{
    return (UiDriveIsVerb(verb) == 0 && CmdIsObservationVerb(verb) == 0 && verb != "uimenu") ? 1 : 0;   /* T-228: uimenu opens Kenshi's own menu, as ESC would - a driver, not a lever */
}

/* Split "first rest of line": first = the first space-separated token, rest = everything after it with the outer blanks
   trimmed (a typed text or a row text may hold inner spaces). */
inline void UiDriveSplit(const std::string& args, std::string* first, std::string* rest)
{
    size_t b = 0;
    while (b < args.size() && (args[b] == ' ' || args[b] == '\t')) ++b;
    size_t e = b;
    while (e < args.size() && args[e] != ' ' && args[e] != '\t') ++e;
    if (first != 0) *first = args.substr(b, e - b);
    size_t r = e;
    while (r < args.size() && (args[r] == ' ' || args[r] == '\t')) ++r;
    size_t z = args.size();
    while (z > r && (args[z - 1] == ' ' || args[z - 1] == '\t' || args[z - 1] == '\r' || args[z - 1] == '\n')) --z;
    if (rest != 0) *rest = args.substr(r, z - r);
}
/* T-290: a driver command's arguments as a log line shows them - `uitype <field> <text>` into a password box (UiDriveTypedHidden)
   shows the field and <hidden>; everything else whole. */
inline std::string UiDriveArgsForLog(const std::string& verb, const std::string& args)
{
    if (verb != "uitype") return args;
    std::string field, text;
    UiDriveSplit(args, &field, &text);
    return UiDriveTypedHidden(field) != 0 ? field + " <hidden>" : args;
}

/* p47d: a list row's text as the player reads it - each MyGUI colour code (# and six hex digits) dropped and an escaped ## read as
   one # (the PLAYERS table's names are coloured: playerstab.h ColouredName / EscapeHash). */
inline std::string UiDrivePlainText(const std::string& s)
{
    std::string o;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] != '#') { o += s[i]; continue; }
        if (i + 1 < s.size() && s[i + 1] == '#') { o += '#'; ++i; continue; }
        size_t k = 0;
        while (k < 6 && i + 1 + k < s.size())
        {
            const char c = s[i + 1 + k];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) break;
            ++k;
        }
        if (k == 6) { i += 6; continue; }
        o += '#';
    }
    return o;
}
/* p47d: `uipick players slot <n>` names a PLAYERS table row by the player's slot (0..999) rather than the name it reads. 1 and the
   slot when `text` is `slot <digits>`; 0 when it is not that shape (the text is a name). */
inline int UiDrivePickSlot(const std::string& text, int* slot)
{
    std::string w, d;
    UiDriveSplit(text, &w, &d);
    if (w != "slot" || d.empty() || d.size() > 3) return 0;
    int v = 0;
    for (size_t i = 0; i < d.size(); ++i)
    {
        if (d[i] < '0' || d[i] > '9') return 0;
        v = v * 10 + (d[i] - '0');
    }
    if (slot != 0) *slot = v;
    return 1;
}

/* The usage error for one verb's arguments, or "" when the shape is right (the widget itself is checked live). */
inline std::string UiDriveUsage(const std::string& verb, const std::string& args)
{
    std::string a, rest;
    UiDriveSplit(args, &a, &rest);
    if (verb == "uistate") return a.empty() ? std::string() : std::string("usage: uistate (no argument)");
    if (verb == "uiclick")
    {
        if (a.empty() || !rest.empty()) return "usage: uiclick <name> | uiclick engine:<LayoutSuffix> | uiclick point:<x>,<y> | uiclick drag:<x1>,<y1>,<x2>,<y2> | uiclick closewindow:<LayoutSuffix>";
        if (UiDrivePointLike(a) != 0)   /* T-903: the screen-point click; its on-screen check is live (the view size) */
            return UiDrivePointName(a, 0, 0) != 0 ? std::string()
                 : std::string("usage: uiclick point:<x>,<y> - x and y whole screen pixels 0..16383, no sign, no blanks");
        if (UiDriveDragLike(a) != 0)   /* T-1622: the screen drag; its on-screen check is live (the view size) */
            return UiDriveDragName(a, 0, 0, 0, 0) != 0 ? std::string()
                 : std::string("usage: uiclick drag:<x1>,<y1>,<x2>,<y2> - whole screen pixels 0..16383, no sign, no blanks");
        if (UiDriveCloseWindowLike(a) != 0)   /* T-906: the window holding an engine widget, closed by its own X event */
            return UiDriveCloseWindowName(a, 0) != 0 ? std::string()
                 : std::string("usage: uiclick closewindow:<LayoutSuffix> - 1..48 letters and digits, the suffix after the engine widget's '_'");
        if (UiDriveFind(a, kDriveButton) == 0 && UiDriveFind(a, kDriveWindowClose) == 0 && UiDriveFind(a, kDriveEscape) == 0
            && UiDriveFind(a, kDriveTab) == 0 && UiDriveEngineName(a, 0) == 0) return "no button called '" + a + "'";   /* T-220: close / escape; p47d: playerstab */
        return std::string();
    }
    if (verb == "uipick")
    {
        if (a.empty() || rest.empty()) return "usage: uipick <list> <row text> | uipick players slot <n>";
        if (UiDriveFind(a, kDriveList) == 0) return "no list called '" + a + "'";
        std::string w;
        UiDriveSplit(rest, &w, 0);
        if (a == "players" && w == "slot" && UiDrivePickSlot(rest, 0) == 0) return "usage: uipick players slot <n> (n = 0..999)";   /* p47d */
        return std::string();
    }
    if (verb == "uitype")
    {
        if (a.empty() || rest.empty()) return "usage: uitype <field> <text>";
        if (UiDriveFind(a, kDriveEdit) == 0 && UiDriveEngineName(a, 0) == 0) return "no field called '" + a + "'";
        if (UiDriveFillLike(a, rest) != 0 && UiDriveFillCount(a, rest, 0) == 0)   /* T-1622 */
            return "usage: uitype bugtext fill:<n> - n whole characters 1..20000, nothing after it";
        return std::string();
    }
    return "not a UI driver verb";
}

/* T-228 (1) - TEST-ONLY `uimenu ingame`: why this call is refused, or "" when it may open Kenshi's in-game menu (the
   Kenshi_MainMenuPopupPanel window - SAVE GAME, LOAD GAME, OPTIONS, EXIT GAME, RESUME). The one argument is `ingame`; the two
   engine rows (the menu's singleton getter and its show function) must be bound on this executable; and a world must be
   running - at the title screen that menu belongs to no world and the engine never shows it (F537(a)). Checked in this order. */
inline std::string UiMenuRefusal(const std::string& args, int rowsBound, int worldRunning)
{
    std::string a, rest;
    UiDriveSplit(args, &a, &rest);
    if (a != "ingame" || !rest.empty()) return "usage: uimenu ingame";
    if (rowsBound == 0) return "the address table does not bind MainMenuPopup_get / MainMenuPopup_show here; nothing was called";
    if (worldRunning == 0) return "no world is running (this is the title screen) - the in-game menu belongs to a loaded world; nothing was called";
    return std::string();
}

}  // namespace coopui

#endif

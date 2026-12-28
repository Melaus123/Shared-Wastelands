// ui.cpp - E43: the MULTIPLAYER button on Kenshi's title screen, and (P8i / U1, U2) the panel it opens.
//
// P7z put ONE button here to settle two questions a read cannot: does our DLL load with a MyGUI import
// present, and does a widget we create survive and receive clicks on this build.  P8i gave that button
// something to open - design-ui-panel phase U1, the SHELL.  U2 is phase two, "it works now".
//
// WHAT U2 CHANGED, IN ONE PARAGRAPH.  U1's one button wrote shared_wastelands.cfg and said, truthfully, that
// the settings took effect the next time Kenshi started.  U2's button writes the same file and then
// calls coop::ConfigRearmFromFile, which re-reads it and clears ConfigTitleTick's latch - so the NEXT
// title tick opens the links through the arming path that already existed and that F574 measured.  There
// is no second arming path in this file: ui.cpp opens no socket, and the only Win32 work it does itself
// is CreateProcess for the world's notebook when the player ticked "run it for me".  The status area
// stops being one fixed paragraph and becomes a live reading, rebuilt at most four times a second from
// coopui::PanelStatusText - a pure decision in src/common/panelstatus.h that the offline suite sweeps.
//
// T-201 N1 (2026-09-29) - CONNECT ON THE PRESS, LEAVE ON CANCEL OR A FAILURE.  Nothing goes online until HOST or JOIN is
// pressed.  The press writes session.cfg, starts (or reuses) this computer's world server for a host, and re-arms; the
// HOST GAME / JOIN GAME window stays up with its fields greyed and BACK reading CANCEL until the world answers or a
// failure is known (a CAN'T HOST / CAN'T JOIN box, whose OK returns to the screen).  CANCEL, every failure and a new press
// call coop::ConfigLeave: the session is left (BYE), the store link closed, the role put back to single and the arming
// latch and dial count reset - so HOST / JOIN work again with no restart, for the same world (another world still needs a
// restart: W2b).  The "Already connected / Already connecting ... Restart Kenshi" refusals are gone.
// The notebook is never force-killed (design 2.2: a write caught half-finished is served back as good,
// which is the damage class the S1 ladder is repairing).  `--owner <this install's player id>` IS passed to
// SharedWastelandsServer.exe (B13 - the relay reads the pair and names the player who pressed the button the world's operator;
// see the start code below). F725 R5's old reason for leaving it out - an unknown flag consumed the next token -
// was closed by that relay work.
//
// THE ONE RULE: NEVER KEEP A WIDGET POINTER ACROSS FRAMES.
// Kenshi builds its title screen ONCE per process (0x82A973) and deletes it at the first world load (0x911F10); it is NOT
// rebuilt on every appearance, as this header used to say (refuted by build/read-return-to-title.md, F691).  Our button
// and our panel are children of that screen's own widget tree, so they are destroyed with it at the load - which is what
// we want, no leak and no cleanup - and the panel is also destroyed and rebuilt by this file whenever it closes and opens
// again.  Any pointer we had cached would be dangling at either moment.  RE_Kenshi hit
// exactly this defect and chose to LEAK rather than risk freeing a widget the game had already freed
// (dllmain.cpp:1602-1610).  We avoid the choice: every frame looks every widget up by name.
// A consequence worth reading twice: uiCreated and panelBuilt count RE-creations - the panel closed and opened again,
// or a build retried - not a fault.
//
// AND THEREFORE THE PANEL'S STATE IS NOT IN THE PANEL.  "The panel is open" is a LONG (g_panelWanted),
// never a pointer, and the six things the player typed live in module-scope strings.  A rebuilt panel
// is repopulated from them.
//
// EXISTS MUST IMPLY WIRED (review-p8a M-5 / F670).  A MyGUI throw between createWidget and the delegate
// attach used to leave a drawn, clickable, DEAD button while created= read 0.  Under P8i that button is
// the only way to open the panel, so the rule is enforced for both: a flag is raised as the LAST step of
// a successful build, and a widget found with its flag down is DESTROYED and rebuilt rather than
// returned early from.
//
// THE CLICK HANDLERS DO NO WORK (review-p7z M-5).  A click arrives on whichever thread MyGUI injects
// input from and is OUTSIDE the fault guard.  Every handler here does two interlocked writes - an
// action code into one slot, and actionsQueued - and returns.  The tick takes the slot on the title
// pump, inside the guard, books actionsRun, and does the work.  actionsQueued == actionsRun at rest is
// the measurement that says no click was swallowed; a gap says one was.
//
// WHY THE EXIT BUTTON IS NOT FOUND BY ITS NAME.
// TitleScreen derives from wraps::BaseLayout, and BaseLayout::initialise loads the layout under a
// per-instance prefix - mPrefix = MyGUI::utility::toString(this, "_") - so every widget named in
// data/gui/layout/Kenshi_MainMenu.layout carries "<pointer-hex>_" in front of its runtime name, and
// the prefix changes every time the screen is rebuilt. Gui::findWidget("ExitButton") is therefore
// ALWAYS null, and build/read-ui.md's recipe was wrong on this point. RE_Kenshi matches on the text
// after the first '_' (dllmain.cpp:71-89) and so do we. Our OWN widgets are created by us rather than
// by a layout, so they keep the exact names we give them and the plain lookup finds them - and because
// every one of our names contains no '_' at all, RE_Kenshi's suffix test can never match one either,
// which is the widget-name separation read-ui.md asks for between two mods drawing on one screen.
//
// SEH: every MyGUI call is behind UiTitleTickGuarded, whose frame holds no C++ object (C2712 - a
// function containing __try may not require object unwinding). A MEMORY fault turns the tick off for
// the rest of the process; a C++ throw is retried and latches after kUiSoftStrikeCap of them.

#include "coop_log.h"
#include <mygui/MyGUI_Gui.h>
#include <mygui/MyGUI_Widget.h>
#include <mygui/MyGUI_Button.h>
#include <mygui/MyGUI_TextBox.h>
#include <mygui/MyGUI_EditBox.h>
#include <mygui/MyGUI_ISubWidgetText.h>   /* ui7: the text's measured line height (getFontHeight, virtual) */
#include <mygui/MyGUI_Window.h>
#include <mygui/MyGUI_ListBox.h>         /* one column of such a list: its row height (UiListSkinRead) */
#include <mygui/MyGUI_MultiListBox.h>    /* ui2: the worlds and profiles lists - Kenshi's own Load Game list widget */
#include <mygui/MyGUI_TabControl.h>      /* p47d: `uiclick playerstab` - the management window's tab control */
#include <mygui/MyGUI_TabItem.h>
#include <mygui/MyGUI_InputManager.h>
#include <mygui/MyGUI_LayerManager.h>    /* pp1b: getWidgetFromPoint - uiclick refuses a covered widget */
#include <mygui/MyGUI_RenderManager.h>   /* mmo5: the view size, for the host-left window (tags.cpp includes it too) */
#include <mygui/MyGUI_KeyCode.h>          /* P8i-b: KeyCode::Escape for the panel's own key handler */
#include "game/TitleScreen.h"       /* P8i-b: TitleScreen::closeTheOtherBits - the ESC gate we detour */
#include <stdint.h>   /* mig3: what <core/Functions.h> also brought in */
#include "addresses.h"

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlImpListLines;   /* [UI] T-1383 */
static swlogbudget::Gate s_rlPanelBuildLogs;   /* [UI] built CoopPanel */
static swlogbudget::Gate s_rlQnOnLogged;   /* [UI] quietnotice ON */
static swlogbudget::Gate s_rlEtLines;   /* [EDITOR] tip */
/* These hook targets are our own address-table rows (coop::AddrAbs gives image base + RVA, or 0 when the
   row is unbound, which each call site below guards). */
static unsigned long long kMig3CloseTheOtherBits = 0; static coop::AddrReg kMig3CloseTheOtherBits_reg("TitleScreen_closePanels", &kMig3CloseTheOtherBits);   /* Steam_1.0.65 0x913BC0 */
#include "hooks.h"                       /* P8i-b: coop::AddHook (own MinHook) */
#include "ui.h"
#include "addresses.h"   /* P8h: the caption says the mod is off when the address gate refused */
#include "config.h"
#include "store.h"                        /* U2: StoreWelcomedThisLink / StoreLinkIsUp / StoreMySlot / TimeModeName / StoreNotebookDir */
#include "net/session.h"                  /* U2: SessionLinked / SessionPeerCount - read live, never cached */
#include "net/homeaddr.h"                 /* mp4: HomeNetworkAddress - the Hosting screen's home-network address */
#include "upnp.h"                         /* T-53: UpnpHostStart - the router is asked to forward the world server's port */
#include "../common/upnpplan.h"          /* T-53: MapOnHostStart */
#include "../common/names.h"   /* the on-disk names (mod folder, files, window texts) */
#include "settings.h"                     /* mp5: SettingsHostChoices / SettingsLiveValue - the Game options screen */
#include "../common/modorder.h"           /* T-1375: PUT MY MODS IN THE WORLD'S ORDER - its words */
#include "../common/rulesfile.h"          /* rules.txt: the world's rules as GAME OPTIONS opens on them */
#include "../common/updatecopy.h"         /* HoldsWorld: a played world's folder or a new one's */
#include "../common/updatebackup.h"       /* T-1584: the one-time backup before an update - HostDue and its lines */
#include "../common/optionvalue.h"        /* T-1202: the world server's own check of a row (store_main.cpp OptionValueOk's body) */
#include "../common/stewardrules.h"       /* FirstHostingPress: only a world's first hosting puts this game's values in its rules */
#include "command_channel.h"              /* U2: PathNextToDll - where SharedWastelandsServer.exe and the mod folder are */
#include "../common/panelfit.h"           /* P8i-b: the size refusal as a pure, swept decision */
#include "../common/panelstatus.h"        /* U2: every sentence the status area can say, as a pure decision */
#include "../common/relaybridge.h"        /* AddrForLog and AddrPortForPlayer: a steam: address in log lines and the JOIN box */
#include "../common/steamfriends.h"       /* JOIN GAME's friends list: its cells, its placeholder line, the friend's-game lines */
#include "net/steam_friends.h"             /* the friends list, REFRESH, the live re-read at JOIN and Steam's join requests */
#include "net/relay_bridge.h"              /* HOSTING's status line: every Steam joiner place taken */
#include "../common/worlddir.h"           /* W2-f: WorldOrDefault - the notebook is started for the world the plugin uses */
#include "../common/profiles.h"          /* T-201 PP6': AutoLoadDecide, HostProfileChoose (pure, swept offline) */
#include "../common/joinstage.h"         /* coopjoin::kHoldPress - the JOIN press's load held for the world's operator */
#include "../common/uidrive.h"           /* pp1: the TEST-ONLY UI driver verbs' name table (uiclick / uipick / uitype / uistate) */
#include "../common/pausemenu.h"         /* T-514: where the pause menu's rows go, hidden three or not */
#include "../common/playerstab.h"         /* EscapeHash: a '#' in a caption */
#include "../common/modskeep.h"           /* the copy kept of a mods.txt that gives no list, before the host's YES takes its place */
#include "../common/modsask.h"            /* T-1634: mods-ask.cfg - the worlds whose mods question is not asked again */
#include "../common/tagcfg.h"            /* T-1153: tags.cfg - the three name-tag parts the MULTIPLAYER window keeps */
#include "../common/ownrec.h"            /* uishot: the host-left texts the uipreview verb shows (coopown::HostLeftTitle ...) */
#include "../common/worldreset.h"        /* RESET WORLD: the name the world as it was keeps (ResetCountNext, ResetOldWorldPick) */
#include "../common/worldsaveui.h"      /* SAVES OF <WORLD>, SAVE GAME and the line after the world went back: their words and decisions */
#include "../common/titleleave.h"        /* a world left for the title: the refusal, its words, whether the world server is stopped */
#include "../common/keeprun.h"           /* HOST GAME's keep-running box: host.key, "running now", stop.request and their words */
#include "../common/storelink.h"         /* T-1578 fold 2: coopstore::ModVersionText - the world's mod version a refusal named */
#include "../common/modversion.h"        /* T-1578 fold 2: this game's own mod version (older or newer world server) */
#include "../common/typingfocus.h"      /* T-1393: is the player typing - the key-focus widget a writable text box */
#include "../common/datadir.h"           /* PP3d: IdentityRefusesHostJoin / IdentityMayReplace, the identity box's buttons */
#include "soak.h"                         /* uishot: GameplayRunning - a title preview is refused in a world and back */
#include "bugreport.h"                    /* T-461: REPORT A BUG - its ESC at the title and its pause-menu row */
#include "../common/bugreport.h"          /* T-290: coopbug::CaptionToPlain - a PASSWORD box's text without MyGUI's text tags */
#include "playerstab.h"                   /* T-545: the PLAYERS tab's counters on the readout */
#include "chat.h"                         /* the open chat window takes ESC before the pause menu's show */
#include "build.h"                        /* the Level Editor window: BdAdminSelTick, BdAdminSelGet */
/* admin.cpp: a save of the running world asked of the world server - 1 sent, 0 no link, -1 not the world's owner, -2 one is asked already; and its
   answer - a worldsave::SaveCode, -1 none asked, -2 not answered yet, -3 the link ended first (*folder = the save made). MAIN THREAD. */
namespace coop { int AdminWorldSaveAsk(); int AdminWorldSaveState(std::string* folder); }
#include "admin.h"                        /* the MULTIPLAYER window's ADMIN PASSWORD: AdminOwnerNow, AdminSetPassword */
#include "../common/adminwords.h"         /* the ADMIN PASSWORD part's words and its DONE rule */
#include "tags.h"                         /* T-1153: TagPartsSet - the MULTIPLAYER window's tick boxes */
#include "titleart.h"                     /* TitleArtNoteBand - the painted title's bottom row on the mod's art */
#include "../common/titleart.h"          /* swtitle::MenuColumnPlan - the menu column on the mod's art */

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <vector>
#include <map>
#include <ctime>

#include <sstream>
#include <locale>
#include <string>
#include <cstdio>   // P8a: _snprintf for the fault line (no C++ object in a frame that must stay simple)
#include "u8file.h"   /* UTF-8 paths through the wide Windows file calls */
#include "../common/startprogress.h"   /* T-1403: the world server's start-up progress file, read while HOST waits */

namespace coop {
extern unsigned char g_hostToken[];   /* store.cpp: this hosting's secret (the Steam bridge shows it in each STEAM_ID) - a re-join takes host.key's */
extern bool g_hostTokenSet;
void MakeFolderTree(const std::string& dir);   /* config.cpp (F1033): every missing level of a folder */

static const char* const kOurName    = "CoopMultiplayerButton";
static const char* const kExitSuffix = "ExitButton";                    // matched AFTER the layout prefix
/* U3 (user decision 2026-09-22): the title column's order is CONTINUE, NEW GAME, MULTIPLAYER, LOAD GAME,
   IMPORT GAME, OPTIONS, CREDITS, EXIT.  NEW GAME is the anchor ours goes under; the five below it each move
   down one row.  Same suffix match as EXIT (the layout prefix is per-instance - see the header comment). */
static const char* const kNewGameSuffix = "NewGameButton";
/* CONTINUE: on the game's art it is read, never moved - its gap to NEW GAME is the row pitch (UiLivePitch); on the mod's art
   it heads the column the plan places (UiApplyColumn). */
static const char* const kContinueSuffix = "ContinueButton";
static const char* const kBelowSuffixes[5] = { "LoadGameButton", "ImportGameButton", "OptionsButton",
                                               "CreditsButton", "ExitButton" };
static const char* const kSkin       = "Kenshi_Button1";                // the skin all seven menu buttons use
static const char* const kFont       = "Kenshi_PaintedTextFont_Large";  // ditto, from the layout XML
static const char* const kCaption    = "MULTIPLAYER";

// ------------------------------------------------------------------------------------------------
// THE NAMES, held as std::string so the per-tick lookups do not build a temporary each time.
// review-p7z M-4: Gui::findWidgetT takes const std::string&, "CoopMultiplayerButton" is 21 characters,
// MSVC10's small-string buffer holds 15 - so a const char* here was one malloc and one free per tick at
// the measured 1,065 ticks/s.  P8i adds a second per-tick lookup and would have doubled that.
//
// EVERY WIDGET NAME BEGINS WITH "Coop" AND CONTAINS NO '_' (see the header comment).  The SKIN names are
// the game's own, read from <Steam>\Kenshi\data\gui\templates\kenshi_templates.xml and skins\kenshi_skins.xml.
// The type names are MyGUI's, passed as strings to createWidgetT so no widget class's getClassTypeName
// has to be imported for the sake of a template argument.
// ------------------------------------------------------------------------------------------------
struct UiNames
{
    std::string ourBtn, panel, modeHost, modeJoin, hostGroup, joinGroup;
    std::string portLabel, portEdit, nbMineTick, nbMineLabel, nbFarTick, nbFarLabel, nbAddrEdit;
    std::string joinLabel, joinEdit, pasteBtn;
    std::string joinPortLabel, joinPortEdit;   /* T-793: JOIN BY ADDRESS's PORT row (decision 960) */
    std::string friendList, friendEmpty, friendRefreshBtn, joinByAddrLabel;   /* JOIN GAME's friends list, its line, REFRESH, JOIN BY ADDRESS */
    std::string steamLabel, steamLine, inviteOpenBtn;   /* HOSTING's STEAM row: its label, its line, INVITE FRIENDS */
    std::string inviteGroup, inviteList, inviteEmpty, inviteSendBtn;     /* INVITE FRIENDS: its group, list, the line in its place, INVITE */
    std::string worldLabel, worldEdit, slotLabel, slotEdit;
    std::string status, goBtn, closeBtn, notice, backdrop;
    std::string landGroup, nameLabel, nameEdit, nameHint, landBackBtn, screenTitle, tryBtn;   /* mp1 */
    std::string worldsLabel, worldList, worldEmpty, newWorldBtn, optionsBtn, deleteBtn, resetBtn, renameBtn, savesBtn;   /* mp3; ui2: one scrolling list; T-1505 RENAME WORLD */
    std::string resetKeepTick, resetKeepLabel, resetTail;   /* RESET WORLD?'s keep-buildings tick box, its label, its last paragraph */
    std::string resetDeadTick, resetDeadLabel, resetRelTick, resetRelLabel;   /* T-1383: RESET WORLD?'s keep-dead and keep-relations tick boxes */
    std::string keepTick, keepLabel, keepNote;              /* HOST GAME's keep-running tick box, its label, its note */
    std::string dlgGroup, dlgText, dlgNameLabel, dlgNameEdit, dlgOk, dlgCancel;                         /* mp3 */
    std::string hostingGroup, homeAddr, copyBtn, playersBox, chooseBtn, homeAddrLabel;     /* mp4; ui5: homeAddrLabel */
    std::string netAddrLabel, netAddr, netShowBtn, netCopyBtn;                                         /* T-510: INTERNET ADDRESS */
    std::string vpnAddrLabel, vpnAddr, vpnCopyBtn;                                                     /* T-631: RADMIN / HAMACHI ADDRESS */
    std::string hostPwLabel, hostPwEdit, hostPwShowBtn, pwEdit, pwJoinBtn, pwCancelBtn;    /* T-290: the PASSWORD boxes */
    std::string optGroup, optTab[coopui::kOptTabCount], optDefaultsBtn, optDoneBtn; /* mp5 */
    std::string optFeeEdit;   /* the RESURRECTION FEE box */
    std::string optLabel[coopui::kOptRowsShown], optDec[coopui::kOptRowsShown], optVal[coopui::kOptRowsShown];
    std::string optInc[coopui::kOptRowsShown], optTick[coopui::kOptRowsShown];
    std::string profGroup, profList, profPlay, profNew, profDelete;          /* prof3; ui2: one scrolling list */
    std::string saveGroup, saveList, saveEmpty, saveLoad, saveDelete;        /* SAVES OF <WORLD>: its list, the line in its place, LOAD, DELETE */
    std::string hostProfLabel, hostProfValue, hostProfChangeBtn;             /* T-201 PP6': HOST GAME's PROFILE row */
    std::string startLabel, startDec, startVal, startInc, startHint;         /* T-1096 part 3: NEW PROFILE's START WITH row and its hint */
    std::string impList, impEmpty, impCarry, impArrival;                    /* T-1096 part 3: IMPORT FROM SINGLE PLAYER (T-1383: one sentence for its two boxes) */
    std::string impDeadTick, impDeadLabel, impRelTick, impRelLabel, impNote;   /* T-1383: its creator tick boxes and their note */
    std::string skinWindow, skinBtn1, skinBtn2, skinEdit, skinFlat, skinTick, skinWrap, skinPanel;
    std::string skinSolid, skinMulti, skinCaption;   /* ui3: skinCaption */
    std::string typeWindow, typeWidget, typeButton, typeEdit, typeText, typeMulti;
    std::string fontLarge;
    UiNames()
        : ourBtn(kOurName), panel("CoopPanel"),
          modeHost("CoopModeHost"), modeJoin("CoopModeJoin"),
          hostGroup("CoopHostGroup"), joinGroup("CoopJoinGroup"),
          portLabel("CoopHostPortLabel"), portEdit("CoopHostPortEdit"),
          nbMineTick("CoopNotebookMineTick"), nbMineLabel("CoopNotebookMineLabel"),
          nbFarTick("CoopNotebookFarTick"), nbFarLabel("CoopNotebookFarLabel"),
          nbAddrEdit("CoopNotebookAddrEdit"),
          joinLabel("CoopJoinAddrLabel"), joinEdit("CoopJoinAddrEdit"), pasteBtn("CoopPasteBtn"),
          joinPortLabel("CoopJoinPortLabel"), joinPortEdit("CoopJoinPortEdit"),
          worldLabel("CoopWorldLabel"), worldEdit("CoopWorldEdit"),
          slotLabel("CoopSlotLabel"), slotEdit("CoopSlotEdit"),
          status("CoopStatusText"),
          /* U2 RENAME: the button is no longer a SAVE.  `CoopSaveBtn` would have been a name that says
             what the control used to do, which is the class of defect this project fixes on sight. */
          goBtn("CoopGoBtn"), closeBtn("CoopCloseBtn"), notice("CoopNoticeText"),
          /* U2-b: the opaque surface that goes BEHIND the panel.  "Coop" prefix, no '_', like every
             other name here, so RE_Kenshi's after-the-first-underscore test can never match it. */
          backdrop("CoopBackdrop"),
          /* mp1 (design-mpmenu1 sections 3 and 7): the Multiplayer screen's group and rows, the Host/Join screens' title
             line and the Join screen's Try again.  CoopModeHost / CoopModeJoin keep their names: they are now the
             Multiplayer screen's "Host a game" / "Join a game", which is what they always did (pick the mode). */
          landGroup("CoopLandGroup"), nameLabel("CoopNameLabel"), nameEdit("CoopNameEdit"), nameHint("CoopNameHint"),
          landBackBtn("CoopLandBackBtn"), screenTitle("CoopScreenTitle"), tryBtn("CoopTryAgainBtn"),
          skinWindow("Kenshi_WindowCX"), skinBtn1("Kenshi_Button1"), skinBtn2("Kenshi_Button2"),
          skinEdit("Kenshi_EditBox"), skinFlat("Kenshi_GenericTextBoxFlat"),
          skinTick("Kenshi_TickBoxSkin"), skinWrap("Kenshi_WordWrapEmpty"), skinPanel("PanelEmpty"),
          /* U2-b - THE OPAQUE ONE, and it is the game's own:
             <Kenshi>\data\gui\skins\kenshi_skins.xml:42 declares Kenshi_InventoryPanelSkin as a
             single BasisSkin SubSkin at align="Stretch" over texture="Kenshi_UI.png", so it covers
             whatever rectangle it is given at any size with one stretched bitmap.  That is the whole
             requirement for a backdrop.  PanelEmpty, which the panel's own Client uses, draws nothing -
             which is why the menu text behind the panel was visible through it (hands-on report,
             2026-09-05).  U2-c (review-u2 Q9-1): PanelEmpty is declared in
             <Kenshi>\data\gui\skins\common_skins.xml:3, NOT in kenshi_skins.xml - U2-b named the
             wrong file for it.  The reading of both skins, and the conclusion, are unchanged. */
          skinSolid("Kenshi_InventoryPanelSkin"),
          typeWindow("Window"), typeWidget("Widget"), typeButton("Button"),
          typeEdit("EditBox"), typeText("TextBox"),
          fontLarge(kFont)
    {
        /* mp3 (design-mpmenu1 section 4): the Host a game screen's worlds list and its two small dialogs (New world,
           Delete world?).  Assigned here because a C++03 initialiser list cannot fill an array. */
        worldsLabel = "CoopWorldsLabel"; worldList = "CoopWorldList"; worldEmpty = "CoopWorldEmptyText";   /* ui2: in place of three row buttons + Newer / Older */
        /* ui2: the widget type and skin of Kenshi's own Load Game list (data\gui\layout\Kenshi_LoadGamePanel.layout, GamesList). */
        skinMulti = "Kenshi_MultiListBox"; typeMulti = "MultiListBox";
        /* ui3 (ui3-title-panel-look item 3): Kenshi's own panel captions ("LOAD GAME", "CHOOSE YOUR BEGINNING") are
           painted text with no box - kenshi_templates.xml Kenshi_TextboxPaintedText - not the beige value box. */
        skinCaption = "Kenshi_TextboxPaintedText";
        newWorldBtn = "CoopNewWorldBtn"; optionsBtn = "CoopGameOptionsBtn"; deleteBtn = "CoopDeleteWorldBtn"; resetBtn = "SWResetWorldBtn"; renameBtn = "SWRenameWorldBtn";
        savesBtn = "SWSavesBtn"; saveGroup = "SWSaveGroup"; saveList = "SWSaveList"; saveEmpty = "SWSaveEmptyText"; saveLoad = "SWSaveLoadBtn"; saveDelete = "SWSaveDeleteBtn";
        resetKeepTick = "SWResetKeepTick"; resetKeepLabel = "SWResetKeepLabel"; resetTail = "SWResetDlgTail";
        resetDeadTick = "SWResetDeadTick"; resetDeadLabel = "SWResetDeadLabel"; resetRelTick = "SWResetRelTick"; resetRelLabel = "SWResetRelLabel";   /* T-1383 */
        keepTick = "SWKeepRunTick"; keepLabel = "SWKeepRunLabel"; keepNote = "SWKeepRunNote";
        dlgGroup = "CoopDlgGroup"; dlgText = "CoopDlgText"; dlgNameLabel = "CoopDlgNameLabel"; dlgNameEdit = "CoopDlgNameEdit";
        dlgOk = "CoopDlgOkBtn"; dlgCancel = "CoopDlgCancelBtn";
        /* mp4 (design-mpmenu1 section 6): the Hosting screen. */
        hostingGroup = "CoopHostingGroup"; homeAddr = "CoopHomeAddrText"; copyBtn = "CoopCopyAddrBtn";
        playersBox = "CoopPlayersText"; chooseBtn = "CoopChooseProfileBtn";
        homeAddrLabel = "CoopHomeAddrLabel";   /* ui5: LOCAL ADDRESS, a label level with its value */
        /* T-510: INTERNET ADDRESS under it - the label, the value, SHOW / HIDE and its own COPY.  The one rule a name of ours
           follows is no '_' (RE_Kenshi's suffix test, the note at the top of this file); new names start "SW". */
        netAddrLabel = "SWNetAddrLabel"; netAddr = "SWNetAddrText"; netShowBtn = "SWNetAddrShowBtn"; netCopyBtn = "SWNetAddrCopyBtn";
        vpnAddrLabel = "SWVpnAddrLabel"; vpnAddr = "SWVpnAddrText"; vpnCopyBtn = "SWVpnAddrCopyBtn";   /* T-631: between the two */
        /* T-290: HOST GAME's PASSWORD row (label, masked box, SHOW / HIDE, the line under the box), and PASSWORD REQUIRED's masked box
           with its own JOIN / CANCEL (in the dialogs' group, shown on that screen alone). */
        hostPwLabel = "SWHostPwLabel"; hostPwEdit = "SWHostPwEdit"; hostPwShowBtn = "SWHostPwShowBtn";
        pwEdit = "SWPwEdit"; pwJoinBtn = "SWPwJoinBtn"; pwCancelBtn = "SWPwCancelBtn";
        /* JOIN GAME's friends list (FRIEND / WORLD / PLAYERS / PASSWORD), the line in its place, REFRESH and JOIN BY ADDRESS. */
        friendList = "SWFriendList"; friendEmpty = "SWFriendEmptyText"; friendRefreshBtn = "SWFriendRefreshBtn"; joinByAddrLabel = "SWJoinByAddrLabel";
        /* HOSTING's STEAM row (label, line), and INVITE FRIENDS; INVITE FRIENDS' group, list, line and INVITE. */
        steamLabel = "SWSteamLabel"; steamLine = "SWSteamLine"; inviteOpenBtn = "SWInviteOpenBtn";
        inviteGroup = "SWInviteGroup"; inviteList = "SWInviteList"; inviteEmpty = "SWInviteEmptyText"; inviteSendBtn = "SWInviteSendBtn";
        /* prof3 (design-mpmenu1 section 8): the Your profiles screen - the list (ui2: one scrolling list with NAME / FACTION /
           LAST PLAYED columns, in place of a hand-spaced heads line, Up / Down and four row buttons), Play / New profile / Delete. */
        profGroup = "CoopProfGroup"; profList = "CoopProfList";
        profPlay = "CoopProfPlayBtn"; profNew = "CoopProfNewBtn"; profDelete = "CoopProfDeleteBtn";
        hostProfLabel = "CoopHostProfLabel"; hostProfValue = "CoopHostProfValue"; hostProfChangeBtn = "CoopHostProfChangeBtn";   /* T-201 PP6' */
        /* T-1096 part 3: NEW PROFILE's START WITH row (label, <, value, >) and its hint; IMPORT FROM SINGLE PLAYER's list, the line in its
           place, COMES ALONG / STAYS BEHIND and the arrival line. */
        startLabel = "SWStartLabel"; startDec = "SWStartDecBtn"; startVal = "SWStartVal"; startInc = "SWStartIncBtn"; startHint = "SWStartHintText";
        impList = "SWImpList"; impEmpty = "SWImpEmptyText"; impCarry = "SWImpCarryText"; impArrival = "SWImpArrivalText";
        impDeadTick = "SWImpDeadTick"; impDeadLabel = "SWImpDeadLabel"; impRelTick = "SWImpRelTick"; impRelLabel = "SWImpRelLabel"; impNote = "SWImpNoteText";   /* T-1383 */
        /* mp5 (design-mpmenu1 section 5): the Game options screen - three tab buttons, nine rows of label / < / value / >
           or a tick box, Defaults and Done. */
        optGroup = "CoopOptGroup";
        optFeeEdit = "SWOptFeeEdit";   /* the RESURRECTION FEE box */
        optDefaultsBtn = "CoopOptDefaultsBtn"; optDoneBtn = "CoopOptDoneBtn";
        for (int t = 0; t < coopui::kOptTabCount; ++t) optTab[t] = std::string("CoopOptTab") + (char)('0' + t);
        for (int r = 0; r < coopui::kOptRowsShown; ++r)
        {
            const std::string d = coopui::PanelNum((long long)r);   /* T-1392: "10" for the eleventh row (0..9 as before) */
            optLabel[r] = std::string("CoopOptLabel") + d; optDec[r] = std::string("CoopOptDec") + d;
            optVal[r] = std::string("CoopOptVal") + d;     optInc[r] = std::string("CoopOptInc") + d;
            optTick[r] = std::string("CoopOptTick") + d;
        }
    }
};
// TITLE PUMP ONLY.  VS2010 does not make a function-local static's initialisation thread-safe, and it
// does not have to be: nothing off the title pump calls this.  The click handlers touch interlocked
// longs and nothing else.
static const UiNames& NM()
{
    static const UiNames n;
    return n;
}

// UNITS. created, clicks, panelOpened, panelSaved, panelInvalid and the rest count EVENTS. noGuiTicks,
// noExitButtonTicks, noParentTicks and noRoomTicks count TICKS: this runs on the title pump, which is
// roughly 1,065 Hz (review-p7z Q1(b), F041), so a screen without our anchor books thousands of them per
// second. That is the honest reading and the identifiers say so - a refusal counter read as an event
// count has cost this project runs before. faulted can only reach 1: the first memory fault disables
// the tick.
static volatile LONG64 g_uiCreated    = 0;
static volatile LONG64 g_uiClicks     = 0;
static volatile LONG64 g_uiNoGui      = 0;
/* P8i WIDENS THIS ONE'S SPAN, and it is said here rather than left for a reader to work out: it used to
   count ticks on which the button was missing and the anchor was not found.  It now counts ticks on
   which SOMETHING needed building - the button, or the panel - and the anchor was not found.  The name
   is kept because run readouts grep for it; the meaning is "a tick that wanted the anchor and did not
   get it", which is what it always was. */
static volatile LONG64 g_uiNoExit     = 0;
/* P8a (review-p7z M-1): TWO DIFFERENT REFUSALS, TWO COUNTERS.  Both sites used to book noExitButtonTicks, and
   "the exit button is not on screen" and "the exit button was found and has no parent" are different facts -
   the second can only ever be 0 or a very large number, and which of the two it is matters. */
static volatile LONG64 g_uiNoParent   = 0;
/* P8a (review-p7z M-2): the button had nowhere to go that overlapped nothing.  It can only be non-zero on a
   parent shorter than the layout implies, and it is a NUMBER rather than a widget landing somewhere arbitrary. */
static volatile LONG64 g_uiNoRoom     = 0;
/* U3 - THE MENU ORDER.  buttonsMoved counts game buttons moved down a row by an ORDERING - five when OUR
   button is created ordered, five again each time the order is re-applied after a fallback.  U3-b (review-u3):
   buttonsReshifted counts ONLY a game button found away from where WE last put it at an UNCHANGED row pitch -
   the game moved it; 0 at rest, and 0 through a window resize (every menu button is align="Default", so a
   background resize leaves their pixels alone).  buttonsRepitched counts game buttons re-placed because the
   live pitch itself changed.  buttonOrderFallback counts decisions to use the old spot below EXIT (a column
   button missing, or no room for the longer column); buttonOrderRestored counts returns from that fallback to
   the order.  ONE log line per MODE CHANGE (ordered -> fallback, fallback -> ordered), never per reason or per
   pixel size.  On a parent too small for BOTH placements the create is attempted every tick, so there
   buttonOrderFallback climbs with noRoomTicks, in ticks. */
static volatile LONG64 g_uiBtnsMoved     = 0;
static volatile LONG64 g_uiBtnsReshifted = 0;
static volatile LONG64 g_uiBtnsRepitched = 0;
static volatile LONG64 g_uiOrderFallback = 0;
static volatile LONG64 g_uiOrderRestored = 0;
/* TITLE PUMP ONLY: 0 = no decision for the button on screen, 1 = the column is arranged, 2 = fell back to
   below EXIT.  U3-b: BOTH 1 and 2 are re-checked (no latched fallback) - on a parent-size change only once that
   size has held still for coopui::kPanelResizeSettleMs (the panel's settle rule), and every
   kUiOrderCheckEveryMs otherwise. */
static int         g_uiOrderMode          = 0;
static DWORD       g_uiOrderCheckMs       = 0;
static int         g_uiOrderParentW       = 0, g_uiOrderParentH = 0;   // the size last CHECKED
static DWORD       g_uiOrderSettleSinceMs = 0;                         // 0 = no size change pending
static int         g_uiOrderSettleW       = 0, g_uiOrderSettleH = 0;
static int         g_uiOrderLoggedMode    = 1;   // the mode the log last announced; ordered is the expected start
static int         g_uiPutPitch           = 0;   // the pitch the column was last laid out at
static const DWORD kUiOrderCheckEveryMs = 500;
static const int   kUiBookMoved = 0, kUiBookReshift = 1, kUiBookRepitch = 2;   // which counter UiApplyOrder books
/* U3-b - THE ORIGINALS.  At the first shift in a title instance the five engine buttons' own coords are
   remembered, keyed by widget pointer, and the put-back restores exactly those - never a recomputed row.  The
   pointers are only ever COMPARED, never followed: a restore touches a widget only when the live suffix walk
   finds it under the same parent at the same address.  Cleared when a put-back has used them, when our button
   is missing at the top of a tick, and when the title is gone (no EXIT found). */
static const int      kUiOrigSlots   = 7;   /* 0 CONTINUE, 1 NEW GAME, 2..6 LOAD GAME .. EXIT (UiOrigSuffix) */
static MyGUI::Widget* g_uiOrigW[kUiOrigSlots]  = { 0, 0, 0, 0, 0, 0, 0 };
static int            g_uiOrigL[kUiOrigSlots]  = { 0, 0, 0, 0, 0, 0, 0 };
static int            g_uiOrigT[kUiOrigSlots]  = { 0, 0, 0, 0, 0, 0, 0 };
static int            g_uiOrigWd[kUiOrigSlots] = { 0, 0, 0, 0, 0, 0, 0 };
static int            g_uiOrigHt[kUiOrigSlots] = { 0, 0, 0, 0, 0, 0, 0 };
static MyGUI::Widget* g_uiOrigParent = 0;
static int            g_uiOrigHeld   = 0;
/* 1 while the column stands where the plan for the mod's art put it (UiApplyColumn); the put-back lowers it. */
static int            g_uiPutArt     = 0;
/* THE MENU COLUMN ON THE MOD'S ART - on the ui[] readout: columnPlans = plan lines logged (one per screen size and number of
   shown buttons), columnPlaced = checks that moved a button to the plan, columnNoPlan = checks with the mod's art up and no
   room for the plan (the game's own column stays). */
static volatile LONG64 g_uiColPlans  = 0;
static volatile LONG64 g_uiColPlaced = 0;
static volatile LONG64 g_uiColNoPlan = 0;
static int             g_uiColLogW = 0, g_uiColLogH = 0, g_uiColLogShown = 0, g_uiColLogTop = -1;
/* ui5c (user decision 40, 2026-09-27) - THE SUB-MENU REPLACES THE MAIN MENU.  Which title-column buttons WE
   hid while the MULTIPLAYER panel is up, by slot: 0 CONTINUE, 1 NEW GAME, 2 ours, 3..7 kBelowSuffixes (LOAD GAME
   .. EXIT).  0 in a slot = we did not hide that one (it was already hidden by the game, or not found).  Same rule
   as the U3-b originals: the pointers are only ever COMPARED, never followed.  g_uiMenuHeld = "the column is
   hidden by us"; g_uiMenuParent = the column's parent it was hidden under (compared only).  TITLE PUMP ONLY.
   Counters: menuHidden / menuRestored / menuForgot are EVENTS (one per transition); menuRehidden is BUTTONS -
   each one the game showed again while the panel was up and the throttled pass hid again. */
static const int      kUiMenuSlots = 8;
static MyGUI::Widget* g_uiMenuHidW[kUiMenuSlots] = { 0, 0, 0, 0, 0, 0, 0, 0 };
static MyGUI::Widget* g_uiMenuParent  = 0;
static int            g_uiMenuHeld    = 0;
static DWORD          g_uiMenuCheckMs = 0;
static volatile LONG64 g_uiMenuHidden   = 0;
static volatile LONG64 g_uiMenuRestored = 0;
static volatile LONG64 g_uiMenuRehidden = 0;
static volatile LONG64 g_uiMenuForgot   = 0;
/* P8a (review-p7z H-1): a C++ throw is not a memory fault.  MyGUI delivers ordinary recoverable conditions as
   C++ exceptions (MSVC code 0xE06D7363) - an unregistered skin on one frame, the same delegate added twice -
   and the old handler treated those exactly like a wild-pointer read: latch, one line, feature gone for the
   process.  softStrikes counts every NON-memory fault and is what the retry cap is keyed on. */
static volatile LONG64 g_uiCppThrow    = 0;
static volatile LONG64 g_uiSoftStrikes = 0;
static volatile LONG   g_uiLastCode    = 0;
static const unsigned long kUiCppThrowCode = 0xE06D7363ul;   // MSVC's SEH code for a C++ throw
static const long long     kUiSoftStrikeCap = 3;             // 6a lesson 14: retry, then give up - not one-strike-and-out
static volatile LONG64 g_uiCreateNull = 0;   // createWidget returned null - never seen, counted anyway
/* P8h: how many times the button was put up carrying the DISABLED caption rather than MULTIPLAYER. It counts
   creations, like uiCreated, so on a refused game the two climb together and on a healthy one this stays 0. */
static volatile LONG64 g_uiRefused    = 0;
static volatile LONG64 g_uiFaulted    = 0;
static volatile LONG   g_uiDisabled   = 0;
static bool g_uiFirstCreateLogged = false;
/* P8h-b (review-p8h H-1): the churn guard's one-shot latch - see the refusal branch of UiCreateButton. */
static bool g_uiRefuseChurnLogged = false;

/* P8i - THE BUTTON'S OWN FLAG (review-p8a M-5 / F670).  Raised as the LAST step of a create, lowered
   whenever the button is not on screen.  A button found with this down was built by a create that did not
   run to the end - a delegate attach that threw - so it is drawn, pickable and dead: destroy it, count it,
   and let the next tick build it again.
   P8h-b (review-p8h H-1) RESTATES WHAT IT MEANS, because the old name's promise was wrong for one of the
   two buttons this code makes.  It means CREATION FINISHED, not "a click handler is attached": the refusal
   caption is unwired ON PURPOSE (it is disabled and takes no clicks) and is nonetheless a finished button
   that must be left alone.  Both branches of UiCreateButton raise it as their last step. */
static volatile LONG   g_uiBtnWired   = 0;
static volatile LONG64 g_uiBtnUnwired = 0;

/* ------------------------------------------------------------------------------------------------
   P8i - THE PANEL.
   ------------------------------------------------------------------------------------------------ */
static volatile LONG   g_panelWanted  = 0;   /* THIS is what "the panel is open" means. Never a pointer. */
static volatile LONG   g_panelBuiltOk = 0;   /* raised as the LAST step of a build; lowered on destroy, by the title tick when it finds no panel widget (ui5c fold F2), and by the fault latch (F3) */
static volatile LONG   g_uiAction     = 0;   /* the click handlers' one slot */
static volatile LONG64 g_uiActionsQueued = 0, g_uiActionsRun = 0;
static volatile LONG64 g_panelOpened    = 0; /* the MULTIPLAYER button opened it (events) */
static volatile LONG64 g_panelSaved     = 0; /* shared_wastelands.cfg written (events) */
static volatile LONG64 g_panelInvalid   = 0; /* the GO button refused before writing anything (events).
                                                U2-c (review-u2 L-2): this said "SAVE", which is the name
                                                the button lost in U2 - it is START HOSTING or JOIN now. */
static volatile LONG64 g_panelCastNull  = 0; /* castType<T>(false) found the widget and said "not that type" */
static volatile LONG64 g_panelMissing   = 0; /* a widget we built was not there when we looked for it - a DIFFERENT fact */
static volatile LONG64 g_panelBuilt     = 0, g_panelDestroyed = 0;
static volatile LONG64 g_panelNoRoom    = 0; /* TICKS: the client area was too small for the rows */
static volatile LONG64 g_uiTextMeasureFallback = 0; /* ui7: MyGUI reported no text size / line height - the old estimate was used */
static volatile LONG64 g_panelNoClient  = 0; /* the Window skin gave us no Client widget - the skin is not what we think */
static volatile LONG64 g_panelBuildFail = 0; /* a build that got part way and gave up (events) */
static volatile LONG64 g_panelPasted    = 0, g_panelPasteFailed = 0;
/* P8i-b (review-p8i H-1/H-2/H-3).  FOUR DIFFERENT FACTS, FOUR COUNTERS - the same rule review-p7z M-1
   applied to the two "no anchor" refusals.  engineClosed is every time the title screen's own
   close-the-other-bits path closed our panel; escClosed is the subset of those where the Escape key was
   physically down, which is the quit that did not happen.  xClosed is the title-bar X.  tooSmall counts
   REFUSALS (events, capped by the fail streak), not ticks - which is why it is not folded into
   panelNoRoomTicks, whose two sites really do book one per tick. */
static volatile LONG64 g_panelEngineClosed = 0;
static volatile LONG64 g_panelEscClosed    = 0;
static volatile LONG64 g_panelXClosed      = 0;
static volatile LONG64 g_panelTooSmall     = 0;
/* U2-b, all EVENTS (6a lesson 1: the units are said once and the names carry no Ticks suffix because
   none of these is booked per tick).  panelBackdrop / panelBackdropFailed: the opaque surface behind the
   panel was created, or could not be.  panelResized: the parent rectangle CHANGED under an open panel
   and the panel was taken down to be laid out again at the new one - this is the counter that reports
   the defect of 2026-09-05, where the first opening was laid out from a half-screen rectangle and only
   a close-and-reopen picked up the maximised one. */
static volatile LONG64 g_panelBackdrop       = 0;
/* U2-c, EVENTS except panelResizeSettling, which is TICKS and says so in its name's absence of a better
   word - it is the number of title ticks spent watching a window whose size has moved and not settled.
   panelBackdropReused: a build found a backdrop already on screen under our name and kept it instead of
   creating a second one (review-u2 H-2).  panelArmBusy: a press arrived while this game was still
   trying to connect from an earlier press, and was told so rather than starting a second attempt. */
static volatile LONG64 g_panelBackdropReused = 0;
static volatile LONG64 g_panelResizeSettling = 0;
static volatile LONG64 g_panelArmBusy        = 0;
static volatile LONG64 g_panelBackdropFailed = 0;
static volatile LONG64 g_panelResized        = 0;
/* TITLE PUMP ONLY (review-u2 H-1): the mismatching size first seen and WHEN, so a size that keeps
   moving can be told from one that has settled.  0 in g_panelMismatchSinceMs means no mismatch is
   pending; GetTickCount can legitimately return 0, so the stored value is nudged to 1 in that case. */
static DWORD g_panelMismatchSinceMs = 0;
static int   g_panelMismatchW = 0;
static int   g_panelMismatchH = 0;
/* TITLE PUMP ONLY: the parent rectangle the open panel was laid out from, so a change can be seen. */
static volatile LONG   g_panelAtParentW = 0;
static volatile LONG   g_panelAtParentH = 0;
/* TITLE PUMP ONLY: how many of the two above have had their line printed.  The hook must not log - see
   UiCloseFromEngine. */
static long long g_panelEngineLogged = 0;
static long long g_panelEscLogged    = 0;
/* ui6 (decision 42) - A TITLE BOX THAT NEEDS AN ANSWER BLOCKS THE MENU UNDER IT (UiBoxBlockSync).  g_boxLive: the box that is
   live on screen - 0 none, 1 the error box, 2 an identity box - raised and lowered ONLY by the title tick and the fault latch,
   read by UiCloseFromEngine (which may not touch MyGUI).  g_boxEscPending: an ESC that gate answered for that box, pressed
   on the next title tick.  EVENTS: boxBlockBuilt (strips cut around a live box, re-cuts included), boxBlockDropped (the
   strips taken away), boxBlockFailed (a strip createWidgetT returned null for), boxBlockedClicks (clicks the strips
   swallowed - clicks meant for Kenshi's menu), boxEscAnswered (ESCs that answered a box instead of reaching Kenshi's quit). */
static volatile LONG   g_boxLive           = 0;
static volatile LONG   g_boxEscPending     = 0;
static volatile LONG64 g_boxBlockBuilt     = 0;
static volatile LONG64 g_boxBlockDropped   = 0;
static volatile LONG64 g_boxBlockFailed    = 0;
static volatile LONG64 g_boxBlockedClicks  = 0;
static volatile LONG64 g_boxEscAnswered    = 0;

/* ------------------------------------------------------------------------------------------------
   U2 - THE COUNTERS FOR ACTING NOW.  Every one is an EVENT count; none of them is a tick count, and the
   names say which (6a lesson 1).  armRequested is what the player asked for, armStarted is what
   ConfigTitleTick actually did (coop::ConfigArmGen()), and the two being unequal at rest is the
   measurement that says a request was dropped - the same shape actionsQueued/actionsRun has.
   ------------------------------------------------------------------------------------------------ */
static volatile LONG64 g_panelArmRequested = 0;   /* START HOSTING / JOIN was pressed and the file was written */
static volatile LONG64 g_panelArmRefused   = 0;   /* ConfigRearmFromFile said no, in words the player was shown */
static volatile LONG64 g_panelArmLate      = 0;   /* the game had already armed this session: settings written for next launch */
static volatile LONG64 g_panelNbSpawned    = 0;   /* CreateProcess for SharedWastelandsServer.exe returned TRUE */
static volatile LONG64 g_panelNbSpawnFail  = 0;   /* CreateProcess refused */
static volatile LONG64 g_panelNbCmdTooLong = 0;   /* B13-b: the command line did not FIT its buffer, so the notebook was NOT started */
static volatile LONG64 g_panelNbNoExe      = 0;   /* SharedWastelandsServer.exe is not beside the DLL */
static volatile LONG64 g_panelNbAlready    = 0;   /* we had already started one and it is still running */
static volatile LONG64 g_panelNbExited     = 0;   /* the one we started has stopped (exit code kept below) */
static volatile LONG64 g_panelGaveUp       = 0;   /* the build-fail cap fired (events, not ticks) */
static volatile LONG64 g_noticeBuilt = 0, g_noticeDestroyed = 0;
static volatile LONG64 g_noticeGaveUp = 0;   /* EVENTS: the notice hit the same cap the panel has, not ticks */
static volatile LONG   g_panelStatusState  = 0;   /* coopui::PanelLinkState, for the verdict line */

/* THE NOTEBOOK PROCESS.  A PROCESS handle, not a widget pointer - the one rule at the top of this file
   is about widget pointers, and this handle is ours until we close it.  TITLE PUMP ONLY.
   It is read with GetExitCodeProcess, and it is stopped whenever this game leaves a HOST without a world (HostLeave: CANCEL,
   X / Escape, a failure box, a HOST cancelled at the title, a new press) - WM_CLOSE to its own hidden close window (it writes
   every queued write, then ends), and TerminateProcess only when it has not ended within coopui::kNbStopGraceMs (the server's
   own drain limit and 5 s). Never waited on: the 4 Hz poll asks. */
static HANDLE g_nbProc      = 0;
static DWORD  g_nbPid       = 0;   /* its process id (finds its close window) */
static int    g_nbStartedKept = 0; /* 1 = the newest one started was a world kept running (--keep-running): it holds its own router entry */
static int    g_nbStopping  = 0;   /* 1 = a stop was asked and the process has not ended yet */
static int    g_nbStopSent  = 0;   /* 1 = WM_CLOSE was posted to its close window */
static DWORD  g_nbStopAtMs  = 0;
static int    g_nbStopOthers = 0;  /* the other games on its roster when the stop was asked */
static int    g_nbStopEndedIt = 0; /* 1 = TerminateProcess was called for this stop (its exit is seen on a later poll) */
static DWORD  g_nbStopEndAtMs = 0;  /* when TerminateProcess was called */
static int    g_nbStopFailedKept = 0;  /* 1 = a stop failed (TerminateProcess refused): the process is kept as this game's */
static volatile LONG64 g_nbStopAsked = 0, g_nbStopClosed = 0, g_nbStopEnded = 0, g_nbStopFailed = 0;
static int    g_nbState     = coopui::kNbNotOurs;
static long   g_nbExitCode  = 0;
static int    g_nbPort      = 0;
static DWORD  g_nbLastPollMs = 0;

/* THE GIVE-UP NOTICE (review-p8i M-2).  The cap's own sentence used to be written into the panel's
   status area on the very frame the panel was closed and could not be rebuilt, so the one message that
   explains why nothing opened had nowhere to appear.  It goes on the TITLE SCREEN instead, in a widget
   of ours beside the MULTIPLAYER button, built and destroyed by the same tick under the same guard. */
static volatile LONG g_noticeWanted = 0;
static std::string   g_noticeText;
static long long     g_noticeSeq = 0, g_noticeShown = -1;
/* AND IT IS CAPPED BY THE SAME RULE THE PANEL IS.  A notice that cannot be created - a parent too small,
   a createWidgetT that returns null - would otherwise be retried at the title pump's ~1,065 Hz for ever,
   which is F709's own shape reintroduced by the fix for F709's sibling.  6a lesson 14, and 6a's warning
   that five of seventeen defects were introduced by the repair for the previous one. */
static long g_noticeFailStreak = 0;

enum UiActionCode
{
    kActNone = 0, kActToggle = 1, kActClose = 2, kActGo = 3, kActPaste = 4,
    kActModeHost = 5, kActModeJoin = 6, kActNotebookMine = 7, kActNotebookFar = 8, kActBack = 9,
    /* mp3: the Host a game screen.  7 and 8 (the two helper ticks) are no longer on screen and are never queued. */
    kActWorldPick = 10 /* ui2: a row of the worlds list was picked (11..14 were the row buttons and Newer / Older) */,
    kActNewWorld = 15, kActDeleteWorld = 16, kActDlgOk = 17, kActDlgCancel = 18,
    kActCopy = 19,  /* mp4: the Hosting screen's Copy */
    /* mp5: the Game options screen.  The rows' codes are ranges, one per row slot. */
    kActGameOptions = 20, kActOptTab0 = 21 /* 21..23 */, kActOptDec0 = 24 /* 24..32 */, kActOptInc0 = 33 /* 33..41 */,
    kActOptTick0 = 42 /* 42..50 */, kActOptDefaults = 51, kActOptDone = 52,
    /* prof3: the Your profiles screen, and the Hosting screen's Choose my profile. */
    kActProfPick = 53 /* ui2: a row of the profiles list was picked (54..58 were the row buttons and Up / Down) */, kActProfPlay = 59, kActProfNew = 60, kActProfDelete = 61,
    kActChooseProfile = 62,
    kActHostProfChange = 63,  /* T-201 PP6': HOST GAME's PROFILE row CHANGE */
    kActNetShow = 64, kActNetCopy = 65,  /* T-510: HOSTING's INTERNET ADDRESS row SHOW / HIDE and COPY */
    kActVpnCopy = 66,                    /* T-631: HOSTING's RADMIN / HAMACHI ADDRESS row COPY */
    kActHostPwShow = 67,                 /* T-290: HOST GAME's PASSWORD row SHOW / HIDE */
    kActFriendPick = 68, kActFriendRefresh = 69,  /* JOIN GAME's friends list: a row picked, REFRESH */
    kActInviteOpen = 70, kActInvitePick = 71, kActInviteSend = 72,  /* HOSTING's INVITE FRIENDS; INVITE FRIENDS' row picked, INVITE */
    kActResetWorld = 73,                                              /* HOST GAME's RESET WORLD */
    kActResetKeep = 74,                                               /* RESET WORLD?'s keep-buildings tick box */
    kActOptDec9 = 75, kActOptInc9 = 76, kActOptTick9 = 77,            /* T-1096: GAME OPTIONS' tenth row (the MULTIPLAYER tab's import rows) */
    kActStartDec = 78, kActStartInc = 79, kActImpPick = 80, kActImpBox = 81,  /* T-1096 part 3: START WITH's arrows; the save picked; a box row clicked */
    kActKeepTick = 82,                                                /* HOST GAME's keep-running tick box */
    kActOptTab3 = 83,                                                 /* T-247: GAME OPTIONS' fourth tab, MODS (21..23 are the first three) */
    kActModsUse = 84, kActModsYes = 85, kActModsNo = 86,              /* T-247: the MODS tab's USE MY MODS FOR THIS WORLD and its question's YES / NO */
    kActModsOrder = 87,                                               /* T-1375: the MODS tab's PUT MY MODS IN THE WORLD'S ORDER */
    kActOptDec10 = 88, kActOptInc10 = 89, kActOptTick10 = 90,         /* T-1392: GAME OPTIONS' eleventh row (MULTIPLAYER with MENUS AND BUILDING shown) */
    kActResetDead = 91, kActResetRel = 92, kActImpDead = 93, kActImpRel = 94,   /* T-1383's four tick boxes; T-1394 (F1117): were 83..86, the MODS tab's numbers, so GAME OPTIONS took their clicks */
    kActOptDec11 = 96, kActOptInc11 = 97, kActOptTick11 = 98,         /* T-1550: GAME OPTIONS' twelfth row (MULTIPLAYER with MENUS AND BUILDING and LOADING AREAS shown) */
    kActRenameWorld = 95,                                             /* T-1505: HOST GAME's RENAME WORLD */
    kActSaves = 99, kActSavePick = 100, kActSaveLoad = 101, kActSaveDelete = 102   /* HOST GAME's SAVES; its window's row picked, LOAD, DELETE */
};
/* T-1394 (F1117): EVERY CLICK CODE IS ONE NUMBER.  A switch may not hold two cases of one value (MSVC C2196), so two codes that share a
   number stop the build here.  Every UiActionCode name is a case, and every member of a range (GAME OPTIONS' rows 0..8, its first three
   tabs) and the retired row-button numbers (11..14, 54..58) too.  A new code is added to the enum AND here; the offline suite
   (t1394_act_codes_unique) fails when an enum name is missing from this list.  Never called. */
inline int UiActionCodesUnique(int a)
{
    switch (a)
    {
    case kActNone: case kActToggle: case kActClose: case kActGo: case kActPaste:
    case kActModeHost: case kActModeJoin: case kActNotebookMine: case kActNotebookFar: case kActBack:
    case kActWorldPick: case kActWorldPick + 1: case kActWorldPick + 2: case kActWorldPick + 3: case kActWorldPick + 4:
    case kActNewWorld: case kActDeleteWorld: case kActDlgOk: case kActDlgCancel: case kActCopy:
    case kActGameOptions: case kActOptTab0: case kActOptTab0 + 1: case kActOptTab0 + 2:
    case kActOptDec0: case kActOptDec0 + 1: case kActOptDec0 + 2: case kActOptDec0 + 3: case kActOptDec0 + 4: case kActOptDec0 + 5: case kActOptDec0 + 6: case kActOptDec0 + 7: case kActOptDec0 + 8:
    case kActOptInc0: case kActOptInc0 + 1: case kActOptInc0 + 2: case kActOptInc0 + 3: case kActOptInc0 + 4: case kActOptInc0 + 5: case kActOptInc0 + 6: case kActOptInc0 + 7: case kActOptInc0 + 8:
    case kActOptTick0: case kActOptTick0 + 1: case kActOptTick0 + 2: case kActOptTick0 + 3: case kActOptTick0 + 4: case kActOptTick0 + 5: case kActOptTick0 + 6: case kActOptTick0 + 7: case kActOptTick0 + 8:
    case kActOptDefaults: case kActOptDone:
    case kActProfPick: case kActProfPick + 1: case kActProfPick + 2: case kActProfPick + 3: case kActProfPick + 4: case kActProfPick + 5:
    case kActProfPlay: case kActProfNew: case kActProfDelete: case kActChooseProfile: case kActHostProfChange:
    case kActNetShow: case kActNetCopy: case kActVpnCopy: case kActHostPwShow: case kActFriendPick: case kActFriendRefresh:
    case kActInviteOpen: case kActInvitePick: case kActInviteSend: case kActResetWorld: case kActResetKeep:
    case kActOptDec9: case kActOptInc9: case kActOptTick9:
    case kActStartDec: case kActStartInc: case kActImpPick: case kActImpBox: case kActKeepTick:
    case kActOptTab3: case kActModsUse: case kActModsYes: case kActModsNo: case kActModsOrder:
    case kActOptDec10: case kActOptInc10: case kActOptTick10:
    case kActOptDec11: case kActOptInc11: case kActOptTick11:
    case kActResetDead: case kActResetRel: case kActImpDead: case kActImpRel: case kActRenameWorld:
    case kActSaves: case kActSavePick: case kActSaveLoad: case kActSaveDelete:
        return 1;
    }
    return 0;
}
/* T-1392 review fix 1: a compile error here = panelstatus.h's GAME OPTIONS click codes (the routing table the offline suite tests) and this enum disagree */
typedef char OptActCodesAgree[(kActGameOptions == coopui::kOptActOpen && kActOptTab0 == coopui::kOptActTab0 && kActOptDec0 == coopui::kOptActDec0
    && kActOptInc0 == coopui::kOptActInc0 && kActOptTick0 == coopui::kOptActTick0 && kActOptDone == coopui::kOptActDone
    && kActOptDec9 == coopui::kOptActDec9 && kActOptInc9 == coopui::kOptActInc9 && kActOptTick9 == coopui::kOptActTick9
    && kActOptTab3 == coopui::kOptActTab3 && kActModsOrder == coopui::kOptActModsOrder
    && kActOptDec10 == coopui::kOptActDec10 && kActOptInc10 == coopui::kOptActInc10 && kActOptTick10 == coopui::kOptActTick10
    && kActOptDec11 == coopui::kOptActDec11 && kActOptInc11 == coopui::kOptActInc11 && kActOptTick11 == coopui::kOptActTick11) ? 1 : -1];

/* TITLE PUMP ONLY, and deliberately NOT behind a lock.  design-ui-panel 1.4.3 asks for a CRITICAL_SECTION.
   In U1 the only code that runs off the title pump is the click handlers, and they touch nothing but the
   interlocked longs above; every string below is written and read on the title pump alone.  A lock here
   would be a load-time initialiser and a false claim of thread safety.  U2 adds work that may read this
   state from elsewhere and must revisit this deliberately. */
static long        g_panelMode          = 0;   /* 0 HOST, 1 JOIN */
static long        g_panelNotebookMine  = 1;   /* 1 = run the notebook for me (U2's job), 0 = one already running */
static long        g_panelScreen        = 0;   /* mp1: 0 = Multiplayer (your name), 1 = Host a game, 2 = Join a game; mp3: 3 = New world, 4 = Delete world?; mp4: 5 = Hosting; mp5: 6 = Game options; T-290: 8 = PASSWORD REQUIRED */
/* prof3 (design-mpmenu1 section 8): screen 7 = [F] Your profiles in this world, with two small dialogs over it (g_profDlg 1 =
   New profile's name, 2 = Delete profile?).  The rows are the store's last PROFILES answer, copied by UiProfilesPoll. */
static std::vector<StoreProfRow> g_profList;
static unsigned        g_profCapUi = 0, g_profSel = 0;
static std::string     g_profCapWorld;   /* the world folder whose rules.txt g_profCapUi was last read from ("" = a running world's answer, or none) */
static long            g_profDlg = 0, g_profBusy = 0, g_profEverShown = 0;
/* ui2: the profiles list is refilled only when g_profList changed (UiProfilesPoll bumps g_profListGen), never on a push that
   only moves the pick - a refill would lose the player's scroll position.  -1 = the list on screen was just created. */
static long long       g_profListGen = 0, g_profListShown = -1;
static long long       g_profSeqSeen = 0;
static std::string     g_profSay;
/* T-1584: the one-time update backup on the title panel. g_ubHostName: a HOST press waiting for its backup (it goes on the moment the
   backup ends - nothing waits for the end line, owner 2075); g_ubSay: a joiner's start / end line on PROFILES' own message line
   (PanelProfStatus). */
static std::string     g_ubHostName, g_ubSay;
static int             g_ubLineShown = 0;
static int             g_ubPanelOn = 0;       /* the progress panel shows the running copy */
static DWORD           g_ubPanelTriedAt = 0;  /* a panel that could not be shown is tried again a second later */
static std::string     g_ubPanelWords;
static int             g_profPushWanted = 0;
static const int       kProfReqNew = 1, kProfReqDelete = 2;   /* coopprof::kReqNew / kReqDelete (src/common/profiles.h), as command_channel.cpp passes them */
static volatile LONG64 g_profilesShown = 0, g_profPicked = 0, g_profNewAsked = 0, g_profDeleteConfirmed = 0, g_profRefusedAtCap = 0, g_profRefusedShown = 0;
static std::string g_fName;                    /* mp1: the Your name box (cfg playername=) */
/* T-290: the two PASSWORD boxes' text - memory only, never logged, written to no file.  HOST GAME's empties when the panel opens,
   when HOST GAME is opened from MULTIPLAYER and once a HOST press is done (a CAN'T HOST box keeps it for the retry); PASSWORD
   REQUIRED's each time that screen shows or is left, and when the panel closes.  g_hostPwShown: HOST GAME's
   box shows its text (SHOW pressed) in place of the stars. */
static std::string g_fHostPw, g_fJoinPw;
static long        g_hostPwShown        = 0;
static long        g_joinPwFromLever    = 0;   /* T-290: the TEST-ONLY joinpw lever set the join password for JOIN GAME's next press */
/* JOIN GAME's friends list (net/steam_friends.cpp reads it).  The picked row is kept by the friend's id, so a re-read or a sort keeps it;
   typing in the IP ADDRESS box drops it.  A JOIN with a row picked dials that friend over Steam (steam:<id>, the route a typed steam:<id>
   takes) and says "Connecting..."; PASSWORD REQUIRED's JOIN dials the same friend again.  A friend's join leaves player.cfg's last
   address (the IP ADDRESS box's next pre-fill) as it was. */
static unsigned long long g_friendSelId = 0;     /* the picked row's friend (0 = none) */
static std::vector<steamfriends::InviteRow> g_inviteRows;   /* INVITE FRIENDS' rows as shown */
static unsigned long long g_inviteSelId = 0;   /* INVITE FRIENDS' picked row's friend (0 = none) */
static long g_inviteShownGen = -1;             /* SteamFriendsGen when the rows were read; -1 = read on the next push */
static std::string g_inviteSay;                /* INVITE FRIENDS' status line: the last invite's answer */
static void PanelPushInvite(MyGUI::Gui* gui);
static std::string        g_friendSelName;
static unsigned long long g_friendJoinId = 0;    /* the friend the current JOIN dials (0 = the IP ADDRESS box's address); its line says Connecting... */
static int                g_friendJoinFrom = steamfriends::kFromList;   /* where the current JOIN came from (the log's word) */
static std::vector<steamfriends::FriendRow> g_friendRows;   /* the rows as shown, in the list's insertion order */
static long               g_friendListShownGen = -1;        /* SteamFriendsGen() when the rows were read */
static int                g_friendShows = -1;               /* steamfriends::kShow* as shown; -1 = not read yet */
static void PanelPushFriends(MyGUI::Gui* gui);
static int         g_pwFocusWanted      = 0;   /* T-290: PASSWORD REQUIRED's box takes the key focus once that screen is up */
static long        g_panelNameOkShown   = -1;  /* mp1: what Host a game / Join a game were last enabled as (-1 = not yet) */
static std::string g_panelNameHintShown;       /* mp1: the line under Your name as last shown */
static long        g_panelTryShown      = -1;  /* mp1: whether Try again was last shown (-1 = not yet) */
static int         g_panelJoinGaveUp    = 0;   /* mp1: coopui::PanelJoinGaveUp at the last status build */
static std::string g_fPort, g_fNotebookAddr, g_fJoinAddr, g_fWorld, g_fSlot;
static std::string g_fJoinPort;   /* T-793: JOIN BY ADDRESS's PORT box (decision 960); coopui::kPanelDefaultGamePort until changed */
/* T-793: ADDRESS text that carries its own port ("host:7778", "[::1]:7778") hands the number to PORT - coopcfg::CfgJoinTakePort.  True
   when it moved something.  Never a steam:<id> or a bare IPv6 literal. */
static bool PanelJoinMovePort()
{
    std::string host, port;
    if (!coopcfg::CfgJoinTakePort(g_fJoinAddr, &host, &port)) return false;
    g_fJoinAddr = host;
    g_fJoinPort = port;
    return true;
}
/* The address the current JOIN dials, and the line a press shows: Starting "<world>"... for HOST, Connecting to <address>... for a typed
   address, Connecting... for a friend's game (no name, no id). */
static std::string PanelJoinDialAddr() { return g_friendJoinId != 0 ? relaybridge::SteamAddressText(g_friendJoinId) : g_fJoinAddr; }
static std::string PanelPressLine(int mode, const std::string& world, const std::string& addr)
{
    return steamfriends::PressLineText((mode == 2 && g_friendJoinId != 0) ? 1 : 0, coopui::PressStatusText(mode == 1 ? 0 : 1, world, addr));
}
/* mp3 (design-mpmenu1 section 4) - the Host a game screen's worlds, read from disk when the screen opens and after a
   New world or a Delete, never per tick.  g_fWorld / g_fSlot are now SET from the picked world at Host (the boxes are
   gone), and g_panelNotebookMine stays 1: this computer's own helper, always. */
static std::vector<coopworld::WorldRow> g_worlds;
static std::vector<int> g_worldFresh;          /* parallel to g_worlds: 1 = the folder holds nothing but world.txt */
static std::string      g_worldSel;            /* the picked world's FOLDER name ("" = none) */
/* ui2: the worlds list is refilled only when g_worlds was re-read (PanelScanWorlds bumps g_worldListGen: the screen opening,
   New world, Delete), never on a push that only moves the pick.  -1 = the list on screen was just created. */
static long long        g_worldListGen = 0, g_worldListShown = -1;
static std::string      g_fNewWorld;           /* the New world box */
static std::string      g_dlgText;             /* what the open dialog says */
static std::string      g_dlgTail;             /* RESET WORLD?'s last paragraph, under its tick box */
static std::string      g_nbWorld;             /* the folder of the world this computer's helper was started for ("" = none) */
static std::string      g_nbLogPath;           /* the log file of the world server this game last started; kept after it ends, so a bug
                                                  report made after the server stopped or crashed still carries its log ("" = none) */
static std::string      g_nbProgressPath;      /* T-1403: that server's start-up progress file (startprogress.h; "" = this game started none) */
static long             g_walkSlowSec = 0;     /* T-1403 TEST ONLY (walkslow): the next world server started gets --walk-slow-sec this (0 = none) */
static long             g_walkHoldAt  = 0;     /* T-1403 TEST ONLY (walkslow hold): ... --walk-hold-at this (0 = none); both used once */
static volatile LONG64  g_worldScans = 0, g_worldsListed = 0, g_worldsSkipped = 0, g_worldsCreated = 0, g_worldCreateFailed = 0;
static volatile LONG64  g_worldsDeleted = 0, g_worldDeleteRefused = 0, g_worldDeleteFailed = 0;
static long            g_worldDlg = 0;         /* the dialog screen 4 shows: coopui::kWorldDlgReset = RESET WORLD?, else DELETE WORLD? */
/* HOST GAME's keep-running box (keeprun.h). Remembered while this game runs only: the settings file has no line for it. */
static int              g_keepTicked = 0;
static std::vector<int> g_worldRunning;        /* parallel to g_worlds: 1 = "running now" - its lock held by a world server this game did not start, its host.key whole */
static std::string      g_keepPickFolder;      /* the picked world while it runs now ("" = it does not), with its host.key's secret and port */
static std::string      g_keepPickToken;
static unsigned int     g_keepPickPort = 0;
static int              g_keepPickPwHas = -1;  /* T-1255 D (owner 1515): the picked world has a world password of its own (StoreWorldPwHas: 1 yes, 0 no, -1 not known) - read at each push of the worlds list (events, never per frame) */
static std::string      g_keepPortBefore;      /* the PORT box's text before a running-now pick showed the saved port; given back when the pick moves */
static int              g_keepPortSwapped = 0;
static std::string      g_keepStopFolder, g_keepStopName;   /* STOP WORLD confirmed: the world whose lock is watched until it is released */
static std::string      g_keepNoteShown;       /* the note's text on screen (PanelLayout measures it) */
static std::string      g_keepShownSig;        /* the keep widgets' state last pushed ("" = push them) */
static void PanelKeepPickRefresh();
static void PanelKeepCheck(MyGUI::Gui* gui);
static int PanelKeepPickRunning() { return (!g_keepPickFolder.empty() && g_keepPickFolder == g_worldSel) ? 1 : 0; }
/* T-1254 B1 (keeprun::OlderRunningMark / OlderRunningNow): the run of a world running now whose world server answered a HOST press with
   the version refusal - its folder and host.key secret. While that run is the pick, HOST writes no password line into its rules.txt
   and HOST GAME's status line says keeprun::kOlderRunningLine. g_pressKeepFolder / g_pressKeepToken: the running-now world the HOST
   press in progress joins ("" = none). */
static std::string g_keepOlderFolder, g_keepOlderToken, g_pressKeepFolder, g_pressKeepToken;
static int PanelKeepPickOlder() { return keeprun::OlderRunningNow(PanelKeepPickRunning(), g_keepOlderFolder, g_keepOlderToken, g_keepPickFolder, g_keepPickToken); }
static int PanelWorldRunningAt(size_t k) { return (k < g_worldRunning.size() && g_worldRunning[k] != 0) ? 1 : 0; }
/* SAVES OF <WORLD> (screen coopui::kScreenSaves): the world it was opened for, that world's saves newest first as last read, the picked
   one's folder, and the last line said there. The list's rows are filled again when g_saveListGen moved. */
static std::string      g_saveFolder, g_saveWorld;     /* the world's folder and name */
static std::vector<worldsave::SaveRow> g_saves;
static std::string      g_saveSel, g_saveSay;
static long long        g_saveListGen = 0, g_saveListShown = -1;
static int              g_saveRead = 0;                /* 1 = g_saves is what the disk held; 0 = still being read */
static int              g_saveJob = 0;                 /* g_resetProc runs: 1 --load-save, 2 --delete-save, 0 neither */
static std::string      g_saveJobWhen;                 /* the MADE text of the save it runs on */
static std::string      g_saveHalfLoaded;              /* a load that stopped between its two renames and is being finished: the world ("" = none) */
static volatile LONG64  g_savesLoaded = 0, g_saveLoadFailed = 0, g_savesDeleted = 0, g_saveDeleteFailed = 0;
static HANDLE          g_resetProc = 0;        /* the world server running --reset-world (or T-1505 --rename-world) for this panel (0 = none) */
static bool            g_resetRename = false;  /* T-1505: g_resetProc runs --rename-world (its end is PanelRenameEnd, not PanelResetEnd) */
static std::string     g_renameTo;             /* T-1505: the name it gives the world g_resetName names */
static std::string     g_resetName;            /* the world it resets */
static std::string     g_resetSay;             /* the reset's last status line ("" = no reset pressed in this session) */
static DWORD           g_resetLastPollMs = 0;
static volatile LONG64 g_worldsReset = 0, g_worldResetFailed = 0;
/* mp4 (design-mpmenu1 section 6) - the Hosting screen.  The address is read from Windows when the screen opens, never
   per tick; the players list is rebuilt with the status area (4 Hz) and pushed only when its words change. */
static std::string     g_hostHomeAddr;        /* this computer's home-network IPv4 ("" = none found) */
/* T-631 (owner 570): the game VPN found when HOSTING opened (coopui::kGameVpn*) and this computer's address on it, shown in
   the open on its own row and never written to the log (only "vpn=radmin|hamachi|none"). */
static int             g_hostVpnKind = coopui::kGameVpnNone;
static std::string     g_hostVpnAddr;
static std::string     g_hostCopyNote;        /* what the last Copy did, in words ("" = no Copy yet) */
static std::string     g_hostingPlayersShown; /* the players list as last pushed */
static volatile LONG64 g_hostingShown = 0, g_homeAddrFound = 0, g_homeAddrMissing = 0, g_addrCopied = 0, g_addrCopyFailed = 0;
/* The INTERNET ADDRESS row (owner 439 / 452): the address the home router reports, asked for on the router thread (upnp.cpp
   UpnpAddrAsk) when HOSTING opens; when the router gives none, the lookup websites (upnp.cpp UpnpLookupAsk), asked on SHOW or
   COPY.  Both answers are polled by the status build; the decisions are coopui's (panelstatus.h PanelNetAddrPress /
   PanelNetRouterAnswer / PanelNetLookupAnswer).  Hidden until SHOW, hidden again every time the window opens.  Never logged. */
static int             g_netAddrState = coopui::kNetAddrAsking;   /* coopui::kNetAddr* */
static std::string     g_netAddrIp;           /* the internet address ("" = none) */
static int             g_netAddrShown = 0;    /* 1 = SHOW pressed: the address is on screen */
static int             g_netAddrPending = coopui::kNetPressNone;   /* a SHOW / COPY press waiting for an address */
static long            g_netAddrAskId = 0;    /* the router thread's ask number (0 = none) */
static long            g_netAddrLookId = 0;   /* the lookup worker's ask number (0 = none) */
static int             g_netAddrPushed = 0;   /* 0 = the row's widgets need the state above */
static volatile LONG64 g_netAddrFound = 0, g_netAddrMissing = 0, g_netAddrShowPressed = 0;
static volatile LONG64 g_netAddrLookAsked = 0, g_netAddrLookFound = 0, g_netAddrLookFailed = 0;
/* mp5 (design-mpmenu1 section 5) - the Game options screen.  TITLE PUMP ONLY.  A row's value is the notebook's own text
   for it; `base` is what the screen opened with (the world's options.txt, else this game's own live value, else the
   design's default), and Done hands on only the rows that differ from it. */
static long        g_optTab = 0;
static std::string g_optWorld;                                    /* the world FOLDER the screen is showing */
static std::string g_optVal[coopui::kOptCount];
static std::string g_optBase[coopui::kOptCount];
static std::string g_optFeeTyped;    /* T-556: the RESURRECTION FEE box's digits as typed (TITLE PUMP) */
static std::string g_optFeeOpened;   /* ... and the amount the screen opened with - an empty box stands for it */
static std::string g_optChosenWorld;                              /* the world the last Done was for ("" = none) */
static std::vector<std::pair<std::string, std::string> > g_optChosen;   /* ... and the rows it changed */
static std::string g_optHandedWorld;                              /* the world the last hand-over (a HOST press, a Done while hosting) was for */
static std::vector<std::pair<std::string, std::string> > g_optHanded;   /* ... and the rows (key and value) that went with it */
static volatile LONG64 g_optOpened = 0, g_optDoneCount = 0, g_optHandedOver = 0, g_optFileRead = 0;
/* Screen 6 IN A RUNNING WORLD (mockups-t1158.md screen 6), opened from the pause menu's MULTIPLAYER window and shown in the HOSTING
   window's place over the pause menu (UiOptWorldOpen). MAIN THREAD (the in-world pump's tail). */
static int         g_optBuiltLay = -1, g_optBuiltRowH = 0;   /* T-1392 review fix 4: the GAME OPTIONS layout and row height the panel was built with */
static int         g_optInWorld = 0;      /* 1 = screen 6 shows the running world's rules (not a title-screen world's) */
static std::string g_optWorldTitle;       /* the running world's name, for the window's title */
static int         g_optWorldDone = 0;    /* 1 = its DONE was pressed: the window closes */
static int         g_optCtlShown = -1;    /* the controls' state the rows were last pushed with (1 lit, 0 greyed) */
static long        g_optWorldGen = 0;     /* the world's OPTIONS map the rows were last read from (SettingsWorldValuesGen) */
static const char* const kOptAdminLineName = "SWOptAdminOnlyLine";   /* "Only an admin can change these." over DEFAULTS and DONE */
/* T-247 (the approved page, version 3 sections 1-2): the MODS tab's lines under DIFFERENT MODS, its button, and the button's question in
   a box of its own titled WORLD'S MODS (YES / NO) */
static const char* const kOptModsWorldName = "SWOptModsWorld";
static const char* const kOptModsYourName  = "SWOptModsYour";
static const char* const kOptModsUseName   = "SWOptModsUse";
static const char* const kOptModsAskName   = "SWOptModsAsk";
static const char* const kOptModsYesName   = "SWOptModsYes";
static const char* const kOptModsNoName    = "SWOptModsNo";
static const char* const kOptModsAskTextName = "SWOptModsAskText";
static int g_optModsAsking = 0;   /* T-247: USE MY MODS FOR THIS WORLD was pressed - its WORLD'S MODS box is up until YES or NO; T-1375: kOptModsAskOrder / kOptModsAskOrderDone */
static const char* const kOptModsOrderName = "SWOptModsOrder";   /* T-1375: the MODS tab's PUT MY MODS IN THE WORLD'S ORDER (row 4) */
/* T-1375: the tab's question box serves both buttons - 1 WORLD'S MODS (USE MY MODS, admins), 2 MOD ORDER's question (anyone), 3 MOD ORDER's
   after-YES sentence with OK in NO's place (anyone) */
enum { kOptModsAskUse = 1, kOptModsAskOrder = 2, kOptModsAskOrderDone = 3, kOptModsAskOrderFailed = 4 };   /* T-1375: Done / Failed are the after-YES box (sentence and OK) */
static bool OptModsAfterYes() { return g_optModsAsking == kOptModsAskOrderDone || g_optModsAsking == kOptModsAskOrderFailed; }
/* T-1375: the world list's active rows this game last put its mod list files in the order of (either road) - the MODS tab then says
   the new order waits for a restart (coopmods::ModsOrderTabState) */
static std::vector<std::string> g_modsOrderWrittenFor;
/* T-1375: a YES whose order could not be written. Owner 1710 a: the player sees coopmods::kModsOrderFailed where the after-YES
   words would have shown (shown = 1); the [MODS] refused line above says why, this line says which road. */
static void ModsOrderWriteFailed(const char* road, int shown)
{
    ErrorLog(std::string("[UI] YES on the MOD ORDER box (") + road + ") - the mod order was NOT changed (the [MODS] line above says why); "
             + (shown != 0 ? "the 'could not be changed' words are shown" : "nothing is shown - the order no longer differs"));
}
static int UiOptAdminNow() { return (g_optInWorld != 0 && AdminNow()) ? 1 : 0; }
static int UiOptControlsLit() { return coopui::OptControlsLit(g_optInWorld, UiOptAdminNow()); }
static std::string g_panelStatus;
static long long   g_panelStatusSeq   = 0;
static long long   g_panelStatusShown = -1;
static bool        g_panelDefaultsDone = false;
static DWORD       g_panelLastMirrorMs = 0;
static long        g_panelFailStreak   = 0;
static long long   g_panelBuildLogs    = 0;
static const long  kPanelFailStreakCap = 5;    /* 6a lesson 14: a corrective that cannot work must give up */
static const DWORD kPanelMirrorMs      = 250;
/* U2: the status area is rebuilt at most four times a second.  The title pump runs at ~1,065 Hz (F655);
   building the string allocates and setCaption constructs a UString, so at that rate this would be
   thousands of allocations a second for a line nobody can read changing that fast (design 3.1). */
static const DWORD kPanelStatusMs      = 250;
static DWORD       g_panelLastStatusMs = 0;

/* U2: the three role numbers coopui uses must be the three coop::RoleId uses - a pure header may include
   neither, so the agreement is asserted here, at the one place both are visible.  A negative array size
   is a compile error, so they cannot drift apart unnoticed (config.cpp carries the same shape for
   coopcfg). */
typedef char CoopUiRoleValuesAgree[
    (coopui::kPanelRoleSingle == kRoleSingle && coopui::kPanelRoleHost == kRoleHost
     && coopui::kPanelRoleClient == kRoleClient) ? 1 : -1];

// ------------------------------------------------------------------------------------------------
// THE CLICK HANDLERS.  Two interlocked writes each, and nothing else, ever.  They run on MyGUI's input
// thread, OUTSIDE the fault guard (review-p7z M-5), so anything they touched would be unprotected and
// unordered against the tick.
// ------------------------------------------------------------------------------------------------
static void UiQueue(int code)
{
    ::InterlockedExchange(&g_uiAction, (LONG)code);
    ::InterlockedIncrement64(&g_uiActionsQueued);
}
static void OnMultiplayerClicked(MyGUI::Widget* /*sender*/)
{
    ::InterlockedIncrement64(&g_uiClicks);
    UiQueue(kActToggle);
}
static void OnCoopBackClicked(MyGUI::Widget*)         { UiQueue(kActBack); }    /* mp1: Back - a screen back, and off the Multiplayer screen it closes */
static void OnCoopGoClicked(MyGUI::Widget*)           { UiQueue(kActGo); }
static void OnCoopPasteClicked(MyGUI::Widget*)        { UiQueue(kActPaste); }
static void OnFriendRefreshClicked(MyGUI::Widget*)    { UiQueue(kActFriendRefresh); }   /* JOIN GAME's REFRESH */
static void OnFriendListPicked(MyGUI::MultiListBox*, size_t) { UiQueue(kActFriendPick); }   /* JOIN GAME's friends list */
static void OnInviteOpenClicked(MyGUI::Widget*)       { UiQueue(kActInviteOpen); }   /* HOSTING's INVITE FRIENDS */
static void OnInviteListPicked(MyGUI::MultiListBox*, size_t) { UiQueue(kActInvitePick); }   /* INVITE FRIENDS' list */
static void OnInviteSendClicked(MyGUI::Widget*)       { UiQueue(kActInviteSend); }   /* INVITE FRIENDS' INVITE */
static void OnCoopCopyClicked(MyGUI::Widget*)         { UiQueue(kActCopy); }   /* mp4 */
static void OnNetAddrShowClicked(MyGUI::Widget*)      { UiQueue(kActNetShow); }   /* T-510 */
static void OnNetAddrCopyClicked(MyGUI::Widget*)      { UiQueue(kActNetCopy); }   /* T-510 */
static void OnVpnAddrCopyClicked(MyGUI::Widget*)      { UiQueue(kActVpnCopy); }   /* T-631 */
static void OnHostPwShowClicked(MyGUI::Widget*)       { UiQueue(kActHostPwShow); }   /* T-290 */
static void OnCoopModeHostClicked(MyGUI::Widget*)     { UiQueue(kActModeHost); }
static void OnCoopModeJoinClicked(MyGUI::Widget*)     { UiQueue(kActModeJoin); }
/* ui2: the worlds list's pick (mouse or keys).  No index is carried: the tick reads the list's selected row back on the
   title pump, inside the guard, so this stays the same two interlocked writes as every other handler. */
static void OnCoopWorldListPicked(MyGUI::MultiListBox*, size_t) { UiQueue(kActWorldPick); }   /* mp3: the Host a game screen */
static void OnCoopNewWorldClicked(MyGUI::Widget*)     { UiQueue(kActNewWorld); }
static void OnCoopDeleteWorldClicked(MyGUI::Widget*)  { UiQueue(kActDeleteWorld); }
static void OnResetWorldClicked(MyGUI::Widget*)       { UiQueue(kActResetWorld); }
static void OnRenameWorldClicked(MyGUI::Widget*)      { UiQueue(kActRenameWorld); }   /* T-1505 */
static void OnSavesClicked(MyGUI::Widget*)            { UiQueue(kActSaves); }
static void OnSaveListPicked(MyGUI::MultiListBox*, size_t) { UiQueue(kActSavePick); }   /* SAVES OF <WORLD>'s list */
static void OnSaveLoadClicked(MyGUI::Widget*)         { UiQueue(kActSaveLoad); }
static void OnSaveDeleteClicked(MyGUI::Widget*)       { UiQueue(kActSaveDelete); }
static void OnResetKeepClicked(MyGUI::Widget*)        { UiQueue(kActResetKeep); }
static void OnResetDeadClicked(MyGUI::Widget*)        { UiQueue(kActResetDead); }   /* T-1383 */
static void OnResetRelClicked(MyGUI::Widget*)         { UiQueue(kActResetRel); }
static void OnImpDeadClicked(MyGUI::Widget*)          { UiQueue(kActImpDead); }
static void OnImpRelClicked(MyGUI::Widget*)           { UiQueue(kActImpRel); }
static void OnKeepRunClicked(MyGUI::Widget*)          { UiQueue(kActKeepTick); }
static void OnCoopDlgOkClicked(MyGUI::Widget*)        { UiQueue(kActDlgOk); }
static void OnCoopDlgCancelClicked(MyGUI::Widget*)    { UiQueue(kActDlgCancel); }
/* mp5: the Game options screen.  One handler per button, as everywhere here - the handler IS the row, so nothing has
   to be read back from the sender. */
#define COOP_OPT_CLICK(fn, code) static void fn(MyGUI::Widget*) { UiQueue(code); }
COOP_OPT_CLICK(OnCoopGameOptionsClicked, kActGameOptions)
COOP_OPT_CLICK(OnCoopOptTab0, kActOptTab0)     COOP_OPT_CLICK(OnCoopOptTab1, kActOptTab0 + 1)  COOP_OPT_CLICK(OnCoopOptTab2, kActOptTab0 + 2)
COOP_OPT_CLICK(OnCoopOptDec0, kActOptDec0)     COOP_OPT_CLICK(OnCoopOptDec1, kActOptDec0 + 1)  COOP_OPT_CLICK(OnCoopOptDec2, kActOptDec0 + 2)
COOP_OPT_CLICK(OnCoopOptDec3, kActOptDec0 + 3) COOP_OPT_CLICK(OnCoopOptDec4, kActOptDec0 + 4)  COOP_OPT_CLICK(OnCoopOptDec5, kActOptDec0 + 5)
COOP_OPT_CLICK(OnCoopOptDec6, kActOptDec0 + 6) COOP_OPT_CLICK(OnCoopOptDec7, kActOptDec0 + 7)  COOP_OPT_CLICK(OnCoopOptDec8, kActOptDec0 + 8)
COOP_OPT_CLICK(OnCoopOptInc0, kActOptInc0)     COOP_OPT_CLICK(OnCoopOptInc1, kActOptInc0 + 1)  COOP_OPT_CLICK(OnCoopOptInc2, kActOptInc0 + 2)
COOP_OPT_CLICK(OnCoopOptInc3, kActOptInc0 + 3) COOP_OPT_CLICK(OnCoopOptInc4, kActOptInc0 + 4)  COOP_OPT_CLICK(OnCoopOptInc5, kActOptInc0 + 5)
COOP_OPT_CLICK(OnCoopOptInc6, kActOptInc0 + 6) COOP_OPT_CLICK(OnCoopOptInc7, kActOptInc0 + 7)  COOP_OPT_CLICK(OnCoopOptInc8, kActOptInc0 + 8)
COOP_OPT_CLICK(OnCoopOptTick0, kActOptTick0)     COOP_OPT_CLICK(OnCoopOptTick1, kActOptTick0 + 1) COOP_OPT_CLICK(OnCoopOptTick2, kActOptTick0 + 2)
COOP_OPT_CLICK(OnCoopOptTick3, kActOptTick0 + 3) COOP_OPT_CLICK(OnCoopOptTick4, kActOptTick0 + 4) COOP_OPT_CLICK(OnCoopOptTick5, kActOptTick0 + 5)
COOP_OPT_CLICK(OnCoopOptTick6, kActOptTick0 + 6) COOP_OPT_CLICK(OnCoopOptTick7, kActOptTick0 + 7) COOP_OPT_CLICK(OnCoopOptTick8, kActOptTick0 + 8)
COOP_OPT_CLICK(OnCoopOptDefaults, kActOptDefaults)
COOP_OPT_CLICK(OnCoopOptDone, kActOptDone)
COOP_OPT_CLICK(OnCoopOptDec9, kActOptDec9) COOP_OPT_CLICK(OnCoopOptInc9, kActOptInc9) COOP_OPT_CLICK(OnCoopOptTick9, kActOptTick9)   /* T-1096 */
COOP_OPT_CLICK(OnCoopOptTab3, kActOptTab3) COOP_OPT_CLICK(OnCoopModsUse, kActModsUse) COOP_OPT_CLICK(OnCoopModsYes, kActModsYes) COOP_OPT_CLICK(OnCoopModsNo, kActModsNo)   /* T-247 */
COOP_OPT_CLICK(OnCoopModsOrder, kActModsOrder)   /* T-1375 */
COOP_OPT_CLICK(OnCoopOptDec10, kActOptDec10) COOP_OPT_CLICK(OnCoopOptInc10, kActOptInc10) COOP_OPT_CLICK(OnCoopOptTick10, kActOptTick10)   /* T-1392 */
COOP_OPT_CLICK(OnCoopOptDec11, kActOptDec11) COOP_OPT_CLICK(OnCoopOptInc11, kActOptInc11) COOP_OPT_CLICK(OnCoopOptTick11, kActOptTick11)   /* T-1550 */
#undef COOP_OPT_CLICK
typedef void (*CoopClickFn)(MyGUI::Widget*);
static const CoopClickFn kOptTabFns[coopui::kOptTabCount] = { OnCoopOptTab0, OnCoopOptTab1, OnCoopOptTab2, OnCoopOptTab3 };
static const CoopClickFn kOptDecFns[coopui::kOptRowsShown] = { OnCoopOptDec0, OnCoopOptDec1, OnCoopOptDec2, OnCoopOptDec3, OnCoopOptDec4, OnCoopOptDec5, OnCoopOptDec6, OnCoopOptDec7, OnCoopOptDec8, OnCoopOptDec9, OnCoopOptDec10, OnCoopOptDec11 };
static const CoopClickFn kOptIncFns[coopui::kOptRowsShown] = { OnCoopOptInc0, OnCoopOptInc1, OnCoopOptInc2, OnCoopOptInc3, OnCoopOptInc4, OnCoopOptInc5, OnCoopOptInc6, OnCoopOptInc7, OnCoopOptInc8, OnCoopOptInc9, OnCoopOptInc10, OnCoopOptInc11 };
static const CoopClickFn kOptTickFns[coopui::kOptRowsShown] = { OnCoopOptTick0, OnCoopOptTick1, OnCoopOptTick2, OnCoopOptTick3, OnCoopOptTick4, OnCoopOptTick5, OnCoopOptTick6, OnCoopOptTick7, OnCoopOptTick8, OnCoopOptTick9, OnCoopOptTick10, OnCoopOptTick11 };
/* prof3: the Your profiles screen's buttons, one handler each, and the Hosting screen's Choose my profile. */
static void OnCoopProfListPicked(MyGUI::MultiListBox*, size_t) { UiQueue(kActProfPick); }   /* ui2: as the worlds list's */
/* ui2b - THE COLUMN HEADS' SORT.  A click on a head sorts the list by that column with MultiListBox's own compare, a plain
   text "<" unless requestOperatorLess is set (MyGUI_MultiListBox.h) - so LAST PLAYED sorted "2 days ago" before "yesterday"
   and capitals before lower case.  These compares replace it: LAST PLAYED by the time behind the words, newest first (the
   head's second click reverses it, MultiListBox's own swap), every other column by text with case ignored.  The words to a
   time map is rebuilt with the rows (PanelPushWorlds / PanelPushProfiles, the title pump - the same thread MyGUI sorts on);
   rows with the same words are equal, which is right because one wording covers one unbroken stretch of time (panelstatus.h,
   swept offline).  Never played / not played yet / unknown go below every played row. */
static std::map<std::string, long long> g_worldPlayedKey;   /* the worlds list's LAST PLAYED words -> the newest time behind them */
static std::map<std::string, long long> g_profPlayedKey;    /* the same for the profiles list */
static const long long kPlayedKeyFresh = -1, kPlayedKeyNone = -2, kPlayedKeyStray = -3;
static void UiPlayedKeyNote(std::map<std::string, long long>& m, const std::string& words, long long key)
{
    std::map<std::string, long long>::iterator it = m.find(words);
    if (it == m.end()) m[words] = key;
    else if (key > it->second) it->second = key;
}
static long long UiPlayedKey(const std::map<std::string, long long>& m, const MyGUI::UString& s)
{
    const char* p = s.asUTF8_c_str();
    std::map<std::string, long long>::const_iterator it = m.find(std::string(p != 0 ? p : ""));
    return it != m.end() ? it->second : kPlayedKeyStray;
}
static void UiListLess(const std::map<std::string, long long>& m, size_t playedCol, size_t col,
                       const MyGUI::UString& a, const MyGUI::UString& b, bool& less)
{
    if (col == playedCol) { less = UiPlayedKey(m, a) > UiPlayedKey(m, b); return; }
    const char* pa = a.asUTF8_c_str();
    const char* pb = b.asUTF8_c_str();
    less = _stricmp(pa != 0 ? pa : "", pb != 0 ? pb : "") < 0;
}
static void OnCoopWorldListLess(MyGUI::MultiListBox*, size_t col, const MyGUI::UString& a, const MyGUI::UString& b, bool& less)
{ UiListLess(g_worldPlayedKey, 1, col, a, b, less); }   /* WORLD / LAST PLAYED */
static void OnCoopProfListLess(MyGUI::MultiListBox*, size_t col, const MyGUI::UString& a, const MyGUI::UString& b, bool& less)
{ UiListLess(g_profPlayedKey, 2, col, a, b, less); }    /* NAME / FACTION / LAST PLAYED */
static std::map<std::string, long long> g_saveMadeKey, g_saveSizeKey;   /* the saves list's MADE words -> the time, its SIZE words -> the bytes */
static void OnSaveListLess(MyGUI::MultiListBox*, size_t col, const MyGUI::UString& a, const MyGUI::UString& b, bool& less)
{ UiListLess(col == 2 ? g_saveSizeKey : g_saveMadeKey, col == 1 ? MyGUI::ITEM_NONE : col, col, a, b, less); }   /* MADE newest first, SIZE largest first, HOW by its words */
static void OnCoopProfPlayClicked(MyGUI::Widget*)   { UiQueue(kActProfPlay); }
static void OnCoopProfNewClicked(MyGUI::Widget*)    { UiQueue(kActProfNew); }
/* T-1096 part 3: NEW PROFILE's START WITH arrows; IMPORT FROM SINGLE PLAYER's list pick (read back on the title pump) and its two boxes
   (nothing to pick there - the push clears the highlight); LAST PLAYED sorts by time, as the worlds list's. */
static std::map<std::string, long long> g_impPlayedKey;
static void OnStartDecClicked(MyGUI::Widget*) { UiQueue(kActStartDec); }
static void OnStartIncClicked(MyGUI::Widget*) { UiQueue(kActStartInc); }
static void OnImpListPicked(MyGUI::MultiListBox*, size_t) { UiQueue(kActImpPick); }
static void OnImpBoxPicked(MyGUI::MultiListBox*, size_t) { UiQueue(kActImpBox); }
static void OnImpListLess(MyGUI::MultiListBox*, size_t col, const MyGUI::UString& a, const MyGUI::UString& b, bool& less)
{ UiListLess(g_impPlayedKey, 1, col, a, b, less); }   /* SAVE / LAST PLAYED */
static void OnCoopProfDeleteClicked(MyGUI::Widget*) { UiQueue(kActProfDelete); }
static void OnCoopChooseProfileClicked(MyGUI::Widget*) { UiQueue(kActChooseProfile); }
static void OnCoopHostProfChangeClicked(MyGUI::Widget*) { UiQueue(kActHostProfChange); }   /* T-201 PP6' */

/* ------------------------------------------------------------------------------------------------
   P8i-b / review-p8i H-2 - THE TITLE-BAR X.
   Kenshi_WindowCX's header carries <Button skin="Kenshi_CloseButtonSkin"> with UserString
   Event="close" (kenshi_templates.xml:355-357).  MyGUI::Window binds every skin child carrying that
   UserString to notifyPressedButtonEvent, which raises eventWindowButtonPressed with the string.  The
   X was drawn and pickable and did nothing - the affordance-the-code-ignores class this project
   discloses on sight, and design-ui-panel V1a requires it to close the panel.
   ------------------------------------------------------------------------------------------------ */
static void OnCoopWindowButton(MyGUI::Window* /*sender*/, const std::string& button)
{
    if (button != "close") return;      /* Kenshi_WindowCX has no other header button */
    ::InterlockedIncrement64(&g_panelXClosed);
    UiQueue(kActClose);
}

/* Belt and braces for ESC (the engine-side gate below is the one that must hold): if a widget of ours
   happens to own MyGUI's key focus, this fires first.  It cannot be the whole fix - the player may have
   clicked anywhere else, and then nothing of ours has key focus while the engine's ESC arm still runs.
   ui2b: it is subscribed on the panel window only; a picked list row hands the key focus back to it (UiFocusPanel). */
static void OnCoopPanelKey(MyGUI::Widget* /*sender*/, MyGUI::KeyCode key, MyGUI::Char /*ch*/)
{
    if (key == MyGUI::KeyCode::Escape) UiQueue(kActClose);
}

/* ------------------------------------------------------------------------------------------------
   P8i-b / review-p8i H-1 - ESC AT THE TITLE SCREEN MUST CLOSE THE PANEL, NOT QUIT KENSHI.

   THE ENGINE PATH, from build/decomp_82a460.txt (the front-end key-down handler at 0x82A460) and F537:

       MyGUI::InputManager::injectKeyPress(...)                  // MyGUI is fed the key FIRST
       if (keyCode == 1 && ...) {                                // scancode 1 is ESC
           if (DAT_1421322D0 != 0) {                             // the front-end screen is up
               if (thunk_FUN_140913BC0() == 0) DAT_142132408 = 1; // <-- the quit byte
           }
       }
       if (MyGUI::InputManager::isFocusKey()) { ...EditBox -> return... }   // the guard is DOWN HERE
       thunk_FUN_140360AD0(&DAT_142132320, keyCode);             // the general keybind dispatch

   Two things follow.  The EditBox focus guard that keeps every OTHER Kenshi hotkey from firing while
   the player types in our panel sits BELOW the ESC arm, so it does not cover ESC.  And the only thing
   between the ESC arm and the quit byte is 0x913BC0 = TitleScreen::closeTheOtherBits, which closes one
   of TitleScreen's OWN BaseLayout sub-panels and returns non-zero if it closed one.  Our panel is a
   widget we created under the title-art ImageBox; the engine cannot see it, so the call returned 0 and
   the byte went up.

   WHY WE HOOK 0x913BC0 AND NOT 0x82A460.  It is the smallest function on the arm's path; it is
   `bool TitleScreen::closeTheOtherBits()` (its address is our table row
   TitleScreen_closePanels, checked byte for byte at start - F020); and its contract is exactly the question we need to answer - "did
   anything close?".  Its other callers are TitleScreen::exitGame (0x9142B0, which raises the quit byte
   UNCONDITIONALLY afterwards, so the EXIT button is untouched by this) and the show-a-sub-panel
   routines 0x915FC0 / 0x916080 / 0x916530 / 0x916660, which ignore the return value - and having our
   panel close when the player opens NEW GAME or OPTIONS is the behaviour we want anyway.  There is no
   recursion: closeTheOtherBits calls 0x915FC0 only with show=0, and 0x915FC0 calls back only on show=1.

   THE ORIGINAL RUNS FIRST, ALWAYS, so the engine's own behaviour is unchanged; we only widen the
   answer.  Nothing here touches MyGUI or allocates: this runs on whichever thread the engine dispatches
   keys from, OUTSIDE UiTitleTickGuarded, exactly like the click handlers (review-p7z M-5).
   ------------------------------------------------------------------------------------------------ */
/* ui6 (decision 42) - ESC ON A LIVE BOX IS THAT BOX'S ANSWER, never Kenshi's quit.  Only reached when no panel is up (the
   panel, when open, hides the box and takes the ESC first).  Interlocked only, like the rest of the gate: the button is
   pressed by the title tick - CANCEL on MULTIPLAYER DATA DAMAGED, OK on CAN'T START MULTIPLAYER and on the error box.
   Not gated on the key being physically down: a tap already released when the engine dispatches it would otherwise quit
   the game over a box, and while a box is live the menu clicks that also call closeTheOtherBits are blocked. */
static int UiBoxEscFromEngine()
{
    const LONG live = ::InterlockedCompareExchange(&g_boxLive, 0, 0);
    if (live == 0) return 0;
    ::InterlockedExchange(&g_boxEscPending, live);
    ::InterlockedIncrement64(&g_boxEscAnswered);
    return 1;
}

static int UiCloseFromEngine(int engineClosed)
{
    /* P8i-c / F751 L-4 - WE MAY ONLY ANSWER "SOMETHING CLOSED" IF SOMETHING WAS ACTUALLY ON SCREEN.
       This return value is the whole gate on the engine's quit byte (F739/F740): answering 1 for a panel
       that was WANTED but never DRAWN swallows an ESC the player meant for the game - which is exactly
       what happened on a screen too small for the panel, where g_panelWanted stayed 1 for ever.
       g_panelBuiltOk is raised as the LAST step of a successful build and lowered on destroy - and (ui5c
       fold F2) by the title tick when it finds no panel widget with the flag up (the title screen was
       destroyed with the panel on it, e.g. a game load), and (F3) when the UI shuts itself off after a
       fault - so it is the interlocked answer to "is there a panel Window up?" - and it is the only one
       available on this thread, which may not touch MyGUI at all. */
    if (::InterlockedCompareExchange(&g_panelBuiltOk, 0, 0) == 0) return engineClosed ? 0 : UiBoxEscFromEngine();   /* ui6: no panel - a live box, or the game's; review-ui6 #1: only when Kenshi closed nothing of its own, so one ESC never also answers a box the player has not seen */
    if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) == 0) return engineClosed ? 0 : UiBoxEscFromEngine();
    /* The same interlocked write kActClose performs.  Done here rather than through the action slot so
       a queued click cannot be overwritten, and so the answer we return is already true. */
    ::InterlockedExchange(&g_panelWanted, 0);
    /* P8i-c / F751's second LOW - THE ORDER OF THESE TWO INCREMENTS IS LOAD-BEARING.  The title pump's
       drain reads panelEngineClosed first and panelEscClosed second; with engineClosed raised first, a
       drain landing between the two saw an engine close with no ESC beside it and logged the wrong
       sentence for a key that had in fact been pressed.  Raised the other way round, a drain in between
       sees escClosed ahead of engineClosed, its outer loop does not run at all, and the next tick logs
       both correctly.  Inferred, and it only chooses which sentence gets logged: inside the ESC arm the
       key is still physically down, and no mouse-driven caller of closeTheOtherBits has it down. */
    if ((::GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) ::InterlockedIncrement64(&g_panelEscClosed);
    ::InterlockedIncrement64(&g_panelEngineClosed);
    return 1;
}

/* ::TitleScreen, fully qualified on purpose: an unqualified name here would declare an incomplete
   coop::TitleScreen if the include above ever moved, and that is the C2668 class this project keeps
   hitting. */
static bool (*orig_titleCloseOtherBits)(::TitleScreen*) = 0;
static int UiModsTitleAskTakesEscape();   /* below, with the mods question on HOST GAME */
static int g_escGateOn = 0;   /* InstallUiTitleClose hooked it (UiTitleEscGateOn) */

static bool detour_titleCloseOtherBits(::TitleScreen* thisptr)
{
    /* T-461: the REPORT A BUG window (or one of its boxes) is on top of everything, so ESC is its CANCEL / BACK / OK, never Kenshi's
       quit and never the panel's close; nothing under it is closed by the same press */
    if (BugReportTakesEscape() != 0) return true;
    if (UiModsTitleAskTakesEscape() != 0) return true;   /* the mods question on HOST GAME: ESC is its X; HOST GAME under it stays */
    bool engine = false;
    if (orig_titleCloseOtherBits != 0) engine = orig_titleCloseOtherBits(thisptr);
    const int ours = UiCloseFromEngine(engine ? 1 : 0);
    const bool closed = engine || ours != 0;
    /* nothing closed and Escape is down: this is the ESC arm, which raises Kenshi's quit byte as soon as this returns (the
       decompile above) - a normal quit, marked for the next launch's crash judgement (src/common/crashkeep.h). Inside the ESC arm
       the key is still down and no mouse-driven caller has it down (UiCloseFromEngine's note); the EXIT button's own call is
       marked by store.cpp's title-exit hook. */
    if (!closed && (::GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) DebugLog("[EXIT] quit route: title-escape");
    return closed;
}

void InstallUiTitleClose()
{
    const intptr_t target = (intptr_t)coop::AddrAbs(kMig3CloseTheOtherBits);
    if (target == 0)
    {
        ErrorLog("[UI] TitleScreen::closeTheOtherBits resolved to 0 - the ESC gate is NOT installed, so"
                 " Escape at the title screen still quits Kenshi with the panel open.");
        return;
    }
    const coop::HookStatus st = coop::AddHook((void*)target,
                                                        (void*)&detour_titleCloseOtherBits,
                                                        (void**)&orig_titleCloseOtherBits);
    std::stringstream ss;
    ss.imbue(std::locale::classic());
    ss << "[UI] ESC gate: TitleScreen::closeTheOtherBits at 0x" << std::hex << std::uppercase
       << (unsigned long long)target << std::dec
       << " (expect game RVA 0x913BC0 + module base) AddHook "
       << (st == coop::SUCCESS ? "SUCCESS - ESC closes the panel instead of quitting"
                                    : "FAILED - ESC still quits with the panel open");
    if (st == coop::SUCCESS) DebugLog(ss.str()); else ErrorLog(ss.str());
    g_escGateOn = (st == coop::SUCCESS) ? 1 : 0;
}

int UiTitleEscGateOn() { return g_escGateOn; }

// ------------------------------------------------------------------------------------------------
// LOOKUPS.  Every one is by name, on the frame that uses it, with the NON-THROWING cast and a null test.
// A widget that is not there and a widget that is there but is not the type we asked for are different
// facts and get different numbers (6a lesson 1).
// ------------------------------------------------------------------------------------------------
static MyGUI::Widget* UiFind(MyGUI::Gui* gui, const std::string& name)
{
    MyGUI::Widget* w = gui->findWidgetT(name, false);
    if (w == 0) ::InterlockedIncrement64(&g_panelMissing);
    return w;
}
static MyGUI::EditBox* UiEdit(MyGUI::Gui* gui, const std::string& name)
{
    MyGUI::Widget* w = UiFind(gui, name);
    if (w == 0) return 0;
    MyGUI::EditBox* e = w->castType<MyGUI::EditBox>(false);
    if (e == 0) ::InterlockedIncrement64(&g_panelCastNull);
    return e;
}
static MyGUI::Button* UiBtn(MyGUI::Gui* gui, const std::string& name)
{
    MyGUI::Widget* w = UiFind(gui, name);
    if (w == 0) return 0;
    MyGUI::Button* b = w->castType<MyGUI::Button>(false);
    if (b == 0) ::InterlockedIncrement64(&g_panelCastNull);
    return b;
}
/* ui2: the two lists (MultiListBox, the widget type of Kenshi_LoadGamePanel.layout's GamesList), and the row picked in one.
   The index is the row's INSERTION index - MultiListBox keeps those when the player sorts by a column head (MyGUI_MultiListBox.h:
   "All indexes used here is indexes of unsorted Multilist") - so it indexes g_worlds / g_profList as the list was filled. */
static MyGUI::MultiListBox* UiMulti(MyGUI::Gui* gui, const std::string& name)
{
    MyGUI::Widget* w = UiFind(gui, name);
    if (w == 0) return 0;
    MyGUI::MultiListBox* m = w->castType<MyGUI::MultiListBox>(false);
    if (m == 0) ::InterlockedIncrement64(&g_panelCastNull);
    return m;
}
static size_t UiListPicked(MyGUI::Gui* gui, const std::string& name)
{
    MyGUI::MultiListBox* m = UiMulti(gui, name);
    return m != 0 ? m->getIndexSelected() : MyGUI::ITEM_NONE;
}
/* ui2b: a clicked list takes MyGUI's key focus, and Escape is listened for on the panel window only (OnCoopPanelKey), so
   after a pick Escape no longer closed the panel.  The tick hands the key focus back to the window once a pick is handled. */
static void UiFocusPanel(MyGUI::Gui* gui)
{
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::Widget* w = UiFind(gui, NM().panel);
    if (im != 0 && w != 0) im->setKeyFocusWidget(w);
}

static std::string UiTextOf(MyGUI::EditBox* e, size_t cap)
{
    if (e == 0) return std::string();
    /* getCaption() returns a const UString& and asUTF8_c_str() a const char* - both references, nothing
       crosses the module boundary by value.  design-ui-panel names getOnlyText(), which returns a UString
       BY VALUE, and review-p7z Q1(a)'s finding is that nothing in this plugin does that. */
    const char* p = e->getCaption().asUTF8_c_str();
    if (p == 0) return std::string();
    return coopcfg::CfgSanitiseTyped(std::string(p), cap);
}

/* T-290: a PASSWORD box's text as typed.  The box's caption is text with MyGUI's tags (a typed '#' is held as "##"), so the tags are
   taken out as the chat box does (coopbug::CaptionToPlain) - the panel then reads what the TEST-ONLY levers set; PanelPush writes the
   text back with coopui::PanelPwCaption. */
static std::string UiPlainTextOf(MyGUI::EditBox* e, size_t cap)
{
    if (e == 0) return std::string();
    const char* p = e->getCaption().asUTF8_c_str();
    if (p == 0) return std::string();
    return coopcfg::CfgSanitiseTyped(coopbug::CaptionToPlain(std::string(p)), cap);
}
/* T-290: PASSWORD REQUIRED's JOIN is lit only while its box holds a password, so an empty JOIN never dials.  Touched only when the
   answer changed; PanelPush sets -1 (a new or re-pushed panel). */
static long g_pwJoinLitShown = -1;
static void PanelPwJoinLit(MyGUI::Gui* gui)
{
    const long lit = g_fJoinPw.empty() ? 0 : 1;
    if (lit == g_pwJoinLitShown) return;
    MyGUI::Button* b = UiBtn(gui, NM().pwJoinBtn);
    if (b == 0) return;
    b->setEnabled(lit != 0);
    g_pwJoinLitShown = lit;
}

static void PanelSetStatus(const std::string& s)
{
    g_panelStatus = s;
    ++g_panelStatusSeq;
}

/* T-201 N1 - THE PRESS IN PROGRESS (HOST / JOIN pressed, the world not yet answered). Module state, never a widget. */
static int         g_pressBusy       = 0;   /* 0 idle, 1 HOST, 2 JOIN */
/* T-201 PP6' - THE ONE PRESS CARRIES ON TO THE LOAD (player-path-plan.md PP6 + the one-press revision). After the world answered
   (HOST) or PLAY (JOIN): 1 = waiting for the world to admit the picked profile (its WELCOME, the save folder decided) - CANCEL
   leaves; 2 = decided, Loading "<profile>"... / Opening NEW GAME for "<profile>"... on screen and CANCEL greyed; 3 = the panel was
   told to close - the load is posted, or the NEW GAME window opened, at the tail of a title frame once the panel is gone. */
static int         g_loadStage       = 0;
static int         g_loadMode        = 0;   /* 1 HOST, 2 JOIN */
static DWORD       g_loadAtMs        = 0;
static int         g_loadVerdict     = -1;  /* coopprof::AutoLoadVerdict once decided */
static std::string g_loadFolder, g_loadProfile;
static int         g_loadTries       = 0;   /* tail attempts that could not post / find NEW GAME yet */
static int         g_loadHeld        = 0;   /* 1 = the join gate HELD this press's load for the world's operator (StoreJoinHoldPoll says when it goes on) */
static int         g_loadNewAsked    = 0;   /* HOST: the new profile named after the player was asked for */
static int         g_profMode        = 0;   /* PROFILES' main button: 0 PLAY, 1 SELECT (opened by HOST GAME's CHANGE - nothing starts) */
static unsigned    g_hostProfNum     = 0;   /* HOST GAME: the profile SELECT chose in g_hostProfWorld, 0 = none (the automatic pick) */
static std::string g_hostProfNew, g_hostProfWorld;   /* ... or the name NEW PROFILE gave it (made at the press); the world folder they belong to */
static int         g_profPrefillDone = 0;   /* JOIN: the NEW PROFILE box opened pre-filled once for this connection */
/* T-1096 part 3 (owner 1224; the approved page): NEW PROFILE's START WITH row and IMPORT FROM SINGLE PLAYER. TITLE PUMP ONLY. */
static int         g_profStartImport = 0;   /* START WITH: 1 = "Import from single player" picked */
static spimport::StartRowState g_startState;   /* whether import may be picked here, and the host's money / research options */
static bool PanelRulesNamed(const std::string& folder);   /* below: the world's rules.txt names a rule */
static std::string g_startWorld;   /* the world folder whose rules.txt g_startState was last read from ("" = none) */
static std::string g_startHintShown;        /* the hint line under the row ("" = none) - PanelLayout's NEW PROFILE layout follows it */
static std::string g_impName;               /* the new profile's name NEXT carried to the picker */
static std::string g_impCarryShown, g_impNoteShown;   /* T-1383: the picker's sentence and the creator note on screen ("" = none) - PanelLayout follows them */
static std::vector<std::pair<std::string, unsigned long long> > g_impSaves;   /* the picker's rows: (save folder, quick.save FILETIME), newest first */
static std::string g_impSelFolder;          /* the picked row's save folder ("" = none) */
static long        g_impListGen = 0, g_impListShown = -1;
static std::string g_hostProfImport;        /* CHANGE's NEW PROFILE with import: the save folder the HOST press imports ("" = none) */
static int         g_impListLines = 0;  /* T-1383: the picker's rows line, said at most 10 times a session */
static unsigned    g_hostProfImportAsk = 0; /* T-1383: ...and what its creator tick boxes asked (worldhist::kAskDead / kAskRelations) */
static int         g_impDeadTicked = 0, g_impRelTicked = 0;   /* T-1383: the picker's creator tick boxes (unticked each time it opens) */
static int         g_impReasked = 0; static unsigned g_impReaskGen = 0;   /* T-1383 fold (review item 4): the picker asked the world again when it opened, at this answer count */
static void PanelStartLoad();
static void LoadBegin(int mode);
static const coopworld::WorldRow* PanelPickedRow();
static int PanelResetLit();   /* RESET WORLD's lit rule (beside its press) */
static int PanelSavesLit();   /* SAVES' (beside its press) */
static void PanelSavesReadStart();
/* the dialog number PanelLayoutOf and PanelScreenTitle take: the world dialog's on screen 4, PROFILES' elsewhere */
static int PanelDlgSub() { return (g_panelScreen == 3 || g_panelScreen == 4) ? (int)g_worldDlg : (int)g_profDlg; }   /* T-1505: screen 3 is NEW WORLD or RENAME WORLD */
static int PanelHostProfChoice(coopprof::HostProfileChoice* c);
static void PanelProfSelectLoad();
static bool PanelReadProfilesFile(const std::string& folder, std::string* out);   /* T-368: CHANGE's NEW PROFILE reads the world's file */
/* T-201 PP6' fold (review HIGH 1): SELECT mode ends on EVERY panel close and open - X, Escape, MULTIPLAYER, the engine's close, a box -
   not only on SELECT / OK / BACK; a JOIN after it sees PLAY and the world's list again. */
static void PanelProfModeEnd(const char* why)
{
    if (g_profMode == 0) return;
    g_profMode = 0;
    DebugLog(std::string("[UI] PROFILES leaves SELECT mode (") + why + ") - its main button is PLAY again");
}
static DWORD       g_pressAtMs       = 0;
static startprog::Watch g_pressWatch;           /* T-1403: when the world server's start-up progress last moved (from the press) */
static DWORD       g_pressProgReadMs = 0;      /* T-1403: the last read of the progress file (at most every 250 ms) */
static std::string g_pressProgStep;            /* T-1403: the step last logged ("" = none yet) */
static int         g_pressProgTenth  = -1;     /* T-1403: the tenth of the record walk last logged */
static std::string g_pressProgLine;            /* T-1403: the status line last shown with counts ("" = the plain line) */
static int         g_pressWaitStop   = 0;   /* 1 = the press is busy until the world server this game is stopping has ended, then goes on */
static void PanelGo();
static DWORD       g_pressLinkedAtMs = 0;   /* JOIN: when the world-server link first came up after the press, 0 = not yet */
static long long   g_pressArmGen     = 0;   /* ConfigArmGen() at the press */
static int         g_pressBoxReturn  = 0;   /* 1 / 2: the screen a failure box's OK returns to */
static int         g_nameTakenBox    = 0;   /* T-201 N1b (owner 166): the box up is the name-taken CAN'T JOIN - its OK returns to JOIN GAME */
static int         g_nameFocusWanted = 0;   /* T-201 N1b: JOIN GAME's PLAYER NAME box takes the key focus once the panel is up */
static volatile LONG64 g_pressStarted = 0, g_pressDone = 0, g_pressFailed = 0, g_pressCancelled = 0, g_pressIgnored = 0;
static std::string g_noticeTitle;           /* T-201 N1: the error box's title when its raiser names one ("" = coopui::NoticeTitle) */
/* T-247 (owner 1692, the approved page version 3 section 4): a JOIN refused for its mods shows the MODS DON'T MATCH box with JOIN AS ADMIN
   beside OK; JOIN AS ADMIN opens the JOIN AS ADMIN box (PASSWORD REQUIRED's screen 8 with its own title and line), whose JOIN dials again
   with the typed password as the door's login (SetJoinAdminPassword). */
static int g_noticeAdminOffer = 0;                  /* the error box being raised carries JOIN AS ADMIN */
static volatile LONG g_noticeAdminPressed = 0;      /* JOIN AS ADMIN pressed, not yet handled (PressBoxReturnTick) */
/* T-1375 (the approved page version 3 sections 2 and 4): the MODS DON'T MATCH box of an order-only refusal carries PUT MY MODS IN THE
   WORLD'S ORDER beside OK; it opens the MOD ORDER box (YES / NO - NO is the box's OK button), whose YES writes the two list files
   (SettingsModsPutInWorldOrder) and shows the after-YES sentence in a MOD ORDER box with OK. */
enum { kNoticeOrderNone = 0, kNoticeOrderPut = 1, kNoticeOrderAsk = 2 };
static int g_noticeOrderOffer = kNoticeOrderNone;   /* the error box being raised carries the order button (1) or is the MOD ORDER question (2) */
static volatile LONG g_noticeOrderPressed = 0;      /* 1 PUT MY MODS IN THE WORLD'S ORDER, 2 YES - not yet handled (PressBoxReturnTick) */
static int g_pwAdmin = 0;                           /* screen 8 is the JOIN AS ADMIN box, not PASSWORD REQUIRED */
static int g_adminJoinPending = 0;                  /* the press under way was JOIN AS ADMIN's JOIN */
/* A PRESS PREPARES (owner 470, coopui::PrepStep): the phase of the last press's preparation - the role it armed is kept only into a
   world; PrepTick cancels it when the title is back with no world on its way. */
static int g_prepPhase = coopui::kPrepNone;
static int g_prepMode = 0;        /* 1 HOST, 2 JOIN */
static int g_prepUnreadSaid = 0;  /* the unreadable-request line, once per press */
/* T-1055 (owner 1363): kept for the [WORLD] started line only (UiWorldStartFacts) - the preparation the first in-world tail ended,
   and the start name the NEW GAME window showed when BEGIN committed it ("" = not noted since the last world started) */
static int g_prepAtWorldPhase = coopui::kPrepNone, g_prepAtWorldMode = 0;
static std::string g_ngStartName;
static DWORD g_prepAtMs = 0;      /* kPrepWindowWait: when the press opened the NEW GAME window */
static volatile LONG64 g_prepArmed = 0, g_prepSeen = 0, g_prepCancelled = 0;
static int UiNewGameWindowShown(MyGUI::Gui* gui);

/* U2 / review-p8i M-2 - PUT A SENTENCE WHERE THE PLAYER CAN SEE IT WHEN THERE IS NO PANEL.
   Raised on the title pump; the widget is built and destroyed by the tick, exactly like the panel. */
static void UiRaiseNotice(const std::string& s)
{
    g_noticeTitle.clear();
    g_noticeAdminOffer = 0;
    g_noticeOrderOffer = kNoticeOrderNone;   /* T-1375 */
    g_noticeText = s;
    g_nameTakenBox = coopui::NoticeIsNameTaken(s) ? 1 : 0;   /* T-201 N1b */
    ++g_noticeSeq;
    g_noticeFailStreak = 0;
    ::InterlockedExchange(&g_noticeWanted, 1);
}
static void UiRaiseNoticeTitled(const std::string& s, const char* title)   /* T-201 N1: CAN'T HOST / CAN'T JOIN by name */
{
    UiRaiseNotice(s);
    g_noticeTitle = title ? title : "";
}
static void UiClearNotice()
{
    ::InterlockedExchange(&g_noticeWanted, 0);
    g_noticeFailStreak = 0;
}

/* PP3d (owner-approved 2026-09-27) - THE IDENTITY BOX on the title screen: CAN'T START MULTIPLAYER (kind 1, OK) or MULTIPLAYER DATA
   DAMAGED (kind 2, CANCEL + CONTINUE AS NEW PLAYER), shown instead of HOST / JOIN while the identity is unusable. It takes
   precedence: raising it closes the panel first and takes the plain error box down; opening the panel takes it down (CANCEL).
   Built and destroyed by the title tick like the error box; a pressed button is only RECORDED by its handler and acted on by the
   tick (a widget is never destroyed inside its own click). */
static volatile LONG g_idBoxWanted = 0;   /* 0 none, else the kind the box shows */
static volatile LONG g_idBoxButton = 0;   /* coopdata::kIdBox*: pressed, not yet handled */
static int  g_idBoxShownKind = 0;          /* the kind of the box on screen (0 none) */
static int  g_idBoxPreview = 0;            /* TEST-ONLY uipreview identity1/2: its buttons only close it */
static long g_idBoxFailStreak = 0;
static void IdBoxRaise(int kind, int preview)
{
    UiClearNotice();
    ::InterlockedExchange(&g_panelWanted, 0);
    g_idBoxPreview = preview;
    g_idBoxFailStreak = 0;
    ::InterlockedExchange(&g_idBoxButton, 0);
    ::InterlockedExchange(&g_idBoxWanted, (LONG)kind);
}
static void IdBoxClear()
{
    ::InterlockedExchange(&g_idBoxWanted, 0);
    ::InterlockedExchange(&g_idBoxButton, 0);
    g_idBoxPreview = 0;
}
/* PP3d: HOST / JOIN pressed - true = refused (the panel closes and the box shows). */
static bool IdBoxRefuseHostJoin(const char* what)
{
    const int kind = IdentitySessionOnlyKind();
    if (!coopdata::IdentityRefusesHostJoin(kind)) return false;
    ErrorLog(std::string("[UI] ") + what + " refused - this game's identity is " + (kind == 1 ? "UNREADABLE" : "DAMAGED")
             + " (session-only). The panel is closed and the " + coopui::IdBoxTitle(kind) + " box is shown; nothing was started.");
    IdBoxRaise(kind, 0);
    return true;
}

/* The HOST GAME and JOIN GAME screens open with an empty status area: it carries a line only when something happened. */
static void PanelIntro()
{
    PanelSetStatus(std::string());
}
/* THIS GAME WENT BACK TO THE TITLE from a world, multiplayer or single player: no HOST (mode 0) or JOIN (mode 1) until Kenshi is restarted - asked at each press
   before anything is written or started. 1 = refused and said: JOIN GAME on its status line; everywhere else in the refusal box, since
   HOST GAME's keep-running lines and PROFILES' own text can stand over that line. A box is hidden while the panel is up (UiBoxBlockTick),
   so the panel goes down with it, and its OK brings back HOST GAME, or JOIN GAME for a join (PressBoxReturnTick) - from PROFILES too, whose
   list belongs to a press that is over. */
static int PanelTitleLeftRefuses(int mode)
{
    if (coop::AddrHookWatch(1, 1) != 0)   /* another mod erased a hook of ours: nothing is started; the panel closes and the next tick greys the button (UiHookLostTick) */
    {
        ::InterlockedIncrement64(&g_panelArmRefused);
        DebugLog(std::string("[UI] ") + (mode == 0 ? "HOST" : "JOIN") + " refused: a hook of this mod is gone (the [HOOK] line) - nothing was written or started");
        ::InterlockedExchange(&g_panelWanted, 0);
        return 1;
    }
    if (titleleave::PressRefused(StoreLeftForTitle()) == 0) return 0;
    ::InterlockedIncrement64(&g_panelArmRefused);
    DebugLog(std::string("[UI] ") + (mode == 0 ? "HOST" : "JOIN") + " refused: this game went back to the title screen from a world - nothing was written or started");
    if (g_panelScreen == 2) { PanelSetStatus(titleleave::kRestartText); return 1; }
    ::InterlockedExchange(&g_panelWanted, 0);
    UiRaiseNoticeTitled(titleleave::kRestartText, coopui::PressBoxTitle(mode));
    g_pressBoxReturn = titleleave::RefusalReturn(mode);
    PanelIntro();
    return 1;
}

/* mp3 - F874: A GAME THAT HAS USED ONE WORLD CANNOT MOVE TO ANOTHER WITHOUT A RESTART (ConfigRearmFromFile refuses the
   switch once a record index is read, and this computer's helper, once started, keeps its world).  "Used" is the world
   whose index was read, else the one the helper was started for. */
static std::string PanelUsedWorld()
{
    const std::string idx = StoreIndexWorld();
    if (!idx.empty()) return coopworld::WorldFolderName(idx);
    return g_nbWorld;
}

/* T-201 PP6' (owner 178a): CHANGE's DELETE edits the picked world's profiles.txt from this game - only while no helper of this game holds
   that world (a notebook running it would write its own list back over the edit). T-220: a helper for that world in ANOTHER process is
   not visible here - StoreProfileDeleteOffline refuses while that helper holds the world lock (coopprof::kWorldLockFile). */
static bool PanelProfOfflineEditable()
{
    const std::string used = PanelUsedWorld();
    return !g_hostProfWorld.empty() && (used.empty() || coopworld::WorldFolderName(used) != g_hostProfWorld);
}

static void PanelDefaults()
{
    PanelProfModeEnd("the panel opens");
    if (g_panelDefaultsDone) return;
    g_panelDefaultsDone = true;
    g_fPort         = "7777";   /* ui5d: coopui::kPanelDefaultGamePort - change together */
    g_fNotebookAddr = "127.0.0.1:27016";
    g_fJoinAddr     = "";
    g_fJoinPort     = coopui::PanelNum((long long)coopui::kPanelDefaultGamePort);   /* T-793: PORT starts at the default game port (7777) */
    g_fWorld        = ConfigFileWorld(); if (g_fWorld.empty()) g_fWorld = coopworld::kDefaultWorld;   /* owner decision 249 a: "New World" */   /* W3-f (review-w3 item 4, M5): the FILE's world, not ConfigWorldKey() - a world adopted from a WELCOME is never written into shared_wastelands.cfg by a panel save */
    g_fSlot.clear();   /* T-201 PP5 fold (L2): the panel has no save-name box - HOST and JOIN write no slot= and every multiplayer save goes to
                          the profile's own folder (store.cpp), so a profile folder's long name is never copied here to fail the 16-character check */
    g_fName         = ConfigFilePlayerName();   /* mp1: remembered across a restart - the file is the memory */
    /* PP3b (manager decision 2026-09-27): session.cfg arms nothing at start; it only PRE-FILLS these boxes. A game armed at
       start (the harness's test file) still shows what it armed with. */
    int pRole = ConfigRole(); std::string pAddr = ConfigHostAddr(); unsigned short pPort = ConfigHostPort();
    {
        coopcfg::CfgFields pf;
        if (pRole == kRoleSingle && ConfigPanelPrefill(&pf)) { pRole = pf.role; pAddr = pf.hostAddr; pPort = pf.hostPort; }
        if (pRole != kRoleClient) { const std::string last = ConfigLastJoinAddr(); if (steamfriends::JoinBoxPrefillOk(last)) g_fJoinAddr = last; }   /* never a steam:<id> */
    }
    if (pPort != 0)
    {
        /* If this game already has a settings file, show what it says rather than the defaults - the
           player is editing, not starting from nothing.  A live read, at the moment it is needed. */
        if (pRole == kRoleClient)
        {
            g_panelMode = 1;
            g_fJoinAddr = pAddr;
            if (!g_fJoinAddr.empty()) g_fJoinAddr = relaybridge::AddrPortForPlayer(g_fJoinAddr, pPort);
            if (!steamfriends::JoinBoxPrefillOk(g_fJoinAddr))   /* a steam:<id> (a friend's game) is never put in the box: the last typed address, or empty */
            { const std::string last = ConfigLastJoinAddr(); g_fJoinAddr = steamfriends::JoinBoxPrefillOk(last) ? last : std::string(); }
        }
        else if (pRole == kRoleHost)
        {
            char b[24];
            _snprintf(b, 23, "%u", (unsigned)pPort);
            b[23] = 0;
            g_fPort = b;
        }
    }
    PanelJoinMovePort();   /* T-793: a remembered "address:port" shows as ADDRESS and PORT */
    PanelIntro();
}

/* U2 - THE LIVE BLOCK.  Every reader is called HERE, at the moment the line is built, and none is
   cached (design 3.1).  All of them are MAIN-THREAD-ONLY calls and the title pump is the main thread.
   The DECISION - which of the five states this is, and what sentence it gets - is not taken here: it is
   coopui::PanelStatusText, pure, and the offline suite sweeps every branch of it. */
static std::string PanelLiveBlock()
{
    coopui::PanelLinkFacts f;
    f.role            = ConfigRole();
    f.worldLinked     = StoreLinkIsUp() ? 1 : 0;   /* the world server is every game's one door */
    { std::vector<std::string> others; const int n = StoreRosterNames(&others); f.peers = n > 0 ? n : 0; }   /* the other players on the world server's roster */
    /* StoreWelcomedThisLink() compares generations and can answer 1 for a link that has since dropped
       (store.h), so "the notebook has answered" is the AND of the welcome and the live link. */
    f.notebookUp      = (StoreWelcomedThisLink() != 0 && StoreLinkIsUp()) ? 1 : 0;
    f.dials           = ConfigDialCount();
    f.dialCap         = ConfigDialCap();
    f.mySlot          = StoreMySlot();
    f.worldKeyMismatch= ConfigWorldKeyMismatches();

    ::InterlockedExchange(&g_panelStatusState, (LONG)coopui::PanelLinkStateOf(f));

    const std::string addr = (f.role == kRoleHost) ? std::string("0.0.0.0") : ConfigHostAddr();
    std::string out = coopui::PanelStatusText(f, addr, (int)ConfigHostPort(), TimeModeName());
    g_panelJoinGaveUp = coopui::PanelJoinGaveUp(f);
    /* mp1 (design-mpmenu1 section 7): WHY THE SHARED WORLD SAID NO, said here on every build of the line rather than
       once into the intro, so it cannot be overwritten by moving between screens.  The mods sentence is store.cpp's. */
    {
        long long modsSeq = 0;
        const std::string r = coopui::PanelRefusalText(StoreRefusedReason(), StoreModsRefusal(&modsSeq), f.role == kRoleHost ? 1 : 0, StoreModVersionRefusal());   /* T-201 N1b; T-1578: refusal 17's versions */
        if (!r.empty()) out += "\n\n" + r;
    }

    /* The notebook process is a fact about a PROCESS, not about the link, so it gets its own line
       rather than being folded into a sentence that would then have to be true of both. */
    if (g_nbState != coopui::kNbNotOurs)
    {
        int shown = g_nbState;
        if (shown == coopui::kNbStarting && f.notebookUp != 0) shown = coopui::kNbRunning;
        const std::string nb = coopui::PanelNotebookText(shown, g_nbPort, g_nbExitCode);
        if (!nb.empty()) out += "\n" + nb;
    }
    return out;
}

/* T-510 - THE INTERNET ADDRESS ROW'S WIDGETS from g_netAddr*: the value (the mask, the address after SHOW, or a sentence),
   SHOW / HIDE, and both buttons greyed once no lookup website answered (coopui::PanelNetAddrButtonsOn). */
static int PanelHostingGamePort();
static const coopui::PanelGeom& PanelGeomNow();
static int g_hostingLabelCol = 0;   /* T-1631: HOSTING's label column as last laid out (PanelLayout); 0 = not yet */
/* The value as shown: wrapped to the value's width at the panel's fallback character width (one line or two -
   PanelLayout gives the row one row or two by it).  T-1631: the value's width is HOSTING's own, after its label column (until
   HOSTING is first laid out: INTERNET ADDRESS's sixteen letters at two thirds of a line, as UiLabelDrawnW's estimate). */
static std::string PanelNetAddrShownText()
{
    const coopui::PanelGeom& g = PanelGeomNow();
    const std::string line = coopui::PanelNetAddrLine(g_netAddrState, g_netAddrIp, PanelHostingGamePort(), g_netAddrShown, g_netAddrPending);
    if (g.rowH <= 0) return line;
    const int W = coopui::PanelLayoutInnerWIn(g, coopui::kLayHosting);
    const int col = g_hostingLabelCol > 0 ? g_hostingLabelCol : coopui::PanelLabelColOf(16 * g.lineH * 2 / 3, g.rowH, W);
    return coopui::PanelWrapText(line, coopui::PanelNetAddrValueW(W, col, coopui::PanelGapOf(g.rowH)) / coopui::kPanelTextCharW);
}
/* T-631 (owner 570) - THE RADMIN / HAMACHI ADDRESS ROW'S WIDGETS from g_hostVpn*: the label names the VPN found, the value
   is its address and the game port in the open (friends on that network type it, as LOCAL ADDRESS), COPY greyed with none.
   PanelLayout shows the row only while a VPN was found.  The address is never logged. */
static void PanelVpnRowPush(MyGUI::Gui* gui)
{
    const UiNames& n = NM();
    MyGUI::Widget* w = UiFind(gui, n.vpnAddrLabel);
    MyGUI::TextBox* t = w ? w->castType<MyGUI::TextBox>(false) : 0;
    if (t) t->setCaption(MyGUI::UString(coopui::PanelGameVpnLabel(g_hostVpnKind)));
    else if (w) ::InterlockedIncrement64(&g_panelCastNull);
    w = UiFind(gui, n.vpnAddr);
    t = w ? w->castType<MyGUI::TextBox>(false) : 0;
    if (t) t->setCaption(MyGUI::UString(coopui::PanelHostCopyText(g_hostVpnAddr, PanelHostingGamePort()).c_str()));
    else if (w) ::InterlockedIncrement64(&g_panelCastNull);
    MyGUI::Button* b = UiBtn(gui, n.vpnCopyBtn);
    if (b) b->setEnabled(g_hostVpnKind != coopui::kGameVpnNone && !g_hostVpnAddr.empty());
}
static void PanelNetAddrPush(MyGUI::Gui* gui)
{
    const UiNames& n = NM();
    MyGUI::Widget* w = UiFind(gui, n.netAddr);
    MyGUI::TextBox* t = w ? w->castType<MyGUI::TextBox>(false) : 0;
    if (t) t->setCaption(MyGUI::UString(PanelNetAddrShownText().c_str()));
    else if (w) ::InterlockedIncrement64(&g_panelCastNull);
    const bool on = coopui::PanelNetAddrButtonsOn(g_netAddrState) != 0;
    MyGUI::Button* b = UiBtn(gui, n.netShowBtn);
    if (b) { b->setCaption(MyGUI::UString(coopui::PanelNetAddrShowCaption(g_netAddrState, g_netAddrIp, g_netAddrShown).c_str())); b->setEnabled(on); }
    b = UiBtn(gui, n.netCopyBtn);
    if (b) b->setEnabled(on);
    PanelVpnRowPush(gui);   /* T-631 */
    g_netAddrPushed = 1;
}
static void PanelCopy(int netRow);
/* One step of the row's decisions (coopui::PanelNetStep) carried out: the websites asked, the address shown, SHOW / HIDE
   flipped, the address copied.  A website ask whose worker cannot be started is answered "none" at once. */
static void PanelNetAddrDo(const coopui::PanelNetStep& s)
{
    g_netAddrState = s.state;
    g_netAddrPending = s.pending;
    g_netAddrPushed = 0;
    if (s.startLookup != 0)
    {
        g_netAddrLookId = coop::UpnpLookupAsk();
        ::InterlockedIncrement64(&g_netAddrLookAsked);
        DebugLog("[UI] internet address: " + std::string(s.state == coopui::kNetAddrRacing ? "the router has not answered yet - asking the lookup websites beside it"
                                                                                           : "the router gave none - asking the lookup websites")
                 + " (" + std::string(g_netAddrPending == coopui::kNetPressCopy ? "COPY" : "SHOW") + " pressed)");
        if (g_netAddrLookId <= 0)
        {
            ::InterlockedIncrement64(&g_netAddrLookFailed);
            DebugLog("[UI] internet address: not found by the lookup websites (the lookup worker could not be started)");
            PanelNetAddrDo(coopui::PanelNetLookupAnswer(g_netAddrState, g_netAddrPending, 0));
            return;
        }
    }
    if (s.showNow != 0) g_netAddrShown = 1;
    if (s.toggleShown != 0) g_netAddrShown = g_netAddrShown != 0 ? 0 : 1;
    if (s.copyNow != 0) PanelCopy(1);
}
/* THE ROUTER'S AND THE WEBSITES' ANSWERS, picked up by the HOSTING status build (4 Hz): one [UI] line when an ask finishes -
   found (and from which source) or not found and why, NEVER the address (logs go into bug reports).  The router's answer
   is read first, so when both are in hand in the same poll the router's address is the one taken. */
static void PanelNetAddrPoll(MyGUI::Gui* gui)
{
    if (g_netAddrState == coopui::kNetAddrAsking || g_netAddrState == coopui::kNetAddrRacing || g_netAddrState == coopui::kNetAddrRouterOnly)
    {
        std::string ip, why;
        const int got = (g_netAddrAskId > 0) ? coop::UpnpAddrResult(g_netAddrAskId, &ip, &why) : 2;
        if (got != 0 && g_netAddrAskId <= 0) why = "the router thread could not be started";
        if (got == 1)
        {
            g_netAddrIp = ip;
            ::InterlockedIncrement64(&g_netAddrFound);
            DebugLog("[UI] internet address: found (the router)");
        }
        else if (got != 0)
        {
            g_netAddrIp.clear();
            ::InterlockedIncrement64(&g_netAddrMissing);
            DebugLog("[UI] internet address: not found by the router (" + why + ")");
        }
        if (got != 0) PanelNetAddrDo(coopui::PanelNetRouterAnswer(g_netAddrState, g_netAddrPending, got == 1 ? 1 : 0));
    }
    if (g_netAddrState == coopui::kNetAddrLooking || g_netAddrState == coopui::kNetAddrRacing)
    {
        std::string ip, source, why;
        const int got = coop::UpnpLookupResult(g_netAddrLookId, &ip, &source, &why);
        if (got == 1)
        {
            g_netAddrIp = ip;
            ::InterlockedIncrement64(&g_netAddrLookFound);
            DebugLog("[UI] internet address: found (" + source + ")");
        }
        else if (got != 0)
        {
            g_netAddrIp.clear();
            ::InterlockedIncrement64(&g_netAddrLookFailed);
            DebugLog("[UI] internet address: not found by the lookup websites (" + why + ")" + (g_netAddrState == coopui::kNetAddrRacing
                     ? std::string(" - the router's answer decides") : std::string(" - SHOW / COPY greyed until the window opens again")));
        }
        if (got != 0) PanelNetAddrDo(coopui::PanelNetLookupAnswer(g_netAddrState, g_netAddrPending, got == 1 ? 1 : 0));
    }
    if (g_netAddrPushed == 0) PanelNetAddrPush(gui);
}

/* mp4 - THE HOSTING SCREEN'S STATUS AREA AND PLAYERS LIST.  The words are coopui's (pure, swept offline).  Only one
   friend can be connected until the many-players work, so the one connected game carries the one HELLO name. */
static std::string PanelHostingStatus(MyGUI::Gui* gui)
{
    PanelNetAddrPoll(gui);   /* first: an answer that completes a waiting COPY sets the copy note read below */
    std::string s = coopui::PanelHostingText(ConfigRole() == kRoleHost ? 1 : 0, g_nbState);   /* a busy port stops the world server: g_nbState says it */
    {   /* every joiner place on the Steam route taken: the hosting line says more can join by address */
        int cap = 0;
        const int full = net::RelayBridgeSteamFull(&cap);
        s = steamfriends::HostingSteamFullText(s, full, cap);
    }
    if (!g_hostCopyNote.empty()) s += "\n\n" + g_hostCopyNote;
    std::vector<std::string> friends;
    if (StoreRosterNames(&friends) < 0)   /* M11a S1: the world server's PLAYERS roster names every player; with none on this link, the session peer as before */
    {
        const unsigned int peers = net::SessionLinked() ? net::SessionPeerCount() : 0u;
        for (unsigned int i = 0; i < peers; ++i) friends.push_back(i == 0 ? net::SessionPeerName() : std::string());
    }
    const std::string pl = coopui::PanelPlayersText(coopcfg::CfgTrim(g_fName), friends);
    /* ui5d: PanelPushStatus runs PanelLayout just after this, which sizes the PLAYERS area to the list (ui7: its measured height). */
    if (pl != g_hostingPlayersShown)
    {
        MyGUI::EditBox* e = UiEdit(gui, NM().playersBox);
        if (e) { e->setCaption(MyGUI::UString(pl.c_str())); g_hostingPlayersShown = pl; }
    }
    return s;
}

/* prof3: the Your profiles screen's status area - the world's last answer, then the cap line. */
static std::string PanelProfStatus()
{
    std::string s = coopui::PanelProfileCapLine((unsigned)g_profList.size(), g_profCapUi);
    if (!g_profSay.empty()) s = s.empty() ? g_profSay : g_profSay + "\n\n" + s;
    if (!g_ubSay.empty()) s = s.empty() ? g_ubSay : g_ubSay + "\n\n" + s;   /* T-1584: the joiner's backup line first */
    if (g_profList.empty() && s.empty()) s = "You have no profile in this world yet.";   /* ui2b: caps as the button */
    return s;
}

/* ui5c: the status area's text as last set - PanelLayout sizes the area to it (PanelLiveTextHalves). */
static std::string g_panelStatusCaption;
/* ui7 fold (review-ui7 #3): 1 from PanelPush's own layout (the status widget still holds the previous screen's text) until
   PanelPushStatus sets the caption - the status slot is not logged in between, so its once-per-build-and-screen line
   records the screen's real text. */
static int g_uiStatusCaptionStale = 0;
/* ui5d: PanelLayout sizes HOSTING's PLAYERS area to
   g_hostingPlayersShown ("\x01" = not pushed since the last PanelPush: the list's value). */
static void PanelLayout(MyGUI::Gui* gui);   /* ui5b: below - the hint's row follows the hint; ui5c: the status area its text */

/* `force` is set on any frame that ran an action or rebuilt the panel; otherwise this is throttled, and
   the throttle is on COST, not a wait for an event - the condition is re-asked every tick. */
static void PanelPushStatus(MyGUI::Gui* gui, int force)
{
    const DWORD now = ::GetTickCount();
    if (force == 0 && g_panelStatusShown == g_panelStatusSeq
        && (DWORD)(now - g_panelLastStatusMs) < kPanelStatusMs) return;
    MyGUI::EditBox* s = UiEdit(gui, NM().status);
    if (s == 0) return;
    g_panelLastStatusMs = now;
    const std::string live = PanelLiveBlock();   /* T-201 N1: still read on every build - the verdict state and the report use it */
    std::string text = (g_panelScreen == 1 || g_panelScreen == 2) ? g_panelStatus   /* T-201 N1: HOST GAME / JOIN GAME say only their own line; failures are boxes */
                     : (g_panelStatus.empty() ? live : g_panelStatus + "\n\n" + live);   /* ui5: no blank first line */
    if (g_panelScreen == 5) text = PanelHostingStatus(gui);   /* mp4: the live block above still ran (the verdict state) */
    if (g_panelScreen == 7) text = PanelProfStatus();   /* prof3: the cap line and the world's answers */
    if (g_panelScreen == 9) text = g_inviteSay;   /* INVITE FRIENDS: the last invite's answer */
    if (g_panelScreen == coopui::kScreenSaves) text = saveui::ListStatus(g_saveSay);   /* SAVES OF <WORLD>: its own line, a delete's under it */
    if (g_panelScreen == 1)   /* HOST GAME: a picked world running now says so; the keep-running box ticked with no password says the world will be open */
    {
        const coopworld::WorldRow* kr = PanelPickedRow();
        text = keeprun::KeepStatusPick(g_pressBusy != 0 ? 1 : 0, PanelKeepPickRunning(), g_keepTicked, keeprun::KeepOpenPick(HostPasswordBlank(g_fHostPw) ? 1 : 0, g_keepPickPwHas),   /* T-1255 D: only a world really open */
                                       kr != 0 ? kr->name : std::string(), text, PanelKeepPickOlder());   /* T-1254 B1: an older version still running says so */
    }
    s->setCaption(MyGUI::UString(text.c_str()));
    g_panelStatusCaption = text;
    g_uiStatusCaptionStale = 0;   /* ui7 fold (review-ui7 #3): the layout below measures - and logs - this screen's text */
    PanelLayout(gui);   /* ui5c: the status area as tall as this text (ui5d: and PLAYERS as tall as its list) - acts only when a measured height changed (ui7) */
    g_panelStatusShown = g_panelStatusSeq;
    /* T-201 N1: TRY AGAIN is gone - a join that gets no answer is a CAN'T JOIN box, and JOIN works again after its OK. */
}

/* mp1 (design-mpmenu1 section 3): Host a game and Join a game wait until Your name passes coopworld::DisplayNameOk -
   the one rule the settings file's reader applies to playername= - and the line under the box says why they wait.
   Widgets are touched only when the answer or the sentence changed. */
/* ui5b: PanelLayout (below) is declared above PanelPushStatus (ui5c), which runs it too. */
/* T-201 N1b: HOST / JOIN's own conditions (no press in progress, not linked on JOIN GAME, a picked world and no reset running on HOST GAME) -
   PanelNameCheck adds the name's. */
static bool PanelGoAllowed()
{
    const bool joinedLive = (g_panelMode == 1 && g_panelScreen == 2 && ConfigRole() == kRoleClient && StoreWelcomedThisLink() != 0 && StoreLinkIsUp());
    return g_pressBusy == 0 && !joinedLive && StoreUpdateBackupBusy(0) == 0 && g_ubHostName.empty()   /* T-1584: not while a backup runs */
        && (g_panelScreen != 1 || coopui::WorldButtonLit(g_worldSel.empty() ? 0 : 1, g_resetProc != 0 ? 1 : 0) != 0);   /* the keep-running box asks no password (owner 1508 b) */
}
static void PanelNameCheck(MyGUI::Gui* gui)
{
    const std::string name = coopcfg::CfgTrim(g_fName);
    std::string why;
    const long ok = coopworld::DisplayNameOk(name, &why) ? 1 : 0;
    std::string hint;
    if (ok == 0) hint = name.empty() ? std::string("No player name.") : why;
    if (ok == g_panelNameOkShown && hint == g_panelNameHintShown) return;
    const UiNames& n = NM();
    MyGUI::Button* b;
    b = UiBtn(gui, n.goBtn); if (b) b->setEnabled(ok != 0 && PanelGoAllowed());   /* T-201 N1b (owner 166): HOST / JOIN wait for the name */
    MyGUI::EditBox* e = UiEdit(gui, n.nameHint);
    if (e) e->setCaption(MyGUI::UString(hint.c_str()));
    g_panelNameOkShown = ok;
    g_panelNameHintShown = hint;
    PanelLayout(gui);   /* ui5b: the hint's row appears / goes with its sentence */
}

/* mp1: the name is kept when Host a game / Join a game is pressed - trimmed, checked by the same rule, and written
   to shared_wastelands.cfg only when it changed.  0 = the name is not acceptable (the press is ignored and the hint says
   why).  A write that fails does not stop the player: *err says why, and the name is typed again next time. */
static int PanelNameCommit(std::string* err)
{
    const std::string name = coopcfg::CfgTrim(g_fName);
    if (!coopworld::DisplayNameOk(name, 0)) { g_panelNameOkShown = -1; return 0; }
    g_fName = name;
    if (!ConfigWritePlayerName(name, err))
        ErrorLog("[UI] mp1: the name could not be written to shared_wastelands.cfg - " + (err ? *err : std::string("?")));
    return 1;
}
/* T-201 N1b (owner 166): a name that could not be written is said on HOST GAME / JOIN GAME, after the press's own line. */
static void PanelNameSaveNote(const std::string& err)
{
    if (err.empty()) return;
    ErrorLog("[UI] words1: the player name was not saved: " + err);   /* the file error is the log's, not the player's */
    const std::string line("Your name couldn't be saved. Enter it again next time.");
    PanelSetStatus(g_panelStatus.empty() ? line : g_panelStatus + "\n\n" + line);
}

/* mp3 - THE WORLDS LIST.  ui2: ONE scrolling list (Kenshi's Load Game look) with two columns, WORLD (the name as typed) and
   LAST PLAYED, newest first as coopworld::BuildWorldTable orders them (ui2b: a click on a head re-sorts, LAST PLAYED by time -
   OnCoopWorldListLess); the picked world is the list's selected row.  The rows
   are rebuilt only when g_worlds was re-read; any other push only moves the selection.  With no worlds at all the line over
   the list's first rows says what to do. */
static void PanelKeepPush(MyGUI::Gui* gui);
static void PanelPushWorlds(MyGUI::Gui* gui)
{
    PanelKeepPickRefresh();   /* the picked world's lock read again: "running now" is the lock's fact at this push */
    const UiNames& n = NM();
    const size_t count = g_worlds.size();
    MyGUI::MultiListBox* ml = UiMulti(gui, n.worldList);
    if (ml != 0)
    {
        if (g_worldListShown != g_worldListGen)
        {
            const long long nowUnix = (long long)std::time(0);
            g_worldPlayedKey.clear();   /* ui2b: the LAST PLAYED head's sort, filled before the rows */
            for (size_t k = 0; k < count; ++k)
                UiPlayedKeyNote(g_worldPlayedKey, PanelWorldRunningAt(k) != 0 ? std::string(keeprun::kRunningNowPlayed)
                                                  : coopui::PanelPlayedText(g_worlds[k].lastPlayedUnix, nowUnix, g_worldFresh[k]),
                                PanelWorldRunningAt(k) != 0 ? nowUnix
                                : g_worldFresh[k] != 0 ? kPlayedKeyFresh : (g_worlds[k].lastPlayedUnix > 0 ? g_worlds[k].lastPlayedUnix : kPlayedKeyNone));
            ml->removeAllItems();
            for (size_t k = 0; k < count; ++k)
            {
                const coopworld::WorldRow& r = g_worlds[k];
                ml->addItem(MyGUI::UString(r.name.c_str()));
                ml->setSubItemNameAt(1, k, MyGUI::UString((PanelWorldRunningAt(k) != 0 ? std::string(keeprun::kRunningNowPlayed)
                                                           : coopui::PanelPlayedText(r.lastPlayedUnix, nowUnix, g_worldFresh[k])).c_str()));
            }
            g_worldListShown = g_worldListGen;
        }
        size_t want = MyGUI::ITEM_NONE;
        for (size_t k = 0; k < count; ++k) if (g_worlds[k].folder == g_worldSel) want = k;
        if (ml->getIndexSelected() != want) ml->setIndexSelected(want);
    }
    MyGUI::EditBox* e = UiEdit(gui, n.worldEmpty);
    if (e) e->setVisible(count == 0);
    MyGUI::Button* b;
    /* while a reset runs nothing else touches a world: NEW WORLD, DELETE WORLD and GAME OPTIONS greyed (coopui::WorldButtonLit) */
    const int resetRunning = g_resetProc != 0 ? 1 : 0;
    b = UiBtn(gui, n.newWorldBtn); if (b) b->setEnabled(coopui::WorldButtonLit(1, resetRunning) != 0);
    b = UiBtn(gui, n.deleteBtn);  if (b) b->setEnabled(coopui::WorldButtonLit(g_worldSel.empty() ? 0 : 1, resetRunning) != 0 && StoreUpdateBackupBusy(0) == 0);   /* T-1584: greyed while a backup runs */
    if (b) b->setCaption(MyGUI::UString(PanelKeepPickRunning() != 0 ? keeprun::kStopBtn : saveui::kDeleteBtn));   /* STOP WORLD for a world running now */
    b = UiBtn(gui, n.resetBtn);   if (b) b->setEnabled(PanelResetLit() != 0);   /* greyed: no pick, this game hosts or has opened a world, or a reset runs */
    b = UiBtn(gui, n.renameBtn);  if (b) b->setEnabled(PanelResetLit() != 0);   /* T-1505 (decision 1954): RESET WORLD's rule exactly */
    b = UiBtn(gui, n.savesBtn);   if (b) b->setEnabled(PanelSavesLit() != 0);
    b = UiBtn(gui, n.optionsBtn); if (b) b->setEnabled(coopui::WorldButtonLit(g_worldSel.empty() ? 0 : 1, resetRunning) != 0);   /* mp5: Game options is for the picked world */
    PanelKeepPush(gui);
}

/* mp5 - THE GAME OPTIONS ROWS.  Slot r shows the r-th option of the open tab: label, <, value, > - or a tick box. */
static void PanelSetTextBox(MyGUI::Gui* gui, const std::string& name, const std::string& text, bool visible)
{
    MyGUI::Widget* w = UiFind(gui, name);
    if (w == 0) return;
    w->setVisible(visible);
    MyGUI::TextBox* t = w->castType<MyGUI::TextBox>(false);
    if (t) t->setCaption(MyGUI::UString(text.c_str()));
    else ::InterlockedIncrement64(&g_panelCastNull);
}
static std::string PanelOptWorldName()
{
    if (g_optInWorld != 0) return g_optWorldTitle;   /* in a running world: that world's name */
    for (size_t k = 0; k < g_worlds.size(); ++k) if (g_worlds[k].folder == g_optWorld) return g_worlds[k].name;
    return g_optWorld;
}
/* Greys a row's widget, or lights it back: Kenshi's skins draw a disabled box or label exactly as an enabled one (and the
   text colour they report is not the colour they draw), so a greyed widget is drawn at half opacity - its box and its words. */
static void UiGreyText(MyGUI::Widget* w, bool lit)
{
    if (w == 0) return;
    const float a = lit ? 1.0f : 0.5f;
    if (w->getAlpha() != a) w->setAlpha(a);
}
/* HOST GAME's keep-running widgets, touched only when their state changed: the tick box as g_keepTicked, the note (and, ticked, the
   warning) under it, PASSWORD and PORT greyed with PORT showing the saved port while the picked world runs now (the box's own text
   comes back when the pick moves), and HOST lit by PanelGoAllowed. The status line follows on the next push. */
static void PanelKeepPush(MyGUI::Gui* gui)
{
    if (gui == 0) return;
    const UiNames& n = NM();
    const int running = PanelKeepPickRunning();
    if (running != 0 && g_keepPortSwapped == 0) { g_keepPortBefore = g_fPort; g_keepPortSwapped = 1; }
    std::string port = g_fPort;
    if (running != 0) port = keeprun::KeyPortText(g_keepPickPort);
    else if (g_keepPortSwapped != 0) { port = g_keepPortBefore; g_keepPortSwapped = 0; }
    const std::string sig = std::string(running != 0 ? "R" : "r") + (g_keepTicked != 0 ? "T" : "t") + (HostPasswordBlank(g_fHostPw) ? "E" : "e")
                          + (g_pressBusy != 0 ? "B" : "b") + (g_panelNameOkShown > 0 ? "N" : "n") + (g_keepPickPwHas > 0 ? "P" : g_keepPickPwHas == 0 ? "p" : "?") + g_keepPickFolder + "|" + port;
    if (sig == g_keepShownSig && port == g_fPort) return;
    g_keepShownSig = sig;
    if (port != g_fPort) { g_fPort = port; MyGUI::EditBox* pe = UiEdit(gui, n.portEdit); if (pe) pe->setCaption(MyGUI::UString(g_fPort.c_str())); }
    const bool lit = (running == 0);
    MyGUI::Widget* w;
    w = UiFind(gui, n.hostPwEdit);    if (w) w->setEnabled(lit); UiGreyText(w, lit);
    w = UiFind(gui, n.hostPwShowBtn); if (w) w->setEnabled(lit); UiGreyText(w, lit);
    w = UiFind(gui, n.hostPwLabel);   UiGreyText(w, lit);
    w = UiFind(gui, n.portEdit);      if (w) w->setEnabled(lit); UiGreyText(w, lit);
    w = UiFind(gui, n.portLabel);     UiGreyText(w, lit);
    MyGUI::Button* b = UiBtn(gui, n.keepTick);
    if (b != 0 && b->getStateSelected() != (g_keepTicked != 0)) b->setStateSelected(g_keepTicked != 0);
    const std::string note = keeprun::KeepNoteText(g_keepTicked);
    if (note != g_keepNoteShown) { MyGUI::EditBox* e = UiEdit(gui, n.keepNote); if (e) e->setCaption(MyGUI::UString(note.c_str())); g_keepNoteShown = note; }
    b = UiBtn(gui, n.goBtn);
    if (b != 0 && g_panelScreen == 1) b->setEnabled(g_panelNameOkShown > 0 && PanelGoAllowed());
    ++g_panelStatusSeq;   /* HOST GAME's status line says the new state on its next push (keeprun::KeepStatusPick) */
    PanelLayout(gui);     /* the note as tall as its text */
}

/* T-1392 review fix 4: GAME OPTIONS' option row r onto the band b - each widget's left and width kept, its top and height moved only when
   they differ (the tick box: square, centred in the row, as PanelBuild makes it). A { 0, 0 } band (a row the state has not) moves nothing. */
static void UiOptRowPlace(MyGUI::Gui* gui, int r, const coopui::PanelBand& b)
{
    if (b.h <= 0 || r < 0 || r >= coopui::kOptRowsShown) return;
    const UiNames& n = NM();
    MyGUI::Widget* ws[4] = { UiFind(gui, n.optLabel[r]), UiFind(gui, n.optDec[r]), UiFind(gui, n.optVal[r]), UiFind(gui, n.optInc[r]) };
    int stepW = 0;
    for (int k = 0; k < 4; ++k)
    {
        if (ws[k] == 0) continue;
        const MyGUI::IntCoord c = ws[k]->getCoord();
        if (k == 1) stepW = c.width;
        if (c.top != b.top || c.height != b.h) ws[k]->setCoord(c.left, b.top, c.width, b.h);
    }
    MyGUI::Widget* t = UiFind(gui, n.optTick[r]);
    if (t != 0 && stepW > 0)
    {
        const int tickW = b.h < stepW ? b.h : stepW;
        const int ty = b.top + (b.h - tickW) / 2;
        const MyGUI::IntCoord c = t->getCoord();
        if (c.top != ty || c.width != tickW || c.height != tickW) t->setCoord(c.left, ty, tickW, tickW);
    }
}
static void PanelPushOptions(MyGUI::Gui* gui)
{
    const UiNames& n = NM();
    MyGUI::Button* b;
    const int adm = UiOptAdminNow();
    const int ctl = coopui::OptControlsLit(g_optInWorld, adm);   /* in a running world only an admin's controls work */
    for (int t = 0; t < coopui::kOptTabCount; ++t) { b = UiBtn(gui, n.optTab[t]); if (b) b->setStateSelected(t == (int)g_optTab); }
    {   /* T-1392 review fix 4: main's ten row slots, the tall rows (twelve since T-1550) only while the open tab shows more than ten
           (MULTIPLAYER with MENUS AND BUILDING and LOADING AREAS); with the admin line up they share the band above it (panelfit.h PanelOptRowBand) */
        const int eleven = coopui::OptIndexShown((int)g_optTab, coopui::kOptRowSlots, g_optVal) >= 0 ? 1 : 0;
        const int noteUp = coopui::OptAdminOnlyLine(g_optInWorld, adm).empty() ? 0 : 1;
        if (g_optBuiltRowH > 0)
            for (int r = 0; r < coopui::kOptRowsShown; ++r) UiOptRowPlace(gui, r, coopui::PanelOptRowBand(g_optBuiltLay, g_optBuiltRowH, r, eleven, noteUp));
    }
    for (int r = 0; r < coopui::kOptRowsShown; ++r)
    {
        const int i = coopui::OptIndexShown((int)g_optTab, r, g_optVal);   /* T-1392: a hidden row leaves no gap */
        const bool on = i >= 0;
        const bool tick = on && coopui::OptIsTick(i);
        const bool typed = on && coopui::OptDefs()[i].kind == coopui::kOptKindAmount;   /* T-556: the fee box stands in the value's place */
        const bool step = on && !tick && !typed;
        const bool lit = on && coopui::OptRowLit(i, g_optVal);   /* T-556: a row that depends on RESURRECTION greys with it */
        const bool can = on && coopui::OptRowChangeable(i, g_optVal, ctl);
        PanelSetTextBox(gui, n.optLabel[r], on ? std::string(coopui::OptDefs()[i].label) : std::string(), on);
        PanelSetTextBox(gui, n.optVal[r], step ? coopui::OptShown(i, g_optVal[i]) : std::string(), step);
        MyGUI::Widget* w = UiFind(gui, n.optLabel[r]); if (w) { w->setEnabled(lit || !on); UiGreyText(w, lit || !on); }
        w = UiFind(gui, n.optVal[r]);                  if (w) { w->setEnabled(lit || !on); UiGreyText(w, lit || !on); }
        b = UiBtn(gui, n.optDec[r]);  if (b) { b->setVisible(step); b->setEnabled(step && can && coopui::OptCanStep(i, g_optVal[i], -1)); UiGreyText(b, ctl != 0); }
        b = UiBtn(gui, n.optInc[r]);  if (b) { b->setVisible(step); b->setEnabled(step && can && coopui::OptCanStep(i, g_optVal[i], 1)); UiGreyText(b, ctl != 0); }
        b = UiBtn(gui, n.optTick[r]);
        if (b)
        {
            b->setVisible(tick);
            if (g_optInWorld != 0) b->setEnabled(tick && can);   /* the title screen's tick boxes are never switched off */
            UiGreyText(b, ctl != 0);
            b->setStateSelected(coopui::OptTickOn(i, on ? g_optVal[i] : std::string()));
        }
    }
    MyGUI::EditBox* e;
    /* T-556: the RESURRECTION FEE box - shown on the tab that holds it, greyed with its row; its text is set only when it
       differs, so a push never moves the cursor of a box being typed in. */
    const int fee = coopui::OptIndexOfKey(swfee::kKeyAmount);
    e = UiEdit(gui, n.optFeeEdit);
    if (e && fee >= 0)
    {
        const bool shown = coopui::OptDefs()[fee].tab == (int)g_optTab;
        {   /* T-1392: the box stands on its row's slot, which moves down one while MENUS AND BUILDING is shown - its label's band */
            const int fr = coopui::OptRowShownOf(coopui::OptDefs()[fee].tab, fee, g_optVal);
            MyGUI::Widget* lw = fr >= 0 ? UiFind(gui, n.optLabel[fr]) : 0;
            if (lw != 0)
            {
                const MyGUI::IntCoord lc = lw->getCoord(), ec = e->getCoord();
                if (ec.top != lc.top || ec.height != lc.height) e->setCoord(ec.left, lc.top, ec.width, lc.height);
            }
        }
        e->setVisible(shown);
        e->setEnabled(shown && coopui::OptRowChangeable(fee, g_optVal, ctl));
        UiGreyText(e, coopui::OptRowChangeable(fee, g_optVal, ctl));
        if (UiTextOf(e, 64) != g_optFeeTyped) e->setCaption(MyGUI::UString(g_optFeeTyped.c_str()));
    }
    b = UiBtn(gui, n.optDefaultsBtn); if (b) { b->setEnabled(ctl != 0); UiGreyText(b, ctl != 0); }
    const std::string only = coopui::OptAdminOnlyLine(g_optInWorld, adm);
    PanelSetTextBox(gui, std::string(kOptAdminLineName), only, !only.empty());
    {   /* T-247 (the approved page, version 3 sections 1-2): the MODS tab in a running world - the world's list, this game's mods, the
           button (admins only: greyed for others, option a) and its question. On the title screen the tab holds DIFFERENT MODS alone. */
        const bool modsTab = (int)g_optTab == coopui::kOptTabMods && g_optInWorld != 0;
        int haveList = 0; coopmods::ModList wl; std::string by, at; unsigned flags = 0; long long seq = 0;
        const bool known = modsTab && StoreWorldMods(&haveList, &wl, &by, &at, &flags, &seq) != 0;
        const std::string worldLine = known ? coopmods::ModsWorldLine(haveList, wl, by, at, (flags & playermods::kFlagYouSetIt) ? 1 : 0) : std::string();
        const std::string yourLine = known ? coopmods::ModsOrderYourLine(haveList, wl, StoreOwnMods(), g_modsOrderWrittenFor) : std::string();   /* T-1375: after YES */
        PanelSetTextBox(gui, std::string(kOptModsWorldName), worldLine, !worldLine.empty());
        PanelSetTextBox(gui, std::string(kOptModsYourName), yourLine, !yourLine.empty());
        /* T-1375: the order question and its after-YES box are anyone's; USE MY MODS's question is an admin's */
        const int orderSt = known ? coopmods::ModsOrderTabState(haveList, wl, StoreOwnMods(), g_modsOrderWrittenFor) : coopmods::kMoTabNone;
        const bool orderAsk = g_optModsAsking == kOptModsAskOrder || OptModsAfterYes();
        if (!modsTab || (g_optModsAsking == kOptModsAskUse && adm == 0) || (g_optModsAsking == kOptModsAskOrder && orderSt != coopmods::kMoTabButton)) g_optModsAsking = 0;
        const bool asking = modsTab && g_optModsAsking != 0;
        MyGUI::Widget* askBox = UiFind(gui, std::string(kOptModsAskName)); if (askBox) askBox->setVisible(asking);   /* section 2: the WORLD'S MODS / MOD ORDER box */
        if (asking)
        {   /* T-1375: the box's title, sentence and buttons for the question it is asking */
            MyGUI::Window* aw = askBox != 0 ? askBox->castType<MyGUI::Window>(false) : 0;
            const char* const title = orderAsk ? coopmods::kModsOrderTitle : coopmods::kModsAskTitle;
            if (aw != 0 && aw->getCaption() != MyGUI::UString(title)) aw->setCaption(MyGUI::UString(title));
            const char* const said = g_optModsAsking == kOptModsAskOrderDone ? coopmods::kModsOrderDone : g_optModsAsking == kOptModsAskOrderFailed ? coopmods::kModsOrderFailed : g_optModsAsking == kOptModsAskOrder ? coopmods::kModsOrderAsk : coopmods::kModsAskText;
            MyGUI::EditBox* ae = UiEdit(gui, std::string(kOptModsAskTextName));
            if (ae != 0 && ae->getCaption() != MyGUI::UString(said)) ae->setCaption(MyGUI::UString(said));
        }
        b = UiBtn(gui, std::string(kOptModsUseName)); if (b) { b->setVisible(modsTab); b->setEnabled(modsTab && adm != 0 && !asking); UiGreyText(b, adm != 0); }
        b = UiBtn(gui, std::string(kOptModsOrderName));   /* T-1375 (section 1): never greyed for a non-admin - it changes only this game */
        if (b) { const bool on = modsTab && orderSt == coopmods::kMoTabButton; b->setVisible(on); b->setEnabled(on && !asking); UiGreyText(b, true); }
        b = UiBtn(gui, std::string(kOptModsYesName)); if (b) { b->setVisible(!OptModsAfterYes()); b->setEnabled(asking && !OptModsAfterYes()); }
        b = UiBtn(gui, std::string(kOptModsNoName));
        if (b)
        {
            const char* const cap = OptModsAfterYes() ? "OK" : coopmods::kModsOrderNo;   /* T-1375: the after-YES box's OK (done or could not) */
            if (b->getCaption() != MyGUI::UString(cap)) b->setCaption(MyGUI::UString(cap));
            b->setEnabled(asking);
        }
    }
    g_optCtlShown = ctl;
}

/* prof3 (design-mpmenu1 section 8) - [F] PROFILES (words1; was YOUR PROFILES IN THIS WORLD).  Shown after a connection this panel started, when
   the world has sent this player's profiles; nothing is picked until PLAY. */
static const StoreProfRow* PanelProfPicked()
{
    for (size_t i = 0; i < g_profList.size(); ++i) if (g_profList[i].num == g_profSel) return &g_profList[i];
    return 0;
}
/* T-220 (b): the world a PROFILES title names - in SELECT mode (HOST GAME's CHANGE) the picked row CHANGE edits (g_hostProfWorld),
   by the name the worlds list shows; otherwise the hosted world (g_fWorld), as before. */
static std::string PanelProfTitleWorld()
{
    if (g_profMode != 1) return g_fWorld;
    const coopworld::WorldRow* r = PanelPickedRow();
    return (r != 0 && r->folder == g_hostProfWorld) ? r->name : g_hostProfWorld;
}
/* SAVES OF <WORLD>: MADE / HOW / SIZE, the rows filled again only when the saves were read again; any other push moves the pick only. */
static std::string PanelSaveWhen(const worldsave::SaveRow& r)
{
    std::tm t, now;
    const __time64_t at = (__time64_t)r.notes.atUnix, n = (__time64_t)std::time(0);
    if (r.notes.atUnix == 0 || _localtime64_s(&t, &at) != 0 || _localtime64_s(&now, &n) != 0) return r.notes.localText;
    const std::string s = saveui::WhenText(t, now.tm_year + 1900);
    return s.empty() ? r.notes.localText : s;
}
static const worldsave::SaveRow* PanelPickedSave()
{
    for (size_t i = 0; i < g_saves.size(); ++i) if (g_saves[i].folder == g_saveSel) return &g_saves[i];
    return 0;
}
static void PanelPushSaves(MyGUI::Gui* gui)
{
    const UiNames& n = NM();
    MyGUI::MultiListBox* ml = UiMulti(gui, n.saveList);
    if (ml != 0)
    {
        if (g_saveListShown != g_saveListGen)
        {
            g_saveMadeKey.clear(); g_saveSizeKey.clear();
            for (size_t k = 0; k < g_saves.size(); ++k)
            {
                UiPlayedKeyNote(g_saveMadeKey, PanelSaveWhen(g_saves[k]), (long long)g_saves[k].notes.atUnix);
                UiPlayedKeyNote(g_saveSizeKey, saveui::SizeText(g_saves[k].notes.bytes), (long long)g_saves[k].notes.bytes);
            }
            ml->removeAllItems();
            for (size_t k = 0; k < g_saves.size(); ++k)
            {
                ml->addItem(MyGUI::UString(PanelSaveWhen(g_saves[k]).c_str()));
                ml->setSubItemNameAt(1, k, MyGUI::UString(saveui::HowText(g_saves[k].notes.kind)));
                ml->setSubItemNameAt(2, k, MyGUI::UString(saveui::SizeText(g_saves[k].notes.bytes).c_str()));
            }
            g_saveListShown = g_saveListGen;
        }
        size_t want = MyGUI::ITEM_NONE;
        for (size_t k = 0; k < g_saves.size(); ++k) if (g_saves[k].folder == g_saveSel) want = k;
        if (ml->getIndexSelected() != want) ml->setIndexSelected(want);
    }
    MyGUI::EditBox* e = UiEdit(gui, n.saveEmpty);
    if (e) e->setVisible(g_saveRead != 0 && g_saves.empty());
    const bool lit = saveui::RowBtnLit(PanelPickedSave() != 0 ? 1 : 0, PanelSavesLit()) != 0;
    MyGUI::Button* b;
    b = UiBtn(gui, n.saveLoad);   if (b) b->setEnabled(lit);
    b = UiBtn(gui, n.saveDelete); if (b) b->setEnabled(lit);
}
/* ui5: the PROFILES titles are coopui::PanelScreenTitle's (panelstatus.h), with every other screen's. */
static void PanelPushProfiles(MyGUI::Gui* gui)
{
    const UiNames& n = NM();
    const long count = (long)g_profList.size();
    const long long nowUnix = (long long)std::time(0);
    const int waiting = StoreProfilesWaiting();
    const bool ready = (waiting != 0 || g_profMode == 1) && g_profBusy == 0;   /* T-201 PP6': SELECT mode needs no world */
    /* ui2: ONE scrolling list with three real columns NAME / FACTION / LAST PLAYED (it was a heads line spaced by hand over
       four row buttons with Up / Down).  Rows rebuilt only when g_profList changed; any other push only moves the pick. */
    MyGUI::MultiListBox* ml = UiMulti(gui, n.profList);
    if (ml != 0)
    {
        if (g_profListShown != g_profListGen)
        {
            g_profPlayedKey.clear();   /* ui2b: the LAST PLAYED head's sort, filled before the rows */
            for (size_t k = 0; k < g_profList.size(); ++k)
                UiPlayedKeyNote(g_profPlayedKey, coopui::PanelProfilePlayedText(g_profList[k].lastPlayed, nowUnix),
                                g_profList[k].lastPlayed > 0 ? g_profList[k].lastPlayed : kPlayedKeyNone);
            ml->removeAllItems();
            for (size_t k = 0; k < g_profList.size(); ++k)
            {
                const StoreProfRow& r = g_profList[k];
                ml->addItem(MyGUI::UString(r.name.c_str()));
                ml->setSubItemNameAt(1, k, MyGUI::UString(r.faction.c_str()));
                ml->setSubItemNameAt(2, k, MyGUI::UString(coopui::PanelProfilePlayedText(r.lastPlayed, nowUnix).c_str()));
            }
            g_profListShown = g_profListGen;
        }
        size_t want = MyGUI::ITEM_NONE;
        for (size_t k = 0; k < g_profList.size(); ++k) if (g_profList[k].num == g_profSel) want = k;
        if (ml->getIndexSelected() != want) ml->setIndexSelected(want);
    }
    MyGUI::Button* b;
    b = UiBtn(gui, n.profPlay);   if (b) { b->setCaption(MyGUI::UString(coopui::ProfMainButtonText(g_profMode))); b->setEnabled(ready && PanelProfPicked() != 0); }   /* T-201 PP6' (owner 143) */
    b = UiBtn(gui, n.profNew);    if (b) b->setEnabled(ready && coopui::PanelProfileNewAllowed((unsigned)count, g_profCapUi) != 0);   /* greyed at the cap */
    b = UiBtn(gui, n.profDelete); if (b) b->setEnabled(ready && PanelProfPicked() != 0 && (g_profMode == 0 || PanelProfOfflineEditable()) && StoreUpdateBackupBusy(0) == 0);   /* T-201 PP6' (owner 178a): from CHANGE too - this game edits the world's file while it is not running */
    b = UiBtn(gui, n.chooseBtn);  if (b) b->setEnabled(waiting != 0);   /* mp4's greyed Choose my profile, lit while a pick waits */
}
/* T-1096 part 3 (owner 1224; the approved page) - NEW PROFILE's START WITH row and IMPORT FROM SINGLE PLAYER, pushed with the rest. The
   row's words, its greying and the two boxes' lines are spimport.h's (swept offline); a running world's answer word is read at every
   push, CHANGE's options.txt when NEW PROFILE opened (PanelStartLoad). */
/* T-1383 fold (review item 4): the creator tick boxes show only while this game would hold the claim NOW - on HOST GAME's CHANGE the
   world folder (the HOST press asks the world again); with a running world only an answer that came after the picker's own re-ask */
static bool ImpCreatorShown()
{
    if (!g_startState.creator) return false;
    return g_profMode == 1 || (g_impReasked != 0 && StoreSpAnswerGen() != g_impReaskGen);
}
static void PanelPushStart(MyGUI::Gui* gui)
{
    const UiNames& n = NM();
    if (g_profMode != 1) { g_startState = spimport::StartRowFromWord(StoreSpImportWord()); g_startWorld.clear(); }
    const bool allowed = g_startState.allowed;
    if (!allowed) g_profStartImport = 0;   /* the row stays on "A new character" */
    const bool onNew  = g_panelScreen == 7 && g_profDlg == 1;
    const bool onPick = g_panelScreen == 7 && g_profDlg == coopui::kProfDlgImport;
    const bool picked = spimport::StartImportPicked(g_profStartImport != 0, allowed);
    /* owner 1233: the host (HOST GAME's CHANGE, or this game hosting the running world) gets no hint when import is Not allowed */
    g_startHintShown = onNew ? std::string(spimport::StartHintAs(picked, allowed, g_profMode == 1 || ConfigRole() == kRoleHost)) : std::string();
    MyGUI::Widget* w;
    MyGUI::TextBox* t;
    MyGUI::Button* b;
    MyGUI::EditBox* e;
    w = UiFind(gui, n.startLabel); if (w) w->setVisible(onNew);
    w = UiFind(gui, n.startVal);
    t = w ? w->castType<MyGUI::TextBox>(false) : 0;
    if (t) t->setCaption(MyGUI::UString(spimport::StartValue(picked, allowed)));
    if (w) w->setVisible(onNew);
    b = UiBtn(gui, n.startDec); if (b) { b->setVisible(onNew); b->setEnabled(spimport::StartArrowsLit(allowed)); }
    b = UiBtn(gui, n.startInc); if (b) { b->setVisible(onNew); b->setEnabled(spimport::StartArrowsLit(allowed)); }
    e = UiEdit(gui, n.startHint); if (e) { e->setCaption(MyGUI::UString(g_startHintShown.c_str())); e->setVisible(!g_startHintShown.empty()); }
    bool rowPicked = false;
    for (size_t k = 0; k < g_impSaves.size(); ++k) if (!g_impSelFolder.empty() && g_impSaves[k].first == g_impSelFolder) rowPicked = true;
    b = UiBtn(gui, n.dlgOk);
    if (b)
    {
        if (onNew)  b->setCaption(MyGUI::UString(spimport::StartButton(picked, allowed)));   /* NEXT with import picked, else CREATE */
        if (onPick) b->setCaption(MyGUI::UString(spimport::kBtnImport));
        b->setEnabled(!onPick || rowPicked);   /* IMPORT greyed with no save picked (an empty list) */
    }
    MyGUI::MultiListBox* ml = UiMulti(gui, n.impList);
    if (ml != 0)
    {
        if (g_impListShown != g_impListGen)
        {
            const long long nowUnix = (long long)std::time(0);
            g_impPlayedKey.clear();   /* the LAST PLAYED head's sort, filled before the rows */
            for (size_t k = 0; k < g_impSaves.size(); ++k)
            {
                const long long u = coopworld::FileTimeToUnix(g_impSaves[k].second);
                UiPlayedKeyNote(g_impPlayedKey, coopui::PanelPlayedText(u, nowUnix, 0), u > 0 ? u : kPlayedKeyNone);
            }
            ml->removeAllItems();
            std::string shown;   /* T-1383 (F1068): the rows as the picker shows them - SAVE and LAST PLAYED - for the run's log */
            for (size_t k = 0; k < g_impSaves.size(); ++k)
            {
                const std::string played = coopui::PanelPlayedText(coopworld::FileTimeToUnix(g_impSaves[k].second), nowUnix, 0);
                ml->addItem(MyGUI::UString(g_impSaves[k].first.c_str()));
                ml->setSubItemNameAt(1, k, MyGUI::UString(played.c_str()));
                if (k < 8) shown += std::string(k ? " | " : "") + "'" + g_impSaves[k].first + "' = '" + played + "'";
            }
            if (const int sw_qd = QuietLogDecide(&s_rlImpListLines, "[UI]", 0, 0))
            {
                ++g_impListLines;
                RateLogOut(sw_qd, "[UI] the import picker shows " + coopui::PanelNum((long long)g_impSaves.size()) + " row(s)): " + shown);
            }
            g_impListShown = g_impListGen;
        }
        size_t want = MyGUI::ITEM_NONE;   /* the picked save's row, found by its SAVE text (a head may have sorted the rows) */
        for (size_t k = 0; k < g_impSaves.size() && !g_impSelFolder.empty(); ++k)
            if (g_impSelFolder == ml->getItemNameAt(k).asUTF8_c_str()) { want = k; break; }
        if (ml->getIndexSelected() != want) ml->setIndexSelected(want);
        ml->setVisible(onPick);
    }
    e = UiEdit(gui, n.impEmpty); if (e) e->setVisible(onPick && g_impSaves.empty());   /* "No single-player saves found." */
    /* T-1383 (the approved page, version 3): the one sentence by the host's money / research options; the two tick boxes and their note
       only for the world's first profile (the answer word's CREATOR, or on CHANGE a world folder with no profile and no history) */
    g_impCarryShown = onPick ? std::string(spimport::CarrySentence(g_startState.money, g_startState.research)) : std::string();
    e = UiEdit(gui, n.impCarry); if (e) { e->setCaption(MyGUI::UString(g_impCarryShown.c_str())); e->setVisible(onPick); }
    const bool boxes = onPick && ImpCreatorShown();
    g_impNoteShown = boxes ? std::string(spimport::kCreatorNote) : std::string();
    e = UiEdit(gui, n.impNote); if (e) { e->setCaption(MyGUI::UString(g_impNoteShown.c_str())); e->setVisible(boxes); }
    b = UiBtn(gui, n.impDeadTick); if (b) { b->setStateSelected(g_impDeadTicked != 0); b->setVisible(boxes); }
    b = UiBtn(gui, n.impRelTick);  if (b) { b->setStateSelected(g_impRelTicked != 0); b->setVisible(boxes); }
    w = UiFind(gui, n.impDeadLabel); if (w) w->setVisible(boxes);
    w = UiFind(gui, n.impRelLabel);  if (w) w->setVisible(boxes);
    w = UiFind(gui, n.impArrival); if (w) w->setVisible(onPick);
}
static void PanelProfOpen()
{
    if (g_panelScreen != 7) ::InterlockedIncrement64(&g_profilesShown);
    g_panelScreen = 7;
    g_profDlg = 0;
    g_profEverShown = 1;
}
static void PanelProfAction(int act, size_t picked)   /* ui2: picked = the list's selected row (kActProfPick only) */
{
    if (act == kActChooseProfile)
    {
        DebugLog("[UI] prof3: Choose my profile pressed" + std::string(StoreProfilesWaiting() ? "" : " - nothing waits for a pick"));
        if (StoreProfilesWaiting()) PanelProfOpen();
        return;
    }
    if (g_panelScreen != 7 || g_profDlg != 0) return;
    if (act == kActProfPick)
    {
        if (picked >= g_profList.size() || g_profListShown != g_profListGen) return;   /* ui2: a list older than g_profList is ignored */
        g_profSel = g_profList[picked].num;
        DebugLog("[UI] prof3: row picked - profile " + coopui::PanelNum((long long)g_profSel) + " '" + g_profList[picked].name + "'");
        return;
    }
    const StoreProfRow* r = PanelProfPicked();
    const std::string which = r ? " - profile " + coopui::PanelNum((long long)r->num) + " '" + r->name + "'" : std::string(" with no row picked");
    if (act == kActProfPlay && g_profMode == 1)   /* T-201 PP6' (owner 143): SELECT - back to HOST GAME with that profile; nothing starts */
    {
        DebugLog("[UI] SELECT pressed" + which);
        if (r == 0) return;
        g_hostProfNum = r->num;
        g_hostProfNew.clear();
        g_hostProfImport.clear();   /* T-1096 part 3 */
        g_profMode = 0;
        g_panelScreen = 1;
        return;
    }
    if (act == kActProfPlay)
    {
        DebugLog("[UI] prof3: PLAY pressed" + which);
        if (PanelTitleLeftRefuses((int)g_panelMode) != 0) return;
        if (r == 0 || g_profBusy != 0) return;
        if (!StoreProfilePickFromPanel(r->num))
        {
            g_profSay = "Profile selection has closed.";
            return;
        }
        ::InterlockedIncrement64(&g_profPicked);
        /* T-201 PP6' (owner 159): PLAY loads you in - the world admits the pick (its WELCOME), then LoadTick decides and acts. */
        g_profBusy = 1;
        LoadBegin(g_panelMode == 0 ? 1 : 2);
        return;
    }
    if (act == kActProfNew)
    {
        DebugLog("[UI] prof3: NEW PROFILE pressed (" + coopui::PanelNum((long long)g_profList.size()) + " of cap " + coopui::PanelNum((long long)g_profCapUi) + ")");
        if (g_profBusy != 0) return;
        if (!coopui::PanelProfileNewAllowed((unsigned)g_profList.size(), g_profCapUi)) { ::InterlockedIncrement64(&g_profRefusedAtCap); return; }
        g_fNewWorld.clear();   /* the dialog's name box is the New world box, reused */
        g_dlgText.clear();
        g_profStartImport = 0;   /* T-1096 part 3: START WITH opens on "A new character" */
        PanelStartLoad();
        g_profDlg = 1;
        return;
    }
    if (act == kActProfDelete)
    {
        DebugLog("[UI] prof3: DELETE pressed" + which);
        if (r == 0 || g_profBusy != 0) return;
        if (g_profMode == 1 && !PanelProfOfflineEditable()) return;   /* T-201 PP6' (owner 178a): this game's helper holds that world */
        g_dlgText = "Delete '" + r->name + "'? You won't be able to play it in this world again.";
        g_profDlg = 2;
        return;
    }
}
/* T-1096 part 3: NEXT on NEW PROFILE - IMPORT FROM SINGLE PLAYER with this computer's single-player saves (spimport.h's filter), the
   newest picked. */
static void PanelImpOpen(const std::string& name)
{
    g_impName = name;
    StoreSpImportSaves(&g_impSaves);
    g_impSelFolder = g_impSaves.empty() ? std::string() : g_impSaves[0].first;
    ++g_impListGen;
    g_impDeadTicked = 0; g_impRelTicked = 0;   /* T-1383: the creator's boxes open unticked */
    g_impReasked = 0;
    if (g_profMode != 1 && g_startState.creator)
    {   /* T-1383 fold (review item 4): the last answer said CREATOR - it may be from before another player's first profile; ask again */
        g_impReaskGen = StoreSpAnswerGen();
        g_impReasked = StoreSpImportReask() ? 1 : 0;
        DebugLog(std::string("[UI] the import picker asks the world again whether this import would make the world's creator")
                 + (g_impReasked ? std::string() : std::string(" - NOT SENT (no link): no creator tick boxes this time")));
    }
    g_dlgText = spimport::kPickText;
    g_profDlg = coopui::kProfDlgImport;
    DebugLog("[UI] NEXT on NEW PROFILE for '" + name + "' - IMPORT FROM SINGLE PLAYER with " + coopui::PanelNum((long long)g_impSaves.size())
             + " single-player save(s)" + (g_profMode == 1 ? std::string(" (CHANGE - made at the HOST press)") : std::string())
             + (g_startState.creator ? std::string(" - the world's first profile, the two creator tick boxes show") : std::string(" - not the world's first profile, no creator tick boxes")));
}
/* T-1096 part 3: IMPORT - the road `profile import <folder>` takes (StoreSpImportRequest: the world decides whether this player may);
   on HOST GAME's CHANGE the world is not running, so the HOST press makes the profile with import (LoadHostPickStep). */
static void PanelImpConfirm()
{
    std::string folder;
    for (size_t k = 0; k < g_impSaves.size(); ++k) if (!g_impSelFolder.empty() && g_impSaves[k].first == g_impSelFolder) folder = g_impSelFolder;
    const unsigned ask = spimport::CreatorAsk(ImpCreatorShown(), g_impDeadTicked != 0, g_impRelTicked != 0);   /* T-1383; fold: only while the boxes show */
    DebugLog("[UI] IMPORT pressed for '" + g_impName + "' from single-player save '" + folder + "'"
             + (ImpCreatorShown() ? std::string(" - the world's first profile: ") + spimport::kTickDead + " " + (g_impDeadTicked != 0 ? "ticked" : "unticked")
                                       + ", " + spimport::kTickRelations + " " + (g_impRelTicked != 0 ? "ticked" : "unticked") : std::string()));
    if (folder.empty()) return;
    if (g_profMode == 1)
    {
        g_profDlg = 0;
        g_hostProfNum = 0;
        g_hostProfNew = g_impName;
        g_hostProfImport = folder;
        g_hostProfImportAsk = ask;
        g_profMode = 0;
        g_panelScreen = 1;
        return;
    }
    if (!StoreSpImportRequest(g_impName, folder, ask))
    {
        std::vector<std::pair<std::string, unsigned long long> > now;
        StoreSpImportSaves(&now);
        bool still = false;
        for (size_t k = 0; k < now.size(); ++k) if (now[k].first == folder) still = true;
        if (still) { g_profDlg = 0; g_profSay = "You're no longer connected to this world."; return; }   /* words1b: the link went down */
        g_impSaves = now;   /* that save is gone or no longer a single-player save: the list again, nothing picked */
        g_impSelFolder.clear();
        ++g_impListGen;
        return;
    }
    ::InterlockedIncrement64(&g_profNewAsked);
    g_profDlg = 0;
    g_profBusy = 1;
    g_profSay = "Creating '" + g_impName + "'...";
}
static void PanelProfDlgOk()
{
    if (g_profDlg == 1 && spimport::StartImportPicked(g_profStartImport != 0, g_startState.allowed))   /* T-1096 part 3: NEXT - the save picker */
    {
        const std::string name = coopcfg::CfgTrim(g_fNewWorld);
        std::string why;
        if (!coopworld::DisplayNameOk(name, &why)) { g_dlgText = why; return; }   /* the dialog stays open and says why, as CREATE */
        if (g_profMode == 1)   /* CHANGE: a name another profile in that world holds is refused now, as CREATE there does */
        {   /* T-1452: the world server's own decision (NewImportDecide) - the host's own never-played profile under that name takes the import */
            std::string text;
            PanelReadProfilesFile(g_hostProfWorld, &text);
            const std::vector<coopprof::Row> fileRows = coopprof::ActiveRowsOfFile(text);
            int attach = -1;
            const int v = coopprof::HostChangeNewImportDecide(fileRows, StoreWorldPlayerId(g_hostProfWorld), name, &attach);   /* the id through the world's aliases.txt */
            if (v != coopprof::kOk)
            {
                DebugLog("[IMPORT] UI: CHANGE's NEW with import '" + name + "' refused[" + coopprof::VerdictName(v) + "] by that world's profiles.txt (the world not running)");
                g_dlgText = "Couldn't do that: " + coopprof::VerdictText(v, 0) + ".";
                return;
            }
            if (attach >= 0)
                DebugLog("[IMPORT] UI: CHANGE's NEW with import '" + name + "' names this player's own never-played profile " + coopui::PanelNum((long long)fileRows[(size_t)attach].num)
                         + " - ATTACH, not nameTaken: the HOST press asks the world server for the import on it");
        }
        PanelImpOpen(name);
        return;
    }
    if (g_profDlg == coopui::kProfDlgImport) { PanelImpConfirm(); return; }   /* T-1096 part 3: IMPORT */
    if (g_profDlg == 2 && g_profMode == 1)   /* T-201 PP6' (owner 178a): DELETE from HOST GAME's CHANGE - the world is not running; this game edits its file */
    {
        const StoreProfRow* r = PanelProfPicked();
        g_profDlg = 0;
        if (r == 0 || !PanelProfOfflineEditable()) return;
        const unsigned num = r->num;
        const std::string pname = r->name;   /* the PROFILES line names it */
        const coopworld::WorldRow* w = PanelPickedRow();
        std::string say;
        int box = 0;
        const int v = StoreProfileDeleteOffline(g_hostProfWorld, w != 0 ? w->name : g_hostProfWorld, num, pname, &say, &box);
        DebugLog("[UI] Delete confirmed on PROFILES (CHANGE) for profile " + coopui::PanelNum((long long)num) + " - " + coopprof::VerdictName(v)
                 + (box != 0 ? std::string(" - the CAN'T DELETE box; its OK returns to HOST GAME") : std::string()));
        if (box != 0)   /* T-220 (owner 180): the world's file could not be edited (its helper runs in another process, or the write failed) */
        {
            ::InterlockedExchange(&g_panelWanted, 0);   /* the box shows once the panel is down (ui3b) */
            UiRaiseNoticeTitled(coopui::kProfDeleteFailText, coopui::kProfDeleteFailTitle);
            g_pressBoxReturn = 1;
            return;
        }
        if (v == coopprof::kOk && g_hostProfNum == num) g_hostProfNum = 0;
        if (v == coopprof::kOk && g_profSel == num) g_profSel = 0;
        PanelProfSelectLoad();
        g_profSay = say;
        return;
    }
    if (g_profDlg == 1 && g_profMode == 1)   /* T-201 PP6': NEW PROFILE from HOST GAME's CHANGE - the world is not running, it is made at the press */
    {
        const std::string name = coopcfg::CfgTrim(g_fNewWorld);
        DebugLog("[UI] Create pressed on PROFILES (CHANGE) for '" + name + "' - HOST GAME, made at the HOST press");
        std::string why;
        if (!coopworld::DisplayNameOk(name, &why)) { g_dlgText = why; return; }
        {
            std::string text;
            PanelReadProfilesFile(g_hostProfWorld, &text);
            if (coopprof::PlayerNameTaken(coopprof::ActiveRowsOfFile(text), name))   /* T-368: anyone's profile in that world, as the world's NewDecide compares */
            { g_dlgText = "Couldn't do that: " + coopprof::VerdictText(coopprof::kRefusedNameTaken, 0) + "."; return; }   /* the world's own refusal words */
        }
        g_profDlg = 0;
        g_hostProfNum = 0;
        g_hostProfNew = name;
        g_hostProfImport.clear();   /* T-1096 part 3: CREATE - a new character */
        g_profMode = 0;
        g_panelScreen = 1;
        return;
    }
    if (g_profDlg == 1)
    {
        const std::string name = coopcfg::CfgTrim(g_fNewWorld);
        DebugLog("[UI] prof3: Create pressed for a new profile named '" + name + "'");
        std::string why;
        if (!coopworld::DisplayNameOk(name, &why)) { g_dlgText = why; return; }   /* the dialog stays open and says why */
        g_profDlg = 0;
        if (!StoreProfileRequest(kProfReqNew, 0, name)) { g_profSay = "You're no longer connected to this world."; return; }   /* words1b: host-neutral; T-201 N1b (owner 165) */
        ::InterlockedIncrement64(&g_profNewAsked);
        g_profBusy = 1;
        g_profSay = "Creating '" + name + "'...";
        return;
    }
    if (g_profDlg == 2)
    {
        const StoreProfRow* r = PanelProfPicked();
        g_profDlg = 0;
        DebugLog("[UI] prof3: DELETE confirmed" + (r ? " - profile " + coopui::PanelNum((long long)r->num) + " '" + r->name + "'" : std::string(" with no row picked")));
        if (r == 0) return;
        if (!StoreProfileRequest(kProfReqDelete, r->num, std::string())) { g_profSay = "You're no longer connected to this world."; return; }   /* words1b: host-neutral; T-201 N1b (owner 165) */
        ::InterlockedIncrement64(&g_profDeleteConfirmed);
        g_profBusy = 1;
        g_profSay = "Deleting '" + r->name + "'...";
    }
}

/* MODULE STATE -> WIDGETS.  Runs on a build and on an action frame, never per tick. */
/* ui5 (panel-mockups.md) - THE SCREEN'S OWN SIZE.  The window and its backdrop are as tall as the screen showing
   (coopui::PanelScreenRect: its rows, the ui3 margin, the measured frame), centred again; the widgets the screens share -
   the status area, BACK, the action button, the dialog's rows - move to that screen's rows.  Widget::setCoord(const
   IntCoord&) is VIRTUAL in MyGUI_Widget.h, so it is a call through the vtable and adds no import (the build's gate checks).
   Runs on every push, acts only when the layout, HOSTING's address row or (ui5c) the text area's height changed (ui7: its
   MEASURED height in half-rows, re-read on every push - a size MyGUI only settled a pass later is corrected on the next push):
   the status area / a dialog's text is as tall as its text (no dead space above the bottom row), so the window, the
   bottom row - BACK, the action, CHOOSE PROFILE, PLAY - and a name dialog's name row follow it.  ui5d: HOSTING's router
   help and PLAYERS areas are as tall as their texts too (coopui::PanelLive), and it acts when either's height changes
   (a player joining or leaving changes the list).  TITLE PUMP ONLY. */
static coopui::PanelGeom g_layGeom;   /* rowH 0 = no panel built yet */
static coopui::PanelListSkin g_layListSkin;   /* the lists' frame and row height, measured at each build (UiListSkinRead) */
static int g_layParentH = 0, g_layChromeH = coopui::kWindowCXChromeH, g_layShown = -1, g_layAddrShown = -1, g_layTextShown = -1;
static int g_layPlayersShown = -1;   /* ui5d: HOSTING's PLAYERS half-rows last laid out */
static int g_layNetShown = -1;                            /* T-510: HOSTING's INTERNET ADDRESS row half-rows last laid out */
static int g_laySteamShown = -1;   /* HOSTING's STEAM row half-rows last laid out */
static int g_layTailShown = -1;    /* RESET WORLD?'s last paragraph half-rows last laid out */
static int g_layCarryShown = -2, g_layCreatorShown = -2, g_layImpNoteShown = -2;   /* T-1383: the picker's sentence, creator rows and note last laid out */
static int g_layKeepShown = -1;    /* HOST GAME's keep-running note half-rows last laid out */
static void PanelPlace(MyGUI::Gui* gui, const std::string& name, int l, int t, int w, int h)
{
    MyGUI::Widget* x = UiFind(gui, name);
    if (x != 0) x->setCoord(MyGUI::IntCoord(l, t, w > 1 ? w : 1, h > 1 ? h : 1));
}
/* ui7 (T496 at 1280x720 / T497 at 1920x1080: the 18 px-a-line estimate left two blank lines at one size and none at the
   other - Kenshi's font scales with the window) - THE TEXT'S MEASURED SIZE.  MyGUI lays the words out itself:
   EditBox::getTextSize() (MyGUI_EditBox.h:233, virtual - a vtable call, no import) is the wrapped text's size at the edit
   box's real width, and the text sub-widget's getFontHeight() (MyGUI_ISubWidgetText.h:142, virtual) its line height
   (MyGUI's TextView advances one font height a line - Inferred: the MyGUI 3.2.3 source is not in this repo).  The one
   import is SkinItem::getSubWidgetText (MyGUI_SkinItem.h:26), checked by name by the build's gate.  WHEN IT IS VALID:
   EditText recomputes its layout inside getTextSize when the caption or width changed (Inferred, same source), so it is
   read straight after setCaption / setCoord; every caller re-reads it on its next pass and re-lays out only when it
   changed (the panel on every push, a box on the two title ticks after its build), so a size MyGUI settled only a pass later
   is corrected then - never in a loop (the width never depends on the height).  `insetH` = the edit box's height minus
   its text client's (the skin's own margins).  false = MyGUI reported 0: the caller uses the old estimate, counted in
   g_uiTextMeasureFallback. */
struct UiTextMeasure { int lineH, textH, textW, insetH; };
static bool UiMeasureText(MyGUI::EditBox* e, UiTextMeasure* m)
{
    m->lineH = m->textH = m->textW = m->insetH = 0;
    if (e == 0) { ::InterlockedIncrement64(&g_uiTextMeasureFallback); return false; }
    MyGUI::Widget* cw = e->getClientWidget();
    MyGUI::ISubWidgetText* st = (cw != 0 && cw != e) ? cw->getSubWidgetText() : 0;
    if (st == 0) st = e->getSubWidgetText();
    const MyGUI::IntSize sz = e->getTextSize();
    m->textH = sz.height;
    m->textW = sz.width;
    m->lineH = (st != 0) ? st->getFontHeight() : 0;
    if (cw != 0 && cw != e) { m->insetH = e->getHeight() - cw->getHeight(); if (m->insetH < 0) m->insetH = 0; }
    if (m->textH <= 0 || m->lineH <= 0) { ::InterlockedIncrement64(&g_uiTextMeasureFallback); return false; }
    return true;
}
/* T-1631 - THE GAME FONT'S LINE HEIGHT on an edit box of the panel: its text sub-widget's getFontHeight (the reading UiMeasureText
   makes, with no text needed).  0 = MyGUI reported none (the caller falls back and counts it). */
static int UiFontLineH(MyGUI::EditBox* e)
{
    if (e == 0) return 0;
    MyGUI::Widget* cw = e->getClientWidget();
    MyGUI::ISubWidgetText* st = (cw != 0 && cw != e) ? cw->getSubWidgetText() : 0;
    if (st == 0) st = e->getSubWidgetText();
    const int h = (st != 0) ? st->getFontHeight() : 0;
    return h > 0 ? h : 0;
}
/* Kenshi's own text-box skin (Kenshi_TextboxStandardText) draws near-black words, for its tan boxes; on a window's dark background they
   cannot be read.  A line of that skin that sits on the background takes this light colour, the message boxes' own
   (Kenshi_MessageBox.layout TextColour). */
static void UiTextOnDark(MyGUI::TextBox* t) { if (t != 0) t->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f)); }
/* THE LISTS' FRAME AND ROW HEIGHT, measured on the list `ml` just made: a hidden column of its skin (Kenshi_MultiSubListBox, the skin
   Kenshi_MultiListBox names) answers ListBox::getOptimalHeight - its frame with no item, one row more with one - and the list's own
   frame is its height less its client area's (the column heads and the borders).  rowPx 0 = MyGUI answered nothing usable: the
   lists take their half-rows (coopui::PanelListFitHalves), counted in g_uiTextMeasureFallback. */
static coopui::PanelListSkin UiListSkinRead(MyGUI::MultiListBox* ml, MyGUI::Widget* probe)
{
    coopui::PanelListSkin k;
    MyGUI::ListBox* lb = probe != 0 ? probe->castType<MyGUI::ListBox>(false) : 0;
    MyGUI::Widget* mc = ml != 0 ? ml->getClientWidget() : 0;
    if (probe != 0) probe->setVisible(false);
    if (lb != 0 && mc != 0 && mc != ml)
    {
        const int none = lb->getOptimalHeight();
        lb->addItem(MyGUI::UString("X"));
        const int row = lb->getOptimalHeight() - none, frame = none + ml->getHeight() - mc->getHeight();
        if (row > 0 && none >= 0 && frame >= none) { k.rowPx = row; k.framePx = frame; }
    }
    if (k.rowPx <= 0) ::InterlockedIncrement64(&g_uiTextMeasureFallback);
    return k;
}
/* ui7: one `[UI] measured <area> ...` line per `key` (the panel: per build of each screen; a box: per build and per changed
   size) - so every run records Kenshi's real line height and text height at its window size.  Slots: 0 status, 1 dialog,
   2 router help, 3 PLAYERS, 4 error box, 5 identity box, 6 RESET WORLD?'s last paragraph. */
static long long g_uiMeasureLogKey[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };   /* 7: HOST GAME's keep-running note */
static void UiMeasureLog(int slot, const char* area, long long key, const UiTextMeasure& m)
{
    if (slot < 0 || slot > 7 || g_uiMeasureLogKey[slot] == key) return;
    g_uiMeasureLogKey[slot] = key;
    DebugLog(std::string("[UI] measured ") + area + " lineH=" + coopui::PanelNum((long long)m.lineH)
             + " textH=" + coopui::PanelNum((long long)m.textH) + " textW=" + coopui::PanelNum((long long)m.textW)
             + " inset=" + coopui::PanelNum((long long)m.insetH)
             + " fallbacks=" + coopui::PanelNum((long long)g_uiTextMeasureFallback));
}
/* ui5d: one text area's live height in half-rows - the rule below, shared by the status / dialog text and HOSTING's
   router help and PLAYERS areas.  No text, no rows.  ui7: the MEASURED height of the text in `widget` (set just before
   PanelLayout runs) plus its skin inset, through coopui::PanelTextHalvesPx (text + kPanelTextSparePx, whole half-rows);
   the ui5b line estimate (coopui::NoticeLinesFor at kPanelTextCharW, kPanelTextLinePx a line) only when MyGUI reports 0. */
static int PanelTextAreaHalves(MyGUI::Gui* gui, const std::string& widget, int slot, const char* area, int lay,
                               const std::string& text, int innerW, int rowH)
{
    if (text.empty()) return 0;
    UiTextMeasure m;
    if (UiMeasureText(UiEdit(gui, widget), &m))
    {
        if (slot != 0 || g_uiStatusCaptionStale == 0)   /* ui7 fold (review-ui7 #3) */
            UiMeasureLog(slot, area, ((long long)g_panelBuilt << 8) | (long long)(lay & 0xFF), m);
        return coopui::PanelTextHalvesPx(m.textH + m.insetH, rowH);
    }
    return coopui::PanelTextHalves(coopui::NoticeLinesFor(text, innerW / coopui::kPanelTextCharW), rowH);   /* the fallback */
}
/* ui5c (user 2026-09-27: every screen sized to its content, no dead space) - THE TEXT AREA'S LIVE HEIGHT in half-rows: ui7's
   measured text height plus kPanelTextSparePx, rounded up to whole half-rows at this rowH (PanelTextAreaHalves), and
   none for no text.  -1 = this layout has no text area.  The status text is the one PanelPushStatus last set; a
   dialog's is g_dlgText, which PanelPush sets just before it runs PanelLayout. */
static int PanelLiveTextHalves(MyGUI::Gui* gui, int lay, int innerW, int rowH)
{
    if (coopui::PanelSlotBand(lay, coopui::kSlotStatus, 2).h > 0)
        return PanelTextAreaHalves(gui, NM().status, 0, "status", lay, g_panelStatusCaption, innerW, rowH);
    if (coopui::PanelSlotBand(lay, coopui::kSlotDlgText, 2).h > 0)
        return PanelTextAreaHalves(gui, NM().dlgText, 1, "dialog", lay, g_dlgText, innerW, rowH);
    return -1;
}
/* T-1631 rule 3 - THE LABEL COLUMN: as wide as the screen's longest label (its DRAWN width - TextBox::getTextSize, virtual, as the
   world buttons' fit line reads) plus one gap (coopui::PanelLabelColOf).  A label MyGUI reports no size for is estimated from its
   caption at two thirds of a line a letter. */
static int g_layLabelColShown = -1, g_layListShown = -2, g_layListPxShown = -2;   /* the label column and the list's half-rows / pixels last laid out */
static int UiLabelDrawnW(MyGUI::Gui* gui, const std::string& name, int lineH)
{
    MyGUI::Widget* w = UiFind(gui, name);
    MyGUI::TextBox* t = (w != 0) ? w->castType<MyGUI::TextBox>(false) : 0;
    if (t == 0) return 0;
    const int px = t->getTextSize().width;
    if (px > 0) return px;
    int chars = 0;
    for (const char* c = t->getCaption().asUTF8_c_str(); c != 0 && *c != 0; ++c) ++chars;
    return chars * lineH * 2 / 3;
}
static int PanelLabelColNow(MyGUI::Gui* gui, int lay, int W, int rowH, int lineH, int addr)
{
    const UiNames& n = NM();
    const std::string* labs[4] = { 0, 0, 0, 0 };
    int k = 0;
    if (lay == coopui::kLayHost || lay == coopui::kLayHostHint)
    { labs[k++] = &n.nameLabel; labs[k++] = &n.hostPwLabel; labs[k++] = &n.portLabel; labs[k++] = &n.hostProfLabel; }
    else if (lay == coopui::kLayJoin || lay == coopui::kLayJoinHint)
    { labs[k++] = &n.nameLabel; labs[k++] = &n.joinLabel; labs[k++] = &n.joinPortLabel; }
    else if (coopui::PanelLayIsHosting(lay) != 0)
    {
        labs[k++] = &n.steamLabel; labs[k++] = &n.netAddrLabel;
        if (addr != 0) labs[k++] = &n.homeAddrLabel;   /* with no address found its sentence takes the whole row and the label hides */
        if (lay == coopui::kLayHostingVpn) labs[k++] = &n.vpnAddrLabel;
    }
    else if (lay == coopui::kLayNewWorld || lay == coopui::kLayPassword) labs[k++] = &n.dlgNameLabel;
    else if (lay == coopui::kLayNewProfile || lay == coopui::kLayNewProfileHint) { labs[k++] = &n.dlgNameLabel; labs[k++] = &n.startLabel; }
    int longest = 0;
    for (int i = 0; i < k; ++i) { const int px = UiLabelDrawnW(gui, *labs[i], lineH); if (px > longest) longest = px; }
    return coopui::PanelLabelColOf(longest, rowH, W);
}
/* The layout the panel shows now (PanelLayout's, and the caption's width - PanelPush). */
static int PanelLayNow()
{
    return coopui::PanelLayoutOf((int)g_panelScreen, PanelDlgSub(),
                                 g_panelScreen == 7 ? (g_startHintShown.empty() ? 0 : 1) : (g_panelNameHintShown.empty() ? 0 : 1),   /* NEW PROFILE's hint line */
                                 g_hostVpnKind != coopui::kGameVpnNone ? 1 : 0, g_optInWorld);   /* the VPN row; GAME OPTIONS in a world */
}
static void PanelLayout(MyGUI::Gui* gui)
{
    const coopui::PanelGeom& g = g_layGeom;
    if (g.rowH <= 0) return;
    const int lay  = PanelLayNow();   /* ui5b; T-631: the VPN row; GAME OPTIONS in a world; T-1096 part 3: NEW PROFILE's hint line */
    const int addr = g_hostHomeAddr.empty() ? 0 : 1;
    const int W = coopui::PanelLayoutInnerWIn(g, lay);   /* T-1631 rule 2: this screen's own width (its widest row's) */
    const int rowH = g.rowH, gap = coopui::PanelGapOf(rowH);
    coopui::PanelLive live(PanelLiveTextHalves(gui, lay, W, g.rowH));   /* ui5c: -1 = no text area on this screen */
    if (lay == coopui::kLayResetWorld)   /* RESET WORLD?'s last paragraph, under its tick box: as tall as its text too */
        live.tail = PanelTextAreaHalves(gui, NM().resetTail, 6, "dialog tail", lay, g_dlgTail, W, g.rowH);
    if (lay == coopui::kLaySpImport)   /* T-1383: the picker's sentence, and the creator's two rows and note only while shown */
    {
        live.carry = PanelTextAreaHalves(gui, NM().impCarry, 6, "import sentence", lay, g_impCarryShown, W, g.rowH);
        live.creator = g_impNoteShown.empty() ? 0 : -1;
        live.note = g_impNoteShown.empty() ? 0 : PanelTextAreaHalves(gui, NM().impNote, 6, "import note", lay, g_impNoteShown, W, g.rowH);
    }
    if (lay == coopui::kLayHost || lay == coopui::kLayHostHint)   /* HOST GAME's keep-running note (ticked: and its warning) - as tall as its text */
        live.keep = PanelTextAreaHalves(gui, NM().keepNote, 7, "keep note", lay, g_keepNoteShown, W - g.rowH - coopui::PanelGapOf(g.rowH), g.rowH);
    if (coopui::PanelLayIsHosting(lay) != 0)
    {
        /* ui5d: the PLAYERS area as tall as its text (ui7: measured); -1 (the list's value) until it is pushed */
        live.players = (g_hostingPlayersShown.empty() || g_hostingPlayersShown == "\x01") ? -1
                     : PanelTextAreaHalves(gui, NM().playersBox, 3, "players", lay, g_hostingPlayersShown, W, g.rowH);
        live.net = coopui::PanelNetAddrHalves(PanelNetAddrShownText());   /* T-510 */
        live.steam = coopui::PanelSteamRowHalves(SteamInviteReady());   /* one row while Steam runs, two while its line shows */
    }
    /* T-1631: on a screen too short for the window (1280x720 with HOST GAME's text up), the list gives up rows and scrolls, so no
       button is ever cut; the text areas keep their heights. */
    /* The list is a whole number of its own rows (coopui::PanelListFitPx); half-rows only when its skin could not be measured. */
    live.listPx = coopui::PanelListFitPx(lay, rowH, live, coopui::PanelMaxInnerH(g, g_layChromeH), g_layListSkin);
    if (live.listPx < 0) live.list = coopui::PanelListFitHalves(lay, rowH, live, coopui::PanelMaxInnerH(g, g_layChromeH));
    const int labelCol = PanelLabelColNow(gui, lay, W, rowH, g.lineH, addr);
    if (coopui::PanelLayIsHosting(lay) != 0) g_hostingLabelCol = labelCol;
    const int txt = live.text;
    if (lay == g_layShown && addr == g_layAddrShown && txt == g_layTextShown
        && live.players == g_layPlayersShown && live.net == g_layNetShown && live.steam == g_laySteamShown
        && live.tail == g_layTailShown && live.keep == g_layKeepShown
        && live.carry == g_layCarryShown && live.creator == g_layCreatorShown && live.note == g_layImpNoteShown
        && live.list == g_layListShown && live.listPx == g_layListPxShown && labelCol == g_layLabelColShown) return;
    const UiNames& n = NM();
    const coopui::PanelRect r = coopui::PanelScreenRect(g, g_layParentH, lay, g_layChromeH, live);
    PanelPlace(gui, n.backdrop, r.left, r.top, r.w, r.h);
    PanelPlace(gui, n.panel,    r.left, r.top, r.w, r.h);
    PanelPlace(gui, std::string("CoopPanelInner"), g.padX, g.padY, W, coopui::PanelLayoutInnerH(lay, rowH, live));
    const int btnW = coopui::PanelBottomBtnW(W);
    const coopui::PanelBand bb = coopui::PanelSlotBand(lay, coopui::kSlotButtons, rowH, live);
    const coopui::PanelBand sb = coopui::PanelSlotBand(lay, coopui::kSlotStatus, rowH, live);
    const coopui::PanelBand tb = coopui::PanelSlotBand(lay, coopui::kSlotDlgText, rowH, live);
    const coopui::PanelPairRect nr = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(lay, coopui::kSlotDlgName, rowH, live), 0, 0);
    PanelPlace(gui, n.status,       0,         sb.top, W,         sb.h);
    PanelPlace(gui, n.closeBtn,     0,         bb.top, btnW,      bb.h);   /* BACK bottom-left */
    PanelPlace(gui, n.goBtn,        W - btnW,  bb.top, btnW,      bb.h);   /* HOST / JOIN bottom-right */
    PanelPlace(gui, n.dlgText,      0,         tb.top, W,         tb.h);
    PanelPlace(gui, n.dlgNameLabel, nr.labelX, nr.top, nr.labelW, nr.h);
    PanelPlace(gui, n.dlgNameEdit,  nr.boxX,   nr.top, nr.boxW,   nr.h);
    /* CANCEL bottom-left, the action (CREATE / RENAME / DELETE ...) bottom-right, on every dialog (the tight-menus page: RENAME WORLD and
       PASSWORD REQUIRED take NEW WORLD's layout) */
    PanelPlace(gui, n.dlgCancel,    0,         bb.top, btnW,      bb.h);
    PanelPlace(gui, n.dlgOk,        W - btnW,  bb.top, btnW,      bb.h);
    {   /* RESET WORLD?: the keep-buildings tick box square at the left of its row, its label after it, the last paragraph under them */
        const coopui::PanelBand kb = coopui::PanelSlotBand(lay, coopui::kSlotDlgTick, rowH, live);
        const coopui::PanelBand lb = coopui::PanelSlotBand(lay, coopui::kSlotDlgTail, rowH, live);
        PanelPlace(gui, n.resetKeepTick,  0,          kb.top, kb.h,           kb.h);
        PanelPlace(gui, n.resetKeepLabel, kb.h + gap, kb.top, W - kb.h - gap, kb.h);
        PanelPlace(gui, n.resetTail,      0,          lb.top, W,              lb.h);
        const coopui::PanelBand k2 = coopui::PanelSlotBand(lay, coopui::kSlotDlgTick2, rowH, live);   /* T-1383: the two under it */
        const coopui::PanelBand k3 = coopui::PanelSlotBand(lay, coopui::kSlotDlgTick3, rowH, live);
        PanelPlace(gui, n.resetDeadTick,  0,          k2.top, k2.h,           k2.h);
        PanelPlace(gui, n.resetDeadLabel, k2.h + gap, k2.top, W - k2.h - gap, k2.h);
        PanelPlace(gui, n.resetRelTick,   0,          k3.top, k3.h,           k3.h);
        PanelPlace(gui, n.resetRelLabel,  k3.h + gap, k3.top, W - k3.h - gap, k3.h);
    }
    PanelPlace(gui, n.pwEdit,       nr.boxX,   nr.top, nr.boxW,   nr.h);   /* T-290: PASSWORD REQUIRED's box on the name row */
    PanelPlace(gui, n.pwCancelBtn,  0,         bb.top, btnW,      bb.h);   /* ...its CANCEL bottom-left */
    PanelPlace(gui, n.pwJoinBtn,    W - btnW,  bb.top, btnW,      bb.h);   /* ...its JOIN bottom-right */
    if (lay == coopui::kLayNewProfile || lay == coopui::kLayNewProfileHint)
    {   /* T-1096 part 3: START WITH - its label in PROFILE NAME's label column, level with < value > across PROFILE NAME's box width
           (GAME OPTIONS' step width); the hint line under it at the window's width */
        const coopui::PanelPairRect sr = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(lay, coopui::kSlotStartRow, rowH, live), 0, 0);
        const int stepW = (W * 8) / 100;
        PanelPlace(gui, n.startLabel, sr.labelX,                 sr.top, sr.labelW,                   sr.h);
        PanelPlace(gui, n.startDec,   sr.boxX,                   sr.top, stepW,                       sr.h);
        PanelPlace(gui, n.startVal,   sr.boxX + stepW + gap,     sr.top, sr.boxW - 2 * (stepW + gap), sr.h);
        PanelPlace(gui, n.startInc,   sr.boxX + sr.boxW - stepW, sr.top, stepW,                       sr.h);
        const coopui::PanelBand hb = coopui::PanelSlotBand(lay, coopui::kSlotStartHint, rowH, live);
        if (hb.h > 0) PanelPlace(gui, n.startHint, 0, hb.top, W, hb.h);
    }
    if (lay == coopui::kLaySpImport)
    {   /* T-1096 part 3: IMPORT FROM SINGLE PLAYER - the list (the line in its place over its first rows, as the worlds list), the two
           boxes side by side, the arrival line; its line and CANCEL / IMPORT are the dialog's own */
        const coopui::PanelBand lb = coopui::PanelSlotBand(lay, coopui::kSlotList, rowH, live);
        PanelPlace(gui, n.impList,    0,  lb.top,            W,      lb.h);
        PanelPlace(gui, n.impEmpty,   12, lb.top + rowH / 2, W - 24, lb.h - rowH / 2);
        const coopui::PanelBand xb = coopui::PanelSlotBand(lay, coopui::kSlotImpCarry, rowH, live);   /* T-1383: the one sentence */
        PanelPlace(gui, n.impCarry,   0,        xb.top, W,    xb.h);
        const coopui::PanelBand t1 = coopui::PanelSlotBand(lay, coopui::kSlotImpTick1, rowH, live);
        const coopui::PanelBand t2 = coopui::PanelSlotBand(lay, coopui::kSlotImpTick2, rowH, live);
        const coopui::PanelBand nb = coopui::PanelSlotBand(lay, coopui::kSlotImpNote, rowH, live);
        if (t1.h > 0) { PanelPlace(gui, n.impDeadTick, 0, t1.top, t1.h, t1.h); PanelPlace(gui, n.impDeadLabel, t1.h + gap, t1.top, W - t1.h - gap, t1.h); }
        if (t2.h > 0) { PanelPlace(gui, n.impRelTick,  0, t2.top, t2.h, t2.h); PanelPlace(gui, n.impRelLabel,  t2.h + gap, t2.top, W - t2.h - gap, t2.h); }
        if (nb.h > 0) PanelPlace(gui, n.impNote, 0, nb.top, W, nb.h);
        const coopui::PanelBand ab = coopui::PanelSlotBand(lay, coopui::kSlotImpArrival, rowH, live);
        PanelPlace(gui, n.impArrival, 0, ab.top, W, ab.h);
    }
    /* ui5c: the two bottom-right buttons PanelBuild placed at the list's fixed row follow the text too. */
    if (coopui::PanelLayIsHosting(lay) != 0)  PanelPlace(gui, n.chooseBtn, W - btnW, bb.top, btnW, bb.h);   /* CHOOSE PROFILE */
    if (lay == coopui::kLayProfiles)
    {
        PanelPlace(gui, n.profPlay,  W - btnW, bb.top, btnW, bb.h);   /* PLAY */
        /* T-1631: the list and NEW PROFILE / DELETE PROFILE at the live bands too (the list shrinks on a short screen) */
        const coopui::PanelBand plb = coopui::PanelSlotBand(lay, coopui::kSlotList, rowH, live);
        const coopui::PanelBand pkb = coopui::PanelSlotBand(lay, coopui::kSlotListBtns, rowH, live);
        PanelPlace(gui, n.profList,   0,            plb.top, W,      plb.h);
        PanelPlace(gui, n.profNew,    0,            pkb.top, btnW,   pkb.h);
        PanelPlace(gui, n.profDelete, btnW + gap,   pkb.top, btnW,   pkb.h);
    }
    if (lay == coopui::kLaySaves)   /* the list (or the line in its place), DELETE under it, LOAD bottom-right; BACK and the status line are the shared ones */
    {
        const coopui::PanelBand slb = coopui::PanelSlotBand(lay, coopui::kSlotList, rowH, live);
        const coopui::PanelBand skb = coopui::PanelSlotBand(lay, coopui::kSlotListBtns, rowH, live);
        const coopui::PanelSpan sd = coopui::PanelRowBtnAt(W, gap, 3, 2);
        PanelPlace(gui, n.saveList,   0,        slb.top,      W,      slb.h);
        PanelPlace(gui, n.saveEmpty,  12,       slb.top + 40, W - 44, rowH);
        PanelPlace(gui, n.saveDelete, sd.x,     skb.top,      sd.w,   skb.h);
        PanelPlace(gui, n.saveLoad,   W - btnW, bb.top,       btnW,   bb.h);
    }
    /* ui5d: HOSTING's PLAYERS box at its live band (PanelBuild made it at the list's value).  The STEAM row: its label and INVITE
       FRIENDS one row tall at the row's top, the line between them from PanelSteamLineDy down to the row's bottom, so it wraps to
       a second line beside the label column with its first line level with both. */
    if (coopui::PanelLayIsHosting(lay) != 0)
    {
        const coopui::PanelBand pb = coopui::PanelSlotBand(lay, coopui::kSlotPlayers, rowH, live);
        PanelPlace(gui, n.playersBox, 0, pb.top, W, pb.h);
        const int invW = coopui::PanelInviteBtnW(W);
        const int lineDy = coopui::PanelSteamLineDy(rowH);
        const coopui::PanelPairRect sr = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(lay, coopui::kSlotSteamRow, rowH, live), 0, invW + gap);
        PanelPlace(gui, n.steamLabel,    sr.labelX, sr.top,          sr.labelW, rowH);
        PanelPlace(gui, n.steamLine,     sr.boxX,   sr.top + lineDy, sr.boxW,   sr.h - lineDy);
        PanelPlace(gui, n.inviteOpenBtn, W - invW,  sr.top,          invW,      rowH);
    }
    if (lay == coopui::kLayInvite)   /* INVITE FRIENDS: the list (or the line in its place), INVITE bottom-right; BACK and the status line are the shared ones */
    {
        const coopui::PanelBand il = coopui::PanelSlotBand(lay, coopui::kSlotList, rowH, live);
        PanelPlace(gui, n.inviteList,    0,        il.top,            W,      il.h);
        PanelPlace(gui, n.inviteEmpty,   12,       il.top + rowH / 2, W - 24, il.h - rowH / 2);
        PanelPlace(gui, n.inviteSendBtn, W - btnW, bb.top,            btnW,   bb.h);
    }
    /* HOSTING (panel-mockups.md section 8): with no address found the sentence takes the whole row and the label hides.
       T-510: INTERNET ADDRESS under it - its label level with its value in the same label column, SHOW then COPY at the
       right, each button the width of LOCAL ADDRESS's COPY (PanelAddrBtnW). */
    const int addrBtnW = coopui::PanelAddrBtnW(W);
    const int hostingLay = coopui::PanelLayIsHosting(lay) != 0 ? lay : coopui::kLayHosting;   /* HOSTING's layout: the VPN row's while it shows */
    const coopui::PanelPairRect ar = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(hostingLay, coopui::kSlotHomeAddr, rowH, live),
                                                             0, addrBtnW + gap);   /* under PLAYERS: it follows PLAYERS' live height */
    PanelPlace(gui, n.homeAddrLabel, ar.labelX, ar.top, ar.labelW, ar.h);
    PanelPlace(gui, n.homeAddr, addr != 0 ? ar.boxX : 0, ar.top, addr != 0 ? ar.boxW : ar.boxX + ar.boxW, ar.h);
    PanelPlace(gui, n.copyBtn, W - addrBtnW, ar.top, addrBtnW, ar.h);
    {
        const coopui::PanelPairRect nr2 = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(hostingLay, coopui::kSlotNetAddr, rowH, live),
                                                                  0, 2 * (addrBtnW + gap));
        PanelPlace(gui, n.netAddrLabel, nr2.labelX,                  nr2.top, nr2.labelW, nr2.h);
        PanelPlace(gui, n.netAddr,      nr2.boxX,                    nr2.top, nr2.boxW,   nr2.h);
        PanelPlace(gui, n.netShowBtn,   W - 2 * addrBtnW - gap,      nr2.top, addrBtnW,   nr2.h);
        PanelPlace(gui, n.netCopyBtn,   W - addrBtnW,                nr2.top, addrBtnW,   nr2.h);
    }
    MyGUI::Widget* al = UiFind(gui, n.homeAddrLabel);
    if (al != 0) al->setVisible(addr != 0);
    /* T-631 (owner 570): RADMIN / HAMACHI ADDRESS between LOCAL ADDRESS and INTERNET ADDRESS, only while that VPN was found -
       LOCAL ADDRESS's row exactly: the label in the label column, the value after it, COPY at the right at the address
       buttons' width (PanelAddrBtnW). */
    {
        const int vpnOn = (hostingLay == coopui::kLayHostingVpn) ? 1 : 0;
        if (vpnOn != 0)
        {
            const coopui::PanelPairRect vr = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(hostingLay, coopui::kSlotVpnAddr, rowH, live),
                                                                     0, addrBtnW + gap);
            PanelPlace(gui, n.vpnAddrLabel, vr.labelX,    vr.top, vr.labelW, vr.h);
            PanelPlace(gui, n.vpnAddr,      vr.boxX,      vr.top, vr.boxW,   vr.h);
            PanelPlace(gui, n.vpnCopyBtn,   W - addrBtnW, vr.top, addrBtnW,  vr.h);
        }
        const std::string* const vn[] = { &n.vpnAddrLabel, &n.vpnAddr, &n.vpnCopyBtn };
        for (size_t vi = 0; vi < sizeof(vn) / sizeof(vn[0]); ++vi)
        {
            MyGUI::Widget* vw = UiFind(gui, *vn[vi]);
            if (vw != 0) vw->setVisible(vpnOn != 0);
        }
    }
    /* T-201 N1b (owner 166): MULTIPLAYER - HOST GAME, JOIN GAME and BACK, a full row each. */
    if (lay == coopui::kLayLanding)
    {
        const coopui::PanelBand lhb = coopui::PanelSlotBand(lay, coopui::kSlotHostBtn, rowH, live);
        const coopui::PanelBand ljb = coopui::PanelSlotBand(lay, coopui::kSlotJoinBtn, rowH, live);
        const coopui::PanelBand lbb = coopui::PanelSlotBand(lay, coopui::kSlotButtons, rowH, live);
        PanelPlace(gui, n.modeHost,    W / 5, lhb.top, W - 2 * (W / 5), lhb.h);
        PanelPlace(gui, n.modeJoin,    W / 5, ljb.top, W - 2 * (W / 5), ljb.h);
        PanelPlace(gui, n.landBackBtn, 0,     lbb.top, btnW,            lbb.h);
    }
    /* T-201 N1b (owner 166): HOST GAME / JOIN GAME - PLAYER NAME the top row, its label level with its box (PanelLabelBoxAt, the
       one rule every label follows); the hint's row under the box only while it has a sentence (PanelNameCheck re-runs this when
       it changes), and the rows below it follow. */
    const int hostLay = (lay == coopui::kLayHost || lay == coopui::kLayHostHint) ? 1 : 0;
    const int joinLay = (lay == coopui::kLayJoin || lay == coopui::kLayJoinHint) ? 1 : 0;
    if (hostLay != 0 || joinLay != 0)
    {
        const coopui::PanelPairRect lm = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(lay, coopui::kSlotNameRow, rowH, live), 0, 0);
        const coopui::PanelBand lh = coopui::PanelSlotBand(lay, coopui::kSlotNameHint, rowH, live);
        PanelPlace(gui, n.nameLabel, lm.labelX, lm.top, lm.labelW, lm.h);
        PanelPlace(gui, n.nameEdit,  lm.boxX,   lm.top, lm.boxW,   lm.h);
        if (lh.h > 0) PanelPlace(gui, n.nameHint, lm.boxX, lh.top, lm.boxW, lh.h);
    }
    {
        MyGUI::Widget* hw = UiFind(gui, n.nameHint);
        if (hw != 0) hw->setVisible(coopui::PanelSlotBand(lay, coopui::kSlotNameHint, rowH, live).h > 0);
    }
    if (hostLay != 0)   /* T-201 N1b: PanelBuild made these at kLayHost's rows */
    {
        const coopui::PanelBand lb = coopui::PanelSlotBand(lay, coopui::kSlotList, rowH, live);
        const coopui::PanelBand kb = coopui::PanelSlotBand(lay, coopui::kSlotListBtns, rowH, live);
        const coopui::PanelPairRect pp = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(lay, coopui::kSlotPortRow, rowH, live),
                                                                 coopui::PanelPortBoxW(W), 0);
        PanelPlace(gui, n.worldList,   0,                  lb.top,      W,         lb.h);
        PanelPlace(gui, n.worldEmpty,  12,                 lb.top + 40, W - 44,    rowH);
        {   /* NEW WORLD, GAME OPTIONS, SAVES, RENAME, RESET, DELETE across the whole row (T-1505), and
               each world button's width beside its caption's drawn width (MyGUI TextBox::getTextSize, as the hover notes measure
               theirs) - log only, said once per change of what it reads */
            const std::string* const wb[6] = { &n.newWorldBtn, &n.optionsBtn, &n.savesBtn, &n.renameBtn, &n.resetBtn, &n.deleteBtn };
            for (int k = 0; k < 6; ++k)
            {
                const coopui::PanelSpan sp = coopui::PanelRowBtnAt(W, gap, 6, k);
                PanelPlace(gui, *wb[k], sp.x, kb.top, sp.w, kb.h);
            }
            std::string fit = "[UI] world buttons fit: W=" + coopui::PanelNum((long long)W);
            for (int k = 0; k < 6; ++k)
            {
                MyGUI::Button* fb = UiBtn(gui, *wb[k]);
                if (fb == 0) { fit += " " + *wb[k] + "=missing"; continue; }
                fit += " " + std::string(fb->getCaption().asUTF8_c_str()) + "=" + coopui::PanelNum((long long)fb->getWidth()) + "/"
                     + coopui::PanelNum((long long)fb->getTextSize().width);
            }
            static std::string s_fitSaid;
            if (fit != s_fitSaid) { s_fitSaid = fit; DebugLog(fit); }
        }
        PanelPlace(gui, n.portLabel,   pp.labelX,          pp.top,      pp.labelW, pp.h);
        PanelPlace(gui, n.portEdit,    pp.boxX,            pp.top,      pp.boxW,   pp.h);
        const int profSideW = coopui::PanelSideBtnW(W);   /* T-201 PP6' (owner 141): PROFILE   <name>   [ CHANGE ] */
        const coopui::PanelPairRect pr = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(lay, coopui::kSlotProfRow, rowH, live), 0, profSideW + gap);
        PanelPlace(gui, n.hostProfLabel,     pr.labelX,     pr.top, pr.labelW,  pr.h);
        PanelPlace(gui, n.hostProfValue,     pr.boxX,       pr.top, pr.boxW,    pr.h);
        PanelPlace(gui, n.hostProfChangeBtn, W - profSideW, pr.top, profSideW,  pr.h);
        /* T-290: PASSWORD   [box]   [ SHOW ] above PORT, SHOW / HIDE in CHANGE's column */
        const coopui::PanelPairRect hpw = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(lay, coopui::kSlotPwRow, rowH, live), 0, profSideW + gap);
        PanelPlace(gui, n.hostPwLabel,   hpw.labelX,    hpw.top,  hpw.labelW,   hpw.h);
        PanelPlace(gui, n.hostPwEdit,    hpw.boxX,      hpw.top,  hpw.boxW,     hpw.h);
        PanelPlace(gui, n.hostPwShowBtn, W - profSideW, hpw.top,  profSideW,    hpw.h);
        /* the keep-running tick box square at the left of its row and its label after it (RESET WORLD?'s look), the note under the label */
        const coopui::PanelBand ktb = coopui::PanelSlotBand(lay, coopui::kSlotKeepTick, rowH, live);
        const coopui::PanelBand knb = coopui::PanelSlotBand(lay, coopui::kSlotKeepNote, rowH, live);
        PanelPlace(gui, n.keepTick,  0,           ktb.top, ktb.h,           ktb.h);
        PanelPlace(gui, n.keepLabel, ktb.h + gap, ktb.top, W - ktb.h - gap, ktb.h);
        PanelPlace(gui, n.keepNote,  ktb.h + gap, knb.top, W - ktb.h - gap, knb.h);
    }
    if (joinLay != 0)   /* T-201 N1b: PanelBuild made these at kLayJoin's rows */
    {
        const int sideW = coopui::PanelSideBtnW(W);
        /* the friends list (or its line) under PLAYER NAME, REFRESH under it at the right at the bottom buttons' width, JOIN BY ADDRESS */
        const coopui::PanelBand fl = coopui::PanelSlotBand(lay, coopui::kSlotList, rowH, live);
        const coopui::PanelBand fk = coopui::PanelSlotBand(lay, coopui::kSlotListBtns, rowH, live);
        const coopui::PanelBand fa = coopui::PanelSlotBand(lay, coopui::kSlotJoinByAddr, rowH, live);
        PanelPlace(gui, n.friendList,       0,        fl.top, W,    fl.h);
        /* the line in the list's place: where its rows would be (under the heads' half-row, at the rows' inset), in the rest of
           the list's band, so the panel is the same height with rows or with the line */
        PanelPlace(gui, n.friendEmpty,      12,       fl.top + rowH / 2, W - 24, fl.h - rowH / 2);
        PanelPlace(gui, n.friendRefreshBtn, W - btnW, fk.top, btnW, fk.h);
        PanelPlace(gui, n.joinByAddrLabel,  0,        fa.top, W,    fa.h);
        const coopui::PanelPairRect jr = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(lay, coopui::kSlotAddrRow, rowH, live), 0, sideW + gap);
        PanelPlace(gui, n.joinLabel, jr.labelX, jr.top, jr.labelW, jr.h);
        PanelPlace(gui, n.joinEdit,  jr.boxX,   jr.top, jr.boxW,   jr.h);
        PanelPlace(gui, n.pasteBtn,  W - sideW, jr.top, sideW,     jr.h);
        const coopui::PanelPairRect jp = coopui::PanelLabelBoxAt(W, labelCol, coopui::PanelSlotBand(lay, coopui::kSlotPortRow, rowH, live),
                                                                 coopui::PanelPortBoxW(W), 0);   /* T-793: PORT under ADDRESS */
        PanelPlace(gui, n.joinPortLabel, jp.labelX, jp.top, jp.labelW, jp.h);
        PanelPlace(gui, n.joinPortEdit,  jp.boxX,   jp.top, jp.boxW,   jp.h);
    }
    g_layShown = lay;
    g_layAddrShown = addr;
    g_layTextShown = txt;
    g_layPlayersShown = live.players;
    g_layNetShown = live.net;
    g_laySteamShown = live.steam;
    g_layTailShown = live.tail;
    g_layKeepShown = live.keep;
    g_layCarryShown = live.carry; g_layCreatorShown = live.creator; g_layImpNoteShown = live.note;   /* T-1383 */
    g_layListShown = live.list; g_layListPxShown = live.listPx; g_layLabelColShown = labelCol;   /* T-1631 */
}
static const coopui::PanelGeom& PanelGeomNow() { return g_layGeom; }

/* ui5d (T485: "forward UDP ports 0 and 27016") - THE GAME PORT THE HOSTING SCREEN NAMES (router help, LOCAL ADDRESS,
   COPY): the port this game hosts on while it is set up to host (the one the HOST press wrote), else the HOST GAME PORT
   box's value (g_fPort - what the player chose), else coopui::kPanelDefaultGamePort.  Never 0: ConfigHostPort() is 0 in a
   game set up for neither, and a joiner's is the friend's port (coopui::PanelHostingPort). */
static int PanelHostingGamePort()
{
    unsigned short field = 0;
    std::string why;
    if (!coopcfg::CfgPortFieldOk(g_fPort, &field, &why)) field = 0;
    return coopui::PanelHostingPort(ConfigRole() == kRoleHost ? (int)ConfigHostPort() : 0, (int)field);
}

static bool PanelHostingNow();   /* defined with the press code below */
/* T-793 (decision 960): PORT is greyed while ADDRESS holds a steam:<id> or a friend's game is picked - the Steam route dials no port. */
static void PanelJoinPortLit(MyGUI::Gui* gui)
{
    const UiNames& n = NM();
    const bool lit = g_friendSelId == 0 && g_friendJoinId == 0 && !coopcfg::CfgJoinIsSteam(g_fJoinAddr);
    MyGUI::Widget* w = UiFind(gui, n.joinPortEdit);
    if (w) w->setEnabled(lit);
    UiGreyText(w, lit);
    UiGreyText(UiFind(gui, n.joinPortLabel), lit);
}
static void PanelPush(MyGUI::Gui* gui)
{
    const UiNames& n = NM();
    MyGUI::EditBox* e;
    e = UiEdit(gui, n.portEdit);   if (e) e->setCaption(MyGUI::UString(g_fPort.c_str()));
    {   /* T-201 PP6' (owner 141): HOST GAME's PROFILE row - the name, "<name> (new)", or empty with CHANGE greyed when no world is picked */
        coopprof::HostProfileChoice hc;
        const int picked = (g_panelScreen == 1) ? PanelHostProfChoice(&hc) : 0;
        MyGUI::Widget* pw = UiFind(gui, n.hostProfValue);
        MyGUI::TextBox* pt = pw ? pw->castType<MyGUI::TextBox>(false) : 0;
        if (pt) pt->setCaption(MyGUI::UString(coopui::HostProfileValue(hc.name, hc.isNew, picked).c_str()));
        MyGUI::Button* pb = UiBtn(gui, n.hostProfChangeBtn);
        if (pb) pb->setEnabled(picked != 0 && g_pressBusy == 0 && g_loadStage == 0);
    }
    PanelJoinMovePort();
    e = UiEdit(gui, n.joinEdit);   if (e) e->setCaption(MyGUI::UString(g_fJoinAddr.c_str()));
    e = UiEdit(gui, n.joinPortEdit); if (e) e->setCaption(MyGUI::UString(g_fJoinPort.c_str()));   /* T-793 */
    PanelJoinPortLit(gui);
    e = UiEdit(gui, n.nameEdit);   if (e) e->setCaption(MyGUI::UString(g_fName.c_str()));
    /* mp3: the world and save boxes are gone from the screen (the world is picked from the list, the save folder is
       named automatically), and so are the helper's two ticks and address box (always this computer's own). */
    e = UiEdit(gui, n.dlgNameEdit); if (e) e->setCaption(MyGUI::UString(g_fNewWorld.c_str()));
    e = UiEdit(gui, n.dlgText);     if (e) e->setCaption(MyGUI::UString(g_dlgText.c_str()));
    e = UiEdit(gui, n.resetTail);   if (e) e->setCaption(MyGUI::UString(g_dlgTail.c_str()));   /* RESET WORLD?'s last paragraph */

    MyGUI::Button* b;
    b = UiBtn(gui, n.dlgOk);       if (b) b->setCaption(MyGUI::UString(g_panelScreen == 4 ? (g_worldDlg == coopui::kWorldDlgReset ? "RESET" : g_worldDlg == coopui::kWorldDlgStop ? keeprun::kStopBtn
                                                                                : g_worldDlg == coopui::kWorldDlgLoadSave ? saveui::kLoadBtn : g_worldDlg == coopui::kWorldDlgDeleteSave ? saveui::kDeleteBtn : "DELETE WORLD") : (g_panelScreen == 7 && g_profDlg == 2) ? "DELETE PROFILE" : (g_panelScreen == 3 && g_worldDlg == coopui::kWorldDlgRename) ? "RENAME" : "CREATE"));   /* ui1; T-1505 */
    /* T-290: HOST GAME's PASSWORD box - stars, or its text while SHOW is pressed (the engine's password mode, set before the text) -
       and SHOW / HIDE; PASSWORD REQUIRED's box, always stars. */
    e = UiEdit(gui, n.hostPwEdit); if (e) { e->setEditPassword(g_hostPwShown == 0); e->setCaption(MyGUI::UString(coopui::PanelPwCaption(g_fHostPw).c_str())); }
    b = UiBtn(gui, n.hostPwShowBtn); if (b) b->setCaption(MyGUI::UString(g_hostPwShown != 0 ? "HIDE" : "SHOW"));
    e = UiEdit(gui, n.pwEdit);     if (e) e->setCaption(MyGUI::UString(coopui::PanelPwCaption(g_fJoinPw).c_str()));
    g_pwJoinLitShown = -1;
    PanelPwJoinLit(gui);
    PanelPushWorlds(gui);
    PanelPushFriends(gui);    /* JOIN GAME's friends list */
    PanelPushInvite(gui);     /* INVITE FRIENDS' list */
    PanelPushProfiles(gui);   /* prof3 */
    PanelPushSaves(gui);      /* SAVES OF <WORLD> */
    PanelPushStart(gui);      /* T-1096 part 3: NEW PROFILE's START WITH row; IMPORT FROM SINGLE PLAYER */
    {
        /* mp4: the Hosting screen's address line, Copy (greyed with no address) and INTERNET ADDRESS.  ui5d: the game port
           is PanelHostingGamePort's - never 0 (T485 showed ConfigHostPort()'s 0 in a game not set up to host). */
        const int gamePort = PanelHostingGamePort();
        MyGUI::Widget* aw = UiFind(gui, n.homeAddr);
        if (aw)
        {
            MyGUI::TextBox* at = aw->castType<MyGUI::TextBox>(false);
            if (at) at->setCaption(MyGUI::UString(coopui::PanelHomeAddrLine(g_hostHomeAddr, gamePort).c_str()));
            else ::InterlockedIncrement64(&g_panelCastNull);
        }
        b = UiBtn(gui, n.copyBtn); if (b) b->setEnabled(!g_hostHomeAddr.empty());
        PanelNetAddrPush(gui);   /* T-510 */
        g_hostingPlayersShown = "\x01";   /* never a real list: the next status build pushes it */
    }

    MyGUI::Widget* g;
    /* mp1: one screen at a time - 0 Multiplayer, 1 Host a game, 2 Join a game.  The world and save rows are the host's
       (a joiner follows the host's world, W3); their values still ride every save, exactly as before. */
    g = UiFind(gui, n.landGroup); if (g) g->setVisible(g_panelScreen == 0);
    g = UiFind(gui, n.hostGroup); if (g) g->setVisible(g_panelScreen == 1);
    g = UiFind(gui, n.joinGroup); if (g) g->setVisible(g_panelScreen == 2);
    g = UiFind(gui, n.nameLabel); if (g) g->setVisible(g_panelScreen == 1 || g_panelScreen == 2);   /* T-201 N1b (owner 166) */
    g = UiFind(gui, n.nameEdit);  if (g) g->setVisible(g_panelScreen == 1 || g_panelScreen == 2);   /* T-201 N1b: the hint's is PanelLayout's */
    g = UiFind(gui, n.dlgGroup);  if (g) g->setVisible(g_panelScreen == 3 || g_panelScreen == 4 || g_panelScreen == 8 || (g_panelScreen == 7 && g_profDlg != 0));   /* prof3: its two dialogs; T-290: PASSWORD REQUIRED */
    {   /* RESET WORLD?'s keep-buildings tick box, its label and its last paragraph: on that dialog only */
        const bool resetDlg = (g_panelScreen == 4 && g_worldDlg == coopui::kWorldDlgReset);
        const std::string* const resetOnly[] = { &n.resetKeepTick, &n.resetKeepLabel, &n.resetTail,
                                                  &n.resetDeadTick, &n.resetDeadLabel, &n.resetRelTick, &n.resetRelLabel };   /* T-1383 */
        for (size_t rk = 0; rk < sizeof(resetOnly) / sizeof(resetOnly[0]); ++rk) { g = UiFind(gui, *resetOnly[rk]); if (g) g->setVisible(resetDlg); }
    }
    {   /* T-290: PASSWORD REQUIRED - its own box and JOIN / CANCEL in place of the dialogs' name box and two buttons */
        const std::string* const pwOnly[] = { &n.pwEdit, &n.pwJoinBtn, &n.pwCancelBtn };
        for (size_t pk = 0; pk < sizeof(pwOnly) / sizeof(pwOnly[0]); ++pk) { g = UiFind(gui, *pwOnly[pk]); if (g) g->setVisible(g_panelScreen == 8); }
        g = UiFind(gui, n.dlgOk);     if (g) g->setVisible(g_panelScreen != 8);
        g = UiFind(gui, n.dlgCancel); if (g) g->setVisible(g_panelScreen != 8);
    }
    g = UiFind(gui, n.profGroup); if (g) g->setVisible(g_panelScreen == 7 && g_profDlg == 0);   /* prof3 */
    g = UiFind(gui, n.saveGroup); if (g) g->setVisible(g_panelScreen == coopui::kScreenSaves);
    g = UiFind(gui, n.hostingGroup); if (g) g->setVisible(g_panelScreen == 5);   /* mp4 */
    g = UiFind(gui, n.inviteGroup);  if (g) g->setVisible(g_panelScreen == 9);   /* INVITE FRIENDS */
    {   /* HOSTING's STEAM row: its line shows only while Steam is not running (PanelLayout makes the row two rows tall then); INVITE FRIENDS is greyed without Steam */
        const int ready = SteamInviteReady();
        e = UiEdit(gui, n.steamLine);   /* a wrapping text area (PanelBuild) */
        if (e) { e->setCaption(MyGUI::UString(ready != 0 ? "" : steamfriends::kSteamRowOffText)); e->setVisible(ready == 0); }
        b = UiBtn(gui, n.inviteOpenBtn);
        if (b)
        {
            const bool on = ready != 0 && PanelHostingNow();   /* greyed too once this game no longer hosts */
            b->setEnabled(on);
            /* T-1631 (owner 2156): its caption in the light text colour the PLAYERS tab uses - the skin's own is near-black on the
               dark window */
            b->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
        }
    }
    g = UiFind(gui, n.optGroup);     if (g) g->setVisible(g_panelScreen == 6);   /* mp5 */
    PanelPushOptions(gui);
    g = UiFind(gui, n.chooseBtn);    if (g) g->setVisible(g_panelScreen == 5 && StoreProfilesWaiting());   /* mp4: only while a profile pick waits (the approved HOSTING window holds BACK alone) */
    {
        /* mp3: the status area, Host / Join and Back belong to the Host and Join screens; a dialog has its own two buttons. */
        const std::string* hostOrJoin[3] = { &n.status, &n.goBtn, &n.closeBtn };
        int i;
        /* mp4: the Hosting screen keeps the status area and Back; its left button is Choose my profile, not Host. */
        for (i = 0; i < 3; ++i) { g = UiFind(gui, *hostOrJoin[i]); if (g) g->setVisible(g_panelScreen == 1 || g_panelScreen == 2 || (g_panelScreen == 5 && i != 1) || (g_panelScreen == 9 && i != 1) || (g_panelScreen == coopui::kScreenSaves && i != 1) || (g_panelScreen == 7 && g_profDlg == 0 && i != 1)); }   /* prof3: status and Leave */
        /* ui5: no title row - the window's caption names the screen (below). */
        g = UiFind(gui, n.dlgNameLabel); if (g) g->setVisible(g_panelScreen == 3 || g_panelScreen == 8 || (g_panelScreen == 7 && g_profDlg == 1));   /* T-290: PASSWORD */
        g = UiFind(gui, n.dlgNameEdit);  if (g) g->setVisible(g_panelScreen == 3 || (g_panelScreen == 7 && g_profDlg == 1));
        g = UiFind(gui, n.dlgNameLabel);   /* prof3: the name row is the profile's on screen 7 */
        MyGUI::TextBox* nl = g ? g->castType<MyGUI::TextBox>(false) : 0;
        if (nl) nl->setCaption(MyGUI::UString(g_panelScreen == 8 ? (g_pwAdmin != 0 ? "ADMIN PASSWORD" : "PASSWORD") : g_panelScreen == 7 ? "PROFILE NAME" : "WORLD NAME"));   /* T-290: PASSWORD REQUIRED's row; T-247: JOIN AS ADMIN's */
    }
    /* ui5 (panel-mockups.md): ONE title - the window's own caption names the screen; there is no repeated first row. */
    g = UiFind(gui, n.panel);
    {
        MyGUI::Window* pwin = (g != 0) ? g->castType<MyGUI::Window>(false) : 0;
        const std::string title = coopui::PanelTitleFit((g_panelScreen == 8 && g_pwAdmin != 0) ? std::string(coopmods::kModsAdminJoinTitle)   /* T-247 */
                                                        : coopui::PanelScreenTitle((int)g_panelScreen, PanelDlgSub(), g_panelMode == 0 ? 1 : 0, PanelProfTitleWorld(), g_panelScreen == coopui::kScreenSaves ? g_saveWorld : PanelOptWorldName()),
                                                        g_layGeom.rowH > 0 ? coopui::PanelScreenRect(g_layGeom, g_layParentH, PanelLayNow(), g_layChromeH).w
                                                                           : g_layGeom.maxRect.w);   /* ui5b: a long world name is cut with "..."; T-1631: at this screen's width */
        if (pwin) pwin->setCaption(MyGUI::UString(title.c_str()));
        else ::InterlockedIncrement64(&g_panelCastNull);
    }
    g_uiStatusCaptionStale = 1;   /* ui7 fold (review-ui7 #3): the status text is the previous screen's until PanelPushStatus below */
    PanelLayout(gui);   /* ui5: the window as tall as this screen, the shared widgets on its rows */

    /* U2: the one action button says what it will do in the mode that is showing.  A caption that
       promises what the build does not do is F725 R6's defect, and so is one that promises less. */
    b = UiBtn(gui, n.goBtn);
    /* T-201 N1: while a press is in progress HOST / JOIN and everything above the status are greyed and BACK reads CANCEL. */
    const bool pressBusy = (g_pressBusy != 0 || g_loadStage != 0);   /* T-201 PP6': the press carries on through the load */
    const bool joinedLive = (g_panelMode == 1 && g_panelScreen == 2 && ConfigRole() == kRoleClient && StoreWelcomedThisLink() != 0 && StoreLinkIsUp());   /* T-201 N1 fold: JOIN would drop the session */
    if (b) { b->setCaption(MyGUI::UString(g_panelMode == 0 ? "HOST" : "JOIN")); b->setEnabled(PanelGoAllowed()); }   /* mp3: Host waits for a picked world; T-201 N1b: PanelNameCheck (below) adds the name */
    b = UiBtn(gui, n.closeBtn);   if (b) { b->setCaption(MyGUI::UString(pressBusy || !g_ubHostName.empty() ? "CANCEL" : "BACK")); b->setEnabled(coopui::LoadCancelAllowed(g_loadStage) != 0); }   /* T-1584: CANCEL while HOST waits for its backup (it abandons the copy) */   /* prof3; T-201 PP6': greyed once Loading / Opening NEW GAME shows */
    g = UiFind(gui, n.hostGroup); if (g) g->setEnabled(!pressBusy);
    g = UiFind(gui, n.joinGroup); if (g) g->setEnabled(!pressBusy && !joinedLive);
    g = UiFind(gui, n.nameEdit);  if (g) g->setEnabled(!pressBusy && !joinedLive);   /* T-201 N1b: greyed with its screen's boxes */

    g_panelNameOkShown = -1;
    g_panelTryShown = -1;
    PanelNameCheck(gui);
    PanelPushStatus(gui, 1);
}

/* WIDGETS -> MODULE STATE.  `force` is set on any frame that runs an action, which is the LIVE READ AT
   THE MOMENT OF COMMITMENT that SAVE needs; otherwise this is throttled to 4 Hz, which bounds its cost
   at the title pump's ~1 kHz.  The 250 ms is a throttle on cost, not a wait for an event: the condition
   is re-asked on every tick and nothing is timed against anything. */
/* T-556: the RESURRECTION FEE box, read every tick while its tab is on screen: anything but digits (and a seventh digit)
   is taken out at once, so such a key does nothing; the row's value follows the box (an empty box stands for the amount
   the screen opened with), and the rows' greying and the fee rows' hover note follow the value. */
static void PanelOptFeeMirror(MyGUI::Gui* gui)
{
    if (g_panelScreen != 6) return;
    const int fee = coopui::OptIndexOfKey(swfee::kKeyAmount);
    if (fee < 0 || coopui::OptDefs()[fee].tab != (int)g_optTab) return;
    MyGUI::EditBox* e = UiEdit(gui, NM().optFeeEdit);
    if (e == 0) return;
    const std::string raw = UiTextOf(e, 64);
    const std::string kept = coopui::OptFeeBoxFilter(raw);
    if (kept != raw) e->setCaption(MyGUI::UString(kept.c_str()));
    if (kept == g_optFeeTyped) return;
    g_optFeeTyped = kept;
    g_optVal[fee] = coopui::OptFeeBoxValue(kept, g_optFeeOpened);
    PanelPushOptions(gui);
}
/* A new address in the IP ADDRESS box (typed or pasted) drops a picked friend: JOIN then dials the box's address.  `gui` 0 = no panel
   now (the list's selection follows g_friendSelId when the list is next filled). */
static void PanelDropFriendPick(MyGUI::Gui* gui)
{
    if (g_friendSelId == 0) return;
    g_friendSelId = 0; g_friendSelName.clear();
    MyGUI::MultiListBox* fm = gui != 0 ? UiMulti(gui, NM().friendList) : 0;
    if (fm != 0 && fm->getIndexSelected() != MyGUI::ITEM_NONE) fm->setIndexSelected(MyGUI::ITEM_NONE);
    DebugLog("[UI] JOIN GAME: the IP ADDRESS box changed - the picked friend's game is no longer picked");
}
static void PanelMirror(MyGUI::Gui* gui, int force)
{
    PanelOptFeeMirror(gui);
    if (g_panelScreen == 8)   /* T-290: PASSWORD REQUIRED's box, every tick on that screen, so its JOIN lights as the player types */
    {
        MyGUI::EditBox* pe = UiEdit(gui, NM().pwEdit);
        if (pe) g_fJoinPw = UiPlainTextOf(pe, coopui::kPanelPwFieldMax);
        PanelPwJoinLit(gui);
    }
    const DWORD now = ::GetTickCount();
    if (force == 0 && (DWORD)(now - g_panelLastMirrorMs) < kPanelMirrorMs) return;
    g_panelLastMirrorMs = now;
    const UiNames& n = NM();
    MyGUI::EditBox* e;
    e = UiEdit(gui, n.portEdit);   if (e) g_fPort         = UiTextOf(e, coopcfg::kCfgPortFieldMax);
    {   /* typing in ADDRESS drops a picked friend: JOIN then dials the typed address */
        const std::string before = g_fJoinAddr;
        e = UiEdit(gui, n.joinEdit);   if (e) g_fJoinAddr     = UiTextOf(e, coopcfg::kCfgAddrFieldMax);
        MyGUI::EditBox* pe = UiEdit(gui, n.joinPortEdit);
        if (pe) g_fJoinPort = UiTextOf(pe, coopcfg::kCfgPortFieldMax);
        /* T-793 (decision 960): "host:port" typed into ADDRESS hands its number to PORT - once the player has left ADDRESS, so a port
           half-typed is never split off under the cursor (the JOIN press reads a port still in ADDRESS the same way, PORT empty or not) */
        MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
        const bool typing = e != 0 && im != 0 && im->getKeyFocusWidget() == e;
        if (!typing && PanelJoinMovePort())
        {
            if (e) e->setCaption(MyGUI::UString(g_fJoinAddr.c_str()));
            if (pe) pe->setCaption(MyGUI::UString(g_fJoinPort.c_str()));
        }
        if (g_fJoinAddr != before) PanelDropFriendPick(gui);
        PanelJoinPortLit(gui);
    }
    e = UiEdit(gui, n.dlgNameEdit); if (e) g_fNewWorld    = UiTextOf(e, coopcfg::kCfgWorldFieldMax);   /* mp3: the New world box */
    e = UiEdit(gui, n.hostPwEdit);  if (e) g_fHostPw      = UiPlainTextOf(e, coopui::kPanelPwFieldMax);   /* T-290: in password mode getCaption is the typed text, not the stars */
    e = UiEdit(gui, n.nameEdit);   if (e) g_fName         = UiTextOf(e, coopcfg::kCfgPlayerNameFieldMax);
    PanelNameCheck(gui);
    PanelKeepCheck(gui);   /* HOST GAME's keep-running box: its note and the status line follow the box and the PASSWORD box; a stopped world's lock */
}

/* PASTE.  design-ui-panel 5.3: Ctrl+V into a MyGUI EditBox in Kenshi is Read twice over and observed
   never, so the panel does not gamble on it - this reads the Windows clipboard directly and is thirty
   lines with no MyGUI dependency.  Ctrl+V is tested separately in the session pack and its result is a
   datum either way. */
static void PanelPaste(MyGUI::Gui* gui)
{
    std::string got;
    int ok = 0;
    if (::OpenClipboard(0))
    {
        HANDLE h = ::GetClipboardData(CF_TEXT);
        if (h != 0)
        {
            const char* p = (const char*)::GlobalLock(h);
            if (p != 0)
            {
                const SIZE_T sz = ::GlobalSize(h);
                size_t len = 0;
                while (len < (size_t)sz && len < 512 && p[len] != 0) ++len;
                got.assign(p, len);
                ::GlobalUnlock(h);
                ok = 1;
            }
        }
        ::CloseClipboard();
    }
    if (ok == 0)
    {
        ::InterlockedIncrement64(&g_panelPasteFailed);
        PanelSetStatus("Nothing to paste.");
        return;
    }
    g_fJoinAddr = coopcfg::CfgSanitiseTyped(got, coopcfg::kCfgAddrFieldMax);
    PanelJoinMovePort();   /* T-793 (decision 960): a pasted "host:port" fills ADDRESS and PORT */
    {
        MyGUI::EditBox* pe = UiEdit(gui, NM().joinPortEdit);
        if (pe) pe->setCaption(MyGUI::UString(g_fJoinPort.c_str()));
    }
    PanelDropFriendPick(gui);   /* a pasted address drops a picked friend, as typing does */
    ::InterlockedIncrement64(&g_panelPasted);
    PanelSetStatus(std::string());   /* the address shows in its box; an older paste line goes */
}

/* mp4 - COPY: the Hosting screen's address onto the Windows clipboard, as text - the mirror of PanelPaste.  The
   clipboard is opened for this thread's active window (the game's): EmptyClipboard under a null owner makes
   SetClipboardData fail (MSDN), so null is only the fallback. */
/* T-510 - ONE CLIPBOARD MARK beside the text (the clipboard is open and owned): a registered format holding a DWORD.  Windows'
   clipboard history and cloud clipboard leave out data carrying "ExcludeClipboardContentFromMonitorProcessing", or
   "CanIncludeInClipboardHistory" / "CanUploadToCloudClipboard" = 0 (MSDN, Clipboard Formats).  1 = set. */
static int PanelClipMark(const char* format, DWORD value)
{
    const UINT f = ::RegisterClipboardFormatA(format);
    if (f == 0) return 0;
    HGLOBAL h = ::GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
    if (h == 0) return 0;
    DWORD* p = (DWORD*)::GlobalLock(h);
    if (p == 0) { ::GlobalFree(h); return 0; }
    *p = value;
    ::GlobalUnlock(h);
    if (::SetClipboardData(f, h) == 0) { ::GlobalFree(h); return 0; }
    return 1;   /* the clipboard owns h now */
}

static void PanelCopy(int netRow)
{
    /* ui5d: the port LOCAL ADDRESS shows, never 0.  T-510: netRow 1 = INTERNET ADDRESS's COPY - the address whether hidden or shown.
       T-631: netRow 2 = the RADMIN / HAMACHI ADDRESS row's COPY - shown in the open, so copied and noted as LOCAL ADDRESS's. */
    const std::string text = coopui::PanelHostCopyText(netRow == 1 ? (coopui::PanelNetAddrHave(g_netAddrState, g_netAddrIp) != 0 ? g_netAddrIp : std::string())
                                                                   : (netRow == 2 ? g_hostVpnAddr : g_hostHomeAddr), PanelHostingGamePort());
    int ok = 0, marks = 0;
    if (!text.empty() && ::OpenClipboard(::GetActiveWindow()))
    {
        if (::EmptyClipboard())
        {
            HGLOBAL h = ::GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);
            if (h != 0)
            {
                char* p = (char*)::GlobalLock(h);
                if (p != 0)
                {
                    text.copy(p, text.size());
                    p[text.size()] = 0;
                    ::GlobalUnlock(h);
                    if (::SetClipboardData(CF_TEXT, h) != 0) ok = 1;   /* the clipboard owns h now */
                }
                if (ok == 0) ::GlobalFree(h);
            }
        }
        /* T-510: the internet address stays out of clipboard history and cloud sync (a mark that fails leaves the copy as it is) */
        if (ok != 0 && netRow == 1)
            marks = PanelClipMark("ExcludeClipboardContentFromMonitorProcessing", 0) + PanelClipMark("CanIncludeInClipboardHistory", 0)
                  + PanelClipMark("CanUploadToCloudClipboard", 0);
        ::CloseClipboard();
    }
    ::InterlockedIncrement64(ok != 0 ? &g_addrCopied : &g_addrCopyFailed);
    g_hostCopyNote = coopui::PanelCopyNote(netRow == 1 ? 1 : 0, ok, text);
    DebugLog(std::string("[UI] COPY ") + (netRow == 1 ? "internet" : (netRow == 2 ? "vpn" : "local")) + " address: " + (ok != 0 ? "copied" : "not copied")
             + ((ok != 0 && netRow == 1) ? " (kept out of clipboard history: " + coopui::PanelNum((long long)marks) + " of 3 marks set)" : std::string()));
}

/* mp4 - OPEN THE HOSTING SCREEN: read the home-network address once, from Windows (no outside service). */
static void PanelHostingOpen()
{
    std::string how;
    {
        net::HomeNet hn;   /* T-631: one adapter walk gives the home address and the game VPN (homeaddr.cpp) */
        net::HomeNetwork(&hn);
        g_hostHomeAddr = hn.ip;
        how = hn.how;
        g_hostVpnKind = hn.vpnKind;
        g_hostVpnAddr = hn.vpnIp;
    }
    g_hostCopyNote.clear();
    /* The INTERNET ADDRESS row opens hidden and asks the router again (upnp.cpp, on its own thread); the lookup websites wait
       for a SHOW or COPY press. */
    g_netAddrShown = 0;
    g_netAddrIp.clear();
    g_netAddrPushed = 0;
    g_netAddrPending = coopui::kNetPressNone;
    g_netAddrLookId = 0;
    if (ConfigRouterPort() != 0)
    {
        g_netAddrState = coopui::kNetAddrAsking;
        g_netAddrAskId = coop::UpnpAddrAsk((unsigned short)PanelHostingGamePort());
    }
    else   /* routerport=0 (a TEST-ONLY settings key): the router is not asked, so the row starts as "the router gave none" -
              SHOW / COPY still ask the lookup websites (owner 452), on their own worker (upnp.cpp UpnpLookupAsk) */
    {
        g_netAddrState = coopui::kNetAddrMissing;
        g_netAddrAskId = 0;
        ::InterlockedIncrement64(&g_netAddrMissing);
        DebugLog("[UI] internet address: not found (router use is off)");
    }
    ::InterlockedIncrement64(&g_hostingShown);
    ::InterlockedIncrement64(g_hostHomeAddr.empty() ? &g_homeAddrMissing : &g_homeAddrFound);
    DebugLog("[UI] mp4: Hosting screen for '" + g_fWorld + "' - home-network address "
             + (g_hostHomeAddr.empty() ? std::string("NOT FOUND") : std::string("found (not written to the log)")) + " (" + how + ")"
             + " vpn=" + coopui::PanelGameVpnWord(g_hostVpnKind));   /* T-631: the word only, never the VPN address */
    g_panelScreen = 5;
}

/* T-1586 gap 1 (F2563): DID THIS GAME START THE WORLD SERVER, AND HAS THAT PROCESS ENDED - 1 = it started it (HOST, g_nbProc) and the
   process has ended (read now, or seen ended by the panel's poll); 0 = it started it and it runs; -1 = this game holds no world server it
   started (a joiner, a world kept running from an earlier run, or one this game stopped itself). The lease reads it at its lapse. MAIN
   THREAD. */
int UiStartedServerGone()
{
    if (g_nbProc != 0)
    {
        DWORD code = 0;
        if (::GetExitCodeProcess(g_nbProc, &code) == 0) return -1;
        return code == STILL_ACTIVE ? 0 : 1;
    }
    return g_nbState == coopui::kNbStoppedEarly ? 1 : -1;
}
/* The port this computer's world server, started by this game, is listening on while it still runs; 0 = none running. TITLE PUMP. */
static int PanelNotebookRunningPort()
{
    if (g_nbProc == 0) return 0;
    DWORD code = 0;
    if (::GetExitCodeProcess(g_nbProc, &code) == 0 || code != STILL_ACTIVE) return 0;
    return g_nbPort;
}

/* ------------------------------------------------------------------------------------------------
   U2 - STARTING THE WORLD'S NOTEBOOK, with design-ui-panel 2.2's four rules as written.
     * CREATE_NO_WINDOW | DETACHED_PROCESS  - no black console box over the title screen;
     * lpCurrentDirectory = the mod folder  - Kenshi's own working directory is the game root, and a
       relative path would resolve against it;
     * bInheritHandles = FALSE              - the game holds handles on saves and logs; a child must not;
     * --world names the WORLD, never a folder (W2b, decision 58): the notebook builds
       <save root>\coop-store\<world> with coopworld::WorldDir, the same construction StoreNotebookDir() uses,
       so the plugin and the notebook name the same folder by construction rather than by both defaulting
       correctly. An empty world key is passed as coopworld::kDefaultWorld ("New World"), the default world. The name is
       quoted, so a world name with spaces is ONE argument (owner decision 249 a).
   `--owner <this install's player id>` is passed (B13): the relay reads the pair, so the player who pressed the
   button is the world's operator. F725 R5's old reason for leaving it out (an unknown flag consumed the next
   token) was closed by that relay work.
   Returns 1 when a process was created, 0 when it was not, 2 when ours is already running.
   ------------------------------------------------------------------------------------------------ */
static void PanelOptTakeStored();   /* below: the rows the world stored join g_optHanded (T-1399: the press that starts the server reads them) */
/* THE MODS QUESTION ON HOST GAME (modlist.h ModsTitleAskDecide): the question on screen, then its answer until the world server is
   started. g_mtUp / g_mtEsc are read by the title's ESC gate on whatever thread the engine calls it; the rest is the title pump's. */
static volatile LONG g_mtUp = 0;    /* the question is on screen */
static volatile LONG g_mtEsc = 0;   /* ESC was pressed over it */
static int g_mtGo = 0;              /* the press is being made again with its answer */
static int g_mtAnswer = coopmods::kMaNone;
static std::string g_mtFolder, g_mtWorldId;   /* the world asked about: its folder's name and its id */
static std::string g_mtShown;                 /* what its player was shown of the world's list (coopmods::ModsShownOf) */
static coopmods::ModList g_mtOwn;             /* this game's own list, as the world server gets it */
static long long g_mtAsked = 0, g_mtYes = 0, g_mtNo = 0, g_mtBack = 0;
static bool UiMpCfgWrite(const std::string& path, const std::string& body);   /* below: the whole file through a rename */
static int PanelWorldLockHeld(const std::string& folder);   /* below: 1 = a world server runs this world, -1 = could not be checked */
struct ModsTitleFile
{
    int held, have, tell;
    coopmods::ModList list;
    std::string shown;
    ModsTitleFile() : held(0), have(0), tell(coopmods::kMtNothing) {}
};
static std::string ModsTitlePath(const std::string& folder) { return StoreTopDir() + "\\" + folder + "\\mods.txt"; }
/* a world's mods.txt as it is on this computer now, judged as the world server judges it at a greeting */
static void ModsTitleRead(const std::string& folder, ModsTitleFile* f)
{
    const coopstore::FileProbe p = coopstore::ProbeFile(ModsTitlePath(folder));
    std::string bad;
    f->held = p.kind == coopstore::kFileUnreadable ? 1 : 0;
    if (p.kind == coopstore::kFileReadable)
    {
        const std::string text(p.bytes.begin(), p.bytes.end());
        f->have = coopmods::ModListFromText(text, &f->list) ? 1 : 0;
        if (f->have == 0) bad = coopmods::ModListTextBad(text);
    }
    f->tell = coopmods::ModsTellAdminOf(f->have, f->held, bad);
    f->shown = coopmods::ModsShownOf(f->have, f->tell == coopmods::kMtUnreadable ? 1 : 0, f->list);
}
/* THE ANSWER USED, once, just before the world server of `folder` is started (its rules.txt is written, no game can connect yet): YES
   writes this game's list into the world's mods.txt. 1 = the question is answered for this stay, 0 = none was, or its YES could not be
   carried out: the question in the game follows. */
static int ModsTitleAnswerUse(const std::string& folder)
{
    const int answer = g_mtAnswer;
    g_mtAnswer = coopmods::kMaNone;
    if (answer == coopmods::kMaNone) return 0;
    ModsTitleFile now;
    ModsTitleRead(g_mtFolder, &now);
    const int lock = answer == coopmods::kMaYes ? PanelWorldLockHeld(folder) : 0;   /* a running world server alone writes its mods.txt */
    const int use = coopmods::ModsTitleUse(answer, folder == g_mtFolder ? 1 : 0, (now.held != 0 || lock != 0) ? 1 : 0, g_mtShown, now.shown);
    if (use == coopmods::kMtuDone) return 1;
    if (use == coopmods::kMtuAskInGame)
    {
        ErrorLog("[MODS] the YES given on HOST GAME is NOT carried out for world folder '" + folder + "': "
                 + (folder != g_mtFolder ? "it was given for '" + g_mtFolder + "'" : lock != 0 ? std::string(lock > 0 ? "a world server runs this world now" : "the world's lock could not be checked")
                    : now.held != 0 ? std::string("another program holds mods.txt")
                    : "mods.txt said '" + g_mtShown + "' when it was asked and says '" + now.shown + "' now") + " - nothing written; asked again in the game");
        return 0;
    }
    const std::string path = ModsTitlePath(folder);
    if (now.tell == coopmods::kMtUnreadable)
    {   /* as the world server does before it writes over a file that gives no list */
        const modskeep::Kept k = modskeep::Keep(path, std::string(), (long long)::time(0));
        if (k.ok == 0)
        {
            ErrorLog("[MODS] the YES given on HOST GAME is NOT carried out: the mods.txt that could not be read as a list could not be kept (Windows error "
                     + coopui::PanelNum((long long)k.err) + ") - nothing is written over it; asked again in the game");
            return 0;
        }
        DebugLog("[MODS] the mods.txt that could not be read as a list is kept as " + coopstore::ProbeLeafName(k.path));
    }
    SYSTEMTIME st;
    ::GetSystemTime(&st);
    char at[16];
    _snprintf(at, 15, "%04u-%02u-%02u", (unsigned)st.wYear, (unsigned)st.wMonth, (unsigned)st.wDay);
    at[15] = 0;
    std::string by = coopcfg::CfgTrim(g_fName);
    if (by.empty()) by = "player";   /* as the world server names a player it has no name of */
    if (!UiMpCfgWrite(path, coopmods::ModListToText(g_mtOwn, by, at)))
    {
        ErrorLog("[MODS] the YES given on HOST GAME is NOT carried out: mods.txt could not be written in world folder '" + folder + "' - asked again in the game");
        return 0;
    }
    DebugLog("[MODS] the world's list is written before its world server starts (YES on HOST GAME): folder '" + folder + "', by=" + by + " at=" + at + " ("
             + coopui::PanelNum((long long)coopmods::ModRowsCounted(g_mtOwn.active)) + " mods, " + coopui::PanelNum((long long)g_mtOwn.plugins.size()) + " plugin DLLs)");
    return 1;
}
static int PanelStartNotebook(unsigned short port)
{
    if (coopdata::IdentityRefusesHostJoin(IdentitySessionOnlyKind()))   /* PP3d: never a world server under a session-only owner id */
    {
        ErrorLog("[UI] the world's notebook was NOT started - this game's identity is unusable (session-only).");
        g_nbProgressPath.clear();   /* T-1403 review fold: no server of this press */
        return 0;
    }
    if (g_nbProc != 0)
    {
        DWORD code = 0;
        if (::GetExitCodeProcess(g_nbProc, &code) != 0 && code == STILL_ACTIVE)
        {
            ::InterlockedIncrement64(&g_panelNbAlready);
            DebugLog("[UI] HOST on the world server already running: the PASSWORD box is not applied - the world keeps the password it was"
                     " started with until it is hosted again");   /* T-290 */
            return 2;   /* only a server a stop could not end (g_nbStopFailedKept): g_nbPort stays the port it really listens on (PanelGo rings that one) */
        }
        ::CloseHandle(g_nbProc);
        g_nbProc = 0;
        g_nbStopFailedKept = 0;
    }
    g_nbPid = 0; g_nbProgressPath.clear();   /* T-1403 review fold: no server of this start yet - a failed start reads no progress file */
    const int keep = g_keepTicked;   /* the keep-running box as it reads at this press; with an empty PASSWORD box the world kept running keeps the password it has and is open only when it has none (owner 1508 b / 1516 a) */
    g_nbPort = (int)port;

    const std::string exe = PathNextToDll(swnames::kServerExe);
    if (U8GetFileAttributes(exe.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        ::InterlockedIncrement64(&g_panelNbNoExe);
        g_nbState = coopui::kNbNoExe;
        ErrorLog("[UI] the MULTIPLAYER panel cannot start the world's notebook: there is no SharedWastelandsServer.exe"
                 " at " + exe + ". tools/deploy.ps1 copies it beside the plugin; a build that predates that"
                 " change has to have the notebook started by hand.");
        return 0;
    }

    /* PathNextToDll("") ends in a separator; CreateProcessW accepts that for lpCurrentDirectory, and it
       is trimmed anyway so the log line names the folder the way a person writes it. */
    std::string dir = PathNextToDll("");
    if (!dir.empty() && (dir[dir.size() - 1] == '\\' || dir[dir.size() - 1] == '/'))
        dir.erase(dir.size() - 1);
    const std::string sdir = StoreNotebookDir();   /* named in the log line only - the notebook builds it itself from --world */
    /* W2b / W2-f (review-w2 D): the world the PLUGIN uses - the same fallback (an empty or invalid name is the default
       world), so a name the notebook would refuse cannot start a notebook that exits 2 while this game uses coop. */
    std::string worldArg = coopworld::WorldOrDefault(ConfigWorldKey(), 0);
    /* PP3: the notebook's TOP folder is this game's own (store.cpp BaseDir: storedir=, else <data folder>\worlds), passed
       with --root so the two can never differ - the data folder may be a TEST datadir= the notebook cannot know. */
    /* the world server reads its arguments as UTF-16 (wmain) and hands them on as UTF-8, the encoding of this plugin's paths and
       names; the command line goes over wide (CreateProcessW below), so both name the same folder under any user or world name */
    const std::string rootArg = StoreTopDir();

    /* T-1158 step 7b (owner 1369 b): no player is named on the command line - the world's owner is whoever proves the owner password
       in its rules.txt (this game shows it at the door, StoreAuthAnswer), so a world started here and one started by hand work alike. */

    /* CreateProcessW MUTATES lpCommandLine, so it is never a string literal and never a c_str().
       B13-b (review-b13, LOW): a TRUNCATED command line is
       worse than none - it would start the notebook on the wrong world, or without its secret, and the
       run would then look like a different fault entirely. _snwprintf returns negative when it did not fit,
       and this refuses in words instead of launching something it cannot describe. */
    wchar_t cmd[1024];
    /* owner decision 183: --parent <this Kenshi's pid> - the helper closes itself (its normal quit: every queued write, then the world
       lock goes with the process) when this Kenshi is gone, crashed or not, so a crash never leaves the lock and the port held. */
    /* each piece converted on its own: exe and dir (this DLL's folder, from PathNextToDll), the world name and the top folder are
       all UTF-8 - U8W reads well-formed UTF-8 as UTF-8 (anything else in the ANSI code page, counted as g_u8AnsiFallback) */
    /* --host-token: this hosting's secret, new for each start - the world server believes a STEAM_ID (this game's Steam bridge) only
       with it; it grants this game nothing (owner 1369 b). It is in this command line and in memory, and in no log line. */
    std::string tokenHex;
    if (!StoreNewHostToken(&tokenHex))
    {
        g_nbState = coopui::kNbSpawnFailed;
        ErrorLog("[UI] the world's notebook was NOT started: Windows gave no random numbers for this hosting's secret (what proves to the world"
                 " server that this game and its Steam bridge are the host's). NOTHING was launched.");
        return 0;
    }
    const std::wstring wToken = U8W(tokenHex.c_str());
    const std::wstring wExe = U8W(exe.c_str()), wDir = U8W(dir.c_str()), wWorld = U8W(worldArg.c_str()), wRoot = U8W(rootArg.c_str());
    /* the keep-running box: --keep-running and no --parent - the world server outlives this game and ends on its own stop (its window,
       or stop.request in the world folder); unticked, the line with --parent */
    /* a world kept running asks the home router for its own port (coopupnp::MapOwner); routerport=0 in this game's settings file
       is passed on as --no-router, so test runs leave the home router alone there too */
    const wchar_t* const wRouterOff = (ConfigRouterPort() == 0) ? L" --no-router" : L"";
    /* T-1209 (owner 1417 a): this game's own kenshi_api.cfg (beside the DLL), when it has one - the world server copies it into a NEW
       world's folder that has none, and says so in its window; an existing world keeps what its folder holds */
    const std::string ownRules = PathNextToDll("kenshi_api.cfg");
    const std::wstring wHostRules = U8GetFileAttributes(ownRules.c_str()) != INVALID_FILE_ATTRIBUTES ? L" --host-rules \"" + std::wstring(U8W(ownRules.c_str())) + L"\"" : std::wstring();
    /* the line is made with --host-rules first; when that path makes it too long, it is made again without it - the world starts with
       what its folder holds (no copy) and this log says why, instead of HOST failing over an optional file */
    /* T-1403 TEST ONLY (walkslow): the world server's start-up record walk slowed or held, for this one start */
    wchar_t wWalk[64] = L"";
    if (g_walkSlowSec > 0 || g_walkHoldAt > 0)
    {
        _snwprintf(wWalk, 63, g_walkHoldAt > 0 ? L" --walk-hold-at %ld" : L" --walk-slow-sec %ld", g_walkHoldAt > 0 ? g_walkHoldAt : g_walkSlowSec);
        wWalk[63] = 0;
        DebugLog("[UI] TEST-ONLY walkslow: this world server is started with " + std::string(g_walkHoldAt > 0 ? "--walk-hold-at " : "--walk-slow-sec ")
                 + coopui::PanelNum((long long)(g_walkHoldAt > 0 ? g_walkHoldAt : g_walkSlowSec)) + " (used once)");
        g_walkSlowSec = 0; g_walkHoldAt = 0;
    }
    /* TEST ONLY (bugrelay=): a game in test mode starts its world server in test mode too - it then uploads its log for a bug report to
       the test report service on this computer's bugrelayport= alone, and with none to no service at all, never to the real one */
    if (ConfigBugRelay() != 0)
    {
        const size_t used = ::wcslen(wWalk);
        _snwprintf(wWalk + used, 63 - used, L" --bugrelay-local %d", ConfigBugRelayPort());
        wWalk[63] = 0;
        DebugLog("[UI] TEST-ONLY bugrelay: this world server is started in test mode too (--bugrelay-local " + coopui::PanelNum((long long)ConfigBugRelayPort()) + ")");
    }
    int cmdLen = -1;
    for (int withRules = wHostRules.empty() ? 0 : 1; withRules >= 0 && cmdLen < 0; --withRules)
    {
        const wchar_t* const hr = withRules != 0 ? wHostRules.c_str() : L"";
        cmdLen = keep != 0
            ? _snwprintf(cmd, sizeof(cmd) / sizeof(cmd[0]) - 1, L"\"%ls\" --port %u --world \"%ls\" --root \"%ls\"%ls --keep-running%ls --host-token %ls%ls", wExe.c_str(), (unsigned)port, wWorld.c_str(), wRoot.c_str(),
                         hr, wRouterOff, wToken.c_str(), wWalk)
            : _snwprintf(cmd, sizeof(cmd) / sizeof(cmd[0]) - 1, L"\"%ls\" --port %u --world \"%ls\" --root \"%ls\"%ls --parent %lu --host-token %ls%ls", wExe.c_str(), (unsigned)port, wWorld.c_str(), wRoot.c_str(),
                         hr, (unsigned long)::GetCurrentProcessId(), wToken.c_str(), wWalk);
        if (cmdLen < 0 && withRules != 0)
            ErrorLog("[UI] HOST: this game's kenshi_api.cfg (" + ownRules + ") is NOT handed to the world server - with its path the command line does"
                     " not fit 1024 characters (a very long folder name is the usual cause). The world starts with the race rules its own folder holds.");
    }
    cmd[sizeof(cmd) / sizeof(cmd[0]) - 1] = 0;
    if (cmdLen < 0)
    {
        ::InterlockedIncrement64(&g_panelNbCmdTooLong);
        g_nbState = coopui::kNbSpawnFailed;
        ErrorLog("[UI] the world's notebook was NOT started: its command line does not fit 1024 characters."
                 " That is the path to SharedWastelandsServer.exe, the notebook folder and the player id together - a very"
                 " long folder name is the usual cause. NOTHING was launched, because a truncated command line"
                 " would start the notebook on the wrong folder or without its operator. Counted"
                 " nbCmdTooLong; the panel reports the same state it does for a CreateProcess failure.");
        return 0;
    }

    /* T-290: this hosting's password is the HOST GAME PASSWORD box's text (empty = none), taken here - where a world server is really
       started - and nowhere else, so a refused press, or one that rings a world server already running, never changes the password this
       game answers its world server with */
    SetHostPassword(g_fHostPw);
    DebugLog(std::string("[UI] HOST: ") + (HostPasswordBlank(g_fHostPw) ? "no password (the PASSWORD box is empty)" : "the world's password is the one in the PASSWORD box"));
    /* the world's password after "world password =" in the world's rules.txt (owner 1371: as a person would write it by hand),
       before the world server can read the folder; --world names the same world, so the file's header names it as the server would.
       T-1202: at the world's FIRST hosting (decided by this press before this call - SettingsHostFirstWorld) every GAME OPTIONS row the
       host chose for it goes into the same file in the same write: the rows this press carries as the world's first settings
       (stewardrules::HostPressRows, as PanelOptHandOver; none when GAME OPTIONS' Done was not pressed for this world), each at a value
       the world server's own check takes (rulesfile::FirstStartRows with worldopt::ValueOk, store_main.cpp OptionValueOk's body). The
       world server then decides what it decides before this game's Game options can reach it - a first import asked from the menu,
       NEW PROFILE's answer and its profile cap - from the host's choice. */
    /* T-1399 (F1750 (1)): at a LATER hosting this press - it starts the world server - writes the host's owner-change rows the same way:
       the rows changed on GAME OPTIONS for this world and not already stored by it (g_optHanded, as PanelOptHandOver passes it), so the
       world server's lobby answers (an import's money / research, NEW PROFILE's answer, the profile cap) carry the host's change from its
       first moment; rows the host did not change are never written (an admin's change and a hand edit stay). */
    std::vector<std::pair<std::string, std::string> > firstRows;
    {
        PanelOptTakeStored();
        std::vector<std::pair<std::string, std::string> > pressRows;
        const int how = stewardrules::HostPressRows(SettingsFirstHosting(), !g_optChosenWorld.empty() && g_optChosenWorld == g_worldSel, g_optChosen,
                                                    g_optHandedWorld == g_worldSel ? g_optHanded : std::vector<std::pair<std::string, std::string> >(), &pressRows);
        const std::map<std::string, std::string> chosenRows = rulesfile::FirstStartRows(rulesfile::StartRowsWritten(how == stewardrules::kPressSendsHostSettings,
                                                                                         how == stewardrules::kPressSendsOwnerChange, true), pressRows, worldopt::ValueOk);
        for (std::map<std::string, std::string>::const_iterator it = chosenRows.begin(); it != chosenRows.end(); ++it) firstRows.push_back(*it);
        if (how == stewardrules::kPressSendsOwnerChange)
            DebugLog("[UI] HOST: world '" + g_worldSel + "' (a later hosting) - " + coopui::PanelNum((long long)firstRows.size())
                     + " GAME OPTIONS row(s) the host changed and the world has not stored go into its rules.txt before the world server starts"
                     + (pressRows.size() > firstRows.size() ? " (" + coopui::PanelNum((long long)(pressRows.size() - firstRows.size())) + " row(s) the world server would refuse left out)" : std::string()));
        if (SettingsFirstHosting())
            DebugLog("[UI] HOST: world '" + g_worldSel + "'s first hosting - " + coopui::PanelNum((long long)firstRows.size())
                     + " GAME OPTIONS row(s) the host chose go into its rules.txt before the world server starts"
                     + (firstRows.empty() ? std::string(" (none chosen for this world: the world server's defaults)") : std::string())
                     + (pressRows.size() > firstRows.size() ? " (" + coopui::PanelNum((long long)(pressRows.size() - firstRows.size())) + " row(s) the world server would refuse left out)" : std::string()));
    }
    if (!StoreWriteWorldPassword(sdir, worldArg, true, firstRows, keep != 0))
    {
        g_nbState = coopui::kNbSpawnFailed;
        ErrorLog("[UI] the world's notebook was NOT started: the world's password could not be written into its rules.txt (the [AUTH] line"
                 " above says why). NOTHING was launched, because the world would otherwise open with another password than the one typed.");
        return 0;
    }

    /* the keep-running box: this hosting's secret and port into host.key in the world folder (on the host's own disk), so this game -
       after a restart too - joins the running world as its owner with nothing typed (PanelGo). Not written = nothing launched. */
    if (keep != 0)
    {
        const std::string keyDir = coopworld::WorldDirIn(rootArg, worldArg);
        const std::string keyPath = keyDir + "\\" + keeprun::kKeyFile;
        const std::string keyText = keeprun::KeyFormat(tokenHex, (unsigned int)port);
        HANDLE kh = keyDir.empty() ? INVALID_HANDLE_VALUE : U8CreateFile(keyPath.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        DWORD put = 0;
        const BOOL wrote = (kh != INVALID_HANDLE_VALUE) ? ::WriteFile(kh, keyText.data(), (DWORD)keyText.size(), &put, 0) : FALSE;
        const DWORD keyErr = (wrote == FALSE || put != (DWORD)keyText.size()) ? ::GetLastError() : 0;
        if (kh != INVALID_HANDLE_VALUE) ::CloseHandle(kh);
        if (wrote == FALSE || put != (DWORD)keyText.size())
        {
            g_nbState = coopui::kNbSpawnFailed;
            ErrorLog("[UI] the world's notebook was NOT started: " + keyPath + " (the kept world's owner key) could not be written (Windows error "
                     + coopui::PanelNum((long long)keyErr) + "). NOTHING was launched, because the host could not come back to the world as its owner.");
            return 0;
        }
    }

    const int modsAnswered = ModsTitleAnswerUse(coopworld::WorldFolderName(worldArg));

    STARTUPINFOW si;
    ::ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (keep != 0) { si.dwFlags |= STARTF_USESHOWWINDOW; si.wShowWindow = SW_SHOWMINNOACTIVE; }   /* its own window, minimized on the taskbar; the game keeps the focus */
    PROCESS_INFORMATION pi;
    ::ZeroMemory(&pi, sizeof pi);

    /* a world kept running asks the router for its port itself (coopupnp::MapOwner): this game's hosting ends here and an entry
       it holds on that port is left for it (UpnpHandOver) - before the process exists, so that world's ask always comes after */
    if (coopupnp::MapOwner(keep != 0) == coopupnp::kOwnerServer) UpnpHandOver(port);
    const BOOL ok = ::CreateProcessW(wExe.c_str(), cmd, 0, 0, FALSE,
                                     keep != 0 ? (DWORD)CREATE_NEW_CONSOLE : (DWORD)(CREATE_NO_WINDOW | DETACHED_PROCESS),
                                     0, wDir.c_str(), &si, &pi);
    if (ok == FALSE)
    {
        const DWORD e = ::GetLastError();
        /* no world kept running holds the port: this game does again (an entry it held there is removed by it, as before) */
        if (coopupnp::MapOwner(keep != 0) == coopupnp::kOwnerServer) UpnpHandBack(port);
        ::InterlockedIncrement64(&g_panelNbSpawnFail);
        g_nbState = coopui::kNbSpawnFailed;
        char b[320];
        _snprintf(b, 319, "[UI] CreateProcess for the world's notebook FAILED, Windows error %lu."
                          " No notebook was started and nothing else was changed.", (unsigned long)e);
        b[319] = 0;
        ErrorLog(b);
        return 0;
    }

    ::CloseHandle(pi.hThread);      /* design 2.2: the thread handle at once, the process handle kept */
    if (modsAnswered != 0) StoreModsAskedAtTitle();
    g_nbProc     = pi.hProcess;
    g_nbPid      = pi.dwProcessId;
    g_nbStartedKept = keep;   /* a world kept running holds its own router entry (PanelGo: coopupnp::MapOnHostStart) */
    g_nbStopping = 0;
    g_nbState    = coopui::kNbStarting;
    g_nbWorld    = coopworld::WorldFolderName(worldArg);   /* mp3: the world this computer's helper now runs (F874 note, Delete refusal) */
    /* the world server writes its log in the folder it builds from --root and --world (store_main.cpp: WorldDirIn), so the same
       construction from the same two arguments names that file */
    {
        const std::string serverDir = coopworld::WorldDirIn(rootArg, worldArg);
        g_nbLogPath = serverDir.empty() ? std::string() : serverDir + "\\" + swnames::kServerLog;
        g_nbProgressPath = serverDir.empty() ? std::string() : serverDir + "\\" + startprog::kFile;   /* T-1403: read while HOST waits (PressTick) */
    }
    g_nbExitCode = 0;
    ::InterlockedIncrement64(&g_panelNbSpawned);
    DebugLog("[UI] the MULTIPLAYER panel started the world's notebook: " + exe + " --world " + worldArg + " (its folder " + sdir + ")"
             + (keep != 0 ? std::string(" (kept running: its own minimized window, no --parent, host.key written") : std::string(" (no console window"))
             + ", handles not inherited, working directory " + dir + "). Started is NOT"
             " running: the proof it is up is the notebook's own WELCOME, which the status area waits for."
             " It is stopped when this game leaves the HOST without a world.");
    return 1;
}

/* STOPPING THE WORLD SERVER THIS GAME STARTED (every way out of a HOST without a world - HostLeave). Its close window is the hidden top-level
   window of class swnames::kServerQuitClass owned by its process id; WM_CLOSE there makes it write every queued write and end
   (store_main.cpp QuitWindowProc). The outcome - closed by itself, ended, or could not be ended - is one log line, from
   PanelStopNotebookStep (coopui::NbStopStep), asked by the 4 Hz poll at the title and in a world, and at once by a new press. The
   router's port entry made at the press goes with the process (upnp.cpp watches the process handle). MAIN THREAD. */
struct NbCloseFind { DWORD pid; HWND hwnd; };
static BOOL CALLBACK NbCloseFindProc(HWND h, LPARAM lp)
{
    NbCloseFind* f = (NbCloseFind*)lp;
    DWORD pid = 0;
    ::GetWindowThreadProcessId(h, &pid);
    if (pid != f->pid) return TRUE;
    char cls[64];
    cls[0] = 0;
    if (::GetClassNameA(h, cls, (int)sizeof cls) > 0 && std::strcmp(cls, swnames::kServerQuitClass) == 0) { f->hwnd = h; return FALSE; }
    return TRUE;
}
static std::string g_nbStopWhy;
/* WM_CLOSE to the close window, when it can be found (the server makes it first; until then it is looked for again on each poll). */
static void PanelStopNotebookSendClose()
{
    if (g_nbStopSent != 0 || g_nbPid == 0) return;
    NbCloseFind f;
    f.pid = g_nbPid;
    f.hwnd = 0;
    ::EnumWindows(NbCloseFindProc, (LPARAM)&f);
    if (f.hwnd != 0 && ::PostMessageA(f.hwnd, WM_CLOSE, 0, 0) != 0) g_nbStopSent = 1;
}
/* One ask of a stop in flight (coopui::NbStopStep). 1 = no stop in flight any more. */
static int PanelStopNotebookStep()
{
    if (g_nbStopping == 0 || g_nbProc == 0) { g_nbStopping = 0; return 1; }
    const DWORD waited = (DWORD)(::GetTickCount() - g_nbStopAtMs);
    DWORD code = 0;
    const BOOL got = ::GetExitCodeProcess(g_nbProc, &code);
    const int exited = (got != 0 && code != STILL_ACTIVE) ? 1 : 0;
    if (exited == 0) PanelStopNotebookSendClose();
    const int step = coopui::NbStopStep(exited, g_nbStopEndedIt, (unsigned)waited, (unsigned)(DWORD)(::GetTickCount() - g_nbStopEndAtMs));
    if (step == coopui::kNbStopWait) return 0;
    if (step == coopui::kNbStopGiveUp)   /* ended, and its exit still not seen: the handle goes and the stop is over - a waiting press goes on */
    {
        ::InterlockedIncrement64(&g_nbStopFailed);
        ErrorLog("[UI] the world server this game started was ended (" + g_nbStopWhy + ") but its exit was not seen within "
                 + coopui::PanelNum((long long)coopui::kNbStopEndWaitMs) + " ms - its handle is dropped and the stop is over; " + coopui::PanelNum((long long)g_nbStopOthers)
                 + " other game(s) were connected to it (a port it still holds fails the next HOST into its failure box)");
        ::CloseHandle(g_nbProc);
        g_nbProc = 0;
        g_nbPid = 0; g_nbProgressPath.clear();   /* T-1403 review fold */
        g_nbStopping = 0;
        g_nbStopEndedIt = 0;
        g_nbStopFailedKept = 0;
        g_nbState = coopui::kNbNotOurs;
        g_nbWorld.clear();
        ++g_panelStatusSeq;
        return 1;
    }
    if (step == coopui::kNbStopEnd)
    {
        if (::TerminateProcess(g_nbProc, 1) == 0)
        {
            const DWORD e = ::GetLastError();
            ::InterlockedIncrement64(&g_nbStopFailed);
            g_nbStopping = 0;
            g_nbStopFailedKept = 1;
            ErrorLog("[UI] the world server this game started could NOT be stopped (" + g_nbStopWhy + "): "
                     + (g_nbStopSent != 0 ? std::string("it did not close") : std::string("its close window was never found")) + " within "
                     + coopui::PanelNum((long long)waited) + " ms and TerminateProcess failed, Windows error " + coopui::PanelNum((long long)e)
                     + "; " + coopui::PanelNum((long long)g_nbStopOthers) + " other game(s) were connected to it - it is kept as this game's and the next HOST uses it");
            return 1;
        }
        g_nbStopEndedIt = 1;
        g_nbStopEndAtMs = ::GetTickCount();
        return 0;   /* its exit is seen on a later poll */
    }
    std::string how;
    if (g_nbStopEndedIt == 0)
    {
        ::InterlockedIncrement64(&g_nbStopClosed);
        how = "it closed itself after " + coopui::PanelNum((long long)waited) + " ms (its queued writes written), exit code " + coopui::PanelNum((long long)code);
    }
    else
    {
        ::InterlockedIncrement64(&g_nbStopEnded);
        how = std::string("it was ended - ") + (g_nbStopSent != 0 ? "it did not close" : "its close window was never found") + " within "
              + coopui::PanelNum((long long)coopui::kNbStopGraceMs) + " ms";
    }
    DebugLog("[UI] the world server this game started is stopped (" + g_nbStopWhy + "): " + how + "; " + coopui::PanelNum((long long)g_nbStopOthers)
             + " other game(s) were connected to it; the router's port entry goes with it"
             " (nbStop[asked,closed,ended,failed]=" + coopui::PanelNum((long long)g_nbStopAsked) + "," + coopui::PanelNum((long long)g_nbStopClosed) + ","
             + coopui::PanelNum((long long)g_nbStopEnded) + "," + coopui::PanelNum((long long)g_nbStopFailed) + ")");
    ::CloseHandle(g_nbProc);
    g_nbProc = 0;
    g_nbPid = 0; g_nbProgressPath.clear();   /* T-1403 review fold */
    g_nbStopping = 0;
    g_nbStopEndedIt = 0;
    g_nbStopFailedKept = 0;
    g_nbState = coopui::kNbNotOurs;
    g_nbWorld.clear();
    ++g_panelStatusSeq;
    return 1;
}
static void PanelStopNotebook(const char* why, int others)
{
    if (g_nbProc == 0 || g_nbStopping != 0) return;
    DWORD code = 0;
    if (::GetExitCodeProcess(g_nbProc, &code) == 0 || code != STILL_ACTIVE) return;   /* already ended: the poll records it */
    g_nbStopOthers = others;
    g_nbStopSent = 0;
    g_nbStopEndedIt = 0;
    g_nbStopping = 1;
    g_nbStopAtMs = ::GetTickCount();
    g_nbStopWhy = why;
    ::InterlockedIncrement64(&g_nbStopAsked);
    PanelStopNotebookStep();
}
/* EVERY WAY OUT OF A HOST WITHOUT A WORLD: the role and the link are left (ConfigLeave) and the world server this game started is
   stopped, so the next HOST always starts its own. The other games on its roster are counted BEFORE the leave closes the link that
   carries the roster; they are not waited for - the stop goes ahead and its line says how many there were. A server a stop could not
   end (g_nbStopFailedKept) is not asked again. */
static void HostLeave(const char* why)
{
    std::vector<std::string> others;
    const int n = StoreRosterNames(&others);
    ConfigLeave(why);
    if (g_nbStopFailedKept == 0) PanelStopNotebook(why, n > 0 ? n : 0);
}
/* MAIN THREAD (store.cpp StoreTitleReturnTick): the leave after a return to the title. The world server this game started ends as it does
   after EXIT GAME: one started for this hosting is stopped, a world kept running without its host goes on. The closing word and every
   queued record go out before the link closes (ConfigLeave waits a moment for the far end), so before any stop. How it ended, for the log. */
std::string UiLeaveForTitle()
{
    const char* const why = "a return to the title";
    if (ConfigRole() != kRoleHost) { ConfigLeave(why); return "the link to the world server is closed"; }
    if (titleleave::StopsServer(g_nbProc != 0 ? 1 : 0, g_nbStartedKept) == 0)
    {
        ConfigLeave(why);
        return g_nbProc != 0 ? "the link is closed; the world keeps running without its host, so its world server was not stopped"
                             : "the link is closed; this game started no world server, so none was stopped";
    }
    HostLeave(why);
    return g_nbStopping != 0 ? "the link is closed and the world server this game started was asked to stop" : "the link is closed; the world server this game started has ended";
}

/* TITLE PUMP, and the in-world tick (UiHostingServerWatch) - both MAIN THREAD: has the notebook we started stopped - on its own, or
   by a stop this game asked (PanelStopNotebookStep, which this poll asks too)?  The
   NEGATIVE proof of design 2.2.
   THROTTLED TO 4 Hz, and the throttle is on COST, not a wait for an event: the title pump runs at
   ~1,065 Hz (F655) and this would otherwise be a syscall per tick for the whole of a hosting session.
   The condition is re-asked on every eligible tick and nothing here is timed against anything. */
static void PanelPollNotebook()
{
    if (g_nbProc == 0) return;
    if (g_nbState == coopui::kNbStoppedEarly) return;
    const DWORD nowMs = ::GetTickCount();
    if ((DWORD)(nowMs - g_nbLastPollMs) < kPanelStatusMs) return;
    g_nbLastPollMs = nowMs;
    if (g_nbStopping != 0) { PanelStopNotebookStep(); return; }   /* a stop this game asked: its own outcome line, not "stopped early" */
    DWORD code = 0;
    if (::GetExitCodeProcess(g_nbProc, &code) == 0) return;
    if (code == STILL_ACTIVE) return;
    g_nbExitCode = (long)code;
    g_nbStopFailedKept = 0;
    g_nbState    = coopui::kNbStoppedEarly;
    ::InterlockedIncrement64(&g_panelNbExited);
    ::CloseHandle(g_nbProc);
    g_nbProc = 0;
    ++g_panelStatusSeq;   /* the status area must say this on the next push, not in 250 ms */
}

/* ------------------------------------------------------------------------------------------------
   mp3 (design-mpmenu1 section 4) - YOUR WORLDS.  One folder per world inside the helper's top folder (coop-store\<world>,
   W2), each with the world.txt the helper writes at its first start; coopworld::BuildWorldTable (pure, offline-tested)
   turns the listing into rows, newest first.  "Last played" is the newest file time in the folder.  PLAYERS ARE NOT
   SHOWN: no world records its players' names yet (design section 4: "player names per world NOT recorded").
   Title pump only, when the screen opens and after New world / Delete - never per tick.
   ------------------------------------------------------------------------------------------------ */
static bool PanelReadSmall(const std::string& path, std::string* out)
{
    FILE* f = U8fopen(path.c_str(), "rb");
    if (f == 0) return false;
    char buf[512];
    const size_t got = std::fread(buf, 1, sizeof buf, f);
    std::fclose(f);
    out->assign(buf, got);
    return true;
}

static long long PanelUnixOf(const FILETIME& ft)
{
    ULARGE_INTEGER u;
    u.LowPart  = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    const unsigned long long kEpoch = 116444736000000000ULL;   /* 1601-01-01 to 1970-01-01 in 100 ns steps */
    if (u.QuadPart < kEpoch) return 0;
    return (long long)((u.QuadPart - kEpoch) / 10000000ULL);
}

/* KEEP-RUNNING - IS A WORLD RUNNING NOW.  1 = a world server holds the world's lock this moment, in any process: the same open as
   DELETE WORLD's (StoreWorldLockTake), but never creating the file (a world never hosted has none) and closed at once. 0 = not held:
   opened, or no lock file (no folder). -1 = the lock could not be checked (any other Windows error): neither "running now" nor free -
   HOST starts no world server on it, and the error is said in the log once per world and error. */
static int PanelWorldLockHeld(const std::string& folder)
{
    static std::string s_said;
    const std::string p = StoreTopDir() + "\\" + folder + "\\" + coopprof::kWorldLockFile;
    HANDLE h = U8CreateFile(p.c_str(), GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    const DWORD e = (h == INVALID_HANDLE_VALUE) ? ::GetLastError() : 0;
    if (h != INVALID_HANDLE_VALUE) { ::CloseHandle(h); return 0; }
    if (coopprof::WorldLockDecide(false, (unsigned long)e) == coopprof::kLockHeld) return 1;
    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return 0;
    const std::string line = "[UI] keep: world folder '" + folder + "': its " + coopprof::kWorldLockFile + " could not be checked (Windows error "
                           + coopui::PanelNum((long long)e) + ") - not shown as running now, and HOST starts no world server on it";
    if (line != s_said) { s_said = line; ErrorLog(line); }
    return -1;
}
/* host.key read back: keeprun::kKeyMissing (no file, or no folder), kKeyUnreadable (there, but Windows would not open or read it - *err
   says why), kKeyMalformed (read, but not the two lines this game writes), kKeyOk with the secret and the port. The secret is never logged. */
static int PanelKeyRead(const std::string& folder, std::string* tokenHex, unsigned int* port, unsigned long* err)
{
    tokenHex->clear();
    *port = 0;
    *err = 0;
    const std::string p = StoreTopDir() + "\\" + folder + "\\" + keeprun::kKeyFile;
    HANDLE h = U8CreateFile(p.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE)
    {
        const DWORD e = ::GetLastError();
        *err = (unsigned long)e;
        return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? keeprun::kKeyMissing : keeprun::kKeyUnreadable;
    }
    char buf[keeprun::kKeyFileMax + 1];
    DWORD got = 0;
    const BOOL ok = ::ReadFile(h, buf, (DWORD)sizeof buf, &got, 0);
    if (ok == FALSE) *err = (unsigned long)::GetLastError();
    ::CloseHandle(h);
    if (ok == FALSE) return keeprun::kKeyUnreadable;
    return keeprun::KeyParse(std::string(buf, got), tokenHex, port);
}
/* "running now" for one world (keeprun::RunningNow): its lock held this moment by a world server this game did not start (that one is
   HOST GAME's own, as before), and its host.key whole. A held lock beside a key that is missing, unreadable or malformed is said in
   the log once, by its own name, and is not "running now". */
static int PanelWorldRunningNow(const std::string& folder, std::string* tokenHex, unsigned int* port)
{
    static std::string s_said;
    tokenHex->clear();
    *port = 0;
    if (folder.empty() || (g_nbWorld == folder && PanelNotebookRunningPort() > 0)) return 0;
    const int held = PanelWorldLockHeld(folder);
    if (held != 1) return 0;   /* not held, or not checkable (-1): never "running now" */
    unsigned long err = 0;
    const int ks = PanelKeyRead(folder, tokenHex, port, &err);
    if (ks != keeprun::kKeyOk)
    {
        tokenHex->clear();
        *port = 0;
        const std::string line = "[UI] keep: world folder '" + folder + "' is held by a world server and its " + keeprun::kKeyFile + " is "
                               + keeprun::KeyStateName(ks) + (err != 0 ? " (Windows error " + coopui::PanelNum((long long)err) + ")" : std::string())
                               + " - not shown as running now";
        if (line != s_said) { s_said = line; DebugLog(line); }
    }
    return keeprun::RunningNow(held, ks);
}
/* The picked world's "running now", its secret and its port, read again (each push of the worlds list - events, not ticks); its row's
   LAST PLAYED follows. */
static void PanelKeepPickRefresh()
{
    std::string tok;
    unsigned int port = 0;
    const int running = PanelWorldRunningNow(g_worldSel, &tok, &port);
    g_keepPickFolder = running != 0 ? g_worldSel : std::string();
    g_keepPickToken  = running != 0 ? tok : std::string();
    g_keepPickPort   = running != 0 ? port : 0;
    g_keepPickPwHas  = g_worldSel.empty() ? -1 : StoreWorldPwHas(StoreTopDir() + "\\" + g_worldSel);   /* T-1255 D: whether the picked world has a password of its own - read here, at each push of the worlds list, never per frame */
    for (size_t k = 0; k < g_worlds.size() && k < g_worldRunning.size(); ++k)
        if (g_worlds[k].folder == g_worldSel && g_worldRunning[k] != running) { g_worldRunning[k] = running; ++g_worldListGen; }
}

static void PanelRenameFinishLook(const std::vector<coopworld::WorldFolderInput>& in);   /* T-1505 fold: below, beside RENAME WORLD */
static std::string g_renameFinishFolder, g_renameFinishTo;   /* a rename that stopped half-way, waiting for its tick ("" = none) */
/* One world folder's files as coopworld::WorldFolderPlayed asks for them; folders inside it do not count. */
struct PanelWorldDisk
{
    std::string dir;
    bool FileTime(const char* name, long long* t)
    {
        WIN32_FILE_ATTRIBUTE_DATA a;
        if (!U8GetFileAttributesEx((dir + "\\" + name).c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) return false;
        *t = PanelUnixOf(a.ftLastWriteTime);
        return true;
    }
    void ListAll(long long* newest, int* others)
    {
        U8FindData fe;
        HANDLE g = U8FindFirstFile((dir + "\\*").c_str(), &fe);
        if (g == INVALID_HANDLE_VALUE) return;
        do
        {
            if ((fe.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
            if (coopcfg::CfgLower(std::string(fe.cFileName)) != "world.txt") ++*others;
            const long long t = PanelUnixOf(fe.ftLastWriteTime);
            if (t > *newest) *newest = t;
        } while (U8FindNextFile(g, &fe));
        ::FindClose(g);
    }
};
static void PanelScanWorlds()
{
    const DWORD t0 = ::GetTickCount();
    int listedInFull = 0;
    ::InterlockedIncrement64(&g_worldScans);
    const std::string top = StoreTopDir();
    std::vector<coopworld::WorldFolderInput> in;
    std::map<std::string, int> freshByFolder;
    U8FindData fd;
    HANDLE h = U8FindFirstFile((top + "\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
            const std::string name(fd.cFileName);
            if (name == "." || name == "..") continue;
            coopworld::WorldFolderInput w;
            w.folder = name;
            const std::string dir = top + "\\" + name;
            if (!PanelReadSmall(dir + "\\world.txt", &w.worldTxt)) w.worldTxt.clear();
            if (!w.worldTxt.empty())   /* without one it is not listed (BuildWorldTable) */
            {
                PanelWorldDisk disk;
                disk.dir = dir;
                long long newest = 0;
                int fresh = 0;
                if (coopworld::WorldFolderPlayed(disk, &newest, &fresh)) ++listedInFull;
                if (newest > 0) w.lastPlayed = coopui::PanelNum(newest);
                freshByFolder[coopworld::WorldFolderName(name)] = fresh;
            }
            in.push_back(w);
        } while (U8FindNextFile(h, &fd));
        ::FindClose(h);
    }
    std::vector<std::string> skipped;
    g_worlds = coopworld::BuildWorldTable(in, &skipped);
    PanelRenameFinishLook(in);   /* T-1505 fold: a rename that stopped half-way is noted; the next title tick finishes it (PanelPollReset) */
    ++g_worldListGen;   /* ui2: the list on screen is refilled on the next push */
    g_worldFresh.assign(g_worlds.size(), 0);
    g_worldRunning.assign(g_worlds.size(), 0);
    bool selFound = false;
    for (size_t i = 0; i < g_worlds.size(); ++i)
    {
        g_worldFresh[i] = freshByFolder[g_worlds[i].folder];
        { std::string t; unsigned int p = 0; g_worldRunning[i] = PanelWorldRunningNow(g_worlds[i].folder, &t, &p); }   /* LAST PLAYED "running now" */
        if (g_worlds[i].folder == g_worldSel) selFound = true;
    }
    if (!selFound)
    {
        /* the first visit, or the picked world went away: the world the settings file names, else the newest */
        g_worldSel.clear();
        const std::string cfgFolder = coopworld::WorldFolderName(g_fWorld);
        for (size_t i = 0; i < g_worlds.size(); ++i) if (g_worlds[i].folder == cfgFolder) g_worldSel = cfgFolder;
        if (g_worldSel.empty() && !g_worlds.empty()) g_worldSel = g_worlds[0].folder;
    }
    ::InterlockedExchange64(&g_worldsListed, (LONG64)g_worlds.size());
    ::InterlockedExchange64(&g_worldsSkipped, (LONG64)skipped.size());
    std::string sk;
    for (size_t i = 0; i < skipped.size() && i < 4; ++i) sk += std::string(i ? "; " : "") + skipped[i];
    DebugLog("[UI] mp3: worlds listed in " + top + ": " + coopui::PanelNum((long long)g_worlds.size())
             + ", folders skipped " + coopui::PanelNum((long long)skipped.size()) + (sk.empty() ? std::string() : " (" + sk + ")")
             + ", picked '" + g_worldSel + "', in " + coopui::PanelNum((long long)(::GetTickCount() - t0)) + " ms, "
             + coopui::PanelNum((long long)listedInFull) + " folder(s) listed in full");
}

static const coopworld::WorldRow* PanelPickedRow()
{
    for (size_t i = 0; i < g_worlds.size(); ++i) if (g_worlds[i].folder == g_worldSel) return &g_worlds[i];
    return 0;
}

/* NEW WORLD: the name passes coopworld::WorldNameOk (the World box's rule - CfgNameFieldOk, 48 characters - plus what
   Windows refuses in a folder name), then its folder is made with the same world.txt the helper would write
   (coopworld::WorldTxtFormat), so the list shows it at once and the helper reads it back as "matched". */
static void PanelCreateWorld()
{
    const std::string name = coopcfg::CfgTrim(g_fNewWorld);
    std::string why;
    if (!coopworld::WorldNameOk(name, &why)) { g_dlgText = why; return; }   /* the dialog stays open and says why */
    if (g_resetProc != 0) { DebugLog("[UI] NEW WORLD's CREATE pressed while a reset runs ('" + name + "') - nothing created"); return; }
    const std::string folder = coopworld::WorldFolderName(name);
    for (size_t i = 0; i < g_worlds.size(); ++i)
    {
        if (g_worlds[i].folder != folder) continue;
        g_worldSel = folder;
        g_panelScreen = 1;
        PanelSetStatus("A world named \"" + g_worlds[i].name + "\" already exists. It is now selected.");
        return;
    }
    const std::string top = StoreTopDir();
    MakeFolderTree(top);   /* the first world on this computer: the top folder and its parents (save\Shared Wastelands) may not be there yet - T1345: only the last level was made, Windows error 3 */
    const std::string dir = top + "\\" + folder;
    bool dirMade = U8CreateDirectory(dir.c_str(), 0) != 0;
    DWORD e = dirMade ? 0 : ::GetLastError();
    if (!dirMade && e == ERROR_ALREADY_EXISTS && StoreWorldFolderUnfinished(dir))
    {
        /* a folder carrying the being-deleted marker is a DELETE WORLD that stopped part-way: it is finished here (strictly
           inside the world store), then the folder is made again */
        std::string failPath;
        unsigned long failErr = 0;
        const int r = StoreDeleteTree(dir, top, "[UI] mp3: New world '" + name + "': unfinished delete of folder", "world.txt", 0, &failPath, &failErr);
        if (r != 0)
        {
            dirMade = U8CreateDirectory(dir.c_str(), 0) != 0;
            if (!dirMade) e = ::GetLastError();
        }
    }
    if (!dirMade)
    {
        /* any other folder already there under this name - a world's, or anything else - is never taken over or written into:
           the name is in use. */
        ::InterlockedIncrement64(&g_worldCreateFailed);
        ErrorLog("[UI] mp3: New world '" + name + "' NOT made: " + dir
                 + (e == ERROR_ALREADY_EXISTS ? std::string(" already exists - an existing folder is never taken over")
                                              : " could not be created, Windows error " + coopui::PanelNum((long long)e)));
        g_dlgText = (e == ERROR_ALREADY_EXISTS)
            ? std::string("That name is already in use.")
            : "Couldn't create the world (error " + coopui::PanelNum((long long)e) + ").";
        return;
    }
    const long long made = (long long)std::time(0);
    LARGE_INTEGER pc; pc.QuadPart = 0; ::QueryPerformanceCounter(&pc);
    const std::string worldId = coopworld::WorldIdMake(made, coopworld::WorldIdMix((unsigned long long)pc.QuadPart, (unsigned long long)::GetCurrentProcessId(),
                                                                                   (unsigned long long)::GetTickCount()));
    const std::string txt = coopworld::WorldTxtFormatWithId(name, made, worldId, false);   /* T-490: line 2, the world's id, born now */
    bool ok = false;
    {   /* a temp file, flushed to the disk, then renamed - the road every identity file takes */
        const std::string wt = dir + "\\world.txt", tmp = wt + ".tmp";
        HANDLE h = U8CreateFile(tmp.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (h != INVALID_HANDLE_VALUE)
        {
            DWORD put = 0;
            ok = ::WriteFile(h, txt.data(), (DWORD)txt.size(), &put, 0) != 0 && put == (DWORD)txt.size() && ::FlushFileBuffers(h) != 0;
            ::CloseHandle(h);
            ok = ok && U8MoveFileEx(tmp.c_str(), wt.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
            if (!ok) U8DeleteFile(tmp.c_str());
        }
    }
    if (!ok)
    {
        ::InterlockedIncrement64(&g_worldCreateFailed);
        ErrorLog("[UI] mp3: New world '" + name + "' NOT made: " + dir + "\\world.txt could not be written");
        g_dlgText = "Couldn't create the world.";
        return;
    }
    ::InterlockedIncrement64(&g_worldsCreated);
    DebugLog("[UI] mp3: New world '" + name + "' made: " + dir + "\\world.txt written, id " + worldId + " (the helper reads it back at its first start)");
    PanelScanWorlds();
    g_worldSel = folder;
    g_panelScreen = 1;
    PanelSetStatus("\"" + name + "\" created.");
}

/* DELETE refuses a world this game is using: its record index is read, this computer's helper was started for it, or
   the settings this game armed with name it.  A helper left running from an earlier Kenshi session is not known here;
   its open files stop the delete, and the failure is said in words */
static int PanelWorldInUse(const std::string& folder)
{
    if (folder.empty()) return 0;
    if (PanelUsedWorld() == folder) return 1;
    if (ConfigArmGen() > 0 && ConfigRole() != kRoleSingle
        && coopworld::WorldFolderName(coopworld::WorldOrDefault(ConfigWorldKey(), 0)) == folder) return 1;
    return 0;
}

static void PanelDeleteRefused(const std::string& name)
{
    ::InterlockedIncrement64(&g_worldDeleteRefused);
    PanelSetStatus("\"" + name + "\" is in use by this game until Kenshi restarts.");
}

static void PanelDeletePress()
{
    const coopworld::WorldRow* r = PanelPickedRow();
    if (g_panelScreen != 1 || r == 0) return;
    if (g_resetProc != 0) { DebugLog("[UI] DELETE WORLD pressed while a reset runs ('" + r->name + "') - nothing opened"); return; }
    if (PanelKeepPickRunning() != 0)   /* STOP WORLD in DELETE WORLD's place: the picked world runs now - asked first, in DELETE WORLD?'s layout */
    {
        g_dlgText = keeprun::StopDlgText(r->name);
        g_worldDlg = coopui::kWorldDlgStop;
        g_panelScreen = 4;
        DebugLog("[UI] STOP WORLD? opened for '" + r->name + "'");
        return;
    }
    if (PanelWorldInUse(r->folder)) { PanelDeleteRefused(r->name); return; }
    g_dlgText = "Delete \"" + r->name + "\" for all players?\n\nBases, items and game time are lost."
                " Other players' saves for it stop working.";
    g_worldDlg = 0;
    g_panelScreen = 4;
}

/* the confirmed delete is for good - no Recycle Bin. First the world lock (StoreWorldLockTake): held by a world server in any
   process = nothing is deleted and the failure line is said. Then this computer's saves and records stores of the world
   (StoreWorldDeleteLeftovers: found by the world's id, and those with no id from before world ids), the lock given back, then the
   world's own folder: a being-deleted marker written first, world.txt and then the marker last. While world.txt is there the
   world stays in the list and DELETE WORLD can be pressed again; once it is gone the marker has NEW WORLD on that name and the
   next title-screen start finish the delete. The first file Windows will not remove (another program has it open) stops the
   delete and the status says so; what was deleted before it stays deleted. */
static void PanelDeleteConfirmed()
{
    const coopworld::WorldRow* r = PanelPickedRow();
    g_panelScreen = 1;
    if (r == 0) return;
    const std::string name = r->name, folder = r->folder;   /* copies: the rescan below rebuilds g_worlds */
    if (g_resetProc != 0) { DebugLog("[UI] DELETE WORLD confirmed while a reset runs ('" + name + "') - nothing deleted"); return; }
    if (PanelWorldInUse(folder)) { PanelDeleteRefused(name); return; }
    const std::string path = StoreTopDir() + "\\" + folder;
    std::string worldId;   /* read BEFORE anything is deleted - the saves and records stores that go with the world are found by its id */
    { std::string t; bool up = false; if (PanelReadSmall(path + "\\world.txt", &t)) coopworld::WorldTxtParseId(t, &worldId, &up); }
    const std::string me = StoreWorldPlayerId(folder);   /* read BEFORE anything is deleted: this player's id through the world's aliases.txt */
    void* const lock = StoreWorldLockTake(folder, name);   /* before anything is deleted; held = refused (said in the log) */
    if (lock == 0)
    {
        ::InterlockedIncrement64(&g_worldDeleteFailed);
        PanelScanWorlds();
        PanelSetStatus(coopui::WorldDeleteFailText(name));
        return;
    }
    const DWORD t0 = ::GetTickCount();
    std::string left;
    const int stopped = StoreWorldDeleteLeftovers(name, worldId, me, &left);
    StoreWorldLockGive(lock);   /* before the folder's walk, which deletes the lock file itself */
    DebugLog("[WORLD] delete '" + name + "': " + left);
    int gone = 0;
    std::string failPath;
    unsigned long failErr = 0;
    if (stopped == 0) gone = StoreDeleteTree(path, StoreTopDir(), "[UI] mp3: world '" + name + "': world folder", "world.txt", 1, &failPath, &failErr);
    const DWORD ms = ::GetTickCount() - t0;
    if (stopped != 0 || gone == 0)
    {
        ::InterlockedIncrement64(&g_worldDeleteFailed);
        ErrorLog("[UI] mp3: world '" + name + "' delete STOPPED after " + coopui::PanelNum((long long)ms) + " ms - "
                 + (stopped != 0 ? std::string("at one of its saves or records stores (said above); its folder was not touched")
                                 : "in its folder at '" + failPath + "' (Windows error " + coopui::PanelNum((long long)failErr) + ")")
                 + "; what was deleted before that stays deleted");
        PanelScanWorlds();
        PanelSetStatus(coopui::WorldDeleteFailText(name));
        return;
    }
    ::InterlockedIncrement64(&g_worldsDeleted);
    DebugLog("[UI] mp3: world '" + name + "' deleted for good in " + coopui::PanelNum((long long)ms) + " ms (" + path
             + (gone < 0 ? std::string(" was already gone") : std::string()) + ")");
    g_worldSel.clear();
    PanelScanWorlds();
    PanelSetStatus(coopui::WorldDeletedText(name));
}

/* STOP WORLD? confirmed: stop.request written into the world folder - the kept world server saves, removes the file and ends. Its end
   is the world lock released, seen by PanelKeepCheck on the panel's own refresh; nothing is waited for here. */
static void PanelStopWorldConfirmed()
{
    const coopworld::WorldRow* r = PanelPickedRow();
    g_panelScreen = 1;
    g_worldDlg = 0;
    if (r == 0) return;
    const std::string name = r->name, folder = r->folder;   /* copies: a rescan rebuilds g_worlds */
    std::string tok;
    unsigned int port = 0;
    if (PanelWorldRunningNow(folder, &tok, &port) == 0)
    {
        DebugLog("[UI] STOP WORLD confirmed for '" + name + "', which no longer runs - nothing written");
        PanelScanWorlds();
        PanelSetStatus(keeprun::StoppedText(name));
        return;
    }
    const std::string path = StoreTopDir() + "\\" + folder + "\\" + keeprun::kStopFile;
    HANDLE h = U8CreateFile(path.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE)
    {
        const DWORD e = ::GetLastError();
        ErrorLog("[UI] STOP WORLD '" + name + "': " + path + " could not be written (Windows error " + coopui::PanelNum((long long)e) + ") - the world keeps running");
        return;
    }
    ::CloseHandle(h);
    g_keepStopFolder = folder;
    g_keepStopName = name;
    DebugLog("[UI] STOP WORLD '" + name + "': " + path + " written - its world server saves and ends; the world lock's release is watched on the panel's refresh");
}
/* The panel's refresh (PanelMirror, MAIN THREAD): a stopped world's lock released says "<world>" stopped. and reads the worlds again;
   then the keep-running widgets follow the box, the PASSWORD box and the pick (PanelKeepPush acts only on a change). */
static void PanelKeepCheck(MyGUI::Gui* gui)
{
    if (!g_keepStopFolder.empty() && PanelWorldLockHeld(g_keepStopFolder) == 0)
    {
        const std::string name = g_keepStopName;
        g_keepStopFolder.clear();
        g_keepStopName.clear();
        DebugLog("[UI] STOP WORLD '" + name + "': the world lock is released - its world server has ended");
        PanelScanWorlds();
        PanelSetStatus(keeprun::StoppedText(name));
        if (gui != 0) PanelPushWorlds(gui);
    }
    if (gui != 0) PanelKeepPush(gui);
}

/* T-201 N1 fold - THIS GAME HOSTS A WORLD NOW: a host role that armed, no start failure, no press in progress, a world in use,
   and this computer's world server not stopped on its own (N1 re-check: without that test a dead world server kept the
   menu on HOSTING and a HOST press on the same world only showed HOSTING, so nothing could restart it). */
static bool PanelHostingNow()
{
    return g_pressBusy == 0 && ConfigRole() == kRoleHost && ConfigArmGen() > 0 && !PanelUsedWorld().empty()
        && g_nbState != coopui::kNbStoppedEarly;
}
/* RESET WORLD (HOST GAME) - the world server program splits the picked world (store_main.cpp KeepResetWorld, --reset-world): the world
   as it was is kept whole as "<name> - before reset <n>", the reset world keeps the name with a new id. Lit by coopui::ResetWorldLit:
   a picked world, this game neither hosting nor having opened a world, that world not in use by this game, no reset running.
   The world server is started as a child process with the same --world / --root the HOST press gives it, plus --reset-world (and
   --keep-buildings when the dialog's tick box reads ticked as its RESET WORLD is pressed); it takes the world's lock itself
   (a world server running that world = exit swformat::kServerExitWorldLocked). Its process handle is
   asked each title tick (PanelPollReset) until it has ended; the exit code picks the status line and the world list is read again.
   MAIN THREAD, title pump. */
static int PanelResetLit()
{
    return coopui::ResetWorldLit(g_worldSel.empty() ? 0 : 1, PanelHostingNow() ? 1 : 0, PanelUsedWorld().empty() ? 0 : 1,
                                 PanelWorldInUse(g_worldSel), g_resetProc != 0 ? 1 : 0);
}
/* RESET WORLD?'s keep-buildings tick box as it reads on screen now: 1 ticked, 0 unticked (or no panel, or no such widget). */
static int PanelResetKeepTicked(MyGUI::Gui* gui)
{
    MyGUI::Button* b = gui != 0 ? UiBtn(gui, NM().resetKeepTick) : 0;
    return (b != 0 && b->getStateSelected()) ? 1 : 0;
}
/* Its click: ticked <-> unticked, on that dialog only. */
static void PanelResetKeepToggle(MyGUI::Gui* gui)
{
    if (g_panelScreen != 4 || g_worldDlg != coopui::kWorldDlgReset) return;
    MyGUI::Button* b = gui != 0 ? UiBtn(gui, NM().resetKeepTick) : 0;
    if (b == 0) return;
    b->setStateSelected(!b->getStateSelected());
    DebugLog(std::string("[UI] RESET WORLD? keep players' buildings ") + (b->getStateSelected() ? "ticked" : "unticked"));
}
/* T-1383: a RESET WORLD? tick box (keep-dead, keep-relations): ticked <-> unticked, on that dialog only; read as it shows on screen */
static void PanelResetTickToggle(MyGUI::Gui* gui, const std::string& name, const char* what)
{
    if (g_panelScreen != 4 || g_worldDlg != coopui::kWorldDlgReset) return;
    MyGUI::Button* b = gui != 0 ? UiBtn(gui, name) : 0;
    if (b == 0) return;
    b->setStateSelected(!b->getStateSelected());
    DebugLog(std::string("[UI] RESET WORLD? ") + what + " " + (b->getStateSelected() ? "ticked" : "unticked"));
}
static int PanelResetTicked(MyGUI::Gui* gui, const std::string& name)
{
    MyGUI::Button* b = gui != 0 ? UiBtn(gui, name) : 0;
    return (b != 0 && b->getStateSelected()) ? 1 : 0;
}
/* The button: the confirm dialog - its text above the keep-buildings tick box, the tick box unticked, the last paragraph under it -
   with the old world's name as the world server will pick it (world.txt line 3's count, moved up past a world folder of that name
   already listed). Nothing is changed. */
static void PanelResetPress(MyGUI::Gui* gui)
{
    const coopworld::WorldRow* r = PanelPickedRow();
    if (g_panelScreen != 1 || r == 0) return;
    if (PanelResetLit() == 0) { DebugLog("[UI] RESET WORLD pressed while greyed ('" + r->name + "') - nothing opened"); return; }
    std::string t;
    const unsigned int n = PanelReadSmall(StoreTopDir() + "\\" + r->folder + "\\world.txt", &t) ? worldreset::ResetCountNext(t) : 1u;
    std::vector<std::string> taken;
    for (size_t i = 0; i < g_worlds.size(); ++i) taken.push_back(g_worlds[i].folder);
    std::string oldName = worldreset::ResetOldWorldPick(r->name, n, taken, 0);
    if (oldName.empty()) oldName = worldreset::ResetOldWorldName(r->name, n);
    g_dlgText = coopui::ResetWorldDlgHead(r->name);
    g_dlgTail = coopui::ResetWorldDlgTail(oldName);
    MyGUI::Button* kb = gui != 0 ? UiBtn(gui, NM().resetKeepTick) : 0;
    if (kb != 0) kb->setStateSelected(true);   /* T-1424 (owners 1772 / 1773): ticked each time the dialog opens - a reset keeps what
                                                players built and earned unless the host unticks it */
    kb = gui != 0 ? UiBtn(gui, NM().resetDeadTick) : 0; if (kb != 0) kb->setStateSelected(true);   /* T-1383 / T-1424: all three ticked */
    kb = gui != 0 ? UiBtn(gui, NM().resetRelTick) : 0;  if (kb != 0) kb->setStateSelected(true);
    g_worldDlg = coopui::kWorldDlgReset;
    g_panelScreen = 4;
    DebugLog("[UI] RESET WORLD? opened for '" + r->name + "' (the world as it was would be kept as '" + oldName + "')");
}
/* SAVES (HOST GAME) - THE PICKED WORLD'S SAVES: listed from their notes files, one loaded or deleted. The world server program does both
   (--load-save / --delete-save, under the world's lock), started and watched exactly as RESET WORLD's (g_resetProc, PanelPollReset), so
   everything a reset greys is greyed. MAIN THREAD, title pump; only the listing reads the disk on a thread of its own. */
static int PanelSavesLit() { return saveui::SavesLit(PanelResetLit(), PanelKeepPickRunning(), StoreUpdateBackupBusy(0) != 0 ? 1 : 0); }

/* One listing: filled by its own thread, read by the title tick once `done` is 1. The thread touches nothing else of this file. */
struct SavesRead
{
    std::string worldDir;
    long long gen;
    std::vector<worldsave::SaveRow> rows;
    int folders, noNotes;     /* folders with a save's name; those whose notes could not be read */
    int failed;               /* 1 = an exception stopped it */
    unsigned long ms;
    volatile LONG done;
    SavesRead() : gen(0), folders(0), noNotes(0), failed(0), ms(0), done(0) {}
};
static SavesRead* g_savesReading = 0;      /* at most one at a time */
static long long  g_savesReadGen = 0;      /* the listing wanted last: an older one's answer is dropped and the wanted one started */
static bool SavesReadText(const std::string& path, std::string* out)   /* a whole small file, 256 KB at most */
{
    FILE* f = U8fopen(path.c_str(), "rb");
    if (f == 0) return false;
    out->clear();
    char buf[4096];
    size_t got = 0;
    while (out->size() < 262144 && (got = std::fread(buf, 1, sizeof buf, f)) > 0) out->append(buf, got);
    const bool ok = std::ferror(f) == 0;
    std::fclose(f);
    return ok;
}
static void SavesReadRun(SavesRead* j)
{
    std::string world;
    if (!SavesReadText(j->worldDir + "\\world.txt", &world)) return;   /* no ids to tell this world's saves by: none listed */
    const std::string dir = worldsave::SavesDirFor(j->worldDir);
    std::vector<worldsave::SaveRow> found;
    U8FindData fd;
    HANDLE h = U8FindFirstFile((dir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do
    {
        int kind = 0;
        const std::string name(fd.cFileName);
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || !worldsave::FolderNameParse(name, &kind)) continue;
        ++j->folders;
        worldsave::SaveRow r;
        std::string t;
        r.folder = name;
        if (!SavesReadText(dir + "\\" + name + "\\" + worldsave::kNotesFile, &t) || !worldsave::NotesParse(t, &r.notes)) { ++j->noNotes; continue; }
        found.push_back(r);
    } while (U8FindNextFile(h, &fd));
    ::FindClose(h);
    j->rows = worldsave::ListOf(found, worldsave::WorldIdsOf(world));
}
static DWORD WINAPI SavesReadThread(void* p)
{
    SavesRead* const j = (SavesRead*)p;
    const DWORD t0 = ::GetTickCount();
    try { SavesReadRun(j); }
    catch (...) { j->failed = 1; }
    j->ms = (unsigned long)(::GetTickCount() - t0);
    ::InterlockedExchange(&j->done, 1);   /* the last touch: the title tick owns it from here */
    return 0;
}
/* The saves of g_saveFolder wanted afresh. With a listing still running (another world's, or this one's before a delete) nothing is
   started now: its end starts the wanted one (PanelSavesPoll). */
static void PanelSavesReadStart()
{
    ++g_savesReadGen;
    if (g_savesReading != 0) return;
    SavesRead* const j = new SavesRead();
    j->worldDir = StoreTopDir() + "\\" + g_saveFolder;
    j->gen = g_savesReadGen;
    g_savesReading = j;
    HANDLE t = ::CreateThread(0, 0, SavesReadThread, j, 0, 0);
    if (t != 0) { ::CloseHandle(t); return; }
    ErrorLog("[UI] SAVES: no thread for the listing (Windows error " + coopui::PanelNum((long long)::GetLastError()) + ") - read on the title tick");
    SavesReadThread(j);
}
/* Title tick: a listing that has ended is taken over. 1 = the panel shows something new. */
static int PanelSavesPoll()
{
    if (g_savesReading == 0 || ::InterlockedCompareExchange(&g_savesReading->done, 0, 0) == 0) return 0;
    SavesRead* const j = g_savesReading;
    g_savesReading = 0;
    if (j->gen != g_savesReadGen) { delete j; --g_savesReadGen; PanelSavesReadStart(); return 0; }   /* asked again meanwhile */
    g_saves.swap(j->rows);
    g_saveSel = saveui::PickAfterRead(g_saves, g_saveSel);
    g_saveRead = 1;
    ++g_saveListGen;
    int manual = 0;
    for (size_t i = 0; i < g_saves.size(); ++i) if (g_saves[i].notes.kind == worldsave::kManual) ++manual;
    const std::string line = "[UI] SAVES of '" + g_saveWorld + "' listed: " + coopui::PanelNum((long long)g_saves.size()) + " (" + coopui::PanelNum((long long)manual)
        + " manual) of " + coopui::PanelNum((long long)j->folders) + " save folders in " + worldsave::SavesDirFor(j->worldDir) + ", "
        + coopui::PanelNum((long long)j->noNotes) + " without readable notes, in " + coopui::PanelNum((long long)j->ms) + " ms off the main thread, picked '" + g_saveSel + "'";
    if (j->failed != 0) ErrorLog(line + " - STOPPED by an exception, the list is not whole"); else DebugLog(line);
    delete j;
    return g_panelScreen == coopui::kScreenSaves ? 1 : 0;
}
static void PanelSavesPress()
{
    const coopworld::WorldRow* r = PanelPickedRow();
    if (g_panelScreen != 1 || r == 0) return;
    if (PanelSavesLit() == 0) { DebugLog("[UI] SAVES pressed while greyed ('" + r->name + "') - nothing opened"); return; }
    g_saveFolder = r->folder;
    g_saveWorld = r->name;
    g_saves.clear();
    g_saveSel.clear();
    g_saveSay.clear();
    g_saveRead = 0;
    ++g_saveListGen;
    g_panelScreen = coopui::kScreenSaves;
    DebugLog("[UI] SAVES opened for '" + r->name + "'");
    PanelSavesReadStart();
}
/* The picked row's save with the world still the picked one, or 0 with the reason said in the log. */
static const worldsave::SaveRow* PanelSaveForPress(const char* what)
{
    const coopworld::WorldRow* r = PanelPickedRow();
    const worldsave::SaveRow* s = PanelPickedSave();
    if (r == 0 || r->folder != g_saveFolder || s == 0) { DebugLog(std::string("[UI] ") + what + ": no save of the picked world is picked - nothing done"); return 0; }
    if (PanelSavesLit() == 0) { DebugLog(std::string("[UI] ") + what + " while greyed ('" + r->name + "') - nothing done"); return 0; }
    return s;
}
/* LOAD on the list: the question, with the name the world server will give the world as it is now (worldsave::OldWorldPick over what is
   in the worlds folder now, as the server asks it). */
static void PanelSaveLoadPress()
{
    if (g_panelScreen != coopui::kScreenSaves) return;
    const worldsave::SaveRow* s = PanelSaveForPress("LOAD pressed");
    if (s == 0) return;
    std::vector<std::string> taken;
    U8FindData fd;
    HANDLE h = U8FindFirstFile((StoreTopDir() + "\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do taken.push_back(std::string(fd.cFileName)); while (U8FindNextFile(h, &fd));
        ::FindClose(h);
    }
    const std::string oldName = worldsave::OldWorldPick(g_saveWorld, taken);
    if (oldName.empty())   /* the server has no name either and would refuse (exit code 7) */
    {
        g_saveSay = saveui::LoadLine(g_saveWorld, PanelSaveWhen(*s), 7);
        ErrorLog("[UI] LOAD SAVE: no free name to keep '" + g_saveWorld + "' under - nothing opened");
        return;
    }
    g_dlgText = saveui::LoadQuestion(g_saveWorld, PanelSaveWhen(*s), oldName);
    g_worldDlg = coopui::kWorldDlgLoadSave;
    g_panelScreen = 4;
    DebugLog("[UI] LOAD SAVE opened for '" + g_saveWorld + "', save '" + s->folder + "' (the world as it is would be kept as '" + oldName + "')");
}
static void PanelSaveDeletePress()
{
    if (g_panelScreen != coopui::kScreenSaves) return;
    const worldsave::SaveRow* s = PanelSaveForPress("DELETE pressed");
    if (s == 0) return;
    g_dlgText = saveui::DeleteQuestion(PanelSaveWhen(*s));
    g_worldDlg = coopui::kWorldDlgDeleteSave;
    g_panelScreen = 4;
    DebugLog("[UI] DELETE SAVE opened for '" + g_saveWorld + "', save '" + s->folder + "'");
}
static int PanelSaveDlgUp() { return (g_panelScreen == 4 && (g_worldDlg == coopui::kWorldDlgLoadSave || g_worldDlg == coopui::kWorldDlgDeleteSave)) ? 1 : 0; }
/* The end of a load or a delete. A load leaves the panel on HOST GAME with the loaded world picked (it keeps the world's folder name); a
   delete reads the saves again. A load that stopped between its two renames has left <world>.loading alone in the worlds folder: the
   worlds list, read here, notes the world that was moved away and the next tick starts the world server on it (PanelRenameFinishStart),
   which finishes the load; its outcome is said then. */
static void PanelSaveJobEnd(int job, long long exitCode)
{
    const int out = saveui::LoadOutcome(exitCode);
    const std::string end = (exitCode < 0 ? std::string("the world server was not started")
                             : "the world server ended with exit code " + coopui::PanelNum(exitCode) + " (its own lines are in the world's server log)")
                          + " - " + saveui::OutcomeName(out);
    if (job == 2)
    {
        ::InterlockedIncrement64(out == saveui::kDone ? &g_savesDeleted : &g_saveDeleteFailed);
        const std::string say = saveui::DeleteLine(g_saveJobWhen, exitCode);
        if (g_panelScreen == coopui::kScreenSaves || PanelSaveDlgUp() != 0) g_saveSay = say;
        else if (!say.empty()) PanelSetStatus(say);
        PanelSavesReadStart();
        const std::string line = "[UI] DELETE SAVE '" + g_resetName + "' of " + g_saveJobWhen + ": " + end + " - says '" + say + "'";
        if (out == saveui::kDone) DebugLog(line); else ErrorLog(line);
        return;
    }
    PanelScanWorlds();
    if (out == saveui::kHalfway && !g_renameFinishFolder.empty() && coopworld::WorldNamesCollide(g_renameFinishTo, g_resetName))
    {
        g_saveHalfLoaded = g_resetName;
        ErrorLog("[UI] LOAD SAVE '" + g_resetName + "' of " + g_saveJobWhen + ": " + end + "; it is finished next");
        return;
    }
    ::InterlockedIncrement64(out == saveui::kDone ? &g_savesLoaded : &g_saveLoadFailed);
    g_resetSay = saveui::LoadLine(g_resetName, g_saveJobWhen, exitCode);
    PanelSetStatus(g_resetSay);
    const std::string line = "[UI] LOAD SAVE '" + g_resetName + "' of " + g_saveJobWhen + ": " + end + " - picked world '" + g_worldSel + "', status '" + g_resetSay + "'";
    if (out == saveui::kDone) DebugLog(line); else ErrorLog(line);
}
static bool PanelWorldServerMode(const coopworld::WorldRow* r, const char* what, const std::wstring& tail, const std::string& tailSaid,
                                 const std::string& pidSaid);
/* The questions' LOAD and DELETE. */
static void PanelSaveConfirmed()
{
    const int job = g_worldDlg == coopui::kWorldDlgLoadSave ? 1 : 2;
    const char* const what = job == 1 ? "LOAD SAVE" : "DELETE SAVE";
    g_panelScreen = coopui::kScreenSaves;
    g_worldDlg = 0;
    const worldsave::SaveRow* s = PanelSaveForPress(job == 1 ? "LOAD SAVE confirmed" : "DELETE SAVE confirmed");
    if (s == 0) return;
    const coopworld::WorldRow* r = PanelPickedRow();
    const char* const arg = job == 1 ? worldsave::kArgLoad : worldsave::kArgDelete;
    const std::string tail = std::string(" ") + arg + " \"" + s->folder + "\"";
    g_resetName = r->name;
    g_saveJobWhen = PanelSaveWhen(*s);
    if (job == 1) g_panelScreen = 1;
    if (!PanelWorldServerMode(r, what, U8W(tail.c_str()), tail, std::string())) { PanelSaveJobEnd(job, -1); return; }
    g_saveJob = job;
    if (job == 1) { g_resetSay = coopui::ProfLoadingText(r->name); PanelSetStatus(g_resetSay); }
    else g_saveSay.clear();   /* a delete says nothing while it runs */
}
/* The reset's end: its status line, the world list read again (both worlds listed after a split). exitCode -1 = not started; the
   world server's own code is its DWORD as it is (a crash code such as 0xC0000005 is 3221225477, never negative). */
static void PanelResetEnd(long long exitCode)
{
    if (exitCode == 0) ::InterlockedIncrement64(&g_worldsReset); else ::InterlockedIncrement64(&g_worldResetFailed);
    PanelScanWorlds();
    g_resetSay = coopui::ResetWorldOutcomeText(g_resetName, exitCode);
    PanelSetStatus(g_resetSay);
    const std::string line = "[UI] RESET WORLD '" + g_resetName + "': " + (exitCode < 0 ? std::string("the world server was not started")
                             : "the world server's --reset-world ended with exit code " + coopui::PanelNum(exitCode)
                               + " (its own 'reset:' lines are in the world's server log)") + " - status '" + g_resetSay + "'";
    if (exitCode == 0) DebugLog(line); else ErrorLog(line);
}
/* The world server started on the picked world in one of its run-and-end modes (--reset-world; T-1505 --rename-world): a child process
   with the same --world / --root the HOST press gives it, then `tail`; it takes the world's lock itself. Its process handle is
   g_resetProc, asked each title tick (PanelPollReset). what = the button's name for the log; tailSaid / pidSaid = the tail and its
   settings as the log line says them. False = not started (its line says why). */
static bool PanelWorldServerMode(const coopworld::WorldRow* r, const char* what, const std::wstring& tail, const std::string& tailSaid,
                                 const std::string& pidSaid)
{
    const std::string head = std::string("[UI] ") + what + " '" + r->name + "': ";
    if (coopworld::WorldFolderName(r->name) != r->folder)
    {
        ErrorLog(head + "its folder '" + r->folder + "' is not the one --world names - nothing started");
        return false;
    }
    const std::string exe = PathNextToDll(swnames::kServerExe);
    if (U8GetFileAttributes(exe.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        ErrorLog(head + "there is no world server program at " + exe + " - nothing started");
        return false;
    }
    std::string dir = PathNextToDll("");
    if (!dir.empty() && (dir[dir.size() - 1] == '\\' || dir[dir.size() - 1] == '/')) dir.erase(dir.size() - 1);
    const std::string root = StoreTopDir();
    const std::wstring wExe = U8W(exe.c_str()), wDir = U8W(dir.c_str()), wWorld = U8W(r->name.c_str()), wRoot = U8W(root.c_str());
    wchar_t cmd[1024];   /* CreateProcessW writes into its command line: never a literal or a c_str() */
    const int cmdLen = _snwprintf(cmd, sizeof(cmd) / sizeof(cmd[0]) - 1, L"\"%ls\" --world \"%ls\" --root \"%ls\"%ls",
                                  wExe.c_str(), wWorld.c_str(), wRoot.c_str(), tail.c_str());
    cmd[sizeof(cmd) / sizeof(cmd[0]) - 1] = 0;
    if (cmdLen < 0)
    {
        ErrorLog(head + "the world server's command line does not fit 1024 characters - nothing started");
        return false;
    }
    STARTUPINFOW si;
    ::ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    ::ZeroMemory(&pi, sizeof pi);
    if (::CreateProcessW(wExe.c_str(), cmd, 0, 0, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS, 0, wDir.c_str(), &si, &pi) == FALSE)
    {
        const DWORD e = ::GetLastError();
        ErrorLog(head + "CreateProcess for the world server FAILED, Windows error " + coopui::PanelNum((long long)e) + " - nothing started");
        return false;
    }
    ::CloseHandle(pi.hThread);
    g_resetProc = pi.hProcess;
    g_resetLastPollMs = ::GetTickCount();
    DebugLog(head + "the world server runs (pid " + coopui::PanelNum((long long)pi.dwProcessId) + pidSaid + "): " + exe
             + " --world \"" + r->name + "\" --root \"" + root + "\"" + tailSaid);
    return true;
}
/* The dialog's RESET WORLD: the world server started on the picked world with --reset-world, and --keep-buildings when the dialog's
   tick box reads ticked as RESET WORLD is pressed (read from the widget here, not from anything kept earlier). */
static void PanelResetConfirmed(MyGUI::Gui* gui)
{
    const int keep = PanelResetKeepTicked(gui);
    const int keepDead = PanelResetTicked(gui, NM().resetDeadTick), keepRel = PanelResetTicked(gui, NM().resetRelTick);   /* T-1383 */
    if (gui == 0) { DebugLog("[UI] RESET WORLD confirmed with no panel to read the keep-buildings tick box from - nothing started"); g_panelScreen = 1; g_worldDlg = 0; return; }
    const coopworld::WorldRow* r = PanelPickedRow();
    g_panelScreen = 1;
    g_worldDlg = 0;
    if (r == 0) return;
    if (PanelResetLit() == 0) { DebugLog("[UI] RESET WORLD confirmed while greyed ('" + r->name + "') - nothing started"); return; }
    g_resetName = r->name;
    const std::wstring tail = std::wstring(L" --reset-world") + (keep != 0 ? L" --keep-buildings" : L"")
                            + (keepDead != 0 ? L" --keep-dead" : L"") + (keepRel != 0 ? L" --keep-relations" : L"");   /* T-1383: worldhist::kArgKeepDead / kArgKeepRelations */
    const std::string tailSaid = std::string(" --reset-world") + (keep != 0 ? " --keep-buildings" : "") + (keepDead != 0 ? " --keep-dead" : "")
                               + (keepRel != 0 ? " --keep-relations" : "");
    const std::string pidSaid = std::string(", keep=") + (keep != 0 ? "1" : "0") + " keepDead=" + (keepDead != 0 ? "1" : "0")
                              + " keepRelations=" + (keepRel != 0 ? "1" : "0");
    if (!PanelWorldServerMode(r, "RESET WORLD", tail, tailSaid, pidSaid)) { PanelResetEnd(-1); return; }
    g_resetRename = false;
    g_resetSay = coopui::ResetWorldBusyText(r->name);
    PanelSetStatus(g_resetSay);
}
/* T-1505 RENAME WORLD (HOST GAME; the approved page, decision 1954): NEW WORLD's dialog in its rename mode - titled RENAME WORLD, its
   WORLD NAME box (NEW WORLD's, 48 characters) filled with the picked world's name, RENAME and CANCEL. Lit by RESET WORLD's rule
   (PanelResetLit); while it runs, everything a reset greys is greyed (g_resetProc). The press changes nothing. */
static std::string g_renameFolder;   /* the world the dialog was opened for (its folder) */
/* T-1505 fold: A RENAME THAT STOPPED HALF-WAY IS FINISHED ONCE THE HOST GAME LIST HAS BEEN READ. Each read of the list (PanelScanWorlds:
   HOST GAME opened, and after each NEW WORLD, DELETE WORLD, RESET WORLD and RENAME WORLD) notes a folder whose world.txt names a world
   with no folder of its own (coopworld::WorldRenameUnfinished); the next title tick with no reset or rename running (PanelPollReset)
   starts the world server's --rename-world with that name on it - the same command's resume (store_main.cpp KeepRenameWorld: under the
   world's lock, only the folder rename left). Once per reading of the list by the player, never a loop; its end (PanelRenameEnd) reads the list
   again, the world back in it, and says nothing to the player (the log does). */
static bool g_renameFinishing = false;               /* g_resetProc finishes a rename that stopped half-way */
static std::vector<std::string> g_renameFinishTried;         /* the folders a finish was started for; one that failed is taken out again (PanelRenameEnd) */
static bool PanelRenameFinishTried(const std::string& lf)
{
    for (size_t i = 0; i < g_renameFinishTried.size(); ++i) if (g_renameFinishTried[i] == lf) return true;
    return false;
}
static void PanelRenameFinishLook(const std::vector<coopworld::WorldFolderInput>& in)
{
    if (!g_renameFinishFolder.empty()) return;
    std::vector<std::string> folders;
    for (size_t i = 0; i < in.size(); ++i) folders.push_back(in[i].folder);
    for (size_t i = 0; i < in.size(); ++i)
    {
        std::string to;
        if (!coopworld::WorldRenameUnfinished(in[i].folder, in[i].worldTxt, folders, &to)) continue;
        const std::string lf = coopcfg::CfgLower(in[i].folder);
        if (PanelRenameFinishTried(lf)) continue;
        g_renameFinishFolder = lf;
        g_renameFinishTo = to;
        DebugLog("[UI] RENAME WORLD: folder '" + lf + "' has a world.txt naming '" + to + "' and no folder of that name - a rename that stopped"
                 " half-way; it is finished next");
        return;
    }
}
/* Title tick, no reset or rename running: the noted finish started. 1 = started (the panel is pushed: the world buttons grey). */
static int PanelRenameFinishStart()
{
    if (g_resetProc != 0 || g_renameFinishFolder.empty()) return 0;
    const std::string lf = g_renameFinishFolder, to = g_renameFinishTo;
    g_renameFinishFolder.clear(); g_renameFinishTo.clear();
    if (PanelRenameFinishTried(lf)) return 0;
    g_renameFinishTried.push_back(lf);
    coopworld::WorldRow r;
    r.name = lf; r.folder = lf; r.lastPlayedUnix = 0;   /* --world names the folder as it is */
    g_resetName = lf;
    g_renameTo = to;
    if (!PanelWorldServerMode(&r, "RENAME WORLD (finishing)", L" --rename-world \"" + U8W(to.c_str()) + L"\"", " --rename-world \"" + to + "\"",
                              std::string()))
    {
        if (g_saveHalfLoaded.empty()) return 0;
        ::InterlockedIncrement64(&g_saveLoadFailed);
        g_resetSay = saveui::LoadLine(g_saveHalfLoaded, g_saveJobWhen, -1);
        PanelSetStatus(g_resetSay);
        g_saveHalfLoaded.clear();
        return 1;
    }
    g_resetRename = true;
    g_renameFinishing = true;
    return 1;
}
static void PanelRenamePress()
{
    const coopworld::WorldRow* r = PanelPickedRow();
    if (g_panelScreen != 1 || r == 0) return;
    if (PanelResetLit() == 0) { DebugLog("[UI] RENAME WORLD pressed while greyed ('" + r->name + "') - nothing opened"); return; }
    g_renameFolder = r->folder;
    g_fNewWorld = r->name;
    g_dlgText.clear();
    g_worldDlg = coopui::kWorldDlgRename;
    g_panelScreen = 3;
    DebugLog("[UI] RENAME WORLD opened for '" + r->name + "'");
}
/* The rename's end. 0: the world list read again with the world still picked under its new name; the HOST GAME settings and the
   panel's world follow it when they named it (ConfigRenameWorld). swformat::kServerExitWorldLocked (a world server holds the world's
   lock, or a program has a file in its folder open): RESET WORLD's files-in-use line with "rename". Any other code (a refusal, a
   failed write, a crash code, -1 = not started) is said in the log. */
static void PanelRenameEnd(long long exitCode)
{
    g_resetRename = false;
    const bool finishing = g_renameFinishing;
    g_renameFinishing = false;
    std::string cfgSaid;
    if (exitCode == 0)
    {
        if (!finishing) g_worldSel = coopworld::WorldFolderName(g_renameTo);   /* PanelScanWorlds keeps a pick it lists */
        if (coopworld::WorldNamesCollide(g_fWorld, g_resetName)) g_fWorld = g_renameTo;
        std::string err;
        if (ConfigRenameWorld(g_resetName, g_renameTo, &err)) cfgSaid = "; the HOST GAME settings now name '" + g_renameTo + "'";
    }
    if (finishing && !g_saveHalfLoaded.empty())   /* it finished a load: the loaded world picked, the load's own line said */
    {
        const long long code = saveui::FinishedCode(exitCode, U8GetFileAttributes((StoreTopDir() + "\\" + g_resetName).c_str()) != INVALID_FILE_ATTRIBUTES);
        if (exitCode == 0) g_worldSel = coopworld::WorldFolderName(g_renameTo);
        ::InterlockedIncrement64(code == 0 ? &g_savesLoaded : &g_saveLoadFailed);
        g_resetSay = saveui::LoadLine(g_saveHalfLoaded, g_saveJobWhen, code);
        PanelSetStatus(g_resetSay);
        DebugLog("[UI] LOAD SAVE '" + g_saveHalfLoaded + "': the load that stopped half-way " + (code == 0 ? "is finished" : "could not be finished") + " - status '" + g_resetSay + "'");
        g_saveHalfLoaded.clear();
    }
    PanelScanWorlds();
    if (finishing && exitCode != 0 && !g_renameFinishTried.empty()) g_renameFinishTried.pop_back();   /* this one, the last started: tried again when the list is read next */
    const std::string say = finishing ? std::string() : coopui::RenameWorldOutcomeText(g_resetName, exitCode);   /* a finish nobody pressed says nothing */
    if (!say.empty()) PanelSetStatus(say);
    const std::string line = "[UI] RENAME WORLD " + std::string(finishing ? "(finishing a rename that stopped half-way) " : "") + "'" + g_resetName
                             + "' to '" + g_renameTo + "': "
                             + (exitCode < 0 ? std::string("the world server was not started")
                                             : "the world server's --rename-world ended with exit code " + coopui::PanelNum(exitCode)
                                               + " (its own 'rename:' lines are in the world's server log)") + cfgSaid;
    if (exitCode == 0) DebugLog(line); else ErrorLog(line);
}
/* The dialog's RENAME: NEW WORLD's name checks (coopworld::WorldRenameCheck) - a name refused or another world's keeps the dialog open
   and says why; the name exactly as it is closes it and changes nothing; a change of capital letters only is a rename. The rename is the
   world server's --rename-world on the picked world (store_main.cpp KeepRenameWorld: under the world's lock, with the reset's steps). */
static void PanelRenameConfirmed()
{
    const std::string name = coopcfg::CfgTrim(g_fNewWorld);
    const coopworld::WorldRow* r = PanelPickedRow();
    if (r == 0 || r->folder != g_renameFolder)
    {
        DebugLog("[UI] RENAME WORLD confirmed but the world it was opened for is not picked - nothing renamed");
        g_panelScreen = 1; g_worldDlg = 0;
        return;
    }
    std::vector<std::string> others;
    for (size_t i = 0; i < g_worlds.size(); ++i) if (g_worlds[i].folder != r->folder) others.push_back(g_worlds[i].name);
    std::string why; size_t at = 0;
    const int v = coopworld::WorldRenameCheck(r->name, name, others, &why, &at);
    if (v == coopworld::kRenameBad) { g_dlgText = why; return; }   /* the dialog stays open and says why, as NEW WORLD's */
    if (v == coopworld::kRenameTaken) { g_dlgText = coopui::RenameWorldTakenText(others[at]); return; }
    g_panelScreen = 1;
    g_worldDlg = 0;
    if (v == coopworld::kRenameSame) { DebugLog("[UI] RENAME WORLD '" + r->name + "': the name is unchanged - nothing to do"); return; }
    if (PanelResetLit() == 0) { DebugLog("[UI] RENAME WORLD confirmed while greyed ('" + r->name + "') - nothing started"); return; }
    g_resetName = r->name;
    g_renameTo = name;
    const std::wstring tail = L" --rename-world \"" + U8W(name.c_str()) + L"\"";
    if (!PanelWorldServerMode(r, "RENAME WORLD", tail, " --rename-world \"" + name + "\"",
                              v == coopworld::kRenameCaseOnly ? std::string(", capital letters only") : std::string()))
    { PanelRenameEnd(-1); return; }
    g_resetRename = true;
}
/* Title tick: has the reset's world server ended? Asked at most every kPanelStatusMs (a cost throttle, as PanelPollNotebook's); its
   end is the process handle signalled, never a time. 1 = it ended now (the panel is pushed). */
static int PanelPollReset()
{
    if (g_resetProc == 0) return PanelRenameFinishStart();   /* T-1505 fold */
    const DWORD nowMs = ::GetTickCount();
    if ((DWORD)(nowMs - g_resetLastPollMs) < kPanelStatusMs) return 0;
    g_resetLastPollMs = nowMs;
    if (::WaitForSingleObject(g_resetProc, 0) != WAIT_OBJECT_0) return 0;
    DWORD code = 0;
    const long long exitCode = ::GetExitCodeProcess(g_resetProc, &code) != 0 ? (long long)code : -1;   /* the DWORD as it is */
    ::CloseHandle(g_resetProc);
    g_resetProc = 0;
    const int saveJob = g_saveJob;
    g_saveJob = 0;
    if (saveJob != 0) PanelSaveJobEnd(saveJob, exitCode);
    else if (g_resetRename) PanelRenameEnd(exitCode); else PanelResetEnd(exitCode);   /* T-1505: the same world server, run to rename */
    return 1;
}

/* T-201 N1 - THE PRESS: begin, cancel, and the per-tick verdict (coopui::PressVerdictOf - pure, swept offline). */
static std::string g_pressTyped;   /* the JOIN in progress: the ADDRESS box as the player left it ("" = a friend's game, or HOST) */
static void PressBegin(int mode, const std::string& world, const std::string& addr)
{
    g_pressTyped = (mode == 2 && g_friendJoinId == 0) ? coopcfg::CfgTrim(g_fJoinAddr) : std::string();
    g_pressBusy = mode;
    g_pressAtMs = ::GetTickCount();
    startprog::WatchStart(&g_pressWatch, (unsigned)g_pressAtMs);   /* T-1403: no progress read yet = not moved since the press */
    g_pressProgReadMs = 0; g_pressProgStep.clear(); g_pressProgTenth = -1; g_pressProgLine.clear();
    g_pressLinkedAtMs = 0;
    g_pressArmGen = ConfigArmGen();
    g_pressBoxReturn = 0;
    g_profPrefillDone = 0;   /* T-201 PP6' */
    ::InterlockedIncrement64(&g_pressStarted);
    PanelSetStatus(PanelPressLine(mode, world, addr));   /* a friend's game: "Connecting..." */
    if (mode == 1)
        DebugLog("[UI] HOST pressed - starting \"" + world + "\" on port " + coopcfg::CfgTrim(g_fPort) + "; the links open on the next title tick");
    else
        DebugLog("[UI] JOIN pressed - connecting to " + relaybridge::AddrForLog(addr) + "; the links open on the next title tick");
}
static void PressCancel(const char* how)
{
    const int mode = g_pressBusy;
    g_pressBusy = 0;
    g_pressWaitStop = 0;
    g_pressKeepFolder.clear(); g_pressKeepToken.clear();   /* T-1254 B1 */
    ::InterlockedIncrement64(&g_pressCancelled);
    DebugLog(std::string("[UI] CANCEL (") + how + ") - the " + (mode == 1 ? "HOST" : "JOIN") + " in progress is stopped after "
             + coopui::PanelNum((long long)(DWORD)(::GetTickCount() - g_pressAtMs)) + " ms; back to the screen's opening line");
    if (mode == 1) HostLeave("CANCEL on HOST GAME"); else ConfigLeave("CANCEL on JOIN GAME");
    PanelIntro();
}
/* T-1403 (owner 1755 a / 1756 a): HOST's read of the world server's start-up progress file - at most every 250 ms; ms since it last
   moved (since the press when none was read). The status line takes the walk's counts (startprog::StatusWithCounts); *pushed = 1
   when it changed. One [UI] line per step, one per tenth of the record walk. */
static unsigned PressHostProgress(DWORD now, int* pushed)
{
    startprog::Row row;
    bool have = false;
    bool gone = false;   /* review fold: the file is not there (removed at "listening"); a torn read or a sharing clash is not "gone" */
    if (!g_nbProgressPath.empty() && g_nbPid != 0 && (g_pressProgReadMs == 0 || (DWORD)(now - g_pressProgReadMs) >= 250))
    {
        g_pressProgReadMs = (now != 0) ? now : 1;
        HANDLE h = U8CreateFile(g_nbProgressPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
        if (h != INVALID_HANDLE_VALUE)
        {
            char buf[512]; DWORD got = 0;
            const BOOL ok = ::ReadFile(h, buf, sizeof(buf) - 1, &got, 0);
            ::CloseHandle(h);
            have = ok != FALSE && startprog::Parse(std::string(buf, got), &row) && startprog::RowIsOurs(row, (unsigned long)g_nbPid);
        }
        else
        {
            const DWORD e = ::GetLastError();
            gone = (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND);
        }
    }
    if (gone)
    {
        if (g_pressWatch.seen != 0 && g_pressWatch.key != "gone")
        {
            const int running = PanelNotebookRunningPort() != 0 ? 1 : 0;
            DebugLog("[UI] HOST: the world server's start-up progress file is gone after " + coopui::PanelNum((long long)(DWORD)(now - g_pressAtMs))
                     + " ms (last step '" + g_pressProgStep + "') - waiting for the world's answer" + (running ? std::string() : std::string(" (its process has ended: no listening)")));
            /* T2520: the press's dial may have given up (ENet's ~31.5 s). Review fold: the server removes the file on its early exits too - only a
               server still running is listening (a removal in the instant before an early exit can still pass: its dial then meets no port) */
            if (startprog::ListeningOf(g_pressWatch.seen, g_pressWatch.key == "gone" ? 1 : 0, running)) ConfigHostStartListening("its start-up progress file is gone");
        }
        startprog::WatchGone(&g_pressWatch, (unsigned)now);
        if (!g_pressProgLine.empty())   /* the counts come down: the plain line, as the press showed it */
        {
            g_pressProgLine.clear();
            PanelSetStatus(PanelPressLine(1, g_fWorld, std::string()));
            if (pushed) *pushed = 1;
        }
    }
    const unsigned still = startprog::WatchStill(&g_pressWatch, have, row, (unsigned)now);
    if (have)
    {
        const std::string ms = coopui::PanelNum((long long)(DWORD)(now - g_pressAtMs));
        if (row.step != g_pressProgStep)
        {
            g_pressProgStep = row.step; g_pressProgTenth = -1;
            DebugLog("[UI] HOST: the world server's start-up step '" + row.step + "' after " + ms + " ms"
                     + (row.m > 0 ? " (" + coopui::PanelNum(row.n) + " / " + coopui::PanelNum(row.m) + ")" : std::string()));
        }
        if (row.step == startprog::kStepRecords && row.m > 0)
        {
            const int t = startprog::TenthOf(row.n, row.m);
            if (t > g_pressProgTenth)
            {
                g_pressProgTenth = t;
                DebugLog("[UI] HOST: the world server has gone through " + coopui::PanelNum(row.n) + " / " + coopui::PanelNum(row.m) + " records after " + ms + " ms");
            }
        }
        const std::string line = row.step == startprog::kStepBackup && row.m > 0   /* the world server makes the copy itself (no HOST press made it) */
            ? upbackup::PercentLine(upbackup::kSideHost, upbackup::PercentOf((unsigned long long)row.n, (unsigned long long)row.m))
            : startprog::StatusWithCounts(PanelPressLine(1, g_fWorld, std::string()), true, row);
        if (line != g_pressProgLine && !(g_pressProgLine.empty() && line == PanelPressLine(1, g_fWorld, std::string())))
        {
            g_pressProgLine = line;
            PanelSetStatus(line);
            if (pushed) *pushed = 1;
        }
    }
    return still;
}
/* Title pump, every tick while a press is in progress. 1 = the screen changed and wants a push. */
static int PressTick()
{
    if (g_pressBusy == 0) return 0;
    /* T-201 N1 fold (finding 2): whatever took the panel down - X, Escape, MULTIPLAYER or the engine's own close
       (UiCloseFromEngine) - a press with the panel no longer wanted is cancelled here, the one place every route passes. */
    if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) == 0) { PressCancel("the panel was closed"); return 0; }
    if (g_pressWaitStop != 0)   /* the press waits for the world server this game is stopping (PanelGo) - asked every tick */
    {
        if (g_nbStopping != 0) return 0;
        g_pressWaitStop = 0;
        g_pressBusy = 0;
        DebugLog("[UI] the world server this game was stopping has ended after " + coopui::PanelNum((long long)(DWORD)(::GetTickCount() - g_pressAtMs))
                 + " ms - the press goes on");
        PanelGo();
        return 1;
    }
    const DWORD now = ::GetTickCount();
    coopui::PressFacts p;
    p.mode            = (g_pressBusy == 1) ? 0 : 1;
    p.armed           = (ConfigArmGen() != g_pressArmGen) ? 1 : 0;
    p.nbState         = g_nbState;
    p.nbExit          = g_nbExitCode;
    p.nbPort          = g_nbPort;
    p.port            = (int)ConfigHostPort();
    p.worldLinked     = StoreLinkConnected() ? 1 : 0;   /* JOIN goes through the world server alone; linked before its WELCOME, which the profile lobby holds back */
    p.notebookUp      = (StoreWelcomedThisLink() != 0 && StoreLinkIsUp()) ? 1 : 0;
    p.dials           = ConfigDialCount();
    p.dialCap         = ConfigDialCap();
    p.lookupFailed    = ConfigJoinLookupError() != 0 ? 1 : 0;   /* this press's first dial only: a re-dial never sets it */
    p.typedAddr       = g_pressTyped;
    p.refusal         = StoreRefusedReason();
    p.versionText     = StoreModVersionRefusal();   /* T-1578: refusal 17's sentence */
    p.wrongWorld      = StoreWrongWorldRefusal(&p.openedWorld, &p.theirWorld);   /* T-201 N1 fold */
    p.lobbyGen        = StoreLobbyAnswerGen();   /* T552: the world's profile lobby answer counts as its answer (read before the generation) */
    p.linkGen         = StoreLinkGen();
    long long modsSeq = 0;
    const std::string mods = StoreModsRefusal(&modsSeq);
    if (p.mode == 1 && p.worldLinked != 0 && g_pressLinkedAtMs == 0)
    {
        g_pressLinkedAtMs = (now != 0) ? now : 1;
        DebugLog("[UI] JOIN - the world server's link came up after " + coopui::PanelNum((long long)(DWORD)(now - g_pressAtMs))
                 + " ms; waiting for its WELCOME or profile lobby");
        if (g_friendJoinId != 0) PanelSetStatus("Connected. Joining world...");   /* a friend's game: its second line */
    }
    p.elapsedMs = (unsigned)(DWORD)(now - g_pressAtMs);
    p.linkedMs  = (g_pressLinkedAtMs != 0) ? (unsigned)(DWORD)(now - g_pressLinkedAtMs) : 0u;
    int progPushed = 0;
    p.stillMs   = (p.mode == 0) ? PressHostProgress(now, &progPushed) : 0u;   /* T-1403 */
    std::string box;
    const int v = coopui::PressVerdictOf(p, mods, &box);
    if (v == coopui::kPressWait) return progPushed;
    if (p.mode == 0 && v == coopui::kPressFailed && box == coopui::kPressHostLateText)
        DebugLog("[UI] HOST: the world server's start-up progress did not move for " + coopui::PanelNum((long long)p.stillMs) + " ms"
                 + (g_pressWatch.seen != 0 ? " (last step '" + g_pressProgStep + "')" : std::string(" (no progress read since the press)"))
                 + " - the late box");
    const int mode = g_pressBusy;
    g_pressBusy = 0;
    const std::string what = (mode == 1) ? "HOST" : "JOIN";
    const std::string ms = coopui::PanelNum((long long)p.elapsedMs);
    if (v == coopui::kPressDone)
    {
        ::InterlockedIncrement64(&g_pressDone);
        DebugLog("[UI] " + what + " done after " + ms + " ms - "
                 + (mode == 1 ? "hosting \"" + g_fWorld + "\" on port " + coopui::PanelNum((long long)p.port) + "; the world answered"
                              : std::string("in the host's world: the world server answered"))
                 + (p.notebookUp != 0 ? std::string(" (WELCOME)")
                                      : " with its profile lobby on link generation " + coopui::PanelNum((long long)p.linkGen) + " - the WELCOME follows a profile pick"));
        g_pressKeepFolder.clear(); g_pressKeepToken.clear();   /* T-1254 B1 */
        g_adminJoinPending = 0;   /* T-247: JOIN AS ADMIN's password stays with store.cpp until the world server's RESULT, or its standing at the WELCOME without a login, or a leave (review fold FIX 1) */
        if (mode == 1) { g_fHostPw.clear(); g_hostPwShown = 0; }   /* T-290: hosting started - the box empties (store.cpp keeps this hosting's password) */
        if (mode == 1 && !g_pressProgLine.empty()) { g_pressProgLine.clear(); PanelSetStatus(PanelPressLine(1, g_fWorld, std::string())); }   /* T-1403 review fold: no counts left up */
        if (mode == 1) LoadBegin(1);   /* T-201 PP6': no HOSTING screen - Starting "<world>"... stays up while the profile is picked and admitted */
        if (mode == 2) PanelSetStatus(std::string());   /* T-201 N1 fold (finding 5): Connecting comes down, CANCEL is BACK again, JOIN greys while linked (PanelPush); PROFILES follows when its list arrives */
        return 1;
    }
    ::InterlockedIncrement64(&g_pressFailed);
    /* T-1254 B1: HOST on a world running now answered with the version refusal - an older version's world server runs it (0.4.0 kept
       worlds write the same host.key); that run is marked (keeprun::OlderRunningMark). T-1578 review fold 2: when the refusal names the
       world server's mod version (reason 17, or a 215+ protocol refusal) and it is above this game's, the run is a NEWER version's - not
       marked older. */
    unsigned refusedWorldVer = 0;
    const int worldNewer = (StoreRefusedWorldModVersion(&refusedWorldVer) != 0 && refusedWorldVer > modversion::Packed()) ? 1 : 0;
    if (mode == 1 && worldNewer != 0 && !g_pressKeepFolder.empty() && coopui::RefusalIsVersion(p.refusal))
        DebugLog("[UI] HOST on '" + g_pressKeepFolder + "', running now, was refused by a NEWER mod version's world server ("
                 + coopstore::ModVersionText(refusedWorldVer) + ", this game " + std::string(modversion::kName) + ") - not marked as an older version's run");
    if (mode == 1 && keeprun::OlderRunningMark(g_pressKeepFolder.empty() ? 0 : 1, coopui::RefusalIsVersion(p.refusal) ? 1 : 0, worldNewer) != 0)
    {
        g_keepOlderFolder = g_pressKeepFolder; g_keepOlderToken = g_pressKeepToken;
        DebugLog("[UI] HOST on '" + g_keepOlderFolder + "', running now, was answered with the version refusal (" + coopui::PanelNum((long long)p.refusal)
                 + ") - an older version's world server runs it; while this run is picked HOST writes no password line into its rules.txt and HOST GAME says so");
    }
    g_pressKeepFolder.clear(); g_pressKeepToken.clear();
    const bool modsJoin = (p.mode == 1 && p.refusal == 5);   /* coopstore::kRefuseMods: turned away under DIFFERENT MODS Rejected */
    const bool adminRetry = g_adminJoinPending != 0;   /* owner 1703: the answer is to JOIN AS ADMIN's JOIN */
    if (g_adminJoinPending != 0)
    {   /* T-247 (owner 1692): the answer to JOIN AS ADMIN's JOIN - a wrong admin password (or the lockout) keeps the box, with its line */
        g_adminJoinPending = 0;
        SetJoinAdminPassword(std::string());
        if (modsJoin && StoreModsRefusalLoginWrong() != 0)
        {   /* T-247 review fold (FIX 2): during the login lockout the box says what /login says - the wait (adminwords::LockedLine) */
            const unsigned lockWait = StoreModsRefusalLockWait();
            DebugLog("[UI] JOIN AS ADMIN refused after " + ms + " ms - " + (lockWait != 0 ? "the login lockout holds (" + coopui::PanelNum((long long)lockWait) + " s);"
                     " the JOIN AS ADMIN box again with /login's lockout line" : std::string("the world server did not take the admin password;"
                     " the JOIN AS ADMIN box again with its wrong-password line")));
            ConfigLeave("a failed JOIN AS ADMIN");
            g_fJoinPw.clear();
            g_dlgText = lockWait != 0 ? adminwords::LockedLine(lockWait) : std::string(coopmods::kModsAdminWrongLine);
            g_pwAdmin = 1;
            g_panelMode = 1;
            g_panelScreen = 8;
            g_pwFocusWanted = 1;
            return 1;
        }
    }
    {   /* T-290: a JOIN refused because the world needs a password (8) or the one given was wrong (9) shows PASSWORD REQUIRED in place
           of the CAN'T JOIN box - the join is left as for any failure, and that screen's JOIN makes JOIN GAME's press again */
        const int ask = coopui::PressPasswordAsk(p.mode, p.refusal);
        if (ask != 0)
        {
            DebugLog("[UI] JOIN refused after " + ms + " ms - " + (ask == 2 ? "the password was wrong" : "the world needs a password")
                     + "; PASSWORD REQUIRED shown in place of the CAN'T JOIN box");
            ConfigLeave("a failed JOIN");
            g_fJoinPw.clear();
            g_dlgText = coopui::PressPasswordLine(ask);
            g_pwAdmin = 0;
            g_panelMode = 1;
            g_panelScreen = 8;
            g_pwFocusWanted = 1;   /* the PASSWORD box selected (PanelPwFocusTick) */
            return 1;
        }
    }
    if (p.mode == 1 && p.lookupFailed != 0 && box == coopui::PressCantFindText(p.typedAddr))
        DebugLog("[UI] JOIN: the typed address could not be looked up (Windows error " + coopui::PanelNum((long long)ConfigJoinLookupError())
                 + ") - the press ends after " + coopui::PanelNum(p.dials) + " re-dials and the CAN'T JOIN box is shown for it");
    ErrorLog("[UI] " + what + " FAILED after " + ms + " ms - the " + coopui::PressBoxTitle(p.mode) + " box: " + box);
    if (mode == 1) HostLeave("a failed HOST"); else ConfigLeave("a failed JOIN");
    ::InterlockedExchange(&g_panelWanted, 0);   /* the box shows once the panel is down; its OK brings the screen back */
    if (modsJoin)
    {   /* T-247 (version 3 section 4): titled MODS DON'T MATCH, with JOIN AS ADMIN beside OK. An order-only refusal (coopmods::ModsOrderOnly)
           gets T-1375's PUT MY MODS IN THE WORLD'S ORDER beside OK instead (below). */
        /* owner 1703: JOIN AS ADMIN only for a player the world server says is on its admin list; everyone else's box has OK only. A JOIN AS
           ADMIN whose password was right but whose player is not listed (removed since) is answered with /login's own line, not this box. */
        const bool adminRetryNotListed = adminRetry && StoreModsRefusalLoginNotListed() != 0;
        const std::string shown = adminRetryNotListed ? adminwords::ResultLine(adminauth::kResNotAdmin, 0) : box;
        UiRaiseNoticeTitled(shown, coopmods::kModsWarnTitle);
        g_noticeAdminOffer = (playermods::ModsRefuseBoxButtons(StoreModsRefusalFlags()) & playermods::kBoxJoinAsAdmin) != 0 && !adminRetryNotListed ? 1 : 0;
        /* T-1375 (the approved page version 3 section 4, WHEN ONLY THE ORDER DIFFERS): PUT MY MODS IN THE WORLD'S ORDER and OK - the page's
           order-only box has those two buttons, so it takes JOIN AS ADMIN's place */
        const int orderOnly = !adminRetryNotListed && StoreModsRefusalOrderOnly(0) != 0 ? 1 : 0;
        if (orderOnly != 0) { g_noticeOrderOffer = kNoticeOrderPut; g_noticeAdminOffer = 0; }
        DebugLog(std::string("[UI] MODS DON'T MATCH box: ") + (adminRetryNotListed ? "JOIN AS ADMIN's password was right but this player is not on the admin list - /login's line; "
                 : std::string()) + (orderOnly != 0 ? "PUT MY MODS IN THE WORLD'S ORDER and OK (the same mods in another order)"
                 : g_noticeAdminOffer != 0 ? "JOIN AS ADMIN and OK (the world server offers it: on its admin list or the last owner-password prover)" : "OK only (the world server does not offer JOIN AS ADMIN)"));
    }
    else UiRaiseNoticeTitled(box, coopui::PressBoxTitle(p.mode));
    g_pressBoxReturn = mode;
    PanelIntro();
    return 1;
}
/* Title pump: a failure box that has been closed (OK or Escape) returns to HOST GAME / JOIN GAME with its opening line. */
static void PressBoxReturnTick()
{
    if (g_pressBoxReturn == 0 && g_nameTakenBox == 0 && ::InterlockedCompareExchange(&g_noticeAdminPressed, 0, 0) == 0
        && ::InterlockedCompareExchange(&g_noticeOrderPressed, 0, 0) == 0) return;
    if (::InterlockedCompareExchange(&g_noticeWanted, 0, 0) != 0) return;
    {   /* T-1375 (the approved page version 3 section 2): PUT MY MODS IN THE WORLD'S ORDER asks first; YES writes the two list files */
        const LONG order = ::InterlockedExchange(&g_noticeOrderPressed, 0);
        if (order == 1)
        {
            UiRaiseNoticeTitled(coopmods::kModsOrderAsk, coopmods::kModsOrderTitle);
            g_noticeOrderOffer = kNoticeOrderAsk;
            DebugLog("[UI] PUT MY MODS IN THE WORLD'S ORDER pressed on the MODS DON'T MATCH box - the MOD ORDER box asks first (YES / NO)");
            return;   /* g_pressBoxReturn kept: the last box's OK (or NO) returns to JOIN GAME */
        }
        if (order == 2)
        {
            coopmods::ModList w;
            const int have = StoreModsRefusalOrderOnly(&w);
            if (have != 0 && SettingsModsPutInWorldOrder(w) != 0)
            {
                g_modsOrderWrittenFor = w.active;
                UiRaiseNoticeTitled(coopmods::kModsOrderDone, coopmods::kModsOrderTitle);
                DebugLog("[UI] YES on the MOD ORDER box - this game's mod order now matches the world's; the after-YES MOD ORDER box is shown (a restart is needed)");
                return;
            }
            /* owner 1710 a: the 'could not be changed' words in the MOD ORDER box when the write was tried; its OK goes back to JOIN GAME
               as after the after-YES box (g_pressBoxReturn kept) */
            ModsOrderWriteFailed(have != 0 ? "the MODS DON'T MATCH box" : "the MODS DON'T MATCH box - the last refusal was not the same mods in another order; back to JOIN GAME", have != 0 ? 1 : 0);
            if (have != 0) { UiRaiseNoticeTitled(coopmods::kModsOrderFailed, coopmods::kModsOrderTitle); return; }
        }
    }
    if (::InterlockedExchange(&g_noticeAdminPressed, 0) != 0)
    {   /* T-247 (owner 1692): JOIN AS ADMIN on the MODS DON'T MATCH box - the JOIN AS ADMIN box asks the admin password */
        g_pressBoxReturn = 0; g_nameTakenBox = 0;
        g_fJoinPw.clear();
        g_dlgText = coopmods::kModsAdminJoinLine;
        g_pwAdmin = 1;
        g_panelMode = 1;
        g_panelScreen = 8;
        g_pwFocusWanted = 1;
        ::InterlockedExchange(&g_panelWanted, 1);
        DebugLog("[UI] JOIN AS ADMIN pressed on the MODS DON'T MATCH box - the JOIN AS ADMIN box asks this world's admin password");
        return;
    }
    const int mode = g_nameTakenBox != 0 ? 2 : g_pressBoxReturn;   /* T-201 N1b (owner 166): the name-taken box returns to JOIN GAME */
    if (g_nameTakenBox != 0) g_nameFocusWanted = 1;               /* ...with the PLAYER NAME box selected (PanelNameFocusTick) */
    g_nameTakenBox = 0;
    g_pressBoxReturn = 0;
    g_panelMode   = (mode == 1) ? 0 : 1;
    g_panelScreen = mode;
    PanelIntro();
    if (mode == 1) PanelScanWorlds();
    ::InterlockedExchange(&g_panelWanted, 1);
    DebugLog(std::string("[UI] the ") + coopui::PressBoxTitle(mode == 1 ? 0 : 1) + " box was closed - back to "
             + (mode == 1 ? "HOST GAME" : "JOIN GAME") + " with its opening line; the press works again (no restart)");
}

/* T-201 PP6' - THE ONE PRESS, FROM THE WORLD'S ANSWER TO THE LOAD. */
static void LoadBegin(int mode)
{
    g_loadStage = 1; g_loadMode = mode; g_loadAtMs = ::GetTickCount(); g_loadVerdict = -1; g_loadTries = 0; g_loadNewAsked = 0; g_loadHeld = 0;
    if (StoreUpdateBackupBusy(0) == 0) g_ubSay.clear();   /* T-1584: a backup's end line was seen before this press; one that runs keeps its line */
    g_loadFolder.clear(); g_loadProfile.clear();
    DebugLog(std::string("[AUTOLOAD] ") + (mode == 1 ? "HOST" : "JOIN") + " - waiting for the world to admit the profile");
}
/* A failure: the box (none when box is empty - the screen's opening line says the rest), the world left, and the box's OK returns
   to HOST GAME / JOIN GAME where the press works again (PressBoxReturnTick). */
static void LoadFail(const std::string& box, const char* title, const std::string& why)
{
    const int mode = g_loadMode;
    g_loadStage = 0; g_loadMode = 0; g_profBusy = 0;
    StoreUpdateBackupForgetPick("the press failed");   /* T-1584: never sent later */
    ErrorLog("[AUTOLOAD] " + std::string(mode == 1 ? "HOST" : "JOIN") + " FAILED - " + why
             + (box.empty() ? std::string(" (no box)") : " - the " + std::string(title) + " box: " + box));
    if (mode == 1) HostLeave("a HOST that could not load"); else ConfigLeave("a JOIN that could not load");
    ::InterlockedExchange(&g_panelWanted, 0);
    if (!box.empty()) UiRaiseNoticeTitled(box, title);
    g_pressBoxReturn = mode;
    PanelIntro();
}
/* T-1279 fold (review finding 1): MAIN THREAD, store.cpp's save-request pump - a held title load REFUSED because the world server's
   link is down and no dial of it is pending (a joining game's title re-dials used up, or a hosting game, which never re-dials at the
   title). The existing box and words, nothing new: CAN'T JOIN "The host isn't responding." (the title's own box when its dials run
   out) for a joining game; CAN'T HOST "The world didn't start in time." for the hosting game. A load the one press started is left
   as that press's failure (LoadFail: the world left, the box's OK returns to HOST GAME / JOIN GAME); any other load gets the box alone. */
void UiPreloadRefusedBox(int joining)
{
    const std::string box = joining != 0 ? coopui::kPressJoinNoAnswerText : coopui::kPressHostLateText;
    const char* title = coopui::PressBoxTitle(joining != 0 ? 1 : 0);
    if (g_loadMode != 0) { LoadFail(box, title, "the held load was refused at the title: the world server's link is down and no dial of it is pending"); return; }
    ErrorLog("[UI] a held load refused at the title (the world server's link is down, no dial pending) - the " + std::string(title) + " box: " + box);
    UiRaiseNoticeTitled(box, title);
}
static void LoadCancel(const char* how)
{
    const int mode = g_loadMode;
    const int stage = g_loadStage;
    g_loadStage = 0; g_loadMode = 0; g_profBusy = 0;
    StoreUpdateBackupForgetPick("the press was cancelled");   /* T-1584: never sent later */
    ::InterlockedIncrement64(&g_pressCancelled);
    DebugLog(std::string("[AUTOLOAD] CANCEL (") + how + ") " + (stage == 2 ? "while the line waited for the engine (nothing was posted)" : "while the world admitted the profile")
             + " - left; back to "
             + (mode == 1 ? "HOST GAME" : "JOIN GAME") + "'s opening line");
    if (mode == 1) HostLeave("CANCEL on HOST GAME"); else ConfigLeave("CANCEL on PROFILES");
    g_panelMode = (mode == 1) ? 0 : 1;
    g_panelScreen = mode;
    PanelIntro();
}
/* The PROFILES rows as the world's rows (num / name / last played) for coopprof's pure picks. */
static std::vector<coopprof::Row> PanelProfRowsAsProf()
{
    std::vector<coopprof::Row> v;
    for (size_t k = 0; k < g_profList.size(); ++k)
    { coopprof::Row r; r.num = g_profList[k].num; r.name = g_profList[k].name; r.faction = g_profList[k].faction; r.lastPlayed = g_profList[k].lastPlayed; v.push_back(r); }
    return v;
}
/* HOST (owner 134): the world's lobby list is here - play the profile HOST GAME's PROFILE row named (coopprof::HostProfileChoose over
   the WORLD's list, the authority), asking the world to make it first when it is new. */
static void LoadHostPickStep(unsigned select, int verdict, const std::string& say)
{
    if (verdict != 0) { LoadFail(say, "CAN'T HOST", "the world refused the profile request"); return; }
    if (StoreProfilesWaiting() == 0) return;   /* picked already - the WELCOME follows */
    unsigned num = 0;
    std::string name;
    if (select != 0 && g_loadNewAsked != 0) num = select;   /* the answer to our NEW: the profile it made */
    else
    {
        const coopworld::WorldRow* r = PanelPickedRow();
        const bool same = r != 0 && r->folder == g_hostProfWorld;
        const coopprof::HostProfileChoice c = coopprof::HostProfileChoose(PanelProfRowsAsProf(), same ? g_hostProfNum : 0u,
                                                                          same ? g_hostProfNew : std::string(), coopcfg::CfgTrim(g_fName));
        const bool imp = coopprof::HostPressAsksImport(c, same ? g_hostProfNew : std::string(), g_hostProfImport);   /* T-1096 part 3: CHANGE's NEW PROFILE with import; T-1452: also on one of mine (attach) */
        if (c.isNew != 0 || imp)
        {
            if (g_loadNewAsked != 0) return;
            if (c.isNew == 0)
                DebugLog("[IMPORT] HOST - CHANGE's NEW with import names this player's own profile " + coopui::PanelNum((long long)c.num) + " '" + c.name
                         + "' - asking the world server for the import on it (it attaches when never played)");
            if (!(imp ? StoreSpImportRequest(c.name, g_hostProfImport, g_hostProfImportAsk) : StoreProfileRequest(kProfReqNew, 0, c.name)))   /* T-1383: the creator's ask */
            {
                LoadFail(coopui::kPressHostLateText, "CAN'T HOST", imp ? "the import's save is not a single-player save any more, or the world's link went down, before the new profile was asked for"
                                                                       : "the world's link went down before the new profile was asked for");
                return;
            }
            g_loadNewAsked = 1;
            ::InterlockedIncrement64(&g_profNewAsked);
            if (c.isNew != 0) DebugLog("[AUTOLOAD] HOST - this player has no profile '" + c.name + "' in the world yet - asking the world to make it");
            return;
        }
        num = c.num;
    }
    for (size_t k = 0; k < g_profList.size(); ++k) if (g_profList[k].num == num) name = g_profList[k].name;
    if (!StoreProfilePickFromPanel(num)) { LoadFail(coopui::kHostPickFailText, "CAN'T HOST", "the pick could not be sent"); return; }   /* owner 176 C */
    ::InterlockedIncrement64(&g_profPicked);
    DebugLog("[AUTOLOAD] HOST plays profile " + coopui::PanelNum((long long)num) + " '" + name + "' (" + (g_loadNewAsked ? "made now" : "chosen") + ")");
}
/* Title pump, every tick (after PressTick). 1 = the screen changed and wants a push. */
static int LoadTick()
{
    if (g_loadStage == 0 || g_loadStage == 3) return 0;
    if (g_loadStage == 2)   /* T-201 PP6' fold (LOW 7): the line STAYS on screen until the action can go - then the panel goes, and the action
                               follows at the tail once its widgets are gone (stage 3). A load waits for the engine to take a request (item 6). */
    {
        if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) == 0) { LoadCancel("the panel was closed"); return 0; }   /* T-220: X / Escape at stage 2 - nothing posted */
        std::string f2, p2;
        int fo2 = 0, q2 = 0, n2 = 0;
        if (StoreAutoLoadFacts(&f2, &fo2, &q2, &n2, &p2) == 0 || f2 != g_loadFolder)
        { LoadFail(coopui::kLoadLinkLostText, "CAN'T LOAD", "the world's link or the pick changed while the line was up"); return 1; }   /* owner 176 D */
        const DWORD shown = (DWORD)(::GetTickCount() - g_loadAtMs);
        const int ready = g_loadVerdict == coopprof::kAutoLoadLoad ? LoadPostReady() : 1;
        const int post = coopui::LoadPostStep(ready, (unsigned)shown);
        if (post == coopui::kPostWait)
        {
            if (g_loadTries++ == 0) DebugLog("[AUTOLOAD] a save request is pending (SaveManager+0xA0) - the line stays up until it is done");
            return 0;
        }
        if (post == coopui::kPostFail)
        {
            LoadFail(coopui::kLoadFailText, "CAN'T LOAD", std::string(ready < 0 ? "the engine cannot take a load on this title (no SaveManager, anySavesExist() false, or +0xA0 unreadable)"
                                                                               : "a save request stayed pending") + " after " + coopui::PanelNum((long long)shown) + " ms");   /* owner 176 A */
            return 1;
        }
        ::InterlockedExchange(&g_panelWanted, 0);
        g_loadStage = 3; g_loadTries = 0; g_loadAtMs = ::GetTickCount();
        DebugLog("[AUTOLOAD] the line was up " + coopui::PanelNum((long long)shown) + " ms; the panel closes; the "
                 + std::string(g_loadVerdict == coopprof::kAutoLoadLoad ? "load" : "NEW GAME window") + " follows at the title's tail once it is gone");
        return 0;
    }
    if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) == 0) { LoadCancel("the panel was closed"); return 0; }
    if (StoreUpdateBackupTakePickDropped() != 0)   /* T-1584: the pick held through a backup was dropped - the press fails now, not at the admit wait's end */
    {
        LoadFail(g_loadMode == 1 ? coopui::kPressHostLateText : coopui::kPressJoinLateText, coopui::PressBoxTitle(g_loadMode == 1 ? 0 : 1), "the profile pick held through the backup was dropped");
        return 1;
    }
    if (upbackup::AdmitClockPaused(StoreUpdateBackupBusy(0) != 0, StoreUpdateBackupPickHeld() != 0)) { g_loadAtMs = ::GetTickCount(); return 0; }   /* T-1584: the admit wait runs from when the held pick goes */
    if (g_loadHeld != 0)   /* the join gate held this load for the world's operator: the roster that shows it in the world releases it */
    {
        const int h = StoreJoinHoldPoll(coopjoin::kHoldPress);
        if (h == 1) return 0;   /* still held - the panel keeps the line it shows */
        g_loadHeld = 0;
        if (h == 0) g_loadAtMs = ::GetTickCount();   /* the hold was dropped (link down, another refusal): the admit wait and its CAN'T JOIN run from now */
    }
    std::string folder, prof;
    int found = 0, quick = 0, never = 0;
    const DWORD waited = (DWORD)(::GetTickCount() - g_loadAtMs);
    const int ready = StoreAutoLoadFacts(&folder, &found, &quick, &never, &prof);
    const int v = ready != 0 ? coopprof::AutoLoadDecide(found != 0, quick != 0, never != 0) : -1;
    const int step = coopui::LoadAdmitStep(ready, v, (unsigned)waited, g_loadMode);
    if (step == coopui::kLoadStepWait) return 0;
    if (step == coopui::kLoadStepLate)
    {
        LoadFail(g_loadMode == 1 ? coopui::kPressHostLateText : coopui::kPressJoinLateText, coopui::PressBoxTitle(g_loadMode == 1 ? 0 : 1),
                 "the world did not admit the profile within " + coopui::PanelNum((long long)waited) + " ms");
        return 1;
    }
    DebugLog("[AUTOLOAD] decide profile='" + prof + "' verdict=" + coopprof::AutoLoadVerdictName(v) + " folder='" + folder + "' found=" + coopui::PanelNum((long long)found)
             + " quicksave=" + coopui::PanelNum((long long)quick) + " neverPlayed=" + coopui::PanelNum((long long)never) + " role=" + (g_loadMode == 1 ? "host" : "joiner"));
    if (step == coopui::kLoadStepMissing) { LoadFail(coopui::kSaveNotHereText, "CAN'T LOAD", "this profile was played before and its save is not on this computer"); return 1; }
    const int gate = StoreJoinGateAsk("the JOIN press's automatic load", coopjoin::kHoldPress, std::string());   /* the world road only; read live */
    if (gate == 2) { g_loadHeld = 1; return 0; }   /* refused for the operator alone: HELD, not cancelled - nothing new on screen */
    if (gate != 0) { LoadCancel("the join gate refused the load - the [STORE] JOIN gate line says why"); return 1; }
    g_loadVerdict = v; g_loadFolder = folder; g_loadProfile = prof; g_loadStage = 2; g_loadAtMs = ::GetTickCount(); g_loadTries = 0;
    const bool moving = v == coopprof::kAutoLoadLoad && StoreResetCarryMoving() != 0;   /* T-36: this load is Kenshi's import into the reset world */
    const bool importing = moving && StoreSpImportMoving() != 0;   /* T-1096 part 3: the same road carries an import from single player - said as that */
    const std::string line = importing ? std::string(coopui::kImportMovingText) : moving ? std::string(coopui::kResetMovingText) : coopui::LoadLineOf(v, prof);
    if (moving) DebugLog(importing ? "[IMPORT] status line: \"" + line + "\" - this profile starts from its single-player save"
                                   : "[RESET] status line: \"" + line + "\" - this profile's characters are carried into the reset world");
    PanelSetStatus(line);
    g_profSay = line;
    return 1;
}

/* T-1488 (log only): the screen's size as MyGUI's render manager gives it ("?x?" unread), and the NEW GAME window's root (the root
   that held its BEGIN button at the last look, UiNewGameWindowShown) as x,y,wxh - for the window-up line. Reads only. */
static std::string UiScreenSizeText()
{
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm == 0) return "?x?";
    const MyGUI::IntSize& vs = rm->getViewSize();
    return coopui::PanelNum((long long)vs.width) + "x" + coopui::PanelNum((long long)vs.height);
}
static std::string UiNewGameWindowGeomText();   /* below, beside g_ngRoot */
/* Title pump, every tick: the prepared role is cancelled when the panel and its steps are done and the title is back with no world on
   its way (coopui::PrepStep) - the NEW GAME window closed, the panel closed, or the posted load refused. The window is looked for only
   when nothing else decides. */
static void PrepTick(MyGUI::Gui* gui)
{
    if (g_prepPhase == coopui::kPrepNone) return;
    coopui::PrepFacts f;
    f.phase       = g_prepPhase;
    f.roleSingle  = ConfigRole() == kRoleSingle ? 1 : 0;
    f.panelWanted = ::InterlockedCompareExchange(&g_panelWanted, 0, 0) != 0 ? 1 : 0;
    f.pressBusy   = (g_pressBusy != 0 || g_loadStage != 0) ? 1 : 0;
    f.waitedMs    = (unsigned)(DWORD)(::GetTickCount() - g_prepAtMs);
    if (f.roleSingle == 0 && f.panelWanted == 0 && f.pressBusy == 0)
    {
        f.requestCode   = SaveRequestCodeNow();
        f.reshowPending = StoreNewGameReshowPending();
        if ((f.requestCode < 2 || f.requestCode > 4) && f.reshowPending == 0) f.windowShown = UiNewGameWindowShown(gui);
    }
    const int step = coopui::PrepStep(f);
    if (step == coopui::kPrepKeep) return;
    const std::string what = g_prepMode == 1 ? "HOST" : "JOIN";
    if (step == coopui::kPrepForget) { g_prepPhase = coopui::kPrepNone; return; }
    if (step == coopui::kPrepSeen)
    {
        g_prepPhase = coopui::kPrepWindowSeen;
        ::InterlockedIncrement64(&g_prepSeen);
        DebugLog("[UI] the NEW GAME window is up - the " + what + " stays prepared while it shows and is cancelled if it closes without starting a world"
                 " screen=" + UiScreenSizeText() + " window=" + UiNewGameWindowGeomText());   /* T-1488: once per opening (the phase moves on) */
        return;
    }
    if (step == coopui::kPrepUnread)
    {
        if (g_prepUnreadSaid++ == 0)
            ErrorLog("[UI] the " + what + " is kept at the title: the engine's pending request cannot be read (no SaveManager, or +0xA0 unreadable),"
                     " so whether a world is on its way is unknown - asked again every tick");
        return;
    }
    const int phase = g_prepPhase;
    g_prepPhase = coopui::kPrepNone;
    ::InterlockedIncrement64(&g_prepCancelled);
    DebugLog("[UI] " + what + " cancelled at the title: " + (step == coopui::kPrepCancelForeign ? coopui::PrepForeignWhy(f.requestCode) : coopui::PrepCancelWhy(phase))
             + " - the role goes back to single and the world"
             " server's link closes" + (g_prepMode == 1 && g_nbProc != 0 ? std::string(", and the world server this game started is stopped") : std::string())
             + "; the title menu is the normal one (prepCancelled " + coopui::PanelNum((long long)g_prepCancelled) + ")");
    if (g_prepMode == 1) HostLeave("a HOST back at the title without a world"); else ConfigLeave("a JOIN back at the title without a world");
    g_profSay.clear();
    g_ubSay.clear();
}
/* The press opened Kenshi's NEW GAME window: the prepared role waits for it to come up. */
static void PrepWindowOpened()
{
    if (g_prepPhase == coopui::kPrepNone) return;
    g_prepPhase = coopui::kPrepWindowWait;
    g_prepAtMs = ::GetTickCount();
}

/* T-201 N1b (owner 166): after the name-taken box, JOIN GAME's PLAYER NAME box takes the key focus - looked up by name on the
   tick the panel is up, never kept across frames. */
static void PanelNameFocusTick(MyGUI::Gui* gui)
{
    if (g_nameFocusWanted == 0) return;
    if (g_panelScreen != 2) { g_nameFocusWanted = 0; return; }
    if (::InterlockedCompareExchange(&g_panelBuiltOk, 0, 0) == 0) return;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::Widget* w = UiFind(gui, NM().nameEdit);
    if (im == 0 || w == 0) return;
    im->setKeyFocusWidget(w);
    g_nameFocusWanted = 0;
    DebugLog("[UI] the name-taken box was closed - JOIN GAME with the PLAYER NAME box selected");
}
/* T-290: PASSWORD REQUIRED's PASSWORD box takes the key focus when that screen shows - looked up by name on a tick the panel is up,
   never kept across frames. */
static void PanelPwFocusTick(MyGUI::Gui* gui)
{
    if (g_pwFocusWanted == 0) return;
    if (g_panelScreen != 8) { g_pwFocusWanted = 0; return; }
    if (::InterlockedCompareExchange(&g_panelBuiltOk, 0, 0) == 0) return;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::Widget* w = UiFind(gui, NM().pwEdit);
    if (im == 0 || w == 0 || !w->getVisible()) return;
    im->setKeyFocusWidget(w);
    g_pwFocusWanted = 0;
}

/* THE ACTION BUTTON.  Validate first, in the SAME words the file parser would refuse in (one
   implementation, in src/common/cfgtext.cpp), and on a refusal write NO FILE and change NOTHING. */
static void PanelGo()
{
    if (PanelTitleLeftRefuses((int)g_panelMode) != 0) return;
    if (g_panelMode == 0 && g_resetProc != 0)   /* HOST while a reset runs: its world server has the world's files open */
    {
        DebugLog("[UI] HOST pressed while a reset runs - nothing started");
        return;
    }
    coopcfg::CfgFields f;
    std::string why;
    int keepJoin = 0;   /* 1 = HOST on a world running now: joined as its owner, no world server started */

    if (!coopcfg::CfgNameFieldOk(g_fWorld, "world name", coopcfg::kCfgWorldFieldMax, &why)
     || (!g_fSlot.empty() && !coopcfg::CfgNameFieldOk(g_fSlot,  "save name",  coopcfg::kCfgSlotFieldMax,  &why)))   /* T-201 PP5: HOST writes no slot= */
    {
        ::InterlockedIncrement64(&g_panelInvalid);
        PanelSetStatus(why);
        return;
    }
    f.slot  = coopcfg::CfgTrim(g_fSlot);
    f.world = coopcfg::CfgTrim(g_fWorld);
    /* B13 - CARRY THE PLAYER ID THROUGH. CfgFields starts empty and CfgFormat writes only what it is
       given, so a settings save that did not copy this line would DELETE this install's stable name: the
       next start would generate another one, and the notebook would hand this game a new slot number, no
       restored areas and none of its old records' ownership. Nobody types this field and the panel has no
       box for it. */
    f.playerId = ConfigPlayerId();
    f.playerName = coopcfg::CfgTrim(g_fName);   /* mp1: carried, like the id (ConfigWrite also falls back to the file's) */

    if (g_panelMode == 0)
    {
        unsigned short port = 0;
        if (!coopcfg::CfgPortFieldOk(g_fPort, &port, &why))
        {
            ::InterlockedIncrement64(&g_panelInvalid);
            PanelSetStatus(why);
            return;
        }
        /* KEEP-RUNNING: the picked world runs now (its lock held, its host.key whole) - this press joins it on this computer at the saved
           port, as its owner, and starts no world server */
        keepJoin = (PanelKeepPickRunning() != 0 && coopworld::WorldFolderName(g_fWorld) == g_keepPickFolder) ? 1 : 0;
        g_pressKeepFolder = keepJoin != 0 ? g_keepPickFolder : std::string();   /* T-1254 B1: this press's running-now world, for its answer */
        g_pressKeepToken  = keepJoin != 0 ? g_keepPickToken : std::string();
        if (keepJoin != 0) { port = (unsigned short)g_keepPickPort; g_fPort = keeprun::KeyPortText(g_keepPickPort); }
        /* a world whose lock cannot be checked may be running in another process: no second world server is started on it */
        if (keepJoin == 0 && g_panelNotebookMine != 0 && PanelWorldLockHeld(coopworld::WorldFolderName(g_fWorld)) < 0)
        {
            ::InterlockedIncrement64(&g_panelInvalid);
            PanelSetStatus(keeprun::kLockUnknownText);
            DebugLog("[UI] HOST refused: the world's lock could not be checked (its line above names the Windows error) - no world server started");
            return;
        }
        /* THE WORLD SERVER THIS GAME STARTED STILL RUNS ON ANOTHER PORT: only when it could not be stopped (HostLeave's stop failed -
           its line says so). It keeps that port, and a second one for the same world cannot open it. So this press rings the
           running one's port, and the PORT box, the settings and the hosting screen are set to that port, so the number shown to
           the host - and passed on to the joiners - is the one that answers. A restart of Kenshi frees the port box again. */
        if (keepJoin == 0 && g_panelNotebookMine != 0 && g_nbStopFailedKept != 0)
        {
            const int running = PanelNotebookRunningPort();
            if (running > 0 && running != (int)port)
            {
                DebugLog("[UI] HOST: the PORT box asks for port " + coopui::PanelNum((long long)port) + " but this computer's world server,"
                         " started by this game, could not be stopped and still runs on port " + coopui::PanelNum((long long)running)
                         + " - this press hosts on port " + coopui::PanelNum((long long)running) + " and the PORT box is set back to it");
                port = (unsigned short)running;
                g_fPort = coopui::PanelNum((long long)running);
            }
        }
        f.role = coopcfg::kCfgHost;
        /* config.cpp rings the world server (store=) for a host and opens nothing on host=; host= keeps the PORT box's number for
           the hosting screen's checks - and it has to be there, because FallBackToSingle fires when the port is 0. */
        f.hostAddr = "0.0.0.0";
        f.hostPort = port;
        if (g_panelNotebookMine != 0)
        {
            f.storeAddr = "127.0.0.1";
            f.storePort = port;   /* the world server this computer starts listens on the PORT box's number: every player's one door */
        }
        else if (!coopcfg::CfgAddrFieldOk(g_fNotebookAddr, "world address", &f.storeAddr, &f.storePort, &why))
        {
            ::InterlockedIncrement64(&g_panelInvalid);
            PanelSetStatus(why);
            return;
        }
    }
    else
    {
        /* T-793: ADDRESS and PORT as one address - an address with no port of its own dials PORT's (7777 unless changed) */
        if (!coopcfg::CfgJoinAddrOk(PanelJoinDialAddr(), g_fJoinPort, &f.hostAddr, &f.hostPort, &why))   /* a picked friend: steam:<id>, no port */
        {
            ::InterlockedIncrement64(&g_panelInvalid);
            PanelSetStatus(why);
            return;
        }
        f.role = coopcfg::kCfgClient;
        /* NO store= line for a client: the address typed IS the world server's, and config.cpp rings host= when the settings
           name no store= (coopjoin::WorldDoorPick). */
    }

    /* T-201 N1: the one refusal left (W2b, another world) is asked BEFORE the file is written, so a refused press writes nothing. */
    {
        std::string sw;
        if (ConfigWorldSwitchRefused(f.world, "the MULTIPLAYER panel", &sw)) { ::InterlockedIncrement64(&g_panelArmRefused); PanelSetStatus(sw); return; }
    }
    std::string err;
    if (!ConfigWrite(f, &err, g_friendJoinId != 0))   /* a friend's game: player.cfg's last address stays the typed one */
    {
        ::InterlockedIncrement64(&g_panelInvalid);
        PanelSetStatus("Couldn't save your settings. " + err);
        return;
    }
    ::InterlockedIncrement64(&g_panelSaved);

    /* mp1: the file's path, the world and the save folder are the log's business, not the player's. */
    DebugLog("[UI] mp1: settings written to " + ConfigFilePath() + " - world '" + f.world + "', slot '" + f.slot + "'");
    /* words1 (owner wording audit 2026-09-27, section 7): no "settings saved" line - the player cannot act on it. */

    /* T-201 N1 - THE "Already connected" / "Already connecting ... Restart Kenshi" REFUSALS ARE GONE: a press always starts
       clean. Whatever an earlier press (or a test settings file) opened is closed first - ConfigLeave - and this press arms
       from nothing through ConfigRearmFromFile and the next title tick, as a first press does. */
    if (ConfigRole() != kRoleSingle || net::SessionLinked() || (g_nbProc != 0 && g_nbStopping == 0 && g_nbStopFailedKept == 0)) HostLeave("a new HOST / JOIN press");
    if (g_nbStopping != 0)   /* the press starts its own world server: it stays busy (its Starting / Connecting line, CANCEL) until the one being stopped has ended */
    {
        g_pressBusy = (f.role == coopcfg::kCfgHost) ? 1 : 2;
        g_pressWaitStop = 1;
        g_pressAtMs = ::GetTickCount();
        PanelSetStatus(PanelPressLine(g_pressBusy, g_fWorld, g_pressBusy == 1 ? coopcfg::CfgTrim(g_fJoinAddr) : relaybridge::AddrPortForPlayer(f.hostAddr, f.hostPort)));   /* a friend's game: "Connecting..."; T-793: address:port */
        DebugLog(std::string("[UI] ") + (g_pressBusy == 1 ? "HOST" : "JOIN") + " pressed - the world server this game is stopping has not ended yet;"
                 " the press waits for it, then goes on by itself");
        return;
    }

    std::string armErr;
    if (!ConfigRearmFromFile("the MULTIPLAYER panel", &armErr))
    {
        ::InterlockedIncrement64(&g_panelArmRefused);
        static const char kSwitchRefused[] = "This game already opened world \"";   /* config.cpp ConfigRearmFromFile's whole sentence */
        if (armErr.compare(0, sizeof(kSwitchRefused) - 1, kSwitchRefused) == 0 || armErr == titleleave::kRestartText) { PanelSetStatus(armErr); return; }   /* words1b (owner 2026-09-27): said as it is */
        ErrorLog("[UI] the " + std::string(f.role == coopcfg::kCfgHost ? "HOST" : "JOIN") + " press could not arm: " + armErr);   /* the internal reason is the log's */
        PanelSetStatus(f.role == coopcfg::kCfgHost ? coopui::PanelNotebookText(coopui::kNbSpawnFailed, 0, 0) : std::string(coopui::kPressJoinLateText));   /* the approved box words for the mode */
        return;
    }
    ::InterlockedIncrement64(&g_panelArmRequested);
    StoreProfilesByPanel();   /* prof3: THE FLAG - this connection is the panel's, so its profile list waits for the player's pick */
    /* the world's rules on this game: a HOST press that joins the world running keeps that world's record whenever this game is its
       rule-setter (settings.cpp KeepsRecord); any other press - a world server started here, a JOIN - ends that */
    SettingsHostJoinedRunning((f.role == coopcfg::kCfgHost && keepJoin != 0) ? coopworld::WorldFolderName(coopworld::WorldOrDefault(f.world, 0)) : std::string());
    {   /* only a world's FIRST HOSTING puts this game's own values in its rules - a press starting the world server for a
           folder that holds neither rules.txt nor options.txt (no world server has stored rules for it yet); every other press keeps them */
        const std::string folder = coopworld::WorldFolderName(coopworld::WorldOrDefault(f.world, 0));
        const std::string wdir = StoreTopDir() + "\\" + folder + "\\";
        const bool first = stewardrules::FirstHostingPress(f.role == coopcfg::kCfgHost, keepJoin == 0 && g_panelNotebookMine != 0,
                                                           PanelRulesNamed(folder),   /* a rules.txt of only the password lines HOST wrote holds no stored rule */
                                                           U8GetFileAttributes((wdir + rulesfile::kOldFile).c_str()) != INVALID_FILE_ATTRIBUTES);
        SettingsHostFirstWorld(first ? folder : std::string());
    }

    /* U2-c (review-u2 M-2) - THE NOTEBOOK IS STARTED ONLY FOR AN ACCEPTED ARM, so a refused press never leaves
       SharedWastelandsServer.exe running for a session that never started.  It still runs before the arming itself happens, because
       ConfigRearmFromFile only clears the latch and the next title tick does the work - so the socket
       keeps the head start the old comment claimed.  Host only, and only when the player asked. */
    if (f.role == coopcfg::kCfgHost && keepJoin != 0)
    {
        /* the saved secret becomes this hosting's: this game's Steam bridge shows it in each STEAM_ID (relay_bridge.cpp), as a game that
           started its own world server does */
        unsigned char tok[32];
        if (keeprun::KeyTokenBytes(g_keepPickToken, tok, (unsigned int)sizeof tok)) { memcpy(g_hostToken, tok, sizeof tok); g_hostTokenSet = true; }
        else g_hostTokenSet = false;
        g_nbState = coopui::kNbNotOurs;
        g_nbProgressPath.clear();   /* T-1403 review fold: no world server started - no progress file is this press's */
        /* the owner password this game logs in with by itself (owner 1369 b): rules.txt's, or a long random one written there now when
           its line is empty - the running world server reads it within seconds, like any edit of the file; the world password line
           is left as it is */
        /* T-1254 B1 (owner 1508 b): a run that answered an earlier HOST with the version refusal is an older version's - no password line is
           written into its rules.txt, so a 0.4.0 world's password lock stays for the world server of this version */
        const bool older = PanelKeepPickOlder() != 0;
        const bool ownerPw = !older && StoreWriteWorldPassword(StoreTopDir() + "\\" + g_keepPickFolder, g_fWorld, false, std::vector<std::pair<std::string, std::string> >(), false);   /* a running world: never a first start */
        DebugLog("[UI] HOST joins '" + g_fWorld + "', running now on this computer at port " + coopui::PanelNum((long long)f.storePort)
                 + " (the secret from its " + keeprun::kKeyFile + ") - no world server started; "
                 + (older ? std::string("its world server answered an earlier HOST with the version refusal (an older version runs it): no password line written into its rules.txt")
                    : ownerPw ? std::string("this game logs in as its owner with the owner password in its rules.txt") : std::string("its rules.txt's owner password could not be taken (the [AUTH] line above says why), so this game is not logged in as its owner")));
    }
    else if (f.role == coopcfg::kCfgHost && g_panelNotebookMine != 0)
    {
        /* T-53: a world server newly started here asks the home router, in the background, to forward its one UDP port
           (upnp.cpp); the entry goes when that process ends or this game quits. Nothing is shown to the player (owner 382).
           routerport=0 in the settings file skips the router entirely, so test runs leave the home router alone. */
        const int started = PanelStartNotebook(f.storePort);
        if (coopupnp::MapOnHostStart(started, g_nbStartedKept != 0))
        {
            if (ConfigRouterPort() != 0) UpnpHostStart(f.storePort, g_nbProc);
            else                         UpnpHostOff(f.storePort);
        }
        /* a world kept running asks the router for itself and removes its entry when it stops (--no-router passed on routerport=0),
           so this game neither asks nor removes it - PanelStartNotebook handed it any entry this game held on that port */
    }

    g_prepPhase = coopui::kPrepArmed;
    g_prepMode = (f.role == coopcfg::kCfgHost) ? 1 : 2;
    g_prepUnreadSaid = 0;
    ::InterlockedIncrement64(&g_prepArmed);
    DebugLog(std::string("[UI] ") + (g_prepMode == 1 ? "HOST" : "JOIN") + " prepares: the role is armed for the world's answer and kept only into a world;"
             " back at the title without one, it is cancelled (prepArmed " + coopui::PanelNum((long long)g_prepArmed) + ")");
    /* T-201 N1: the screen stays up, greyed, with CANCEL, saying Starting "<world>"... / Connecting to <address>... until PressTick decides. */
    /* T-793 (review note b): Connecting to <address>:<port>... - the port the press dials, not only ADDRESS's text */
    PressBegin(f.role == coopcfg::kCfgHost ? 1 : 2, g_fWorld,
               f.role == coopcfg::kCfgHost ? coopcfg::CfgTrim(PanelJoinDialAddr()) : relaybridge::AddrPortForPlayer(f.hostAddr, f.hostPort));
}

/* T-201 N1 fold (finding 1b): the picked world is the one this game hosts, on the port in the field. */
static bool PanelHostingSame()
{
    const coopworld::WorldRow* r = PanelPickedRow();
    if (r == 0 || !PanelHostingNow()) return false;
    return coopui::PressSameHosted(PanelUsedWorld(), r->folder, coopcfg::CfgTrim(g_fPort), (int)ConfigHostPort());
}

/* T-201 PP6' (owner 134 + 141 + 143) - HOST GAME's PROFILE row: the profile the HOST press plays, read from the picked world's own
   profiles.txt (this computer hosts it; the world is not running yet). 0 = no world picked. A CHANGE made for another world is
   forgotten when the pick moves. */
static bool PanelReadWorldFile(const std::string& folder, const char* file, std::string* out)
{
    out->clear();
    FILE* f = U8fopen((StoreTopDir() + "\\" + folder + "\\" + file).c_str(), "rb");
    if (f == 0) return false;
    char buf[4096];
    size_t got;
    while ((got = std::fread(buf, 1, sizeof buf, f)) > 0 && out->size() < 262144) out->append(buf, got);
    std::fclose(f);
    return true;
}
static bool PanelReadProfilesFile(const std::string& folder, std::string* out) { return PanelReadWorldFile(folder, "profiles.txt", out); }
/* T-1383: HOST GAME's CHANGE, the world not running - the world folder would make its first import the world's creator
   (spimport::WorldFolderFresh): profiles.txt holds no row (a deleted one counts), uniques.txt and world_relations.txt hold no line,
   and there is no record file (<id>.meta). The world server decides again when the HOST press asks. */
static bool PanelWorldFolderFresh(const std::string& folder)
{
    std::string t;
    int dropped = 0;
    const int rows = PanelReadProfilesFile(folder, &t) ? (int)coopprof::RowsParseFile(t, &dropped).size() + dropped : 0;
    const bool uq = PanelReadWorldFile(folder, "uniques.txt", &t) && t.find_first_not_of("\r\n") != std::string::npos;
    const bool rl = PanelReadWorldFile(folder, "world_relations.txt", &t) && t.find_first_not_of("\r\n") != std::string::npos;
    U8FindData fd;
    HANDLE h = U8FindFirstFile((StoreTopDir() + "\\" + folder + "\\*.meta").c_str(), &fd);
    const bool rec = h != INVALID_HANDLE_VALUE;
    if (rec) ::FindClose(h);
    const bool fresh = spimport::WorldFolderFresh(rows, uq, rl, rec);
    DebugLog("[UI] CHANGE - world folder '" + folder + "' " + (fresh ? "has no profile and no history: an import there makes the world's creator"
             : "has a profile or history: an import there is not the world's creator") + " (profile rows " + coopui::PanelNum((long long)rows) + ")");
    return fresh;
}
/* The world's rules.txt names a rule (rulesfile::NamesARule): a file of only the password lines HOST writes is a world whose rules no
   world server has stored yet; a file that is there and cannot be read counts as naming one (never taken for none). */
static bool PanelRulesNamed(const std::string& folder)
{
    std::string text;
    if (PanelReadWorldFile(folder, rulesfile::kFile, &text)) return rulesfile::NamesARule(text);
    return U8GetFileAttributes((StoreTopDir() + "\\" + folder + "\\" + rulesfile::kFile).c_str()) != INVALID_FILE_ATTRIBUTES;
}
/* The world's rules as GAME OPTIONS and the profile rows read them: rules.txt, the world's rule record, else options.txt (a world no
   world server of this build has opened yet, its rules.txt absent or naming no rule - only the password lines HOST wrote). 2 =
   rules.txt read, 1 = options.txt, 0 = neither (or rules.txt made there before and gone: the defaults), -1 = rules.txt is there and
   could not be read - nothing read, and never the old options.txt. */
static int PanelReadWorldRules(const std::string& folder, std::map<std::string, std::string>* out)
{
    out->clear();
    std::string text;
    const std::string wdir = StoreTopDir() + "\\" + folder + "\\";
    const bool read = PanelReadWorldFile(folder, rulesfile::kFile, &text);
    if (read && rulesfile::NamesARule(text)) { *out = rulesfile::Parse(text, 0).rules; return 2; }
    if (!read && U8GetFileAttributes((wdir + rulesfile::kFile).c_str()) != INVALID_FILE_ATTRIBUTES) return -1;
    if (!rulesfile::MigrateFromOld(false, U8GetFileAttributes((wdir + rulesfile::kMadeFile).c_str()) != INVALID_FILE_ATTRIBUTES))
    {   /* the world server made or read a rules.txt here: one naming no rule is the world's record of no rule */
        if (read) { *out = rulesfile::Parse(text, 0).rules; return 2; }
        return 0;
    }
    if (PanelReadWorldFile(folder, rulesfile::kOldFile, &text)) { coopui::OptParseFile(text, out); return 1; }
    return 0;
}
static int PanelHostProfChoice(coopprof::HostProfileChoice* c)
{
    const coopworld::WorldRow* r = PanelPickedRow();
    if (r == 0) return 0;
    if (g_hostProfWorld != r->folder) { g_hostProfWorld = r->folder; g_hostProfNum = 0; g_hostProfNew.clear(); g_hostProfImport.clear(); }
    std::string text;
    PanelReadProfilesFile(r->folder, &text);
    *c = coopprof::HostProfileChoose(coopprof::PersonActiveRows(text, StoreWorldPlayerId(r->folder)), g_hostProfNum, g_hostProfNew, coopcfg::CfgTrim(g_fName));   /* the id through the world's aliases.txt */
    return 1;
}
/* CHANGE's list: this player's profiles in the picked world (its profiles.txt) and the world's profile limit (its options.txt
   `profilecap`, the default when absent - T-201 PP6' owner 178a: NEW PROFILE respects it before the press). */
static void PanelProfSelectLoad()
{
    std::string text;
    PanelReadProfilesFile(g_hostProfWorld, &text);
    const std::vector<coopprof::Row> mine = coopprof::PersonActiveRows(text, StoreWorldPlayerId(g_hostProfWorld));   /* the id through the world's aliases.txt */
    g_profList.clear();
    for (size_t k = 0; k < mine.size(); ++k)
    { StoreProfRow p; p.num = mine[k].num; p.name = mine[k].name; p.faction = mine[k].faction; p.lastPlayed = mine[k].lastPlayed; g_profList.push_back(p); }
    std::map<std::string, std::string> om;
    if (PanelReadWorldRules(g_hostProfWorld, &om) >= 0)
    {
        g_profCapUi = coopprof::CapFromOption(om.count("profilecap") ? om["profilecap"] : std::string());
        g_profCapWorld = g_hostProfWorld;
    }
    else if (g_profCapWorld != g_hostProfWorld) { g_profCapUi = 0; g_profCapWorld.clear(); }   /* rules.txt unreadable: this world's last known limit stays; another world's is never shown (0 = no limit line) */
    g_profBusy = 0;
    ++g_profListGen;
}
/* CHANGE: PROFILES with SELECT as its main button, this player's profiles in the picked world (from its file); DELETE edits that file
   (owner 178a - the world is not running); NEW PROFILE names one that the HOST press makes. */
/* T-1096 part 3: what NEW PROFILE's START WITH row may offer - a running world's answer word, or on CHANGE (the world not running) the
   world's own options.txt read as the host. */
static void PanelStartLoad()
{
    if (g_profMode != 1) { g_startState = spimport::StartRowFromWord(StoreSpImportWord()); g_startWorld.clear(); return; }
    std::map<std::string, std::string> om;
    if (PanelReadWorldRules(g_hostProfWorld, &om) < 0)   /* rules.txt unreadable: this world's last known row stays; another world's is never shown */
    {
        if (g_startWorld != g_hostProfWorld) { g_startState = spimport::StartRowState(); g_startWorld.clear(); }   /* import not offered until the file can be read */
        return;
    }
    g_startState = spimport::StartRowFromOptions(om[spimport::kKeyMode], om[spimport::kKeyMoney], om[spimport::kKeyResearch], PanelWorldFolderFresh(g_hostProfWorld));
    g_startWorld = g_hostProfWorld;
}
static void PanelProfSelectOpen()
{
    coopprof::HostProfileChoice c;
    if (PanelHostProfChoice(&c) == 0) return;
    PanelProfSelectLoad();
    g_profSay.clear();
    g_profSel = c.isNew != 0 ? 0u : c.num;
    g_profMode = 1;
    PanelProfOpen();
    DebugLog("[UI] CHANGE - PROFILES (SELECT) for world '" + g_hostProfWorld + "': " + coopui::PanelNum((long long)g_profList.size())
             + " profile(s) of this player; now '" + c.name + "'" + (c.isNew ? " (new)" : ""));
}

/* mp3 - HOST on the Host a game screen: the picked world and always this computer's own helper.  T-201 PP5: no slot= is
   written - every multiplayer save goes to the profile's own folder, decided when the profile is picked (store.cpp). */
/* THE COPY'S PROGRESS PANEL, each title frame: the loading screen's panel (UiLoadPanel) over the title screen while a backup's copy runs
   and the MULTIPLAYER panel is up, changed only when its words change; down when the copy has ended or the panel was left. */
static void UpdateBackupPanel(int running)
{
    std::string words; int percent = 0;
    if (running != 0 && ::InterlockedCompareExchange(&g_panelWanted, 0, 0) != 0 && StoreUpdateBackupProgress(&words, &percent) != 0)
    {
        const DWORD now = ::GetTickCount();
        if (g_ubPanelOn != 0 && words == g_ubPanelWords) return;
        if (g_ubPanelOn == 0 && g_ubPanelTriedAt != 0 && (DWORD)(now - g_ubPanelTriedAt) < 1000) return;
        const int r = UiLoadPanel(words.c_str(), percent, 1);
        if (r == 1) { g_ubPanelOn = 1; g_ubPanelTriedAt = 0; g_ubPanelWords = words; }
        else g_ubPanelTriedAt = now != 0 ? now : 1;
        return;
    }
    if (g_ubPanelOn == 0) return;
    g_ubPanelOn = 0; g_ubPanelTriedAt = 0; g_ubPanelWords.clear();
    (void)UiLoadPanel("", 0, 0);
}
/* THE MODS QUESTION ON HOST GAME: asked by the HOST press, before the backup, the settings and the world server. The box is the one the
   game shows in a world (UiModsAskShow), here over HOST GAME and modal, so nothing under it is clicked. NO and YES make the same press
   again with the answer in hand (ModsTitleAskTick); the X and Escape go back to HOST GAME with nothing started. */
static void PanelApply(MyGUI::Gui* gui, int act, int havePanel);
static MyGUI::Widget* UiModsAskWindow(MyGUI::Gui* gui);   /* below, with the box */
static int UiModsTitleAskTakesEscape()
{
    if (::InterlockedCompareExchange(&g_mtUp, 0, 0) == 0) return 0;
    ::InterlockedExchange(&g_mtEsc, 1);
    return 1;
}
static void ModsTitleAskCloseBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    MyGUI::Widget* w = gui != 0 ? UiModsAskWindow(gui) : 0;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (w != 0 && im != 0) im->removeWidgetModal(w);
}
static int ModsTitleAskCloseCatching()
{
    try { ModsTitleAskCloseBody(); return 1; }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int ModsTitleAskCloseGuarded()
{
    __try { return ModsTitleAskCloseCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
/* the box taken down, by whichever road: its hold on the mouse first, then the window */
static void ModsTitleAskClose()
{
    ::InterlockedExchange(&g_mtUp, 0);
    ::InterlockedExchange(&g_mtEsc, 0);
    const int m = ModsTitleAskCloseGuarded();
    const int r = UiModsWarnClose();
    if (m < 0 || r < 0) ErrorLog("[MODS] the mods question on HOST GAME could not be taken down cleanly (rc=" + coopui::PanelNum((long long)m) + "," + coopui::PanelNum((long long)r) + ")");
}
void UiModsTitleAskDrop(const char* why)
{
    if (::InterlockedCompareExchange(&g_mtUp, 0, 0) == 0) return;
    ModsTitleAskClose();
    DebugLog(std::string("[MODS] the mods question on HOST GAME is taken down, not answered: ") + why);
}
/* 1 = the question is on screen and the press waits for it; 0 = the press goes on */
static int ModsTitleAskStart(const coopworld::WorldRow& r)
{
    if (g_mtGo != 0)
    {
        g_mtGo = 0;
        if (r.folder == g_mtFolder) return 0;   /* this press carries the answer */
    }
    g_mtAnswer = coopmods::kMaNone;
    coopmods::ModsTitleFacts f;
    unsigned short port = 0;
    std::string why, worldId, txt;
    bool upgraded = false;
    const std::string opened = StoreIndexWorld();   /* a world this game already opened: any other one is refused until a restart */
    const int lock = PanelWorldLockHeld(r.folder);   /* held by this game's own world server = that one ends before this press starts the next */
    f.startsServer = (g_pressBusy == 0 && g_loadStage == 0 && PanelKeepPickRunning() == 0 && g_nbStopFailedKept == 0 && g_resetProc == 0
                      && (lock == 0 || (lock > 0 && g_nbProc != 0))
                      && coopcfg::CfgPortFieldOk(g_fPort, &port, &why) && coopworld::WorldFolderName(coopworld::WorldOrDefault(r.name, 0)) == r.folder
                      && (opened.empty() || opened == r.folder)) ? 1 : 0;
    f.idKnown = (PanelReadSmall(StoreTopDir() + "\\" + r.folder + "\\world.txt", &txt) && coopworld::WorldTxtParseId(txt, &worldId, &upgraded) && !worldId.empty()) ? 1 : 0;
    ModsTitleFile file;
    coopmods::ModList read, own;
    if (f.startsServer != 0 && f.idKnown != 0)
    {
        ModsTitleRead(r.folder, &file);
        file.list = coopmods::ModListAsked(file.list);   /* a list of the old form is asked about too when this game's own Kenshi files are changed */
        SettingsModListRead(&read);
        if (!coopmods::ModListAsSent(read, &own)) own = coopmods::ModList();
        f.held = file.held; f.haveList = file.have; f.tell = file.tell;
        f.ownWhole = coopmods::ModListEveryRowRead(own);
        f.same = (file.have != 0 && own.known && coopmods::ModListSame(file.list, own)) ? 1 : 0;
        f.ticked = UiModsAskTicked(worldId);
    }
    const int pick = coopmods::ModsTitleAskDecide(f);
    const std::string facts = "startsServer=" + coopui::PanelNum((long long)f.startsServer) + " idKnown=" + coopui::PanelNum((long long)f.idKnown) + " held=" + coopui::PanelNum((long long)f.held)
        + " worldHasList=" + coopui::PanelNum((long long)f.haveList) + " same=" + coopui::PanelNum((long long)f.same) + " ownListWhole=" + coopui::PanelNum((long long)f.ownWhole)
        + " ticked=" + coopui::PanelNum((long long)f.ticked);
    if (!coopmods::ModsAskIsQuestion(pick))
    {
        DebugLog("[MODS] HOST on '" + r.name + "': no mods question on HOST GAME (" + coopmods::ModsAskVerdictWord(pick) + "; " + facts + ")");
        return 0;
    }
    const coopmods::ModsAskWords w = coopmods::ModsAskWordsOf(pick, file.have != 0 ? coopmods::ModListDiff(file.list, own) : coopmods::ModDiff());
    g_mtFolder = r.folder; g_mtWorldId = worldId; g_mtShown = file.shown; g_mtOwn = own;
    const int shown = UiModsAskShow(w.title.c_str(), w.line1.c_str(), w.line2.c_str());
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    MyGUI::Widget* box = (shown == 1 && gui != 0) ? UiModsAskWindow(gui) : 0;
    if (box == 0)
    {
        ErrorLog("[MODS] the mods question could not be shown on HOST GAME (rc=" + coopui::PanelNum((long long)shown) + ") - the world is started and the question comes in the game");
        return 0;
    }
    ::InterlockedExchange(&g_mtEsc, 0);
    ::InterlockedExchange(&g_mtUp, 1);   /* before the box takes the mouse: from here on it is polled, and taken down after a fault */
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) { im->addWidgetModal(box); im->setKeyFocusWidget(box); }
    ++g_mtAsked;
    DebugLog("[MODS] " + std::string(coopmods::ModsAskVerdictWord(pick)) + " is on screen on HOST GAME, before the world is started: \"" + w.title + "\" / \"" + w.line1 + "\" / \"" + w.line2
             + "\" world='" + worldId + "' (" + facts + ") modsAskTitle=" + coopui::PanelNum(g_mtAsked));
    return 1;
}
/* TITLE PUMP, every tick while the question is up */
static void ModsTitleAskTick(MyGUI::Gui* gui, MyGUI::Widget* panel)
{
    g_mtGo = 0;   /* a fault in the repeated press can leave it set: the next HOST press asks again */
    if (::InterlockedCompareExchange(&g_mtUp, 0, 0) == 0) return;
    int ticked = 0;
    int answer = UiModsAskPoll(&ticked);
    if (::InterlockedExchange(&g_mtEsc, 0) != 0 && answer == coopmods::kMaNone) answer = coopmods::kMaClose;
    const coopworld::WorldRow* r = PanelPickedRow();
    const int stands = (panel != 0 && ::InterlockedCompareExchange(&g_panelWanted, 0, 0) != 0 && g_panelScreen == 1 && g_pressBusy == 0 && g_loadStage == 0
                        && r != 0 && r->folder == g_mtFolder && UiModsAskWindow(gui) != 0) ? 1 : 0;
    const int step = coopmods::ModsTitleStep(answer, stands);
    if (step == coopmods::kMtsStay) return;
    if (step == coopmods::kMtsDrop) { UiModsTitleAskDrop("HOST GAME with that world is not on screen any more"); return; }
    ModsTitleAskClose();
    if (step == coopmods::kMtsBack)
    {
        ++g_mtBack;
        DebugLog("[MODS] the mods question on HOST GAME: closed with its X or Escape - not answered, nothing started; back on HOST GAME. modsAskTitleBack=" + coopui::PanelNum(g_mtBack));
        UiFocusPanel(gui);
        return;   /* its tick, if set, belonged to a question that was not answered */
    }
    if (ticked != 0)
        DebugLog("[MODS] the mods question's tick is set on HOST GAME: this computer will not ask about world '" + g_mtWorldId + "' again while this player is its admin"
                 + (UiModsAskTickStore(g_mtWorldId) != 0 ? "" : " - but it could NOT be stored, so it will ask again"));
    if (answer == coopmods::kMaYes) ++g_mtYes; else ++g_mtNo;
    DebugLog(std::string("[MODS] the mods question on HOST GAME: ") + (answer == coopmods::kMaYes ? "YES - this game's mods become the world's list before its world server starts"
                                                                                                 : "NO - the world's list is left as it is")
             + "; HOST goes on. modsAskTitleYes=" + coopui::PanelNum(g_mtYes) + " modsAskTitleNo=" + coopui::PanelNum(g_mtNo));
    UiFocusPanel(gui);
    g_mtAnswer = answer;
    g_mtGo = 1;
    PanelApply(gui, kActGo, 1);
    g_mtGo = 0;
}
/* T-1584: the world a HOST press hosts once its one-time update backup has ended (UiTitleTickInner polls StoreUpdateBackupPoll) */
static void PanelHostGo(const std::string& name)
{
    g_fWorld = name;
    g_fSlot.clear();
    g_panelNotebookMine = 1;
    g_panelMode = 0;
    PanelGo();
}
static void PanelHostPress()
{
    if (!g_ubHostName.empty()) { PanelSetStatus(upbackup::StartLine(upbackup::kSideHost)); return; }   /* T-1584: a press while the backup runs */
    {   /* T-1584: HOST never rides on another backup (a joiner's): refused with that backup's own line until it ends */
        int ubRunSide = 0;
        if (StoreUpdateBackupBusy(&ubRunSide) != 0) { PanelSetStatus(upbackup::StartLine(ubRunSide)); DebugLog("[UI] HOST refused: a backup runs - press HOST again when it ends"); return; }
    }
    const coopworld::WorldRow* r = PanelPickedRow();
    if (r == 0)
    {
        ::InterlockedIncrement64(&g_panelInvalid);
        PanelSetStatus("No world is selected.");
        return;
    }
    bool ubDue = false;   /* the world's format number is below this build's - the one-time backup runs before the world is updated */
    unsigned int ubFound = 0;
    {   /* owner 429: a world folder a newer build wrote is not hosted - nothing is started and nothing in it is written (M4) */
        const std::string fp = StoreTopDir() + "\\" + r->folder + "\\" + swnames::kFormatFile;
        const bool exists = U8GetFileAttributes(fp.c_str()) != INVALID_FILE_ATTRIBUTES;
        std::string t, why; unsigned int found = 0;
        if (exists) PanelReadSmall(fp, &t);
        const int v = swformat::FormatDecide(swformat::FormatParse(exists, t, swformat::kKindWorld, &found, &why), found, swformat::kWorldFolderFormat);
        if (swformat::FormatRefuses(v))
        {
            if (v == swformat::kFormatRefuseUnreadable) ErrorLog("[UI] format.txt unreadable: " + why + " (" + fp + ")");
            ::InterlockedIncrement64(&g_panelArmRefused);
            ErrorLog("[UI] HOST '" + r->name + "' refused: " + fp + " says format " + coopui::PanelNum((long long)found) + " (" + swformat::FormatVerdictName(v)
                     + "); this build writes " + coopui::PanelNum((long long)swformat::kWorldFolderFormat) + " - nothing started");
            UiRaiseNoticeTitled(swformat::FormatHostRefusedText(), coopui::PressBoxTitle(0));
            return;
        }
        ubFound = found;
        ubDue = upbackup::HostDue(upcopy::HoldsWorld(StoreTopDir() + "\\" + r->folder, found), found);
    }
    if (ModsTitleAskStart(*r) != 0) return;   /* the press goes on with the answer (ModsTitleAskTick) */
    /* T-1584: not while a reset runs or while any world server holds the world's lock (PanelGo says why then) - no attempt, no mark */
    const int ubNotNow = ubDue ? upbackup::HostNotNow(g_resetProc != 0, PanelWorldLockHeld(r->folder) != 0) : -1;
    if (ubNotNow >= 0)
        DebugLog("[UPDATEBACKUP] HOST '" + r->name + "': no backup now (" + upbackup::OutcomeName(ubNotNow) + ") - nothing is marked; the world stays at format " + coopui::PanelNum((long long)ubFound) + " and is backed up at the next HOST");
    const int ubStart = ubDue && ubNotNow < 0 ? StoreUpdateBackupStartHost(r->folder, r->name, ubFound) : 0;
    if (ubStart < 0) { DebugLog("[UI] HOST refused: the last backup has ended but is not collected yet - press HOST again"); return; }   /* its end line shows at the next title frame */
    if (ubStart > 0)
    {
        g_ubHostName = r->name;
        g_ubLineShown = 1;
        PanelSetStatus(upbackup::StartLine(upbackup::kSideHost));
        DebugLog("[UI] HOST '" + r->name + "': the one-time backup before the update runs first - the world is hosted when it ends");
        return;
    }
    PanelHostGo(r->name);
}

/* mp5 (design-mpmenu1 section 5) - [C] GAME OPTIONS for the picked world.  The screen opens on what the world already
   holds (its options.txt beside world.txt), then this game's own live value, then the design's default; the host's
   earlier choices for the same world are shown on top.  Done keeps the rows the host changed; they go to the world
   with the Host press that arms (PanelOptHandOver), or at once (PanelOptDone) when this game already hosts that world - T-201 N1
   fold: a HOST press on the world already hosted, same port, arms nothing and only shows HOSTING, so Done is the way there. */
static void PanelOptOpen()
{
    const coopworld::WorldRow* r = PanelPickedRow();
    if (r == 0) { PanelSetStatus("No world is selected."); return; }
    if (g_resetProc != 0) { DebugLog("[UI] GAME OPTIONS pressed while a reset runs ('" + r->name + "') - nothing opened"); return; }
    std::map<std::string, std::string> rec;
    const int read = PanelReadWorldRules(r->folder, &rec);
    if (read < 0)
    {
        DebugLog("[UI] GAME OPTIONS pressed for '" + r->name + "' - its rules.txt is there and could not be read; nothing opened (never the old options.txt)");
        PanelSetStatus(coopui::PanelRulesUnreadableText());
        return;
    }
    g_optWorld = r->folder;
    const bool have = read != 0;
    if (have) ::InterlockedIncrement64(&g_optFileRead);
    int fromWorld = 0;
    for (int i = 0; i < coopui::kOptCount; ++i)
    {
        const coopui::OptDef& d = coopui::OptDefs()[i];
        std::string v;
        std::map<std::string, std::string>::const_iterator it = rec.find(d.key);
        /* the world's value as it is, outside the row's steps too; a value the world refuses is never shown: a refused rules.txt line
           as the world's value this game knows, else the host's live value */
        if (it != rec.end()) { v = coopui::OptCanon(i, it->second); if (!v.empty()) ++fromWorld; }
        if (v.empty() && it != rec.end()) v = coopui::OptCanon(i, SettingsWorldValueOf(r->folder, d.key));
        if (v.empty() && d.tab != coopui::kOptTabCoop) v = coopui::OptCanon(i, SettingsLiveValue(d.key));
        if (v.empty()) v = coopui::OptCanon(i, d.dflt);
        g_optBase[i] = v;
        g_optVal[i] = v;
    }
    int shownChosen = 0;
    if (g_optChosenWorld == g_optWorld)
        for (size_t k = 0; k < g_optChosen.size(); ++k)
            for (int i = 0; i < coopui::kOptCount; ++i)
                if (g_optChosen[k].first == coopui::OptDefs()[i].key) { g_optVal[i] = g_optChosen[k].second; ++shownChosen; }
    const int fee = coopui::OptIndexOfKey(swfee::kKeyAmount);   /* T-556: the box opens on the row's value */
    if (fee >= 0) { g_optFeeOpened = g_optVal[fee]; g_optFeeTyped = g_optVal[fee]; }
    g_optTab = coopui::kOptTabDifficulty;
    g_panelScreen = 6;
    ::InterlockedIncrement64(&g_optOpened);
    DebugLog("[UI] mp5: Game options for world '" + g_optWorld + "' - " + (read == 2 ? "rules.txt " : "options.txt ") + (have ? "read, " + coopui::PanelNum(fromWorld) + " of the screen's rows recorded" : std::string("absent"))
             + (shownChosen ? ", " + coopui::PanelNum(shownChosen) + " earlier choice(s) shown" : std::string()));
}
/* Screen 6 in a running world: the world's CURRENT rules - the world server's last OPTIONS map (SettingsWorldValueOf, the world this game's
   record index is of), else this game's own live value for a Kenshi row, else the row's default. Nothing chosen on the title screen
   is shown on top. Returns how many rows came from the world's map. */
static std::string PanelOptWorldValue(int i, const std::string& folder, int* fromWorld)
{
    const coopui::OptDef& d = coopui::OptDefs()[i];
    std::string v = folder.empty() ? std::string() : coopui::OptCanon(i, SettingsWorldValueOf(folder, d.key));
    if (!v.empty() && fromWorld != 0) ++*fromWorld;
    if (v.empty() && d.tab != coopui::kOptTabCoop) v = coopui::OptCanon(i, SettingsLiveValue(d.key));
    if (v.empty()) v = coopui::OptCanon(i, d.dflt);
    return v;
}
static int PanelOptOpenInWorld()
{
    const std::string folder = StoreIndexWorld();
    int fromWorld = 0;
    for (int i = 0; i < coopui::kOptCount; ++i)
    {
        const std::string v = PanelOptWorldValue(i, folder, &fromWorld);
        g_optBase[i] = v;
        g_optVal[i] = v;
    }
    g_optWorldGen = SettingsWorldValuesGen();
    const int fee = coopui::OptIndexOfKey(swfee::kKeyAmount);
    if (fee >= 0) { g_optFeeOpened = g_optVal[fee]; g_optFeeTyped = g_optVal[fee]; }
    g_optTab = coopui::kOptTabDifficulty;
    g_optInWorld = 1;
    g_optWorldDone = 0;
    g_optCtlShown = -1;
    g_optWorldTitle = ConfigWorldKey();
    if (g_optWorldTitle.empty()) g_optWorldTitle = folder;
    g_panelScreen = 6;
    ::InterlockedIncrement64(&g_optOpened);
    return fromWorld;
}
/* The world's rules moved while screen 6 is up (another admin's change, a rules.txt edit): a row this player has not changed shows the
   new value; a changed row keeps the player's choice, which DONE then measures against the world's new value. 1 = a row moved. */
static int PanelOptWorldRefresh()
{
    const long gen = SettingsWorldValuesGen();
    if (gen == g_optWorldGen) return 0;
    g_optWorldGen = gen;
    const std::string folder = StoreIndexWorld();
    const int fee = coopui::OptIndexOfKey(swfee::kKeyAmount);
    const bool feeAsOpened = fee >= 0 && g_optFeeTyped == g_optFeeOpened;
    int moved = 0;
    std::string what;
    for (int i = 0; i < coopui::kOptCount; ++i)
    {
        const std::string v = PanelOptWorldValue(i, folder, 0);
        if (v == g_optBase[i]) continue;
        if (g_optVal[i] == g_optBase[i] && (i != fee || feeAsOpened)) g_optVal[i] = v;
        g_optBase[i] = v;
        what += " " + std::string(coopui::OptDefs()[i].key) + "=" + v;
        ++moved;
    }
    if (feeAsOpened && g_optVal[fee] != g_optFeeOpened) { g_optFeeOpened = g_optVal[fee]; g_optFeeTyped = g_optVal[fee]; }
    if (moved != 0)
        DebugLog("[UI] GAME OPTIONS in the world: the world's rules changed while the screen is up -" + what + " (a row this player changed keeps its choice)");
    return moved != 0 ? 1 : 0;
}
/* DONE in a running world: an admin's changed rows go to the world server now (settings.cpp SettingsWorldChange - the OPTIONS message
   the HOST screen's rows use: stored, said in every game's chat, played by every game) or are dropped with a log line; a game that is
   not an admin now sends nothing. The window then closes. */
static void PanelOptDoneInWorld()
{
    const int fee = coopui::OptIndexOfKey(swfee::kKeyAmount);   /* an empty fee box goes back to the value it opened with */
    if (fee >= 0) { g_optVal[fee] = coopui::OptFeeBoxValue(g_optFeeTyped, g_optFeeOpened); g_optFeeTyped = g_optVal[fee]; }
    const int admin = AdminNow() ? 1 : 0;   /* asked again: the standing may have ended while the screen was up */
    std::vector<std::pair<std::string, std::string> > ch;
    if (admin != 0) ch = coopui::OptChanged(g_optVal, g_optBase);
    std::string what;
    for (size_t k = 0; k < ch.size(); ++k) what += " " + ch[k].first + "=" + ch[k].second;
    const int sent = ch.empty() ? 0 : SettingsWorldChange(ch);
    ::InterlockedIncrement64(&g_optDoneCount);
    DebugLog("[UI] GAME OPTIONS DONE in the world '" + g_optWorldTitle + "': admin=" + coopui::PanelNum((long long)admin)
             + " changes sent " + coopui::PanelNum((long long)ch.size()) + (what.empty() ? std::string(" (none)") : ":" + what)
             + (ch.empty() ? std::string() : sent ? std::string(" - to the world server now") : std::string(" - NOT sent: dropped, nothing held")));
    g_optWorldDone = 1;   /* the screen stays 6 until the window closes at this tick's end (UiHostingWorldBody) */
}
/* The rows that already went (g_optHanded) are only those the world STORED (settings.cpp SettingsHostRowsStored): a press or Done whose
   rows never reached the world leaves them chosen, and the next press sends them again. */
static void PanelOptTakeStored()
{
    std::vector<std::pair<std::string, std::string> > stored;
    if (SettingsHostRowsStored(g_optHandedWorld, &stored) > 0) stewardrules::MarkStored(&g_optHanded, stored);
}
/* A hand-over for `world`: the rows that went for another world are forgotten. */
static void PanelOptHandedFor(const std::string& world)
{
    PanelOptTakeStored();
    if (g_optHandedWorld != world) { g_optHandedWorld = world; g_optHanded.clear(); }
}
static void PanelOptDone()
{
    PanelOptTakeStored();
    /* mp5b review: showing the choices in Kenshi's New Game Advanced window (settings.cpp NgLock) writes them into the
       live options, which this screen then reads as its starting point - a row chosen earlier for this world now
       equals its base and OptChanged alone would drop it. Such a row stays chosen, at the value on screen. */
    std::vector<std::pair<std::string, std::string> > prev;
    if (g_optChosenWorld == g_optWorld) prev = g_optChosen;
    const int fee = coopui::OptIndexOfKey(swfee::kKeyAmount);   /* T-556: an empty fee box goes back to the value it opened with */
    if (fee >= 0) { g_optVal[fee] = coopui::OptFeeBoxValue(g_optFeeTyped, g_optFeeOpened); g_optFeeTyped = g_optVal[fee]; }
    g_optChosen = coopui::OptChanged(g_optVal, g_optBase);
    if (g_optHandedWorld == g_optWorld)   /* a row changed on this visit is the player's choice again, even at a value that went before */
        for (size_t k = 0; k < g_optChosen.size(); ++k)
            for (size_t h = g_optHanded.size(); h-- > 0;)
                if (g_optHanded[h].first == g_optChosen[k].first) g_optHanded.erase(g_optHanded.begin() + h);
    for (size_t k = 0; k < prev.size(); ++k)
    {
        bool have = false;
        for (size_t m = 0; m < g_optChosen.size() && !have; ++m) have = g_optChosen[m].first == prev[k].first;
        if (have) continue;
        for (int i = 0; i < coopui::kOptCount; ++i)
            if (coopui::OptDefs()[i].key == prev[k].first) { g_optChosen.push_back(std::make_pair(prev[k].first, g_optVal[i])); break; }
    }
    g_optChosenWorld = g_optWorld;
    ::InterlockedIncrement64(&g_optDoneCount);
    std::string what;
    for (size_t k = 0; k < g_optChosen.size(); ++k) what += " " + g_optChosen[k].first + "=" + g_optChosen[k].second;
    g_panelScreen = 1;
    const bool hostingThis = ConfigRole() == kRoleHost && ConfigArmGen() > 0 && PanelUsedWorld() == g_optWorld;
    int sent = 0;
    /* a game that sets this world's rules and keeps its record (every hosting but the world's first) sends only the rows changed on
       this visit: an admin's change in the game. A row chosen on an earlier visit went with the HOST press and is not sent again. */
    if (hostingThis)
    {
        sent = SettingsHostChoices(SettingsKeepsRecord() ? coopui::OptChanged(g_optVal, g_optBase) : g_optChosen);
        ::InterlockedIncrement64(&g_optHandedOver);
        PanelOptHandedFor(g_optWorld);   /* the rows count as gone once the world stores them */
    }
    DebugLog("[UI] mp5: Game options Done for world '" + g_optWorld + "' - " + coopui::PanelNum((long long)g_optChosen.size()) + " row(s) changed:"
             + (what.empty() ? std::string(" none") : what) + (hostingThis ? (sent ? " - this game hosts it: sent to the world record now" : " - this game hosts it: sent when the world's record arrives") : " - kept for the Host press"));
    if (hostingThis) PanelSetStatus(sent ? "Game options applied." : "Game options will apply when the world starts.");
    else PanelSetStatus(g_optChosen.empty() ? "No game options were changed." : "Game options will apply when you press HOST.");
}
/* The rows the press carries (stewardrules.h HostPressRows): at a world's first hosting every row chosen for it, as the host's settings;
   for a world that already has rules the rows chosen for it that have not already gone, as the owner's change (settings.cpp
   HostChoicesSend) - the world's other rules untouched; rows chosen for another world never. */
static void PanelOptHandOver()
{
    const bool mine = !g_optChosenWorld.empty() && g_optChosenWorld == g_worldSel;
    const bool first = SettingsFirstHosting();
    PanelOptTakeStored();
    std::vector<std::pair<std::string, std::string> > rows;
    const int how = stewardrules::HostPressRows(first, mine, g_optChosen, g_optHandedWorld == g_worldSel ? g_optHanded : std::vector<std::pair<std::string, std::string> >(), &rows);
    const int sent = SettingsHostChoices(rows);
    if (how == stewardrules::kPressSendsNone) return;
    PanelOptHandedFor(g_worldSel);   /* the rows count as gone once the world stores them */
    ::InterlockedIncrement64(&g_optHandedOver);
    std::string what;
    for (size_t k = 0; k < rows.size(); ++k) what += " " + rows[k].first + "=" + rows[k].second;
    if (how == stewardrules::kPressSendsOwnerChange)
        DebugLog("[UI] mp5: Host for '" + g_worldSel + "' (a world with rules) carries " + coopui::PanelNum((long long)rows.size()) + " Game options change(s):" + what
                 + " - " + (sent ? "sent to the world record now" : "sent as the owner's change when the world starts") + "; the world's other rules unchanged");
    else
        DebugLog("[UI] mp5: Host for '" + g_worldSel + "' carries " + coopui::PanelNum((long long)rows.size()) + " Game options choice(s) - "
                 + (sent ? "sent to the world record now" : "sent when the world's record arrives, and written over this game's values at its load"));
}
static void PanelOptAction(int act)
{
    if (act == kActGameOptions) { if (g_panelScreen == 1) PanelOptOpen(); return; }
    if (g_panelScreen != 6) return;
    if (act >= kActOptTab0 && act <= kActOptTab0 + 2) { g_optTab = act - kActOptTab0; g_optModsAsking = 0; return; }
    if (act == kActOptTab3) { g_optTab = coopui::kOptTabMods; return; }   /* T-247: the fourth tab's code is past the first three's range */
    if (act == kActModsOrder || ((act == kActModsYes || act == kActModsNo) && (g_optModsAsking == kOptModsAskOrder || OptModsAfterYes())))
    {   /* T-1375 (the approved page version 3 sections 1 and 2): PUT MY MODS IN THE WORLD'S ORDER - anyone (it changes only this game), in
           a running world, while only the order differs; asked first (MOD ORDER, YES / NO); after YES the sentence with OK */
        int haveList = 0; coopmods::ModList wl; std::string by, at; unsigned flags = 0; long long seq = 0;
        const bool known = g_optInWorld != 0 && StoreWorldMods(&haveList, &wl, &by, &at, &flags, &seq) != 0;
        const int st = known ? coopmods::ModsOrderTabState(haveList, wl, StoreOwnMods(), g_modsOrderWrittenFor) : coopmods::kMoTabNone;
        if (act == kActModsOrder)
        {
            if (st != coopmods::kMoTabButton) { DebugLog("[UI] MODS tab: PUT MY MODS IN THE WORLD'S ORDER refused - " + std::string(g_optInWorld == 0 ? "not in a world" : "only the order does not differ now (or the new order already waits for a restart)")); g_optModsAsking = 0; return; }
            g_optModsAsking = kOptModsAskOrder;
            DebugLog("[UI] MODS tab: PUT MY MODS IN THE WORLD'S ORDER pressed - the MOD ORDER box asks first (YES / NO)");
            return;
        }
        if (OptModsAfterYes() || act == kActModsNo)
        {
            DebugLog(OptModsAfterYes() ? "[UI] MODS tab: the after-YES MOD ORDER box closed (OK)" : "[UI] MODS tab: MOD ORDER - NO, nothing written");
            g_optModsAsking = 0;
            return;
        }
        if (st == coopmods::kMoTabButton && SettingsModsPutInWorldOrder(wl) != 0)
        {
            g_modsOrderWrittenFor = wl.active;
            g_optModsAsking = kOptModsAskOrderDone;
            DebugLog("[UI] MODS tab: YES on the MOD ORDER box - this game's mod order now matches the world's; the after-YES sentence is shown and the tab's line says the new order waits for a restart");
            return;
        }
        g_optModsAsking = st == coopmods::kMoTabButton ? kOptModsAskOrderFailed : 0;
        ModsOrderWriteFailed(st == coopmods::kMoTabButton ? "MODS tab" : "MODS tab - only the order no longer differs", st == coopmods::kMoTabButton ? 1 : 0);
        return;
    }
    if (act == kActModsUse || act == kActModsYes || act == kActModsNo)
    {   /* T-247 (section 2): USE MY MODS FOR THIS WORLD - admins only, in a running world; asked first */
        if (g_optInWorld == 0 || UiOptAdminNow() == 0) { DebugLog("[UI] MODS tab: USE MY MODS refused - " + std::string(g_optInWorld == 0 ? "not in a world" : "this game is not an admin now")); g_optModsAsking = 0; return; }
        if (act == kActModsUse) { g_optModsAsking = kOptModsAskUse; DebugLog("[UI] MODS tab: USE MY MODS FOR THIS WORLD pressed - the question is up"); return; }
        g_optModsAsking = 0;
        if (act == kActModsNo) { DebugLog("[UI] MODS tab: USE MY MODS - NO, nothing sent"); return; }
        AdminUseMyMods("GAME OPTIONS' MODS tab (YES)", StoreModsShown());
        return;
    }
    if (act == kActOptDone) { if (g_optInWorld != 0) PanelOptDoneInWorld(); else PanelOptDone(); return; }
    if (UiOptControlsLit() == 0)   /* in a running world a game that is not an admin now changes nothing here (its controls are greyed) */
    {
        DebugLog("[UI] GAME OPTIONS in the world: a change refused - this game is not an admin now (action " + coopui::PanelNum((long long)act) + ")");
        return;
    }
    if (act == kActOptDefaults)
    {
        /* The open tab only.  Attacks on your base and limb loss have no fixed default here: they go back to this
           player's own Options values. */
        for (int i = 0; i < coopui::kOptCount; ++i)
        {
            const coopui::OptDef& d = coopui::OptDefs()[i];
            if (d.tab != (int)g_optTab) continue;
            const std::string v = coopui::OptCanon(i, d.dflt[0] != 0 ? std::string(d.dflt) : SettingsLiveValue(d.key));
            if (!v.empty()) g_optVal[i] = v;
            if (!v.empty() && d.kind == coopui::kOptKindAmount) g_optFeeTyped = v;   /* T-556: the box shows the default */
        }
        return;
    }
    int dir = 1;
    const int row = coopui::OptActRow(act, &dir);   /* T-1392 review fix 1: the row codes' one table (the tenth and eleventh rows' are past the first nine's ranges) */
    const int i = row < 0 ? -1 : coopui::OptIndexShown((int)g_optTab, row, g_optVal);   /* T-1392: the row as it is on screen */
    if (i >= 0 && coopui::OptRowLit(i, g_optVal)) g_optVal[i] = coopui::OptStep(i, g_optVal[i], dir);   /* T-1096: a greyed row cannot be changed */
}

/* T-290 - PASSWORD REQUIRED.  JOIN: the typed password for this join (memory only, never logged), then JOIN GAME's own press - the
   same address and the same arming path (PanelGo) - on JOIN GAME, which shows Connecting with CANCEL; a refusal for the password
   brings this screen back.  CANCEL (or BACK): JOIN GAME with its opening line.  Either way the box is emptied. */
static void PanelPwCancel()
{
    DebugLog(std::string("[UI] CANCEL on ") + (g_pwAdmin != 0 ? "JOIN AS ADMIN" : "PASSWORD REQUIRED") + " - JOIN GAME with its opening line");
    g_pwAdmin = 0;
    g_fJoinPw.clear();
    g_panelMode = 1;
    g_panelScreen = 2;
    PanelIntro();
}
static void PanelPwJoin()
{
    if (g_fJoinPw.empty()) return;   /* JOIN is greyed while the box is empty (PanelPwJoinLit) */
    if (StoreLeftForTitle() != 0) { g_pwAdmin = 0; g_fJoinPw.clear(); g_panelMode = 1; g_panelScreen = 2; PanelIntro(); (void)PanelTitleLeftRefuses(1); return; }   /* back on JOIN GAME, which says it; the typed text goes */
    if (IdBoxRefuseHostJoin("JOIN")) { g_fJoinPw.clear(); return; }   /* PP3d, as on JOIN GAME; the panel closes, the text goes */
    if (g_pwAdmin != 0)
    {   /* T-247 (owner 1692): JOIN AS ADMIN's JOIN - the world's password (if any) stays as the last join had it; the typed one is the door's login */
        SetJoinAdminPassword(g_fJoinPw);
        g_adminJoinPending = 1;
        g_pwAdmin = 0;
        DebugLog("[UI] JOIN on JOIN AS ADMIN - an admin password typed (never logged); JOIN GAME's join again, to the same address, the password shown at the door as a login");
    }
    else
    {
        SetJoinPassword(g_fJoinPw);
        g_joinPwFromLever = 0;   /* the typed password, not a lever's, goes with this press (PanelGo below keeps it) */
        DebugLog(std::string("[UI] JOIN on PASSWORD REQUIRED - ") + (g_fJoinPw.empty() ? "no password typed" : "a password typed")
                 + "; JOIN GAME's join again, to the same address");
    }
    g_fJoinPw.clear();
    g_panelMode = 1;
    g_panelScreen = 2;
    PanelIntro();
    SettingsHostChoices(std::vector<std::pair<std::string, std::string> >());   /* as JOIN GAME's press: a joiner hands no host choices on */
    PanelGo();
}

/* JOIN GAME'S FRIENDS LIST.  Read again (one Steam pass, net/steam_friends.cpp) when its generation moved - a friend's presence changed,
   REFRESH, the TEST-ONLY lever - while JOIN GAME is up; the picked row follows its friend's id.  With no rows the line in its place says
   why (steamfriends::ListShows).  JOIN GAME's opening line follows whether rows are listed. */
static void PanelPushFriends(MyGUI::Gui* gui)
{
    if (g_panelScreen != 2) return;
    const UiNames& n = NM();
    MyGUI::MultiListBox* ml = UiMulti(gui, n.friendList);
    const long gen = SteamFriendsGen();
    if (gen != g_friendListShownGen)
    {
        std::vector<steamfriends::FriendRow> rows;
        const int shows = SteamFriendsShows(&rows);
        g_friendRows = rows;
        g_friendShows = shows;
        g_friendListShownGen = gen;
        if (ml != 0)
        {
            ml->removeAllItems();
            for (size_t k = 0; k < g_friendRows.size(); ++k)
            {
                const steamfriends::FriendRow& r = g_friendRows[k];
                ml->addItem(MyGUI::UString(steamfriends::ScreenText(r.name).c_str()));
                ml->setSubItemNameAt(1, k, MyGUI::UString(steamfriends::WorldCell(r).c_str()));
                ml->setSubItemNameAt(2, k, MyGUI::UString(steamfriends::PlayersCell(r).c_str()));
                ml->setSubItemNameAt(3, k, MyGUI::UString(steamfriends::PasswordCell(r)));
            }
            ml->setVisible(shows == steamfriends::kShowList);
        }
        MyGUI::EditBox* e = UiEdit(gui, n.friendEmpty);
        if (e != 0) { e->setCaption(MyGUI::UString(steamfriends::ListLine(shows))); e->setVisible(shows != steamfriends::kShowList); }
        bool still = false;
        for (size_t k = 0; k < g_friendRows.size(); ++k) if (g_friendRows[k].id == g_friendSelId) still = true;
        if (!still) { g_friendSelId = 0; g_friendSelName.clear(); }
    }
    if (ml != 0)
    {
        size_t want = MyGUI::ITEM_NONE;
        for (size_t k = 0; k < g_friendRows.size(); ++k) if (g_friendRows[k].id == g_friendSelId) want = k;
        if (ml->getIndexSelected() != want) ml->setIndexSelected(want);
    }
    MyGUI::Button* b = UiBtn(gui, n.friendRefreshBtn);
    if (b != 0) b->setEnabled(g_friendShows == steamfriends::kShowList || g_friendShows == steamfriends::kShowNobodyHosting);
}
/* INVITE FRIENDS' LIST: the friends online now, read from Steam as the screen opens and again when the friends' generation moves (a
   friend's presence changed, the TEST-ONLY lever) while it is up; the picked row follows its friend.  No rows: the line in the list's
   place.  INVITE is lit while a row is picked. */
static void PanelPushInvite(MyGUI::Gui* gui)
{
    if (g_panelScreen != 9) return;
    const UiNames& n = NM();
    MyGUI::MultiListBox* ml = UiMulti(gui, n.inviteList);
    const long gen = SteamFriendsGen();
    if (gen != g_inviteShownGen)
    {
        SteamInviteRows(&g_inviteRows);
        g_inviteShownGen = gen;
        DebugLog("[UI] INVITE FRIENDS: " + coopui::PanelNum((long long)g_inviteRows.size()) + " online");
        if (ml != 0)
        {
            ml->removeAllItems();
            for (size_t k = 0; k < g_inviteRows.size(); ++k)
            {
                ml->addItem(MyGUI::UString(steamfriends::ScreenText(g_inviteRows[k].name).c_str()));
                ml->setSubItemNameAt(1, k, MyGUI::UString(steamfriends::InviteStatusText(g_inviteRows[k].status)));
            }
            ml->setVisible(!g_inviteRows.empty());
        }
        MyGUI::EditBox* e = UiEdit(gui, n.inviteEmpty);
        if (e != 0) { e->setCaption(MyGUI::UString(steamfriends::kInviteNoneText)); e->setVisible(g_inviteRows.empty()); }
        bool still = false;
        for (size_t k = 0; k < g_inviteRows.size(); ++k) if (g_inviteRows[k].id == g_inviteSelId) still = true;
        if (!still) g_inviteSelId = 0;
    }
    if (ml != 0)
    {
        size_t want = MyGUI::ITEM_NONE;
        for (size_t k = 0; k < g_inviteRows.size(); ++k) if (g_inviteRows[k].id == g_inviteSelId) want = k;
        if (ml->getIndexSelected() != want) ml->setIndexSelected(want);
    }
    MyGUI::Button* b = UiBtn(gui, n.inviteSendBtn);
    if (b != 0) b->setEnabled(g_inviteSelId != 0);
}
/* JOIN on JOIN GAME: with a friend's row picked, that friend's game is read again from Steam now (the live read at the press) and a
   different version is CAN'T JOIN with the version sentence - nothing is dialled; otherwise the press dials the friend (PanelJoinDialAddr).
   With no row picked the IP ADDRESS box's address is dialled as before.  0 = refused (the box is up). */
static int PanelFriendPress()
{
    const int from = g_friendJoinFrom;
    g_friendJoinFrom = steamfriends::kFromList;
    g_friendJoinId = 0;   /* 0 until a friend's game is dialled */
    if (g_friendSelId == 0) return 1;
    steamfriends::FriendRow r;
    int found = SteamFriendRowNow(g_friendSelId, &r) ? 1 : 0;
    for (size_t k = 0; found == 0 && k < g_friendRows.size(); ++k) if (g_friendRows[k].id == g_friendSelId) { r = g_friendRows[k]; found = 1; }
    if (from == steamfriends::kFromList) DebugLog("[NET] steam join request (source list)");
    if (found != 0 && r.sameVersion == 0)
    {
        ::InterlockedIncrement64(&g_pressFailed);
        ErrorLog("[UI] JOIN on a friend's game that runs a different version of the mod - the CAN'T JOIN box (version); nothing dialled");
        ::InterlockedExchange(&g_panelWanted, 0);   /* the box shows once the panel is down; its OK brings JOIN GAME back */
        UiRaiseNoticeTitled(coopui::PanelRefusalText(0, ""), coopui::PressBoxTitle(1));
        g_pressBoxReturn = 2;
        PanelIntro();
        return 0;
    }
    g_friendJoinId = g_friendSelId;   /* its line says Connecting... (no name, no id) */
    DebugLog(std::string("[UI] JOIN on a friend's game - dialled over Steam; that friend's row ") + (found != 0 ? "read again from Steam now" : "not readable now (the dial will say)"));
    return 1;
}
static void PanelApply(MyGUI::Gui* gui, int act, int havePanel);
/* A Steam join request (its "Join Game" or an accepted invite, the launch command line, the steamjoin lever) at the title screen: JOIN GAME
   opens with that friend's game picked and its JOIN is pressed - the same press as a pick in the list. */
static void PanelFriendJoinStart(MyGUI::Gui* gui, int havePanel, unsigned long long id, const std::string& name, int from)
{
    if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) == 0)
    {
        PanelDefaults();
        g_fHostPw.clear(); g_fJoinPw.clear(); g_hostPwShown = 0;   /* T-290: the PASSWORD boxes start empty each time the panel opens */
        UiClearNotice();
        IdBoxClear();
        ::InterlockedExchange(&g_panelWanted, 1);
        ::InterlockedIncrement64(&g_panelOpened);
    }
    PanelProfModeEnd("a Steam join request");
    g_panelMode = 1;
    g_panelScreen = 2;
    g_friendSelId = id;
    g_friendSelName = name;
    g_friendJoinFrom = from;
    PanelIntro();
    DebugLog(std::string("[UI] a Steam join request (source ") + steamfriends::SourceWord(from) + ") - JOIN GAME with that friend's game picked, JOIN pressed");
    PanelApply(gui, kActGo, havePanel);
    if (havePanel != 0) PanelPush(gui);
}
/* Title pump: the friends list follows its generation while JOIN GAME is up, and a waiting join request starts when no press or load
   is in progress. */
static void PanelFriendTick(MyGUI::Gui* gui, int havePanel)
{
    if (havePanel != 0 && g_panelScreen == 2 && SteamFriendsGen() != g_friendListShownGen) { PanelPushFriends(gui); PanelPushStatus(gui, 1); }
    if (g_pressBusy != 0 || g_loadStage != 0) return;
    unsigned long long id = 0;
    std::string name;
    int from = 0;
    if (!SteamJoinTake(&id, &name, &from)) return;
    if (PanelHostingNow())   /* hosting is being in a world: the in-world CAN'T JOIN box */
    {
        const int rc = UiJoinRefuseShow(steamfriends::InWorldRefuseText(name).c_str());
        DebugLog(std::string("[UI] a Steam join request (source ") + steamfriends::SourceWord(from) + ") while this game hosts - CAN'T JOIN shown"
                 " (quit Kenshi, then accept the invite again; rc=" + coopui::PanelNum((long long)rc) + ")");
        return;
    }
    PanelFriendJoinStart(gui, havePanel, id, name, from);
}

/* `havePanel` is the LIVE answer from this tick's own lookup, not a remembered one.  Without it, an
   action that arrives on the frame the panel was destroyed would push module state into widgets that
   are gone and book a dozen panelMissing for something that is not a defect. */
static void PanelApply(MyGUI::Gui* gui, int act, int havePanel)
{
    if (StoreUpdateBackupBusy(0) != 0)   /* T-1584: a backup runs */
    {
        const int ubWait = upbackup::PanelActWhileBackup(act == kActBack, act == kActClose || act == kActToggle, g_panelScreen == 7, act == kActProfDelete);
        if (ubWait == upbackup::kActWaits) { ::InterlockedIncrement64(&g_pressIgnored); return; }   /* JOIN, DELETE WORLD, RESET, a profile's DELETE: greyed or refused */
        if (ubWait == upbackup::kActAbandons)   /* CANCEL: the copy is abandoned (failed, marked); a waiting HOST is dropped, a joiner's CANCEL / BACK goes on below */
        {
            StoreUpdateBackupAbandon("CANCEL");
            if (!g_ubHostName.empty()) { DebugLog("[UI] CANCEL - the backup is abandoned and the HOST that waited for it is dropped"); g_ubHostName.clear(); if (havePanel) PanelPush(gui); return; }
        }
    }
    if (g_pressBusy != 0)   /* T-201 N1: a press in progress - CANCEL (BACK's place) and Escape stop it; everything else is greyed */
    {
        if (act == kActBack) { PressCancel("CANCEL"); if (havePanel) PanelPush(gui); return; }
        if (act != kActToggle && act != kActClose) { ::InterlockedIncrement64(&g_pressIgnored); return; }
        PressCancel(act == kActClose ? "X / Escape" : "the MULTIPLAYER button");   /* T-201 N1 fold: then the panel closes - X, Escape and MULTIPLAYER alike */
    }
    if (g_loadStage != 0)   /* T-201 PP6': CANCEL / X / Escape leave while the world admits the profile; T-220: and while the line waits for the
                               engine (stage 2 - nothing posted yet); nothing once the post can go (coopui::LoadCancelAllowed) */
    {
        const int canCancel = coopui::LoadCancelAllowed(g_loadStage);
        if (canCancel != 0 && act == kActBack) { LoadCancel("CANCEL"); if (havePanel) PanelPush(gui); return; }
        if (canCancel == 0 || (act != kActToggle && act != kActClose)) { ::InterlockedIncrement64(&g_pressIgnored); return; }
        LoadCancel(act == kActClose ? "X / Escape" : "the MULTIPLAYER button");
    }
    if (coopui::OptActRouted(act)) { PanelOptAction(act); if (havePanel) PanelPush(gui); return; }   /* mp5; T-1096: the tenth row; T-1392 review fix 1: the eleventh row's codes too - one pure table (panelstatus.h, tested offline) */
    if (act >= kActProfPick && act <= kActChooseProfile)   /* prof3; ui2: the list's pick is read back here, on the title pump */
    { PanelProfAction(act, (act == kActProfPick && havePanel) ? UiListPicked(gui, NM().profList) : MyGUI::ITEM_NONE); if (havePanel) PanelPush(gui);
      if (havePanel && act == kActProfPick) UiFocusPanel(gui);   /* ui2b: Escape reaches the window again after a pick */
      return; }
    switch (act)
    {
        case kActToggle:
            if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) != 0)
            {
                ::InterlockedExchange(&g_panelWanted, 0);
            }
            else
            {
                PanelDefaults();
                g_fHostPw.clear(); g_fJoinPw.clear(); g_hostPwShown = 0;   /* T-290: the PASSWORD boxes start empty each time the panel opens */
                g_panelFailStreak = 0;
                /* Opening the panel is the player asking again, so the give-up notice comes down with
                   the same click that starts the fresh set of tries. */
                UiClearNotice();
                IdBoxClear();   /* PP3d: opening the panel is CANCEL for the identity box (HOST / JOIN stay refused) */
                g_panelScreen = 0;   /* mp1: MULTIPLAYER opens on the Multiplayer screen (design-mpmenu1 section 2) ... */
                if (PanelHostingNow())   /* T-201 N1 fold (finding 1a): ... or, while this game hosts, on HOSTING - nothing is left or restarted */
                {
                    DebugLog("[UI] MULTIPLAYER while hosting - the HOSTING screen, hosting untouched");
                    PanelHostingOpen();
                }
                ::InterlockedExchange(&g_panelWanted, 1);
                ::InterlockedIncrement64(&g_panelOpened);
            }
            return;
        case kActClose:
            ::InterlockedExchange(&g_panelWanted, 0);
            return;
        case kActModeHost:
        case kActModeJoin:
        {
            PanelProfModeEnd("HOST GAME / JOIN GAME opened");
            /* T-201 N1b (owner 166): HOST GAME / JOIN GAME open their screen - PLAYER NAME is on it, kept by HOST / JOIN. */
            if (StoreProfilesWaiting())   /* prof3: still connected and nothing picked - Host a game / Join a game lead back to the profiles */
            {
                DebugLog("[UI] prof3: this game still waits for a profile pick - the Your profiles screen again");
                PanelProfOpen();
                if (havePanel) PanelPush(gui);
                return;
            }
            g_panelMode   = (act == kActModeHost) ? 0 : 1;
            g_panelScreen = (act == kActModeHost) ? 1 : 2;
            if (act == kActModeHost) { g_fHostPw.clear(); g_hostPwShown = 0; }   /* T-290: the host types the password each time it hosts */
            PanelIntro();
            if (act == kActModeHost) PanelScanWorlds();   /* mp3: the list is read from disk when the screen opens */
            if (havePanel) PanelPush(gui);
            return;
        }
        case kActBack:
            /* mp1: Back on the Host or Join screen goes to the Multiplayer screen; on the Multiplayer screen it closes. */
            if (g_panelScreen == 8) { PanelPwCancel(); if (havePanel) PanelPush(gui); return; }   /* T-290: PASSWORD REQUIRED's way back is its CANCEL */
            if (g_panelScreen == 9) { g_panelScreen = 5; g_inviteSay.clear(); DebugLog("[UI] INVITE FRIENDS: BACK - HOSTING"); if (havePanel) PanelPush(gui); return; }   /* INVITE FRIENDS' way back is HOSTING */
            if (g_panelScreen == 0) { ::InterlockedExchange(&g_panelWanted, 0); return; }
            if (g_panelScreen == 7)   /* prof3: LEAVE - the Join screen's own way back (there is no disconnect yet): to the Multiplayer screen */
            {
                if (g_profDlg != 0) g_profDlg = 0;
                else if (g_profMode == 1) { DebugLog("[UI] BACK on PROFILES (CHANGE) - HOST GAME, nothing chosen"); g_profMode = 0; g_panelScreen = 1; }
                else if (g_panelMode == 1)   /* T-201 PP6' (owner 159): BACK disconnects and returns to JOIN GAME */
                {
                    DebugLog("[UI] BACK on PROFILES - this game leaves the world; JOIN GAME");
                    ConfigLeave("BACK on PROFILES");
                    g_panelScreen = 2;
                    PanelIntro();
                }
                else { DebugLog("[UI] prof3: LEAVE pressed - back to the Multiplayer screen"); g_panelScreen = 0; }
                if (havePanel) PanelPush(gui);
                return;
            }
            /* mp3: a dialog's Back is its Cancel.  T-201 N1 fold (finding 6, manager decision): the Hosting screen's Back keeps
               hosting and goes to the Multiplayer screen, like Escape / MULTIPLAYER / X; leaving is the in-game EXIT GAME. A port
               that could not be opened never reaches HOSTING now (it is a CAN'T HOST box), so its branch is gone. */
            if (g_panelScreen == 5) DebugLog("[UI] BACK on HOSTING - still hosting; the Multiplayer screen");
            if (PanelSaveDlgUp() != 0) { g_panelScreen = coopui::kScreenSaves; if (havePanel) PanelPush(gui); return; }   /* the questions' way back is their list */
            g_panelScreen = (g_panelScreen == 3 || g_panelScreen == 4 || g_panelScreen == 6 || g_panelScreen == coopui::kScreenSaves) ? 1 : 0;   /* mp5: Game options' Back is Host a game, nothing kept */
            if (havePanel) PanelPush(gui);
            return;
        case kActHostProfChange:   /* T-201 PP6' (owner 143) */
            if (g_panelScreen == 1) PanelProfSelectOpen();
            if (havePanel) PanelPush(gui);
            return;
        case kActPaste:        PanelPaste(havePanel ? gui : 0); if (havePanel) PanelPush(gui); return;
        case kActCopy:         if (g_panelScreen == 5) PanelCopy(0); if (havePanel) PanelPush(gui); return;   /* mp4 */
        case kActVpnCopy:      if (g_panelScreen == 5 && g_hostVpnKind != coopui::kGameVpnNone) PanelCopy(2); if (havePanel) PanelPush(gui); return;   /* T-631 */
        case kActNetCopy:      /* INTERNET ADDRESS's COPY: copied now with an address; otherwise it waits for the router / the websites */
        case kActNetShow:      /* SHOW / HIDE: the same */
            if (g_panelScreen == 5 && coopui::PanelNetAddrButtonsOn(g_netAddrState) != 0)
            {
                const int wasShown = g_netAddrShown;
                if (act == kActNetShow) ::InterlockedIncrement64(&g_netAddrShowPressed);
                PanelNetAddrDo(coopui::PanelNetAddrPress(g_netAddrState, g_netAddrPending, act == kActNetShow ? coopui::kNetPressShow : coopui::kNetPressCopy));
                if (g_netAddrShown != wasShown) DebugLog(std::string("[UI] internet address ") + (g_netAddrShown != 0 ? "shown (SHOW)" : "hidden (HIDE)"));
                else if (g_netAddrPending != coopui::kNetPressNone) DebugLog(std::string("[UI] internet address: ") + (act == kActNetShow ? "SHOW" : "COPY") + " waits for an address");
            }
            if (havePanel) PanelPush(gui);
            return;
        case kActHostPwShow:   /* T-290: SHOW / HIDE - the PASSWORD box shows its text or stars; the text is never logged */
            if (g_panelScreen == 1)
            {
                g_hostPwShown = g_hostPwShown != 0 ? 0 : 1;
                DebugLog(std::string("[UI] HOST GAME's password ") + (g_hostPwShown != 0 ? "shown (SHOW)" : "hidden (HIDE)"));
            }
            if (havePanel) PanelPush(gui);
            return;
        case kActGo:
        {
            if (PanelTitleLeftRefuses((g_panelScreen != 1 && g_panelMode == 1) ? 1 : 0) != 0) { if (havePanel) PanelPush(gui); return; }   /* before the name is kept, a backup or a world server started */
            /* T-201 N1b (owner 166): HOST / JOIN wait for PLAYER NAME and keep it BEFORE the press (JOIN sends it). */
            std::string nameErr;
            if ((g_panelScreen == 1 || g_panelScreen == 2) && PanelNameCommit(&nameErr) == 0) { if (havePanel) PanelNameCheck(gui); return; }
            if (g_panelScreen == 1 && PanelHostingSame())   /* T-201 N1 fold (finding 1b): HOST on the world already hosted, same port */
            {
                DebugLog("[UI] HOST on '" + g_worldSel + "', which this game already hosts on port "
                         + coopui::PanelNum((long long)ConfigHostPort()) + " - HOSTING shown; nothing left or restarted");
                DebugLog("[UI] HOST on the world already hosted: the PASSWORD box is not applied - the world keeps the password it was"
                         " started with until it is hosted again");   /* T-290 */
                PanelSetStatus(std::string());
                PanelHostingOpen();
                if (havePanel) PanelPush(gui);
                return;
            }
            if (IdBoxRefuseHostJoin(g_panelScreen == 1 ? "HOST" : g_panelMode == 1 ? "JOIN" : "GO")) return;   /* PP3d */
            if (g_panelScreen == 1)   /* mp3: Host takes the picked world */
            {
                const LONG64 armedBefore = g_panelArmRequested;
                PanelHostPress();
                /* mp4 / T-201 N1: a Host that armed carries the Game options; HOSTING opens when the world answers (PressTick). The
                   world already hosted, same port, never gets here (above). */
                if (g_panelArmRequested != armedBefore) PanelOptHandOver();   /* mp5: the picked world's Game options go with the Host that armed; T-201 N1: HOSTING opens when the world answers (PressTick) */
                PanelNameSaveNote(nameErr);   /* T-201 N1b */
                if (havePanel) PanelPush(gui);
                return;
            }
            if (g_panelMode == 1) SettingsHostChoices(std::vector<std::pair<std::string, std::string> >());   /* mp5: a joiner's game hands no host choices on */
            if (g_panelMode == 1 && g_panelScreen == 2 && PanelFriendPress() == 0) { if (havePanel) PanelPush(gui); return; }   /* a picked friend's game: a different version is CAN'T JOIN */
            if (g_panelMode == 1)   /* T-290: JOIN GAME's press starts a fresh join - no password from an earlier one, unless the TEST-ONLY joinpw lever set it for this press */
            {
                if (g_joinPwFromLever == 0) SetJoinPassword(std::string());
                g_joinPwFromLever = 0;
            }
            PanelGo();
            PanelNameSaveNote(nameErr);   /* T-201 N1b */
            if (havePanel) PanelPush(gui);   /* T-201 N1: the greying and CANCEL */
            return;
        }
        case kActFriendPick:   /* JOIN GAME's friends list: the selected row, read back here (an insertion index into g_friendRows) */
        {
            const size_t k = havePanel ? UiListPicked(gui, NM().friendList) : MyGUI::ITEM_NONE;
            if (g_panelScreen == 2 && k < g_friendRows.size()) { g_friendSelId = g_friendRows[k].id; g_friendSelName = g_friendRows[k].name; }
            if (havePanel) UiFocusPanel(gui);   /* Escape reaches the window again after a pick */
            return;
        }
        case kActInviteOpen:   /* HOSTING's INVITE FRIENDS: the list is read again as the screen opens */
            if (g_panelScreen == 5 && SteamInviteReady() != 0 && PanelHostingNow())
            {
                g_panelScreen = 9;
                g_inviteShownGen = -1;
                g_inviteSelId = 0;
                g_inviteSay.clear();
                DebugLog("[UI] INVITE FRIENDS opened over HOSTING");
            }
            if (havePanel) PanelPush(gui);
            return;
        case kActInvitePick:   /* INVITE FRIENDS' list: the selected row, read back here (an index into g_inviteRows) */
        {
            const size_t k = havePanel ? UiListPicked(gui, NM().inviteList) : MyGUI::ITEM_NONE;
            if (g_panelScreen == 9 && k < g_inviteRows.size()) g_inviteSelId = g_inviteRows[k].id;
            if (havePanel) { UiFocusPanel(gui); PanelPushInvite(gui); }
            return;
        }
        case kActInviteSend:   /* INVITE: a Steam game invite to the picked friend; the status line says how it went */
        {
            if (g_panelScreen != 9 || g_inviteSelId == 0) return;
            if (!PanelHostingNow())   /* the world stopped while INVITE FRIENDS was up: an invite would name a game that is not there */
            {
                g_inviteSay = steamfriends::kInviteFailedText;
                if (havePanel) PanelPush(gui);
                return;
            }
            for (size_t k = 0; k < g_inviteRows.size(); ++k)
            {
                if (g_inviteRows[k].id != g_inviteSelId) continue;
                const int r = SteamInviteSend(g_inviteRows[k], (int)k + 1);
                g_inviteSay = r != 0 ? steamfriends::InviteSentText(g_inviteRows[k].name) : std::string(steamfriends::kInviteFailedText);
                break;
            }
            if (havePanel) PanelPush(gui);
            return;
        }
        case kActFriendRefresh:
            if (g_panelScreen == 2) SteamFriendsRefresh();
            if (havePanel) PanelPush(gui);
            return;
        case kActWorldPick:
        {
            /* ui2: the worlds list's selected row, read back here (the handler carries no index); a list older than g_worlds is ignored */
            const size_t k = havePanel ? UiListPicked(gui, NM().worldList) : MyGUI::ITEM_NONE;
            if (g_panelScreen == 1 && k < g_worlds.size() && g_worldListShown == g_worldListGen) g_worldSel = g_worlds[k].folder;
            if (havePanel) PanelPush(gui);
            if (havePanel) UiFocusPanel(gui);   /* ui2b: the clicked list took the key focus; Escape is heard on the window */
            return;
        }
        case kActNewWorld:
            if (g_panelScreen != 1) return;
            if (g_resetProc != 0) { DebugLog("[UI] NEW WORLD pressed while a reset runs - nothing opened"); return; }
            g_fNewWorld = "World 1";   /* words1 (owner 2026-09-27: "World 1"); owner decision 249/250 (2026-09-30): world names may hold single spaces */
            g_dlgText.clear();
            g_worldDlg = 0;            /* T-1505: screen 3 as NEW WORLD, not RENAME WORLD */
            g_panelScreen = 3;
            if (havePanel) PanelPush(gui);
            return;
        case kActDeleteWorld:  PanelDeletePress();      if (havePanel) PanelPush(gui); return;
        case kActResetWorld:   PanelResetPress(havePanel ? gui : 0); if (havePanel) PanelPush(gui); return;
        case kActRenameWorld:  PanelRenamePress();      if (havePanel) PanelPush(gui); return;   /* T-1505 */
        case kActSaves:        PanelSavesPress();       if (havePanel) PanelPush(gui); return;
        case kActSaveLoad:     PanelSaveLoadPress();    if (havePanel) PanelPush(gui); return;
        case kActSaveDelete:   PanelSaveDeletePress();  if (havePanel) PanelPush(gui); return;
        case kActSavePick:     /* SAVES OF <WORLD>'s selected row, read back here as the worlds list's */
        {
            const size_t k = havePanel ? UiListPicked(gui, NM().saveList) : MyGUI::ITEM_NONE;
            if (g_panelScreen == coopui::kScreenSaves && k < g_saves.size() && g_saveListShown == g_saveListGen) g_saveSel = g_saves[k].folder;
            if (havePanel) { PanelPush(gui); UiFocusPanel(gui); }
            return;
        }
        case kActResetKeep:    PanelResetKeepToggle(havePanel ? gui : 0); return;
        case kActResetDead:    PanelResetTickToggle(havePanel ? gui : 0, NM().resetDeadTick, "keep named characters who died"); return;   /* T-1383 */
        case kActResetRel:     PanelResetTickToggle(havePanel ? gui : 0, NM().resetRelTick, "keep how the factions feel about each other"); return;
        case kActImpDead:   /* T-1383: the creator's tick boxes, only while the picker shows them */
        case kActImpRel:
            if (g_panelScreen == 7 && g_profDlg == coopui::kProfDlgImport && ImpCreatorShown())
            {
                int& v = act == kActImpDead ? g_impDeadTicked : g_impRelTicked;
                v = v != 0 ? 0 : 1;
                DebugLog(std::string("[UI] IMPORT FROM SINGLE PLAYER - ") + (act == kActImpDead ? spimport::kTickDead : spimport::kTickRelations) + (v != 0 ? " ticked" : " unticked"));
            }
            if (havePanel) PanelPushStart(gui);
            return;
        case kActKeepTick:     /* HOST GAME's keep-running tick box: ticked <-> unticked */
            if (g_panelScreen != 1 || g_pressBusy != 0) return;
            g_keepTicked = g_keepTicked != 0 ? 0 : 1;
            DebugLog(std::string("[UI] HOST GAME keep this world running ") + (g_keepTicked != 0 ? "ticked" : "unticked"));
            if (havePanel) PanelKeepPush(gui);
            return;
        case kActStartDec:
        case kActStartInc:   /* T-1096 part 3: NEW PROFILE's START WITH - either arrow switches between its two values while import may be picked */
            if (g_panelScreen == 7 && g_profDlg == 1 && spimport::StartArrowsLit(g_startState.allowed))
            {
                g_profStartImport = spimport::StartStep(g_profStartImport != 0, g_startState.allowed) ? 1 : 0;
                DebugLog(std::string("[UI] START WITH - ") + spimport::StartValue(g_profStartImport != 0, g_startState.allowed));
            }
            if (havePanel) PanelPush(gui);
            return;
        case kActImpPick:   /* T-1096 part 3: IMPORT FROM SINGLE PLAYER's list - the picked row's save, read back by its SAVE text (a head may have sorted the rows) */
        {
            MyGUI::MultiListBox* ml = havePanel ? UiMulti(gui, NM().impList) : 0;
            const size_t k = ml != 0 ? ml->getIndexSelected() : MyGUI::ITEM_NONE;
            if (g_panelScreen == 7 && g_profDlg == coopui::kProfDlgImport && k < g_impSaves.size() && g_impListShown == g_impListGen)
            {
                const std::string f = ml->getItemNameAt(k).asUTF8_c_str();
                for (size_t i = 0; i < g_impSaves.size(); ++i) if (g_impSaves[i].first == f) g_impSelFolder = f;
            }
            if (havePanel) { PanelPushStart(gui); UiFocusPanel(gui); }
            return;
        }
        case kActImpBox:   /* T-1096 part 3: a box row clicked - nothing is picked there; the push clears the highlight */
            if (havePanel) { PanelPushStart(gui); UiFocusPanel(gui); }
            return;
        case kActDlgOk:
            if (g_panelScreen == 8)      PanelPwJoin();   /* T-290: PASSWORD REQUIRED's JOIN */
            else if (g_panelScreen == 3 && g_worldDlg == coopui::kWorldDlgRename) PanelRenameConfirmed();   /* T-1505 */
            else if (g_panelScreen == 3) PanelCreateWorld();
            else if (g_panelScreen == 4 && g_worldDlg == coopui::kWorldDlgReset) PanelResetConfirmed(havePanel ? gui : 0);
            else if (g_panelScreen == 4 && g_worldDlg == coopui::kWorldDlgStop) PanelStopWorldConfirmed();
            else if (PanelSaveDlgUp() != 0) PanelSaveConfirmed();
            else if (g_panelScreen == 4) PanelDeleteConfirmed();
            else if (g_panelScreen == 7) PanelProfDlgOk();   /* prof3 */
            if (havePanel) PanelPush(gui);
            return;
        case kActDlgCancel:
            if (g_panelScreen == 8) PanelPwCancel();   /* T-290: PASSWORD REQUIRED's CANCEL - JOIN GAME */
            if (PanelSaveDlgUp() != 0) { DebugLog(std::string("[UI] CANCEL on ") + (g_worldDlg == coopui::kWorldDlgLoadSave ? "LOAD SAVE" : "DELETE SAVE")); g_panelScreen = coopui::kScreenSaves; }
            if (g_panelScreen == 3 || g_panelScreen == 4) g_panelScreen = 1;
            if (g_panelScreen == 7 && g_profDlg == coopui::kProfDlgImport)   /* T-1096 part 3: IMPORT FROM SINGLE PLAYER's CANCEL - back to NEW PROFILE, the name kept */
            { DebugLog("[UI] CANCEL on IMPORT FROM SINGLE PLAYER - NEW PROFILE again"); g_profDlg = 1; g_dlgText.clear(); }
            else if (g_panelScreen == 7 && g_profDlg != 0) { DebugLog("[UI] prof3: Cancel pressed"); g_profDlg = 0; }   /* prof3 */
            if (havePanel) PanelPush(gui);
            return;
        default: return;
    }
}

/* U2-c (review-u2 H-2) - THE BACKDROP'S ONE REMOVAL PATH, and both callers use it.
   U2-b created CoopBackdrop BEFORE the panel and took it down only inside PanelDestroy, which needs a
   panel to have been built.  Every PanelBuildFailed after the backdrop existed therefore left an OPAQUE,
   MOUSE-ABSORBING widget over the menu column, and the next tick created another one under the same
   name - up to the fail-streak cap of them, stacked, with nothing that could ever remove them.  The
   take-down is now one function: a by-name lookup on this tick, never cached, destroyed BY POINTER
   (F725 R8).  Finding nothing is not an error - a build whose backdrop could not be created leaves
   nothing to take down. */
static void PanelDropBackdrop(MyGUI::Gui* gui)
{
    MyGUI::Widget* bd = gui->findWidgetT(NM().backdrop, false);
    if (bd != 0) gui->destroyWidget(bd);
}

static void PanelDestroy(MyGUI::Gui* gui, MyGUI::Widget* panel)
{
    /* A key focus left pointing at a widget we are about to free is the same dangling-pointer class the
       one rule exists to prevent, only inside MyGUI rather than inside us (design-ui-panel 5.2). */
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) im->resetKeyFocusWidget();
    ::InterlockedExchange(&g_panelBuiltOk, 0);
    g_panelStatusShown = -1;
    /* ONLY the panel, by pointer, and its children go with it.  Nothing enumerates and destroys by name
       prefix: CoopMultiplayerButton also begins with "Coop", and RE_Kenshi caches widget pointers of its
       own that a prefix sweep must never reach. */
    gui->destroyWidget(panel);
    /* U2-b: and the backdrop, which is a SIBLING and so is not carried away by the panel's own destroy. */
    PanelDropBackdrop(gui);
    /* U2-c (H-1): the panel that is going away takes its settle clock with it, so the one built next
       starts from its own rectangle and not from a mismatch measured against the old one. */
    g_panelMismatchSinceMs = 0;
    ::InterlockedIncrement64(&g_panelDestroyed);
}

/* One widget, created by TYPE STRING and converted with the non-throwing cast by the caller. */
static MyGUI::Widget* Mk(MyGUI::Widget* parent, const std::string& type, const std::string& skin,
                         int l, int t, int w, int h, const std::string& name)
{
    if (parent == 0) return 0;
    MyGUI::Widget* x = parent->createWidgetT(type, skin, MyGUI::IntCoord(l, t, w, h),
                                             MyGUI::Align::Default, name);
    if (x == 0) ::InterlockedIncrement64(&g_uiCreateNull);
    return x;
}

/* ui3 (ui3-title-panel-look item 1, Fix A) - AN OVERLAPPED CHILD: same parent, same coordinates, destroyed with the title
   art, but with its OWN layer node under the title art's.  MyGUI draws a layer node's bitmaps, then ALL its text, then its
   child nodes - so a plain child's bitmaps covered the title buttons while the buttons' CAPTIONS (text) were drawn over
   the panel.  A child node is drawn after the parent node's text, so nothing of the title column shows through.  Used
   for the top widgets only (backdrop, panel, error box, identity box, and ui6's click-blocking strips); their rows are plain Mk
   children and share the node. */
static MyGUI::Widget* MkOver(MyGUI::Widget* parent, const std::string& type, const std::string& skin,
                             int l, int t, int w, int h, const std::string& name)
{
    if (parent == 0) return 0;
    MyGUI::Widget* x = parent->createWidgetT(MyGUI::WidgetStyle(MyGUI::WidgetStyle::Overlapped), type, skin,
                                             MyGUI::IntCoord(l, t, w, h), MyGUI::Align::Default, std::string(), name);
    if (x == 0) ::InterlockedIncrement64(&g_uiCreateNull);
    return x;
}

static void PanelBuildFailed(MyGUI::Gui* gui, MyGUI::Widget* panel, const char* why)
{
    ::InterlockedIncrement64(&g_panelBuildFail);
    if (panel != 0) { ::InterlockedExchange(&g_panelBuiltOk, 0); gui->destroyWidget(panel); }
    /* U2-c (review-u2 H-2) - AND THE BACKDROP, on this path too.  It is created before the panel, so a
       build that fails ANYWHERE after that point has one on screen; leaving it there left an opaque
       widget over the menu column that no code path could remove.  Called unconditionally: it is a
       by-name lookup and finding nothing is the ordinary case for a failure that happened earlier. */
    PanelDropBackdrop(gui);
    /* P8i-b: the streak advance is the pure decision the offline suite sweeps, so the shipped rule and
       the tested rule cannot drift apart by hand (6a lesson 11). */
    int giveUp = 0;
    {
        const coopui::PanelRefusal r = coopui::PanelNoteRefusal(g_panelFailStreak, kPanelFailStreakCap);
        g_panelFailStreak = r.streak;
        giveUp = r.giveUp;
    }
    /* P8i-c - THE GIVE-UP IS THE FLAG PanelNoteRefusal ALREADY RETURNED, not the same decision taken a
       second time from the streak.  The old code computed `r.giveUp` and discarded it, then re-derived
       `streak >= cap` on the next line: two expressions of one rule, only one of which the offline suite
       sweeps, which is the shape 6a lesson 11 names. */
    if (giveUp != 0)
    {
        /* 6a lesson 14: a corrective that cannot work must stop, not retry at 1 kHz. */
        ::InterlockedExchange(&g_panelWanted, 0);
        ::InterlockedIncrement64(&g_panelGaveUp);
        /* review-p8i M-2 - AND IT HAS TO BE SOMEWHERE THE PLAYER CAN SEE.  Writing this into the panel's
           own status area was writing it into a widget that is about to be destroyed and will not be
           rebuilt, so the one message explaining why nothing opened had nowhere to appear.  It goes on
           the TITLE SCREEN, in CoopNoticeText, which the tick builds beside the MULTIPLAYER button. */
        const std::string msg = coopui::PanelGiveUpMessage(kPanelFailStreakCap);
        PanelSetStatus(msg);
        UiRaiseNotice(msg);
        /* The cap is PRINTED, not spelled out in the sentence: the message used to say "5" beside a
           constant an edit could move (review-p8i-b LOW). */
        ErrorLog("[UI] the MULTIPLAYER panel gave up after "
                 + coopui::PanelNum((long long)kPanelFailStreakCap)
                 + " build attempts in a row - " + (why ? why : "?")
                 + ". The panel is closed and a line saying so is on the title screen; clicking"
                   " MULTIPLAYER again tries again.");
    }
}

static void PanelBuild(MyGUI::Gui* gui, MyGUI::Widget* parent)
{
    const UiNames& n = NM();
    const int parentW = parent->getWidth();
    const int parentH = parent->getHeight();
    if (parentW <= 0 || parentH <= 0) { ::InterlockedIncrement64(&g_panelNoRoom); return; }

    /* The largest window, computed in INTEGERS from the LIVE parent, never from a layout file and never through
       createWidgetReal.  T-1631 (the tight-menus page): its size follows the game font's line height, not the screen
       (coopui::PanelGeomIn) - here the fallback estimate for the parent, since nothing is on screen yet to measure; the
       line height is measured on the window just made (below) and every screen is laid out from that (PanelLayout). */
    const coopui::PanelRect pr = coopui::PanelGeomIn(parentW, parentH).maxRect;
    const int pxLeft = pr.left;
    const int pyTop  = pr.top;
    const int pW     = pr.w;
    const int pH     = pr.h;
    /* P8i-c / F751 - ONE GUARD, TAKEN BEFORE ANYTHING IS CREATED, AND IT IS THE ONLY ONE ON THIS INPUT.
       There used to be two here.  The first was `if (pW < 260 || pH < 240) { ++panelNoRoomTicks; return; }`
       - a bare early return with no streak, no cap and no message, leaving g_panelWanted at 1 - and it
       sat ABOVE the capped guard P8i-b had added, so on a screen too small the panel was refused for
       ever in silence, the capped guard was unreachable, and UiCloseFromEngine swallowed an ESC on a
       panel that had never been drawn.  Both minimums now live in coopui::PanelWindowAllowed, which is
       one predicate the offline suite sweeps, so there is no longer an ordering to get wrong. */
    if (!coopui::PanelWindowAllowed(pW, pH))
    {
        ::InterlockedIncrement64(&g_panelTooSmall);
        /* The sentence names what was refused (the largest window, coopui::PanelGeomIn), not a fixed share of the screen. */
        PanelBuildFailed(gui, 0, "the largest panel this screen allows is still smaller than the panel's"
                                 " minimum, or too small for thirteen rows of text");
        return;
    }

    /* U2-b - THE OPAQUE BACKDROP, AND IT IS CREATED FIRST BECAUSE THAT IS WHAT PUTS IT BEHIND.
       MyGUI draws siblings in the order of the parent's child list, which is the same ordering fact P7z
       used to put our button on top of CreditsPanel (F657).  Created here, it lands after every widget
       the title layout made - so it covers the menu column - and before CoopPanel, so the panel and all
       its rows draw on top of it.  It takes no input and has no handler: an affordance that does nothing
       when pressed would be a defect, and this is not an affordance.
       A backdrop that cannot be created is NOT a build failure: the panel is still usable, only
       see-through, and refusing to open it would be a worse answer than opening it. */
    /* U2-c (review-u2 H-2): and it is NEVER CREATED TWICE.  createWidgetT does not object to a second
       widget with the same name, so a leftover from an earlier failed build would have been joined by a
       new one rather than replaced.  A backdrop already on screen under our name is the right size only
       if the rectangle has not changed - and if it has, the take-down above has already removed it - so
       reusing it is correct and is counted. */
    MyGUI::Widget* bd = gui->findWidgetT(n.backdrop, false);
    if (bd != 0)
    {
        ::InterlockedIncrement64(&g_panelBackdropReused);
    }
    else
    {
        bd = MkOver(parent, n.typeWidget, n.skinSolid, pxLeft, pyTop, pW, pH, n.backdrop);   /* ui3: own layer node */
        if (bd != 0) ::InterlockedIncrement64(&g_panelBackdrop);
        else         ::InterlockedIncrement64(&g_panelBackdropFailed);
    }
    /* ui3b (review HIGH, MyGUI 3.2.3 Confirmed in the DLL): Overlapped siblings are asked for clicks in creation order but drawn in
       reverse, so the backdrop - made first, same rectangle - took every click meant for the panel. It never takes the mouse. */
    if (bd != 0) bd->setNeedMouseFocus(false);

    MyGUI::Widget* raw = MkOver(parent, n.typeWindow, n.skinWindow, pxLeft, pyTop, pW, pH, n.panel);   /* ui3: own layer node */
    if (raw == 0) { PanelBuildFailed(gui, 0, "createWidgetT returned null for the panel window"); return; }
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    if (win == 0)
    {
        ::InterlockedIncrement64(&g_panelCastNull);
        PanelBuildFailed(gui, raw, "Kenshi_WindowCX did not produce a MyGUI::Window");
        return;
    }
    win->setCaption(MyGUI::UString(kCaption));
    win->setMovable(false);
    /* P8i-b / H-2 and H-1.  Both are EventPair / CMultiDelegate operator+=, which are header-inline, so
       neither adds an import to check.  Subscribed here, on the freshly created Window, so the same
       delegate can never be added twice to one widget. */
    win->eventWindowButtonPressed += MyGUI::newDelegate(OnCoopWindowButton);
    win->eventKeyButtonPressed    += MyGUI::newDelegate(OnCoopPanelKey);

    MyGUI::Widget* cl = win->getClientWidget();
    if (cl == 0)
    {
        ::InterlockedIncrement64(&g_panelNoClient);
        PanelBuildFailed(gui, raw, "the Kenshi_WindowCX skin gave no Client widget");
        return;
    }
    /* ui3 (ui3-title-panel-look item 2) - ONE INNER MARGIN FOR EVERY ROW.  The client is only 3 px inside the window's frame
       art and Kenshi_WordWrapEmpty has no text padding, so text built at x=0 put its first letter on the frame.  Every row
       is built inside CoopPanelInner, inset by the margin (T-1631: half a row at the sides, a quarter row above and below -
       coopui::PanelPadXOf / PanelPadYOf). */
    /* T-1631 rule 1 - THE ROW HEIGHT FROM THE GAME FONT.  A hidden body-text box (the status area's skin) is made first and its
       font's line height read (UiFontLineH - getFontHeight, the reading ui7's [UI] measured lines make); a row is 2.25 of those
       lines (coopui::PanelRowHOfLine).  MyGUI reporting none falls back to coopui::PanelLineHGuess, counted in
       g_uiTextMeasureFallback.  The margin, the largest window and every screen's width follow from it (coopui::PanelGeomIn). */
    int lineH = 0;
    {
        MyGUI::Widget* pw = Mk(cl, n.typeEdit, n.skinWrap, 0, 0, 8, 8, std::string("CoopPanelLineProbe"));
        if (pw != 0) pw->setVisible(false);
        lineH = UiFontLineH(pw != 0 ? pw->castType<MyGUI::EditBox>(false) : 0);
        if (lineH <= 0) { lineH = 0; ::InterlockedIncrement64(&g_uiTextMeasureFallback); }
    }
    const coopui::PanelGeom geo = coopui::PanelGeomIn(parentW, parentH, lineH);
    const int chromeH = pH - cl->getHeight();   /* the REAL frame, measured on the window just made */
    MyGUI::Widget* c = Mk(cl, n.typeWidget, n.skinPanel, geo.padX, geo.padY, geo.innerW, coopui::PanelMaxInnerH(geo, chromeH),
                          std::string("CoopPanelInner"));
    if (c == 0) { PanelBuildFailed(gui, raw, "the panel's inner area could not be created"); return; }

    const int W = c->getWidth();    /* the widest screen's; each group below is built at its own screen's width */
    const int H = c->getHeight();
    const int rowH = geo.rowH;
    /* P8i-b: the same pure test again, now on the REAL client rectangle.  The pre-create test above
       predicts this one from the template; if a skin ever makes the prediction wrong, this is what
       catches it - and unlike the code it replaces it goes through PanelBuildFailed, so it books the
       failure, advances the streak and gives up after the cap instead of rebuilding for ever. */
    if (!coopui::PanelClientFits(W, H))
    {
        ::InterlockedIncrement64(&g_panelTooSmall);
        PanelBuildFailed(gui, raw, "the created window's client area is smaller than its template implies");
        return;
    }
    const int gap  = coopui::PanelGapOf(rowH);
    /* ui5 (panel-mockups.md, owner-approved 2026-09-27) - EVERY SCREEN FROM ITS OWN ROW LIST, NO TITLE ROW.
       The screen's name is the window's caption (PanelPush); each screen's rows are coopui::PanelRowsOf's, in half-rows of
       this row height, and the window is only as tall as the screen showing (PanelLayout).  Every group covers the largest
       inner area and is shown on its screen only - the inner widget clips it to that screen's height.  A label is exactly
       as tall as its box and its text is centred in it (VCenter below), so the two are level whatever the font.  BACK /
       CANCEL sit bottom-left, the screen's action bottom-right.  The widgets several screens share (status, BACK, the
       action button, the dialog's rows) are placed by PanelLayout. */
    g_layGeom         = geo;
    g_layGeom.innerW  = W;
    g_layParentH      = parentH;
    g_layChromeH      = chromeH;
    g_layShown        = -1;
    /* T-1631: each screen's group is built at that screen's own width (coopui::PanelLayoutInnerWIn) - the widgets only PanelBuild
       places (GAME OPTIONS' rows, the lists' columns) are then right from the start; PanelLayout places the rest per screen. */
    const int wHost = coopui::PanelLayoutInnerWIn(g_layGeom, coopui::kLayHost), wJoin = coopui::PanelLayoutInnerWIn(g_layGeom, coopui::kLayJoin);
    const int wHosting = coopui::PanelLayoutInnerWIn(g_layGeom, coopui::kLayHosting), wInvite = coopui::PanelLayoutInnerWIn(g_layGeom, coopui::kLayInvite);
    const int wOpt = coopui::PanelLayoutInnerWIn(g_layGeom, coopui::kLayOptions), wProf = coopui::PanelLayoutInnerWIn(g_layGeom, coopui::kLayProfiles);
    const int wLand = coopui::PanelLayoutInnerWIn(g_layGeom, coopui::kLayLanding), wImp = coopui::PanelLayoutInnerWIn(g_layGeom, coopui::kLaySpImport);
    const int wSaves = coopui::PanelLayoutInnerWIn(g_layGeom, coopui::kLaySaves);
    const int labelCol0 = coopui::PanelLabelColOf(4 * rowH, rowH, wHost);   /* until PanelLayout measures the labels */

    MyGUI::Widget* hg = Mk(c, n.typeWidget, n.skinPanel, 0, 0, W, H, n.hostGroup);
    MyGUI::Widget* jg = Mk(c, n.typeWidget, n.skinPanel, 0, 0, W, H, n.joinGroup);
    if (hg == 0 || jg == 0) { PanelBuildFailed(gui, raw, "a mode group could not be created"); return; }

    /* [2] MULTIPLAYER: HOST GAME, JOIN GAME, BACK (T-201 N1b, owner 166: PLAYER NAME moved to HOST GAME and JOIN GAME). */
    MyGUI::Widget* lg = Mk(c, n.typeWidget, n.skinPanel, 0, 0, W, H, n.landGroup);
    if (lg == 0) { PanelBuildFailed(gui, raw, "the Multiplayer screen's group could not be created"); return; }
    {
        const coopui::PanelBand hb   = coopui::PanelSlotBand(coopui::kLayLanding, coopui::kSlotHostBtn, rowH);
        const coopui::PanelBand jb   = coopui::PanelSlotBand(coopui::kLayLanding, coopui::kSlotJoinBtn, rowH);
        const coopui::PanelBand bb   = coopui::PanelSlotBand(coopui::kLayLanding, coopui::kSlotButtons, rowH);
        const int W = wLand, btnW = coopui::PanelBottomBtnW(wLand);
        Mk(lg, n.typeButton, n.skinBtn1,    W / 5,     hb.top,         W - 2 * (W / 5), hb.h,             n.modeHost);
        Mk(lg, n.typeButton, n.skinBtn1,    W / 5,     jb.top,         W - 2 * (W / 5), jb.h,             n.modeJoin);
        Mk(lg, n.typeButton, n.skinBtn1,    0,         bb.top,         btnW,             bb.h,             n.landBackBtn);
    }

    /* [3] HOST GAME: the worlds list (its WORLD column head names it - the WORLDS label is gone), NEW WORLD / GAME OPTIONS /
       DELETE WORLD, PASSWORD (masked, SHOW / HIDE, its line under the box), PORT and PROFILE, each label level with its box. */
    {
        const int W = wHost, sideW = coopui::PanelSideBtnW(wHost);
        const coopui::PanelBand lb = coopui::PanelSlotBand(coopui::kLayHost, coopui::kSlotList, rowH);
        const coopui::PanelBand kb = coopui::PanelSlotBand(coopui::kLayHost, coopui::kSlotListBtns, rowH);
        const coopui::PanelPairRect pp = coopui::PanelLabelBoxAt(W, labelCol0, coopui::PanelSlotBand(coopui::kLayHost, coopui::kSlotPortRow, rowH),
                                                                 coopui::PanelPortBoxW(W), 0);
        /* ui2: Kenshi's Load Game list - Kenshi_LoadGamePanel.layout's GamesList (Kenshi_MultiListBox, heads
           Kenshi_MultiListButton, rows Kenshi_ListBoxItem 21 px, Kenshi_ScrollBarV, mouse wheel). */
        Mk(hg, n.typeMulti,  n.skinMulti,   0,                  lb.top,      W,         lb.h, n.worldList);
        /* ...and the empty-list line over the list's first rows (created after it), shown only with no worlds. */
        Mk(hg, n.typeEdit,   n.skinWrap,    12,                 lb.top + 40, W - 44,    rowH, n.worldEmpty);
        const std::string* const wb[6] = { &n.newWorldBtn, &n.optionsBtn, &n.savesBtn, &n.renameBtn, &n.resetBtn, &n.deleteBtn };
        for (int k = 0; k < 6; ++k)
        {
            const coopui::PanelSpan sp = coopui::PanelRowBtnAt(W, gap, 6, k);
            Mk(hg, n.typeButton, n.skinBtn1, sp.x, kb.top, sp.w, kb.h, *wb[k]);
        }
        Mk(hg, n.typeText,   n.skinCaption, pp.labelX,          pp.top,      pp.labelW, pp.h, n.portLabel);
        Mk(hg, n.typeEdit,   n.skinEdit,    pp.boxX,            pp.top,      pp.boxW,   pp.h, n.portEdit);
        /* T-201 PP6' (owner 141/143): PROFILE   <name>   [ CHANGE ] under PORT.  T568: PanelLayout placed and PanelPush filled
           these three but nothing ever made them, so the row never showed. */
        const coopui::PanelPairRect pr = coopui::PanelLabelBoxAt(W, labelCol0, coopui::PanelSlotBand(coopui::kLayHost, coopui::kSlotProfRow, rowH),
                                                                 0, sideW + gap);
        Mk(hg, n.typeText,   n.skinCaption, pr.labelX,          pr.top,      pr.labelW, pr.h, n.hostProfLabel);
        Mk(hg, n.typeText,   std::string("Kenshi_TextboxStandardText"), pr.boxX, pr.top, pr.boxW, pr.h, n.hostProfValue);
        Mk(hg, n.typeButton, n.skinBtn1,    W - sideW,          pr.top,      sideW,     pr.h, n.hostProfChangeBtn);
        /* T-290: PASSWORD   [box]   [ SHOW ] (PanelLayout places them at the screen's own rows) */
        const coopui::PanelPairRect hpw = coopui::PanelLabelBoxAt(W, labelCol0, coopui::PanelSlotBand(coopui::kLayHost, coopui::kSlotPwRow, rowH),
                                                                  0, sideW + gap);
        Mk(hg, n.typeText,   n.skinCaption, hpw.labelX,         hpw.top,     hpw.labelW,   hpw.h,  n.hostPwLabel);
        Mk(hg, n.typeEdit,   n.skinEdit,    hpw.boxX,           hpw.top,     hpw.boxW,     hpw.h,  n.hostPwEdit);
        Mk(hg, n.typeButton, n.skinBtn1,    W - sideW,          hpw.top,     sideW,        hpw.h,  n.hostPwShowBtn);
        /* the keep-running tick box, its label and its note (PanelLayout places them at the screen's own rows) */
        const coopui::PanelBand ktb = coopui::PanelSlotBand(coopui::kLayHost, coopui::kSlotKeepTick, rowH);
        const coopui::PanelBand knb = coopui::PanelSlotBand(coopui::kLayHost, coopui::kSlotKeepNote, rowH);
        Mk(hg, n.typeButton, n.skinTick,    0,                  ktb.top,     ktb.h,           ktb.h, n.keepTick);
        Mk(hg, n.typeText,   std::string("Kenshi_TextboxStandardText"), ktb.h + gap, ktb.top, W - ktb.h - gap, ktb.h, n.keepLabel);
        Mk(hg, n.typeEdit,   n.skinWrap,    ktb.h + gap,        knb.top,     W - ktb.h - gap, knb.h, n.keepNote);
    }

    /* [8] HOSTING: LOCAL ADDRESS (a label level with its value, no colon) and COPY, INTERNET ADDRESS, the STEAM row, the PLAYERS list;
       CHOOSE PROFILE bottom-right (its main action).  The status area and BACK are the shared ones. */
    {
        MyGUI::Widget* sg = Mk(c, n.typeWidget, n.skinPanel, 0, 0, W, H, n.hostingGroup);
        if (sg == 0) { PanelBuildFailed(gui, raw, "the Hosting screen's group could not be created"); return; }
        const int W = wHosting, btnW = coopui::PanelBottomBtnW(wHosting);
        const coopui::PanelPairRect ar = coopui::PanelLabelBoxAt(W, labelCol0, coopui::PanelSlotBand(coopui::kLayHosting, coopui::kSlotHomeAddr, rowH),
                                                                 0, coopui::PanelAddrBtnW(W) + gap);
        const coopui::PanelBand pb = coopui::PanelSlotBand(coopui::kLayHosting, coopui::kSlotPlayers, rowH);
        const coopui::PanelBand bb = coopui::PanelSlotBand(coopui::kLayHosting, coopui::kSlotButtons, rowH);
        const int addrBtnW = coopui::PanelAddrBtnW(W);   /* T-510: one width for the address rows' buttons */
        const coopui::PanelPairRect nr2 = coopui::PanelLabelBoxAt(W, labelCol0, coopui::PanelSlotBand(coopui::kLayHosting, coopui::kSlotNetAddr, rowH),
                                                                  0, 2 * (addrBtnW + gap));
        Mk(sg, n.typeText,   std::string("Kenshi_TextboxStandardText"), ar.labelX, ar.top, ar.labelW, ar.h, n.homeAddrLabel);   /* ui5b: fits at 1280x720 */
        Mk(sg, n.typeText,   std::string("Kenshi_TextboxStandardText"), ar.boxX, ar.top, ar.boxW, ar.h, n.homeAddr);   /* ui3b: the address must fit */
        Mk(sg, n.typeButton, n.skinBtn1,    W - addrBtnW, ar.top, addrBtnW, ar.h, n.copyBtn);
        Mk(sg, n.typeText,   std::string("Kenshi_TextboxStandardText"), nr2.labelX, nr2.top, nr2.labelW, nr2.h, n.netAddrLabel);   /* T-510 */
        Mk(sg, n.typeText,   std::string("Kenshi_TextboxStandardText"), nr2.boxX, nr2.top, nr2.boxW, nr2.h, n.netAddr);
        Mk(sg, n.typeButton, n.skinBtn1,    W - 2 * addrBtnW - gap, nr2.top, addrBtnW, nr2.h, n.netShowBtn);
        Mk(sg, n.typeButton, n.skinBtn1,    W - addrBtnW, nr2.top, addrBtnW, nr2.h, n.netCopyBtn);
        {
            /* the STEAM row: its label and INVITE FRIENDS one row tall at the row's top, the line (a wrapping text area) between
               them, PanelSteamLineDy down; PanelLayout places all three again */
            const int invW = coopui::PanelInviteBtnW(W);
            const int lineDy = coopui::PanelSteamLineDy(rowH);
            const coopui::PanelPairRect sr = coopui::PanelLabelBoxAt(W, labelCol0, coopui::PanelSlotBand(coopui::kLayHosting, coopui::kSlotSteamRow, rowH),
                                                                     0, invW + gap);
            Mk(sg, n.typeText,   std::string("Kenshi_TextboxStandardText"), sr.labelX, sr.top, sr.labelW, rowH, n.steamLabel);
            Mk(sg, n.typeEdit,   n.skinWrap,    sr.boxX,  sr.top + lineDy, sr.boxW, sr.h - lineDy, n.steamLine);
            Mk(sg, n.typeButton, n.skinBtn1,    W - invW, sr.top,          invW,    rowH,          n.inviteOpenBtn);
        }
        {
            /* T-631 (owner 570): RADMIN / HAMACHI ADDRESS - LOCAL ADDRESS's row exactly, made hidden; PanelLayout shows it
               while a game VPN was found */
            const coopui::PanelPairRect vr = coopui::PanelLabelBoxAt(W, labelCol0, coopui::PanelSlotBand(coopui::kLayHostingVpn, coopui::kSlotVpnAddr, rowH),
                                                                     0, addrBtnW + gap);
            MyGUI::Widget* vw[3];
            vw[0] = Mk(sg, n.typeText,   std::string("Kenshi_TextboxStandardText"), vr.labelX, vr.top, vr.labelW, vr.h, n.vpnAddrLabel);
            vw[1] = Mk(sg, n.typeText,   std::string("Kenshi_TextboxStandardText"), vr.boxX, vr.top, vr.boxW, vr.h, n.vpnAddr);
            vw[2] = Mk(sg, n.typeButton, n.skinBtn1,    W - addrBtnW, vr.top, addrBtnW, vr.h, n.vpnCopyBtn);
            for (int vi = 0; vi < 3; ++vi) if (vw[vi] != 0) vw[vi]->setVisible(false);
        }
        Mk(sg, n.typeEdit,   n.skinWrap,    0,         pb.top, W,         pb.h, n.playersBox);   /* ui5d: re-placed at its text's height by PanelLayout */
        Mk(c,  n.typeButton, n.skinBtn1,    W - btnW,  bb.top, btnW,      bb.h, n.chooseBtn);
    }

    /* [9] INVITE FRIENDS: the friends list (FRIEND / STATUS - or the line in its place) and INVITE bottom-right; the status line and
       BACK are the shared ones. */
    {
        MyGUI::Widget* ig = Mk(c, n.typeWidget, n.skinPanel, 0, 0, W, H, n.inviteGroup);
        if (ig == 0) { PanelBuildFailed(gui, raw, "the INVITE FRIENDS screen's group could not be created"); return; }
        const int W = wInvite, btnW = coopui::PanelBottomBtnW(wInvite);
        const coopui::PanelBand il = coopui::PanelSlotBand(coopui::kLayInvite, coopui::kSlotList, rowH);
        const coopui::PanelBand ibb = coopui::PanelSlotBand(coopui::kLayInvite, coopui::kSlotButtons, rowH);
        Mk(ig, n.typeMulti,  n.skinMulti,   0,        il.top,            W,      il.h,            n.inviteList);
        Mk(ig, n.typeEdit,   n.skinWrap,    12,       il.top + rowH / 2, W - 24, il.h - rowH / 2, n.inviteEmpty);   /* where the rows would be */
        Mk(ig, n.typeButton, n.skinBtn1,    W - btnW, ibb.top,           btnW,   ibb.h,           n.inviteSendBtn);
    }

    /* [6] GAME OPTIONS: the three tabs (plain buttons, never MyGUI's tab control), nine option slots (label, <, value, > - or
       a tick box in the stepper's column), DEFAULTS left and DONE right.  The window is as tall as the longest tab, so it does
       not jump when tabs change.  The MULTIPLAYER tab's RESURRECTION FEE row holds a typing box from the < column to the >
       column.  What NESTS AND CAMPS, RESURRECTION FEE and FEE GROWTH mean is a hover note (UiOptTipTick), not a line on the
       screen.  STEP BUTTONS, NOT A SLIDER: no new MyGUI import. */
    {
        MyGUI::Widget* og = Mk(c, n.typeWidget, n.skinPanel, 0, 0, W, H, n.optGroup);
        if (og == 0) { PanelBuildFailed(gui, raw, "the Game options screen's group could not be created"); return; }
        const int W = wOpt, btnW = coopui::PanelBottomBtnW(wOpt);
        const int optLay = g_optInWorld != 0 ? coopui::kLayOptionsWorld : coopui::kLayOptions;   /* in a running world: a row for the admin line */
        const coopui::PanelBand tb = coopui::PanelSlotBand(optLay, coopui::kSlotTabs, rowH);
        const coopui::PanelBand rb = coopui::PanelSlotBand(optLay, coopui::kSlotOptRows, rowH);
        const coopui::PanelBand bb = coopui::PanelSlotBand(optLay, coopui::kSlotButtons, rowH);
        for (int t = 0; t < coopui::kOptTabCount; ++t)   /* T-247: four tabs (MODS the fourth) across the whole row */
        {
            const coopui::PanelSpan sp = coopui::PanelRowBtnAt(W, gap, coopui::kOptTabCount, t);
            Mk(og, n.typeButton, n.skinBtn1, sp.x, tb.top, sp.w, tb.h, n.optTab[t]);
        }
        const int stepW = (W * 8) / 100;
        const int decX  = (W * 51) / 100;
        const int incX  = W - stepW;
        const int valX  = decX + stepW + gap;
        const int valW  = incX - gap - valX;
        g_optBuiltLay = optLay; g_optBuiltRowH = rowH;   /* T-1392 review fix 4: PanelPushOptions places the rows for the state shown */
        for (int r = 0; r < coopui::kOptRowsShown; ++r)
        {   /* main's ten row slots; the eleventh row on the eleven-row band (PanelPushOptions moves them while MENUS AND BUILDING is shown) */
            const coopui::PanelBand ob = coopui::PanelOptRowBand(optLay, rowH, r, r >= coopui::kOptRowSlots ? 1 : 0, 0);
            const int y  = ob.top;
            const int rh = ob.h;
            const int tickW = rh < stepW ? rh : stepW;
            Mk(og, n.typeText,   std::string("Kenshi_TextboxStandardText"), 0, y, (W * 50) / 100, rh, n.optLabel[r]);   /* ui3b: the painted font overflowed 50% at 1280x720 */
            Mk(og, n.typeButton, n.skinBtn1, decX, y,                    stepW, rh,    n.optDec[r]);
            Mk(og, n.typeText,   n.skinFlat, valX, y,                    valW,  rh,    n.optVal[r]);
            Mk(og, n.typeButton, n.skinBtn1, incX, y,                    stepW, rh,    n.optInc[r]);
            Mk(og, n.typeButton, n.skinTick, decX, y + (rh - tickW) / 2, tickW, tickW, n.optTick[r]);   /* ui5: in the stepper's column */
        }
        {
            const int fee = coopui::OptIndexOfKey(swfee::kKeyAmount);
            const int fr  = fee < 0 ? 0 : coopui::OptRowOf(coopui::OptDefs()[fee].tab, fee);
            const coopui::PanelBand fb = coopui::PanelOptRowBand(optLay, rowH, fr, fr >= coopui::kOptRowSlots ? 1 : 0, 0);   /* T-1392 review fix 4: its row's slot as the rows are built (PanelPushOptions follows its label) */
            const int fy  = fb.top;
            const int fh  = fb.h;
            Mk(og, n.typeEdit, n.skinEdit, decX, fy, W - decX, fh, n.optFeeEdit);   /* the PORT box's skin (HOST GAME) */
        }
        {   /* T-247 (section 1): the MODS tab under its one row - the world's list line, this game's line and USE MY MODS FOR THIS WORLD,
               each in a row slot of its own, full width (row 4 is left for T-1375's PUT MY MODS IN THE WORLD'S ORDER); section 2: the
               button's question, a box of its own titled WORLD'S MODS with YES / NO over the tab, hidden until the button is pressed */
            const int kModsSlots = coopui::kOptRowSlots;   /* T-1392: the MODS tab's lines on main's ten row slots, as its own top row (PanelOptRowBand) */
            const char* const lines[2] = { kOptModsWorldName, kOptModsYourName };
            const int at[2] = { 1, 2 };
            for (int k = 0; k < 2; ++k)
            {
                const int y  = rb.top + (rb.h * at[k]) / kModsSlots;
                const int rh = rb.top + (rb.h * (at[k] + 1)) / kModsSlots - y;
                MyGUI::Widget* lw = Mk(og, n.typeText, std::string("Kenshi_TextboxStandardText"), 0, y, W, rh, std::string(lines[k]));
                MyGUI::TextBox* lt = lw != 0 ? lw->castType<MyGUI::TextBox>(false) : 0;
                if (lt != 0) { lt->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter); UiTextOnDark(lt); lt->setVisible(false); }
            }
            const int uy = rb.top + (rb.h * 3) / kModsSlots, uh = rb.top + (rb.h * 4) / kModsSlots - uy;
            const int useW = (W * 60) / 100;
            MyGUI::Widget* ub = Mk(og, n.typeButton, n.skinBtn1, 0, uy, useW, uh, std::string(kOptModsUseName)); if (ub) ub->setVisible(false);
            {   /* T-1375 (section 1): PUT MY MODS IN THE WORLD'S ORDER in row 4, under USE MY MODS - its caption's width (panelfit.h) */
                const int oy = rb.top + (rb.h * 4) / kModsSlots, oh = rb.top + (rb.h * 5) / kModsSlots - oy;
                MyGUI::Widget* ob = Mk(og, n.typeButton, n.skinBtn1, 0, oy, coopui::PanelModsOrderBtnW(W), oh, std::string(kOptModsOrderName)); if (ob) ob->setVisible(false);
            }
            /* the WORLD'S MODS box: the error box's recipe (Kenshi_WindowC titled in caps, the sentence centred in the message box's
               colour, Kenshi_Button2 buttons lit by hand), an overlapped child of the tab so it draws over the rows' text */
            const int aw = (W * 3) / 4, ax = (W - aw) / 2;
            const int ay = rb.top + (rb.h * 4) / kModsSlots, ah = rb.top + (rb.h * 9) / kModsSlots - ay;
            MyGUI::Widget* araw = MkOver(og, n.typeWindow, std::string("Kenshi_WindowC"), ax, ay, aw, ah, std::string(kOptModsAskName));
            MyGUI::Window* awin = (araw != 0) ? araw->castType<MyGUI::Window>(false) : 0;
            MyGUI::Widget* ac = (awin != 0) ? awin->getClientWidget() : 0;
            if (awin != 0 && ac != 0)
            {
                awin->setMovable(false);
                awin->setCaption(MyGUI::UString(coopmods::kModsAskTitle));
                /* T-1631: the boxes' layout (NoticeLayoutFor) - a panel row's buttons, a quarter of the box wide, the small gap
                   around the sentence and the buttons */
                const int cw = ac->getWidth(), ch = ac->getHeight();
                const coopui::NoticeLayout al = coopui::NoticeLayoutFor(ch, g_layGeom.lineH);
                const int ag = coopui::NoticeGapOf(g_layGeom.lineH);
                const int bh = al.btnH, by = al.btnY, bwQ = coopui::PanelBottomBtnW(cw), bw = bwQ < bh ? bh : bwQ;
                MyGUI::Widget* tw = Mk(ac, n.typeEdit, n.skinWrap, ag, al.textY, cw - 2 * ag, al.textH, std::string(kOptModsAskTextName));
                MyGUI::EditBox* te = (tw != 0) ? tw->castType<MyGUI::EditBox>(false) : 0;
                if (te != 0)
                {
                    te->setEditStatic(true); te->setEditReadOnly(true); te->setEditMultiLine(true); te->setEditWordWrap(true);
                    te->setTextAlign(MyGUI::Align::Center);
                    te->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
                    te->setCaption(MyGUI::UString(coopmods::kModsAskText));
                }
                MyGUI::Widget* yb = Mk(ac, n.typeButton, std::string("Kenshi_Button2"), ag, by, bw, bh, std::string(kOptModsYesName));
                MyGUI::Widget* nb2 = Mk(ac, n.typeButton, std::string("Kenshi_Button2"), cw - bw - ag, by, bw, bh, std::string(kOptModsNoName));
                MyGUI::Button* yb2 = (yb != 0) ? yb->castType<MyGUI::Button>(false) : 0;
                MyGUI::Button* nb3 = (nb2 != 0) ? nb2->castType<MyGUI::Button>(false) : 0;
                if (yb2 != 0) yb2->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
                if (nb3 != 0) nb3->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
            }
            if (araw != 0) araw->setVisible(false);
        }
        Mk(og, n.typeButton, n.skinBtn1, 0,        bb.top, btnW, bb.h,                                   n.optDefaultsBtn);
        Mk(og, n.typeButton, n.skinBtn1, W - btnW, bb.top, btnW, bb.h,                                   n.optDoneBtn);
        {   /* in a running world, for a game that is not an admin now: the line in its own row over DEFAULTS and DONE (PanelPushOptions);
               on the title screen the layout has no such row and the line is never shown */
            const coopui::PanelBand nb = coopui::PanelSlotBand(optLay, coopui::kSlotOptNote, rowH);
            MyGUI::Widget* aw = Mk(og, n.typeText, std::string("Kenshi_TextboxStandardText"), 0, nb.h > 0 ? nb.top : rb.top + rb.h, W, nb.h > 0 ? nb.h : bb.top - rb.top - rb.h, std::string(kOptAdminLineName));
            MyGUI::TextBox* at = aw != 0 ? aw->castType<MyGUI::TextBox>(false) : 0;
            if (at != 0) { at->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter); UiTextOnDark(at); at->setVisible(false); }
        }
    }

    /* [9] PROFILES: the list (NAME / FACTION / LAST PLAYED - its own highlight marks the pick), NEW PROFILE and DELETE
       PROFILE under it, PLAY bottom-right.  The status area and BACK are the shared ones; NEW PROFILE's name and DELETE
       PROFILE? are the dialog group's. */
    {
        MyGUI::Widget* fg = Mk(c, n.typeWidget, n.skinPanel, 0, 0, W, H, n.profGroup);
        if (fg == 0) { PanelBuildFailed(gui, raw, "the Your profiles screen's group could not be created"); return; }
        const int W = wProf, btnW = coopui::PanelBottomBtnW(wProf);
        const coopui::PanelBand lb = coopui::PanelSlotBand(coopui::kLayProfiles, coopui::kSlotList, rowH);
        const coopui::PanelBand kb = coopui::PanelSlotBand(coopui::kLayProfiles, coopui::kSlotListBtns, rowH);
        const coopui::PanelBand bb = coopui::PanelSlotBand(coopui::kLayProfiles, coopui::kSlotButtons, rowH);
        Mk(fg, n.typeMulti,  n.skinMulti, 0,            lb.top, W,      lb.h, n.profList);
        Mk(fg, n.typeButton, n.skinBtn1,  0,            kb.top, btnW,   kb.h, n.profNew);
        Mk(fg, n.typeButton, n.skinBtn1,  btnW + gap,   kb.top, btnW,   kb.h, n.profDelete);
        Mk(fg, n.typeButton, n.skinBtn1,  W - btnW,     bb.top, btnW,   bb.h, n.profPlay);
    }

    /* SAVES OF <WORLD>: the list (MADE / HOW / SIZE) or the line in its place, DELETE under it, LOAD bottom-right; PanelLayout places them. */
    {
        MyGUI::Widget* sg = Mk(c, n.typeWidget, n.skinPanel, 0, 0, W, H, n.saveGroup);
        if (sg == 0) { PanelBuildFailed(gui, raw, "the SAVES screen's group could not be created"); return; }
        const int W = wSaves, btnW = coopui::PanelBottomBtnW(wSaves);
        const coopui::PanelBand lb = coopui::PanelSlotBand(coopui::kLaySaves, coopui::kSlotList, rowH);
        const coopui::PanelBand kb = coopui::PanelSlotBand(coopui::kLaySaves, coopui::kSlotListBtns, rowH);
        const coopui::PanelBand bb = coopui::PanelSlotBand(coopui::kLaySaves, coopui::kSlotButtons, rowH);
        const coopui::PanelSpan sd = coopui::PanelRowBtnAt(W, gap, 3, 2);
        Mk(sg, n.typeMulti,  n.skinMulti, 0,        lb.top,      W,      lb.h, n.saveList);
        Mk(sg, n.typeEdit,   n.skinWrap,  12,       lb.top + 40, W - 44, rowH, n.saveEmpty);
        Mk(sg, n.typeButton, n.skinBtn1,  sd.x,     kb.top,      sd.w,   kb.h, n.saveDelete);
        Mk(sg, n.typeButton, n.skinBtn1,  W - btnW, bb.top,      btnW,   bb.h, n.saveLoad);
    }

    /* [7] JOIN GAME: the friends list (FRIEND / WORLD / PLAYERS / PASSWORD - or the line in its place), REFRESH under it at the right,
       JOIN BY ADDRESS, then IP ADDRESS level with its box, PASTE on the right. */
    {
        const int W = wJoin, btnW = coopui::PanelBottomBtnW(wJoin), sideW = coopui::PanelSideBtnW(wJoin);
        const coopui::PanelBand fl = coopui::PanelSlotBand(coopui::kLayJoin, coopui::kSlotList, rowH);
        const coopui::PanelBand fk = coopui::PanelSlotBand(coopui::kLayJoin, coopui::kSlotListBtns, rowH);
        const coopui::PanelBand fa = coopui::PanelSlotBand(coopui::kLayJoin, coopui::kSlotJoinByAddr, rowH);
        Mk(jg, n.typeMulti,  n.skinMulti,   0,         fl.top, W,         fl.h, n.friendList);
        Mk(jg, n.typeEdit,   n.skinWrap,    12,        fl.top + rowH / 2, W - 24, fl.h - rowH / 2, n.friendEmpty);   /* where the rows would be */
        Mk(jg, n.typeButton, n.skinBtn1,    W - btnW,  fk.top, btnW,      fk.h, n.friendRefreshBtn);
        Mk(jg, n.typeText,   n.skinCaption, 0,         fa.top, W,         fa.h, n.joinByAddrLabel);
        const coopui::PanelPairRect jr = coopui::PanelLabelBoxAt(W, labelCol0, coopui::PanelSlotBand(coopui::kLayJoin, coopui::kSlotAddrRow, rowH), 0, sideW + gap);
        Mk(jg, n.typeText,   n.skinCaption, jr.labelX, jr.top, jr.labelW, jr.h, n.joinLabel);
        Mk(jg, n.typeEdit,   n.skinEdit,    jr.boxX,   jr.top, jr.boxW,   jr.h, n.joinEdit);
        Mk(jg, n.typeButton, n.skinBtn1,    W - sideW, jr.top, sideW,     jr.h, n.pasteBtn);
        const coopui::PanelPairRect jp = coopui::PanelLabelBoxAt(W, labelCol0, coopui::PanelSlotBand(coopui::kLayJoin, coopui::kSlotPortRow, rowH),
                                                                 coopui::PanelPortBoxW(W), 0);   /* T-793: PORT under ADDRESS */
        Mk(jg, n.typeText,   n.skinCaption, jp.labelX, jp.top, jp.labelW, jp.h, n.joinPortLabel);
        Mk(jg, n.typeEdit,   n.skinEdit,    jp.boxX,   jp.top, jp.boxW,   jp.h, n.joinPortEdit);
    }

    /* T-201 N1b (owner 166): PLAYER NAME - ONE box, its label and its hint - the top row of HOST GAME and JOIN GAME.  Made on the
       inner area after both groups (so over them), shown on those two screens only (PanelPush) and placed by PanelLayout. */
    {
        const coopui::PanelPairRect nm = coopui::PanelLabelBoxAt(wHost, labelCol0, coopui::PanelSlotBand(coopui::kLayHost, coopui::kSlotNameRow, rowH), 0, 0);
        const coopui::PanelBand hint = coopui::PanelSlotBand(coopui::kLayHostHint, coopui::kSlotNameHint, rowH);
        Mk(c, n.typeText, n.skinCaption, nm.labelX, nm.top,   nm.labelW, nm.h,   n.nameLabel);
        Mk(c, n.typeEdit, n.skinEdit,    nm.boxX,   nm.top,   nm.boxW,   nm.h,   n.nameEdit);
        Mk(c, n.typeEdit, n.skinWrap,    nm.boxX,   hint.top, nm.boxW,   hint.h, n.nameHint);
    }

    /* [4][5] and PROFILES' two - THE DIALOGS (NEW WORLD, DELETE WORLD?, NEW PROFILE, DELETE PROFILE?): one group, shown on
       those screens only; the text, the name row (the NEW ones), CANCEL left and the action right - placed by PanelLayout. */
    MyGUI::Widget* dg = Mk(c, n.typeWidget, n.skinPanel, 0, 0, W, H, n.dlgGroup);
    if (dg == 0) { PanelBuildFailed(gui, raw, "the dialog group could not be created"); return; }
    const int btnW = coopui::PanelBottomBtnW(W);   /* the dialogs' and the shared bottom row's - PanelLayout sets each screen's */
    Mk(dg, n.typeEdit,   n.skinWrap,    0, 0, W,    rowH, n.dlgText);
    Mk(dg, n.typeText,   n.skinCaption, 0, 0, W,    rowH, n.dlgNameLabel);
    Mk(dg, n.typeEdit,   n.skinEdit,    0, 0, W,    rowH, n.dlgNameEdit);
    Mk(dg, n.typeButton, n.skinBtn1,    0, 0, btnW, rowH, n.dlgCancel);
    Mk(dg, n.typeButton, n.skinBtn1,    0, 0, btnW, rowH, n.dlgOk);
    Mk(dg, n.typeEdit,   n.skinEdit,    0, 0, W,    rowH, n.pwEdit);        /* T-290: PASSWORD REQUIRED's box and its two buttons */
    Mk(dg, n.typeButton, n.skinBtn1,    0, 0, btnW, rowH, n.pwCancelBtn);
    Mk(dg, n.typeButton, n.skinBtn1,    0, 0, btnW, rowH, n.pwJoinBtn);
    Mk(dg, n.typeButton, n.skinTick,    0, 0, rowH, rowH, n.resetKeepTick);   /* RESET WORLD?'s keep-buildings tick box, its label, its last paragraph */
    Mk(dg, n.typeText,   std::string("Kenshi_TextboxStandardText"), 0, 0, W, rowH, n.resetKeepLabel);
    Mk(dg, n.typeEdit,   n.skinWrap,    0, 0, W,    rowH, n.resetTail);
    Mk(dg, n.typeButton, n.skinTick,    0, 0, rowH, rowH, n.resetDeadTick);   /* T-1383: keep-dead and keep-relations, each as keep-buildings */
    Mk(dg, n.typeText,   std::string("Kenshi_TextboxStandardText"), 0, 0, W, rowH, n.resetDeadLabel);
    Mk(dg, n.typeButton, n.skinTick,    0, 0, rowH, rowH, n.resetRelTick);
    Mk(dg, n.typeText,   std::string("Kenshi_TextboxStandardText"), 0, 0, W, rowH, n.resetRelLabel);
    /* T-1096 part 3 (owner 1224; the approved page): NEW PROFILE's START WITH row - its label as PROFILE NAME's, then GAME OPTIONS'
       < / value / > (the same skins) - and the hint line under it; IMPORT FROM SINGLE PLAYER's saves list (Kenshi's Load Game list, as
       the worlds list), the line in its place, COMES ALONG / STAYS BEHIND (the same list look, one column each, nothing to pick) and the
       arrival line.  Placed by PanelLayout, shown by PanelPushStart. */
    Mk(dg, n.typeText,   n.skinCaption, 0, 0, W,    rowH, n.startLabel);
    Mk(dg, n.typeButton, n.skinBtn1,    0, 0, rowH, rowH, n.startDec);
    Mk(dg, n.typeText,   n.skinFlat,    0, 0, W,    rowH, n.startVal);
    Mk(dg, n.typeButton, n.skinBtn1,    0, 0, rowH, rowH, n.startInc);
    Mk(dg, n.typeEdit,   n.skinWrap,    0, 0, W,    rowH, n.startHint);
    Mk(dg, n.typeMulti,  n.skinMulti,   0, 0, W,    rowH, n.impList);
    Mk(dg, n.typeEdit,   n.skinWrap,    0, 0, W,    rowH, n.impEmpty);
    Mk(dg, n.typeEdit,   n.skinWrap,    0, 0, W,    rowH, n.impCarry);   /* T-1383: the one sentence, the creator's two tick boxes and the note */
    Mk(dg, n.typeButton, n.skinTick,    0, 0, rowH, rowH, n.impDeadTick);
    Mk(dg, n.typeText,   std::string("Kenshi_TextboxStandardText"), 0, 0, W, rowH, n.impDeadLabel);
    Mk(dg, n.typeButton, n.skinTick,    0, 0, rowH, rowH, n.impRelTick);
    Mk(dg, n.typeText,   std::string("Kenshi_TextboxStandardText"), 0, 0, W, rowH, n.impRelLabel);
    Mk(dg, n.typeEdit,   n.skinWrap,    0, 0, W,    rowH, n.impNote);
    Mk(dg, n.typeEdit,   n.skinWrap,    0, 0, W,    rowH, n.impArrival);

    /* The status area, in ordinary sentences - an EditBox on the game's own Kenshi_WordWrapEmpty skin, which is exactly what
       Kenshi_MessageBox.layout does for its own text - and the shared bottom row: BACK and the action button (its caption
       set by PanelPush from the mode).  Placed by PanelLayout. */
    Mk(c, n.typeEdit,   n.skinWrap, 0, 0, W,    rowH, n.status);
    Mk(c, n.typeButton, n.skinBtn1, 0, 0, btnW, rowH, n.goBtn);
    Mk(c, n.typeButton, n.skinBtn1, 0, 0, btnW, rowH, n.closeBtn);

    g_layListSkin = UiListSkinRead(UiMulti(gui, n.worldList), Mk(cl, std::string("ListBox"), std::string("Kenshi_MultiSubListBox"), 0, 0, 8 * rowH, 8 * rowH,
                                                                 std::string("CoopPanelListProbe")));
    /* Now the properties and the delegates.  Every one of these lookups is by name and non-throwing. */
    MyGUI::EditBox* e;
    e = UiEdit(gui, n.portEdit);   if (e) { e->setEditMultiLine(false); e->setMaxTextLength(coopcfg::kCfgPortFieldMax); }
    e = UiEdit(gui, n.joinEdit);   if (e) { e->setEditMultiLine(false); e->setMaxTextLength(coopcfg::kCfgAddrFieldMax); }
    e = UiEdit(gui, n.joinPortEdit); if (e) { e->setEditMultiLine(false); e->setMaxTextLength(coopcfg::kCfgPortFieldMax); }   /* T-793 */
    e = UiEdit(gui, n.dlgNameEdit); if (e) { e->setEditMultiLine(false); e->setMaxTextLength(coopcfg::kCfgWorldFieldMax); }   /* mp3: 48, the World box's limit */
    /* T-290: the PASSWORD boxes show stars - the engine's own password mode (EditBox::setEditPassword, imported from MyGUIEngine_x64
       like the calls above). */
    e = UiEdit(gui, n.hostPwEdit); if (e) { e->setEditMultiLine(false); e->setMaxTextLength(coopui::kPanelPwFieldMax); e->setEditPassword(true); }
    e = UiEdit(gui, n.pwEdit);     if (e) { e->setEditMultiLine(false); e->setMaxTextLength(coopui::kPanelPwFieldMax); e->setEditPassword(true); }
    e = UiEdit(gui, n.dlgText);    if (e) { e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true); }
    e = UiEdit(gui, n.resetTail);  if (e) { e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true); }
    e = UiEdit(gui, n.keepNote);   if (e) { e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true); }
    g_keepNoteShown.clear();   /* new widgets: the keep-running row is pushed whole again */
    g_keepShownSig.clear();
    e = UiEdit(gui, n.nameEdit);   if (e) { e->setEditMultiLine(false); e->setMaxTextLength(coopcfg::kCfgPlayerNameFieldMax); }
    e = UiEdit(gui, n.nameHint);   if (e) { e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true); }
    e = UiEdit(gui, n.steamLine);  if (e) { e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true); }   /* HOSTING's Steam line wraps */
    e = UiEdit(gui, n.playersBox); if (e) { e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true); }   /* mp4 */
    e = UiEdit(gui, n.optFeeEdit);  if (e) { e->setEditMultiLine(false); e->setMaxTextLength(coopui::kFeeBoxDigits); e->setVisible(false); }   /* T-556 */
    e = UiEdit(gui, n.status);
    if (e == 0) { PanelBuildFailed(gui, raw, "the status area could not be found after it was created"); return; }
    e->setEditStatic(true);
    e->setEditReadOnly(true);
    e->setEditMultiLine(true);
    e->setEditWordWrap(true);
    /* ui3 (ui3-title-panel-look item 7 / fix 4): body text in Kenshi's message-box colour (Kenshi_MessageBox.layout TextColour
       0.871 0.845 0.810), not the skin's near-black, which was unreadable on the dark panel. */
    {
        const std::string* const bodies[] = { &n.status, &n.nameHint, &n.steamLine, &n.playersBox,
                                              &n.dlgText, &n.resetTail, &n.keepNote, &n.worldEmpty, &n.saveEmpty,
                                              &n.friendEmpty,     /* JOIN GAME's line in the friends list's place */
                                              &n.inviteEmpty };   /* INVITE FRIENDS' line in the list's place */
        for (size_t bi = 0; bi < sizeof(bodies) / sizeof(bodies[0]); ++bi)
        { MyGUI::EditBox* be = UiEdit(gui, *bodies[bi]); if (be) be->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f)); }
    }

    MyGUI::TextBox* t;
    MyGUI::Widget* w;
    w = UiFind(gui, n.portLabel);   if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString("PORT")); else ::InterlockedIncrement64(&g_panelCastNull); }
    w = UiFind(gui, n.hostProfLabel); if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString("PROFILE")); else ::InterlockedIncrement64(&g_panelCastNull); }   /* T-201 PP6' */
    w = UiFind(gui, n.hostPwLabel); if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString("PASSWORD")); else ::InterlockedIncrement64(&g_panelCastNull); }   /* T-290 */
    w = UiFind(gui, n.homeAddrLabel); if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString("LOCAL ADDRESS")); else ::InterlockedIncrement64(&g_panelCastNull); }   /* ui5 */
    w = UiFind(gui, n.netAddrLabel); if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString("INTERNET ADDRESS")); else ::InterlockedIncrement64(&g_panelCastNull); }   /* T-510 */
    w = UiFind(gui, n.dlgNameLabel); if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString("WORLD NAME")); else ::InterlockedIncrement64(&g_panelCastNull); }
    w = UiFind(gui, n.joinLabel);   if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString("ADDRESS")); else ::InterlockedIncrement64(&g_panelCastNull); }   /* T-793: decision 960's words */
    w = UiFind(gui, n.joinPortLabel); if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString("PORT")); else ::InterlockedIncrement64(&g_panelCastNull); }   /* T-793 */
    w = UiFind(gui, n.nameLabel);   if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString("PLAYER NAME")); else ::InterlockedIncrement64(&g_panelCastNull); }
    w = UiFind(gui, n.resetKeepLabel); if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString(coopui::kResetKeepLabel)); else ::InterlockedIncrement64(&g_panelCastNull); }
    {   /* T-1383: the new tick boxes' labels (the approved page's words) */
        const std::string* const nm[4] = { &n.resetDeadLabel, &n.resetRelLabel, &n.impDeadLabel, &n.impRelLabel };
        const char* const cap[4] = { coopui::kResetKeepDeadLabel, coopui::kResetKeepRelLabel, spimport::kTickDead, spimport::kTickRelations };
        for (int li = 0; li < 4; ++li)
        { w = UiFind(gui, *nm[li]); if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString(cap[li])); else ::InterlockedIncrement64(&g_panelCastNull); } }
    }
    w = UiFind(gui, n.keepLabel);   if (w) { t = w->castType<MyGUI::TextBox>(false); if (t) t->setCaption(MyGUI::UString(keeprun::kKeepLabel)); else ::InterlockedIncrement64(&g_panelCastNull); }
    /* ui5 - EVERY LABEL LEVEL WITH ITS BOX: the label is as tall as the box (coopui::PanelLabelBoxAt) and its text is centred
       in it here - Kenshi_TextboxPaintedText / StandardText carry no vertical align of their own.  TextBox::setTextAlign is
       the call ui3's title row already made (no new import). */
    {
        const std::string* const labs[] = { &n.nameLabel, &n.portLabel, &n.joinLabel, &n.joinPortLabel, &n.dlgNameLabel, &n.homeAddrLabel, &n.homeAddr,
                                            &n.hostProfLabel, &n.hostProfValue, &n.netAddrLabel, &n.netAddr,
                                            &n.vpnAddrLabel, &n.vpnAddr, &n.hostPwLabel,   /* T-201 PP6'; T-510; T-631; T-290 */
                                            &n.joinByAddrLabel, &n.steamLabel,   /* JOIN GAME's JOIN BY ADDRESS; HOSTING's STEAM */
                                            &n.resetKeepLabel, &n.keepLabel,   /* RESET WORLD?'s and HOST GAME's tick boxes */
                                            &n.resetDeadLabel, &n.resetRelLabel, &n.impDeadLabel, &n.impRelLabel };   /* T-1383 */
        for (size_t li = 0; li < sizeof(labs) / sizeof(labs[0]); ++li)
        { w = UiFind(gui, *labs[li]); t = w ? w->castType<MyGUI::TextBox>(false) : 0; if (t) t->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter); }
        for (int li = 0; li < coopui::kOptRowsShown; ++li)
        { w = UiFind(gui, n.optLabel[li]); t = w ? w->castType<MyGUI::TextBox>(false) : 0; if (t) t->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter); }
        /* Kenshi_TextboxStandardText's own text colour is near-black, unreadable on the dark window: these labels take the
           light body-text colour the status area's sentences use (above). */
        /* T-1631 (owner 2156): HOSTING's STEAM, LOCAL ADDRESS, INTERNET ADDRESS (and the RADMIN / HAMACHI row beside them) and their
           addresses too - they were near-black on the dark window; now the PLAYERS tab's light colour. */
        const std::string* const plain[] = { &n.hostProfValue, &n.resetKeepLabel, &n.keepLabel, &n.resetDeadLabel, &n.resetRelLabel, &n.impDeadLabel, &n.impRelLabel,
                                             &n.steamLabel, &n.homeAddrLabel, &n.homeAddr, &n.netAddrLabel, &n.netAddr, &n.vpnAddrLabel, &n.vpnAddr };
        for (size_t li = 0; li < sizeof(plain) / sizeof(plain[0]); ++li)
        { w = UiFind(gui, *plain[li]); UiTextOnDark(w ? w->castType<MyGUI::TextBox>(false) : 0); }
        for (int li = 0; li < coopui::kOptRowsShown; ++li)
        { w = UiFind(gui, n.optLabel[li]); UiTextOnDark(w ? w->castType<MyGUI::TextBox>(false) : 0); }
    }

    MyGUI::Button* b;
    b = UiBtn(gui, n.modeHost);   if (b == 0) { PanelBuildFailed(gui, raw, "the HOST button vanished after it was created"); return; }
    b->setCaption(MyGUI::UString("HOST GAME"));  b->setFontName(n.fontLarge);
    b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopModeHostClicked);
    b = UiBtn(gui, n.modeJoin);   if (b == 0) { PanelBuildFailed(gui, raw, "the JOIN button vanished after it was created"); return; }
    b->setCaption(MyGUI::UString("JOIN GAME"));  b->setFontName(n.fontLarge);
    b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopModeJoinClicked);
    /* mp3: the Host a game screen's buttons and the dialogs'.  mp5: Game options opens its screen for the picked world. */
    {
        /* ui2: the worlds list's two columns and its pick.  Widths split the list's inner width (less the skin's frame and the
           scroll bar, kenshi_templates.xml Kenshi_MultiListBox / Kenshi_MultiSubListBox) 60 / 40. */
        const int inner = wHost - 32;
        MyGUI::MultiListBox* ml = UiMulti(gui, n.worldList);
        if (ml) { ml->addColumn(MyGUI::UString("WORLD"), (inner * 60) / 100); ml->addColumn(MyGUI::UString("LAST PLAYED"), inner - (inner * 60) / 100);
                  ml->eventListChangePosition += MyGUI::newDelegate(OnCoopWorldListPicked);
                  ml->requestOperatorLess = MyGUI::newDelegate(OnCoopWorldListLess); }   /* ui2b: the heads sort by time / case ignored */
        e = UiEdit(gui, n.worldEmpty);
        if (e) { e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true);
                 e->setCaption(MyGUI::UString("No worlds yet.")); e->setVisible(false); }
    }
    b = UiBtn(gui, n.newWorldBtn); if (b) { b->setCaption(MyGUI::UString("NEW WORLD")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopNewWorldClicked); }
    b = UiBtn(gui, n.optionsBtn);  if (b) { b->setCaption(MyGUI::UString("GAME OPTIONS")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopGameOptionsClicked); }
    {
        /* mp5: the Game options screen's buttons. */
        static const char* const kTabWords[coopui::kOptTabCount] = { "DIFFICULTY", "WORLD", "MULTIPLAYER", "MODS" };   /* ui1; T-247: MODS */
        for (int t = 0; t < coopui::kOptTabCount; ++t)
        { b = UiBtn(gui, n.optTab[t]); if (b) { b->setCaption(MyGUI::UString(kTabWords[t])); b->eventMouseButtonClick += MyGUI::newDelegate(kOptTabFns[t]); } }
        b = UiBtn(gui, std::string(kOptModsUseName)); if (b) { b->setCaption(MyGUI::UString("USE MY MODS FOR THIS WORLD")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopModsUse); }   /* T-247 */
        b = UiBtn(gui, std::string(kOptModsOrderName)); if (b) { b->setCaption(MyGUI::UString(coopmods::kModsOrderButton)); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopModsOrder); }   /* T-1375 */
        b = UiBtn(gui, std::string(kOptModsYesName)); if (b) { b->setCaption(MyGUI::UString("YES")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopModsYes); }
        b = UiBtn(gui, std::string(kOptModsNoName));  if (b) { b->setCaption(MyGUI::UString("NO")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopModsNo); }
        for (int r = 0; r < coopui::kOptRowsShown; ++r)
        {
            b = UiBtn(gui, n.optDec[r]);  if (b) { b->setCaption(MyGUI::UString("<")); b->eventMouseButtonClick += MyGUI::newDelegate(kOptDecFns[r]); }
            b = UiBtn(gui, n.optInc[r]);  if (b) { b->setCaption(MyGUI::UString(">")); b->eventMouseButtonClick += MyGUI::newDelegate(kOptIncFns[r]); }
            b = UiBtn(gui, n.optTick[r]); if (b) b->eventMouseButtonClick += MyGUI::newDelegate(kOptTickFns[r]);
        }
        b = UiBtn(gui, n.optDefaultsBtn); if (b) { b->setCaption(MyGUI::UString("DEFAULTS")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopOptDefaults); }
        b = UiBtn(gui, n.optDoneBtn);     if (b) { b->setCaption(MyGUI::UString("DONE")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopOptDone); }
    }
    b = UiBtn(gui, n.deleteBtn);   if (b) { b->setCaption(MyGUI::UString(saveui::kDeleteBtn)); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopDeleteWorldClicked); }
    b = UiBtn(gui, n.resetBtn);    if (b) { b->setCaption(MyGUI::UString("RESET")); b->eventMouseButtonClick += MyGUI::newDelegate(OnResetWorldClicked); }
    b = UiBtn(gui, n.renameBtn);   if (b) { b->setCaption(MyGUI::UString("RENAME")); b->eventMouseButtonClick += MyGUI::newDelegate(OnRenameWorldClicked); }   /* T-1505 */
    b = UiBtn(gui, n.savesBtn);    if (b) { b->setCaption(MyGUI::UString(saveui::kSavesBtn)); b->eventMouseButtonClick += MyGUI::newDelegate(OnSavesClicked); }
    b = UiBtn(gui, n.saveLoad);    if (b) { b->setCaption(MyGUI::UString(saveui::kLoadBtn)); b->eventMouseButtonClick += MyGUI::newDelegate(OnSaveLoadClicked); }
    b = UiBtn(gui, n.saveDelete);  if (b) { b->setCaption(MyGUI::UString(saveui::kDeleteBtn)); b->eventMouseButtonClick += MyGUI::newDelegate(OnSaveDeleteClicked); }
    {   /* the saves list's columns, 39 / 35 / 26 of the inner width, and its pick */
        const int inner = wSaves - 32, c0 = (inner * 39) / 100, c1 = (inner * 35) / 100;
        MyGUI::MultiListBox* ml = UiMulti(gui, n.saveList);
        if (ml) { ml->addColumn(MyGUI::UString(saveui::kColMade), c0); ml->addColumn(MyGUI::UString(saveui::kColHow), c1);
                  ml->addColumn(MyGUI::UString(saveui::kColSize), inner - c0 - c1);
                  ml->eventListChangePosition += MyGUI::newDelegate(OnSaveListPicked);
                  ml->requestOperatorLess = MyGUI::newDelegate(OnSaveListLess); }
        e = UiEdit(gui, n.saveEmpty);
        if (e) { e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true);
                 e->setCaption(MyGUI::UString(saveui::kNewNoSaves)); e->setVisible(false); }
    }
    b = UiBtn(gui, n.resetKeepTick); if (b) b->eventMouseButtonClick += MyGUI::newDelegate(OnResetKeepClicked);   /* RESET WORLD?'s keep-buildings tick box */
    b = UiBtn(gui, n.resetDeadTick); if (b) b->eventMouseButtonClick += MyGUI::newDelegate(OnResetDeadClicked);   /* T-1383 */
    b = UiBtn(gui, n.resetRelTick);  if (b) b->eventMouseButtonClick += MyGUI::newDelegate(OnResetRelClicked);
    b = UiBtn(gui, n.impDeadTick);   if (b) b->eventMouseButtonClick += MyGUI::newDelegate(OnImpDeadClicked);
    b = UiBtn(gui, n.impRelTick);    if (b) b->eventMouseButtonClick += MyGUI::newDelegate(OnImpRelClicked);
    b = UiBtn(gui, n.keepTick);      if (b) b->eventMouseButtonClick += MyGUI::newDelegate(OnKeepRunClicked);     /* HOST GAME's keep-running tick box */
    b = UiBtn(gui, n.dlgCancel);   if (b) { b->setCaption(MyGUI::UString("CANCEL")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopDlgCancelClicked); }
    b = UiBtn(gui, n.dlgOk);       if (b) { b->setCaption(MyGUI::UString("CREATE")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopDlgOkClicked); }
    {   /* T-1096 part 3: START WITH and IMPORT FROM SINGLE PLAYER - their words are spimport.h's (the approved page) */
        w = UiFind(gui, n.startLabel);
        t = w ? w->castType<MyGUI::TextBox>(false) : 0;
        if (t) { t->setCaption(MyGUI::UString(spimport::kStartWithLabel)); t->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter); }
        else ::InterlockedIncrement64(&g_panelCastNull);
        b = UiBtn(gui, n.startDec); if (b) { b->setCaption(MyGUI::UString("<")); b->eventMouseButtonClick += MyGUI::newDelegate(OnStartDecClicked); }
        b = UiBtn(gui, n.startInc); if (b) { b->setCaption(MyGUI::UString(">")); b->eventMouseButtonClick += MyGUI::newDelegate(OnStartIncClicked); }
        const std::string* const texts[] = { &n.startHint, &n.impEmpty, &n.impArrival, &n.impCarry, &n.impNote };   /* T-1383: the sentence and the note */
        for (size_t ti = 0; ti < sizeof(texts) / sizeof(texts[0]); ++ti)
        {
            e = UiEdit(gui, *texts[ti]);
            if (e) { e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true);
                     e->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f)); e->setVisible(false); }   /* the body-text colour */
        }
        e = UiEdit(gui, n.impEmpty);   if (e) e->setCaption(MyGUI::UString(spimport::kPickNone));
        e = UiEdit(gui, n.impArrival); if (e) e->setCaption(MyGUI::UString(spimport::kArrival));
        const int inner = wImp - 32;   /* as the worlds list: its frame and scroll bar */
        MyGUI::MultiListBox* im = UiMulti(gui, n.impList);
        if (im) { im->addColumn(MyGUI::UString(spimport::kPickColSave), (inner * 60) / 100); im->addColumn(MyGUI::UString(spimport::kPickColPlayed), inner - (inner * 60) / 100);
                  im->eventListChangePosition += MyGUI::newDelegate(OnImpListPicked);
                  im->requestOperatorLess = MyGUI::newDelegate(OnImpListLess); }
        g_impListShown = -1;
    }
    b = UiBtn(gui, n.pasteBtn);   if (b) { b->setCaption(MyGUI::UString("PASTE")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopPasteClicked); }
    {   /* JOIN GAME's friends list: four columns (24 / 40 / 16 / 20 of the inner width, as the worlds list's frame and scroll bar), its
           pick, REFRESH, the line in its place and JOIN BY ADDRESS; the rows are read on the next push */
        const int inner = wJoin - 32;
        const int c0 = (inner * 24) / 100, c1 = (inner * 40) / 100, c2 = (inner * 16) / 100;
        MyGUI::MultiListBox* fm = UiMulti(gui, n.friendList);
        if (fm) { fm->addColumn(MyGUI::UString("HOST"), c0); fm->addColumn(MyGUI::UString("WORLD"), c1);
                  fm->addColumn(MyGUI::UString("PLAYERS"), c2); fm->addColumn(MyGUI::UString("PASSWORD"), inner - c0 - c1 - c2);
                  fm->eventListChangePosition += MyGUI::newDelegate(OnFriendListPicked); }
        e = UiEdit(gui, n.friendEmpty);
        if (e) { e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true); e->setVisible(false); }
        b = UiBtn(gui, n.friendRefreshBtn); if (b) { b->setCaption(MyGUI::UString("REFRESH")); b->eventMouseButtonClick += MyGUI::newDelegate(OnFriendRefreshClicked); }
        MyGUI::Widget* fw = UiFind(gui, n.joinByAddrLabel);
        MyGUI::TextBox* ft = fw ? fw->castType<MyGUI::TextBox>(false) : 0;
        if (ft) ft->setCaption(MyGUI::UString("JOIN BY ADDRESS")); else ::InterlockedIncrement64(&g_panelCastNull);
        g_friendListShownGen = -1;
    }
    {   /* HOSTING's STEAM row and INVITE FRIENDS; INVITE FRIENDS' two columns (FRIEND / STATUS, half each of the inner
           width less the frame and scroll bar, as JOIN GAME's list), its pick, the line in its place and INVITE */
        MyGUI::Widget* tw = UiFind(gui, n.steamLabel);
        MyGUI::TextBox* tt = tw ? tw->castType<MyGUI::TextBox>(false) : 0;
        if (tt) tt->setCaption(MyGUI::UString("STEAM")); else ::InterlockedIncrement64(&g_panelCastNull);
        b = UiBtn(gui, n.inviteOpenBtn); if (b) { b->setCaption(MyGUI::UString("INVITE FRIENDS")); b->eventMouseButtonClick += MyGUI::newDelegate(OnInviteOpenClicked); }
        const int inner = wInvite - 32;
        MyGUI::MultiListBox* im = UiMulti(gui, n.inviteList);
        if (im) { im->addColumn(MyGUI::UString("FRIEND"), inner / 2); im->addColumn(MyGUI::UString("STATUS"), inner - inner / 2);
                  im->eventListChangePosition += MyGUI::newDelegate(OnInviteListPicked); }
        e = UiEdit(gui, n.inviteEmpty);
        if (e) { e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true); e->setVisible(false); }
        b = UiBtn(gui, n.inviteSendBtn); if (b) { b->setCaption(MyGUI::UString("INVITE")); b->eventMouseButtonClick += MyGUI::newDelegate(OnInviteSendClicked); }
        g_inviteShownGen = -1;
    }
    /* mp4: Copy, and Choose my profile drawn greyed with no handler (the profiles step builds it). */
    b = UiBtn(gui, n.copyBtn);    if (b) { b->setCaption(MyGUI::UString("COPY")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopCopyClicked); }
    b = UiBtn(gui, n.netShowBtn); if (b) { b->setCaption(MyGUI::UString("SHOW")); b->eventMouseButtonClick += MyGUI::newDelegate(OnNetAddrShowClicked); }   /* T-510 */
    b = UiBtn(gui, n.netCopyBtn); if (b) { b->setCaption(MyGUI::UString("COPY")); b->eventMouseButtonClick += MyGUI::newDelegate(OnNetAddrCopyClicked); }
    b = UiBtn(gui, n.vpnCopyBtn); if (b) { b->setCaption(MyGUI::UString("COPY")); b->eventMouseButtonClick += MyGUI::newDelegate(OnVpnAddrCopyClicked); }   /* T-631 */
    b = UiBtn(gui, n.hostPwShowBtn); if (b) { b->setCaption(MyGUI::UString("SHOW")); b->eventMouseButtonClick += MyGUI::newDelegate(OnHostPwShowClicked); }   /* T-290 */
    b = UiBtn(gui, n.pwJoinBtn);     if (b) { b->setCaption(MyGUI::UString("JOIN")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopDlgOkClicked); }   /* T-290: PASSWORD REQUIRED */
    b = UiBtn(gui, n.pwCancelBtn);   if (b) { b->setCaption(MyGUI::UString("CANCEL")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopDlgCancelClicked); }
    b = UiBtn(gui, n.chooseBtn);  if (b) { b->setCaption(MyGUI::UString("CHOOSE PROFILE")); b->setEnabled(false); b->setVisible(false); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopChooseProfileClicked); }   /* prof3: wired */
    /* prof3: the Your profiles screen's buttons and column heads. */
    b = UiBtn(gui, n.profPlay);   if (b) { b->setCaption(MyGUI::UString("PLAY")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopProfPlayClicked); }
    b = UiBtn(gui, n.hostProfChangeBtn); if (b) { b->setCaption(MyGUI::UString("CHANGE")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopHostProfChangeClicked); }   /* T-201 PP6' */
    b = UiBtn(gui, n.profNew);    if (b) { b->setCaption(MyGUI::UString("NEW PROFILE")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopProfNewClicked); }
    b = UiBtn(gui, n.profDelete); if (b) { b->setCaption(MyGUI::UString("DELETE PROFILE")); b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopProfDeleteClicked); }
    {
        /* ui2: the profiles list's three columns (34 / 36 / 30 of the inner width) and its pick. */
        const int inner = wProf - 32;
        const int c0 = (inner * 34) / 100, c1 = (inner * 36) / 100;
        MyGUI::MultiListBox* ml = UiMulti(gui, n.profList);
        if (ml) { ml->addColumn(MyGUI::UString("NAME"), c0); ml->addColumn(MyGUI::UString("FACTION"), c1);
                  ml->addColumn(MyGUI::UString("LAST PLAYED"), inner - c0 - c1);
                  ml->eventListChangePosition += MyGUI::newDelegate(OnCoopProfListPicked);
                  ml->requestOperatorLess = MyGUI::newDelegate(OnCoopProfListLess); }    /* ui2b: as the worlds list's */
    }
    b = UiBtn(gui, n.goBtn);      if (b == 0) { PanelBuildFailed(gui, raw, "the action button vanished after it was created"); return; }
    b->setCaption(MyGUI::UString(g_panelMode == 0 ? "HOST" : "JOIN")); b->setFontName(n.fontLarge);
    b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopGoClicked);
    b = UiBtn(gui, n.closeBtn);   if (b == 0) { PanelBuildFailed(gui, raw, "the Back button vanished after it was created"); return; }
    b->setCaption(MyGUI::UString("BACK"));
    b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopBackClicked);
    b = UiBtn(gui, n.landBackBtn); if (b == 0) { PanelBuildFailed(gui, raw, "the Multiplayer screen's Back button vanished after it was created"); return; }
    b->setCaption(MyGUI::UString("BACK"));
    b->eventMouseButtonClick += MyGUI::newDelegate(OnCoopBackClicked);

    g_panelStatusShown = -1;
    g_panelStatusCaption.clear();   /* ui7 fold (review-ui7 #4): the new status widget is empty - no old text to measure (a false fallback) */
    g_worldListShown = -1;   /* ui2: both lists were just created empty - the push below fills them */
    g_profListShown = -1;
    g_saveListShown = -1;
    PanelPush(gui);

    /* THE LAST TWO STEPS, and their order is the whole of "exists implies wired": anything that threw
       above leaves CoopPanel on screen with g_panelBuiltOk still 0, and the next tick destroys it and
       builds it again rather than finding it and returning. */
    /* U2-b: the rectangle this panel was laid out from, so the steady state below can see the parent
       change size under it.  Written BEFORE the built-ok flag goes up, so no tick can ever find a panel
       that is built and has no rectangle recorded. */
    ::InterlockedExchange(&g_panelAtParentW, (LONG)parentW);
    ::InterlockedExchange(&g_panelAtParentH, (LONG)parentH);
    ::InterlockedIncrement64(&g_panelBuilt);
    ::InterlockedExchange(&g_panelBuiltOk, 1);
    g_panelFailStreak = 0;

    if (const int sw_qd = QuietLogDecide(&s_rlPanelBuildLogs, "[UI] built CoopPanel", 0, 0))
    {
        ++g_panelBuildLogs;
        /* The evidence line prints its INPUTS (6a lesson 12): a status area that is off the bottom of
           the window, or a row height of 3, is a number here before it is a screenshot. */
        std::stringstream ss;
        ss.imbue(std::locale::classic());
        ss << "[UI] built CoopPanel #" << (long long)g_panelBuilt
           << " skin=" << n.skinWindow
           << " parent=(" << parentW << "," << parentH << ")"
           << " panel=(" << pxLeft << "," << pyTop << "," << pW << "," << pH << ")"
           << " client=(" << W << "," << H << ")"
           << " rowH=" << rowH << " lineH=" << g_layGeom.lineH << (lineH <= 0 ? "(fallback)" : "")
           << " list[frame,row]=" << g_layListSkin.framePx << "," << g_layListSkin.rowPx
           << " mode=" << (g_panelMode == 0 ? "HOST" : "JOIN")
           << " screen=" << (long long)g_panelScreen
           << " threadId=" << (long long)::GetCurrentThreadId()
           << " - the button WRITES shared_wastelands.cfg and then asks config.cpp to re-read it and arm on"
              " the next title tick. This file opens no socket itself.";
        RateLogOut(sw_qd, ss.str());
    }
}

/* ------------------------------------------------------------------------------------------------
   U2 / review-p8i M-2 - THE TITLE-SCREEN NOTICE.
   One read-only, word-wrapped EditBox on the game's own Kenshi_WordWrapEmpty skin - the same thing
   Kenshi_MessageBox.layout uses for its own text - laid across the top of the title art, so a sentence
   the panel cannot show (because there is no panel) still reaches the player.  It is a child of the same
   parent the MULTIPLAYER button uses, so it is destroyed with the title screen like everything else of
   ours, its name begins with "Coop" and carries no '_' (RE_Kenshi's suffix test can never match it), and
   it is destroyed BY POINTER, never by a name sweep (F725 R8).
   ------------------------------------------------------------------------------------------------ */
static void NoticeFailed(const char* why)
{
    const coopui::PanelRefusal r = coopui::PanelNoteRefusal(g_noticeFailStreak, kPanelFailStreakCap);
    g_noticeFailStreak = r.streak;
    if (r.giveUp == 0) return;
    ::InterlockedExchange(&g_noticeWanted, 0);
    ::InterlockedIncrement64(&g_noticeGaveUp);
    ErrorLog(std::string("[UI] the title-screen notice could not be created after ")
             + coopui::PanelNum((long long)kPanelFailStreakCap) + " tries - " + (why ? why : "?")
             + ". It has stopped trying. The sentence it was carrying is in the [UI] line above this one,"
               " and it is the only place that sentence now exists.");
}

/* ui1 - HARNESS SCREENSHOTS (`shot <label> dialog`): each dialog's absolute on-screen rectangle in MyGUI's view pixels (the
   game window's client area - Inferred: MyGUI's view is the render window), logged when it shows and again when it changes.
   ui2: the title-screen panel too, as coop-panel. */
static int g_rectHl[4] = { -1, -1, -1, -1 }, g_rectNotice[4] = { -1, -1, -1, -1 }, g_rectQuiet[4] = { -1, -1, -1, -1 };
/* uishot (owner 2026-09-27) - TEST-ONLY `uipreview`: what the preview put up. MAIN THREAD (the command channel and the title
   tick share the title pump). kind 0 none, 1 a title panel screen, 2 the title error box, 3 the host-left dialog, 4 the
   connection-problem notice. g_uiPrevPending: the title tick still owes the SHOWN line (logged once the widget exists). */
static int         g_uiPrevKind = 0, g_uiPrevPending = 0, g_uiPrevSampleWorlds = 0, g_uiPrevSampleProfs = 0;
static std::string g_uiPrevWhat;
static int g_rectPanel[4] = { -1, -1, -1, -1 };
static void UiRectForget(int* seen) { seen[0] = seen[1] = seen[2] = seen[3] = -1; }
static void UiLogRect(const char* name, MyGUI::Widget* w, int* seen)
{
    if (w == 0) return;
    const MyGUI::IntCoord c = w->getAbsoluteCoord();
    if (seen[0] == c.left && seen[1] == c.top && seen[2] == c.width && seen[3] == c.height) return;
    seen[0] = c.left; seen[1] = c.top; seen[2] = c.width; seen[3] = c.height;
    DebugLog(std::string("[UI] rect ") + name + " x=" + coopui::PanelNum((long long)c.left) + " y=" + coopui::PanelNum((long long)c.top)
             + " w=" + coopui::PanelNum((long long)c.width) + " h=" + coopui::PanelNum((long long)c.height));
}
/* ui1 (ui-polish-audit 3.3): the OK button takes the error box down (the tick destroys it on its next pass). */
static void OnCoopNoticeOkClicked(MyGUI::Widget* /*sender*/) { UiClearNotice(); }
/* T-247 (owner 1692): JOIN AS ADMIN on the MODS DON'T MATCH box - recorded here, acted on by the title tick (PressBoxReturnTick) */
static void OnCoopNoticeAdminClicked(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_noticeAdminPressed, 1); UiClearNotice(); }
/* T-1375: PUT MY MODS IN THE WORLD'S ORDER (1) and the MOD ORDER box's YES (2) - recorded here, acted on by PressBoxReturnTick */
static void OnCoopNoticeOrderClicked(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_noticeOrderPressed, 1); UiClearNotice(); }
static void OnCoopNoticeYesClicked(MyGUI::Widget* /*sender*/)   { ::InterlockedExchange(&g_noticeOrderPressed, 2); UiClearNotice(); }

/* ui7 - A BOX RE-FITTED TO ITS MEASURED TEXT.  The builders make the error / identity box at the estimate (coopui::NoticeBoxH),
   set its sentence, and call this: the body's text is measured (UiMeasureText - MyGUI's wrapped size at the body's real
   width, which a height change does not move), the box is made frame + coopui::NoticeClientHFor(text + inset, lineH) tall -
   its text, ONE BLANK LINE of the measured line height, the buttons - under the ceiling the builders keep (the title art's
   height - 20), and the body and buttons go to coopui::NoticeLayoutFor's rows.  The frame is measured too (the box's height
   minus its client's).  A failed measurement leaves the estimate's box (counted).  The title tick calls it again on the
   build's own tick and the two after it (the refit counters), so a size MyGUI settles only after a layout pass still lands - bounded,
   never a loop; setCoord only when a rectangle differs.  `key` = the build's number, so each build logs once. */
static long long g_boxFitBuilds = 0;
static int g_noticeRefit = 0, g_idBoxRefit = 0;   /* ticks of re-fit left after a box's build */
static void BoxPlaceY(MyGUI::Widget* w, int y, int h)
{
    if (w == 0) return;
    const MyGUI::IntCoord c = w->getCoord();
    if (c.top != y || c.height != h) w->setCoord(MyGUI::IntCoord(c.left, y, c.width, h));
}
static void BoxFitToText(MyGUI::Gui* gui, MyGUI::Widget* box, int ph, const char* bodyName, const char* btn0, const char* btn1,
                         int slot, const char* area)
{
    if (box == 0) return;
    MyGUI::Window* win = box->castType<MyGUI::Window>(false);
    MyGUI::Widget* c = (win != 0) ? win->getClientWidget() : 0;
    MyGUI::EditBox* e = UiEdit(gui, std::string(bodyName));
    MyGUI::Widget* b0 = UiFind(gui, std::string(btn0));
    MyGUI::Widget* b1 = (btn1 != 0) ? UiFind(gui, std::string(btn1)) : 0;
    if (c == 0 || e == 0 || b0 == 0) return;
    UiTextMeasure m;
    if (!UiMeasureText(e, &m)) return;   /* the estimate's box stays (counted) */
    UiMeasureLog(slot, area, (g_boxFitBuilds << 32) | ((long long)(m.lineH & 0xFFFF) << 16) | (long long)(m.textH & 0xFFFF), m);
    const MyGUI::IntCoord bc = box->getCoord();
    const int frameH = bc.height - c->getHeight();
    int nh = frameH + coopui::NoticeClientHFor(m.textH + m.insetH, m.lineH);
    if (nh > ph - 20) nh = ph - 20;   /* the builders' ceiling */
    if (nh != bc.height && nh > frameH) box->setCoord(MyGUI::IntCoord(bc.left, bc.top, bc.width, nh));
    const coopui::NoticeLayout lay = coopui::NoticeLayoutFor(c->getHeight(), m.lineH);
    BoxPlaceY(e, lay.textY, lay.textH);
    BoxPlaceY(b0, lay.btnY, lay.btnH);
    BoxPlaceY(b1, lay.btnY, lay.btnH);
}

/* ui1 (ui-polish-audit 3.3) - AN ERROR BOX, not a bare strip: the host-left dialog's recipe on the title screen - a
   Kenshi_WindowC window (title bar, no close X) titled by coopui::NoticeTitle (CAN'T LOAD / CAN'T JOIN / MOD MISMATCH /
   MULTIPLAYER), the sentence centred in Kenshi_WordWrapEmpty in the message box's colour, one Kenshi_Button2 OK. Still a
   CHILD of the title art (destroyed with the title screen), still named CoopNoticeText and destroyed by pointer; centred
   across the top, taller for a long sentence (the mods refusal lists mods). ui6 (decision 42): while it is live, Kenshi's
   menu under it is blocked (UiBoxBlockSync) and ESC presses its OK; the panel, when open, hides it and stays usable. */
static void NoticeBuild(MyGUI::Gui* gui, MyGUI::Widget* parent)
{
    const int pw = parent->getWidth();
    const int ph = parent->getHeight();
    if (pw < 120 || ph < 60) { NoticeFailed("the title screen's own parent is smaller than 120 x 60"); return; }
    const size_t len = g_noticeText.size();
    int nw = (pw * (len > 160 ? 40 : 30)) / 100; if (nw < 380) nw = 380;
    if (g_noticeOrderOffer == kNoticeOrderPut && nw < 540) nw = 540;   /* T-1375: room for PUT MY MODS IN THE WORLD'S ORDER beside OK */
    if (nw > pw - 20) nw = pw - 20;
    /* ui5 (panel-mockups.md section 10): as tall as its text, not a share of the screen - built at coopui::NoticeBoxH (the
       estimate) and re-fitted to the measured text below (ui7, BoxFitToText).
       ui6: its text, one blank line, OK - ui5's 150 px floor is gone (it stretched a short box's text area). */
    int nh = coopui::NoticeBoxH(g_noticeText, nw); if (nh > ph - 20) nh = ph - 20;
    if (nw < 200 || nh < 120) { NoticeFailed("the title screen is too small for the error box"); return; }
    const int nx = (pw - nw) / 2;
    const int ny = ph / 40;

    MyGUI::Widget* raw = MkOver(parent, NM().typeWindow, std::string("Kenshi_WindowC"), nx, ny, nw, nh, NM().notice);   /* ui3: own layer node */
    if (raw == 0) { NoticeFailed("createWidgetT returned null for the notice"); return; }
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    MyGUI::Widget* c = (win != 0) ? win->getClientWidget() : 0;
    if (win == 0 || c == 0) { gui->destroyWidget(raw); NoticeFailed("the notice is not a Window with a client area"); return; }
    win->setMovable(false);
    win->setCaption(MyGUI::UString((g_noticeTitle.empty() ? coopui::NoticeTitle(g_noticeText) : g_noticeTitle).c_str()));   /* T-201 N1 */
    const int W = c->getWidth(), H = c->getHeight();
    const coopui::NoticeLayout lay = coopui::NoticeLayoutIn(H);   /* ui6: the text, one blank line, the button row */
    int btnW = W / 4; if (btnW < 120) btnW = 120; if (btnW > W - 16) btnW = W - 16;
    MyGUI::Widget* bodyW = Mk(c, NM().typeEdit, NM().skinWrap, 8, lay.textY, W - 16, lay.textH, std::string("CoopNoticeBody"));
    MyGUI::Widget* okW = Mk(c, NM().typeButton, NM().skinBtn2, W - btnW - 8, lay.btnY, btnW, lay.btnH, std::string("CoopNoticeOk"));   /* ui5: OK bottom-right */
    int admBtnW = (btnW * 3) / 2; if (admBtnW > W / 2 - 16) admBtnW = W / 2 - 16;
    MyGUI::Widget* admW = g_noticeAdminOffer != 0 ? Mk(c, NM().typeButton, NM().skinBtn2, 8, lay.btnY, admBtnW, lay.btnH, std::string("CoopNoticeAdmin")) : 0;   /* T-247: JOIN AS ADMIN bottom-left */
    /* T-1375: PUT MY MODS IN THE WORLD'S ORDER bottom-left, as wide as the row leaves beside OK; the MOD ORDER box's YES bottom-left, OK's size */
    int ordBtnW = W - btnW - 24; if (ordBtnW < coopui::kModsOrderBtnLeastPx) ordBtnW = coopui::kModsOrderBtnLeastPx;   /* panelfit.h: never narrower than its caption */
    if (ordBtnW > W - 16) ordBtnW = W - 16;
    const char* const ordName = g_noticeOrderOffer == kNoticeOrderPut ? "CoopNoticeOrder" : "CoopNoticeYes";
    MyGUI::Widget* ordW = g_noticeOrderOffer != kNoticeOrderNone
        ? Mk(c, NM().typeButton, NM().skinBtn2, 8, lay.btnY, g_noticeOrderOffer == kNoticeOrderPut ? ordBtnW : btnW, lay.btnH, std::string(ordName)) : 0;
    MyGUI::EditBox* e = (bodyW != 0) ? bodyW->castType<MyGUI::EditBox>(false) : 0;
    MyGUI::Button* ok = (okW != 0) ? okW->castType<MyGUI::Button>(false) : 0;
    if (e == 0 || ok == 0) { gui->destroyWidget(raw); NoticeFailed("the error box's text or OK button could not be made"); return; }
    g_noticeFailStreak = 0;
    e->setEditStatic(true);
    e->setEditReadOnly(true);
    e->setEditMultiLine(true);
    e->setEditWordWrap(true);
    e->setTextAlign(MyGUI::Align::Center);   /* ui5b: centred, as Kenshi's own message box (manager decision 2026-09-27) */
    e->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    e->setCaption(MyGUI::UString(g_noticeText.c_str()));
    ok->setCaption(MyGUI::UString(g_noticeOrderOffer == kNoticeOrderAsk ? coopmods::kModsOrderNo : "OK"));   /* T-1375: the MOD ORDER question's NO */
    ok->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));   /* ui3: lit by hand, as UiHostLeftBody lights EXIT GAME */
    ok->eventMouseButtonClick += MyGUI::newDelegate(OnCoopNoticeOkClicked);
    MyGUI::Button* ord = (ordW != 0) ? ordW->castType<MyGUI::Button>(false) : 0;
    if (ord != 0)
    {   /* T-1375 */
        ord->setCaption(MyGUI::UString(g_noticeOrderOffer == kNoticeOrderPut ? coopmods::kModsOrderButton : coopmods::kModsOrderYes));
        ord->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
        ord->eventMouseButtonClick += MyGUI::newDelegate(g_noticeOrderOffer == kNoticeOrderPut ? OnCoopNoticeOrderClicked : OnCoopNoticeYesClicked);
    }
    MyGUI::Button* adm = (admW != 0) ? admW->castType<MyGUI::Button>(false) : 0;
    if (adm != 0)
    {
        adm->setCaption(MyGUI::UString(coopmods::kModsAdminJoinTitle));
        adm->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
        adm->eventMouseButtonClick += MyGUI::newDelegate(OnCoopNoticeAdminClicked);
    }
    ++g_boxFitBuilds;
    BoxFitToText(gui, raw, ph, "CoopNoticeBody", "CoopNoticeOk", adm != 0 ? "CoopNoticeAdmin" : ord != 0 ? ordName : 0, 4, "errorbox");   /* ui7: as tall as its MEASURED text */
    g_noticeRefit = 3;
    g_noticeShown = g_noticeSeq;
    ::InterlockedIncrement64(&g_noticeBuilt);
}

static void NoticeDestroy(MyGUI::Gui* gui, MyGUI::Widget* w)
{
    gui->destroyWidget(w);
    g_noticeShown = -1;
    ::InterlockedIncrement64(&g_noticeDestroyed);
    UiRectForget(g_rectNotice);   /* ui1 */
}

/* PP3d - THE IDENTITY BOX: the error box's recipe (Kenshi_WindowC titled in CAPS, the sentence centred in Kenshi_WordWrapEmpty
   in the message box's colour 0.871 0.845 0.810, Kenshi_Button2 buttons lit by hand) with 1 or 2 buttons, in the top third.
   An Overlapped child of the title art like the error box. Destroyed by pointer. ui6 (decision 42): while it is live, Kenshi's
   menu under it is blocked (UiBoxBlockSync) and ESC presses CANCEL (MULTIPLAYER DATA DAMAGED) or OK (CAN'T START). */
static const char* const kIdBoxName = "CoopIdentityBox";   /* no '_' in any of our names (RE_Kenshi's suffix match) */
static int g_rectIdBox[4] = { -1, -1, -1, -1 };
static void OnCoopIdBoxDismiss(MyGUI::Widget* /*sender*/)  { ::InterlockedExchange(&g_idBoxButton, (LONG)coopdata::kIdBoxDismiss); }
static void OnCoopIdBoxContinue(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_idBoxButton, (LONG)coopdata::kIdBoxContinue); }
static void IdBoxFailed(const char* why)
{
    const coopui::PanelRefusal r = coopui::PanelNoteRefusal(g_idBoxFailStreak, kPanelFailStreakCap);
    g_idBoxFailStreak = r.streak;
    if (r.giveUp == 0) return;
    ::InterlockedExchange(&g_idBoxWanted, 0);
    ErrorLog(std::string("[UI] the identity box could not be created after ") + coopui::PanelNum((long long)kPanelFailStreakCap)
             + " tries - " + (why ? why : "?") + ". It has stopped trying; HOST and JOIN stay refused.");
}
static void IdBoxBuild(MyGUI::Gui* gui, MyGUI::Widget* parent, int kind)
{
    const int pw = parent->getWidth();
    const int ph = parent->getHeight();
    if (pw < 120 || ph < 60) { IdBoxFailed("the title screen's own parent is smaller than 120 x 60"); return; }
    int nw = (pw * 36) / 100; if (nw < 540) nw = 540; if (nw > pw - 20) nw = pw - 20;
    int nh = coopui::NoticeBoxH(coopui::IdBoxText(kind), nw); if (nh > ph - 20) nh = ph - 20;   /* ui5: as tall as its text; ui6: + one blank line + the buttons, no 150 px floor; ui7: the estimate - re-fitted to the measured text below */
    if (nw < 200 || nh < 120) { IdBoxFailed("the title screen is too small for the identity box"); return; }
    const int nx = (pw - nw) / 2;
    const int ny = ph / 12;   /* the top third of the screen */
    MyGUI::Widget* raw = MkOver(parent, NM().typeWindow, std::string("Kenshi_WindowC"), nx, ny, nw, nh, std::string(kIdBoxName));
    if (raw == 0) { IdBoxFailed("createWidgetT returned null for the identity box"); return; }
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    MyGUI::Widget* c = (win != 0) ? win->getClientWidget() : 0;
    if (win == 0 || c == 0) { gui->destroyWidget(raw); IdBoxFailed("the identity box is not a Window with a client area"); return; }
    win->setMovable(false);
    win->setCaption(MyGUI::UString(coopui::IdBoxTitle(kind)));
    const int W = c->getWidth(), H = c->getHeight();
    const int nb = coopui::IdBoxButtons(kind);
    const coopui::NoticeLayout lay = coopui::NoticeLayoutIn(H);   /* ui6: the text, one blank line, the button row */
    const int btnH = lay.btnH;
    int btnW = nb == 2 ? (W - 24) / 2 : W / 4; if (btnW < 120) btnW = 120; if (btnW > 280) btnW = 280;
    const int gap = 8;
    /* ui5 (panel-mockups.md section 11): CANCEL bottom-left, the action (OK / CONTINUE AS NEW PLAYER) bottom-right. */
    const int bx = nb == 2 ? gap : W - btnW - gap;
    MyGUI::Widget* bodyW = Mk(c, NM().typeEdit, NM().skinWrap, 8, lay.textY, W - 16, lay.textH, std::string("CoopIdentityBody"));
    MyGUI::Widget* b0W = Mk(c, NM().typeButton, NM().skinBtn2, bx, lay.btnY, btnW, btnH, std::string("CoopIdentityDismiss"));
    MyGUI::Widget* b1W = nb == 2 ? Mk(c, NM().typeButton, NM().skinBtn2, W - btnW - gap, lay.btnY, btnW, btnH, std::string("CoopIdentityContinue")) : 0;
    MyGUI::EditBox* e = (bodyW != 0) ? bodyW->castType<MyGUI::EditBox>(false) : 0;
    MyGUI::Button* b0 = (b0W != 0) ? b0W->castType<MyGUI::Button>(false) : 0;
    MyGUI::Button* b1 = (b1W != 0) ? b1W->castType<MyGUI::Button>(false) : 0;
    if (e == 0 || b0 == 0 || (nb == 2 && b1 == 0)) { gui->destroyWidget(raw); IdBoxFailed("the identity box's text or buttons could not be made"); return; }
    g_idBoxFailStreak = 0;
    e->setEditStatic(true);
    e->setEditReadOnly(true);
    e->setEditMultiLine(true);
    e->setEditWordWrap(true);
    e->setTextAlign(MyGUI::Align::Center);   /* ui5b: centred, as the error box */
    e->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    e->setCaption(MyGUI::UString(coopui::IdBoxText(kind)));
    b0->setCaption(MyGUI::UString(coopui::IdBoxDismissCaption(kind)));
    b0->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    b0->eventMouseButtonClick += MyGUI::newDelegate(OnCoopIdBoxDismiss);
    if (b1 != 0)
    {
        b1->setCaption(MyGUI::UString(coopui::kIdBox2Continue));
        b1->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
        b1->eventMouseButtonClick += MyGUI::newDelegate(OnCoopIdBoxContinue);
    }
    ++g_boxFitBuilds;
    BoxFitToText(gui, raw, ph, "CoopIdentityBody", "CoopIdentityDismiss", nb == 2 ? "CoopIdentityContinue" : 0, 5, "identitybox");   /* ui7 */
    g_idBoxRefit = 3;
    g_idBoxShownKind = kind;
    DebugLog(std::string("[UI] the ") + coopui::IdBoxTitle(kind) + " box is on the title screen");
}
static void IdBoxDestroy(MyGUI::Gui* gui, MyGUI::Widget* w)
{
    gui->destroyWidget(w);
    g_idBoxShownKind = 0;
    UiRectForget(g_rectIdBox);
}

/* ui6 (decision 42, owner-approved 2026-09-28) - A BOX THAT NEEDS AN ANSWER BLOCKS KENSHI'S TITLE MENU UNTIL IT IS ANSWERED.
   Every title box has a button to press (the error box: OK, whatever its title; CAN'T START MULTIPLAYER: OK; MULTIPLAYER DATA
   DAMAGED: CANCEL + CONTINUE AS NEW PLAYER) - none is a passive notice - so every one blocks while it is live.  Kenshi's menu
   stays VISIBLE: the blocking layer is four PanelEmpty strips, which draw nothing (Kenshi's own message box does not dim
   either, runs/T457); a click on them does nothing but count boxBlockedClicks.
   THE CLICK ORDER IS NOT RELIED ON.  The panel's U2-b backdrop showed the trap: MyGUI 3.2.3 asks Overlapped siblings for
   clicks in CREATION order but draws them last-on-top (ui3b review HIGH), so a full-screen layer made before the box takes
   the box's clicks, and one made after it is only safe until a click raises a node (Inferred).  The strips therefore tile
   the title art AROUND the box's rectangle (coopui::BoxBlockStrips) and never overlap it: inside the box nothing of ours
   but the box is under the mouse, whatever the order.  Outside it a strip - an Overlapped child with its own layer node -
   is asked before the title buttons, which are plain children in the title art's own node (ui3 Fix A: child nodes first).
   One live box at a time (the identity box takes precedence and hides the error box), so there is one hole.
   Cut by the title tick when a box becomes live, and cut again when the box, its rectangle or the title art changes;
   dropped when no box is live (a button, ESC, the panel opened over it, the title screen gone) and by the fault latch. */
static const char* const kBoxBlockName[4] = { "CoopBoxBlockTop", "CoopBoxBlockBottom", "CoopBoxBlockLeft", "CoopBoxBlockRight" };
static int         g_boxBlockCut[6] = { -1, -1, -1, -1, -1, -1 };   /* TITLE PUMP ONLY: the hole (l t w h) and parent (w h) cut for */
static const void* g_boxBlockParent = 0;                             /* compared, never dereferenced */
static void OnCoopBoxBlockClick(MyGUI::Widget* /*sender*/) { ::InterlockedIncrement64(&g_boxBlockedClicks); }
static void UiBoxBlockForget()
{
    ::InterlockedExchange(&g_boxLive, 0);   /* ESC is the game's again */
    for (int i = 0; i < 6; ++i) g_boxBlockCut[i] = -1;
    g_boxBlockParent = 0;
}
/* By name on this tick, destroyed by pointer (the backdrop's rule, F725 R8). */
static int UiBoxBlockDestroyStrips(MyGUI::Gui* gui)
{
    int n = 0;
    for (int i = 0; i < 4; ++i)
    {
        MyGUI::Widget* w = gui->findWidgetT(std::string(kBoxBlockName[i]), false);
        if (w != 0) { gui->destroyWidget(w); ++n; }
    }
    return n;
}
/* Takes the strips away if anything says they may be up; costs nothing (no lookup) when nothing is. */
static void UiBoxBlockGone(MyGUI::Gui* gui, const char* why)
{
    if (g_boxBlockCut[0] < 0 && ::InterlockedCompareExchange(&g_boxLive, 0, 0) == 0) return;
    const int n = UiBoxBlockDestroyStrips(gui);
    UiBoxBlockForget();
    ::InterlockedIncrement64(&g_boxBlockDropped);
    DebugLog(std::string("[UI] ui6: Kenshi's title menu takes clicks again (") + coopui::PanelNum((long long)n)
             + " strips removed) - " + (why ? why : "?"));
}
/* The box `box` (live 1 the error box, 2 an identity box) is live under `parent`: make sure the strips are cut around it. */
static void UiBoxBlockSync(MyGUI::Gui* gui, MyGUI::Widget* parent, MyGUI::Widget* box, int live, int boxNew)
{
    ::InterlockedExchange(&g_boxLive, (LONG)live);   /* from now ESC answers this box (UiBoxEscFromEngine) */
    const MyGUI::IntCoord c = box->getCoord();     /* relative to the title art: the box is its child */
    const int pw = parent->getWidth(), ph = parent->getHeight();
    if (boxNew == 0 && g_boxBlockParent == (const void*)parent
     && g_boxBlockCut[0] == c.left && g_boxBlockCut[1] == c.top && g_boxBlockCut[2] == c.width && g_boxBlockCut[3] == c.height
     && g_boxBlockCut[4] == pw && g_boxBlockCut[5] == ph) return;   /* already cut for this box: no lookup, no work */
    UiBoxBlockDestroyStrips(gui);   /* a re-cut: the old strips go first, under the same names */
    int r[16];
    coopui::BoxBlockStrips(pw, ph, c.left, c.top, c.width, c.height, r);
    int made = 0;
    for (int i = 0; i < 4; ++i)
    {
        if (r[4 * i + 2] <= 0 || r[4 * i + 3] <= 0) continue;
        MyGUI::Widget* w = MkOver(parent, NM().typeWidget, NM().skinPanel, r[4 * i], r[4 * i + 1], r[4 * i + 2], r[4 * i + 3],
                                  std::string(kBoxBlockName[i]));
        if (w == 0) { ::InterlockedIncrement64(&g_boxBlockFailed); continue; }
        w->setNeedMouseFocus(true);   /* the whole point: it takes the click, and does nothing with it */
        w->eventMouseButtonClick += MyGUI::newDelegate(OnCoopBoxBlockClick);
        ++made;
    }
    /* Stored even when a strip failed: the next tick does not retry at 1 kHz; a changed rectangle or a new box cuts again. */
    g_boxBlockCut[0] = c.left; g_boxBlockCut[1] = c.top; g_boxBlockCut[2] = c.width; g_boxBlockCut[3] = c.height;
    g_boxBlockCut[4] = pw; g_boxBlockCut[5] = ph;
    g_boxBlockParent = (const void*)parent;
    ::InterlockedIncrement64(&g_boxBlockBuilt);
    DebugLog(std::string("[UI] ui6: Kenshi's title menu is blocked around the ") + (live == 2 ? "identity box" : "error box")
             + " (" + coopui::PanelNum((long long)made) + " transparent strips) - its buttons or ESC answer it");
}
/* ui7 fold (review-ui7 #1): a box's measured size re-read on the ticks after its build - the build's own tick included
   (the builders set 3, so two later ticks, then it stops).  Called on BOTH of the title tick's exits just before
   UiBoxBlockTick; before, it sat after the steady-state return, so it never ran while the button and box were up.  A
   count left over for a box that is gone is dropped, so it cannot fire on a later box's build. */
static void UiBoxRefitTick(MyGUI::Gui* gui, MyGUI::Widget* parent, MyGUI::Widget* notice, MyGUI::Widget* idbox)
{
    if (notice == 0) g_noticeRefit = 0;
    if (idbox == 0) g_idBoxRefit = 0;
    if (parent == 0) return;
    if (notice != 0 && g_noticeRefit > 0)
    {
        --g_noticeRefit;
        BoxFitToText(gui, notice, parent->getHeight(), "CoopNoticeBody", "CoopNoticeOk", 0, 4, "errorbox");
    }
    if (idbox != 0 && g_idBoxRefit > 0)
    {
        --g_idBoxRefit;
        BoxFitToText(gui, idbox, parent->getHeight(), "CoopIdentityBody", "CoopIdentityDismiss",
                     coopui::IdBoxButtons(g_idBoxShownKind) == 2 ? "CoopIdentityContinue" : 0, 5, "identitybox");
    }
}
/* The title tick's one call, on both of its return paths, after every box has been built or destroyed for this tick. */
static void UiBoxBlockTick(MyGUI::Gui* gui, MyGUI::Widget* parent, MyGUI::Widget* panel, MyGUI::Widget* notice,
                           MyGUI::Widget* idbox, int boxNew)
{
    /* ui3b (review MED): a box is hidden while the panel is open (the panel's status area carries the message) and shows
       again once it closes.  ui6: the error box is hidden while an identity box is up too - the identity box takes
       precedence (PP3d) - so one box is live at a time and the error box shows once the identity box is answered. */
    if (notice != 0) notice->setVisible(panel == 0 && idbox == 0);
    if (idbox != 0) idbox->setVisible(panel == 0);
    if (panel != 0 || parent == 0) { UiBoxBlockGone(gui, panel != 0 ? "the panel is open over the box" : "no title art"); return; }
    if (idbox != 0)       UiBoxBlockSync(gui, parent, idbox, 2, boxNew);
    else if (notice != 0) UiBoxBlockSync(gui, parent, notice, 1, boxNew);
    else                  UiBoxBlockGone(gui, "the box was answered");
}
/* The fault latch's drop (UiLatchPutBack): no tick runs again to do it. Own SEH frame, no C++ temporaries in it. */
static __declspec(noinline) void UiBoxBlockLatchDropInner()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) { UiBoxBlockForget(); return; }
    UiBoxBlockGone(gui, "the UI shut itself off after a fault");
}
static int UiBoxBlockLatchDropGuarded()
{
    __try { UiBoxBlockLatchDropInner(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
    return 0;
}
/* PP3d: a button of the box, handled on the title pump. Only CONTINUE AS NEW PLAYER on a DAMAGED box, pressed for real (not a
   preview), replaces the identity (IdentityReplaceByChoice checks coopdata::IdentityMayReplace again); every button closes it. */
static void IdBoxPressed(int button)
{
    const int shown = (int)::InterlockedCompareExchange(&g_idBoxWanted, 0, 0);
    if (shown == 0) return;
    if (g_idBoxPreview != 0)
        DebugLog("[UI] uipreview: an identity box button was pressed - the preview closes, nothing replaced");
    else if (shown == coopdata::kIdKindDamaged && coopdata::IdentityMayReplace(IdentitySessionOnlyKind(), button))
    {
        if (IdentityReplaceByChoice() != 0) DebugLog("[UI] CONTINUE AS NEW PLAYER - a new identity is in place; press HOST or JOIN again");
        else ErrorLog("[UI] CONTINUE AS NEW PLAYER did not replace the identity (the [CFG] line says why); HOST and JOIN stay refused");
    }
    else
        DebugLog(std::string("[UI] the identity box closed (") + coopui::IdBoxDismissCaption(shown) + ") - nothing changed; HOST and JOIN stay refused");
    IdBoxClear();
}

// "<something>_ExitButton" -> true. The prefix is a pointer printed in hex, which contains no '_',
// so the first '_' is always the layout separator.
static bool NameCarriesLayoutSuffix(const std::string& name, const char* suffix)
{
    const std::string::size_type p = name.find('_');
    if (p == std::string::npos) return false;
    return name.compare(p + 1, std::string::npos, suffix) == 0;
}

// Depth-limited so a cycle in someone else's widget tree cannot hang the menu thread. The title
// screen is four levels deep (Root / ImageBox / Button), so 12 is slack, not a constraint.
static MyGUI::Widget* FindByLayoutSuffix(MyGUI::Widget* w, const char* suffix, int depth)
{
    if (w == 0 || depth > 12) return 0;
    if (NameCarriesLayoutSuffix(w->getName(), suffix)) return w;
    const size_t n = w->getChildCount();
    for (size_t i = 0; i < n; ++i)
    {
        MyGUI::Widget* hit = FindByLayoutSuffix(w->getChildAt(i), suffix, depth + 1);
        if (hit != 0) return hit;
    }
    return 0;
}
MyGUI::Widget* UiFindLayoutSuffix(MyGUI::Widget* root, const char* suffix) { return FindByLayoutSuffix(root, suffix, 0); }
bool UiPlayerTyping()
{
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::Widget* w = im != 0 ? im->getKeyFocusWidget() : 0;
    MyGUI::EditBox* e = w != 0 ? w->castType<MyGUI::EditBox>(false) : 0;
    return typingfocus::Typing(e != 0, e != 0 && e->getInheritedVisible(), e != 0 && e->getInheritedEnabled(), e != 0 && e->getEditReadOnly());
}

/* U3 - THE COLUMN, FOUND LIVE.  col[0] = NEW GAME, col[1..5] = LOAD GAME, IMPORT GAME, OPTIONS, CREDITS, EXIT.
   Each must be a DIRECT child of `parent` (the title art ImageBox that holds the column), or it is treated as
   missing.  Returns 1 with every slot filled, else 0 with `why` naming the first one that was not there. */
static int UiFindColumn(MyGUI::Widget* parent, MyGUI::Widget* col[6], std::string& why)
{
    for (int k = 0; k < 6; ++k)
    {
        const char* suf = (k == 0) ? kNewGameSuffix : kBelowSuffixes[k - 1];
        MyGUI::Widget* w = FindByLayoutSuffix(parent, suf, 0);
        if (w == 0 || w->getParent() != parent)
        {
            why = std::string(suf) + (w == 0 ? " is not on the title screen" : " is not in the menu column's parent");
            return 0;
        }
        col[k] = w;
    }
    return 1;
}

/* THE GAME'S ROW STEP ON THE GAME'S ART: the live gap from CONTINUE's top to NEW GAME's top.  On the game's art neither is
   moved, and every menu button is align="Default" (pixel coords), so this gap is the pitch in both states of the column
   and through a background resize.  (On the mod's art the plan moves those two; it reads the game's step from the
   remembered originals - UiGameRows.)  Returns 0 with `why` when either is missing or the gap is not a positive row. */
static int UiLivePitch(MyGUI::Widget* parent, std::string& why)
{
    MyGUI::Widget* c = FindByLayoutSuffix(parent, kContinueSuffix, 0);
    if (c == 0 || c->getParent() != parent)
    {
        why = std::string(kContinueSuffix) + " is not in the menu column's parent";
        return 0;
    }
    MyGUI::Widget* g = FindByLayoutSuffix(parent, kNewGameSuffix, 0);
    if (g == 0 || g->getParent() != parent)
    {
        why = std::string(kNewGameSuffix) + " is not in the menu column's parent";
        return 0;
    }
    const int gap = g->getTop() - c->getTop();
    if (gap > 0) return gap;
    std::stringstream ss;
    ss.imbue(std::locale::classic());
    ss << "the gap from CONTINUE to NEW GAME is not a row (" << gap << " px)";
    why = ss.str();
    return 0;
}

/* U3: does the longer column fit?  EXIT ends up six rows under NEW GAME (ours + five moved), and its bottom
   must stay inside the parent.  At the layout's numbers that is 0.25 + 6 x 0.111111 + 0.0638889 = 0.980556,
   the very row P8a's button used below EXIT - so the longer column needs no room the old one did not use. */
static int UiColumnFits(MyGUI::Widget* parent, MyGUI::Widget* col[6], int pitch, std::string& why)
{
    const int bottom = col[0]->getTop() + 6 * pitch + col[5]->getHeight();
    if (pitch > 0 && bottom <= parent->getHeight()) return 1;
    std::stringstream ss;
    ss.imbue(std::locale::classic());
    ss << "the longer column would run off the parent (EXIT would end at y=" << bottom
       << ", parent height " << parent->getHeight() << ", rowPitch " << pitch << ")";
    why = ss.str();
    return 0;
}

/* U3 - THE MOVE, AND WHY IT CANNOT SHIFT TWICE.  Every button is put ONE ROW BELOW THE BUTTON ABOVE IT, read
   live: ours under NEW GAME, LOAD GAME under ours, IMPORT GAME under LOAD GAME, and so on down to EXIT.  A
   button already where that rule puts it is not touched, so running this on every check is a no-op at rest
   and puts back only what the engine moved.  Each keeps its own left, width and height and only its top changes,
   except ours, which takes EXIT's height.  Widget::setCoord(const IntCoord&) is VIRTUAL in MyGUI_Widget.h (line
   116), so this is a call through the vtable and adds no MyGUI import.  The game's art only (UiApplyColumn).
   Returns how many widgets it moved; `book` (kUiBook*) says which counter books the game buttons. */
static int UiApplyOrder(MyGUI::Widget* ours, MyGUI::Widget* col[6], int pitch, int book)
{
    int moved = 0;
    MyGUI::Widget* above = col[0];
    for (int k = 0; k < 6; ++k)
    {
        MyGUI::Widget* w = (k == 0) ? ours : col[k];
        const int want = above->getTop() + pitch;
        const int wantH = (w == ours) ? col[5]->getHeight() : w->getHeight();
        if (w->getTop() != want || w->getHeight() != wantH)
        {
            w->setCoord(MyGUI::IntCoord(w->getLeft(), want, w->getWidth(), wantH));
            ++moved;
            if (w != ours)
                ::InterlockedIncrement64(book == kUiBookReshift ? &g_uiBtnsReshifted : (book == kUiBookRepitch ? &g_uiBtnsRepitched : &g_uiBtnsMoved));
        }
        above = w;
    }
    return moved;
}

/* U3-b (review-u3): one line per MODE CHANGE - ordered -> fallback here, fallback -> ordered in
   UiOrderNowOrdered - so a fallback re-decided every tick, or at every pixel size of a drag, cannot become a
   log stream.  The counts carry the rest. */
static void UiOrderFallback(const std::string& why)
{
    ::InterlockedIncrement64(&g_uiOrderFallback);
    if (g_uiOrderLoggedMode == 2) return;
    g_uiOrderLoggedMode = 2;
    DebugLog(std::string("[UI] MENU ORDER FALLBACK: the MULTIPLAYER button goes below EXIT, not after NEW GAME,"
                         " because ") + why + ". Read buttonOrderFallback= in the ui[] readout.");
}

/* U3-b: the column is ordered (again).  Counted and logged only as a return FROM a fallback. */
static void UiOrderNowOrdered()
{
    if (g_uiOrderLoggedMode != 2) return;
    g_uiOrderLoggedMode = 1;
    ::InterlockedIncrement64(&g_uiOrderRestored);
    DebugLog(std::string("[UI] MENU ORDER RESTORED: the MULTIPLAYER button is back right after NEW GAME - the"
                         " column fits again. Read buttonOrderRestored= in the ui[] readout."));
}

/* The layout suffix of originals slot k (0 CONTINUE, 1 NEW GAME, 2..6 LOAD GAME .. EXIT). */
static const char* UiOrigSuffix(int k)
{
    return k == 0 ? kContinueSuffix : (k == 1 ? kNewGameSuffix : kBelowSuffixes[k - 2]);
}

static void UiRememberSlot(int k, MyGUI::Widget* w)
{
    g_uiOrigW[k] = w;
    g_uiOrigL[k] = w != 0 ? w->getLeft() : 0;
    g_uiOrigT[k] = w != 0 ? w->getTop() : 0;
    g_uiOrigWd[k] = w != 0 ? w->getWidth() : 0;
    g_uiOrigHt[k] = w != 0 ? w->getHeight() : 0;
}

/* Remember the seven game buttons' own coords (CONTINUE, NEW GAME, the five below; `cont` may be 0) before the first move.
   Already held for THESE widgets under THIS parent -> kept as they are (the column may be moved now, and must not be
   re-read as original); a CONTINUE missing from them is added while the column stands on the game's rows (which never
   move CONTINUE). */
static void UiRememberOriginals(MyGUI::Widget* parent, MyGUI::Widget* cont, MyGUI::Widget* col[6])
{
    if (g_uiOrigHeld != 0 && g_uiOrigParent == parent)
    {
        int same = 1;
        for (int k = 1; k < kUiOrigSlots; ++k)
            if (g_uiOrigW[k] != col[k - 1]) same = 0;
        if (same != 0)
        {
            if (g_uiOrigW[0] == 0 && cont != 0 && g_uiPutArt == 0) UiRememberSlot(0, cont);
            return;
        }
    }
    UiRememberSlot(0, cont);
    for (int k = 1; k < kUiOrigSlots; ++k) UiRememberSlot(k, col[k - 1]);
    g_uiOrigParent = parent;
    g_uiOrigHeld = 1;
}

/* THE PUT-BACK RESTORES, IT DOES NOT RECOMPUTE.  Each game button found live under this parent at its remembered address
   goes back to exactly its remembered coords and size; one that is gone is skipped (its pointer is compared, never
   followed).  The originals are spent either way, and the column no longer stands on the mod's art plan. */
static void UiPutBack(MyGUI::Widget* parent)
{
    if (g_uiOrigHeld != 0 && g_uiOrigParent == parent)
    {
        for (int k = 0; k < kUiOrigSlots; ++k)
        {
            if (g_uiOrigW[k] == 0) continue;
            MyGUI::Widget* w = FindByLayoutSuffix(parent, UiOrigSuffix(k), 0);
            if (w == 0 || w != g_uiOrigW[k] || w->getParent() != parent) continue;
            if (w->getLeft() != g_uiOrigL[k] || w->getTop() != g_uiOrigT[k] || w->getWidth() != g_uiOrigWd[k] || w->getHeight() != g_uiOrigHt[k])
                w->setCoord(MyGUI::IntCoord(g_uiOrigL[k], g_uiOrigT[k], g_uiOrigWd[k], g_uiOrigHt[k]));
        }
    }
    g_uiOrigHeld = 0;
    g_uiPutArt = 0;
}

/* THE COLUMN ON THE MOD'S ART.  Slot order of the whole column, as the menu pass numbers it (UiMenuSlot): 0 CONTINUE,
   1 NEW GAME, 2 ours, 3..7 LOAD GAME .. EXIT. */
static void UiColumnSlots(MyGUI::Widget* cont, MyGUI::Widget* col[6], MyGUI::Widget* ours, MyGUI::Widget* slot[kUiMenuSlots])
{
    slot[0] = cont;
    slot[1] = col[0];
    slot[2] = ours;
    for (int k = 1; k < 6; ++k) slot[k + 2] = col[k];
}

/* Does slot k's button count as shown: visible, or hidden by us under the open MULTIPLAYER panel (UiMenuColumnSync) - the
   column keeps its place while the panel is up.  Ours not made yet counts: it is about to be. */
static int UiColumnShown(MyGUI::Widget* parent, int k, MyGUI::Widget* w)
{
    if (w == 0) return k == 2 ? 1 : 0;
    if (w->getVisible()) return 1;
    return (g_uiMenuHeld != 0 && g_uiMenuParent == parent && g_uiMenuHidW[k] == w) ? 1 : 0;
}

/* The game's own row step and button height for the plan: from the remembered originals when they are held for these
   buttons (the plan moves CONTINUE and NEW GAME), else from the live, unmoved buttons. */
static void UiGameRows(MyGUI::Widget* parent, MyGUI::Widget* cont, MyGUI::Widget* col[6], int* pitch, int* height)
{
    if (g_uiOrigHeld != 0 && g_uiOrigParent == parent && g_uiOrigW[0] == cont && g_uiOrigW[1] == col[0])
    {
        *pitch = g_uiOrigT[1] - g_uiOrigT[0];
        *height = g_uiOrigHt[1];
        return;
    }
    *pitch = col[0]->getTop() - cont->getTop();
    *height = col[0]->getHeight();
}

/* One line per screen size and number of shown buttons. */
static void UiColumnLog(const swtitle::MenuColumn& m, int pw, int ph, int shown, int titleBottom, int gamePitch, int gameHeight)
{
    const int top = m.ok != 0 ? m.top : 0;
    if (pw == g_uiColLogW && ph == g_uiColLogH && shown == g_uiColLogShown && top == g_uiColLogTop) return;
    g_uiColLogW = pw;
    g_uiColLogH = ph;
    g_uiColLogShown = shown;
    g_uiColLogTop = top;
    ::InterlockedIncrement64(&g_uiColPlans);
    std::stringstream ss;
    ss.imbue(std::locale::classic());
    if (m.ok != 0)
        ss << "[UI] menu column: top=" << m.top << " pitch=" << m.pitch << " height=" << m.height << " for title bottom " << titleBottom
           << " on " << pw << "x" << ph << " (" << shown << " buttons shown; the game's pitch " << gamePitch << ", height " << gameHeight
           << "; the last button ends at " << (m.top + (shown - 1) * m.pitch + m.height) << ")";
    else
        ss << "[UI] menu column: no room under title bottom " << titleBottom << " on " << pw << "x" << ph << " for " << shown
           << " buttons (the game's pitch " << gamePitch << ", height " << gameHeight << ") - the game's own column stays";
    DebugLog(ss.str());
}

/* Where the column goes, read live.  `lay` (filled):  art 1 = the plan for the mod's art (swtitle::MenuColumnPlan: the first
   shown button's top, the row step and every button's height); art 0 = the game's rows - ours and the five under NEW GAME
   at the game's live pitch, CONTINUE and NEW GAME where the game put them.  The plan is used when the mod's art is on the
   title screen at its present size (TitleArtNoteBand), CONTINUE and the six column buttons are all found, and it has room;
   otherwise the game's rows, and a column standing on the plan is first put back to the game's own rows.  Returns 1 when
   the chosen rows fit (col[] filled, *cont = CONTINUE or 0), else 0 with `why`.  lay->pitch is the game's live pitch on
   the game's rows (0 when it cannot be read) - the fallback below EXIT uses it too. */
struct UiColumnLay { int art, top, pitch, height; };
static int UiColumnDecide(MyGUI::Widget* parent, MyGUI::Widget* ours, MyGUI::Widget* col[6], MyGUI::Widget** cont, UiColumnLay* lay, std::string& why)
{
    lay->art = 0;
    lay->top = 0;
    lay->pitch = 0;
    lay->height = 0;
    const int found = UiFindColumn(parent, col, why);
    MyGUI::Widget* c = FindByLayoutSuffix(parent, kContinueSuffix, 0);
    *cont = (c != 0 && c->getParent() == parent) ? c : 0;
    int titleBottom = 0, bandBottom = 0;
    if (found != 0 && *cont != 0 && TitleArtNoteBand(parent, &titleBottom, &bandBottom) != 0)
    {
        int gamePitch = 0, gameHeight = 0;
        UiGameRows(parent, *cont, col, &gamePitch, &gameHeight);
        MyGUI::Widget* slot[kUiMenuSlots];
        UiColumnSlots(*cont, col, ours, slot);
        int shown = 0;
        for (int k = 0; k < kUiMenuSlots; ++k) shown += UiColumnShown(parent, k, slot[k]);
        const swtitle::MenuColumn m = swtitle::MenuColumnPlan(parent->getHeight(), titleBottom, shown, gamePitch, gameHeight);
        UiColumnLog(m, parent->getWidth(), parent->getHeight(), shown, titleBottom, gamePitch, gameHeight);
        if (m.ok != 0)
        {
            lay->art = 1;
            lay->top = m.top;
            lay->pitch = m.pitch;
            lay->height = m.height;
            return 1;
        }
        ::InterlockedIncrement64(&g_uiColNoPlan);
    }
    if (g_uiPutArt != 0) UiPutBack(parent);
    std::string whyPitch;
    lay->pitch = UiLivePitch(parent, whyPitch);
    if (found == 0) return 0;
    if (lay->pitch <= 0) { why = whyPitch; return 0; }
    return UiColumnFits(parent, col, lay->pitch, why);
}

/* Put the column where `lay` says.  The game's rows: UiApplyOrder.  The plan: every shown button (UiColumnShown), top to
   bottom, at lay.top + row x lay.pitch and lay.height tall, its left and width kept; a hidden CONTINUE (no save) is left
   where it is and takes no row.  A button already there is not touched, so this is a no-op at rest.  Returns how many
   widgets it moved; `book` (kUiBook*) says which counter books the game buttons. */
static int UiApplyColumn(MyGUI::Widget* parent, MyGUI::Widget* ours, MyGUI::Widget* cont, MyGUI::Widget* col[6], const UiColumnLay& lay, int book)
{
    if (lay.art == 0) return UiApplyOrder(ours, col, lay.pitch, book);
    MyGUI::Widget* slot[kUiMenuSlots];
    UiColumnSlots(cont, col, ours, slot);
    int moved = 0, row = 0;
    for (int k = 0; k < kUiMenuSlots; ++k)
    {
        MyGUI::Widget* w = slot[k];
        if (w == 0 || UiColumnShown(parent, k, w) == 0) continue;
        const int top = lay.top + row * lay.pitch;
        ++row;
        if (w->getTop() == top && w->getHeight() == lay.height) continue;
        w->setCoord(MyGUI::IntCoord(w->getLeft(), top, w->getWidth(), lay.height));
        ++moved;
        if (w != ours)
            ::InterlockedIncrement64(book == kUiBookReshift ? &g_uiBtnsReshifted : (book == kUiBookRepitch ? &g_uiBtnsRepitched : &g_uiBtnsMoved));
    }
    g_uiPutArt = 1;
    if (moved != 0) ::InterlockedIncrement64(&g_uiColPlaced);
    return moved;
}

/* ui5c (user decision 40, 2026-09-27) - THE SUB-MENU REPLACES THE MAIN MENU.  While the MULTIPLAYER panel is up
   (our panel widget found live this tick - ui5c fold F2) the title column - CONTINUE, NEW GAME, ours, LOAD GAME, IMPORT GAME, OPTIONS, CREDITS, EXIT -
   is hidden, and it comes back when the panel closes.  Only a button that was VISIBLE is hidden and remembered;
   one the game had already hidden is never remembered, so we never show it.  The put-back shows a button only
   when the live lookup under the same parent finds it at the remembered address (compared, never followed).
   Hiding does not move anything - MyGUI keeps an invisible widget's coords - and the U3 order code reads only
   getTop / getLeft / getHeight / getParent, never visibility, so it works unchanged on a hidden column. */
static MyGUI::Widget* UiMenuSlot(MyGUI::Gui* gui, MyGUI::Widget* parent, int k)
{
    MyGUI::Widget* w = 0;
    if (k == 2) w = gui->findWidgetT(NM().ourBtn, false);
    else w = FindByLayoutSuffix(parent, k == 0 ? kContinueSuffix : (k == 1 ? kNewGameSuffix : kBelowSuffixes[k - 3]), 0);
    return (w != 0 && w->getParent() == parent) ? w : 0;   /* a direct child of the column's parent, or not ours to touch */
}

static void UiMenuClear()
{
    for (int k = 0; k < kUiMenuSlots; ++k) g_uiMenuHidW[k] = 0;
    g_uiMenuParent = 0;
    g_uiMenuHeld = 0;
    g_uiMenuCheckMs = 0;
}

static void UiMenuLog(const char* what, int n, const char* why)
{
    std::stringstream ss;
    ss.imbue(std::locale::classic());
    ss << "[UI] TITLE MENU " << what << " n=" << n << " (" << why << ")";
    DebugLog(ss.str());
}

/* The title the column was hidden on is gone (or rebuilt): clear the state WITHOUT touching a widget - a new
   title's buttons were never hidden by us.  A no-op, and no log, when nothing is held. */
static void UiMenuForget(const char* why)
{
    if (g_uiMenuHeld == 0) return;
    int held = 0;
    for (int k = 0; k < kUiMenuSlots; ++k) if (g_uiMenuHidW[k] != 0) ++held;
    UiMenuClear();
    ::InterlockedIncrement64(&g_uiMenuForgot);
    UiMenuLog("forgotten", held, why);
}

/* The put-back: a remembered button is shown only when the live lookup under `parent` finds it at the remembered
   address (compared, never followed).  Clears the state, counts one menuRestored, one log line.  ui5c fold (F3): shared
   by the pass below and the fault latch's one best-effort put-back (UiLatchPutBack). */
static void UiMenuRestore(MyGUI::Gui* gui, MyGUI::Widget* parent, const char* why)
{
    int shown = 0;
    for (int k = 0; k < kUiMenuSlots; ++k)
    {
        if (g_uiMenuHidW[k] == 0) continue;
        MyGUI::Widget* w = UiMenuSlot(gui, parent, k);
        if (w == 0 || w != g_uiMenuHidW[k]) continue;   /* gone or replaced: the stored pointer is not followed */
        w->setVisible(true);
        ++shown;
    }
    UiMenuClear();
    ::InterlockedIncrement64(&g_uiMenuRestored);
    UiMenuLog("restored", shown, why);
}

/* Called once per tick on a LIVE title, with the column's parent: from the steady-state return (our button's
   parent) and after the build step (EXIT's parent) - the same widget, since ours is created with
   parent->createWidget.  ui5c fold (F2): `panelUp` is the caller's "our panel widget was found live this tick",
   never g_panelBuiltOk, which a title destroyed under the panel used to leave up.  Panel closed and nothing held:
   returns at once, no walk.  Panel up: the column is walked on the transition and then every kUiOrderCheckEveryMs,
   never per frame - or at once when `force` is set (F6: our button was just made, and must not show for a pass). */
static void UiMenuColumnSync(MyGUI::Gui* gui, MyGUI::Widget* parent, int panelUp, int force)
{
    if (parent == 0) return;   /* both callers pass a live parent */
    if (g_uiMenuHeld != 0 && g_uiMenuParent != parent) UiMenuForget("the title screen was rebuilt");
    if (panelUp == 0)
    {
        if (g_uiMenuHeld == 0) return;
        UiMenuRestore(gui, parent, "the MULTIPLAYER panel closed");
        return;
    }
    const DWORD nowMs = ::GetTickCount();
    if (g_uiMenuHeld != 0 && force == 0 && (DWORD)(nowMs - g_uiMenuCheckMs) < kUiOrderCheckEveryMs) return;
    g_uiMenuCheckMs = nowMs;
    /* ui5c fold (F7): Held / Parent go up, and each pointer is stored, BEFORE its setVisible(false) - a fault part-way
       through the walk can then leave a remembered button still showing (harmless: the put-back shows it), never a
       hidden one nobody remembers. */
    const int first = (g_uiMenuHeld == 0) ? 1 : 0;
    if (first != 0)
    {
        g_uiMenuHeld = 1;
        g_uiMenuParent = parent;
    }
    int hid = 0;
    for (int k = 0; k < kUiMenuSlots; ++k)
    {
        MyGUI::Widget* w = UiMenuSlot(gui, parent, k);
        if (w == 0 || !w->getVisible()) continue;   /* already hidden (by the game, or by us) - not re-remembered */
        g_uiMenuHidW[k] = w;
        w->setVisible(false);
        ++hid;
    }
    if (first != 0)
    {
        ::InterlockedIncrement64(&g_uiMenuHidden);
        UiMenuLog("hidden", hid, "the MULTIPLAYER panel is open");
    }
    else if (hid > 0)
    {
        ::InterlockedExchangeAdd64(&g_uiMenuRehidden, (LONG64)hid);
    }
}

/* ui5c fold (F3) - THE FAULT LATCH PUTS THE COLUMN BACK.  Once g_uiDisabled is up, UiTitleTick returns at its top and
   no menu pass runs again, so a column hidden for an open panel stayed hidden for the rest of the process, and the
   first ESC was swallowed by panel flags nothing would lower.  On the transition into that state (UiTitleTick, once):
   both panel flags come down, and ONE best-effort put-back runs - the same compare-then-show, under the live parent
   found through our button or else EXIT, inside its own SEH frame; if that faults too the state is dropped and
   nothing is retried.  The panel widget itself is not touched. */
static __declspec(noinline) void UiMenuLatchPutBackInner()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) { UiMenuForget("the UI shut itself off and there is no GUI"); return; }
    MyGUI::Widget* parent = 0;
    MyGUI::Widget* ours = gui->findWidgetT(NM().ourBtn, false);
    if (ours != 0) parent = ours->getParent();
    if (parent == 0)
    {
        MyGUI::EnumeratorWidgetPtr roots = gui->getEnumerator();
        while (roots.next())
        {
            MyGUI::Widget* exitBtn = FindByLayoutSuffix(roots.current(), kExitSuffix, 0);
            if (exitBtn != 0) { parent = exitBtn->getParent(); break; }
        }
    }
    if (parent == 0 || parent != g_uiMenuParent) { UiMenuForget("the UI shut itself off and the column it hid is not live"); return; }
    UiMenuRestore(gui, parent, "the UI shut itself off after a fault");
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiMenuLatchPutBackGuarded()
{
    __try { UiMenuLatchPutBackInner(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
    return 0;
}
static void UiLatchPutBack()
{
    ::InterlockedExchange(&g_panelWanted, 0);     /* ESC is the game's again: UiCloseFromEngine answers 0 */
    ::InterlockedExchange(&g_panelBuiltOk, 0);
    /* ui6: and for a live box - its strips go (no tick will), so Kenshi's menu takes clicks again. The box itself stays, as
       before ui6: its buttons record a press nothing reads any more. */
    ::InterlockedExchange(&g_boxEscPending, 0);
    if (UiBoxBlockLatchDropGuarded() != 0)
    {
        UiBoxBlockForget();
        ErrorLog("[UI] ui6: removing the box's click-blocking strips after the UI shut itself off faulted as well: given up,"
                 " not retried - Kenshi's title menu may stay unclickable around the box until this title screen is rebuilt.");
    }
    UiModsTitleAskDrop("the UI shut itself off after a fault");   /* it holds the mouse, and no tick reads its buttons any more */
    if (g_uiMenuHeld == 0) return;
    if (UiMenuLatchPutBackGuarded() != 0)
    {
        UiMenuClear();
        ErrorLog("[UI] TITLE MENU put-back after the UI shut itself off faulted as well: given up, not retried - the title"
                 " column may stay hidden until this title screen is rebuilt (a game load and back) or the game restarts.");
    }
}

/* ui98 (owner decision 98 = A, 2026-09-28) - THE REFUSED BUTTON'S HOVER NOTE. On a refused game build the title button reads
   MULTIPLAYER, greyed and unclickable, and while the mouse is over it a small note says why, in the owner's exact words.
   HOW THE HOVER IS SEEN - not through MyGUI's ToolTipManager / eventToolTip. MyGUI does not pick a DISABLED widget (Widget::
   getLayerItemByPoint answers nothing for it - Inferred from MyGUI 3.2's source; the pick falls through to the title art), so no
   mouse-focus or tooltip event ever reaches the button; and Kenshi draws its own tooltips in game code (its layouts carry only
   empty "...Tooltip" catcher widgets, e.g. Kenshi_MainPanel.layout LifeBar1Tooltip - Read), which nothing of ours can call.
   So the refusal pump (it runs this tick every frame - coop.cpp) reads MyGUI's own pointer position (InputManager::
   getMousePosition) and tests it against the button's on-screen rectangle. The note is up exactly while that holds and
   nothing else is on top there: no modal window, and LayerManager::getWidgetFromPoint - the pick MyGUI's own mouse move
   makes - finds nothing, the button, or the title art under it.
   HOW IT LOOKS - Kenshi's own tooltip look is not reachable (above), so the mod's own notice look: the connection-problem
   strip's recipe (UiQuietBody: a Kenshi_FloatingPanelThinSkin panel, one Kenshi_GenericTextBoxFlat line in the message
   box's text colour), sized to its MEASURED text (TextBox::getTextSize, virtual - no import) plus a small inset, just
   below-right of the pointer and kept inside the title art. A child of the title art on its own layer node (MkOver), so it
   goes with the title screen and draws over the menu's captions; it takes no mouse, so it never covers what it describes.
   Built when the hover starts, destroyed when it ends. */
static const char* const kRefuseTipName     = "CoopRefusedTip";       /* 14 characters: no heap temporary per lookup */
static const char* const kRefuseTipTextName = "CoopRefusedTipText";
static const char* const kRefuseTipText     = "Multiplayer doesn't support this version of Kenshi.";   /* owner 98: EXACTLY these words */
static const char* const kRefuseTipTextMod  = "Another mod is blocking multiplayer.";                  /* owner 2290 a: EXACTLY these words */
static const char* UiRefuseTipText() { return coop::AddrOffForMod() != 0 ? kRefuseTipTextMod : kRefuseTipText; }
/* The MULTIPLAYER button is greyed: the start check refused this game, or another mod erased a hook of ours since (UiHookLostTick). */
static bool UiMultiplayerOff() { return coop::AddrOk() == 0 || coop::AddrHookLost() != 0; }

/* see ui.h. A load the engine already has goes on - the watch in the world says it there. */
static int g_hookLostShown = 0;
void UiHookLostTick()
{
    if (coop::AddrHookWatch(1, 0) == 0) return;
    if ((g_loadStage != 0 && coopui::LoadCancelAllowed(g_loadStage) == 0) || g_prepPhase == coopui::kPrepPosted) return;
    const char* const why = "another mod erased a hook of this mod";
    if (StoreLeftForTitle() == 0)   /* after a return to the title that road makes the leave */
    {
        if (g_loadStage != 0) LoadCancel(why);
        else if (g_pressBusy != 0) PressCancel(why);
        else if (ConfigRole() == kRoleHost && titleleave::StopsServer(g_nbProc != 0 ? 1 : 0, g_nbStartedKept) != 0) HostLeave(why);
        else if (ConfigRole() != kRoleSingle) ConfigLeave(why);
        g_prepPhase = coopui::kPrepNone;
    }
    ::InterlockedExchange(&g_panelWanted, 0);
    if (g_hookLostShown != 0) return;
    g_hookLostShown = 1;
    ::InterlockedExchange(&g_uiBtnWired, 0);   /* the next tick takes the button down and builds it again, greyed */
    DebugLog(std::string("[UI] the MULTIPLAYER button is greyed and not clickable from now on (hovering it shows the note '") + UiRefuseTipText()
             + "'): " + why + " - see the [HOOK] line; the title screen's other buttons stay as they are");
}
static const int kHoverTipPadX = 10, kHoverTipPadY = 6;   /* the inset around a hover note's text */
static const int kHoverTipDx = 18, kHoverTipDy = 22;      /* below-right of the pointer, clear of its arrow */
static int  g_refuseTipUp    = 0;       /* 1 while the note is (believed) on screen - it is looked up only then */
static int  g_refuseTipFails = 0;       /* builds failed in a row; at 3 it is given up for the run (no per-frame rebuild churn) */
static volatile LONG64 g_uiRefuseTipShows = 0;   /* times the note was put up - the ui[] readout's refusedNotes= */
static bool g_refuseTipLogged = false;
static int  g_refuseTipForced = 0;       /* TEST LEVER (KENSHI_COOP_TEST_SHOW_REFUSAL_NOTE=1): 1 = the note stays up, placed for a pointer at the button centre */
static bool g_refuseTipForcedRead = false;   /* the variable is read once, in UiCreateButton's refused branch, and nowhere else */
static int  g_rectRefuseTip[4] = { -1, -1, -1, -1 };

/* Whether a and b are one widget, or one sits inside the other. */
static bool UiSameBranch(MyGUI::Widget* a, MyGUI::Widget* b)
{
    for (MyGUI::Widget* p = a; p != 0; p = p->getParent()) if (p == b) return true;
    for (MyGUI::Widget* p = b; p != 0; p = p->getParent()) if (p == a) return true;
    return false;
}
/* Whether the pointer is over widget `w` with nothing else on top there (`at` = where it is) - the hover test of every hover
   note. A disabled widget is never picked by MyGUI (above), so this goes by the rectangle: the pointer is inside `w`'s
   on-screen rectangle, no modal window is up, and LayerManager::getWidgetFromPoint - the pick MyGUI's own mouse move makes -
   finds nothing, `w`, a part of `w` (an edit box's text area), or something `w` sits in (the title art under the greyed
   button, the options group under a greyed label). */
static bool UiPointerOver(MyGUI::Widget* w, MyGUI::IntPoint* at)
{
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im == 0 || w->getParent() == 0 || !w->getInheritedVisible() || im->isModalAny()) return false;
    const MyGUI::IntPoint& m = im->getMousePosition();
    const MyGUI::IntCoord c = w->getAbsoluteCoord();
    if (!coopui::PanelPointIn(m.left, m.top, c.left, c.top, c.width, c.height)) return false;
    MyGUI::LayerManager* lm = MyGUI::LayerManager::getInstancePtr();
    if (lm != 0)
    {
        MyGUI::Widget* top = lm->getWidgetFromPoint(m.left, m.top);
        if (top != 0 && !UiSameBranch(top, w)) return false;   /* something else is on top there */
    }
    *at = m;
    return true;
}
static void UiRefusedTipDrop(MyGUI::Gui* gui)
{
    if (g_refuseTipUp == 0) return;
    g_refuseTipUp = 0;
    MyGUI::Widget* tip = gui->findWidgetT(std::string(kRefuseTipName), false);
    if (tip != 0) gui->destroyWidget(tip);
    UiRectForget(g_rectRefuseTip);
}
/* A hover note's inside, in `tip` (a fresh thin panel `W` wide): the text `text` in the message box's text colour (widget
   `textName`), the panel sized to the measured text plus the line's own margins, the inset and the skin's frame. It takes no mouse. Null, with
   the panel destroyed, when any step fails.
   TWO-LINE NOTES (T-1198): a '\n' in `text` starts a new line. MyGUI's text layout (TextView::update, given the box's
   alignment) breaks at it and gives each line its own centring offset (LineInfo::offset) under Align::Center, and
   getTextSize answers the widest line by the lines' total height, so the measuring below fits both lines unchanged. */
static MyGUI::Widget* UiHoverTipFill(MyGUI::Gui* gui, MyGUI::Widget* tip, int W, const char* textName, const char* text)
{
    const UiNames& n = NM();
    tip->setNeedMouseFocus(false);
    MyGUI::Widget* tw = Mk(tip, n.typeText, n.skinFlat, kHoverTipPadX, kHoverTipPadY, W - 2 * kHoverTipPadX - 16, 30, std::string(textName));
    MyGUI::TextBox* tb = (tw != 0) ? tw->castType<MyGUI::TextBox>(false) : 0;
    if (tb == 0) { gui->destroyWidget(tip); return 0; }
    tw->setNeedMouseFocus(false);
    tb->setTextAlign(MyGUI::Align::Center);
    tb->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    tb->setCaption(MyGUI::UString(text));
    const MyGUI::IntSize ts = tb->getTextSize();
    if (ts.width <= 0 || ts.height <= 0) { gui->destroyWidget(tip); return 0; }
    /* the line's own skin draws a frame and keeps its text inside margins (its text region is smaller than the box): the box is
       the text plus those margins, or the frame eats the text and the note shows as a thin unreadable strip */
    const MyGUI::IntCoord tr = tb->getTextRegion();
    const int mw = (tr.width > 0 && tr.width <= tw->getWidth()) ? tw->getWidth() - tr.width : 0;
    const int mh = (tr.height > 0 && tr.height <= tw->getHeight()) ? tw->getHeight() - tr.height : 0;
    /* the panel's skin frame, if it has a client area: the panel is the line's box + inset + that frame, nothing more */
    MyGUI::Widget* client = tip->getClientWidget();
    const int fw = (client != 0) ? tip->getWidth() - client->getWidth() : 0;
    const int fh = (client != 0) ? tip->getHeight() - client->getHeight() : 0;
    tip->setSize(MyGUI::IntSize(ts.width + mw + 2 * kHoverTipPadX + fw, ts.height + mh + 2 * kHoverTipPadY + fh));
    tw->setCoord(MyGUI::IntCoord(kHoverTipPadX, kHoverTipPadY, ts.width + mw, ts.height + mh));
    return tip;
}
/* A hover note under `parent` (on its own layer node, so it draws over the parent's other widgets' text): the thin panel
   named `name`, filled by UiHoverTipFill. Null, with nothing left behind, when any step fails. */
static MyGUI::Widget* UiHoverTipBuild(MyGUI::Gui* gui, MyGUI::Widget* parent, const char* name, const char* textName, const char* text)
{
    const UiNames& n = NM();
    const int W = parent->getWidth() > 200 ? parent->getWidth() : 200;   /* wide enough that the line is never clipped while measured */
    MyGUI::Widget* tip = MkOver(parent, n.typeWidget, std::string("Kenshi_FloatingPanelThinSkin"), 0, 0, W, 60, std::string(name));
    if (tip == 0) return 0;
    return UiHoverTipFill(gui, tip, W, textName, text);
}
/* Puts a hover note just below-right of the pointer `m`, kept inside the widget it is drawn in (above the pointer when there
   is no room below it). */
static void UiHoverTipPlace(MyGUI::Widget* tip, const MyGUI::IntPoint& m)
{
    MyGUI::Widget* parent = tip->getParent();
    if (parent == 0) return;
    const MyGUI::IntCoord pc = parent->getAbsoluteCoord();
    int x = m.left - pc.left + kHoverTipDx;
    int y = m.top - pc.top + kHoverTipDy;
    if (x + tip->getWidth() > parent->getWidth()) x = parent->getWidth() - tip->getWidth();
    if (y + tip->getHeight() > parent->getHeight()) y = m.top - pc.top - tip->getHeight() - 4;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (tip->getLeft() != x || tip->getTop() != y) tip->setPosition(MyGUI::IntPoint(x, y));
}
/* ui98 TEST LEVER (T516, F010: the game does not see the harness's SetCursorPos, so the note could never be hovered
   up for a screenshot). With KENSHI_COOP_TEST_SHOW_REFUSAL_NOTE=1 the note is placed as if the pointer sat at the
   button's centre and it stays up while the button is on screen. Without it this is exactly UiPointerOver. */
static bool UiRefusedPointer(MyGUI::Widget* btn, MyGUI::IntPoint* at)
{
    if (g_refuseTipForced == 0) return UiPointerOver(btn, at);
    if (btn->getParent() == 0 || !btn->getInheritedVisible()) return false;
    const MyGUI::IntCoord c = btn->getAbsoluteCoord();
    *at = MyGUI::IntPoint(c.left + c.width / 2, c.top + c.height / 2);
    return true;
}
/* Every refusal-pump tick (UiTitleTickInner, UiMultiplayerOff only): up while hovered, down otherwise. */
static void UiRefusedTipTick(MyGUI::Gui* gui, MyGUI::Widget* btn)
{
    MyGUI::IntPoint m;
    if (btn == 0 || g_refuseTipFails >= 3 || !UiRefusedPointer(btn, &m)) { UiRefusedTipDrop(gui); return; }
    MyGUI::Widget* parent = btn->getParent();
    MyGUI::Widget* tip = (g_refuseTipUp != 0) ? gui->findWidgetT(std::string(kRefuseTipName), false) : 0;
    int built = 0;
    if (tip == 0)
    {
        g_refuseTipUp = 0;
        tip = UiHoverTipBuild(gui, parent, kRefuseTipName, kRefuseTipTextName, UiRefuseTipText());
        if (tip == 0)
        {
            if (++g_refuseTipFails == 3)
                ErrorLog("[UI] ui98: the refusal hover note could not be built 3 times in a row - given up for this run;"
                         " the greyed MULTIPLAYER button stays.");
            return;
        }
        g_refuseTipFails = 0;
        g_refuseTipUp = 1;
        built = 1;
        ::InterlockedIncrement64(&g_uiRefuseTipShows);
    }
    UiHoverTipPlace(tip, m);
    if (built != 0)
    {
        UiRectForget(g_rectRefuseTip);
        UiLogRect("refusednote", tip, g_rectRefuseTip);   /* harness screenshots: where it went up, once per showing */
        if (!g_refuseTipLogged)
        {
            g_refuseTipLogged = true;
            DebugLog(std::string("[UI] the refusal hover note is showing beside the greyed MULTIPLAYER button: '") + UiRefuseTipText() + "'");
        }
    }
}

/* GAME OPTIONS' HOVER NOTES. What every row means (T-1198: the approved page, version 2) is shown only while the mouse is
   over the row's label or its control (its arrows, its value, its tick box or the fee box): coopui::OptHoverText - for some
   rows the note of the value now set; none on a greyed fee row.
   The refused button's mechanism and look: the pointer is polled every title tick (a greyed row's widgets are disabled, and
   MyGUI sends a disabled widget no mouse or tooltip event), and the note is the same thin panel with one or two measured lines,
   below-right of the pointer and kept inside the panel. A child of the MULTIPLAYER panel window, so it goes with the panel;
   down whenever the panel, the screen or the tab is not the row's, or the pointer is elsewhere; rebuilt when its text
   changes under the pointer (a fee typed while the box is hovered). */
static const char* const kOptTipName     = "SWOptHoverTip";
static const char* const kOptTipTextName = "SWOptHoverTipText";
static int  g_optTipUp    = 0;          /* 1 while the note is (believed) on screen - it is looked up only then */
static int  g_optTipFails = 0;          /* builds failed in a row; at 3 it is given up for the run */
static std::string g_optTipText;        /* the text the note on screen was built with ("" while none is) */
static volatile LONG64 g_uiOptTipShows = 0;   /* times a note was put up - the ui[] readout's optNotes= */
static int  g_optTipForced = -1;        /* TEST LEVER (KENSHI_SW_TEST_OPT_NOTE=<row key>, e.g. resurrectgrowth or gp.nnm): that row's note stays up while its tab is open, placed for a pointer at its label's centre */
#ifdef SW_DEV_BUILD
static bool g_optTipForcedRead = false;
#endif
static bool g_optTipForcedOrder = false;   /* T-1375 TEST LEVER (KENSHI_SW_TEST_OPT_NOTE=modsorder): the MODS tab's PUT MY MODS IN THE WORLD'S ORDER note stays up while the button is on screen, placed for a pointer at its centre */
static int  g_rectOptTip[4] = { -1, -1, -1, -1 };

static void UiOptTipDrop(MyGUI::Gui* gui)
{
    if (g_optTipUp == 0) return;
    g_optTipUp = 0;
    g_optTipText.clear();
    MyGUI::Widget* tip = gui->findWidgetT(std::string(kOptTipName), false);
    if (tip != 0) gui->destroyWidget(tip);
    UiRectForget(g_rectOptTip);
}
/* The option (an OptDefs index) on the open tab whose label or control the pointer is over, among the rows with a hover
   note, or -1; `at` = where the pointer is. Every part of a row shares its label's height band, so only a row the pointer
   is level with has its controls looked up. */
static int UiOptHovered(MyGUI::Gui* gui, MyGUI::IntPoint* at)
{
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im == 0) return -1;
    const MyGUI::IntPoint mp = im->getMousePosition();
    const UiNames& n = NM();
    for (int r = 0; r < coopui::kOptRowsShown; ++r)
    {
        const int i = coopui::OptIndexShown((int)g_optTab, r, g_optVal);   /* T-1392 */
        if (i < 0) break;
        if (!coopui::OptHasHoverNote(i)) continue;
        MyGUI::Widget* lw = UiFind(gui, n.optLabel[r]);
        if (lw == 0 || !lw->getInheritedVisible()) continue;
        if (i == g_optTipForced)
        {
            const MyGUI::IntCoord c = lw->getAbsoluteCoord();
            *at = MyGUI::IntPoint(c.left + c.width / 2, c.top + c.height / 2);
            return i;
        }
        const MyGUI::IntCoord lc = lw->getAbsoluteCoord();
        if (mp.top < lc.top || mp.top >= lc.top + lc.height) continue;
        if (UiPointerOver(lw, at)) return i;
        if (coopui::OptDefs()[i].kind == coopui::kOptKindAmount)
        {
            MyGUI::Widget* w = UiFind(gui, n.optFeeEdit);
            if (w != 0 && UiPointerOver(w, at)) return i;
            continue;
        }
        const std::string* const parts[] = { &n.optDec[r], &n.optVal[r], &n.optInc[r], &n.optTick[r] };   /* a hidden one is never over */
        for (size_t k = 0; k < sizeof(parts) / sizeof(parts[0]); ++k)
        {
            MyGUI::Widget* w = UiFind(gui, *parts[k]);
            if (w != 0 && UiPointerOver(w, at)) return i;
        }
    }
    return -1;
}
/* Every title tick (UiTitleTickInner), `panel` the MULTIPLAYER panel or 0: up while a noted row is hovered, down otherwise. */
static void UiOptTipTick(MyGUI::Gui* gui, MyGUI::Widget* panel)
{
#ifdef SW_DEV_BUILD
    if (!g_optTipForcedRead)
    {
        /* TEST LEVER, the TEST build only: read once per run, never stored anywhere; unset or an unknown key leaves the hover-only notes */
        g_optTipForcedRead = true;
        char lv[40] = { 0 };
        const DWORD ln = ::GetEnvironmentVariableA("KENSHI_SW_TEST_OPT_NOTE", lv, (DWORD)sizeof(lv));
        if (ln > 0 && ln < (DWORD)sizeof(lv))
        {
            const int fi = coopui::OptIndexOfKey(lv);
            if (std::strcmp(lv, "modsorder") == 0)
            {
                g_optTipForcedOrder = true;
                DebugLog("[UI] TEST LEVER: the MODS tab's PUT MY MODS IN THE WORLD'S ORDER hover note is forced visible while the button is on screen (KENSHI_SW_TEST_OPT_NOTE=modsorder)");
            }
            else if (fi >= 0 && coopui::OptHasHoverNote(fi))
            {
                g_optTipForced = fi;
                DebugLog(std::string("[UI] TEST LEVER: the GAME OPTIONS hover note of ") + lv + " is forced visible while its tab is open (KENSHI_SW_TEST_OPT_NOTE)");
            }
        }
    }
#endif
    MyGUI::IntPoint m;
    const int i = (panel != 0 && g_panelScreen == 6 && g_optTipFails < 3) ? UiOptHovered(gui, &m) : -1;
    bool useHover = false;   /* T-247: USE MY MODS FOR THIS WORLD's own note (the approved page, version 2 section 1), greyed or lit */
    bool orderHover = false;   /* T-1375: PUT MY MODS IN THE WORLD'S ORDER's own note (version 3 section 1) */
    if (i < 0 && panel != 0 && g_panelScreen == 6 && g_optTipFails < 3 && (int)g_optTab == coopui::kOptTabMods && g_optModsAsking == 0)
    {
        MyGUI::Widget* ub = UiFind(gui, std::string(kOptModsUseName));
        useHover = ub != 0 && ub->getInheritedVisible() && UiPointerOver(ub, &m);
        MyGUI::Widget* ob = useHover ? 0 : UiFind(gui, std::string(kOptModsOrderName));
        if (ob != 0 && ob->getInheritedVisible() && g_optTipForcedOrder)
        {   /* T-1375 TEST LEVER: as if the pointer sat at the button's centre */
            const MyGUI::IntCoord c = ob->getAbsoluteCoord();
            m = MyGUI::IntPoint(c.left + c.width / 2, c.top + c.height / 2);
            orderHover = true;
        }
        else orderHover = ob != 0 && ob->getInheritedVisible() && UiPointerOver(ob, &m);
    }
    const std::string text = i >= 0 ? coopui::OptHoverText(i, g_optVal) : useHover ? std::string(coopmods::kModsUseHover)
                           : orderHover ? std::string(coopmods::kModsOrderHover) : std::string();
    if (text.empty()) { UiOptTipDrop(gui); return; }
    MyGUI::Widget* tip = (g_optTipUp != 0) ? gui->findWidgetT(std::string(kOptTipName), false) : 0;
    if (tip != 0 && text != g_optTipText) { gui->destroyWidget(tip); tip = 0; }
    int built = 0;
    if (tip == 0)
    {
        g_optTipUp = 0;
        g_optTipText.clear();
        tip = UiHoverTipBuild(gui, panel, kOptTipName, kOptTipTextName, text.c_str());
        if (tip == 0)
        {
            if (++g_optTipFails == 3)
                ErrorLog("[UI] the GAME OPTIONS hover note could not be built 3 times in a row - given up for this run;"
                         " the rows stay, without their notes.");
            return;
        }
        g_optTipFails = 0;
        g_optTipUp = 1;
        g_optTipText = text;
        built = 1;
        ::InterlockedIncrement64(&g_uiOptTipShows);
    }
    UiHoverTipPlace(tip, m);
    if (built != 0)
    {
        UiRectForget(g_rectOptTip);
        /* harness screenshots: where it went up, once per showing - "nestsnote" for NESTS AND CAMPS, "feenote" for the fee rows,
           "optnote" for every other row */
        const std::string key = i >= 0 ? std::string(coopui::OptDefs()[i].key) : std::string(orderHover ? "modsorder" : "modsuse");
        UiLogRect(key == "gp.nnm" ? "nestsnote" : (key == swfee::kKeyAmount || key == swfee::kKeyGrowth) ? "feenote" : key == "modsorder" ? "modsordernote" : "optnote", tip, g_rectOptTip);
    }
}

/* T-1383 (the approved page, version 3): THE HOVER NOTES of RESET WORLD?'s keep-dead / keep-relations tick boxes and of the import
   picker's two creator tick boxes - GAME OPTIONS' mechanism and look: polled every title tick, up while the pointer is over the tick
   box or its label, down otherwise; a child of the MULTIPLAYER panel window. */
static const char* const kDlgTipName     = "SWDlgHoverTip";
static const char* const kDlgTipTextName = "SWDlgHoverTipText";
static int  g_dlgTipUp = 0, g_dlgTipFails = 0;
static std::string g_dlgTipText;
static void UiDlgTipDrop(MyGUI::Gui* gui)
{
    if (g_dlgTipUp == 0) return;
    g_dlgTipUp = 0;
    g_dlgTipText.clear();
    MyGUI::Widget* tip = gui->findWidgetT(std::string(kDlgTipName), false);
    if (tip != 0) gui->destroyWidget(tip);
}
static const char* UiDlgHovered(MyGUI::Gui* gui, MyGUI::IntPoint* at)
{
    const UiNames& n = NM();
    const std::string* parts[4] = { 0, 0, 0, 0 };
    const char* texts[2] = { 0, 0 };
    if (g_panelScreen == 4 && g_worldDlg == coopui::kWorldDlgReset)
    { parts[0] = &n.resetDeadTick; parts[1] = &n.resetDeadLabel; parts[2] = &n.resetRelTick; parts[3] = &n.resetRelLabel; texts[0] = coopui::kResetHoverDead; texts[1] = coopui::kResetHoverRel; }
    else if (g_panelScreen == 7 && g_profDlg == coopui::kProfDlgImport && ImpCreatorShown())
    { parts[0] = &n.impDeadTick; parts[1] = &n.impDeadLabel; parts[2] = &n.impRelTick; parts[3] = &n.impRelLabel; texts[0] = spimport::kHoverDead; texts[1] = spimport::kHoverRelations; }
    else return 0;
    for (int k = 0; k < 4; ++k)
    {
        MyGUI::Widget* w = UiFind(gui, *parts[k]);
        if (w != 0 && UiPointerOver(w, at)) return texts[k / 2];
    }
    return 0;
}
static void UiDlgTipTick(MyGUI::Gui* gui, MyGUI::Widget* panel)
{
    MyGUI::IntPoint m;
    const char* text = (panel != 0 && g_dlgTipFails < 3) ? UiDlgHovered(gui, &m) : 0;
    if (text == 0) { UiDlgTipDrop(gui); return; }
    MyGUI::Widget* tip = (g_dlgTipUp != 0) ? gui->findWidgetT(std::string(kDlgTipName), false) : 0;
    if (tip != 0 && g_dlgTipText != text) { gui->destroyWidget(tip); tip = 0; }
    if (tip == 0)
    {
        g_dlgTipUp = 0;
        tip = UiHoverTipBuild(gui, panel, kDlgTipName, kDlgTipTextName, text);
        if (tip == 0)
        {
            if (++g_dlgTipFails == 3) ErrorLog("[UI] the tick boxes' hover note could not be built 3 times in a row - given up for this run");
            return;
        }
        g_dlgTipFails = 0; g_dlgTipUp = 1; g_dlgTipText = text;
        DebugLog(std::string("[UI] hover note up: '") + text + "'");
    }
    UiHoverTipPlace(tip, m);
}

/* RESET POPULATION IN A MULTIPLAYER WORLD - THE LOOK. The refusal itself is store.cpp's hook on ZoneManager's reset; this greys
   the Level Editor's Reset Population button while the editor shows in a multiplayer world and puts its reason up as a hover
   note, the same note as GAME OPTIONS' and the refused title button's: a disabled widget gets no MyGUI mouse or tooltip event,
   so the pointer is polled each in-world frame while the button is known. The note is a root widget on the Info layer (Popup
   when Info is unknown), because the editor's strip is too short to hold it. In single player nothing is looked up or changed,
   except lighting the button again where the mod greyed it in an earlier multiplayer world (the panel outlives a world).
   The button is looked up when the panel shows and forgotten when it hides or the world goes. MAIN THREAD. */
static const char* const kEdTipName     = "SWEditorResetTip";
static const char* const kEdTipTextName = "SWEditorResetTipText";
static MyGUI::Widget* g_edBtn = 0;      /* the button while the editor shows (found at the show); 0 when hidden, unfound or the world went */
static bool g_edGreyedByMod = false;    /* the mod disabled it - single player lights it again only then */
static bool g_edDead = false;           /* a memory fault or a throw: no more looks this run (the refusal itself stays) */
static int  g_edTipUp = 0;              /* 1 while the note is (believed) on screen - it is looked up only then */
static int  g_edTipFails = 0;           /* builds failed in a row; at 3 it is given up for the run */
static long long g_edCount[5] = { 0, 0, 0, 0, 0 };   /* greyed, lit again, not found, notes shown, faults */

static MyGUI::Widget* UiEditorFindButton(MyGUI::Widget* w, int depth)
{
    if (w == 0 || depth > 12) return 0;
    if (coopprof::EditorResetButtonName(w->getName())) return w;
    const size_t n = w->getChildCount();
    for (size_t i = 0; i < n; ++i)
    {
        MyGUI::Widget* hit = UiEditorFindButton(w->getChildAt(i), depth + 1);
        if (hit != 0) return hit;
    }
    return 0;
}
static void UiEditorTipDrop(MyGUI::Gui* gui)
{
    if (g_edTipUp == 0) return;
    g_edTipUp = 0;
    MyGUI::Widget* tip = gui->findWidgetT(std::string(kEdTipName), false);
    if (tip != 0) gui->destroyWidget(tip);
}
/* The note as a root widget on the Info layer (Popup when Info is unknown), filled by UiHoverTipFill. */
static MyGUI::Widget* UiEditorTipBuild(MyGUI::Gui* gui, int vw)
{
    static const char* const kLayers[2] = { "Info", "Popup" };
    const UiNames& n = NM();
    const int W = vw > 200 ? vw : 200;   /* wide enough that the line is never clipped while measured */
    for (int k = 0; k < 2; ++k)
    {
        MyGUI::Widget* tip = gui->createWidgetT(n.typeWidget, std::string("Kenshi_FloatingPanelThinSkin"), MyGUI::IntCoord(0, 0, W, 60),
                                                MyGUI::Align::Default, std::string(kLayers[k]), std::string(kEdTipName));
        if (tip == 0) return 0;
        if (tip->getLayer() != 0) return UiHoverTipFill(gui, tip, W, kEdTipTextName, coopprof::kEditorResetRefusedText);
        gui->destroyWidget(tip);
    }
    return 0;
}
/* The button's state from coopprof::EditorResetButtonDecide; `shown` 1 logs a greying at the panel's show. */
static void UiEditorApply(int shown)
{
    if (g_edBtn == 0) return;
    const bool mp = coop::HandSaveBlocked();
    const int d = coopprof::EditorResetButtonDecide(mp, g_edGreyedByMod, g_edBtn->getEnabled());
    if (d == coopprof::kEditorBtnGrey)
    {
        g_edBtn->setEnabled(false);
        g_edGreyedByMod = true;
        ++g_edCount[0];
        if (shown != 0) DebugLog("[EDITOR] Reset Population greyed: multiplayer world (greyed=" + coopui::PanelNum(g_edCount[0]) + ")");
    }
    else if (d == coopprof::kEditorBtnLight)
    {
        g_edBtn->setEnabled(true);
        g_edGreyedByMod = false;
        ++g_edCount[1];
        DebugLog("[EDITOR] Reset Population lit again: single player (lit=" + coopui::PanelNum(g_edCount[1]) + ")");
    }
}
static void UiEditorShownBody(int shown)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return;
    g_edBtn = 0;
    if (shown == 0 || (!coop::HandSaveBlocked() && !g_edGreyedByMod)) { UiEditorTipDrop(gui); return; }
    MyGUI::EnumeratorWidgetPtr roots = gui->getEnumerator();
    while (g_edBtn == 0 && roots.next()) g_edBtn = UiEditorFindButton(roots.current(), 0);
    if (g_edBtn == 0)
    {
        ++g_edCount[2];
        ErrorLog("[EDITOR] the Level Editor shows but its Reset Population button was not found (notFound=" + coopui::PanelNum(g_edCount[2])
                 + ") - the button is not greyed; pressing it is still refused in a multiplayer world");
        return;
    }
    UiEditorApply(1);
}
static void UiEditorTickBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return;
    if (g_edBtn != 0) UiEditorApply(0);
    MyGUI::IntPoint m;
    if (g_edBtn == 0 || g_edTipFails >= 3 || g_edBtn->getEnabled() || !coop::HandSaveBlocked() || !UiPointerOver(g_edBtn, &m))
    {
        UiEditorTipDrop(gui);
        return;
    }
    int vw = 1280, vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
    MyGUI::Widget* tip = (g_edTipUp != 0) ? gui->findWidgetT(std::string(kEdTipName), false) : 0;
    if (tip == 0)
    {
        g_edTipUp = 0;
        tip = UiEditorTipBuild(gui, vw);
        if (tip == 0)
        {
            if (++g_edTipFails == 3)
                ErrorLog("[EDITOR] the Reset Population hover note could not be built 3 times in a row - given up for this run;"
                         " the button stays greyed.");
            return;
        }
        g_edTipFails = 0;
        g_edTipUp = 1;
        ++g_edCount[3];
    }
    /* below-right of the pointer, kept on screen (above the pointer when there is no room below it) */
    int x = m.left + kHoverTipDx, y = m.top + kHoverTipDy;
    if (x + tip->getWidth() > vw) x = vw - tip->getWidth();
    if (y + tip->getHeight() > vh) y = m.top - tip->getHeight() - 4;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (tip->getLeft() != x || tip->getTop() != y) tip->setPosition(MyGUI::IntPoint(x, y));
}
static void UiEditorForgetBody()
{
    g_edBtn = 0;
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui != 0) UiEditorTipDrop(gui);
}
static void UiEditorShownCatching(int shown) { try { UiEditorShownBody(shown); } catch (...) { g_edBtn = 0; g_edDead = true; ++g_edCount[4]; } }
static void UiEditorTickCatching() { try { UiEditorTickBody(); } catch (...) { g_edBtn = 0; g_edDead = true; ++g_edCount[4]; } }
static void UiEditorForgetCatching() { try { UiEditorForgetBody(); } catch (...) { g_edDead = true; ++g_edCount[4]; } }
void UiEditorPanelShown(int shown)
{
    if (g_edDead) return;
    __try { UiEditorShownCatching(shown); } __except (EXCEPTION_EXECUTE_HANDLER) { g_edBtn = 0; g_edDead = true; ++g_edCount[4]; }
}
void UiEditorResetTick()
{
    if (g_edDead || (g_edBtn == 0 && g_edTipUp == 0)) return;
    __try { UiEditorTickCatching(); } __except (EXCEPTION_EXECUTE_HANDLER) { g_edBtn = 0; g_edDead = true; ++g_edCount[4]; }
}
void UiEditorForgetWorld()
{
    UiEditorToolForget();   /* T-1462: the mod's Level Editor window goes with the world */
    if (g_edDead) { g_edBtn = 0; return; }
    __try { UiEditorForgetCatching(); } __except (EXCEPTION_EXECUTE_HANDLER) { g_edBtn = 0; g_edDead = true; ++g_edCount[4]; }
}
long long UiEditorResetCount(int k) { return (k >= 0 && k < 5) ? g_edCount[k] : 0; }

static void UiCreateButton(MyGUI::Widget* parent, MyGUI::Widget* exitBtn)
{
    // RIGHT AFTER NEW GAME: the column reads CONTINUE, NEW GAME, MULTIPLAYER, LOAD GAME, IMPORT GAME, OPTIONS,
    // CREDITS, EXIT (UiColumnDecide picks the rows, UiApplyColumn puts them there).
    // ON THE MOD'S ART (owner 464 a): the whole column is placed by swtitle::MenuColumnPlan - its first shown
    // button 2% of the height under the painted title, the last one ending no lower than 97% of the height, left
    // and width unchanged - so no button covers the lettering at any window shape.
    // ON THE GAME'S ART: ours takes the row LOAD GAME used to occupy (NEW GAME's top + one row pitch), and LOAD
    // GAME .. EXIT each move one row down (UiApplyOrder).  EXIT lands on y 0.916667..0.980556 real, so against
    // EVERY widget in data/gui/layout/Kenshi_MainMenu.layout the column overlaps nothing:
    //   the column         x 0.2604..0.4167, y 0.138889..0.980556
    //   CreditsPanel       x 0.5203..0.8844                   - no x overlap
    //   VersionText        x 0.6047..0.9984                   - no x overlap
    //   the ImageBox       0 0 1 1                            - our PARENT, not a sibling
    //
    // THE FALLBACK: if any of the six buttons is not found (or not a child of this parent), or the game's longer
    // column would run off the parent's bottom, ours goes ONE ROW BELOW EXIT and nothing of the game's is moved;
    // buttonOrderFallback counts it and one line says which.  Below that, left of the column, else not created
    // and noRoomTicks.
    //
    // P8a (review-p7z M-2) - WHY NOT TO THE RIGHT: P7z put us to the RIGHT of EXIT, which sat ON TOP of the
    // hidden CreditsPanel (x 0.520312..0.884374) once CREDITS was pressed, drawn over its text and keeping its
    // own mouse pick there.  A UI affordance that behaves differently from what the screen shows is a defect
    // in this project.  The row position is taken from the game's live buttons at run time (see below).
    //
    // DERIVED FROM THE LIVE WIDGETS, never from the layout file: left/width from the EXIT button; on the game's
    // rows the height from EXIT, the row from NEW GAME's live top and the row pitch from the live gap CONTINUE ->
    // NEW GAME (UiLivePitch); on the mod's art the plan's row and height.  A fallback first PUTS BACK a column
    // that is already moved (a rebuild of an unwired button over an ordered column), and only then reads EXIT -
    // "below EXIT" means below EXIT's own row.
    const int parentH = parent->getHeight();
    MyGUI::Widget* col[6] = { 0, 0, 0, 0, 0, 0 };
    MyGUI::Widget* cont = 0;
    UiColumnLay lay;
    std::string why;
    const int ordered = UiColumnDecide(parent, 0, col, &cont, &lay, why);
    const int rowPitch = lay.pitch;
    if (ordered == 0) UiPutBack(parent);
    const MyGUI::IntCoord e = exitBtn->getCoord();
    MyGUI::IntCoord mine(e.left, e.top + rowPitch, e.width, e.height);
    if (ordered != 0 && lay.art != 0)
    {
        const int above = UiColumnShown(parent, 0, cont) + UiColumnShown(parent, 1, col[0]);   /* CONTINUE and NEW GAME, when shown */
        mine = MyGUI::IntCoord(e.left, lay.top + above * lay.pitch, e.width, lay.height);
    }
    else if (ordered != 0)
    {
        mine = MyGUI::IntCoord(e.left, col[0]->getTop() + rowPitch, e.width, e.height);
    }
    else
    {
        UiOrderFallback(why);
        if (rowPitch <= 0 || mine.top + mine.height > parentH)
        {
            // No room below - a parent shorter than the layout implies.  LEFT of the column, which no widget in the
            // layout occupies either; and if THAT does not fit, do not create it at all and say so with a number.
            const int gap = (e.width / 8) + 1;
            mine = MyGUI::IntCoord(e.left - e.width - gap, e.top, e.width, e.height);
            if (mine.left < 0) { ::InterlockedIncrement64(&g_uiNoRoom); return; }
        }
    }

    MyGUI::Button* b = parent->createWidget<MyGUI::Button>(kSkin, mine, MyGUI::Align::Default, kOurName);
    if (b == 0) { ::InterlockedIncrement64(&g_uiCreateNull); return; }

    /* The game's buttons move now, before either caption branch - the refusal caption sits in the same row.
       A throw in here leaves the wired flag down, the next tick rebuilds ours, and the move (idempotent by
       construction) touches only what is still out of place. */
    g_uiOrderMode = 2;
    if (ordered != 0)
    {
        UiRememberOriginals(parent, cont, col);
        UiApplyColumn(parent, b, cont, col, lay, kUiBookMoved);
        g_uiPutPitch = rowPitch;
        g_uiOrderMode = 1;
        UiOrderNowOrdered();
    }
    g_uiOrderParentW = parent->getWidth();
    g_uiOrderParentH = parentH;
    g_uiOrderCheckMs = ::GetTickCount();
    g_uiOrderSettleSinceMs = 0;

    /* P8h - THE REFUSAL IS VISIBLE ON SCREEN, not only in a log file nobody opens. When the address gate said
       this executable is not the one every RVA was read from, the button that would start a session says so
       instead, and it does not accept clicks: an affordance that does nothing when pressed is a defect in this
       project, so the handler is not attached at all rather than attached and silently ignoring the press. */
    if (UiMultiplayerOff())
    {
        /* ui98 (owner decision 98 = A): it reads MULTIPLAYER, as the enabled button and the game's own title buttons do, and
           is greyed by the skin's own "disabled" state (Kenshi_Button1Skin, data/gui/skins/kenshi_skins.xml: the same plate,
           the caption drawn dark - Read) - no colour set by hand. Why it is greyed is the hover note (UiRefusedTipTick). */
        b->setCaption(kCaption);
        b->setFontName(kFont);
        b->setEnabled(false);
        const LONG64 made = ::InterlockedIncrement64(&g_uiCreated);
        ::InterlockedIncrement64(&g_uiRefused);
#ifdef SW_DEV_BUILD
        /* ui98 TEST LEVER, the TEST build only. Exactly "1" turns it on; unset or any
           other value leaves today's hover-only note. Read once per run, never stored anywhere. */
        if (!g_refuseTipForcedRead)
        {
            g_refuseTipForcedRead = true;
            char lv[4] = { 0, 0, 0, 0 };
            const DWORD ln = ::GetEnvironmentVariableA("KENSHI_COOP_TEST_SHOW_REFUSAL_NOTE", lv, (DWORD)sizeof(lv));
            if (ln == 1 && lv[0] == '1')
            {
                g_refuseTipForced = 1;
                DebugLog(std::string("[UI] TEST LEVER: the refusal note is forced visible (KENSHI_COOP_TEST_SHOW_REFUSAL_NOTE)"));
            }
        }
#endif
        /* P8h-b (review-p8h H-1) - THE REFUSAL BUTTON IS FINISHED, SO THE FLAG GOES UP ON THIS PATH TOO.
           It used to be raised only on the healthy path below, so UiTitleTickInner found a button with the
           flag down and did what that means everywhere else: destroyed it and built it again - on EVERY
           title tick, ~1 kHz, each one carrying the full widget-tree walk that finds EXIT.  Every rebuild is
           another chance for a MyGUI throw, and three of those latch g_uiDisabled and take the refusal
           caption off the screen entirely, which is the one thing a refused build must not lose.  The flag
           means "creation finished"; this button is unwired deliberately and is still finished. */
        ::InterlockedExchange(&g_uiBtnWired, 1);
        if (!g_uiFirstCreateLogged)
        {
            g_uiFirstCreateLogged = true;
            DebugLog(std::string("[UI] the MULTIPLAYER button is showing '") + kCaption
                     + "' and is DISABLED (greyed, not clickable; hovering it shows the note '" + UiRefuseTipText()
                     + "'): " + (coop::AddrOk() != 0 ? std::string("another mod erased a hook of this mod - see the [HOOK] line.")
                       : "the address gate refused this executable (" + std::string(coop::AddrRefusalCaption())
                         + "), so no part of this mod is installed. See the [ADDR] line at plugin start for the fingerprint and the reason."));
            /* ui98: the button's rectangle, in the same form as the healthy path's '[UI] created ... ours=' line, so the
               harness-side 'hover multiplayer' verb can find it on a refused build too. */
            std::stringstream rs;
            rs.imbue(std::locale::classic());
            rs << "[UI] created " << kOurName << " (refused build) parentSize=(" << parent->getWidth() << "," << parentH << ")"
               << " ours=(" << mine.left << "," << mine.top << "," << mine.width << "," << mine.height << ")";
            DebugLog(rs.str());
        }
        /* THE CHURN GUARD, and it is here because the fix above cannot be tested offline: the decision reads
           a live MyGUI widget tree, so nothing about it is a pure function and no test in coop_test.exe can
           reach it.  A RUN can.  A refused game creates this button ONCE; a second, third or fourth creation
           is the rebuild loop back again.  Logged once, with the count, and never again. */
        if (made > 3 && !g_uiRefuseChurnLogged && coop::AddrOk() == 0)
        {
            g_uiRefuseChurnLogged = true;
            std::stringstream cs;
            cs.imbue(std::locale::classic());
            cs << "[UI] REBUILD CHURN: the refusal caption has now been created " << (long long)made
               << " times and a refused game should create it once - the title tick is destroying and"
                  " rebuilding it. Read created= and refusedCaption= in the ui[] readout.";
            DebugLog(cs.str());
        }
        return;
    }

    b->setCaption(kCaption);
    b->setFontName(kFont);
    b->eventMouseButtonClick += MyGUI::newDelegate(OnMultiplayerClicked);
    ::InterlockedIncrement64(&g_uiCreated);
    /* P8i: EXISTS IMPLIES WIRED - this is the last step, after the attach, so a throw at the attach leaves
       the flag down and the next tick destroys the dead button instead of returning early on it. */
    ::InterlockedExchange(&g_uiBtnWired, 1);

    if (!g_uiFirstCreateLogged)
    {
        g_uiFirstCreateLogged = true;
        // The evidence line, and it prints its INPUTS: the anchor's full runtime name is what proves
        // the layout prefix is real, and both coords are what a screenshot is checked against.
        std::stringstream ss;
        ss.imbue(std::locale::classic());
        // P8a (review-p7z M-3): THE PARENT SLOT WAS EMPTY BY CONSTRUCTION.  The title art ImageBox is declared in
        // the layout with NO name attribute at all, and MyGUI's loader prefixes only non-empty names, so its
        // runtime name is the empty string: the line read "under parent  exit=(...)" and a reader could not tell
        // "this widget has no name" from "getName() came back wrong", which is half of what this build tests.
        // Its TYPE NAME, child count and pointer are all facts the layout cannot make empty.
        ss << "[UI] created " << kOurName << " beside " << exitBtn->getName()
           << " under parent type=" << parent->getTypeName()
           << " children=" << (long long)parent->getChildCount()
           << " ptr=" << (const void*)parent
           << " parentSize=(" << parent->getWidth() << "," << parentH << ")"
           << " rowPitch=" << rowPitch
           << " exit=(" << e.left << "," << e.top << "," << e.width << "," << e.height << ")"
           << " ours=(" << mine.left << "," << mine.top << "," << mine.width << "," << mine.height << ")"
           << " placement=" << (ordered != 0 ? "afterNewGame" : "belowExit")
           << " buttonsMoved=" << (long long)g_uiBtnsMoved
           << " threadId=" << (long long)::GetCurrentThreadId();
        DebugLog(ss.str());
    }
}

// noinline: this body owns C++ temporaries, and it must never be folded into the __try frame below.
static __declspec(noinline) void UiTitleTickInner()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) { ::InterlockedIncrement64(&g_uiNoGui); UiMenuForget("the title screen is gone"); UiBoxBlockForget(); return; }   /* ui5c: no GUI, no title - touch nothing; ui6: no box is live */
    const UiNames& n = NM();
    {   /* T-1584: the one-time update backup - its start line once, its end line (also a log line), and the HOST press it held goes on at once */
        int ubSide = 0; std::string ubLine;
        const int ub = StoreUpdateBackupPoll(&ubSide, &ubLine);
        UpdateBackupPanel(ub == 1 ? 1 : 0);
        if (ub != 0 && (ub == 2 || g_ubLineShown == 0))   /* the start line once, the end line: the host's on HOST GAME's status line, a joiner's on PROFILES' */
        {
            g_ubLineShown = ub == 1 ? 1 : 0;
            if (ubSide == upbackup::kSideJoiner) { g_ubSay = ubLine; ++g_panelStatusSeq; } else PanelSetStatus(ubLine);
        }
        if (!g_ubHostName.empty() && ::InterlockedCompareExchange(&g_panelWanted, 0, 0) == 0)
        { DebugLog("[UI] the panel was left - the HOST that waited for the backup is dropped"); g_ubHostName.clear(); }
        if (ub == 2 && !g_ubHostName.empty()) { const std::string hostName = g_ubHostName; g_ubHostName.clear(); PanelHostGo(hostName); }   /* owner 2075: HOST goes on the moment the backup ends */
    }

    /* P8i-b: the ESC gate's evidence line is printed HERE, on the title pump and inside the fault
       guard, and not in the hook - the engine may dispatch keys from a thread we have not identified,
       and a log call is not the way to find that out.  The drain is bounded so a counter that ran away
       could never turn this into the 1 kHz log the fix exists to prevent. */
    {
        int drain = 0;
        while (g_panelEngineLogged < (long long)g_panelEngineClosed && drain < 8)
        {
            ++g_panelEngineLogged;
            ++drain;
            if (g_panelEscLogged < (long long)g_panelEscClosed)
            {
                ++g_panelEscLogged;
                DebugLog("ui: esc closes panel");
            }
            else
            {
                DebugLog("ui: the title screen closed the panel with its own sub-panels");
            }
        }
    }

    /* ONE action per tick, taken off the click handlers' single slot.  Two clicks between two ticks lose
       the first, and actionsQueued != actionsRun is exactly that measurement - at ~1 kHz it should never
       happen, and if it does the number says so rather than the panel behaving oddly. */
    const LONG act = ::InterlockedExchange(&g_uiAction, (LONG)kActNone);

    MyGUI::Widget* btn = gui->findWidgetT(n.ourBtn, false);
    if (btn == 0)
    {
        if (::InterlockedCompareExchange(&g_uiBtnWired, 0, 0) != 0) ::InterlockedExchange(&g_uiBtnWired, 0);
        g_uiOrigHeld = 0;   /* our button is gone - a new title instance's buttons are not these originals */
        g_uiPutArt = 0;
        g_uiOrderLoggedMode = 1;   /* U3-c (re-check-u3b LOW): a new title starts in the expected mode, so its first ordered layout is not logged as a RESTORE and its first fallback is logged */
    }
    else if (::InterlockedCompareExchange(&g_uiBtnWired, 0, 0) == 0)
    {
        /* review-p8a M-5 / F670: drawn, pickable, and with no click handler.  Under P8i it is also the
           only way to open the panel.  Destroy it and build it again below. */
        ::InterlockedIncrement64(&g_uiBtnUnwired);
        gui->destroyWidget(btn);
        btn = 0;
    }

    if (UiMultiplayerOff()) UiRefusedTipTick(gui, btn);   /* ui98: the refused button's hover note - up while hovered, down otherwise */

    /* U2: the notebook's exit code is the NEGATIVE proof of design 2.2, and it is one Win32 call over a
       handle we own.  It runs before the action so a button pressed on this frame reads a fresh answer. */
    PanelPollNotebook();

    /* The panel is only looked for when there could be one - "closed and never built" is the common case
       and costs exactly the one lookup P7z already did. */
    MyGUI::Widget* panel = 0;
    if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) != 0
     || ::InterlockedCompareExchange(&g_panelBuiltOk, 0, 0) != 0)
    {
        panel = gui->findWidgetT(n.panel, false);
        /* ui5c fold (F2) - THE FLAG FOLLOWS THE WIDGET.  A title screen destroyed with the panel on it (a game load
           while it is open) takes CoopPanel with it and PanelDestroy never runs, so g_panelBuiltOk stayed 1: the next
           title hid its column for a panel that was not there, and UiCloseFromEngine answered "closed" for it and
           swallowed ESC.  No panel widget with the flag up means no panel Window is up - the ESC gate's contract - so
           the flag comes down here, before anything below reads it or builds. */
        if (panel == 0 && ::InterlockedCompareExchange(&g_panelBuiltOk, 0, 0) != 0)
        {
            ::InterlockedExchange(&g_panelBuiltOk, 0);
            g_panelMismatchSinceMs = 0;   /* as PanelDestroy: the next panel starts its own settle clock */
            DebugLog("[UI] the MULTIPLAYER panel's widget is gone (its title screen was destroyed under it) - marked not built");
        }
    }
    /* RESET WORLD: the reset's world server asked whether it has ended; its status line and the world list read again are pushed at once */
    if (PanelPollReset() != 0 && panel != 0) PanelPush(gui);
    if (PanelSavesPoll() != 0 && panel != 0) PanelPush(gui);   /* SAVES OF <WORLD>: a listing has ended */

    /* Same rule for the notice: looked for only when there could be one, and it can outlive the panel by
       design - it exists precisely for the frames on which there is no panel.  Only the LOOKUP happens
       here; whether it stays is decided below, AFTER the action has run, because the action is what
       takes it down (opening the panel is the player asking again) and deciding from a value read before
       the action would leave a withdrawn notice on screen for one more frame. */
    MyGUI::Widget* notice = 0;
    if (::InterlockedCompareExchange(&g_noticeWanted, 0, 0) != 0 || g_noticeShown >= 0)
        notice = gui->findWidgetT(n.notice, false);
    MyGUI::Widget* idbox = 0;   /* PP3d: looked for only when there could be one */
    if (::InterlockedCompareExchange(&g_idBoxWanted, 0, 0) != 0 || g_idBoxShownKind != 0)
        idbox = gui->findWidgetT(kIdBoxName, false);

    if (panel != 0) PanelMirror(gui, act != (LONG)kActNone ? 1 : 0);
    if (act != (LONG)kActNone)
    {
        ::InterlockedIncrement64(&g_uiActionsRun);
        PanelApply(gui, (int)act, panel != 0 ? 1 : 0);
    }
    ModsTitleAskTick(gui, panel);   /* the mods question over HOST GAME: its answer makes the HOST press go on */
    if (panel != 0 && g_profPushWanted != 0) { g_profPushWanted = 0; PanelPush(gui); }   /* prof3: a PROFILES answer came in (UiProfilesPoll) */
    UiOptTipTick(gui, panel);   /* GAME OPTIONS' hover notes: up while a noted row is hovered, down otherwise */
    UiDlgTipTick(gui, panel);   /* T-1383: the new tick boxes' hover notes */

    const LONG wanted = ::InterlockedCompareExchange(&g_panelWanted, 0, 0);
    if (panel != 0 && (wanted == 0 || ::InterlockedCompareExchange(&g_panelBuiltOk, 0, 0) == 0))
    {
        g_fJoinPw.clear();   /* T-290: PASSWORD REQUIRED's text goes with the panel (X, Escape, MULTIPLAYER, a box) */
        PanelDestroy(gui, panel);
        panel = 0;
    }
    if (panel != 0) UiLogRect("coop-panel", panel, g_rectPanel); else UiRectForget(g_rectPanel);   /* ui2: harness screenshots (the panel is found the tick after it is built) */

    /* ui6 (decision 42): an ESC the engine's key handler answered for the live box (UiBoxEscFromEngine) is that box's button,
       pressed here on the title pump before the destroys below read their flags: the identity box's first button (CANCEL on
       MULTIPLAYER DATA DAMAGED, OK on CAN'T START MULTIPLAYER), the error box's OK. */
    {
        const LONG esc = ::InterlockedExchange(&g_boxEscPending, 0);
        if (esc == 2 && ::InterlockedCompareExchange(&g_idBoxWanted, 0, 0) != 0)
        {
            ::InterlockedExchange(&g_idBoxButton, (LONG)coopdata::kIdBoxDismiss);
            DebugLog("[UI] ui6: ESC answered the identity box (its CANCEL / OK) - it did not reach Kenshi's quit");
        }
        else if (esc == 1 && ::InterlockedCompareExchange(&g_noticeWanted, 0, 0) != 0)
        {
            UiClearNotice();
            DebugLog("[UI] ui6: ESC answered the error box (its OK) - it did not reach Kenshi's quit");
        }
    }
    /* U2: the notice's own destroy, taken AFTER the action, from a fresh read - the same place and the
       same reason the panel's destroy is taken here. */
    const LONG noticeWanted = ::InterlockedCompareExchange(&g_noticeWanted, 0, 0);
    if (notice != 0 && (noticeWanted == 0 || g_noticeShown != g_noticeSeq))
    {
        NoticeDestroy(gui, notice);
        notice = 0;
    }
    if (notice != 0) UiLogRect("errorbox", notice, g_rectNotice);   /* ui1: harness screenshots */
    /* T-201 N1: the press in progress - done, failed (a box), or still waiting; a closed failure box returns to its screen. */
    if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) == 0)
    {
        PanelProfModeEnd("the panel closed");   /* T-201 PP6' fold: every close route passes here */
        g_optModsAsking = 0;                     /* T-247 review fold (NOTE 7): a WORLD'S MODS question open when the panel closed is not up when it opens again */
    }
    PanelFriendTick(gui, panel != 0 ? 1 : 0);   /* JOIN GAME's friends list; a Steam join request starts its JOIN */
    if (PressTick() != 0 && panel != 0) PanelPush(gui);
    if (LoadTick() != 0 && panel != 0) PanelPush(gui);   /* T-201 PP6' */
    PressBoxReturnTick();
    PrepTick(gui);   /* owner 470: a prepared role is kept only into a world */
    /* ui3b (review MED): an Overlapped error box made after the panel is drawn above it but asked for clicks after it, so its OK
       could not be clicked over the panel. While the panel is open the box is hidden (the panel's status area carries the
       message); it shows again once the panel closes.  ui6: set in UiBoxBlockTick, at the end of the tick, with the strips. */
    /* PP3d: the identity box - a pressed button first, then its destroy from a fresh read, as the error box's. */
    {
        const LONG pressed = ::InterlockedExchange(&g_idBoxButton, 0);
        if (pressed != 0) IdBoxPressed((int)pressed);
    }
    const LONG idWanted = ::InterlockedCompareExchange(&g_idBoxWanted, 0, 0);
    if (idbox != 0 && (idWanted == 0 || (int)idWanted != g_idBoxShownKind)) { IdBoxDestroy(gui, idbox); idbox = 0; }
    if (idbox == 0 && idWanted == 0) g_idBoxShownKind = 0;   /* gone with the title screen: stop looking for it */
    if (idbox != 0) UiLogRect("identitybox", idbox, g_rectIdBox);   /* ui6: its visibility is set in UiBoxBlockTick */
    if (g_uiPrevPending != 0 && ((g_uiPrevKind == 1 && panel != 0) || (g_uiPrevKind == 2 && notice != 0) || (g_uiPrevKind == 5 && idbox != 0)))   /* uishot: TEST-ONLY uipreview; PP3d kind 5 */
    {
        if (g_uiPrevKind == 1) { UiRectForget(g_rectPanel); UiLogRect("coop-panel", panel, g_rectPanel); }   /* ui2's own rect line, said again */
        else if (g_uiPrevKind == 5) { UiRectForget(g_rectIdBox); UiLogRect("identitybox", idbox, g_rectIdBox); }
        else { UiRectForget(g_rectNotice); UiLogRect("errorbox", notice, g_rectNotice); }
        g_uiPrevPending = 0;
        DebugLog("[UI] uipreview " + g_uiPrevWhat + " SHOWN");
    }

    /* THE STEADY STATE, and the whole cost of this feature once everything is up.  U2 adds one term: a
       notice that is wanted and not yet on screen also has something to build, and the build needs the
       parent that only the walk below finds.  ui5c: the steady state also runs the title-menu pass
       (UiMenuColumnSync), which returns at once while the panel is closed and nothing is hidden, and walks
       the column only when the panel opens or closes and every kUiOrderCheckEveryMs while it is open. */
    /* U2-b - THE DEFECT OF 2026-09-05, ANSWERED HERE.  The player opened the panel, saw it laid out
       for a rectangle that was not the one on screen, closed it and opened it again, and the second one
       "visually looks perfect".  The geometry was always read live (design-ui-panel 1.3) - what was
       missing is that it was read live ONCE, at the instant of opening, and the parent's rectangle is
       not final at that instant.  So the rectangle is re-read on every tick and a panel that no longer
       matches its parent is taken down; the build below then lays it out again at the new one, within
       one tick, with no click from the player.
       getParent() is the imported accessor the button placement already uses, and getWidth/getHeight are
       inline in the header - so this costs no new import and no widget-tree walk. */
    if (panel != 0)
    {
        MyGUI::Widget* pp = panel->getParent();
        if (pp != 0)
        {
            const int laidW = (int)::InterlockedCompareExchange(&g_panelAtParentW, 0, 0);
            const int laidH = (int)::InterlockedCompareExchange(&g_panelAtParentH, 0, 0);
            const int nowW = pp->getWidth();
            const int nowH = pp->getHeight();
            if (nowW == laidW && nowH == laidH)
            {
                /* Back at the size it was laid out for - whatever was happening is over and nothing is
                   rebuilt.  A drag that ends where it began costs one comparison per tick and no
                   widget at all. */
                g_panelMismatchSinceMs = 0;
            }
            else
            {
                /* U2-c (review-u2 H-1) - DIFFERENT IS NOT ENOUGH; IT HAS TO HAVE STOPPED MOVING.
                   The size is read on EVERY tick, which is what makes this a recurring check and not a
                   one-shot delay, and the take-down is the confirmed exit.  GetTickCount is the same
                   clock the status throttle uses; the subtraction is unsigned, so its 49-day wrap costs
                   at worst one extra settle window and can never produce a negative age. */
                const DWORD now = ::GetTickCount();
                if (g_panelMismatchSinceMs == 0 || nowW != g_panelMismatchW || nowH != g_panelMismatchH)
                {
                    g_panelMismatchSinceMs = (now == 0) ? 1 : now;
                    g_panelMismatchW = nowW;
                    g_panelMismatchH = nowH;
                    ::InterlockedIncrement64(&g_panelResizeSettling);
                }
                else if ((DWORD)(now - g_panelMismatchSinceMs) >= (DWORD)coopui::kPanelResizeSettleMs)
                {
                    g_panelMismatchSinceMs = 0;
                    ::InterlockedIncrement64(&g_panelResized);
                    PanelDestroy(gui, panel);
                    panel = 0;
                }
                else
                {
                    ::InterlockedIncrement64(&g_panelResizeSettling);
                }
            }
        }
    }

    /* THE ORDER IS RE-CHECKED, CHEAPLY, AND NEVER AGAINST A SIZE STILL MOVING.  Checked every kUiOrderCheckEveryMs,
       and on a parent-size change only once that size has held still for coopui::kPanelResizeSettleMs - the
       panel's settle rule, read on every tick - never per tick, because it is a dozen suffix walks.  UiColumnDecide
       picks the rows for the art on screen at this size: the plan on the mod's art (placed again for each new size
       and each change in the shown buttons), the game's rows on the game's art (the live CONTINUE -> NEW GAME gap,
       so a resize that moves no button changes nothing).  ORDERED and it still fits: UiApplyColumn moves only a
       button not where the rows put it (buttonsReshifted at an unchanged pitch - the game moved it;
       buttonsRepitched when the pitch itself changed).  ORDERED and it no longer fits: the game's buttons go back
       to their REMEMBERED originals, ours is destroyed, and the build below re-decides - the fallback below EXIT.
       FALLEN BACK and it fits again: ours moves into the column and the order is re-applied (buttonOrderRestored) -
       nothing latches. */
    if (btn != 0 && (g_uiOrderMode == 1 || g_uiOrderMode == 2))
    {
        MyGUI::Widget* op = btn->getParent();
        const DWORD nowMs = ::GetTickCount();
        int due = 0;
        if (op != 0)
        {
            const int ow = op->getWidth();
            const int oh = op->getHeight();
            if (ow != g_uiOrderParentW || oh != g_uiOrderParentH)
            {
                if (g_uiOrderSettleSinceMs == 0 || ow != g_uiOrderSettleW || oh != g_uiOrderSettleH)
                {
                    g_uiOrderSettleSinceMs = (nowMs == 0) ? 1 : nowMs;
                    g_uiOrderSettleW = ow;
                    g_uiOrderSettleH = oh;
                }
                else if ((DWORD)(nowMs - g_uiOrderSettleSinceMs) >= (DWORD)coopui::kPanelResizeSettleMs)
                {
                    due = 1;
                }
            }
            else
            {
                g_uiOrderSettleSinceMs = 0;   // back at the size last checked: nothing is pending
                if ((DWORD)(nowMs - g_uiOrderCheckMs) >= kUiOrderCheckEveryMs) due = 1;
            }
        }
        if (due != 0)
        {
            g_uiOrderSettleSinceMs = 0;
            g_uiOrderCheckMs = nowMs;
            g_uiOrderParentW = op->getWidth();
            g_uiOrderParentH = op->getHeight();
            MyGUI::Widget* col[6] = { 0, 0, 0, 0, 0, 0 };
            MyGUI::Widget* cont = 0;
            UiColumnLay lay;
            std::string why;
            const int fits = UiColumnDecide(op, btn, col, &cont, &lay, why);
            const int pitch = lay.pitch;
            if (g_uiOrderMode == 1 && fits != 0)
            {
                UiRememberOriginals(op, cont, col);
                UiApplyColumn(op, btn, cont, col, lay, pitch == g_uiPutPitch ? kUiBookReshift : kUiBookRepitch);
                g_uiPutPitch = pitch;
            }
            else if (g_uiOrderMode == 1)
            {
                UiPutBack(op);
                g_uiOrderMode = 0;
                ::InterlockedExchange(&g_uiBtnWired, 0);
                gui->destroyWidget(btn);
                btn = 0;
            }
            else if (fits != 0)
            {
                UiRememberOriginals(op, cont, col);
                UiApplyColumn(op, btn, cont, col, lay, kUiBookMoved);
                g_uiPutPitch = pitch;
                g_uiOrderMode = 1;
                UiOrderNowOrdered();
            }
        }
    }
    if (btn == 0) g_uiOrderMode = 0;

    if (btn != 0 && (wanted == 0 || panel != 0) && (noticeWanted == 0 || notice != 0) && (idWanted == 0 || idbox != 0))   /* PP3d */
    {
        if (panel != 0) PanelPushStatus(gui, 0);
        UiMenuColumnSync(gui, btn->getParent(), panel != 0 ? 1 : 0, 0);   /* ui5c: the title is live on this return - hide / re-hide / restore here (fold F2: up = our panel widget found live this tick) */
        UiBoxRefitTick(gui, btn->getParent(), notice, idbox);   /* ui7 fold (review-ui7 #1): the ticks after a box's build take this return */
        UiBoxBlockTick(gui, btn->getParent(), panel, notice, idbox, 0);   /* ui6: a live box blocks the menu under it */
        return;
    }

    /* Below here something has to be built, and only here does the walk for EXIT run.  (ui5c's title-menu
       pass walks under the known parent on both paths, throttled - see UiMenuColumnSync.) */
    MyGUI::Widget* exitBtn = 0;
    MyGUI::EnumeratorWidgetPtr roots = gui->getEnumerator();
    while (roots.next())
    {
        exitBtn = FindByLayoutSuffix(roots.current(), kExitSuffix, 0);
        if (exitBtn != 0) break;
    }
    if (exitBtn == 0) { g_uiOrigHeld = 0; g_uiPutArt = 0; UiMenuForget("the title screen is gone"); UiBoxBlockGone(gui, "the title screen is gone"); ::InterlockedIncrement64(&g_uiNoExit); return; }   /* U3-b: title gone; ui5c: its buttons are not touched */

    // The parent is the title art ImageBox that holds all seven menu buttons - the sibling
    // relationship is what gives our button the same coordinate space and the same clipping.
    MyGUI::Widget* parent = exitBtn->getParent();
    if (parent == 0) { UiMenuForget("EXIT has no parent - the menu column cannot be found"); UiBoxBlockGone(gui, "the title art cannot be found"); ::InterlockedIncrement64(&g_uiNoParent); return; }   /* P8a (M-1): its OWN counter */

    /* ui5c fold (F6): a button made while the panel is up (the U3 fallback's destroy above, an unwired rebuild) is hidden
       by the menu pass on this same tick, not up to kUiOrderCheckEveryMs later. */
    int menuNow = 0;
    if (btn == 0) { UiCreateButton(parent, exitBtn); menuNow = 1; }
    if (wanted != 0 && panel == 0)
    {
        PanelBuild(gui, parent);
        /* ui5c fold (F2): the flag was down on entry (no panel widget lowers it above), so it is up now only if this
           build finished - and the pass is told "up" only when the widget is then found live. */
        if (::InterlockedCompareExchange(&g_panelBuiltOk, 0, 0) != 0) panel = gui->findWidgetT(n.panel, false);
    }
    UiMenuColumnSync(gui, parent, panel != 0 ? 1 : 0, menuNow);   /* ui5c: after the build, so the tick that builds the panel also hides the column */
    if (panel != 0) PanelNameFocusTick(gui);   /* T-201 N1b */
    if (panel != 0) PanelPwFocusTick(gui);     /* T-290 */
    int boxNew = 0;   /* ui6: a box built on this tick has the strips cut around it on this tick */
    if (::InterlockedCompareExchange(&g_noticeWanted, 0, 0) != 0 && notice == 0)
    {
        NoticeBuild(gui, parent);
        notice = gui->findWidgetT(n.notice, false);
        if (notice != 0) boxNew = 1;
    }
    {
        const LONG idNow = ::InterlockedCompareExchange(&g_idBoxWanted, 0, 0);   /* PP3d */
        if (idNow != 0 && idbox == 0)
        {
            IdBoxBuild(gui, parent, (int)idNow);
            idbox = gui->findWidgetT(std::string(kIdBoxName), false);
            if (idbox != 0) boxNew = 1;
        }
    }
    /* ui7: a box's measured size re-read on the ticks after its build, before the strips are cut around it (UiBoxRefitTick). */
    UiBoxRefitTick(gui, parent, notice, idbox);
    UiBoxBlockTick(gui, parent, panel, notice, idbox, boxNew);   /* ui6: a live box blocks the menu under it */
}

/* P8a (review-p7z H-1) - THE FILTER IS A DECISION, NOT A CONSTANT.  EXCEPTION_EXECUTE_HANDLER is a literal, so
   the old handler ran for a wild-pointer read AND for a C++ throw, and wrote the same sentence for both.  MyGUI
   throws for ordinary recoverable conditions - `CMultiDelegate::operator+=` throws "Trying to add same delegate
   twice", `createWidgetT` throws when the skin or widget type is not registered at that instant - and the
   plugin's own import table proves the throw machinery is linked in.  One of those latched the feature off for
   the rest of the process, on the build whose entire purpose is to produce this datum. */
static int UiFilter(unsigned long code)
{
    ::InterlockedExchange(&g_uiLastCode, (LONG)code);
    return EXCEPTION_EXECUTE_HANDLER;
}
/* The memory-fault class, and only it, latches.  0xC0000005 access violation, 0xC0000006 in-page error,
   0xC00000FD stack overflow, 0x80000001 guard page, 0x80000002 datatype misalignment. */
static int UiIsMemoryFault(unsigned long code)
{
    return (code == 0xC0000005ul || code == 0xC0000006ul || code == 0xC00000FDul
         || code == 0x80000001ul || code == 0x80000002ul) ? 1 : 0;
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiTitleTickGuarded()
{
    __try { UiTitleTickInner(); }
    __except (UiFilter(GetExceptionCode())) { return 1; }
    return 0;
}

/* ==================================================================================================================
   mmo5 (e47-mmo-design.md 6, 7 item 5) - THE HOST-LEFT WINDOW, drawn INSIDE A RUNNING WORLD (not at the title). The
   panel's recipe: createWidgetT by type string, the non-throwing castType<T>(false), every result null-checked, and every
   MyGUI call behind an SEH frame that holds no C++ object (C2712).
   ui1 (ui-polish-audit 3.1; owner rulings 2026-09-27) - REBUILT IN KENSHI'S MESSAGE-BOX STYLE, by hand after
   Kenshi_MessageBox.layout (Read): ONE ROOT window on the "Info" layer (core_layer.xml lists it above Main / Window / Popup,
   where the pause menu and inventory windows draw - Read; that a later layer draws on top is Inferred from MyGUI's rule).
   NO BACKDROP (owner 2026-09-27): Kenshi's own message box does not dim the screen, and a separate backdrop root on an
   overlapped layer could be raised over the window by one click (the ui1 review's stuck pause). The game stays paused and
   Escape's pause menu stays usable as a second way out. The window: Kenshi_WindowC (a title bar, NO close X), not movable,
   centred across, its top at 14% of the screen height (ui1c, owner 2026-09-27 from the T457 screenshot: in the top third,
   under the game's PAUSED banner, clear of the pause menu, which opens in the middle), ~26% x 20% of the screen; a
   Kenshi_WordWrapEmpty body, centred, in the message box's text colour 0.871 0.845 0.810; one Kenshi_Button2 at the bottom
   centre, ALWAYS present (greyed while the leave save runs, so the box never changes shape; ui1c: its caption is set in the
   body's colour when enabled and a dim 0.50 0.48 0.46 when not - the skin's own caption colour drew it dim grey even when
   enabled, T457). A widget made on a layer MyGUI does not know comes back attached to NO layer (MyGUI logs and draws nothing): then
   it is made again on "Popup" (Kenshi_MessagePanel.layout's layer); UiHostLeftLayer says which.
   NOT established: that it is drawn above the pause menu in play - the hands-on list.
   ================================================================================================================== */
static const char* const kHlWinName    = "CoopHostLeftWindow";   /* no '_' in any of our names (RE_Kenshi's suffix match) */
static const char* const kHlDimName    = "CoopHostLeftDim";   /* ui1: no longer built (owner: no backdrop); the close still sweeps the name */
static const char* const kHlLineName   = "CoopHostLeftLine";
static const char* const kHlBtnName    = "CoopHostLeftExit";
static const char* const kHlLayer      = "Info";
static const char* const kHlLayerAlt   = "Popup";
static const char* g_hlLayerUsed = "none";
static volatile LONG g_hlExitClickedFlag = 0;
static void OnCoopHostLeftExitClicked(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_hlExitClickedFlag, 1); }

static void UiHostLeftDrop(MyGUI::Gui* gui, MyGUI::Widget* dim, MyGUI::Widget* win)
{
    if (win != 0) gui->destroyWidget(win);
    if (dim != 0) gui->destroyWidget(dim);
}
/* One ROOT window on one layer. 1 built, 0 refused, 2 the layer is unknown; whatever was made is handed back to be dropped. */
static int UiHostLeftMake(MyGUI::Gui* gui, const char* layer, int vw, int vh, MyGUI::Widget** winOut)
{
    const UiNames& n = NM();
    int w = (vw * 26) / 100; if (w < 420) w = 420; if (w > vw - 20) w = vw - 20;
    int h = (vh * 20) / 100; if (h < 190) h = 190; if (h > vh - 20) h = vh - 20;
    if (w < 200 || h < 120) return 0;
    int y = (vh * 14) / 100; if (y > vh - h) y = vh - h; if (y < 0) y = 0;   /* ui1c (owner 2026-09-27): the top third, under PAUSED */
    MyGUI::Widget* raw = gui->createWidgetT(n.typeWindow, std::string("Kenshi_WindowC"), MyGUI::IntCoord((vw - w) / 2, y, w, h),
                                            MyGUI::Align::Default, std::string(layer), std::string(kHlWinName));
    *winOut = raw;
    if (raw == 0) { ::InterlockedIncrement64(&g_uiCreateNull); return 0; }
    if (raw->getLayer() == 0) return 2;
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    if (win == 0) return 0;
    win->setMovable(false);
    MyGUI::Widget* c = win->getClientWidget();
    if (c == 0) return 0;
    const int W = c->getWidth(), H = c->getHeight();
    if (W < 120 || H < 60) return 0;
    int btnH = H / 4; if (btnH < 26) btnH = 26;
    int btnW = W / 3; if (btnW < 150) btnW = 150; if (btnW > W - 16) btnW = W - 16;
    MyGUI::Widget* l = Mk(c, n.typeEdit, n.skinWrap, 8, 6, W - 16, H - btnH - 18, kHlLineName);
    MyGUI::Widget* b = Mk(c, n.typeButton, n.skinBtn2, (W - btnW) / 2, H - btnH - 6, btnW, btnH, kHlBtnName);
    MyGUI::EditBox* le = (l != 0) ? l->castType<MyGUI::EditBox>(false) : 0;
    MyGUI::Button* bb = (b != 0) ? b->castType<MyGUI::Button>(false) : 0;
    if (le == 0 || bb == 0) return 0;
    le->setEditStatic(true); le->setEditReadOnly(true); le->setEditMultiLine(true); le->setEditWordWrap(true);
    le->setTextAlign(MyGUI::Align::Center);
    le->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    bb->setCaption(MyGUI::UString("EXIT GAME"));
    bb->eventMouseButtonClick += MyGUI::newDelegate(OnCoopHostLeftExitClicked);
    return 1;
}
static int UiHostLeftBody(const char* title, const char* line, int buttonEnabled)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    MyGUI::Widget* raw = gui->findWidgetT(std::string(kHlWinName), false);
    if (raw == 0)
    {
        int vw = 1280, vh = 720;
        MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
        if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
        const char* layers[2] = { kHlLayer, kHlLayerAlt };
        int rc = 0;
        for (int k = 0; k < 2; ++k)
        {
            raw = 0;
            rc = UiHostLeftMake(gui, layers[k], vw, vh, &raw);
            if (rc == 1) { g_hlLayerUsed = layers[k]; break; }
            UiHostLeftDrop(gui, 0, raw); raw = 0;
            if (rc != 2) return 0;
        }
        if (rc != 1) return 0;
    }
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    MyGUI::Widget* lw = gui->findWidgetT(std::string(kHlLineName), false);
    MyGUI::Widget* bw = gui->findWidgetT(std::string(kHlBtnName), false);
    MyGUI::EditBox* le = (lw != 0) ? lw->castType<MyGUI::EditBox>(false) : 0;
    if (win == 0 || le == 0 || bw == 0) return 0;
    win->setCaption(MyGUI::UString(title));
    le->setCaption(MyGUI::UString(line));
    bw->setEnabled(buttonEnabled != 0);
    {   /* ui1c (owner 2026-09-27, T457): Kenshi_Button2's own caption colour is dim grey even when enabled - set it by hand.
           A caption colour set by hand is kept over the skin's per-state colours (MyGUI EditText mManualColour, Read). */
        MyGUI::Button* bb = bw->castType<MyGUI::Button>(false);
        if (bb != 0) bb->setTextColour(buttonEnabled != 0 ? MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f) : MyGUI::Colour(0.50f, 0.48f, 0.46f, 1.0f));
    }
    raw->setVisible(true);
    UiLogRect("hostleft", raw, g_rectHl);   /* ui1: harness screenshots */
    return 1;
}
static int UiHostLeftCatching(const char* title, const char* line, int buttonEnabled)
{
    try { return UiHostLeftBody(title, line, buttonEnabled); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiHostLeftGuarded(const char* title, const char* line, int buttonEnabled)
{
    __try { return UiHostLeftCatching(title, line, buttonEnabled); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiHostLeftShow(const char* title, const char* line, int buttonEnabled)
{
    return UiHostLeftGuarded(title != 0 ? title : "", line != 0 ? line : "", buttonEnabled);
}
int UiHostLeftExitClicked() { return ::InterlockedExchange(&g_hlExitClickedFlag, 0) != 0 ? 1 : 0; }
/* mmo5 fold: the host came back - the window goes, and a click still pending goes with it. */
static int UiHostLeftCloseBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    MyGUI::Widget* raw = gui->findWidgetT(std::string(kHlWinName), false);
    MyGUI::Widget* dim = gui->findWidgetT(std::string(kHlDimName), false);   /* ui1: the backdrop goes too */
    ::InterlockedExchange(&g_hlExitClickedFlag, 0);
    UiRectForget(g_rectHl);   /* ui1; ui1c: also when nothing was found (the game removed it) - the next build logs its rect */
    if (raw == 0 && dim == 0) return 0;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) im->resetKeyFocusWidget();
    UiHostLeftDrop(gui, dim, raw);
    return 1;
}
static int UiHostLeftCloseCatching()
{
    try { return UiHostLeftCloseBody(); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiHostLeftCloseGuarded()
{
    __try { return UiHostLeftCloseCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiHostLeftClose() { return UiHostLeftCloseGuarded(); }
const char* UiHostLeftLayer() { return g_hlLayerUsed; }   /* ui1 */

/* T-246 (owner 199 b / 200) - THE MODS DON'T MATCH NOTICE, drawn INSIDE A RUNNING WORLD once after a joiner whose mods differ
   from the world's was let in. The host-left window's recipe above (one ROOT Kenshi_WindowC on "Info", made again on "Popup"
   when Info is unknown; no close X; not movable; the body centred in the message box's colour) laid out like the title's error
   box (NoticeBoxH / NoticeLayoutIn, OK bottom-right, lit by hand). Titled by coopui::NoticeTitle (MODS DON'T MATCH). It does not
   pause and blocks nothing: play continues behind it. OK only records the click; store.cpp's ModsWarnTick closes it. An admin or the
   host is asked instead (UiModsAskShow below, T-1634). */
static const char* const kMwWinName  = "CoopModsWarnWindow";   /* no '_' in any of our names (RE_Kenshi's suffix match) */
static const char* const kMwLineName = "CoopModsWarnLine";
static const char* const kMwBtnName  = "CoopModsWarnOk";
static MyGUI::Widget* UiModsAskWindow(MyGUI::Gui* gui) { return gui->findWidgetT(std::string(kMwWinName), false); }
/* The title screen's EXPERIMENTAL note asks this every frame (bugreport.cpp NoteSync). The panel's flag goes up as the last step of its
   build and comes down with its window; a box is looked up only while one is built, and one kept hidden under the panel does not count. */
int UiTitleWindowsUp()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    int up = 0;
    if (::InterlockedCompareExchange(&g_panelBuiltOk, 0, 0) != 0) up |= swtitle::kTwPanel;
    MyGUI::Widget* w = g_noticeShown >= 0 ? gui->findWidgetT(NM().notice, false) : 0;
    if (w != 0 && w->getVisible()) up |= swtitle::kTwBox;
    w = g_idBoxShownKind != 0 ? gui->findWidgetT(std::string(kIdBoxName), false) : 0;
    if (w != 0 && w->getVisible()) up |= swtitle::kTwIdentity;
    if (::InterlockedCompareExchange(&g_mtUp, 0, 0) != 0) up |= swtitle::kTwModsAsk;
    return up;
}
static volatile LONG g_mwOkClickedFlag = 0;
static void OnCoopModsWarnOkClicked(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_mwOkClickedFlag, 1); }
/* 1 built, 0 refused, 2 the layer is unknown; whatever was made is handed back to be dropped. */
static int UiModsWarnMake(MyGUI::Gui* gui, const char* layer, int vw, int vh, const std::string& text, MyGUI::Widget** winOut)
{
    const UiNames& n = NM();
    int w = (vw * 34) / 100; if (w < 520) w = 520; if (w > vw - 20) w = vw - 20;
    int h = coopui::NoticeBoxH(text, w); if (h < 190) h = 190; if (h > vh - 20) h = vh - 20;
    if (w < 200 || h < 120) return 0;
    int y = (vh * 14) / 100; if (y > vh - h) y = vh - h; if (y < 0) y = 0;   /* the host-left window's place: the top third */
    MyGUI::Widget* raw = gui->createWidgetT(n.typeWindow, std::string("Kenshi_WindowC"), MyGUI::IntCoord((vw - w) / 2, y, w, h),
                                            MyGUI::Align::Default, std::string(layer), std::string(kMwWinName));
    *winOut = raw;
    if (raw == 0) { ::InterlockedIncrement64(&g_uiCreateNull); return 0; }
    if (raw->getLayer() == 0) return 2;
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    if (win == 0) return 0;
    win->setMovable(false);
    win->setCaption(MyGUI::UString(coopui::NoticeTitle(text).c_str()));
    MyGUI::Widget* c = win->getClientWidget();
    if (c == 0) return 0;
    const int W = c->getWidth(), H = c->getHeight();
    if (W < 120 || H < 60) return 0;
    const coopui::NoticeLayout lay = coopui::NoticeLayoutIn(H);   /* the title error box's layout: the text, one blank line, the button row */
    int btnW = W / 4; if (btnW < 120) btnW = 120; if (btnW > W - 16) btnW = W - 16;
    MyGUI::Widget* l = Mk(c, n.typeEdit, n.skinWrap, 8, lay.textY, W - 16, lay.textH, kMwLineName);
    MyGUI::Widget* b = Mk(c, n.typeButton, n.skinBtn2, W - btnW - 8, lay.btnY, btnW, lay.btnH, kMwBtnName);
    MyGUI::EditBox* le = (l != 0) ? l->castType<MyGUI::EditBox>(false) : 0;
    MyGUI::Button* bb = (b != 0) ? b->castType<MyGUI::Button>(false) : 0;
    if (le == 0 || bb == 0) return 0;
    le->setEditStatic(true); le->setEditReadOnly(true); le->setEditMultiLine(true); le->setEditWordWrap(true);
    le->setTextAlign(MyGUI::Align::Center);
    le->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    le->setCaption(MyGUI::UString(text.c_str()));
    bb->setCaption(MyGUI::UString("OK"));
    bb->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));   /* ui1c: Kenshi_Button2's own caption colour is dim - lit by hand */
    bb->eventMouseButtonClick += MyGUI::newDelegate(OnCoopModsWarnOkClicked);
    return 1;
}
static int UiModsWarnBody(const char* text)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    {   /* T-246 fold 2 (item 4): never reuse a window already there - a show happens only when the notice is not up, so one found
           here is stale (a close that failed, or a root left half-built by a throw): dropped, and built again with this text */
        MyGUI::Widget* old = gui->findWidgetT(std::string(kMwWinName), false);
        if (old != 0) UiHostLeftDrop(gui, 0, old);
    }
    int vw = 1280, vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
    const std::string t(text);
    const char* layers[2] = { kHlLayer, kHlLayerAlt };
    for (int k = 0; k < 2; ++k)
    {
        MyGUI::Widget* raw = 0;
        const int rc = UiModsWarnMake(gui, layers[k], vw, vh, t, &raw);
        if (rc == 1) { ::InterlockedExchange(&g_mwOkClickedFlag, 0); raw->setVisible(true); return 1; }
        UiHostLeftDrop(gui, 0, raw);
        if (rc != 2) return 0;
    }
    return 0;
}
static int UiModsWarnCatching(const char* text)
{
    try { return UiModsWarnBody(text); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiModsWarnGuarded(const char* text)
{
    __try { return UiModsWarnCatching(text); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiModsWarnShow(const char* text) { return UiModsWarnGuarded(text != 0 ? text : ""); }
int UiModsWarnOkClicked() { return ::InterlockedExchange(&g_mwOkClickedFlag, 0) != 0 ? 1 : 0; }
static int UiModsWarnCloseBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    ::InterlockedExchange(&g_mwOkClickedFlag, 0);
    MyGUI::Widget* raw = gui->findWidgetT(std::string(kMwWinName), false);
    if (raw == 0) return 0;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) im->resetKeyFocusWidget();
    UiHostLeftDrop(gui, 0, raw);
    return 1;
}
static int UiModsWarnCloseCatching()
{
    try { return UiModsWarnCloseBody(); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiModsWarnCloseGuarded()
{
    __try { return UiModsWarnCloseCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiModsWarnClose() { return UiModsWarnCloseGuarded(); }
/* T-1634 (owner 2171 / 2173 / 2178; the approved page build/pages/mods-ask) - THE MODS QUESTION, in the notice's place for an admin or the
   host: the same window name (so Close and Hide above serve both), layers and place in the top third, but Kenshi_WindowCX (a title bar
   with an X), two lines at the left, RESET WORLD?'s tick box with its words, NO at the left and YES at the right. Sized to its text
   (coopui::ModsAskLayoutOf) at the build and on the next three polls, when MyGUI has settled its wrapped size. It takes no key focus, so
   Escape is the game's own, as with the notice; it does not pause and blocks nothing. The clicks are only recorded: store.cpp's
   ModsAskTick polls them and closes it. On HOST GAME the same box is modal and Escape is its X (ModsTitleAskStart / ModsTitleAskTick). */
static const char* const kMqLine1Name = "SWModsAskLine1";
static const char* const kMqLine2Name = "SWModsAskLine2";
static const char* const kMqTickName  = "SWModsAskTick";
static const char* const kMqLabelName = "SWModsAskTickLabel";
static const char* const kMqNoName    = "SWModsAskNo";
static const char* const kMqYesName   = "SWModsAskYes";
static volatile LONG g_mqAnswer = 0;   /* coopmods::ModsAskAnswer, the first press since the last poll */
static volatile LONG g_mqToggle = 0;
static int g_mqTicked = 0, g_mqRefit = 0;
static std::string g_mqTitle, g_mqLine1, g_mqLine2, g_mqPlaced;
static void OnModsAskNo(MyGUI::Widget* /*sender*/)   { ::InterlockedCompareExchange(&g_mqAnswer, coopmods::kMaNo, coopmods::kMaNone); }
static void OnModsAskYes(MyGUI::Widget* /*sender*/)  { ::InterlockedCompareExchange(&g_mqAnswer, coopmods::kMaYes, coopmods::kMaNone); }
static void OnModsAskTick(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_mqToggle, 1); }
static void OnModsAskWindowButton(MyGUI::Window* /*sender*/, const std::string& button) { if (button == "close") ::InterlockedCompareExchange(&g_mqAnswer, coopmods::kMaClose, coopmods::kMaNone); }
static void UiModsAskViewSize(int* vw, int* vh)
{
    *vw = 1280; *vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { *vw = vs.width; *vh = vs.height; } }
}
static void UiModsAskCoord(MyGUI::Widget* w, const coopui::PanelRect& r)
{
    const MyGUI::IntCoord c = w->getCoord();
    if (c.left != r.left || c.top != r.top || c.width != r.w || c.height != r.h) w->setCoord(MyGUI::IntCoord(r.left, r.top, r.w, r.h));
}
/* one text's height at the width it has now: MyGUI's wrapped size and the skin's own margins, else a count of its words (counted) */
static int UiModsAskTextH(MyGUI::EditBox* e, const std::string& text, int innerW, int lineH)
{
    UiTextMeasure m;
    if (UiMeasureText(e, &m)) return m.textH + m.insetH;
    return coopui::NoticeLinesFor(text, innerW * 2 / (lineH < 1 ? 1 : lineH)) * lineH + 4;
}
/* the whole box laid out from its texts as MyGUI measures them now; false = a part of it is missing */
static bool UiModsAskPlace(MyGUI::Gui* gui, MyGUI::Widget* raw)
{
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    MyGUI::Widget* cl = win != 0 ? win->getClientWidget() : 0;
    MyGUI::Widget* w1 = gui->findWidgetT(std::string(kMqLine1Name), false);
    MyGUI::Widget* w2 = gui->findWidgetT(std::string(kMqLine2Name), false);
    MyGUI::Widget* tk = gui->findWidgetT(std::string(kMqTickName), false);
    MyGUI::Widget* lw = gui->findWidgetT(std::string(kMqLabelName), false);
    MyGUI::Widget* no = gui->findWidgetT(std::string(kMqNoName), false);
    MyGUI::Widget* ye = gui->findWidgetT(std::string(kMqYesName), false);
    MyGUI::EditBox* e1 = w1 != 0 ? w1->castType<MyGUI::EditBox>(false) : 0;
    MyGUI::EditBox* e2 = w2 != 0 ? w2->castType<MyGUI::EditBox>(false) : 0;
    MyGUI::TextBox* lb = lw != 0 ? lw->castType<MyGUI::TextBox>(false) : 0;
    if (cl == 0 || e1 == 0 || e2 == 0 || tk == 0 || lb == 0 || no == 0 || ye == 0) return false;
    int vw = 0, vh = 0;
    UiModsAskViewSize(&vw, &vh);
    const int frameW = raw->getWidth() - cl->getWidth(), frameH = raw->getHeight() - cl->getHeight();
    int lineH = UiFontLineH(e1);
    if (lineH <= 0) { lineH = coopui::PanelLineHGuess(vh); ::InterlockedIncrement64(&g_uiTextMeasureFallback); }
    const int rowH = coopui::PanelRowHOfLine(lineH);
    const int maxW = vw - 20 - frameW - 2 * coopui::PanelPadXOf(rowH), maxH = vh - 20 - frameH - 2 * coopui::PanelPadYOf(rowH);
    const int labelPx = lb->getTextSize().width;
    const int innerW = coopui::ModsAskInnerW(lineH, labelPx, maxW);
    if (innerW < 200 || maxH < 5 * rowH) return false;
    /* the wrap follows the width: each text is given it before it is measured */
    const MyGUI::IntCoord c1 = e1->getCoord(), c2 = e2->getCoord();
    if (c1.width != innerW) e1->setCoord(MyGUI::IntCoord(c1.left, c1.top, innerW, c1.height));
    if (c2.width != innerW) e2->setCoord(MyGUI::IntCoord(c2.left, c2.top, innerW, c2.height));
    const int h1 = UiModsAskTextH(e1, g_mqLine1, innerW, lineH), h2 = UiModsAskTextH(e2, g_mqLine2, innerW, lineH);
    const coopui::ModsAskLayout l = coopui::ModsAskLayoutOf(lineH, h1, h2, labelPx, maxW, maxH);
    coopui::PanelRect wr;
    wr.w = l.innerW + 2 * l.padX + frameW; wr.h = l.innerH + 2 * l.padY + frameH;
    wr.left = (vw - wr.w) / 2; wr.top = (vh * 14) / 100;   /* the notice's place: the top third */
    if (wr.top > vh - wr.h) wr.top = vh - wr.h;
    if (wr.top < 0) wr.top = 0;
    UiModsAskCoord(raw, wr);
    UiModsAskCoord(e1, l.line1); UiModsAskCoord(e2, l.line2); UiModsAskCoord(tk, l.tick); UiModsAskCoord(lb, l.label);
    UiModsAskCoord(no, l.no); UiModsAskCoord(ye, l.yes);
    const std::string placed = "screen " + coopui::PanelNum((long long)vw) + "x" + coopui::PanelNum((long long)vh) + " window x=" + coopui::PanelNum((long long)wr.left) + " y=" + coopui::PanelNum((long long)wr.top)
        + " w=" + coopui::PanelNum((long long)wr.w) + " h=" + coopui::PanelNum((long long)wr.h) + " lineH=" + coopui::PanelNum((long long)lineH) + " line1H=" + coopui::PanelNum((long long)h1)
        + " line2H=" + coopui::PanelNum((long long)h2) + (l.cut ? " - the first text is taller than the screen leaves and is cut" : "");
    if (placed != g_mqPlaced) { g_mqPlaced = placed; DebugLog("[UI] the mods question laid out: " + placed); }
    return true;
}
/* 1 built, 0 refused, 2 the layer is unknown; whatever was made is handed back to be dropped. */
static int UiModsAskMake(MyGUI::Gui* gui, const char* layer, MyGUI::Widget** winOut)
{
    const UiNames& n = NM();
    int vw = 0, vh = 0;
    UiModsAskViewSize(&vw, &vh);
    if (vw < 480 || vh < 320) return 0;
    int w0 = coopui::PanelLineHGuess(vh) * 43; if (w0 > vw - 20) w0 = vw - 20;   /* the size it is made at; UiModsAskPlace sets its own */
    MyGUI::Widget* raw = gui->createWidgetT(n.typeWindow, std::string("Kenshi_WindowCX"), MyGUI::IntCoord((vw - w0) / 2, vh * 14 / 100, w0, 260),
                                            MyGUI::Align::Default, std::string(layer), std::string(kMwWinName));
    *winOut = raw;
    if (raw == 0) { ::InterlockedIncrement64(&g_uiCreateNull); return 0; }
    if (raw->getLayer() == 0) return 2;
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    MyGUI::Widget* c = win != 0 ? win->getClientWidget() : 0;
    if (c == 0) return 0;
    win->setMovable(false);
    win->setCaption(MyGUI::UString(g_mqTitle.c_str()));
    win->eventWindowButtonPressed += MyGUI::newDelegate(OnModsAskWindowButton);
    const std::string* lines[2] = { &g_mqLine1, &g_mqLine2 };
    const char* const names[2] = { kMqLine1Name, kMqLine2Name };
    for (int i = 0; i < 2; ++i)
    {
        MyGUI::Widget* lw = Mk(c, n.typeEdit, n.skinWrap, 0, i * 40, w0 - 40, 36, names[i]);
        MyGUI::EditBox* le = lw != 0 ? lw->castType<MyGUI::EditBox>(false) : 0;
        if (le == 0) return 0;
        le->setEditStatic(true); le->setEditReadOnly(true); le->setEditMultiLine(true); le->setEditWordWrap(true);
        le->setTextAlign(MyGUI::Align::Left | MyGUI::Align::Top);
        le->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
        le->setCaption(MyGUI::UString(playerstab::EscapeHash(*lines[i]).c_str()));   /* a mod's name may hold a '#' */
    }
    MyGUI::Widget* tw = Mk(c, n.typeButton, n.skinTick, 0, 90, 24, 24, kMqTickName);
    MyGUI::Widget* lw = Mk(c, n.typeText, std::string("Kenshi_TextboxStandardText"), 40, 90, w0 - 80, 24, kMqLabelName);
    MyGUI::Widget* nw = Mk(c, n.typeButton, n.skinBtn1, 0, 130, 100, 30, kMqNoName);
    MyGUI::Widget* yw = Mk(c, n.typeButton, n.skinBtn1, 110, 130, 100, 30, kMqYesName);
    MyGUI::Button* tick = tw != 0 ? tw->castType<MyGUI::Button>(false) : 0;
    MyGUI::TextBox* label = lw != 0 ? lw->castType<MyGUI::TextBox>(false) : 0;
    MyGUI::Button* no = nw != 0 ? nw->castType<MyGUI::Button>(false) : 0;
    MyGUI::Button* yes = yw != 0 ? yw->castType<MyGUI::Button>(false) : 0;
    if (tick == 0 || label == 0 || no == 0 || yes == 0) return 0;
    tick->setStateSelected(false);
    tick->eventMouseButtonClick += MyGUI::newDelegate(OnModsAskTick);
    label->setCaption(MyGUI::UString(coopmods::kModsAskTickText));
    UiTextOnDark(label);
    label->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter);
    label->setNeedMouseFocus(true);                        /* a click on the words ticks the box, as in the MULTIPLAYER window */
    label->eventMouseButtonClick += MyGUI::newDelegate(OnModsAskTick);
    no->setCaption(MyGUI::UString(coopmods::kModsAskNoText));
    no->eventMouseButtonClick += MyGUI::newDelegate(OnModsAskNo);
    yes->setCaption(MyGUI::UString(coopmods::kModsAskYesText));
    yes->eventMouseButtonClick += MyGUI::newDelegate(OnModsAskYes);
    return UiModsAskPlace(gui, raw) ? 1 : 0;
}
static int UiModsAskBody(const char* title, const char* line1, const char* line2)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    {   /* a window of this name still there is stale, as in UiModsWarnBody */
        MyGUI::Widget* old = gui->findWidgetT(std::string(kMwWinName), false);
        if (old != 0) UiHostLeftDrop(gui, 0, old);
    }
    g_mqTitle = title; g_mqLine1 = line1; g_mqLine2 = line2; g_mqPlaced.clear();
    const char* layers[2] = { kHlLayer, kHlLayerAlt };
    for (int k = 0; k < 2; ++k)
    {
        MyGUI::Widget* raw = 0;
        const int rc = UiModsAskMake(gui, layers[k], &raw);
        if (rc == 1)
        {
            ::InterlockedExchange(&g_mqAnswer, coopmods::kMaNone); ::InterlockedExchange(&g_mqToggle, 0);
            g_mqTicked = 0; g_mqRefit = 3;
            raw->setVisible(true);
            return 1;
        }
        UiHostLeftDrop(gui, 0, raw);
        if (rc != 2) return 0;
    }
    return 0;
}
static int UiModsAskCatching(const char* title, const char* line1, const char* line2)
{
    try { return UiModsAskBody(title, line1, line2); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiModsAskGuarded(const char* title, const char* line1, const char* line2)
{
    __try { return UiModsAskCatching(title, line1, line2); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiModsAskShow(const char* title, const char* line1, const char* line2) { return UiModsAskGuarded(title != 0 ? title : "", line1 != 0 ? line1 : "", line2 != 0 ? line2 : ""); }
static void UiModsAskPollBody()
{
    const bool toggle = ::InterlockedExchange(&g_mqToggle, 0) != 0;
    if (!toggle && g_mqRefit <= 0) return;
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return;
    if (toggle)
    {
        MyGUI::Widget* tw = gui->findWidgetT(std::string(kMqTickName), false);
        MyGUI::Button* b = tw != 0 ? tw->castType<MyGUI::Button>(false) : 0;
        g_mqTicked = g_mqTicked != 0 ? 0 : 1;
        if (b != 0) b->setStateSelected(g_mqTicked != 0);
        DebugLog(std::string("[UI] the mods question's tick box is ") + (g_mqTicked != 0 ? "on" : "off"));
    }
    if (g_mqRefit > 0)
    {
        --g_mqRefit;
        MyGUI::Widget* raw = gui->findWidgetT(std::string(kMwWinName), false);
        if (raw != 0) UiModsAskPlace(gui, raw);
    }
}
static int UiModsAskPollCatching()
{
    try { UiModsAskPollBody(); return 1; }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiModsAskPollGuarded()
{
    __try { return UiModsAskPollCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiModsAskPoll(int* ticked)
{
    if (UiModsAskPollGuarded() < 0) g_mqRefit = 0;   /* never a throw a tick: the box stays as it is laid out, its buttons still answer */
    if (ticked != 0) *ticked = g_mqTicked;
    return (int)::InterlockedExchange(&g_mqAnswer, coopmods::kMaNone);
}
/* mods-ask.cfg, in the data folder beside tags.cfg. Read when the question is about to be shown and again before it is written, never
   kept in memory. 1 read, 0 there is none, -1 it is there but could not be read (nothing is written over it then). */
static bool UiMpCfgWrite(const std::string& path, const std::string& body);   /* below: the whole file through a rename */
static std::string UiModsAskPath()
{
    std::string d = ConfigDataDir();
    if (d.empty()) return std::string();
    const char c = d[d.size() - 1];
    if (c != '\\' && c != '/') d += '\\';
    return d + modsask::kFileName;
}
static int UiModsAskRead(const std::string& path, std::vector<std::string>* worlds)
{
    worlds->clear();
    if (path.empty()) return -1;
    if (U8GetFileAttributes(path.c_str()) == INVALID_FILE_ATTRIBUTES) return 0;
    FILE* f = U8fopen(path.c_str(), "rb");
    if (f == 0) return -1;
    std::string text;
    char buf[1024];
    size_t got = 0;
    while (text.size() <= modsask::kMaxFileBytes && (got = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, got);
    const bool bad = std::ferror(f) != 0 || text.size() > modsask::kMaxFileBytes;
    std::fclose(f);
    if (bad) return -1;
    *worlds = modsask::Parse(text);
    return 1;
}
int UiModsAskTicked(const std::string& worldId)
{
    std::vector<std::string> worlds;
    const int r = UiModsAskRead(UiModsAskPath(), &worlds);
    if (r < 0) ErrorLog("[UI] mods-ask.cfg could not be read - the mods question is asked as if nothing were ticked");
    return (r > 0 && modsask::Has(worlds, worldId)) ? 1 : 0;
}
int UiModsAskTickStore(const std::string& worldId)
{
    const std::string path = UiModsAskPath();
    std::vector<std::string> worlds;
    if (UiModsAskRead(path, &worlds) < 0) { ErrorLog("[UI] mods-ask.cfg could not be read (or there is no data folder) - the tick is NOT kept and nothing is written over the file"); return 0; }
    if (modsask::Has(worlds, worldId)) return 1;
    if (!modsask::Add(&worlds, worldId)) { ErrorLog("[UI] the mods question's tick is NOT kept: '" + worldId + "' is not a world's id"); return 0; }
    if (!UiMpCfgWrite(path, modsask::Format(worlds))) { ErrorLog("[UI] mods-ask.cfg could not be written - the tick is NOT kept"); return 0; }
    DebugLog("[UI] mods-ask.cfg written: noask=" + worldId + " (" + coopui::PanelNum((long long)worlds.size()) + " world(s))");
    return 1;
}
/* T-36 - THE RESET BOX, drawn INSIDE THE RESET WORLD once per player per reset world (store.cpp ResetBoxTick): the MODS DON'T MATCH
   notice's recipe (one root Kenshi_WindowC on "Info", made again on "Popup" when Info is unknown; not movable; the words centred in the
   message box's colour; one OK bottom-right, lit by hand). It does not pause and blocks nothing. OK only records the click; ResetBoxTick
   closes it. */
/* The same window, under names of its own, says that the world was set back to a save (UiWentBackTick): box 0 the reset box, 1 that. */
static const char* const kRbWinName[2]  = { "SWResetBoxWindow", "SWWentBackWindow" };
static const char* const kRbLineName[2] = { "SWResetBoxLine", "SWWentBackLine" };
static const char* const kRbBtnName[2]  = { "SWResetBoxOk", "SWWentBackOk" };
static volatile LONG g_rbOkClicked[2] = { 0, 0 };
static void OnResetBoxOkClicked(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_rbOkClicked[0], 1); }
static void OnWentBackOkClicked(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_rbOkClicked[1], 1); }
/* 1 built, 0 refused, 2 the layer is unknown; whatever was made is handed back to be dropped. */
static int UiResetBoxMake(MyGUI::Gui* gui, int box, const char* layer, int vw, int vh, const std::string& title, const std::string& text, MyGUI::Widget** winOut)
{
    const UiNames& n = NM();
    int w = (vw * 34) / 100; if (w < 520) w = 520; if (w > vw - 20) w = vw - 20;
    int h = coopui::NoticeBoxH(text, w); if (h < 190) h = 190; if (h > vh - 20) h = vh - 20;
    if (w < 200 || h < 120) return 0;
    int y = (vh * 14) / 100; if (y > vh - h) y = vh - h; if (y < 0) y = 0;
    MyGUI::Widget* raw = gui->createWidgetT(n.typeWindow, std::string("Kenshi_WindowC"), MyGUI::IntCoord((vw - w) / 2, y, w, h),
                                            MyGUI::Align::Default, std::string(layer), std::string(kRbWinName[box]));
    *winOut = raw;
    if (raw == 0) { ::InterlockedIncrement64(&g_uiCreateNull); return 0; }
    if (raw->getLayer() == 0) return 2;
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    if (win == 0) return 0;
    win->setMovable(false);
    win->setCaption(MyGUI::UString(title.c_str()));
    MyGUI::Widget* c = win->getClientWidget();
    if (c == 0) return 0;
    const int W = c->getWidth(), H = c->getHeight();
    if (W < 120 || H < 60) return 0;
    const coopui::NoticeLayout lay = coopui::NoticeLayoutIn(H);
    int btnW = W / 4; if (btnW < 120) btnW = 120; if (btnW > W - 16) btnW = W - 16;
    MyGUI::Widget* l = Mk(c, n.typeEdit, n.skinWrap, 8, lay.textY, W - 16, lay.textH, kRbLineName[box]);
    MyGUI::Widget* b = Mk(c, n.typeButton, n.skinBtn2, W - btnW - 8, lay.btnY, btnW, lay.btnH, kRbBtnName[box]);
    MyGUI::EditBox* le = (l != 0) ? l->castType<MyGUI::EditBox>(false) : 0;
    MyGUI::Button* bb = (b != 0) ? b->castType<MyGUI::Button>(false) : 0;
    if (le == 0 || bb == 0) return 0;
    le->setEditStatic(true); le->setEditReadOnly(true); le->setEditMultiLine(true); le->setEditWordWrap(true);
    le->setTextAlign(MyGUI::Align::Center);
    le->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    le->setCaption(MyGUI::UString(text.c_str()));
    bb->setCaption(MyGUI::UString("OK"));
    bb->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));   /* Kenshi_Button2's own caption colour is dim - lit by hand */
    if (box == 0) bb->eventMouseButtonClick += MyGUI::newDelegate(OnResetBoxOkClicked);
    else          bb->eventMouseButtonClick += MyGUI::newDelegate(OnWentBackOkClicked);
    return 1;
}
static int UiResetBoxBody(int box, const char* title, const char* text)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    {   /* a window already there (a close that failed) is dropped and built again with these words */
        MyGUI::Widget* old = gui->findWidgetT(std::string(kRbWinName[box]), false);
        if (old != 0) UiHostLeftDrop(gui, 0, old);
    }
    int vw = 1280, vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
    const std::string ti(title), t(text);
    const char* layers[2] = { kHlLayer, kHlLayerAlt };
    for (int k = 0; k < 2; ++k)
    {
        MyGUI::Widget* raw = 0;
        const int rc = UiResetBoxMake(gui, box, layers[k], vw, vh, ti, t, &raw);
        if (rc == 1) { ::InterlockedExchange(&g_rbOkClicked[box], 0); raw->setVisible(true); return 1; }
        UiHostLeftDrop(gui, 0, raw);
        if (rc != 2) return 0;
    }
    return 0;
}
static int UiResetBoxCatching(int box, const char* title, const char* text)
{
    try { return UiResetBoxBody(box, title, text); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiResetBoxGuarded(int box, const char* title, const char* text)
{
    __try { return UiResetBoxCatching(box, title, text); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiResetBoxShow(const char* title, const char* text) { return UiResetBoxGuarded(0, title != 0 ? title : "", text != 0 ? text : ""); }
int UiResetBoxOkClicked() { return ::InterlockedExchange(&g_rbOkClicked[0], 0) != 0 ? 1 : 0; }
static int UiResetBoxCloseBody(int box)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    ::InterlockedExchange(&g_rbOkClicked[box], 0);
    MyGUI::Widget* raw = gui->findWidgetT(std::string(kRbWinName[box]), false);
    if (raw == 0) return 0;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) im->resetKeyFocusWidget();
    UiHostLeftDrop(gui, 0, raw);
    return 1;
}
static int UiResetBoxCloseCatching(int box)
{
    try { return UiResetBoxCloseBody(box); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiResetBoxCloseGuarded(int box)
{
    __try { return UiResetBoxCloseCatching(box); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiResetBoxClose() { return UiResetBoxCloseGuarded(0); }
/* THE WORLD WAS SET BACK TO A SAVE: the line a player sees once (ui.h UiWorldSetBackNotice; the caller decides who and when). Shown as soon
   as the world runs in front of the player and the engine may be written; it neither pauses nor blocks anything; OK, or leaving the
   world, takes it down. A game that hosts is not told: its player loaded the save. */
static std::string g_wentBackText;         /* waiting to be shown ("" = none) */
static int g_wentBackUp = 0;               /* 1 = on screen */
static DWORD g_wentBackFirstTry = 0;
static volatile LONG64 g_wentBackShown = 0;
void UiWorldSetBackNotice(const std::string& world, long long savedAtUnix, int inSave)
{
    std::tm t, now;
    const __time64_t at = (__time64_t)savedAtUnix, n = (__time64_t)std::time(0);
    std::string when;
    if (savedAtUnix > 0 && _localtime64_s(&t, &at) == 0 && _localtime64_s(&now, &n) == 0) when = saveui::WhenText(t, now.tm_year + 1900);
    g_wentBackText = saveui::WentBackLine(world, when, inSave);
    if (g_wentBackText.empty()) { ErrorLog("[UI] the world was set back to a save, but the save's time is not known - the player is not told"); return; }
    g_wentBackFirstTry = 0;
    DebugLog("[UI] the world was set back to a save: the line is wanted once the world runs: '" + g_wentBackText + "'");
}
void UiWorldSetBackForget() { g_wentBackText.clear(); }
static void UiWentBackTick(int atTitle)    /* the title's and the in-world pump's tail */
{
    if (g_wentBackUp != 0)
    {
        const bool inWorld = atTitle == 0 && GameplayRunning();
        const bool ok = ::InterlockedExchange(&g_rbOkClicked[1], 0) != 0;
        if (!ok && inWorld) return;
        const int r = UiResetBoxCloseGuarded(1);
        g_wentBackUp = 0;
        DebugLog("[UI] the set-back line closed (" + std::string(ok ? "OK" : "the world went") + ", rc=" + coopui::PanelNum((long long)r) + ")");
        return;
    }
    if (g_wentBackText.empty()) return;
    if (atTitle != 0)   /* on the way into its world it waits; a join that ended takes it along */
    {
        if (ConfigRole() == kRoleSingle) { DebugLog("[UI] the set-back line is not shown: this game did not get into the world"); g_wentBackText.clear(); }
        return;
    }
    if (PanelHostingNow()) { DebugLog("[UI] the set-back line is not shown: this game hosts the world"); g_wentBackText.clear(); return; }
    if (!HandSaveBlocked()) { DebugLog("[UI] the set-back line is not shown: this game is not in the multiplayer world"); g_wentBackText.clear(); return; }
    if (!GameplayRunning() || EngineWritesBlocked()) return;
    const DWORD nowMs = ::GetTickCount();
    if (g_wentBackFirstTry == 0) g_wentBackFirstTry = nowMs == 0 ? 1 : nowMs;
    const int r = UiResetBoxGuarded(1, saveui::kWentBackTitle, g_wentBackText.c_str());
    if (r == 1)
    {
        g_wentBackUp = 1;
        ::InterlockedIncrement64(&g_wentBackShown);
        DebugLog("[UI] the set-back line shown: '" + g_wentBackText + "'");
        g_wentBackText.clear();
        return;
    }
    if ((DWORD)(nowMs - g_wentBackFirstTry) >= 10000)
    {
        ErrorLog("[UI] the set-back line could not be built for 10 s (rc=" + coopui::PanelNum((long long)r) + ") - it has stopped trying; the player was NOT shown: '" + g_wentBackText + "'");
        g_wentBackText.clear();
    }
}
/* T-1462 (owner 1838): THE LEVEL EDITOR WINDOW IN A MULTIPLAYER WORLD - what the Level Editor key opens there once store.cpp has closed the
   real editor (F1770: it is never left open). The reset box's recipe (one root Kenshi_WindowC on "Info", made again on "Popup" when Info
   is unknown; not movable; the words centred in the message box's colour; Kenshi_Button2 buttons lit by hand) with the approved words
   (coopprof::kEditorTool*): title 'Level Editor', the line, 'Regenerate sector' bottom-left and 'Close' bottom-right. The hover note on
   'Regenerate sector' is the Reset Population note's look and road (UiPointerOver each frame; a root Kenshi_FloatingPanelThinSkin note on
   Info / Popup, filled by UiHoverTipFill). It does not pause and blocks nothing. A click only records; UiEditorToolTick acts on the main
   thread in a world. [EDITOR] T-1462 lines (40 per launch). */
static const char* const kEtWinName      = "SWLevelEditorWindow";
static const char* const kEtLineName     = "SWLevelEditorLine";
static const char* const kEtRegenName    = "SWLevelEditorRegen";
static const char* const kEtCloseName    = "SWLevelEditorClose";
static const char* const kEtTipName      = "SWLevelEditorTip";
static const char* const kEtTipTextName  = "SWLevelEditorTipText";
static volatile LONG g_etRegenClicked = 0, g_etCloseClicked = 0;
/* an admin's window: a line, 'Building' with the selected one, 'Regenerate sector' and 'Delete building' side by side, 'Close'; and
   the question 'Delete building' asks first. The words are coopprof::kEditorAdmin* / kEditorAsk*. */
static const char* const kEtBldName      = "SWLevelEditorBuilding";
static const char* const kEtSelName      = "SWLevelEditorSelected";
static const char* const kEtDeleteName   = "SWLevelEditorDelete";
static const char* const kEtAskWinName   = "SWLevelEditorAsk";
static const char* const kEtAskLineName  = "SWLevelEditorAskLine";
static const char* const kEtAskTextName  = "SWLevelEditorAskText";
static const char* const kEtAskNoName    = "SWLevelEditorAskNo";
static const char* const kEtAskYesName   = "SWLevelEditorAskYes";
static volatile LONG g_etDeleteClicked = 0, g_etAskNoClicked = 0, g_etAskYesClicked = 0;
static int g_etAdmin = 0;                               /* the window on screen is an admin's */
static std::string g_etSelKey, g_etSelLabel;            /* the building the window shows; "" = none selected */
static int g_etSelTown = 0;
static unsigned g_etSelAt = 0;                          /* GetTickCount at the last look at the selection */
static std::string g_etAskKey, g_etAskLabel;            /* the building the open question names */
static int g_etAskTown = 0;
const unsigned kEtSelLookMs = 150;
static int  g_etUp = 0, g_etTipUp = 0, g_etTipFails = 0;
static bool g_etDead = false;
static long long g_etCount[6] = { 0, 0, 0, 0, 0, 0 };   /* opened, 'Regenerate sector' presses, closes, notes shown, faults, not built */
static long long g_etLines = 0;
void BdRegenSectorPress();   /* build.cpp (build.h) */
static void OnEditorToolRegen(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_etRegenClicked, 1); }
static void OnEditorToolClose(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_etCloseClicked, 1); }
static void OnEditorToolDelete(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_etDeleteClicked, 1); }
static void OnEditorAskNo(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_etAskNoClicked, 1); }
static void OnEditorAskYes(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_etAskYesClicked, 1); }
static void UiEtLine(const std::string& s)
{
    ++g_etLines;
    SW_RATELOG(s_rlEtLines, "[EDITOR] tip", LogKindKey(s), 0, s);   /* T-1546 g: the family names the tag its lines carry */
}
static void UiEtTipDrop(MyGUI::Gui* gui)
{
    if (g_etTipUp == 0) return;
    g_etTipUp = 0;
    MyGUI::Widget* tip = gui->findWidgetT(std::string(kEtTipName), false);
    if (tip != 0) gui->destroyWidget(tip);
}
/* 1 built, 0 refused, 2 the layer is unknown; whatever was made is handed back to be dropped. */
static int UiEditorToolMake(MyGUI::Gui* gui, const char* layer, int vw, int vh, MyGUI::Widget** winOut)
{
    const UiNames& n = NM();
    const std::string text(coopprof::kEditorToolText);
    int w = (vw * 34) / 100; if (w < 520) w = 520; if (w > vw - 20) w = vw - 20;
    int h = coopui::NoticeBoxH(text, w); if (h < 190) h = 190; if (h > vh - 20) h = vh - 20;
    if (w < 200 || h < 120) return 0;
    int y = (vh * 14) / 100; if (y > vh - h) y = vh - h; if (y < 0) y = 0;
    MyGUI::Widget* raw = gui->createWidgetT(n.typeWindow, std::string("Kenshi_WindowC"), MyGUI::IntCoord((vw - w) / 2, y, w, h),
                                            MyGUI::Align::Default, std::string(layer), std::string(kEtWinName));
    *winOut = raw;
    if (raw == 0) { ::InterlockedIncrement64(&g_uiCreateNull); return 0; }
    if (raw->getLayer() == 0) return 2;
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    if (win == 0) return 0;
    win->setMovable(false);
    win->setCaption(MyGUI::UString(coopprof::kEditorToolTitle));
    MyGUI::Widget* c = win->getClientWidget();
    if (c == 0) return 0;
    const int W = c->getWidth(), H = c->getHeight();
    if (W < 200 || H < 60) return 0;
    const coopui::NoticeLayout lay = coopui::NoticeLayoutIn(H);
    int btnW = W / 3; if (btnW < 180) btnW = 180; if (btnW > (W - 24) / 2) btnW = (W - 24) / 2;
    MyGUI::Widget* l = Mk(c, n.typeEdit, n.skinWrap, 8, lay.textY, W - 16, lay.textH, kEtLineName);
    MyGUI::Widget* r = Mk(c, n.typeButton, n.skinBtn2, 8, lay.btnY, btnW, lay.btnH, kEtRegenName);
    MyGUI::Widget* b = Mk(c, n.typeButton, n.skinBtn2, W - btnW - 8, lay.btnY, btnW, lay.btnH, kEtCloseName);
    MyGUI::EditBox* le = (l != 0) ? l->castType<MyGUI::EditBox>(false) : 0;
    MyGUI::Button* rb = (r != 0) ? r->castType<MyGUI::Button>(false) : 0;
    MyGUI::Button* bb = (b != 0) ? b->castType<MyGUI::Button>(false) : 0;
    if (le == 0 || rb == 0 || bb == 0) return 0;
    le->setEditStatic(true); le->setEditReadOnly(true); le->setEditMultiLine(true); le->setEditWordWrap(true);
    le->setTextAlign(MyGUI::Align::Center);
    le->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    le->setCaption(MyGUI::UString(text.c_str()));
    rb->setCaption(MyGUI::UString(coopprof::kEditorToolRegenCaption));
    rb->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));   /* Kenshi_Button2's own caption colour is dim - lit by hand */
    rb->eventMouseButtonClick += MyGUI::newDelegate(OnEditorToolRegen);
    bb->setCaption(MyGUI::UString(coopprof::kEditorToolCloseCaption));
    bb->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    bb->eventMouseButtonClick += MyGUI::newDelegate(OnEditorToolClose);
    return 1;
}
/* a root window of the admin's two: caption, size, not movable; its client area in *client. 1 built, 0 refused, 2 the layer is unknown */
static int UiEtAdminWindow(MyGUI::Gui* gui, const char* layer, const char* name, const char* title, int vw, int vh, int w, int h, int topPct,
                           MyGUI::Widget** winOut, MyGUI::Widget** client)
{
    *client = 0;
    if (w > vw - 20) w = vw - 20;
    if (h > vh - 20) h = vh - 20;
    if (w < 200 || h < 120) return 0;
    int y = (vh * topPct) / 100; if (y > vh - h) y = vh - h; if (y < 0) y = 0;
    MyGUI::Widget* raw = gui->createWidgetT(NM().typeWindow, std::string("Kenshi_WindowC"), MyGUI::IntCoord((vw - w) / 2, y, w, h),
                                            MyGUI::Align::Default, std::string(layer), std::string(name));
    *winOut = raw;
    if (raw == 0) { ::InterlockedIncrement64(&g_uiCreateNull); return 0; }
    if (raw->getLayer() == 0) return 2;
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    if (win == 0) return 0;
    win->setMovable(false);
    win->setCaption(MyGUI::UString(title));
    MyGUI::Widget* c = win->getClientWidget();
    if (c == 0 || c->getWidth() < 200 || c->getHeight() < 60) return 0;
    *client = c;
    return 1;
}
static MyGUI::TextBox* UiEtText(MyGUI::Widget* c, int x, int y, int w, int h, const char* name, const std::string& text, bool centred)
{
    MyGUI::Widget* l = Mk(c, NM().typeText, std::string("Kenshi_TextboxStandardText"), x, y, w, h, name);
    MyGUI::TextBox* t = (l != 0) ? l->castType<MyGUI::TextBox>(false) : 0;
    if (t == 0) return 0;
    t->setTextAlign(centred ? MyGUI::Align(MyGUI::Align::Center) : MyGUI::Align(MyGUI::Align::Left | MyGUI::Align::VCenter));
    t->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    t->setCaption(MyGUI::UString(text.c_str()));
    return t;
}
static MyGUI::Button* UiEtButton(MyGUI::Widget* c, int x, int y, int w, int h, const char* name, const char* caption)
{
    MyGUI::Widget* r = Mk(c, NM().typeButton, NM().skinBtn2, x, y, w, h, name);
    MyGUI::Button* b = (r != 0) ? r->castType<MyGUI::Button>(false) : 0;
    if (b == 0) return 0;
    b->setCaption(MyGUI::UString(caption));
    b->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));   /* Kenshi_Button2's own caption colour is dim - lit by hand */
    return b;
}
/* the selected building's name and the 'Delete building' button: lit with one, grey with none */
static void UiEtSelShow(MyGUI::Gui* gui)
{
    MyGUI::Widget* v = gui->findWidgetT(std::string(kEtSelName), false);
    MyGUI::Widget* d = gui->findWidgetT(std::string(kEtDeleteName), false);
    MyGUI::TextBox* t = (v != 0) ? v->castType<MyGUI::TextBox>(false) : 0;
    MyGUI::Button* b = (d != 0) ? d->castType<MyGUI::Button>(false) : 0;
    if (t != 0) t->setCaption(MyGUI::UString(playerstab::EscapeHash(coopprof::EditorBuildingShown(g_etSelLabel)).c_str()));
    if (b == 0) return;
    const bool on = !g_etSelKey.empty();
    b->setEnabled(on);
    b->setTextColour(on ? MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f) : MyGUI::Colour(0.400f, 0.390f, 0.375f, 1.0f));
}
static int UiEditorToolAdminMake(MyGUI::Gui* gui, const char* layer, int vw, int vh, MyGUI::Widget** winOut)
{
    const int rowH = coopui::kNoticeLineH + 8, btnH = coopui::NoticeBtnHOf(0), gap = coopui::NoticeGapOf(0);
    int w = (vw * 34) / 100; if (w < 520) w = 520;
    MyGUI::Widget* c = 0;
    const int rc = UiEtAdminWindow(gui, layer, kEtWinName, coopprof::kEditorToolTitle, vw, vh, w, coopui::kNoticeFramePx + rowH * 2 + btnH * 2 + gap * 5, 14, winOut, &c);
    if (rc != 1) return rc;
    const int W = c->getWidth(), half = (W - 24) / 2, labelW = W / 4;
    int y = gap;
    if (UiEtText(c, 8, y, W - 16, rowH, kEtLineName, coopprof::kEditorAdminText, true) == 0) return 0;
    y += rowH + gap;
    if (UiEtText(c, 8, y, labelW, rowH, kEtBldName, coopprof::kEditorAdminBuilding, false) == 0) return 0;
    if (UiEtText(c, 16 + labelW, y, W - labelW - 24, rowH, kEtSelName, coopprof::kEditorAdminNone, false) == 0) return 0;
    y += rowH + gap;
    MyGUI::Button* r = UiEtButton(c, 8, y, half, btnH, kEtRegenName, coopprof::kEditorToolRegenCaption);
    MyGUI::Button* d = UiEtButton(c, W - half - 8, y, half, btnH, kEtDeleteName, coopprof::kEditorAdminDelete);
    y += btnH + gap;
    MyGUI::Button* b = UiEtButton(c, W - half - 8, y, half, btnH, kEtCloseName, coopprof::kEditorToolCloseCaption);
    if (r == 0 || d == 0 || b == 0) return 0;
    r->eventMouseButtonClick += MyGUI::newDelegate(OnEditorToolRegen);
    d->eventMouseButtonClick += MyGUI::newDelegate(OnEditorToolDelete);
    b->eventMouseButtonClick += MyGUI::newDelegate(OnEditorToolClose);
    return 1;
}
static void UiEtAskDrop(MyGUI::Gui* gui)
{
    ::InterlockedExchange(&g_etAskNoClicked, 0); ::InterlockedExchange(&g_etAskYesClicked, 0);
    MyGUI::Widget* q = gui->findWidgetT(std::string(kEtAskWinName), false);
    if (q != 0) UiHostLeftDrop(gui, 0, q);
}
/* the question over the window, for the building selected now */
static void UiEtAskShow(MyGUI::Gui* gui)
{
    UiEtAskDrop(gui);
    g_etAskKey = g_etSelKey; g_etAskLabel = g_etSelLabel; g_etAskTown = g_etSelTown;
    int vw = 1280, vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
    const int rowH = coopui::kNoticeLineH + 8, btnH = coopui::NoticeBtnHOf(0), gap = coopui::NoticeGapOf(0);
    int w = (vw * 34) / 100; if (w < 520) w = 520;
    const char* layers[2] = { kHlLayer, kHlLayerAlt };
    for (int k = 0; k < 2; ++k)
    {
        MyGUI::Widget* raw = 0; MyGUI::Widget* c = 0;
        int rc = UiEtAdminWindow(gui, layers[k], kEtAskWinName, coopprof::kEditorAskTitle, vw, vh, w, coopui::kNoticeFramePx + rowH * 2 + btnH + gap * 4, 40, &raw, &c);
        if (rc == 1)
        {
            const int W = c->getWidth(), bw = (W - 24) / 3;
            const bool lines = UiEtText(c, 8, gap, W - 16, rowH, kEtAskLineName, playerstab::EscapeHash(coopprof::EditorAskLine(g_etAskLabel)), true) != 0
                               && UiEtText(c, 8, gap * 2 + rowH, W - 16, rowH, kEtAskTextName, coopprof::kEditorAskText, true) != 0;
            MyGUI::Button* no = UiEtButton(c, 8, gap * 3 + rowH * 2, bw, btnH, kEtAskNoName, coopprof::kEditorAskCancel);
            MyGUI::Button* yes = UiEtButton(c, W - bw - 8, gap * 3 + rowH * 2, bw, btnH, kEtAskYesName, coopprof::kEditorAskDelete);
            if (lines && no != 0 && yes != 0)
            {
                no->eventMouseButtonClick += MyGUI::newDelegate(OnEditorAskNo);
                yes->eventMouseButtonClick += MyGUI::newDelegate(OnEditorAskYes);
                raw->setVisible(true);
                UiEtLine("[EDITOR] question shown: '" + coopprof::EditorAskLine(g_etAskLabel) + "' key='" + g_etAskKey + "' (" + (g_etAskTown != 0 ? "a town's" : "a player's") + ")");
                return;
            }
            rc = 0;
        }
        UiHostLeftDrop(gui, 0, raw);
        if (rc != 2) break;
    }
    ErrorLog("[EDITOR] the 'Delete building' question could not be built - nothing asked");
}
/* each frame of an admin's window: the player's clicks followed, the name kept up to date, the three buttons acted on */
static void UiEtAdminTick(MyGUI::Gui* gui)
{
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    BdAdminSelTick((im == 0 || im->isModalAny() || im->getMouseFocusWidget() != 0) ? 1 : 0);
    const unsigned now = ::GetTickCount();
    if ((unsigned)(now - g_etSelAt) >= kEtSelLookMs)
    {
        std::string key, label;
        int town = 0;
        (void)BdAdminSelGet(&key, &town, &label);
        g_etSelAt = now;
        if (key != g_etSelKey || label != g_etSelLabel || town != g_etSelTown)
        {
            g_etSelKey = key; g_etSelLabel = label; g_etSelTown = town;
            UiEtSelShow(gui);
            UiEtLine("[EDITOR] selected: " + coopprof::EditorBuildingShown(label) + (key.empty() ? std::string() : " key='" + key + "'"));
        }
    }
    if (::InterlockedExchange(&g_etDeleteClicked, 0) != 0 && !g_etSelKey.empty()) UiEtAskShow(gui);
    const bool yes = ::InterlockedExchange(&g_etAskYesClicked, 0) != 0, no = ::InterlockedExchange(&g_etAskNoClicked, 0) != 0;
    if (!yes && !no) return;
    if (im != 0) im->resetKeyFocusWidget();
    UiEtAskDrop(gui);
    UiEtLine(std::string("[EDITOR] question answered '") + (yes ? coopprof::kEditorAskDelete : coopprof::kEditorAskCancel) + "' key='" + g_etAskKey + "'");
    if (yes && !g_etAskKey.empty()) AdminDeleteAsk(g_etAskKey, g_etAskTown, "the Level Editor window");
    g_etAskKey.clear();
}
static int UiEditorToolShowBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    {   /* a window already there (an earlier press) is dropped and built again */
        MyGUI::Widget* old = gui->findWidgetT(std::string(kEtWinName), false);
        if (old != 0) { UiEtTipDrop(gui); UiHostLeftDrop(gui, 0, old); }
    }
    UiEtAskDrop(gui);
    g_etUp = 0;
    g_etAdmin = AdminNow() ? 1 : 0;   /* everybody else sees the window with its one tool */
    g_etSelKey.clear(); g_etSelLabel.clear(); g_etSelTown = 0; g_etSelAt = 0;
    ::InterlockedExchange(&g_etDeleteClicked, 0);
    int vw = 1280, vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
    const char* layers[2] = { kHlLayer, kHlLayerAlt };
    for (int k = 0; k < 2; ++k)
    {
        MyGUI::Widget* raw = 0;
        const int rc = (g_etAdmin != 0) ? UiEditorToolAdminMake(gui, layers[k], vw, vh, &raw) : UiEditorToolMake(gui, layers[k], vw, vh, &raw);
        if (rc == 1)
        {
            ::InterlockedExchange(&g_etRegenClicked, 0); ::InterlockedExchange(&g_etCloseClicked, 0);
            raw->setVisible(true);
            g_etUp = 1;
            ++g_etCount[0];
            if (g_etAdmin != 0)
            {
                BdAdminSelReset();
                UiEtSelShow(gui);
                UiEtLine(std::string("[EDITOR] Level Editor window opened for an admin on layer ") + layers[k] + ": '" + coopprof::kEditorAdminText + "' with '" + coopprof::kEditorToolRegenCaption
                         + "', '" + coopprof::kEditorAdminDelete + "' and '" + coopprof::kEditorToolCloseCaption + "' (opened=" + coopui::PanelNum(g_etCount[0]) + ")");
                return 1;
            }
            UiEtLine(std::string("[EDITOR] Level Editor window opened (multiplayer world) on layer ") + layers[k]
                     + ": '" + coopprof::kEditorToolTitle + "' - '" + coopprof::kEditorToolText + "' with '" + coopprof::kEditorToolRegenCaption
                     + "' and '" + coopprof::kEditorToolCloseCaption + "' (opened=" + coopui::PanelNum(g_etCount[0]) + ")");
            return 1;
        }
        UiHostLeftDrop(gui, 0, raw);
        if (rc != 2) break;
    }
    ++g_etCount[5];
    return 0;
}
/* The note as a root widget on the Info layer (Popup when Info is unknown), filled by UiHoverTipFill. */
static MyGUI::Widget* UiEtTipBuild(MyGUI::Gui* gui, int vw)
{
    static const char* const kLayers[2] = { "Info", "Popup" };
    const UiNames& n = NM();
    const int W = vw > 200 ? vw : 200;   /* wide enough that the line is never clipped while measured */
    for (int k = 0; k < 2; ++k)
    {
        MyGUI::Widget* tip = gui->createWidgetT(n.typeWidget, std::string("Kenshi_FloatingPanelThinSkin"), MyGUI::IntCoord(0, 0, W, 60),
                                                MyGUI::Align::Default, std::string(kLayers[k]), std::string(kEtTipName));
        if (tip == 0) return 0;
        if (tip->getLayer() != 0) return UiHoverTipFill(gui, tip, W, kEtTipTextName, coopprof::kEditorToolRegenHover);
        gui->destroyWidget(tip);
    }
    return 0;
}
static void UiEditorToolTickBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return;
    MyGUI::Widget* win = gui->findWidgetT(std::string(kEtWinName), false);
    if (win == 0)
    {
        g_etUp = 0;
        ::InterlockedExchange(&g_etRegenClicked, 0); ::InterlockedExchange(&g_etCloseClicked, 0);
        UiEtTipDrop(gui);
        UiEtAskDrop(gui);
        return;
    }
    if ((AdminNow() ? 1 : 0) != g_etAdmin)
    {   /* this player became an admin, or is one no more: the window that player sees */
        UiEditorToolShowBody();
        return;
    }
    if (g_etAdmin != 0) UiEtAdminTick(gui);
    if (::InterlockedExchange(&g_etRegenClicked, 0) != 0)
    {
        ++g_etCount[1];
        UiEtLine("[EDITOR] 'Regenerate sector' pressed (presses=" + coopui::PanelNum(g_etCount[1]) + ") - the area in view, on this game only");
        BdRegenSectorPress();
    }
    if (::InterlockedExchange(&g_etCloseClicked, 0) != 0)
    {
        ++g_etCount[2];
        UiEtTipDrop(gui);
        MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
        if (im != 0) im->resetKeyFocusWidget();
        UiEtAskDrop(gui);
        UiHostLeftDrop(gui, 0, win);
        g_etUp = 0;
        UiEtLine("[EDITOR] Level Editor window closed by its 'Close' (closes=" + coopui::PanelNum(g_etCount[2]) + ")");
        return;
    }
    MyGUI::Widget* btn = gui->findWidgetT(std::string(kEtRegenName), false);
    MyGUI::IntPoint m;
    if (btn == 0 || g_etTipFails >= 3 || !UiPointerOver(btn, &m)) { UiEtTipDrop(gui); return; }
    int vw = 1280, vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
    MyGUI::Widget* tip = (g_etTipUp != 0) ? gui->findWidgetT(std::string(kEtTipName), false) : 0;
    if (tip == 0)
    {
        g_etTipUp = 0;
        tip = UiEtTipBuild(gui, vw);
        if (tip == 0)
        {
            if (++g_etTipFails == 3) ErrorLog("[EDITOR] the 'Regenerate sector' hover note could not be built 3 times in a row - given up for this run");
            return;
        }
        g_etTipFails = 0;
        g_etTipUp = 1;
        ++g_etCount[3];
    }
    /* below-right of the pointer, kept on screen (above the pointer when there is no room below it) */
    int x = m.left + kHoverTipDx, y = m.top + kHoverTipDy;
    if (x + tip->getWidth() > vw) x = vw - tip->getWidth();
    if (y + tip->getHeight() > vh) y = m.top - tip->getHeight() - 4;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (tip->getLeft() != x || tip->getTop() != y) tip->setPosition(MyGUI::IntPoint(x, y));
}
static void UiEditorToolForgetBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    g_etUp = 0;
    ::InterlockedExchange(&g_etRegenClicked, 0); ::InterlockedExchange(&g_etCloseClicked, 0);
    if (gui == 0) return;
    UiEtTipDrop(gui);
    UiEtAskDrop(gui);
    MyGUI::Widget* win = gui->findWidgetT(std::string(kEtWinName), false);
    if (win != 0) UiHostLeftDrop(gui, 0, win);
}
static int UiEditorToolShowCatching() { try { return UiEditorToolShowBody(); } catch (...) { g_etDead = true; ++g_etCount[4]; return -1; } }
static void UiEditorToolTickCatching() { try { UiEditorToolTickBody(); } catch (...) { g_etDead = true; ++g_etCount[4]; } }
static void UiEditorToolForgetCatching() { try { UiEditorToolForgetBody(); } catch (...) { g_etDead = true; ++g_etCount[4]; } }
int UiEditorToolShow()
{
    if (g_etDead) return -3;
    __try { return UiEditorToolShowCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_etDead = true; ++g_etCount[4]; return -2; }
}
void UiEditorToolTick()
{
    if (g_etDead || (g_etUp == 0 && g_etTipUp == 0 && g_etRegenClicked == 0 && g_etCloseClicked == 0)) return;
    __try { UiEditorToolTickCatching(); } __except (EXCEPTION_EXECUTE_HANDLER) { g_etDead = true; ++g_etCount[4]; }
}
void UiEditorToolForget()
{
    if (g_etDead) { g_etUp = 0; return; }
    __try { UiEditorToolForgetCatching(); } __except (EXCEPTION_EXECUTE_HANDLER) { g_etDead = true; ++g_etCount[4]; }
}
/* CAN'T JOIN IN A RUNNING WORLD - a Steam join request (its "Join Game" or an accepted invite) that came while this game is in a world.
   The MODS DON'T MATCH notice's recipe (one root Kenshi_WindowC on "Info", made again on "Popup" when Info is unknown; not movable; the
   line centred in the message box's colour; OK bottom-right). It does not pause and blocks nothing. OK only records the click;
   UiJoinRefuseTick closes it on OK or when the world goes. */
static const char* const kJrWinName  = "SWJoinRefuseWindow";
static const char* const kJrLineName = "SWJoinRefuseLine";
static const char* const kJrBtnName  = "SWJoinRefuseOk";
static volatile LONG g_jrOkClicked = 0;
static int g_jrUp = 0;
static void OnJoinRefuseOkClicked(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_jrOkClicked, 1); }
/* 1 built, 0 refused, 2 the layer is unknown; whatever was made is handed back to be dropped. */
static int UiJoinRefuseMake(MyGUI::Gui* gui, const char* layer, int vw, int vh, const std::string& text, MyGUI::Widget** winOut)
{
    const UiNames& n = NM();
    int w = (vw * 34) / 100; if (w < 520) w = 520; if (w > vw - 20) w = vw - 20;
    int h = coopui::NoticeBoxH(text, w); if (h < 190) h = 190; if (h > vh - 20) h = vh - 20;
    if (w < 200 || h < 120) return 0;
    int y = (vh * 14) / 100; if (y > vh - h) y = vh - h; if (y < 0) y = 0;
    MyGUI::Widget* raw = gui->createWidgetT(n.typeWindow, std::string("Kenshi_WindowC"), MyGUI::IntCoord((vw - w) / 2, y, w, h),
                                            MyGUI::Align::Default, std::string(layer), std::string(kJrWinName));
    *winOut = raw;
    if (raw == 0) { ::InterlockedIncrement64(&g_uiCreateNull); return 0; }
    if (raw->getLayer() == 0) return 2;
    MyGUI::Window* win = raw->castType<MyGUI::Window>(false);
    if (win == 0) return 0;
    win->setMovable(false);
    win->setCaption(MyGUI::UString(coopui::PressBoxTitle(1)));
    MyGUI::Widget* c = win->getClientWidget();
    if (c == 0) return 0;
    const int W = c->getWidth(), H = c->getHeight();
    if (W < 120 || H < 60) return 0;
    const coopui::NoticeLayout lay = coopui::NoticeLayoutIn(H);
    int btnW = W / 4; if (btnW < 120) btnW = 120; if (btnW > W - 16) btnW = W - 16;
    MyGUI::Widget* l = Mk(c, n.typeEdit, n.skinWrap, 8, lay.textY, W - 16, lay.textH, kJrLineName);
    MyGUI::Widget* b = Mk(c, n.typeButton, n.skinBtn2, W - btnW - 8, lay.btnY, btnW, lay.btnH, kJrBtnName);
    MyGUI::EditBox* le = (l != 0) ? l->castType<MyGUI::EditBox>(false) : 0;
    MyGUI::Button* bb = (b != 0) ? b->castType<MyGUI::Button>(false) : 0;
    if (le == 0 || bb == 0) return 0;
    le->setEditStatic(true); le->setEditReadOnly(true); le->setEditMultiLine(true); le->setEditWordWrap(true);
    le->setTextAlign(MyGUI::Align::Center);
    le->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    le->setCaption(MyGUI::UString(text.c_str()));
    bb->setCaption(MyGUI::UString("OK"));
    bb->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));   /* Kenshi_Button2's own caption colour is dim - lit by hand */
    bb->eventMouseButtonClick += MyGUI::newDelegate(OnJoinRefuseOkClicked);
    return 1;
}
static int UiJoinRefuseBody(const char* text)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    {   /* a window already there (an earlier request) is dropped and built again with this text */
        MyGUI::Widget* old = gui->findWidgetT(std::string(kJrWinName), false);
        if (old != 0) UiHostLeftDrop(gui, 0, old);
    }
    int vw = 1280, vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
    const std::string t(text);
    const char* layers[2] = { kHlLayer, kHlLayerAlt };
    for (int k = 0; k < 2; ++k)
    {
        MyGUI::Widget* raw = 0;
        const int rc = UiJoinRefuseMake(gui, layers[k], vw, vh, t, &raw);
        if (rc == 1) { ::InterlockedExchange(&g_jrOkClicked, 0); raw->setVisible(true); return 1; }
        UiHostLeftDrop(gui, 0, raw);
        if (rc != 2) return 0;
    }
    return 0;
}
static int UiJoinRefuseCatching(const char* text)
{
    try { return UiJoinRefuseBody(text); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiJoinRefuseGuarded(const char* text)
{
    __try { return UiJoinRefuseCatching(text); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiJoinRefuseShow(const char* text)
{
    const int r = UiJoinRefuseGuarded(text != 0 ? text : "");
    if (r == 1) g_jrUp = 1;
    return r;
}
static int UiJoinRefuseCloseBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    ::InterlockedExchange(&g_jrOkClicked, 0);
    MyGUI::Widget* raw = gui->findWidgetT(std::string(kJrWinName), false);
    if (raw == 0) return 0;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) im->resetKeyFocusWidget();
    UiHostLeftDrop(gui, 0, raw);
    return 1;
}
static int UiJoinRefuseCloseCatching()
{
    try { return UiJoinRefuseCloseBody(); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiJoinRefuseCloseGuarded()
{
    __try { return UiJoinRefuseCloseCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
void UiJoinRefuseTick()
{
    if (g_jrUp == 0) return;
    const int ok = ::InterlockedExchange(&g_jrOkClicked, 0) != 0 ? 1 : 0;
    if (ok == 0 && GameplayRunning()) return;
    const int r = UiJoinRefuseCloseGuarded();
    g_jrUp = 0;
    DebugLog(std::string("[UI] the in-world CAN'T JOIN box is closed (") + (ok != 0 ? "OK" : "the world went") + ", rc=" + coopui::PanelNum((long long)r) + ")");
}
/* T-246 fold 2 (item 4): after a Close that failed, the window is at least hidden so it is never on screen with the host-left
   window; the tick closes it again and the next Show builds it anew. */
static int UiModsWarnHideBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    MyGUI::Widget* raw = gui->findWidgetT(std::string(kMwWinName), false);
    if (raw == 0) return 0;
    raw->setVisible(false);
    return 1;
}
static int UiModsWarnHideCatching()
{
    try { return UiModsWarnHideBody(); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiModsWarnHideGuarded()
{
    __try { return UiModsWarnHideCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiModsWarnHide() { return UiModsWarnHideGuarded(); }

/* ui1 (owner 2026-09-27, connection trouble step 2) - THE SMALL NOTICE: "Connection problem - waiting for the host...", a
   thin Kenshi_FloatingPanelThinSkin strip (Kenshi_ProgressBarPanel.layout's panel, Read) centred near the top, on the
   dialog's layer, taking NO mouse (it never blocks the game and does not pause it); a centred TextBox in the message box's
   colour. Taken down as soon as the host is heard again. The panel's recipe, behind the same SEH frame. */
static const char* const kQnName     = "CoopQuietNotice";
static const char* const kQnTextName = "CoopQuietNoticeText";
/* T-1390 (F1116): one line at each ON of the strip (each time it is built), capped: the layer it is on, its visible flag and
   rectangle, its measured text width, and Kenshi's loading screen - Kenshi_LoadingScreen.layout's root, found by its
   LoadingPanel (a name only that layout has, Read), its visible flag and layer - so a run's log says whether the strip was
   made above a loading screen that was up. */
static int g_qnOnLogged = 0;
static const int kQnOnLogCap = 20;
/* T-1390: Kenshi's loading screen in words for a log line - Kenshi_LoadingScreen.layout's root, found by its LoadingPanel (a name only
   that layout has, Read): its name, visible flag and layer; "none" when no loading screen is made. Event rate only (each ON / bar line). */
static std::string UiLoadingScreenText(MyGUI::Gui* gui)
{
    MyGUI::Widget* lp = 0;
    MyGUI::EnumeratorWidgetPtr roots = gui->getEnumerator();
    while (lp == 0 && roots.next()) lp = FindByLayoutSuffix(roots.current(), "LoadingPanel", 0);
    if (lp == 0) lp = gui->findWidgetT(std::string("LoadingPanel"), false);   /* a layout loaded with no name prefix */
    MyGUI::Widget* lr = lp;
    for (int d = 0; lr != 0 && lr->getParent() != 0 && d < 16; ++d) lr = lr->getParent();
    if (lr == 0) return "none";
    MyGUI::ILayer* ll = lr->getLayer();
    return "root='" + lr->getName() + "' visible=" + (lr->getVisible() ? "1" : "0") + " layer='" + (ll != 0 ? ll->getName() : std::string("none")) + "'";
}
static void UiQuietOnLog(MyGUI::Gui* gui, MyGUI::Widget* raw, int textW)
{
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlQnOnLogged, "[UI] quietnotice ON", 0, 0)) == kLogGateDrop) return;
    ++g_qnOnLogged;
    const std::string ls = UiLoadingScreenText(gui);
    MyGUI::ILayer* ly = raw->getLayer();
    const MyGUI::IntCoord c = raw->getAbsoluteCoord();
    RateLogOut(sw_qd, std::string("[UI] quietnotice ON: layer='") + (ly != 0 ? ly->getName() : std::string("none")) + "' visible=" + (raw->getVisible() ? "1" : "0")
             + " x=" + coopui::PanelNum((long long)c.left) + " y=" + coopui::PanelNum((long long)c.top) + " w=" + coopui::PanelNum((long long)c.width)
             + " h=" + coopui::PanelNum((long long)c.height) + " textW=" + coopui::PanelNum((long long)textW) + " | loading screen: " + ls
             + " (ON line " + coopui::PanelNum((long long)g_qnOnLogged) + " of at most " + coopui::PanelNum((long long)kQnOnLogCap) + ")");
}
static int UiQuietBody(const char* text, int on)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    MyGUI::Widget* raw = gui->findWidgetT(std::string(kQnName), false);
    if (on == 0) { if (raw != 0) gui->destroyWidget(raw); UiRectForget(g_rectQuiet); return 1; }
    const int built = (raw == 0) ? 1 : 0;
    if (raw == 0)
    {
        const UiNames& n = NM();
        int vw = 1280, vh = 720;
        MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
        if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
        const int w = coopui::QuietBaseWidth(vw);
        const int h = 44;
        /* T-1390 (F1116): made on "Pointer", the one layer drawn above Kenshi's loading screen ("Top", a shared layer, where a
           raise cannot be relied on) - coopui::QuietLayerAt says why; Info, then Popup, if the layer list has no Pointer. */
        for (int k = 0; k < coopui::kQuietLayerCount && raw == 0; ++k)
        {
            raw = gui->createWidgetT(n.typeWidget, std::string("Kenshi_FloatingPanelThinSkin"), MyGUI::IntCoord((vw - w) / 2, vh / 12, w, h),
                                     MyGUI::Align::Default, std::string(coopui::QuietLayerAt(k)), std::string(kQnName));
            if (raw == 0) { ::InterlockedIncrement64(&g_uiCreateNull); return 0; }
            if (raw->getLayer() == 0) { gui->destroyWidget(raw); raw = 0; }
        }
        if (raw == 0) return 0;
        raw->setNeedMouseFocus(false);
        MyGUI::Widget* tw = Mk(raw, n.typeText, n.skinFlat, 6, 4, w - 12, h - 8, kQnTextName);
        MyGUI::TextBox* tb = (tw != 0) ? tw->castType<MyGUI::TextBox>(false) : 0;
        if (tb == 0) { gui->destroyWidget(raw); return 0; }
        tw->setNeedMouseFocus(false);
        tb->setTextAlign(MyGUI::Align::Center);
        tb->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
    }
    MyGUI::Widget* tw = gui->findWidgetT(std::string(kQnTextName), false);
    MyGUI::TextBox* tb = (tw != 0) ? tw->castType<MyGUI::TextBox>(false) : 0;
    if (tb == 0) return 0;
    tb->setCaption(MyGUI::UString(text));
    int textW = 0;
    {   /* T-1390 fold (review NOTE): the strip is the approved size (30% of the view, at least 360 px) or wider - as wide as its MEASURED
           text (TextBox::getTextSize, virtual - no import) plus the line skin's margins, as the refused-version note is sized (UiRefuseTip
           above); the loading screen's progress words are longer than the connection words and are never clipped. Centred again.
           T-1390 (F1116): measured right after setCaption on every call, the first show included - MyGUI's EditText marks its layout
           out of date at a caption change and lays it out again inside getTextSize (MyGUI_EditText.h mTextOutDate), so it is not
           stale; it is 0 only with no font on the line, which keeps the approved width. textW is logged on the ON line. */
        int vw = 1280;
        MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
        if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0) { vw = vs.width; } }
        const MyGUI::IntSize ts = tb->getTextSize();
        textW = ts.width;
        const MyGUI::IntCoord tr = tb->getTextRegion();
        const int mw = (tr.width > 0 && tr.width <= tw->getWidth()) ? tw->getWidth() - tr.width : 0;
        const int inset = raw->getWidth() - tw->getWidth();   /* the strip's own inset and frame around the line */
        const int want = coopui::QuietStripWidth(vw, ts.width, mw, inset);
        if (want != raw->getWidth())
        {
            raw->setCoord(MyGUI::IntCoord((vw - want) / 2, raw->getTop(), want, raw->getHeight()));
            tw->setSize(MyGUI::IntSize(want - inset, tw->getHeight()));
            UiRectForget(g_rectQuiet);   /* its new rectangle is logged below */
        }
    }
    raw->setVisible(true);
    UiLogRect("quietnotice", raw, g_rectQuiet);   /* ui1: harness screenshots */
    if (built != 0) UiQuietOnLog(gui, raw, textW);
    return 1;
}
static int UiQuietCatching(const char* text, int on)
{
    try { return UiQuietBody(text, on); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiQuietGuarded(const char* text, int on)
{
    __try { return UiQuietCatching(text, on); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiQuietNotice(const char* text, int on) { return UiQuietGuarded(text != 0 ? text : "", on); }
/* T-1390 (owner decision 1730; mock-up build/pages/load-progress-panel-mockup.html) - THE LOADING SCREEN'S PROGRESS PANEL: the words
   (cooppre::PreProgressText) over a bar, in a Kenshi_FloatingPanelSkin panel (the LOADING box's own skin) just above Kenshi's LOADING
   box, centred on it and a little wider (coopui::LoadPanelLayout). The words in Kenshi's floater font, the largest that fits on one
   line (coopui::LoadPanelFontAt). The bar is Kenshi's own progress-bar pair (Kenshi_ProgressBarEmptySkin track, Kenshi_ProgressBarFilledSkin
   fill - Kenshi_ProgressBarFill's parts, kenshi_templates.xml, Read): filled to `fill` percent, a short sliding piece while the size is
   not known (coopui::kLoadFillSliding - moved each frame by UiLoadPanelTick, the drawing only), or hidden while the connection-problem
   words are up (coopui::kLoadFillHidden). Made on Pointer, the one layer drawn above the loading screen's Top (coopui::QuietLayerAt,
   F1116/F1122), taking no mouse. One capped [UI] loadpanel line at its ON and at each bar change of 10 points or more. */
static const char* const kLpName      = "CoopLoadPanel";
static const char* const kLpTextName  = "CoopLoadPanelText";
static const char* const kLpTrackName = "CoopLoadPanelTrack";
static const char* const kLpFillName  = "CoopLoadPanelFill";
static const char* const kLpBelowName = "SwLoadPanelBelow";   /* the line below the bar: made when the words have a second line, hidden when they have none */
static int g_rectLoadPanel[4] = { -1, -1, -1, -1 };
/* the panel's parts, kept from its build to its take-down: the per-frame slide moves the piece through them (no widget search each
   frame); re-checked by name twice a second (UiLoadPanelTickBody), so a panel the game removed is forgotten */
static MyGUI::Widget* g_lpRoot = 0; static MyGUI::Widget* g_lpTrack = 0; static MyGUI::Widget* g_lpFill = 0;
static int g_lpFillNow = coopui::kLoadFillNone, g_lpLoggedFill = coopui::kLoadFillNone, g_lpLogged = 0;
static const int kLpLogCap = 40;
static DWORD g_lpSlideFrom = 0, g_lpCheckedAt = 0;
static int g_lpFontDefH = 0;   /* T-1390 (T2477 look): the words' font's own line height, measured once at the build */
static std::string g_lpWords;   /* the words on the panel now (the uistate line) */
static void UiLoadPanelForget() { g_lpRoot = 0; g_lpTrack = 0; g_lpFill = 0; g_lpFillNow = coopui::kLoadFillNone; g_lpLoggedFill = coopui::kLoadFillNone; g_lpWords.clear(); UiRectForget(g_rectLoadPanel); }
static void UiLoadPanelLog(MyGUI::Gui* gui, MyGUI::Widget* raw, const char* why, const std::string& font)
{
    ++g_lpLogged; g_lpLoggedFill = g_lpFillNow;
    MyGUI::ILayer* ly = raw->getLayer();
    const MyGUI::IntCoord c = raw->getAbsoluteCoord();
    DebugLog(std::string("[UI] loadpanel ") + why + ": layer='" + (ly != 0 ? ly->getName() : std::string("none")) + "' visible=" + (raw->getVisible() ? "1" : "0")
             + " x=" + coopui::PanelNum((long long)c.left) + " y=" + coopui::PanelNum((long long)c.top) + " w=" + coopui::PanelNum((long long)c.width)
             + " h=" + coopui::PanelNum((long long)c.height) + " fill=" + coopui::LoadPanelFillText(g_lpFillNow) + " font=" + font + " words='" + g_lpWords + "'"
             + " | loading screen: " + UiLoadingScreenText(gui)
             + " (line " + coopui::PanelNum((long long)g_lpLogged) + " of at most " + coopui::PanelNum((long long)kLpLogCap) + ")");
}
/* the piece / fill inside the track for g_lpFillNow */
static void UiLoadPanelBar(MyGUI::Widget* track, MyGUI::Widget* fw)
{
    const int tw = track->getWidth(), th = track->getHeight();
    if (g_lpFillNow == coopui::kLoadFillHidden) { track->setVisible(false); return; }
    track->setVisible(true);
    if (g_lpFillNow == coopui::kLoadFillSliding)
    {
        const int pw = coopui::LoadPanelSlidePieceW(tw);
        fw->setCoord(MyGUI::IntCoord(coopui::LoadPanelSlideX(tw, pw, (unsigned int)(DWORD)(::GetTickCount() - g_lpSlideFrom), coopui::kLoadSlideMs), 0, pw, th));
        fw->setVisible(pw > 0);
        return;
    }
    const int w = coopui::LoadPanelFillW(tw, g_lpFillNow);
    fw->setCoord(MyGUI::IntCoord(0, 0, w, th));
    fw->setVisible(w > 0);
}
static int UiLoadPanelBody(const char* text, int fill, int on)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    MyGUI::Widget* raw = gui->findWidgetT(std::string(kLpName), false);
    if (on == 0) { UiLoadPanelForget(); if (raw != 0) gui->destroyWidget(raw); return 1; }
    const UiNames& n = NM();
    const int built = (raw == 0) ? 1 : 0;
    if (raw == 0)
    {
        UiLoadPanelForget();
        for (int k = 0; k < coopui::kQuietLayerCount && raw == 0; ++k)
        {
            raw = gui->createWidgetT(n.typeWidget, std::string("Kenshi_FloatingPanelSkin"), MyGUI::IntCoord(0, 0, 400, 80),
                                     MyGUI::Align::Default, std::string(coopui::QuietLayerAt(k)), std::string(kLpName));
            if (raw == 0) { ::InterlockedIncrement64(&g_uiCreateNull); return 0; }
            if (raw->getLayer() == 0) { gui->destroyWidget(raw); raw = 0; }
        }
        if (raw == 0) return 0;
        raw->setNeedMouseFocus(false);
        /* T-1390 (T2477 look): the words straight on the panel - Kenshi_TextBoxEmptySkin, the LOADING... title's own clear skin
           (Kenshi_LoadingScreen.layout), not the flat text skin's grey strip */
        MyGUI::Widget* tw0 = Mk(raw, n.typeText, "Kenshi_TextBoxEmptySkin", coopui::kLoadPanelPadX, coopui::kLoadPanelPadY, 368, 32, kLpTextName);
        MyGUI::TextBox* tb0 = (tw0 != 0) ? tw0->castType<MyGUI::TextBox>(false) : 0;
        MyGUI::Widget* tr0 = Mk(raw, n.typeWidget, "Kenshi_ProgressBarEmptySkin", coopui::kLoadPanelPadX, 50, 368, coopui::kLoadPanelBarH, kLpTrackName);
        MyGUI::Widget* fw0 = tr0 != 0 ? Mk(tr0, n.typeWidget, "Kenshi_ProgressBarFilledSkin", 0, 0, 0, coopui::kLoadPanelBarH, kLpFillName) : 0;
        if (tb0 == 0 || tr0 == 0 || fw0 == 0) { gui->destroyWidget(raw); return 0; }
        tw0->setNeedMouseFocus(false); tr0->setNeedMouseFocus(false); fw0->setNeedMouseFocus(false);
        tb0->setTextAlign(MyGUI::Align::Center);
        tb0->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));   /* the LOADING... words' colour (Kenshi_LoadingScreen.layout) */
        g_lpSlideFrom = ::GetTickCount();
        g_lpFontDefH = 0;
    }
    MyGUI::Widget* tw = gui->findWidgetT(std::string(kLpTextName), false);
    MyGUI::TextBox* tb = (tw != 0) ? tw->castType<MyGUI::TextBox>(false) : 0;
    MyGUI::Widget* track = gui->findWidgetT(std::string(kLpTrackName), false);
    MyGUI::Widget* fw = gui->findWidgetT(std::string(kLpFillName), false);
    if (tb == 0 || track == 0 || fw == 0) return 0;
    int vw = 1280, vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
    const std::string all(text);
    const size_t lineEnd = all.find('\n');   /* what follows it goes below the bar */
    const bool twoLines = lineEnd != std::string::npos;
    const std::string below = twoLines ? all.substr(lineEnd + 1) : std::string();
    tb->setCaption(MyGUI::UString(all.substr(0, lineEnd)));
    /* T-1390 (T2477 look): Kenshi_FloaterFont_Large (Exo2-SemiBold - the page's 600 weight) drawn at TWICE its own line height (the page's
       ~22 px words at 960 wide; T2477 measured the font's own line at 14 px, about the old strip's), less only if the words would not fit
       on one line in the widest panel (coopui::LoadPanelWordsHeight). The height is set on the text sub-widget (ISubWidgetText::
       setFontHeight, virtual; Kenshi's own layouts set FontHeight too) and measured again (TextBox::getTextSize lays the words out
       again after a caption or height change, MyGUI_EditText.h mTextOutDate). */
    const char* fontName = coopui::LoadPanelFontAt(0);
    tb->setFontName(std::string(fontName));
    MyGUI::ISubWidgetText* st = tw->getSubWidgetText();
    if (st != 0 && g_lpFontDefH > 0) st->setFontHeight(g_lpFontDefH);   /* measured at the font's own height first */
    MyGUI::IntSize ts = tb->getTextSize();
    if (g_lpFontDefH <= 0) g_lpFontDefH = (st != 0 && st->getFontHeight() > 0) ? st->getFontHeight() : ts.height;
    const int wantH = coopui::LoadPanelWordsHeight(vw, g_lpFontDefH, ts.width);
    if (st != 0 && wantH > 0) { st->setFontHeight(wantH); ts = tb->getTextSize(); }
    const std::string font = std::string(fontName) + "@" + coopui::PanelNum((long long)(st != 0 ? st->getFontHeight() : 0)) + "px(own "
                             + coopui::PanelNum((long long)g_lpFontDefH) + ")";
    MyGUI::Widget* bw = gui->findWidgetT(std::string(kLpBelowName), false);
    if (bw == 0 && twoLines)
    {
        bw = Mk(raw, n.typeText, "Kenshi_TextBoxEmptySkin", coopui::kLoadPanelPadX, 76, 368, 32, kLpBelowName);
        MyGUI::TextBox* nb = (bw != 0) ? bw->castType<MyGUI::TextBox>(false) : 0;
        if (nb == 0) bw = 0;   /* the words above the bar and the bar still show */
        else
        {
            bw->setNeedMouseFocus(false);
            nb->setTextAlign(MyGUI::Align::Center);
            nb->setTextColour(MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f));
            nb->setFontName(std::string(fontName));
        }
    }
    if (bw != 0 && twoLines)   /* at the first line's height (it is the shorter one) */
    {
        MyGUI::TextBox* nb = bw->castType<MyGUI::TextBox>(false);
        if (nb != 0) nb->setCaption(MyGUI::UString(below));
        MyGUI::ISubWidgetText* bt = bw->getSubWidgetText();
        if (bt != 0 && wantH > 0) bt->setFontHeight(wantH);
    }
    coopui::LoadPanelBox b = coopui::LoadPanelLayout(vw, vh, ts.width, ts.height > 0 ? ts.height + 4 : 0);
    if (twoLines) { const int by = coopui::LoadPanelAddLine(&b, b.th); if (bw != 0) bw->setCoord(MyGUI::IntCoord(b.tx, by, b.tw, b.th)); }
    if (bw != 0) bw->setVisible(twoLines);
    raw->setCoord(MyGUI::IntCoord(b.x, b.y, b.w, b.h));
    tw->setCoord(MyGUI::IntCoord(b.tx, b.ty, b.tw, b.th));
    track->setCoord(MyGUI::IntCoord(b.bx, b.by, b.bw, b.bh));
    g_lpFillNow = fill;
    g_lpWords = twoLines ? all.substr(0, lineEnd) + (below.empty() ? std::string() : " | " + below) : all;   /* one line in the log and in uistate */
    UiLoadPanelBar(track, fw);
    raw->setVisible(true);
    g_lpRoot = raw; g_lpTrack = track; g_lpFill = fw; g_lpCheckedAt = ::GetTickCount();
    UiLogRect("loadpanel", raw, g_rectLoadPanel);   /* ui1: harness screenshots */
    if (built != 0 ? g_lpLogged < kLpLogCap : coopui::LoadPanelLogDue(fill, g_lpLoggedFill, g_lpLogged, kLpLogCap) != 0)
        UiLoadPanelLog(gui, raw, built != 0 ? "ON" : "bar", font);
    return 1;
}
static int UiLoadPanelCatching(const char* text, int fill, int on)
{
    try { return UiLoadPanelBody(text, fill, on); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiLoadPanelGuarded(const char* text, int fill, int on)
{
    __try { return UiLoadPanelCatching(text, fill, on); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiLoadPanel(const char* text, int fill, int on) { return UiLoadPanelGuarded(text != 0 ? text : "", fill, on); }
/* each held frame: the sliding piece moved to where the time puts it (the drawing only - nothing is decided from it); the kept parts
   re-checked by name twice a second */
static int UiLoadPanelTickBody()
{
    if (g_lpRoot == 0 || g_lpFillNow != coopui::kLoadFillSliding) return 0;
    const DWORD now = ::GetTickCount();
    if ((DWORD)(now - g_lpCheckedAt) >= 500)
    {
        g_lpCheckedAt = now;
        MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
        if (gui == 0 || gui->findWidgetT(std::string(kLpName), false) != g_lpRoot) { UiLoadPanelForget(); return 0; }
    }
    UiLoadPanelBar(g_lpTrack, g_lpFill);
    return 1;
}
static int UiLoadPanelTickCatching()
{
    try { return UiLoadPanelTickBody(); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiLoadPanelTickGuarded()
{
    __try { return UiLoadPanelTickCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiLoadPanelTick() { return UiLoadPanelTickGuarded(); }
/* ui1: the in-world dialog's and notice's rectangles, re-read (the view can be resized while they are up). ui1c: one found
   gone (by name - the game can remove it itself, e.g. a world unload) is forgotten, so a rebuild logs its [UI] rect again. */
static int UiDialogRectBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return 0;
    MyGUI::Widget* w = gui->findWidgetT(std::string(kHlWinName), false);
    if (w != 0) UiLogRect("hostleft", w, g_rectHl); else UiRectForget(g_rectHl);
    w = gui->findWidgetT(std::string(kQnName), false);
    if (w != 0) UiLogRect("quietnotice", w, g_rectQuiet); else UiRectForget(g_rectQuiet);
    return 1;
}
static int UiDialogRectCatching()
{
    try { return UiDialogRectBody(); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiDialogRectGuarded()
{
    __try { return UiDialogRectCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int UiDialogRectPoll() { return UiDialogRectGuarded(); }

/* ==================================================================================================================
   uishot (owner 2026-09-27, option a) - TEST-ONLY `uipreview <what>`: every co-op screen on demand, for the harness's
   `shot <label> dialog`. Each screen is shown through the code that shows it for real, with sample text:
     title (no world running): `panel multiplayer|host|join|newworld|deleteworld|hosting|options|profiles` - the co-op panel,
       opened by setting the panel's own screen state and letting the title tick build it (PanelBuild / PanelPush), through
       each screen's own open code where it has one (PanelIntro, PanelScanWorlds, the New world action, PanelDeletePress,
       PanelHostingOpen, PanelOptOpen, PanelProfOpen); `errorbox` - UiRaiseNotice with a sample CAN'T JOIN sentence.
       An empty worlds / profiles list gets two SAMPLE rows (said only in the log), removed again at `off`.
     in a world: `closed` / `lost` - UiHostLeftShow with the DISCONNECTED / CONNECTION LOST texts (coopown::HostLeftTitle,
       HostLeftSentence); `notice` - UiQuietNotice with coopown::HostQuietLine. store.cpp's host-left state (g_hl) is never
       read or written: nothing pauses, nothing saves. `off` closes the widget and drains the Exit click flag.
   Refused while a real dialog / notice / panel is up, so a preview never takes one over; a new preview while one of ours is up
   takes ours down first (an implied `off` - a request fits five screens in its ten lines). Nothing is pressed: no GO / HOST /
   CREATE / DELETE / Done runs, so nothing is written, started or deleted. Every MyGUI call is behind an SEH frame: the title
   tick's own (UiTitleTickGuarded) or the Ui*Guarded frames below.
   ================================================================================================================== */
static int UiPrevFindBody(const char* name)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return -3;
    return gui->findWidgetT(std::string(name), false) != 0 ? 1 : 0;
}
static int UiPrevFindCatching(const char* name)
{
    try { return UiPrevFindBody(name); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiPrevFindGuarded(const char* name)
{
    __try { return UiPrevFindCatching(name); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
static bool UiPreviewRefuse(const std::string& what, const std::string& why)
{
    DebugLog("[UI] uipreview " + what + " REFUSED - " + why);
    return false;
}
static void UiPreviewSampleWorlds()
{
    if (!g_worlds.empty()) return;
    const long long now = (long long)std::time(0);
    const char* names[2] = { "Sample world", "Sample world 2" };
    for (int i = 0; i < 2; ++i)
    {
        coopworld::WorldRow r;
        r.name = names[i];
        r.folder = coopworld::WorldFolderName(r.name);
        r.lastPlayedUnix = now - 3600LL * (i == 0 ? 2 : 50);
        r.players.push_back("Sample player");
        g_worlds.push_back(r);
        g_worldFresh.push_back(0);
    }
    g_worldSel = g_worlds[0].folder;
    ++g_worldListGen;
    g_uiPrevSampleWorlds = 1;
    DebugLog("[UI] uipreview: no worlds on disk - 2 SAMPLE rows shown ('Sample world', 'Sample world 2'); nothing written");
}
static void UiPreviewSampleProfiles()
{
    if (!g_profList.empty()) return;
    const long long now = (long long)std::time(0);
    StoreProfRow a; a.num = 1; a.name = "Sample profile";   a.faction = "Sample Clan";    a.lastPlayed = now - 7200;
    StoreProfRow b; b.num = 2; b.name = "Sample profile 2"; b.faction = "Sample Traders"; b.lastPlayed = 0;
    g_profList.push_back(a);
    g_profList.push_back(b);
    g_profSel = 1;
    ++g_profListGen;
    g_uiPrevSampleProfs = 1;
    DebugLog("[UI] uipreview: no profiles from a notebook - 2 SAMPLE rows shown ('Sample profile', 'Sample profile 2'); nothing sent");
}
static bool UiPreviewTitle(const std::string& what, const std::string& kind, const std::string& screen)
{
    int scr = -1;
    if (kind == "panel")
    {
        static const char* const names[8] = { "multiplayer", "host", "join", "newworld", "deleteworld", "hosting", "options", "profiles" };
        for (int i = 0; i < 8; ++i) if (screen == names[i]) scr = i;
        if (scr < 0) return UiPreviewRefuse(what, "not a panel screen (multiplayer|host|join|newworld|deleteworld|hosting|options|profiles)");
    }
    else if (!screen.empty()) return UiPreviewRefuse(what, kind + " takes no argument");
    if (kind == "errorbox")
    {
        if (::InterlockedCompareExchange(&g_noticeWanted, 0, 0) != 0) return UiPreviewRefuse(what, "a real error box is up");
        UiRaiseNotice("You could not join this world: the host isn't responding. Check the address and try again.");   /* words1b: the prefix picks CAN'T JOIN */
        g_uiPrevKind = 2;
    }
    else if (kind == "identity1" || kind == "identity2")   /* PP3d: the identity box, buttons that only close it */
    {
        if (::InterlockedCompareExchange(&g_idBoxWanted, 0, 0) != 0) return UiPreviewRefuse(what, "a real identity box is up");
        IdBoxRaise(kind == "identity1" ? 1 : 2, 1);
        g_uiPrevKind = 5;
    }
    else
    {
        if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) != 0) return UiPreviewRefuse(what, "the co-op panel is already open - close it first");
        PanelDefaults();
        g_panelFailStreak = 0;
        g_profDlg = 0;
        g_panelScreen = 0;
        if (scr == 2) { g_panelMode = 1; g_panelScreen = 2; PanelIntro(); }
        else if (scr == 1 || scr == 3 || scr == 4 || scr == 6)
        {
            g_panelMode = 0;
            g_panelScreen = 1;
            PanelIntro();
            PanelScanWorlds();
            UiPreviewSampleWorlds();
            if (scr == 3) UiQueue(kActNewWorld);   /* the New world button's own action, run by the title tick (PanelApply) */
            if (scr == 4) PanelDeletePress();      /* the Delete button's own code: the confirm dialog, nothing deleted */
            if (scr == 6) PanelOptOpen();          /* the Game options button's own code: reads options.txt, writes nothing */
        }
        else if (scr == 5) { g_panelMode = 0; PanelHostingOpen(); }
        else if (scr == 7) { UiPreviewSampleProfiles(); PanelProfOpen(); }
        g_profPushWanted = 1;
        ::InterlockedExchange(&g_panelWanted, 1);
        g_uiPrevKind = 1;
    }
    g_uiPrevWhat = what;
    g_uiPrevPending = 1;
    DebugLog("[UI] uipreview " + what + " - queued for the title tick (nothing pressed, nothing written)");
    return true;
}
static bool UiPreviewWorld(const std::string& what, const std::string& kind)
{
    int r = 0;
    if (kind == "notice")
    {
        const int f = UiPrevFindGuarded(kQnName);
        if (f != 0) return UiPreviewRefuse(what, f == 1 ? "a real connection-problem notice is up" : "the widget lookup failed rc=" + coopui::PanelNum((long long)f));
        UiRectForget(g_rectQuiet);
        r = UiQuietNotice(coopown::HostQuietLine(), 1);
        if (r != 1) { (void)UiQuietNotice("", 0); return UiPreviewRefuse(what, "UiQuietNotice rc=" + coopui::PanelNum((long long)r)); }
        g_uiPrevKind = 4;
    }
    else
    {
        const int f = UiPrevFindGuarded(kHlWinName);
        if (f != 0) return UiPreviewRefuse(what, f == 1 ? "a real host-left dialog is up" : "the widget lookup failed rc=" + coopui::PanelNum((long long)f));
        const int hk = (kind == "lost") ? coopown::kHlLost : coopown::kHlAnnounced;
        const int en = (kind == "lost") ? (coopown::HostLeftButtonEnabled(coopown::kHlSaveNone, false) ? 1 : 0) : 1;
        UiRectForget(g_rectHl);
        r = UiHostLeftShow(coopown::HostLeftTitle(hk), coopown::HostLeftSentence(hk), en);
        if (r != 1) { (void)UiHostLeftClose(); return UiPreviewRefuse(what, "UiHostLeftShow rc=" + coopui::PanelNum((long long)r)); }
        g_uiPrevKind = 3;
    }
    g_uiPrevWhat = what;
    g_uiPrevPending = 0;
    DebugLog("[UI] uipreview " + what + " SHOWN");
    return true;
}
static bool UiPreviewOff()
{
    if (g_uiPrevKind == 0) { DebugLog("[UI] uipreview off - nothing to close"); return true; }
    int r = 1;
    if (g_uiPrevKind == 1) { ::InterlockedExchange(&g_panelWanted, 0); g_panelScreen = 0; g_profDlg = 0; }
    if (g_uiPrevKind == 2) UiClearNotice();
    if (g_uiPrevKind == 3) { r = UiHostLeftClose(); (void)UiHostLeftExitClicked(); }
    if (g_uiPrevKind == 4) r = UiQuietNotice("", 0);
    if (g_uiPrevKind == 5) IdBoxClear();   /* PP3d */
    if (g_uiPrevSampleWorlds != 0) { g_worlds.clear(); g_worldFresh.clear(); g_worldSel.clear(); ++g_worldListGen; g_uiPrevSampleWorlds = 0; }
    if (g_uiPrevSampleProfs != 0) { g_profList.clear(); g_profSel = 0; ++g_profListGen; g_uiPrevSampleProfs = 0; }
    DebugLog("[UI] uipreview off - " + g_uiPrevWhat + " taken down (rc=" + coopui::PanelNum((long long)r) + ")");
    g_uiPrevKind = 0;
    g_uiPrevPending = 0;
    g_uiPrevWhat.clear();
    return true;
}
static bool UiPreviewCommandBody(const std::string& args)
{
    std::istringstream is(args);
    std::string kind, screen, extra;
    is >> kind >> screen >> extra;
    const std::string what = screen.empty() ? kind : kind + " " + screen;
    if (kind.empty() || !extra.empty())
        return UiPreviewRefuse(args, "usage: uipreview panel <screen> | errorbox | identity1 | identity2 | closed | lost | notice | off");
    if (kind == "off") return screen.empty() ? UiPreviewOff() : UiPreviewRefuse(what, "off takes no argument");
    const bool world = GameplayRunning();
    if (kind == "panel" || kind == "errorbox" || kind == "identity1" || kind == "identity2")   /* PP3d: identity1 / identity2 */
    {
        if (world) return UiPreviewRefuse(what, "a title-screen preview while a world is running");
        if (g_uiPrevKind != 0) { DebugLog("[UI] uipreview " + what + " replaces " + g_uiPrevWhat + " (an implied off)"); UiPreviewOff(); }
        return UiPreviewTitle(what, kind, screen);
    }
    if (kind == "closed" || kind == "lost" || kind == "notice")
    {
        if (!screen.empty()) return UiPreviewRefuse(what, kind + " takes no argument");
        if (!world) return UiPreviewRefuse(what, "an in-world preview with no world running");
        if (g_uiPrevKind != 0) { DebugLog("[UI] uipreview " + what + " replaces " + g_uiPrevWhat + " (an implied off)"); UiPreviewOff(); }
        return UiPreviewWorld(what, kind);
    }
    return UiPreviewRefuse(what, "unknown preview (panel <screen> | errorbox | identity1 | identity2 | closed | lost | notice | off)");
}
bool UiPreviewCommand(const std::string& args)
{
    try { return UiPreviewCommandBody(args); }
    catch (...) { DebugLog("[UI] uipreview " + args + " - a C++ exception; nothing more done"); return false; }
}

/* pp1 (player-path-plan section 1a, owner 2026-09-27) - THE TEST-ONLY UI DRIVER: `uiclick`, `uipick`, `uitype`, `uistate`.
   A run that proves a player's path presses the REAL controls the player presses, through their own handlers, and nothing
   else: a click fires the widget's own eventMouseButtonClick delegate (the call MyGUI makes for a mouse click), a pick sets
   the list's selected row and fires its own eventListChangePosition (what MultiListBox does for a clicked row), a type sets
   the box's caption and fires its own eventEditTextChange and eventKeyButtonPressed (T-228: Kenshi's boxes re-check on the key press) - the panel then reads the box through UiTextOf / CfgSanitiseTyped
   on its next mirror, the path every keypress takes. A widget that is hidden or disabled, ITSELF OR ANY PARENT, is REFUSED:
   MyGUI's own pick stops at the first invisible or disabled widget on the way down, so a mouse could not reach it and neither
   may the test. MAIN THREAD (the command channel's tick, the same thread as the title tick and MyGUI's input). No new
   state: the panel's handlers are the two interlocked writes they always were. The name table is pure (common/uidrive.h,
   swept offline). Log lines: `[UI] <verb> <what> FIRED (screen <n>, ...)` / `[UI] <verb> <what> REFUSED - <why>`. */
static bool UiDriveReach(MyGUI::Widget* w, std::string* why, int* visOut, int* enOut)
{
    int vis = 1, en = 1, depth = 0;
    std::string r;
    for (MyGUI::Widget* p = w; p != 0 && depth < 80; p = p->getParent(), ++depth)   /* pp1b: 80 - the engine search goes 64 deep */
    {
        if (vis != 0 && !p->getVisible()) { vis = 0; if (r.empty()) r = (p == w) ? std::string("hidden") : "hidden (its parent '" + p->getName() + "' is hidden)"; }
        if (en != 0 && !p->getEnabled())  { en = 0;  if (r.empty()) r = (p == w) ? std::string("disabled") : "disabled (its parent '" + p->getName() + "' is disabled)"; }
    }
    if (why != 0) *why = r;
    if (visOut != 0) *visOut = vis;
    if (enOut != 0) *enOut = en;
    return vis != 0 && en != 0;
}
/* pp1b (review 2026-09-27, item 4) - one of Kenshi's own widgets by layout suffix (the U3 column's match). Depth-first over
   every root, BOUNDED (64 levels, 20000 widgets - FindByLayoutSuffix's 12 was the title column's slack, not a dialog's), and
   the FIRST REACHABLE match anywhere wins - not the first match of each root; else the first match (with its refusal). */
static void UiDriveEngineWalk(MyGUI::Widget* w, const char* suffix, int depth, int* budget, MyGUI::Widget** hit, MyGUI::Widget** first)
{
    if (w == 0 || *hit != 0 || depth > 64 || *budget <= 0) return;
    --*budget;
    if (NameCarriesLayoutSuffix(w->getName(), suffix))
    {
        if (UiDriveReach(w, 0, 0, 0)) { *hit = w; return; }
        if (*first == 0) *first = w;
    }
    const size_t n = w->getChildCount();
    for (size_t i = 0; i < n && *hit == 0; ++i) UiDriveEngineWalk(w->getChildAt(i), suffix, depth + 1, budget, hit, first);
}
static MyGUI::Widget* UiDriveEngine(MyGUI::Gui* gui, const std::string& suffix, int reachableOnly, std::string* why)
{
    MyGUI::Widget* hit = 0;
    MyGUI::Widget* first = 0;
    int budget = 20000;
    MyGUI::EnumeratorWidgetPtr roots = gui->getEnumerator();
    while (hit == 0 && roots.next()) UiDriveEngineWalk(roots.current(), suffix.c_str(), 0, &budget, &hit, &first);
    if (hit != 0) return hit;
    if (why != 0)
    {
        if (first != 0) UiDriveReach(first, why, 0, 0);
        else *why = std::string("not found (no widget ends in ") + suffix + (budget <= 0 ? " - the 20000-widget search budget was spent)" : ")");
    }
    return reachableOnly != 0 ? 0 : first;
}
/* pp1b: a row with a `caption` presses its widget only while the widget READS it (uidrive.h: `create` is never DELETE WORLD). */
static bool UiDriveCaptionOk(MyGUI::Widget* w, const char* want, std::string* why)
{
    if (want == 0) return true;
    MyGUI::TextBox* tb = w->castType<MyGUI::TextBox>(false);
    const char* cap = (tb != 0) ? tb->getCaption().asUTF8_c_str() : 0;
    if (cap != 0 && std::strcmp(cap, want) == 0) return true;
    if (why != 0) *why = std::string("it reads '") + (cap != 0 ? cap : "") + "', not '" + want + "' (use dlgok for the dialog's confirm, whatever it reads)";
    return false;
}
/* One of OUR widgets by the table's row: w1, or w2 when w1 is not the reachable one (BACK). */
static MyGUI::Widget* UiDriveNamed(MyGUI::Gui* gui, const coopui::UiDriveName* row, int reachableOnly, std::string* why)
{
    if (row == 0) { if (why != 0) *why = "not in the name table"; return 0; }
    const char* names[2] = { row->w1, row->w2 };
    MyGUI::Widget* first = 0;
    std::string firstWhy;
    for (int i = 0; i < 2; ++i)
    {
        if (names[i] == 0) continue;
        MyGUI::Widget* w = gui->findWidgetT(std::string(names[i]), false);
        if (w == 0) continue;
        std::string r;
        if (UiDriveReach(w, &r, 0, 0) && UiDriveCaptionOk(w, row->caption, &r)) return w;
        if (first == 0) { first = w; firstWhy = r; }
    }
    if (why != 0) *why = (first != 0) ? firstWhy : std::string("not found (") + row->w1 + " is not on screen)";
    return reachableOnly != 0 ? 0 : first;
}
static std::string UiDriveScreen()
{
    return coopui::PanelNum((long long)g_panelScreen);
}
static bool UiDriveRefuse(const std::string& verb, const std::string& what, const std::string& why)
{
    DebugLog("[UI] " + verb + " " + what + " REFUSED - " + why);
    return false;
}
/* pp1b (review 2026-09-27, item 2) - WHAT THE MOUSE WOULD HIT, past UiDriveReach (hidden / disabled). A click is REFUSED when
   (a) a MODAL window is up and the target is not inside the TOP modal root: MyGUI's InputManager lets the mouse reach only
   that root's widgets (T-241: the root is read from the private mVectorModalRootWidget, UiTopModalRoot above);
   (b) the target is not the topmost widget at its own centre: LayerManager::getWidgetFromPoint - the pick MyGUI's own
   injectMouseMove makes - must return the target or one of its children. */
/* T-241 (2026-09-29): the TOP modal root, read from InputManager's private mVectorModalRootWidget through the standard
   explicit-instantiation access (legal C++03: an explicit instantiation may name a private member). The headers are the ones
   the game's MyGUIEngine_x64.dll was built from (the mod imports MyGUI from that DLL), so the member is the one the game uses.
   MyGUI routes the mouse only to the LAST root in that vector and its children. */
struct UiModalRootsTag { typedef MyGUI::VectorWidgetPtr MyGUI::InputManager::*type; friend type UiModalRootsGet(UiModalRootsTag); };
template <typename Tag, typename Tag::type M> struct UiRobMember { friend typename Tag::type UiModalRootsGet(Tag) { return M; } };
template struct UiRobMember<UiModalRootsTag, &MyGUI::InputManager::mVectorModalRootWidget>;
static MyGUI::Widget* UiTopModalRoot(MyGUI::InputManager* im)
{
    if (im == 0) return 0;
    const MyGUI::VectorWidgetPtr& v = im->*UiModalRootsGet(UiModalRootsTag());
    return v.empty() ? 0 : v.back();
}
/* T-903: InputManager's private mOldAbsZ (the wheel's last absolute value), by the same access - `uiclick point:` passes it back to
   injectMouseMove so the move carries no wheel turn (MyGUI raises a wheel event for any change of z). Same name, another overload. */
struct UiOldAbsZTag { typedef int MyGUI::InputManager::*type; friend type UiModalRootsGet(UiOldAbsZTag); };
template struct UiRobMember<UiOldAbsZTag, &MyGUI::InputManager::mOldAbsZ>;
/* T-905 / T-903: what a widget the mouse would hit IS - type, box, layer and up to 8 parents (8, so the root window's name shows:
   T1343's RE_Kenshi window sat 4 levels above the cover). " type=... box=l,t wxh layer='...' parents: 'name'(Type) ..." */
static std::string UiDriveHitDesc(MyGUI::Widget* top)
{
    if (top == 0) return std::string();
    const MyGUI::IntCoord tc = top->getAbsoluteCoord();
    std::string s = " type=" + top->getTypeName() + " box=" + coopui::PanelNum((long long)tc.left) + "," + coopui::PanelNum((long long)tc.top) + " "
                    + coopui::PanelNum((long long)tc.width) + "x" + coopui::PanelNum((long long)tc.height)
                    + " layer='" + (top->getLayer() != 0 ? top->getLayer()->getName() : std::string("none")) + "' parents:";
    int pd = 0;
    for (MyGUI::Widget* q = top->getParent(); q != 0 && pd < 8; q = q->getParent(), ++pd)
        s += " '" + q->getName() + "'(" + q->getTypeName() + ")";
    return s;
}
static bool UiDriveMouseReach(MyGUI::Widget* w, std::string* why)
{
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0 && im->isModalAny())
    {
        /* T-241: a click reaches a widget inside the TOP modal root (Kenshi's quit box, for example); any other is refused */
        MyGUI::Widget* root = UiTopModalRoot(im);
        bool inside = false;
        int d = 0;
        for (MyGUI::Widget* p = w; p != 0 && d < 80 && !inside; p = p->getParent(), ++d) inside = (p == root);
        if (root == 0 || !inside)
        {
            if (why != 0) *why = "a modal window is up ('" + (root != 0 ? root->getName() : std::string("unnamed")) + "') and the target is not inside it";
            return false;
        }
    }
    MyGUI::LayerManager* lm = MyGUI::LayerManager::getInstancePtr();
    if (lm == 0) { if (why != 0) *why = "no LayerManager"; return false; }
    const MyGUI::IntCoord c = w->getAbsoluteCoord();
    const int x = c.left + c.width / 2, y = c.top + c.height / 2;
    MyGUI::Widget* top = lm->getWidgetFromPoint(x, y);
    int depth = 0;
    for (MyGUI::Widget* p = top; p != 0 && depth < 80; p = p->getParent(), ++depth)
        if (p == w) return true;
    if (why != 0)
    {
        *why = "covered at its centre (" + coopui::PanelNum((long long)x) + "," + coopui::PanelNum((long long)y) + ") by '"
               + (top != 0 ? top->getName() : std::string("nothing that takes the mouse")) + "'";
        /* T-905 (T1340: covered by an unnamed widget under RE_Kenshi): what covers it - type, box, layer, and up to 8 parents (T-903) */
        *why += UiDriveHitDesc(top);
    }
    return false;
}
/* T-220 - TEST-ONLY `uiclick close` and `uiclick escape`: the panel's two close routes that are not a button of ours (PP6 fold item 1:
   SELECT mode must end on X and Escape too). `close` fires the panel window's OWN eventWindowButtonPressed("close") - the event MyGUI's
   Window raises for a click on Kenshi_WindowCX's X skin button (OnCoopWindowButton). `escape` makes the call the engine's front-end
   ESC arm makes (decomp_82a460, the ESC gate above): TitleScreen::closeTheOtherBits through its hooked entry with the live TitleScreen
   (UiTitleScreenNote) - the answer it gets is logged, and the quit byte that a 0 answer would raise is NEVER raised here. No injected
   input (F010). Each engine call is in its own frame with no C++ object (C2712). */
static void* g_titleSeen = 0;
static DWORD g_titleSeenAtMs = 0;
static int UiEscArmPod(uintptr_t fn, void* title)
{
    __try { return ((bool (*)(::TitleScreen*))fn)((::TitleScreen*)title) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static bool UiDriveWindowClose(MyGUI::Gui* gui, const std::string& name)
{
    std::string why;
    MyGUI::Widget* w = UiDriveNamed(gui, coopui::UiDriveFind(name, coopui::kDriveWindowClose), 1, &why);
    if (w == 0) return UiDriveRefuse("uiclick", name, why);
    MyGUI::Window* win = w->castType<MyGUI::Window>(false);
    if (win == 0) return UiDriveRefuse("uiclick", name, "the panel is not a window");
    if (!UiDriveMouseReach(w, &why)) return UiDriveRefuse("uiclick", name, why);
    const std::string screen = UiDriveScreen();
    win->eventWindowButtonPressed(win, "close");
    DebugLog("[UI] uiclick " + name + " FIRED (screen " + screen + ", the title-bar X: the window's own eventWindowButtonPressed 'close')");
    return true;
}
static bool UiDriveEscape(const std::string& name)
{
    const uintptr_t fn = (uintptr_t)AddrAbs(kMig3CloseTheOtherBits);
    if (fn == 0 || orig_titleCloseOtherBits == 0) return UiDriveRefuse("uiclick", name, "the ESC gate is not installed (TitleScreen::closeTheOtherBits)");
    if (g_titleSeen == 0 || ::GetTickCount() - g_titleSeenAtMs > 2000)
        return UiDriveRefuse("uiclick", name, "no title frame in the last 2 s - Escape in a world is Kenshi's own menu (uimenu ingame)");
    const std::string screen = UiDriveScreen();
    const LONG wanted = ::InterlockedCompareExchange(&g_panelWanted, 0, 0);
    const int rc = UiEscArmPod(fn, g_titleSeen);
    if (rc < 0) { ErrorLog("[UI] uiclick " + name + " - the engine's closeTheOtherBits faulted; nothing more done"); return false; }
    DebugLog("[UI] uiclick " + name + " FIRED (screen " + screen + ", the engine's ESC arm: closeTheOtherBits answered " + coopui::PanelNum((long long)rc)
             + (rc != 0 ? std::string(" - something closed, Kenshi does not quit") : std::string(" - nothing closed: a real Escape here would QUIT Kenshi (the quit byte is not raised by this lever)"))
             + "; the panel was " + (wanted != 0 ? "open" : "closed") + ")");
    return true;
}
/* p47d (owner 938) - `uiclick playerstab`: the tab whose page holds the row's widget (w1), and the tab control holding it, found by
   walking up from w1 (0 = not found, with the reason). */
static MyGUI::TabControl* UiDriveTabOf(MyGUI::Gui* gui, const coopui::UiDriveName* row, MyGUI::TabItem** itemOut, std::string* why)
{
    if (row == 0 || row->w1 == 0) { if (why != 0) *why = "not in the name table"; return 0; }
    MyGUI::Widget* page = gui->findWidgetT(std::string(row->w1), false);
    if (page == 0) { if (why != 0) *why = std::string("not found (") + row->w1 + " is not made - no management window with the tab in it)"; return 0; }
    MyGUI::TabItem* item = 0;
    MyGUI::TabControl* tabs = 0;
    int depth = 0;
    for (MyGUI::Widget* p = page; p != 0 && depth < 80 && tabs == 0; p = p->getParent(), ++depth)
    {
        if (item == 0) item = p->castType<MyGUI::TabItem>(false);
        else tabs = p->castType<MyGUI::TabControl>(false);
    }
    if (item == 0 || tabs == 0) { if (why != 0) *why = std::string(row->w1) + " is not on a tab's page"; return 0; }
    if (itemOut != 0) *itemOut = item;
    return tabs;
}
/* The click a player makes on that tab's button: the tab control's own selection and its own eventTabChangeSelect - what MyGUI's
   TabControl does for a click on one of its tab buttons (a click on the tab already chosen changes nothing, so nothing fires). The tab
   buttons are the control's skin children, out of reach of a name search, so the control itself is checked: visible, enabled (the
   window open) and not covered (no modal box over it). */
static bool UiDriveTabClick(MyGUI::Gui* gui, const std::string& name)
{
    std::string why;
    MyGUI::TabItem* item = 0;
    MyGUI::TabControl* tabs = UiDriveTabOf(gui, coopui::UiDriveFind(name, coopui::kDriveTab), &item, &why);
    if (tabs == 0) return UiDriveRefuse("uiclick", name, why);
    if (!UiDriveReach(tabs, &why, 0, 0)) return UiDriveRefuse("uiclick", name, "the tab control is " + why);
    if (!UiDriveMouseReach(tabs, &why)) return UiDriveRefuse("uiclick", name, why);
    const size_t idx = tabs->findItemIndex(item);
    if (idx == MyGUI::ITEM_NONE) return UiDriveRefuse("uiclick", name, "the tab is not in its control");
    const std::string screen = UiDriveScreen();
    if (tabs->getIndexSelected() == idx)
    {
        DebugLog("[UI] uiclick " + name + " FIRED (screen " + screen + ", tab " + coopui::PanelNum((long long)idx) + " already chosen - a click on it changes nothing)");
        return true;
    }
    tabs->setIndexSelected(idx);
    tabs->eventTabChangeSelect(tabs, idx);
    DebugLog("[UI] uiclick " + name + " FIRED (screen " + screen + ", tab " + coopui::PanelNum((long long)idx) + " of " + coopui::PanelNum((long long)tabs->getItemCount()) + " chosen)");
    return true;
}
/* pp1b (item 3): an accepted engine: click waits here for the tail of the pump (UiDriveEngineClickFlush). */
static std::string g_driveEngineQueued;
/* T-903: a point inside the view (RenderManager's view size - the game window's client area in MyGUI's pixels), else why not. */
static bool UiDrivePointOnScreen(int x, int y, std::string* why)
{
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm == 0) { *why = "no GUI (no RenderManager - no view size)"; return false; }
    const MyGUI::IntSize vs = rm->getViewSize();
    if (x < vs.width && y < vs.height) return true;
    *why = "off screen (the view is " + coopui::PanelNum((long long)vs.width) + "x" + coopui::PanelNum((long long)vs.height) + ")";
    return false;
}
#ifdef SW_DEV_BUILD
/* TEST-ONLY (`buildingclick`, build.cpp), MAIN THREAD: MyGUI's mouse moved to x, y (the wheel unchanged). *w, *h = the screen; *over = the
   widget there that takes the mouse, "" = none. 0 = no GUI, or the point is off the screen */
int UiTestMouseTo(int x, int y, int* w, int* h, std::string* over)
{
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::LayerManager* lm = MyGUI::LayerManager::getInstancePtr();
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    over->clear();
    std::string why;
    if (im == 0 || lm == 0 || rm == 0 || x < 0 || y < 0 || !UiDrivePointOnScreen(x, y, &why)) return 0;
    const MyGUI::IntSize vs = rm->getViewSize();
    *w = vs.width; *h = vs.height;
    MyGUI::Widget* top = lm->getWidgetFromPoint(x, y);
    if (top != 0) *over = top->getName().empty() ? std::string("unnamed") : top->getName();
    const int z = im->*UiModalRootsGet(UiOldAbsZTag());
    im->injectMouseMove(x, y, z);
    return 1;
}
/* T-1224 TEST-ONLY (`handclick`, items.cpp), MAIN THREAD: the same, with everything known about the widget there ("" = none takes the
   mouse) and MyGUI's own mouse focus afterwards: *focus 1 = a window has it (the engine's 'a window is under the mouse' byte) */
int UiHandMouseTo(int x, int y, int* w, int* h, std::string* hit, int* focus)
{
    std::string over;
    *focus = 0;
    hit->clear();
    if (UiTestMouseTo(x, y, w, h, &over) == 0) return 0;
    MyGUI::Widget* const top = MyGUI::LayerManager::getInstancePtr()->getWidgetFromPoint(x, y);
    if (top != 0) *hit = "'" + over + "'" + UiDriveHitDesc(top);
    *focus = (MyGUI::InputManager::getInstancePtr()->getMouseFocusWidget() != 0) ? 1 : 0;
    return 1;
}
/* T-1224 TEST-ONLY: a point no window takes, with 24 pixels free around it; 0 = none on the screen */
int UiHandOpenSpot(int* x, int* y)
{
    MyGUI::LayerManager* lm = MyGUI::LayerManager::getInstancePtr();
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (lm == 0 || rm == 0) return 0;
    const MyGUI::IntSize vs = rm->getViewSize();
    for (int py = vs.height * 3 / 10; py < vs.height * 7 / 10; py += 16)
        for (int px = 40; px < vs.width - 40; px += 16)
        {
            if (lm->getWidgetFromPoint(px, py) != 0 || lm->getWidgetFromPoint(px - 24, py) != 0 || lm->getWidgetFromPoint(px + 24, py) != 0
                || lm->getWidgetFromPoint(px, py - 24) != 0 || lm->getWidgetFromPoint(px, py + 24) != 0) continue;
            *x = px; *y = py;
            return 1;
        }
    return 0;
}
#endif
/* T-903 (T1343) - TEST-ONLY `uiclick point:<x>,<y>`: a REAL mouse click at a screen point, for a window that is neither ours nor an
   engine: layout widget (RE_Kenshi's own settings window over the title, closed by its X). Delivered as the player's mouse is - into
   MyGUI's InputManager: injectMouseMove to the point (the wheel's z unchanged), then injectMousePress and injectMouseRelease with the
   left button - so MyGUI's own pick, modal rule, focus and click run, and whatever handler the hit widget has (ours, Kenshi's or
   another mod's) runs as for a player's click. Queued like an engine: click and fired at the tail of the pump (UiDriveEngineClickFlush,
   MAIN THREAD, after the engine's own update). What the mouse hits is named BEFORE the press by LayerManager::getWidgetFromPoint (the
   pick injectMouseMove makes), with the covered-refusal line's description. This is MyGUI's in-process input, not OS input (F010). */
static bool UiDrivePointFire(const std::string& name)
{
    int x = 0, y = 0;
    if (coopui::UiDrivePointName(name, &x, &y) == 0) return UiDriveRefuse("uiclick", name, "not a point:<x>,<y>");
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::LayerManager* lm = MyGUI::LayerManager::getInstancePtr();
    if (MyGUI::Gui::getInstancePtr() == 0 || im == 0 || lm == 0)
        return UiDriveRefuse("uiclick", name, "no GUI at the end of the frame (Gui / InputManager / LayerManager)");
    std::string why;
    if (!UiDrivePointOnScreen(x, y, &why)) return UiDriveRefuse("uiclick", name, why + " (at the end of the frame)");
    MyGUI::Widget* top = lm->getWidgetFromPoint(x, y);
    std::string hit = "hit '" + (top != 0 ? top->getName() : std::string("nothing that takes the mouse")) + "'" + UiDriveHitDesc(top);
    if (im->isModalAny())
    {
        MyGUI::Widget* root = UiTopModalRoot(im);
        hit += " - a modal window is up ('" + (root != 0 ? root->getName() : std::string("unnamed")) + "'): MyGUI gives the mouse only to it";
    }
    const std::string screen = UiDriveScreen();
    const int z = im->*UiModalRootsGet(UiOldAbsZTag());
    const bool mv = im->injectMouseMove(x, y, z);
    const bool pr = im->injectMousePress(x, y, MyGUI::MouseButton::Left);
    const bool rl = im->injectMouseRelease(x, y, MyGUI::MouseButton::Left);
    DebugLog("[UI] uiclick " + name + " FIRED - " + hit + " (at the end of the frame, screen " + screen + "; MyGUI took the move / press / release: "
             + (mv ? "1" : "0") + "/" + (pr ? "1" : "0") + "/" + (rl ? "1" : "0") + ")");
    return true;
}
/* T-1401 2c (F1287 review) for a screen point: the name of the bug report's SEND / TRY AGAIN the point is on (or inside), else "". */
static std::string UiDrivePointOnSend(int x, int y)
{
    MyGUI::LayerManager* lm = MyGUI::LayerManager::getInstancePtr();
    for (MyGUI::Widget* p = lm != 0 ? lm->getWidgetFromPoint(x, y) : 0; p != 0; p = p->getParent())
        if (p->getName() == coopui::UiDriveFind("bugsend", coopui::kDriveButton)->w1 || p->getName() == coopui::UiDriveFind("bugretry", coopui::kDriveButton)->w1)
            return p->getName();
    return std::string();
}
/* T-1622 (owner 2150) - TEST-ONLY `uiclick drag:<x1>,<y1>,<x2>,<y2>`: a REAL mouse drag, delivered as `point:` delivers a click - into
   MyGUI's InputManager: a move to x1,y1 (the wheel's z unchanged), the left button pressed there, coopui::kDriveDragMoves moves in even
   steps to x2,y2 with the button held (MyGUI keeps the mouse on the pressed widget and raises its eventMouseDrag on each), then the
   release at x2,y2. Queued like `point:` and fired at the tail of the pump (UiDriveEngineClickFlush, MAIN THREAD), all in one frame,
   so a widget that sizes itself in its own tick (the REPORT A BUG grip's GripTick) sees the press, the last place and the release.
   The log line names what the mouse hit at the press, the widget holding the mouse before the release, and what lies under the
   release point. MyGUI's in-process input, not OS input (F010). */
static bool UiDriveDragFire(const std::string& name)
{
    int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    if (coopui::UiDriveDragName(name, &x1, &y1, &x2, &y2) == 0) return UiDriveRefuse("uiclick", name, "not a drag:<x1>,<y1>,<x2>,<y2>");
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::LayerManager* lm = MyGUI::LayerManager::getInstancePtr();
    if (MyGUI::Gui::getInstancePtr() == 0 || im == 0 || lm == 0)
        return UiDriveRefuse("uiclick", name, "no GUI at the end of the frame (Gui / InputManager / LayerManager)");
    std::string why;
    if (!UiDrivePointOnScreen(x1, y1, &why) || !UiDrivePointOnScreen(x2, y2, &why)) return UiDriveRefuse("uiclick", name, why + " (at the end of the frame)");
    if (ConfigBugRelay() == 0)
    {
        const std::string s1 = UiDrivePointOnSend(x1, y1), s2 = UiDrivePointOnSend(x2, y2);
        if (!s1.empty() || !s2.empty())
            return UiDriveRefuse("uiclick", name, "a point is on the bug report's " + (s1.empty() ? s2 : s1) + ", which would send to the REAL report service (it posts to Discord): this game's cfg has no TEST-ONLY bugrelay=test / test503 / test404 (at the end of the frame)");
    }
    MyGUI::Widget* top = lm->getWidgetFromPoint(x1, y1);
    std::string pressHit = "'" + (top != 0 ? top->getName() : std::string("nothing that takes the mouse")) + "'" + UiDriveHitDesc(top);
    if (im->isModalAny())
    {
        MyGUI::Widget* root = UiTopModalRoot(im);
        pressHit += " - a modal window is up ('" + (root != 0 ? root->getName() : std::string("unnamed")) + "'): MyGUI gives the mouse only to it";
    }
    const std::string screen = UiDriveScreen();
    const int z = im->*UiModalRootsGet(UiOldAbsZTag());
    const bool mv = im->injectMouseMove(x1, y1, z);
    const bool pr = im->injectMousePress(x1, y1, MyGUI::MouseButton::Left);
    int took = 0;
    for (int k = 1; k <= coopui::kDriveDragMoves; ++k)
    {
        int x = x2, y = y2;
        coopui::UiDriveDragStep(x1, y1, x2, y2, k, coopui::kDriveDragMoves, &x, &y);
        if (im->injectMouseMove(x, y, z)) ++took;
    }
    MyGUI::Widget* held = im->getMouseFocusWidget();
    MyGUI::Widget* under = lm->getWidgetFromPoint(x2, y2);
    const std::string heldName = held != 0 ? "'" + held->getName() + "'" : std::string("none");
    const std::string underName = "'" + (under != 0 ? under->getName() : std::string("nothing that takes the mouse")) + "'" + UiDriveHitDesc(under);
    const bool rl = im->injectMouseRelease(x2, y2, MyGUI::MouseButton::Left);
    DebugLog("[UI] uiclick " + name + " FIRED - pressed on " + pressHit + "; at the release the mouse was held by " + heldName + ", over " + underName
             + " (" + coopui::PanelNum((long long)coopui::kDriveDragMoves) + " moves with the button held; at the end of the frame, screen " + screen
             + "; MyGUI took the move / press / held moves / release: " + (mv ? "1" : "0") + "/" + (pr ? "1" : "0") + "/"
             + coopui::PanelNum((long long)took) + " of " + coopui::PanelNum((long long)coopui::kDriveDragMoves) + "/" + (rl ? "1" : "0") + ")");
    return true;
}
/* T-906 (T1348 / T1349) - TEST-ONLY `uiclick closewindow:<LayoutSuffix>`: Kenshi's management window (opened by the map button for
   the PLAYERS tab) stays over the in-game menu's EXIT GAME, and a second map-button press only switches its tab; a player closes it
   with its X. This finds the engine widget whose name ends in _<LayoutSuffix> (UiDriveEngine, the engine: match - the reachable
   match first, else the first), walks up to its nearest MyGUI::Window, and fires that window's OWN eventWindowButtonPressed("close")
   - the event MyGUI's Window raises for a click on its X skin button, as T-220's `uiclick close` does for our panel. Refused when
   there is no such widget, no Window above it, the window is not visible, or a modal window is up that the window is not inside.
   Queued like an engine: click and fired at the tail of the pump (an engine handler runs there, not mid-frame inside our hook);
   the window's visibility is read right after the event and again at the next pump (g_closeWinRecheck). No injected input. */
static std::string g_closeWinRecheck;   /* the last fired closewindow: name, re-read once at the next pump */
static MyGUI::Window* UiDriveWindowOf(MyGUI::Gui* gui, const std::string& suffix, std::string* why)
{
    std::string r;
    MyGUI::Widget* w = UiDriveEngine(gui, suffix, 0, &r);
    if (w == 0) { if (why != 0) *why = "no such widget - " + r; return 0; }
    int depth = 0;
    for (MyGUI::Widget* p = w; p != 0 && depth < 80; p = p->getParent(), ++depth)
    {
        MyGUI::Window* win = p->castType<MyGUI::Window>(false);
        if (win != 0) return win;
    }
    if (why != 0) *why = "no window ancestor - '" + w->getName() + "' is not inside a MyGUI Window:" + UiDriveHitDesc(w);
    return 0;
}
/* The checks before the event (found, a window, visible, not shut out by a modal window); the window, or 0 with the reason. */
static MyGUI::Window* UiDriveCloseWindowCheck(MyGUI::Gui* gui, const std::string& name, std::string* why)
{
    std::string suffix;
    if (coopui::UiDriveCloseWindowName(name, &suffix) == 0) { *why = "not a closewindow:<LayoutSuffix>"; return 0; }
    MyGUI::Window* win = UiDriveWindowOf(gui, suffix, why);
    if (win == 0) return 0;
    int vis = 0;
    std::string r;
    UiDriveReach(win, &r, &vis, 0);
    if (vis == 0) { *why = "not visible - the window '" + win->getName() + "' (" + win->getTypeName() + ") is " + r; return 0; }
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0 && im->isModalAny())
    {
        MyGUI::Widget* root = UiTopModalRoot(im);
        bool inside = false;
        int d = 0;
        for (MyGUI::Widget* p = win; p != 0 && d < 80 && !inside; p = p->getParent(), ++d) inside = (p == root);
        if (root == 0 || !inside)
        {
            *why = "a modal window is up ('" + (root != 0 ? root->getName() : std::string("unnamed")) + "') and the window '" + win->getName() + "' is not inside it";
            return 0;
        }
    }
    return win;
}
static bool UiDriveCloseWindowFire(const std::string& name)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return UiDriveRefuse("uiclick", name, "no GUI at the end of the frame");
    std::string why, suffix;
    MyGUI::Window* win = UiDriveCloseWindowCheck(gui, name, &why);
    if (win == 0) return UiDriveRefuse("uiclick", name, why + " (at the end of the frame)");
    coopui::UiDriveCloseWindowName(name, &suffix);
    const std::string wname = win->getName();       /* read BEFORE the event: the handler may destroy the window */
    const std::string wtype = win->getTypeName();
    const std::string screen = UiDriveScreen();
    win->eventWindowButtonPressed(win, "close");
    /* after: found AGAIN from the live tree (never through `win`, which the handler may have destroyed) */
    std::string after = "gone";
    MyGUI::Window* again = UiDriveWindowOf(gui, suffix, 0);
    if (again != 0 && again == win)
    {
        int vis = 0;
        UiDriveReach(again, 0, &vis, 0);
        after = vis != 0 ? "1" : "0";
    }
    else if (again != 0) after = "gone (the widget now sits in another window '" + again->getName() + "')";
    DebugLog("[UI] uiclick " + name + " FIRED - window '" + wname + "' (" + wtype + ") visible before=1 after=" + after
             + " (read right after the window's own eventWindowButtonPressed 'close', at the end of the frame, screen " + screen + "; read again at the next pump)");
    g_closeWinRecheck = name;
    return true;
}
/* The next pump's second read of the window a closewindow: fired on - says whether the engine hid it later. */
static void UiDriveCloseWindowRecheck()
{
    if (g_closeWinRecheck.empty()) return;
    const std::string name = g_closeWinRecheck;
    g_closeWinRecheck.clear();
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    std::string suffix;
    if (gui == 0 || coopui::UiDriveCloseWindowName(name, &suffix) == 0) return;
    MyGUI::Window* win = UiDriveWindowOf(gui, suffix, 0);
    int vis = 0;
    if (win != 0) UiDriveReach(win, 0, &vis, 0);
    DebugLog("[UI] uiclick " + name + " NEXT PUMP - window " + (win != 0 ? "'" + win->getName() + "' (" + win->getTypeName() + ") visible=" + (vis != 0 ? "1" : "0")
             : std::string("gone (no Window above the widget, or no such widget)")));
}
static bool UiDriveClick(MyGUI::Gui* gui, const std::string& name)
{
    if (coopui::UiDriveSendsReport(name) != 0 && ConfigBugRelay() == 0)   /* T-1401 2c (F1287 review): never the real report service */
        return UiDriveRefuse("uiclick", name, "it would send a bug report to the REAL report service (it posts to Discord): this game's cfg has no TEST-ONLY bugrelay=test / test503 / test404");
    if (coopui::UiDriveFind(name, coopui::kDriveWindowClose) != 0) return UiDriveWindowClose(gui, name);   /* T-220 */
    if (coopui::UiDriveFind(name, coopui::kDriveEscape) != 0) return UiDriveEscape(name);                  /* T-220 */
    if (coopui::UiDriveFind(name, coopui::kDriveTab) != 0) return UiDriveTabClick(gui, name);              /* p47d */
    if (coopui::UiDriveCloseWindowLike(name) != 0)   /* T-906: checked now, fired at the tail of the pump (checked again there) */
    {
        std::string cwhy;
        MyGUI::Window* win = UiDriveCloseWindowCheck(gui, name, &cwhy);
        if (win == 0) return UiDriveRefuse("uiclick", name, cwhy);
        if (!g_driveEngineQueued.empty()) return UiDriveRefuse("uiclick", name, "an engine click is already queued (" + g_driveEngineQueued + ")");
        g_driveEngineQueued = name;
        DebugLog("[UI] uiclick " + name + " QUEUED (screen " + UiDriveScreen() + ", window '" + win->getName() + "' (" + win->getTypeName()
                 + ")) - its own 'close' event fires at the end of this frame");
        return true;
    }
    if (coopui::UiDrivePointLike(name) != 0)   /* T-903: checked now (shape, on screen), fired at the tail of the pump */
    {
        int x = 0, y = 0;
        std::string pwhy;
        if (coopui::UiDrivePointName(name, &x, &y) == 0) return UiDriveRefuse("uiclick", name, "not a point:<x>,<y>");
        if (!UiDrivePointOnScreen(x, y, &pwhy)) return UiDriveRefuse("uiclick", name, pwhy);
        if (ConfigBugRelay() == 0)   /* T-1401 2c (F1287 review): a point on SEND / TRY AGAIN is refused as `uiclick bugsend` is */
        {
            MyGUI::LayerManager* lm = MyGUI::LayerManager::getInstancePtr();
            for (MyGUI::Widget* p = lm != 0 ? lm->getWidgetFromPoint(x, y) : 0; p != 0; p = p->getParent())
                if (p->getName() == coopui::UiDriveFind("bugsend", coopui::kDriveButton)->w1 || p->getName() == coopui::UiDriveFind("bugretry", coopui::kDriveButton)->w1)
                    return UiDriveRefuse("uiclick", name, "that point is on the bug report's " + p->getName() + ", which would send to the REAL report service (it posts to Discord): this game's cfg has no TEST-ONLY bugrelay=test / test503 / test404");
        }
        if (!g_driveEngineQueued.empty()) return UiDriveRefuse("uiclick", name, "an engine click is already queued (" + g_driveEngineQueued + ")");
        g_driveEngineQueued = name;
        DebugLog("[UI] uiclick " + name + " QUEUED (screen " + UiDriveScreen() + ") - the mouse click fires at the end of this frame");
        return true;
    }
    if (coopui::UiDriveDragLike(name) != 0)   /* T-1622: checked now (shape, on screen, not on SEND), fired at the tail of the pump */
    {
        int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        std::string dwhy;
        if (coopui::UiDriveDragName(name, &x1, &y1, &x2, &y2) == 0) return UiDriveRefuse("uiclick", name, "not a drag:<x1>,<y1>,<x2>,<y2>");
        if (!UiDrivePointOnScreen(x1, y1, &dwhy) || !UiDrivePointOnScreen(x2, y2, &dwhy)) return UiDriveRefuse("uiclick", name, dwhy);
        if (ConfigBugRelay() == 0)   /* T-1401 2c (F1287 review): a drag that starts or ends on SEND / TRY AGAIN, as `uiclick bugsend` */
        {
            const std::string s1 = UiDrivePointOnSend(x1, y1), s2 = UiDrivePointOnSend(x2, y2);
            if (!s1.empty() || !s2.empty())
                return UiDriveRefuse("uiclick", name, "a point is on the bug report's " + (s1.empty() ? s2 : s1) + ", which would send to the REAL report service (it posts to Discord): this game's cfg has no TEST-ONLY bugrelay=test / test503 / test404");
        }
        if (!g_driveEngineQueued.empty()) return UiDriveRefuse("uiclick", name, "an engine click is already queued (" + g_driveEngineQueued + ")");
        g_driveEngineQueued = name;
        DebugLog("[UI] uiclick " + name + " QUEUED (screen " + UiDriveScreen() + ") - the mouse drag fires at the end of this frame");
        return true;
    }
    std::string why, suffix;
    const int engine = coopui::UiDriveEngineName(name, &suffix);
    MyGUI::Widget* w = (engine != 0)
        ? UiDriveEngine(gui, suffix, 1, &why)
        : UiDriveNamed(gui, coopui::UiDriveFind(name, coopui::kDriveButton), 1, &why);
    if (w == 0) return UiDriveRefuse("uiclick", name, why);
    if (!UiDriveMouseReach(w, &why)) return UiDriveRefuse("uiclick", name, why);
    const std::string widget = w->getName();   /* read BEFORE the click: an engine handler may destroy the widget */
    const std::string screen = UiDriveScreen();
    if (engine != 0)
    {
        /* pp1b (review item 3): an ENGINE handler does not run here, mid-frame inside our hook; it is queued and fired at the tail
           of this pump (after the engine's own update), and the status says `ok uiclick` first - the quitmenu shape. */
        if (!g_driveEngineQueued.empty()) return UiDriveRefuse("uiclick", name, "an engine click is already queued (" + g_driveEngineQueued + ")");
        g_driveEngineQueued = name;
        DebugLog("[UI] uiclick " + name + " QUEUED (screen " + screen + ", widget " + widget + ") - it fires at the end of this frame");
        return true;
    }
    if (coopui::UiDriveSendsLine(name) != 0)   /* the Enter in a typing line */
    {
        MyGUI::EditBox* line = w->castType<MyGUI::EditBox>(false);
        if (line == 0) return UiDriveRefuse("uiclick", name, "the widget is not a text box");
        line->eventEditSelectAccept(line);
    }
    else w->eventMouseButtonClick(w);
    DebugLog("[UI] uiclick " + name + " FIRED (screen " + screen + ", widget " + widget + ")");
    return true;
}
/* The queued engine click, found AGAIN (the engine's update may have rebuilt the screen) and checked again before it fires. */
static bool UiDriveEngineClickFire(const std::string& name)
{
    if (coopui::UiDrivePointLike(name) != 0) return UiDrivePointFire(name);   /* T-903: the queued screen-point click */
    if (coopui::UiDriveDragLike(name) != 0) return UiDriveDragFire(name);     /* T-1622: the queued screen drag */
    if (coopui::UiDriveCloseWindowLike(name) != 0) return UiDriveCloseWindowFire(name);   /* T-906: the queued window close */
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return UiDriveRefuse("uiclick", name, "no GUI at the end of the frame");
    std::string why, suffix;
    if (coopui::UiDriveEngineName(name, &suffix) == 0) return UiDriveRefuse("uiclick", name, "not an engine name");
    MyGUI::Widget* w = UiDriveEngine(gui, suffix, 1, &why);
    if (w == 0) return UiDriveRefuse("uiclick", name, why + " (at the end of the frame)");
    if (!UiDriveMouseReach(w, &why)) return UiDriveRefuse("uiclick", name, why + " (at the end of the frame)");
    const std::string widget = w->getName();
    const std::string screen = UiDriveScreen();
    w->eventMouseButtonClick(w);
    DebugLog("[UI] uiclick " + name + " FIRED at the end of the frame (screen " + screen + ", widget " + widget + ")");
    return true;
}
static bool UiDrivePick(MyGUI::Gui* gui, const std::string& list, const std::string& text)
{
    const std::string what = list + " '" + text + "'";
    std::string why;
    MyGUI::Widget* w = UiDriveNamed(gui, coopui::UiDriveFind(list, coopui::kDriveList), 1, &why);
    if (w == 0) return UiDriveRefuse("uipick", what, why);
    MyGUI::MultiListBox* m = w->castType<MyGUI::MultiListBox>(false);
    if (m == 0) return UiDriveRefuse("uipick", what, "the widget is not a list");
    /* p47d: the PLAYERS table is in Kenshi's management window, where a box can lie over it - refused when covered, as a click */
    const bool players = (list == "players");
    if (players && !UiDriveMouseReach(w, &why)) return UiDriveRefuse("uipick", what, why);
    const size_t count = m->getItemCount();
    size_t row = MyGUI::ITEM_NONE;
    int slot = -1;
    if (players && coopui::UiDrivePickSlot(text, &slot) != 0)
    {
        const int r = PlayersTabRowOfSlot(slot);   /* the table's own row for that slot, as it was last filled */
        if (r >= 0 && (size_t)r < count) row = (size_t)r;
    }
    else
        for (size_t i = 0; i < count && row == MyGUI::ITEM_NONE; ++i)
        {
            const char* p = m->getItemNameAt(i).asUTF8_c_str();   /* the row's first column, as the player reads it */
            if (p != 0 && (text == p || (players && text == coopui::UiDrivePlainText(p)))) row = i;   /* p47d: PLAYERS' names are coloured */
        }
    if (row == MyGUI::ITEM_NONE) return UiDriveRefuse("uipick", what, "no such row (" + coopui::PanelNum((long long)count) + " rows)");
    const std::string screen = UiDriveScreen();
    m->setIndexSelected(row);
    m->eventListChangePosition(m, row);
    DebugLog("[UI] uipick " + what + " FIRED (screen " + screen + ", row " + coopui::PanelNum((long long)row) + " of " + coopui::PanelNum((long long)count) + ")");
    return true;
}
/* T-1622 (owner 2149) - TEST-ONLY `uitype bugtext fill:<n>`: the box emptied (its text set to nothing and its text-change raised, as
   a player clearing it), given the key focus (as a player's click on it), its caret put at the start, then coopui::UiDriveFillText(n)
   KEYED in one character at a time through MyGUI's InputManager - injectKeyPress with the character (Return for a line break, which a
   multi-line box takes as a new line) and injectKeyRelease, so no key is left held to repeat - as a player's keystrokes reach the
   box: MyGUI's own key handler puts each character in, under the box's own length limit (setMaxTextLength), and raises the box's
   events. Then the box's length is READ and logged, with its limit. MyGUI's in-process input, not OS input (F010). */
static bool UiDriveFillKeys(MyGUI::EditBox* e, const std::string& field, int n)
{
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im == 0) return UiDriveRefuse("uitype", field + " fill:" + coopui::PanelNum((long long)n), "no InputManager");
    const std::string screen = UiDriveScreen();
    e->setCaption(MyGUI::UString(""));
    e->eventEditTextChange(e);
    im->setKeyFocusWidget(e);
    if (im->getKeyFocusWidget() != e)
        return UiDriveRefuse("uitype", field + " fill:" + coopui::PanelNum((long long)n), "the box did not take the key focus (the box was emptied)");
    e->setTextCursor(0);
    const std::string s = coopui::UiDriveFillText(n);
    const DWORD t0 = ::GetTickCount();
    size_t took = 0, breaks = 0;
    for (size_t i = 0; i < s.size(); ++i)
    {
        const bool nl = (s[i] == '\n');
        const MyGUI::KeyCode key = nl ? MyGUI::KeyCode::Return : MyGUI::KeyCode::None;
        if (im->injectKeyPress(key, nl ? 0 : (MyGUI::Char)(unsigned char)s[i])) ++took;
        im->injectKeyRelease(key);
        if (nl) ++breaks;
    }
    const DWORD ms = ::GetTickCount() - t0;
    DebugLog("[UI] uitype " + field + " fill:" + coopui::PanelNum((long long)n) + " FIRED (screen " + screen + ", the box emptied, then "
             + coopui::PanelNum((long long)s.size()) + " characters of numbered lines (" + coopui::PanelNum((long long)breaks)
             + " line breaks) keyed into it as a player's keystrokes, " + coopui::PanelNum((long long)took) + " key presses taken, in "
             + coopui::PanelNum((long long)ms) + " ms) - the box now holds " + coopui::PanelNum((long long)e->getTextLength())
             + " characters (its limit " + coopui::PanelNum((long long)e->getMaxTextLength()) + ")");
    return true;
}
static bool UiDriveType(MyGUI::Gui* gui, const std::string& field, const std::string& text)
{
    std::string why, suffix;
    MyGUI::Widget* w = coopui::UiDriveEngineName(field, &suffix)
        ? UiDriveEngine(gui, suffix, 1, &why)
        : UiDriveNamed(gui, coopui::UiDriveFind(field, coopui::kDriveEdit), 1, &why);
    if (w == 0) return UiDriveRefuse("uitype", field, why);
    MyGUI::EditBox* e = w->castType<MyGUI::EditBox>(false);
    if (e == 0) return UiDriveRefuse("uitype", field, "the widget is not a text box");
    int fillN = 0;
    if (coopui::UiDriveFillCount(field, text, &fillN) != 0) return UiDriveFillKeys(e, field, fillN);   /* T-1622 */
    const std::string screen = UiDriveScreen();
    e->setCaption(MyGUI::UString(text.c_str()));
    e->eventEditTextChange(e);
    /* T-228 (2026-09-29 read, decomp_481660/47a740): Kenshi's own boxes re-check on the KEY-PRESS event, not the text change - the
       Save window's name box enables SAVE only in its key handler 0x47a740 (SaveButton->setEnabled(!caption.empty())). A player's
       keystroke fires both events (MyGUI puts the character in, then fires the key press), so the lever fires both. Character 0 is
       not one of the handler's forbidden characters, so nothing is deleted; the mod's own panel key handler sits on its window, not
       on the box, and is not reached. */
    e->eventKeyButtonPressed(e, MyGUI::KeyCode::None, 0);
    DebugLog("[UI] uitype " + field + " FIRED (screen " + screen + ", '" + (coopui::UiDriveTypedHidden(field) != 0 ? std::string("<hidden>") : text) + "' - the text change and a key press, as a player's keystroke fires them; the panel reads it through UiTextOf / CfgSanitiseTyped)");
    return true;
}
/* T-368 - TEST-ONLY `renamemyfaction tab <name>`: what a player's Enter in the FACTION tab's name box does. Kenshi's overview window
   (Kenshi_OverviewWindow.layout) holds that box as FactionNameText; its FactionsScreen handler (0x491940) is bound to the box's
   eventEditSelectAccept (+0x4B8, read from the binding at 0x493AB7). The lever puts the name in the box and raises that event, so the
   engine's own handler runs - through the mod's check (playerfaction.cpp detour_factionNameEdited) - whether or not the window is open.
   No injected input (F010). */
bool UiFactionTabRename(const std::string& name)
{
    try
    {
        MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
        if (gui == 0) return UiDriveRefuse("renamemyfaction tab", name, "no GUI yet");
        std::string why;
        MyGUI::Widget* w = UiDriveEngine(gui, "FactionNameText", 0, &why);
        if (w == 0) return UiDriveRefuse("renamemyfaction tab", name, why);
        MyGUI::EditBox* e = w->castType<MyGUI::EditBox>(false);
        if (e == 0) return UiDriveRefuse("renamemyfaction tab", name, "the widget is not a text box");
        const std::string widget = w->getName();
        e->setCaption(MyGUI::UString(name.c_str()));
        e->eventEditSelectAccept(e);
        const char* now = e->getCaption().asUTF8_c_str();
        DebugLog("[UI] renamemyfaction tab '" + name + "' FIRED (the FACTION tab's name box " + widget + ": its text set and its Enter raised; the box reads '"
                 + std::string(now != 0 ? now : "") + "' after the engine's handler)");
        return true;
    }
    catch (...) { DebugLog("[UI] renamemyfaction tab '" + name + "' - a C++ exception; nothing more done"); return false; }
}
/* THE FACTION TAB'S NAME BOX, KEPT: the engine's FACTION screen builder (0x493550, hooked in playerfaction.cpp) puts the box at
   screen+0x48 and fills it once; its hook, and the FACTION tab's handler (whose call proves the screen alive), hand the box here. The
   screen can go away without a call this code sees, and a freed box's memory can still hold its old contents, so before each use the
   kept box must be reachable from the GUI's roots (a bounded walk like the search's, comparing addresses only: nothing of the kept box
   is read until it is found there), carry the layout name FactionNameText and be a text box; else it is dropped. A world torn down
   drops it (team.cpp's TeamTabForget). With no kept box the box is found by the bounded search: always with no builder row; with the
   builder hooked (set when the hook is installed) once after the kept box was dropped or a world torn down, and never before the
   builder's first call (there is no FACTION screen to find). After that one search the next box comes from the builder or the
   FACTION tab's handler, so no tick walks the widgets again and again. The box that search found is used while it stays live (the
   same checks as the kept box), so a FACTION screen that outlived a world keeps its box without a new search; it is never counted
   as the screen's own (it may be a second FactionNameText). */
static void* g_facBox = 0;
static void* g_facBoxFound = 0;
static bool g_facBoxHooked = false, g_facBoxSearchOwed = false;
static long long g_facBoxKept = 0, g_facBoxDropped = 0;
static bool UiFacBoxPlaus(const void* p) { return p != 0 && (unsigned long long)p > 0x10000ull && (unsigned long long)p < 0x00007FFFFFFFFFFFull; }
void UiFactionTabBoxHooked() { g_facBoxHooked = true; }
/* true = a box not kept before */
bool UiFactionTabBoxMade(void* box)
{
    void* const was = g_facBox;
    g_facBox = UiFacBoxPlaus(box) ? box : 0;
    if (g_facBox != 0) { ++g_facBoxKept; g_facBoxSearchOwed = false; g_facBoxFound = 0; }
    return g_facBox != 0 && g_facBox != was;
}
void UiFactionTabBoxForget() { if (g_facBox != 0 || g_facBoxFound != 0) g_facBoxSearchOwed = true; g_facBox = 0; g_facBoxFound = 0; }
static void UiFacBoxDrop() { g_facBox = 0; ++g_facBoxDropped; g_facBoxSearchOwed = true; }
/* the kept box among the live widgets: depth-first over every root, bounded as UiDriveEngineWalk (64 levels, 20000 widgets) */
static void UiFacBoxWalk(MyGUI::Widget* w, const MyGUI::Widget* target, int depth, int* budget, bool* hit)
{
    if (w == 0 || *hit || depth > 64 || *budget <= 0) return;
    --*budget;
    if (w == target) { *hit = true; return; }
    const size_t n = w->getChildCount();
    for (size_t i = 0; i < n && !*hit; ++i) UiFacBoxWalk(w->getChildAt(i), target, depth + 1, budget, hit);
}
static bool UiFacBoxReachable(MyGUI::Gui* gui, const MyGUI::Widget* target)
{
    bool hit = false;
    int budget = 20000;
    MyGUI::EnumeratorWidgetPtr roots = gui->getEnumerator();
    while (!hit && roots.next()) UiFacBoxWalk(roots.current(), target, 0, &budget, &hit);
    return hit;
}
/* the box (kept, or searched), 0 = none; *why says why none; *wait = none until the builder or the FACTION tab's handler hands one;
   *kept = the box is the kept one (the screen's own), not one the search found. spend = this use takes the one search owed after a
   drop or a teardown (a read-only look searches without taking it). C++ exceptions are the caller's. */
static MyGUI::EditBox* UiFactionTabBox(std::string* why, bool* wait, bool* kept, bool spend)
{
    if (wait != 0) *wait = false;
    if (kept != 0) *kept = false;
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) { if (why != 0) *why = "no GUI yet"; return 0; }
    if (g_facBox != 0)
    {
        MyGUI::Widget* k = static_cast<MyGUI::Widget*>(static_cast<MyGUI::EditBox*>(g_facBox));
        MyGUI::EditBox* ke = UiFacBoxReachable(gui, k) && NameCarriesLayoutSuffix(k->getName(), "FactionNameText") ? k->castType<MyGUI::EditBox>(false) : 0;
        if (ke != 0) { if (kept != 0) *kept = true; return ke; }
        UiFacBoxDrop();   /* gone with its screen, or not the FACTION tab's name box any more: one search below */
    }
    if (g_facBoxFound != 0)
    {   /* the box the one search found, while it is still live */
        MyGUI::Widget* f = static_cast<MyGUI::Widget*>(static_cast<MyGUI::EditBox*>(g_facBoxFound));
        MyGUI::EditBox* fe = UiFacBoxReachable(gui, f) && NameCarriesLayoutSuffix(f->getName(), "FactionNameText") ? f->castType<MyGUI::EditBox>(false) : 0;
        if (fe != 0) return fe;
        g_facBoxFound = 0;
    }
    if (g_facBoxHooked && !g_facBoxSearchOwed)
    {
        if (why != 0) *why = g_facBoxKept == 0 ? "no FACTION screen made yet" : "its FACTION screen is gone - the next box comes from the builder or the FACTION tab's handler";
        if (wait != 0) *wait = true;
        return 0;
    }
    if (spend) g_facBoxSearchOwed = false;
    MyGUI::Widget* w = UiDriveEngine(gui, "FactionNameText", 0, why);
    MyGUI::EditBox* e = w != 0 ? w->castType<MyGUI::EditBox>(false) : 0;
    if (w != 0 && e == 0 && why != 0) *why = "the widget is not a text box";
    if (e != 0) g_facBoxFound = e;
    if (e == 0 && wait != 0) *wait = g_facBoxHooked && !g_facBoxSearchOwed;
    return e;
}
/* T-368: the FACTION tab's name box (FactionNameText) shows `name` - after the world gave this game's player faction a name, so the
   box never keeps a name the world refused or replaced, and the team's shown name (team.cpp). MAIN THREAD. False = no GUI or no such
   box yet (nothing to update). */
bool UiFactionTabCaption(const std::string& name, bool* kept)
{
    if (kept != 0) *kept = false;
    try
    {
        std::string why;
        MyGUI::EditBox* e = UiFactionTabBox(&why, 0, kept, true);
        if (e == 0) { DebugLog("[UI] the FACTION tab's name box was not set to '" + name + "' (" + why + ")"); return false; }
        e->setCaption(MyGUI::UString(name.c_str()));
        DebugLog("[UI] the FACTION tab's name box " + e->getName() + " shows '" + name + "'");
        return true;
    }
    catch (...) { DebugLog("[UI] the FACTION tab's name box - a C++ exception setting '" + name + "'; nothing more done"); return false; }
}
/* the box's text as the player sees it (the kept box); the team's shown-name keeper (team.cpp) writes the box only when this differs,
   and the FACTION tab's handler reads it (playerfaction.cpp) */
int UiFactionTabCaptionNow(std::string* text)
{
    if (text == 0) return 0;
    text->clear();
    try
    {
        MyGUI::EditBox* e = UiFactionTabBox(0, 0, 0, false);
        if (e == 0) return 0;
        const char* c = e->getCaption().asUTF8_c_str();
        if (c != 0) *text = c;
        return 1;
    }
    catch (...) { return -1; }
}
/* the team's shown-name keeper (team.cpp TeamTabTick): the box found once, read, and written only when it differs */
int UiFactionTabShow(const std::string& name, bool* kept)
{
    if (kept != 0) *kept = false;
    try
    {
        std::string why;
        bool wait = false, k = false;
        MyGUI::EditBox* e = UiFactionTabBox(&why, &wait, &k, true);
        if (e == 0) return wait ? -2 : 0;
        if (kept != 0) *kept = k;
        const char* c = e->getCaption().asUTF8_c_str();
        if (name == std::string(c != 0 ? c : "")) return 1;
        e->setCaption(MyGUI::UString(name.c_str()));
        DebugLog("[UI] the FACTION tab's name box " + e->getName() + " shows '" + name + "'" + (k ? std::string() : std::string(" (a box the search found)")));
        return 2;
    }
    catch (...) { DebugLog("[UI] the FACTION tab's name box - a C++ exception showing '" + name + "'; nothing more done"); return -1; }
}
/* a live text box the caller holds (the FACTION tab's handler: the box its screen reads, screen+0x48), read or written directly */
static MyGUI::EditBox* UiEditBoxOf(void* box)
{
    if (!UiFacBoxPlaus(box)) return 0;
    return static_cast<MyGUI::Widget*>(static_cast<MyGUI::EditBox*>(box))->castType<MyGUI::EditBox>(false);
}
int UiEditBoxText(void* box, std::string* text)
{
    if (text == 0) return 0;
    text->clear();
    try
    {
        MyGUI::EditBox* e = UiEditBoxOf(box);
        if (e == 0) return 0;
        const char* c = e->getCaption().asUTF8_c_str();
        if (c != 0) *text = c;
        return 1;
    }
    catch (...) { return -1; }
}
bool UiEditBoxSetText(void* box, const std::string& text)
{
    try
    {
        MyGUI::EditBox* e = UiEditBoxOf(box);
        if (e == 0) return false;
        e->setCaption(MyGUI::UString(text.c_str()));
        return true;
    }
    catch (...) { return false; }
}
static std::string UiDriveFlags(MyGUI::Widget* w)
{
    if (w == 0) return "-";
    int vis = 0, en = 0;
    UiDriveReach(w, 0, &vis, &en);
    return std::string(vis != 0 ? "1" : "0") + (en != 0 ? "1" : "0");
}
static std::string UiStateOneLine(const std::string& s)   /* T-201 N1: the status text on one log line, its line breaks as " | " */
{
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) { if (s[i] == '\n') o += " | "; else if (s[i] != '\r') o += s[i]; }
    return o;
}
static bool UiDriveState(MyGUI::Gui* gui)
{
    const LONG noticeOn = ::InterlockedCompareExchange(&g_noticeWanted, 0, 0);
    std::string line = "[UI] state screen=" + UiDriveScreen()
        + " panel=" + coopui::PanelNum((long long)::InterlockedCompareExchange(&g_panelWanted, 0, 0))
        + " notice='" + (noticeOn != 0 ? g_noticeText : std::string()) + "'"
        + " press=" + (g_pressBusy == 1 ? "host" : g_pressBusy == 2 ? "join" : "idle")   /* T-201 N1 */
        + " load=" + coopui::PanelNum((long long)g_loadStage)   /* T-201 PP6': 0 none, 1 admitting, 2 Loading shown, 3 acting */
        + " role=" + ConfigRoleName() + " prep=" + coopui::PanelNum((long long)g_prepPhase)   /* owner 470: coopui::PrepPhase */
        + " newGameWindow=" + coopui::PanelNum((long long)UiNewGameWindowShown(gui))
        + " status='" + UiStateOneLine(g_panelStatusCaption) + "'";
    {   /* T-1390: the small quiet notice's words as drawn (the loading screen's progress line, or the connection-problem notice) */
        MyGUI::Widget* qw = gui != 0 ? gui->findWidgetT(std::string(kQnTextName), false) : 0;
        MyGUI::TextBox* qb = qw != 0 ? qw->castType<MyGUI::TextBox>(false) : 0;
        const char* qp = qb != 0 ? qb->getCaption().asUTF8_c_str() : 0;
        line += " quiet='" + (qp != 0 ? std::string(qp) : std::string()) + "'";
        line += " loadpanel='" + g_lpWords + "' fill=" + coopui::LoadPanelFillText(g_lpFillNow);   /* T-1390: the progress panel's words and bar */
    }
    if (g_panelScreen == 6)   /* GAME OPTIONS - the open tab's rows (key=value, * = greyed), the fee box, the open tab's hover notes and the one on screen */
    {
        line += " opttab=" + coopui::PanelNum((long long)g_optTab) + " optrows=";
        for (int r = 0; r < coopui::kOptRowsShown; ++r)
        {
            const int i = coopui::OptIndexShown((int)g_optTab, r, g_optVal);   /* T-1392: the rows on screen (MENUS AND BUILDING only under Slowest wins) */
            if (i < 0) break;
            line += (r ? "," : "") + std::string(coopui::OptDefs()[i].key) + "=" + g_optVal[i] + (coopui::OptRowLit(i, g_optVal) ? "" : "*");
        }
        MyGUI::EditBox* fe = UiEdit(gui, NM().optFeeEdit);
        std::string notes;   /* key=note for every row of the open tab that has a hover note now */
        for (int r = 0; r < coopui::kOptRowsShown; ++r)
        {
            const int i = coopui::OptIndexShown((int)g_optTab, r, g_optVal);   /* T-1392 */
            if (i < 0) break;
            const std::string t = coopui::OptHoverText(i, g_optVal);
            if (!t.empty()) notes += (notes.empty() ? "" : ";") + std::string(coopui::OptDefs()[i].key) + "=" + t;
        }
        std::string shownNote = g_optTipText;
        for (size_t k = 0; k < notes.size(); ++k) if (notes[k] == '\n') notes[k] = '|';   /* T-1198: a two-line note's break, kept on the one log line */
        for (size_t k = 0; k < shownNote.size(); ++k) if (shownNote[k] == '\n') shownNote[k] = '|';
        line += " feebox='" + (fe ? UiTextOf(fe, 64) : std::string("?")) + "' feeboxShown=" + (fe && fe->getVisible() ? "1" : "0")
              + " feeboxLit=" + (fe && fe->getEnabled() ? "1" : "0")
              + " feeboxAlpha=" + (fe ? std::to_string((long long)(fe->getAlpha() * 100.0f + 0.5f)) : std::string("?"))
              + " rownotes='" + notes + "' hovernote='" + shownNote + "'";
        {   /* T-1375: the MODS tab's two lines as they read, and which box its question box is (0 none, 1 WORLD'S MODS, 2 MOD ORDER, 3 after YES) */
            MyGUI::Widget* yw = UiFind(gui, std::string(kOptModsYourName));
            MyGUI::TextBox* yt = yw != 0 ? yw->castType<MyGUI::TextBox>(false) : 0;
            line += " modsyour='" + (yt != 0 && yw->getVisible() ? UiStateOneLine(yt->getCaption().asUTF8()) : std::string()) + "' modsask=" + coopui::PanelNum((long long)g_optModsAsking);
        }
    }
    if (g_panelScreen == 8) line += " pwline='" + g_dlgText + "'";   /* T-290: PASSWORD REQUIRED's line (never the box's text) */
    line += " reset='" + g_resetSay + "' resetBusy=" + (g_resetProc != 0 ? "1" : "0") + " resetLit=" + (PanelResetLit() != 0 ? "1" : "0")
          + " resetKeep=" + (PanelResetKeepTicked(gui) != 0 ? "1" : "0");   /* RESET WORLD's last status line; its dialog's tick box as it reads */
    line += std::string(" savesLit=") + (PanelSavesLit() != 0 ? "1" : "0") + " saveJob=" + coopui::PanelNum((long long)g_saveJob);
    if (g_panelScreen == coopui::kScreenSaves || PanelSaveDlgUp() != 0)   /* SAVES OF <WORLD>: read yet, how many, the picked one, its line, the open question */
        line += " saves=" + (g_saveRead != 0 ? coopui::PanelNum((long long)g_saves.size()) : std::string("reading")) + " savepick='" + g_saveSel + "' savesay='" + g_saveSay + "'"
              + (PanelSaveDlgUp() != 0 ? " savedlg='" + g_dlgText + "'" : std::string());
    line += " buttons=";
    size_t n = 0;
    const coopui::UiDriveName* t = coopui::UiDriveTable(&n);
    int first = 1;
    for (size_t i = 0; i < n; ++i)
    {
        if (t[i].kind != coopui::kDriveButton) continue;
        int dup = 0;
        for (size_t j = 0; j < i; ++j) if (t[j].kind == coopui::kDriveButton && std::strcmp(t[j].w1, t[i].w1) == 0) dup = 1;
        if (dup != 0) continue;
        line += (first != 0 ? "" : ",") + std::string(t[i].name) + ":" + UiDriveFlags(UiDriveNamed(gui, &t[i], 0, 0));
        first = 0;
    }
    static const char* const kTitle[4] = { "ContinueButton", "NewGameButton", "LoadGameButton", "ExitButton" };
    for (int k = 0; k < 4; ++k)
        line += ",engine:" + std::string(kTitle[k]) + ":" + UiDriveFlags(UiDriveEngine(gui, std::string(kTitle[k]), 0, 0));
    {   /* p47d: the PLAYERS tab (its control's flags, then 1 while it is the chosen tab; - = no such tab), the table (rows:chosen row,
           - = none) and what INVITE TO FACTION's button and the faction box's two buttons read now (their flags are in buttons=) */
        MyGUI::TabItem* item = 0;
        MyGUI::TabControl* tabs = UiDriveTabOf(gui, coopui::UiDriveFind("playerstab", coopui::kDriveTab), &item, 0);
        line += " playerstab=" + (tabs != 0 ? UiDriveFlags(tabs) + (tabs->getIndexSelected() == tabs->findItemIndex(item) ? "1" : "0") : std::string("-"));
        MyGUI::Widget* pw = gui->findWidgetT(std::string("SWPlayersList"), false);
        MyGUI::MultiListBox* pl = pw != 0 ? pw->castType<MyGUI::MultiListBox>(false) : 0;
        line += " players=" + (pl != 0 ? coopui::PanelNum((long long)pl->getItemCount()) + ":"
                                         + (pl->getIndexSelected() == MyGUI::ITEM_NONE ? std::string("-") : coopui::PanelNum((long long)pl->getIndexSelected()))
                                       : std::string("-"));
        static const char* const kCap[3][2] = { { "playersright", "SWPlayersRightActBtn" }, { "boxright", "SWFactionBoxRightBtn" }, { "boxleft", "SWFactionBoxLeftBtn" } };
        for (int k = 0; k < 3; ++k)
        {
            MyGUI::Widget* cw = gui->findWidgetT(std::string(kCap[k][1]), false);
            MyGUI::TextBox* tb = cw != 0 ? cw->castType<MyGUI::TextBox>(false) : 0;
            const char* cap = tb != 0 ? tb->getCaption().asUTF8_c_str() : 0;
            line += " " + std::string(kCap[k][0]) + "='" + (cap != 0 ? cap : "") + "'";
        }
    }
    DebugLog(line);
    return true;
}
static bool UiDriveCommandBody(const std::string& verb, const std::string& args)
{
    const std::string bad = coopui::UiDriveUsage(verb, args);
    if (!bad.empty()) return UiDriveRefuse(verb, coopui::UiDriveArgsForLog(verb, args), bad);   /* T-290: a password box's text is <hidden> */
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return UiDriveRefuse(verb, coopui::UiDriveArgsForLog(verb, args), "no GUI yet");
    std::string a, rest;
    coopui::UiDriveSplit(args, &a, &rest);
    if (verb == "uiclick") return UiDriveClick(gui, a);
    if (verb == "uipick")  return UiDrivePick(gui, a, rest);
    if (verb == "uitype")  return UiDriveType(gui, a, rest);
    return UiDriveState(gui);
}
void UiTitleScreenNote(void* title)   /* T-220: title pump only (detour_titleUpdate) */
{
    g_titleSeen = title;
    g_titleSeenAtMs = ::GetTickCount();
}
void UiJoinPasswordFromLeverOnce() { g_joinPwFromLever = 1; }   /* T-290: TEST-ONLY, the joinpw lever (MAIN THREAD) */
std::string UiServerLogPath() { return g_nbLogPath; }
/* T-1403 TEST ONLY: walkslow <seconds 1-600> | walkslow hold <entry 1-1000000> | walkslow off - the NEXT world server this game starts
   gets --walk-slow-sec / --walk-hold-at (store_main.cpp WalkLeverWait), once. MAIN THREAD (the command channel). */
std::string UiWalkSlowLever(const std::string& args)
{
    std::string a = args;
    while (!a.empty() && a[0] == ' ') a.erase(0, 1);
    while (!a.empty() && a[a.size() - 1] == ' ') a.erase(a.size() - 1);
    if (a == "off") { g_walkSlowSec = 0; g_walkHoldAt = 0; DebugLog("[UI] TEST-ONLY walkslow off"); return "ok walkslow off"; }
    const bool hold = a.compare(0, 5, "hold ") == 0;
    const std::string num = hold ? a.substr(5) : a;
    char* end = 0;
    const long v = num.empty() ? 0 : strtol(num.c_str(), &end, 10);
    if (num.empty() || end == num.c_str() || *end != 0 || v < 1 || v > (hold ? 1000000L : 600L))
        return "error walkslow usage: walkslow <seconds 1-600> | walkslow hold <entry 1-1000000> | walkslow off";
    if (hold) { g_walkHoldAt = v; g_walkSlowSec = 0; } else { g_walkSlowSec = v; g_walkHoldAt = 0; }
    DebugLog("[UI] TEST-ONLY walkslow ARMED: the next world server this game starts gets " + std::string(hold ? "--walk-hold-at " : "--walk-slow-sec ")
             + coopui::PanelNum((long long)v) + " (once)");
    return std::string("ok walkslow ") + (hold ? "hold " : "") + coopui::PanelNum((long long)v);
}   /* MAIN THREAD: see ui.h */
int UiHostingNow(std::string* world)   /* MAIN THREAD: the HOSTING rule (PanelHostingNow); the world's listed name, else its folder */
{
    if (!PanelHostingNow()) return 0;
    if (world != 0)
    {
        const std::string folder = PanelUsedWorld();
        *world = folder;
        for (size_t k = 0; k < g_worlds.size(); ++k) if (g_worlds[k].folder == folder) *world = g_worlds[k].name;
    }
    return 1;
}
bool UiDriveCommand(const std::string& verb, const std::string& args)
{
    try { return UiDriveCommandBody(verb, args); }
    catch (...) { DebugLog("[UI] " + verb + " " + coopui::UiDriveArgsForLog(verb, args) + " - a C++ exception; nothing more done"); return false; }
}
/* T-228 (1) - TEST-ONLY `uimenu ingame`. The in-game ESC arm of the key handler (build/decomp_82a460.txt:65-73, F537(a)) is
   `panel = 0x47A0B0(); ... 0x9164F0(panel)`, and 0x9164F0 is `getVisible(*(panel+8)) ? hide 0x916190 : show 0x913250(panel)`.
   0x47A0B0 is the singleton getter that builds the panel once through 0x917210 (which loads Kenshi_MainMenuPopupPanel.layout and
   binds SAVE GAME / LOAD GAME / ... / RESUME); 0x913250 is the show half of that toggle (it pauses the game as ESC does, then shows
   the widget). This calls the getter and then the SHOW half only - never the toggle - so a menu already open is left open. Rows
   MainMenuPopup_get / MainMenuPopup_show (1.0.68: 0x47A910 / 0x914120 - the same bytes with their rel32s masked, and the getter's
   constructor call lands on 0x9180E0 = 0x917210's twin). Each engine call is in its own frame with no C++ object (C2712). */
static unsigned long long kT228MenuGet = 0; static coop::AddrReg kT228MenuGet_reg("MainMenuPopup_get", &kT228MenuGet);     /* Steam_1.0.65 0x47A0B0 */
static unsigned long long kT228MenuShow = 0; static coop::AddrReg kT228MenuShow_reg("MainMenuPopup_show", &kT228MenuShow);  /* Steam_1.0.65 0x913250 */
static void* UiMenuGetPod(uintptr_t fn, int* fault)
{
    __try { return ((void* (*)())fn)(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { *fault = 1; return 0; }
}
static int UiMenuShowPod(uintptr_t fn, void* panel)
{
    __try { ((void (*)(void*))fn)(panel); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* T-514 (owner 448) - IN A MULTIPLAYER WORLD THE PAUSE MENU'S NEW GAME, SAVE GAME AND LOAD GAME ARE HIDDEN AND THE MENU CLOSES UP.
   A post-hook on the menu's show (MainMenuPopup_show above): the engine's own show re-enables NEW GAME and SAVE GAME on every open
   (decomp_913250.txt), so AFTER it runs, while HandSaveBlocked() (store.cpp: the title down and a multiplayer world), the three
   buttons are hidden AND disabled (no click or key reaches them) and OPTIONS, EXIT GAME, REPORT A BUG and RESUME move up to where
   NEW GAME stands, at Kenshi's row pitch and gap, the panel shrunk to fit around its own centre (pausemenu.h Place).
   IN SINGLE PLAYER THE MENU IS LEFT ALONE (T-1666, pausemenu.h OpenStep): no widget is looked up, added, moved or changed. Kenshi
   keeps one menu for the whole launch (the getter above), so the menu as it stands is recorded before the mod's first change to
   it, and a single-player open that finds it still arranged takes the mod's changes back once, before the engine's show
   (UiPausePutBackBody). REPORT A BUG (bugreport.cpp PauseRowInner) calls UiPauseMenuArrange after adding its button; every call places all rows
   from Kenshi's positions, so neither the order of the two calls nor a reopen moves anything twice. The buttons are found by
   layout suffix under the panel's own root (panel+8) only. MAIN THREAD (ESC, or `uimenu ingame`). Opens in a multiplayer world
   are counted; one line is logged each time the arrangement changes. The save / load / new-game refusals in store.cpp stand
   behind this.
   A BUTTON ANOTHER MOD PUT INTO THE ROWS (a foreign row, pausemenu.h IsForeignRow) keeps a place of its own (pausemenu.h MakeRoom), here
   and when the mod's changes are taken back; other foreign buttons, texts and pictures are never moved. Such a mod may add its button
   after this ran, so in a multiplayer world the foreign rows are counted each frame while the menu is open and the menu is arranged again
   when their number has changed (UiPauseForeignWatch) - never because something stands elsewhere, so two mods cannot push each other's
   rows about. In a switched-off game nothing counts them: such a button gets its place at the menu's next opening. */
/* T-524 (owner 451 / 454) - HOSTING, THE TOP ROW OF THE HOST'S PAUSE MENU.  Made by the arranging below, once per menu, the
   size, skin and caption colour of OPTIONS; shown and enabled only while this game hosts the multiplayer world
   (HandSaveBlocked() and PanelHostingNow() - the title's own "this game hosts a world now" - read on every open, and again
   when the world server stops while the menu is open) and the rows were placed; hidden and disabled otherwise, so a
   joiner's and a single-player menu are unchanged.  Its click is one interlocked write; the in-world
   tick (UiHostingWorldTick) opens the HOSTING window. */
static volatile LONG g_hostingAsk = 0;
static volatile LONG g_optWorldAsk = 0;   /* the MULTIPLAYER window's GAME OPTIONS: screen 6 opens in the HOSTING window's place (UiOptWorldOpen) */
static void OnHostingRowClicked(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_hostingAsk, 1); }
typedef void (*PauseRowClickFn)(MyGUI::Widget*);
static MyGUI::Widget* UiPauseRowMake(MyGUI::Widget* pp, MyGUI::Widget* options, const char* name, const char* caption, PauseRowClickFn click)
{
    const MyGUI::IntCoord o = options->getCoord();
    MyGUI::Widget* x = Mk(pp, "Button", "Kenshi_Button1", o.left, o.top, o.width, o.height, name);
    MyGUI::Button* b = x != 0 ? x->castType<MyGUI::Button>(false) : 0;
    if (b == 0) { if (x != 0) MyGUI::Gui::getInstancePtr()->destroyWidget(x); return 0; }
    b->setVisible(false);   /* shown only once the arranging has placed it */
    b->setEnabled(false);
    b->setCaption(MyGUI::UString(caption));
    MyGUI::TextBox* ot = options->castType<MyGUI::TextBox>(false);
    if (ot != 0) b->setTextColour(ot->getTextColour());   /* OPTIONS' own lettering, read from it (else the skin's own) */
    b->eventMouseButtonClick += MyGUI::newDelegate(click);
    return b;
}
static MyGUI::Widget* UiPauseHostingMake(MyGUI::Widget* pp, MyGUI::Widget* options)
{ return UiPauseRowMake(pp, options, pausemenu::kHostingButtonName, "HOSTING", OnHostingRowClicked); }
/* SAVE GAME, THE ROW DIRECTLY BELOW HOSTING: the mod's own button in the place of Kenshi's, which stays hidden in a multiplayer world and
   is Kenshi's alone in single player. Shown exactly while HOSTING is. Its click is one interlocked write; the in-world tick
   (UiSaveGameTick) asks the world server for a save and closes the menu. */
static volatile LONG g_saveGameAsk = 0;
static void OnSaveGameRowClicked(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_saveGameAsk, 1); }
static MyGUI::Widget* UiPauseSaveMake(MyGUI::Widget* pp, MyGUI::Widget* options)
{ return UiPauseRowMake(pp, options, pausemenu::kSaveButtonName, saveui::kSaveGameBtn, OnSaveGameRowClicked); }
/* T-1153 (owner 1245) - MULTIPLAYER, THE ROW DIRECTLY BELOW OPTIONS ON THE PAUSE MENU IN A MULTIPLAYER WORLD.  Made by the
   arranging below, once per menu, as HOSTING is (OPTIONS' size, Kenshi_Button1, OPTIONS' caption colour); shown and enabled
   while HandSaveBlocked() (a multiplayer world, the host's and a joiner's alike) and the rows were placed; hidden and disabled
   otherwise, so a single-player menu is unchanged.  Its click is one interlocked write; the in-world tick (UiMpWindowTick)
   opens the MULTIPLAYER window. */
static volatile LONG g_mpAsk = 0;
static void OnMpRowClicked(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_mpAsk, 1); }
static MyGUI::Widget* UiPauseMpMake(MyGUI::Widget* pp, MyGUI::Widget* options)
{ return UiPauseRowMake(pp, options, pausemenu::kMultiplayerButtonName, "MULTIPLAYER", OnMpRowClicked); }
static long long g_hiddenOpens = 0;
static int g_arrangeLastLogged = -100;
static int g_pmOurs = 0;                      /* 1 = the menu carries changes of the mod's */
static int g_pmShown[3] = { 1, 1, 1 };        /* NEW GAME, SAVE GAME, LOAD GAME shown before the mod's first change */
static int g_pmLoadOn = 1;                    /* LOAD GAME enabled before the mod's first change */
static MyGUI::Widget* g_pmPanel = 0;          /* the MainMenuPopupPanel whose positions before the mod's first change g_pmKenshi and
                                                 g_pmKenshiTop hold; 0 = none recorded */
static pausemenu::KenshiRows g_pmKenshi;
static int g_pmKenshiTop = 0;
static int g_pmPlaced = 0;                    /* 1 = g_pmLast was applied to g_pmPanel */
static pausemenu::Placement g_pmLast;         /* the last placement applied: the log line's, and what kPutBack takes back */
static void* (*orig_pauseMenuShow)(void*) = 0;
static int g_pauseMenuShowHooked = 0;   /* T-927: 1 = AddHook on the menu's show succeeded (UiPauseMenuShowHooked) */
static int g_pmReportOnly = 0;          /* T-1457: 1 = the switched-off game's report-only hook (InstallUiPauseMenuReportOnly): never a
                                           multiplayer world, nothing of another feature asked */
/* Result bits: 1 a multiplayer world (the three hidden), 2 REPORT A BUG on the panel, 4 every row placed, 8 * (found of the three,
   0..3), 32 HOSTING on the panel, 64 MULTIPLAYER on the panel, 128 SAVE GAME on the panel; or, in single player, kPmResLeft (left alone) or kPmResPutBack + (the
   positions left where something else had moved them, 0..8). < 0: -3 the panel holds no widget, -1 a MyGUI throw, -2 a fault. */
static const int kPmResLeft = 256, kPmResPutBack = 512;
static const char* const kPmSuffix[6] = { "NewGameButton", "SaveGameButton", "LoadGameButton", "OptionsButton", "ExitGameButton", "ResumeButton" };
static MyGUI::Widget* g_pmKnown[pausemenu::kRows] = { 0 };   /* the known rows as last looked up: compared with, never read through */
static int g_pmOptLeft = 0, g_pmOptWidth = 0, g_pmPitch = 0; /* OPTIONS' column and the row pitch a foreign row is told by */
static int g_pmForeign = 0;                   /* foreign rows on the menu as last arranged */
static std::string g_pmForeignText;           /* the log line's part about them */
static int g_arrangeForeignLogged = 0, g_arrangeForeignLines = 0;
struct PmForeignWas { MyGUI::Widget* w; pausemenu::ForeignPlace place; int set; };
static PmForeignWas g_pmForeignWas[pausemenu::kMaxForeign];   /* the foreign rows found before the mod's first change (w compared with, never read
                                                 through), their places then, and the top the mod last gave each */
static int g_pmForeignWasN = 0;
static int g_pmWatchOff = 0;                  /* 1 = counting the foreign rows faulted: not counted again in this game */
static int UiPauseStepNow()
{
    const bool block = g_pmReportOnly != 0 ? false : HandSaveBlocked();   /* T-1457: a switched-off game is never in a multiplayer world */
    return pausemenu::OpenStep(g_pmReportOnly != 0, block, g_pmOurs != 0);
}
/* A child of the menu's panel: 1 = a foreign row, 2 = another visible foreign button, 0 = anything else (a known row, a text, a picture, hidden). */
static int UiPauseChildKind(MyGUI::Widget* c)
{
    if (c == 0 || !c->getVisible() || c->castType<MyGUI::Button>(false) == 0) return 0;
    for (int r = 0; r < pausemenu::kRows; ++r) if (c == g_pmKnown[r]) return 0;
    return pausemenu::IsForeignRow(g_pmOptLeft, g_pmOptWidth, g_pmPitch, c->getLeft(), c->getTop(), c->getWidth(), c->getHeight()) ? 1 : 2;
}
/* The menu read as it stands, before anything on it changes: the known rows (w = Kenshi's six, mine = the mod's REPORT A BUG, HOSTING,
   MULTIPLAYER and SAVE GAME, each 0 when it is not on this panel) and the foreign ones, with their widgets in fw. */
static void UiPauseReadNow(MyGUI::Widget* pp, MyGUI::Widget* const* w, MyGUI::Widget* const* mine, pausemenu::MenuNow* now, MyGUI::Widget** fw)
{
    using namespace pausemenu;
    MyGUI::Widget* const known[kRows] = { mine[1], mine[3], w[0], w[1], w[2], w[3], mine[2], w[4], mine[0], w[5] };
    MenuNowClear(now);
    for (int r = 0; r < kRows; ++r)
    {
        g_pmKnown[r] = known[r];
        if (known[r] == 0) continue;
        now->top[r] = known[r]->getTop();
        now->seen[r] = known[r]->getVisible();
    }
    now->rowHeight = w[3]->getHeight();
    now->panelTop = pp->getTop();
    now->panelHeight = pp->getHeight();
    g_pmOptLeft = w[3]->getLeft();
    g_pmOptWidth = w[3]->getWidth();
    g_pmPitch = g_pmPanel == pp ? g_pmKenshi.saveGame - g_pmKenshi.newGame : PitchNow(*now);
    const size_t n = pp->getChildCount();
    for (size_t i = 0; i < n; ++i)
    {
        MyGUI::Widget* c = pp->getChildAt(i);
        const int kind = UiPauseChildKind(c);
        if (kind == 1 && now->foreigns < kMaxForeign)
        {
            fw[now->foreigns] = c;
            now->foreignTop[now->foreigns] = c->getTop();
            now->foreignHeight[now->foreigns] = c->getHeight();
            ++now->foreigns;
        }
        else if (kind == 2 && c->getAlign().isTop() && c->getTop() >= 0)   /* one aligned otherwise follows the panel's edge by itself */
        {
            const int bottom = c->getTop() + c->getHeight();
            if (bottom <= now->panelHeight && bottom > now->sideBottom) now->sideBottom = bottom;
        }
    }
    g_pmForeign = now->foreigns;
}
/* The mod's four buttons where they stand on this panel, in UiPauseReadNow's order; one that is not on it is 0. */
static void UiPauseMineOn(MyGUI::Widget* pp, MyGUI::Widget* const* named, MyGUI::Widget** mine)
{
    for (int i = 0; i < 4; ++i) mine[i] = named[i] != 0 && named[i]->getParent() == pp ? named[i] : 0;
}
/* The foreign rows put where `top` says, their own height kept (one aligned to the panel's edge moved with it), and named for the log line. */
static void UiPauseForeignApply(const pausemenu::MenuNow& now, MyGUI::Widget* const* fw, const int* top, int panelHeight)
{
    g_pmForeignText.clear();
    if (now.foreigns == 0) return;
    std::string s = "; rows of other mods kept on the menu: " + coopui::PanelNum((long long)now.foreigns) + " (";
    for (int i = 0; i < now.foreigns; ++i)
    {
        const MyGUI::IntCoord c = fw[i]->getCoord();
        if (c.height != now.foreignHeight[i]) fw[i]->setCoord(MyGUI::IntCoord(c.left, top[i], c.width, now.foreignHeight[i]));
        else if (c.top != top[i]) fw[i]->setPosition(c.left, top[i]);
        if (i < 6)
            s += std::string(i != 0 ? ", " : "") + "'" + fw[i]->getName().substr(0, 64) + "' top " + coopui::PanelNum((long long)top[i]) + ", "
                 + coopui::PanelNum((long long)now.foreignHeight[i]) + " tall";
    }
    if (now.foreigns > 6) s += ", ...";
    g_pmForeignText = s + "), the menu " + coopui::PanelNum((long long)panelHeight) + " tall";
}
/* The foreign rows' places before the mod's first change, kept with their widgets (UiPauseArrangeBody, where Kenshi's rows are recorded). */
static void UiPauseForeignRecord(const pausemenu::MenuNow& now, MyGUI::Widget* const* fw)
{
    int order[pausemenu::kMaxForeign];
    pausemenu::ForeignPlace place[pausemenu::kMaxForeign];
    pausemenu::ForeignPlaces(now, now.seen, order, place);
    g_pmForeignWasN = now.foreigns;
    for (int i = 0; i < now.foreigns; ++i)
    {
        g_pmForeignWas[i].w = fw[i];
        g_pmForeignWas[i].place = place[i];
        g_pmForeignWas[i].set = now.foreignTop[i];
    }
}
/* The top an arranging gave each recorded foreign row. */
static void UiPauseForeignSet(const pausemenu::MenuNow& now, MyGUI::Widget* const* fw, const int* top)
{
    for (int i = 0; i < now.foreigns; ++i)
        for (int k = 0; k < g_pmForeignWasN; ++k) if (g_pmForeignWas[k].w == fw[i]) g_pmForeignWas[k].set = top[i];
}
/* The recorded places in now's order; a row whose top is not the one the last arranging gave it
   has been moved by its own mod since: where it stands counts. An earlier move, arranged over since, does not. */
static void UiPauseForeignWasRead(const pausemenu::MenuNow& now, MyGUI::Widget* const* fw, pausemenu::ForeignPlace* was)
{
    for (int i = 0; i < now.foreigns; ++i)
    {
        was[i].row = pausemenu::kNotRecorded;
        was[i].away = 0;
        for (int k = 0; k < g_pmForeignWasN; ++k)
            if (g_pmForeignWas[k].w == fw[i] && g_pmForeignWas[k].set == now.foreignTop[i]) was[i] = g_pmForeignWas[k].place;
    }
}
/* T-1666: the mod's changes taken back - the three rows shown, LOAD GAME enabled, every row's top and the panel's top and height as
   recorded, each only while it is still what the mod set (what another mod moved stays); the mod's four buttons hidden and
   disabled. A menu that holds foreign rows is placed whole instead: Kenshi's rows as recorded with room for the foreign ones, each
   under the row it stood under then.
   NEW GAME's and SAVE GAME's enabled state is the engine's: its show, which runs right after this, sets both. */
static int UiPausePutBackBody(MyGUI::Widget* root)
{
    MyGUI::Widget* w[6];
    for (int i = 0; i < 6; ++i) w[i] = FindByLayoutSuffix(root, kPmSuffix[i], 0);
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    const char* const mineName[4] = { pausemenu::kBugButtonName, pausemenu::kHostingButtonName, pausemenu::kMultiplayerButtonName, pausemenu::kSaveButtonName };
    MyGUI::Widget* named[4];
    for (int i = 0; i < 4; ++i) named[i] = gui != 0 ? gui->findWidgetT(std::string(mineName[i]), false) : 0;
    MyGUI::Widget* pp = FindByLayoutSuffix(root, "MainMenuPopupPanel", 0);
    pausemenu::MenuNow now;   /* read before anything is shown, hidden or moved */
    pausemenu::MenuNowClear(&now);
    MyGUI::Widget* fw[pausemenu::kMaxForeign];
    bool all = pp != 0 && pp == g_pmPanel && g_pmPlaced != 0;
    for (int i = 0; i < 6 && all; ++i) all = w[i] != 0 && w[i]->getParent() == pp;
    if (all)
    {
        MyGUI::Widget* mine[4];
        UiPauseMineOn(pp, named, mine);
        UiPauseReadNow(pp, w, mine, &now, fw);
    }
    for (int i = 0; i < 3; ++i)
        if (w[i] != 0 && g_pmShown[i] != 0 && !w[i]->getVisible()) w[i]->setVisible(true);
    if (w[2] != 0 && g_pmLoadOn != 0 && !w[2]->getEnabled()) w[2]->setEnabled(true);
    int moved = 0;
    pausemenu::Placement back;
    int foreignTop[pausemenu::kMaxForeign];
    const bool shown[3] = { g_pmShown[0] != 0, g_pmShown[1] != 0, g_pmShown[2] != 0 };
    pausemenu::ForeignPlace was[pausemenu::kMaxForeign];
    UiPauseForeignWasRead(now, fw, was);
    if (now.foreigns > 0 && pausemenu::PlacePutBack(g_pmKenshi, g_pmKenshiTop, now, shown, was, &back, foreignTop))
    {
        const int tops[6] = { back.newGame, back.saveGame, back.loadGame, back.options, back.exitGame, back.resume };
        for (int i = 0; i < 6; ++i)
            if (w[i]->getTop() != tops[i]) w[i]->setPosition(w[i]->getLeft(), tops[i]);
        const MyGUI::IntCoord pc = pp->getCoord();
        if (pc.top != back.panelTop || pc.height != back.panelHeight) pp->setCoord(MyGUI::IntCoord(pc.left, back.panelTop, pc.width, back.panelHeight));
        UiPauseForeignApply(now, fw, foreignTop, back.panelHeight);
    }
    else if (pp != 0 && pp == g_pmPanel && g_pmPlaced != 0)
    {
        const pausemenu::KenshiRows& k = g_pmKenshi;
        const pausemenu::Placement& p = g_pmLast;
        const int before[6] = { k.newGame, k.saveGame, k.loadGame, k.options, k.exitGame, k.resume };
        const int ours[6] = { p.newGame, p.saveGame, p.loadGame, p.options, p.exitGame, p.resume };
        for (int i = 0; i < 6; ++i)
        {
            if (w[i] == 0) continue;
            const int now = w[i]->getTop(), to = pausemenu::PutBackTo(now, ours[i], before[i]);
            if (now != ours[i]) ++moved;
            if (to != now) w[i]->setPosition(w[i]->getLeft(), to);
        }
        const MyGUI::IntCoord pc = pp->getCoord();
        int top = pausemenu::PutBackTo(pc.top, p.panelTop, g_pmKenshiTop), height = pausemenu::PutBackTo(pc.height, p.panelHeight, k.panelHeight);
        if (now.sideBottom > height)   /* another mod's side button added since stays inside the panel */
        {
            top = pausemenu::CentredTop(top, height, now.sideBottom);
            if (top < 0) top = 0;
            height = now.sideBottom;
        }
        if (pc.top != p.panelTop) ++moved;
        if (pc.height != p.panelHeight) ++moved;
        if (top != pc.top || height != pc.height) pp->setCoord(MyGUI::IntCoord(pc.left, top, pc.width, height));
    }
    for (int i = 0; i < 4; ++i)
        if (named[i] != 0) { named[i]->setVisible(false); named[i]->setEnabled(false); }
    g_pmOurs = 0;
    g_pmPanel = 0;
    g_pmPlaced = 0;
    return kPmResPutBack + moved;
}
static int UiPauseArrangeBody(void* panel)
{
    const int step = UiPauseStepNow();
    if (step == pausemenu::kLeave) return kPmResLeft;   /* single player: not even a widget looked up */
    MyGUI::Widget* root = *(MyGUI::Widget**)((char*)panel + 8);
    if (root == 0) return -3;
    g_pmForeign = 0;
    g_pmForeignText.clear();
    if (step == pausemenu::kPutBack) return UiPausePutBackBody(root);
    const bool block = g_pmReportOnly == 0;   /* arranged = a multiplayer world, or a switched-off game */
    MyGUI::Widget* w[6];
    int found = 0;
    for (int i = 0; i < 6; ++i) w[i] = FindByLayoutSuffix(root, kPmSuffix[i], 0);
    MyGUI::Widget* pp = FindByLayoutSuffix(root, "MainMenuPopupPanel", 0);
    bool all = pp != 0;
    for (int i = 0; i < 6 && all; ++i) all = w[i] != 0 && w[i]->getParent() == pp;
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    MyGUI::Widget* bug = gui != 0 ? gui->findWidgetT(std::string(pausemenu::kBugButtonName), false) : 0;
    MyGUI::Widget* hosting = gui != 0 ? gui->findWidgetT(std::string(pausemenu::kHostingButtonName), false) : 0;
    MyGUI::Widget* mp = gui != 0 ? gui->findWidgetT(std::string(pausemenu::kMultiplayerButtonName), false) : 0;
    MyGUI::Widget* save = gui != 0 ? gui->findWidgetT(std::string(pausemenu::kSaveButtonName), false) : 0;
    if (step == pausemenu::kRecordAndArrange) g_pmPanel = 0;   /* the positions are recorded below, before anything moves */
    pausemenu::MenuNow now;   /* read before anything is hidden, shown or moved */
    pausemenu::MenuNowClear(&now);
    MyGUI::Widget* fw[pausemenu::kMaxForeign];
    if (all)
    {
        MyGUI::Widget* const named[4] = { bug, hosting, mp, save };
        MyGUI::Widget* mine[4];
        UiPauseMineOn(pp, named, mine);
        UiPauseReadNow(pp, w, mine, &now, fw);
    }
    if (step == pausemenu::kRecordAndArrange)
    {
        for (int i = 0; i < 3; ++i) g_pmShown[i] = (w[i] == 0 || w[i]->getVisible()) ? 1 : 0;
        g_pmLoadOn = (w[2] == 0 || w[2]->getEnabled()) ? 1 : 0;
        g_pmPlaced = 0;
    }
    g_pmOurs = 1;   /* from here on the menu is changed */
    for (int i = 0; i < 3; ++i)
    {
        if (w[i] == 0) continue;
        ++found;
        if (block) { w[i]->setEnabled(false); w[i]->setVisible(false); }
        else w[i]->setVisible(true);
    }
    int r = (block ? 1 : 0) + 8 * found;
    if (!all) return r;
    if (g_pmPanel != pp)
    {
        g_pmKenshi = pausemenu::RecordRows(now);   /* without the space foreign rows take */
        g_pmKenshiTop = pausemenu::CentredTop(now.panelTop, now.panelHeight, g_pmKenshi.panelHeight);
        UiPauseForeignRecord(now, fw);
        g_pmPanel = pp;
        g_pmPlaced = 0;
    }
    if (bug != 0 && bug->getParent() != pp) bug = 0;
    if (bug != 0)
    {
        r += 2;
        if (!bug->getVisible()) bug->setVisible(true);   /* hidden by UiPausePutBackBody in a single-player world of this launch */
        if (!bug->getEnabled()) bug->setEnabled(true);
    }
    if (hosting != 0 && hosting->getParent() != pp) { gui->destroyWidget(hosting); hosting = 0; }
    const bool hostRow = block && PanelHostingNow();
    if (hostRow && hosting == 0) hosting = UiPauseHostingMake(pp, w[3]);
    const bool hasHosting = hostRow && hosting != 0;
    if (hosting != 0 && !hasHosting) { hosting->setVisible(false); hosting->setEnabled(false); }
    /* SAVE GAME below HOSTING, on the hosting game's menu only, made once per menu */
    if (save != 0 && save->getParent() != pp) { gui->destroyWidget(save); save = 0; }
    if (hostRow && save == 0) save = UiPauseSaveMake(pp, w[3]);
    const bool hasSave = hostRow && save != 0;
    if (save != 0 && !hasSave) { save->setVisible(false); save->setEnabled(false); }
    /* T-1153: MULTIPLAYER below OPTIONS in a multiplayer world, made once per menu */
    if (mp != 0 && mp->getParent() != pp) { gui->destroyWidget(mp); mp = 0; }
    if (block && mp == 0) mp = UiPauseMpMake(pp, w[3]);
    const bool hasMp = block && mp != 0;
    if (mp != 0 && !hasMp) { mp->setVisible(false); mp->setEnabled(false); }
    g_pmKnown[pausemenu::kRowBug] = bug; g_pmKnown[pausemenu::kRowHosting] = hosting;   /* those made just now too */
    g_pmKnown[pausemenu::kRowSave] = save; g_pmKnown[pausemenu::kRowMultiplayer] = mp;
    const MyGUI::IntCoord pc = pp->getCoord();
    pausemenu::Placement p;
    int foreignTop[pausemenu::kMaxForeign];
    if (!pausemenu::PlaceMenu(g_pmKenshi, now, block, bug != 0, hasHosting, hasSave, hasMp, &p, foreignTop))
    {
        if (hosting != 0) { hosting->setVisible(false); hosting->setEnabled(false); }   /* refused rows: HOSTING is not shown over OPTIONS */
        if (save != 0) { save->setVisible(false); save->setEnabled(false); }
        if (mp != 0) { mp->setVisible(false); mp->setEnabled(false); }                  /* nor MULTIPLAYER over EXIT GAME */
        return r;
    }
    g_pmLast = p;
    g_pmPlaced = 1;
    const int tops[6] = { p.newGame, p.saveGame, p.loadGame, p.options, p.exitGame, p.resume };
    for (int i = 0; i < 6; ++i)
        if (w[i]->getTop() != tops[i]) w[i]->setPosition(w[i]->getLeft(), tops[i]);
    if (bug != 0 && bug->getTop() != p.bug) bug->setPosition(bug->getLeft(), p.bug);
    if (hasHosting)
    {
        if (hosting->getTop() != p.hosting || hosting->getLeft() != w[3]->getLeft()) hosting->setPosition(w[3]->getLeft(), p.hosting);
        if (!hosting->getVisible()) hosting->setVisible(true);
        if (!hosting->getEnabled()) hosting->setEnabled(true);
        r += 32;
    }
    if (hasSave)
    {
        if (save->getTop() != p.save || save->getLeft() != w[3]->getLeft()) save->setPosition(w[3]->getLeft(), p.save);
        if (!save->getVisible()) save->setVisible(true);
        if (!save->getEnabled()) save->setEnabled(true);
        r += 128;
    }
    if (hasMp)
    {
        if (mp->getTop() != p.multiplayer || mp->getLeft() != w[3]->getLeft()) mp->setPosition(w[3]->getLeft(), p.multiplayer);
        if (!mp->getVisible()) mp->setVisible(true);
        if (!mp->getEnabled()) mp->setEnabled(true);
        r += 64;
    }
    if (pc.top != p.panelTop || pc.height != p.panelHeight) pp->setCoord(MyGUI::IntCoord(pc.left, p.panelTop, pc.width, p.panelHeight));
    UiPauseForeignApply(now, fw, foreignTop, p.panelHeight);
    UiPauseForeignSet(now, fw, foreignTop);
    return r + 4;
}
static int UiPauseArrangeCatching(void* panel)
{
    try { return UiPauseArrangeBody(panel); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiPauseArrangeGuarded(void* panel)
{
    __try { return UiPauseArrangeCatching(panel); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
static void UiPauseArrangeLog(int r)
{
    const int foreign = (r < 0 || r == kPmResLeft) ? g_arrangeForeignLogged : g_pmForeign;   /* not counted on those */
    if (r == g_arrangeLastLogged && (foreign == g_arrangeForeignLogged || g_arrangeForeignLines >= 40)) return;
    if (r == g_arrangeLastLogged) ++g_arrangeForeignLines;   /* a line only for the number of foreign rows: 40 a game */
    g_arrangeLastLogged = r;
    g_arrangeForeignLogged = foreign;
    if (r < 0)
    {
        ErrorLog(std::string("[UI] pause menu arranging FAILED (") + (r == -3 ? "the panel holds no widget" : (r == -1 ? "a MyGUI throw" : "a fault"))
                 + ") - NEW GAME / SAVE GAME / LOAD GAME may be shown and clickable on this open; the save / load / new-game refusals still stand");
        return;
    }
    if (r == kPmResLeft)
    {
        DebugLog("[UI] pause menu in single player: left as it is - nothing added, moved or changed by the mod");
        return;
    }
    if (r >= kPmResPutBack)
    {
        DebugLog("[UI] pause menu in single player after a multiplayer world: the mod's changes taken back and its buttons hidden ("
                 + coopui::PanelNum((long long)(r - kPmResPutBack)) + " position(s) left where something else had moved them)" + g_pmForeignText);
        return;
    }
    const bool block = (r & 1) != 0, bug = (r & 2) != 0, placed = (r & 4) != 0, hosting = (r & 32) != 0, mprow = (r & 64) != 0, saverow = (r & 128) != 0;
    const int found = (r / 8) & 3;
    const std::string rows = std::string(hosting ? "HOSTING, " : "") + (saverow ? "SAVE GAME, " : "") + (block ? (mprow ? "OPTIONS, MULTIPLAYER, EXIT GAME, " : "OPTIONS, EXIT GAME, ") : "NEW GAME, SAVE GAME, LOAD GAME, OPTIONS, EXIT GAME, ")
                             + (bug ? "REPORT A BUG, " : "") + "RESUME";
    const std::string where = placed
        ? rows + " at pitch " + coopui::PanelNum((long long)g_pmLast.pitch) + ", gap " + coopui::PanelNum((long long)g_pmLast.gap) + " before "
              + (bug ? "REPORT A BUG and " : "") + "RESUME; the menu " + coopui::PanelNum((long long)g_pmLast.panelHeight) + " tall (Kenshi's "
              + coopui::PanelNum((long long)g_pmKenshi.panelHeight) + "), top " + coopui::PanelNum((long long)g_pmLast.panelTop)
        : std::string("rows NOT moved (a row not found under MainMenuPopupPanel, or its rows out of Kenshi's order)");
    if (block)
    {
        const std::string s = "[UI] pause menu in a multiplayer world: Kenshi's NEW GAME, SAVE GAME and LOAD GAME hidden and disabled (" + coopui::PanelNum((long long)found)
                              + " of 3 found); " + where + " (hiddenOpens=" + coopui::PanelNum(g_hiddenOpens) + ")" + g_pmForeignText;
        if (found == 3 && placed) DebugLog(s);
        else ErrorLog(s + " - a button not found stays clickable; the save / load / new-game refusals still stand");
    }
    else
    {
        const pausemenu::KenshiRows& k = g_pmKenshi;
        const pausemenu::Placement& p = g_pmLast;
        const bool lower = placed && (p.newGame != k.newGame || p.saveGame != k.saveGame || p.loadGame != k.loadGame || p.options != k.options || p.exitGame != k.exitGame
                                      || p.resume != k.resume + (bug ? p.pitch + p.gap : 0));
        const std::string s = std::string("[UI] pause menu outside a multiplayer world: every button shown, Kenshi's rows ")
                              + (lower ? "lower than Kenshi put them, to make room for rows of other mods; " : "where Kenshi put them; ") + where + g_pmForeignText;
        if (placed) DebugLog(s); else ErrorLog(s);
    }
}
int UiPauseMenuArrange(void* panel)
{
    if (panel == 0) return -3;
    const int r = UiPauseArrangeGuarded(panel);
    UiPauseArrangeLog(r);
    return r;
}
static int UiMenuVisiblePod(void* panel);
static void* detour_pauseMenuShow(void* panel)
{
    if (panel != 0 && ChatTakesEscape() != 0) return 0;   /* ESC while the chat is open closes the chat (its tick), and the ESC that just closed it is the chat's too: the menu stays shut */
    const bool arranges = pausemenu::StepArranges(UiPauseStepNow());
    if (panel != 0 && !arranges) UiPauseMenuArrange(panel);   /* T-1666: single player - the menu is left alone, or the mod's changes are taken back once, before the show */
    void* ret = orig_pauseMenuShow(panel);
    if (panel == 0) return ret;
    ClockGameMenuVisible(UiMenuVisiblePod(panel));   /* T-927: the menu's pause vote follows its own state (store.cpp); its show may have declined (its guard) */
    if (!arranges) return ret;
    if (HandSaveBlocked()) ++g_hiddenOpens;
    BugReportPauseMenuShown(panel);   /* T-461: REPORT A BUG on its own row (its own SEH frame); it arranges the menu when it adds the row */
    UiPauseMenuArrange(panel);
    return ret;
}
/* T-1457 (owner decision 1824, F1707): THE SWITCHED-OFF GAME'S PAUSE MENU - the engine's own show, then REPORT A BUG on its own row and
   the menu arranged around it (Kenshi's rows where Kenshi put them, or lower for another mod's row: never a multiplayer world). Nothing else: no chat ESC, no pause
   vote, no hand-save count. */
static void* detour_pauseMenuShowReportOnly(void* panel)
{
    void* ret = orig_pauseMenuShow(panel);
    if (panel == 0) return ret;
    BugReportPauseMenuShown(panel);
    UiPauseMenuArrange(panel);
    return ret;
}
int InstallUiPauseMenuReportOnly()
{
    const uintptr_t target = (uintptr_t)AddrAbs(kT228MenuShow);
    if (target == 0)
    {
        ErrorLog("[UI] pause menu REPORT A BUG=not-installed on the switched-off game: MainMenuPopup_show has no address");
        return 0;
    }
    g_pmReportOnly = 1;
    const coop::HookStatus st = coop::AddHook((void*)target, (void*)&detour_pauseMenuShowReportOnly, (void**)&orig_pauseMenuShow);
    g_pauseMenuShowHooked = (st == coop::SUCCESS && orig_pauseMenuShow != 0) ? 1 : 0;
    if (g_pauseMenuShowHooked)
        DebugLog("[UI] report-only hook installed: MainMenuPopup_show - the switched-off game's pause menu gets REPORT A BUG on its own row");
    else
        ErrorLog("[UI] pause menu REPORT A BUG=not-installed on the switched-off game: AddHook on MainMenuPopup_show FAILED");
    return g_pauseMenuShowHooked;
}
long long UiHandSaveHiddenOpens() { return g_hiddenOpens; }
void InstallUiPauseMenuArrange()
{
    const uintptr_t target = (uintptr_t)AddrAbs(kT228MenuShow);
    if (target == 0)
    {
        ErrorLog("[UI] pause menu arranging=not-installed: MainMenuPopup_show has no address in this build's table - SAVE GAME /"
                 " LOAD GAME / NEW GAME stay shown and clickable in a multiplayer world (the save / load / new-game refusals still stand)");
        return;
    }
    const coop::HookStatus st = coop::AddHook((void*)target, (void*)&detour_pauseMenuShow, (void**)&orig_pauseMenuShow);
    g_pauseMenuShowHooked = (st == coop::SUCCESS && orig_pauseMenuShow != 0) ? 1 : 0;
    if (g_pauseMenuShowHooked)
        DebugLog("[UI] hook installed: MainMenuPopup_show 0x913250 - the pause menu's NEW GAME / SAVE GAME / LOAD GAME are hidden in a multiplayer world");
    else
        ErrorLog("[UI] pause menu arranging=not-installed: AddHook on MainMenuPopup_show 0x913250 FAILED - SAVE GAME / LOAD GAME /"
                 " NEW GAME stay shown and clickable in a multiplayer world (the save / load / new-game refusals still stand)");
}
/* 1 visible, 0 hidden, -2 the panel holds no widget, -1 a fault reading it. */
static int UiMenuVisiblePod(void* panel)
{
    __try
    {
        MyGUI::Widget* w = *(MyGUI::Widget**)((char*)panel + 8);
        if (w == 0) return -2;
        return w->getVisible() ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int UiPauseMenuPanelVisible(void* panel) { return panel != 0 ? UiMenuVisiblePod(panel) : -2; }
int UiPauseMenuShowHooked() { return g_pauseMenuShowHooked; }
/* T-461: the in-game pause menu, read and opened again through the engine's own getter and show (the in-game ESC route, the same
   calls as `uimenu ingame` below), for the REPORT A BUG window that sits over it: the engine's ESC closes the menu, and the
   window's ESC (its CANCEL) must leave the menu open. Visible: 1 open, 0 closed, -1 / -2 as UiMenuVisiblePod, -3 no rows / no
   panel. Reshow: 1 open now, 0 the engine's show declined (its guard at the top), -1 a fault, -3 no rows / no panel. MAIN THREAD. */
int UiPauseMenuVisible()
{
    const uintptr_t get = (uintptr_t)AddrAbs(kT228MenuGet);
    if (get == 0) return -3;
    int fault = 0;
    void* panel = UiMenuGetPod(get, &fault);
    if (panel == 0) return fault ? -1 : -3;
    return UiMenuVisiblePod(panel);
}
int UiPauseMenuReshow()
{
    const uintptr_t get = (uintptr_t)AddrAbs(kT228MenuGet), show = (uintptr_t)AddrAbs(kT228MenuShow);
    if (get == 0 || show == 0) return -3;
    int fault = 0;
    void* panel = UiMenuGetPod(get, &fault);
    if (panel == 0) return fault ? -1 : -3;
    const int before = UiMenuVisiblePod(panel);
    if (before == 1) return 1;
    if (before < 0) return -1;
    if (UiMenuShowPod(show, panel) != 1) return -1;
    return UiMenuVisiblePod(panel) == 1 ? 1 : 0;
}
/* T-524 (owner 451 / 454) - THE HOSTING WINDOW IN A WORLD: the title screen's own HOSTING screen (PanelBuild / PanelPush /
   PanelApply, the same widgets and words), built over the pause menu.  Its parent is a full-screen root of ours on the "Info"
   layer (Kenshi's message box's, above the pause menu; "Popup" when Info is unknown), which draws nothing and takes the
   mouse, so the menu under it cannot be clicked while the window is up; the panel centres itself on it as it does on the
   title art.  The pause menu stays open under it, so the game stays paused.  BACK, the window's X and ESC close it and leave
   the player on the pause menu: the engine's own ESC closes the menu (MyGUI hears the key first, then the engine's toggle -
   the REPORT A BUG window's finding), so a menu found closed while the window is up is that ESC, and the menu is opened
   again through the engine's own show.  Every open is HOSTING opened afresh (PanelHostingOpen: the internet address hidden,
   the router asked).  MAIN THREAD: the in-world pump's tail (UiDriveEngineClickFlush(0)); at the title's tail
   (UiDriveEngineClickFlush(1)) a window left open when this game left its world is closed. */
static const char* const kHostingRootName = "SWHostingLayer";
static int g_panelWorld = 0;                       /* 1 = the HOSTING window is open in a world */
static int g_rectHosting[4] = { -1, -1, -1, -1 };
static DWORD g_hwSettleMs = 0;
static int g_hwSettleW = 0, g_hwSettleH = 0;
static int g_hwFaults = 0, g_hwOff = 0, g_hwRootFailLogged = 0;
static volatile LONG64 g_hostingWorldOpened = 0, g_hostingWorldClosed = 0;
/* THE WORLD SERVER WATCHED FROM THE WORLD: the title's own poll (PanelPollNotebook, 4 Hz) run from the in-world tick too, so
   PanelHostingNow() turns false when this computer's world server stops while the host plays.  On that change: an open pause
   menu is arranged again (HOSTING hidden and disabled, the rows close up), and an open HOSTING window is closed onto the
   pause menu - no approved line says that the world server stopped mid-world (PanelHostingText's "The world couldn't
   start. Try again." is the title's start failure), so the window is closed rather than reworded, and the log says why.
   1 = the world server stopped on this call. */
static int g_hwServerGone = 0;   /* 1 = the stop was seen and the window / menu still have to follow it (UiHostingWorldBody) */
static int g_hwAtTitle = 0;      /* 1 while UiHostingWorldTick runs at the title: the body only closes a window left open from the world */
static int UiHostingServerWatch()
{
    const int before = g_nbState;
    PanelPollNotebook();
    if (before == coopui::kNbStoppedEarly || g_nbState != coopui::kNbStoppedEarly) return 0;
    DebugLog("[UI] this computer's world server stopped while this game is in its world (exit code " + coopui::PanelNum((long long)g_nbExitCode)
             + ") - HOSTING leaves the pause menu" + std::string(g_panelWorld != 0 ? " and the HOSTING window closes onto it (no approved words for this in a world)" : ""));
    return 1;
}
/* An open pause menu arranged again (its own guarded frame), so HOSTING follows PanelHostingNow() while the menu is up.  A menu
   not arranged now is left alone: Kenshi's menu getter would create it, and its first open arranges it anyway.  Once this game
   is not in a multiplayer world the menu's next open takes the mod's changes back (detour_pauseMenuShow), not this. */
static void UiPauseMenuRearrange()
{
    if (g_pmPanel == 0 || !pausemenu::StepArranges(UiPauseStepNow())) return;
    const uintptr_t get = (uintptr_t)AddrAbs(kT228MenuGet);
    if (get == 0) return;
    int fault = 0;
    void* panel = UiMenuGetPod(get, &fault);
    if (panel != 0 && UiMenuVisiblePod(panel) == 1) UiPauseMenuArrange(panel);
}
/* THE FOREIGN ROWS OF AN OPEN MENU COUNTED, every frame in a multiplayer world: another mod may add, show or hide its button after the arranging ran.
   Only their number is looked at, no widget by name; when it has changed the menu is arranged again, once. MAIN THREAD. */
static int UiPauseForeignCountBody()
{
    MyGUI::Widget* pp = g_pmPanel;
    const size_t n = pp->getChildCount();
    int rows = 0;
    for (size_t i = 0; i < n; ++i) if (UiPauseChildKind(pp->getChildAt(i)) == 1) ++rows;
    return rows < pausemenu::kMaxForeign ? rows : (int)pausemenu::kMaxForeign;
}
static int UiPauseForeignCountCatching()
{
    try { return UiPauseForeignCountBody(); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiPauseForeignCountGuarded()
{
    __try { return UiPauseForeignCountCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
static void UiPauseForeignWatch()
{
    if (g_pmPanel == 0 || g_pmPlaced == 0 || g_pmWatchOff != 0 || !pausemenu::StepArranges(UiPauseStepNow())) return;
    const uintptr_t get = (uintptr_t)AddrAbs(kT228MenuGet);
    if (get == 0) return;
    int fault = 0;
    void* panel = UiMenuGetPod(get, &fault);
    if (panel == 0 || UiMenuVisiblePod(panel) != 1) return;
    const int rows = UiPauseForeignCountGuarded();
    if (rows < 0)
    {
        g_pmWatchOff = 1;
        ErrorLog(std::string("[UI] counting the rows of other mods on the open pause menu failed (") + (rows == -1 ? "a MyGUI throw" : "a fault") + ") - not counted again in this game; each opening still arranges them");
        return;
    }
    if (rows == g_pmForeign) return;
    UiPauseMenuArrange(panel);
    g_pmForeign = rows;   /* whatever the arranging came to, this number is dealt with */
}
/* THE PAUSE MENU CLOSED AS RESUME CLOSES IT: RESUME's own click fired, found under the menu's own root. 1 fired, 0 the menu is not open or
   has no RESUME that can be clicked, -1 a MyGUI throw, -2 a fault. At the end of the frame only, as an engine button's click is
   (UiDriveEngineClickFire). MAIN THREAD. */
static int UiPauseResumeBody(void* panel)
{
    MyGUI::Widget* root = *(MyGUI::Widget**)((char*)panel + 8);
    MyGUI::Widget* w = root != 0 ? FindByLayoutSuffix(root, "ResumeButton", 0) : 0;
    if (w == 0 || !w->getInheritedVisible() || !w->getInheritedEnabled()) return 0;
    w->eventMouseButtonClick(w);
    return 1;
}
static int UiPauseResumeCatching(void* panel)
{
    try { return UiPauseResumeBody(panel); }
    catch (...) { return -1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiPauseResumeGuarded(void* panel)
{
    __try { return UiPauseResumeCatching(panel); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
static int UiPauseMenuResume()
{
    const uintptr_t get = (uintptr_t)AddrAbs(kT228MenuGet);
    if (get == 0) return 0;
    int fault = 0;
    void* panel = UiMenuGetPod(get, &fault);
    if (panel == 0 || UiMenuVisiblePod(panel) != 1) return fault != 0 ? -2 : 0;
    return UiPauseResumeGuarded(panel);
}
/* SAVE GAME (the in-world pump's tail): a press asks the world server for a save (admin.cpp) and closes the menu; the answer is looked for
   each frame and said in this player's chat. A press while a save runs asks for nothing. A save still unanswered when this game leaves its
   world is not said. */
static int g_saveGameWaits = 0;            /* 1 = a save this game asked for has no answer yet */
static DWORD g_saveGameAtMs = 0;
static void UiSaveGameSay(int say, const std::string& why)
{
    const std::string line = saveui::SaveSayLine(say);
    ChatNoticeLine(-1, std::string(), line);
    const std::string log = "[UI] SAVE GAME: " + why + " - the chat says '" + line + "'";
    if (say == saveui::kSaySaved) DebugLog(log); else ErrorLog(log);
}
static void UiSaveGameTick(int atTitle)
{
    const int pressed = ::InterlockedExchange(&g_saveGameAsk, 0) != 0 ? 1 : 0;
    if (atTitle != 0 || !HandSaveBlocked())
    {
        if (g_saveGameWaits != 0) DebugLog("[UI] SAVE GAME: this game left its world before the save was answered - nothing said");
        g_saveGameWaits = 0;
        return;
    }
    if (pressed != 0)
    {
        const int ask = AdminWorldSaveAsk();
        const int closed = UiPauseMenuResume();
        const int say = saveui::AfterAsk(ask);
        DebugLog("[UI] SAVE GAME pressed: asked=" + coopui::PanelNum((long long)ask) + (ask == 1 ? " (sent to the world server)" : ask == -2 ? " (a save runs already - nothing more asked)"
                 : ask == -1 ? " (this game is not the world's owner)" : " (no link to the world server)") + ", menu closed=" + coopui::PanelNum((long long)closed));
        if (say == saveui::kSayWait) { g_saveGameWaits = 1; g_saveGameAtMs = ::GetTickCount(); return; }
        if (say != saveui::kSayNothing) UiSaveGameSay(say, "not asked");
    }
    if (g_saveGameWaits == 0) return;
    std::string folder;
    const int state = AdminWorldSaveState(&folder);
    const int say = saveui::AfterState(state);
    if (say == saveui::kSayWait) return;
    g_saveGameWaits = 0;
    UiSaveGameSay(say, "answered after " + coopui::PanelNum((long long)(DWORD)(::GetTickCount() - g_saveGameAtMs)) + " ms: "
                       + (state >= 0 ? std::string(worldsave::SaveCodeName(state)) : state == -3 ? std::string("the link ended first") : std::string("no save is known"))
                       + (folder.empty() ? std::string() : ", save '" + folder + "'"));
}
static MyGUI::Widget* UiHostingRootMake(MyGUI::Gui* gui, int vw, int vh)
{
    const char* layers[2] = { kHlLayer, kHlLayerAlt };
    for (int k = 0; k < 2; ++k)
    {
        MyGUI::Widget* w = gui->createWidgetT(std::string("Widget"), std::string("PanelEmpty"), MyGUI::IntCoord(0, 0, vw, vh), MyGUI::Align::Default,
                                              std::string(layers[k]), std::string(kHostingRootName));
        if (w == 0) return 0;
        if (w->getLayer() != 0) return w;
        gui->destroyWidget(w);
    }
    return 0;
}
static void UiHostingWorldClose(MyGUI::Gui* gui, MyGUI::Widget* panel, MyGUI::Widget* root, const char* how)
{
    const int opts = g_optInWorld;
    if (opts != 0) UiOptTipDrop(gui);   /* GAME OPTIONS' hover note is the panel's child: its state goes with it */
    g_optInWorld = 0;
    g_optWorldDone = 0;
    g_optModsAsking = 0;   /* T-247 review fold (NOTE 7): the WORLD'S MODS question goes with the in-world panel (every close road passes here) */
    if (panel != 0) PanelDestroy(gui, panel);
    if (root != 0) gui->destroyWidget(root);
    ::InterlockedExchange(&g_panelWanted, 0);
    g_panelWorld = 0;
    g_panelScreen = 0;
    g_hwSettleMs = 0;
    UiRectForget(g_rectHosting);
    ::InterlockedIncrement64(&g_hostingWorldClosed);
    DebugLog(std::string(opts != 0 ? "[UI] GAME OPTIONS closed in the world (" : "[UI] the HOSTING window closed (") + how
             + (g_hwAtTitle != 0 ? ") - this game is at the title" : ") - the pause menu is under it"));
}
static void UiHostingWorldOpen()
{
    if (!HandSaveBlocked() || !PanelHostingNow() || UiPauseMenuVisible() != 1)
    {
        DebugLog("[UI] HOSTING pressed, but this game does not host a multiplayer world now or the pause menu is closed - nothing opened");
        return;
    }
    PanelDefaults();
    g_panelFailStreak = 0;
    g_profDlg = 0;
    ::InterlockedExchange(&g_uiAction, (LONG)kActNone);
    PanelHostingOpen();
    ::InterlockedExchange(&g_panelWanted, 1);
    g_panelWorld = 1;
    UiRectForget(g_rectHosting);
    ::InterlockedIncrement64(&g_hostingWorldOpened);
    DebugLog("[UI] HOSTING pressed on the pause menu - the HOSTING window opens over it (the game stays paused)");
}
/* GAME OPTIONS from the MULTIPLAYER window (mockups-t1158.md screens 3 and 6): screen 6 on the running world's rules, built over the pause
   menu as the HOSTING window is (the same layer, the same close by DONE, the X or ESC). Every player's game opens it; only an admin's
   controls work (PanelPushOptions). */
static void UiOptWorldOpen()
{
    if (!HandSaveBlocked() || UiPauseMenuVisible() != 1)
    {
        DebugLog("[UI] GAME OPTIONS pressed, but this game is not in a multiplayer world now or the pause menu is closed - nothing opened");
        return;
    }
    PanelDefaults();
    g_panelFailStreak = 0;
    g_profDlg = 0;
    ::InterlockedExchange(&g_uiAction, (LONG)kActNone);
    const int fromWorld = PanelOptOpenInWorld();
    ::InterlockedExchange(&g_panelWanted, 1);
    g_panelWorld = 1;
    UiRectForget(g_rectHosting);
    const int admin = UiOptAdminNow();
    DebugLog("[UI] GAME OPTIONS opened in the world '" + g_optWorldTitle + "': admin=" + coopui::PanelNum((long long)admin) + ", "
             + coopui::PanelNum((long long)fromWorld) + " of " + coopui::PanelNum((long long)coopui::kOptCount) + " rows from the world's rules"
             + (admin != 0 ? std::string(" - the controls work; a change goes at DONE") : std::string(" - every arrow, tick box and DEFAULTS greyed, the admin line shown")));
}
static void UiHostingWorldBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return;
    if (g_hwAtTitle != 0)   /* this game left its world with the window open (a drop to the title): the window closes, nothing more */
    {
        ::InterlockedExchange(&g_hostingAsk, 0);
        ::InterlockedExchange(&g_optWorldAsk, 0);
        g_hwServerGone = 0;
        MyGUI::Widget* root0 = gui->findWidgetT(std::string(kHostingRootName), false);
        MyGUI::Widget* panel0 = gui->findWidgetT(NM().panel, false);
        MyGUI::Widget* up = panel0;
        for (int d = 0; up != 0 && d < 40; ++d, up = up->getParent()) if (up == root0) break;
        if (root0 != 0 && up == root0) { UiHostingWorldClose(gui, panel0, root0, "this game left the multiplayer world"); return; }
        /* no HOSTING panel on its layer: a panel the title built for itself is the title's and stays; only the layer goes */
        if (root0 != 0) gui->destroyWidget(root0);
        g_panelWorld = 0;
        g_optInWorld = 0;
        g_hwSettleMs = 0;
        UiRectForget(g_rectHosting);
        ::InterlockedIncrement64(&g_hostingWorldClosed);
        DebugLog("[UI] the HOSTING window's layer closed at the title (this game left the multiplayer world; the panel was already gone)");
        return;
    }
    if (::InterlockedExchange(&g_hostingAsk, 0) != 0 && g_panelWorld == 0) UiHostingWorldOpen();
    if (::InterlockedExchange(&g_optWorldAsk, 0) != 0)
    {
        if (g_panelWorld == 0) UiOptWorldOpen();
        else DebugLog("[UI] GAME OPTIONS pressed, but the panel's window is already open over the pause menu - nothing more opened");
    }
    if (g_panelWorld == 0) return;
    const UiNames& n = NM();
    const LONG act = ::InterlockedExchange(&g_uiAction, (LONG)kActNone);
    MyGUI::Widget* panel = gui->findWidgetT(n.panel, false);
    MyGUI::Widget* root = gui->findWidgetT(std::string(kHostingRootName), false);
    if (g_hwServerGone != 0)   /* the world server stopped (UiHostingServerWatch): the window closes, the menu loses HOSTING */
    {
        g_hwServerGone = 0;
        UiHostingWorldClose(gui, panel, root, "the world server stopped");
        UiPauseMenuRearrange();
        return;
    }
    const bool built = panel != 0 && ::InterlockedCompareExchange(&g_panelBuiltOk, 0, 0) != 0;
    if (built && UiPauseMenuVisible() == 0)
    {
        UiHostingWorldClose(gui, panel, root, "ESC");
        const int rr = UiPauseMenuReshow();
        if (rr != 1) ErrorLog("[UI] the pause menu could not be opened again after ESC over the HOSTING window (" + coopui::PanelNum((long long)rr) + ")");
        return;
    }
    if ((act == kActBack && g_panelScreen != 9) || act == kActClose) { UiHostingWorldClose(gui, panel, root, act == kActBack ? "BACK" : "the window's X or ESC"); return; }   /* INVITE FRIENDS' BACK returns to HOSTING */
    if (panel != 0) PanelMirror(gui, act != kActNone ? 1 : 0);
    if (act != kActNone) { ::InterlockedIncrement64(&g_uiActionsRun); PanelApply(gui, (int)act, panel != 0 ? 1 : 0); }
    if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) == 0 || (g_optInWorld != 0 ? (g_panelScreen != 6 || g_optWorldDone != 0) : (g_panelScreen != 5 && g_panelScreen != 9)))
    {
        UiHostingWorldClose(gui, panel, root, g_optInWorld == 0 ? "it left the HOSTING screen" : g_optWorldDone != 0 ? "DONE" : "it left the GAME OPTIONS screen");
        return;
    }
    if (panel != 0 && !built) { PanelDestroy(gui, panel); panel = 0; }
    int vw = 1280, vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
    /* The window resized: once the new size has held still for kPanelResizeSettleMs (the title panel's settle rule), the root
       and the panel are made again at it. */
    if (root != 0 && (root->getWidth() != vw || root->getHeight() != vh))
    {
        const DWORD now = ::GetTickCount();
        if (g_hwSettleMs == 0 || vw != g_hwSettleW || vh != g_hwSettleH) { g_hwSettleMs = (now == 0) ? 1 : now; g_hwSettleW = vw; g_hwSettleH = vh; }
        else if ((DWORD)(now - g_hwSettleMs) >= (DWORD)coopui::kPanelResizeSettleMs)
        {
            g_hwSettleMs = 0;
            if (panel != 0) PanelDestroy(gui, panel);
            gui->destroyWidget(root);
            panel = 0;
            root = 0;
            UiRectForget(g_rectHosting);
        }
    }
    else g_hwSettleMs = 0;
    if (root == 0)
    {
        root = UiHostingRootMake(gui, vw, vh);
        if (root == 0)
        {
            if (g_hwRootFailLogged++ == 0) ErrorLog("[UI] the HOSTING window's layer could not be made (neither Info nor Popup) - the window is not shown");
            if (panel != 0) PanelDestroy(gui, panel);
            UiHostingWorldClose(gui, 0, 0, "its layer could not be made");
            return;
        }
    }
    if (panel == 0)
    {
        PanelBuild(gui, root);
        if (::InterlockedCompareExchange(&g_panelBuiltOk, 0, 0) != 0) panel = gui->findWidgetT(n.panel, false);
        if (panel != 0) UiFocusPanel(gui);   /* the window's own key handler hears ESC first */
    }
    if (panel != 0)
    {
        PanelPushStatus(gui, act != kActNone ? 1 : 0);
        if (g_optInWorld != 0)
        {
            if (PanelOptWorldRefresh() != 0) PanelPushOptions(gui);   /* another admin's change reached this game: the untouched rows follow */
            if (UiOptControlsLit() != g_optCtlShown)   /* the admin standing changed while the screen is up: the controls follow it */
            {
                const int was = g_optCtlShown;
                PanelPushOptions(gui);
                if (was >= 0) DebugLog(std::string("[UI] GAME OPTIONS in the world: admin=") + (g_optCtlShown != 0 ? "1 - the controls work now" : "0 - the controls are greyed now"));
            }
            UiOptTipTick(gui, panel);   /* the rows' hover notes, as on the title screen */
        }
        UiLogRect(g_optInWorld != 0 ? "options-window" : "hosting-window", panel, g_rectHosting);
    }
}
static int UiHostingWorldCatching()
{
    try { UiHostingWorldBody(); return 0; }
    catch (...) { return 1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiHostingWorldGuarded()
{
    __try { return UiHostingWorldCatching(); }
    __except (UiFilter(GetExceptionCode())) { return 2; }
}
/* After a fault the window is closed; a memory fault, or a third fault of any kind, turns the window off for the process (the
   HOSTING row still opens nothing, and says so in the log). */
static void UiHostingWorldDropBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return;
    MyGUI::Widget* root = gui->findWidgetT(std::string(kHostingRootName), false);
    if (root != 0) gui->destroyWidget(root);
}
static int UiHostingWorldDropCatching()
{
    try { UiHostingWorldDropBody(); return 0; }
    catch (...) { return 1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiHostingWorldDropGuarded()
{
    __try { return UiHostingWorldDropCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
}
static void UiHostingWorldTick(int atTitle)
{
    g_hwAtTitle = atTitle != 0 ? 1 : 0;
    if (g_hwAtTitle != 0 && g_panelWorld == 0) return;   /* at the title only a HOSTING window left open from the world is acted on */
    if (g_hwAtTitle == 0 && UiHostingServerWatch() != 0)   /* the world server watch runs in a world only (the title polls it itself) */
    {
        if (g_panelWorld != 0 && g_hwOff == 0) g_hwServerGone = 1;   /* the window closes inside its guarded frame first */
        else UiPauseMenuRearrange();
    }
    if (g_hwAtTitle == 0) UiPauseForeignWatch();
    if (g_hwOff != 0)
    {
        if (::InterlockedExchange(&g_hostingAsk, 0) != 0) DebugLog("[UI] HOSTING pressed, but the HOSTING window is off after a fault this game - nothing opened");
        if (::InterlockedExchange(&g_optWorldAsk, 0) != 0) DebugLog("[UI] GAME OPTIONS pressed, but the panel's window over the pause menu is off after a fault this game - nothing opened");
        return;
    }
    if (g_panelWorld == 0 && g_hwServerGone == 0 && ::InterlockedCompareExchange(&g_hostingAsk, 0, 0) == 0 && ::InterlockedCompareExchange(&g_optWorldAsk, 0, 0) == 0) return;
    const int r = UiHostingWorldGuarded();
    if (r == 0) return;
    const unsigned long code = (unsigned long)(LONG)g_uiLastCode;
    ++g_hwFaults;
    if (r == 2 && UiIsMemoryFault(code) != 0) g_hwFaults = 3;
    ::InterlockedExchange(&g_panelBuiltOk, 0);
    ::InterlockedExchange(&g_panelWanted, 0);
    g_panelWorld = 0;
    g_panelScreen = 0;
    g_optInWorld = 0;
    (void)UiHostingWorldDropGuarded();
    if (g_hwFaults >= 3) g_hwOff = 1;
    char b[240];
    _snprintf(b, 239, "[UI] the HOSTING window faulted (%s, code 0x%08lX) - it is closed%s", r == 1 ? "a C++ throw" : "an SEH fault", code,
              g_hwOff != 0 ? " and off for the rest of this game" : "; HOSTING opens it again");
    b[239] = 0;
    ErrorLog(b);
}

/* T-1153 (owner 1245) - THE MULTIPLAYER WINDOW: a small window over the pause menu in the look of the mod's other boxes
   (Kenshi_WindowC - a title bar, no X - titled MULTIPLAYER, on the "Info" layer, "Popup" when Info is unknown; not movable;
   modal, so the menu under it cannot be clicked while it is up).  A heading, NAME TAGS ON OTHER PLAYERS' CHARACTERS
   (Kenshi_TextboxPaintedText), then three rows - a tick box on the game's own Kenshi_TickBoxSkin and its label in
   Kenshi_TextboxStandardText: Player name, Character name, Faction or team name - and DONE (Kenshi_Button1) bottom-right.
   A click on a tick box turns that part of the name tags over other players' characters off or on at once (TagPartsSet: a
   part off is left out of the tag, all three off hide it) and writes tags.cfg in this computer's data folder (tagcfg.h:
   tagPlayer / tagCharacter / tagFaction, 1 = on).  It changes only what this player sees; nothing of it is stored in the
   world or sent to another game.  tags.cfg is read once, on the first in-world frame of a multiplayer world (no file or no
   key = on).  DONE and ESC close the window and leave the player on the pause menu: the engine's own ESC closes the menu
   (MyGUI hears the key first, then the engine's toggle), so a menu found closed while the window is up is that ESC, and the
   menu is opened again through the engine's own show, as the HOSTING window does.  Leaving the multiplayer world closes it.
   MAIN THREAD: the in-world pump's tail (UiDriveEngineClickFlush(0)) and the title's (UiDriveEngineClickFlush(1)), where a window
   left open when this game left its world closes; the click and key handlers only write interlocked flags. */
static const char* const kMpWinName   = "SWMultiplayerWindow";
static const char* const kMpHeadName  = "SWMultiplayerTagsHead";
static const char* const kMpDoneName  = "SWMultiplayerDone";
static const char* const kMpTickName[3]  = { "SWMultiplayerTagPlayer", "SWMultiplayerTagCharacter", "SWMultiplayerTagFaction" };
static const char* const kMpLabelName[3] = { "SWMultiplayerTagPlayerLabel", "SWMultiplayerTagCharacterLabel", "SWMultiplayerTagFactionLabel" };
static const char* const kMpLabelText[3] = { "Player name", "Character name", "Faction or team name" };
/* ADMIN PASSWORD (mockups-t1158.md screen 3), on the owner's own game only: its heading, the box (stars unless SHOW is down), SHOW,
   and the line under the box (the hint; no minimum length, owner 1368). DONE sends a typed
   password through admin.cpp AdminSetPassword; the box's text is read only there, taken out of the box at once and wiped once sent,
   and never logged. An empty box leaves the password as it is. ESC closes without sending. */
static const char* const kMpPwHeadName = "SWMultiplayerAdminPwHead";
static const char* const kMpPwEditName = "SWMultiplayerAdminPwEdit";
static const char* const kMpPwShowName = "SWMultiplayerAdminPwShow";
static const char* const kMpPwNoteName = "SWMultiplayerAdminPwNote";
static const char* const kMpOptsName   = "SWMultiplayerGameOptions";   /* GAME OPTIONS, left of DONE, on every player's game: screen 6 */
static volatile LONG g_mpToggle[3] = { 0, 0, 0 };   /* a tick box clicked (its handler); taken by the tick */
static volatile LONG g_mpClose = 0;                 /* ESC heard by the window */
static volatile LONG g_mpDone = 0;                  /* DONE pressed */
static volatile LONG g_mpPwShow = 0;                /* SHOW pressed */
static volatile LONG g_mpOpts = 0;                  /* GAME OPTIONS pressed */
static int g_mpPwPart = 0, g_mpPwShown = 0;         /* the window was built with ADMIN PASSWORD; its text shown (SHOW down) */
static int g_mpOpen = 0, g_mpCfgRead = 0, g_mpFaults = 0, g_mpOff = 0;
static tagcfg::Parts g_mpParts = tagcfg::Defaults();   /* what the tags show now, and what tags.cfg was last written with */
static void OnMpTickPlayer(MyGUI::Widget* /*sender*/)    { ::InterlockedExchange(&g_mpToggle[0], 1); }
static void OnMpTickCharacter(MyGUI::Widget* /*sender*/) { ::InterlockedExchange(&g_mpToggle[1], 1); }
static void OnMpTickFaction(MyGUI::Widget* /*sender*/)   { ::InterlockedExchange(&g_mpToggle[2], 1); }
static void OnMpDone(MyGUI::Widget* /*sender*/)          { ::InterlockedExchange(&g_mpDone, 1); }
static void OnMpPwShow(MyGUI::Widget* /*sender*/)        { ::InterlockedExchange(&g_mpPwShow, 1); }
static void OnMpOpts(MyGUI::Widget* /*sender*/)          { ::InterlockedExchange(&g_mpOpts, 1); }
static void OnMpKey(MyGUI::Widget* /*sender*/, MyGUI::KeyCode key, MyGUI::Char /*ch*/) { if (key == MyGUI::KeyCode::Escape) ::InterlockedExchange(&g_mpClose, 1); }
static int UiMpClamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static bool UiMpPart(const tagcfg::Parts& p, int i) { return i == 0 ? p.player : (i == 1 ? p.character : p.faction); }
/* <data folder>\tags.cfg, beside player.cfg; "" when there is no data folder. */
static std::string UiMpCfgPath()
{
    std::string d = ConfigDataDir();
    if (d.empty()) return std::string();
    const char c = d[d.size() - 1];
    if (c != '\\' && c != '/') d += '\\';
    return d + tagcfg::kFileName;
}
/* The whole file written through <path>.new and a rename, so a reader sees the old file or the new one. */
static bool UiMpCfgWrite(const std::string& path, const std::string& body)
{
    const std::string tmp = path + ".new";
    HANDLE h = U8CreateFile(tmp.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    const BOOL ok = ::WriteFile(h, body.data(), (DWORD)body.size(), &wrote, 0);
    ::FlushFileBuffers(h);
    ::CloseHandle(h);
    if (!ok || wrote != (DWORD)body.size()) { U8DeleteFile(tmp.c_str()); return false; }
    if (!U8MoveFileEx(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { U8DeleteFile(tmp.c_str()); return false; }
    return true;
}
static void UiMpPartsApply() { TagPartsSet(g_mpParts.player, g_mpParts.character, g_mpParts.faction); }
static void UiMpPartsLoad()
{
    g_mpCfgRead = 1;
    const std::string path = UiMpCfgPath();
    std::string text;
    const bool read = !path.empty() && PanelReadSmall(path, &text);
    g_mpParts = tagcfg::Parse(read ? text : std::string());
    UiMpPartsApply();
    DebugLog("[UI] name tag parts " + tagcfg::Words(g_mpParts) + (read ? " (read from tags.cfg)" : " (no tags.cfg: every part on)"));
}
static void UiMpPartsSave()
{
    const std::string path = UiMpCfgPath();
    if (path.empty() || !UiMpCfgWrite(path, tagcfg::Format(g_mpParts)))
    {
        ErrorLog("[UI] name tag parts " + tagcfg::Words(g_mpParts) + " shown now but NOT saved (tags.cfg could not be written"
                 + std::string(path.empty() ? ": no data folder)" : ")"));
        return;
    }
    DebugLog("[UI] name tag parts " + tagcfg::Words(g_mpParts) + " saved to tags.cfg");
}
/* the ADMIN PASSWORD box's text as typed, into *out, and the box emptied: MyGUI holds a typed '#' as "##", made one '#' in place */
static void UiMpPwTake(MyGUI::EditBox* e, std::string* out)
{
    out->clear();
    const char* p = e->getCaption().asUTF8_c_str();
    if (p != 0) out->assign(p);
    size_t w = 0;
    for (size_t r = 0; r < out->size(); ++r)
    {
        (*out)[w++] = (*out)[r];
        if ((*out)[r] == '#' && r + 1 < out->size() && (*out)[r + 1] == '#') ++r;
    }
    if (w < out->size()) { ::SecureZeroMemory(&(*out)[w], out->size() - w); out->resize(w); }
    e->setCaption(MyGUI::UString(""));
}
/* DONE with the ADMIN PASSWORD part: the box's text sent (an empty box leaves the password as it is) */
static void UiMpPwDone(MyGUI::Gui* gui)
{
    MyGUI::EditBox* e = UiEdit(gui, std::string(kMpPwEditName));
    if (e == 0) return;
    std::string pw;
    UiMpPwTake(e, &pw);
    AdminSetPassword(&pw, "the MULTIPLAYER window's DONE");   /* wipes pw */
    if (!pw.empty()) ::SecureZeroMemory(&pw[0], pw.size());
}
static void UiMpWindowClose(MyGUI::Gui* gui, const char* how)
{
    MyGUI::Widget* w = gui->findWidgetT(std::string(kMpWinName), false);
    if (w != 0)
    {
        MyGUI::EditBox* pe = g_mpPwPart != 0 ? UiEdit(gui, std::string(kMpPwEditName)) : 0;
        if (pe != 0) pe->setCaption(MyGUI::UString(""));   /* a password typed and not sent leaves with the window */
        MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
        if (im != 0) { im->removeWidgetModal(w); im->resetKeyFocusWidget(); }
        gui->destroyWidget(w);
    }
    g_mpOpen = 0;
    ::InterlockedExchange(&g_mpClose, 0);
    ::InterlockedExchange(&g_mpDone, 0);
    ::InterlockedExchange(&g_mpPwShow, 0);
    ::InterlockedExchange(&g_mpOpts, 0);
    g_mpPwPart = 0; g_mpPwShown = 0;
    for (int i = 0; i < 3; ++i) ::InterlockedExchange(&g_mpToggle[i], 0);
    DebugLog(std::string("[UI] the MULTIPLAYER window closed (") + how + (HandSaveBlocked() ? ") - the pause menu is under it" : ") - not in a multiplayer world now"));
}
typedef void (*UiMpClickFn)(MyGUI::Widget*);
/* Built at a row height read from the window size (Kenshi's own text scales with it), the window exactly as tall as its rows,
   centred.  false = not built (nothing left on screen). */
static bool UiMpWindowBuild(MyGUI::Gui* gui)
{
    int vw = 1280, vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& vs = rm->getViewSize(); if (vs.width > 0 && vs.height > 0) { vw = vs.width; vh = vs.height; } }
    if (vw < 560 || vh < 400) return false;
    const int W0 = UiMpClamp(vw * 34 / 100, 520, vw - 20);   /* the size it is made at; T-1631 sets its own below */
    MyGUI::Widget* raw = 0;
    const char* layers[2] = { kHlLayer, kHlLayerAlt };
    for (int k = 0; k < 2 && raw == 0; ++k)
    {
        MyGUI::Widget* x = gui->createWidgetT(std::string("Window"), std::string("Kenshi_WindowC"), MyGUI::IntCoord((vw - W0) / 2, vh / 4, W0, 400),
                                              MyGUI::Align::Default, std::string(layers[k]), std::string(kMpWinName));
        if (x == 0) break;
        if (x->getLayer() != 0) raw = x;
        else gui->destroyWidget(x);
    }
    MyGUI::Window* win = raw != 0 ? raw->castType<MyGUI::Window>(false) : 0;
    MyGUI::Widget* cl = win != 0 ? win->getClientWidget() : 0;
    if (cl == 0) { if (raw != 0) gui->destroyWidget(raw); return false; }
    win->setMovable(false);
    win->setCaption(MyGUI::UString("MULTIPLAYER"));
    win->eventKeyButtonPressed += MyGUI::newDelegate(OnMpKey);
    win->setNeedKeyFocus(true);
    /* the rows: the heading, the three tick boxes with their labels, then DONE on the right.
       T-1631 (the tight-menus page): sized by the game font, not the screen.  A hidden copy of the heading (its skin, its words)
       gives the font's line height (getFontHeight) and the heading's drawn width (TextBox::getTextSize) - the widest row.  A box or
       button is a panel row (2.25 lines, coopui::PanelRowHOfLine); a heading or tick-box line three quarters of one; the small gap
       between the rows of a group, half a row between groups and at the sides, a quarter row above and below; DONE a quarter of
       the width.  MyGUI reporting no line height: coopui::PanelLineHGuess (counted in g_uiTextMeasureFallback). */
    const int frameH = raw->getHeight() - cl->getHeight();
    const int frameW = raw->getWidth() - cl->getWidth();
    int lineH = 0, headPx = 0;
    {
        MyGUI::Widget* pw = Mk(cl, "TextBox", "Kenshi_TextboxPaintedText", 0, 0, 8, 8, "SWMpLineProbe");
        MyGUI::TextBox* pt = pw != 0 ? pw->castType<MyGUI::TextBox>(false) : 0;
        if (pt != 0)
        {
            pt->setVisible(false);
            pt->setCaption(MyGUI::UString("NAME TAGS ON OTHER PLAYERS' CHARACTERS"));
            headPx = pt->getTextSize().width;
            MyGUI::ISubWidgetText* st = pt->getSubWidgetText();
            lineH = st != 0 ? st->getFontHeight() : 0;
        }
        if (lineH <= 0) { lineH = coopui::PanelLineHGuess(vh); ::InterlockedIncrement64(&g_uiTextMeasureFallback); }
    }
    const int rowH = coopui::PanelRowHOfLine(lineH);
    const int lineRowH = rowH * 3 / 4;   /* the heading's and each tick box's line */
    const int gapS = coopui::PanelGapOf(rowH);
    const int pad = coopui::PanelPadXOf(rowH), padY = coopui::PanelPadYOf(rowH);
    int innerW = (68 * lineH) / 4;   /* the page's 280 px window at a 14 px line, less its frame and sides */
    if (headPx + gapS > innerW) innerW = headPx + gapS;
    if (innerW > vw - 20 - 2 * pad - frameW) innerW = vw - 20 - 2 * pad - frameW;
    const int W = innerW + 2 * pad + frameW;
    const int tick = lineRowH * 4 / 5;
    int y = padY;
    const int headY = y;   y += lineRowH + gapS;
    int rowY[3];
    for (int i = 0; i < 3; ++i) { rowY[i] = y; y += lineRowH + (i < 2 ? gapS : 0); }
    /* ADMIN PASSWORD under the tick boxes, on the owner's own game only: its heading, the box with SHOW, the line under the box */
    const bool pwPart = AdminOwnerNow();
    int pwHeadY = 0, pwBoxY = 0, pwNoteY = 0;
    if (pwPart)
    {
        y += rowH / 2;
        pwHeadY = y; y += lineRowH + gapS;
        pwBoxY = y;  y += rowH + gapS;
        pwNoteY = y; y += lineRowH;
    }
    y += rowH / 2;
    const int btnY = y;    const int btnH = rowH;   y += btnH + padY;
    const int H = y + frameH;
    raw->setCoord(MyGUI::IntCoord((vw - W) / 2, (vh - H) / 2, W, H));
    const int btnW = coopui::PanelBottomBtnW(innerW);
    bool ok = true;
    MyGUI::Widget* hw = Mk(cl, "TextBox", "Kenshi_TextboxPaintedText", pad, headY, innerW, lineRowH, kMpHeadName);
    MyGUI::TextBox* head = hw != 0 ? hw->castType<MyGUI::TextBox>(false) : 0;
    if (head != 0)
    {
        head->setCaption(MyGUI::UString("NAME TAGS ON OTHER PLAYERS' CHARACTERS"));
        head->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter);
    }
    else ok = false;
    const UiMpClickFn fns[3] = { &OnMpTickPlayer, &OnMpTickCharacter, &OnMpTickFaction };
    for (int i = 0; i < 3; ++i)
    {
        MyGUI::Widget* bw = Mk(cl, "Button", "Kenshi_TickBoxSkin", pad, rowY[i] + (lineRowH - tick) / 2, tick, tick, kMpTickName[i]);
        MyGUI::Button* b = bw != 0 ? bw->castType<MyGUI::Button>(false) : 0;
        MyGUI::Widget* lw = Mk(cl, "TextBox", "Kenshi_TextboxStandardText", pad + tick + pad / 2, rowY[i], innerW - tick - pad / 2, lineRowH, kMpLabelName[i]);
        MyGUI::TextBox* l = lw != 0 ? lw->castType<MyGUI::TextBox>(false) : 0;
        if (b == 0 || l == 0) { ok = false; continue; }
        b->setStateSelected(UiMpPart(g_mpParts, i));
        b->eventMouseButtonClick += MyGUI::newDelegate(fns[i]);
        b->eventKeyButtonPressed += MyGUI::newDelegate(OnMpKey);
        l->setCaption(MyGUI::UString(kMpLabelText[i]));
        UiTextOnDark(l);
        l->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter);
        l->setNeedMouseFocus(true);                        /* a click on the words ticks the box, as a click on the box does */
        l->eventMouseButtonClick += MyGUI::newDelegate(fns[i]);
    }
    g_mpPwPart = 0; g_mpPwShown = 0;
    if (pwPart)
    {
        const int showW = UiMpClamp(innerW / 5, 90, innerW / 3);
        MyGUI::Widget* phw = Mk(cl, "TextBox", "Kenshi_TextboxPaintedText", pad, pwHeadY, innerW, lineRowH, kMpPwHeadName);
        MyGUI::Widget* pew = Mk(cl, "EditBox", "Kenshi_EditBox", pad, pwBoxY, innerW - showW - pad / 2, rowH, kMpPwEditName);
        MyGUI::Widget* psw = Mk(cl, "Button", "Kenshi_Button1", pad + innerW - showW, pwBoxY, showW, rowH, kMpPwShowName);
        MyGUI::Widget* pnw = Mk(cl, "TextBox", "Kenshi_TextboxStandardText", pad, pwNoteY, innerW, lineRowH, kMpPwNoteName);
        MyGUI::TextBox* ph = phw != 0 ? phw->castType<MyGUI::TextBox>(false) : 0;
        MyGUI::EditBox* pe = pew != 0 ? pew->castType<MyGUI::EditBox>(false) : 0;
        MyGUI::Button* ps = psw != 0 ? psw->castType<MyGUI::Button>(false) : 0;
        MyGUI::TextBox* pn = pnw != 0 ? pnw->castType<MyGUI::TextBox>(false) : 0;
        if (ph == 0 || pe == 0 || ps == 0 || pn == 0) ok = false;
        else
        {
            ph->setCaption(MyGUI::UString(adminwords::PasswordHead()));
            ph->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter);
            pe->setEditMultiLine(false);
            pe->setMaxTextLength(adminwords::kPasswordBoxChars);
            pe->setEditPassword(true);
            pe->setCaption(MyGUI::UString(""));
            pe->eventKeyButtonPressed += MyGUI::newDelegate(OnMpKey);
            ps->setCaption(MyGUI::UString(adminwords::PasswordShowWord()));
            ps->setStateSelected(false);
            ps->eventMouseButtonClick += MyGUI::newDelegate(OnMpPwShow);
            ps->eventKeyButtonPressed += MyGUI::newDelegate(OnMpKey);
            pn->setCaption(MyGUI::UString(adminwords::PasswordHint()));
            UiTextOnDark(pn);
            pn->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter);
            g_mpPwPart = 1;
        }
    }
    MyGUI::Widget* dw = Mk(cl, "Button", "Kenshi_Button1", pad + innerW - btnW, btnY, btnW, btnH, kMpDoneName);
    MyGUI::Button* done = dw != 0 ? dw->castType<MyGUI::Button>(false) : 0;
    if (done != 0)
    {
        done->setCaption(MyGUI::UString("DONE"));
        done->eventMouseButtonClick += MyGUI::newDelegate(OnMpDone);
        done->eventKeyButtonPressed += MyGUI::newDelegate(OnMpKey);
    }
    else ok = false;
    {   /* GAME OPTIONS (mockups-t1158.md screen 3) on DONE's row at the left: the world's rules (screen 6) */
        const int optsW = UiMpClamp(innerW * 2 / 5, btnW, innerW - btnW - pad);
        MyGUI::Widget* ow = Mk(cl, "Button", "Kenshi_Button1", pad, btnY, optsW, btnH, kMpOptsName);
        MyGUI::Button* ob = ow != 0 ? ow->castType<MyGUI::Button>(false) : 0;
        if (ob != 0)
        {
            ob->setCaption(MyGUI::UString("GAME OPTIONS"));
            ob->eventMouseButtonClick += MyGUI::newDelegate(OnMpOpts);
            ob->eventKeyButtonPressed += MyGUI::newDelegate(OnMpKey);
        }
        else ok = false;
    }
    if (!ok) { gui->destroyWidget(raw); return false; }
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) { im->addWidgetModal(raw); im->setKeyFocusWidget(raw); }
    return true;
}
static void UiMpWindowBody()
{
    const bool inMp = HandSaveBlocked();
    if (g_mpCfgRead == 0 && inMp) UiMpPartsLoad();
    const bool ask = ::InterlockedExchange(&g_mpAsk, 0) != 0;
    if (g_mpOpen == 0 && !ask) return;
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return;
    if (g_mpOpen == 0)
    {
        if (!inMp || UiPauseMenuVisible() != 1)
        {
            DebugLog("[UI] MULTIPLAYER pressed, but this game is not in a multiplayer world now or the pause menu is closed - nothing opened");
            return;
        }
        ::InterlockedExchange(&g_mpClose, 0);
        ::InterlockedExchange(&g_mpDone, 0);
        ::InterlockedExchange(&g_mpPwShow, 0);
        ::InterlockedExchange(&g_mpOpts, 0);
        for (int i = 0; i < 3; ++i) ::InterlockedExchange(&g_mpToggle[i], 0);
        if (!UiMpWindowBuild(gui))
        {
            ErrorLog("[UI] MULTIPLAYER pressed, but the MULTIPLAYER window could not be built (the screen under 560x400, or a widget not made) - nothing shown");
            return;
        }
        g_mpOpen = 1;
        DebugLog("[UI] MULTIPLAYER pressed on the pause menu - the MULTIPLAYER window opens over it (name tag parts " + tagcfg::Words(g_mpParts) + ")"
                 + (g_mpPwPart != 0 ? " with ADMIN PASSWORD (the owner's own game)" : ""));
        return;
    }
    if (!inMp) { UiMpWindowClose(gui, "the multiplayer world ended"); return; }
    MyGUI::Widget* win = gui->findWidgetT(std::string(kMpWinName), false);
    if (win == 0) { UiMpWindowClose(gui, "its window was gone"); return; }
    if (UiPauseMenuVisible() == 0)
    {
        UiMpWindowClose(gui, "ESC");
        const int rr = UiPauseMenuReshow();
        if (rr != 1) ErrorLog("[UI] the pause menu could not be opened again after ESC over the MULTIPLAYER window (" + coopui::PanelNum((long long)rr) + ")");
        return;
    }
    if (::InterlockedExchange(&g_mpClose, 0) != 0) { UiMpWindowClose(gui, "ESC"); return; }
    if (::InterlockedExchange(&g_mpOpts, 0) != 0)   /* GAME OPTIONS: this window closes (a password typed and not sent goes, as at ESC) and screen 6 opens */
    {
        UiMpWindowClose(gui, "GAME OPTIONS");
        ::InterlockedExchange(&g_optWorldAsk, 1);
        return;
    }
    if (::InterlockedExchange(&g_mpDone, 0) != 0)
    {
        if (g_mpPwPart != 0) UiMpPwDone(gui);
        UiMpWindowClose(gui, "DONE");
        return;
    }
    if (::InterlockedExchange(&g_mpPwShow, 0) != 0 && g_mpPwPart != 0)
    {
        g_mpPwShown = g_mpPwShown != 0 ? 0 : 1;
        MyGUI::EditBox* pe = UiEdit(gui, std::string(kMpPwEditName));
        if (pe != 0) pe->setEditPassword(g_mpPwShown == 0);
        MyGUI::Button* ps = UiBtn(gui, std::string(kMpPwShowName));
        if (ps != 0) ps->setStateSelected(g_mpPwShown != 0);
        DebugLog(std::string("[UI] the MULTIPLAYER window's SHOW: the admin password box now shows ") + (g_mpPwShown != 0 ? "its text" : "stars"));
    }
    bool changed = false;
    for (int i = 0; i < 3; ++i)
    {
        if (::InterlockedExchange(&g_mpToggle[i], 0) == 0) continue;
        if (i == 0) g_mpParts.player = !g_mpParts.player;
        else if (i == 1) g_mpParts.character = !g_mpParts.character;
        else g_mpParts.faction = !g_mpParts.faction;
        MyGUI::Button* b = UiBtn(gui, std::string(kMpTickName[i]));
        if (b != 0) b->setStateSelected(UiMpPart(g_mpParts, i));
        changed = true;
    }
    if (changed) { UiMpPartsApply(); UiMpPartsSave(); }
    /* MyGUI's key focus kept inside the window, so ESC is heard there */
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0)
    {
        MyGUI::Widget* fw = im->getKeyFocusWidget();
        for (int d = 0; fw != 0 && d < 40; ++d, fw = fw->getParent()) if (fw == win) break;
        if (fw != win) im->setKeyFocusWidget(win);
    }
}
static int UiMpWindowCatching()
{
    try { UiMpWindowBody(); return 0; }
    catch (...) { return 1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiMpWindowGuarded()
{
    __try { return UiMpWindowCatching(); }
    __except (UiFilter(GetExceptionCode())) { return 2; }
}
static void UiMpWindowDropBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return;
    MyGUI::Widget* w = gui->findWidgetT(std::string(kMpWinName), false);
    if (w == 0) return;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) { im->removeWidgetModal(w); im->resetKeyFocusWidget(); }
    gui->destroyWidget(w);
}
static int UiMpWindowDropCatching()
{
    try { UiMpWindowDropBody(); return 0; }
    catch (...) { return 1; }
}
// The SEH frame. No local object with a destructor may appear here, and none does.
static int UiMpWindowDropGuarded()
{
    __try { return UiMpWindowDropCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
}
/* T-1154 TEST-ONLY `mpesc` (command_channel): the window's own eventKeyButtonPressed with Escape - what MyGUI delivers to the
   key-focus widget (the window keeps the key focus, UiMpWindowBody) when a player presses ESC; OnMpKey then asks for the close.
   The engine's own pause-menu toggle that follows a real ESC is not made here. */
static bool UiMpEscBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    MyGUI::Widget* w = gui != 0 ? gui->findWidgetT(std::string(kMpWinName), false) : 0;
    if (w == 0) { DebugLog("[UI] mpesc REFUSED - the MULTIPLAYER window is not open"); return false; }
    w->eventKeyButtonPressed(w, MyGUI::KeyCode::Escape, 0);
    DebugLog("[UI] mpesc FIRED - the MULTIPLAYER window's own ESC handler ran (it closes at the next in-world tick)");
    return true;
}
bool UiMpEscCommand()
{
    try { return UiMpEscBody(); }
    catch (...) { ErrorLog("[UI] mpesc threw"); return false; }
}
/* After a fault the window is closed (tags.cfg is not read again); a memory fault, or a third fault of any kind, turns the
   window off for the process (MULTIPLAYER then opens nothing, and says so in the log). */
static void UiMpWindowTick()
{
    if (g_mpOff != 0)
    {
        if (::InterlockedExchange(&g_mpAsk, 0) != 0) DebugLog("[UI] MULTIPLAYER pressed, but the MULTIPLAYER window is off after a fault this game - nothing opened");
        return;
    }
    if (g_mpOpen == 0 && ::InterlockedCompareExchange(&g_mpAsk, 0, 0) == 0 && (g_mpCfgRead != 0 || !HandSaveBlocked())) return;
    const int r = UiMpWindowGuarded();
    if (r == 0) return;
    const unsigned long code = (unsigned long)(LONG)g_uiLastCode;
    ++g_mpFaults;
    if (r == 2 && UiIsMemoryFault(code) != 0) g_mpFaults = 3;
    g_mpOpen = 0;
    g_mpCfgRead = 1;
    (void)UiMpWindowDropGuarded();
    if (g_mpFaults >= 3) g_mpOff = 1;
    char b[240];
    _snprintf(b, 239, "[UI] the MULTIPLAYER window faulted (%s, code 0x%08lX) - it is closed%s", r == 1 ? "a C++ throw" : "an SEH fault", code,
              g_mpOff != 0 ? " and off for the rest of this game" : "; MULTIPLAYER opens it again");
    b[239] = 0;
    ErrorLog(b);
}

static bool UiMenuCommandBody(const std::string& args)
{
    const uintptr_t get = (uintptr_t)AddrAbs(kT228MenuGet), show = (uintptr_t)AddrAbs(kT228MenuShow);
    const std::string why = coopui::UiMenuRefusal(args, (get != 0 && show != 0) ? 1 : 0, GameplayRunning() ? 1 : 0);
    if (!why.empty()) { DebugLog("[UI] uimenu " + args + " TEST-ONLY REFUSED - " + why); return false; }
    int fault = 0;
    void* panel = UiMenuGetPod(get, &fault);
    if (panel == 0)
    {
        ErrorLog(std::string("[UI] uimenu ingame TEST-ONLY REFUSED - the engine's menu getter ") + (fault ? "faulted" : "returned no panel") + "; the show was not called");
        return false;
    }
    const int before = UiMenuVisiblePod(panel);
    if (before == 1) { DebugLog("[UI] uimenu ingame TEST-ONLY: the in-game menu opened (it was already open; the engine's show was not called again)"); return true; }
    if (before < 0) { ErrorLog("[UI] uimenu ingame TEST-ONLY REFUSED - the menu panel's widget could not be read (" + std::string(before == -2 ? "null" : "a fault") + "); the show was not called"); return false; }
    const int rc = UiMenuShowPod(show, panel);
    const int after = UiMenuVisiblePod(panel);
    if (rc == 1 && after == 1)
    {
        DebugLog("[UI] uimenu ingame TEST-ONLY: the in-game menu opened (the engine's own getter + show, the in-game ESC route; no injected input)");
        return true;
    }
    char b[260];
    _snprintf(b, 259, "[UI] uimenu ingame TEST-ONLY REFUSED - the engine's show %s and the menu is %s (visible=%d); the engine's own guard at the top of the show may have declined it",
              rc == 1 ? "returned" : "faulted", after == 1 ? "open" : "not open", after);
    b[259] = 0;
    ErrorLog(b);
    return false;
}
/* T-510 - TEST-ONLY `hostaddr fake <ip>` | `hostaddr show` | `hostaddr hide`.  fake: the INTERNET ADDRESS row takes <ip> as if
   the router had reported it (a bench's router may not answer), so a screenshot run can show the SHOW state; it replaces an
   ask still running.  show / hide: SHOW / HIDE without a click (`uiclick hostaddrshow` is the player's road).  The address
   is never logged.  T-631: `hostaddr vpn radmin <ip>` | `hostaddr vpn hamachi <ip>` | `hostaddr vpn none` - the RADMIN /
   HAMACHI ADDRESS row as if that adapter were found (a bench may have neither VPN); its address is never logged either. */
bool UiHostAddrCommand(const std::string& args)
{
    std::string a, rest;
    coopui::UiDriveSplit(args, &a, &rest);
    if (a == "fake")
    {
        std::string kind, clean;
        coopupnp::RouterAddressPublic(rest, &kind, &clean);
        if (kind == "unreadable") { DebugLog("[UI] hostaddr fake REFUSED - not a dotted IPv4 address"); return false; }
        g_netAddrAskId = 0;
        g_netAddrLookId = 0;
        g_netAddrIp = clean;
        g_netAddrState = coopui::kNetAddrFound;
        g_netAddrPending = coopui::kNetPressNone;
        g_netAddrPushed = 0;
        DebugLog("[UI] internet address: found (TEST-ONLY hostaddr fake, a " + kind + " address)");
        return true;
    }
    if ((a == "show" || a == "hide") && rest.empty())
    {
        if (coopui::PanelNetAddrHave(g_netAddrState, g_netAddrIp) == 0) { DebugLog("[UI] hostaddr " + a + " REFUSED - no internet address"); return false; }
        g_netAddrShown = (a == "show") ? 1 : 0;
        g_netAddrPushed = 0;
        DebugLog("[UI] internet address " + std::string(g_netAddrShown != 0 ? "shown" : "hidden") + " (TEST-ONLY hostaddr " + a + ")");
        return true;
    }
    if (a == "vpn")   /* T-631 */
    {
        std::string kindWord, ipText, clean;
        coopui::UiDriveSplit(rest, &kindWord, &ipText);
        int kind = -1;
        if (kindWord == "radmin") kind = coopui::kGameVpnRadmin;
        else if (kindWord == "hamachi") kind = coopui::kGameVpnHamachi;
        else if (kindWord == "none" && ipText.empty()) kind = coopui::kGameVpnNone;
        if (kind > coopui::kGameVpnNone)
        {
            std::string addrKind;
            coopupnp::RouterAddressPublic(ipText, &addrKind, &clean);
            if (addrKind == "unreadable") kind = -1;
        }
        if (kind < 0) { DebugLog("[UI] hostaddr vpn REFUSED - usage: hostaddr vpn radmin <ip> | hostaddr vpn hamachi <ip> | hostaddr vpn none"); return false; }
        g_hostVpnKind = kind;
        g_hostVpnAddr = clean;
        g_netAddrPushed = 0;    /* the row's widgets (PanelNetAddrPush -> PanelVpnRowPush) */
        DebugLog(std::string("[UI] vpn=") + coopui::PanelGameVpnWord(kind) + " (TEST-ONLY hostaddr vpn)");
        return true;
    }
    DebugLog("[UI] hostaddr REFUSED - usage: hostaddr fake <ip> | hostaddr show | hostaddr hide | hostaddr vpn radmin|hamachi <ip> | hostaddr vpn none");
    return false;
}

bool UiMenuCommand(const std::string& args)
{
    try { return UiMenuCommandBody(args); }
    catch (...) { DebugLog("[UI] uimenu " + args + " - a C++ exception; nothing more done"); return false; }
}
/* T-201 PP6' - THE LOAD ITSELF, at the tail of a title frame (after the engine's own title update, as a queued engine click), once
   our panel's widgets are gone. The load is posted only with the profile folder's quick.save present NOW - the engine's own
   saveExists test - because a load that fails after the pump deleted the title is the T243 crash; posted = +0xA0 reads 2. */
static bool UiEngineNewGameClick(const char* why)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    std::string miss;
    MyGUI::Widget* w = gui != 0 ? UiDriveEngine(gui, "NewGameButton", 0, &miss) : 0;
    if (w == 0) { ErrorLog(std::string("[UI] NEW GAME window NOT shown (") + why + "): the NEW GAME button was not found - " + miss); return false; }
    w->eventMouseButtonClick(w);   /* the button's own delegate - Confirmed by run T568: this click opened Kenshi's NEW GAME window (the joiner's one-press NEW GAME); that the delegate is NewGameWindow's show 0x916080 is still not read in a decompile */
    DebugLog(std::string("[UI] NewGameWindow shown by ") + why + " screen=" + UiScreenSizeText());   /* T-1488: the screen size, once per click */
    return true;
}
/* IS KENSHI'S NEW GAME WINDOW UP? Its BEGIN button (a widget whose layout name ends in BeginButton) visible with every parent. The
   root that held the button at the last look is remembered and compared with the live roots (never followed), so a look walks that
   root alone while it stands; otherwise every root, bounded like UiDriveEngine. */
static MyGUI::Widget* g_ngRoot = 0;
static void UiBeginWalk(MyGUI::Widget* w, int depth, int* budget, int* found, int* shown)
{
    if (w == 0 || *shown != 0 || depth > 64 || *budget <= 0) return;
    --*budget;
    if (NameCarriesLayoutSuffix(w->getName(), "BeginButton"))
    {
        *found = 1;
        if (w->getInheritedVisible()) { *shown = 1; return; }
    }
    const size_t n = w->getChildCount();
    for (size_t i = 0; i < n && *shown == 0; ++i) UiBeginWalk(w->getChildAt(i), depth + 1, budget, found, shown);
}
static std::string UiNewGameWindowGeomText()
{
    if (g_ngRoot == 0) return "(unread)";
    /* the remembered root is followed only when it is one of the live roots now (it is otherwise never followed) */
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return "(unread)";
    bool live = false;
    MyGUI::EnumeratorWidgetPtr roots = gui->getEnumerator();
    while (!live && roots.next()) live = roots.current() == g_ngRoot;
    if (!live) return "(unread)";
    const MyGUI::IntCoord c = g_ngRoot->getAbsoluteCoord();
    return coopui::PanelNum((long long)c.left) + "," + coopui::PanelNum((long long)c.top) + "," + coopui::PanelNum((long long)c.width) + "x"
           + coopui::PanelNum((long long)c.height);
}
static int UiNewGameWindowShown(MyGUI::Gui* gui)
{
    if (gui == 0) return 0;
    int budget = 20000, found = 0, shown = 0;
    if (g_ngRoot != 0)
    {
        MyGUI::EnumeratorWidgetPtr roots = gui->getEnumerator();
        while (roots.next())
            if (roots.current() == g_ngRoot) { UiBeginWalk(roots.current(), 0, &budget, &found, &shown); break; }
        if (found != 0) return shown;
        g_ngRoot = 0;
    }
    MyGUI::EnumeratorWidgetPtr all = gui->getEnumerator();
    while (shown == 0 && all.next())
    {
        int here = 0;
        UiBeginWalk(all.current(), 0, &budget, &here, &shown);
        if (here != 0 && g_ngRoot == 0) g_ngRoot = all.current();
    }
    return shown;
}
/* T-1055 (owner 1363) - THE START NAME BEGIN COMMITTED. MAIN THREAD, from settings.cpp's SaveManager::newGame pre-hook (the BEGIN
   press): the NEW GAME window's TitleTextBox, the BeginButton's sibling in Kenshi_NewGamePanel.layout, read as it shows. "?" when the
   button or the box is not found. Reads only; kept for the [WORLD] started line. */
void UiNewGameStartNote()
{
    g_ngStartName = "?";
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    MyGUI::Widget* begin = gui != 0 ? UiDriveEngine(gui, "BeginButton", 0, 0) : 0;
    MyGUI::Widget* panel = begin != 0 ? begin->getParent() : 0;
    if (panel == 0) return;
    const size_t n = panel->getChildCount();
    for (size_t i = 0; i < n; ++i)
    {
        MyGUI::Widget* w = panel->getChildAt(i);
        if (w == 0 || !NameCarriesLayoutSuffix(w->getName(), "TitleTextBox")) continue;
        MyGUI::TextBox* tb = w->castType<MyGUI::TextBox>(false);
        const char* cap = tb != 0 ? tb->getCaption().asUTF8_c_str() : 0;
        if (cap != 0) g_ngStartName = cap;
        return;
    }
}
/* T-1055: the [WORLD] started line's start and prepared fields, said once per world (store.cpp ClockNoteEpoch, the world-live edge):
   start = the name BEGIN committed when this world is a new game ('-' otherwise, '?' when no BEGIN was noted); prepared = the HOST /
   JOIN preparation still standing, or the one the first in-world tail ended. Both are cleared here for the next world. */
std::string UiWorldStartFacts(int newGame)
{
    const int phase = g_prepPhase != coopui::kPrepNone ? g_prepPhase : g_prepAtWorldPhase;
    const int mode = g_prepPhase != coopui::kPrepNone ? g_prepMode : g_prepAtWorldMode;
    const std::string start = newGame == 0 ? std::string("-") : (g_ngStartName.empty() ? std::string("?") : g_ngStartName);
    g_ngStartName.clear();
    g_prepAtWorldPhase = coopui::kPrepNone; g_prepAtWorldMode = 0;
    std::string prep = "none";
    if (phase != coopui::kPrepNone)
        prep = std::string(mode == 1 ? "HOST" : "JOIN") + (phase == coopui::kPrepArmed ? " (armed)" : phase == coopui::kPrepWindowWait ? " (NEW GAME window opening)"
               : phase == coopui::kPrepWindowSeen ? " (NEW GAME window seen)" : " (its load posted)");
    return "start='" + start + "' prepared=" + prep;
}
/* atTitle: 1 = after the title's own update (coop.cpp's title hook), 0 = the in-world tail - which never posts: the title that decided is gone. */
static void LoadTailAct(int atTitle)
{
    if (atTitle != 0 && StoreNewGameReshowTake() != 0 && UiEngineNewGameClick("the refused NEW GAME (gate)")) PrepWindowOpened();
    if (g_loadStage != 3) return;
    if (atTitle == 0)   /* T-220: reachable - between the panel closing (stage 3) and this tail the title menu is live, so the engine's own
                           LOAD / CONTINUE can take the game in-world first. The press ends as any other failed press: box D, the world left. */
    {
        /* PP6 fold-2 F2: unless it took the decided save - the open save (SaveFileSystem+0x120, the PP5 redirect's read) is g_loadFolder:
           the press is done (the right save is loading), no box, the world stays. */
        char ob[260]; ob[0] = 0;
        const int openRead = StoreOpenSaveName(ob, 260);
        ob[259] = 0;
        if (coopprof::OpenSaveIsDecidedFolder(openRead == 1, std::string(ob), g_loadFolder))
        {
            g_loadStage = 0; g_loadMode = 0; g_profBusy = 0;
            if (g_prepPhase != coopui::kPrepNone) g_prepPhase = coopui::kPrepPosted;
            DebugLog("[AUTOLOAD] the game's own CONTINUE / LOAD took the decided save '" + std::string(ob) + "' (folder '" + g_loadFolder
                     + "') before the " + std::string(g_loadVerdict == coopprof::kAutoLoadLoad ? "load" : "NEW GAME window") + " was posted - the press is done, the world stays");
            return;
        }
        LoadFail(coopui::kLoadLinkLostText, "CAN'T LOAD", "the title screen is gone before the " + std::string(g_loadVerdict == coopprof::kAutoLoadLoad ? "load" : "NEW GAME window")
                 + " - nothing posted");   /* owner 176 D */
        return;
    }
    /* T-201 PP6' fold (LOW 7): a re-link that reopened the panel since the decision (UiProfilesPoll) - never post under it. */
    if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) != 0)
    { LoadFail(coopui::kLoadLinkLostText, "CAN'T LOAD", "the panel was opened again (a re-link) after the load was decided - nothing posted"); return; }   /* owner 176 D */
    const DWORD waited = (DWORD)(::GetTickCount() - g_loadAtMs);
    if (::InterlockedCompareExchange(&g_panelBuiltOk, 0, 0) != 0)
    {
        if (waited < 5000) return;
        LoadFail(coopui::kLoadFailText, "CAN'T LOAD", "the panel did not close within 5 s");   /* owner 176 A */
        return;
    }
    std::string folder, prof;
    int found = 0, quick = 0, never = 0;
    if (StoreAutoLoadFacts(&folder, &found, &quick, &never, &prof) == 0 || folder != g_loadFolder)
    { LoadFail(coopui::kLoadLinkLostText, "CAN'T LOAD", "the world's link or the pick changed before the load"); return; }   /* owner 176 D */
    if (g_loadVerdict == coopprof::kAutoLoadLoad)
    {
        if (quick == 0) { LoadFail(coopui::kSaveNotHereText, "CAN'T LOAD", "quick.save of '" + folder + "' is gone at the moment of the load (pre-check)"); return; }
        const int posted = StoreResetCarryPost(folder);   /* Kenshi's IMPORT GAME in place of the load when this profile's save is carried into the reset world */
        if (posted == 1)
        {
            g_loadStage = 0; g_loadMode = 0; g_profBusy = 0;
            if (g_prepPhase != coopui::kPrepNone) g_prepPhase = coopui::kPrepPosted;
            DebugLog("[AUTOLOAD] load posted (code 2, or the import a [RESET] line above names) folder='" + folder + "' profile='" + prof + "'");
            return;
        }
        /* item 6: a pending request (0) is waited on - SaveManager+0xA0 read every title frame; -1 / -2 will not change: box A at once. */
        if (coopui::LoadPostStep(posted == 0 ? 0 : -1, (unsigned)waited) == coopui::kPostWait)
        {
            if (g_loadTries++ == 0) DebugLog("[AUTOLOAD] load of '" + folder + "' waits: a save request is pending (SaveManager+0xA0) - posted when it returns to 0");
            return;
        }
        LoadFail(coopui::kLoadFailText, "CAN'T LOAD", "the load of '" + folder + "' could not be posted (" + coopui::PanelNum((long long)posted)
                 + (posted == -1 ? ": no SaveManager, anySavesExist() false or +0xA0 unreadable" : posted == -2 ? ": load() posted nothing" : ": a save request stayed pending") + ")");   /* owner 176 A */
        return;
    }
    if (!UiEngineNewGameClick("autoload"))   /* the world's settings are locked in the window by settings.cpp (NgLock / detour_smNewGame) */
    { LoadFail(coopui::kLoadFailText, "CAN'T LOAD", "the NEW GAME button was not found"); return; }   /* owner 176 A: the world is left */
    g_loadStage = 0; g_loadMode = 0; g_profBusy = 0;
    PrepWindowOpened();
}
void UiDriveEngineClickFlush(int atTitle)
{
    UiHostingWorldTick(atTitle);   /* T-524: the HOSTING window over the pause menu (the in-world pump's tail); at the title a window left open from the world closes */
    UiMpWindowTick();              /* T-1153: the MULTIPLAYER window over the pause menu; tags.cfg read once in a multiplayer world. At the title too: not in
                                      a multiplayer world there (HandSaveBlocked false), so a window left open from the world closes and nothing opens */
    try { UiSaveGameTick(atTitle); UiWentBackTick(atTitle); }   /* SAVE GAME's press and answer; the line after the world went back */
    catch (...) { DebugLog("[UI] a C++ exception in SAVE GAME's or the set-back line's tick; nothing more done this frame"); }
    try { LoadTailAct(atTitle); }
    catch (...) { DebugLog("[AUTOLOAD] a C++ exception at the end of the frame; nothing more done"); }
    if (atTitle == 0 && g_prepPhase != coopui::kPrepNone) { g_prepAtWorldPhase = g_prepPhase; g_prepAtWorldMode = g_prepMode; }   /* T-1055: for the [WORLD] started line */
    if (atTitle == 0) g_prepPhase = coopui::kPrepNone;   /* in a world: the press's preparation is over */
    try { UiDriveCloseWindowRecheck(); }   /* T-906: the second read of a window closed at the previous pump's tail (before any new fire) */
    catch (...) { g_closeWinRecheck.clear(); }
    if (g_driveEngineQueued.empty()) return;
    const std::string name = g_driveEngineQueued;
    g_driveEngineQueued.clear();   /* cleared FIRST: a handler that throws or re-enters never fires it twice */
    bool ok = false;
    try { ok = UiDriveEngineClickFire(name); }
    catch (...) { DebugLog("[UI] uiclick " + name + " - a C++ exception at the end of the frame; nothing more done"); ok = false; }
    if (!ok) CommandStatusLate("error uiclick");
}

/* settings5 S5 - A MODS REFUSAL IS SAID ON THE TITLE SCREEN. store.cpp keeps the sentence (StoreModsRefusal); this raises it
   in the title-screen notice (CoopNoticeText) and the panel's status area when it changes, and takes the notice down when
   a later WELCOME lets the game in or a new press starts. Outside the SEH frame (it builds strings - C2712). */
static long long g_modsRefusalShown = -1;
static int g_modsNoticeRaised = 0;
static std::string g_modsNoticeText;   /* settings5 fold: what WE put in the notice, so clearing never takes down another feature's */
static void UiModsRefusalPoll()
{
    long long seq = 0;
    const std::string text = StoreModsRefusal(&seq);
    if (seq == g_modsRefusalShown) return;
    /* the game that was refused leaves the world in the same tick, and the leave empties the sentence (StoreLeftAtTitle): that is no answer
       from the world, so the box stays until its OK or the next press, which sets the role again */
    if (text.empty() && g_modsNoticeRaised != 0 && ConfigRole() == kRoleSingle) return;
    g_modsRefusalShown = seq;
    if (!text.empty() && g_pressBusy != 0) { DebugLog("[MODS] a refusal during a press - PressTick's box says it, no second notice"); return; }
    if (!text.empty()) { /* mp1: the panel's status says it through PanelLiveBlock's refusal line */ UiRaiseNotice(text); g_modsNoticeText = text; g_modsNoticeRaised = 1; DebugLog("[MODS] the refusal is on the title screen"); }
    else if (g_modsNoticeRaised != 0) { if (g_noticeText == g_modsNoticeText) UiClearNotice(); g_modsNoticeRaised = 0; }
}

/* prof3 - THE WORLD'S PROFILES ANSWER, HANDED TO THE PANEL (item 7 of the brief).  StoreOnProfiles runs in PumpLink on the MAIN
   thread and so does this title tick, so the hand-over is a copy and a change number - no lock - and MyGUI is touched only by
   the tick's own PanelPush (g_profPushWanted).  Outside the SEH frame: it builds strings (C2712). */
static void UiProfilesPoll()
{
    if (StoreProfilesPanelDriven() == 0) return;
    if (g_profMode == 1 && g_panelScreen == 7) return;   /* T-201 PP6': PROFILES from CHANGE shows the world's file - an answer waits */
    if (g_pressBusy != 0) return;   /* T-201 N1 fold (finding 4): a press is waiting - the list is held (its change unread) until PressTick decides; then host -> HOSTING first, joiner -> PROFILES. T552: the list's arrival is itself what ends the press (StoreLobbyAnswerGen), so the hold lasts one tick */
    std::vector<StoreProfRow> rows;
    unsigned cap = 0, select = 0;
    std::string say;
    int verdict = 0;
    const long long seq = StoreProfilesPanel(&rows, &cap, &select, &say, &verdict);
    if (seq == 0 || seq == g_profSeqSeen) return;
    g_profSeqSeen = seq;
    g_profList = rows;
    g_profCapUi = cap;
    g_profCapWorld.clear();   /* a running world's answer, not a rules.txt read */
    g_profBusy = 0;
    g_profSay = say;
    if (select != 0) g_profSel = select;
    if (PanelProfPicked() == 0)   /* T-201 PP6' (owner 159): the profile played last is picked (was: the first row) */
    {
        unsigned last = 0;
        g_profSel = coopprof::AutoPickDecide(PanelProfRowsAsProf(), 0, &last) == coopprof::kAutoPick ? last : 0u;
    }
    ++g_profListGen;   /* ui2: the list on screen is refilled, and its pick set, on the push this answer asks for */
    if (g_loadStage == 1 && g_loadMode == 1)   /* T-201 PP6' (owner 134): HOST picks by itself - PROFILES is not shown */
    {
        LoadHostPickStep(select, verdict, say);
        g_profPushWanted = 1;
        return;
    }
    if (coopui::LoadPickRefused(g_loadStage, g_loadMode, verdict) != 0)   /* T-201 PP6' fold (MED 4): JOIN's PLAY refused - the wait ends now, in the world's words */
    {
        ::InterlockedIncrement64(&g_profRefusedShown);
        LoadFail(say.empty() ? std::string(coopui::kLoadFailText) : say, "CAN'T JOIN", "the world refused the pick (verdict " + coopui::PanelNum((long long)verdict) + ")");
        g_profPushWanted = 1;
        return;
    }
    if (verdict != 0)
    {
        ::InterlockedIncrement64(&g_profRefusedShown);
        if (verdict == 1) ::InterlockedIncrement64(&g_profRefusedAtCap);   /* coopprof::kRefusedCap */
    }
    const int waiting = StoreProfilesWaiting();
    DebugLog("[UI] prof3: profiles in - " + coopui::PanelNum((long long)g_profList.size()) + " of cap " + coopui::PanelNum((long long)cap)
             + " (change " + coopui::PanelNum(seq) + ")" + (waiting ? std::string() : std::string(" - nothing waits for a pick")));
    if (waiting != 0)
    {
        if (::InterlockedCompareExchange(&g_panelWanted, 0, 0) == 0)
        {
            PanelDefaults();
            g_panelFailStreak = 0;
            PanelProfOpen();
            ::InterlockedExchange(&g_panelWanted, 1);   /* the panel comes back up for the pick */
        }
        /* The host's first list leaves the Hosting screen (or INVITE FRIENDS over it) up - its address is what the friends need - with
           Choose my profile lit; every other case, and every later answer, shows the profiles. */
        else if (!((g_panelScreen == 5 || g_panelScreen == 9) && g_profEverShown == 0) && g_panelScreen != 3 && g_panelScreen != 4 && g_panelScreen != 6
                 && g_panelScreen != coopui::kScreenSaves)
            PanelProfOpen();
        /* T-201 PP6' (owner 159): a joiner with no profile in this world gets the NEW PROFILE box, filled with PLAYER NAME - once. */
        if (g_panelMode == 1 && g_panelScreen == 7 && g_profList.empty() && g_profDlg == 0 && g_profPrefillDone == 0
            && coopui::PanelProfileNewAllowed(0u, cap) != 0)
        {
            g_profPrefillDone = 1;
            g_fNewWorld = coopcfg::CfgTrim(g_fName);
            g_dlgText.clear();
            g_profStartImport = 0;   /* T-1096 part 3: START WITH opens on "A new character" */
            g_profDlg = 1;
            DebugLog("[UI] no profile of this player in the world - the NEW PROFILE box, filled with '" + g_fNewWorld + "'");
        }
    }
    g_profPushWanted = 1;
}

void UiTitleTick()
{
    if (g_uiDisabled != 0) return;
    UiModsRefusalPoll();
    UiProfilesPoll();   /* prof3 */
    if (UiTitleTickGuarded() == 0) return;
    ::InterlockedIncrement64(&g_uiFaulted);
    {
        const unsigned long code = (unsigned long)(LONG)g_uiLastCode;
        const int mem = UiIsMemoryFault(code);
        long long strikes = 0;
        if (code == kUiCppThrowCode) ::InterlockedIncrement64(&g_uiCppThrow);
        if (mem == 0) strikes = (long long)::InterlockedIncrement64(&g_uiSoftStrikes);
        {
            /* A memory fault disables at once.  Anything else is retried and latches only after
               kUiSoftStrikeCap of them - 6a lesson 14's shape (a corrective must verify its own effect and give
               up) rather than one-strike-and-out.  The cap also bounds this line: at 1 kHz, an unlatched fault
               that logged every frame would be its own defect. */
            const int latch = (mem != 0 || strikes >= kUiSoftStrikeCap) ? 1 : 0;
            char b[420];
            _snprintf(b, 419,
                      "[UI] a MyGUI call faulted: faultCode=0x%08lX class=%s softStrikes=%lld -> %s."
                      " 0xC0000005 and kin are a MEMORY fault and disable the title-screen button for the rest of"
                      " this process; 0xE06D7363 is a C++ throw, which is how MyGUI reports an ordinary recoverable"
                      " condition (an unregistered skin on one frame, the same delegate added twice), so it is"
                      " retried and latches only after %lld of them. uiCppThrow counts that class on its own.",
                      code,
                      mem ? "memory-fault" : (code == kUiCppThrowCode ? "cpp-throw" : "other"),
                      strikes, latch ? "DISABLED" : "retrying on the next title frame",
                      (long long)kUiSoftStrikeCap);
            b[419] = 0;
            ErrorLog(b);
            if (latch) { ::InterlockedExchange(&g_uiDisabled, 1); StoreProfilesPanelGone(); UiLatchPutBack(); }   /* review-prof3 D1: a pick waiting on the screen must not wait forever; ui5c fold F3: the title column back, ESC the game's again */
        }
    }
}

std::string UiReportToken()
{
    std::stringstream ss;
    ss.imbue(std::locale::classic());
    ss << "ui[created=" << (long long)g_uiCreated
       << ",clicks=" << (long long)g_uiClicks
       << ",noGuiTicks=" << (long long)g_uiNoGui
       << ",noExitButtonTicks=" << (long long)g_uiNoExit
       << ",noParentTicks=" << (long long)g_uiNoParent
       << ",noRoomTicks=" << (long long)g_uiNoRoom
       << ",buttonsMoved=" << (long long)g_uiBtnsMoved
       << ",buttonsReshifted=" << (long long)g_uiBtnsReshifted
       << ",buttonsRepitched=" << (long long)g_uiBtnsRepitched
       << ",buttonOrderFallback=" << (long long)g_uiOrderFallback
       << ",buttonOrderRestored=" << (long long)g_uiOrderRestored
       << ",columnPlans=" << (long long)g_uiColPlans
       << ",columnPlaced=" << (long long)g_uiColPlaced
       << ",columnNoPlan=" << (long long)g_uiColNoPlan
       << ",faulted=" << (long long)g_uiFaulted
       << ",uiCppThrow=" << (long long)g_uiCppThrow
       << ",softStrikes=" << (long long)g_uiSoftStrikes
       << ",lastFaultCode=0x" << std::hex << (unsigned long)(LONG)g_uiLastCode << std::dec
       << ",disabled=" << (long)g_uiDisabled
       << ",createNull=" << (long long)g_uiCreateNull
       << ",refusedCaption=" << (long long)g_uiRefused
       << ",refusedNotes=" << (long long)g_uiRefuseTipShows   /* ui98 */
       << ",optNotes=" << (long long)g_uiOptTipShows   /* GAME OPTIONS' hover notes put up */
       << ",btnUnwired=" << (long long)g_uiBtnUnwired
       << ",actionsQueued=" << (long long)g_uiActionsQueued
       << ",actionsRun=" << (long long)g_uiActionsRun
       << ",panelOpened=" << (long long)g_panelOpened
       << ",panelBuilt=" << (long long)g_panelBuilt
       << ",panelDestroyed=" << (long long)g_panelDestroyed
       << ",panelSaved=" << (long long)g_panelSaved
       << ",panelInvalid=" << (long long)g_panelInvalid
       << ",panelCastNull=" << (long long)g_panelCastNull
       << ",panelMissing=" << (long long)g_panelMissing
       << ",panelNoRoomTicks=" << (long long)g_panelNoRoom
       << ",textMeasureFallback=" << (long long)g_uiTextMeasureFallback
       << ",panelNoClient=" << (long long)g_panelNoClient
       << ",panelBuildFail=" << (long long)g_panelBuildFail
       << ",panelPasted=" << (long long)g_panelPasted
       << ",panelPasteFailed=" << (long long)g_panelPasteFailed
       << ",hostingShown=" << (long long)g_hostingShown   /* mp4 */
       << ",homeAddrFound=" << (long long)g_homeAddrFound
       << ",homeAddrMissing=" << (long long)g_homeAddrMissing
       << ",addrCopied=" << (long long)g_addrCopied
       << ",addrCopyFailed=" << (long long)g_addrCopyFailed
       << ",netAddrFound=" << (long long)g_netAddrFound   /* T-510 */
       << ",netAddrMissing=" << (long long)g_netAddrMissing
       << ",netAddrShowPressed=" << (long long)g_netAddrShowPressed
       << ",netAddrLookAsked=" << (long long)g_netAddrLookAsked
       << ",netAddrLookFound=" << (long long)g_netAddrLookFound
       << ",netAddrLookFailed=" << (long long)g_netAddrLookFailed
       << ",hostingWorldOpened=" << (long long)g_hostingWorldOpened
       << ",hostingWorldClosed=" << (long long)g_hostingWorldClosed
       << ",gameOptionsOpened=" << (long long)g_optOpened   /* mp5 */
       << ",gameOptionsDone=" << (long long)g_optDoneCount
       << ",gameOptionsHandedOver=" << (long long)g_optHandedOver
       << ",gameOptionsFileRead=" << (long long)g_optFileRead
       << ",panelEscClosed=" << (long long)g_panelEscClosed
       << ",panelEngineClosed=" << (long long)g_panelEngineClosed
       << ",panelXClosed=" << (long long)g_panelXClosed
       << ",panelTooSmall=" << (long long)g_panelTooSmall
       << ",panelBackdrop=" << (long long)g_panelBackdrop
       << ",panelBackdropFailed=" << (long long)g_panelBackdropFailed
       << ",panelBackdropReused=" << (long long)g_panelBackdropReused
       << ",panelResizeSettling=" << (long long)g_panelResizeSettling
       << ",panelArmBusy=" << (long long)g_panelArmBusy
       << ",panelResized=" << (long long)g_panelResized
       << ",menuHidden=" << (long long)g_uiMenuHidden   /* ui5c: EVENTS, except menuRehidden (BUTTONS) */
       << ",menuRestored=" << (long long)g_uiMenuRestored
       << ",menuRehidden=" << (long long)g_uiMenuRehidden
       << ",menuForgot=" << (long long)g_uiMenuForgot
       << ",panelGaveUp=" << (long long)g_panelGaveUp
       << ",noticeBuilt=" << (long long)g_noticeBuilt
       << ",noticeDestroyed=" << (long long)g_noticeDestroyed
       << ",noticeGaveUp=" << (long long)g_noticeGaveUp
       << ",boxBlockBuilt=" << (long long)g_boxBlockBuilt   /* ui6: EVENTS */
       << ",boxBlockDropped=" << (long long)g_boxBlockDropped
       << ",boxBlockFailed=" << (long long)g_boxBlockFailed
       << ",boxBlockedClicks=" << (long long)g_boxBlockedClicks
       << ",boxEscAnswered=" << (long long)g_boxEscAnswered
       /* U2.  armRequested is what the player asked for; armStarted is what ConfigTitleTick actually
          did.  They are equal at rest or a request was dropped - the actionsQueued/actionsRun shape. */
       << ",armRequested=" << (long long)g_panelArmRequested
       << ",armStarted=" << (long long)ConfigArmGen()
       << ",armRefused=" << (long long)g_panelArmRefused
       << ",armLate=" << (long long)g_panelArmLate
       << ",press[started,done,failed,cancelled,ignored]=" << (long long)g_pressStarted << "," << (long long)g_pressDone << ","
       << (long long)g_pressFailed << "," << (long long)g_pressCancelled << "," << (long long)g_pressIgnored   /* T-201 N1 */
       << ",prep[armed,windowSeen,cancelled,phase]=" << (long long)g_prepArmed << "," << (long long)g_prepSeen << ","
       << (long long)g_prepCancelled << "," << g_prepPhase   /* owner 470 */
       << ",dials=" << (long long)ConfigDialCount()
       << ",nbSpawned=" << (long long)g_panelNbSpawned
       << ",nbSpawnFailed=" << (long long)g_panelNbSpawnFail
       << ",nbCmdTooLong=" << (long long)g_panelNbCmdTooLong
       << ",nbNoExe=" << (long long)g_panelNbNoExe
       << ",nbAlready=" << (long long)g_panelNbAlready
       << ",nbExited=" << (long long)g_panelNbExited
       << ",nbExitCode=" << (long long)g_nbExitCode
       << ",nbStop[asked,closed,ended,failed,inFlight]=" << (long long)g_nbStopAsked << "," << (long long)g_nbStopClosed << ","
       << (long long)g_nbStopEnded << "," << (long long)g_nbStopFailed << "," << g_nbStopping
       << ",linkState=" << coopui::PanelLinkStateName((int)::InterlockedCompareExchange(&g_panelStatusState, 0, 0))
       /* mp3: the Host a game screen's worlds - listed/skipped at the last scan, the rest are events */
       << ",worldScans=" << (long long)g_worldScans
       << ",worldsListed=" << (long long)g_worldsListed
       << ",worldsSkipped=" << (long long)g_worldsSkipped
       << ",worldsCreated=" << (long long)g_worldsCreated
       << ",worldCreateFailed=" << (long long)g_worldCreateFailed
       << ",worldsDeleted=" << (long long)g_worldsDeleted
       << ",worldDeleteRefused=" << (long long)g_worldDeleteRefused
       << ",worldDeleteFailed=" << (long long)g_worldDeleteFailed
       /* prof3: the Your profiles screen (events) */
       << ",profilesShown=" << (long long)g_profilesShown
       << ",picked=" << (long long)g_profPicked
       << ",newAsked=" << (long long)g_profNewAsked
       << ",deleteConfirmed=" << (long long)g_profDeleteConfirmed
       << ",refusedAtCap=" << (long long)g_profRefusedAtCap
       << ",refusedShown=" << (long long)g_profRefusedShown
       << ",panelOpen=" << (long)::InterlockedCompareExchange(&g_panelWanted, 0, 0)
       << ",playersTab=" << PlayersTabOpened()   /* T-545: the PLAYERS tab (EVENTS) */
       << ",stanceSet=" << PlayersTabStanceSet()
       << ",hostileConfirmed=" << PlayersTabHostileConfirmed()
       << "]";
    return ss.str();
}

}

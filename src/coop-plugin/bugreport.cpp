// bugreport.cpp - REPORT A BUG (T-461; owner decisions 364-378; the approved mock-up build/pages/bug-report-mockup.html).
//
// WHAT THE PLAYER SEES. A small REPORT A BUG button in the title screen's bottom-left corner (369, Kenshi's message-box button
// style), and REPORT A BUG on its own row of Kenshi's pause menu between EXIT GAME and RESUME, set apart by the menu's own gap
// and lettered in the menu buttons' own highlight colour (378 d) - in a multiplayer world and in a game in which the mod switched
// itself off (1824), never in single player (T-1666). Either opens the REPORT A BUG window: Kenshi's framed window
// with a close X and a size grip in its bottom-right corner (2150: it only grows, from its opening size up to the screen, the box
// takes the extra room, and the size is kept until Kenshi closes), centred, and modal (nothing behind it takes a click).
// WHAT HAPPENED?, the typed box (six rows tall at the opening size, with Kenshi's scroll bar for longer text, 2148; Enter is
// a new line; at most kDescMaxChars characters, 371 / 2149), the counter "n / kDescMaxChars", SEND greyed while the box is
// empty (370), CANCEL left and SEND right. SEND greys the box and shows
// "Preparing your report..." then "Sending your report... n%"; CANCEL, X or ESC stop it and give the window back with the text.
// A send that works replaces the window with REPORT SENT (OK); one that fails puts CAN'T SEND REPORT over the window (BACK /
// TRY AGAIN). The text stays until Kenshi closes (375) unless it was sent. Nothing is written to disk (373), there is no report
// number (374) and no limit on reports (376). In the pause menu ESC acts as CANCEL and the menu stays open: the engine's ESC
// closes the menu first, and the tick opens it again through the engine's own show (ui.cpp UiPauseMenuReshow).
//
// WHAT IS SENT (365-367, 372, 581): the description; the mod logs of this launch and the two launches before it
// (src/common/logrotate.h); Kenshi's crash file when one of those two earlier launches crashed (coopbug::CrashLaunch); the log
// of the world server this game started in this launch, when its file is there (UiServerLogPath); and each
// nearby player's CURRENT log,
// asked for by LOG_ASK through the world server (route AREA - the games that have this player's sector in their delivery area)
// and answered in LOG_PARTs by slot, without telling that player (377). Every log has its IP addresses replaced and every
// player identity code cut to its first 8 characters, and the Windows user name in every folder path replaced, before it is
// compressed (coopbug::ScrubLog) - an answering game scrubs its own. The log of the world server this game plays on, when the report
// does not hold it, is uploaded into the report's thread by that world server itself (src/common/serverlog.h).
// Everything goes into one zip under coopbug::kPackLimit,
// each log keeping a share of the room through the first pass (coopbug::SetBudgetFloors), the earlier launches' logs cut
// first, oldest part first (coopbug::PlanBudget, coopbug::EarlierLogOrder), with report.txt
// saying what is in it and what
// was cut. The zip is posted (multipart/form-data, WinHTTP, HTTPS) to coopbug::kRelayUrl.
//
// THREADS. MyGUI, the world-server sends and the engine are touched on the main thread only (BugReportTick and the hooks that
// call in). Reading the logs, compressing, packing and the HTTP post run on a worker thread per report, and an answering game
// compresses its log on a worker thread too. They meet only in the state below that g_cs guards. A report's worker carries its
// generation; CANCEL moves the generation on, so a worker that finishes late changes nothing, and its stop flag ends the
// compression and the upload early. Click handlers only write an interlocked action, as in ui.cpp.
//
// THE ONE RULE OF ui.cpp HOLDS HERE: no widget pointer is kept across frames - every widget is looked up by name on the frame
// that uses it. Every name starts "BugReport" and holds no '_' (RE_Kenshi matches Kenshi's layout widgets after the first '_').
// Every MyGUI call runs behind an SEH frame with no C++ object in it (C2712); a memory fault, or the third C++ throw, takes the
// feature down for the rest of the process after removing whatever of it was on screen.

#include "coop_log.h"
#include "crashwatch.h"   /* T-1374: KenshiSaveRoot */
#include <mygui/MyGUI_Gui.h>
#include <mygui/MyGUI_Widget.h>
#include <mygui/MyGUI_Button.h>
#include <mygui/MyGUI_TextBox.h>
#include <mygui/MyGUI_EditBox.h>
#include <mygui/MyGUI_Window.h>
#include <mygui/MyGUI_InputManager.h>
#include <mygui/MyGUI_RenderManager.h>
#include <mygui/MyGUI_KeyCode.h>
#include <mygui/MyGUI_ResourceManager.h>
#include <mygui/MyGUI_XmlDocument.h>
#include <mygui/MyGUI_IFont.h>
#include <mygui/MyGUI_ISubWidgetText.h>   /* T-1631: the font's line height (getFontHeight, virtual), as ui.cpp reads it */
#include "bugreport.h"
#include "medical.h"                       /* owner 2038: MedicalBodyReportText */
#include "ui.h"                            /* UiFindLayoutSuffix, UiPauseMenuVisible, UiPauseMenuReshow, UiServerLogPath */
#include "titleart.h"                      /* TitleArtNoteBand - the note's place on the mod's title art */
#include "store.h"                         /* StoreSendLive, StoreLiveReady, StoreLiveSendQueued, StoreRosterOtherInWorldTS */
#include "zones.h"                         /* MyPlayerSector */
#include "config.h"                        /* ConfigFilePlayerName */
#include "addresses.h"                     /* AddrTableName, AddrExeFingerprint */
#include "../common/reportroad.h"            /* T-1457: which steps of a report run on a switched-off game (ReportStepRuns) */
#include "../common/logrotate.h"            /* the names of a launch's log parts (.start, .prev) */
#include "../common/modversion.h"           /* the mod's version: the report's info line and the title screen's version line */
#include "soak.h"                          /* GameplayRunning */
#include "doors.h"                         /* ReportDoors - the door totals go into the log a report packs */

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlSrvLogLines;   /* [BUG] world server log */
namespace coop { void ReportBuild(); }   /* T-1485: build.cpp (declared in build.h) - the building REPORT set ([TOWNLINK], [POWER], [FARM]) into the log a nearby answer sends */
namespace coop { std::string ItemsKeeperRepairToken(); }   /* T-910: items.cpp (declared in items.h) - the empty-shop repairs on the report's header */
#include "command_channel.h"               /* T-1401: ReportEverythingForReport - every REPORT counter set into the log a report packs */
#include "perf.h"                          /* owner 2041: the [PERF] meter's lines for report.txt */
#include "farm.h"                          /* ReportFarm - the [FARM] / [MINE] totals go into the log a report packs */
#include "net/session.h"                   /* SessionProtocolVersion */
#include "../common/bugreport.h"
#include "../common/havoklines.h"           /* the walking-map lines of Kenshi's own Havok.log */
#include "../common/crashkeep.h"            /* the launches that did not quit normally, kept in the mod's crashes folder */
#include "../common/titleart.h"          /* PlaceTitleNote */
#include "../common/pausemenu.h"   /* T-514: REPORT A BUG's button name, shared with ui.cpp's arranging */
#include "../common/names.h"   /* the on-disk names (mod folder, files, window texts) */
#include "../common/liverelay.h"           /* kInnerLogAsk / kInnerLogPart, AreaKey, AreaTarget */
#include "../common/liveenvelope.h"        /* kRouteArea, kRouteSlot */
#include "../common/panelstatus.h"         /* NoticeBoxH / NoticeLayoutIn - the message-box layout the other boxes use */
#include "../common/storemeta.h"           /* coopstore::Crc32 */
#include "../common/areareport.h"          /* T-1402: the reporter's stored map square - its file list, the .meta check, the budget part */
#include "../common/zonecheck.h"           /* T-1402: an area file read to its end (ReadableBytes) */

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <process.h>
#include "../common/reportsend.h"           /* the read of a log's newest part and the HTTPS post, shared with the world server */
#include "../common/serverlog.h"            /* the world server's log for a report: its message, the wait for the world */
#include "../common/datadir.h"              /* the default data folder - a worlds folder of the player's own choice is not told */

#include <string>
#include <vector>
#include <map>
#include <sstream>
#include <cstdio>
#include <cstring>

namespace coop {
namespace {

/* ---- widget names ---- */
const char* const kTitleBtn  = "BugReportTitleButton";
const char* const kTitleNoteP = "BugReportTitleNote";
const char* const kTitleNoteH = "BugReportTitleNoteHead";
const char* const kTitleNoteB = "BugReportTitleNoteBody";
const char* const kTitleVer = "SharedWastelandsTitleVersion";
const char* const kPauseBtn  = pausemenu::kBugButtonName;
const char* const kWin       = "BugReportWindow";
const char* const kLabel     = "BugReportLabel";
const char* const kText      = "BugReportText";
const char* const kCounter   = "BugReportCounter";
const char* const kStatus    = "BugReportStatus";
const char* const kCancelBtn = "BugReportCancel";
const char* const kSendBtn   = "BugReportSend";
const char* const kGrip      = "BugReportGrip";
const char* const kSentBox   = "BugReportSentBox";
const char* const kSentText  = "BugReportSentText";
const char* const kSentOk    = "BugReportSentOk";
const char* const kFailBox   = "BugReportFailBox";
const char* const kFailText  = "BugReportFailText";
const char* const kFailBack  = "BugReportFailBack";
const char* const kFailRetry = "BugReportFailRetry";

/* ---- colours ---- */
/* Kenshi_MessageBox.layout's MessageText colour, which every box of the mod uses for its text and its Kenshi_Button2 captions */
MyGUI::Colour Lit() { return MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f); }
/* Kenshi_Button1Skin's "highlighted" text colour (data/gui/skins/kenshi_skins.xml) - the colour the menu's own buttons take under
   the mouse - so REPORT A BUG stands out in a colour the menu already uses (378 d) */
MyGUI::Colour Highlight() { return MyGUI::Colour(0.505882f, 0.4f, 0.207843f, 1.0f); }

/* ---- what the player pressed: written by the click and key handlers (any thread), taken by the tick ---- */
enum { kActNone = 0, kActOpenTitle = 1, kActOpenPause = 2, kActCancel = 3, kActSend = 4, kActOk = 5, kActBack = 6, kActRetry = 7 };
volatile LONG g_act = kActNone;
volatile LONG g_esc = 0;      /* an ESC meant for this feature's window or box */
volatile LONG g_uiUp = 0;     /* the window or a box is up: the title's ESC gate answers for it */
volatile LONG g_off = 0;      /* the feature took itself down after a fault */

void OnOpenTitle(MyGUI::Widget*) { ::InterlockedExchange(&g_act, kActOpenTitle); }
void OnOpenPause(MyGUI::Widget*) { ::InterlockedExchange(&g_act, kActOpenPause); }
void OnCancel(MyGUI::Widget*)    { ::InterlockedExchange(&g_act, kActCancel); }
void OnSend(MyGUI::Widget*)      { ::InterlockedExchange(&g_act, kActSend); }
void OnOk(MyGUI::Widget*)        { ::InterlockedExchange(&g_act, kActOk); }
void OnBack(MyGUI::Widget*)      { ::InterlockedExchange(&g_act, kActBack); }
void OnRetry(MyGUI::Widget*)     { ::InterlockedExchange(&g_act, kActRetry); }
void OnKey(MyGUI::Widget*, MyGUI::KeyCode key, MyGUI::Char) { if (key == MyGUI::KeyCode::Escape) ::InterlockedExchange(&g_esc, 1); }
void OnWinButton(MyGUI::Window*, const std::string& button) { if (button == "close") ::InterlockedExchange(&g_act, kActCancel); }
/* the size grip (owner 2150): a left press on it, the pointer's place while it is held (MyGUI's eventMouseDrag gives the pointer's
   screen position), the release; taken by the tick (GripTick), which sizes the window */
volatile LONG g_gripDown = 0, g_gripSerial = 0, g_gripPressX = 0, g_gripPressY = 0, g_gripX = 0, g_gripY = 0;
void OnGripPress(MyGUI::Widget*, int left, int top, MyGUI::MouseButton b)
{
    if (b != MyGUI::MouseButton::Left) return;
    ::InterlockedExchange(&g_gripPressX, left); ::InterlockedExchange(&g_gripPressY, top);
    ::InterlockedExchange(&g_gripX, left);      ::InterlockedExchange(&g_gripY, top);
    ::InterlockedIncrement(&g_gripSerial);
    ::InterlockedExchange(&g_gripDown, 1);
}
void OnGripDrag(MyGUI::Widget*, int left, int top, MyGUI::MouseButton) { ::InterlockedExchange(&g_gripX, left); ::InterlockedExchange(&g_gripY, top); }
void OnGripRelease(MyGUI::Widget*, int, int, MyGUI::MouseButton) { ::InterlockedExchange(&g_gripDown, 0); }

/* ---- the screen's state: MAIN THREAD ---- */
enum { kStClosed = 0, kStEdit = 1, kStBusy = 2, kStFailed = 3, kStSent = 4 };
int         g_st = kStClosed;
int         g_fromPause = 0;      /* opened from the pause menu: the menu is kept open under the window */
std::string g_caption;            /* the typed text as the box holds it (MyGUI's tags kept), kept after CANCEL (375) */
long        g_gen = 0;            /* the report whose worker the screen waits on; 0 = none */
long        g_genNext = 0;
int         g_failKind = 0, g_failCode = 0;
int         g_winWired = 0, g_sentWired = 0, g_failWired = 0, g_titleWired = 0, g_pauseWired = 0;
int         g_buildFails = 0;
DWORD       g_titleLookMs = 0;
int         g_titleW = 0, g_titleH = 0;   /* the title art's size the title button and note were placed for */
int         g_titleLogged = 0, g_pauseLogged = 0;
/* owner 2150: the size the grip last gave the window (0 = none yet). Process memory only: never saved, never cleared - the window
   opens at it again until Kenshi closes. */
int         g_keptW = 0, g_keptH = 0;
/* the window now built: its opening size (the smallest the grip makes it) and its row height, padding and button width, fixed at
   the opening (LayoutWindow places every row from them) */
int         g_minW = 0, g_minH = 0, g_rowH = 0, g_pad = 0, g_btnW = 0;
LONG        g_gripSeen = 0;               /* the last grip press the tick took */
int         g_gripActive = 0, g_gripFromW = 0, g_gripFromH = 0;   /* a drag being applied: the window's size at its press */
size_t      g_shownLen = (size_t)-1;
std::string g_shownStatus;
int         g_shownBusy = -1, g_shownSendOk = -1;

/* ---- state shared with the workers: g_cs ---- */
CRITICAL_SECTION g_cs;
int g_csReady = 0;   /* set on the main thread before any worker exists */
void CsInit() { if (!g_csReady) { ::InitializeCriticalSection(&g_cs); g_csReady = 1; coopstore::Crc32("a", 1); /* its table is built here, before any worker reads it */ } }
struct Lock { Lock() { ::EnterCriticalSection(&g_cs); } ~Lock() { ::LeaveCriticalSection(&g_cs); } };

struct NearbyLog { unsigned int slot; std::string name; coopbug::LogPack pack; };
enum { kPhPreparing = 0, kPhSending = 1, kPhDone = 2 };
struct Shared
{
    long gen;                         /* the report whose results count; a worker of another generation writes nothing */
    int phase, pct, ok, failKind, failCode;
    int nearbyFinal;                  /* the main thread has handed over every nearby answer it will get */
    std::vector<NearbyLog> nearby;
    std::string nearbyNote;
    std::vector<unsigned char> body;  /* the last packed upload, kept in memory for TRY AGAIN */
    std::string boundary;
    int serverIn;                     /* 1 = that upload holds the world server's log */
    Shared() : gen(0), phase(0), pct(0), ok(0), failKind(0), failCode(0), nearbyFinal(0), serverIn(0) {}
};
Shared g_sh;
/* a report's stop flag, by generation: CANCEL raises it, the worker reads it between segments and between upload chunks */
volatile long g_stop[64];
volatile long* StopOf(long gen) { return &g_stop[(unsigned long)gen % 64u]; }
volatile long g_testStop = 0;   /* the TEST-ONLY bugpack lever's stop flag: never raised, a test pack runs to its end */
volatile long g_testBusy = 0;   /* 1 while a test pack is being made */
/* T-1401 2b: the test pack asks nearby games too; the main thread hands their answers over here (g_cs) */
struct TestNearby { int done; std::vector<NearbyLog> nearby; std::string note; TestNearby() : done(1) {} };
TestNearby g_testNb;
/* T-1401 2c: a sent report's thread, from its worker to the main thread (g_cs); ThreadTick takes it (ready -> 0) */
struct SentThread { long gen; int ready; unsigned long long thread; int serverIn; SentThread() : gen(0), ready(0), thread(0), serverIn(0) {} };
SentThread g_sent;

/* ---- the nearby players' answers to this game's ask: MAIN THREAD ---- */
struct Collect
{
    int active;
    long gen;
    unsigned int askId;
    DWORD askAt;
    int sx, sy;
    std::map<unsigned int, coopbug::PartsJoin> joins;   /* by the answering game's slot */
    std::map<unsigned int, coopbug::NearbyReply> replies;   /* T-1401 2b: each asked game's LOG_REPLY codes, by its slot */
    int test;               /* 1 = asked by the TEST-ONLY bugpack lever: answers go to g_testNb, no report generation */
    unsigned char label[coopbug::kLogLabelBytes];   /* T-1401 2c: the ask's report label */
    Collect() : active(0), gen(0), askId(0), askAt(0), sx(-1), sy(-1), test(0) { std::memset(label, 0, sizeof(label)); }
};
Collect g_col;
unsigned int g_askNext = 0;
/* T-1401 2c: the last player report's ask and the games that answered it (coopbug::ThreadGoesTo), kept until its upload is answered
   - TRY AGAIN posts the same report, so its friends are told then. A new report's ask replaces it. MAIN THREAD. */
struct LastAsk
{
    int valid;
    unsigned int askId;
    unsigned char label[coopbug::kLogLabelBytes];
    std::vector<unsigned int> slots;
    unsigned int askAt;     /* GetTickCount when it asked (F1287 review: no LOG_THREAD past the nearby games' 5-minute window) */
    LastAsk() : valid(0), askId(0), askAt(0) { std::memset(label, 0, sizeof(label)); }
};
LastAsk g_lastAsk;
/* the last player report, for the world server it was made on (ServerLogReport): TRY AGAIN posts the same report, so it keeps its
   label and world. MAIN THREAD. */
struct ServerReport
{
    long gen;
    unsigned char label[coopbug::kLogLabelBytes];
    std::string world;       /* the id of the world it was made in; "" = made outside one */
    std::string logPath;     /* the log of the world server this game started ("" = none) */
    std::string serverDir;   /* the folder of the world server this game plays on, when this computer runs it */
    ServerReport() : gen(0) { std::memset(label, 0, sizeof(label)); }
};
ServerReport g_srvReport;
/* the threads that wait for their world to let this game in again (srvlog::WaitingDecide), oldest first. MAIN THREAD. */
struct ServerWaiting { long gen; std::string world; srvlog::ReportThread t; unsigned int sinceMs; int said; ServerWaiting() : gen(0), sinceMs(0), said(0) {} };
std::vector<ServerWaiting> g_srvWaiting;

/* ---- this game's answer to another game's ask ---- */
struct Answer
{
    int state;              /* 0 idle, 1 the worker is compressing, 2 sending parts (MAIN THREAD) */
    unsigned int askId, slot, next, parts;
    DWORD askAtMs;          /* when the ask arrived (coopbug::AnswerExpired) */
    DWORD lastSentMs;
    std::vector<char> bundle;
    int ready;              /* g_cs: the worker has filled `bundle` */
    Answer() : state(0), askId(0), slot(0), next(0), parts(0), askAtMs(0), lastSentMs(0), ready(0) {}
};
Answer g_ans;
std::map<unsigned int, DWORD> g_ansBySlot;   /* MAIN THREAD: when each asking slot's last answer began (coopbug::AskerMayBeAnswered) */
long long g_ansRefused = 0;                  /* asks refused since this game started */
long long g_ansRefusedUnlogged = 0;          /* ... of which no log line has spoken yet */
int g_ansRefusalLogged = 0;
DWORD g_ansRefusalLogAt = 0;
coopbug::AskQueue g_ansQueue;                /* MAIN THREAD (T-1401 2b): asks that came while this game was busy, oldest first (at most 4) */
coopbug::AskedList g_askedAbout;             /* MAIN THREAD (T-1401 2c): the reports this game was asked about - a LOG_THREAD is taken only for one */

std::string Num(unsigned long long v) { char b[32]; _snprintf(b, 31, "%llu", v); b[31] = 0; return b; }
std::string NumI(long long v) { char b[32]; _snprintf(b, 31, "%lld", v); b[31] = 0; return b; }
int Clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
long long FileTimeSec(const FILETIME& ft) { return (long long)((((unsigned long long)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 10000000ull); }

/* =========================================================================================================================
   FILES (worker threads)
   ========================================================================================================================= */
using reportsend::ReadTail;
using reportsend::Widen;
std::string Narrow(const std::wstring& w)
{
    if (w.empty()) return std::string();
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    if (n <= 0) return std::string();
    std::string s((size_t)n, '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
    return s;
}
/* The game's folder (where kenshi_x64.exe is, and where Kenshi writes its crash file), with a trailing backslash. */
std::wstring GameFolder()
{
    wchar_t p[2048];
    const DWORD n = ::GetModuleFileNameW(NULL, p, 2048);
    if (n == 0 || n >= 2048) return std::wstring();
    std::wstring s(p, n);
    const std::wstring::size_type k = s.find_last_of(L"\\/");
    return k == std::wstring::npos ? std::wstring() : s.substr(0, k + 1);
}
/* Kenshi's crash file that ended one of the two kept earlier launches (coopbug::CrashLaunch), looked for in each of `folders`
   (swcrashkeep::CrashFolders: the running program's folder and the main game folder): launch 1's before launch 2's, then a .zip
   before a .dmp, the newest first. Returns the launch it ended (1 = the previous launch, 2 = the one before it), or 0 when none
   is attached. `log1End` / `log2End`: the kept copies' last-write times, 0 = that copy is absent. T-1374 fold: `crash1At` /
   `crash2At` - the time on that copy's [CRASH] line (swcrashkeep::CrashLineUtcSec), 0 = none: Kenshi's file has ONE fixed
   name, so a launch with a [CRASH] time takes only a file written at or after it (swcrashkeep::CrashLaunchOfLines). */
int FindCrash(const std::vector<std::wstring>& folders, long long log1End, long long log2End, long long crash1At, long long crash2At,
              std::string* name, std::vector<unsigned char>* bytes)
{
    if (folders.empty()) return 0;
    FILETIME ct, et, kt, ut;
    if (!::GetProcessTimes(::GetCurrentProcess(), &ct, &et, &kt, &ut)) return 0;
    const long long launch = FileTimeSec(ct);
    std::wstring best, bestName; int bestKind = 0, bestLaunch = 0; long long bestAt = 0;
    for (size_t d = 0; d < folders.size(); ++d)
    {
        WIN32_FIND_DATAW fd;
        HANDLE f = ::FindFirstFileW((folders[d] + L"crashDump*").c_str(), &fd);
        if (f == INVALID_HANDLE_VALUE) continue;
        do
        {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            const int kind = coopbug::CrashFileKind(Narrow(fd.cFileName));
            const long long t = FileTimeSec(fd.ftLastWriteTime);
            const unsigned long long size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            /* Kenshi's own file is about 0.3-0.6 MB; anything far bigger is not it (367 a: no Windows full dumps) */
            if (kind == 0 || size > (4ull << 20)) continue;
            const int ended = swcrashkeep::CrashLaunchOfLines(t, launch, log1End, log2End, crash1At, crash2At);
            if (ended == 0) continue;
            if (bestLaunch == 0 || ended < bestLaunch
                || (ended == bestLaunch && (kind > bestKind || (kind == bestKind && t > bestAt))))
            { best = folders[d] + fd.cFileName; bestName = fd.cFileName; bestKind = kind; bestLaunch = ended; bestAt = t; }
        } while (::FindNextFileW(f, &fd));
        ::FindClose(f);
    }
    if (bestLaunch == 0) return 0;
    std::string raw; unsigned long long total = 0, dropped = 0;
    if (!ReadTail(best, 4ull << 20, &raw, &total, &dropped, 0) || dropped != 0) return 0;
    *name = Narrow(bestName);
    bytes->assign(raw.begin(), raw.end());
    return bestLaunch;
}

/* =========================================================================================================================
   THE UPLOAD (worker thread)
   ========================================================================================================================= */
void SetPhase(long gen, int phase, int pct) { Lock l; if (g_sh.gen == gen) { g_sh.phase = phase; g_sh.pct = pct; } }
void Finish(long gen, int ok, int kind, int code)
{
    Lock l;
    if (g_sh.gen != gen) return;
    g_sh.phase = kPhDone; g_sh.ok = ok; g_sh.failKind = kind; g_sh.failCode = code;
}
using reportsend::PostOut;
/* a player's report on its way: the percent the screen reads (`ctx` = its generation) */
void PostProgress(void* ctx, int percent) { SetPhase(*(const long*)ctx, kPhSending, percent); }
/* 1 answered 2xx; 0 failed (*o says why); -1 stopped by `stop` (reportsend::PostTo). progressGen != 0: a player's report, whose
   "Sending your report... n%" follows the upload; 0: a friend's thread upload, which writes nothing the screen reads. */
int PostTo(const std::string& url, long progressGen, volatile long* stop, const std::string& boundary, const std::vector<unsigned char>& body,
           PostOut* o, std::string* trace)
{
    return reportsend::PostTo(url, stop, 0, progressGen != 0 ? &PostProgress : 0, &progressGen, boundary, body, o, trace);
}
/* A player's report: 1 sent; 0 failed (*kind, *code as the box says them); -1 stopped by CANCEL. *reply = the answer's text. */
int Post(long gen, const std::string& url, const std::string& boundary, const std::vector<unsigned char>& body, int* kind, int* code,
         std::string* trace, std::string* reply)
{
    *kind = coopbug::kFailOther; *code = 0;
    PostOut o;
    const int r = PostTo(url, gen, StopOf(gen), boundary, body, &o, trace);
    *reply = o.reply;
    if (r != 0) return r;
    if (o.relayErr != 0) { *code = o.relayErr; return 0; }
    *kind = coopbug::FailKindOf(o.winErr, o.status);
    *code = coopbug::FailCodeOf(o.winErr, o.status);
    return 0;
}

/* =========================================================================================================================
   THE REPORT (worker thread)
   ========================================================================================================================= */
struct Job
{
    long gen;
    int sendOnly;           /* TRY AGAIN: post the upload kept from the last attempt */
    std::string desc;       /* the player's words, as typed (MyGUI's tags removed) */
    std::string info;       /* one line: game, fingerprint, protocol, where */
    std::string where;
    std::wstring log0, log1, log2;
    std::vector<std::wstring> crashFolders;   /* where Kenshi's crash file is looked for (swcrashkeep::CrashFolders) */
    std::wstring logStart[3], logMiddle[3];   /* each launch's opening (.start) and middle (.prev) parts, when its log grew past
                                                 2 MB (the 10 MB ceiling, coop_log.cpp); index = launch, 0 = this one */
    std::wstring serverLog;  /* the log of the world server this game started (UiServerLogPath); empty = none */
    std::string keeperHead;  /* T-910: report.txt's empty-shop repairs line */
    std::string keeperText;  /* T-910: every [KEEPER] line of this launch (LogKeeperLinesText), for keeper-lines.txt */
    std::string perfHead;    /* owner 2041: report.txt's frame-time lines (coop::PerfReportText), read on the main thread */
    std::string bodyText;    /* owner 2038: report.txt's body-part block (medical.cpp MedicalBodyReportText), read in FillJob */
    coopbug::ScrubWords words;  /* the folders the logs must not tell (LogScrubWords), read on the main thread */
    std::wstring crashFolder;   /* <mod folder>\crashes\ (src/common/crashkeep.h); empty = the mod folder could not be read */
    int testPack;               /* 1 = the TEST-ONLY bugpack lever: packed as a report is, listed in the log, never sent */
    int relayMode;              /* T-1401 2c: coopbug::kRelay* from the TEST-ONLY cfg bugrelay= (0 = the real service) */
    int relayPort;              /* T-1401 2c: the TEST-ONLY cfg bugrelayport= (0 = none): the bench's local test service */
    /* T-1402 (owner 1740 a): the stored copy of the reporter's map square, named on the main thread (FillJob), read on the worker */
    int haveArea, areaX, areaY;                 /* the square (zones.cpp MyLastPlayerSector); haveArea 0 = none seen this launch */
    std::string areaMirror, areaServerDir;      /* its mirror file; the world server's folder, only on the game that runs it */
    std::string areaStamp;                      /* this game's record of the square's area, in words */
    std::string areaServerWhy;                  /* run T2493: why areaServerDir is "" (store.cpp StoreAreaServerNoneWhy) */
    std::vector<int> ringX, ringY;              /* the eight squares around it: listed, never attached */
    std::vector<std::string> ringMirror, ringStamp;
    std::string testSid;                        /* the bugpack lever's <sid>: each area file's records naming it are counted */
    /* T-1402 fold 1: the mirror file's BYTES, read in FillJob ON THE MAIN THREAD - the one thread that writes mirror area files
       (store.cpp ZoneMirrorCommit / ZoneIndexMirrorCopy, temp + MoveFileEx with no retry): a read held open on the worker could make
       that replace fail and leave the game serving an old copy. areaMirrorState: coopstore::FileState (kFileAbsent when not read). */
    std::vector<char> areaMirrorBytes;
    int areaMirrorState, areaMirrorTooBig;
    unsigned long areaMirrorErr;
};
const char* const kKeeperLinesFile = "keeper-lines.txt";   /* T-910 */
struct ZipPart
{
    std::string name;
    int order;
    const coopbug::LogPack* pack;           /* a log, or */
    const std::vector<unsigned char>* raw;  /* a file stored as it is (the crash file) */
    std::string what;                       /* report.txt's words for it */
    int cutFirst;                           /* coopbug::BudgetPart::cutFirst (0 when left out of the initialiser) */
    int keptAge, keptKind;                  /* a kept launch's file (order kOrderKeptCrash): its entry's age (0 = newest) and
                                               swcrashkeep::kKind* - the budget part is swcrashkeep::KeptLogPart / KeptFilePart */
    int areaServer;                         /* T-1402: an area file (order kOrderArea): 1 = a world-server copy (areareport::AreaPart) */
};
/* T-1402: ONE FILE OF THE REPORTER'S STORED MAP SQUARE. Read whole (binary - never PackLog, whose address scrub would change its bytes),
   compressed as ONE segment so it goes into the report whole or not at all. */
struct AreaFile
{
    std::string zipName, what;
    coopbug::LogPack pack;
    int serverCopy;
    std::string sidNote;   /* the bugpack lever's count (empty otherwise) */
    AreaFile() : serverCopy(0) {}
};
/* A whole file, at most `cap` bytes, shared with its writer. Its state as coopstore::FileState (a file over `cap` is kFileUnreadable,
   *tooBig 1); *err = the Windows error when it could not be read. Reading only. */
int ReadWhole(const std::wstring& path, unsigned long long cap, std::vector<char>* out, unsigned long* err, int* tooBig)
{
    out->clear(); *err = 0; if (tooBig) *tooBig = 0;
    HANDLE h = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
    {
        *err = ::GetLastError();
        return (*err == ERROR_FILE_NOT_FOUND || *err == ERROR_PATH_NOT_FOUND) ? (int)coopstore::kFileAbsent : (int)coopstore::kFileUnreadable;
    }
    LARGE_INTEGER sz; sz.QuadPart = 0;
    if (!::GetFileSizeEx(h, &sz)) { *err = ::GetLastError(); ::CloseHandle(h); return (int)coopstore::kFileUnreadable; }
    if ((unsigned long long)sz.QuadPart > cap) { ::CloseHandle(h); if (tooBig) *tooBig = 1; return (int)coopstore::kFileUnreadable; }
    out->resize((size_t)sz.QuadPart);
    size_t got = 0;
    while (got < out->size())
    {
        DWORD want = (DWORD)((out->size() - got) > (4u << 20) ? (4u << 20) : (out->size() - got)), n = 0;
        if (!::ReadFile(h, &(*out)[got], want, &n, NULL) || n == 0) { *err = ::GetLastError(); break; }
        got += n;
    }
    ::CloseHandle(h);
    if (got != out->size()) { out->clear(); return (int)coopstore::kFileUnreadable; }   /* a short read: not what the file holds */
    return (int)coopstore::kFileReadable;
}
/* The bugpack lever's count: the records of `b` (read by the area records' own reader) that hold `sid` - in their own id or any string
   they carry (areareport::RecordsHolding) - and the raw occurrences of `sid` in the bytes. */
std::string SidNote(const std::vector<char>& b, const std::string& sid)
{
    if (sid.empty()) return std::string();
    std::vector<dupsquad::Rec> recs;
    size_t at = 0;
    const bool parsed = !b.empty() && dupsquad::ParseAllAt((const unsigned char*)&b[0], b.size(), &recs, &at);
    unsigned long long n = 0, raw = 0;
    n = areareport::RecordsHolding(recs, sid);   /* T2493 fix: its own id or any string it holds (an item names its kind in 'base data sid') */
    for (size_t i = 0; i + sid.size() <= b.size(); ++i) if (std::memcmp(&b[i], sid.data(), sid.size()) == 0) ++raw;
    return std::string("sid '") + sid + "': " + (parsed ? Num(n) + " record(s) of " + Num((unsigned long long)recs.size()) : std::string("not readable as records"))
           + ", " + Num(raw) + " raw occurrence(s)";
}
/* One area file into *out: compressed whole as one segment. */
void PackArea(const std::vector<char>& b, AreaFile* out)
{
    coopbug::Seg s;
    s.rawLen = (unsigned int)b.size();
    s.crc = coopstore::Crc32(b.empty() ? 0 : &b[0], b.size());
    coopbug::CompressSegment(b.empty() ? 0 : (const unsigned char*)&b[0], b.size(), &s.bytes);
    out->pack.rawTotal = b.size();
    out->pack.segs.push_back(s);
}
/* The world server's folder's file names (no folders). False = the folder could not be listed (*err). T-885 piece 1 (privacy): the players'
   own records folder (own\<profile id>\, ownrecwire.h) is a folder, so it is never listed, read or attached - keep it that way. */
bool ListFolder(const std::wstring& dir, std::vector<std::string>* names, unsigned long* err)
{
    names->clear(); *err = 0;
    WIN32_FIND_DATAW fd;
    HANDLE f = ::FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) { *err = ::GetLastError(); return false; }
    do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !coopbug::OwnRecName(Narrow(fd.cFileName))) names->push_back(Narrow(fd.cFileName)); } while (::FindNextFileW(f, &fd));
    ::FindClose(f);
    return true;
}
/* One world-server record's .meta line read and checked against its .platoon; *data = the .platoon's bytes when read. */
/* T-1402 fold 2: the .meta line is read again after the .platoon; when the two reads differ (the world server wrote the record
   meanwhile) the pair is read once more, and a second difference is areareport::kCheckChanged - 'changed while it was read', never torn. */
int CheckServerRecord(const std::wstring& dir, const std::string& stem, std::vector<char>* data, coopstore::MetaLine* m, int* tooBig)
{
    const std::wstring metaPath = dir + L"\\" + Widen(stem) + L".meta", dataPath = dir + L"\\" + Widen(stem) + L".platoon";
    std::vector<char> meta, metaAfter;
    unsigned long err = 0;
    int metaState = 0, dataState = 0;
    bool same = false;
    for (int attempt = 0; attempt < 2 && !same; ++attempt)
    {
        metaState = ReadWhole(metaPath, 65536u, &meta, &err, 0);
        dataState = ReadWhole(dataPath, areareport::kFileMax, data, &err, tooBig);
        const int afterState = ReadWhole(metaPath, 65536u, &metaAfter, &err, 0);
        same = areareport::MetaSameBothReads(metaState, std::string(meta.begin(), meta.end()), afterState, std::string(metaAfter.begin(), metaAfter.end()));
    }
    const unsigned int crc = dataState == (int)coopstore::kFileReadable ? coopstore::Crc32(data->empty() ? 0 : &(*data)[0], data->size()) : 0u;
    const int c = areareport::MetaCheck(metaState, std::string(meta.begin(), meta.end()), dataState, (long long)data->size(), crc, m);
    return same ? c : (int)areareport::kCheckChanged;
}
std::string MetaWords(int check, const coopstore::MetaLine& m)
{
    if (check == areareport::kCheckNoMeta || check == areareport::kCheckMetaBad || check == areareport::kCheckUnreadable || check == areareport::kCheckChanged) return std::string();
    return areareport::StampWords(m.owner == coopstore::kOwnerUnknown ? -1 : (int)m.owner, m.writtenAt, m.seq)
           + ", .meta length " + NumI(m.len);
}
/* THE STORED SQUARE, READ ON THE WORKER: every file attached (*files: the mirror copy first) and report.txt's lines for what is not a
   file in the zip (*text: the square, the files not attached and why, the ring). False = the report was stopped. */
bool ReadArea(const Job& j, volatile long* stop, std::vector<AreaFile>* files, std::string* text)
{
    files->clear(); text->clear();
    if (!j.haveArea) { *text = "Map square: none (no player character was seen in a world this launch)\r\n"; return true; }
    const std::string sq = NumI(j.areaX) + "," + NumI(j.areaY);
    *text = "Map square: " + sq + " (the reporter's, as last seen this launch; this game's record of its area: " + j.areaStamp + ")\r\n";
    std::vector<char> b;
    unsigned long err = 0;
    int tooBig = 0;
    unsigned long long areaPacked = 0;   /* fold 3: the compressed bytes of the area files read so far (areareport::AreaReadFull) */
    /* this game's mirror copy - every game; its bytes were read on the main thread (FillJob, fold 1), never opened here */
    const std::vector<char>& mb = j.areaMirrorBytes;
    if (j.areaMirror.empty()) *text += areareport::MirrorZipName(j.areaX, j.areaY) + ": not attached - this game has no mirror folder\r\n";
    else
    {
        const int st = j.areaMirrorState;
        if (st == (int)coopstore::kFileAbsent) *text += areareport::MirrorZipName(j.areaX, j.areaY) + ": not attached - this game holds no stored copy of the square\r\n";
        else if (st != (int)coopstore::kFileReadable)
            *text += areareport::MirrorZipName(j.areaX, j.areaY) + ": not attached - " + (j.areaMirrorTooBig ? "over " + Num(areareport::kFileMax) + " bytes" : "it could not be read (Windows error " + Num((unsigned long long)j.areaMirrorErr) + ")") + "\r\n";
        else
        {
            size_t at = 0;
            const int ok = zonecheck::ReadableBytes(mb, &at);
            AreaFile f;
            f.zipName = areareport::MirrorZipName(j.areaX, j.areaY);
            f.what = "this game's stored copy of map square " + sq + " (its mirror file), " + Num((unsigned long long)mb.size()) + " bytes, "
                     + (ok ? std::string("check passed (read to its end)") : "CHECK FAILED: not readable to its end (reading stops at byte " + Num((unsigned long long)at) + ")");
            f.sidNote = SidNote(mb, j.testSid);
            if (*stop != 0) return false;
            PackArea(mb, &f);
            areaPacked += f.pack.segs.empty() ? 0 : f.pack.segs[0].bytes.size();
            files->push_back(f);
        }
    }
    /* the ring: names and stamps only */
    for (size_t r = 0; r < j.ringX.size(); ++r)
    {
        WIN32_FILE_ATTRIBUTE_DATA a;
        std::string has = "no mirror file";
        if (!j.ringMirror[r].empty() && ::GetFileAttributesExW(Widen(j.ringMirror[r]).c_str(), GetFileExInfoStandard, &a))
            has = "mirror file " + Num(((unsigned long long)a.nFileSizeHigh << 32) | a.nFileSizeLow) + " bytes";
        *text += "Ring square " + NumI(j.ringX[r]) + "," + NumI(j.ringY[r]) + " (listed, not attached): zone." + NumI(j.ringX[r]) + "." + NumI(j.ringY[r])
                 + ".zone " + has + "; this game's record: " + j.ringStamp[r] + "\r\n";
    }
    if (j.areaServerDir.empty()) { *text += "World-server files: none (" + j.areaServerWhy + ")\r\n"; return true; }
    /* the world server's files of the square - only on the game that runs it */
    const std::wstring dir = Widen(j.areaServerDir);
    std::vector<std::string> names;
    if (!ListFolder(dir, &names, &err)) { *text += "World-server files: the world server's folder could not be listed (Windows error " + Num((unsigned long long)err) + ")\r\n"; return true; }
    const std::vector<std::string> stems = areareport::SquareStems(names, j.areaX, j.areaY);
    if (stems.empty()) *text += "World-server files of square " + sq + ": none in the world server's folder\r\n";
    if (stems.size() > areareport::kSquareFilesMax)
        *text += "World-server files of square " + sq + ": " + Num((unsigned long long)stems.size()) + " records, the first " + Num((unsigned long long)areareport::kSquareFilesMax) + " read\r\n";
    for (size_t i = 0; i < stems.size() && i < areareport::kSquareFilesMax; ++i)
    {
        if (*stop != 0) return false;
        if (areareport::AreaReadFull(areaPacked))
        {   /* fold 3: the area share of the report is spent - the rest are not read */
            *text += areareport::ServerZipName(stems[i]) + ": not attached (size) - the area files read before it already come to " + Num(areaPacked)
                     + " compressed bytes, the area share of the report (" + Num(areareport::AreaReadLimit()) + "); not read\r\n";
            continue;
        }
        coopstore::MetaLine m;
        tooBig = 0;
        const int c = CheckServerRecord(dir, stems[i], &b, &m, &tooBig);
        const std::string zn = areareport::ServerZipName(stems[i]);
        const std::string stamp = MetaWords(c, m);
        if (b.empty())
        {
            *text += zn + ": not attached - " + (tooBig ? "over " + Num(areareport::kFileMax) + " bytes; " : std::string("no bytes; ")) + areareport::CheckWords(c)
                     + (stamp.empty() ? std::string() : "; " + stamp) + "\r\n";
            continue;
        }
        AreaFile f;
        f.zipName = zn;
        f.serverCopy = 1;
        f.what = "the world server's record " + stems[i] + " of map square " + sq + ", " + Num((unsigned long long)b.size()) + " bytes, " + areareport::CheckWords(c)
                 + (stamp.empty() ? std::string() : "; " + stamp);
        f.sidNote = SidNote(b, j.testSid);
        PackArea(b, &f);
        areaPacked += f.pack.segs.empty() ? 0 : f.pack.segs[0].bytes.size();
        files->push_back(f);
    }
    /* the ring's world-server records: names and stamps (their .meta lines), no files */
    for (size_t r = 0; r < j.ringX.size(); ++r)
    {
        const std::vector<std::string> rs = areareport::SquareStems(names, j.ringX[r], j.ringY[r]);
        if (rs.empty()) continue;
        *text += "Ring square " + NumI(j.ringX[r]) + "," + NumI(j.ringY[r]) + " world-server records (listed, not attached):";
        for (size_t i = 0; i < rs.size() && i < areareport::kSquareFilesMax; ++i)
        {
            std::vector<char> meta;
            coopstore::MetaLine m;
            const int st = ReadWhole(dir + L"\\" + Widen(rs[i]) + L".meta", 65536u, &meta, &err, 0);
            const bool parsed = st == (int)coopstore::kFileReadable && coopstore::MetaParse(areareport::FirstLine(std::string(meta.begin(), meta.end())), &m);
            *text += std::string(i == 0 ? " " : "; ") + rs[i] + " ("
                     + (parsed ? areareport::StampWords(m.owner == coopstore::kOwnerUnknown ? -1 : (int)m.owner, m.writtenAt, m.seq) : std::string("no .meta line read")) + ")";
        }
        if (rs.size() > areareport::kSquareFilesMax) *text += "; and " + Num((unsigned long long)(rs.size() - areareport::kSquareFilesMax)) + " more";
        *text += "\r\n";
    }
    return true;
}
/* ONE LAUNCH THAT DID NOT QUIT NORMALLY, kept in the crashes folder (src/common/crashkeep.h; coop_log.cpp keeps it at the next
   start). state: 0 read, 1 not repeated (its log is the same file as copy 1 or 2, which the report carries anyway), 2 nothing in
   it could be read, 3 left out because its newest log part is missing or could not be read (`why`): without it the entry cannot
   be checked against copy 1 and 2. crashState: 0 no Kenshi crash file in it, 1 read, 2 could not be read (crashErr), 3 over
   4 MB. `note`: its other log parts that are there but could not be read. */
struct KeptLaunch
{
    std::string entry;
    int state;
    std::string sameAs;
    coopbug::LogPack part[cooplogrot::kPartKinds];
    bool have[cooplogrot::kPartKinds];
    std::string crashName;
    std::vector<unsigned char> crash;
    int crashState;
    unsigned long crashErr;
    std::string why, note;
    KeptLaunch() : state(0), crashState(0), crashErr(0) { for (int k = 0; k < (int)cooplogrot::kPartKinds; ++k) have[k] = false; }
};
/* Every entry of `folder` (<mod folder>\crashes\), newest first: each log part read and packed as a log is (the same scrub), its
   crash file whole (at most 4 MB). `size1`/`end1`, `size2`/`end2`: copy 1's and copy 2's size and last write (0 = absent).
   False = the report was stopped. */
bool ReadKept(const std::wstring& folder, unsigned long long size1, long long end1, unsigned long long size2, long long end2,
              const coopbug::ScrubWords& words, volatile long* stop, std::vector<KeptLaunch>* out)
{
    out->clear();
    if (folder.empty()) return true;
    std::vector<std::string> names;
    WIN32_FIND_DATAW fd;
    HANDLE f = ::FindFirstFileW((folder + L"*").c_str(), &fd);
    if (f != INVALID_HANDLE_VALUE)
    {
        do { if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) names.push_back(Narrow(fd.cFileName)); } while (::FindNextFileW(f, &fd));
        ::FindClose(f);
    }
    const std::vector<std::string> entries = swcrashkeep::EntriesNewestFirst(names);
    out->resize(entries.size());   /* filled in place: the report's parts point into it */
    const std::string base(swnames::kLog);
    std::string raw;
    for (size_t i = 0; i < entries.size(); ++i)
    {
        KeptLaunch& e = (*out)[i];
        e.entry = entries[i];
        const std::wstring dir = folder + Widen(entries[i]) + L"\\";
        bool any = false;
        for (int k = 0; k < (int)cooplogrot::kPartKinds && e.state == 0; ++k)   /* the newest part first: it decides the repeat */
        {
            long long end = 0;
            coopbug::LogPack& p = e.part[k];
            const std::wstring path = dir + Widen(cooplogrot::PartName(base, 0, k));
            e.have[k] = ReadTail(path, coopbug::kRawLogWindow, &raw, &p.rawTotal, &p.rawDropped, &end);
            if (!e.have[k])
            {
                const DWORD rerr = ::GetLastError();
                const bool missing = ::GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;
                if (k == (int)cooplogrot::kPartCurrent)
                {
                    e.state = 3;
                    e.why = missing ? std::string("its newest log part is missing") : "its newest log part could not be read (Windows error " + Num(rerr) + ")";
                }
                else if (!missing)
                    e.note += std::string("; its ") + (k == (int)cooplogrot::kPartStart ? "opening" : "middle") + " log part could not be read (Windows error " + Num(rerr) + ")";
                continue;   /* a missing opening or middle part: a log under 2 MB has none, one never cut twice no middle part */
            }
            any = true;
            if (k == (int)cooplogrot::kPartCurrent && swcrashkeep::SameLog(p.rawTotal, end, size1, end1)) { e.state = 1; e.sameAs = swnames::kLogPrev; }
            else if (k == (int)cooplogrot::kPartCurrent && swcrashkeep::SameLog(p.rawTotal, end, size2, end2)) { e.state = 1; e.sameAs = swnames::kLogPrev2; }
            else if (!coopbug::PackLog(raw, &p, stop, &words)) return false;
        }
        if (e.state != 0)
        {
            for (int k = 0; k < (int)cooplogrot::kPartKinds; ++k) { e.have[k] = false; e.part[k] = coopbug::LogPack(); }
            continue;
        }
        HANDLE c = ::FindFirstFileW((dir + L"crashDump*").c_str(), &fd);
        if (c != INVALID_HANDLE_VALUE)
        {
            do
            {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || coopbug::CrashFileKind(Narrow(fd.cFileName)) == 0) continue;
                unsigned long long total = 0, dropped = 0;
                e.crashName = Narrow(fd.cFileName);
                if (!ReadTail(dir + fd.cFileName, 4ull << 20, &raw, &total, &dropped, 0)) { e.crashState = 2; e.crashErr = ::GetLastError(); continue; }
                if (dropped != 0) { e.crashState = 3; continue; }
                e.crash.assign(raw.begin(), raw.end());
                e.crashState = 1;
                any = true;
                break;
            } while (::FindNextFileW(c, &fd));
            ::FindClose(c);
        }
        if (!any) e.state = 2;
    }
    return true;
}
std::string UtcNow()
{
    SYSTEMTIME t; ::GetSystemTime(&t);
    char b[64]; _snprintf(b, 63, "%04d-%02d-%02d %02d:%02d:%02d UTC", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); b[63] = 0;
    return b;
}
std::string LogLine(const std::string& name, const std::string& what, const coopbug::LogPack& p, unsigned long long cut, bool cutAtEnd)
{
    std::string s = name + ": " + what + ", " + Num(p.rawTotal) + " bytes, " + Num(p.ipsScrubbed) + " IP addresses removed";
    const unsigned long long dropped = p.rawDropped + (cutAtEnd ? 0 : cut);
    if (dropped != 0) s += "; its oldest " + Num(dropped) + " bytes are not included (the whole report is kept under " + Num(coopbug::kPackLimit) + " bytes, compressed)";
    if (cutAtEnd && cut != 0) s += "; its last " + Num(cut) + " bytes are not included, its first bytes are (the whole report is kept under " + Num(coopbug::kPackLimit) + " bytes, compressed)";
    return s + "\r\n";
}
void RunJob(Job& j)
{
    std::vector<unsigned char> body;
    std::string boundary;
    int serverIn = 0;   /* 1 = a part of the world server's log is in the zip */
    if (j.sendOnly)
    {
        Lock l;
        body = g_sh.body;
        boundary = g_sh.boundary;
        serverIn = g_sh.serverIn;
    }
    else
    {
        QuietLogFlush(false);   /* the quiet gates' held counts into this launch's log before it is read */
        LogHeldLinesSection();   /* the recent held-back lines (last 5 min) as one section at this launch's log end, once per report, before it is read */
        volatile long* stop = j.testPack ? &g_testStop : StopOf(j.gen);
        coopbug::LogPack cur, prev, older;
        std::string raw;
        long long prevEnd = 0, olderEnd = 0;
        const bool haveCur = ReadTail(j.log0, coopbug::kRawLogWindow, &raw, &cur.rawTotal, &cur.rawDropped, 0);
        if (haveCur && !coopbug::PackLog(raw, &cur, stop, &j.words)) return;
        const bool havePrev = ReadTail(j.log1, coopbug::kRawLogWindow, &raw, &prev.rawTotal, &prev.rawDropped, &prevEnd);
        const long long prevCrashAt = havePrev ? swcrashkeep::CrashLineUtcSec(raw.data(), raw.size()) : 0;   /* T-1374 fold: its [CRASH] time */
        if (havePrev && !coopbug::PackLog(raw, &prev, stop, &j.words)) return;
        const bool haveOlder = ReadTail(j.log2, coopbug::kRawLogWindow, &raw, &older.rawTotal, &older.rawDropped, &olderEnd);
        const long long olderCrashAt = haveOlder ? swcrashkeep::CrashLineUtcSec(raw.data(), raw.size()) : 0;
        if (haveOlder && !coopbug::PackLog(raw, &older, stop, &j.words)) return;
        /* the world server's log, newest bytes kept like the game's logs, scrubbed by the same PackLog (it names players by their
           identity code); no file there (no world server started, or one that never wrote) = no part and no line */
        coopbug::LogPack server;
        const bool haveServer = !j.serverLog.empty() && ReadTail(j.serverLog, coopbug::kRawLogWindow, &raw, &server.rawTotal, &server.rawDropped, 0);
        if (haveServer && !coopbug::PackLog(raw, &server, stop, &j.words)) return;
        /* a launch whose log grew past 2 MB is in up to three parts: its opening (.start, the first 2 MB), its middle (.prev)
           and its newest part (the log itself, read above) - packed the same way, sent in that order, in that launch's share */
        coopbug::LogPack opening[3], middle[3];
        bool haveOpening[3], haveMiddle[3];
        for (int L = 0; L < 3; ++L)
        {
            haveOpening[L] = !j.logStart[L].empty() && ReadTail(j.logStart[L], coopbug::kRawLogWindow, &raw, &opening[L].rawTotal, &opening[L].rawDropped, 0);
            if (haveOpening[L] && !coopbug::PackLog(raw, &opening[L], stop, &j.words)) return;
            haveMiddle[L] = !j.logMiddle[L].empty() && ReadTail(j.logMiddle[L], coopbug::kRawLogWindow, &raw, &middle[L].rawTotal, &middle[L].rawDropped, 0);
            if (haveMiddle[L] && !coopbug::PackLog(raw, &middle[L], stop, &j.words)) return;
        }
        raw.clear();
        std::string crashName; std::vector<unsigned char> crash;
        const int crashLaunch = FindCrash(j.crashFolders, havePrev ? prevEnd : 0, haveOlder ? olderEnd : 0, prevCrashAt, olderCrashAt, &crashName, &crash);
        const bool haveCrash = crashLaunch != 0;
        /* the launches that did not quit normally, kept in the crashes folder, newest first; one whose log is copy 1 or 2 is not
           repeated (that log is in the report already) */
        std::vector<KeptLaunch> kept;
        if (!ReadKept(j.crashFolder, havePrev ? prev.rawTotal : 0, havePrev ? prevEnd : 0, haveOlder ? older.rawTotal : 0, haveOlder ? olderEnd : 0,
                      j.words, stop, &kept)) return;
        /* T-1402: the stored copy of the reporter's map square (reading only; the files whole, never scrubbed) */
        std::vector<AreaFile> area;
        std::string areaText;
        if (!ReadArea(j, stop, &area, &areaText)) return;
        /* the nearby players' logs: the main thread hands them over when its wait is over (coopbug::NearbyWaitOver) */
        std::vector<NearbyLog> nearby;
        std::string nearbyNote;
        if (j.testPack)
        {
            /* T-1401 2b: the test pack asks nearby games too (BugReportTestPack); the main thread hands their answers over in
               g_testNb. Never waited for past kNearbyTotalMs + 10 s (a player's report that asks takes the ask over and hands it on). */
            const DWORD waitFrom = ::GetTickCount();
            for (;;)
            {
                { Lock l; if (g_testNb.done) { nearby.swap(g_testNb.nearby); nearbyNote = g_testNb.note; break; } }
                if ((unsigned int)(::GetTickCount() - waitFrom) >= coopbug::kNearbyTotalMs + 10000u)
                { nearbyNote = "asked; no answers handed over within " + Num((coopbug::kNearbyTotalMs + 10000u) / 1000u) + " s"; break; }
                ::Sleep(50);
            }
        }
        else for (;;)
        {
            if (*stop != 0) return;
            {
                Lock l;
                if (g_sh.gen != j.gen) return;
                if (g_sh.nearbyFinal) { nearby.swap(g_sh.nearby); nearbyNote = g_sh.nearbyNote; break; }
            }
            ::Sleep(50);
        }
        /* Kenshi's own Havok.log: its walking-map lines of the player's area and the eight round it (common/havoklines.h), scrubbed by
           the same PackLog; the game holds the file open, so it is read shared */
        coopbug::LogPack havok;
        std::string havokNote;
        bool haveHavok = false;
        if (!j.haveArea) havokNote = "no player character was seen in a world this launch, so no area to take lines of";
        else
        {
            unsigned long long havokBytes = 0, havokUnseen = 0;
            if (!ReadTail(GameFolder() + L"Havok.log", havoklines::kReadWindow, &raw, &havokBytes, &havokUnseen, 0))
                havokNote = "Kenshi's Havok.log is not there or could not be read (Windows error " + Num((unsigned long long)::GetLastError()) + ")";
            else
            {
                SYSTEMTIME ht;
                char clock[16];
                ::GetLocalTime(&ht);
                _snprintf_s(clock, sizeof clock, _TRUNCATE, "%02d:%02d:%02d", (int)ht.wHour, (int)ht.wMinute, (int)ht.wSecond);
                havoklines::Extract picked;
                havoklines::Pick(raw, j.areaX, j.areaY, havoklines::kKeepBytes, &picked);
                const std::string havokText = havoklines::FileText(picked, j.areaX, j.areaY, havokBytes, havokUnseen, clock);
                havok.rawTotal = havokText.size();
                if (!coopbug::PackLog(havokText, &havok, stop, &j.words)) return;
                haveHavok = true;
                DebugLog(std::string("[BUG] ") + havoklines::kFile + ": area " + NumI(j.areaX) + "," + NumI(j.areaY) + " and the eight round it, kept " + Num(picked.kept) + " of " + Num(picked.lines)
                         + " lines of Kenshi's Havok.log; cut: older " + Num(picked.older) + ", file-loading lines " + Num(picked.files) + ", paths " + Num(picked.paths));
            }
            raw.clear();
        }
        /* the budget (372) */
        std::vector<ZipPart> parts;
        const int launchOrder[3] = { (int)coopbug::kOrderThisLog, coopbug::EarlierLogOrder(1, crashLaunch), coopbug::EarlierLogOrder(2, crashLaunch) };
        const char* const launchWords[3] = { "this launch's mod log",
                                             crashLaunch == 1 ? "the mod log of the launch that crashed, the previous launch" : "the previous launch's mod log",
                                             crashLaunch == 2 ? "the mod log of the launch that crashed, two launches ago" : "the mod log from two launches ago" };
        /* the opening and middle parts of launch L, in that order, before its newest part: same order (the launch's share), the
           middle cut first, then the opening (never the opening before the middle) */
        struct LaunchParts
        {
            static void Add(std::vector<ZipPart>* out, int L, int order, const char* words, const coopbug::LogPack* op, bool haveOp,
                            const coopbug::LogPack* mid, bool haveMid)
            {
                if (haveOp)
                {
                    ZipPart p = { cooplogrot::PartName(std::string(swnames::kLog), L, cooplogrot::kPartStart), order, op, 0,
                                  std::string(words) + ", its opening part (the first 2 MB of that launch)", 1 };
                    out->push_back(p);
                }
                if (haveMid)
                {
                    ZipPart p = { cooplogrot::PartName(std::string(swnames::kLog), L, cooplogrot::kPartPrev), order, mid, 0,
                                  std::string(words) + ", the part before its newest one (the bytes between the two were cut to keep "
                                  "the log under 10 MB)", 2 };
                    out->push_back(p);
                }
            }
        };
        LaunchParts::Add(&parts, 0, launchOrder[0], launchWords[0], &opening[0], haveOpening[0], &middle[0], haveMiddle[0]);
        if (haveCur) { ZipPart p = { swnames::kLog, coopbug::kOrderThisLog, &cur, 0, "this launch's mod log" }; parts.push_back(p); }
        if (haveServer)
        {
            ZipPart p = { std::string("world-server/") + swnames::kServerLog, coopbug::kOrderServerLog, &server, 0,
                          "the log of the world server this computer ran for this world" };
            parts.push_back(p);
        }
        LaunchParts::Add(&parts, 1, launchOrder[1], launchWords[1], &opening[1], haveOpening[1], &middle[1], haveMiddle[1]);
        if (havePrev)
        {
            ZipPart p = { swnames::kLogPrev, coopbug::EarlierLogOrder(1, crashLaunch), &prev, 0,
                          crashLaunch == 1 ? "the mod log of the launch that crashed, the previous launch" : "the previous launch's mod log" };
            parts.push_back(p);
        }
        LaunchParts::Add(&parts, 2, launchOrder[2], launchWords[2], &opening[2], haveOpening[2], &middle[2], haveMiddle[2]);
        if (haveOlder)
        {
            ZipPart p = { swnames::kLogPrev2, coopbug::EarlierLogOrder(2, crashLaunch), &older, 0,
                          crashLaunch == 2 ? "the mod log of the launch that crashed, two launches ago" : "the mod log from two launches ago" };
            parts.push_back(p);
        }
        if (haveCrash)
        {
            ZipPart p = { crashName, coopbug::kOrderCrash, 0, &crash,
                          crashLaunch == 1 ? "Kenshi's crash file from the previous launch (it ended that launch)"
                                           : "Kenshi's crash file from two launches ago (it ended that launch)" };
            parts.push_back(p);
        }
        for (size_t k = 0; k < nearby.size(); ++k)
        {
            ZipPart p = { "nearby/slot" + Num(nearby[k].slot) + "-" + coopbug::SafeName(nearby[k].name) + "/" + swnames::kLog,
                          coopbug::kOrderNearby, &nearby[k].pack, 0, nearby[k].name + "'s current mod log (a nearby player, slot " + Num(nearby[k].slot) + ")" };
            parts.push_back(p);
        }
        /* the kept launches' files, under crashes/<entry>/ - the lowest order, so they are cut first */
        for (size_t i = 0; i < kept.size(); ++i)
        {
            if (kept[i].state != 0) continue;
            const std::string dir = std::string(swcrashkeep::kFolder) + "/" + kept[i].entry + "/";
            const std::string words = "a launch that did not quit normally, kept at its next start (" + kept[i].entry + ")";
            for (int k = 0; k < (int)cooplogrot::kPartKinds; ++k)
            {
                if (!kept[i].have[k]) continue;
                const bool opening = k == (int)cooplogrot::kPartStart, middle = k == (int)cooplogrot::kPartPrev;
                ZipPart p = { dir + cooplogrot::PartName(std::string(swnames::kLog), 0, k), coopbug::kOrderKeptCrash, &kept[i].part[k], 0,
                              words + (opening ? ", its mod log's opening part" : middle ? ", its mod log's part before its newest one" : ", its mod log"),
                              0, (int)i,
                              opening ? (int)swcrashkeep::kKindOpening : middle ? (int)swcrashkeep::kKindMiddle : (int)swcrashkeep::kKindNewest };
                parts.push_back(p);
            }
            if (!kept[i].crash.empty())
            {
                ZipPart p = { dir + kept[i].crashName, coopbug::kOrderKeptCrash, 0, &kept[i].crash, words + ", Kenshi's crash file that ended it",
                              0, (int)i, (int)swcrashkeep::kKindCrashFile };
                parts.push_back(p);
            }
        }
        /* T-1402: the stored square's files, under area/ - order kOrderArea, each whole or not at all */
        for (size_t i = 0; i < area.size(); ++i)
        {
            ZipPart p = { area[i].zipName, coopbug::kOrderArea, &area[i].pack, 0, area[i].what, 0, 0, 0, area[i].serverCopy };
            parts.push_back(p);
        }
        if (haveHavok)
        {
            ZipPart p = { havoklines::kFile, coopbug::kOrderKeptCrash, &havok, 0, "the walking-map lines of Kenshi's own Havok.log for the player's area and the eight round it" };
            parts.push_back(p);
        }
        /* T-910: every [KEEPER] line of this launch, kept in memory (coop_log.h LogKeeperLinesText); its IP addresses removed as a log's are; never cut */
        std::string keeperClean;
        coopbug::ScrubLog(j.keeperText, &j.words, &keeperClean);
        const std::vector<unsigned char> keeperRaw(keeperClean.begin(), keeperClean.end());
        if (!keeperRaw.empty())
        {
            ZipPart p = { kKeeperLinesFile, coopbug::kOrderKeep, 0, &keeperRaw,
                          "every [KEEPER] line this launch wrote (the first 50 and the newest 200, kept in memory so a cut of the log cannot lose them)" };
            parts.push_back(p);
        }
        std::vector<coopbug::BudgetPart> bp(parts.size() + 1);
        for (size_t k = 0; k < parts.size(); ++k)
        {
            if (parts[k].order == coopbug::kOrderArea)
            {   /* T-1402: one compressed segment - whole or not at all */
                bp[k] = areareport::AreaPart(coopbug::ZipEntryOverhead(parts[k].name), parts[k].pack->segs.empty() ? 0 : parts[k].pack->segs[0].bytes.size(), parts[k].areaServer);
                continue;
            }
            if (parts[k].pack == &havok)
            {
                bp[k] = havoklines::Part(coopbug::ZipEntryOverhead(parts[k].name), havok.segs.empty() ? 0 : havok.segs[0].bytes.size());
                continue;
            }
            if (parts[k].order == coopbug::kOrderKeptCrash)
            {
                /* a kept launch's file: cut before every other part and given no floor; its crash file whole or not at all */
                const unsigned long long over = coopbug::ZipEntryOverhead(parts[k].name);
                if (parts[k].pack != 0)
                {
                    std::vector<unsigned long long> segs;
                    for (size_t s = 0; s < parts[k].pack->segs.size(); ++s) segs.push_back(parts[k].pack->segs[s].bytes.size());
                    bp[k] = swcrashkeep::KeptLogPart(over, segs, parts[k].keptAge, parts[k].keptKind);
                }
                else bp[k] = swcrashkeep::KeptFilePart(over, parts[k].raw->size(), parts[k].keptAge);
                continue;
            }
            bp[k].order = parts[k].order;
            bp[k].cutFirst = parts[k].cutFirst;
            bp[k].cutFromEnd = parts[k].cutFirst == 1;   /* a launch's opening part keeps its first bytes */
            bp[k].fixed = coopbug::ZipEntryOverhead(parts[k].name);
            if (parts[k].pack != 0)
            {
                bp[k].fixed += sizeof(coopbug::kFinalBlock);
                for (size_t s = 0; s < parts[k].pack->segs.size(); ++s) bp[k].segBytes.push_back(parts[k].pack->segs[s].bytes.size());
            }
            else { bp[k].fixed += parts[k].raw->size(); bp[k].droppable = parts[k].order != coopbug::kOrderKeep; }   /* T-910: keeper-lines.txt is never dropped */
        }
        /* report.txt and the zip's end record, never cut: a generous reserve, as report.txt is written after the cuts */
        bp[parts.size()].fixed = coopbug::ZipEntryOverhead("report.txt") + 16384u + j.desc.size() + j.bodyText.size() + coopbug::kZipEndBytes;
        coopbug::SetBudgetFloors(&bp, coopbug::kPackLimit);   /* one big log cannot cut every other log to nothing */
        const coopbug::BudgetCut cut = coopbug::PlanBudget(bp, coopbug::kPackLimit);
        /* report.txt */
        std::string m;
        m += std::string(swnames::kBugReportTitle) + "\r\n";
        m += "Made: " + UtcNow() + "\r\n";
        m += std::string("Build: ") + LogBuildLabel() + "\r\n";
        m += j.keeperHead + "\r\n";   /* T-910 */
        m += j.perfHead;   /* owner 2041: the frame-time lines (each CRLF-ended) */
        m += j.info + "\r\n";
        m += "Where: " + j.where + "\r\n\r\n";
        m += j.bodyText;   /* owner 2038 */
        m += "What happened (the player's words):\r\n" + j.desc + "\r\n\r\n";
        m += "Files in this report:\r\n";
        std::vector<coopbug::ZipEntry> es;
        es.push_back(coopbug::ZipEntry());   /* report.txt goes first; it is filled in below */
        for (size_t k = 0; k < parts.size(); ++k)
        {
            /* left out whole, or a log that lost every segment: listed as left out, with no empty file in the zip */
            if (coopbug::PartLeftOut(bp, cut, k)) { m += parts[k].name + ": " + parts[k].what + " - left out to keep the report under " + Num(coopbug::kPackLimit) + " bytes\r\n"; continue; }
            coopbug::ZipEntry e;
            e.name = parts[k].name;
            if (parts[k].pack != 0)
            {
                const size_t nSegs = parts[k].pack->segs.size();
                const bool atEnd = bp[k].cutFromEnd;
                const size_t first = atEnd ? 0 : cut.dropSegs[k];
                const size_t end = atEnd ? nSegs - cut.dropSegs[k] : nSegs;
                unsigned long long rawLen = 0, cutRaw = 0;
                for (size_t s = 0; s < nSegs; ++s) if (s < first || s >= end) cutRaw += parts[k].pack->segs[s].rawLen;
                coopbug::JoinPackRange(*parts[k].pack, first, end, &e.data, &rawLen, &e.crc);
                e.method = 8;
                e.rawLen = (unsigned int)rawLen;
                if (parts[k].order == coopbug::kOrderArea) m += parts[k].name + ": " + parts[k].what + "\r\n";   /* T-1402: a binary file, nothing scrubbed */
                else m += LogLine(parts[k].name, parts[k].what, *parts[k].pack, cutRaw, atEnd);
            }
            else
            {
                e.method = 0;
                e.data = *parts[k].raw;
                e.rawLen = (unsigned int)e.data.size();
                e.crc = coopstore::Crc32(e.data.empty() ? 0 : &e.data[0], e.data.size());
                m += parts[k].name + ": " + parts[k].what + ", " + Num(e.rawLen) + " bytes\r\n";
            }
            es.push_back(e);
        }
        if (!haveCur) m += std::string(swnames::kLog) + ": this launch's mod log could not be read\r\n";
        if (!havePrev) m += std::string(swnames::kLogPrev) + ": there is no previous launch's mod log\r\n";
        if (!haveOlder) m += std::string(swnames::kLogPrev2) + ": there is no mod log from two launches ago\r\n";
        if (!haveHavok) m += std::string(havoklines::kFile) + ": not made - " + havokNote + "\r\n";
        if (!haveCrash) m += "No Kenshi crash file from the last two launches.\r\n";
        /* one line per kept launch that did not quit normally */
        if (kept.empty()) m += std::string("No kept launch that did not quit normally (") + swcrashkeep::kFolder + "/).\r\n";
        for (size_t i = 0; i < kept.size(); ++i)
        {
            const std::string at = std::string(swcrashkeep::kFolder) + "/" + kept[i].entry + "/";
            if (kept[i].state == 1) m += at + ": a launch that did not quit normally - not repeated, it is " + kept[i].sameAs + " above\r\n";
            else if (kept[i].state == 2) m += at + ": a launch that did not quit normally - nothing in it could be read\r\n";
            else if (kept[i].state == 3) m += at + ": a launch that did not quit normally - left out: " + kept[i].why + ", so it could not be checked against "
                                              + swnames::kLogPrev + " and " + swnames::kLogPrev2 + "\r\n";
            else
            {
                std::string c;
                if (kept[i].crashState == 0) c = " (no Kenshi crash file was kept with it)";
                else if (kept[i].crashState == 2) c = " (its Kenshi crash file " + kept[i].crashName + " could not be read, Windows error " + Num(kept[i].crashErr) + ")";
                else if (kept[i].crashState == 3) c = " (its Kenshi crash file " + kept[i].crashName + " is over 4 MB and is not included)";
                m += at + ": a launch that did not quit normally, kept at its next start - its files are listed above" + c + kept[i].note + "\r\n";
            }
        }
        m += "\r\n" + areaText;   /* T-1402: the stored square, its ring and the files not attached */
        m += "\r\nNearby players: " + nearbyNote + "\r\n";
        es[0] = coopbug::StoredEntry("report.txt", m);
        SYSTEMTIME lt; ::GetLocalTime(&lt);
        const std::vector<unsigned char> zip = coopbug::BuildZip(es, coopbug::DosTime(lt.wHour, lt.wMinute, lt.wSecond), coopbug::DosDate(lt.wYear, lt.wMonth, lt.wDay));
        char seed[64]; _snprintf(seed, 63, "----SharedWastelandsReport%08lX%08lX", (unsigned long)::GetTickCount(), (unsigned long)j.gen); seed[63] = 0;
        boundary = coopbug::PickBoundary(seed, j.desc, j.info, zip);
        body = coopbug::BuildMultipart(boundary, j.desc, j.info, zip);
        if (j.testPack)
        {
            /* the TEST-ONLY bugpack lever: the files the report would carry, and nothing is sent */
            std::string list, out;
            for (size_t k = 0; k < es.size(); ++k) list += (k == 0 ? "" : ", ") + es[k].name + " " + Num(es[k].data.size()) + "/" + Num(es[k].rawLen);
            for (size_t k = 0; k < parts.size(); ++k) if (coopbug::PartLeftOut(bp, cut, k)) out += (out.empty() ? "" : ", ") + parts[k].name;
            DebugLog("[BUGREPORT] TEST PACK zip " + Num(zip.size()) + " bytes (limit " + Num(coopbug::kPackLimit) + ", "
                     + (cut.fits ? "within it" : "STILL OVER it") + "), " + Num(es.size()) + " files (name zip-bytes/raw-bytes): " + list
                     + "; left out: " + (out.empty() ? std::string("none") : out) + "; NOT SENT");
            /* T-1402: the stored square - report.txt's area lines and each attached file's line (with the lever's sid count) */
            std::string at;
            for (size_t k = 0; k < parts.size(); ++k)
            {
                if (parts[k].order != coopbug::kOrderArea) continue;
                at += (at.empty() ? "" : " | ") + parts[k].name + (coopbug::PartLeftOut(bp, cut, k) ? " LEFT OUT: " : ": ") + parts[k].what;
            }
            for (size_t i = 0; i < area.size(); ++i) if (!area[i].sidNote.empty()) at += " | " + area[i].zipName + " " + area[i].sidNote;
            std::string lines = areaText;
            for (size_t c = 0; c < lines.size(); ++c) { if (lines[c] == '\r') lines[c] = ' '; else if (lines[c] == '\n') lines[c] = '|'; }
            DebugLog("[BUGREPORT] TEST PACK area: " + lines + " files: " + (at.empty() ? std::string("none") : at));
            return;
        }
        DebugLog("[BUG] report packed: zip " + Num(zip.size()) + " bytes (limit " + Num(coopbug::kPackLimit) + "), " + Num(es.size()) + " files, "
                 + (cut.fits ? "within the limit" : "STILL OVER the limit after every cut") + "; nearby: " + nearbyNote);
        for (size_t k = 0; k < parts.size(); ++k) if (parts[k].order == coopbug::kOrderServerLog && !coopbug::PartLeftOut(bp, cut, k)) serverIn = 1;
        Lock l;
        if (g_sh.gen != j.gen) return;
        g_sh.body = body;   /* kept in memory only (373), for TRY AGAIN */
        g_sh.boundary = boundary;
        g_sh.serverIn = serverIn;
    }
    if (body.empty()) { Finish(j.gen, 0, coopbug::kFailOther, 0); return; }
    SetPhase(j.gen, kPhSending, 0);
    int kind = 0, code = 0;
    std::string trace, reply;
    const int r = Post(j.gen, coopbug::RelayAddress(j.relayMode, j.relayPort), boundary, body, &kind, &code, &trace, &reply);
    if (r < 0) return;
    const unsigned long long thread = r == 1 ? coopbug::ThreadOfReply(reply) : 0ull;
    if (r == 1)
    {   /* T-1401 2c: the thread goes to the main thread (ThreadTick), which tells the nearby games that answered this report's ask */
        Lock l;
        g_sent.gen = j.gen; g_sent.ready = 1; g_sent.thread = thread; g_sent.serverIn = serverIn;
    }
    Finish(j.gen, r == 1 ? 1 : 0, kind, code);
    DebugLog(r == 1 ? std::string("[BUG] report sent (") + Num(body.size()) + " bytes; " + trace + ") to the " + coopbug::RelayServiceName(j.relayMode, j.relayPort)
                      + " report service; its answer '" + coopbug::ReplyForLog(reply) + "' - "
                      + (thread != 0 ? "report thread " + coopbug::ThreadText(thread) : std::string("no thread named (an older report service)"))
                    : "[BUG] report NOT sent to the " + std::string(coopbug::RelayServiceName(j.relayMode, j.relayPort)) + " report service: " + coopbug::FailText(kind, code)
                      + " (kind " + NumI(kind) + ", code " + NumI(code) + "); " + trace
                      + (reply.empty() ? std::string() : "; its answer '" + coopbug::ReplyForLog(reply) + "'"));
}
unsigned __stdcall JobMain(void* arg)
{
    Job* j = (Job*)arg;
    try { RunJob(*j); }
    catch (...) { Finish(j->gen, 0, coopbug::kFailOther, 0); DebugLog("[BUG] the report's worker stopped on a C++ exception"); }
    delete j;
    return 0;
}
unsigned __stdcall TestPackMain(void* arg)
{
    Job* j = (Job*)arg;
    try { RunJob(*j); }
    catch (...) { DebugLog("[BUGREPORT] TEST PACK stopped on a C++ exception"); }
    delete j;
    ::InterlockedExchange(&g_testBusy, 0);
    return 0;
}

/* =========================================================================================================================
   THIS GAME'S ANSWER TO ANOTHER GAME'S ASK (worker thread, then the main thread sends it)
   ========================================================================================================================= */
struct AnswerJob { std::string name; std::wstring log0; unsigned int cap; coopbug::ScrubWords words; AnswerJob() : cap(0) {} };
/* MAIN THREAD: the folders this computer's logs must not tell - the user's profile folder when it does not lie under \Users, and the
   worlds folder when the player keeps it somewhere of his own (not on a switched-off game, which reads no store setting). */
int Runs(int step);   /* below */
coopbug::ScrubWords LogScrubWords()
{
    coopbug::ScrubWords w;
    wchar_t v[1024];
    std::string env[2];
    const wchar_t* const names[2] = { L"USERPROFILE", L"LOCALAPPDATA" };
    for (int i = 0; i < 2; ++i)
    {
        const DWORD n = ::GetEnvironmentVariableW(names[i], v, 1024);
        if (n != 0 && n < 1024) env[i] = Narrow(std::wstring(v, n));
        w.AddProfile(env[i]);
    }
    if (Runs(coopreport::kStepServerLog))
    {
        std::string data;
        coopdata::DataDirChoose("", env[1].empty() ? 0 : env[1].c_str(), env[0].empty() ? 0 : env[0].c_str(), &data);
        const std::string mine = StoreTopDir(), usual = coopdata::WorldsDir(data);
        if (usual.empty() || coopbug::FolderAt(mine, 0, usual) == 0) w.Add(mine, coopbug::kWorldFolderTag);
    }
    return w;
}
unsigned __stdcall AnswerMain(void* arg)
{
    AnswerJob* a = (AnswerJob*)arg;
    std::vector<char> bundle;
    try
    {
        coopbug::LogPack p;
        std::string raw;
        if (ReadTail(a->log0, coopbug::kRawLogWindow, &raw, &p.rawTotal, &p.rawDropped, 0))
            coopbug::PackLogNewest(raw, &p, a->cap > 4096u ? a->cap - 4096u : a->cap, &a->words);   /* room for the bundle's own header */
        bundle = coopbug::BundleEncode(a->name, p);
    }
    catch (...) { bundle.clear(); }
    {
        Lock l;
        g_ans.bundle.swap(bundle);
        g_ans.ready = 1;
    }
    delete a;
    return 0;
}
/* An ask this game will not answer: counted, and logged at most once per coopbug::kRefusalLogGapMs with the count since the
   previous line, so a stream of asks cannot flood the log. */
void AnswerRefused(unsigned int slot, const char* why)
{
    ++g_ansRefused; ++g_ansRefusedUnlogged;
    const DWORD now = ::GetTickCount();
    if (!coopbug::RefusalLogDue(g_ansRefusalLogged != 0, (unsigned int)(now - g_ansRefusalLogAt))) return;
    DebugLog("[BUG] a nearby log ask from slot " + Num(slot) + " not answered: " + why + " (" + NumI(g_ansRefusedUnlogged)
             + " refused since the last such line, " + NumI(g_ansRefused) + " in all; this line is written at most every "
             + Num(coopbug::kRefusalLogGapMs / 1000u) + " s)");
    g_ansRefusalLogged = 1; g_ansRefusalLogAt = now; g_ansRefusedUnlogged = 0;
}
/* T-1401 2b: this game's LOG_REPLY to an ask (bugreport.h kReply*), sent at once - before any packing. */
const char* ReplyWords(unsigned int code)
{
    switch (code)
    {
    case coopbug::kReplySending:       return "sending";
    case coopbug::kReplyQueued:        return "busy, queued";
    case coopbug::kReplyAnsweredYou:   return "answered you recently";
    case coopbug::kReplyLogUnreadable: return "log unreadable";
    case coopbug::kReplyNotLoaded:     return "not loaded here";
    default: break;
    }
    return "unknown";
}
bool SendReply(unsigned int slot, unsigned int askId, unsigned int code, unsigned int detail)
{
    std::vector<char> b;
    coopbug::LogReplyEncode(&b, askId, code, detail);
    if (StoreSendLive(cooplive::kRouteSlot, slot, cooplive::kInnerLogReply, b, true)) return true;
    DebugLog("[BUG] the reply to slot " + Num(slot) + " (ask " + Num(askId) + ": " + ReplyWords(code) + ") could not be sent: the world server road is down");
    return false;
}
/* Is this game busy? Only while an answer is being made, or while its own report's / test pack's packing runs AFTER its own wait
   for nearby logs is over (review HIGH, T-1401 2b fold): a game still WAITING for nearby logs answers - the answer has its own
   worker - so two players who report within 20 s of each other each carry the other's log (decision 1741 b). */
bool AnswerBusy(std::string* why)
{
    if (g_ans.state != 0) { *why = "an answer to slot " + Num(g_ans.slot) + " is being made"; return true; }
    Lock l;
    if (::InterlockedCompareExchange(&g_testBusy, 0, 0) != 0 && g_testNb.done) { *why = "a test pack is being packed"; return true; }
    if (g_gen != 0 && g_sh.gen == g_gen && g_sh.phase == kPhPreparing && g_sh.nearbyFinal) { *why = "its own bug report is being packed"; return true; }
    return false;
}
/* MAIN THREAD. Decide an ask from this game's own state NOW and reply at once: 5 the sector is not loaded here (only in the
   delivery ring), 3 this asker was answered under a minute ago, 2 busy (queued; 0 = the queue is full), 4 the log cannot be read,
   or 1 sending - and only then does the packing start. `fromQueue` = its turn came after a 'busy, queued' reply. */
void AnswerDecide(const coopbug::AskWaiting& w, bool fromQueue)
{
    const unsigned int slot = w.slot, askId = w.ask.askId;
    const DWORD now = ::GetTickCount();
    const std::string head = "[BUG] slot " + Num(slot) + " asked for this game's current log for a bug report (ask " + Num(askId) + ", sector "
                             + NumI(w.ask.sx) + "," + NumI(w.ask.sy) + ", report label " + coopbug::LabelHex(w.ask.label)
                             + (fromQueue ? ", its turn in the queue came " + Num((unsigned int)(now - w.arrivedMs)) + " ms after the ask" : std::string()) + ")";
    Sector sec; sec.x = w.ask.sx; sec.y = w.ask.sy;
    if (SectorLoadedHereTS(sec) != 1)
    {
        SendReply(slot, askId, coopbug::kReplyNotLoaded, 0);
        AnswerRefused(slot, ("replied 'not loaded here' (5): that sector is only in this game's outer ring (ask " + Num(askId) + ")").c_str());
        return;
    }
    g_askedAbout.Note(slot, askId, w.ask.label, (unsigned int)w.arrivedMs);   /* T-1401 2c: this report's thread may come later (LOG_THREAD) */
    const std::map<unsigned int, DWORD>::const_iterator last = g_ansBySlot.find(slot);
    if (!coopbug::AskerMayBeAnswered(last != g_ansBySlot.end(), last != g_ansBySlot.end() ? (unsigned int)(now - last->second) : 0u))
    {
        const unsigned int secs = (unsigned int)(now - last->second) / 1000u;
        SendReply(slot, askId, coopbug::kReplyAnsweredYou, secs);
        AnswerRefused(slot, ("replied 'answered you " + Num(secs) + " s ago' (3): that slot was answered less than a minute ago (ask " + Num(askId) + ")").c_str());
        return;
    }
    std::string why;
    if (AnswerBusy(&why))
    {
        const unsigned int place = g_ansQueue.Add(w);
        SendReply(slot, askId, coopbug::kReplyQueued, place);
        if (place != 0) DebugLog(head + " - busy (" + why + "): replied 'busy, queued' (2), place " + Num(place) + " of at most " + Num(coopbug::kAnswerQueueMax));
        else AnswerRefused(slot, ("replied 'busy, queue full' (2, place 0): " + why + ", and " + Num(coopbug::kAnswerQueueMax) + " asks already wait (ask " + Num(askId) + ")").c_str());
        return;
    }
    const std::wstring log0 = LogFilePath(0);
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (log0.empty() || !::GetFileAttributesExW(log0.c_str(), GetFileExInfoStandard, &fa))
    {
        SendReply(slot, askId, coopbug::kReplyLogUnreadable, 0);
        AnswerRefused(slot, ("replied 'log unreadable' (4): Windows error " + NumI((long long)::GetLastError()) + " (ask " + Num(askId) + ")").c_str());
        return;
    }
    const unsigned long long logBytes = ((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    const unsigned int sizeNote = logBytes > 0xFFFFFFFFull ? 0xFFFFFFFFu : (unsigned int)logBytes;
    if (!SendReply(slot, askId, coopbug::kReplySending, sizeNote)) return;   /* the road is down: the parts could not go either */
    const unsigned int maxBytes = w.ask.maxBytes;
    AnswerJob* a = new AnswerJob;
    a->name = ConfigFilePlayerName();
    a->log0 = log0;
    a->words = LogScrubWords();
    a->cap = maxBytes < coopbug::kNearbyLogMax ? maxBytes : coopbug::kNearbyLogMax;
    { Lock l; g_ans.ready = 0; g_ans.bundle.clear(); }
    g_ans.askId = askId; g_ans.slot = slot; g_ans.next = 0; g_ans.parts = 0; g_ans.askAtMs = w.arrivedMs;   /* the asker's 20 s count from its ask */
    g_ans.state = 1;
    coop::ReportDoors();   /* the door totals and reload[...] line go into the log this answer sends */
    coop::ReportBuild();   /* T-1485 (owner 1912): the building set - [BUILD], [TOWNLINK] and [POWER] REPORT lines and the [FARM] / [MINE]
                              totals (ReportBuild calls ReportFarm) - so a nearby owner's end-of-session counters reach the report */
    const uintptr_t t = _beginthreadex(NULL, 0, &AnswerMain, a, 0, NULL);
    if (t == 0)
    {   /* 'sending' has gone out: say 'log unreadable' (4) so the asker stops waiting for this game (review LOW) */
        delete a; g_ans.state = 0;
        SendReply(slot, askId, coopbug::kReplyLogUnreadable, 0);
        ErrorLog("[BUG] a nearby log ask from slot " + Num(slot) + " not answered: no worker thread (replied 'log unreadable' (4) after 'sending')");
        return;
    }
    ::CloseHandle((HANDLE)t);
    g_ansBySlot[slot] = now;
    DebugLog(head + " - replied 'sending' (1, its log " + Num(logBytes) + " bytes before packing); it is being sent; the player is not told");
}
void AnswerStart(const coopbug::LogAsk& ask, unsigned int slot)
{
    coopbug::AskWaiting w;
    w.ask = ask; w.slot = slot; w.arrivedMs = ::GetTickCount();
    AnswerDecide(w, false);
}
/* MAIN THREAD: the next part only when coopbug::AnswerPartDue says the world-server link is nearly idle, so the answer never
   crowds the play that uses that link; an answer the asker has stopped waiting for ends (coopbug::AnswerExpired). */
void AnswerTick()
{
    for (size_t i = 0; i < g_ansQueue.q.size(); ++i)   /* review LOW: a player who left takes his waiting asks with him */
        if (StoreRosterSlotInWorld((int)g_ansQueue.q[i].slot) == 0)
        {
            const unsigned int gone = g_ansQueue.q[i].slot;
            const size_t n = g_ansQueue.DropSlot(gone);
            DebugLog("[BUG] slot " + Num(gone) + " left the world: its " + Num(n) + " waiting ask(s) dropped from the queue");
            break;   /* the rest are looked at next frame */
        }
    if (g_ans.state == 0 && g_ansQueue.Size() != 0)   /* T-1401 2b: free again - the oldest waiting ask */
    {
        std::string why;
        coopbug::AskWaiting w;
        if (!AnswerBusy(&why) && g_ansQueue.Take(&w))
        {
            const unsigned int waited = (unsigned int)(::GetTickCount() - w.arrivedMs);
            if (coopbug::AnswerExpired(waited))
                DebugLog("[BUG] the queued ask from slot " + Num(w.slot) + " (ask " + Num(w.ask.askId) + ", report label " + coopbug::LabelHex(w.ask.label)
                         + ") waited " + Num(waited / 1000u) + " s - past the asker's " + Num(coopbug::kNearbyTotalMs / 1000u) + " s wait; not answered (written here only)");
            else AnswerDecide(w, true);
        }
    }
    if (g_ans.state == 1)
    {
        Lock l;
        if (!g_ans.ready) return;
        g_ans.state = 2;
        g_ans.parts = coopbug::PartCountFor((unsigned int)g_ans.bundle.size());
        g_ans.lastSentMs = ::GetTickCount() - coopbug::kPartGapMs;
    }
    if (g_ans.state != 2) return;
    const DWORD now = ::GetTickCount();
    if (coopbug::AnswerExpired((unsigned int)(now - g_ans.askAtMs)))
    {
        DebugLog("[BUG] the answer to slot " + Num(g_ans.slot) + " stopped at part " + Num(g_ans.next) + " of " + Num(g_ans.parts)
                 + ": the asking game stopped waiting " + Num(coopbug::kNearbyTotalMs / 1000u) + " s after it asked");
        g_ans.state = 0; g_ans.bundle.clear();
        return;
    }
    long long queuedPackets = 0, queuedBytes = 0;
    const bool queueKnown = StoreLiveSendQueued(&queuedPackets, &queuedBytes);
    if (!coopbug::AnswerPartDue((unsigned int)(now - g_ans.lastSentMs), queueKnown, queuedBytes)) return;
    g_ans.lastSentMs = now;
    if (g_ans.next < g_ans.parts)
    {
        std::vector<char> part;
        coopbug::LogPartEncode(&part, g_ans.askId, g_ans.bundle, g_ans.next);
        if (!StoreSendLive(cooplive::kRouteSlot, g_ans.slot, cooplive::kInnerLogPart, part, true))
        {
            DebugLog("[BUG] the answer to slot " + Num(g_ans.slot) + " stopped at part " + Num(g_ans.next) + " of " + Num(g_ans.parts) + ": the world server road is down");
            g_ans.state = 0; g_ans.bundle.clear();
            return;
        }
        ++g_ans.next;
    }
    if (g_ans.next >= g_ans.parts)
    {
        DebugLog("[BUG] the answer to slot " + Num(g_ans.slot) + " is sent: " + Num(g_ans.bundle.size()) + " bytes in " + Num(g_ans.parts) + " parts");
        g_ans.state = 0; g_ans.bundle.clear();
    }
}

/* =========================================================================================================================
   THIS GAME'S ASK (MAIN THREAD)
   ========================================================================================================================= */
/* a report's label: 16 bytes mixed from the clocks, the process and the ask number - a tag, nothing personal, never all zero */
void NewLabel(unsigned char* label)
{
    LARGE_INTEGER qpc; qpc.QuadPart = 0; ::QueryPerformanceCounter(&qpc);
    unsigned int x = (unsigned int)qpc.LowPart ^ ((unsigned int)qpc.HighPart * 2654435761u) ^ (::GetTickCount() * 40503u) ^ (::GetCurrentProcessId() << 7) ^ (g_askNext * 97u);
    unsigned int any = 0;
    for (size_t k = 0; k < coopbug::kLogLabelBytes; ++k)
    {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        if (x == 0) x = 1u;   /* xorshift never leaves 0 */
        label[k] = (unsigned char)(x >> 24);
        any |= label[k];
    }
    if (any == 0) label[0] = 1;
}
/* 1 = asked: the nearby players' answers are awaited; 0 = nobody to ask (the main thread hands over an empty list at once). */
int AskNearby(long gen, int test, std::string* note)
{
    if (g_col.active && g_col.test)   /* a test pack's ask is taken over: its pack gets what is known (nothing) at once */
    {
        Lock l;
        g_testNb.nearby.clear(); g_testNb.note = "asked; cut short by a player's own report"; g_testNb.done = 1;
    }
    g_col = Collect();
    if (!test) g_lastAsk = LastAsk();   /* T-1401 2c: a new report - the last one's friends are not this one's */
    if (!GameplayRunning()) { *note = "none asked (the report was made at the title screen)"; return 0; }
    if (!StoreLiveReady() || StoreRosterOtherInWorldTS() != 1) { *note = "none asked (no other player was in this world)"; return 0; }
    const Sector s = MyPlayerSector();
    const int key = cooplive::AreaKey(s.x, s.y);
    if (key < 0) { *note = "none asked (this game has no player sector)"; return 0; }
    if (++g_askNext == 0) ++g_askNext;
    coopbug::LogAsk ask;
    ask.askId = g_askNext; ask.maxBytes = coopbug::kNearbyLogMax; ask.sx = s.x; ask.sy = s.y;
    NewLabel(ask.label);
    std::vector<char> in;
    coopbug::LogAskEncode(&in, ask);
    if (!StoreSendLive(cooplive::kRouteArea, cooplive::AreaTarget(key, -1), cooplive::kInnerLogAsk, in, true))
    { *note = "none asked (the world server road is down)"; return 0; }
    g_col.active = 1; g_col.gen = gen; g_col.test = test; g_col.askId = g_askNext; g_col.askAt = ::GetTickCount(); g_col.sx = s.x; g_col.sy = s.y;
    std::memcpy(g_col.label, ask.label, sizeof(g_col.label));
    DebugLog(std::string("[BUG] nearby players asked for their current logs") + (test ? " (TEST PACK)" : "") + " (ask " + Num(g_askNext) + ", sector "
             + NumI(s.x) + "," + NumI(s.y) + ", report label " + coopbug::LabelHex(ask.label) + ")");
    return 1;
}
void CollectTick()
{
    if (!g_col.active) return;
    if (!g_col.test && g_col.gen != g_gen) { g_col = Collect(); return; }   /* CANCEL ended the report it was for */
    /* T-1401 2b: every game heard from - by a reply, by parts, or both */
    std::map<unsigned int, int> heard;
    for (std::map<unsigned int, coopbug::PartsJoin>::const_iterator it = g_col.joins.begin(); it != g_col.joins.end(); ++it) heard[it->first] = 1;
    for (std::map<unsigned int, coopbug::NearbyReply>::const_iterator it = g_col.replies.begin(); it != g_col.replies.end(); ++it) heard[it->first] = 1;
    int owed = 0;
    for (std::map<unsigned int, int>::const_iterator h = heard.begin(); h != heard.end(); ++h)
    {
        const std::map<unsigned int, coopbug::PartsJoin>::const_iterator j = g_col.joins.find(h->first);
        const std::map<unsigned int, coopbug::NearbyReply>::const_iterator r = g_col.replies.find(h->first);
        if (coopbug::ReplyStillOwed(r == g_col.replies.end() ? 0u : r->second.lastCode, r == g_col.replies.end() ? 0u : r->second.lastDetail,
                                    j != g_col.joins.end() && j->second.parts != 0, j != g_col.joins.end() && j->second.Complete())) ++owed;
    }
    if (!coopbug::NearbyWaitOver((unsigned int)(::GetTickCount() - g_col.askAt), owed)) return;
    std::vector<NearbyLog> logs;
    std::vector<coopbug::NearbyReply> said;
    for (std::map<unsigned int, int>::const_iterator h = heard.begin(); h != heard.end(); ++h)
    {
        const std::map<unsigned int, coopbug::PartsJoin>::const_iterator j = g_col.joins.find(h->first);
        const std::map<unsigned int, coopbug::NearbyReply>::const_iterator r = g_col.replies.find(h->first);
        coopbug::NearbyReply one;
        if (r != g_col.replies.end()) one = r->second;
        one.slot = h->first;
        if (j != g_col.joins.end())
        {
            NearbyLog n;
            n.slot = h->first;
            if (j->second.Complete() && coopbug::BundleDecode(j->second.data, &n.name, &n.pack)) { one.name = n.name; one.logState = 1; logs.push_back(n); }
            else one.logState = 2;
        }
        if (one.name.empty()) StoreRosterNameOf((int)one.slot, &one.name);
        said.push_back(one);
    }
    if (!g_col.test && g_col.gen == g_gen)   /* T-1401 2c: the games this report's thread is sent to once it is uploaded */
    {
        g_lastAsk = LastAsk();
        g_lastAsk.valid = 1; g_lastAsk.askId = g_col.askId; g_lastAsk.askAt = (unsigned int)g_col.askAt;
        std::memcpy(g_lastAsk.label, g_col.label, sizeof(g_lastAsk.label));
        for (std::map<unsigned int, int>::const_iterator h = heard.begin(); h != heard.end(); ++h)
        {
            const std::map<unsigned int, coopbug::PartsJoin>::const_iterator j = g_col.joins.find(h->first);
            const std::map<unsigned int, coopbug::NearbyReply>::const_iterator r = g_col.replies.find(h->first);
            if (coopbug::ThreadGoesTo(r == g_col.replies.end() ? 0u : r->second.lastCode, j != g_col.joins.end() && j->second.parts != 0))
                g_lastAsk.slots.push_back(h->first);
        }
    }
    /* the other players in the world that did not reply are only COUNTED, never named (review LOW, privacy): most were never
       asked (not near this part of the map) */
    const int mine = StoreMySlot();
    unsigned int silentCount = 0;
    for (int sl = 0; sl < 64; ++sl)
        if (sl != mine && heard.find((unsigned int)sl) == heard.end() && StoreRosterSlotInWorld(sl) == 1) ++silentCount;
    const std::string note = coopbug::NearbyNoteText(g_col.sx, g_col.sy, said, silentCount);
    DebugLog(std::string("[BUG] nearby logs") + (g_col.test ? " (TEST PACK)" : "") + ": " + note);
    {
        Lock l;
        if (g_col.test) { g_testNb.nearby.swap(logs); g_testNb.note = note; g_testNb.done = 1; }
        else if (g_sh.gen == g_col.gen) { g_sh.nearby.swap(logs); g_sh.nearbyNote = note; g_sh.nearbyFinal = 1; }
    }
    g_col = Collect();
}

/* =========================================================================================================================
   STARTING AND STOPPING A REPORT (MAIN THREAD)
   ========================================================================================================================= */
/* T-1457 (owner decision 1824): a game the address gate switched off asks no other feature of the mod - every step of a report that
   would is skipped (src/common/reportroad.h ReportStepRuns, kStep*), and only the logs and files are collected. */
int Runs(int step) { return coopreport::ReportStepRuns(step, AddrOk()); }
int g_lastAtTitle = 1;   /* T-1457: the pump the report's window last ran on (UiInner) - where a switched-off game's report is made */
std::string WhereNow()
{
    if (!Runs(coopreport::kStepWhereLink)) return g_lastAtTitle ? "the title screen (the mod switched off)" : "a world (the mod switched off)";
    if (!GameplayRunning()) return "the title screen";
    return StoreLiveReady() ? "a multiplayer world" : "a single-player world";
}
/* The folder of a path, with its trailing backslash; empty when it has none. */
std::wstring FolderOfPath(const std::wstring& path)
{
    const std::wstring::size_type k = path.find_last_of(L"\\/");
    return k == std::wstring::npos ? std::wstring() : path.substr(0, k + 1);
}
/* The upload's info line: the mod, the game build and fingerprint, the game-to-game protocol, `where` it was made. */
std::string InfoLine(const std::string& where)
{
    const std::string table = AddrTableName(), fp = AddrExeFingerprint();
    /* T-1457 (T2716): a switched-off game says only THAT it was switched off - the reason the gate gives is far over the 300-character
       limit of both report services (src/common/reportroad.h InfoLineText) and is in the [ADDR] line of the packed log */
    return coopreport::InfoLineText(std::string("Shared Wastelands ") + modversion::kName + "; Game: " + (table.empty() ? std::string("unknown") : table) + " (fingerprint "
                                    + (fp.empty() ? std::string("unknown") : fp) + "); game-to-game protocol " + Num(net::SessionProtocolVersion()) + "; made in " + where,
                                    Runs(coopreport::kStepRefusalInfo));
}
/* What a report reads, gathered on the main thread: its info line, where it is made, the [KEEPER] lines, every file's path. */
void FillJob(Job* j)
{
    j->testPack = 0;
    j->where = WhereNow();
    j->perfHead = coop::PerfReportText();   /* owner 2041: the latest [PERF] line and the 10-minute summary */
    j->info = InfoLine(j->where);
    j->bodyText = MedicalBodyReportText();   /* owner 2038: on the main thread, as the selection is read */
    j->words = LogScrubWords();
    j->relayMode = ConfigBugRelay();   /* T-1401 2c: TEST-ONLY bugrelay= picks the test service */
    j->relayPort = ConfigBugRelayPort();   /* ... and TEST-ONLY bugrelayport= its local copy (coopbug::RelayAddress) */
    if (Runs(coopreport::kStepKeeper))   /* T-1457: not on a switched-off game */
    {
        /* T-910: the empty-shop repairs and every [KEEPER] line of this launch go into the report (report.txt's header, keeper-lines.txt) */
        unsigned long long keeperSeen = 0;
        j->keeperText = LogKeeperLinesText(&keeperSeen);
        j->keeperHead = "Empty-shop repairs this launch: " + coop::ItemsKeeperRepairToken() + "; [KEEPER] lines this launch: " + Num(keeperSeen)
                        + (j->keeperText.empty() ? std::string() : std::string(" (") + kKeeperLinesFile + ")");
    }
    j->log0 = LogFilePath(0); j->log1 = LogFilePath(1); j->log2 = LogFilePath(2); j->crashFolders = swcrashkeep::CrashFolders(GameFolder(), FolderOfPath(j->log0), coop::KenshiSaveRoot());   /* T-1374: and Kenshi's save root, where its crash zip goes */
    for (int L = 0; L < 3; ++L) { j->logStart[L] = LogPartPath(L, cooplogrot::kPartStart); j->logMiddle[L] = LogPartPath(L, cooplogrot::kPartPrev); }
    j->serverLog = Runs(coopreport::kStepServerLog) ? Widen(UiServerLogPath()) : std::wstring();   /* T-1457: not on a switched-off game */
    {   /* T-1488 (log only): whether this report carries a world server log - there is one only when this launch started the world
           server (ui.cpp, g_nbLogPath) - and the day that file was last written (no path); one line a report, the first 20 a launch */
        static unsigned int s_srvLogLines = 0;
        std::string state = !Runs(coopreport::kStepServerLog) ? "not taken on a switched-off game" : j->serverLog.empty() ? "not this launch's server" : "attached";
        std::string day = "-";
        WIN32_FILE_ATTRIBUTE_DATA sfa;
        if (!j->serverLog.empty())
        {
            FILETIME lt; SYSTEMTIME st;
            if (!::GetFileAttributesExW(j->serverLog.c_str(), GetFileExInfoStandard, &sfa)) state = "this launch's server, its file not found";
            else if (::FileTimeToLocalFileTime(&sfa.ftLastWriteTime, &lt) && ::FileTimeToSystemTime(&lt, &st))
            {
                char b[16]; _snprintf(b, 15, "%04u-%02u-%02u", (unsigned)st.wYear, (unsigned)st.wMonth, (unsigned)st.wDay); b[15] = 0;
                day = b;
            }
        }
        SW_RATELOG(s_rlSrvLogLines, "[BUG] world server log", 0, 0, "[BUG] world server log: " + state + " last written " + day);
    }
    const std::wstring modFolder = FolderOfPath(j->log0);
    j->crashFolder = modFolder.empty() ? std::wstring() : modFolder + swcrashkeep::kFolderW + L"\\";
    /* T-1402: the stored copy of the reporter's map square - its names here, its files read on the worker */
    Sector sq; sq.x = -1; sq.y = -1;
    if (Runs(coopreport::kStepArea)) sq = MyLastPlayerSector();   /* T-1457: no map square on a switched-off game - none of its files */
    j->haveArea = (sq.x >= 0 && sq.y >= 0) ? 1 : 0;
    j->areaX = sq.x; j->areaY = sq.y;
    j->areaMirror.clear(); j->areaServerDir.clear(); j->areaStamp.clear(); j->areaServerWhy.clear();
    j->ringX.clear(); j->ringY.clear(); j->ringMirror.clear(); j->ringStamp.clear();
    j->areaMirrorBytes.clear(); j->areaMirrorState = (int)coopstore::kFileAbsent; j->areaMirrorTooBig = 0; j->areaMirrorErr = 0;
    if (j->haveArea)
    {
        int owner = -1; long long at = 0; unsigned long long seq = 0;
        std::string dir;
        j->areaStamp = StoreAreaReportFiles(sq.x, sq.y, &j->areaMirror, &j->areaServerDir, &owner, &at, &seq) ? areareport::StampWords(owner, at, seq) : "none held here";
        if (j->areaServerDir.empty()) j->areaServerWhy = StoreAreaServerNoneWhy();
        areareport::RingSquares(sq.x, sq.y, &j->ringX, &j->ringY);
        for (size_t r = 0; r < j->ringX.size(); ++r)
        {
            std::string mf;
            j->ringStamp.push_back(StoreAreaReportFiles(j->ringX[r], j->ringY[r], &mf, &dir, &owner, &at, &seq) ? areareport::StampWords(owner, at, seq) : "none held here");
            j->ringMirror.push_back(mf);
        }
        /* fold 1: the mirror file is read HERE, on the main thread - the thread that writes it - so the worker never holds it open
           while the game replaces it (usually ~60 KB, at most kFileMax). Not for TRY AGAIN, which posts what was packed before. */
        if (!j->areaMirror.empty() && !j->sendOnly)
            j->areaMirrorState = ReadWhole(Widen(j->areaMirror), areareport::kFileMax, &j->areaMirrorBytes, &j->areaMirrorErr, &j->areaMirrorTooBig);
    }
}
/* MAIN THREAD, at SEND: what the world server's log needs of this report (its label, its world, this computer's own world server);
   TRY AGAIN keeps what the report had. A report made in a world whose link is down belongs to that world still. */
void ServerLogReport(long gen, int sendOnly, int asked)
{
    if (sendOnly) { g_srvReport.gen = gen; return; }
    g_srvReport = ServerReport();
    g_srvReport.gen = gen;
    if (!Runs(coopreport::kStepLiveTicks)) return;   /* a switched-off game has no world server */
    if (asked) std::memcpy(g_srvReport.label, g_col.label, sizeof(g_srvReport.label));
    else NewLabel(g_srvReport.label);
    g_srvReport.world = StoreLinkWorldId();
    if (g_srvReport.world.empty() && GameplayRunning()) g_srvReport.world = StoreHeldWorldId();
    g_srvReport.logPath = UiServerLogPath();
    std::string mirror; int owner = -1; long long at = 0; unsigned long long seq = 0;
    StoreAreaReportFiles(0, 0, &mirror, &g_srvReport.serverDir, &owner, &at, &seq);   /* the server's folder is the same whatever the square */
}
void StartJob(const std::string& desc, int sendOnly)
{
    const long gen = ++g_genNext;
    *StopOf(gen) = 0;
    g_gen = gen;
    std::string note;
    if (!sendOnly && !Runs(coopreport::kStepAskNearby)) note = "none asked (the mod is switched off in this game)";   /* T-1457 */
    const int asked = (sendOnly || !Runs(coopreport::kStepAskNearby)) ? 0 : AskNearby(gen, 0, &note);
    ServerLogReport(gen, sendOnly, asked);
    {
        Lock l;
        g_sh.gen = gen; g_sh.phase = sendOnly ? kPhSending : kPhPreparing; g_sh.pct = 0; g_sh.ok = 0; g_sh.failKind = 0; g_sh.failCode = 0;
        g_sh.nearby.clear(); g_sh.nearbyNote = note; g_sh.nearbyFinal = asked ? 0 : 1;
        if (!sendOnly) { g_sh.body.clear(); g_sh.boundary.clear(); }
    }
    Job* j = new Job;
    j->gen = gen; j->sendOnly = sendOnly; j->desc = desc;
    FillJob(j);
    if (!sendOnly && Runs(coopreport::kStepCounters)) { coop::ReportEverythingForReport(); coop::ReportFarm(); }   /* T-1401: EVERY report counter set (building hits, items, doors, store ... -
                                                                                 what `report` writes, the door totals and reload[...] among them) and the
                                                                                 [FARM] / [MINE] totals go into the log this report packs */
    const uintptr_t t = _beginthreadex(NULL, 0, &JobMain, j, 0, NULL);
    if (t == 0)
    {
        const int err = (int)::GetLastError();
        delete j;
        Finish(gen, 0, coopbug::kFailOther, err);
        ErrorLog("[BUG] the report's worker thread could not start (Windows error " + NumI(err) + ")");
        return;
    }
    ::CloseHandle((HANDLE)t);
    DebugLog(std::string("[BUG] report ") + NumI(gen) + (sendOnly ? " sent again (TRY AGAIN)" : " started") + " from " + WhereNow());
}
void CancelJob(const char* why)
{
    if (g_gen == 0) return;
    *StopOf(g_gen) = 1;
    { Lock l; g_sh.gen = 0; }
    DebugLog(std::string("[BUG] report ") + NumI(g_gen) + " cancelled (" + why + ")");
    g_gen = 0;
    if (!g_col.test) g_col = Collect();   /* a test pack's ask is not the report's */
}

/* =========================================================================================================================
   T-1401 STEP 2c: THE REPORT'S THREAD (owner 1784, F1277 design a)
   ========================================================================================================================= */
/* THE WORLD SERVER'S LOG (src/common/serverlog.h). MAIN THREAD: a sent report's thread goes to the world server of the world the report
   was made in, which uploads its own log into it - unless the report holds that log already. No answer comes back, nothing is shown:
   log lines only. */
void ServerThreadHave(long gen, unsigned long long thread, int serverIn)
{
    if (g_srvReport.gen != gen || !Runs(coopreport::kStepLiveTicks)) return;
    const std::string head = "[BUG] report " + NumI(gen) + ": the world server's log ";
    if (srvlog::ReportHoldsServerLog(serverIn != 0, g_srvReport.logPath, g_srvReport.serverDir)) { DebugLog(head + "is in the report already - the world server is not asked"); return; }
    ServerWaiting w;
    w.gen = gen;
    w.world = g_srvReport.world;   /* never the world of now: another one may have been joined since the report was made */
    if (w.world.empty()) { DebugLog(head + "is not asked for - the report was made outside a multiplayer world"); return; }
    std::memcpy(w.t.label, g_srvReport.label, sizeof(w.t.label));
    w.t.thread = thread;
    w.t.test = ConfigBugRelay() != coopbug::kRelayReal ? 1 : 0;
    if (!srvlog::ReportThreadOk(w.t)) { DebugLog(head + "is not asked for - the report service named no thread a world server takes"); return; }
    w.sinceMs = (unsigned int)::GetTickCount();
    if (g_srvWaiting.size() >= srvlog::kWaitingMax) g_srvWaiting.erase(g_srvWaiting.begin());   /* the oldest gives way */
    g_srvWaiting.push_back(w);
}
/* every bug-report tick: a waiting thread goes out once its own world has this game in, and is forgotten after 30 minutes */
void ServerThreadTick()
{
    if (g_srvWaiting.empty()) return;
    const std::string in = StoreLinkWorldId();
    for (size_t i = 0; i < g_srvWaiting.size();)
    {
        ServerWaiting& w = g_srvWaiting[i];
        const unsigned int age = (unsigned int)::GetTickCount() - w.sinceMs;
        const int d = srvlog::WaitingDecide(w.world, in, age);
        const std::string head = "[BUG] report " + NumI(w.gen) + " thread " + coopbug::ThreadText(w.t.thread) + ": ";
        if (d == srvlog::kWaitDrop)
            DebugLog(head + "its world did not let this game in again within 30 minutes - its world server is not asked for its log");
        else if (d == srvlog::kWaitSend)
        {
            std::vector<char> b;
            if (!srvlog::ReportThreadEncode(&b, w.t) || !StoreSendReportThread(b)) { ++i; continue; }   /* the link fell this moment: it waits on */
            DebugLog(head + "REPORT_THREAD sent - the world server is asked to upload its log into it (report label " + coopbug::LabelHex(w.t.label)
                     + ", " + Num(age / 1000u) + " s after the report was sent" + (w.t.test ? ", a test game" : "") + ")");
        }
        else
        {
            if (!w.said) { w.said = 1; DebugLog(head + "this game is not in the report's world now - its world server is asked once it is again (at most 30 minutes)"); }
            ++i;
            continue;
        }
        g_srvWaiting.erase(g_srvWaiting.begin() + (long)i);
    }
}
/* THE REPORTER, MAIN THREAD: once its report is answered with a thread, each game that answered its ask gets one LOG_THREAD (route
   SLOT). Log lines only; the reporter's own screens are those of any sent report. */
void ThreadTick()
{
    unsigned long long thread = 0;
    long gen = 0;
    int serverIn = 0;
    { Lock l; if (!g_sent.ready) return; g_sent.ready = 0; thread = g_sent.thread; gen = g_sent.gen; serverIn = g_sent.serverIn; }
    ServerThreadHave(gen, thread, serverIn);
    if (!g_lastAsk.valid)
    {
        DebugLog("[BUG] report " + NumI(gen) + ": no nearby game is told its thread - none was asked (or the wait for their answers did not finish)");
        return;
    }
    const LastAsk la = g_lastAsk;
    g_lastAsk = LastAsk();   /* told once */
    if (thread == 0)
    {
        DebugLog("[BUG] report " + NumI(gen) + ": the report service's answer named no thread (an older service) - the " + Num(la.slots.size())
                 + " nearby game(s) that answered ask " + Num(la.askId) + " are not told, so their logs are not uploaded");
        return;
    }
    if (la.slots.empty())
    {
        DebugLog("[BUG] report " + NumI(gen) + " thread " + coopbug::ThreadText(thread) + ": no nearby game answered ask " + Num(la.askId)
                 + " (or each said 'not loaded here') - no LOG_THREAD sent");
        return;
    }
    const unsigned int askAge = (unsigned int)::GetTickCount() - la.askAt;
    if (!coopbug::ThreadAskStillFresh(askAge))
    {
        DebugLog("[BUG] report " + NumI(gen) + " thread " + coopbug::ThreadText(thread) + ": its ask " + Num(la.askId) + " was " + Num(askAge / 1000u)
                 + " s ago (a TRY AGAIN long after the report was made) - past the nearby games' 5-minute window, so no LOG_THREAD is sent to the "
                 + Num(la.slots.size()) + " game(s) that answered: each would refuse it; their logs are not uploaded");
        return;
    }
    coopbug::LogThread t;
    t.askId = la.askId; std::memcpy(t.label, la.label, sizeof(t.label)); t.thread = thread;
    std::vector<char> b;
    coopbug::LogThreadEncode(&b, t);
    std::string sentTo, failed;
    for (size_t i = 0; i < la.slots.size(); ++i)
    {
        if (StoreSendLive(cooplive::kRouteSlot, la.slots[i], cooplive::kInnerLogThread, b, true)) sentTo += (sentTo.empty() ? "" : ", ") + Num(la.slots[i]);
        else failed += (failed.empty() ? "" : ", ") + Num(la.slots[i]);
    }
    DebugLog("[BUG] report " + NumI(gen) + " thread " + coopbug::ThreadText(thread) + ": LOG_THREAD sent to slot(s) " + (sentTo.empty() ? std::string("none") : sentTo)
             + " (ask " + Num(la.askId) + ", report label " + coopbug::LabelHex(la.label) + ")"
             + (failed.empty() ? std::string() : "; NOT sent to slot(s) " + failed + ": the world server road is down"));
}

/* ---- FRIEND ROAD BEGIN (T-1401 2c, owner 1784): a friend's game writes its log only - nothing in this part reaches the screen ---- */
const unsigned long long kThreadCurLogCap = 5000000ull;   /* the current log's share of the upload (compressed); the previous log takes the rest */
const unsigned long long kThreadSlack = 200000ull;        /* room for report.txt, the zip's own bytes and the form's lines */
const unsigned long long kThreadStartLogCap = 1500000ull; /* T-1485: this launch's opening part's share (compressed), after the current log's */
struct ThreadJob
{
    std::string name, info, url, labelHex;
    std::wstring log0, log1;
    std::wstring logStart0;   /* T-1485: this launch's opening part (.start, the first 2 MB), when its log grew past that */
    unsigned long long thread;
    unsigned int askId, fromSlot;
    int relayMode;
    coopbug::ScrubWords words;   /* the folders these logs must not tell (LogScrubWords) */
};
volatile long g_thrBusy = 0;   /* 1 while an upload into a report's thread runs (one at a time) */
volatile long g_thrStop = 0;   /* never raised: such an upload runs to its end */
unsigned int ThreadJitter()
{
    LARGE_INTEGER q; q.QuadPart = 0; ::QueryPerformanceCounter(&q);
    unsigned int x = (unsigned int)q.LowPart ^ (::GetTickCount() * 2654435761u) ^ ((unsigned int)::GetCurrentThreadId() << 11);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return x;
}
/* WORKER THREAD: one try of a thread upload by WinHTTP (PostTo with no progress generation: nothing the screen reads), its log line,
   and the wait between tries - what coopbug::ThreadUploadLoop drives. */
struct ThreadPostIo : public coopbug::ThreadUploadIo
{
    const ThreadJob* t;                      /* all five set by ThreadUploadRun, which outlives the loop */
    const std::string* head;
    const std::string* boundary;
    const std::string* desc;
    const std::vector<unsigned char>* zip;
    coopbug::ThreadTry Try(unsigned int tryNo)
    {
        coopbug::FormFields f;
        f.push_back(std::make_pair(std::string("thread_id"), coopbug::ThreadText(t->thread)));
        const char* ts = coopbug::TestStatusFor(t->relayMode, tryNo);
        if (ts != 0) f.push_back(std::make_pair(std::string("test_status"), std::string(ts)));
        const std::vector<unsigned char> body = coopbug::BuildMultipartWith(*boundary, *desc, t->info, f, *zip);
        PostOut o;
        std::string trace;
        const int r = PostTo(t->url, 0, &g_thrStop, *boundary, body, &o, &trace);
        DebugLog(*head + " try " + Num(tryNo) + " of " + Num(coopbug::kThreadUploadTries) + ": "
                 + (o.relayErr != 0 ? "the service address was refused (error " + NumI(o.relayErr) + ")"
                                    : o.winErr != 0 ? "no answer (Windows error " + NumI(o.winErr) + ")" : "status " + NumI(o.status))
                 + ", answer '" + coopbug::ReplyForLog(o.reply) + "'" + (ts != 0 ? std::string("; asked the test service to answer ") + ts : std::string()) + "; " + trace);
        coopbug::ThreadTry y;
        y.posted = r == 1 ? 1 : 0; y.relayErr = o.relayErr; y.winErr = o.winErr; y.status = o.status; y.retryAfterSec = o.retryAfterSec;
        return y;
    }
    void Wait(unsigned int ms, const coopbug::ThreadTry& last)
    {
        DebugLog(*head + ": the service asked to slow down (Retry-After " + NumI(last.retryAfterSec) + " s) - next try in " + Num(ms) + " ms");
        ::Sleep(ms);
    }
    unsigned int Jitter() { return ThreadJitter(); }
};
/* WORKER THREAD: pack this game's current log, its opening part (.start, T-1485) and its previous log (scrubbed as every report is), upload them with thread_id, retry on
   503 / 429 (coopbug::ThreadUploadNext, RetryWaitMs), never on 404 (the thread is gone: no new post either). */
void ThreadUploadRun(const ThreadJob& t)
{
    const std::string head = "[BUG] thread upload (report thread " + coopbug::ThreadText(t.thread) + ", asked by slot " + Num(t.fromSlot) + ", ask " + Num(t.askId) + ")";
    coopbug::LogPack cur, prev, start;
    std::string raw;
    const bool haveCur = !t.log0.empty() && ReadTail(t.log0, coopbug::kRawLogWindow, &raw, &cur.rawTotal, &cur.rawDropped, 0);
    if (haveCur) coopbug::PackLogNewest(raw, &cur, kThreadCurLogCap, &t.words);
    const unsigned long long curBytes = coopbug::PackBytes(cur, 0) + sizeof(coopbug::kFinalBlock);
    unsigned long long room = coopbug::kPackLimit - kThreadSlack - (curBytes < coopbug::kPackLimit - kThreadSlack ? curBytes : coopbug::kPackLimit - kThreadSlack);
    /* T-1485 (owner 1912): this launch's opening part next (the load, the first [TOWNLINK] lines - F2104), before the previous launch's
       log, which takes what is left; at most kThreadStartLogCap compressed (the part is 2 MB of text at most) */
    const bool haveStart = !t.logStart0.empty() && ReadTail(t.logStart0, coopbug::kRawLogWindow, &raw, &start.rawTotal, &start.rawDropped, 0);
    if (haveStart)
    {
        coopbug::PackLogNewest(raw, &start, room < kThreadStartLogCap ? room : kThreadStartLogCap, &t.words);
        const unsigned long long startBytes = coopbug::PackBytes(start, 0) + sizeof(coopbug::kFinalBlock);
        room = startBytes < room ? room - startBytes : 0;
    }
    const bool havePrev = !t.log1.empty() && ReadTail(t.log1, coopbug::kRawLogWindow, &raw, &prev.rawTotal, &prev.rawDropped, 0);
    if (havePrev) coopbug::PackLogNewest(raw, &prev, room, &t.words);
    raw.clear();
    std::string m = "Logs from a nearby player's game for the bug report in this thread (report label " + t.labelHex + ", ask " + Num(t.askId) + ").\r\n"
                    + t.info + "\r\n\r\n";
    std::vector<coopbug::ZipEntry> es;
    es.push_back(coopbug::ZipEntry());   /* report.txt, filled in below */
    const std::string startName = cooplogrot::PartName(std::string(swnames::kLog), 0, cooplogrot::kPartStart);
    const coopbug::LogPack* packs[3] = { &cur, &start, &prev };
    const bool have[3] = { haveCur, haveStart, havePrev };
    const char* names[3] = { swnames::kLog, startName.c_str(), swnames::kLogPrev };
    const char* whats[3] = { "this launch's mod log", "this launch's mod log, its opening part (the first 2 MB of that launch)", "the previous launch's mod log" };
    for (int k = 0; k < 3; ++k)
    {
        if (!have[k])
        {   /* T-1485: no opening part = this launch's log is still under 2 MB (all of it is in the current log) */
            m += std::string(names[k]) + ": " + (k == 1 ? std::string(whats[k]) + " could not be read (there is none while this launch's log is under 2 MB)" :std::string(whats[k]) + " could not be read") + "\r\n";
            continue;
        }
        coopbug::ZipEntry e;
        e.name = names[k];
        unsigned long long rawLen = 0;
        coopbug::JoinPack(*packs[k], 0, &e.data, &rawLen, &e.crc);
        e.method = 8;
        e.rawLen = (unsigned int)rawLen;
        m += LogLine(names[k], whats[k], *packs[k], 0, false);
        es.push_back(e);
    }
    es[0] = coopbug::StoredEntry("report.txt", m);
    SYSTEMTIME lt; ::GetLocalTime(&lt);
    const std::vector<unsigned char> zip = coopbug::BuildZip(es, coopbug::DosTime(lt.wHour, lt.wMinute, lt.wSecond), coopbug::DosDate(lt.wYear, lt.wMonth, lt.wDay));
    const std::string desc = "Logs from a nearby player's game (" + (t.name.empty() ? std::string("name unknown") : t.name) + ")";
    char seed[64]; _snprintf(seed, 63, "----SharedWastelandsThread%08lX%08X", (unsigned long)::GetTickCount(), t.askId); seed[63] = 0;
    const std::string boundary = coopbug::PickBoundary(seed, desc, t.info, zip);
    DebugLog(head + ": packed zip " + Num(zip.size()) + " bytes (" + Num(es.size() - 1) + " log(s)); uploading to the " + coopbug::RelayModeName(t.relayMode) + " report service");
    ThreadPostIo io;
    io.t = &t; io.head = &head; io.boundary = &boundary; io.desc = &desc; io.zip = &zip;
    unsigned int tries = 0;
    const int outcome = coopbug::ThreadUploadLoop(io, &tries);   /* the retry loop the offline suite runs (t1401c_retry) */
    if (outcome == coopbug::kUpDone) DebugLog(head + ": UPLOADED into thread " + coopbug::ThreadText(t.thread) + " (" + Num(zip.size()) + " bytes, try " + Num(tries) + ")");
    else if (outcome == coopbug::kUpThreadGone) DebugLog(head + ": NOT uploaded - the thread is gone (404); not tried again and no new post made");
    else DebugLog(head + ": NOT uploaded after " + Num(tries) + " tr" + (tries == 1 ? "y" : "ies") + " - see the try lines above");
}
unsigned __stdcall ThreadUploadMain(void* arg)
{
    ThreadJob* t = (ThreadJob*)arg;
    try { ThreadUploadRun(*t); }
    catch (...) { DebugLog("[BUG] thread upload stopped on a C++ exception; nothing more is tried"); }
    delete t;
    ::InterlockedExchange(&g_thrBusy, 0);
    return 0;
}
/* MAIN THREAD: LOG_THREADs accepted while an upload ran (F1287 review: queued, not dropped), oldest first, at most
   coopbug::kThreadQueueMax; ThreadUploadPump starts the next when the running one ends. */
struct ThreadWaiting { coopbug::LogThread lt; unsigned int fromSlot; };
std::vector<ThreadWaiting> g_thrWaiting;
std::string ThreadHead(const coopbug::LogThread& lt, unsigned int fromSlot)
{
    return "[BUG] slot " + Num(fromSlot) + " sent its report's thread " + coopbug::ThreadText(lt.thread) + " (ask " + Num(lt.askId)
           + ", report label " + coopbug::LabelHex(lt.label) + ")";
}
/* MAIN THREAD, g_thrBusy already 1 (the caller took it): the upload's worker thread starts. */
void ThreadUploadLaunch(const coopbug::LogThread& lt, unsigned int fromSlot, const std::string& head)
{
    ThreadJob* t = new ThreadJob;
    t->name = ConfigFilePlayerName();
    t->info = InfoLine(WhereNow());
    t->words = LogScrubWords();
    t->relayMode = ConfigBugRelay();
    t->url = coopbug::RelayAddress(t->relayMode, ConfigBugRelayPort());
    t->labelHex = coopbug::LabelHex(lt.label);
    t->log0 = LogFilePath(0); t->log1 = LogFilePath(1);
    t->logStart0 = LogPartPath(0, cooplogrot::kPartStart);   /* T-1485: absent (not read) while this launch's log is under 2 MB */
    t->thread = lt.thread; t->askId = lt.askId; t->fromSlot = fromSlot;
    coop::ReportDoors(); coop::ReportBuild();   /* as an answer does: the door totals and the building set ([TOWNLINK] / [POWER] REPORT, the farm totals; T-1485) go into the log it uploads */
    const uintptr_t h = _beginthreadex(NULL, 0, &ThreadUploadMain, t, 0, NULL);
    if (h == 0)
    {
        delete t;
        ::InterlockedExchange(&g_thrBusy, 0);
        DebugLog(head + " - not uploaded: no worker thread (Windows error " + NumI((long long)::GetLastError()) + ")");
        return;
    }
    ::CloseHandle((HANDLE)h);
    DebugLog(head + " - accepted: this game's current log (and its opening part), and its previous log, are being uploaded into it; the player is not told");
}
/* MAIN THREAD (BugReportLiveIn): a reporter's LOG_THREAD - taken only for a report this game was asked about (coopbug::AskedList),
   decided when it arrives; while another upload runs it waits its turn (coopbug::ThreadQueueDecide). */
void ThreadUploadStart(const coopbug::LogThread& lt, unsigned int fromSlot)
{
    const std::string head = ThreadHead(lt, fromSlot);
    const int q = coopbug::ThreadQueueDecide(::InterlockedCompareExchange(&g_thrBusy, 0, 0) != 0, g_thrWaiting.size());
    if (q == coopbug::kThrQFull)
    {
        DebugLog(head + " - not uploaded: an upload into a report's thread is running and " + Num(coopbug::kThreadQueueMax) + " more already wait");
        return;
    }
    const int a = g_askedAbout.Accept(lt, fromSlot, (unsigned int)::GetTickCount());
    if (a != coopbug::kThrAccept) { DebugLog(head + " - not uploaded: " + coopbug::ThreadRefusalWords(a)); return; }
    if (q == coopbug::kThrQWait || ::InterlockedCompareExchange(&g_thrBusy, 1, 0) != 0)
    {
        ThreadWaiting w; w.lt = lt; w.fromSlot = fromSlot;
        g_thrWaiting.push_back(w);
        DebugLog(head + " - accepted: it waits its turn behind the upload that is running (" + Num(g_thrWaiting.size()) + " waiting); the player is not told");
        return;
    }
    ThreadUploadLaunch(lt, fromSlot, head);
}
/* MAIN THREAD, every bug-report tick: the next waiting LOG_THREAD's upload starts once none runs. */
void ThreadUploadPump()
{
    if (g_thrWaiting.empty()) return;
    if (::InterlockedCompareExchange(&g_thrBusy, 1, 0) != 0) return;
    const ThreadWaiting w = g_thrWaiting.front();
    g_thrWaiting.erase(g_thrWaiting.begin());
    ThreadUploadLaunch(w.lt, w.fromSlot, ThreadHead(w.lt, w.fromSlot) + " (its turn came; " + Num(g_thrWaiting.size()) + " still waiting)");
}
/* ---- FRIEND ROAD END ---- */

/* =========================================================================================================================
   WIDGETS (MAIN THREAD, inside the SEH frame below)
   ========================================================================================================================= */
MyGUI::Widget* Find(MyGUI::Gui* gui, const char* name) { return gui->findWidgetT(std::string(name), false); }
MyGUI::Widget* Mk(MyGUI::Widget* parent, const char* type, const char* skin, int l, int t, int w, int h, const char* name)
{
    if (parent == 0) return 0;
    return parent->createWidgetT(std::string(type), std::string(skin), MyGUI::IntCoord(l, t, w > 1 ? w : 1, h > 1 ? h : 1),
                                 MyGUI::Align::Default, std::string(name));
}
/* A root widget on the "Info" layer (Kenshi's message box's, above the menus), or "Popup" when Info is unknown. */
MyGUI::Widget* MkRoot(MyGUI::Gui* gui, const char* skin, const MyGUI::IntCoord& c, const char* name)
{
    static const char* const kLayers[2] = { "Info", "Popup" };
    for (int k = 0; k < 2; ++k)
    {
        MyGUI::Widget* w = gui->createWidgetT(std::string("Window"), std::string(skin), c, MyGUI::Align::Default, std::string(kLayers[k]), std::string(name));
        if (w == 0) return 0;
        if (w->getLayer() != 0) return w;
        gui->destroyWidget(w);
    }
    return 0;
}
void ViewSize(int* vw, int* vh)
{
    *vw = 1280; *vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& s = rm->getViewSize(); if (s.width > 0 && s.height > 0) { *vw = s.width; *vh = s.height; } }
}
template <class T> T* As(MyGUI::Widget* w) { return w != 0 ? w->castType<T>(false) : 0; }
void DropRoot(MyGUI::Gui* gui, const char* name)
{
    MyGUI::Widget* w = Find(gui, name);
    if (w == 0) return;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) { im->removeWidgetModal(w); im->resetKeyFocusWidget(); }
    gui->destroyWidget(w);
}
void StyleText(MyGUI::Widget* w, const char* caption, MyGUI::Align align, const MyGUI::Colour& colour)
{
    MyGUI::TextBox* t = As<MyGUI::TextBox>(w);
    if (t == 0) return;
    t->setCaption(MyGUI::UString(caption));
    t->setTextAlign(align);
    t->setTextColour(colour);
}

/* Every row of the report window placed for its client area's size now (coopbug::WinPlace, the one placement): after each grip
   drag (owner 2150). BuildWindow makes the rows at the same placement. */
void PlaceNamed(MyGUI::Gui* gui, const char* name, const coopbug::WinRect& r)
{
    MyGUI::Widget* w = Find(gui, name);
    if (w != 0) w->setCoord(MyGUI::IntCoord(r.l, r.t, r.w, r.h));
}
void LayoutWindow(MyGUI::Gui* gui)
{
    MyGUI::Window* win = As<MyGUI::Window>(Find(gui, kWin));
    MyGUI::Widget* cl = win != 0 ? win->getClientWidget() : 0;
    if (cl == 0 || g_rowH <= 0) return;
    coopbug::WinPlaces p;
    coopbug::WinPlace(cl->getWidth(), cl->getHeight(), g_rowH, g_pad, g_btnW, &p);
    PlaceNamed(gui, kLabel, p.label);
    PlaceNamed(gui, kCounter, p.counter);
    PlaceNamed(gui, kText, p.text);
    PlaceNamed(gui, kStatus, p.status);
    PlaceNamed(gui, kCancelBtn, p.cancel);
    PlaceNamed(gui, kSendBtn, p.send);
    PlaceNamed(gui, kGrip, p.grip);
}

/* THE REPORT WINDOW (mock-up section 3). Built at a row height from the game font's line height (T-1631: 2.25 lines,
   coopui::PanelRowHOfLine; read off a hidden copy of the label, PanelLineHGuess when MyGUI reports none) and as wide as the
   approved page's report window in lines of that font (T-1631: 124 quarter lines of inner width). Its
   opening size is exactly as tall as its rows with the box coopbug::kTextRows rows tall (owner 2148), and is the smallest the size
   grip makes it; it opens at the size the grip last gave it (owner 2150), held to the screen. false = not built (nothing left on
   screen). */
bool BuildWindow(MyGUI::Gui* gui)
{
    int vw = 0, vh = 0;
    ViewSize(&vw, &vh);
    if (vw < 560 || vh < 400) return false;
    const int Wmade = Clamp(vw * 34 / 100, 520, vw - 20);   /* the size it is made at, before the font is read */
    MyGUI::Widget* raw = MkRoot(gui, "Kenshi_WindowCX", MyGUI::IntCoord((vw - Wmade) / 2, vh / 4, Wmade, 400), kWin);
    MyGUI::Window* win = As<MyGUI::Window>(raw);
    MyGUI::Widget* cl = win != 0 ? win->getClientWidget() : 0;
    if (cl == 0) { if (raw != 0) gui->destroyWidget(raw); return false; }
    win->setMovable(false);
    win->setCaption(MyGUI::UString(coopbug::kButtonCaption));
    win->eventWindowButtonPressed += MyGUI::newDelegate(OnWinButton);
    win->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    win->setNeedKeyFocus(true);
    /* the rows: WHAT HAPPENED? with the counter, the box, then CANCEL - the status line - SEND. Row height, padding and button
       width are fixed here at the opening; a bigger window gives its extra room to the box alone (coopbug::WinPlace). */
    const int frameH = raw->getHeight() - cl->getHeight();
    int lineH = 0;
    {
        MyGUI::TextBox* pt = As<MyGUI::TextBox>(Mk(cl, "TextBox", "Kenshi_TextboxPaintedText", 0, 0, 8, 8, "SWBugLineProbe"));
        MyGUI::ISubWidgetText* st = pt != 0 ? pt->getSubWidgetText() : 0;
        if (pt != 0) pt->setVisible(false);
        lineH = st != 0 ? st->getFontHeight() : 0;
        if (lineH <= 0) lineH = coopui::PanelLineHGuess(vh);
    }
    const int rowH = coopui::PanelRowHOfLine(lineH);
    const int pad = coopui::PanelPadXOf(rowH);
    const int innerW0 = (124 * lineH) / 4;
    const int W0 = Clamp(innerW0 + 2 * pad + (raw->getWidth() - cl->getWidth()), 200, vw - 20);
    const int btnW = Clamp(coopui::PanelBottomBtnW(innerW0), rowH, innerW0 / 2 - 8);
    const int H0 = coopbug::WinRowsH(rowH, pad) + frameH;   /* the opening size: W0 x H0, the smallest the grip makes it */
    int W = W0, H = H0;
    coopbug::WinOpenSize(g_keptW, g_keptH, W0, H0, vw, vh, &W, &H);   /* the size the grip last gave it, held to this screen */
    raw->setCoord(MyGUI::IntCoord((vw - W) / 2, (vh - H) / 2, W, H));
    win->setMinSize(W0, H0);
    win->setMaxSize(vw, vh);
    g_minW = W0; g_minH = H0; g_rowH = rowH; g_pad = pad; g_btnW = btnW;
    g_gripSeen = ::InterlockedCompareExchange(&g_gripSerial, 0, 0); g_gripActive = 0;   /* a press on an earlier window is not this one's */
    coopbug::WinPlaces p;
    coopbug::WinPlace(cl->getWidth(), cl->getHeight(), rowH, pad, btnW, &p);
    MyGUI::Widget* label  = Mk(cl, "TextBox", "Kenshi_TextboxPaintedText", p.label.l, p.label.t, p.label.w, p.label.h, kLabel);
    MyGUI::Widget* text   = Mk(cl, "EditBox", "Kenshi_WordWrap", p.text.l, p.text.t, p.text.w, p.text.h, kText);
    MyGUI::Widget* count  = Mk(cl, "TextBox", "Kenshi_TextboxStandardText", p.counter.l, p.counter.t, p.counter.w, p.counter.h, kCounter);
    MyGUI::Widget* status = Mk(cl, "TextBox", "Kenshi_TextboxStandardText", p.status.l, p.status.t, p.status.w, p.status.h, kStatus);
    MyGUI::Widget* cancel = Mk(cl, "Button", "Kenshi_Button1", p.cancel.l, p.cancel.t, p.cancel.w, p.cancel.h, kCancelBtn);
    MyGUI::Widget* send   = Mk(cl, "Button", "Kenshi_Button1", p.send.l, p.send.t, p.send.w, p.send.h, kSendBtn);
    /* the size grip (owner 2150): Kenshi's window templates have no resize part, and its art has no grip image, so it is the
       plain square the trade window's grip is (tradewin.cpp): WhiteSkin (common_skins.xml) tinted the frame's colour */
    MyGUI::Widget* grip   = Mk(cl, "Widget", "WhiteSkin", p.grip.l, p.grip.t, p.grip.w, p.grip.h, kGrip);
    MyGUI::EditBox* e = As<MyGUI::EditBox>(text);
    MyGUI::Button* cb = As<MyGUI::Button>(cancel);
    MyGUI::Button* sb = As<MyGUI::Button>(send);
    if (As<MyGUI::TextBox>(label) == 0 || e == 0 || As<MyGUI::TextBox>(count) == 0
        || As<MyGUI::TextBox>(status) == 0 || cb == 0 || sb == 0 || grip == 0)
    { gui->destroyWidget(raw); return false; }
    grip->setColour(MyGUI::Colour(0.49f, 0.42f, 0.32f, 1.0f));
    grip->setAlpha(0.55f);
    grip->eventMouseButtonPressed += MyGUI::newDelegate(OnGripPress);
    grip->eventMouseDrag += MyGUI::newDelegate(OnGripDrag);
    grip->eventMouseButtonReleased += MyGUI::newDelegate(OnGripRelease);
    {   /* Kenshi's painted caption text in its own colour, as the panel's PORT and PLAYER NAME labels */
        MyGUI::TextBox* lt = As<MyGUI::TextBox>(label);
        lt->setCaption(MyGUI::UString(coopbug::kLabelText));
        lt->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter);
    }
    StyleText(count, "", MyGUI::Align::Right | MyGUI::Align::VCenter, Lit());
    StyleText(status, "", MyGUI::Align::Center, Lit());
    /* Kenshi_WordWrap is the skin of the DIALOGUE tab's text box (kenshi_templates.xml): Kenshi's input-box frame, a typing area
       stretched over the whole box from 10 px in at its top-left (so typed text starts top-left and runs down), and Kenshi's
       vertical scroll bar down the right edge. The skin is made for text to read, not type (Static: no typing, no selecting, no
       text-beam pointer); here the box takes typing, shows the beam over the typing area as Kenshi_EditBox does, and shows the
       scroll bar once the text is longer than the box. MyGUI moves the view to the typing caret as the player types. */
    e->setEditStatic(false);
    e->setEditReadOnly(false);
    if (e->getClientWidget() != 0) e->getClientWidget()->setPointer("beam");
    e->setEditMultiLine(true);        /* Enter is a new line; it never sends */
    e->setEditWordWrap(true);
    e->setVisibleVScroll(true);
    e->setMaxTextLength(coopbug::kDescMaxChars);
    e->setTextAlign(MyGUI::Align::Left | MyGUI::Align::Top);
    e->setCaption(MyGUI::UString(g_caption.c_str()));
    e->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    cb->setCaption(MyGUI::UString(coopbug::kCancelCaption));
    sb->setCaption(MyGUI::UString(coopbug::kSendCaption));
    cb->eventMouseButtonClick += MyGUI::newDelegate(OnCancel);
    sb->eventMouseButtonClick += MyGUI::newDelegate(OnSend);
    cb->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    sb->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) { im->addWidgetModal(raw); im->setKeyFocusWidget(text); }
    g_shownLen = (size_t)-1; g_shownStatus = "-"; g_shownBusy = -1; g_shownSendOk = -1;
    g_winWired = 1;   /* the last step: a window found without it is rebuilt */
    const MyGUI::IntCoord c = raw->getAbsoluteCoord();
    DebugLog("[UI] rect bugreport x=" + NumI(c.left) + " y=" + NumI(c.top) + " w=" + NumI(c.width) + " h=" + NumI(c.height));
    return true;
}

/* A message box (mock-up sections 5 and 6): Kenshi_MessageBox.layout's look as the mod's other boxes build it - Kenshi_WindowC
   (a title bar, no X), the sentence centred in the message box's colour, Kenshi_Button2 buttons lit by hand, one OK bottom-right
   or the back button left and the action right. Centred on the screen, over the report window. */
typedef void (*ClickFn)(MyGUI::Widget*);
bool BuildBox(MyGUI::Gui* gui, const char* boxName, const char* title, const std::string& text, const char* textName,
              const char* b0Name, const char* b0Caption, ClickFn b0Click, const char* b1Name, const char* b1Caption, ClickFn b1Click)
{
    int vw = 0, vh = 0;
    ViewSize(&vw, &vh);
    const int w = Clamp(vw * 30 / 100, 440, vw - 20);
    const int h = Clamp(coopui::NoticeBoxH(text, w), 150, vh - 20);
    MyGUI::Widget* raw = MkRoot(gui, "Kenshi_WindowC", MyGUI::IntCoord((vw - w) / 2, (vh - h) / 2, w, h), boxName);
    MyGUI::Window* win = As<MyGUI::Window>(raw);
    MyGUI::Widget* cl = win != 0 ? win->getClientWidget() : 0;
    if (cl == 0) { if (raw != 0) gui->destroyWidget(raw); return false; }
    win->setMovable(false);
    win->setCaption(MyGUI::UString(title));
    win->setNeedKeyFocus(true);
    win->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    const int W = cl->getWidth(), H = cl->getHeight();
    const coopui::NoticeLayout lay = coopui::NoticeLayoutIn(H);
    const int btnW = Clamp(W / 4, 120, W / 2 - 12);
    MyGUI::EditBox* e = As<MyGUI::EditBox>(Mk(cl, "EditBox", "Kenshi_WordWrapEmpty", 8, lay.textY, W - 16, lay.textH, textName));
    MyGUI::Button* b0 = As<MyGUI::Button>(Mk(cl, "Button", "Kenshi_Button2", b1Name != 0 ? 8 : W - btnW - 8, lay.btnY, btnW, lay.btnH, b0Name));
    MyGUI::Button* b1 = b1Name != 0 ? As<MyGUI::Button>(Mk(cl, "Button", "Kenshi_Button2", W - btnW - 8, lay.btnY, btnW, lay.btnH, b1Name)) : 0;
    if (e == 0 || b0 == 0 || (b1Name != 0 && b1 == 0)) { gui->destroyWidget(raw); return false; }
    e->setEditStatic(true); e->setEditReadOnly(true); e->setEditMultiLine(true); e->setEditWordWrap(true);
    e->setTextAlign(MyGUI::Align::Center);
    e->setTextColour(Lit());
    e->setCaption(MyGUI::UString(text.c_str()));
    b0->setCaption(MyGUI::UString(b0Caption));
    b0->setTextColour(Lit());   /* Kenshi_Button2's own caption colour is dim - lit by hand, as ui.cpp's boxes */
    b0->eventMouseButtonClick += MyGUI::newDelegate(b0Click);
    b0->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    if (b1 != 0)
    {
        b1->setCaption(MyGUI::UString(b1Caption));
        b1->setTextColour(Lit());
        if (b1Click != 0) b1->eventMouseButtonClick += MyGUI::newDelegate(b1Click);
        b1->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    }
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) { im->addWidgetModal(raw); im->setKeyFocusWidget(raw); }
    const MyGUI::IntCoord c = raw->getAbsoluteCoord();
    DebugLog(std::string("[UI] rect ") + boxName + " x=" + NumI(c.left) + " y=" + NumI(c.top) + " w=" + NumI(c.width) + " h=" + NumI(c.height));
    return true;
}

/* The status line between the buttons: one line when it fits the space, else the same words on two lines, broken at the space
   nearest the middle (two lines of the standard face fit the buttons' height). */
void SetCaptionFitted(MyGUI::TextBox* t, const std::string& line)
{
    t->setCaption(MyGUI::UString(line.c_str()));
    if (t->getTextSize().width <= t->getWidth()) return;
    const size_t mid = line.size() / 2;
    size_t best = std::string::npos;
    for (size_t k = 0; k < line.size(); ++k)
    {
        if (line[k] != ' ') continue;
        const size_t dk = k > mid ? k - mid : mid - k;
        const size_t db = best == std::string::npos ? (size_t)-1 : (best > mid ? best - mid : mid - best);
        if (dk < db) best = k;
    }
    if (best == std::string::npos) return;
    t->setCaption(MyGUI::UString((line.substr(0, best) + "\n" + line.substr(best + 1)).c_str()));
}

/* The window's live parts follow the state and the box's text: the counter, the hint in the box, the hint / status line, which
   controls are greyed. Read from the box itself every frame; written only when something changed. */
void SyncWindow(MyGUI::Gui* gui)
{
    MyGUI::EditBox* e = As<MyGUI::EditBox>(Find(gui, kText));
    if (e == 0) return;
    const int busy = (g_st == kStBusy) ? 1 : 0;
    const size_t len = e->getTextLength();
    if (!busy && g_st == kStEdit)
    {
        const char* p = e->getCaption().asUTF8_c_str();
        g_caption = p != 0 ? p : "";
    }
    const int sendOk = (!busy && coopbug::DescriptionSendable(coopbug::CaptionToPlain(g_caption))) ? 1 : 0;
    std::string status;
    if (busy)
    {
        int phase = kPhPreparing, pct = 0;
        { Lock l; if (g_sh.gen == g_gen) { phase = g_sh.phase; pct = g_sh.pct; } }
        status = phase == kPhPreparing ? std::string(coopbug::kPreparingLine) : coopbug::SendingLine(pct);
    }
    if (len != g_shownLen)
    {
        g_shownLen = len;
        MyGUI::TextBox* c = As<MyGUI::TextBox>(Find(gui, kCounter));
        if (c != 0) c->setCaption(MyGUI::UString(coopbug::CounterText((unsigned int)len).c_str()));
    }
    if (status != g_shownStatus)
    {
        g_shownStatus = status;
        MyGUI::TextBox* s = As<MyGUI::TextBox>(Find(gui, kStatus));
        if (s != 0) SetCaptionFitted(s, status);
    }
    if (busy != g_shownBusy)
    {
        g_shownBusy = busy;
        e->setEditReadOnly(busy != 0);
        e->setEnabled(busy == 0);   /* greyed while sending; only CANCEL works */
        e->setAlpha(busy ? 0.6f : 1.0f);
        MyGUI::Widget* l = Find(gui, kLabel);
        if (l != 0) l->setAlpha(busy ? 0.5f : 1.0f);
    }
    if (sendOk != g_shownSendOk)
    {
        g_shownSendOk = sendOk;
        MyGUI::Widget* s = Find(gui, kSendBtn);
        if (s != 0) s->setEnabled(sendOk != 0);
    }
}

/* MyGUI's key focus is kept on what is on top - the box's window, or the typed box - so ESC is heard and typing goes there. */
void KeepFocus(MyGUI::Gui* gui)
{
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im == 0) return;
    const char* topName = g_st == kStSent ? kSentBox : (g_st == kStFailed ? kFailBox : kWin);
    MyGUI::Widget* top = Find(gui, topName);
    if (top == 0) return;
    MyGUI::Widget* f = im->getKeyFocusWidget();
    for (int d = 0; f != 0 && d < 40; ++d, f = f->getParent()) if (f == top) return;
    MyGUI::Widget* want = (g_st == kStEdit) ? Find(gui, kText) : top;
    im->setKeyFocusWidget(want != 0 ? want : top);
}

/* THE NOTE'S OWN FONTS (owner 437): the game's Exo 2 and Sentencia files at sizes Kenshi's font list does not carry - the lines
   at 52 (about 22 px a line, twice the note's first 11 px; 40 measured 17 px, 60 measured 26) and the heading at 56 (Kenshi pairs its Sentencia headings with Exo 2
   text at 1.0 to 1.17 times the size). Made once, through MyGUI's own resource loader, from the definition kenshi_fonts.xml
   gives its fonts; a font of that name already made is reused. A font that cannot be made gives way to the game's largest of
   the same face. */
const char* const kNoteBodyFont = "SharedWastelands_NoteBody";
const char* const kNoteHeadFont = "SharedWastelands_NoteHead";
const int kNoteBodySize = 52;
const int kNoteHeadSize = 56;
int g_noteFontsDone = 0;
std::string g_noteBodyUse = "Kenshi_FloaterFont_Large";
std::string g_noteHeadUse = "Kenshi_PaintedTextFont_Large";

std::string NoteFontXml(const char* name, const char* source, int size)
{
    return std::string("<Resource type=\"ResourceTrueTypeFont\" name=\"") + name + "\">"
           "<Property key=\"Source\" value=\"" + source + "\"/>"
           "<Property key=\"Size\" value=\"" + NumI(size) + "\"/>"
           "<Property key=\"Hinting\" value=\"use_native\"/>"
           "<Property key=\"Resolution\" value=\"50\"/>"
           "<Property key=\"Antialias\" value=\"false\"/>"
           "<Property key=\"TabWidth\" value=\"4\"/>"
           "<Property key=\"OffsetHeight\" value=\"0\"/>"
           "<Property key=\"SubstituteCode\" value=\"0\"/>"
           "<Property key=\"Distance\" value=\"2\"/>"
           "<Codes><Code range=\"32 126\"/><Code range=\"8127 8217\"/></Codes>"
           "</Resource>";
}

/* true when the resource of that name is a font with its glyph texture drawn (its face file was found and read) */
bool NoteFontUsable(MyGUI::ResourceManager* rm, const char* name)
{
    if (rm == 0 || !rm->isExist(name)) return false;
    MyGUI::IResource* r = rm->getByName(name, false);
    MyGUI::IFont* f = r != 0 ? r->castType<MyGUI::IFont>(false) : 0;
    return f != 0 && f->getTextureFont() != 0 && f->getDefaultHeight() > 0;
}

/* The two fonts are parsed from XML text by MyGUI's own reader (xml::Document::open on a string stream - the plugin and the
   game's MyGUI both use the VS2010 runtime, msvcp100/msvcr100) and handed to ResourceManager::loadFromXmlNode, as the game's
   font file is. */
void NoteFontsMake()
{
    if (g_noteFontsDone) return;
    g_noteFontsDone = 1;
    MyGUI::ResourceManager* rm = MyGUI::ResourceManager::getInstancePtr();
    if (rm != 0 && (!rm->isExist(kNoteBodyFont) || !rm->isExist(kNoteHeadFont)))
    {
        std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<MyGUI type=\"Resource\" version=\"1.1\">";
        if (!rm->isExist(kNoteBodyFont)) xml += NoteFontXml(kNoteBodyFont, "Exo2-SemiBold.ttf", kNoteBodySize);
        if (!rm->isExist(kNoteHeadFont)) xml += NoteFontXml(kNoteHeadFont, "Sentencia_1.ttf", kNoteHeadSize);
        xml += "</MyGUI>";
        try
        {
            std::istringstream in(xml);
            MyGUI::xml::Document doc;
            if (doc.open(in) && doc.getRoot() != 0) rm->loadFromXmlNode(doc.getRoot(), "", MyGUI::Version(1, 1, 0));
        }
        catch (...) {}
    }
    const bool bodyOk = NoteFontUsable(rm, kNoteBodyFont);
    const bool headOk = NoteFontUsable(rm, kNoteHeadFont);
    if (bodyOk) g_noteBodyUse = kNoteBodyFont;
    if (headOk) g_noteHeadUse = kNoteHeadFont;
    DebugLog(std::string("[UI] note fonts: body '") + g_noteBodyUse + "' " + (bodyOk ? "ok" : "fallback")
             + " head '" + g_noteHeadUse + "' " + (headOk ? "ok" : "fallback"));
}

/* The note's heading and lines in these fonts, measured at full size: the panel's size and the two boxes' rows. */
void NoteFonts(MyGUI::TextBox* ht, MyGUI::TextBox* bt, const std::string& headFont, const std::string& bodyFont, int pw, int ph,
               int pad, MyGUI::IntSize* hs, MyGUI::IntSize* bs, int* w, int* h)
{
    ht->setFontName(headFont);
    bt->setFontName(bodyFont);
    ht->setSize(pw, ph);
    bt->setSize(pw, ph);
    *hs = ht->getTextSize();
    *bs = bt->getTextSize();
    *w = (hs->width > bs->width ? hs->width : bs->width) + 2 * pad;
    *h = pad + hs->height + pad / 2 + bs->height + pad;
}

/* THE TITLE SCREEN'S NOTE (owner 425): a painted heading and four plain lines saying the mod is experimental and where bugs are
   reported. Children of the title art, built and taken down with the title button. Placed by swtitle::PlaceTitleNote: on the
   mod's own art (titleart.cpp, T-513) in the open band under its painted title and above its figures, beside the menu column;
   on the game's art, the right side a little below the middle. Never over the menu column or the REPORT A BUG button (`btn`):
   when the note does not fit in the mod's fonts it is made again in the game's (Kenshi_PaintedTextFont_Large heading,
   Kenshi_FloaterFont_Large lines), and when it does not fit in those either there is no note. */
void TitleNoteBuild(MyGUI::Widget* art, int pw, int ph, int margin, const MyGUI::IntCoord& btn)
{
    NoteFontsMake();
    MyGUI::Widget* panel = Mk(art, "Widget", "Kenshi_FloatingPanelSkin", 0, 0, 10, 10, kTitleNoteP);
    if (panel == 0) return;
    panel->setNeedMouseFocus(false);
    MyGUI::Widget* head = Mk(panel, "TextBox", "Kenshi_TextboxStandardText_Large", 0, 0, 10, 10, kTitleNoteH);
    MyGUI::Widget* body = Mk(panel, "TextBox", "Kenshi_TextboxStandardText_Large", 0, 0, 10, 10, kTitleNoteB);
    MyGUI::TextBox* ht = As<MyGUI::TextBox>(head);
    MyGUI::TextBox* bt = As<MyGUI::TextBox>(body);
    if (ht == 0 || bt == 0) return;
    ht->setCaption(MyGUI::UString(coopbug::kTitleNoteHead));
    bt->setCaption(MyGUI::UString(coopbug::kTitleNoteBody));
    ht->setTextAlign(MyGUI::Align::Left | MyGUI::Align::Top);
    bt->setTextAlign(MyGUI::Align::Left | MyGUI::Align::Top);
    ht->setTextColour(MyGUI::Colour(1.0f, 1.0f, 1.0f, 1.0f));
    bt->setTextColour(Lit());
    ht->setTextShadow(true);
    bt->setTextShadow(true);
    ht->setTextShadowColour(MyGUI::Colour(0.0f, 0.0f, 0.0f, 1.0f));
    bt->setTextShadowColour(MyGUI::Colour(0.0f, 0.0f, 0.0f, 1.0f));
    head->setNeedMouseFocus(false);
    body->setNeedMouseFocus(false);
    const int pad = Clamp(ph * 15 / 1000, 10, 24);
    MyGUI::Widget* ver = UiFindLayoutSuffix(art, "VersionText");
    const int verTop = ver != 0 ? ver->getAbsoluteTop() - art->getAbsoluteTop() : ph * 9778 / 10000;
    /* the menu column's right edge: the layout's ExitButton (every column button shares its left and width) */
    MyGUI::Widget* exitBtn = UiFindLayoutSuffix(art, "ExitButton");
    const int colRight = exitBtn != 0 ? exitBtn->getRight() : (int)((long long)pw * 416667 / 1000000);
    int bandTop = 0, bandBottom = 0;
    const int modArt = TitleArtNoteBand(art, &bandTop, &bandBottom);
    const swtitle::Rect br = { btn.left, btn.top, btn.width, btn.height };
    MyGUI::IntSize hs, bs;
    int w = 0, h = 0;
    /* Sentencia heading, Exo 2 lines (the mod's fonts, or the game's when they could not be made) */
    NoteFonts(ht, bt, g_noteHeadUse, g_noteBodyUse, pw, ph, pad, &hs, &bs, &w, &h);
    swtitle::NoteFit f = swtitle::PlaceTitleNote(modArt, pw, ph, w, h, margin, colRight, br, bandTop, bandBottom, verTop);
    const char* fonts = "the note's fonts";
    if (!f.ok)
    {
        NoteFonts(ht, bt, "Kenshi_PaintedTextFont_Large", "Kenshi_FloaterFont_Large", pw, ph, pad, &hs, &bs, &w, &h);
        f = swtitle::PlaceTitleNote(modArt, pw, ph, w, h, margin, colRight, br, bandTop, bandBottom, verTop);
        fonts = "the game's smaller fonts";
    }
    const std::string where = (modArt ? "the mod's art, band " + NumI(bandTop) + "-" + NumI(bandBottom) : std::string("the game's art"))
                              + ", column right " + NumI(colRight) + ", version text top " + NumI(verTop) + ", art " + NumI(pw) + "x" + NumI(ph);
    if (!f.ok)
    {
        MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
        if (gui != 0) gui->destroyWidget(panel);
        DebugLog("[UI] title note not shown: no place clear of the menu column and REPORT A BUG even in the game's smaller fonts ("
                 + NumI(w) + "x" + NumI(h) + " on " + where + ")");
        return;
    }
    panel->setCoord(MyGUI::IntCoord(f.x, f.y, w, h));
    head->setCoord(MyGUI::IntCoord(pad, pad, w - 2 * pad, hs.height));
    body->setCoord(MyGUI::IntCoord(pad, pad + hs.height + pad / 2, w - 2 * pad, bs.height));
    DebugLog("[UI] title note at x=" + NumI(f.x) + " y=" + NumI(f.y) + " w=" + NumI(w) + " h=" + NumI(h)
             + " (heading " + NumI(hs.width) + "x" + NumI(hs.height) + ", lines " + NumI(bs.width) + "x" + NumI(bs.height)
             + ", in " + fonts + ", on " + where + ")");
}

/* THE TITLE SCREEN'S VERSION LINE (owner 629): "Shared Wastelands <version>" in the bottom-right corner, directly above the game's own
   version text, in its font, the two lines ending at the same right edge; not clickable. T-1091 (owner 1153 a): bright white with a dark
   shadow, no backing, so it reads over the title art (the game's own faint version colour was hard to read). Without the game's version text:
   the bottom-right corner, `margin` from both edges, in the game's standard text. A child of the title art, built and taken down with
   the title button. */
void TitleVersionBuild(MyGUI::Widget* art, int pw, int ph, int margin)
{
    MyGUI::TextBox* t = As<MyGUI::TextBox>(Mk(art, "TextBox", "Kenshi_TextboxStandardText", 0, 0, 10, 10, kTitleVer));
    if (t == 0) return;
    t->setNeedMouseFocus(false);
    t->setCaption(MyGUI::UString(std::string("Shared Wastelands ") + modversion::kName));
    t->setTextAlign(MyGUI::Align::Right | MyGUI::Align::Bottom);
    MyGUI::Widget* verW = UiFindLayoutSuffix(art, "VersionText");
    MyGUI::TextBox* ver = verW != 0 ? As<MyGUI::TextBox>(verW) : 0;
    if (ver != 0)
    {
        t->setFontName(ver->getFontName());
    }
    t->setTextColour(MyGUI::Colour(1.0f, 1.0f, 1.0f, 1.0f));
    t->setTextShadow(true);
    t->setTextShadowColour(MyGUI::Colour(0.0f, 0.0f, 0.0f, 1.0f));
    t->setSize(pw, ph);
    const MyGUI::IntSize ts = t->getTextSize();
    const int w = ts.width + 4, h = ts.height + 2;
    int right = pw - margin, bottom = ph - margin;
    if (ver != 0)
    {
        /* the right end of the game's version text, wherever its box aligns it */
        const int vl = ver->getAbsoluteLeft() - art->getAbsoluteLeft(), vt = ver->getAbsoluteTop() - art->getAbsoluteTop();
        const int vw = ver->getWidth(), tw = ver->getTextSize().width;
        const MyGUI::Align va = ver->getTextAlign();
        right = va.isRight() ? vl + vw : (va.isHCenter() ? vl + (vw + tw) / 2 : vl + tw);
        if (right > pw - 2) right = pw - 2;
        bottom = vt + (ver->getHeight() - ver->getTextSize().height) / 2;
    }
    if (right - w < 0) right = w;
    if (bottom - h < 0) bottom = h;
    t->setCoord(right - w, bottom - h, w, h);
    DebugLog("[UI] title version line \"Shared Wastelands " + std::string(modversion::kName) + "\" at x=" + NumI(right - w) + " y=" + NumI(bottom - h)
             + " w=" + NumI(w) + " h=" + NumI(h) + (ver != 0 ? " above the game's version text" : " in the corner (no game version text found)"));
}

/* The note is hidden while Kenshi's CREDITS panel (the main menu layout's CreditsPanel, a child of the title art) or any window of the
   mod is up on the title screen, and shown again when the last of them closes. Asked every title frame, from the windows themselves. */
void NoteSync(MyGUI::Gui* gui, MyGUI::Widget* art)
{
    MyGUI::Widget* np = Find(gui, kTitleNoteP);
    if (np == 0 || art == 0) return;
    MyGUI::Widget* credits = UiFindLayoutSuffix(art, "CreditsPanel");
    const std::string why = swtitle::TitleNoteHideWhy(UiTitleWindowsUp() | (g_st != kStClosed ? (int)swtitle::kTwBugReport : 0),
                                                      (credits != 0 && credits->getVisible()) ? 1 : 0);
    const bool want = why.empty();
    if (np->getVisible() == want) return;
    np->setVisible(want);
    DebugLog(want ? std::string("[UI] title note shown again: no window is open over the title screen") : "[UI] title note hidden: " + why);
}

/* THE TITLE SCREEN'S BUTTON (369): bottom-left, Kenshi's message-box button (Kenshi_Button2, its caption lit by hand), a child of
   the title art so it goes with the title screen. Looked for every frame by name; built (at most every 250 ms) when missing, and
   built again with the note when the title art's size is no longer the size they were placed for (a new window size). */
void TitleButtonTick(MyGUI::Gui* gui)
{
    MyGUI::Widget* b = Find(gui, kTitleBtn);
    int resized = 0;
    if (b != 0 && g_titleWired != 0)
    {
        MyGUI::Widget* art = b->getParent();
        if (art != 0 && (art->getWidth() != g_titleW || art->getHeight() != g_titleH))
        {
            DebugLog("[UI] title art " + NumI(g_titleW) + "x" + NumI(g_titleH) + " -> " + NumI(art->getWidth()) + "x" + NumI(art->getHeight())
                     + ": REPORT A BUG and the note are placed again");
            resized = 1;
        }
        else { NoteSync(gui, art); return; }
    }
    if (b != 0)
    {
        gui->destroyWidget(b); b = 0;
        MyGUI::Widget* np = Find(gui, kTitleNoteP); if (np != 0) gui->destroyWidget(np);
        MyGUI::Widget* vp = Find(gui, kTitleVer); if (vp != 0) gui->destroyWidget(vp);
    }
    g_titleWired = 0;
    const DWORD now = ::GetTickCount();
    if (!resized && (DWORD)(now - g_titleLookMs) < 250) return;
    g_titleLookMs = now;
    MyGUI::Widget* exitBtn = 0;
    MyGUI::EnumeratorWidgetPtr roots = gui->getEnumerator();
    while (exitBtn == 0 && roots.next()) exitBtn = UiFindLayoutSuffix(roots.current(), "ExitButton");
    MyGUI::Widget* art = exitBtn != 0 ? exitBtn->getParent() : 0;
    if (art == 0) return;
    const int pw = art->getWidth(), ph = art->getHeight();
    if (pw < 200 || ph < 200) return;
    /* Kenshi_MessageBox.layout's button is 0.0477 of the screen wide and 0.0335 tall; the margin matches the version text's
       distance from the bottom edge on the other side */
    const int h = Clamp(ph * 335 / 10000, 26, 60);
    int w = Clamp(pw * 477 / 10000, 130, pw / 3);
    const int margin = Clamp(ph * 185 / 10000, 8, 40);
    MyGUI::Button* btn = As<MyGUI::Button>(Mk(art, "Button", "Kenshi_Button2", margin, ph - h - margin, w, h, kTitleBtn));
    if (btn == 0) return;
    btn->setCaption(MyGUI::UString(coopbug::kButtonCaption));
    btn->setTextColour(Lit());
    const MyGUI::IntSize ts = btn->getTextSize();
    if (ts.width + 32 > w) { w = ts.width + 32; btn->setSize(w, h); }
    btn->eventMouseButtonClick += MyGUI::newDelegate(OnOpenTitle);
    g_titleWired = 1;
    g_titleW = pw;
    g_titleH = ph;
    TitleNoteBuild(art, pw, ph, margin, btn->getCoord());
    TitleVersionBuild(art, pw, ph, margin);
    NoteSync(gui, art);
    if (!g_titleLogged)
    {
        g_titleLogged = 1;
        DebugLog("[UI] REPORT A BUG on the title screen at x=" + NumI(margin) + " y=" + NumI(ph - h - margin) + " w=" + NumI(w) + " h=" + NumI(h)
                 + " (title art " + NumI(pw) + "x" + NumI(ph) + ")");
    }
}

/* What ESC means now: CANCEL in the window (it stops a send in progress), BACK on CAN'T SEND REPORT, OK on REPORT SENT. */
int EscAction()
{
    if (g_st == kStEdit || g_st == kStBusy) return kActCancel;
    if (g_st == kStFailed) return kActBack;
    if (g_st == kStSent) return kActOk;
    return kActNone;
}
void Apply(MyGUI::Gui* gui, int act, int atTitle)
{
    switch (act)
    {
        case kActOpenTitle:
        case kActOpenPause:
            if (g_st != kStClosed) return;
            g_st = kStEdit;
            g_fromPause = (act == kActOpenPause && !atTitle) ? 1 : 0;
            g_buildFails = 0;
            DebugLog(std::string("[BUG] the REPORT A BUG window opened from ") + (g_fromPause ? "the pause menu" : (atTitle ? "the title screen" : "a world")));
            return;
        case kActCancel:
            if (g_st == kStBusy) { CancelJob("CANCEL"); g_st = kStEdit; return; }
            if (g_st == kStEdit) { g_st = kStClosed; DebugLog("[BUG] the REPORT A BUG window closed (CANCEL); its text is kept"); }
            return;
        case kActSend:
        {
            if (g_st != kStEdit) return;
            MyGUI::EditBox* e = As<MyGUI::EditBox>(Find(gui, kText));
            if (e != 0) { const char* p = e->getCaption().asUTF8_c_str(); g_caption = p != 0 ? p : ""; }
            const std::string plain = coopbug::CaptionToPlain(g_caption);
            if (!coopbug::DescriptionSendable(plain)) return;   /* read again at the press: SEND is greyed then anyway (370) */
            StartJob(plain, 0);
            g_st = kStBusy;
            return;
        }
        case kActOk:
            if (g_st != kStSent) return;
            g_st = kStClosed;
            return;
        case kActBack:
            if (g_st != kStFailed) return;
            { Lock l; g_sh.body.clear(); g_sh.boundary.clear(); }
            g_st = kStEdit;
            return;
        case kActRetry:
            if (g_st != kStFailed) return;
            StartJob(coopbug::CaptionToPlain(g_caption), 1);
            g_st = kStBusy;
            return;
        default: return;
    }
}
/* A report's worker has finished: REPORT SENT, or CAN'T SEND REPORT with its reason. */
void PollJob()
{
    if (g_st != kStBusy || g_gen == 0) return;
    int done = 0, ok = 0, kind = 0, code = 0;
    { Lock l; if (g_sh.gen == g_gen && g_sh.phase == kPhDone) { done = 1; ok = g_sh.ok; kind = g_sh.failKind; code = g_sh.failCode; } }
    if (!done) return;
    g_gen = 0;
    if (ok) { g_st = kStSent; g_caption.clear(); { Lock l; g_sh.body.clear(); g_sh.boundary.clear(); } return; }   /* a sent report's text is not kept */
    g_failKind = kind; g_failCode = code;
    g_st = kStFailed;
}

/* THE SIZE GRIP'S DRAG (owner 2150), each frame the window is up: from the press, the window's size at the press plus the pointer's
   move, never under the opening size and never past the screen's right or bottom edge (coopbug::WinDragSize); every row placed
   again (LayoutWindow) and the size kept for the next opening. At the release the typing goes back to the box. */
void GripTick(MyGUI::Gui* gui)
{
    MyGUI::Widget* raw = Find(gui, kWin);
    if (raw == 0 || !g_winWired) return;
    const LONG serial = ::InterlockedCompareExchange(&g_gripSerial, 0, 0);
    if (serial != g_gripSeen) { g_gripSeen = serial; g_gripActive = 1; g_gripFromW = raw->getWidth(); g_gripFromH = raw->getHeight(); }
    if (!g_gripActive) return;
    int vw = 0, vh = 0;
    ViewSize(&vw, &vh);
    const int dx = (int)::InterlockedCompareExchange(&g_gripX, 0, 0) - (int)::InterlockedCompareExchange(&g_gripPressX, 0, 0);
    const int dy = (int)::InterlockedCompareExchange(&g_gripY, 0, 0) - (int)::InterlockedCompareExchange(&g_gripPressY, 0, 0);
    int w = 0, h = 0;
    coopbug::WinDragSize(g_gripFromW, g_gripFromH, dx, dy, g_minW, g_minH, vw - raw->getLeft(), vh - raw->getTop(), &w, &h);
    if (w != raw->getWidth() || h != raw->getHeight())
    {
        raw->setSize(w, h);
        LayoutWindow(gui);
        g_keptW = raw->getWidth(); g_keptH = raw->getHeight();
    }
    if (::InterlockedCompareExchange(&g_gripDown, 0, 0) != 0) return;
    g_gripActive = 0;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::Widget* text = Find(gui, kText);
    if (im != 0 && text != 0 && g_st == kStEdit) im->setKeyFocusWidget(text);
    const MyGUI::IntCoord c = raw->getAbsoluteCoord();
    DebugLog("[UI] rect bugreport (grip) x=" + NumI(c.left) + " y=" + NumI(c.top) + " w=" + NumI(c.width) + " h=" + NumI(c.height));
}

/* The widgets follow the state: the window for EDIT / BUSY / FAILED, CAN'T SEND REPORT over it for FAILED, REPORT SENT alone. */
void SyncWidgets(MyGUI::Gui* gui)
{
    const int wantWin = (g_st == kStEdit || g_st == kStBusy || g_st == kStFailed) ? 1 : 0;
    MyGUI::Widget* win = Find(gui, kWin);
    if (win != 0 && (!wantWin || !g_winWired)) { DropRoot(gui, kWin); win = 0; g_winWired = 0; }
    if (wantWin && win == 0 && g_st != kStFailed)
    {
        if (!BuildWindow(gui))
        {
            ++g_buildFails;
            ErrorLog("[UI] the REPORT A BUG window could not be built (try " + NumI(g_buildFails) + ")" + (g_buildFails >= 3 ? " - it is closed" : ""));
            if (g_buildFails >= 3) { if (g_st == kStBusy) CancelJob("the window could not be built"); g_st = kStClosed; }
        }
    }
    MyGUI::Widget* fail = Find(gui, kFailBox);
    if (fail != 0 && (g_st != kStFailed || !g_failWired)) { DropRoot(gui, kFailBox); fail = 0; g_failWired = 0; }
    if (g_st == kStFailed && fail == 0)
    {
        if (BuildBox(gui, kFailBox, coopbug::kFailTitle, coopbug::FailText(g_failKind, g_failCode), kFailText,
                     kFailBack, coopbug::kBackCaption, &OnBack, kFailRetry, coopbug::kTryAgainCaption, &OnRetry))
            g_failWired = 1;
        else { ErrorLog("[UI] the CAN'T SEND REPORT box could not be built - back to the window"); g_st = kStEdit; }
    }
    MyGUI::Widget* sent = Find(gui, kSentBox);
    if (sent != 0 && (g_st != kStSent || !g_sentWired)) { DropRoot(gui, kSentBox); sent = 0; g_sentWired = 0; }
    if (g_st == kStSent && sent == 0)
    {
        if (BuildBox(gui, kSentBox, coopbug::kSentTitle, coopbug::kSentText, kSentText, kSentOk, coopbug::kOkCaption, &OnOk, 0, 0, 0))
            g_sentWired = 1;
        else { ErrorLog("[UI] the REPORT SENT box could not be built"); g_st = kStClosed; }
    }
    if (g_st == kStEdit || g_st == kStBusy || g_st == kStFailed) { GripTick(gui); SyncWindow(gui); }
    if (g_st != kStClosed) KeepFocus(gui);
}

__declspec(noinline) void UiInner(int atTitle)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return;
    g_lastAtTitle = atTitle;   /* T-1457 */
    if (atTitle) TitleButtonTick(gui);
    int act = (int)::InterlockedExchange(&g_act, kActNone);
    int esc = (int)::InterlockedExchange(&g_esc, 0);
    /* In a world, over the pause menu: the engine's own ESC closes the menu (MyGUI hears the key first, then the engine's toggle
       runs); found closed while this feature is up, that ESC was meant for it, and the menu is opened again below. */
    int reopenMenu = 0;
    if (!atTitle && g_fromPause && g_st != kStClosed && UiPauseMenuVisible() == 0) { esc = 1; reopenMenu = 1; }
    if (esc != 0 && act == kActNone) act = EscAction();
    if (act != kActNone) Apply(gui, act, atTitle);
    PollJob();
    SyncWidgets(gui);
    if (reopenMenu)
    {
        const int r = UiPauseMenuReshow();
        if (r != 1) ErrorLog("[UI] the pause menu could not be opened again after ESC over REPORT A BUG (" + NumI(r) + ")");
    }
    if (g_st == kStClosed) g_fromPause = 0;
    ::InterlockedExchange(&g_uiUp, g_st != kStClosed ? 1 : 0);
}
volatile LONG g_lastCode = 0;
long long g_softStrikes = 0;
int Filter(unsigned long code) { ::InterlockedExchange(&g_lastCode, (LONG)code); return EXCEPTION_EXECUTE_HANDLER; }
int IsMemoryFault(unsigned long c) { return (c == 0xC0000005ul || c == 0xC0000006ul || c == 0xC00000FDul || c == 0x80000001ul || c == 0x80000002ul) ? 1 : 0; }
// The SEH frame. No local object with a destructor may appear here, and none does.
int UiGuarded(int atTitle)
{
    __try { UiInner(atTitle); }
    __except (Filter(GetExceptionCode())) { return 1; }
    return 0;
}
/* After the latch: whatever of this feature is on screen goes, so no modal window of ours can be left holding the game. */
__declspec(noinline) void TakeDownInner()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return;
    DropRoot(gui, kFailBox);
    DropRoot(gui, kSentBox);
    DropRoot(gui, kWin);
    MyGUI::Widget* t = Find(gui, kTitleBtn);
    if (t != 0) gui->destroyWidget(t);
    MyGUI::Widget* np = Find(gui, kTitleNoteP);
    if (np != 0) gui->destroyWidget(np);
    MyGUI::Widget* vp = Find(gui, kTitleVer);
    if (vp != 0) gui->destroyWidget(vp);
}
int TakeDownGuarded()
{
    __try { TakeDownInner(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
    return 0;
}

/* The pause menu's row (378 d). `panel` is the engine's MainMenuPopup; its widget is panel+8, the layout's MainMenuPopupPanel under
   it. REPORT A BUG is made once per menu, EXIT GAME's size, Kenshi_Button1 like its neighbours, lettered in Highlight(); where it and
   every other row stand is ui.cpp UiPauseMenuArrange's (pausemenu.h Place: its own row set apart by Kenshi's gap below EXIT GAME,
   RESUME one row and gap below it, the panel grown around its centre), called here once the button exists. A menu that already
   holds the button is left to the arranging the menu's show does on every open. */
__declspec(noinline) void PauseRowInner(void* panel)
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    MyGUI::Widget* root = *(MyGUI::Widget**)((char*)panel + 8);
    if (gui == 0 || root == 0) return;
    MyGUI::Widget* pp = UiFindLayoutSuffix(root, "MainMenuPopupPanel");
    MyGUI::Widget* mine = Find(gui, kPauseBtn);
    if (mine != 0 && mine->getParent() == pp && g_pauseWired) return;
    if (mine != 0) { gui->destroyWidget(mine); g_pauseWired = 0; }
    MyGUI::Widget* ex = pp != 0 ? UiFindLayoutSuffix(pp, "ExitGameButton") : 0;
    if (ex == 0)
    {
        if (!g_pauseLogged) { g_pauseLogged = 1; ErrorLog("[UI] REPORT A BUG was not added to the pause menu: EXIT GAME was not found under MainMenuPopupPanel"); }
        return;
    }
    const MyGUI::IntCoord e = ex->getCoord();
    MyGUI::Button* b = As<MyGUI::Button>(Mk(pp, "Button", "Kenshi_Button1", e.left, e.top, e.width, e.height, kPauseBtn));
    if (b == 0) return;
    b->setCaption(MyGUI::UString(coopbug::kButtonCaption));
    b->setTextColour(Highlight());
    b->eventMouseButtonClick += MyGUI::newDelegate(OnOpenPause);
    g_pauseWired = 1;
    const int r = UiPauseMenuArrange(panel);
    if (!g_pauseLogged)
    {
        g_pauseLogged = 1;
        DebugLog("[UI] REPORT A BUG added to the pause menu below EXIT GAME; the menu arranged (" + NumI(r) + ")");
    }
}
int PauseRowGuarded(void* panel)
{
    __try { PauseRowInner(panel); }
    __except (Filter(GetExceptionCode())) { return 1; }
    return 0;
}
void Latch(const char* where)
{
    const unsigned long code = (unsigned long)(LONG)g_lastCode;
    const int mem = IsMemoryFault(code);
    if (!mem) ++g_softStrikes;
    const int off = (mem || g_softStrikes >= 3) ? 1 : 0;
    char b[300];
    _snprintf(b, 299, "[UI] REPORT A BUG: a MyGUI call faulted in %s (code 0x%08lX, %s) - %s", where, code,
              mem ? "a memory fault" : "a C++ throw or other", off ? "the feature is OFF for the rest of this process" : "retried on the next frame");
    b[299] = 0;
    ErrorLog(b);
    if (!off) return;
    ::InterlockedExchange(&g_off, 1);
    ::InterlockedExchange(&g_uiUp, 0);
    if (g_st == kStBusy) CancelJob("the feature was turned off after a fault");
    g_st = kStClosed;
    TakeDownGuarded();
}

}   // namespace

void BugReportTick(int atTitle)
{
    if (::InterlockedCompareExchange(&g_off, 0, 0) != 0) return;
    CsInit();
    try { if (Runs(coopreport::kStepLiveTicks)) { CollectTick(); AnswerTick(); ThreadTick(); ThreadUploadPump(); } }   /* T-1457: not on a switched-off game */
    catch (...) { DebugLog("[BUG] a C++ exception in the nearby-log step; nothing more done this frame"); }
    try { if (Runs(coopreport::kStepLiveTicks)) ServerThreadTick(); }
    catch (...) { g_srvWaiting.clear(); DebugLog("[BUG] a C++ exception in the world server's log step; no waiting thread is sent"); }
    if (UiGuarded(atTitle) != 0) Latch(atTitle ? "the title screen" : "a world");
}

void BugReportPauseMenuShown(void* panel)
{
    if (panel == 0 || ::InterlockedCompareExchange(&g_off, 0, 0) != 0) return;
    if (PauseRowGuarded(panel) != 0) Latch("the pause menu");
}

int BugReportTakesEscape()
{
    if (::InterlockedCompareExchange(&g_off, 0, 0) != 0) return 0;
    if (::InterlockedCompareExchange(&g_uiUp, 0, 0) == 0) return 0;
    ::InterlockedExchange(&g_esc, 1);
    return 1;
}

void BugReportLiveIn(unsigned int innerType, unsigned int originSlot, const char* data, size_t len)
{
    CsInit();
    try
    {
        if (innerType == cooplive::kInnerLogAsk)
        {
            coopbug::LogAsk ask;
            if (!coopbug::LogAskDecode(data, len, &ask)) { DebugLog("[BUG] a malformed nearby log ask from slot " + Num(originSlot) + " (" + Num(len) + " bytes) - dropped"); return; }
            AnswerStart(ask, originSlot);
            return;
        }
        if (innerType == cooplive::kInnerLogReply)   /* T-1401 2b: an asked game's at-once answer */
        {
            unsigned int askId = 0, code = 0, detail = 0;
            if (!coopbug::LogReplyDecode(data, len, &askId, &code, &detail)) { DebugLog("[BUG] a malformed nearby log reply from slot " + Num(originSlot) + " (" + Num(len) + " bytes) - dropped"); return; }
            if (!g_col.active || askId != g_col.askId)
            { DebugLog("[BUG] slot " + Num(originSlot) + " replied '" + ReplyWords(code) + "' to ask " + Num(askId) + " after this game's wait for it was over - not counted"); return; }
            coopbug::NearbyReply& r = g_col.replies[originSlot];
            if (r.firstCode == 0) { r.firstCode = code; r.firstDetail = detail; }
            r.lastCode = code; r.lastDetail = detail;
            DebugLog("[BUG] slot " + Num(originSlot) + " replied to ask " + Num(askId) + " " + Num((unsigned int)(::GetTickCount() - g_col.askAt)) + " ms after it: '"
                     + ReplyWords(code) + "' (code " + Num(code) + ", detail " + Num(detail) + ")");
            return;
        }
        if (innerType == cooplive::kInnerLogThread)   /* T-1401 2c: the reporter's thread - this game's own logs go into it, log only */
        {
            coopbug::LogThread t;
            if (!coopbug::LogThreadDecode(data, len, &t)) { DebugLog("[BUG] a malformed report-thread message from slot " + Num(originSlot) + " (" + Num(len) + " bytes) - dropped"); return; }
            ThreadUploadStart(t, originSlot);
            return;
        }
        if (innerType == cooplive::kInnerLogPart)
        {
            coopbug::LogPart p;
            if (!coopbug::LogPartDecode(data, len, &p)) { DebugLog("[BUG] a malformed nearby log part from slot " + Num(originSlot) + " - dropped"); return; }
            if (!g_col.active || p.askId != g_col.askId) return;   /* an answer to an ask that is over */
            if (!g_col.joins[originSlot].Add(p)) DebugLog("[BUG] a nearby log part from slot " + Num(originSlot) + " disagrees with its first part - dropped");
        }
    }
    catch (...) { DebugLog("[BUG] a C++ exception reading a nearby log message; it is dropped"); }
}

int BugReportTestPack(const std::string& sid)
{
    CsInit();
    if (::InterlockedCompareExchange(&g_testBusy, 1, 0) != 0) return 0;
    Job* j = new Job;
    j->gen = 0;
    j->sendOnly = 0;
    j->desc = "(a TEST PACK made by the bugpack lever, not a player's report - nothing is sent)";
    FillJob(j);
    j->testPack = 1;
    j->testSid = sid;   /* T-1402 */
    {   /* T-1401 2b: the test pack asks the nearby games as a report does (their answers go into its zip; nothing is ever sent) */
        std::string note;
        int asked = 0;
        if (g_col.active && !g_col.test) note = "none asked (a player's own report was asking at the time)";
        else asked = AskNearby(0, 1, &note);
        Lock l;
        g_testNb.nearby.clear(); g_testNb.note = note; g_testNb.done = asked ? 0 : 1;
    }
    coop::ReportEverythingForReport(); coop::ReportFarm();   /* as a report does (T-1401): every REPORT counter set and the farm totals go into the log it packs */
    const uintptr_t t = _beginthreadex(NULL, 0, &TestPackMain, j, 0, NULL);
    if (t == 0)
    {
        delete j;
        ::InterlockedExchange(&g_testBusy, 0);
        ErrorLog("[BUGREPORT] TEST PACK: the worker thread could not start");
        return 0;
    }
    ::CloseHandle((HANDLE)t);
    DebugLog("[BUGREPORT] TEST PACK started from " + WhereNow() + " - packed as SEND packs a report; nothing will be sent");
    return 1;
}

}   // namespace coop

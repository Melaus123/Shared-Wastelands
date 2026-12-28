#include "command_channel.h"
#include "hostrun.h"   /* this game's stand-stills, and the TEST-ONLY gamestall lever */
#include "perf.h"   /* owner 2041: the frame-cost meter - one lap after each part of the tick */
#include "../common/tradecharge.h"   /* T-164 B4-1: buytest keeper cats=<n> */
#include "../common/keeperaim.h"   /* T-608 T1389: buytest keeper's word forms (KeeperForm) */
#include "../common/names.h"   /* the on-disk names (mod folder, files, window texts) */
#include "config.h"   /* E38 / decision 43: the file is a default - `host`, `join` and `store server` override it */
#include <vector>
#include <cstdlib>
#include <cstdio>   /* T-1027: saveatload.arm */

#include "coop_log.h"
#include "game/SaveManager.h"
#include "game/Character.h"
#include <ogre/OgreVector3.h>
#include "ai_spike.h"
#include "net/session.h"
#include "spawn.h"
#include "replicate.h"
#include "combat.h"
#include "effect.h"   /* T-327: EffectTick, ReportEffect, eatbite */
#include "fontguard.h"   /* T-730: ReportFontGuard */
#include "medical.h"
#include "stats.h"   /* S1: StatsTick */
#include "resurrect.h"   /* T-556: ResurrectTick and the TEST-ONLY `resurrect` lever */
#include "fallentab.h"   /* T-556: ReportFallenTab */
#include "store.h"
#include "money.h"   /* T-478: the TEST-ONLY `money` lever */
#include "policy.h"   /* T-942: PolicyKitTick */
#include "ownstore.h"   /* mmo1: ownsave verb, [OWNSAVE] report */
#include "playerfaction.h"
#include "tags.h"   /* tags1: `tags on|off|lift <n>` */
#include "relations.h"
#include "playerstab.h"   /* T-545: the TEST-ONLY playerstab lever, [PLAYERS] REPORT */
#include "chat.h"   /* the TEST-ONLY chat lever */
#include "bugreport.h"   /* the TEST-ONLY bugpack lever */
#include "crashwatch.h"   /* T-1374: the TEST-ONLY crashtest lever */
#include "admin.h"   /* the TEST-ONLY admintest lever */
#include "peace.h"
#include "towngen.h"
#include "../common/recruitmult.h"   /* recruit3: the recruitmult values */
#include "zones.h"      // M-A
#include "handoff.h"    // M-D
#include "hire.h"       /* recruit1: hiretest, ReportHire */
#include "kapi.h"       /* per-race rules: ReportKapi */
#include "worldgen.h"
#include "worldstate.h"
#include "townver.h"   /* TownVerTick */
#include "camp.h"      /* T-929: CampTick */
#include "items.h"
#include "../common/givewire.h"   /* T-1463 TEST-ONLY: givetest offer names (OfferNamesToUids) */
namespace coop { std::string RangedTestLever(const std::string& args); }
namespace coop { std::string StoreBoundIdOf(void* platoon); }   /* T-1557 TEST-ONLY platoonnudge name: store.cpp - the id the store keys a squad by. MAIN THREAD */
#include "../common/npchold.h"   /* T-1552 TEST-ONLY platoonnudge hold: the hold's task number and rules */
namespace coop { std::string NpcHoldArm(unsigned uid, const std::string& name, float x, float y, float z); std::string NpcHoldOff(); }   /* T-1552 TEST-ONLY platoonnudge hold: store.cpp. MAIN THREAD */
namespace coop { std::string SaveFaultTestCommand(const std::string& arg); }   /* T-1573 item 5: store.cpp - the TEST-ONLY savefaulttest lever (DEV build) */
namespace coop { std::string PowerDumpCommand(const std::string& tag); }   /* build.cpp - the TEST-ONLY powerdump command */
namespace coop { std::string OwnFilesSlowCommand(long ms, long secs); }   /* ownstore.cpp - the TEST-ONLY setwriteslow lever */
#ifdef SW_DEV_BUILD
namespace coop { std::string PerfSlowFramesCommand(long ms, long secs); }   /* perf.cpp - the TEST-ONLY slowframes lever */
#endif
namespace coop { std::string SetLayHoldCommand(long secs); }   /* store.cpp - the TEST-ONLY setlayhold lever */
namespace coop { std::string KeepTakeHoldCommand(const std::string& squadSid, long secs); }   /* store.cpp - the TEST-ONLY keeptakehold lever */
namespace coop { std::string StateDumpCommand(const std::string& tag); }   /* T-1429 step 2: items.cpp - the TEST-ONLY statedump lever */   /* P104: combat.cpp */
namespace coop { std::string GroundLineLever(const std::string& args); std::string GroundFindLever(const std::string& args); }   /* T-310: combat.cpp */
namespace coop { bool GroundFindLastPick(bool target, float* x, float* z, long long* id); }   /* T-310: combat.cpp, playerteleport groundpick */
namespace coop { int CameraReadPod(float* q, float* zoom); int CameraTurnPod(const float* q, float zoom); }   /* T-890 TEST-ONLY lever camturn: handoff.cpp (the engine's camera setter after focusCamera; read back through Ogre). MAIN THREAD */
#include "../common/camturn.h"   /* T-890: camturn's arguments and the rig's yaw / pitch as a quaternion */
#include "../common/spawnage.h"   /* the spawncontainer word (SpawnContainerWord) */
#include "../common/statepace.h"   /* the clock steps of the periodic health update, the watches, the skills and the crimes */
namespace coop { int FocusCameraPod(float x, float y, float z); int GroundTerrainHeightAt(float x, float z, float* out); }   /* TEST-ONLY lever camlook: handoff.cpp (PlayerInterface::focusCamera, row FocusCameraOn) / combat.cpp (1 height, 0 no terrain, -1 no row or a fault). MAIN THREAD */
#include "speech.h"   /* ReportCrimeTest */
#include "../common/saywire.h"   /* the name levers' argument shapes (koself name, talkcarriers ev/act) */
#include "../common/levermade.h"   /* lever1 TEST-ONLY: `spawn .. as <label>` - the label's shape */
#include "build.h"    /* build1-a: buildtest, buildlist, ReportBuild, BuildTick */
#include "settings.h"   /* settings1 S1: SettingsTick, settingsdump */
#include "crime.h"    /* crime3: CrimeTick, ReportCrime */
#include "doors.h"
#include "team.h"   /* T-546 step 3: the TEST-ONLY `team` lever */
#include "worldsync.h"
#include "soak.h"
#include "appearance.h"
#include "dlglock.h"   /* T-1429 s14: the TEST-ONLY dlglocktest lever (DEV build) */
#include "../common/leverpick.h"   /* T-1557: the TEST-ONLY `kill uid:<n>` form */
#include "clothing.h"
#include "ui.h"   /* uishot: the TEST-ONLY uipreview verb */
#include "net/steam_friends.h"   /* the TEST-ONLY steamfriends and steamjoin levers */
#include "../common/uidrive.h"   /* pp1: the TEST-ONLY UI driver verbs (uiclick / uipick / uitype / uistate) */
#include "../common/panelcap.h"   /* T-1501 part 2: the TEST-ONLY panelshow lever's faction line and closing line */
namespace coop { int ItemsTradeCursorBusy(); int ItemsTradeCloseInventory(void* character); int ItemsPanelShowInventory(void* character, unsigned char* hand, void** window, int* at50); int ItemsPanelCloseHand(const unsigned char* hand); }   /* items.cpp (tradewin.h): the TEST-ONLY panelshow lever's window open / close. MAIN THREAD */
#include "../common/cmdforlog.h"   /* T-247: a command line as the log shows it (CmdForLog) */
#include "../common/reportroad.h"   /* T-1457: the TEST-ONLY reader of a switched-off test build - the lines it takes */
#include "addresses.h"   /* T-1457: AddrTestLoadRowsOk */

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include "navlist.h"  /* NavTestStitchRace - the TEST-ONLY navtest lever */
#include "tips.h"     /* TipsCommand - the TEST-ONLY tips lever */
#include "wayout.h"   /* WayOutTick; WayOutTest - the TEST-ONLY waytest lever */
#include "ping.h"     /* T-1393: PingTestCommand - the TEST-ONLY pingtest lever */
#include "limittest.h"   /* TEST-ONLY: the `limittest` command */
#include "modinput.h"    /* TEST-ONLY: the `modkeys` command */
#include "u8file.h"   /* UTF-8 paths through the wide Windows file calls - PathNextToDll's answer is UTF-8 */

#include <fstream>
#include <sstream>
#include <locale>

namespace coop {

namespace {

// The pump runs ~900x/s (F041). Poll ~3x/s.
const long long kPollInterval = 300;

long long      g_ticks          = 0;
std::string    g_lastRaw;                   // the whole line INCLUDING its nonce (T067/F222):
                                            // the nonce is part of the write's identity, so
                                            // the duplicate test has to see it
unsigned long long g_lastWriteTime = 0;     // cheap change detection on the cmd file
int            g_deferrals       = 0;       // logged so a stuck command is diagnosable

std::string Trim(const std::string& s)
{
    const char* ws = " \t\r\n";
    std::string::size_type b = s.find_first_not_of(ws);
    if (b == std::string::npos) return "";
    std::string::size_type e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}

/* TEST-ONLY `boxburst <box key or part> <seconds 5-600> <step> [<step> ...]` (1 to 6 steps), MAIN THREAD: in this one call each step on
   that one loaded box in order; then this game's world-server link is cut exactly as `worldaway <seconds>` cuts it, at the END OF THE
   NEXT DRAIN (T-1346, read-T2396): this call runs after this frame's drain, so the steps' moves are drained in the next frame, and the
   cut is armed here (BoxBurstCutArm) and fired by ItemsTick right after that drain (BoxBurstCutAfterDrain) - the drain reads the moves
   while this game still writes the box, and no record write of the box comes between the steps and the cut (it waits while a move is
   not yet drained, and runs at a drain's start). A step: `take:<section>:<x>:<y>[:<qty>]` - the item at that cell of the box into this game's own
   character, as `itemtake box:<key> <section> <x> <y> [qty]` (no qty: the whole stack); `add:<base sid>[:<count>]` - that item made and
   put into the box, as `boxtest <key> <sid> [count]`; (T-1346, owner 1669) `put:<sid>:<n>[:q=<v>]` - n units of a stack this game's
   own character carries (the one nearest the box; with q=, the stack of that quality, the number `itemtest set q=` writes) put into the
   box through the engine's take-out and add, as `itemtest stackgive` puts them (BoxBurstPutStep), so the next drain - before the cut -
   ties the box's change to the character as a hand put. Every step is read and the cut checked before anything runs (a bad step, a cut
   that would be refused or a cut still armed runs nothing). One [BOXBURST] line per step and one for the cut when it fires. */
/* T-1346: a put: step's `q=<v>` (0-100, as `itemtest set q=` reads it) */
int BurstQual(const std::string& t, float* v)
{
    if (t.size() < 3 || t.size() > 12 || t.compare(0, 2, "q=") != 0) return 0;
    const std::string r = t.substr(2);
    char* e = 0;
    const double d = std::strtod(r.c_str(), &e);
    if (e == 0 || *e != 0 || !(d == d) || d < 0.0 || d > 100.0) return 0;
    *v = (float)d;
    return 1;
}
int BurstNum(const std::string& t, int* v)
{
    if (t.empty() || t.size() > 6) return 0;
    int n = 0;
    for (size_t i = 0; i < t.size(); ++i) { if (t[i] < '0' || t[i] > '9') return 0; n = n * 10 + (t[i] - '0'); }
    *v = n;
    return 1;
}
std::string BoxBurstLever(const std::string& args)
{
    const char* const usage = "error boxburst usage: boxburst <box key or part> <seconds 5-600> <take:<section>:<x>:<y>[:<qty>] | add:<sid>[:<count>] | put:<sid>:<n>[:q=<v>]> (1 to 6 steps)";
    std::istringstream is(args);
    std::string key, secText, t;
    std::vector<std::string> steps;
    int sec = 0;
    if (!(is >> key >> secText) || BurstNum(secText, &sec) == 0) return usage;
    while (is >> t) steps.push_back(t);
    if (steps.empty() || steps.size() > 6) return usage;
    std::vector<int> take(steps.size(), 0), n1(steps.size(), 0), n2(steps.size(), 0), n3(steps.size(), 0);
    std::vector<std::string> what(steps.size());
    std::vector<int> hq(steps.size(), 0);      /* T-1346: a put: step's quality pick given */
    std::vector<float> qv(steps.size(), 0.0f);
    for (size_t i = 0; i < steps.size(); ++i)
    {
        std::vector<std::string> f;
        {
            std::string rest = steps[i];
            std::string::size_type p;
            while ((p = rest.find(':')) != std::string::npos) { f.push_back(rest.substr(0, p)); rest.erase(0, p + 1); }
            f.push_back(rest);
        }
        int ok = 0;
        if (f[0] == "take" && (f.size() == 4 || f.size() == 5) && !f[1].empty() && BurstNum(f[2], &n1[i]) != 0 && BurstNum(f[3], &n2[i]) != 0
            && (f.size() == 4 || BurstNum(f[4], &n3[i]) != 0))
        { take[i] = 1; what[i] = f[1]; ok = 1; }
        else if (f[0] == "add" && (f.size() == 2 || f.size() == 3) && !f[1].empty() && (f.size() == 2 || BurstNum(f[2], &n1[i]) != 0))
        { what[i] = f[1]; if (f.size() == 2) n1[i] = 1; ok = (n1[i] >= 1) ? 1 : 0; }
        else if (f[0] == "put" && (f.size() == 3 || f.size() == 4) && !f[1].empty() && BurstNum(f[2], &n1[i]) != 0 && n1[i] >= 1
                 && (f.size() == 3 || BurstQual(f[3], &qv[i]) != 0))
        { take[i] = 2; what[i] = f[1]; hq[i] = (f.size() == 4) ? 1 : 0; ok = 1; }
        if (ok == 0) return std::string(usage) + " - step " + steps[i] + " does not read";
    }
    const std::string refused = coop::StoreWorldAwayRefusal((long long)sec);
    if (!refused.empty()) return "error boxburst: nothing done - the cut would be refused (" + refused + ")";
    if (BoxBurstCutArmed() != 0) return "error boxburst: nothing done - an earlier boxburst's cut is still armed";
    int done = 0;
    for (size_t i = 0; i < steps.size(); ++i)
    {
        bool ok = false;
        if (take[i] == 1) ok = coop::ItemTake("box:" + key, what[i], n1[i], n2[i], n3[i]);
        else if (take[i] == 2) ok = BoxBurstPutStep(key, what[i], n1[i], hq[i], qv[i]).compare(0, 3, "ok ") == 0;   /* T-1346 */
        else ok = coop::BoxTest(key, what[i], n1[i]);
        if (ok) ++done;
        std::ostringstream ln;
        ln << "[BOXBURST] step " << (i + 1) << "/" << steps.size() << " " << steps[i] << " on box '" << key << "': " << (ok ? "ok" : "error")
           << " (TEST-ONLY; the cut fires at the end of the next drain)";
        DebugLog(ln.str());
    }
    std::ostringstream secArg;
    secArg << sec;
    BoxBurstCutArm(secArg.str(), key, (int)steps.size(), done);   /* T-1346: fired by ItemsTick at the end of the next drain */
    std::ostringstream ln;
    ln << "[BOXBURST] cut: armed worldaway " << sec << " - it fires at the end of the next drain, the one that carries the " << steps.size()
       << " steps (" << done << " ok; TEST-ONLY)";
    DebugLog(ln.str());
    std::ostringstream st;
    st << ((done == (int)steps.size()) ? "ok" : "error") << " boxburst steps=" << done << "/" << steps.size() << " cut=armed worldaway " << sec
       << " (fires at the end of the next drain)";
    return st.str();
}

/* A command line as the log shows it: common/cmdforlog.h (hostpw / joinpw / steamjoin, uitype into a password box, and T-247 a
   chat /login line typed by a lever such as admintest typeline - each shown with <hidden> in place of the secret). */
std::string CmdForLog(const std::string& line) { return cmdforlog::CmdForLog(line); }

/* The answer to the last typed command, written over shared_wastelands_status.txt beside the plugin. A release build reads
   commands too. */
void WriteStatus(const std::string& text)
{
    std::ofstream f(U8W(PathNextToDll(swnames::kStatusFile).c_str()).c_str(), std::ios::trunc);   /* the path is UTF-8: opened through the wide name */
    if (f) f << text << std::endl;
}

// Executes `load <name>`.
// Returns true if the command is FINISHED (success or permanent failure).
// Returns false to DEFER - the caller must not consume the command; we retry next tick.
bool DoLoad(const std::string& saveName)
{
    // Live reads at the moment of commitment - never cached from a previous tick.
    SaveManager* sm = SaveManager::getSingleton();
    if (sm == 0)
    {
        if (++g_deferrals % 20 == 1)
            DebugLog("[cmd] load deferred: SaveManager::getSingleton() is null (retrying)");
        return false;
    }

    if (!sm->anySavesExist())
    {
        if (++g_deferrals % 20 == 1)
            DebugLog("[cmd] load deferred: anySavesExist() is false (retrying)");
        return false;
    }

    std::stringstream ss;
    ss.imbue(std::locale::classic());
    ss << "[cmd] loading save '" << saveName << "' after " << g_deferrals << " deferral(s)";
    DebugLog(ss.str());

    if (HandSaveBlocked())   /* T-239 fold (review LOW 3): mid-world in a multiplayer world the load is refused (the SaveManager::load hook) - say so */
    {
        WriteStatus("error load blocked-multiplayer " + saveName);
        DebugLog("[cmd] load '" + saveName + "' not sent: hand loads are refused in a multiplayer world");
        g_deferrals = 0;
        return true;
    }
    sm->load(saveName);

    WriteStatus("ok load " + saveName);
    DebugLog("[cmd] SaveManager::load returned for '" + saveName + "'");
    g_deferrals = 0;
    return true;
}

// save2 (user decision 2026-09-25; cloud/ANSWERS.md "save verb - answers"): `save <name>` - a test save with no one at
// the keyboard. The name is 1..48 of letters, digits, '-', '_' (T-251: no cooptest-* rule in the mod - which slots a test may
// write is the test tools' limit); anything else is refused and logged. The request goes through SaveManager::save (the Save menu's door); completion is watched by SaveWatchTick.
std::string g_saveWatchName;     // the test save being watched to completion ("" = none)
DWORD g_saveWatchAt = 0;
DWORD g_saveFirstTryAt = 0;      // review-save2: when this save command was first tried (retries stop after 60 s)
bool  g_saveTrying = false;      // F924: g_saveFirstTryAt holds a real time (the `| 1u` marker put it 1 ms in the future)
bool SaveNameAllowed(const std::string& n)
{
    if (n.empty() || n.size() > 48) return false;   /* T-251: no cooptest-* prefix rule */
    for (size_t i = 0; i < n.size(); ++i)
    {
        const char c = n[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    }
    return true;
}
// true = finished with this command (done, refused or failed); false = retry next tick.
bool DoSave(const std::string& saveName)
{
    if (!SaveNameAllowed(saveName))
    {
        ErrorLog("[cmd] save REFUSED: '" + saveName + "' is not a slot name (1..48 of letters/digits/-/_)");
        WriteStatus("error save refused-name " + saveName);
        return true;
    }
    // F924 (T306): the start was stored as `now | 1u`, one ms AHEAD of now on an even tick, so `now - start` wrapped to ~4e9
    // on the very first call and the save gave up at once. A flag marks "started"; the time is stored as read.
    if (!g_saveTrying) { g_saveTrying = true; g_saveFirstTryAt = ::GetTickCount(); }
    if (::GetTickCount() - g_saveFirstTryAt > 60000)   // review-save2: never retry forever
    {
        ErrorLog("[cmd] save '" + saveName + "' NOT accepted within 60 s - given up");
        WriteStatus("error save not-accepted " + saveName);
        g_saveTrying = false; g_deferrals = 0;
        return true;
    }
    if (!coop::GameplayRunning() || coop::EngineWritesBlocked())   // review-save2: not during a load either
    {
        if (++g_deferrals % 20 == 1) DebugLog("[cmd] save deferred: no world is running or one is loading (retrying)");
        return false;
    }
    SaveManager* sm = SaveManager::getSingleton();
    if (sm == 0) { if (++g_deferrals % 20 == 1) DebugLog("[cmd] save deferred: SaveManager::getSingleton() is null (retrying)"); return false; }
    const int r = coop::StoreRequestTestSave(sm, saveName);
    if (r == -2) { ErrorLog("[cmd] save REFUSED: the save hook (SaveManager::save) is not installed in this build"); WriteStatus("error save no-hook " + saveName); g_saveTrying = false; return true; }
    if (r == -3) { ErrorLog("[cmd] save REFUSED: the profile save folder redirect refused it (the open save is another folder - said above)"); WriteStatus("error save refused " + saveName); g_saveTrying = false; return true; }   /* T-251 fold item 2 */
    if (r == 0) { if (++g_deferrals % 20 == 1) DebugLog("[cmd] save deferred: another save or load is pending (retrying)"); return false; }
    if (r < 0) { ErrorLog("[cmd] save FAILED: the SaveManager request field could not be read"); WriteStatus("error save unreadable " + saveName); g_saveTrying = false; return true; }
    g_saveTrying = false;
    DebugLog("[cmd] save '" + saveName + "' accepted by SaveManager::save (isAutosave=1) after " + std::string(g_deferrals > 0 ? "deferrals" : "no deferral") + " - watching for completion");
    WriteStatus("ok save requested " + saveName);
    g_saveWatchName = saveName;
    g_saveWatchAt = ::GetTickCount();
    g_deferrals = 0;
    return true;
}
// Every command-channel tick: a watched test save is reported done (or timed out after 120 s).
void SaveWatchTick()
{
    if (g_saveWatchName.empty()) return;
    SaveManager* sm = SaveManager::getSingleton();
    std::string dir;
    const int d = sm != 0 ? coop::StoreTestSaveDone(sm, g_saveWatchName, &dir) : -1;
    if (d == 1)
    {
        DebugLog("[cmd] save '" + g_saveWatchName + "' FINISHED (request pump done, SaveFileSystem idle, " + dir
                 + "\\quick.save exists) - safe to load it now");
        WriteStatus("ok save done " + g_saveWatchName);
        g_saveWatchName.clear();
    }
    else if (d == 2)
    {
        ErrorLog("[cmd] save '" + g_saveWatchName + "' FAILED: the engine finished but " + dir + "\\quick.save does not exist");
        WriteStatus("error save failed " + g_saveWatchName);
        g_saveWatchName.clear();
    }
    else if (::GetTickCount() - g_saveWatchAt > 120000)
    {
        ErrorLog("[cmd] save '" + g_saveWatchName + "' did not finish within 120 s (done=" + (d < 0 ? std::string("unreadable") : std::string("no")) + ")");
        WriteStatus("error save timeout " + g_saveWatchName);
        g_saveWatchName.clear();
    }
}

// T-1027 TEST-ONLY (F2410, T3268): `saveatload arm | disarm | status` - a ONE-SHOT test save at the NEXT launch's JOIN_STAGE IN_WORLD,
// which comes before Kenshi reads the player squads' characters in (T3268: the squad file read 3-9 s after IN_WORLD in every relaunch,
// Confirmed). `arm` writes saveatload.arm beside session.cfg (it survives a crash or a relaunch); the next launch takes it at its first
// frame and deletes it, then at the first IN_WORLD it asks the game's own save through the `save` lever's road (StoreRequestTestSave:
// SaveManager::save through our detour - what pressing save does then), retrying a save pending for at most 20 s. Nothing else is
// changed. A world-door game sends the save to its profile folder whatever the name. MAIN THREAD.
static const char* kSaveAtLoadFile = "saveatload.arm";
static const char* kSaveAtLoadSlot = "mptest-saveatload";
int   g_salState = 0;            // 0 = not read yet, 1 = no arm for this launch, 2 = armed for this launch (waits for IN_WORLD), 3 = trying, 4 = done
DWORD g_salTryAt = 0;
static std::string SaveAtLoadPath()
{
    const std::string cfg = ConfigFilePath();
    const std::string::size_type k = cfg.find_last_of("\\/");
    return k == std::string::npos ? std::string() : cfg.substr(0, k + 1) + kSaveAtLoadFile;
}
static void SaveAtLoadArmCmd(const std::string& arg)
{
    const std::string p = SaveAtLoadPath();
    if (arg == "status")
    {
        const bool file = !p.empty() && ::GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES;
        const char* now = g_salState == 2 ? "armed-this-launch" : g_salState == 3 ? "trying" : g_salState == 4 ? "done" : "none";
        DebugLog(std::string("[OWNSAVE] TEST saveatload status: this launch ") + now + ", next launch " + (file ? "armed" : "not armed"));
        WriteStatus(std::string("ok saveatload ") + now + (file ? " next-armed" : ""));
        return;
    }
    if (p.empty()) { ErrorLog("[OWNSAVE] TEST saveatload " + arg + " REFUSED: no data folder (session.cfg's folder unknown)"); WriteStatus("error saveatload no-folder"); return; }
    if (arg == "disarm")
    {
        const bool had = ::DeleteFileA(p.c_str()) != 0;
        DebugLog(std::string("[OWNSAVE] TEST saveatload disarmed - ") + (had ? "the next launch's arm removed" : "no arm was there"));
        WriteStatus("ok saveatload disarmed");
        return;
    }
    if (arg != "arm") { DebugLog("[cmd] malformed: 'saveatload' requires arm, disarm or status"); WriteStatus("error saveatload bad-arg " + arg); return; }
    std::FILE* f = std::fopen(p.c_str(), "wb");
    if (f == 0) { ErrorLog("[OWNSAVE] TEST saveatload arm FAILED: '" + p + "' could not be written"); WriteStatus("error saveatload write"); return; }
    std::fprintf(f, "saveatload %lu\n", (unsigned long)::GetCurrentProcessId());
    std::fclose(f);
    DebugLog("[OWNSAVE] TEST saveatload armed: '" + p + "' - the NEXT launch asks one save at its first JOIN_STAGE IN_WORLD");
    WriteStatus("ok saveatload armed");
}
static void SaveAtLoadStep()
{
    if (g_salState == 0)
    {   /* the first frame of this launch: an arm left by an earlier launch is taken now, once */
        const std::string p = SaveAtLoadPath();
        if (p.empty()) return;   /* the data folder is not known yet: asked again next frame */
        std::FILE* f = std::fopen(p.c_str(), "rb");
        unsigned long pid = 0;
        if (f != 0) { if (std::fscanf(f, "saveatload %lu", &pid) != 1) pid = 0; std::fclose(f); }
        if (f != 0 && pid != (unsigned long)::GetCurrentProcessId())
        {
            ::DeleteFileA(p.c_str());
            g_salState = 2;
            DebugLog("[OWNSAVE] TEST saveatload taken for this launch (armed by process " + std::to_string((unsigned long long)pid)
                     + ") - one save is asked at the first JOIN_STAGE IN_WORLD");
        }
        else g_salState = 1;
        return;
    }
    if (g_salState != 2 && g_salState != 3) return;
    if (g_salState == 2)
    {
        if (coop::StoreJoinInWorldSentCount() <= 0) return;
        g_salState = 3; g_salTryAt = ::GetTickCount();
    }
    int awake = 0, read = 0, bad = 0;
    const int lists = coop::StoreSaveAtLoadSquadsRead(&awake, &read, &bad);
    const std::string seen = std::string(read > 0 ? "1" : "0") + " (" + std::to_string((long long)read) + " of " + std::to_string((long long)awake)
                           + " awake player squads read in, unreadable " + std::to_string((long long)bad) + (lists == 0 ? ", a squad list unreadable" : "") + ")";
    if (::GetTickCount() - g_salTryAt > 20000)
    {
        ErrorLog("[OWNSAVE] TEST saveatload NOT fired at IN_WORLD - the save was not accepted within 20 s - squad read seen=" + seen);
        g_salState = 4; return;
    }
    SaveManager* sm = SaveManager::getSingleton();
    if (sm == 0 || !coop::GameplayRunning() || coop::EngineWritesBlocked()) return;   /* as the `save` lever: not during a load */
    const int r = coop::StoreRequestTestSave(sm, kSaveAtLoadSlot);
    if (r == 0) return;   /* another save pending: next frame */
    g_salState = 4;
    if (r == 1)
    {
        DebugLog("[OWNSAVE] TEST saveatload fired at IN_WORLD - squad read seen=" + seen + " - save '" + kSaveAtLoadSlot + "' accepted by SaveManager::save after "
                 + std::to_string((unsigned long long)(::GetTickCount() - g_salTryAt)) + " ms");
        if (g_saveWatchName.empty()) { g_saveWatchName = kSaveAtLoadSlot; g_saveWatchAt = ::GetTickCount(); }   /* its completion line, as the `save` lever's */
    }
    else ErrorLog("[OWNSAVE] TEST saveatload NOT fired at IN_WORLD - the save door answered " + std::to_string((long long)r) + " - squad read seen=" + seen);
}

// F176: ONE report set, called by BOTH verbs, because keeping two lists in step by hand
// has now failed twice.
//
// F125 recorded the first failure - `[MEDICAL]` lived only under `netstat`, so a plan that asked
// for `report` got nothing, and T037 survived on luck. The fix then was to ADD the missing
// call to the other list. That fixed the instance and left the trap: T057 asked for `report`
// three times and got no `[PUPPET] REPORT` line at all, because `ReportReplication`,
// `ReportSpawns`, `ReportCombat` and `SessionReport` were still `netstat`-only. **The run's
// central question - is the owner streaming, and are the puppets tracking - was unanswerable
// from a build where the answer was already being computed.**
//
// So this time the DIVERGENCE IS MADE IMPOSSIBLE rather than corrected: both verbs call this,
// and a probe added here is reachable from either. Fixing the instance and fixing the
// possibility are different repairs, and only the second one holds.
void ReportEverything()
{
    coop::net::SessionReport();
    coop::ReportSpawns();
    coop::ReportReplication();
    coop::ReportCombat();
    coop::FightDetailReport();   /* T-1481: the [DETAIL] REPORT line - the fight detail phase's frame time, every-frame count and blows */
    coop::ReportCombatMode();
    coop::ReportMedical();
    coop::ReportEffect();   /* T-327: the [EFFECT] REPORT line */
    coop::ReportSuppression();
    coop::ReportSoak();
    coop::ReportAppearanceCounters();
    coop::ReportClothingCounters();
    coop::ReportZones();
    coop::ReportHandoff();
    coop::ReportHire();   /* recruit1 */
    coop::ReportKapi();   /* per-race rules: the [KAPI] REPORT line */
    coop::ReportStore();
    coop::ReportPlayerFaction();
    coop::ReportTownGen();
    coop::ReportDoors();   /* E45 */
    coop::ReportRelations();
    coop::ReportPlayersTab();   /* T-545 */
    coop::ReportFallenTab();    /* T-556: the FALLEN tab */
    coop::ReportPeace();   /* E42: folded in here rather than behind a verb of its own - F125/F177 */
    coop::ReportCrimeTest();   /* crime11: the lever's counters (P077 removed) */
    coop::ReportCrime();   /* crime3 */
    coop::ReportBuild();   /* build1-a */
    coop::ReportParity();  /* par1: [PARITY] REPORT and [ITEMS] REPORT */
    coop::ReportGround();  /* inv5 phase 1: [GROUND] REPORT */
    coop::ReportFontGuard();   /* T-730: the [FONTGUARD] line - texts with no font answered */
#ifdef SW_DEV_BUILD
    coop::ModInputReport();    /* TEST-ONLY: the [MODKEYS] counts, once `modkeys` was used */
#endif

    // P025/F200 - the world population, not just our own spawns. Added HERE rather than behind
    // a new verb for the reason this function exists at all: a probe reachable from only one
    // command is a probe that will be missing from the run that needed it (F125, F177). Every
    // existing test plan already calls `report`, so every future run carries the census.
    coop::WorldCensus();

    // P032. Unlike the roster this IS folded into `report` (F125/F177): it is a single line, and
    // its whole value is as a TIME SERIES - "how many world characters had been created by now" is
    // meaningless from one reading, and a probe you have to remember to sample at the right moment
    // is a probe that will be missing from the run that needed it.
    coop::ReportWorldGen();
    coop::ReportWorldSync();
}

} // namespace

/* T-1401 (F1156 COUNTERS): a bug report writes EVERY report counter set into the log before it packs it - the same set `report`
   writes. MAIN THREAD (bugreport.cpp StartJob, the REPORT A BUG window's SEND - the thread and pumps `report` runs in). */
void ReportEverythingForReport() { ReportEverything(); coop::OwnSaveReport(); }   /* T-1401 fold (F1161 LEG P): the [OWNSAVE] line
                                                                                 too - `report` wrote it after ReportEverything, so a pack lacked it */

#ifdef SW_DEV_BUILD
/* TEST-ONLY `limittest` (limittest.h): the set limits, -1 = none, and the tick each ends at (0 = until `off`). */
volatile LONG g_ltCap[kLtCount] = { -1 };
volatile LONG g_ltUntil[kLtCount] = { 0 };
const char* const kLtName[kLtCount] = { "queue" };
int LimitTestCap(int which, int real)
{
    if (which < 0 || which >= kLtCount) return real;
    const LONG c = g_ltCap[which];
    if (c < 0 || c >= (LONG)real) return real;
    const LONG u = g_ltUntil[which];
    if (u != 0 && (LONG)(::GetTickCount() - (DWORD)u) >= 0) return real;
    return (int)c;
}
std::string LimitTestCommand(const std::string& arg)
{
    const std::string usage = "error limittest: usage limittest show | queue <0-4096|off> [for <1-600 s>] ...";
    std::istringstream is(arg);
    std::string w;
    int sets = 0;
    LONG cap[kLtCount]; LONG until[kLtCount]; int touched[kLtCount];
    for (int i = 0; i < kLtCount; ++i) { cap[i] = -1; until[i] = 0; touched[i] = 0; }
    is >> w;
    while (!w.empty() && w != "show")
    {   /* the whole line is read before anything is set */
        int which = -1;
        for (int i = 0; i < kLtCount; ++i) if (w == kLtName[i]) which = i;
        std::string v; is >> v;
        if (which < 0 || v.empty()) return usage;
        if (v != "off")
        {
            if (v.size() > 4 || v.find_first_not_of("0123456789") != std::string::npos) return usage;
            const int n = std::atoi(v.c_str());
            if (n > 4096) return usage;
            cap[which] = (LONG)n;
        }
        else cap[which] = -1;
        until[which] = 0; touched[which] = 1; ++sets;
        w.clear(); is >> w;
        if (w == "for")
        {
            std::string t; is >> t;
            if (t.empty() || t.size() > 3 || t.find_first_not_of("0123456789") != std::string::npos) return usage;
            const int s = std::atoi(t.c_str());
            if (s < 1 || s > 600) return usage;
            const LONG u = (LONG)(::GetTickCount() + (DWORD)s * 1000u);
            until[which] = (u != 0) ? u : 1;
            w.clear(); is >> w;
        }
    }
    if (sets == 0 && w != "show") return usage;
    std::ostringstream os;
    for (int i = 0; i < kLtCount; ++i)
    {
        if (touched[i] != 0)
        {   /* off first: another thread never reads the new limit with the old end */
            ::InterlockedExchange(&g_ltCap[i], -1);
            ::InterlockedExchange(&g_ltUntil[i], until[i]);
            ::InterlockedExchange(&g_ltCap[i], cap[i]);
        }
        const int now = LimitTestCap(i, 0x7FFFFFFF);
        os << ' ' << kLtName[i] << '=';
        if (now == 0x7FFFFFFF) os << "real"; else os << now;
    }
    DebugLog("[LIMITTEST] TEST-ONLY limits in force:" + os.str());
    return "ok limittest" + os.str();
}
#endif

std::string PathNextToDll(const char* filename)
{
    /* The DLL's own file name through the wide call, handed back as UTF-8: an install folder holding letters outside the ANSI
       code page is named exactly, and every caller opens the result through the u8file.h calls. The buffer is on the stack
       (this runs on every command poll) and holds four times MAX_PATH; an answer of 0 (failed) or the whole buffer (cut short)
       gives `filename` alone, the answer
       this always gave when the DLL's file could not be named. */
    wchar_t path[MAX_PATH * 4];
    HMODULE self = 0;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)&PathNextToDll, &self);
    const DWORD cap = (DWORD)(sizeof(path) / sizeof(path[0]));
    const DWORD n = GetModuleFileNameW(self, path, cap);
    if (n == 0 || n >= cap) return std::string(filename);
    path[n] = 0;
    std::string s = U8FromW(path);
    std::string::size_type slash = s.find_last_of("\\/");
    if (slash != std::string::npos) s.erase(slash + 1);
    return s + filename;
}

void* OwnSaveManagerPtr() { return SaveManager::getSingleton(); }   /* mmo4: the leave save's door, the same singleton DoSave uses */

long long g_cmdVerbsRun = 0;   /* mmo5: command-channel verbs run in this process (ownstore.h) */

/* pp1b: the status file, written from outside this file (ui.cpp UiDriveEngineClickFlush - an engine click refused at the end of
   the frame, after `ok uiclick` was already written; the quitmenu shape). WriteStatus itself stays file-local. */
void CommandStatusLate(const std::string& text)
{
    WriteStatus(text);
}

/* TEST-ONLY `playerteleport peer [waitS]`: while no copy of the other player's character is loaded here yet, the command waits up
   to waitS seconds and retries every 500 ms here - the same thread and place the commands run - and writes the late result to the
   status file. Returns at once unless a wait is armed. */
static bool g_peerTpArmed = false;
static DWORD g_peerTpUntil = 0, g_peerTpNext = 0;
static int g_peerTpWaitS = 0;
static void PeerTpWaitStep()
{
    if (!g_peerTpArmed) return;
    const DWORD now = ::GetTickCount();
    if ((long)(now - g_peerTpNext) < 0) return;
    g_peerTpNext = now + 500;
    std::string why;
    const int rc = coop::PlayerTeleportPeer(&why);
    if (rc == 2 && (long)(now - g_peerTpUntil) < 0) return;
    g_peerTpArmed = false;
    std::ostringstream wo; wo << g_peerTpWaitS;
    if (rc == 1)
    {
        DebugLog("[TRADER] playerteleport peer: DONE after waiting (up to " + wo.str() + " s) " + why);
        CommandStatusLate("ok playerteleport peer " + why);
    }
    else if (rc == 2)
    {
        DebugLog("[TRADER] teleport peer MISSED reason=" + why + " after waiting " + wo.str() + " s");
        CommandStatusLate("error playerteleport peer: no copy of the other player's characters loaded after " + wo.str() + " s (peerCopies=0)");
    }
    else CommandStatusLate("error playerteleport peer: " + why);
}

/* T-1385 TEST-ONLY `lentcopytp <units> [waitS]`: while this game (the borrower) has no lent copy that woke here and now sleeps
   KEPT, the command waits up to waitS seconds and retries every 500 ms here - the same thread and place the commands run - then moves the
   player to the point (store.cpp LentCopyKeptAsleepPoint) on the terrain and writes the late result to the status file. */
static bool g_lentTpArmed = false;
static DWORD g_lentTpUntil = 0, g_lentTpNext = 0;
static int g_lentTpWaitS = 0;
static float g_lentTpUnits = 0.0f;
static int LentTpTry(std::string* line)
{
    float x = 0, z = 0; std::string what;
    if (coop::LentCopyKeptAsleepPoint(g_lentTpUnits, &x, &z, &what) != 1) return 0;
    const bool ok = coop::PlayerTeleportAbsY(x, z, true, 0.0f);
    *line = what + (ok ? "" : " - the teleport FAILED");
    DebugLog("[RAIDLEND] TEST-ONLY lentcopytp: " + *line);
    return ok ? 1 : -1;
}
static void LentTpWaitStep()
{
    if (!g_lentTpArmed) return;
    const DWORD now = ::GetTickCount();
    if ((long)(now - g_lentTpNext) < 0) return;
    g_lentTpNext = now + 500;
    std::string line;
    const int rc = LentTpTry(&line);
    if (rc == 0 && (long)(now - g_lentTpUntil) < 0) return;
    g_lentTpArmed = false;
    std::ostringstream wo; wo << g_lentTpWaitS;
    if (rc == 1) CommandStatusLate("ok lentcopytp (after waiting up to " + wo.str() + " s) " + line);
    else if (rc == -1) CommandStatusLate("error lentcopytp: " + line);
    else
    {
        DebugLog("[RAIDLEND] TEST-ONLY lentcopytp MISSED: no lent copy that woke here sleeps kept here after " + wo.str() + " s");
        CommandStatusLate("error lentcopytp: no lent copy that woke here sleeps kept here after " + wo.str() + " s");
    }
}

/* P26 T718 (TEST-ONLY): a pending `playerteleport near` / `talksight` wait re-checks every 500 ms (speech.cpp TalkWaitTick) - here,
   the same thread and place the commands run. A near wait that passed moves the player exactly as the command does. */
static void TalkWaitStep()
{
    float wx = 0, wz = 0; unsigned long wms = 0;
    if (coop::TalkWaitTick(&wx, &wz, &wms) != 1) return;
    const bool tok = coop::PlayerTeleportAbs(wx, wz);
    std::ostringstream wo;
    wo << "[TALKSIGHT] playerteleport near: DONE after " << wms << " ms of waiting" << (tok ? "" : " - but the teleport FAILED");
    DebugLog(wo.str());
}

#ifdef SW_DEV_BUILD
/* TEST-ONLY lever camfollow (DEV build): `camfollow <uid>` keeps this game's camera on that character - the owner's own character
   or the copy of another game's character - by aiming PlayerInterface::focusCamera (handoff.cpp FocusCameraPod, the call camlook
   and playerteleport make) at its position once a frame, here on the main thread. The mod knows no engine call that makes the
   camera follow a character by itself, so it is re-aimed every frame. It stops on `camfollow off`, on `camlook`, or when the uid
   no longer names a live character on this game (`lost`). Nothing is moved, selected or ordered. */
static unsigned int g_camFollowUid = 0;
static long long g_camFollowFrames = 0;
static float g_camFollowX = 0.0f, g_camFollowY = 0.0f, g_camFollowZ = 0.0f;
static DWORD g_camFollowTrailAt = 0;      /* T-1294 test tool: when the last once-a-second `[CAMFOLLOW] at` position line printed */
static int g_camFollowTrailFirst = 0;     /* T-1294 test tool: 1 = following just started, the first `at` line prints at once */
static std::string CamFollowWhere()
{
    std::ostringstream o; o.setf(std::ios::fixed); o.precision(1);
    o << g_camFollowX << "," << g_camFollowY << "," << g_camFollowZ;
    return o.str();
}
static void CamFollowOff(const char* why)
{
    if (g_camFollowUid == 0) return;
    std::ostringstream o; o << "[CAMFOLLOW] off uid=" << g_camFollowUid << " frames=" << g_camFollowFrames << " last=" << CamFollowWhere() << " (" << why << ")";
    DebugLog(o.str());
    g_camFollowUid = 0;
}
static void CamFollowStep()
{
    if (g_camFollowUid == 0) return;
    ::Character* c = coop::FindSpawned(g_camFollowUid);
    Ogre::Vector3 p;
    if (c == 0 || !coop::SafeReadPosition(c, &p))
    {
        std::ostringstream o; o << "[CAMFOLLOW] lost uid=" << g_camFollowUid << " frames=" << g_camFollowFrames << " last=" << CamFollowWhere()
                                << " (no live character with that uid on this game - the follow stops)";
        DebugLog(o.str());
        g_camFollowUid = 0;
        return;
    }
    const int cam = coop::FocusCameraPod(p.x, p.y, p.z);
    if (cam != 1)
    {
        std::ostringstream o; o << "[CAMFOLLOW] off uid=" << g_camFollowUid << " frames=" << g_camFollowFrames
                                << (cam == 0 ? " (no PlayerInterface or no FocusCameraOn row)" : " (the focus call FAULTED)");
        DebugLog(o.str());
        g_camFollowUid = 0;
        return;
    }
    g_camFollowX = p.x; g_camFollowY = p.y; g_camFollowZ = p.z;
    ++g_camFollowFrames;
    const DWORD trailNow = ::GetTickCount();
    if (camturn::TrailDue((unsigned int)trailNow, (unsigned int)g_camFollowTrailAt, g_camFollowTrailFirst, 1000u) != 0)
    {   /* T-1294 test tool (read only): the followed character's position at once, then once a second, so a walk can be read sample by sample */
        g_camFollowTrailAt = trailNow; g_camFollowTrailFirst = 0;
        std::ostringstream o; o << "[CAMFOLLOW] at uid=" << g_camFollowUid << " pos=" << CamFollowWhere();
        DebugLog(o.str());
    }
}
/* T-1280 TEST-ONLY lever filehold (DEV build): `filehold <name> <seconds 1-600>` opens <name> - a file of this game's world data
   folder (StoreDataDir), else of its records store (OwnStoreDir); a sub-folder may be named, never '..', a drive or a leading
   slash - with NO sharing, so this game's own reads and writes meet it exactly as they meet a file a scanner or a backup program
   holds, and closes it when the time is up (FileHoldStep, every frame; no thread). One hold at a time: a new one lets the old go
   first; `filehold off` lets it go now. The [FILEHOLD] lines name the file as given, never the folder. */
static HANDLE g_fileHold = INVALID_HANDLE_VALUE;
static DWORD g_fileHoldUntil = 0;
static std::string g_fileHoldName;
static bool FileHoldNameOk(const std::string& n)
{
    return !n.empty() && n.find("..") == std::string::npos && n.find(':') == std::string::npos && n[0] != '\\' && n[0] != '/';
}
static void FileHoldOff(const char* why)
{
    if (g_fileHold == INVALID_HANDLE_VALUE) return;
    ::CloseHandle(g_fileHold);
    g_fileHold = INVALID_HANDLE_VALUE;
    DebugLog("[FILEHOLD] let go: " + g_fileHoldName + " (" + why + ")");
}
static void FileHoldStep()
{
    if (g_fileHold != INVALID_HANDLE_VALUE && (LONG)(::GetTickCount() - g_fileHoldUntil) >= 0) FileHoldOff("its time is up");
}
/* T-1501 part 2 TEST-ONLY lever panelshow (DEV build): `panelshow <uid>` shows this game that character's panel - in a run another
   player's character - in the window an inspect opens: every inventory window closed the shop's way, then the engine's own
   showInventory on the character's hand (items.cpp ItemsPanelShowInventory; never the loot / trade opener 0x790D00, which also writes
   the town value). The mod's showInventory detour asks a holder only for a building's hand, so nobody is asked for a character. While
   the window is up the engine builds its panel again at each refresh; playerfaction.cpp watches the builds for THAT character and
   keeps their faction line (src/common/panelcap.h). After kPanelShowMs the window is closed the engine's own way (closeInventory on
   the character's hand - the copy taken at the show when the character left this game meanwhile) and one line is written: the late
   status and a [PF] panelshow line. Nothing is selected, ordered or saved. */
static unsigned int g_panelShowUid = 0;
static ::Character* g_panelShowChar = 0;
static DWORD g_panelShowUntil = 0;
static int g_panelShowWindow = 0, g_panelShowAt50 = 0;
static unsigned char g_panelShowHand[0x20];
static const DWORD kPanelShowMs = 2000;
static void PanelShowEnd(bool gone, const std::string& cut)
{
    if (g_panelShowUid == 0) return;
    const int closed = gone ? coop::ItemsPanelCloseHand(g_panelShowHand) : coop::ItemsTradeCloseInventory(g_panelShowChar);
    panelcap::Seen seen; long long builds = 0;
    const bool nameRead = coop::PlayerFactionPanelCaptureEnd(&seen, &builds) == 1;
    const std::string body = panelcap::Body(g_panelShowUid, g_panelShowWindow, g_panelShowAt50, seen, builds, closed);
    const std::string why = panelcap::Why(g_panelShowWindow, g_panelShowAt50, nameRead, builds, seen, cut);
    DebugLog("[PF] panelshow " + body + (why.empty() ? std::string() : " (" + why + ")"));
    CommandStatusLate(panelcap::Status(body, why));
    g_panelShowUid = 0; g_panelShowChar = 0;
}
static void PanelShowStep()
{
    if (g_panelShowUid == 0) return;
    if (coop::FindSpawned(g_panelShowUid) != g_panelShowChar) { PanelShowEnd(true, "the character left this game during the show"); return; }
    if ((LONG)(::GetTickCount() - g_panelShowUntil) >= 0) PanelShowEnd(false, std::string());
}
static std::string PanelShowStart(unsigned int uid)
{
    if (g_panelShowUid != 0) PanelShowEnd(coop::FindSpawned(g_panelShowUid) != g_panelShowChar, "replaced by a new panelshow");
    std::ostringstream u; u << "uid=" << uid;
    ::Character* c = coop::FindSpawned(uid);
    if (c == 0) return "error panelshow " + u.str() + " (no live character with that uid on this game)";
    if (coop::ItemsTradeCursorBusy() != 0) return "error panelshow " + u.str() + " (an item is on the cursor, or the cursor did not read - closing the windows could drop it)";
    coop::PlayerFactionPanelCaptureArm(c);   /* before the show: a build the show itself makes is seen too */
    void* window = 0; int at50 = 0;
    if (coop::ItemsPanelShowInventory(c, g_panelShowHand, &window, &at50) != 1)
    {
        panelcap::Seen none; long long builds = 0;
        coop::PlayerFactionPanelCaptureEnd(&none, &builds);
        return "error panelshow " + u.str() + " (the windows were not closed or the show call was not made: no rows, or a fault)";
    }
    g_panelShowUid = uid; g_panelShowChar = c; g_panelShowWindow = window != 0 ? 1 : 0; g_panelShowAt50 = at50;
    g_panelShowUntil = ::GetTickCount() + kPanelShowMs;
    std::ostringstream o; o << u.str() << " window=" << g_panelShowWindow << " at50=" << at50;
    DebugLog("[PF] panelshow shown " + o.str() + " - the window closes in about 2 s");
    return "ok panelshow shown " + o.str() + " (the faction line follows in about 2 s: the late status and a [PF] panelshow line)";
}
#endif

/* TEST-ONLY levers that take uids: each name form in *arg (made:<label>, spawned:<Template>[#k], name:<Name>[#k]) becomes its uid; every
   other word stays. false = a name did not resolve, *why says it */
static bool LeverNamesToUids(std::string* arg, std::string* why)
{
    std::istringstream is(*arg);
    std::ostringstream o;
    std::string w;
    for (int i = 0; is >> w; ++i)
    {
        unsigned int uid = 0; std::string lab;
        const int r = coop::LeverNameUid(w, &uid, &lab);
        if (r < 0) { *why = lab; return false; }
        if (i != 0) o << ' ';
        if (r > 0) o << uid; else o << w;
    }
    *arg = o.str();
    return true;
}
#ifdef SW_DEV_BUILD
/* TEST-ONLY lever `panelshow goal <uid | made: / spawned: / name: form> [<seconds>]` (DEV build): that character left-clicked as the player
   clicks him, so this game's info panel shows him, and the goal line the panel is given watched for that long (5 s, 1 to 120): a
   [PF] panelgoal line at each change and once a second - the text shown, the engine's own answer for this game's body, where the shown
   one came from - then the late status and a [PF] panelgoal end line. He stays selected, as after a click; nothing is ordered. */
static unsigned int g_goalShowUid = 0;
static ::Character* g_goalShowChar = 0;
static DWORD g_goalShowUntil = 0;
static void GoalShowEnd(const std::string& cut)
{
    if (g_goalShowUid == 0) return;
    panelcap::GoalSeen seen;
    coop::PlayerFactionPanelGoalEnd(&seen);
    const std::string body = panelcap::GoalBody(g_goalShowUid, seen), why = panelcap::GoalWhy(1, seen.lines, cut);
    DebugLog("[PF] panelgoal end " + body + (why.empty() ? std::string() : " (" + why + ")"));
    CommandStatusLate((why.empty() ? "ok panelshow goal " : "error panelshow goal ") + body + (why.empty() ? std::string() : " (" + why + ")"));
    g_goalShowUid = 0; g_goalShowChar = 0;
}
static void GoalShowStep()
{
    if (g_goalShowUid == 0) return;
    if (coop::FindSpawned(g_goalShowUid) != g_goalShowChar) GoalShowEnd("the character left this game during the watch");
    else if ((LONG)(::GetTickCount() - g_goalShowUntil) >= 0) GoalShowEnd(std::string());
}
static std::string GoalShowVerb(std::istream& is)
{
    std::string arg, why;
    std::getline(is, arg);
    if (!LeverNamesToUids(&arg, &why)) return "error panelshow goal: " + why;
    std::istringstream w(arg);
    unsigned int uid = 0; int secs = 5; std::string extra;
    if (!(w >> uid) || uid == 0) return "error panelshow usage: panelshow goal <uid> [<seconds 1-120>]";
    if (!w.eof() && !(w >> secs)) secs = w.eof() ? 5 : 0;
    w.clear();
    if (secs < 1 || secs > 120 || (w >> extra)) return "error panelshow usage: panelshow goal <uid> [<seconds 1-120>]";
    GoalShowEnd("replaced by a new panelshow goal");
    std::ostringstream u; u << "uid=" << uid;
    ::Character* const c = coop::FindSpawned(uid);
    if (c == 0) return "error panelshow goal " + u.str() + " (no live character with that uid on this game)";
    const int clicked = coop::PlayerFactionPanelGoalArm(c, uid);
    if (clicked != 1) return "error panelshow goal " + u.str() + " (" + panelcap::GoalWhy(clicked, 0, std::string()) + ")";
    g_goalShowUid = uid; g_goalShowChar = c; g_goalShowUntil = ::GetTickCount() + (DWORD)secs * 1000;
    u << " for " << secs << " s";
    DebugLog("[PF] panelgoal watch " + u.str());
    return "ok panelshow goal watching " + u.str() + " (the goal line follows: the late status and [PF] panelgoal lines)";
}
#endif
void CommandChannelTick()
{
    // F322. THIS function IS the main thread, by definition - everything below it is documented
    // main-thread-only. Recording the id here rather than asserting it elsewhere means the
    // `GameWorld::destroy` detour can CHECK which thread it is on before sending, instead of
    // trusting F321's one-run measurement that destruction is always main-thread.
    /* P7v (design-noworld-queue 3.2) - FIRST STATEMENT OF THE FRAME. Everything below this line, the
       session pump included, now reads a CURRENT "is a world running", not last frame's answer. */
    coop::SoakRefreshRunning();
    coop::NoteMainThread();
    coop::SpawnPaceFrameStart();   /* the copy budget is per frame: both drains below share it */
    coop::ItemOwnParkFrameStart();   /* a stolen mark's item is never held by address from one frame to the next */
    coop::StoreTitleReturnTick();   /* a return to the title seen last frame: the world is left here, above everything that reads the link or writes for the world */
    coop::PerfLap(swperf::kMisc);

    // Network servicing runs EVERY tick, not on the command throttle: a 300-tick delay
    // on packet handling would add latency to every replicated event. Main thread only,
    // per the threading rules (spec section 5).
    coop::net::SessionTick();
    coop::PerfLap(swperf::kNet);
    /* P7v (design-noworld-queue 4.1) - THE ONE DRAIN, FIRST CALL. SessionTick now POLLS AND ENQUEUES
       and dispatches only the handshake/plugin-state table; this is where what it just enqueued is
       applied, before ReplicateTick drives the puppets - which is the ordering HEAD has and which a
       single call from inside StoreTick would have cost a frame. */
    coop::InQueueDrain();
    coop::net::SessionCatchupApplyTick();   /* M7a2 fold 1 [m7a2f-ap4]: the catch-up's engine writes (sweep timeout, reverse catch-up) - right after the drain's applies */
    coop::PerfLap(swperf::kApply);
    coop::ReplicateTick();   // drives puppets every frame; sends on its own cadence
    coop::P071Tick();        // PROBE P071: last frame's placements, read one frame later
#ifdef SW_DEV_BUILD
    coop::P072Tick();        /* PROBE P072: drains the building layout ring (test build only, T-879 E) */
#endif
    coop::PerfLap(swperf::kRepl);
    coop::CombatTick();      // drains hits the AI worker thread queued (F095)
    coop::EffectTick();      /* T-327: the eater's MSG_EFFECT sends and stop rules, the owner's pairs, the queued answers */
    coop::CombatModeTick();  // P-15/F220: sends combat-mode EDGES for characters we own
    coop::PerfLap(swperf::kCombat);
    // M5: the transition watch has to run EVERY frame or it cannot see a state that lives
    // for less time than it takes to ask a question (T041's KO lasted <=2 s). The periodic
    // digest throttles itself inside.
    coop::SoakTick();
    coop::PerfLap(swperf::kSoak);
    coop::ZonesTick();       // M-A: loaded sectors (1 Hz), client -> host, host owner map
    coop::HandoffTick();     // M-D: squad handoffs (1 Hz)
    coop::PerfLap(swperf::kZones);
    coop::SnapshotTick();    /* snap1 (user decision 2026-09-26): an armed snapshot is taken at its world minute; its block is written 64 lines a tick */
    coop::WayOutTick();      /* T-1632: the running search for a trapped character's way out, at most about 1 ms a frame */
    TalkWaitStep();          /* P26 T718 (TEST): a pending playerteleport near / talksight wait for a character to load, every 500 ms */
    PeerTpWaitStep();        /* TEST: a pending playerteleport peer wait for a copy of the other player's character, every 500 ms */
    LentTpWaitStep();        /* T-1385 TEST-ONLY: a pending lentcopytp wait for a kept sleeping lent copy, every 500 ms */
    coop::StoreReportPauseStep();   /* T-1547 TEST-ONLY reportpause: the end line once its time is up */
#ifdef SW_DEV_BUILD
    CamFollowStep();         /* TEST-ONLY camfollow: the camera re-aimed at the followed character, every frame */
    FileHoldStep();          /* T-1280 TEST-ONLY filehold: a held file let go once its time is up */
    PanelShowStep();         /* T-1501 part 2 TEST-ONLY panelshow: the shown window closed and its line written once its time is up */
    GoalShowStep();          /* TEST-ONLY panelshow goal: the watch on a goal line ended once its time is up */
#endif
    /* E24.3 (review-p5o HIGH-3): THE DRAIN RUNS BEFORE THE LINK PUMP. StoreTick pumps the notebook link, and an
       inbound UNIQUE_STATE is APPLIED inside that pump - it writes the engine's state table. With the drain after
       it, a change a worker thread pushed in the previous frame was read AFTER the apply had already overwritten
       the map, so this game's own observation was silently replaced by the notebook's older answer and never
       published. Reading first costs nothing and removes the window entirely. */
    coop::PerfLap(swperf::kMisc);
    coop::WorldStateTick();    /* E5: drains the unique-NPC state changes the writers' detours queued */
    coop::PerfLap(swperf::kWState);
    coop::HostRunFrame();    /* above StoreTick, which reads the link: a stand-still that just ended is told before anything is answered */
    coop::StoreTick();       // P1 persistence (1 Hz inside)
    SaveAtLoadStep();        /* T-1027 TEST-ONLY saveatload: an armed launch's one save at its first IN_WORLD */
    coop::PerfLap(swperf::kStore);
    coop::TownVerTick();     /* stored town versions onto towns whose area is not loaded here; old-world seeds */
    coop::CampTick();        /* T-929: a drawn camp proposed (or answered here in single player); the camp pass's build results */
    coop::RelationsTick();   // P3 piece 2 (link-up snapshot; live changes; the queue drain)
    coop::PlayerFactionTick(); // a rename of my faction is a state change seen here (review-p3r H1)
    coop::TownGenTick();       // P4c: the main thread id, captured here
    coop::WorldGenTick();      /* P5c: the session flags the leaf gate reads off-thread */
    coop::PerfLap(swperf::kWorld);
    coop::ItemsTick();         /* E22a: drains the item moves the transfer detours queued, applies the ownership test and sends */
    coop::PerfLap(swperf::kItems);
    coop::DoorsTick();       /* E45: publishes the door changes the detours recorded and applies the holder's */
    coop::PerfLap(swperf::kDoors);
    coop::BuildTick();       /* build1-a: logs the construction events the detours queued (P082) */
    coop::PerfLap(swperf::kBuild);
    coop::SettingsTick();    /* settings1 S1: [SETTINGS]/[MODS] at the link-up and world-live edges (look only) */
    coop::TeamTick();        /* T-546: held RESTORE rows answered once the world is loaded; the table asked for after a world teardown */
    coop::PolicyKitTick();   /* T-942: another player's box / character judged teammate, friend or stranger again when anything it rests on changed */
    coop::CaptureTestTick();   /* P11 (test-only lever): nothing unless `capturetest` armed it */
    coop::PerfLap(swperf::kTeam);
    coop::WorldSyncTick();   // P033: adopts world characters, throttled; no-op when off
    coop::PerfLap(swperf::kWSync);

    coop::SpawnDeathRetryTick();   /* T-303: a copy whose SPAWN said dead and that did not die on arrival - retried every ~0.25 s */
    coop::TwinSleepTick();         /* a withdrawn save-born twin: taken, or its squad put to sleep - before the engine's main loop, never inside its faction update */
    coop::PerfLap(swperf::kSpawn);

    // M4 step 3 (F126): periodic authoritative state, each owned character once in statepace::kRoundMs.
    // Throttled here rather than inside StateTick so the cadence is visible at the call
    // site. Rides the same main-thread pump as everything else that touches the transport.
    // By the clock, not by drawn frames: the pace is the same at every frame rate. The last number of each StepDue sets the four apart in time,
    // so that they seldom share a frame.
    static statepace::StepClock s_stateClock, s_watchClock, s_statsClock, s_crimeClock;   /* zero-initialised statics: not started */
    const unsigned int paceNow = (unsigned int)::GetTickCount();
    coop::LimbEventDrainTick();   /* T-1442 step 2: an owned character's amputation (noted by the hook) -> STATE the next frame, every frame */
    coop::PerfLap(swperf::kState);
    coop::CrimeEventDrainTick();  /* T-1442 step 5: an owned character's crime (noted by the setCrime hook) -> MSG_CRIME the next frame; CrimeTick below the backstop */
    coop::PerfLap(swperf::kCrime);
    if (statepace::StepDue(&s_watchClock, paceNow, statepace::kWatchMs, 60))
    {
        coop::RestWatchTick();   // R3 (read-ragdoll): an owned body whose ragdoll settled (or moved > 20) -> STATE at once
        coop::LimbOwnWatchTick();   // an owned character's limb lost or robotic limb fitted -> STATE at once
    }
    if (statepace::StepDue(&s_stateClock, paceNow, statepace::kStepMs, 0)) coop::StateTick(s_stateClock.last);
    /* S1 (read-stats): the owner's stat values - changed ones, and each character every ~30 s; at most
       kStatsMaxPerTick (16) MSG_STATS per call, 128 owned characters read per call. */
    if (statepace::StepDue(&s_statsClock, paceNow, statepace::kStepMs, 120)) coop::StatsTick();
    coop::ResurrectTick();   /* T-556: this game's own dead are snapshotted here; a bring-back's look is finished here */
    coop::PerfLap(swperf::kState);
    /* crime3: the owner's crime sampler - a crime lives ~20 game s, so the owned characters are read four times a second
       (128 per call, at most 16 MSG_CRIME a call). */
    if (statepace::StepDue(&s_crimeClock, paceNow, statepace::kStepMs, 190)) coop::CrimeTick();
    coop::PerfLap(swperf::kCrime);

    if (++g_ticks % kPollInterval != 0)
        return;

    const std::string cmdPath = PathNextToDll(swnames::kCmdFile);

    // Cheap change detection: only read the file when its write time moves.
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!U8GetFileAttributesEx(cmdPath.c_str(), GetFileExInfoStandard, &fad))
        return;   // no command file - nothing to do

    unsigned long long writeTime =
        ((unsigned long long)fad.ftLastWriteTime.dwHighDateTime << 32) |
        fad.ftLastWriteTime.dwLowDateTime;

    static std::string s_pending;   // command awaiting execution (may span ticks)

    if (writeTime != g_lastWriteTime)
    {
        g_lastWriteTime = writeTime;
        std::ifstream f(U8W(cmdPath.c_str()).c_str());   /* the path is UTF-8: opened through the wide name */
        std::string line;
        if (f && std::getline(f, line))
        {
            std::string cmd = Trim(line);

            // F210 - OPTIONAL NONCE PREFIX: "<anything>|<command>". Everything up to the first
            // '|' is discarded.
            //
            // Why this exists: the latch below refuses to re-run a command whose text is
            // identical to the last one, which is right - the file is re-read whenever its
            // timestamp moves, and a command must not fire twice for one write. But it also
            // means an executor sending `report` TWICE IN A ROW gets silence the second time,
            // and T064 lost two minutes to exactly that before the executor diagnosed it.
            // Every test plan in this project sends `report` repeatedly.
            //
            // The harness now prefixes a unique token, so two identical commands are two
            // different lines and the duplicate case cannot arise. Fixing the possibility
            // rather than asking every future plan to remember to vary its text (lesson 11).
            // T067 CAUGHT MY OWN FIX NOT WORKING. The nonce was stripped BEFORE the
            // duplicate test, so the test still compared the bare command and two `report`s
            // in a row were still ignored - the workaround only ever appeared to work because
            // a different command happened to sit between them. It cost T067 180 seconds.
            //
            // The whole point of a nonce is that it is part of the identity of the write. So
            // the duplicate test now compares the RAW LINE, and the stripped text is used only
            // to decide what to execute.
            const std::string raw = cmd;

            std::string::size_type bar = cmd.find('|');
            if (bar != std::string::npos) cmd = Trim(cmd.substr(bar + 1));

            if (!cmd.empty() && raw != g_lastRaw)
            {
                s_pending  = cmd;
                g_lastRaw  = raw;
                g_deferrals = 0;
                g_saveTrying = false;   // F924: a new command starts its own 60 s
                DebugLog("[cmd] new command: " + CmdForLog(cmd));
            }
            else if (!cmd.empty())
            {
                // Say so rather than going quiet. A silent no-op is what cost T064 two minutes;
                // a line saying "I ignored this and why" costs nothing.
                DebugLog("[cmd] ignored duplicate of last RAW line: " + CmdForLog(raw)
                         + " (the harness must write a UNIQUE nonce before the bar)");
            }
        }
    }

    SaveWatchTick();   /* save2: a requested test save reported done */
    if (s_pending.empty())
        return;

    // Parse. Unknown commands fail permanently rather than retrying forever.
    std::istringstream is(s_pending);
    std::string verb;
    is >> verb;
    /* pp1 (player-path-plan section 0 item 6): the UI driver verbs do what a player's mouse does, so they do not mark this game
       as harness-driven - a player-path run must run the player's own host-left path. */
    if (coopui::CmdMarksHarness(verb) != 0) ++g_cmdVerbsRun;   /* mmo5: this game is harness-driven - the host-left fallback never exits it on its own; pp1b: nor do the read-only observation verbs (uidrive.h CmdIsObservationVerb) */

    bool finished = false;
    bool cmdChainB = false;   /* the verb chain is split in four parts - MSVC caps one if / else-if chain (C1061, blocks nested too deeply) */
    bool cmdChainC = false;
    bool cmdChainD = false;
    if (verb == "load")
    {
        /* PP5: a profile save folder is "<World> - Multiplayer - <Profile>" - it has spaces, so the whole rest of the
           line is the name (trimmed), not its first word. */
        std::string name;
        std::getline(is, name);
        name = Trim(name);
        if (name.empty())
        {
            DebugLog("[cmd] malformed: 'load' requires a save name");
            WriteStatus("error load missing-name");
            finished = true;
        }
        else
        {
            finished = DoLoad(name);
        }
    }
    else if (verb == "ownsave")   /* mmo1 TEST verb: ownsave <store name> | on | off | poke | flush (T-251: a player's own store opens by itself); TEST-ONLY (DEV build): ownsave damage <key|squad N> (one byte of the local record copy flipped); T-1580 piece 9 TEST-ONLY (DEV build): ownsave settings show | ai <11 digits> | ai flip | formation <0-255> (store.cpp OwnSetTestCommand) */
    {
        std::string arg, st;
        is >> arg;
        {   /* mmo3: `ownsave poke money <n>` - any further words join the argument, one space apart */
            std::string more;
            while (is >> more) arg += " " + more;
        }
        coop::OwnSaveCommand(arg, &st);
        WriteStatus(st);
        finished = true;
    }
    else if (verb == "ownrec")   /* T-885 piece 1 TEST-ONLY: ownrec compare (each key: local W, the W / R the world server confirmed) | ownrec hold on|off (nothing sent while on; local writes go on) | ownrec droplist on|off (T-1578 group D: a take's index ask dropped while on) */
    {
        std::string arg, more, st;
        while (is >> more) arg += (arg.empty() ? "" : " ") + more;
        coop::OwnUpCommand(arg, &st);
        WriteStatus(st);
        finished = true;
    }
    else if (verb == "save")   /* save2 */
    {
        std::string name;
        is >> name;
        if (name.empty()) { DebugLog("[cmd] malformed: 'save' requires a slot name"); WriteStatus("error save missing-name"); finished = true; }
        else finished = DoSave(name);
    }
    else if (verb == "saveatload")   /* T-1027 TEST-ONLY: saveatload arm|disarm|status - one save at the NEXT launch's first IN_WORLD */
    {
        std::string arg;
        is >> arg;
        SaveAtLoadArmCmd(arg);
        finished = true;
    }
    else if (verb == "handkey")   /* owner 204 TEST-ONLY: handkey save|load - what F5 / F9 do (F010: the harness cannot press a key); handkey import <save folder> (DEV build) */
    {
        std::string which;
        is >> which;
        if (which == "import")   /* handkey import <save folder>: the request Kenshi's import window posts (another mod may open it in a world) */
        {
#ifdef SW_DEV_BUILD
            std::string save;
            std::getline(is, save);
            while (!save.empty() && (save[0] == ' ' || save[0] == '\t')) save.erase(0, 1);
            while (!save.empty() && (save[save.size() - 1] == ' ' || save[save.size() - 1] == '\r')) save.erase(save.size() - 1);
            const int r = !coop::GameplayRunning() ? -5 : coop::StoreHandImport(SaveManager::getSingleton(), save);
            const char* const why = r == 1 ? "posted - the save-request pump decides it" : r == 0 ? "not posted: a save request is pending" : r == -1 ? "FAILED: SaveManager::getSingleton() is null"
                                    : r == -2 ? "not posted: the SaveManager::load hook is not installed" : r == -3 ? "FAILED: the request could not be posted"
                                    : r == -4 ? "not posted: that save folder has no quick.save" : "not posted: no world is running";
            DebugLog("[cmd] handkey import '" + save + "': " + why);
            WriteStatus(std::string(r == 1 ? "ok handkey import " : "error handkey import ") + save);
#else
            WriteStatus("error handkey import: TEST-ONLY lever - the test build only");
#endif
        }
        else if (which != "save" && which != "load") { DebugLog("[cmd] malformed: 'handkey' requires save, load or import <save folder>"); WriteStatus("error handkey bad-arg " + which); }
        else if (!coop::GameplayRunning()) { DebugLog("[cmd] handkey " + which + " not sent: no world is running (the keys act in a world)"); WriteStatus("error handkey no-world " + which); }
        else
        {
            SaveManager* sm = SaveManager::getSingleton();
            const int r = coop::StoreHandKey(sm, which == "load" ? 1 : 0);
            if (r == 1 || r == 2 || r == 3)
            {
                /* T-906 (T1349): r says what our hook did with the call (store.h StoreHandKey) - log only; the status is unchanged */
                const std::string call = "SaveManager::" + which + "(\"quicksave\"" + (which == "save" ? std::string(", 0") : std::string()) + ")";
                if (r == 1) DebugLog("[cmd] handkey " + which + ": the engine's " + call + " was called through its hook, as the key calls it");
                else if (r == 2) DebugLog("[cmd] handkey " + which + ": " + call + " was asked through its hook, as the key asks it - REFUSED by the multiplayer rule (hand "
                                          + which + " refused in a multiplayer world); the engine's " + which + " was NOT called");
                else DebugLog("[cmd] handkey " + which + ": " + call + " was asked through its hook, as the key asks it - REFUSED by the save-folder redirect; the engine's save was NOT called");
                WriteStatus("ok handkey " + which);
            }
            else if (r == -2) { ErrorLog("[cmd] handkey " + which + " REFUSED: the SaveManager::" + which + " hook is not installed in this build - not called"); WriteStatus("error handkey no-hook " + which); }
            else { ErrorLog("[cmd] handkey " + which + " FAILED: SaveManager::getSingleton() is null"); WriteStatus("error handkey no-savemanager " + which); }
        }
        finished = true;
    }
    else if (verb == "suppress")
    {
        coop::ArmSuppression();
        WriteStatus("ok suppress armed");
        finished = true;
    }
    else if (verb == "watch")
    {
        coop::ArmWatch();
        WriteStatus("ok watch armed");
        finished = true;
    }
    else if (verb == "watchplayer")
    {
        // AUD 2026-09-17: a MANUAL re-capture. The mod arms its own watch whenever the configured role is
        // host or client and no player load centre is held, so a session no longer needs this verb; it is
        // kept for a single-role game and for forcing a fresh capture by hand.
        // watchplayer squad <n>   TEST-ONLY (DEV build): member n (1 = first) of the captured character's squad becomes the captured
        // character at once - the one `playerteleport`, `moveorder` and `waytest <label> watched` act on. One [cmd] line.
        std::string form; is >> form;
        if (form.empty())
        {
            coop::ArmWatchPlayer();
            WriteStatus("ok watchplayer armed");
        }
        else
        {
#ifdef SW_DEV_BUILD
            int n = 0; coop::SquadView sv;
            ::Character* const now = coop::GetTarget();
            const bool asked = form == "squad" && (is >> n) && n >= 1;
            const bool read = asked && now != 0 && coop::ReadSquadOf(now, &sv) == 1;
            ::Character* const pick = (read && n <= sv.stored) ? sv.members[n - 1] : 0;
            const bool ok = pick != 0 && coop::WatchCharacter(pick);
            std::ostringstream ws;
            ws << "[cmd] watchplayer squad n=" << n << " count=" << (read ? sv.count : -1) << " uid=" << (pick != 0 ? coop::FindSpawnedUid(pick) : 0u) << " watched=" << (ok ? 1 : 0);
            DebugLog(ws.str());
            WriteStatus(ok ? "ok watchplayer squad" : (asked ? "error watchplayer squad: no such living member of the captured character's squad" : "error watchplayer: usage watchplayer [squad <n>]"));
#else
            WriteStatus("error watchplayer squad: TEST-ONLY lever - the test build only");
#endif
        }
        finished = true;
    }
    else if (verb == "on")
    {
        coop::SetSuppress(true);
        WriteStatus("ok decision-suppression on");
        finished = true;
    }
    else if (verb == "off")
    {
        coop::SetSuppress(false);
        WriteStatus("ok decision-suppression off");
        finished = true;
    }
    else if (verb == "freeze")
    {
        coop::SetFreeze(true);
        WriteStatus("ok locomotion-freeze on");
        finished = true;
    }
    else if (verb == "unfreeze")
    {
        coop::SetFreeze(false);
        WriteStatus("ok locomotion-freeze off");
        finished = true;
    }
    else if (verb == "move")
    {
        double dx = 0, dz = 0;
        is >> dx >> dz;
        bool ok = coop::MoveTarget((float)dx, (float)dz);
        WriteStatus(ok ? "ok move" : "error move");
        finished = true;
    }
    else if (verb == "playerorder")
    {
        // playerorder <medicUid> <patientUid> [25|60]   TEST-ONLY. This game's own character <medicUid> is given the player's own
        // treatment order on <patientUid> (default 60, robot repair; 25 = first aid) through the entry a player's right-click on a
        // patient reaches (medical.cpp PlayerOrderLever), after a guarded read of the patient's needs, the medic's kits and the
        // treatment score the medic's AI keeps or drops the order by. No decision pass is forced and no gate is opened. The patient
        // may be a copy. One [HEAL] playerorder line.
        unsigned int medicUid = 0, patientUid = 0; int task = 60;
        is >> medicUid >> patientUid;
        int t = 0; if (is >> t) task = t;
        const bool ok = coop::PlayerOrderLever(medicUid, patientUid, task);
        WriteStatus(ok ? "ok playerorder" : "error playerorder");
        finished = true;
    }
    else if (verb == "moveorder")
    {
        // moveorder <dx> <dz>   TEST-ONLY. The captured player character (the one `move` walks) gets the game's own
        // 'Move order' task (type 29) at its position + (dx, dz): the entry a player's click-to-move leaves in a character's
        // order list, put there through the engine's order-injection point (InjectOrder -> OrdersReceiver::issueOrder with
        // the old orders cleared, no shift-queue and no subject). `move` only writes a walk target, so the character's task
        // stays 'Aimless' and nothing that keys on the owner's Move order (the other game ending its copy's path at the
        // order's goal) ever sees one; this verb gives that code a real order to work from.
        // moveorder <dx> <dz> squad   TEST-ONLY. The same order for the captured character AND every other living member of
        // its squad (the squad reader ReadSquadOf: Character+0x658 -> the ActivePlatoon's member array), each to its OWN
        // position + (dx, dz), as a box-selected group's click-to-move gives each selected character its own Move order.
        // One `[cmd] moveorder uid=` line per character, then `[cmd] moveorder squad members= ordered=`.
        // moveorder abs <x> <z> <y>   TEST-ONLY (T-424). The same order for the captured character alone, at the absolute
        // point (x, z) at height y - a goal on another floor, so a player can be walked up or down stairs. Its line adds
        // ` abs=1 y=`.
        // moveorder abs <x> <z> ground   TEST-ONLY (T-578 P356). The same, at the terrain's height at (x, z) - found as
        // `playerteleport ... ground` finds it (GroundTerrainHeightAt); refused, nothing ordered, when no terrain answers
        // there. Its line adds ` ground=1` after the chosen y.
        const int kMoveOrderTask = 29;   // 'Move order' (.modding/03-systems/taskdata-table.md)
        double dx = 0, dz = 0, absY = 0;
        std::string first;
        is >> first;
        const bool absGoal = (first == "abs");
        bool groundY = false; int groundRead = 1;
        if (absGoal)
        {
            is >> dx >> dz;
            std::string ytok; is >> ytok;
            if (ytok == "ground") { groundY = true; float th = 0.0f; groundRead = coop::GroundTerrainHeightAt((float)dx, (float)dz, &th); absY = th; }
            else { std::istringstream ys(ytok); ys.imbue(std::locale::classic()); ys >> absY; }
        }
        else { std::istringstream fs(first); fs.imbue(std::locale::classic()); fs >> dx; is >> dz; }
        // moveorder <dx> <dz> [squad] name <Name>   TEST-ONLY (T-478 T1998, owner 1464 a). The same order, but for the loaded
        // character on THIS game whose name keys as <Name> (coopsay::TalkPersonKey; the name runs to the end of the line;
        // `<Name>#<k>` = the k-th nearest), nearest at any distance to this game's first own player character (speech.cpp
        // LeverNearestNamed, kLeverPickAny) - an NPC such as a captor - and with `squad` every other living member of its squad,
        // each to its own position + (dx, dz). Refused unless this game drives that character (net::IsUidMine): another game's
        // copy is never ordered. The pick is logged ([cmd] moveorder name), then the same lines.
        std::string mode;
        if (!absGoal) is >> mode;
        const bool squad = (mode == "squad");
        std::string nameWord = mode;
        if (squad) is >> nameWord;
        const bool byName = !absGoal && (nameWord == "name");
        ::Character* c = 0;
        bool nameRefused = false;
        if (byName)
        {
            std::string words, w;
            while (is >> w) { if (!words.empty()) words += " "; words += w; }
            const std::string nameKey = coopsay::TalkPersonKey(words);
            unsigned int nu = 0; float nd = -1.0f; std::string nn, why;
            ::Character* nc = nameKey.empty() ? 0 : coop::LeverNearestNamed(nameKey, coop::kLeverPickAny, 0, 1.0e30f, &nu, &nd, &nn, &why);
            if (nameKey.empty()) why = "usage: moveorder <dx> <dz> [squad] name <Name>   ('_' = a space)";
            else if (nc != 0 && nu == 0) why = "the nearest such character ('" + nn + "') has no uid on this game";
            else if (nc != 0 && !net::IsUidMine(nu)) why = "the nearest such character ('" + nn + "') is not driven by this game";
            std::ostringstream pk;
            pk << "[cmd] moveorder name '" << nameKey << "'";
            if (nc != 0 && why.empty())
            {
                c = nc;
                pk << " -> uid=" << nu << " '" << nn << "' dist=" << (int)nd << " (nearest to this game's first own player character)";
            }
            else { nameRefused = true; pk << " refused: " << why; }
            DebugLog(pk.str());
        }
        else c = coop::GetTarget();
        if (groundY && groundRead != 1)   /* no ground height there: nothing is ordered (the refused-pick path, its own line) */
        {
            std::ostringstream gr; gr.imbue(std::locale::classic());
            gr << "[cmd] moveorder ground REFUSED at " << dx << "," << dz << (groundRead == 0 ? " (no terrain there)" : " (no terrain row, or the read faulted)");
            DebugLog(gr.str());
            c = 0; nameRefused = true;
        }
        std::vector< ::Character*> who;
        int squadCount = -1, dead = 0, deadUnread = 0;
        if (c == 0) { if (!nameRefused) DebugLog("[cmd] moveorder: no target captured"); }   /* T1998: a refused name pick has no character - nothing is ordered */
        else
        {
            who.push_back(c);
            if (squad)
            {
                coop::SquadView sv;
                if (coop::ReadSquadOf(c, &sv) == 1)
                {
                    squadCount = sv.count;
                    for (int i = 0; i < sv.stored; ++i)
                    {
                        ::Character* m = sv.members[i];
                        if (m == 0 || m == c) continue;
                        const int d = coop::StoreIsDeadPod(m);
                        if (d == 1) { ++dead; continue; }
                        if (d != 0) { ++deadUnread; continue; }   // unreadable: not ordered
                        who.push_back(m);
                    }
                }
            }
        }
        int ordered = 0;
        for (size_t i = 0; i < who.size(); ++i)
        {
            ::Character* m = who[i];
            Ogre::Vector3 p = m->worldPosition();
            const Ogre::Vector3 goal = absGoal ? Ogre::Vector3((float)dx, (float)absY, (float)dz)
                                               : Ogre::Vector3(p.x + (float)dx, p.y, p.z + (float)dz);
            const unsigned int uid = coop::FindSpawnedUid(m);
            const bool ok = coop::InjectOrder(m, kMoveOrderTask, 0, goal);   // a gated puppet also gets its one decision pass; an owned character adopts it on its own next pass
            if (ok) ++ordered;
            std::stringstream ss;
            ss.imbue(std::locale::classic());
            ss.setf(std::ios::fixed); ss.precision(1);
            ss << "[cmd] moveorder uid=" << uid << " to=" << goal.x << "," << goal.z << " task=" << kMoveOrderTask << " ok=" << (ok ? 1 : 0);
            if (absGoal) ss << " abs=1 y=" << goal.y << (groundY ? " ground=1" : "");
            DebugLog(ss.str());
        }
        if (c == 0 && !squad) DebugLog("[cmd] moveorder uid=0 to=0.0,0.0 task=29 ok=0");
        if (squad)
        {
            std::stringstream ss;
            ss << "[cmd] moveorder squad members=" << who.size() << " ordered=" << ordered << " squadCount=" << squadCount
               << " dead=" << dead << " deadUnread=" << deadUnread;
            DebugLog(ss.str());
        }
        const bool ok = !who.empty() && ordered == (int)who.size();
        WriteStatus(ok ? "ok moveorder" : "error moveorder");
        finished = true;
    }
    else if (verb == "drive")
    {
        double dx = 0, dz = 0; int frames = 600;
        is >> dx >> dz;
        if (!(is >> frames)) frames = 600;
        bool ok = coop::DriveTarget((float)dx, (float)dz, frames);
        WriteStatus(ok ? "ok drive" : "error drive");
        finished = true;
    }
    else if (verb == "report")
    {
        ReportEverythingForReport();   /* the set a bug report writes, [OWNSAVE] (mmo1) among them - one list for both (T-1401 fold, F1161) */
        WriteStatus("ok report");
        finished = true;
    }
    else if (verb == "relation")   /* P079 (rel2): read-only - one faction's standing with this game's player and with the peer */
    {
        std::string sid, sid2;
        is >> sid;
        std::string kind, rest;
        if (sid == "change") is >> kind;   /* TEST-ONLY `relation change crime|war|peace <faction>`; `relation of <faction>` - a name may hold spaces */
        if (sid == "change" || sid == "of")
        {
            std::getline(is, rest);
            while (!rest.empty() && (rest[0] == ' ' || rest[0] == '\t')) rest.erase(0, 1);
            while (!rest.empty() && (rest[rest.size() - 1] == ' ' || rest[rest.size() - 1] == '\r' || rest[rest.size() - 1] == '\n')) rest.erase(rest.size() - 1);
        }
        else is >> sid2;   /* ally1: a second token makes it the pair readout `relation <a> <b>` (@me, @peer or a stringID) */
        if (sid == "change") WriteStatus(coop::RelationChangeLever(kind, rest));
        else if (sid == "of") WriteStatus(coop::RelationOfProbe(rest));
        else if (sid.empty()) { DebugLog("[cmd] malformed: 'relation' requires a faction stringID"); WriteStatus("error relation missing-sid"); }
        else if (!sid2.empty()) WriteStatus(coop::RelationPairProbe(sid, sid2));
        else WriteStatus(coop::RelationProbe(sid));
        finished = true;
    }
    else if (verb == "ally")   /* ally1 (T343): ally on|off - MY "mine -> stand-in" relation through the engine's setRelation; the relations forward carries it */
    {
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error ally usage"); }
        else WriteStatus(coop::AllySet(mode == "on"));
        finished = true;
    }
    else if (verb == "team")   /* T-546 step 3 TEST-ONLY: team invite <slot> | accept | decline | leave | remove <slot> | disband | show - team.cpp TeamCommand; [TEAM] lines */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::TeamCommand(rest));
        finished = true;
    }
    else if (verb == "worldrel")   /* par24 TEST-ONLY: worldrel [set <a> <b> <value> | test | get <a> <b>] - one world-vs-world standing moved on THIS game (it travels via the notebook) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::WorldRelCommand(rest));
        finished = true;
    }
#ifdef SW_DEV_BUILD
    else if (verb == "globaltrust")   /* T-1580 TEST-ONLY (DEV build): globaltrust set <value> | get - this player's faction's global trust, before and after; set marks the pp.faction record due (relations.cpp GlobalTrustCommand) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::GlobalTrustCommand(rest));
        finished = true;
    }
#endif
    else if (verb == "livemove")   /* M5b proof: livemove <n> - this game's next n MOVEs go THROUGH THE NOTEBOOK (LIVE WORLD) instead of the session link; 0 stops */
    {
        long long n = -1; is >> n;
        if (n < 0 || n > 600) { DebugLog("[cmd] malformed: 'livemove' requires a count 0..600"); WriteStatus("error livemove usage"); }
        else { coop::net::SessionMoveViaLive((int)n); WriteStatus("ok livemove"); }
        finished = true;
    }
    else if (verb == "pumpcap")   /* TEST-ONLY: pumpcap <n> - each world-server intake call (PumpLink) handles at most n messages and ignores its 2 ms budget, to push a bench crowd past the limit; 0 restores the normal rule */
    {
        long long n = -1; is >> n;
        if (n < 0 || n > 100000) { DebugLog("[cmd] malformed: 'pumpcap' requires a count 0..100000"); WriteStatus("error pumpcap usage"); }
        else { coop::StorePumpCapSet((int)n); std::ostringstream o; o << "[cmd] pumpcap n=" << n; DebugLog(o.str()); WriteStatus("ok pumpcap"); }
        finished = true;
    }
    else if (verb == "liveprobe")   /* M6 TEST-ONLY: one LIVE AREA probe for this game's player sector - only the games with that sector loaded or one ring from it receive it */
    {
        WriteStatus(coop::StoreLiveProbe());
        finished = true;
    }
    else if (verb == "playerstab")   /* T-545 TEST-ONLY: playerstab [faction | open | select <slot> | stance ally|neutral|hostile | confirm | cancel] - the PLAYERS tab's own controls, fired as a click */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::PlayersTabCommand(rest));
        finished = true;
    }
    else if (verb == "admintest")
    {
        // admintest setpw sample | makeadmin <slot> | removeadmin <slot> | type login right|login wrong|logout|kick <slot>|ban <slot>
        //      |ban nobody|unban <slot>|stop   - TEST-ONLY (admin.cpp AdminTestCommand, the forms admincmd.h TestParse): the admin
        // password set to a fixed made-up sample through the MULTIPLAYER window's DONE road, the PLAYERS tab's MAKE / REMOVE ADMIN
        // road, or one fixed command line through the road a typed '/' chat line takes. No free text; the password is never logged.
        // T-1205: admintest typeline <words> - ANY line through that same road (AdminTyped, as the chat box's Enter), name:<uid> /
        // player:<slot> / q:<text> / hash:<text> words filled in (admincmd.h LineWordOf); the line is logged, a /login line's is not.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::AdminTestCommand(rest));
        finished = true;
    }
    else if (verb == "relate")   /* relate1: relate <target> ally|neutral|hostile - towards another player's stand-in only; `ally on|off` is the alias */
    {
        std::string target, level; is >> target >> level;
        if (target.empty() || level.empty()) { DebugLog("[cmd] malformed: 'relate' requires <target> ally|neutral|hostile"); WriteStatus("error relate usage"); }
        else WriteStatus(coop::RelateSet(target, level));
        finished = true;
    }
    // P031. Deliberately its OWN verb rather than part of `report`, and the trade-off is
    // recorded because it cuts against F125/F177 ("a probe reachable from one command is a
    // probe that will be missing from the run that needed it"). The roster emits one line per
    // character - about 130 - so folding it into `report` would multiply every log in the
    // project by roughly six, including runs that have nothing to do with world population, and
    // an unreadable log is its own way of losing evidence. Any test plan touching P-16 must
    // call `roster` at the same points it calls `report`.
    // P032. `worldgen off` makes the three gated entry points refuse. It does NOT remove characters
    // that already exist, and the log line says so - a command whose name suggests more than it
    // does is how a reader concludes the mechanism failed when it was never asked to do that.
    // AUD 2026-09-17: LEAF is the default on every game (decision 48), so this verb is only needed for a
    // control run - `worldgen on` for the ungated arm, `worldgen off` for all four hooks.
    else if (verb == "worldgen")
    {
        // Validated STRICTLY, as every on|off toggle here now is (AUD 2026-09-17 made the last four strict).
        // This one suppresses world generation: a typo silently meaning "on" would leave a run
        // measuring the ungated arm while its report claimed the gate was active.
        std::string mode; is >> mode;
        if (mode == "on" || mode == "off" || mode == "leaf")
        {
            coop::SetWorldGenMode(mode == "on" ? 1 : (mode == "leaf" ? 2 : 0));
            WriteStatus("ok worldgen " + mode);
        }
        else
        {
            ErrorLog("[WORLDGEN] worldgen: expected 'on', 'off' or 'leaf', got '" + mode
                     + "' - REFUSED, the switch is unchanged");
            WriteStatus("error worldgen needs on|off|leaf");
        }
        finished = true;
    }
    // P033. `worldsync once <n>` is the lever a run should use first: it measures 10 characters
    // before risking 130. `off` stops FURTHER adoption and deliberately does not undo any - the
    // log line says so, because a command that sounds like a rollback and is not is how a reader
    // concludes a mechanism failed when it was never asked to reverse anything.
    else if (verb == "worldsync")
    {
        std::string mode; is >> mode;
        int budget = 0;
        if (mode == "once") { if (!(is >> budget) || budget <= 0) budget = 0; }
        if (mode == "on" || mode == "off" || (mode == "once" && budget > 0))
        {
            coop::SetWorldSync(mode == "on" ? 1 : (mode == "once" ? 2 : 0), budget);
            WriteStatus("ok worldsync " + mode);
        }
        else
        {
            ErrorLog("[ADOPT] worldsync: expected 'on', 'off' or 'once <n>' with n>0, got '"
                     + mode + "' - REFUSED, the switch is unchanged");
            WriteStatus("error worldsync needs on|off|once <n>");
        }
        finished = true;
    }
    // P033. `worldradius <units>` - 0 means unbounded. Its own verb rather than an argument to
    // `worldsync` so a run can change it between sweeps without restarting adoption.
    else if (verb == "worldradius")
    {
        double r = -1.0;
        if (is >> r && r >= 0.0)
        {
            coop::SetWorldRadius((float)r);
            WriteStatus("ok worldradius");
        }
        else
        {
            ErrorLog("[ADOPT] worldradius: expected a number >= 0 (0 = unbounded) - REFUSED,"
                     " the radius is unchanged");
            WriteStatus("error worldradius needs a number >= 0");
        }
        finished = true;
    }
    // T-772 T1544 (TEST-ONLY). `areaquiet <x>,<y> on|off` - while on, this game leaves that one area out of its AREAS report
    // (zones.cpp ZonesTick): the area stays loaded here and the people this game runs there stay its own, but the world server
    // counts the area loaded on a game only from its reports, so while on, the other games send this game no people there
    // (T-850 T2186). And once this game has been silent on it past the world server's grace, another game that reports the area becomes
    // its holder - the split town (a keeper run by the game that does not hold its area) on demand. `off` reports it again; it
    // does not take the area back (a held area moves only when its holder goes silent). Validated strictly, as every on|off here.

    // (zones.cpp ZonesTick) and changes nothing else: the area stays loaded here and the people this game runs there stay its
    // own, so at this game's next report another game whose latest report lists the area becomes its holder at once (T-1285; with
    // no such game this game keeps it) - the split town (a keeper run by the game that does not hold its area) on demand. `off`
    // reports it again; it does not take the area back (a held area stays while its holder lists it). Validated strictly, as every on|off here.
    else if (verb == "areaquiet")
    {
        std::string at, mode; is >> at >> mode;
        const size_t comma = at.find(',');
        const bool atOk = comma != std::string::npos && comma > 0 && comma + 1 < at.size() && at.find(',', comma + 1) == std::string::npos
                          && at.find_first_not_of("0123456789,") == std::string::npos;
        if (!atOk || (mode != "on" && mode != "off"))
        {
            ErrorLog("[cmd] areaquiet: expected '<x>,<y> on|off', got '" + at + " " + mode + "' - REFUSED, nothing changed");
            WriteStatus("error areaquiet needs <x>,<y> on|off");
        }
        else WriteStatus(ZonesAreaQuietCommand(std::atoi(at.substr(0, comma).c_str()), std::atoi(at.substr(comma + 1).c_str()), mode == "on" ? 1 : 0));
        finished = true;
    }
    // T-1100 (TEST-ONLY). `areamaphold <x>,<y> <secs>` - for secs seconds (1-600) every area map this game applies keeps that area's
    // present holder view (zones.cpp ApplyRelayAreaMap), so a hand-over the world server made is learnt late on this game; 0 ends the
    // hold at the next map. One [ZONES] line when armed and one when released; areaMapHold[...] on the [ZONES] REPORT. Validated strictly.
    else if (verb == "areamaphold")
    {
        std::string at, secs; is >> at >> secs;
        const size_t comma = at.find(',');
        const bool atOk = comma != std::string::npos && comma > 0 && comma + 1 < at.size() && at.find(',', comma + 1) == std::string::npos
                          && at.find_first_not_of("0123456789,") == std::string::npos;
        const bool secsOk = !secs.empty() && secs.size() <= 3 && secs.find_first_not_of("0123456789") == std::string::npos && std::atoi(secs.c_str()) <= 600;
        if (!atOk || !secsOk)
        {
            ErrorLog("[cmd] areamaphold: expected '<x>,<y> <secs 0-600>', got '" + at + " " + secs + "' - REFUSED, nothing changed");
            WriteStatus("error areamaphold needs <x>,<y> <secs 0-600>");
        }
        else WriteStatus(ZonesAreaMapHoldCommand(std::atoi(at.substr(0, comma).c_str()), std::atoi(at.substr(comma + 1).c_str()), std::atoi(secs.c_str())));
        finished = true;
    }
    // F305. `drivespeed <n>` - the MAGNITUDE of a puppet drive. -2 IS THE DEFAULT since AUD 2026-09-17:
    // each puppet is driven at the authority's own STREAMED desiredSpeed (-3 = its streamed velocity).
    // `drivespeed 0` is the control - it leaves the engine's own `desiredSpeed` alone; -1 = each puppet
    // uses its own speedCap; >0 = force that value.
    // Negative values are legal here, unlike `worldradius`, because they are real modes.
    else if (verb == "catchup2")   /* walk1: catchup2 on|off - the proportional, signed catch-up (default on) */
    {
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") WriteStatus("error catchup2 usage: catchup2 on|off");
        else { coop::SetCatchup2(mode == "on"); WriteStatus("ok catchup2 " + mode); }
        finished = true;
    }
    else if (verb == "runboost")   /* T-189 runboost (H051): runboost on|off - TEST-ONLY A/B lever; default on */
    {
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") WriteStatus("error runboost usage: runboost on|off");
        else { coop::SetRunBoost(mode == "on"); WriteStatus("ok runboost " + mode); }
        finished = true;
    }
    else if (verb == "drivespeed")
    {
        double v = 0.0;
        if (is >> v)
        {
            coop::SetDriveSpeed((float)v);
            WriteStatus("ok drivespeed");
        }
        else
        {
            ErrorLog("[PUPPET] drivespeed: expected a number (0 = do not touch desiredSpeed,"
                     " -1 = use each puppet's own maxSpeed, >0 = force) - REFUSED,"
                     " the drive speed is unchanged");
            WriteStatus("error drivespeed needs a number");
        }
        finished = true;
    }
    // P037 / F315. `catchup on|off` - place a puppet that cannot walk to its target.
    else if (verb == "catchup")
    {
        std::string mode;
        if ((is >> mode) && (mode == "on" || mode == "off"))
        {
            coop::SetCatchup(mode == "on");
            WriteStatus("ok catchup " + mode);
        }
        else
        {
            ErrorLog("[PUPPET] catchup: expected 'on' or 'off', got '" + mode
                     + "' - REFUSED, the switch is unchanged");
            WriteStatus("error catchup needs on|off");
        }
        finished = true;
    }
    // T-573 TEST-ONLY. `giveup <uid>` (0 = every copy) - mark copies given up as three failed placements would, so a run
    // can watch a given-up copy wait and be tried again ([PUPPET] catch-up RE-ARMED).
    else if (verb == "giveup")
    {
        unsigned int uid = 0;
        if (is >> uid)
        {
            const int n = coop::ForceCatchupGiveUp(uid);
            WriteStatus(n > 0 ? "ok giveup" : "error giveup: no copy to mark (unknown uid, or already given up)");
        }
        else
        {
            ErrorLog("[PUPPET] giveup: expected a uid (0 = every copy) - REFUSED, nothing is marked");
            WriteStatus("error giveup needs a uid (0 = every copy)");
        }
        finished = true;
    }
    // T-986 floorplace TEST-ONLY. `floorplace <uid|name:<Name>|spawned:<T>> <floor -1..3> [dx dz]` - on the game holding a COPY:
    // place it at its owner's last known point (+ the offset) through the engine's teleport with that floor argument and read
    // it back the same frame, two frames later and ~1 s later, its drive held meanwhile ([FLOORPLACE] lines; replicate.cpp
    // FloorPlaceLever). This game's own characters are refused (spawned:<T> names this game's own character first).
    else if (verb == "floorplace")
    {
        std::string arg;
        int fl = -2;
        float dx = 0.0f, dz = 0.0f;
        bool okArgs = false;
        if (is >> arg >> fl) okArgs = true;
        if (okArgs && (is >> dx)) { if (!(is >> dz)) okArgs = false; }
        unsigned int uid = 0;
        std::string lab;
        int nr = 0;
        if (okArgs)
        {
            nr = coop::LeverNameUid(arg, &uid, &lab);
            if (nr == 0) uid = (unsigned int)strtoul(arg.c_str(), 0, 10);
        }
        if (!okArgs || nr < 0 || uid == 0)
        {
            const std::string why = nr < 0 ? lab : std::string("usage floorplace <uid|name:<Name>|spawned:<T>> <floor -1..3> [dx dz]");
            ErrorLog("[FLOORPLACE] REFUSED: " + why);
            WriteStatus("error floorplace: " + why);
        }
        else
        {
            const std::string r = coop::FloorPlaceLever(uid, fl, dx, dz);
            if (r.compare(0, 5, "error") == 0) ErrorLog("[FLOORPLACE] " + r);
            WriteStatus(r + (nr > 0 ? " (" + lab + ")" : std::string()));
        }
        finished = true;
    }
    else if (verb == "roster")
    {
        /* P8a: `roster` is unchanged.  `roster full [<page>]` is the per-character listing build/read-roster-t236.md
           section 4c asks for - uid, mine, puppet, squad, squadType, town, building, sector, spawnCause and the
           adoption gate - paged at 64 rows like boxlist, with `page=N of N` as the stop signal.  The argument is
           taken off the WHOLE rest of the line for the same reason boxlist's now is (F627). */
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        if (rest.empty()) { coop::WorldRoster(); WriteStatus("ok roster"); }
        else
        {
            std::string mode(rest), pg;
            const size_t sp = rest.find(' ');
            if (sp != std::string::npos) { mode = rest.substr(0, sp); pg = Trim(rest.substr(sp + 1)); }
            if (mode != "full") WriteStatus("error roster: usage roster | roster full [<page>]");
            else
            {
                int page = 1;
                if (!pg.empty())
                {
                    bool digits = true;
                    for (size_t i = 0; i < pg.size(); ++i) if (pg[i] < '0' || pg[i] > '9') digits = false;
                    page = digits ? atoi(pg.c_str()) : -1;
                    if (page < 1 || page > 4096) page = -1;
                }
                if (page < 0) WriteStatus("error roster full: <page> must be 1..4096");
                else { coop::WorldRosterFull(page); WriteStatus("ok roster full"); }
            }
        }
        finished = true;
    }
    // --- M0 networking. The backend is ALWAYS named explicitly by the player;
    // there is no default and no fallback (ratified amendment 2026-08-05).
    else if (verb == "host")
    {
        std::string backend; int port = 0;
        is >> backend >> port;
        if (backend.empty() || port <= 0 || port > 65535)
        {
            DebugLog("[cmd] usage: host <direct|steam> <port>");
            WriteStatus("error host usage");
        }
        else
        {
            bool ok = coop::net::SessionHost(backend, (unsigned short)port);
            /* DECISION 48 (P8a): there is nothing to clear.  Hosting a session says nothing about who may generate
               a town - the area map does - so the town-generation client declaration and its five call sites are gone. */
            if (ok) coop::ConfigSetRole(coop::kRoleHost, "the `host` verb");   /* E38: the file is a default, not a lock (decision 43) */
            WriteStatus(ok ? "ok host" : "error host");
        }
        finished = true;
    }
    else if (verb == "join")
    {
        std::string backend, addr; int port = 0;
        is >> backend >> addr >> port;
        if (backend.empty() || addr.empty() || port <= 0 || port > 65535)
        {
            DebugLog("[cmd] usage: join <direct|steam> <address> <port>");
            WriteStatus("error join usage");
        }
        else
        {
            /* the world server is every game's one door: `join` rings it at <address> <port> (the backend word is read, not used). The
               role first: the HELLO names the world road, and leaving role=single makes the store read its record index. */
            coop::ConfigSetRole(coop::kRoleClient, "the `join` verb");
            const bool ok = coop::SetStoreServer(addr, (unsigned short)port);
            WriteStatus(ok ? "ok join" : "error join");
        }
        finished = true;
    }
    else if (verb == "hostpw" || verb == "joinpw")   /* TEST-ONLY: hostpw <text>|none - the password this game hosts with; joinpw <text>|none - the
                                                        password for this join (what the HOST and PASSWORD boxes will set). The text is never logged. */
    {
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        const std::string pw = rest == "none" ? std::string() : rest;
        if (verb == "hostpw") coop::SetHostPassword(pw); else { coop::SetJoinPassword(pw); coop::UiJoinPasswordFromLeverOnce(); }   /* JOIN GAME's next press keeps it */
        DebugLog("[ACCESS] TEST-ONLY " + verb + ": " + (pw.empty() ? std::string("no password") : std::string("a password is set")));
        WriteStatus("ok " + verb);
        finished = true;
    }
    else if (verb == "steamfriends")   /* TEST-ONLY: steamfriends fake <1-8> [noconnect|othername|protocol|othergame] | off - JOIN GAME's friends
                                          list shows that many sample rows (the first with a password, the second a different version; with a
                                          fault word the first row's keys carry that fault and it is not listed - its [NET] not-listed line is
                                          written), or Steam's own list again */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::SteamFriendsLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "steamjoin")   /* TEST-ONLY: steamjoin +mpjoin steam:<id> - the handler of Steam's join request (callback 337) runs with
                                       that connect string (the log shows the verb alone) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::SteamJoinLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "accesstest")   /* TEST-ONLY: accesstest mode open|mode allowlist|clear - the hosting game writes its world's access.txt ([ACCESS] line) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::StoreAccessTest(Trim(rest)));
        finished = true;
    }
    else if (verb == "walkslow")   /* T-1403 TEST-ONLY: walkslow <seconds 1-600> | hold <entry> | off - the next world server this game starts has its start-up record walk slowed / held (ui.cpp UiWalkSlowLever; [UI] T-1403 lines) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(UiWalkSlowLever(rest));
        finished = true;
    }
    else if (verb == "netthrottle")   /* T-1168 (owner 1425 a) TEST-ONLY: netthrottle off|on - off = every live ENet link of this game keeps ENet's packet throttle at its full value (acceleration 32, deceleration 0, the throttle set to its limit), on = ENet's default terms back (src/common/netthrottle.h); the hosting game also writes netthrottle.request for its world server (store.cpp StoreNetThrottle) */
    {
        std::string w; is >> w;
        WriteStatus(coop::StoreNetThrottle(w));
        finished = true;
    }
    else if (verb == "reportpause")   /* T-1547 TEST-ONLY: reportpause <seconds 1-120> [nextload] - this game sends no area report at all for that long, from now or (nextload, T3247: armed) from its next loading mark, right after the marked report leaves - this channel is not read during a load (store.cpp StoreReportPauseLever / StoreReportPauseMarkSend; [AREAS] T-1547 reportpause lines at its arm, start and end) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::StoreReportPauseLever(Trim(rest)));
        finished = true;
    }
#ifdef SW_DEV_BUILD
    else if (verb == "limittest")   /* TEST-ONLY, DEV build: limittest show | queue <n|off> [for <s>] - a fixed limit made small */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::LimitTestCommand(Trim(rest)));
        finished = true;
    }
#endif
    else if (verb == "loopstall")   /* T-1547 TEST-ONLY: loopstall <seconds 1-60> - the hosting game asks its world server's main loop to sleep that long once (loopstall.request; store.cpp StoreLoopStallLever, store_main.cpp LoopStallTick) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::StoreLoopStallLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "stampskew")   /* T-1578 group D TEST-ONLY: stampskew <+-seconds> - squad / area / delete record stamps read this PC's clock plus the skew (0 ends it) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::StoreStampSkewLever(Trim(rest)));
        finished = true;
    }
#ifdef SW_DEV_BUILD
    else if (verb == "turretsplit")   /* TEST-ONLY (DEV build): turretsplit arm <key part> | disarm | status - the next launch files own turrets of that key by their bodies' keys alone (build.cpp BdTurretSplitLever) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::BdTurretSplitLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "basefiletest")   /* TEST-ONLY (DEV build): basefiletest changed|unreadable|unknown|off - gamedata.base reads that way in this game's mod list; no file is touched (settings.cpp SettingsBaseFileTest) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::SettingsBaseFileTest(Trim(rest)));
        finished = true;
    }
    else if (verb == "modwholetest")   /* TEST-ONLY (DEV build): modwholetest differ <mod name>|hold|go|old|new|load <n>|frames|off - how this game's mod files read in full count in its mod list; no file is touched (settings.cpp SettingsModWholeTest) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::SettingsModWholeTest(Trim(rest)));
        finished = true;
    }
    else if (verb == "modverclaim")   /* T-1578 T3473 TEST-ONLY (DEV build): modverclaim <major.minor.patch> | off - this game's HELLO names that mod version, through restarts, until off (store.cpp StoreModVerClaimLever) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::StoreModVerClaimLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "joinedclean")   /* TEST-ONLY (DEV build): joinedclean old <days 0-400> | fixtures - this joined world's play mark dated back; four small joined folders beside it (store.cpp StoreJoinedCleanLever) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::StoreJoinedCleanLever(Trim(rest)));
        finished = true;
    }
#endif
    else if (verb == "worldaway")   /* T-546 step 8 TEST verb: worldaway <seconds 5-600> - this game's world-server link closed here and the
                                       re-dial held that long, then dialled again as after any outage, its world kept ([STORE] worldaway) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::StoreWorldAwayLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "boxburst")   /* TEST-ONLY: boxburst <box key or part> <seconds 5-600> <step> [<step> ...] - box steps on one box, then the
                                      worldaway cut at the end of the next drain ([BOXBURST] lines; BoxBurstLever) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(BoxBurstLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "leave")
    {
        /* mmo4 (e47-mmo-design 4.1): in a co-op world with the profile's own slot known, the writer is drained and that
           slot is saved FIRST; the store tick leaves the session at the save's completion edge (or its bounded give-up).
           Otherwise exactly as before. */
        const int leaveSaving = coop::OwnLeaveSaveForLeave();
        if (leaveSaving != 1) { coop::net::SessionSendClosing("leave"); coop::net::SessionLeave(); }   /* mmo5: a host announces SESSION_CLOSING first */
        /* DECISION 48 (P8a): the sticky declaration this line existed to clear no longer exists.  A game that has
           left is unlinked, and the pre-link arm answers that identically on both games. */
        WriteStatus(leaveSaving == 1 ? "ok leave saving-first" : "ok leave");   /* mmo4 */
        finished = true;
    }
    else if (verb == "ping")
    {
        bool ok = coop::net::SessionPing();
        WriteStatus(ok ? "ok ping" : "error ping");
        finished = true;
    }
    else if (verb == "netstat")
    {
        ReportEverything();
        WriteStatus("ok netstat");
        finished = true;
    }
    else if (verb == "medgate")
    {
        // medgate <0|1>  - H012: gate the medical tick for characters we do not own.
        int on = 0;
        if (!(is >> on)) on = 0;
        coop::SetMedicalGate(on != 0);
        WriteStatus("ok medgate");
        finished = true;
    }
    else cmdChainB = true;   /* no verb of the first part - try the second */
    if (cmdChainB)
    {
    if (verb == "hungerset")   /* par5 (parity P5) TEST verb: hungerset <uid> <value> - an OWNED character only */
    {
        unsigned int uid = 0; float v = 0.0f;
        if (!(is >> uid >> v)) WriteStatus("error hungerset: usage hungerset <uid> <value>");
        else WriteStatus(coop::HungerSetOwned(uid, v));
        finished = true;
    }
    else if (verb == "hungershow")   /* T-1569 (T3330) TEST verb, read only: hungershow <uid | name:<Name> | spawned:<Template>[#k] | made:<label>[#k]> - [MED] hungershow lines (medical.cpp HungerShowLever) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::HungerShowLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "rangedtest")   /* P104 TEST verb: rangedtest <shooterUid> <targetUid> [crossbowSid [boltSid [n]]] | report | health <uid> */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::RangedTestLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "ffshow")   /* T-546 (owner 512) verb, read only: ffshow <who1> <who2> - how two characters stand towards each other ([FF] line) */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::FfShowLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "groundline")   /* T-310 TEST verb, read only: groundline <x1> <z1> <x2> <z2> [tolU] | uid <uidFrom> <uidTo> [tolU] | report */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::GroundLineLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "groundfind")   /* T-310 TEST verb, read only: groundfind <x> <z> <dist> <radius> [tolU] | uid <uid> <dist> <radius> [tolU] */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::GroundFindLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "resurrect")   /* T-556 TEST-ONLY: resurrect list | resurrect <n> [squad <i>] | resurrect tab ... - resurrect.cpp, fallentab.cpp; [FALLEN] lines */
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::ResurrectLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "kill")   /* par6 (parity P6) TEST verb: kill <uid> | uid:<n> (T-1557: that exact uid at any distance, refused unless this game's own) | name:<Name> | squadof:<squad id>|squadof:newest (T-1429 s12: a living member of this game's own squad, the newest = the own squad found last, e.g. a split's) - the engine's death steps; a copy's gate must refuse it */
    {
        std::string arg; is >> arg;
        unsigned int uid = 0; std::string lab;
        const int ku = leverpick::KillUidForm(arg, &uid);   /* T-1557: `kill uid:<n>` - KillOwnUidLever */
        const int nr = (ku != 0) ? 0 : (arg.compare(0, 8, "squadof:") == 0) ? (coop::OwnSquadKillPick(arg.substr(8), &uid, &lab) == 1 ? 1 : -1) : coop::LeverNameUid(arg, &uid, &lab);
        if (ku < 0) WriteStatus("error kill: usage kill uid:<n> (n = a uid of this game's own character)");
        else if (ku > 0) WriteStatus(coop::KillOwnUidLever(uid));
        else if (nr < 0) WriteStatus("error kill: " + lab);
        else
        {
            if (nr == 0) uid = (unsigned int)strtoul(arg.c_str(), 0, 10);
            if (uid == 0) WriteStatus("error kill: usage kill <uid> | uid:<n> | name:<Name>");
            else WriteStatus(coop::KillLever(uid) + (nr > 0 ? " (" + lab + ")" : std::string()));
        }
        finished = true;
    }
    else if (verb == "handleskew")   /* TEST-ONLY verb: handleskew <uid> | name:<Name> | spawned:<Template> [refuse] - a copy's stored engine handle (with refuse also its stored fingerprint) is changed, as if the engine had given the copy a new handle: the liveness check should renote it (refuse: finish it and ask its owner for a fresh copy) - spawn.cpp HandleSkewLever; copies only. DEV build: handleskew <who> reused | reused-away - this game's OWN person is taken for somebody new standing at a removed person's address (spawn.cpp HandleReusedLever) */
    {
        std::string arg, opt; is >> arg >> opt;
        unsigned int uid = 0; std::string lab;
        const int nr = coop::LeverNameUid(arg, &uid, &lab);
        if (nr < 0) WriteStatus("error handleskew: " + lab);
        else
        {
            if (nr == 0) uid = (unsigned int)strtoul(arg.c_str(), 0, 10);
#ifdef SW_DEV_BUILD
            if (opt == "reused" || opt == "reused-away") WriteStatus(coop::HandleReusedLever(uid, opt == "reused-away") + (nr > 0 ? " (" + lab + ")" : std::string()));
            else
#endif
            if (uid == 0 || (!opt.empty() && opt != "refuse"))
                WriteStatus("error handleskew: usage handleskew <uid> | name:<Name> | spawned:<Template> [refuse]");
            else WriteStatus(coop::HandleSkewLever(uid, opt == "refuse") + (nr > 0 ? " (" + lab + ")" : std::string()));
        }
        finished = true;
    }
#ifdef SW_DEV_BUILD
    else if (verb == "gamestall")
    {
        /* TEST-ONLY lever (DEV build): gamestall <seconds 1-90> - this game's main thread stands still that long once, as a frozen game's
           does; the status is written first (hostrun.cpp HostRunStallAsk / HostRunStallNow) */
        long secs = -1;
        if (!(is >> secs)) secs = -1;
        WriteStatus(coop::HostRunStallAsk(secs));
        coop::HostRunStallNow();
        finished = true;
    }
    else if (verb == "slowframes")
    {
        /* TEST-ONLY lever (DEV build): slowframes <ms per frame 20-500> <seconds 1-600> | slowframes 0 - this game's frames last at least
           that long, as on a slower computer; ends by itself (perf.cpp PerfSlowFramesCommand) */
        long ms = -1, secs = -1;
        if (!(is >> ms)) ms = -1;
        else if (ms != 0 && !(is >> secs)) secs = -1;
        WriteStatus(coop::PerfSlowFramesCommand(ms, secs));
        finished = true;
    }
    else if (verb == "copytown")
    {
        /* TEST-ONLY lever (DEV build): copytown <uid | name:<Name>[#k] | spawned:<Template>[#k]> show | set | clear - a character's current
           town and the town found at its place; set / clear write a copy's (items.cpp CopyTownCommand) */
        std::string who, mode; is >> who >> mode;
        WriteStatus(coop::CopyTownCommand(who, mode));
        finished = true;
    }
    else if (verb == "guardcapture")
    {
        /* TEST-ONLY lever (DEV build): guardcapture <guard> <target> [seconds 1-120] | guardcapture <guard> end [seconds] - this game's own
           NPC gets the orders of the talk's arrest action on the target, or has them ended; guard and target are a uid, name:<Name>[#k] or
           spawned:<Template>[#k]; his goal is watched for that long, 15 s when not named (medical.cpp GuardCaptureLever) */
        std::string gw, tw; is >> gw >> tw;
        int secs = 15; if (!(is >> secs)) secs = 15;
        unsigned int gu = 0, tu = 0; std::string gl, tl;
        const bool end = tw == "end";
        const int gr = coop::LeverNameUid(gw, &gu, &gl);
        if (gr == 0) gu = (unsigned int)strtoul(gw.c_str(), 0, 10);
        const int tr = end ? 1 : coop::LeverNameUid(tw, &tu, &tl);
        if (tr == 0) tu = (unsigned int)strtoul(tw.c_str(), 0, 10);
        std::string st;
        if (gr < 0) st = "error guardcapture: " + gl;
        else if (tr < 0) st = "error guardcapture: " + tl;
        else if (gu == 0 || (!end && tu == 0) || secs < 1 || secs > 120) st = "error guardcapture: usage guardcapture <guard> <target> | end [seconds 1-120]";
        else st = coop::GuardCaptureLever(gu, tu, secs);
        if (gr < 0 || tr < 0) DebugLog("[TEST] guardcapture REFUSED: " + (gr < 0 ? gl : tl));
        WriteStatus(st);
        finished = true;
    }
    else if (verb == "kidnaporder")
    {
        /* TEST-ONLY lever (DEV build): kidnaporder <who> <body> - this game's own character gets the engine's Kidnap order on a body that is
           down; each a uid, name:<Name>[#k], spawned:<Template>[#k] or made:<label> (medical.cpp KidnapOrderLever) */
        std::string ww, bw; is >> ww >> bw;
        unsigned int wu = 0, bu = 0; std::string wl, bl;
        const int wr = coop::LeverNameUid(ww, &wu, &wl), br = coop::LeverNameUid(bw, &bu, &bl);
        if (wr == 0) wu = (unsigned int)strtoul(ww.c_str(), 0, 10);
        if (br == 0) bu = (unsigned int)strtoul(bw.c_str(), 0, 10);
        std::string st;
        if (wr < 0 || br < 0) st = "error kidnaporder: " + (wr < 0 ? wl : bl);
        else if (wu == 0 || bu == 0) st = "error kidnaporder: usage kidnaporder <who> <body>";
        else st = coop::KidnapOrderLever(wu, bu);
        if (wr < 0 || br < 0) DebugLog("[TEST] kidnaporder REFUSED: " + (wr < 0 ? wl : bl));
        WriteStatus(st);
        finished = true;
    }
#endif
    else if (verb == "decaysoon")   /* TEST-ONLY: decaysoon <uid> <hours> - that dead body's rot start is set so the game rots it after <hours> in-game hours on this game (own or a copy; medical.cpp DecaySoonLever) */
    {
        unsigned int uid = 0;
        float hours = -1.0f;
#ifdef SW_DEV_BUILD
        std::string args; std::getline(is, args); args = Trim(args);
        is.clear(); is.str(args);
        if (args.compare(0, 6, "squad ") == 0)
        {   /* decaysoon squad kill <n> | decaysoon squad away <n> | decaysoon squad wound <n> | decaysoon squad <hours> - the biggest awake world squad here (store.cpp DecaySquadLever) */
            std::istringstream sq(args.substr(6));
            int n = 0, away = 0, wound = 0;
            std::string word;
            if (args.compare(6, 5, "kill ") == 0) sq >> word >> n;
            else if (args.compare(6, 5, "away ") == 0) sq >> word >> away;
            else if (args.compare(6, 6, "wound ") == 0) sq >> word >> wound;
            else sq >> hours;
            if (sq.fail() || (n <= 0 && away <= 0 && wound <= 0 && hours < 0.0f)) WriteStatus("error decaysoon: usage decaysoon squad kill <n> | decaysoon squad away <n> | decaysoon squad wound <n> | decaysoon squad <hours>");
            else WriteStatus(coop::DecaySquadLever(n, hours, away, wound));
        }
        else
#endif
        if (!(is >> uid >> hours) || uid == 0) WriteStatus("error decaysoon: usage decaysoon <uid> <hours>");
        else WriteStatus(coop::DecaySoonLever(uid, hours));
        finished = true;
    }
    else if (verb == "destroybody")   /* T-306 TEST verb: destroybody <uid> - a DEAD character this game owns has its body destroyed through GameWorld::destroy 0x798F50 'eaten', the engine's own call when an animal has eaten a body */
    {
        unsigned int uid = 0;
        if (!(is >> uid) || uid == 0) WriteStatus("error destroybody: usage destroybody <uid>");
        else WriteStatus(coop::DestroyBodyLever(uid));
        finished = true;
    }
    else if (verb == "squadrec")   /* DEV lever: squadrec damage nearest-town local|server|both - the nearest townsperson's squad record damaged here or in the world server's folder (hire.cpp SquadRecDamageLever); squadrec damage id <worldId> local|server|both - the named squad's, asleep or awake (hire.cpp SquadRecDamageIdLever); T-1629 squadrec plant <squad> from <other squad> - F2634's shape in this game's file of a sleeping squad (store.cpp StoreSquadRecPlant) */
    {
#ifdef SW_DEV_BUILD
        std::string what, which, side; is >> what >> which;
        if (what == "damage" && which == "id") { std::string rest; std::getline(is, rest); WriteStatus(coop::SquadRecDamageIdLever(rest)); }
        else if (what == "plant") { std::string rest; std::getline(is, rest); WriteStatus(coop::StoreSquadRecPlant(which + rest)); }   /* T-1629: squadrec plant <squad> from <other squad> (store.cpp StoreSquadRecPlant) */
        else if (what == "damage" && which == "nearest-town" && (is >> side) && (side == "local" || side == "server" || side == "both")) WriteStatus(coop::SquadRecDamageLever(side == "server" ? 1 : side == "both" ? 2 : 0));
        else { DebugLog("[CMD] squadrec REFUSED: usage squadrec damage nearest-town|id <worldId> local|server|both | squadrec plant <squad> from <other squad>"); WriteStatus("error squadrec: usage squadrec damage nearest-town local|server|both | squadrec damage id <worldId> local|server|both | squadrec plant <squad> from <other squad>"); }
#else
        WriteStatus("error squadrec: a DEV lever - the test build only");
#endif
        finished = true;
    }
    else if (verb == "copysquad")   /* TEST-ONLY verb: copysquad <uid> | nearest [otherblock] - a copy of another game's world character (the one named, or the nearest within 2000 u of this game's first player character; otherblock, the DEV build's form: only one in a squad numbered by another game) is moved by this game's engine into a new squad of its own faction, numbered by this game (hire.cpp CopySquadLever / CopySquadNearestLever) */
    {
        std::string arg; is >> arg;
        const unsigned int uid = arg.empty() ? 0u : (unsigned int)strtoul(arg.c_str(), 0, 10);
        if (arg == "nearest")
        {
            std::string form; is >> form;
            if (form.empty()) WriteStatus(coop::CopySquadNearestLever(0));
#ifdef SW_DEV_BUILD
            else if (form == "otherblock") WriteStatus(coop::CopySquadNearestLever(1));
#else
            else if (form == "otherblock") WriteStatus("error copysquad nearest otherblock: TEST-ONLY lever - the test build only");
#endif
            else WriteStatus("error copysquad: usage copysquad <uid> | nearest [otherblock]");
        }
        else if (uid == 0) WriteStatus("error copysquad: usage copysquad <uid> | nearest [otherblock]");
        else WriteStatus(coop::CopySquadLever(uid));
        finished = true;
    }
    else if (verb == "splitsquad")   /* TEST-ONLY verb: splitsquad [n] - at the next K2 safe point the last n members (default 1) of this game's first player squad are moved into a NEW player squad made as the squad screen's "Add squad" makes one; the result line replaces `ok splitsquad armed` in the status file (hire.cpp SplitSquadArm / SplitSquadDrain) */
    {
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::SplitSquadArm(Trim(arg)));
        finished = true;
    }
    else if (verb == "joinsquad")   /* TEST-ONLY verb (DEV build): joinsquad fresh|keep first|last - at the next K2 safe point one living member of the first / last squad splitsquad made in this life is moved into this game's first player squad: keep by setFaction (serial kept), fresh by that squad's own add while he is still listed in the old one (a new handle); the result replaces `ok joinsquad armed` in the status file (hire.cpp JoinSquadArm / JoinSquadDrain) */
    {
        std::string arg; std::getline(is, arg);
#ifdef SW_DEV_BUILD
        WriteStatus(coop::JoinSquadArm(Trim(arg)));
#else
        WriteStatus("error joinsquad: TEST-ONLY lever - the test build only");
#endif
        finished = true;
    }
    else if (verb == "twinsquad")   /* TEST-ONLY verb (DEV build, T-1575): twinsquad nearest - at the next K2 safe point two living members of a world squad another game runs are moved into the nearest squad of their faction whose members already hold their old handle indices, MSVCR100's srand(0x645DB95C) before each move; [CMD] twinsquad lines, the result replaces `ok twinsquad armed` in the status file (hire.cpp TwinSquadArm / TwinSquadDrain) */
    {
        std::string arg; std::getline(is, arg);
#ifdef SW_DEV_BUILD
        WriteStatus(coop::TwinSquadArm(Trim(arg)));
#else
        WriteStatus("error twinsquad: TEST-ONLY lever - the test build only");
#endif
        finished = true;
    }
    else if (verb == "sbstage")   /* TEST-ONLY verb (DEV build): sbstage echohold <seconds 0..120> | sweephold gone | sweephold after <seconds 1..120> | move nearest | move worker - echohold: RECORD_SEQ echoes of this game's own squad-record writes applied unchanged that much later, in order; sweephold: builds from squad records not decided until the next PLAYER_GONE here (after: s seconds after it) or 180 s, then queued for the kept-record sweep; move: at the next K2 safe point one person this game runs is added to a new squad of his faction while still listed in the nearest stored world squad (worker: with a goal, into a squad that keeps its behaviours and home town, a few squadmates with him); [SBSTAGE] lines; every hold ends with the world (hire.cpp SbStageCommand / SbStageMoveDrain, store.cpp beside CreateUnknownSquad) */
    {
        std::string arg; std::getline(is, arg);
#ifdef SW_DEV_BUILD
        WriteStatus(coop::SbStageCommand(Trim(arg)));
#else
        WriteStatus("error sbstage: TEST-ONLY lever - the test build only");
#endif
        finished = true;
    }
    else if (verb == "titlereturn")   /* TEST-ONLY verb (DEV build): the engine's resetGame called at the end of this frame with no save request, then the title screen shown, as another mod's "return to main menu" button does (store.cpp StoreTitleReturnLever) */
    {
#ifdef SW_DEV_BUILD
        std::string sid; std::getline(is, sid);   /* titlereturn [<sid>]: with one, the first item of it in the character's bag is dropped just before the reset */
        WriteStatus(coop::StoreTitleReturnAsk(Trim(sid)));
#else
        WriteStatus("error titlereturn: TEST-ONLY lever - the test build only");
#endif
        finished = true;
    }
    else if (verb == "navtest")   /* TEST-ONLY verb (DEV build): navtest stitchrace <on|off> - when on, right after the engine queues a Stitch job for a walking-map piece, a Partial job for the same zone and box and then a second Stitch job for the same piece are queued, so a Stitch result reaches the filer after a Partial result for the same piece (the case the filer's entry check covers); once per area id, at most 20 per game life; one [NAVLIST] stitchrace line per staged triple (navlist.cpp NavTestStitchRace); navtest stitchrace loaded holds the second Stitch until the piece the Partial result filed is loaded */
    {
        std::string what, arg;
        is >> what >> arg;
#ifdef SW_DEV_BUILD
        if (what == "stitchrace") { char out[300]; coop::NavTestStitchRace(arg.c_str(), out, sizeof(out)); WriteStatus(out); }
        else if (what == "refile") { char out[300]; coop::NavTestRefile(arg.c_str(), out, sizeof(out)); WriteStatus(out); }   /* navtest refile <off|on>: the filer's empty-first step off for a bench run (navlist.cpp NavTestRefile) */
        else WriteStatus("error navtest <stitchrace|refile> <on|off|loaded>");
#else
        WriteStatus("error navtest: TEST-ONLY lever - the test build only");
#endif
        finished = true;
    }
    else if (verb == "worldsave")   /* TEST-ONLY verb (DEV build): worldsave now - a save of the running world asked of the world server, as the owner's game asks it; worldsave state - its answer */
    {
        std::string what; is >> what;
#ifdef SW_DEV_BUILD
        std::string folder;
        if (what == "now")
        {
            const int sent = coop::AdminWorldSaveAsk();
            WriteStatus(sent == 1 ? "ok worldsave asked" : sent == 0 ? "error worldsave: no link to a world server" : sent == -1 ? "error worldsave: this game is not the world owner's" : "error worldsave: one is asked and not answered yet");
        }
        else if (what == "state")
        {
            const int st = coop::AdminWorldSaveState(&folder);
            std::ostringstream o;
            o << "ok worldsave state ";
            if (st == -1) o << "none"; else if (st == -2) o << "waiting"; else if (st == -3) o << "linklost";
            else o << "code=" << st << " folder=" << (folder.empty() ? std::string("-") : folder);
            WriteStatus(o.str());
        }
        else WriteStatus("error worldsave <now|state>");
#else
        WriteStatus("error worldsave: TEST-ONLY lever - the test build only");
#endif
        finished = true;
    }
    else if (verb == "tips")   /* TEST-ONLY verb (DEV build): tips list | x <row> | open <row> | forget - Kenshi's tutorial list read back, a row's X or the row itself clicked, the closed tips forgotten (tips.cpp TipsCommand) */
    {
#ifdef SW_DEV_BUILD
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        WriteStatus(coop::TipsCommand(rest));
#else
        WriteStatus("error tips: TEST-ONLY lever - the test build only");
#endif
        finished = true;
    }
    else if (verb == "waytest")   /* TEST-ONLY verb (DEV build): waytest [label] [watched | go | spot <x> <y> <z>] - one [WAYOUT] block for the selected character (watched: the one playerteleport and moveorder act on): trapped or not by the walking map, the outer points asked, a trapped one's spot (wayout.cpp WayOutTest). The block is written when the search ends, some frames later; another waytest drops it. It moves nothing, but go puts the watched character on that spot. spot: the search for the spot alone, from the place given */
    {
        std::string label, mode; is >> label >> mode;
#ifdef SW_DEV_BUILD
        std::string st;
        float place[3] = { 0.0f, 0.0f, 0.0f };
        const bool spot = mode == "spot" && (is >> place[0] >> place[1] >> place[2]);
        if (!mode.empty() && mode != "watched" && mode != "go" && !spot) st = "error waytest: usage waytest [label] [watched | go | spot <x> <y> <z>]";
        else coop::WayOutTest(label, mode == "watched" || mode == "go", mode == "go", spot ? place : 0, &st);
        WriteStatus(st);
#else
        WriteStatus("error waytest: TEST-ONLY lever - the test build only");
#endif
        finished = true;
    }
    else if (verb == "townfill")   /* TEST-ONLY verb: townfill force | show - force starts the building-by-building refill of the next town this game holds near its player, without the empty-town verdict and the buildings' home answers; show lists the refills running here (towngen.cpp TownFillLeverImpl) */
    {
        std::string a1; is >> a1;
        WriteStatus(coop::TownFillLever(a1)); finished = true;
    }
    else if (verb == "owedtest")   /* TEST-ONLY verb: owedtest aside on|off | show - while on, this game sets aside every building's residents and bar roll it would make, and its town check-up makes none (towngen.cpp OwedLever); show logs the owed rows as this game sees them */
    {
        std::string a1, a2; is >> a1 >> a2;
        if (a1 == "show") WriteStatus(coop::TownGenOwedLever("show"));
        else if (a1 == "aside" && (a2 == "on" || a2 == "off")) WriteStatus(coop::TownGenOwedLever(a2));
        else WriteStatus("error owedtest: usage owedtest aside on|off | owedtest show");
        finished = true;
    }
    else if (verb == "bodydown")   /* P10 TEST verb: bodydown <anchorUid> - an owned animal near the anchor knocked out; an animal copy's body rebuilt while down (crash2 proof) */
    {
        /* P10 fold 1 (T633): an optional radius in metres, default 300 */
        unsigned int uid = 0;
        if (!(is >> uid) || uid == 0) WriteStatus("error bodydown: usage bodydown <anchorUid> [radiusM]");
        else
        {
            float radiusM = 300.0f;
            float r = 0.0f;
            if (is >> r) radiusM = r;
            WriteStatus(coop::BodyDownLever(uid, radiusM));
        }
        finished = true;
    }
    else if (verb == "drift")
    {
        // drift <seconds>  - period of the rolling state digest; 0 turns it off.
        int secs = 15;
        if (!(is >> secs)) secs = 15;
        coop::SetDriftPeriod(secs);
        WriteStatus("ok drift");
        finished = true;
    }
    else if (verb == "replicate")
    {
        // replicate <uid>  - stream the captured character's position under that uid
        unsigned int uid = 0;
        is >> uid;
        if (uid == 0)
        {
            DebugLog("[cmd] usage: replicate <uid>   (uid from a prior spawn, see netstat)");
            WriteStatus("error replicate usage");
        }
        else
        {
            bool ok = coop::ReplicateStart(uid);
            WriteStatus(ok ? "ok replicate" : "error replicate");
        }
        finished = true;
    }
    else if (verb == "task")
    {
        // task <uid> <taskType> [dx] [dz]
        // Sends a task order for an owned uid; the peer injects it into its puppet and
        // pulses the decision gate once so the puppet adopts it (F081/F082).
        // Offsets are relative to the captured character, resolved to world coords here.
        unsigned int uid = 0; int type = -1; double dx = 0, dz = 0;
        is >> uid >> type;
        if (!(is >> dx)) dx = 10.0;
        if (!(is >> dz)) dz = 0.0;
        if (uid == 0 || type < 0)
        {
            DebugLog("[cmd] usage: task <uid> <taskType> [dx] [dz]"
                     "   (29 = MOVE_CUS_ORDERED, the player 'go here' order)");
            WriteStatus("error task usage");
        }
        else
        {
            ::Character* ref = coop::GetTarget();
            if (ref == 0)
            {
                DebugLog("[cmd] task: no captured character to resolve the location against");
                WriteStatus("error task no-target");
            }
            else
            {
                Ogre::Vector3 p = ref->worldPosition();
                bool ok = coop::SendTask(uid, type,
                                         p.x + (float)dx, p.y, p.z + (float)dz);
                WriteStatus(ok ? "ok task" : "error task");
            }
        }
        finished = true;
    }
    else if (verb == "unreplicate")
    {
        coop::ReplicateStop();
        WriteStatus("ok unreplicate");
        finished = true;
    }
    else if (verb == "combatorders")
    {
        // combatorders on|off - F251. Default OFF: three measured variants all made the peer
        // autonomous. ON is for testing a different approach, not for shipping.
        // STRICT since AUD 2026-09-17: a bare or mistyped mode used to mean ON.
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error combatorders usage"); }
        else { coop::SetCombatOrders(mode == "on"); WriteStatus("ok combatorders"); }
        finished = true;
    }
    else if (verb == "lead")
    {
        // lead on|off - F350 / P-20. Default ON. OFF reproduces the deployed behaviour exactly,
        // so the jank fix can be measured against its own absence in the same run.
        // STRICT since AUD 2026-09-17: a bare or mistyped mode used to mean ON.
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error lead usage"); }
        else { coop::SetLead(mode == "on"); WriteStatus("ok lead"); }
        finished = true;
    }
    else if (verb == "reconcile")
    {
        // reconcile on|off   - H016. Default ON since combat1 (user decision 2026-09-25; replicate.cpp g_reconcileOn). Earlier: default OFF (the comment here
        // said ON and was corrected AUD 2026-09-17). Only acts inside native windows.
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error reconcile usage"); }
        else { coop::SetReconcile(mode == "on"); WriteStatus("ok reconcile"); }
        finished = true;
    }
    else if (verb == "tags")
    {
        // tags on|off   - tags1: the name labels over the other player's characters (ON by default; the Insert key toggles in game).
        // tags lift <n> - the label's height above the feet in world units (0 = automatic). tags - the [TAGS] REPORT line.
        std::string mode; is >> mode;
        if (mode == "on" || mode == "off") { coop::TagsSetOn(mode == "on"); DebugLog(coop::TagsReportLine()); WriteStatus("ok tags"); }
        else if (mode == "lift") { float v = -1.0f; is >> v; if (v < 0.0f) WriteStatus("error tags lift usage"); else { coop::TagsSetLift(v); WriteStatus("ok tags"); } }
        else if (mode.empty()) { DebugLog(coop::TagsReportLine()); WriteStatus("ok tags"); }
        else WriteStatus("error tags usage");
        finished = true;
    }
    else if (verb == "context")
    {
        // context on|off   - M-B / H026. Default ON since AUD 2026-09-17 (`context off` is the control). See spawn.h.
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error context usage"); }
        else { coop::SetContextApply(mode == "on"); WriteStatus("ok context"); }
        finished = true;
    }
    else if (verb == "playerteleport")
    {
        // playerteleport <dx> <dz>   - M-D harness: move the watched player so this engine unloads sectors.
        // playerteleport abs <x> <z> - T193: to an absolute world position (a relative offset from a wandering player lands off target)
        //                  [<y> | ground] - P25 fold 2 (TEST): at that height, or the terrain's height there (none = the player's own)
        // playerteleport ground      - P25 fold 2 (TEST): down (or up) to the terrain's height at the player's own x,z
        // playerteleport peer [waitS] - T-1 B0 (TEST): to about 5 m from this game's copy of the other player's lead character;
        //                  when none is loaded yet it WAITS up to waitS s (0..120, default 30; 0 = one try) for one (PeerTpWaitStep)
        // playerteleport groundpick shooter|target - T-310 (TEST): to that end of THIS game's last [GROUNDFIND] FOUND line (x,z;
        //                              the same path as abs); "error playerteleport groundpick none" when this game has found none
        // playerteleport near <uid | nearest <dialogueName>> <units> - P26 stage 6 (TEST): to <units> from that outdoor character,
        //                          [maxdy <n>] (P26lvl): the point's terrain within n of the character's feet (straight line, then 16 around)
        //                          on the line toward this game's player (speech.cpp TalkNearPoint), through PlayerTeleportAbs;
        //                          T718: when the character is not loaded yet it WAITS up to 60 s for it to load (TalkWaitStep)
        std::string first; is >> first;
        if (first == "near")
        {
            std::string arg; std::getline(is, arg);
            float nx = 0, nz = 0; std::string why;
            const int nrc = coop::TalkNearPoint(Trim(arg), &nx, &nz, &why);
            if (nrc == 0) { DebugLog("[TALKSIGHT] playerteleport near REFUSED: " + why); WriteStatus("error playerteleport near: " + why); }
            else if (nrc == 2) { WriteStatus("ok playerteleport near: waiting up to 60 s for the character to load"); }
            else { WriteStatus(coop::PlayerTeleportAbs(nx, nz) ? "ok playerteleport near" : "error playerteleport near (the teleport failed)"); }
        }
        else if (first == "peer")
        {
            int waitS = 30; std::string ws, extra;
            if (is >> ws)
            {
                char* e = 0;
                const long v = std::strtol(ws.c_str(), &e, 10);
                waitS = (e != ws.c_str() && *e == 0 && v >= 0 && v <= 120) ? (int)v : -1;
            }
            if (waitS < 0 || (is >> extra)) WriteStatus("error playerteleport peer usage: playerteleport peer [waitS 0..120, default 30]");
            else
            {
                g_peerTpArmed = false;   /* a new command replaces a wait still pending */
                std::string why;
                const int rc = coop::PlayerTeleportPeer(&why);
                std::ostringstream wo; wo << waitS;
                if (rc == 1) WriteStatus("ok playerteleport peer " + why);
                else if (rc == 2 && waitS > 0)
                {
                    const DWORD now = ::GetTickCount();
                    g_peerTpUntil = now + (DWORD)waitS * 1000; g_peerTpNext = now + 500; g_peerTpWaitS = waitS; g_peerTpArmed = true;
                    DebugLog("[TRADER] playerteleport peer: waiting up to " + wo.str() + " s for a copy of the other player's character");
                    WriteStatus("ok playerteleport peer: waiting up to " + wo.str() + " s for a copy of the other player's character");
                }
                else if (rc == 2)
                {
                    DebugLog("[TRADER] teleport peer MISSED reason=" + why);
                    WriteStatus("error playerteleport peer: no copy of the other player's characters loaded after 0 s (peerCopies=0)");
                }
                else WriteStatus("error playerteleport peer: " + why);
            }
        }
        else if (first == "groundpick")
        {
            std::string which, extra;
            float gx = 0, gz = 0; long long gid = 0;
            if (!(is >> which) || (which != "shooter" && which != "target") || (is >> extra))
            { WriteStatus("error playerteleport groundpick usage: playerteleport groundpick shooter|target"); }
            else if (!coop::GroundFindLastPick(which == "target", &gx, &gz, &gid)) { WriteStatus("error playerteleport groundpick none"); }
            else
            {
                std::ostringstream os; os.imbue(std::locale::classic());
                os << " " << which << " groundfind id=" << gid << " to " << gx << "," << gz;
                WriteStatus((coop::PlayerTeleportAbs(gx, gz) ? "ok playerteleport groundpick" : "error playerteleport groundpick") + os.str());
            }
        }
        else if (first == "ground")   /* P25 fold 2 (TEST) */
        {
            WriteStatus(coop::PlayerTeleportGround() ? "ok playerteleport ground" : "error playerteleport ground");
        }
        else if (first == "abs")
        {
            float ax = 0, az = 0;
            if (!(is >> ax >> az)) { WriteStatus("error playerteleport abs usage"); }
            else
            {
                std::string ytok; is >> ytok;   /* P25 fold 2: [<y> | ground] */
                if (ytok.empty()) WriteStatus(coop::PlayerTeleportAbs(ax, az) ? "ok playerteleport abs" : "error playerteleport abs");
                else
                {
                    float ay = 0.0f; const bool gnd = (ytok == "ground");
                    std::istringstream ys(ytok);
                    if (!gnd && !(ys >> ay)) WriteStatus("error playerteleport abs usage (the height is a number or ground)");
                    else WriteStatus(coop::PlayerTeleportAbsY(ax, az, gnd, ay) ? "ok playerteleport abs" : "error playerteleport abs");
                }
            }
        }
        else
        {
            float dx = 0, dz = 0; std::istringstream fs(first);
            if (!(fs >> dx) || !(is >> dz)) { WriteStatus("error playerteleport usage"); }
            else { WriteStatus(coop::PlayerTeleport(dx, dz) ? "ok playerteleport" : "error playerteleport"); }
        }
        finished = true;
    }
    else if (verb == "platoonkill")
    {
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        WriteStatus(coop::PlatoonKill(rest) ? "ok platoonkill" : "error platoonkill"); finished = true;
    }
    else if (verb == "bugpack")
    {
        // bugpack   - TEST-ONLY: a bug report packed exactly as SEND packs one (this launch's logs and the two before, Kenshi's
        // crash file, the world server's log, the launches kept in the crashes folder), but asking no nearby game and sent to
        // nobody; the worker thread writes one [BUGREPORT] TEST PACK line naming every file in the zip with its sizes. Nothing on
        // screen. (The UI driver's bugreport / bugsend really post a report.)
        // bugpack <sid>   - T-1402: the same, and for each map-square file it carries (the reporter's stored square) the line counts
        // the records whose string id holds <sid> (an item put in a box there, read by the area records' own reader).
        std::string sidArg; std::getline(is, sidArg); sidArg = Trim(sidArg);
        WriteStatus(coop::BugReportTestPack(sidArg) ? "ok bugpack" : "error bugpack (a test pack is still being made, or no worker thread - see the log)");
        finished = true;
    }
    else if (verb == "uipreview")
    {
        // uipreview <what>   - TEST-ONLY (uishot, owner 2026-09-27): show one co-op screen for a harness screenshot, through
        // the code that shows it for real (ui.cpp UiPreviewCommand). Title: `panel <screen>`, `errorbox`; in a world: `closed`,
        // `lost`, `notice`; `off` takes the preview down. Presses nothing, writes nothing, never touches the host-left state.
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        WriteStatus(coop::UiPreviewCommand(rest) ? "ok uipreview" : "error uipreview");
        finished = true;
    }
    else if (coopui::UiDriveIsVerb(verb) != 0)
    {
        /* uiclick <name> | uiclick engine:<Suffix> | uiclick point:<x>,<y> | uipick <list> <row text> | uitype <field> <text> | uistate   - TEST-ONLY (pp1, player-path-plan 1a; T-903 point:):
           drive the REAL panel and Kenshi title buttons through their own handlers; a hidden or disabled widget is REFUSED
           (ui.cpp UiDriveCommand). The name table is common/uidrive.h. */
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        WriteStatus((coop::UiDriveCommand(verb, rest) ? "ok " : "error ") + verb);
        finished = true;
    }
    else if (verb == "hostaddr")
    {
        // hostaddr fake <ip> | hostaddr show | hostaddr hide   - TEST-ONLY (T-510): the HOSTING screen's INTERNET ADDRESS row
        // takes <ip> as if the home router had reported it (ui.cpp UiHostAddrCommand), and SHOW / HIDE without a click. Asks no
        // router and sends nothing; the address is never logged.
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        WriteStatus(coop::UiHostAddrCommand(rest) ? "ok hostaddr" : "error hostaddr");
        finished = true;
    }
    else if (verb == "uimenu")
    {
        // uimenu ingame   - TEST-ONLY (T-228 (1)): open Kenshi's in-game menu (SAVE GAME, LOAD GAME, ... RESUME) through the
        // engine's own getter + show - the in-game ESC route (ui.cpp UiMenuCommand), no injected input (F010). Refused at the
        // title screen. Then `uiclick engine:SaveGameButton` reaches the real Save window.
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        WriteStatus(coop::UiMenuCommand(rest) ? "ok uimenu" : "error uimenu");
        finished = true;
    }
    else if (verb == "buildmode")
    {
        // buildmode enter | buildmode leave   - TEST-ONLY (T-927): build mode entered through the main bar's BUILD button's own
        // handler and left through the Esc key's own build-mode cancel (store.cpp BuildModeCommand), no injected input (F010) -
        // the roads that reach build mode's two togglePause calls. Refused with no world, enter with build mode on, leave with it
        // off. Logs `[TIME] T-927 TEST-ONLY buildmode ..` with the engine's build-mode flag before and after.
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        WriteStatus(coop::BuildModeCommand(rest) ? "ok buildmode" : "error buildmode");
        finished = true;
    }
    else if (verb == "chat")
    {
        // chat open everyone|faction|<slot> | send everyone|faction|<slot> sample <1-4> | fill sample <1-4> | tolist [search <letters>]
        //      | tab | click <line, 1 = newest> | opacity <0-100> | move <x> <y> <w> <h> | esc | close | options | tick <1-3>
        //      | over on|off (DEV build: the bar and the ground without the mouse) | arrow up|down (DEV build) | state   - TEST-ONLY:
        // drives the chat window as the keys and clicks do (chat.cpp ChatCommand). It never takes free text - every command is
        // logged, and chat words never are - only the four fixed sample sentences; a command with more words than its form
        // is refused.
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        WriteStatus(coop::ChatCommand(rest));
        finished = true;
    }
    else if (verb == "quitmenu")
    {
        // quitmenu   - E30-3 (P6p) lever: end this game through the GAME'S OWN pause-menu exit, not the
        // window close, so the P6l hook on the exit-confirm accept path is exercised by a run instead of
        // shipping unexercised. No arguments: the only thing the engine's callback reads is the result
        // code, and the lever passes the one the engine accepts.
        //
        // THE STATUS IS WRITTEN FIRST, on purpose. QuitViaMenu() raises the engine's quit byte, and while
        // the flag is only polled by the main loop, nothing here should depend on this tick's tail still
        // running. `error quitmenu` is therefore only reachable when the lever REFUSED - which it does,
        // loudly and with a reason, when the hook is not armed or no world is running.
        WriteStatus("ok quitmenu");
        if (!coop::QuitViaMenu()) WriteStatus("error quitmenu");
        finished = true;
    }
    else if (verb == "uniqueforce")
    {
        // uniqueforce <sid> dead|deadsend|alive|clearslot|show   - TEST-ONLY: this game's own unique-state entry for that named character is
        // written (deadsend also publishes DEAD to the world server, as a death would); clearslot empties its made slot so this game may
        // make the character again; show reads it, its made slot, whether the record-member filter holds it dead, whether the may-make
        // check holds it alive in another game, and its living bodies here with each one's owner, its area's runner and the duplicate decision.
        std::string sid, what; is >> sid >> what;
        const std::string line = coop::WorldStateForceLocal(sid, what);
        WriteStatus(line); if (line.compare(0, 3, "ok ") == 0) DebugLog("[UNIQ] " + line);
        finished = true;
    }
    else if (verb == "killnamed")
    {
        // killnamed <name substring>   - E21 (T223): kill the LOADED named character whose game-data name contains this
        // text. The rest of the line is the substring, spaces and all (a name like `Dust King` is two tokens), so it is
        // read with getline exactly as platoonkill reads a world id.
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        WriteStatus(coop::KillNamed(rest) ? "ok killnamed" : "error killnamed"); finished = true;
    }
    else if (verb == "itemtest")
    {
        // itemtest <name substring> <base data sid> [count]   - E22a: put an item into a character we OWN so the
        // transfer detour fires on the main thread and ItemsTick sends ITEM_MOVE to the other game.
        // The rest of the line is read with getline, because a name like `Dust King` is two tokens; it is then
        // split FROM THE RIGHT so the name may contain spaces: an all-digit last token is the count, the token
        // before the count is the base data sid, and everything left of that is the name substring.
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        /* inv2b: `itemtest takeone <n>` - TEST-ONLY (T385): one unit off the nearest held box's first stack of two or more through
           the engine's own Inventory::takeOneItemOnly 0x749FF0, into this game's first own character (coop::ItemTestTakeOneCommand).
           t338-lever: `itemtest takeone <n> other consume` - the unit is used where it was taken (destroyed, as an eat) instead of
           going into the pack, so the par1 drain routes the take as a CONSUME.
           t971-lever: `itemtest takeone <n> peer|peerother` - another player's box this game writes (owner away) / the other game
           writes (owner here, the par1 drain road). */
        const bool takeOne = (rest.compare(0, 7, "takeone") == 0 && (rest.size() == 7 || rest[7] == ' '));
        /* give1: `itemtest confirmdelay <0..30>` - TEST-ONLY (T396): this game, as the OWNER of a request, holds each outgoing
           ITEM_CONFIRM that many seconds before sending it (0 = off, the default), so a run can show a late answer to a give. */
        const bool cfDelay = (rest.compare(0, 12, "confirmdelay") == 0 && (rest.size() == 12 || rest[12] == ' '));
        /* `itemtest shoplapse <0..30>` - TEST-ONLY: as the ASKER, the next home-shop trade still unanswered that many seconds after its
           send is settled here as a refusal (no settle-only ask, no record mark), so the holder's held ok arrives late (0 = off). */
        const bool shopLapse = (rest.compare(0, 9, "shoplapse") == 0 && (rest.size() == 9 || rest[9] == ' '));
        /* T-1 B4-1: `itemtest refusenext [n] [reason]` - TEST-ONLY: as the HOLDER, refuse the next n priced shop requests. */
        const bool refuseNext = (rest.compare(0, 10, "refusenext") == 0 && (rest.size() == 10 || rest[10] == ' '));
        /* T-164 B4-2: `itemtest refusehere <gate> [n]` - TEST-ONLY: as the REQUESTER, take that refusal exit after the put-back. */
        const bool refuseHere = (rest.compare(0, 10, "refusehere") == 0 && (rest.size() == 10 || rest[10] == ' '));
        /* T-1266: `itemtest undofail [off]` - TEST-ONLY: the next plain take from another game's character finds its source square taken at the put-back. */
        const bool undoFail = (rest.compare(0, 8, "undofail") == 0 && (rest.size() == 8 || rest[8] == ' '));
        /* `itemtest areamoved next|off` - TEST-ONLY: the next box take put back (not escrowed) reads its box as written by nobody. */
        const bool areaMoved = (rest.compare(0, 9, "areamoved") == 0 && (rest.size() == 9 || rest[9] == ' '));
        /* T-1346: `itemtest bjrefuse <0..100>` - TEST-ONLY: as a box's HOLDER, refuse the next n journal asks it receives. */
        const bool bjRefuse = (rest.compare(0, 8, "bjrefuse") == 0 && (rest.size() == 8 || rest[8] == ' '));
        /* T-164 211: `itemtest boxmove <fromBoxKey|peer> <toBoxKey> <sid|any>` - TEST-ONLY: one whole stack across the authority line
           (a box the other game holds / its character -> a box this game holds, or the reverse) through the engine's own calls. */
        const bool boxMove = (rest.compare(0, 7, "boxmove") == 0 && (rest.size() == 7 || rest[7] == ' '));
        /* T-215 (owner 177 a): `itemtest packitem [n]` - TEST-ONLY: n sellable single items into this game's own seller's general grid. */
        const bool packItem = (rest.compare(0, 8, "packitem") == 0 && (rest.size() == 8 || rest[8] == ' '));
        /* inv6: `itemtest steal <n> [sid]` / `itemtest stolen <me|peer|name>` / `itemtest givestolen <peer|name>` - TEST-ONLY (design Q5):
           a box item stolen through the engine's own right-click, the marked items of a character, and a GIVE of the stolen stack. */
        const bool ownSteal = (rest.compare(0, 5, "steal") == 0 && (rest.size() == 5 || rest[5] == ' '));
        const bool ownStolen = (rest.compare(0, 6, "stolen") == 0 && (rest.size() == 6 || rest[6] == ' '));
        const bool ownGive = (rest.compare(0, 10, "givestolen") == 0 && (rest.size() == 10 || rest[10] == ' '));
        /* inv6 fold (T401): `itemtest mark <sid|any> [<uid>]` - TEST-ONLY: an owner hand on my own item (T399's steal moved nothing). */
        const bool ownMark = (rest.compare(0, 4, "mark") == 0 && (rest.size() == 4 || rest[4] == ' '));
        /* items9: `itemtest set <any|sid|section:x,y> [q=<0-100>] [ch=<n>]` - TEST-ONLY: a high-grade weapon / a half-used medkit. */
        const bool ownSet = (rest.compare(0, 3, "set") == 0 && (rest.size() == 3 || rest[3] == ' '));
        /* T-172 cmd: `itemtest drift <peer|name> <staleSid> at <ownerSid> | ... hidden | show <peer|name>` - TEST-ONLY: drift in our copy. */
        const bool ownDrift = (rest.compare(0, 5, "drift") == 0 && (rest.size() == 5 || rest[5] == ' '));
        /* T-608 (c): `itemtest ownerfull on|off` - TEST-ONLY: as the OWNER, read the owner table as full (every character and box take / give refused busy). */
        const bool ownerFull = (rest.compare(0, 9, "ownerfull") == 0 && (rest.size() == 9 || rest[9] == ' '));
        /* T-1079: `itemtest rcgive <boxKeyPart|peer> <sid|any> [all] [take]` - TEST-ONLY: a give / take without the cursor, through the engine's right-click;
           `itemtest rcgive <boxKeyPart> <sid|any> [<n>|all] [take] click` - the box opened by a real click order, the calls made as the shift-click loop makes them. */
        const bool rcGive = (rest.compare(0, 6, "rcgive") == 0 && (rest.size() == 6 || rest[6] == ' '));
        /* T-1191: `itemtest lclick <boxKeyPart> <uid|near> [pack] [<d>]` - TEST-ONLY: the character moved beside the box, then the player's left click on it. */
        const bool lClick = (rest.compare(0, 6, "lclick") == 0 && (rest.size() == 6 || rest[6] == ' '));
        /* T-1191: `itemtest bfac <boxKeyPart>` - TEST-ONLY, read-only: the faction the box carries on this game. */
        const bool bFac = (rest.compare(0, 4, "bfac") == 0 && (rest.size() == 4 || rest[4] == ' '));
        /* T-1079: `itemtest stackgive <boxKeyPart> <sid> <n>` - TEST-ONLY: n units off our character onto the box's stack of that record, no window. */
        const bool stackGive = (rest.compare(0, 9, "stackgive") == 0 && (rest.size() == 9 || rest[9] == ' '));
        /* T-1549 L3: `itemtest fill <me|name> <section> <sid> [<sid> ...]` - TEST-ONLY (DEV build): that section of an own character filled. */
        const bool fillSec = (rest.compare(0, 4, "fill") == 0 && (rest.size() == 4 || rest[4] == ' '));
        std::vector<std::string> tok; std::string t;
        {
            std::istringstream ts(rest);
            while (ts >> t) tok.push_back(t);
        }
        std::string nm, sid; int cnt = 1; size_t end = tok.size();
        if (end >= 3)
        {
            bool digits = !tok[end - 1].empty();
            for (size_t i = 0; i < tok[end - 1].size(); ++i) if (tok[end - 1][i] < '0' || tok[end - 1][i] > '9') digits = false;
            if (digits)
            {
                int v = 0;
                for (size_t i = 0; i < tok[end - 1].size() && v < 100000; ++i) v = v * 10 + (tok[end - 1][i] - '0');
                cnt = v; --end;
            }
        }
        if (end >= 2)
        {
            sid = tok[end - 1]; --end;
            for (size_t i = 0; i < end; ++i) { if (i != 0) nm += " "; nm += tok[i]; }
        }
        if (boxMove) WriteStatus(coop::ItemTestBoxMoveCommand(Trim(rest.substr(7))));
        else if (refuseNext) WriteStatus(coop::ItemTestRefuseNextCommand(Trim(rest.substr(10))));
        else if (refuseHere) WriteStatus(coop::ItemTestRefuseHereCommand(Trim(rest.substr(10))));
        else if (undoFail) WriteStatus(coop::ItemTestUndoFailCommand(Trim(rest.substr(8))));   /* T-1266 */
        else if (areaMoved) WriteStatus(coop::ItemTestAreaMovedCommand(Trim(rest.substr(9))));
        else if (bjRefuse) WriteStatus(coop::ItemTestBjRefuseCommand(Trim(rest.substr(8))));   /* T-1346 */
        else if (packItem) WriteStatus(coop::ItemTestPackItemCommand(Trim(rest.substr(8))));
        else if (cfDelay) WriteStatus(coop::ItemTestConfirmDelayCommand(Trim(rest.substr(12))));
        else if (shopLapse) WriteStatus(coop::ItemTestShopLapseCommand(Trim(rest.substr(9))));
        else if (takeOne) WriteStatus(coop::ItemTestTakeOneCommand(Trim(rest.substr(7))));
        else if (ownSteal) WriteStatus(coop::ItemTestStealCommand(Trim(rest.substr(5))));
        else if (ownStolen) WriteStatus(coop::ItemTestStolenCommand(Trim(rest.substr(6))));
        else if (ownGive) WriteStatus(coop::ItemTestGiveStolenCommand(Trim(rest.substr(10))));
        else if (ownMark) WriteStatus(coop::ItemTestMarkCommand(Trim(rest.substr(4))));
        else if (ownSet) WriteStatus(coop::ItemTestSetCommand(Trim(rest.substr(3))));
        else if (ownDrift) WriteStatus(coop::ItemTestDriftCommand(Trim(rest.substr(5))));   /* T-172 disp */
        else if (ownerFull) WriteStatus(coop::ItemTestOwnerFullCommand(Trim(rest.substr(9))));   /* T-608 (c) */
        else if (rcGive) WriteStatus(coop::ItemTestRcGiveCommand(Trim(rest.substr(6))));   /* T-1079 */
        else if (lClick) WriteStatus(coop::ItemTestLClickCommand(Trim(rest.substr(6))));   /* T-1191 */
        else if (bFac) WriteStatus(coop::ItemTestBFacCommand(Trim(rest.substr(4))));   /* T-1191 */
        else if (stackGive) WriteStatus(coop::ItemTestStackGiveCommand(Trim(rest.substr(9))));   /* T-1079 */
#ifdef SW_DEV_BUILD
        else if (fillSec) WriteStatus(coop::ItemTestFillCommand(Trim(rest.substr(4))));   /* T-1549 L3 */
#else
        else if (fillSec) WriteStatus("error itemtest fill: TEST-ONLY lever - the test build only");
#endif
        else WriteStatus(coop::ItemTest(nm, sid, cnt) ? "ok itemtest" : "error itemtest");
        finished = true;
    }
    else if (verb == "boxtest")
    {
        // boxtest <key substring> <base data sid> [count]   - E22c: put an item into the first LOADED STORAGE
        // BOX whose building instance id contains this text, through the engine's own add, so the item hooks
        // ring a box move and the drain publishes it when this game holds that patch of map. The hit line
        // prints the FULL instance id, so the next run can name that exact box.
        // T-1429: a chest built inside a building is not in the loaded-building walk, so when NO loaded
        // building's id or key holds the text it reaches a storage chest that is FURNITURE inside a building
        // (the furniture search `bagtest tobox` uses - exactly one chest, else MISSED / refused). A
        // `search=building|furniture ... key='<full key>'` line says which search found the box.
        //
        // Split FROM THE RIGHT exactly as `itemtest` is, and for the same reason: an instance id has no
        // spaces, but a substring the operator types might, and the count is optional. An all-digit last
        // token is the count; the token before it is the base data sid; everything left of that is the key
        // substring.
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        std::vector<std::string> tok; std::string t;
        {
            std::istringstream ts(rest);
            while (ts >> t) tok.push_back(t);
        }
        std::string nm, sid; int cnt = 1; size_t end = tok.size();
        if (end >= 3)
        {
            bool digits = !tok[end - 1].empty();
            for (size_t i = 0; i < tok[end - 1].size(); ++i) if (tok[end - 1][i] < '0' || tok[end - 1][i] > '9') digits = false;
            if (digits)
            {
                int v = 0;
                for (size_t i = 0; i < tok[end - 1].size() && v < 100000; ++i) v = v * 10 + (tok[end - 1][i] - '0');
                cnt = v; --end;
            }
        }
        if (end >= 2)
        {
            sid = tok[end - 1]; --end;
            for (size_t i = 0; i < end; ++i) { if (i != 0) nm += " "; nm += tok[i]; }
        }
        // boxtest plainkind <record id | box key>   - TEST-ONLY (T-1130): the named box's next write by this game (its writer) goes
        // through the ordinary record write as a plain box (kind 0, no undo list, its contents as now) - the record a shop counter's
        // first save made before the keeper's home listed it; [BOXREC] TEST-ONLY boxtest plainkind lines
        // boxtest fillshop counter=<key text> [sid=<sid>] [room=<units>]   - T-801 TEST-ONLY (DEV build; a release build refuses it): every
        // storage piece of the town shop whose counter key contains <key text> filled with one record through the engine's own add,
        // leaving <room> units of room - on the game that holds the shop only (items.cpp BoxFillShopCommand). [STORE] boxtest fillshop lines
        if (!tok.empty() && tok[0] == "fillshop")
        {
#ifdef SW_DEV_BUILD
            WriteStatus(coop::BoxFillShopCommand(Trim(rest.substr(8))));
#else
            WriteStatus("error boxtest fillshop: TEST-ONLY lever - the test build only");
#endif
            finished = true;
        }
        else if (!tok.empty() && tok[0] == "plainkind") { WriteStatus(coop::BoxTestPlainKind(Trim(rest.substr(9)))); finished = true; }
        // boxtest stalewrite <record id | box key> [hold <s>]   - TEST-ONLY (owner 2052 a): this game's next write of that box (loaded here,
        // written by this game) fails its write check once through the ordinary road - with hold, every write fails for s seconds (1-600) -
        // so its BOX_STALE marks the record out of date on the world server; the box's next write after it checks as usual and clears the
        // mark. [BOXREC] TEST-ONLY boxtest stalewrite lines (ARMED, FIRED, HOLD ENDED)
        else if (!tok.empty() && tok[0] == "stalewrite") { WriteStatus(coop::BoxTestStaleWrite(Trim(rest.substr(10)))); finished = true; }
        // boxtest unread <record id | box key> [for=answer|write|push|work] [hold <s>]   - TEST-ONLY (DEV build; a release build refuses it): this
        // game's next read of that box's whole contents for an answer, its record write or a push (for=: for that one only) answers
        // 'unreadable' (hold: every such read for s seconds, 1-600). for=work: a crafting bench's contents read, its work does not. A key's
        // start is enough when one box has it. [BOXREC] TEST-ONLY boxtest unread lines (ARMED, FIRED, HOLD ENDED)
        else if (!tok.empty() && tok[0] == "unread")
        {
#ifdef SW_DEV_BUILD
            WriteStatus(coop::BoxTestUnread(Trim(rest.substr(6))));
#else
            WriteStatus("error boxtest unread: TEST-ONLY lever - the test build only");
#endif
            finished = true;
        }
        // boxtest cantmake <item string id> | off   - TEST-ONLY: this game reads that item template as missing from its data
        else if (!tok.empty() && tok[0] == "cantmake") { WriteStatus(coop::BoxTestCantMake(tok.size() >= 2 ? tok[1] : std::string())); finished = true; }
        else { WriteStatus(coop::BoxTest(nm, sid, cnt) ? "ok boxtest" : "error boxtest"); finished = true; }
    }
    else if (verb == "awaybuy")
    {
        // awaybuy <box key text> [cats=<n>] [hold=<s>]   - T-965 TEST-ONLY: the nearest NPC this game runs buys one unit of the first stock
        // item of that player's box through the engine's own purchase call, on a thread of the lever's own (off the main thread, as the
        // engine does it). cats= sets the NPC's purse first; hold= keeps the box's write back that many seconds while the sale is held.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::AwayBuyCommand(Trim(arg))); finished = true;
    }
    else if (verb == "buytest")
    {
        // buytest <key substring> [sid] [npc] [stack]   - E35: buy ONE item out of the first LOADED SHOP
        // COUNTER whose building instance id contains this text, through the engine's own purchase call
        // (the PLAYER's right-click path by default, the NPC one on `npc` or as a stated fallback) and with
        // the money
        // trade window OPEN - so the price is the number the game itself would charge, P6o's trade detection
        // reads 1, and the shop request, the price on the wire and the keeper's cats all run without eyes.
        // The optional second token picks the first stock item whose base record id contains it.
        //
        // NOT split from the right the way `itemtest` and `boxtest` are, and the reason is a fact rather than
        // a convenience: those two take a COUNT, so their last token is ambiguous; this one does not. A
        // building instance id has no spaces in it - every id `boxtest` has ever printed is one token - so
        // the first token is the key and the second, if there is one, is the sid. A third token is refused
        // out loud rather than quietly folded into one of the first two.
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        std::vector<std::string> tok; std::string t;
        {
            std::istringstream ts(rest);
            while (ts >> t) tok.push_back(t);
        }
        // P7d. TWO MODE WORDS may appear anywhere among the tokens and are taken out before the key and
        // the sid are read: `npc` forces the OLD purchase path (Inventory::buyItem, what an NPC shopper
        // runs) so the two paths can be compared in one run, and `stack` lets the pick take a stack of more
        // than one - which buys a CLONE and rings no seller-side hook, a different experiment that the log
        // line then names. They are matched EXACTLY, so a record id that merely contains "npc" is still a
        // perfectly good sid; a sid that IS the word "npc" cannot be asked for, and that is stated here
        // rather than discovered.
        // T-1 B4-1: a THIRD mode word, `sell` - the buyer SELLS one single non-money item of its own main grid to that
        // counter's trade window (the player's right-click, as packbuytest sell); the sid then picks the SELLER's item.
        // sell goes alone: with npc or stack it is refused as usage.
        int buytestNpc = 0, buytestStack = 0, buytestSell = 0;
        int buytestPack = 0;   /* T-736 TEST-ONLY: `pack` (buytest keeper ... sell only) - the sale leaves from the worn backpack's window */
        int buytestCats = -1, buytestCatsBad = 0;   /* T-164 B4-1: `cats=<n>` (buytest keeper only) */
        int buytestHold = 0, buytestHoldBad = 0;   /* T-1120 TEST-ONLY: `hold=<s>` (buytest keeper's plain buy only) */
        std::vector<std::string> arg;
        for (size_t bi = 0; bi < tok.size(); ++bi)
        {
            if (tok[bi].compare(0, 5, "cats=") == 0) { if (tradecharge::ParseCats(tok[bi].c_str(), &buytestCats) == 0) buytestCatsBad = 1; continue; }
            { const int hs = keeperaim::HoldSecs(tok[bi].c_str()); if (hs >= 0) { if (hs == 0 || buytestHold != 0) buytestHoldBad = 1; else buytestHold = hs; continue; } }   /* T-1120 */
            if (tok[bi] == "npc") { buytestNpc = 1; continue; }
            if (tok[bi] == "stack") { buytestStack = 1; continue; }
            if (tok[bi] == "sell") { buytestSell = 1; continue; }
            if (tok[bi] == "pack") { buytestPack = 1; continue; }
            arg.push_back(tok[bi]);
        }
        // T-164 B4-0 (TEST LEVER): `buytest keeper <n|ghost|own|counter=<key text>> [sell] [cats=<n>]` - the FIRST key token being
        // exactly `keeper` selects BuyTestKeeper (items.cpp): n = a row of the last `keeperlist`, ghost = a keeper whose home area
        // the other game holds (local stock preferred, not required), own = a keeper whose stocked pieces this game all holds,
        // counter=<text> = PINNED to the keeper whose counter's position key contains <text>. lev343-aim (owner 343 b): every form
        // aims only at a counter the trade can take stock from (BuyTest's own stock-grid test) and chooses by squad id and leader
        // uid, never load order (src/common/keeperaim.h). The buyer is walked to the keeper first (B4-0b). The word `keeper` alone
        // therefore can no longer be a key substring for the old form.
        // T-736 (TEST LEVER): `buytest keeper <...> sell pack` - the sale leaves from the window of the backpack the buyer wears (the
        // window the engine opens beside the buyer's own when the trade window opens), through the same right-click call; refused out
        // loud when no backpack is worn or its window is not open. `pack` goes only with `sell`, so the word cannot be a key for the old form.
        // `buytest char <uid|name=<text>> sell [cats=<n>]` (TEST LEVER): the buyer is put beside that character and sells it one item
        // through the player's right-click with no home or pack test (items.cpp BuyTestChar) - a keeper with no home building, or
        // another game's copy of one. name=<text>: the nearest loaded character outside the player's faction whose name contains <text>
        // ('_' reads as a space), for runs where the uid is not known beforehand. The word `char` can no longer be a key for the old form.
        // T-608 T1389 (TEST LEVER): `buytest keeper <n|ghost|own|counter=<key text>> npc [stack] [cats=<n>]` - the same aim, but the
        // purchase is Inventory::buyItem (the NPC purchase path) with this game's own character as the buyer, so it passes the NPC
        // purchase gate (items.cpp ItNpcBuyGateAt) exactly as an NPC's purchase: from another player's counter it is refused here and
        // sent to that player's game (`[ITEMS] npcBuy SENT`); `stack` lets the pick take one unit of a stack. npc goes only with a buy;
        // stack only with npc. The forms are keeperaim::KeeperForm (offline-tested); every form before T1389 is unchanged.
        // T-1120 (TEST LEVER): `buytest keeper <n|ghost|own|counter=<key text>> hold=<s> [cats=<n>]` - the same aim and walk, the
        // trade window opened by the same call, but NOTHING IS BOUGHT and the window stays open s seconds (1-30), then the main-thread
        // tick closes it through the lever's one close (items.cpp ItBtHoldDrive) - so another game's stock answer can land in an open
        // window. Lines `[BUYHOLD] window #n ... held <s> s` and `... closed after hold`. Refused while a window is held. hold= goes
        // only with the plain buy (keeperaim::KeeperHoldForm, offline-tested); without it every form is unchanged.
        if (!arg.empty() && arg[0] == "char")
        {
            int cbad = (arg.size() != 2 || buytestSell == 0 || buytestNpc != 0 || buytestStack != 0 || buytestPack != 0 || buytestCatsBad != 0
                        || buytestHold != 0 || buytestHoldBad != 0) ? 1 : 0;   /* T-1120: hold= is buytest keeper's only */
            unsigned long long cu = 0;
            std::string cname;
            if (cbad == 0 && arg[1].compare(0, 5, "name=") == 0) { cname = arg[1].substr(5); if (cname.empty()) cbad = 1; }
            else if (cbad == 0)
            {
                for (size_t d = 0; d < arg[1].size() && cbad == 0; ++d)
                { if (arg[1][d] < '0' || arg[1][d] > '9' || d >= 10) cbad = 1; else cu = cu * 10 + (unsigned long long)(arg[1][d] - '0'); }
                if (cbad == 0 && (cu == 0 || cu > 0xFFFFFFFFull)) cbad = 1;
            }
            for (size_t d = 0; d < cname.size(); ++d) if (cname[d] == '_') cname[d] = ' ';
            if (cbad != 0) WriteStatus("error buytest char usage: buytest char <uid|name=<text>> sell [cats=<n>]");
            else WriteStatus(coop::BuyTestChar((unsigned int)cu, cname, 1, buytestCats) ? "ok buytest char" : "error buytest char");
        }
        else if (!arg.empty() && arg[0] == "keeper")
        {
            const int kform = keeperaim::KeeperHoldForm(keeperaim::KeeperForm((int)arg.size(), buytestNpc, buytestStack, buytestSell, buytestPack, buytestCatsBad),
                                                        buytestSell, buytestHold, buytestHoldBad);   /* T-608 T1389; T-1120 hold= */
            if (kform == keeperaim::kFormBad) WriteStatus("error buytest keeper usage: buytest keeper <n|ghost|own|counter=<key text>> [sell [pack] | npc [stack] | hold=<1-30>] [cats=<n>]");
            else if (coop::BuyTestHoldBusy() != 0) WriteStatus("error buytest keeper: a trade window is already held open by hold= - it closes by itself when its seconds are up");   /* T-1120 */
            else WriteStatus(coop::BuyTestKeeper(arg[1], (buytestSell != 0) ? ((buytestPack != 0) ? 2 : 1) : 0, buytestCats, (kform == keeperaim::kFormNpc) ? 1 : 0, buytestStack, buytestHold)
                             ? (buytestHold != 0 ? "ok buytest keeper held" : "ok buytest keeper") : "error buytest keeper");
        }
        else if (arg.empty() || arg.size() > 2 || buytestCats >= 0 || buytestCatsBad != 0 || buytestPack != 0 || buytestHold != 0 || buytestHoldBad != 0 || (buytestSell != 0 && (buytestNpc != 0 || buytestStack != 0))) { WriteStatus("error buytest usage"); }
        else
        {
            const std::string want = (arg.size() > 1) ? arg[1] : std::string();
            WriteStatus(coop::BuyTest(arg[0], want, buytestNpc, buytestStack, buytestSell)
                        ? "ok buytest" : "error buytest");
        }
        finished = true;
    }
    else if (verb == "traderlist")
    {
        // traderlist   - T-1 B0 (TEST, read-only): every loaded trader squad - leader, which game runs each member, each pack's
        // digest and item count, then `[TRADER] list squads= splitSquads= members=`. items.cpp TraderList.
        WriteStatus(coop::TraderList() ? "ok traderlist" : "error traderlist");
        finished = true;
    }
    else if (verb == "packbuytest")
    {
        // packbuytest [ghost|own] [stack|sell] [goto] [cats=<n>]   - T-1 B0: stack = one unit off a stacked item, sell = one single item
        // of the buyer's to the trader; candidates are trader squads' leaders (items.cpp TlSquads). T-182: cats=<n> (any position)
        // sets the buyer's purse to n first, as buytest keeper cats=<n> does (logged `[STORE] packbuytest cats`).
        // packbuytest [ghost|own]   - par23 (parity P23), TEST LEVER: buy ONE single item out of a loaded wandering
        // trader's pack through the player's right-click path with the money window open. ghost (default): a trader
        // the other game writes - since T-1 B5 the trade is asked of that game (the shop road); own: the control, the engine's trade.
        // T-1 B5: [match|nomatch] (sell), [all] (the shift flag around the call), [sid=<baseSid>], and `packbuytest own
        // packfill=<room> [sid=<baseSid>]` (fill the caravan's packs, leave <room> units of room - no trade). Parsed in items.cpp.
        // T-1 B5 fold 2: [trader=spawned|trader=<uid>] on every form (goto and packfill too) keeps ONE trader squad - spawned: this
        // game's last traderspawn, else the nearest loaded Traders Guild trader squad; <uid>: the squad with that member.
        // par23b: `packbuytest [ghost|own] goto` only moves the buyer next to the nearest candidate (run the plain
        // form ~3 s later: it trades with that candidate and puts the buyer back). Parsed in items.cpp PackBuyTest.
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        WriteStatus(coop::PackBuyTest(rest) ? "ok packbuytest" : "error packbuytest");
        finished = true;
    }
    else if (verb == "bagtest")
    {
        // bagtest wear <who> <packSid|auto> | put <who> <sid> [count] | list <who> | out <who> <x> <y> | take <ghost> <x> <y>
        // | out <who> sid <baseSid> | take <ghost> sid <baseSid> | unwear <who> | wearback <who>   (bag23 lever: by record; a pack move with its contents)
        // | wear <who> <packSid|auto> <sid> [count] (worn and filled) | tobox <who> <boxKey> (a new pack holding the worn pack's rows, put
        // into that box; the worn pack untouched) | emptyground <packSid> (the shown pack on another game's ground, empty from now on) | inbox <boxKey> [who] (read-only: every pack in that box and its rows, then who's pack)
        // (out / take: bag23 part 2 - one inner item of a pack to main, on our own character / out of the other game's)   - inv3a TEST lever (inv3-backpack-design.md
        // phase 1 test): create and wear a backpack on THIS game's own character, put items into it, or list any loaded
        // character's pack (read-only). <who> is `me`, `peer` or a name substring (coop::BagTestCommand).
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::BagTestCommand(Trim(rest)));
        finished = true;
    }
    else if (verb == "itemgive")
    {
        // itemgive <mine> <section> <x> <y> <ghost>   - inv3a TEST lever: the GIVE twin of itemtake (coop::ItemGive).
        std::string mineWho, sec, ghostWho; int gx = -1, gy = -1;
        if (!(is >> mineWho >> sec >> gx >> gy >> ghostWho)) WriteStatus("error itemgive usage: itemgive <me|name> <section> <x> <y> <peer|name>");
        else WriteStatus(coop::ItemGive(mineWho, sec, gx, gy, ghostWho) ? "ok itemgive" : "error itemgive");
        finished = true;
    }
    else if (verb == "itemtake")
    {
        // itemtake box:<boxKey> <section> <x> <y> [qty]   - the same, out of that loaded storage box: on a game that does not
        // write the box (another player's box) the take is shown at once and asked of the writer, undone on its refusal.
        // itemtake spawned:<Template>[#k] | name:<Name>[#k] <section> <x> <y> [qty]   - T-1260 TEST-ONLY: the character may also be spawned:
        // or name: (coop::LeverNameUid, as `attack` reads its victim); the character with the picked uid is the source (coop::ItemTake).
        // itemtake <name substring> <section> <x> <y> [qty]   - E34: take the item at (section, x, y) out of a
        // LOADED character this game does NOT own (a ghost) and put it into the local player's first
        // player-faction character, through the engine's own transfer calls - so the item hooks ring a REMOVE
        // on the ghost and an ADD on the player carrying the SAME Item object, which is the pair E22b's
        // request path is recognised by. Omit qty for the whole stack; that is the form that rings the pair.
        //
        // The rest of the line is read with getline, because a name like `Dust King` is two tokens, and it is
        // split FROM THE RIGHT. x, y and qty are all digits, so the number of TRAILING all-digit tokens says
        // whether a qty was given: three means `x y qty`, two means `x y`. A name that ends in a number
        // ("Guard 12") is safe, because its digits are not trailing. A SECTION whose name is all digits would
        // be misread; that is stated rather than guarded, because no section on this install is called "7".
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        std::vector<std::string> tok; std::string t;
        {
            std::istringstream ts(rest);
            while (ts >> t) tok.push_back(t);
        }
        size_t end = tok.size(), trail = 0;
        while (trail < 3 && trail < tok.size())
        {
            const std::string& w = tok[tok.size() - 1 - trail];
            bool digits = !w.empty();
            for (size_t i = 0; i < w.size(); ++i) if (w[i] < '0' || w[i] > '9') digits = false;
            if (!digits) break;
            ++trail;
        }
        int qty = 0;
        if (trail >= 3 && tok.size() >= 5) { qty = atoi(tok[end - 1].c_str()); --end; }
        if (end < 4) { WriteStatus("error itemtake usage"); }
        else
        {
            const int ty = atoi(tok[end - 1].c_str());
            const int tx = atoi(tok[end - 2].c_str());
            const std::string sec = tok[end - 3];
            std::string nm;
            for (size_t i = 0; i + 3 < end; ++i) { if (i != 0) nm += " "; nm += tok[i]; }
            WriteStatus(coop::ItemTake(nm, sec, tx, ty, qty) ? "ok itemtake" : "error itemtake");
        }
        finished = true;
    }
    else if (verb == "cursortest")
    {
        // cursortest open <boxKey> | close | pick <boxKey|me|peer> <section> <x> <y> [all] | drop <boxKey|me|peer> <section> <x> <y> [merge]
        // | back | list   - p105h TEST-ONLY lever (p105 design 10 / 15.1 / 15.2): the engine's own cursor pickup 0x712DD0 (the mouse
        // position set to the square around the call), drop 0x714990 (the square's top-left pixel) and return 0x70D000, on a container
        // whose window is open (open = the engine's loot open, boxopen's road). One [ITEMS] p105 cursortest line each (coop::CursorTestCommand).
        // | ground [x y]   - T-1533 (owner 1960) TEST-ONLY: the cursor item let go over open ground through the engine's own HOOKED
        // release-over-no-window 0x712AD0 (mouse set to x y, default the screen's middle), as a person's let-go (items.cpp cursortest ground).
        // T-1549 (T3543) TEST-ONLY containers `shop` (the open trade window's shop side) and `mypack` (the pack `me` wears, its window opened
        // by the engine with the trade window); `pick shop sid:<baseSid>|#<k> [all]` finds the shop item's square (items.cpp P105ShopFind).
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::CursorTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "boxmove")
    {
        // boxmove <boxKey> <section> <fx> <fy> <tx> <ty> [n]   - p105h TEST-ONLY lever: n units (the whole item when omitted or >= its
        // count) from one square of a box to a FREE square of the same box, through the engine's own take-out + add, so the drain
        // sees a one-tick drag inside one container. boxmove <fromKey> <section> <fx> <fy> <toKey> [n] (T-159): the same into the
        // first free square of that section of ANOTHER box. One [ITEMS] p105 boxmove line (coop::BoxMoveCommand).
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BoxMoveCommand(Trim(arg))); finished = true;
    }
    else if (verb == "holdtest")
    {
        // holdtest delay <s> [n] | refusenext <gone|busy|policy> | keepnext [s] | list   - P105 build 2 TEST-ONLY lever (design 10.3): on
        // the WRITER, the next n HOLD / LAND requests are kept unprocessed for s seconds and released in arrival order; the next HOLD is
        // refused with that reason; the next LAND served is KEPT (no room) and its retries wait s seconds (default 20, 0 = retried as
        // normal); or its hold rows are listed. One [ITEMS] p105 holdtest line each (coop::HoldTestCommand).
        // holdtest notwriter next   - the next LAND served as the writer is refused not-the-writer at the final count (answered gone, parked).
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::HoldTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "itemrefuse")
    {
        // itemrefuse next confirm|request | off | show   - TEST-ONLY lever: the next ITEM_CONFIRM (or ITEM_REQUEST) this game receives is
        // refused by the reader as a malformed backpack block, so the refused-here answer runs. One-shot. One [ITEMS] itemrefuse line each
        // (coop::ItemRefuseCommand); a firing logs [ITEMS] itemrefuse fired.
        // itemrefuse next take [gone|short|wrong]   - the next TAKE request this game is asked (direction 0: not a HOLD / LAND hand-back,
        // give, shop trade or ground take) is refused by the take decision itself, after decoding, as that reason (default gone). One-shot.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::ItemRefuseCommand(Trim(arg))); finished = true;
    }
    else if (verb == "handtest")
    {
        // handtest fill <otherSlot> <n 1-256> [dst|src]   - T-1181 TEST-ONLY lever: n open hand-over lines naming that other player are
        // written to pp.handover through the real write, so the caps apply (64 open lines per other player - peerFull; 256 lines - lineFull).
        // The lines name holder slot 7357 (no real hand-over does): they stay open and no item is ever built from them. dst (default) =
        // receiver `in` lines, src = holder `held` lines. A slot no player holds counts as well (never asked about).
        // handtest unread <n 1-256>   - n lines this build cannot read appended to pp.handover; the load path then moves them to
        // pp.handover.unread at once (unreadMoved). handtest count   - both files' lines by role, state and other player (read only).
        // handtest clear-test   - the lever's own lines taken out of both files. Refused with no records store open. One [HAND] handtest
        // line each (coop::HandTestCommand).
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::HandTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "platoonwipe")
    {
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        /* `platoonwipe from:copysquad` (TEST-ONLY, T-1575 F2456 staging): the squad the last copysquad moved its copy out of */
        if (rest == "from:copysquad")
        {
            rest = coop::CopySquadLastFromId();
            DebugLog("[STORE] platoonwipe from:copysquad -> '" + rest + "'" + (rest.empty() ? " - no copysquad move yet, refused" : ""));
        }
        if (rest.empty()) WriteStatus("error platoonwipe: no squad id");
        else WriteStatus(coop::PlatoonWipe(rest) ? "ok platoonwipe" : "error platoonwipe"); finished = true;
    }
    // clearnear <x> <z> <r> | clearnear here <r> - owner 1205 a, TEST-ONLY (store.cpp ClearNearLever): every awake outside squad with
    // a member within r of (x, z) - `here`: of this game's watched player character - that this game runs is removed through the
    // platoonwipe path (wandering groups only); player-side squads, the run's own spawns, a town's own squads and squads another game
    // runs are kept. [CLEARNEAR] lines.
    else if (verb == "clearnear")
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::ClearNearLever(Trim(rest))); finished = true;
    }
    // zonedamage <zone id> before|after|mirror <offset> <length> - T-1243, TEST-ONLY (store.cpp ZoneDamageLever): the next send of that area
    // record (mirror, owner 1523: this game's next mirror write of it - the mirror FILE is damaged after the write, the kept table follows);
    // record by this game has <length> bytes from <offset> set to zero, before this game's check (it must not send it) or after it
    // (the world server must refuse it). One use per arming. [ZONEDAMAGE] lines.
    else if (verb == "zonedamage")
    {
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::ZoneDamageLever(Trim(rest))); finished = true;
    }
    else if (verb == "announce")
    {
        // announce name <Name> [peer] | announce <uid> [peer]   - T-1379 TEST-ONLY: this game's own NPC starts an announcement through
        // the arrival task's own entry (event 2) at the next safe point; [TALK] announce lines (speech.cpp AnnounceArm / AnnounceDrain)
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::AnnounceArm(arg)); finished = true;
    }
    else if (verb == "platoonnudge")
    {
        // platoonnudge <worldId words...> <dx> <dz>   - move a named awake platoon (the id may contain spaces: the last two tokens are dx dz)
        // platoonnudge raid <dx> <dz>                 - T-1379: the newest own raid squad noted on this game ([STORE] own raid squad noted .. id=)
        // platoonnudge raidat <x> <z>                 - T-1381: the newest raid squad run here (own noted or a lent copy built here) moved so its first member stands at x, z ([STORE] platoonnudge raidat line)
        // platoonnudge name <Name> <dx> <dz>          - T-1557 (TEST-ONLY): the squad of the nearest character named <Name> ('_' = a space, as `tasks name`), remembered
        // platoonnudge same <dx> <dz>                 - T-1557 (TEST-ONLY): the squad the last `name` form picked ([STORE] platoonnudge name|same lines)
        // platoonnudge hold <x> <z> name <Name>    - T-1552 (TEST-ONLY): the nearest character named <Name> that this game drives (a squad's
        //                                             leader) is put on (x, z) at the terrain's height, given the engine's own 'Holding
        //                                             position' order there and kept there (store.cpp NpcHoldArm / NpcHoldTick; the rules in
        //                                             src/common/npchold.h) - [cmd] / [STORE] platoonnudge hold lines
        // platoonnudge hold off                     - T-1552 (TEST-ONLY): every such hold ends (the world teardown ends them too)
        std::vector<std::string> toks; std::string tk; while (is >> tk) toks.push_back(tk);
        if (!toks.empty() && toks[0] == "hold")
        {
            if (toks.size() == 2 && toks[1] == "off") WriteStatus(coop::NpcHoldOff());
            else if (toks.size() < 5 || toks[3] != "name") WriteStatus("error platoonnudge hold usage: platoonnudge hold <x> <z> name <Name> | platoonnudge hold off");
            else
            {
                const float hx = (float)atof(toks[1].c_str()), hz = (float)atof(toks[2].c_str());
                std::string words; for (size_t i = 4; i < toks.size(); ++i) { if (!words.empty()) words += " "; words += toks[i]; }
                const std::string nameKey = coopsay::TalkPersonKey(words);
                unsigned int nu = 0; float nd = -1.0f, hy = 0.0f; std::string nn, why;
                ::Character* nc = nameKey.empty() ? 0 : coop::LeverNearestNamed(nameKey, coop::kLeverPickAny, 0, 1.0e30f, &nu, &nd, &nn, &why);
                if (nc == 0) { if (nameKey.empty()) why = "no name given"; else if (why.empty()) why = "no character of that name"; }
                else if (nu == 0 || !net::IsUidMine(nu)) why = "the nearest such character ('" + nn + "') is not driven by this game";
                else if (coop::GroundTerrainHeightAt(hx, hz, &hy) != 1) why = "no terrain answers at that spot";
                DebugLog("[cmd] platoonnudge hold name '" + nameKey + "' -> " + (why.empty() ? "uid=" + std::to_string((unsigned long long)nu) + " '" + nn + "' dist=" + std::to_string((long long)nd) : "REFUSED: " + why));
                if (!why.empty()) WriteStatus("error platoonnudge hold: " + why);
                else
                {
                    const std::string ans = coop::NpcHoldArm(nu, nn, hx, hy, hz);
                    if (ans.compare(0, 3, "ok ") == 0)
                    {
                        const bool ord = coop::InjectOrder(nc, coopnpchold::kHoldOrderTask, 0, Ogre::Vector3(hx, hy, hz));
                        DebugLog("[cmd] platoonnudge hold uid=" + std::to_string((unsigned long long)nu) + " the engine's own Holding position order task=" + std::to_string((long long)coopnpchold::kHoldOrderTask) + " ok=" + (ord ? "1" : "0"));
                    }
                    WriteStatus(ans);
                }
            }
        }
        else if (toks.size() < 3) { WriteStatus("error platoonnudge usage"); }
        else
        {
            const float dx = (float)atof(toks[toks.size() - 2].c_str()), dz = (float)atof(toks[toks.size() - 1].c_str());
            std::string id; for (size_t i = 0; i + 2 < toks.size(); ++i) { if (i) id += " "; id += toks[i]; }
            /* T-1557 (TEST-ONLY): `name <Name>` - the squad of the nearest loaded character named <Name> (LeverNearestNamed,
               kLeverPickAny, as `tasks name`), by the id the store keys it by (StoreBoundIdOf); remembered for `same` - the squad
               the last `name` form picked, so later steps never re-pick by distance. A squad's id is decided at run time. */
            static std::string s_nudgeNamedId;
            std::string pickWhy;
            if (toks[0] == "name")
            {
                id.clear();
                std::string words; for (size_t i = 1; i + 2 < toks.size(); ++i) { if (!words.empty()) words += " "; words += toks[i]; }
                const std::string nameKey = coopsay::TalkPersonKey(words);
                unsigned int nu = 0; float nd = -1.0f; std::string nn, why; coop::SquadView sv;
                ::Character* nc = nameKey.empty() ? 0 : coop::LeverNearestNamed(nameKey, coop::kLeverPickAny, 0, 1.0e30f, &nu, &nd, &nn, &why);
                if (nc == 0) pickWhy = nameKey.empty() ? std::string("usage platoonnudge name <Name> <dx> <dz>") : why;
                else if (coop::ReadSquadOf(nc, &sv) != 1 || sv.platoon == 0) pickWhy = "the character named '" + nn + "' is in no readable squad";
                else if ((id = coop::StoreBoundIdOf(sv.platoon)).empty()) pickWhy = "its squad's id could not be read";
                else s_nudgeNamedId = id;
                DebugLog("[STORE] platoonnudge name '" + nameKey + "' -> " + (pickWhy.empty()
                    ? "uid=" + std::to_string((unsigned long long)nu) + " '" + nn + "' dist=" + std::to_string((long long)nd) + " squad '" + id + "' (remembered for `platoonnudge same`)"
                    : "REFUSED: " + pickWhy));
            }
            else if (toks[0] == "same" && toks.size() == 3)
            {
                id = s_nudgeNamedId;
                if (id.empty()) pickWhy = "no squad picked by `platoonnudge name` yet";
                DebugLog("[STORE] platoonnudge same -> " + (pickWhy.empty() ? "squad '" + id + "' (the last `platoonnudge name` pick)" : "REFUSED: " + pickWhy));
            }
            if (!pickWhy.empty()) WriteStatus("error platoonnudge: " + pickWhy);
            else WriteStatus(coop::PlatoonNudge(id, dx, dz) ? "ok platoonnudge" : "error platoonnudge");
        }
        finished = true;
    }
    else if (verb == "squadnudge")
    {
        // squadnudge <dx> <dz>   - M-D step 2 harness: move the first squad I own by (dx, dz) into the other side's sector.
        float dx = 0, dz = 0;
        if (!(is >> dx >> dz)) { WriteStatus("error squadnudge usage"); }
        else { WriteStatus(coop::SquadNudge(dx, dz) ? "ok squadnudge" : "error squadnudge"); }
        finished = true;
    }
    else if (verb == "peerfaction")
    {
        // peerfaction <name> - P3: create (or rename) the peer faction as if the peer's player faction were called <name>.
        std::string name; std::getline(is, name); size_t s0 = name.find_first_not_of(" \t"); name = (s0 == std::string::npos) ? std::string() : name.substr(s0);
        Faction* f = coop::PeerFactionForTest(name.empty() ? std::string("Nameless") : name);
        WriteStatus(f ? "ok peerfaction" : "error peerfaction failed");
        finished = true;
    }
    else cmdChainC = true;   /* no verb of the second part - try the third */
    if (cmdChainC)
    {
    if (verb == "savesquadclash")   /* T-710 TEST-ONLY: `savesquadclash` or `savesquadclash <ownId>|<copyId>` (squad ids hold spaces) - the other player's
                                      copy-squad file copied over this game's own squad file in the last save's folder, before a reload (store.cpp
                                      OwnSaveSquadClash); refused and logged when an id holds '/', '\', ':' or '..', either file is missing, or
                                      the files are not a copy squad's and this game's own of that save. No gate in the mod's own paths reads it. */
    {
        std::string rest; std::getline(is, rest);
        std::string st;
        coop::OwnSaveSquadClash(Trim(rest), &st);
        WriteStatus(st);
        finished = true;
    }
    else if (verb == "profile")
    {
        /* prof1 (TEST, until the profile screen): `profile new <name>` asks the world for a new profile of this player;
           `profile delete <n>` deletes one - its save folder and records store are deleted for good when the world's answer comes back. */
        std::string sub; is >> sub;
        std::string rest; std::getline(is, rest); size_t s0 = rest.find_first_not_of(" \t"); rest = (s0 == std::string::npos) ? std::string() : rest.substr(s0);
        bool ok = false;
        if (sub == "new") ok = coop::StoreProfileRequest(1, 0, rest);
        else if (sub == "import") ok = coop::StoreSpImportRequest(rest, rest);   /* T-1096 TEST-ONLY: NEW PROFILE's IMPORT road - a new profile named after the single-player save folder <rest> */
        else if (sub == "importwith")   /* T-1383 TEST-ONLY: `profile importwith <ask 0-3> <folder>` - the same road with the creator's tick boxes (1 dead, 2 relations, 3 both); the world decides whether this profile is its creator */
        {
            const size_t sp = rest.find(' ');
            const std::string a = sp == std::string::npos ? std::string() : rest.substr(0, sp), f = sp == std::string::npos ? std::string() : rest.substr(sp + 1);
            if (a.size() == 1 && a[0] >= '0' && a[0] <= '3' && !f.empty()) ok = coop::StoreSpImportRequest(f, f, (unsigned)(a[0] - '0'));
        }
        else if (sub == "delete") ok = coop::StoreProfileRequest(2, (unsigned)std::atoi(rest.c_str()), std::string());
        WriteStatus(ok ? "ok profile " + sub : std::string("error profile (use: profile new <name> | profile import <folder> | profile importwith <0-3> <folder> | profile delete <n>; the notebook link must be up)"));
        finished = true;
    }
    else if (verb == "renamemyfaction")
    {
        // renamemyfaction <name>       - the engine's write on this game's player faction (setName + the record), with no FACTION tab check:
        //                                 a rename the other games have not heard of yet (the world judges it: T-368 kind 5)
        // renamemyfaction tab <name>   - TEST-ONLY (T-368): the FACTION tab's name box gets <name> and its Enter - Kenshi's own handler,
        //                                through the mod's check of the world's faction names (ui.cpp UiFactionTabRename)
        std::string name; std::getline(is, name); size_t s0 = name.find_first_not_of(" \t"); name = (s0 == std::string::npos) ? std::string() : name.substr(s0);
        if (name.compare(0, 4, "tab ") == 0)
        {
            const std::string typed = name.substr(4);
            WriteStatus(coop::UiFactionTabRename(typed) ? "ok renamemyfaction tab" : "error renamemyfaction tab");
        }
        else WriteStatus(coop::RenameMyFaction(name) ? "ok renamemyfaction" : "error renamemyfaction");
        finished = true;
    }
    else if (verb == "boxlist")
    {
        // boxlist [<x>,<y>|all] [<page>]   - P7i: print every loaded building that carries an inventory, with its FULL
        // building instance id, so a plan can name a real box instead of guessing a needle. T232 sent
        // `boxtest rebirth ...` and missed; `buildings` above prints per-faction counts and not one id, so
        // there was nothing to look the right id up in. No argument = ring 1 of the player's sector, `<x>,<y>`
        // re-centres that ring, `all` = every loaded zone; a trailing number is the PAGE. Read-only: boxlist
        // creates nothing, moves nothing and sends nothing - it only reads and prints.
        /* P8a (F627 / T236 READOUT-b D-1): THE WHOLE REST OF THE LINE, not one whitespace token.  P7y put the
           two-argument parse in ItListWindowOf and left this line reading `is >> arg`, so `boxlist all 2` arrived
           as "all" and printed page 1 again - while the build's own hint told the operator to type exactly that.
           Only the one-token forms worked, and T236b's box-key diff was taken with the wrong window because of it. */
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BoxListCommand(Trim(arg))); finished = true;
    }
    else if (verb == "settingsdump")
    {
        // settingsdump   - settings1 S1 (docs/design-settings1.md s5): [SETTINGS] advanced(save), [SETTINGS] gameplay and
        // [MODS] fingerprint, the same three lines the link and world-live edges print. Read-only: writes and sends nothing.
        WriteStatus(coop::SettingsDumpCommand()); finished = true;
    }
    else if (verb == "advset")
    {
        // advset <key> <value>   - settings2 S2 (TEST-ONLY lever): key = cod ep gdm bs nnm rs ps ht bl ae dh (or gp.<key>).
        // On the world's authority: sets the live advanced option and records it through the same change path as any
        // own change (the notebook stores it and broadcasts it to every game). On any other game: REFUSED here and
        // logged; the offer still goes up so the notebook logs its own refusal. Nothing else is changed.
        std::string k, v; is >> k >> v;
        WriteStatus(coop::SettingsAdvSetCommand(k, v)); finished = true;
    }
    else if (verb == "gtset")
    {
        // gtset <key> <value>   - settings4 S4 (TEST-ONLY lever): key = pop squad raidsize raidfreq attacks limbloss civ (or gt.<key>).
        // On the world's authority: sets the live gameplay-tab value (settings.cfg is not written) and records it as an own
        // change, so the notebook stores it and every other game follows it. On any other game: REFUSED and logged; the
        // offer still goes up so the notebook logs its own refusal.
        std::string k, v; is >> k >> v;
        WriteStatus(coop::SettingsGtSetCommand(k, v)); finished = true;
    }
    else if (verb == "lentcopytp")   /* T-1385 TEST-ONLY */
    {
        // lentcopytp <units 0..3000> [waitS 0..600, default 300] - T-1385 (TEST-ONLY): this game's player to <units> from its newest
        // lent copy that woke here and now sleeps KEPT, toward its area's centre (store.cpp LentCopyKeptAsleepPoint), on the terrain;
        // WAITS up to waitS s for one (LentTpWaitStep); [RAIDLEND] T-1385 lines
        std::string us, ws, extra; int waitS = 300; long units = -1;
        if (is >> us) { char* e = 0; const long v = std::strtol(us.c_str(), &e, 10); units = (e != us.c_str() && *e == 0 && v >= 0 && v <= 3000) ? v : -1; }
        if (is >> ws) { char* e = 0; const long v = std::strtol(ws.c_str(), &e, 10); waitS = (e != ws.c_str() && *e == 0 && v >= 0 && v <= 600) ? (int)v : -1; }
        if (units < 0 || waitS < 0 || (is >> extra)) WriteStatus("error lentcopytp usage: lentcopytp <units 0..3000> [waitS 0..600, default 300]");
        else
        {
            g_lentTpArmed = false;   /* a new command replaces a wait still pending */
            g_lentTpUnits = (float)units; g_lentTpWaitS = waitS;
            std::string line;
            const int rc = LentTpTry(&line);
            std::ostringstream wo; wo << waitS;
            if (rc == 1) WriteStatus("ok lentcopytp " + line);
            else if (rc == -1) WriteStatus("error lentcopytp: " + line);
            else if (waitS > 0)
            {
                const DWORD now = ::GetTickCount();
                g_lentTpUntil = now + (DWORD)waitS * 1000; g_lentTpNext = now + 500; g_lentTpArmed = true;
                DebugLog("[RAIDLEND] TEST-ONLY lentcopytp: waiting up to " + wo.str() + " s for a lent copy that woke here to sleep kept here");
                WriteStatus("ok lentcopytp: waiting up to " + wo.str() + " s for a lent copy that woke here to sleep kept here");
            }
            else WriteStatus("error lentcopytp: no lent copy that woke here sleeps kept here");
        }
        finished = true;
    }
    else if (verb == "raidnow")
    {
        // raidnow <faction name>   - T-1122 TEST-ONLY lever (towngen.cpp RaidNowLever): starts one campaign of the faction now,
        // without the dice, through the engine's own target finder and campaign start; the raid squads then show on [TOWN] raid
        // creation lines. Name may have spaces. [RAID] raidnow target / started lines, or one no target / busy / error line.
        // raidnow <faction name> kind <name piece|#index>   - T-1122 kind choice (owner 1500 a): starts the kind the piece (upper /
        // lower case alike) or place names; none = one [RAID] raidnow kind not found line listing every kind.
        // raidnow roller <faction name> [kind ..] | raidnow roller status   - T-1122 roller (owner 1577 c, TEST-ONLY): that war manager rolls now
        // for every offline teammate this game covers, through the roller's own road (towngen.cpp RaidRollLever); [RAIDROLL] lines.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::RaidNowLever(rest)); finished = true;
    }
    else if (verb == "raidqueue")
    {
        // raidqueue <faction name> [delay hours]   - T-1555 queued campaigns, TEST-ONLY lever (towngen.cpp RaidQueueLever): QUEUES one
        // campaign of the faction at the player's base (the kind raidnow would start, dice skipped) through the engine's own campaign
        // queue 0x9C8540, as the dialogue does; the delay (default 0.5 h, 0..240) is both ends of the engine's random delay. Name may
        // have spaces. One [RAID] raidqueue queued / NOT queued line, or an error line; the hook's [RAIDREC] waiting write line follows.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::RaidQueueLever(rest)); finished = true;
    }
    else if (verb == "researchlist")
    {
        // researchlist [<x>,<y>|all] [<page>]   - loot2a (T333, docs/design-loot2.md s4 "L2a probe"): every RESEARCH item
        // (item+0x180 "artifact" != 0) in every loaded box in the window, with the box's id, position key and holder, so
        // A and B can be diffed before any instancing is built. Same window/page argument as boxlist, whole rest of the
        // line (F627). Read-only: it creates, moves and sends nothing.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::ResearchListCommand(Trim(arg))); finished = true;
    }
    else if (verb == "carryread")
    {
        // carryread [<tag>] [full] - TEST-ONLY, read-only (store.cpp CarryReadCommand): this player's finished research, map
        // knowledge and faction standings, each as a count and an exact sum on a [CARRY] line, so a read before RESET WORLD and
        // one after it compare; full adds every row.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::CarryReadCommand(Trim(arg))); finished = true;
    }
    else if (verb == "carryset")
    {
        // carryset research <techStringID|any> | map <townStringID|town name|any> [explored] | standing <faction> - TEST-ONLY
        // lever (store.cpp CarrySetCommand): one change of each through the engine's own setter, made before the reset so that
        // carryread's before and after are not a new game's defaults. [CARRY] set lines (standing: the [REL] change line).
        // carryset map / recent also take a town's key, <record>@<x>,<z> (townlist prints it): the one name that tells towns of one
        // record apart. carryset mapform old|new: pp.map written as older versions wrote it, by name without places, or as now.
        // carryset recent <townStringID|town name|town list index> 0|1 (T-1580): the town's recently-discovered byte (+0x182)
        // written directly, as a play change for the pp.map record to carry; one [CARRY] set recent line.
        // carryset squadname <own squad index|squad stringID> <name> (T-1580 squad rename): the squad's name (Platoon+0x18) set as the
        // load's lay sets it, marking nothing - the squad's next head write turn carries it; one [CARRY] set squadname line.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::CarrySetCommand(Trim(arg))); finished = true;
    }
    else if (verb == "researchmode")
    {
        // researchmode [on|off]   - loot2b (T361, docs/design-loot2.md 4A "L2b' lift"): the HOST option `researchmode`. With
        // no argument it reports this game's value and the lift counters. With one it asks the notebook to store it for
        // the world - accepted only from the session authority, like `recruitmult`. Default OFF until L2c'. on: the game holding a
        // box lifts its research items into research_boxes.txt when the box is opened; off: they stay world items.
        std::string v; is >> v;
        if (v.empty()) WriteStatus("ok researchmode " + coop::ResearchModeStatus());
        else if (v != "on" && v != "off") WriteStatus("error researchmode: on|off");
        else if (!coop::StoreSendOption("researchmode", v)) WriteStatus("error researchmode: no notebook link - the option is kept by SharedWastelandsServer.exe, not by this game");
        else WriteStatus("ok researchmode sent");
        finished = true;
    }
    else if (verb == "snapshot")
    {
        // snapshot [<tag> [at <world hours>] [detail <uid>]]   - snap2: `at` = sample at that exact world instant (the harness
        // passes A's armed target to B); no `at` = the next whole minute at least 3 in-game minutes ahead; `detail` = item lines.
        // snapshot [<tag>]   - snap1 (user decision 2026-09-26): READ-ONLY. Arms one [SNAP] block for the next whole in-game minute
        // of the shared world clock (items.cpp SnapshotCommand / SnapshotTick); tools/parity_compare.py pairs the two games' blocks.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::SnapshotCommand(Trim(arg))); finished = true;
    }
    else if (verb == "boxdigest")
    {
        // boxdigest [<x>,<y>|ring|all]   - par1 (docs/design-loot2.md rev 2, 4A "PAR-1 pull"): one [PARITY] box key=.. items=..
        // digest=.. line per non-player box in the window - the flat walk AND the interior-furniture registry - then
        // [PARITY] boxdigest total boxes=N items=M. No argument or `ring` = ring 1 of the player's sector. Read-only: it
        // creates, moves and sends nothing.
        // boxdigest [<x>,<y>|ring|all] players   - the same with player-owned boxes too, so two games' machines can be compared.
        // boxdigest ask <box key> <n 1..64>      - TEST-ONLY: one box check of that box with n identical rows (its writer counts n-1 replaced).
        //                                          A player's box's line also carries rec=<height id> recGen= recItems= recDigest=
        //                                          recWriter= and this game's mineGen= applyState= marked= held= (its live apply).
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BoxDigestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "boxinfo")
    {
        // boxinfo <boxKey> [sid]   - TEST, read-only (items.cpp BoxInfoCommand): each section of the box - size, accepts list,
        // squares used / free - and, with a sid, whether each section's accepts list allows that kind (kind only, not whether
        // it fits). Creates, moves and sends nothing.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BoxInfoCommand(Trim(arg))); finished = true;
    }
    else if (verb == "boxput")
    {
        // boxput <buildingKeyPart> <item sid> [count 1..100]   - T-1242 TEST-ONLY (decision 1492 a; items.cpp BoxPutCommand): items
        // put straight into this game's own building's storage (furniture too) by the engine's own add - no window, no character;
        // the mod's own sync carries them. Prints the full key, the owner and the items before / after.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BoxPutCommand(Trim(arg))); finished = true;
    }
    else if (verb == "restocknow")
    {
        // restocknow <x>,<y>   - par2 TEST-ONLY lever (docs/design-loot2.md rev 2, 4A "PAR-2 push"): at the next K2 safe
        // point, the engine's own refreshInventory(force) for every trader squad whose shop counter stands in that sector
        // and whose shop this game HOLDS; a squad another game holds is refused and counted. [PARITY] restocknow line.
        // restocknow wander near   - T-1 B2 TEST-ONLY: the same, for every loaded wandering trader squad within ~200 m of this
        // game's player; a squad this game does not run is refused and counted (refusedNotWriter / refusedUnrun).
        // restocknow wander near <hours>   - TEST-ONLY: no restock; the refill timer of each such squad this game runs becomes now + <hours>,
        // if the engine fills its packs by that timer (its template is a trader's); one line per squad names it and why it was planted or not.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::RestockNowCommand(Trim(arg))); finished = true;
    }
    else if (verb == "traderspawn")
    {
        // traderspawn [dist]   - T-1 TEST-ONLY lever (test ground for travelling traders' packs): at the next K2 safe point, ONE
        // wandering trader caravan (vanilla squad template 'Caravan' 1161-gamedata.base) is made `dist` world units (default 300,
        // about 30 m) beside this game's player through the engine's own RootObjectFactory::createRandomSquad 0x582F80, so its
        // members and its first stocking run through the mod's own hooks. [TRADER] spawn / spawn MISSED lines.
        // traderspawn [dist] animals - T-478 TEST-ONLY: the same with the Nomads' animal seller squad 'Merchant Nomads'
        // 63537-rebirth.mod (leader 'Nomad Animal Trader', its animals) instead of the caravan (items.cpp kTraderSpawnAnimalsTemplateSid).
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::TraderSpawnCommand(Trim(arg))); finished = true;
    }
    else if (verb == "boxopen")
    {
        // boxopen <n>   - parity3 TEST-ONLY lever: the n nearest non-player boxes are opened one after another through the
        // engine's own loot open (ForgottenGUI::_showTradeWindow TW_LOOTING -> showInventory, whose detour asks the holder),
        // each held until its answer lands (500..3000 ms), then closeAllInventories. [PARITY] boxopen / [PARITY] open lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BoxOpenCommand(Trim(arg))); finished = true;
    }
    else if (verb == "lootorder")
    {
        // lootorder <box key part | nearest-peer>   - T-1199 fold 2 TEST-ONLY: this game's player character (boxopen's opener) gets the
        // engine's own LOOT order (task 26) on that box - the road a right click on a box takes (giveOrder, old orders cleared) - so the
        // loot window's open is reached the real way (its loot task -> _showTradeWindow 0x790D00, refused under Owner only for another
        // non-teammate player's box). nearest-peer = the nearest loaded box another player owns. items.cpp LootOrderCommand; [ITEMS] line.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::LootOrderCommand(Trim(arg))); finished = true;
    }
    else if (verb == "boxtake")
    {
        // boxtake <n> <sid|any>   - loot2c TEST-ONLY lever (T362, docs/design-loot2.md 4A "L2c' show/take"): among the n nearest
        // non-player boxes, the nearest one with a research row for <sid> is opened through the engine's own loot open; once this
        // player's copies are shown, ONE copy of <sid> is moved into this player's first character through the engine's own
        // transfer calls at the K2 safe point (so the drain sees it as a take), then the window is closed. [LOOT2] boxtake lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BoxTakeCommand(Trim(arg))); finished = true;
    }
    else if (verb == "groundtest")
    {
        // inv5 phase 1 TEST lever (.modding/investigations/inv5-ground-items-design.md 6), on this game's first own player character:
        // groundtest list [<r>]               - read-only; one [GROUND] item line per ground item within r (default 30), verdict
        //                                        asked as the ground (kAreaForGround), then [GROUND] list n= dup= fuzzy=.
        // groundtest drop <section> <x> <y>   - drops the item at that slot through the engine's own Inventory::dropItem
        //                                        (vt +0x38 -> CharacterHuman::dropItem 0x5C9CB0), so the real detour fires.
        // groundtest dropsid <sid>            - the same, for the first item of that base sid anywhere in the inventory.
        // groundtest pick <sid> [<r>]         - a PICKUP (TaskType 3) order on the nearest ground item of that sid within r (default 10).
        // groundtest work <ownUid> <sid> <task> [<r>] - T-1150 TEST lever: own character <ownUid> gets the engine's order of that task
        //                                        type (1..300) on the nearest ground item of that sid within r (default 30) of it.
        // groundtest takedelay <s 0..60> [<n 1..8>] - p105g T799 TEST lever: as the area's holder, the next n ground TAKEs
        //                                        another game sends are held s seconds unprocessed, then served (0 = off).
        // groundtest animaldrop <uid> [<sid>|- [<r>]] - ground5 fold 2 TEST lever: the nearest animal this game owns within r (default
        //                                        1000) of character <uid> drops an item it carries (given one <sid> first if it carries
        //                                        nothing) through Inventory::dropItem -> CharacterAnimal::dropItem 0x5C9A10.
        // groundtest overflow <uid> <sid> <n>  - ground5 fold 2 TEST lever: own character <uid> is given up to n single <sid> items through
        //                                        giveItem(dropOnFail) until its full inventory refuses one - the overflow road.
        // groundtest unhookedplace <sid> [<n 1..12>] [<dx> <dz>] - T-1429 s15 TEST lever (items.cpp GpUnhookedPlace): n items of <sid>
        //                                        made and dropped through Inventory::dropItem with the mod's drop noting muted, then put
        //                                        dx, dz (default 2, 0) from the character, 0.4 apart - ground no hook saw, on demand,
        //                                        as the engine's nest eggs lie. [GROUND] unhookedplace line with each item's ground key.
        // groundtest goneplant <n 1..4096>    - DEV build, TEST-ONLY (items.cpp GpGonePlant), on the holder: n gone rows of items that never
        //                                        were join the gone list of the area the first own character stands in; its next record
        //                                        write carries them. [GROUND] goneplant line with the list's length.
        // groundtest unhookedtwin <sid> aside - T-1636 TEST lever (items.cpp GpUnhookedTwin), on a game that does not hold the area: the
        //                                        shared items of <sid> within 1000 are moved off their spots on this game only.
        // groundtest unhookedtwin <sid> [<n 1..12>] - sent after `aside`: an unnamed item of <sid> laid at the very key in the name of
        //                                        each of the n (default 12) nearest of them, then the area's arrival ground compare is
        //                                        due again and goes out by its own road. [GROUND] unhookedtwin line with each twin's
        //                                        key; [GROUND] unhookedtwin compare line with how many lie at a shared key as listed.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::GroundTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "areaholder")
    {
        // areaholder <x>,<y>   - T-1221 (TEST-ONLY, read-only): who holds that area as this game's area map says. Reply exactly
        //   ok areaholder sector=<x>,<y> mine=<1|0|-1> holderSlot=<n> fresh=<0|1>
        // mine (zones.cpp MineHeldTS): 1 = the map's owner column for that area is THIS game's slot; 0 = it is another slot or
        //   nobody, or the area is frozen (MineHeldTS answers -2 when the holder is a player not in the world - so not this game);
        //   -1 = no fresh map (none received, or the last is older than 5 s).
        // holderSlot (zones.cpp AreaHolderSlotAgeTS): the slot the map names as the area's holder; -1 = unknown (no fresh map, no row,
        //   or the row names nobody); -2 = frozen (the holder is a player who is not in the world).
        // fresh (AreaHolderSlotAgeTS's mapFresh): 1 = the map is no older than 5 s; 0 = stale or none (holderSlot -1 then means
        //   "unknown", not "nobody").
        // The two are read under two separate takes of the area lock (the holder first), so a map arriving between them can make
        //   one reply disagree with itself once. x and y are each 0..63; anything else -> `error areaholder`.
        std::string arg; std::getline(is, arg); arg = Trim(arg);
        int ax = -1, ay = -1;
        {   /* <x>,<y>: one or two digits each, nothing else */
            const std::string::size_type comma = arg.find(',');
            const std::string xs = (comma == std::string::npos) ? std::string() : arg.substr(0, comma);
            const std::string ys = (comma == std::string::npos) ? std::string() : arg.substr(comma + 1);
            int okDigits = (!xs.empty() && xs.size() <= 2 && !ys.empty() && ys.size() <= 2) ? 1 : 0;
            for (size_t i = 0; okDigits != 0 && i < xs.size(); ++i) if (xs[i] < '0' || xs[i] > '9') okDigits = 0;
            for (size_t i = 0; okDigits != 0 && i < ys.size(); ++i) if (ys[i] < '0' || ys[i] > '9') okDigits = 0;
            if (okDigits != 0) { ax = std::atoi(xs.c_str()); ay = std::atoi(ys.c_str()); }
        }
        if (ax < 0 || ax > 63 || ay < 0 || ay > 63)
            WriteStatus("error areaholder: usage areaholder <x>,<y> (each 0..63)");
        else
        {
            coop::Sector sec; sec.x = ax; sec.y = ay;
            int fresh = 0;
            const int holder = coop::AreaHolderSlotAgeTS(sec, &fresh);
            const int m = coop::MineHeldTS(sec);
            const int mine = (m == 1) ? 1 : ((m == -1) ? -1 : 0);
            std::ostringstream ab;
            ab << "ok areaholder sector=" << ax << "," << ay << " mine=" << mine << " holderSlot=" << holder << " fresh=" << (fresh != 0 ? 1 : 0);
            WriteStatus(ab.str());
        }
        finished = true;
    }
    else if (verb == "addrreuse")
    {
        // addrreuse <groundItemKey|nearest> - TEST-ONLY: a fake DEAD uid row is registered at that ground item's address with a
        //                                     stored handle no object carries, then the engine destroys the item (GameWorld::destroy,
        //                                     the hooked path). Reply 'ok addrreuse uid=<fake> obj=... key=... destroyed'; the
        //                                     destroy path then logs '[LIFE] address reused' and counts destroyAddrReusedNotChar, and
        //                                     nothing reaches NotifyDespawn. The item is gone from this game.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::AddrReuseCommand(Trim(arg))); finished = true;
    }
    // PROBE-START: P084
    else if (verb == "captlist")
    {
        // captlist   - PROBE P084 (capt1, T337, .modding/investigations/captivity.md): one [CAPT] char line per character
        // that is in something (bed/cage/pole), wears a LockedArmour in boots/armour, or has a slave state, then a
        // [CAPT] captlist tally. Own characters and copies. Read-only: it creates, moves and sends nothing.
        WriteStatus(coop::CaptListCommand()); finished = true;
    }
    // PROBE-END: P084
    else if (verb == "capturestate")
    {
        // capturestate <uid>   - P11 TEST-ONLY read (items.cpp CaptureStateCommand): one [CAPT] capturestate line - KO, slave
        // state, slave-owner hand and who it names, inSomething, every inventory section with records and shackle locks.
        // T-1557: also chained=<0|1|?> (the chained mark, Character +0x320) and ownerSlaves=<n|?> (the count of the owner's
        // squad slave list - the Ownerships set changeSlaveOwner 0x32E3F0 adds to; '?' unreadable or the owner not on this game).
        // ownerSaid=<uid>: the owner as MSG_SLAVE names it (a squad by its leader; 4294967295 unknown). <uid> may be a name form.
        std::string arg, why; std::getline(is, arg);
        WriteStatus(LeverNamesToUids(&arg, &why) ? coop::CaptureStateCommand(Trim(arg)) : "error capturestate: " + why); finished = true;
    }
    else if (verb == "capturetest")
    {
        // capturetest <victimUid> [squadTemplateSid] [taskType]   - P11 TEST-ONLY lever (items.cpp CaptureTestArm), on the game that
        // will own the slaver: T-1557: the engine's createRandomSquad makes one slaver squad (default 3387-gamedata.base 'Slaver
        // caravan', 'Slave Traders') 3 u from the victim at the next safe point; the adoption sweep gives the slaver its uid and
        // lasting key (waited for, cap 30 s; the step 1 line); then wait for the victim's KO on this game (cap 90 s), give it
        // taskType (default 182) through AttackLocal, read back 30 s, SUMMARY line.
        // capturetest again <victimUid> [taskType]   - P11 f6: no new spawn - the LAST slaver capturetest spawned (refused if it
        // is gone) gets taskType (default 166, the cuff) after the same KO wait; the same read-back and SUMMARY line.
        // capturetest carry <carrierUid> <bodyUid> | capturetest carried <uid>   - M7b (T761) TEST-ONLY lever (spawn.cpp
        // CarryTestCommand): this game's own character picks up the other game's character's copy (the engine's pickupObject);
        // the body's own game keeps or breaks the carry (MSG_CARRY_BREAK). `carried` reads one character's carry state.
        // capturetest carry <carrierUid> name <name>   - TEST-ONLY: the body picked by name (a down character within 300 units of
        // the carrier, this game's own allowed); the same pickupObject.
        // capturetest cage <carrierUid> [near | <cageKeySubstring>] [type=<n>]   - T-980 TEST-ONLY lever (spawn.cpp
        // CageOrderTestCommand): this game's own carrier gets the engine's right-click put-in-cage order (task 108 PUT_IN_CAGE)
        // on the nearest cage with a free slot (or the one whose key holds the substring); logs the body, the cage and whether
        // the cage's owner faction IS this game's player faction. [ARREST] capturetest cage lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::CaptureTestArm(Trim(arg))); finished = true;
    }
    else if (verb == "bedtest")
    {
        // bedtest <carrierUid> <bodyUid | name <name>> [bedKeySubstring] [type=<n>]   - TEST-ONLY lever (spawn.cpp BedTestCommand):
        // this game's own carrier, already carrying the body, is given the engine's put-in-bed order (default task type 70) on the
        // nearest bed with a free slot within 600 units. bedtest list [radius] [nearUid]   - reads only: the beds nearby. [BED] lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BedTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "chaintest")
    {
        // chaintest off <uid>   - P11 f6 TEST-ONLY lever (items.cpp ChainTestCommand), on the game that OWNS <uid>: the engine's
        // setChainedMode(<uid>, false, empty hand) through the hooked entry - unchains it and takes its worn shackles off; slave
        // state and owner stay. Refused unless <uid> is this game's own, alive and chained. One [CAPT] chaintest line.
        // chaintest on <uid> <ownerUid>   - chains it with that character as its owner. A uid may be a name form (LeverNamesToUids).
        std::string arg, why; std::getline(is, arg);
        WriteStatus(LeverNamesToUids(&arg, &why) ? coop::ChainTestCommand(Trim(arg)) : "error chaintest: " + why); finished = true;
    }
    else if (verb == "crimetest")
    {
        // crimetest steal   - TEST-ONLY lever (crime1, docs/design-crime.md s2): this game's first own player-faction character
        // commits a theft against the nearest copy of a non-player character within 500 u, through the engine's own
        // notifyCrimeWitnessed 0x851F40 at the K2 safe point. Witnesses react through their own senses.
        // crimetest stealnear - the same, against the nearest non-player character whoever drives it (crime3: on the game
        // that owns the townspeople this is the positive control - its own witnesses, its own victim).
        // crimetest attacknear <sid> - rel3: the attackplayer attacker attacks the nearest living, conscious townsperson of <sid>.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::CrimeTestArm(Trim(arg))); finished = true;
    }
    else if (verb == "talkpause")
    {
        /* talkpause on|off   - TEST-ONLY lever (T-804 elimination test): on = a conversation window pauses the game in a session, as in single player */
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::DialoguePauseTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "talktest")
    {
        /* talktest [npcUid|near] [targetUid|near] [event]   - TEST-ONLY lever (P26 stage 0, .modding/investigations/p26-npc-dialogue.md):
           at the K2 safe point the engine's own Dialogue::sendEvent 0x683F00 is called on the NPC's Dialogue with the target as
           `who` and the event (default 1, EV_PLAYER_TALK_TO_ME). near target = the other player's nearest character (a copy
           here); near NPC = the nearest living non-player character with a Dialogue. Logs what started; nothing else. */
        std::string arg; std::getline(is, arg);
        /* P25 T729: `talktest nearestname <npc name> <targetUid> [event] [copy | mine]` (P25 T729b) - the NPC picked by name when the command runs
           (speech.cpp TalkTestNameArm; waits up to 60 s for it to load); with a last word `walk` the target (this game's own
           character) is given the engine's own Talk order on the NPC and walks there, instead of a direct sendEvent */
        const std::string ta = Trim(arg);
        const bool byName = (ta == "nearestname" || ta.compare(0, 12, "nearestname ") == 0 || ta.compare(0, 12, "nearestname\t") == 0
                             || ta == "nearestfaction" || ta.compare(0, 15, "nearestfaction ") == 0 || ta.compare(0, 15, "nearestfaction\t") == 0);   /* nearestfaction: the same pick by faction name */
        /* T-1152: `talktest nearestpeer [<radius>]` - TEST-ONLY: the speaker is the nearest character of ANOTHER player (a copy in a
           player's stand-in faction, speech.cpp TkPlayerSpeaker) within <radius> (default 3000) of this game's first own player
           character, the target that own character, event 1 - the call a click on that character makes (speech.cpp TalkTestPeerArm) */
        const bool byPeer = (ta == "nearestpeer" || ta.compare(0, 12, "nearestpeer ") == 0 || ta.compare(0, 12, "nearestpeer\t") == 0);
        /* T-858: `talktest nearestcarrier <act> <targetUid> [event] [copy | mine]` - the nearest NPC whose talk holds a line with that
           dialogue action, an NPC-side action and no hire (speech.cpp TalkTestCarrierArm); `talktest actresultdrop` - on the NPC's
           game the next paid line's ACT_RESULT is dropped once (speech.cpp TalkActResultDropArm). Both TEST-ONLY. */
        const bool byCarrier = (ta == "nearestcarrier" || ta.compare(0, 15, "nearestcarrier ") == 0 || ta.compare(0, 15, "nearestcarrier\t") == 0);
        /* T-1145 (owner 1559 a): `talktest dialogue <dialogueSid> <npcUid | leader:<Faction_Name>> <targetUid>` - the named dialogue
           started by the engine's own startPlayerConversation, its replies and their conditions' answers logged; `talktest replies`
           - that conversation's replies now. TEST-ONLY (speech.cpp TalkTestDialogueArm). */
        const bool byDialogue = (ta.compare(0, 9, "dialogue ") == 0 || ta.compare(0, 9, "dialogue\t") == 0);
        if (byDialogue) WriteStatus(coop::TalkTestDialogueArm(ta));
        else if (ta == "replies") WriteStatus(coop::TalkTestRepliesArm());
        else if (ta == "actresultdrop") WriteStatus(coop::TalkActResultDropArm());
#ifdef SW_DEV_BUILD
        /* `talktest cond <npcUid> <targetUid>` / `talktest room <0..10000 | off>` (speech.cpp TalkTestCondArm, TalkTestRoomSet) */
        else if (ta.compare(0, 5, "cond ") == 0) WriteStatus(coop::TalkTestCondArm(ta));
        else if (ta.compare(0, 5, "room ") == 0) WriteStatus(coop::TalkTestRoomSet(ta));
#else
        else if (ta.compare(0, 5, "cond ") == 0 || ta.compare(0, 5, "room ") == 0) WriteStatus("error talktest cond / room: TEST-ONLY levers - the test build only");
#endif
        else if (byCarrier) WriteStatus(coop::TalkTestCarrierArm(ta));
        else WriteStatus(byPeer ? coop::TalkTestPeerArm(ta) : (byName ? coop::TalkTestNameArm(ta) : coop::TalkTestArm(ta)));
        finished = true;
    }
    else if (verb == "talksight")
    {
        /* talksight <npcUid | nearest <dialogueName>> <targetUid> [seconds] [walkover]   - TEST-ONLY lever (P26 stage 6, decision 233
           (a), speech.cpp 'TALKSIGHT LEVER'): the NPC (this game's own) notices the target through the engine's own sight entry,
           Dialogue::sendEvent event 3, once per K2 safe point until a conversation starts or the seconds run out. */
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::TalkSightArm(Trim(arg))); finished = true;
    }
    else if (verb == "talkcarriers")
    {
        /* talkcarriers <x> <z> <radius>   - READ-ONLY (P26 stage 6): the NPCs near (x,z) carrying a walk-over dialogue.
           talkcarriers <x> <z> <radius> [ev <n>] [act <type>]   - READ-ONLY, TEST-ONLY: the NPCs near (x,z) whose event-n conversation
           list (default 3, the sight event) holds a line carrying dialogue action <type> (default 2, TALK_TO_LEADER). */
        float x = 0, z = 0, r = 0;
        int ev = -1, act = -1;
        const bool xzr = (is >> x >> z >> r) && r > 0.0f && r <= 5000.0f;
        std::string rest; std::getline(is, rest);
        if (!xzr || !coopsay::TalkCarriersOptParse(rest, &ev, &act))
            WriteStatus("error talkcarriers usage: talkcarriers <x> <z> <radius 1..5000> [ev <0..255>] [act <0..255>]");
        else if (ev < 0 && act < 0) WriteStatus(coop::TalkCarriersCommand(x, z, r));
        else WriteStatus(coop::TalkCarriersActCommand(x, z, r, ev < 0 ? 3 : ev, act < 0 ? 2 : act));
        finished = true;
    }
    else if (verb == "talkprompt")
    {
        /* talkprompt [npcUid|near|name:<Name>[#k]] [targetUid|near] [lineSid|auto] | talkprompt answer <0..127> | talkprompt close   - TEST-ONLY
           lever (P26 stages 1-3, speech.cpp): at the K2 safe point the engine's own Dialogue::startPlayerConversation 0x683890 is
           called THROUGH its hook (the stage-2 intercept) for an NPC this game owns toward the other player's character (a copy
           here); on the addressed game `answer k` clicks reply k of the mirrored window through the engine's replyClicked entry
           and `close` ends it through the engine's endDialogue entry (with no mirrored window open, `close` ends this game's own
           window's conversation the same way). `talkprompt joinact <type>`: on this game's own window, the
           first line anywhere in the conversation's line tree carrying that dialogue action is run by the engine's own _doActions
           through its hooked entry (as a clicked reply's line). `talkprompt answer act <type>`: clicks the reply whose line, or a
           line any depth under it, carries that action - the fewest steps down (T-898 T2133: once only 3 levels). */
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::TalkPromptArm(Trim(arg))); finished = true;
    }
    else if (verb == "talkcursor")
    {
        /* talkcursor show <npcUid>   - TEST-ONLY, READ-ONLY (T-737, speech.cpp 'TALK CURSOR'): the talk cursor's cached answer for
           that NPC and the talker a hover would use, and what the hover would answer now. Nothing is sent or changed.
           talkcursor hover <npcUid>  - TEST-ONLY: the engine's own characterSelected runs once as a hover on that character (the click
           byte held at 0), as a mouse hover does - it may queue the hover's ASK; then the show line.
           talkcursor show name <Name> | talkcursor hover name <Name>  - TEST-ONLY: the same, on the loaded character whose name keys
           as <Name> (any case, '_' and a space alike; the name runs to the end of the line), nearest at any distance to this game's
           first own player character (speech.cpp TcNamePick, LeverNearestNamed); the pick is logged ([TALK] talkcursor show|hover
           npc uid=<n> name '<Name>' ...). */
        std::string sub; is >> sub;
        std::string arg; std::getline(is, arg);
        if (sub == "show") WriteStatus(coop::TalkCursorShow(Trim(arg)));
        else if (sub == "hover") WriteStatus(coop::TalkCursorHover(Trim(arg)));
        else WriteStatus("error talkcursor usage: talkcursor show|hover <npcUid> | talkcursor show|hover name <Name>");
        finished = true;
    }
    else if (verb == "editorstate")
    {
        /* editorstate | editorstate watch <1..120>   - TEST-ONLY, READ-ONLY (hire.cpp 'EDITOR STATE'): one [EDITOR] state line at the
           next safe point (the character editor window, its mode, whether its widgets show, the recruits and how many bodies are
           ready, the pause flag and the speed), or one every second for N seconds. Nothing is written to the game. */
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::EditorStateArm(Trim(arg))); finished = true;
    }
    else if (verb == "hiretest")
    {
        /* hiretest near|uid <n> [price]   - TEST-ONLY lever (recruit1 R0-a, docs/design-recruit1.md 5): my first player character
           hires the nearest Drifter within 300 u (or uid n) through the real hire flow, join type 18, default price 100. Armed
           here, run at the K2 safe point (hire.cpp). On the game that runs the person it is the own-game hire.
           hiretest near same [<x> <z> [price]] - recruit2 race: the Drifter nearest to one fixed map point (default The Hub
           -50978,2932; ties to the lower uid), so both games pick the same person in the same step.
           hiretest editor near|uid <n> [price] (and editor near same ...) - the same hire with join type 3: the engine's recruit
           with edit = true, the call the dialogue's join-with-edit reply makes, so the engine opens the character editor.
           hiretest [editor] nearestpeer [<radius>] - T-1022: the nearest living character of ANOTHER player (hire.cpp OwnedVerdict,
           the test every hire road refuses by) within <radius> (default 3000) of my first player character, then the same hire road.
           hiretest dismiss split:<k> | squadof:<squad id>|newest | uid:<n> | made:<label> | name:<Name> [<faction>] - DEV build: one own
           living character dismissed into a new squad of a world faction by the engine's setFaction (hire.cpp DismissArm / DismissDrain). */
        std::string arg; std::getline(is, arg);
        const std::string hireArg = Trim(arg);
        if (hireArg == "dismiss" || hireArg.compare(0, 8, "dismiss ") == 0)
        {
#ifdef SW_DEV_BUILD
            WriteStatus(coop::DismissArm(Trim(hireArg.substr(7))));
#else
            WriteStatus("error hiretest dismiss: TEST-ONLY lever - the test build only");
#endif
        }
        else WriteStatus(coop::HireTestArm(hireArg));
        finished = true;
    }
    else if (verb == "givetest")
    {
        /* givetest offer <slot> <uid> [<uid>..] | givetest answer accept|refuse | givetest show [<slot>]   - TEST-ONLY lever (T-1135,
           hire.cpp): the offer the PLAYERS tab's GIVE box sends (the button's own live checks), the offer box's ACCEPT / REFUSE on the
           first offer waiting here, and [GIVE] show lines (the button for <slot>, the offers in and out). Armed here, run at the K2
           safe point. T-1463 TEST-ONLY: an offer's <uid> may also be made:<label>, spawned:<Template>[#k] or name:<Name>[#k]
           (coop::LeverNameUid, as charpartest and cagetest resolve their words - swgive::OfferNamesToUids); a uid reads as before. */
        std::string arg; std::getline(is, arg);
        std::string giveArg, giveSaid;
        if (swgive::OfferNamesToUids(Trim(arg), &coop::LeverNameUid, &giveArg, &giveSaid) == 0)
        {
            DebugLog("[GIVE] givetest offer NOT armed: " + giveSaid);
            WriteStatus("error givetest offer: " + giveSaid);
        }
        else
        {
            if (!giveSaid.empty()) DebugLog("[GIVE] givetest offer names: " + giveSaid);
            WriteStatus(coop::GiveTestArm(giveArg));
        }
        finished = true;
    }
    else if (verb == "buildtest")
    {
        // buildtest place <sid> [dx dz] | progress <key-substring> <amount> | dismantle <key-substring>   - TEST-ONLY lever
        // (also mats / destroy / into, and broken <key-substring> 0|1: the engine's own setBroken on the piece)
        // (upgrade|downgrade <key-substring> [wall|copy]: the engine's own upgrade / downgrade on an own piece - an upgrade needs it
        //  complete, a downgrade also takes an unfinished one (the Downgrade button's cancel) - T-609 U, T-1620;
        //  `wall` lets an own lone wall (group count 0) through - T-1294; `copy` lets another game's copy through - T-1620)
        // (order pick [door] <key-substring>: DEV build - the pick-lock order on the piece or its door 0 through both hooked order
        //  gates, a click's and a Shift job's; one [BUILD] buildtest order pick GIVEN / NOT GIVEN line - T-1370; cut / force / smash
        //  (task 226) / smashgate (290) in place of pick; a second line shows the right-click list built on the same thing; open = a
        //  click's plain Open, task 72, alone - T-1704)
        // (hit <key-substring> <cut> <blunt> [door] [times] [by=<uid>|me|npc]: the engine's hit routine on an own or copied piece, through
        //  the hooks; by = the loaded character passed as the attacker, judged as a real blow's: me = the watched character, npc = the
        //  nearest NPC this game runs - T-904, T-1704)
        // (town <sid|key-substring>: a registered piece's town, read now - T-899)
        // (areaflag <x,y>: an area's first-time flag read as createBuilding reads it, nothing written - T-959)
        // (townhit <key> <cut> <blunt> [door|door=<i>] [times]: THIS game's engine hits a town building found by its whole key - the wall,
        //  or that door of it - through its own hit routine and so through the hooks: a game not holding the area holds it and asks the
        //  holder; the lever writes no record - T-1333)
        // (canbuild <sid> [dx dz | abs <x> <z>]: the engine's "Can't build too close to another town." decision re-asked at my first character
        //  + (dx, 0, dz), nothing placed; one [BUILD] canbuild line - T-923)
        // (keptruin <key part> | off: T-36 - armed only, also at the title; the owner's kept step after a keep-buildings reset ruins this
        //  player's piece whose key holds the part right before it lays the row's state, once - build.cpp BdKeptRuinLever)
        // (build1-a, docs/design-build1.md s3): armed here, run at the K2 safe point (build.cpp BuildTestDrain).
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BuildTestArm(Trim(arg))); finished = true;
    }
    else if (verb == "standin")
    {
        // standin <slot> [read] - TEST-ONLY lever: make (or take into the table) the stand-in for any player number and read it back
        // (name, placeholder, the loaded buildings it owns); `read` makes nothing.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::StandInCommand(Trim(arg))); finished = true;
    }
    else if (verb == "buildgive")
    {
        // buildgive <key-substring|nearest> <slot> - TEST-ONLY lever: give a loaded building to that player's faction (its stand-in,
        // made as a placeholder if this game has none).
        // T-608 T1389: `buildgive counter=<full box key> <slot>` - TEST-ONLY lever: ONE shop counter (a trader home's piece with a stock
        // grid), found by its full key as an NPC purchase request finds it, is given to that player's faction; the building it stands
        // in keeps its owner. Refused out loud for any other box. Run it on EACH game (the give is local, never sent). One [BUILD]
        // buildgive counter line: old and new owner, gateClass= (the owner class the NPC purchase gate now reads) and writer=.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BuildGiveCommand(Trim(arg))); finished = true;
    }
    else if (verb == "buildlist")
    {
        // buildlist - read-only: the build1 registry (position key -> sid, owner, progress) with live values
        WriteStatus(coop::BuildListCommand()); finished = true;
    }
    else if (verb == "bldstate")
    {
        // bldstate <key-substring|key> - TEST-ONLY, read-only: the piece's own state as a reset keeping the buildings lays it back - its
        // class, name and layout names, pause, power, gets battery, battery, broken, destroyed; a production machine's bar and input
        // stocks; a farm's growth, death, start and plants harvested; its own lock; each door's lock and state. [BUILD] bldstate lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BuildStateCommand(Trim(arg))); finished = true;
    }
#ifdef SW_DEV_BUILD
    else if (verb == "bldparts")
    {
        // bldparts <key-substring|key> - TEST-ONLY (DEV build), read-only, T-1372 decision 1690: is the building intact - scene node, shown,
        // model parts and their Ogre entities (made / visible) against its record's parts, doors, interior and mask, material, and its
        // height against its input. One [BUILD] bldparts line ending INTACT or MISSING <what>.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BuildPartsCommand(Trim(arg))); finished = true;
    }
    else if (verb == "admindelete")
    {
        // admindelete nearest|key:<key> [town|own] [occupied|empty] - TEST-ONLY (DEV build): what the Level Editor window's 'Delete building' and its
        // 'Delete' send for the nearest deletable building (town: nobody's, the default; own: a player's; occupied / empty: with or
        // without somebody living inside) or the named one. admindelete hold <ms>: this game's stored orders wait that long before the answer; with `removal`: nothing deleted is taken down here for that long.
        // `player` in place of occupied: the building a player's character is in.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BdAdminDeleteCommand(Trim(arg))); finished = true;
    }
    else if (verb == "buildingnear")
    {
        // buildingnear [key:<key>] [town|own] [occupied|empty] - TEST-ONLY (DEV build), read-only: the nearest deletable building, its key, name,
        // distance and how many living characters are inside. In all these verbs `key:<text> own` takes the nearest players' piece whose key
        // holds the text, furniture inside a house too.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BdTownNearCommand(Trim(arg))); finished = true;
    }
    else if (verb == "handclick")
    {
        // handclick ... - T-1224 TEST-ONLY (DEV build), single player too: a click on an inventory item as a hand makes it, over several
        // frames through the engine's own key and mouse listeners (items.cpp HandClickTick). `open deadanimal|deadperson [new]` opens the nearest
        // dead body's looting window with the looter's own, `list` names its items and their spots on the screen,
        // `item:<n|word>|<x> <y> left|right [shift] [to:<x>,<y>|to:ground]` clicks, `result` answers ok or error for the last click,
        // `spawn <Template> [dx] [dz]` makes a character in single player, `close` closes the windows.
        std::string arg; std::getline(is, arg);
        const std::string r = coop::HandClickCommand(Trim(arg));
        WriteStatus(r); finished = true;
    }
    else if (verb == "buildingclick")
    {
        // buildingclick nearest|key:<key> [town|own] [occupied|empty] [door|wall] - TEST-ONLY (DEV build), 1.0.68: the camera is aimed at the building
        // and, once the camera stands still, the game's own left click is made on its middle, on its first door, or (`wall`) through its roof
        // from the first of four sides on which nothing else stands in front of it (build.cpp
        // BdBuildingClickTick); the last line names what the Level Editor window then holds.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BdBuildingClickCommand(Trim(arg))); finished = true;
    }
    else if (verb == "buildingenter")
    {
        // buildingenter nearest|key:<key> [town|own] [occupied|empty] - TEST-ONLY (DEV build): this game's watched character gets the move order a
        // player's click on that building's floor gives (as `moveorder abs`).
        std::string arg; std::getline(is, arg);
        float at[3] = { 0.0f, 0.0f, 0.0f };
        std::string key;
        ::Character* const who = coop::GetTarget();
        const bool ok = who != 0 && coop::BdBuildingFloorSpot(Trim(arg), at, &key) != 0 && coop::InjectOrder(who, 29, 0, Ogre::Vector3(at[0], at[1], at[2]));
        DebugLog("[EDITOR] (TEST) buildingenter " + Trim(arg) + ": " + (ok ? "ordered into key='" + key + "'" : std::string("NOT ordered (no character, no such building, or the order was not taken)")));
        WriteStatus(ok ? "ok buildingenter " + key : "error buildingenter"); finished = true;
    }
    else if (verb == "editorkey")
    {
        // editorkey - TEST-ONLY (DEV build), T-1414: on the next game frame, what the Level Editor key (Shift+F12) does after the key
        // read - key command 9's two guards, then the editor toggle on the object the key step passes (build.cpp BdEditorKeyTick).
        // editorkey rebuildnav - T-1462: on the next game frame, the rebuild_navmesh key action's two calls through their hooked entries,
        // asked as the key step asks (multiplayer world only; build.cpp BdNavKeyLeverTick).
        std::string arg; std::getline(is, arg); arg = Trim(arg);
        WriteStatus(arg.empty() ? coop::BdEditorKeyArm() : (arg == "rebuildnav" ? coop::BdNavKeyLeverArm() : std::string("error editorkey bad-arg ") + arg)); finished = true;
    }
    else if (verb == "fightdetail")
    {
        // fightdetail [off|camera|all|near [R]|nearany [R]] - TEST-ONLY (DEV build), T-1481 (owner decision 1921 b) / T-1494 (owner
        // decision 1926 d): the keep-updated hook's fight detail mode (spawn.cpp FightDetailCommand) - near = a character any other
        // player's camera sees, or that the near rule keeps within R (100..20000, default 1000; none given keeps the current R) of a
        // player's character (common/fightdetail.h NearDecide: one this game runs near another player's character, a copy near this
        // game's own player character while the game runs faster than normal speed, one whose runner is not known near any), is kept
        // updated as if this game's camera saw it (the release behaviour, with no switch there), nearany = near with the untagged test
        // (within R of any player's character, whoever runs it - for comparing), camera = the cameras alone, off = the engine as
        // before, all = every character (the measuring upper bound). The ending phase's [DETAIL] REPORT line, then a new phase; no
        // argument = the current phase's REPORT line only.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::FightDetailCommand(Trim(arg))); finished = true;
    }
    else if (verb == "pausekey")
    {
        // pausekey - TEST-ONLY (DEV build), T-1499: what the game's pause key does - the engine's userPause through its hooked entry
        // with the key's own argument (pause when the pause byte is 0, else unpause), taken by the hook as the player's press
        // (store.cpp PauseKeyCommand). "ok pausekey paused|unpaused" / "error pausekey <why>".
        WriteStatus(coop::PauseKeyCommand()); finished = true;
    }
    else if (verb == "speedkey")
    {
        // speedkey <x> - TEST-ONLY (DEV build), T-1536: what the game's speed keys do - the engine's setGameSpeed through its hooked entry
        // with speed x and the key's sound flag, taken by the hook as the player's press (store.cpp SpeedKeyCommand).
        // "ok speedkey <x>" / "error speedkey <why>".
        std::string n; is >> n;
        WriteStatus(n.empty() ? std::string("error speedkey <x> (0 = the main bar's pause button, or a speed up to 50)") : coop::SpeedKeyCommand((float)atof(n.c_str()))); finished = true;
    }
    else if (verb == "pauseflag")
    {
        // pauseflag - TEST-ONLY (DEV build): sets the engine's pause flag as a stray pause does - togglePause(world, true) through its
        // hooked entry with no player press (store.cpp PauseFlagCommand). "ok pauseflag set|not-set" / "error pauseflag <why>".
        WriteStatus(coop::PauseFlagCommand()); finished = true;
    }
    else if (verb == "raidcheck")
    {
        // raidcheck <faction id> - TEST-ONLY (DEV build), read only, T-1498 class fix (F2223 A): for each raid kind of that faction (its
        // string id), the engine's finder / score / start answers - the special leaders now answered from the world's values - and per
        // special leader its id, the world's value and this game's own (townver.cpp TownVerRaidCheck). One [TOWNOV] raidcheck line per kind.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::TownVerRaidCheck(Trim(arg))); finished = true;
    }
    else if (verb == "teamshown")
    {
        // teamshown [me | <slot> | <faction name>] - TEST-ONLY (DEV build), read only: that player's faction name as each display
        // shows it - the shown name (the team's while that player is in a team), the name tag and PLAYERS row, the recruit refusal,
        // the standing-change line, the outpost label's name, and for this game's own the FACTION tab's box as it is and as wanted
        // (team.cpp TeamShownCommand). "ok teamshown ..." / "error teamshown <why>"; the same [TEAM] line in the log.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::TeamShownCommand(Trim(arg))); finished = true;
    }
    else if (verb == "panelshow")
    {
        // panelshow <uid> - TEST-ONLY (DEV build), T-1501 part 2, read only in effect: that character's window opened on this game as
        // an inspect opens it, its panel's faction line captured at the string join while the panel is built for THAT character, the
        // window closed the engine's own way after about 2 s (PanelShowStart / PanelShowStep above). "ok panelshow shown ..." at once,
        // then the late "ok panelshow uid=<n> window=<0/1> at50=<0/1> line='<shown>' raw='<engine>' swapped=<0/1> lines= builds=
        // closed=" or "error panelshow ... (<why>)"; the same body on a [PF] panelshow line.
        // panelshow goal <uid | made: / spawned: / name: form> [<seconds>] - the character left-clicked and the info panel's goal line
        // watched (GoalShowVerb above): "ok panelshow goal watching ..", [PF] panelgoal lines, then "ok panelshow goal uid= shown='..'
        // own='..' from=runner|runner-none|own copy= received= type= lines= changes=" or "error panelshow goal .. (<why>)".
        std::string a, extra;
        is >> a;
        unsigned int uid = 0;
        { std::istringstream ns(a); ns >> uid; if (ns.fail()) uid = 0; }
        if (a == "goal") WriteStatus(GoalShowVerb(is));
        else if (uid == 0 || (is >> extra)) WriteStatus("error panelshow usage: panelshow <uid>");
        else WriteStatus(PanelShowStart(uid));
        finished = true;
    }
#endif
    else if (verb == "bldset")
    {
        // bldset <key-substring|key> pause|power 0|1 | battery|progress|stock <value> | locklvl|doorlvl <0-100> - TEST-ONLY lever: one
        // field of the piece written as the kept lay writes it (power through the engine's setPowerOn; stock = input record 0; locklvl =
        // the piece's own lock, doorlvl = door 0's lock), at the K2 safe point. [BUILD] bldset line with the value before and after.
        // bldset <key> doorlock <door> 0|1 locks / unlocks that door through the engine's lock calls; bldset <key> doorpick <door> runs
        // the lock pick's tick on its lock until it opens (at most 200 calls). doorlvl and doorlock note the doors for the piece record
        // on its writer (BldsetDoorVerbs).
        // T-1429 s3: bldset <key> pausetoggle 1 calls the engine's own construction-pause toggle (Building vt+0x2A8, 0x5464B0 - the
        // 'PAUSE CONSTRUCTION' button's routine), so the pause reaches the piece record as a player's click does.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BuildSetArm(Trim(arg))); finished = true;
    }
    else if (verb == "keptlist")
    {
        // keptlist - TEST-ONLY, read-only: one [KEPT] line per kept row this game was sent (a reset that kept the buildings) - its
        // state, claims, the key search here (found / none / ambiguous / not loaded), the live owner, the box's items against the kept
        // ones - then a summary. It creates, claims and sends nothing. Per row also the kept and live destroyed / broken flags, the kept
        // packs, and each kept door beside the live one.
        WriteStatus(coop::BuildKeptListCommand()); finished = true;
    }
    else if (verb == "outposttest")
    {
        // outposttest found <name> [dx dz] | refound <name> <dx> <dz> | link <key-substring> | list - TEST-ONLY lever (outposts,
        // build.cpp). refound: this player's own outpost <name> gets a new town at its centre + (dx, dz), its pieces linked to it, the
        // old town not said again and destroyed once nothing links it and its piece store is empty ([OUTPOSTTEST] lines). found: a player
        // outpost founded the engine's way (TownFoundPlayer) at this player's character + (dx, dz), named <name> (the rest of the
        // line; the last two words are dx dz when both are numbers; `found relink <name> ..` also links this player's own pieces in
        // its own outposts whose nearest own outpost is now the new one, as the engine's founding 0x4D6300 does - T-1332); link: one own registered piece (key or key substring) linked to
        // this player's nearest outpost (the Building's +0x1D0 town handle, as the engine writes it; a piece inside a building is not written); both run at the K2 safe point, one
        // [BUILD] outposttest line each. list (read-only, now): one [BUILD] outposttest list line per player town - name, centre,
        // handle words, faction, own=0|1, the registered pieces linked to it (first 8 keys) - then a summary line. rename <old> <new>
        // (now, one word each): this player's own outpost <old> takes <new> through the engine's own name setter, as the name box does.
        // public <name> 0|1 (now, T-1580): this player's own outpost <name>'s open-to-public mark (Town+0x380) written as its checkbox
        // does; another player's outpost or a copy is refused; one [BUILD] outposttest public line.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::OutpostTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "nearlist")
    {
        // nearlist <x> <z> <r> [<page>]   - PROBE P068 (B1): every loaded building within r of (x,z), with NO
        // inventory filter, its key / class / position / yaw / distance / sector / held-mine and a door's state.
        // Read-only: it creates nothing, moves nothing and sends nothing.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::NearListCommand(Trim(arg))); finished = true;
    }
    else if (verb == "shoplist")
    {
        // shoplist [<x>,<y>|all]  - P7i: the same walk, filtered by `buytest`'s OWN test for a shop counter (a
        // trader-squad bind at UseableStuff::shopOwner +0x360). T232's `buytest rebirth` missed with
        // keyHits=4 keyHitsNotAShopCounter=4: four buildings matched the needle and not one was a counter.
        // A counter on this list is one that lever will accept. shoplist takes the same argument as boxlist,
        // has the same 64-line cap and page, and is read-only in the same sense.
        /* P8a (F627): the whole rest of the line - see boxlist above. */
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::ShopListCommand(Trim(arg))); finished = true;
    }
    else if (verb == "restockdue")
    {
        // restockdue <homeKey> [hours]   - TEST: on the holder of the shop's area, the shop record's restock time becomes now through
        // the record, so the holder's next pass refills every keeper squad of that building once (items.cpp ShopRestockDueCommand).
        // hours: the time becomes now + that many in-game hours instead (may be negative).
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::ShopRestockDueCommand(Trim(arg))); finished = true;
    }
    // T-1120 (TEST-ONLY). `shoptest stale <s>` | `shoptest stale off` - on the game that does NOT hold a shop's area, the holder's
    // PUSHED shop-counter contents are held back s seconds (1-60), then applied in the order they came (items.cpp ShopStaleTake /
    // ItShopStaleDrive), so a trade window opened meanwhile opens on out-of-date stock. The push and the answer to this game's ask are
    // the same message: one is held only when no ask of this game awaits its key, so an open window's ask and its answers are never
    // held. [SHOPTEST] stale lines; shopStale[...] on the parity REPORT; cleared at world teardown. Validated strictly (keeperaim::StaleSecs).
    else if (verb == "shoptest")
    {
        std::string what, val, extra; is >> what;
        if (what == "win")
        {
            // shoptest win <buy|sell> [sid=<text>] [qual=<1-100>] [stack]   - TEST-ONLY (T-1451, items.cpp ShopWinTest): ONE trade through the player's
            // right-click in the trade window `buytest keeper <...> hold=<s>` holds open, without opening or closing it (the hold's
            // timer restarts); the [SHOPWIN] lines show the window's items before / after each change. One `ok|error shoptest win` line.
            // TEST-ONLY: also the window `packbuytest <ghost|own> open` left open (nothing closes it); `buy at=<x>,<y>|at=last [min=<n>] [all]`
            // clicks the item on that square (at=last: the square the last buy clicked), min= keeps stacks of n+ units, all = the shift
            // flag; `shoptest win list` (read only) names every item of the shop window with its square (items.cpp ShopWinTest).
            std::string rest; std::getline(is, rest);
            WriteStatus(coop::ShopWinTest(Trim(rest)));
            finished = true;
        }
        else
        {
        is >> val >> extra;
        const int secs = keeperaim::StaleSecs(val.c_str());
        if (what != "stale" || secs == 0 || !extra.empty())
        {
            ErrorLog("[cmd] shoptest: expected 'stale <1-60>|off', got '" + what + " " + val + (extra.empty() ? std::string() : " " + extra) + "' - REFUSED, nothing changed");
            WriteStatus("error shoptest usage: shoptest stale <1-60>|off");
        }
        else WriteStatus(coop::ShopStaleCommand(secs));
        finished = true;
        }
    }
    else if (verb == "money")
    {
        // money [<amount>]   - TEST-ONLY (T-478, owner 1447 b): with an amount, THIS game's player faction's money becomes <amount>
        // through the game's own Ownerships::takeMoney on the T-810 money road (only when money may change; pp.money written at
        // once); alone, the money is printed. One line [TEST] money before=<n> after=<n> (money.cpp MoneyTestCommand). Main thread.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::MoneyTestCommand(Trim(rest))); finished = true;
    }
    else if (verb == "keepermoney")
    {
        // keepermoney <homeKey> <squad> <amount>   - TEST: on the holder of the shop's area, the money of a keeper squad of that shop
        // building (the squad's world id or its template's string id) becomes <amount> through the shop record; the game running the keeper takes it (items.cpp
        // ShopKeeperMoneyCommand).
        std::string hk, sq; long long amount = -1;
        if (!(is >> hk >> sq >> amount)) WriteStatus("error keepermoney: needs <homeKey> <squad> <amount> (a whole number) - nothing set");
        else WriteStatus(coop::ShopKeeperMoneyCommand(hk, sq, (amount < 0 || amount > 2000000000LL) ? -1 : (int)amount));
        finished = true;
    }
    else if (verb == "keeperlist")
    {
        // keeperlist [<x>,<y>|all] [<page>]   - T-164 B4-0 (TEST, read-only): every loaded NPC squad with a home building,
        // one [KEEPER] row per squad and one per indoor piece of that building with an inventory, 64 lines a page like
        // shoplist. Row numbers are what `buytest keeper <n>` takes. items.cpp KeeperListCommand.
        // keeperlist [<x>,<y>|all] nohome [<page>]   - T-984 (TEST, read-only): the NPC squads with NO home building instead, one
        // [KEEPER] nohome row each (items.cpp KlNoHomeList); the keeperlist rows `buytest keeper` takes are left as they were.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::KeeperListCommand(Trim(arg))); finished = true;
    }
    else if (verb == "buildings") { WriteStatus(coop::BuildingsCommand()); finished = true; }
    else if (verb == "towns") { WriteStatus(coop::TownsCommand()); finished = true; }
    else if (verb == "pendnote")   /* TEST-ONLY verb (T-580): pendnote add <townSid> <x> <z> [stale|asleep|home <buildingKey>] | clear | show <townSid> <x> <z> - a test note of a town at a world position in decision 34's pending set; home: a note homed at that building only (T-1099) (store.cpp StorePendNoteCommand) */
    {
        std::string op, town, kind, homeKey; float x = 0.0f, z = 0.0f; is >> op;
        if (op != "clear" && !(is >> town >> x >> z)) WriteStatus("error pendnote: add / show need <townSid> <x> <z> (numbers) - nothing added");
        else { if (op == "add") { is >> kind; if (kind == "home") { std::string rest; std::getline(is, rest); homeKey = Trim(rest); } } WriteStatus(coop::StorePendNoteCommand(op, town, x, z, kind, homeKey)); }
        finished = true;
    }
    else if (verb == "persontrip")
    {
        // persontrip check <worldId> - TEST-ONLY: a group awake here saved as the heartbeat saves it, cut into its shell and
        // members, assembled again and compared field by field (store.cpp StorePersonTripCommand). [PTRIP] check lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::StorePersonTripCommand(Trim(arg))); finished = true;
    }
    else if (verb == "storetest")
    {
        // storetest nopos <worldId or part of one> | storetest nopos off   - TEST-ONLY lever: that group's next SLEEP write reads as if
        // none of its members were in the world and its platoon stood at 0,0 (store.cpp StoreTestCommand, RecordPosChoose).
        // T-1334 (DEV build): storetest home show|drop <buildingKey> | storetest home move <buildingKey> <toBuildingKey> - the group the
        // building's residents hand names: read its live and record home / lose its home by the engine's removeOwnedObject 0x7EB550 /
        // move to the other building by the engine's setHomeBuilding 0x7EBE40 (store.cpp StoreHomeTestCommand). [STORE] storetest home lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::StoreTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "townlist") { WriteStatus(coop::TownListCommand()); finished = true; }   // towns1: read-only, every town with name and position
    else if (verb == "townnear") { WriteStatus(coop::TownNearCommand()); finished = true; }   /* T-795 step 4 (TEST, read-only): the nearest town to the player and its distance - the harness's town-far check */
    else if (verb == "townparity") { WriteStatus(coop::TownParityCommand()); finished = true; }   /* TEST, read-only: one [TOWNPARITY] row per placed town + a digest line */
    else if (verb == "ownbuilding") { WriteStatus(coop::OwnBuildingCommand()); finished = true; }
    else if (verb == "jobtest")
    {
        // jobtest work <characterUid> <buildingKey> [plain] [task=<n>]   - P17 TEST-ONLY lever (items.cpp JobTestCommand): this game's
        // own character gets the engine's own giveOrder 0x5D1640 on the first loaded building, furniture row or interior piece whose
        // key, instance id, record id or name contains the text (any case, one or more words; near=<x>,<z> takes the match nearest
        // that point) - default task 87 OPERATE_MACHINERY, as a player's order (`plain` = without the player-order argument).
        // door=<i> (0-31) gives the order on door i of that building instead (a gate's door: REPAIR is task 95).
        // jobtest work <characterUid> notarget task=<n> [plain]   - T-1250 TEST-ONLY (dev build): the same giveOrder with NO target,
        // so the task's own search picks one (task 112: the cage finder and its scorer run only with an empty target).
        // jobtest input <buildingKey> <itemSid> <n> [section=<name>]   - TEST-ONLY: n of the item into that machine's input section
        // (boxtest's path, the section whose limit list names the item unless one is named). jobtest show <needle> [near=<x>,<z>] -
        // read-only. jobtest list <needle> [radius] - read-only, every match with its position and distance.
        // jobtest stop <characterUid>   - T-610 TEST-ONLY: this game's own character's orders dropped (dropAllOrders 0x506A10), its order
        // target reset (0x506AA0), its standing jobs dropped (0x5067F0) and its current task ended (the task's end flag); ok only when
        // the order list and the standing job list both read empty after.
        // jobtest offlist <characterUid>   - T-1692 TEST-ONLY (dev build): this game's own character is taken off the list of the cage,
        // bed or machine he is in, as a job's end step does, and stays in it (spawn.cpp SeatOffListRun). One [JOB] jobtest offlist line.
        // jobtest craft <buildingKey> <productSid> [count]   - T-1192 TEST-ONLY: that product added `count` times (default 1) to a
        // crafting bench's craft list as the crafting window's recipe click does (CraftQueueAdd 0x2B5C60, which sets the recipe
        // and switches its inputs on when none is set); the list count, recipe, state, each section's on/off byte and item count
        // before and after; refused when the building is not a CraftingBuilding or the sid is no record here.
        // jobtest click <characterUid> <buildingKey> [near=<x>,<z>]   - T-1191 TEST-ONLY: this game's own character gets the DIRECT
        // order a player's right click on the building gives (the building's own task rule, giveOrder without Shift, old orders
        // cleared), so it walks there and works; [JOB] jobtest click line with the task, the click point and the character's position.
        // The character may also be name:<Name>, spawned:<Template>[#k] or made:<label> (one made during the run).
        // T-1294: a storage piece (a chest) takes the loot road a right click on it takes - task 26 with no click point.
        // jobtest craftread <buildingKey>   - T-1558 TEST-ONLY (dev build), read-only: what the crafting window's description panel
        // shows for the bench's head order, through the panel's own calls - smith (uid, record), skill, kind, predicted result, costs,
        // critical-success chance, and the bench's runner. jobtest craftmade <buildingKey> <productSid>   - T-1558 TEST-ONLY (dev
        // build), read-only: each stack of the product in the bench with its quality and the crafter's name the item carries.
        // Each prints the machine's name, product, inputs and sections. [JOB] lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::JobTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "cagetest")
    {
        // cagetest <copyUid> nearest [faction=<name>] [hours=<n>]   - P43 / T-478 TEST-ONLY lever (spawn.cpp CageTestCommand): this game's engine cages the other game's
        // character's copy in the nearest free cage at the K2 safe point (setPrisonMode, as a guard's task); PrisonWatchCopies then
        // sends the owner MSG_PRISON IN as for a guard's caging. [ARREST] cagetest lines.
        // T-1442 TEST-ONLY: <copyUid> may also be made:<label>, spawned:<Template>[#k] or name:<Name>[#k] (coop::LeverNameUid, as
        // capturetest carry resolves its words), so a lever-made NPC's copy can be caged; a uid reads as before.
        std::string arg; std::getline(is, arg);
        arg = Trim(arg);
        const size_t cgSp = arg.find(' ');
        const std::string cgWord = arg.substr(0, cgSp);
        unsigned int cgUid = 0;
        std::string cgLab;
        const int cgNr = coop::LeverNameUid(cgWord, &cgUid, &cgLab);
        if (cgNr < 0) WriteStatus("error cagetest: the copy - " + cgLab);
        else
        {
            if (cgNr > 0)
            {
                std::ostringstream cgs;
                cgs << cgUid << (cgSp == std::string::npos ? std::string() : arg.substr(cgSp));
                DebugLog("[ARREST] cagetest copy " + cgWord + " -> uid=" + cgs.str().substr(0, cgs.str().find(' ')) + " (" + cgLab + ")");
                arg = cgs.str();
            }
            WriteStatus(coop::CageTestCommand(arg));
        }
        finished = true;
    }
    else if (verb == "tmplname")
    {
        // tmplname <templateStringId> [new shown name...]   - TEST-ONLY lever (T-922, spawn.cpp TmplNameLever): the record with
        // that stringID gets the rest of the line as its shown name on this game only (the engine's renameRecord), so a SPAWN
        // this game sends names the template as a game in another language would; with no name the current one is logged.
        // [TMPLNAME] line.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::TmplNameLever(Trim(arg))); finished = true;
    }
    else if (verb == "treattest")
    {
        // treattest <copyUid> <part|all> <bandage 0..1>   - TEST-ONLY lever (spawn.cpp TreatTestCommand): the other game's character's
        // copy's bandage values are raised at the K2 safe point as a medic's work does; TreatTick then sends the owner MSG_TREAT.
        // [HEAL] treattest lines. The copy may be named `spawned:<Template>` or `name:<Name>` (resolved as kill resolves them), since
        // a spawned character's uid differs run to run.
        std::string arg; std::getline(is, arg);
        arg = Trim(arg);
        const size_t sp = arg.find(' ');
        const std::string first = arg.substr(0, sp);
        unsigned int tuid = 0; std::string lab;
        const int nr = coop::LeverNameUid(first, &tuid, &lab);
        if (nr < 0) { DebugLog("[HEAL] treattest '" + first + "' refused: " + lab); WriteStatus("error treattest: " + lab); }
        else
        {
            if (nr > 0) { DebugLog("[HEAL] treattest " + lab); std::ostringstream ua; ua << tuid; arg = ua.str() + (sp == std::string::npos ? std::string() : arg.substr(sp)); }
            WriteStatus(coop::TreatTestCommand(arg));
        }
        finished = true;
    }
    else if (verb == "kitgive")
    {
        // kitgive <ownUid> <itemSid> [n 1..5]   - TEST-ONLY lever (spawn.cpp KitGiveCommand): n items made from the record sid are added
        // to this game's own character at the K2 safe point through the engine's whole-inventory add. [HEAL] kitgive lines.
        // The character may be named made:<label>, spawned:<Template> or name:<Name> (LeverNamesToUids).
        std::string arg, why; std::getline(is, arg);
        WriteStatus(LeverNamesToUids(&arg, &why) ? coop::KitGiveCommand(arg) : "error kitgive: " + why); finished = true;
    }
    else cmdChainD = true;   /* no verb of the third part - try the fourth */
    if (cmdChainD)
    {
    if (verb == "chattest")
    {
        // chattest link <1-40> [uid] | chattest garbage   - TEST-ONLY (T-1153, chat.cpp TestInner, reached as the chat lever's `test ...`):
        // link puts <n> links to the first item of the loaded character <uid> (none given: the first selected character) in the chat's typing line through the Shift +
        // middle-click's own step (LinkPut, its 16-link check included) and sends the line through Enter's own send; garbage sends
        // three broken link codes on the wire as written (Expand skipped). One `[CHAT] ok chattest ...` line; each receiver logs
        // `[CHAT] in ... links=<k> plain=<bytes>`.
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        WriteStatus(coop::ChatCommand("test " + rest));
        finished = true;
    }
    else if (verb == "tradetest")
    {
        // tradetest order <targetUid> [actorUid] | status | press accept|cancel   - TEST-ONLY (T-1167 piece 1, policy.cpp PolicyTradeTest):
        // order gives the actor (actorUid, else the first selected character, else this game's first player character) order 26
        // on the target through the engine's own giveOrder, so the trade pre-check hook decides as for a click ([TRADE] precheck
        // line; the TRADE window or "Out of trading range"); status reads the TRADE window back; press fires ACCEPT / CANCEL's own
        // handler as a click. One `ok tradetest ...` line. Main thread.
        // T-1167 piece 2: | offer <itemKey|name> <n> | cats <n> - this side's offer of one item of this character's set to n (0 takes it
        // out; never past what the character holds), as the window's clicks would; the money box set to the text as if typed (checked
        // against the purse: "You don't have that much." / "Type an amount."). An NPC target of `order` is refused (no real loot order).
        // T-1167 piece 3 build 4: | drop [x y] - the engine's mouse set to (x, y) (default: the middle of this player's offer pane) around
        // the HOOKED release-over-no-window 0x712AD0 on the cursor (an item put there first: cursortest pick me <section> <x> <y> [all]),
        // so the mod's drop decision, the offer-add and the put-back run as for a person's let-go; road=offered|back|engine on the line.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::PolicyTradeTest(Trim(rest)));
        finished = true;
    }
    else if (verb == "renametest")
    {
        // renametest <name> [uid]   - TEST-ONLY (T-1153, spawn.cpp RenameTestCommand): this game's own character <uid> (none given:
        // T-1228: `renametest <name> bought` = the newest character a T478 animal / slave buy put in this game's player faction;
        // T-1398: `renametest <name> hired` = the person the newest own hire took on (its `joined=1` line's uid; never a dead one);
        // the first selected one) renamed
        // through Character::setName's hooked entry (NameSetOwn), the setter the name sync hooks; the other games apply it
        // (NameApplyToCopy). One `[NAME] ok renametest uid=.. name=.. was=..` line.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::RenameTestCommand(rest));
        finished = true;
    }
    else if (verb == "mpesc")
    {
        // mpesc   - TEST-ONLY (T-1154, ui.cpp UiMpEscCommand): the ESC key as MyGUI hands it to the pause menu's MULTIPLAYER
        // window (its own key handler); the engine's menu toggle a real ESC also makes is not made.
        WriteStatus(coop::UiMpEscCommand() ? "ok mpesc" : "error mpesc");
        finished = true;
    }
    else if (verb == "bailtest")
    {
        // bailtest <copyUid>   - TEST-ONLY lever (spawn.cpp BailTestCommand): the bail confirm's own steps for one caged copy of
        // another game's character at the K2 safe point (no money taken), then its owner is told as after a real bail. [PRISON] lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BailTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "slavetest")
    {
        // slavetest <uid> <state 0..3>   - TEST-ONLY lever (spawn.cpp SlaveTestCommand): the engine's setSlaveState on that
        // character as a task would call it; on a copy the owner is asked when this game runs its area. [SLAVE] lines.
        // slavetest own <state 0..3>   - the same on every living own character of this game; the answer counts set and refused.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::SlaveTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "locktest")
    {
        // locktest read <uid|near> | locktest open|close <uid|near> shackles|cage | locktest escape <uid|near>   - P42 TEST-ONLY lever
        // (spawn.cpp; near = the nearest living caged character this game runs within 300 units of its player character, its uid and
        // name in the answer)
        // LockTestCommand): read a prisoner's shackle and cage locks here (and the owner's word known here); open or close one as a
        // pick's result at the K2 safe point (on a copy: a rescuer's pick, asked of the owner); order our caged character to escape
        // (GET_OUT_OF_CAGE_ESCAPE). [LOCK] lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::LockTestCommand(Trim(arg))); finished = true;
    }
#ifdef SW_DEV_BUILD
    else if (verb == "dlglocktest")
    {
        // dlglocktest <uid | name:<Name>[#k] | spawned:<Template>[#k]> <dialog id>   - T-1429 s14 TEST-ONLY lever, DEV build only (dlglock.cpp DlgLockTestArm / DltRun): at the next
        // K2 safe point the conversation <dialog id> (its dialogue stringID, as the [DLGLOCK] lines print conv=) is locked on the
        // character <uid> here exactly as the line effect 'lock this dialog' locks it (the engine's operator[] on the character's lock table, the row
        // set 1), between the before / after reads a played line gets - so the row goes to the world server as that line's would when
        // this game runs the character and holds its key. A uid this game does not run is refused (error). One [DLG] line.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::DlgLockTestArm(Trim(arg))); finished = true;
    }
#endif
    else if (verb == "buyhouse")
    {
        // buyhouse <buildingKey|nearest> [cats=<n>] | buyhouse show <buildingKey|last>   - P18 fold 1 (TEST LEVER): the REAL purchase (the engine's
        // own buy callback - the price is taken), or a read of the house's owner, doors and residents. build.cpp BuyHouseCommand.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::BuyHouseCommand(Trim(arg))); finished = true;
    }
    else if (verb == "doortest")
    {
        // doortest open|close|lock|npclock|show|break|mend <nearest|next|last|gate|key> | doortest show held   - T-160 / T-1141
        // (TEST-ONLY): this game moves one door the way its own world would (openDoor / closeDoor - an NPC's use of a gate too - the
        // lock button, the NPC lock action, the engine's door hit until it breaks, the engine's repair step until it mends), or reads
        // one; `gate` = the nearest gate. break / mend only where the mod's own noticing writes the door's record. doors.cpp
        // DoorTestCommand. [DOORTEST] lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::DoorTestCommand(Trim(arg))); finished = true;
    }
#ifdef SW_DEV_BUILD
    else if (verb == "dooronstop")
    {
        // dooronstop <flip|lock>:<door key|last> ...   - TEST-ONLY, DEV build only: 1 to 8 doors armed while the world server runs; in the
        // tick its area map has been silent for 2 s each is opened if shut and shut if open (flip), or gets its lock button (lock), so
        // the changes are written to a server that is gone. Also wall:<town wall key>=<damage> and <cage|camp|shop>:<x,y>; `show` before
        // the words only reads them. doors.cpp DoorOnStopCommand / DoorOnStopTick. [DOORTEST] onstop lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::DoorOnStopCommand(Trim(arg))); finished = true;
    }
#endif
    else if (verb == "dooruse")
    {
        // dooruse <door key | nearest | last> me|npc   - T-1199 fold 2 TEST-ONLY: this game's player character (me) or the nearest of
        // this game's own living NPCs to the door (npc) gets the engine's own OPEN_DOOR order (task 72, giveOrder, old orders cleared) on
        // that door (found as doortest finds it, then doortest's `last`), so the AI open action and openDoor run for real - under Owner
        // only refused for this game's player on another non-teammate player's door, never for an NPC. items.cpp DoorUseCommand; [DOOR] line.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::DoorUseCommand(Trim(arg))); finished = true;
    }
    else if (verb == "townrepop")
    {
        // townrepop on|off|show   - P18 fold 2 (TEST LEVER): while on, every town the engine asks about is rebuilt by its own path
        // (worldgen.cpp TownRepopCommand) - a zone that loads then runs the town rebuild that drops saved buildings.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::TownRepopCommand(Trim(arg))); finished = true;
    }
    else if (verb == "towngen")
    {
        /* DECISION 48 (P8a): `towngen client` IS GONE.  The verb keeps its on/off lever and its report; the sub-verb
           that declared a game a client for the rest of the process is refused by name, with the reason, so a plan
           or harness still sending it gets an error that says what happened rather than a silent no-op. */
        std::string mode; is >> mode;
        if (mode == "client") WriteStatus("error towngen client: RETIRED - the game that holds the area generates its town's people; there is no client declaration");
        else if (mode != "on" && mode != "off") WriteStatus("error towngen: on|off");
        else { coop::SetTownGenOn(mode == "on"); WriteStatus("ok towngen"); }
        finished = true;
    }
    else if (verb == "speedvote")
    {
        // speedvote <speed> - E40 / decision 45. This player's OWN setting, as a vote: 0 pauses, any pace up to
        // coopclock::kClockSpeedMax (the buttons' 1, 2, 5, or a speed mod's 3, 10 ...) is accepted. Under `timemode
        // consensus` the slowest vote wins and 0 pauses the whole world; under `timemode fixed` only the host's
        // vote counts and a client's is recorded and ignored. It does NOT set this game's speed - the notebook's
        // broadcast does that, on every game at once - so `speedvote 0` followed by a report is how a run
        // measures a deliberate pause without a human touching the keyboard (the engine ignores injected input,
        // F010, so there is no other way to press the key).
        std::string n; is >> n;
        if (n.empty()) WriteStatus("error speedvote: <speed> (0 = pause, up to 50)");
        else if (!coop::SpeedVoteCommand((float)atof(n.c_str()))) WriteStatus("error speedvote: refused (0 = pause, or a pace above 0 up to 50)");
        else WriteStatus(std::string("ok speedvote ") + n);
        finished = true;
    }
    else if (verb == "gamespeed")
    {
        // gamespeed <x> - a test-only lever. Writes x straight into the engine's speed global, as a speed mod's own
        // code does: no button, no key, no setter call, no vote. The mod's clock tick then sees a change it did not
        // make and takes it as this player's vote. x is any number 0..1000, so a run can also write a speed the mod
        // refuses (above 50). `gamespeed sweep <from> <to> <step> <everyMs>` repeats the write from the clock tick every
        // everyMs (16..5000) from `from` to `to`, at most 100 writes - a speed mod's slider.
        std::string n; is >> n;
        if (n == "sweep")
        {
            float a = -1.0f, z = -1.0f, st = 0.0f; unsigned int ms = 0;
            is >> a >> z >> st >> ms;
            const float steps = (st != 0.0f) ? (z - a) / st : -1.0f;
            if (!(a >= 0.0f && a <= 1000.0f && z >= 0.0f && z <= 1000.0f) || !(steps >= 0.0f && steps <= 99.0f) || ms < 16 || ms > 5000)
                WriteStatus("error gamespeed sweep: <from 0..1000> <to 0..1000> <step towards to> <everyMs 16..5000>, at most 100 writes");
            else if (coop::GameSpeedTestSweep(a, z, st, ms) != 0) WriteStatus("error gamespeed: no speed global on this build");
            else WriteStatus("ok gamespeed sweep");
            finished = true;
        }
        const float x = n.empty() ? -1.0f : (float)atof(n.c_str());
        float was = -1.0f; int rc = 0;
        if (finished) {}
        else if (n.empty() || !(x >= 0.0f && x <= 1000.0f)) WriteStatus("error gamespeed: <x> (0..1000)");
        else if ((rc = coop::GameSpeedTestWrite(x, &was)) != 0) WriteStatus(rc == -1 ? "error gamespeed: no speed global on this build" : "error gamespeed: the write faulted");
        else { std::ostringstream o; o << "ok gamespeed " << n << " was " << was; WriteStatus(o.str()); }
        finished = true;
    }
    else if (verb == "timeskip")
    {
        // timeskip <hours> | show - T-1183 TEST-ONLY lever (owner decision 1494; store.cpp TimeSkipTestCommand). This game's
        // clock forward by <hours> (above 0, at most 22) through the engine's load-path clock restore write set, as a load or
        // the join jump sets it, so timers and hour schedules see the new time; send it to BOTH games, the world server's
        // clock follows. show reads the clock only. [TIME] T-1183 timeskip lines: the clock before and after, the shared clock.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::TimeSkipTestCommand(arg)); finished = true;
    }
    else if (verb == "timemode")
    {
        // timemode [fixed|admin|consensus|vote|locked|latest] - E40 / decision 45. The hosting option that decides whose speed setting
        // sets the world's pace. Kept by the notebook process in options.txt beside `basepolicy`, accepted only
        // from the game the notebook calls the session authority, and handed back to every game - so a value
        // takes effect here only after it has been stored there, and there is one enforcement point that
        // outlives any single game. With no argument this reports what the notebook's CLOCK last said.
        std::string mode; is >> mode;
        if (mode.empty()) WriteStatus(std::string("ok timemode ") + coop::TimeModeName());
        else if (mode != "fixed" && mode != "admin" && mode != "consensus" && mode != "vote" && mode != "locked" && mode != "latest") WriteStatus("error timemode: admin|fixed|consensus|vote|locked|latest");   /* latest: Latest choice wins (T-1499) */   /* admin: GAME SPEED CONTROL Admin only, stored as fixed */
        else if (!coop::StoreSendOption("timemode", mode == "admin" ? std::string("fixed") : mode)) WriteStatus("error timemode: no notebook link - the option is kept by SharedWastelandsServer.exe, not by this game");
        else WriteStatus("ok timemode sent");
        finished = true;
    }
    else if (verb == "refill")
    {
        // refill [now <town stringID or name>]   - refill1 (T374, docs/design-refill1.md s4; TEST-ONLY): with no argument the
        // [REFILL] counters. `refill now <town>` marks that town due at its next check-up on the game that holds it: the
        // 5-day wait is skipped, the nearby-player rule is NOT. `refill ahead <hours> <town>` stamps that town's last fill <hours>
        // ahead of now at that check-up, as a game on a faster clock left it. Never used in play.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::RefillCommand(rest)); finished = true;
    }
    else if (verb == "townres" || verb == "towns2")
    {
        // townres [now <town stringID or name> [nosight] | kill <town> <n>]   - towns2 (TEST-ONLY): with no argument the
        // [TOWNS2] counters. `now` skips one town's 5-day wait on the game that holds it (nosight: the sight rule is ignored
        // for that walk); `kill` kills n living members of that town's first eligible resident group (one is always left).
        // `towns2` is the same verb; `townres` exists because the cloud watcher's extra-command verbs are letters only.
        // `townres popdrop` - TEST-ONLY (towngen.cpp TownPopLeverImpl): the next check-up of a town this game holds near its player
        //   lowers group 1's target and cap by one person, once (the town population record then carries a change no older save holds).
        std::string rest; std::getline(is, rest);
        if (Trim(rest) == "popdrop") WriteStatus(coop::TownPopLever("drop"));
        else WriteStatus(coop::Towns2Command(rest));
        finished = true;
    }
    else if (verb == "hometown")
    {
        // hometown set <squad world id | same | from <town>> to <town sid | townpop id>  |  hometown show <squad world id | same | from <town>>
        //   T-1590 piece 2 (b) TEST-ONLY (store.cpp HomeTownLever; T3406): one awake NPC squad this game runs gets that home town the way the
        //   game moves one - homed to a building of that town through the engine's setHomeBuilding, read back; a resident squad (role 0xB) is
        //   refused (H-T1590-obsolete). Its record carries it at its next heartbeat write. `show` is read only (and names the role). [STORE] hometown lines.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::HomeTownLever(rest));
        finished = true;
    }
    else if (verb == "towntime")
    {
        // towntime period <hours 1-120> | towntime period show - T-4 TEST-ONLY lever (towngen.cpp TownTimePeriodCommand): the town
        // clock period every NEW due is written with on this game (default 120); nothing else about the town clock changes. Send
        // it to BOTH games. [TOWNTIME] TEST-ONLY period line once per change; period= on the [TOWNTIME] REPORT.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::TownTimePeriodCommand(rest)); finished = true;
    }
    else if (verb == "recruitmult")
    {
        // recruitmult [auto|1|2|3|4]   - recruit3 (TEST-ONLY lever for the host option `recruitmult`): with no argument it
        // reports this game's option, the player slots seen and the multiplier it would apply. With one it asks the
        // notebook to store it for the world - accepted only from the session authority, like `basepolicy`.
        std::string v; is >> v;
        if (v.empty()) WriteStatus("ok recruitmult " + coop::RecruitMultStatus());
        else if (!coopr::RecruitMultValueOk(v)) WriteStatus("error recruitmult: auto|1|2|3|4");
        else if (!coop::StoreSendOption("recruitmult", v)) WriteStatus("error recruitmult: no notebook link - the option is kept by SharedWastelandsServer.exe, not by this game");
        else WriteStatus("ok recruitmult sent");
        finished = true;
    }
    else if (verb == "recruitlist")
    {
        // recruitlist <x> <z> <r>   - recruit3, READ-ONLY: every loaded character within r of (x,z), counted by faction
        // (Drifters first). Also printed as `[RECRUIT] list ...`. It creates, moves and sends nothing.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::RecruitListCommand(Trim(arg))); finished = true;
    }
    else if (verb == "basepolicy")
    {
        // basepolicy [shared|owner|locked] - E36 / decision 40. With NO argument it reports what this game has
        // been told. With one it asks the notebook process to store it for the whole world; the notebook
        // accepts that only from the game it calls the session authority, and hands the stored map back to
        // every game - so a value only ever takes effect here after it has been stored there. The refusal is
        // the notebook's to make and to log, deliberately: one enforcement point, and it is the one that
        // outlives any single game.
        std::string mode; is >> mode;
        if (mode.empty()) WriteStatus(std::string("ok basepolicy ") + coop::BasePolicyName());
        else if (mode != "shared" && mode != "owner" && mode != "locked") WriteStatus("error basepolicy: shared|owner|locked");
        else if (!coop::StoreSendOption("basepolicy", mode)) WriteStatus("error basepolicy: no notebook link - the option is kept by SharedWastelandsServer.exe, not by this game");
        else WriteStatus("ok basepolicy sent");
        finished = true;
    }
    else if (verb == "heartbeat")
    {
        // heartbeat on|off - E47-S2: publish this game's owned AWAKE world groups every 30 s and ~2 s after an item move
        // or a wake, instead of only when they fall asleep (F660). Default OFF for the first run (decision D8).
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error heartbeat usage"); }
        else { coop::SetHeartbeatOn(mode == "on"); WriteStatus("ok heartbeat"); }
        finished = true;
    }
    else if (verb == "zonestate")
    {
        // zonestate on|off - piece 3a: capture zone files on write, override zone loads from records.
        // Default ON since AUD 2026-09-17 (`zonestate off` is the control); the client sweeps for its own
        // player-faction characters through it, so its squad is only announced while this is on (F474).
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error zonestate usage"); }
        else { coop::SetZoneStateOn(mode == "on"); WriteStatus("ok zonestate"); }
        finished = true;
    }
    else if (verb == "relations")
    {
        // relations on|off - P3 piece 2: forward/apply faction standings. Default ON.
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error relations usage"); }
        else { coop::SetRelationsOn(mode == "on"); WriteStatus("ok relations"); }
        finished = true;
    }
    else if (verb == "peace")
    {
        // peace on|off - E42, a DEVELOPER-ONLY lever (user approval 2026-09-05). It makes every faction
        // answer "not an enemy, and an ally" about any character in a player faction, and every
        // player-faction character answer the same about everyone else, by intercepting the two
        // decisions the ENGINE asks (Character::isEnemyOf / isAllyOf). It changes NO stored
        // relation value: nothing goes on the wire, nothing reaches the save, and relations.cpp is
        // neither consulted nor disturbed. Default OFF; both games run it locally.
        // peace fight <faction>[,<faction>] - owner 1205 a, TEST-ONLY: the same lever in its FIGHT form (peace.cpp PeaceFightLever):
        // two player-side characters, and a pair whose non-player side is in one of the named factions (the run's own opponent,
        // spawned with `spawnfaction`), are left to the engine. `peace on` is plain peace again; `peace off` ends both.
        std::string mode; is >> mode;
        if (mode == "fight")
        {
            std::string rest; std::getline(is, rest);
            WriteStatus(coop::PeaceFightLever(Trim(rest)));
        }
        else if (mode != "on" && mode != "off") { WriteStatus("error peace usage: peace on|off | peace fight <faction>[,<faction>]"); }
        else { coop::SetPeaceOn(mode == "on"); WriteStatus("ok peace"); }
        finished = true;
    }
    else if (verb == "store")
    {
        // store on|off   - P1 persistence: write/apply sleeping records. Default ON.
        // store server <addr> <port>   - P2: connect to SharedWastelandsServer.exe (port 0 = back to the in-game store)
        std::string mode; is >> mode;
        if (mode == "server")
        {
            std::string addr; unsigned int port = 0; is >> addr >> port;
            const bool ok = coop::SetStoreServer(port ? addr : std::string(), (unsigned short)port);
            /* E38 / decision 43: pointing a game at a notebook process is a declaration that this is a co-op
               world - the folder it is about to read and write is shared. If the file said `single` (or there was
               no file), the role moves to `host`: a game with a notebook link and no session is the only game in
               that world, which is what the host role means everywhere else in this build. A `join` that follows
               overrides it back to client. */
            if (ok && port != 0 && coop::RoleIsSingle()) coop::ConfigSetRole(coop::kRoleHost, "the `store server` verb - a notebook link means a co-op world");
            WriteStatus(ok ? "ok store server" : "error store server");
        }
        else if (mode != "on" && mode != "off") { WriteStatus("error store usage"); }
        else { coop::SetStoreOn(mode == "on"); WriteStatus("ok store"); }
        finished = true;
    }
    else if (verb == "orderdrive")
    {
        // orderdrive on|off   - H021. Default ON since AUD 2026-09-17 - copies walk by move orders;
        // `orderdrive off` is the straight-push control. See replicate.h.
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error orderdrive usage"); }
        else { coop::SetOrderDrive(mode == "on"); WriteStatus("ok orderdrive"); }
        finished = true;
    }
    else if (verb == "pathdrive")
    {
        // pathdrive on|off   - D1 (read-movement). Default ON (D1-c) - a copy far from its aim walks by the engine's own
        // pathfinder (CharMovement::setDestination); `pathdrive off` = the push + H024 unstick. See replicate.h.
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error pathdrive usage"); }
        else { coop::SetPathDrive(mode == "on"); WriteStatus("ok pathdrive"); }
        finished = true;
    }
    else if (verb == "handoff")
    {
        // handoff auto <n>   - H019 / M-C: hand up to n puppets their authority's current goal as an
        // order (alternating inject / control) and score the copy's first free pass ([VERDICT] handoff).
        std::string mode; int n = 0; is >> mode >> n;
        if (mode != "auto" || n <= 0) { WriteStatus("error handoff usage: handoff auto <n>"); }
        else { std::ostringstream o; o << "ok handoff " << coop::HandoffAuto(n); WriteStatus(o.str()); }
        finished = true;
    }
    else if (verb == "nativecombat")
    {
        // nativecombat on|off   - H015/P059. See combat.h. Default ON since combat1 (user decision 2026-09-25).
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error nativecombat usage"); }
        else { coop::SetNativeCombat(mode == "on"); WriteStatus("ok nativecombat"); }
        finished = true;
    }
    else if (verb == "taskinstall")
    {
        // taskinstall on|off - F384 / P055. **DEFAULT OFF.** Installs a TASK_MELEE_FOCUSED Task
        // directly as the puppet's current action, with ZERO AI decision passes - the fifth attempt
        // at P-15, and the first that does not route through the thing that broke the other four.
        // Off restores the pre-F384 behaviour so the run can measure it against its own absence.
        // STRICT since AUD 2026-09-17: a bare or mistyped mode used to mean OFF.
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error taskinstall usage"); }
        else { coop::SetTaskInstall(mode == "on"); WriteStatus("ok taskinstall"); }
        finished = true;
    }
    else if (verb == "taskweapon")
    {
        // taskweapon on|off - P057 / F394 / F407. **DEFAULT OFF.** Hands a puppet with empty hands
        // the engine's own TASK_DRAW_WEAPON task, which does all its work synchronously at install
        // time, needing no AI pass and no per-frame driver.
        //
        // **IT USED TO DO A SECOND THING - EVICT THE REQUIREMENTS MEMO AT AI+0x238 - AND THAT IS
        // DELETED, NOT DISABLED (F407).** The eviction was written because the cached refusal was
        // believed to "answer forever". **T101 measured `evaluated=100 servedFromCache=28` of
        // `attempts=128`: 78% of attempts evaluated the requirements FRESH and refused anyway**, so
        // it was clearing a cache the majority path never consulted - while racing an ungated
        // worker-thread writer into the same red-black tree (F401).
        //
        // Separate from `taskinstall` on purpose, so the arms are distinguishable in the log rather
        // than inferred: (off,off) control, (on,off) does the weapon get drawn at all.
        // **(on,on) REMAINS BARRED** - not for the F401 reason, which is now gone, but for the
        // transient-`Tasker` double-free: one apply would install the equip task and microseconds
        // later end and delete it to install the melee task, in a field the worker thread reads
        // every frame. **Sequencing those onto different ticks is the next build, not this one.**
        // STRICT since AUD 2026-09-17: a bare or mistyped mode used to mean OFF.
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error taskweapon usage"); }
        else { coop::SetWeaponTask(mode == "on"); WriteStatus("ok taskweapon"); }
        finished = true;
    }
    else if (verb == "swingrepl")
    {
        // swingrepl on|off - F348. Default ON. The peer is told when a blow starts and writes the
        // engine's own three fields to begin it; the AI decision gate is untouched either way.
        // Off restores the pre-F348 behaviour so a run can measure the fix against its absence.
        // STRICT since AUD 2026-09-17: a bare or mistyped mode used to mean ON.
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error swingrepl usage"); }
        else { coop::SetSwingReplication(mode == "on"); WriteStatus("ok swingrepl"); }
        finished = true;
    }
    else if (verb == "combatpulse")
    {
        // combatpulse on|off  - F233. Default OFF (combat.cpp: g_combatPulse = false - the measured
        // variant failed and was left switchable; the comment here said ON and was corrected
        // AUD 2026-09-17). Exists so a run can measure the fix against its own absence without a rebuild.
        // STRICT since AUD 2026-09-17: a bare or mistyped mode used to mean ON.
        std::string mode; is >> mode;
        if (mode != "on" && mode != "off") { WriteStatus("error combatpulse usage"); }
        else { coop::SetCombatPulse(mode == "on"); WriteStatus("ok combatpulse"); }
        finished = true;
    }
    else if (verb == "puppetai")
    {
        // puppetai <uid> on|off   - DIAGNOSTIC ONLY. Turn one puppet's decision gate off, or
        // back on, on THIS instance.
        //
        // Why it exists (T068/F226): the peer now enters combat mode, but its combat state
        // machine never reaches any action state - 70 transitions, all of them alternating
        // between two states, zero swings, while the authority produced 639 transitions across
        // eight states including 75 swings. The leading explanation is that the puppet's
        // decisions are gated off, and Kenshi's AI combat class is exactly the thing that would
        // need a decision to choose an attack.
        //
        // That explanation is CHEAP TO TEST and expensive to assume, which is the whole of
        // lesson 16. This command tests it: ungate one puppet mid-fight and see whether swings
        // appear in the [COMBAT] state log.
        //
        // It is NOT a fix and must not become one by default. An ungated puppet is a
        // free-running clone again, which is the defect F152 exists to prevent.
        unsigned int uid = 0; std::string mode;
        is >> uid >> mode;
        ::Character* c = (uid != 0) ? coop::FindSpawned(uid) : 0;
        if (c == 0)
        {
            WriteStatus("err puppetai: unknown uid");
            ErrorLog("[PUPPETAI] puppetai refused: no local character for uid " + std::string(mode));
        }
        else if (mode != "on" && mode != "off") { WriteStatus("error puppetai usage"); }   /* AUD-b: STRICT - a bare or mistyped mode used to mean ON */
        else
        {
            bool on = (mode == "on");
            coop::SuppressCharacter(c, on);
            WriteStatus("ok puppetai");
            SW_DEVLOG("[PUPPETAI] puppetai uid set: decisions now "
                     + std::string(on ? "SUPPRESSED" : "LIVE")
                     + " - DIAGNOSTIC, an ungated puppet is a free-running clone");
        }
        finished = true;
    }
    else if (verb == "attack")
    {
        // attack <attackerUid> <victimUid> [taskType]   - LOCAL, no session needed.
        // Default 5 = TASK_MELEE_FOCUSED (a deliberate duel rather than opportunistic).
        // attack <attackerUid> name <Name> [taskType]   - TEST-ONLY: the victim is the loaded character on THIS game whose name keys
        // as <Name> (coopsay::TalkPersonKey: case-insensitive, '_' and a space alike), nearest to the attacker at any distance
        // (speech.cpp LeverNearestNamed, kLeverPickAny). The name runs to the end of the line, except that a last word made only
        // of digits, after at least one name word, is the task type. The picked uid is logged ([ATTACK] attack name) before the
        // [ATTACK] attack ordered line, because a spawned or town character's uid is not known before the run. In this form the attacker may
        // also be spawned:<Template> or name:<Name> (coop::LeverNameUid, as `kill` reads it), so a character made during the run can be
        // ordered to attack; the attacker must be one this game drives (net::IsUidMine) - the order releases the attacker's own hold on
        // fighting, which is never done to another game's copy.
        // attack <attacker> <victim> [taskType]   - TEST-ONLY (T-918): the victim may be spawned:<Template>[#k] or name:<Name>[#k]
        // too, resolved by the same coop::LeverNameUid as the attacker (spawned: = the [LIFE] spawned rows for that template, this
        // game's own first and a copy only when it drives none, newest first; name: = the nearest loaded character within 1000 units
        // of this game's own player character, copies included). The picked uid is logged ([ATTACK] attack victim) before the
        // [ATTACK] attack ordered line; a form that does not resolve is refused with the resolver's words ([ATTACK] attack refused: the victim).
        std::string rest; std::getline(is, rest);
        std::istringstream ws(rest);
        std::string w0, w1;
        ws >> w0 >> w1;
        if (w1 == "name")
        {
            unsigned int a = 0; int type = 5;
            std::string al;
            const int anr = coop::LeverNameUid(w0, &a, &al);
            if (anr == 0) { std::istringstream us(w0); us >> a; }
            else if (anr > 0) DebugLog("[ATTACK] attack attacker " + al);
            std::string words, last, w; int nw = 0;
            while (ws >> w)
            {
                if (nw > 0) { if (!words.empty()) words += " "; words += last; }
                last = w; ++nw;
            }
            if (nw >= 2 && last.find_first_not_of("0123456789") == std::string::npos) { std::istringstream ts(last); ts >> type; }
            else if (nw >= 1) { if (!words.empty()) words += " "; words += last; }
            const std::string nameKey = coopsay::TalkPersonKey(words);
            ::Character* ac = (a != 0) ? coop::FindSpawned(a) : 0;
            if (anr < 0)
            {
                DebugLog("[ATTACK] attack name refused: the attacker - " + al);
                WriteStatus("error attack name: " + al);
            }
            else if (a == 0 || nameKey.empty())
            {
                DebugLog("[cmd] usage: attack <attackerUid> name <Name> [taskType]   ('_' = a space; a last word of digits is the task type)");
                WriteStatus("error attack usage");
            }
            else if (ac == 0)
            {
                DebugLog("[ATTACK] attack name '" + nameKey + "' refused: the attacker uid " + w0 + " is not on this game");
                WriteStatus("error attack name: the attacker is not here");
            }
            else if (!net::IsUidMine(a))
            {
                std::ostringstream rs; rs << "[ATTACK] attack name '" << nameKey << "' refused: the attacker uid " << a << " is not driven by this game";
                DebugLog(rs.str());
                WriteStatus("error attack name: the attacker is not driven by this game");
            }
            else
            {
                unsigned int vu = 0; float vd = -1.0f; std::string vn, why;
                if (coop::LeverNearestNamed(nameKey, coop::kLeverPickAny, ac, 1.0e30f, &vu, &vd, &vn, &why) == 0)
                {
                    DebugLog("[ATTACK] attack name '" + nameKey + "' refused: " + why);
                    WriteStatus("error attack name: " + why);
                }
                else if (vu == 0)
                {
                    DebugLog("[ATTACK] attack name '" + nameKey + "' refused: the nearest such character ('" + vn + "') has no uid on this game");
                    WriteStatus("error attack name: the character has no uid");
                }
                else
                {
                    std::ostringstream pk;
                    pk << "[ATTACK] attack name '" << nameKey << "' -> victim uid=" << vu << " '" << vn << "' dist=" << (int)vd
                       << " (nearest to attacker uid=" << a << ") taskType=" << type;
                    DebugLog(pk.str());
                    bool ok = coop::AttackLocal(a, vu, type);
                    if (ok) coop::P323AiStrike(vu);   // PROBE P323
                    WriteStatus(ok ? "ok attack" : "error attack");
                }
            }
        }
        else
        {
            /* the attacker may be spawned:<Template> / name:<Name> here too (a character made during the run attacking a player's
               character named by its uid - the name form finds no player characters); it must be one this game drives */
            std::istringstream ns(rest);
            unsigned int a = 0, v = 0; int type = 5;
            std::string aw, vw; ns >> aw >> vw;
            std::string al, vl;
            const int anr = coop::LeverNameUid(aw, &a, &al);
            if (anr == 0) { std::istringstream us(aw); us >> a; }
            else if (anr > 0) DebugLog("[ATTACK] attack attacker " + al);
            /* T-918 TEST-ONLY: the victim may be spawned:<Template>[#k] or name:<Name>[#k] (the attacker's resolver) */
            const int vnr = (anr < 0) ? 0 : coop::LeverNameUid(vw, &v, &vl);
            if (vnr == 0) { std::istringstream us(vw); us >> v; }
            else if (vnr > 0) DebugLog("[ATTACK] attack victim " + vl);
            if (!(ns >> type)) type = 5;
            if (anr < 0)
            {
                DebugLog("[ATTACK] attack refused: the attacker - " + al);
                WriteStatus("error attack: " + al);
            }
            else if (vnr < 0)
            {
                DebugLog("[ATTACK] attack refused: the victim - " + vl);
                WriteStatus("error attack: " + vl);
            }
            else if (anr > 0 && !net::IsUidMine(a))
            {
                std::ostringstream rs; rs << "[ATTACK] attack refused: the attacker uid " << a << " is not driven by this game";
                DebugLog(rs.str());
                WriteStatus("error attack: the attacker is not driven by this game");
            }
            else if (a == 0 || v == 0)
            {
                DebugLog("[cmd] usage: attack <attacker> <victim> [taskType] | attack <attacker> name <Name> [taskType]"
                         "   (attacker / victim = a uid, spawned:<Template>[#k] or name:<Name>[#k];"
                         " 4=MELEE_ATTACK, 5=TASK_MELEE_FOCUSED, 61=UNPROVOKED_FOCUSED)");
                WriteStatus("error attack usage");
            }
            else
            {
                bool ok = coop::AttackLocal(a, v, type);
                WriteStatus(ok ? "ok attack" : "error attack");
            }
        }
        finished = true;
    }
    else if (verb == "tasks")
    {
        // tasks <uid>  - the character's goal, position, order lists and animation ([LIFE] tasks line). Read-only.
        // tasks name <Name>  - TEST-ONLY (T-478 T1998): the uid is the loaded character on THIS game whose name keys as <Name>
        // (coopsay::TalkPersonKey: case-insensitive, '_' and a space alike; the name runs to the end of the line; `<Name>#<k>` =
        // the k-th nearest), nearest at any distance to this game's first own player character (speech.cpp LeverNearestNamed,
        // kLeverPickAny: own or another game's copy, standing, down or dead), because a captor's or a slave's uid changes each run.
        // The pick is logged ([LIFE] tasks name), then the same [LIFE] tasks line. Read-only.
        // tasks near <x> <z> [<r>]  - TEST-ONLY (T-578, F2149): every loaded character on THIS game within r (default 10, flat x/z)
        // of the point, nearest first: [LIFE] tasks near #i (uid, mine, dist, pos) + the same [LIFE] tasks line each, then a tally
        // (speech.cpp TasksNearCommand). Read-only.
        std::string rest; std::getline(is, rest);
        std::istringstream ws(rest);
        std::string w0;
        ws >> w0;
        unsigned int uid = 0;
        if (w0 != "name" && w0 != "near") { std::istringstream us(w0); us >> uid; }
        if (w0 == "near")
        {
            std::string nr; std::getline(ws, nr);
            WriteStatus(coop::TasksNearCommand(nr));
        }
        else if (w0 == "name")
        {
            std::string words, w;
            while (ws >> w) { if (!words.empty()) words += " "; words += w; }
            const std::string nameKey = coopsay::TalkPersonKey(words);
            float nd = -1.0f; std::string nn, why;
            if (nameKey.empty())
            {
                DebugLog("[cmd] usage: tasks <uid> | tasks name <Name>   ('_' = a space)");
                WriteStatus("error tasks usage");
            }
            else if (coop::LeverNearestNamed(nameKey, coop::kLeverPickAny, 0, 1.0e30f, &uid, &nd, &nn, &why) == 0)
            {
                DebugLog("[LIFE] tasks name '" + nameKey + "' refused: " + why);
                WriteStatus("error tasks name: " + why);
            }
            else if (uid == 0)
            {
                DebugLog("[LIFE] tasks name '" + nameKey + "' refused: the nearest such character ('" + nn + "') has no uid on this game");
                WriteStatus("error tasks name: the character has no uid");
            }
            else
            {
                std::ostringstream pk;
                pk << "[LIFE] tasks name '" << nameKey << "' -> uid=" << uid << " '" << nn << "' dist=" << (int)nd
                   << " (nearest to this game's first own player character)";
                DebugLog(pk.str());
                coop::ReportTask(uid);
                WriteStatus("ok tasks");
            }
        }
        else if (uid == 0)
        {
            DebugLog("[cmd] usage: tasks <uid> | tasks name <Name> | tasks near <x> <z> [<r>]");
            WriteStatus("error tasks usage");
        }
        else
        {
            coop::ReportTask(uid);
            WriteStatus("ok tasks");
        }
        finished = true;
    }
    else if (verb == "spawnfaction")
    {
        // spawnfaction <name>   - subsequent spawns join that faction (name may have spaces)
        // spawnfaction          - clear, back to inheriting the reference character's faction
        std::string rest;
        std::getline(is, rest);
        rest = Trim(rest);
        bool ok = coop::SetSpawnFaction(rest);
        WriteStatus(ok ? "ok spawnfaction" : "error spawnfaction");
        finished = true;
    }
    else if (verb == "wound")
    {
        // wound <uid> <part> <stun> [cut]  - TEST HARNESS: damage one part on a character we
        // own, so the KO question can be asked deterministically instead of by lottery. The part is
        // 0.. (the same part on every game: partlist.h) or a name as statedump prints it (Chest, Left_Arm).
        // The character may be named made:<label>, spawned:<Template> or name:<Name> (LeverNamesToUids).
        unsigned int uid = 0; std::string part, words, why; double stun = 0, cut = 0;
        std::getline(is, words);
        const bool named = LeverNamesToUids(&words, &why);
        std::istringstream ws(words);
        ws >> uid >> part >> stun;
        if (!(ws >> cut)) cut = 0;
        if (!named)
        {
            DebugLog("[cmd] wound refused: " + why);
            WriteStatus("error wound: " + why);
        }
        else if (uid == 0 || part.empty())
        {
            DebugLog("[cmd] usage: wound <uid> <part> <stun> [cut]");
            WriteStatus("error wound usage");
        }
        else
        {
            WriteStatus(coop::WoundPartLever(uid, part, (float)stun, (float)cut));
        }
        finished = true;
    }
    else if (verb == "bedhold")
    {
        // bedhold on|off   - TEST-ONLY lever (spawn.cpp BedHoldLever), on the body's own game: while on, BED requests from other
        // games wait untouched and hold no carry drop, so the rescuer's "carrying nothing" is applied first (the reversed
        // order); off lets them be acted on. [BED] TEST-ONLY bedhold line.
        std::string arg;
        is >> arg;
        WriteStatus(coop::BedHoldLever(arg));
        finished = true;
    }
    else if (verb == "mirrorcap")
    {
        // mirrorcap <n>   - T-354 TEST-ONLY lever (spawn.cpp MirrorTestCapLever): the character table refuses new rows while n or
        // more are occupied (0 = off), so the full path - and the NOT_SHOWN report to another game's owner - runs without
        // filling 4096 rows. [LIFE] mirrorcap / uid mirror FULL / NOT_SHOWN lines; the [LIFE] REPORT's mirrorTestCap.
        int cap = -1;
        if (!(is >> cap) || cap < 0)
        {
            DebugLog("[cmd] usage: mirrorcap <rows, 0 = off>");
            WriteStatus("error mirrorcap usage");
        }
        else WriteStatus(coop::MirrorTestCapLever(cap));
        finished = true;
    }
    else if (verb == "squadset")
    {
        // squadset [<radius>]   - T-1429 s10 TEST lever, READ-ONLY (store.cpp StoreSquadSetLever): every squad bound to a world id within
        // radius (default 3000) of this game's player character, awake or asleep, and its six settings read off it now (type, base town,
        // resident, imprisoned, squad number, restock time) - one [SQSET] line each. Writes, sends and changes nothing.
        std::string rest; std::getline(is, rest);
        const std::string sum = coop::StoreSquadSetLever(Trim(rest));
        DebugLog("[SQSET] " + sum);   /* T-1429 copy settings (F1457): the summary in the game log too, so a plan can match it */
        WriteStatus(sum);
        finished = true;
    }
    else if (verb == "p113squad")
    {
        // p113squad <cycles 1..50> [awake|sleep|alt] [sourceWorldId] | report | stop  - T-341 TEST-ONLY lever (store.cpp, PROBE P113):
        // per cycle the store builds a sleeping squad 25 m from GetTarget from a record (CreateUnknownSquad), reloads it once (LoadPod),
        // waits for the engine's wake (60 s ceiling), then Faction::removeSquad removes it (awake, or after the engine sleep pair),
        // and waits until P113 saw its records destroyed. [SHAREDLIVE] lines; [SHAREDHEAD] destroy / SECOND DESTROY / SHARED HEAD lines.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::P113SquadLever(rest));
        finished = true;
    }
    else if (verb == "eatbite")
    {
        // eatbite <eaterUid | animal> <victimUid> <seconds 1..120>  - T-327 TEST-ONLY lever (effect.cpp EatBiteLever): once a frame at
        // the K2 safe point, victim->gettingEaten(1.0, eater) THROUGH the hooked entry, until <seconds> pass or the call answers 1.
        // `animal` = the nearest living, standing animal this game drives within 100 m of the victim. [EFFECT] eatbite lines.
        std::string eaterArg;
        unsigned int victim = 0;
        double seconds = 0;
        if (!(is >> eaterArg >> victim >> seconds))
        {
            DebugLog("[cmd] usage: eatbite <eaterUid | animal> <victimUid> <seconds 1..120>");
            WriteStatus("error eatbite usage");
        }
        else WriteStatus(coop::EatBiteLever(eaterArg, victim, (float)seconds));
        finished = true;
    }
    else if (verb == "limbtest")
    {
        // limbtest cut <ownUid> <limb 0-3> | limbtest fit <ownUid> <limb 0-3> <robotLimbSid> [level=<n>] | limbtest show <uid>  - TEST-ONLY
        // lever (clothing.cpp LimbTestLever). cut: this game's own character loses that limb through MedicalSystem::amputate with
        // the severed limb item, as combat does; fit: a robotic limb item made from the sid is fitted on that stump through
        // MedicalSystem::setRobotLimbItem, as a saved fitted limb is loaded; level=<n> (0..1000) makes the item at that level,
        // else at the engine's default level. Both run at the K2 safe point. show: any character's four limbs (each fitted item's
        // quality and level), read now. Limb 0 left arm, 1 right arm, 2 left leg, 3 right leg. [LIMB] limbtest lines.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::LimbTestLever(rest));
        finished = true;
    }
    else if (verb == "squadtest")
    {
        // squadtest add <ownUid|first> <n 1..8> [templateSid]  - TEST-ONLY lever (hire.cpp SquadTestArm / RunSquadTest at the K2
        // safe point): n characters from the CHARACTER record (default 2205-gamedata.base, the Drifter) are hired by this game's
        // player into the squad of its character ownUid - `first`: its first living player-faction character, for a game with no
        // uids (single player). Announced to the other games only when linked. A named (unique) record: n 1, the loaded original
        // hired if there is one, else one body made and the engine's 'already made' slot written. [SQUAD] lines, one per member.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::SquadTestArm(Trim(rest)));
        finished = true;
    }
    else if (verb == "statstest")
    {
        // statstest squad <level 1..100> | statstest show <uid>  - TEST-ONLY lever (stats.cpp StatsTestLever): every character
        // of this game's own squad gets its skills, attributes, attack and defence set to level and the engine's stat
        // recalculation run; the stats sender carries the new values to the copies. [STATS] lines, one per member. show: a
        // character's main combat values here (own or copy), read now.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::StatsTestLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "stancetest")
    {
        // stancetest <uid> <block|ranged|taunt|hold|passive|chase> <0|1> | stancetest <uid> show  - TEST-ONLY lever
        // (combat.cpp StanceTestLever): that stance button's saved mode of a character this game runs (a copy is refused),
        // set through the engine's own setter (Character vtable +0x308) as the panel's stance buttons set it, then read
        // back; show: the six stance bytes of any loaded character (own or copy), read now. [TEST] stancetest lines.
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::StanceTestLever(Trim(rest)));
        finished = true;
    }
    else if (verb == "sneaktest")
    {
        // sneaktest <ownUid> on|off   - P40 TEST-ONLY lever (spawn.cpp SneakTestCommand): this game's own character in or out of
        // sneaking through the engine's Character::setStealthMode, as the sneak button; [SNEAK] sneaktest lines.
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::SneakTestCommand(Trim(arg))); finished = true;
    }
#ifdef SW_DEV_BUILD
    else if (verb == "memtest")
    {
        // memtest <person> <about> <tag>   - TEST-ONLY: the engine's long-term memory of <person> (run by this game) gets the tag about
        // <about>: 5 captor, 4 thief, 3 freed me. Both are uid | name:<N> | made:<label>. crime.cpp MemTestCommand.
        // memtest <person> <about> show  - what <person>'s squad remembers of <about>, its players' entries and its record's (MemShowCommand).
        std::string p, q, w; is >> p >> q >> w;
        WriteStatus(w == "show" ? coop::MemShowCommand(p, q) : coop::MemTestCommand(p, q, (int)strtol(w.c_str(), 0, 10))); finished = true;
    }
#endif
    else if (verb == "koself")
    {
        // koself <uid> [seconds]  - P11 fold 1 TEST-ONLY lever (appearance.cpp KoSelfLever): on the game that DRIVES <uid>,
        // knock it out with the engine's own knockout (medical.cpp KnockOutOwned) and push its STATE; seconds (0..7200, default
        // 0 = the engine's own clock) holds the wake-up clock at least that long (T-1411: kept through the engine's own resets of
        // the clock, e.g. a put-down - appearance.cpp KoSelfHoldTick). [KOTEST] koself lines: the call, then a check
        // one tick and 2 s later (prone / unconcious / took). T652: `wound` did not knock the character out.
        // koself name <name> [seconds]  - TEST-ONLY (the carried hand-in fixture): the uid is the nearest own, living, non-player
        // character with that name ('_' = a space) within 300 units of this game's first player character (speech.cpp
        // LeverNearestNamed); then the same KoSelfLever.
        // koself spawned:<Template> [seconds]  - T-920 TEST-ONLY: the uid is the latest [LIFE] spawned uid of that template on
        // this game, resolved as `kill spawned:<Template>` resolves it (items.cpp P105NameUid): a character made during the run
        // (a spawned pet) has a uid that differs run to run, and `koself name` / `bodydown` skip player-faction characters.
        // Then the same KoSelfLever; [KOTEST] koself spawned:<Template> -> uid=.. names the pick.
        std::string rest; std::getline(is, rest);
        std::string nameKey; int nameSeconds = 0; unsigned int nearUid = 0;
        if (coopsay::KoSelfNameNearParse(rest, &nameKey, &nearUid, &nameSeconds))
        {
            // koself name <name> near <anchorUid> [seconds]  - T-1422 TEST-ONLY (DEV build; a release build refuses it): as `koself
            // name`, but the uid is the nearest own, living, non-player character with that name that is NOT already down
            // (speech.cpp LeverNearestNamed, kLeverPickOwnStanding; `#<k>` = the k-th nearest) within 300 units of the anchor
            // character AS THIS GAME SEES IT - e.g. the copy of another player's character - so the game that runs a guard (the
            // far host) can knock out one fighting next to the other player. [KOTEST] koself name .. near lines; then KoSelfLever.
#ifdef SW_DEV_BUILD
            ::Character* anchor = coop::FindSpawned(nearUid);
            unsigned int nu = 0; float nd = -1.0f; std::string nn, why;
            std::ostringstream an; an << nearUid;
            if (anchor == 0)
            {
                DebugLog("[KOTEST] koself name '" + nameKey + "' near " + an.str() + " refused: no character with that uid on this game");
                WriteStatus("error koself name near: no anchor character " + an.str() + " on this game");
            }
            else if (coop::LeverNearestNamed(nameKey, coop::kLeverPickOwnStanding, anchor, 300.0f, &nu, &nd, &nn, &why) == 0)
            {
                DebugLog("[KOTEST] koself name '" + nameKey + "' near " + an.str() + " refused: " + why);
                WriteStatus("error koself name near: " + why);
            }
            else
            {
                std::ostringstream pk;
                pk << "[KOTEST] koself name '" << nameKey << "' near " << nearUid << " -> uid=" << nu << " '" << nn << "' dist=" << (int)nd;
                DebugLog(pk.str());
                WriteStatus(coop::KoSelfLever(nu, (float)nameSeconds));
            }
#else
            DebugLog("[KOTEST] koself name '" + nameKey + "' near .. refused: a TEST-ONLY form - this is not a test (DEV) build");
            WriteStatus("error koself name near: TEST-ONLY, not a test build");
#endif
            finished = true;
        }
        else if (coopsay::KoSelfShortParse(rest, &nameKey))
        {
            // koself <uid|made:<label>|spawned:<Template>> short  - T-540 TEST-ONLY (DEV build; a release build refuses it): the
            // engine's own knockout at strength 0 on the game that drives it (its 3 s floor; appearance.cpp KoSelfShortLever), no
            // hold, STATE pushed; [KOSELF] line. Before this form, `koself <uid> short` read as `koself <uid>` (seconds 0).
#ifdef SW_DEV_BUILD
            unsigned int su = 0; std::string lab;
            const int sr = coop::LeverNameUid(nameKey, &su, &lab);
            if (sr == 0) su = (unsigned int)strtoul(nameKey.c_str(), 0, 10);
            if (sr < 0)
            {
                DebugLog("[KOSELF] TEST-ONLY short knock-out '" + nameKey + "' refused: " + lab);
                WriteStatus("error koself short: " + lab);
            }
            else if (su == 0)
            {
                DebugLog("[cmd] usage: koself <uid|made:<label>|spawned:<Template>> short (DEV)");
                WriteStatus("error koself short usage");
            }
            else
            {
                if (sr > 0)
                {
                    std::ostringstream pk;
                    pk << "[KOSELF] TEST-ONLY short knock-out " << nameKey << " -> uid=" << su;
                    DebugLog(pk.str());
                }
                WriteStatus(coop::KoSelfShortLever(su));
            }
#else
            DebugLog("[KOSELF] koself .. short refused: a TEST-ONLY form - this is not a test (DEV) build");
            WriteStatus("error koself short: TEST-ONLY, not a test build");
#endif
            finished = true;
        }
        else if (coopsay::KoSelfNameParse(rest, &nameKey, &nameSeconds))
        {
            unsigned int nu = 0; float nd = -1.0f; std::string nn, why;
            if (coop::LeverNearestNamed(nameKey, coop::kLeverPickOwnLiving, 0, 300.0f, &nu, &nd, &nn, &why) == 0)
            {
                DebugLog("[KOTEST] koself name '" + nameKey + "' refused: " + why);
                WriteStatus("error koself name: " + why);
            }
            else
            {
                std::ostringstream pk;
                pk << "[KOTEST] koself name '" << nameKey << "' -> uid=" << nu << " '" << nn << "' dist=" << (int)nd;
                DebugLog(pk.str());
                WriteStatus(coop::KoSelfLever(nu, (float)nameSeconds));
            }
            finished = true;
        }
        else
        {
            std::istringstream ks(rest);
            unsigned int uid = 0; double seconds = 0;
            std::string uidWord; ks >> uidWord;
            bool spawnedRefused = false;
            if (uidWord.compare(0, 8, "spawned:") == 0 || uidWord.compare(0, 5, "made:") == 0)
            {   // T-920: the uid the latest [LIFE] spawned line named for that template here (as kill resolves it); lever1: or made:<label>
                std::string lab;
                if (coop::LeverNameUid(uidWord, &uid, &lab) > 0)
                {
                    std::ostringstream pk;
                    pk << "[KOTEST] koself " << uidWord << " -> uid=" << uid << " (the latest [LIFE] spawned line for that template)";
                    DebugLog(pk.str());
                }
                else
                {
                    DebugLog("[KOTEST] koself '" + uidWord + "' refused: " + lab);
                    WriteStatus("error koself spawned: " + lab);
                    spawnedRefused = true; uid = 0;
                }
            }
            else uid = (unsigned int)strtoul(uidWord.c_str(), 0, 10);
            if (!(ks >> seconds)) seconds = 0;
            if (spawnedRefused) {}   // the refusal above is the status
            else if (uid == 0 || seconds < 0 || seconds > 7200)
            {
                DebugLog("[cmd] usage: koself <uid> [seconds 0..7200] | koself spawned:<Template> [seconds 0..7200] | koself name <name, '_' = a space> [seconds 0..600] | koself name <name> near <anchorUid> [seconds 0..600] (DEV)");
                WriteStatus("error koself usage");
            }
            else WriteStatus(coop::KoSelfLever(uid, (float)seconds));
            finished = true;
        }
    }
    else if (verb == "bodytest")
    {
        // bodytest pending <copyUid>  - TEST-ONLY lever (appearance.cpp BodyTestLever), on the game that holds the COPY: at the
        // end of the copy's next get-up blend the appearance's rebuild-pending byte is set inside the engine's ragdoll pass, so
        // the blend's last update meets a queued body rebuild; the copy body-rebuild guard must hold it. [BODYTEST] lines.
        // bodytest ragdoll <copyUid> | name:<Name> | spawned:<Template>  - TEST-ONLY, the same lever, on the game that holds the
        // COPY: on the copy's next ordinary update outside the engine's ragdoll pass while it lies in ragdoll with a body and no
        // rebuild pending, the rebuild-pending byte is set once (the state a carried, knocked-out copy reaches by itself); the
        // [BODYTEST] lines say whether the copy body-rebuild guard ran or held that rebuild (a human runs - held instead while its
        // animation's has-body byte +0x88 reads 0 - and an animal is held).
        // Either mode takes the name forms (coop::LeverNameUid).
        std::string sub, who, lab; unsigned int uid = 0;
        is >> sub >> who;
        const int nr = coop::LeverNameUid(who, &uid, &lab);
        if (nr < 0) WriteStatus("error bodytest: " + lab);
        else
        {
            if (nr == 0) uid = (unsigned int)strtoul(who.c_str(), 0, 10);
            WriteStatus(coop::BodyTestLever(sub, uid) + (nr > 0 ? " (" + lab + ")" : std::string()));
        }
        finished = true;
    }
#ifdef SW_DEV_BUILD
    else if (verb == "looktest")
    {
        // TEST-ONLY, DEV build only: the release build has no such verb (an unknown command there).
        // looktest <uid>  - TEST-ONLY lever (appearance.cpp LookTestLever): on the game that DRIVES <uid>, one value of its
        // appearance record alternates between its original + 0.1 and its original, and the new APPEARANCE and CLOTHING are sent
        // to the other games at once; this game's own apply waits until the character stands out of ragdoll. [LOOK] lines.
        // looktest restore <uid>  - on the owner: the original value back, sent the same way.
        // looktest quiet <uid>  - T-1556: on the owner, the same change and own apply with NOTHING sent (the other games not told).
        // looktest show <uid>  - the read half, any game: the character's look as this game shows it, read now.
        // looktest show near <radius>  - that line for every character with a uid within <radius> units of the watched character.
        std::string first, who; unsigned int uid = 0; float radius = 0.0f;
        is >> first;
        const bool show = (first == "show");
        const bool restore = (first == "restore");
        const bool quiet = (first == "quiet");
        if (show) { is >> who; uid = (unsigned int)std::strtoul(who.c_str(), 0, 10); }
        else if (restore || quiet) is >> uid;
        else uid = (unsigned int)std::strtoul(first.c_str(), 0, 10);
        if (show && who == "near" && (is >> radius)) WriteStatus(coop::LookTestShowNear(radius));
        else if (uid == 0)
        {
            DebugLog("[cmd] usage: looktest <uid> | looktest restore <uid> | looktest quiet <uid> | looktest show <uid> | looktest show near <radius>");
            WriteStatus("error looktest usage");
        }
        else WriteStatus(show ? coop::LookTestShow(uid) : coop::LookTestLever(uid, restore, quiet));
        finished = true;
    }
#endif   /* SW_DEV_BUILD - looktest */
    else if (verb == "ko")
    {
        // ko <uid>  - M4 state readout: PoseState, hasDied, blood, bleed rate, ownership
        // ko name <Name>  - TEST-ONLY: the uid is the loaded character on THIS game whose name keys as <Name> (coopsay::TalkPersonKey:
        // case-insensitive, '_' and a space alike; the name runs to the end of the line), nearest at any distance to this game's
        // first own player character (speech.cpp LeverNearestNamed, kLeverPickAny: standing, down or dead). The pick is logged
        // ([WOUND] ko name), then the same readout.
        std::string rest; std::getline(is, rest);
        std::istringstream ws(rest);
        std::string w0;
        ws >> w0;
        if (w0 == "name")
        {
            std::string words, w;
            while (ws >> w) { if (!words.empty()) words += " "; words += w; }
            const std::string nameKey = coopsay::TalkPersonKey(words);
            unsigned int nu = 0; float nd = -1.0f; std::string nn, why;
            if (nameKey.empty())
            {
                DebugLog("[cmd] usage: ko <uid> | ko name <Name>   ('_' = a space)");
                WriteStatus("error ko usage");
            }
            else if (coop::LeverNearestNamed(nameKey, coop::kLeverPickAny, 0, 1.0e30f, &nu, &nd, &nn, &why) == 0)
            {
                DebugLog("[WOUND] ko name '" + nameKey + "' refused: " + why);
                WriteStatus("error ko name: " + why);
            }
            else if (nu == 0)
            {
                DebugLog("[WOUND] ko name '" + nameKey + "' refused: the nearest such character ('" + nn + "') has no uid on this game");
                WriteStatus("error ko name: the character has no uid");
            }
            else
            {
                std::ostringstream pk;
                pk << "[WOUND] ko name '" << nameKey << "' -> uid=" << nu << " '" << nn << "' dist=" << (int)nd
                   << " (nearest to this game's first own player character)";
                DebugLog(pk.str());
                coop::ReportKO(nu);
                WriteStatus("ok ko");
            }
        }
        else
        {
            std::istringstream ns(rest);
            unsigned int uid = 0;
            ns >> uid;
            if (uid == 0)
            {
                DebugLog("[cmd] usage: ko <uid> | ko name <Name>");
                WriteStatus("error ko usage");
            }
            else
            {
                coop::ReportKO(uid);
                WriteStatus("ok ko");
            }
        }
        finished = true;
    }
    else if (verb == "health")
    {
        // health <uid>  - per-limb flesh/max/percent plus blood, one diffable line
        unsigned int uid = 0;
        is >> uid;
        if (uid == 0)
        {
            DebugLog("[cmd] usage: health <uid>");
            WriteStatus("error health usage");
        }
        else
        {
            coop::ReportHealth(uid);
            WriteStatus("ok health");
        }
        finished = true;
    }
    else if (verb == "look")
    {
        // look <uid>  - P019, the APPEARANCE of a replicated character: sex, race, body
        // mesh, hair, beard, physique, height, attachment count. F153: this is the layer
        // where the two instances were building different people, and until now nothing
        // in this project could read it.
        unsigned int uid = 0;
        is >> uid;
        if (uid == 0)
        {
            DebugLog("[cmd] usage: look <uid>");
            WriteStatus("error look usage");
        }
        else
        {
            coop::ReportAppearance(uid);
            WriteStatus("ok look");
        }
        finished = true;
    }
    else if (verb == "watchtask")
    {
        // watchtask <uid> [seconds]  - P011, diagnostic: log every goal/hasPendingOrders CHANGE
        unsigned int uid = 0; int secs = 60;
        is >> uid;
        if (!(is >> secs)) secs = 60;
        if (uid == 0)
        {
            DebugLog("[cmd] usage: watchtask <uid> [seconds]");
            WriteStatus("error watchtask usage");
        }
        else
        {
            coop::WatchTask(uid, secs);
            WriteStatus("ok watchtask");
        }
        finished = true;
    }
    else if (verb == "spawncontainer")
    {
        // spawncontainer 1  - explicit-faction spawns keep the reference platoon (a player's own squad)
        // spawncontainer 0  - explicit-faction spawns pass a null container (F103 original)
        // spawncontainer new - TEST-ONLY: explicit-faction local spawns go into a fresh empty squad of that faction (the default)
        //                      (spawn.cpp SpawnTemplate), so the engine cannot put them into a nearby squad another game runs
        // spawncontainer with:<label> - T-1467 TEST-ONLY (DEV build): explicit-faction local spawns go into the NPC squad of the
        //                      lever-made character <label> this game runs (spawn.cpp SetSpawnContainerWith), so 2+ share one squad
        // Only affects spawns that also have an explicit faction set.
        std::string word;
        is >> word;
        const int mode = coopspawn::SpawnContainerWord(word);
        std::string withWhy;
        if (mode == coopspawn::kSpawnContainerBad) WriteStatus("error spawncontainer: usage spawncontainer new | 0 | 1 | with:<label>");
        else if (mode == coopspawn::kSpawnContainerWith)
        {
            if (coop::SetSpawnContainerWith(coopspawn::SpawnContainerWithLabel(word), &withWhy)) WriteStatus("ok spawncontainer with " + coopspawn::SpawnContainerWithLabel(word));
            else WriteStatus("error spawncontainer with: " + withWhy);
        }
        else
        {
            coop::SetSpawnContainerMode(mode);
            WriteStatus(mode == coopspawn::kSpawnContainerNew ? "ok spawncontainer new"
                        : (mode == coopspawn::kSpawnContainerKeep ? "ok spawncontainer keep" : "ok spawncontainer null"));
        }
        finished = true;
    }
    else if (verb == "factions")
    {
        std::string filter; int n = 30;
        is >> filter;
        if (!(is >> n)) n = 30;
        if (filter == "\"\"" || filter == "*") filter.clear();
        coop::ListFactions(filter, n);
        WriteStatus("ok factions");
        finished = true;
    }
    else if (verb == "handle")
    {
        unsigned int uid = 0;
        is >> uid;
        if (uid == 0)
        {
            DebugLog("[cmd] usage: handle <uid> (diagnostic)");
            WriteStatus("error handle usage");
        }
        else
        {
            coop::ReportHandle(uid);
            WriteStatus("ok handle");
        }
        finished = true;
    }
    else if (verb == "templates")
    {
        // templates            - first 20 of everything
        // templates <filter>   - substring match, up to 20
        // templates <filter> N - substring match, up to N
        // A quoted "" is NOT a wildcard: it arrives as a literal two-character filter
        // (T018 hit this). Omit the token entirely to list unfiltered.
        std::string filter; int n = 20;
        is >> filter;
        if (!(is >> n)) n = 20;
        if (filter == "\"\"" || filter == "*") filter.clear();   // forgive the obvious guesses
        coop::ListTemplates(filter, n);
        WriteStatus("ok templates");
        finished = true;
    }
    else if (verb == "spawn" || verb == "spawnlocal")
    {
        // spawn <template name> [dx] [dz] [as <label>]   - replicates if a link is up
        //                                     lever1 TEST-ONLY: the character is marked lever-made (only those count for the
        //                                     levers' spawned:<Template>[#k], on both games); `as <label>` also names it <label>,
        //                                     which `made:<label>` picks on both games - a label already naming a lever-made
        //                                     character here is refused (levermade.h)
        // spawnlocal <...>                  - never replicates (isolates the local path
        //                                     from the network path when diagnosing)
        //
        // Template names CONTAIN SPACES ("Lord Shiro", "Heavy Thrall"), so the name is
        // everything up to the optional trailing numbers rather than one token - T018
        // found that a token-only parse silently made most of the game unreachable.
        std::string rest;
        std::getline(is, rest);
        rest = Trim(rest);
        std::string spawnLabel;
        const std::string whole = rest;
        const int asl = levermade::SplitAsLabel(whole, &rest, &spawnLabel);   /* lever1: `.. as <label>` comes off first */

        double dx = 3.0, dz = 0.0;
        std::string tmpl = rest;

        // Peel up to two trailing numeric tokens off the end; whatever remains is the name.
        for (int peel = 0; peel < 2; ++peel)
        {
            std::string::size_type sp = tmpl.find_last_of(' ');
            if (sp == std::string::npos) break;
            std::string tail = tmpl.substr(sp + 1);
            std::istringstream ts(tail);
            double v = 0;
            char leftover = 0;
            if (!(ts >> v) || (ts >> leftover)) break;   // not purely numeric - stop peeling
            if (peel == 0) dz = v; else dx = v;
            tmpl = Trim(tmpl.substr(0, sp));
        }
        // One trailing number means dx, not dz (the common "spawn X 4" case).
        if (dx == 3.0 && dz != 0.0) { dx = dz; dz = 0.0; }

        std::string labelWhy;   /* lever1 TEST-ONLY: a bad or taken label - nothing is made */
        if (asl < 0) labelWhy = "'as' needs a label after it";
        else if (asl > 0 && !levermade::LabelOk(spawnLabel)) labelWhy = "the label '" + spawnLabel + "' is not 1-40 letters, digits, '_' or '-'";
        else if (asl > 0 && !tmpl.empty())
        {
            const unsigned int had = coop::LeverLabelTaken(spawnLabel);
            if (had != 0)
            {
                std::ostringstream lw; lw.imbue(std::locale::classic());
                lw << "the label '" << spawnLabel << "' already names lever-made uid " << had << " here - a label names one character";
                labelWhy = lw.str();
            }
        }
        if (!labelWhy.empty())
        {
            DebugLog("[cmd] spawn refused: " + labelWhy + " - nothing made");
            WriteStatus("error spawn: " + labelWhy + " - nothing made");
        }
        else if (tmpl.empty())
        {
            DebugLog("[cmd] usage: spawn <template name> [dx] [dz] [as <label>]  (name may contain spaces)");
            WriteStatus("error spawn usage");
        }
        else
        {
            bool ok = false;
#ifdef SW_DEV_BUILD
            if (tmpl.compare(0, 6, "crowd:") == 0)
            {   /* TEST-ONLY: spawn crowd:<n> <template name> [dx] [dz] - n (1-60) of them, 8 apart in rows of ten, no label; with
                   `spawncontainer with:<label>` they all join that person's squad */
                std::istringstream cs(tmpl.substr(6));
                int n = 0, made = 0; std::string one;
                cs >> n; std::getline(cs, one); one = Trim(one);
                if (n >= 1 && n <= 60 && !one.empty() && spawnLabel.empty())
                    for (int i = 0; i < n; ++i)
                        if (coop::SpawnTemplate(one, (float)dx + 8.0f * (float)(i % 10), (float)dz + 8.0f * (float)(i / 10), 0, verb == "spawn", std::string())) ++made;
                std::ostringstream cl; cl.imbue(std::locale::classic());
                cl << "spawn crowd: made " << made << " of " << n;
                DebugLog("[cmd] " + cl.str());
                ok = made > 0 && made == n;
            }
            else
#endif
            ok = coop::SpawnTemplate(tmpl, (float)dx, (float)dz, 0, verb == "spawn", spawnLabel);
            WriteStatus(ok ? (spawnLabel.empty() ? std::string("ok spawn") : "ok spawn as " + spawnLabel) : std::string("error spawn"));
        }
        finished = true;
    }
#ifdef SW_DEV_BUILD
    else if (verb == "camlook")
    {
        /* TEST-ONLY lever (DEV build): camlook <x> <z> [y] - the camera is aimed at world x,z through PlayerInterface::focusCamera
           (handoff.cpp FocusCameraPod, the call playerteleport makes after its teleport), at the terrain's height there or at y.
           No character is moved and no order is given; the engine then loads the area for the camera as it does when a player
           scrolls there. */
        double x = 0, z = 0, y = 0;
        is >> x >> z;
        const bool argsOk = !is.fail();
        bool haveY = false;
        if (argsOk) { is >> y; haveY = !is.fail(); }
        if (!argsOk) { DebugLog("[CAMLOOK] refused: usage camlook <x> <z> [y]"); WriteStatus("error camlook: usage camlook <x> <z> [y]"); }
        else
        {
            float th = 0.0f;
            const int hr = haveY ? 1 : coop::GroundTerrainHeightAt((float)x, (float)z, &th);
            if (!haveY && hr != 1)
            {
                DebugLog(std::string("[CAMLOOK] refused: ") + (hr == 0 ? "no terrain at x,z" : "the terrain height could not be read") + " - give y");
                WriteStatus("error camlook: no terrain height - give y");
            }
            else
            {
                const float fy = haveY ? (float)y : th;
                CamFollowOff("camlook aims at a fixed spot");
                const int cam = coop::FocusCameraPod((float)x, fy, (float)z);
                std::ostringstream o; o.setf(std::ios::fixed); o.precision(1);
                o << "[CAMLOOK] " << (cam == 1 ? "camera focused on " : (cam == 0 ? "NOT focused (no PlayerInterface or no FocusCameraOn row) at " : "focus FAULTED at "))
                  << x << "," << fy << "," << z << " (" << (haveY ? "y given" : "terrain height") << "; no character moved)";
                DebugLog(o.str());
                WriteStatus(cam == 1 ? "ok camlook" : (cam == 0 ? "error camlook: no PlayerInterface or no FocusCameraOn row" : "error camlook: the focus call faulted"));
            }
        }
        finished = true;
    }
    else if (verb == "pingtest")
    {
        /* TEST-ONLY lever (DEV build), T-1393: pingtest world <x> <z> | map <x> <z> | burst <n 1-8> world|map <x> <z> [nogate] | press
           | show - a ping fired as G fires one after its spot is picked (ping.cpp Fire: the sender's 3-in-5-s limit unless nogate, one
           copy to each online teammate, this player's own marker and chat line); a world ping stands on the terrain's height at x,z.
           press runs G's own handler on the mouse where it is (the map's spot when the map is open). show: the [PING] counts. */
        std::string rest; std::getline(is, rest); rest = Trim(rest);
        const std::string r = coop::PingTestCommand(rest);
        DebugLog("[PING] pingtest " + rest + " -> " + r);
        WriteStatus(r);
        finished = true;
    }
    else if (verb == "modkeys")
    {
        /* TEST-ONLY lever (DEV build): modkeys <dll> front on|off | <KEY> tap|down|up|<ms 1..60000> | aim <uid|name:..|spawned:..|made:..> |
           aim at <x> <y> | aim off | show | off - another mod's plugin in this game, and it alone, sees this game's window in front and the
           keys pressed here, while the window stays behind the others (modinput.cpp; the words: common/modinput.h). [MODKEYS] lines: what
           was replaced, how often each function was asked, how often each key was answered as down. */
        std::string rest; std::getline(is, rest);
        WriteStatus(coop::ModInputCommand(Trim(rest)));
        finished = true;
    }
    else if (verb == "camturn")
    {
        /* TEST-ONLY lever (DEV build), T-890: camturn [<yaw>] [yaw <deg>] [pitch <deg>] [dist <d>] | camturn show - the camera's facing,
           tilt and distance set through the engine's own camera setter (handoff.cpp CameraTurnPod: PlayerInterface's function after
           focusCamera, the one the save loader's "rot" / "zoom" use); a value not given keeps the current one. yaw 0 = the camera faces
           +z, 90 = +x, 180 = -z (it sits north of its target, looking south); pitch positive = looking down (the engine's default 30);
           dist in world units (default 150). Where the camera looks is not changed (camlook / camfollow keep doing that; a follow
           stays on). One [CAMFOLLOW] turn line with the values read back before and after. Nothing in the world is moved. */
        std::string rest;
        std::getline(is, rest);
        camturn::Args a;
        if (!camturn::Parse(rest, &a))
        {
            DebugLog("[CAMFOLLOW] turn refused: usage camturn [<yaw>] [yaw <deg>] [pitch <1-89>] [dist <10-3000>] | camturn show");
            WriteStatus("error camturn: usage camturn [<yaw>] [yaw <deg>] [pitch <1-89>] [dist <10-3000>] | show");
        }
        else
        {
            float q0[4] = { 1, 0, 0, 0 }, z0 = 0.0f, y0 = 0.0f, p0 = 0.0f;
            const int r0 = coop::CameraReadPod(q0, &z0);
            const int ok0 = (r0 == 1 && camturn::YawPitchFromQuat(q0, &y0, &p0)) ? 1 : 0;
            std::ostringstream o; o.setf(std::ios::fixed); o.precision(1);
            if (a.show)
            {
                o << "[CAMFOLLOW] turn show ";
                if (ok0) o << "yaw=" << y0 << " pitch=" << p0 << " dist=" << -z0;
                else o << "camera NOT read (" << (r0 == 1 ? "not a rotation" : (r0 == 0 ? "no PlayerInterface, camera or Ogre export" : "FAULTED")) << ")";
                DebugLog(o.str());
                WriteStatus(ok0 ? "ok camturn show" : "error camturn: the camera could not be read");
            }
            else
            {
                const float yaw = a.haveYaw ? a.yaw : y0, pitch = a.havePitch ? a.pitch : p0, dist = a.haveDist ? a.dist : -z0;
                const int needRead = (!a.haveYaw || !a.havePitch || !a.haveDist) ? 1 : 0;
                if (needRead && !ok0)
                {
                    DebugLog("[CAMFOLLOW] turn refused: the camera's current values could not be read - give yaw, pitch and dist");
                    WriteStatus("error camturn: camera not readable - give yaw, pitch and dist");
                }
                else if (pitch < camturn::kPitchMin || pitch > camturn::kPitchMax || dist < camturn::kDistMin || dist > camturn::kDistMax)
                {
                    o << "[CAMFOLLOW] turn refused: a kept value is outside the lever's range (pitch=" << pitch << " dist=" << dist << ") - give it";
                    DebugLog(o.str());
                    WriteStatus("error camturn: a kept value is out of range - give it");
                }
                else
                {
                    float q[4];
                    camturn::QuatFromYawPitch(yaw, pitch, q);
                    const int r = coop::CameraTurnPod(q, -dist);
                    float q1[4] = { 1, 0, 0, 0 }, z1 = 0.0f, y1 = 0.0f, p1 = 0.0f;
                    const int r1 = coop::CameraReadPod(q1, &z1);
                    const int ok1 = (r1 == 1 && camturn::YawPitchFromQuat(q1, &y1, &p1)) ? 1 : 0;
                    o << "[CAMFOLLOW] turn " << (r == 1 ? "set" : (r == 0 ? "NOT set (no PlayerInterface or no FocusCameraOn row)" : (r == 2 ? "NOT set (the setter's first bytes differ)" : "FAULTED")))
                      << " asked yaw=" << yaw << " pitch=" << pitch << " dist=" << dist << " | before ";
                    if (ok0) o << "yaw=" << y0 << " pitch=" << p0 << " dist=" << -z0; else o << "unread";
                    o << " | after ";
                    if (ok1) o << "yaw=" << y1 << " pitch=" << p1 << " dist=" << -z1; else o << "unread";
                    o << " (where the camera looks is unchanged; nothing moved)";
                    DebugLog(o.str());
                    WriteStatus(r == 1 ? "ok camturn" : (r == 2 ? "error camturn: the setter's first bytes differ" : (r == 0 ? "error camturn: no PlayerInterface or no FocusCameraOn row" : "error camturn: the setter faulted")));
                }
            }
        }
        finished = true;
    }
    else if (verb == "updatebackup")
    {
        /* T-1584 TEST-ONLY lever (DEV build): updatebackup again <world> - the world's format.txt back to 3 and the update marks out of
           its records stores on this computer, so the next HOST (or lobby) repeats the one-time backup; updatebackup check <backup folder>
           - the backup's notes file read and every row re-checked against the files there (ok, or the first mismatch). */
        std::string sub, rest;
        is >> sub;
        std::getline(is, rest);
        while (!rest.empty() && (rest[0] == ' ' || rest[0] == '\t')) rest.erase(0, 1);
        while (!rest.empty() && (rest[rest.size() - 1] == ' ' || rest[rest.size() - 1] == '\r')) rest.erase(rest.size() - 1);
        /* inside the DEV-build block that opens above: no directive of its own here (the lever-wiring tests take the nearest directive
           text above a verb, comments included, as that verb's block) */
        if (sub == "again" && !rest.empty()) WriteStatus(coop::StoreUpdateBackupAgain(rest));
        else if (sub == "check" && !rest.empty()) WriteStatus(coop::StoreUpdateBackupCheck(rest));
        else { DebugLog("[cmd] usage: updatebackup again <world> | updatebackup check <backup folder> (DEV)"); WriteStatus("error updatebackup usage"); }
        finished = true;
    }
    else if (verb == "camfollow")
    {
        /* TEST-ONLY lever (DEV build): camfollow <uid> | camfollow off | camfollow <uid> off | camfollow show - the camera is kept on
           that character every frame (CamFollowStep above) until off, camlook, or the character is gone here. show logs what is
           followed and where the camera was last aimed, so a screenshot can be checked against the character's position. */
        std::string a, b;
        is >> a;
        if (!is.fail()) is >> b;
        unsigned int uid = 0;
        { std::istringstream ns(a); ns >> uid; if (ns.fail()) uid = 0; }
        if (a == "off" || b == "off")
        {
            if (g_camFollowUid == 0) DebugLog("[CAMFOLLOW] off (nothing was followed)");
            CamFollowOff("camfollow off");
            WriteStatus("ok camfollow off");
        }
        else if (a == "show")
        {
            std::ostringstream o;
            if (g_camFollowUid == 0) o << "[CAMFOLLOW] show: nothing followed";
            else o << "[CAMFOLLOW] show uid=" << g_camFollowUid << " frames=" << g_camFollowFrames << " aimedAt=" << CamFollowWhere();
            DebugLog(o.str());
            WriteStatus("ok camfollow show");
        }
        else if (uid == 0)
        {
            DebugLog("[CAMFOLLOW] refused: usage camfollow <uid> | off | <uid> off | show");
            WriteStatus("error camfollow: usage camfollow <uid> | off | <uid> off | show");
        }
        else
        {
            ::Character* c = coop::FindSpawned(uid);
            Ogre::Vector3 p;
            if (c == 0 || !coop::SafeReadPosition(c, &p))
            {
                std::ostringstream o; o << "[CAMFOLLOW] refused uid=" << uid << ": no live character with that uid on this game";
                DebugLog(o.str());
                WriteStatus("error camfollow: no live character with that uid here");
            }
            else
            {
                CamFollowOff("another character followed");
                g_camFollowUid = uid; g_camFollowFrames = 0; g_camFollowTrailFirst = 1;
                g_camFollowX = p.x; g_camFollowY = p.y; g_camFollowZ = p.z;
                std::ostringstream o; o << "[CAMFOLLOW] on uid=" << uid << " mine=" << (coop::net::IsUidMine(uid) ? 1 : 0) << " at=" << CamFollowWhere()
                                        << " (the camera aimed at it every frame through focusCamera; nothing moved or selected)";
                DebugLog(o.str());
                WriteStatus("ok camfollow");
            }
        }
        finished = true;
    }
    else if (verb == "claimskip")
    {
        /* TEST-ONLY lever (DEV build, T-1222 elimination run): claimskip off | on | show - off = the setFaction detour's claim skip does
           not act, so the worker job set-up's claim of a world rock runs as in single player (the rock becomes the miner's faction's);
           on = normal (the default); show = the state. One [MINE] claimskip line each (build.cpp ClaimSkipLever). */
        std::string a;
        is >> a;
        if (a == "off" || a == "on" || a == "show")
        {
            const int on = coop::ClaimSkipLever(a == "off" ? 0 : (a == "on" ? 1 : -1));
            WriteStatus(std::string("ok claimskip ") + (on == 1 ? "on" : "off"));
        }
        else
        {
            DebugLog("[MINE] claimskip refused: usage claimskip off | on | show");
            WriteStatus("error claimskip: usage claimskip off | on | show");
        }
        finished = true;
    }
    else if (verb == "campgive")
    {
        /* TEST-ONLY lever (DEV build): campgive off | on | show - off = a camp's piece loads into the outpost that covers it and stays the
           player's (so a run can make one); on = it loads outside every outpost and a taken one is given back to its camp (the default). One [CAMP] campgive line each (build.cpp CampGiveLever). */
        std::string a;
        is >> a;
        if (a == "off" || a == "on" || a == "show")
        {
            const int on = coop::CampGiveLever(a == "off" ? 0 : (a == "on" ? 1 : -1));
            WriteStatus(std::string("ok campgive ") + (on == 1 ? "on" : "off"));
        }
        else
        {
            DebugLog("[CAMP] campgive refused: usage campgive off | on | show");
            WriteStatus("error campgive: usage campgive off | on | show");
        }
        finished = true;
    }
    else if (verb == "camplink")
    {
        /* TEST-ONLY lever (DEV build): camplink foreign on | off | show - on = every area this game saves carries its camp pieces with a
           town link no game here has, as a copy from another game's numbering does; the standing pieces are unchanged. Off at every start.
           One [CAMP] camplink line, and one per area saved with the number of pieces (camp.cpp CampLinkLever, CampLinkPutBack). */
        std::string what, a;
        is >> what >> a;
        if (what == "foreign" && (a == "off" || a == "on" || a == "show"))
        {
            const int on = coop::CampLinkLever(a == "off" ? 0 : (a == "on" ? 1 : -1));
            WriteStatus(std::string("ok camplink foreign ") + (on == 1 ? "on" : "off"));
        }
        else
        {
            DebugLog("[CAMP] camplink refused: usage camplink foreign on | off | show");
            WriteStatus("error camplink: usage camplink foreign on | off | show");
        }
        finished = true;
    }
    else if (verb == "camplist")
    {
        /* TEST-ONLY lever (DEV build): camplist cap <1..256> | off | show - a camp's piece list this game writes is cut at that many pieces,
           as 0.5.2 cut it at 64, and a list of that many counts as cut (camp.cpp CampListLever). Set it before the camp is laid, on every
           game that is to know the list as cut. Off at every start. */
        std::string what;
        int cap = 0;
        is >> what;
        const int ok = what == "off" || what == "show" || (what == "cap" && (is >> cap) && cap >= 1 && cap <= 256);
        if (ok != 0)
        {
            const int now = coop::CampListLever(what == "show" ? -1 : cap);
            std::ostringstream s;
            if (now > 0) s << "ok camplist cap " << now; else s << "ok camplist off";
            WriteStatus(s.str());
        }
        else
        {
            DebugLog("[CAMP] camplist refused: usage camplist cap <1..256> | off | show");
            WriteStatus("error camplist: usage camplist cap <1..256> | off | show");
        }
        finished = true;
    }
    else if (verb == "npcsay")
    {
        /* T-978 TEST-ONLY lever npcsay (DEV build, owner 1463 a): npcsay <Name>[#k] [| <text>] - the NPC of that name this game
           runs says one line as a speech bubble at the next safe point, through the engine's own Dialogue::say (the call the game
           makes for an NPC's ambient lines); the line goes to the other game as any of this game's NPC lines does. Refused on a
           game that holds the NPC as a copy. [TALK] T-978 npcsay lines (speech.cpp NpcSayArm / NpcSayDrain). */
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::NpcSayArm(Trim(arg)));
        finished = true;
    }
    else if (verb == "talkstand")
    {
        /* TEST-ONLY lever talkstand (DEV build): talkstand log | swallow <action number> | late <action number> | spend <cats> | off - a second hook over the game's two public
           conversation functions, standing in for another mod that listens to them (speech.cpp TalkStandArm). */
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::TalkStandArm(Trim(arg)));
        finished = true;
    }
    else if (verb == "npcmoney")
    {
        /* T-478 step 5 TEST-ONLY lever npcmoney (DEV build, T2017): npcmoney <amount> <uid | name:<Name> | spawned:<Template>[#k]> - the
           money of the NPC squad that character is in becomes <amount> on the game that runs the squad's formal leader (a copy is
           refused: the runner's game sets it); the squad's announcement carries it to the other game's copy. [TEST] npcmoney line
           (items.cpp NpcMoneyCommand). */
        long long amount = -1;
        if (!(is >> amount)) WriteStatus("error npcmoney: usage npcmoney <amount> <uid | name:<Name> | spawned:<Template>[#k]> - nothing set");
        else { std::string rest; std::getline(is, rest); WriteStatus(coop::NpcMoneyCommand(amount, Trim(rest))); }
        finished = true;
    }
    else if (verb == "statedump")
    {
        /* T-1429 step 2 TEST-ONLY lever (DEV build): statedump <tag> - every loaded building, door, furniture piece, box, ground item
           and squad on this game, one [DUMP] <tag> <kind> <key> f=v .. line each, sorted by key, and a total line per kind
           (items.cpp StateDumpCommand, src/common/statedump.h). Read only: nothing is written, moved, made or sent. T-1552: a character
           line also ends wid= uid= blood= ko= dead= bands= limbs= parts= stats= (the values its record carries; tools/dump_compare.py --chars). */
        std::string tag;
        is >> tag;
        WriteStatus(coop::StateDumpCommand(tag));
        finished = true;
    }
    else if (verb == "setwriteslow")
    {
        /* TEST-ONLY lever (DEV build): setwriteslow <ms 0-2000> <seconds 1-600> - the writer thread pauses before each plain file, so that files
           wait to be written when the game is ended (ownstore.cpp OwnFilesSlowCommand) */
        long ms = -1, secs = -1;
        if (!(is >> ms >> secs)) secs = -1;
        WriteStatus(coop::OwnFilesSlowCommand(ms, secs));
        finished = true;
    }
    else if (verb == "keeptakehold")
    {
        /* TEST-ONLY lever (DEV build): keeptakehold <squad template> <seconds 0-600> - this game sends no KEEP take for such a squad when it
           newly holds its area (store.cpp KeepTakeHoldCommand); 0 ends it */
        std::string sid; long secs = -1;
        if (!(is >> sid >> secs)) secs = -1;
        WriteStatus(coop::KeepTakeHoldCommand(sid, secs));
        finished = true;
    }
    else if (verb == "setlayhold")
    {
        /* TEST-ONLY lever (DEV build): setlayhold <seconds 0-600> - the squads' sets that arrive on this game wait that long before they are put
           together (store.cpp SetLayHoldCommand); 0 ends it */
        long secs = -1;
        if (!(is >> secs)) secs = -1;
        WriteStatus(coop::SetLayHoldCommand(secs));
        finished = true;
    }
    else if (verb == "powerdump")
    {
        /* TEST-ONLY (DEV build): powerdump <tag> - one [DUMP] <tag> usable <key> f=v .. line for every loaded usable building on this
           game, with no limit on their number, written over many frames (build.cpp PowerDumpCommand). The answer comes at once; the
           dump is whole when its `[DUMP] <tag> usable-end` line is in the log. Read only: nothing is written, moved, made or sent. */
        std::string tag;
        is >> tag;
        WriteStatus(coop::PowerDumpCommand(tag));
        finished = true;
    }
    else if (verb == "dumpdie")
    {
        /* T-1552 TEST-ONLY lever (DEV build ONLY - inside the DEV-build block of levers: the release build has no such verb, it is an unknown command there): dumpdie <tag> -
           the dump `statedump <tag>` writes (items.cpp StateDumpCommand, the same [DUMP] lines), its answer written, the log's held
           lines written (QuietLogFlush(false), as the game's own exit does), then THIS PROCESS IS TERMINATED AT ONCE: no save, no EXIT,
           no window close - the crash-style end the harness's `restart kill` gives (TerminateProcess, exit code -1 as Stop-Process
           -Force), so the dump and the end are ONE instant (T3472: a statedump then a restart kill came 1.9-2.4 s apart). Every log line
           is one WriteFile to the open log file before DebugLog returns (coop_log.cpp WriteLine - the mod keeps no buffer of its own),
           so every [DUMP] line is in Windows' file cache, which a process end does not drop, before the end. A dump that is refused
           (a bad tag, the world tearing down) ends nothing. Sent by the harness's `restart dumpdie <tag>` line (run-T102 Restart-Game). */
        std::string tag;
        is >> tag;
        const std::string dd = coop::StateDumpCommand(tag);
        if (dd.compare(0, 3, "ok ") != 0)
        {
            DebugLog("[DUMPDIE] " + tag + " refused - the game is NOT ended: " + dd);
            WriteStatus("error dumpdie: " + dd + " - the game is NOT ended");
        }
        else
        {
            WriteStatus("ok dumpdie " + dd.substr(3) + " - the process ends now");
            QuietLogFlush(false);
            DebugLog("[DUMPDIE] " + tag + " the dump is written - this game's process ends NOW, crash-style (TerminateProcess on itself: no save, no EXIT, no window close)");
            ::TerminateProcess(::GetCurrentProcess(), (UINT)-1);
        }
        finished = true;
    }
    else if (verb == "spottest")
    {
        /* TEST-ONLY lever (DEV build): spottest list [r] | refillnow [r] | take [r] - the item spots near this game's own character
           (items.cpp SpotTestCommand): list them, make the nearest empty one due now on the area's holder, or pick the nearest one's item */
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::SpotTestCommand(Trim(arg))); finished = true;
    }
    else if (verb == "crashtest")
    {
        /* T-1374 TEST-ONLY lever (DEV build): crashtest av-main | av-worker | throw-main | throw-worker | purecall | abort - the main
           kinds fault in the next main-loop frame (crashwatch.cpp CrashWatchTick, outside any __try of the mod), the worker kinds on
           a new thread now; the game then ends through its own crash handling, writing the [CRASH] line first */
        std::string kind;
        is >> kind;
        WriteStatus(coop::CrashTestCommand(kind));
        finished = true;
    }
    else if (verb == "savefaulttest")
    {
        /* T-1573 item 5 TEST-ONLY lever (DEV build): savefaulttest arm - ONE crash-type fault inside the engine's save frame while
           it holds the save lock (store.cpp SaveFaultTestCommand): the next SavePod's filter must release the lock from the frame's
           own state and the fault retry (the [SAVEFAULT] FAULT line: frameFound=1 state=3 lockReleased=1) */
        std::string arg, n, who;
        is >> arg >> n >> who;   /* T-1573 T3314 rerun: `savefaulttest arm <n> own` - the next n saves of this game's own squads fault, one per save */
        if (!n.empty()) arg += " " + n + (who.empty() ? std::string() : " " + who);
        WriteStatus(coop::SaveFaultTestCommand(arg));
        finished = true;
    }
    else if (verb == "takentest")
    {
        /* T-1586 TEST-ONLY lever (DEV build): takentest stale <uid> | takentest playerchar low|high [uid] - this game takes the uid as the
           adoption sweep does and sends TAKEN by the sweep's own road, at a gen chosen so the other game refuses it and answers
           TAKEN-REFUSED (net/session.cpp SessionTakenTest). One [CMD] takentest line; the status file gets ok / error with it. */
        std::string form, a, b;
        is >> form >> a >> b;
        WriteStatus(coop::net::SessionTakenTest(form, a, b));
        finished = true;
    }
    else if (verb == "filehold")
    {
        /* T-1280 TEST-ONLY lever (DEV build): filehold <name> <seconds 1-600> | filehold off - <name> held open with no sharing for
           that long (FileHoldStep above), so a run can watch each read that feeds a write meet a held file: skipped, kept in memory,
           counted fileLocked[seen,retried], said once, and done at its existing retry once the file is let go. */
        std::string name;
        long secs = 0;
        is >> name;
        if (name == "off")
        {
            if (g_fileHold == INVALID_HANDLE_VALUE) DebugLog("[FILEHOLD] off (nothing was held)");
            FileHoldOff("filehold off");
            WriteStatus("ok filehold off");
        }
        else if (!(is >> secs) || secs < 1 || secs > 600 || !FileHoldNameOk(name))
        {
            DebugLog("[FILEHOLD] refused: usage filehold <name> <seconds 1-600> | off - the name relative to the world data folder or the records store"
                     " (no '..', drive or leading slash)");
            WriteStatus("error filehold: usage filehold <name> <seconds 1-600> | off");
        }
        else
        {
            const std::string wd = coop::StoreDataDir(), od = coop::OwnStoreDir();
            std::string path;
            const char* where = "";
            if (!wd.empty() && U8GetFileAttributes((wd + "\\" + name).c_str()) != INVALID_FILE_ATTRIBUTES) { path = wd + "\\" + name; where = "the world data folder"; }
            else if (!od.empty() && U8GetFileAttributes((od + "\\" + name).c_str()) != INVALID_FILE_ATTRIBUTES) { path = od + "\\" + name; where = "the records store"; }
            if (path.empty())
            {
                DebugLog("[FILEHOLD] refused: " + name + " is in neither the world data folder nor the records store");
                WriteStatus("error filehold: no such file");
            }
            else
            {
                FileHoldOff("another file is held");
                const HANDLE h = U8CreateFile(path.c_str(), GENERIC_READ, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
                if (h == INVALID_HANDLE_VALUE)
                {
                    std::ostringstream o; o << "[FILEHOLD] refused: " << name << " could not be opened with no sharing (Windows error " << ::GetLastError() << ")";
                    DebugLog(o.str());
                    WriteStatus("error filehold: open failed");
                }
                else
                {
                    g_fileHold = h; g_fileHoldName = name; g_fileHoldUntil = ::GetTickCount() + (DWORD)secs * 1000u;
                    std::ostringstream o; o << "[FILEHOLD] held: " << name << " in " << where << " for " << secs << " s, opened with no sharing (TEST-ONLY)";
                    DebugLog(o.str());
                    WriteStatus("ok filehold");
                }
            }
        }
        finished = true;
    }
    else if (verb == "zoneownnext")
    {
        /* T-1372 TEST-ONLY lever (DEV build): zoneownnext <x.y> | off | show - the NEXT game start loads area x.y from the save's own
           file once, not the shared world's copy (store.cpp ZoneOwnNextRead), so an own building the save lacks is remade from its record */
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::ZoneOwnNextCommand(Trim(arg))); finished = true;
    }
    else if (verb == "wentbacknext")
    {
        /* TEST-ONLY lever (DEV build): wentbacknext on | off | show - the NEXT join of a world this computer has an earlier save of runs as
           the join into a world that went back (store.cpp WentBackNextTake), without the world server having gone back */
        std::string arg; std::getline(is, arg);
        WriteStatus(coop::WentBackNextCommand(Trim(arg))); finished = true;
    }
#endif
    else if (verb == "itemlook")
    {
        /* T-1449 (owner 1842, F1782): `itemlook now` - read-only, every build (a test command, owner 1837): every look in a black state
           (A / B / C) on every loaded character at once, [ITEMLOOK] SNAPSHOT lines with the game time (items.cpp IlSnapshot).
           `itemlook force <uid|nearest> <black|nothing|blank|unload>` - TEST-ONLY lever, DEV build only (a player's build answers an
           error): one item look put into a black state through Ogre's own setTextureName / Resource::unload, to prove the sweep sees
           it ([ITEMLOOK] FORCE line; items.cpp IlForce) */
        std::string sub, who, how;
        is >> sub;
        if (sub == "now") WriteStatus(coop::ItemLookNowCommand());
        else if (sub == "force")
        {
#ifdef SW_DEV_BUILD
            is >> who >> how;
            WriteStatus(coop::ItemLookForceCommand(who, how));
#else
            WriteStatus("error itemlook force: TEST-ONLY lever - the test build only");
#endif
        }
        else WriteStatus("error itemlook: usage itemlook now | itemlook force <uid|nearest> <black|nothing|blank|unload>");
        finished = true;
    }
    else if (verb == "charpartest")
    {
        /* T-1463 TEST-ONLY lever (DEV build; a release build refuses it): charpartest owe <uid|made:label|peer> | dropanswer <n 1-20> |
           waitowner <uid|made:label|peer> - a character check owed for that copy by the real entry; the next n character-check answers
           discarded here before they are noted; the check owed and set to wait for its owner (items.cpp CharParTestCommand).
           [CHARPAR] charpartest lines. */
        std::string arg; std::getline(is, arg);
#ifdef SW_DEV_BUILD
        WriteStatus(coop::CharParTestCommand(Trim(arg)));
#else
        DebugLog("[CHARPAR] charpartest refused: a TEST-ONLY lever - this is not a test (DEV) build");
        WriteStatus("error charpartest: TEST-ONLY lever - the test build only");
#endif
        finished = true;
    }
    else if (verb == "aifreeze")
    {
        int v = 0;
        is >> v;
        bool ok = coop::SetWorldAIFreeze(v != 0);
        WriteStatus(ok ? "ok aifreeze" : "error aifreeze");
        finished = true;
    }
    else if (verb == "release")
    {
        coop::ReleaseSuppression();
        WriteStatus("ok release");
        finished = true;
    }
    else
    {
        DebugLog("[cmd] unknown command verb: " + verb);
        WriteStatus("error unknown-verb " + verb);
        finished = true;
    }
    }   /* end of the fourth part of the verb chain */
    }   /* end of the third part of the verb chain */
    }   /* end of the second part of the verb chain */

    if (finished)
    {
        // F222: the latch is `g_lastRaw`, set when the line is READ, not here. `g_lastExecuted`
        // used to be set here and tested there, and after the nonce was introduced it was
        // testing a value the nonce had already been stripped out of - a variable that looked
        // like it guarded duplicates and did not. Removed rather than left to mislead.
        s_pending.clear();
    }
}

int StoreSaveRequestCode(const void* saveMgr);   /* store.cpp (store.h): SaveManager+0xA0, -1 unreadable */
/* The engine's pending request (SaveManager+0xA0) as it stands now - the title pump reads it to tell whether a world is on its way. */
int SaveRequestCodeNow()
{
    SaveManager* sm = SaveManager::getSingleton();
    return sm == 0 ? -1 : StoreSaveRequestCode(sm);
}
/* T-201 PP6' fold (item 6): CAN THE LOAD BE POSTED NOW? 1 = yes (SaveManager+0xA0 reads 0); 0 = a request is pending (+0xA0 != 0 -
   readable, the engine returns it to 0 when that request is done, so the caller waits on it: coopui::LoadPostStep); -1 = never on this
   title (no SaveManager, anySavesExist() false, or +0xA0 unreadable - none of which a wait changes). MAIN THREAD, title pump. */
int LoadPostReady()
{
    SaveManager* sm = SaveManager::getSingleton();
    if (sm == 0 || !sm->anySavesExist()) return -1;
    const int code = StoreSaveRequestCode(sm);
    return code == 0 ? 1 : code < 0 ? -1 : 0;
}
/* T-201 PP6': THE AUTOMATIC LOAD'S POST - SaveManager::load(name), then +0xA0 read back: load() posts NOTHING (no screen, no log)
   when a request is already pending or the engine's busy flag is set (autoload-engine-read Q2), so "posted" is the code, not the call.
   1 = posted (code 2); 0 = not tried, a request is pending (LoadPostReady 0 - wait); -1 = not tried, never on this title (LoadPostReady
   -1); -2 = tried and nothing was posted (load()'s own busy test, which this build cannot read). The caller has checked the folder's
   quick.save already (T243). MAIN THREAD, title pump. Outside the anonymous namespace: ui.cpp calls it. */
int PostLoadChecked(const std::string& saveName)
{
    const int ready = LoadPostReady();
    if (ready <= 0) return ready;
    SaveManager* sm = SaveManager::getSingleton();
    sm->load(saveName);
    return StoreSaveRequestCode(sm) == 2 ? 1 : -2;
}

#ifdef SW_DEV_BUILD
/* T-1457 (owner decision 1824, F1707) - TEST-ONLY: THE READER OF A SWITCHED-OFF TEST BUILD. The address gate refused this game, so
   CommandChannelTick never runs here (no link, no session, no other feature); this reader takes only the lines a run needs to reach
   both REPORT A BUG buttons (src/common/reportroad.h RefusedReaderRefusal): `load <save>` (a world for the pause menu, through the
   engine's own SaveManager::load - its rows found by their own bytes on the report road, AddrTestLoadRowsOk), `uimenu ingame`,
   `uiclick` on a REPORT A BUG button and `uitype bugtext`. The same command and status files and the same `[cmd] new command:` line
   as CommandChannelTick (the harness's ACK), the same poll rate. Compiled into the test build only: a player's build has no reader on
   this road. MAIN THREAD: the switched-off title pump and the report-only frame hook (coop.cpp). */
namespace {
bool RefusedLoad(const std::string& name)   /* true = finished (done or refused), false = retry next poll */
{
    if (AddrTestLoadRowsOk() == 0)
    {
        DebugLog("[cmd] load '" + name + "' REFUSED (TEST-ONLY reader of a switched-off game): the load rows were not found by their own bytes");
        WriteStatus("error load refused: no load rows on this switched-off game");
        return true;
    }
    SaveManager* sm = SaveManager::getSingleton();
    if (sm == 0 || !sm->anySavesExist())
    {
        if (++g_deferrals % 20 == 1) DebugLog(std::string("[cmd] load deferred: ") + (sm == 0 ? "SaveManager::getSingleton() is null" : "anySavesExist() is false") + " (retrying)");
        return false;
    }
    std::stringstream ss;
    ss.imbue(std::locale::classic());
    ss << "[cmd] loading save '" << name << "' after " << g_deferrals << " deferral(s) (TEST-ONLY reader of a switched-off game)";
    DebugLog(ss.str());
    sm->load(name);
    WriteStatus("ok load " + name);
    DebugLog("[cmd] SaveManager::load returned for '" + name + "'");
    g_deferrals = 0;
    return true;
}
std::string g_refPending;
}   // namespace

void CommandChannelRefusedTick()
{
    coop::SoakRefreshRunning();   /* "a world is running" for `uimenu ingame` (the in-world frame hook counts the frames) */
    if (++g_ticks % kPollInterval != 0) return;
    const std::string cmdPath = PathNextToDll(swnames::kCmdFile);
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!U8GetFileAttributesEx(cmdPath.c_str(), GetFileExInfoStandard, &fad)) return;
    const unsigned long long writeTime = ((unsigned long long)fad.ftLastWriteTime.dwHighDateTime << 32) | fad.ftLastWriteTime.dwLowDateTime;
    if (writeTime != g_lastWriteTime)
    {
        g_lastWriteTime = writeTime;
        std::ifstream f(U8W(cmdPath.c_str()).c_str());
        std::string line;
        if (f && std::getline(f, line))
        {
            const std::string raw = Trim(line);
            std::string cmd = raw;
            const std::string::size_type bar = cmd.find('|');   /* F210: the nonce before the bar is the write's identity */
            if (bar != std::string::npos) cmd = Trim(cmd.substr(bar + 1));
            if (!cmd.empty() && raw != g_lastRaw)
            {
                g_refPending = cmd;
                g_lastRaw = raw;
                g_deferrals = 0;
                DebugLog("[cmd] new command: " + CmdForLog(cmd));
            }
        }
    }
    if (g_refPending.empty()) return;
    std::istringstream is(g_refPending);
    std::string verb, rest;
    is >> verb;
    std::getline(is, rest);
    rest = Trim(rest);
    const std::string first = rest.substr(0, rest.find(' '));
    const std::string no = coopreport::RefusedReaderRefusal(verb, first);
    if (!no.empty())
    {
        DebugLog("[cmd] " + verb + " REFUSED (TEST-ONLY reader of a switched-off game): " + no);
        WriteStatus("error " + verb + " refused: " + no);
        g_refPending.clear();
        return;
    }
    bool finished = true;
    if (verb == "load") finished = RefusedLoad(rest);
    else if (verb == "uimenu") WriteStatus(coop::UiMenuCommand(rest) ? "ok uimenu" : "error uimenu");
    else WriteStatus((coop::UiDriveCommand(verb, rest) ? "ok " : "error ") + verb);
    if (finished) g_refPending.clear();
}
#endif   /* SW_DEV_BUILD - T-1457 */

} // namespace coop

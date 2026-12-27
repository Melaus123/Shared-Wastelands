// worldsync.cpp - P033 / M7. See worldsync.h for why this exists.
//
// MAIN THREAD ONLY. It walks the engine's character update list, reads game data and sends on the
// transport - none of which is safe off the pump. T080 measured every world-generation hook firing
// on the main thread, so there is no worker-thread path into this at all.

#include "worldsync.h"
#include "../common/uidkeep.h"   /* T-1508 fold: LoadGapCloses */
#include "../common/liveowner.h"   /* T-1586 folds 3-4: RestoreRoad / RestoreRetireAgain */
#include "spawn.h"
#include "../common/orphanpurge.h"   /* P97 (p97-announce): AnnounceArea - the announce sweep's area answer, a pure function */
#include "zones.h"   // M-A step 2: OtherHasSector - announce only into sectors the peer holds
#include "store.h"   // review-p5b HIGH-1: StoreRelayLinked - which clock the announce gate's freshness guard must read
#include "appearance.h"
#include "net/session.h"
#include "ai_spike.h"   // GetTarget - the viewpoint the sweep orders by
#include "soak.h"       // F333: MainLoopFrames - has gameplay started at all
#include "../common/areawatch.h"   /* T-1576 (F2445): the host's held-back line - its slot test and once-a-minute rule */
#include "identity.h"   // P034: the engine's own handle, for stale-pointer detection
#include "../common/slotwire.h"   /* stand1 fold (1d): WireLacksSlot */
#include "../common/liverelay.h"   /* M6 (T-197 piece 6): CATCHUP ASK / CATCHUP_END and the sector key */
#include "medical.h"   /* M7a: StatePush - the catch-up's STATE */
#include "../common/spawnage.h"   /* kSpawnFlagKo - a SPAWN of a knocked-out character */
#include "combat.h"    /* M7a: CombatModeResendOwned - the catch-up's COMBATMODE */
#include "replicate.h"   /* M7a2 item 9 [m7a2-ws0]: IntentResendOwned - the catch-up's INTENT */
#include "playerfaction.h"   // P3: the player faction travels as "@player:<name>" (decision 23)
#include "../common/standinpurge.h"   /* inv7a-b: IsStandInRecord - the purge's own stand-in test */
#include <map>   /* area2 fold: the sweep's per-faction stand-in answer */
#include <set>   /* T-1318 a4 fold 1: the re-made given bodies' queue */
#include "../common/uidtable.h"   /* mirror1 fold (review-mirror1 #3): SweepRefusalAction / LogRefusal, offline-tested */
#include "../common/retirewithdraw.h"   /* P8m (H-ghost): the pending-withdraw transition as a pure function, swept by the offline suite */

#include "coop_log.h"
#include "handoff.h"   /* T-1 B1: SquadDecisionPos - a squad member is decided by its squad's position */
#include "../common/carryhand.h"   /* T-1467: CarrierHold - a carrier holding a body another game runs is not withdrawn before the hand-over */
#include "../common/squadwriter.h"   /* M7a3f3 [m7a3f3-ws0]: kAnn* and HandedOverSweepAction */
#include "../common/lostcopy.h"   /* ResendOwnerVerdict, StaleRowGivesWay */
#include "../common/recordbuild.h"   /* T-1586 (F2573): TakenRemakeDecide's answers - a re-made body of a person another game runs */
#include "game/Character.h"
#include "addresses.h"   /* mig3: coop::GameWorldPtr() / OptionsPtr() - our rows for what `ou` / `options` imported */
#include "game/GameWorld.h"
#include "game/GameData.h"
#include "game/Faction.h"
#include "game/OptionsHolder.h"   // F298: the player's own viewDistance
#include <ogre/OgreVector3.h>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <cstdio>   /* stale1: sprintf of two addresses */

#include <string>
#include <sstream>
#include <locale>
#include <cmath>

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlAnnOwnSpotLines;   /* [ADOPT] announce own spot */
static swlogbudget::Gate s_rlAnnUnshownLines;   /* [WORLD] shown to slot */
static swlogbudget::Gate s_rlCatchupOriginLines;   /* [ADOPT] catch-up own spot */
static swlogbudget::Gate s_rlGivenRemakeLogged;   /* [ADOPT] sweep */
static swlogbudget::Gate s_rlUnloadSentWhy;   /* [LIFE] - */

namespace coop { bool DestroyLocalObject(void* obj); }   /* T-1318 a4 fold 1: worldgen.cpp (worldgen.h) - the mod's own destroy of one object */
namespace coop { bool UidKeepNotYet(const void* c); }   /* T-1552 T3294: spawn.cpp - AdoptExisting left the body unadopted with no wait row (its destroy accepted, or its squad does not read) */
namespace coop { bool UidKeepWaitedOn(const void* c); }   /* T-1429 s17: spawn.cpp - AdoptExisting left the body waiting for an event before it gets a uid */
namespace coop { int RestoredRowAsCopy(unsigned int uid); int RestoredRowGiveUp(unsigned int uid); }   /* T-1586 fold 1: spawn.cpp - a restored released row made the runner's copy by the twin road */
namespace coop { bool UidKeepAdoptedListed(unsigned int uid); }   /* T-1586: spawn.cpp - AdoptExisting's last registration took this uid from a squad's record */
namespace coop { bool UidKeepSweepSkip(const void* c, bool ownFaction, bool count); }   /* T-1429 s17: spawn.cpp - a waiting body no event has made due: not a candidate */
namespace coop { int UidKeepListedFreeHere(::Character* c); }   /* T-1552 fold: spawn.cpp - the squad's record lists a uid for c that names no other body here */
namespace coop { void TraderSpawnNoteAdopted(unsigned int uid, ::Character* c); }   /* T-1416 TEST-ONLY: items.cpp - the traderspawn squad form names a member when this sweep gives it its uid */
namespace coop {

namespace {

const int kModeOff  = 0;
const int kModeOn   = 1;
const int kModeOnce = 2;

// Adoptions attempted per tick. The pump runs ~900x/s, so even 2 per tick clears a 130-character
// world in well under a second of wall time (F041 measured ~900/s at the TITLE screen; F071
// measured ~118/s IN GAME, which is the rate that matters here) - the throttle spreads the ~160 KB of
// appearance payload and the peer's creation work across frames, NOT to be slow. It is small
// deliberately: the cost of it being too low is a slightly longer fill, and the cost of it being
// too high is a burst whose effect on the engine is UNKNOWN.
// 2026-09-02 (T127): measured 110 adoptions in 28 s at 2/30 - a visible minute of missing people for the user,
// and the burst risk is answered (120-154 characters adopted per run, T121-T127, no incident). 6 per sweep, every 6 ticks.
const int kAdoptPerTick = 6;

// Run the sweep on 1 tick in 30. See the note in WorldSyncTick: the walk is O(characters) and the
// engine cannot change its population faster than its own 2-second top-up, so a per-frame walk is
// pure cost - most of it spent after the sweep is already complete.
const long long kSweepEveryTicks = 6;

// ADOPTION RADIUS. T084 measured drift against distance-at-adoption over all 147 characters and the
// split is not subtle:
//
//   adopted  <500 units away :  n= 18   88.9% within 2.0 units   median drift    1.1
//   adopted 500-3000 away    :  n= 27   40.7%                    median drift   29.1
//   adopted >=3000 away      :  n=102   21.6%                    median drift 2956.3
//
// **Characters adopted near the player replicate almost perfectly. Characters adopted far away
// almost never do** - and 102 of 147 were in that far bucket, which is simultaneously why position
// parity sat at 33% and why the uid table filled and stopped adoption at 147.
//
// So both of T084's remaining failures have ONE cause: the sweep adopts the whole map rather than
// the player's surroundings. Bounding it does not give up parity we had - a character drifting
// 2,956 units is not replicated in any useful sense - it stops spending the budget where it does
// not work.
//
// MECHANISM: NOT ESTABLISHED. The plausible reading is that the peer has not streamed those distant
// regions, so the character exists but is not simulated and cannot walk toward the streamed target
// (the drive is a walk command, not a teleport). That is a hypothesis and is written down as one.
//
// Settable, because the right radius is a measurement rather than a guess and the next run should
// be able to move it without a rebuild. 0 = unbounded (the T084 behaviour).
float g_adoptRadius = 0.0f;   /* decision 36 (2026-09-03): unlimited by default on every role - the awake list and the held areas bound it (F519) */

// WHERE the radius came from. Four genuinely different provenances, and conflating them is how a
// guess gets read later as a measurement (F299's `radiusFromView=` was a bool covering three of
// these). Printed by name in the report.
const int kRadiusFallback = 0;   // the compiled-in default - 0 (unlimited) since decision 36
const int kRadiusClient   = 1;   // the CLIENT's viewDistance, from HELLO. The correct source (F302)
const int kRadiusExplicit = 2;   // a `worldradius` command. Wins over everything; never overwritten
int g_radiusSource = kRadiusFallback;
const float kFallbackRadius = 0.0f;   /* decision 36 (2026-09-03): unlimited by default on every role - the awake list and the held areas bound it (F519) */
bool g_saidWaiting = false;   // F311: per SESSION, not per process - reset by ForgetDerivedRadius
long long g_radiusDeriveIgnored = 0;   /* decision 36: how many times the retired derive was called and did nothing */

const char* RadiusSourceName(int s)
{
    return s == kRadiusClient   ? "client-VIEW_DISTANCE"
         : s == kRadiusExplicit ? "explicit-command"
                                : "DEFAULT-unlimited";
}
long long g_skippedTooFar = 0;
long long g_tick = 0;

// E28 / decision 39 (approved 2026-09-04) - ON BY DEFAULT. This pass is what claims the engine's own awake world
// characters for announcement, and since decision 31(c) an unannounced character's world events are not published
// at all - so shipping it off meant a real session announced nothing and wrote nothing to the notebook
// (review-p5q HIGH-1). Nothing here can run early: the sweep refuses outright until the session link is up (see
// `if (!net::LinkIsUp()) return;` below), which is the same guard that made the off default look safe. The
// `worldsync` lever still overrides in both directions.
int  g_mode = kModeOn;
int  g_budget    = 0;      // remaining adoptions in `once` mode
long long g_adopted     = 0;
long long g_skippedOurs = 0;   // NOTE: the walk skips already-ours characters before AdoptExisting
                               // is reached, so this can only rise if that ordering changes. Kept
                               // because a counter that is structurally zero is worth saying so at.
long long g_unreadable  = 0;
long long g_noTemplate  = 0;
long long g_noFaction   = 0;
long long g_sendFailed  = 0;
long long g_registerFailed = 0;   // registrations refused - counted and skipped; never stops the sweep (mirror1 fold, review-mirror1 #3)
bool g_sweepComplete = false;
static long long g_sweepOwnAdopted = 0;        /* this game's own player-faction characters the sweep adopted (REPORT) */
static long long g_sweepWorldAdopted = 0;      /* every other character the sweep adopted (REPORT) */
static long long g_sweepOwnThisLoad = 0;       /* the same two, this world load only: the once-per-load line's counts */
static bool g_loadGapClosed = false;   /* T-1508 fold: the load gap - open until the first world of the process is up (WorldsyncLoadGapClosed, below at the teardown) */
static long long g_loadGapCloses = 0;
static long long g_sweepWorldThisLoad = 0;
static bool g_sweepLoadLogged = false;         /* that line was written for this world load */
bool g_refusedClient = false;   // host-only guard, reported once

// P034 - IS THE STALE-POINTER PROBLEM REAL? A PROBE, NOT A FIX.
//
// F278 records the hazard: nothing is ever removed from the uid mirror, and `AdoptExisting` now
// registers characters the ENGINE owns, whose destruction this mod neither controls nor observes -
// on an engine that streams the world by region. If an address is freed and recycled,
// FindSpawnedUid returns a DEAD character's uid: the peer's copy would follow whoever inherited the
// address, hits would be attributed to a retired uid, and a genuinely new character would be
// permanently invisible to the sweep.
//
// The fix for that is real work - dead-flagging slots without breaking the write-once property the
// lock-free index depends on. **So measure first.** Building the fix before knowing whether the
// condition ever occurs would be attempt 2 on an untested theory, which this project has paid for.
//
// The test uses the engine's OWN mechanism rather than a heuristic: every adopted character's
// `hand` is captured at adoption, and the engine's registry resolves a handle through a SERIAL
// check that returns null for a recycled index (identity.cpp). So `ResolveObjId(id) != obj` is the
// engine telling us the pointer no longer means what it did.
const int kMaxAdopted = 4096;   // T-354: kMaxMirror is 4096 (mirror1 (crash T487) made it 2048)
struct Adopted { unsigned int uid; const void* obj; ObjId id; bool retired; bool permanent; bool authored; };   // authored (F494/F495): recorded; read since T-1586 re-check F2 by LivenessAuthoredBody (a body given up at a two-body yield keeps the twin mark); THIS game adopted it from its own world (F494: the table is liveness for both adopted and received characters)
Adopted g_adoptedRows[kMaxAdopted] = {0};
// M-A step 2 (decision 1: a non-owner holds puppets only for sectors it has loaded; T130 found ~74 copies pushed
// into sectors the client had not loaded). Per adopted uid: 1 = announced, 0 = withheld/unloaded.
// M7a: "announced" is ANNOUNCED TO THE NOTEBOOK while its road is up (the SPAWN went route AREA; which games heard it is the
// notebook's delivery set, and a game that newly has the area is re-sent the character by the catch-up - cooplive::AnnounceDecide),
// and to the session peer only while the notebook road is down.
std::map<unsigned int, int> g_announced;
std::set<unsigned int> g_placeOwed;   // rows a catch-up / resend refused for their spot: the announce pass re-sends each once its spot reads
long long g_placeOwedSent = 0;
long long g_withheld = 0, g_unloadsSent = 0, g_reannouncedOnReload = 0, g_announceTicks = 0, g_announceMapRuns = 0, g_announceStale = 0, g_announceSkippedHandover = 0, g_streamGateWithheld = 0;
/* announceHeldForHandover = announce passes that held a uid's withdrawal for its hand-over (cooplive::kAnnHoldForHandover, per
   uid per pass); g_annHeld = the uids held now (each logged once when held and once when the hold ends, the first 60 lines) */
long long g_announceHeldForHandover = 0, g_annHeldLogged = 0;
std::map<unsigned int, int> g_annHeld;
long long g_withdrawnOwnUnload = 0;   /* E9: UNLOADs sent because WE no longer have the sector loaded - the half of decision 35 that the peer-held test cannot see. A subset of g_unloadsSent, never an addition to it. */
bool PeerHoldsSectorOf(const Ogre::Vector3& pos) { return OtherHasSector(SectorOf(pos.x, pos.z)); }
int  g_adoptedCount = 0;
long long g_livenessRowsReused = 0, g_livenessFull = 0;   /* mirror1: a settled row reused / a character left unchecked */
unsigned int g_validateCursor = 0;   // unsigned: a signed overflow would index negatively
long long g_stalePointers = 0;   // resolved to a DIFFERENT object - recycling actually happened
long long g_unresolvable  = 0;   // every failed resolve, whether or not it led to a retirement
long long g_validated     = 0;
long long g_noHandle      = 0;   // could not capture a handle at adoption - not testable
long long g_retired       = 0;   // pointer withdrawn from use after a failed resolve
long long g_restored      = 0;   // came back - the failure was transient (region streaming)
/* T-1586 (F2551): restored rows of a uid this game released while the row was put away (RestoredReleasedRow) - made the runner's copy,
   refused by the copy's adoption (put away again, tried again), or taken back with no other game running it */
long long g_restoredAs[4] = { 0, 0, 0, 0 };   /* copy, refused, taken, gaveUp (a uid's kRestoreRefusalMax-th refusal: no longer tried) */
/* stale1 (T276 log read, cloud/ANSWERS.md "crime3 - T276 log read"): a copy UNLOADed on a teleport and re-SPAWNed under the
   SAME uid got a new row, but the OLD row (old address) stayed. When the engine reused the old address, that row's stale
   test DECLINED the mark and retired the uid (F337) - killing the NEW live copy: the other player's character froze for
   the rest of the session (A 151 / B 148 "MOVE for unknown uid ... WE ONCE HELD IT"). */
long long g_rowsSuperseded = 0;    // older rows of a uid set aside when the uid was registered again with a new object
long long g_staleUidSpared = 0;    // a stale row whose uid now names a DIFFERENT live object: that uid is not retired

// RE-ANNOUNCE ON LINK-UP. SendSpawn has exactly two callers - creation and adoption - and neither
// fires when a link comes up, so a peer that joins AFTER adoption never hears about any of it. The
// host then streams MOVE and STATE for ~130 uids the peer refuses, because its own ownership map
// has no entry for them. An adversarial review found this as the unfixed quarter of F279: that
// change turned "silently dead" into "loudly useless", which is better and still not working.
//
// Safe to repeat: ApplyRemoteSpawn is idempotent (CreateAt ignores a uid it already holds), so
// re-announcing to a peer that already has the character costs a packet and changes nothing.
bool      g_linkWasUp   = false;
int       g_reannounceAt = -1;   // cursor into g_adoptedRows; -1 = nothing to do
long long g_reannounced  = 0;
long long g_reannounceSkippedNotMine = 0;   /* announce1: link-up rows skipped - a copy of the peer's character, or superseded */

// A SECOND, INDEPENDENT WITNESS FOR "IS IT GONE".
//
// P034 asks the engine's handle registry. A review raised two ways that answer can be a FALSE
// POSITIVE - a handle whose type is not CHARACTER (now refused at capture), and, if the registry
// lookup keys on the container fields, **every routine squad change would read as destruction**.
// I tried to settle the second by decompiling `hand::getCharacter` (0x7974F0) and the registry
// lookup behind it (0x4FDF90): the lookup passes the whole hand through a VIRTUAL call, so the
// field usage is behind a vtable dispatch and **cannot be resolved statically.** NOT ESTABLISHED.
//
// So ask something that does not depend on handles at all: **is the pointer still in the engine's
// own character update list?** That is a pointer COMPARE against a list the engine maintains - it
// never dereferences our stored pointer, so it is safe even if the object is freed.
//
//   still in the list  -> the character is ALIVE and the handle failure is a false positive
//   not in the list    -> the engine is not updating it; treating it as gone is justified
//
// This is what turns "the handle says gone" into "the handle says gone AND the world agrees", and
// it makes the false-positive rate a MEASURED number (`falseGone`) instead of an open worry.
long long g_falseGone = 0;   // handle failed, but the object is still in the update list

// Local copies, matching what spawn.cpp/combat.cpp/identity.cpp each keep. Every engine pointer is
// validated before use (F051), and PlausibleObject additionally requires a vtable inside the game
// image - POLYMORPHIC TYPES ONLY, which Character, GameData and Faction all are.
bool PlausiblePtr(const void* p)
{
    uintptr_t v = (uintptr_t)p;
    if (v < 0x10000 || v >= 0x00007FFFFFFFFFFFull) return false;
    if (v & 0x7) return false;
    __try { volatile uintptr_t probe = *(uintptr_t*)v; (void)probe; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return true;
}

bool PlausibleObject(const void* p)
{
    if (!PlausiblePtr(p)) return false;
    uintptr_t vtable = 0;
    __try { vtable = *(uintptr_t*)p; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    uintptr_t base = (uintptr_t)::GetModuleHandleA(0);
    return vtable > base && vtable < base + 0x4000000;
}

std::string S(long long v)
{
    std::stringstream ss; ss.imbue(std::locale::classic()); ss << v; return ss.str();
}

std::string F1(float v)
{
    std::stringstream ss; ss.imbue(std::locale::classic());
    ss.setf(std::ios::fixed); ss.precision(1); ss << v; return ss.str();
}

// F298, and the framing is the USER'S rather than mine: "npc's so far away that they dont render to
// a normal player probably dont need to be streamed to the client until they're within render
// distance."
//
// F294 reached a distance bound empirically - characters adopted beyond 3,000 units drift by a
// median of 2,956 - and then I picked 2,000 as a round number. **The engine already knows the right
// number, and it is a PLAYER SETTING**: `GameOptions::viewDistance`, reached through the game's
// options global (row OptionsHolderGlobal). A character this machine cannot render does not need to be in position on it.
//
// **F302 - AND IT IS THE CLIENT'S SETTING, NOT THIS MACHINE'S.** F299 read `options` locally and
// flagged that the HOST does all the adopting and was therefore reading the wrong machine. The user
// settled it, and the reasoning is the correct one:
//
// > *"it should be based on client view distance, so that the client can see based on their own
// > setting, the host should already see everything based on their view distance as the authority."*
//
// The host is the authority - it simulates its whole world regardless of any radius. The only
// question a radius answers is **what does the CLIENT need sent to it.** Both error directions are
// real: a client set to see FURTHER gets empty space where the host declined to replicate; a client
// set to see LESS pays bandwidth and a uid slot for characters it will never draw.
//
// So the client sends its viewDistance in HELLO (protocol 15) and the host adopts against that.
// Only the client sends HELLO, so the value is unambiguous - there is no "which side is this from?"
// to get wrong.
//
// The source is NAMED in the log and in the report (`radiusSource=`), never implied. A fallback that
// reads as a derived value is the label defect this project has now paid for four times, and here
// there are four genuinely different provenances.
//
// Since decision 36 the default is 0 (unlimited) on every role; an explicit `worldradius` lever
// still overrides it.
//
// Split out because `__try` cannot live in a function that requires object unwinding, and the
// caller builds std::strings for its log lines. Known pattern in this project.
bool ReadViewDistance(float* out)
{
    if (!PlausiblePtr(coop::OptionsPtr())) return false;
    __try { *out = coop::OptionsPtr()->viewDistance; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return true;
}

// RETIRED by decision 36, completed in P5f. The host used to narrow its adoption distance to the
// CLIENT's viewDistance (F302's derive). Decision 36 made the distance UNLIMITED on every role -
// the set of characters a game can announce is already bounded by the engine's awake list and by
// the areas it holds (decision 33) - so a distance derived from the client's render setting can now
// only make the host announce LESS than the rule says, which is F519's failure wearing a new hat.
//
// The function and its caller are KEPT so the wire message is still consumed and still reportable:
// the client's value continues to arrive at handshake, is still readable at net::PeerViewDistance(),
// and is still printed as `clientViewDistance=` in the [ADOPT] report. Nothing acts on it. An explicit
// `worldradius` command remains the one thing that sets a radius. `kRadiusClient` stays in the enum
// so an old log naming that source still reads correctly.
void DeriveRadiusFromViewDistance()
{
    ++g_radiusDeriveIgnored;
    if (g_saidWaiting) return;   // once per session (ForgetDerivedRadius resets it)
    g_saidWaiting = true;
    SW_DEVLOG("[ADOPT] client VIEW_DISTANCE ignored - the adoption distance is unlimited on every role");
}

} // namespace

// Defined below; declared here because WorldSyncTick calls it and P034 reads better next to the
// rows it validates than hoisted above them.
void ValidateAdopted(int howMany);

// F302. THIS machine's own render distance, for the handshake to send to the other side.
// Deliberately lives here rather than in session.cpp: the `options` include and the guarded read
// already exist here, and one implementation means the two ends of the field cannot drift apart.
// Returns false when it cannot be read - the caller sends 0, which means "I cannot tell you", and
// nobody substitutes a plausible number for it.
bool LocalViewDistance(float* out)
{
    if (out == 0) return false;
    *out = 0.0f;
    return ReadViewDistance(out);
}

void* WorldPtr() { return PlausiblePtr(coop::GameWorldPtr()) ? (void*)coop::GameWorldPtr() : 0; }

// P039 / F331. See worldsync.h for why this exists and what was read to justify it.
//
// Both calls are one-instruction getters, so there is no engine state to disturb and nothing to
// deadlock on.
//
// F333 - THE GUARD THAT MATTERS HERE IS **NOT** THE POINTER CHECK. The first version returned false
// when `PlausiblePtr(ou)` failed and promised the caller an `UNREADABLE` reading at the title
// screen. That branch is **dead code**: F034 established that the GameWorld is a static inside the
// exe image, so `ou` is non-null and valid from preload onward - `setGameSpeed` even reaches these
// same two fields through absolute addresses. A pointer check cannot tell the title screen from a
// loaded game, and the probe would have printed a confident `paused=0 speedMul=0.00` for a world
// that had not started.
//
// `GameplayRunning()` is the real test - "did the in-game frame counter advance this tick", which
// is the only form that also closes again after a quit to menu (F337; a cumulative `> 0` test does
// not). The plausibility check is kept because it costs nothing and is the file's convention, not
// because it is expected to fire.
bool PauseSnapshot(bool* paused, float* speedMul)
{
    if (paused == 0 || speedMul == 0) return false;
    *paused   = false;
    *speedMul = 0.0f;
    // F337 - "running now", not "has ever run". `MainLoopFrames() > 0` is cumulative and would keep
    // answering after a quit to menu, reporting the pause state of a world nobody is in.
    if (!GameplayRunning()) return false;      // no gameplay - say so, do not answer
    if (!PlausiblePtr(coop::GameWorldPtr())) return false;
    if (!coop::GameWorldPtr()->frameSpeedScaleBound()) return false;   // T-573: an unbound speed row is no reading, not a speed of 0
    *paused   = coop::GameWorldPtr()->isPaused();
    *speedMul = coop::GameWorldPtr()->frameSpeedScale();
    return true;
}

void ForgetDerivedRadius()
{
    g_saidWaiting = false;   // the next session gets to say its own piece
    if (g_radiusSource != kRadiusClient) return;   // explicit command and fallback both stand
    SW_DEVLOG("[ADOPT] adopt radius " + F1(g_adoptRadius) + " was derived from a peer's VIEW_DISTANCE"
             " and that peer is gone - reverting to DEFAULT-unlimited " + F1(kFallbackRadius)
             + ". A radius belonging to a peer that has left is a fact about nobody, and it would"
             " otherwise read as current at every instrument.");
    g_adoptRadius  = kFallbackRadius;
    g_radiusSource = kRadiusFallback;
}

void SetWorldRadius(float r)
{
    g_adoptRadius = r;
    g_radiusSource = kRadiusExplicit;   // an explicit command wins; the derive must not overwrite it
    SW_DEVLOG("[ADOPT] adopt radius = " + F1(r)
             + (r <= 0.0f ? " (UNBOUNDED - adopts the whole map, which a test run measured as 21.6%"
                            " position parity beyond 3000 units and a filled uid table)"
                          : " units. Characters beyond this are NOT adopted and are counted in"
                            " skippedTooFar."));
}

void SetWorldSync(int mode, int budget)
{
    g_mode   = mode;
    g_budget = budget;
    if (mode != kModeOff) g_sweepComplete = false;

    if (mode == kModeOff)
        SW_DEVLOG("[ADOPT] worldsync OFF. NOTE: characters already adopted STAY adopted and keep"
                 " streaming - this stops further adoption, it does not undo any.");
    else if (mode == kModeOnce)
        SW_DEVLOG("[ADOPT] worldsync ONCE budget=" + S(budget)
                 + " - at most this many more characters will be adopted, then it stops itself.");
    else
        SW_DEVLOG("[ADOPT] worldsync ON - adopting up to " + S(kAdoptPerTick)
                 + " per tick until the world is covered.");
}

// H030: MOVE/STATE/INTENT are streamed only for uids announced to the peer (M-A step 2 withholds the SPAWN; T131's
// client logged 'MOVE refused ... owner unknown' for every withheld uid). Rows adopted before the gate count as announced.
// decision 33 (F513): may THIS game announce a world character standing at (x, z)? Yes when no other player holds the area.
// P8e (audit C5, F669): NO FRESH MAP IS NO LONGER A ROLE QUESTION. It used to be `return isHost` - the
// world's default, as in towngen - so a client whose map aged out stopped announcing world characters
// where a host kept going. Now nobody announces while there is no map - and P97 (owner 334 a / 337 a) retired
// the bounded wait after which slot 0 used to: the sweep re-walks every un-adopted character each pass, so the
// holder adopts and announces once the map is fresh again. One answer for every game.
long long g_worldAdoptable = 0, g_skippedOtherHeld = 0, g_skippedNoMap = 0;
long long g_skippedNobodyYet = 0;   /* T-1268: characters skipped because the fresh map names nobody the area's holder yet (once per tick per character) */
/* P8e (build/read-host-audit.md C5/C6, F669): the number that replaces the role (its sibling,
   the bounded no-map wait's counter, is RETIRED by P97).  `reannounceDrained` is rows the re-announce queue actually walked, which nothing counted while the
   drain was host-only and a client's zero could not be told from a queue that was empty. */
long long g_reannounceDrained = 0;
// PROBE-START: P021 - T209: the client reached the area rule 12 times all run; count every drop in the main loop
long long g_p21Seen = 0, g_p21Spawned = 0, g_p21Guard = 0, g_p21Rule = 0, g_p21Radius = 0, g_p21Ticks = 0; int g_p21Logged = 0;
long long g_sweepWakeDupSkipped = 0; int g_sweepWakeDupLogged = 0;   /* people of a refused duplicate wake the sweep did not adopt */
long long g_sweepContextSkipped = 0; int g_sweepContextLogged = 0;   /* rebuilt people of a context platoon the sweep did not adopt */
long long g_sweepContextTakeBack = 0;   /* T-1229: rebuilt people of a context platoon whose last sleep here held only this game's people - sent on to the adoption rules */
std::map<const void*, int> g_sweepContextTakeBackLogged;   /* T-1229: the platoons already logged (one line each; the first 32) */
long long g_sweepHandedOverSkipped = 0, g_sweepHandedOverAdopted = 0; int g_sweepHandedOverLogged = 0;   /* M7a3f3 T-425 [m7a3f3-ws2]; adopted: nothing raises it since T-1318 (kept on the REPORT, 0) */
long long g_contextTakeBackRefused = 0; int g_contextTakeBackRefusedLogged = 0;   /* T-1318: context take-backs refused - the squad index has people of the squad given */
long long g_sweepWriterKept = 0, g_sweepWriterBusy = 0;   /* T-1552: people (each once a world) in an area another game holds adopted because this game is their squad's registered writer; people of such a squad refused as before because their listed uid is not free here (fold, review MED) */
std::set<std::string> g_sweepWriterKeptLogged;   /* T-1552: squads logged, this world */
std::set<const void*> g_sweepWriterKeptSeen, g_sweepWriterBusySeen;   /* T-1552 fold: the people counted, this world */
long long g_sweepOpenSkipped = 0; int g_sweepOpenLogged = 0;   /* T-1318 fold 2: rebuilt people of a squad whose hand-over is open here (offer sent, no answer yet), left for the answer */
long long g_sweepWholeNotGiven = 0, g_sweepWholeNotGivenLogged = 0;   /* T-1318 attempt 4 (design A, site 9): rebuilt people of a squad the index calls wholly given whose own hand is not given - decided by the sweep's rules (numbered) */
/* T-1318 a4 fold 1 (review MEDIUM-2): re-made bodies of a squad woken here with given people whose own hand is GIVEN (another game runs the
   person) - queued by the sweep's pass 0, removed at the next sweep by the mod's own destroy (DestroyLocalObject); counted givenRemake[..] */
std::set<const void*> g_givenRemakeQ;
long long g_givenRemakeQueued = 0, g_givenRemakeRemoved = 0, g_givenRemakeGone = 0, g_givenRemakeNumbered = 0, g_givenRemakeFailed = 0, g_givenRemakeLogged = 0;
/* T-1318 a4 fold 2 (re-check MEDIUM-A): queued bodies dropped (never destroyed) because their identity no longer held at the drain - a
   player's character (or its faction unread), no squad key, its own hand no longer surely given, its squad no longer woken with given
   people - and the queue emptied at the world teardown (an address of the freed world is never destroyed in the next one) */
long long g_givenRemakePlayer = 0, g_givenRemakeNoKey = 0, g_givenRemakeNotGiven = 0, g_givenRemakeNotWoke = 0, g_givenRemakeTeardown = 0;
/* T-1586 (F2573): re-made bodies of a person another game runs (spawn.cpp TakenRemakeCheck's kWakeSecondBody: this game's engine re-woke a
   squad sleeping here and re-made a person a TAKEN or a SPAWN released here, beside the runner's copy) - queued with the listed uid by the
   sweep's pass 0, never adopted, minted a new uid or noted for the orphan clean-up in any pass; removed at the next sweep by the mod's own
   destroy (DestroyLocalObject) when TakenRemakeCheck still answers the same for the same uid. takenRemake[queued,removed,gone,failed,dropped,
   playerKept,reusedUid,teardown]: gone - no longer listed by the engine at the drain; dropped - the answer changed; playerKept / reusedUid -
   bodies TakenRemakeCheck kept (a player's character / not the copy's person), each counted once a world and left to the sweep's rules;
   copyDoomed - kept because the copy's destroy is accepted (its removal under way); after a removal the uid stays on the squad's list
   (store.cpp StoreUidRemadeKeep) */
std::map<const void*, unsigned int> g_takenRemakeQ;
long long g_takenRemakeQueued = 0, g_takenRemakeRemoved = 0, g_takenRemakeGone = 0, g_takenRemakeFailed = 0, g_takenRemakeDropped = 0;
long long g_takenRemakePlayerKept = 0, g_takenRemakeReused = 0, g_takenRemakeTeardown = 0, g_takenRemakeLogged = 0, g_takenRemakeCopyDoomed = 0;   /* copyDoomed (fold 1): kept - the copy's destroy accepted */
std::set<const void*> g_takenRemakeKeptSeen;   /* the kept bodies counted, this world */
long long g_takenRemakeElseRemoved = 0;   /* T-1586 (T3452): of the removed, bodies listed by another squad's record (spawn.cpp UkElseDecide - the engine put the person in a new squad beside his live body) */
long long g_sweepGivenPersonSkipped = 0, g_sweepGivenHandUnread = 0;   /* T-1318 fold 1: rebuilt people skipped because THEY are given (a squad given in part); people of such a squad whose hand did not read */
long long g_sweepStandInSkipped = 0;   /* inv7a-b: stand-in copies (faction RECORD coop-p<n> / coop-peer) the sweep met and did not adopt (pass 0 only) */
/* T-1318 a4 fold 1 (review MEDIUM-2): the queued re-made given bodies, each removed only while the engine still lists it this tick, has no
   uid (the sweep numbered nobody of it since) and engine writes are open. MAIN THREAD, before the sweep reads its list. */
static ::Faction* SweepFactionPod(::Character* c);   /* below: the faction read under its own frame */
static void GivenRemakeDrain()
{
    if (g_givenRemakeQ.empty() || EngineWritesBlocked() || !PlausiblePtr(coop::GameWorldPtr())) return;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) { g_givenRemakeQ.clear(); return; }
    std::vector< ::Character*> live;   /* collected first: the destroy may change the list */
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
        if (*it != 0 && g_givenRemakeQ.count((const void*)*it) != 0) live.push_back(*it);
    g_givenRemakeGone += (long long)(g_givenRemakeQ.size() - live.size());
    g_givenRemakeQ.clear();
    for (size_t i = 0; i < live.size(); ++i)
    {
        /* T-1318 a4 fold 2 (re-check MEDIUM-A): the body's identity read again before the destroy (an address reused since it was queued is
           another body): still listed (above), no uid, not a player's character, its squad's key read, its own hand given (HandoffPersonGiven
           1), its squad woken here with given people - coopsquad::GivenRemakeDrainStep; any failing check drops it from the queue, counted */
        const unsigned int ruid = FindSpawnedUid(live[i]);
        ::Faction* rf = ruid == 0 ? SweepFactionPod(live[i]) : 0;
        const int rplayer = ruid != 0 ? 0 : (rf == 0 ? -1 : (IsPlayerFaction(rf) ? 1 : 0));
        void* kf = 0; std::string kid;
        const int rkey = (ruid == 0 && rplayer == 0 && SquadKeyOf(live[i], &kf, &kid)) ? 1 : 0;
        const int rgiven = rkey != 0 ? HandoffPersonGiven(kf, kid, (const void*)live[i]) : 0;
        const int rwoke = rkey != 0 ? HandoffWokeWithGiven(kf, kid) : 0;
        const int step = coopsquad::GivenRemakeDrainStep(1, ruid, rplayer, rkey, rgiven, rwoke);
        if (step == coopsquad::kGrNumbered) { ++g_givenRemakeNumbered; continue; }
        if (step == coopsquad::kGrPlayer) { ++g_givenRemakePlayer; continue; }
        if (step == coopsquad::kGrNoKey) { ++g_givenRemakeNoKey; continue; }
        if (step == coopsquad::kGrNotGiven) { ++g_givenRemakeNotGiven; continue; }
        if (step != coopsquad::kGrDestroy) { ++g_givenRemakeNotWoke; continue; }
        const bool ok = DestroyLocalObject((void*)live[i]);
        if (ok) ++g_givenRemakeRemoved; else ++g_givenRemakeFailed;
        if (const int sw_qd = QuietLogDecide(&s_rlGivenRemakeLogged, "[ADOPT] sweep", 0, 0))
        {
            ++g_givenRemakeLogged;
            RateLogOut(sw_qd, std::string("[ADOPT] sweep: a re-made body of a squad woken here with given people, whose own hand is GIVEN (another game runs the person), ") + (ok ? "REMOVED" : "NOT removed (no world / hook)")
                     + " - no person shown on two games (givenRemake removed=" + S(g_givenRemakeRemoved) + " failed=" + S(g_givenRemakeFailed) + ")");
        }
    }
}
/* T-1586 (F2573): the queued re-made bodies of a person another game runs, each removed only while the engine still lists it this tick,
   TakenRemakeCheck still answers kWakeSecondBody for the uid it was queued with (no uid here, the runner's copy live here, the same person)
   and engine writes are open; one line per body, the first 64. MAIN THREAD, before the sweep reads its list. */
static void TakenRemakeDrain()
{
    if (g_takenRemakeQ.empty() || EngineWritesBlocked() || !PlausiblePtr(coop::GameWorldPtr())) return;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) { g_takenRemakeQ.clear(); return; }
    std::vector<std::pair< ::Character*, unsigned int> > live;   /* collected first: the destroy may change the list */
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        if (*it == 0) continue;
        const std::map<const void*, unsigned int>::const_iterator q = g_takenRemakeQ.find((const void*)*it);
        if (q != g_takenRemakeQ.end()) live.push_back(std::make_pair(*it, q->second));
    }
    g_takenRemakeGone += (long long)(g_takenRemakeQ.size() - live.size());
    g_takenRemakeQ.clear();
    for (size_t i = 0; i < live.size(); ++i)
    {
        unsigned int u = 0; void* platoon = 0; std::string wid, name;
        const int how = TakenRemakeCheck(live[i].first, &u, &platoon, &wid, &name);
        if (how != recbuild::kWakeSecondBody || u != live[i].second) { ++g_takenRemakeDropped; continue; }
        if (!TakenRemakeListedIn().empty()) StoreModRemovalElseNext(u);   /* attempt 2: the squad it empties is not kept for him (his uid's record is another squad's) */
        const bool ok = DestroyLocalObject((void*)live[i].first);
        StoreModRemovalElseNext(0);   /* taken by the removal's mark, or dropped when the destroy did not run */
        if (ok) ++g_takenRemakeRemoved; else ++g_takenRemakeFailed;
        if (!TakenRemakeListedIn().empty())
        {   /* T-1586 (T3452): the body's own squad's record lists nothing for it; another squad's record lists the uid - that record keeps
               its entry by its own rules, nothing is kept on the list of the new squad the body stood in */
            if (ok) ++g_takenRemakeElseRemoved;
            if (g_takenRemakeLogged < 64)
            {
                ++g_takenRemakeLogged;
                DebugLog("[SWEEP] second copy of uid=" + S((long long)u) + " (" + name + ", squad " + (wid.empty() ? std::string("?") : wid) + ", listed by squad " + TakenRemakeListedIn() + "'s record) " + (ok ? "REMOVED" : "NOT removed (no world / destroy hook)")
                         + " - this game's engine put the person in a new squad beside his live body here; never adopted or given a new uid (takenRemake removed=" + S(g_takenRemakeRemoved) + " failed=" + S(g_takenRemakeFailed)
                         + " elseRemoved=" + S(g_takenRemakeElseRemoved) + "; the first 64 logged)");
            }
            continue;
        }
        std::string lwid;
        const int listedNow = ok ? StoreUidRemadeKeep(platoon, u, &lwid) : -1;   /* fold 3: he stays on his squad's list */
        if (g_takenRemakeLogged < 64)
        {
            ++g_takenRemakeLogged;
            DebugLog("[SWEEP] second body of uid=" + S((long long)u) + " (" + name + ", squad " + (wid.empty() ? std::string("?") : wid) + ") " + (ok ? "REMOVED" : "NOT removed (no world / destroy hook)")
                     + " - this game's engine re-made a person another game runs (his uid released here by a TAKEN or a SPAWN) beside the runner's copy; never adopted or given a new uid (takenRemake removed="
                     + S(g_takenRemakeRemoved) + " failed=" + S(g_takenRemakeFailed) + "; the first 64 logged)");
            if (ok) DebugLog("[SWEEP] after the removal of uid=" + S((long long)u) + "'s second body: squad " + (lwid.empty() ? std::string("?") : lwid) + " lists " + S((long long)listedNow)
                             + " uids here (-1 unread); uid=" + S((long long)u) + " stays on its list though his copy is here");
        }
    }
}
static ::Faction* SweepFactionPod(::Character* c)   /* area2 fold: the faction read under its own frame (the purge's PurgeFactionPod form) */
{
    __try { return c->getOwnerFactionDirect(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* T-910: probe P022 (resolved) removed */
// PROBE-END: P021
/* P8e: and the `isHost` term is GONE - see the comment above and audit row C5.
   P8a: THE AREA RULE, ONCE, WITH ITS ANSWER NAMED.  The sweep needs a yes/no and the roster needs to know
   WHICH no, and two copies of one rule is the hand this project removes on sight (lesson 11).
   P97 (owner 334 a / 337 a): THREE answers now - the fourth, the no-map fallback that let slot 0 adopt after
   20 s, is RETIRED.  The answer is coopor::AnnounceArea (src/common/orphanpurge.h), a pure function of the
   area map's answer swept by the offline suite; with no fresh map it is "skip" on every game. */
enum { kAreaAdoptable = coopor::kAnnounceAdoptable, kAreaOtherHeld = coopor::kAnnounceOtherHeld, kAreaNoMap = coopor::kAnnounceNoMap, kAreaNobodyYet = coopor::kAnnounceNobodyYet };
/* T-1268: held and mine from ONE locked read of the area map (AreaViewTS), so "another game holds it" and "the map names me"
   cannot come from two different maps. An unheld area is no longer adoptable on every game that has it: only the named holder
   adopts (kAreaNobodyYet is skipped like no map until the map names a holder). */
static int AnnounceAreaDecide(float x, float z)
{
    int held = -1, mine = -1;
    AreaViewTS(SectorOf(x, z), &held, &mine, 0, 0, 0, 0);
    return coopor::AnnounceArea(held, mine);
}
/* review-p8a M-4: the dead first read is gone.  `const int held = HeldByOtherTS(...)` was never used
   again - AnnounceAreaDecide reads it a second time - and HeldByOtherTS takes g_heldLock, so it was a
   locked read on the main thread once per character per tick for no result. */
static bool AnnounceAreaMine(float x, float z, bool count)   /* count: once per tick per character (review-p4q HIGH-3) */
{
    const int d = AnnounceAreaDecide(x, z);
    if (d == kAreaOtherHeld) { if (count) ++g_skippedOtherHeld; return false; }
    if (d == kAreaNoMap) { if (count) ++g_skippedNoMap; return false; }
    if (d == kAreaNobodyYet) { if (count) ++g_skippedNobodyYet; return false; }   /* T-1268: no OrphanNote either - nobody holds it, so it is nobody's orphan */
    if (count) ++g_worldAdoptable; return true;
}


/* P8m (H-ghost) - RETIREMENT PRODUCES A WITHDRAWAL, AND THE WITHDRAWAL NO LONGER DEPENDS ON FINDING AN
   OBJECT THAT IS GONE.

   THE HOLE.  P034 retires a mirror when a character's handle stops resolving - normally because the
   holder's engine streamed the region out.  MirrorRetire (spawn.cpp:1239) sets `dead` in two local
   tables and SENDS NOTHING.  The only mechanism that ever withdrew an announcement was AnnouncePass,
   whose first step is `FindSpawned(uid)`, and FindSpawned is BUILT to answer 0 for a retired object
   (spawn.cpp:823).  So the pass whose job is "tell the peer to drop this character" skipped exactly
   the population that needed dropping.  T236d, game A: retired=205, despawnSent=90, unloadsSent=1,
   zero `-> UNLOAD` lines in the whole run - and game B kept 7 puppets of characters A's own engine had
   removed 0.56 s after adoption, standing there for the remaining 250 s of the run.  Decision 47 is
   convergent state: a puppet must not outlive the character it mirrors.

   THE REPAIR IS A REGISTRY, NOT A SCAN.  Retirement PUSHES the uid into `g_retireWithdraw`; the
   announce cadence drains it.  The drain asks nothing about the object - the object is gone, that is
   the premise - so it cannot be defeated by the lookup that caused the hole.  The decision itself is
   pure and lives in src/common/retirewithdraw.h, where the offline suite drives every transition.

   RECURRENCE-COVERED.  A pending uid stays pending until the send ACTUALLY happens: a transport that
   declines counts a deferral and leaves the entry owed.  Only three things end a pending entry - the
   send succeeded, the peer was never told about this uid (nothing to withdraw), or the character came
   back and the withdrawal is CANCELLED.  Retire and restore inside one tick are two steps over the
   same entry, so the drain sees the FINAL state and sends nothing.

   WHY THE ANNOUNCED CHECK USES E9'S CONSERVATIVE RULE.  Only an explicit `g_announced[uid] == 1` is
   withdrawn, exactly as WithdrawAnnouncedOnOwnUnload does: an absent or 0 entry means the peer very
   likely never heard of this uid, and T236d's `streamGateWithheld=1458` says that is the common case.
   Sending 205 UNLOADs for characters the stream gate had already withheld would be noise on the wire
   and a lie in the counters.  It also means a link drop is self-cleaning: WorldsyncPeerGone marks every
   uid NOT announced, so pending withdrawals for a peer that no longer exists resolve without a send.

   BOUNDED.  At most kMaxWithdrawPerPass sends per pass, and ONE log line per pass - never one per uid
   per tick.  A uid the cap defers is still pending and goes out on the next pass, 1 Hz later. */
static std::map<unsigned int, int> g_retireWithdraw;   /* uid -> cooprw state; entries only ever added by a retire */
long long g_rwSent = 0;                 /* UNLOADs this mechanism put on the wire */
long long g_rwDeferredLinkDown = 0;     /* ATTEMPTS the transport declined - one entry can produce many */
long long g_rwCancelledByRestore = 0;   /* the character came back before the send: nothing was sent */
long long g_rwNotAnnounced = 0;         /* the peer was never told about this uid: nothing to withdraw */
long long g_rwNotMine = 0;              /* this game no longer runs the uid (handed to another game): nothing withdrawn */
static const int kMaxWithdrawPerPass = 64;

/* THE ONE PLACE THE COUNTERS MOVE, so the identity below cannot drift from the transitions. */
static void RetireWithdrawCount(int count)
{
    if (count == cooprw::kCountSent) ++g_rwSent;
    else if (count == cooprw::kCountDeferredLinkDown) ++g_rwDeferredLinkDown;
    else if (count == cooprw::kCountCancelledByRestore) ++g_rwCancelledByRestore;
    else if (count == cooprw::kCountNotAnnounced) ++g_rwNotAnnounced;
    else if (count == cooprw::kCountNotMine) ++g_rwNotMine;
}

/* Called from the retire and restore edges of ValidateAdopted.  MAIN THREAD (ValidateAdopted is). */
static void RetireWithdrawNote(unsigned int uid, int ev)
{
    if (uid == 0) return;
    std::map<unsigned int, int>::iterator it = g_retireWithdraw.find(uid);
    const int state = (it == g_retireWithdraw.end()) ? cooprw::kAbsent : it->second;
    int count = cooprw::kCountNone;
    const int next = cooprw::RetireWithdrawStep(state, ev, &count);
    RetireWithdrawCount(count);
    if (cooprw::RetireWithdrawKeep(next) == 0)
    {
        if (it != g_retireWithdraw.end()) g_retireWithdraw.erase(it);
        return;
    }
    if (it == g_retireWithdraw.end()) g_retireWithdraw[uid] = next;
    else it->second = next;
}

/* T-1429 s17: a uid adopted again for a new body (spawn.cpp AdoptExisting, from its squad's record): a withdrawal still owed for its old
   body would withdraw the new one, and a hold for the old body's hand-over is void. MAIN THREAD. */
void WorldsyncUidRevived(unsigned int uid)
{
    if (uid == 0) return;
    g_retireWithdraw.erase(uid);
    g_annHeld.erase(uid);
}

/* The GAUGE, not a total: how many uids are owed a withdrawal right now. */
static long long RetireWithdrawPending()
{
    long long n = 0;
    for (std::map<unsigned int, int>::const_iterator it = g_retireWithdraw.begin(); it != g_retireWithdraw.end(); ++it)
        if (cooprw::RetireWithdrawShouldSend(it->second)) ++n;
    return n;
}

/* M7a3f2 (T781): every UNLOAD this game sends, by why - the first 20 of each why logged, the rest counted (unloadSent[...] on the
   world-sync REPORT). MAIN THREAD. */
static long long g_unloadSentWhy[kUnloadWhyCount] = { 0, 0, 0, 0, 0 };
static void UnloadSentNote(unsigned int uid, int why)
{
    static const char* const kWhy[kUnloadWhyCount] = { "put-away", "reloaded", "held-settled", "retire", "announce" };
    if (why < 0 || why >= kUnloadWhyCount) why = kUnloadWhyPutAway;
    g_placeOwed.erase(uid);   /* this game's body of it is gone, or is announced anew */
    if (const int sw_qd = (g_unloadSentWhy[why]++, QuietLogDecide(&s_rlUnloadSentWhy, "[LIFE] -", (unsigned long long)(uid), SW_UIDKEY))) RateLogOut(sw_qd, "[LIFE] -> UNLOAD uid=" + S(uid) + " why=" + kWhy[why] + "");
}

/* THE DRAIN.  No event the drain applies can return kAbsent, so no entry is erased here and mutating
   `it->second` while iterating is safe. */
static void RetireWithdrawDrain()
{
    int sends = 0, sent = 0, resolved = 0;
    unsigned int firstUid = 0;
    for (std::map<unsigned int, int>::iterator it = g_retireWithdraw.begin(); it != g_retireWithdraw.end(); ++it)
    {
        if (cooprw::RetireWithdrawShouldSend(it->second) == 0) continue;
        const unsigned int uid = it->first;
        int count = cooprw::kCountNone;
        std::map<unsigned int, int>::iterator a = g_announced.find(uid);
        const int gate = cooprw::RetireWithdrawGate(net::IsUidMine(uid) ? 1 : 0, (a != g_announced.end() && a->second == 1) ? 1 : 0);
        if (gate == cooprw::kGateNotMine)   /* handed to another game: the copies are its new owner's to answer for */
        {
            it->second = cooprw::RetireWithdrawStep(it->second, cooprw::kEvNotMine, &count);
            RetireWithdrawCount(count);
            g_placeOwed.erase(uid);
            if (a != g_announced.end()) g_announced.erase(a);   /* T-650 fold 1 (review L4): ERASED, not written 0 - a 0 is T-556's "not announced: send its SPAWN once another game holds the area". The announce passes skip a uid this game does not run (net::IsUidMine) and a take back writes 1 (NoteAnnouncedOnTake), so absent (read as announced) is the honest state */
            ++resolved;
            continue;
        }
        if (gate == cooprw::kGateNotAnnounced)
        {
            it->second = cooprw::RetireWithdrawStep(it->second, cooprw::kEvNotAnnounced, &count);
            RetireWithdrawCount(count);
            ++resolved;
            continue;
        }
        if (ReleasePendingHas(uid)) continue;   /* M7a3 P3: HELD while its squad's hand-over is owed - still pending here */
        if (sends >= kMaxWithdrawPerPass) continue;   /* still pending, still owed - next pass */
        ++sends;
        if (net::SendUnload(uid, 0))   /* retired: this game runs it nowhere */
        {
            it->second = cooprw::RetireWithdrawStep(it->second, cooprw::kEvSent, &count);
            RetireWithdrawCount(count);
            a->second = 0; ++g_unloadsSent; UnloadSentNote(uid, kUnloadWhyRetire);   /* M7a3f2 */
            if (firstUid == 0) firstUid = uid;
            ++sent; ++resolved;
        }
        else
        {
            it->second = cooprw::RetireWithdrawStep(it->second, cooprw::kEvSendFailed, &count);
            RetireWithdrawCount(count);
        }
    }
    if (sent > 0)
        SW_DEVLOG("[WITHDRAW] retire-withdraw: sent " + S((long long)sent) + " UNLOAD(s) for characters this"
                 " engine no longer has, first uid=" + S(firstUid) + "; " + S(RetireWithdrawPending())
                 + " still pending");
    else if (resolved > 0 && ((g_announceTicks - g_announceMapRuns) % 60) == 0)   /* T-1442 step 6 review nit: the 1 s passes only - once a minute */
        SW_DEVLOG("[WITHDRAW] retire-withdraw: " + S((long long)resolved) + " retired uid(s) needed no UNLOAD"
                 " (the peer was never told about them); " + S(RetireWithdrawPending()) + " pending");
}

bool AnnouncedToPeerQuiet(unsigned int uid)
{
    std::map<unsigned int, int>::const_iterator it = g_announced.find(uid);
    return it == g_announced.end() || it->second == 1;
}

bool AnnouncedToPeer(unsigned int uid)
{
    std::map<unsigned int, int>::const_iterator it = g_announced.find(uid);
    if (it == g_announced.end() || it->second == 1) return true;
    ++g_streamGateWithheld;
    return false;
}

/* A copy of a character that is not standing lies down only when its owner's STATE reaches it: the SPAWN's knocked-out word
   holds its looks but does not lay it down, and it covers only unconscious or a running wake clock (one playing dead, crippled
   or staying low reads ko=0 there). So the SPAWN of a character whose pose is not NORMAL (PoseState 0), or whose SPAWN word
   says knocked out or dead, or that carries someone, is followed by its STATE at once instead of at its turn in the periodic refresh (a dead copy's kill
   from that STATE still waits for its first look: ApplyOwnerDeath holds while SpawnDeathLookWanted). Called after
   g_announced[uid] = 1: StatePush sends only for an announced character. MAIN THREAD. */
static long long g_downStatePushed = 0;
static long long g_carryStatePushed = 0;   /* of those: sent because the character carries someone (its STATE names the body) */
static void PushStateIfDown(unsigned int uid, ::Character* c)
{
    if (c == 0) return;
    FightSaySoon(uid);   /* a game that gets it in the middle of its fight is told whom it fights right behind its SPAWN */
    ReplicateReportSoon(uid);   /* and where it stands, on the next send pass */
    const bool down = (int)c->poseState() != 0
                   || (SpawnOwnerFlags(c) & (coopspawn::kSpawnFlagKo | coopspawn::kSpawnFlagDead)) != 0;
    /* a carrier's STATE names the body it carries, and the other game re-applies a carry only from a STATE: a copy remade while
       its owner still carries would otherwise lie on the ground until the carrier's turn in the periodic refresh, which can come
       after the copy is withdrawn again */
    const bool carrying = !down && CarryingUidOf(uid) != 0;
    /* reliable: it is held until the SPAWN has gone, so the copy exists when it lands; sent unreliably it could come first or be lost,
       and a knocked-out copy stood until the next refresh, up to 5 s (F2881) */
    if ((down || carrying) && StatePush(uid)) { ++g_downStatePushed; if (carrying) ++g_carryStatePushed; }
}

// E9 - called from spawn.cpp's NotifyDespawn on an unload-destroy, while the uid is still in hand. Deliberately
// conservative about an ABSENT map entry: AnnouncePass reads absent as "announced" for rows that predate the gate, but
// here an absent entry would mean sending the peer an UNLOAD for a uid it was very likely never told about, so only an
// explicit 1 is withdrawn. Every adoption writes an entry either way (worldsync.cpp:714 / :729).
bool WithdrawAnnouncedOnOwnUnload(unsigned int uid, int why)
{
    std::map<unsigned int, int>::iterator it = g_announced.find(uid);
    if (it == g_announced.end() || it->second != 1) return false;
    if (ReleasePendingHas(uid)) return true;   /* M7a3 P3: HELD - its squad's hand-over is owed; the owed outcome decides */
    if (!net::SendUnload(uid, why == kUnloadWhyAnnounce ? 1 : 0)) return false;
    it->second = 0; ++g_unloadsSent; ++g_withdrawnOwnUnload;
    UnloadSentNote(uid, why);   /* M7a3f2 */
    return true;
}

/* inv7e2 (T418): uid -> the WORLD-LOAD generation (fold, review-inv7e2 HIGH) in which THIS game's own sweep adopted it
   from its own loaded world. Cleared at world teardown. */
static std::map<unsigned int, long> g_sweepAdoptGen;
int SweepAdoptGen(unsigned int uid, long* gen)
{
    std::map<unsigned int, long>::const_iterator it = g_sweepAdoptGen.find(uid);
    if (it == g_sweepAdoptGen.end()) { *gen = -1; return 0; }
    *gen = it->second; return 1;
}
void ForgetSweepAdopt(unsigned int uid) { g_sweepAdoptGen.erase(uid); }
/* T-1007 (J): THE 'NUMBER NEXT' LIST - trader squads (active platoons, compared only, never read through) a trade window found with
   unnumbered members (items.cpp ShopCaravanHolderAt). The sweep takes their unnumbered people after this game's own characters and
   before any other, under every one of its own exclusions, its area rule and its radius. A squad a full scan finds no takeable
   unnumbered person of leaves the list; at most kNumberNextCap, the oldest out first. MAIN THREAD. */
static std::vector<const void*> g_numberNext;
static std::vector<char> g_numberNextSeen;
static const size_t kNumberNextCap = 16;
void SweepNumberNext(void* ap)
{
    if (ap == 0) return;
    for (size_t i = 0; i < g_numberNext.size(); ++i) if (g_numberNext[i] == (const void*)ap) return;
    if (g_numberNext.size() >= kNumberNextCap) { g_numberNext.erase(g_numberNext.begin()); g_numberNextSeen.erase(g_numberNextSeen.begin()); }
    g_numberNext.push_back((const void*)ap); g_numberNextSeen.push_back(0);
}
static int SweepNumberNextHas(::Character* c)
{
    if (g_numberNext.empty()) return 0;
    SquadView sv;
    if (ReadSquadOf(c, &sv) != 1 || sv.ap == 0) return 0;
    for (size_t i = 0; i < g_numberNext.size(); ++i) if (g_numberNext[i] == (const void*)sv.ap) { g_numberNextSeen[i] = 1; return 1; }
    return 0;
}
/* T-1007 (J2): THE SWEEP'S AREA RULE AS AN ANSWER for a trader caravan's unnumbered members (items.cpp ShopCaravanArea), so the
   game that trades with such a caravan is the game whose sweep numbers it: AnnounceAreaDecide (the area map's held / mine) - 1
   this game's (AnnounceAreaMine's true), 2 another game holds it, 0 no map or (T-1268) nobody named yet. MAIN THREAD. */
int SweepAreaAnswer(float x, float z)
{
    const int d = AnnounceAreaDecide(x, z);
    if (d == kAreaOtherHeld) return 2;
    if (d == kAreaNoMap || d == kAreaNobodyYet) return 0;
    return 1;
}
static void SweepNumberNextScanEnd(bool full)
{
    for (size_t i = g_numberNext.size(); i-- > 0; )
    {
        if (full && g_numberNextSeen[i] == 0) { g_numberNext.erase(g_numberNext.begin() + (std::ptrdiff_t)i); g_numberNextSeen.erase(g_numberNextSeen.begin() + (std::ptrdiff_t)i); }
        else g_numberNextSeen[i] = 0;
    }
}
bool AnnouncedExplicit(unsigned int uid)
{
    std::map<unsigned int, int>::const_iterator it = g_announced.find(uid);
    return it != g_announced.end() && it->second == 1;
}
/* M7a3f3 H1 [m7a3f3-ws1]: only an EXPLICIT 0 is "withheld"; the take path (handoff.cpp TakeLocalOwner) writes no entry */
int AnnouncedState(unsigned int uid)
{
    std::map<unsigned int, int>::const_iterator it = g_announced.find(uid);
    if (it == g_announced.end()) return coopsquad::kAnnNoEntry;
    return it->second == 0 ? coopsquad::kAnnWithheld : coopsquad::kAnnAnnounced;
}
/* M7a3f3 [m7a3f3-mg0] (fold-3 leftover 4, manager): a character TAKEN by hand-over - the giver keeps it as its puppet, so the
   other games WERE told about it. Recorded as announced, so this game's own unload or put-away of it withdraws the giver's copy
   (E9's WithdrawAnnouncedOnOwnUnload sends only for an explicit 1) instead of leaving it there for good. */
void NoteAnnouncedOnTake(unsigned int uid)
{
    if (uid != 0) g_announced[uid] = 1;
}
/* T-556: a character this game made whose SPAWN did not go out - an explicit "not announced", so the 1 Hz announce pass sends
   CONTEXT + SPAWN for it (AnnounceDecide kAnnSpawn) once another game holds its sector. */
void NoteNotAnnounced(unsigned int uid)
{
    if (uid != 0) g_announced[uid] = 0;
}
int WithdrawReloadedCopy(unsigned int uid, bool wasAnnounced)
{
    g_sweepAdoptGen.erase(uid);
    for (int i = 0; i < g_adoptedCount; ++i)
        if (g_adoptedRows[i].uid == uid && !g_adoptedRows[i].permanent)
        {
            if (g_adoptedRows[i].obj != 0) MirrorRetire(g_adoptedRows[i].obj);   /* address compare only */
            g_adoptedRows[i].retired = true; g_adoptedRows[i].permanent = true;
        }
    if (!wasAnnounced) return 0;
    if (!AnnouncedExplicit(uid)) return 1;               /* E9's unload-destroy path already sent the UNLOAD */
    if (ReleasePendingHas(uid)) return 3;                /* held: an open release, its batch or an XFER flight decides; nothing sent yet */
    if (WithdrawAnnouncedOnOwnUnload(uid, kUnloadWhyReloaded)) return 1;
    RetireWithdrawNote(uid, cooprw::kEvRetire);         /* declined: owed - the P8m drain sends it */
    return 2;
}

/* M7a3 P3: the owed hand-over was dropped because no game holds the sector - the UNLOAD it held goes now; a send that fails is
   owed to the P8m drain (its second chance), exactly as a declined own-unload withdrawal. */
/* a held uid's hold has ended - logged once */
static void AnnHoldEnds(unsigned int uid, const char* how)
{
    if (g_annHeld.erase(uid) == 0) return;
    if (g_annHeldLogged >= 60) return;
    ++g_annHeldLogged;
    SW_DEVLOG("[ADOPT] announce HOLD ends uid=" + S(uid) + " - " + how);
}
bool WithdrawHeldUnload(unsigned int uid)
{
    AnnHoldEnds(uid, "its RELEASE settled (the held UNLOAD goes now)");
    if (WithdrawAnnouncedOnOwnUnload(uid, kUnloadWhyHeldSettled)) return true;
    if (AnnouncedExplicit(uid)) RetireWithdrawNote(uid, cooprw::kEvRetire);
    return false;
}

// M-A step 2 - once a second: a character announced into a sector the peer no longer holds is UNLOADED on the
// peer; one withheld whose sector the peer now holds is announced (CONTEXT + SPAWN).
/* The spot a character's squad is slept and woken by: a non-player character's SQUAD position (the engine sleeps and wakes the squad
   whole by it); a player-faction character keeps its own. "Loaded here" and the hand-over read this spot; whether another game holds
   the character is AnnounceHeldByOther's answer (below), which every announce and withdraw road asks. Only x and z change: a SPAWN
   still carries the character's own spot. */
static Ogre::Vector3 AnnounceDecisionPos(::Character* c, const Ogre::Vector3& pos)
{
    Ogre::Vector3 dp = pos;
    if (!IsPlayerFaction(c->getOwnerFactionDirect())) { float sqx = 0, sqz = 0; if (SquadDecisionPos(c, &sqx, &sqz) == 1) { dp.x = sqx; dp.z = sqz; } }
    return dp;
}
static bool AnnounceLoadedHere(::Character* c, const Ogre::Vector3& pos)
{
    const Ogre::Vector3 dp = AnnounceDecisionPos(c, pos);
    return coop::IsPositionLoadedHere(dp.x, dp.y, dp.z);
}
/* THE ANNOUNCE AREA ANSWER: does another game hold where this character is? Every announce and withdraw road asks it - the 1 Hz pass,
   the link-up drain, the spawn sweep and both catch-ups - so they never disagree. A player-faction character, or one with no readable
   squad or squad spot, is judged by its own spot (why = own). A non-player character is judged with its whole squad
   (cooplive::AnnounceSquadHeld): held when the squad's spot or any member's own spot lies in an area another game holds, or a member
   this game announced stands within cooplive::kAnnMemberMarginUnits of one. A member that walks into another game's area takes its
   squad there (its fight is played there) instead of being withdrawn because its squad's spot is outside. The answer is kept per squad
   for the generation (AnnounceSquadGenNext, stepped at each road's start), so every member of a squad gets the same one, even after
   the road has acted on the first. Any number of other games: OtherHasSector reads them all. A dead member does not count (its body
   stays in the squad's member list); a squad with more members than the reader holds is not judged whole - each member answers for
   itself (cooplive::AnnounceSquadWalk). */
static unsigned long long g_annSqGen = 1;
static cooplive::AnnSquadMemo g_annSqMemo;
/* annSquadAnswers: squad answers worked out; annMemberHeld / annMarginKept: times a squad's answer CHANGED to resting on a member's own
   spot / on the margin; annOverCapAnswers: answers given per member for a squad above the reader's cap; annDeadMemberRows /
   annDeadUnreadRows / annMemberPosFail: member rows left out as dead / dead flag unreadable / spot unread */
static long long g_annSqAnswers = 0, g_annMemberHeld = 0, g_annMarginKept = 0, g_annSqLines = 0, g_annSqPosFail = 0;
static long long g_annOverCap = 0, g_annDeadRows = 0, g_annDeadUnreadRows = 0;
static void AnnounceSquadGenNext() { ++g_annSqGen; }
/* a member's own spot under SEH (a member being torn down keeps its vtable while its body is freed): 1 read, 0 no body, -1 faulted */
static int AnnMemberPosPod(::Character* m, Ogre::Vector3* out)
{
    __try { return SafeReadPosition(m, out) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static bool AnnPeerHoldsNear(float x, float z)
{
    float xs[4], zs[4];
    cooplive::AnnounceMarginCorners(x, z, cooplive::kAnnMemberMarginUnits, xs, zs);
    for (int k = 0; k < 4; ++k) if (OtherHasSector(SectorOf(xs[k], zs[k]))) return true;
    return false;
}
/* one member's row (cooplive::AnnounceMemberRow) from the live reads: the dead flag and the spot under SEH, its uid and announce mark */
static int AnnMemberRowOf(::Character* m, int* held, int* nearOut, int* announced)
{
    if (!PlausibleObject(m)) return cooplive::kAnnMemNoSpot;
    const int dead = StoreIsDeadPod(m);
    Ogre::Vector3 mp(0.0f, 0.0f, 0.0f);
    const int spotRead = (dead == 0 && AnnMemberPosPod(m, &mp) == 1) ? 1 : 0;
    const unsigned int mu = spotRead != 0 ? FindSpawnedUid(m) : 0;
    int mark = cooplive::kAnnMarkNone;
    if (mu != 0)
    {
        const int st = AnnouncedState(mu);
        mark = st == coopsquad::kAnnWithheld ? (int)cooplive::kAnnMarkWithheld : (st == coopsquad::kAnnNoEntry ? (int)cooplive::kAnnMarkNoRecord : (int)cooplive::kAnnMarkAnnounced);
    }
    const int spotHeld = (spotRead != 0 && OtherHasSector(SectorOf(mp.x, mp.z))) ? 1 : 0;
    const int spotNear = (spotRead != 0 && spotHeld == 0 && AnnPeerHoldsNear(mp.x, mp.z)) ? 1 : 0;
    const int r = cooplive::AnnounceMemberRow(dead, spotRead, spotHeld, spotNear, (mu != 0 && net::IsUidMine(mu)) ? 1 : 0, mark, held, nearOut, announced);
    if (r == cooplive::kAnnMemDead) ++g_annDeadRows;
    else if (r == cooplive::kAnnMemDeadUnread) ++g_annDeadUnreadRows;
    else if (r == cooplive::kAnnMemNoSpot) ++g_annSqPosFail;
    return r;
}
static bool AnnounceHeldByOther(::Character* c, const Ogre::Vector3& pos, int* whyOut)
{
    int why = cooplive::kAnnSqWhyOwn;
    SquadView sv;
    float sqx = 0, sqz = 0;
    if (IsPlayerFaction(c->getOwnerFactionDirect()) || ReadSquadOf(c, &sv) != 1 || sv.ap == 0 || SquadDecisionPosAt(sv, &sqx, &sqz) != 1)
    {
        if (whyOut) *whyOut = why;
        return PeerHoldsSectorOf(pos);
    }
    int memoHeld = 0;
    if (cooplive::AnnSquadMemoGet(g_annSqMemo, sv.ap, g_annSqGen, &memoHeld, &why) == 1) { if (whyOut) *whyOut = why; return memoHeld != 0; }
    const int squadHeld = OtherHasSector(SectorOf(sqx, sqz)) ? 1 : 0;
    const int walk = cooplive::AnnounceSquadWalk(squadHeld, sv.count, sv.stored);
    int mh[kSquadViewCap], mn[kSquadViewCap], ma[kSquadViewCap];
    int n = 0;
    if (walk == cooplive::kAnnWalkSelf)
    {
        /* more members than were read: this character answers for itself, and the answer is not kept for its squad */
        ++g_annOverCap;
        if (AnnMemberRowOf(c, &mh[0], &mn[0], &ma[0]) == cooplive::kAnnMemCounts) n = 1;
        const bool selfHeld = cooplive::AnnounceSquadHeld(0, n, mh, mn, ma, &why) != 0;
        if (whyOut) *whyOut = why;
        return selfHeld;
    }
    for (int i = 0; walk == cooplive::kAnnWalkSquad && i < sv.stored && i < kSquadViewCap; ++i)
        if (AnnMemberRowOf(sv.members[i], &mh[n], &mn[n], &ma[n]) == cooplive::kAnnMemCounts) ++n;
    const bool held = cooplive::AnnounceSquadHeld(squadHeld, n, mh, mn, ma, &why) != 0;
    ++g_annSqAnswers;
    const int prevWhy = cooplive::AnnSquadMemoPut(&g_annSqMemo, sv.ap, g_annSqGen, held ? 1 : 0, why);
    if (prevWhy != why && why == cooplive::kAnnSqWhyMember) ++g_annMemberHeld;
    else if (prevWhy != why && why == cooplive::kAnnSqWhyMargin) ++g_annMarginKept;
#ifdef SW_DEV_BUILD
    {
        const bool byMember = why == cooplive::kAnnSqWhyMember || why == cooplive::kAnnSqWhyMargin;
        const bool wasByMember = prevWhy == cooplive::kAnnSqWhyMember || prevWhy == cooplive::kAnnSqWhyMargin;
        if (prevWhy != why && (byMember || wasByMember) && g_annSqLines < 120)
        {
            ++g_annSqLines;
            SW_DEVLOG("[ADOPT] announce squad answer uid=" + S((long long)FindSpawnedUid(c)) + " why=" + std::string(cooplive::AnnounceSquadWhyName(why))
                     + " was=" + (prevWhy < 0 ? std::string("-") : std::string(cooplive::AnnounceSquadWhyName(prevWhy))) + " held=" + S((long long)(held ? 1 : 0))
                     + " squadSpot=" + S((long long)sqx) + "," + S((long long)sqz) + " area=" + SectorString(SectorOf(sqx, sqz)) + " members=" + S((long long)n)
                     + " annMemberHeld=" + S(g_annMemberHeld) + " annMarginKept=" + S(g_annMarginKept));
        }
    }
#else
    (void)prevWhy;
#endif
    if (whyOut) *whyOut = why;
    return held;
}
/* T-1178 (F-T2357-ORIGINSPOT): THE SPOT THE 1 Hz PASS JUDGES A CHARACTER BY. Its own spot, unless that reads the world origin
   (cooplive::AnnounceSpotAtOrigin - T2357: a dialogue recruit's own spot read 0,0,0 during the character editor's pause while its
   squad's spot was right); then, on the own-spot road, the squad's spot when it reads (kAnnSpotSquad: *judge takes its x and z), or
   nothing is decided this pass (kAnnSpotKeep). Counted on REPORT as announceOwnSpotUnread[squad,kept,spawnHeld]; the first
   kAnnOwnSpotLinesMax answers off the own spot get a line, with the engine's body-built answer (CharacterBuilt) beside it, so a run shows
   whether the body was being re-made at that moment. MAIN THREAD (the pass). */
static long long g_annOwnSpotSquad = 0, g_annOwnSpotKept = 0, g_annOwnSpotSpawnHeld = 0, g_annOwnSpotLines = 0;
static long long g_areaKeyOrigin = 0;   /* T-1178 fold 2 (M1): CharAreaKeyNow reads that named no area - the own spot at the world origin */
static long long g_catchupOriginHeld = 0, g_catchupOriginLines = 0;   /* T-1178 fold 2b: CatchupCharReads rows refused at the world origin */
static long long g_reannounceOriginKept = 0;   /* T-1178 fold 2 (L2): re-announce rows left as they were - no spot to judge by, or a held one at the origin */
static const long long kAnnOwnSpotLinesMax = 20;
static int AnnounceJudgeSpot(::Character* c, unsigned int uid, const Ogre::Vector3& pos, Ogre::Vector3* judge)
{
    *judge = pos;
    const int atOrigin = cooplive::AnnounceSpotAtOrigin(pos.x, pos.y, pos.z);
    if (atOrigin == 0) return cooplive::kAnnSpotOwn;
    SquadView sv;
    float sqx = 0, sqz = 0;
    const int sqGot = (ReadSquadOf(c, &sv) == 1 && sv.ap != 0 && SquadDecisionPosAt(sv, &sqx, &sqz) == 1) ? 1 : 0;
    const int sqRead = cooplive::AnnounceSquadSpotUsable(sqGot, sqx, sqGot ? sv.y : 0.0f, sqz);   /* T-1178 fold 2 (L1): not a squad spot in the origin band either */
    const int ownRoad = (IsPlayerFaction(c->getOwnerFactionDirect()) || sqRead == 0) ? 1 : 0;   /* AnnounceHeldByOther's own-spot test */
    const int ch = cooplive::AnnounceSpotChoice(ownRoad, atOrigin, sqRead);
    if (ch == cooplive::kAnnSpotSquad) { judge->x = sqx; judge->z = sqz; ++g_annOwnSpotSquad; }
    else if (ch == cooplive::kAnnSpotKeep) ++g_annOwnSpotKept;
    if (ch != cooplive::kAnnSpotOwn && QuietLogPass(&s_rlAnnOwnSpotLines, "[ADOPT] announce own spot", (unsigned long long)(uid), SW_UIDKEY))
    {
        ++g_annOwnSpotLines;
        int builtWhy = -1;
        const int built = CharacterBuilt(c, &builtWhy);
        DebugLog("[ADOPT] announce own spot unread uid=" + S((long long)uid) + " spot=" + S((long long)pos.x) + "," + S((long long)pos.y) + "," + S((long long)pos.z)
                 + " (the world origin) - " + (ch == cooplive::kAnnSpotSquad
                     ? "judged by its squad's spot " + S((long long)sqx) + "," + S((long long)sqz) + " area=" + SectorString(SectorOf(sqx, sqz))
                     : std::string("no squad spot read: kept this pass, nothing withdrawn or announced"))
                 + " bodyBuilt=" + S((long long)built) + " builtWhy=" + S((long long)builtWhy)
                 + " (#" + S(g_annOwnSpotLines) + "/" + S(kAnnOwnSpotLinesMax) + ")");
    }
    return ch;
}
// PROBE-START: P166
#ifdef SW_DEV_BUILD
/* PROBE P166 (T-752, LOG ONLY): a non-player character whose own position and its decision position (AnnounceDecisionPos - its
   squad's) fall in different areas, or give a different answer to "does another game hold this area", at each announce decision
   road. One line per (uid, road) per change of (both areas, both held answers, the decision); the first 200 change lines per road
   in full, then every 20th, all counted; `report` adds one summary line. suspect = held(own) 1, held(decision) 0, and either not
   announced with no SPAWN / RESEND decided or an UNLOAD decided - the character stands where another game has the area, and that game
   is not sent it or has it withdrawn. why = what the shared answer (AnnounceHeldByOther) rested on; byMember counts the decisions it
   took on a member's own spot or the margin, where the squad's spot alone answered "not held". Reads only. */
enum { kP166Pass = 0, kP166Link = 1, kP166Spawn = 2, kP166Catchup = 3, kP166CatchupRev = 4, kP166Roads = 5 };
enum { kP166DecNothing = 0, kP166DecSpawn = 1, kP166DecUnload = 2, kP166DecHold = 3, kP166DecResend = 4, kP166DecWithheld = 5,
       kP166DecUnloadHeld = 6 };
struct P166Key { int ownKey, decKey, heldOwn, heldDec, dec; };
static std::map<unsigned long long, P166Key> g_p166Last;
static long long g_p166Lines[kP166Roads] = { 0, 0, 0, 0, 0 };
static long long g_p166Split = 0, g_p166Ended = 0, g_p166Suspect = 0, g_p166Logged = 0, g_p166Skipped = 0, g_p166ReadFail = 0, g_p166ByMember = 0;
static std::vector<unsigned int> g_p166SuspectUids;
static const char* P166RoadName(int r)
{
    return r == kP166Pass ? "pass" : (r == kP166Link ? "link" : (r == kP166Spawn ? "spawn" : (r == kP166Catchup ? "catchup" : "catchupRev")));
}
static const char* P166DecName(int d)
{
    switch (d)
    {
    case kP166DecSpawn: return "spawn";
    case kP166DecUnload: return "unload";
    case kP166DecUnloadHeld: return "unloadHeld";
    case kP166DecHold: return "hold";
    case kP166DecResend: return "resend";
    case kP166DecWithheld: return "withheld";
    default: return "nothing";
    }
}
/* the announce / catch-up decision codes (cooplive kAnnKeep 0, kAnnSpawn 1, kAnnUnload 2, kAnnResend 3, kAnnHoldForHandover 4 =
   kCatchupHeld 4) as P166's; unloadHeld = an UNLOAD decided while its squad's RELEASE is owed (the pass sends nothing then) */
static int P166DecOfAnn(int ann, bool releasePending)
{
    if (ann == cooplive::kAnnSpawn) return kP166DecSpawn;
    if (ann == cooplive::kAnnUnload) return releasePending ? kP166DecUnloadHeld : kP166DecUnload;
    if (ann == cooplive::kAnnResend) return kP166DecResend;
    if (ann == cooplive::kAnnHoldForHandover) return kP166DecHold;
    return kP166DecNothing;
}
/* the faction test and the decision position under SEH (no C++ object here - C2712) */
static int P166ReadPod(::Character* c, const Ogre::Vector3& pos, Ogre::Vector3* dp, int* npc)
{
    __try
    {
        *npc = IsPlayerFaction(c->getOwnerFactionDirect()) ? 0 : 1;
        *dp = AnnounceDecisionPos(c, pos);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static std::string P166Holders(const Sector& s)
{
    unsigned w[1] = { 0 };
    const int r = SectorHoldersTS(s, w, 1);
    if (r != 1) return r < 0 ? std::string("nomap") : std::string("out");
    char b[16]; std::sprintf(b, "0x%X", w[0]);
    return std::string(b);
}
static std::string P166Pos(const Ogre::Vector3& p) { return S((long long)p.x) + "," + S((long long)p.z); }
static std::string P166Ann(unsigned int uid)
{
    std::map<unsigned int, int>::const_iterator it = g_announced.find(uid);
    return it == g_announced.end() ? std::string("none") : S((long long)it->second);
}
/* dec = the road's decision, why = what AnnounceHeldByOther's answer rested on; called BEFORE the road acts, so ann is the state the
   decision was taken from */
static void P166Note(int road, ::Character* c, unsigned int uid, const Ogre::Vector3& pos, int dec, int why)
{
    if (uid == 0 || road < 0 || road >= kP166Roads || !PlausibleObject(c)) return;
    Ogre::Vector3 dp = pos; int npc = 0;
    if (P166ReadPod(c, pos, &dp, &npc) != 1) { ++g_p166ReadFail; return; }
    if (npc == 0) return;
    const Sector so = SectorOf(pos.x, pos.z), sd = SectorOf(dp.x, dp.z);
    const int heldOwn = PeerHoldsSectorOf(pos) ? 1 : 0, heldDec = PeerHoldsSectorOf(dp) ? 1 : 0;
    if (why == cooplive::kAnnSqWhyMember || why == cooplive::kAnnSqWhyMargin) ++g_p166ByMember;
    const int ownKey = so.x * 1024 + so.y, decKey = sd.x * 1024 + sd.y;
    const unsigned long long k = ((unsigned long long)uid << 3) | (unsigned long long)road;
    const bool split = ownKey != decKey || heldOwn != heldDec;
    std::map<unsigned long long, P166Key>::iterator it = g_p166Last.find(k);
    const char* kind = "split";
    if (!split)
    {
        if (it == g_p166Last.end()) return;
        g_p166Last.erase(it); ++g_p166Ended;
        kind = "split ended";
    }
    else
    {
        if (it != g_p166Last.end() && it->second.ownKey == ownKey && it->second.decKey == decKey && it->second.heldOwn == heldOwn
            && it->second.heldDec == heldDec && it->second.dec == dec) return;
        P166Key nk = { ownKey, decKey, heldOwn, heldDec, dec };
        g_p166Last[k] = nk;
        ++g_p166Split;
    }
    std::map<unsigned int, int>::const_iterator an = g_announced.find(uid);
    const bool notAnnounced = an == g_announced.end() ? (road == kP166Spawn) : (an->second != 1);   /* the pass and the catch-ups read "no entry" as announced; the spawn road's character is new */
    const bool withdrawn = dec == kP166DecUnload || dec == kP166DecUnloadHeld;
    const int suspect = (split && heldOwn == 1 && heldDec == 0 && ((notAnnounced && dec != kP166DecSpawn && dec != kP166DecResend) || withdrawn)) ? 1 : 0;
    if (suspect != 0)
    {
        ++g_p166Suspect;
        bool known = false;
        for (size_t i = 0; i < g_p166SuspectUids.size(); ++i) if (g_p166SuspectUids[i] == uid) { known = true; break; }
        if (!known && g_p166SuspectUids.size() < 10) g_p166SuspectUids.push_back(uid);
    }
    const long long n = ++g_p166Lines[road];
    if (n > 200 && n % 20 != 0) { ++g_p166Skipped; return; }
    ++g_p166Logged;
    std::string tmpl = "?";
    { GameData* gd = c->getRecordDirect(); if (PlausibleObject(gd)) tmpl = gd->name; }
    void* sf = 0; std::string sid;
    if (!SquadKeyOf(c, &sf, &sid)) sid = "-";
    SW_DEVLOG(std::string("[ROAD] ") + kind + " road=" + P166RoadName(road) + " uid=" + S((long long)uid) + " '" + tmpl + "' squad='" + sid
             + "' own=" + P166Pos(pos) + " area=" + SectorString(so) + " dec=" + P166Pos(dp) + " area=" + SectorString(sd)
             + " held[own,dec]=" + S((long long)heldOwn) + "," + S((long long)heldDec)
             + " loadedHere[own,dec]=" + S((long long)(coop::IsPositionLoadedHere(pos.x, pos.y, pos.z) ? 1 : 0)) + "," + S((long long)(coop::IsPositionLoadedHere(dp.x, dp.y, dp.z) ? 1 : 0))
             + " ann=" + P166Ann(uid) + " decision=" + P166DecName(dec) + " why=" + cooplive::AnnounceSquadWhyName(why)
             + " holders[own,dec]=" + P166Holders(so) + "," + P166Holders(sd) + " suspect=" + S((long long)suspect) + " n=" + S(n));
}
static void P166Report()
{
    std::string uids;
    for (size_t i = 0; i < g_p166SuspectUids.size(); ++i) { if (i) uids += ","; uids += S((long long)g_p166SuspectUids[i]); }
    SW_DEVLOG("[ROAD] REPORT split=" + S(g_p166Split) + " ended=" + S(g_p166Ended) + " suspect[heldOwn1,heldDec0,notAnnouncedOrUnload]=" + S(g_p166Suspect) + " byMember=" + S(g_p166ByMember)
             + " suspectUids=" + (uids.empty() ? std::string("-") : uids)
             + " lines[pass,link,spawn,catchup,catchupRev]=" + S(g_p166Lines[0]) + "," + S(g_p166Lines[1]) + "," + S(g_p166Lines[2]) + "," + S(g_p166Lines[3]) + "," + S(g_p166Lines[4])
             + " logged=" + S(g_p166Logged) + " skipped=" + S(g_p166Skipped) + " readFail=" + S(g_p166ReadFail) + " tracked=" + S((long long)g_p166Last.size()));
}
#endif
// PROBE-END: P166

/* T-1055 (owner 1363) - WHY ONE OF THIS GAME'S OWN PLAYER CHARACTERS IS NOT SHOWN TO ANOTHER PLAYER, in the release log. Log only,
   from the announce pass's own inputs: a player-faction character not announced (state 0) while another slot is IN_WORLD on this
   link's roster is noted; once it has stayed so kAnnUnshownSayMs, one line per uid per reason, and one more when it is announced
   again. The announce is per character, not per receiver, so every other IN_WORLD slot is named. At most kAnnUnshownLinesMax lines a
   session. Nothing is sent or changed. why: 0 no other game has its area loaded (held false), 1 another game has it and this game
   has not (mineLoaded false), 2 both have it - its SPAWN is decided and has not gone out. */
struct AnnUnshown { DWORD sinceMs; int saidWhy; };   /* since when it is not shown; the reason last said, -1 = no line yet */
static std::map<unsigned int, AnnUnshown> g_annUnshown;
static long long g_annUnshownLines = 0;
static const DWORD kAnnUnshownSayMs = 30000;
static const long long kAnnUnshownLinesMax = 40;
static void AnnUnshownNote(unsigned int uid, ::Character* c, bool shown, bool held, bool mineLoaded)
{
    if (!IsPlayerFaction(c->getOwnerFactionDirect())) return;
    std::map<unsigned int, AnnUnshown>::iterator it = g_annUnshown.find(uid);
    if (shown && it == g_annUnshown.end()) return;
    std::string slots;
    const int mine = StoreMySlot(), count = StoreWorldPlayerCount();
    for (int s = 0; s <= count && s < 64; ++s)
        if (s != mine && StoreRosterSlotInWorld(s) == 1) { if (!slots.empty()) slots += ","; slots += S((long long)s); }
    if (slots.empty()) { if (it != g_annUnshown.end()) g_annUnshown.erase(it); return; }   /* no other game in the world: nobody to show it to */
    const DWORD now = ::GetTickCount();
    const int why = !held ? 0 : (!mineLoaded ? 1 : 2);
    if (!shown && it == g_annUnshown.end()) { AnnUnshown u = { now, -1 }; g_annUnshown[uid] = u; return; }
    const int said = it->second.saidWhy;
    if (shown) g_annUnshown.erase(it);
    else if (why == said || (DWORD)(now - it->second.sinceMs) < kAnnUnshownSayMs) return;
    else it->second.saidWhy = why;
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((shown && said < 0) || (sw_qd = QuietLogDecide(&s_rlAnnUnshownLines, "[WORLD] shown to slot", (unsigned long long)(uid), SW_UIDKEY)) == kLogGateDrop) return;
    ++g_annUnshownLines;
    std::string name;
    if (!NameOf(c, &name)) name = "?";
    if (name.size() > 40) name.resize(40);
    if (shown) { RateLogOut(sw_qd, "[WORLD] shown to slot " + slots + ": '" + name + "' uid=" + S((long long)uid)); return; }
    RateLogOut(sw_qd, "[WORLD] not shown to slot " + slots + ": '" + name + "' uid=" + S((long long)uid) + " why="
             + (why == 0 ? "no other game has this area loaded" : why == 1 ? "this game has not loaded this area" : "its announce has not gone out yet"));
}

/* T-1520 (carryhand.h CarrierHold): a character this game runs kept announced because it carries another game's PLAYER character (never
   handed over) - one start line per hold, one end line with its reason. g_playerCarryHolding: the carrier uids held now. MAIN THREAD. */
static std::set<unsigned int> g_playerCarryHolding;
static long long g_playerCarryHoldStarts = 0, g_playerCarryHoldEnds = 0;
static void PlayerCarryHoldLine(const std::string& s)
{   /* about 5 lines a minute per carrier (every caller names "carrier uid=") */
    static swlogbudget::Gate s_qPlayerCarryHold;
    char kt[32];
    const unsigned long long k = swlogbudget::KeyAfter(s.c_str(), "carrier uid=", kt, sizeof(kt));
    SW_RATELOG(s_qPlayerCarryHold, "[CARRYHAND] player carry hold", k, kt[0] != 0 ? kt : (const char*)0, s);
}
static void PlayerCarryHoldNote(unsigned int carrier, unsigned int body)
{
    if (!g_playerCarryHolding.insert(carrier).second) return;
    ++g_playerCarryHoldStarts;
    PlayerCarryHoldLine("[CARRYHAND] player carry hold carrier uid=" + S((long long)carrier) + " body uid=" + S((long long)body) + " (run by slot " + S((long long)net::OwnerSlotOf(body))
                        + ") - this game's pass would withdraw the carrier, but it carries another game's player character (never handed over): it stays announced while that game is linked (playerCarryHoldStarts "
                        + S(g_playerCarryHoldStarts) + ")");
}
/* after the pass: a held carrier the pass judged without holding it, no longer this game's, or gone here ends, its reason read live;
   one the pass did not judge this time stays held. judged: held carriers the pass judged -> its rule (cooplive::kAnn*); heldNow: held again */
static void PlayerCarryHoldSweep(const std::map<unsigned int, int>& judged, const std::set<unsigned int>& heldNow)
{
    for (std::set<unsigned int>::iterator h = g_playerCarryHolding.begin(); h != g_playerCarryHolding.end(); )
    {
        const unsigned int uid = *h;
        if (heldNow.find(uid) != heldNow.end()) { ++h; continue; }
        const bool mine = net::IsUidMine(uid);
        const bool here = FindSpawned(uid) != 0;
        const std::map<unsigned int, int>::const_iterator j = judged.find(uid);
        if (mine && here && j == judged.end()) { ++h; continue; }
        const unsigned int body = (mine && here) ? CarryingUidOf(uid) : 0u;
        const char* why = !mine ? "the carrier is no longer this game's"
                        : (!here ? "the carrier is gone here"
                        : (body == 0 ? "it carries nothing now (the carry ended)"
                        : (net::OwnerSlotOf(body) < 0 ? "the body's game is gone"
                        : (j->second != cooplive::kAnnUnload ? "the pass no longer withdraws it (another game reports its area)"
                        : "the hold no longer applies (the body no longer reads as another game's player character, or its squad's hand-over decides the withdrawal)"))));
        ++g_playerCarryHoldEnds;
        PlayerCarryHoldLine("[CARRYHAND] player carry hold ENDS carrier uid=" + S((long long)uid) + " - " + std::string(why)
                            + " (playerCarryHoldStarts " + S(g_playerCarryHoldStarts) + " playerCarryHoldEnds " + S(g_playerCarryHoldEnds) + ")");
        g_playerCarryHolding.erase(h++);
    }
}

/* T-1576 (F2445): THE HOST'S HELD-BACK LINE, release build. A pass in which one of this game's own player-faction characters was
   not announced (no other game's report lists its area) names each slot the roster has shown in the world for 30 s or more but that
   has no row in the world server's player-area table - the first line then, then at most once a minute per slot. The roster carries
   no in-world time (coopjoin::RosterRow), so the 30 s count from when this game first saw the slot there (AnnRosterSeen, every pass).
   Log only. MAIN THREAD. */
static std::map<int, int> g_hbSaid;
static std::map<int, unsigned long> g_hbLastMs;
static std::map<int, unsigned long> g_hbInWorldSeenMs;   /* slot -> GetTickCount when this game first saw it IN_WORLD on the roster */
static long long g_hbLines = 0;
static void AnnRosterSeen()
{
    std::vector<int> inWorld;
    StoreRosterInWorldSlots(&inWorld);   /* -1 (no roster on this link) leaves it empty: every slot forgotten */
    areawatch::HostSeenUpdate(&g_hbInWorldSeenMs, inWorld, ::GetTickCount());
}
static void AnnHeldBackLines()
{
    std::vector<int> inWorld;
    if (StoreRosterInWorldSlots(&inWorld) <= 0) return;
    std::vector<int> rs(1024), rx(1024), ry(1024);
    const int rows = PeerPlayerSectorsTS(&rs[0], &rx[0], &ry[0], 1024);
    if (rows < 0) return;   /* no fresh table: nothing can be said */
    const int mySlot = StoreMySlot();
    const unsigned long now = ::GetTickCount();
    for (size_t i = 0; i < inWorld.size(); ++i)
    {
        const int slot = inWorld[i];
        int hasRow = 0;
        for (int r = 0; r < rows; ++r) if (rs[r] == slot) { hasRow = 1; break; }
        std::map<int, unsigned long>::const_iterator seen = g_hbInWorldSeenMs.find(slot);
        const unsigned long seenMs = seen == g_hbInWorldSeenMs.end() ? 0ul : now - seen->second;
        if (!areawatch::HostHeldBackFrom(1, slot, mySlot, hasRow, seenMs)) continue;
        if (!areawatch::OnceThenEvery(&g_hbSaid[slot], &g_hbLastMs[slot], now, areawatch::kRepeatMs)) continue;
        ++g_hbLines;
        DebugLog("[ANNOUNCE] own characters held back from slot " + S((long long)slot) + ": no area report from it (the roster has shown it in the world "
                 + S((long long)(seenMs / 1000)) + " s;"
                 " the world server's player-area table has no row from it, " + S((long long)rows) + " row(s) from other slots; this game is slot " + S((long long)mySlot)
                 + "; line " + S(g_hbLines) + " - once, then at most once a minute per slot)");
    }
}
static bool CatchupSendState(unsigned int uid, ::Character* c, GameData* gd, Faction* f, const Ogre::Vector3& pos);
static void AnnouncePass()
{
    ++g_announceTicks;
    AnnRosterSeen();   /* T-1576: log only - the held-back line's 30 s clock per slot, kept every pass */
    /* P8m - BEFORE the freshness guard below.  A retired character is gone whoever holds its sector, so
       the withdrawal owes nothing to the peer-zone clock, and routing it through a gate that returns
       early would be exactly the "consumed by a gate deferral" failure this registry exists to avoid. */
    RetireWithdrawDrain();
    HandoffCarryRefusedSweep();   /* T-1467: refusals and holds whose carry ended go (read live) */
    if (!RelayMapFresh()) { ++g_announceStale; return; }   /* H030 (F445): a silent peer has dropped NOTHING - judge only a fresh set */
    /* review-p5b HIGH-1: the guard reads the clock the ANSWER comes from - PeerHoldsSectorOf -> OtherHasSector answers
       from the notebook's loaded-by map, and that map has its own clock.
       M2 (decisions 32/44/54; manager ruling 2026-09-22) - THE FREEZE RULE. The session-link ZONES/SECTORMAP arm
       (PeerZonesFresh) is gone, so while the NOTEBOOK link is down mid-session (T240/T241's kill-and-restart) there
       is NO live source of who has which area loaded. The pass then neither withdraws nor re-announces anything: it
       returns here and each frozen pass is counted announceStale; the W1-b effective map is carried unchanged; the
       writer ladder answers NO-ANSWER for anything it cannot decide without the notebook. */
    std::map<unsigned int, int> judged;   /* T-1520: carriers held for a player's character the pass judged -> its rule */
    std::set<unsigned int> heldNow;        /* T-1520: those held again this pass */
    int ownHeldBack = 0;                   /* T-1576: an own player-faction character not announced this pass */
    for (int i = 0; i < g_adoptedCount; ++i)
    {
        const unsigned int uid = g_adoptedRows[i].uid;
        if (!net::IsUidMine(uid)) { g_placeOwed.erase(uid); AnnHoldEnds(uid, "no longer this game's (handed over)"); continue; }   /* handed off: not ours to announce */
        /* M4 fold 2 (re-check L-C): a hand-over of this uid is in flight (XFER sent, no ACK yet). The receiver may already have
           taken it, so a SPAWN (or UNLOAD) now would reach a game that runs it - its own-uid SPAWN refusal (session.cpp) is the
           backstop, not the rule. Skipped and counted; the next pass after the ACK or the abandon decides. */
        if (HandoffPendingHas(uid)) { ++g_announceSkippedHandover; continue; }
        ::Character* c = FindSpawned(uid);
        if (!PlausibleObject(c) || !PlausibleObject(*(void**)((char*)c + 0x448))) continue;
        Ogre::Vector3 pos = c->worldPosition();
        FallenPlaceNow(c, &pos);   /* a fallen character: where its body lies */
        /* a non-player character is judged with its whole squad (AnnounceHeldByOther: the squad's spot or any member's own spot in an
           area another game holds), so its whole squad is withdrawn or announced together; a player-faction character keeps its own.
           Loaded here and the hand-over read the squad's spot dp (the engine sleeps and wakes the squad whole by it). pos stays the
           character's own (its SPAWN) */
        /* T-1178 (F-T2357-ORIGINSPOT): an own spot at the world origin is not a 'not held' answer - judged by the squad's spot, or not
           at all this pass (AnnounceJudgeSpot); jp is the spot judged, pos stays the one a SPAWN carries */
        Ogre::Vector3 jp = pos;
        const int spotChoice = AnnounceJudgeSpot(c, uid, pos, &jp);
        if (spotChoice == cooplive::kAnnSpotKeep) continue;
        Ogre::Vector3 dp = AnnounceDecisionPos(c, jp);
        int annWhy = 0;
        const bool held = AnnounceHeldByOther(c, jp, &annWhy);
        if (!held && IsPlayerFaction(c->getOwnerFactionDirect())) ownHeldBack = 1;   /* T-1576: log only */
        /* W1-b (T240; review 2026-09-22 H2/H3): with the relay present `held` reads the EFFECTIVE area map (zones.cpp
           ApplyRelayAreaMap -> g_otherLoaded), in which a reporter absent from the latest AREAMAP keeps its last known
           areas - so an absent reporter never reads as holding nothing, and a present one that walked away reads exactly
           as it reported. The withdraw leg below is therefore the plain per-row test again; there is no drop queue. */
        /* E9 / decision 35 amended (F524): "the peer still holds the sector" was the ONLY reason this pass ever kept a
           character announced, and it is not sufficient - a character standing in a sector I have unloaded is one I no
           longer drive, whoever else holds it. SectorLoadedHere reads g_loaded, the same set the relay is told about
           (zones.cpp:421), so the peer is being told to drop exactly what I have stopped reporting. */
        /* E15 (review-p5h HIGH-1, T221): both legs now ask the ENGINE whether this game has that position loaded -
           coop::IsPositionLoadedHere - instead of the cached g_loaded set. g_loaded is refreshed at most once a
           second, and it lagged a teleport by ~19 s in T219; a character of mine
           standing just outside it read !mineLoaded while the peer still held its sector, so the withdraw leg fired
           and the re-announce leg (which did not test mineLoaded at all) undid it on the next pass - 26 SPAWNs and 26
           UNLOADs per uid in T221. The two legs now use the SAME predicate, read live. */
        const bool mineLoaded = coop::IsPositionLoadedHere(dp.x, dp.y, dp.z);
        std::map<unsigned int, int>::iterator it = g_announced.find(uid);
        const int state = (it == g_announced.end()) ? 1 : it->second;   // rows adopted before this code: assume announced
        /* M7a: the pass's rule is cooplive::AnnounceDecide with no reporter gained (the catch-up is the one caller that has one) */
        /* T-650 fold 2 (T1056 F2): an announced character this game no longer has loaded while another IN_WORLD game does is HELD - its
           withdrawal waits for the hand-over decision (the forced hand-over or this game's RELEASE) so the receiver still has the copy to
           take; it goes once no other in-world game has the area loaded or this game's forced hand-over of it was refused */
        const bool handoverCase = state == 1 && held && !mineLoaded;
        const int ann = cooplive::AnnounceDecide(held, mineLoaded, state == 1, false,
                                                 handoverCase && HandoffOtherInWorldHasArea(dp.x, dp.z) == 1, handoverCase && HandoffForcedRefusedFor(uid));
        // PROBE-START: P166
#ifdef SW_DEV_BUILD
        P166Note(kP166Pass, c, uid, pos, P166DecOfAnn(ann, ReleasePendingHas(uid)), annWhy);
#endif
        // PROBE-END: P166
        AnnUnshownNote(uid, c, state == 1, held, mineLoaded);   /* T-1055: the release log's not shown / shown line (log only) */
        /* T-1467 (owner 1864 a; src/common/carryhand.h CarrierHold): a character this game runs that carries a body another game runs is not
           withdrawn - its UNLOAD waits for the body's hand-over. Read live here, from what it carries now; the hold ends only on events: the body
           handed here (then this game's own), this game refusing the hand-over, the carry's end, or the body's game gone (its copy goes).
           T-1520: a body that is another game's PLAYER character is never handed over, so its carrier stays announced while that game is
           linked; that hold ends when the pass no longer says withdraw (the body's game reports the area), the carry ends, or the body's
           game is gone (PlayerCarryHoldSweep logs the end). An unread body: no hold, as before */
        if (g_playerCarryHolding.find(uid) != g_playerCarryHolding.end()) judged[uid] = ann;
        if (ann == cooplive::kAnnUnload && !ReleasePendingHas(uid))
        {
            const unsigned int carried = CarryingUidOf(uid);
            const int bodyPlayers = carried != 0 ? CarryBodyIsPlayers(carried) : 0;   /* 1 a player's, 0 not, -1 unread */
            if (carryhand::CarrierHold(1, carried, (carried != 0 && net::IsUidMine(carried)) ? 1 : 0, carried != 0 ? net::OwnerSlotOf(carried) : -1,
                                       HandoffCarryRefusedHere(carried, uid), bodyPlayers) != 0)
            {
                if (it == g_announced.end()) g_announced[uid] = 1;   /* stays marked announced: its UNLOAD goes once the hold ends */
                if (bodyPlayers == 1) { heldNow.insert(uid); PlayerCarryHoldNote(uid, carried); }
                else HandoffCarryHoldNote(uid, carried);
                continue;
            }
        }
        if (ann == cooplive::kAnnHoldForHandover)
        {
            if (it == g_announced.end()) g_announced[uid] = 1;   /* stays marked announced: ReleaseOnPutAway opens its RELEASE and WithdrawHeldUnload sends its UNLOAD */
            ++g_announceHeldForHandover;
            if (g_annHeld.insert(std::make_pair(uid, 1)).second && g_annHeldLogged < 60)
            {
                ++g_annHeldLogged;
                SW_DEVLOG("[ADOPT] announce HOLD uid=" + S(uid) + " - not loaded here, another in-world game has its area loaded: its UNLOAD waits for the hand-over decision (announceHeldForHandover "
                         + S(g_announceHeldForHandover) + ")");
            }
            continue;
        }
        if (ann == cooplive::kAnnUnload && !ReleasePendingHas(uid))
            AnnHoldEnds(uid, handoverCase && HandoffForcedRefusedFor(uid) ? "withdrawn: its forced hand-over was refused" : "withdrawn: no other in-world game has its area loaded");
        if (ann == cooplive::kAnnUnload) { if (ReleasePendingHas(uid)) { /* M7a3f1 #8: HELD - its squad's hand-over is owed; the owed outcome decides */ } else if (net::SendUnload(uid, 1)) { g_announced[uid] = 0; ++g_unloadsSent; UnloadSentNote(uid, kUnloadWhyAnnounce); if (held) ++g_withdrawnOwnUnload; } }   /* held == true here means !mineLoaded is the reason, i.e. this is a withdrawal the old rule would NOT have made */
        else if (ann == cooplive::kAnnSpawn)
        {
            if (cooplive::AnnounceSpawnSpotOk(cooplive::AnnounceSpotAtOrigin(pos.x, pos.y, pos.z)) == 0) { ++g_annOwnSpotSpawnHeld; continue; }   /* T-1178: never a SPAWN at the origin */
            GameData* gd = c->getRecordDirect(); Faction* f = c->getOwnerFactionDirect();
            if (!PlausibleObject(gd) || !PlausibleObject(f)) continue;
            SendContextFor(uid, c);
            if (net::SendSpawn(uid, gd->name, pos.x, pos.y, pos.z, WireFactionName(f, true), false, c)) { WatchLocalRoll(uid); g_announced[uid] = 1; g_placeOwed.erase(uid); ++g_reannouncedOnReload; PushStateIfDown(uid, c); HandResendOwned(uid); }
        }
        else if (ann == cooplive::kAnnKeep && cooplive::PlaceOwedResend(g_placeOwed.count(uid) != 0 ? 1 : 0, state == 1 ? 1 : 0, held ? 1 : 0, cooplive::AnnounceSpotAtOrigin(pos.x, pos.y, pos.z)) != 0)
        {   /* a catch-up refused it while its spot did not read: its full state goes to the area now, the mark stands */
            GameData* gd = c->getRecordDirect(); Faction* f = c->getOwnerFactionDirect();
            if (!PlausibleObject(gd) || !PlausibleObject(f)) continue;
            if (CatchupSendState(uid, c, gd, f, pos)) { g_placeOwed.erase(uid); ++g_placeOwedSent; }
        }
    }
    if (ownHeldBack != 0) AnnHeldBackLines();   /* T-1576 (F2445): log only */
    PlayerCarryHoldSweep(judged, heldNow);   /* T-1520: the player carry holds that ended this pass */
}

/* stand1 fold (review-stand1 1d): this game's slot has just arrived - every row goes again through the link-up edge's own path; a
   SPAWN held for the slot left its row unannounced, so AnnouncePass re-sends it as well */
void WorldSyncReannounceAll() { if (g_adoptedCount > 0) g_reannounceAt = 0; SW_DEVLOG("[ADOPT] re-announcing " + S(g_adoptedCount) + " rows: this game's slot is now known"); }

void WorldSyncTick()
{
    AnnounceSquadGenNext();   /* one squad answer per tick: the pass, the link-up drain and the spawn sweep below share it */
    {   /* M-A step 2, 1 Hz. T-1442 step 6 (F1480 b): and on the frame a new area map arrives (AreaMapApplySeqTS), so a character this game
           runs whose area another game has just loaded or put away is announced or withdrawn then; the 1 s look stays (announceMapRuns) */
        static long long s_t = 0; static unsigned s_mapSeq = 0;
        const bool second = (++s_t % 118 == 0);
        const unsigned mapSeq = AreaMapApplySeqTS();
        const bool newMap = (mapSeq != s_mapSeq);
        s_mapSeq = mapSeq;
        if (g_mode != 0 && (second || newMap)) { if (!second) ++g_announceMapRuns; AnnouncePass(); }
    }
    // Link-up EDGE, checked before anything else returns early - a re-announce is needed whether
    // or not adoption is currently on, and whether or not this instance is still sweeping.
    bool up = net::LinkIsUp();
    if (up && !g_linkWasUp) coop::ZonesDisarmDropOnAbsence();   /* W1-c: the peer is back, so its next absence from a notebook map is carried, not dropped */
    if (up && !g_linkWasUp && g_adoptedCount > 0)
    {
        g_reannounceAt = 0;
        SW_DEVLOG("[ADOPT] link came up with " + S(g_adoptedCount) + " characters already adopted -"
                 " re-announcing them to the peer. Without this the peer never hears about anything"
                 " adopted before it joined.");
    }
    g_linkWasUp = up;
    {   /* M7a fold (review 2026-09-30 F3): what was in flight on the notebook road when THIS game's notebook link went down is lost -
           the stream now takes the session link, so everything is announced to the session peer again, as at its link-up edge */
        static bool s_liveWas = false;
        const bool liveNow = StoreLiveReady();
        if (s_liveWas && !liveNow && up && g_adoptedCount > 0)
        {
            g_reannounceAt = 0;
            SW_DEVLOG("[ADOPT] this game's world-server link went down - re-announcing " + S(g_adoptedCount) + " characters to the session peer");
        }
        s_liveWas = liveNow;
    }

    DeriveRadiusFromViewDistance();

    // P034 runs whatever the adoption mode is - the hazard is about characters ALREADY adopted, so
    // switching adoption off must not switch the detector off with it.
    ValidateAdopted(2);

    // THROTTLE THE WHOLE SWEEP. The pump runs ~900x/s and the walk below is O(characters) with a
    // FindSpawnedUid on each - at ~130 characters that is ~234,000 lookups per second, forever,
    // including long after the sweep has finished and there is nothing left to adopt. The engine's
    // own population top-up runs every 2 SECONDS (F276), so anything faster than a few times a
    // second is measuring a world that cannot have changed.
    //
    // At 1 in 30 ticks the sweep still runs ~30x/s and still adopts up to 60 characters/s, so a
    // full ~130-character world fills in about two seconds - while the idle cost drops thirtyfold.
    ++g_tick;
    if (g_tick % kSweepEveryTicks != 0) return;

    // Drain the re-announce queue at the same throttle as adoption, and for the same reason: it is
    // the same ~1.5 KB of appearance per character and the same construction work on the peer.
    /* P8e (audit C6, F669): WHICHEVER GAME ANNOUNCED THE ROWS RE-ANNOUNCES THEM.  g_adoptedRows is this
       game's own list of what it adopted and told the peer about; nothing about draining it needs a
       role, and while the drain was host-only a CLIENT-generated town's residents were announced once
       and never again - F630's shape, a role rule surviving a holder rule, one layer down. */
    if (g_reannounceAt >= 0 && net::SideRoadOpen())   /* a road to the other players is open: the world server's, or the old link */
    {
        for (int k = 0; k < kAdoptPerTick && g_reannounceAt < g_adoptedCount; ++k)
        {
            Adopted& row = g_adoptedRows[g_reannounceAt++];
            ++g_reannounceDrained;   /* P8e: rows WALKED, so a zero can be told from an empty queue */
            /* announce1 (review-stale1 5): the table holds rows for the PEER's characters too (TrackForLiveness runs for
               every copy we create) and, since stale1, superseded rows. Only a character THIS game drives is announced -
               the same test AnnouncePass makes - so a reconnect never SPAWNs the peer's own uids back to it (its OnSpawn
               would record us as their owner) or marks them announced here (a later retire would send it an UNLOAD). */
            if (row.permanent || !net::IsUidMine(row.uid)) { ++g_reannounceSkippedNotMine; continue; }
            ::Character* c = FindSpawned(row.uid);   // returns 0 for a RETIRED entry, which is what
                                                     // we want: never re-announce a dead pointer
            if (!PlausibleObject(c)) continue;
            GameData* gd = c->getRecordDirect();
            Faction*  f  = c->getOwnerFactionDirect();
            if (!PlausibleObject(gd) || !PlausibleObject(f)) continue;
            if (!PlausibleObject(*(void**)((char*)c + 0x448))) continue;
            Ogre::Vector3 pos = c->worldPosition();
            FallenPlaceNow(c, &pos);   /* a fallen character: where its body lies */
        // keepContainer = FALSE for world population, and the reason is a user-visible defect.
        //
        // `CreateAt` resolves the container as the WATCHED PLAYER'S PLATOON (`ref->getSquad()`),
        // so `keepContainer=true` puts every adopted world character into the client player's own
        // SQUAD. The user saw it directly: "the client having characters added ... they're also
        // populating the client's squad list." A Dust Bandit is not in your squad; a UI that says
        // it is, is wrong.
        //
        // `true` was inherited from the hand-spawn path, where it is correct - those spawns are
        // deliberately squadmates. For world population it never was. F103/T029's warning about the
        // container-less variant wandering 6,296 units applies to an UNDRIVEN spawn; these are
        // adopted as suppressed puppets and driven every tick, and the drift they do show is
        // already explained by adoption distance (F294), not by their container.
            if (coopslot::WireLacksSlot(WireFactionName(f))) { coop::NoteHeldForSlot(); g_announced[row.uid] = 0; continue; }   /* stand1 fold (1d): held, not dropped */
            /* T-1178 fold 2 (L2, F-T2357-ORIGINSPOT): judged by the same spot as the 1 Hz pass (AnnounceJudgeSpot) - an own spot at the
               world origin neither marks the character unannounced (which would make the pass SPAWN it again to a game that still has the
               copy) nor sends a SPAWN from the origin; the mark stands and the pass decides once the spot reads a place */
            Ogre::Vector3 jp = pos;
            const int linkChoice = AnnounceJudgeSpot(c, row.uid, pos, &jp);
            int linkWhy = 0;
            const bool linkHeld = linkChoice == cooplive::kAnnSpotKeep ? false : AnnounceHeldByOther(c, jp, &linkWhy);
            const int reann = cooplive::ReannounceSpotDecide(linkChoice, linkHeld ? 1 : 0, cooplive::AnnounceSpotAtOrigin(pos.x, pos.y, pos.z));
            if (reann == cooplive::kReannKeep) { ++g_reannounceOriginKept; continue; }
            // PROBE-START: P166
#ifdef SW_DEV_BUILD
            P166Note(kP166Link, c, row.uid, pos, linkHeld ? kP166DecSpawn : kP166DecWithheld, linkWhy);
#endif
            // PROBE-END: P166
            if (reann == cooplive::kReannWithhold) { if (RelayMapFresh()) g_announced[row.uid] = 0; ++g_withheld; continue; }   /* M7a3 P3: with no fresh area map nobody can say the peer lacks it - the entry is left as it was */   // M-A step 2
            SendContextFor(row.uid, c);   // M-B: CONTEXT before SPAWN, same reliable channel, so the copy is created with it
            if (net::SendSpawn(row.uid, gd->name, pos.x, pos.y, pos.z, WireFactionName(f, true), false, c))
            {
                WatchLocalRoll(row.uid);
                ++g_reannounced; g_announced[row.uid] = 1;
                FightSaySoon(row.uid);
                ReplicateReportSoon(row.uid);
            }
        }
        if (g_reannounceAt >= g_adoptedCount)
        {
            g_reannounceAt = -1;
            SW_DEVLOG("[ADOPT] re-announce complete: " + S(g_reannounced) + " sent in total.");
        }
    }

    if (g_mode == kModeOff) return;
    if (g_mode == kModeOnce && g_budget <= 0) return;

    // The sweep adopts the same characters, in the same order, whether or not another player is in this world: a uid is how
    // the mod names a character (a death with no uid is dropped, so the fallen list would never show it), and every mechanic
    // keyed by uid runs for a game playing alone as for one with company. The one difference is the SPAWN below: with nobody
    // else here (the old link down and no other slot IN_WORLD on the roster) nothing is sent - the row stays unannounced, and
    // AnnouncePass or the link-up re-announce sends it once another player holds its area.
    const bool othersHere = coop::PlayersPresent();

    // ONLY THE HOST ADOPTS. Option A has exactly one canonical world, and it is the host's; the
    // client's own population is suppressed at the leaf precisely so it can receive that one.
    //
    // Without this, `worldsync on` sent to a client would have BOTH sides adopt their own world
    // characters and send them to each other - each peer building the other's crowd on top of its
    // own, with no overlap between the two sets because the handles differ (T078/F265 measured only
    // 12 of ~110 shared). The result is roughly double population on both machines and worse parity
    // than doing nothing. Nothing in the command surface prevented that; the command is per-instance
    // and the tests only ever sent it to the host.
    //
    // Refused once, loudly, rather than silently no-oping: a run that sent this to the wrong
    // instance and saw nothing happen would look exactly like a broken sweep.
    // P3 (decision 23, T157/F474): the world is the host's (Option A) - the client adopts NONE of it. But with each player on
    // their own save, the client's OWN player squad exists only on the client, and nobody else can announce it: the client
    // sweeps for its player-faction characters only. Everything else below is unchanged.
    // decision 33 (2026-09-03, F513) replaces P3's player-only client: every game announces its player-faction characters AND the
    // world characters standing in areas it holds; the peer's mirrors are already excluded by FindSpawnedUid below.
    const bool isHost = net::SessionIsHost();
    if (!isHost && !g_refusedClient)
    {
        g_refusedClient = true;
        SW_DEVLOG("[ADOPT] sweep: player-faction characters + world characters in areas this game holds");
    }

    if (!PlausiblePtr(coop::GameWorldPtr())) return;
    /* M4 fold L3 (review 2026-09-29): no uid can be minted this tick - not WELCOMEd on this link, no uid seat / block yet, or the
       seat's counters spent with no free seat left. Counted ONCE here for the tick (uidNoSlotDeferred / uidNoBlockDeferred on the [LIFE] REPORT), and
       no character is searched for; a later tick retries. */
    /* M4 fold 2 (re-check L-A): a tick that cannot mint still walks the candidates - the orphan notes and the stand-in purge
       requests of pass 0 are not about minting - and stops only before the registration of `best` (below). */
    const bool uidMintable = coop::SpawnUidMintReady();
    GivenRemakeDrain();   /* T-1318 a4 fold 1 (review MEDIUM-2): last pass's re-made given bodies, before the list is read */
    TakenRemakeDrain();   /* T-1586 (F2573): last pass's re-made bodies of people another game runs, before the list is read */

    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    size_t n = all.size();
    if (n > 20000) return;   // same refusal bound the census uses - do not walk an implausible list

    // Our own viewpoint, so the sweep can take the nearest characters first. Falls back to no
    // ordering if we have nothing placed yet, which is the correct behaviour rather than an
    // arbitrary origin: at that point every character is equally (un)important.
    ::Character* ref = GetTarget();
    bool haveRef = PlausibleObject(ref);
    Ogre::Vector3 eye(0, 0, 0);
    if (haveRef) eye = ref->worldPosition();

    // PROBE-START: P021 - every 10 s: the viewpoint's own sector as the grid sees it (T209: the client refused in its OWN town?)
    {
        ++g_p21Ticks; static double lastEye = 0.0; const double nowE = (double)::GetTickCount() / 1000.0;
        if (haveRef && nowE - lastEye >= 10.0)
        {
            lastEye = nowE; const Sector se = SectorOf(eye.x, eye.z);
            SW_DEVLOG("[PROBE] EYESECTOR eye sector " + S((long long)se.x) + "," + S((long long)se.y) + " held=" + S((long long)HeldByOtherTS(se)) + " listSize=" + S((long long)n)
                     + " seen/spawned/guard/rule/radius=" + S(g_p21Seen) + "/" + S(g_p21Spawned) + "/" + S(g_p21Guard) + "/" + S(g_p21Rule) + "/" + S(g_p21Radius));
        }
    }
    // PROBE-END: P021
    std::map<const void*, int> standInByFaction;   /* area2 fold: faction pointer -> stand-in by record, for this sweep only */
    std::map<const void*, int> refusedThisTick;    /* mirror1 fold (review-mirror1 #3): registration refused this tick - not re-selected before the next */
    int done = 0;
    for (int pass = 0; pass < kAdoptPerTick; ++pass)
    {
        if (g_mode == kModeOnce && g_budget <= 0) break;

        // Pick the NEAREST un-adopted character, not the first one the iterator offers. Allocation
        // order is meaningless to a player; distance is not. If the sweep is interrupted or the
        // budget is small, what the peer has is the crowd the player is standing in.
        ::Character* best = 0;
        double bestD2 = 0.0;
        ::Character* bestOwn = 0;     /* the nearest of this game's own player-faction characters */
        ::Character* bestOther = 0;   /* the nearest other character */
        double bestOwnD2 = 0.0, bestOtherD2 = 0.0;
        ::Character* bestNext = 0;   /* T-1007 (J): the nearest unnumbered person of a 'number next' squad */
        double bestNextD2 = 0.0;
        bool nextScanFull = true;

        for (GameHashSet< ::Character*>::type::const_iterator it = all.begin();
             it != all.end(); ++it)
        {
            ::Character* c = *it;
            if (!PlausibleObject(c)) continue;
            if (!refusedThisTick.empty() && refusedThisTick.count((const void*)c) != 0) continue;   /* mirror1 fold #3 */
            ++g_p21Seen;   /* P021 */
            {
                const unsigned int su = FindSpawnedUid(c);
                if (su != 0)
                {
                    ++g_p21Spawned;
                    continue;   // already ours - includes everything adopted
                }
            }
                                                    // on previous ticks and our own spawns
            const bool candOwn = IsPlayerFaction(SweepFactionPod(c));   /* this game's own player faction (the engine's player flag) */
            /* T-1429 s17: a body waiting for its uid is not a candidate until an event of its squad (its record, a write of it, the writer
               register's answer) makes it due - it spends none of the passes (uidkeep::SweepSkip) */
            if (UidKeepSweepSkip((const void*)c, candOwn, pass == 0)) continue;

            /* inv7a-b (Read 2026-09-27): A STAND-IN COPY IS NEVER THIS GAME'S OWN. The purge's fallbacks can run before a woken
               stand-in squad's members exist; adopting such a copy announced it as ours, and the purge then took it for a live
               copy (known) and skipped it for good. The purge's own record test (the stand-in table is empty after a load). */
            {
                /* area2 fold (review-area2 LOW): a guarded faction read, and the record answer cached per faction pointer for this sweep */
                ::Faction* sf = SweepFactionPod(c);
                int standIn = 0;
                std::map<const void*, int>::const_iterator fc = standInByFaction.find((const void*)sf);
                if (fc != standInByFaction.end()) standIn = fc->second;
                else { standIn = (PlausibleObject(sf) && coopsp::IsStandInRecord(StandInRecordSlot(sf)) != 0) ? 1 : 0; standInByFaction[(const void*)sf] = standIn; }
                if (standIn != 0)
                {
                    if (pass == 0) { ++g_sweepStandInSkipped; StandinPurgeRequest((const void*)c); }
                    continue;
                }
            }
            // worldPosition dereferences the animation object (F205), so guard it the way the
            // census and roster do rather than trusting the character pointer alone.
            if (!PlausibleObject(*(void**)((char*)c + 0x448))) { ++g_p21Guard; continue; }
            Ogre::Vector3 p = c->worldPosition();
            /* T-1 B1 (owner 104): a non-player character in a squad is decided by its SQUAD position - the engine sleeps and
               wakes the squad whole by it (its leader's) - so both games put the whole squad on the same side. dp = the
               position that decides (the area rule, the orphan note and the adoption radius); p stays the character's own. */
            const bool sweepPlayerF = IsPlayerFaction(c->getOwnerFactionDirect());
            Ogre::Vector3 dp = p;
            if (!sweepPlayerF) { float sqx = 0, sqz = 0; if (SquadDecisionPos(c, &sqx, &sqz) == 1) { dp.x = sqx; dp.z = sqz; } }
            /* a rebuilt person of a CONTEXT platoon (built here for another game's announced squad; its people arrive by SPAWN) is not
               adopted: a body in it that is not a registered copy was rebuilt by this game's engine from the platoon's sleeping data, and
               adopting it would SPAWN a second copy of that game's person under a fresh uid. Noted for the orphan clean-up; the refused
               wake's drop (store.cpp detour_activate) removes the platoon. T-1229 (run T1944 A 597.915): except a TAKE-BACK - the
               platoon's last sleep here held only people this game runs (coopsquad::ContextSweepAdopt; the wake rule's own fact): its
               rebuilt people are this game's and go on to the rules below. */
            if (!sweepPlayerF)
            {
                SquadView csv;
                int ctxAns = coopsquad::kCtxSweepGo;
                if (ReadSquadOf(c, &csv) == 1 && IsContextPlatoon(csv.platoon) == 1)
                {
                    int sc = 0, sk = 0, sm = 0;
                    const int held = StoreCtxSleptCounts(csv.platoon, &sc, &sk, &sm);
                    ctxAns = coopsquad::ContextSweepAdopt(1, held, sc, sk, sm);
                    if (ctxAns == coopsquad::kCtxSweepTakeBack)
                    {   /* T-1318 design 1: the sleep counts are from before the release and never updated - a take-back of a squad the squad
                           index has people of given (HandoffSquadHasGiven) is refused: the given people are another game's */
                        void* gf = 0; std::string gid;
                        const int gave = (SquadKeyOf(c, &gf, &gid) && HandoffSquadHasGiven(gf, gid) != 0) ? 1 : 0;
                        ctxAns = coopsquad::ContextTakeBackAfterGive(ctxAns, gave);
                        if (ctxAns == coopsquad::kCtxSweepRefuse && pass == 0)
                        {
                            ++g_contextTakeBackRefused;
                            if (g_contextTakeBackRefusedLogged < 8)
                            {
                                ++g_contextTakeBackRefusedLogged;
                                SW_DEVLOG("[ADOPT] sweep: context take-back REFUSED - squad id='" + gid + "' has people given to another game in the squad index; its rebuilt person is noted for the orphan clean-up (contextTakeBackRefused="
                                         + S(g_contextTakeBackRefused) + "; the first 8 logged)");
                            }
                        }
                    }
                    if (ctxAns == coopsquad::kCtxSweepTakeBack && pass == 0)
                    {
                        ++g_sweepContextTakeBack;
                        if (g_sweepContextTakeBackLogged.size() < 32 && g_sweepContextTakeBackLogged.count((const void*)csv.platoon) == 0)
                        {
                            g_sweepContextTakeBackLogged[(const void*)csv.platoon] = 1;
                            const Sector ts = SectorOf(dp.x, dp.z);
                            void* tf = 0; std::string tid; if (!SquadKeyOf(c, &tf, &tid)) tid = "?";
                            char tp[32]; std::sprintf(tp, "%p", csv.platoon);
                            SW_DEVLOG("[ADOPT] sweep: context platoon " + std::string(tp) + " id='" + tid + "' (sector " + S((long long)ts.x) + "," + S((long long)ts.y)
                                     + ") - its last sleep here held only this game's people (chars=" + S((long long)sc) + " known=" + S((long long)sk) + " mine=" + S((long long)sm)
                                     + "): a take-back, its rebuilt people go on to adoption (sweepContextTakeBack=" + S(g_sweepContextTakeBack) + "; one line per platoon, the first 32)");
                        }
                    }
                }
                if (ctxAns == coopsquad::kCtxSweepRefuse)
                {
                    if (pass == 0)
                    {
                        ++g_sweepContextSkipped;
                        if (g_sweepContextLogged < 8)
                        {
                            ++g_sweepContextLogged;
                            const Sector cs = SectorOf(dp.x, dp.z);
                            SW_DEVLOG("[ADOPT] sweep: NOT adopted - a rebuilt person of a context platoon (another game's squad, sector " + S((long long)cs.x) + "," + S((long long)cs.y)
                                     + "); noted for the orphan clean-up (sweepContextSkipped=" + S(g_sweepContextSkipped) + "; the first 8 logged)");
                        }
                        OrphanNote((void*)c, dp.x, dp.z);
                    }
                    continue;
                }
            }
            /* a person of a save copy whose wake was refused beside this game's live copy of the same squad (store.cpp detour_activate) is
               never adopted: the live copy runs that person, and adopting this body would announce a second one under a fresh uid. The
               removal on the next tick destroys the copy with its people. */
            if (!sweepPlayerF)
            {
                SquadView dsv;
                if (ReadSquadOf(c, &dsv) == 1 && StoreIsWakeDup(dsv.platoon) == 1)
                {
                    if (pass == 0)
                    {
                        ++g_sweepWakeDupSkipped;
                        if (g_sweepWakeDupLogged < 8)
                        {
                            ++g_sweepWakeDupLogged;
                            SW_DEVLOG("[ADOPT] sweep: NOT adopted - a person of a refused duplicate wake (a save copy woken beside this game's live copy of the squad); left to its removal (sweepWakeDupSkipped="
                                     + S(g_sweepWakeDupSkipped) + "; the first 8 logged)");
                        }
                    }
                    continue;
                }
            }
            /* T-1084 step 3: a person of a save's group held PENDING (store.cpp ArWakeDecide / ArFirstSight: its area's records are not all
               here yet, so whether the group is a double is not known) is not adopted until the group is settled (counted on the store
               REPORT's arPend[peopleSkipped]). The sweep runs every 6 ticks and DeathWatchTick every 118, so a group loaded awake is often
               first seen here: StoreArHoldPeople decides it before any of its people can be adopted. */
            if (!sweepPlayerF)
            {
                SquadView psv;
                if (ReadSquadOf(c, &psv) == 1 && StoreArHoldPeople(psv.platoon) == 1) continue;
            }
            /* T-1318 fold 2 (re-check B1; T2316 Western Hive_13: OPEN 441.201, adopted here 441.203, ACK 441.240, offered again 443.542): a
               rebuilt person of a squad whose hand-over is OPEN here (an offer sent, no ACK or refusal yet - HandoffSquadOpen: the RELEASE
               batch or an open record, the asleep road; an XFER flight, the awake road) is not adopted and not noted for the orphan
               clean-up: the answer decides. Accepted - the given rule below skips it; refused, timed out or the candidate gone - a later
               pass adopts it as this game's. */
            if (!sweepPlayerF && HandoffOpenAny() != 0)
            {
                void* of = 0; std::string oid;
                if (SquadKeyOf(c, &of, &oid) && HandoffSquadOpen(of, oid) != 0)
                {
                    if (pass == 0)
                    {
                        ++g_sweepOpenSkipped;
                        if (g_sweepOpenLogged < 8)
                        {
                            ++g_sweepOpenLogged;
                            SW_DEVLOG("[ADOPT] sweep: NOT adopted yet - a rebuilt person of squad id='" + oid + "', whose hand-over to another game is open (no answer yet); the answer decides (sweepOpenSkipped="
                                     + S(g_sweepOpenSkipped) + "; the first 8 logged)");
                        }
                    }
                    continue;
                }
            }
            /* M7a3f3 T-425 [m7a3f3-ws3], T-1318 design 1: a rebuilt person of a squad this game HANDED to another game (its own world data
               still holds the squad; a walk-back, a wake or an in-ring put-away re-creates it) is never adopted here, whoever holds the
               area - adopting it SPAWNed a fresh uid to the other game, which then showed two (T735, T2279). Noted for the orphan clean-up
               instead. The squad's index entry is cleared only by events (the runner's withdrawal, the player gone, a take-back).
               T-1318 fold 1 (review F2): "handed over" is asked person by person too - the squad wholly given, or THIS person given (its own
               hand is a given entry of its squad, HandoffPersonGiven), so a squad given in part (a wake the given test let through, an
               off-thread wake, a failed read mark) never has its given people adopted here again; its people kept here are not given and go
               on to the rules below. */
            if (!sweepPlayerF && (HandedOverAny() || HandedOverLeftBehindAny()))   /* M7a3f4 [m7a3f4-ws0] */
            {
                void* hf = 0; std::string hid;
                const bool hkey = SquadKeyOf(c, &hf, &hid);
                if (hkey)
                {   /* T-1318 a4 fold 1 (review LOW-1): its awake engine squad - a member of the same never-slept squad its held put-aways came from is no re-wake */
                    SquadView rsv;
                    HandedOverLeftBehindRebuilt(hf, hid, ReadSquadOf(c, &rsv) == 1 ? (const void*)rsv.ap : 0);   /* M7a3f4 [m7a3f4-ws1]: a left-behind person of the squad is live here again - its note (and mark) go */
                }
                const int hWhole = (hkey && HandedOverHas(hf, hid)) ? 1 : 0;
                /* T-1318 attempt 4 (owner 1626, design A, site 9): the person's own hand decides for a wholly given squad too - a re-made body
                   whose hand is not given (never numbered, so never given) is numbered here and the gap closes (coopsquad::SweepGivenPerson) */
                const int hPerson = (hkey && HandoffSquadHasGiven(hf, hid) != 0) ? HandoffPersonGiven(hf, hid, (const void*)c) : 0;
                if (hPerson < 0 && pass == 0) ++g_sweepGivenHandUnread;
                if (hWhole != 0 && hPerson == 0 && pass == 0)
                {
                    ++g_sweepWholeNotGiven;
                    if (g_sweepWholeNotGivenLogged < 20)
                    {
                        ++g_sweepWholeNotGivenLogged;
                        SW_DEVLOG("[ADOPT] sweep: a rebuilt person of squad id='" + hid + "', which the index calls wholly given, whose own hand is NOT given - this game's own: the sweep's rules decide it (sweepGivenPerson wholeNotGiven="
                                  + S(g_sweepWholeNotGiven) + "; the first 20)");
                    }
                }
                if (coopsquad::SweepGivenPerson(hWhole, hPerson) == 1)
                {
                    const Sector hs = SectorOf(dp.x, dp.z);
                    const int hact = coopsquad::HandedOverSweepAction(1);
                    if (hWhole == 0 && pass == 0) ++g_sweepGivenPersonSkipped;
                    if (hact == coopsquad::kHoSweepSkip)
                    {
                        if (pass == 0)
                        {
                            ++g_sweepHandedOverSkipped;
                            if (g_sweepHandedOverLogged < 8)
                            {
                                ++g_sweepHandedOverLogged;
                                SW_DEVLOG("[ADOPT] sweep: NOT adopted - a rebuilt person of squad id='" + hid + "', which this game handed to another game (sector "
                                         + S((long long)hs.x) + "," + S((long long)hs.y) + "); noted for the orphan clean-up (sweepHandedOverSkipped=" + S(g_sweepHandedOverSkipped) + "; the first 8 logged)");
                            }
                            /* T-1318 a4 fold 1 (review MEDIUM-2): its own hand given and its squad woken here with given people - removed next sweep */
                            if (coopsquad::GivenRemakeRemove(hPerson, HandoffWokeWithGiven(hf, hid)) == 1)
                            {
                                if (g_givenRemakeQ.size() < 4096 && g_givenRemakeQ.insert((const void*)c).second) ++g_givenRemakeQueued;
                            }
                            else OrphanNote((void*)c, dp.x, dp.z);
                        }
                        continue;
                    }
                }
            }
            /* T-1586 (F2573, T3449 uid 279, T3446 / T3449 B's minted 1112-1114 and 1134): a body this game's engine re-made of a person another
               game runs - the uid its squad's record lists for it is run by another game (a TAKEN or a SPAWN released it here) and the
               runner's copy of the same person is live here (spawn.cpp TakenRemakeCheck, recbuild::TakenRemakeDecide) - is never adopted,
               minted a new uid or noted for the orphan clean-up, in any area: queued by pass 0 and removed at the next sweep
               (TakenRemakeDrain). Asked after the hand-over test above (its index note of the re-wake is made first) and before the area
               rule and the adoption (AdoptExisting's one caller is this sweep), so one test covers both: the body refused in an area another
               game holds and the body the adoption would mint. A player's character, or a body not the copy's person, is kept (counted once a
               world) and goes on to the rules below. */
            if (!sweepPlayerF)
            {
                if (pass == 0 && g_takenRemakeQ.count((const void*)c) == 0)
                {
                    unsigned int tu = 0; void* tplat = 0; std::string twid, tname;
                    const int thow = TakenRemakeCheck(c, &tu, &tplat, &twid, &tname);
                    if (thow == recbuild::kWakeSecondBody) { if (g_takenRemakeQ.size() < 4096) { g_takenRemakeQ[(const void*)c] = tu; ++g_takenRemakeQueued; } }
                    else if ((thow == recbuild::kWakePlayerKept || thow == recbuild::kWakeReusedUid || thow == recbuild::kWakeCopyDoomed) && g_takenRemakeKeptSeen.size() < 65536 && g_takenRemakeKeptSeen.insert((const void*)c).second)
                    {
                        if (thow == recbuild::kWakePlayerKept) ++g_takenRemakePlayerKept; else if (thow == recbuild::kWakeCopyDoomed) ++g_takenRemakeCopyDoomed; else ++g_takenRemakeReused;
                        if (g_takenRemakeLogged < 64)
                        {
                            ++g_takenRemakeLogged;
                            DebugLog("[SWEEP] a body listed as uid=" + S((long long)tu) + " (" + tname + ", squad " + (twid.empty() ? std::string("?") : twid) + "), a uid another game runs whose copy is here, KEPT - "
                                     + (thow == recbuild::kWakePlayerKept ? "a player's character (or its class did not read)" : thow == recbuild::kWakeCopyDoomed ? "the copy's removal is under way (its destroy accepted)" : "not the copy's person (template or name differs or did not read)")
                                     + "; the sweep's rules decide it (takenRemake playerKept=" + S(g_takenRemakePlayerKept) + " reusedUid=" + S(g_takenRemakeReused) + "; the first 64 logged)");
                        }
                    }
                }
                if (!g_takenRemakeQ.empty() && g_takenRemakeQ.count((const void*)c) != 0) continue;
            }
            /* T-1552 (F2517, run T3378 Starving Bandits_6: 7 people refused here and removed by the orphan clean-up after this game's relaunch
               made it the squad's registered writer): a person of a squad this game is the world server's registered writer of is adopted
               even in an area another game holds - this game runs that squad; it moves to the holder only through the ordinary hand-over
               (the forced XFER when this game's engine stops keeping it, or the RELEASE at its put-away). The writer fact is read each tick,
               so a person refused before the grant arrived is adopted at the first sweep after it. */
            const bool sweepAreaMine = sweepPlayerF || AnnounceAreaMine(dp.x, dp.z, pass == 0);
            int sweepWriterKeep = 0;
            if (!sweepAreaMine)
            {
                const int wHeld = HeldByOtherTS(SectorOf(dp.x, dp.z));
                SquadView wsv;
                const int wRead = (wHeld == 1 && ReadSquadOf(c, &wsv) == 1) ? 1 : 0;
                const int wWriter = wRead == 1 ? StoreSquadWriterHere(wsv.platoon) : 0;
                if (wRead == 1 && wWriter == 0 && pass == 0) StoreSquadWriterAsk(wsv.platoon);   /* T-1552: not known as the writer - a RUNS take when this game runs the squad (T-1586 T3462: by its people's uids, or by its own list after this wake's refused ask), else the ask 'am I still the registered writer?' (store.cpp SwSweepRunsTake / SwAskSend: once per wake); the answer is read here live */
                const int wFree = wWriter == 1 ? UidKeepListedFreeHere(c) : 0;
                sweepWriterKeep = coopor::WriterKeepsInOtherArea(wHeld, wWriter, wFree);
                if (wWriter == 1 && wFree == 0 && pass == 0 && g_sweepWriterBusySeen.size() < 65536 && g_sweepWriterBusySeen.insert((const void*)c).second) ++g_sweepWriterBusy;
                if (sweepWriterKeep != 0 && pass == 0 && g_sweepWriterKeptSeen.size() < 65536 && g_sweepWriterKeptSeen.insert((const void*)c).second)
                {
                    ++g_sweepWriterKept;
                    const std::string wid = StoreWorldIdOf(wsv.platoon);
                    if (g_sweepWriterKeptLogged.size() < 16 && g_sweepWriterKeptLogged.insert(wid).second)
                    {
                        const Sector ws = SectorOf(dp.x, dp.z);
                        SW_DEVLOG("[SWEEP] kept for its squad's writer: squad=" + wid + " area=" + S((long long)ws.x) + "," + S((long long)ws.y) + " held by another game - this game is the squad's registered writer, so it adopts the person; the squad goes to the holder only by the ordinary hand-over (sweepWriterKept=" + S(g_sweepWriterKept) + "; one line per squad, the first 16)");
                    }
                }
                /* T-1586 (T3452): its own squad's record lists nothing for it and another squad's record here, which this game is the
                   registered writer of, lists its handle free here (spawn.cpp UidKeepElseWriterHere) - a person this game put to sleep,
                   put by the engine alone in a new squad at the wake: adopted as that writer's person (the adoption takes the listed uid) */
                if (sweepWriterKeep == 0 && wRead == 1 && wWriter != 1 && UidKeepElseWriterHere(c) == 1) sweepWriterKeep = coopor::WriterKeepsInOtherArea(wHeld, 1, 1);
            }
            if (!sweepAreaMine && sweepWriterKeep == 0)
            {
                ++g_p21Rule;
                // PROBE-START: P021 - the first 8 refusals: where, and what the grid says
                if (g_p21Logged < 8)
                {
                    ++g_p21Logged; const Sector sc = SectorOf(dp.x, dp.z);
                    SW_DEVLOG("[PROBE] EYESECTOR refused: sector " + S((long long)sc.x) + "," + S((long long)sc.y) + " held=" + S((long long)HeldByOtherTS(sc))
                             + " isHost=" + S((long long)(isHost ? 1 : 0)) + " pos=" + S((long long)dp.x) + "," + S((long long)dp.z));
                }
                // PROBE-END: P021
                /* orphan1 (decision 37): unregistered (FindSpawnedUid == 0 above), not player-faction, and in an area ANOTHER
                   game holds - created here while unlinked, and nobody will announce it. Noted for OrphanPurgeTick. */
                if (pass == 0 && HeldByOtherTS(SectorOf(dp.x, dp.z)) == 1) OrphanNote((void*)c, dp.x, dp.z);
                continue;   // decision 33
            }
            /* own characters first (coopuid::SweepPick): after a world load each is uid 0 until the sweep reaches it, and a death
               in that window is dropped; among each kind the nearest goes first */
            if (!haveRef)
            {
                if (candOwn) { bestOwn = c; nextScanFull = false; break; }
                if (bestNext == 0 && SweepNumberNextHas(c) != 0) bestNext = c;   /* T-1007 (J) */
                if (bestOther == 0) bestOther = c;
                continue;
            }
            double dx = dp.x - eye.x, dz = dp.z - eye.z;   /* T-1 B1: the deciding position */
            double d2 = dx * dx + dz * dz;
            // Outside the radius: not adopted, and counted so the omission is a NUMBER rather than
            // a silence. A world we deliberately do not replicate must say how much it left out.
            if (g_adoptRadius > 0.0f && d2 > (double)g_adoptRadius * (double)g_adoptRadius) { ++g_p21Radius; continue; }   /* P021 */
            if (!candOwn && SweepNumberNextHas(c) != 0 && (bestNext == 0 || d2 < bestNextD2)) { bestNext = c; bestNextD2 = d2; }   /* T-1007 (J) */
            if (candOwn) { if (bestOwn == 0 || d2 < bestOwnD2) { bestOwn = c; bestOwnD2 = d2; } }
            else if (bestOther == 0 || d2 < bestOtherD2) { bestOther = c; bestOtherD2 = d2; }
        }
        SweepNumberNextScanEnd(nextScanFull);   /* T-1007 (J) */
        const int pick = coopuid::SweepPick(bestOwn != 0 ? 1 : 0, bestOther != 0 ? 1 : 0);
        const bool bestIsOwn = (pick == coopuid::kSweepPickOwn);
        if (pick == coopuid::kSweepPickOwn) { best = bestOwn; bestD2 = bestOwnD2; }
        else if (pick == coopuid::kSweepPickOther) { best = bestOther; bestD2 = bestOtherD2; }
        if (pick == coopuid::kSweepPickOther && bestNext != 0) { best = bestNext; bestD2 = bestNextD2; }   /* T-1007 (J): a 'number next' squad before any other world character */
        if (best == 0)
        {
            /* once per world load, the first time the sweep finds nothing left to adopt: how many characters it adopted, own and world */
            if (coopuid::SweepLoadLineDue(g_sweepOwnThisLoad + g_sweepWorldThisLoad, g_sweepLoadLogged ? 1 : 0) == 1)
            {
                g_sweepLoadLogged = true;
                DebugLog("[WORLDSYNC] sweep: this world load's characters adopted - own " + S(g_sweepOwnThisLoad) + ", world " + S(g_sweepWorldThisLoad)
                         + " (another player in this world: " + std::string(othersHere ? "yes" : "no") + "; sweepAdopted[own,world]=" + S(g_sweepOwnAdopted)
                         + "," + S(g_sweepWorldAdopted) + "; once per world load, when nothing is left to adopt)");
            }
            // Recount what the radius excluded, so `skippedTooFar` reflects the world as it is now
            // rather than accumulating across passes.
            if (g_adoptRadius > 0.0f && haveRef)
            {
                long long tooFar = 0;
                for (GameHashSet< ::Character*>::type::const_iterator it2 = all.begin();
                     it2 != all.end(); ++it2)
                {
                    ::Character* c2 = *it2;
                    if (!PlausibleObject(c2) || FindSpawnedUid(c2) != 0) continue;
                    if (!PlausibleObject(*(void**)((char*)c2 + 0x448))) continue;
                    Ogre::Vector3 p2 = c2->worldPosition();
                    const bool p2Player = IsPlayerFaction(c2->getOwnerFactionDirect());
                    if (!p2Player) { float sqx = 0, sqz = 0; if (SquadDecisionPos(c2, &sqx, &sqz) == 1) { p2.x = sqx; p2.z = sqz; } }   /* T-1 B1: the squad position decides */
                    if (!p2Player && !AnnounceAreaMine(p2.x, p2.z, false)) continue;   // decision 33
                    double ddx = p2.x - eye.x, ddz = p2.z - eye.z;
                    if (ddx * ddx + ddz * ddz > (double)g_adoptRadius * (double)g_adoptRadius) ++tooFar;
                }
                g_skippedTooFar = tooFar;
            }
            /* T-1508 fold: the load gap closes at the first pass with nothing left while a world is up and no load runs; the SPAWNs held in
               it are asked again (each such pass, while any is held - a body that waited for its uid has either taken it or minted its own) */
            if (uidkeep::LoadGapCloses(EngineWritesBlocked() ? 0 : 1, 1, g_loadGapClosed ? 1 : 0) == 1)
            {
                g_loadGapClosed = true; ++g_loadGapCloses;
                static swlogbudget::Gate s_qGapClosed;
                SW_RATELOG(s_qGapClosed, "[WORLDSYNC] load gap closed", 0, 0, "[WORLDSYNC] load gap closed: a world is up, no load runs and this sweep found nothing left to adopt (own "
                           + S(g_sweepOwnThisLoad) + ", world " + S(g_sweepWorldThisLoad) + " this load) - another game's SPAWN may release a person this game ran once (loadGapCloses=" + S(g_loadGapCloses) + ")");
            }
            if (g_loadGapClosed) net::UidKeepHeldSpawnRetry();
            // Nothing left. Say so ONCE - a sweep that has finished and one that never started
            // look identical in a log otherwise, and this runs every tick.
            if (!g_sweepComplete)
            {
                g_sweepComplete = true;
                SW_DEVLOG("[ADOPT] sweep complete - no un-adopted characters remain. adopted="
                         + S(g_adopted));
            }
            return;
        }

        if (!uidMintable) return;   /* M4 fold 2 (L-A): no uid this tick - `best` is not registered; a later tick retries */

        // Read everything the spawn path needs BEFORE minting a uid. A character that cannot
        // supply a template or a faction must not consume a uid or a mirror slot - the peer could
        // not build it anyway, and a half-registered character would stream position updates for
        // an object that does not exist on the other side.
        GameData* gd = best->getRecordDirect();
        if (!PlausibleObject(gd)) { ++g_noTemplate; ++g_unreadable; continue; }
        std::string templateName = gd->name;
        if (templateName.empty()) { ++g_noTemplate; continue; }

        Faction* f = best->getOwnerFactionDirect();
        if (!PlausibleObject(f)) { ++g_noFaction; continue; }
        std::string factionName = WireFactionName(f, true);   // P3: "@player:<name>" for our own player faction

        if (!PlausibleObject(*(void**)((char*)best + 0x448))) { ++g_unreadable; continue; }
        Ogre::Vector3 pos = best->worldPosition();
        FallenPlaceNow(best, &pos);

        bool tablesFull = false, noUid = false;
        unsigned int uid = AdoptExisting(best, &tablesFull, &noUid);
        /* M4 (owner 203, 2026-09-29): no uid could be minted - this game has no notebook slot yet, or its counter is spent
           (both counted in AllocateUid). No other character can be adopted this tick either; `best` is not marked, the sweep
           is not called complete, and a later tick retries it. */
        if (uid == 0 && noUid) return;
        if (uid == 0 && !tablesFull && UidKeepNotYet(best)) { refusedThisTick[(const void*)best] = 1; continue; }   /* T-1552 T3294: its destroy accepted, or its squad does not read - not picked again this tick (it would take every pass); met again at the next */
        if (uid == 0 && !tablesFull && UidKeepWaitedOn(best)) continue;   /* T-1429 s17: waits for an event - its row is not due, so the candidate scan skips it until one comes */
        if (uid == 0 && !tablesFull)
        {
            // "Already ours", or a retired entry that was restored because the character came back.
            // Ordinary - skip it and carry on. Conflating this with a table-full refusal is what let
            // one region stream-out shut the sweep off for a session with a false reason.
            ++g_skippedOurs;
            continue;
        }
        if (uid == 0)
        {
            // AdoptExisting returns 0 for two different reasons and they need different responses:
            // "already ours" is ordinary (skipped above), and a registration REFUSAL is handled here.
            // mirror1 fold (review-mirror1 #3): a refusal used to switch world adoption OFF for the session,
            // on the premise that full stays full - which mirror1 made false (rows are released). Now the
            // character is skipped (counted) and adoption goes on. coopuid::SweepRefusalAction: no free row
            // -> end THIS tick (nothing else can register before a row frees; the next tick retries); a free
            // row (refused for another reason) -> skip only this character for the rest of the tick, so the
            // same character is not re-selected pass after pass.
            ++g_registerFailed;
            const int hasRoom = UidTableHasRoom() ? 1 : 0;
            if (coopuid::LogRefusal(g_registerFailed))
                ErrorLog("[ADOPT] adoption REFUSED for one character ("
                         + std::string(hasRoom ? "registration did not take" : "uid table full")
                         + ") - skipped; adoption continues and retries it on a later tick. registerFailed="
                         + S(g_registerFailed) + " adopted=" + S(g_adopted)
                         + ". Logged for the first 5 and every 100th refusal.");
            if (coopuid::SweepRefusalAction(hasRoom) == coopuid::kSweepEndTick) return;
            refusedThisTick[(const void*)best] = 1;
            continue;
        }

        const int takenPrev = net::TakenPrevRunnerSlot(uid);   /* T-1586: the runner this game's records named before this adoption (a session-link owner too) - told TAKEN below */
        net::SetLocalOwner(uid, "sweep");
        net::SessionTakenAtAdopt(uid, takenPrev, UidKeepAdoptedListed(uid) ? 1 : 0);   /* T-1586: that game's claim ends now that this game has the body */
        coop::LeadNoteUidGiven(best);   /* T-1442 step 6 fix a: a formal leader's uid - its squad announced the next frame (handoff.cpp) */
        g_sweepAdoptGen[uid] = StoreWorldGenNow();   /* inv7e2 fold: picked up by THIS game's sweep from its own world - stamped with the world-load generation */

        // keepContainer = true: F103/T029 measured the null-container variant running away. The
        // world character already belongs to a real squad on this side, and the peer builds its
        // own copy into one - matching the behaviour hand-spawned characters have always had.
        // keepContainer = FALSE for world population, and the reason is a user-visible defect.
        //
        // `CreateAt` resolves the container as the WATCHED PLAYER'S PLATOON (`ref->getSquad()`),
        // so `keepContainer=true` puts every adopted world character into the client player's own
        // SQUAD. The user saw it directly: "the client having characters added ... they're also
        // populating the client's squad list." A Dust Bandit is not in your squad; a UI that says
        // it is, is wrong.
        //
        // `true` was inherited from the hand-spawn path, where it is correct - those spawns are
        // deliberately squadmates. For world population it never was. F103/T029's warning about the
        // container-less variant wandering 6,296 units applies to an UNDRIVEN spawn; these are
        // adopted as suppressed puppets and driven every tick, and the drift they do show is
        // already explained by adoption distance (F294), not by their container.
        const bool slotHeld = coopslot::WireLacksSlot(factionName);   /* stand1 fold (review-stand1 1d): my faction has no slot yet - HELD: the row stays unannounced and is re-sent on release */
        if (slotHeld) coop::NoteHeldForSlot();
        int spawnWhy = 0;
        const bool peerHolds = othersHere && !slotHeld && AnnounceHeldByOther(best, pos, &spawnWhy);   // M-A step 2: announce only into a sector the peer holds; nothing with nobody else here
        // PROBE-START: P166
#ifdef SW_DEV_BUILD
        P166Note(kP166Spawn, best, uid, pos, peerHolds ? kP166DecSpawn : kP166DecWithheld, spawnWhy);
#endif
        // PROBE-END: P166
        if (!peerHolds) { g_announced[uid] = 0; ++g_withheld; }
        else SendContextFor(uid, best);   // M-B / P064: the context travels with the announcement (same reliable channel)
        if (peerHolds && !net::SendSpawn(uid, templateName, pos.x, pos.y, pos.z, factionName, false, best))
        {
            ++g_sendFailed;
            // The uid stays allocated and the character stays registered. Un-registering here
            // would leave the character adoptable again next tick and produce an unbounded retry
            // loop against a link that is down; the send failure is counted instead and the
            // character simply has no counterpart until something re-sends.
        }

        // The appearance roll cannot ride the SPAWN (F156/F157) - it has not settled yet for a
        // fresh spawn. For an ADOPTED character it settled long ago, but the same watcher is used
        // rather than a second path: one mechanism, already measured 4/4 on sex, mesh, hair and
        // height, is worth more than a shortcut that is probably fine.
        if (peerHolds) { WatchLocalRoll(uid); g_announced[uid] = 1; PushStateIfDown(uid, best); }

        // Record the row for P034. Capture failure is counted rather than ignored: a character we
        // cannot handle-check is a character this probe is BLIND to, and a blind spot that reads as
        // "no problem found" is the failure mode this project keeps re-learning.
        TrackForLiveness(uid, best, true);   // the sweep: adopted from OUR world - the authorship record (F494)
        TraderSpawnNoteAdopted(uid, best);   /* T-1416 TEST-ONLY: the traderspawn squad form's member got its uid (pointer compare only) */

        ++g_adopted;
        ++done;
        if (bestIsOwn) { ++g_sweepOwnAdopted; ++g_sweepOwnThisLoad; } else { ++g_sweepWorldAdopted; ++g_sweepWorldThisLoad; }
        if (g_mode == kModeOnce) --g_budget;

        SW_DEVLOG("[ADOPT] adopted uid=" + S(uid) + " '" + templateName + "' fac='" + factionName
                 + "' pos=" + F1(pos.x) + "," + F1(pos.y) + "," + F1(pos.z)
                 + " distXZ=" + (haveRef ? F1((float)std::sqrt(bestD2)) : std::string("n/a")));
    }
}

// P034. Validates a few adopted rows per call, round-robin, on the main thread. Cheap by design:
// the engine's registry lookup and a pointer compare, a handful of rows at a time.
// F318 - **P034 EXISTED ONLY ON THE ADOPTING SIDE, AND THAT IS WHY THE CLIENT DIED.**
//
// T087, from the two logs side by side, and it is not subtle:
//
//   HOST   A:  rows=103  validated=211833  stalePointers=5  unresolvable=3873  retired=10
//   CLIENT B:  rows=0    validated=0       stalePointers=0  unresolvable=0     retired=0
//
// while B's own `[LIFE] REPORT spawned=62`. **The client held 62 engine-owned character pointers and
// nothing ever asked whether any of them was still alive**, because rows were only ever recorded by
// the host's adoption sweep. `MirrorRetire` is reachable exclusively from the validator below, so
// on the client no pointer could ever be retired, and `FindSpawned` could never refuse one.
//
// B then crashed inside `ApplyRemoteHit` on its 44th inbound HIT - the `[net] <- HIT` line printed
// and the `[HIT]` line that follows it in all 43 previous hits never did.
//
// F278 wrote this hazard down for characters *we adopt*. The same hazard applies to characters *we
// create on instruction from the authority*: once created they are ordinary world objects, and the
// engine's region streaming can destroy them whenever it likes. Being the one who asked for a
// character to exist confers no control over when it stops existing.
//
// So registration is now its own function and BOTH sides call it. Nothing about the validator
// changes - it was already correct and already measured; it was simply never given anything to
// look at on one of the two machines.
/* T-1586 re-check F2: the authored mark of uid's CURRENT liveness row for obj (not superseded - a re-registration sets the older rows
   permanent): true = this game's own world gave it (the sweep, the twin road), false = a copy built from a SPAWN, or no such row. MAIN THREAD. */
bool LivenessAuthoredBody(unsigned int uid, const void* obj)
{
    if (uid == 0 || obj == 0) return false;
    for (int i = 0; i < g_adoptedCount; ++i)
        if (g_adoptedRows[i].uid == uid && !g_adoptedRows[i].permanent && g_adoptedRows[i].obj == obj) return g_adoptedRows[i].authored;
    return false;
}
void TrackForLiveness(unsigned int uid, ::Character* obj, bool authored)
{
    if (obj == 0) return;
    // Capture failure is counted rather than ignored: a character we cannot handle-check is one
    // this probe is BLIND to, and a blind spot that reads as "no problem found" is the failure mode
    // this project keeps re-learning.
    /* stale1: every older row of this uid describes an earlier registration - set it aside, so that object's address (or
       the same address with an older handle: review-stale1 1, a re-SPAWN at a reused address) can never be read as this
       uid going stale. The first such row is reused for the new registration, so re-SPAWNs do not fill the table
       (review-stale1 4). */
    int reuse = -1;
    for (int i = 0; i < g_adoptedCount; ++i)
        if (g_adoptedRows[i].uid == uid)
        {
            if (!g_adoptedRows[i].permanent) { g_adoptedRows[i].permanent = true; ++g_rowsSuperseded; }
            if (reuse < 0) reuse = i;
        }
    /* mirror1 (crash T487): a full table reuses a SETTLED row (permanent - superseded, or proven to hold another object;
       ValidateAdopted and WithdrawReloadedCopy skip those). Before this a full table returned SILENTLY and every later
       character went without a liveness check. What is still refused is counted. */
    if (reuse < 0 && g_adoptedCount >= kMaxAdopted)
        for (int i = 0; i < g_adoptedCount; ++i)
            if (g_adoptedRows[i].permanent) { reuse = i; ++g_livenessRowsReused; break; }
    if (reuse < 0 && g_adoptedCount >= kMaxAdopted) { ++g_livenessFull; return; }
    Adopted& row = (reuse >= 0) ? g_adoptedRows[reuse] : g_adoptedRows[g_adoptedCount++];
    row.uid = uid; row.obj = obj; row.retired = false; row.permanent = false; row.authored = authored;
    if (!CaptureObjId(obj, &row.id)) { ++g_noHandle; row.id.index = row.id.serial = 0; }
}

/* F337 retires the uid when the mark is declined - right when this row IS the uid's object, wrong when the uid was
   registered again with another object (stale1). A RAW registry compare (review-stale1 3: FindSpawned answers 0 for a
   temporarily retired new object): the uid is retired only when the registry has no object for it or still names this
   row's. MAIN THREAD. */
static void RetireStaleUidIfThisRow(const Adopted& row)
{
    const void* current = SpawnedRawObject(row.uid);
    if (current != 0 && current != row.obj)
    {
        ++g_staleUidSpared;
        char b[96];
        std::sprintf(b, " %p - the uid now names another object %p", row.obj, current);
        SW_DEVLOG("[WITHDRAW] uid=" + S(row.uid) + " stale row for an OLD object" + std::string(b) + ", so the uid is NOT retired (stale1).");
        return;
    }
    RetireStaleUid(row.uid);
}

/* T-758 - CreateAt's factory has just built a body at `obj`, an address a row of `oldUid` still holds: that row's object was freed
   without the destroy hook and the address reused.  P034's STALE POINTER CONFIRMED step for that address: every current liveness
   row of oldUid at obj is settled (permanent; retired with its withdrawal noted if it was not already), the mirror row is marked
   destroyed under oldUid (F334, F336), and oldUid is retired as F337 retires a uid whose address went to another uid - unless the
   registry names another object for oldUid (stale1), then it is spared.  Returns 1 retired, 0 spared.  MAIN THREAD (the pump). */
int WorldsyncRetireReusedAddress(const void* obj, unsigned int oldUid)
{
    if (obj == 0 || oldUid == 0) return 0;
    /* the registry naming another object for oldUid means oldUid lives on there: its rows at this address are settled, but no
       withdrawal is queued for it and nothing about it is forgotten */
    const void* current = SpawnedRawObject(oldUid);
    const bool spared = current != 0 && current != obj;
    for (int i = 0; i < g_adoptedCount; ++i)
    {
        Adopted& row = g_adoptedRows[i];
        if (row.obj != obj || row.uid != oldUid || row.permanent) continue;
        row.permanent = true;
        if (!row.retired) { row.retired = true; ++g_retired; if (!spared) RetireWithdrawNote(row.uid, cooprw::kEvRetire); }
    }
    MirrorMarkDestroyed(obj, oldUid);
    ReleaseGateForObject(obj);   /* the old body's AI switch-off is keyed by this address: the new body here starts with its AI on */
    if (spared) { ++g_staleUidSpared; return 0; }
    SoakForgetUid(oldUid);
    DeadlookForgetCopy(oldUid);   /* a copy of oldUid made again later starts with no look marks of this one */
    RetireStaleUid(oldUid);
    return 1;
}

/* T-1586 folds 1-4 (F2551): a put-away row that comes back for a uid this game no longer runs and released here (net/session.cpp OnTaken:
   a TAKEN at an equal or higher gen with no live body here; or any other release while the row was away) - by cooplo::RestoreRoad:
   another game runs the uid now (UidRunsElsewhereAnyLink) - made its copy by the twin road (spawn.cpp RestoredRowAsCopy: its AI off, driven
   only by the recorded owner's MOVEs, marked a twin so an UNLOAD withdraws it and never destroys it); no game runs it now - taken back as
   the adoption sweep takes a body (SetLocalOwner, then TAKEN to the runner its records named), never a copy nobody drives; else nothing
   new. Returns 1 when the copy's adoption was refused: the caller puts the row away again, so the next pass that finds it back tries again
   (cooplo::RestoreRetireAgain). [UIDKEEP] lines: one per copy or take, refusals for the first 5 and every 100th. MAIN THREAD (the pump). */
static int RestoredReleasedRow(unsigned int uid)
{
    if (HasPuppet(uid)) return 0;   /* already a copy (its runner's SPAWN, or an earlier adoption): its row comes back as any copy's */
    const int road = cooplo::RestoreRoad(net::IsUidMine(uid) ? 1 : 0, net::IsUidReleasedHere(uid) ? 1 : 0, net::UidRunsElsewhereAnyLink(uid) ? 1 : 0);
    if (road == cooplo::kRestoreAsBefore) return 0;
    if (road == cooplo::kRestoreTake)
    {
        const int takenPrev = net::TakenPrevRunnerSlot(uid);   /* read before SetLocalOwner overwrites the record, as the sweep reads it */
        net::SetLocalOwner(uid, "restored");
        net::SessionTakenAtAdopt(uid, takenPrev, 0);
        if (::Character* lc = FindSpawned(uid)) coop::LeadNoteUidGiven(lc);   /* as the sweep: a formal leader's squad is announced the next frame */
        g_sweepAdoptGen[uid] = StoreWorldGenNow();   /* as the sweep: this game's own world's body, stamped with the world-load generation */
        NoteNotAnnounced(uid);   /* re-check B1: an explicit 'not announced' - the 1 Hz announce pass sends its CONTEXT + SPAWN once another game holds its sector (an erased entry reads as announced) */
        ++g_restoredAs[2];
        DebugLog("[UIDKEEP] RESTORED AS OWN uid=" + S(uid) + " runnerSlot=" + S((long long)takenPrev) + " - a put-away row of a person this game released came back and no other game runs"
                 " it now: taken back as the adoption sweep takes a body (restoredAs[copy,refused,taken,gaveUp]=" + S(g_restoredAs[0]) + "," + S(g_restoredAs[1]) + "," + S(g_restoredAs[2]) + "," + S(g_restoredAs[3]) + ")");
        return 0;
    }
    const int adopted = RestoredRowAsCopy(uid);
    ++g_restoredAs[adopted != 0 ? 0 : 1];
    const int refusals = adopted != 0 ? 0 : net::RestoreRefusalNote(uid);
    if (adopted != 0) net::RestoreRefusalsForget(uid);
    int sleepQueued = 0;
    if (adopted == 0 && refusals == cooplo::kRestoreRefusalMax)
    {   /* the bound (re-check C2, owner 750): the live body goes to the twin sleep queue of the runner-still-runs kind; with no live body the
           row is left put away and no longer tried (RestoredRowTryDue) until this game takes it back or another road adopts it */
        ++g_restoredAs[3];
        sleepQueued = RestoredRowGiveUp(uid);
        if (sleepQueued != 0) net::RestoreRefusalsForget(uid);   /* handed to the twin road: a later return of its row starts afresh */
        ErrorLog("[UIDKEEP] RESTORED AS COPY GAVE UP uid=" + S(uid) + " refusals=" + S((long long)refusals) + " - the copy's adoption was refused " + S((long long)refusals)
                 + " times, " + S((long long)cooplo::kRestoreRetrySec) + " s apart; "
                 + (sleepQueued != 0 ? std::string("the body goes to the twin sleep queue (its runner still runs it): put to sleep, waiting for the runner's SPAWN, or taken as the last resort")
                                     : std::string("no live body to queue - the row is left put away and no longer tried"))
                 + " (restoredAs gaveUp=" + S(g_restoredAs[3]) + ")");
    }
    unsigned int runner = 0;
    const bool known = net::UidOwnerPeer(uid, &runner);
    if (adopted != 0 || coopuid::LogRefusal(g_restoredAs[1]))
        DebugLog("[UIDKEEP] RESTORED AS COPY uid=" + S(uid) + " runner=" + (known ? S((long long)runner) : std::string("none")) + " adopted=" + S((long long)adopted)
                 + (adopted != 0 ? " - a put-away row of a person this game released came back: its AI is off, the runner's moves drive it, marked a twin"
                                 : " - REFUSED by the copy's adoption (see the [PUPPET] line); put away again, tried again when it comes back (refusals logged for the first 5 and every 100th)")
                 + " (restoredAs[copy,refused,taken,gaveUp]=" + S(g_restoredAs[0]) + "," + S(g_restoredAs[1]) + "," + S(g_restoredAs[2]) + "," + S(g_restoredAs[3]) + ")");
    return cooplo::RestoreRetireAgain(road, adopted, sleepQueued);
}
/* T-1586 fold 4 bound and re-check C1: a released row on the copy road is restored for another try only kRestoreRetrySec after its last
   refused copy, and not at all once kRestoreRefusalMax were refused (cooplo::RestoreTryDue) - until then it stays put away, untouched. A
   copy already (HasPuppet) and every other road are restored at once. */
static bool RestoredRowTryDue(unsigned int uid)
{
    if (HasPuppet(uid)) return true;
    const int road = cooplo::RestoreRoad(net::IsUidMine(uid) ? 1 : 0, net::IsUidReleasedHere(uid) ? 1 : 0, net::UidRunsElsewhereAnyLink(uid) ? 1 : 0);
    return cooplo::RestoreTryDue(road, net::RestoreRefusalsOf(uid), net::RestoreRefusalSinceSec(uid)) != 0;
}

void ValidateAdopted(int howMany)
{
    if (g_adoptedCount == 0) return;
    // The command channel rides BOTH pumps (in-game and title screen), so this can be reached after
    // a quit-to-menu with rows still holding handles from a world that no longer exists.
    // ResolveObjId calls into the engine's registry, so refuse when there is no world.
    if (!PlausiblePtr(coop::GameWorldPtr())) return;
    for (int k = 0; k < howMany && k < g_adoptedCount; ++k)
    {
        Adopted& row = g_adoptedRows[g_validateCursor % g_adoptedCount];
        ++g_validateCursor;
        if (row.permanent) continue;                     // settled: resolved to a different object, or superseded (stale1)
        /* stale1 (review-stale1 2): a row whose uid the registry no longer maps to this row's object is out of date - the
           uid was erased (despawn / unload) or registered again. It must not retire, withdraw or mark anything on that
           uid's behalf, including MirrorRetire on an address another uid now owns. F337's own case (the address re-adopted
           under a DIFFERENT uid) still counts as current: this row's uid still maps to this address. */
        if (SpawnedRawObject(row.uid) != row.obj) { row.permanent = true; ++g_rowsSuperseded; continue; }
        if (!ObjIdValid(row.id)) continue;               // never had a handle; counted at adoption

        ++g_validated;
        ::Character* now = ResolveObjId(row.id);

        if (now == 0)
        {
            // Counted on EVERY failed resolve. It was left dangling by an earlier edit - printed but
            // never incremented - so it would have read 0 forever while `retired=` carried the real
            // number, and anyone diffing it against T083's `unresolvable=21` would have read a
            // silent zero as a fix.
            ++g_unresolvable;
            // THE CRASH FIX. T083: 21 adopted characters stopped resolving, this probe reported
            // every one - and nothing withdrew the pointer, so the streamer, the drift watch and
            // the combat watch went on dereferencing freed objects. One read came back with the
            // bit pattern of 1.0f sitting in an integer field and position floats in health
            // fields, and the instance crashed eleven seconds later.
            // **Detection without retirement is not a safety feature.**
            //
            // Retire on the FIRST failure, because one dereference of freed memory is enough to
            // crash - there is no safe streak to wait out. But retire REVERSIBLY: a failed resolve
            // is not proof of destruction. A character that streamed out with its region resolves
            // again when it streams back, and dropping it permanently would silently remove a live
            // character from replication.
            // Second witness before withdrawing anything.
            bool stillInWorld = false;
            if (PlausiblePtr(coop::GameWorldPtr()))
            {
                const GameHashSet< ::Character*>::type& live = coop::GameWorldPtr()->activeCharacters();
                for (GameHashSet< ::Character*>::type::const_iterator li = live.begin();
                     li != live.end(); ++li)
                    if ((const void*)*li == row.obj) { stillInWorld = true; break; }
            }

            if (stillInWorld)
            {
                // DISCRIMINATE, because "still in the update list" is true for BOTH the case this
                // witness was built for and its exact opposite.
                //
                // A review caught it: address reuse ALSO makes the handle stop resolving (the old
                // serial no longer matches - that is the whole basis for trusting the registry), so
                // a recycled address lands here, matches the NEW occupant, and would be waved
                // through as a false positive. The true stale-pointer case would then be neither
                // detected nor retired, and `stalePointers` would go back to being a guarantee
                // rather than a measurement - the same defect F284 was written to remove, arriving
                // by a different road.
                //
                // The object is provably live here (the engine is updating it), so re-capturing its
                // handle is safe. Same index+serial => the object is what we adopted and the handle
                // test is wrong about it. Different => the address was reused by someone else.
                ObjId fresh;
                bool gotFresh = CaptureObjId(row.obj, &fresh);
                if (gotFresh && (fresh.index != row.id.index || fresh.serial != row.id.serial))
                {
                    row.permanent = true;
                    if (!row.retired) { row.retired = true; ++g_retired; RetireWithdrawNote(row.uid, cooprw::kEvRetire); }
                    // F334 - mark it DESTROYED, not merely retired. "The address holds a different
                    // object" is the permanent case, and two mechanisms read that flag to mean it.
                    // F336 - and pass the uid, because THIS ROW MAY BE OUT OF DATE. If the address
                    // was already re-adopted under a new uid, marking it would permanently kill a
                    // live row; the mark is refused in that case and the refusal is counted.
                    bool marked = MirrorMarkDestroyed(row.obj, row.uid);
                    if (!marked) RetireStaleUidIfThisRow(row);   // F337, guarded by stale1
                    ++g_stalePointers;
                    ErrorLog("[WITHDRAW] uid=" + S(row.uid) + " STALE POINTER CONFIRMED - the address is"
                             " live but now holds a DIFFERENT object (handle index/serial changed)."
                             " Permanently retired"
                             + std::string(marked
                                 ? " and marked destroyed."
                                 : "; mark DECLINED - this address has already been"
                                   " re-adopted under a different uid, so the row we would have"
                                   " killed is live. THIS uid is retired instead."));
                    continue;
                }
                // The engine is still updating this object, so it is NOT destroyed and the handle
                // test is wrong about it. Do not retire - withdrawing a live character would
                // silently drop it from replication, which is worse than the hazard we are
                // guarding against. Counted, and reported once, because the RATE is the finding.
                ++g_falseGone;
                if (g_falseGone == 1)
                    ErrorLog("[WITHDRAW] uid=" + S(row.uid) + " handle failed to resolve BUT the object"
                             " is still in the engine's character update list, so it is ALIVE."
                             " NOT retired. The handle test has false positives; falseGone counts"
                             " them. Reported once.");
                continue;
            }

            if (!row.retired)
            {
                row.retired = true;
                ++g_retired;
                MirrorRetire(row.obj);
                /* P8m - the peer is owed an UNLOAD for this uid.  Queued, not sent: the send belongs to
                   the announce cadence, and it must survive a link that is down. */
                RetireWithdrawNote(row.uid, cooprw::kEvRetire);
                SW_DEVLOG("[WITHDRAW] uid=" + S(row.uid) + " RETIRED - its handle no longer resolves."
                         " Nothing will dereference this pointer again. This may be destruction OR"
                         " a region streaming out; it is re-checked and restored if it comes back.");
            }
            continue;
        }

        if ((const void*)now == row.obj)
        {
            if (row.retired)
            {
                if (!RestoredRowTryDue(row.uid)) continue;   /* T-1586 fold 4 bound, re-check C1: its next try is not due, or it was given up - left put away */
                row.retired = false;
                ++g_restored;
                MirrorRestore(row.obj);
                /* T-1586 folds 1-4 (F2551): released here while it was put away - the runner's copy, or taken back; a refused copy is put away again */
                if (RestoredReleasedRow(row.uid) != 0) { row.retired = true; MirrorRetire(row.obj); continue; }
                /* P8m - CANCELS a withdrawal that has not gone out yet.  If one already has, the entry is
                   simply forgotten and the existing re-announce leg of AnnouncePass sends the SPAWN again
                   once the sector is held and loaded (state == 0 && held && mineLoaded). */
                RetireWithdrawNote(row.uid, cooprw::kEvRestore);
                SW_DEVLOG("[WITHDRAW] uid=" + S(row.uid) + " RESTORED - the handle resolves again to the"
                         " same object, so the earlier failure was transient (streamed out and"
                         " back), NOT destruction.");
            }
            continue;
        }

        // Resolved to a DIFFERENT object: the address was reused. This is the true stale-pointer
        // case, and it is only REACHABLE because retirement is reversible. An earlier version
        // flagged the row on the first failed resolve and never looked again - which made this
        // branch unreachable by construction, so `stalePointers=0` would have been a guarantee
        // rather than a measurement. Caught in review before it could mislead a run.
        row.permanent = true;
        if (!row.retired) { row.retired = true; ++g_retired; RetireWithdrawNote(row.uid, cooprw::kEvRetire); }
        // F334 permanent, F336 uid-checked: see the sibling branch above for why both matter.
        bool marked = MirrorMarkDestroyed(row.obj, row.uid);
        if (!marked) RetireStaleUidIfThisRow(row);   // F337, guarded by stale1
        ++g_stalePointers;
        ErrorLog("[WITHDRAW] uid=" + S(row.uid) + " STALE POINTER CONFIRMED - the handle now resolves"
                 " to a DIFFERENT object. The address was reused. Permanently retired"
                 + std::string(marked
                     ? " and marked destroyed."
                     : "; mark DECLINED - already re-adopted under a different uid."
                       " THIS uid is retired instead."));
    }
}


const char* AdoptGateFor(void* character)
{
    ::Character* c = (::Character*)character;
    if (!PlausibleObject(c)) return "unreadable";
    if (FindSpawnedUid(c) != 0) return "alreadySpawned";
    /* worldPosition dereferences the animation object (F205); the sweep guards it here and so does this. */
    if (!PlausibleObject(*(void**)((char*)c + 0x448))) return "guard";
    {
        Ogre::Vector3 p = c->worldPosition();
        if (IsPlayerFaction(c->getOwnerFactionDirect())) return "playerFaction";   /* the sweep never asks the area rule about these */
        { float sqx = 0, sqz = 0; if (SquadDecisionPos(c, &sqx, &sqz) == 1) { p.x = sqx; p.z = sqz; } }   /* T-1 B1: the sweep's own deciding position */
        {
            const int d = AnnounceAreaDecide(p.x, p.z);
            if (d == kAreaOtherHeld) return "skippedOtherHeld";
            if (d == kAreaNoMap) return "skippedNoMap";
            if (d == kAreaNobodyYet) return "skippedNobodyYet";
        }
        if (g_adoptRadius > 0.0f)
        {
            ::Character* ref = GetTarget();
            if (PlausibleObject(ref))
            {
                Ogre::Vector3 eye = ref->worldPosition();
                const double dx = (double)p.x - (double)eye.x, dz = (double)p.z - (double)eye.z;
                if (dx * dx + dz * dz > (double)g_adoptRadius * (double)g_adoptRadius) return "radius";
            }
        }
    }
    return "adoptable";
}

/* orphan1 (decision 37): the report token - people removed / skipped by OrphanPurgeTick. */
static std::string OrphanReportTokenWs()
{
    long long removed = 0, skipped = 0;
    OrphanReportNumbers(&removed, &skipped);
    return " orphan[removed,skipped]=" + S(removed) + "," + S(skipped) + OrphanReportDetail();
}
void ReportWorldSync()
{
    const char* mode = (g_mode == kModeOff) ? "off" : (g_mode == kModeOnce ? "once" : "on");
    SW_DEVLOG(std::string("[ADOPT] REPORT mode=") + mode
             + " budgetLeft=" + S(g_budget)
             + " adopted=" + S(g_adopted)
             + " sweepComplete=" + S(g_sweepComplete ? 1 : 0)
             + " | skippedAlreadyOurs=" + S(g_skippedOurs)
             + " unreadable=" + S(g_unreadable)
             + " noTemplate=" + S(g_noTemplate)
             + " noFaction=" + S(g_noFaction)
             + " sendFailed=" + S(g_sendFailed)
             + " registerFailed=" + S(g_registerFailed)
             + " | [WITHDRAW] rows=" + S(g_adoptedCount) + " rowsReused=" + S(g_livenessRowsReused) + " livenessFull=" + S(g_livenessFull)
             + " validated=" + S(g_validated)
             + " stalePointers=" + S(g_stalePointers)
             + " unresolvable=" + S(g_unresolvable)
             + " noHandleAtAdopt=" + S(g_noHandle)
             + " retired=" + S(g_retired)
             + " restored=" + S(g_restored)
             + " restoredAs[copy,refused,taken,gaveUp]=" + S(g_restoredAs[0]) + "," + S(g_restoredAs[1]) + "," + S(g_restoredAs[2]) + "," + S(g_restoredAs[3])   /* T-1586 (F2551) */
             + " unloadSent[putAway,reloaded,heldSettled,retire,announce]=" + S(g_unloadSentWhy[0]) + "," + S(g_unloadSentWhy[1]) + "," + S(g_unloadSentWhy[2]) + "," + S(g_unloadSentWhy[3]) + "," + S(g_unloadSentWhy[4])
             + " reannounced=" + S(g_reannounced) + " withheld=" + S(g_withheld) + " announceSkippedHandover=" + S(g_announceSkippedHandover) + " announceHeldForHandover=" + S(g_announceHeldForHandover) + " announceHeldNow=" + S((long long)g_annHeld.size()) + " annMemberHeld=" + S(g_annMemberHeld) + " annMarginKept=" + S(g_annMarginKept) + " annSquadAnswers=" + S(g_annSqAnswers) + " annMemberPosFail=" + S(g_annSqPosFail) + " annOverCapAnswers=" + S(g_annOverCap) + " annDeadMemberRows=" + S(g_annDeadRows) + " annDeadUnreadRows=" + S(g_annDeadUnreadRows) + " announceOwnSpotUnread[squad,kept,spawnHeld]=" + S(g_annOwnSpotSquad) + "," + S(g_annOwnSpotKept) + "," + S(g_annOwnSpotSpawnHeld) /* T-1178 */ + " reannounceOriginKept=" + S(g_reannounceOriginKept) /* T-1178 fold 2 (L2) */ + " areaKeyOrigin=" + S(g_areaKeyOrigin) + " catchupOriginHeld=" + S(g_catchupOriginHeld) /* T-1178 fold 3 (H1): also here - a world-server-only game prints no full [net] REPORT line */ + " p21[seen,spawned,guard,rule,radius,ticks]=" + S(g_p21Seen) + "," + S(g_p21Spawned) + "," + S(g_p21Guard) + "," + S(g_p21Rule) + "," + S(g_p21Radius) + "," + S(g_p21Ticks) + " d33[worldAdoptable,skippedOtherHeld,announceRefusedNoMap]=" + S(g_worldAdoptable) + "," + S(g_skippedOtherHeld) + "," + S(g_skippedNoMap) + " d33NobodyYet=" + S(g_skippedNobodyYet) + " reannounceDrained=" + S(g_reannounceDrained) + "   (the third d33 number was printed as skippedNoMap and is announceRefusedNoMap now - SAME EVENT, renamed because it no longer depends on the session role.  the fourth d33 number, announceNoMapFallback, and the roster reason adoptableNoMapFallback are RETIRED with the bounded no-map wait - with no fresh map every game skips - so a readout writes ABSENT for them and not zero; the token adoptableNoMap is RETIRED with the host arm, so a readout writes ABSENT and not zero.  reannounceDrained is rows the re-announce queue walked on THIS game, which nothing counted while the drain was host-only - a client's zero could not be told from an empty queue.)" + " unloadsSent=" + S(g_unloadsSent) + " withdrawnOwnUnload=" + S(g_withdrawnOwnUnload) + " reannouncedOnReload=" + S(g_reannouncedOnReload) + " announceTicks=" + S(g_announceTicks) + " announceStale=" + S(g_announceStale) + " streamGateWithheld=" + S(g_streamGateWithheld) + " announceAbsentReporter=" + S(coop::ZonesAnnounceAbsentReporter()) + " effCarriedCells=" + S((long long)coop::ZonesEffCarriedCells()) + " areaMap[rows,seats,rekeyed,bytes]=" + coop::ZonesAreaMapCounters() /* M9 (T-197) */ + " effDroppedAfterPeerGone=" + S(coop::ZonesEffDroppedAfterPeerGone())
             + " falseGone=" + S(g_falseGone)
             + " sweepStandInSkipped=" + S(g_sweepStandInSkipped)   /* inv7a-b */
             + " sweepAdopted[own,world]=" + S(g_sweepOwnAdopted) + "," + S(g_sweepWorldAdopted)   /* characters the sweep adopted: this game's own player faction, and every other */
             + " sweepHandedOver[skipped,adopted]=" + S(g_sweepHandedOverSkipped) + "," + S(g_sweepHandedOverAdopted) + " sweepContextSkipped=" + S(g_sweepContextSkipped) + " sweepContextTakeBack=" + S(g_sweepContextTakeBack) + " contextTakeBackRefused=" + S(g_contextTakeBackRefused) + " sweepGivenPerson[skipped,handUnread]=" + S(g_sweepGivenPersonSkipped) + "," + S(g_sweepGivenHandUnread) + " sweepWholeNotGiven=" + S(g_sweepWholeNotGiven) + " givenRemake[queued,removed,gone,numbered,failed]=" + S(g_givenRemakeQueued) + "," + S(g_givenRemakeRemoved) + "," + S(g_givenRemakeGone) + "," + S(g_givenRemakeNumbered) + "," + S(g_givenRemakeFailed) + " givenRemakeDropped[player,noKey,notGiven,notWoke,teardown]=" + S(g_givenRemakePlayer) + "," + S(g_givenRemakeNoKey) + "," + S(g_givenRemakeNotGiven) + "," + S(g_givenRemakeNotWoke) + "," + S(g_givenRemakeTeardown) + " sweepOpenSkipped=" + S(g_sweepOpenSkipped) + " sweepWakeDupSkipped=" + S(g_sweepWakeDupSkipped) + " sweepWriterKept[people,uidNotFree]=" + S(g_sweepWriterKept) + "," + S(g_sweepWriterBusy)   /* M7a3f3 T-425 [m7a3f3-ws4] */
             + " takenRemake[queued,removed,gone,failed,dropped,playerKept,reusedUid,teardown,copyDoomed]=" + S(g_takenRemakeQueued) + "," + S(g_takenRemakeRemoved) + "," + S(g_takenRemakeGone) + "," + S(g_takenRemakeFailed)
               + "," + S(g_takenRemakeDropped) + "," + S(g_takenRemakePlayerKept) + "," + S(g_takenRemakeReused) + "," + S(g_takenRemakeTeardown) + "," + S(g_takenRemakeCopyDoomed)   /* T-1586 (F2573) */
             + " takenRemakeElseRemoved=" + S(g_takenRemakeElseRemoved) + UidKeepElseToken()   /* T-1586 (T3452) */
             + OrphanReportTokenWs()   /* orphan1: orphan[removed,skipped,gatedHeldUnlinked]= */
             + " reannounceSkippedNotMine=" + S(g_reannounceSkippedNotMine)
             + " stale1[rowsSuperseded,staleUidSpared]=" + S(g_rowsSuperseded) + "," + S(g_staleUidSpared)
             // F336/F337 - beside `stalePointers`, which is the number they qualify. A confirmed
             // stale row is marked permanently destroyed UNLESS the address has already been
             // re-adopted under a new uid, in which case the mark is declined and the OLD uid is
             // retired instead. `stalePointers = marked + declined`, and `declined` is the rate of
             // the destroy->recycle->re-adopt race that the previously deployed build was quietly
             // churning uids through.
             + " markDestroyedDeclined=" + S(MarkDestroyedDeclinedCount())
             + " staleUidRetired=" + S(StaleUidRetiredCount())
             /* P8m (H-ghost) - THE WITHDRAWAL OF A RETIRED CHARACTER, and the identity a readout can check.
                Every retirement edge in ValidateAdopted increments `retired` and queues exactly one entry, and
                every entry ends in exactly one of four resolutions (sent, notAnnounced, cancelledByRestore, notMine) or is still pending, so:

                    retired == retireWithdraw[sent] + retireWithdraw[notAnnounced]
                             + retireWithdraw[cancelledByRestore] + retireWithdraw[pending] + rwNotMine

                `pending` is a GAUGE (entries owed right now); the other four are cumulative resolutions.
                `deferredLinkDown` is an ATTEMPT count - one entry can be deferred many times - so it is NOT
                a term in the identity and must never be subtracted from it.  `retireWithdraw[sent]` is a
                SUBSET of `unloadsSent`, never an addition to it, exactly as withdrawnOwnUnload is. */
             + " retireWithdraw[pending,sent,deferredLinkDown,cancelledByRestore,notAnnounced]="
             + S(RetireWithdrawPending()) + "," + S(g_rwSent) + "," + S(g_rwDeferredLinkDown) + ","
             + S(g_rwCancelledByRestore) + "," + S(g_rwNotAnnounced) + " rwNotMine=" + S(g_rwNotMine)
             + " downStatePushed=" + S(g_downStatePushed)   /* STATEs sent right after the SPAWN of a character that is not standing or carries someone */
             + " carryStatePushed=" + S(g_carryStatePushed)   /* of those: for a carrier, so the other game's remade copy picks its body up again */
             + " | radius=" + F1(g_adoptRadius)
             // F302 - the SOURCE by name, not a bool. DEFAULT-unlimited is the compiled-in default
             // (0 = unlimited, decision 36) and says so; "client-viewDistance" is the only correct
             // provenance for a DERIVED number.
             + " radiusSource=" + RadiusSourceName(g_radiusSource)
             // decision 36: the derive is retired and does nothing - this is how many times it was CALLED, so "retired" is a number rather than a claim.
             + " radiusDeriveIgnored=" + S(g_radiusDeriveIgnored)
             + " clientViewDistance=" + (net::SessionIsHost() && net::PeerViewDistance() > 0.0f
                                         ? F1(net::PeerViewDistance())
                                         : std::string("none"))
             + " skippedTooFar=" + S(g_skippedTooFar)
             + " announceMapRuns=" + S(g_announceMapRuns));   /* T-1442 step 6 (F1480 b), review fold S1: at the END of the line */
    // PROBE-START: P166
#ifdef SW_DEV_BUILD
    P166Report();
#endif
    // PROBE-END: P166
}

// review-p3o H2 - THE LIVENESS ROWS, DROPPED BEFORE THE ENGINE FREES WHAT THEY NAME.
//
// `Adopted::obj` is a `const void*` at every adopted character; it is compared and passed to
// `MirrorMarkDestroyed` at :818/:878, never dereferenced. That makes a stale row harmless to READ
// and dangerous to BELIEVE: after `GameWorld::_clearAndDestroyGameWorldStuff` every one of these
// addresses can be handed to a different character, and then a compare matches the wrong object.
// The `ObjId` re-resolve at those sites only partly covers it, and `ValidateAdopted` itself calls
// into the engine's registry, so the rows must not outlive the world.
//
// Called from `detour_worldTeardown` (store.cpp) BEFORE `orig_worldTeardown`, main thread.
// Touches no engine memory: it zeroes our own array and resets the two cursors into it.
//
// `g_announced` goes with them. It holds uids, not pointers, so it cannot dangle - but it is the
// per-uid answer to "has the peer been told about this character", every one of those characters is
// being destroyed, and the rows it is keyed against are gone. Uids are never reused (spawn.cpp
// mints a per-process prefix plus a monotonic counter), so this is housekeeping rather than a fix,
// and it is counted separately so the line does not claim otherwise.
//
// **`g_sweepComplete` AND `g_mode` ARE LEFT ALONE, DELIBERATELY.** Clearing them would restart the
// adoption sweep in the world that loads next - a behaviour change outside teardown's remit, and
// one nobody has asked for. The consequence is worth stating rather than leaving to be discovered:
// after a mid-session game load the world sweep does NOT re-run, so the newly loaded world's
// population is not adopted. That is the same as today; this function does not make it worse.
void WorldsyncWorldTeardown()
{
    g_givenRemakeTeardown += (long long)g_givenRemakeQ.size(); g_givenRemakeQ.clear();   /* T-1318 a4 fold 2 (re-check MEDIUM-A): no queued address of the freed world is destroyed in the next */
    g_takenRemakeTeardown += (long long)g_takenRemakeQ.size(); g_takenRemakeQ.clear(); g_takenRemakeKeptSeen.clear();   /* T-1586 (F2573): the same for the re-made bodies of people another game runs */
    g_sweepContextTakeBackLogged.clear();   /* T-1229 fold 3: the take-back lines' platoons belong to the freed world */
    const int rows = g_adoptedCount;
    for (int i = 0; i < g_adoptedCount && i < kMaxAdopted; ++i)
    {
        g_adoptedRows[i].uid = 0;
        g_adoptedRows[i].obj = 0;
        g_adoptedRows[i].id.index = g_adoptedRows[i].id.serial = 0;
        g_adoptedRows[i].id.type = g_adoptedRows[i].id.container = g_adoptedRows[i].id.containerStamp = 0;
        g_adoptedRows[i].retired = false;
        g_adoptedRows[i].permanent = false;
    }
    g_adoptedCount   = 0;
    g_validateCursor = 0;
    g_reannounceAt   = -1;   // a re-announce walking the rows must not carry on over an empty table
    net::LostCopyForgetAll();   // the lost copies booked were of this world

    const size_t announced = g_announced.size();
    g_announced.clear();
    g_placeOwed.clear();
    /* P8m: the rows these entries name are gone and uids are never reused, so nothing is owed to anyone.
       Cleared rather than drained - a teardown is not a withdrawal, and counting it as one would put a
       number that means "we told the peer" on an event where we told it nothing. */
    g_retireWithdraw.clear();
    g_sweepAdoptGen.clear();   /* inv7e2: the world these adoptions came from is gone */
    g_sweepOwnThisLoad = 0; g_sweepWorldThisLoad = 0; g_sweepLoadLogged = false;   /* the sweep's line is once per world load */
    g_sweepWriterKeptLogged.clear(); g_sweepWriterKeptSeen.clear(); g_sweepWriterBusySeen.clear();   /* T-1552 fold: once per squad / person in a world */
    g_loadGapClosed = false;   /* T-1508 fold: the load gap opens - no release until the next world is up and swept */
    net::UidKeepHeldForget("the world teardown");   /* T-1508 fold: the CONTEXTs and SPAWNs held for the world that is going */

    SW_DEVLOG("[ADOPT] world teardown: forgot " + S((long long)rows)
             + " adopted liveness rows and " + S((long long)announced) + " announce marks");
}
/* T-1508 fold (spawn.cpp UidKeepLoadReRegistered): THE LOAD GAP. Open from the process start and from each world teardown (a person this
   game runs has no body until the sweep re-registers it); closed at the first sweep pass that finds nothing left to adopt while a world is
   up and no load runs (uidkeep::LoadGapCloses over !EngineWritesBlocked()) - a save load, a new game, a new-game join, the first world.
   MAIN THREAD. */
bool WorldsyncLoadGapClosed() { return g_loadGapClosed; }

int AreaKeyAt(float x, float z) { const Sector s = SectorOf(x, z); return cooplive::AreaKey(s.x, s.y); }
/* A character's area is read only from a checked body. Character::worldPosition goes through the AnimationClass at
   Character+0x448 without checking it, and a character being torn down or re-bodied keeps a valid vtable while that member
   is already freed, so PlausibleObject(c) alone does not make the read safe. SafeReadPosition refuses a retired row and an
   implausible AnimationClass; the SEH frame catches a member freed between that check and the read. Both refusals answer
   -1, the "not live here" answer every caller already handles, and are counted on the catchUpState line (areaKey[...]). */
static long long g_areaKeyNoBody = 0, g_areaKeyFault = 0;
static const long long kCatchupOriginLinesMax = 20;
static long long g_rsAskUids = 0, g_rsSent = 0, g_rsHeld = 0, g_rsRefused = 0, g_rsFailed = 0;   /* WorldsyncResendAsk's uids asked, sent, held, refused, failed */
static int CharAreaPosPod(::Character* c, Ogre::Vector3* out)   /* 1 read, 0 refused (no body), -1 faulted */
{
    __try
    {
        if (!SafeReadPosition(c, out)) return 0;
        FallenPlaceNow(c, out);   /* a fallen character: where its body lies */
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int CharAreaKeyNow(unsigned int uid)
{
    ::Character* c = FindSpawned(uid);
    if (!PlausibleObject(c)) return -1;
    Ogre::Vector3 pos;
    const int rd = CharAreaPosPod(c, &pos);
    if (rd != 1) { if (rd == 0) ++g_areaKeyNoBody; else ++g_areaKeyFault; return -1; }
    /* T-1178 fold 2 (M1, F-T2357-ORIGINSPOT): an own spot at the world origin (a dialogue recruit during the character editor's pause)
       names no area - the AREA sends (TASK, STATE, COMBATMODE, SWING, APPEARANCE, CLOTHING, item moves, side sends) keep the area they
       last named, the squad lead goes WORLD, the roster answers PENDING (the body is still registered); never area 32,32 */
    const int atOrigin = cooplive::AnnounceSpotAtOrigin(pos.x, pos.y, pos.z);
    if (atOrigin != 0) ++g_areaKeyOrigin;
    return cooplive::CharAreaKeyOfSpot(1, atOrigin, AreaKeyAt(pos.x, pos.z));
}
static long long g_cuResent = 0, g_cuAnnounced = 0, g_cuLooks = 0, g_cuState = 0, g_cuCombat = 0, g_cuFailed = 0, g_cuKept = 0;
/* M7a2 [m7a2-ws1]: INTENT sent, ASKs answered already (dedup), characters held back by a hand-over, re-sent when it settled, settled
   away (the new owner answers), held rows refused (full), reverse catch-ups run, characters re-sent and announced by them. */
static long long g_cuIntent = 0, g_cuDedup = 0, g_cuHeld = 0, g_cuHeldResent = 0, g_cuHeldReleased = 0, g_cuHeldFull = 0, g_cuReverse = 0, g_cuReverseChars = 0, g_cuReverseAnnounced = 0;
static std::vector<unsigned long long> g_cuAnsweredRecent;       /* item 7: the (slot, ask) pairs answered lately */
static std::map<unsigned int, std::set<int> > g_cuHeldFor;       /* item 2: uid -> the requesters a catch-up skipped it for */
const size_t kCuHeldForMax = 512;
/* M7a2 fold 1 item 8 [m7a2f-ws0]: the reverse catch-up's queue (sectors queued by the pump / being walked), its cursor and counters:
   queued (CATCHUP ASKED rounds queued), budgetHit (a tick stopped at the budget), dropped (the world stopped with sectors queued). */
static std::set<int> g_cuRevPending, g_cuRevActive;
static int g_cuRevCursor = 0;
static unsigned int g_cuRevAskPending = 0, g_cuRevAsk = 0;
static long long g_cuRevQueued = 0, g_cuRevBudgetHit = 0, g_cuRevDropped = 0, g_cuRevPassResent = 0, g_cuRevPassAnnounced = 0, g_cuRevPassFailed = 0, g_cuRevPassBudgetHits = 0;   /* M7a fold 4 (T760 V7): the walk's budget stops, for its round line */
/* M7a fold 4 (T760 V7): a character to send whose wire reads failed (CatchupWire: its GameData or faction) - counted here, not as kept. */
static long long g_cuWireReadFailed = 0;
const long long kCuRevBudget = 64;
std::string WorldsyncCatchupCounts()
{
    return " catchUpState[resent,announced,looks,state,combat,failed,kept,intent,dedup,held,heldResent,heldReleased,heldFull,reverse,reverseChars,reverseAnnounced,reverseQueued,reverseBudgetHit,reverseDropped,wireReadFailed]=" /*[m7a2f-ws1]; fold 4: wireReadFailed appended last*/
        + S(g_cuResent) + "," + S(g_cuAnnounced) + "," + S(g_cuLooks) + "," + S(g_cuState) + "," + S(g_cuCombat) + "," + S(g_cuFailed) + "," + S(g_cuKept)
        + "," + S(g_cuIntent) + "," + S(g_cuDedup) + "," + S(g_cuHeld) + "," + S(g_cuHeldResent) + "," + S(g_cuHeldReleased) + "," + S(g_cuHeldFull)
        + "," + S(g_cuReverse) + "," + S(g_cuReverseChars) + "," + S(g_cuReverseAnnounced)
        + "," + S(g_cuRevQueued) + "," + S(g_cuRevBudgetHit) + "," + S(g_cuRevDropped) + "," + S(g_cuWireReadFailed)   /* [m7a2f-ws2] */
        + " areaKey[noBody,fault]=" + S(g_areaKeyNoBody) + "," + S(g_areaKeyFault)   /* CharAreaKeyNow's refused reads */
        + " areaKeyOrigin=" + S(g_areaKeyOrigin)   /* T-1178 fold 2 (M1): CharAreaKeyNow answered no area for an own spot at the world origin */
        + " placeOwed[now,sent]=" + S((long long)g_placeOwed.size()) + "," + S(g_placeOwedSent)   /* refused rows still to re-send / re-sent */
        + " catchupOriginHeld=" + S(g_catchupOriginHeld)   /* T-1178 fold 2b: catch-up / resend rows refused - own spot at the world origin */
        + " resendAsk[uids,sent,held,refused,failed]=" + S(g_rsAskUids) + "," + S(g_rsSent) + "," + S(g_rsHeld) + "," + S(g_rsRefused) + "," + S(g_rsFailed);   /* a RESEND ask answered here */
}
/* M7a2: the live reads the catch-up takes of one row (AnnouncePass's plausibility tests), and the wire's faction. */
static bool CatchupCharReads(unsigned int uid, ::Character** c, Ogre::Vector3* pos, int* key)
{
    ::Character* ch = FindSpawned(uid);
    if (!PlausibleObject(ch)) return false;
    /* the checked read CharAreaKeyNow uses: retired row and body (Character+0x448) refused, a body freed mid-read caught */
    const int rd = CharAreaPosPod(ch, pos);
    if (rd != 1) { if (rd == 0) ++g_areaKeyNoBody; else ++g_areaKeyFault; return false; }
    /* T-1178 fold 2b (F-T2357-ORIGINSPOT): an own spot at the world origin is not a place - the row is refused like an unread body
       (skipped this round; its catch-up / resend SPAWN would carry the origin spot) */
    const int atOrigin = cooplive::AnnounceSpotAtOrigin(pos->x, pos->y, pos->z);
    if (cooplive::CatchupSpotUsable(1, atOrigin) == 0)
    {
        ++g_catchupOriginHeld;
        g_placeOwed.insert(uid);   /* the announce pass re-sends it once its spot reads a place */
        if (const int sw_qd = QuietLogDecide(&s_rlCatchupOriginLines, "[ADOPT] catch-up own spot", (unsigned long long)(uid), SW_UIDKEY))
        {
            ++g_catchupOriginLines;
            RateLogOut(sw_qd, "[ADOPT] catch-up own spot at the world origin uid=" + S((long long)uid) + " - not sent this round, nothing withdrawn (F-ORIGINSPOT) (#"
                     + S(g_catchupOriginLines) + "/" + S(kCatchupOriginLinesMax) + ")");
        }
        return false;
    }
    const Sector s = SectorOf(pos->x, pos->z);
    if (key != 0) *key = cooplive::AreaKey(s.x, s.y);
    *c = ch;
    return true;
}
static bool CatchupWire(::Character* c, GameData** gd, Faction** f)
{
    *gd = c->getRecordDirect(); *f = c->getOwnerFactionDirect();
    return PlausibleObject(*gd) && PlausibleObject(*f) && !coopslot::WireLacksSlot(WireFactionName(*f));
}
/* ONE CHARACTER'S FULL STATE - CONTEXT, SPAWN, then APPEARANCE + CLOTHING when its roll has settled, STATE, COMBATMODE (OFF too) and
   (M7a2 item 9) INTENT, and HAND. The road is the caller's: net::CharStreamToSlot(slot) for one game, -1 for AREA. */
static bool CatchupSendState(unsigned int uid, ::Character* c, GameData* gd, Faction* f, const Ogre::Vector3& pos)
{
    SendContextFor(uid, c);
    if (!net::SendSpawn(uid, gd->name, pos.x, pos.y, pos.z, WireFactionName(f, true), false, c)) return false;
    ReplicateReportSoon(uid);   /* SPAWN has no facing: the next send pass says it, also of somebody who stands */
    g_placeOwed.erase(uid);   /* sent with a place: nothing is owed for it any more */
    if (AppearanceResendOwned(uid)) ++g_cuLooks;
    if (StatePush(uid)) ++g_cuState;
    if (CombatModeResendOwned(uid)) ++g_cuCombat;
    if (IntentResendOwned(uid)) ++g_cuIntent;
    HandResendOwned(uid);   /* what its hands hold, bare hands too (counted in combat.cpp) */
    return true;
}

/* M6 (T-197 piece 6, store protocol 60) - THE CATCH-UP ANSWER. The notebook asks this game (CATCHUP ASK, queued as a
   notebook message and applied here by the drain: MAIN THREAD, a running world) for what it owns in the listed sectors, on
   behalf of a game that has just come to have them in its delivery area. The walk is AnnouncePass's own (this game's
   adopted rows, IsUidMine, the same plausibility tests).
   M7a: each character of mine standing in those sectors is decided by cooplive::CatchupCharDecide (AnnounceDecide with the reporter
   GAINED). RESEND: its full state goes to the asker ONLY, by LIVE SLOT (CatchupSendState). SPAWN (not announced, another game now
   holds the area): announced to the notebook now, route AREA, exactly as the pass would a second later. UNLOAD / KEEP: left to the pass.
   M7a2: a repeated (slot, ask) is not answered again (item 7); a character whose hand-over is in flight is HELD - named in the END so the
   asker's sweep keeps its copy, and re-sent to the asker when the hand-over settles (item 2); INTENT rides with the state (item 9). The
   asker is answered last with LIVE SLOT CATCHUP_END {ask number, characters sent, the sectors asked, the uids held}. */
void WorldsyncCatchupAsk(const std::vector<char>& payload)
{
    cooplive::CatchupMsg a;
    if (!cooplive::CatchupDecode(payload.empty() ? 0 : &payload[0], payload.size(), &a) || a.kind != (unsigned int)cooplive::kCatchupAsk)
    { StoreNoteCatchupAnswer(false, false, 0); DebugLog("[ADOPT] catch-up: a malformed CATCHUP ASK - not answered"); return; }
    static long s_cuAnsweredGen = 0;   /* fold 1 item 6 [m7a2f-ws3]: the list is per world-server link - a restarted world server asks from 0 again */
    if (!cooplive::CatchupAnswerFirstOnLink(&g_cuAnsweredRecent, &s_cuAnsweredGen, StoreNotebookLinkGen(), a.slot, a.askNo))
    {
        ++g_cuDedup;
        SW_DEVLOG("[ADOPT] catch-up #" + S((long long)a.askNo) + " for slot " + S((long long)a.slot) + ": already answered - not answered twice (catchUpState dedup " + S(g_cuDedup) + ")");
        return;
    }
    SquadLeadReannounce(a.keys);   /* M7a A1 build 1 [a1b1-ws0] [review F7]: a game that newly has the area hears the leaders of the squads there again (handoff.cpp; fold 1 [a1b1f1-ws0] [F5]: only those) */
    std::set<int> want(a.keys.begin(), a.keys.end());
    long long mine = 0, resent = 0, announced = 0, failed = 0, held = 0;
    cooplive::CatchupEndMsg end; end.askNo = a.askNo; end.keys = a.keys;
    AnnounceSquadGenNext();   /* the ask's walk judges each squad once, with the areas as they stand now */
    for (int i = 0; i < g_adoptedCount && i < kMaxAdopted; ++i)
    {
        const unsigned int uid = g_adoptedRows[i].uid;
        if (uid == 0 || !net::IsUidMine(uid)) continue;
        ::Character* c = 0; Ogre::Vector3 pos; int key = -1;
        if (!CatchupCharReads(uid, &c, &pos, &key) || key < 0 || want.count(key) == 0) continue;
        ++mine;
        std::map<unsigned int, int>::iterator an = g_announced.find(uid);
        const int state = (an == g_announced.end()) ? 1 : an->second;
        int cuWhy = 0;
        const bool cuHeld = AnnounceHeldByOther(c, pos, &cuWhy);
        const int ann = cooplive::CatchupCharDecide(HandoffPendingHas(uid), cuHeld, AnnounceLoadedHere(c, pos), state == 1);
        // PROBE-START: P166
#ifdef SW_DEV_BUILD
        P166Note(kP166Catchup, c, uid, pos, P166DecOfAnn(ann, false), cuWhy);
#endif
        // PROBE-END: P166
        if (ann == cooplive::kCatchupHeld)   /* item 2: the receiver may already run it - named, and re-sent here when the hand-over settles */
        {
            ++held; ++g_cuHeld;
            if (end.held.size() < (size_t)cooplive::kCatchupEndHeldMax) end.held.push_back(uid); else ++g_cuHeldFull;
            if (g_cuHeldFor.size() < kCuHeldForMax || g_cuHeldFor.count(uid) != 0) g_cuHeldFor[uid].insert((int)a.slot); else ++g_cuHeldFull;
            continue;
        }
        if (ann != cooplive::kAnnResend && ann != cooplive::kAnnSpawn) { ++g_cuKept; continue; }
        GameData* gd = 0; Faction* f = 0;
        if (!CatchupWire(c, &gd, &f)) { ++g_cuWireReadFailed; continue; }   /* fold 4: a failed read, not a keep */
        if (ann == cooplive::kAnnSpawn)
        {
            SendContextFor(uid, c);
            if (net::SendSpawn(uid, gd->name, pos.x, pos.y, pos.z, WireFactionName(f, true), false, c)) { WatchLocalRoll(uid); g_announced[uid] = 1; ++announced; ++g_cuAnnounced; PushStateIfDown(uid, c); HandResendOwned(uid); }
            else { ++failed; ++g_cuFailed; }
            continue;
        }
        net::CharStreamToSlot((int)a.slot);   /* RESEND: the asker only */
        if (CatchupSendState(uid, c, gd, f, pos)) { ++resent; ++g_cuResent; }
        else { ++failed; ++g_cuFailed; }
        net::CharStreamToSlot(-1);
    }
    net::CharStreamToSlot(-1);
    const long long sentChars = resent + announced;
    end.count = (unsigned int)sentChars;
    std::vector<char> eb;
    const bool sent = cooplive::CatchupEndEncode(&eb, end) && StoreSendLive(cooplive::kRouteSlot, a.slot, cooplive::kInnerCatchupEnd, eb, true);
    StoreNoteCatchupAnswer(true, sent, sentChars);
    SW_DEVLOG_OR_FAIL(failed > 0 || !sent, "[ADOPT] catch-up #" + S((long long)a.askNo) + " for slot " + S((long long)a.slot) + ": " + S((long long)a.keys.size()) + " sectors, "
             + S(mine) + " of this game's characters stand there - " + S(resent) + " re-sent to that game (SLOT), " + S(announced) + " announced (AREA), "
             + S(held) + " held (a hand-over in flight), " + S(failed) + " failed - CATCHUP_END " + (sent ? "sent" : "NOT sent (no notebook road)"));
}

/* M7a2 item 5 - THE REVERSE CATCH-UP. The notebook has just told THIS game (CATCHUP ASKED) that these sectors are newly in its delivery
   area; the other games there are asked for their characters, and here this game re-sends ITS characters standing in them to the games
   already covering them: route AREA (the stream's own road), each decided as an ASK's are - RESEND = full state, SPAWN = announced,
   HELD / KEEP / UNLOAD = nothing (the pass and the hand-over settle those). MAIN THREAD, a running world (store.cpp). */
void WorldsyncCatchupReverse(unsigned int askNo, const std::vector<int>& keys)
{   /* M7a2 fold 1 item 8 [m7a2f-ws4]: THE PUMP ONLY QUEUES (its rule: it polls and enqueues) - WorldsyncCatchupReverseTick sends */
    if (keys.empty()) return;
    g_cuRevPending.insert(keys.begin(), keys.end()); g_cuRevAskPending = askNo; ++g_cuRevQueued;
    SquadLeadReannounce(keys);   /* M7a A1 build 1 [a1b1-ws1] [review F7]: the reverse catch-up re-announces the squads in its sectors too (plugin state only; [F5]) */
}
/* fold 1 item 8: net::SessionCatchupApplyTick (after the drain) [m7a2f-ap6], MAIN THREAD. One walk of this game's rows over the queued sectors, at most kCuRevBudget characters
   standing there a tick, resuming at the row it stopped at; sectors queued during a walk are walked next. Each character is decided as
   before (CatchupCharDecide). Whether the target game ALREADY holds a character's SPAWN is not known cheaply here - there is no per-game
   acknowledgement - so only CatchupCharDecide's own tests (another game holds the sector, announced) skip one. A row removed mid-walk can
   shift the cursor past one row; the announce pass covers it. */
void WorldsyncCatchupReverseTick()
{
    if (g_cuRevActive.empty() && g_cuRevPending.empty()) return;
    if (!GameplayRunning()) { g_cuRevActive.clear(); g_cuRevPending.clear(); g_cuRevCursor = 0; ++g_cuRevDropped; return; }
    if (EngineWritesBlocked()) return;   /* a load gate: the walk waits */
    if (g_cuRevActive.empty())
    {
        g_cuRevActive.swap(g_cuRevPending); g_cuRevAsk = g_cuRevAskPending; g_cuRevCursor = 0;
        g_cuRevPassResent = 0; g_cuRevPassAnnounced = 0; g_cuRevPassFailed = 0; g_cuRevPassBudgetHits = 0;
    }
    long long done = 0;
    net::CharStreamToSlot(-1);
    AnnounceSquadGenNext();   /* this tick's slice of the walk judges each squad once */
    for (; g_cuRevCursor < g_adoptedCount && g_cuRevCursor < kMaxAdopted; ++g_cuRevCursor)
    {
        const unsigned int uid = g_adoptedRows[g_cuRevCursor].uid;
        if (uid == 0 || !net::IsUidMine(uid)) continue;
        ::Character* c = 0; Ogre::Vector3 pos; int key = -1;
        if (!CatchupCharReads(uid, &c, &pos, &key) || key < 0 || g_cuRevActive.count(key) == 0) continue;
        if (done >= kCuRevBudget) { ++g_cuRevBudgetHit; ++g_cuRevPassBudgetHits; return; }   /* this row is the first one walked next tick */
        ++done;
        std::map<unsigned int, int>::iterator an = g_announced.find(uid);
        const int state = (an == g_announced.end()) ? 1 : an->second;
        int crWhy = 0;
        const bool crHeld = AnnounceHeldByOther(c, pos, &crWhy);
        const int ann = cooplive::CatchupCharDecide(HandoffPendingHas(uid), crHeld, AnnounceLoadedHere(c, pos), state == 1);
        // PROBE-START: P166
#ifdef SW_DEV_BUILD
        P166Note(kP166CatchupRev, c, uid, pos, P166DecOfAnn(ann, false), crWhy);
#endif
        // PROBE-END: P166
        if (ann != cooplive::kAnnResend && ann != cooplive::kAnnSpawn) continue;
        GameData* gd = 0; Faction* f = 0;
        if (!CatchupWire(c, &gd, &f)) { ++g_cuWireReadFailed; continue; }   /* fold 4: counted, as the ask's are */
        if (ann == cooplive::kAnnSpawn)
        {
            SendContextFor(uid, c);
            if (net::SendSpawn(uid, gd->name, pos.x, pos.y, pos.z, WireFactionName(f, true), false, c)) { WatchLocalRoll(uid); g_announced[uid] = 1; ++g_cuRevPassAnnounced; PushStateIfDown(uid, c); HandResendOwned(uid); }
            else ++g_cuRevPassFailed;
            continue;
        }
        if (CatchupSendState(uid, c, gd, f, pos)) ++g_cuRevPassResent; else ++g_cuRevPassFailed;
    }
    ++g_cuReverse; g_cuReverseChars += g_cuRevPassResent; g_cuReverseAnnounced += g_cuRevPassAnnounced; g_cuFailed += g_cuRevPassFailed;
    /* fold 4 (T760 V7): a round that stopped at the budget is written too, so a round that sent nothing can be read */
    if (g_cuRevPassResent + g_cuRevPassAnnounced + g_cuRevPassFailed > 0 || g_cuRevPassBudgetHits > 0)
        SW_DEVLOG_OR_FAIL(g_cuRevPassFailed > 0, "[ADOPT] reverse catch-up #" + S((long long)g_cuRevAsk) + ": " + S((long long)g_cuRevActive.size()) + " sectors newly in this game's delivery area - "
                 + S(g_cuRevPassResent) + " of its characters there re-sent (AREA), " + S(g_cuRevPassAnnounced) + " announced, " + S(g_cuRevPassFailed)
                 + " failed (walked in the session tick, " + S(kCuRevBudget) + " a tick, budgetHit " + S(g_cuRevBudgetHit) + ")"
                 + (g_cuRevPassBudgetHits > 0 ? std::string(", budget hits ") + S(g_cuRevPassBudgetHits) + (g_cuRevPassResent + g_cuRevPassAnnounced + g_cuRevPassFailed == 0 ? ", all kept" : "") : std::string()));
    g_cuRevActive.clear(); g_cuRevCursor = 0;
}

/* M7a2 item 2 - A HAND-OVER SETTLED (handoff.cpp: its ACK - before a taken member is released - or its abandonment). A character a
   catch-up held back is re-sent to each asker it was held from WHILE IT IS STILL THIS GAME'S: an aborted hand-over leaves it here, and a
   completed one is followed by this game's OWNER_MOVED (net::ReleaseLocalOwner), on the same road, after this state. */
void WorldsyncCatchupHandoverSettled(unsigned int uid)
{
    std::map<unsigned int, std::set<int> >::iterator h = g_cuHeldFor.find(uid);
    if (h == g_cuHeldFor.end()) return;
    std::set<int> slots; slots.swap(h->second); g_cuHeldFor.erase(h);
    ::Character* c = 0; Ogre::Vector3 pos; int key = -1; GameData* gd = 0; Faction* f = 0;
    if (!net::IsUidMine(uid) || !CatchupCharReads(uid, &c, &pos, &key) || !CatchupWire(c, &gd, &f)) { ++g_cuHeldReleased; return; }
    long long sentN = 0;
    for (std::set<int>::const_iterator s = slots.begin(); s != slots.end(); ++s)
    {
        const int to = net::CharStreamSlotFor(*s);   /* the asker alone: LIVE SLOT, or the session link when that is the road and the asker its peer */
        if (to == -2) { ++g_cuFailed; continue; }
        net::CharStreamToSlot(to);
        if (CatchupSendState(uid, c, gd, f, pos)) { ++sentN; ++g_cuHeldResent; } else ++g_cuFailed;
        net::CharStreamToSlot(-1);
    }
    SW_DEVLOG("[ADOPT] catch-up: uid=" + S((long long)uid) + " held back by a hand-over in flight - the hand-over settled, its state re-sent to "
             + S(sentN) + " of " + S((long long)slots.size()) + " askers (M7a2)");
}

/* A RESEND ASK, THE OWNER'S SIDE. Another game lost its copy of these characters of mine (its engine put the copy away) or
   never got one, and the character stands in an area loaded there. The announce mark here still reads "sent", so neither the
   announce pass nor a catch-up (which fires only for sectors newly in that game's delivery area) would send it again: each uid is
   decided by lostcopy::ResendOwnerVerdict, and a SENT one's full state goes to that game alone (that game's SPAWN check decides by its
   live engine whether the copy is made or the uid booked). Counted on the catchUpState line (resendAsk[...]); the caller logs the
   round. */
/* (its counters g_rsAskUids .. g_rsFailed are defined beside CharAreaKeyNow, before the catchUpState line that prints them) */
void WorldsyncResendAsk(int streamSlot, int askerSlot, const std::vector<unsigned int>& uids, std::vector<int>* verdicts)
{
    if (verdicts == 0) return;
    verdicts->clear();
    for (size_t i = 0; i < uids.size(); ++i)
    {
        const unsigned int uid = uids[i];
        ++g_rsAskUids;
        const bool mine = net::IsUidMine(uid);
        std::map<unsigned int, int>::const_iterator an = g_announced.find(uid);
        const bool announced = an == g_announced.end() || an->second == 1;   /* an absent uid reads as announced (AnnouncedToPeer's rule) */
        ::Character* c = 0; Ogre::Vector3 pos; GameData* gd = 0; Faction* f = 0;
        const bool reads = mine && CatchupCharReads(uid, &c, &pos, 0) && CatchupWire(c, &gd, &f);
        int v = lostcopy::ResendOwnerVerdict(mine ? 1 : 0, mine && HandoffPendingHas(uid) ? 1 : 0, announced ? 1 : 0, reads ? 1 : 0);
        if (v == lostcopy::kRvHeld)
        {
            ++g_rsHeld;
            /* re-sent to the asker alone when the hand-over settles (WorldsyncCatchupHandoverSettled) */
            if (g_cuHeldFor.size() < kCuHeldForMax || g_cuHeldFor.count(uid) != 0) g_cuHeldFor[uid].insert(askerSlot); else ++g_cuHeldFull;
        }
        else if (v == lostcopy::kRvSent)
        {
            net::CharStreamToSlot(streamSlot);
            const bool ok = CatchupSendState(uid, c, gd, f, pos);
            net::CharStreamToSlot(-1);
            if (ok) ++g_rsSent; else { ++g_rsFailed; v = lostcopy::kRvFailed; }
        }
        else ++g_rsRefused;
        verdicts->push_back(v);
    }
    net::CharStreamToSlot(-1);
}

/* A ROW THAT NO LONGER NAMES A COPY. The creation core keeps a SPAWN from making a twin while the uid has a row; a copy whose area
   streamed out keeps its row (retired) and comes back through P034's restore. A row gives way (lostcopy::StaleRowGivesWay) only for
   the SPAWN this game asked for, when two witnesses agree the object is gone - its handle does not resolve to it, and it is not in
   the engine's list of running characters (P034's own pair) - and the SPAWN's spot is loaded here by the engine's zone byte. */
bool WorldsyncCopyRowStale(unsigned int uid, float x, float y, float z)
{
    if (!net::LostCopyAsked(uid) || net::IsUidMine(uid)) return false;   /* only the SPAWN this game asked for, of another game's uid */
    if (!PlausiblePtr(coop::GameWorldPtr())) return false;
    const void* raw = SpawnedRawObject(uid);
    if (raw == 0) return false;
    bool resolves = true, found = false;
    for (int i = 0; i < g_adoptedCount && i < kMaxAdopted; ++i)
    {
        const Adopted& row = g_adoptedRows[i];
        if (row.uid != uid || row.obj != raw) continue;
        found = true;
        resolves = !ObjIdValid(row.id) || (const void*)ResolveObjId(row.id) == raw;   /* a row that never had a handle cannot be judged: kept */
        break;
    }
    if (!found) return false;   /* no liveness row to judge by: kept */
    bool running = false;
    const GameHashSet< ::Character*>::type& live = coop::GameWorldPtr()->activeCharacters();
    for (GameHashSet< ::Character*>::type::const_iterator li = live.begin(); li != live.end(); ++li)
        if ((const void*)*li == raw) { running = true; break; }
    return lostcopy::StaleRowGivesWay(1, 0, IsRetiredObject(raw) ? 1 : 0, resolves ? 1 : 0,
                                      running ? 1 : 0, ZoneBuildingsInHereTri(x, y, z) == 1 ? 1 : 0) != 0;
}

/* A character the engine gave a new handle, proven the same by the liveness check (spawn.cpp RehandleVerdict): its liveness rows
   that hold a handle take the new one, so P034's resolve asks the handle the character carries now. Returns the rows changed.
   MAIN THREAD. */
int WorldsyncRenoteHandle(unsigned int uid, const void* obj, unsigned int index, unsigned int serial, unsigned int container, unsigned int stamp)
{
    int n = 0;
    for (int i = 0; i < g_adoptedCount && i < kMaxAdopted; ++i)
    {
        Adopted& row = g_adoptedRows[i];
        if (row.uid != uid || row.obj != obj || !ObjIdValid(row.id)) continue;
        row.id.index = index; row.id.serial = serial; row.id.container = container; row.id.containerStamp = stamp;
        ++n;
    }
    return n;
}

// review-session S6 - THE PEER IS GONE; NOTHING HERE HAS BEEN TOLD ANYTHING ANY MORE.
//
// The adopted rows STAY: they name OUR characters, which are alive, still ours, and still adopted.
// What dies with the link is the per-uid answer to "has the peer been told about this uid", because
// the peer that was told is gone and a reconnect is a peer that knows nothing.
//
// **The marks are set to 0, NOT erased**, and that direction is the whole point. `AnnouncedToPeer`
// treats an ABSENT uid as announced (the pre-gate default for rows adopted before M-A step 2), so
// clearing the map would open the MOVE/STATE/INTENT gate for every uid at the moment the new peer
// has none of them - exactly the "MOVE refused ... owner unknown" flood H030 closed. Explicitly
// unannounced is the honest state, and the link-up re-announce turns them back on one by one.
//
// `g_reannounceAt` is reset because a walk in progress belongs to the dead session, and
// `g_linkWasUp` because the up-edge that starts the next walk must fire even if the link comes back
// before the next worldsync tick - the drop would otherwise never be seen here at all.
// Touches no engine memory. MAIN THREAD.
int WorldsyncPeerGone(int slot)
{
    for (int i = 0; i < g_adoptedCount && i < kMaxAdopted; ++i)
        if (g_adoptedRows[i].uid != 0) g_announced[g_adoptedRows[i].uid] = 0;
    for (std::map<unsigned int, int>::iterator it = g_announced.begin(); it != g_announced.end(); ++it)
        it->second = 0;

    g_reannounceAt = -1;
    g_linkWasUp    = false;
    /* W1-b: the SESSION peer is gone, so every area it was carried as holding in the effective map goes with it. This is the only
       caller besides PLAYER_GONE (WorldsyncPlayerGone, M8): a notebook link-down does NOT forget it - the peer did not go anywhere when the notebook did (T240), and
       forgetting there would read it as holding nothing on the restarted notebook's first map. (M2 deleted the relay-absent
       HostNote path; the map is carried unchanged through a notebook outage - the freeze rule in AnnouncePass.) */
    HandoffRevokesPlayerGone(slot);   /* fold 2 [a1b2f2-ws0] [review G2]: the REVOKEs waiting from the departed peer and owed to it drop */
    HandedOverForgetPlayer(slot);   /* the squads handed to the departed link peer leave the squad index (every squad while its slot is unknown) - drained on the main thread (handoff.cpp) */
    coop::ZonesForgetEffectiveMask(slot);   /* M8: only the departed link peer's bit when its slot is known; every bit, as before, while it is not */

    const int marks = (int)g_announced.size();
    SW_DEVLOG("[ADOPT] peer gone: " + S((long long)marks) + " uids marked NOT announced (the rows"
             " themselves are ours and are kept); a re-announce starts on the next link-up edge");
    return marks;
}
/* M8: PLAYER_GONE {slot} - that player's loaded bit, its REVOKEs and the squads handed to it. The announce marks are the SESSION link's
   (they re-announce this game's own uids to the peer on that link), and a player leaving through the notebook says nothing about that
   link. Returns the bits armed. */
int WorldsyncPlayerGone(int slot)
{
    HandoffRevokesPlayerGone(slot);   /* fold 2 [a1b2f2-ws1] [review G2]: the REVOKEs waiting from that player and owed to it drop */
    HandedOverForgetPlayer(slot);     /* the squads this game handed to that player are this game's again; every other player's stay handed */
    return coop::ZonesForgetEffectiveMask(slot);
}
/* M8 review F2: THE SESSION LINK'S DOWN EDGE clears the link-up latch at once (net/session.cpp SessionOnLinkDown). WorldsyncPeerGone
   clears it too, but it runs from the QUEUED peer-gone action - and a drop + reconnect before the drain discards that action, so
   WorldSyncTick read UP on both sides of the gap and never re-announced, while the other game's sweep of that discarded action had
   removed its copies of our characters: they stayed gone for the session. Cleared at the edge, every reconnect is a link-up edge here
   and re-announces. The announce marks stay WorldsyncPeerGone's business. Touches no engine memory. MAIN THREAD. */
void WorldsyncOnSessionLinkDown() { g_linkWasUp = false; }

} // namespace coop


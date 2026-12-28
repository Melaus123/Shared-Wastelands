// P4 - town squad generation (decision 25; F466/F500; docs/persistence-service.md §17)
#include "towngen.h"
#include "addresses.h"   /* P8h: kXxxRva below is filled from the address table, not hard-coded */
#include "zones.h"          // SectorOf, HostHoldsSectorTS, ZonesInitLocks
#include "net/session.h"    // SessionIsHost, SessionLinked
#include "handoff.h"        /* T-1 B1: CopySquadKeepAwake - owner 110, from the 0x6BA810 pre-hook */
#include "store.h"          // StoreRecordCreated (P4e)
#include "config.h"         /* E38 (e) / decision 43: RoleIsSingle - a lone game has no notebook and refuses nothing */
#include "ai_spike.h"       /* GetTarget: this game's player character (the TEST-ONLY `townfill force` lever) */
#include "../common/recruitmult.h"   /* recruit3: the recruitmult values, the multiplier and the hire-list test - the SAME header the notebook and the offline suite compile */
#include "coop_log.h"
#include "hooks.h"   /* mig1: coop::AddHook (own MinHook) */
#include "game/RootObjectBase.h"
#include <Windows.h>
#include <set>
#include <map>
#include <cmath>
#include <limits>
#include <vector>
#include <string>
#include <cstring>
#include <cstdio>
#include <cstdlib>   /* T-1555 raidqueue: strtod */
#include <intrin.h>   // _ReturnAddress: the caller of each creation (first-only per RVA)
#include "game/Character.h"   /* refill1: the character update list walk (as items.cpp captlist / spawn.cpp roster full) */
#include "game/GameWorld.h"   /* refill1 */
#include "playerfaction.h"      /* refill1: the nearby rule's player test (this game's own and every other player's stand-in faction) */
#include "../common/towntime.h"   /* T-4: the town's 5-day rebuild clock as one world-server record - the SAME header the world server and the offline suite compile */
#include "../common/raidrollrec.h"   /* T-1497 fix 2 (F2212): the stand-in raid roller's timer and repeat stamps for an offline owner as one world-server record per (raiding faction, owner) */
#include "../common/raidcamprec.h"   /* T-1555 (F2386 design A): one raid campaign as one world-server record - the claim at the start, the writes at each change */
#include "../common/townverwire.h"   /* TvKey: the placed-town key - a raid campaign record's target key for a town no player owns */
#include "../common/townrebuild.h"   /* towns2: the game's marker rule, the 5-day timer, the version wait, the sight test and the group verdict - the SAME header the offline suite compiles */
#include "worldstate.h"                /* towns2: WorldStateGeneration - a named character's state changed */
#include "townver.h"                   /* towns2: TownVerAskOthers - the engine's own version test (T-640 D1) */
#include "game/hand.h"   /* towns2: hand::getSquad / hand::asBuilding */
#include "../common/townpending.h"   /* T-580: which notebook notes hold a town's creation back - the SAME header the store and the offline suite compile */
#include "../common/townreoffer.h"   /* T-392 (owner 335 a): the set-aside causes and the re-offer decision - the SAME header the offline suite compiles */
#include "../common/layouthold.h"   /* T-966: whether the re-run holds the interior's plan load - the SAME header the offline suite compiles */
#include "../common/townpop.h"   /* T-1590: one town's or nest's population state as one world-server record - the SAME header the world server and the offline suite compile */
#include "../common/owedpop.h"   /* T-581: the owed town populations kept on the world server - the SAME header the world server and the offline suite compile */
#include "../common/tplnobody.h"   /* T-1090: whether a building's resident template makes anyone - the SAME header the offline suite compiles */
#include "../common/barwire.h"  /* refill1: the shared bar record, the due decision and the per-entry counts - the SAME header the notebook and the offline suite compile */
#include "../common/townrefill.h"   /* each town's recorded losses, the record tally and the one-refill decision - the SAME header the world server and the offline suite compile */
#include "../common/emptytown.h"   /* the unexplained-empty-town facts, verdict, once-per-town rule and line - the SAME header the offline suite compiles */

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
#include "../common/causelines.h"   /* T-1610 b: the [RECRUIT] bar roll line's gate key */
static swlogbudget::Gate s_rlErLines;   /* [TOWN] er line */
static swlogbudget::Gate s_rlRfLines;   /* [TOWN] rf line */
static swlogbudget::Gate s_rlRrRecLines;   /* [TOWN] rr record line */
static swlogbudget::Gate s_rlT1261Lines;   /* [TOWN] nobody holds the */
static swlogbudget::Gate s_rlT2Lines;   /* [TOWN] t2 line */
static swlogbudget::Gate s_rlT392RepairLines;   /* [TOWN] repair kind */
static swlogbudget::Gate s_rlT591WaitLines;   /* [TOWN] reoffer kind */
static swlogbudget::Gate s_rlT798GroupFaultLines;   /* [TOWN] residents check */
static swlogbudget::Gate s_rlT798WhyLines;   /* [TOWN] reoffer kind */
static swlogbudget::Gate s_rlT805BuyLines;   /* [TOWN] buy held key */
static swlogbudget::Gate s_rlT966Lines;   /* [TOWN] T-966 rerun plan */
static swlogbudget::Gate s_rlTfFillLines;   /* [TOWNFILL] town */
static swlogbudget::Gate s_rlTtCapLines;   /* [TOWNTIME] */
static swlogbudget::Gate s_rlTtLines;   /* [TOWNTIME] line */
static swlogbudget::Gate s_rlTtPeriodLines;   /* [TOWNTIME] TEST-ONLY period */
static swlogbudget::Gate s_rlWhyLines;   /* [TOWN] keyless wait */
static swlogbudget::Gate s_rlWsStaleLines;   /* [SPAWN] wander stale snapshot */
namespace coop { int StoreGroupRunner(void* platoon, int* otherRunner, int* listHeld); }   /* T-4 design (d) (store.cpp): the writer rule's runner of a town group */
#include "../common/areadrop.h"    /* the area map's frozen answer (kAreaFrozen), told apart from "not held" */
#include "../common/raidnow.h"    /* the TEST-ONLY raidnow lever's argument and timer value, and the raid creation line gate - the SAME header the offline suite compiles */
#include "../common/raidsquad.h"   /* T-1122 own raid squads: the gate's raid allowance - the SAME header the store and the offline suite compile */
#include "../common/raidroll.h"   /* T-1122 roller (owner 1577 c): the cover, presence, pick, call-off and hide decisions - the SAME header the offline suite compiles */
#include "team.h"   /* T-1122 roller: TeamSameAnyThread / TeamNoOfSlotAnyThread / TeamPlayerName */
namespace coop { void ItemsArtifactsAgain(void* town); }   /* T-1590 review MED 3 (items.cpp): a held artifact hand-out asked again through the hook */
namespace coop { void TownPriceEvent(void* town, int sx, int sy, const std::string& sid, const float* pos, int recordsIn); }   /* items.cpp (items.h): the town's price record written once when none is held */
namespace coop { int ItemsWorldClockHours(double* now); }   /* T-4 fold 2 (items.cpp): the shop record's clock read */
namespace coop { void GroundDiffDue(int sx, int sy, int reason); }   /* items.cpp (items.h): the holder's shared-ground compare asked for an area (any thread) */
namespace coop { int PolicyTeamBaseFactions(void** facs, int* slots, int cap); int PolicyFactionSlot(void* faction); int StoreRaidCampBorrowed(void* camp); void* StoreRaidCampTargetObj(void* camp); }   /* T-1122 roller: policy.cpp / store.cpp */
namespace coop { int BdTownReadPod(void* t, float* pos, int* hand, void** faction); unsigned TlIdOfTownWords(const int* w); unsigned TlResolve(unsigned id); }   /* build.cpp (namespace coop): a town's position, handle words and faction (1 read); the outpost id of a town of this game by its handle words (0 = none known) - MAIN THREAD */
#include "game/Faction.h"   /* raidnow: FactionDirectory::findFactionByName */

#include "../common/wanderspawn.h"   /* T-1235: the [SPAWN] wander line's distances and cap - the SAME header the offline suite compiles */
#include "replicate.h"   /* T-1235: PlayerCharSpots - every player's characters here */
#include "camp.h"        /* T-1235: CampViewPoint - this game's view point and the engine's spot distance */
#include "playerstab.h"  /* T-1235: PlayersTabPlayerWords - a player's name by slot */
#include "game/Faction.h"   /* T-1235: Faction::getName (main thread) */
/* PROBE-START: P385 */
#include "../common/campwire.h"   /* P385: CampKey - a camp's name on every game */
#include "../common/lairask.h"    /* P385: when a camp's request is written, and the lines - the SAME header the offline suite compiles */
#ifdef SW_DEV_BUILD
namespace coop { int P385IsLair(void* town); void P385NearSquads(void* town, float x, float z, swlair::Near* n); }   /* P385: store.cpp */
#endif
/* PROBE-END: P385 */

namespace coop {
/* T-392 (owner 335 a): items.cpp's position key and its resolver (items.h declares the same three) - a building set aside
   is kept by its key and found again by it, never by pointer. */
int  ObjectPositionKey(void* obj, char* out, int cap, const char* suffix, int countIt, int podPos);
void* ObjectByPositionKey(const char* key);
int  ObjectByPositionKeyVerdict();
int  BoxKeyCap();   /* T-392 fold (review H1): items.cpp's kBoxKeyCap - the resolver's own key cap */
int  PlatoonSetHomeBuildingPod(void* platoon, void* building);   /* spawn.cpp: Ownerships::setHomeBuilding for a group, guarded - 1 called, 0 no address or a fault */
int  BuildRowPendingFor(void* building);   /* build.cpp: another game's PLACE or STATE for this piece still waits here - 1 yes, 0 no, -1 key unreadable */
int  BuildKeyPlayerPiece(const char* key);   /* build.cpp, MAIN THREAD: the build records name a player as the owner of the piece at this key - 1 yes, 0 no, -1 not asked */
void RaidRollRecTeardown();   /* T-1497 fix 2 review fold 1: the roller's record tables, below (called from Towns2Teardown) */
void RaidCampRecTeardown();   /* T-1555: the raid campaign record tables, below (called from Towns2Teardown) */
int  BdStandInBasesPod(float* xs, float* zs, float* rs, int* slots, int cap, int* leftOut);   /* build.cpp, MAIN THREAD: T-1235 - every other player's base town here (centre, radius, slot); -1 the list did not read */
namespace {

unsigned long long kCreateRandomUnloadedSquadRva = 0; static coop::AddrReg kCreateRandomUnloadedSquadRva_reg("CreateRandomUnloadedSquad", &kCreateRandomUnloadedSquadRva);   /* P8h: the address table fills this. Steam_1.0.65 0x57EA30 */   // RootObjectFactory::createRandomUnloadedSquad(Faction*, Vector3, ..., TownBase* home (param 4), ..., SquadType (param 13))

// The engine's 13-parameter signature, kept opaque: the first four ride in registers, the rest on the stack, all 8-byte slots.
typedef void* (*CreateRandomUnloadedSquadFn)(void* self, void* faction, void* pos, void* town, unsigned long long p5, void* p6, void* p7,
                                             unsigned long long p8, unsigned long long p9, unsigned char p10, void* p11, unsigned long long p12, unsigned int squadType);
CreateRandomUnloadedSquadFn orig_create = 0;
/* T-515: the step createRandomUnloadedSquad takes first for a squad made for a building (decomp_57ea30:34, then decomp_57e760): from
   the squad template it writes the building's "building designation" (Building+0xC4, only while 0), "public day" (+0xC8) and
   "building ruined" (setDestroyed through vt+0x340 - a ruin destroys every door), and adds one entry per "nest" reference to the
   town's nest list (0x928470 on Town vt+0x268 = the town itself; it appends, so a second call adds the entry twice). */
unsigned long long kBuildingSquadStateRva = 0; static coop::AddrReg kBuildingSquadStateRva_reg("BuildingSquadState", &kBuildingSquadStateRva);   /* Steam_1.0.65 0x57E760 */
typedef void (*BuildingSquadStateFn)(void* building, void* squadTemplate);
BuildingSquadStateFn orig_bldState = 0;
long long g_t515Applied = 0, g_t515Fault = 0, g_t515NoTemplate = 0, g_t515NoHook = 0, g_t515RerunSkipped = 0, g_t515RerunRan = 0;
long long g_t515RefusedApplied = 0;   /* of g_t515Applied: steps taken for a building squad refused by another residents road */
volatile LONG g_t515Lines = 0, g_t515ChangeLines = 0;
const LONG kT515LineCap = 24;          /* "[TOWN] building state" lines for steps that changed neither ruin nor doors, per game process */
const LONG kT515ChangeLineCap = 200;   /* lines for steps that changed the ruin flag or the door count, per game process */
void* volatile g_t515RerunBld = 0;   /* MAIN THREAD: the building the re-offer's populateBuilding is running for, 0 outside it */
volatile long g_t515RerunAtLoad = 0;   /* that building's entry stateAtLoad */
long long g_createdSeen = 0, g_createdRecorded = 0;
static void T580NoteMade(void* p);   /* T-580: defined beside T392PopSector */
static void T581NoteReached();   /* T-581: defined beside T580NoteMade */
static void* CreatedTown(void* p, void* town, unsigned char born) { (void)town; if (p != 0) { ::InterlockedIncrement64(&g_createdSeen); StoreBirthNote(p, born != 0 ? 1 : 0); }   /* the squad's birth flag: createRandomUnloadedSquad's kept byte */ T580NoteMade(p); T581NoteReached(); return p; }   /* F507/decision 29: a group created on ice has no people yet - nothing useful to write down; it reaches the notebook at its first sleep after the host thaws it */
unsigned long long kSpawnTheBarFliesRva = 0; static coop::AddrReg kSpawnTheBarFliesRva_reg("SpawnTheBarFlies", &kSpawnTheBarFliesRva);   /* P8h: the address table fills this. Steam_1.0.65 0x9FBE50 */   // void Town::spawnTheBarFlies() - bar residents via createRandomSquad 0x582F80 (F500's other creation path)
typedef void (*SpawnTheBarFliesFn)(void* town);
SpawnTheBarFliesFn orig_barFlies = 0;
long long g_barFliesSeen = 0, g_barFliesRefused = 0, g_barFliesRefusedUnlinked = 0, g_barFliesAllowed = 0, g_barFliesDeferred = 0, g_barFliesNoTown = 0, g_barFliesLeverOff = 0, g_barFliesOff = 0, g_barFliesDrainFault = 0, g_barFliesDropped = 0, g_barFliesReadFault = 0, g_barFliesDrainOdd = 0;
// decomp_9fbe50: the function ends with *(int*)(Town+0x320) = 0 (param_1 is longlong*, +100 = +0x320) - it consumes its entry list
// (0x98-byte entries at +0x328, read-only in the function; the engine leaves the array allocated with the count zeroed - review-p4f HIGH-2).
// A refusal drains the count the same way: the engine's own end state, nothing leaked. The entries are DESTROYED, not deferred (no other reader).
static int DrainBarFlyListPod(void* town, int* dropped) { __try { const int n = *(int*)((char*)town + 0x320); *(int*)((char*)town + 0x320) = 0; *dropped = (n < 0 || n > 4096) ? 0 : n; return (n < 0 || n > 4096) ? 2 : 1; }   /* review-p4j: a readable count is always zeroed (a refused list must not survive); an implausible one is counted as 0 and flagged 2 */ __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }

typedef void* (*GetPositionFn)(void* obj, float* out);   // TownBase (RootObjectBase) vtbl+0x40: Vector3 out (zones.cpp, F485)

bool g_on = true;
/* F665 (review-p8a H-1) - THIS IS THE NOTEBOOK LINK, NOT THE PEER LINK, AND THE DIFFERENCE WAS A
   REGRESSION FOR REAL PLAY.  P8a's rule is "while there is no notebook link, NOBODY invents" and the
   code tested net::SessionLinked() - the GAME-to-GAME transport, which is LINK_UP only when a PEER has
   connected.  So the ordinary opening of a live session (one person, the notebook up, no friend yet)
   refused every town-carrying creation this game held, and the same latch fired again when a peer
   left.  The load gate P8a's own justification leans on asks the notebook link, and so does this now:
   StoreWelcomedThisLink() && StoreRelayLinked(), which is LinkUp()'s own main-thread-refreshed cache
   (store.cpp) and therefore safe to read from the worker threads these gates run on.  The cause string
   says `no-notebook` for the same reason - `pre-link` named the wrong link. */
volatile long g_linkedCached = 0;   // review-p4b MEDIUM-1: refreshed on the tick; workers read this rather than dereferencing a link object the main thread deletes
/* DECISION 48 (P8a), THE THREE NUMBERS THAT ANSWER IT, each spanning BOTH creation gates (town squads and bar
   residents) so "did the holder generate, and who refused what" is three numbers and not six role-shaped ones.
   g_hostCached and g_clientMode are GONE with the roles they served (build/read-host-audit.md C1/C3). */
long long g_holderGenerated = 0, g_refusedNotHolder = 0, g_refusedNoMap = 0;
/* P97 (p97-towngen): towngenFallbackLowerSlot is RETIRED - it had no writer since T-392 (owner 337 a) - so a
   readout writes ABSENT for it and not zero. */
/* P8e-b (review-p8e C-2) - THE RE-OFFER PASS IS GONE; THIS TABLE ONLY COUNTS NOW.
   F666 added a 1 Hz pass that re-offered a DEFERRED bar list by calling detour_barFlies on a Town*
   cached for up to 32 s, which reached Town::spawnTheBarFlies 0x9FBE50 with no SEH around it, on the
   MAIN thread, with no test that the town's zone was the one being activated.  The engine's own and
   only caller (ZoneMapContent::_activate -> populateAllTheBuildings, on the loadPhase2 thread)
   resolves the Town through a HANDLE every pass and calls only for the zone it is activating.
   TOWN LIFETIME IS THE UNKNOWN (review-p4x: whether Town objects are ever destroyed is not
   established), and a main-thread call through a cached pointer cannot be made safe by SEH - a
   __try around a call into an object that has been freed protects the access violation, not the
   half-executed engine work behind it.  So the re-offer is left to the engine's own zone
   re-activation, which is where it came from, and the DEFERRALS ARE COUNTED instead: the next run
   measures how often a deferral actually had to wait, which is what decides whether this is worth
   any further engineering at all.
   NOTHING IN THIS TABLE IS EVER DEREFERENCED.  A Town* is stored and compared as an identity token
   and no read, virtual call or engine call is made through it; it is cleared at every world teardown
   for the same reason it always was - a pointer belongs to the world that made it, and a recycled
   address must not be counted as the same town. */
/* T-392 fold (owner 317 a, 2026-10-01): the table GROWS as needed and never refuses. It was 64 fixed rows, and one overflow
   made BarPendOwes answer "owed" for every town for the rest of the world. Town* (an identity token, as above) -> tries,
   under g_tgLock (the bar gate may run on any thread). */
std::map<void*, long> g_barPend;
long long g_barPendOverflow = 0;   /* T-392 fold: nothing overflows any more - it stays 0, kept so a readout does not take an absent field for a zero (F172) */
/* THE DEFERRAL MEASUREMENT.  `towns` is how many distinct towns deferred at least once, `repeat` how
   many deferrals landed on a town that was already waiting, and `answered` how many waiting towns a
   LATER pass - the engine's own, since nothing else calls the gate now - went on to answer.  A run
   with towns > 0 and answered == 0 is the case the deleted re-offer existed for, and it would be the
   evidence for building a safe one; the three are separate because they are three different events
   (6a lesson 1). */
long long g_barDeferredTowns = 0, g_barDeferredRepeat = 0, g_barDeferredAnswered = 0;
/* P8a (the roster's spawnCause): the group ids THIS game's town-generation hook allowed, matched by STRING
   because the returned pointer is not established to be the object ActivePlatoon+0x78 names and a recycled
   address would answer for the wrong character.  Bounded, and cleared at every world teardown beside the keys. */
const size_t kTownGenIdCap = 4096;
std::set<std::string> g_tgCreatedIds; long long g_tgIdOverflow = 0;
/* PROBE-START: P085 - allowed town creations per sector (x*64+y), all types and type 2 (residents); cleared at teardown */
volatile LONG g_p085Squads[4096]; volatile LONG g_p085Residents[4096];
/* PROBE-END: P085 */
long long g_refusedOff = 0, g_allowedOff = 0, g_noLeaseOff = 0, g_readFaultOff = 0, g_refusedUnlinkedOff = 0, g_refusedNoLease = 0, g_refusedNoLeaseOff = 0;   // review-p4b HIGH-2: the off-thread share of each lease bucket
long long g_seen = 0, g_refused = 0, g_refusedUnlinked = 0, g_allowed = 0, g_noTown = 0, g_noLease = 0, g_readFault = 0, g_offThread = 0, g_unlinkedAllowed = 0, g_leverOff = 0;
CRITICAL_SECTION g_tgLock; bool g_tgLockInit = false;
unsigned long long g_callerRvas[16]; int g_callerCount = 0; long long g_callerOverflow = 0;   /* review-p4h/p4j: CALLS whose key was absent after the table filled (calls, not distinct keys) */   // first-only per (caller RVA, town != 0, thread) - review-p4b MEDIUM-2
void TgLockInit() { if (!g_tgLockInit) { ::InitializeCriticalSection(&g_tgLock); g_tgLockInit = true; } }
/* T-1076 (owner decision 1076 c): THE TOWN-FILL GATE COUNTS ALL OF THIS GAME'S PLAYER CHARACTERS AND JUDGES A TOWN ONCE ITS AREA
   HAS LOADED. `ring1Party` = load-time town gate answers (squads, bar, residents) that invented only because a NON-followed
   player character of this game stands beside the area;
   `gateMidLoad` = bar lists / buildings set aside with cause `loading` (the area not yet in this game's loaded list);
   `reJudgedOnLoad` = those the town's check-up then judged with the area in the list;
   `waitingLoading` = the ones still waiting: g_t1076Loading ("res|<building key>") and g_t1076LoadingBars (the Town*, the identity
   g_barPend keeps a set-aside bar list by - compared, never dereferenced - so no town id read is needed), under g_tgLock. An entry
   leaves when its check-up judges it with the area loaded, or when the work is settled any other way (T392ResErase, the owed-row
   settles, BarPendClear), and both sets are cleared at the world teardown with the T-392 tables. */
/* T-1261 (owner decision 1531): `ring1Party` can only read 0 from this build on - the creation gates ask MayMakeFromView (the named
   holder only), so a ring 1 no longer lets any town gate make people. The position is kept so a readout does not shift. */
long long g_t1076Ring1Party = 0, g_t1076MidLoad = 0, g_t1076ReJudged = 0;
std::set<std::string> g_t1076Loading;
std::set<void*> g_t1076LoadingBars;
/* T-1261 (owner decision 1531, H-T1261-preholder): A CREATION REFUSED BECAUSE NOBODY HOLDS THE AREA YET. Only the game the world
   server names the area's holder makes a town's people, so a gate asked before the naming refuses. What asks again depends on the
   road (T-1261 fold, review LOW 3 - only the set-aside kinds are re-offered after the naming):
   kind 0 squad - refused, never set aside. A town's roaming / military group (createRandomUnloadedSquad 0x57EA30 from 0x8F7190, the
     spawner round of ZoneManager::spawnChecksUpdateThreaded 0x8F8370, every 2 s, and from 0x8F7870 on Town::_NV_periodicUpdate
     0x92BE50) is asked for again by those two while the area stays loaded (F500 / F524); so is a group with no home town (the
     spawner). The fourth caller, FactionWarMgr::_generateForcesForTown 0x9C3280 (a war force), retries up to 99 times inside its
     own call (decomp_9c3280.txt:88-91) and then gives up. A building's residents do not reach this refusal: the residents gate sets
     the building aside first (kind 1), and the engine never tops resident groups up (F956).
   kind 1 residents and 2 bar crowd - set aside as `nobody` / `loading`; the town's check-up offers them again once the area is
     named (townreoffer::Decide).
   kind 3 character - the character factory's member refused (worldgen.cpp detour_createRandomCharacter, a player-faction pass not
     counted); the engine's caller skips it, as for a no-map refusal. A sleeping group's per-frame wake does not get here - store.cpp
     holds it until the naming (loadedzones::WakeWaitsForNaming); the roads that still can are listed at worldgen.cpp LeafGatedAt.
   nobodyYetDeferred[...] on the [TG] line counts every one; the first 5 per kind PER WORLD are logged (the cap is reset at the world
   teardown). ANY THREAD (the squad and character gates run on the engine's workers). */
const int kT1261Kinds = 4;
long long g_t1261NobodyYet[kT1261Kinds] = { 0, 0, 0, 0 };
volatile LONG g_t1261Lines[kT1261Kinds] = { 0, 0, 0, 0 };
/* T-1261 fold (review LOW 4): set-aside residents / bar crowds the town's check-up kept waiting because the game named the area's holder
   has not reported it loaded yet (an unconfirmed naming) - they are not settled as another game's until it has (T1261HolderConfirmedWait).
   MAIN THREAD (the check-up). */
long long g_t1261OtherUnconfirmed = 0;
static void T1076MarkLoading(const std::string& k)
{
    ::InterlockedIncrement64(&g_t1076MidLoad);
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_t1076Loading.insert(k); ::LeaveCriticalSection(&g_tgLock);
}
static void T1076ReJudge(const std::string& k, int loadedHere)   /* MAIN THREAD (the town's check-up) */
{
    if (loadedHere != 1) return;   /* still loading: it keeps waiting */
    bool was = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); was = g_t1076Loading.erase(k) != 0; ::LeaveCriticalSection(&g_tgLock);
    if (was) ::InterlockedIncrement64(&g_t1076ReJudged);
}
static void T1076MarkLoadingBar(void* town)
{
    if (town == 0) return;
    ::InterlockedIncrement64(&g_t1076MidLoad);
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_t1076LoadingBars.insert(town); ::LeaveCriticalSection(&g_tgLock);
}
static void T1076ReJudgeBar(void* town, int loadedHere)   /* MAIN THREAD (the town's check-up) */
{
    if (loadedHere != 1) return;   /* still loading: it keeps waiting */
    bool was = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); was = g_t1076LoadingBars.erase(town) != 0; ::LeaveCriticalSection(&g_tgLock);
    if (was) ::InterlockedIncrement64(&g_t1076ReJudged);
}
/* the work was settled (made, answered for another game, gone, faulted or given up): it no longer waits on its area loading */
static void T1076Forget(const std::string& k) { TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_t1076Loading.erase(k); ::LeaveCriticalSection(&g_tgLock); }
static void T1076ForgetBar(void* town) { TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_t1076LoadingBars.erase(town); ::LeaveCriticalSection(&g_tgLock); }
static long long T1076LoadingNow() { long long c = 0; TgLockInit(); ::EnterCriticalSection(&g_tgLock); c = (long long)(g_t1076Loading.size() + g_t1076LoadingBars.size()); ::LeaveCriticalSection(&g_tgLock); return c; }
static std::string JsonEsc(const std::string& s) { std::string o; o.reserve(s.size() + 4); for (size_t i = 0; i < s.size(); ++i) { const char c = s[i]; if (c == '"' || c == '\\') { o += '\\'; o += c; } else if ((unsigned char)c < 0x20) o += ' '; else o += c; } return o; }   /* review-p4p M: verdict.py drops malformed JSON silently */
std::set<std::string> g_allowedTowns;   /* P4p: towns whose first ALLOWED creation was recorded (with the new group's id) */
long long g_refusedPending = 0, g_barFliesDeferredPending = 0;   /* decision 34 */
// PROBE-START: P025
/* P025 (F527/E13): DebugLog is not thread-safe and this detour runs on worker threads, so the probe is latched the way the
   refusal log beside it already is - a bounded number of lines, claimed with an interlocked increment. */
volatile LONG g_p025Refused = 0, g_p025Allowed = 0;
// PROBE-END: P025
std::set<std::string> g_refusedTowns;   // the refusal KEYS (town x cause: '', ' (stale lease)', ' (pre-link)', ' (bar residents)'), first-only log per key per world
std::map<std::string, long long> g_refusedByTown;   // per-town refusal counts (the report), under g_tgLock
/* T-580: the notebook-pending refusals are logged at the first and then at the first after every 5 minutes, per key (townpending::LogDue);
   towns the notebook lists only from areas that do not hold them are counted per town (pendingElsewhere[...] in the report). Under g_tgLock. */
std::map<std::string, DWORD> g_pendingLogAt; std::map<std::string, long long> g_elsewhereByTown; long long g_pendingElsewhere = 0;
// P6j (verify-p6c MEDIUM-2): the teardown refusals, at both gates. Both are SPANS inside the refusal counters they
// sit in (g_refused and g_barFliesRefused), not new buckets, so the [TG] identity below is unchanged - they say how
// many of those refusals were the engine freeing the world rather than an answer about the area.
long long g_refusedTeardown = 0, g_barFliesTeardown = 0;
// PROBE-START: P027
/* P027 (verify-p6c HIGH-2): the bar-fly refusal's inputs. The budget is per TOWN and it is NOT cleared by
   TownGenWorldTeardown, unlike the refusal keys beside it - eight lines about one town is a measurement of that
   town's arrival window, and a world reload must not silently hand it another eight. */
std::map<std::string, long long> g_p027ByTown;
// PROBE-END: P027
DWORD g_mainThread = 0; bool g_mainThreadFromTick = false;   // review-p4a HIGH-2: set on the first TownGenTick (the game's main loop), not at preload

std::string N(long long v) { char b[32]; _snprintf(b, 31, "%lld", v); b[31] = 0; return b; }
static void T1261NobodyYet(int kind, const std::string& town, int sx, int sy, void* caller = 0)
{
    static const char* const kName[kT1261Kinds] = { "squad", "residents", "bar", "character" };
    static const char* const kNext[kT1261Kinds] = { "not set aside - a town's roaming / military group is asked for again by the engine's spawner and the town's update, a war force retries in its own call",
                                                   "set aside - the town's check-up offers it again once the area is named",
                                                   "set aside - the town's check-up offers it again once the area is named",
                                                   "the engine's caller skips the member (caller= names the engine call that asked)" };
    if (kind < 0 || kind >= kT1261Kinds) return;
    ::InterlockedIncrement64(&g_t1261NobodyYet[kind]);
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((::InterlockedIncrement(&g_t1261Lines[kind]), (sw_qd = QuietLogDecide(&s_rlT1261Lines, "[TOWN] nobody holds the", 0, 0)) == kLogGateDrop)) return;
    char cb[48]; cb[0] = 0;
    if (caller != 0) { _snprintf(cb, 47, " caller=0x%llX", (unsigned long long)((uintptr_t)caller - (uintptr_t)::GetModuleHandleA(0))); cb[47] = 0; }
    RateLogOut(sw_qd, std::string("[TOWN] nobody holds the area yet kind=") + kName[kind] + " town=" + (town.empty() ? std::string("-") : town)
             + " sector=" + N((long long)sx) + "," + N((long long)sy) + cb + ": refused - only the named holder makes a town's people; next: "
             + kNext[kind] + "");
}

int TownPosPod(void* town, float* pos)
{
    __try { void** vt = *(void***)town; float v[3] = { 0, 0, 0 }; ((GetPositionFn)vt[8])(town, v); if (v[0] == 0.0f && v[2] == 0.0f) return 0; pos[0] = v[0]; pos[1] = v[1]; pos[2] = v[2]; return 1; }   // (0,0) = no write (review-p4a MEDIUM)
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int SpawnPosPod(const void* pos, float* out);   /* T-580: defined below, beside the T-392 counters */
static int T392PopSector(int* sx, int* sy);   /* T-580: defined below */
/* T-580: A RESIDENTS RE-RUN'S OWN SLOT - its thread (raised for the one synchronous engine call, townpending::InRun), its building's
   area (the fallback the re-offer asked with) and what that call made / had refused notebook-pending. Only the re-run's own
   thread writes the counts, so no other building fill can count for it; the shared building-context slot is not used. */
volatile DWORD g_t580RunTid = 0; int g_t580RunSx = -1, g_t580RunSy = -1; long long g_t580RunMade = 0, g_t580RunPending = 0;
/* T-1099: THE BUILDING A RESIDENTS RE-OFFER RE-RUNS, in the same slot (raised and lowered with g_t580RunTid; named only by
   T392ReofferOne's run - the town refill's run names none): the arguments the re-offer's decision asked the building's own pending
   question with (StoreBuildingPeoplePending), so a creation inside the run asks that same question (T1099CreationAsk); and the
   first note that refused a creation of the run, readable until the next run (a run kept at the bound is parked under it). */
struct T1099Bld { const char* sid; const char* key; void* bt; float x, z; int ax, ay; };
int g_t1099RunBld = 0; char g_t1099RunSid[128] = { 0 }; char g_t1099RunKey[128] = { 0 }; void* g_t1099RunBt = 0; float g_t1099RunX = 0.0f, g_t1099RunZ = 0.0f;
int g_t1099RunAx = -1, g_t1099RunAy = -1; char g_t1099RunHolder[192] = { 0 }; long long g_t1099AskBuilding = 0;
static void T1099SlotSet(const T1099Bld* b)
{
    g_t1099RunHolder[0] = 0;
    g_t1099RunBld = 0;
    if (b == 0 || b->sid == 0 || b->key == 0 || b->key[0] == 0) return;
    std::strncpy(g_t1099RunSid, b->sid, 127); g_t1099RunSid[127] = 0;
    std::strncpy(g_t1099RunKey, b->key, 127); g_t1099RunKey[127] = 0;
    g_t1099RunBt = b->bt; g_t1099RunX = b->x; g_t1099RunZ = b->z; g_t1099RunAx = b->ax; g_t1099RunAy = b->ay;
    g_t1099RunBld = 1;
}
/* owner 809 b: a purchase's held re-offer (TownGenBuyHeld) keeps the groups its run makes (T580NoteMade, on that run's own thread), so
   the buy callback can log each one's new home after the engine's purchase. MAIN THREAD; on only during that run. */
const unsigned kT805BuyCap = 64;
void* g_t805BuyCap[kT805BuyCap]; unsigned g_t805BuyCapN = 0; int g_t805BuyCapOn = 0;
/* T-580 - DECISION 34'S QUESTION FOR ONE TOWN (ANY THREAD). The area asked for (townpending::AskArea): the town's own (its centre,
   TownPosPod); when that will not read, the building context's area on this thread (a re-run's building, else T392PopSector); then
   the creation's spawn position (`pos`, 0 for a bar roll); else -1, and every listed note holds the town (townpending::Holds).
   Returns townpending's answer; a town listed only from areas that do not hold it is counted per town and logged once per town -
   its creation goes on to the area gates. */
static int TownPendingAsk(void* town, const void* pos, const char* sid, char* holder, int holderCap)
{
    float tp[3] = { 0, 0, 0 }; int ax = -1, ay = -1, tSx = -1, tSy = -1, cSx = -1, cSy = -1, sSx = -1, sSy = -1, cOk = 0, sOk = 0;
    const int tOk = TownPosPod(town, tp) != 0 ? 1 : 0;
    if (tOk != 0) { const Sector s = SectorOf(tp[0], tp[2]); tSx = s.x; tSy = s.y; }
    else
    {
        if (townpending::InRun(g_t580RunTid, ::GetCurrentThreadId()) != 0) { cOk = 1; cSx = g_t580RunSx; cSy = g_t580RunSy; }
        else cOk = T392PopSector(&cSx, &cSy);
        if (cOk == 0 && pos != 0 && SpawnPosPod(pos, tp) != 0) { const Sector s = SectorOf(tp[0], tp[2]); sOk = 1; sSx = s.x; sSy = s.y; }
    }
    townpending::AskArea(tOk, tSx, tSy, cOk, cSx, cSy, sOk, sSx, sSy, &ax, &ay);
    const int a = StoreTownPeoplePending(sid, ax, ay, holder, holderCap);
    if (a == townpending::kTownElsewhere)
    {
        ::InterlockedIncrement64(&g_pendingElsewhere);
        bool first = false; TgLockInit(); ::EnterCriticalSection(&g_tgLock); first = g_elsewhereByTown.find(sid) == g_elsewhereByTown.end(); ++g_elsewhereByTown[sid]; ::LeaveCriticalSection(&g_tgLock);
        if (first) DebugLog(std::string("[TG] town '") + sid + "': the notebook lists groups of this town that this game has not placed, none in an area loaded here or in or beside the town's area - does not hold its creations back; they go on to the area gates (first only per town; pendingElsewhere[...] in the report counts them)");
    }
    return a;
}
/* T-1099 - THE PENDING QUESTION ONE TOWN CREATION ASKS (ANY THREAD). On a residents re-offer's own re-run (the main thread, its slot
   naming the building), the building's own question with the arguments the re-offer's decision used (StoreBuildingPeoplePending):
   a note of the town homed at another building does not refuse this building's residents, as it did not hold back the decision.
   Every other creation asks the town's question (TownPendingAsk). */
static int T1099CreationAsk(void* town, const void* pos, const char* sid, char* holder, int holderCap)
{
    if (coop::CampFillHeld(town, holder, holderCap) != 0) return townpending::kTownHeld;   /* a camp just built here whose groups do not have it as their home yet */
    const int inRun = townpending::InRun(g_t580RunTid, ::GetCurrentThreadId());
    if (townpending::CreationAsk(inRun, g_t1099RunBld) == townpending::kAskBuilding)
    {
        ++g_t1099AskBuilding;
        return StoreBuildingPeoplePending(g_t1099RunSid, g_t1099RunKey, g_t1099RunBt, g_t1099RunX, g_t1099RunZ, g_t1099RunAx, g_t1099RunAy, holder, holderCap);
    }
    return TownPendingAsk(town, pos, sid, holder, holderCap);
}
/* T-580: books one notebook-pending refusal under `key`; true = log it now (the first, then the first after every 5 minutes). */
static bool PendingRefusalBook(const std::string& key, bool* firstOut, long long* countOut)
{
    const DWORD now = ::GetTickCount(); bool due = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    *firstOut = g_refusedTowns.insert(key).second; *countOut = ++g_refusedByTown[key];
    { const std::map<std::string, DWORD>::iterator lt = g_pendingLogAt.find(key);
      due = townpending::LogDue(lt != g_pendingLogAt.end() ? 1 : 0, lt != g_pendingLogAt.end() ? (unsigned)lt->second : 0u, (unsigned)now) != 0;
      if (due) g_pendingLogAt[key] = now; }
    ::LeaveCriticalSection(&g_tgLock);
    return due;
}
/* T-392 (owner decisions 2026-10-01: 335 a, 336 a, 337 a) - NO TOWN STAYS EMPTY. The counters of the whole change.
   sectorFromSpawn / sectorFromTown: which position judged a town creation (336 a: where the squad APPEARS; the town's own
   position only when the spawn position will not read). Interlocked where a worker can reach them. */
long long g_t392SecSpawn = 0, g_t392SecTown = 0;
long long g_t392DeferBar = 0, g_t392DeferRes = 0, g_t392ReGen = 0, g_t392ReOther = 0, g_t392ReFilled = 0, g_t392ReGone = 0, g_t392ReFault = 0;
long long g_t392ResSeen = 0, g_t392ResNoTown = 0, g_t392ResNoKey = 0, g_t392SecBuilding = 0, g_t392ReHasRes = 0;
/* T-392 fold (review LOW): INSIDE a populateBuilding call the residents gate let through, the squads it creates belong to the
   BUILDING, so they are judged by the sector the gate judged the building by - not by their own spawn points, or a building
   at a sector border would be used up with nothing created. Set by the gate on the thread it answered on; cleared by
   TownGenResidentsDone when the original returns (worldgen.cpp, __finally). */
volatile DWORD g_t392PopTid = 0; volatile long g_t392PopSx = -1, g_t392PopSy = -1;
/* T-438 (t438-towngen): the gate's "squads set aside" flag - raised with the building-sector context when the gate SETS ASIDE a
   building's residents, because populateBuilding still runs (interior/furniture, owner faction); lowered by TownGenResidentsDone.
   Read only on the thread the context names. The rest feeds the once-per-building line Done writes. */
volatile long g_t392PopAside = 0, g_t392PopAsideN = 0, g_t392PopCnt0 = 0, g_t392PopCnt0Ok = 0;
void* volatile g_t392PopBld = 0; void* volatile g_t392PopTown = 0;
/* the residents gate's area answer (MayMakeFromView, T-1261) for the building its context names - 1 when the gate let the
   building through to be made here; read with that context on the same thread (T591PendingAside), lowered by TownGenResidentsDone.
   pendAside = buildings set aside when one of their squads was refused notebook-pending; pendAsideNoKey = such refusals whose
   building would not read (a plain refusal, as before). */
volatile long g_t591GateMay = 0; volatile LONG g_t591Lines = 0;
long long g_t591PendAside = 0, g_t591PendAsideNoKey = 0;
/* re-offer waits on a holding note; buildings answered "has residents" by a group of their template at the
   building, and at-the-building reads that did not complete. g_t591WaitLines: the named wait lines (first 20) */
long long g_t591WaitOnNote = 0, g_t591HomeGivenAtCheck = 0, g_t591KeylessWaits = 0; volatile LONG g_t591WaitLines = 0;
char g_t392PopSid[128] = { 0 }; char g_t392PopKey[128] = { 0 };
long long g_t392SquadsAside = 0, g_t392AsideRuns = 0, g_t392AsidePopAdd = 0, g_t392RerunPopAdd = 0;
long long g_t392RerunPopUndone = 0, g_t392RerunPopUndoneSum = 0, g_t392RerunPopMismatch = 0, g_t392RerunPopUnread = 0;   /* t438-b-towngen: the generate re-run's own budget add, undone */
std::set<std::string> g_t392AsideLogged;   /* building keys: the once-per-building furniture line; cleared at teardown */
static int T392PopSector(int* sx, int* sy)
{
    if (g_t392PopTid == 0 || g_t392PopTid != ::GetCurrentThreadId()) return 0;
    *sx = (int)g_t392PopSx; *sy = (int)g_t392PopSy;
    return 1;
}
/* T-580: re-runs kept waiting on townpending::RerunKeep, re-runs that reached the bound (KeptGiveUp - now parked, T-1099), kept re-runs per
   building key since it was last un-parked (under g_tgLock). A squad made on a re-run's own thread counts for it (T580NoteMade). */
long long g_t580RerunKept = 0, g_t580RerunGivenUp = 0; std::map<std::string, int> g_t580KeptByKey;
/* T-1099: PARKED residents buildings, by building key (under g_tgLock): a re-run kept at the bound waits for the note that refused it
   (its id, from the run's holder text) instead of being dropped for the session. The check-up, a purchase and the repair skip a parked
   building; the end of every pending-notes publish asks the building's own question again with the decision's arguments and un-parks
   it once that note no longer holds it (TownGenUnparkAfterPublish). Cleared with the world. */
struct T1099ParkRow { std::string sid, note; void* bt; float x, z; int ax, ay; T1099ParkRow() : bt(0), x(0.0f), z(0.0f), ax(-1), ay(-1) {} };
std::map<std::string, T1099ParkRow> g_t1099Parked; long long g_t1099ParkN = 0, g_t1099UnparkN = 0;
static void T580NoteMade(void* p)
{
    if (p == 0 || townpending::InRun(g_t580RunTid, ::GetCurrentThreadId()) == 0) return;
    ++g_t580RunMade;
    if (g_t805BuyCapOn != 0 && g_t805BuyCapN < kT805BuyCap) g_t805BuyCap[g_t805BuyCapN++] = p;   /* owner 809 b: a purchase's run keeps its groups */
}
/* T-581: on the re-run's own thread, every creation the re-run asked for and every one that reached the engine - asked - reached =
   refused by any creation gate, any cause (owedpop::AfterRerun) */
long long g_t581RunAsked = 0, g_t581RunReached = 0;
static void T581NoteReached() { if (townpending::InRun(g_t580RunTid, ::GetCurrentThreadId()) != 0) ++g_t581RunReached; }
/* T-392 (owner 336 a): ANY THREAD. createRandomUnloadedSquad's own spawn position - its third argument, an Ogre::Vector3 by
   pointer (populateBuilding passes the building's spawn point, decomp_57ed90:83-95, 166, 195; the world-squad path 0x8F7190 its own).
   1 = read and plausible; 0 = absent, faulted, not finite, or (0,0) - the caller falls back to the town's position. */
int SpawnPosPod(const void* pos, float* out)
{
    if (pos == 0) return 0;
    __try
    {
        const float* v = (const float*)pos;
        const float x = v[0], y = v[1], z = v[2];
        if (!(x > -1.0e7f && x < 1.0e7f) || !(y > -1.0e7f && y < 1.0e7f) || !(z > -1.0e7f && z < 1.0e7f)) return 0;   /* NaN and infinity fail these too */
        if (x == 0.0f && z == 0.0f) return 0;
        out[0] = x; out[1] = y; out[2] = z;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int TownSidPod(void* town, char* out, int cap)
{
    if (town == 0) return 0;   /* T-929: a group with no home town (towngen gate) - no record to read */
    __try
    {
        void* gd = ((RootObjectBase*)town)->getRecord();
        if (gd == 0) return 0;
        const char* s = (const char*)gd + 0x58;   // GameData::stringID (a std::string; VS2010 layout: buffer/pointer at +0, size at +0x10, capacity at +0x18)
        const size_t size = *(const size_t*)(s + 0x10), res = *(const size_t*)(s + 0x18);
        if (size >= (size_t)cap) return 0;
        const char* p = (res >= 16) ? *(const char* const*)s : s;   // review-p4a HIGH-3: heap iff capacity >= 16 (a shortened long string keeps its heap buffer)
        if (p == 0) return 0;
        std::memcpy(out, p, size); out[size] = 0; return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* T-581: THE OWED TABLE AS THIS GAME SEES IT (src/common/owedpop.h). g_owed: the world server's rows - a WELCOME empties it, ROWS
   fill and change it, GONE removes a row; each row's claimant is owedpop::kClaim* as seen here. g_owedBars: the bar rolls THIS game
   set aside in this world, by town stringID, with the link generation their ADD went out on (0 = not sent; -1 = not sendable).
   g_owedBarSettled: towns whose owed bar roll the world server removed (made or seen elsewhere) - this game's own list then settles
   as the gate settles it. g_owedDoneQ: DONEs decided off the main thread (the bar roll's own thread) or not sendable yet, sent by
   the main thread. All under g_tgLock. */
struct OwedBarLocal { float x, z; long sentGen; int acked; OwedBarLocal() : x(0.0f), z(0.0f), sentGen(0), acked(0) {} };   /* acked = its row was seen in the world server's table */
struct OwedDone { unsigned kind; std::string key; unsigned why; };
owedpop::Table g_owed;
std::map<std::string, OwedBarLocal> g_owedBars;
std::set<std::string> g_owedBarSettled;
std::vector<OwedDone> g_owedDoneQ;
owedpop::SettleSet g_owedSettle;   /* rows whose people this game made and no finished save of its own holds yet (owedpop::SettleNote); under g_tgLock */
struct OwedDoneOwed { unsigned kind; std::string key; long sentGen; OwedDoneOwed() : kind(0), sentGen(0) {} };
std::map<std::string, OwedDoneOwed> g_owedDoneOwed;   /* rows a finished save settled: DONE made owed until the world server's GONE (owedpop::DoneStep); under g_tgLock */
long long g_owedSettleNoted = 0, g_owedSettled = 0, g_owedSettleDropped = 0, g_owedReclaims = 0, g_owedNotThisSave = 0;
volatile long g_owedLever = 0;   /* TEST-ONLY `owedtest aside on`: this game sets aside what it would make, and its check-up makes nothing */
long long g_owedAdds = 0, g_owedClaims = 0, g_owedGrants = 0, g_owedMade = 0, g_owedDoneHas = 0, g_owedDoneGone = 0, g_owedDoneFault = 0,
          g_owedReleases = 0, g_owedGoneIn = 0, g_owedRowsIn = 0, g_owedBad = 0, g_owedSendFailed = 0, g_owedAsideLoad = 0, g_owedLeverAside = 0, g_owedDoneEmpty = 0, g_owedRefusedFull = 0;
volatile LONG g_owedLines = 0;
const LONG kOwedLineCap = 400;   /* [OWED] lines per game process (the REPORT line is not counted) */
static void OwedLine(const std::string& s) { if (::InterlockedIncrement(&g_owedLines) <= kOwedLineCap) DebugLog(s); }
/* is the first bar roll of the town `sid` owed - an owed row, or set aside by this game? ANY THREAD */
static bool OwedBarHas(const char* sid)
{
    bool has = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (!g_owed.empty() || !g_owedBars.empty())
        has = g_owed.find(owedpop::TableKey(owedpop::kKindBar, sid)) != g_owed.end() || g_owedBars.find(sid) != g_owedBars.end();
    ::LeaveCriticalSection(&g_tgLock);
    return has;
}
static bool OwedBarHasTown(void* town) { char sid[128]; return town != 0 && TownSidPod(town, sid, 128) != 0 && OwedBarHas(sid); }
/* a bar roll set aside: this game's own owed work until it is made or settled (its ADD goes out from the main thread, OwedFlush).
   ANY THREAD (the bar gate's) */
static void OwedBarNoteAside(void* town)
{
    char sid[128]; float tp[3] = { 0, 0, 0 };
    if (town == 0 || TownSidPod(town, sid, 128) == 0 || TownPosPod(town, tp) == 0) return;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (g_owedBars.find(sid) == g_owedBars.end()) { OwedBarLocal b; b.x = tp[0]; b.z = tp[2]; g_owedBars[sid] = b; }
    ::LeaveCriticalSection(&g_tgLock);
}
/* P8e-b: BarFlyCountPod is DELETED with the re-offer pass that was its only caller.  It read
   Town+0x320 through a cached pointer, which is the read the C-2 repair removes. */
void BarPendAdd(void* town)
{
    if (town == 0) return;
    bool fresh = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    { std::map<void*, long>::iterator it = g_barPend.find(town); if (it != g_barPend.end()) ++it->second; else { g_barPend[town] = 1; fresh = true; } }
    ::LeaveCriticalSection(&g_tgLock);
    ::InterlockedIncrement64(fresh ? &g_barDeferredTowns : &g_barDeferredRepeat);
    OwedBarNoteAside(town);   /* T-581: and kept as owed work (the world server keeps it once linked) */
}
void BarPendClear(void* town)
{
    size_t n = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); n = g_barPend.erase(town); ::LeaveCriticalSection(&g_tgLock);
    if (n != 0) ::InterlockedIncrement64(&g_barDeferredAnswered);
    T1076ForgetBar(town);   /* answered: it no longer waits on its area loading either */
}
/* refill1 fold 2: is this Town waiting on a bar roll the mod DEFERRED (detour_barFlies: notebook-pending, pre-link, no map -
   every deferral path records it with BarPendAdd)? An identity compare only, as above - never dereferenced. (T-392 fold, owner
   317 a: the table grows, so every deferral is recorded and BarPendOwes is exactly BarPendHas.) */
static bool BarPendHas(void* town)
{
    if (town == 0) return false;
    bool has = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); has = g_barPend.find(town) != g_barPend.end(); ::LeaveCriticalSection(&g_tgLock);
    return has;
}
static bool BarPendOwes(void* town) { return BarPendHas(town) || OwedBarHasTown(town); }   /* T-581: or the town's first roll is owed work (a zone saved before it was made, here or on another game) */   /* T-392 fold (owner 317 a): the table cannot overflow, so no town is "owed" by default any more */
static void T515AsideState(void* b, void* tmpl, const char* road);   /* T-515: defined beside the set-aside entries */
static void T515RefusedState(void* b, void* tmpl, int teardown, const char* road);
static int T591PendingAside(const char* sid, const char* holder);   /* defined after the residents gate */
/* T-1235: THE [SPAWN] wander LINE (release; the line itself touches no game state; nothing is sent - the keep-away refusal is below). For each WANDERING group this game makes (the
   holder's grant below; wanderspawn::IsWanderCreation - ZoneManager 0x8F7190's call, the spawn region's record as param 9): its
   template, faction, spot, area, this game's camera distance and the distance to the nearest character of EVERY player.
   THREADS. The creation runs on the engine's threaded spawn check (ZoneManager::spawnChecksUpdateThreaded 0x8F8370) - the caller
   line reads `thread=other` for it (runs T2002-T2010, caller rva 0x8F85B6). So the hook reads only what is safe on any thread: its
   own argument (the spot, SpawnPosPod), the area (SectorOf), the template's record strings (a GameData record never freed while the
   game runs; guarded reads) and the faction pointer, kept as a number. Everything else is read on the MAIN THREAD by WanderDrain
   (TownGenTick, the next frame): the faction's name, every player's characters (PlayerCharSpots), the camera (CampViewPoint),
   the players' names - then the distances, the cap and the line. A full queue is a count (queueLost), never a wait. */
struct WanderRow { float x, y, z; int sx, sy; void* faction; unsigned long long rva; int off; DWORD at; char tName[64], tSid[64];
                   int verdict; float nearest; int nSlot, nOwn; float baseR; DWORD snapAge; };   /* T-1235 keep-away: verdict wanderspawn::k*, set for a refusal only */
const int kWanderQueueCap = 64;
WanderRow g_wanderQ[kWanderQueueCap]; int g_wanderQN = 0;   /* under g_tgLock */
volatile LONG64 g_wanderMade = 0, g_wanderQueueLost = 0, g_wanderNoSpot = 0;   /* any thread */
long long g_wanderPrinted = 0, g_wanderNearOverCap = 0, g_wanderFar = 0, g_wanderNoChar = 0, g_wanderMainN = 0, g_wanderOffN = 0,
          g_wanderInsideView = 0, g_wanderNoView = 0;   /* main thread (WanderDrain) */
float g_wanderMinNear = -1.0f, g_wanderMinOther = -1.0f;   /* main thread: the smallest nearest distance, and the smallest to another player's character */
/* T-1235 THE KEEP-AWAY (wanderspawn.h; owner decision 1478 b): every live player character's ground spot and every other player's base,
   filled by the MAIN THREAD every frame (WanderSnapFill; the bases once a second) and read by the creation hook on ANY THREAD - both
   under g_tgLock; the hook never calls into an engine object for it. g_wsFilled 0 until the first fill. */
wanderspawn::Pc g_wsPcs[wanderspawn::kMaxPcs]; int g_wsPcN = 0, g_wsPcLost = 0;
wanderspawn::Base g_wsBases[wanderspawn::kMaxBases]; int g_wsBaseN = 0, g_wsBaseLost = 0, g_wsBaseUnread = 0;
int g_wsFilled = 0, g_wsBaseOnce = 0; DWORD g_wsPcAt = 0, g_wsBaseAt = 0;   /* under g_tgLock */
volatile LONG64 g_wanderRefusedNear = 0, g_wanderRefusedBase = 0, g_wanderRefusedStale = 0, g_wanderBaseSkipped = 0;   /* any thread (the hook) */
volatile LONG g_wanderStaleWhy = 0;   /* any thread: the last stale-snapshot refusal's wanderspawn::kStale* */
long long g_wanderRefusedPrinted = 0, g_wanderRefusedOverCap = 0;   /* main thread (WanderDrain) */
long long g_wsFullFrames = 0; int g_wsFullMost = 0, g_wsStaleLines = 0;   /* main thread: frames whose character list was full, the most left out; stale-run lines */
wanderspawn::StaleRun g_wsStaleRun;   /* main thread */
/* MAIN THREAD (WanderSnapFill): one line when stale-snapshot refusals start and one when they stop (wanderspawn::StaleEdge; capped) */
static void WanderStaleEdge(DWORD now)
{
    const long long cur = (long long)::InterlockedCompareExchange64(&g_wanderRefusedStale, 0, 0);
    const int ev = wanderspawn::StaleEdge(&g_wsStaleRun, cur, (unsigned long)now);
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if (ev == 0 || (sw_qd = QuietLogDecide(&s_rlWsStaleLines, "[SPAWN] wander stale snapshot", 0, 0)) == kLogGateDrop) return;
    ++g_wsStaleLines;
    const LONG why = ::InterlockedCompareExchange(&g_wanderStaleWhy, 0, 0);
    char b[400];
    if (ev == 1)
        _snprintf(b, 399, "[SPAWN] wander stale snapshot: refusals STARTED - new wandering groups are refused until the snapshot is usable again (last cause: %s) line %d/%d",
                  why == wanderspawn::kStaleNever ? "never filled" : (why == wanderspawn::kStaleOld ? "characters older than 2000 ms" : (why == wanderspawn::kStaleNoLive ? "no live player character" : "?")),
                  g_wsStaleLines, wanderspawn::kStaleLineCap);
    else
        _snprintf(b, 399, "[SPAWN] wander stale snapshot: refusals STOPPED - %lld refused over %.1f s (none in the last %.0f s) line %d/%d",
                  g_wsStaleRun.seen - g_wsStaleRun.startN, (double)(g_wsStaleRun.lastAt - g_wsStaleRun.startAt) / 1000.0, (double)wanderspawn::kStaleQuietMs / 1000.0,
                  g_wsStaleLines, wanderspawn::kStaleLineCap);
    b[399] = 0;
    RateLogOut(sw_qd, b);
}
/* MAIN THREAD (TownGenTick, every frame, before WanderDrain): the snapshot. The engine reads happen here, outside the lock; the lock is
   held only for the copy in. */
static void WanderSnapFill()
{
    static float xs[wanderspawn::kMaxPcs], zs[wanderspawn::kMaxPcs]; static int sl[wanderspawn::kMaxPcs], ow[wanderspawn::kMaxPcs], dd[wanderspawn::kMaxPcs];
    int pcLost = 0;
    const int np = PlayerCharSpots(xs, zs, sl, ow, dd, wanderspawn::kMaxPcs, StoreMySlot(), &pcLost);
    const DWORD now = ::GetTickCount();
    if (pcLost > 0) { ++g_wsFullFrames; if (pcLost > g_wsFullMost) g_wsFullMost = pcLost; }
    WanderStaleEdge(now);
    static DWORD baseAt = 0; static int baseOnce = 0;
    static float bx[wanderspawn::kMaxBases], bz[wanderspawn::kMaxBases], br[wanderspawn::kMaxBases]; static int bs[wanderspawn::kMaxBases];
    int nb = -2, bLost = 0;
    if (baseOnce == 0 || now - baseAt >= 1000) { nb = BdStandInBasesPod(bx, bz, br, bs, wanderspawn::kMaxBases, &bLost); baseAt = now; baseOnce = 1; }
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    g_wsPcN = 0;
    for (int i = 0; i < np && i < wanderspawn::kMaxPcs; ++i)
    { wanderspawn::Pc& c = g_wsPcs[g_wsPcN++]; c.x = xs[i]; c.z = zs[i]; c.slot = sl[i]; c.own = ow[i]; c.dead = dd[i]; }
    g_wsPcLost = pcLost; g_wsPcAt = now; g_wsFilled = 1;
    if (nb >= 0)
    {
        g_wsBaseN = 0;
        for (int k = 0; k < nb && k < wanderspawn::kMaxBases; ++k) { wanderspawn::Base& b = g_wsBases[g_wsBaseN++]; b.x = bx[k]; b.z = bz[k]; b.r = br[k]; b.slot = bs[k]; }
        g_wsBaseLost = bLost; g_wsBaseAt = now; g_wsBaseOnce = 1;
    }
    else if (nb == -1) ++g_wsBaseUnread;   /* the town list did not read: the last bases are kept and age (stale after kStaleMs) */
    ::LeaveCriticalSection(&g_tgLock);
}
/* ANY THREAD (the creation hook): THE DECISION for a new wandering group at tp, from the snapshot only (wanderspawn::SpotVerdictEx).
   Staleness is the CHARACTERS' age alone; a base list not usable skips only the base check (counted: baseCheckSkipped). Out: the
   nearest live character's distance, slot and own/copy, or the base's radius and slot; ageOut = the characters' age. */
static int WanderJudge(const float* tp, float* nearest, int* nSlot, int* nOwn, float* baseR, DWORD* ageOut)
{
    int idx = -1, v = wanderspawn::kRefuseStale, filled = 0;
    *nSlot = -1; *nOwn = 0; *baseR = 0.0f; *nearest = -1.0f;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    const DWORD now = ::GetTickCount();   /* read inside the lock: a fill landing between a clock read outside it and the lock would make
                                             the age wrap to ~49 days (07-bug-classes "now | 1u stamp" shape) */
    const DWORD age = now - g_wsPcAt, ageBase = now - g_wsBaseAt;
    filled = g_wsFilled;
    const int basesOk = wanderspawn::BasesUsable(g_wsBaseOnce, (unsigned long)ageBase);
    int skipped = 0;
    v = wanderspawn::SpotVerdictEx(g_wsPcs, g_wsPcN, g_wsBases, g_wsBaseN, basesOk, filled, (unsigned long)age, tp[0], tp[2], nearest, &idx, &skipped);
    if (v == wanderspawn::kRefuseStale)
        ::InterlockedExchange(&g_wanderStaleWhy, (LONG)wanderspawn::StaleWhy(filled, (unsigned long)age, wanderspawn::LiveCount(g_wsPcs, g_wsPcN)));
    if (skipped != 0) ::InterlockedIncrement64(&g_wanderBaseSkipped);
    if (v == wanderspawn::kRefuseNear && idx >= 0 && idx < g_wsPcN) { *nSlot = g_wsPcs[idx].slot; *nOwn = g_wsPcs[idx].own; }
    else if (v == wanderspawn::kRefuseBase && idx >= 0 && idx < g_wsBaseN) { *nSlot = g_wsBases[idx].slot; *baseR = g_wsBases[idx].r; }
    ::LeaveCriticalSection(&g_tgLock);
    *ageOut = filled != 0 ? age : 0xFFFFFFFFUL;
    return v;
}
static int WanderGdStrPod(const void* gd, size_t off, char* out, int cap)
{
    out[0] = 0;
    if (gd == 0) return 0;
    __try
    {
        const char* s = (const char*)gd + off;   /* std::string, VS2010 layout (TownSidPod) */
        const size_t size = *(const size_t*)(s + 0x10), res = *(const size_t*)(s + 0x18);
        if (size == 0 || size >= (size_t)cap) return 0;
        const char* p = (res >= 16) ? *(const char* const*)s : s;
        if (p == 0) return 0;
        std::memcpy(out, p, size); out[size] = 0; return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return 0; }
}
static int WanderFacNamePod(void* f, char* out, int cap)   /* MAIN THREAD */
{
    out[0] = 0;
    if (f == 0) return 0;
    __try
    {
        const std::string& n = ((::Faction*)f)->getName();
        const size_t size = n.size();
        if (size == 0 || size >= (size_t)cap) return 0;
        std::memcpy(out, n.c_str(), size); out[size] = 0; return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return 0; }
}
/* ANY THREAD (the creation hook): one wandering group this game made */
static void WanderNote(const float* tp, int haveSpot, const Sector& s, void* faction, void* tmpl, unsigned long long rva, int off)
{
    ::InterlockedIncrement64(&g_wanderMade);
    if (!haveSpot) { ::InterlockedIncrement64(&g_wanderNoSpot); return; }
    WanderRow r;
    r.x = tp[0]; r.y = tp[1]; r.z = tp[2]; r.sx = s.x; r.sy = s.y; r.faction = faction; r.rva = rva; r.off = off; r.at = ::GetTickCount();
    r.verdict = wanderspawn::kAllow; r.nearest = -1.0f; r.nSlot = -1; r.nOwn = 0; r.baseR = 0.0f; r.snapAge = 0;
    if (!WanderGdStrPod(tmpl, 0x28, r.tName, (int)sizeof r.tName)) std::strcpy(r.tName, "?");   /* GameData::name */
    if (!WanderGdStrPod(tmpl, 0x58, r.tSid, (int)sizeof r.tSid)) std::strcpy(r.tSid, "?");     /* GameData::stringID */
    bool lost = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (g_wanderQN < kWanderQueueCap) g_wanderQ[g_wanderQN++] = r; else lost = true;
    ::LeaveCriticalSection(&g_tgLock);
    if (lost) ::InterlockedIncrement64(&g_wanderQueueLost);
}
/* ANY THREAD (the creation hook): one wandering group this game REFUSED (T-1235 keep-away) - counted here; a character or base refusal
   is queued for its line (WanderDrain), a stale-snapshot refusal only counted */
static void WanderRefuseNote(int verdict, const float* tp, const Sector& s, void* faction, void* tmpl, unsigned long long rva, int off,
                             float nearest, int nSlot, int nOwn, float baseR, DWORD age)
{
    ::InterlockedIncrement64(verdict == wanderspawn::kRefuseNear ? &g_wanderRefusedNear : (verdict == wanderspawn::kRefuseBase ? &g_wanderRefusedBase : &g_wanderRefusedStale));
    if (verdict == wanderspawn::kRefuseStale) return;
    WanderRow r;
    r.x = tp[0]; r.y = tp[1]; r.z = tp[2]; r.sx = s.x; r.sy = s.y; r.faction = faction; r.rva = rva; r.off = off; r.at = ::GetTickCount();
    r.verdict = verdict; r.nearest = nearest; r.nSlot = nSlot; r.nOwn = nOwn; r.baseR = baseR; r.snapAge = age;
    if (!WanderGdStrPod(tmpl, 0x28, r.tName, (int)sizeof r.tName)) std::strcpy(r.tName, "?");
    if (!WanderGdStrPod(tmpl, 0x58, r.tSid, (int)sizeof r.tSid)) std::strcpy(r.tSid, "?");
    bool lost = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (g_wanderQN < kWanderQueueCap) g_wanderQ[g_wanderQN++] = r; else lost = true;
    ::LeaveCriticalSection(&g_tgLock);
    if (lost) ::InterlockedIncrement64(&g_wanderQueueLost);
}
/* MAIN THREAD (TownGenTick): the queued groups' lines */
static void WanderDrain()
{
    static WanderRow rows[kWanderQueueCap]; int n = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (g_wanderQN > 0) { n = g_wanderQN; std::memcpy(rows, g_wanderQ, sizeof(WanderRow) * (size_t)n); g_wanderQN = 0; }
    ::LeaveCriticalSection(&g_tgLock);
    if (n == 0) return;
    /* the live player characters of the snapshot WanderSnapFill filled this frame (T-1235: the dead are left out) */
    static wanderspawn::Pc pcs[wanderspawn::kMaxPcs];
    int np = 0, pcLost = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    for (int i = 0; i < g_wsPcN; ++i) if (g_wsPcs[i].dead == 0) pcs[np++] = g_wsPcs[i];
    pcLost = g_wsPcLost;
    ::LeaveCriticalSection(&g_tgLock);
    float vp[3] = { 0, 0, 0 }, vdist = 0.0f;
    const int haveView = CampViewPoint(vp, &vdist);
    const DWORD now = ::GetTickCount();
    for (int k = 0; k < n; ++k)
    {
        const WanderRow& r = rows[k];
        if (r.verdict != wanderspawn::kAllow)   /* T-1235: a refused spot's line (capped) */
        {
            if (g_wanderRefusedPrinted >= (long long)wanderspawn::kRefusePrintCap) { ++g_wanderRefusedOverCap; continue; }
            ++g_wanderRefusedPrinted;
            char facR[64]; if (!WanderFacNamePod(r.faction, facR, (int)sizeof facR)) std::strcpy(facR, "?");
            char why[96];
            if (r.verdict == wanderspawn::kRefuseBase) _snprintf(why, 95, "inside the base of slot %d (radius %.0f)", r.nSlot, r.baseR);
            else _snprintf(why, 95, "a player character within %.1f", wanderspawn::kKeepDist);
            why[95] = 0;
            char bR[640];
            _snprintf(bR, 639, "[SPAWN] wander refused: group='%s' (%s) faction='%s' at %.0f,%.0f,%.0f area %d,%d nearest=%.0f (slot %d %s) - %s; snapshotAgeMs=%lu thread=%s rva=0x%llX line %lld/%ld%s",
                      r.tName, r.tSid, facR, r.x, r.y, r.z, r.sx, r.sy, r.nearest, r.verdict == wanderspawn::kRefuseNear ? r.nSlot : -1,
                      r.verdict == wanderspawn::kRefuseNear ? (r.nOwn ? "own" : "copy") : "-", why, (unsigned long)r.snapAge, r.off ? "other" : "main", r.rva,
                      g_wanderRefusedPrinted, wanderspawn::kRefusePrintCap,
                      g_wanderRefusedPrinted == (long long)wanderspawn::kRefusePrintCap ? " - CAP REACHED: later refusals are counted in [SPAWN] wander REPORT" : "");
            bR[639] = 0;
            DebugLog(bR);
            continue;
        }
        if (r.off) ++g_wanderOffN; else ++g_wanderMainN;
        int slots[wanderspawn::kMaxSlots], owns[wanderspawn::kMaxSlots]; float dists[wanderspawn::kMaxSlots];
        float nearest = -1.0f; int nearRow = -1, slotsLost = 0;
        const int nr = wanderspawn::NearestByPlayer(pcs, np, r.x, r.z, slots, owns, dists, wanderspawn::kMaxSlots, &nearest, &nearRow, &slotsLost);
        if (nearest >= 0.0f && (g_wanderMinNear < 0.0f || nearest < g_wanderMinNear)) g_wanderMinNear = nearest;
        for (int q = 0; q < nr; ++q) if (owns[q] == 0 && (g_wanderMinOther < 0.0f || dists[q] < g_wanderMinOther)) g_wanderMinOther = dists[q];
        const float spot[3] = { r.x, r.y, r.z };
        const float cam = haveView ? wanderspawn::Dist3(vp, spot) : -1.0f;
        if (!haveView) ++g_wanderNoView; else if (cam < vdist) ++g_wanderInsideView;
        const int dec = wanderspawn::Decide(nearest, (long)g_wanderPrinted);
        if (dec == wanderspawn::kNearOverCap) { ++g_wanderNearOverCap; continue; }
        if (dec == wanderspawn::kFar) { ++g_wanderFar; continue; }
        if (dec == wanderspawn::kNoCharacter) { ++g_wanderNoChar; continue; }
        ++g_wanderPrinted;
        char fac[64]; if (!WanderFacNamePod(r.faction, fac, (int)sizeof fac)) std::strcpy(fac, "?");
        std::string players;
        for (int q = 0; q < nr; ++q)
        {
            std::string nm, fw;
            if (!PlayersTabPlayerWords(slots[q], &nm, &fw) || nm.empty()) nm = "?";
            char pb[160]; _snprintf(pb, 159, "%sslot %d '%s' %s=%.0f", q == 0 ? "" : "; ", slots[q], nm.c_str(), owns[q] ? "own" : "copy", dists[q]); pb[159] = 0;
            players += pb;
        }
        if (slotsLost != 0) players += "; +" + N((long long)slotsLost) + " more";
        char b[700];
        _snprintf(b, 699, "[SPAWN] wander made: group='%s' (%s) faction='%s' at %.0f,%.0f,%.0f area %d,%d camera=%.0f (engine keeps %.1f from it) nearest=%.0f (slot %d %s) players: %s chars=%d%s thread=%s rva=0x%llX lagMs=%lu line %lld/%ld%s",
                  r.tName, r.tSid, fac, r.x, r.y, r.z, r.sx, r.sy, cam, haveView ? vdist : -1.0f, nearest,
                  nearRow >= 0 ? slots[nearRow] : -1, nearRow >= 0 ? (owns[nearRow] ? "own" : "copy") : "-", players.c_str(), np,
                  pcLost != 0 ? " (list full)" : "", r.off ? "other" : "main", r.rva, (unsigned long)(now - r.at), g_wanderPrinted, wanderspawn::kPrintCap,
                  g_wanderPrinted == (long long)wanderspawn::kPrintCap ? " - CAP REACHED: later near groups are counted in [SPAWN] wander REPORT" : "");
        b[699] = 0;
        DebugLog(b);
    }
}
static std::string WanderReportLine()   /* MAIN THREAD (ReportTownGen) */
{
    /* the other players' bases the snapshot holds now (at most 4 named) */
    std::string bases; int nb = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    nb = g_wsBaseN;
    for (int k = 0; k < g_wsBaseN && k < 4; ++k)
    { char bb[96]; _snprintf(bb, 95, "%sslot %d at %.0f,%.0f r=%.0f", k == 0 ? "" : "; ", g_wsBases[k].slot, g_wsBases[k].x, g_wsBases[k].z, g_wsBases[k].r); bb[95] = 0; bases += bb; }
    ::LeaveCriticalSection(&g_tgLock);
    char b[1200];
    _snprintf(b, 1199, "[SPAWN] wander REPORT made=%lld refused=%lld refusedBase=%lld staleSnapshot=%lld baseCheckSkipped=%lld snapshotFull=%lld (most left out %d of the %d kept) bases=%d [%s] (kept %.1f from every live player character, out of other players' bases; refused lines printed=%lld overCap=%lld) printed=%lld nearOverCap=%lld far=%lld noCharacter=%lld noSpot=%lld queueLost=%lld thread[main,other]=%lld,%lld insideCameraDistance=%lld noCamera=%lld nearestMin=%.0f nearestOtherPlayerMin=%.0f baseListUnread=%d (a group within %.0f of any player character prints, at most %ld lines)",
              (long long)g_wanderMade, (long long)g_wanderRefusedNear, (long long)g_wanderRefusedBase, (long long)g_wanderRefusedStale,
              (long long)g_wanderBaseSkipped, g_wsFullFrames, g_wsFullMost, wanderspawn::kMaxPcs, nb, bases.c_str(), wanderspawn::kKeepDist,
              g_wanderRefusedPrinted, g_wanderRefusedOverCap,
              g_wanderPrinted, g_wanderNearOverCap, g_wanderFar, g_wanderNoChar, (long long)g_wanderNoSpot, (long long)g_wanderQueueLost,
              g_wanderMainN, g_wanderOffN, g_wanderInsideView, g_wanderNoView, g_wanderMinNear, g_wanderMinOther, g_wsBaseUnread, wanderspawn::kNearDist, wanderspawn::kPrintCap);
    b[1199] = 0;
    return b;
}
unsigned long long kRaidSquadCreateRetRva = 0; static coop::AddrReg kRaidSquadCreateRetRva_reg("RaidSquadCreateRet", &kRaidSquadCreateRetRva);   /* the raid caller: the return address of 0x9C3280's createRandomUnloadedSquad call (Steam_1.0.65 0x9C3489) */
static long long g_raidAllowedUnheld = 0;   /* T-1122 own raid squads: raid squads the gate made in an area nobody holds (raidsquad.h rule 1) */
/* T-1122 gate 1 (1a, owner 1612 a): raid-caller creations the notebook gate would have held, passed on to the area gates
   (raidPassedNotebook on the REPORT), and their line - per town the first, then at most once per 5 minutes, kRaidPassLineCap in all. ANY THREAD. */
static long long g_raidPassedNotebook = 0, g_raidPassLines = 0;
static std::map<std::string, DWORD> g_raidPassLogAt;   /* under g_tgLock; at most raidnow::kTownCap towns */
const long long kRaidPassLineCap = 40;
static void RaidPassesNotebook(const char* sid, const char* holder)
{
    const long long n = ::InterlockedIncrement64(&g_raidPassedNotebook);
    const DWORD now = ::GetTickCount(); bool due = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    {
        std::map<std::string, DWORD>::iterator lt = g_raidPassLogAt.find(sid);
        if (lt == g_raidPassLogAt.end() && g_raidPassLogAt.size() < raidnow::kTownCap) { g_raidPassLogAt[sid] = now; due = true; }
        else if (lt != g_raidPassLogAt.end() && townpending::LogDue(1, (unsigned)lt->second, (unsigned)now) != 0) { lt->second = now; due = true; }
        if (due && ++g_raidPassLines > kRaidPassLineCap) due = false;
    }
    ::LeaveCriticalSection(&g_tgLock);
    if (due) DebugLog(std::string("[TG] town '") + sid + "': raid caller passes the notebook gate - the war-force routine's squad is not a resident; the note "
                      + holder + " would have held it; it goes on to the holder gate and the own-raid rule (raid creations passed so far " + N(n) + "; per town the first, then at most once per 5 minutes)");
}
/* What the creation gate decided for one call, for the raid creation line: the gate's answer and its reason, and the area (sector)
   the squad was judged by (-1 before it is known). */
struct CreateVerdict { const char* why; int sx, sy; int pending; };   /* pending: refused by the notebook-pending gate (T-1122 fold b: counted for the raid caller) */
/* The creation gate. callerRva = the engine's return address of this creation call (the detour below reads it). */
static void* CreateJudged(unsigned long long callerRva, CreateVerdict* cv, void* self, void* faction, void* pos, void* town, unsigned long long p5, void* p6, void* p7,
                    unsigned long long p8, unsigned long long p9, unsigned char p10, void* p11, unsigned long long p12, unsigned int squadType)
{
    ::InterlockedIncrement64(&g_seen);
    if (townpending::InRun(g_t580RunTid, ::GetCurrentThreadId()) != 0) ++g_t581RunAsked;   /* T-581: every creation a residents re-run asks for */
    const bool offThread = ::GetCurrentThreadId() != g_mainThread;
    if (offThread) ::InterlockedIncrement64(&g_offThread);
    // the caller, first-only per return address (F503: which path creates with a town, on which thread)
    {
        const uintptr_t rva = (uintptr_t)callerRva;
        const unsigned long long ckey = ((unsigned long long)rva << 2) | (town != 0 ? 2ULL : 0ULL) | (offThread ? 1ULL : 0ULL);
        TgLockInit(); ::EnterCriticalSection(&g_tgLock);
        bool known = false; for (int i = 0; i < g_callerCount; ++i) if (g_callerRvas[i] == ckey) { known = true; break; }
        bool inserted = false; if (!known) { if (g_callerCount < 16) { g_callerRvas[g_callerCount++] = ckey; inserted = true; } else ++g_callerOverflow; }
        ::LeaveCriticalSection(&g_tgLock);
        // review-p4d HIGH-1: a full table logs nothing more (the probe stays first-only)
        if (inserted) { char b[160]; _snprintf(b, 159, "[TOWN] creation caller rva=0x%llX town=%d type=%u thread=%s (first only per caller+town+thread)", (unsigned long long)rva, town != 0 ? 1 : 0, squadType, offThread ? "other" : "main"); b[159] = 0; DebugLog(b); }
    }
    if (!g_on) { ::InterlockedIncrement64(&g_leverOff); cv->why = "allowed: the mod's town gate is off"; return CreatedTown(orig_create(self, faction, pos, town, p5, p6, p7, p8, p9, p10, p11, p12, squadType), town, p10); }
    /* T-929 (owner 1377): A GROUP WITH NO HOME TOWN (a roaming group) TAKES THE PATROLS' ROAD. It used to be made here by every game
       for itself, so each game had its own roaming groups. It now falls through to the same gates as a town's squads and is judged
       by where it APPEARS (T-392: its spawn position's area) - only the game holding that area makes it, and the squad record road
       shares it like a patrol; a lone game (role=single) still makes it at the unlinked arm. Every town-keyed step below reads a
       null town as 'no town' (TownSidPod answers 0, the key is '?'); with no readable spawn position it meets the read-fault arm,
       as a patrol does. noTown counts these groups, no longer a pass-through. */
    if (town == 0) ::InterlockedIncrement64(&g_noTown);
    /* T-438: inside a populateBuilding whose residents the gate SET ASIDE (this thread's building-sector context, with the flag
       raised), the squad is refused as SET ASIDE - before any other gate, so it is never booked as a not-holder, no-map,
       no-notebook or pending refusal. It is judged by the building's context, never by its own spawn point (area edge). */
    {
        int asx = -1, asy = -1;
        const int inB = T392PopSector(&asx, &asy);
        if (townreoffer::InBuildingSquad(inB, inB != 0 ? (int)g_t392PopAside : 0) == townreoffer::kSqSetAside)
        { ::InterlockedIncrement64(&g_t392SquadsAside); ::InterlockedIncrement(&g_t392PopAsideN); T515AsideState(p6, p7, "set-aside"); cv->why = "refused: set aside (a building's residents)"; return 0; }   /* T-515: the building's own state now, its people later */
    }
    /* decision 34: the notebook lists living groups for this town that THIS game has not placed yet, in an area this game has loaded or in
       or beside the town's own area (T-580, townpending::Holds) - the town has people about to be placed; do not invent more. Groups
       sleeping in areas this game does not load do not hold it (they are placed when their area loads). */
    /* E38 (e) / read-e38 Q3 - THE PENDING SET IS A CO-OP FACT. It is filled from the notebook's .meta files at
       install with no link required, so a LONE game with a leftover coop-store folder refused town squad
       generation for towns it had never shared - silently, and for the rest of the process. RoleIsSingle() is the
       precondition, tested here as well as inside StoreTownPeoplePending so the refusal cannot be reached by any
       route. ANY THREAD: this creation detour runs on the engine's workers, and the role is an interlocked long. */
    /* T-1122 gate 1 (1a, owner 1612 a, 2026-11-13; T2327): a creation the engine's war-force routine asked for (the raid caller - raids
       and caravan visits) is a new campaign squad, not a town resident: it passes this gate and meets the holder gate and the own-raid
       rule below (raidsq::NotebookGate), as in one-player play. Every other creation keeps decision 34's gate unchanged. */
    if (!RoleIsSingle())
    {
        char sidP[128]; char holderP[192];
        const int nbHeld = (TownSidPod(town, sidP, 128) != 0 && T1099CreationAsk(town, pos, sidP, holderP, 192) == townpending::kTownHeld) ? 1 : 0;
        const int nbGate = raidsq::NotebookGate(raidnow::IsRaidCaller(callerRva, kRaidSquadCreateRetRva), nbHeld);
        if (nbGate == raidsq::kNbRaidPasses) RaidPassesNotebook(sidP, holderP);
        if (nbGate == raidsq::kNbHold)
        {
            ::InterlockedIncrement64(&g_refusedPending);
            if (townpending::InRun(g_t580RunTid, ::GetCurrentThreadId()) != 0) { ++g_t580RunPending; if (g_t1099RunHolder[0] == 0) { std::strncpy(g_t1099RunHolder, holderP, 191); g_t1099RunHolder[191] = 0; } }   /* T-580: on a residents re-run's own thread - that re-run reads it (and the first refusing note: T-1099's park) */
            const std::string keyP = std::string(sidP) + " (notebook people pending)";
            bool firstP = false; long long nP = 0;
            const bool dueP = PendingRefusalBook(keyP, &firstP, &nP);
            if (firstP) SW_DEVLOG(std::string("[VERDICT] {\"ev\":\"towngen\",\"town\":\"") + JsonEsc(sidP) + "\",\"type\":" + N((long long)squadType) + ",\"refused\":1,\"cause\":\"notebook-pending\",\"holder\":\"" + JsonEsc(holderP) + "\"}");
            if (dueP) DebugLog(std::string("[TG] town '") + sidP + "' type=" + N((long long)squadType) + " refused as notebook-pending: refusal " + N(nP) + " for this town, held by note " + holderP + " (logged at the first refusal, then at most once per 5 minutes)");
            /* inside a building made here the building is set aside for the town's check-up (its state step as a set-aside
               building's, so the re-offer does not repeat it); elsewhere a plain refusal whose building state still lands */
            if (T591PendingAside(sidP, holderP) != 0) T515AsideState(p6, p7, "notebook-pending-set-aside");
            else { T515RefusedState(p6, p7, 0, "notebook-pending"); coop::StorePreTownWaitRefused(sidP, holderP); }   /* T-985 C2b fold 2 (re-check LOW 3): a refusal by the load's town wait is counted and its town named when the wait ends */
            cv->why = "refused: notebook-pending (the notebook lists this town's people)"; cv->pending = 1;
            return 0;
        }
    }
    /* DECISION 48 (P8a, F630) - PRE-LINK NOBODY INVENTS.  The old arm refused only a DECLARED CLIENT, so the host
       populated a town and then refused to publish it into an area the notebook had given the other player: 130
       residents that existed on one machine only.  There is no host here any more.  With no notebook link there is
       no area map, and a game that invents from no map is the F514c duplicate waiting to happen.
       THE ONE EXEMPTION IS A LONE GAME (role=single): it has no notebook and never will, so refusing here would
       empty a single-player world's towns for the life of the process (decision 43).  ANY THREAD - the role is an
       interlocked long, read the same way the notebook-pending gate above reads it. */
    if (!g_linkedCached)
    {
        if (!RoleIsSingle())
        {
            ::InterlockedIncrement64(&g_refusedUnlinked); if (offThread) ::InterlockedIncrement64(&g_refusedUnlinkedOff);
            char sid4[128]; const std::string key4 = (TownSidPod(town, sid4, 128) != 0 ? std::string(sid4) : std::string("?")) + " (no-notebook)";   /* review-p4k: every refusal family booked per town */
            bool first4 = false; TgLockInit(); ::EnterCriticalSection(&g_tgLock); first4 = g_refusedTowns.insert(key4).second; ++g_refusedByTown[key4]; ::LeaveCriticalSection(&g_tgLock);
            if (first4) SW_DEVLOG(std::string("[VERDICT] {\"ev\":\"towngen\",\"town\":\"") + key4 + "\",\"type\":" + N((long long)squadType) + ",\"refused\":1,\"cause\":\"no-notebook\"}");
            T515RefusedState(p6, p7, 0, "no-notebook");   /* T-515 */
            cv->why = "refused: no-notebook (not linked)";
            return 0;
        }
        ::InterlockedIncrement64(&g_unlinkedAllowed);   /* P8a: reachable ONLY on role=single from here on */
        cv->why = "allowed: a lone game (role=single)";
        return CreatedTown(orig_create(self, faction, pos, town, p5, p6, p7, p8, p9, p10, p11, p12, squadType), town, p10);
    }
    // linked: THE HOLDER RULE, decided on ANY thread through the locked sector snapshot (F503). Same rule on both games.
    /* T-392 (owner 336 a): a squad is judged by where it APPEARS, not by its home town - a patrol of a town in a held area
       that walks out into another area is that area's. The town-keyed notebook-pending gate above is unchanged. */
    float tp[3] = { 0, 0, 0 };
    int popSx = -1, popSy = -1;
    const int inBuilding = T392PopSector(&popSx, &popSy);   /* T-392 fold: inside a populateBuilding the residents gate let through */
    const int fromSpawn = inBuilding != 0 ? 0 : SpawnPosPod(pos, tp);
    ::InterlockedIncrement64(inBuilding != 0 ? &g_t392SecBuilding : (fromSpawn != 0 ? &g_t392SecSpawn : &g_t392SecTown));
    if (inBuilding == 0 && fromSpawn == 0 && !TownPosPod(town, tp)) { ::InterlockedIncrement64(&g_readFault); if (offThread) ::InterlockedIncrement64(&g_readFaultOff); cv->why = "allowed: the spawn and town positions are unreadable"; return CreatedTown(orig_create(self, faction, pos, town, p5, p6, p7, p8, p9, p10, p11, p12, squadType), town, p10); }
    Sector s = SectorOf(tp[0], tp[2]);
    if (inBuilding != 0) { s.x = popSx; s.y = popSy; }   /* T-392 fold: the building's sector */
    cv->sx = s.x; cv->sy = s.y;
    /* review-p5g Q5: ONE locked read of the area; the decision below and the refusal's CAUSE both come out of it. The cause
       used to be a second query (HeldByOtherTS) taken after the decision, so an AREAMAP landing between the two could label a
       refusal with a map that no longer existed. */
    int aHeld = 0, aMine = 0, aLoadedHere = 0, aRing1 = 0, aPeerRing1 = 0, aPeerLow = -2;
    int aOther = -1;   /* T-1122 own raid squads: another game has the area loaded (1), not (0), no fresh map (-1) - off the same locked read */
    AreaViewTS(s, &aHeld, &aMine, &aOther, &aLoadedHere, &aRing1, &aPeerRing1, &aPeerLow);   /* T-1261: ring 1 and the slot only for the probes' lines - the decision reads held and mine; T-1122: aOther for the raid gate below */
    const int may = MayMakeFromView(aHeld, aMine);
    /* decision 31(b): symmetric. T-1261 (owner decision 1531): only the game the world server names the area's holder makes the
       group - loaded here and ring 1 no longer grant (the game that made a town's groups before the naming was not always the one
       then named: H-T1261-preholder). A group refused here while nobody holds the area is NOT set aside: a town's roaming / military
       group is asked for again by the engine's spawner round and the town's periodic update while the area stays loaded (F500 /
       F524), a war force (0x9C3280) retries inside its own call. A building's residents are not judged here - the residents gate
       set their building aside before populateBuilding ran (the set-aside arm at the top of this function) and the town's check-up
       re-offers it after the naming; the engine never tops resident groups up (F956). See T1261NobodyYet. */
    /* P6j (verify-p6c MEDIUM-2): kInventTeardown is NEGATIVE, so it has to be excluded here or the engine freeing the
       world would be reported as a stale lease. It falls through to the ordinary refusal path below, which gives it
       its own cause string - the refusal line and the verdict both carry `teardown` rather than `not-mine`. */
    if (may == -1)
    {
        /* DECISION 48 (P8a) - ONE ANSWER FOR BOTH GAMES, AND IT IS REFUSE.  The pump, and with it the area map,
           stops for a whole save load (2.25 s measured, T192).  A game that invents while it cannot see the map is
           the F514c duplicate: two games standing apart each populated one town because neither could be told the
           other held it.  The old arm refused a declared CLIENT and let everybody else generate, which is a session
           role deciding a question about an area.  `noLease` counted the creations that arm let through, and it can
           only read 0 from this build on - stated and kept, not deleted, so a readout does not take a silent zero
           for a measurement (F172).  Its off-thread sibling `noLeaseOff` reads 0 for the same reason. */
        /* F666 / DECISION 42's SECOND HALF - THE WAIT IS BOUNDED NOW, so the paragraph above is true
           only for the first twenty seconds of a silence and this block is the rest of it.  Refusing on a stale map is
           still right for the first seconds of a hiccup: two games that cannot see each other's
           claims and both invent are F514c.  What was missing is an END: after the wait, the game
           holding the notebook's lowest slot generates so a town does not stay empty for the life
           of an outage, and every other game keeps refusing so nothing is duplicated. */
        /* T-392 (owner 337 a): THE BOUNDED WAIT ABOVE IS REMOVED. After twenty seconds the lowest notebook slot used to
           generate here - a slot, not the area's holder, deciding about an area. No fresh map now refuses for as long as it
           lasts. The second chances: the engine asks again for a world squad (every 2 s); a building's residents never
           reach this refusal, because TownGenResidentsGate sets them aside first and the town's own check-up re-offers them. */
        {
        ::InterlockedIncrement64(&g_refusedNoLease); if (offThread) ::InterlockedIncrement64(&g_refusedNoLeaseOff);
        ::InterlockedIncrement64(&g_refusedNoMap);
        char sid2[128]; const std::string key2 = (TownSidPod(town, sid2, 128) != 0 ? std::string(sid2) : std::string("?")) + " (no-map)";   // review-p4g MEDIUM-2: per-town bookkeeping
        bool first2 = false; TgLockInit(); ::EnterCriticalSection(&g_tgLock); first2 = g_refusedTowns.insert(key2).second; ++g_refusedByTown[key2]; ::LeaveCriticalSection(&g_tgLock);
        if (first2) SW_DEVLOG(std::string("[VERDICT] {\"ev\":\"towngen\",\"town\":\"") + key2 + "\",\"type\":" + N((long long)squadType) + ",\"refused\":1,\"cause\":\"no-map\"}");
        cv->why = "refused: no-map (no fresh area map)";
        return 0;
        }
    }
    /* F666: ONE grant block, reached only when the notebook names this game the holder (T-392 retired the
       bounded-wait lowest-slot grant; P97 retired the wait itself). */
    if (may == 1)   /* T-392 (owner 337 a): the notebook naming this game the holder is the only grant */
    {
        /* T-1235 (owner decision 1478 b): THE KEEP-AWAY. A new wandering group whose spot is within 1382.4 (on the ground) of any live
           player character - this game's own or another player's copy - or inside another player's base, or judged on a snapshot that
           is not usable, is refused here, before it is made, as the no-map arm refuses (return 0). Only the snapshot is read
           (WanderJudge; wanderspawn.h). WHAT THE SPAWNER DOES NEXT: ZoneManager 0x8F7190 ignores the creation's answer and returns 1
           (decomp_8f7190.txt:222-225), so its caller 0x8F8370 ends this round (decomp_8f8370.txt:212-213 loops only on 0) - the
           spawner asks again at its next round. (The engine's own refusal of a spot inside a player town returns 0 from 0x8F7190
           itself, :215 and :227-229, and the caller then tries ANOTHER spawn region in the same round.) A spot that did not read (fromSpawn 0)
           is not judged - it is counted as noSpot by WanderNote as before. */
        if (fromSpawn != 0 && wanderspawn::IsWanderCreation((p6 != 0 || inBuilding != 0) ? 1 : 0, p9 != 0 ? 1 : 0) != 0)
        {
            float wsNear = -1.0f, wsBaseR = 0.0f; int wsSlot = -1, wsOwn = 0; DWORD wsAge = 0;
            const int wsV = WanderJudge(tp, &wsNear, &wsSlot, &wsOwn, &wsBaseR, &wsAge);
            if (wsV != wanderspawn::kAllow)
            {
                cv->why = "refused: a wandering group too near a player or inside another player's base (keep-away)";   /* merge t1122a: the gate's verdict for the raid creation line */
                WanderRefuseNote(wsV, tp, s, faction, p7, callerRva, offThread ? 1 : 0,
                                 wsNear, wsSlot, wsOwn, wsBaseR, wsAge);
                return 0;
            }
        }
        // PROBE-START: P025
        if (::InterlockedIncrement(&g_p025Allowed) <= 3)
        {
#ifdef SW_DEV_BUILD   /* T-879 G: P025 is a DEV probe - the line's text and its building are the test build's only; the allowed count stays in both */
            int ownerP = -2; double ageP = -1.0;
            AreaProbeTS(s, &ownerP, &ageP);
            char sidP[128]; const int haveP = TownSidPod(town, sidP, 128);
            char bP[320];
            _snprintf(bP, 319, "[PROBE] TOWNALLOW allowed: town='%s' sector %d,%d held=%d mine=%d loadedHere=%d ring1=%d peerRing1=%d heldAge=%.2f mySlot=%d owner=%d",
                      haveP != 0 ? sidP : "?", s.x, s.y, aHeld, aMine, aLoadedHere, aRing1, aPeerRing1, ageP, StoreMySlot(), ownerP);
            bP[319] = 0; SW_DEVLOG(bP);   /* T-879 F: P025 is a DEV probe - test build only */
#endif   /* SW_DEV_BUILD - T-879 G */
        }
        // PROBE-END: P025
        ::InterlockedIncrement64(&g_allowed); if (offThread) ::InterlockedIncrement64(&g_allowedOff);
        if (may == 1) ::InterlockedIncrement64(&g_holderGenerated);   /* DECISION 48 (P8a): this game HOLDS the area and generated - NOT the F666 fallback, which has its own number */
        void* np = CreatedTown(orig_create(self, faction, pos, town, p5, p6, p7, p8, p9, p10, p11, p12, squadType), town, p10);
        if (np != 0) coop::StoreAreaGroupNote(s.x, s.y, causelines::kAgMadeNew);   /* T-1610 c: the area's [AREA] npc groups line */
        if (np != 0) coop::GroundDiffDue(s.x, s.y, 4);   /* kGroundDiffSpawn: a squad made in the area may bring loose items no drop hook sees - the area is compared at the next scan */
        /* T-1235: a wandering group this game made - its [SPAWN] wander line (WanderNote / WanderDrain) */
        if (np != 0 && wanderspawn::IsWanderCreation((p6 != 0 || inBuilding != 0) ? 1 : 0, p9 != 0 ? 1 : 0) != 0)
            WanderNote(tp, fromSpawn, s, faction, p7, callerRva, offThread ? 1 : 0);
        /* PROBE-START: P085 */
        if (np != 0 && s.x >= 0 && s.x < 64 && s.y >= 0 && s.y < 64)
        { ::InterlockedIncrement(&g_p085Squads[s.x * 64 + s.y]); if (squadType == 2) ::InterlockedIncrement(&g_p085Residents[s.x * 64 + s.y]); }
        /* PROBE-END: P085 */
        /* P4p (F512): the first allowed creation per town is recorded WITH the new group's id, so decision 31(a)'s naming is checkable */
        char sidA[128]; const std::string keyA = TownSidPod(town, sidA, 128) != 0 ? std::string(sidA) : std::string("?");
        /* review-p4p H1: the id is read FIRST (a guarded engine call, no shared map); the town's one-shot slot is spent only on a successful read */
        const std::string idA = np != 0 ? StoreWorldIdOf(np) : std::string();
        bool firstA = false;
        /* P8a: and the group's id is remembered, so `roster full` can say spawnCause=towngen for the people this
           game's own town generation put in the world - the split build/read-roster-t236.md 4c needed and could not
           get from any line in T236a.  Bounded; the overflow is a NUMBER, not a silence. */
        if (!idA.empty())
        {
            TgLockInit(); ::EnterCriticalSection(&g_tgLock);
            firstA = g_allowedTowns.insert(keyA).second;
            if (g_tgCreatedIds.size() < kTownGenIdCap) g_tgCreatedIds.insert(idA); else ++g_tgIdOverflow;
            ::LeaveCriticalSection(&g_tgLock);
        }
        if (firstA) SW_DEVLOG(std::string("[VERDICT] {\"ev\":\"towngen\",\"town\":\"") + JsonEsc(keyA) + "\",\"type\":" + N((long long)squadType) + ",\"refused\":0,\"id\":\"" + JsonEsc(idA) + "\",\"sector\":\"" + N(s.x) + "," + N(s.y) + "\"}");
        cv->why = "allowed: this game holds the area";
        return np;
    }
    /* T-1122 own raid squads (src/common/raidsquad.h rule 1): A RAID SQUAD OF THIS GAME'S OWN CAMPAIGN. The raid caller (row
       RaidSquadCreateRet) asks for the squads of a campaign this game's war manager started against this game's own player's base. Its
       attacker towns usually lie in areas nobody holds, and the refusal below left every such campaign short of squads (T1918), so the
       engine cancelled it. Where nobody holds the area and no other game has it loaded or stands beside it, the squad is made here,
       asleep, as in solo play, and noted as this game's own raid squad: this game travels it off-screen (store.cpp OwnRaidUpdate) and
       no other game holds a record of it while it sleeps. Another game's area, a frozen area, no fresh map and a teardown keep their
       refusals; every other caller is unchanged. ANY THREAD: the note takes its own lock. */
    if (raidsq::GateAllows(raidnow::IsRaidCaller(callerRva, kRaidSquadCreateRetRva), may, aHeld, aMine, aOther, aPeerRing1) == 1)
    {
        ::InterlockedIncrement64(&g_allowed); if (offThread) ::InterlockedIncrement64(&g_allowedOff);
        ::InterlockedIncrement64(&g_raidAllowedUnheld);
        void* npR = CreatedTown(orig_create(self, faction, pos, town, p5, p6, p7, p8, p9, p10, p11, p12, squadType), town, p10);
        if (npR != 0) coop::StoreAreaGroupNote(s.x, s.y, causelines::kAgMadeNew);   /* T-1610 c */
        if (npR != 0) StoreOwnRaidNote(npR);
        cv->why = "allowed: a raid squad of this game's own campaign (nobody holds the area, no other game has it loaded)";
        return npR;
    }
    /* decision 37: a refusal here has TWO causes and the verdict must tell them apart - another player HOLDS the area
       (decision 31(b), as before), or NOBODY holds it, which is now a refusal too: an unheld area is claimed by the first
       game to report it, so inventing there is what duplicated a town's crowd from a distance (F514c). */
    /* P6j (verify-p6c MEDIUM-2): A TEARDOWN IS NOT A "NOT-MINE". During the engine's teardown aHeld is not 1, so this
       refusal was labelled `not-mine` and printed a P025 line whose inputs (held=0 mine=0 loadedHere=1 ring1=1) are
       the exact F527/T224 shape that probe exists to detect - a real refusal wearing another refusal's evidence.
       The cause, the per-town key and the verdict all carry `teardown` now, and P025 is not spent on it. */
    const bool teardownR = (may == kInventTeardown);
    if (teardownR) ::InterlockedIncrement64(&g_refusedTeardown); else ::InterlockedIncrement64(&g_refusedNotHolder);
    const bool heldByOther = !teardownR && aHeld == 1;   /* review-p5g Q5: off the SAME locked view as `may`, not a second query */
    /* DECISION 48 (P8a): ONE cause, because there is now one rule - the holder generates.  WHICH non-holder state
       it was rides on the same record as `holder`, so both facts the old `held-by-other` / `not-mine` spellings
       carried are still machine-readable off one line and neither is a second spelling of the other. */
    const char* causeR = teardownR ? "teardown" : "not-holder";
    const char* holderR = teardownR ? "-" : (heldByOther ? "other" : "nobody");
    // PROBE-START: P025
    /* P025 (F527/E13): the client is refused throughout its own town, before AND after the relay names it holder, while the
       code reads correctly. Print the INPUTS this decision was taken from - the same locked view, plus the owner slot the
       relay's map actually carried for this area, the age of that map, and my own slot - for the first 8 not-mine refusals. */
    if (!teardownR && !heldByOther && ::InterlockedIncrement(&g_p025Refused) <= 8)
    {
#ifdef SW_DEV_BUILD   /* T-879 G: P025 is a DEV probe - the line's text and its building are the test build's only; the refused count stays in both */
        int ownerP = -2; double ageP = -1.0;
        AreaProbeTS(s, &ownerP, &ageP);
        char sidP[128]; const int haveP = TownSidPod(town, sidP, 128);
        char bP[320];
        _snprintf(bP, 319, "[PROBE] TOWNALLOW refused not-mine: town='%s' sector %d,%d held=%d mine=%d loadedHere=%d ring1=%d peerRing1=%d heldAge=%.2f mySlot=%d owner=%d",
                  haveP != 0 ? sidP : "?", s.x, s.y, aHeld, aMine, aLoadedHere, aRing1, aPeerRing1, ageP, StoreMySlot(), ownerP);
        bP[319] = 0; SW_DEVLOG(bP);   /* T-879 F: P025 is a DEV probe - test build only */
#endif   /* SW_DEV_BUILD - T-879 G */
    }
    // PROBE-END: P025
    ::InterlockedIncrement64(&g_refused); if (offThread) ::InterlockedIncrement64(&g_refusedOff);
    char sid[128]; const bool haveSid = TownSidPod(town, sid, 128) != 0;
    const std::string key = (haveSid ? std::string(sid) : std::string("?")) + (teardownR ? " (teardown)" : (heldByOther ? " (not-holder: other)" : " (not-holder: nobody)"));   /* the refusal keys are town x CAUSE, and P8a gives the two non-holder states their own keys rather than leaving one of them unmarked */
    bool first = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); first = g_refusedTowns.insert(key).second; ++g_refusedByTown[key]; ::LeaveCriticalSection(&g_tgLock);
    if (first)
    {
        DebugLog("[TOWN] refused squad generation for '" + key + "' type=" + N((long long)squadType) + " sector=" + N(s.x) + "," + N(s.y) + " (" + std::string(causeR) + ") - first only per town; the count is in [TG]");
        SW_DEVLOG(std::string("[VERDICT] {\"ev\":\"towngen\",\"town\":\"") + key + "\",\"type\":" + N((long long)squadType) + ",\"refused\":1,\"cause\":\"" + std::string(causeR) + "\",\"holder\":\"" + std::string(holderR) + "\",\"sector\":\"" + N(s.x) + "," + N(s.y) + "\"}");   // first only per town (T191: 1576 lines otherwise)
    }
    T515RefusedState(p6, p7, teardownR ? 1 : 0, heldByOther ? "not-holder-other" : "not-holder-nobody");   /* T-515: the building's own state still lands on the game that is not the holder */
    if (!teardownR && !heldByOther) T1261NobodyYet(0, haveSid ? std::string(sid) : std::string(), s.x, s.y);   /* T-1261: nobody holds the area yet */
    cv->why = teardownR ? "refused: teardown" : (heldByOther ? "refused: not-holder (another player holds the area)" : "refused: not-holder (nobody holds the area)");
    return 0;
}

/* THE RAID CREATION LINE (T-1122): every creation call from the raid caller (row RaidSquadCreateRet) gets a [TOWN] line with the
   town, what the gate decided and why, and whether a squad came back - at most one line per town per second (raidnow::LineDue),
   the calls in between counted onto the next line; a call that made a squad always prints. A refused raid squad is how a raid on a far-off target fails, and the
   first-refusal line above prints only once per town. ANY THREAD: the gates sit under g_tgLock. */
static std::map<std::string, raidnow::LineGate> g_raidGates;   /* per town string id; at most raidnow::kTownCap */
static raidnow::LineGate g_raidGateOverflow = { 0, 0, 0 };    /* shared by the towns past the cap */
/* kRaidSquadCreateRetRva: defined above CreateJudged (T-1122 own raid squads: the gate reads it) */
static long long g_raidCalls = 0, g_raidMade = 0, g_raidRefused = 0;
static long long g_raidRefusedPending = 0;   /* T-1122 fold b: raid-caller squads refused by the notebook-pending gate - 0 from T-1122 gate 1 on (owner 1612 a: the raid caller passes that gate; raidPassedNotebook counts it) */
static void RaidCreationLine(unsigned long long callerRva, void* town, unsigned int squadType, void* made, const CreateVerdict* cv)
{
    const long long calls = ::InterlockedIncrement64(&g_raidCalls);
    const long long nMade = made != 0 ? ::InterlockedIncrement64(&g_raidMade) : g_raidMade;
    const long long nRefused = made == 0 ? ::InterlockedIncrement64(&g_raidRefused) : g_raidRefused;
    const long long nPending = (made == 0 && cv->pending != 0) ? ::InterlockedIncrement64(&g_raidRefusedPending) : g_raidRefusedPending;
    char sid[128];
    if (town == 0) std::strcpy(sid, "(no town)");
    else if (TownSidPod(town, sid, 128) == 0) std::strcpy(sid, "?");
    const unsigned long long nowMs = (unsigned long long)::GetTickCount();
    long long skipped = 0;
    int due = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    {
        const std::string key(sid);
        std::map<std::string, raidnow::LineGate>::iterator it = g_raidGates.find(key);
        if (it == g_raidGates.end() && g_raidGates.size() < raidnow::kTownCap)
        { const raidnow::LineGate zero = { 0, 0, 0 }; it = g_raidGates.insert(std::make_pair(key, zero)).first; }
        due = raidnow::LineDue(it != g_raidGates.end() ? &it->second : &g_raidGateOverflow, nowMs, &skipped);
    }
    ::LeaveCriticalSection(&g_tgLock);
    if (due == 0 && made == 0) return;   /* a made squad always prints: the per-second gate hid T1934's retry that made one */
    char b[512];
    _snprintf(b, 511, "[TOWN] raid creation: town='%s' type=%u caller=0x%llX thread=%s squad=%s gate='%s' sector=%d,%d (raid calls %lld, made %lld, refused %lld of them %lld notebook-pending; %lld earlier calls for this town not printed - one line per town per second)",
              sid, squadType, callerRva, ::GetCurrentThreadId() != g_mainThread ? "other" : "main", made != 0 ? "made" : "none",
              cv->why, cv->sx, cv->sy, calls, nMade, nRefused, nPending, skipped);
    b[511] = 0;
    DebugLog(b);
}

/* PROBE-START: P385 */
#ifdef SW_DEV_BUILD
static int P385AskBefore(void* town, unsigned int squadType, unsigned long long callerRva, swlair::Facts* f);   /* defined after T2TownFlagsPod */
static void P385AskAfter(void* town, const swlair::Facts& f, void* made, const char* why, unsigned long long callerRva);
#endif
/* PROBE-END: P385 */
/* The hook on createRandomUnloadedSquad: the gate above, then the raid creation line for a call from the raid caller. The return
   address is read HERE, in the function the engine called. */
void* detour_create(void* self, void* faction, void* pos, void* town, unsigned long long p5, void* p6, void* p7,
                    unsigned long long p8, unsigned long long p9, unsigned char p10, void* p11, unsigned long long p12, unsigned int squadType)
{
    const unsigned long long callerRva = (unsigned long long)((uintptr_t)_ReturnAddress() - (uintptr_t)::GetModuleHandleA(0));
    CreateVerdict cv; cv.why = "?"; cv.sx = -1; cv.sy = -1; cv.pending = 0;
    /* PROBE-START: P385 */
#ifdef SW_DEV_BUILD
    swlair::Facts lairFacts;
    const int lairAsk = P385AskBefore(town, squadType, callerRva, &lairFacts);   /* read before a new squad joins the camp's list */
#endif
    /* PROBE-END: P385 */
    void* made = CreateJudged(callerRva, &cv, self, faction, pos, town, p5, p6, p7, p8, p9, p10, p11, p12, squadType);
    /* PROBE-START: P385 */
#ifdef SW_DEV_BUILD
    if (lairAsk != 0) P385AskAfter(town, lairFacts, made, cv.why, callerRva);
#endif
    /* PROBE-END: P385 */
    if (raidnow::IsRaidCaller(callerRva, kRaidSquadCreateRetRva) != 0) RaidCreationLine(callerRva, town, squadType, made, &cv);
    return made;
}

/* recruit3 (user decision 2026-09-26, 02-project-rules "Recruits"): BAR HIRE LISTS x PLAYERS, cap x4, host option
   `recruitmult` (auto|1..4; auto = the player slots seen in this world).  THE HOOK IS THIS DETOUR'S ALLOWED PATH
   (Town::spawnTheBarFlies 0x9FBE50), not the list builder 0x934E40: 0x9FBE50 is already hooked, the engine calls it
   only for a zone with no save file yet (ZoneMapContent+0xA8, recruit1 R1), and this path runs only on the game
   decision 48 lets generate - so the extra people are the holder's and reach the other game by the town-squad path
   every bar squad already takes.  THE ENGINE ROLLS EVERY EXTRA SQUAD ITSELF (recruit1 R2):
   1. Town::initialiseResidentData 0x935F90 fills the list - the engine's own first act in 0x9FBE50, which returns
      at once when Town+0x110 is set (935f90:23) - and the list is read: entries 0x98 apart at +0x328, count +0x320;
      entry +0x0 = the squad template's GameData, +0x88 = count, +0x8C = chance % (decomp_9fbe50).
   2. The engine's spawnTheBarFlies runs once over every list, exactly as vanilla.
   3. For each extra multiple the list is re-armed with every NON-hire entry's count at 0 and spawnTheBarFlies runs
      again: its own 0x935F90 call returns at once (flag set), so only the hire lists roll, each with its own count
      and chance - an independent roll per pass, so the expected hires are x mult (a raised count would not be: the
      roll stops at the first failed d100).  A count-0 entry creates nothing (9fbe50: `uVar20 < count`).
   4. Every entry gets its own count back and the list count is left 0 - the engine's own end state.
   A HIRE LIST is a template whose FCS name contains "recruit" (coopr::IsHireListName, common/recruitmult.h).
   Unique recruits: nothing here creates a person; a unique the engine picks from a generic hire list is still
   subject to the engine's own once-per-world check (Inferred). */
unsigned long long kTownInitResidentsRva = 0; static coop::AddrReg kTownInitResidentsRva_reg("TownInitialiseResidentData", &kTownInitResidentsRva);   /* the address table fills this. Steam_1.0.65 0x935F90 */   // void Town::initialiseResidentData(Town*)
typedef void (*TownInitResidentsFn)(void* town);
volatile long g_recruitMultCode = 0;        /* 0 auto, 1..4: written on the main thread from the notebook's OPTIONS map, read on the load thread */
volatile long g_recruitMultSeenInMap = 0;   /* the OPTIONS map being read named `recruitmult` (main thread only) */
long long g_rcTowns = 0, g_rcMultiplied = 0, g_rcX1 = 0, g_rcNoHire = 0, g_rcEmpty = 0, g_rcHireLists = 0, g_rcOtherLists = 0,
          g_rcBase = 0, g_rcTarget = 0, g_rcExtraPasses = 0, g_rcFault = 0, g_rcTooMany = 0, g_rcNoFn = 0, g_rcLinesDropped = 0;
const int kRcMaxEntries = 64;
std::vector<std::string> g_rcLines;         /* g_tgLock: the [RECRUIT] lines, printed on the MAIN thread by TownGenTick (this runs on the load thread) */
const size_t kRcLineCap = 64;
std::vector<std::string> g_brLines;         /* g_tgLock: T-1610 b's [RECRUIT] bar roll lines - their own queue, beside g_rcLines */
const size_t kBrLineCap = 256;
long long g_brLinesDropped = 0;

// GameData::name (+0x28, a VS2010 std::string: buffer/pointer at +0, size +0x10, capacity +0x18) - the caller holds the SEH frame
static int RcNamePod(const char* gd, char* out, int cap)
{
    out[0] = 0;
    if (gd == 0) return 0;
    const char* s = gd + 0x28;
    const size_t size = *(const size_t*)(s + 0x10), res = *(const size_t*)(s + 0x18);
    if (size >= (size_t)cap) return 0;
    const char* p = (res >= 16) ? *(const char* const*)s : s;
    if (p == 0) return 0;
    std::memcpy(out, p, size); out[size] = 0; return 1;
}
static int RcTownNamePod(void* town, char* out, int cap)
{
    __try { return RcNamePod((const char*)((RootObjectBase*)town)->getRecord(), out, cap); }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return 0; }
}
/* 1 = read, 0 = fault, 2 = more entries than the table holds (the roll then goes ahead unmultiplied) */
static int RcFillAndReadPod(void* town, TownInitResidentsFn init, int* nOut, int* counts, unsigned char* hire, int cap)
{
    __try
    {
        init(town);
        const int n = *(const int*)((const char*)town + 0x320);
        if (n < 0 || n > 4096) return 0;
        *nOut = n;
        if (n > cap) return 2;
        const char* arr = *(const char* const*)((const char*)town + 0x328);
        if (n > 0 && arr == 0) return 0;
        for (int i = 0; i < n; ++i)
        {
            const char* e = arr + (size_t)i * 0x98;
            counts[i] = *(const int*)(e + 0x88);
            char nm[128];
            hire[i] = (RcNamePod(*(const char* const*)e, nm, 128) != 0 && coopr::IsHireListName(nm)) ? 1 : 0;
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* hireOnly 1: every non-hire entry's count 0, the hire entries' own counts, list count n (an extra pass).
   hireOnly 0: every entry's own count back, list count 0 (the engine's own end state). */
static int RcRearmPod(void* town, int n, const int* counts, const unsigned char* hire, int hireOnly)
{
    __try
    {
        char* arr = *(char**)((char*)town + 0x328);
        if (n > 0 && arr == 0) return 0;
        for (int i = 0; i < n; ++i) *(int*)(arr + (size_t)i * 0x98 + 0x88) = (hireOnly != 0 && hire[i] == 0) ? 0 : counts[i];
        *(int*)((char*)town + 0x320) = (hireOnly != 0) ? n : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void RcQueueLine(const std::string& s)
{
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (g_rcLines.size() < kRcLineCap) g_rcLines.push_back(s); else ++g_rcLinesDropped;
    ::LeaveCriticalSection(&g_tgLock);
}
void RecruitDrainLines()   // MAIN THREAD
{
    std::vector<std::string> v;
    std::vector<std::string> br;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); v.swap(g_rcLines); br.swap(g_brLines); ::LeaveCriticalSection(&g_tgLock);
    for (size_t i = 0; i < v.size(); ++i) DebugLog(v[i]);
    for (size_t i = 0; i < br.size(); ++i) DebugLog(br[i]);
}
/* refill1: the towns THIS game rolled fresh (the engine's first roll of a new zone, allowed here) since the world loaded.
   The bar's usual size is recorded from such a town at its first check-up (from=firstRoll). Keyed by stringID - never a
   Town pointer; under g_tgLock because the roll's thread is not this file's to assume. */
std::set<std::string> g_rfFresh;
static void RefillNoteFreshRoll(void* town)
{
    char sid[128];
    if (TownSidPod(town, sid, 128) == 0) return;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); if (g_rfFresh.size() < 4096) g_rfFresh.insert(std::string(sid)); ::LeaveCriticalSection(&g_tgLock);
}
/* review-refill1 item 1: THE REMEMBERED LIST LENGTH, per town stringID. The engine's roll zeroes only the list count +0x320;
   the entries stay in the array at +0x328 (decomp 9fbe50: the array is only read, the one write is the count at :294;
   recruit-refill-read R2 / review-p4f HIGH-2). The refill re-arms that array with the length remembered here and NEVER
   clears the fill mark +0x110 to make initialiseResidentData 0x935F90 fill it again: that function has a second caller, the
   AI package SlaverPrisonerShipping_AnywhereTownsIncluded 0x289F50 -> 0x9381C0 (Inferred on the AI worker thread), and it
   returns early only while +0x110 is 1. Captured before the engine's roll zeroes the count (detour_barFlies,
   BarFliesWithRecruitMult) and after the refill's own init; cleared with the world (RefillTeardown). Under g_tgLock. */
std::map<std::string, int> g_rfListLen;
static int RfCountMarkPod(void* town, int* n, int* mark)
{
    __try { *n = *(const int*)((const char*)town + 0x320); *mark = (int)*(const unsigned char*)((const char*)town + 0x110); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void RfRememberLen(void* town, int n)
{
    if (n <= 0 || n > 4096) return;
    char sid[128];
    if (TownSidPod(town, sid, 128) == 0) return;
    const std::string key(sid);
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (g_rfListLen.size() < 4096 || g_rfListLen.find(key) != g_rfListLen.end()) g_rfListLen[key] = n;
    ::LeaveCriticalSection(&g_tgLock);
}
static int RfRememberedLen(const std::string& key)
{
    int n = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    const std::map<std::string, int>::const_iterator it = g_rfListLen.find(key);
    if (it != g_rfListLen.end()) n = it->second;
    ::LeaveCriticalSection(&g_tgLock);
    return n;
}
// the holder's allowed bar roll (detour_barFlies below), on the engine's own load thread. The rolls made: 1 + the extra passes (1 when the
// engine's roll ran alone: no residents call, or the list unread), 0 = the list was already spent (nothing to roll).
int BarFliesWithRecruitMult(void* town)
{
    ::InterlockedIncrement64(&g_rcTowns);
    const long code = g_recruitMultCode;
    const int slots = ZonesSlotsSeen();
    const int mult = coopr::RecruitMultEffective((int)code, slots);
    if (kTownInitResidentsRva == 0) { ::InterlockedIncrement64(&g_rcNoFn); orig_barFlies(town); return 1; }
    const TownInitResidentsFn init = (TownInitResidentsFn)((uintptr_t)::GetModuleHandleA(0) + (uintptr_t)kTownInitResidentsRva);
    int n = 0; int counts[kRcMaxEntries]; unsigned char hire[kRcMaxEntries];
    const int rd = RcFillAndReadPod(town, init, &n, counts, hire, kRcMaxEntries);
    if (rd != 1) { ::InterlockedIncrement64(rd == 2 ? &g_rcTooMany : &g_rcFault); orig_barFlies(town); return 1; }
    RfRememberLen(town, n);   /* review-refill1 item 1: the list length, before the engine's roll zeroes the count (the entries stay) */
    int hireLists = 0, otherLists = 0, base = 0;
    for (int i = 0; i < n; ++i) { if (hire[i] != 0) { ++hireLists; if (counts[i] > 0) base += counts[i]; } else ++otherLists; }
    orig_barFlies(town);   /* the engine's own roll of every list, exactly as vanilla */
    if (n == 0) { ::InterlockedIncrement64(&g_rcEmpty); return 0; }   /* a list already spent (a later activation of the same Town): nothing to roll */
    RefillNoteFreshRoll(town);   /* refill1: a real first roll - its first check-up records the bar's usual size */
    int passes = 0; bool fault = false;
    if (mult > 1 && base > 0)
    {
        for (int p = 1; p < mult; ++p)
        {
            if (RcRearmPod(town, n, counts, hire, 1) == 0) { fault = true; break; }
            orig_barFlies(town);   /* hire lists only: every other entry's count is 0 for this pass */
            ++passes;
        }
        if (RcRearmPod(town, n, counts, hire, 0) == 0) fault = true;
    }
    if (fault) ::InterlockedIncrement64(&g_rcFault);
    if (base == 0) ::InterlockedIncrement64(&g_rcNoHire); else if (passes > 0) ::InterlockedIncrement64(&g_rcMultiplied); else ::InterlockedIncrement64(&g_rcX1);
    ::InterlockedExchangeAdd64(&g_rcHireLists, hireLists); ::InterlockedExchangeAdd64(&g_rcOtherLists, otherLists);
    ::InterlockedExchangeAdd64(&g_rcBase, base); ::InterlockedExchangeAdd64(&g_rcTarget, (long long)base * (passes + 1)); ::InterlockedExchangeAdd64(&g_rcExtraPasses, passes);
    char sid[128]; if (TownSidPod(town, sid, 128) == 0) { sid[0] = '?'; sid[1] = 0; }
    char nm[128]; if (RcTownNamePod(town, nm, 128) == 0) { nm[0] = '?'; nm[1] = 0; }
    char b[512];
    _snprintf(b, 511, "[RECRUIT] bar town=%s (%s) hireSquads base=%d x%d -> %d (hireLists=%d otherLists=%d extraPasses=%d option=%s slotsSeen=%d fault=%d; base = the hire lists' own counts, the most one engine roll can make)",
              nm, sid, base, passes + 1, base * (passes + 1), hireLists, otherLists, passes, coopr::RecruitMultName((int)code), slots, fault ? 1 : 0);
    b[511] = 0; RcQueueLine(b);
    return passes + 1;
}
void RecruitReport()   // MAIN THREAD
{
    RecruitDrainLines();
    const long code = g_recruitMultCode; const int slots = ZonesSlotsSeen();
    DebugLog("[RECRUIT] REPORT option=" + std::string(coopr::RecruitMultName((int)code)) + " slotsSeen=" + N(slots) + " effective=x" + N(coopr::RecruitMultEffective((int)code, slots))
             + " towns=" + N(g_rcTowns) + " multiplied=" + N(g_rcMultiplied) + " x1=" + N(g_rcX1) + " noHireLists=" + N(g_rcNoHire) + " spent=" + N(g_rcEmpty)
             + " hireLists=" + N(g_rcHireLists) + " otherLists=" + N(g_rcOtherLists) + " hireBase=" + N(g_rcBase) + " hireTarget=" + N(g_rcTarget)
             + " extraPasses=" + N(g_rcExtraPasses) + " fault=" + N(g_rcFault) + " tooMany=" + N(g_rcTooMany) + " noInitFn=" + N(g_rcNoFn) + " linesDropped=" + N(g_rcLinesDropped) + " barRollLinesDropped=" + N(g_brLinesDropped));
}

/* T-392 (owner 335 a): THE SET-ASIDE WORK. A bar list set aside stays in g_barPend (an identity token, never dereferenced -
   above). A building's residents set aside are kept here BY THE BUILDING'S POSITION KEY (items.cpp's P7n key: base record,
   sector, position in tenths - ObjectPositionKey), never by pointer, with the stringID of the building's town and its x/z.
   Both are offered again from the engine's own per-town check-up (T392Reoffer, beside RefillCheck). Cleared at every world
   teardown, beside g_barPend. Under g_tgLock. */
struct T392ResPend { std::string sid; std::string town; /* town: the placed key of its town, for the repair's REOPEN ("" = not set aside by the repair) */ float x, z; long tries; int stateAtLoad; long sentGen; int acked; int pendAside; int reopen; T392ResPend() : x(0.0f), z(0.0f), tries(0), stateAtLoad(0), sentGen(0), acked(0), pendAside(0), reopen(0) {} };   /* reopen = set aside by the empty-building repair: its row goes up as REOPEN, not ADD */   /* pendAside = set aside because a note of the town held (T591PendingAside) */   /* sentGen = the link generation this entry's ADD went out on (0 = not sent; -1 = not sendable) */   /* stateAtLoad = the building-state step ran when the squads were set aside */
std::map<std::string, T392ResPend> g_t392Res;   /* T-392 fold (owner 317 a): grows as needed, never refuses */
std::map<std::string, std::string> g_t392ResCursor;   /* T-392 fold (review MED): town sid -> the last key its check-up looked at (round-robin) */
std::set<std::string> g_t392DeferLogged, g_t392WaitLogged;   /* "<kind>|<town sid>": the first-per-town lines */
/* T-798 (a): per building, the could-not-tell reason (owedpop::kHas*) its residents wait line last named; every such wait counted by
   reason (residentsWaitWhy[...] on the report). MAIN THREAD */
std::map<std::string, int> g_t798WhyLogged;
long long g_t798WaitWhy[owedpop::kHasReasons] = { 0, 0, 0, 0, 0 };
long long g_t798WhyLines = 0;
/* T-798: a group on a town's residents list whose home read faults - its faults in a row, per check-up round (g_t798Checkup, one per
   town check-up), by its list node; a good read clears it (T798GroupFaultStep). Under g_tgLock. */
struct T798Fault { int run; long long round; int logged; T798Fault() : run(0), round(-1), logged(0) {} };
std::map<const void*, T798Fault> g_t798GroupFaults;
long long g_t798Checkup = 0, g_t798GroupFaultGivenUp = 0, g_t798GroupFaultLines = 0;
/* T-798 (c): the empty-building repair - town key (townrefill::TownId) -> the last building key it looked at (round-robin, as g_t392ResCursor); the
   buildings it set aside this session (each at most once); the towns this game set residents aside in this session (the
   owedpop::kT392RepairOldWorlds 0 eligibility). Under g_tgLock */
std::map<std::string, std::string> g_t392RepairCursor;
std::set<std::string> g_t392Repaired, g_t392AsideTowns;
long long g_t392RepairLooked = 0, g_t392RepairSetAside = 0, g_t392RepairListFull = 0, g_t392RepairLines = 0, g_t392RepairGateShut = 0,
          g_t392RepairNotPop = 0, g_t392RepairRefused = 0;
std::set<std::string> g_t392RepairRefusedLogged;   /* MAIN THREAD: towns whose first refused building was logged this session */
/* the repair's REOPENs (owedpop::ReopenDecide on the world server): sent, accepted (the row came back stored), refused (GONE with a
   reason - the building's repaired mark is cleared so the next repair look reads it again live); the buildings waiting for a verdict
   and the lines written (one per building per verdict, the first kRepairReopenLines), both under g_tgLock */
long long g_repairReopenSent = 0, g_repairReopenAccepted = 0, g_repairReopenRefused = 0, g_repairReopenFull = 0;   /* accepted = a row came back for an asked building (stored); full = the world server's table was full, this game makes the people */
std::set<std::string> g_repairReopenAsked, g_repairReopenLogged;
const size_t kRepairReopenLines = 60;
static void RepairReopenLine(const std::string& verdict, const std::string& key, const std::string& line)
{
    bool first = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (g_repairReopenLogged.size() < kRepairReopenLines) first = g_repairReopenLogged.insert(verdict + "|" + key).second;
    ::LeaveCriticalSection(&g_tgLock);
    if (first) OwedLine(line + " (one line per building per verdict, the first " + N((long long)kRepairReopenLines) + "; repairReopen[...] counts all)");
}
void* g_t392Factory = 0;   /* the engine's one RootObjectFactory (chooseResidents passes the global DAT_142133550); cleared at teardown, set again by the next populateBuilding */
static void T392DeferLog(const char* kind, const std::string& sid, int sx, int sy, const char* cause, const char* bkey)
{
    ::InterlockedIncrement64(std::strcmp(kind, "bar") == 0 ? &g_t392DeferBar : &g_t392DeferRes);
    bool first = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); first = g_t392DeferLogged.insert(std::string(kind) + "|" + sid).second; ::LeaveCriticalSection(&g_tgLock);
    if (!first) return;
    DebugLog("[TOWN] deferred kind=" + std::string(kind) + " town=" + sid + " sector=" + N(sx) + "," + N(sy) + " cause=" + std::string(cause)
             + (bkey != 0 ? " building=" + std::string(bkey) : std::string()) + " next=town-checkup");
}
static size_t T392ResCount() { size_t c = 0; TgLockInit(); ::EnterCriticalSection(&g_tgLock); c = g_t392Res.size(); ::LeaveCriticalSection(&g_tgLock); return c; }
/* the entries waiting now that were set aside because a note of the town held (the report) */
static long long T591WaitingNow() { long long c = 0; TgLockInit(); ::EnterCriticalSection(&g_tgLock); for (std::map<std::string, T392ResPend>::const_iterator it = g_t392Res.begin(); it != g_t392Res.end(); ++it) if (it->second.pendAside != 0) ++c; ::LeaveCriticalSection(&g_tgLock); return c; }
static void T392ResErase(const char* key)
{
    const std::string k(key);
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_t392Res.erase(k); ::LeaveCriticalSection(&g_tgLock);
    T1076Forget("res|" + k);   /* settled: it no longer waits on its area loading either */
}
/* new, or a repeat of a key already waiting (T-392 fold, owner 317 a: the table grows, nothing is refused) */
static void T392ResRecord(const char* key, const char* sid, float x, float z)
{
    const std::string k(key);
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    std::map<std::string, T392ResPend>::iterator it = g_t392Res.find(k);
    if (it != g_t392Res.end()) ++it->second.tries;
    else { T392ResPend p; p.sid = sid; p.x = x; p.z = z; p.tries = 1; g_t392Res[k] = p; }
    if (sid != 0 && sid[0] != 0) g_t392AsideTowns.insert(std::string(sid));   /* T-798 (c): this town has had residents set aside */
    ::LeaveCriticalSection(&g_tgLock);
}
typedef char T581CausesAgree[(owedpop::kCauseOwed == townreoffer::kDefOwed && owedpop::kCauseTestLever == townreoffer::kDefTestLever && owedpop::kCauseNone == townreoffer::kDefNone) ? 1 : -1];   /* a compile error here = owedpop.h and townreoffer.h disagree */
/* T-581: where one item of set-aside work stands with the world server: 1 = an owed row (*claim = owedpop::kClaim* as seen here);
   2 = this game's own, its ADD sent on this link and not back yet; 0 = only this game knows it. ANY THREAD. */
static int OwedStored(unsigned kind, const std::string& key, int* claim)
{
    const long gen = (long)StoreLinkGen();
    int r = 0, c = (int)owedpop::kClaimNone;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    const owedpop::Table::const_iterator it = g_owed.find(owedpop::TableKey(kind, key));
    if (it != g_owed.end()) { r = 1; c = it->second.claimant; }
    else
    {
        long sent = 0;
        if (kind == owedpop::kKindResidents) { const std::map<std::string, T392ResPend>::const_iterator l = g_t392Res.find(key); if (l != g_t392Res.end()) sent = l->second.sentGen; }
        else { const std::map<std::string, OwedBarLocal>::const_iterator l = g_owedBars.find(key); if (l != g_owedBars.end()) sent = l->second.sentGen; }
        if (sent > 0 && sent == gen) r = 2;
    }
    ::LeaveCriticalSection(&g_tgLock);
    if (claim != 0) *claim = c;
    return r;
}
static size_t OwedRowCount() { size_t c = 0; TgLockInit(); ::EnterCriticalSection(&g_tgLock); c = g_owed.size(); ::LeaveCriticalSection(&g_tgLock); return c; }
/* any owed row, or any set-aside work of this game's own (sent or not) - the load gates' cheap first test. ANY THREAD */
static bool OwedAnyWork() { bool a = false; TgLockInit(); ::EnterCriticalSection(&g_tgLock); a = !g_owed.empty() || !g_owedBars.empty() || !g_t392Res.empty(); ::LeaveCriticalSection(&g_tgLock); return a; }
static bool OwedSendDone(unsigned kind, const std::string& key, unsigned why, bool queueOnFail = true);   /* defined with the re-offer below */
/* this game made an owed row's people. They exist only in this game's memory until a save of its own holds them, so the row
   is not DONE yet: it stays on the world server, and this game's, until this game's next profile save asked for after this moment
   has finished (TownGenOwedSaveFinished sends DONE made then). ANY THREAD. */
static void OwedSettleNote(unsigned kind, const std::string& key)
{
    const long seq = StoreSaveRequestSeq();
    int held = 0;
    std::string area; Sector sc; sc.x = -1; sc.y = -1;   /* T-1363: the row's area - DONE made also waits for a record of it accepted after this make */
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    { const owedpop::Table::const_iterator it = g_owed.find(owedpop::TableKey(kind, key)); held = (it != g_owed.end() && it->second.claimant == (int)owedpop::kClaimYou) ? 1 : 0;
      if (it != g_owed.end()) { sc = SectorOf(it->second.x, it->second.z); area = "zone." + N((long long)sc.x) + "." + N((long long)sc.y); } }
    owedpop::SettleNote(&g_owedSettle, kind, key, seq, held, area, sc.x, sc.y);
    ++g_owedSettleNoted;
    ::LeaveCriticalSection(&g_tgLock);
    OwedLine(std::string("[OWED] made kind=") + owedpop::KindName(kind) + (kind == owedpop::kKindBar ? " town=" : " building=") + key + " held=" + N((long long)held)
             + " - the row stays on the world server, this game's, until this game's next save (asked for after save request " + N((long long)seq) + ") has finished"
             + (area.empty() ? std::string(" (no row here: the save alone settles it)") : " and the world server has taken a record of " + area + " written after this make (else DONE fault when this game's hold of it ends)"));
}
/* is this row held back here - made by this game and no finished save of its own holds it yet, or settled by such a save with its
   DONE not yet answered by the world server's GONE? ANY THREAD */
static int OwedSettling(unsigned kind, const std::string& key)
{
    int r = 0;
    const std::string tk = owedpop::TableKey(kind, key);
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); r = (g_owedSettle.find(tk) != g_owedSettle.end() || g_owedDoneOwed.find(tk) != g_owedDoneOwed.end()) ? 1 : 0; ::LeaveCriticalSection(&g_tgLock);
    return r;
}
/* this game's gate let a town's bar roll through (the engine rolled it): this game's own record of it ends, and an owed row
   for it settles at this game's next finished save (OwedSettleNote). ANY THREAD. */
static void OwedBarMade(void* town)
{
    char sid[128];
    if (town == 0 || TownSidPod(town, sid, 128) == 0) return;
    const int st = OwedStored(owedpop::kKindBar, sid, 0);
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    g_owedBars.erase(sid);
    ::LeaveCriticalSection(&g_tgLock);
    if (st != 0) OwedSettleNote(owedpop::kKindBar, sid);
}
/* T-581: the world's own object factory - the one chooseResidents passes populateBuilding (GameWorld+0x4A0, DAT_142133550) - for a
   check-up in a world where no populateBuilding has run (every zone loaded from its save). 0 = unreadable. */
static void* OwedWorldFactoryPod()
{
    __try { ::GameWorld* w = GameWorldPtr(); return w != 0 ? (void*)w->objectFactory : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* T-515: the building's ruin flag (+0x1A1, setDestroyed 0x5567F0) and door count (+0x1C0, getDoor 0xF7040); -1 = unread */
static void T515RuinPod(void* b, int* ruin, int* doors)
{
    *ruin = -1; *doors = -1;
    if (b == 0) return;
    __try { *ruin = (int)*(const unsigned char*)((const char*)b + 0x1A1); *doors = (int)*(const unsigned int*)((const char*)b + 0x1C0); }
    __except (EXCEPTION_EXECUTE_HANDLER) { *ruin = -1; *doors = -1; }
}
static int T515BldTemplatePod(void* b, void** out)
{
    *out = 0;
    __try { *out = *(void* const*)((const char*)b + 0xF0); return 1; }   /* the building's resident template (decomp_57ea30:28) */
    __except (EXCEPTION_EXECUTE_HANDLER) { *out = 0; return 0; }
}
/* T-1090: CAN A BUILDING'S RESIDENT TEMPLATE MAKE ANYONE (src/common/tplnobody.h). bt = Building+0xF0, the squad template
   populateBuilding makes the building's residents from. Its reference lists (map +0x2B8: node next +0, name +0x10, entries
   +0x38..+0x40 of 0x40 bytes each - the walk T2TplPod does) are counted by name, and its two random counts are read from its int map
   +0x178 (node: name +0x10, the int +0x38; decomp_582f80:504-522). The template's stringID (+0x58) is copied into sidOut ("?" unread).
   Returns 1 it can make people, 0 it makes nobody, -1 not read (no template, a fault or a malformed list: the caller keeps today's
   behaviour). Reads only; the thread that may read the building. */
static int T1090TplCanMakePod(const void* bt, char* sidOut, int sidCap)
{
    if (sidOut != 0 && sidCap >= 2) { sidOut[0] = '?'; sidOut[1] = 0; }
    if (bt == 0) return -1;
    int counts[tplnobody::kLists];
    for (int i = 0; i < tplnobody::kLists; ++i) counts[i] = 0;
    int randMin = 0, randMax = 0;
    __try
    {
        const char* t = (const char*)bt;
        if (sidOut != 0 && sidCap >= 2)
        {
            const char* s = t + 0x58;
            const unsigned long long len = *(const unsigned long long*)(s + 0x10), sc = *(const unsigned long long*)(s + 0x18);
            const char* txt = (sc > 15) ? *(const char* const*)s : s;
            const unsigned long long k = len < (unsigned long long)(sidCap - 1) ? len : (unsigned long long)(sidCap - 1);
            std::memcpy(sidOut, txt, (size_t)k);
            sidOut[k] = 0;
        }
        const char* m = t + 0x2B8;
        if (*(const unsigned long long*)(m + 0x20) != 0)
        {
            const char* node = *(const char* const*)(*(const char* const*)(m + 0x38) + *(const long long*)(m + 0x18) * 8);
            for (int guard = 0; node != 0; node = *(const char* const*)node)
            {
                if (++guard > 4096) return -1;
                const char* s = node + 0x10;
                const unsigned long long len = *(const unsigned long long*)(s + 0x10), sc = *(const unsigned long long*)(s + 0x18);
                const int li = tplnobody::ListIndex((sc > 15) ? *(const char* const*)s : s, len);
                if (li < 0) continue;
                const char* b = *(const char* const*)(node + 0x38);
                const char* e = *(const char* const*)(node + 0x40);
                if (e < b || ((e - b) % 0x40) != 0) return -1;
                counts[li] += (int)((e - b) / 0x40);
            }
        }
        const char* im = t + 0x178;
        if (*(const unsigned long long*)(im + 0x20) != 0)
        {
            const char* node = *(const char* const*)(*(const char* const*)(im + 0x38) + *(const long long*)(im + 0x18) * 8);
            for (int guard = 0; node != 0; node = *(const char* const*)node)
            {
                if (++guard > 4096) return -1;
                const char* s = node + 0x10;
                const unsigned long long len = *(const unsigned long long*)(s + 0x10), sc = *(const unsigned long long*)(s + 0x18);
                const int rk = tplnobody::RandomKey((sc > 15) ? *(const char* const*)s : s, len);
                if (rk == 1) randMin = *(const int*)(node + 0x38);
                else if (rk == 2) randMax = *(const int*)(node + 0x38);
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
    return tplnobody::CanMakePeople(counts, randMin, randMax);
}
/* T-1090: 1 = building b's resident template was read and makes nobody (tsid: its stringID); 0 = it can make people or was not read */
static int T1090TemplateNobody(void* b, char* tsid, int cap)
{
    void* bt = 0;
    if (cap >= 2) { tsid[0] = '?'; tsid[1] = 0; }
    if (b == 0 || T515BldTemplatePod(b, &bt) == 0 || bt == 0) return 0;
    return tplnobody::Skips(T1090TplCanMakePod(bt, tsid, cap));
}
/* T-1090: the buildings each road skipped because their template makes nobody (the [TG] line: repairNobody=,
   templateNobody[aside,reoffer]=), and the road|building pairs already named - one line each (the set under g_tgLock) */
long long g_t1090RepairNobody = 0, g_t1090ReofferNobody = 0;   /* MAIN THREAD */
long long g_t1090AsideNobody = 0;   /* the load-time gate's thread: interlocked */
std::set<std::string> g_t1090NobodySaid;
static void T1090NobodyLine(const char* road, const std::string& key, const std::string& line)
{
    bool first = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (g_t1090NobodySaid.size() < 4096) first = g_t1090NobodySaid.insert(std::string(road) + "|" + key).second;
    ::LeaveCriticalSection(&g_tgLock);
    if (first) DebugLog(line);
}
static int T515StatePod(void* b, void* t)
{
    __try { orig_bldState(b, t); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void T515Log(int changed, const std::string& line)
{
    if (::InterlockedIncrement(changed != 0 ? &g_t515ChangeLines : &g_t515Lines) <= (changed != 0 ? kT515ChangeLineCap : kT515LineCap)) DebugLog(line);
}
const int kT392KeyRoom = 128;
static int T392Key(void* building, char* out);   /* T-515: defined with the residents gate below */
/* A PLAYER'S HOUSE (townreoffer::PlayerHouseSkips). The owner is read LIVE (vt+0x58, the engine's own read at the top of
   populateBuilding) with its player marker (Faction+0x250); another player's stand-in is IsStandInFaction or a faction whose record id
   names a player slot (StandInRecordSlot >= 0, or -2 the old two-player id); on the main thread the build records (build.cpp
   BuildKeyPlayerPiece) are asked only for a building with NO owner yet (a stand-in not arrived after a load) - a building a real NPC
   faction owns is that faction's whatever an older record says (review MED 3). Not populated (TownGenPlayerHouseSkip), no
   building-state step for a squad set aside in it (T515AsideState), and never given as a group's home (T591GiveHomeTo). */
long long g_t805PopSkipped = 0, g_t805RerunSkipped = 0, g_t805StateSkipped = 0, g_t805HomeRefused = 0, g_t805Lines = 0;
long long g_t805BuyAsked = 0, g_t805BuyKept = 0, g_t805BuyDropped = 0, g_t805BuyLines = 0;   /* owner 809 b / 813 b: TownGenBuyHeld */
std::set<std::string> g_t805Logged;   /* the buildings whose line was written (once each this world); under g_tgLock */
static int T805OwnerPod(void* b, int* marker, void** fOut)
{
    typedef void* (*T805OwnerFn)(void*);
    *marker = 0; *fOut = 0;
    __try
    {
        void** vt = *(void***)b;
        void* const f = ((T805OwnerFn)vt[0x58 / 8])(b);
        *fOut = f;
        if (f != 0) *marker = (*(void* const*)((const char*)f + 0x250) != 0) ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *marker = 0; *fOut = 0; return 0; }
}
static int T805PlayerHouse(void* b)
{
    if (b == 0) return townreoffer::kHouseNot;
    int marker = 0; void* f = 0;
    const int rd = T805OwnerPod(b, &marker, &f);
    if (rd == 0) return townreoffer::PlayerHouseSkips(0, 0, 0, 1);   /* unreadable: as before */
    int standIn = 0;
    if (f != 0 && marker == 0) { const int rs = StandInRecordSlot((::Faction*)f); standIn = (IsStandInFaction((::Faction*)f) || rs >= 0 || rs == -2) ? 1 : 0; }
    int rec = 0;
    if (f == 0 && g_mainThread != 0 && ::GetCurrentThreadId() == g_mainThread)   /* no owner yet: the build records name it (review MED 3) */
    {
        char k[kT392KeyRoom]; k[0] = 0;
        if (T392Key(b, k) != 0) rec = (BuildKeyPlayerPiece(k) == 1) ? 1 : 0;
    }
    return townreoffer::PlayerHouseSkips(marker, standIn, rec, 0);
}
static int T805PopulateSkip(void* building, int rerun)
{
    if (building == 0) return 0;
    const int h = T805PlayerHouse(building);
    if (h == townreoffer::kHouseNot) return 0;
    ::InterlockedIncrement64(rerun != 0 ? &g_t805RerunSkipped : &g_t805PopSkipped);
    char key[kT392KeyRoom]; key[0] = 0;
    if (T392Key(building, key) == 0) key[0] = 0;
    if (key[0] != 0) T392ResErase(key);   /* answered: a player's house waits for no residents */
    const std::string k(key[0] != 0 ? key : "?");
    bool first = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); first = g_t805Logged.insert(k).second; ::LeaveCriticalSection(&g_tgLock);
    if (first && ::InterlockedIncrement64(&g_t805Lines) <= 200) DebugLog("[TOWN] player house " + k + ": residents step skipped (owner " + std::string(townreoffer::PlayerHouseWord(h)) + ")");
    return 1;
}
static std::string T805Report()
{
    return " playerHouse[populateSkipped,rerunSkipped,stateSkipped,homeRefused]=" + N(g_t805PopSkipped) + "," + N(g_t805RerunSkipped)
           + "," + N(g_t805StateSkipped) + "," + N(g_t805HomeRefused)
           + " buyHeld[asked,kept,dropped]=" + N(g_t805BuyAsked) + "," + N(g_t805BuyKept) + "," + N(g_t805BuyDropped);
}
/* T-515: A SQUAD SET ASIDE STILL TAKES THE ENGINE'S BUILDING-STATE STEP, at the moment and on the thread the engine itself takes
   it (inside createRandomUnloadedSquad, before the squad is made - decomp_57ea30:34). The Hub's walls carry "building ruined" in
   their (empty) resident template: without this step they stand whole until the re-offer runs it, and that late ruin deletes a
   gate's doors while the gate pass may hold a finished batch for them (getDoor() null, written without a check). Off the main
   thread setDestroyed re-posts itself as message 16 (decomp_5567f0), exactly as for the engine's own call here. The entry is
   marked so the re-offer's populateBuilding does not take the step a second time (detour_bldState). Called by detour_create's
   set-aside branch, on the thread whose building-sector context names the building (g_t392PopKey). */
static void T515AsideState(void* b, void* tmpl, const char* road)
{
    if (b != 0 && T805PlayerHouse(b) != townreoffer::kHouseNot) { ::InterlockedIncrement64(&g_t805StateSkipped); return; }   /* a player's house takes no building-state step from a resident template */
    if (orig_bldState == 0) { ::InterlockedIncrement64(&g_t515NoHook); return; }
    void* bt = 0;
    if (b != 0 && tmpl == 0 && T515BldTemplatePod(b, &bt) == 0) { ::InterlockedIncrement64(&g_t515Fault); return; }
    const int which = townreoffer::AsideStateTemplate(b != 0 ? 1 : 0, tmpl != 0 ? 1 : 0, bt != 0 ? 1 : 0);
    if (which == townreoffer::kStateNone) { ::InterlockedIncrement64(&g_t515NoTemplate); return; }
    int r0 = -1, d0 = -1, r1 = -1, d1 = -1;
    T515RuinPod(b, &r0, &d0);
    if (T515StatePod(b, which == townreoffer::kStateArg ? tmpl : bt) == 0) { ::InterlockedIncrement64(&g_t515Fault); return; }
    ::InterlockedIncrement64(&g_t515Applied);
    T515RuinPod(b, &r1, &d1);
    /* only a SET-ASIDE building has a waiting entry, and only then does g_t392PopKey name this building (the gate writes it on
       its set-aside answer); a building the gate let through has no entry (the gate erased it), so nothing re-runs its step */
    const int aside = (g_t392PopAside != 0) ? 1 : 0;
    std::string key;
    if (aside != 0)
    {
        key = g_t392PopKey;
        TgLockInit(); ::EnterCriticalSection(&g_tgLock);
        { std::map<std::string, T392ResPend>::iterator it = g_t392Res.find(key); if (it != g_t392Res.end()) it->second.stateAtLoad = 1; }
        ::LeaveCriticalSection(&g_tgLock);
    }
    else
    {
        ::InterlockedIncrement64(&g_t515RefusedApplied);
        char k[kT392KeyRoom];
        key = (T392Key(b, k) != 0) ? std::string(k) : std::string("?");
    }
    T515Log((r0 != r1 || d0 != d1) ? 1 : 0, "[TOWN] building state at load road=" + std::string(road) + " building=" + key + " template=" + (which == townreoffer::kStateArg ? "squad" : "building")
            + " ruin=" + N(r0) + "->" + N(r1) + " doors=" + N(d0) + "->" + N(d1)
            + " thread=" + (::GetCurrentThreadId() == g_mainThread ? "main" : "other (a ruin lands at the engine's message 16)"));
}
/* T-515: A BUILDING SQUAD REFUSED BY ANOTHER RESIDENTS ROAD (not the holder, notebook people pending, no notebook) is refused
   before the engine's own function runs, so its building-state step never ran either: on the game that is not the holder The
   Hub's walls stayed whole while the holder's were ruins. The step is taken here whenever the refusal is inside a building's
   populateBuilding on this thread (townreoffer::RefusedSquadTakesState) - never while the engine frees the world. No waiting
   entry exists for such a building (the gate let its populateBuilding through), so the re-offer never repeats the step. */
static void T515RefusedState(void* b, void* tmpl, int teardown, const char* road)
{
    int sx = -1, sy = -1;
    const int inB = T392PopSector(&sx, &sy);
    if (townreoffer::RefusedSquadTakesState(inB, b != 0 ? 1 : 0, teardown) == 0) return;
    T515AsideState(b, tmpl, road);
}
/* T-515: THE ENGINE'S BUILDING-STATE STEP, hooked for one decision: inside the re-offer's populateBuilding (MAIN THREAD) for a
   building whose step already ran when its squads were set aside, the step is skipped - the ruin and both fields would be written
   the same again, but the town's nest list would get each "nest" entry a second time. Everything else runs the original. */
void detour_bldState(void* b, void* tmpl)
{
    const int mine = (b != 0 && b == g_t515RerunBld && ::GetCurrentThreadId() == g_mainThread) ? 1 : 0;
    if (townreoffer::RerunStateSkips(mine, mine != 0 ? (int)g_t515RerunAtLoad : 0) != 0) { ::InterlockedIncrement64(&g_t515RerunSkipped); return; }
    if (mine != 0) ::InterlockedIncrement64(&g_t515RerunRan);
    orig_bldState(b, tmpl);
}
/* T-392 (owner 335 a): THE RESIDENTS GATE, asked by worldgen.cpp's populateBuilding detour before the original runs.
   1 = run the original now: this game may invent there, or another game holds the area (its squads are then refused one by
   one inside, exactly as today), or the engine is freeing the world, or there is nothing to decide with.
   0 = SET ASIDE: no notebook link, no fresh map, or nobody holds the area - none of them is an answer about the area, and
   chooseResidents runs once per never-saved zone, so a refusal here used to empty the buildings for the visit.
   The building is judged where it STANDS (its own position). Skipping the original and running it later does the same work:
   chooseResidents reads nothing populateBuilding produced (decomp_936200:144-175), and populateBuilding re-checks its own
   preconditions when it runs (decomp_57ed90:55-71). MAIN THREAD in practice (chooseResidents <- loadPhase2 <-
   updateMainThread); the table is under g_tgLock regardless. */
/* T-392 fold (review H1): every T-392 key is built with the resolver's OWN cap (items.cpp kBoxKeyCap, read through
   BoxKeyCap), so a key whose plain form does not fit is hashed here exactly as the resolver's walk hashes it - the round
   trip is byte-identical by construction. `out` holds kT392KeyRoom bytes. 1 = built. */
static int T392Key(void* building, char* out)
{
    out[0] = 0;
    const int cap = BoxKeyCap();
    if (cap <= 0 || cap > kT392KeyRoom) return 0;
    return ObjectPositionKey(building, out, cap, "", 3, 0);
}
/* T-392 fold (review LOW): the load-time gate's OWN question over one locked AreaViewTS read - asked by the residents gate, the
   bar and residents re-offers and the town fill alike. T-1261 (owner decision 1531): MayMakeFromView, the named holder only (no
   loaded-here or next-to-the-player presumption), so the re-offer generates only once the world server has named this game.
   *heldOut = held. T-1076: *loadedOut = loadedHere (1 = the area is in this game's KEPT set - decision 1556 fold 2 (re-check M2): AreaViewTS
   answers the areas this game's engine keeps, not one it is loading or unloading). */
static int T392MayAt(const Sector& s, int* heldOut, int* loadedOut = 0)
{
    int h = 0, m = 0, l = 0;
    AreaViewTS(s, &h, &m, 0, &l, 0, 0);
    const int may = MayMakeFromView(h, m);
    if (heldOut != 0) *heldOut = h;
    if (loadedOut != 0) *loadedOut = l;
    return may;
}
/* T-1261 fold (review LOW 4): ANOTHER GAME'S ANSWER WAITS FOR ITS NAMING TO BE CONFIRMED. A named holder may not have the area in its
   loaded bits (T-1285: no longer ahead of its report; decision 1556: a holder that drops the area passes it at once to another lister or
   to nobody, areaclaim.h AreaChargeDecide - a map can still lag the bits); a set-aside item settled as `answered-other` inside that window was forgotten here and the town
   stayed empty if the area then passed to this game. The check-up's answer `another game holds it` stands only once the named holder
   has the area in its loaded bits (HolderLoadedTS 1); until then the item waits (townreoffer::OtherConfirmed). MAIN THREAD. */
static int T1261HolderConfirmedWait(int d, int held, const Sector& s)
{
    if (d != townreoffer::kReOther || held != 1) return d;
    const int w = townreoffer::OtherConfirmed(d, held, HolderLoadedTS(s));
    if (w != d) ++g_t1261OtherUnconfirmed;
    return w;
}
/* T-438: the town's resident-bucket count - the int at bucket+8 that populateBuilding's tail adds the building's expected
   headcount to (decomp_57ed90:197-199; the bucket is the town population manager's vt+0x8 with type 1, as T2NodesPod reads it).
   Read before and after an engine call so a run can see what each call added. 1 read; 0 none or fault. ANY THREAD */
typedef char* (*T438BucketFn)(void* mgr, int type);
static int T392ResCountPod(void* town, int* out)
{
    *out = 0;
    if (town == 0) return 0;
    __try
    {
        char* mgr = *(char* const*)((const char*)town + 0xE0);
        if (mgr == 0) return 0;
        char* b = ((T438BucketFn)((*(void* const* const*)mgr)[1]))(mgr, 1);
        if (b == 0) return 0;
        *out = *(const int*)(b + 8);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* T-438 (b): the type-1 bucket's budget pair - the +8 int and the +0xC float populateBuilding's tail adds the same expected
   headcount to (decomp_57ed90:198-199); +0xC is the regrow budget the marker 0x929150 reads (decomp_92926a:33). 1 read; 0 none
   or fault. MAIN THREAD (the re-offer) */
static int T392ResBudgetPod(void* town, int* n, float* f)
{
    *n = 0; *f = 0.0f;
    if (town == 0) return 0;
    __try
    {
        char* mgr = *(char* const*)((const char*)town + 0xE0);
        if (mgr == 0) return 0;
        char* b = ((T438BucketFn)((*(void* const* const*)mgr)[1]))(mgr, 1);
        if (b == 0) return 0;
        *n = *(const int*)(b + 8);
        *f = *(const float*)(b + 0xC);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* T-438 (b) / t438-r1: write the budget pair back - the int to `n` (after minus the re-run's add) and the float to `f` (its exact value
   before the re-run), townreoffer::RerunPopUndo. 1 written. MAIN THREAD */
static int T392ResBudgetSetPod(void* town, int n, float f)
{
    if (town == 0) return 0;
    __try
    {
        char* mgr = *(char* const*)((const char*)town + 0xE0);
        if (mgr == 0) return 0;
        char* b = ((T438BucketFn)((*(void* const* const*)mgr)[1]))(mgr, 1);
        if (b == 0) return 0;
        *(int*)(b + 8) = n;
        *(float*)(b + 0xC) = f;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* T-438: the building's interior after the engine call - 0x561750 loads the layout only while interior+0x10 is 0 (worldgen.cpp
   P072 notes, decomp_561750:14-16), so +0x10 set reads as the layout loaded. -1 fault; 0 no interior (Building+0x1F0 empty);
   1 on but the layout pointer not set; 2 set (townreoffer::FurnitureName). ANY THREAD */
static int T392InteriorPod(void* building)
{
    if (building == 0) return -1;
    __try
    {
        const char* in = *(const char* const*)((const char*)building + 0x1F0);
        if (in == 0) return 0;
        return *(void* const*)(in + 0x10) != 0 ? 2 : 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* T-438: the end of the gate's building-sector context (TownGenResidentsDone). If the gate SET ASIDE this building and the engine
   call ran (ran = 1), one line per building says the furniture loaded while the residents wait. The flag is lowered either way. */
static void T392ResidentsDone(int ran)
{
    const int mine = (g_t392PopTid != 0 && g_t392PopTid == ::GetCurrentThreadId()) ? 1 : 0;
    if (mine != 0 && g_t392PopAside != 0 && ran != 0)
    {
        ::InterlockedIncrement64(&g_t392AsideRuns);
        int c1 = 0; long long add = 0; int addOk = 0;
        if (g_t392PopCnt0Ok != 0 && T392ResCountPod(g_t392PopTown, &c1) != 0) { add = (long long)c1 - (long long)g_t392PopCnt0; addOk = 1; ::InterlockedExchangeAdd64(&g_t392AsidePopAdd, add); }
        const char* furn = townreoffer::FurnitureName(T392InteriorPod(g_t392PopBld));
        const std::string key(g_t392PopKey);
        bool first = false;
        TgLockInit(); ::EnterCriticalSection(&g_tgLock); first = g_t392AsideLogged.insert(key).second; ::LeaveCriticalSection(&g_tgLock);
        if (first)
            DebugLog("[TOWN] deferred kind=residents town=" + std::string(g_t392PopSid) + " sector=" + N((long long)g_t392PopSx) + "," + N((long long)g_t392PopSy)
                     + " building=" + key + " furniture=" + furn + " squadsSetAside=" + N((long long)g_t392PopAsideN)
                     + " popAdd=" + (addOk != 0 ? N(add) : std::string("unread")) + " next=town-checkup");
    }
    g_t392PopTid = 0;
    g_t392PopAside = 0;
    g_t591GateMay = 0;
}
static int T392ResidentsGate(void* factory, void* building)
{
    if (factory != 0) g_t392Factory = factory;
    if (!g_on || building == 0 || RoleIsSingle()) return 1;
    ::InterlockedIncrement64(&g_t392ResSeen);
    float bp[3] = { 0, 0, 0 };
    if (TownPosPod(building, bp) == 0) { ::InterlockedIncrement64(&g_t392ResNoKey); return 1; }   /* no position: as today */
    char sid[128];
    void* const t = TownOfBuilding(building);
    if (t == 0 || TownSidPod(t, sid, 128) == 0) { ::InterlockedIncrement64(&g_t392ResNoTown); return 1; }   /* populateBuilding returns at once with no town (decomp_57ed90:65-68) */
    const Sector s = SectorOf(bp[0], bp[2]);
    int dc = townreoffer::kDefNoNotebook, mayG = 0;
    if (g_linkedCached) { int h = 0, lh = 0; mayG = T392MayAt(s, &h, &lh); dc = townreoffer::DeferCauseAt(1, mayG, h, lh, h == 1 ? HolderLoadedTS(s) : -1); }   /* T-1076: an area still loading - not yet kept, decision 1556 fold 2 (re-check M2) - is set aside as `loading`, not `nobody` */   /* T-1261 re-check fold: another game named but not confirmed is `nobody` yet */
    char key[kT392KeyRoom]; key[0] = 0;
    int keyOk = -1;   /* -1 = not built yet */
    /* T-581: residents this game would make now are set aside when they are an owed row this game does not hold yet (they are made
       under a claim, from the town's check-up), or while the TEST-ONLY lever is on */
    if (dc == townreoffer::kDefNone && mayG == 1 && (g_owedLever != 0 || OwedAnyWork()))
    {
        keyOk = T392Key(building, key);
        int cl = 0;
        const int st = (keyOk != 0) ? OwedStored(owedpop::kKindResidents, key, &cl) : 0;
        dc = owedpop::LoadCause(dc, mayG, (st == 2 || (st == 1 && cl != (int)owedpop::kClaimYou)) ? 1 : 0, (int)g_owedLever);   /* a row given to this game runs (the re-offer's own call) */
        if (dc == townreoffer::kDefOwed) ::InterlockedIncrement64(&g_owedAsideLoad);
        else if (dc == townreoffer::kDefTestLever) ::InterlockedIncrement64(&g_owedLeverAside);
    }
    if (dc == townreoffer::kDefNone)
    {
        if (T392ResCount() != 0) { char k0[kT392KeyRoom]; if (T392Key(building, k0) != 0) T392ResErase(k0); }   /* answered: it leaves the table */
        g_t591GateMay = mayG; g_t392PopBld = building; g_t392PopTown = t; std::strncpy(g_t392PopSid, sid, 127); g_t392PopSid[127] = 0;   /* a squad refused inside for a pending note sets this building aside (T591PendingAside) */
        g_t392PopAside = 0; g_t392PopSx = s.x; g_t392PopSy = s.y; g_t392PopTid = ::GetCurrentThreadId();   /* T-392 fold: the squads made inside are this building's (T-438: not set aside) */
        return 1;
    }
    if (keyOk < 0) keyOk = T392Key(building, key);
    if (keyOk == 0) { ::InterlockedIncrement64(&g_t392ResNoKey); return 1; }   /* no key = no way to find it again: as today */
    char tsN[96];
    if (T1090TemplateNobody(building, tsN, (int)sizeof tsN) != 0)
    {
        /* T-1090: the building's template makes nobody - it is not set aside, so no ADD goes; the run below still refuses any squad */
        ::InterlockedIncrement64(&g_t1090AsideNobody);
        T1090NobodyLine("aside", std::string(key), "[TOWN] set aside kind=residents town=" + std::string(sid) + " not-set-aside why=template-nobody bld=" + std::string(key)
                        + " template=" + std::string(tsN) + " cause=" + townreoffer::DeferCauseName(dc) + " (first per building; templateNobody[aside,..] counts all)");
    }
    else
    {
        T392ResRecord(key, sid, bp[0], bp[2]);
        if (dc == townreoffer::kDefLoading) T1076MarkLoading(std::string("res|") + key);   /* T-1076 */
        T392DeferLog("residents", std::string(sid), s.x, s.y, townreoffer::DeferCauseName(dc), key);
        if (dc == townreoffer::kDefNobody || dc == townreoffer::kDefLoading) T1261NobodyYet(1, std::string(sid), s.x, s.y);   /* T-1261: nobody holds the area yet - set aside */
    }
    /* T-438: populateBuilding still runs (interior/furniture, owner faction - at this load event); its squads are refused as SET
       ASIDE inside the creation detour, judged by THIS building-sector context. The caller lowers the flag (TownGenResidentsDone). */
    g_t392PopAside = 1; g_t392PopAsideN = 0; g_t392PopBld = building; g_t392PopTown = t;
    { int c0 = 0; g_t392PopCnt0Ok = T392ResCountPod(t, &c0); g_t392PopCnt0 = c0; }
    std::strncpy(g_t392PopSid, sid, 127); g_t392PopSid[127] = 0; std::strncpy(g_t392PopKey, key, 127); g_t392PopKey[127] = 0;
    g_t392PopSx = s.x; g_t392PopSy = s.y; g_t392PopTid = ::GetCurrentThreadId();
    return 0;
}
/* A BUILDING'S RESIDENTS REFUSED BECAUSE A NOTE OF THEIR TOWN HOLDS ARE SET ASIDE, NOT LOST. The engine fills a building
   once per never-saved zone, and the notes of the town are placed after its area loads (store.cpp, PlaceUnplacedNotes), so a
   plain refusal here would leave the building empty for the visit. Asked by detour_create's notebook-pending refusal (`holder` = the note that
   holds). Inside a populateBuilding the residents gate let through to be made here, outside a residents re-run
   (townreoffer::PendingSetsAside), the building is recorded by its position key like the gate's own set-aside entries and its
   remaining squads are refused as SET ASIDE (the flag the creation detour reads first). The town's check-up re-offers it only
   once no note of the town holds (townreoffer::Decide) and never fills a building whose home residents live here
   (T392BuildingHasResidents, owedpop::Commit). 1 = set aside (the caller takes the set-aside state step); 0 = a plain refusal.
   The thread the gate's context names. */
static int T591PendingAside(const char* sid, const char* holder)
{
    int sx = -1, sy = -1;
    const int inB = T392PopSector(&sx, &sy);
    const int inRun = townpending::InRun(g_t580RunTid, ::GetCurrentThreadId());
    if (townreoffer::PendingSetsAside(inB, inB != 0 ? (int)g_t392PopAside : 0, inRun, inB != 0 ? (int)g_t591GateMay : 0) == 0) return 0;
    void* const b = g_t392PopBld;
    float bp[3] = { 0, 0, 0 };
    char key[kT392KeyRoom]; key[0] = 0;
    if (b == 0 || TownPosPod(b, bp) == 0 || T392Key(b, key) == 0) { ::InterlockedIncrement64(&g_t591PendAsideNoKey); return 0; }
    /* the entry is the BUILDING's town's (the gate's context, g_t392PopSid), as the gate's own entries are -
       that town's check-up re-offers it and asks that town's notes; `sid` (the creating group's town) only names the refusal */
    const std::string bsid(g_t392PopSid[0] != 0 ? g_t392PopSid : sid);
    T392ResRecord(key, bsid.c_str(), bp[0], bp[2]);
    { TgLockInit(); ::EnterCriticalSection(&g_tgLock); const std::map<std::string, T392ResPend>::iterator e = g_t392Res.find(std::string(key)); if (e != g_t392Res.end()) e->second.pendAside = 1; ::LeaveCriticalSection(&g_tgLock); }   /* counted on the report while it waits */
    ::InterlockedIncrement64(&g_t591PendAside);
    T392DeferLog("residents", bsid, sx, sy, townreoffer::DeferCauseName(townreoffer::kDefPending), key);
    { int c0 = 0; g_t392PopCnt0Ok = T392ResCountPod(g_t392PopTown, &c0); g_t392PopCnt0 = c0; }   /* the town's resident budget is added at the end of the engine call: the building's line reads its add against this */
    std::strncpy(g_t392PopKey, key, 127); g_t392PopKey[127] = 0;
    g_t392PopAsideN = 1;   /* this squad (booked as a notebook-pending refusal); the rest are booked as set aside */
    g_t392PopAside = 1;
    if (::InterlockedIncrement(&g_t591Lines) <= 20)
        DebugLog("[TOWN] set aside kind=residents town=" + bsid + (bsid != sid ? " squadTown=" + std::string(sid) : std::string()) + " sector=" + N((long long)sx) + "," + N((long long)sy) + " building=" + std::string(key)
                 + " cause=notebook-pending holder=" + std::string(holder != 0 ? holder : "?") + " next=town-checkup once no note of the town holds (first 20 lines; pending[...residentsSetAside] counts all)");
    return 1;
}
// the same decision for the bar flies, on the town itself (this)
/* T-1610 b: [RECRUIT] bar roll - how one end of detour_barFlies left a town's bar list: rolled here (the rolls made), set aside (why), or
   drained (the list is gone here: another game rolls it). The town by name and id, its area, the area's held / mine reading (-3 = not
   read) and the entries a drain dropped. Queued for the main thread in their own queue (g_brLines, written by RecruitDrainLines: this
   runs on the engine's load thread); held per town and area (QuietLogPass, about 5 a minute). */
static swlogbudget::Gate s_rlBarRoll;   /* [RECRUIT] bar roll */
static void BarRollLine(void* town, const std::string& end, int held, int mine, int dropped)
{
    char sid[128]; if (TownSidPod(town, sid, 128) == 0) { sid[0] = '?'; sid[1] = 0; }
    float tp[3] = { 0, 0, 0 };
    int sx = -1, sy = -1;
    if (TownPosPod(town, tp) != 0) { const Sector s = SectorOf(tp[0], tp[2]); sx = s.x; sy = s.y; }
    char kt[180];
    _snprintf_s(kt, sizeof(kt), _TRUNCATE, "%.127s area %d,%d", sid, sx, sy);
    if (!QuietLogPass(&s_rlBarRoll, "[RECRUIT] bar roll", causelines::TownAreaKey(swlogbudget::KeyOf(sid), sx, sy), kt)) return;
    char nm[128]; if (RcTownNamePod(town, nm, 128) == 0) { nm[0] = '?'; nm[1] = 0; }
    char b[640];
    _snprintf_s(b, sizeof(b), _TRUNCATE, "[RECRUIT] bar roll town='%.100s' (%.100s) area=%d,%d -> %.200s; held=%d mine=%d dropped=%d", nm, sid, sx, sy, end.c_str(), held, mine, dropped);
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (g_brLines.size() < kBrLineCap) g_brLines.push_back(std::string(b)); else ++g_brLinesDropped;   /* their own queue: the [RECRUIT] bar lines keep theirs */
    ::LeaveCriticalSection(&g_tgLock);
}
void detour_barFlies(void* town)
{
    ::InterlockedIncrement64(&g_barFliesSeen);
    const bool offThread = ::GetCurrentThreadId() != g_mainThread;
    if (offThread) ::InterlockedIncrement64(&g_barFliesOff);
    if (!g_on) { ::InterlockedIncrement64(&g_barFliesLeverOff); orig_barFlies(town); return; }
    if (town == 0) { ::InterlockedIncrement64(&g_barFliesNoTown); orig_barFlies(town); return; }
    { int n0 = 0, mk0 = 0; if (RfCountMarkPod(town, &n0, &mk0) != 0 && n0 > 0) RfRememberLen(town, n0); }   /* review-refill1 item 1: a list already armed when the roll is asked for - its length, before any roll zeroes the count */
    /* E38 (e): the bar-residents half of the same defect - a lone game DEFERRED its bar crowd on a leftover
       index. Same RoleIsSingle() precondition, same reason. */
    if (!RoleIsSingle())
    {
        char sidQ[128];
        char holderQ[192];
        if (TownSidPod(town, sidQ, 128) != 0 && TownPendingAsk(town, 0, sidQ, holderQ, 192) == townpending::kTownHeld)
        {
            ::InterlockedIncrement64(&g_barFliesDeferredPending);   /* review-p4x: DEFER, do not destroy - the drain (Town+0x320) is IRREVERSIBLE within a loaded world (decomp_935f90: the list is filled once per Town object), so a pending-notebook refusal only holds the fill off until the notebook people are placed; the held-by-other branch below still drains */
            const std::string keyQ = std::string(sidQ) + " (bar residents, notebook people pending)";
            bool firstQ = false; long long nQ = 0;
            const bool dueQ = PendingRefusalBook(keyQ, &firstQ, &nQ);
            if (firstQ) SW_DEVLOG(std::string("[VERDICT] {\"ev\":\"towngen\",\"town\":\"") + JsonEsc(sidQ) + " (bar residents)\",\"type\":0,\"refused\":1,\"family\":\"bar-residents\",\"cause\":\"notebook-pending-deferred\",\"holder\":\"" + JsonEsc(holderQ) + "\"}");
            if (dueQ) DebugLog(std::string("[TG] town '") + sidQ + "' bar residents deferred as notebook-pending: deferral " + N(nQ) + " for this town, held by note " + holderQ + " (logged at the first deferral, then at most once per 5 minutes)");
            BarPendAdd(town);   /* refill1 fold 2: every deferral path records the town (the refill's owed test, BarPendOwes); cleared when answered (BarPendClear) */
            BarRollLine(town, "set aside (notebook-pending)", -3, -3, 0);   /* T-1610 b */
            return;
        }
    }
    const long linkedNow = g_linkedCached;   /* read once: the decision and its booking use the same value (review-p4m) */
    bool refuse = false;
    /* P8a (build/read-host-audit.md C2) - A REFUSAL THAT IS NOT AN ANSWER MUST NOT CONSUME THE LIST.  Town+0x320
       is filled once per Town object and the drain at the bottom of this function is irreversible for the life of
       the world, so the two states that mean "I cannot answer yet" - pre-link and no-map - now DEFER: they leave
       the list alone and the engine's next call can succeed, exactly as the notebook-pending refusal above already
       did.  A refusal that IS an answer about the area (another player holds it, nobody holds it, the engine is
       freeing the world) still drains, which is the engine's own end state. */
    bool deferB = false;
    const char* cause = "not-holder";   /* DECISION 48 (P8a): one rule, one cause; `holder` below says which non-holder state it was */
    const char* holderB = "other";
    /* P6q (review-p6j MEDIUM-4) - THE DECLARATION IS OUTSIDE THE PROBE MARKERS. These six are the decision's own
       inputs, not probe state: AreaViewTS fills them below, MayMakeFromView is called with two of them (T-1261), and the
       `not-mine` cause test reads one. references/probe-management.md tells a reader to delete from
       `// PROBE-START: <ID>` through `// PROBE-END: <ID>` inclusive, with "no judgment needed and no chance of
       taking adjacent real code with it" - and following that here would have deleted six declarations three later
       statements use, breaking the build. They are hoisted out of the linked arm for the probe's sake, which is why
       the explanation stays inside the markers below; the hoist itself is now ordinary code. */
    int bHeld = -3, bMine = -3, bLoadedHere = -3, bRing1 = -3, bPeerRing1 = -3, bPeerLow = -3;
    // PROBE-START: P027
    /* P027: the view is declared just above, OUTSIDE these markers, so the probe at the refusal can print the
       inputs the decision was actually taken from. -3 means "never read" - the pre-link arm takes no view of the
       area at all, and that is a different fact from an area that answered 0. If P027 is removed, the -3
       initialisation is harmless: the pre-link arm never calls the gate, so nothing decides on it. */
    // PROBE-END: P027
    /* DECISION 48 (P8a): pre-link NOBODY invents, on either game; a lone game (role=single) is exempt because it has
       no notebook and never will.  The same arm as in detour_create - and here the refusal DEFERS. */
    const char* t392Cause = 0; int t392Sx = -1, t392Sy = -1;   /* T-392: set when the linked arm below sets the list aside */
    if (!linkedNow) { refuse = !RoleIsSingle(); deferB = refuse; cause = "no-notebook"; holderB = "-"; }   /* F665: the NOTEBOOK link, and the cause says which link it is */
    else
    {
        float tp[3] = { 0, 0, 0 };
        if (!TownPosPod(town, tp)) { BarPendClear(town); ::InterlockedIncrement64(&g_barFliesReadFault); orig_barFlies(town); return; }   // review-p4f Q2: a read fault allows, counted (never drains)
        const Sector bs = SectorOf(tp[0], tp[2]);
        bHeld = 0; bMine = 0; bLoadedHere = 0; bRing1 = 0; bPeerRing1 = 0; bPeerLow = -2;
        AreaViewTS(bs, &bHeld, &bMine, 0, &bLoadedHere, &bRing1, &bPeerRing1, &bPeerLow);   /* review-p5g Q5: one locked read for the decision AND the cause (ring 1 and the slot only for P027's line since T-1261) */
        const int may = MayMakeFromView(bHeld, bMine);
        /* T-1261 (owner decision 1531): bar residents are people too - made only where the world server names this game the holder.
           While nobody holds the area the list is SET ASIDE below (`nobody` / `loading`), never drained, and the town's check-up
           re-offers it once the area is named - so the ~10-12 s window H047 names costs a wait, not the crowd. */
        /* P6j (verify-p6c MEDIUM-2): kInventTeardown refuses on BOTH sides (it is not an answer about the area, so the
           client/host split does not apply to it) and it is separated from the no-map arm, which is negative as well.
           The outcome is exactly what P6c already produced here - refuse, and drain as the engine would have - so
           nothing about this gate's behaviour changes; only the label on it, and this is the gate whose refusals
           destroy content, so the label is the whole difference between a legible log and a misleading one. */
        /* T-581: a roll this game would make now waits when it is an owed row this game does not hold (made under a claim, from the
           town's check-up), or while the TEST-ONLY lever is on - set aside, never drained */
        int owedB = townreoffer::kDefNone;
        if (may == 1 && (g_owedLever != 0 || OwedAnyWork()))
        {
            char sidO[128]; int clO = 0;
            const int stO = (TownSidPod(town, sidO, 128) != 0) ? OwedStored(owedpop::kKindBar, sidO, &clO) : 0;
            owedB = owedpop::LoadCause(townreoffer::kDefNone, may, (stO == 2 || (stO == 1 && clO != (int)owedpop::kClaimYou)) ? 1 : 0, (int)g_owedLever);
        }
        refuse = (may == 0) || (may == kInventTeardown) || (may == -1) || (owedB != townreoffer::kDefNone);   /* DECISION 48 (P8a): no fresh map refuses on BOTH games - one answer about the area, not one per session role */
        if (may == 1 && owedB == townreoffer::kDefNone) ::InterlockedIncrement64(&g_holderGenerated);
        if (may == 0) { ::InterlockedIncrement64(&g_refusedNotHolder); holderB = (bHeld == 1) ? "other" : "nobody"; }   /* decision 37: nobody holding it is a refusal too - it is not this game's to fill */
        /* T-392 (owner 337 a): the F666 bounded no-map wait is GONE from this gate - "cannot answer yet" always sets the list
           aside. (owner 335 a) So does "nobody holds the area": it is refused (not this game's to fill now) but NOT drained,
           because the drain below is irreversible. Only another game holding the area, or teardown, still drains. The second
           chance is the town's own check-up (T392Reoffer), not a clock. */
        const int dcB = townreoffer::DeferCauseAt(1, may, bHeld, bLoadedHere, bHeld == 1 ? HolderLoadedTS(bs) : -1);   /* T-1076: an area still loading - not yet kept, decision 1556 fold 2 (re-check M2) - is set aside as `loading`, not `nobody` */   /* T-1261 re-check fold: another game named but not confirmed is `nobody` yet - set aside, never drained */
        if (dcB == townreoffer::kDefNoMap) { cause = "no-map"; holderB = "-"; deferB = true; ::InterlockedIncrement64(&g_refusedNoMap); }   /* DEFERRED, not drained: this is not an answer about the area */
        if (dcB == townreoffer::kDefNobody) deferB = true;
        if (dcB == townreoffer::kDefLoading) { deferB = true; T1076MarkLoadingBar(town); }   /* set aside, never drained; kept by its Town*, as g_barPend keeps it */
        if (dcB == townreoffer::kDefNobody || dcB == townreoffer::kDefLoading) { char sidN[128]; T1261NobodyYet(2, TownSidPod(town, sidN, 128) != 0 ? std::string(sidN) : std::string(), bs.x, bs.y); }   /* T-1261: nobody holds the area yet - set aside */
        if (dcB != townreoffer::kDefNone) { t392Cause = townreoffer::DeferCauseName(dcB); t392Sx = bs.x; t392Sy = bs.y; }
        if (owedB != townreoffer::kDefNone)   /* T-581 */
        {
            cause = townreoffer::DeferCauseName(owedB); holderB = "-"; deferB = true; t392Cause = cause; t392Sx = bs.x; t392Sy = bs.y;
            ::InterlockedIncrement64(owedB == townreoffer::kDefOwed ? &g_owedAsideLoad : &g_owedLeverAside);
        }
        if (may == kInventTeardown) { cause = "teardown"; holderB = "-"; ::InterlockedIncrement64(&g_barFliesTeardown); }
    }
    if (!refuse)
    {
        BarPendClear(town); ::InterlockedIncrement64(&g_barFliesAllowed);
        const int rolls = BarFliesWithRecruitMult(town);
        OwedBarMade(town);
        BarRollLine(town, rolls > 0 ? "rolled here x" + N((long long)rolls) : std::string("rolled here x0 (the list was already spent)"), bHeld, bMine, 0);   /* T-1610 b */
        return;
    }   /* an owed roll made here settles at this game's next finished save (OwedBarMade) */   /* recruit3: the engine's roll, plus the hire lists again x (recruitmult - 1) */   /* F666: answered, so it leaves the re-offer list */
    ::InterlockedIncrement64(linkedNow ? &g_barFliesRefused : &g_barFliesRefusedUnlinked);
    // PROBE-START: P027
    /* P027 (verify-p6c HIGH-2): THE PATH THAT DESTROYS CONTENT HAD NO PROBE ON IT. P025 prints the inputs of a
       town-squad refusal, which is recoverable - the engine retries the creation. This gate is the irreversible one:
       Town+0x320 is filled once per Town object, and the drain three lines below zeroes it for the life of the
       world. Same fields as P025 plus the cause and the tie-break slot, so a teardown refusal, an own-row echo
       (mySlot=-1 with peerRing1=1) and a genuine yield to the other player are told apart from one line.
       Capped at 8 per TOWN per session, claimed under g_tgLock like the per-town counters beside it, because this
       runs on worker threads and DebugLog is not thread-safe. */
    {
        char sidP7[128];
        const std::string keyP7 = TownSidPod(town, sidP7, 128) != 0 ? std::string(sidP7) : std::string("?");
        long long nP7 = 0;
        TgLockInit(); ::EnterCriticalSection(&g_tgLock); nP7 = ++g_p027ByTown[keyP7]; ::LeaveCriticalSection(&g_tgLock);
        if (nP7 <= 8)
        {
#ifdef SW_DEV_BUILD   /* T-879 G: P027 is a DEV probe - the line's text and its building are the test build's only; the per-town count stays in both */
            char bP7[384];
            _snprintf(bP7, 383, "[PROBE] BARFLIES barflies refused: town='%s' cause=%s holder=%s deferred=%d held=%d mine=%d loadedHere=%d ring1=%d peerRing1=%d peerLowSlot=%d mySlot=%d linked=%d n=%lld",
                      keyP7.c_str(), cause, holderB, deferB ? 1 : 0, bHeld, bMine, bLoadedHere, bRing1, bPeerRing1, bPeerLow, StoreMySlot(), (int)linkedNow, nP7);
            bP7[383] = 0; SW_DEVLOG(bP7);   /* T-879 F: P027 is a DEV probe - test build only */
#endif   /* SW_DEV_BUILD - T-879 G */
        }
    }
    // PROBE-END: P027
    {
        char sid3[128]; const std::string key3 = (TownSidPod(town, sid3, 128) != 0 ? std::string(sid3) : std::string("?")) + " (bar residents)";   /* review-p4i: per-town, the irreversible one */
        bool first3 = false; TgLockInit(); ::EnterCriticalSection(&g_tgLock); first3 = g_refusedTowns.insert(key3).second; ++g_refusedByTown[key3]; ::LeaveCriticalSection(&g_tgLock);
        if (first3) SW_DEVLOG(std::string("[VERDICT] {\"ev\":\"towngen\",\"town\":\"") + key3 + "\",\"type\":0,\"refused\":1,\"family\":\"bar-residents\",\"cause\":\"" + std::string(cause) + "\",\"holder\":\"" + std::string(holderB) + "\",\"deferred\":" + N(deferB ? 1 : 0) + "}");
    }
    /* P8a (C2): DEFERRED means the list SURVIVES.  The engine calls spawnTheBarFlies again, and once this game can
       answer about the area the residents are made or refused for a reason.  Nothing else about this path changes. */
    /* F666: A DEFERRAL NOW HAS A RECURRENCE.  The list survives on the Town object, and this game
       re-offers it on its own tick instead of waiting for a zone activation that may never come
       while the player is standing in the town. */
    if (deferB && t392Cause != 0) { char sidT[128]; T392DeferLog("bar", TownSidPod(town, sidT, 128) != 0 ? std::string(sidT) : std::string("?"), t392Sx, t392Sy, t392Cause, 0); }   /* T-392: first per town */
    if (deferB) { BarPendAdd(town); ::InterlockedIncrement64(&g_barFliesDeferred); BarRollLine(town, std::string("set aside (") + (t392Cause != 0 ? t392Cause : cause) + ")", bHeld, bMine, 0); return; }   /* T-1610 b: the line */
    int dropped = 0;
    const int dr = DrainBarFlyListPod(town, &dropped);
    if (dr == 0) ::InterlockedIncrement64(&g_barFliesDrainFault); else { if (dr == 2) ::InterlockedIncrement64(&g_barFliesDrainOdd); ::InterlockedExchangeAdd64(&g_barFliesDropped, dropped); }   // consumed as the engine would have; the entries are gone (review-p4f MEDIUM-1)
    BarRollLine(town, std::strcmp(holderB, "other") == 0 ? std::string("drained: another game rolls it") : std::string("drained (") + cause + (dr == 0 ? ", the drain faulted)" : ")"), bHeld, bMine, dropped);   /* T-1610 b */
}

/* P8e-b (review-p8e C-2): BarReofferPass IS DELETED.  It was the tree's one call into the engine on
   a path the engine did not start, and it made it through a Town* cached for up to 32 s, from the
   main thread, with no SEH and no test that the town's zone was the one being activated - while the
   engine's own single caller resolves the Town through a handle on the loadPhase2 thread and calls
   only for the zone it is activating.  Town lifetime is not established (review-p4x), and that is
   exactly the fact SEH cannot stand in for.  The re-offer goes back to the engine's own zone
   re-activation; barDeferred[...] in the [TG] line is what says how often that costs anything. */

/* ------------------------------------------------------------------------------------------------------------------
   refill1 (docs/design-refill1.md s2-s4, user-approved 2026-09-26): BARS REFILL EVERY 5 IN-GAME DAYS.
   Kenshi rolls a town's bar once, the first time its zone is created. This post-hook on the engine's own per-town
   check-up, Town::periodicTick 0x92BE50 (main thread, one town per pass, every loaded town - recruit-refill-live.md
   L2), tops a bar back up to its usual size once 5 in-game days have passed since it was last filled:
   - ONLY on the game the relay names as the holder of the town's area (MineHeldTS == 1). The bar roll's own gate
     (MayMakeFromView since T-1261) also waits for a named holder; a timed top-up asks MineHeldTS the same way,
     so two games can never both top one bar up.
   - THE USUAL SIZE (free recruits, hire squads) is counted at the first check-up after the town's first roll under
     the mod (from=firstRoll) or, for a town first seen already rolled, from its live count (from=live, usualFromLive),
     and lives in the notebook's town_bars.txt keyed by the town's stringID (TOWN_BAR 47, store protocol 50,
     src/common/barwire.h) because the holder changes between players. The size reported is max(that count, the list's
     EXPECTED roll - coopbar::BarExpectedSquads x the multiplier x people per squad), because one chance roll can come
     out small, and the notebook keeps the LARGEST size ever reported (review-refill1 item 3).
     refill2 (T374: The Hub usual=1 from=live, expectedSquads=-): a size from a LIVE count first makes the list known the
     way the top-up does (RfLiveListPod: mark 0 -> the engine's own fill on the main thread, its count put back to 0;
     mark 1 with a count and no deferral -> that count; else the remembered length); a list not known yet records
     nothing and waits for a later check-up (usualWaitList - coopbar::BarUsualFromLive).
   - DUE: 5 in-game days (LocalWorldHours, the engine clock every game keeps in step with the notebook's CLOCK) since
     the shared last-filled time; `refill now <town>` skips the wait only. A last-filled time that lies ahead of the world's clock is due
     at once (coopbar::RefillDue).
   - NEARBY RULE (design s3): no top-up while any player character - this game's own or a copy of another player's
     (IsPlayerFaction / IsPeerFaction) - is within 250 units of the bar building, found with the engine's own pick
     0x38AEC0 exactly as spawnTheBarFlies calls it (9fbe50:200). No bar found = skipped, counted noBar. A wait is not
     stamped.
   - THE TOP-UP: one SEH-guarded POD step re-arms the town's bar list and NEVER writes its fill mark +0x110 (review-refill1
     item 1, RfTopUpPod): a Town whose list is not filled this session (a zone loaded from its save - T371) is filled once
     by the engine's own 0x935F90 on the main thread and that list is used; otherwise the roll left the entries in
     place at count 0 (recruit-refill-read R2) and the length remembered for the town re-arms them. It sets each asked
     hire entry's chance to 100 (item 2: the roll adds exactly what is asked), each HIRE entry's count from the
     missing people (coopbar::RefillEntryCounts: ceil(missing / (usual people / usual squads)) squads spread over the hire
     entries, each at most its own count x the recruit multiplier), every other entry to 0 (uniques and non-hire squads
     are never rolled), calls the ENGINE'S spawnTheBarFlies once through its trampoline (orig_barFlies - NOT
     detour_barFlies, whose BarFliesWithRecruitMult would multiply a second time), and the caller restores every count
     and chance and the list count 0 even after a fault. Never a kept Town pointer: the town is the one the engine just handed over.
   - A list count +0x320 != 0 with the fill mark 0 is never touched (owed). With the mark 1 it is owed (untouched, only its
     length remembered - owedDeferred) when the mod deferred that town's roll (g_barPend: every deferral path records it);
     otherwise it is used as it stands (armedNoPend - not expected: a roll leaves the count 0).
   - A 30 s settle after this game starts holding a town comes before any live count (a zone loaded from its save has
     no characters in memory at first - T371), and a walk that did not top up waits 30 s before the next.
     The settle starts over only when a check-up finds this game NOT holding the town (or no fresh map) - never because
     two check-ups were far apart (review-refill1 item 4).
   ------------------------------------------------------------------------------------------------------------------ */
unsigned long long kTownPeriodicUpdateRva = 0; static coop::AddrReg kTownPeriodicUpdateRva_reg("TownPeriodicUpdate", &kTownPeriodicUpdateRva);   /* the address table fills this. Steam_1.0.65 0x92BE50 */   // void Town::periodicTick()
unsigned long long kBarBuildingPickRva = 0; static coop::AddrReg kBarBuildingPickRva_reg("BarBuildingPick", &kBarBuildingPickRva);   /* Steam_1.0.65 0x38AEC0 - spawnTheBarFlies' own bar-building pick (9fbe50:200; a random building of the town's registry entry, 0 = none) */
unsigned long long kBuildingRegistryGlobalRva = 0; static coop::AddrReg kBuildingRegistryGlobalRva_reg("BuildingRegistryGlobal", &kBuildingRegistryGlobalRva);   /* Steam_1.0.65 0x2133568 - the pick's first argument, a global pointer */
unsigned long long kNullHandStaticRva = 0; static coop::AddrReg kNullHandStaticRva_reg("NullHandStatic", &kNullHandStaticRva);   /* Steam_1.0.65 0x1E395F8 - the pick's third argument, a static null hand (its address is passed) */
typedef void (*TownPeriodicFn)(void* town);
TownPeriodicFn orig_townPeriodic = 0;
typedef void* (*BarPickFn)(void* registry, void* town, void* filterHand, void* p4);
bool g_rfHooked = false;
long long g_rfChecks = 0, g_rfDue = 0, g_rfWaitedNearby = 0, g_rfNoBar = 0, g_rfToppedUp = 0, g_rfAddedPeople = 0, g_rfFaults = 0,
          g_rfUsualRecorded = 0, g_rfUsualFromLive = 0, g_rfRecordSendFailed = 0, g_rfOffThread = 0, g_rfNoClock = 0, g_rfOwed = 0,
          g_rfSettling = 0, g_rfFull = 0, g_rfLiveEmpty = 0, g_rfNoList = 0, g_rfSquadsAsked = 0, g_rfLines = 0, g_rfLinesDropped = 0,
          g_rfRowsIn = 0, g_rfRowsBad = 0, g_rfResent = 0, g_rfNoListLen = 0, g_rfArmedNoPend = 0, g_rfOwedDeferred = 0, g_rfUsualWaitList = 0;
const DWORD kRfSettleMs = 30000, kRfRewalkMs = 30000, kRfNearbyMs = 10000, kRfFaultMs = 300000;
const int kRfSquadCap = 64, kRfBarCap = 4;
struct RfSeen { DWORD first; DWORD last; DWORD nextWalk; int holding; };   /* holding 1: every check-up since `first` found this game holding the town (review-refill1 item 4) */
std::map<std::string, RfSeen> g_rfSeen;                  /* MAIN THREAD: per town stringID, how long this game has held it without a gap */
coopbar::BarTable g_rfTable;                            /* MAIN THREAD: the notebook's town_bars rows (and this game's own writes) */
std::map<std::string, coopbar::BarRow> g_rfUnsent;      /* MAIN THREAD: rows written here that could not go to the notebook yet */
std::map<std::string, unsigned> g_rfServerGen;          /* MAIN THREAD: T-1590 piece 2 (c) - per town, the generation of the last row the world server sent */
std::map<std::string, coopbar::BarInflight> g_rfInflight;   /* MAIN THREAD: review check (i) - per town, this game's writes sent and not yet answered */
std::set<std::string> g_rfForced;                       /* MAIN THREAD: `refill now` targets, lower case, stringID or name */
struct RfForcedNote { DWORD lastLine; int logged; int matched; DWORD whyAt; std::string why; std::string nm; RfForcedNote() : lastLine(0), logged(0), matched(0), whyAt(0) {} };
std::map<std::string, double> g_rfPlant;                 /* MAIN THREAD: `refill ahead` targets (TEST), lower case, stringID or name -> hours ahead */
std::map<std::string, double> g_rfAheadSaid;             /* MAIN THREAD: per town, the last fill ahead of the clock its line was written for */
long long g_rfAhead = 0;                                 /* last fills ahead of the world's clock taken as due */
std::map<std::string, RfForcedNote> g_rfForcedWhy;       /* MAIN THREAD: refill3 (T382) - per forced town (stringID): why its last check-up did not act */

static void RfLine(const std::string& s) { int sw_qd = kLogGateDrop;   /* T-1546 d */
if ((sw_qd = QuietLogDecide(&s_rlRfLines, "[TOWN] rf line", LogKindKey(s), 0)) == kLogGateDrop) { ++g_rfLinesDropped; return; } ++g_rfLines; RateLogOut(sw_qd, s); }
static std::string RfStr(const char* s) { std::string o(s); for (size_t i = 0; i < o.size(); ++i) if (o[i] == '\'') o[i] = '`'; return o; }
static std::string RfLower(const std::string& s) { std::string o(s); for (size_t i = 0; i < o.size(); ++i) if (o[i] >= 'A' && o[i] <= 'Z') o[i] = (char)(o[i] - 'A' + 'a'); return o; }
static int RfGdNamePod(void* gd, char* out, int cap)
{
    __try { return RcNamePod((const char*)gd, out, cap); }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return 0; }
}
/* (RfListCountPod: replaced by RfCountMarkPod above - the count alone no longer answers "owed", review-refill1 item 1) */
/* 1 = read; *isPlayer 1 = this game's own player faction or any player's stand-in (the copies of other players' characters);
   *isRemote (when asked) 1 = a player character that is not this game's own (a stand-in), 0 = this game's own or not a player's */
static int RfCharPod(void* c, int* isPlayer, float* x, float* z, int* isRemote = 0)
{
    __try
    {
        ::Character* ch = (::Character*)c;
        ::Faction* f = ch->getOwnerFactionDirect();
        *isPlayer = (f != 0 && (IsPlayerFaction(f) || IsPeerFaction(f))) ? 1 : 0;
        if (isRemote != 0) *isRemote = (*isPlayer != 0 && !IsPlayerFaction(f)) ? 1 : 0;
        if (*isPlayer != 0) { const Ogre::Vector3 p = ch->worldPosition(); *x = p.x; *z = p.z; }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* review-refill1 item 5: 1 = the character's faction is neither this game's player faction nor any stand-in (IsStandInFaction:
   coop-p<n>, or an old save's coop-peer); 0 = it is one; -1 = fault */
static int RfFreeFactionPod(void* c)
{
    __try { ::Faction* f = ((::Character*)c)->getOwnerFactionDirect(); return (f != 0 && (IsPlayerFaction(f) || IsStandInFaction(f))) ? 0 : 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* the engine's own bar pick, called the way spawnTheBarFlies calls it. 1 = a bar and its position, 2 = none, 3 = no position, 0 = fault */
static int RfBarPickPod(void* town, float* x, float* z, void** who)
{
    __try
    {
        const uintptr_t base = (uintptr_t)::GetModuleHandleA(0);
        void* registry = *(void* const*)(base + (uintptr_t)kBuildingRegistryGlobalRva);
        *who = 0;
        if (registry == 0) return 2;
        void* b = ((BarPickFn)(base + (uintptr_t)kBarBuildingPickRva))(registry, town, (void*)(base + (uintptr_t)kNullHandStaticRva), 0);
        *who = b;
        if (b == 0) return 2;
        void** vt = *(void***)b; float v[3] = { 0, 0, 0 };
        ((GetPositionFn)vt[8])(b, v);
        if (v[0] == 0.0f && v[2] == 0.0f) return 3;
        *x = v[0]; *z = v[2];
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the town's bar buildings: the pick is random among them, so it is asked kRfBarCap times and the distinct ones kept.
   Returns how many, 0 = none, -1 = a fault or no pick function. */
static int RfBars(void* town, float* bx, float* bz)
{
    if (kBarBuildingPickRva == 0 || kBuildingRegistryGlobalRva == 0 || kNullHandStaticRva == 0) return -1;
    void* seen[kRfBarCap]; int nb = 0;
    for (int k = 0; k < kRfBarCap; ++k)
    {
        float x = 0, z = 0; void* who = 0;
        const int r = RfBarPickPod(town, &x, &z, &who);
        if (r == 0) return -1;
        if (r != 1) { if (k == 0) return 0; continue; }
        int d = 0; for (d = 0; d < nb; ++d) if (seen[d] == who) break;
        if (d == nb) { seen[nb] = who; bx[nb] = x; bz[nb] = z; ++nb; }
    }
    return nb;
}
struct RfCount { int people; int squads; int overflow; int nearPlayer; void* nearWho; float nearX; float nearZ; void* sq[kRfSquadCap]; };   /* refill3: nearWho/X/Z - the player character the nearby rule saw */
/* refill3: a character's own record name (the name the census prints), for the nearby line. 1 = read */
static int RfCharNamePod(void* c, char* out, int cap)
{
    __try { return RcNamePod((const char*)((::Character*)c)->getRecordDirect(), out, cap); }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return 0; }
}
/* ONE walk of the engine's character update list (P086's walk, confirmed T371): the free recruits of this town - home town
   == town, a squad template that passes coopr::IsHireListName (a hired person leaves the template squad) and a faction
   that is no player's and no stand-in (review-refill1 item 5) - and their
   distinct squads; and, with bars given, whether any player character is within the nearby distance of one.
   Returns the characters walked, -1 = no world / an implausible list. MAIN THREAD. */
static long long RfWalk(void* town, const float* bx, const float* bz, int nb, RfCount* R)
{
    std::memset(R, 0, sizeof(*R));
    if (coop::GameWorldPtr() == 0) return -1;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return -1;
    long long walked = 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        void* c = (void*)*it;
        if (c == 0) continue;
        ++walked;
        if (nb > 0 && R->nearPlayer == 0)
        {
            int pl = 0; float x = 0, z = 0;
            if (RfCharPod(c, &pl, &x, &z) != 0 && pl != 0 && coopbar::RefillNearAny(bx, bz, nb, x, z, coopbar::kRefillNearUnits) != 0) { R->nearPlayer = 1; R->nearWho = c; R->nearX = x; R->nearZ = z; }
        }
        void* platoon = 0; void* gd = 0; int st = -1; void* home = 0;
        if (TownCharContextPod(c, &platoon, &gd, &st, &home) == 0 || home != town || gd == 0) continue;
        char nm[96];
        if (RfGdNamePod(gd, nm, 96) == 0 || !coopr::IsHireListName(nm)) continue;
        if (RfFreeFactionPod(c) != 1) continue;   /* review-refill1 item 5: a player's or a stand-in's squad is nobody's free recruit */
        ++R->people;
        int s = 0; for (s = 0; s < R->squads; ++s) if (R->sq[s] == platoon) break;
        if (s == R->squads) { if (R->squads < kRfSquadCap) R->sq[R->squads++] = platoon; else ++R->overflow; }
    }
    return walked;
}
struct RfList { int n; int armed; int wrote; int src; int asked; int orig[kRcMaxEntries]; int want[kRcMaxEntries]; int chance[kRcMaxEntries]; unsigned char hire[kRcMaxEntries]; };
/* THE ONE GUARDED STEP: arm the town's bar list with the missing hire squads and roll it once. It never writes the fill
   mark +0x110 itself:
   - mark 0 (the list not filled this session - a zone loaded from its save: T371 listInit=0 at populate post-orig):
     a count already set = 2 (owed: no init behind it, untouched); otherwise the engine's own initialiseResidentData
     0x935F90 once, on the MAIN thread (the caller's guard). It fills the list and sets the mark itself; the list it just
     filled is used directly (no roll is owed - the refill did the init), and its count is the refill's (wrote = 1).
   - mark 1, count +0x320 != 0: 2 = OWED, untouched, when the mod deferred this town's roll (owedIfArmed = BarPendOwes).
     Otherwise the list is used as it stands (src 2 - the caller counts armedNoPend: a roll leaves the count 0, so a run
     shows whether this ever happens).
   - mark 1, count 0: the roll zeroed only the count; the entries stay at +0x328 (decomp 9fbe50), so the length remembered
     for the town (knownLen) re-arms them. None remembered = 6 (noListLen): the town is skipped.
   The length is bounded by kRcMaxEntries and by the list's capacity +0x324 (94f9c0:15-20 on Town+0x318: count +8 = +0x320,
   capacity +0xC = +0x324, entries 0x98 apart at +0x10 = +0x328).
   Each asked hire entry's chance +0x8C is set to 100 (review-refill1 item 2): every d100 passes (R4), so the roll adds
   exactly the squads asked. `armed` is set just before the first entry write and `wrote` when the count is the refill's
   (its own init's, or the arming write); the caller puts back exactly those (RfRestorePod), fault or not, and nothing else.
   1 = rolled, 0 = fault, 2 = owed, 3 = the length is past the table or the capacity, 4 = the town has no bar list,
   5 = nothing to ask, 6 = no remembered length.
   *lenSeen = a length this step read from the engine (0 = none) - the caller remembers it. */
static int RfTopUpPod(void* town, TownInitResidentsFn init, SpawnTheBarFliesFn roll, int wanted, int mult, int knownLen, int owedIfArmed, RfList* L, int* lenSeen)
{
    L->n = 0; L->armed = 0; L->wrote = 0; L->src = 0; L->asked = 0; *lenSeen = 0;
    __try
    {
        char* t = (char*)town;
        int n = *(const int*)(t + 0x320);
        if (*(const unsigned char*)(t + 0x110) == 0)
        {
            if (n != 0) return 2;
            init(town);   /* main thread = the engine's own load-step thread (T371 P086 offThread=0 over 18 populate calls) */
            n = *(const int*)(t + 0x320);
            if (n <= 0) return 4;
            L->wrote = 1; L->src = 1;
            *lenSeen = n;
        }
        else if (n != 0)
        {
            if (owedIfArmed != 0) { if (n > 0) *lenSeen = n; return 2; }
            L->src = 2;
            if (n > 0) *lenSeen = n;
        }
        else if (knownLen > 0) n = knownLen;
        else return 6;
        const int cap = *(const int*)(t + 0x324);
        if (n <= 0 || n > kRcMaxEntries || n > cap) return 3;
        char* arr = *(char**)(t + 0x328);
        if (arr == 0) return 4;
        L->n = n;
        for (int i = 0; i < n; ++i)
        {
            const char* e = arr + (size_t)i * 0x98;
            L->orig[i] = *(const int*)(e + 0x88);
            L->chance[i] = *(const int*)(e + 0x8C);
            char nm[128];
            L->hire[i] = (RcNamePod(*(const char* const*)e, nm, 128) != 0 && coopr::IsHireListName(nm)) ? 1 : 0;
        }
        L->asked = coopbar::RefillEntryCounts(wanted, L->orig, L->hire, n, mult, L->want);
        if (L->asked <= 0) return 5;
        L->armed = 1;
        for (int i = 0; i < n; ++i)
        {
            char* e = arr + (size_t)i * 0x98;
            *(int*)(e + 0x88) = L->want[i];
            if (L->want[i] > 0) *(int*)(e + 0x8C) = 100;   /* review-refill1 item 2: every d100 passes - exactly the squads asked */
        }
        L->wrote = 1;
        *(int*)(t + 0x320) = n;
        roll(town);   /* the engine's spawnTheBarFlies, once: its own init returns at once (mark 1); it adds squads per entry and never touches the people already there (R2) */
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* every count and chance back as read (armed), the list count 0 (wrote - the engine's own end state); nothing the step did not write */
static int RfRestorePod(void* town, const RfList* L)
{
    __try
    {
        if (L->armed != 0)
        {
            char* arr = *(char**)((char*)town + 0x328);
            if (L->n > 0 && arr == 0) return 0;
            for (int i = 0; i < L->n; ++i) { char* e = arr + (size_t)i * 0x98; *(int*)(e + 0x88) = L->orig[i]; *(int*)(e + 0x8C) = L->chance[i]; }
        }
        if (L->wrote != 0) *(int*)((char*)town + 0x320) = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* review-refill1 item 3: the list's EXPECTED hire squads for ONE engine roll (coopbar::BarExpectedSquads per hire entry,
   its own count and chance as the list holds them - after the first roll every count is back). 1 = read, 0 = fault */
static int RfExpectedPod(void* town, int n, double* out)
{
    *out = 0.0;
    if (n <= 0 || n > kRcMaxEntries) return 0;
    __try
    {
        const char* arr = *(const char* const*)((const char*)town + 0x328);
        if (arr == 0) return 0;
        double sum = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const char* e = arr + (size_t)i * 0x98;
            char nm[128];
            if (RcNamePod(*(const char* const*)e, nm, 128) == 0 || !coopr::IsHireListName(nm)) continue;
            sum += coopbar::BarExpectedSquads(*(const int*)(e + 0x88), *(const int*)(e + 0x8C));
        }
        *out = sum;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* refill2 (T374): make the town's bar list KNOWN before a usual size is recorded from a LIVE count, the way RfTopUpPod
   does, and read its expected roll (RfExpectedPod). It never writes the fill mark +0x110:
   - mark 0, count 0 (a zone loaded from its save): the engine's own initialiseResidentData 0x935F90 once, on the MAIN
     thread (the caller's guard); it fills the list and sets the mark itself. The count it set is the refill's (*wrote = 1)
     and the caller puts it back to 0 (RfRestorePod), fault or not - as after a top-up.
   - mark 0, count != 0: 2 (owed, untouched - the caller returns before this).
   - mark 1, count != 0 (not deferred - the caller returns for a deferred one): that count.
   - mark 1, count 0: the length remembered for the town (knownLen); none = 6 (not known yet).
   No init function = 6. The length is bounded by kRcMaxEntries and the capacity +0x324.
   1 = *expected read, 0 = fault, 3 = past the table or the capacity, 4 = no bar list.
   *lenSeen = a length this step read from the engine (0 = none) - the caller remembers it. */
static int RfLiveListPod(void* town, TownInitResidentsFn init, int knownLen, double* expected, int* lenSeen, int* wrote)
{
    *expected = 0.0; *lenSeen = 0; *wrote = 0;
    int n = 0;
    __try
    {
        char* t = (char*)town;
        n = *(const int*)(t + 0x320);
        if (*(const unsigned char*)(t + 0x110) == 0)
        {
            if (n != 0) return 2;
            if (init == 0) return 6;
            init(town);   /* main thread = the engine's own load-step thread (T371), as RfTopUpPod */
            n = *(const int*)(t + 0x320);
            if (n <= 0) return 4;
            *wrote = 1;
            *lenSeen = n;
        }
        else if (n != 0) { if (n > 0) *lenSeen = n; }
        else if (knownLen > 0) n = knownLen;
        else return 6;
        const int cap = *(const int*)(t + 0x324);
        if (n <= 0 || n > kRcMaxEntries || n > cap) return 3;
        if (*(char* const*)(t + 0x328) == 0) return 4;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return RfExpectedPod(town, n, expected) == 1 ? 1 : 0;
}
static bool RfForced(const std::string& sid, const char* name)
{
    if (g_rfForced.empty()) return false;
    return g_rfForced.find(RfLower(sid)) != g_rfForced.end() || g_rfForced.find(RfLower(name)) != g_rfForced.end();
}
static void RfForcedErase(const std::string& sid, const char* name) { g_rfForced.erase(RfLower(sid)); g_rfForced.erase(RfLower(name)); g_rfForcedWhy.erase(sid); }
/* refill3 (T382: `refill now` reached no check-up and nothing said why): a forced town's check-up that does not act says
   why, rate-limited per town (coopbar::ForcedSkipLineDue); the REPORT repeats the last reason for every pending target */
static const char* const kRfOwedWhy = "its bar roll is still owed (the engine's own roll has not run yet) - untouched (owed)";
static void RfForcedSkip(const std::string& sid, const char* nm, const std::string& why)
{
    const DWORD nowMs = ::GetTickCount();
    RfForcedNote& F = g_rfForcedWhy[sid];
    F.why = why; F.whyAt = nowMs; F.nm = nm;
    if (coopbar::ForcedSkipLineDue(nowMs, F.lastLine, F.logged) != 1) return;
    F.lastLine = nowMs; F.logged = 1;
    RfLine("[REFILL] refill now: town '" + RfStr(nm) + "' (" + RfStr(sid.c_str()) + ") skipped at its check-up - " + why);
}
static void RfForcedMatched(const std::string& sid, const char* nm)
{
    RfForcedNote& F = g_rfForcedWhy[sid];
    F.nm = nm; F.why.clear();
    if (F.matched != 0) return;   /* once per request; a later check-up that waits says so through RfForcedSkip */
    F.matched = 1;
    RfLine("[REFILL] refill now: town '" + RfStr(nm) + "' matched at its check-up - due");
}
/* T-1590 piece 2 (c) (#33, F2530): the holder's row, written whole at the world server's last generation + 1 naming this game and
   the town's area square (coopbar::BarNextWrite; the world server takes it only from the area's holder - BarJudgeWrite); the
   local table holds it until the server's answer; a row the notebook could not take waits in g_rfUnsent for RefillTick */
static void RfWrite(void* town, const std::string& sid, const coopbar::BarRow& row)
{
    float tp[3] = { 0, 0, 0 };
    if (TownPosPod(town, tp) == 0) return;
    const Sector sc = SectorOf(tp[0], tp[2]);
    const coopbar::BarRow n = coopbar::BarNextWrite(coopbar::BarWriteBase(g_rfServerGen[sid], g_rfInflight[sid]), row, StoreMySlot(), sc.x, sc.y);   /* review check (i): one above this game's own write in flight */
    g_rfTable[sid] = n;
    std::vector<coopbar::BarWireRow> one; coopbar::BarWireRow w; w.sid = sid; w.row = n; one.push_back(w);
    std::vector<char> b;
    if (n.writer >= 0 && coopbar::EncodeBarRows(&b, one) && StoreSendTownBar(b)) { coopbar::BarInflightSent(&g_rfInflight[sid], n.generation); g_rfUnsent.erase(sid); return; }
    ++g_rfRecordSendFailed;
    g_rfUnsent[sid] = n;
}
static void RefillRecordUsual(void* town, const std::string& sid, const char* nm, double now, DWORD nowMs, RfSeen* S)
{
    int n = 0, mark = 0;
    if (RfCountMarkPod(town, &n, &mark) == 0) return;
    if (n != 0 && mark == 0) { ++g_rfOwed; S->nextWalk = nowMs + kRfRewalkMs; return; }   /* a count with no init behind it: not ours to read */
    if (n == 0 && mark == 0 && BarPendOwes(town)) { ++g_rfOwed; ++g_rfOwedDeferred; S->nextWalk = nowMs + kRfRewalkMs; return; }   /* review-refill2: a roll the mod deferred leaves mark 0 / count 0 like a saved zone - filling it here would spend the owed roll */
    if (n != 0)   /* refill1 fold 2: mark 1 - owed iff the mod deferred its roll (the bar is measured after it); otherwise its length, and the bar as it stands */
    {
        RfRememberLen(town, n);
        if (BarPendOwes(town)) { ++g_rfOwed; ++g_rfOwedDeferred; S->nextWalk = nowMs + kRfRewalkMs; return; }
        ++g_rfArmedNoPend;
    }
    bool fresh = false;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); fresh = g_rfFresh.find(sid) != g_rfFresh.end(); ::LeaveCriticalSection(&g_tgLock);
    if (!fresh && nowMs - S->first < kRfSettleMs) { ++g_rfSettling; S->nextWalk = S->first + kRfSettleMs; return; }
    RfCount R;
    if (RfWalk(town, 0, 0, 0, &R) < 0) return;
    if (!fresh && R.people == 0) { ++g_rfLiveEmpty; S->nextWalk = nowMs + kRfRewalkMs; return; }   /* nothing to measure: a live 0 would record the bar as empty for good */
    /* review-refill1 item 3: one chance roll can come out small - the size reported is max(this count, the list's expected
       roll x the multiplier), when the list's length is known */
    double ex = -1.0, e1 = 0.0;
    const int mult = coopr::RecruitMultEffective((int)g_recruitMultCode, ZonesSlotsSeen());
    unsigned up = 0, us = 0;
    if (fresh)
    {
        const int len = RfRememberedLen(sid);
        if (len > 0 && RfExpectedPod(town, len, &e1) == 1) ex = e1 * (double)(mult < 1 ? 1 : mult);
        coopbar::BarUsualFromRoll(R.people, R.squads, ex, &up, &us);
    }
    else
    {
        /* refill2 (T374: The Hub usual=1 from=live, expectedSquads=-): the list is made known first (RfLiveListPod), and a
           list not known yet records nothing - a later check-up asks again (usualWaitList) */
        const TownInitResidentsFn init = (kTownInitResidentsRva != 0) ? (TownInitResidentsFn)((uintptr_t)::GetModuleHandleA(0) + (uintptr_t)kTownInitResidentsRva) : 0;
        int lenSeen = 0, wrote = 0;
        const int lk = RfLiveListPod(town, init, RfRememberedLen(sid), &e1, &lenSeen, &wrote);
        bool fault = (lk == 0);
        if (wrote != 0) { RfList Z; Z.n = 0; Z.armed = 0; Z.wrote = 1; if (RfRestorePod(town, &Z) == 0) fault = true; }   /* the count the fill set goes back to 0, as after a top-up; nothing else was written */
        if (lenSeen > 0) RfRememberLen(town, lenSeen);
        if (lk == 1 && !fault) ex = e1 * (double)(mult < 1 ? 1 : mult);
        if (coopbar::BarUsualFromLive(R.people, R.squads, ex, &up, &us) == 0)
        {
            ++g_rfUsualWaitList;
            if (fault) { ++g_rfFaults; S->nextWalk = nowMs + kRfFaultMs; } else S->nextWalk = nowMs + kRfRewalkMs;
            if (g_rfUsualWaitList <= 20 || fault)
                RfLine("[REFILL] usual size for town '" + RfStr(nm) + "' waits: its bar list is not known yet (step=" + N(lk) + (fault ? " fault" : "") + ") counted="
                       + N(R.people) + "/" + N(R.squads) + " - not recorded (usualWaitList)");
            return;
        }
    }
    coopbar::BarRow row; row.usualSet = 1; row.usualPeople = up; row.usualSquads = us; row.lastFilled = now;
    RfWrite(town, sid, row);
    ++g_rfUsualRecorded; if (!fresh) ++g_rfUsualFromLive;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_rfFresh.erase(sid); ::LeaveCriticalSection(&g_tgLock);
    char eb[32]; if (ex >= 0.0) _snprintf(eb, 31, "%.2f", ex); else std::strcpy(eb, "-"); eb[31] = 0;
    RfLine("[REFILL] usual size recorded town '" + RfStr(nm) + "' people=" + N((long long)up) + " squads=" + N((long long)us) + " counted=" + N(R.people) + "/" + N(R.squads)
           + " expectedSquads=" + std::string(eb) + " from=" + std::string(fresh ? "firstRoll" : "live"));
}
static void RefillCheck(void* town)
{
    if (town == 0 || orig_barFlies == 0) return;
    if (::GetCurrentThreadId() != g_mainThread) { ++g_rfOffThread; return; }
    float tp[3] = { 0, 0, 0 };
    if (TownPosPod(town, tp) == 0) return;
    char sid[128];
    if (TownSidPod(town, sid, 128) == 0 || !coopbar::BarSidOk(sid)) return;
    const std::string key(sid);
    bool zoneLive = false;   /* manager fold: a zone that unloaded and came back must settle again (T371: its people are not in memory at load) */
    {
        int ax[64], ay[64]; const int an = ActiveZoneSectors(ax, ay, 64); const Sector sc = SectorOf(tp[0], tp[2]);   /* par1's reader (final code inside the P085 markers - keep it when P085 goes) */
        for (int i = 0; i < an && i < 64; ++i) if (ax[i] == sc.x && ay[i] == sc.y) { zoneLive = true; break; }
    }
    const int heldTS = zoneLive ? MineHeldTS(SectorOf(tp[0], tp[2])) : 0;   /* refill3: kept for the forced town's skip line */
    if (!zoneLive || heldTS != 1)   /* holder only, zone live */
    {
        if (!g_rfForced.empty())   /* refill3 (T382: The Hub's zone was not live on either game when `refill now` came) */
        {
            char fn[96]; if (RcTownNamePod(town, fn, 96) == 0) std::strcpy(fn, "?");
            if (RfForced(key, fn))
                RfForcedSkip(key, fn, !zoneLive ? std::string("its zone is not live on this game (its map patch is not loaded here) - only the game that holds it with its zone live refills it")
                                                : "this game does not hold its zone (held=" + N(heldTS) + ") - the holder refills it");
        }
        /* review-refill1 item 4: THE ONLY SETTLE RESET - a check-up that finds this game not holding the town (0) or the
           notebook's map stale (-1). Check-ups far apart (a slow pass, a paused game) are not a lost hold. */
        const std::map<std::string, RfSeen>::iterator g = g_rfSeen.find(key);
        if (g != g_rfSeen.end()) g->second.holding = 0;
        return;
    }
    ++g_rfChecks;
    const DWORD nowMs = ::GetTickCount();
    RfSeen& S = g_rfSeen[key];
    if (S.holding == 0) { S.holding = 1; S.first = nowMs; S.nextWalk = 0; }   /* holding since now: the settle starts */
    S.last = nowMs;
    if (S.nextWalk != 0 && (int)(nowMs - S.nextWalk) < 0)
    {
        if (!g_rfForced.empty())
        {
            char fn[96]; if (RcTownNamePod(town, fn, 96) == 0) std::strcpy(fn, "?");
            if (RfForced(key, fn)) RfForcedSkip(key, fn, "its next look is in " + N((long long)((S.nextWalk - nowMs) / 1000)) + " s (a wait its last check-up set)");
        }
        return;
    }
    if (g_linkedCached == 0) return;   /* T-1342: the bars' rows are among the opening tables: before those are in, a bar without a row here is not one without a record */
    const double now = LocalWorldHours();
    if (now < 0.0) { ++g_rfNoClock; return; }
    char nm[96]; if (RcTownNamePod(town, nm, 96) == 0) std::strcpy(nm, "?");
    const coopbar::BarTable::const_iterator it = g_rfTable.find(key);
    if (it == g_rfTable.end() || it->second.usualSet == 0)
    {
        if (RfForced(key, nm)) RfForcedSkip(key, nm, "its usual bar size is not recorded yet - it is recorded first; the refill follows at a later check-up");
        RefillRecordUsual(town, key, nm, now, nowMs, &S); return;
    }
    const coopbar::BarRow row = it->second;
    const bool forced = RfForced(key, nm);
    if (!g_rfPlant.empty())   /* TEST verb `refill ahead`: this town's last fill is stamped that far ahead, once */
    {
        std::map<std::string, double>::iterator pl = g_rfPlant.find(RfLower(key));
        if (pl == g_rfPlant.end()) pl = g_rfPlant.find(RfLower(nm));
        if (pl != g_rfPlant.end())
        {
            coopbar::BarRow planted = row; planted.lastFilled = now + pl->second;
            g_rfPlant.erase(pl);
            RfWrite(town, key, planted);
            char pb[96]; _snprintf(pb, 95, "lastFilled=%.2f now=%.2f", planted.lastFilled, now); pb[95] = 0;
            RfLine("[REFILL] refill ahead: town '" + RfStr(nm) + "' stamped " + std::string(pb) + " (TEST)");
            return;
        }
    }
    if (coopbar::RefillDue(now, row.lastFilled, forced ? 1 : 0, row.lastFilled > now ? StoreClockIsWorlds() : 0) != 1) return;
    ++g_rfDue;
    if (!forced && row.lastFilled > now)   /* due by a last fill ahead of the clock; said once per stamp (a full bar is looked at again and again) */
    {
        const std::map<std::string, double>::const_iterator said = g_rfAheadSaid.find(key);
        if (said == g_rfAheadSaid.end() || said->second != row.lastFilled)
        {
            g_rfAheadSaid[key] = row.lastFilled; ++g_rfAhead;
            char ab[96]; _snprintf(ab, 95, "lastFilled=%.2f now=%.2f", row.lastFilled, now); ab[95] = 0;
            RfLine("[REFILL] town '" + RfStr(nm) + "' is due: its last fill lies ahead of the world's clock " + std::string(ab));
        }
    }
    if (forced) RfForcedMatched(key, nm);
    if (nowMs - S.first < kRfSettleMs)
    {
        ++g_rfSettling; S.nextWalk = S.first + kRfSettleMs;
        if (forced) RfForcedSkip(key, nm, "settling: held " + N((long long)((nowMs - S.first) / 1000)) + " s of 30 since this game took it");
        return;
    }
    int owed = 0, mark = 0;
    if (RfCountMarkPod(town, &owed, &mark) == 0) { if (forced) RfForcedSkip(key, nm, "its bar list could not be read (fault)"); return; }
    if (owed != 0 && mark == 0) { ++g_rfOwed; S.nextWalk = nowMs + kRfRewalkMs; if (forced) RfForcedSkip(key, nm, kRfOwedWhy); return; }   /* a count with no init behind it: owed, untouched */
    if (owed == 0 && mark == 0 && BarPendOwes(town)) { ++g_rfOwed; ++g_rfOwedDeferred; S.nextWalk = nowMs + kRfRewalkMs; if (forced) RfForcedSkip(key, nm, kRfOwedWhy); return; }   /* review-refill2: a deferred roll (mark 0, count 0) is owed - the top-up must not fill it either */
    if (owed != 0 && BarPendOwes(town)) { RfRememberLen(town, owed); ++g_rfOwed; ++g_rfOwedDeferred; S.nextWalk = nowMs + kRfRewalkMs; if (forced) RfForcedSkip(key, nm, kRfOwedWhy); return; }   /* refill1 fold 2: mark 1 and the mod deferred this town's roll - OWED, untouched (RfTopUpPod) */
    float bx[kRfBarCap], bz[kRfBarCap];
    const int nb = RfBars(town, bx, bz);
    if (nb <= 0) { ++g_rfNoBar; S.nextWalk = nowMs + kRfRewalkMs; if (forced) RfLine("[REFILL] refill now: town '" + RfStr(nm) + "' - no bar building found" + (nb < 0 ? " (the pick faulted or is not in the address table)" : "") + "; skipped (noBar)"); return; }
    RfCount R;
    if (RfWalk(town, bx, bz, nb, &R) < 0) { if (forced) RfForcedSkip(key, nm, "the character list could not be walked"); return; }
    if (R.nearPlayer != 0)   /* not stamped: retried on a later check-up */
    {
        ++g_rfWaitedNearby; S.nextWalk = nowMs + kRfNearbyMs;
        char pn[96]; if (R.nearWho == 0 || RfCharNamePod(R.nearWho, pn, 96) != 1) std::strcpy(pn, "?");
        char pb[64]; _snprintf(pb, 63, "%.0f,%.0f", R.nearX, R.nearZ); pb[63] = 0;
        const std::string why = "the nearby rule: player character '" + RfStr(pn) + "' at " + std::string(pb) + " is within " + N((long long)coopbar::kRefillNearUnits)
                                + " of its bar - retried in " + N((long long)(kRfNearbyMs / 1000)) + " s (waitedNearby)";
        if (forced) RfForcedSkip(key, nm, why); else if (g_rfWaitedNearby <= 20) RfLine("[REFILL] town '" + RfStr(nm) + "' waits: " + why);
        return;
    }
    const int wanted = coopbar::RefillSquadsWanted((int)row.usualPeople, (int)row.usualSquads, R.people);
    if (wanted <= 0)
    {
        ++g_rfFull; S.nextWalk = nowMs + kRfRewalkMs;
        if (forced) { RfForcedErase(key, nm); RfLine("[REFILL] refill now: town '" + RfStr(nm) + "' is full usual=" + N((long long)row.usualPeople) + " free=" + N(R.people) + " - nothing added"); }
        return;
    }
    if (kTownInitResidentsRva == 0) { ++g_rfFaults; S.nextWalk = nowMs + kRfFaultMs; if (forced) RfForcedSkip(key, nm, "the address table has no engine fill (fault)"); return; }
    const TownInitResidentsFn init = (TownInitResidentsFn)((uintptr_t)::GetModuleHandleA(0) + (uintptr_t)kTownInitResidentsRva);
    const int mult = coopr::RecruitMultEffective((int)g_recruitMultCode, ZonesSlotsSeen());
    RfList L; int lenSeen = 0;
    const int rc = RfTopUpPod(town, init, orig_barFlies, wanted, mult, RfRememberedLen(key), BarPendOwes(town) ? 1 : 0, &L, &lenSeen);   /* main thread (guard above), as the engine's own load step (T371) */
    if (L.src == 2) ++g_rfArmedNoPend;
    if (lenSeen > 0) RfRememberLen(town, lenSeen);
    bool fault = (rc == 0);
    if (L.armed != 0 || L.wrote != 0) { if (RfRestorePod(town, &L) == 0) fault = true; }   /* refill1 fold 2: what the step wrote goes back (counts and chances; the list count 0 only if it wrote it) - even after a fault; a step that wrote nothing is left as found */
    if (fault)
    {
        ++g_rfFaults; S.nextWalk = nowMs + kRfFaultMs;
        RfLine("[REFILL] FAULT town '" + RfStr(nm) + "' step=" + N(rc) + " armed=" + N(L.armed) + " - the list was put back; the timer is not stamped");
        return;
    }
    if (rc == 2) { ++g_rfOwed; if (BarPendHas(town)) ++g_rfOwedDeferred; S.nextWalk = nowMs + kRfRewalkMs; if (forced) RfForcedSkip(key, nm, kRfOwedWhy); return; }
    if (rc == 6) { ++g_rfNoListLen; S.nextWalk = nowMs + kRfFaultMs; RfLine("[REFILL] town '" + RfStr(nm) + "' - its bar list is initialised but its length was never seen this session - skipped (noListLen)"); return; }
    if (rc != 1)
    {
        ++g_rfNoList; S.nextWalk = nowMs + kRfFaultMs;
        RfLine("[REFILL] town '" + RfStr(nm) + "' has no hire list to roll (step=" + N(rc) + " entries=" + N(L.n) + ") - nothing added");
        return;
    }
    RfCount R2;
    const long long w2 = RfWalk(town, 0, 0, 0, &R2);
    const int added = (w2 >= 0) ? R2.people - R.people : 0;
    ++g_rfToppedUp; if (added > 0) g_rfAddedPeople += added; g_rfSquadsAsked += L.asked;
    coopbar::BarRow st = row; st.lastFilled = now;
    RfWrite(town, key, st);
    S.nextWalk = nowMs + kRfRewalkMs;
    if (forced) RfForcedErase(key, nm);
    RfLine("[REFILL] town '" + RfStr(nm) + "' usual=" + N((long long)row.usualPeople) + " free=" + N(R.people) + " added=" + N(added) + " squads=" + N(L.asked));
}
/* ------------------------------------------------------------------------------------------------------------------
   towns2: A LOADED TOWN'S GROUPS ARE REBUILT EVERY 5 IN-GAME DAYS EXACTLY AS THE GAME REBUILDS THEM WHEN A PLAYER COMES BACK.
   The game rebuilds a town group in two steps: when the town comes into loaded range its marker 0x929150 sets the rebuild
   mark Platoon+0x118 = 1 on the groups it picks, and a marked group is rebuilt whole from its recipe when it next wakes
   (ActivePlatoon::setupCheck 0x4FF040 -> createRandomSquad 0x582F80). In a town that stays loaded neither step happens, so
   the game that HOLDS the town does both, every 5 in-game days:
   - DECIDE in the refill's own Town::periodicTick 0x92BE50 post-hook (main thread): holder only with the zone live, every
     120 in-game hours per town on the town's clock record (T-4, src/common/towntime.h: one clock per town on the world server, read
     and advanced by whichever game holds the town's area - TtTown below). Skipped whole when the town is
     dead (population manager byte +8 - the marker's own skip) or its version may have changed since it came into range
     (coopt2::VersionMayChange: the town has "override town" versions and a named character's state changed
     since - the game would pick the version again first, so the old version's groups are never rebuilt). The walk reads
     BOTH lists of the town's population manager Town+0xE0 (vt+0x8 0x94BBA0: residents type 1, patrols type 2) and runs
     coopt2::MarkerPass - the marker's own rule and budget arithmetic - on what it read (living as 0x7923F0: awake, members
     not Character::hasDied; asleep, the stored +0xA0). A group is a pick when the marker picks it or its mark is already 1
     (the engine's own Platoon::declareDead marks a regenerating group whose leader died). No mark is written here: a
     pick is QUEUED (by a copy of its hand - never a kept pointer) when coopt2::GroupVerdict lets it through the refusals that
     keep the sleep and wake safe in a shared world: declared dead (+0x1F0), asleep, nobody alive in a group the engine did
     not keep, a LIVING unique member, a recipe unique this game would make (below), a jailed, carried or player member, a member in a zone this game does not hold, and
     sight (no player character within coopt2::kSightUnits of a member, living or dead, or of the group's building).
   - UNIQUES: the rebuild itself cannot make a unique that was ever made or loaded on this game: createCharacter 0x582C50
     asks 0x591720, which refuses any unique whose state-map entry holds its template (+8; set when it is made and at load,
     never cleared at death), and builds its "unique replacement spawn" instead; a DEAD state arriving from another game marks
     the entry the same way (worldstate.cpp WsApplyPod). So a dead unique never comes back through a rebuild. A unique another
     game made and holds alive has no filled entry here, so a group whose recipe (the squad template Platoon+0x108, its six
     member lists) holds a template flagged "unique" without a filled entry on this game is not rebuilt (T2RecipeUnique,
     coopt2::RecipeUniqueBlocks: verdict uniqueUnknown). The squad template of every "slaves" / "prisoners" entry, which
     createRandomSquad 0x582F80 also runs, adds its member lists; one not found or read, or with sub-squads of its own,
     refuses (coopt2::SubSquadsBlock: verdict subSquads).
   - ACT at the START of Faction::updateActivePlatoons 0x6BA810 (pre-hook, main thread, before the engine walks its lists),
     for a queued group of THAT faction (Ownerships+0x70): re-resolve the hand, re-check every refusal and sight LIVE, then
     in ONE SEH frame: +0x118 = 1, Platoon::deactivate(p, 0) 0x7EE910, Faction::deactivatePlatoon(f, p) 0x7F26A0,
     Platoon::activate(p) 0x7EB250, Faction::activatePlatoon(f, p) 0x7F2A30 - the engine's own sleep pair (6BA810:76-77) and
     wake pair (6B9620:16-17). The engine's loop then updates the new ActivePlatoon and setupCheck rebuilds it. TownGenTick
     then watches the group: mark back to 0 with living members = `rebuilt`.
   TEST verb `townres` (alias `towns2`): `townres now <town> [nosight]` skips the 5-day wait for one town (nosight: the sight
   rule is ignored for that walk and its commitment), `townres kill <town> <n> [res|pat] [regen|noregen] [all]` kills n
   living members of the holder's first matching group through the engine's own Character::declareDead 0x7A5660,
   `townres show <town>` counts the town's awake groups per list on the holder. Every group line names the group's world id.
   ------------------------------------------------------------------------------------------------------------------ */
unsigned long long kFactionUpdateActivePlatoonsRva = 0; static coop::AddrReg kFactionUpdateActivePlatoonsRva_reg("FactionUpdateActivePlatoons", &kFactionUpdateActivePlatoonsRva);   /* Steam_1.0.65 0x6BA810 */   // void Faction::updateActivePlatoons(float dt) - 0x6BA9B0 passes dt in xmm1
unsigned long long kPlatoonDeactivateRva = 0; static coop::AddrReg kPlatoonDeactivateRva_reg("Deactivate", &kPlatoonDeactivateRva);   /* Steam_1.0.65 0x7EE910 - the row store.cpp hooks (detour_deactivate): the call goes through the mod's own sleep record */   // void Platoon::deactivate(GameDataContainer* forceCharacterStates) - the engine's sleep passes 0
unsigned long long kFactionDeactivatePlatoonRva = 0; static coop::AddrReg kFactionDeactivatePlatoonRva_reg("FactionDeactivatePlatoon", &kFactionDeactivatePlatoonRva);   /* Steam_1.0.65 0x7F26A0 */   // void Faction::deactivatePlatoon(Platoon*)
unsigned long long kPlatoonActivateRva = 0; static coop::AddrReg kPlatoonActivateRva_reg("Activate", &kPlatoonActivateRva);   /* Steam_1.0.65 0x7EB250 - the row store.cpp hooks (detour_activate): the call goes through the mod's own wake */   // void Platoon::activate()
unsigned long long kFactionActivatePlatoonRva = 0; static coop::AddrReg kFactionActivatePlatoonRva_reg("FactionActivatePlatoon", &kFactionActivatePlatoonRva);   /* Steam_1.0.65 0x7F2A30 */   // void Faction::activatePlatoon(Platoon*)
typedef void (*T2FactionUpdateFn)(void* faction, float dt);
typedef char* (*T2BucketFn)(void* mgr, int type);
typedef void (*T2PlatoonDeactivateFn)(void* platoon, void* forceCharacterStates);
typedef void (*T2FactionPlatoonFn)(void* faction, void* platoon);
typedef void (*T2PlatoonActivateFn)(void* platoon);
typedef const char* (*T2TownGameDataFn)(void* town);
T2FactionUpdateFn orig_t2FactionUpdate = 0;
bool g_t2Hooked = false;
const int kT2Mem = 256, kT2Nodes = 256, kT2Players = 128, kT2HandBytes = 0x20;
const size_t kT2QueueCap = 64;
const DWORD kT2QueueMaxMs = 120000, kT2VerifyMaxMs = 60000, kT2ForcedLineMs = 30000;
const int kT2KillPat = coopt2::kKillPat, kT2KillRegen = coopt2::kKillRegen, kT2KillNoRegen = coopt2::kKillNoRegen, kT2KillAll = coopt2::kKillAll, kT2KillLeader = coopt2::kKillLeader, kT2KillCountMask = coopt2::kKillCountMask;
#ifdef SW_DEV_BUILD
const int kT2DevBuild = 1;   /* T2333: `townres kill .. leader` is a DEV-build TEST option */
#else
const int kT2DevBuild = 0;
#endif
enum { kT2xGone = 0, kT2xFault, kT2xNotHolder, kT2xNoFactionTurn, kT2xNoAddr, kT2xStepFault, kT2xRebuildNotSeen, kT2xQueueFull, kT2xN };
const char* const kT2xName[kT2xN] = { "gone", "readFault", "notHolder", "noFactionTurn", "noAddr", "stepFault", "rebuildNotSeen", "queueFull" };
struct T2Q { unsigned char h[kT2HandBytes]; std::string town; std::string list; std::string wid; int idx; int orig; int living; int nosight; DWORD at; std::string tid; int sx; int sy; float tx; float tz; };   /* T-4: tid = the town's clock record id, sx / sy its area square */
struct T2V { unsigned char h[kT2HandBytes]; std::string town; std::string list; std::string wid; int idx; int origBefore; int livingBefore; DWORD at; };
std::vector<T2Q> g_t2Queue;                 /* MAIN THREAD: groups to rebuild, by a copy of their hand */
std::vector<T2V> g_t2Verify;                /* MAIN THREAD: groups slept and woken, watched until the rebuild is seen */
/* T-4 (owner rule 1560): THE TOWN'S 5-DAY CLOCK IS ONE WORLD-SERVER RECORD, towntime.<sx>.<sy>.<sid> (src/common/towntime.h). MAIN
   THREAD. One row per record id: what this game knows of the record (towntime::TtKeep - the last record the world server accepted
   apart from this game's write in flight), its hold of the town and the walk in flight (towntime::TtWalk). Towns2Check judges the
   record only once the world server's records of the town's area are all in (StoreAreaDoneXY: the feed's AREA_DONE marker, which
   the drain applies behind that area's records; a record written later arrives as a live forward and wins when newer):
   - no record: the first one is written (due = now + 120 h);
   - due reached: the PERIOD WALK. It always finishes: after its last queued group is committed it writes due = now + 120 h. A
     group a player sees (at the walk or at its commitment - coopt2::IsDeferral) goes on the record's OWED list; a group rebuilt,
     marked or skipped for good leaves it. An asleep pick gets the engine's own mark (coopt2::AsleepAct, after every final refusal
     that applies to it; sight is not tested - the base game rebuilds it at its own wake) and its id goes on the record's MARKED list
     (the save does not keep the mark), or a final skip; a group with a living unique member is a final skip (owner rule 1560);
   - a MARKED group: at each check-up while listed, its mark is re-applied when missing (a new holder, a reload) if it is still
     asleep and qualifying; it leaves the list when it wakes (rebuilt or not) or fails a final test;
   - before due with groups owed or marked: the OWED WALK at each check-up - only the owed groups, each rebuilt once nobody sees it, then
     dropped; due is not moved (a group is rebuilt at most once a period);
   - not walked at all (lists, a group or the flags unreadable, the version wait): nothing is written; the next check-up tries again
     (the version wait - T-640 D1, coopt2::VersionAskWait: another version would apply at the town's next load - the world server's
     record names one, or the engine's own version test says one holds - and it lasts while that stays true: it ends when a later
     load really switches the town (or the states change back), not by the town being seen out of range; only when the test could
     not run does the stand-in decide - a named character changed since the town was last out of range - and that wait ends when
     the town is seen out of loaded range - g_t2GenOut);
   - the town's area no longer held here at a queued group's commitment (Towns2Act): the walk is dropped and nothing is written. */
struct TtTown
{
    towntime::TtKeep k;             /* the accepted record, the working record, the write in flight, the refusal floor */
    towntime::TtWalk w;             /* the walk in flight */
    int holding;                    /* this game holds the town's area with its zone live */
    float pos[3];                   /* the town's position (the record is sent at it) */
    std::string why;                /* why the last walk could not run (REPORT) */
    std::map<std::string, int> said;   /* lines said since the clock was last written (a walk tried again repeats none) */
    TtTown() : holding(0) { pos[0] = pos[1] = pos[2] = 0.0f; }
};
std::map<std::string, TtTown> g_tt;   /* MAIN THREAD: by record id */
long long g_ttArrived = 0, g_ttTaken = 0, g_ttOlder = 0, g_ttBad = 0, g_ttSeeded = 0, g_ttWritten = 0, g_ttNotSent = 0, g_ttRefused = 0, g_ttFinished = 0,
          g_ttOwedWalks = 0, g_ttNotWalked = 0, g_ttClockBack = 0, g_ttRecordsWait = 0, g_ttPendingWait = 0, g_ttNoId = 0, g_ttPeerSector = 0, g_ttAsleepMarked = 0,
          g_ttLostHold = 0, g_ttEchoed = 0, g_ttRemarked = 0, g_ttCapped = 0, g_ttLinkGaveUp = 0, g_ttLines = 0, g_ttLinesDropped = 0;
const long long kTtCapLineCap = 20;
long long g_ttCapLines = 0;
/* T-4 TEST-ONLY `towntime period <hours>` (command file only): the period every NEW due is written with on THIS game - give both
   games the same value. Players never change it: kTtPeriodHours (120). MAIN THREAD (the command channel and the town check-up). */
double g_ttPeriodHours = towntime::kTtPeriodHours;
long long g_ttPeriodSets = 0, g_ttPeriodLines = 0;
const long long kTtPeriodLineCap = 20;
static void TtLine(const std::string& s) { int sw_qd = kLogGateDrop;   /* T-1546 d */
if ((sw_qd = QuietLogDecide(&s_rlTtLines, "[TOWNTIME] line", LogKindKey(s), 0)) == kLogGateDrop) { ++g_ttLinesDropped; return; } ++g_ttLines; RateLogOut(sw_qd, s); }
static std::string TtHours(double h) { char b[32]; _snprintf(b, 31, "%.2f", h); b[31] = 0; return std::string(b); }
static std::string TtPeriodText() { return "now + " + TtHours(g_ttPeriodHours) + " h" + (g_ttPeriodHours != towntime::kTtPeriodHours ? std::string(" (TEST-ONLY period)") : std::string()); }
static std::string TtRecText(const towntime::TownTimeRec& r)
{
    std::string o;
    for (size_t i = 0; i < r.owed.size(); ++i) o += (i != 0 ? "," : "") + r.owed[i];
    return "gen=" + N((long long)r.generation) + " writer=" + N((long long)r.writerSlot) + " started=" + TtHours(r.started) + " due=" + TtHours(r.due)
         + " lastRebuilt=" + (r.lastRebuilt < 0.0 ? std::string("never") : TtHours(r.lastRebuilt)) + " rebuilds=" + N((long long)r.rebuilds)
         + " owed=" + N((long long)r.owed.size()) + (r.owed.empty() ? std::string() : "[" + o + "]");
}
/* D (fold 2): the in-game hour the shop record's deadline uses - the engine's clock (GameWorld +0xA0, items.cpp ShopClockNow), which
   every game keeps in step with the world server's CLOCK; -1 = not read */
static double TtNow() { double h = -1.0; return coop::ItemsWorldClockHours(&h) == 1 ? h : -1.0; }
/* An asleep pick's mark (Platoon+0x118 = 1), as the engine's marker 0x929150 writes it; the engine's setupCheck consumes it at the
   group's own wake. 1 = written. MAIN THREAD */
static int T2MarkPod(void* platoon)
{
    if (platoon == 0) return 0;
    __try { *(int*)((char*)platoon + 0x118) = 1; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* one group's end for the walk; an owed group with no readable id cannot be named on the record: a final skip */
static void TtEnd(TtTown& T, int end, const std::string& wid, int fromQueue)
{
    if (end == towntime::kTtEndOwe && (wid.empty() || wid == "?" || !towntime::TtSidOk(wid))) end = towntime::kTtEndFinal;
    towntime::TtWalkGroupEnd(&T.w, end, wid, fromQueue);
}
/* This game's write of the town's clock (towntime.h TtNextRecord) sent at the town's position. 1 = sent. */
static int TtWriteNext(const std::string& tid, TtTown& T, double now, int asked, int period, const std::vector<std::string>& owed, const std::vector<std::string>& marked, const std::string& what)
{
    const int me = StoreMySlot();
    int sx = 0, sy = 0; std::string sid;
    if (me < 0 || towntime::TownTimeIdParse(tid, &sx, &sy, &sid) == 0) { ++g_ttNotSent; TtLine("[TOWNTIME] write " + tid + " not made (slot " + N((long long)me) + ") - " + what); return 0; }
    const towntime::TownTimeRec n = towntime::TtNextRecord(T.k.have, T.k.r, T.k.floorGen, me, sx, sy, sid, now, asked, period, owed, marked, g_ttPeriodHours);
    std::vector<char> b;
    if (!towntime::EncodeTownTimeRec(&b, n)) { ++g_ttBad; TtLine("[TOWNTIME] write " + tid + " NOT made: the record does not encode (" + TtRecText(n) + ")"); return 0; }
    long long stamp = 0;
    if (!StoreSendTownTimeRecord(tid, T.pos[0], T.pos[1], T.pos[2], b, &stamp)) { ++g_ttNotSent; TtLine("[TOWNTIME] write " + tid + " not sent (no world-server link) - " + what + "; tried again at a later check-up"); return 0; }
    if (T.k.have == 0) ++g_ttSeeded; else ++g_ttWritten;
    towntime::TtOnWrite(&T.k, n, stamp);
    T.said.clear(); T.why.clear();
    TtLine("[TOWNTIME] written " + tid + " - " + what + " - " + TtRecText(n));
    return 1;
}
/* A walk's end (its last queued group committed or skipped, or nothing queued): a period walk writes due = now + 120 h with the owed
   list after it; an owed walk writes (due kept) when it rebuilt a group or changed the list. */
static void TtWalkMaybeEnd(const std::string& tid, TtTown& T)
{
    if (towntime::TtWalkReady(T.w) == 0) return;
    const std::vector<std::string> before = T.k.r.owed, mbefore = T.k.r.marked;
    int capO = 0, capM = 0;
    const std::vector<std::string> after = towntime::TtWalkOwedAfter(before, T.w, &capO);
    const std::vector<std::string> mafter = towntime::TtWalkMarkedAfter(mbefore, T.w, &capM);
    if (capO + capM > 0)
    {   /* fold 3: past kTtOwedMax ids a group misses its period's rebuild - said, never silent */
        g_ttCapped += capO + capM;
        if (const int sw_qd = QuietLogDecide(&s_rlTtCapLines, "[TOWNTIME]", 0, 0)) { ++g_ttCapLines; RateLogOut(sw_qd, "[TOWNTIME] " + tid + " list FULL - " + N((long long)capO) + " owed and " + N((long long)capM) + " marked group id(s) past the cap of " + N((long long)towntime::kTtOwedMax) + " left off the record: those groups miss this period's rebuild (line " + N(g_ttCapLines) + " of " + N(kTtCapLineCap) + ")"); }
    }
    if (towntime::TtWalkWrites(T.w, before, mbefore) != 0)
    {
        double now = TtNow();
        if (now < T.w.at) now = T.w.at;
        if (T.w.period != 0) ++g_ttFinished;
        TtWriteNext(tid, T, now, T.w.asked, T.w.period, after, mafter,
                    std::string(T.w.period != 0 ? "period walk finished" : "owed walk") + " rebuilt=" + N((long long)T.w.asked) + " owedAdded=" + N((long long)T.w.add.size()) + " markedAdded=" + N((long long)T.w.madd.size()) + " markedDropped=" + N((long long)T.w.mdrop.size())
                    + " owedDropped=" + N((long long)T.w.drop.size()) + (T.w.period != 0 ? ": due = " + TtPeriodText() : std::string(": due kept")));
    }
    T.w.active = 0;
}
/* A queued group of a walk committed (rebuilt), skipped for sight (owed) or skipped for good (final): its walk's count goes down. */
static void TtResolve(const std::string& tid, const std::string& wid, int end)
{
    if (tid.empty()) return;
    std::map<std::string, TtTown>::iterator t = g_tt.find(tid);
    if (t == g_tt.end() || t->second.w.active == 0) return;
    TtEnd(t->second, end, wid, 1);
    TtWalkMaybeEnd(tid, t->second);
}
/* B (fold 2): the town's area is no longer held here at a queued group's commitment: every queued group of its walk leaves the queue
   and the walk is dropped - nothing is written (the holder now judges the record) */
static void TtLostHold(const std::string& tid)
{
    for (size_t i = 0; i < g_t2Queue.size(); ) { if (g_t2Queue[i].tid == tid) g_t2Queue.erase(g_t2Queue.begin() + i); else ++i; }
    std::map<std::string, TtTown>::iterator t = g_tt.find(tid);
    if (t != g_tt.end()) towntime::TtWalkLostHold(&t->second.w);
}
/* a walk that could not run: nothing is written; the next check-up tries again */
static void TtWalkAbort(TtTown& T, const std::string& why) { ++g_ttNotWalked; T.why = why; towntime::TtWalkLostHold(&T.w); }
/* 1 = another player's area square (the world server's player sectors, MSG 37 - fresh only) is the town's: a player there may not be
   a copy here yet, so the town is treated as in sight. 0 = none, or no fresh table (the local copies decide alone). */
static int TtPeerInSector(int sx, int sy)
{
    static int sl[coopdrop::kPlayerSectorsMaxRows], xs[coopdrop::kPlayerSectorsMaxRows], ys[coopdrop::kPlayerSectorsMaxRows];   /* main thread only */
    const int n = PeerPlayerSectorsTS(sl, xs, ys, coopdrop::kPlayerSectorsMaxRows);
    if (n <= 0) return 0;
    const int me = StoreMySlot();
    for (int i = 0; i < n; ++i) if (sl[i] != me && xs[i] == sx && ys[i] == sy) return 1;
    return 0;
}
std::map<std::string, long long> g_t2GenOut;   /* MAIN THREAD: per town stringID, the named-character state generation when the town was last seen out of loaded range */
long long g_t2GenWorld = 0;                 /* MAIN THREAD: the generation when the last world ended (the stamp of a town never seen out of range) */
std::map<std::string, int> g_t2Forced;      /* MAIN THREAD: `townres now` targets, lower case stringID or name; 1 = nosight */
std::map<std::string, int> g_t2Kill;        /* MAIN THREAD: `townres kill` targets, lower case stringID or name; count | kT2Kill* flags */
std::map<std::string, int> g_t2Show;        /* MAIN THREAD: `townres show` targets, lower case stringID or name */
std::map<std::string, DWORD> g_t2WhyAt;     /* MAIN THREAD: a forced target's last skip line (rate limit) */
long long g_t2Checks = 0, g_t2Due = 0, g_t2Walks = 0, g_t2WalkFault = 0, g_t2Groups = 0, g_t2Picked = 0, g_t2PickedMarker = 0, g_t2PickedEngine = 0, g_t2Queued = 0, g_t2Asked = 0, g_t2Rebuilt = 0,
          g_t2Kills = 0, g_t2Killed = 0, g_t2Lines = 0, g_t2LinesDropped = 0, g_t2OffThread = 0, g_t2NoClock = 0, g_t2ActFaults = 0, g_t2TownDead = 0, g_t2VersionWait = 0;
long long g_t2Verdict[coopt2::kVerdicts];
long long g_t2Skip[kT2xN];
long long g_t2NotRun = 0, g_t2NotRunOwed = 0, g_t2NotRunMarkedKept = 0, g_t2KillNotRun = 0, g_t2ActNotRun = 0, g_t2NoVerdict = 0, g_t2ByteDisagree = 0, g_t2ByteDisagreeTowns = 0;   /* T-4 design (d) */
long long g_t2VaAsked = 0, g_t2VaWould = 0, g_t2VaWalked = 0, g_t2VaFault = 0, g_t2VaLines = 0;   /* T-640 D1: versionAsk[asked,wouldSwitch,walked,fault] and its own line count */
const long long kT2VaLineCap = 40;
long long g_t2DeadKept = 0;   /* T-4 fold 1 (LOW-2): owed / marked ids a dead town's walk kept (not resident groups this game runs) */
long long g_t2DeadCleared = 0, g_t2DeadReSet = 0, g_t2DeadClearFault = 0, g_t2DeadNoIntact = 0, g_t2DeadRunsNone = 0;   /* T-1341: the engine's dead mark cleared here / found set again / the write faulted / kept (no intact resident group) / kept (no resident group run here) */
std::set<std::string> g_t2DeadClearedTowns;   /* T-1341: towns whose dead mark this game cleared (the re-set watch; cleared at the world teardown) */
std::set<std::string> g_t2ByteSaid;   /* T-4 design (d): towns whose byte-vs-living disagreement was said (once per town per load - fold 1 LOW-3: cleared at the world teardown) */

static void T2Line(const std::string& s) { int sw_qd = kLogGateDrop;   /* T-1546 d */
if ((sw_qd = QuietLogDecide(&s_rlT2Lines, "[TOWN] t2 line", LogKindKey(s), 0)) == kLogGateDrop) { ++g_t2LinesDropped; return; } ++g_t2Lines; RateLogOut(sw_qd, s); }
static std::string T2GroupLine(const std::string& town, const std::string& list, int idx, const std::string& wid, int living, int orig, const std::string& what)
{
    return "[TOWNS2] town '" + town + "' " + list + " " + N((long long)idx) + " id=" + wid + " living=" + N((long long)living) + "/" + N((long long)orig) + " -> " + what;
}
/* The group's world id (Platoon+0x78, the store's StoreWorldIdOf); "?" when unreadable */
static std::string T2Wid(void* platoon) { const std::string s = coop::StoreWorldIdOf(platoon); return s.empty() ? std::string("?") : s; }
/* One group, read through a copy of its hand. ok: 1 read, 2 the hand no longer resolves, 3 an implausible member list, 0 fault */
struct T2Grp
{
    int ok; void* platoon; void* faction; void* leader; int members; int orig; int sepType; int canRefresh; int mark; coopt2::GroupFacts f;
    int nl; void* live[kT2Mem]; float px[kT2Mem]; float pz[kT2Mem]; int nd; float dx[kT2Mem]; float dz[kT2Mem]; int hasB; float bx; float bz;
};
static void T2GroupPod(const void* h, T2Grp* G)
{
    std::memset(G, 0, sizeof(*G));
    __try
    {
        void* p = (void*)((const hand*)h)->getSquad();   /* 0x791CF0: types 1 / 0x22 only, index and serial checked */
        if (p == 0) { G->ok = 2; return; }
        const char* P = (const char*)p;
        G->platoon = p;
        G->orig = *(const int*)(P + 0xA4);
        G->sepType = *(const int*)(P + 0xC0);
        G->canRefresh = *(const unsigned char*)(P + 0xD8);
        G->mark = *(const int*)(P + 0x118);
        G->f.dead = *(const unsigned char*)(P + 0x1F0);
        G->f.regenerates = *(const unsigned char*)(P + 0xD9) != 0 ? 1 : 0;
        G->faction = *(void* const*)(P + 0x148 + 0x70);   /* Ownerships (Platoon+0x148) ::faction +0x70 */
        const char* ht = *(const char* const*)(P + 0x148 + 0x30);   /* Ownerships::homeTown +0x30 (Platoon::declareDead reads it) */
        if (ht != 0)
        {
            G->f.homeTown = 1;
            const char* hm = *(const char* const*)(ht + 0xE0);
            G->f.homeTownDead = (hm != 0 && *(const unsigned char*)(hm + 8) != 0) ? 1 : 0;   /* TownBase vt+0x288 0x9265A0 */
        }
        const char* ap = *(const char* const*)(P + 0x1D8);
        if (ap != 0 && *(const unsigned char*)(ap + 0xF0) != 0)
        {
            G->f.awake = 1;
            G->leader = *(void* const*)(ap + 0xA0);
            const unsigned n = *(const unsigned*)(ap + 0x58);
            ::Character* const* mem = *(::Character* const* const*)(ap + 0x60);
            if (n > 512 || (n != 0 && mem == 0)) { G->ok = 3; return; }
            G->members = (int)n;
            for (unsigned i = 0; i < n; ++i)
            {
                ::Character* c = mem[i];
                if (c == 0) continue;
                if (*((const unsigned char*)c + 0x3D4) != 0) G->f.carried = 1;   /* _isBeingCarried (spawn.cpp kBeingCarriedOff) */
                ::Faction* fc = c->getOwnerFactionDirect();
                if (fc != 0 && (IsPlayerFaction(fc) || IsStandInFaction(fc))) G->f.player = 1;
                if (*((const unsigned char*)c + 0x2F8) == 2) G->f.jailed = 1;   /* imprisoned (the engine collects it into Platoon+0x1F1 on deactivate) */
                if (c->hasDied())
                {
                    if (G->nd < kT2Mem) { const Ogre::Vector3 dv = c->worldPosition(); G->dx[G->nd] = dv.x; G->dz[G->nd] = dv.z; ++G->nd; }   /* a corpse someone may be looting counts for sight */
                    continue;
                }
                if (KillNamedIsUniquePod(c) != 0) G->f.uniqueAlive = 1;   /* 1 unique, -1 the test faulted: both refuse */
                ++G->f.living;
                if (G->nl < kT2Mem) { const Ogre::Vector3 v = c->worldPosition(); G->live[G->nl] = c; G->px[G->nl] = v.x; G->pz[G->nl] = v.z; ++G->nl; }
            }
        }
        else G->f.living = *(const int*)(P + 0xA0);
        void* b = (void*)((const hand*)(P + 0x148 + 0x38))->asBuilding();   /* the resident building's hand, Ownerships+0x38 */
        if (b != 0)
        {
            void** vt = *(void***)b; float v[3] = { 0, 0, 0 };
            ((GetPositionFn)vt[8])(b, v);
            if (!(v[0] == 0.0f && v[2] == 0.0f)) { G->hasB = 1; G->bx = v[0]; G->bz = v[2]; }
        }
        G->ok = 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { G->ok = 0; }
}
/* Only the group's faction (Ownerships+0x70), for the per-faction match: 1 read, 2 the hand no longer resolves, 0 fault */
static int T2FactionOfPod(const void* h, void** f)
{
    *f = 0;
    __try
    {
        void* p = (void*)((const hand*)h)->getSquad();
        if (p == 0) return 2;
        *f = *(void* const*)((const char*)p + 0x148 + 0x70);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* T-4 design (d): 1 = this game runs the group's people (coopt2::RunsHere over the writer rule's runner test); *runner / *other for
   the lines - fold 1 (LOW-1): *other = kT2RunnerHeld when only the list hold made it not run here. MAIN THREAD */
const int kT2RunnerHeld = -2;
static int T2RunsHere(void* platoon, int* runner, int* other)
{
    *other = -1; int held = 0;
    *runner = coop::StoreGroupRunner(platoon, other, &held);
    const int here = coopt2::RunsHere(*runner, StoreMySlot(), *other, held);
    if (here == 0 && *runner < 0 && *other < 0 && held != 0) *other = kT2RunnerHeld;
    return here;
}
static std::string T2RunnerText(int runner, int other)
{
    if (runner < 0 && other == kT2RunnerHeld) return "held until this link's list of who runs which group ends";
    return runner >= 0 ? "slot " + N((long long)runner) + " runs most of its living people" : "slot " + N((long long)other) + " runs it (the world server's note)";
}
/* One list (type 1 residents, type 2 patrols) of the town's population manager: copies of up to `cap` node hands and the
   list's float budget (+0xC). 1 read, 2 no manager, 0 fault. MAIN THREAD */
static int T2NodesPod(void* town, int type, unsigned char (*hs)[kT2HandBytes], int cap, int* total, float* budget)
{
    *total = 0; *budget = 0.0f;
    __try
    {
        char* mgr = *(char* const*)((const char*)town + 0xE0);
        if (mgr == 0) return 2;
        char* b = ((T2BucketFn)((*(void* const* const*)mgr)[1]))(mgr, type);   /* manager vt+0x8 = 0x94BBA0: manager + 0x10 + type * 0x78 */
        if (b == 0) return 0;
        *budget = *(const float*)(b + 0xC);
        if (*(const long long*)(b + 0x58) == 0) return 1;
        const char* const* arr = *(const char* const* const*)(b + 0x70);
        const char* node = arr[*(const long long*)(b + 0x50)];
        int n = 0;
        while (node != 0 && n < 4096)
        {
            if (n < cap) std::memcpy(hs[n], node + 0x10, kT2HandBytes);
            ++n;
            node = *(const char* const*)node;
        }
        *total = n;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The town's own flags: *active = Town+0x1AC (set by _NV_activate, cleared by deActivationCheck), *dead = its population
   manager's byte +8 (TownBase vt+0x288 0x9265A0). 1 read, 0 fault */
static int T2TownFlagsPod(void* town, int* active, int* dead)
{
    *active = 0; *dead = 0;
    __try
    {
        *active = *((const unsigned char*)town + 0x1AC) != 0 ? 1 : 0;
        const char* mgr = *(const char* const*)((const char*)town + 0xE0);
        *dead = (mgr != 0 && *(const unsigned char*)(mgr + 8) != 0) ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* PROBE-START: P385 */
/* T-1657: the [LAIR] ask / state lines (src/common/lairask.h). Read only, MAIN THREAD - the thread the engine's own check-up of a camp
   asks on. The camp's list and target are read where the engine reads them (T2NodesPod: Town+0xE0, vt+0x8, type 2); a squad's living
   people are added up as its own counter does (1.0.65 0x7923F0): awake, the members that have not died; asleep, the stored number
   Platoon+0xA0. Every read is guarded; a camp that does not read is counted, not written. */
#ifdef SW_DEV_BUILD
static std::map<std::string, swlair::Gate> g_p385Gates;   /* MAIN THREAD: by camp key; emptied with the world */
static long long g_p385Asked = 0, g_p385Made = 0, g_p385Written = 0, g_p385Unread = 0;
static void P385Clear() { g_p385Gates.clear(); }
static int P385CapPod(void* town, int* cap)
{
    *cap = 0;
    __try
    {
        char* mgr = *(char* const*)((const char*)town + 0xE0);
        if (mgr == 0) return 0;
        const char* b = ((T2BucketFn)((*(void* const* const*)mgr)[1]))(mgr, 2);
        if (b == 0) return 0;
        *cap = *(const int*)(b + 0x8);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* One listed squad: 1 read, 2 the hand no longer resolves, 3 an implausible member list, 0 fault */
static int P385SquadPod(const void* h, void** platoon, int* living, int* awake)
{
    *platoon = 0; *living = 0; *awake = 0;
    __try
    {
        void* p = (void*)((const hand*)h)->getSquad();
        if (p == 0) return 2;
        *platoon = p;
        const char* ap = *(const char* const*)((const char*)p + 0x1D8);
        if (ap == 0 || *(const unsigned char*)(ap + 0xF0) == 0) { *living = *(const int*)((const char*)p + 0xA0); return 1; }
        *awake = 1;
        const unsigned n = *(const unsigned*)(ap + 0x58);
        ::Character* const* mem = *(::Character* const* const*)(ap + 0x60);
        if (n > 512 || (n != 0 && mem == 0)) return 3;
        for (unsigned i = 0; i < n; ++i) if (mem[i] != 0 && !mem[i]->hasDied()) ++*living;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The camp's facts; names (when not 0): each registered squad but leaveOut as id:living:awake|asleep:run=<slot that runs it>. 1 = read */
static int P385Read(void* town, swlair::Facts* f, std::string* names, void* leaveOut)
{
    static unsigned char hs[kT2Nodes][kT2HandBytes];   /* main thread only */
    char sid[128]; float p[3] = { 0, 0, 0 };
    int total = 0;
    if (town == 0 || TownSidPod(town, sid, 128) == 0 || TownPosPod(town, p) == 0) return 0;
    if (P385CapPod(town, &f->cap) == 0 || T2NodesPod(town, 2, hs, kT2Nodes, &total, &f->target) != 1) return 0;
    f->key = campl::CampKey(sid, p[0], p[2]);
    const Sector s = SectorOf(p[0], p[2]);
    f->sx = s.x; f->sy = s.y;
    if (total > kT2Nodes) f->unread += total - kT2Nodes;
    for (int i = 0; i < total && i < kT2Nodes; ++i)
    {
        void* platoon = 0; int living = 0, awake = 0;
        const int r = P385SquadPod(hs[i], &platoon, &living, &awake);
        if (r == 2) { ++f->gone; continue; }
        if (r != 1) { ++f->unread; continue; }
        if (platoon == leaveOut) continue;
        if (names != 0)
        {
            int run = -1, other = -1, held = 0;
            run = coop::StoreGroupRunner(platoon, &other, &held);
            if (run < 0) run = other;
            swlair::AddName(names, f->squads, T2Wid(platoon) + ":" + N((long long)living) + (awake != 0 ? ":awake" : ":asleep") + ":run=" + (run >= 0 ? N((long long)run) : std::string("?")));
        }
        ++f->squads; f->count += living;
        if (awake != 0) ++f->awake;
    }
    return 1;
}
static std::string P385Text(void* town, const swlair::Facts& f, const std::string& names)
{
    swlair::Near n;
    float p[3] = { 0, 0, 0 };
    if (TownPosPod(town, p) != 0) coop::P385NearSquads(town, p[0], p[2], &n);
    Sector s; s.x = f.sx; s.y = f.sy;
    return swlair::FactsText(f, names, n, coop::AreaHolderSlotTS(s), StoreMySlot());
}
/* 1 = a camp's or den's own request for a roaming squad, its facts in *f */
static int P385AskBefore(void* town, unsigned int squadType, unsigned long long callerRva, swlair::Facts* f)
{
    if (town == 0 || squadType != 2 || ::GetCurrentThreadId() != g_mainThread) return 0;
    if (raidnow::IsRaidCaller(callerRva, kRaidSquadCreateRetRva) != 0 || coop::P385IsLair(town) != 1) return 0;
    ++g_p385Asked;
    if (P385Read(town, f, 0, 0) == 0) { ++g_p385Unread; return 0; }
    return 1;
}
static void P385AskAfter(void* town, const swlair::Facts& f, void* made, const char* why, unsigned long long callerRva)
{
    if (made != 0) ++g_p385Made;
    const std::string answer(why != 0 ? why : "?");
    long long skipped = 0;
    if (swlair::AskDue(&g_p385Gates[f.key], f.count, swlair::WholeTarget(f.target), answer, ::GetTickCount(), &skipped) == 0) return;
    ++g_p385Written;
    swlair::Facts named; std::string names;
    P385Read(town, &named, &names, made);   /* the names only: the numbers written are the ones read before the answer */
    DebugLog(swlair::AskLine(P385Text(town, f, names), made != 0 ? T2Wid(made) : std::string(), answer, callerRva, skipped));
}
#else
static void P385Clear() {}
#endif
/* PROBE-END: P385 */
/* T-4 design (d): the town's resident list as this game reads it - *read 1 = the list read; *n its groups (hands that no longer resolve
   left out); *living the living ones (coopt2::LivingGroup - own groups and copies alike); *unread groups that could not be read. MAIN THREAD */
static void T2ResidentsLiving(void* town, int* read, int* n, int* living, int* unread)
{
    static unsigned char hs[kT2Nodes][kT2HandBytes];   /* main thread only */
    *read = 0; *n = 0; *living = 0; *unread = 0;
    int total = 0; float budget = 0.0f;
    if (T2NodesPod(town, 1, hs, kT2Nodes, &total, &budget) != 1) return;
    *read = 1;
    if (total > kT2Nodes) { *unread += total - kT2Nodes; *n += total - kT2Nodes; }
    T2Grp G;
    for (int i = 0; i < total && i < kT2Nodes; ++i)
    {
        T2GroupPod(hs[i], &G);
        if (G.ok == 2) continue;   /* a hand that no longer resolves: not a group */
        ++*n;
        if (G.ok != 1) { ++*unread; continue; }
        if (coopt2::LivingGroup(G.f.dead, G.f.living) != 0) ++*living;
    }
}
/* T-4 fold 1 (LOW-2): the ids of the town's resident groups read here, each with 1 = this game runs it (T2RunsHere). MAIN THREAD */
static void T2ResidentRunHere(void* town, std::map<std::string, int>* ids)
{
    static unsigned char hs[kT2Nodes][kT2HandBytes];   /* main thread only */
    ids->clear();
    int total = 0; float budget = 0.0f;
    if (T2NodesPod(town, 1, hs, kT2Nodes, &total, &budget) != 1) return;
    T2Grp G;
    for (int i = 0; i < total && i < kT2Nodes; ++i)
    {
        T2GroupPod(hs[i], &G);
        if (G.ok != 1) continue;
        const std::string w = T2Wid(G.platoon);
        if (w == "?" || !towntime::TtSidOk(w)) continue;
        int ru = -1, ot = -1;
        (*ids)[w] = T2RunsHere(G.platoon, &ru, &ot);
    }
}
/* 1 = the town's game data (Town vt+0x18 _NV_getGameData 0x9510A0: its current version's record) has a non-empty
   "override town" list - the versions checkForRepopulateTown 0x9FE6D0 chooses from; 0 = none; -1 = unreadable.
   The list map at GameData+0x2B8: count +0x20, buckets +0x38 from +0x18; node: next +0, name +0x10, entries +0x38..+0x40. */
static int T2TownHasVersionsPod(void* town)
{
    __try
    {
        const char* gd = ((T2TownGameDataFn)((*(void* const* const*)town)[0x18 / 8]))(town);
        if (gd == 0) return -1;
        const char* m = gd + 0x2B8;
        if (*(const unsigned long long*)(m + 0x20) == 0) return 0;
        const char* node = *(const char* const*)(*(const char* const*)(m + 0x38) + *(const long long*)(m + 0x18) * 8);
        for (int guard = 0; node != 0 && guard < 4096; ++guard, node = *(const char* const*)node)
        {
            const char* s = node + 0x10;
            const unsigned long long len = *(const unsigned long long*)(s + 0x10), cap = *(const unsigned long long*)(s + 0x18);
            const char* txt = (cap > 15) ? *(const char* const*)s : s;
            if (len == 13 && std::memcmp(txt, "override town", 13) == 0)
                return (*(const char* const*)(node + 0x40) != *(const char* const*)(node + 0x38)) ? 1 : 0;
        }
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* Player characters' positions: this game's own and every copy of another player's (RfCharPod). -1 = no world; else how many were
   written (at most cap) - *over 1 (and cap written) when there are more player characters than cap. MAIN THREAD. T-1494: shared
   with the keep-updated hook's near test (TownGenPlayerPositions, spawn.cpp) - one player test. remote (when not 0): per position
   written, 1 = a copy of another player's character, 0 = this game's own player character. */
static int T2PlayersBounded(float* x, float* z, int cap, int* over, unsigned char* remote = 0)
{
    *over = 0;
    if (coop::GameWorldPtr() == 0) return -1;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return -1;
    int n = 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        void* c = (void*)*it;
        if (c == 0) continue;
        int pl = 0, rm = 0; float px = 0, pz = 0;
        if (RfCharPod(c, &pl, &px, &pz, &rm) != 0 && pl != 0) { if (n >= cap) { *over = 1; return n; } x[n] = px; z[n] = pz; if (remote != 0) remote[n] = (unsigned char)(rm != 0 ? 1 : 0); ++n; }
    }
    return n;
}
/* -1 = no world, or more player characters than the table (treated as seen: np < 0). MAIN THREAD */
static int T2Players(float* x, float* z, int cap)
{
    int over = 0;
    const int n = T2PlayersBounded(x, z, cap, &over);
    return over != 0 ? -1 : n;
}
/* 1 = a player character is within the sight radius of a member (living or dead) or of the building; no world reads as seen */
static int T2Seen(int np, const float* plx, const float* plz, const T2Grp* G, int peerInSector)
{
    if (np < 0) return 1;
    if (peerInSector != 0) { ++g_ttPeerSector; return 1; }   /* T-4: another player stands in the town's area square (MSG 37) */
    if (coopt2::WithinAny(plx, plz, np, G->px, G->pz, G->nl, coopt2::kSightUnits) != 0) return 1;
    if (coopt2::WithinAny(plx, plz, np, G->dx, G->dz, G->nd, coopt2::kSightUnits) != 0) return 1;
    if (G->hasB != 0 && coopt2::WithinAny(plx, plz, np, &G->bx, &G->bz, 1, coopt2::kSightUnits) != 0) return 1;
    return 0;
}
/* 1 = this game holds the area at x,z with its zone live (RefillCheck's test); -2 = the zone is not live here; else MineHeldTS */
static int T2HeldHere(float x, float z)
{
    int ax[64], ay[64]; const int an = ActiveZoneSectors(ax, ay, 64); const Sector sc = SectorOf(x, z);
    bool live = false;
    for (int i = 0; i < an && i < 64; ++i) if (ax[i] == sc.x && ay[i] == sc.y) { live = true; break; }
    if (!live) return -2;
    return MineHeldTS(sc);
}
/* 1 = every member of the group (living and dead) stands where this game holds the zone with it live - a patrol can be far
   from its town; a group with no member read is judged by its building, else by the town's position */
static int T2AllHeld(const T2Grp* G, const float* tp)
{
    int ax[64], ay[64]; const int an = ActiveZoneSectors(ax, ay, 64);
    int points = 0;
    for (int k = 0; k < 2; ++k)
    {
        const int n = (k == 0) ? G->nl : G->nd;
        const float* xs = (k == 0) ? G->px : G->dx; const float* zs = (k == 0) ? G->pz : G->dz;
        for (int i = 0; i < n; ++i)
        {
            ++points;
            const Sector sc = SectorOf(xs[i], zs[i]);
            bool live = false;
            for (int a = 0; a < an && a < 64; ++a) if (ax[a] == sc.x && ay[a] == sc.y) { live = true; break; }
            if (!live || MineHeldTS(sc) != 1) return 0;
        }
    }
    if (points != 0) return 1;
    if (G->hasB != 0) return T2HeldHere(G->bx, G->bz) == 1 ? 1 : 0;
    if (tp == 0) return 0;
    return T2HeldHere(tp[0], tp[2]) == 1 ? 1 : 0;
}
static bool T2SameHand(const unsigned char* a, const unsigned char* b) { return std::memcmp(a + 8, b + 8, kT2HandBytes - 8) == 0; }   /* type, container, serials, index - not the vtable word */
static std::map<std::string, int>::iterator T2Find(std::map<std::string, int>& m, const std::string& sid, const char* nm)
{
    std::map<std::string, int>::iterator it = m.find(RfLower(sid));
    if (it == m.end()) it = m.find(RfLower(nm));
    return it;
}
static void T2ForcedSkip(const std::string& key, const std::string& tn, const std::string& why)
{
    const DWORD nowMs = ::GetTickCount();
    std::map<std::string, DWORD>::iterator w = g_t2WhyAt.find(key);
    if (w != g_t2WhyAt.end() && nowMs - w->second < kT2ForcedLineMs) return;
    g_t2WhyAt[key] = nowMs;
    T2Line("[TOWNS2] town '" + tn + "' (a `townres` TEST target) skipped at its check-up - " + why);
}
static const char* T2ListName(int type) { return type == 2 ? "patrol" : "resident"; }
/* The group's recipe: its squad template Platoon+0x108 (ActivePlatoon::setupCheck 0x4FF040 hands it to createRandomSquad
   0x582F80). A template's reference lists live in its map +0x2B8 (node: next +0, name +0x10, entries +0x38..+0x40); an entry
   is 0x40 bytes - the referenced stringID at +0x10 and the resolved record at +0x38, 0 until the engine's 0xB6470 first
   resolves it by that stringID. T2TplPod walks one template: every entry of its member lists (coopt2::IsMemberList) is added
   at ptr[*n] - the resolved record, or 0 with the stringID copied into sid[*n]; every entry of its sub-squad lists
   (coopt2::IsSubSquadList) is added the same way at sub[*ns], or, when sub is 0, only counted into *ns. Returns a
   coopt2::RecipeStep: kRecipeRead; kRecipeNoTemplate (tpl 0); kRecipeOverCap (more entries than cap or scap);
   kRecipeLongSid (an unresolved stringID of kT2SidChars characters or more); kRecipeFault (a fault or a malformed entry
   range). MAIN THREAD */
const int kT2Recipe = 64, kT2SidChars = 96, kT2Subs = 16;
static int T2TplPod(const char* tpl, void** ptr, char (*sid)[kT2SidChars], int cap, int* n, void** sub, char (*ssid)[kT2SidChars], int scap, int* ns)
{
    if (tpl == 0) return coopt2::kRecipeNoTemplate;
    __try
    {
        const char* m = tpl + 0x2B8;
        if (*(const unsigned long long*)(m + 0x20) == 0) return coopt2::kRecipeRead;
        const char* node = *(const char* const*)(*(const char* const*)(m + 0x38) + *(const long long*)(m + 0x18) * 8);
        for (int guard = 0; node != 0 && guard < 4096; ++guard, node = *(const char* const*)node)
        {
            const char* s = node + 0x10;
            const unsigned long long len = *(const unsigned long long*)(s + 0x10), sc = *(const unsigned long long*)(s + 0x18);
            const char* txt = (sc > 15) ? *(const char* const*)s : s;
            const int member = coopt2::IsMemberList(txt, len);
            if (member == 0 && coopt2::IsSubSquadList(txt, len) == 0) continue;
            const char* b = *(const char* const*)(node + 0x38);
            const char* e = *(const char* const*)(node + 0x40);
            if (e < b || ((e - b) % 0x40) != 0) return coopt2::kRecipeFault;
            if (member == 0 && sub == 0) { *ns += (int)((e - b) / 0x40); continue; }
            void** P = (member != 0) ? ptr : sub;
            char (*S)[kT2SidChars] = (member != 0) ? sid : ssid;
            int* c = (member != 0) ? n : ns;
            const int lim = (member != 0) ? cap : scap;
            for (const char* el = b; el < e; el += 0x40)
            {
                if (*c >= lim) return coopt2::kRecipeOverCap;
                P[*c] = *(void* const*)(el + 0x38);
                S[*c][0] = 0;
                if (P[*c] == 0)
                {
                    const char* es = el + 0x10;
                    const unsigned long long el2 = *(const unsigned long long*)(es + 0x10), ec = *(const unsigned long long*)(es + 0x18);
                    if (el2 >= (unsigned long long)kT2SidChars) return coopt2::kRecipeLongSid;
                    const char* et = (ec > 15) ? *(const char* const*)es : es;
                    std::memcpy(S[*c], et, (size_t)el2);
                    S[*c][el2] = 0;
                }
                ++*c;
            }
        }
        return coopt2::kRecipeRead;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return coopt2::kRecipeFault; }
}
/* The group's own recipe: its squad template read and walked by T2TplPod, its sub-squad entries collected. MAIN THREAD */
static int T2RecipePod(const void* platoon, void** ptr, char (*sid)[kT2SidChars], int cap, int* n, void** sub, char (*ssid)[kT2SidChars], int scap, int* ns)
{
    *n = 0; *ns = 0;
    const char* tpl = 0;
    __try { tpl = *(const char* const*)((const char*)platoon + 0x108); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return coopt2::kRecipeFault; }
    return T2TplPod(tpl, ptr, sid, cap, n, sub, ssid, scap, ns);
}
/* What T2RecipeUnique read: step (a coopt2::RecipeStep, the group's own template), tpls the member entries read (the
   sub-squads' included), uniq those flagged unique (or unreadable), open those that stop it; subs the sub-squad entries,
   subRead those whose template was found and read, subNested the sub-squad entries those templates have of their own,
   subStep the first sub-squad read that did not finish (kRecipeRead when none did). */
struct T2Recipe { int step, tpls, uniq, open, subs, subRead, subNested, subStep; };
/* 1 = the group is not rebuilt for its recipe's uniques: a template of its member lists is flagged "unique" and this game's
   unique-state entry for it is missing or has an empty template slot (0x591720 would let the rebuild make it, though another
   game may hold it alive), or a template or the group's own recipe could not be read. 2 = not rebuilt for its sub-squads:
   createRandomSquad 0x582F80 also runs itself on the squad template of every "slaves" / "prisoners" entry
   (decomp_582f80:1162-1181, 1266, 1300, 1417); each such template is found (its resolved record, else by its stringID) and
   walked once, its member lists joining the recipe's, and coopt2::SubSquadsBlock refuses when one was not found or read or
   has sub-squads of its own (a level this check does not follow). 0 = the recipe lets the rebuild go on. MAIN THREAD */
static int T2RecipeUnique(void* platoon, T2Recipe* r)
{
    static void* ptr[kT2Recipe];
    static char sid[kT2Recipe][kT2SidChars];
    static void* sub[kT2Subs];
    static char ssid[kT2Subs][kT2SidChars];
    int n = 0, ns = 0;
    std::memset(r, 0, sizeof(*r));
    r->subStep = coopt2::kRecipeRead;
    r->step = T2RecipePod(platoon, ptr, sid, kT2Recipe, &n, sub, ssid, kT2Subs, &ns);
    if (r->step != coopt2::kRecipeRead) return 1;
    r->subs = ns;
    for (int k = 0; k < ns; ++k)
    {
        void* gd = (sub[k] != 0) ? sub[k] : coop::WsTemplateBySid(ssid[k]);
        int nested = 0;
        const int st = T2TplPod((const char*)gd, ptr, sid, kT2Recipe, &n, 0, 0, 0, &nested);
        if (st == coopt2::kRecipeRead) { ++r->subRead; r->subNested += nested; }
        else if (r->subStep == coopt2::kRecipeRead) r->subStep = st;
    }
    r->tpls = n;
    for (int i = 0; i < n; ++i)
    {
        void* gd = (ptr[i] != 0) ? ptr[i] : coop::WsTemplateBySid(sid[i]);
        const int u = (gd != 0) ? coop::WsTemplateIsUnique(gd) : -1;
        if (u != 0) ++r->uniq;
        const int slot = (u == 1) ? coop::WsUniqueSlotPod(gd) : 0;
        if (coopt2::RecipeUniqueBlocks(u, slot) != 0) ++r->open;
    }
    if (r->open != 0) return 1;
    return (coopt2::SubSquadsBlock(r->subs, r->subRead, r->subNested) != 0) ? 2 : 0;
}
static std::string T2RecipeWhy(const T2Recipe& r)
{
    return ": recipe step=" + N((long long)r.step) + "(" + coopt2::RecipeStepName(r.step) + ") templates=" + N((long long)r.tpls) + " unique=" + N((long long)r.uniq)
           + " notMadeHere=" + N((long long)r.open) + " subSquads=" + N((long long)r.subs) + " subRead=" + N((long long)r.subRead) + " subNested=" + N((long long)r.subNested)
           + (r.subStep != coopt2::kRecipeRead ? " subStep=" + N((long long)r.subStep) + "(" + coopt2::RecipeStepName(r.subStep) + ")" : std::string());
}
/* TEST ONLY (`townres show <town>`): per list, how many groups there are, how many are awake, and how many of the awake the
   kill lever can take (whole, not a slave group, not declared dead, no living unique, player or carried member).
   MAIN THREAD, holder only (the caller). */
static void T2Show(void* town, const std::string& tn)
{
    static unsigned char hs[kT2Nodes][kT2HandBytes];   /* main thread only */
    std::string s = "[TOWNS2] show: town '" + tn + "'";
    for (int type = 1; type <= 2; ++type)
    {
        int total = 0, awake = 0, killable = 0, runHere = 0, killableHere = 0; float budget = 0.0f;
        const int r = T2NodesPod(town, type, hs, kT2Nodes, &total, &budget);
        if (r == 1)
            for (int i = 0; i < total && i < kT2Nodes; ++i)
            {
                T2Grp G; T2GroupPod(hs[i], &G);
                if (G.ok != 1 || G.f.awake == 0) continue;
                ++awake;
                int ru = -1, ot = -1; const int here = T2RunsHere(G.platoon, &ru, &ot);   /* T-4 design (d): the kill takes only a group this game runs */
                if (here != 0) ++runHere;
                if (G.f.dead == 0 && G.canRefresh != 0 && G.sepType == coopt2::kNullItemType && G.f.uniqueAlive == 0 && G.f.player == 0 && G.f.carried == 0) { ++killable; if (here != 0) ++killableHere; }
            }
        s += std::string(type == 1 ? " residents=" : " patrols=") + N((long long)total) + " awake=" + N((long long)awake) + " killable=" + N((long long)killable) + " awakeRunHere=" + N((long long)runHere) + " killableRunHere=" + N((long long)killableHere)
             + (r != 1 ? " (step=" + N((long long)r) + ")" : std::string());
    }
    T2Line(s + " (TEST)");
}
/* TEST ONLY (`townres kill <town> <n> [res|pat] [regen|noregen] [all|leader]`; leader: DEV build, only the leader dies - n is not
   read - in a group with a living leader and one more living member, so the engine's own leader-death road decides it): in the first awake, whole, non-slave group of the
   chosen list (residents by default) that matches the recipe filter (regen: Platoon+0xD9 set, noregen: not set) and has no
   living unique, player or carried member, n living members die through the engine's own Character::declareDead 0x7A5660
   (StoreDeclareDeadPod - the platoonkill lever's path). Without `all` one member always stays alive (the leader when it can)
   and the group needs 3 or more original and 2 or more living; with `all` everyone dies, the leader last, and the engine's
   own Platoon::declareDead then keeps a regenerating group marked or takes any other out of the town's lists - the line
   says which (mark / dead after). MAIN THREAD, holder only (the caller). */
static void T2Kill(void* town, const std::string& tn, int spec)
{
    const int want = spec & kT2KillCountMask, type = (spec & kT2KillPat) != 0 ? 2 : 1, all = (spec & kT2KillAll) != 0 ? 1 : 0;
    const int leaderOnly = (spec & kT2KillLeader) != 0 ? 1 : 0;   /* T2333 (DEV TEST): only the leader dies, the others stay alive */
    unsigned char hs[kT2Nodes][kT2HandBytes]; int total = 0; float budget = 0.0f;
    const int r = T2NodesPod(town, type, hs, kT2Nodes, &total, &budget);
    if (r != 1) { T2Line("[TOWNS2] kill: town '" + tn + "' - its " + T2ListName(type) + " list could not be read (step=" + N((long long)r) + ") - nothing killed (TEST)"); return; }
    int awake = 0, notRun = 0;   /* the list's awake groups, said when nothing matched; T-4 design (d): matching groups this game does not run */
    for (int i = 0; i < total && i < kT2Nodes; ++i)
    {
        T2Grp G; T2GroupPod(hs[i], &G);
        if (G.ok == 1 && G.f.awake != 0) ++awake;
        if (G.ok != 1 || G.f.awake == 0 || G.f.dead != 0 || G.canRefresh == 0 || G.sepType != coopt2::kNullItemType || G.f.uniqueAlive != 0 || G.f.player != 0 || G.f.carried != 0) continue;
        if ((spec & kT2KillRegen) != 0 && G.f.regenerates == 0) continue;
        if ((spec & kT2KillNoRegen) != 0 && G.f.regenerates != 0) continue;
        if (leaderOnly != 0)
        {
            int leaderLiving = 0;
            for (int j = 0; j < G.nl; ++j) if (G.leader != 0 && G.live[j] == G.leader) leaderLiving = 1;
            if (leaderLiving == 0 || G.nl < 2) continue;
        }
        else if (all != 0 ? (G.nl < 1) : (G.orig < 3 || G.f.living < 2 || G.nl < 2)) continue;
        { int ru = -1, ot = -1; if (T2RunsHere(G.platoon, &ru, &ot) == 0) { ++notRun; ++g_t2KillNotRun; continue; } }   /* T-4 design (d): only a group this game runs - a copy is skipped and counted (its owner decides; the copy gate would refuse its deaths) */
        const std::string wid = T2Wid(G.platoon);   /* read before the kills, which can end the group */
        int k = want; if (leaderOnly != 0) k = 1; else if (all != 0) k = G.nl; else if (k > G.nl - 1) k = G.nl - 1;
        int killed = 0, faults = 0, refused = 0;   /* a kill counts only when the member reads dead after it */
        for (int pass = leaderOnly; pass < 2 && killed < k; ++pass)   /* pass 0: everyone but the leader; pass 1: the leader (leaderOnly: pass 1 only) */
            for (int j = 0; j < G.nl && killed < k; ++j)
            {
                const bool isLeader = (G.live[j] == G.leader);
                if ((pass == 0) == isLeader) continue;
                if (StoreDeclareDeadPod(G.live[j]) != 1) ++faults; else if (StoreIsDeadPod(G.live[j]) == 1) ++killed; else ++refused;
            }
        ++g_t2Kills; g_t2Killed += killed;
        T2Grp A; T2GroupPod(hs[i], &A);
        T2Line("[TOWNS2] kill: town '" + tn + "' " + T2ListName(type) + " " + N((long long)i) + " id=" + wid + " living=" + N((long long)G.f.living) + "/" + N((long long)G.orig)
               + " regenerates=" + N((long long)G.f.regenerates) + " -> killed " + N((long long)killed) + (leaderOnly != 0 ? " (the leader only)" : "")
               + (faults != 0 ? " faults=" + N((long long)faults) : std::string())
               + (refused != 0 ? " refused=" + N((long long)refused) + " (a copy - the owner decides)" : std::string())
               + " through Character::declareDead 0x7A5660; after: mark=" + (A.ok == 1 ? N((long long)A.mark) : std::string("?")) + " dead=" + (A.ok == 1 ? N((long long)A.f.dead) : std::string("?"))
               + " living=" + (A.ok == 1 ? N((long long)A.f.living) : std::string("?")) + " (TEST)");
        return;
    }
    T2Line("[TOWNS2] kill: town '" + tn + "' - no matching awake whole " + std::string(T2ListName(type)) + " group among " + N((long long)total) + " (awake " + N((long long)awake) + ")"
           + (notRun != 0 ? " notRunHere=" + N((long long)notRun) + " (matching groups whose people another game runs - skipped, their owner decides)" : std::string()) + " - nothing killed (TEST)");
}
/* The 5-day walk of one town: both lists read, the game's marker rule run on them, each pick queued or its refusal said.
   townDead: the town's own flag as its check-up read it. MAIN THREAD */
static void T2Walk(void* town, const std::string& tn, const float* tp, int nosight, bool forced, int townDead, const std::string& tid, int sx, int sy, TtTown* T)
{
    ++g_t2Walks;
    static unsigned char hr[kT2Nodes][kT2HandBytes], hp[kT2Nodes][kT2HandBytes];   /* main thread only */
    int nr = 0, np = 0; float br = 0.0f, bp = 0.0f;
    const int r1 = T2NodesPod(town, 1, hr, kT2Nodes, &nr, &br);
    const int r2 = (r1 == 1) ? T2NodesPod(town, 2, hp, kT2Nodes, &np, &bp) : 0;
    if (r1 != 1 || r2 != 1 || nr > kT2Nodes || np > kT2Nodes)
    {
        ++g_t2WalkFault;
        T2Line("[TOWNS2] town '" + tn + "' - its population lists could not be read whole (residents step=" + N((long long)r1) + " n=" + N((long long)nr) + ", patrols step=" + N((long long)r2) + " n=" + N((long long)np) + ") - not walked");
        if (T != 0) TtWalkAbort(*T, "listsUnread");   /* T-4: not walked - nothing written, tried again at the next check-up */
        return;
    }
    static coopt2::MarkIn mr[kT2Nodes], mp[kT2Nodes];
    static unsigned char kr[kT2Nodes], kp[kT2Nodes];
    T2Grp G;
    for (int k = 0; k < 2; ++k)
    {
        const int n = (k == 0) ? nr : np;
        for (int i = 0; i < n; ++i)
        {
            T2GroupPod(k == 0 ? hr[i] : hp[i], &G);
            coopt2::MarkIn& m = (k == 0) ? mr[i] : mp[i];
            std::memset(&m, 0, sizeof(m));
            if (G.ok == 0 || G.ok == 3)
            {
                ++g_t2Skip[kT2xFault]; ++g_t2WalkFault;
                T2Line("[TOWNS2] town '" + tn + "' - " + std::string(k == 0 ? "resident" : "patrol") + " " + N((long long)i) + " could not be read (step=" + N((long long)G.ok) + ") - the budget cannot be counted, not walked");
                if (T != 0) TtWalkAbort(*T, "groupUnread");   /* T-4: not walked - nothing written, tried again at the next check-up */
                return;
            }
            if (G.ok != 1) continue;   /* a handle that no longer resolves: the marker skips it too */
            m.counted = 1; m.whole = (G.sepType == coopt2::kNullItemType) ? 1 : 0; m.canRefresh = G.canRefresh != 0 ? 1 : 0;
            m.regenerates = G.f.regenerates; m.orig = G.orig; m.living = G.f.living;
        }
    }
    coopt2::MarkerPass(mr, nr, br, mp, np, bp, townDead, kr, kp);   /* townDead: the check-up's own read of the town */
    int livR = 0, livP = 0;
    for (int i = 0; i < nr; ++i) if (mr[i].counted != 0) livR += mr[i].living;
    for (int i = 0; i < np; ++i) if (mp[i].counted != 0) livP += mp[i].living;
    float plx[kT2Players], plz[kT2Players];
    const int npl = T2Players(plx, plz, kT2Players);
    const int peerSec = TtPeerInSector(sx, sy);   /* T-4: every player the game knows of - the local copies and the world server's player sectors */
    std::vector<std::string> owedSeen;   /* T-4 owed walk: the owed groups found in the town's lists */
    int picked = 0;
    for (int k = 0; k < 2; ++k)
    {
        const int n = (k == 0) ? nr : np;
        const std::string list = (k == 0) ? "resident" : "patrol";
        for (int i = 0; i < n; ++i)
        {
            const coopt2::MarkIn& m = (k == 0) ? mr[i] : mp[i];
            if (m.counted == 0) { ++g_t2Skip[kT2xGone]; continue; }
            ++g_t2Groups;
            const int byMarker = (k == 0) ? kr[i] : kp[i];
            T2GroupPod(k == 0 ? hr[i] : hp[i], &G);
            if (G.ok != 1) { ++g_t2Skip[G.ok == 2 ? kT2xGone : kT2xFault]; continue; }
            G.f.marked = (byMarker != 0 || G.mark == 1) ? 1 : 0;
            if (T != 0)
            {   /* T-4 design (d): a group whose people this game does not run is OWED - NOT RUN HERE: never marked, queued or ended as final */
                int ru = -1, ot = -1;
                if (T2RunsHere(G.platoon, &ru, &ot) == 0)
                {
                    ++g_t2NotRun;
                    const std::string nw = T2Wid(G.platoon);
                    const int st = (nw == "?" || !towntime::TtSidOk(nw)) ? coopt2::kNrLeave
                                 : coopt2::NotRunStepOf(towntime::TtOwedAt(T->k.r.marked, nw) >= 0 ? 1 : 0, towntime::TtOwedAt(T->k.r.owed, nw) >= 0 ? 1 : 0, T->w.period, G.f.marked);
                    if (st == coopt2::kNrKeepMarked) { owedSeen.push_back(nw); ++g_t2NotRunMarkedKept; TtEnd(*T, towntime::kTtEndRemarked, nw, 0); }
                    else if (st == coopt2::kNrOwe) { owedSeen.push_back(nw); ++g_t2NotRunOwed; TtEnd(*T, towntime::kTtEndOwe, nw, 0); }
                    if (st != coopt2::kNrLeave && T->said.insert(std::make_pair(nw + "|notRun", 1)).second)
                        T2Line(T2GroupLine(tn, list, i, nw, G.f.living, G.orig, std::string(st == coopt2::kNrKeepMarked ? "on the marked list" : G.f.marked != 0 ? "picked" : "on the owed list")
                               + "; owed - not run here (" + T2RunnerText(ru, ot) + "): not marked, not queued, not ended - a later check-up decides"));
                    continue;
                }
            }
            if (T != 0 && (T->w.period == 0 || !T->k.r.marked.empty()))
            {
                const std::string ow = T2Wid(G.platoon);
                if (towntime::TtOwedAt(T->k.r.marked, ow) >= 0)
                {   /* T-4 fold 3: a group on the MARKED list (an asleep pick given the mark, by this game or an earlier holder) */
                    owedSeen.push_back(ow);
                    if (G.f.awake != 0)
                    {   /* awake: the engine's wake consumed the mark (rebuilt or not) - it leaves the list */
                        TtEnd(*T, towntime::kTtEndWoke, ow, 0);
                        if (T->said.insert(std::make_pair(ow + "|woke", 1)).second) T2Line(T2GroupLine(tn, list, i, ow, G.f.living, G.orig, "awake - leaves the marked list (mark=" + N((long long)G.mark) + ")"));
                        continue;
                    }
                    G.f.held = T2AllHeld(&G, tp);
                    T2Recipe mrc; const int mrv = T2RecipeUnique(G.platoon, &mrc);
                    const int ma = coopt2::AsleepAct(G.f, mrc.step, mrc.uniq, mrv == 2 ? 1 : 0);
                    if (ma != coopt2::kQueue || G.f.marked == 0)
                    {
                        TtEnd(*T, towntime::kTtEndFinal, ow, 0);
                        T2Line(T2GroupLine(tn, list, i, ow, G.f.living, G.orig, "marked list: final skip (" + std::string(G.f.marked == 0 ? "no longer picked" : coopt2::VerdictName(ma)) + ") - leaves the list"));
                        continue;
                    }
                    if (G.mark != 1 && T2MarkPod(G.platoon) == 1)
                    {
                        ++g_ttRemarked;
                        if (T->said.insert(std::make_pair(ow + "|remark", 1)).second) T2Line(T2GroupLine(tn, list, i, ow, G.f.living, G.orig, "asleep, on the marked list - its mark re-applied (the engine rebuilds it at its own wake)"));
                    }
                    TtEnd(*T, towntime::kTtEndRemarked, ow, 0);
                    continue;
                }
                if (T->w.period == 0)
                {   /* T-4 owed walk: only the owed groups; an owed group the marker no longer picks has nothing to rebuild - it leaves the list */
                    if (towntime::TtOwedAt(T->k.r.owed, ow) < 0) continue;
                    owedSeen.push_back(ow);
                    if (G.f.marked == 0) { TtEnd(*T, towntime::kTtEndFinal, ow, 0); continue; }
                }
            }
            if (G.f.marked == 0) { ++g_t2Verdict[coopt2::kNotMarked]; continue; }
            ++picked; ++g_t2Picked; if (byMarker != 0) ++g_t2PickedMarker; else ++g_t2PickedEngine;
            const std::string wid = T2Wid(G.platoon);
            G.f.held = T2AllHeld(&G, tp);
            G.f.seen = T2Seen(npl, plx, plz, &G, peerSec);
            T2Recipe rc; const int rv = T2RecipeUnique(G.platoon, &rc);
            G.f.recipeUnique = (rv == 1) ? 1 : 0; G.f.subSquads = (rv == 2) ? 1 : 0;
            const int v = coopt2::GroupVerdict(G.f, nosight);
            ++g_t2Verdict[v];
            const std::string why = std::string(byMarker != 0 ? (G.orig - G.f.living > 0 && m.regenerates != 0 && k == 0 ? "picked by the marker rule (regenerates or 60%)" : "picked by the marker rule (60% within the budget)")
                                                              : "already marked by the engine (its leader died)");
            if (v != coopt2::kQueue)
            {
                std::string sayV = coopt2::VerdictName(v);
                if (T != 0)
                {
                    if (v == coopt2::kAsleep)
                    {   /* T-4 fold 2: an asleep pick gets the engine's own mark (coopt2::AsleepAct) - rebuilt at its own wake - or a final skip */
                        const int a = coopt2::AsleepAct(G.f, rc.step, rc.uniq, rv == 2 ? 1 : 0);
                        if (a == coopt2::kQueue && T2MarkPod(G.platoon) == 1) { TtEnd(*T, towntime::kTtEndMarked, wid, 0); ++g_ttAsleepMarked; sayV = "asleep - marked: the engine rebuilds it at its own wake; on the marked list"; }
                        else { TtEnd(*T, towntime::kTtEndFinal, wid, 0); sayV = std::string("asleep - final skip: ") + (a == coopt2::kQueue ? "the mark could not be written" : coopt2::VerdictName(a)); }
                    }
                    else { TtEnd(*T, coopt2::IsDeferral(v) != 0 ? towntime::kTtEndOwe : towntime::kTtEndFinal, wid, 0); if (coopt2::IsDeferral(v) != 0) sayV += " - owed"; }
                }
                if (T == 0 || T->said.insert(std::make_pair(wid + "|" + sayV, 1)).second)   /* a walk tried again does not say the same skip again */
                    T2Line(T2GroupLine(tn, list, i, wid, G.f.living, G.orig, why + "; skipped(" + sayV + (v == coopt2::kUniqueUnknown || v == coopt2::kSubSquads ? T2RecipeWhy(rc) : std::string()) + ")"));
                continue;
            }
            const unsigned char* hh = (k == 0) ? hr[i] : hp[i];
            bool dup = false;
            for (size_t q = 0; q < g_t2Queue.size(); ++q) if (T2SameHand(g_t2Queue[q].h, hh)) { dup = true; break; }
            if (dup) continue;
            if (g_t2Queue.size() >= kT2QueueCap) { ++g_t2Skip[kT2xQueueFull]; if (T != 0) TtEnd(*T, towntime::kTtEndOwe, wid, 0); if (T == 0 || T->said.insert(std::make_pair(wid + "|queueFull", 1)).second) T2Line(T2GroupLine(tn, list, i, wid, G.f.living, G.orig, why + "; skipped(queueFull" + std::string(T != 0 ? " - owed" : "") + ")")); continue; }
            T2Q q;
            std::memcpy(q.h, hh, kT2HandBytes);
            q.town = tn; q.list = list; q.wid = wid; q.idx = i; q.orig = G.orig; q.living = G.f.living; q.nosight = nosight; q.at = ::GetTickCount();
            q.tid = (T != 0) ? tid : std::string(); q.sx = sx; q.sy = sy; q.tx = tp[0]; q.tz = tp[2];
            g_t2Queue.push_back(q); ++g_t2Queued;
            if (T != 0) towntime::TtWalkQueued(&T->w);   /* T-4: the walk ends when this group is committed or skipped (Towns2Act) */
            T2Line(T2GroupLine(tn, list, i, wid, G.f.living, G.orig, why + "; queued" + (nosight != 0 ? " (TEST nosight: the sight rule is ignored for this group)" : "")));
        }
    }
    if (T != 0 && T->w.period == 0)   /* T-4 owed walk: an owed group no longer in the town's lists leaves the owed list */
        for (size_t o = 0; o < T->k.r.owed.size(); ++o) if (towntime::TtOwedAt(owedSeen, T->k.r.owed[o]) < 0) TtEnd(*T, towntime::kTtEndFinal, T->k.r.owed[o], 0);
    if (T != 0)   /* T-4 fold 3: a marked group no longer in the town's lists leaves the marked list */
        for (size_t o = 0; o < T->k.r.marked.size(); ++o) if (towntime::TtOwedAt(owedSeen, T->k.r.marked[o]) < 0) TtEnd(*T, towntime::kTtEndFinal, T->k.r.marked[o], 0);
    if (forced || (picked != 0 && (T == 0 || T->said.insert(std::make_pair("walked|" + N((long long)picked) + "|" + N((long long)T->w.period), 1)).second)))   /* T-4: a walk tried again says the same walk once */
        T2Line("[TOWNS2] town '" + tn + "' walked" + std::string(forced ? (nosight != 0 ? " (townres now nosight)" : " (townres now)") : "") + " residents=" + N((long long)nr) + " patrols=" + N((long long)np)
               + " budget[residents,patrols]=" + N((long long)br) + "," + N((long long)bp) + " living[residents,patrols]=" + N((long long)livR) + "," + N((long long)livP) + " picked=" + N((long long)picked) + " players=" + N((long long)npl));
}
/* The 0x92BE50 post-hook's second check (beside RefillCheck): holder only, zone live, every 5 in-game days per town. */
static void Towns2Check(void* town)
{
    if (town == 0 || !g_t2Hooked) return;   /* no act hook = nothing may be queued */
    if (::GetCurrentThreadId() != g_mainThread) { ++g_t2OffThread; return; }
    char sid[128];
    if (TownSidPod(town, sid, 128) == 0 || !coopbar::BarSidOk(sid)) return;
    const std::string key(sid);
    int townActive = 0, townDead = 0;
    const int flagsOk = T2TownFlagsPod(town, &townActive, &townDead);
    if (flagsOk != 0 && townActive == 0) g_t2GenOut[key] = coop::WorldStateGeneration();   /* out of loaded range: the version is chosen again when it comes back */
    float tp[3] = { 0, 0, 0 };
    if (TownPosPod(town, tp) == 0) return;
    char nm[96]; if (RcTownNamePod(town, nm, 96) == 0) std::strcpy(nm, "?");
    const std::string tn = RfStr(nm);
    const Sector tsec = SectorOf(tp[0], tp[2]);
    const std::string tid = towntime::MakeTownTimeId(tsec.x, tsec.y, key);   /* T-4: the town's clock record */
    std::map<std::string, int>::iterator fi = T2Find(g_t2Forced, key, nm);
    std::map<std::string, int>::iterator ki = T2Find(g_t2Kill, key, nm);
    std::map<std::string, int>::iterator si = T2Find(g_t2Show, key, nm);
    const int held = T2HeldHere(tp[0], tp[2]);
    if (held != 1)
    {
        { const std::map<std::string, TtTown>::iterator ti = g_tt.find(tid); if (ti != g_tt.end()) ti->second.holding = 0; }   /* T-4: the hold ends; the clock stays the record's */
        ++g_t2Skip[kT2xNotHolder];   /* a check-up of a town this game does not hold with its zone live */
        if (fi != g_t2Forced.end() || ki != g_t2Kill.end() || si != g_t2Show.end())
            T2ForcedSkip(key, tn, held == -2 ? std::string("its zone is not live on this game - only the game that holds it acts")
                                             : "this game does not hold its zone (held=" + N((long long)held) + ") - the holder acts");
        return;
    }
    ++g_t2Checks;
    if (si != g_t2Show.end()) { g_t2Show.erase(si); T2Show(town, tn); }
    if (ki != g_t2Kill.end()) { const int spec = ki->second; g_t2Kill.erase(ki); T2Kill(town, tn, spec); }
    const double now = TtNow();   /* T-4 fold 2 D: the shop record's clock read (the engine's, kept in step with the world server's CLOCK) */
    if (now < 0.0) { ++g_t2NoClock; return; }
    const bool forced = (fi != g_t2Forced.end());
    const int nosight = forced ? fi->second : 0;
    /* T-4: THE CLOCK IS THE TOWN'S RECORD (TtTown above). This game reads it now that it holds the town. */
    if (tid.empty()) { ++g_ttNoId; return; }
    TtTown& T = g_tt[tid];
    T.pos[0] = tp[0]; T.pos[1] = tp[1]; T.pos[2] = tp[2];
    T.holding = 1;
    if (T.w.active != 0) { ++g_ttPendingWait; return; }   /* a walk's queued groups are not all committed yet: its end decides the clock */
    /* RECORDS FIRST (T-1279): the clock is judged only once the world server's records of the town's area are all in - the feed's
       AREA_DONE for this area (or the whole snapshot's), which the drain applies behind the records sent before it; reset at every
       load, quit to menu and new link. A record written after it reaches this game as a live forward and wins when newer. */
    if (StoreAreaDoneXY(tsec.x, tsec.y, StoreSnapshotApplied() != 0 ? 1 : 0, kAreaGateTown) == 0) { ++g_ttRecordsWait; return; }
    const int step = towntime::TtClockStep(T.k.have, T.k.r, now, forced ? 1 : 0, g_ttPeriodHours);
    if (step == towntime::kTtSeed) { TtWriteNext(tid, T, now, 0, 1, std::vector<std::string>(), std::vector<std::string>(), "town '" + tn + "' first held with no record: due = " + TtPeriodText()); return; }
    if (step == towntime::kTtClockBack) { ++g_ttClockBack; TtWriteNext(tid, T, now, 0, 1, T.k.r.owed, T.k.r.marked, "town '" + tn + "' due " + TtHours(T.k.r.due) + " is more than " + TtHours(g_ttPeriodHours) + " h after now " + TtHours(now)
                                                + (g_ttPeriodHours != towntime::kTtPeriodHours ? " (more than one period ahead: the TEST-ONLY period was shortened, or the world's clock went back)" : " (the world's clock went back)") + ": due = " + TtPeriodText()); return; }
    if (step != towntime::kTtDue && step != towntime::kTtOwed) return;
    const int period = (step == towntime::kTtDue) ? 1 : 0;   /* 1 the period walk at due; 0 the owed walk */
    if (period != 0) { ++g_t2Due; if (forced) { g_t2Forced.erase(fi); g_t2WhyAt.erase(key); } }
    else ++g_ttOwedWalks;
    if (flagsOk == 0)
    {
        ++g_t2TownDead; ++g_ttNotWalked; T.why = "flagsUnread";
        if (T.said.insert(std::make_pair(std::string("flagsUnread"), 1)).second) T2Line("[TOWNS2] town '" + tn + "' - its flags could not be read; not walked (tried again at the next check-up)");
        return;
    }
    /* T-4 design (d): THE 'DEAD' VERDICT IS THE TOWN'S LIVING RESIDENT GROUPS as this game reads them (own groups and copies - the list
       the walk reads), not the population manager's byte alone: T2323 saw the byte set by the engine's own check-up on a game whose
       resident list was empty for a moment, and never cleared. A town with a living resident group is not dead whatever the byte says;
       a town with none read here gets no verdict this check-up - not walked, the due not moved, nothing ended. From here on townDead
       is that verdict (1 = dead), not the byte (byteDead). */
    const int byteDead = townDead;
    int tvRead = 0, tvN = 0, tvLiving = 0, tvUnread = 0;
    T2ResidentsLiving(town, &tvRead, &tvN, &tvLiving, &tvUnread);
    const int tv = coopt2::TownVerdictOf(tvRead, tvN, tvLiving, tvUnread, byteDead);
    if (coopt2::TownByteDisagrees(tvRead, tvN, tvLiving, tvUnread, byteDead) != 0)
    {
        ++g_t2ByteDisagree;
        if (g_t2ByteSaid.insert(key).second)
        {
            ++g_t2ByteDisagreeTowns;
            T2Line("[TOWNS2] town '" + tn + "' - its population manager's dead byte reads " + N((long long)byteDead) + " but " + N((long long)tvLiving) + " of its " + N((long long)tvN)
                   + " resident group(s) read here are living: the verdict is the living groups' (" + coopt2::TownVerdictName(tv) + "); said once per town, counted as byteDisagree on the REPORT");
        }
    }
    if (tv == coopt2::kTvNoResidents || tv == coopt2::kTvUnread)
    {
        ++g_t2NoVerdict; ++g_ttNotWalked; T.why = coopt2::TownVerdictName(tv);
        if (T.said.insert(std::make_pair(std::string("noVerdict"), 1)).second)
            T2Line("[TOWNS2] town '" + tn + "' - " + (tv == coopt2::kTvNoResidents ? std::string("no resident group read on this game while its population manager's dead byte is set (the byte may be another game's copies withdrawn)") : std::string("its resident list could not be read whole"))
                   + " (residents=" + N((long long)tvN) + " unread=" + N((long long)tvUnread) + ", dead byte " + N((long long)byteDead) + ") - no verdict this check-up: not walked, the due not moved, nothing ended (tried again at the next check-up)");
        return;
    }
    townDead = (tv == coopt2::kTvDead) ? 1 : 0;
    towntime::TtWalkBegin(&T.w, period, now);
    if (townDead != 0)
    {
        ++g_t2TownDead;
        if (T.said.insert(std::make_pair(std::string("townDead"), 1)).second)
            T2Line("[TOWNS2] town '" + tn + "' is dead (" + N((long long)tvN) + " resident group(s) read here, none living, and its population manager says so) - the game's marker never runs for it; not walked");
        /* nothing is rebuilt in a dead town - fold 1 (LOW-2): but only ids this game runs end as final (coopt2::DeadTownEndsFinal); patrol ids,
           not-run ids and ids not read in the resident list stay on their lists (owed stays owed, marked stays marked) */
        std::map<std::string, int> runIds; T2ResidentRunHere(town, &runIds);
        int keptHere = 0;
        for (int l = 0; l < 2; ++l)
        {
            const std::vector<std::string>& ls = (l == 0) ? T.k.r.owed : T.k.r.marked;
            for (size_t o = 0; o < ls.size(); ++o)
            {
                const std::map<std::string, int>::const_iterator ri = runIds.find(ls[o]);
                if (coopt2::DeadTownEndsFinal(ri != runIds.end() ? 1 : 0, (ri != runIds.end() && ri->second != 0) ? 1 : 0) != 0) TtEnd(T, towntime::kTtEndFinal, ls[o], 0);
                else { ++keptHere; ++g_t2DeadKept; }
            }
        }
        if (keptHere > 0 && T.said.insert(std::make_pair(std::string("deadKept"), 1)).second)
            T2Line("[TOWNS2] town '" + tn + "' is dead here, but " + N((long long)keptHere) + " owed / marked id(s) are not resident groups this game runs (patrols, groups another game runs, or not read here) - kept on their lists, not ended as final (counted deadKept on the REPORT)");
        TtWalkMaybeEnd(tid, T);
        return;
    }
    std::map<std::string, long long>::const_iterator gi = g_t2GenOut.find(key);
    const long long genOut = (gi == g_t2GenOut.end()) ? g_t2GenWorld : gi->second;
    const int hasVersions = T2TownHasVersionsPod(town);
    /* T-640 D1: the engine's own version test, read-only, for each other version (coop::TownVerAskOthers); the world-wide named-character
       counter decides only when the test could not run (coopt2::VersionAskWait) */
    int vaTested = 0, vaWould = 0; const char* vaWhy = "";
    const int va = (hasVersions != 0) ? coop::TownVerAskOthers(town, &vaTested, &vaWould, &vaWhy) : coopt2::kVaNone;
    const int vaWait = coopt2::VersionAskWait(hasVersions, va, coop::WorldStateGeneration(), genOut);
    if (hasVersions != 0)
    {
        ++g_t2VaAsked;
        if (va == coopt2::kVaApplies) ++g_t2VaWould; else if (va == coopt2::kVaUnread) ++g_t2VaFault;
        if (vaWait == 0) ++g_t2VaWalked;
        if (g_t2VaLines < kT2VaLineCap)
        {
            ++g_t2VaLines;
            T2Line("[TOWNS2] town '" + tn + "' versionAsk: " + (va == coopt2::kVaUnread
                       ? ("the engine's version test could not run (" + std::string(vaWhy) + ") - the named-character generation decides (" + N(genOut) + " -> " + N(coop::WorldStateGeneration()) + ")")
                       : (vaWhy[0] != 0 ? std::string(vaWhy) : ("the engine's version test: " + N((long long)vaWould) + " of " + N((long long)vaTested) + " other version(s) would apply now")))
                   + " -> " + (vaWait != 0 ? "waits" : "walks") + (g_t2VaLines == kT2VaLineCap ? " (versionAsk line cap reached - counters only from here)" : ""));
        }
    }
    if (vaWait != 0)
    {
        ++g_t2VersionWait;
        TtWalkAbort(T, "versionWait");   /* not walked: nothing written; it ends when the town is seen out of loaded range (g_t2GenOut) */
        if (T.said.insert(std::make_pair(std::string("versionWait"), 1)).second)
            T2Line("[TOWNS2] town '" + tn + "' has other versions (override town=" + N((long long)hasVersions) + ") and " + (va == coopt2::kVaApplies
                       ? ("another version would apply at its next load (" + (vaWhy[0] != 0 ? std::string(vaWhy) : std::string("the engine's own version test")) + ")")
                       : ("a named character's state changed since it came into range (generation " + N(genOut) + " -> " + N(coop::WorldStateGeneration()) + "; the version test could not run)"))
                   + " - the game chooses its version again first; not walked until it has been out of range");
        return;
    }
    T2Walk(town, tn, tp, nosight, forced, townDead, tid, tsec.x, tsec.y, &T);
    TtWalkMaybeEnd(tid, T);   /* T-4: nothing queued -> the walk ends here; else at its last group's commitment (Towns2Act) */
}
/* T-1341 design (a) (owner 1614 a): THE GAME THAT RUNS A TOWN'S PEOPLE CLEARS THE ENGINE'S WRONG 'DEAD' MARK. The population
   manager's byte +8 (Town+0xE0 -> +8) is set to 1 only by 0x926570 and never cleared by the engine; once set, the engine's own
   check-up exits early and the town is never judged again (its rebuild, refill and wake marker stop). T2323 (Confirmed): the engine
   set it on B while B's resident list was empty for a moment (A's copies withdrawn), and it stayed set after B took the people over.
   Rule (coopt2::DeadMarkStepOf): byte set, this game holds the area, at least one resident group answers T2RunsHere = 1 (a group
   this game runs, or one no runner is known for - no runner slot, no world-server note, no list hold: townrebuild.h RunsHere), and
   at least one resident group - its own or a copy - is intact by the facts the engine's own intact test 0x7ABC10 uses
   (coopt2::GroupIntact) -> one SEH-guarded write clears the byte. A truly dead town (no intact resident group) is never cleared.
   fold 1 (review MED): the engine's test is NOT CALLED - on an awake group 0x7ABC10 calls 0x7A5040, which writes +0x100 and can call
   declareDead 0x7964F0 while the byte is still set (losing the keep of a regrowing group). The facts are read only.
   TOWNS ONLY: this runs from the Town::periodicTick 0x92BE50 post-hook, which only towns reach; nests share the byte but tick
   through 0x926540 and never come here - there is no nest code. MAIN THREAD. */
/* The asleep group's cached intact byte Platoon+0x100 (what 0x7ABC10 returns for a group with no ActivePlatoon +0x1D8), read only:
   1 / 0, -1 = a fault (counted as not intact) */
static int T1341CachedIntactPod(void* platoon)
{
    if (platoon == 0) return -1;
    __try { return *((const unsigned char*)platoon + 0x100) != 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* The one write: the population manager's byte +8 back to 0. 1 written, 0 no manager or a fault. */
static int T1341ClearPod(void* town)
{
    __try
    {
        char* mgr = *(char* const*)((const char*)town + 0xE0);
        if (mgr == 0) return 0;
        *(volatile unsigned char*)(mgr + 8) = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The town's resident groups by the facts T-1341 judges (also the town population record's death read, TpEvent): groups read,
   groups run here (T2RunsHere), intact ones among those run here / the rest (coopt2::GroupIntact), unreadable groups or cached bytes,
   groups declared dead (Platoon+0x1F0, the fact the engine's group test 0x7AC7B0 reads first) and hands that no longer resolve.
   1 = the list was read. MAIN THREAD. */
static int T1341ResidentFacts(void* town, int* groupsOut, int* runsOut, int* intactOwnOut, int* intactCopyOut, int* faultsOut, int* declaredOut, int* goneOut)
{
    static unsigned char hs[kT2Nodes][kT2HandBytes];   /* main thread only */
    int total = 0; float budget = 0.0f;
    if (T2NodesPod(town, 1, hs, kT2Nodes, &total, &budget) != 1) return 0;
    int runs = 0, intactOwn = 0, intactCopy = 0, groups = 0, faults = 0;   /* faults: groups or cached bytes unreadable - not intact */
    int declared = 0, gone = 0;
    T2Grp G;
    for (int i = 0; i < total && i < kT2Nodes; ++i)
    {
        T2GroupPod(hs[i], &G);
        if (G.ok == 2) { ++gone; continue; }   /* a hand that no longer resolves: not a group */
        if (G.ok != 1) { ++faults; continue; }   /* an unreadable group is not intact */
        ++groups;
        if (G.f.dead != 0) ++declared;
        int ru = -1, ot = -1;
        const int here = T2RunsHere(G.platoon, &ru, &ot);
        if (here != 0) ++runs;
        /* T2GroupPod: G.f.dead = Platoon+0x1F0; G.f.awake = ActivePlatoon +0x1D8 present with its +0xF0 set; awake, G.f.living = the
           members not hasDied(); asleep the cached +0x100 below (not G.f.living, which is the stored +0xA0 count) */
        const int cached = (G.f.awake == 0 && G.f.dead == 0) ? T1341CachedIntactPod(G.platoon) : 0;
        if (cached < 0) { ++faults; continue; }
        if (coopt2::GroupIntact(G.f.dead, G.f.awake, G.f.living, cached) != 0) { if (here != 0) ++intactOwn; else ++intactCopy; }
    }
    *groupsOut = groups; *runsOut = runs; *intactOwnOut = intactOwn; *intactCopyOut = intactCopy; *faultsOut = faults; *declaredOut = declared; *goneOut = gone;
    return 1;
}
static void T1341DeadMarkCheck(void* town)
{
    if (town == 0) return;
    if (::GetCurrentThreadId() != g_mainThread) return;
    int townActive = 0, byteDead = 0;
    if (T2TownFlagsPod(town, &townActive, &byteDead) == 0 || byteDead == 0) return;   /* the usual case: nothing to do */
    char sid[128];
    if (TownSidPod(town, sid, 128) == 0 || !coopbar::BarSidOk(sid)) return;
    const std::string key(sid);
    const int cleared = (g_t2DeadClearedTowns.find(key) != g_t2DeadClearedTowns.end()) ? 1 : 0;
    float tp[3] = { 0, 0, 0 };
    if (TownPosPod(town, tp) == 0) return;
    char nm[96]; if (RcTownNamePod(town, nm, 96) == 0) std::strcpy(nm, "?");
    const std::string tn = RfStr(nm);
    if (coopt2::DeadMarkReSet(byteDead, cleared) != 0)
    {
        ++g_t2DeadReSet; g_t2DeadClearedTowns.erase(key);   /* counted once per re-set; a later clear arms the watch again */
        T2Line("[TOWNS2] dead mark RE-SET town=" + tn + " - the engine set its population manager's dead byte again after this game cleared it (counted deadReSet on the REPORT)");
    }
    const int held = (T2HeldHere(tp[0], tp[2]) == 1) ? 1 : 0;
    int runs = 0, intactOwn = 0, intactCopy = 0, groups = 0, faults = 0;   /* faults: groups or cached bytes unreadable - not intact */
    int declared = 0, gone = 0;
    const int listRead = (held != 0) ? T1341ResidentFacts(town, &groups, &runs, &intactOwn, &intactCopy, &faults, &declared, &gone) : 0;
    const int step = coopt2::DeadMarkStepOf(byteDead, listRead, held, runs, intactOwn, intactCopy);
    if (step == coopt2::kDmRunsNone) ++g_t2DeadRunsNone;
    if (step == coopt2::kDmNoIntact) ++g_t2DeadNoIntact;
    if (step != coopt2::kDmClear) return;
    if (T1341ClearPod(town) == 0) { ++g_t2DeadClearFault; return; }
    ++g_t2DeadCleared; g_t2DeadClearedTowns.insert(key);
    T2Line("[TOWNS2] dead mark CLEARED town=" + tn + " intact=" + N((long long)intactOwn) + "/" + N((long long)intactCopy) + " (own/copy) groups=" + N((long long)groups)
           + " runHere=" + N((long long)runs) + " unreadable=" + N((long long)faults) + " - this game holds the town and runs (or no game is known to run) a resident group; the engine's own check-up judges it again from now on");
}
/* T-1590 (design A, F2530): A TOWN'S OR NEST'S POPULATION STATE IS ONE WORLD-SERVER RECORD, townpop.<sx>.<sy>.<sid> (src/common/
   townpop.h). MAIN THREAD. One row per record id: what this game knows of the record (townpop::TpKeep - the last record the world
   server accepted apart from this game's write in flight) and what it last laid on the town (townpop::TpLaid). Every step waits for
   the world server's records of the town's area (StoreAreaDoneXY - records first); then, at each ENGINE EVENT (the town's check-up,
   the resident step 0x57F820, the artifact hand-out 0x931A90 - no timer of its own):
   - LAY, on every game: the accepted record is laid over the town's own values whenever it is not yet on this town object (a new
     load - the table is emptied with the world - or a newer record), never while this game's own write is in flight or newer than
     the record (review HIGH 1); the engine's growth stamps are left alone (review LOW 7); a non-holder lays again right after the
     resident step (it raised group 1's cap and target, dec68_57f820:199-200). The world server's record always wins; the save is
     the backup while it holds no record. A linked game holds the artifact hand-out until the area's records are in (review MED 3).
   - WRITE, on the area's holder only (T2HeldHere, the holder test towns2 and the town clock use): the first record when none is
     stored, then only when a whole person, a cap, the dead / started marks, the hour of death or the artifact state changed
     (townpop::TpChanged); never while a write is in flight. The engine's town death 0x927440 has no hook: a death is read at the
     town's next check-up, which follows the engine's own (detour_townPeriodic).
   The keeper (Town+0xE0): its own group getter at vtable +8 (1 / 2, as the loader 0x8FB2C0 and 0x57F820 call it); a group's growth
   stamp +0x0 (double), cap +0x8 (int), target +0xC (float, 0x8F4C20); dead +8, started +9 (0x8FB2C0, 0x927440). The town: the hour of
   death +0x140 (double, 0x92F010), the artifact list's count +0x238 (0 once handed out - 0x931A90 empties it so). */
struct TpTown
{
    townpop::TpKeep k;     /* the accepted record, the working record, the write in flight, the refusal floor */
    townpop::TpLaid laid;  /* the record last laid on (or written from) which town object - emptied with the world (Towns2Teardown) */
    int deadKeptSaid;      /* T3397: the line for a set dead byte not written as a death, said since the last death decision that took the byte */
    TpTown() : deadKeptSaid(0) {}
};
std::map<std::string, TpTown> g_tp;   /* MAIN THREAD: by record id; emptied with the world (Towns2Teardown, review HIGH 2) */
std::map<std::string, const void*> g_tpArtHeld;   /* MAIN THREAD: review MED 3 - by record id, the town whose artifact hand-out is held until its area's records are in */
long long g_tpArrived = 0, g_tpTaken = 0, g_tpOlder = 0, g_tpBad = 0, g_tpLaid = 0, g_tpLayFault = 0, g_tpReadFault = 0, g_tpWritten = 0, g_tpNotSent = 0,
          g_tpRefused = 0, g_tpEchoed = 0, g_tpLinkGaveUp = 0, g_tpArtSkipped = 0, g_tpArtHolds = 0, g_tpArtAgain = 0, g_tpArtAgainFault = 0, g_tpArtMoved = 0,
          g_tpDeadKept = 0;
static std::string TpValsText(const townpop::TpVals& v)
{
    char b[200];
    _snprintf(b, sizeof b - 1, "pop=%.2f/%d pop2=%.2f/%d dead=%d started=%d tod=%.2f artifactsOut=%d", v.pop, v.popd, v.pop2, v.popd2, v.dead, v.started, v.tod, v.artifactsOut);
    b[sizeof b - 1] = 0;
    return std::string(b);
}
typedef char* (*TpGroupFn)(void* keeper, int which);   /* the keeper's own group getter, vtable +8 */
/* The keeper and its two groups, as the engine's own loader reaches them. 1 = all three read. */
static int TpGroupsPod(void* town, char** mgr, char** g1, char** g2)
{
    __try
    {
        char* const m = *(char* const*)((const char*)town + 0xE0);
        if (m == 0) return 0;
        const TpGroupFn f = (TpGroupFn)((*(void* const* const*)m)[1]);
        if (f == 0) return 0;
        char* const a = f(m, 1);
        char* const b = f(m, 2);
        if (a == 0 || b == 0) return 0;
        *mgr = m; *g1 = a; *g2 = b;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The town's values the record carries. 1 = read. */
static int TpReadPod(void* town, townpop::TpVals* v)
{
    char* m = 0; char* a = 0; char* b = 0;
    if (town == 0 || TpGroupsPod(town, &m, &a, &b) == 0) return 0;
    __try
    {
        v->pop = *(const float*)(a + 0xC); v->popd = *(const int*)(a + 0x8);
        v->pop2 = *(const float*)(b + 0xC); v->popd2 = *(const int*)(b + 0x8);
        v->dead = (*(const unsigned char*)(m + 8) != 0) ? 1 : 0;
        v->started = (*(const unsigned char*)(m + 9) != 0) ? 1 : 0;
        v->tod = *(const double*)((const char*)town + 0x140);
        v->artifactsOut = (*(const unsigned long long*)((const char*)town + 0x238) == 0) ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The artifact list emptied as the engine's hand-out empties it (0x931A90: the count +0x238 = 0). 1 = written. */
static int TpArtifactsEmptyPod(void* town)
{
    __try { *(unsigned long long*)((char*)town + 0x238) = 0; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The record's values laid over the town's. The engine's growth stamps are left as they are (review LOW 7): the growth time it has
   counted is kept. 1 = laid. */
static int TpLayPod(void* town, const townpop::TpVals& v)
{
    char* m = 0; char* a = 0; char* b = 0;
    if (town == 0 || TpGroupsPod(town, &m, &a, &b) == 0) return 0;
    __try
    {
        *(float*)(a + 0xC) = v.pop; *(int*)(a + 0x8) = v.popd;
        *(float*)(b + 0xC) = v.pop2; *(int*)(b + 0x8) = v.popd2;
        *(unsigned char*)(m + 8) = (unsigned char)(v.dead != 0 ? 1 : 0);
        *(unsigned char*)(m + 9) = (unsigned char)(v.started != 0 ? 1 : 0);
        *(double*)((char*)town + 0x140) = v.tod;
        if (v.artifactsOut != 0) *(unsigned long long*)((char*)town + 0x238) = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* review MED 3: a held artifact hand-out asked again through items.cpp's own hook (it decides run or skip now), in a crash guard */
static int TpArtAgainPod(void* town)
{
    __try { coop::ItemsArtifactsAgain(town); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The town's record id, position and area square, and whether the world server's records of that area are in. 1 = an id. */
static int TpIdOf(void* town, std::string* tid, std::string* sid, float* tp, int* sx, int* sy, int* recordsIn)
{
    char s[128];
    if (town == 0 || TownSidPod(town, s, 128) == 0 || !coopbar::BarSidOk(s)) return 0;
    if (TownPosPod(town, tp) == 0) return 0;
    const Sector sc = SectorOf(tp[0], tp[2]);
    *tid = townpop::MakeTownPopId(sc.x, sc.y, s);
    if (tid->empty()) return 0;
    *sid = s; *sx = sc.x; *sy = sc.y;
    *recordsIn = (StoreAreaDoneXY(sc.x, sc.y, StoreSnapshotApplied() != 0 ? 1 : 0, kAreaGateTown) != 0) ? 1 : 0;
    return 1;
}
/* TEST-ONLY lever `townpop drop` (TownPopLeverImpl): armed with this game's player position; the next check-up of a town this game
   holds within 4000 units lowers group 1's target and cap by one whole person, once (a change no save taken before it holds - T3404's
   CRASH leg). MAIN THREAD. */
int g_tpDropArmed = 0; float g_tpDropPos[3] = { 0, 0, 0 };
static int TpDropPod(void* town, float* pop, int* popd)
{
    char* m = 0; char* a = 0; char* b = 0;
    if (town == 0 || TpGroupsPod(town, &m, &a, &b) == 0) return 0;
    __try
    {
        *pop = *(const float*)(a + 0xC); *popd = *(const int*)(a + 0x8);
        if (*popd < 1 || *pop < 1.0f) return 0;
        *(float*)(a + 0xC) = *pop - 1.0f; *(int*)(a + 0x8) = *popd - 1;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
enum { kTpEvCheck = 0, kTpEvResidents = 1, kTpEvArtifacts = 2 };
/* One engine event at a town: lay the accepted record when it is not on the town yet; else, on the holder, write a change. */
static void TpEvent(void* town, int kind)
{
    if (town == 0 || !g_on || RoleIsSingle()) return;
    if (::GetCurrentThreadId() != g_mainThread) return;
    std::string tid, sid; float tp[3] = { 0, 0, 0 }; int sx = 0, sy = 0, recordsIn = 0;
    if (TpIdOf(town, &tid, &sid, tp, &sx, &sy, &recordsIn) == 0) return;
    if (kind == kTpEvCheck)
    {   /* review MED 3 / re-check fold: a held hand-out is asked again at the town's check-up once this area's records are in or the
           link is lost (then the engine's own hand-out, as an unlinked game's) - with the town object this check-up has (a replaced
           object carries the hold); MAIN THREAD, as its usual caller 0x9370D0 (chooseResidents <- loadPhase2 <- updateMainThread) */
        const std::map<std::string, const void*>::iterator h = g_tpArtHeld.find(tid);
        if (h != g_tpArtHeld.end())
        {
            if (townpop::TpArtHeldAskNow(StoreLinkIsUp() ? 1 : 0, recordsIn) != 0)
            {
                if (h->second != town) ++g_tpArtMoved;
                g_tpArtHeld.erase(h);
                ++g_tpArtAgain;
                if (TpArtAgainPod(town) == 0) ++g_tpArtAgainFault;
            }
            else if (h->second != town) { h->second = town; ++g_tpArtMoved; }   /* the hold moves to the object the engine checks now */
        }
        StoreGiveOwedHomeTowns(tid, town);   /* T-1590 piece 2 (b): the squads owed this town as their home town (hometownrec.h) */
    }
    TownPriceEvent(town, sx, sy, sid, tp, recordsIn);   /* the town's price record, at the same event and with the same area square (items.cpp) */
    if (recordsIn == 0) return;   /* records first */
    TpTown& T = g_tp[tid];
    const int held = (T2HeldHere(tp[0], tp[2]) == 1) ? 1 : 0;
    const int force = (kind == kTpEvResidents && held == 0) ? 1 : 0;
    if (townpop::TpLayDecide(T.k, T.laid, town, recordsIn, force) != 0)
    {
        if (TpLayPod(town, T.k.acc.v) == 0) { ++g_tpLayFault; return; }
        ++g_tpLaid;
        T.laid.town = town; T.laid.gen = T.k.acc.generation; T.laid.writer = T.k.acc.writerSlot;
        T2Line("[TOWNPOP] laid " + tid + " gen=" + N((long long)T.k.acc.generation) + " writer=" + N((long long)T.k.acc.writerSlot) + " " + TpValsText(T.k.acc.v)
               + (held != 0 ? " (holder)" : "") + (force != 0 ? " (again after the resident step)" : "") + " - the world's record over this save's values");
        return;   /* the town now holds the record's values: nothing to write */
    }
    if (held == 0) return;   /* only the holder writes */
    if (g_tpDropArmed != 0 && kind == kTpEvCheck)
    {
        const float dx = tp[0] - g_tpDropPos[0], dz = tp[2] - g_tpDropPos[2];
        float was = 0.0f; int wasd = 0;
        if (dx * dx + dz * dz <= 4000.0f * 4000.0f)
        {
            g_tpDropArmed = 0;
            const int ok = TpDropPod(town, &was, &wasd);
            T2Line("[TOWNPOP] TEST-ONLY townpop drop " + tid + (ok != 0 ? " group 1 pop " + N((long long)was) + "/" + N((long long)wasd) + " -> " + N((long long)(was - 1.0f)) + "/" + N((long long)(wasd - 1))
                                                                       : std::string(" not done (unreadable, or below one person)")));
        }
    }
    townpop::TpVals v;
    if (TpReadPod(town, &v) == 0) { ++g_tpReadFault; return; }
    /* T3397 (review fold): a set dead byte is written as a death only when every listed resident group is declared dead
       (townpop::TpDeadToWrite, read live now); otherwise the record's value is kept and the other values are still written */
    if (v.dead != 0)
    {
        int groups = 0, runs = 0, intactOwn = 0, intactCopy = 0, faults = 0, declared = 0, gone = 0;
        const int factsRead = T1341ResidentFacts(town, &groups, &runs, &intactOwn, &intactCopy, &faults, &declared, &gone);
        const int dd = townpop::TpDeadToWrite(v.dead, T.k.have, T.k.r.v.dead, factsRead, groups, declared, faults + gone);
        if (dd != 1)
        {
            ++g_tpDeadKept;
            if (T.deadKeptSaid == 0)
            {
                T.deadKeptSaid = 1;
                T2Line("[TOWNPOP] dead mark " + tid + " not a death seen here (groups=" + N((long long)groups) + " declaredDead=" + N((long long)declared)
                       + " runHere=" + N((long long)runs) + " intact=" + N((long long)intactOwn) + "/" + N((long long)intactCopy) + " unreadable=" + N((long long)faults)
                       + " gone=" + N((long long)gone) + " listRead=" + N((long long)factsRead) + "): " + (dd == 0 ? "the record's dead=0 is kept" : "no record known here - nothing written"));
            }
            if (dd < 0) return;
            v.dead = 0;
        }
        else T.deadKeptSaid = 0;
    }
    else T.deadKeptSaid = 0;
    const int current = (T.k.haveAcc == 0 || T.laid.town == town) ? 1 : 0;   /* the town carries the accepted record or this game's own write */
    if (townpop::TpWriteDecide(held, recordsIn, current, T.k, v) == 0) return;
    const int me = StoreMySlot();
    if (me < 0) return;
    const townpop::TownPopRec n = townpop::TpNextRecord(T.k, me, sx, sy, sid, v);
    std::vector<char> b;
    if (!townpop::EncodeTownPopRec(&b, n)) { ++g_tpBad; return; }
    long long stamp = 0;
    if (!StoreSendTownPopRecord(tid, tp[0], tp[1], tp[2], b, &stamp)) { ++g_tpNotSent; return; }   /* no link: written at a later event */
    townpop::TpOnWrite(&T.k, n, stamp);
    T.laid.town = town; T.laid.gen = n.generation; T.laid.writer = me;   /* the town holds what was written */
    ++g_tpWritten;
    T2Line("[TOWNPOP] written " + tid + " gen=" + N((long long)n.generation) + " " + TpValsText(v)
           + (kind == kTpEvResidents ? " (after the resident step)" : kind == kTpEvArtifacts ? " (after the artifact hand-out)" : " (at the town's check-up)"));
}
/* The engine's own sleep pair and wake pair, back to back, in ONE SEH frame. *step says how far it got. */
static int T2SleepWakePod(void* f, void* p, uintptr_t base, int* step)
{
    __try
    {
        *step = 1; *(int*)((char*)p + 0x118) = 1;   /* the rebuild mark (PlatoonCreationMessage 1) - setupCheck consumes it */
        *step = 2; ((T2PlatoonDeactivateFn)(base + (uintptr_t)kPlatoonDeactivateRva))(p, 0);
        *step = 3; ((T2FactionPlatoonFn)(base + (uintptr_t)kFactionDeactivatePlatoonRva))(f, p);
        *step = 4; ((T2PlatoonActivateFn)(base + (uintptr_t)kPlatoonActivateRva))(p);
        *step = 5; ((T2FactionPlatoonFn)(base + (uintptr_t)kFactionActivatePlatoonRva))(f, p);
        *step = 6;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The start of Faction::updateActivePlatoons for `faction` (MAIN THREAD, before the engine's loop): every queued group of
   THIS faction is re-read LIVE and, if every refusal still passes, marked and slept+woken. Other factions' groups wait.
   The walk's pick stands, as the game's mark stands until the group wakes. */
static void Towns2Act(void* faction)
{
    const uintptr_t base = (uintptr_t)::GetModuleHandleA(0);
    const DWORD nowMs = ::GetTickCount();
    int np = -2; float plx[kT2Players], plz[kT2Players];
    for (size_t i = 0; i < g_t2Queue.size(); )
    {
        const T2Q q = g_t2Queue[i];
        void* pf = 0;
        if (T2FactionOfPod(q.h, &pf) == 1 && pf != faction)   /* another faction's group: it waits for its own faction's update */
        {
            if (nowMs - q.at <= kT2QueueMaxMs) { ++i; continue; }
            ++g_t2Skip[kT2xNoFactionTurn];
            T2Line(T2GroupLine(q.town, q.list, q.idx, q.wid, q.living, q.orig, "skipped(noFactionTurn: its faction's update did not come in " + N((long long)(kT2QueueMaxMs / 1000)) + " s)"));
            g_t2Queue.erase(g_t2Queue.begin() + i);
            TtResolve(q.tid, q.wid, towntime::kTtEndOwe);   /* T-4: not committed - owed, rebuilt at a later check-up */
            continue;
        }
        T2Grp G; T2GroupPod(q.h, &G);
        if (G.ok == 1 && G.faction != faction) { ++i; continue; }   /* changed between the two reads: its own faction's turn decides */
        if (!q.tid.empty() && T2HeldHere(q.tx, q.tz) != 1)
        {   /* T-4 fold 2 B: the moment of commitment - this game no longer holds the town's area: its walk is dropped, nothing written */
            ++g_ttLostHold;
            T2Line(T2GroupLine(q.town, q.list, q.idx, q.wid, q.living, q.orig, "skipped(notHolder at commitment: the town's area is no longer held here - the walk is dropped, nothing written)"));
            TtLostHold(q.tid);   /* every queued group of that walk leaves the queue */
            i = 0; continue;
        }
        std::string res;
        int ttEnd = towntime::kTtEndFinal;   /* T-4: this group's end, for its walk */
        int ru = -1, ot = -1;   /* T-4 design (d): the runner at the commitment */
        if (G.ok != 1) { ++g_t2Skip[G.ok == 2 ? kT2xGone : kT2xFault]; res = std::string("skipped(") + (G.ok == 2 ? "gone" : "readFault") + " at commitment)"; }
        else if (T2RunsHere(G.platoon, &ru, &ot) == 0)
        {   /* T-4 design (d): the moment of commitment - this game no longer runs the group's people: owed, not run here */
            ++g_t2ActNotRun; ttEnd = towntime::kTtEndOwe;
            res = "skipped(notRunHere at commitment: " + T2RunnerText(ru, ot) + " - owed, a later check-up decides)";
        }
        else
        {
            if (np == -2) np = T2Players(plx, plz, kT2Players);
            G.f.marked = 1;
            G.f.held = T2AllHeld(&G, 0);
            G.f.seen = T2Seen(np, plx, plz, &G, TtPeerInSector(q.sx, q.sy));   /* sight decided live at the commitment: the local copies and the world server's player sectors */
            T2Recipe rc; const int rv = T2RecipeUnique(G.platoon, &rc);
            G.f.recipeUnique = (rv == 1) ? 1 : 0; G.f.subSquads = (rv == 2) ? 1 : 0;
            const int v = coopt2::GroupVerdict(G.f, q.nosight);
            if (v != coopt2::kQueue && coopt2::IsDeferral(v) != 0) ttEnd = towntime::kTtEndOwe;   /* seen at the commitment: owed */
            if (v == coopt2::kAsleep && coopt2::AsleepAct(G.f, rc.step, rc.uniq, rv == 2 ? 1 : 0) == coopt2::kQueue && T2MarkPod(G.platoon) == 1) { ttEnd = towntime::kTtEndMarked; ++g_ttAsleepMarked; }   /* fell asleep since the walk: the engine's own mark */
            if (v != coopt2::kQueue) { ++g_t2Verdict[v]; res = "skipped(" + std::string(coopt2::VerdictName(v)) + (v == coopt2::kUniqueUnknown || v == coopt2::kSubSquads ? T2RecipeWhy(rc) : std::string()) + " at commitment)"; }
            else if (kPlatoonDeactivateRva == 0 || kFactionDeactivatePlatoonRva == 0 || kPlatoonActivateRva == 0 || kFactionActivatePlatoonRva == 0) { ++g_t2Skip[kT2xNoAddr]; res = "skipped(noAddr)"; }
            else
            {
                int step = 0;
                if (T2SleepWakePod(faction, G.platoon, base, &step) == 0)
                {
                    ++g_t2Skip[kT2xStepFault]; ++g_t2ActFaults;
                    res = "skipped(stepFault at step " + N((long long)step) + " of 5 - 1 mark, 2 deactivate, 3 deactivatePlatoon, 4 activate, 5 activatePlatoon)";
                    ErrorLog("[TOWNS2] FAULT in the sleep/wake of town '" + q.town + "' " + q.list + " " + N((long long)q.idx) + " at step " + N((long long)step));
                }
                else
                {
                    ++g_t2Asked; ttEnd = towntime::kTtEndRebuilt;
                    res = "asked (rebuild mark set, slept and woken by the engine's own four calls; the rebuild runs in this faction's update)";
                    T2V w; std::memcpy(w.h, q.h, kT2HandBytes); w.town = q.town; w.list = q.list; w.wid = q.wid; w.idx = q.idx; w.origBefore = G.orig; w.livingBefore = G.f.living; w.at = nowMs;
                    g_t2Verify.push_back(w);
                }
            }
        }
        T2Line(T2GroupLine(q.town, q.list, q.idx, q.wid, G.ok == 1 ? G.f.living : q.living, G.ok == 1 ? G.orig : q.orig, res));
        g_t2Queue.erase(g_t2Queue.begin() + i);
        TtResolve(q.tid, q.wid, ttEnd);
    }
}
void detour_t2FactionUpdate(void* faction, float dt)
{
    if (faction != 0 && ::GetCurrentThreadId() == g_mainThread && !g_t2Queue.empty()) Towns2Act(faction);   /* pre: before the engine walks its lists */
    if (faction != 0 && ::GetCurrentThreadId() == g_mainThread) coop::CopySquadKeepAwake(faction);   /* a copy squad with a member on ground loaded here is not slept by this game (handoff.cpp, 1 Hz per faction) */
    orig_t2FactionUpdate(faction, dt);
}
/* MAIN THREAD (TownGenTick, once a second while any): a woken group is `rebuilt` once its mark is back to 0 with living members */
static void Towns2Tick()
{
    if (g_t2Verify.empty()) return;
    static DWORD last = 0; const DWORD nowMs = ::GetTickCount();
    if (nowMs - last < 1000) return;
    last = nowMs;
    for (size_t i = 0; i < g_t2Verify.size(); )
    {
        const T2V v = g_t2Verify[i];
        T2Grp G; T2GroupPod(v.h, &G);
        if (G.ok == 1 && G.f.awake != 0 && G.mark == 0 && G.members > 0 && G.f.living > 0)
        {
            ++g_t2Rebuilt;
            T2Line(T2GroupLine(v.town, v.list, v.idx, v.wid, G.f.living, G.orig, "rebuilt (was " + N((long long)v.livingBefore) + "/" + N((long long)v.origBefore) + "; members=" + N((long long)G.members)
                   + " after " + N((long long)(nowMs - v.at)) + " ms)"));
            g_t2Verify.erase(g_t2Verify.begin() + i);
            continue;
        }
        if (nowMs - v.at > kT2VerifyMaxMs)
        {
            ++g_t2Skip[kT2xRebuildNotSeen];
            T2Line(T2GroupLine(v.town, v.list, v.idx, v.wid, G.f.living, G.orig, "skipped(rebuildNotSeen in " + N((long long)(kT2VerifyMaxMs / 1000)) + " s: read=" + N((long long)G.ok) + " awake=" + N((long long)G.f.awake)
                   + " mark=" + N((long long)G.mark) + " members=" + N((long long)G.members) + ")"));
            g_t2Verify.erase(g_t2Verify.begin() + i);
            continue;
        }
        ++i;
    }
}
static void Towns2Install(uintptr_t base)
{
    if (kTownPeriodicUpdateRva == 0 || kFactionUpdateActivePlatoonsRva == 0 || kPlatoonDeactivateRva == 0 || kFactionDeactivatePlatoonRva == 0 || kPlatoonActivateRva == 0 || kFactionActivatePlatoonRva == 0)
    { ErrorLog("[TOWNS2] off: the address table lacks a row (TownPeriodicUpdate, FactionUpdateActivePlatoons, Deactivate, FactionDeactivatePlatoon, Activate or FactionActivatePlatoon) - town groups are not rebuilt"); return; }
    if (coop::AddHook((void*)(base + kFactionUpdateActivePlatoonsRva), (void*)&detour_t2FactionUpdate, (void**)&orig_t2FactionUpdate) != coop::SUCCESS)
    { ErrorLog("[TOWNS2] AddHook Faction::updateActivePlatoons 0x6BA810 failed - town groups are not rebuilt"); return; }
    g_t2Hooked = true;
    DebugLog("[TOWNS2] hook installed: Faction::updateActivePlatoons 0x6BA810 (pre: a queued town group is marked and slept+woken before the engine's own loop); the decision rides the refill's Town::periodicTick 0x92BE50 post-hook");
}
static void Towns2Report()
{
    std::string vs, xs;
    for (int v = 1; v < coopt2::kVerdicts; ++v) { if (v > 1) vs += ","; vs += std::string(coopt2::VerdictName(v)) + "=" + N(g_t2Verdict[v]); }
    for (int x = 0; x < kT2xN; ++x) { if (x > 0) xs += ","; xs += std::string(kT2xName[x]) + "=" + N(g_t2Skip[x]); }
    DebugLog("[TOWNS2] REPORT checks=" + N(g_t2Checks) + " due=" + N(g_t2Due) + " walks=" + N(g_t2Walks) + " walkFault=" + N(g_t2WalkFault) + " townDead=" + N(g_t2TownDead) + " versionWait=" + N(g_t2VersionWait)
             + " groups=" + N(g_t2Groups) + " picked=" + N(g_t2Picked) + " pickedMarker=" + N(g_t2PickedMarker) + " pickedEngineMark=" + N(g_t2PickedEngine)
             + " queued=" + N(g_t2Queued) + " asked=" + N(g_t2Asked) + " rebuilt=" + N(g_t2Rebuilt) + " actFaults=" + N(g_t2ActFaults)
             + " verdicts[" + vs + "] other[" + xs + "] queueNow=" + N((long long)g_t2Queue.size()) + " verifyNow=" + N((long long)g_t2Verify.size())
             + " townsTimed=" + N((long long)g_tt.size()) + " stateGen=" + N(coop::WorldStateGeneration()) + " kills=" + N(g_t2Kills) + " killed=" + N(g_t2Killed) + " forcedPending=" + N((long long)g_t2Forced.size())
             + " killPending=" + N((long long)g_t2Kill.size()) + " showPending=" + N((long long)g_t2Show.size()) + " noClock=" + N(g_t2NoClock) + " offThread=" + N(g_t2OffThread) + " hook=" + N((long long)(g_t2Hooked ? 1 : 0))
             + " linesDropped=" + N(g_t2LinesDropped) + " notRunHere[seen,owed,markedKept,kill,commit]=" + N(g_t2NotRun) + "," + N(g_t2NotRunOwed) + "," + N(g_t2NotRunMarkedKept) + "," + N(g_t2KillNotRun) + "," + N(g_t2ActNotRun)
             + " noVerdict=" + N(g_t2NoVerdict) + " byteDisagree=" + N(g_t2ByteDisagree) + " byteDisagreeTowns=" + N(g_t2ByteDisagreeTowns) + " deadKept=" + N(g_t2DeadKept)
             + " deadCleared=" + N(g_t2DeadCleared) + " deadReSet=" + N(g_t2DeadReSet) + " deadClearFault=" + N(g_t2DeadClearFault) + " deadKeptNoIntact=" + N(g_t2DeadNoIntact) + " deadKeptRunsNone=" + N(g_t2DeadRunsNone)
             + " versionAsk[asked,wouldSwitch,walked,fault]=" + N(g_t2VaAsked) + "," + N(g_t2VaWould) + "," + N(g_t2VaWalked) + "," + N(g_t2VaFault));
    DebugLog("[TOWNTIME] REPORT records=" + N((long long)g_tt.size()) + " arrived=" + N(g_ttArrived) + " taken=" + N(g_ttTaken) + " older=" + N(g_ttOlder) + " bad=" + N(g_ttBad)
             + " seeded=" + N(g_ttSeeded) + " written=" + N(g_ttWritten) + " echoed=" + N(g_ttEchoed) + " notSent=" + N(g_ttNotSent) + " refused=" + N(g_ttRefused)
             + " periodWalks=" + N(g_ttFinished) + " owedWalks=" + N(g_ttOwedWalks) + " notWalked=" + N(g_ttNotWalked) + " asleepMarked=" + N(g_ttAsleepMarked)
             + " lostHold=" + N(g_ttLostHold) + " remarked=" + N(g_ttRemarked) + " capped=" + N(g_ttCapped) + " linkGaveUp=" + N(g_ttLinkGaveUp) + " clockBack=" + N(g_ttClockBack) + " recordsWaits=" + N(g_ttRecordsWait) + " pendingWaits=" + N(g_ttPendingWait)
             + " peerSectorSeen=" + N(g_ttPeerSector) + " noId=" + N(g_ttNoId) + " linesDropped=" + N(g_ttLinesDropped) + " period=" + TtHours(g_ttPeriodHours) + "h periodSets=" + N(g_ttPeriodSets));
    for (std::map<std::string, TtTown>::const_iterator t = g_tt.begin(); t != g_tt.end(); ++t)
        if (t->second.holding != 0) DebugLog("[TOWNTIME] held " + t->first + " " + (t->second.k.have != 0 ? TtRecText(t->second.k.r) : std::string("no record")) + " inflight=" + N((long long)t->second.k.inflight)
                                             + " walk=" + N((long long)t->second.w.active) + " pending=" + N((long long)t->second.w.pending) + (t->second.why.empty() ? std::string() : " notWalked(" + t->second.why + ")"));
    for (std::map<std::string, int>::const_iterator f = g_t2Forced.begin(); f != g_t2Forced.end(); ++f)
        DebugLog("[TOWNS2] townres now '" + RfStr(f->first.c_str()) + "'" + (f->second != 0 ? " nosight" : "") + " still pending on this game - no check-up of that town has come here while this game holds it");
    for (std::map<std::string, int>::const_iterator k = g_t2Kill.begin(); k != g_t2Kill.end(); ++k)
        DebugLog("[TOWNS2] townres kill '" + RfStr(k->first.c_str()) + "' " + N((long long)(k->second & kT2KillCountMask)) + " still pending on this game - no check-up of that town has come here while this game holds it");
}
static void Towns2Teardown() { RaidRollRecTeardown(); RaidCampRecTeardown(); g_t2Queue.clear(); g_t2Verify.clear(); g_tt.clear(); g_tp.clear(); g_tpArtHeld.clear(); g_tpDropArmed = 0; g_t2WhyAt.clear(); g_t2GenOut.clear(); g_t2GenWorld = coop::WorldStateGeneration(); P385Clear(); }   /* hands, holds and range sightings belong to the world that made them; the TEST targets stay */
/* T-392 (owner 335 a): THE SECOND CHANCE. Run from the post-hook on the engine's own per-town check-up, after the engine's
   check-up and before RefillCheck, so a bar settled here is then topped up by the refill's own rules. MAIN THREAD.
   WHY THIS IS NOT THE RE-OFFER P8e-b DELETED (review-p8e C-2): that pass called the engine through a Town* cached for up to
   32 s. This one acts only on the Town* the ENGINE just handed its own check-up, and g_barPend is still only compared with
   it. A building is never kept: it is found again by its position key (ObjectByPositionKey) in this game's loaded zones at
   the moment of the call. The engine calls are the ones the gates make - spawnTheBarFlies through detour_barFlies (the top-up
   already rolls from this same hook, RfTopUpPod), populateBuilding through worldgen's gate - each inside a crash guard. */
static int BarReofferPod(void* town)
{
    __try { detour_barFlies(town); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static bool T392SectorLive(int sx, int sy)
{
    int ax[64], ay[64]; const int an = ActiveZoneSectors(ax, ay, 64);
    for (int i = 0; i < an && i < 64; ++i) if (ax[i] == sx && ay[i] == sy) return true;
    return false;
}
static void T392ReofferLog(const char* kind, const std::string& sid, const char* result, const std::string& extra)
{
    if (std::strcmp(result, "waiting") == 0)
    {
        bool first = false;
        TgLockInit(); ::EnterCriticalSection(&g_tgLock); first = g_t392WaitLogged.insert(std::string(kind) + "|" + sid).second; ::LeaveCriticalSection(&g_tgLock);
        if (!first) return;   /* waiting: first per town */
    }
    DebugLog(std::string("[TOWN] reoffer kind=") + kind + " town=" + sid + " result=" + result + extra);
}
/* T-581: THE OWED ROWS, MAIN THREAD. Sends this game's own set-aside work (ADD) once per link and the DONEs queued off the main
   thread; CLAIM / RELEASE go once per link per row until the row changes. */
std::map<std::string, DWORD> g_owedAsked, g_owedReleased;   /* MAIN THREAD: table keys a CLAIM / RELEASE went for, and when (cleared when the row changes) */
static std::string OwedText(unsigned kind, const std::string& key, const std::string& sid)
{
    return std::string("kind=") + owedpop::KindName(kind) + " town=" + sid + (kind == owedpop::kKindResidents ? " building=" + key : std::string());
}
static bool OwedSendDone(unsigned kind, const std::string& key, unsigned why, bool queueOnFail)
{
    std::vector<char> b;
    if (!owedpop::EncodeDone(&b, owedpop::kOpDone, kind, key, why)) return false;
    std::string sid = (kind == owedpop::kKindBar) ? key : std::string("?");
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    { const owedpop::Table::const_iterator it = g_owed.find(owedpop::TableKey(kind, key)); if (it != g_owed.end()) sid = it->second.sid; }
    ::LeaveCriticalSection(&g_tgLock);
    if (!StoreSendOwed(b))
    {
        ++g_owedSendFailed;
        /* the link is down: the row this game held is nobody's once the world server sees it gone, so only "the work is there" is
           still true to say on the next link - made becomes has; gone and fault are dropped (the next holder finds them itself) */
        if (queueOnFail && (why == owedpop::kWhyMade || why == owedpop::kWhyHas))
        { OwedDone d; d.kind = kind; d.key = key; d.why = owedpop::kWhyHas; TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_owedDoneQ.push_back(d); ::LeaveCriticalSection(&g_tgLock); }
        return false;
    }
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (owedpop::CountedWhy(why) != 0)   /* handed back: the world server counts it and keeps the row until the third report (owedpop::TableDone) */
    { const owedpop::Table::iterator it = g_owed.find(owedpop::TableKey(kind, key)); if (it != g_owed.end()) it->second.claimant = (int)owedpop::kClaimNone; }
    else g_owed.erase(owedpop::TableKey(kind, key));
    ::LeaveCriticalSection(&g_tgLock);
    g_owedAsked.erase(owedpop::TableKey(kind, key));
    ::InterlockedIncrement64(why == owedpop::kWhyMade ? &g_owedMade : why == owedpop::kWhyHas ? &g_owedDoneHas : why == owedpop::kWhyGone ? &g_owedDoneGone : why == owedpop::kWhyEmpty ? &g_owedDoneEmpty : &g_owedDoneFault);
    OwedLine("[OWED] done " + OwedText(kind, key, sid) + " why=" + owedpop::WhyName(why) + " by=this-game"
             + (owedpop::CountedWhy(why) != 0 ? std::string(" (handed back - the world server keeps it until the third report)") : std::string()));
    return true;
}
static void OwedSendKey(unsigned op, unsigned kind, const std::string& key, const std::string& why)
{
    const std::string tk = owedpop::TableKey(kind, key);
    std::map<std::string, DWORD>& sent = (op == owedpop::kOpClaim) ? g_owedAsked : g_owedReleased;
    const DWORD nowMs = ::GetTickCount();
    { const std::map<std::string, DWORD>::const_iterator a = sent.find(tk); if (a != sent.end() && owedpop::AskAgain(op == owedpop::kOpClaim ? 1 : 0, (unsigned)(nowMs - a->second)) == 0) return; }
    std::vector<char> b;
    if (!owedpop::EncodeKey(&b, op, kind, key) || !StoreSendOwed(b)) { ++g_owedSendFailed; return; }
    sent[tk] = nowMs;
    if (op == owedpop::kOpRelease)   /* nobody's here the moment it is handed back: a holder flicker must not make it while the world server gives it to another game */
    {
        TgLockInit(); ::EnterCriticalSection(&g_tgLock);
        { const owedpop::Table::iterator r = g_owed.find(tk); if (r != g_owed.end()) r->second.claimant = (int)owedpop::kClaimNone; }
        ::LeaveCriticalSection(&g_tgLock);
        g_owedAsked.erase(tk);
    }
    std::string sid = (kind == owedpop::kKindBar) ? key : std::string("?");
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    { const owedpop::Table::const_iterator it = g_owed.find(tk); if (it != g_owed.end()) sid = it->second.sid; }
    ::LeaveCriticalSection(&g_tgLock);
    ++(op == owedpop::kOpClaim ? g_owedClaims : g_owedReleases);
    OwedLine(std::string("[OWED] ") + (op == owedpop::kOpClaim ? "claim " : "release ") + OwedText(kind, key, sid) + why);
}
static void OwedSendClaim(unsigned kind, const std::string& key) { OwedSendKey(owedpop::kOpClaim, kind, key, ""); }
/* the DONE made a finished save owes goes out once per link until the world server's GONE (owedpop::DoneStep); MAIN THREAD */
static void OwedDoneOwedFlush()
{
    if (RoleIsSingle() || g_linkedCached == 0) return;
    const long gen = (long)StoreLinkGen();
    if (gen <= 0) return;
    std::vector<OwedDoneOwed> send; std::vector<std::string> settledAway;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    for (std::map<std::string, OwedDoneOwed>::iterator it = g_owedDoneOwed.begin(); it != g_owedDoneOwed.end(); )
    {
        const int step = owedpop::DoneStep(it->second.sentGen, gen, g_owed.find(it->first) != g_owed.end() ? 1 : 0);
        if (step == owedpop::kDoneSend) send.push_back(it->second);
        if (step == owedpop::kDoneDrop) { settledAway.push_back(it->first); g_owedDoneOwed.erase(it++); } else ++it;
    }
    ::LeaveCriticalSection(&g_tgLock);
    for (size_t i = 0; i < settledAway.size(); ++i) OwedLine("[OWED] settled " + settledAway[i] + " (its DONE was owed; the row left the world server while this game was away)");
    for (size_t i = 0; i < send.size(); ++i)
    {
        if (!OwedSendDone(send[i].kind, send[i].key, owedpop::kWhyMade, false)) continue;   /* not sent: owed on the next link */
        TgLockInit(); ::EnterCriticalSection(&g_tgLock);
        { const std::map<std::string, OwedDoneOwed>::iterator e = g_owedDoneOwed.find(owedpop::TableKey(send[i].kind, send[i].key)); if (e != g_owedDoneOwed.end()) e->second.sentGen = gen; }
        ::LeaveCriticalSection(&g_tgLock);
    }
}
/* this game's own set-aside work goes up (ADD) once per link; the queued DONEs follow */
static void OwedFlush()
{
    if (RoleIsSingle() || g_linkedCached == 0) return;
    const long gen = (long)StoreLinkGen();
    if (gen <= 0) return;
    std::vector<owedpop::Row> adds; std::vector<int> inTable, reopen; std::vector<OwedDone> dones;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    /* owedpop::FlushStep: an entry whose row was in the table on an earlier link and is absent from this link's opening push was
       made or seen there while this game was away (the removal was missed) - settled, dropped here, never sent again */
    std::vector<std::string> settledRes, settledBars;
    for (std::map<std::string, T392ResPend>::iterator it = g_t392Res.begin(); it != g_t392Res.end(); ++it)
    {
        const int step = owedpop::FlushStep(it->second.sentGen, gen, g_owed.find(owedpop::TableKey(owedpop::kKindResidents, it->first)) != g_owed.end() ? 1 : 0, it->second.acked);
        if (step == owedpop::kFlushMark) { it->second.sentGen = gen; it->second.acked = 1; }
        else if (step == owedpop::kFlushSettle) settledRes.push_back(it->first);
        else if (step == owedpop::kFlushSend)
        {
            owedpop::Row r; r.kind = owedpop::kKindResidents; r.key = it->first; r.sid = it->second.sid; r.x = it->second.x; r.z = it->second.z;
            if (it->second.reopen != 0) r.town = it->second.town;   /* the world server judges it by this town's losses */
            adds.push_back(r); inTable.push_back(0); reopen.push_back(it->second.reopen);
        }
    }
    for (std::map<std::string, OwedBarLocal>::iterator it = g_owedBars.begin(); it != g_owedBars.end(); ++it)
    {
        const int step = owedpop::FlushStep(it->second.sentGen, gen, g_owed.find(owedpop::TableKey(owedpop::kKindBar, it->first)) != g_owed.end() ? 1 : 0, it->second.acked);
        if (step == owedpop::kFlushMark) { it->second.sentGen = gen; it->second.acked = 1; }
        else if (step == owedpop::kFlushSettle) settledBars.push_back(it->first);
        else if (step == owedpop::kFlushSend)
        {
            owedpop::Row r; r.kind = owedpop::kKindBar; r.key = it->first; r.sid = it->first; r.x = it->second.x; r.z = it->second.z;
            adds.push_back(r); inTable.push_back(0); reopen.push_back(0);
        }
    }
    for (size_t i = 0; i < settledRes.size(); ++i) { g_t392Res.erase(settledRes[i]); g_t1076Loading.erase("res|" + settledRes[i]); }   /* settled: no longer waiting on its area loading */
    for (size_t i = 0; i < settledBars.size(); ++i) { g_owedBars.erase(settledBars[i]); g_owedBarSettled.insert(settledBars[i]); }
    dones.swap(g_owedDoneQ);
    ::LeaveCriticalSection(&g_tgLock);
    for (size_t i = 0; i < settledRes.size(); ++i) OwedLine("[OWED] settled kind=residents building=" + settledRes[i] + " (its row left the world server while this game was away)");
    for (size_t i = 0; i < settledBars.size(); ++i) OwedLine("[OWED] settled kind=bar town=" + settledBars[i] + " (its row left the world server while this game was away)");
    for (size_t i = 0; i < adds.size(); ++i)
    {
        const owedpop::Row& r = adds[i];
        long mark = gen;
        if (inTable[i] == 0)
        {
            std::vector<char> b;
            if (!(reopen[i] != 0 ? owedpop::EncodeReopen(&b, r) : owedpop::EncodeAdd(&b, r))) { mark = -1; ++g_owedBad; ErrorLog("[OWED] set-aside work " + OwedText(r.kind, r.key, r.sid) + " is not a valid row - kept on this game only"); }
            else if (!StoreSendOwed(b)) { ++g_owedSendFailed; continue; }
            else if (reopen[i] != 0)   /* found empty by the repair: the world server judges it live and may lift its filled mark */
            {
                ++g_repairReopenSent;
                TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_repairReopenAsked.insert(r.key); ::LeaveCriticalSection(&g_tgLock);
                RepairReopenLine("sent", r.key, "[OWED] reopen asked " + OwedText(r.kind, r.key, r.sid) + " - found empty here; the world server judges the area's holder, the town's losses and living homes now");
            }
            else { ++g_owedAdds; char pb[64]; _snprintf(pb, 63, "%.0f,%.0f", r.x, r.z); pb[63] = 0; OwedLine("[OWED] stored " + OwedText(r.kind, r.key, r.sid) + " at=" + pb + " (kept on the world server until it is made)"); }
        }
        TgLockInit(); ::EnterCriticalSection(&g_tgLock);
        if (r.kind == owedpop::kKindResidents) { const std::map<std::string, T392ResPend>::iterator l = g_t392Res.find(r.key); if (l != g_t392Res.end()) l->second.sentGen = mark; }
        else { const std::map<std::string, OwedBarLocal>::iterator l = g_owedBars.find(r.key); if (l != g_owedBars.end()) l->second.sentGen = mark; }
        ::LeaveCriticalSection(&g_tgLock);
    }
    OwedDoneOwedFlush();
    for (size_t i = 0; i < dones.size(); ++i) OwedSendDone(dones[i].kind, dones[i].key, dones[i].why);
}
static void T392ReofferBar(void* town, const std::string& sid)
{
    float tp[3] = { 0, 0, 0 };
    if (TownPosPod(town, tp) == 0) return;   /* unreadable on this pass: the next check-up asks again */
    const Sector s = SectorOf(tp[0], tp[2]);
    int n = 0, mark = 0;
    if (RfCountMarkPod(town, &n, &mark) == 0) return;
    int filledElsewhere = 0;
    { const coopbar::BarTable::const_iterator it = g_rfTable.find(sid); if (it != g_rfTable.end() && it->second.lastFilled >= 0.0) filledElsewhere = 1; }   /* the notebook records a roll: never a second one */
    bool settled = false;   /* T-581: the world server removed this town's owed roll (made or seen elsewhere) */
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); settled = g_owedBarSettled.find(sid) != g_owedBarSettled.end(); ::LeaveCriticalSection(&g_tgLock);
    if (g_owedLever != 0) { T392ReofferLog("bar", sid, "waiting", " why=test-lever"); return; }
    int held = 0, loadedR = 0;
    const int may = T392MayAt(s, &held, &loadedR);   /* T-392 fold: the load-time gate's own decision */
    T1076ReJudgeBar(town, loadedR);   /* set aside while loading, judged now the area is kept here (decision 1556 fold 2) */
    const int filled = (mark == 1 && n == 0) ? 1 : 0;   /* a later engine pass used the list on this game */
    const int live = T392SectorLive(s.x, s.y) ? 1 : 0;
    const int d0 = townreoffer::Decide(live, 0, 0, StoreTownPeoplePending(sid.c_str(), s.x, s.y, 0, 0) == townpending::kTownHeld ? 1 : 0, may, held);
    const int d = T1261HolderConfirmedWait(d0, held, s);   /* T-1261 fold: another game's answer only once its naming is confirmed (the list is drained on it) */
    int claim = 0;
    const int stored = OwedStored(owedpop::kKindBar, sid, &claim);
    const int settling = OwedSettling(owedpop::kKindBar, sid);   /* rolled here and not settled yet - left alone */
    /* T-581: the town's first roll is owed work (owedpop::Commit): made only by the game the world server gave the row to */
    const int act = owedpop::Checkup(settling, d, 1, owedpop::BarHas(filled, live, may, filledElsewhere, settled ? 1 : 0), stored, claim);   /* a fill elsewhere counts only with the zone live, as before */
    const std::string ow = stored != 0 ? " owed=" + N(stored) + " claim=" + owedpop::ClaimName(claim) + (settling != 0 ? std::string(" settling=made-here") : std::string()) : std::string();
    if (act == owedpop::kActWait) { T392ReofferLog("bar", sid, "waiting", ow + (d != d0 ? std::string(" why=holder-unconfirmed") : std::string())); return; }
    if (act == owedpop::kActClaim) { OwedSendClaim(owedpop::kKindBar, sid); T392ReofferLog("bar", sid, "waiting", ow + " asked=claim"); return; }
    if (act == owedpop::kActForget || act == owedpop::kActDoneHas || act == owedpop::kActDoneGone)
    {
        if (act == owedpop::kActDoneHas) OwedSendDone(owedpop::kKindBar, sid, owedpop::kWhyHas);
        TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_owedBars.erase(sid); ::LeaveCriticalSection(&g_tgLock);
        if (filled != 0) { BarPendClear(town); ::InterlockedIncrement64(&g_t392ReFilled); return; }   /* a later engine pass used the list */
        int dropped = 0;
        const int dr = DrainBarFlyListPod(town, &dropped);   /* the gate's own end state for an area another game holds, or a roll made elsewhere */
        if (dr == 0) { ::InterlockedIncrement64(&g_t392ReFault); return; }   /* the list did not read: kept, asked again next check-up */
        ::InterlockedExchangeAdd64(&g_barFliesDropped, dropped);
        BarPendClear(town); ::InterlockedIncrement64(&g_t392ReOther);
        T392ReofferLog("bar", sid, "answered-other", (filledElsewhere != 0 || settled) ? ow + " why=filled-elsewhere" : ow);
        return;
    }
    /* kActMake: this game holds the area with the zone live, nothing shows the roll made, and the row is this game's (or only this
       game knows the work). A town loaded from its save has an unfilled list (mark 0): the engine's roll fills it first, as at load. */
    const long long allowed0 = g_barFliesAllowed;
    if (BarReofferPod(town) == 0)   /* a fault inside the engine: an owed row is handed back and tried again, spaced (owedpop::TableDone); work only this game knows is not retried */
    {
        BarPendClear(town); ::InterlockedIncrement64(&g_t392ReFault);
        if (stored != 0) OwedSendDone(owedpop::kKindBar, sid, owedpop::kWhyFault);
        TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_owedBars.erase(sid); ::LeaveCriticalSection(&g_tgLock);
        T392ReofferLog("bar", sid, "fault", ow); return;
    }
    if (BarPendHas(town)) { T392ReofferLog("bar", sid, "waiting", ow); return; }   /* the gate set it aside again */
    if (g_barFliesAllowed == allowed0) { ::InterlockedIncrement64(&g_t392ReOther); T392ReofferLog("bar", sid, "answered-other", ow); return; }   /* the gate answered for another game (it drained) */
    ::InterlockedIncrement64(&g_t392ReGen);
    T392ReofferLog("bar", sid, "generated", ow);   /* the gate's allowed road queued the owed row's DONE made (OwedBarMade) */
}
/* T-392 fold (review H2): DOES THIS BUILDING ALREADY HAVE RESIDENTS ON THIS GAME - read LIVE at the moment of commitment.
   Two engine records, both written when a group is given its home: createRandomUnloadedSquad calls setHomeBuilding 0x7EBE40
   (57ea30:100), which calls Building::setResidentSquad 0x552780 (answers-loot2b R3, Read).
   (1) the building's own residents hand, Building::residentSquad at +0xD0 (Building.h:195; items.cpp:2765 kBldResidentSquad
       reads its id words from +0xD8) - resolved with hand::getSquad, which answers for a sleeping group too;
   (2) the group's own home-building hand, Ownerships(+0x148)+0x38, on the town's resident list (Town+0xE0 bucket 1, T2NodesPod -
       the walk towns2 already makes, towngen.cpp T2GroupPod).
   A copy of another game's group is created with that building as its home (spawn.cpp:789, RootObjectFactory::create's
   homeBuilding), so the same records cover copies. A group made from its world record is given its home building from that record
   (store.cpp CreateUnknownSquad; StoreGiveOwedHomes when the building was not loaded then - below), so the first read finds it too.
   1 = has residents; 0 = none; a negative owedpop::kHas* code = could not be read, and why (the caller waits and reads it again at
   the building's next check-up). */
static int T392ResidentHandPod(void* building)
{
    __try { return ((const hand*)((const char*)building + 0xD0))->getSquad() != 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static int T392GroupHomePod(const unsigned char* h, void* building)
{
    __try
    {
        void* p = (void*)((const hand*)h)->getSquad();
        if (p == 0) return 0;
        return ((void*)((const hand*)((const char*)p + 0x148 + 0x38))->asBuilding() == building) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* THE GROUP'S HOME BUILDING, CARRIED ON ITS WORLD RECORD. A group made from its record (store.cpp CreateUnknownSquad - another game's
   residents placed from their records, or this game's own after a crash-style restart) is built with no home building, so neither read above
   names it and a residents re-offer would fill its building a second time. Its record carries the building's position key - read off
   the live group whenever its record is written (T591HomeKey: the key T392Key makes, built with plain field reads) - and the group is
   given that home when it is made: Ownerships::setHomeBuilding (spawn.cpp PlatoonSetHomeBuildingPod), the call
   createRandomUnloadedSquad makes for a new group, which sets the building's residents hand too. That hand is read back
   (T591ResidentIsPod), so a call that did not set it is counted rather than assumed. */
static int T591HomeBuildingPod(const void* platoon, void** out)
{
    *out = 0;
    __try { *out = (void*)((const hand*)((const char*)platoon + 0x148 + 0x38))->asBuilding(); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *out = 0; return 0; }
}
static int T591ResidentIsPod(void* building, void* platoon)
{
    __try { return ((void*)((const hand*)((const char*)building + 0xD0))->getSquad() == platoon) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static int T591HomeKey(const void* platoon, char* out, int cap)
{
    if (out == 0 || cap <= 0) return -1;
    out[0] = 0;
    void* b = 0;
    if (platoon == 0 || T591HomeBuildingPod(platoon, &b) == 0) return -1;
    if (b == 0) return 0;   /* no home building */
    const int kc = BoxKeyCap();
    if (kc <= 0 || kc > cap) return -1;
    if (ObjectPositionKey(b, out, kc, "", 3, 1) == 0) { out[0] = 0; return -1; }   /* 3: not booked as a box key; 1: the position by plain field read */
    for (const char* c = out; *c != 0; ++c) if (*c == '\t' || *c == '\r' || *c == '\n') { out[0] = 0; return -1; }   /* a record line could not hold it */
    return 1;
}
static int T591GiveHomeTo(void* platoon, void* building)
{
    if (platoon == 0 || building == 0) return 0;
    if (T805PlayerHouse(building) != townreoffer::kHouseNot) { ::InterlockedIncrement64(&g_t805HomeRefused); return 4; }   /* a player's house is never a group's home (coopstore::kGiveHomePlayerHouse) */
    if (PlatoonSetHomeBuildingPod(platoon, building) != 1) return 0;
    return T591ResidentIsPod(building, platoon) == 1 ? 1 : 2;
}
/* GROUPS MADE HERE FROM A RECORD WITH NO HOME KEY (store.cpp StoreKeylessRecordGroups - records written before
   the key existed) have no home building, so the reads below do not find them. A building whose residents check would answer "none"
   answers "could not be read - wait" (owedpop::kHasKeyless) while such a group of its town is of the building's resident template
   and its record places it within kT591KeylessRadius of the building (or its record position is not known) - loaded or asleep - or
   it is LOADED here and its live position is within that distance (townreoffer::KeylessHoldsLive). The wait ends when the group is
   gone, or when a new-build game rewrites its record with the key - its home is then owed and given at this building's next check
   (StoreGiveOwedHomes, above). */
const float kT591KeylessRadius = 30.0f;   /* the distance piece A's removed test used - this code reads no building bounds */
static int T591GroupTemplatePod(void* p, void** out)
{
    *out = 0;
    __try { *out = *(void* const*)((const char*)p + 0x108); return 1; }   /* Platoon+0x108: the squad template (the read piece A made) */
    __except (EXCEPTION_EXECUTE_HANDLER) { *out = 0; return 0; }
}
/* T-798 (a): a group's live place - 1 = LOADED here (its active platoon, Platoon+0x1D8, is up: +0xF0, as T2GroupPod reads it) and
   a living member's position read into *x / *z; 0 = not loaded (asleep) or no living member; -1 = could not be read. MAIN THREAD */
static int T798GroupLivePosPod(void* p, float* x, float* z)
{
    *x = 0.0f; *z = 0.0f;
    __try
    {
        const char* ap = *(const char* const*)((const char*)p + 0x1D8);
        if (ap == 0 || *(const unsigned char*)(ap + 0xF0) == 0) return 0;
        const unsigned n = *(const unsigned*)(ap + 0x58);
        ::Character* const* mem = *(::Character* const* const*)(ap + 0x60);
        if (n > 512 || (n != 0 && mem == 0)) return -1;
        for (unsigned i = 0; i < n; ++i)
        {
            ::Character* c = mem[i];
            if (c == 0 || c->hasDied()) continue;
            const Ogre::Vector3 v = c->worldPosition();
            *x = v.x; *z = v.z;
            return 1;
        }
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *x = 0.0f; *z = 0.0f; return -1; }
}
static int T591KeylessHolds(void* town, void* building)
{
    char ksid[128];
    if (TownSidPod(town, ksid, 128) == 0) ksid[0] = 0;   /* not read: every keyless group is looked at */
    static KeylessGroup kg[256];   /* MAIN THREAD only (the re-offer, the town refill and the repair) */
    const int kn = StoreKeylessRecordGroups(std::string(ksid), kg, 256);
    if (kn == 0) return 0;
    int holds = 0;
    /* T-1000 (b): WHY a building waits - the arm that answered "held", printed when a building's arm changes (the player logs of
       report 2026-10-22 showed three towns of four resident templates waiting at once with no line saying which arm held them) */
    std::string why;
    if (kn < 0) { holds = 1; why = "over-cap"; }   /* more than the copy holds: not a complete answer (read again at the next check-up) */
    else
    {
        void* bt = 0;
        if (T515BldTemplatePod(building, &bt) == 0) { holds = 1; why = "building-template-unread"; }
        else if (bt != 0)
        {
            float bp[3] = { 0, 0, 0 };
            const int bpOk = TownPosPod(building, bp);
            for (int i = 0; i < kn && holds == 0; ++i)
            {
                float gx = 0.0f, gz = 0.0f;
                const int live = T798GroupLivePosPod(kg[i].platoon, &gx, &gz);   /* its live place; its record's place is kg[i] */
                void* gt = 0;
                const int tr = T591GroupTemplatePod(kg[i].platoon, &gt);
                holds = townreoffer::KeylessHoldsLive(live, tr, gt, bt, bpOk != 0 ? 1 : 0, gx - bp[0], gz - bp[2],
                                                      kg[i].posKnown != 0 ? 1 : 0, kg[i].x - bp[0], kg[i].z - bp[2], kT591KeylessRadius);
                if (holds != 0)
                {
                    const float rd = (kg[i].posKnown != 0 && bpOk != 0) ? std::sqrt((kg[i].x - bp[0]) * (kg[i].x - bp[0]) + (kg[i].z - bp[2]) * (kg[i].z - bp[2])) : -1.0f;
                    const float ld = (live == 1 && bpOk != 0) ? std::sqrt((gx - bp[0]) * (gx - bp[0]) + (gz - bp[2]) * (gz - bp[2])) : -1.0f;
                    char e[192];
                    _snprintf_s(e, sizeof(e), _TRUNCATE, "entry %d of %d: live=%d templateRead=%d sameTemplate=%d recordPosKnown=%d buildingPosRead=%d recordDist=%.1f liveDist=%.1f",
                                i, kn, live, tr, (tr != 0 && gt == bt) ? 1 : 0, kg[i].posKnown != 0 ? 1 : 0, bpOk != 0 ? 1 : 0, rd, ld);
                    why = e;
                }
            }
        }
    }
    static std::map<void*, std::string> s_lastWhy;   /* MAIN THREAD only, as kg above: the arm last printed per waiting building */
    static long s_whyLines = 0;
    if (holds == 0) s_lastWhy.erase(building);   /* a wait that ends and comes back is printed again */
    else
    {
        ++g_t591KeylessWaits;
        std::string& last = s_lastWhy[building];
        if (last != why && QuietLogPass(&s_rlWhyLines, "[TOWN] keyless wait", 0, 0))
        {
            ++s_whyLines;
            DebugLog("[TOWN] keyless wait: town=" + std::string(ksid[0] != 0 ? ksid : "(unread)") + " building=" + N((long long)(size_t)building)
                     + " keylessListed=" + N((long long)kn) + " held by " + why);
        }
        last = why;
    }
    return holds;
}
/* T-798 (a): the town's residents list (Town+0xE0 bucket 1, as T2NodesPod reads it) is walked node by node in place, so a list of
   any length up to kT798ListMax gives a complete answer, and a group whose home cannot be read is only that group's question.
   T798ListHeadPod: 1 read (*first = the first node, 0 = an empty list), 2 no population manager, 0 fault. T798NextNodePod: 1 read. */
const int kT798ListMax = 4096;   /* T2NodesPod's own walk bound */
static int T798ListHeadPod(void* town, const char** first)
{
    *first = 0;
    __try
    {
        char* mgr = *(char* const*)((const char*)town + 0xE0);
        if (mgr == 0) return 2;
        char* b = ((T2BucketFn)((*(void* const* const*)mgr)[1]))(mgr, 1);   /* 1 = the residents' list */
        if (b == 0) return 0;
        if (*(const long long*)(b + 0x58) == 0) return 1;
        const char* const* arr = *(const char* const* const*)(b + 0x70);
        *first = arr[*(const long long*)(b + 0x50)];
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *first = 0; return 0; }
}
static int T798NextNodePod(const char* node, const char** next)
{
    __try { *next = *(const char* const*)node; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *next = 0; return 0; }
}
/* T-798: ONE GROUP'S HOME READ, COUNTED. A group whose home read faults is that group's question (the building waits, read again at the
   next check-up), but a group whose read faults at every check-up would hold its town's empty buildings for ever: its faults are
   counted once per check-up round, and after owedpop::kGroupFaultBound rounds in a row with a fault it no longer holds
   (owedpop::GroupFaultHolds; logged once per group, every such group counted). 1 = the fault (if any) still holds. MAIN THREAD */
static int T798GroupFaultStep(const void* node, int fault)
{
    int holds = 1, say = 0, run = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (fault == 0) g_t798GroupFaults.erase(node);
    else
    {
        T798Fault& f = g_t798GroupFaults[node];
        if (f.round != g_t798Checkup) { f.round = g_t798Checkup; ++f.run; }
        run = f.run;
        holds = owedpop::GroupFaultHolds(f.run, owedpop::kGroupFaultBound);
        if (holds == 0 && f.logged == 0) { f.logged = 1; say = 1; ++g_t798GroupFaultGivenUp; }
    }
    ::LeaveCriticalSection(&g_tgLock);
    if (say != 0 && (++g_t798GroupFaultLines, QuietLogPass(&s_rlT798GroupFaultLines, "[TOWN] residents check", 0, 0)))
        DebugLog("[TOWN] residents check: a group on a town's residents list had its home unreadable at " + N((long long)run)
                 + " check-up rounds in a row - it no longer holds the town's buildings");
    return holds;
}
/* faultMayRelease: 1 on the set-aside re-offer and the empty-building repair - a group whose home read keeps faulting stops holding
   there after owedpop::kGroupFaultBound rounds; 0 on the town refill, where an unreadable group always holds (a refill must never
   fill a building a live group may still call home). */
static int T392BuildingHasResidents(void* town, void* building, int faultMayRelease)
{
    {   /* a group made from its record while this building was not loaded here is given its home now, before the building's hand is read */
        char k[kT392KeyRoom];
        if (T392Key(building, k) != 0 && StoreGiveOwedHomes(k, building) > 0) ::InterlockedIncrement64(&g_t591HomeGivenAtCheck);
    }
    const int own = T392ResidentHandPod(building);
    if (own > 0) return 1;
    if (own < 0) return owedpop::kHasHandUnread;
    const char* node = 0;
    const int r = T798ListHeadPod(town, &node);
    if (r == 0) return owedpop::kHasListUnread;
    int groupUnread = 0;
    if (r == 1)   /* 2: no population manager - there is no list to be on */
    {
        int n = 0;
        while (node != 0)
        {
            if (++n > kT798ListMax) return owedpop::kHasListUnread;   /* no end within the bound: not a complete answer */
            const int m = T392GroupHomePod((const unsigned char*)(node + 0x10), building);
            const int faultHolds = faultMayRelease != 0 ? T798GroupFaultStep(node, m < 0 ? 1 : 0) : 1;   /* a good read clears the group's run of faults */
            if (m == 1) return 1;
            if (m < 0 && faultHolds != 0) groupUnread = 1;   /* that group is read again at the next check-up */
            if (T798NextNodePod(node, &node) == 0) return owedpop::kHasListUnread;
        }
    }
    if (groupUnread != 0) return owedpop::kHasGroupUnread;
    return T591KeylessHolds(town, building) != 0 ? owedpop::kHasKeyless : 0;   /* "none" only when no loaded keyless record-made group holds the building */
}
/* a set-aside building waits while a note holds IT (homed at it, or a keyless note of its template at it - StoreBuildingPeoplePending), and a note can hold for a long time (it has no
   position, its area is not read here, or it sleeps in another game's area) - no timer ends the wait. Every wait on a note is counted
   (pending[...reofferWaitsOnNote]) and the first 20 name the note. MAIN THREAD */
static void T591WaitLine(const std::string& sid, const std::string& key, const char* holder, int pendAside)
{
    ::InterlockedIncrement64(&g_t591WaitOnNote);
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((::InterlockedIncrement(&g_t591WaitLines), (sw_qd = QuietLogDecide(&s_rlT591WaitLines, "[TOWN] reoffer kind", LogKeyOf(sid), LogKeyText(sid))) == kLogGateDrop)) return;
    RateLogOut(sw_qd, "[TOWN] reoffer kind=residents town=" + sid + " result=waiting why=note-holds holder=" + std::string((holder != 0 && holder[0] != 0) ? holder : "?") + " building=" + key
             + " setAsideBy=" + std::string(pendAside != 0 ? "notebook-pending" : "gate") + "");
}
/* T-798 (a): a residents wait the building's live read could not answer is counted by its reason at every check-up
   (residentsWaitWhy[...]) and its line written whenever the building's reason changes (owedpop::WhyLogStep); has >= 0 = no such wait
   now. MAIN THREAD */
static void T798WhyStep(const std::string& sid, const std::string& key, int has)
{
    const int slot = owedpop::HasSlot(has);
    int write = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);   /* the teardown clears the map under this lock */
    if (slot < 0) g_t798WhyLogged.erase(key);
    else
    {
        const std::map<std::string, int>::const_iterator l = g_t798WhyLogged.find(key);
        write = owedpop::WhyLogStep(l != g_t798WhyLogged.end() ? l->second : 0, has);
        if (write != 0) g_t798WhyLogged[key] = has;
    }
    ::LeaveCriticalSection(&g_tgLock);
    if (slot < 0) return;
    ++g_t798WaitWhy[slot];
    if (write == 0) return;
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((++g_t798WhyLines, (sw_qd = QuietLogDecide(&s_rlT798WhyLines, "[TOWN] reoffer kind", LogKeyOf(sid), LogKeyText(sid))) == kLogGateDrop)) return;
    RateLogOut(sw_qd, "[TOWN] reoffer kind=residents town=" + sid + " result=waiting why=" + owedpop::HasName(has) + " building=" + key
             + " (written when the building's reason changes, first 500; residentsWaitWhy[...] counts every wait)");
}
/* T-966: THE RE-RUN'S PLAN HOLD (layouthold.h). The building's interior (Building+0x1F0, items.cpp kBldMyInterior) is read
   before the engine call: switched on (+0x10, decomp_561750:14), its plan name (+0x98 = layout+0x68, an engine std::string -
   VS2010 layout, size +0x10, capacity +0x18, as build.cpp BdStrPod), the plan's own list count (+0x88, 550810:67) and the piece
   set's size (+0x108, items.cpp kInteriorPieceSet +0xE8 / kPieceSetSize +0x20). The name is set through the layout's own setter,
   vt+0x60 of interior+0x30 (0x54B990, the one build.cpp BdLayoutSetNamePod calls; 550810:62 passes the engine's empty string to
   it). g_t966Why counts every re-run by its reason; the faults count a setter call that faulted. MAIN THREAD */
const size_t kT966Interior = 0x1F0, kT966Layout = 0x30, kT966On = 0x10, kT966Name = 0x98, kT966PlanCount = 0x88, kT966Pieces = 0x108;
const size_t kT966VtSetName = 0x60;
long long g_t966Why[layouthold::kWhyCount] = { 0 };
long long g_t966SetFault = 0, g_t966RestoreFault = 0;
unsigned int g_t966Lines = 0;   /* SW_FIRSTLOG budget of the held-plan lines */
typedef void (*T966SetNameFn)(void* self, const std::string* s);
/* the interior's reads and layouthold::Decide's answer (*why); the name is copied to `name` (layouthold::kNameCap) only when held.
   1 read, 0 faulted (*why kWhyUnread) */
static int T966PlanReadPod(void* b, char* name, unsigned long long* len, int* why)
{
    name[0] = 0; *len = 0; *why = layouthold::kWhyUnread;
    if (b == 0) return 0;
    __try
    {
        const char* in = *(const char* const*)((const char*)b + kT966Interior);
        if (in == 0) { *why = layouthold::Decide(1, 0, 0, 0, 0, 0); return 1; }
        const int on = (*(const void* const*)(in + kT966On) != 0) ? 1 : 0;
        const char* s = in + kT966Name;
        const unsigned long long n = *(const unsigned long long*)(s + 0x10), res = *(const unsigned long long*)(s + 0x18);
        if (res < n || n > 0x100000ULL) return 0;
        const int planN = *(const int*)(in + kT966PlanCount);
        const unsigned long long pieces = *(const unsigned long long*)(in + kT966Pieces);
        const int w = layouthold::Decide(1, 1, on, n, planN, pieces);
        if (layouthold::Holds(w))
        {
            const char* p = (res >= 16) ? *(const char* const*)s : s;
            for (unsigned long long i = 0; i < n; ++i) name[i] = p[i];
            name[n] = 0;
            *len = n;
        }
        *why = w;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { name[0] = 0; *len = 0; *why = layouthold::kWhyUnread; return 0; }
}
/* the interior layout's own name setter (vt+0x60 of interior+0x30) with `s`. 1 called, 0 no interior or faulted */
static int T966SetNamePod(void* b, const std::string* s)
{
    if (b == 0) return 0;
    __try
    {
        char* in = *(char* const*)((const char*)b + kT966Interior);
        if (in == 0) return 0;
        char* lay = in + kT966Layout;
        ((T966SetNameFn)((*(void***)lay)[kT966VtSetName / 8]))(lay, s);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* ONE RE-RUN OF A BUILDING'S RESIDENTS, MAIN THREAD - the re-offer's and the town refill's one copy: Kenshi's populateBuilding
   through WorldGenRerunPopulate inside this run's own slot (its made / pending and asked / reached counts, readable
   until the next run), the building-state step skipped when it already ran for the building (atLoad 1), and this run's
   own add to the town's resident budget undone. Returns WorldGenRerunPopulate's answer (1 ran, 0 set aside, -1 no
   original or a fault); *st and *pa name the state step and the budget for the caller's line. */
static int T392RerunBuilding(void* town, void* factory, void* b, const Sector& s, int atLoad, std::string* st, std::string* pa, const T1099Bld* bld)
{
    int b0n = 0; float b0f = 0.0f; const int b0ok = T392ResBudgetPod(town, &b0n, &b0f);   /* the town's resident budget right before this SECOND engine call (decomp_57ed90:198-199 adds to it) */
    int rr0 = -1, rd0 = -1, rr1 = -1, rd1 = -1;
    T515RuinPod(b, &rr0, &rd0);
    const long long skip0 = g_t515RerunSkipped;
    g_t515RerunBld = b; g_t515RerunAtLoad = atLoad;   /* detour_bldState skips the step for this building when it ran at load */
    g_t580RunMade = 0; g_t580RunPending = 0; g_t581RunAsked = 0; g_t581RunReached = 0; g_t580RunSx = s.x; g_t580RunSy = s.y; T1099SlotSet(bld); g_t580RunTid = ::GetCurrentThreadId();   /* this re-run's own slot (T-1099: and its building, when the re-offer names one) */
    /* T-966: a building loaded from a save keeps its saved pieces - when the engine call's switch-on would load the plan over
       them (layouthold::Decide), the plan name is blank for the call and put back right after it. WorldGenRerunPopulate catches
       a fault inside the engine call, so the line after it always runs. */
    char planName[layouthold::kNameCap]; unsigned long long planLen = 0; int planWhy = layouthold::kWhyUnread;
    T966PlanReadPod(b, planName, &planLen, &planWhy);
    if (planWhy >= 0 && planWhy < layouthold::kWhyCount) ++g_t966Why[planWhy];
    int planHeld = 0, planBack = -1;
    if (layouthold::Holds(planWhy)) { const std::string blank; planHeld = T966SetNamePod(b, &blank); if (planHeld == 0) ++g_t966SetFault; }
    const int r = WorldGenRerunPopulate(factory, b);   /* the entry stays until the run actually happened */
    if (planHeld != 0) { const std::string back(planName, (size_t)planLen); planBack = T966SetNamePod(b, &back); if (planBack == 0) ++g_t966RestoreFault; }
    if (planHeld != 0 || planWhy == layouthold::kWhyNotSaved || planWhy == layouthold::kWhyNameLong || (layouthold::Holds(planWhy) && planHeld == 0))
    {
        char kb[96]; kb[0] = 0;
        if (ObjectPositionKey(b, kb, (int)sizeof kb, "", 3, 1) == 0) kb[0] = 0;   /* 3: not booked as a box key; 1: the position by plain field read */
        kb[sizeof kb - 1] = 0;
        SW_RATELOG(s_rlT966Lines, "[TOWN] rerun plan", 0, 0, "[TOWN] rerun plan " + std::string(planHeld != 0 ? "load held" : "load not held") + " building=" + std::string(kb[0] != 0 ? kb : "?")
                    + " why=" + std::string(layouthold::WhyName(planWhy)) + (planHeld != 0 ? " plan='" + std::string(planName) + "' restored=" + N(planBack) : std::string())
                    + (layouthold::Holds(planWhy) && planHeld == 0 ? std::string(" setFault=1") : std::string()) + " ran=" + N(r)
                    + "");
    }
    g_t580RunTid = 0;
    g_t1099RunBld = 0;
    g_t515RerunBld = 0; g_t515RerunAtLoad = 0;
    T515RuinPod(b, &rr1, &rd1);
    *st = " stateAtLoad=" + N(atLoad) + " stateSkipped=" + N(g_t515RerunSkipped - skip0)
                           + " ruin=" + N(rr0) + "->" + N(rr1) + " doors=" + N(rd0) + "->" + N(rd1);
    if (r == 1)
    {
        /* undo EXACTLY this re-run's own add, so every game keeps its one load-time add.
           Only when the int and the float moved by the same positive amount; otherwise the fields are left alone. */
        int b1n = 0; float b1f = 0.0f;
        if (b0ok == 0 || T392ResBudgetPod(town, &b1n, &b1f) == 0) { ::InterlockedIncrement64(&g_t392RerunPopUnread); *pa = " popAdd=unread popUndone=unread"; }
        else
        {
            const long long dn = (long long)b1n - (long long)b0n;
            const double df = (double)b1f - (double)b0f;
            ::InterlockedExchangeAdd64(&g_t392RerunPopAdd, dn);
            const long long u = townreoffer::RerunPopUndo(dn, df);
            if (u > 0 && T392ResBudgetSetPod(town, (int)((long long)b1n - u), b0f) != 0) { ::InterlockedIncrement64(&g_t392RerunPopUndone); ::InterlockedExchangeAdd64(&g_t392RerunPopUndoneSum, u); *pa = " popAdd=" + N(dn) + " popUndone=" + N(u); }
            else if (u > 0) { ::InterlockedIncrement64(&g_t392RerunPopUnread); *pa = " popAdd=" + N(dn) + " popUndone=unread"; }
            else if (dn == 0 && df == 0.0) *pa = " popAdd=0 popUndone=0";   /* nothing was added: nothing to undo */
            else { ::InterlockedIncrement64(&g_t392RerunPopMismatch); *pa = " popAdd=" + N(dn) + " popUndone=mismatch"; }
        }
    }
    return r;
}
/* ONE BUILDING OF THE RESIDENTS RE-OFFER, MAIN THREAD - the check-up's steps for one waiting building (T392ReofferResidents runs it
   for each key it picked; a purchase runs it for the house being bought - TownGenBuyHeld, owner 809 b). Returns townreoffer::kOne*, what
   it did; *o1 names the gate's decision (gate: townreoffer::kRe*, -1 the test lever, -2 not reached), owedpop's act (-1 not reached),
   the engine run's answer (ran: T392RerunBuilding's, -2 not run) and what that run made (made, -1 not run). */
struct T392OneOut { int gate; int act; int ran; long long made; T392OneOut() : gate(-2), act(-1), ran(-2), made(-1) {} };
static int T392ReofferOne(void* town, void* factory, const std::string& sid, const std::string& key, const T392ResPend& row, int rSx, int rSy, T392OneOut* o1)
{
    const Sector s = SectorOf(row.x, row.z);
    void* const b = ObjectByPositionKey(key.c_str());
    const int found = (b != 0) ? 1 : (ObjectByPositionKeyVerdict() == 1 ? 0 : -1);   /* 0 = kObjKeyNone: a complete search of the live zones found no such building */
    void* bt = 0;
    if (b == 0 || T515BldTemplatePod(b, &bt) == 0) bt = 0;   /* not read: only a note whose home key names the building holds it */
    char holderW[192]; holderW[0] = 0;   /* the note that holds, named on the wait line */
    /* T-698: a note holds THIS building only - its record's home key is the building's key, or it is a keyless note of the
       building's template at the building (StoreBuildingPeoplePending); a note of the town homed elsewhere does not */
    const int pend = StoreBuildingPeoplePending(sid.c_str(), key.c_str(), bt, row.x, row.z, rSx >= 0 ? rSx : s.x, rSx >= 0 ? rSy : s.y, holderW, 192) == townpending::kTownHeld ? 1 : 0;
    holderW[191] = 0;
    std::string extra = " building=" + key;
    if (g_owedLever != 0) { o1->gate = -1; T392ReofferLog("residents", sid, "waiting", extra + " why=test-lever"); return townreoffer::kOneWait; }
    int held = 0, loadedR = 0;
    const int may = T392MayAt(s, &held, &loadedR);   /* T-392 fold: the load-time gate's own decision */
    T1076ReJudge("res|" + key, loadedR);   /* T-1076: judged once the area is kept here (decision 1556 fold 2) */
    const int d0 = townreoffer::Decide(T392SectorLive(s.x, s.y) ? 1 : 0, 0, 0, pend, may, held);
    const int d = T1261HolderConfirmedWait(d0, held, s);   /* T-1261 fold: another game's answer only once its naming is confirmed */
    o1->gate = d;
    if (d != townreoffer::kReGenerate && d != townreoffer::kReOther)
    {
        if (pend != 0) T591WaitLine(sid, key, holderW, row.pendAside);   /* each wait on a note is counted, the first 20 named */
        T392ReofferLog("residents", sid, "waiting", extra + (d != d0 ? std::string(" why=holder-unconfirmed") : std::string())); return townreoffer::kOneWait;
    }
    int claim = 0;
    const int stored = OwedStored(owedpop::kKindResidents, key, &claim);
    if (stored != 0) extra += " owed=" + N(stored) + " claim=" + owedpop::ClaimName(claim);
    const int settling = OwedSettling(owedpop::kKindResidents, key);   /* made here and not settled yet - left alone */
    if (settling != 0) extra += " settling=made-here";
    const int has = (b != 0) ? T392BuildingHasResidents(town, b, 1) : owedpop::kHasNoBuilding;   /* the live read, at the moment of commitment; a negative code says why it could not tell */
    /* T-581: owedpop::Commit - an owed row is made only by the game the world server gave it to */
    const int act = owedpop::Checkup(settling, d, found, has, stored, claim);
    o1->act = act;
    T798WhyStep(sid, key, (act == owedpop::kActWait && settling == 0 && d == townreoffer::kReGenerate && found != 0) ? has : 0);   /* the wait's reason, per building, when it changes (found -1: building-not-found) */
    if (act == owedpop::kActWait) { T392ReofferLog("residents", sid, "waiting", extra + (has < 0 ? std::string(" why=") + owedpop::HasName(has) : std::string())); return townreoffer::kOneWait; }
    if (act == owedpop::kActClaim) { OwedSendClaim(owedpop::kKindResidents, key); T392ReofferLog("residents", sid, "waiting", extra + " asked=claim"); return townreoffer::kOneClaim; }
    if (act == owedpop::kActDoneGone || (act == owedpop::kActForget && found == 0))
    {
        T392ResErase(key.c_str());
        if (act == owedpop::kActDoneGone) OwedSendDone(owedpop::kKindResidents, key, owedpop::kWhyGone);
        ::InterlockedIncrement64(&g_t392ReGone); T392ReofferLog("residents", sid, "gone", extra); return townreoffer::kOneGone;
    }
    if (act == owedpop::kActDoneHas || (act == owedpop::kActForget && has > 0))   /* T-438: the furniture and faction were set at load; only the squads were left, and they are here */
    {
        T392ResErase(key.c_str());
        if (act == owedpop::kActDoneHas) OwedSendDone(owedpop::kKindResidents, key, owedpop::kWhyHas);
        ::InterlockedIncrement64(&g_t392ReHasRes); ::InterlockedIncrement64(&g_t392ReOther); T392ReofferLog("residents", sid, "answered-other", extra + " why=has-residents"); return townreoffer::kOneHas;
    }
    /* T-438 (a) (t438-a-towngen, manager 2026-10-02): another game holds the area - the furniture and faction were set by the
       set-aside run at load, so the entry is erased WITHOUT a second engine call (it would add the town's resident budget again
       and refuse its own group). The other game's residents arrive as copies. */
    if (act == owedpop::kActForget) { T392ResErase(key.c_str()); ::InterlockedIncrement64(&g_t392ReOther); T392ReofferLog("residents", sid, "answered-other", extra + (has < 0 ? " why=other-holds residents=unread ran=no" : " why=other-holds ran=no")); return townreoffer::kOneOther; }
    /* kActMake: this game holds the area with the zone live, the building has no residents, and the row is this game's (or
       only this game knows the work) */
    char tsN[96];
    if (T1090TemplateNobody(b, tsN, (int)sizeof tsN) != 0)
    {
        /* T-1090: the building's template makes nobody - no engine run; it ends as a run that chose no residents ends (an owed row: DONE empty) */
        T392ResErase(key.c_str());
        if (stored == 1) OwedSendDone(owedpop::kKindResidents, key, owedpop::kWhyEmpty);
        ++g_t1090ReofferNobody;
        o1->made = 0;
        T1090NobodyLine("reoffer", key, "[TOWN] reoffer kind=residents town=" + sid + " result=answered-empty why=template-nobody bld=" + key + " template=" + std::string(tsN)
                        + " owed=" + N((long long)stored) + (stored == 1 ? " (DONE empty sent)" : " (its entry ends)") + " (first per building; templateNobody[..,reoffer] counts all)");
        return townreoffer::kOneMade;
    }
    int atLoad = 1;   /* T-515: read LIVE under the lock - the step may have marked the entry after this check-up copied its rows; an owed row with no entry here: 1 (above) */
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    { const std::map<std::string, T392ResPend>::const_iterator e = g_t392Res.find(key); if (e != g_t392Res.end()) atLoad = e->second.stateAtLoad; }
    ::LeaveCriticalSection(&g_tgLock);
    std::string st, pa;
    const long long skip805 = g_t805RerunSkipped;   /* LOW 8: a player's house is skipped inside the run (TownGenPlayerHouseSkip) */
    T1099Bld bb; bb.sid = sid.c_str(); bb.key = key.c_str(); bb.bt = bt; bb.x = row.x; bb.z = row.z; bb.ax = rSx >= 0 ? rSx : s.x; bb.ay = rSx >= 0 ? rSy : s.y;   /* T-1099: the decision's own arguments, above */
    const int r = T392RerunBuilding(town, factory, b, s, atLoad, &st, &pa, &bb);   /* the entry stays until the run actually happened */
    const int phSkip = (g_t805RerunSkipped != skip805) ? 1 : 0;
    o1->ran = r;
    if (r < 0) { T392ResErase(key.c_str()); if (stored != 0) OwedSendDone(owedpop::kKindResidents, key, owedpop::kWhyFault); ::InterlockedIncrement64(&g_t392ReFault); T392ReofferLog("residents", sid, "fault", extra); return townreoffer::kOneFault; }   /* an owed row is handed back and tried again, spaced; work only this game knows is not retried */
    if (r == 0) { T392ReofferLog("residents", sid, "waiting", extra); return townreoffer::kOneAside; }   /* refused again: the entry is still there (the gate counted the repeat) */
    {
        /* T-580's per-run slot says what this re-run made; owedpop::AfterRerun says what the owed row does with it (T-581) */
        const long long madeR = g_t580RunMade, pendR = g_t580RunPending;
        o1->made = madeR;
        const int keep = townpending::RerunKeep(madeR, pendR);
        int kept = 0;
        if (keep != 0) { TgLockInit(); ::EnterCriticalSection(&g_tgLock); kept = ++g_t580KeptByKey[key]; ::LeaveCriticalSection(&g_tgLock); ++g_t580RerunKept; }
        const long long refusedR = g_t581RunAsked - g_t581RunReached;
        const int after = owedpop::AfterRerun(madeR, keep, keep != 0 ? townpending::KeptGiveUp(kept) : 0, stored, refusedR);
        if (after == owedpop::kRunRelease)   /* nothing made, refused for another cause: the entry stays, the row is handed back like a lost hold */
        {
            OwedSendKey(owedpop::kOpRelease, owedpop::kKindResidents, key, " why=refused-in-rerun refused=" + N(refusedR));
            T392ReofferLog("residents", sid, "waiting", extra + " why=refused-in-rerun made=0 refused=" + N(refusedR));
            return townreoffer::kOneRelease;
        }
        if (after == owedpop::kRunKeep)   /* T-580: no residents made - the entry stays, up to the bound; an owed row stays this game's (no DONE) */
        {
            if (kept == 1) DebugLog("[TOWN] reoffer kind=residents town=" + sid + " result=waiting why=notebook-pending-in-rerun" + extra + " made=0 refused=" + N(pendR) + pa + st
                                    + " (the entry stays; first only per building; parked after " + N((long long)townpending::kMaxKeptReruns) + " such re-runs until the refusing note no longer holds the building)");
            return townreoffer::kOneKept;
        }
        if (after == owedpop::kRunGiveUpRelease || after == owedpop::kRunGiveUpLocal)
        {
            /* T-1099: PARKED under the note that refused the run, not dropped: the entry stays (the check-up, a purchase and the repair skip
               a parked building) and an owed row is handed back (RELEASE) so another holder may offer it; the end of every pending-notes
               publish un-parks it once that note no longer holds the building (TownGenUnparkAfterPublish), and the check-up offers it again */
            const std::string note = townpending::NoteIdOfHolder(std::string(g_t1099RunHolder));
            T1099ParkRow pr; pr.sid = sid; pr.note = note; pr.bt = bt; pr.x = row.x; pr.z = row.z; pr.ax = rSx >= 0 ? rSx : s.x; pr.ay = rSx >= 0 ? rSy : s.y;
            TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_t1099Parked[key] = pr; ::LeaveCriticalSection(&g_tgLock);
            ++g_t580RerunGivenUp; ++g_t1099ParkN;
            if (after == owedpop::kRunGiveUpRelease) OwedSendKey(owedpop::kOpRelease, owedpop::kKindResidents, key, " why=notebook-pending-in-rerun parked");
            DebugLog("[TOWN] reoffer kind=residents town=" + sid + " result=parked why=notebook-pending-in-rerun" + extra + " reruns=" + N((long long)kept)
                     + " note=" + (note.empty() ? std::string("?") : note) + " holder=" + std::string(g_t1099RunHolder[0] != 0 ? g_t1099RunHolder : "?")
                     + " - offered again once that note no longer holds the building" + (after == owedpop::kRunGiveUpRelease ? std::string(" (owed row handed back)") : std::string()));
            return townreoffer::kOneGivenUp;
        }
        T392ResErase(key.c_str());   /* it ran: a squad was made, or the engine chose none and nothing refused it */
        if (after == owedpop::kRunDoneMade) OwedSettleNote(owedpop::kKindResidents, key);   /* made once, here (the run's made count > 0): DONE made goes at this game's next finished save */
        else if (after == owedpop::kRunDoneEmpty) OwedSendDone(owedpop::kKindResidents, key, owedpop::kWhyEmpty);   /* the engine chose no residents and nothing refused one */
        extra += " made=" + N(madeR);
        if (phSkip != 0) extra += std::string(" why=player-house (the residents step was skipped: a player owns the building; the entry ends")
                                  + (after == owedpop::kRunDoneEmpty ? ", the owed row's DONE goes as empty)" : ")");
    }
    ::InterlockedIncrement64(&g_t392ReGen); T392ReofferLog("residents", sid, phSkip != 0 ? "answered-player-house" : "generated", extra + pa + st);   /* T-438 (b): only a GENERATE re-offer reaches the re-run (ReofferRunsPopulate); LOW 8: a player's house skipped inside the run has its own result */
    return phSkip != 0 ? townreoffer::kOnePlayerHouse : townreoffer::kOneMade;
}
static void T392ReofferResidents(void* town, const std::string& sid)
{
    void* factory = g_t392Factory;
    if (factory == 0) factory = OwedWorldFactoryPod();   /* T-581: a world whose zones all loaded from their saves ran no populateBuilding */
    if (factory == 0) return;
    std::vector<std::string> keys; std::vector<T392ResPend> rows;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    {
        /* T-581: this game's own set-aside entries for the town, and every owed row for it this game has no entry for (a zone saved
           before its residents were made, here or on another game). An owed row's building-state step ran when its zone was first
           loaded on this game - set aside, refused or made - so the re-run never repeats it (stateAtLoad 1). */
        std::map<std::string, T392ResPend> view;
        for (std::map<std::string, T392ResPend>::const_iterator it = g_t392Res.begin(); it != g_t392Res.end(); ++it) if (it->second.sid == sid && g_t1099Parked.count(it->first) == 0) view[it->first] = it->second;   /* T-1099: a parked building waits for its note */
        for (owedpop::Table::const_iterator o = g_owed.begin(); o != g_owed.end(); ++o)
            if (o->second.kind == owedpop::kKindResidents && o->second.sid == sid && view.find(o->second.key) == view.end()
                && g_t1099Parked.count(o->second.key) == 0)   /* T-1099: a parked building waits for its note (the row was handed back) */
            { T392ResPend p; p.sid = sid; p.x = o->second.x; p.z = o->second.z; p.stateAtLoad = 1; view[o->second.key] = p; }
        /* T-392 fold (review MED): ROUND-ROBIN - start just after the last key this town's check-up looked at and wrap once, so
           every waiting building is looked at however many wait; at most 8 per check-up */
        std::string after;
        { const std::map<std::string, std::string>::const_iterator c = g_t392ResCursor.find(sid); if (c != g_t392ResCursor.end()) after = c->second; }
        const std::map<std::string, T392ResPend>::const_iterator start = after.empty() ? view.begin() : view.upper_bound(after);
        for (std::map<std::string, T392ResPend>::const_iterator it = start; it != view.end() && keys.size() < 8; ++it) { keys.push_back(it->first); rows.push_back(it->second); }
        for (std::map<std::string, T392ResPend>::const_iterator it = view.begin(); it != start && keys.size() < 8; ++it) { keys.push_back(it->first); rows.push_back(it->second); }
        if (!keys.empty()) g_t392ResCursor[sid] = keys.back();
    }
    ::LeaveCriticalSection(&g_tgLock);
    if (keys.empty()) return;
    /* T-580: decision 34 is asked for the TOWN's area, as the creation gate the re-run goes through asks it (one rule, one area);
       the building's area stands in only when the town's will not read, as the gate falls back to the spawn position. */
    float tpR[3] = { 0, 0, 0 }; int rSx = -1, rSy = -1;
    if (TownPosPod(town, tpR) != 0) { const Sector ts = SectorOf(tpR[0], tpR[2]); rSx = ts.x; rSy = ts.y; }
    for (size_t i = 0; i < keys.size(); ++i)
    {
        T392OneOut o1;
        T392ReofferOne(town, factory, sid, keys[i], rows[i], rSx, rSy, &o1);
    }
}
/* T-1099 - UN-PARK, MAIN THREAD (the end of every pending-notes publish, store.cpp PublishPendingTowns, and every frame that keeps the published list): only the parked list is walked.
   A building whose note no longer holds it by the building's own question, asked with the decision's arguments (the note gone, released,
   no longer homed there, or another note named), is un-parked: its kept count starts again and the town's next check-up offers it as any
   waiting building (its own decision waits on a note that still holds it, without a run). */
static void T1099UnparkWalk()
{
    if (g_mainThread == 0 || ::GetCurrentThreadId() != g_mainThread) return;
    std::vector<std::pair<std::string, T1099ParkRow> > parked;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    for (std::map<std::string, T1099ParkRow>::const_iterator it = g_t1099Parked.begin(); it != g_t1099Parked.end(); ++it) parked.push_back(*it);
    ::LeaveCriticalSection(&g_tgLock);
    for (size_t i = 0; i < parked.size(); ++i)
    {
        const std::string& key = parked[i].first;
        const T1099ParkRow& p = parked[i].second;
        char holder[192]; holder[0] = 0;
        const int a = StoreBuildingPeoplePending(p.sid.c_str(), key.c_str(), p.bt, p.x, p.z, p.ax, p.ay, holder, 192);
        holder[191] = 0;
        if (townpending::ParkStays(a, p.note, std::string(holder)) != 0) continue;
        bool erased = false;
        TgLockInit(); ::EnterCriticalSection(&g_tgLock);
        erased = g_t1099Parked.erase(key) != 0;
        if (erased) g_t580KeptByKey.erase(key);
        ::LeaveCriticalSection(&g_tgLock);
        if (!erased) continue;
        ++g_t1099UnparkN;
        DebugLog("[TOWN] reoffer kind=residents town=" + p.sid + " result=unparked building=" + key + " note=" + (p.note.empty() ? std::string("?") : p.note)
                 + " now=" + std::string(a == townpending::kTownHeld ? "held by " + std::string(holder) : a == townpending::kTownElsewhere ? "listed elsewhere" : "not listed")
                 + " - the town's next check-up offers it again");
    }
}
/* OWNER DECISIONS 809 b / 813 b - A PURCHASE OF A HOUSE WHOSE RESIDENTS ARE ON HOLD, MAIN THREAD (build.cpp's buy-callback detour,
   and BdCopyOneBody before it applies another game's purchase). The house's waiting entry - this game's own, else an owed residents row
   for its key - is offered NOW through the check-up's own steps (T392ReofferOne: the same gate, so it may set the residents aside
   again or forget them), inside the T-580 run slot whose creations are kept (g_t805BuyCap), so the engine's own purchase finds the
   groups made by their home and rehomes them. Anything but a run or residents already there (townreoffer::BuyHeldDrops) ERASES the
   entry - the purchase goes on without them (owner 813 b) - and the line says so. -1 off the main thread, 0 no waiting entry for the
   house, else the kOne* outcome. */
static int T805BuyHeld(void* b)
{
    if (g_mainThread == 0 || ::GetCurrentThreadId() != g_mainThread) return -1;
    g_t805BuyCapN = 0;
    if (b == 0 || (T392ResCount() == 0 && OwedRowCount() == 0)) return 0;
    char k[kT392KeyRoom]; k[0] = 0;
    if (T392Key(b, k) == 0) return 0;   /* no key: no entry can name it */
    const std::string key(k);
    T392ResPend row; int has = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    {
        const std::map<std::string, T392ResPend>::const_iterator e = g_t392Res.find(key);
        if (e != g_t392Res.end()) { if (g_t1099Parked.count(key) == 0) { row = e->second; has = 1; } }   /* T-1099: a parked building waits for its note */
        else
            for (owedpop::Table::const_iterator o = g_owed.begin(); o != g_owed.end(); ++o)   /* as the check-up's view: an owed row this game has no entry for */
                if (o->second.kind == owedpop::kKindResidents && o->second.key == key
                    && g_t1099Parked.count(key) == 0)
                { row.sid = o->second.sid; row.x = o->second.x; row.z = o->second.z; row.stateAtLoad = 1; has = 1; break; }
    }
    int wasParked = 0;
    if (has == 0 && g_t1099Parked.count(key) != 0) { g_t1099Parked.erase(key); wasParked = 1; }   /* bought while parked: the purchase goes on without its residents (owner 813 b) */
    ::LeaveCriticalSection(&g_tgLock);
    if (wasParked != 0)
    {
        T392ResErase(key.c_str());
        DebugLog("[TOWN] buy of a parked building key=" + key + ": its waiting residents dropped and the park cleared - the purchase goes on without them");
        return 0;
    }
    if (has == 0) return 0;
    ++g_t805BuyAsked;
    void* const town = TownOfBuilding(b);
    void* factory = g_t392Factory;
    if (factory == 0) factory = OwedWorldFactoryPod();
    T392OneOut o1;
    int a = townreoffer::kOneCannot;
    if (g_on && !RoleIsSingle() && town != 0 && factory != 0)
    {
        float tpR[3] = { 0, 0, 0 }; int rSx = -1, rSy = -1;
        if (TownPosPod(town, tpR) != 0) { const Sector ts = SectorOf(tpR[0], tpR[2]); rSx = ts.x; rSy = ts.y; }
        g_t805BuyCapN = 0; g_t805BuyCapOn = 1;
        a = T392ReofferOne(town, factory, row.sid, key, row, rSx, rSy, &o1);
        g_t805BuyCapOn = 0;
    }
    const int drop = townreoffer::BuyHeldDrops(a);
    if (drop != 0)
    {
        T392ResErase(key.c_str()); ++g_t805BuyDropped;
        int stored = 0;   /* a row the world server gave THIS game: ended as 'empty', as a run that finds the house a player's ends it (only its holder may end it) */
        TgLockInit(); ::EnterCriticalSection(&g_tgLock);
        { const owedpop::Table::const_iterator it = g_owed.find(owedpop::TableKey(owedpop::kKindResidents, key)); stored = (it != g_owed.end() && it->second.claimant == (int)owedpop::kClaimYou) ? 1 : 0; }
        ::LeaveCriticalSection(&g_tgLock);
        if (stored != 0) OwedSendDone(owedpop::kKindResidents, key, owedpop::kWhyEmpty);
    }
    else ++g_t805BuyKept;
    if (const int sw_qd = (++g_t805BuyLines, QuietLogDecide(&s_rlT805BuyLines, "[TOWN] buy held key", LogKeyOf(key), LogKeyText(key))))
        RateLogOut(sw_qd, "[TOWN] buy held key=" + key + " gate=" + townreoffer::GateWord(o1.gate) + " act=" + townreoffer::OneWord(a)
                 + " ran=" + (o1.ran == -2 ? std::string("no") : N((long long)o1.ran)) + " made=" + N(o1.made < 0 ? 0 : o1.made)
                 + (drop != 0 ? std::string(" - dropped: the purchase goes on without these residents")
                              : std::string(" - made before the purchase; the engine's purchase rehomes them"))
                 + (town == 0 ? " town=none" : "") + (factory == 0 ? " factory=none" : ""));
    return a;
}
/* the groups the last TownGenBuyHeld run made (valid until the next call). MAIN THREAD */
static int T805BuyHeldGroups(void** out, int cap)
{
    if (out == 0 || cap <= 0 || g_mainThread == 0 || ::GetCurrentThreadId() != g_mainThread) return 0;
    int n = 0;
    for (unsigned i = 0; i < g_t805BuyCapN && n < cap; ++i) out[n++] = g_t805BuyCap[i];
    return n;
}
static void T392RepairEmpty(void* town, const std::string& sid);   /* T-798 (c): defined with the town refill's building test below */
static void T392Reoffer(void* town)
{
    if (town == 0 || !g_on || RoleIsSingle()) return;
    if (::GetCurrentThreadId() != g_mainThread) return;
    if (g_linkedCached == 0) return;   /* T-1342: not linked, or the opening tables are still on their way: the owed rows are not in yet, and an area map alone must not settle what is set aside (it would be let go untold) */
    OwedFlush();   /* T-581: this game's set-aside work reaches the world server before anything is decided about it */
    const size_t owedRows = OwedRowCount();
    const bool barLocal = orig_barFlies != 0 && BarPendHas(town);
    const bool resAny = T392ResCount() != 0 || owedRows != 0;
    char sid[128];
    if (TownSidPod(town, sid, 128) == 0) return;
    const std::string key(sid);
    ::InterlockedIncrement64(&g_t798Checkup);   /* a new check-up round for T798GroupFaultStep */
    if (barLocal || resAny)
    {
        const bool barOwed = orig_barFlies != 0 && (barLocal || OwedBarHas(sid));   /* T-581: or the town's first roll is an owed row */
        if (barOwed) T392ReofferBar(town, key);
        if (resAny) T392ReofferResidents(town, key);
    }
    /* T-798 (c): also with nothing set aside - a teardown or a zone saved while its residents waited lost the entries, and a world
       older than them never had any. A building set aside here is offered from a later check-up, after its ADD (sent just below). */
    T392RepairEmpty(town, key);
    OwedFlush();   /* T-581: the DONEs this check-up queued; T-798: the ADDs of buildings the repair set aside */
}
static void T392Teardown()
{
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_t392Res.clear(); g_t392ResCursor.clear(); g_t798WhyLogged.clear(); g_t798GroupFaults.clear(); g_t392RepairCursor.clear(); g_t392Repaired.clear(); g_t392AsideTowns.clear(); g_repairReopenAsked.clear(); g_t392DeferLogged.clear(); g_t392WaitLogged.clear(); g_t392AsideLogged.clear(); g_owedBars.clear(); g_owedBarSettled.clear(); g_t805Logged.clear(); g_t1076Loading.clear(); g_t1076LoadingBars.clear(); /* T-1076 */ ::LeaveCriticalSection(&g_tgLock);   /* T-581: this game's own owed work belongs to the world that set it aside; the world server's rows stay */
    g_t392Factory = 0; g_t392PopTid = 0; g_t392PopAside = 0;
    /* the people this world made are gone with it unless a save asked for after their make is still being written
       (owedpop::SettleKeep: that save settles them when it finishes, or OwedTick drops them when it does not); a dropped row stays
       owed (a held one is handed back by OwedTick once this game no longer holds its area live) and is made again */
    size_t dropped = 0, kept = 0;
    const long inFlight = StoreSaveInFlightSeq(0);
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    for (owedpop::SettleSet::iterator it = g_owedSettle.begin(); it != g_owedSettle.end(); )
    {
        if (it->second.closed == 0) { it->second.closed = 1; it->second.closeSeq = inFlight; }   /* a make kept from an earlier close keeps its own bound */
        if (owedpop::SettleKeep(1, it->second.seq, StoreSaveInFlightSeq(it->second.closeSeq)) != 0) { ++kept; ++it; } else { ++dropped; g_owedSettle.erase(it++); }
    }
    g_owedSettleDropped += (long long)dropped;
    ::LeaveCriticalSection(&g_tgLock);
    if (dropped != 0 || kept != 0)
        OwedLine("[OWED] world closed with " + N((long long)dropped) + " made row(s) no save holds - they stay owed and are made again by the game holding the area; "
                 + N((long long)kept) + " kept for the save still being written (asked for as request " + N((long long)inFlight) + ")");
}
/* T-581: MAIN THREAD (TownGenTick), once a second. This game's own work goes up; a row this game holds is handed back the moment
   this game no longer holds its area with the zone live (owedpop::KeepClaim), so the game that does can make it. */
static void OwedTick()
{
    if (RoleIsSingle()) return;
    static DWORD last = 0; const DWORD now = ::GetTickCount();
    if (now - last < 1000) return;
    last = now;
    OwedFlush();
    std::vector<std::string> lapsed;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    for (owedpop::SettleSet::iterator it = g_owedSettle.begin(); it != g_owedSettle.end(); )   /* a closed world's make whose save ended without settling it - link up or not */
    {
        if (owedpop::SettleKeep(it->second.closed, it->second.seq, it->second.closed != 0 ? StoreSaveInFlightSeq(it->second.closeSeq) : 0) != 0) ++it;
        else { lapsed.push_back(it->first); ++g_owedSettleDropped; g_owedSettle.erase(it++); }
    }
    ::LeaveCriticalSection(&g_tgLock);
    for (size_t i = 0; i < lapsed.size(); ++i) OwedLine("[OWED] " + lapsed[i] + ": made in a world since closed, and the save asked for after it ended without settling it - owed again");
    if (g_linkedCached == 0) return;
    std::vector<owedpop::Row> mine; std::vector<int> mineSettling; std::vector<owedpop::Settle> again;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    for (owedpop::Table::const_iterator it = g_owed.begin(); it != g_owed.end(); ++it)
        if (it->second.claimant == (int)owedpop::kClaimYou) { mine.push_back(it->second); mineSettling.push_back(g_owedSettle.find(it->first) != g_owedSettle.end() ? 1 : 0); }
    for (owedpop::SettleSet::const_iterator it = g_owedSettle.begin(); it != g_owedSettle.end(); ++it)   /* a made row read nobody's (the link came back) is asked for again */
    { const owedpop::Table::const_iterator r = g_owed.find(it->first); if (r != g_owed.end() && owedpop::SettleStep(1, it->second.held, r->second.claimant) == owedpop::kSetReclaim) again.push_back(it->second); }
    ::LeaveCriticalSection(&g_tgLock);
    for (size_t i = 0; i < again.size(); ++i) { ++g_owedReclaims; OwedSendKey(owedpop::kOpClaim, again[i].kind, again[i].key, " why=made-here-not-saved"); }
    {   /* T-1363 (fold 1, review 4a / 4b): a make whose area this game no longer holds (MineHeldTS 0; -1 / -2 not known - it waits) while
           the map names ANOTHER holder (HeldByOtherTS 1), before a record of that area written after the make was accepted, goes back as
           DONE fault (owedpop::SettleFaultDue; the counted retry, kTriesMax) - at once when no write went out after the make, else after
           owedpop::kSettleFaultGraceMs from the hold's end (owedpop::SettleHoldClock) with no echo. Nobody holding it: it waits (the world
           close lapses it). The map reads are taken outside g_tgLock (each takes g_heldLock), then the live row is judged under it. */
        std::vector<owedpop::Settle> waitEcho, fault; std::vector<int> wMine, wOther;
        TgLockInit(); ::EnterCriticalSection(&g_tgLock);
        for (owedpop::SettleSet::const_iterator it = g_owedSettle.begin(); it != g_owedSettle.end(); ++it) if (!it->second.area.empty() && it->second.echoed == 0) waitEcho.push_back(it->second);
        ::LeaveCriticalSection(&g_tgLock);
        for (size_t i = 0; i < waitEcho.size(); ++i)
        {
            Sector s; s.x = waitEcho[i].ax; s.y = waitEcho[i].ay;
            wMine.push_back(MineHeldTS(s)); wOther.push_back(HeldByOtherTS(s));
        }
        TgLockInit(); ::EnterCriticalSection(&g_tgLock);
        for (size_t i = 0; i < waitEcho.size(); ++i)
        {
            const owedpop::SettleSet::iterator e = g_owedSettle.find(owedpop::TableKey(waitEcho[i].kind, waitEcho[i].key));
            if (e == g_owedSettle.end() || e->second.echoed != 0) continue;
            owedpop::SettleHoldClock(&e->second, wMine[i], (unsigned)now);
            if (owedpop::SettleFaultDue(e->second, wMine[i], wOther[i], (unsigned)now) != 0) { fault.push_back(e->second); g_owedSettle.erase(e); ++g_owedSettleDropped; }
        }
        ::LeaveCriticalSection(&g_tgLock);
        for (size_t i = 0; i < fault.size(); ++i)
        {
            const std::string tk = owedpop::TableKey(fault[i].kind, fault[i].key);
            const std::string after = fault[i].wrote == 0 ? std::string("no write of it went out after the make")
                                                         : "its write after the make was not echoed within " + N((long long)owedpop::kSettleFaultGraceMs) + " ms of the hold's end";
            OwedLine("[OWED] " + tk + ": this game's hold of " + fault[i].area + " ended, the map names another holder, and " + after + " (saved="
                     + N((long long)fault[i].saved) + " wrote=" + N((long long)fault[i].wrote) + ") - DONE fault, the row goes back");
            OwedSendDone(fault[i].kind, fault[i].key, owedpop::kWhyFault, false);
        }
    }
    for (size_t i = 0; i < mine.size(); ++i)
    {
        if (owedpop::SettleStep(mineSettling[i], 1, (int)owedpop::kClaimYou) == owedpop::kSetHold) continue;   /* made here and not saved - kept wherever the player goes */
        const Sector s = SectorOf(mine[i].x, mine[i].z);
        const int may = MayInventHereTS(s);   /* T-1261: the presumption answer, as before decision 1531 - keeping a claim is not making people (the making goes through the check-up's holder-only gate) */
        const int live = T392SectorLive(s.x, s.y) ? 1 : 0;
        if (owedpop::KeepClaim(live, may, (int)g_owedLever) != 0) continue;
        OwedSendKey(owedpop::kOpRelease, mine[i].kind, mine[i].key, " zoneLive=" + N(live) + " may=" + N(may) + " lever=" + N((long long)g_owedLever));
    }
}
static void OwedReset()
{
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_owed.clear(); ::LeaveCriticalSection(&g_tgLock);
    g_owedAsked.clear(); g_owedReleased.clear();
}
static ChangedLogSlot s_owedRowsChanged;   /* T-879: the [OWED] rows in= line, written in the release build only when its text changed */
static void OwedArrive(const std::vector<char>& payload)
{
    owedpop::Msg m;
    if (owedpop::Decode(payload.empty() ? 0 : &payload[0], payload.size(), &m) == 0 || (m.op != owedpop::kOpRows && m.op != owedpop::kOpGone))
    { ++g_owedBad; ErrorLog("[OWED] malformed OWED from the world server - ignored"); return; }
    if (m.op == owedpop::kOpRows)
    {
        long long mineN = 0;
        for (size_t i = 0; i < m.rows.size(); ++i)
        {
            const owedpop::Row& r = m.rows[i];
            const std::string tk = owedpop::TableKey(r.kind, r.key);
            bool grant = false, reopened = false;
            TgLockInit(); ::EnterCriticalSection(&g_tgLock);
            { const owedpop::Table::const_iterator p = g_owed.find(tk); grant = r.claimant == (int)owedpop::kClaimYou && (p == g_owed.end() || p->second.claimant != (int)owedpop::kClaimYou); }
            g_owed[tk] = r;
            if (r.kind == owedpop::kKindResidents) { const std::map<std::string, T392ResPend>::iterator l = g_t392Res.find(r.key); if (l != g_t392Res.end()) l->second.acked = 1; reopened = g_repairReopenAsked.erase(r.key) != 0; }
            else { const std::map<std::string, OwedBarLocal>::iterator l = g_owedBars.find(r.key); if (l != g_owedBars.end()) l->second.acked = 1; }
            ::LeaveCriticalSection(&g_tgLock);
            g_owedAsked.erase(tk); g_owedReleased.erase(tk);
            ++g_owedRowsIn;
            if (r.claimant == (int)owedpop::kClaimYou) ++mineN;
            if (reopened) { ++g_repairReopenAccepted; RepairReopenLine("accepted", r.key, "[OWED] reopen accepted " + OwedText(r.kind, r.key, r.sid) + " - its filled mark is lifted and the row stored; the game holding the area claims and makes it"); }
            if (grant) { ++g_owedGrants; OwedLine("[OWED] given " + OwedText(r.kind, r.key, r.sid) + " to this game (it makes it at its next town check-up while it holds the area)"); }
        }
        const std::string rowsLine = "[OWED] rows in=" + N((long long)m.rows.size()) + " thisGame's=" + N(mineN) + " table=" + N((long long)OwedRowCount());
        if (SW_CHANGEDN(s_owedRowsChanged, rowsLine, rowsLine)) OwedLine(rowsLine);
        return;
    }
    const std::string tk = owedpop::TableKey(m.kind, m.key);
    std::string sid = (m.kind == owedpop::kKindBar) ? m.key : std::string("?");
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    { const owedpop::Table::const_iterator it = g_owed.find(tk); if (it != g_owed.end()) sid = it->second.sid; }
    g_owed.erase(tk);
    const bool wasSettling = g_owedSettle.erase(tk) != 0;   /* the row is gone - nothing is left to settle */
    g_owedDoneOwed.erase(tk);   /* its DONE is answered */
    if (owedpop::GoneKeepsLocal(m.why) != 0)   /* the world server refused to store it (its cap): this game makes it as before - never sent again */
    {
        if (m.kind == owedpop::kKindResidents) { const std::map<std::string, T392ResPend>::iterator l = g_t392Res.find(m.key); if (l != g_t392Res.end()) l->second.sentGen = -1; }
        else { const std::map<std::string, OwedBarLocal>::iterator l = g_owedBars.find(m.key); if (l != g_owedBars.end()) l->second.sentGen = -1; }
    }
    else if (m.kind == owedpop::kKindResidents) { g_t392Res.erase(m.key); g_t1076Loading.erase("res|" + m.key); }   /* made, or seen there, by some game: this game's own entry ends too */
    else { g_owedBars.erase(m.key); g_owedBarSettled.insert(m.key); }
    const bool reopenNo = m.kind == owedpop::kKindResidents && owedpop::ReopenRefused(m.why) != 0;
    const bool reopenFull = m.kind == owedpop::kKindResidents && owedpop::GoneKeepsLocal(m.why) != 0 && g_repairReopenAsked.count(m.key) != 0;
    if (m.kind == owedpop::kKindResidents) g_repairReopenAsked.erase(m.key);
    if (reopenNo) g_t392Repaired.erase(m.key);   /* refused: the next repair look reads the building again, live */
    ::LeaveCriticalSection(&g_tgLock);
    g_owedAsked.erase(tk); g_owedReleased.erase(tk);
    if (owedpop::GoneKeepsLocal(m.why) != 0) ++g_owedRefusedFull; else ++g_owedGoneIn;
    if (reopenFull) ++g_repairReopenFull;
    if (reopenNo)
    {
        ++g_repairReopenRefused;
        RepairReopenLine(owedpop::WhyName(m.why), m.key, "[OWED] reopen refused " + OwedText(m.kind, m.key, sid) + " why=" + owedpop::WhyName(m.why)
                         + " - the filled mark stays; the building's repaired mark is cleared, so the next repair look reads it again live");
    }
    OwedLine("[OWED] removed " + OwedText(m.kind, m.key, sid) + " why=" + owedpop::WhyName(m.why)
             + (wasSettling ? std::string(" (made here and not saved yet - removed on another game's report)") : std::string()));
}
/* MAIN THREAD (store.cpp, once a profile save's own quick.save is on disk) - this game's own profile save `saveName`, asked for as
   save request `reqSeq`, has finished. Every make noted before that request (owedpop::SettleDue) is in that save: its row's DONE
   made is owed from now until the world server's GONE (OwedDoneOwedFlush - at once when the link is up, else on the next link). */
static void OwedSaveFinished(const std::string& saveName, long reqSeq)
{
    std::vector<owedpop::Settle> due; size_t left = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    due = owedpop::SettleDue(&g_owedSettle, reqSeq); left = g_owedSettle.size(); g_owedSettled += (long long)due.size();
    for (size_t i = 0; i < due.size(); ++i) { OwedDoneOwed d; d.kind = due[i].kind; d.key = due[i].key; g_owedDoneOwed[owedpop::TableKey(d.kind, d.key)] = d; }
    ::LeaveCriticalSection(&g_tgLock);
    OwedDoneOwedFlush();
    if (!due.empty() || left != 0)
        OwedLine("[OWED] save '" + saveName + "' finished (save request " + N((long long)reqSeq) + "): " + N((long long)due.size()) + " made row(s) settled, "
                 + N((long long)left) + " made after it was asked for still wait");
}
static std::string OwedLever(const std::string& arg)
{
    if (arg == "on" || arg == "off")
    {
        ::InterlockedExchange(&g_owedLever, arg == "on" ? 1 : 0);
        DebugLog("[OWED] owedtest aside " + arg + (arg == "on" ? " - this game sets aside every building's residents and bar roll it would make, and its town check-up makes none (TEST-ONLY)" : " - this game makes its owed work again"));
        return "ok owedtest aside " + arg;
    }
    std::vector<owedpop::Row> rows; long long localRes = 0, localBars = 0, mineN = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    for (owedpop::Table::const_iterator it = g_owed.begin(); it != g_owed.end(); ++it) rows.push_back(it->second);
    localRes = (long long)g_t392Res.size(); localBars = (long long)g_owedBars.size();
    ::LeaveCriticalSection(&g_tgLock);
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (rows[i].claimant == (int)owedpop::kClaimYou) ++mineN;
        if (i < 64) { char pb[64]; _snprintf(pb, 63, "%.0f,%.0f", rows[i].x, rows[i].z); pb[63] = 0; DebugLog("[OWED] row " + OwedText(rows[i].kind, rows[i].key, rows[i].sid) + " at=" + pb + " claim=" + owedpop::ClaimName(rows[i].claimant)); }
    }
    long long settlingN = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); settlingN = (long long)g_owedSettle.size(); ::LeaveCriticalSection(&g_tgLock);
    const std::string sum = "rows=" + N((long long)rows.size()) + " thisGame's=" + N(mineN) + " localResidents=" + N(localRes) + " localBars=" + N(localBars) + " lever=" + N((long long)g_owedLever)
                            + " settling=" + N(settlingN);
    DebugLog("[OWED] show " + sum);
    return "ok owedtest " + sum;
}
static std::string OwedReport()
{
    long long rows = 0, mineN = 0, localRes = 0, localBars = 0, queued = 0, settling = 0, doneOwed = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    rows = (long long)g_owed.size(); settling = (long long)g_owedSettle.size(); doneOwed = (long long)g_owedDoneOwed.size();
    for (owedpop::Table::const_iterator it = g_owed.begin(); it != g_owed.end(); ++it) if (it->second.claimant == (int)owedpop::kClaimYou) ++mineN;
    localRes = (long long)g_t392Res.size(); localBars = (long long)g_owedBars.size(); queued = (long long)g_owedDoneQ.size();
    ::LeaveCriticalSection(&g_tgLock);
    return " owed[rows,thisGame's,localResidents,localBars,doneQueued,added,claims,given,made,doneHas,doneGone,doneFault,released,removedIn,rowsIn,bad,sendFailed,asideOwed,asideLever,lever,doneEmpty,refusedFull,settling,settleNoted,settledAtSave,settleDropped,reclaims,doneOwed,notThisSave]="
           + N(rows) + "," + N(mineN) + "," + N(localRes) + "," + N(localBars) + "," + N(queued) + "," + N(g_owedAdds) + "," + N(g_owedClaims) + "," + N(g_owedGrants)
           + "," + N(g_owedMade) + "," + N(g_owedDoneHas) + "," + N(g_owedDoneGone) + "," + N(g_owedDoneFault) + "," + N(g_owedReleases) + "," + N(g_owedGoneIn)
           + "," + N(g_owedRowsIn) + "," + N(g_owedBad) + "," + N(g_owedSendFailed) + "," + N(g_owedAsideLoad) + "," + N(g_owedLeverAside) + "," + N((long long)g_owedLever) + "," + N(g_owedDoneEmpty) + "," + N(g_owedRefusedFull)
           + "," + N(settling) + "," + N(g_owedSettleNoted) + "," + N(g_owedSettled) + "," + N(g_owedSettleDropped) + "," + N(g_owedReclaims) + "," + N(doneOwed) + "," + N(g_owedNotThisSave);
}
static long long T392BarWaitingNow() { size_t c = 0; TgLockInit(); ::EnterCriticalSection(&g_tgLock); c = g_barPend.size(); ::LeaveCriticalSection(&g_tgLock); return (long long)c; }
/* ------------------------------------------------------------------------------------------------------------------
   AN EMPTY TOWN THAT NOTHING ACCOUNTS FOR IS REFILLED ONCE, BUILDING BY BUILDING, BY THE GAME THAT HOLDS ITS AREA; A TOWN WITH A
   RECORDED LOSS STAYS WIPED.
   The world server keeps, per town, how many of its groups were deleted and whether a game has refilled it (src/common/townrefill.h;
   TOWN_LOSS rows at WELCOME and on change, g_erLoss). Every table here is kept by the town's placed key - its own record and its place
   (ErTownId) - so of several towns of one name each has its own losses, records, hold clock and refill. At a town's check-up (main thread, one look per town per 30 s) the game that
   holds the town's area with its zone live and the town in loaded range, held for the refill's settle time, with the opening push
   and this world's record snapshot in, reads the town's residents list live and, when it is empty, the town's world records
   (StoreTownRecordTally): townrefill::RefillDecide. When it says refill and the empty-town verdict right after it (EmptyTownCheck)
   says nothing accounts for the town, the town's loaded buildings are listed by their position keys in g_tfRun - the only refill
   state, THIS game's own, dropped when the town's refill ends, when this game no longer holds the area, when the town's row shows a
   loss or a refill, and at teardown. TownFillTick decides each building at the moment of acting, a few per frame
   (townrefill::FillBuilding: the holder, the row, this game's own deletes, the building's owner, whether Kenshi's town population
   fills it, whether a loaded group or a living world record names it as home) and makes a building's residents through the
   re-offer's own call (T392RerunBuilding: populateBuilding, gated and crash-guarded, the building's state step not repeated, the
   town's resident budget kept). Kenshi's whole-town rebuild is never used for it. When no building is left to handle and one was
   filled, the town is marked refilled here and REFILLED goes to the world server (retried every tick until it is sent), so no other
   game and no restart refills it again.
   ------------------------------------------------------------------------------------------------------------------ */
const DWORD kErLookMs = 30000;
townrefill::Table g_erLoss;                          /* MAIN THREAD: the world server's rows */
std::map<std::string, std::string> g_erUnsent;       /* MAIN THREAD, by town key: towns refilled here whose REFILLED is not sent yet -> the world they were refilled in (townrefill::WorldStamp) */
struct ErSeen { DWORD first; DWORD nextLook; DWORD repairLook; int holding; int nothing; ErSeen() : first(0), nextLook(0), repairLook(0), holding(0), nothing(0) {} };   /* nothing = 1: a refill found nothing to fill in the town while this hold lasts; repairLook = the empty-building repair's next look at the town */
std::map<std::string, ErSeen> g_erSeen;              /* MAIN THREAD, by town key */
std::set<std::string> g_erLossLogged;                /* MAIN THREAD: towns whose recorded-loss refusal was logged in this world */
/* THE TOWNS THIS GAME IS REFILLING, by town key (MAIN THREAD): the town (its key and the name it shows now), what the world server's rows say of it (read at the start, at each row of its name and when its shown name changes), its area, its name for the lines, and the position keys of
   its buildings still to handle (each with its calls so far and when it may be tried again) */
struct TfBld { std::string key; int tries; int waits; int setAside; DWORD nextTry; TfBld() : tries(0), waits(0), setAside(0), nextTry(0) {} };   /* tries = engine calls; waits = looks put off (townrefill::FillWaitStep); setAside = a call of this refill was set aside by the residents gate */
struct TfTown { townrefill::TownId id; townrefill::Row row; std::string name; int sx, sy; std::vector<TfBld> left; size_t cursor; int filled; long long groups; int force; TfTown() : sx(0), sy(0), cursor(0), filled(0), groups(0), force(0) {} };   /* force = started by the TEST-ONLY lever */
std::map<std::string, TfTown> g_tfRun;
static void TfEndTown(const std::map<std::string, TfTown>::iterator& it, const std::string& why);   /* logs the end of a town's refill and drops it */
std::string g_tfCursor;                              /* MAIN THREAD: the town the tick handled last (round robin over the towns) */
DWORD g_tfLeverUntil = 0; float g_tfLeverPos[3] = { 0, 0, 0 };   /* MAIN THREAD: TEST-ONLY `townfill force` - until when, and where this game's player stood */
const int kTfStepsPerTick = 6;                       /* buildings looked at per frame, of one town */
const int kTfRunsPerTick = 1;                        /* engine calls per frame */
const DWORD kTfRetryMs = 10000;                      /* a building that waits, or whose call is to be repeated, is looked at again after this */
const int kTfBuildingCap = 512;                      /* buildings that can hold residents listed per town (furniture, walls and gates are not listed) */
static int TfBuildingPod(void* b, void* town, int* owned, int* pop);
long long g_erDecide[townrefill::kRdN];
long long g_tfVerdict[townrefill::kFbN];
long long g_erLooks = 0, g_erSent = 0, g_erSendFailed = 0, g_erRowsIn = 0, g_erRowsBad = 0, g_erOwnerUnread = 0, g_erLines = 0, g_erLinesDropped = 0;
long long g_tfTowns = 0, g_tfBuildings = 0, g_tfSkippedOwned = 0, g_tfSkippedHome = 0, g_tfSkippedNotPop = 0, g_tfRetried = 0, g_tfDone = 0,
          g_tfGroups = 0, g_tfRanEmpty = 0, g_tfGivenUp = 0, g_tfGone = 0, g_tfStopped = 0, g_tfNothing = 0, g_tfListFull = 0, g_tfNoFactory = 0, g_tfFillLines = 0;
long long g_tfWaitGivenUp = 0, g_tfFilledViaReoffer = 0, g_tfStopSent = 0, g_tfBuildPending = 0, g_erUnsentOtherWorld = 0;
static void ErLine(const std::string& s) { int sw_qd = kLogGateDrop;   /* T-1546 d */
if ((sw_qd = QuietLogDecide(&s_rlErLines, "[TOWN] er line", LogKindKey(s), 0)) == kLogGateDrop) { ++g_erLinesDropped; return; } ++g_erLines; RateLogOut(sw_qd, s); }
/* ONE LOOK AT A TOWN, SHARED. TownRefillCheck fills it at its look (one per town per 30 s) and EmptyTownCheck reads it
   right after, so the two checks share one read of the town's gates, its residents list and its record tally; the refill's start
   (TownFillStart) reads both answers. looked = 0: no look at this check-up (off, off the main thread, an unreadable id, or inside
   the 30 s). */
struct ErFacts   /* key = id.key, the town's key in the repair's tables; id.shown = the name the notes use */
{
    int looked; townrefill::TownId id; std::string key; int mine; int zoneLive; int flagsOk; int active; int dead; int sx, sy; DWORD heldMs;
    townrefill::RefillIn in; int listRead; int listTotal; int tallyRead; int decide;
    ErFacts() : looked(0), mine(0), zoneLive(0), flagsOk(0), active(0), dead(0), sx(0), sy(0), heldMs(0), listRead(0), listTotal(0), tallyRead(0), decide(-1) {}
};
static unsigned char g_erHands[kT2Nodes][kT2HandBytes];   /* MAIN THREAD only: the residents list's hands, read once per look for both checks */
std::map<std::string, std::string> g_etSaid;          /* MAIN THREAD, by town key: the answers of the town's last [EMPTYTOWN] line ("" or absent = armed); cleared per world */
long long g_etLines = 0;                              /* MAIN THREAD: [EMPTYTOWN] lines in this world (emptytown::kLineCap) */
long long g_etChecks = 0, g_etSilent = 0, g_etSettling = 0, g_etInFlight = 0, g_etNotEmpty = 0, g_etAccounted = 0, g_etSaidN = 0, g_etDropped = 0;
/* THE TOWN AS THE REPAIR'S TABLES KNOW IT, read live: its placed key (TownPlacedRead) and the name the engine reads for it now. A town
   whose place does not read goes by that name alone, which the tables' rules read as every town of the name (townrefill::TownIs).
   1 = known, 0 = no usable id. MAIN THREAD */
static int ErTownId(void* town, townrefill::TownId* id)
{
    char s[128];
    if (town == 0 || TownSidPod(town, s, 128) == 0) return 0;
    id->shown = s;
    std::string repl, fac; float x = 0.0f, y = 0.0f, z = 0.0f;
    if (!TownPlacedRead(town, &id->key, &repl, &fac, &x, &y, &z)) id->key.clear();
    if (!townrefill::SidOk(id->key)) id->key = id->shown;
    return townrefill::SidOk(id->key) ? 1 : 0;
}
/* WHAT THE WORLD SERVER'S ROWS SAY OF THE TOWN. The town list is read only when a row of the same name lies at another place, to tell a
   listed town's row from one whose town has moved (townrefill::RowOfListed). MAIN THREAD */
static townrefill::Row ErRowOf(const townrefill::TownId& id)
{
    std::vector<townrefill::PlacedTown> towns;
    const int read = (townrefill::RowsElsewhere(g_erLoss, id) != 0 && TownPlacedList(&towns)) ? 1 : 0;
    return townrefill::RowOfListed(g_erLoss, id, read, towns);
}
/* 1 = read: *player = the town's owner faction is this game's player faction, another player's, or a stand-in */
static int ErTownPlayerPod(void* town, int* player)
{
    *player = 0;
    __try { ::Faction* f = ((::RootObjectBase*)town)->getOwnerFactionDirect(); *player = (f != 0 && (IsPlayerFaction(f) || IsPeerFaction(f) || IsStandInFaction(f))) ? 1 : 0; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void ErSendUnsent()
{
    if (g_erUnsent.empty() || ::InterlockedCompareExchange(&g_linkedCached, 0, 0) == 0) return;
    for (std::map<std::string, std::string>::iterator it = g_erUnsent.begin(); it != g_erUnsent.end(); )
    {
        std::vector<char> b;
        if (!townrefill::EncodeRefilled(&b, it->first)) { g_erUnsent.erase(it++); continue; }
        if (!StoreSendTownLoss(b)) { ++g_erSendFailed; return; }   /* the link is down: every row waits for a later tick */
        ++g_erSent;
        g_erUnsent.erase(it++);
    }
}
static void TownRefillTeardown()
{
    if (!g_tfRun.empty()) ErLine("[TOWNFILL] world closed with " + N((long long)g_tfRun.size()) + " town refill(s) unfinished - dropped (nothing is kept between worlds)");
    g_tfRun.clear(); g_tfCursor.clear();
    ErSendUnsent();   /* a town refilled here whose REFILLED is not sent yet is KEPT (by town key, with its world's stamp) and sent once the link is up again - TownLossResetImpl keeps it over the next world server push when that push is for the same world */
    g_erSeen.clear(); g_erLossLogged.clear();
    g_etSaid.clear(); g_etLines = 0;   /* the next world's towns are named once again, under a fresh cap */
}
/* AT A WELCOME (store.cpp's drain, after the WELCOME's world is decided): the rows are emptied for the push. A town refilled here whose
   REFILLED is not sent yet stays refilled when it was refilled in the world this WELCOME is for (townrefill::SameWorld); one refilled
   in another world is dropped (town keys recur across worlds), counted unsentOtherWorld, the first drop logged. */
static void TownLossResetImpl()
{
    g_erLoss.clear();
    const std::string now = StoreWorldStamp();
    long long dropped = 0; std::string first;
    for (std::map<std::string, std::string>::iterator it = g_erUnsent.begin(); it != g_erUnsent.end(); )
    {
        if (townrefill::SameWorld(it->second, now) == 0) { if (first.empty()) first = it->first; ++dropped; g_erUnsent.erase(it++); continue; }
        townrefill::MarkRefilled(&g_erLoss, it->first);   /* not taken yet: still refilled here */
        ++it;
    }
    if (dropped != 0 && g_erUnsentOtherWorld == 0)
        ErLine("[REFILL] " + N(dropped) + " unsent REFILLED dropped at the WELCOME: refilled in another world (first " + first + ") - not sent to this one (first drop logged; emptyRefill unsentOtherWorld counts all)");
    g_erUnsentOtherWorld += dropped;
}
static void TownLossNoteRowsImpl(const std::vector<char>& payload)
{
    std::vector<townrefill::WireRow> in;
    if (townrefill::DecodeRows(payload.empty() ? 0 : &payload[0], payload.size(), &in) == 0) { ++g_erRowsBad; ErrorLog("[REFILL] malformed TOWN_LOSS from the world server - ignored"); return; }
    for (size_t i = 0; i < in.size(); ++i)
    {
        ++g_erRowsIn;
        townrefill::Merge(&g_erLoss, in[i].sid, in[i].row);
        if (in[i].row.refilled != 0) g_erUnsent.erase(in[i].sid);   /* the world server has it */
        for (std::map<std::string, TfTown>::iterator n = g_tfRun.begin(); n != g_tfRun.end(); )
        {   /* a row of the name of a town this game is refilling: its own, one by its name alone, or one of a place no town has */
            const std::map<std::string, TfTown>::iterator r = n++;
            if (townrefill::TownNamed(r->second.id, townrefill::KeyName(in[i].sid)) == 0) continue;
            const townrefill::Row m = ErRowOf(r->second.id);
            r->second.row = m;
            if (m.losses == 0 && m.refilled == 0) continue;
            /* the town's row shows a loss, or another game's refill: this game's refill of it ends here, nothing is sent */
            ++g_tfStopped;
            TfEndTown(r, m.losses != 0 ? "stopped: the world server's row now shows a loss (losses=" + N((long long)m.losses) + ")"
                                       : std::string("stopped: the world server's row now shows it refilled"));
        }
    }
}
/* THE TOWN-LEVEL GATE the town refill (TownRefillCheck) and the empty-building repair (T392RepairEmpty) share, MAIN THREAD: the town's
   zone is live here, the town is in loaded range (its active flag), this game holds its area (MineHeldTS == 1 - an unclaimed area
   merely loaded here is not held), the hold has lasted kRfSettleMs (g_erSeen's hold clock, restarted whenever the hold is lost), and
   the opening push, the record snapshot and the relay link are in - the world server's loss rows, the world records and the notes
   are known before anything is decided from them (townrefill::HoldSettled, townrefill::TownGateOpen). */
struct ErGate { int posOk; float tp[3]; int zoneLive; int flagsOk; int active; int dead; int mine; int held; int settled; int ready; };
static void ErTownGate(void* town, const std::string& key, DWORD nowMs, ErGate* G)
{
    G->tp[0] = G->tp[1] = G->tp[2] = 0.0f;
    G->posOk = TownPosPod(town, G->tp);
    G->zoneLive = 0;
    if (G->posOk != 0)
    {
        int ax[64], ay[64]; const int an = ActiveZoneSectors(ax, ay, 64); const Sector sc = SectorOf(G->tp[0], G->tp[2]);
        for (int i = 0; i < an && i < 64; ++i) if (ax[i] == sc.x && ay[i] == sc.y) { G->zoneLive = 1; break; }
    }
    G->active = 0; G->dead = 0;
    G->flagsOk = T2TownFlagsPod(town, &G->active, &G->dead);
    G->mine = G->zoneLive != 0 ? MineHeldTS(SectorOf(G->tp[0], G->tp[2])) : 0;   /* kept whole, so the detector can tell a frozen area from one not held */
    G->held = (G->zoneLive != 0 && G->flagsOk != 0 && G->active != 0 && G->mine == 1) ? 1 : 0;
    ErSeen& S = g_erSeen[key];
    if (G->held == 0) { S.holding = 0; S.nothing = 0; }   /* a later hold may find a building to fill */
    else if (S.holding == 0) { S.holding = 1; S.first = nowMs; }
    G->settled = townrefill::HoldSettled(G->held, G->held != 0 ? (unsigned)(nowMs - S.first) : 0u, (unsigned)kRfSettleMs);
    {   /* T-985 step 2B: the town's own area - the sector of its position (the only area this gate knows); no position: the whole feed */
        const Sector tsc = SectorOf(G->tp[0], G->tp[2]);
        G->ready = (StoreWelcomePushDone() != 0 && StoreAreaDoneXY(G->posOk != 0 ? tsc.x : -1, G->posOk != 0 ? tsc.y : -1, StoreSnapshotApplied() != 0 ? 1 : 0, kAreaGateTown) != 0 && StoreRelayLinked()) ? 1 : 0;
    }
}
static void TownRefillCheck(void* town, ErFacts* F)
{
    if (town == 0 || !g_on || RoleIsSingle()) return;
    if (::GetCurrentThreadId() != g_mainThread) return;
    townrefill::TownId id;
    if (ErTownId(town, &id) == 0) return;
    const std::string& key = id.key;
    const DWORD nowMs = ::GetTickCount();
    townrefill::RefillIn in;
    ErGate G;
    ErTownGate(town, key, nowMs, &G);   /* the gate the empty-building repair shares */
    const float* const tp = G.tp;
    const bool zoneLive = G.zoneLive != 0;
    const int flagsOk = G.flagsOk, active = G.active, dead = G.dead, mine = G.mine;
    in.held = G.held;
    ErSeen& S = g_erSeen[key];
    if (S.nextLook != 0 && (int)(nowMs - S.nextLook) < 0) return;   /* one look per town per 30 s */
    S.nextLook = nowMs + kErLookMs;
    ++g_erLooks;
    in.settled = G.settled;
    in.ready = G.ready;
    int player = 0;
    if (ErTownPlayerPod(town, &player) == 0) { ++g_erOwnerUnread; player = 1; }   /* the owner could not be read: treated as a player's - never refilled */
    in.playerTown = player;
    if (in.held != 0 && in.settled != 0 && in.ready != 0 && player == 0)
    {
        int total = 0; float budget = 0.0f;
        const int r = T2NodesPod(town, 1, g_erHands, kT2Nodes, &total, &budget);   /* 1 = the residents' list, read live - its hands kept for the empty-town detector */
        in.residents = (r == 1) ? total : -1;
        F->listRead = r; F->listTotal = total;
        if (in.residents == 0) { StoreTownRecordTally(id, &in.tally); in.goneHere = StoreTownGoneThisLaunch(id) + StoreTownGoneUnsent(id); F->tallyRead = 1; }   /* this game's own death-road deletes of the town, which the tally cannot see */
    }
    { const townrefill::Row lr = ErRowOf(id); in.losses = lr.losses; in.refilled = lr.refilled; }
    F->looked = 1; F->id = id; F->key = key; F->mine = mine; F->zoneLive = zoneLive ? 1 : 0; F->flagsOk = flagsOk; F->active = active; F->dead = dead;   /* this look, for EmptyTownCheck */
    { const Sector fs = SectorOf(tp[0], tp[2]); F->sx = fs.x; F->sy = fs.y; }
    F->heldMs = (in.held != 0) ? nowMs - S.first : 0;
    F->in = in;
    const int d = townrefill::RefillDecide(in);
    ++g_erDecide[d];
    F->decide = d;
    if (d == townrefill::kRdRefuseLoss && g_erLossLogged.insert(key).second)
    {
        char nm[96]; if (RcTownNamePod(town, nm, 96) == 0) std::strcpy(nm, "?");
        ErLine("[REFILL] empty town '" + RfStr(nm) + "' (" + key + ") is NOT refilled: a group of it was lost (wiped out) - a town with a recorded loss stays wiped"
               " records[living,deleted]=" + N((long long)in.tally.living) + "," + N((long long)in.tally.deleted) + " losses=" + N((long long)in.losses) + " refilled=" + N((long long)in.refilled)
               + " (first per town; emptyRefillDecide counts every refusal)");
    }
}
/* ------------------------------------------------------------------------------------------------------------------
   AN EMPTY TOWN THAT NOTHING ACCOUNTS FOR IS NAMED IN ONE LOG LINE - LOG ONLY, NOTHING IS REPAIRED.
   Right after the refill check's look at a town (main thread, the town's own check-up), when the gates pass - this game holds
   the town's area, the area is not frozen, the zone is live and the town in loaded range, held for the settle time, the opening
   push and the record snapshot in, the town no player's - the town's two lists, their groups and the character list are read.
   A town with no living resident and no living person of its own home town is checked for what could account for it: work in
   flight (an owed row, this game's own set-aside work, the bar list waiting, a note holding its creation, a group rebuild
   queued), its world records, its deaths, its people in a player's faction, a recorded loss, this game refilling it. When nothing
   does, ONE [EMPTYTOWN] line names the town, the mod's link time stamp and both protocol numbers, and every answer
   (emptytown::Line). emptytown::ShouldSay keeps it to once per town per world, again only when the answers change.
   ------------------------------------------------------------------------------------------------------------------ */
/* the mod's own link time stamp (its PE header's FileHeader.TimeDateStamp, through its module base); 0 = unreadable */
static unsigned EtModStampPod()
{
    __try
    {
        HMODULE m = 0;
        if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&EtModStampPod, &m) || m == 0) return 0;
        const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)m;
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
        const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)((const char*)m + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
        return (unsigned)nt->FileHeader.TimeDateStamp;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* One town list's groups, read through copies of their hands: living members, entries whose group no longer resolves, and dead
   members (a woken group's dead members; a sleeping group's shortfall from its original size). 1 = every group read, 0 = a fault
   or an implausible member list. MAIN THREAD */
static int EtGroups(unsigned char (*hs)[kT2HandBytes], int n, int* living, int* gone, int* dead)
{
    static T2Grp G;   /* MAIN THREAD only: kT2Mem-sized arrays */
    for (int i = 0; i < n; ++i)
    {
        T2GroupPod(hs[i], &G);
        if (G.ok == 2) { ++*gone; continue; }
        if (G.ok != 1) return 0;
        *living += G.f.living;
        if (G.f.awake != 0) *dead += G.nd;
        else if (G.orig > G.f.living) *dead += G.orig - G.f.living;
    }
    return 1;
}
/* ONE walk of the engine's character update list (RfWalk's walk) for the people whose group's home town is this town: living
   ones of no player and no stand-in (*homeLiving), and living ones of a player's or a stand-in's faction (*copies). The dead are
   left out - a corpse keeps its group, and its group keeps its home town. Returns the characters walked, -1 = no world or an
   implausible list. MAIN THREAD */
static long long EtHomeWalk(void* town, int* homeLiving, int* copies)
{
    *homeLiving = 0; *copies = 0;
    if (coop::GameWorldPtr() == 0) return -1;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return -1;
    long long walked = 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        void* c = (void*)*it;
        if (c == 0) continue;
        ++walked;
        void* platoon = 0; void* gd = 0; int st = -1; void* home = 0;
        if (TownCharContextPod(c, &platoon, &gd, &st, &home) == 0 || home != town) continue;
        if (StoreIsDeadPod(c) != 0) continue;   /* dead, or its dead flag unreadable */
        const int fr = RfFreeFactionPod(c);
        if (fr == 1) ++*homeLiving; else if (fr == 0) ++*copies;
    }
    return walked;
}
/* one owed row or one piece of set-aside work under a town's name: where it stands and the count it adds to */
struct EtOwedAt { std::string sid; float x, z; int* count; };
static void EtOwedAdd(std::vector<EtOwedAt>* at, const townrefill::TownId& id, const std::string& sid, float x, float z, int* count)
{
    if (townrefill::TownNamed(id, sid) == 0) return;
    EtOwedAt a; a.sid = sid; a.x = x; a.z = z; a.count = count;
    at->push_back(a);
}
/* the owed rows of the town (either kind, the world server's table) and this game's own set-aside work for it (building residents set
   aside, its first bar roll set aside): those under its name whose own position is this town's (townrefill::SpotIsTown). The tables are
   read under g_tgLock, the town list after it. MAIN THREAD */
static void EtOwedCounts(const townrefill::TownId& id, int* rows, int* aside)
{
    *rows = 0; *aside = 0;
    std::vector<EtOwedAt> at;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    for (owedpop::Table::const_iterator it = g_owed.begin(); it != g_owed.end(); ++it) EtOwedAdd(&at, id, it->second.sid, it->second.x, it->second.z, rows);
    for (std::map<std::string, T392ResPend>::const_iterator it = g_t392Res.begin(); it != g_t392Res.end(); ++it) EtOwedAdd(&at, id, it->second.sid, it->second.x, it->second.z, aside);
    for (std::map<std::string, OwedBarLocal>::const_iterator it = g_owedBars.begin(); it != g_owedBars.end(); ++it) EtOwedAdd(&at, id, it->first, it->second.x, it->second.z, aside);
    ::LeaveCriticalSection(&g_tgLock);
    if (at.empty()) return;
    std::vector<townrefill::PlacedTown> towns;
    (void)TownPlacedList(&towns);   /* not read: every row goes by the name */
    std::map<std::string, townrefill::NamedTowns> named;
    for (size_t i = 0; i < at.size(); ++i)
    {
        std::map<std::string, townrefill::NamedTowns>::iterator n = named.find(at[i].sid);
        if (n == named.end()) { n = named.insert(std::make_pair(at[i].sid, townrefill::NamedTowns())).first; townrefill::TownsNamed(towns, at[i].sid, &n->second); }
        if (townrefill::SpotIsTown(towns, n->second, id, at[i].sid, at[i].x, at[i].z) != 0) ++*at[i].count;
    }
}
/* the town's groups queued, or watched, for the engine's group rebuild (towns2 keeps them by the town's printed name). MAIN THREAD */
static int EtRebuildQueued(const std::string& tn)
{
    int n = 0;
    for (size_t q = 0; q < g_t2Queue.size(); ++q) if (g_t2Queue[q].town == tn) ++n;
    for (size_t v = 0; v < g_t2Verify.size(); ++v) if (g_t2Verify[v].town == tn) ++n;
    return n;
}
static void EtCount(int v)
{
    if (v == emptytown::kSettling) ++g_etSettling;
    else if (emptytown::IsSilent(v)) ++g_etSilent;
    else if (v == emptytown::kInFlight) ++g_etInFlight;
    else if (v == emptytown::kNotEmpty) ++g_etNotEmpty;
    else if (emptytown::IsAccounted(v)) ++g_etAccounted;
}
static int EmptyTownCheck(void* town, const ErFacts& F)
{
    if (town == 0 || F.looked == 0) return -1;   /* no look at this check-up: the refill check's own gates and its one look per 30 s */
    ++g_etChecks;
    emptytown::Facts f;
    f.held = (F.mine == 1) ? 1 : 0;
    f.frozen = (F.mine == coopdrop::kAreaFrozen) ? 1 : 0;
    f.live = (F.zoneLive != 0 && F.flagsOk != 0 && F.active != 0) ? 1 : 0;
    f.settled = F.in.settled; f.pushDone = F.in.ready; f.playerTown = F.in.playerTown;
    const int gate = emptytown::GateVerdict(f);
    if (gate != emptytown::kGatesPass) { EtCount(gate); return gate; }
    static unsigned char hp[kT2Nodes][kT2HandBytes];   /* MAIN THREAD only: the patrols list's hands */
    int ok = (F.listRead == 1 && F.listTotal <= kT2Nodes) ? 1 : 0;   /* the residents list was read at this look (the same gates) */
    if (ok != 0) { f.listed = F.listTotal; ok = EtGroups(g_erHands, F.listTotal, &f.listLiving, &f.gone, &f.deadMembers); }
    if (ok != 0)
    {
        int pt = 0; float pb = 0.0f;
        const int pr = T2NodesPod(town, 2, hp, kT2Nodes, &pt, &pb);   /* 2 = the patrols list */
        ok = (pr == 1 && pt <= kT2Nodes) ? 1 : 0;
        if (ok != 0) { f.listed += pt; ok = EtGroups(hp, pt, &f.patrolLiving, &f.gone, &f.deadMembers); }
    }
    if (ok != 0 && EtHomeWalk(town, &f.homeLiving, &f.copies) < 0) ok = 0;
    f.readOk = ok;
    if (ok == 0) { const int u = emptytown::Decide(f); EtCount(u); return u; }
    f.townDead = F.dead;
    townrefill::Tally t = F.in.tally;
    if (F.tallyRead == 0 && f.listLiving == 0 && f.homeLiving == 0) StoreTownRecordTally(F.id, &t);   /* the refill check reads it only for a town with an empty residents list; a town with living people is not empty whatever its records say */
    f.recLiving = t.living; f.recPlacedHere = t.placedHere; f.recWaitingHere = t.waitingHere; f.recElsewhere = t.elsewhere;
    f.recUnplaceable = t.unplaceable; f.recCreateFailed = t.createFailed; f.recDeleted = t.deleted;
    f.goneThisLaunch = StoreTownGoneThisLaunch(F.id);
    EtOwedCounts(F.id, &f.owedRows, &f.aside);
    f.barPend = BarPendHas(town) ? 1 : 0;
    f.noteHeld = (StoreTownPeoplePending(F.id.shown.c_str(), F.sx, F.sy, 0, 0) == townpending::kTownHeld) ? 1 : 0;
    char nm[96]; if (RcTownNamePod(town, nm, 96) == 0) std::strcpy(nm, "?");
    f.rebuildQueued = EtRebuildQueued(RfStr(nm));
    f.loss = (F.in.losses > 0) ? 1 : 0;
    f.refilling = g_tfRun.count(F.key) != 0 ? 1 : 0;   /* this game is refilling it building by building */
    const int v = emptytown::Decide(f);
    EtCount(v);
    const std::map<std::string, std::string>::iterator si = g_etSaid.find(F.key);
    const std::string prev = (si != g_etSaid.end()) ? si->second : std::string();
    std::string next;
    const int say = emptytown::ShouldSay(prev, emptytown::Sig(f), v, g_etLines, &next);
    if (next.empty()) { if (si != g_etSaid.end()) g_etSaid.erase(si); }
    else g_etSaid[F.key] = next;
    if (say == emptytown::kSayDropped) { ++g_etDropped; return v; }
    if (say != emptytown::kSaySay) return v;
    static unsigned stamp = 0;
    if (stamp == 0) stamp = EtModStampPod();
    ++g_etLines; ++g_etSaidN;
    DebugLog(emptytown::Line(nm, F.key, F.sx, F.sy, (long long)(F.heldMs / 1000), stamp, net::SessionProtocolVersion(), townrefill::kProtocol, f));
    return v;
}
/* THE REFILL'S START, right after the town's two checks (MAIN THREAD): the refill decision said refill and the empty-town verdict says
   nothing accounts for the town (townrefill::FillStart). Every loaded building whose town (Building::asTown 0xF6BE0) is this town is
   listed by its position key; each is decided only when the tick reaches it. A list that could not hold every loaded building waits
   for a later look. */
static void TownFillStart(void* town, const ErFacts& F, int verdict)
{
    if (town == 0 || F.looked == 0) return;
    int force = 0;
    if (g_tfLeverUntil != 0)
    {   /* TEST-ONLY `townfill force`: the first town near where the player stood that this game holds, ready, no player's, not refilling */
        float tp[3] = { 0, 0, 0 };
        if ((int)(::GetTickCount() - g_tfLeverUntil) > 0) { g_tfLeverUntil = 0; ErLine("[TOWNFILL] townfill force: no town held here near the player within 120 s - nothing started"); }
        else if (F.in.held != 0 && F.in.ready != 0 && F.in.playerTown == 0 && g_tfRun.count(F.key) == 0 && TownPosPod(town, tp) != 0
                 && (tp[0] - g_tfLeverPos[0]) * (tp[0] - g_tfLeverPos[0]) + (tp[2] - g_tfLeverPos[2]) * (tp[2] - g_tfLeverPos[2]) < 4000.0f * 4000.0f) { force = 1; g_tfLeverUntil = 0; }
    }
    if (force == 0 && townrefill::FillStart(F.decide, verdict == emptytown::kUnexplained ? 1 : 0, g_tfRun.count(F.key) != 0 ? 1 : 0) == 0) return;
    ErSeen& S = g_erSeen[F.key];
    if (force == 0 && S.nothing != 0) return;   /* this hold already found nothing to fill */
    static BuildingList list;   /* MAIN THREAD only */
    int trunc = 0;
    const int n = LoadedBuildings(&list, 0, &trunc);
    if (trunc != 0) { ++g_tfListFull; return; }
    TfTown T; T.id = F.id; T.row.losses = F.in.losses; T.row.refilled = F.in.refilled; T.sx = F.sx; T.sy = F.sy; T.force = force;
    { char nm[96]; if (RcTownNamePod(town, nm, 96) == 0) std::strcpy(nm, "?"); T.name = RfStr(nm); }
    for (int i = 0; i < n; ++i)
    {
        if (TownOfBuilding(list[i]) != town) continue;
        { int ow = 1, pp = 0; if (TfBuildingPod(list[i], town, &ow, &pp) != 0 && pp == 0) { ++g_tfSkippedNotPop; continue; } }   /* furniture, walls, gates: never residents - kept out of the cap */
        char k[kT392KeyRoom];
        if (T392Key(list[i], k) == 0) continue;   /* no key: it cannot be found again */
        if ((int)T.left.size() >= kTfBuildingCap) { ++g_tfListFull; return; }
        TfBld b; b.key = k; T.left.push_back(b);
    }
    g_tfRun[F.key] = T; ++g_tfTowns;
    ErLine("[TOWNFILL] town " + F.key + " ('" + T.name + "') refill started on this game (it holds the area): " + (force != 0 ? std::string("TEST-ONLY townfill force (the empty-town verdict and the buildings' home answers are not asked)") : std::string("no residents, nothing accounts for it, no recorded loss, never refilled")) + " - "
           + N((long long)T.left.size()) + " building(s) of it loaded here, each decided when it is reached");
}
/* 1 = this game holds the area at sector (sx, sy) and its zone is live here */
static int TfAreaHeld(int sx, int sy)
{
    int ax[64], ay[64];
    const int an = ActiveZoneSectors(ax, ay, 64);
    for (int i = 0; i < an && i < 64; ++i)
        if (ax[i] == sx && ay[i] == sy) { Sector s; s.x = sx; s.y = sy; return MineHeldTS(s) == 1 ? 1 : 0; }
    return 0;
}
/* ONE BUILDING'S OWNER AND WHETHER KENSHI'S TOWN POPULATION FILLS IT. The test is ZoneMapContent::populateAllTheBuildings 0x9FCD00's
   (decomp_9fcd00: a building (vt+0x20 = 0) with its +0xC0 byte clear and a town of its own that is not the TownList's own town -
   decomp_9fcd00:64 `town != FUN_140926470(DAT_1421330a0)`, and decomp_926470: that function returns *(TownList + 0x180F8) - whose owner faction (vt+0x58) has no
   player interface (Faction+0x250), with an interior (+0x1F0) or a gate (vt+0x3D8), and vt+0x2C8 answering 0) plus what
   populateBuilding 0x57ED90 itself needs (decomp_57ed90: the building's GameData +0xF0). *owned = 1 when the owner is this game's
   player faction, another player's or a stand-in (a house a player bought: Building::buyMeCallback sets the buyer's faction, and the
   other games set the buyer's stand-in) or there is no owner. *pop = 1 / 0. Returns 1 read, 0 a fault or the TownList unread. MAIN THREAD */
unsigned long long kTfTownListRva = 0; static coop::AddrReg kTfTownListRva_reg("TownList", &kTfTownListRva);   /* the address table fills this. Steam_1.0.65 0x21330A0: a POINTER to the TownList */
static int TfBuildingPod(void* b, void* town, int* owned, int* pop)
{
    typedef int (*TfTypeFn)(void*);
    typedef void* (*TfPtrFn)(void*);
    *owned = 1; *pop = 0;
    __try
    {
        void** vt = *(void***)b;
        if (((TfTypeFn)vt[0x20 / 8])(b) != 0) { *owned = 0; return 1; }   /* not a building */
        void* f = ((TfPtrFn)vt[0x58 / 8])(b);
        *owned = (f == 0 || IsPlayerFaction((::Faction*)f) || IsPeerFaction((::Faction*)f) || IsStandInFaction((::Faction*)f)) ? 1 : 0;
        if (f == 0 || *(void* const*)((const char*)f + 0x250) != 0) return 1;
        if (*(const unsigned char*)((const char*)b + 0xC0) != 0) return 1;
        if (town == 0 || TownOfBuilding(b) != town) return 1;
        if (kTfTownListRva == 0) return 0;   /* the TownList unknown: the building waits */
        void* const tl = *(void* const*)((uintptr_t)::GetModuleHandleA(0) + (uintptr_t)kTfTownListRva);
        if (tl == 0) return 0;
        if (*(void* const*)((const char*)tl + 0x180F8) == town) return 1;   /* the TownList's own town: populateAllTheBuildings skips its buildings */
        if (*(void* const*)((const char*)b + 0x1F0) == 0 && ((TfPtrFn)vt[0x3D8 / 8])(b) == 0) return 1;
        if (((TfPtrFn)vt[0x2C8 / 8])(b) != 0) return 1;
        if (*(void* const*)((const char*)b + 0xF0) == 0) return 1;
        *pop = 1;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *owned = 1; *pop = 0; return 0; }
}
/* T-798 (c): AN EMPTY BUILDING SET ASIDE AGAIN FROM REAL STATE, from the town's own check-up (T392Reoffer), MAIN THREAD. A town's
   set-aside residents live only in this game's memory until their ADD reaches the world server: a teardown wipes them, and a zone
   saved while they waited reloads with the building empty - no populateBuilding runs for a saved zone, so nothing asks again. Only
   while the town refill's own gate is open (ErTownGate: held strictly, settled, the push, snapshot and link in) and once per town
   per kErLookMs, the town's buildings loaded in any zone (LoadedBuildings, kept when the building's town is this town and it can hold residents, by its key) are looked at, at most
   kT392RepairPerCheckup per check-up, round-robin; one owedpop::T392MayRepairEmpty allows is set aside again (T392ResRecord, its
   building-state step marked as run - it ran when the zone first loaded). It goes up as REOPEN (owedpop::ReopenDecide) at this
   check-up's end: a world server that has it as filled lifts the mark only for the area's holder with no town loss and no living
   record homed there, and stores it as an ADD; a refusal clears its repaired mark (OwedArrive) so the next look here reads it again.
   A later check-up offers it like any set-aside building, every gate asked again live. */
const int kT392RepairPerCheckup = 8;
static void T392RepairEmpty(void* town, const std::string& sid)
{
    if (town == 0 || sid.empty() || ::GetCurrentThreadId() != g_mainThread || EngineWritesBlocked()) return;
    const DWORD nowMs = ::GetTickCount();
    townrefill::TownId id;
    if (ErTownId(town, &id) == 0) return;
    ErGate G;
    ErTownGate(town, id.key, nowMs, &G);   /* the town refill's own gate */
    if (townrefill::TownGateOpen(G.held, G.settled, G.ready) == 0) { ++g_t392RepairGateShut; return; }
    ErSeen& S = g_erSeen[id.key];
    if (S.repairLook != 0 && (int)(nowMs - S.repairLook) < 0) return;   /* one repair look per town per kErLookMs; the live state is read again then */
    S.repairLook = nowMs + kErLookMs;
    const Sector ts = SectorOf(G.tp[0], G.tp[2]);
    static BuildingList list;   /* MAIN THREAD only */
    int trunc = 0;
    const int n = LoadedBuildings(&list, 0, &trunc);   /* every loaded zone: a town can reach across a sector border; only this town's buildings are kept below */
    if (n < 0) return;   /* the zone list could not be read: the next look reads it again */
    if (trunc != 0) { ++g_t392RepairListFull; return; }
    std::map<std::string, void*> mine;
    for (int i = 0; i < n; ++i)
    {
        if (TownOfBuilding(list[i]) != town) continue;
        { int ow = 1, pp = 0; if (TfBuildingPod(list[i], town, &ow, &pp) != 0 && (pp == 0 || ow != 0)) { ++g_t392RepairNotPop; continue; } }   /* only buildings that can hold residents take the per-look slots */
        char k[kT392KeyRoom];
        if (T392Key(list[i], k) == 0) continue;   /* no key: it cannot be found again */
        mine[std::string(k)] = list[i];
    }
    if (mine.empty()) return;
    std::vector<std::string> keys; std::vector<void*> blds;
    int asideBefore = 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    {
        std::string after;
        { const std::map<std::string, std::string>::const_iterator c = g_t392RepairCursor.find(id.key); if (c != g_t392RepairCursor.end()) after = c->second; }
        const std::map<std::string, void*>::const_iterator start = after.empty() ? mine.begin() : mine.upper_bound(after);
        for (std::map<std::string, void*>::const_iterator it = start; it != mine.end() && (int)keys.size() < kT392RepairPerCheckup; ++it) { keys.push_back(it->first); blds.push_back(it->second); }
        for (std::map<std::string, void*>::const_iterator it = mine.begin(); it != start && (int)keys.size() < kT392RepairPerCheckup; ++it) { keys.push_back(it->first); blds.push_back(it->second); }
        if (!keys.empty()) g_t392RepairCursor[id.key] = keys.back();
        asideBefore = g_t392AsideTowns.count(sid) != 0 ? 1 : 0;   /* set aside by this game this session, or an owed row of the town in the world server's table */
        for (owedpop::Table::const_iterator o = g_owed.begin(); o != g_owed.end() && asideBefore == 0; ++o) if (o->second.sid == sid) asideBefore = 1;
    }
    ::LeaveCriticalSection(&g_tgLock);
    int townLoss = ErRowOf(id).losses > 0 ? 1 : 0;
    if (StoreTownGoneThisLaunch(id) + StoreTownGoneUnsent(id) > 0) townLoss = 1;
    for (size_t i = 0; i < keys.size(); ++i)
    {
        void* const b = blds[i];
        ++g_t392RepairLooked;
        int owned = 1, pop = 0;
        const int populatable = (TfBuildingPod(b, town, &owned, &pop) != 0 && owned == 0 && pop == 1) ? 1 : 0;
        float bp[3] = { 0, 0, 0 };
        const int bpOk = TownPosPod(b, bp);
        const Sector bs = (bpOk != 0) ? SectorOf(bp[0], bp[2]) : ts;
        const int heldLive = (bpOk != 0 && T392SectorLive(bs.x, bs.y) && MineHeldTS(bs) == 1) ? 1 : 0;   /* held by this game, strictly */
        const int has = (populatable == 1 && heldLive == 1) ? T392BuildingHasResidents(town, b, 1) : owedpop::kHasListUnread;   /* not read: the building is not eligible anyway */
        int claim = 0;
        const int owedRow = OwedStored(owedpop::kKindResidents, keys[i], &claim) != 0 ? 1 : 0;
        int entry = 0, repairedBefore = 0;
        TgLockInit(); ::EnterCriticalSection(&g_tgLock);
        entry = g_t392Res.count(keys[i]) != 0 ? 1 : 0;
        repairedBefore = (g_t392Repaired.count(keys[i]) != 0 || g_t1099Parked.count(keys[i]) != 0) ? 1 : 0;   /* T-1099: a parked building waits for its note */
        ::LeaveCriticalSection(&g_tgLock);
        const int recordsHome = StoreRecordsHomedAt(keys[i]) > 0 ? 1 : 0;
        void* bt = 0;
        if (T515BldTemplatePod(b, &bt) == 0) bt = 0;
        const int noteHolds = StoreBuildingPeoplePending(sid.c_str(), keys[i].c_str(), bt, bp[0], bp[2], ts.x, ts.y, 0, 0) == townpending::kTownHeld ? 1 : 0;
        if (owedpop::T392MayRepairEmpty(heldLive, populatable, has, owedRow, entry, recordsHome, noteHolds, townLoss, repairedBefore, asideBefore) == 0)
        {
            ++g_t392RepairRefused;
            if (has != 1 && g_t392RepairRefusedLogged.insert(id.key).second)   /* a building with residents is the normal case: not said */
                DebugLog("[TOWN] repair kind=residents town=" + sid + " building=" + keys[i] + " result=not-repaired (first of this town this session) placed=" + id.key
                         + " heldLive=" + N((long long)heldLive) + " populatable=" + N((long long)populatable) + " has=" + N((long long)has)
                         + " owedRow=" + N((long long)owedRow) + " entry=" + N((long long)entry) + " recordsHome=" + N((long long)recordsHome)
                         + " noteHolds=" + N((long long)noteHolds) + " townLoss=" + N((long long)townLoss) + " repairedBefore=" + N((long long)repairedBefore)
                         + " townAsideBefore=" + N((long long)asideBefore) + " candidates=" + N((long long)mine.size()));
            continue;
        }
        {
            char tsN[96];
            if (bt != 0 && tplnobody::Skips(T1090TplCanMakePod(bt, tsN, (int)sizeof tsN)) != 0)
            {
                /* T-1090: the building's template makes nobody - not set aside, no REOPEN and no ADD */
                ++g_t1090RepairNobody;
                T1090NobodyLine("repair", keys[i], "[TOWN] repair kind=residents town=" + sid + " not-repaired why=template-nobody bld=" + keys[i] + " template=" + std::string(tsN)
                                + " (first per building; repairNobody= counts all)");
                continue;
            }
        }
        T392ResRecord(keys[i].c_str(), sid.c_str(), bp[0], bp[2]);
        TgLockInit(); ::EnterCriticalSection(&g_tgLock);
        { const std::map<std::string, T392ResPend>::iterator e = g_t392Res.find(keys[i]); if (e != g_t392Res.end()) { e->second.stateAtLoad = 1; e->second.reopen = 1; e->second.town = id.key; } }   /* its row goes up as REOPEN */
        g_t392Repaired.insert(keys[i]);
        ::LeaveCriticalSection(&g_tgLock);
        ++g_t392RepairSetAside;
        if (const int sw_qd = (++g_t392RepairLines, QuietLogDecide(&s_rlT392RepairLines, "[TOWN] repair kind", LogKeyOf(sid), LogKeyText(sid))))
            RateLogOut(sw_qd, "[TOWN] repair kind=residents town=" + sid + " building=" + keys[i] + " result=set-aside why=empty-nothing-owed placed=" + id.key
                     + " repairOldWorlds=" + N((long long)owedpop::kT392RepairOldWorlds)
                     + " (its REOPEN goes now - the world server judges it live and may lift a filled mark - and a later check-up offers it; first 40, residentsRepaired[...] counts all)");
    }
}
static void TfEndTown(const std::map<std::string, TfTown>::iterator& it, const std::string& why)
{
    ErLine("[TOWNFILL] town " + it->first + " ('" + it->second.name + "') refill " + why + " - " + N((long long)it->second.filled) + " building(s) filled here, "
           + N(it->second.groups) + " group(s) made");
    g_tfRun.erase(it);
}
/* the town is refilled here: marked in this game's copy of its row, and REFILLED waits to go (ErSendUnsent) with this world's stamp */
static void TfMarkRefilled(const std::string& key)
{
    townrefill::MarkRefilled(&g_erLoss, key);
    g_erUnsent[key] = StoreWorldStamp();
}
/* the town's refill stops on verdict v (townrefill::FillStops). A stop because this game no longer holds the area, after a building
   was filled, marks the town refilled and sends REFILLED (townrefill::FillStopDone): those buildings' people exist. */
static void TfStopTown(const std::map<std::string, TfTown>::iterator& it, int v)
{
    ++g_tfStopped;
    if (townrefill::FillStopDone(v, it->second.filled) == townrefill::kTdSend)
    {
        ++g_tfStopSent;
        TfMarkRefilled(it->first);
        TfEndTown(it, std::string("stopped: ") + townrefill::FillName(v) + " after filling - REFILLED goes to the world server, so no game refills it again");
        return;
    }
    TfEndTown(it, std::string("stopped: ") + townrefill::FillName(v));
}
/* one more put-off for building B (townrefill::FillWaitStep): 1 = it is looked at again after the retry gap, 0 = its put-offs are used
   up and the caller drops it, handled without being filled */
static int TfPutOff(const std::string& sid, TfBld& B, DWORD now, const char* why)
{
    ++B.waits;
    if (townrefill::FillWaitStep(B.waits) == townrefill::kFwAgain) { B.nextTry = now + kTfRetryMs; return 1; }
    ++g_tfWaitGivenUp;
    ErLine("[TOWNFILL] town " + sid + " building " + B.key + " not filled: put off " + N((long long)B.waits) + " times (last: " + why + ") - handled without being filled"
           + (B.setAside != 0 ? std::string(" (a call of this refill was set aside: the re-offer still has the building)") : std::string()));
    return 0;
}
/* THE REFILL'S WORK, MAIN THREAD, every frame (TownGenTick): one town per frame (round robin), up to kTfStepsPerTick of its buildings
   looked at and kTfRunsPerTick engine calls. Each building is decided NOW (townrefill::FillBuilding) from live reads: the town's
   area held here, the world server's row, this game's own deletes of the town's groups, the building found by its key, its owner and
   whether Kenshi's town population fills it, decision 34's answer at the building's own area, whether a loaded group (the building's
   residents hand, the town's residents list, a record-made group owed the home or with no key) or a living world record names it as
   home. A building to fill gets its residents through T392RerunBuilding - Kenshi's populateBuilding, which gives the groups it makes
   the building as their home; each record this game writes for them carries that home's key (TownGenPlatoonHomeKey). */
static void TownFillTick()
{
    if (g_tfRun.empty() || !g_on || ::GetCurrentThreadId() != g_mainThread || EngineWritesBlocked()) return;
    std::map<std::string, TfTown>::iterator it = g_tfRun.upper_bound(g_tfCursor);
    if (it == g_tfRun.end()) it = g_tfRun.begin();
    g_tfCursor = it->first;
    const std::string sid = it->first;   /* the town's key */
    TfTown& T = it->second;
    townrefill::FillIn base;
    base.held = TfAreaHeld(T.sx, T.sy);
    base.losses = T.row.losses; base.refilled = T.row.refilled;
    base.goneHere = StoreTownGoneThisLaunch(T.id) + StoreTownGoneUnsent(T.id);
    {
        const int v0 = townrefill::FillBuilding(base);   /* the town's own facts first: a stop needs no building */
        if (townrefill::FillStops(v0)) { ++g_tfVerdict[v0]; TfStopTown(it, v0); return; }
    }
    void* factory = g_t392Factory;
    if (factory == 0) factory = OwedWorldFactoryPod();
    const DWORD now = ::GetTickCount();
    int runs = 0;
    for (int step = 0; step < kTfStepsPerTick && !T.left.empty() && runs < kTfRunsPerTick; ++step)
    {
        if (T.cursor >= T.left.size()) T.cursor = 0;
        TfBld& B = T.left[T.cursor];
        if (B.nextTry != 0 && (int)(now - B.nextTry) < 0) { ++T.cursor; continue; }
        void* const b = ObjectByPositionKey(B.key.c_str());
        if (b == 0)
        {
            if (ObjectByPositionKeyVerdict() == 1) { ++g_tfGone; T.left.erase(T.left.begin() + T.cursor); continue; }   /* a complete search found no such building here */
            ++g_tfVerdict[townrefill::kFbWait];
            if (TfPutOff(sid, B, now, "key-unresolved") != 0) ++T.cursor; else T.left.erase(T.left.begin() + T.cursor);
            continue;
        }
        void* const town = TownOfBuilding(b);
        townrefill::FillIn in = base;
        int active = 0, dead = 0;
        townrefill::TownId cur;
        if (ErTownId(town, &cur) == 0 || cur.key != sid) { ++g_tfGone; T.left.erase(T.left.begin() + T.cursor); continue; }   /* the key now names no town's building, or another town's */
        if (cur.shown != T.id.shown) { T.row = ErRowOf(cur); in.losses = T.row.losses; in.refilled = T.row.refilled; }   /* the rows under its new name count from this building on */
        T.id = cur;   /* the name it shows now: the town may have changed to another version since the refill began */
        if (T2TownFlagsPod(town, &active, &dead) == 0 || active == 0) in.held = 0;   /* the town is out of loaded range here */
        if (TfBuildingPod(b, town, &in.owner, &in.populatable) == 0) in.populatable = -1;
        float bp[3] = { 0, 0, 0 };
        Sector bs; bs.x = T.sx; bs.y = T.sy;
        if (in.owner == 0 && in.populatable == 1)
        {
            if (TownPosPod(b, bp) != 0) bs = SectorOf(bp[0], bp[2]);
            in.mayHere = T392MayAt(bs, 0) == 1 ? 1 : 0;   /* T-1268: only "the map names this game" - no map (-1) or a teardown (-2) is not "may" */
            in.buildPending = BuildRowPendingFor(b);   /* another game's purchase or build row for it, not applied here yet */
            if (T.force != 0) { in.home = 0; in.recordsHome = 0; }   /* TEST-ONLY `townfill force`: the home answers are not asked */
            else { in.home = T392BuildingHasResidents(town, b, 0); in.recordsHome = StoreRecordsHomedAt(B.key); }
        }
        const int v = townrefill::FillBuilding(in);
        ++g_tfVerdict[v];
        if (townrefill::FillStops(v)) { TfStopTown(it, v); return; }
        if (townrefill::FillSkips(v))
        {
            if (townrefill::FillSkipFilled(v, B.setAside) != 0) { ++T.filled; ++g_tfBuildings; ++g_tfFilledViaReoffer; }   /* this refill's set-aside call was made by the re-offer */
            else if (v == townrefill::kFbSkipOwned) { ++g_tfSkippedOwned; if (in.buildPending > 0) ++g_tfBuildPending; }
            else if (v == townrefill::kFbSkipHome) ++g_tfSkippedHome; else ++g_tfSkippedNotPop;
            T.left.erase(T.left.begin() + T.cursor);
            continue;
        }
        if (v == townrefill::kFbWait)
        {
            const char* why = in.populatable < 0 ? "building-unread" : (in.home < 0 ? owedpop::HasName(in.home) : (in.buildPending < 0 ? "build-key-unread" : "area-not-this-game's"));
            if (TfPutOff(sid, B, now, why) != 0) ++T.cursor; else T.left.erase(T.left.begin() + T.cursor);
            continue;
        }
        if (factory == 0) { ++g_tfNoFactory; if (TfPutOff(sid, B, now, "no-factory") != 0) ++T.cursor; else T.left.erase(T.left.begin() + T.cursor); continue; }   /* no RootObjectFactory known yet */
        ++runs; ++B.tries;
        std::string st, pa;
        const int r = T392RerunBuilding(town, factory, b, bs, 1, &st, &pa, 0);   /* 1: the building's state step ran when its zone first loaded - not repeated; 0: no building named - its creations ask the town's question */
        const long long made = g_t580RunMade;
        const long long refused = (g_t581RunAsked - g_t581RunReached) + g_t580RunPending;
        const int after = townrefill::FillAfterRun(r, made, refused, B.tries);
        if (r == 0) B.setAside = 1;   /* the residents gate set this call aside: the re-offer makes the building's residents later */
        if (after == townrefill::kFrRetry)
        {
            ++g_tfRetried;
            if (TfPutOff(sid, B, now, r == 0 ? "set-aside" : (r < 0 ? "fault" : "refused")) != 0) ++T.cursor; else T.left.erase(T.left.begin() + T.cursor);
            continue;
        }
        if (after == townrefill::kFrGiveUp)
        {
            ++g_tfGivenUp;
            ErLine("[TOWNFILL] town " + sid + " building " + B.key + " given up: the engine call faulted " + N((long long)B.tries) + " time(s)");
            T.left.erase(T.left.begin() + T.cursor);
            continue;
        }
        if (made > 0) { ++T.filled; ++g_tfBuildings; } else ++g_tfRanEmpty;
        T.groups += made; g_tfGroups += made;
        if (made > 0 && (++g_tfFillLines, QuietLogPass(&s_rlTfFillLines, "[TOWNFILL] town", LogKeyOf(sid), LogKeyText(sid))))
        {
            const int homeNow = T392BuildingHasResidents(town, b, 0);   /* the made groups name the building as home: its residents hand, or the town's list */
            DebugLog("[TOWNFILL] town " + sid + " building " + B.key + " refilled (" + N(made) + " groups) home=" + (homeNow > 0 ? "named" : (homeNow == 0 ? "not-named" : "unread"))
                     + " refused=" + N(refused) + (pa.empty() ? std::string(" popAdd=none popUndone=none") : pa) + st + " (first 40; townFill[...] counts all)");
        }
        T.left.erase(T.left.begin() + T.cursor);
    }
    if (!T.left.empty()) return;
    const int done = townrefill::TownFillDone(T.filled);
    if (done == townrefill::kTdSend)
    {
        TfMarkRefilled(sid);
        ++g_tfDone;
        TfEndTown(it, "done: every building handled - REFILLED goes to the world server, so no game refills it again");
        return;
    }
    ++g_tfNothing;
    g_erSeen[sid].nothing = 1;
    TfEndTown(it, "found nothing to fill (every building a player's, homed, not one Kenshi fills, put off too long, or made no one) - nothing is sent");
}
static void TownRefillTick() { TownFillTick(); ErSendUnsent(); }
static std::string EmptyTownReport()
{
    return " emptyTown[checks,silent,settling,inFlight,notEmpty,accounted,said,dropped]=" + N(g_etChecks) + "," + N(g_etSilent) + "," + N(g_etSettling)
           + "," + N(g_etInFlight) + "," + N(g_etNotEmpty) + "," + N(g_etAccounted) + "," + N(g_etSaidN) + "," + N(g_etDropped);
}
static std::string TownRefillReport()
{
    long long lossTowns = 0, refilledTowns = 0, leftNow = 0;
    for (townrefill::Table::const_iterator it = g_erLoss.begin(); it != g_erLoss.end(); ++it) { if (it->second.losses != 0) ++lossTowns; if (it->second.refilled != 0) ++refilledTowns; }
    for (std::map<std::string, TfTown>::const_iterator it = g_tfRun.begin(); it != g_tfRun.end(); ++it) leftNow += (long long)it->second.left.size();
    std::string names, counts, fnames, fcounts;
    for (int i = 0; i < townrefill::kRdN; ++i) { if (i != 0) { names += ","; counts += ","; } names += townrefill::DecideName(i); counts += N(g_erDecide[i]); }
    for (int i = 0; i < townrefill::kFbN; ++i) { if (i != 0) { fnames += ","; fcounts += ","; } fnames += townrefill::FillName(i); fcounts += N(g_tfVerdict[i]); }
    return " emptyRefill[looks,sent,sendFailed,unsent,rowsIn,rowsBad,lossTowns,refilledTowns,ownerUnread]="
           + N(g_erLooks) + "," + N(g_erSent) + "," + N(g_erSendFailed) + "," + N((long long)g_erUnsent.size()) + "," + N(g_erRowsIn) + "," + N(g_erRowsBad)
           + "," + N(lossTowns) + "," + N(refilledTowns) + "," + N(g_erOwnerUnread)
           + " emptyRefillDecide[" + names + "]=" + counts
           + " townFill[towns,buildings,skippedOwned,skippedHome,retried,done]=" + N(g_tfTowns) + "," + N(g_tfBuildings) + "," + N(g_tfSkippedOwned) + "," + N(g_tfSkippedHome)
           + "," + N(g_tfRetried) + "," + N(g_tfDone)
           + " townFillMore[running,buildingsLeft,groups,skippedNotPopulated,ranEmpty,givenUp,gone,stopped,nothing,listFull,noFactory,linesDropped]="
           + N((long long)g_tfRun.size()) + "," + N(leftNow) + "," + N(g_tfGroups) + "," + N(g_tfSkippedNotPop) + "," + N(g_tfRanEmpty) + "," + N(g_tfGivenUp) + "," + N(g_tfGone)
           + "," + N(g_tfStopped) + "," + N(g_tfNothing) + "," + N(g_tfListFull) + "," + N(g_tfNoFactory) + "," + N(g_erLinesDropped)
           + " townFillVerdict[" + fnames + "]=" + fcounts
           + " townFillCap[waitGivenUp,filledViaReoffer,stopSent,buildRowPending,unsentOtherWorld]=" + N(g_tfWaitGivenUp) + "," + N(g_tfFilledViaReoffer)
           + "," + N(g_tfStopSent) + "," + N(g_tfBuildPending) + "," + N(g_erUnsentOtherWorld) + StoreGoneTownReport() + EmptyTownReport();
}
/* TEST-ONLY lever `townfill force | show` (command_channel.cpp), MAIN THREAD. force: within 120 s, the first town whose check-up looks
   at it within 4000 units of where this game's player character stands now - this game holding its area, the opening push in, the town
   no player's - starts its refill WITHOUT the empty-town verdict, and its buildings' home answers are not asked (a building that has
   residents gets the residents Kenshi first gave it once more). Every other answer is asked as always: the holder, the world server's
   row, this game's own deletes, a player's house, a building Kenshi's town population does not fill. show: the refills running here
   and the counts (read only). */
static std::string TownPopLeverImpl(const std::string& arg)
{
    if (arg != "drop") return "error townpop: usage `townpop drop` (TEST-ONLY)";
    if (::GetCurrentThreadId() != g_mainThread) return "error townpop: not on the main thread";
    void* const pc = (void*)GetTarget();
    float p[3] = { 0, 0, 0 };
    if (pc == 0 || TownPosPod(pc, p) == 0) return "error townpop drop: no player character position";
    g_tpDropPos[0] = p[0]; g_tpDropPos[1] = p[1]; g_tpDropPos[2] = p[2];
    g_tpDropArmed = 1;
    const std::string o = "ok townpop drop: the next check-up of a town within 4000 units of (" + N((long long)p[0]) + ", " + N((long long)p[2]) + ") that this game holds lowers group 1's target and cap by one person (TEST-ONLY)";
    DebugLog("[TOWNPOP] " + o);
    return o;
}
static std::string TownFillLeverImpl(const std::string& arg)
{
    if (arg == "show")
    {
        std::string o = "ok townfill running=" + N((long long)g_tfRun.size());
        for (std::map<std::string, TfTown>::const_iterator it = g_tfRun.begin(); it != g_tfRun.end(); ++it)
            o += " [" + it->first + " '" + it->second.name + "' left=" + N((long long)it->second.left.size()) + " filled=" + N((long long)it->second.filled) + " groups=" + N(it->second.groups) + " force=" + N((long long)it->second.force) + "]";
        o += TownRefillReport();
        DebugLog("[TOWNFILL] " + o);
        return o;
    }
    if (arg != "force") return "error townfill: usage `townfill force` (TEST-ONLY) | `townfill show`";
    if (::GetCurrentThreadId() != g_mainThread) return "error townfill: not on the main thread";
    void* const pc = (void*)GetTarget();
    float p[3] = { 0, 0, 0 };
    if (pc == 0 || TownPosPod(pc, p) == 0) return "error townfill force: no player character position";
    g_tfLeverPos[0] = p[0]; g_tfLeverPos[1] = p[1]; g_tfLeverPos[2] = p[2];
    g_tfLeverUntil = ::GetTickCount() + 120000;
    const std::string o = "ok townfill force: the next town looked at within 4000 units of (" + N((long long)p[0]) + ", " + N((long long)p[2]) + ") that this game holds starts its refill (TEST-ONLY; within 120 s)";
    DebugLog("[TOWNFILL] " + o);
    return o;
}
void detour_townPeriodic(void* town)
{
    orig_townPeriodic(town);   /* the engine's own check-up first, unchanged */
    T1341DeadMarkCheck(town);   /* T-1341: the game that runs the town's people clears the engine's wrong dead mark - before every reader below */
    TpEvent(town, kTpEvCheck);   /* T-1590: the town population record - laid on every game, written by the holder on a change (a death included: 0x927440 has no hook) */
    T392Reoffer(town);   /* T-392: the set-aside bar list and building residents get their second chance here */
    RefillCheck(town);
    Towns2Check(town);   /* towns2: the same post-hook - the game's marker rule picks the town's groups for the engine's own rebuild */
    ErFacts ef;   /* one look at the town, shared by the refill check and the empty-town detector */
    TownRefillCheck(town, &ef);   /* the refill decision for an empty town */
    const int verdict = EmptyTownCheck(town, ef);   /* an empty town nothing accounts for is named in one log line */
    TownFillStart(town, ef, verdict);   /* both say so: this game, holding the area, starts refilling it building by building */
}
static void RefillInstall(uintptr_t base)
{
    if (kTownPeriodicUpdateRva == 0) { ErrorLog("[REFILL] off: the address table has no TownPeriodicUpdate row - bars do not refill"); return; }
    if (coop::AddHook((void*)(base + kTownPeriodicUpdateRva), (void*)&detour_townPeriodic, (void**)&orig_townPeriodic) != coop::SUCCESS)
    { ErrorLog("[REFILL] AddHook Town::periodicTick 0x92BE50 failed - bars do not refill"); return; }
    g_rfHooked = true;
    DebugLog("[REFILL] hook installed: Town::periodicTick 0x92BE50 (post: on the game that holds a town, its bar is topped up to its usual size every 5 in-game days)");
}
/* MAIN THREAD (TownGenTick): rows the notebook could not take are sent again once it is linked */
static void RefillTick()
{
    if (g_rfUnsent.empty()) return;
    static DWORD last = 0; const DWORD now = ::GetTickCount();
    if (now - last < 5000) return;
    last = now;
    if (!StoreLinkIsUp()) return;
    const int me = StoreMySlot();
    if (me < 0) return;
    std::vector<coopbar::BarWireRow> rows;
    for (std::map<std::string, coopbar::BarRow>::iterator it = g_rfUnsent.begin(); it != g_rfUnsent.end() && rows.size() < coopbar::kBarMaxRows; ++it)
    {   /* T-1590 piece 2 (c): written at the world server's generation as it stands now, naming this game */
        it->second = coopbar::BarNextWrite(coopbar::BarWriteBase(g_rfServerGen[it->first], g_rfInflight[it->first]), it->second, me, it->second.sx, it->second.sy);
        coopbar::BarWireRow w; w.sid = it->first; w.row = it->second; rows.push_back(w);
    }
    std::vector<char> b;
    if (!coopbar::EncodeBarRows(&b, rows) || !StoreSendTownBar(b)) return;
    for (size_t i = 0; i < rows.size(); ++i) { coopbar::BarInflightSent(&g_rfInflight[rows[i].sid], rows[i].row.generation); g_rfUnsent.erase(rows[i].sid); }
    g_rfResent += (long long)rows.size();
}
static void RefillReport()
{
    DebugLog("[REFILL] REPORT checks=" + N(g_rfChecks) + " due=" + N(g_rfDue) + " waitedNearby=" + N(g_rfWaitedNearby) + " noBar=" + N(g_rfNoBar)
             + " toppedUp=" + N(g_rfToppedUp) + " addedPeople=" + N(g_rfAddedPeople) + " faults=" + N(g_rfFaults) + " noListLen=" + N(g_rfNoListLen) + " usualRecorded=" + N(g_rfUsualRecorded)
             + " usualFromLive=" + N(g_rfUsualFromLive) + " usualWaitList=" + N(g_rfUsualWaitList) + " recordSendFailed=" + N(g_rfRecordSendFailed)
             + " squadsAsked=" + N(g_rfSquadsAsked) + " full=" + N(g_rfFull) + " owed=" + N(g_rfOwed) + " owedDeferred=" + N(g_rfOwedDeferred) + " armedNoPend=" + N(g_rfArmedNoPend) + " settling=" + N(g_rfSettling) + " liveEmpty=" + N(g_rfLiveEmpty)
             + " noList=" + N(g_rfNoList) + " noClock=" + N(g_rfNoClock) + " offThread=" + N(g_rfOffThread) + " rows=" + N((long long)g_rfTable.size())
             + " rowsIn=" + N(g_rfRowsIn) + " rowsBad=" + N(g_rfRowsBad) + " unsent=" + N((long long)g_rfUnsent.size()) + " resent=" + N(g_rfResent)
             + " forcedPending=" + N((long long)g_rfForced.size()) + " hook=" + N(g_rfHooked ? 1 : 0) + " linesDropped=" + N(g_rfLinesDropped)
             + " lastFillAhead=" + N(g_rfAhead));
    /* refill3 (T382: forcedPending=1 for 400 s and nothing said why): every pending `refill now` target, with the last reason */
    int shown = 0;
    for (std::set<std::string>::const_iterator f = g_rfForced.begin(); f != g_rfForced.end() && shown < 8; ++f, ++shown)
    {
        std::map<std::string, RfForcedNote>::const_iterator w = g_rfForcedWhy.begin();
        for (; w != g_rfForcedWhy.end(); ++w) if (RfLower(w->first) == *f || RfLower(w->second.nm) == *f) break;
        if (w == g_rfForcedWhy.end())
            DebugLog("[REFILL] refill now: '" + RfStr(f->c_str()) + "' still pending on this game - no check-up of a town by that stringID or name has come to the refill here");
        else if (w->second.why.empty())
            DebugLog("[REFILL] refill now: '" + RfStr(f->c_str()) + "' still pending on this game - town '" + RfStr(w->second.nm.c_str()) + "' was matched as due; its top-up has not finished");
        else
            DebugLog("[REFILL] refill now: '" + RfStr(f->c_str()) + "' still pending on this game - town '" + RfStr(w->second.nm.c_str()) + "' last skipped "
                     + N((long long)((::GetTickCount() - w->second.whyAt) / 1000)) + " s ago: " + w->second.why);
    }
}
static void RefillTeardown()
{
    g_rfSeen.clear();   /* a hold belongs to the world that loaded the town */
    g_rfAheadSaid.clear(); g_rfPlant.clear();
    g_rfForcedWhy.clear();   /* refill3: the reasons belong to that world too (the targets stay, as before) */
    TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_rfFresh.clear(); g_rfListLen.clear(); ::LeaveCriticalSection(&g_tgLock);
}

} // namespace

/* T-1590 piece 2 (b) (towngen.h): the town's population id from its own sid and area square (TpIdOf) */
int TownGenTownPopId(void* town, std::string* tid)
{
    if (tid == 0) return 0;
    tid->clear();
    std::string sid; float tp[3] = { 0, 0, 0 }; int sx = 0, sy = 0, recordsIn = 0;
    if (TpIdOf(town, tid, &sid, tp, &sx, &sy, &recordsIn) == 0) { tid->clear(); return 0; }
    return 1;
}

int TownGenTownLives(void* town) { int active = 0, dead = 0; return (town != 0 && T2TownFlagsPod(town, &active, &dead) == 1 && dead == 0) ? 1 : 0; }   /* towngen.h */
void RaidRollInstall(uintptr_t base);   /* T-1122 roller: below, at the end of this namespace */
void InstallTownGen()
{
    g_mainThread = ::GetCurrentThreadId();   // provisional (preload); replaced on the first tick
    TgLockInit(); ZonesInitLocks();   // review-p4b HIGH-1: the two critical sections initialised here, once, before any worker can reach them
    const uintptr_t base = (uintptr_t)::GetModuleHandleA(0);
    RefillInstall(base);   /* refill1: the post-hook on Town::periodicTick 0x92BE50 */
    Towns2Install(base);
    RaidRollInstall(base);   /* T-1122 roller (owner 1577 c): an offline teammate's base rolled by the game in charge of its area */   /* towns2: the pre-hook on Faction::updateActivePlatoons 0x6BA810 (the act); the decision rides the refill's post-hook */
    coop::HookStatus h = coop::AddHook((void*)(base + kCreateRandomUnloadedSquadRva), (void*)&detour_create, (void**)&orig_create);
    if (h != coop::SUCCESS) { ErrorLog("[TOWN] AddHook createRandomUnloadedSquad failed - town generation is NOT gated"); return; }
    /* T-515: the building-state step (set-aside squads take it at load; the re-offer does not repeat it) */
    if (kBuildingSquadStateRva == 0) ErrorLog("[TOWN] BuildingSquadState not in the address table - a set-aside building's state waits for the re-offer");
    else if (coop::AddHook((void*)(base + kBuildingSquadStateRva), (void*)&detour_bldState, (void**)&orig_bldState) != coop::SUCCESS)
    { orig_bldState = 0; ErrorLog("[TOWN] AddHook building-state step 0x57E760 failed - a set-aside building's state waits for the re-offer"); }
    else DebugLog("[TOWN] hook installed: building-state step 0x57E760 (taken when squads are set aside, not repeated by the re-offer)");
    coop::HookStatus h2 = coop::AddHook((void*)(base + kSpawnTheBarFliesRva), (void*)&detour_barFlies, (void**)&orig_barFlies);
    if (h2 != coop::SUCCESS) ErrorLog("[TOWN] AddHook Town::spawnTheBarFlies failed - bar residents are NOT gated");
    else DebugLog("[TOWN] hook installed: Town::spawnTheBarFlies 0x9FBE50 (bar residents, the same decision)");
    DebugLog("[TOWN] hook installed: createRandomUnloadedSquad 0x57EA30 (DECISION 48: the game that HOLDS the area"
             " generates its town's people; there is no client declaration and no host exemption any more)");
}
void SetTownGenOn(bool on) { g_on = on; DebugLog(std::string("[TOWN] towngen ") + (on ? "on" : "off")); }
/* P8a: the world's groups are gone with the world, so the id set goes with the refusal keys beside it - a recycled
   pointer or a re-used id from a previous world must never answer `towngen` for a character in this one. */
void TownGenWorldTeardown() { for (int k = 0; k < kT1261Kinds; ++k) ::InterlockedExchange(&g_t1261Lines[k], 0);   /* T-1261 fold (review LOW 5): the first-5 lines are per world */
                             TownRefillTeardown(); ZonesSlotsSeenReset("world teardown");   /* review-recruit3 5b: auto counts THIS world's players only */
                             TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_refusedTowns.clear(); g_refusedByTown.clear(); g_pendingLogAt.clear(); g_elsewhereByTown.clear(); g_t580KeptByKey.clear(); g_t1099Parked.clear(); g_allowedTowns.clear(); g_tgCreatedIds.clear(); ::LeaveCriticalSection(&g_tgLock); { TgLockInit(); ::EnterCriticalSection(&g_tgLock); g_barPend.clear(); ::LeaveCriticalSection(&g_tgLock); } /* T-392 */ T392Teardown(); /* PROBE P085 */ for (int p085i = 0; p085i < 4096; ++p085i) { g_p085Squads[p085i] = 0; g_p085Residents[p085i] = 0; } /* refill1 */ RefillTeardown(); /* towns2 */ Towns2Teardown(); g_t2ByteSaid.clear(); g_t2DeadClearedTowns.clear(); /* T-1341: the re-set watch belongs to the world */ /* T-4 fold 1 (LOW-3): the byte line once per town per load */ }   /* F666: a Town pointer belongs to the world that made it */
int TownGenMadeThisPlatoon(const char* platoonId)
{
    if (platoonId == 0 || platoonId[0] == 0) return 0;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    const int hit = (g_tgCreatedIds.find(std::string(platoonId)) != g_tgCreatedIds.end()) ? 1 : 0;
    ::LeaveCriticalSection(&g_tgLock);
    return hit;
}
void TownGenTick() { ::InterlockedExchange(&g_linkedCached, ((StoreWelcomedThisLink() != 0) && StoreRelayLinked() && StoreWelcomePushDone() != 0) ? 1 : 0);   /* T-581: and the opening push is in - the owed rows are known before anything is made */   /* F665: THE NOTEBOOK LINK */
                     if (!g_mainThreadFromTick) { g_mainThread = ::GetCurrentThreadId(); g_mainThreadFromTick = true; DebugLog("[TOWN] main thread = " + N((long long)g_mainThread) + " (captured on the first tick)"); } RecruitDrainLines(); /* refill1 */ RefillTick(); /* towns2 */ Towns2Tick(); OwedTick(); /* the empty-town refill: a few buildings per frame, REFILLED sent */ TownRefillTick(); WanderSnapFill(); WanderDrain(); /* T-1235 */ }
static long long RefusedTownsCount() { TgLockInit(); ::EnterCriticalSection(&g_tgLock); const long long n = (long long)g_refusedTowns.size(); ::LeaveCriticalSection(&g_tgLock); return n; }
static long long TownGenCreatedIdCount() { TgLockInit(); ::EnterCriticalSection(&g_tgLock); const long long n = (long long)g_tgCreatedIds.size(); ::LeaveCriticalSection(&g_tgLock); return n; }
static std::string PerTownCounts()
{
    std::string s;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    for (std::map<std::string, long long>::const_iterator it = g_refusedByTown.begin(); it != g_refusedByTown.end(); ++it) s += " refused['" + it->first + "']=" + N(it->second);
    if (g_pendingElsewhere != 0) s += " pendingElsewhere=" + N(g_pendingElsewhere);   /* T-580: town checks (squad creations and bar-resident rolls) decision 34 let through because every listed note of the town has a known position in an area that does not hold it */
    if (g_t580RerunKept != 0) s += " rerunKeptPending=" + N(g_t580RerunKept) + " rerunGivenUpPending=" + N(g_t580RerunGivenUp);   /* T-580: residents re-runs that made nothing because decision 34 refused (kept, or parked at the bound - the same count as rerunParked) */
    if (g_t1099ParkN != 0 || g_t1099AskBuilding != 0) s += " rerunAskBuilding=" + N(g_t1099AskBuilding) + " rerunParked=" + N(g_t1099ParkN) + " rerunUnparked=" + N(g_t1099UnparkN) + " parkedNow=" + N((long long)g_t1099Parked.size());   /* T-1099: re-run creations asked the building's own question; re-runs parked at the bound, un-parked, parked now */
    for (std::map<std::string, long long>::const_iterator it = g_elsewhereByTown.begin(); it != g_elsewhereByTown.end(); ++it) s += " pendingElsewhere['" + it->first + "']=" + N(it->second);
    ::LeaveCriticalSection(&g_tgLock);
    return s;
}
/* PROBE-START: P385 */
#ifdef SW_DEV_BUILD
void P385StateSay(const std::string& tag, int all)   /* towngen.h */
{
    if (::GetCurrentThreadId() != g_mainThread) return;
    std::vector<void*> camps;
    CampTownsHere(&camps);
    long long written = 0, notLoaded = 0, unread = 0;
    for (size_t i = 0; i < camps.size(); ++i)
    {
        swlair::Facts f; std::string names;
        if (P385Read(camps[i], &f, &names, 0) == 0) { ++unread; continue; }
        if (all == 0 && f.squads == 0 && ZoneLoadedSectorTri(f.sx, f.sy) != 1) { ++notLoaded; continue; }
        DebugLog(swlair::StateLine(tag, P385Text(camps[i], f, names)));
        ++written;
    }
    DebugLog("[LAIR] state " + tag + " end camps=" + N((long long)camps.size()) + " written=" + N(written) + " notLoaded=" + N(notLoaded) + " unread=" + N(unread)
             + " asks[seen,made,written,unread]=" + N(g_p385Asked) + "," + N(g_p385Made) + "," + N(g_p385Written) + "," + N(g_p385Unread));
}
#endif
/* PROBE-END: P385 */
void ReportTownGen()
{
    /* PROBE-START: P385 */
#ifdef SW_DEV_BUILD
    P385StateSay("report", 0);
#endif
    /* PROBE-END: P385 */
    DebugLog(StoreSquadHoldReport());   /* T-1657: [STORE] REPORT squadHold */
    RecruitReport();   /* recruit3: [RECRUIT] REPORT */
    RefillReport();   /* refill1: [REFILL] REPORT */
    Towns2Report();   /* towns2: [TOWNS2] REPORT */
    DebugLog(WanderReportLine());   /* T-1235: [SPAWN] wander REPORT - the final count */
    DebugLog("[TG] towngen=" + std::string(g_on ? "on" : "off")
             + " towngenHolderGenerated=" + N(g_holderGenerated)
             + " towngenRefusedNotHolder=" + N(g_refusedNotHolder)
             + " towngenRefusedNoMap=" + N(g_refusedNoMap)
             + " nobodyYetDeferred[squad,residents,bar,character]=" + N(g_t1261NobodyYet[0]) + "," + N(g_t1261NobodyYet[1]) + "," + N(g_t1261NobodyYet[2]) + "," + N(g_t1261NobodyYet[3])   /* T-1261 (decision 1531): refused because nobody holds the area yet - T1261NobodyYet says what asks again for each kind */
             + " reofferHolderUnconfirmedWait=" + N(g_t1261OtherUnconfirmed)   /* T-1261 fold (review LOW 4): check-up waits on a naming not yet confirmed (T1261HolderConfirmedWait) */
             + " raidAllowedUnheld=" + N(g_raidAllowedUnheld)   /* T-1122 own raid squads */
             + " raidRefusedPending=" + N(g_raidRefusedPending)   /* T-1122 fold b */
             + " raidPassedNotebook=" + N(g_raidPassedNotebook)   /* T-1122 gate 1 (owner 1612 a) */
             + " townGenIds=" + N((long long)TownGenCreatedIdCount()) + " townGenIdOverflow=" + N(g_tgIdOverflow)
             + " seen=" + N(g_seen) + " refused=" + N(g_refused) + " refusedUnlinked=" + N(g_refusedUnlinked)
             + " allowed=" + N(g_allowed) + " unlinkedAllowed=" + N(g_unlinkedAllowed) + " noTown=" + N(g_noTown) + " noLease=" + N(g_noLease) + " readFault=" + N(g_readFault)
             + " leverOff=" + N(g_leverOff) + " offThread=" + N(g_offThread) + " refusalKeys(town x cause)=" + N((long long)RefusedTownsCount()) + " created[seen,recorded]=" + N(g_createdSeen) + "," + N(g_createdRecorded) + " callers=" + N((long long)g_callerCount) + " callerOverflowCalls=" + N(g_callerOverflow)
             + " refusedNoLease=" + N(g_refusedNoLease) + " off[refused,allowed,noLease,readFault,refusedUnlinked,refusedNoLease]=" + N(g_refusedOff) + "," + N(g_allowedOff) + "," + N(g_noLeaseOff) + "," + N(g_readFaultOff) + "," + N(g_refusedUnlinkedOff) + "," + N(g_refusedNoLeaseOff)
             + " teardown[refused,barFlies]=" + N(g_refusedTeardown) + "," + N(g_barFliesTeardown) + " (SPANS inside refused and barFlies refused, not extra buckets - how many refusals were the engine freeing the world rather than an answer about the area)"
             + " barDeferred[towns,repeat,answered,pendOverflow]=" + N(g_barDeferredTowns) + "," + N(g_barDeferredRepeat) + "," + N(g_barDeferredAnswered) + "," + N(g_barPendOverflow)
             + " t392[deferredBar,deferredResidents,reofferGenerated,reofferOther,reofferFilled,reofferGone,reofferFault,waitingNowBar,waitingNowResidents,resSeen,resNoTown,resNoKey,reofferHasResidents,sectorFromSpawn,sectorFromTown,sectorFromBuilding,squadsSetAside,asideRuns,asidePopAdd,rerunPopAdd,rerunPopUndone,rerunPopUndoneSum,rerunPopMismatch,rerunPopUnread]="
               + N(g_t392DeferBar) + "," + N(g_t392DeferRes) + "," + N(g_t392ReGen) + "," + N(g_t392ReOther) + "," + N(g_t392ReFilled) + "," + N(g_t392ReGone) + "," + N(g_t392ReFault)
               + "," + N(T392BarWaitingNow()) + "," + N((long long)T392ResCount()) + "," + N(g_t392ResSeen) + "," + N(g_t392ResNoTown) + "," + N(g_t392ResNoKey) + "," + N(g_t392ReHasRes)
               + "," + N(g_t392SecSpawn) + "," + N(g_t392SecTown) + "," + N(g_t392SecBuilding)
               + "," + N(g_t392SquadsAside) + "," + N(g_t392AsideRuns) + "," + N(g_t392AsidePopAdd) + "," + N(g_t392RerunPopAdd)
               + "," + N(g_t392RerunPopUndone) + "," + N(g_t392RerunPopUndoneSum) + "," + N(g_t392RerunPopMismatch) + "," + N(g_t392RerunPopUnread)
             + " t1076[ring1Party,gateMidLoad,reJudgedOnLoad,waitingLoading]=" + N(g_t1076Ring1Party)
               + "," + N(g_t1076MidLoad) + "," + N(g_t1076ReJudged) + "," + N(T1076LoadingNow())
             + " t515[stateApplied,stateFault,stateNoTemplate,stateNoHook,rerunStateSkipped,rerunStateRan,hooked,stateAppliedRefused]=" + N(g_t515Applied) + "," + N(g_t515Fault)
               + "," + N(g_t515NoTemplate) + "," + N(g_t515NoHook) + "," + N(g_t515RerunSkipped) + "," + N(g_t515RerunRan) + "," + N(orig_bldState != 0 ? 1 : 0) + "," + N(g_t515RefusedApplied)
             + " t966[rerunUnread,noInterior,switchedOn,noPlanName,planListed,noSavedPieces,nameTooLong,planHeld,setFault,restoreFault]=" + N(g_t966Why[layouthold::kWhyUnread])
               + "," + N(g_t966Why[layouthold::kWhyNoInterior]) + "," + N(g_t966Why[layouthold::kWhyOn]) + "," + N(g_t966Why[layouthold::kWhyNoName])
               + "," + N(g_t966Why[layouthold::kWhyPlanListed]) + "," + N(g_t966Why[layouthold::kWhyNotSaved]) + "," + N(g_t966Why[layouthold::kWhyNameLong])
               + "," + N(g_t966Why[layouthold::kWhyHold]) + "," + N(g_t966SetFault) + "," + N(g_t966RestoreFault)
             + OwedReport() + TownRefillReport()
             + " pending[refused,barFliesDeferred,residentsSetAside,residentsSetAsideNoKey,residentsSetAsideWaitingNow,reofferWaitsOnNote,homesGivenAtCheck]=" + N(g_refusedPending) + "," + N(g_barFliesDeferredPending) + "," + N(g_t591PendAside) + "," + N(g_t591PendAsideNoKey) + "," + N(T591WaitingNow()) + "," + N(g_t591WaitOnNote) + "," + N(g_t591HomeGivenAtCheck) + StoreHomeReport() + T805Report() + " residentsKeylessWaits=" + N(g_t591KeylessWaits)
             + " residentsWaitWhy[listUnread,groupHomeUnread,keylessGroup,handUnread,buildingNotFound]=" + N(g_t798WaitWhy[0]) + "," + N(g_t798WaitWhy[1]) + "," + N(g_t798WaitWhy[2]) + "," + N(g_t798WaitWhy[3]) + "," + N(g_t798WaitWhy[4])
             + " repairNobody=" + N(g_t1090RepairNobody) + " templateNobody[aside,reoffer]=" + N(g_t1090AsideNobody) + "," + N(g_t1090ReofferNobody)
             + " residentsRepaired[looked,setAside,listFull,gateShut,notPopulatable,refused]=" + N(g_t392RepairLooked) + "," + N(g_t392RepairSetAside) + "," + N(g_t392RepairListFull) + "," + N(g_t392RepairGateShut) + "," + N(g_t392RepairNotPop) + "," + N(g_t392RepairRefused)
             + " residentsGroupFaultGivenUp=" + N(g_t798GroupFaultGivenUp) + " cached[linked]=" + N((long long)g_linkedCached)
             + " mainThread=" + N((long long)g_mainThread) + (g_mainThreadFromTick ? "(tick)" : "(preload)") + " barFlies[seen=leverOff+noTown+readFault+allowed+refused+refusedUnlinked; off; drainFault; drainOddCount; budgetEntriesDropped(each 0..N squads)]=" + N(g_barFliesSeen) + "=" + N(g_barFliesLeverOff) + "+" + N(g_barFliesNoTown) + "+" + N(g_barFliesReadFault) + "+" + N(g_barFliesAllowed) + "+" + N(g_barFliesRefused) + "+" + N(g_barFliesRefusedUnlinked) + " deferredNotDrained=" + N(g_barFliesDeferred) + ";" + N(g_barFliesOff) + ";" + N(g_barFliesDrainFault) + ";" + N(g_barFliesDrainOdd) + ";" + N(g_barFliesDropped) + PerTownCounts()
             + " repairReopen[sent,stored,refused,full]=" + N(g_repairReopenSent) + "," + N(g_repairReopenAccepted) + "," + N(g_repairReopenRefused) + "," + N(g_repairReopenFull)
             + "  |  seen = leverOff + refusedUnlinked + unlinkedAllowed + readFault + noLease + refusedNoLease + allowed + refused + t392 squadsSetAside + pending[refused] + the wandering groups refused (noTown is not in it: those are counted again where they end); offThread spans ALL buckets, off[] only the six lease ones; sum(refused[...]) = refused + refusedNoLease + refusedUnlinked + barFlies refused + barFlies refusedUnlinked + pending[refused] + pending[barFliesDeferred] (creations and bar passes mixed; keys reset per world, totals never)."
               "  THE RULE: the three towngen* numbers are the whole rule, and THEIR UNIT IS CREATION DECISIONS,"
               " NOT PEOPLE - a town-squad creation and one whole bar-resident pass each count 1, and the two gates are"
               " mixed in all three, exactly as sum(refused[...]) below already mixes them. towngenHolderGenerated is every"
               " decision this game took to generate because the notebook says it holds the area; towngenRefusedNotHolder"
               " every one it refused because another game holds it or nobody does; towngenRefusedNoMap every one it refused"
               " because there was no fresh area map to ask.  RETIRED THIS BUILD, so a readout writes ABSENT and not zero: clientMode,"
               " hostSeen, the barFlies host= span, the host field of cached[], and the two causes not-mine and"
               " held-by-other, which are now one not-holder cause carrying holder=other|nobody.  stale-lease is now"
               " no-map and fires on BOTH games.  noLease and noLeaseOff can only read 0 from this build on: they counted"
               " creations allowed with no area map, which the rule does not permit.  deferredNotDrained is the bar"
               " list this game refused WITHOUT consuming it, which is the repair - those residents can still be made."
               "  towngenFallbackLowerSlot is RETIRED (it had no writer), so a readout"
               " writes ABSENT and not zero.  THE 1 Hz"
               " BAR RE-OFFER IS DELETED and a deferral waits for the engine's own zone re-activation again -"
               " re-offering meant calling Town::spawnTheBarFlies through a Town pointer cached for up to 32 s from"
               " the main thread, and Town lifetime is not established. barDeferred[towns,repeat,"
               "answered,pendOverflow] measures what that costs: `towns` distinct towns that deferred at least once,"
               " `repeat` deferrals onto a town already waiting, `answered` waiting towns a later engine pass went on"
               " to answer, `pendOverflow` deferrals past the 64-town table.  towns > 0 with answered == 0 is the"
               " case the deleted pass existed for, and it is the evidence a safe replacement would need."
               "  barResidentsReoffered and barReoffer[dropped,goneStale] are RETIRED with it, so a readout writes"
               " ABSENT and not zero. The pre-link cause is now `no-notebook` and it asks the NOTEBOOK"
               " link; `pre-link` is RETIRED, so a readout writes ABSENT and not zero.");
}
/* THE TEST-ONLY `raidnow <faction name>` LEVER (T-1122; command_channel.cpp, MAIN THREAD). It starts one campaign of the named
   faction now, through the engine's own campaign start, without the dice the war manager's update rolls (src/common/raidnow.h has
   the reads). The war manager's update 0x9CA440 (Read, decomp_9ca440.txt:216-311): only when the war manager (Faction+0x88) has no
   campaign running (+0x70 count) and none waiting to start (+0xC0 count), it walks its campaign kinds (+0xD8 count, the array at
   +0xE0); for each enabled kind (kind+0x11) it asks the kind's target finder (kind vtable +0x00: kind, the player faction
   PlayerInterface+0x2A0, an 8-byte out slot) and that target's chance (kind vtable +0x08: kind, the player faction, the target),
   keeps the kinds whose chance beats rand(), picks one of them by weight, asks its target finder again and, when it finds one,
   starts it: 0x9C8960(war manager, target, kind, the out slot's value). The lever makes the same calls with the same arguments and
   leaves out the two random draws: of the enabled kinds that find a target it starts the one with the highest chance
   (raidnow::PickKind). Started = the war manager's running count went up.
   T-1122 kind choice (owner 1500 a): `raidnow <faction name> kind <name piece|#index>` starts, of the kinds that piece or place names
   and that found a target, the one with the highest chance (raidnow::PickKindSel); none = the `kind not found` line listing every
   kind. Every read of the kinds prints a `[RAID] raidnow kinds (TEST-ONLY)` line: each kind's place, name, enabled, target, chance. */
static unsigned long long kRaidPlayerIfaceRva = 0; static coop::AddrReg kRaidPlayerIfaceRva_reg("PlayerInterfaceGlobal", &kRaidPlayerIfaceRva);   /* a POINTER VARIABLE; Steam_1.0.65 0x2133630 */
static unsigned long long kRaidClockRva = 0; static coop::AddrReg kRaidClockRva_reg("ClockOwnerPtr", &kRaidClockRva);   /* a POINTER VARIABLE; Steam_1.0.65 0x212F3C0 - read for the lines' world time only */
static unsigned long long kWarCampaignStartRva = 0; static coop::AddrReg kWarCampaignStartRva_reg("WarCampaignStart", &kWarCampaignStartRva);   /* Steam_1.0.65 0x9C8960, Steam_1.0.68 0x9C9830 - T-1555: HOOKED (the claim at the start, RcStartDetour), so a strict row */
static unsigned long long kRqQueueRva = 0; static coop::AddrReg kRqQueueRva_reg("WarCampaignQueue", &kRqQueueRva);   /* Steam_1.0.65 0x9C8540, Steam_1.0.68 0x9C9410 - T-1555 queued campaigns: HOOKED (the waiting record, RqQueueDetour), so a strict row */
/* the campaign queue FactionWarMgr 0x9C8540 (decomp_9c8540:4-5): war manager, target, the campaign template's GameData (the kind's
   +0x138, looked up or made by 0x9C83B0), the delay's two ends (floats: they go straight to 0x9B0DB0(float, float), decomp_9b0db0:5;
   decomp_9cad50:119 passes a float), the raiders' home town (0 = the engine picks the nearest, :34-37), a flag (1 = skip the
   running-list test, :63) and the faction a redirect came from (:45). Returns nothing; the entry is the waiting list's last item. */
typedef void (*RqQueueFn)(void* wm, void* target, void* tmplGd, float delayMin, float delayMax, void* home, char flag, void* fromFaction);
typedef void* (*RaidFindTargetFn)(void* kind, void* playerFaction, void* outSlot);   // campaign kind vtable +0x00
typedef float (*RaidChanceFn)(void* kind, void* playerFaction, void* target);        // campaign kind vtable +0x08
typedef void* (*WarCampaignStartFn)(void* warManager, void* target, void* kind, void* extra);
const size_t kRaidWarManagerOff = 0x88;    // Faction: the war manager pointer
const size_t kRaidWarRunningOff = 0x70;    // war manager: running campaigns (count)
const size_t kRaidWarWaitingOff = 0xC0;    // war manager: campaigns waiting to start (count)
const size_t kRaidWarKindsOff   = 0xD8;    // war manager: campaign kinds it can roll (count)
const size_t kRaidWarKindArrOff = 0xE0;    // war manager: the campaign kinds (array of pointers)
const size_t kRaidKindEnabledOff = 0x11;   // campaign kind: the update only asks kinds with this byte set
const size_t kRaidKindDataOff   = 0x138;   // campaign kind: its GameData record (the name the engine prints, at +0x28)
const size_t kRaidIfaceFactionOff = 0x2A0; // PlayerInterface: the player faction
const size_t kRaidClockNowOff   = 0xA0;    // the clock object: now (double, in-game hours)
static bool RaidPtrOk(const void* p) { return p != 0 && (uintptr_t)p > 0x10000 && (uintptr_t)p < 0x00007FFFFFFFFFFFull; }
struct RaidNowRead
{
    void* wm; void* playerFaction; void* kind; void* target; void* extra; void* campaign;
    int running, waiting, kinds, enabled, withTarget, pick, runningAfter, stage;
    float chance; float pos[4];
    double now; int haveNow;   /* the world time (in-game hours); haveNow 0 = no clock */
    char kindName[96];
    int matched;   /* T-1122 kind choice: the kinds the choice names (every kind when none was given) */
    char kindNames[raidnow::kKindsMax][raidnow::kKindNameMax];   /* every kind's name, "" when unread */
    signed char kEnabled[raidnow::kKindsMax]; int kHas[raidnow::kKindsMax]; float kChance[raidnow::kKindsMax];
};
/* 1 = started (the running count went up); 2 = the start was called and the running count did not go up; 0 = no enabled kind found
   a target, or the picked kind found none on the second ask (nothing started); -1 = the faction has no war manager; -3 = the war
   manager does not look like the 1.0.65 layout (nothing called); -4 = a campaign runs or waits (the update would not roll either;
   nothing started); -5 = no player faction (the row unbound or the pointer empty); -6 = the start row unbound; -2 = a fault
   (r->stage: 1 reading, 2 asking the kinds, 3 the second ask, 4 the start); -7 = a choice was given (sel) and none of the kinds it
   names found a target (nothing started). No C++ object here (C2712). */
static int RaidNowStartPod(void* faction, RaidNowRead* r, const raidnow::KindSel* sel, float queueDelay = -1.0f)
{
    if (queueDelay < 0.0f ? kWarCampaignStartRva == 0 : kRqQueueRva == 0) return -6;   /* queueDelay >= 0: T-1555 raidqueue - the queue row instead */
    const unsigned long long ifaceAt = (kRaidPlayerIfaceRva != 0) ? AddrAbs(kRaidPlayerIfaceRva) : 0;
    if (ifaceAt == 0) return -5;
    const WarCampaignStartFn start = kWarCampaignStartRva != 0 ? (WarCampaignStartFn)(uintptr_t)AddrAbs(kWarCampaignStartRva) : 0;
    int hasTarget[raidnow::kKindsMax]; float chance[raidnow::kKindsMax];
    r->stage = 1;
    __try
    {
        void* iface = *(void**)(uintptr_t)ifaceAt;
        if (!RaidPtrOk(iface)) return -5;
        r->playerFaction = *(void**)((char*)iface + kRaidIfaceFactionOff);
        if (!RaidPtrOk(r->playerFaction)) return -5;
        const unsigned long long clockAt = (kRaidClockRva != 0) ? AddrAbs(kRaidClockRva) : 0;
        void* clk = (clockAt != 0) ? *(void**)(uintptr_t)clockAt : 0;
        if (RaidPtrOk(clk)) { r->now = *(const double*)((const char*)clk + kRaidClockNowOff); r->haveNow = 1; }
        void* wm = *(void**)((char*)faction + kRaidWarManagerOff);
        r->wm = wm;
        if (!RaidPtrOk(wm)) return -1;
        r->running = *(const int*)((const char*)wm + kRaidWarRunningOff);
        r->waiting = *(const int*)((const char*)wm + kRaidWarWaitingOff);
        r->kinds = *(const int*)((const char*)wm + kRaidWarKindsOff);
        void* const* arr = *(void* const* const*)((const char*)wm + kRaidWarKindArrOff);
        /* the offsets are read from the 1.0.65 code; counts outside their range or a missing kind array mean this version lays the
           war manager out differently - call nothing */
        if (r->running < 0 || r->running > 256 || r->waiting < 0 || r->waiting > 256 || r->kinds < 0 || r->kinds > raidnow::kKindsMax
            || (r->kinds > 0 && !RaidPtrOk(arr))) return -3;
        if (queueDelay < 0.0f && (r->running != 0 || r->waiting != 0)) return -4;   /* a queue goes beside them, as the dialogue's does */
        r->stage = 2;
        for (int i = 0; i < r->kinds; ++i)
        {
            hasTarget[i] = 0; chance[i] = 0.0f;
            void* k = arr[i];
            if (RaidPtrOk(k))
            {
                const char* kgd = *(const char* const*)((const char*)k + kRaidKindDataOff);
                if (!RaidPtrOk(kgd) || RcNamePod(kgd, r->kindNames[i], raidnow::kKindNameMax) == 0) r->kindNames[i][0] = 0;
            }
            if (raidnow::KindMatches(sel, i, r->kindNames[i]) != 0) ++r->matched;
            if (!RaidPtrOk(k) || *((const char*)k + kRaidKindEnabledOff) == 0) continue;
            r->kEnabled[i] = 1;
            ++r->enabled;
            void* const* kvt = *(void* const* const*)k;
            unsigned long long kslot[2] = { 0, 0 };
            void* t = ((RaidFindTargetFn)kvt[0])(k, r->playerFaction, kslot);
            if (t == 0) continue;
            hasTarget[i] = 1; ++r->withTarget;
            chance[i] = ((RaidChanceFn)kvt[1])(k, r->playerFaction, t);
        }
        for (int i = 0; i < r->kinds; ++i) { r->kHas[i] = hasTarget[i]; r->kChance[i] = chance[i]; }
        const int chose = (sel != 0 && sel->given != 0) ? 1 : 0;
        r->pick = chose != 0 ? raidnow::PickKindSel(hasTarget, chance, r->kindNames, r->kinds, sel) : raidnow::PickKind(hasTarget, chance, r->kinds);
        if (r->pick < 0) return chose != 0 ? -7 : 0;
        r->kind = arr[r->pick];
        r->chance = chance[r->pick];
        const char* gd = *(const char* const*)((const char*)r->kind + kRaidKindDataOff);
        if (!RaidPtrOk(gd) || RcNamePod(gd, r->kindName, (int)sizeof(r->kindName)) == 0) r->kindName[0] = 0;
        r->stage = 3;
        void* const* vt = *(void* const* const*)r->kind;
        unsigned long long slot[2] = { 0, 0 };
        r->target = ((RaidFindTargetFn)vt[0])(r->kind, r->playerFaction, slot);
        if (r->target == 0) return 0;
        r->extra = (void*)(uintptr_t)slot[0];
        ((GetPositionFn)(*(void* const* const*)r->target)[0x40 / sizeof(void*)])(r->target, r->pos);   /* as 0x9C8960 asks it */
        r->stage = 4;
        if (queueDelay >= 0.0f)
        {   /* T-1555 queued campaigns, the raidqueue lever: queued through the engine's own queue - its HOOKED address, so the waiting
               record is written as for any queue - as the dialogue's 0x9CACD0 queues (war manager, target, template GameData) */
            ((RqQueueFn)(uintptr_t)AddrAbs(kRqQueueRva))(wm, r->target, (void*)gd, queueDelay, queueDelay, 0, 0, 0);
            r->runningAfter = *(const int*)((const char*)wm + kRaidWarWaitingOff);   /* the WAITING count after */
            return r->runningAfter > r->waiting ? 1 : 2;
        }
        r->campaign = start(wm, r->target, r->kind, r->extra);
        r->runningAfter = *(const int*)((const char*)wm + kRaidWarRunningOff);
        return r->runningAfter > r->running ? 1 : 2;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
/* T-1122 kind choice: every kind read, as ` #<place> '<name>' enabled=<0|1> target=<0|1> chance=<x|->;` */
static std::string RaidKindList(const RaidNowRead& r)
{
    std::string out;
    for (int i = 0; i < r.kinds && i < raidnow::kKindsMax; ++i)
    {
        char b[160];
        if (r.kHas[i] != 0) _snprintf(b, 159, " #%d '%s' enabled=%d target=1 chance=%.4f;", i, r.kindNames[i], (int)r.kEnabled[i], (double)r.kChance[i]);
        else _snprintf(b, 159, " #%d '%s' enabled=%d target=0 chance=-;", i, r.kindNames[i], (int)r.kEnabled[i]);
        b[159] = 0; out += b;
    }
    return out;
}
std::string RaidRollLever(const std::string& rest);   /* T-1122 roller: below */
std::string RaidNowLever(const std::string& rest)
{
    const char* rollerRest = 0;
    if (raidroll::LeverIsRoller(rest.c_str(), &rollerRest) != 0) return RaidRollLever(std::string(rollerRest));   /* `raidnow roller ...`: the roller's own road */
    std::string name; raidnow::KindSel sel;
    if (raidnow::ParseArgs(rest, &name, &sel) == 0)
    { ErrorLog("[RAID] raidnow error: usage raidnow <faction name> [kind <name piece|#index>] (a name of 1 to " + N((long long)raidnow::kNameMax) + " characters; a piece of 1 to " + N((long long)raidnow::kPieceMax) + ", or # and 0 to " + N((long long)(raidnow::kKindsMax - 1)) + ")"); return "error raidnow usage"; }
    const std::string choice = sel.given == 0 ? std::string() : (sel.index >= 0 ? "#" + N((long long)sel.index) : std::string(sel.piece));
    if (g_mainThread != 0 && ::GetCurrentThreadId() != g_mainThread)
    { ErrorLog("[RAID] raidnow error: not on the main thread - nothing started"); return "error raidnow not main thread"; }
    ::GameWorld* w = GameWorldPtr();
    if (!RaidPtrOk(w) || !RaidPtrOk(w->factionDirectory))
    { ErrorLog("[RAID] raidnow error: no world loaded - '" + name + "' not looked up"); return "error raidnow no world"; }
    ::Faction* f = w->factionDirectory->findFactionByName(name);
    if (!RaidPtrOk(f))
    { ErrorLog("[RAID] raidnow error: faction '" + name + "' not found (the 'factions' command lists real names) - nothing started"); return "error raidnow not found"; }
    RaidNowRead r; std::memset(&r, 0, sizeof(r)); r.pick = -1;
    const int rc = RaidNowStartPod((void*)f, &r, &sel);
    if (rc == -6) { ErrorLog("[RAID] raidnow error: the campaign start row (WarCampaignStart) is unbound - nothing started"); return "error raidnow no start"; }
    if (rc == -5) { ErrorLog("[RAID] raidnow error: no player faction (PlayerInterfaceGlobal unbound or empty) - nothing started"); return "error raidnow no player faction"; }
    if (rc == -1) { ErrorLog("[RAID] raidnow error: faction '" + name + "' has no war manager (Faction+0x88 empty) - nothing started"); return "error raidnow no war manager"; }
    if (rc == -3) { ErrorLog("[RAID] raidnow error: faction '" + name + "' - the war manager's counts (running " + N((long long)r.running) + ", waiting " + N((long long)r.waiting) + ", kinds " + N((long long)r.kinds) + ") do not look like this game version's layout - nothing started"); return "error raidnow layout"; }
    if (rc == -4) { DebugLog("[RAID] raidnow busy (TEST-ONLY): faction '" + name + "' - running campaigns " + N((long long)r.running) + ", waiting " + N((long long)r.waiting) + " (the war manager's update would not roll either) - nothing started"); return "error raidnow busy"; }
    if (rc == -2) { ErrorLog("[RAID] raidnow error: faction '" + name + "' - FAULT at stage " + N((long long)r.stage) + " (1 reading, 2 asking the kinds, 3 the second ask, 4 the campaign start)"); return "error raidnow fault"; }
    if (rc == -7)
    {
        ErrorLog("[RAID] raidnow kind not found (TEST-ONLY): faction '" + name + "' - no campaign kind named by 'kind " + choice + "' (" + N((long long)r.matched)
                 + " named) is enabled with a target for the player faction - nothing started; its " + N((long long)r.kinds) + " kinds:" + RaidKindList(r));
        return "error raidnow kind not found";
    }
    DebugLog("[RAID] raidnow kinds (TEST-ONLY): faction '" + name + "' choice " + (sel.given != 0 ? "'kind " + choice + "' (" + N((long long)r.matched) + " named)" : std::string("none (the highest chance)"))
             + " - its " + N((long long)r.kinds) + " kinds:" + RaidKindList(r));
    char b[640];
    if (rc == 0)
    {
        _snprintf(b, 639, "[RAID] raidnow no target (TEST-ONLY): faction '%s' warManager=%p - of its %d campaign kinds %d enabled, %d found a target for the player faction %p%s - nothing started",
                  name.c_str(), r.wm, r.kinds, r.enabled, r.withTarget, r.playerFaction, r.pick >= 0 ? " (the picked kind found none on the second ask)" : "");
        b[639] = 0; DebugLog(b);
        return "error raidnow no target";
    }
    const std::string chosenBy = sel.given != 0 ? ", chosen by 'kind " + choice + "'" : std::string();
    _snprintf(b, 639, "[RAID] raidnow target (TEST-ONLY): faction '%s' warManager=%p kind #%d '%s' (%d enabled, %d with a target; chance %.4f, dice skipped%s) target=%p at (%.0f, %.0f) extra=%p worldTime %.4f - starting it through the engine's campaign start",
              name.c_str(), r.wm, r.pick, r.kindName, r.enabled, r.withTarget, (double)r.chance, chosenBy.c_str(), r.target, (double)r.pos[0], (double)r.pos[2], r.extra, r.haveNow != 0 ? r.now : -1.0);
    b[639] = 0; DebugLog(b);
    if (rc == 2)
    {
        _snprintf(b, 639, "[RAID] raidnow not started (TEST-ONLY): faction '%s' kind '%s' - the engine's campaign start returned %p and the running campaigns stayed %d -> %d",
                  name.c_str(), r.kindName, r.campaign, r.running, r.runningAfter);
        b[639] = 0; ErrorLog(b);
        return "error raidnow not started";
    }
    _snprintf(b, 639, "[RAID] raidnow started (TEST-ONLY): faction '%s' kind '%s' campaign=%p worldTime %.4f - running campaigns %d -> %d",
              name.c_str(), r.kindName, r.campaign, r.haveNow != 0 ? r.now : -1.0, r.running, r.runningAfter);
    b[639] = 0; DebugLog(b);
    return "ok raidnow " + name + " started";
}
/* T-1555 queued campaigns: TEST-ONLY `raidqueue <faction name> [delay hours]` (command_channel.cpp, MAIN THREAD) - one campaign of the
   faction QUEUED at the player's base: the kind raidnow would start (enabled, its target finder names a target for the player faction,
   the highest chance; dice skipped) is queued through the engine's own campaign queue 0x9C8540 (its hooked address), as the dialogue's
   0x9CACD0 queues one; the delay (default 0.5 h, 0 to 240) is both ends of the engine's random delay. The queue hook writes the waiting
   record ([RAIDREC] waiting write). One [RAID] raidqueue line, or an error line. */
std::string RaidQueueLever(const std::string& rest)
{
    std::string name = rest;
    double delay = 0.5;
    {
        const size_t a = name.find_first_not_of(" \t\r\n"), e = name.find_last_not_of(" \t\r\n");
        name = (a == std::string::npos) ? std::string() : name.substr(a, e - a + 1);
        const size_t sp = name.find_last_of(" \t");
        if (sp != std::string::npos)
        {   /* a last word that reads whole as a number is the delay; the name may hold spaces */
            const std::string last = name.substr(sp + 1);
            char* end = 0;
            const double d = std::strtod(last.c_str(), &end);
            if (!last.empty() && end != 0 && *end == 0) { delay = d; name = name.substr(0, name.find_last_not_of(" \t", sp) + 1); }
        }
    }
    if (name.empty() || name.size() > (size_t)raidnow::kNameMax || !(delay >= 0.0 && delay <= 240.0))
    { ErrorLog("[RAID] raidqueue error: usage raidqueue <faction name> [delay hours] (a name of 1 to " + N((long long)raidnow::kNameMax) + " characters; a delay of 0 to 240 hours, default 0.5)"); return "error raidqueue usage"; }
    if (g_mainThread != 0 && ::GetCurrentThreadId() != g_mainThread) { ErrorLog("[RAID] raidqueue error: not on the main thread - nothing queued"); return "error raidqueue not main thread"; }
    ::GameWorld* w = GameWorldPtr();
    if (!RaidPtrOk(w) || !RaidPtrOk(w->factionDirectory)) { ErrorLog("[RAID] raidqueue error: no world loaded - '" + name + "' not looked up"); return "error raidqueue no world"; }
    ::Faction* f = w->factionDirectory->findFactionByName(name);
    if (!RaidPtrOk(f)) { ErrorLog("[RAID] raidqueue error: faction '" + name + "' not found (the 'factions' command lists real names) - nothing queued"); return "error raidqueue not found"; }
    RaidNowRead r; std::memset(&r, 0, sizeof(r)); r.pick = -1;
    const int rc = RaidNowStartPod((void*)f, &r, 0, (float)delay);
    char b[640];
    if (rc < 0 || rc == 0)
    {
        _snprintf(b, 639, "[RAID] raidqueue not queued (TEST-ONLY): faction '%s' - code %d (-6 the queue row unbound, -5 no player faction, -1 no war manager, -3 layout, -2 fault at stage %d, 0 no kind found a target: %d kinds, %d enabled, %d with a target)",
                  name.c_str(), rc, r.stage, r.kinds, r.enabled, r.withTarget);
        b[639] = 0; ErrorLog(b);
        return "error raidqueue not queued";
    }
    _snprintf(b, 639, "[RAID] raidqueue %s (TEST-ONLY): faction '%s' warManager=%p kind #%d '%s' target=%p at (%.0f, %.0f) delay %.3f h worldTime %.4f - waiting entries %d -> %d%s",
              rc == 1 ? "queued" : "NOT queued", name.c_str(), r.wm, r.pick, r.kindName, r.target, (double)r.pos[0], (double)r.pos[2], delay, r.haveNow != 0 ? r.now : -1.0, r.waiting, r.runningAfter,
              rc == 1 ? " - through the engine's own queue 0x9C8540" : " (the engine refused: one entry per template and target, a running one of them, or the template's faction override put it on another war manager)");
    b[639] = 0;
    if (rc == 1) DebugLog(b); else ErrorLog(b);
    return rc == 1 ? "ok raidqueue " + name + " queued" : "error raidqueue not queued";
}
/* ===================================================================================================================================
   T-1122 THE ROLLER FOR AN OFFLINE OWNER'S BASE (owner decision 1577 c, 2026-11-09, as narrowed by owner decision 1579 a; src/common/
   raidroll.h has the rule and the pure decisions). While a base's owner is OFFLINE (the world server's PLAYERS roster), the game IN
   CHARGE of the base's area (owner rule 1556) rolls raids for it when that game is a teammate's and a member of the owner's team
   stands within 2500 of the base. NO CALL-OFF (owner 1579 a): a raid of such a roll that reaches the base with nobody of the team
   there WAITS as in single player (the engine's own wait for the announcement, decomp_9c6220:110-119) and starts when a team member
   - the teammate, or the owner logging in - is near (the announcement's owner test counts teammates, policy.cpp RaidNearTeam). While
   it waits or runs the base is busy for this roll (raidroll::BusyFor). With the owner online the roller does not roll.
   THE HOOKS (Read, our decompile of Steam 1.0.65):
     - FactionWarMgr::update 0x9CA440 (its one caller is the faction update 0x6B9470; MAIN THREAD here, anything else passes through
       and is counted): before it, roller campaigns leave the running list when they alone would stop a due engine roll
       (raidroll::HideForUpdate, as store.cpp's RaidCampSaveHide takes borrowed ones out around a save) and come back after it;
       after it, this war manager's roll for each offline teammate whose own 6.0 h timer is due.
     - the town lister 0x927E90 (dir, out list, faction): only while the roller asks a kind's target finder 0x9C4FB0 - whose second
       half lists towns for the GLOBAL player faction (bytes 0x9C5307-0x9C5321) - it is asked for the owner's stand-in instead and its
       list is cut to the towns this rule covers (raidroll::Covers). Whatever road the finder took, its answer is started only when it
       is the owner's town AND covered (raidroll::TargetOk; review fold 1 H1).
   THE ROLL is the engine's: each enabled kind's finder (vtable +0x00) and score (vtable +0x08) - the score with the kind's repeat
   stamp (kind+0x108) swapped for this owner's own around the call; the town-level test the score skips for a faction without a
   PlayerInterface done here (fold 1 M1) - the two draws (raidroll::PickWeighted), the finder asked again and the start 0x9C8960
   (WarCampaignStart), whose stamp write goes to this owner's stamp and the kind's own is put back, with the kind's 'faction
   override' follow-up count held at 0 around it (fold 1 M3: no follow-up campaigns on other war managers outside this rule).
   KEPT ON THE WORLD SERVER (T-1497 fix 2, F2212 A+; src/common/raidrollrec.h): the roll timer and the kinds' repeat stamps for an
   offline owner are one record per (raiding faction, owner), raidroll.<owner slot>.<faction sid>, read and written by whichever
   teammate's game rolls (the owner's own engine keeps its own stamps in its save). A game acts for an owner only once the world
   server's records are all in (the whole feed's AREA_DONE: the record is placed in no area); no record = a staggered first roll, a
   long-missed timer = one staggered roll later (never a burst), a timer ahead by more than a period (the clock went back) = rewritten.
   A campaign in a save is an ordinary one. */
static unsigned long long kRrWarUpdateRva = 0;  static coop::AddrReg kRrWarUpdateRva_reg("FactionWarMgrUpdate", &kRrWarUpdateRva);              /* Steam_1.0.65 0x9CA440 */
static unsigned long long kRrTownsOfRva = 0;    static coop::AddrReg kRrTownsOfRva_reg("TownsOfFaction", &kRrTownsOfRva);                        /* Steam_1.0.65 0x927E90 */
typedef void (*RrWarUpdateFn)(void* wm);
typedef void* (*RrTownsOfFn)(void* dir, void* out, void* faction);
typedef void* (*RrFactionOfFn)(void* obj);     /* town vtable +0x58: its faction */
static RrWarUpdateFn orig_rrWarUpdate = 0;
static RrTownsOfFn orig_rrTownsOf = 0;
const size_t kRrWarCapOff = 0x74, kRrWarArrOff = 0x78, kRrWarTimerOff = 0xB0;   /* war manager: running list capacity / array; the roll timer (double) */
const size_t kRrKindStampOff = 0x108;    /* campaign kind: the repeat stamp (double; 0.0 unset), written by the start (decomp_9c8960:126-128) */
const size_t kRrCampT18 = 0x18, kRrCampT20 = 0x20, kRrCampHandOff = 0x40, kRrCampTargetFacOff = 0x78, kRrCampPhaseOff = 0xC0;   /* campaign */
const int kRrCampsMax = 64;
const int kRrOwnersMax = 16;
const size_t kRrFactionGdOff = 0x240;    /* faction: its GameData record (policy.cpp FactionSidPod); GameData+0x58: the stringID */
/* T-1497 fix 2: what this game knows of each raidroll.<owner>.<faction sid> record (raidrollrec.h RrKeep: the last record the world
   server accepted apart from this game's write in flight). MAIN THREAD, by record id. */
struct RrRecRow
{
    raidrollrec::RrKeep k;
    int judged;                         /* counted known / absent */
    int asked;                          /* counted once while the world server's records were not all in (review fold 1 LOW-2) */
    int ncSaid, holdSaid;               /* counted once per not-covering / not-writer spell */
    int stopSaid;                       /* review fold 2: the one error line of a stopped record said */
    unsigned holdTeamMe, holdTeamOwner; /* the team numbers when a writer refusal held this game (a change ends the hold) */
    RrRecRow() : judged(0), asked(0), ncSaid(0), holdSaid(0), stopSaid(0), holdTeamMe(0), holdTeamOwner(0) {}
};
static std::map<std::string, RrRecRow> g_rrRec;
struct RrWmFac { void* f; DWORD at; RrWmFac() : f(0), at(0) {} };   /* f 0 = no faction found at `at` */
static std::map<void*, RrWmFac> g_rrWmFaction;   /* MAIN THREAD: war manager -> its raiders' faction, checked at each use (the faction's +0x88 is still that war manager) */
const DWORD kRrWmRetryMs = 10000;                /* review fold 1 (LOW-2): a war manager with no faction found is walked again at most this often */
struct RrIdRow { void* f; std::string id, fsid; RrIdRow() : f(0) {} };
static std::map<std::pair<void*, int>, RrIdRow> g_rrIdCache;   /* MAIN THREAD: (war manager, owner slot) -> its record id, with the faction it was read from */
struct RrCoverMemo { DWORD at; int any; RrCoverMemo() : at(0), any(0) {} };
static std::map<int, RrCoverMemo> g_rrCover;     /* MAIN THREAD: owner slot -> does this game cover one of its bases (read at most once a second) */
const int kRrBasesMax = 128;
static float g_rrBx[kRrBasesMax], g_rrBz[kRrBasesMax], g_rrBr[kRrBasesMax];
static int g_rrBs[kRrBasesMax], g_rrBn = 0, g_rrBasesOnce = 0;
static DWORD g_rrBasesAt = 0;
static long long g_rrRecNotCovering = 0, g_rrRecHeld = 0, g_rrRecResent = 0;
static long long g_rrRecHoldReleased = 0, g_rrRecStopped = 0, g_rrRecStale = 0, g_rrBasesLeftOut = 0, g_rrBasesLeftOutMax = 0;   /* review fold 2 */
static long long g_rrClaimSent = 0, g_rrClaimAccepted = 0, g_rrClaimRefused = 0, g_rrClaimRolled = 0, g_rrClaimLapsed = 0;     /* review fold 2: the claim */
static long long g_rrRecInFlightTimedOut = 0;   /* review fold 3: writes unanswered for 60 s, given up and sent again */
/* review fold 2: a monotonic millisecond clock for the writer hold's 60 s (the performance counter; GetTickCount wraps) */
static long long RrNowMs() { static LARGE_INTEGER f; static int have = 0; if (have == 0) { ::QueryPerformanceFrequency(&f); have = 1; } LARGE_INTEGER c; ::QueryPerformanceCounter(&c); return f.QuadPart > 0 ? (long long)(c.QuadPart / (f.QuadPart / 1000 > 0 ? f.QuadPart / 1000 : 1)) : 0; }
static long long g_rrRecAsked = 0, g_rrRecKnown = 0, g_rrRecAbsent = 0, g_rrRecWritten = 0, g_rrRecAccepted = 0, g_rrRecRefused = 0, g_rrRecStagger = 0, g_rrRecClockBack = 0,
                 g_rrRecArrived = 0, g_rrRecOlder = 0, g_rrRecBad = 0, g_rrRecNotSent = 0, g_rrRecNoId = 0, g_rrRecNoKindSid = 0, g_rrRecLinkGaveUp = 0, g_rrRecLines = 0, g_rrRecLinesDropped = 0;
static int g_rrSeeded = 0;
static void* g_rrOverride = 0;                 /* MAIN THREAD: while set, the town lister is asked for this stand-in (the roller's finder calls) */
static int g_rrOverrideSlot = -1;
static int g_rrInUpdate = 0;                   /* MAIN THREAD: inside our call of the engine's war-manager update */
struct RrSpots { int n; float xs[raidroll::kSpotsMax]; float zs[raidroll::kSpotsMax]; int slots[raidroll::kSpotsMax]; unsigned teams[raidroll::kSpotsMax]; int deads[raidroll::kSpotsMax]; };
static RrSpots g_rrSpots;
static int g_rrHooked[2] = { 0, 0 };     /* war update, town lister */
static unsigned long long g_rrState = 0x1122ABCDull;
static long long g_rrRolls = 0, g_rrNoTargets = 0, g_rrBusy = 0, g_rrStarted = 0, g_rrNotStarted = 0, g_rrNoPick = 0, g_rrTownsKept = 0, g_rrTownsCut = 0,
                 g_rrHidden = 0, g_rrBackFail = 0, g_rrFaults = 0, g_rrOwnerOnline = 0;
static volatile LONGLONG g_rrOffMain = 0;   /* review fold 1 L2: war-manager updates seen off the main thread (passed through untouched) */
static float RrRand01()
{
    if (g_rrSeeded == 0)
    {   /* T-1497 fix 2 (F2212 sibling): the dice are seeded once per launch from this launch's counters AND this game's slot, so two
           games (and two launches) draw different staggers - the install's tick-count mix alone gives two games started together
           the same draws */
        LARGE_INTEGER c; c.QuadPart = 0; ::QueryPerformanceCounter(&c);
        const int me = coop::MySlotForWire();
        g_rrState ^= ((unsigned long long)c.QuadPart * 0xBF58476D1CE4E5B9ull) ^ ((unsigned long long)(me + 2) * 0x94D049BB133111EBull) ^ (unsigned long long)::GetCurrentProcessId();
        if (g_rrState == 0) g_rrState = 0x1122ABCDull;   /* xorshift never leaves 0 */
        if (me >= 0) g_rrSeeded = 1;   /* seeded again once the slot is known */
    }
    unsigned long long x = g_rrState;
    x ^= x << 13; x ^= x >> 7; x ^= x << 17; g_rrState = x;
    return (float)((double)(x >> 11) * (1.0 / 9007199254740992.0));
}
/* the world time (in-game hours); 0 = no clock */
static int RrNowPod(double* now)
{
    __try
    {
        const unsigned long long at = (kRaidClockRva != 0) ? AddrAbs(kRaidClockRva) : 0;
        void* clk = at != 0 ? *(void**)(uintptr_t)at : 0;
        if (!RaidPtrOk(clk)) return 0;
        *now = *(const double*)((const char*)clk + kRaidClockNowOff);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void* RrPlayerFactionPod()
{
    __try
    {
        const unsigned long long at = (kRaidPlayerIfaceRva != 0) ? AddrAbs(kRaidPlayerIfaceRva) : 0;
        void* pi = at != 0 ? *(void**)(uintptr_t)at : 0;
        if (!RaidPtrOk(pi)) return 0;
        void* f = *(void**)((char*)pi + kRaidIfaceFactionOff);
        return RaidPtrOk(f) ? f : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the war manager's running campaigns, their target factions and phases, its waiting count, kinds count, capacity and timer;
   1 read, 0 not a layout this build knows, -1 fault */
struct RrWar { int running, waiting, kinds, cap, n; double timer; void* camps[kRrCampsMax]; void* tfac[kRrCampsMax]; int phase[kRrCampsMax]; };
static int RrWarReadPod(void* wm, RrWar* w)
{
    __try
    {
        const char* c = (const char*)wm;
        w->running = *(const int*)(c + kRaidWarRunningOff); w->waiting = *(const int*)(c + kRaidWarWaitingOff);
        w->kinds = *(const int*)(c + kRaidWarKindsOff); w->cap = *(const int*)(c + kRrWarCapOff);
        w->timer = *(const double*)(c + kRrWarTimerOff);
        if (w->running < 0 || w->running > 256 || w->waiting < 0 || w->waiting > 256 || w->kinds < 0 || w->kinds > raidnow::kKindsMax || w->cap < w->running) return 0;
        void* const* a = *(void* const* const*)(c + kRrWarArrOff);
        w->n = 0;
        if (w->running > 0 && !RaidPtrOk(a)) return 0;
        for (int i = 0; i < w->running && w->n < kRrCampsMax; ++i)
        {
            void* camp = a[i];
            w->camps[w->n] = camp; w->tfac[w->n] = 0; w->phase[w->n] = -1;
            if (RaidPtrOk(camp)) { w->tfac[w->n] = *(void**)((char*)camp + kRrCampTargetFacOff); w->phase[w->n] = *(const int*)((const char*)camp + kRrCampPhaseOff); }
            ++w->n;
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static int RrListOutPod(void* wm, void* camp)
{
    __try
    {
        char* w = (char*)wm;
        unsigned int* count = (unsigned int*)(w + kRaidWarRunningOff);
        void** a = *(void***)(w + kRrWarArrOff);
        for (unsigned int i = 0; i < *count && i < 4096; ++i)
            if (a[i] == camp) { for (unsigned int k = i + 1; k < *count; ++k) a[k - 1] = a[k]; *count = *count - 1; return 1; }
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static int RrListBackPod(void* wm, void* camp)
{
    __try
    {
        char* w = (char*)wm;
        unsigned int* count = (unsigned int*)(w + kRaidWarRunningOff);
        if (*count >= *(unsigned int*)(w + kRrWarCapOff)) return 0;
        (*(void***)(w + kRrWarArrOff))[*count] = camp; *count = *count + 1;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* a campaign's slot of the player whose base it targets (-1 none) and whether it is a roller campaign here */
static int RrCampSlot(void* tfac) { return RaidPtrOk(tfac) ? coop::PolicyFactionSlot(tfac) : -1; }
static int RcBusyFor(const std::string& fsid, int ownerSlot);   /* T-1555: below (the RAIDREC block) */
static std::string RcFactionSid(void* faction);   /* T-1555: below */
static int RrCampIsRoller(void* camp, void* tfac, int* slotOut)
{
    const int s = RrCampSlot(tfac);
    if (slotOut != 0) *slotOut = s;
    return raidroll::IsRollerCampaign(s, coop::MySlotForWire(), coop::StoreRaidCampBorrowed(camp));
}
static void RrSpotsRead()
{
    int owns[raidroll::kSpotsMax]; int left = 0;
    g_rrSpots.n = coop::PlayerCharSpots(g_rrSpots.xs, g_rrSpots.zs, g_rrSpots.slots, owns, g_rrSpots.deads, raidroll::kSpotsMax, coop::MySlotForWire(), &left);
    if (g_rrSpots.n < 0) g_rrSpots.n = 0;
    for (int i = 0; i < g_rrSpots.n; ++i) g_rrSpots.teams[i] = coop::TeamNoOfSlotAnyThread(g_rrSpots.slots[i]);
}
static int RrTeamNear(const float* pos, int ownerSlot)
{
    return raidroll::TeamPresent(pos[0], pos[2], g_rrSpots.xs, g_rrSpots.zs, g_rrSpots.slots, g_rrSpots.teams, g_rrSpots.deads, g_rrSpots.n,
                                 ownerSlot, coop::TeamNoOfSlotAnyThread(ownerSlot), raidroll::kPresenceRadius);
}
/* the cover decision for one town of the owner's (raidroll::Covers); pos / holder / near out */
static int RrCoverTown(void* town, int ownerSlot, float* pos, int* holder, int* nearN)
{
    *holder = -1; *nearN = 0;
    if (!RaidPtrOk(town) || TownPosPod(town, pos) != 1) return -1;
    const int me = coop::MySlotForWire();
    *holder = coop::AreaHolderSlotTS(coop::SectorOf(pos[0], pos[2]));
    *nearN = RrTeamNear(pos, ownerSlot);
    return raidroll::Covers(ownerSlot, me, coop::TeamSameAnyThread(me, ownerSlot) ? 1 : 0, coop::StoreRosterSlotInWorld(ownerSlot), *holder, *nearN);
}
static int RrListReadPod(void* list, void** items, int cap, int* n)
{
    __try
    {
        const int c = *(const int*)((const char*)list + 0x08);
        void* const* d = *(void* const* const*)((const char*)list + 0x10);
        if (c < 0 || c > cap || (c > 0 && !RaidPtrOk(d))) return 0;
        for (int i = 0; i < c; ++i) items[i] = d[i];
        *n = c;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static int RrListWritePod(void* list, void* const* items, int n)
{
    __try
    {
        void** d = *(void***)((char*)list + 0x10);
        for (int i = 0; i < n; ++i) d[i] = items[i];
        *(int*)((char*)list + 0x08) = n;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* the town list the finder asked for, cut to the covered towns of the owner (an unreadable list is emptied: nothing uncovered is
   ever offered) */
static void RrCutTowns(void* list)
{
    void* items[256]; void* keep[256]; int n = 0, k = 0;
    if (RrListReadPod(list, items, 256, &n) != 1) { ++g_rrFaults; RrListWritePod(list, keep, 0); return; }
    for (int i = 0; i < n; ++i)
    {
        float pos[4] = { 0, 0, 0, 0 }; int holder = -1, nearN = 0;
        if (RrCoverTown(items[i], g_rrOverrideSlot, pos, &holder, &nearN) == raidroll::kCoverYes) { keep[k++] = items[i]; ++g_rrTownsKept; }
        else ++g_rrTownsCut;
    }
    if (k != n && RrListWritePod(list, keep, k) != 1) ++g_rrFaults;
}
static void* detour_rrTownsOf(void* dir, void* out, void* faction)
{
    if (g_rrOverride == 0 || ::GetCurrentThreadId() != g_mainThread) return orig_rrTownsOf(dir, out, faction);
    void* const r = orig_rrTownsOf(dir, out, g_rrOverride);
    RrCutTowns(out);
    return r;
}
/* ONE ROLL of a war manager for one offline owner (the engine's own calls; see the block comment) */
struct RrRoll
{
    void* wm; void* standIn; void* asked; int force; const raidnow::KindSel* sel;
    int slot, uncovered, lowLevel, followKeep, followZeroed;   /* review fold 1: H1 / M1 / M3 */
    int kinds, enabled, withTarget, matched, pick, stage, running, runningAfter;
    void* kind; void* target; void* extra; void* camp; float chance, total, r01; float pos[4];
    double given, seen; void* stampKind; double stampKeep; int stampWritten;
    char kindName[96];
    char kindNames[raidnow::kKindsMax][raidnow::kKindNameMax];
    int kHas[raidnow::kKindsMax]; float kChance[raidnow::kKindsMax]; float kDraw[raidnow::kKindsMax]; signed char kEnabled[raidnow::kKindsMax];
    double kStamp[raidnow::kKindsMax]; void* kPtr[raidnow::kKindsMax];
    char kSid[raidnow::kKindsMax][raidrollrec::kRrSidMax + 1];   /* T-1497 fix 2: each kind's string id (its stamp's key on the record; "" unread) */
};
static int RrKindsPod(void* wm, void** out, int* n)
{
    __try
    {
        const int k = *(const int*)((const char*)wm + kRaidWarKindsOff);
        void* const* arr = *(void* const* const*)((const char*)wm + kRaidWarKindArrOff);
        if (k < 0 || k > raidnow::kKindsMax || (k > 0 && !RaidPtrOk(arr))) return 0;
        for (int i = 0; i < k; ++i) out[i] = arr[i];
        *n = k;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static void* RrTownFactionPod(void* town)
{
    __try { if (!RaidPtrOk(town)) return 0; void* const* vt = *(void* const* const*)town; return ((RrFactionOfFn)vt[0x58 / sizeof(void*)])(town); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* review fold 1 (H1): the target the finder returned is the owner's town AND covered (holder, presence, owner offline) - whatever
   road the finder took (its first half never asks the lister, where the cut sits) */
static int RrTargetOk(void* t, void* standIn, int slot)
{
    float pos[4] = { 0, 0, 0, 0 }; int holder = -1, nearN = 0;
    const int own = (RrTownFactionPod(t) == standIn) ? 1 : 0;
    return raidroll::TargetOk(own, own != 0 ? RrCoverTown(t, slot, pos, &holder, &nearN) : -1);
}
/* review fold 1 (M1): the score's town-level test, skipped by the engine for a faction without a PlayerInterface: 1 below the
   kind's minimum, 0 not, -1 unread */
const size_t kRrKindTownLevelOff = 0x14, kRrTownLevelOff = 0x388, kRrKindFollowOff = 0x128;   /* kind: minimum town level; town: its level; kind: the 'faction override' follow-up count (decomp_9c8960:130) */
static int RrBelowTownLevelPod(void* town, void* kind)
{
    __try
    {
        void* const* vt = *(void* const* const*)town;
        const int type = ((int (*)(void*))vt[0x20 / sizeof(void*)])(town);
        return raidroll::BelowTownLevel(type, *(const int*)((const char*)town + kRrTownLevelOff), *(const int*)((const char*)kind + kRrKindTownLevelOff));
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* 1 started, 2 the start was called and nothing runs more, 0 no kind joined / no covered target, -2 a fault (r->stage), -3 layout */
static int RrRollPod(RrRoll* r)
{
    const WarCampaignStartFn start = (WarCampaignStartFn)(uintptr_t)AddrAbs(kWarCampaignStartRva);
    r->stage = 1;
    __try
    {
        void* const* arr = *(void* const* const*)((const char*)r->wm + kRaidWarKindArrOff);
        if (r->kinds > 0 && !RaidPtrOk(arr)) return -3;
        r->stage = 2;
        for (int i = 0; i < r->kinds; ++i)
        {
            r->kHas[i] = 0; r->kChance[i] = 0.0f;
            void* k = arr[i];
            if (RaidPtrOk(k))
            {
                const char* kgd = *(const char* const*)((const char*)k + kRaidKindDataOff);
                if (!RaidPtrOk(kgd) || RcNamePod(kgd, r->kindNames[i], raidnow::kKindNameMax) == 0) r->kindNames[i][0] = 0;
            }
            if (raidnow::KindMatches(r->sel, i, r->kindNames[i]) != 0) ++r->matched;
            if (!RaidPtrOk(k) || *((const char*)k + kRaidKindEnabledOff) == 0) continue;
            r->kEnabled[i] = 1; ++r->enabled;
            void* const* kvt = *(void* const* const*)k;
            unsigned long long kslot[2] = { 0, 0 };
            void* t = ((RaidFindTargetFn)kvt[0])(k, r->asked, kslot);
            if (t == 0) continue;
            if (RrTargetOk(t, r->standIn, r->slot) == 0) { ++r->uncovered; continue; }   /* H1 */
            r->kHas[i] = 1; ++r->withTarget;
            double* st = (double*)((char*)k + kRrKindStampOff);
            r->stampKind = k; r->stampKeep = *st; r->stampWritten = 1;
            *st = r->kStamp[i];
            r->kChance[i] = ((RaidChanceFn)kvt[1])(k, r->standIn, t);
            *st = r->stampKeep; r->stampWritten = 0;
            if (RrBelowTownLevelPod(t, k) != 0) { r->kChance[i] = 0.0f; ++r->lowLevel; }   /* M1: the town-level test (unread = no raid) */
        }
        if (r->force != 0)
            r->pick = (r->sel != 0 && r->sel->given != 0) ? raidnow::PickKindSel(r->kHas, r->kChance, r->kindNames, r->kinds, r->sel) : raidnow::PickKind(r->kHas, r->kChance, r->kinds);
        else
            r->pick = raidroll::PickWeighted(r->kHas, r->kChance, r->kDraw, r->kinds, r->r01, &r->total);
        if (r->pick < 0) return 0;
        r->kind = arr[r->pick];
        r->chance = r->kChance[r->pick];
        const char* gd = *(const char* const*)((const char*)r->kind + kRaidKindDataOff);
        if (!RaidPtrOk(gd) || RcNamePod(gd, r->kindName, (int)sizeof(r->kindName)) == 0) r->kindName[0] = 0;
        r->stage = 3;
        void* const* vt = *(void* const* const*)r->kind;
        unsigned long long slot[2] = { 0, 0 };
        r->target = ((RaidFindTargetFn)vt[0])(r->kind, r->asked, slot);
        if (r->target == 0 || RrTargetOk(r->target, r->standIn, r->slot) == 0) { r->target = 0; ++r->uncovered; return 0; }   /* H1 */
        r->extra = (void*)(uintptr_t)slot[0];
        ((GetPositionFn)(*(void* const* const*)r->target)[0x40 / sizeof(void*)])(r->target, r->pos);
        r->stage = 4;
        r->running = *(const int*)((const char*)r->wm + kRaidWarRunningOff);
        double* st = (double*)((char*)r->kind + kRrKindStampOff);
        r->stampKind = r->kind; r->stampKeep = *st; r->stampWritten = 1;
        r->given = r->kStamp[r->pick];
        *st = r->given;
        int* const fo = (int*)((char*)r->kind + kRrKindFollowOff);
        r->followKeep = *fo; r->followZeroed = 1; *fo = 0;   /* M3: no 'faction override' follow-ups handed to other war managers (decomp_9c8960:130-166) */
        r->camp = start(r->wm, r->target, r->kind, r->extra);
        *fo = r->followKeep; r->followZeroed = 0;
        r->seen = *st;
        *st = r->stampKeep; r->stampWritten = 0;
        r->runningAfter = *(const int*)((const char*)r->wm + kRaidWarRunningOff);
        return r->runningAfter > r->running ? 1 : 2;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        if (r->stampWritten != 0) { __try { *(double*)((char*)r->stampKind + kRrKindStampOff) = r->stampKeep; } __except (EXCEPTION_EXECUTE_HANDLER) {} }
        if (r->followZeroed != 0) { __try { *(int*)((char*)r->kind + kRrKindFollowOff) = r->followKeep; } __except (EXCEPTION_EXECUTE_HANDLER) {} }
        return -2;
    }
}
/* T-1497 fix 2: an engine object's GameData string id (the object's GameData pointer at gdOff, its stringID at +0x58) - a campaign
   kind (+0x138, kRaidKindDataOff) or a faction (+0x240). 1 read, 0 not */
static int RrGdSidPod(const void* obj, size_t gdOff, char* out, int cap)
{
    out[0] = 0;
    const void* gd = 0;
    __try { gd = *(const void* const*)((const char*)obj + gdOff); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (!RaidPtrOk(gd)) return 0;
    return WanderGdStrPod(gd, 0x58, out, cap);
}
static std::string RrHex(unsigned long long v) { char b[32]; _snprintf(b, 31, "%llX", v); b[31] = 0; return b; }
static std::string RrP(const void* p) { char b[32]; _snprintf(b, 31, "%p", p); b[31] = 0; return b; }
/* a faction's name: only for a faction the directory lists (the raiders' faction, found there) - no read of an unknown pointer */
static std::string RrFactionName(void* f)
{
    if (!RaidPtrOk(f)) return std::string("?");
    return ((::Faction*)f)->getName();
}
static void* RrWarOfPod(void* faction)
{
    __try { void* wm = *(void**)((char*)faction + kRaidWarManagerOff); return RaidPtrOk(wm) ? wm : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* one roll of war manager wm for owner `slot` (its stand-in standIn); force (the TEST-ONLY lever): no dice, the highest chance of the
   kinds the choice names. Returns the RrRollPod code; *line the [RAIDROLL] line (empty = nothing to print). rec (T-1497 fix 2): the
   (faction, owner) record being written - each kind's stamp is read from it by the kind's string id and a start's stamp written into
   it (0 = no record: every stamp reads 0.0 and nothing is kept). *stampMoved (may be 0) = 1 when a stamp on rec changed. MAIN THREAD. */
static int RrRollOne(void* wm, void* raiders, void* standIn, int slot, int force, const raidnow::KindSel* sel, std::string* line,
                     raidrollrec::RaidRollRec* rec = 0, int* stampMoved = 0)
{
    if (stampMoved != 0) *stampMoved = 0;
    line->clear();
    RrRoll* r = new RrRoll;
    std::memset(r, 0, sizeof(*r));
    r->wm = wm; r->standIn = standIn; r->force = force; r->sel = sel; r->pick = -1; r->slot = slot;
    void* kinds[raidnow::kKindsMax]; int nk = 0;
    if (RrKindsPod(wm, kinds, &nk) != 1) { delete r; ++g_rrFaults; *line = "[RAIDROLL] roll not made: the war manager's kinds unreadable"; return -3; }
    r->kinds = nk;
    for (int i = 0; i < nk; ++i)
    {
        r->kPtr[i] = kinds[i];
        if (!RaidPtrOk(kinds[i]) || RrGdSidPod(kinds[i], kRaidKindDataOff, r->kSid[i], (int)sizeof(r->kSid[i])) != 1 || !raidrollrec::RrSidOk(r->kSid[i])) { r->kSid[i][0] = 0; if (RaidPtrOk(kinds[i])) ++g_rrRecNoKindSid; }
        r->kStamp[i] = (rec != 0 && r->kSid[i][0] != 0) ? raidrollrec::RrStampOf(*rec, r->kSid[i]) : 0.0;   /* 0.0 = unset, as the engine's own (0x791080: due) */
        r->kDraw[i] = RrRand01();
    }
    r->r01 = RrRand01();
    /* the finder's first half reads the GIVEN faction's war manager: the stand-in when it has one, else this game's player faction
       (whose towns the target test below refuses) */
    r->asked = RrWarOfPod(standIn) != 0 ? standIn : RrPlayerFactionPod();
    RrSpotsRead();
    g_rrOverride = standIn; g_rrOverrideSlot = slot;
    const long long keptBefore = g_rrTownsKept, cutBefore = g_rrTownsCut;
    const int rc = RaidPtrOk(r->asked) ? RrRollPod(r) : -2;
    g_rrOverride = 0; g_rrOverrideSlot = -1;
    if (r->pick >= 0 && rc >= 1 && rec != 0 && r->kSid[r->pick][0] != 0)
    {
        const double was = raidrollrec::RrStampOf(*rec, r->kSid[r->pick]);
        const double st = raidroll::StampAfterStart(was, r->given, r->seen);
        if (st != was && raidrollrec::RrHoursOk(st))
        {
            if (raidrollrec::RrStampSet(rec, r->kSid[r->pick], st)) { if (stampMoved != 0) *stampMoved = 1; }
            else ++g_rrRecNoKindSid;   /* the record's kind list is full: this kind's repeat stamp is not kept */
        }
    }
    double now = -1.0; RrNowPod(&now);
    const std::string who = coop::TeamPlayerName(slot);
    char b[900];
    const std::string head = "[RAIDROLL] " + std::string(force != 0 ? "lever roll (TEST-ONLY, timer and dice skipped)" : "roll") + ": raiders '" + RrFactionName(raiders)
                             + "' for offline owner slot " + N((long long)slot) + (who.empty() ? std::string() : " '" + who + "'") + " (stand-in " + RrP(standIn) + ")";
    const long long kept = g_rrTownsKept - keptBefore, cut = g_rrTownsCut - cutBefore;
    if (rc == -2 || rc == -3) { ++g_rrFaults; _snprintf(b, 899, " - FAULT at stage %d (1 reading, 2 asking the kinds, 3 the second ask, 4 the start) - nothing started", r->stage); b[899] = 0; *line = head + b; }
    else if (rc == 0 && r->withTarget == 0)
    {
        ++g_rrNoTargets;
        _snprintf(b, 899, " - no kind found a covered base (%d kinds, %d enabled; towns kept %lld cut %lld; targets refused %d) worldTime %.3f", r->kinds, r->enabled, kept, cut, r->uncovered, now);
        b[899] = 0; if (force != 0 || kept > 0) *line = head + b;
    }
    else if (rc == 0)
    {
        ++g_rrNoPick;
        _snprintf(b, 899, " - %d kinds with a covered base, none won its draw (total %.4f; below town level %d; targets refused %d) worldTime %.3f - nothing started", r->withTarget, (double)r->total, r->lowLevel, r->uncovered, now);
        b[899] = 0; *line = head + b;
    }
    else
    {
        if (rc == 1) ++g_rrStarted; else ++g_rrNotStarted;
        _snprintf(b, 899, " - kind #%d '%s' chance %.4f (%d with a covered base) target=%p at (%.0f, %.0f) %s campaign=%p running %d -> %d; repeat stamp %.3f (kind's own kept) worldTime %.3f",
                  r->pick, r->kindName, (double)r->chance, r->withTarget, r->target, (double)r->pos[0], (double)r->pos[2],
                  rc == 1 ? "STARTED through the engine's start" : "start called, NOT started (the engine's weakness / no squads)", r->camp, r->running, r->runningAfter, r->seen, now);
        b[899] = 0; *line = head + b;
    }
    if (force != 0)
    {
        std::string ks;
        for (int i = 0; i < r->kinds && i < raidnow::kKindsMax; ++i)
        {
            char k[200];
            if (r->kHas[i] != 0) _snprintf(k, 199, " #%d '%s' enabled=%d target=1 chance=%.4f;", i, r->kindNames[i], (int)r->kEnabled[i], (double)r->kChance[i]);
            else _snprintf(k, 199, " #%d '%s' enabled=%d target=0;", i, r->kindNames[i], (int)r->kEnabled[i]);
            k[199] = 0; ks += k;
        }
        *line += " - kinds:" + ks;
    }
    delete r;
    return rc;
}
static void* RrRaidersOfWm(void* wm);   /* below (L3: walked only when a roll is made) */
static void RrRecLine(const std::string& id, const std::string& s) { int sw_qd = kLogGateDrop;   /* T-1546 d; T3408: gated by kind AND record id (raidrollrec::RrLineGateKey), so each record's laid / written line passes its own gate */
if ((sw_qd = QuietLogDecide(&s_rlRrRecLines, "[TOWN] rr record line", raidrollrec::RrLineGateKey(LogKindKey(s), id), LogKeyText(id))) == kLogGateDrop) { ++g_rrRecLinesDropped; return; } ++g_rrRecLines; RateLogOut(sw_qd, s); }
static std::string RrH(double h) { char b[32]; _snprintf(b, 31, "%.3f", h); b[31] = 0; return std::string(b); }
static void* RrFactionWmPod(void* faction) { __try { return *(void**)((char*)faction + kRaidWarManagerOff); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
/* T-1497 fix 2: the raiders' faction of war manager wm - found once (the faction-directory walk) and re-checked at each use (its +0x88
   still names wm); review fold 1 (LOW-2): a war manager with no faction found is walked again only every kRrWmRetryMs */
static void* RrFactionOfWm(void* wm)
{
    const DWORD nowMs = ::GetTickCount();
    std::map<void*, RrWmFac>::iterator c = g_rrWmFaction.find(wm);
    if (c != g_rrWmFaction.end())
    {
        if (c->second.f != 0 && RaidPtrOk(c->second.f) && RrFactionWmPod(c->second.f) == wm) return c->second.f;
        if (c->second.f == 0 && nowMs - c->second.at < kRrWmRetryMs) return 0;
    }
    RrWmFac e; e.f = RrRaidersOfWm(wm); e.at = nowMs;
    g_rrWmFaction[wm] = e;   /* found, or not found (walked again only after kRrWmRetryMs) */
    return e.f;
}
/* T-1497 fix 2: the record id of (war manager wm's raiders, owner slot) - review fold 1 (LOW-2): kept per (war manager, slot) with the
   faction it was read from; the faction's string id is read again only when the faction found for wm changes. raiders: the faction
   when the caller knows it (the lever), else found from wm. 0 = not known */
static const RrIdRow* RrRecIdFor(void* wm, void* raiders, int slot)
{
    void* const f = raiders != 0 ? raiders : RrFactionOfWm(wm);
    if (f == 0) return 0;
    RrIdRow& c = g_rrIdCache[std::make_pair(wm, slot)];
    if (c.f == f && !c.id.empty()) return &c;
    char b[raidrollrec::kRrSidMax + 1];
    if (RrGdSidPod(f, kRrFactionGdOff, b, (int)sizeof(b)) != 1) { c.f = 0; c.id.clear(); return 0; }
    c.fsid = b;
    c.id = raidrollrec::MakeRaidRollId(slot, c.fsid);
    c.f = c.id.empty() ? 0 : f;
    return c.id.empty() ? 0 : &c;
}
/* T-1497 fix 2: this game's write of record id (raidrollrec.h RrNextRecord: the working record with `next`, the stamps of *withStamps
   when not 0) - sent as a RECORD at position 0,0,0 (no area: the world server forwards it to every game). 1 sent. Review fold 1
   (LOW-1): a write that is not sent (no slot, does not encode, no link) is KEPT as this game's working record and marked unsent
   (raidrollrec.h RrOnLocal) - the moved timer holds here (no roll twice for one due), no arrival moves it earlier, and it is written
   again at the next step. quiet: no line (a re-send). */
static int RrRecSend(const std::string& id, RrRecRow& R, int owner, const std::string& fsid, double next, const raidrollrec::RaidRollRec* withStamps, const std::string& what, int quiet = 0, int isClaim = 0)
{
    const int me = StoreMySlot();
    raidrollrec::RaidRollRec n = raidrollrec::RrNextRecord(R.k.have, R.k.r, R.k.floorGen, me >= 0 ? me : 0, owner, fsid, next);
    if (withStamps != 0) n.kinds = withStamps->kinds;
    std::vector<char> b;
    long long stamp = 0;
    const char* why = 0;
    if (me < 0) why = "no slot";
    else if (!raidrollrec::EncodeRaidRollRec(&b, n)) { why = "the record does not encode"; ++g_rrRecBad; }
    else if (!StoreSendRaidRollRecord(id, b, &stamp)) why = "no world-server link";
    if (why != 0)
    {
        ++g_rrRecNotSent;
        raidrollrec::RrOnLocal(&R.k, n);
        if (quiet == 0) RrRecLine(id, "[RAIDROLL] record " + id + ": " + what + " - NOT sent (" + why + "); kept here as the floor (next=" + RrH(n.next) + "), written again at the next step");
        return 0;
    }
    ++g_rrRecWritten;
    raidrollrec::RrOnWrite(&R.k, n, stamp, isClaim, RrNowMs());   /* review fold 2: a claim's roll waits for this write's acceptance; fold 3: sent at */
    if (isClaim != 0) ++g_rrClaimSent;
    RrRecLine(id, "[RAIDROLL] record " + id + ": " + what + " - written gen=" + N((long long)n.generation) + " next=" + RrH(n.next) + " kinds=" + N((long long)n.kinds.size()));
    return 1;
}
/* ==== T-1555 (F2386 design A with C's claim, manager 2026-12-02): RAID CAMPAIGN RECORDS - THE RAIDREC BLOCK ====
   Every raid campaign this game's war managers run is one world-server record (src/common/raidcamprec.h), written by this game at each
   change - events, never a timer: the start (0x9C8960, hooked: THE CLAIM), a phase change (the campaign update 0x9C6220), a squad
   joining (0x9C3850) or taken out (0x9C3A90), and its removal (0x9D1790: phase over, the claim released).
   THE HOOKED ADDRESSES' CALLERS (Ghidra, 1.0.65, read-only): 0x9C6220 is CampaignInstance's vtable slot +0x50 and nothing else calls it
   (xrefs_9c6220: the slot's thunk only; vtable_CampaignInstance.txt); 0x9D1790 is called only by the start (a start that could not fill
   its squads, decomp_9c8960:194) and by the update (an over campaign, decomp_9c6220:250); join / take-out are the campaign's vt+0x70 /
   +0x80, also called by the borrower's campaign road (store.cpp BorrowCampStart). So every hook fires only for campaign objects; a
   campaign this game did not start or adopt (a borrowed one - StoreRaidCampBorrowed - or one not yet checked) has no row in g_rcCamp
   and nothing is written for it.
   THE START: skipped (the engine's start returns 0, as for a start with no raiders' town) only while a live or waiting record of another
   campaign holds (raiding faction, target town) - a queued entry's start only for its own kind, or while it waits its turn (RcWaitsFor) - the busy test of every road that starts a raid (the engine's own war-manager roll, the
   stand-in roller, the lever). Review fold A: before the world server's records are all in the start GOES with no record (the engine
   moved its 6 h timer already, decomp_9ca440:180-185 - a skip would lose the raid) and the records-in check below claims it. A
   campaign's first write is its claim; a claim the world server refuses removes the campaign through the engine's own removal.
   THE RECORDS-IN CHECK (once per war manager per world, once the records are in, before the engine's update): each campaign there -
   from the save, or started before the records were in - is matched to this game's record of its (faction, number) with the latest
   start hour AT OR BEFORE the loaded clock (review fold C: a crash takes the clock and the counter back together, so a record started
   after the clock is a dead pre-crash one - never matched); over or written by another game = removed through the engine's own
   removal; none = claimed as at a start; this game's live records of that faction not matched are REBUILT from the record (T-1578
   design d, RcRebuild: made once one of their squads is in this game, 120 s of running at most) and closed only when that cannot be
   made (raidcamprec.h RcReloadDecide / RcDeferDecide); a rebuilt record is matched by its number at later loads whatever the clock.
   NO HAND-OVER (review fold B, owner 1858 - single player keeps the raid in the save): a record stays live while its starter's game is
   away, so the busy tests and the claim keep a second raid of that faction off the town; the starter's load resumes it. Only the
   starter closes a record: the engine's end (removal) or its own load when the campaign is not in the save and cannot be rebuilt - EXCEPT THE STAND-IN CLOSE (T-1555
   re-check fold): a stand-in record (the stand-in roller on the starter's game raided this game's player's base while it was away)
   is closed by this game, the target base's owner, while the starter's game is not connected (RcStep; the world server judges the
   same rule, raidcamprec.h RcOwnerMayClose) - in single player the owner's own war manager owns raids on its bases. A starter that is
   connected keeps its raid (lent here on arrival as before). MAIN THREAD throughout. */
static unsigned long long kRcUpdateRva = 0; static coop::AddrReg kRcUpdateRva_reg("WarCampaignUpdate", &kRcUpdateRva);   /* Steam_1.0.65 0x9C6220 / 1.0.68 0x9C70F0: void update(campaign*) - CampaignInstance vt+0x50 */
static unsigned long long kRcRemoveRva = 0; static coop::AddrReg kRcRemoveRva_reg("WarCampaignRemove", &kRcRemoveRva);   /* Steam_1.0.65 0x9D1790 / 1.0.68 0x9D2660: void remove(warManager*, campaign*) - out of the list and deleted */
static unsigned long long kRcJoinRva = 0; static coop::AddrReg kRcJoinRva_reg("RaidCampaignJoin", &kRcJoinRva);   /* the same row store.cpp registers (0x9C3850 / 0x9C4720) */
static unsigned long long kRcDropRva = 0; static coop::AddrReg kRcDropRva_reg("RaidCampaignDrop", &kRcDropRva);   /* the same row store.cpp registers (0x9C3A90 / 0x9C4960) */
typedef void* (*RcStartFn)(void* wm, void* target, void* kind, void* origin);
typedef void (*RcUpdateFn)(void* camp);
typedef void (*RcRemoveFn)(void* wm, void* camp);
typedef void (*RcJoinFn)(void* camp, void* platoon, char lead);
typedef void (*RcDropFn)(void* camp, void* platoon);
static RcStartFn orig_rcStart = 0;
static RcUpdateFn orig_rcUpdate = 0;
static RcRemoveFn orig_rcRemove = 0;
static RcJoinFn orig_rcJoin = 0;
static RcDropFn orig_rcDrop = 0;
static int g_rcOn = 0;   /* all five hooks in */
struct RcRow { raidcamprec::RcKeep k; int closeTried; DWORD closeAt; RcRow() : closeTried(0), closeAt(0) {} };   /* closeTried / closeAt: this game's last stand-in close sent (re-check fold) */
static std::map<std::string, RcRow> g_rcRec;            /* every raid campaign record known here, by id */
struct RcCamp { std::string id; void* wm; int keyed; std::string key; int rebuilt; RcCamp() : wm(0), keyed(0), rebuilt(0) {} };   /* rebuilt (T-1578 design d): made by this game's load from its record (RcRebuild) - every write carries the rebuilt mark */   /* keyed / key: the target key the start hook's busy test used - the claim writes it */
static std::map<void*, RcCamp> g_rcCamp;                /* the campaigns this game runs and writes: campaign -> its record */
static std::map<void*, int> g_rcLoadDone;               /* war managers whose load check ran in this world */
static DWORD g_rcStepAt = 0;
static long long g_rcStartsLater = 0;   /* review fold A */
static long long g_rcOwnerCloses = 0;   /* T-1555 re-check fold: stand-in closes this game sent as the target base's owner */
static long long g_rcClaims = 0, g_rcStartsSkipped = 0, g_rcWrites = 0, g_rcNotSent = 0, g_rcRefusedN = 0, g_rcRemoved = 0, g_rcHeld = 0, g_rcAdopted = 0,
                 g_rcClosedLost = 0, g_rcArrived = 0, g_rcBad = 0, g_rcUnread = 0;
static const size_t kRcCampSerialOff = 0x08, kRcCampKindOff = 0x10;   /* campaign: its number (the war manager's 'fwc id' counter, decomp_9c8960:56-57); its kind */
static const size_t kRcWarCounterOff = 0x08;                          /* war manager: the campaign counter ('fwc id', decomp_9c59c0:36-38) */
static void RcLog(swlogbudget::Gate& g, const char* family, const std::string& what, const std::string& id, const raidcamprec::RaidCampRec* r, const std::string& more)
{
    SW_RATELOG(g, family, LogKeyOf(id), 0, "[RAIDREC] " + what + " " + id + " phase=" + (r != 0 ? N((long long)r->phase) : std::string("?")) + " gen=" + (r != 0 ? N((long long)r->generation) : std::string("?"))
               + " writer=" + (r != 0 ? N((long long)r->writerSlot) : std::string("?")) + (more.empty() ? std::string() : " " + more));
}
static std::string RcFactionSid(void* faction)
{
    char b[128];
    return (RaidPtrOk(faction) && RrGdSidPod(faction, kRrFactionGdOff, b, 128) == 1 && b[0] != 0) ? std::string(b) : std::string();
}
static const raidcamprec::RaidCampRec* RcViewOf(const std::string& id)
{
    std::map<std::string, RcRow>::const_iterator it = g_rcRec.find(id);
    return it != g_rcRec.end() ? raidcamprec::RcView(it->second.k) : 0;
}
/* T-1724: a target key with its outpost resolved (onebase.h): a raid on an outpost that stands in for another one is a raid on that base */
static std::string RcKeyNow(const std::string& key)
{
    const unsigned int id = raidcamprec::RcOutpostOfKey(key);
    return id != 0 ? raidcamprec::RcOutpostKey(coop::TlResolve(id)) : key;
}
/* 1 = a raid under way or waiting (any raiders, any game's record) is aimed at outpost id itself */
static int RcOutpostTargeted(unsigned int id)
{
    for (std::map<std::string, RcRow>::const_iterator it = g_rcRec.begin(); it != g_rcRec.end(); ++it)
    {
        const raidcamprec::RaidCampRec* v = raidcamprec::RcView(it->second.k);
        if (v != 0 && raidcamprec::RcBusy(*v) != 0 && id != 0 && raidcamprec::RcOutpostOfKey(v->targetKey) == id) return 1;
    }
    return 0;
}
/* THE BUSY TESTS (step 4): a live or WAITING record (T-1555 queued campaigns: RcBusy) of these raiders holds this target town - record name tsid, key tkey, owner slot towner
   (raidcamprec.h RcSameTarget, the world server's claim asks the same) - not `except` / this owner's base */
static int RcStarterPresent(int slot);                /* below */
/* now in game hours; NaN without a clock (raidcamprec.h RcPromoteWaits then does not wait) */
static double RcNowOrNan() { double now = 0.0; return RrNowPod(&now) == 1 ? now : std::numeric_limits<double>::quiet_NaN(); }
/* promo (T-1555 queued campaigns review fold M1): this game's waiting record when the start is the promotion of its queued entry - the
   records this game writes then do not refuse it, and another game's of another kind only while the entry waits for it (raidcamprec.h
   RcHoldsStart); 0 for any other start */
static int RcHeldLive(const std::string& fsid, const std::string& tsid, const std::string& tkey, int towner, const std::string& except, const raidcamprec::RaidCampRec* promo)
{
    return raidcamprec::RcStartHeld(g_rcRec, fsid, tsid, tkey, towner, except, promo, coop::MySlotForWire(), RcNowOrNan(), &RcKeyNow, &RcStarterPresent);
}
/* the record a queued entry due now waits for (raidcamprec.h RcPromoteWaits), empty = none: its start is held, not refused - the engine
   deletes an entry after 100 refused starts (decomp_9ca440:155-157), and with it what a player paid for */
static std::string RcWaitsFor(const raidcamprec::RaidCampRec& w, double entryDue, double now)
{
    return raidcamprec::RcWaitsForOf(g_rcRec, w, entryDue, coop::MySlotForWire(), now, &RcKeyNow, &RcStarterPresent);
}
/* a target town's key (raidcamprec.h THE TARGET'S KEY) from its record name tsid, its owner slot and what BdTownReadPod read (position,
   handle words): a player's town by its outpost id (empty while this game knows none for it), any other town by its placed-town key.
   MAIN THREAD (the outpost tables) */
static std::string RcTargetKey(const std::string& tsid, int owner, const float* pos, const int* hand)
{
    if (owner >= 0) return raidcamprec::RcOutpostKey(TlIdOfTownWords(hand));
    const std::string k = cooptv::TvKey(tsid, pos[0], pos[2]);
    return raidcamprec::RcKeyOk(k) ? k : std::string();
}
static int RcBusyFor(const std::string& fsid, int ownerSlot)
{
    if (fsid.empty() || ownerSlot < 0) return 0;
    for (std::map<std::string, RcRow>::const_iterator it = g_rcRec.begin(); it != g_rcRec.end(); ++it)
    {
        const raidcamprec::RaidCampRec* v = raidcamprec::RcView(it->second.k);
        if (v != 0 && raidcamprec::RcBusy(*v) != 0 && v->faction == fsid && v->targetOwner == ownerSlot) return 1;   /* T-1555 queued campaigns: waiting counts */
    }
    return 0;
}
/* the campaign's own fields (reads only); 1 read */
static int RcCampRawPod(void* camp, unsigned int* serial, void** kind, void** tfac, int* phase, double* t18, double* t20)
{
    __try
    {
        const char* c = (const char*)camp;
        *serial = *(const unsigned int*)(c + kRcCampSerialOff);
        *kind = *(void* const*)(c + kRcCampKindOff);
        *tfac = *(void* const*)(c + kRrCampTargetFacOff);
        *phase = *(const int*)(c + kRrCampPhaseOff);
        *t18 = *(const double*)(c + kRrCampT18);
        *t20 = *(const double*)(c + kRrCampT20);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static int RcPosPod(void* obj, float* pos) { __try { return ((GetPositionFn)(*(void* const* const*)obj)[0x40 / sizeof(void*)])(obj, pos) != 0 ? 1 : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
static int RcWarCounterPod(void* wm, unsigned int* n) { __try { *n = *(const unsigned int*)((const char*)wm + kRcWarCounterOff); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
/* the campaign's squads: the faction's squad -> campaign map (war manager +0x30, as store.cpp LendCampaignPod reads it; node +0x18 the
   squad, +0x20 its campaign) walked in full. n squads out (at most cap) */
static int RcSquadsPod(void* wm, void* camp, void** out, int cap)
{
    int n = 0;
    __try
    {
        char* head = *(char**)((char*)wm + 0x30);
        if (!RaidPtrOk(head)) return 0;
        char* stack[64]; int sp = 0, guard = 0;
        char* root = *(char**)(head + 0x8);
        if (RaidPtrOk(root) && *(char*)(root + 0x29) == 0) stack[sp++] = root;
        while (sp > 0 && guard++ < 4096)
        {
            char* node = stack[--sp];
            if (*(void**)(node + 0x20) == camp && n < cap) out[n++] = *(void**)(node + 0x18);
            char* l = *(char**)node; char* r = *(char**)(node + 0x10);
            if (sp < 63 && RaidPtrOk(l) && *(char*)(l + 0x29) == 0) stack[sp++] = l;
            if (sp < 63 && RaidPtrOk(r) && *(char*)(r + 0x29) == 0) stack[sp++] = r;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    return n;
}
int BdTownOfWordsPod(const int* hand, void** town);   /* build.cpp (declared again below, beside the waiting list) */
static int RqTownKeyOf(void* t, std::string* sid, std::string* key, int* owner, float* x, float* z);   /* below, the waiting list */
/* T-1578 (design d): the campaign's home town handle +0xA0 (the maker's last argument, saved as 'home c' 0x9C56A0; its words at +0xA8,
   a handle's words sitting 8 bytes in as in the join's copy, decomp_9c3850:108-122) and its leader handle +0x80 (words +0x88) */
static const size_t kRcCampHomeWords = 0xA8, kRcCampLeaderWords = 0x88, kRcPlatoonHandWords = 0x60;   /* a squad's own handle +0x58 (the join's param_2 + 0x58), words +0x60 */
static std::map<std::string, void*> g_rcPend;   /* T-1578 (design d), MAIN THREAD: a rebuilt campaign's squad (world id) not in this game at the rebuild -> its campaign; joined when found (RcPendJoin) */
static long long g_rcRebuilt = 0, g_rcRebuildClosed = 0, g_rcRebuildJoined = 0, g_rcRebuildPending = 0, g_rcPendJoined = 0, g_rcPendDropped = 0;
static int RcWordsPod(const void* at, int* w) { __try { std::memcpy(w, at, 20); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
/* the home town's key (RcTargetKey's road, as a queued entry's home key - RqFieldsOf); "" = not read */
static std::string RcHomeKeyOf(void* camp)
{
    int hw[5]; void* h = 0; std::string hs, hk; int ho = -1;
    if (RcWordsPod((const char*)camp + kRcCampHomeWords, hw) != 1 || BdTownOfWordsPod(hw, &h) < 2 || h == 0 || RqTownKeyOf(h, &hs, &hk, &ho, 0, 0) == 0) return std::string();
    return raidcamprec::RcKeyOk(hk) ? hk : std::string();
}
/* the campaign's leader squad (its handle words equal to the campaign's +0x80 handle's) moved to the front of sq; 1 = found */
static int RcLeaderFirst(void* camp, void** sq, int n)
{
    int lw[5];
    if (RcWordsPod((const char*)camp + kRcCampLeaderWords, lw) != 1) return 0;
    for (int i = 0; i < n; ++i)
    {
        int pw[5];
        if (RcWordsPod((const char*)sq[i] + kRcPlatoonHandWords, pw) != 1 || std::memcmp(pw, lw, 20) != 0) continue;
        void* t = sq[i]; for (int k = i; k > 0; --k) sq[k] = sq[k - 1]; sq[0] = t;
        return 1;
    }
    return 0;
}
/* the record of a campaign of war manager wm as it is now (this game writing). keepKey: the target key it was claimed with (every write
   after the claim keeps it - the world server refuses a change of target); 0 = the claim: read from the target town now. T-1578 (design
   d): the home town's key is written for every campaign (a rolled one too - the rebuild at the starter's reload makes the campaign from
   it), and the leader squad is the squad list's first. 1 = built */
static int RcBuild(void* wm, void* camp, const std::string& fsid, unsigned long long startRaw, const std::string* keepKey, raidcamprec::RaidCampRec* r)
{
    unsigned int serial = 0; void* kind = 0; void* tfac = 0; int phase = -1; double t18 = 0.0, t20 = 0.0;
    if (!RaidPtrOk(camp) || RcCampRawPod(camp, &serial, &kind, &tfac, &phase, &t18, &t20) != 1 || !RaidPtrOk(kind)) return 0;
    char ks[128], ts[128];
    void* target = StoreRaidCampTargetObj(camp);
    if (RrGdSidPod(kind, kRaidKindDataOff, ks, 128) != 1 || ks[0] == 0 || target == 0 || TownSidPod(target, ts, 128) == 0 || ts[0] == 0) return 0;
    float pos[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (RcPosPod(target, pos) != 1) return 0;
    const int me = coop::MySlotForWire();
    r->writerSlot = me; r->starterSlot = me; r->faction = fsid; r->serial = serial; r->startRaw = startRaw;
    r->kind = ks; r->target = ts; r->targetOwner = RrCampSlot(tfac); r->tx = pos[0]; r->tz = pos[2];
    if (keepKey != 0) r->targetKey = *keepKey;
    else
    {
        float kp[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; int kh[5] = { 0, 0, 0, 0, 0 }; void* kf = 0;
        r->targetKey = BdTownReadPod(target, kp, kh, &kf) != 0 ? RcTargetKey(r->target, RrCampSlot(kf), kp, kh) : std::string();   /* the town's own faction decides player town or not, as at the start hook */
    }
    r->phase = (phase >= raidcamprec::kPhTravel && phase <= raidcamprec::kPhOver) ? phase : raidcamprec::kPhTravel;
    r->campSerial = serial;   /* T-1555 queued campaigns: the engine's campaign number (a promoted queue record's load match) */
    r->t18 = raidcamprec::RcTimeOk(t18) ? t18 : 0.0; r->t20 = raidcamprec::RcTimeOk(t20) ? t20 : 0.0;
    r->squads.clear();
    void* sq[raidcamprec::kRcSquadsMax];
    const int n = RcSquadsPod(wm, camp, sq, (int)raidcamprec::kRcSquadsMax);
    RcLeaderFirst(camp, sq, n);
    for (int i = 0; i < n; ++i) { const std::string sid = coop::StoreWorldIdOf(sq[i]); if (raidcamprec::RcSidOk(sid)) r->squads.push_back(sid); }
    r->homeKey = RcHomeKeyOf(camp);
    return raidcamprec::RaidCampRecValid(*r) ? 1 : 0;
}
/* this game's pending write of `id` sent when nothing is in flight */
static void RcPump(const std::string& id)
{
    RcRow& R = g_rcRec[id];
    raidcamprec::RaidCampRec n;
    if (raidcamprec::RcTakeSend(R.k, &n) == 0) return;
    std::vector<char> b; long long stamp = 0;
    if (!raidcamprec::EncodeRaidCampRec(&b, n) || !coop::StoreSendRaidCampRecord(id, b, &stamp)) { raidcamprec::RcOnNotSent(&R.k, n); ++g_rcNotSent; return; }
    raidcamprec::RcOnSent(&R.k, n, stamp, RrNowMs());
    ++g_rcWrites;
    static swlogbudget::Gate s_g;
    RcLog(s_g, "[RAIDREC] write", "write", id, &n, "squads=" + N((long long)n.squads.size()));
}
/* the campaign's state now queued as this game's write and pumped; what: the event */
static void RcWriteCamp(void* camp, const char* what, int forcePhase = -1)
{
    std::map<void*, RcCamp>::const_iterator c = g_rcCamp.find(camp);
    if (c == g_rcCamp.end()) return;
    int starter = -1; unsigned int serial = 0; unsigned long long startRaw = 0; std::string fsid;
    if (raidcamprec::RaidCampIdParse(c->second.id, &starter, &serial, &startRaw, &fsid) == 0) return;
    raidcamprec::RaidCampRec r;
    const raidcamprec::RaidCampRec* was = RcViewOf(c->second.id);   /* known: the claim was made - its target key is kept */
    const std::string* keepKey = was != 0 ? &was->targetKey : (c->second.keyed != 0 ? &c->second.key : 0);
    if (RcBuild(c->second.wm, camp, fsid, startRaw, keepKey, &r) != 1)
    {
        const raidcamprec::RaidCampRec* v = RcViewOf(c->second.id);   /* not readable now: the last state, with the phase the event names */
        if (v == 0 || forcePhase < 0) { ++g_rcUnread; return; }
        r = *v; r.writerSlot = coop::MySlotForWire();
    }
    if (was != 0) { if (!was->homeKey.empty()) r.homeKey = was->homeKey; r.due = was->due; r.targetFaction = was->targetFaction; }   /* T-1555 queued campaigns: a promoted record keeps its queued fields (T-1578: a home key read now stands when the record had none) */
    for (std::map<std::string, void*>::const_iterator p = g_rcPend.begin(); p != g_rcPend.end(); ++p)   /* T-1578 (design d): a rebuilt campaign's squads not here yet stay in its record until they join */
    {
        if (p->second != camp || r.squads.size() >= raidcamprec::kRcSquadsMax) continue;
        int have = 0;
        for (size_t i = 0; i < r.squads.size() && have == 0; ++i) if (r.squads[i] == p->first) have = 1;
        if (have == 0) r.squads.push_back(p->first);
    }
    r.serial = serial; r.starterSlot = starter;   /* the id's own: never moved by a read */
    if (c->second.rebuilt != 0 || (was != 0 && raidcamprec::RcRebuilt(*was) != 0)) raidcamprec::RcMarkRebuilt(&r);   /* T-1578 (design d): the rebuilt mark stays on every write of the record */
    if (forcePhase >= 0) r.phase = forcePhase;
    if (raidcamprec::RcEventStep(&g_rcRec[c->second.id].k, r) == raidcamprec::kRcEvDrop)
    {   /* T-1578: the record and the campaign are both over - no write (the world server refuses every write of an over record): the
           campaign leaves this game's table, its waiting squads with it; the engine ends it in its own time */
        for (std::map<std::string, void*>::iterator p = g_rcPend.begin(); p != g_rcPend.end(); ) { if (p->second == camp) { g_rcPend.erase(p++); ++g_rcPendDropped; } else ++p; }
        g_rcCamp.erase(camp);
        return;
    }
    static swlogbudget::Gate s_g;
    RcLog(s_g, "[RAIDREC] event", what, c->second.id, &r, "");
    RcPump(c->second.id);
}
static int RcListed(void* wm, void* camp)
{
    RrWar w; std::memset(&w, 0, sizeof(w));
    if (RrWarReadPod(wm, &w) != 1) return 0;
    for (int i = 0; i < w.n; ++i) if (w.camps[i] == camp) return 1;
    return 0;
}
/* a campaign this game must not run: out through the engine's own removal (it is still listed in its war manager) */
static void RcRemoveCamp(void* wm, void* camp, const std::string& id, const char* why)
{
    g_rcCamp.erase(camp);
    if (orig_rcRemove == 0 || RcListed(wm, camp) == 0) return;
    orig_rcRemove(wm, camp);
    ++g_rcRemoved;
    static swlogbudget::Gate s_g;
    RcLog(s_g, "[RAIDREC] removed", "refused", id, RcViewOf(id), std::string("removed - ") + why + " (the engine's own removal)");
}
/* ==== T-1555 QUEUED CAMPAIGNS (F2411 design c, owner rows 1994 / 1995): THE WAITING LIST ====
   A campaign the engine queues to start later (FactionWarMgr 0x9C8540 - the dialogue's 0x9CACD0, the end / defeat follow-ups 0x9CAD50 /
   0x9CB050 and the start's ally follow-up 0x9C8960:165, build/xrefs_9c8540.txt) is one entry of the war manager's waiting list (count
   +0xC0, room +0xC4, items +0xC8; decomp_9c8540:48-50, 140-165) and one waiting raid campaign record (raidcamprec.h QUEUED CAMPAIGNS),
   written by this game:
     - THE QUEUE (RqQueueDetour, MAIN THREAD): the entry the engine just added is read; another game's busy record of these raiders at
       this town refuses it (taken out of the list as the drain takes one out - the engine has no removal call for an entry, it frees
       it inline, decomp_9ca440:112-124 / :158-171); else a waiting record is written (its first write is the world server's claim).
     - THE PROMOTION (RcStartDetour, called by the drain decomp_9ca440:152): the start of a tracked entry is claimed under the waiting
       record's id (its own waiting record never refuses it); the record turns travel with the campaign's number.
     - THE ENGINE'S REMOVAL: no event exists (the drain frees an entry inline after 10 push-backs or 100 failed starts) - after each
       hooked war-manager update the list is compared with the tracked entries; one gone and not promoted closed its record (over).
     - THE RECORDS-IN CHECK (RcLoadCheck): a local entry with no record gets one; one whose record is live, over or another game's is
       taken out (an older save cannot raid twice); this game's waiting record with no local entry (a crash after the queue) is queued
       again through the engine's own 0x9C8540 with its original due.
     - ADOPTION (RcStep, once a second): a waiting record past its due whose writer's game is not connected is re-queued here by the
       ONE adopter (raidcamprec.h RcAdopter), which becomes its writer.
     - Until the world server's records are all in, the drain is HELD (each entry's due pushed far out for that update and put back),
       so no queued start runs before it can be matched to its record (at most kRqHoldMaxMs per world). */
void* ItGdOfSid(const std::string& sid);              /* items.cpp: the GameData of a stringID, 0 unknown */
int BdTownOfWordsPod(const int* hand, void** town);   /* build.cpp: the town a handle's words name (2 player town, 3 world town) */
int BdEveryTownPod(void** out, int cap);              /* build.cpp: every live town */
static int RcStarterPresent(int slot);                /* below */
static RqQueueFn orig_rqQueue = 0;
static unsigned long long kRqFreeRva = 0; static coop::AddrReg kRqFreeRva_reg("GameFreeStub", &kRqFreeRva, coop::kAddrUseCallOnly);   /* the same row ping.cpp registers: the game's free (an entry is the engine's operator new, decomp_9c8540:107) */
typedef void (*RqFreeFn)(void* p);
const size_t kRqCountOff = 0xC0, kRqArrOff = 0xC8;   /* war manager: the waiting list's count and items (decomp_9ca440:94-97) */
const size_t kRqEntDue = 0x00, kRqEntKind = 0x08, kRqEntTargetWords = 0x18, kRqEntHomeWords = 0x38, kRqEntTargetFac = 0x50;   /* an entry, 0x60 bytes (decomp_9c8540:107-137): due (f64, the clock 0x791080 compares), the campaign kind, the target's and the home town's handle words (+0x10 / +0x30 hands), the target faction */
const int kRqMax = 64;
const double kRqHoldPush = 1.0e7;     /* the held drain: hours added to each due for one update */
const DWORD kRqHoldMaxMs = 180000;    /* the drain is held at most this long per world (a world server that never says 'all in') */
struct RqEnt { void* p; double due; void* kind; int tw[5]; int hw[5]; void* tfac; };
struct RqRow { void* wm; std::string id; void* kind; int tw[5]; double due; RqRow() : wm(0), kind(0), due(0.0) { std::memset(tw, 0, sizeof(tw)); } };   /* id empty: an entry with no record (not a town target) */
static std::map<void*, RqRow> g_rqEnt;   /* MAIN THREAD: the waiting entries this game tracks -> their record */
static unsigned int g_rqHoldSince = 0; static int g_rqHoldGaveUp = 0;   /* raidcamprec.h RcDrainHold's state */
static unsigned int g_rqLinkSince = 0; static int g_rqLinkGaveUp = 0;   /* re-check fold N2: the link-down hold's backstop (kRqHoldMaxMs, the same as the records-in hold) */
static std::set<std::string> g_rqAdoptWait;   /* review fold M2: adoption writes sent, re-queued once the world server accepts this game as writer */
static long long g_rqWaitWrites = 0, g_rqRefused = 0, g_rqPromotes = 0, g_rqEngineClosed = 0, g_rqReAdded = 0, g_rqDropped = 0, g_rqAdopted = 0, g_rqUnread = 0,
                 g_rqDueMoved = 0, g_rqHeldUpdates = 0, g_rqLeaked = 0, g_rqReAddFailed = 0;
/* the waiting list's entries (at most cap); -1 = not read */
static int RqListPod(void* wm, RqEnt* out, int cap)
{
    __try
    {
        const char* w = (const char*)wm;
        const int n = *(const int*)(w + kRqCountOff);
        if (n < 0 || n > 256) return -1;
        void* const* a = *(void* const* const*)(w + kRqArrOff);
        if (n > 0 && !RaidPtrOk(a)) return -1;
        int k = 0;
        for (int i = 0; i < n && k < cap; ++i)
        {
            const char* e = (const char*)a[i];
            if (!RaidPtrOk(e)) continue;
            RqEnt& o = out[k++];
            o.p = (void*)e; o.due = *(const double*)(e + kRqEntDue); o.kind = *(void* const*)(e + kRqEntKind);
            std::memcpy(o.tw, e + kRqEntTargetWords, 20); std::memcpy(o.hw, e + kRqEntHomeWords, 20);
            o.tfac = *(void* const*)(e + kRqEntTargetFac);
        }
        return k;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static int RqSetDuePod(void* e, double due) { __try { *(double*)((char*)e + kRqEntDue) = due; return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
/* out of the waiting list as the drain takes one out (decomp_9ca440:112-124: the rest moved down, the count one less); 1 out */
static int RqListOutPod(void* wm, void* e)
{
    __try
    {
        char* w = (char*)wm;
        unsigned int* count = (unsigned int*)(w + kRqCountOff);
        void** a = *(void***)(w + kRqArrOff);
        for (unsigned int i = 0; i < *count && i < 256; ++i)
            if (a[i] == e) { for (unsigned int k = i + 1; k < *count; ++k) a[k - 1] = a[k]; *count = *count - 1; return 1; }
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* the entry freed as the drain frees it (operator delete, decomp_9ca440:112); the free row unbound = left allocated (0x60 bytes) */
static void RqFreePod(void* e)
{
    if (kRqFreeRva == 0) { ++g_rqLeaked; return; }
    __try { ((RqFreeFn)(uintptr_t)AddrAbs(kRqFreeRva))(e); }
    __except (EXCEPTION_EXECUTE_HANDLER) { ++g_rqLeaked; }
}
static int RqQueuePod(void* wm, void* target, void* gd, void* home)
{
    __try { orig_rqQueue(wm, target, gd, 0.0f, 0.0f, home, 0, 0); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static int RqSameEnt(const RqEnt& e, const RqRow& r) { return (e.kind == r.kind && std::memcmp(e.tw, r.tw, 20) == 0) ? 1 : 0; }
/* a town's record name, key (RcTargetKey), owner slot and spot; 1 read */
static int RqTownKeyOf(void* t, std::string* sid, std::string* key, int* owner, float* x, float* z)
{
    char ts[128]; float tp[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; int th[5] = { 0, 0, 0, 0, 0 }; void* tf = 0;
    if (!RaidPtrOk(t) || TownSidPod(t, ts, 128) == 0 || ts[0] == 0 || BdTownReadPod(t, tp, th, &tf) == 0) return 0;
    *sid = ts; *owner = RrCampSlot(tf); *key = RcTargetKey(*sid, *owner, tp, th);
    if (x != 0) *x = tp[0];
    if (z != 0) *z = tp[2];
    return 1;
}
/* the town a record names: its key when known, else the same record name nearest (tx, tz) within 200; 0 = none */
static void* RqTownOfKey(const std::string& key, const std::string& sid, float tx, float tz)
{
    std::vector<void*> towns(4096);
    const int n = BdEveryTownPod(&towns[0], (int)towns.size());
    void* best = 0; float bestD = 200.0f * 200.0f;
    const std::string nowKey = RcKeyNow(key);   /* T-1724: the outpost its target stands in for, when the target's own town is gone */
    for (int i = 0; i < n; ++i)
    {
        std::string ts, tk; int to = -1; float x = 0.0f, z = 0.0f;
        if (RqTownKeyOf(towns[i], &ts, &tk, &to, &x, &z) == 0) continue;
        if (!key.empty()) { if (tk == key) return towns[i]; if (best == 0 && tk == nowKey) best = towns[i]; continue; }
        const float d = (x - tx) * (x - tx) + (z - tz) * (z - tz);
        if (ts == sid && d <= bestD) { best = towns[i]; bestD = d; }
    }
    return best;
}
/* the war manager of the raiders whose faction sid is fsid (the faction directory walked); 0 = none */
static int RqFactionsPod(void** out, int cap)   /* every faction (at most cap); no C++ object here (C2712) */
{
    ::GameWorld* gw = GameWorldPtr();
    if (!RaidPtrOk(gw) || !RaidPtrOk(gw->factionDirectory)) return 0;
    __try
    {
        const lektor<Faction*>* all = gw->factionDirectory->allFactions();
        if (!RaidPtrOk(all)) return 0;
        const unsigned n = *(const unsigned*)((const char*)all + 0x08);
        Faction* const* d = *(Faction* const* const*)((const char*)all + 0x10);
        int k = 0;
        for (unsigned i = 0; i < n && i < 4096 && k < cap; ++i) if (RaidPtrOk(d[i])) out[k++] = (void*)d[i];
        return k;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void* RqWmOfFactionPod(void* f) { __try { void* wm = *(void**)((char*)f + kRaidWarManagerOff); return RaidPtrOk(wm) ? wm : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
static void* RqWmOfFsid(const std::string& fsid)
{
    if (fsid.empty()) return 0;
    std::vector<void*> fs(4096);
    const int n = RqFactionsPod(&fs[0], (int)fs.size());
    for (int i = 0; i < n; ++i) if (RcFactionSid(fs[i]) == fsid) return RqWmOfFactionPod(fs[i]);
    return 0;
}
/* an entry's record fields: the raiders, the template's sid, the target town (record name, key, owner, spot), the home town's key, the
   target faction, the due. 0 = not a town target (a campaign aimed at a named character, F2409) or unread - no record, as a start
   with no town */
struct RqFields { std::string fsid, kind, tsid, tkey, hkey, tfsid; int towner; float tx, tz; double due; RqFields() : towner(-1), tx(0.0f), tz(0.0f), due(0.0) {} };
static int RqFieldsOf(void* wm, const RqEnt& e, RqFields* f)
{
    f->fsid = RcFactionSid(RrFactionOfWm(wm));
    char ks[128];
    if (f->fsid.empty() || !RaidPtrOk(e.kind) || RrGdSidPod(e.kind, kRaidKindDataOff, ks, 128) != 1 || ks[0] == 0) return 0;
    f->kind = ks;
    void* t = 0;
    if (BdTownOfWordsPod(e.tw, &t) < 2 || t == 0 || RqTownKeyOf(t, &f->tsid, &f->tkey, &f->towner, &f->tx, &f->tz) == 0) return 0;
    void* h = 0; std::string hs; int ho = -1;
    if (BdTownOfWordsPod(e.hw, &h) >= 2 && h != 0) RqTownKeyOf(h, &hs, &f->hkey, &ho, 0, 0);
    f->tfsid = RcFactionSid(e.tfac);
    if (!raidcamprec::RcSidOk(f->tfsid)) f->tfsid.clear();
    f->due = raidcamprec::RcTimeOk(e.due) ? e.due : 0.0;
    return 1;
}
/* the town a handle's words name, by the key its raid records carry (RqTownKeyOf); empty when no such town stands here or its key is not
   known. towngen.h, MAIN THREAD */
std::string TownGenKeyOfWords(const int* words)
{
    void* t = 0; std::string sid, key; int owner = -1;
    if (words == 0 || BdTownOfWordsPod(words, &t) < 2 || RqTownKeyOf(t, &sid, &key, &owner, 0, 0) == 0) return std::string();
    return key;
}
int TownGenRaidTargetSlots(int* out, int cap) { return raidcamprec::RcLiveTargetSlots(g_rcRec, out, cap); }   /* towngen.h */
static std::string RqH(double h) { char b[48]; _snprintf(b, 47, "%.4f", h); b[47] = 0; return std::string(b); }
static std::string RqWhere(const RqFields& f) { return f.fsid + " -> " + f.tsid + " key=" + (f.tkey.empty() ? std::string("none") : f.tkey) + " owner=" + N((long long)f.towner) + " home=" + (f.hkey.empty() ? std::string("none") : f.hkey); }
/* the entry taken out of its war manager's list and freed; one line */
static void RqDrop(void* wm, void* e, const char* family, const std::string& line)
{
    g_rqEnt.erase(e);
    if (RqListOutPod(wm, e) == 1) RqFreePod(e);
    ++g_rqDropped;
    static swlogbudget::Gate s_g;
    SW_RATELOG(s_g, family, LogKeyOf(line.substr(0, 96)), 0, line);
}
/* this game's waiting record of `id` with a new due (a push-back moved it) */
static void RqWriteDue(const std::string& id, double due)
{
    const raidcamprec::RaidCampRec* v = RcViewOf(id);
    const int me = coop::MySlotForWire();
    if (v == 0 || raidcamprec::RcWaiting(*v) == 0 || v->writerSlot != me || v->due == due || !raidcamprec::RcTimeOk(due)) return;
    raidcamprec::RaidCampRec r = *v; r.due = due;
    raidcamprec::RcQueue(&g_rcRec[id].k, r);
    ++g_rqDueMoved;
    RcPump(id);
}
/* the engine dropped the entry of `id` unstarted: this game's waiting record goes over */
/* this game's waiting record `id` closed (over): the engine dropped its entry (why empty), or - review fold L1 - its entry could not be
   queued again (why = the reason), so it does not hold those raiders off that town on every game */
static void RqCloseWaiting(const std::string& id, const std::string& why)
{
    const raidcamprec::RaidCampRec* v = id.empty() ? 0 : RcViewOf(id);
    raidcamprec::RaidCampRec r;
    if (v == 0 || raidcamprec::RcWaitCloseWrite(*v, coop::MySlotForWire(), &r) == 0) return;
    raidcamprec::RcQueue(&g_rcRec[id].k, r);
    static swlogbudget::Gate s_g, s_g2;
    if (why.empty())
    {
        ++g_rqEngineClosed;
        RcLog(s_g, "[RAIDREC] engine removal", "engine removal closed", id, &r, "- the engine dropped the waiting entry unstarted (10 push-backs or 100 failed starts, decomp_9ca440:111 / :157) - the record is over");
    }
    else RcLog(s_g2, "[RAIDREC] closed", "closed", id, &r, "- its waiting entry could not be queued again (" + why + ") - the record is over, so it holds nobody off the town");
    RcPump(id);
}
static void RqCloseDropped(const std::string& id) { RqCloseWaiting(id, std::string()); }
/* AN ENTRY THIS GAME DOES NOT TRACK (just queued, or found at the records-in check / a sweep): kept under its record, given a new
   waiting record, or taken out (raidcamprec.h RcWaitLocalDecide). road: "queue" / "records-in" / "sweep" */
static void RqTake(void* wm, const RqEnt& e, const char* road)
{
    const int me = coop::MySlotForWire();
    RqRow row; row.wm = wm; row.kind = e.kind; std::memcpy(row.tw, e.tw, 20); row.due = e.due;
    RqFields f;
    if (me < 0 || RqFieldsOf(wm, e, &f) == 0) { ++g_rqUnread; g_rqEnt[e.p] = row; return; }   /* tracked with no record: never asked again */
    std::string exact, mine; int exPh = -1, exMe = 0, heldOther = 0;
    const unsigned int qserial = raidcamprec::RcQueueSerial(f.kind, f.tkey.empty() ? f.tsid : f.tkey, f.hkey);
    raidcamprec::RaidCampRec asked;   /* the entry as the world server's claim would see it */
    asked.writerSlot = me; asked.faction = f.fsid; asked.kind = f.kind; asked.target = f.tsid; asked.targetKey = RcKeyNow(f.tkey); asked.targetOwner = f.towner; asked.phase = raidcamprec::kPhWaiting;
    for (std::map<std::string, RcRow>::const_iterator it = g_rcRec.begin(); it != g_rcRec.end(); ++it)
    {
        const raidcamprec::RaidCampRec* v = raidcamprec::RcView(it->second.k);
        if (v == 0) continue;
        const int same = raidcamprec::RcSameQueue(*v, f.fsid, f.kind, f.tsid, f.tkey, f.towner);
        if (same != 0 && raidcamprec::RcQueueEntryMatches(*v, qserial, e.due) != 0 && exact.empty()) { exact = it->first; exPh = v->phase; exMe = v->writerSlot == me ? 1 : 0; continue; }   /* review fold M3: the serial, and the id's due <= the entry's due <= the record's (push-backs move it later) */
        if (raidcamprec::RcPromoteMatch(*v, me, f.fsid, f.kind, f.tsid, f.tkey, f.towner) != 0 && mine.empty()) { mine = it->first; continue; }
        raidcamprec::RaidCampRec now(*v); now.targetKey = RcKeyNow(v->targetKey);
        if (raidcamprec::RcClaimHolds(now, asked) != 0) heldOther = 1;
    }
    const int d = raidcamprec::RcWaitLocalDecide(exact.empty() ? 0 : 1, exPh, exMe, mine.empty() ? 0 : 1, heldOther);
    if (d == raidcamprec::kWlDrop)
    {
        const int queued = std::strcmp(road, "queue") == 0 ? 1 : 0;
        const std::string why = !exact.empty() ? (exPh == raidcamprec::kPhWaiting ? "its record " + exact + " is written by another game"
                                                  : exPh == raidcamprec::kPhOver ? "its record " + exact + " is over" : "its record " + exact + " is a started campaign's")
                                               : std::string("another game's waiting or live campaign of these raiders and this kind holds this town");
        if (queued != 0) ++g_rqRefused;
        RqDrop(wm, e.p, queued != 0 ? "[RAIDREC] refused queue" : "[RAIDREC] local entry dropped",
               std::string(queued != 0 ? "[RAIDREC] refused queue " : "[RAIDREC] local entry dropped ") + RqWhere(f) + " due=" + RqH(e.due) + " (" + road + ") - " + why + " - the engine's waiting entry taken out");
        return;
    }
    if (d == raidcamprec::kWlKeep)
    {
        row.id = exact.empty() ? mine : exact;
        g_rqEnt[e.p] = row;
        RqWriteDue(row.id, e.due);   /* this game's own record of it: its due as the entry has it now */
        return;
    }
    const std::string id = raidcamprec::MakeRaidQueueId(me, f.kind, f.tkey.empty() ? f.tsid : f.tkey, f.hkey, e.due, f.fsid);
    raidcamprec::RaidCampRec r;
    int st = -1; unsigned int sn = 0; unsigned long long raw = 0; std::string fs;
    if (id.empty() || RcViewOf(id) != 0 || raidcamprec::RaidCampIdParse(id, &st, &sn, &raw, &fs) == 0) { ++g_rqUnread; g_rqEnt[e.p] = row; return; }
    r.writerSlot = me; r.starterSlot = st; r.faction = f.fsid; r.serial = sn; r.startRaw = raw;
    r.kind = f.kind; r.target = f.tsid; r.targetOwner = f.towner; r.tx = f.tx; r.tz = f.tz; r.phase = raidcamprec::kPhWaiting;
    r.targetKey = f.tkey; r.homeKey = f.hkey; r.due = f.due; r.targetFaction = f.tfsid; r.campSerial = 0;
    if (!raidcamprec::RaidCampRecValid(r)) { ++g_rqUnread; g_rqEnt[e.p] = row; return; }
    row.id = id; g_rqEnt[e.p] = row;
    raidcamprec::RcQueue(&g_rcRec[id].k, r);
    ++g_rqWaitWrites;
    static swlogbudget::Gate s_g;
    RcLog(s_g, "[RAIDREC] waiting", "waiting write", id, &r, RqWhere(f) + " due=" + RqH(r.due) + " (" + road + ")");
    RcPump(id);
}
/* the drops of every entry tracked under `id` (its record refused, another game's, or over) */
static void RqDropById(const std::string& id, const std::string& why)
{
    std::vector<std::pair<void*, void*> > out;
    for (std::map<void*, RqRow>::const_iterator it = g_rqEnt.begin(); it != g_rqEnt.end(); ++it) if (!id.empty() && it->second.id == id) out.push_back(std::make_pair(it->second.wm, it->first));
    for (size_t i = 0; i < out.size(); ++i) RqDrop(out[i].first, out[i].second, "[RAIDREC] local entry dropped", "[RAIDREC] local entry dropped record=" + id + " - " + why + " - the engine's waiting entry taken out");
}
/* AFTER EACH HOOKED WAR-MANAGER UPDATE (and at the records-in check): the engine's removals (a tracked entry gone, not promoted) close
   their records; entries not tracked are taken (RqTake); a tracked entry's moved due is written. MAIN THREAD, outside the drain. */
static void RqSweep(void* wm, const char* road)
{
    RqEnt es[kRqMax];
    const int n = RqListPod(wm, es, kRqMax);
    if (n < 0) return;
    std::vector<std::string> gone;
    for (std::map<void*, RqRow>::iterator it = g_rqEnt.begin(); it != g_rqEnt.end(); )
    {
        int listed = 0;
        if (it->second.wm == wm) { for (int i = 0; i < n && listed == 0; ++i) if (es[i].p == it->first && RqSameEnt(es[i], it->second) != 0) listed = 1; }
        else listed = 1;
        if (listed != 0) { ++it; continue; }
        gone.push_back(it->second.id);
        g_rqEnt.erase(it++);
    }
    for (size_t i = 0; i < gone.size(); ++i) RqCloseDropped(gone[i]);
    if (StoreRecordsAllInQuiet() == 0 || coop::MySlotForWire() < 0) return;
    for (int i = 0; i < n; ++i)
    {
        std::map<void*, RqRow>::iterator t = g_rqEnt.find(es[i].p);
        if (t != g_rqEnt.end() && RqSameEnt(es[i], t->second) != 0)
        {
            if (es[i].due != t->second.due) { t->second.due = es[i].due; RqWriteDue(t->second.id, es[i].due); }
            continue;
        }
        if (t != g_rqEnt.end()) { const std::string id = t->second.id; g_rqEnt.erase(t); RqCloseDropped(id); }   /* the address reused by a new entry: the old one was dropped */
        RqTake(wm, es[i], road);
    }
}
/* this game's (or an adopted) waiting record `id` queued again through the engine's own 0x9C8540 in war manager wm, its due put back
   to the record's; 1 = queued and tracked */
static int RqReAdd(void* wm, const std::string& id, const raidcamprec::RaidCampRec& v, const char* why)
{
    void* target = orig_rqQueue != 0 ? RqTownOfKey(v.targetKey, v.target, v.tx, v.tz) : 0;
    void* home = (target != 0 && !v.homeKey.empty()) ? RqTownOfKey(v.homeKey, std::string(), 0.0f, 0.0f) : 0;
    void* gd = target != 0 ? ItGdOfSid(v.kind) : 0;
    RqEnt b[kRqMax], a[kRqMax];
    const int nb = gd != 0 ? RqListPod(wm, b, kRqMax) : -1;
    int na = -1;
    if (nb >= 0 && RqQueuePod(wm, target, gd, home) == 1) na = RqListPod(wm, a, kRqMax);
    const RqEnt* got = 0;
    for (int i = 0; i < na && got == 0; ++i)
    {
        int had = 0;
        for (int k = 0; k < nb && had == 0; ++k) if (b[k].p == a[i].p) had = 1;
        if (had == 0) got = &a[i];
    }
    static swlogbudget::Gate s_g;
    if (got == 0)
    {
        ++g_rqReAddFailed;
        RcLog(s_g, "[RAIDREC] re-added", "NOT re-added", id, &v, std::string("- ") + why + ": " + (target == 0 ? "its target town not found" : gd == 0 ? "its template not found" : "the engine's queue added no entry (one per template and target, or another war manager)"));
        return 0;
    }
    RqSetDuePod(got->p, v.due);
    RqRow row; row.wm = wm; row.id = id; row.kind = got->kind; std::memcpy(row.tw, got->tw, 20); row.due = v.due;
    g_rqEnt[got->p] = row;
    return 1;
}
/* THE RECORDS-IN CHECK's waiting part (RcLoadCheck, once per war manager per world): the list's entries taken, then this game's waiting
   records of these raiders with no entry here queued again (a crash after the queue) */
static void RqLoadCheck(void* wm, const std::string& fsid)
{
    const int me = coop::MySlotForWire();
    if (orig_rqQueue == 0 || me < 0) return;
    RqSweep(wm, "records-in");
    std::vector<std::string> ids;
    for (std::map<std::string, RcRow>::const_iterator it = g_rcRec.begin(); it != g_rcRec.end(); ++it)
    {
        const raidcamprec::RcKeep& k = it->second.k;   /* re-check fold N1: the world server's ACCEPTED copy only */
        if (k.haveAcc == 0 || k.acc.faction != fsid) continue;
        int have = 0;
        for (std::map<void*, RqRow>::const_iterator r = g_rqEnt.begin(); r != g_rqEnt.end() && have == 0; ++r) if (r->second.id == it->first) have = 1;
        if (raidcamprec::RcWaitReAddAccepted(k, me, have, g_rqAdoptWait.count(it->first) != 0 ? 1 : 0) != 0) ids.push_back(it->first);
    }
    for (size_t i = 0; i < ids.size(); ++i)
    {
        const raidcamprec::RcKeep& k = g_rcRec[ids[i]].k;
        if (k.haveAcc == 0) continue;
        const raidcamprec::RaidCampRec keep = k.acc;
        if (RqReAdd(wm, ids[i], keep, "a crash after the queue") == 0) { RqCloseWaiting(ids[i], "the re-queue after a crash failed"); continue; }   /* review fold L1 */
        ++g_rqReAdded;
        static swlogbudget::Gate s_g;
        RcLog(s_g, "[RAIDREC] re-added", "re-added", ids[i], &keep, "- this game's waiting record had no entry in its war manager (a crash after the queue); queued again through 0x9C8540, due=" + RqH(keep.due));
    }
}
/* ADOPTION (once a second, RcStep): a waiting record past its due whose writer's game is not connected - this game re-queues it and
   writes it as its writer when it is the adopter (raidcamprec.h RcAdopter / RcAdoptDecide); tried at most once a minute per record */
static void RqAdoptStep(DWORD t)
{
    const int me = coop::MySlotForWire();
    double now = 0.0;
    if (orig_rqQueue == 0 || me < 0 || StoreRecordsAllInQuiet() == 0 || RrNowPod(&now) != 1) return;
    std::vector<std::string> ids;
    for (std::map<std::string, RcRow>::const_iterator it = g_rcRec.begin(); it != g_rcRec.end(); ++it)
    {
        const raidcamprec::RaidCampRec* v = raidcamprec::RcView(it->second.k);
        if (v == 0 || raidcamprec::RcWaiting(*v) == 0 || v->writerSlot == me || it->second.k.inflight != 0 || it->second.k.pending != 0) continue;
        if (it->second.closeTried != 0 && t - it->second.closeAt < 60000) continue;
        const int adopter = raidcamprec::RcAdopter(v->targetOwner, v->targetOwner >= 0 ? RcStarterPresent(v->targetOwner) : 0, coop::AreaHolderSlotTS(coop::SectorOf(v->tx, v->tz)));
        if (raidcamprec::RcAdoptDecide(*v, me, RcStarterPresent(v->writerSlot), now, adopter) != 0) ids.push_back(it->first);
    }
    for (size_t i = 0; i < ids.size(); ++i)
    {
        RcRow& R = g_rcRec[ids[i]];
        R.closeTried = 1; R.closeAt = t;
        const raidcamprec::RaidCampRec* v = raidcamprec::RcView(R.k);
        if (v == 0) continue;
        const raidcamprec::RaidCampRec stored = *v;
        if (RqWmOfFsid(stored.faction) == 0) continue;
        /* review fold M2: the adoption WRITE only - nothing is queued here until the world server accepts this game as the writer (two
           games with different area maps may both decide to adopt; only the accepted one queues) */
        const raidcamprec::RaidCampRec w = raidcamprec::RcAdoptWrite(stored, me);
        raidcamprec::RcQueue(&R.k, w);
        g_rqAdoptWait.insert(ids[i]);
        RcPump(ids[i]);
    }
    /* the adoption writes the world server answered: accepted (its copy names this game) -> queued here through 0x9C8540 with the
       record's due; another writer, no longer waiting, or stopped -> forgotten */
    std::vector<std::string> done;
    for (std::set<std::string>::const_iterator a = g_rqAdoptWait.begin(); a != g_rqAdoptWait.end(); ++a)
    {
        std::map<std::string, RcRow>::iterator it = g_rcRec.find(*a);
        if (it == g_rcRec.end() || it->second.k.stopped != 0) { done.push_back(*a); continue; }
        const raidcamprec::RcKeep& k = it->second.k;
        int have = 0;
        for (std::map<void*, RqRow>::const_iterator r = g_rqEnt.begin(); r != g_rqEnt.end() && have == 0; ++r) if (r->second.id == *a) have = 1;
        if (raidcamprec::RcAdoptReAddNow(k, me, have) == 0)
        {
            if (k.haveAcc != 0 && k.inflight == 0 && k.pending == 0) done.push_back(*a);   /* answered and not this game's (or already queued) */
            continue;
        }
        done.push_back(*a);
        const raidcamprec::RaidCampRec acc = k.acc;
        void* wm = RqWmOfFsid(acc.faction);
        if (wm == 0 || RqReAdd(wm, *a, acc, "adoption") == 0) { RqCloseWaiting(*a, "the adoption's re-queue failed"); continue; }   /* review fold L1 */
        ++g_rqAdopted;
        static swlogbudget::Gate s_g;
        RcLog(s_g, "[RAIDREC] adopted", "adopted", *a, &acc, "- the world server accepted this game as the writer (the writer's game was not connected, due " + RqH(acc.due) + " passed, now " + RqH(now) + "); queued here through 0x9C8540");
    }
    for (size_t i = 0; i < done.size(); ++i) g_rqAdoptWait.erase(done[i]);
}
/* THE PROMOTION's match (RcStartDetour, inside this war manager's hooked update - the drain's start): the tracked entry of this war
   manager with this kind and these target handle words, when its record is this game's waiting one (RcPromoteMatch); "" = none */
static std::string RqPromoteId(void* wm, void* kind, const int* th, const std::string& fsid, const char* ts, const std::string& tkey, int towner, void** entry)
{
    if (g_rrInUpdate == 0 || !RaidPtrOk(kind)) return std::string();
    char ks[128];
    if (RrGdSidPod(kind, kRaidKindDataOff, ks, 128) != 1 || ks[0] == 0) return std::string();
    const int me = coop::MySlotForWire();
    for (std::map<void*, RqRow>::const_iterator it = g_rqEnt.begin(); it != g_rqEnt.end(); ++it)
    {
        if (it->second.wm != wm || it->second.kind != kind || it->second.id.empty() || std::memcmp(it->second.tw, th, 20) != 0) continue;
        const raidcamprec::RaidCampRec* v = RcViewOf(it->second.id);
        if (v == 0 || raidcamprec::RcPromoteMatch(*v, me, fsid, ks, ts, tkey, towner) == 0) continue;
        *entry = it->first;
        return it->second.id;
    }
    return std::string();
}
/* THE QUEUE HOOK (FactionWarMgr 0x9C8540): the entry the engine added to this war manager taken (RqTake: refused, or its waiting record
   written). An entry not added here - refused by the engine (one per template and target, decomp_9c8540:55-90) or put on another
   faction's war manager by the template's faction override (:40-47) - is taken by that war manager's next sweep. MAIN THREAD only;
   before the world server's records are all in, the records-in check takes it. */
static void RqQueueDetour(void* wm, void* target, void* tmplGd, float delayMin, float delayMax, void* home, char flag, void* fromFaction)
{
    if (g_rcOn == 0 || g_mainThread == 0 || ::GetCurrentThreadId() != g_mainThread || !RaidPtrOk(wm)) { orig_rqQueue(wm, target, tmplGd, delayMin, delayMax, home, flag, fromFaction); return; }
    RqEnt b[kRqMax];
    const int nb = RqListPod(wm, b, kRqMax);
    orig_rqQueue(wm, target, tmplGd, delayMin, delayMax, home, flag, fromFaction);
    if (nb < 0 || StoreRecordsAllInQuiet() == 0 || coop::MySlotForWire() < 0) return;
    RqEnt a[kRqMax];
    const int na = RqListPod(wm, a, kRqMax);
    for (int i = 0; i < na; ++i)
    {
        int had = 0;
        for (int k = 0; k < nb && had == 0; ++k) if (b[k].p == a[i].p) had = 1;
        if (had == 0 && g_rqEnt.find(a[i].p) == g_rqEnt.end()) RqTake(wm, a[i], "queue");
    }
}
/* THE HELD DRAIN (raidcamprec.h RcDrainHold): the entries held - every one (kHoldAll), those tracked under a waiting record
   (kHoldTracked), or with no such hold (kHoldNone) those whose turn has not come (RcWaitsFor) - get their due pushed out by kRqHoldPush
   for one update; n held (into held[]) */
static int RqHoldPod(void* wm, RqEnt* held, int cap, int mode)
{
    RqEnt all[kRqMax];
    const int n = raidcamprec::RcHoldLooks(mode, g_rqEnt.empty() ? 0 : 1) != 0 ? RqListPod(wm, all, kRqMax) : 0;
    const double now = mode == raidcamprec::kHoldNone && n > 0 ? RcNowOrNan() : 0.0;
    int k = 0;
    for (int i = 0; i < n && k < cap; ++i)
    {
        const std::map<void*, RqRow>::const_iterator t = g_rqEnt.find(all[i].p);
        const int tracked = (t != g_rqEnt.end() && !t->second.id.empty() && RqSameEnt(all[i], t->second) != 0) ? 1 : 0;
        const raidcamprec::RaidCampRec* w = (mode == raidcamprec::kHoldNone && tracked != 0) ? RcViewOf(t->second.id) : 0;
        const std::string first = w != 0 ? RcWaitsFor(*w, all[i].due, now) : std::string();
        if (raidcamprec::RcHoldEntry(mode, tracked, first.empty() ? 0 : 1) == 0) continue;
        if (!first.empty())
        {
            static swlogbudget::Gate s_g;
            RcLog(s_g, "[RAIDREC] waits its turn", "waits its turn", t->second.id, w, "- another game's campaign of these raiders is at that town (" + first + "); it starts when that one is over, its game has left, or "
                  + N((long long)raidcamprec::kRcPromoteWaitHours) + " game hours after its due");
        }
        held[k++] = all[i];
        RqSetDuePod(all[i].p, all[i].due + kRqHoldPush);
    }
    return k;
}
static void RqUnholdPod(void* wm, const RqEnt* held, int n)
{
    RqEnt now[kRqMax];
    const int k = RqListPod(wm, now, kRqMax);
    for (int i = 0; i < n; ++i) for (int j = 0; j < k; ++j) if (now[j].p == held[i].p) { RqSetDuePod(held[i].p, held[i].due); break; }
}
/* this update's hold (raidcamprec.h RcDrainHold): kHoldAll while the records are not in (at most kRqHoldMaxMs, the clock reset once they
   are in - review fold L2), kHoldTracked while the world-server link is down (review fold M2: a writer that cannot be judged does not
   start beside an adopter), else kHoldNone */
static int RqHoldNow()
{
    if (g_rcOn == 0 || orig_rqQueue == 0) return raidcamprec::kHoldNone;
    const int was = g_rqHoldGaveUp, wasLink = g_rqLinkGaveUp;
    const int mode = raidcamprec::RcDrainHold(coop::MySlotForWire() >= 0 ? 1 : 0, StoreRecordsAllInQuiet() != 0 ? 1 : 0, coop::StoreTownVerLinkUp() ? 1 : 0,
                                              (unsigned int)::GetTickCount(), &g_rqHoldSince, &g_rqHoldGaveUp, &g_rqLinkSince, &g_rqLinkGaveUp, kRqHoldMaxMs);
    if (wasLink == 0 && g_rqLinkGaveUp != 0)
    {   /* re-check fold N2: the same rule as a rolled start with the records not all in (kStGoLater) - start now, judged later */
        static swlogbudget::Gate s_g;
        SW_RATELOG(s_g, "[RAIDREC] link hold released", 0, 0, "[RAIDREC] link-down hold released: the world-server link has been down " + N((long long)(kRqHoldMaxMs / 1000))
                   + " s - this game's queued campaigns start again; each start is written when the link is back and judged then (as a rolled start before the records are in: a refused claim removes the campaign)");
    }
    if (was == 0 && g_rqHoldGaveUp != 0)
        ErrorLog("[RAIDREC] queued campaigns: the world server's records are not all in after " + N((long long)(kRqHoldMaxMs / 1000)) + " s - the waiting lists drain again unheld until they are in (a queued start runs with no record until the records-in check)");
    return mode;
}
/* the engine's war-manager update with the queued-campaign steps around it: the held drain, the 'inside the update' flag (review fold
   L4: set on every main-thread road, so a drain start always meets RqPromoteId), and the sweep after it */
static void RqUpdateAround(void* wm)
{
    RqEnt held[kRqMax]; int nheld = 0;
    const int mode = RqHoldNow();
    if (g_rcOn != 0 && orig_rqQueue != 0) { nheld = RqHoldPod(wm, held, kRqMax, mode); if (nheld > 0) ++g_rqHeldUpdates; }
    g_rrInUpdate = 1;
    orig_rrWarUpdate(wm);
    g_rrInUpdate = 0;
    if (nheld > 0) RqUnholdPod(wm, held, nheld);
    if (g_rcOn != 0 && orig_rqQueue != 0 && coop::MySlotForWire() >= 0) RqSweep(wm, "sweep");   /* the engine's removals, new entries, moved dues */
}
/* ---- the detours ---- */
static long long g_rrOwnStartEvents = 0;   /* T-1590 piece 2 (a): every call of the start (a kind's stamp may have moved) - the own record's write reads the stamps after one */
static void* RcStartDetour(void* wm, void* target, void* kind, void* origin)
{
    ++g_rrOwnStartEvents;
    const int me = coop::MySlotForWire();
    if (g_rcOn == 0 || me < 0 || g_mainThread == 0 || ::GetCurrentThreadId() != g_mainThread || !RaidPtrOk(wm) || !RaidPtrOk(target)) return orig_rcStart(wm, target, kind, origin);
    const std::string fsid = RcFactionSid(RrFactionOfWm(wm));
    char ts[128];
    if (fsid.empty() || TownSidPod(target, ts, 128) == 0 || ts[0] == 0) { ++g_rcUnread; return orig_rcStart(wm, target, kind, origin); }   /* not a town this build reads: the engine's start, no record */
    float tp[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; int th[5] = { 0, 0, 0, 0, 0 }; void* tfac = 0;
    const int tread = BdTownReadPod(target, tp, th, &tfac);
    const int towner = tread != 0 ? RrCampSlot(tfac) : -1;   /* as the record's target owner: the town's faction's player slot */
    const std::string tkey = tread != 0 ? RcTargetKey(ts, towner, tp, th) : std::string();   /* unread: no key, no owner - the record name alone */
    void* qEntry = 0;   /* T-1555 queued campaigns: this start drains this game's tracked waiting entry - claimed under its record's id, which never refuses it */
    const std::string qid = tread != 0 ? RqPromoteId(wm, kind, th, fsid, ts, tkey, towner, &qEntry) : std::string();
    const int recordsIn = (StoreRecordsAllInQuiet() != 0 || !qid.empty()) ? 1 : 0;
    const int d = raidcamprec::RcStartDecide(recordsIn, recordsIn != 0 ? RcHeldLive(fsid, ts, tkey, towner, qid, qid.empty() ? 0 : RcViewOf(qid)) : 0);   /* review fold M1: a promotion is not refused by this game's own records */
    if (d == raidcamprec::kStHeld)
    {
        ++g_rcStartsSkipped;
        static swlogbudget::Gate s_g;
        SW_RATELOG(s_g, "[RAIDREC] refused", LogKeyOf(fsid + "/" + ts), 0, "[RAIDREC] refused start " + fsid + " -> " + std::string(ts) + " key=" + (tkey.empty() ? std::string("none") : tkey) + " owner=" + N((long long)towner) + " - a live raid campaign of these raiders already holds this town - the engine's start skipped");
        return 0;
    }
    void* camp = orig_rcStart(wm, target, kind, origin);
    if (camp == 0 || !RaidPtrOk(camp)) return camp;
    if (d == raidcamprec::kStGoLater)
    {   /* review fold A: started with no record - the records-in check claims it (this war manager's check has not run: it needs the records) */
        ++g_rcStartsLater;
        static swlogbudget::Gate s_g;
        SW_RATELOG(s_g, "[RAIDREC] claim", LogKeyOf(fsid + "/" + ts), 0, "[RAIDREC] claim later " + fsid + " -> " + std::string(ts) + " - started before the world server's records are all in; claimed when they are");
        g_rcLoadDone.erase(wm);   /* the records-in check of this war manager runs (again) once they are in */
        return camp;
    }
    if (!qid.empty())
    {   /* T-1555 queued campaigns: THE PROMOTION - the waiting record becomes the campaign's (phase travel, its number) under the same id */
        g_rqEnt.erase(qEntry);   /* the drain frees the entry after this start (decomp_9ca440:157-158): not an engine removal */
        const raidcamprec::RaidCampRec* v = RcViewOf(qid);
        RcCamp c; c.id = qid; c.wm = wm; c.keyed = 1; c.key = v != 0 ? v->targetKey : tkey;
        g_rcCamp[camp] = c;
        ++g_rqPromotes;
        unsigned int cn = 0; void* k0 = 0; void* tf0 = 0; int ph0 = 0; double a0 = 0.0, b0 = 0.0;
        RcCampRawPod(camp, &cn, &k0, &tf0, &ph0, &a0, &b0);
        static swlogbudget::Gate s_gp;
        RcLog(s_gp, "[RAIDREC] promote", "promote", qid, v, "- the drain started this game's waiting entry: campaign " + N((long long)cn) + " " + fsid + " -> " + std::string(ts) + " - the same record, now the campaign's");
        RcWriteCamp(camp, "promote");
        return camp;
    }
    double now = 0.0;
    unsigned int serial = 0; void* k = 0; void* tf = 0; int ph = 0; double a = 0.0, b = 0.0;
    if (RrNowPod(&now) != 1 || RcCampRawPod(camp, &serial, &k, &tf, &ph, &a, &b) != 1) { ++g_rcUnread; return camp; }
    const std::string id = raidcamprec::MakeRaidCampId(me, serial, raidcamprec::RcDRaw(now), fsid);
    if (id.empty()) { ++g_rcUnread; return camp; }
    RcCamp c; c.id = id; c.wm = wm;
    if (tread != 0) { c.keyed = 1; c.key = tkey; }   /* the claim writes the key the busy test used */
    g_rcCamp[camp] = c;
    ++g_rcClaims;
    RcWriteCamp(camp, "claim");
    return camp;
}
static void RcUpdateDetour(void* camp)
{
    std::map<void*, RcCamp>::const_iterator c = (g_rcOn != 0 && g_mainThread != 0 && ::GetCurrentThreadId() == g_mainThread) ? g_rcCamp.find(camp) : g_rcCamp.end();
    if (c == g_rcCamp.end()) { orig_rcUpdate(camp); return; }
    unsigned int s = 0; void* k = 0; void* tf = 0; int before = -1, after = -1; double a = 0.0, b = 0.0;
    RcCampRawPod(camp, &s, &k, &tf, &before, &a, &b);
    orig_rcUpdate(camp);
    if (g_rcCamp.find(camp) == g_rcCamp.end()) return;   /* removed in the update (its removal wrote it over) */
    if (RcCampRawPod(camp, &s, &k, &tf, &after, &a, &b) == 1 && after != before) RcWriteCamp(camp, "phase");
}
static void RcRemoveDetour(void* wm, void* camp)
{
    if (g_rcOn != 0 && g_mainThread != 0 && ::GetCurrentThreadId() == g_mainThread && g_rcCamp.find(camp) != g_rcCamp.end())
    {
        RcWriteCamp(camp, "over", raidcamprec::kPhOver);
        g_rcCamp.erase(camp);
        for (std::map<std::string, void*>::iterator p = g_rcPend.begin(); p != g_rcPend.end(); ) { if (p->second == camp) { g_rcPend.erase(p++); ++g_rcPendDropped; } else ++p; }   /* T-1578 (design d): its waiting squads go with it */
    }
    orig_rcRemove(wm, camp);
}
static void RcJoinDetour(void* camp, void* platoon, char lead)
{
    orig_rcJoin(camp, platoon, lead);
    if (g_rcOn != 0 && g_mainThread != 0 && ::GetCurrentThreadId() == g_mainThread && g_rcCamp.find(camp) != g_rcCamp.end()) RcWriteCamp(camp, "join");
}
static void RcDropDetour(void* camp, void* platoon)
{
    orig_rcDrop(camp, platoon);
    if (g_rcOn != 0 && g_mainThread != 0 && ::GetCurrentThreadId() == g_mainThread && g_rcCamp.find(camp) != g_rcCamp.end()) RcWriteCamp(camp, "take-out");
}
/* ==== T-1578 (design d; owner 2091 / 2078 / 2074: the world server wins) - THE REBUILD: a running raid of this game's record that the
   loaded save does not hold is made again here from the record, by the engine's own raid-campaign LOAD steps (decomp_9c8ef0:105-173,
   decomp_9c4cb0:63-71), in the same order:
     1. the kind: the raiders' war manager's own kind of the record's kind sid (its kinds list +0xD8 / +0xE0, the kind's faction +0x08
        the raiders') - the load looks up or makes it through 0x9C83B0; here only an existing kind is used (none = not rebuilt);
     2. the war manager's counter +0x08 raised to at least the number + 1 (:148-150) - the RECORD'S number is used, never a new one, so
        the next load's match by number (RcLoadCheck) finds this record again;
     3. the kind's maker vt+0x18 (1.0.65 0x9D5710) with the number, the target town's faction, the target town's handle (+0x58) and the
        home town's handle (+0x58) (:137-157) - the home town is the record's home key; a record with none (written before T-1578) takes
        the engine's own start-town pick (RaidCampaignOrigin, refused when that town has given up - vt+0x288 - as store.cpp
        CampOriginPod does); the target faction is the record's targetFaction when it has one (the load's 'enemy c', :152-157), else
        the target town's; both times +0x18 / +0x20 are then written with now - the maker's own stamp of now (the constructor stamps
        +0x18 / +0x20, disassembly 0x9D39EB-0x9D3A04, raidsquad.h) - as decomp_9c4cb0:68-70 writes both;
     4. appended to the war manager's list +0x68 (grown by RaidWarListGrow as the load grows it, :165-170);
     5. the phase +0xC0 = the record's, with the load's rule: assault comes back as over unless the kind's flag +0x110 (raidcamprec.h
        RcReloadPhase) - an over campaign is then removed by the engine's own update and its record written over, as one-player play's
        load ends it; the bytes +0x3C ('rd c') / +0x3D ('trig c') are LEFT AT THE MAKER'S START VALUE 0 - the record carries neither (a
        field for them is a format change and a protocol bump, not made). What 0 changes (Read, 1.0.65): +0x3C 'reached the target' is
        read by the 'defeated' handler's follow-up decision (decomp_9cb050:218-221) - at 0 a rebuilt raid that had reached its target
        before the reload takes the not-reached branch when defeated, so its follow-up raid is the one a raid beaten on the way gets;
        +0x3D 'follow-up already requested' is read by the campaign queue on a redirected request (decomp_9c8540:95-100: a running
        campaign at 1 refuses it, at 0 it lets it through and sets 1) - at 0 a rebuilt raid lets one more such request through even
        when the lost campaign had already made one;
     6. the campaign's routine vt+0x08 (:172);
     7. each squad of the record found in this game (asleep or awake, in the raiders' faction) joined through the engine's join ALONE
        (0x9C3850 - it fills the squad -> campaign map, the leader, the list +0xC8, the strength +0x38 and runs vt+0x08 itself; the
        load's own map and list lines are not done beside it), the record's first squad (the leader) with the lead flag - or, when that
        one is not here, the first squad that is; squads not here yet wait in g_rcPend and join when they are found (RcPendJoin).
   The campaign is then this game's under the record's id (g_rcCamp) and its state is written. MAIN THREAD (RcLoadCheck). */
static unsigned long long kRcListGrowRva = 0; static coop::AddrReg kRcListGrowRva_reg("RaidWarListGrow", &kRcListGrowRva, coop::kAddrUseCallOnly);   /* the same row store.cpp registers (1.0.65 0x9CDC80 / 1.0.68 0x9CEB50) */
static unsigned long long kRcOriginRva = 0; static coop::AddrReg kRcOriginRva_reg("RaidCampaignOrigin", &kRcOriginRva, coop::kAddrUseCallOnly);   /* the same row store.cpp registers (1.0.65 0x9C2E00 / 1.0.68 0x9C3CD0) */
typedef void* (*RcMakeFn)(void* kind, int number, void* targetFaction, const void* targetHand, const void* homeHand);
typedef void (*RcGrowFn)(void* list, unsigned int n);
typedef void (*RcCampCallFn)(void* camp);
typedef void (*RcCampDeleteFn)(void* camp, int flags);
typedef void* (*RcOriginFn)(void* wm, const float* spot);
static const size_t kRcWarKindsN = 0xD8, kRcWarKindsArr = 0xE0, kRcKindFaction = 0x08, kRcKindKeepsAssault = 0x110, kRcTownHand = 0x58;
static const size_t kRcWarListOff = 0x68, kRcWarListCount = 0x70, kRcWarListRoom = 0x74, kRcWarListItems = 0x78;
static int RcKindsPod(void* wm, void** out, int cap)
{
    __try
    {
        const int n = *(const int*)((const char*)wm + kRcWarKindsN);
        void* const* a = *(void* const* const*)((const char*)wm + kRcWarKindsArr);
        if (n <= 0 || n > 256 || !RaidPtrOk(a)) return 0;
        int k = 0;
        for (int i = 0; i < n && k < cap; ++i) if (RaidPtrOk(a[i])) out[k++] = a[i];
        return k;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void* RcKindFactionPod(void* kind) { __try { return *(void* const*)((const char*)kind + kRcKindFaction); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
/* the raiders' own kind of sid ks in war manager wm; 0 = none */
static void* RcKindOf(void* wm, void* faction, const std::string& ks)
{
    void* kinds[256];
    const int n = RcKindsPod(wm, kinds, 256);
    for (int i = 0; i < n; ++i)
    {
        char b[128];
        if (RrGdSidPod(kinds[i], kRaidKindDataOff, b, 128) == 1 && ks == b && RcKindFactionPod(kinds[i]) == faction) return kinds[i];
    }
    return 0;
}
typedef char (*RcObjBoolFn)(void* obj);
static void* RcOriginPod(void* wm, const float* spot)   /* review fold 7: a town that has given up (vt+0x288) is no start town, as CampOriginPod */
{
    __try
    {
        void* o = kRcOriginRva != 0 ? ((RcOriginFn)(uintptr_t)AddrAbs(kRcOriginRva))(wm, spot) : 0;
        if (!RaidPtrOk(o)) return 0;
        return ((RcObjBoolFn)(*(const uintptr_t* const*)o)[0x288 / 8])(o) != 0 ? 0 : o;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static void* RcFactionOfSid(const std::string& sid)   /* the faction of a string id (the directory walked); 0 = none */
{
    if (sid.empty()) return 0;
    std::vector<void*> fs(4096);
    const int n = RqFactionsPod(&fs[0], (int)fs.size());
    for (int i = 0; i < n; ++i) if (RcFactionSid(fs[i]) == sid) return fs[i];
    return 0;
}
/* steps 2-6 above. 1 made (*out), 0 the maker made none, -2 the list had no room (the campaign deleted), -1 fault; *phaseOut the phase set */
static int RcRemakePod(void* wm, void* kind, unsigned int number, void* tfac, void* target, void* home, int phase, void** out, int* phaseOut)
{
    __try
    {
        char* w = (char*)wm;
        if (*(int*)(w + kRcWarCounterOff) <= (int)number) *(int*)(w + kRcWarCounterOff) = (int)number + 1;
        void* c = ((RcMakeFn)(*(const uintptr_t* const*)kind)[0x18 / 8])(kind, (int)number, tfac, (const char*)target + kRcTownHand, (const char*)home + kRcTownHand);
        if (!RaidPtrOk(c)) return 0;
        unsigned int* count = (unsigned int*)(w + kRcWarListCount);
        unsigned int* room = (unsigned int*)(w + kRcWarListRoom);
        if (*room <= *count) ((RcGrowFn)(uintptr_t)AddrAbs(kRcListGrowRva))(w + kRcWarListOff, *room * 2);
        if (*room <= *count) { ((RcCampDeleteFn)(*(const uintptr_t* const*)c)[0])(c, 1); return -2; }
        (*(void***)(w + kRcWarListItems))[*count] = c;
        *count = *count + 1;
        *out = c;   /* listed: a fault after this is removed by the caller (review fold 3) */
        const int ph = raidcamprec::RcReloadPhase(phase, *(const char*)((const char*)kind + kRcKindKeepsAssault) != 0 ? 1 : 0);
        *(int*)((char*)c + kRrCampPhaseOff) = ph;
        const double now = *(const double*)((const char*)c + kRrCampT18);   /* review fold 4: the maker's stamp of now, written into both */
        *(double*)((char*)c + kRrCampT18) = now; *(double*)((char*)c + kRrCampT20) = now;
        ((RcCampCallFn)(*(const uintptr_t* const*)c)[0x08 / 8])(c);
        *phaseOut = ph;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* 1 = the campaign's join slot vt+0x70 is the engine's join (through its E9 jump stub) - a raid campaign class this code joins */
static int RcSlotIsJoinPod(void* camp)
{
    const uintptr_t j = kRcJoinRva != 0 ? (uintptr_t)AddrAbs(kRcJoinRva) : 0;
    __try
    {
        uintptr_t t = (*(const uintptr_t* const*)camp)[0x70 / 8];
        const unsigned char* q = (const unsigned char*)t;
        if (RaidPtrOk(q) && q[0] == 0xE9) { int rel = 0; std::memcpy(&rel, q + 1, 4); t = t + 5 + (intptr_t)rel; }
        return (j != 0 && t == j) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static int RcJoinPod(void* camp, void* platoon, char lead) { __try { orig_rcJoin(camp, platoon, lead); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
static void* RcSquadHere(void* faction, const std::string& wid)
{
    if (!RaidPtrOk(faction) || wid.empty()) return 0;
    void* p = FindAwakePlatoon((::Faction*)faction, wid);
    return p != 0 ? p : FindSleepingPlatoon((::Faction*)faction, wid);
}
/* a waiting squad of a rebuilt campaign joined now (found here: its wake or the sweep). 1 joined, 0 not (left waiting: the join slot
   not the engine's, or the join faulted), -1 dropped (its campaign no longer this game's or not listed) */
static int RcPendJoin(const std::string& wid, void* platoon)
{
    std::map<std::string, void*>::iterator it = g_rcPend.find(wid);
    if (it == g_rcPend.end()) return 0;
    void* camp = it->second;
    std::map<void*, RcCamp>::const_iterator c = g_rcCamp.find(camp);
    if (c == g_rcCamp.end() || RcListed(c->second.wm, camp) == 0) { g_rcPend.erase(it); ++g_rcPendDropped; return -1; }
    if (RcSlotIsJoinPod(camp) != 1 || RcJoinPod(camp, platoon, 0) != 1) return 0;
    g_rcPend.erase(it);
    ++g_rcPendJoined;
    RcWriteCamp(camp, "rebuilt: a squad joined");
    return 1;
}
/* the record rebuilt in war manager wm (steps 1-7). 1 rebuilt; 2 put off (none of its squads here yet, waitedMs of running under the
   limit - RcDeferDecide); 0 not - *why says which close case (raidcamprec.h RcReloadDecide / RcDeferDecide, or the made campaign
   removed: its join slot not the engine's, no squad joined, or a fault) */
static void RcRemovePod(void* wm, void* camp) { __try { orig_rcRemove(wm, camp); } __except (EXCEPTION_EXECUTE_HANDLER) {} }   /* re-check fold 3: the engine's removal under a fault guard */
/* wakeP / wakeId (re-check fold 2): the squad waking now (RaidRecWakeJoin) - used for its own id, never looked up again (a second
   sleeping copy of that id must not join in its place); 0 / "" otherwise */
static int RcRebuild(void* wm, const std::string& id, const raidcamprec::RaidCampRec& v, unsigned int waitedMs, void* wakeP, const std::string& wakeId, std::string* why)
{
    int st = -1; unsigned int sn = 0; unsigned long long raw = 0; std::string f; unsigned int no = 0;
    const int haveNo = (raidcamprec::RaidCampIdParse(id, &st, &sn, &raw, &f) != 0 && raidcamprec::RcCampNoOf(sn, &v, &no) != 0 && (raidcamprec::RcIsQueueSerial(sn) == 0 || no != 0)) ? 1 : 0;
    int inUse = 0;
    RrWar w; std::memset(&w, 0, sizeof(w));
    if (haveNo != 0 && RrWarReadPod(wm, &w) == 1)
        for (int i = 0; i < w.n && inUse == 0; ++i)
        {
            unsigned int s = 0; void* k = 0; void* tf = 0; int ph = 0; double a = 0.0, b = 0.0;
            if (RcCampRawPod(w.camps[i], &s, &k, &tf, &ph, &a, &b) == 1 && s == no) inUse = 1;
        }
    void* faction = RrFactionOfWm(wm);
    void* kind = RaidPtrOk(faction) ? RcKindOf(wm, faction, v.kind) : 0;
    void* target = RqTownOfKey(v.targetKey, v.target, v.tx, v.tz);
    float tp[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; int th[5] = { 0, 0, 0, 0, 0 }; void* tfac = 0;
    const int tread = target != 0 ? BdTownReadPod(target, tp, th, &tfac) : 0;
    { void* rf = RcFactionOfSid(v.targetFaction); if (rf != 0) tfac = rf; }   /* review fold 7: the record's target faction when it has one */
    void* home = !v.homeKey.empty() ? RqTownOfKey(v.homeKey, std::string(), 0.0f, 0.0f) : 0;
    const char* homeFrom = "the record's home key";
    if (home == 0 && target != 0 && RcPosPod(target, tp) == 1) { home = RcOriginPod(wm, tp); homeFrom = v.homeKey.empty() ? "the engine's start-town pick (the record has no home key)" : "the engine's start-town pick (the record's home town not found)"; }
    const int parts = (kind != 0 && tread != 0 && RaidPtrOk(home) && kRcListGrowRva != 0 && orig_rcJoin != 0) ? 1 : 0;
    const int d = raidcamprec::RcReloadDecide(1, 1, 1, 0, haveNo, inUse, parts);
    if (d != raidcamprec::kRlRebuild)
    {
        *why = haveNo == 0 ? "no campaign number known" : inUse != 0 ? "a campaign numbered " + N((long long)no) + " is in the war manager already"
             : kind == 0 ? "the raiders' kind '" + v.kind + "' not found here" : tread == 0 ? "the target town not found here" : !RaidPtrOk(home) ? std::string("no home town found") : std::string("the engine's rows not resolved");
        return 0;
    }
    int anyHere = 0;   /* review fold 1: made only once one of its squads is here (an empty campaign is ended by the engine's next update) */
    for (size_t i = 0; i < v.squads.size() && anyHere == 0; ++i) if ((wakeP != 0 && v.squads[i] == wakeId) || RcSquadHere(faction, v.squads[i]) != 0) anyHere = 1;
    const int df = raidcamprec::RcDeferDecide(anyHere, waitedMs, raidcamprec::kRcDeferMs);
    if (df == raidcamprec::kDfWait) return 2;
    if (df == raidcamprec::kDfClose) { *why = "none of its squads came into this game within " + N((long long)(raidcamprec::kRcDeferMs / 1000u)) + " s of running after the load check"; return 0; }
    void* camp = 0; int ph = -1;
    const int mk = RcRemakePod(wm, kind, no, tfac, target, home, v.phase, &camp, &ph);
    if (mk != 1)
    {
        if (mk == -1 && camp != 0 && orig_rcRemove != 0 && RcListed(wm, camp) != 0) RcRemovePod(wm, camp);   /* review fold 3: a fault after the add - removed */
        *why = mk == 0 ? "the kind's maker made none" : mk == -2 ? "the war manager's list had no room (deleted)" : "a fault in the rebuild (removed)";
        return 0;
    }
    int joined = 0;
    std::vector<std::string> waiting;
    const int slotOk = RcSlotIsJoinPod(camp);
    for (size_t i = 0; i < v.squads.size() && slotOk != 0; ++i)
    {
        void* p = (wakeP != 0 && v.squads[i] == wakeId) ? wakeP : RcSquadHere(faction, v.squads[i]);
        if (p != 0 && RcJoinPod(camp, p, joined == 0 ? 1 : 0) == 1) { ++joined; continue; }
        waiting.push_back(v.squads[i]);
    }
    if (slotOk == 0 || joined == 0)
    {   /* review fold 2: never an empty campaign - removed through the engine's own removal, the record closed */
        if (orig_rcRemove != 0 && RcListed(wm, camp) != 0) RcRemovePod(wm, camp);
        *why = slotOk == 0 ? "the made campaign's join slot is not the engine's join (removed)" : "no squad joined the made campaign (removed)";
        return 0;
    }
    RcCamp c; c.id = id; c.wm = wm; c.keyed = 1; c.key = v.targetKey; c.rebuilt = 1;   /* its writes carry the rebuilt mark: every later load matches it by its number, whatever the clock */
    g_rcCamp[camp] = c;
    for (size_t i = 0; i < waiting.size(); ++i) g_rcPend[waiting[i]] = camp;
    const int pending = (int)waiting.size();
    ++g_rcRebuilt; g_rcRebuildJoined += joined; g_rcRebuildPending += pending;
    static swlogbudget::Gate s_g;
    RcLog(s_g, "[RAIDREC] rebuilt", "rebuilt", id, &v, "- a running raid the loaded save did not hold, made again from the world server's record: number " + N((long long)no) + ", phase " + N((long long)v.phase) + " -> "
          + N((long long)ph) + ", squads joined " + N((long long)joined) + " / waiting " + N((long long)pending) + " of " + N((long long)v.squads.size())
          + ", home town from " + homeFrom + (waitedMs != 0 ? ", after " + N((long long)(waitedMs / 1000u)) + " s waiting for a squad" : std::string()));
    RcWriteCamp(camp, "rebuilt");
    return 1;
}
/* review fold 1: a put-off record closed when it cannot be rebuilt (phase over, sent) */
static void RcCloseUnbuilt(const std::string& id, const raidcamprec::RaidCampRec& keep, const std::string& why)
{
    raidcamprec::RaidCampRec r = keep; r.phase = raidcamprec::kPhOver;
    raidcamprec::RcQueue(&g_rcRec[id].k, r);
    ++g_rcClosedLost; ++g_rcRebuildClosed;
    static swlogbudget::Gate s_g;
    RcLog(s_g, "[RAIDREC] closed", "write", id, &r, "- closed at load, not rebuilt: " + why);
    RcPump(id);
}
struct RcDefer { void* wm; unsigned int waitedMs; RcDefer() : wm(0), waitedMs(0) {} };
static std::map<std::string, RcDefer> g_rcDefer;   /* review fold 1, MAIN THREAD: records put off at the load check (no squad here yet) -> their war manager, running time waited */
static long long g_rcRebuildDeferred = 0;
/* one put-off record tried again (addMs: running time since the last try - 1000 from the once-a-second step, 0 from a wake) */
static void RcDeferTry(const std::string& id, unsigned int addMs, void* wakeP, const std::string& wakeId)
{
    std::map<std::string, RcDefer>::iterator d = g_rcDefer.find(id);
    if (d == g_rcDefer.end()) return;
    int running = 0;
    for (std::map<void*, RcCamp>::const_iterator c = g_rcCamp.begin(); c != g_rcCamp.end() && running == 0; ++c) if (c->second.id == id) running = 1;
    if (raidcamprec::RcDeferAtStep(running) == raidcamprec::kDsDrop) { g_rcDefer.erase(d); return; }   /* re-check fold 1: made since - never tried again */
    d->second.waitedMs += addMs;
    std::map<std::string, RcRow>::iterator r = g_rcRec.find(id);
    const raidcamprec::RaidCampRec* v = r != g_rcRec.end() ? raidcamprec::RcView(r->second.k) : 0;
    if (v == 0 || raidcamprec::RcLive(*v) == 0 || v->writerSlot != coop::MySlotForWire()) { g_rcDefer.erase(d); return; }   /* over, or another game's now: nothing to make */
    const raidcamprec::RaidCampRec keep = *v;
    const RcDefer was = d->second;
    std::string why;
    const int rb = RcRebuild(was.wm, id, keep, was.waitedMs, wakeP, wakeId, &why);
    if (rb == 2) return;
    g_rcDefer.erase(id);
    if (rb == 0) RcCloseUnbuilt(id, keep, why);
}
static void RcDeferSweep()
{
    std::vector<std::string> ids;
    for (std::map<std::string, RcDefer>::const_iterator it = g_rcDefer.begin(); it != g_rcDefer.end(); ++it) ids.push_back(it->first);
    for (size_t i = 0; i < ids.size(); ++i) RcDeferTry(ids[i], 1000u, 0, std::string());
}
/* the waiting squads found here since (once a second, RcStep) - joined, or dropped with their campaign */
static void RcPendSweep()
{
    if (g_rcPend.empty()) return;
    std::vector<std::pair<std::string, void*> > found;
    std::vector<std::string> gone;
    for (std::map<std::string, void*>::const_iterator it = g_rcPend.begin(); it != g_rcPend.end(); ++it)
    {
        std::map<void*, RcCamp>::const_iterator c = g_rcCamp.find(it->second);
        if (c == g_rcCamp.end()) { gone.push_back(it->first); continue; }
        void* p = RcSquadHere(RrFactionOfWm(c->second.wm), it->first);
        if (p != 0) found.push_back(std::make_pair(it->first, p));
    }
    for (size_t i = 0; i < gone.size(); ++i) { g_rcPend.erase(gone[i]); ++g_rcPendDropped; }
    for (size_t i = 0; i < found.size(); ++i) RcPendJoin(found[i].first, found[i].second);
}
/* ---- THE LOAD CHECK (step 5) - once per war manager per world, once the records are in, before the engine's update ---- */
static void RcLoadCheck(void* wm, const RrWar& w)
{
    const int me = coop::MySlotForWire();
    if (g_rcOn == 0 || me < 0 || g_rcLoadDone.find(wm) != g_rcLoadDone.end() || StoreRecordsAllInQuiet() == 0) return;
    const std::string fsid = RcFactionSid(RrFactionOfWm(wm));
    unsigned int counter = 0;
    double clock = 0.0;
    if (fsid.empty() || RcWarCounterPod(wm, &counter) != 1 || RrNowPod(&clock) != 1) return;
    g_rcLoadDone[wm] = 1;
    std::map<std::string, int> matched;
    for (std::map<void*, RcCamp>::const_iterator c = g_rcCamp.begin(); c != g_rcCamp.end(); ++c) if (c->second.wm == wm) matched[c->second.id] = 1;   /* running here already (a check run again after a link): never closed */
    for (int i = 0; i < w.n; ++i)
    {
        void* camp = w.camps[i];
        if (!RaidPtrOk(camp) || g_rcCamp.find(camp) != g_rcCamp.end() || coop::StoreRaidCampBorrowed(camp) != 0) continue;
        unsigned int serial = 0; void* k = 0; void* tf = 0; int ph = 0; double a = 0.0, b = 0.0;
        if (RcCampRawPod(camp, &serial, &k, &tf, &ph, &a, &b) != 1) continue;
        std::string best; unsigned long long bestRaw = 0;   /* this game's record of (faction, number): the latest start hour at or before the clock (fold C) */
        std::string bestRb; unsigned long long bestRbRaw = 0;   /* T-1578 (design d): else the latest REBUILT record of it, whatever the clock (raidcamprec.h RcLoadCandidate) */
        for (std::map<std::string, RcRow>::const_iterator it = g_rcRec.begin(); it != g_rcRec.end(); ++it)
        {
            int st = -1; unsigned int sn = 0; unsigned long long raw = 0; std::string f;
            if (raidcamprec::RaidCampIdParse(it->first, &st, &sn, &raw, &f) == 0 || f != fsid) continue;
            const raidcamprec::RaidCampRec* rv = raidcamprec::RcView(it->second.k);
            unsigned int no = 0;   /* T-1555 queued campaigns: a promoted queue record carries the campaign's number (campSerial) and may be adopted (its writer, not its starter, is this game) */
            if (raidcamprec::RcCampNoOf(sn, rv, &no) == 0 || no != serial) continue;
            if (raidcamprec::RcIsQueueSerial(sn) != 0 ? (rv == 0 || rv->writerSlot != me) : st != me) continue;
            const int cand = raidcamprec::RcLoadCandidate(rv != 0 ? raidcamprec::RcRebuilt(*rv) : 0, raidcamprec::RcRawD(raw), clock);
            if (cand == 1 && (bestRb.empty() || raidcamprec::RcRawD(raw) > raidcamprec::RcRawD(bestRbRaw))) { bestRb = it->first; bestRbRaw = raw; }
            if (cand != 2) continue;   /* started after the loaded clock and not rebuilt: dead before a crash */
            if (best.empty() || raidcamprec::RcRawD(raw) > raidcamprec::RcRawD(bestRaw)) { best = it->first; bestRaw = raw; }
        }
        if (best.empty()) best = bestRb;   /* T-1578 (design d): a rebuilt raid saved before this game's clock reached its start - its own record */
        const raidcamprec::RaidCampRec* v = best.empty() ? 0 : RcViewOf(best);
        const int d = raidcamprec::RcLoadDecide(v != 0 ? 1 : 0, v != 0 ? raidcamprec::RcLive(*v) : 0, (v != 0 && v->writerSlot == me) ? 1 : 0);
        if (d == raidcamprec::kLdHold)
        {
            ++g_rcHeld;
            matched[best] = 1;
            static swlogbudget::Gate s_g;
            RcLog(s_g, "[RAIDREC] held", "held", best, v, std::string("- a campaign of the save that the world server marks ") + (raidcamprec::RcLive(*v) == 0 ? "over" : "written by another game"));
            if (orig_rcRemove != 0 && RcListed(wm, camp) != 0) { orig_rcRemove(wm, camp); ++g_rcRemoved; }
            continue;
        }
        const std::string id = d == raidcamprec::kLdKeep ? best : raidcamprec::MakeRaidCampId(me, serial, raidcamprec::RcDRaw(clock), fsid);
        if (id.empty()) continue;
        matched[id] = 1;
        RcCamp c; c.id = id; c.wm = wm;
        g_rcCamp[camp] = c;
        ++g_rcAdopted;
        RcWriteCamp(camp, d == raidcamprec::kLdKeep ? "load keep" : "claim (a campaign of the save with no record)");
    }
    /* T-1578 (design d): this game's live records of these raiders whose campaign the loaded save does not hold (made after that save -
       before or after its clock - or ended without its write): the save is behind, the world server's running raid stands - REBUILT
       here from the record (RcRebuild); closed (phase over, sent) only when the rebuild cannot be made (raidcamprec.h RcReloadDecide; the
       line names the case). A record already over is never rebuilt. */
    for (std::map<std::string, RcRow>::iterator it = g_rcRec.begin(); it != g_rcRec.end(); ++it)
    {
        const raidcamprec::RaidCampRec* v = raidcamprec::RcView(it->second.k);
        const int mineStarted = (v != 0 && (v->starterSlot == me || (raidcamprec::RcIsQueueSerial(v->serial) != 0 && v->writerSlot == me))) ? 1 : 0;   /* T-1555 queued campaigns: an adopted, promoted record is this game's */
        if (v == 0 || v->faction != fsid || raidcamprec::RcCloseAtLoad(raidcamprec::RcLive(*v), mineStarted, v->writerSlot == me ? 1 : 0, matched.find(it->first) != matched.end() ? 1 : 0) == 0) continue;
        if (raidcamprec::RcDeferAtLoadCheck(g_rcDefer.find(it->first) != g_rcDefer.end() ? 1 : 0) == raidcamprec::kDsSkip) continue;   /* re-check fold 1: put off already - its wait goes on */
        const raidcamprec::RaidCampRec keep = *v;
        const int dead = raidcamprec::RcStartedByClock(raidcamprec::RcRawD(keep.startRaw), clock) == 0 ? 1 : 0;
        const int lost = raidcamprec::RcLostAtLoad(1, 1, 1, raidcamprec::RcIsQueueSerial(keep.serial) != 0 ? (keep.campSerial & ~raidcamprec::kRcRebuiltBit) : keep.serial, counter);   /* review fold 5: the rebuilt mark is not the number */
        std::string why;
        const int rb = RcRebuild(wm, it->first, keep, 0u, 0, std::string(), &why);
        if (rb == 1) { matched[it->first] = 1; continue; }
        if (rb == 2)
        {   /* review fold 1: none of its squads here yet - made when one is (RcDeferTry), closed after kRcDeferMs of running */
            RcDefer df; df.wm = wm; g_rcDefer[it->first] = df; ++g_rcRebuildDeferred; matched[it->first] = 1;
            static swlogbudget::Gate s_gd;
            RcLog(s_gd, "[RAIDREC] rebuilt", "rebuild put off", it->first, &keep, "- none of its " + N((long long)keep.squads.size()) + " squads is in this game yet: made when one is, closed after " + N((long long)(raidcamprec::kRcDeferMs / 1000u)) + " s of running");
            continue;
        }
        RcCloseUnbuilt(it->first, keep, why + " (" + (dead != 0 ? "started after the loaded clock " + RrH(clock) : lost != 0 ? std::string("made after the loaded save") : std::string("the save does not hold its campaign")) + ")");
    }
    RqLoadCheck(wm, fsid);   /* T-1555 queued campaigns: the waiting list's part */
}
/* T-1555 re-check fold: 1 = slot's game is connected (on this link's PLAYERS roster at any stage) or not known (no roster) - a
   stand-in close is sent only on a known absence; the world server checks again (its own connections) */
static int RcStarterPresent(int slot)
{
    if (coop::StoreRosterSlotInWorld(slot) < 0) return 1;
    return coop::StoreRosterOpOf(slot) >= 0 ? 1 : 0;
}
/* ---- once a second on the war-manager update: unanswered writes, unsent writes, and the stand-in close (T-1555 re-check fold: a
   stand-in record of this game's player's base whose starter's game is not connected is closed here - tried again each minute while
   the world server refuses it) ---- */
static void RcStep()
{
    const DWORD t = ::GetTickCount();
    const int me = coop::MySlotForWire();
    if (g_rcOn == 0 || me < 0 || t - g_rcStepAt < 1000) return;
    g_rcStepAt = t;
    RcDeferSweep();   /* T-1578 review fold 1: a put-off rebuild made once one of its squads is here */
    RcPendSweep();   /* T-1578 (design d): a rebuilt campaign's squads found here since its rebuild join it */
    RqAdoptStep(t);   /* T-1555 queued campaigns: a waiting record whose writer is away */
    const int allIn = StoreRecordsAllInQuiet() != 0 ? 1 : 0;
    for (std::map<std::string, RcRow>::iterator it = g_rcRec.begin(); it != g_rcRec.end(); ++it)
    {
        raidcamprec::RcKeep& k = it->second.k;
        if (raidcamprec::RcInFlightTimedOut(k, RrNowMs()) != 0) raidcamprec::RcGiveUpInFlight(&k);
        if (k.pending != 0) { RcPump(it->first); continue; }
        const raidcamprec::RaidCampRec* v = k.inflight == 0 ? raidcamprec::RcView(k) : 0;
        if (allIn == 0 || v == 0 || raidcamprec::RcLive(*v) == 0 || v->targetOwner != me || raidcamprec::RcRunnerSlot(*v) == me || (it->second.closeTried != 0 && t - it->second.closeAt < 60000)) continue;   /* review fold L3: the runner (an adopter's writer) */   /* T-1555 queued campaigns: closeTried / closeAt also pace adoption - a live record only here */
        raidcamprec::RaidCampRec r;
        if (raidcamprec::RcOwnerCloseWrite(*v, me, RcStarterPresent(raidcamprec::RcRunnerSlot(*v)), &r) == 0) continue;
        it->second.closeTried = 1; it->second.closeAt = t;
        raidcamprec::RcQueue(&k, r);
        ++g_rcOwnerCloses;
        static swlogbudget::Gate s_g;
        SW_RATELOG(s_g, "[RAIDREC] closed", LogKeyOf(it->first), 0, "[RAIDREC] closed stand-in " + it->first + " by target owner (starter absent) - starter slot " + N((long long)v->starterSlot)
                   + ", this game slot " + N((long long)me) + ", " + v->faction + " -> " + v->target + "; the world server judges it (refused while the starter is connected)");
        RcPump(it->first);
    }
}
std::string RaidCampStatus()
{
    return " raidCamp[on,records,running,claims,startsSkipped,startsLater,writes,notSent,refused,removed,held,adopted,closedLost,arrived,bad,unread,ownerCloses,"
           "waiting,waitWrites,queueRefused,promoted,engineClosed,reAdded,reAddFailed,localDropped,waitAdopted,waitUnread,dueMoved,heldUpdates,leaked,rebuilt,rebuildClosed,rebuildJoined,rebuildWaiting,waitJoined,waitDropped,rebuildPutOff]=" + N((long long)g_rcOn) + "," + N((long long)g_rcRec.size())
           + "," + N((long long)g_rcCamp.size()) + "," + N(g_rcClaims) + "," + N(g_rcStartsSkipped) + "," + N(g_rcStartsLater) + "," + N(g_rcWrites) + "," + N(g_rcNotSent) + "," + N(g_rcRefusedN) + "," + N(g_rcRemoved)
           + "," + N(g_rcHeld) + "," + N(g_rcAdopted) + "," + N(g_rcClosedLost) + "," + N(g_rcArrived) + "," + N(g_rcBad) + "," + N(g_rcUnread) + "," + N(g_rcOwnerCloses)
           + "," + N((long long)g_rqEnt.size()) + "," + N(g_rqWaitWrites) + "," + N(g_rqRefused) + "," + N(g_rqPromotes) + "," + N(g_rqEngineClosed) + "," + N(g_rqReAdded) + "," + N(g_rqReAddFailed)
           + "," + N(g_rqDropped) + "," + N(g_rqAdopted) + "," + N(g_rqUnread) + "," + N(g_rqDueMoved) + "," + N(g_rqHeldUpdates) + "," + N(g_rqLeaked)
           + "," + N(g_rcRebuilt) + "," + N(g_rcRebuildClosed) + "," + N(g_rcRebuildJoined) + "," + N(g_rcRebuildPending) + "," + N(g_rcPendJoined) + "," + N(g_rcPendDropped) + "," + N(g_rcRebuildDeferred);   /* T-1578 (design d) */
}
/* T-1578 (design d): store.cpp detour_activate, MAIN THREAD, before the squad's wake - a squad a rebuilt campaign waits for joins it
   first (as the engine's start joins its new squads before they wake), so the woken squad is never a raid squad with no campaign */
void RaidRecWakeJoin(void* platoon)
{
    if ((g_rcPend.empty() && g_rcDefer.empty()) || g_mainThread == 0 || ::GetCurrentThreadId() != g_mainThread || !RaidPtrOk(platoon)) return;
    const std::string wid = coop::StoreWorldIdOf(platoon);
    if (wid.empty()) return;
    std::vector<std::string> ids;   /* review fold 1: a put-off rebuild one of whose squads wakes is made now, before the wake */
    for (std::map<std::string, RcDefer>::const_iterator d = g_rcDefer.begin(); d != g_rcDefer.end(); ++d)
    {
        const raidcamprec::RaidCampRec* v = RcViewOf(d->first);
        for (size_t i = 0; v != 0 && i < v->squads.size(); ++i) if (v->squads[i] == wid) { ids.push_back(d->first); break; }
    }
    for (size_t i = 0; i < ids.size(); ++i) RcDeferTry(ids[i], 0u, platoon, wid);   /* re-check fold 2: the waking squad itself */
    if (g_rcPend.find(wid) != g_rcPend.end()) RcPendJoin(wid, platoon);
}
static void RaidCampInstall(uintptr_t base)
{
    if (kWarCampaignStartRva == 0 || kRcUpdateRva == 0 || kRcRemoveRva == 0 || kRcJoinRva == 0 || kRcDropRva == 0)
    { ErrorLog("[RAIDREC] not installed: an address row is unbound (WarCampaignStart / WarCampaignUpdate / WarCampaignRemove / RaidCampaignJoin / RaidCampaignDrop) - raid campaigns are not kept on the world server"); return; }
    if (coop::AddHook((void*)(base + kRcRemoveRva), (void*)&RcRemoveDetour, (void**)&orig_rcRemove) != coop::SUCCESS
        || coop::AddHook((void*)(base + kRcUpdateRva), (void*)&RcUpdateDetour, (void**)&orig_rcUpdate) != coop::SUCCESS
        || coop::AddHook((void*)(base + kRcJoinRva), (void*)&RcJoinDetour, (void**)&orig_rcJoin) != coop::SUCCESS
        || coop::AddHook((void*)(base + kRcDropRva), (void*)&RcDropDetour, (void**)&orig_rcDrop) != coop::SUCCESS
        || coop::AddHook((void*)(base + kWarCampaignStartRva), (void*)&RcStartDetour, (void**)&orig_rcStart) != coop::SUCCESS)
    { ErrorLog("[RAIDREC] not installed: a hook failed - raid campaigns are not kept on the world server (the hooks that went in pass every call through)"); return; }
    g_rcOn = 1;
    /* T-1555 queued campaigns: the queue hook (its row strict - a hook); unbound or failed, queued campaigns keep no record (said once) */
    if (kRqQueueRva == 0) ErrorLog("[RAIDREC] queued campaigns not kept: the WarCampaignQueue row is unbound - a queued raid has no record until it starts");
    else if (coop::AddHook((void*)(base + kRqQueueRva), (void*)&RqQueueDetour, (void**)&orig_rqQueue) != coop::SUCCESS) { orig_rqQueue = 0; ErrorLog("[RAIDREC] queued campaigns not kept: the queue hook failed"); }
    else DebugLog("[RAIDREC] queued campaigns: queue exe+0x" + RrHex(kRqQueueRva) + " hooked - a queued campaign is a waiting record from its queue to its start" + (kRqFreeRva == 0 ? std::string(" (the free row unbound: a refused entry stays allocated)") : std::string()));
    DebugLog("[RAIDREC] installed: start exe+0x" + RrHex(kWarCampaignStartRva) + ", update exe+0x" + RrHex(kRcUpdateRva) + ", removal exe+0x" + RrHex(kRcRemoveRva)
             + ", join exe+0x" + RrHex(kRcJoinRva) + ", take-out exe+0x" + RrHex(kRcDropRva) + " - each raid campaign is claimed on the world server at its start and written at each change");
}
/* T-1497 fix 2 review fold 1 (HIGH-1, owner rule 1577 c): 1 = this game covers at least one of owner slot's bases NOW - raidroll::Covers
   == kCoverYes at a base town's centre (this game holds its area, a team member is within 2500, the owner offline): the same test the
   roll's town cut makes (RrCoverTown). Every base town here is listed at most once a second (BdStandInBasesPod walks the world's towns),
   each owner's answer kept a second. MAIN THREAD. */
static int RrCoversOwner(int slot)
{
    const DWORD nowMs = ::GetTickCount();
    std::map<int, RrCoverMemo>::iterator m = g_rrCover.find(slot);
    if (m != g_rrCover.end() && nowMs - m->second.at < 1000) return m->second.any;
    if (g_rrBasesOnce == 0 || nowMs - g_rrBasesAt >= 1000)
    {
        int lost = 0;
        const int n = BdStandInBasesPod(g_rrBx, g_rrBz, g_rrBr, g_rrBs, kRrBasesMax, &lost);
        g_rrBn = n < 0 ? 0 : n; g_rrBasesAt = nowMs; g_rrBasesOnce = 1;
        g_rrBasesLeftOut = lost; if (lost > g_rrBasesLeftOutMax) g_rrBasesLeftOutMax = lost;   /* review fold 2: base towns past kRrBasesMax are not seen by the cover test */
    }
    RrSpotsRead();
    const int me = coop::MySlotForWire();
    const int same = coop::TeamSameAnyThread(me, slot) ? 1 : 0, inWorld = coop::StoreRosterSlotInWorld(slot);
    int any = 0;
    for (int k = 0; k < g_rrBn && any == 0; ++k)
    {
        if (g_rrBs[k] != slot) continue;
        const float pos[4] = { g_rrBx[k], 0.0f, g_rrBz[k], 0.0f };
        const int holder = coop::AreaHolderSlotTS(coop::SectorOf(pos[0], pos[2]));
        if (raidroll::Covers(slot, me, same, inWorld, holder, RrTeamNear(pos, slot)) == raidroll::kCoverYes) any = 1;
    }
    RrCoverMemo c; c.at = nowMs; c.any = any;
    g_rrCover[slot] = c;
    return any;
}
/* this war manager's roll for every offline teammate whose timer (its world-server record, T-1497 fix 2) is due - review fold 1: the
   step and its write only on a game that covers one of the owner's bases (raidrollrec.h RrGate); the cheap tests first, the strings only
   when acting */
static void RrRollFor(void* wm, void* raiders, const RrWar& w, double now)
{
    void* facs[kRrOwnersMax]; int slots[kRrOwnersMax];
    const int nf = coop::PolicyTeamBaseFactions(facs, slots, kRrOwnersMax);
    const int me = coop::MySlotForWire();
    for (int i = 0; i < nf; ++i)
    {
        const int s = slots[i];
        if (s == me || !coop::TeamSameAnyThread(me, s)) continue;
        const int inWorld = coop::StoreRosterSlotInWorld(s);
        if (inWorld != 0) { if (inWorld == 1) ++g_rrOwnerOnline; continue; }   /* online: the owner's engine rolls; unknown: nobody */
        const RrIdRow* idr = RrRecIdFor(wm, raiders, s);
        if (idr == 0) { ++g_rrRecNoId; continue; }
        RrRecRow& R = g_rrRec[idr->id];
        if (StoreRecordsAllInQuiet() == 0) { if (R.asked == 0) { R.asked = 1; ++g_rrRecAsked; } continue; }   /* the record (or its absence) is not known yet: nothing rolled */
        if (R.judged == 0) { R.judged = 1; if (R.k.have != 0) ++g_rrRecKnown; else ++g_rrRecAbsent; }
        if (R.k.notWriter != 0 && (R.holdTeamMe != coop::TeamNoOfSlotAnyThread(me) || R.holdTeamOwner != coop::TeamNoOfSlotAnyThread(s) || raidrollrec::RrHoldTimedOut(R.k, RrNowMs())))
        {   /* the team table changed since the writer refusal, or kRrHoldMs passed (review fold 2): the hold ends, the kept write is tried again */
            raidrollrec::RrHoldEnd(&R.k); R.holdSaid = 0; ++g_rrRecHoldReleased;
            RrRecLine(idr->id, "[RAIDROLL] record " + idr->id + ": writer hold ended (team table changed or " + N(raidrollrec::kRrHoldMs / 1000) + " s passed) - the kept write is tried again");
        }
        if (raidrollrec::RrInFlightTimedOut(R.k, RrNowMs()))
        {   /* review fold 3: no answer for 60 s (the world server can drop a write unanswered) - given up as at a new link: sent again */
            const int g = raidrollrec::RrGiveUpInFlight(&R.k);
            ++g_rrRecInFlightTimedOut;
            if (g == 2) ++g_rrClaimLapsed;
            RrRecLine(idr->id, "[RAIDROLL] record " + idr->id + ": write gen=" + N((long long)R.k.r.generation) + " unanswered for " + N(raidrollrec::kRrInFlightMs / 1000) + " s - given up"
                      + (g == 2 ? std::string(" (a claim: it lapses, no roll)") : std::string()) + "; sent again at the next covering update");
        }
        const int step = raidrollrec::RrStep(R.k.have, R.k.have != 0 ? R.k.r.next : 0.0, now, raidroll::kRollHours);
        int gate = raidrollrec::RrGateKeep(1, R.k, step, 1);
        if (gate == raidrollrec::kRgAct) gate = raidrollrec::RrGateKeep(1, R.k, step, RrCoversOwner(s));   /* the cover read only when there is something to do */
        if (gate == raidrollrec::kRgNotWriter) { if (R.holdSaid == 0) { R.holdSaid = 1; ++g_rrRecHeld; } continue; }
        if (gate == raidrollrec::kRgNotCovering) { if (R.ncSaid == 0) { R.ncSaid = 1; ++g_rrRecNotCovering; } continue; }
        const std::string& id = idr->id;
        const std::string& fsid = idr->fsid;
        if (gate == raidrollrec::kRgClaimRoll)
        {   /* review fold 2: the world server accepted this game's claim of the due - the roll is made now, when this game still covers the
               owner's base and the base is not busy; else the claim lapses (the timer stays moved, no roll) */
            raidrollrec::RrClaimTake(&R.k);
            int busyNow = 0;
            for (int c = 0; c < w.n; ++c) if (raidroll::BusyFor(RrCampSlot(w.tfac[c]), s) != 0) busyNow = 1;
            if (RcBusyFor(fsid, s) != 0) busyNow = 1;   /* T-1555 (step 4): a live raid campaign record of these raiders at the base - any game's */
            const int covNow = RrCoversOwner(s);
            if (covNow == 0 || busyNow != 0)
            {
                ++g_rrClaimLapsed;
                RrRecLine(id, "[RAIDROLL] record " + id + ": claim accepted -> NOT rolled (" + (covNow == 0 ? "this game no longer covers the owner's base" : "a raid on the base waits or runs") + ") - the claim lapses, next=" + RrH(R.k.r.next));
                continue;
            }
            ++g_rrRolls; ++g_rrClaimRolled;
            std::string line;
            raidrollrec::RaidRollRec work = R.k.r;   /* the stamps the roll reads and moves */
            int moved = 0;
            const int rc = RrRollOne(wm, idr->f, facs[i], s, 0, 0, &line, &work, &moved);
            if (!line.empty()) DebugLog(line);
            if (moved != 0) RrRecSend(id, R, s, fsid, R.k.r.next, &work, "claim accepted -> rolled (code " + N((long long)rc) + "): the repeat stamp it moved");
            else RrRecLine(id, "[RAIDROLL] record " + id + ": claim accepted -> rolled (code " + N((long long)rc) + "), no repeat stamp moved - nothing more written");
            continue;
        }
        if (gate != raidrollrec::kRgAct) continue;
        R.ncSaid = 0;
        if (step == raidrollrec::kRsWait || step == raidrollrec::kRsNoClock)
        {   /* only this game's kept write to send again (LOW-1) */
            if (R.k.inflight == 0 && RrRecSend(id, R, s, fsid, R.k.r.next, &R.k.r, "this game's kept write sent again", 1) != 0) ++g_rrRecResent;
            continue;
        }
        int writes = 0, rolls = 0;
        const double was = R.k.have != 0 ? R.k.r.next : 0.0;
        const double next = raidrollrec::RrStepNext(step, was, now, (double)RrRand01(), &writes, &rolls, raidroll::kRollHours);
        if (step == raidrollrec::kRsNew) { ++g_rrRecStagger; RrRecSend(id, R, s, fsid, next, 0, "none -> staggered next=" + RrH(next) + " (now " + RrH(now) + ")"); continue; }
        if (step == raidrollrec::kRsMissed) { ++g_rrRecStagger; RrRecSend(id, R, s, fsid, next, 0, "missed " + N((long long)raidrollrec::RrMissedPeriods(was, now, raidroll::kRollHours)) + " periods -> staggered next=" + RrH(next) + " (was " + RrH(was) + ", now " + RrH(now) + ")"); continue; }
        if (step == raidrollrec::kRsClockBack) { ++g_rrRecClockBack; RrRecSend(id, R, s, fsid, next, 0, "clock back -> rewritten next=" + RrH(next) + " (was " + RrH(was) + ", now " + RrH(now) + ")"); continue; }
        /* due: the timer moves BEFORE the busy test (as the engine's decomp_9ca440:180-185); one write per roll */
        int busy = 0;
        for (int c = 0; c < w.n; ++c) if (raidroll::BusyFor(RrCampSlot(w.tfac[c]), s) != 0) busy = 1;   /* M2: the roller's own or a borrowed one */
        if (RcBusyFor(fsid, s) != 0) busy = 1;   /* T-1555 (step 4): a live raid campaign record of these raiders at the base - any game's */
        if (busy != 0) { ++g_rrBusy; RrRecSend(id, R, s, fsid, next, 0, "due, busy (a raid on the base waits or runs) - not rolled, next=" + RrH(next)); continue; }
        /* review fold 2 (manager's design): CLAIM THE TIMER FIRST - the roll is made only once the world server accepted this write */
        RrRecSend(id, R, s, fsid, next, 0, "due -> claimed next=" + RrH(next) + " (the roll waits for the world server's acceptance)", 0, 1);
    }
}
static void* RrRaidersOfWm(void* wm);   /* below */
/* T-1590 piece 2 (a), F2530 (owner 2078): THE OWNER'S OWN ROLL ON THE WORLD SERVER - this game's own raidroll.<my slot>.<faction>
   record carries its engine's war-manager timer (wm+0xB0, moved by the update 0x9CA440) and its kinds' repeat stamps (kind+0x108,
   stamped by the start 0x9C8960). Laid over the war manager before the engine's update once the records are in (the save's values
   are the backup), written after an update that moved them (raidrollrec.h RrOwnLayDecide / RrOwnWriteDecide). MAIN THREAD. */
static std::map<void*, raidrollrec::RrLaid> g_rrOwnLaid;
static std::map<void*, long long> g_rrOwnStartsSeen;   /* war manager -> g_rrOwnStartEvents when its stamps were last read for the write */
static long long g_rrOwnLaidN = 0, g_rrOwnWritten = 0;
/* one double of engine memory read / written (0 = a fault) */
static int RrDoubleReadPod(const void* p, size_t off, double* out) { __try { *out = *(const double*)((const char*)p + off); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
static int RrDoubleWritePod(void* p, size_t off, double v) { __try { *(double*)((char*)p + off) = v; return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
/* war manager wm's kinds (kinds[0..n), a kind with no readable string id or a repeated one set to 0) and their stamps by string id */
static int RrOwnStamps(void* wm, std::vector<raidrollrec::RrKindStamp>* out, void** kinds, int* n)
{
    out->clear(); *n = 0;
    if (RrKindsPod(wm, kinds, n) != 1) return 0;
    for (int i = 0; i < *n; ++i)
    {
        char b[raidrollrec::kRrSidMax + 1];
        double st = 0.0;
        if (!RaidPtrOk(kinds[i]) || RrGdSidPod(kinds[i], kRaidKindDataOff, b, (int)sizeof(b)) != 1 || !raidrollrec::RrSidOk(b)) { kinds[i] = 0; continue; }
        if (RrDoubleReadPod(kinds[i], kRrKindStampOff, &st) != 1) return 0;
        if (!raidrollrec::RrHoursOk(st) || raidrollrec::RrKindAt(*out, b) >= 0) { kinds[i] = 0; continue; }
        raidrollrec::RrKindStamp k; k.kind = b; k.stamp = st; out->push_back(k);
    }
    return 1;
}
/* the record's timer onto wm+0xB0 and its stamps onto the kinds it lists (a kind the record does not list keeps the save's stamp) */
static int RrOwnLay(void* wm, void* const* kinds, int n, const raidrollrec::RaidRollRec& a)
{
    if (RrDoubleWritePod(wm, kRrWarTimerOff, a.next) != 1) return 0;
    for (int i = 0; i < n; ++i)
    {
        if (kinds[i] == 0) continue;
        char b[raidrollrec::kRrSidMax + 1];
        if (RrGdSidPod(kinds[i], kRaidKindDataOff, b, (int)sizeof(b)) != 1 || raidrollrec::RrKindAt(a.kinds, b) < 0) continue;
        if (RrDoubleWritePod(kinds[i], kRrKindStampOff, raidrollrec::RrStampOf(a, b)) != 1) return 0;
    }
    return 1;
}
/* after: 0 = before the engine's update (the lay), 1 = after it (the write) */
static void RrOwnStep(void* wm, int after)
{
    const int me = StoreMySlot();
    if (me < 0) return;
    const RrIdRow* c = RrRecIdFor(wm, 0, me);
    if (c == 0) return;
    const std::string id = c->id, fsid = c->fsid;
    RrRecRow& R = g_rrRec[id];
    const int recordsIn = StoreRecordsAllInQuiet() != 0 ? 1 : 0;
    if (raidrollrec::RrHoldTimedOut(R.k, RrNowMs()) != 0 && raidrollrec::RrHoldEnd(&R.k) != 0) ++g_rrRecHoldReleased;
    raidrollrec::RrLaid& L = g_rrOwnLaid[wm];
    std::vector<raidrollrec::RrKindStamp> eng;
    void* kinds[raidnow::kKindsMax]; int n = 0;
    if (after == 0)
    {
        if (raidrollrec::RrOwnLaterLayDecide(R.k, L, wm, recordsIn) != 0)
        {   /* review M1: this game's own write kept unsent holds a teammate's later value - laid on the engine before its update */
            double en = 0.0;
            if (RrDoubleReadPod(wm, kRrWarTimerOff, &en) != 1 || RrOwnStamps(wm, &eng, kinds, &n) != 1) return;
            const raidrollrec::RaidRollRec m = raidrollrec::RrOwnWriteRec(R.k, en, eng);
            if (raidrollrec::RrOwnChanged(m, en, eng) != 0 && RrOwnLay(wm, kinds, n, m) != 1) ++g_rrFaults;
            return;
        }
        if (raidrollrec::RrOwnLayDecide(R.k, L, wm, recordsIn) == 0) return;
        if (RrOwnStamps(wm, &eng, kinds, &n) != 1) return;
        if (RrOwnLay(wm, kinds, n, R.k.acc) != 1) { ++g_rrFaults; return; }
        L.wm = wm; L.gen = R.k.acc.generation; L.writer = R.k.acc.writerSlot;
        ++g_rrOwnLaidN;
        RrRecLine(id, "[RAIDROLL] own record " + id + ": laid gen=" + N((long long)L.gen) + " writer=" + N((long long)L.writer) + " next=" + RrH(R.k.acc.next) + " kinds=" + N((long long)R.k.acc.kinds.size()));
        return;
    }
    double next = 0.0;
    if (RrDoubleReadPod(wm, kRrWarTimerOff, &next) != 1) return;
    long long& seen = g_rrOwnStartsSeen[wm];
    if (R.k.have != 0 && R.k.unsent == 0 && next == R.k.r.next && seen == g_rrOwnStartEvents) return;   /* no roll and no start since the last read: nothing moved */
    seen = g_rrOwnStartEvents;
    if (RrOwnStamps(wm, &eng, kinds, &n) != 1) return;
    if (raidrollrec::RrOwnWriteDecide(recordsIn, R.k, L, wm, next, eng) == 0) return;
    const raidrollrec::RaidRollRec st = raidrollrec::RrOwnWriteRec(R.k, next, eng);   /* review M1: with a write kept unsent, the later of the engine's and the record's per field */
    if (raidrollrec::RrOwnChanged(st, next, eng) != 0 && RrOwnLay(wm, kinds, n, st) != 1) { ++g_rrFaults; return; }   /* the engine holds what is written */
    const int resend = R.k.unsent;
    if (RrRecSend(id, R, me, fsid, st.next, &st, "own engine's roll", resend) == 1) { ++g_rrOwnWritten; L.wm = wm; L.gen = R.k.r.generation; L.writer = me; }
}
static void detour_rrWarUpdate(void* wm)
{
    if (g_mainThread == 0 || ::GetCurrentThreadId() != g_mainThread || g_rrInUpdate != 0 || !RaidPtrOk(wm))
    {
        if (g_mainThread != 0 && ::GetCurrentThreadId() != g_mainThread) ::InterlockedIncrement64(&g_rrOffMain);   /* L2: the main-thread assumption (Read) seen broken */
        orig_rrWarUpdate(wm); return;
    }
    RrWar w; std::memset(&w, 0, sizeof(w));
    double now = 0.0;
    if (RrWarReadPod(wm, &w) != 1 || w.kinds == 0 || RrNowPod(&now) != 1) { RqUpdateAround(wm); return; }   /* review fold L4 */
    /* 0. T-1555: the load check of this war manager's campaigns (once per world, before the engine's update) and the records' step */
    RcLoadCheck(wm, w);
    RcStep();
    RrOwnStep(wm, 0);   /* T-1590 piece 2 (a): the world server's record of this game's own roll laid over the save's */
    if (RrWarReadPod(wm, &w) != 1) { RqUpdateAround(wm); return; }   /* a held campaign left the list (review fold L4: the flag and sweep too) */
    /* 1. the engine's own roll keeps its rate: roller campaigns out of its running list when they alone would stop a due roll */
    void* hidden[kRrCampsMax]; int nh = 0, others = 0;
    for (int c = 0; c < w.n; ++c) { if (RrCampIsRoller(w.camps[c], w.tfac[c], 0) != 0) hidden[nh++] = w.camps[c]; else ++others; }
    int hide = raidroll::HideForUpdate(raidroll::WarTimerDue(w.timer, now), w.waiting, others, nh, w.cap);
    int out = 0;
    if (hide != 0) for (int c = 0; c < nh; ++c) if (RrListOutPod(wm, hidden[c]) == 1) ++out;
    if (hide != 0) g_rrHidden += out;
    RqUpdateAround(wm);   /* T-1555 queued campaigns: the held drain, the update flag, the sweep */
    if (hide != 0)
    {
        int back = 0;
        for (int c = 0; c < nh; ++c) if (RrListBackPod(wm, hidden[c]) == 1) ++back;
        if (back != out) { g_rrBackFail += out - back; ErrorLog("[RAIDROLL] ERROR: " + N((long long)(out - back)) + " roller campaign(s) NOT put back in war manager " + RrP(wm) + "'s running list after its update"); }
    }
    RrOwnStep(wm, 1);   /* T-1590 piece 2 (a): this game's own engine's roll (the timer, the stamps the start set) written when it moved */
    /* 2. this war manager's roll for the offline teammates (a waiting or running raid on a base keeps it busy - no call-off, owner 1579 a) */
    if (RrWarReadPod(wm, &w) != 1) return;
    RrRollFor(wm, 0, w, now);
}
/* the raiders' faction of a war manager: the faction whose +0x88 it is (the faction directory walked; 0 when not found) */
static void* RrRaidersOfWm(void* wm)
{
    ::GameWorld* gw = GameWorldPtr();
    if (!RaidPtrOk(gw) || !RaidPtrOk(gw->factionDirectory)) return 0;
    const lektor<Faction*>* all = 0;
    __try { all = gw->factionDirectory->allFactions(); } __except (EXCEPTION_EXECUTE_HANDLER) { all = 0; }
    if (!RaidPtrOk(all)) return 0;
    __try
    {
        const unsigned n = *(const unsigned*)((const char*)all + 0x08);
        Faction* const* d = *(Faction* const* const*)((const char*)all + 0x10);
        for (unsigned i = 0; i < n && i < 4096; ++i)
            if (RaidPtrOk(d[i]) && *(void**)((char*)d[i] + kRaidWarManagerOff) == wm) return d[i];
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    return 0;
}
std::string RaidCampStatus();   /* T-1555: above */
std::string RaidRollStatus()
{
    return RaidCampStatus().substr(1) + " rrHooked[war,towns]=" + N((long long)g_rrHooked[0]) + "," + N((long long)g_rrHooked[1])
           + " raidRoll[rolls,noTarget,noPick,busy,started,notStarted,ownerOnline]=" + N(g_rrRolls) + "," + N(g_rrNoTargets) + "," + N(g_rrNoPick) + "," + N(g_rrBusy) + "," + N(g_rrStarted) + "," + N(g_rrNotStarted) + "," + N(g_rrOwnerOnline)
           + " raidRollTowns[kept,cut]=" + N(g_rrTownsKept) + "," + N(g_rrTownsCut)
           + " raidRollHide[hidden,backFail]=" + N(g_rrHidden) + "," + N(g_rrBackFail) + " raidRollFaults=" + N(g_rrFaults)
           + " raidRollOffMain=" + N((long long)::InterlockedCompareExchange64(&g_rrOffMain, 0, 0))
           + " raidRollOwn[laid,written]=" + N(g_rrOwnLaidN) + "," + N(g_rrOwnWritten)
           + " raidRec[asked,known,absent,written,accepted,refused,stagger,clockBack,notCovering,held,resent]=" + N(g_rrRecAsked) + "," + N(g_rrRecKnown) + "," + N(g_rrRecAbsent) + "," + N(g_rrRecWritten) + "," + N(g_rrRecAccepted) + "," + N(g_rrRecRefused) + "," + N(g_rrRecStagger) + "," + N(g_rrRecClockBack) + "," + N(g_rrRecNotCovering) + "," + N(g_rrRecHeld) + "," + N(g_rrRecResent)
           + " claim[sent,accepted,refused,rolled,lapsed]=" + N(g_rrClaimSent) + "," + N(g_rrClaimAccepted) + "," + N(g_rrClaimRefused) + "," + N(g_rrClaimRolled) + "," + N(g_rrClaimLapsed)
           + " raidRecFold2[holdReleased,stopped,stale,basesLeftOut,basesLeftOutMax,inFlightTimedOut]=" + N(g_rrRecHoldReleased) + "," + N(g_rrRecStopped) + "," + N(g_rrRecStale) + "," + N(g_rrBasesLeftOut) + "," + N(g_rrBasesLeftOutMax) + "," + N(g_rrRecInFlightTimedOut)
           + " raidRecMore[arrived,older,bad,notSent,noId,noKindSid,linkGaveUp,records,lines,linesDropped]=" + N(g_rrRecArrived) + "," + N(g_rrRecOlder) + "," + N(g_rrRecBad) + "," + N(g_rrRecNotSent) + "," + N(g_rrRecNoId) + "," + N(g_rrRecNoKindSid) + "," + N(g_rrRecLinkGaveUp) + "," + N((long long)g_rrRec.size()) + "," + N(g_rrRecLines) + "," + N(g_rrRecLinesDropped);
}
/* T-1497 fix 2: a raid roller record from the world server (store.cpp ApplyRemoteRecord; a stored record, live or sent back with a
   refusal). It becomes the accepted record when newer, and the working one unless this game's newer write is in flight
   (raidrollrec.h RrOnArrive). MAIN THREAD (the link's drain). */
void RaidRollRecArrive(const std::string& id, const std::vector<char>& bytes)
{
    raidrollrec::RaidRollRec r;
    const int d = bytes.empty() ? raidrollrec::kRrShort : raidrollrec::DecodeRaidRollRec(&bytes[0], bytes.size(), &r);
    if (d != raidrollrec::kRrOk || raidrollrec::MakeRaidRollId(r.ownerSlot, r.faction) != id)
    {
        ++g_rrRecBad;
        RrRecLine(id, "[RAIDROLL] record " + id + " received but NOT kept: " + (d != raidrollrec::kRrOk ? std::string(raidrollrec::RaidRollDecodeWhy(d)) : std::string("its owner and faction name another record")));
        return;
    }
    ++g_rrRecArrived;
    RrRecRow& R = g_rrRec[id];
    const int claimWas = R.k.claim;
    if (raidrollrec::RrOnArrive(&R.k, r) == 0) { ++g_rrRecOlder; return; }
    if (claimWas == raidrollrec::kClaimSent && R.k.claim == raidrollrec::kClaimAccepted) { ++g_rrClaimAccepted; RrRecLine(id, "[RAIDROLL] record " + id + ": claim accepted (its record came back) - the roll is made at this war manager's next update"); }
    else if (claimWas != raidrollrec::kClaimNone && R.k.claim == raidrollrec::kClaimNone)
    {   /* review fold 3: another game's record overtook this game's claim (sent, or accepted and its roll still owed) - no roll */
        ++g_rrClaimLapsed;
        RrRecLine(id, "[RAIDROLL] record " + id + ": claim " + (claimWas == raidrollrec::kClaimAccepted ? "accepted" : "sent") + " -> NOT rolled: another game's record (gen " + N((long long)r.generation) + ", writer " + N((long long)r.writerSlot) + ") came after it - the claim lapses");
    }
}
/* T-1497 fix 2: a new link's WELCOME (store.cpp, beside TownTimeLinkNew): a write sent before the link dropped may never be answered -
   kept as the floor and written again (raidrollrec.h RrOnLinkNew; a claim in flight never rolls); a writer hold ends. MAIN THREAD. */
void RaidRollRecLinkNew()
{
    for (std::map<std::string, RrRecRow>::iterator t = g_rrRec.begin(); t != g_rrRec.end(); ++t)
    {
        if (raidrollrec::RrOnLinkNew(&t->second.k) != 0) ++g_rrRecLinkGaveUp;
        if (raidrollrec::RrHoldEnd(&t->second.k) != 0) { t->second.holdSaid = 0; ++g_rrRecHoldReleased; }   /* review fold 2: a writer hold ends at a new link */
    }
}
/* T-1497 fix 2: the world server stored this game's write sent with `stamp` (store.cpp's RECORD echo): the accepted record now */
void RaidRollRecEcho(const std::string& id, int hasStamp, long long stamp)
{
    if (hasStamp == 0) return;
    std::map<std::string, RrRecRow>::iterator t = g_rrRec.find(id);
    if (t == g_rrRec.end()) return;
    const int was = t->second.k.inflight;
    const int claim = raidrollrec::RrOnEcho(&t->second.k, stamp);
    if (was != 0 && t->second.k.inflight == 0) ++g_rrRecAccepted;
    if (claim != 0) { ++g_rrClaimAccepted; RrRecLine(id, "[RAIDROLL] record " + id + ": claim accepted (gen " + N((long long)t->second.k.r.generation) + ") - the roll is made at this war manager's next update"); }
}
/* T-1497 fix 2: the world server refused this game's write (items.cpp BoxRefuseArrive). Review fold 1 / 2: this game's write stays the
   working record (the floor: its moved next and stamps), whatever the class - an older / same-generation refusal is written again above
   the stored generation (the stored record comes with it); a writer / not-writer refusal holds the game (until a record, a team table
   change, a new link or 60 s); any other reason stops the record's writes (one error line). A refused claim never rolls. A refusal that
   does not answer this row's write in flight is stale and ignored. */
void RaidRollRecRefuseArrive(const std::string& id, int reason, unsigned int storedGen, unsigned int sentGen)
{
    std::map<std::string, RrRecRow>::iterator t = g_rrRec.find(id);
    if (t == g_rrRec.end()) { ++g_rrRecStale; return; }   /* no write of this game's for it (e.g. another world's, after a teardown) */
    RrRecRow& R = t->second;
    const int wasClaim = R.k.claim == raidrollrec::kClaimSent ? 1 : 0;
    const int got = raidrollrec::RrOnRefuse(&R.k, storedGen, sentGen, reason, RrNowMs());
    if (got == 0) { ++g_rrRecStale; return; }   /* review fold 2: not the answer to this row's write in flight */
    ++g_rrRecRefused;
    if (wasClaim != 0) { ++g_rrClaimRefused; RrRecLine(id, "[RAIDROLL] record " + id + ": claim refused -> not rolled (" + coopbrec::BoxRefuseWhy(reason) + ")"); }
    if (got - 1 == raidrollrec::kRcStop)
    {   /* review fold 2: a reason that fails the same way every time - nothing more is sent for this record (until a record arrives) */
        ++g_rrRecStopped;
        if (R.stopSaid == 0) { R.stopSaid = 1; ErrorLog("[RAIDROLL] ERROR: record " + id + " refused - " + coopbrec::BoxRefuseWhy(reason) + " (stored generation " + N((long long)storedGen) + ", sent " + N((long long)sentGen) + "): no more writes of it until a record of it arrives; its timer is kept here"); }
        return;
    }
    if (got - 1 == raidrollrec::kRcHold)
    {   /* not a writer of this record: no acting for the owner until a record arrives, the team table changes, a new link or 60 s */
        int owner = -1; raidrollrec::RaidRollIdParse(id, &owner, 0);
        R.holdTeamMe = coop::TeamNoOfSlotAnyThread(coop::MySlotForWire()); R.holdTeamOwner = owner >= 0 ? coop::TeamNoOfSlotAnyThread(owner) : 0u; R.holdSaid = 0;
    }
    RrRecLine(id, "[RAIDROLL] record " + id + ": refused " + coopbrec::BoxRefuseWhy(reason) + " (stored generation " + N((long long)storedGen) + ", sent " + N((long long)sentGen)
              + ") - this game's write kept as the floor" + (R.k.have != 0 ? " gen=" + N((long long)R.k.r.generation) + " next=" + RrH(R.k.r.next) : std::string(" (none)"))
              + (R.k.notWriter != 0 ? "; HELD: no acting for this owner until a record arrives, the team table changes, a new link or " + N(raidrollrec::kRrHoldMs / 1000) + " s" : "; written again at the next step above the stored generation"));
}
/* T-1497 fix 2 review fold 1 (MED): the world's teardown (Towns2Teardown): the records, the war-manager / id / cover tables and the base
   list belong to the world that made them (engine addresses) - the new world's records arrive with its feed. MAIN THREAD. */
/* T-1555: a raid campaign record from the world server (store.cpp ApplyRemoteRecord; a stored record, live or sent back with a refusal).
   A campaign this game runs whose record now names another writer, or is over while this game has no write of its own pending, is
   held back through the engine's own removal. MAIN THREAD (the link's drain). */
void RaidCampRecArrive(const std::string& id, const std::vector<char>& bytes)
{
    raidcamprec::RaidCampRec r;
    const int d = bytes.empty() ? raidcamprec::kRcShort : raidcamprec::DecodeRaidCampRec(&bytes[0], bytes.size(), &r);
    if (d != raidcamprec::kRcOk || raidcamprec::RaidCampIdOf(r) != id)
    {
        ++g_rcBad;
        static swlogbudget::Gate s_g;
        SW_RATELOG(s_g, "[RAIDREC] bad", LogKeyOf(id), 0, "[RAIDREC] refused " + id + " - received but NOT kept: " + (d != raidcamprec::kRcOk ? std::string(raidcamprec::RaidCampDecodeWhy(d)) : std::string("its fields name another record")));
        return;
    }
    ++g_rcArrived;
    RcRow& R = g_rcRec[id];
    if (raidcamprec::RcOnArrive(&R.k, r) == 0) return;
    const int me = coop::MySlotForWire();
    for (std::map<void*, RcCamp>::iterator c = g_rcCamp.begin(); c != g_rcCamp.end(); ++c)
    {
        if (c->second.id != id) continue;
        if (R.k.pending == 0 && R.k.inflight == 0 && (r.writerSlot != me || raidcamprec::RcLive(r) == 0))
        { ++g_rcHeld; RcRemoveCamp(c->second.wm, c->first, id, r.writerSlot != me ? "its record is written by another game" : "its record is over"); }
        break;
    }
    if (R.k.pending == 0 && R.k.inflight == 0 && (r.writerSlot != me || raidcamprec::RcWaiting(r) == 0))   /* T-1555 queued campaigns: a tracked entry whose record another game writes, or is no longer waiting */
        RqDropById(id, r.writerSlot != me ? "its record is written by another game" : "its record is no longer waiting");
    if (R.k.pending != 0) RcPump(id);
}
/* T-1555: a new link's WELCOME: a write in flight may never be answered - sent again */
void RaidCampRecLinkNew()
{
    for (std::map<std::string, RcRow>::iterator t = g_rcRec.begin(); t != g_rcRec.end(); ++t)
        if (raidcamprec::RcGiveUpInFlight(&t->second.k) != 0) RcPump(t->first);
}
/* T-1555: the world server stored this game's write sent with `stamp`: the accepted record; a newer state waiting is sent now */
void RaidCampRecEcho(const std::string& id, int hasStamp, long long stamp)
{
    std::map<std::string, RcRow>::iterator t = g_rcRec.find(id);
    if (hasStamp == 0 || t == g_rcRec.end()) return;
    if (raidcamprec::RcOnEcho(&t->second.k, stamp) != 0 && t->second.k.pending != 0) RcPump(id);
}
/* T-1555: the world server refused this game's write: written again above the stored generation, or - the claim lost, another game
   writes it, or it is over - the campaign goes through the engine's own removal (logged '[RAIDREC] refused .. removed') */
void RaidCampRecRefuseArrive(const std::string& id, int reason, unsigned int storedGen, unsigned int sentGen)
{
    std::map<std::string, RcRow>::iterator t = g_rcRec.find(id);
    if (t == g_rcRec.end()) return;
    const int cls = raidcamprec::RcOnRefuse(&t->second.k, reason, storedGen, sentGen);
    if (cls == raidcamprec::kRfStale) return;
    ++g_rcRefusedN;
    static swlogbudget::Gate s_g;
    RcLog(s_g, "[RAIDREC] refused", "refused", id, RcViewOf(id), std::string("- ") + coopbrec::BoxRefuseWhy(reason) + " (" + raidcamprec::RcRefuseClassName(cls) + ", stored gen " + N((long long)storedGen) + ")");
    if (cls == raidcamprec::kRfResend) { RcPump(id); return; }
    if (cls != raidcamprec::kRfClaimLost && cls != raidcamprec::kRfForeign) return;
    RqDropById(id, cls == raidcamprec::kRfClaimLost ? "the claim was refused: another raid campaign of these raiders holds this town" : "another game writes its record, or it is over");   /* T-1555 queued campaigns */
    for (std::map<void*, RcCamp>::iterator c = g_rcCamp.begin(); c != g_rcCamp.end(); ++c)
        if (c->second.id == id) { RcRemoveCamp(c->second.wm, c->first, id, cls == raidcamprec::kRfClaimLost ? "the claim was refused: another live raid campaign holds this faction and town" : "another game writes its record, or it is over"); break; }
}
/* T-1555: the world's raid campaign tables go with the world (the records come again with the next world's feed) */
void RaidCampRecTeardown() { g_rcRec.clear(); g_rcCamp.clear(); g_rcPend.clear(); g_rcDefer.clear(); g_rcLoadDone.clear(); g_rqEnt.clear(); g_rqHoldSince = 0; g_rqHoldGaveUp = 0; g_rqAdoptWait.clear(); g_rqLinkSince = 0; g_rqLinkGaveUp = 0; }   /* T-1555 queued campaigns: the tracked entries and the hold go with the world */
void RaidRollRecTeardown()
{
    g_rrRec.clear(); g_rrWmFaction.clear(); g_rrIdCache.clear(); g_rrCover.clear(); g_rrOwnLaid.clear(); g_rrOwnStartsSeen.clear();
    g_rrBn = 0; g_rrBasesOnce = 0; g_rrBasesAt = 0;
}
/* `raidnow roller <faction name> [kind ..]` (TEST-ONLY, T-1122 roller): that raiders' war manager rolls NOW for every offline
   teammate this game covers, through the roller's own road (the finder asked for the stand-in and cut to the covered towns, the
   score with the owner's stamp, the engine's start) with the timer and the dice skipped - the highest chance of the kinds the
   choice names, as raidnow; an owner online / not in this game's team gets one line saying so and nothing is rolled for it.
   `raidnow roller status`: the [RAIDROLL] REPORT line. MAIN THREAD. */
std::string RaidRollLever(const std::string& rest)
{
    if (g_mainThread != 0 && ::GetCurrentThreadId() != g_mainThread) { ErrorLog("[RAIDROLL] lever error: not on the main thread"); return "error raidroll not main thread"; }
    {
        const size_t s = rest.find_first_not_of(" \t\r\n"), e = rest.find_last_not_of(" \t\r\n");
        if (s != std::string::npos && rest.substr(s, e - s + 1) == "status") { DebugLog("[RAIDROLL] REPORT " + RaidRollStatus()); return "ok raidroll status"; }
    }
    std::string name; raidnow::KindSel sel;
    if (raidnow::ParseArgs(rest, &name, &sel) == 0) { ErrorLog("[RAIDROLL] lever error: usage raidnow roller <faction name> [kind <name piece|#index>] | raidnow roller status"); return "error raidroll usage"; }
    if (orig_rrWarUpdate == 0 || orig_rrTownsOf == 0 || kWarCampaignStartRva == 0) { ErrorLog("[RAIDROLL] lever error: the roller's hooks are not in (" + RaidRollStatus() + ") - nothing rolled"); return "error raidroll not hooked"; }
    ::GameWorld* gw = GameWorldPtr();
    if (!RaidPtrOk(gw) || !RaidPtrOk(gw->factionDirectory)) { ErrorLog("[RAIDROLL] lever error: no world loaded"); return "error raidroll no world"; }
    ::Faction* f = gw->factionDirectory->findFactionByName(name);
    if (!RaidPtrOk(f)) { ErrorLog("[RAIDROLL] lever error: faction '" + name + "' not found - nothing rolled"); return "error raidroll not found"; }
    void* const wm = RrWarOfPod((void*)f);
    RrWar w; std::memset(&w, 0, sizeof(w));
    if (!RaidPtrOk(wm) || RrWarReadPod(wm, &w) != 1) { ErrorLog("[RAIDROLL] lever error: faction '" + name + "' has no readable war manager - nothing rolled"); return "error raidroll no war manager"; }
    void* facs[kRrOwnersMax]; int slots[kRrOwnersMax];
    const int nf = coop::PolicyTeamBaseFactions(facs, slots, kRrOwnersMax);
    const int me = coop::MySlotForWire();
    int rolled = 0, started = 0;
    for (int i = 0; i < nf; ++i)
    {
        const int s = slots[i];
        if (s == me) continue;
        const int team = coop::TeamSameAnyThread(me, s) ? 1 : 0;
        const int inWorld = coop::StoreRosterSlotInWorld(s);
        if (team == 0 || inWorld != 0)
        {
            DebugLog("[RAIDROLL] lever (TEST-ONLY): raiders '" + name + "' owner slot " + N((long long)s) + " - " + (team == 0 ? "not in this game's team" : inWorld == 1 ? "owner ONLINE (the owner's game rolls; nothing rolled here)" : "no roster (nothing rolled)"));
            continue;
        }
        int busy = 0;
        for (int c = 0; c < w.n; ++c) if (raidroll::BusyFor(RrCampSlot(w.tfac[c]), s) != 0) busy = 1;   /* M2: the roller's own or a borrowed one */
        if (RcBusyFor(RcFactionSid((void*)f), s) != 0) busy = 1;   /* T-1555 (step 4): a live raid campaign record of these raiders at the base - any game's */
        if (busy != 0)
        {
            std::string ph;   /* each campaign aimed at that base: its phase (0 travelling or waiting at the base, 1 its talk / assault, 2 over) */
            for (int c = 0; c < w.n; ++c) if (raidroll::BusyFor(RrCampSlot(w.tfac[c]), s) != 0) ph += " campaign=" + RrP(w.camps[c]) + " phase=" + N((long long)w.phase[c]) + (coop::StoreRaidCampBorrowed(w.camps[c]) != 0 ? " (borrowed)" : "") + ";";
            DebugLog("[RAIDROLL] lever (TEST-ONLY): raiders '" + name + "' owner slot " + N((long long)s) + " - busy (a campaign of this war manager targets that base:" + ph + ") - nothing rolled");
            continue;
        }
        std::string line;
        ++rolled;
        /* T-1497 fix 2: with the world server's records in, the lever reads and keeps this owner's stamps on the record too (its timer
           kept; a new record gets the staggered first timer); before they are in it rolls with no stamps and keeps nothing */
        const RrIdRow* idr = StoreRecordsAllInQuiet() != 0 ? RrRecIdFor(wm, (void*)f, s) : 0;
        const int recOk = idr != 0 ? 1 : 0;
        const std::string id = idr != 0 ? idr->id : std::string(), fsid = idr != 0 ? idr->fsid : std::string();
        raidrollrec::RaidRollRec work;
        if (recOk != 0 && g_rrRec[id].k.have != 0) work = g_rrRec[id].k.r;
        int moved = 0;
        if (RrRollOne(wm, f, facs[i], s, 1, &sel, &line, recOk != 0 ? &work : 0, &moved) == 1) ++started;
        if (!line.empty()) DebugLog(line + (recOk != 0 ? std::string() : std::string(" - (the raid roller record not known here yet: no stamp read or kept)")));
        if (recOk != 0 && moved != 0 && g_rrRec[id].k.inflight == 0 && g_rrRec[id].k.claim == raidrollrec::kClaimNone)   /* review fold 2: one write in flight per record; fold 3: an owed roll is not wiped */
        {
            RrRecRow& R = g_rrRec[id];
            double now = -1.0; RrNowPod(&now);
            const double next = R.k.have != 0 ? R.k.r.next : raidrollrec::RrStaggerNext(now < 0.0 ? 0.0 : now, (double)RrRand01(), raidroll::kRollHours);
            RrRecSend(id, R, s, fsid, next, &work, "lever roll (TEST-ONLY): a repeat stamp moved, timer kept");
        }
    }
    if (rolled == 0) DebugLog("[RAIDROLL] lever (TEST-ONLY): raiders '" + name + "' - no offline teammate's base to roll for (" + N((long long)nf) + " player factions known)");
    return "ok raidroll " + name + " rolled " + N((long long)rolled) + " started " + N((long long)started);
}
void RaidRollInstall(uintptr_t base)
{
    g_rrState ^= ((unsigned long long)::GetTickCount() + 1ull) * 0x9E3779B97F4A7C15ull;
    if (kRrWarUpdateRva == 0 || kRrTownsOfRva == 0 || kWarCampaignStartRva == 0)
    { ErrorLog("[RAIDROLL] not installed: an address row is unbound (FactionWarMgrUpdate / TownsOfFaction / WarCampaignStart) - an offline owner's base gets no raids here"); return; }
    /* the lister first: the war-manager hook leans on it */
    if (coop::AddHook((void*)(base + kRrTownsOfRva), (void*)&detour_rrTownsOf, (void**)&orig_rrTownsOf) != coop::SUCCESS) { ErrorLog("[RAIDROLL] not installed: the town lister hook failed"); return; }
    g_rrHooked[1] = 1;
    if (coop::AddHook((void*)(base + kRrWarUpdateRva), (void*)&detour_rrWarUpdate, (void**)&orig_rrWarUpdate) != coop::SUCCESS) { ErrorLog("[RAIDROLL] partly installed: the war manager hook failed - no roll"); return; }
    g_rrHooked[0] = 1;
    RaidCampInstall(base);   /* T-1555: raid campaign records (the war manager's update above runs their load check) */
    DebugLog("[RAIDROLL] installed: war manager update exe+0x" + RrHex(kRrWarUpdateRva) + ", town lister exe+0x" + RrHex(kRrTownsOfRva)
             + " - an offline teammate's base is rolled by the game in charge of its area while a team member is within 2500; no call-off - a raid waits at the base as in single player");
}
} // namespace coop
namespace coop { int TownGenTownSid(void* town, char* out, int cap) { return TownSidPod(town, out, cap); } }
namespace coop { void TownGenNobodyYetCharacter(int sx, int sy, void* caller) { T1261NobodyYet(3, std::string(), sx, sy, caller); } }   /* see towngen.h */
namespace coop { int TownGenTownPos(void* town, float* pos) { return (town == 0 || pos == 0) ? 0 : TownPosPod(town, pos); } }   /* see towngen.h */
namespace coop { int TownGenPlayerPositions(float* x, float* z, int cap, int* over, unsigned char* remote) { int o = 0; const int n = (x == 0 || z == 0 || cap <= 0) ? -1 : T2PlayersBounded(x, z, cap, &o, remote); if (over != 0) *over = o; return n; } }   /* T-1494: see towngen.h */
namespace coop {
/* T-4: a town clock record from the world server (store.cpp ApplyRemoteRecord; a stored record, live or sent back with a refusal). It
   becomes the accepted record when newer, and the working one unless this game's newer write is in flight (towntime.h TtOnArrive).
   MAIN THREAD (the link's drain). */
void TownTimeArrive(const std::string& id, const std::vector<char>& bytes)
{
    towntime::TownTimeRec r;
    const int d = bytes.empty() ? towntime::kTtShort : towntime::DecodeTownTimeRec(&bytes[0], bytes.size(), &r);
    if (d != towntime::kTtOk || towntime::MakeTownTimeId(r.sx, r.sy, r.sid) != id)
    {
        ++g_ttBad;
        TtLine("[TOWNTIME] record " + id + " received but NOT kept: " + (d != towntime::kTtOk ? std::string(towntime::TownTimeDecodeWhy(d)) : std::string("its square and sid name another town")));
        return;
    }
    ++g_ttArrived;
    TtTown& T = g_tt[id];
    if (towntime::TtOnArrive(&T.k, r) == 0) { ++g_ttOlder; return; }
    ++g_ttTaken;
    TtLine("[TOWNTIME] record " + id + " taken - " + TtRecText(r));
}
/* T-4 fold 3: a new link's WELCOME (store.cpp, beside TownLossReset): a write sent before the link dropped may never be answered - each
   town's write in flight goes back to the accepted record (towntime.h TtOnLinkNew); the clock is judged again once the new link's
   records of the town's area are in (the AREA_DONE gate is reset with the link). MAIN THREAD. */
void TownTimeLinkNew()
{
    for (std::map<std::string, TtTown>::iterator t = g_tt.begin(); t != g_tt.end(); ++t)
        if (towntime::TtOnLinkNew(&t->second.k) != 0)
        {
            ++g_ttLinkGaveUp;
            TtLine("[TOWNTIME] " + t->first + " - a write sent before the link dropped was never answered: back to the accepted record " + (t->second.k.have != 0 ? TtRecText(t->second.k.r) : std::string("(none)")));
        }
}
/* T-4 fold 2 B: the world server stored this game's write sent with `stamp` (store.cpp's RECORD echo): it is the accepted record now */
void TownTimeEcho(const std::string& id, int hasStamp, long long stamp)
{
    if (hasStamp == 0) return;
    std::map<std::string, TtTown>::iterator t = g_tt.find(id);
    if (t == g_tt.end()) return;
    const int was = t->second.k.inflight;
    towntime::TtOnEcho(&t->second.k, stamp);
    if (was != 0 && t->second.k.inflight == 0) ++g_ttEchoed;
}
/* T-4: the world server refused this game's write (items.cpp BoxRefuseArrive): back to the last accepted record (towntime.h
   TtOnRefuse), the next write above the stored generation; an older / same-generation refusal comes with the stored record. */
void TownTimeRefuseArrive(const std::string& id, int reason, unsigned int storedGen, unsigned int sentGen)
{
    ++g_ttRefused;
    TtTown& T = g_tt[id];
    towntime::TtOnRefuse(&T.k, storedGen);
    TtLine("[TOWNTIME] write " + id + " REFUSED - " + coopbrec::BoxRefuseWhy(reason) + " (stored generation " + N((long long)storedGen) + ", sent " + N((long long)sentGen)
           + ") - back to the accepted record " + (T.k.have != 0 ? TtRecText(T.k.r) : std::string("(none)")));
}
}
namespace coop {
/* T-1590: a town population record from the world server (store.cpp ApplyRemoteRecord; a stored record, live or sent back with a
   refusal): kept as the accepted record when newer or named by a refusal (townpop.h TpOnArrive); laid at the town's next event.
   MAIN THREAD (the link's drain). */
void TownPopArrive(const std::string& id, const std::vector<char>& bytes)
{
    townpop::TownPopRec r;
    const int d = bytes.empty() ? townpop::kTpShort : townpop::DecodeTownPopRec(&bytes[0], bytes.size(), &r);
    if (d != townpop::kTpOk || townpop::MakeTownPopId(r.sx, r.sy, r.sid) != id)
    {
        ++g_tpBad;
        T2Line("[TOWNPOP] record " + id + " received but NOT kept: " + (d != townpop::kTpOk ? std::string(townpop::TownPopDecodeWhy(d)) : std::string("its square and sid name another town")));
        return;
    }
    ++g_tpArrived;
    TpTown& T = g_tp[id];
    if (townpop::TpOnArrive(&T.k, r) == 0) { ++g_tpOlder; return; }
    ++g_tpTaken;
}
/* T-1590: a new link's WELCOME: a write sent before the link dropped may never be answered - back to the accepted record. MAIN THREAD. */
void TownPopLinkNew()
{
    for (std::map<std::string, TpTown>::iterator t = g_tp.begin(); t != g_tp.end(); ++t)
        if (townpop::TpOnLinkNew(&t->second.k) != 0) ++g_tpLinkGaveUp;
}
/* T-1590: the world server stored this game's write sent with `stamp`: it is the accepted record now */
void TownPopEcho(const std::string& id, int hasStamp, long long stamp)
{
    if (hasStamp == 0) return;
    std::map<std::string, TpTown>::iterator t = g_tp.find(id);
    if (t == g_tp.end()) return;
    const int was = t->second.k.inflight;
    townpop::TpOnEcho(&t->second.k, stamp);
    if (was != 0 && t->second.k.inflight == 0) ++g_tpEchoed;
}
/* T-1590: the world server refused this game's write: back to the accepted record, the next write at the stored generation + 1; the
   stored record, when one is sent with the refusal, is taken when it arrives (and laid at the town's next event) */
void TownPopRefuseArrive(const std::string& id, int reason, unsigned int storedGen, unsigned int sentGen)
{
    ++g_tpRefused;
    TpTown& T = g_tp[id];
    townpop::TpOnRefuse(&T.k, storedGen, reason);
    T2Line("[TOWNPOP] write " + id + " REFUSED - " + coopbrec::BoxRefuseWhy(reason) + " (stored generation " + N((long long)storedGen) + ", sent " + N((long long)sentGen) + ")");
}
void TownPopAfterResidents(void* building)
{
    if (building == 0 || !g_on || RoleIsSingle() || ::GetCurrentThreadId() != g_mainThread) return;   /* the thread first, then the town */
    TpEvent(TownOfBuilding(building), kTpEvResidents);
}
void TownPopAfterArtifacts(void* town) { TpEvent(town, kTpEvArtifacts); }
int TownPopArtifactsStep(void* town)
{
    if (town == 0 || !g_on || RoleIsSingle() || ::GetCurrentThreadId() != g_mainThread) return townpop::kTpArtRun;
    std::string tid, sid; float tp[3] = { 0, 0, 0 }; int sx = 0, sy = 0, recordsIn = 0;
    if (TpIdOf(town, &tid, &sid, tp, &sx, &sy, &recordsIn) == 0) return townpop::kTpArtRun;
    const std::map<std::string, TpTown>::const_iterator t = g_tp.find(tid);
    const int haveAcc = (t != g_tp.end()) ? t->second.k.haveAcc : 0;
    const int step = townpop::TpArtifactsStep(StoreLinkIsUp() ? 1 : 0, recordsIn, haveAcc, haveAcc != 0 ? t->second.k.acc.v.artifactsOut : 0);
    if (step == townpop::kTpArtHold)
    {   /* the list is left as it is; the town's first check-up with the area's records in asks again (TpEvent) */
        g_tpArtHeld[tid] = town;
        ++g_tpArtHolds;
        T2Line("[TOWNPOP] artifacts " + tid + " - the hand-out is held: this area's world-server records are not in yet (asked again at the town's check-up once they are)");
        return townpop::kTpArtHold;
    }
    if (step != townpop::kTpArtSkip) return townpop::kTpArtRun;
    if (TpArtifactsEmptyPod(town) == 0) return townpop::kTpArtRun;   /* not emptied: the engine runs as without the record */
    ++g_tpArtSkipped;
    T2Line("[TOWNPOP] artifacts " + tid + " - the world's record gen=" + N((long long)t->second.k.acc.generation) + " says they were handed out: the engine's hand-out skipped, the list left empty");
    return townpop::kTpArtSkip;
}
}
namespace coop { int TownGenResidentsGate(void* factory, void* building) { return T392ResidentsGate(factory, building); } }   /* T-392 (owner 335 a): see towngen.h */
namespace coop { int TownGenPlatoonHomeKey(const void* platoon, char* out, int cap) { return T591HomeKey(platoon, out, cap); } }   /* see towngen.h */
namespace coop { int TownGenRepairMarks(const std::string& buildingKey, int* repaired, int* owedSettling) { *repaired = 0; *owedSettling = 0; if (buildingKey.empty()) return 0; TgLockInit(); ::EnterCriticalSection(&g_tgLock); *repaired = (g_t392Repaired.count(buildingKey) != 0) ? 1 : 0; ::LeaveCriticalSection(&g_tgLock); *owedSettling = OwedSettling(owedpop::kKindResidents, buildingKey); return 1; } }   /* T-984 (TEST lever's read): see towngen.h */
namespace coop { int TownGenGiveHomeTo(void* platoon, void* building) { return T591GiveHomeTo(platoon, building); } }   /* see towngen.h */
namespace coop {
void* TownGenResidentBuildingOf(void* town)
{   /* T-1590 H-T1590-obsolete TEST-ONLY read: see towngen.h */
    if (town == 0) return 0;
    static BuildingList list;   /* MAIN THREAD only */
    int trunc = 0;
    const int n = LoadedBuildings(&list, 0, &trunc);
    void* busy = 0; int fit = 0;
    for (int i = 0; i < n; ++i)
    {
        if (TownOfBuilding(list[i]) != town) continue;
        int ow = 1, pp = 0;
        if (TfBuildingPod(list[i], town, &ow, &pp) == 0 || ow != 0 || pp != 1) continue;
        ++fit;
        if (T392ResidentHandPod(list[i]) == 0) { DebugLog("[TOWN] hometown lever (TEST-ONLY): building " + RrP(list[i]) + " chosen - it can hold residents, no player owns it and it has none now (" + N((long long)fit) + " such buildings looked at)"); return list[i]; }
        if (busy == 0) busy = list[i];
    }
    if (busy != 0) DebugLog("[TOWN] hometown lever (TEST-ONLY): building " + RrP(busy) + " chosen - no building of the town that can hold residents is without them (or its residents did not read); the first of " + N((long long)fit) + " taken");
    return busy;
}
}
namespace coop { void TownGenUnparkAfterPublish() { T1099UnparkWalk(); } }   /* T-1099: see towngen.h */
static void* T1334ResidentGroupPod(void* building)   /* T-1334 TEST-ONLY read: the building's residents hand (+0xD0) -> its group (hand::getSquad), 0 none or a fault */
{
    __try { return (void*)((const hand*)((const char*)building + 0xD0))->getSquad(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
namespace coop { void* TownGenResidentGroupOf(void* building) { return building == 0 ? 0 : T1334ResidentGroupPod(building); } }   /* see towngen.h */
namespace coop { int TownGenGiveHomeByKey(void* platoon, const char* key) { if (platoon == 0 || key == 0 || key[0] == 0) return 0; void* const b = ObjectByPositionKey(key); return b == 0 ? 3 : T591GiveHomeTo(platoon, b); } }   /* see towngen.h */
namespace coop { int TownGenPlayerHouse(void* building) { return T805PlayerHouse(building); } }   /* see towngen.h */
namespace coop { int TownGenPlayerHouseSkip(void* building, int rerun) { return T805PopulateSkip(building, rerun); } }   /* see towngen.h */
namespace coop { int TownGenBuyHeld(void* building) { return T805BuyHeld(building); } }   /* see towngen.h */
namespace coop { int TownGenBuyHeldGroups(void** out, int cap) { return T805BuyHeldGroups(out, cap); } }   /* see towngen.h */
namespace coop { void TownGenResidentsDone(int ran) { T392ResidentsDone(ran); } }
namespace coop { int TownGenRaidOnOutpost(unsigned int id) { return RcOutpostTargeted(id); } }   /* T-1724: see towngen.h */
namespace coop { std::string TownFillLever(const std::string& arg) { return TownFillLeverImpl(arg); } }   /* see towngen.h */
namespace coop { std::string TownPopLever(const std::string& arg) { return TownPopLeverImpl(arg); } }   /* see towngen.h */
namespace coop { void TownLossReset() { TownLossResetImpl(); } void TownLossNoteRows(const std::vector<char>& payload) { TownLossNoteRowsImpl(payload); } }   /* see towngen.h */
namespace coop { void TownGenOwedReset() { OwedReset(); } }   /* T-581: see towngen.h */
/* T-1084 step 3 (review fold 1; owner, via the manager: nothing destroys a unique character): 1 = the squad's recipe (its own template's
   member lists and the sub-squads they name, T2RecipeUnique) names a template flagged "unique" or one that could not be told, 0 = it
   names none, -1 = the recipe, a sub-squad of it, or a deeper level was not read. Read off the squad's template, so it answers for a
   sleeping squad too. MAIN THREAD. Callers treat anything but 0 as "may hold a unique character". */
namespace coop { int TownGenRecipeUnique(void* platoon) { T2Recipe r; T2RecipeUnique(platoon, &r); if (r.step != coopt2::kRecipeRead) return -1; if (r.uniq != 0) return 1; return (r.subs != r.subRead || r.subNested != 0) ? -1 : 0; } }
namespace coop { void TownGenOwedArrive(const std::vector<char>& payload) { OwedArrive(payload); } }
namespace coop { void TownGenOwedSaveFinished(const std::string& saveName, long reqSeq) { OwedSaveFinished(saveName, reqSeq); } }   /* see towngen.h */
/* T-1363: store.cpp's KEPT hooks - a write of an area went to the world server (KeptAreaWritten) / the world server's echo of one
   (KeptAreaEcho). ANY THREAD: the settle set is under g_tgLock; a make now settled is DONE-owed and goes from OwedTick (main thread). */
namespace coop { void TownGenOwedAreaWritten(const std::string& zoneId, long long stamp, long long prior)
{
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    owedpop::SettleAreaWritten(&g_owedSettle, zoneId, stamp, prior);
    ::LeaveCriticalSection(&g_tgLock);
} }
namespace coop { void TownGenOwedAreaEcho(const std::string& worldId, int hasStamp, long long stamp)
{
    std::vector<owedpop::Settle> due;
    TgLockInit(); ::EnterCriticalSection(&g_tgLock);
    if (!g_owedSettle.empty())
    {
        due = owedpop::SettleAreaEcho(&g_owedSettle, worldId, hasStamp, stamp); g_owedSettled += (long long)due.size();
        for (size_t i = 0; i < due.size(); ++i) { OwedDoneOwed d; d.kind = due[i].kind; d.key = due[i].key; g_owedDoneOwed[owedpop::TableKey(d.kind, d.key)] = d; }
    }
    ::LeaveCriticalSection(&g_tgLock);
    for (size_t i = 0; i < due.size(); ++i) OwedLine("[OWED] " + owedpop::TableKey(due[i].kind, due[i].key) + ": saved, and the world server took a record of " + due[i].area + " written after the make (stamp " + N(stamp) + ") - DONE made is owed");
} }
namespace coop { void TownGenOwedNotThisSave() { ++g_owedNotThisSave; } }   /* see towngen.h */
namespace coop { int TownGenOwedCanSend() { return g_linkedCached != 0 ? 1 : 0; } }   /* see towngen.h */
namespace coop { int TownGenOwedSettling() { int n = 0; TgLockInit(); ::EnterCriticalSection(&g_tgLock); n = (int)g_owedSettle.size(); ::LeaveCriticalSection(&g_tgLock); return n; } }   /* see towngen.h */
namespace coop { std::string TownGenOwedLever(const std::string& arg) { return OwedLever(arg); } }   /* T-392 fold: the building-sector context ends with the original call (T-438: and the set-aside flag; ran = 1 logs the furniture line) */
/* recruit3: the host option `recruitmult`, from the notebook's OPTIONS map (MAIN THREAD, store.cpp's drain) */
namespace coop {
void RecruitMultMapBegin() { g_recruitMultSeenInMap = 0; }
void RecruitMultOption(const std::string& v)
{
    g_recruitMultSeenInMap = 1;
    const int c = coopr::RecruitMultCode(v);
    if (c < 0) { ErrorLog("[RECRUIT] OPTIONS: the notebook sent recruitmult='" + v + "', which this build cannot read - IGNORED, this game keeps '" + std::string(coopr::RecruitMultName((int)g_recruitMultCode)) + "'"); return; }
    const long was = ::InterlockedExchange(&g_recruitMultCode, (long)c);
    if (was != (long)c) DebugLog("[RECRUIT] OPTIONS: the world's bar hire lists are rolled x" + std::string(coopr::RecruitMultName(c)) + " (was " + std::string(coopr::RecruitMultName((int)was)) + "; auto = the player slots seen, cap 4) - applies to towns first rolled from now on, on the game that holds each area");
}
void RecruitMultMapEnd(bool complete)
{
    if (!complete || g_recruitMultSeenInMap != 0) return;
    const long was = ::InterlockedExchange(&g_recruitMultCode, 0);
    if (was != 0) DebugLog("[RECRUIT] OPTIONS: the world's map names no recruitmult - back to 'auto'");
}
std::string RecruitMultStatus()
{
    const long code = g_recruitMultCode; const int slots = ZonesSlotsSeen();
    return "option=" + std::string(coopr::RecruitMultName((int)code)) + " slotsSeen=" + N(slots) + " effective=x" + N(coopr::RecruitMultEffective((int)code, slots));
}
}
/* refill1: the TEST verb and the notebook's rows (MAIN THREAD) */
namespace coop {
std::string RefillCommand(const std::string& args)
{
    std::string a(args);
    while (!a.empty() && (a[0] == ' ' || a[0] == '\t')) a.erase(0, 1);
    while (!a.empty() && (a[a.size() - 1] == ' ' || a[a.size() - 1] == '\t' || a[a.size() - 1] == '\r' || a[a.size() - 1] == '\n')) a.erase(a.size() - 1);
    if (a.empty())
        return "ok refill checks=" + N(g_rfChecks) + " toppedUp=" + N(g_rfToppedUp) + " addedPeople=" + N(g_rfAddedPeople) + " usualRecorded=" + N(g_rfUsualRecorded)
               + " rows=" + N((long long)g_rfTable.size()) + " forcedPending=" + N((long long)g_rfForced.size()) + " hook=" + N(g_rfHooked ? 1 : 0);
    if (a.compare(0, 6, "ahead ") == 0)   /* TEST: a last fill stamped ahead of the clock, as a game on a faster clock left it */
    {
        char* end = 0;
        const double h = std::strtod(a.c_str() + 6, &end);
        while (*end == ' ' || *end == '\t') ++end;
        if (!(h > 0.0 && h <= 10000.0) || *end == 0) return "error refill: refill ahead <hours, up to 10000> <town stringID or name>";
        g_rfPlant[RfLower(std::string(end))] = h;
        return "ok refill ahead '" + std::string(end) + "' - its last fill is stamped at its next check-up on the game that holds it";
    }
    if (a.compare(0, 3, "now") != 0 || (a.size() > 3 && a[3] != ' ' && a[3] != '\t')) return "error refill: refill [now <town stringID or name> | ahead <hours> <town>]";
    std::string town = a.substr(3);
    while (!town.empty() && (town[0] == ' ' || town[0] == '\t')) town.erase(0, 1);
    if (town.size() >= 2 && (town[0] == '\'' || town[0] == '"') && town[town.size() - 1] == town[0]) town = town.substr(1, town.size() - 2);
    if (town.empty()) return "error refill: refill now <town stringID or name>";
    g_rfForced.insert(RfLower(town));
    DebugLog("[REFILL] refill now: '" + RfStr(town.c_str()) + "' is due at its next check-up on the game that holds it (TEST: the 5-day wait is skipped; the nearby rule still applies)");
    return "ok refill now '" + town + "' - due at its next check-up on the game that holds it (the nearby rule still applies)";
}
void RefillTableReset() { g_rfTable.clear(); g_rfServerGen.clear(); g_rfInflight.clear(); for (std::map<std::string, coopbar::BarRow>::const_iterator it = g_rfUnsent.begin(); it != g_rfUnsent.end(); ++it) g_rfTable[it->first] = it->second; }   /* the WELCOME push re-sends every row of THIS notebook's world; this game's unsent rows stay */
void RefillNoteRows(const std::vector<char>& payload)
{
    std::vector<coopbar::BarWireRow> in;
    if (coopbar::DecodeBarRows(payload.empty() ? 0 : &payload[0], payload.size(), &in) == 0) { ++g_rfRowsBad; ErrorLog("[REFILL] malformed TOWN_BAR from the notebook - ignored"); return; }
    for (size_t i = 0; i < in.size(); ++i)
    {
        ++g_rfRowsIn;
        /* T-1590 piece 2 (c): the world server's row replaces this game's (the server always wins); this game's own unsent row at a
           higher generation stays until it is written, and one the server's row has reached is dropped */
        std::map<std::string, coopbar::BarRow>::iterator u = g_rfUnsent.find(in[i].sid);
        const unsigned pending = (u != g_rfUnsent.end()) ? u->second.generation : 0u;
        coopbar::BarTakeStored(&g_rfTable, &g_rfServerGen[in[i].sid], in[i].sid, in[i].row, pending);
        { std::map<std::string, coopbar::BarInflight>::iterator f = g_rfInflight.find(in[i].sid); if (f != g_rfInflight.end()) { coopbar::BarInflightOnArrive(&f->second, in[i].row.generation); if (f->second.hi == 0) g_rfInflight.erase(f); } }   /* review check (i) */
        if (u != g_rfUnsent.end() && in[i].row.generation >= pending) g_rfUnsent.erase(u);
    }
}
}
/* towns2: the TEST verb `townres` / `towns2` (MAIN THREAD) */
namespace coop {
/* T-4 TEST-ONLY lever (command file only): `towntime period <hours 1-120>` sets the period every NEW due is written with on this
   game (due = now + period: the first record, a finished period walk, the clock-back rewrite); `towntime period show` reads it.
   Nothing else changes - the owed / marked lists, sight, the walk, the record's bytes and the world server's judge are the
   players'. One capped line per change. MAIN THREAD. */
std::string TownTimePeriodCommand(const std::string& args)
{
    double h = 0.0;
    const int k = towntime::TtPeriodLeverParse(args, &h);
    if (k == 0) return "error towntime: period <hours 1-120> | period show (TEST-ONLY)";
    if (k == 2) return "ok towntime period " + TtHours(g_ttPeriodHours) + " h (default " + TtHours(towntime::kTtPeriodHours) + " h, sets " + N(g_ttPeriodSets) + ")";
    const double was = g_ttPeriodHours;
    g_ttPeriodHours = h;
    if (h != was)
    {
        ++g_ttPeriodSets;
        if (const int sw_qd = QuietLogDecide(&s_rlTtPeriodLines, "[TOWNTIME] TEST-ONLY period", 0, 0))
        {
            ++g_ttPeriodLines;
            RateLogOut(sw_qd, "[TOWNTIME] TEST-ONLY period " + TtHours(h) + " h (was " + TtHours(was) + " h): every NEW due on this game is now + " + TtHours(h)
                     + " h, and a held record due more than one period ahead is rewritten once (the clock-back road) - give both games the same value (line "
                     + N(g_ttPeriodLines) + " of " + N(kTtPeriodLineCap) + ")");
        }
    }
    return "ok towntime period " + TtHours(h) + " h (was " + TtHours(was) + " h)";
}
std::string Towns2Command(const std::string& args)
{
    std::vector<std::string> tok;
    {
        std::string cur;
        for (size_t i = 0; i <= args.size(); ++i)
        {
            const char ch = (i < args.size()) ? args[i] : ' ';
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') { if (!cur.empty()) { tok.push_back(cur); cur.clear(); } }
            else cur += ch;
        }
    }
    if (tok.empty())
        return "ok townres checks=" + N(g_t2Checks) + " walks=" + N(g_t2Walks) + " queued=" + N(g_t2Queued) + " asked=" + N(g_t2Asked) + " rebuilt=" + N(g_t2Rebuilt)
               + " queueNow=" + N((long long)g_t2Queue.size()) + " forcedPending=" + N((long long)g_t2Forced.size()) + " killPending=" + N((long long)g_t2Kill.size()) + " hook=" + N((long long)(g_t2Hooked ? 1 : 0));
    const std::string usage = "error townres: townres [now <town stringID or name> [nosight] | kill <town stringID or name> <n> [res|pat] [regen|noregen] [all|leader] | show <town stringID or name>]";
    if (tok[0] == "now")
    {
        size_t end = tok.size();
        int nosight = 0;
        if (end >= 3 && RfLower(tok[end - 1]) == "nosight") { nosight = 1; --end; }
        std::string town;
        for (size_t i = 1; i < end; ++i) { if (i > 1) town += " "; town += tok[i]; }
        if (town.size() >= 2 && (town[0] == '\'' || town[0] == '"') && town[town.size() - 1] == town[0]) town = town.substr(1, town.size() - 2);
        if (town.empty()) return usage;
        g_t2Forced[RfLower(town)] = nosight;
        DebugLog("[TOWNS2] townres now: '" + RfStr(town.c_str()) + "' is due at its next check-up on the game that holds it (TEST: the 5-day wait is skipped"
                 + std::string(nosight != 0 ? "; nosight: the sight rule is IGNORED for that walk - TEST ONLY" : "; the sight rule still applies") + ")");
        return "ok townres now '" + town + "'" + (nosight != 0 ? " nosight" : "") + " - due at its next check-up on the game that holds it";
    }
    if (tok[0] == "show")
    {
        std::string town;
        for (size_t i = 1; i < tok.size(); ++i) { if (i > 1) town += " "; town += tok[i]; }
        if (town.size() >= 2 && (town[0] == '\'' || town[0] == '"') && town[town.size() - 1] == town[0]) town = town.substr(1, town.size() - 2);
        if (town.empty()) return usage;
        g_t2Show[RfLower(town)] = 1;
        DebugLog("[TOWNS2] townres show: '" + RfStr(town.c_str()) + "' - its groups are counted at its next check-up on the game that holds it (TEST)");
        return "ok townres show '" + town + "' - counted at its next check-up on the game that holds it";
    }
    if (tok[0] == "kill")
    {
        size_t end = tok.size();
        int flags = 0;
        while (end > 3)
        {
            const int ko = coopt2::KillOptWord(RfLower(tok[end - 1]), kT2DevBuild, &flags);   /* T2333: the option words, read in one place (tested) */
            if (ko < 0) return "error townres: kill .. leader is a DEV-build TEST option - this is a release build";
            if (ko == 0) break;
            --end;
        }
        if (end < 3) return usage;
        const std::string& ns = tok[end - 1];
        int n = 0;
        for (size_t i = 0; i < ns.size(); ++i) { if (ns[i] < '0' || ns[i] > '9' || n > 999) return usage; n = n * 10 + (ns[i] - '0'); }
        if (n <= 0 || n > kT2KillCountMask) return usage;
        std::string town;
        for (size_t i = 1; i + 1 < end; ++i) { if (i > 1) town += " "; town += tok[i]; }
        if (town.size() >= 2 && (town[0] == '\'' || town[0] == '"') && town[town.size() - 1] == town[0]) town = town.substr(1, town.size() - 2);
        if (town.empty()) return usage;
        g_t2Kill[RfLower(town)] = n | flags;
        const std::string what = N((long long)n) + ((flags & kT2KillPat) != 0 ? " pat" : " res") + ((flags & kT2KillRegen) != 0 ? " regen" : ((flags & kT2KillNoRegen) != 0 ? " noregen" : "")) + ((flags & kT2KillAll) != 0 ? " all" : "") + ((flags & kT2KillLeader) != 0 ? " leader" : "");
        DebugLog("[TOWNS2] townres kill: '" + RfStr(town.c_str()) + "' " + what + " - at its next check-up on the game that holds it (TEST)");
        return "ok townres kill '" + town + "' " + what + " - at its next check-up on the game that holds it";
    }
    return usage;
}
}
// PROBE-START: P085
namespace coop { void TownGenP085Sector(int x, int y, long long* residents, long long* squads)
{
    if (residents != 0) *residents = 0;
    if (squads != 0) *squads = 0;
    if (x < 0 || x > 63 || y < 0 || y > 63) return;
    if (residents != 0) *residents = (long long)g_p085Residents[x * 64 + y];
    if (squads != 0) *squads = (long long)g_p085Squads[x * 64 + y];
} }
// PROBE-END: P085   /* decision 34 */

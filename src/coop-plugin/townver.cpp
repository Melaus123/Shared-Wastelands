// townver.cpp - ONE TOWN VERSION PER PLACED TOWN, THE SAME ON EVERY GAME (src/common/townverwire.h, TOWN_VER 87). A town's version
// (its normal record, destroyed, taken over) is decided by the game RUNNING the town's area (its holder) with the engine's own
// chooser, kept on the world server and put on every game's town each time its area is switched on, before its people are made.
//
// THE ENGINE (build/decomp_9fe6d0.txt, decomp_9fd8d0.txt, decomp_9fec00.txt). The applied version is one pointer, Town+0x338 (0 =
// the town's own record; the virtual record read 0x9510A0 answers it, else +0x40). ZoneMapContent::_activate 0x9FEC00 asks the
// chooser ZoneManager::checkForRepopulateTown 0x9FE6D0 for the town of each zone it switches on; a true answer rebuilds the zone's
// buildings from the version's list and clears its loose items. The chooser does nothing while a save loads (ZoneManager+8) or for
// a player-owned town (owner Faction+0x250); it picks the heaviest version of the town's CURRENT record's "override town" list
// whose world states all hold, sets it through Town::notifyRepopulation 0x9FD8D0 (pointer, foliage range, type +0xD8, public
// +0x380, owner through the town's setter vt+0xA0 when the version names another faction, +0x110 cleared so residents are re-read),
// and lists the town in ZoneManager+0x168148 - a list cleared only at shutdown; a listed town answers true at every later
// activation without choosing again.
//
// THAT ONCE-PER-RUN LIST. It is the engine's own done mark and this file never writes it. A game that does not run the town's area
// lets no version qualify (the world-state list fill answers "not met", decomp_9fe6d0: a 0 skips the candidate), so the engine
// neither switches nor lists the town there, and the game that later runs it still decides. The stored record is put on at EVERY
// activation (not once): a listed town is not chosen again, but the record still reaches it before the engine is asked.
//
// THREAD. Everything here runs on the MAIN THREAD or not at all; each entry checks the store's main thread id and, off it, runs the
// engine's function untouched (counted townOv offThread). ONE EXCEPTION (T-1498 class fix, F2223 A): isTrue OUTSIDE the chooser
// (TvOutsideIsTrue) runs on whatever thread asks - it reads only the any-thread snapshot of the world's values and calls only the
// engine's own relation tests and isTrue itself. It writes no query and no table of named characters (tvOut[...] counts, interlocked).
// A relation test is not a pure read: where a faction has no row yet for the player faction asked about, the engine's look-up
// (0x6B4910) adds one with default values, as it does under isTrue for this game's own player.
//
// THE CHOOSER DETOUR (TownVerChoose), cooptv::TvChooseMode decides what it does:
//   1. the stored record for this placed town differs from the town -> Town::notifyRepopulation with the stored version (the town's
//      own record when the stored version is "", then Town+0x338 = 0, which is exactly "no version"), then the stored owner through
//      the town's own setter when it still differs.
//   2. the engine's chooser runs with OWNER DECISION 260 in force (the isTrue / list-fill detours below); on a game that does not run
//      the area no version may qualify.
//   3. HOLDER, not while a save loads: a version or owner the chooser changed is published at once; any other difference from the
//      record (a save made before the record existed) waits until the world server's whole list is here (the seed, TownVerTick).
//      Any game on this path queues its save's version for the seed (cooptv::TvSeedQueue) - for a town with no record, EVEN its
//      normal version (T-1429 F2380 design A: every town a holder has seen gets a record); only the game running the area when the
//      seed is due publishes it (cooptv::TvSeedDue). The world server takes the write only from the area's holder (protocol 183,
//      cooptv::TvJudgeWrite) and answers any other with REFUSED_NOT_HOLDER and its stored record. T-1429 review fold 1: this game WRITES
//      only when the area map names it the holder of the town's write area (cooptv::TvKeySector, TvMapNames) - a change made while the
//      map names nobody (the load window), or refused as not the holder, is HELD with the engine's state (TvWriteAsHolder) and decided
//      by the next area map (TownVerAreaMap -> TvHeldPass, cooptv::TvHeldStep): named -> sent with a fresh revision; another named ->
//      the stored record goes on (the sweep, or the next switch-on and its note rebuild). A game that never runs the area holds the town as its save has it until the
//      runner publishes, and then puts that on.
//   4. return: while a save loads, the engine's answer (nothing is rebuilt then; the town's "as built" version stays the one in the
//      area file's note, so the next visit rebuilds); otherwise the engine's answer OR cooptv::TvNoteRebuild - the area file this
//      load used carries a "built with" note naming another version for the town than it has now - so that file's buildings and
//      loose items are rebuilt from the applied version exactly as the engine's own switch does. No note for the town (an old file,
//      an area write off the main thread, the engine's base files) keeps the file's buildings, and an owner-only difference never
//      rebuilds: the owner goes on through the town's own setter. The rebuild's saved-building drop (0x9FD470) is hooked in
//      build.cpp: a saved house another player owns is held, and its owner and state are restored after the area's walk.
// THE "BUILT WITH" NOTE (store.cpp TownNote*, townverwire.h kTvNoteId, cooptv::TvNoteBook). Notes are kept per (area loaded, town):
// the engine asks the chooser from an area for towns placed there and for towns found from it in neighbouring areas, and a rebuild
// drops that town's buildings from the loaded area's file. Each main-thread read of an area file replaces that area's notes; the
// engine reads its base files first and this game's own file or the world server's copy last, and reads its own area's file just
// before asking the chooser, so the area read last is the one being switched on. When its last read is a base file, every town
// checked from it gets a note of "" (its base version), so a town whose version differs is rebuilt once. The chooser takes a
// (area, town) note once per read. Every area write on the main thread carries, for each town the chooser ran for from that area
// and each town its file named, the version its buildings there are built with (the version now when rebuilt or when there was no
// note, else the note's version) - no live town list is needed. An area read off the main thread (its chooser then runs as the
// engine alone) is forgotten on the main thread before the next note is taken or written.
// THE SWEEP (TownVerTick): a record that arrives for a town whose area is NOT loaded here is put on at once (pointer + owner); the
// area file keeps its note, so the next activation rebuilds when the version differs. A town loaded here waits for its next
// activation (no switch under a standing player).
//
// WORLDS AND LINKS. A WELCOME from another world drops every record, pending write and stop of the last world (TownVerWelcome):
// placed-town keys are the same in every world. This game's own write stays pending until the world server is seen to hold it (it
// sends nothing back for an accepted write); one still pending when a link's whole list is here was lost and is sent again.
//
// OWNER DECISION 260 - "ignore the player ally / enemy conditions": see townverwire.h TvIgnoreAction. Inside the chooser only,
// WorldEventStateQuery::isTrue (0x9A6F30) answers, per world state: no standing term -> the engine; standing terms only -> the
// expected bool of the reference that asked (read from the chooser's own scratch list, captured in the list-fill detour), so the
// reference is met; NPC + standing terms -> the engine with the two standing term sets emptied for that one call (their element
// counts +0xE0 / +0x120 set to 0 and restored in a __finally). The chooser's weight (number of references) is unchanged.
#include "townver.h"
#include "../common/townverwire.h"
#include "../common/townrefill.h"   /* SameWorld: the world the records belong to */
#include "../common/townrebuild.h"   /* T-640 D1: kVaNone / kVaApplies / kVaUnread - the version ask's answers */
#include "zones.h"
#include "doors.h"   /* DoorsRecAreaRebuilt - a rebuilt town's stale door records */
#include "build.h"   /* T-1333: TownBldgAreaRebuilt - a rebuilt town's building records */
#include "store.h"
#include "addresses.h"
#include "hooks.h"
#include "playerfaction.h"
#include "spawn.h"        /* FindSpawnedUid - the talker's uid in a standing check's line */
#include "worldstate.h"   /* T-1498 (F2215 A): WsWorldValue / WsWorldValuesIn - the world's value per named character */
#include "coop_log.h"
#include "game/GameWorld.h"
#include "game/Faction.h"

#include <Windows.h>
#include <intrin.h>   /* T-1498 class fix: _ReturnAddress - which engine caller asks isTrue */
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlTvMalformed;   /* [TOWNOV] a malformed */
static swlogbudget::Gate s_rlTvSeedSave;     /* T-1429 F2380 A: TOWN_VER published from the save, per town */
static swlogbudget::Gate s_rlTvNotHolder;    /* T-1429 F2380 A: REFUSED_NOT_HOLDER arrived, per town */
static swlogbudget::Gate s_rlTvHeldWait;     /* T-1429 review fold 1: a town change held - no holder named yet, per town */
static swlogbudget::Gate s_rlTvHeldSent;     /* ... a held change sent as holder, per town */
static swlogbudget::Gate s_rlTvHeldApplied;  /* ... another holder named, the stored record applied, per town */

namespace {

unsigned long long kTvSetVersionRva = 0; coop::AddrReg kTvSetVersionRva_reg("Town_setVersion", &kTvSetVersionRva);                 /* Steam_1.0.65 0x9FD8D0 */
unsigned long long kTvHoldsRva = 0;      coop::AddrReg kTvHoldsRva_reg("WorldStateQuery_holds", &kTvHoldsRva);                       /* Steam_1.0.65 0x9A6F30 */
unsigned long long kTvFillRva = 0;       coop::AddrReg kTvFillRva_reg("WorldStateQueryList_fill", &kTvFillRva);                     /* Steam_1.0.65 0x9A9700 */

typedef void (*TvNotifyFn)(void* town, void* version);
typedef char (*TvIsTrueFn)(void* q, void* a2, void* a3, void* a4);
typedef char (*TvSetupFromFn)(void* list, void* gd, void* name, void* a4);
typedef void (*TvSetFactionFn)(void* town, void* faction, void* a3);
TvIsTrueFn orig_tvIsTrue = 0;
TvSetupFromFn orig_tvSetupFrom = 0;

std::map<std::string, cooptv::TownVer> g_tvCache;   /* the world server's records this game knows, by placed-town key */
cooptv::TvNoteBook g_tvBook;                        /* the "built with" notes per (area loaded, placed town) - townverwire.h */
volatile LONG g_tvAreaUnknown[4096];                /* ANY THREAD: areas whose file was read off the main thread (forgotten at the next drain) */
volatile LONG g_tvUnknownPending = 0;
std::set<std::string> g_tvPending;                  /* arrived records the sweep has not looked at yet */
std::set<std::string> g_tvSeed;                     /* towns whose save gave them a version the world server has no record of */
std::set<std::string> g_tvNoRepublish;              /* towns the world server refused at revision 0 - not written again by this game */
std::map<std::string, cooptv::TownVer> g_tvMine;    /* this game's own writes the world server has not been seen to hold yet (cooptv::TvMineKeep) */
std::map<std::string, cooptv::TownVer> g_tvHeld;    /* T-1429 review fold 1: changes HELD until the area map names a holder (ver / fac; cooptv::TvHeldStep) */
int g_tvHeldMapDue = 0;                             /* an area map arrived since the last held pass (TownVerAreaMap) - the event that decides them */
std::string g_tvWorld;                              /* the world (StoreWorldStamp) the records, the pending writes and the stops belong to; "" none yet */
volatile LONG g_tvChooserDepth = 0;                 /* inside the engine's chooser, called from TownVerChoose (main thread) */
int g_tvRefuseDepth = 0;                            /* ... where no version may qualify */
void* g_tvScratch = 0;                              /* the chooser's world-state list (the list fill's first argument) */
int g_tvFeedBegun = 0, g_tvListComplete = 0;        /* this world load's feed BEGIN arrived / its first page ended (the whole list is here) */
DWORD g_tvSeedAt = 0;                               /* GetTickCount of the last seed pass (the unsigned difference is wrap-safe) */
/* T-640 D1 - THE VERSION ASK (coop::TownVerAskOthers): the engine's chooser run in test-only mode for a town that is loaded here */
coop::TvChooserFn g_tvChooserOrig = 0;              /* the chooser's original, seen at TownVerChoose (main thread) */
void* g_tvZm = 0;                                   /* the zone manager the chooser was called with (the engine passes its one ZoneManager) */
int g_tvAskDepth = 0;                               /* inside an ask: every candidate is tested here and refused to the engine */
void* g_tvAskTown = 0;                              /* the town being asked about */
int g_tvAskTested = 0, g_tvAskWould = 0, g_tvAskFault = 0;   /* this ask: other versions tested / whose states all hold / a read faulted */
long long g_tvAsks = 0, g_tvAskStandingOnly = 0, g_tvAskStandingStripped = 0, g_tvAskScratchMiss = 0, g_tvAskQueryFault = 0;   /* asks' own decision-260 counts (REPORT townOv ask[...]) */
long long g_tvAskRecord = 0, g_tvAskStandIn = 0;   /* answered from the stored record / a stand-in town, before the engine's test */

long long g_tvOffThread = 0, g_tvNoHook = 0, g_tvFaults = 0, g_tvPlayerTown = 0, g_tvSolo = 0, g_tvStandInTown = 0;
long long g_tvApplied = 0, g_tvAppliedLoad = 0, g_tvAppliedActivate = 0, g_tvAppliedSweep = 0, g_tvFacApplied = 0, g_tvFacMissing = 0, g_tvNoData = 0;
long long g_tvDecided = 0, g_tvPublished = 0, g_tvPublishNoLink = 0, g_tvSendFailed = 0, g_tvEncodeFailed = 0;
long long g_tvStoredIn = 0, g_tvStale = 0, g_tvRefusedByServer = 0, g_tvMalformed = 0, g_tvFeedBegins = 0;
long long g_tvNonHolderSkipped = 0, g_tvRebuildByNote = 0, g_tvRebuildByCount = 0, g_tvKeptNoNote = 0, g_tvKeptSame = 0, g_tvRebuildDeferredLoad = 0, g_tvSweepNoTown = 0, g_tvSweepDeferredLoaded = 0;
long long g_tvStandingOnly = 0, g_tvStandingStripped = 0, g_tvScratchMiss = 0, g_tvQueryFault = 0;
long long g_tvRefusedNotHolder = 0;   /* T-1429 F2380 A: REFUSED_NOT_HOLDER answers (the REPORT's townOv notHolder) */
long long g_tvHeldMade = 0, g_tvHeldFromRefusal = 0, g_tvHeldSent = 0, g_tvHeldApplied = 0, g_tvHeldLoadDropped = 0;   /* T-1429 review fold 1 (townOv held[...]) */
long long g_tvNoPublishApplyFailed = 0, g_tvRevZeroStopped = 0, g_tvLoadClears = 0, g_tvSeedQueued = 0, g_tvSeedPublished = 0, g_tvSeedDropped = 0;
long long g_tvNotesWritten = 0, g_tvNotesFailed = 0, g_tvNotesRead = 0, g_tvNotesMissing = 0, g_tvNotesBase = 0, g_tvMineSettled = 0, g_tvResent = 0, g_tvWorldClears = 0;
int g_tvLogBudget = 160;   /* [TOWNOV] lines: capped for the whole process; the counters keep counting */
/* T-1498 (H-T1498-townrulers, F2215 A+D): inside the chooser a world state's NAMED-CHARACTER terms are answered from the WORLD's values
   (worldstate.cpp WsWorldValue), not this game's own table. Units (review fold 1): [0] asked, [1] answered, [2] differed, [4] queryFault,
   [7] noDownload are per isTrue CALL (one world state of one candidate; the chooser asks the same query again for every candidate and
   at every switch-on, so these are not counts of towns or characters); [3] noRow is per TERM (one named character of one call with
   no world row: ALIVE); [8] ownUnread per term whose own value could not be read (not counted as differed).
   [2] differed = an answered call with at least one term whose own value is not the world's.
   [4] queryFault = the query or an id unread: today's road.
   [5] waitDownload (real loads only) = a holder's CHOOSE refused before the record download (per chooser call; one log line per town).
   [6] decidedLater (real loads only) = a town refused for the download that reached the decision at a later switch-on.
   [7] noDownload = an isTrue call inside the chooser before the download, answered by today's road (asks; a real load's holder is
       refused then, so a non-zero real-load count means a road this design did not expect). */
long long g_tvW[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, g_tvWAsk[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
int g_tvWorldLogBudget = 40;                        /* "world-value answer" lines (own and world differ): capped, `differed` counts the rest */
std::string g_tvCurKey;                             /* the placed town the chooser is running for (TownVerChoose / the ask) - the log line's town */
std::set<std::string> g_tvWaitDl;                   /* towns whose holder's choose was refused before the record download (one line each) */
int g_tvWorldInSaid = 0;                            /* the download-in line said for this world load */
volatile LONG64 g_tvNotesOffThread = 0;   /* area writes off the main thread: no note added (any thread) */
volatile LONG64 g_tvNotesReadOffThread = 0;   /* area reads off the main thread: the area's notes forgotten (any thread) */
int g_tvNoteLogBudget = 60;               /* [TOWNOV] note written / read lines */

std::string TvN(long long v) { std::ostringstream o; o << v; return o.str(); }
void TvLog(const std::string& s) { if (g_tvLogBudget <= 0) return; --g_tvLogBudget; DebugLog("[TOWNOV] " + s + (g_tvLogBudget == 0 ? " (log cap reached - counters only from here)" : "")); }
std::string TvQ(const std::string& s) { return s.empty() ? std::string("-") : ("'" + s + "'"); }

bool TvOnMain() { const unsigned long mt = coop::StoreMainThreadId(); return mt != 0 && ::GetCurrentThreadId() == mt; }
TvNotifyFn TvNotify() { return kTvSetVersionRva != 0 ? (TvNotifyFn)(uintptr_t)coop::AddrAbs(kTvSetVersionRva) : 0; }

/* ---- POD reads (SEH; no C++ objects in these functions) ---- */
struct TvTownPod { void* base; void* fac; int playerOwned; };
int TvTownPodRead(void* town, TvTownPod* o)
{
    __try
    {
        o->base = *(void**)((char*)town + 0x40);                      /* RootObjectBase::data - the placed town's own record */
        o->fac = *(void**)((char*)town + 0x10);                       /* RootObjectBase::owner */
        o->playerOwned = (o->fac != 0 && *(long long*)((char*)o->fac + 0x250) != 0) ? 1 : 0;   /* the chooser's own player gate (Faction+0x250) */
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int TvLoadPassPod(void* zm, int* out) { __try { *out = *(char*)((char*)zm + 8) != 0 ? 1 : 0; return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }   /* the chooser's load gate */
int TvClearReplPod(void* town) { __try { *(void**)((char*)town + 0x338) = 0; return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }   /* the applied-version pointer */
int TvQueryCountsPod(void* q, unsigned long long* npc, unsigned long long* standing)
{
    __try
    {   /* decomp_9a6f30: the four term sets' element counts - NPC is +0x20, NPC is NOT +0x60, player ally +0xE0, player enemy +0x120 */
        *npc = *(unsigned long long*)((char*)q + 0x20) + *(unsigned long long*)((char*)q + 0x60);
        *standing = *(unsigned long long*)((char*)q + 0xE0) + *(unsigned long long*)((char*)q + 0x120);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* decomp_9fe6d0: the chooser's list - bucket count +0x18, size +0x20, buckets +0x38, first node = buckets[bucket count];
   node [0] next, [2] the query, byte at [3] the reference's expected answer. */
int TvScratchExpectedPod(void* list, void* q, char* expected)
{
    __try
    {
        if (*(unsigned long long*)((char*)list + 0x20) == 0) return 0;
        const unsigned long long bc = *(unsigned long long*)((char*)list + 0x18);
        void** buckets = *(void***)((char*)list + 0x38);
        void** node = (void**)buckets[bc];
        for (int n = 0; node != 0 && n < 256; ++n)
        {
            if (node[2] == q) { *expected = *(char*)(node + 3); return 1; }
            node = (void**)node[0];
        }
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
char TvIsTrueStripped(void* q, void* a2, void* a3, void* a4, int* fault)
{
    unsigned long long ally = 0, enemy = 0;
    __try
    {
        ally = *(unsigned long long*)((char*)q + 0xE0); enemy = *(unsigned long long*)((char*)q + 0x120);
        *(unsigned long long*)((char*)q + 0xE0) = 0; *(unsigned long long*)((char*)q + 0x120) = 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *fault = 1; return orig_tvIsTrue(q, a2, a3, a4); }
    char r = 0;
    __try { r = orig_tvIsTrue(q, a2, a3, a4); }
    __finally { *(unsigned long long*)((char*)q + 0xE0) = ally; *(unsigned long long*)((char*)q + 0x120) = enemy; }
    return r;
}

/* ---- the placed town, as the readout sees it ---- */
struct TvPlaced { std::string key, repl, fac; float x, y, z; TvPlaced() : x(0), y(0), z(0) {} };
bool TvRead(void* town, TvPlaced* p) { return coop::TownPlacedRead(town, &p->key, &p->repl, &p->fac, &p->x, &p->y, &p->z) && !p->key.empty(); }

void* TvFindData(const std::string& sid)
{
    if (sid.empty() || coop::GameWorldPtr() == 0) return 0;
    return (void*)coop::GameWorldPtr()->gamedata.getData(sid);
}
void* TvFindFaction(const std::string& sid)
{
    if (sid.empty() || coop::GameWorldPtr() == 0 || coop::GameWorldPtr()->factionDirectory == 0) return 0;
    return (void*)coop::GameWorldPtr()->factionDirectory->findFactionById(sid);
}

struct TvDepth { volatile LONG* d; explicit TvDepth(volatile LONG* p) : d(p) { InterlockedIncrement(d); } ~TvDepth() { InterlockedDecrement(d); } };
struct TvIntDepth { int* d; explicit TvIntDepth(int* p) : d(p) { if (d) ++*d; } ~TvIntDepth() { if (d) --*d; } };

/* 1 = this game runs the area at (x, z) as its zone is being switched on here: the area map's holder rule with "loaded here" taken
   as true (the chooser runs exactly when this game switches the zone on). Held by another game answers 0, no fresh map not 1. */
int TvHolderAtActivation(float x, float z)
{
    int held = 0, mine = 0, oth = 0, here = 0, r1 = 0, pr1 = 0, plow = -2, pe = 0;
    coop::AreaViewTS(coop::SectorOf(x, z), &held, &mine, &oth, &here, &r1, &pr1, &plow, &pe);
    return coop::MayInventFromView(held, mine, 1, r1, pr1, coop::MySlotLower(plow), pe) == 1 ? 1 : 0;
}

/* The stored record onto this town: version first, then the owner. 1 = something changed. */
int TvApply(void* town, void* base, const cooptv::TownVer& rec, const TvPlaced& pl, const char* at, int* failed)
{
    const TvNotifyFn notify = TvNotify();
    if (notify == 0) return 0;
    int did = 0;
    if (rec.ver != pl.repl)
    {
        void* v = rec.ver.empty() ? base : TvFindData(rec.ver);
        if (v == 0)
        {
            ++g_tvNoData;
            if (failed != 0) *failed = 1;
            TvLog("NOT applied town='" + pl.key + "' ver=" + TvQ(rec.ver) + " rev=" + TvN(rec.rev) + " - the version is not in this game's data (townOv noData)");
            return 0;
        }
        notify(town, v);
        if (rec.ver.empty()) TvClearReplPod(town);   /* back to the town's own record: exactly "no version" (the engine reads +0x40 then) */
        did = 1;
    }
    if (!rec.fac.empty())
    {
        TvPlaced now;
        if (TvRead(town, &now) && now.fac != rec.fac)
        {
            void* f = TvFindFaction(rec.fac);
            if (f != 0) { void** vt = *(void***)town; ((TvSetFactionFn)vt[0xA0 / 8])(town, f, 0); ++g_tvFacApplied; did = 1; }
            else { ++g_tvFacMissing; if (failed != 0) *failed = 1; }
        }
    }
    if (did)
    {
        ++g_tvApplied;
        if (at[0] == 'l') ++g_tvAppliedLoad; else if (at[0] == 's') ++g_tvAppliedSweep; else ++g_tvAppliedActivate;
        TvPlaced now; TvRead(town, &now);
        TvLog("applied town='" + pl.key + "' ver=" + TvQ(rec.ver) + " fac=" + TvQ(rec.fac) + " rev=" + TvN(rec.rev) + " slot=" + TvN(rec.slot)
              + " at=" + at + " was repl=" + TvQ(pl.repl) + " fac=" + TvQ(pl.fac) + " now repl=" + TvQ(now.repl) + " fac=" + TvQ(now.fac));
    }
    return did;
}

/* A version and owner for this town to the world server when they differ from the record, with a fresh revision (stored + 1).
   `why` is logged; fromSave 1 the seed (its line), 2 a held change - both write revision 1 for a town with no record. cooptv::kTvPubSent / kTvPubNothing (nothing to say, or the town is stopped) / kTvPubCannot (no link, encode or send). */
int TvPublishState(const std::string& key, const std::string& ver, const std::string& fac, const char* why, int fromSave = 0, unsigned int noRecResets = 0)
{
    if (g_tvNoRepublish.count(key) != 0) return cooptv::kTvPubNothing;   /* the world server cannot store this town: no rewrite on every visit */
    std::map<std::string, cooptv::TownVer>::const_iterator it = g_tvCache.find(key);
    const int have = it != g_tvCache.end() ? 1 : 0;
    const unsigned int rev = cooptv::TvPublishRev(have, have ? it->second : cooptv::TownVer(), ver, fac, fromSave != 0 ? 1 : 0);
    if (rev == 0) return cooptv::kTvPubNothing;
    if (!coop::StoreTownVerLinkUp()) { ++g_tvPublishNoLink; return cooptv::kTvPubCannot; }
    cooptv::TownVer w; w.key = key; w.ver = ver; w.fac = fac; w.rev = rev; w.slot = coop::StoreMySlot();
    w.resets = cooptv::TvResetsFor(have, have ? it->second : cooptv::TownVer(), ver, noRecResets);   /* T-1575 G4: raised with a new version */
    std::vector<char> b;
    if (!cooptv::TvEncode(&b, cooptv::kTvWrite, w)) { ++g_tvEncodeFailed; return cooptv::kTvPubCannot; }
    if (!coop::StoreSendTownVer(b)) { ++g_tvSendFailed; return cooptv::kTvPubCannot; }
    g_tvCache[key] = w; g_tvMine[key] = w; ++g_tvPublished;   /* pending until the world server is seen to hold it */
    TvLog("published town='" + key + "' ver=" + TvQ(w.ver) + " fac=" + TvQ(w.fac) + " rev=" + TvN(w.rev) + " resets=" + TvN(w.resets) + " slot=" + TvN(w.slot) + " by=holder (" + why + ")");
    if (fromSave == 1)   /* T-1429 F2380 A: about 5 full lines a minute per town, refilling - never a whole-run cap (TvLog's budget is one) */
        SW_RATELOG(s_rlTvSeedSave, "[TOWNOV] TOWN_VER published from the save", swlogbudget::KeyOf(key.c_str()), key.c_str(),
                   "[TOWNOV] TOWN_VER published from the save " + key + " (no record) ver=" + TvQ(w.ver) + " fac=" + TvQ(w.fac) + " rev=" + TvN(w.rev) + " slot=" + TvN(w.slot));
    return cooptv::kTvPubSent;
}
/* The town's version and owner as they are now (TvPublishState). */
int TvPublish(void* town, const std::string& key, const char* why, int fromSave = 0)
{
    TvPlaced after;
    if (!TvRead(town, &after) || after.key != key) return cooptv::kTvPubNothing;
    return TvPublishState(key, after.repl, after.fac, why, fromSave);
}

/* T-1429 review fold 1: WHAT THE WORLD SERVER'S AREA MAP NAMES for the town's write area (cooptv::TvKeySector - the area the world
   server judges by): *me 1 = this game, *other 1 = another game; both 0 = nobody, no fresh map, a frozen area or no key position. */
void TvMapNames(const std::string& key, int* me, int* other)
{
    *me = 0; *other = 0;
    int sx = 0, sy = 0;
    if (!cooptv::TvKeySector(key, &sx, &sy)) return;
    coop::Sector s; s.x = sx; s.y = sy;
    int held = -1, mine = -1;
    coop::AreaViewTS(s, &held, &mine, 0, 0, 0, 0);
    *me = mine == 1 ? 1 : 0; *other = (mine != 1 && held == 1) ? 1 : 0;
}

/* A held change ends because the area map names another game: its stored record goes on - the sweep where the town is not loaded
   here, else its next switch-on (TownVerChoose: the record applied, then the "built with" note's rebuild). Nothing stored: the named
   holder seeds one (TvSeedDue). */
void TvHeldApplied(const std::string& key)
{
    ++g_tvHeldApplied;
    std::map<std::string, cooptv::TownVer>::const_iterator rec = g_tvCache.find(key);
    if (rec != g_tvCache.end()) g_tvPending.insert(key);
    SW_RATELOG(s_rlTvHeldApplied, "[TOWNOV] TOWN_VER pending: another holder named", swlogbudget::KeyOf(key.c_str()), key.c_str(),
               "[TOWNOV] TOWN_VER pending " + key + ": another holder named, stored record applied ("
               + (rec != g_tvCache.end() ? "rev=" + TvN(rec->second.rev) + " ver=" + TvQ(rec->second.ver) + " fac=" + TvQ(rec->second.fac)
                                           + " - at once where the town is not loaded here, else at its next switch-on"
                                         : std::string("none stored yet - the named holder publishes one")) + ")");
}

/* T-1429 review fold 1: THIS GAME'S CHANGE TO A TOWN (version and owner as the engine left it), written only when the area map names
   this game the holder of the town's write area. Nobody named (the load window) -> HELD, decided by the next area map (TownVerTick);
   another game named -> nothing written and the stored record goes on. */
void TvWriteAsHolder(void* town, const std::string& key, const char* why, int decided = 0)   /* decided 1: the chooser just switched the version here */
{
    TvPlaced now;
    if (!TvRead(town, &now) || now.key != key || g_tvNoRepublish.count(key) != 0) return;
    std::map<std::string, cooptv::TownVer>::const_iterator it = g_tvCache.find(key);
    const int have = it != g_tvCache.end() ? 1 : 0;
    if (cooptv::TvPublishRev(have, have ? it->second : cooptv::TownVer(), now.repl, now.fac) == 0) { g_tvHeld.erase(key); return; }   /* the record already says it */
    int me = 0, other = 0; TvMapNames(key, &me, &other);
    const int step = cooptv::TvHeldStep(me, other);
    if (step == cooptv::kTvHeldApply) { g_tvHeld.erase(key); TvHeldApplied(key); return; }
    if (step == cooptv::kTvHeldSend && TvPublishState(key, now.repl, now.fac, why, 0, decided ? 1u : 0u) == cooptv::kTvPubSent) { g_tvHeld.erase(key); return; }
    cooptv::TownVer h; h.key = key; h.ver = now.repl; h.fac = now.fac;   /* nobody named, or named and not sent (no link): held, never dropped */
    h.resets = decided ? 1u : 0u;   /* the count it carries where no record is stored (TvResetsNow) */
    g_tvHeld[key] = h; ++g_tvHeldMade;
    if (step == cooptv::kTvHeldWait)
        SW_RATELOG(s_rlTvHeldWait, "[TOWNOV] TOWN_VER pending: no holder named yet", swlogbudget::KeyOf(key.c_str()), key.c_str(),
                   "[TOWNOV] TOWN_VER pending " + key + ": no holder named yet - ver=" + TvQ(h.ver) + " fac=" + TvQ(h.fac) + " held until the area map names a holder (" + why + ")");
}

/* The held changes, at the first area map after one was held (TownVerAreaMap - the event; no clock), once the world server's whole
   list is here (the cache is its truth, so the fresh revision is right): cooptv::TvHeldStep for each. */
void TvHeldPass()
{
    if (!g_tvHeldMapDue || !g_tvListComplete) return;
    g_tvHeldMapDue = 0;
    for (std::map<std::string, cooptv::TownVer>::iterator it = g_tvHeld.begin(); it != g_tvHeld.end(); )
    {
        const std::string key = it->first;
        int me = 0, other = 0; TvMapNames(key, &me, &other);
        const int step = cooptv::TvHeldStep(me, other);
        if (step == cooptv::kTvHeldWait) { ++it; continue; }
        if (step == cooptv::kTvHeldApply) { g_tvHeld.erase(it++); TvHeldApplied(key); continue; }
        const cooptv::TownVer h = it->second;
        const int sent = TvPublishState(key, h.ver, h.fac, "held until the area map named this game", 2, h.resets);   /* 2: a town with no record gets one even at its normal version (a held seed), no seed line */
        if (!cooptv::TvQueueEnds(sent)) { ++it; continue; }   /* could not be sent: held for the next area map */
        g_tvHeld.erase(it++);
        if (sent != cooptv::kTvPubSent) continue;   /* the record already says it */
        ++g_tvHeldSent;
        g_tvPending.insert(key);   /* the town takes what was sent where it is not loaded here (an activation since may have put the old record on) */
        SW_RATELOG(s_rlTvHeldSent, "[TOWNOV] TOWN_VER pending: sent as holder", swlogbudget::KeyOf(key.c_str()), key.c_str(),
                   "[TOWNOV] TOWN_VER pending " + key + ": sent as holder - ver=" + TvQ(h.ver) + " fac=" + TvQ(h.fac) + " rev=" + TvN(g_tvCache[key].rev));
    }
}

/* A link's whole list is here: this game's own writes it did not confirm were lost on the way (the link dropped first) and go again
   with their revision; the world server's revision rule decides each (a refusal brings the stored record). They stay pending. */
void TvResendMine()
{
    for (std::map<std::string, cooptv::TownVer>::const_iterator it = g_tvMine.begin(); it != g_tvMine.end(); ++it)
    {
        if (!coop::StoreTownVerLinkUp()) { ++g_tvPublishNoLink; return; }
        std::vector<char> b;
        if (!cooptv::TvEncode(&b, cooptv::kTvWrite, it->second)) { ++g_tvEncodeFailed; continue; }
        if (!coop::StoreSendTownVer(b)) { ++g_tvSendFailed; return; }
        ++g_tvResent;
        TvLog("sent again town='" + it->first + "' ver=" + TvQ(it->second.ver) + " fac=" + TvQ(it->second.fac) + " rev=" + TvN(it->second.rev)
              + " - the world server's list did not hold this game's write (townOv resent)");
    }
}

/* T-1498 (F2215 A): the query's two named-character lists, read the engine's way (build/decomp_9a6f30.txt:18-34 and :101-158): "NPC is"
   bucket count +0x18, count +0x20, buckets +0x38; "NPC is NOT" +0x58, +0x60, +0x78; the walk starts at buckets[bucket count] and
   follows node[0]; node[2] = the named character's record, int at node+0x18 = the wanted state; the "player did it" byte +0x140.
   1 = read (at most kTvNpcMax terms, and each list's walk agrees with its own count); 0 = not read - the caller takes today's road. */
const int kTvNpcMax = 64;
struct TvNpcPod { void* gd[kTvNpcMax]; int wanted[kTvNpcMax]; int isList[kTvNpcMax]; int n; int playerFlag; };
int TvNpcTermsPod(void* q, TvNpcPod* o)
{
    __try
    {
        o->n = 0;
        o->playerFlag = *(char*)((char*)q + 0x140) != 0 ? 1 : 0;
        for (int l = 0; l < 2; ++l)
        {
            const size_t base = (l == 0) ? 0x18 : 0x58;   /* the list's bucket count; its element count is +8, its buckets +0x20 */
            const unsigned long long cnt = *(unsigned long long*)((char*)q + base + 8);
            if (cnt == 0) continue;
            const unsigned long long bc = *(unsigned long long*)((char*)q + base);
            void** buckets = *(void***)((char*)q + base + 0x20);
            if (buckets == 0) return 0;
            unsigned long long seen = 0;
            for (void** node = (void**)buckets[bc]; node != 0; node = (void**)node[0])
            {
                if (o->n >= kTvNpcMax) return 0;
                o->gd[o->n] = node[2]; o->wanted[o->n] = *(int*)(node + 3); o->isList[o->n] = (l == 0) ? 1 : 0;
                ++o->n; ++seen;
            }
            if (seen != cnt) return 0;
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* T-1498 (F2215 A): 1 = the world state's named-character terms were answered from the world's values (*answer); 0 = today's road.
   For a world state with any NPC term this is its whole answer inside the chooser: owner decision 260 ignores the standing terms
   (TvIgnoreAction: kTvEngine with no standing term is the NPC terms alone, kTvStripped is the engine with the standing terms emptied).
   Nothing is written into the engine's table (its writers run on worker threads). */
int TvWorldAnswer(void* q, int ask, char* answer)
{
    long long* c = ask ? g_tvWAsk : g_tvW;
    ++c[0];
    if (!coop::WsWorldValuesIn()) { ++c[7]; return 0; }
    TvNpcPod pod;
    if (!TvNpcTermsPod(q, &pod) || pod.n == 0) { ++c[4]; return 0; }
    cooptv::TvNpcTerm terms[kTvNpcMax];
    std::string differ[kTvNpcMax]; int differN = 0;
    for (int i = 0; i < pod.n; ++i)
    {
        char sid[64]; sid[0] = 0;
        if (coop::WsRecordSid(pod.gd[i], sid, 64) == 0 || sid[0] == 0) { ++c[4]; return 0; }
        sid[63] = 0;
        int st = 1, pi = 0;
        if (!coop::WsWorldValue(sid, &st, &pi)) ++c[3];
        terms[i].isList = pod.isList[i]; terms[i].wanted = pod.wanted[i]; terms[i].state = st; terms[i].playerInvolved = pi;
        const int own = coop::WsOwnStateOf(pod.gd[i]);
        if (own < 0) ++c[8];
        else if (own != st) differ[differN++] = "sid=" + std::string(sid) + " own=" + TvN(own) + " world=" + TvN(st);
    }
    *answer = (char)cooptv::TvNpcTermsHold(terms, (size_t)pod.n, pod.playerFlag);
    ++c[1];
    if (differN > 0) ++c[2];
    for (int i = 0; i < differN && g_tvWorldLogBudget > 0; ++i)
    {
        --g_tvWorldLogBudget;
        DebugLog("[TOWNOV] world-value answer: town=" + TvQ(g_tvCurKey) + " " + differ[i] + " -> " + (*answer ? "true" : "false") + (ask ? " (version ask)" : "")
                 + (g_tvWorldLogBudget == 0 ? " (line cap reached - tvWorld differed counts the rest)" : ""));
    }
    return 1;
}

/* T-1498 CLASS FIX (F2223 design A) - isTrue OUTSIDE THE TOWN CHOOSER (raid start check, squad chooser, dialogue conditions, every
   other caller, on ANY thread): the named-character terms from the world's values (worldstate.cpp WsWorldSnapGet, the any-thread
   snapshot); held -> the ally / enemy terms judged as the engine judges them, the query only read (decomp_9a6f30:39-73: per entry the engine's
   own tests on the entry's faction relations +0x78 against THIS game's player faction PlayerInterface+0x2A0 - FactionRelations
   0x6B22E0 "is ally" for the ally list, 0x6B2380 "treats as enemy" for the enemy list - each must equal the entry's expected byte);
   the query object is never written (TvIsTrueStripped's emptying is main-thread-only and stays inside the chooser). Before the
   download, an unread query, no named-character term or a named character without a world row: the engine's road (counted).
   cooptv::TvOutsideAnswer is the rule. Owner choices assumed (decisions 1934 / 1935): dialogue conditions follow the world like every
   other caller; owner 260 applies inside the chooser only.
   WHOSE STANDING. The ally / enemy terms are judged against this game's own player - for raids, squads, this game's own talks and a talk
   between two NPCs. Only while this thread tests a line for another player's character (g_tvTalkerTls, set by speech.cpp
   LineTestEngine; owner decision 2292) are they judged against that player's faction: this game holds that player's standing in each
   faction's relations beside its own player's. The engine's road is then judged in two parts (TvEngineRoad, cooptv::TvTalkerAnswer): a
   failing standing answers 0; a holding one leaves the named-character terms to the engine, asked on a copy of the query without the
   two standing lists. What cannot be read keeps the engine's answer (counted). */
unsigned long long kTvIsAllyRva = 0;    coop::AddrReg kTvIsAllyRva_reg("FactionRelations_isAlly", &kTvIsAllyRva, coop::kAddrUseCallOnly);                 /* Steam_1.0.65 0x6B22E0, Steam_1.0.68 0x6B2630 */
unsigned long long kTvIsEnemyRva = 0;   coop::AddrReg kTvIsEnemyRva_reg("FactionRelations_treatsAsEnemy", &kTvIsEnemyRva, coop::kAddrUseCallOnly);   /* Steam_1.0.65 0x6B2380, Steam_1.0.68 0x6B26D0 */
unsigned long long kTvPlayerIfaceRva = 0; coop::AddrReg kTvPlayerIfaceRva_reg("PlayerInterfaceGlobal", &kTvPlayerIfaceRva);                         /* a POINTER VARIABLE; Steam_1.0.65 0x2133630 */
/* per caller class (cooptv::kTvCallRaidStart / kTvCallRaidFinder / kTvCallOther), ANY THREAD (interlocked): [0] asked (a query with a
   named-character term) [1] answered (from the world) [2] differed (the world answer is not the engine's) [3] beforeDownload [4] unreadable
   (the query, a standing term or the player faction unread) [5] noRow (a named character without a world row) [6] noNpcTerm (no
   named-character term at all: the engine, not counted in asked) */
volatile LONG64 g_tvOut[cooptv::kTvCallClasses][7];
volatile LONG g_tvOutLogBudget = 40;
/* world states with an ally / enemy term, asked for another player's character, ANY THREAD (interlocked): [0] asked [1] answered (by the
   talker's standing) [2] differed (this game's own player's standing would have answered otherwise) [3] engineNamed (the named-character
   terms asked of the engine alone) [4] unreadable (the engine's answer kept) */
volatile LONG64 g_tvOutTalker[5];
DWORD g_tvTalkerTls = TLS_OUT_OF_INDEXES;   /* per thread: the TvTalker of the line test running now, 0 none (TlsAlloc, not __declspec(thread): this DLL is loaded after the process started) */
const coop::TvTalker* TvTalkerNow() { return g_tvTalkerTls != TLS_OUT_OF_INDEXES ? (const coop::TvTalker*)::TlsGetValue(g_tvTalkerTls) : 0; }
/* One world state judged for the talker tk: w = the answer (kTvOutEngine: not read), engine = the answer by this game's own player. ANY
   THREAD: FindSpawnedUid is address compares, DebugLog takes the log's own lock. */
void TvTalkerNote(const coop::TvTalker* tk, int engine, int w)
{
    ::InterlockedIncrement64(&g_tvOutTalker[0]);
    if (w == cooptv::kTvOutEngine) { ::InterlockedIncrement64(&g_tvOutTalker[4]); return; }
    ::InterlockedIncrement64(&g_tvOutTalker[1]);
    if (engine == w) return;
    const LONG64 n = ::InterlockedIncrement64(&g_tvOutTalker[2]);
    if (n > 20 && n % 100 != 0) return;   /* the first 20, then every 100th */
    const unsigned int uid = coop::FindSpawnedUid(tk->who);
    char u[16]; std::sprintf(u, "%u", uid);
    char b[160];
    std::sprintf(b, "[TALK] standing check uid=%s engine=%d answered=%d (the talker's own standing decides)", uid != 0 ? u : "?", engine, w);
    DebugLog(b);
}
/* The query's named-character terms alone, as the engine judges them (cooptv::TvNamedAlone: asked on a copy, so the engine's own object
   stays untouched on any thread). 1 / 0, -1 a read faulted. */
int TvNamedAlonePod(void* q, void* a2, void* a3, void* a4)
{
    __try { return cooptv::TvNamedAlone(q, orig_tvIsTrue, a2, a3, a4); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* 1 = read; *held = the ally / enemy terms all hold for the faction `fac`, 0 = this game's player faction (1 when there are none). The query is
   not written; a listed faction with no relation row for that player gets the engine's default one from the engine's own test (0x6B4910). */
int TvStandingHoldPod(void* q, void* a3, void* a4, void* fac, int* held)
{
    const cooptv::TvIsAllyFn isAlly = kTvIsAllyRva != 0 ? (cooptv::TvIsAllyFn)(uintptr_t)coop::AddrAbs(kTvIsAllyRva) : 0;
    const cooptv::TvIsEnemyFn isEnemy = kTvIsEnemyRva != 0 ? (cooptv::TvIsEnemyFn)(uintptr_t)coop::AddrAbs(kTvIsEnemyRva) : 0;
    const unsigned long long ifaceAt = kTvPlayerIfaceRva != 0 ? coop::AddrAbs(kTvPlayerIfaceRva) : 0;
    __try
    {
        void* pf = fac;
        if (pf == 0 && ifaceAt != 0)
        {
            void* iface = *(void**)(uintptr_t)ifaceAt;
            if (iface != 0) pf = *(void**)((char*)iface + 0x2A0);   /* the engine reads the same pointer (decomp_9a6f30: DAT_142133630 + 0x2a0) */
        }
        return cooptv::TvStandingWalk(q, pf, isAlly, isEnemy, a3, a4, held);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The engine's own answer; for a talker (tk, 0 none) the ally / enemy terms by the talker's faction instead and, with `named`, the
   named-character terms still by the engine. */
char TvEngineRoad(void* q, void* a2, void* a3, void* a4, const coop::TvTalker* tk, int named)
{
    const char e = orig_tvIsTrue(q, a2, a3, a4);
    if (tk == 0) return e;
    int held = 0, names = 1;
    if (!TvStandingHoldPod(q, a3, a4, tk->fac, &held)) held = -1;
    if (held == 1 && named) { ::InterlockedIncrement64(&g_tvOutTalker[3]); names = TvNamedAlonePod(q, a2, a3, a4); }
    const int w = cooptv::TvTalkerAnswer(held, names);
    TvTalkerNote(tk, e != 0 ? 1 : 0, w);
    return w == cooptv::kTvOutEngine ? e : (char)w;
}
char TvOutsideIsTrue(void* q, void* a2, void* a3, void* a4, const void* ret)
{
    const int cls = coop::WsRaidCaller(ret);
    volatile LONG64* c = g_tvOut[cls];
    unsigned long long npc = 0, standing = 0;
    if (q == 0 || !TvQueryCountsPod(q, &npc, &standing)) { ::InterlockedIncrement64(&c[4]); return orig_tvIsTrue(q, a2, a3, a4); }
    const coop::TvTalker* const tk = standing != 0 ? TvTalkerNow() : 0;   /* 0: nobody's standing is asked, or this game's own player's */
    if (npc == 0) { ::InterlockedIncrement64(&c[6]); return TvEngineRoad(q, a2, a3, a4, tk, 0); }
    ::InterlockedIncrement64(&c[0]);
    if (!coop::WsWorldSnapIn()) { ::InterlockedIncrement64(&c[3]); return TvEngineRoad(q, a2, a3, a4, tk, 1); }
    TvNpcPod pod;
    if (!TvNpcTermsPod(q, &pod) || pod.n == 0) { ::InterlockedIncrement64(&c[4]); return TvEngineRoad(q, a2, a3, a4, tk, 1); }
    cooptv::TvNpcTerm terms[kTvNpcMax]; int hasRow[kTvNpcMax];
    for (int i = 0; i < pod.n; ++i)
    {
        int st = 1, pi = 0;
        const int has = coop::WsWorldSnapGet(pod.gd[i], &st, &pi);
        if (has < 0) { ::InterlockedIncrement64(&c[3]); return TvEngineRoad(q, a2, a3, a4, tk, 1); }   /* the snapshot went out meanwhile (a teardown) */
        terms[i].isList = pod.isList[i]; terms[i].wanted = pod.wanted[i]; terms[i].state = st; terms[i].playerInvolved = pi; hasRow[i] = has;
    }
    int rows = 1;
    for (int i = 0; i < pod.n; ++i) if (!hasRow[i]) rows = 0;
    if (tk != 0 && !rows) { ::InterlockedIncrement64(&c[5]); return TvEngineRoad(q, a2, a3, a4, tk, 1); }   /* the talker's standing is read there, once */
    int standHeld = 1;
    const int named = cooptv::TvNpcTermsHold(terms, (size_t)pod.n, pod.playerFlag);
    if (named && standing != 0 && !TvStandingHoldPod(q, a3, a4, tk != 0 ? tk->fac : 0, &standHeld))
    {
        ::InterlockedIncrement64(&c[4]);
        if (tk != 0) TvTalkerNote(tk, 0, cooptv::kTvOutEngine);
        return orig_tvIsTrue(q, a2, a3, a4);
    }
    const int w = cooptv::TvOutsideAnswer(1, terms, hasRow, (size_t)pod.n, pod.playerFlag, standHeld);
    if (w == cooptv::kTvOutEngine) { ::InterlockedIncrement64(&c[5]); return orig_tvIsTrue(q, a2, a3, a4); }
    ::InterlockedIncrement64(&c[1]);
    int own = w;   /* the world's named characters with this game's own player's standing: what a talker's standing is compared with */
    if (tk != 0)
    {
        int ownHeld = 1;
        if (named && TvStandingHoldPod(q, a3, a4, 0, &ownHeld)) own = ownHeld;
        TvTalkerNote(tk, own, w);
    }
    const char e = orig_tvIsTrue(q, a2, a3, a4);   /* the engine's own answer, as the engine would have read it here: for `differed` and the line only */
    if ((e != 0 ? 1 : 0) != own)
    {
        ::InterlockedIncrement64(&c[2]);
        const LONG left = ::InterlockedDecrement(&g_tvOutLogBudget);
        if (left >= 0)
        {
            std::string terms_s;
            const int onMain = TvOnMain() ? 1 : 0;   /* this game's own value per character is read on the main thread only (E19) */
            for (int i = 0; i < pod.n && i < 4; ++i)
            {
                char sid[64]; sid[0] = 0;
                if (coop::WsRecordSid(pod.gd[i], sid, 64) == 0) sid[0] = 0;
                sid[63] = 0;
                terms_s += " sid=" + std::string(sid[0] ? sid : "?") + " world=" + TvN(terms[i].state) + (onMain ? " own=" + TvN(coop::WsOwnStateOf(pod.gd[i])) : std::string(""));
            }
            DebugLog("[TOWNOV] world-value answer (outside the chooser): caller=" + std::string(cooptv::TvCallName(cls)) + terms_s + " engine=" + TvN(e != 0 ? 1 : 0) + " -> " + (own ? "true" : "false")
                     + (onMain ? "" : " (off the main thread)") + (left == 0 ? " (line cap reached - tvOut differed counts the rest)" : ""));
        }
    }
    return (char)w;
}

/* THE ORDER (pinned by the suite): inside the town chooser on the main thread - the chooser road above, unchanged; every other call
   - the outside road. The caller's return address is taken here, the detour's own frame (the hook jumps in from the engine's call). */
char detour_tvIsTrue(void* q, void* a2, void* a3, void* a4)
{
    if (g_tvChooserDepth <= 0 || q == 0 || !TvOnMain()) return TvOutsideIsTrue(q, a2, a3, a4, _ReturnAddress());
    const int ask = g_tvAskDepth > 0 ? 1 : 0;   /* T-640 D1 fold 1: a version ask counts in its own fields, not in the real loads' */
    unsigned long long npc = 0, standing = 0;
    if (!TvQueryCountsPod(q, &npc, &standing)) { ++(ask ? g_tvAskQueryFault : g_tvQueryFault); return orig_tvIsTrue(q, a2, a3, a4); }
    if (npc != 0)
    {   /* T-1498 (F2215 A): named-character terms - the world's values decide; an unread query or no download takes today's road below */
        char w = 0;
        if (TvWorldAnswer(q, ask, &w)) return w;
    }
    const int act = cooptv::TvIgnoreAction(npc, standing);
    if (act == cooptv::kTvEngine) return orig_tvIsTrue(q, a2, a3, a4);
    if (act == cooptv::kTvExpected)
    {
        char e = 0;
        if (g_tvScratch != 0 && TvScratchExpectedPod(g_tvScratch, q, &e)) { ++(ask ? g_tvAskStandingOnly : g_tvStandingOnly); return e; }
        ++(ask ? g_tvAskScratchMiss : g_tvScratchMiss); return orig_tvIsTrue(q, a2, a3, a4);
    }
    ++(ask ? g_tvAskStandingStripped : g_tvStandingStripped);
    int fault = 0; const char r = TvIsTrueStripped(q, a2, a3, a4, &fault);
    if (fault) ++(ask ? g_tvAskQueryFault : g_tvQueryFault);
    return r;
}
/* T-640 D1: the chooser's own test of one candidate, on the list the engine just cleared and the fill just filled (decomp_9fe6d0:
   every node's query answered by isTrue - here through detour_tvIsTrue, so owner decision 260 is in force exactly as at an
   activation - must equal the node's expected byte; the first mismatch fails the candidate). 1 = read; *holds = all met. */
int TvAskHoldsPod(void* list, int* holds)
{
    __try
    {
        *holds = 1;
        const unsigned long long bc = *(unsigned long long*)((char*)list + 0x18);
        void** buckets = *(void***)((char*)list + 0x38);
        if (*(unsigned long long*)((char*)list + 0x20) == 0 || buckets == 0) return 1;   /* nothing to meet: the engine's loop runs no test */
        void** node = (void**)buckets[bc];
        int n = 0;
        for (; node != 0 && n < 256; ++n)
        {
            if (detour_tvIsTrue(node[2], 0, 0, 0) != *(char*)(node + 3)) { *holds = 0; return 1; }
            node = (void**)node[0];
        }
        return node == 0 ? 1 : 0;   /* a list longer than 256 is not read as met */
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int TvCurVerPod(void* town, void** cur) { __try { *cur = *(void**)((char*)town + 0x338); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }   /* the chooser's own skip of the current version */
/* One candidate during an ask: the engine's fill on its own list (it cleared the list just before), then the chooser's test here.
   Always 0 to the engine, so it skips every candidate: nothing is switched and the town is not listed (decomp_9fe6d0: the version
   setter and the +0x168148 insert run only when a candidate was collected). */
char TvAskCandidate(void* list, void* gd, void* name, void* a4)
{
    if (orig_tvSetupFrom(list, gd, name, a4) == 0) return 0;   /* the engine skips it too: no world state read for this version */
    void* cur = 0;
    if (g_tvAskTown == 0 || !TvCurVerPod(g_tvAskTown, &cur)) { ++g_tvAskFault; return 0; }
    if (gd == cur) return 0;                                    /* the version the town has now is never a switch */
    g_tvScratch = list;                                         /* detour_tvIsTrue's expected-answer read (decision 260) */
    int holds = 0;
    if (!TvAskHoldsPod(list, &holds)) { ++g_tvAskFault; return 0; }
    ++g_tvAskTested;
    if (holds) ++g_tvAskWould;
    return 0;
}
char detour_tvSetupFrom(void* list, void* gd, void* name, void* a4)
{
    if (g_tvChooserDepth > 0 && TvOnMain())
    {
        if (g_tvAskDepth > 0) return TvAskCandidate(list, gd, name, a4);   /* T-640 D1: test only, never a candidate */
        /* a game that does not run the area lets no candidate qualify: the engine neither switches nor lists the town as decided
           (decomp_9fe6d0: a 0 here skips the candidate; notifyRepopulation and the +0x168148 insert run only when one qualified) */
        if (g_tvRefuseDepth > 0) { ++g_tvNonHolderSkipped; return 0; }
        g_tvScratch = list;
    }
    return orig_tvSetupFrom(list, gd, name, a4);
}

#ifdef SW_DEV_BUILD
/* T-1498 class fix - TEST-ONLY lever `raidcheck <faction id>` (DEV build, MAIN THREAD from the command channel; read only): for each
   raid kind of the faction's war manager, the engine's own asks as the war update makes them (the `raidnow` reads, towngen.cpp
   RaidNowStartPod): the finder (kind vt+0x00, 0x9C4FB0), the score (vt+0x08, 0x9C4870) when a target was found, and the start check
   (vt+0x10, 0x9C4000) - all three now answer each special leader from the world's values (worldstate.cpp detour_getState) - and per
   special leader (kind +0x90 count, +0x98 array, decomp_9c4000:22-55) its id, the world's value and this game's own. Nothing is
   started or written. Offsets as towngen.cpp's raid reads (Faction +0x88 war manager; war manager +0xD8 kinds, +0xE0 array; kind
   +0x11 enabled, +0x138 record). */
const int kTvRcKinds = 32, kTvRcLeaders = 8;
struct TvRcKind { void* k; void* kgd; int enabled, hasTarget, may, nLead; float score; void* lead[kTvRcLeaders]; };
struct TvRcRead { void* pf; int kinds; TvRcKind kind[kTvRcKinds]; int stage; };
typedef void* (*TvRcFindFn)(void* kind, void* playerFaction, void* outSlot);
typedef float (*TvRcScoreFn)(void* kind, void* playerFaction, void* target);
typedef char (*TvRcMayFn)(void* kind);
int TvRaidCheckPod(void* faction, TvRcRead* r)
{
    const unsigned long long ifaceAt = kTvPlayerIfaceRva != 0 ? coop::AddrAbs(kTvPlayerIfaceRva) : 0;
    if (ifaceAt == 0) return -5;
    r->stage = 1;
    __try
    {
        void* iface = *(void**)(uintptr_t)ifaceAt;
        if (iface == 0) return -5;
        r->pf = *(void**)((char*)iface + 0x2A0);
        if (r->pf == 0) return -5;
        void* wm = *(void**)((char*)faction + 0x88);
        if (wm == 0) return -1;
        r->kinds = *(const int*)((const char*)wm + 0xD8);
        void* const* arr = *(void* const* const*)((const char*)wm + 0xE0);
        if (r->kinds < 0 || r->kinds > kTvRcKinds || (r->kinds > 0 && arr == 0)) return -3;
        r->stage = 2;
        for (int i = 0; i < r->kinds; ++i)
        {
            TvRcKind& o = r->kind[i];
            o.k = arr[i]; o.kgd = 0; o.enabled = 0; o.hasTarget = 0; o.may = -1; o.nLead = 0; o.score = 0.0f;
            if (o.k == 0) continue;
            o.kgd = *(void**)((char*)o.k + 0x138);
            o.enabled = *((const char*)o.k + 0x11) != 0 ? 1 : 0;
            const unsigned int nl = *(const unsigned int*)((const char*)o.k + 0x90);
            void* const* la = *(void* const* const*)((const char*)o.k + 0x98);
            for (unsigned int j = 0; j < nl && j < (unsigned int)kTvRcLeaders && la != 0; ++j) o.lead[o.nLead++] = la[j];
            void* const* kvt = *(void* const* const*)o.k;
            unsigned long long slot[2] = { 0, 0 };
            void* t = ((TvRcFindFn)kvt[0])(o.k, r->pf, slot);
            o.hasTarget = t != 0 ? 1 : 0;
            if (t != 0) o.score = ((TvRcScoreFn)kvt[1])(o.k, r->pf, t);
            o.may = ((TvRcMayFn)kvt[2])(o.k) != 0 ? 1 : 0;
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
#endif

void TvHook(unsigned long long rva, void* detour, void** orig, const char* what)
{
    const unsigned long long abs = rva != 0 ? coop::AddrAbs(rva) : 0;
    if (abs == 0) { ErrorLog(std::string("[TOWNOV] ") + what + " is not in the address table - NOT HOOKED (town versions run as the engine alone)"); return; }
    const coop::HookStatus s = coop::AddHook((void*)(uintptr_t)abs, detour, orig);
    DebugLog(std::string("[TOWNOV] ") + what + (s == coop::SUCCESS ? " AddHook SUCCESS" : " AddHook FAILED"));
    if (s != coop::SUCCESS) *orig = 0;
}

/* Areas whose file was read off the main thread: forgotten here, on the main thread, before any note is taken or written. */
void TvDrainUnknown()
{
    if (::InterlockedExchange(&g_tvUnknownPending, 0) == 0) return;
    for (int a = 0; a < 4096; ++a) if (::InterlockedExchange(&g_tvAreaUnknown[a], 0) != 0) g_tvBook.Forget(a);
}
/* THE "BUILT WITH" NOTE of the area read last, for this town: 1 = the chooser's first call for it since that read */
int TvNoteTake(const std::string& key, int* has, std::string* ver, int* resets = 0) { TvDrainUnknown(); return g_tvBook.Take(key, has, ver, resets); }   /* *resets: the note's count (cooptv::kTvNoCount = none) */
/* T-1575 G4, MAIN THREAD: the reset count this game knows for the placed town now (cooptv::TvResetsFor) - a change decided here and
   held counts over the stored record; -1 = no record of the town here */
int TvResetsNow(const std::string& key)
{
    const std::map<std::string, cooptv::TownVer>::const_iterator h = g_tvHeld.find(key);
    const std::map<std::string, cooptv::TownVer>::const_iterator c = g_tvCache.find(key);
    if (h != g_tvHeld.end()) return (int)cooptv::TvResetsFor(c != g_tvCache.end() ? 1 : 0, c != g_tvCache.end() ? c->second : cooptv::TownVer(), h->second.ver, h->second.resets);
    if (c != g_tvCache.end()) return (int)c->second.resets;
    return -1;
}
/* T-1575 G4 review fold 5, MAIN THREAD: the version TvResetsNow's count belongs to (a held change's, else the stored record's); 0 = no
   record of the town here */
int TvVerNow(const std::string& key, std::string* ver)
{
    const std::map<std::string, cooptv::TownVer>::const_iterator h = g_tvHeld.find(key);
    if (h != g_tvHeld.end()) { *ver = h->second.ver; return 1; }
    const std::map<std::string, cooptv::TownVer>::const_iterator c = g_tvCache.find(key);
    if (c != g_tvCache.end()) { *ver = c->second.ver; return 1; }
    return 0;
}
/* T-1575 G4 review fold 4, MAIN THREAD: the reset count version `ver` carries over the record this game holds (cooptv::TvResetsFor: the
   stored count, raised by one for another version) - what this holder's copy is built with when it rebuilt the area for a version
   whose write it skipped (an apply that failed, a town the world server cannot store); a held change or no record here -> TvResetsNow */
int TvResetsIfWritten(const std::string& key, const std::string& ver)
{
    const std::map<std::string, cooptv::TownVer>::const_iterator c = g_tvCache.find(key);
    if (g_tvHeld.count(key) != 0 || c == g_tvCache.end()) return TvResetsNow(key);
    return (int)cooptv::TvResetsFor(1, c->second, ver, 0u);
}
/* T-1575 G4 review fold 5, MAIN THREAD: the reset count the town's buildings in `area` are built with, read against the count known now
   (cooptv::TvBuiltResolve: a copy built before any count is count 0 of a count-0 record of its version); 0 = not known */
int TvBuiltNow(int area, const std::string& key, int* n)
{
    if (!g_tvBook.BuiltResets(area, key, n)) return 0;
    std::string bv, vn;
    if (*n == cooptv::kTvBuiltBeforeAny && g_tvBook.BuiltVer(area, key, &bv) && TvVerNow(key, &vn)) *n = cooptv::TvBuiltResolve(*n, bv, vn, TvResetsNow(key));
    return 1;
}
/* A chooser call off the version path (the engine alone, another player's town): no rule, the note bookkeeping only. */
void TvNoteSettle(void* town, const TvPlaced& pl, int rebuilt)
{
    std::string noteVer; int hasNote = 0;
    if (!TvNoteTake(pl.key, &hasNote, &noteVer)) return;
    TvPlaced fin; if (!TvRead(town, &fin)) fin = pl;
    g_tvBook.Built(pl.key, rebuilt, hasNote, noteVer, fin.repl, TvResetsNow(pl.key));
}

/* The engine's chooser with this game's refusal (or not) in force. */
struct TvKeyScope { explicit TvKeyScope(const std::string& k) { g_tvCurKey = k; } ~TvKeyScope() { g_tvCurKey.clear(); } };   /* T-1498: the log line's town */
bool TvRunChooser(void* zm, void* town, coop::TvChooserFn orig, int refuse)
{
    bool r = false;
    TvDepth d(&g_tvChooserDepth);
    TvIntDepth rf(refuse ? &g_tvRefuseDepth : 0);
    g_tvScratch = 0;
    r = orig(zm, town);
    g_tvScratch = 0;
    return r;
}

}   // namespace

namespace coop {

void TownVerInstall()
{
    if (TvNotify() == 0) ErrorLog("[TOWNOV] Town_setVersion is not in the address table - town versions run as the engine alone");
    if (g_tvTalkerTls == TLS_OUT_OF_INDEXES) g_tvTalkerTls = ::TlsAlloc();   /* before the hook that reads it */
    if (g_tvTalkerTls == TLS_OUT_OF_INDEXES) ErrorLog("[TOWNOV] TlsAlloc failed - in a talk with another player's character this game's own standing decides the lines");
    TvHook(kTvHoldsRva, (void*)&detour_tvIsTrue, (void**)&orig_tvIsTrue, "WorldEventStateQuery::isTrue");
    TvHook(kTvFillRva, (void*)&detour_tvSetupFrom, (void**)&orig_tvSetupFrom, "WorldEventStateQueryList::setupFrom");
}

const TvTalker* TownVerTalkerSet(const TvTalker* t)
{
    if (g_tvTalkerTls == TLS_OUT_OF_INDEXES) return 0;
    const TvTalker* const prev = (const TvTalker*)::TlsGetValue(g_tvTalkerTls);
    if (prev != t) ::TlsSetValue(g_tvTalkerTls, (LPVOID)t);
    return prev;
}

bool TownVerChoose(void* zm, void* town, TvChooserFn orig)
{
    if (orig == 0) return false;
    const int onMain = (zm != 0 && town != 0 && TvOnMain()) ? 1 : 0;
    if (onMain) { g_tvChooserOrig = orig; g_tvZm = zm; }   /* T-640 D1: the version ask runs this same chooser */
    const int hooked = (TvNotify() != 0 && orig_tvIsTrue != 0 && orig_tvSetupFrom != 0) ? 1 : 0;
    int loadPass = 0; TvTownPod tp; tp.base = 0; tp.fac = 0; tp.playerOwned = 0; TvPlaced pl;
    const int readOk = (onMain && hooked && TvLoadPassPod(zm, &loadPass) && TvTownPodRead(town, &tp) && TvRead(town, &pl)) ? 1 : 0;
    int standIn = 0;
    if (readOk && tp.fac != 0 && !tp.playerOwned) { const int s = StandInRecordSlot((::Faction*)tp.fac); standIn = (s >= 0 || s == -2 || s == -3) ? 1 : 0; }
    const int inWorld = StoreMySlot() >= 0 ? 1 : 0;
    const int holder = readOk ? TvHolderAtActivation(pl.x, pl.z) : 0;
    const int worldIn = (onMain && WsWorldValuesIn()) ? 1 : 0;   /* T-1498 (F2215 A): the record download (the world's named-character values) is applied */
    const int mode = cooptv::TvChooseMode(onMain, hooked, readOk, tp.playerOwned, standIn, inWorld, holder, worldIn);
    TvKeyScope keyScope(readOk ? pl.key : std::string());
    if (readOk && !loadPass)
    {   /* T-1498: a town this game would decide is not decided before the download; the engine does not list it, so its next switch-on asks again */
        if (mode == cooptv::kTvRefuse && cooptv::TvChooseMode(onMain, hooked, readOk, tp.playerOwned, standIn, inWorld, holder, 1) == cooptv::kTvDecide)
        {
            ++g_tvW[5];
            if (g_tvWaitDl.insert(pl.key).second)
                TvLog("town='" + pl.key + "' NOT decided now - this game runs its area but the world's record download is not in yet, so its named characters' world values are not whole; decided at its next switch-on after the download (tvWorld waitDownload)");
        }
        else if (mode == cooptv::kTvDecide && g_tvWaitDl.erase(pl.key) != 0)
        {
            ++g_tvW[6];
            TvLog("town='" + pl.key + "' refused before the record download is decided now, at a later switch-on (tvWorld decidedLater)");
        }
    }
    if (mode == cooptv::kTvEngineAlone)
    {
        if (!onMain) ++g_tvOffThread; else if (!hooked) ++g_tvNoHook; else if (!readOk) ++g_tvFaults; else if (tp.playerOwned) ++g_tvPlayerTown; else ++g_tvSolo;
        const bool re = orig(zm, town);
        if (readOk) TvNoteSettle(town, pl, re ? 1 : 0);
        return re;
    }
    if (mode == cooptv::kTvStandIn) { ++g_tvStandInTown; const bool rs = TvRunChooser(zm, town, orig, 1); TvNoteSettle(town, pl, rs ? 1 : 0); return rs; }

    int applied = 0, applyFailed = 0;   /* applyFailed: this visit could not put the stored record on (noData / facMissing) */
    std::map<std::string, cooptv::TownVer>::const_iterator rec = g_tvCache.find(pl.key);
    const int haveRec = rec != g_tvCache.end() ? 1 : 0;
    int heldNow = g_tvHeld.count(pl.key) != 0 ? 1 : 0;
    if (heldNow)
    {   /* T-1429 review fold 1: a held change keeps the engine's state until the area map decides it; another game named -> it ends here and the record goes on */
        int me = 0, other = 0; TvMapNames(pl.key, &me, &other);
        if (cooptv::TvHeldStep(me, other) == cooptv::kTvHeldApply) { g_tvHeld.erase(pl.key); TvHeldApplied(pl.key); heldNow = 0; }
    }
    if (haveRec && !heldNow) applied = TvApply(town, tp.base, rec->second, pl, loadPass ? "load" : "activate", &applyFailed);
    TvPlaced mid = pl; if (applied) TvRead(town, &mid);
    if (cooptv::TvSeedQueue(1, haveRec, pl.repl.empty() ? 0 : 1) && g_tvSeed.insert(pl.key).second) ++g_tvSeedQueued;   /* the world server has no record of the town (T-1429 F2380 A: its normal version too); only the area's runner publishes it (TownVerTick) */

    bool r = TvRunChooser(zm, town, orig, mode == cooptv::kTvRefuse ? 1 : 0);
    std::string noteVer; int hasNote = 0, noteResets = cooptv::kTvNoCount;
    const int noteFresh = TvNoteTake(pl.key, &hasNote, &noteVer, &noteResets);   /* the "built with" note of the area file this load used, for this town */
    if (loadPass)
    {   /* nothing is rebuilt while a save loads: the area stays built with its note's version, so the next visit rebuilds */
        TvPlaced lp; if (!TvRead(town, &lp)) lp = mid;
        if (!r && cooptv::TvNoteRebuild(hasNote, noteVer, lp.repl, noteResets, TvResetsNow(pl.key)))
        {
            ++g_tvRebuildDeferredLoad;
            TvLog("town='" + pl.key + "' area file built with " + TvQ(noteVer) + " count " + TvN(noteResets) + ", the town is now " + TvQ(lp.repl) + " count " + TvN(TvResetsNow(pl.key)) + " - not rebuilt while a save loads, the next visit rebuilds (townOv rebuildDeferredLoad)");
        }
        if (noteFresh) g_tvBook.Built(pl.key, r ? 1 : 0, hasNote, noteVer, lp.repl, TvResetsNow(pl.key));   /* T-1575 G4: below the count now when the next visit rebuilds */
        return r;
    }
    if (mode == cooptv::kTvDecide)
    {
        TvPlaced after;
        const bool decidedNow = TvRead(town, &after) && (after.repl != mid.repl || after.fac != mid.fac);
        if (decidedNow)
        {
            ++g_tvDecided;
            TvLog("decided town='" + pl.key + "' by the engine's chooser on the holder: repl " + TvQ(mid.repl) + " -> " + TvQ(after.repl) + " fac " + TvQ(mid.fac) + " -> " + TvQ(after.fac));
        }
        if (applyFailed) ++g_tvNoPublishApplyFailed;   /* a game missing the record's data must not overwrite the world's record */
        else if (decidedNow) TvWriteAsHolder(town, pl.key, "the engine switched it", after.repl != mid.repl ? 1 : 0);   /* T-1429 review fold 1: only when the area map names this game */
        else if (g_tvListComplete && haveRec && !heldNow) TvWriteAsHolder(town, pl.key, "differs from the record");
        /* else: a save's own version with no record yet waits for the whole list (the seed, TownVerTick) */
    }
    /* THE REBUILD (cooptv::TvNoteRebuild): the area file this load used was built with another version than the town has now, or with a
       lower reset count than this game knows (review fold 1) -> its buildings and loose items are rebuilt from the applied version, and
       the build noted below at the count now releases the town box writes held for the old copy (coopbrec::BoxTownWriteStamp); no note
       for the town -> kept. */
    TvPlaced fin; if (!TvRead(town, &fin)) fin = mid;
    if (!r)
    {
        if (cooptv::TvNoteRebuild(hasNote, noteVer, fin.repl, noteResets, TvResetsNow(pl.key)))
        {
            ++g_tvRebuildByNote; r = true;
            if (noteVer == fin.repl) ++g_tvRebuildByCount;
            TvLog("REBUILT town='" + pl.key + "': its area file was built with " + TvQ(noteVer) + " count " + TvN(noteResets) + ", the town is now " + TvQ(fin.repl) + " count " + TvN(TvResetsNow(pl.key)) + " (townOv rebuildByNote" + (noteVer == fin.repl ? " rebuildByCount)" : ")"));
        }
        else if (!hasNote) ++g_tvKeptNoNote;
        else ++g_tvKeptSame;
    }
    const int writeSkipped = (applyFailed || (mode == cooptv::kTvDecide && g_tvNoRepublish.count(pl.key) != 0)) ? 1 : 0;   /* review fold 4: the holder's write skipped */
    if (noteFresh) g_tvBook.Built(pl.key, r ? 1 : 0, hasNote, noteVer, fin.repl, writeSkipped ? TvResetsIfWritten(pl.key, fin.repl) : TvResetsNow(pl.key));   /* T-1575 G4: the reset count this copy is built with (after a decision here: the new one) */
    if (r)
    {   /* the town's saved buildings were replaced: the area's door records that name no door are removed by its holder (doors.cpp) */
        const Sector ts = SectorOf(pl.x, pl.z);
        DoorsRecAreaRebuilt(ts.x * 64 + ts.y);
        TownBldgAreaRebuilt(ts.x * 64 + ts.y);   /* T-1333: its building records describe the old town - never laid, removed by the holder (build.cpp) */
    }
    return r;
}

void TownVerArrive(const std::vector<char>& payload)
{
    cooptv::TvMsg m;
    if (payload.empty() || !cooptv::TvDecode(&payload[0], payload.size(), &m) || m.kind == (unsigned int)cooptv::kTvWrite)
    {
        ++g_tvMalformed;
        if (const int sw_qd = QuietLogDecide(&s_rlTvMalformed, "[TOWNOV] a malformed", 0, 0)) RateLogErr(sw_qd, "[TOWNOV] a malformed (or up-only) TOWN_VER from the world server - ignored (townOv malformed)");
        return;
    }
    const std::string key = m.rec.key;
    std::map<std::string, cooptv::TownVer>::iterator it = g_tvCache.find(key);
    const int have = it != g_tvCache.end() ? 1 : 0;
    std::map<std::string, cooptv::TownVer>::iterator mine = g_tvMine.find(key);
    const int hadMine = mine != g_tvMine.end() ? 1 : 0;
    cooptv::TownVer mineRec; if (hadMine) mineRec = mine->second;
    if (hadMine && !cooptv::TvMineKeep(m.kind, m.rec.rev, mine->second.rev)) { g_tvMine.erase(mine); ++g_tvMineSettled; }   /* the world server holds it or a later write, or refused it (a not-holder refusal always - review fold 2) */
    if (cooptv::TvRefusalHolds(m.kind, hadMine))
    {   /* T-1429 review fold 1: never dropped - HELD as written, until the area map names a holder (TvHeldPass) */
        cooptv::TownVer h; h.key = key; h.ver = mineRec.ver; h.fac = mineRec.fac; h.resets = mineRec.resets;
        g_tvHeld[key] = h; ++g_tvHeldFromRefusal; g_tvHeldMapDue = 0;   /* the NEXT area map decides it, not one that came before the refusal */
        SW_RATELOG(s_rlTvHeldWait, "[TOWNOV] TOWN_VER pending: no holder named yet", swlogbudget::KeyOf(key.c_str()), key.c_str(),
                   "[TOWNOV] TOWN_VER pending " + key + ": no holder named yet - the world server refused rev=" + TvN(mineRec.rev) + " as not the holder; ver=" + TvQ(h.ver) + " fac=" + TvQ(h.fac) + " held until the area map names a holder");
    }
    if (!cooptv::TvCacheTake(have, have ? it->second.rev : 0u, m.kind, m.rec.rev)) { ++g_tvStale; return; }   /* a lower revision: a late duplicate, or a list this game's pending write did not reach */
    if (cooptv::TvIsRefusal(m.kind))
    {
        ++g_tvRefusedByServer;
        const int notHolder = m.kind == (unsigned int)cooptv::kTvRefusedNotHolder ? 1 : 0;
        if (notHolder)
        {   /* T-1429 F2380 A: the world server does not name this game the area's holder - its record is the truth; never a stop for good */
            ++g_tvRefusedNotHolder;
            SW_RATELOG(s_rlTvNotHolder, "[TOWNOV] TOWN_VER refused: not the holder", swlogbudget::KeyOf(key.c_str()), key.c_str(),
                       "[TOWNOV] TOWN_VER refused: not the holder " + key + " - the world server holds rev=" + TvN(m.rec.rev) + " ver=" + TvQ(m.rec.ver) + " fac=" + TvQ(m.rec.fac) + " (its revision taken; this game's change "
                       + (g_tvHeld.count(key) != 0 ? std::string("held until the area map names a holder)") : std::string("- none waiting)")));
        }
        if (m.rec.rev == 0) { g_tvCache.erase(key); if (!notHolder && g_tvNoRepublish.insert(key).second) ++g_tvRevZeroStopped; }   /* rev 0 = the world server stores nothing for it */
        else g_tvCache[key] = m.rec;
        TvLog("the world server REFUSED this game's write for town='" + key + "' - it holds rev=" + TvN(m.rec.rev) + " ver=" + TvQ(m.rec.ver) + " fac=" + TvQ(m.rec.fac)
              + " (taken as the truth; put on where the town is not loaded, else at its next activation)");
    }
    else
    {
        ++g_tvStoredIn; g_tvCache[key] = m.rec;
        g_tvNoRepublish.erase(key);
        TvLog("world server record town='" + key + "' ver=" + TvQ(m.rec.ver) + " fac=" + TvQ(m.rec.fac) + " rev=" + TvN(m.rec.rev) + " slot=" + TvN(m.rec.slot));
    }
    if (g_tvHeld.count(key) == 0) g_tvPending.insert(key);   /* T-1429 review fold 1: a held town keeps the engine's state until the area map decides it */
}
/* T-1429 review fold 1: an area map arrived (store pump, after ApplyRelayAreaMap) - the event that decides the held changes (TvHeldPass) */
void TownVerAreaMap() { if (!TvOnMain()) return; if (!g_tvHeld.empty()) g_tvHeldMapDue = 1; }

/* The feed's first page carries every record right after its BEGIN. The cache is not emptied here (a record is never removed on the
   world server); a WELCOME from another world empties it (TownVerWelcome). Once the whole list is here, this game's own writes it
   did not confirm are sent again (TvResendMine). */
void TownVerFeedBegin() { if (!TvOnMain()) return; ++g_tvFeedBegins; g_tvFeedBegun = 1; g_tvListComplete = 0; }
void TownVerFeedPageEnd() { if (!TvOnMain()) return; if (g_tvFeedBegun && !g_tvListComplete) { g_tvListComplete = 1; TvResendMine(); } }
/* A world load / teardown begins: the arrived-but-unswept records and the seeds belong to the zones being destroyed (the next world's
   activations and feed bring them back); the note book is only marked ended (cooptv::TvNoteBook::WorldEnded). */
void TownVerWorldLoadBegan()
{
    if (!TvOnMain()) return;
    TvDrainUnknown();
    if (!g_tvPending.empty() || !g_tvSeed.empty()) ++g_tvLoadClears;
    g_tvPending.clear(); g_tvSeed.clear();
    g_tvHeldLoadDropped += (long long)g_tvHeld.size(); g_tvHeld.clear(); g_tvHeldMapDue = 0;   /* T-1429 review fold 1: a held change described the town before this load; the load puts its save's state on, and its next chooser decides again */
    g_tvWaitDl.clear(); g_tvWorldInSaid = 0;   /* T-1498: the towns waiting for this world's download */
    g_tvBook.WorldEnded();   /* not emptied here: the engine's teardown runs after this and still writes area files, whose notes come from the book */
    g_tvFeedBegun = 0; g_tvListComplete = 0;
}
/* The engine's teardown / load call returned: the last world's area writes are done, so its notes go (cooptv::TvNoteBook::TeardownDone). */
void TownVerTeardownDone() { if (!TvOnMain()) return; g_tvBook.TeardownDone(); }

/* AT A WELCOME (store pump, after the WELCOME's world is decided): one from another world drops every record, revision, pending
   write and stop of the last world - placed-town keys are the same in every world, so they would land on this world's towns and
   drop its lower revisions as stale. A world not known yet (no stamp) drops nothing. */
void TownVerWelcome()
{
    if (!TvOnMain()) return;
    const std::string now = StoreWorldStamp();
    if (now.find((char)0x1F) == std::string::npos) return;
    if (!g_tvWorld.empty() && townrefill::SameWorld(g_tvWorld, now) == 0)
    {
        ++g_tvWorldClears;
        TvLog("a WELCOME from another world: " + TvN((long long)g_tvCache.size()) + " record(s), " + TvN((long long)g_tvMine.size()) + " pending write(s) and "
              + TvN((long long)g_tvNoRepublish.size()) + " stop(s) of the last world dropped (townOv worldClears)");
        g_tvCache.clear(); g_tvMine.clear(); g_tvNoRepublish.clear(); g_tvPending.clear(); g_tvSeed.clear(); g_tvHeld.clear(); g_tvHeldMapDue = 0;   /* the area notes stay: they belong to this world's areas (a world load clears them) */
    }
    g_tvWorld = now;
}

void TownVerTick()
{
    if (!TvOnMain() || EngineWritesBlocked()) return;
    if (TvNotify() == 0) { g_tvPending.clear(); g_tvSeed.clear(); return; }
    if (!g_tvWorldInSaid && !g_tvWaitDl.empty() && WsWorldValuesIn())
    {   /* T-1498: said once per world load; a waiting town is not switched under a standing player (the sweep's own rule) - its next switch-on decides it */
        g_tvWorldInSaid = 1;
        TvLog("the world's record download is in: " + TvN((long long)g_tvWaitDl.size()) + " town(s) refused before it are decided at their next switch-on (tvWorld waitDownload / decidedLater)");
    }
    TvHeldPass();   /* T-1429 review fold 1: only after an area map arrived (TownVerAreaMap) */
    int budget = 8;
    for (std::set<std::string>::iterator it = g_tvPending.begin(); it != g_tvPending.end() && budget > 0; --budget)
    {
        const std::string key = *it;
        g_tvPending.erase(it++);
        std::map<std::string, cooptv::TownVer>::const_iterator rec = g_tvCache.find(key);
        if (rec == g_tvCache.end() || g_tvHeld.count(key) != 0) continue;   /* held: the area map decides it first */
        void* town = TownFindByKey(key);
        if (town == 0) { ++g_tvSweepNoTown; continue; }
        TvPlaced pl; TvTownPod tp;
        if (!TvRead(town, &pl) || !TvTownPodRead(town, &tp) || tp.playerOwned) continue;
        if (pl.repl == rec->second.ver && (rec->second.fac.empty() || pl.fac == rec->second.fac)) continue;
        if (IsPositionLoadedHereTri(pl.x, pl.y, pl.z) != 0) { ++g_tvSweepDeferredLoaded; continue; }   /* loaded here (or could not ask): its next activation puts it on */
        TvApply(town, tp.base, rec->second, pl, "sweep", 0);   /* the area file here keeps its note: the next activation compares it */
    }
    /* THE SEED (a town the world server holds no record of - its normal version too, T-1429 F2380 A), once a second: published only
       from the area's holder, with the whole list here and nothing stored for the town. A town another game holds waits; one with a
       record, stopped or gone is dropped. */
    const DWORD now = ::GetTickCount();   /* VS2010-era headers have no GetTickCount64 */
    if (g_tvSeed.empty() || !g_tvListComplete || (DWORD)(now - g_tvSeedAt) < 1000u) return;
    g_tvSeedAt = now;
    for (std::set<std::string>::iterator it = g_tvSeed.begin(); it != g_tvSeed.end(); )
    {
        const std::string key = *it;
        void* town = TownFindByKey(key);
        TvPlaced pl;
        const int haveRec = g_tvCache.count(key) != 0 ? 1 : 0, stopped = g_tvNoRepublish.count(key) != 0 ? 1 : 0;
        if (town == 0 || !TvRead(town, &pl) || haveRec || stopped || g_tvHeld.count(key) != 0) { g_tvSeed.erase(it++); ++g_tvSeedDropped; continue; }   /* held: its own road */
        int me = 0, other = 0; TvMapNames(key, &me, &other);   /* T-1429 review fold 1: the holder the area map NAMES, never "nobody named, loaded here" */
        if (!cooptv::TvSeedDue(g_tvListComplete, haveRec, stopped, 1, me)) { ++it; continue; }
        const int sent = TvPublish(town, key, "this game's save, no record yet", 1);
        if (sent == cooptv::kTvPubSent) ++g_tvSeedPublished;
        if (!cooptv::TvQueueEnds(sent)) { ++it; continue; }   /* could not be sent: kept, never dropped */
        g_tvSeed.erase(it++);
    }
}

/* THE "BUILT WITH" NOTE (store.cpp TownNote*): what an area's next write notes (cooptv::TvNoteBook::For) - no live town list is needed */
int TownVerNoteTowns(int sx, int sy, std::vector<std::pair<std::string, std::string> >* out, std::vector<int>* resets)
{
    out->clear();
    if (resets != 0) resets->clear();
    const int area = cooptv::TvAreaIndex(sx, sy);
    if (!TvOnMain() || area < 0) return -1;
    TvDrainUnknown();
    g_tvBook.For(area, out);
    if (resets != 0)
        for (size_t i = 0; i < out->size(); ++i) { int n = cooptv::kTvNoCount; if (!TvBuiltNow(area, (*out)[i].first, &n)) n = cooptv::kTvNoCount; resets->push_back(n); }   /* T-1575 G4: "c<i>" */
    return (int)out->size();
}
void TownVerNoteWritten(const std::string& zoneId, int ok, int reused, const std::vector<std::pair<std::string, std::string> >& towns)
{
    if (ok) ++g_tvNotesWritten; else ++g_tvNotesFailed;
    if (g_tvNoteLogBudget <= 0) return;
    --g_tvNoteLogBudget;
    std::string list;
    for (size_t i = 0; i < towns.size(); ++i) list += " " + towns[i].first + "=" + (towns[i].second.empty() ? std::string("-") : towns[i].second);
    DebugLog("[TOWNOV] note " + std::string(ok ? "written" : "NOT written (a field write failed - the file carries no note)") + " zone=" + zoneId
             + " towns=" + TvN((long long)towns.size()) + (reused ? " (record reused)" : "") + " [" + list + " ]");
}
void TownVerNoteFailed(const std::string& zoneId, const char* why)
{
    ++g_tvNotesFailed;
    if (g_tvNoteLogBudget <= 0) return;
    --g_tvNoteLogBudget;
    DebugLog("[TOWNOV] note NOT written zone=" + zoneId + ": " + why + " (townOv notesFailed)");
}
void TownVerNoteOffThread() { ::InterlockedIncrement64(&g_tvNotesOffThread); }
void TownVerNoteOffThreadRead(int sx, int sy)
{
    ::InterlockedIncrement64(&g_tvNotesReadOffThread);
    const int area = cooptv::TvAreaIndex(sx, sy);
    if (area < 0) return;
    ::InterlockedExchange(&g_tvAreaUnknown[area], 1);
    ::InterlockedExchange(&g_tvUnknownPending, 1);
}
void TownVerNoteRead(int sx, int sy, const std::string& zoneId, int loaded, int source, int unreadable, const std::vector<std::pair<std::string, std::string> >& notes, const std::string& path,
                     const std::vector<int>* resets)
{
    if (!TvOnMain()) return;
    TvDrainUnknown();
    g_tvBook.Read(cooptv::TvAreaIndex(sx, sy), loaded, source, notes, resets);
    if (!loaded) return;
    if (source == cooptv::kTvNoteBase) ++g_tvNotesBase; else if (source == cooptv::kTvNoteFile) ++g_tvNotesRead; else ++g_tvNotesMissing;
    if (source != cooptv::kTvNoteFile || g_tvNoteLogBudget <= 0) return;
    --g_tvNoteLogBudget;
    std::string list;
    for (size_t i = 0; i < notes.size(); ++i) list += " " + notes[i].first + "=" + (notes[i].second.empty() ? std::string("-") : notes[i].second);
    DebugLog("[TOWNOV] note read zone=" + zoneId + " towns=" + TvN((long long)notes.size()) + " [" + list + " ]"
             + (unreadable > 0 ? " unreadable=" + TvN(unreadable) : std::string()) + " path=" + path);
}

/* T-640 D1 - would the engine's chooser switch this loaded town to another version if its area were switched on now? The chooser
   itself runs (its "override town" list of the town's current record, each reference resolved, the shared world-state list cleared
   and filled per candidate - all the engine's own code) with owner decision 260 in force (g_tvChooserDepth: detour_tvIsTrue), and
   every candidate is tested here and refused to the engine (TvAskCandidate), so nothing is switched, listed, published or noted.
   coopt2::kVaNone / kVaApplies / kVaUnread. */
int TownVerAskOthers(void* town, int* tested, int* would, const char** why)
{
    *tested = 0; *would = 0; *why = "";
    if (town == 0 || !TvOnMain()) { *why = "off the main thread"; return coopt2::kVaUnread; }
    if (g_tvChooserOrig == 0 || g_tvZm == 0) { *why = "no chooser call seen yet"; return coopt2::kVaUnread; }
    if (orig_tvIsTrue == 0 || orig_tvSetupFrom == 0) { *why = "the world-state hooks are not in"; return coopt2::kVaUnread; }
    if (g_tvChooserDepth > 0 || g_tvAskDepth > 0) { *why = "inside the chooser"; return coopt2::kVaUnread; }
    int loadPass = 0;
    if (!TvLoadPassPod(g_tvZm, &loadPass)) { *why = "the zone manager unreadable"; return coopt2::kVaUnread; }
    if (loadPass) { *why = "a save is loading"; return coopt2::kVaUnread; }
    /* fold 1: what the next load does before the engine tests anything - the same TvChooseMode inputs TownVerChoose reads */
    TvTownPod tp; tp.base = 0; tp.fac = 0; tp.playerOwned = 0; TvPlaced pl;
    if (!TvTownPodRead(town, &tp) || !TvRead(town, &pl)) { *why = "the town unreadable"; return coopt2::kVaUnread; }
    int standIn = 0;
    if (tp.fac != 0 && !tp.playerOwned) { const int s = coop::StandInRecordSlot((::Faction*)tp.fac); standIn = (s >= 0 || s == -2 || s == -3) ? 1 : 0; }
    const int mode = cooptv::TvChooseMode(1, 1, 1, tp.playerOwned, standIn, coop::StoreMySlot() >= 0 ? 1 : 0, TvHolderAtActivation(pl.x, pl.z), coop::WsWorldValuesIn() ? 1 : 0);
    std::map<std::string, cooptv::TownVer>::const_iterator rec = g_tvCache.find(pl.key);
    const int recDiffers = (rec != g_tvCache.end() && rec->second.ver != pl.repl && (rec->second.ver.empty() || TvFindData(rec->second.ver) != 0)) ? 1 : 0;   /* TvApply's own test and its noData refusal */
    const int before = cooptv::TvAskBefore(mode, tp.playerOwned, recDiffers);
    if (before == cooptv::kTvAskNone) { if (mode == cooptv::kTvStandIn) ++g_tvAskStandIn; *why = mode == cooptv::kTvStandIn ? "another player's town: no version may qualify on any game" : "a player-owned town: the engine never switches it"; return coopt2::kVaNone; }
    if (before == cooptv::kTvAskUnread) { *why = "no world-server world: the load runs the engine alone"; return coopt2::kVaUnread; }
    if (before == cooptv::kTvAskApplies) { ++g_tvAskRecord; *why = "the world server's record names another version - the next load puts it on before choosing"; *would = 1; return coopt2::kVaApplies; }
    ++g_tvAsks;
    g_tvAskTested = 0; g_tvAskWould = 0; g_tvAskFault = 0;
    bool listed = false;
    {
        TvDepth d(&g_tvChooserDepth);
        TvIntDepth a(&g_tvAskDepth);
        g_tvAskTown = town; g_tvScratch = 0;
        TvKeyScope keyScope(pl.key);   /* T-1498: the world-value line's town */
        listed = g_tvChooserOrig(g_tvZm, town);   /* every candidate refused: true only from the engine's "already decided in this load batch" list */
        g_tvScratch = 0; g_tvAskTown = 0;
    }
    if (listed) { *why = "decided in this load batch (the chooser does not test it again until its area is loaded again)"; return coopt2::kVaUnread; }
    if (g_tvAskFault != 0) { *why = "a candidate's read faulted"; return coopt2::kVaUnread; }
    *tested = g_tvAskTested; *would = g_tvAskWould;
    return g_tvAskWould > 0 ? coopt2::kVaApplies : coopt2::kVaNone;
}

#ifdef SW_DEV_BUILD
/* T-1498 class fix - TEST-ONLY `raidcheck <faction id>` (command_channel.cpp, MAIN THREAD): see TvRaidCheckPod. One [TOWNOV] raidcheck
   line per kind; the status line says how many kinds were read. */
std::string TownVerRaidCheck(const std::string& factionSid)
{
    if (!TvOnMain()) return "error raidcheck: not on the main thread";
    void* f = TvFindFaction(factionSid);
    if (f == 0) return "error raidcheck: no faction '" + factionSid + "' in this game";
    TvRcRead r; r.pf = 0; r.kinds = 0; r.stage = 0;
    const int rc = TvRaidCheckPod(f, &r);
    if (rc != 1) return "error raidcheck: " + factionSid + " read " + TvN(rc) + " (stage " + TvN(r.stage) + "; -1 no war manager, -2 a fault, -3 an unexpected layout, -5 no player faction)";
    const int in = WsWorldSnapIn();
    for (int i = 0; i < r.kinds; ++i)
    {
        const TvRcKind& o = r.kind[i];
        char ksid[64]; ksid[0] = 0;
        if (o.kgd == 0 || WsRecordSid(o.kgd, ksid, 64) == 0) ksid[0] = 0;
        ksid[63] = 0;
        std::ostringstream s; s.setf(std::ios::fixed); s.precision(4);
        s << "raidcheck (TEST-ONLY) faction=" << factionSid << " kind #" << i << " '" << (ksid[0] ? ksid : "?") << "' enabled=" << o.enabled
          << " target=" << o.hasTarget << " score=";
        if (o.hasTarget) s << o.score; else s << "-";
        s << " mayStart=" << o.may << " worldIn=" << in << " leaders=" << o.nLead;
        for (int j = 0; j < o.nLead; ++j)
        {
            char lsid[64]; lsid[0] = 0;
            if (WsRecordSid(o.lead[j], lsid, 64) == 0) lsid[0] = 0;
            lsid[63] = 0;
            int st = 1, pi = 0;
            const int has = WsWorldSnapGet(o.lead[j], &st, &pi);
            s << " [" << (lsid[0] ? lsid : "?") << " world=" << (has == 1 ? TvN(st) : (has == 0 ? std::string("norow") : std::string("notin"))) << " own=" << WsOwnStateOf(o.lead[j]) << "]";
        }
        DebugLog("[TOWNOV] " + s.str());
    }
    return "ok raidcheck " + factionSid + ": " + TvN(r.kinds) + " kind(s) read ([TOWNOV] raidcheck lines)";
}
#endif

std::string TownVerReportToken()
{
    std::ostringstream o;
    o << "townOv[cache=" << g_tvCache.size() << " decided=" << g_tvDecided << " published=" << g_tvPublished << " publishNoLink=" << g_tvPublishNoLink
      << " sendFailed=" << g_tvSendFailed << " storedIn=" << g_tvStoredIn << " stale=" << g_tvStale << " refusedByServer=" << g_tvRefusedByServer
      << " applied=" << g_tvApplied << " appliedLoad=" << g_tvAppliedLoad << " appliedActivate=" << g_tvAppliedActivate << " appliedSweep=" << g_tvAppliedSweep
      << " facApplied=" << g_tvFacApplied << " facMissing=" << g_tvFacMissing << " noData=" << g_tvNoData << " nonHolderSkipped=" << g_tvNonHolderSkipped
      << " rebuildByNote=" << g_tvRebuildByNote << " rebuildByCount=" << g_tvRebuildByCount << " keptNoNote=" << g_tvKeptNoNote << " keptSame=" << g_tvKeptSame << " rebuildDeferredLoad=" << g_tvRebuildDeferredLoad
      << " notesWritten=" << g_tvNotesWritten << " notesOffThread=" << (long long)::InterlockedCompareExchange64(&g_tvNotesOffThread, 0, 0) << " notesFailed=" << g_tvNotesFailed
      << " notesRead=" << g_tvNotesRead << " notesMissing=" << g_tvNotesMissing << " notesBase=" << g_tvNotesBase << " notesReadOffThread=" << (long long)::InterlockedCompareExchange64(&g_tvNotesReadOffThread, 0, 0) << " asBuilt=" << g_tvBook.built.size() << " pending=" << g_tvPending.size()
      << " sweepNoTown=" << g_tvSweepNoTown << " sweepDeferredLoaded=" << g_tvSweepDeferredLoaded
      << " standingOnly=" << g_tvStandingOnly << " standingStripped=" << g_tvStandingStripped << " scratchMiss=" << g_tvScratchMiss << " queryFault=" << g_tvQueryFault
      << " ask[runs,record,standIn,standingOnly,standingStripped,scratchMiss,queryFault]=" << g_tvAsks << "," << g_tvAskRecord << "," << g_tvAskStandIn << "," << g_tvAskStandingOnly
      << "," << g_tvAskStandingStripped << "," << g_tvAskScratchMiss << "," << g_tvAskQueryFault
      << " offThread=" << g_tvOffThread << " noHook=" << g_tvNoHook << " faults=" << g_tvFaults << " playerTown=" << g_tvPlayerTown << " standInTown=" << g_tvStandInTown
      << " solo=" << g_tvSolo << " malformed=" << g_tvMalformed << " encodeFailed=" << g_tvEncodeFailed << " feedBegins=" << g_tvFeedBegins << " listComplete=" << g_tvListComplete
      << " noPublishApplyFailed=" << g_tvNoPublishApplyFailed << " revZeroStopped=" << g_tvRevZeroStopped << " noRepublish=" << g_tvNoRepublish.size() << " loadClears=" << g_tvLoadClears
      << " seed=" << g_tvSeed.size() << " seedQueued=" << g_tvSeedQueued << " seedPublished=" << g_tvSeedPublished << " seedDropped=" << g_tvSeedDropped << " notHolder=" << g_tvRefusedNotHolder
      << " held=" << g_tvHeld.size() << " held[made,fromRefusal,sent,applied,loadDropped]=" << g_tvHeldMade << "," << g_tvHeldFromRefusal << "," << g_tvHeldSent << "," << g_tvHeldApplied << "," << g_tvHeldLoadDropped
      << " mine=" << g_tvMine.size() << " mineSettled=" << g_tvMineSettled << " resent=" << g_tvResent << " worldClears=" << g_tvWorldClears
      << " tvWorld[asked,answered,differed,noRow,queryFault,waitDownload,decidedLater,noDownload,ownUnread]=" << g_tvW[0] << "," << g_tvW[1] << "," << g_tvW[2] << "," << g_tvW[3] << "," << g_tvW[4] << "," << g_tvW[5] << "," << g_tvW[6] << "," << g_tvW[7] << "," << g_tvW[8]
      << " tvWorldAsk[asked,answered,differed,noRow,queryFault,noDownload,ownUnread]=" << g_tvWAsk[0] << "," << g_tvWAsk[1] << "," << g_tvWAsk[2] << "," << g_tvWAsk[3] << "," << g_tvWAsk[4] << "," << g_tvWAsk[7] << "," << g_tvWAsk[8]
      << " tvWorldWaiting=" << g_tvWaitDl.size();
    for (int k = 0; k < cooptv::kTvCallClasses; ++k)   /* T-1498 class fix: isTrue outside the chooser, per caller class */
    {
        o << " tvOut." << cooptv::TvCallName(k) << "[asked,answered,differed,beforeDownload,unreadable,noRow,noNpcTerm]=";
        for (int j = 0; j < 7; ++j) o << (j ? "," : "") << (long long)::InterlockedCompareExchange64(&g_tvOut[k][j], 0, 0);
    }
    o << " tvOut.talker[asked,answered,differed,engineNamed,unreadable]=";   /* another player's standing in a talk (g_tvOutTalker) */
    for (int j = 0; j < 5; ++j) o << (j ? "," : "") << (long long)::InterlockedCompareExchange64(&g_tvOutTalker[j], 0, 0);
    o << "]";
    return o.str();
}

int TownVerResetsNow(const std::string& key, unsigned int* n)
{
    *n = 0u;
    if (!TvOnMain()) return 0;
    const int r = TvResetsNow(key);
    if (r < 0) return 0;
    *n = (unsigned int)r;
    return 1;
}
int TownVerBuiltResets(int sx, int sy, const std::string& townKey, int* builtWith)
{
    *builtWith = -1;
    const int area = cooptv::TvAreaIndex(sx, sy);
    if (!TvOnMain() || area < 0 || townKey.empty()) return 0;
    TvDrainUnknown();
    return TvBuiltNow(area, townKey, builtWith);
}
void* TownOfBuilding(void* building);   /* spawn.cpp: the engine's BuildingGetTown, guarded */
int TvBldTownTypePod(const void* b, unsigned int* type)
{
    __try { *type = *(const unsigned int*)((const char*)b + 0x1D8); return 1; }   /* Building +0x1D0 its town hand, five words at +0x1D8, type first (build.cpp kBdTownHandWords) */
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int TownVerTownOfBuilding(void* building, std::string* townKey)
{
    townKey->clear();
    if (!TvOnMain() || building == 0) return 0;
    unsigned int type = 0;
    if (!TvBldTownTypePod(building, &type) || type == 0xBu) return 0;   /* 0xB = no town: the engine's position fallback is never asked */
    void* const town = TownOfBuilding(building);
    TvPlaced p;
    if (town == 0 || !TvRead(town, &p)) return 0;
    *townKey = p.key;
    return 1;
}

/* T-1391 fold (F1754): the own-work check reads a town note against the placed town's TOWN_VER record (zonediff OwnNoteCarried) */
void TownVerRecordOf(const std::string& key, int* held, std::string* heldVer, int* waits, std::string* waitVer)
{
    *held = 0; *waits = 0; heldVer->clear(); waitVer->clear();
    const std::map<std::string, cooptv::TownVer>::const_iterator c = g_tvCache.find(key);
    if (c != g_tvCache.end()) { *held = 1; *heldVer = c->second.ver; }
    const std::map<std::string, cooptv::TownVer>::const_iterator m = g_tvMine.find(key);
    if (m != g_tvMine.end()) { *waits = 1; *waitVer = m->second.ver; }
}

}   // namespace coop

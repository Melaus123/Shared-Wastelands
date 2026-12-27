// resurrect.cpp - T-556: THE FALLEN LIST and the TEST-ONLY bring-back.
//
// AT A DEATH. The declareDead detour (worldstate.cpp) calls ResurrectNoteDeath after the engine's own call, on whatever thread
// the engine called it from (run reports show both: uniqueStateThreads declareDead m/o). It notes only the uid of a character
// this game drives, how the call was reached and the unique flag, in a fixed ring. ResurrectTick, on the main thread, takes the
// snapshot while the body is still there: a character of this game's own player faction (people, pets and pack animals alike);
// a copy of another game's character never enters (not driven here), nor does a character of any other faction. The snapshot
// (src/common/fallenwire.h) is template name, name, race, unique flag, animal flag and age, the 44 stats, the appearance record,
// the death position, wall-clock time and cause, the body's engine handle, a named character's string id, and the record name of
// the town nearest the death (the engine's TownList, zones.cpp TownDistances; fallenwire.h NearestTown). The snapshot goes to
// the world server as an ADD; the server keeps this player's list (the newest 40, newest first, fallen.txt) and sends it back as a
// TABLE, and this game's list is only that copy - refreshed on every TABLE, asked for again (ASK) after a world teardown, gone
// while the link is down. An ADD the server has not listed is sent again (at once on a new link, after swfallen::kRetryMs on the
// same one, at most swfallen::kAddTries times). A game that has never linked to a world server keeps nothing.
//
// THE LIST FOLLOWS THE SAVE (fallenwire.h). Keyed by the engine handle's serial - the one character identity a save keeps: the
// dead character's (handSerial, in the snapshot) and the brought-back character's (newSerial, in the TAKE). After a world load,
// with a TABLE from this link and the world running, every LIVING character of this player's faction is read (when a TABLE
// arrives and once after each load): a listed row whose character is alive in the loaded world goes (ALIVE - the save predates
// the death; never a named character's row, which follows the world server's unique state). Each of this player's pending
// bring-backs made in an earlier world is judged by facts (SettlePending; fallenwire.h PendJudge), whether or not anybody is alive:
// SAVED when its new character is alive here, UNDOne when no record of this load and no squad of its save has him, else it waits
// and is looked at again on an event. When this game's own save of its profile finishes, the bring-backs made in this world since
// its last save are SAVED.
// TEST-ONLY `resurrect killlast`: the character this lever last brought back dies (the kill lever's death steps).
// TEST-ONLY `resurrect killother <uid>`: the first living character of this player's faction this game drives, other than <uid>
// and other than a character this lever brought back in this world, dies (the same death steps).
//
// THE BRING-BACK (TEST-ONLY lever `resurrect <n> [squad <i> | beside <uid>]`). The new character is made beside a squadmate:
// the character <uid> (`beside`), or else the first living member of the i-th of this player's squads (numbered in the order
// their first living member appears among the characters this game drives; default 0). Only the new character is placed; the
// camera and the player are never moved. The squadmate must be this game's own character of this player's faction, alive and
// free (not knocked out, carried, caged, chained or enslaved), with no enemy within 50 m (fallenwire.h PlaceVerdict); a refusal
// is one log line naming the reason, counted per reason on the REPORT line. The new character joins the squadmate's squad.
//   1. RootObjectFactory::create of the snapshot's template in the player's faction, into that squad (CreateOwnInSquad, a
//      fresh uid, owned here, not yet announced).
//   2. Every item it holds is destroyed (Inventory::clearAll(destroy) - what it carries and what it wears), under items.cpp's
//      own-write marker so nothing is published as an item move.
//   3. The name and the 44 stats are written (the engine's setName; the stats with the engine's recalculation).
//   4. The road: the two fields PlayerInterface::recruit writes for a hired member are read on the new character and on the
//      member it joins (fallenwire.h RoadDecide); when they differ, recruit(edit=false) is called, and a recruit that left the
//      character outside the chosen squad is followed by setFaction(player faction, chosen squad).
//   5. CONTEXT then SPAWN go out on the normal road (net::SendSpawn with the player faction's wire name; a SPAWN that does not
//      go out is left to the announce pass), then the appearance record is applied once the body can take it, and APPEARANCE
//      then CLOTHING (nothing worn) go out (appearance.cpp OwnLookQueue). With no record kept, or when that apply cannot be
//      made, the character's own look and its empty kit go out by the settle send, so no other game keeps the rolled kit.
//   6. The snapshot leaves this game's copy and a TAKE goes to the world server, which drops the row and sends the list back.
//      Until a TABLE no longer lists it, the row stays out of this game's copy, and a TABLE from a later link that still lists
//      it sends the TAKE again (fallenwire.h TableApply). The old body is not touched.
// A named character (owner 493): the TAKE of its row makes the world server mark it BROUGHT BACK in uniques.txt and tell every
// game, so the dead-is-final rule lets it stay alive everywhere; this game writes its own map ALIVE at once and holds off a DEAD
// from the server until the server confirms (worldstate.cpp WorldStateBroughtBack). A bring-back needs the world-server link.
// A new character has all four limbs: a fresh MedicalSystem has no RobotLimbs record (+0xC8 = 0); the final line reads it.
//
// THE FEE (owner 485, 491, 494, 497; src/common/resurrectfee.h). The host options `resurrect` (on/off, absent = off),
// `resurrectfee` (the amount) and `resurrectgrowth` (steady/steep) arrive in the world server's OPTIONS map (store.cpp's drain ->
// ResurrectOption). A bring-back is refused while resurrection is off. Otherwise, once the placement rules allow it, A is counted
// at that moment: this player's LIVING characters (driven here, of this player's faction) that a bring-back made - the back rows
// (bring-backs a finished save holds) and pending rows of the last TABLE, and this game's own TAKEs not yet answered
// (fallenwire.h CountBackAlive; a row whose brought-back character is known dead - the server's mark, a death the last TABLE
// lists or this game's own ADD not yet listed - matches by serial only). While kFallenKeep bring-backs already wait for a save,
// a bring-back is refused. The price (resurrectfee.h PriceFor) is checked against this player's purse - the player faction's
// Ownerships (Faction +0x80), its money at +0x88, read live; short money refuses, and so does a purse that does not read when
// the price is above 0. The price is taken only after the new character exists, through that same Ownerships' takeMoney
// (vtable slot 0, the chokepoint hire.cpp and items.cpp pay through); one log line gives A, the rule, the amount, the price and
// the money before and after.
// TEST-ONLY `resurrect host on|off | host fee <n> | host growth steady|steep`: the option goes to the world server as the host
// would set it (only the host's is accepted). TEST-ONLY `resurrect price`: A, the rule and the price now. TEST-ONLY
// `resurrect money <n>`: this player's purse is set to n.
//
// THE FALLEN TAB (fallentab.cpp) takes the same road: ResurrectBringBackFor is BringBack below, the lever's own function, with
// the row named by its uid, the squadmate the player picked and the price the confirm box showed (a different price refuses).
// ResurrectTabRead and ResurrectFreeMates are the tab's reads. A snapshot also keeps the in-game day (store.cpp StoreGameDay)
// and how the death came (fallenwire.h DeathWhy, from the character's MedicalSystem blood and hunger).
// THE CAMERA ROAD (fallentab.h CameraRoadOffered): while none of this player's characters is alive, or none is free,
// ResurrectBringBackHere takes BringBack's road at the ground point the camera is looking at: the same option / link / loading /
// waiting / price / money checks, except that the price is not asked when every living character is captive and the money is short
// of it (fallentab.h PriceWaived); the camera is never moved. /revive takes it too.
// The spot is the first safe one of the camera's point and the rings round it (CameraSpot:
// the camera's own area loaded here, the terrain's height, no building of its areas within 30 m; characters nearby, enemies
// too, are not judged on this road); the game's character limit refuses on both roads (CharacterLimitPod); the character is made in a NEW squad
// of the player's faction (Faction::spawnEmptySquad(no template, permanent, the spot) - the squad screen's "Add squad" road,
// hire.cpp's splitsquad lever) and goes to other games by the same SPAWN. One [FALLEN] line per bring-back names the spot.
#include "resurrect.h"
#include "spawn.h"           // FindSpawned, FindSpawnedUid, MirrorSlot, SafeReadPosition, CreateOwnInSquad, NameOf, NameSetOwn
#include "store.h"           // EngineWritesBlocked
#include "ownstore.h"        // OwnLeftNoteDeath (T-1062)
#include "net/session.h"     // IsUidMine, IsUidMineAnyThread, SendSpawn
#include "playerfaction.h"   // IsPlayerFaction, LocalPlayerFaction, WireFactionName
#include "appearance.h"      // GroundRaceName
#include "appearance_record.h"   // CaptureAppearanceRecord, SerialiseRecord, DeserialiseRecord, OwnLookQueue, OwnLookResult
#include "stats.h"           // StatsReadOwned, StatsApplyOwn
#include "combat.h"          // ReadAnimalAge01
#include "medical.h"         // DeathCallerCause
#include "hire.h"            // HireRecruitNoEdit, HireSetFaction
#include "items.h"           // ItemApplyingEnter / ItemApplyingLeave
#include "worldsync.h"       // NoteAnnouncedOnTake, NoteNotAnnounced
#include "worldstate.h"      // WorldStateBroughtBack - a named character brought back
#include "soak.h"            // GameplayRunning
#include "addresses.h"       // GameWorldPtr
#include "game/GameWorld.h"  // activeCharacters - the living characters of this player's faction after a load
#include "coop_log.h"
#include "game/Character.h"
#include "game/GameData.h"
#include "game/Inventory.h"
#include "game/Faction.h"     // getName - the faction named on the not-counted line
#include "zones.h"           // TownDistances
#include "relations.h"       // RelationsTagLevel - two players' standing (the enemy rule for another player's character)
#include "fallentab.h"       // FallenTabCommand - `resurrect tab ...`
#include "../common/nametag.h"
#include "../common/fallenwire.h"
#include "../common/townrefill.h"   // T-1492 fold 2: WorldStamp / SameWorld - a REMOVE kept across a teardown stays in its own world
#include "../common/playerstab.h"   // T-1492 fold 1: EscapeHash - the REMOVE's message line
#include "../common/spimport.h"   // T-1021: RaceCopySid, IsCopySid - the bring-back's race look-alike id
#include "../common/admintool.h"   // FallenPick - /revive's row by name (the world server counts by the same rule)
#include "../common/resurrectfee.h"
#include "../common/statswire.h"
#include <Windows.h>
#include <cstring>
#include <ctime>
#include <locale>
#include <map>
#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <vector>

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlNotOwnLogged;   /* [FALLEN] uid */
static swlogbudget::Gate s_rlRemoveLines;   /* [FALLEN] the unanswered REMOVE */
static swlogbudget::Gate s_rlTableMalformed;   /* [FALLEN] a FALLEN message */

namespace coop {

long long ItInvItemCount(::Inventory* inv);   // items.cpp: every item in every section, -1 unreadable
int GroundTerrainHeightAt(float x, float z, float* out);   // combat.cpp: the terrain height at (x,z) - 1 a height, 0 no terrain, -1 not read. MAIN THREAD (the camera road's spot)

namespace {

const int kRing = 256;   /* deaths noted between two ticks: a whole squad wiped at one moment fits (the list keeps 40) */
volatile LONG64 g_ring[kRing];   // 0 = free; else uid | (cause << 32) | (unique << 40)
const size_t kMedicalOff = 0x458;        // Character -> MedicalSystem (spawn.cpp / medical.cpp kMedicalOffset)
const size_t kRobotLimbsOff = 0xC8;      // MedicalSystem -> RobotLimbs* (0 = all four limbs whole; clothing.cpp)
const size_t kLimbStateOff = 0x10;       // RobotLimbs -> LimbState[4] (int each; limbwire.h)
const size_t kMoveOff = 0x640;           // Character -> movement object; recruit writes its +0x20 = 2 (answers-recruit1.md:72)
const size_t kMoveField = 0x20;
const size_t kAiOff = 0x1A0;             // Character -> object whose +0xDC recruit writes = 9 (answers-recruit1.md:72)
const size_t kAiField = 0xDC;
const size_t kSlaveSbOff = 0x1A0;        // Character -> StateBroadcastData*, whose int +0x00 is the slave state (spawn.cpp kSlaveSbOff);
                                         // the same pointer as kAiOff: recruit writes that object's +0xDC
const size_t kInSomethingOff = 0x2F8;    // Character int inSomething: 1 bed, 2 cage (spawn.cpp kCarryInSomethingOff)
const size_t kChainedOff = 0x320;        // Character chained byte, setChainedMode's first write (items.cpp kCapChainedOff)
const size_t kBeingCarriedOff = 0x3D4;   // Character bool _isBeingCarried, which getPickedUp sets (spawn.cpp kBeingCarriedOff)
const size_t kVtIsEnemyOf = 0x3E8;       // Character vtable: isEnemyOf(other, factorInDisguises) (combat.cpp kRsVtIsEnemy)
const size_t kSqActiveOff = 0x1D8;       // Platoon -> ActivePlatoon (hire.cpp kSsActivePlatoonOff)
long long g_camBack = 0, g_camAlive = 0, g_camNoRow = 0, g_camSquadFailed = 0;   // the camera road: bring-backs, and refusals per reason (no enemy refusal there)
long long g_camSquadRemoved = 0, g_camSquadKept = 0, g_camSquadRemoveFault = 0,
          g_atLimit = 0, g_limitUnread = 0;          // the camera road's new squads removed / kept / faulted, the character limit
long long g_camSpot[swtab::kSpotCodes] = { 0 };      // the camera road's spot refusals per swtab::kSpot* reason
long long g_p163Lines = 0;                           // PROBE P163 lines written
std::vector<swfallen::Fallen> g_list;    // this game's copy of the world server's list: newest first, at most swfallen::kFallenKeep
std::vector<swfallen::Taken> g_taken;    // rows brought back (or reported ALIVE, or REMOVEd - T-1492) here that the last TABLE still listed; kept across a world teardown
std::map<unsigned int, int> g_removeAnswer;   // T-1492: a REMOVE's answer until the tab reads it (1 removed, 2 given up)
long long g_removesSent = 0, g_removesNotSent = 0, g_removesResent = 0, g_removesDone = 0, g_removesGivenUp = 0;
unsigned int g_removeLines = 0;          // SW_FIRSTLOG budget of the REMOVE lines (asked / answered / refused)
// T-1492 fold 1: a REMOVE's answer on the game's own message line (StoreShowPlayerLine, as a bring-back's success), said from here so
// it shows with the tab closed or after a load; held until gameplay runs, tried every kSayEveryMs, at most kSayTries times.
struct RemoveSay { unsigned int uid; int removed; std::string name; int tries; unsigned int lastMs; RemoveSay() : uid(0), removed(0), tries(0), lastMs(0) {} };
std::vector<RemoveSay> g_removeSay;
const unsigned int kSayEveryMs = 2000;
const int kSayTries = 5;
long long g_removeSaid = 0, g_removeSayDropped = 0, g_removesOtherWorld = 0;
std::vector<swfallen::PendWire> g_pendWire;   // the last TABLE's pending rows (brought back, not yet in a finished save)
struct AddWait { swfallen::Fallen f; int gen; unsigned int sentMs; int tries; int noSeq; AddWait() : gen(-1), sentMs(0), tries(0), noSeq(0) {} };   // noSeq 1: sent in form 4 (the DEV lever resurrect old046)
std::vector<AddWait> g_addWait;          // ADDs the world server has not listed yet (sent again until it does, or kAddTries)
#ifdef SW_DEV_BUILD
std::map<unsigned int, unsigned int> g_old046;   // DEV lever `resurrect old046`: uid killed -> the uid its fallen row carries (its own, or `id <n>`); taken at its snapshot
#endif
std::vector<unsigned int> g_unsaved;     // rows brought back in this world since this game's last finished save
std::map<unsigned int, unsigned int> g_backRowOf;   // a character brought back in this world -> the uid of the row it came from (ResurrectLeftForGood)
std::vector<unsigned int> g_savedOwed;   // bring-backs a finished save holds, until a TABLE no longer shows them pending
int g_savedOwedGen = -1;                 // the link the owed SAVED last went out on
unsigned int g_savedOwedMs = 0;         // and when (sent again after swfallen::kRetryMs until a TABLE no longer shows them pending)
std::vector<swfallen::Fallen> g_table;   // the last TABLE's listed rows as the world server sent them
bool g_reconWanted = true;               // the list's checks are owed: a TABLE arrived, or a world was loaded
unsigned int g_lastBackUid = 0;          // the character the lever last brought back (TEST: resurrect killlast)
int g_worldEpoch = 0, g_reconEpoch = -1; // world loads seen / the one whose first look at the listed rows was logged
bool g_pendWanted = true;                // the pending bring-backs are to be judged: a TABLE arrived, a world was loaded, or an event came
int g_pendWaiting = 0;                   // the rows an event can still settle, at the last look ...
long long g_pendSig = -1;                // ... and the events' state then (PendSig)
std::map<unsigned int, std::pair<int, unsigned int> > g_pendSent;  // uids answered (SAVED or UNDO) in this world -> the link it went out on and when: not judged again until PendAskAgain
std::map<unsigned int, unsigned int> g_pendClaims;   // a living character's hand serial -> the pending row he answers for, in this world (swfallen::PendJudge)
std::set<std::pair<unsigned int, int> > g_pendSaid;   // (uid, reason) of the waits said in this world: each reason once per row
long long g_pendLooks = 0, g_pendWaits = 0, g_pendClosed = 0, g_pendNotSent = 0;   // looks that judged a row / waits said / undone after a closed record / answers not sent
long long g_aliveSent = 0, g_savedSent = 0, g_undoSent = 0, g_addsResent = 0, g_addsDropped = 0, g_reconRuns = 0;
int g_tableGen = -1, g_askedGen = -1;    // StoreLinkGen() of the link the copy came from / an ASK went on since it was cleared (-1 none)
std::string g_tableSaid;
long long g_adds = 0, g_addsNotSent = 0, g_tables = 0, g_tableMalformed = 0, g_takesSent = 0, g_takesNotSent = 0, g_takesResent = 0, g_asks = 0, g_backUniques = 0;
std::set<unsigned int> g_seen;           // uids snapshotted (or refused) in this world: one snapshot per uid (FallenNoteOnce)
volatile LONG64 g_noted = 0, g_ringFull = 0, g_notMine = 0;
long long g_snaps = 0, g_snapGone = 0, g_snapNotOwnFaction = 0, g_snapNoStats = 0, g_snapNoLook = 0;
long long g_snapAnimals = 0, g_snapUniques = 0, g_backs = 0, g_backRefused = 0, g_backRecruit = 0, g_backLookApplied = 0;
long long g_backLookFailed = 0, g_snapRepeat = 0, g_snapBlocked = 0, g_snapFault = 0;
long long g_snapGoneEarly = 0;     // T-1062: gone before its snapshot read anything - no left note (ResurrectLeftMissWords)
long long g_aliveHeldByNote = 0;   // T-1062: a listed row alive in the loaded world whose left note says the death came after the save - no ALIVE
long long g_fallenKilled = 0, g_fallenWaitUnknown = 0, g_fallenKillFault = 0;   // T-1578 (owner 2078): the load rule's kills, rows that waited (unknown), kills that did not take
std::vector<unsigned int> g_seqUids; std::vector<unsigned long long> g_seqSeqs;   // T-1578: the last TABLE's listed rows (uid, the death's write number) ...
int g_seqGen = -1;                       // ... from link g_seqGen (-1 none): kept through a world teardown for the next load's overlay; cleared when the link goes
std::map<unsigned int, std::set<std::string> > g_waitSaid;   // T-1578: each uid's waiting reasons said in this world (each reason once per row)
/* died (T-1578, a row with no write number - recSeq 0): the row's diedUnix; newest is then the latest world server copy's time (none: found 0) */
struct KillDue { unsigned int uid, serial; unsigned long long recSeq, newest, died; int found; std::string name; KillDue() : uid(0), serial(0), recSeq(0), newest(0), died(0), found(0) {} };
std::vector<KillDue> g_killDue;          // T-1578: rows whose character the load rule kills at the next tick (KillDuePass)
std::set<unsigned int> g_waitUids;       // T-1578 review fold 6: the rows that waited at the last look (Reconcile) - looked at again on an event, never on a timer
long long g_waitSigLast = -1;            // T-1578 review fold 6: the events' state when they last waited (WaitSig)
long long g_backOriginalHere = 0;  // T-1062: bring-backs refused because the row's own character is alive in the loaded world
long long g_besideRefused[swfallen::kBesideCodes] = { 0 };   // bring-backs refused by the placement rules, per reason
long long g_enemyUnable = 0, g_enemyListBad = 0;   // near enemies that could not fight (not counted) / enemy walks refused: no readable list
long long g_besideAllowed = 0, g_besideNamed = 0, g_enemyUnknown = 0, g_placeKnown = 0, g_placeNone = 0, g_placeNoList = 0, g_killOther = 0;
int g_notOwnLogged = 0;
std::vector<swfallen::BackRow> g_back;   // the last TABLE's back rows (bring-backs a finished save holds)
std::set<unsigned int> g_backHere;       // characters this lever brought back in this world (killother passes them over)
// the host options (resurrectfee.h), from the world server's OPTIONS map; g_optSeen: the keys the map being read named (1 on, 2 fee, 4 growth)
int g_optOn = 0, g_optGrowth = swfee::kDefaultGrowth, g_optSeen = 0;
long long g_optAmount = swfee::kDefaultAmount;
long long g_feeCharged = 0, g_feeTotal = 0, g_feeFree = 0, g_feeRefusedOff = 0, g_feeRefusedShort = 0, g_feeMoneyUnread = 0, g_feeUnpaid = 0;
long long g_feeOptionsSent = 0, g_feeLastPrice = -1, g_feePendingFull = 0, g_feePriceChanged = 0;
swfallen::BackCount g_feeLast;           // the last bring-back's (or `resurrect price`'s) count
const size_t kFacOwnershipsOff = 0x80;   // Faction -> Ownerships (hire.cpp kFacOwnershipsOff, Confirmed bytes 0x682865)
const size_t kOwnMoneyOff = 0x88;        // Ownerships money (hire.cpp kOwnMoneyOff, items.cpp, Confirmed)

struct Pending { unsigned int uid; unsigned int deadUid; std::string name, raceBefore, tmpl, made; int road; int animal; DWORD at;
                 int statsHave; unsigned int stats[swfallen::kStatsCount]; };   /* made: T-1021's template words (chosen, id, race, sex) */
std::vector<Pending> g_pending;   // bring-backs whose look waits (MAIN THREAD)

std::string N(long long v) { std::ostringstream o; o << v; return o.str(); }
std::string F1(float v) { std::ostringstream o; o.imbue(std::locale::classic()); o.setf(std::ios::fixed); o.precision(1); o << v; return o.str(); }
std::string X(const void* p) { std::ostringstream o; o << p; return o.str(); }

// ---- T-1021: the template the bring-back creates on (fallenwire.h BackTemplateChoice) ----
/* the record with string id *sid (GameDataContainer::getData, a lookup that creates nothing); 0 = none or a fault */
void* RecordByIdPod(const std::string* sid)
{
    __try { return coop::GameWorldPtr() != 0 ? (void*)coop::GameWorldPtr()->gamedata.getData(*sid) : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the CHARACTER record with shown name *name (findRecordByName - the road a row from before T-1021 takes); 0 = none or a fault */
void* RecordByNamePod(const std::string* name)
{
    __try { return coop::GameWorldPtr() != 0 ? (void*)coop::GameWorldPtr()->gamedata.findRecordByName(*name, RECORD_CHARACTER) : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the string ids of record g's reference list *key, in its order (plain C++; RefSidsPod is its __try). 1 = read (an absent list is
   empty), -1 = a fault */
int RefSidsImpl(const ::GameData* g, const std::string* key, std::vector<std::string>* out)
{
    typedef GameHashMap<std::string, Ogre::vector<GameDataReference>::type>::type M;
    M::const_iterator it = g->referenceLists.find(*key);
    if (it == g->referenceLists.end()) return 1;
    for (size_t i = 0; i < it->second.size(); ++i) out->push_back(it->second[i].sid);
    return 1;
}
int RefSidsPod(const void* g, const std::string* key, std::vector<std::string>* out)
{
    if (g == 0) return -1;
    __try { return RefSidsImpl((const ::GameData*)g, key, out); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* the squad record (GameData) of a squad container: ActivePlatoon +0x78 -> Platoon +0x108 - the record whose 'race override' list
   the engine's race roll reads first (0x7FE600 from the factory 0x580CE0, F1332 / F1336); 0 = none or unreadable */
void* SquadRecordPod(const void* activePlatoon)
{
    if (activePlatoon == 0) return 0;
    __try { const char* p = *(const char* const*)((const char*)activePlatoon + 0x78); return p != 0 ? *(void* const*)(p + 0x108) : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
std::string SidListWords(const std::vector<std::string>& v)
{
    if (v.empty()) return "none";
    std::string w;
    for (size_t i = 0; i < v.size(); ++i) w += (i ? "," : "") + v[i];
    return w;
}

// ---- POD reads (no objects with destructors in a __try frame: C2712) ----
int IntAtPod(const void* c, size_t objOff, size_t fieldOff)   // *( *(c+objOff) + fieldOff ), -1 unreadable
{
    __try
    {
        const char* o = *(const char* const*)((const char*)c + objOff);
        if (o == 0) return -1;
        return *(const int*)(o + fieldOff);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// 0..4 limbs whole (4 when there is no RobotLimbs record), -1 unreadable. *record = 1 when a RobotLimbs record exists.
int LimbsWholePod(const void* c, int* record)
{
    *record = 0;
    __try
    {
        const char* med = (const char*)c + kMedicalOff;
        const char* rl = *(const char* const*)(med + kRobotLimbsOff);
        if (rl == 0) return 4;
        *record = 1;
        int whole = 0;
        for (int i = 0; i < 4; ++i) if (*(const int*)(rl + kLimbStateOff + 4 * i) == 0) ++whole;
        return whole;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
::Inventory* InventoryPod(::Character* c)
{
    __try { return c->inventory; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int ClearAllPod(::Inventory* inv)   // 1 called, 0 faulted
{
    __try { inv->clearAll(true, false); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void* SquadPod(::Character* c)
{
    __try { return (void*)c->getSquad(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int HandPod(::Character* c, unsigned int* index, unsigned int* serial)
{
    __try { const hand& h = c->getHandle(); *index = h.index; *serial = h.serial; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
// The character's hand serial, type and index - the person id the squad files use (T-1575 F2495: coopown::HandIdFull); 0 = a fault.
int HandIdPod(::Character* c, int* serial, int* type, int* index)
{
    __try { const hand& h = c->getHandle(); *serial = (int)h.serial; *type = (int)h.type; *index = (int)h.index; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// The squadmate's own states (fallenwire.h MateState: dead .. slaveState). 0 = a fault (every state is then unreadable).
int MateStatesPod(::Character* c, swfallen::MateState* m)
{
    __try
    {
        m->dead = c->hasDied() ? 1 : 0;
        m->unconscious = c->isUnconscious() ? 1 : 0;
        m->carried = *((const unsigned char*)c + kBeingCarriedOff) != 0 ? 1 : 0;
        m->inSomething = *(const int*)((const char*)c + kInSomethingOff);
        m->chained = *((const unsigned char*)c + kChainedOff) != 0 ? 1 : 0;
        const char* sb = *(const char* const*)((const char*)c + kSlaveSbOff);
        /* no slave-state record: never a slave (free); a value outside the engine's range does not read (SlaveSendFor's check) */
        const int st = sb != 0 ? *(const int*)sb : 0;
        m->slaveState = (st >= 0 && st <= coopslave::kSlaveStateMax) ? st : -1;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { m->dead = m->unconscious = m->carried = m->inSomething = m->chained = m->slaveState = -1; return 0; }
}
// One other character beside the squadmate: *enemy = the squadmate's own isEnemyOf(o, true): 1 / 0, -1 a fault.
typedef char (*IsEnemyOfFn)(::Character*, ::Character*, char);
void EnemyOfPod(::Character* mate, ::Character* o, int* enemy)
{
    *enemy = -1;
    __try
    {
        const IsEnemyOfFn f = *(const IsEnemyOfFn*)(*(const char* const*)mate + kVtIsEnemyOf);
        *enemy = f(mate, o, 1) != 0 ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *enemy = -1; }
}
// The character's MedicalSystem blood and hunger (fallenwire.h DeathWhy). 0 = a fault.
int MedPod(::Character* c, float* blood, float* hunger)
{
    __try { *blood = c->medical.blood; *hunger = c->medical.hunger; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *blood = 0.0f; *hunger = 0.0f; return 0; }
}
const size_t kApPlatoonOff = 0x78;       // ActivePlatoon -> Platoon* (items.cpp kApPlatoon)
// The squad's name: its Platoon's name (a RootObjectBase, name at +0x18 as a character's - spawn.cpp NameOf). "" unread.
void* PlatoonPod(void* squad)
{
    __try { return squad != 0 ? *(void**)((char*)squad + kApPlatoonOff) : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
::Faction* FactionPod(::Character* c)
{
    __try { return c->getOwnerFactionDirect(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
// The squadmate read for the placement rules (fallenwire.h MateState).
void ReadMate(::Character* c, unsigned int uid, swfallen::MateState* m)
{
    *m = swfallen::MateState();
    if (c == 0) return;
    m->found = 1;
    m->mine = (uid != 0 && net::IsUidMine(uid)) ? 1 : 0;
    m->ownFaction = IsPlayerFaction(c->getOwnerFactionDirect()) ? 1 : 0;
    MateStatesPod(c, m);
}
// The enemy rule's rows: every other living loaded character within twice the radius of `at` (the squadmate's position), its
// ground distance, whether the squadmate calls it an enemy and whether it can fight (its states, read as the squadmate's;
// fallenwire.h AbleToFight). An enemy is what fallenwire.h EnemyVerdict says: the squadmate's own isEnemyOf, or, for another
// player's character (a stand-in faction), the two players' standing at hostile (relations.cpp RelationsTagLevel, the name tag's
// judgement). *nearName = the nearest counted enemy's name and "(uid <n>, isEnemyOf=<a>, playersStanding=<level>)". *unableText = each enemy within the radius that
// cannot fight (at most kUnableShown): its name, uid, why (fallenwire.h UnableWhy), distance and the six states. *skippedText =
// the nearest kUnableShown characters of other factions within the radius NOT counted, nearest first, each with why (fallenwire.h NotCountedWhy),
// its faction, isEnemyOf's answer and the players' standing; *skipped = how many there were. false = the loaded characters
// cannot be walked (no world, or a list of implausible size): the rule cannot be judged.
const size_t kUnableShown = 4;
struct NearSeen { float dist; size_t row; bool operator<(const NearSeen& o) const { return dist < o.dist; } };
const char* PairWord(int level)
{
    return level == nametag::kHostile ? "hostile" : level == nametag::kNeutral ? "neutral" : level == nametag::kFriendly ? "friendly"
         : level == nametag::kUnknown ? "unread" : "-";
}
bool EnemiesNear(::Character* mate, const Ogre::Vector3& at, swfallen::EnemyCount* out, std::string* nearName, std::string* unableText,
                 std::string* skippedText, int* skipped)
{
    nearName->clear(); unableText->clear(); skippedText->clear(); *skipped = 0;
    *out = swfallen::EnemyCount();
    if (coop::GameWorldPtr() == 0) return false;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return false;
    std::vector<swfallen::NearRow> rows; std::vector< ::Character*> who; std::vector<swfallen::MateState> states;
    std::vector<int> charEnemy, pairLevel;   /* per row: isEnemyOf's answer, and the players' standing (-2 not another player's) */
    ::Faction* mine = FactionPod(mate);
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* o = *it;
        if (o == 0 || o == mate) continue;
        Ogre::Vector3 p(0.0f, 0.0f, 0.0f);
        if (!SafeReadPosition(o, &p)) continue;
        const float dx = p.x - at.x, dz = p.z - at.z, d = std::sqrt(dx * dx + dz * dz);
        if (!(d <= 2.0f * swfallen::kEnemyNearUnits)) continue;
        swfallen::MateState st;
        MateStatesPod(o, &st);
        if (st.dead == 1) continue;
        swfallen::NearRow r; r.dist = d;
        int ce = -1;
        EnemyOfPod(mate, o, &ce);
        int level = -2, hostile = -1;
        ::Faction* theirs = FactionPod(o);
        if (theirs != 0 && theirs != mine && !IsPlayerFaction(theirs) && IsStandInFaction(theirs))
        {
            int reads = 0;
            level = RelationsTagLevel(mine, theirs, &reads);
            hostile = level == nametag::kHostile ? 1 : (reads > 0 ? 0 : -1);
        }
        r.enemy = swfallen::EnemyVerdict(ce, hostile);
        r.able = swfallen::AbleToFight(st);
        rows.push_back(r); who.push_back(o); states.push_back(st); charEnemy.push_back(ce); pairLevel.push_back(level);
    }
    const swfallen::EnemyCount e = swfallen::CountEnemiesNear(rows, swfallen::kEnemyNearUnits);
    if (e.nearestRow >= 0)
    {
        NameOf(who[(size_t)e.nearestRow], nearName);
        const size_t nr = (size_t)e.nearestRow;
        *nearName += " (uid " + N(FindSpawnedUid(who[nr])) + ", isEnemyOf=" + N(charEnemy[nr]) + ", playersStanding="
                   + (pairLevel[nr] == -2 ? std::string("-") : std::string(PairWord(pairLevel[nr]))) + ")";
    }
    size_t shown = 0;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (rows[i].enemy != 1 || rows[i].able != 0 || !(rows[i].dist <= swfallen::kEnemyNearUnits)) continue;
        if (shown++ >= kUnableShown) { *unableText += " ..."; break; }
        const swfallen::MateState& s = states[i];
        std::string nm; NameOf(who[i], &nm);
        *unableText += std::string(shown > 1 ? ";" : "") + " '" + nm + "' uid=" + N(FindSpawnedUid(who[i])) + " " + swfallen::UnableWhy(s)
                     + " at " + F1(rows[i].dist / 10.0f) + " m dead/ko/carried/inSomething/chained/slave=" + N(s.dead) + "/" + N(s.unconscious)
                     + "/" + N(s.carried) + "/" + N(s.inSomething) + "/" + N(s.chained) + "/" + N(s.slaveState);
    }
    std::vector<NearSeen> notCounted;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (*swfallen::NotCountedWhy(rows[i], swfallen::kEnemyNearUnits) == 0 || FactionPod(who[i]) == mine) continue;   /* the squadmate's own faction: never an enemy, not listed */
        NearSeen ns; ns.dist = rows[i].dist; ns.row = i; notCounted.push_back(ns);
    }
    std::sort(notCounted.begin(), notCounted.end());
    *skipped = (int)notCounted.size();
    for (size_t k = 0; k < notCounted.size() && k < kUnableShown; ++k)
    {
        const size_t i = notCounted[k].row;
        std::string nm; NameOf(who[i], &nm);
        ::Faction* f = FactionPod(who[i]);
        std::string fn = f != 0 ? f->getName() : std::string("?");
        *skippedText += std::string(k ? " |" : "") + " '" + nm + "' uid=" + N(FindSpawnedUid(who[i])) + " at " + F1(rows[i].dist / 10.0f)
                      + " m faction='" + fn + "' why=" + swfallen::NotCountedWhy(rows[i], swfallen::kEnemyNearUnits)
                      + " isEnemyOf=" + N(charEnemy[i]) + " playersStanding=" + (pairLevel[i] == -2 ? std::string("-") : std::string(PairWord(pairLevel[i])));
    }
    *out = e;
    return true;
}
void OwnFactionRows(std::vector<swfallen::SquadRow>* rows, std::vector< ::Character*>* chars, int* alive, int* dead);   // below
// The record name of the town nearest (x, z) - fallenwire.h NearestTown over zones.cpp TownDistances; "" none.
std::string TownNear(float x, float z)
{
    std::vector<std::pair<std::string, float> > raw; unsigned faults = 0;
    if (!TownDistances(x, z, &raw, &faults)) { ++g_placeNoList; return std::string(); }
    std::vector<swfallen::TownDist> rows(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) { rows[i].name = raw[i].first; rows[i].dist = raw[i].second; }
    const int k = swfallen::NearestTown(rows);
    return k >= 0 ? rows[(size_t)k].name : std::string();
}

int ObjPosPod(void* obj, float* x, float* z)   // RootObjectBase's position field (no virtual call); 1 read, 0 a fault
{
    __try { const ::RootObjectBase* r = (const ::RootObjectBase*)obj; *x = r->pos.x; *z = r->pos.z; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
// One area the camera road may use: in the engine's active zones and with its saved buildings made - the zone's loaded byte
// ZoneMap+0xB1, which the engine sets after it made the zone's buildings (zones.cpp ZoneLoadedSectorTri). 1 yes, 0 no.
int AreaLoadedHere(int ax, int ay, const int* sx, const int* sy, int zones)
{
    for (int z = 0; z < zones; ++z) if (sx[z] == ax && sy[z] == ay) return ZoneLoadedSectorTri(ax, ay) == 1 ? 1 : 0;
    return 0;
}
// THE CAMERA'S POINT: PlayerInterface 0x7F1DC0 (the PlayerInterfaceViewPoint row; Vector3* (PlayerInterface*, Vector3* out)) -
// PlayerInterface+0x30 -> +0x58 Ogre::Node::getPosition: the camera object's centre node, which focusCamera (0x7F1F10 ->
// 0x6B00F0, Node::setPosition) sets to the point it is asked to look at, and round which the engine's zone keeper (0xA0E950)
// keeps the 3x3 areas loaded. The PlayerInterface is the PlayerInterfaceGlobal var (as speech.cpp TkP25GatePod reads both).
// speech.cpp hooks 0x7F1DC0; its hook answers differently only for startPlayerConversation's own call, so this call gets the
// engine's answer. 1 read, 0 no PlayerInterface / no table row, -1 a fault. MAIN THREAD.
unsigned long long kRsViewPointRva = 0; static coop::AddrReg kRsViewPointRva_reg("PlayerInterfaceViewPoint", &kRsViewPointRva);   /* Steam_1.0.65 0x7F1DC0 */
unsigned long long kRsPlayerIfaceRva = 0; static coop::AddrReg kRsPlayerIfaceRva_reg("PlayerInterfaceGlobal", &kRsPlayerIfaceRva);   /* Steam_1.0.65 0x2133630 (var) */
typedef void* (*RsViewPointFn)(void* playerInterface, float* out);
int ViewPointPod(float* x, float* y, float* z)
{
    *x = 0.0f; *y = 0.0f; *z = 0.0f;
    if (kRsViewPointRva == 0 || kRsPlayerIfaceRva == 0) return 0;
    __try
    {
        void* const pi = *(void* const*)coop::AddrAbs(kRsPlayerIfaceRva);
        if (pi == 0) return 0;
        float v[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        ((RsViewPointFn)coop::AddrAbs(kRsViewPointRva))(pi, v);
        *x = v[0]; *y = v[1]; *z = v[2];
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *x = 0.0f; *y = 0.0f; *z = 0.0f; return -1; }
}
const float kViewPointLimit = 1.0e7f;   /* a world position lies well inside this (64 areas of 4608 units); beyond it, or not a number: unread */
const int kSpotZonesCap = 256;
const int kSpotBuildingsCap = 4096;
// THE CAMERA ROAD's spot (swtab::SpotCandidates / FirstSafeSpot): the ground point the camera is looking at first, then the
// rings round it. 1 = *at (its height the terrain's there), 0 = none (*why a swtab::kSpot* reason). The buildings judged are
// those of the candidates' areas and their neighbours (LoadedBuildingsInSector, each loaded area once); a spot is clear when no
// such building's position is within kSpotClearUnits of it and the ground that far round it lies in loaded areas (a building in
// an area not loaded here is on no list). Characters nearby are not judged: the player chose where to look, so an enemy nearby
// never refuses a spot. *detail: the counts the log line gives.
int CameraSpot(Ogre::Vector3* at, int* why, std::string* detail)
{
    *why = swtab::kSpotNoCamera;
    float cx = 0.0f, cy = 0.0f, cz = 0.0f;
    const int vr = ViewPointPod(&cx, &cy, &cz);
    if (vr != 1 || !(cx > -kViewPointLimit && cx < kViewPointLimit) || !(cz > -kViewPointLimit && cz < kViewPointLimit))
    {
        *detail = "the camera's point did not read (" + (vr == 0 ? std::string("no PlayerInterface or no table row") : vr < 0 ? std::string("a fault")
                : "not a world position: " + F1(cx) + "," + F1(cz)) + ") -> " + swtab::SpotTag(*why);
        return 0;
    }
    const std::vector<swtab::SpotXZ> cands = swtab::SpotCandidates(cx, cz);
    static int sx[kSpotZonesCap], sy[kSpotZonesCap];
    const int zones = ActiveZoneSectors(sx, sy, kSpotZonesCap);
    std::vector<Sector> areas;   /* the candidates' areas and their eight neighbours, each once */
    for (size_t k = 0; k < cands.size(); ++k)
    {
        const Sector o = SectorOf(cands[k].x, cands[k].z);
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
            {
                Sector s; s.x = o.x + dx; s.y = o.y + dy;
                bool have = false;
                for (size_t j = 0; j < areas.size(); ++j) if (areas[j].x == s.x && areas[j].y == s.y) { have = true; break; }
                if (!have) areas.push_back(s);
            }
    }
    static void* list[kSpotBuildingsCap];
    std::vector<swtab::SpotXZ> blds;
    int walked = 0, unread = 0, truncated = 0, posFaults = 0;
    for (size_t i = 0; i < areas.size(); ++i)
    {
        if (!AreaLoadedHere(areas[i].x, areas[i].y, sx, sy, zones)) continue;
        int tr = 0;
        const int nb = LoadedBuildingsInSector(areas[i].x, areas[i].y, list, kSpotBuildingsCap, &tr);
        if (nb < 0) { ++unread; continue; }
        ++walked;
        if (tr != 0) ++truncated;
        for (int b = 0; b < nb; ++b) { float bx = 0.0f, bz = 0.0f; if (ObjPosPod(list[b], &bx, &bz)) blds.push_back(swtab::SpotXZ(bx, bz)); else ++posFaults; }
    }
    const int whole = (zones >= 0 && unread == 0 && truncated == 0 && posFaults == 0) ? 1 : 0;
    std::vector<swtab::SpotTry> tries(cands.size());
    std::vector<float> ys(cands.size(), 0.0f);
    int loaded = 0, ground = 0, edge = 0;   /* no enemy walk on this road */
    const float m = swtab::kSpotClearUnits;
    for (size_t k = 0; k < cands.size(); ++k)
    {
        const Sector s = SectorOf(cands[k].x, cands[k].z);
        tries[k].loaded = AreaLoadedHere(s.x, s.y, sx, sy, zones);
        if (!tries[k].loaded) continue;
        ++loaded;
        float g = 0.0f;
        tries[k].ground = GroundTerrainHeightAt(cands[k].x, cands[k].z, &g) == 1 ? 1 : 0;
        if (!tries[k].ground) continue;
        ++ground; ys[k] = g;
        int inside = 1;   /* the four corners kSpotClearUnits out lie in loaded areas */
        for (int q = 0; q < 4 && inside; ++q)
        {
            const Sector e = SectorOf(cands[k].x + ((q & 1) ? m : -m), cands[k].z + ((q & 2) ? m : -m));
            if (!AreaLoadedHere(e.x, e.y, sx, sy, zones)) inside = 0;
        }
        if (!inside) { ++edge; continue; }
        tries[k].clear = swtab::SpotClear(cands[k], blds, m);
    }
    const std::string counts = "camera point " + F1(cx) + "," + F1(cz) + " area " + SectorString(SectorOf(cx, cz))
            + " candidates=" + N((long long)cands.size()) + " loaded=" + N(loaded) + " ground=" + N(ground) + " byUnloadedEdge=" + N(edge)
            + " buildings=" + N((long long)blds.size()) + " areas walked=" + N(walked) + "/" + N((long long)areas.size()) + " unread=" + N(unread)
            + " truncated=" + N(truncated) + " posFaults=" + N(posFaults) + " zones=" + N(zones) + " clear=" + F1(m / 10.0f) + " m";
    const int pick = swtab::FirstSafeSpot(tries, whole, why, zones >= 0 ? 1 : 0);   /* the area list unread: listUnread, not notLoaded */
    *detail = counts + " -> " + swtab::SpotTag(*why);   /* the first clear spot is taken */
    if (pick < 0) return 0;
    *at = Ogre::Vector3(cands[(size_t)pick].x, ys[(size_t)pick], cands[(size_t)pick].z);
    *detail += " (" + (pick == 0 ? std::string("the camera's point") : "ring " + N(swtab::SpotRingOf(pick)) + ", bearing " + N(swtab::SpotBearingOf(pick))) + ")";
    return 1;
}
void* NewPlayerSquadPod(::Faction* f, const Ogre::Vector3* p, void** apOut)   // Faction::spawnEmptySquad; the Platoon, 0 none or a fault
{
    *apOut = 0;
    if (f == 0) return 0;   /* no player faction: no squad (the caller counts it as squadFailed) */
    __try
    {
        void* pl = (void*)f->spawnEmptySquad(0, true, *p);
        if (pl != 0) *apOut = *(void**)((char*)pl + kSqActiveOff);
        return pl;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *apOut = 0; return 0; }
}
// THE GAME'S CHARACTER LIMIT: the int the hire step 0x7FED10 compares the player faction's living count with (cmp eax,
// [CharacterLimit]; jge refuse - the count is 0x7F2270, the faction's squads' members not hasDied). 1 read, 0 no table row / a fault.
unsigned long long kRsCharLimitRva = 0; static coop::AddrReg kRsCharLimitRva_reg("CharacterLimit", &kRsCharLimitRva);   /* Steam_1.0.65 0x2132EF0, an int var */
int CharacterLimitPod(int* out)
{
    *out = 0;
    if (kRsCharLimitRva == 0) return 0;
    __try { *out = *(const int*)coop::AddrAbs(kRsCharLimitRva); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *out = 0; return 0; }
}
static int g_capTest = 0;   /* TEST-ONLY (`resurrect cap <n>`, T-556): 0 the game's limit; n > 0 BRING BACK refuses at n living characters (this game, until it closes or `resurrect cap 0`) */
static int LimitInForce(int* out)   /* the limit BRING BACK judges by: the game's, lowered by the test cap (swtab::LimitForRefusal) */
{
    int limit = 0;
    const int read = CharacterLimitPod(&limit);
    return swtab::LimitForRefusal(read, limit, g_capTest, out);
}
// The camera road's new squad, made for a character that did not come, is removed while it holds nobody: Faction::removeSquad
// (the engine's own discard of a squad; store.cpp's detour books it as the engine's). The member count is ActivePlatoon+0x58
// (handoff.cpp SquadReadPod; the hire step reads it as the squad's size). 1 removed, 0 kept (members in it, or the count does not
// read), -1 the removal faulted.
const size_t kApCountOff = 0x58;
int SquadCountPod(void* ap, int* n)
{
    __try { *n = *(const int*)((const char*)ap + kApCountOff); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *n = -1; return 0; }
}
int RemoveSquadPod(::Faction* f, void* platoon)
{
    if (f == 0) return -1;
    __try { f->removeSquad((Platoon*)platoon); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int DropNewSquad(void* platoon, void* ap)
{
    if (platoon == 0) return 0;
    int members = 0;   /* no ActivePlatoon: a squad just made, nobody put in it */
    if (ap != 0 && (SquadCountPod(ap, &members) == 0 || members != 0)) { ++g_camSquadKept; return 0; }
    const int r = RemoveSquadPod(LocalPlayerFaction(), platoon);
    if (r == 1) ++g_camSquadRemoved; else ++g_camSquadRemoveFault;
    return r;
}
std::string DropWords(int r)
{
    return r == 1 ? " - the new squad was removed" : r == 0 ? " - the new squad was KEPT (it holds members, or its count does not read)" : " - removing the new squad FAULTED";
}
// PROBE-START: P163
#ifdef SW_DEV_BUILD   /* a DEV probe: its reads feed only this line */
/* PROBE P163 (T-556, LOG ONLY): what the engine's recruit step (PlayerInterface::recruit -> 0x7FED10) answered for a brought-back
   character. 0x7FED10 returns 0 when the player faction's living count is not below the game's character limit (the CharacterLimit
   row - BringBack refuses at it first, so a 0 here means the engine's count and this game's differ); this game's
   own counts beside it show where the limit stands. A line when recruit did not answer 1, or put the character in another
   squad than the chosen one (the engine found it full). */
const long long kP163LineCap = 20;
void P163Recruit(unsigned int uid, int rc, void* engineSquad, void* chosen)
{
    if (rc == 1 && engineSquad == chosen) return;
    if (g_p163Lines >= kP163LineCap) return;
    ++g_p163Lines;
    std::vector<swfallen::SquadRow> rows; std::vector< ::Character*> chars; int alive = 0, dead = 0;
    OwnFactionRows(&rows, &chars, &alive, &dead);
    int inChosen = 0, inEngine = 0;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (rows[i].squad == (unsigned long long)(uintptr_t)chosen) ++inChosen;
        if (rows[i].squad == (unsigned long long)(uintptr_t)engineSquad) ++inEngine;
    }
    int limit = 0;
    const int limitRead = CharacterLimitPod(&limit);
    SW_DEVLOG("[PROBE] RECRUIT recruit uid=" + N(uid) + " answered=" + N(rc) + " (1 joined; 0 refused - the character limit; <0 not called)"
              + " ownFaction alive/dead=" + N(alive) + "/" + N(dead) + " (this game's own, the new one included)"
              + " limit=" + (limitRead ? N(limit) : std::string("unread"))
              + " chosenSquad=" + X(chosen) + " members=" + N(inChosen) + " engineSquad=" + X(engineSquad) + " members=" + N(inEngine)
              + " squadMoved=" + N(engineSquad != chosen ? 1 : 0) + " #" + N(g_p163Lines) + " (PROBE RECRUIT)");
}
#endif
// PROBE-END: P163

// The characters this game drives in its own player faction, in the mirror's order (live and dead). The squad rows feed
// swfallen::PickSquadAnchor; chars[i] is row i's character.
void OwnFactionRows(std::vector<swfallen::SquadRow>* rows, std::vector< ::Character*>* chars, int* alive, int* dead)
{
    *alive = 0; *dead = 0;
    for (int i = 0; i < MirrorCapacity(); ++i)
    {
        unsigned int uid = 0; ::Character* c = 0;
        if (!MirrorSlot(i, &uid, &c) || c == 0 || !net::IsUidMine(uid)) continue;
        if (!IsPlayerFaction(c->getOwnerFactionDirect())) continue;
        swfallen::SquadRow r;
        r.squad = (unsigned long long)(uintptr_t)SquadPod(c);
        r.alive = c->hasDied() ? 0 : 1;
        if (r.alive) ++*alive; else ++*dead;
        rows->push_back(r);
        chars->push_back(c);
    }
}
// The living ones of OwnFactionRows' rows by kind, each one's states read now (ReadMate, as the drop-down's): what the camera road's
// rule judges (fallentab.h CameraRoadOffered, PriceWaived). A living character of this player's faction with no uid (just loaded, or the
// uid table is full) is in no row: it counts as unread, as it may be free. So does a loaded-characters list that cannot be walked.
swtab::OwnTally TallyRows(const std::vector<swfallen::SquadRow>& rows, const std::vector< ::Character*>& chars)
{
    swtab::OwnTally t;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (!rows[i].alive) continue;
        swfallen::MateState m;
        ReadMate(chars[i], FindSpawnedUid(chars[i]), &m);
        swtab::TallyAdd(&t, swtab::OwnKindOf(m));
    }
    if (coop::GameWorldPtr() == 0) { swtab::TallyAdd(&t, swtab::kOwnUnread); return t; }
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) { swtab::TallyAdd(&t, swtab::kOwnUnread); return t; }
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        ::Character* const c = LiveCharacter(*it);
        if (c == 0 || FindSpawnedUid(c) != 0 || !IsPlayerFaction(FactionPod(c))) continue;
        swfallen::MateState m;
        ReadMate(c, 0, &m);
        if (m.dead != 1) swtab::TallyAdd(&t, swtab::OwnKindOf(m));   /* no uid: OwnKindOf answers unread */
    }
    return t;
}
// The one place the tab, the bring-back and `resurrect price` ask whether the price is dropped: money the load has not laid yet is
// judged as not read (fallentab.h MoneyKnown).
int WaivedNow(long long price, int road, const swtab::OwnTally& own, int purseRead, long long money)
{
    return swtab::PriceWaived(price, road, own, swtab::MoneyKnown(purseRead, StoreOwnMoneyHeld()), money);
}

std::string StatsWords(int have, const unsigned int* raw)
{
    if (!have) return "unread";
    float v[3]; std::memcpy(&v[0], &raw[0], 4); std::memcpy(&v[1], &raw[coopstats::kStatsAthleticsIndex], 4); std::memcpy(&v[2], &raw[39], 4);
    return "strength=" + F1(v[0]) + " athletics=" + F1(v[1]) + " attack=" + F1(v[2]);
}

__declspec(noinline) void TakeSnapshot(unsigned int uid, int cause, int unique)
{
    if (!swfallen::FallenNoteOnce(&g_seen, uid)) { ++g_snapRepeat; return; }
    ::Character* c = FindSpawned(uid);
    if (c == 0) { ++g_snapGone; ++g_snapGoneEarly; DebugLog("[FALLEN] uid=" + N(uid) + " died and was gone before its snapshot (snapGone=" + N(g_snapGone) + ")"); return; }
    ::Faction* f = c->getOwnerFactionDirect();
    if (!IsPlayerFaction(f))
    {
        ++g_snapNotOwnFaction;
        if (const int sw_qd = QuietLogDecide(&s_rlNotOwnLogged, "[FALLEN] uid", (unsigned long long)(uid), SW_UIDKEY)) { ++g_notOwnLogged; RateLogOut(sw_qd, "[FALLEN] uid=" + N(uid) + " died - not of this player's faction, not kept (snapNotOwnFaction=" + N(g_snapNotOwnFaction) + ")"); }
        return;
    }
    bool old046 = false; unsigned int old046Row = uid; std::string old046Note;
#ifdef SW_DEV_BUILD
    {   // DEV lever `resurrect old046`: this death's row and died note take the forms a 0.4.6 game wrote
        std::map<unsigned int, unsigned int>::iterator o = g_old046.find(uid);
        if (o != g_old046.end()) { old046 = true; old046Row = o->second; g_old046.erase(o); }
    }
    if (old046)
    {
        int hs = 0, ht = 0, hi = 0;
        const bool hand = HandIdPod(c, &hs, &ht, &hi);
        OwnLeftNoteDeathOld046(hand ? hs : 0, hand ? ht : -1, uid, &old046Note);
    }
    else
#endif
    {   // T-1062: the left note first - a load whose newer squad record no longer holds him then keeps him out (the record is
        // written only after this snapshot: OwnWriteSquad waits on ResurrectDeathsWaiting)
        int hs = 0, ht = 0, hi = 0;
        if (HandIdPod(c, &hs, &ht, &hi)) OwnLeftNoteDeath(hs, ht, hi, uid);
        else OwnLeftNoteDeath(0, -1, 0, uid);
    }
    swfallen::Fallen s;
    s.uid = uid;
    ::GameData* gd = c->getRecordDirect();
    s.templateName = (gd != 0) ? gd->name : std::string();
    if (s.templateName.empty()) { ++g_snapGone; DebugLog("[FALLEN] uid=" + N(uid) + " died - its template record is unreadable, not kept"); return; }
    NameOf(c, &s.name);
    s.race = GroundRaceName(c);
    s.unique = unique ? 1 : 0;
    s.sid = gd->stringID;   /* T-1021: every character's template id (the bring-back finds its own template by it); a named character's is also the key the world server keeps its state under */
    float age = 0.0f;
    s.animal = ReadAnimalAge01(c, &age) ? 1 : 0;
    s.age = s.animal ? age : 0.0f;
    s.statsHave = StatsReadOwned(c, s.stats) ? 1 : 0;
    if (!s.statsHave) ++g_snapNoStats;
    RecordCopy rec;
    if (CaptureAppearanceRecord(c, &rec)) SerialiseRecord(rec, &s.look); else ++g_snapNoLook;
    Ogre::Vector3 pos(0.0f, 0.0f, 0.0f);
    SafeReadPosition(c, &pos);
    FallenPlaceNow(c, &pos);   /* where the body lies, once it is in ragdoll */
    s.x = pos.x; s.y = pos.y; s.z = pos.z;
    s.diedUnix = (unsigned long long)std::time(0);
    s.cause = cause;
    s.place = TownNear(s.x, s.z);
    if (s.place.empty()) ++g_placeNone; else ++g_placeKnown;
    s.day = StoreGameDay();
    float blood = 0.0f, hunger = 0.0f;
    const int medRead = MedPod(c, &blood, &hunger);
    s.why = swfallen::DeathWhy(cause, medRead, blood, hunger);
    s.recSeq = OwnSeqNow();   /* T-1578: the death's own-record write number - the number the left note above carries */
    if (old046) { s.recSeq = 0; s.uid = old046Row; }   /* DEV lever resurrect old046: a 0.4.6 row has no write number; `id <n>` puts a uid naming nobody on it */
    HandPod(c, &s.handIndex, &s.handSerial);
    std::vector<swfallen::SquadRow> rows; std::vector< ::Character*> chars; int alive = 0, dead = 0;
    OwnFactionRows(&rows, &chars, &alive, &dead);
    const std::string squadText = X(SquadPod(c));
    // Every read is done: from here on only this snapshot is touched, so a fault above sends nothing.
    std::vector<char> bytes;
    if (old046) swfallen::EncodeFallenNoSeq(s, &bytes); else swfallen::EncodeFallen(s, &bytes);
    const bool queued = StoreLinkGen() > 0;   /* a game that has never linked to a world server keeps no list */
    bool added = false;
    if (queued)
    {
        AddWait w; w.f = s; w.noSeq = old046 ? 1 : 0;
        std::vector<char> up; if (old046) swfallen::EncodeAddNoSeq(&up, s); else swfallen::EncodeAdd(&up, s);
        added = StoreSendFallen(up);
        if (added) { ++g_adds; w.gen = StoreLinkGen(); w.sentMs = ::GetTickCount(); w.tries = 1; } else ++g_addsNotSent;
        if ((int)g_addWait.size() >= swfallen::kFallenKeep) g_addWait.erase(g_addWait.begin());
        g_addWait.push_back(w);
    }
    ++g_snaps;
    if (s.animal) ++g_snapAnimals;
    if (s.unique) ++g_snapUniques;
    DebugLog("[FALLEN] snapshot #" + N(g_snaps) + " uid=" + N(uid) + " name='" + s.name + "' template='" + s.templateName
             + "' race='" + s.race + "' unique=" + N(s.unique) + " sid='" + s.sid + "'" + " animal=" + N(s.animal) + " age=" + F1(s.age)
             + " stats=" + StatsWords(s.statsHave, s.stats) + " look=" + N(rec.Entries()) + " entries"
             + " at=" + F1(s.x) + "," + F1(s.y) + "," + F1(s.z) + " place='" + swfallen::PlaceWords(s.place) + "'"
             + " cause=" + swfallen::CauseWord(s.cause) + " day=" + N(s.day) + " how='" + swtab::CauseWords(s.why) + "' (blood=" + F1(blood)
             + " hunger=" + F1(hunger) + (medRead ? std::string() : std::string(" unread")) + ")"
             + " hand=" + N(s.handIndex) + "/" + N(s.handSerial) + " recSeq=" + N((long long)s.recSeq) + " bytes=" + N((long long)bytes.size())
             + (added ? " -> ADD sent to the world server (the list is its)" : queued ? " -> ADD waits for the world-server link (sent when it is up)"
                      : " -> NOT kept: this game has no world server (it keeps no fallen list)")
             + " | after the death: still in this player's faction=1 squad=" + squadText
             + " own-faction characters here alive/dead=" + N(alive) + "/" + N(dead));
#ifdef SW_DEV_BUILD
    if (old046)
    {
        std::string note = old046Note;   /* the note's tabs shown as \\t, its line end dropped */
        while (!note.empty() && (note[note.size() - 1] == '\n' || note[note.size() - 1] == '\r')) note.erase(note.size() - 1);
        for (std::string::size_type t = note.find('\t'); t != std::string::npos; t = note.find('\t', t + 2)) note.replace(t, 1, "\\t");
        DebugLog("[FALLEN] old046 (TEST) uid=" + N(uid) + " rowUid=" + N(s.uid) + (s.uid != uid ? " (id: names nobody)" : "")
                 + " form=4 row=" + swfallen::Hex(&bytes[0], bytes.size())
                 + " note='" + (note.empty() ? std::string("NONE - no died note written") : note) + "'"
                 + (added ? " -> ADD sent" : queued ? " -> ADD waits for the world-server link" : " -> NOT sent: no world server"));
    }
#endif
}

// The snapshot's reads (the character, its record, faction, appearance record, stats) under the fault guard. No C++ object
// lives in this frame (C2712); a fault is counted and the death is not kept.
int TakeSnapshotGuarded(unsigned int uid, int cause, int unique)
{
    __try { TakeSnapshot(uid, cause, unique); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

void FinishPending()
{
    for (size_t i = 0; i < g_pending.size(); )
    {
        Pending& p = g_pending[i];
        const int r = OwnLookResult(p.uid);   // appearance.cpp gives a final answer within 60 s
        if (r == 0) { ++i; continue; }
        ::Character* c = FindSpawned(p.uid);
        std::string raceAfter = "?", statsAfter = "unread", limbs = "unreadable", items = "unreadable";
        int statsMatch = -1;
        if (c != 0)
        {
            raceAfter = GroundRaceName(c);
            unsigned int now[swfallen::kStatsCount];
            if (StatsReadOwned(c, now))
            {
                statsAfter = StatsWords(1, now);
                statsMatch = (p.statsHave && std::memcmp(now, p.stats, sizeof(now)) == 0) ? 1 : 0;
            }
            int record = 0;
            const int whole = LimbsWholePod(c, &record);
            if (whole >= 0) limbs = N(whole) + " of 4 whole" + (record ? " (limb record present)" : " (no limb record)");
            ::Inventory* inv = InventoryPod(c);
            if (inv != 0) items = N(ItInvItemCount(inv));
        }
        if (r == 1 || r == 2) ++g_backLookApplied; else ++g_backLookFailed;
        const char* lookWords = r == 1 ? "applied, APPEARANCE + CLOTHING sent"
                              : r == 2 ? "applied, a send FAILED - own look and empty kit handed to the settle send"
                              : r == 3 ? "LATE: not applied in 60 s - own look and empty kit handed to the settle send; the saved look stays queued and is applied and sent when the body passes the gates"
                              : r == 4 ? "the apply FAILED - own look and empty kit handed to the settle send"
                              : "NOT applied (character gone)";
        DebugLog("[FALLEN] bring-back done uid=" + N(p.uid) + " (was uid " + N(p.deadUid) + ") name='" + p.name + "' template='"
                 + p.tmpl + "' " + p.made + " road=" + swfallen::RoadWord(p.road) + " look=" + lookWords
                 + " race before death='" + p.raceBefore + "' after='" + raceAfter + "' (" + (p.raceBefore == raceAfter ? "same" : "DIFFERENT") + ")"
                 + " stats before=" + StatsWords(p.statsHave, p.stats) + " after=" + statsAfter
                 + " all44Equal=" + N(statsMatch) + " limbs=" + limbs + " items=" + items);
        g_pending.erase(g_pending.begin() + (long)i);
    }
}

// The ADDs, TAKEs, ALIVEs and REMOVEs the world server has not acted on, and an owed SAVED: sent again when due (fallenwire.h
// RetryDue; a REMOVE at most kAddTries sends, RemoveRetry). A TAKE, ALIVE or REMOVE made in an earlier world waits for Reconcile to
// judge it against this one first (a REMOVE is always kept).
// A TABLE (or the last one again) onto this game's copy: the rows this game took, reported ALIVE or REMOVEd stay out until the
// table drops them (fallenwire.h TableApply); a REMOVE whose row it dropped is answered: removed (ResurrectRemoveAnswer).
void SayRemove(unsigned int uid, int removed, const std::string& name)
{
    if (name.empty() || g_removeSay.size() >= 16) return;
    RemoveSay s; s.uid = uid; s.removed = removed; s.name = name;
    g_removeSay.push_back(s);
}
// T-1492 fold 2: REMOVEs a torn-down world left unanswered that belong to another world are dropped (row back, no message line)
void DropOtherWorldRemoves()
{
    std::vector<unsigned int> gone;
    if (swfallen::DropRemovesOfOtherWorlds(&g_taken, g_worldEpoch, StoreWorldStamp(), townrefill::SameWorld, &gone) == 0) return;
    for (size_t i = 0; i < gone.size(); ++i)
    {
        ++g_removesOtherWorld;
        SW_RATELOG(s_rlRemoveLines, "[FALLEN] the unanswered REMOVE", 0, 0, "[FALLEN] the unanswered REMOVE of uid " + N(gone[i]) + " was asked in another world - dropped (not sent here; no message line)");
    }
}
void ApplyTable(const std::vector<swfallen::Fallen>& table)
{
    DropOtherWorldRemoves();   /* before this table answers anything: a REMOVE of another world is never answered by this one */
    std::vector<swfallen::Taken> removed;
    swfallen::TableApply(table, &g_taken, &g_list, &removed);
    for (size_t i = 0; i < removed.size(); ++i)
    {
        ++g_removesDone;
        g_removeAnswer[removed[i].uid] = 1;
        SayRemove(removed[i].uid, 1, removed[i].name);
        SW_RATELOG(s_rlRemoveLines, "[FALLEN] REMOVE of uid", 0, 0, "[FALLEN] REMOVE of uid " + N(removed[i].uid) + " answered: the world server's list no longer holds it - removed (removesDone=" + N(g_removesDone) + ")");
    }
    if (g_removeAnswer.size() > 64) g_removeAnswer.clear();   /* answers nobody read (the tab forgot them at a world teardown) */
}
// the held message lines, while gameplay runs (ResurrectTick): '#' doubled, as every caption - never a colour code
void FlushRemoveSay()
{
    const unsigned int now = ::GetTickCount();
    for (size_t i = 0; i < g_removeSay.size(); )
    {
        RemoveSay& s = g_removeSay[i];
        if (s.tries > 0 && (unsigned int)(now - s.lastMs) < kSayEveryMs) { ++i; continue; }
        ++s.tries; s.lastMs = now;
        const std::string line = s.removed ? swtab::RemovedLine(s.name) : swtab::RemoveFailedLine(s.name);
        const int shown = StoreShowPlayerLine(playerstab::EscapeHash(line));
        if (shown == 1)
        {
            ++g_removeSaid;
            SW_RATELOG(s_rlRemoveLines, "[FALLEN] REMOVE of uid", (unsigned long long)(s.uid), SW_UIDKEY, "[FALLEN] REMOVE of uid " + N(s.uid) + ": the message line (" + std::string(s.removed ? "removed" : "still on the list") + ") shown");
            g_removeSay.erase(g_removeSay.begin() + (long)i);
            continue;
        }
        if (s.tries >= kSayTries)
        {
            ++g_removeSayDropped;
            SW_RATELOG(s_rlRemoveLines, "[FALLEN] REMOVE of uid", (unsigned long long)(s.uid), SW_UIDKEY, "[FALLEN] REMOVE of uid " + N(s.uid) + ": the message line NOT shown (" + N(shown) + ") after " + N(s.tries) + " tries - dropped");
            g_removeSay.erase(g_removeSay.begin() + (long)i);
            continue;
        }
        ++i;
    }
}
void PumpWaiting(int gen)
{
    const unsigned int now = ::GetTickCount();
    for (size_t i = 0; i < g_addWait.size(); )
    {
        AddWait& w = g_addWait[i];
        if (!swfallen::RetryDue(w.gen, w.sentMs, gen, now)) { ++i; continue; }
        if (w.tries >= swfallen::kAddTries)
        {
            ++g_addsDropped;
            ErrorLog("[FALLEN] the ADD of uid " + N(w.f.uid) + " '" + w.f.name + "' was sent " + N(w.tries) + " times and the world server never listed it - dropped (addsDropped=" + N(g_addsDropped) + ")");
            g_addWait.erase(g_addWait.begin() + (long)i);
            continue;
        }
        std::vector<char> up; if (w.noSeq) swfallen::EncodeAddNoSeq(&up, w.f); else swfallen::EncodeAdd(&up, w.f);
        if (!StoreSendFallen(up)) return;
        ++w.tries; ++g_addsResent; w.gen = gen; w.sentMs = now;
        DebugLog("[FALLEN] ADD of uid " + N(w.f.uid) + " '" + w.f.name + "' sent again (send " + N(w.tries) + ") - the world server has not listed it");
        ++i;
    }
    /* REMOVEs (fallenwire.h RemovePass): due ones sent again, at most kAddTries sends; given up only against this link's own TABLE */
    std::vector<unsigned int> removeDue; std::vector<swfallen::Taken> removeGivenUp;
    swfallen::RemovePass(&g_taken, g_worldEpoch, gen, g_tableGen, now, &removeDue, &removeGivenUp);
    for (size_t i = 0; i < removeGivenUp.size(); ++i)
    {
        ++g_removesGivenUp;
        SW_RATELOG(s_rlRemoveLines, "[FALLEN] REMOVE of uid", 0, 0, "[FALLEN] REMOVE of uid " + N(removeGivenUp[i].uid) + " REFUSED or never handled: sent " + N(removeGivenUp[i].tries) + " times and the world server's list still holds it - given up, the row shows again (removesGivenUp=" + N(g_removesGivenUp) + ")");
        g_removeAnswer[removeGivenUp[i].uid] = 2;
        SayRemove(removeGivenUp[i].uid, 0, removeGivenUp[i].name);
    }
    if (!removeGivenUp.empty()) ApplyTable(g_table);   /* the given-up row back on this game's copy */
    for (size_t i = 0; i < removeDue.size(); ++i)
    {
        std::vector<char> rb; swfallen::EncodeRemove(&rb, removeDue[i]);
        if (!StoreSendFallen(rb)) break;
        swfallen::RemoveSent(&g_taken, removeDue[i], gen, now);
        ++g_removesResent;
        SW_RATELOG(s_rlRemoveLines, "[FALLEN] REMOVE of uid", 0, 0, "[FALLEN] REMOVE of uid " + N(removeDue[i]) + " sent again - the world server's list still holds it (removesResent=" + N(g_removesResent) + ")");
    }
    for (size_t i = 0; i < g_taken.size(); ++i)
    {
        swfallen::Taken& t = g_taken[i];
        if (t.kind == swfallen::kUpRemove) continue;   /* sent above */
        if (t.epoch != g_worldEpoch || !swfallen::RetryDue(t.gen, t.sentMs, gen, now)) continue;
        std::vector<char> b;
        if (t.kind == swfallen::kUpAlive) swfallen::EncodeAlive(&b, t.uid); else swfallen::EncodeTake(&b, t.uid, t.newSerial, t.takenUnix);
        if (!StoreSendFallen(b)) return;
        ++g_takesResent; t.gen = gen; t.sentMs = now;
        DebugLog("[FALLEN] " + std::string(t.kind == swfallen::kUpAlive ? "ALIVE" : "TAKE") + " of uid " + N(t.uid) + " sent again - the world server's list still holds it");
    }
    if (!g_savedOwed.empty() && swfallen::RetryDue(g_savedOwedGen, g_savedOwedMs, gen, now))
    {
        std::vector<char> b; swfallen::EncodeSaved(&b, g_savedOwed);
        if (StoreSendFallen(b))
        {
            const bool again = g_savedOwedGen == gen;
            g_savedOwedGen = gen; g_savedOwedMs = now; ++g_savedSent;
            DebugLog("[FALLEN] SAVED of " + N((long long)g_savedOwed.size()) + " bring-back(s) sent" + (again ? " again - the world server still holds them pending" : " on this link"));
        }
    }
}
// One living character of this player's faction: its handle serial and its record (0 / null otherwise or unreadable).
unsigned int LiveOwnPod(::Character* c, ::GameData** gd)
{
    *gd = 0;
    __try
    {
        if (c->hasDied() || !IsPlayerFaction(c->getOwnerFactionDirect())) return 0;
        *gd = c->getRecordDirect();
        return c->getHandle().serial;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *gd = 0; return 0; }
}
// Every living character of this player's faction in the loaded world, read for the list's checks (fallenwire.h LiveChar).
void ReadLive(std::vector<swfallen::LiveChar>* live)
{
    live->clear();
    if (coop::GameWorldPtr() == 0) return;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        if (*it == 0) continue;
        ::GameData* gd = 0;
        const unsigned int sr = LiveOwnPod(*it, &gd);
        if (sr == 0) continue;
        swfallen::LiveChar lc;
        lc.serial = sr;
        lc.templateName = gd != 0 ? gd->name : std::string();
        NameOf(*it, &lc.name);
        lc.race = GroundRaceName(*it);
        live->push_back(lc);
    }
}
// Every living character of this player's faction THIS GAME DRIVES (the mirror's own uids): the characters the price counts.
// A copy of another game's character is never one, whatever its handle serial reads here.
void ReadOwnLive(std::vector<swfallen::LiveChar>* live)
{
    live->clear();
    for (int i = 0; i < MirrorCapacity(); ++i)
    {
        unsigned int uid = 0; ::Character* c = 0;
        if (!MirrorSlot(i, &uid, &c) || c == 0 || !net::IsUidMine(uid)) continue;
        ::GameData* gd = 0;
        const unsigned int sr = LiveOwnPod(c, &gd);
        if (sr == 0) continue;
        swfallen::LiveChar lc;
        lc.serial = sr;
        lc.templateName = gd != 0 ? gd->name : std::string();
        NameOf(c, &lc.name);
        lc.race = GroundRaceName(c);
        live->push_back(lc);
    }
}
// A brought-back character's death this game knows of beyond the server's mark: a row the last TABLE lists, or this game's own
// ADD the server has not listed yet, with that handle serial.
bool DeathKnown(unsigned int serial)
{
    if (swfallen::SerialDied(serial, g_table)) return true;
    for (size_t i = 0; i < g_addWait.size(); ++i) if (serial != 0 && g_addWait[i].f.handSerial == serial) return true;
    return false;
}
// Every bring-back this game knows of (fallenwire.h BackKey): the last TABLE's back rows and pending rows (by name only while
// not known dead), and this game's own TAKEs the server has not answered (their serial is this session's, so by serial only).
void CollectKeys(std::vector<swfallen::BackKey>* keys)
{
    keys->clear();
    for (size_t i = 0; i < g_back.size(); ++i)
    {
        swfallen::BackKey k; k.newSerial = g_back[i].newSerial; k.origSerial = g_back[i].origSerial;
        k.byName = (g_back[i].diedUid == 0 && !DeathKnown(g_back[i].newSerial)) ? 1 : 0;
        k.name = g_back[i].name; k.templateName = g_back[i].templateName; k.race = g_back[i].race;
        keys->push_back(k);
    }
    for (size_t i = 0; i < g_pendWire.size(); ++i)
    {
        swfallen::BackKey k; k.newSerial = g_pendWire[i].newSerial; k.origSerial = g_pendWire[i].row.handSerial;
        k.byName = (g_pendWire[i].diedUid == 0 && !DeathKnown(g_pendWire[i].newSerial)) ? 1 : 0;
        k.name = g_pendWire[i].row.name; k.templateName = g_pendWire[i].row.templateName; k.race = g_pendWire[i].row.race;
        keys->push_back(k);
    }
    for (size_t i = 0; i < g_taken.size(); ++i)
    {
        if (g_taken[i].kind != swfallen::kUpTake) continue;
        swfallen::BackKey k; k.newSerial = g_taken[i].newSerial;
        keys->push_back(k);
    }
}
// A, read now: this player's brought-back characters alive at this moment (names: who was counted, in the order counted).
swfallen::BackCount AliveNow(std::vector<std::string>* names = 0)
{
    std::vector<swfallen::BackKey> keys; std::vector<swfallen::LiveChar> live; std::vector<size_t> counted;
    CollectKeys(&keys);
    ReadOwnLive(&live);
    const swfallen::BackCount c = swfallen::CountBackAlive(keys, live, &counted);
    if (names != 0)
    {
        names->clear();
        for (size_t i = 0; i < counted.size(); ++i) names->push_back(live[counted[i]].name);
    }
    return c;
}
// THE PURSE: the player faction's Ownerships (hire.cpp OwnershipsPod / MoneyPod / TakeMoneyPod) - read, taken from and (TEST) set
// through the one pointer. 0 = no purse. A pointer is used only when it is plausible (hire.cpp Plaus: above 64 KiB, below the top
// of user space).
bool PursePlaus(const void* p) { return p != 0 && (uintptr_t)p > 0x10000 && (uintptr_t)p < 0x00007FFFFFFFFFFFull; }
void* PursePod()
{
    ::Faction* f = LocalPlayerFaction();
    if (!PursePlaus(f)) return 0;
    __try { void* o = *(void**)((char*)f + kFacOwnershipsOff); return PursePlaus(o) ? o : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int PurseMoneyPod(void* own, int* out)   // 1 read, 0 no purse / a fault
{
    if (own == 0) return 0;
    __try { *out = *(const int*)((const char*)own + kOwnMoneyOff); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int PurseSetPod(void* own, int v)   // TEST: 1 written, 0 no purse / a fault
{
    if (own == 0) return 0;
    __try { *(int*)((char*)own + kOwnMoneyOff) = v; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
// Ownerships::takeMoney (vtable slot 0): 1 paid, 0 refused (short - nothing taken), -1 no purse or a fault.
typedef bool (*OwnTakeMoneyFn)(void* ownerships, int amount);
int PurseTakePod(void* own, int amount)
{
    if (!PursePlaus(own)) return -1;
    __try
    {
        void** vt = *(void***)own;
        if (!PursePlaus(vt) || !PursePlaus(vt[0])) return -1;
        const OwnTakeMoneyFn fn = (OwnTakeMoneyFn)vt[0];
        return fn(own, amount) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// bring-backs waiting for a save: the last TABLE's pending rows and this game's TAKEs the server has not listed as pending yet
int PendingNow()
{
    int n = (int)g_pendWire.size();
    for (size_t i = 0; i < g_taken.size(); ++i)
    {
        if (g_taken[i].kind != swfallen::kUpTake) continue;
        bool listed = false;
        for (size_t k = 0; k < g_pendWire.size(); ++k) if (g_pendWire[k].uid == g_taken[i].uid) { listed = true; break; }
        if (!listed) ++n;
    }
    return n;
}
std::string FeeWords(const swfee::Price& p, const swfallen::BackCount& c)
{
    return "A=" + N(c.alive) + " (by serial " + N(c.bySerial) + ", by name " + N(c.byName) + ") rule=" + swfee::GrowthName(p.growth)
         + " amount=" + N(p.amount) + " price=" + N(p.price) + " (" + swfee::RuleWords(p) + ")";
}
std::string RowName(unsigned int uid)
{
    for (size_t k = 0; k < g_table.size(); ++k) if (g_table[k].uid == uid) return g_table[k].name;
    for (size_t k = 0; k < g_pendWire.size(); ++k) if (g_pendWire[k].uid == uid) return g_pendWire[k].row.name;
    return std::string();
}
// T-1578 (owner 2078: the server always wins): the character a form-5 row's uid names, when it is this player's, living and of the row's
// hand serial: 1 and its hand id; 0 not that; -1 a fault. No C++ object lives in this frame (C2712).
int RowLivingPod(::Character* c, unsigned int serial, int* hs, int* ht, int* hi)
{
    __try
    {
        if (c->hasDied()) return 0;
        if (!IsPlayerFaction(c->getOwnerFactionDirect())) return 0;
        const hand& h = c->getHandle();
        if ((unsigned int)h.serial != serial) return 0;
        *hs = (int)h.serial; *ht = (int)h.type; *hi = (int)h.index;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// T-1578 review fold 6: the state a waiting row's answer can change with - the overlay settling, this load's records known, a take
// finishing, and each waiting row's uid taken up by a body. A change looks at the rows again (ResurrectTick); no timer, no try limit.
long long WaitSig()
{
    long long up = 0;
    for (std::set<unsigned int>::const_iterator it = g_waitUids.begin(); it != g_waitUids.end(); ++it) if (FindSpawned(*it) != 0) ++up;
    return OwnLoadRuleEvents() * 4096 + up;
}
// T-1578: THE LOAD RULE for a listed row alive in the loaded world (swfallen::LoadDeathVerdict). kLoadToday: the road before it (the left
// note, then ALIVE); kLoadKill: queued for the next tick's kill (KillDuePass) - no ALIVE, the row stays; kLoadWait: nothing sent, looked at
// again when an event can change the answer (WaitSig) - a row that never resolves waits for the whole world, never ALIVE, never killed.
/* T-1578 (owner 2078 / 2091: the server always wins), THE ROW WITH NO WRITE NUMBER (recSeq 0 - every row of a 0.4.6 world): the death
   stands unless a copy the world server holds, saved after the death, lists him (swfallen::LoadDeathVerdict's recSeq-0 road). The times
   compared: the row's diedUnix (swfallen::Fallen::diedUnix - the wall clock of the dying player's game at the snapshot, below) and each
   laid squad copy's world-server write time (ownrecw::Held::at of the clean take's index row - the record's own write time, the own.index
   writtenAt of the game that wrote it), the copy counted only when it IS the world server's copy (its write number that index row's):
   store.cpp OwnLaidServerAfterWith. Both are player-side clocks and may be two PCs' clocks: a copy within coopown::kDeathClockMargin
   (120 s) of the death either side waits. This game's left note saying he died after the loaded save keeps the road before (kLoadToday, which
   then withholds the ALIVE). Kill and wait as LoadDeathRoad's. */
int LoadDeathRoadNoSeq(unsigned int uid, unsigned int rowSerial)
{
    unsigned long long died = 0;
    for (size_t k = 0; k < g_list.size(); ++k) if (g_list[k].uid == uid) { died = g_list[k].diedUnix; break; }
    const int noteHolds = OwnLeftNoteHoldsDeath(rowSerial, uid) != 0 ? 1 : 0;
    int uidState = 0, hs = 0, ht = 0, hi = 0;
    bool checkFaulted = false;
    ::Character* c = noteHolds != 0 ? 0 : FindSpawned(uid);
    if (c != 0) { const int r = RowLivingPod(c, rowSerial, &hs, &ht, &hi); uidState = r == 1 ? 1 : r == 0 ? -1 : 0; checkFaulted = r < 0; }
    unsigned long long at = 0;
    const int laid = noteHolds == 0 && uidState == 1 ? (died != 0 ? OwnLaidServerAfterWith(hs, ht, hi, died, &at) : (int)swfallen::kLaidWaitTime) : -1;
    const int v = swfallen::LoadDeathVerdict(0, uidState, laid, at, 0, noteHolds);
    if (v == swfallen::kLoadWait)
    {
        g_waitUids.insert(uid);
        const std::string why = uidState == 0 ? std::string(checkFaulted ? "his body is here but the check that it is him faulted" : "his uid names no living character here yet")
            : laid == -1 ? std::string("this load's own records are not known (no clean take of its store on this link before the load, or the overlay still open)")
            : laid == swfallen::kLaidWaitNotLaid ? std::string("a world server copy saved after the death that could list him was not laid at this load (refused or not loaded)")
            : laid == swfallen::kLaidWaitRebuilt ? std::string("a squad rebuilt at this load could hold him")
            : laid == swfallen::kLaidWaitNoHand ? std::string("a laid world server copy saved after the death has a person whose hand did not read")
            : laid == swfallen::kLaidWaitUnread ? std::string("a record of yours could not be read at this load (its check value or decode failed) and could list him")
            : died == 0 ? std::string("the row holds no death time")
            : std::string("a copy that could list him cannot be timed against the death (not known to be the world server's, no stored time, or saved within two minutes of the death)");
        const bool firstWait = g_waitSaid.find(uid) == g_waitSaid.end();
        if (g_waitSaid[uid].insert(why).second)
        {
            if (firstWait) ++g_fallenWaitUnknown;
            DebugLog("[FALLEN] uid " + N(uid) + " '" + RowName(uid) + "' is alive in this game's loaded world and the world server holds his death (a row with no write number, died at "
                     + N((long long)died) + "), but " + why + " - no ALIVE, no kill; looked at again when that can change (fallenWaitUnknown=" + N(g_fallenWaitUnknown) + ")");
        }
        return v;
    }
    if (v == swfallen::kLoadKill)
    {
        for (size_t k = 0; k < g_killDue.size(); ++k) if (g_killDue[k].uid == uid) return v;
        KillDue d; d.uid = uid; d.serial = rowSerial; d.recSeq = 0; d.newest = at; d.died = died; d.found = laid; d.name = RowName(uid);
        g_killDue.push_back(d);
    }
    return v;
}
int LoadDeathRoad(unsigned int uid, unsigned int rowSerial, unsigned long long rowSeq)
{
    if (rowSeq == 0) return LoadDeathRoadNoSeq(uid, rowSerial);   /* T-1578: a row with no write number - the world server's copies, by time */
    int uidState = 0, hs = 0, ht = 0, hi = 0;
    bool checkFaulted = false;   /* his body is here, but the check that it is him faulted */
    ::Character* c = FindSpawned(uid);
    if (c != 0) { const int r = RowLivingPod(c, rowSerial, &hs, &ht, &hi); uidState = r == 1 ? 1 : r == 0 ? -1 : 0; checkFaulted = r < 0; }
    unsigned long long newest = 0, markSeq = 0;
    const int laid = uidState == 1 ? OwnLaidNewestWith(hs, ht, hi, rowSeq, &newest, &markSeq) : -1;
    const int v = swfallen::LoadDeathVerdict(rowSeq, uidState, laid, newest, markSeq);
    if (v == swfallen::kLoadWait)
    {
        g_waitUids.insert(uid);
        const std::string why = uidState == 0 ? std::string(checkFaulted ? "his body is here but the check that it is him faulted" : "his uid names no living character here yet")
            : laid == -1 ? std::string("this load's own records are not known (no clean take of its store on this link before the load, or the overlay still open)")
            : laid == swfallen::kLaidWaitNotLaid ? std::string("a record numbered after the death that could list him was not laid at this load (refused or not loaded)")
            : laid == swfallen::kLaidWaitRebuilt ? std::string("a squad rebuilt at this load from a record numbered after the death could hold him")
            : laid == swfallen::kLaidWaitNoHand ? std::string("a laid record numbered after the death has a person whose hand did not read")
            : laid == swfallen::kLaidWaitUnread ? std::string("a record of yours could not be read at this load (its check value or decode failed) and could list him")
            : markSeq == rowSeq ? "the loaded save's mark has the death's own write number (" + N((long long)markSeq) + ") - which came first is unknown"
            : "the loaded save's mark (write " + N((long long)markSeq) + ") was requested after the death";
        /* each row says each of its waiting reasons once in this world; fallenWaitUnknown counts rows */
        const bool firstWait = g_waitSaid.find(uid) == g_waitSaid.end();
        if (g_waitSaid[uid].insert(why).second)
        {
            if (firstWait) ++g_fallenWaitUnknown;
            DebugLog("[FALLEN] uid " + N(uid) + " '" + RowName(uid) + "' is alive in this game's loaded world and the world server holds his death at write "
                     + N((long long)rowSeq) + ", but " + why + " - no ALIVE, no kill; looked at again when that can change (fallenWaitUnknown=" + N(g_fallenWaitUnknown) + ")");
        }
        return v;
    }
    if (v == swfallen::kLoadKill)
    {
        for (size_t k = 0; k < g_killDue.size(); ++k) if (g_killDue[k].uid == uid) return v;
        KillDue d; d.uid = uid; d.serial = rowSerial; d.recSeq = rowSeq; d.newest = newest; d.found = laid; d.name = RowName(uid);
        g_killDue.push_back(d);
    }
    return v;
}
// T-1578, MAIN THREAD, ResurrectTick at its safe point (no world loading or closing, gameplay running): each queued row's character is
// looked at again (the row's uid, living, this player's, the row's hand serial) and killed through the engine's own death call,
// Character::declareDead under SEH (StoreDeclareDeadPod) - the road worldstate.cpp takes for a loaded named character the world server
// holds dead. The uid is marked snapshotted first (g_seen): the kill's own death call takes no new snapshot, so the world server's row
// stays as it is.
void KillDuePass()
{
    if (g_killDue.empty()) return;
    std::vector<KillDue> due; due.swap(g_killDue);
    for (size_t i = 0; i < due.size(); ++i)
    {
        const KillDue& d = due[i];
        ::Character* c = FindSpawned(d.uid);
        int hs = 0, ht = 0, hi = 0;
        if (c == 0 || RowLivingPod(c, d.serial, &hs, &ht, &hi) != 1)
        {
            DebugLog("[FALLEN] uid " + N(d.uid) + " '" + d.name + "' is no longer a living character of this player here - not killed (the row stays)");
            continue;
        }
        g_seen.insert(d.uid);
        const int called = StoreDeclareDeadPod(c);
        const int dead = called == 1 ? StoreIsDeadPod(c) : -1;
        if (dead == 1 && d.recSeq == 0)
        {   /* T-1578: a row with no write number */
            ++g_fallenKilled;
            DebugLog("[FALLEN] uid " + N(d.uid) + " '" + d.name + "' died at " + N((long long)d.died) + " (a row with no write number) and no copy the world server holds saved after that lists"
                     " him - the death stands: killed through the engine's death routine (fallenKilled=" + N(g_fallenKilled) + ")");
        }
        else if (dead == 1)
        {
            ++g_fallenKilled;
            DebugLog("[FALLEN] uid " + N(d.uid) + " '" + d.name + "' died at write " + N((long long)d.recSeq) + ", after the loaded copy (newest record listing him: "
                     + (d.found == 1 ? N((long long)d.newest) : std::string("none")) + ") - killed through the engine's death routine (fallenKilled=" + N(g_fallenKilled) + ")");
        }
        else
        {   /* review fold 4: the uid stays marked snapshotted - a half-made death call takes no snapshot, so no died note and no ADD is
               written for a living person (his row is already listed) */
            ++g_fallenKillFault;
            ErrorLog("[FALLEN] uid " + N(d.uid) + " '" + d.name + "' died " + (d.recSeq != 0 ? "at write " + N((long long)d.recSeq) + ", after the loaded copy" : "at " + N((long long)d.died) + " (a row with no write number)") + ", but the engine's death routine "
                     + (called != 1 ? std::string("faulted") : std::string("did not leave him dead")) + " - not killed, no ALIVE, no new snapshot, the row stays (fallenKillFault="
                     + N(g_fallenKillFault) + ")");
        }
    }
}
// The list follows the save (fallenwire.h Reconcile). Runs when a TABLE arrives and once after each world load (g_reconWanted),
// with this link's TABLE and a running world that has at least one living character of this player's faction: only a living
// character can take a listed row off (an empty walk is looked at again next tick, the request kept). The pending bring-backs do
// not wait for that: SettlePending.
void Reconcile(int gen)
{
    if (!g_reconWanted || g_tableGen != gen || !GameplayRunning()) return;
    std::vector<swfallen::LiveChar> live;
    ReadLive(&live);
    if (live.empty()) return;
    g_reconWanted = false;
    const unsigned int now = ::GetTickCount();
    // the TAKEs and ALIVEs an earlier world left unanswered, judged against this one (fallenwire.h TakenStillTrue); a REMOVE of
    // another world is dropped first (T-1492 fold 2)
    const size_t takenBefore = g_taken.size();
    DropOtherWorldRemoves();
    bool dropped = g_taken.size() != takenBefore;
    for (size_t i = 0; i < g_taken.size(); )
    {
        swfallen::Taken& t = g_taken[i];
        if (t.epoch == g_worldEpoch) { ++i; continue; }
        if (swfallen::TakenStillTrue(t, live)) { t.epoch = g_worldEpoch; ++i; continue; }
        DebugLog("[FALLEN] the unanswered " + std::string(t.kind == swfallen::kUpAlive ? "ALIVE" : t.kind == swfallen::kUpRemove ? "REMOVE" : "TAKE") + " of uid " + N(t.uid) + " '" + RowName(t.uid)
                 + "' is not true in this loaded world - dropped (" + (t.kind == swfallen::kUpAlive ? "the character is not alive here" : "the brought-back character is not here; the row stays the world server's") + ")");
        g_taken.erase(g_taken.begin() + (long)i);
        dropped = true;
    }
    if (dropped) ApplyTable(g_table);
    std::vector<unsigned int> alive;
    swfallen::Reconcile(g_list, live, &alive);
    g_waitUids.clear();   /* T-1578 review fold 6: the rows that wait at this look */
    for (size_t i = 0; i < alive.size(); ++i)
    {
        bool held = false;
        for (size_t t = 0; t < g_taken.size(); ++t) if (g_taken[t].uid == alive[i]) { held = true; break; }
        if (held) continue;
        unsigned int rowSerial = 0; unsigned long long rowSeq = 0;
        for (size_t k = 0; k < g_list.size(); ++k) if (g_list[k].uid == alive[i]) { rowSerial = g_list[k].handSerial; rowSeq = g_list[k].recSeq; break; }
        if (LoadDeathRoad(alive[i], rowSerial, rowSeq) != swfallen::kLoadToday) continue;   // T-1578 (owner 2078): a death numbered after the loaded copy kills (the left note's case too); unknown waits
        if (OwnLeftNoteHoldsDeath(rowSerial, alive[i]) != 0)   // T-1062: the death came after the loaded save (coopown::LeftNoteHoldsDeath)
        {
            ++g_aliveHeldByNote;
            DebugLog("[FALLEN] uid " + N(alive[i]) + " '" + RowName(alive[i]) + "' is alive in this game's loaded world, but this game's left note"
                     " says he died AFTER the loaded save (his squad's newer record was not laid at this load - see the [OWNSAVE] MISMATCH line)"
                     " - no ALIVE sent, the row stays on the list aliveHeldByNote=" + N(g_aliveHeldByNote));
            continue;
        }
        std::vector<char> b; swfallen::EncodeAlive(&b, alive[i]);
        swfallen::Taken tk; tk.uid = alive[i]; tk.kind = swfallen::kUpAlive; tk.epoch = g_worldEpoch;
        for (size_t k = 0; k < g_list.size(); ++k) if (g_list[k].uid == alive[i]) { tk.rowSerial = g_list[k].handSerial; g_list.erase(g_list.begin() + (long)k); break; }
        if (StoreSendFallen(b)) { tk.gen = gen; tk.sentMs = now; ++g_aliveSent; }
        g_taken.push_back(tk);
        DebugLog("[FALLEN] uid " + N(alive[i]) + " '" + RowName(alive[i]) + "' is ALIVE in this game's loaded world (its save predates the death) - ALIVE sent, the row leaves the list");
    }
    g_waitSigLast = g_waitUids.empty() ? -1 : WaitSig();   /* T-1578 review fold 6: the events' state the waiting rows are looked at again against */
    if (g_reconEpoch == g_worldEpoch) return;
    ++g_reconRuns;
    g_reconEpoch = g_worldEpoch;
    DebugLog("[FALLEN] after the world load: " + N((long long)live.size()) + " living character(s) of this player's faction read; "
             + N((long long)alive.size()) + " listed row(s) alive in the save");
}
// A row answered a while ago and still pending in the last TABLE (the world server refused, or could not tell) is judged and answered again.
void PendAskAgain(int gen, unsigned int now)
{
    for (size_t i = 0; i < g_pendWire.size() && !g_pendSent.empty(); ++i)
    {
        const std::map<unsigned int, std::pair<int, unsigned int> >::iterator s = g_pendSent.find(g_pendWire[i].uid);
        if (s == g_pendSent.end() || !swfallen::PendAskDue(s->second.first, s->second.second, gen, now)) continue;
        g_pendSent.erase(s);
        g_pendWanted = true;
    }
}
// What can change a waiting bring-back's answer: this load's records (store.cpp OwnBackEvents) and a character of this player's appearing.
long long PendSig() { return OwnBackEvents() * 4096 + OwnBodiesTaken() % 4096; }
// The pending bring-backs of an earlier world, judged by this load's records, its save and who is alive (fallenwire.h PendRecJudge,
// PendJudge). Runs when a TABLE arrives, after a world load, and when an event comes while a row waits (g_pendWanted), with this
// link's TABLE and a running world - also with nobody of this player's alive. An undone row whose only record could be laid by a later
// load is sent only after that record is closed on disk, so he can never be both alive and on the list.
void SettlePending(int gen)
{
    if (!g_pendWanted || g_tableGen != gen || !GameplayRunning()) return;
    g_pendWanted = false;
    g_pendWaiting = 0;
    if (g_pendWire.empty()) return;
    g_pendSig = PendSig();   /* taken before the answers: an event after this looks again */
    std::vector<swfallen::LiveChar> live;
    ReadLive(&live);
    for (size_t i = 0; i < live.size(); ++i) live[i].inSave = OwnBackSaveLists(live[i].serial);
    std::vector<int> facts(g_pendWire.size(), (int)swfallen::kPendRecOther);
    std::vector<std::string> keys(g_pendWire.size());
    std::vector<std::vector<std::string> > close(g_pendWire.size());
    swfallen::PendClaimsSeed(g_pendWire, g_back, &g_pendClaims);   /* kept after a row is final */
    bool any = false;
    for (size_t i = 0; i < g_pendWire.size(); ++i)
    {
        const unsigned int uid = g_pendWire[i].uid;
        /* brought back in this world, or in a save already (its SAVED is owed): not this load's question; answered on this link: the server's turn */
        if (std::find(g_unsaved.begin(), g_unsaved.end(), uid) != g_unsaved.end() || std::find(g_savedOwed.begin(), g_savedOwed.end(), uid) != g_savedOwed.end()) continue;
        const std::map<unsigned int, std::pair<int, unsigned int> >::const_iterator s = g_pendSent.find(uid);
        if (s != g_pendSent.end() && s->second.first == gen) continue;
        facts[i] = OwnBackRecordOf(g_pendWire[i], swfallen::PendEarlierDead(g_pendWire[i], g_pendWire, g_back), live, &keys[i], &close[i]);
        any = true;
    }
    if (!any) return;
    ++g_pendLooks;
    std::vector<swfallen::Fallen> deaths = g_table;   /* the listed deaths, and this game's own not listed yet */
    for (size_t i = 0; i < g_addWait.size(); ++i) deaths.push_back(g_addWait[i].f);
    std::vector<swfallen::PendVerdict> out;
    std::map<unsigned int, unsigned int> claims;
    for (bool again = true; again; )
    {
        again = false;
        claims = g_pendClaims;
        swfallen::PendJudge(g_pendWire, facts, deaths, live, &out, &claims);
        for (size_t i = 0; i < out.size() && !again; ++i)
        {
            if (out[i].verdict != swfallen::kPendUndo || facts[out[i].at] != swfallen::kPendRecClose) continue;
            for (size_t k = 0; k < close[out[i].at].size(); ++k)
                if (OwnBackClose(close[out[i].at][k]) != 1) again = true;
            if (again) facts[out[i].at] = swfallen::kPendRecClosing;   /* he and the older rows of his chain wait for the closed record */
        }
    }
    g_pendClaims.swap(claims);
    std::vector<unsigned int> saved;
    for (size_t i = 0; i < out.size(); ++i) if (out[i].verdict == swfallen::kPendSaved) saved.push_back(g_pendWire[out[i].at].uid);
    if (!saved.empty())
    {
        std::vector<char> b; swfallen::EncodeSaved(&b, saved);
        if (!StoreSendFallen(b)) { ++g_pendNotSent; g_pendWanted = true; return; }
        ++g_savedSent;
        for (size_t i = 0; i < saved.size(); ++i)
        {
            g_pendSent[saved[i]] = std::make_pair(gen, (unsigned int)::GetTickCount());
            DebugLog("[FALLEN] the bring-back of uid " + N(saved[i]) + " '" + RowName(saved[i]) + "' is in this game's loaded world - SAVED sent (final): " + swfallen::PendWhyWords(swfallen::kPendWhyAlive));
        }
    }
    for (size_t i = 0; i < out.size(); ++i)
    {
        const swfallen::PendWire& p = g_pendWire[out[i].at];
        const int why = out[i].why;
        if (out[i].verdict == swfallen::kPendUndo)
        {
            std::vector<char> b; swfallen::EncodeUndo(&b, p.uid);
            if (!StoreSendFallen(b)) { ++g_pendNotSent; g_pendWanted = true; return; }
            ++g_undoSent;
            if (why == swfallen::kPendRecClose) ++g_pendClosed;
            g_pendSent[p.uid] = std::make_pair(gen, (unsigned int)::GetTickCount());
            DebugLog("[FALLEN] the bring-back of uid " + N(p.uid) + " '" + RowName(p.uid) + "' is NOT in this game's loaded world - UNDO sent, the row goes back on the list: "
                     + swfallen::PendWhyWords(why) + " (serial " + N(p.newSerial) + ", " + N((long long)live.size()) + " alive here)");
        }
        else if (out[i].verdict == swfallen::kPendWait && why != swfallen::kPendRecOther)
        {
            if (why != swfallen::kPendWhyDied && why != swfallen::kPendWhyLaterSaved) ++g_pendWaiting;
            if (!g_pendSaid.insert(std::make_pair(p.uid, why)).second) continue;
            ++g_pendWaits;
            DebugLog("[FALLEN] the bring-back of uid " + N(p.uid) + " '" + RowName(p.uid) + "' stays pending: " + swfallen::PendWhyWords(why)
                     + (keys[out[i].at].empty() ? std::string() : " (" + keys[out[i].at] + ")") + " (serial " + N(p.newSerial) + ", " + N((long long)live.size()) + " alive here)");
        }
    }
}

} // namespace

void ResurrectSaveFinished(const std::string& saveName)
{
    if (g_unsaved.empty()) return;
    for (size_t i = 0; i < g_unsaved.size(); ++i)
        if (std::find(g_savedOwed.begin(), g_savedOwed.end(), g_unsaved[i]) == g_savedOwed.end()) g_savedOwed.push_back(g_unsaved[i]);
    const size_t n = g_unsaved.size();
    g_unsaved.clear();
    g_savedOwedGen = -1;   /* owed again on this link: PumpWaiting sends it */
    const bool linked = StoreWelcomedThisLink() != 0;
    if (linked) PumpWaiting(StoreLinkGen());
    DebugLog("[FALLEN] this game's save '" + saveName + "' finished with " + N((long long)n) + " bring-back(s) in it - SAVED "
             + (linked && g_savedOwedGen >= 0 ? "sent" : "owed (sent when the link is up)"));
}

void ResurrectLeftForGood(unsigned int uid, const char* how)
{
    const std::map<unsigned int, unsigned int>::iterator it = g_backRowOf.find(uid);
    if (it == g_backRowOf.end()) return;
    const unsigned int row = it->second;
    g_backRowOf.erase(it);
    const std::vector<unsigned int>::iterator un = std::find(g_unsaved.begin(), g_unsaved.end(), row);
    if (un == g_unsaved.end()) return;   /* a finished save has him already */
    g_unsaved.erase(un);
    if (std::find(g_savedOwed.begin(), g_savedOwed.end(), row) == g_savedOwed.end()) g_savedOwed.push_back(row);
    g_savedOwedGen = -1;   /* owed again on this link: PumpWaiting sends it */
    const bool linked = StoreWelcomedThisLink() != 0;
    if (linked) PumpWaiting(StoreLinkGen());
    DebugLog("[FALLEN] the bring-back of uid " + N(row) + " (now uid " + N(uid) + ") left this player (" + how + ") before a save had him - he lives on elsewhere, so it is final: SAVED "
             + (linked && g_savedOwedGen >= 0 ? "sent" : "owed (sent when the link is up)"));
}

void ResurrectNoteDeath(void* character, unsigned long long callerRet, int unique)
{
    const unsigned int uid = FindSpawnedUid(character);
    if (uid == 0 || !net::IsUidMineAnyThread(uid)) { if (uid != 0) ::InterlockedIncrement64(&g_notMine); return; }
    // The detour calls this for every let-through death call. The engine sets the death flag before it calls (medicalUpdate,
    // and the kill lever), so "was it alive before the call" cannot be read here; one snapshot per uid is kept on the main
    // thread instead (FallenNoteOnce).
    const LONG64 v = (LONG64)uid | ((LONG64)(DeathCallerCause(callerRet) & 0xFF) << 32) | ((LONG64)(unique ? 1 : 0) << 40);
    for (int i = 0; i < kRing; ++i)
        if (::InterlockedCompareExchange64(&g_ring[i], v, 0) == 0) { ::InterlockedIncrement64(&g_noted); return; }
    ::InterlockedIncrement64(&g_ringFull);
}

int ResurrectDeathsWaiting()
{
    for (int i = 0; i < kRing; ++i)
        if (::InterlockedCompareExchange64(&g_ring[i], 0, 0) != 0) return 1;
    return 0;
}

std::string ResurrectLeftMissWords()
{
    return ",leftMissed[queueFull=" + N((long long)::InterlockedCompareExchange64(&g_ringFull, 0, 0)) + ",blocked=" + N(g_snapBlocked)
           + ",gone=" + N(g_snapGoneEarly) + ",fault=" + N(g_snapFault) + "],leftRepeat=" + N(g_snapRepeat);
}

void ResurrectTick()
{
    const bool blocked = EngineWritesBlocked();   // a world loading or closing: its characters are not read
    for (int i = 0; i < kRing; ++i)
    {
        const LONG64 v = ::InterlockedExchange64(&g_ring[i], 0);
        if (v == 0) continue;
        if (blocked) { ++g_snapBlocked; continue; }
        if (!TakeSnapshotGuarded((unsigned int)(v & 0xFFFFFFFF), (int)((v >> 32) & 0xFF), (int)((v >> 40) & 1)))
        {
            ++g_snapFault;
            ErrorLog("[FALLEN] uid=" + N((long long)(v & 0xFFFFFFFF)) + " died - reading it for the snapshot FAULTED, not kept (snapFault=" + N(g_snapFault) + ")");
        }
    }
    if (!g_pending.empty()) FinishPending();
    if (!g_removeSay.empty() && !blocked && GameplayRunning()) FlushRemoveSay();   /* T-1492 fold 1: the REMOVE's message line */
    if (!blocked && GameplayRunning()) KillDuePass();   /* T-1578: the fallen list's load rule kills here, at this safe point */
    if (!g_waitUids.empty() && !blocked)
    {   /* T-1578 review fold 6: rows that waited are looked at again (Reconcile) when an event can change their answer - the overlay settled,
           this load's records known, a take finished, a waiting row's uid taken up; the fallen TABLE's arrival looks again by itself */
        const long long sig = WaitSig();
        if (sig != g_waitSigLast) { g_waitSigLast = sig; g_reconWanted = true; }
    }
    if (g_pendWaiting != 0 && !blocked && PendSig() != g_pendSig) g_pendWanted = true;   /* a waiting bring-back's answer can have changed */
    // The list is asked for once per link and per clearing when no TABLE has come from this link (a world was torn down while
    // the link stayed); a new link's WELCOME brings it anyway.
    if (blocked || StoreWelcomedThisLink() == 0) return;
    if (WentBackHeld()) return;   /* the world went back and its people are not checked: nothing about them is sent; the first tick after the check goes on here */
    const int gen = StoreLinkGen();
    PumpWaiting(gen);
    Reconcile(gen);
    PendAskAgain(gen, ::GetTickCount());
    SettlePending(gen);
    if (g_tableGen == gen || g_askedGen == gen) return;
    g_askedGen = gen;
    std::vector<char> b; swfallen::EncodeAsk(&b);
    ++g_asks;
    DebugLog(std::string("[FALLEN] no list from this link since this game's copy was cleared - ") + (StoreSendFallen(b) ? "asked the world server for it" : "the ASK was NOT sent (no link)"));
}

void ResurrectArrive(const std::vector<char>& payload)
{
    std::vector<swfallen::Fallen> table;
    std::vector<swfallen::PendWire> pend;
    std::vector<swfallen::BackRow> back;
    if (!swfallen::DecodeTable(payload.empty() ? 0 : &payload[0], payload.size(), &table, &pend, &back))
    {
        ++g_tableMalformed;
        if (const int sw_qd = QuietLogDecide(&s_rlTableMalformed, "[FALLEN] a FALLEN message", 0, 0)) RateLogErr(sw_qd, "[FALLEN] a FALLEN message of " + N((long long)payload.size()) + " bytes did not decode - ignored (malformed " + N(g_tableMalformed) + ")");
        return;
    }
    ++g_tables;
    const int gen = StoreLinkGen();
    ApplyTable(table);
    g_table = table;
    g_reconWanted = true;
    g_pendWire = pend;
    g_pendWanted = true;
    g_back.swap(back);
    g_tableGen = gen;
    g_seqUids.clear(); g_seqSeqs.clear();   /* T-1578: the rows' write numbers for the next load's overlay (ResurrectFallenRecSeqs) */
    for (size_t i = 0; i < table.size(); ++i) { g_seqUids.push_back(table[i].uid); g_seqSeqs.push_back(table[i].recSeq); }
    g_seqGen = gen;
    /* an ADD is done once the server lists it (or holds it as pending: it was listed, then taken) */
    for (size_t i = 0; i < g_addWait.size(); )
    {
        bool known = false;
        for (size_t k = 0; k < table.size() && !known; ++k) if (table[k].uid == g_addWait[i].f.uid) known = true;
        for (size_t k = 0; k < pend.size() && !known; ++k) if (pend[k].uid == g_addWait[i].f.uid) known = true;
        if (known) g_addWait.erase(g_addWait.begin() + (long)i); else ++i;
    }
    /* an owed SAVED is done once the server no longer holds those bring-backs as pending */
    for (size_t i = 0; i < g_savedOwed.size(); )
    {
        bool still = false;
        for (size_t k = 0; k < pend.size(); ++k) if (pend[k].uid == g_savedOwed[i]) { still = true; break; }
        if (still) ++i; else g_savedOwed.erase(g_savedOwed.begin() + (long)i);
    }
    std::string t = N((long long)table.size()) + " row(s)";
    for (size_t i = 0; i < table.size(); ++i) t += std::string(i ? ", " : " [") + N((long long)i) + " '" + table[i].name + "'" + (table[i].unique ? " named" : "") + (i + 1 == table.size() ? "]" : "");
    long long backDied = 0;
    for (size_t i = 0; i < g_back.size(); ++i) if (g_back[i].diedUid != 0) ++backDied;
    t += "; " + N((long long)pend.size()) + " pending (brought back, not yet saved); " + N((long long)g_back.size()) + " back (brought back, in a save; "
         + N(backDied) + " known dead); this game's copy " + N((long long)g_list.size()) + " row(s), "
         + N((long long)g_taken.size()) + " taken here and not yet dropped, " + N((long long)g_addWait.size()) + " ADD(s) not yet listed";
    if (t != g_tableSaid) { g_tableSaid = t; DebugLog("[FALLEN] list from the world server: " + t); }
    if (!EngineWritesBlocked() && StoreWelcomedThisLink() != 0 && !WentBackHeld()) { Reconcile(gen); SettlePending(gen); }
}

void ResurrectLinkLost()
{
    if (!g_list.empty() || g_tableGen >= 0) DebugLog("[FALLEN] the world-server link went down - this game's copy of the list (" + N((long long)g_list.size()) + " row(s)) cleared");
    g_list.clear(); g_table.clear(); g_pendWire.clear(); g_back.clear(); g_tableGen = -1; g_askedGen = -1; g_tableSaid.clear();
    g_seqUids.clear(); g_seqSeqs.clear(); g_seqGen = -1;   /* T-1578: the rows' write numbers were this link's */
}

int ResurrectFallenRecSeqs(std::vector<unsigned int>* uids, std::vector<unsigned long long>* seqs)
{
    uids->clear(); seqs->clear();
    if (g_seqGen < 0 || g_seqGen != StoreLinkGen()) return 0;
    *uids = g_seqUids; *seqs = g_seqSeqs;
    return 1;
}

void ResurrectOptionsMapBegin() { g_optSeen = 0; }
bool ResurrectOption(const std::string& key, const std::string& value)
{
    if (!swfee::IsOptionKey(key)) return false;
    if (key == swfee::kKeyOn)
    {
        g_optSeen |= 1;
        const int c = swfee::OnCode(value);
        if (c < 0) { ErrorLog("[FALLEN] OPTIONS: the world server sent resurrect='" + value + "', which this build cannot read - IGNORED, this game keeps '" + (g_optOn ? "on" : "off") + "'"); return true; }
        if (c != g_optOn) DebugLog(std::string("[FALLEN] OPTIONS: resurrection is now ") + (c ? "ON" : "OFF") + " (the host's option)");
        g_optOn = c;
    }
    else if (key == swfee::kKeyAmount)
    {
        g_optSeen |= 2;
        const long long a = swfee::AmountCode(value);
        if (a < 0) { ErrorLog("[FALLEN] OPTIONS: the world server sent resurrectfee='" + value + "', which this build cannot read - IGNORED, this game keeps " + N(g_optAmount)); return true; }
        if (a != g_optAmount) DebugLog("[FALLEN] OPTIONS: the resurrection fee amount is now " + N(a) + " (was " + N(g_optAmount) + ")");
        g_optAmount = a;
    }
    else
    {
        g_optSeen |= 4;
        const int g = swfee::GrowthCode(value);
        if (g < 0) { ErrorLog("[FALLEN] OPTIONS: the world server sent resurrectgrowth='" + value + "', which this build cannot read - IGNORED, this game keeps '" + swfee::GrowthName(g_optGrowth) + "'"); return true; }
        if (g != g_optGrowth) DebugLog(std::string("[FALLEN] OPTIONS: the resurrection fee grows ") + swfee::GrowthName(g) + " (was " + swfee::GrowthName(g_optGrowth) + ")");
        g_optGrowth = g;
    }
    return true;
}
void ResurrectOptionsMapEnd(bool complete)
{
    if (!complete) return;
    if (!(g_optSeen & 1) && g_optOn != 0) { g_optOn = 0; DebugLog("[FALLEN] OPTIONS: the world's map names no resurrect - resurrection is OFF (the default)"); }
    if (!(g_optSeen & 2) && g_optAmount != swfee::kDefaultAmount) { g_optAmount = swfee::kDefaultAmount; DebugLog("[FALLEN] OPTIONS: the world's map names no resurrectfee - the amount is " + N(swfee::kDefaultAmount) + " (the default)"); }
    if (!(g_optSeen & 4) && g_optGrowth != swfee::kDefaultGrowth) { g_optGrowth = swfee::kDefaultGrowth; DebugLog(std::string("[FALLEN] OPTIONS: the world's map names no resurrectgrowth - the fee grows ") + swfee::GrowthName(swfee::kDefaultGrowth) + " (the default)"); }
}

// THE BRING-BACK ROAD (the TEST lever's `resurrect <n> ...` and the FALLEN tab): row n of this game's copy comes back beside the
// character besideUid, or else the first living member of this player's squad `want`. src names the caller in the log lines
// ("TEST" for the lever). expectPrice >= 0: refused when the price read now differs. *out: the result the tab shows.
// adminJob 1: an admin's /revive (ResurrectAdminRevive only) - free, and the host's resurrection option does not refuse it
// (fallentab.h OffRefuses, PriceToPay; owner 1394, 1398).
static std::string BringBack(const char* src, const std::string& args, int n, int want, unsigned int besideUid, long long expectPrice, BringBackOut* out,
                             int here = 0,       /* 1: the camera road */
                             int adminJob = 0)
{
    *out = BringBackOut();
    if (n >= 0 && n < (int)g_list.size()) out->name = swfallen::FallenName(g_list[(size_t)n]);
    const std::string tag = std::string("bring-back (") + src + ") ";
    int ref = swtab::kRefNone;
    const char* why = 0;
    if (swtab::OffRefuses(g_optOn, adminJob)) { why = "resurrection is off in the host options"; ref = swtab::kRefOff; ++g_feeRefusedOff; }
    else if (EngineWritesBlocked()) { why = "the world is loading or closing"; ref = swtab::kRefNoWorld; }
    else if (StoreWelcomedThisLink() == 0) { why = "no world-server link (the list and the bring-back are the world server's)"; ref = swtab::kRefNoWorld; }
    else if (n < 0 || n >= (int)g_list.size()) { why = "no such entry on the fallen list"; ref = swtab::kRefFailed; }
    if (why == 0)
    {   // the row's own character alive in this loaded world (his squad's older save version brought him back while the row stays
        // held): a bring-back would make a second copy of him
        std::vector<swfallen::LiveChar> live;
        ReadLive(&live);
        if (swfallen::OriginalAlive(g_list[(size_t)n], live))
        {
            ++g_backOriginalHere;
            why = "this person is alive in the loaded world (an older save brought him back) - a bring-back would make a second copy";
            ref = swtab::kRefFailed;
        }
    }
    std::vector<swfallen::SquadRow> rows; std::vector< ::Character*> chars; int alive = 0, dead = 0, squads = 0;
    ::Character* anchor = 0;
    unsigned int anchorUid = besideUid;
    const bool inCam = here != 0;   /* the camera road: no free living character of this player to come back beside */
    int camRoad = swtab::kCamNo;    /* why it is offered, read now */
    swtab::OwnTally own;
    if (why == 0)
    {
        OwnFactionRows(&rows, &chars, &alive, &dead);
        if (inCam)
        {
            own = TallyRows(rows, chars);
            camRoad = swtab::CameraRoadOffered(own);
            if (camRoad == swtab::kCamNo) { why = "the camera road is not offered now: this player has a free living character, or one whose state does not read"; ref = swtab::kRefFailed; ++g_camAlive; }
        }
        else if (besideUid != 0) anchor = FindSpawned(besideUid);
        else
        {
            const int anchorRow = swfallen::PickSquadAnchor(rows, want, &squads);
            if (anchorRow < 0) { why = "no such squad with a living member of this player"; ref = swtab::kRefNoMate; }
            else { anchor = chars[(size_t)anchorRow]; anchorUid = FindSpawnedUid(anchor); }
        }
        if (anchor != 0) NameOf(anchor, &out->mate);
    }
    // the placement rules (fallenwire.h PlaceVerdict): the squadmate's own states, then no enemy within 50 m
    Ogre::Vector3 at(0.0f, 0.0f, 0.0f);
    int rule = -1;
    swfallen::MateState mate;
    swfallen::EnemyCount enemies;
    std::string enemyName, unableText, skippedText;
    int skipped = 0;
    if (why == 0 && !inCam)
    {
        ReadMate(anchor, anchorUid, &mate);
        rule = swfallen::BesideVerdict(mate);
        if (rule == swfallen::kBesideOk)
        {
            if (!SafeReadPosition(anchor, &at)) { why = "the squadmate's position is unreadable"; ref = swtab::kRefMateGone; }
            else if (!EnemiesNear(anchor, at, &enemies, &enemyName, &unableText, &skippedText, &skipped))
            {
                ++g_enemyListBad;
                rule = swfallen::kBesideUnreadable;
                DebugLog("[FALLEN] " + tag + args + ": the loaded characters cannot be walked (no world, or an implausible list) - the enemy rule does not read (enemyListBad=" + N(g_enemyListBad) + ")");
            }
            else
            {
                g_enemyUnknown += enemies.unknown;
                g_enemyUnable += enemies.unable;
                rule = swfallen::PlaceVerdict(mate, enemies);
                DebugLog("[FALLEN] " + tag + args + ": within 50 m of uid " + N(anchorUid) + ", " + N(skipped)
                         + " character(s) of other factions NOT counted as an enemy" + (skipped > 0 ? " (nearest " + N(skipped < (int)kUnableShown ? skipped : (int)kUnableShown) + "):" + skippedText : std::string()));
            }
        }
        if (why == 0 && rule != swfallen::kBesideOk) { ++g_besideRefused[rule]; why = swfallen::BesideWord(rule); ref = swtab::RefusalOfBeside(rule); }
    }
    Ogre::Vector3 spot(0.0f, 0.0f, 0.0f);
    int spotWhy = -1;
    std::string spotDetail;
    if (why == 0 && inCam)
    {
        const int sr = CameraSpot(&spot, &spotWhy, &spotDetail);   /* refused only by buildings, areas not loaded or lists unread */
        if (sr == 0)
        {
            why = "no safe spot where the camera is looking"; ref = swtab::kRefNoSpot;
            if (spotWhy >= 0 && spotWhy < swtab::kSpotCodes) ++g_camSpot[spotWhy];
        }
    }
    ActivePlatoon* squad = (why == 0 && !inCam) ? (ActivePlatoon*)SquadPod(anchor) : 0;
    if (why == 0 && !inCam && squad == 0) { why = "the squadmate has no squad"; ref = swtab::kRefMateGone; }
    // the fee (resurrectfee.h): A and this player's money read now; the price is taken only once the new character exists
    swfallen::BackCount cnt;
    swfee::Price fee;
    int moneyBefore = 0;
    std::string feeDetail, waivedWords;
    void* purse = 0;
    int moneyRead = 0;
    // the game's character limit (swtab::AtCharacterLimit): the hire step would refuse, so nothing is made
    std::string limitDetail;
    if (why == 0)
    {
        int limit = 0;
        const int limitRead = LimitInForce(&limit);
        const int atLim = swtab::AtCharacterLimit(limitRead, limit, alive);
        if (atLim < 0) ++g_limitUnread;
        if (atLim == 1)
        {
            why = "the player faction's living characters are not below the game's character limit - the hire step would refuse"; ref = swtab::kRefAtLimit; ++g_atLimit;
            limitDetail = " | living=" + N(alive) + " limit=" + N(limit) + (g_capTest > 0 ? " (TEST cap " + N(g_capTest) + ")" : std::string());
        }
    }
    if (why == 0 && PendingNow() >= swfallen::kFallenKeep)
    {
        ++g_feePendingFull;
        why = "40 bring-backs already wait for this player's save - the world server keeps no more until a save finishes";
        ref = swtab::kRefFailed;
    }
    if (why == 0)
    {
        cnt = AliveNow();
        fee = swfee::PriceFor(g_optAmount, g_optGrowth, cnt.alive);
        fee.price = swtab::PriceToPay(fee.price, adminJob);   /* an admin's /revive: nothing is taken */
        purse = PursePod();
        moneyRead = PurseMoneyPod(purse, &moneyBefore);
        if (WaivedNow(fee.price, camRoad, own, moneyRead, moneyBefore))
        {
            waivedWords = " (the price " + N(fee.price) + " NOT asked: every living character is captive and the money is short of it)";
            fee.price = 0;
        }
        g_feeLast = cnt; g_feeLastPrice = fee.price;
        feeDetail = " | fee " + FeeWords(fee, cnt) + waivedWords + " money=" + (moneyRead == 1 ? N(moneyBefore) : std::string("unread"));
        out->price = fee.price; out->money = moneyRead == 1 ? moneyBefore : 0;
        if (moneyRead != 1 && fee.price > 0) { why = "this player's money does not read"; ref = swtab::kRefFailed; ++g_feeMoneyUnread; }
        else if (expectPrice >= 0 && fee.price != expectPrice)
        {
            why = "the price changed since it was shown"; ref = swtab::kRefPriceChanged; ++g_feePriceChanged;
            feeDetail += " shown=" + N(expectPrice);
        }
        else if (moneyRead == 1 && (long long)moneyBefore < fee.price) { why = "not enough money for the price"; ref = swtab::kRefShort; ++g_feeRefusedShort; }
    }
    if (why != 0)
    {
        ++g_backRefused;
        std::string detail;
        if (rule > swfallen::kBesideOk)
        {
            detail = " | rule=" + std::string(swfallen::BesideTag(rule)) + " beside uid=" + N(anchorUid)
                   + " states dead/ko/carried/inSomething/chained/slave=" + N(mate.dead) + "/" + N(mate.unconscious) + "/" + N(mate.carried)
                   + "/" + N(mate.inSomething) + "/" + N(mate.chained) + "/" + N(mate.slaveState) + " mine=" + N(mate.mine) + " ownFaction=" + N(mate.ownFaction);
            if (rule == swfallen::kBesideEnemyNear)
                detail += " enemies within 50 m=" + N(enemies.within) + " nearest='" + enemyName + "' at " + F1(enemies.nearest / 10.0f) + " m"
                        + " (enemies near that cannot fight=" + N(enemies.unable) + (unableText.empty() ? std::string() : ":" + unableText) + ")";
        }
        if (inCam)
            detail += " | " + swtab::TallyWords(own) + " | where the camera is looking: " + (spotDetail.empty() ? std::string("-") : spotDetail);   /* no enemy count on this road */
        detail += limitDetail + feeDetail;
        out->refusal = ref != swtab::kRefNone ? ref : swtab::kRefFailed;
        DebugLog("[FALLEN] " + tag + args + " refused: " + why + detail + " | tab words: " + swtab::RefusalTag(out->refusal));
        return std::string("error resurrect refused: ") + why + detail;
    }
    if (!inCam) { if (besideUid != 0) ++g_besideNamed; ++g_besideAllowed; }
    const swfallen::Fallen s = g_list[(size_t)n];
    Ogre::Vector3 pos(at.x + swfallen::kBesideUnits, at.y, at.z);
    const int countBefore = alive;
    void* camPlatoon = 0;   /* the camera road's new squad, removed on every failure below while it holds nobody */
    if (inCam)
    {
        pos = spot;
        void* ap = 0;
        void* newPlatoon = NewPlayerSquadPod(LocalPlayerFaction(), &pos, &ap);
        if (newPlatoon == 0 || ap == 0)
        {
            ++g_backRefused; ++g_camSquadFailed;
            out->refusal = swtab::kRefFailed;
            const std::string dropped = newPlatoon != 0 ? DropWords(DropNewSquad(newPlatoon, ap)) : std::string();
            DebugLog("[FALLEN] " + tag + "entry " + N(n) + " '" + s.name + "' FAILED: Faction::spawnEmptySquad made no squad at the camera spot " + F1(pos.x) + "," + F1(pos.y) + "," + F1(pos.z)
                     + " (platoon " + X(newPlatoon) + ", player faction " + X(LocalPlayerFaction()) + ") - nothing made, nothing paid" + dropped);
            return "error resurrect: no new squad could be made at the camera spot";
        }
        squad = (ActivePlatoon*)ap;
        camPlatoon = newPlatoon;
    }

    // 0. T-1021 (F1329 / F1336 design A): the template it is created on - its own when that template's race list is exactly its
    //    race, else a race look-alike of its own (its race alone, 'female chance' from its saved sex), so the engine's own creation
    //    sets its race, anatomy, wearable slots, health and stats on its real race. The squad record's race override (read first by the
    //    engine's race roll) is said with it. One line per bring-back.
    RecordCopy look;
    const bool haveLook = !s.look.empty() && DeserialiseRecord(s.look, 0, &look);
    std::string lookRace; bool lookFemale = false;
    const int sexKnown = haveLook ? swfallen::LookRaceSex(look.refKeys, look.refCounts, look.refSids, look.boolKeys, look.boolVals, &lookRace, &lookFemale) : 0;
    void* ownRec = 0;
    if (!s.sid.empty())
    {
        ownRec = RecordByIdPod(&s.sid);
        if (ownRec == 0 && spimport::IsCopySid(s.sid)) ownRec = StoreLookalikeEnsure(s.sid);   /* a look-alike it was made on, not made here yet */
    }
    else ownRec = RecordByNamePod(&s.templateName);
    std::vector<std::string> ownRaces;
    const std::string raceKey("race"), overrideKey("race override");
    const int ownRacesRead = ownRec != 0 ? RefSidsPod(ownRec, &raceKey, &ownRaces) : -1;
    const std::string copyId = spimport::RaceCopySid(s.sid, lookRace, lookFemale);
    int choice = swfallen::BackTemplateChoice(s.animal, s.sid, ownRaces, lookRace, sexKnown, !copyId.empty());
    std::string createSid = s.sid, laWords;
    if (choice == swfallen::kBackLookalike)
    {
        std::string why; bool laMade = false;
        if (StoreBackLookalike(copyId, &why, &laMade) != 0) { createSid = copyId; laWords = laMade ? " look-alike=made" : " look-alike=found"; }
        else { choice = swfallen::kBackOwnNoCopyId; laWords = " look-alike '" + copyId + "' could NOT be made (" + why + ") - its own template instead"; }
    }
    std::vector<std::string> overrides;
    void* const squadRec = SquadRecordPod((const void*)squad);
    const int overridesRead = squadRec != 0 ? RefSidsPod(squadRec, &overrideKey, &overrides) : -1;
    const std::string madeWords = std::string("made on=") + swfallen::BackTemplateWord(choice) + " id='" + (createSid.empty() ? std::string("(by shown name)") : createSid)
        + "' race='" + (lookRace.empty() ? std::string("?") : lookRace) + "' sex=" + (sexKnown ? (lookFemale ? "female" : "male") : "unknown");
    DebugLog("[FALLEN] " + tag + "bring-back template entry " + N(n) + " '" + s.name + "' " + madeWords + laWords
             + " | dead character's race shown='" + s.race + "' template id='" + s.sid + "' its race list=" + (ownRacesRead == 1 ? SidListWords(ownRaces) : std::string("unreadable"))
             + " | squad record " + X(squadRec) + " race override=" + (overridesRead == 1 ? SidListWords(overrides) : std::string("unreadable"))
             + (overridesRead == 1 && !overrides.empty() ? " (the engine's race roll reads it FIRST)" : std::string()));
    // 1. create
    unsigned int uid = 0;
    if (!CreateOwnInSquad(s.templateName, createSid, pos, squad, s.age, &uid))
    {
        ++g_backRefused;
        out->refusal = swtab::kRefFailed;
        const std::string dropped = camPlatoon != 0 ? DropWords(DropNewSquad(camPlatoon, (void*)squad)) : std::string();   /* the camera road */
        DebugLog("[FALLEN] " + tag + "entry " + N(n) + " '" + s.name + "' FAILED: the engine did not create '" + s.templateName + "'" + dropped);
        return "error resurrect: create failed for template '" + s.templateName + "'";
    }
    ::Character* c = FindSpawned(uid);
    if (c == 0)
    {
        ++g_backRefused;
        out->refusal = swtab::kRefFailed;
        const std::string dropped = camPlatoon != 0 ? DropWords(DropNewSquad(camPlatoon, (void*)squad)) : std::string();   /* removed only while it holds nobody */
        DebugLog("[FALLEN] " + tag + "entry " + N(n) + " FAILED: uid " + N(uid) + " was created but is not registered here" + dropped);
        return "error resurrect: the created character is not registered";
    }
    const std::string raceMade = GroundRaceName(c);   /* T-1021: the race it was created on (before the queued look) */
    // the price, now that the person exists
    int moneyAfter = moneyBefore, paid = 0;
    if (fee.price > 0)
    {
        paid = PurseTakePod(purse, (int)fee.price);
        PurseMoneyPod(purse, &moneyAfter);
        if (paid == 1) { ++g_feeCharged; g_feeTotal += fee.price; }
        else
        {
            ++g_feeUnpaid;
            ErrorLog("[FALLEN] " + tag + "uid=" + N(uid) + ": the price " + N(fee.price) + " was NOT taken (takeMoney answered " + N(paid)
                     + ") - the character is made, unpaid (feeUnpaid=" + N(g_feeUnpaid) + ")");
        }
    }
    else ++g_feeFree;
    out->ok = 1;
    out->paid = (fee.price > 0 && paid == 1) ? fee.price : 0;
    DebugLog("[FALLEN] fee (" + std::string(src) + " bring-back) uid=" + N(uid) + " (was uid " + N(s.uid) + ") '" + s.name + "' " + FeeWords(fee, cnt)
             + " money before=" + (moneyRead == 1 ? N(moneyBefore) : std::string("unread")) + " after=" + (moneyRead == 1 ? N(moneyAfter) : std::string("unread"))
             + (fee.price == 0 ? " - free" + waivedWords : std::string(paid == 1 ? " - taken" : " - NOT taken")));
    // 2. no items
    ::Inventory* inv = InventoryPod(c);
    const long long itemsRolled = inv ? ItInvItemCount(inv) : -1;
    const long prevApplying = ItemApplyingEnter();
    const int cleared = inv ? ClearAllPod(inv) : 0;
    ItemApplyingLeave(prevApplying);
    const long long itemsAfterStrip = inv ? ItInvItemCount(inv) : -1;
    // 3. name and stats
    const bool named = !s.name.empty() && NameSetOwn(c, s.name);
    int statsRc = 0;
    const bool statsSet = s.statsHave && StatsApplyOwn(c, s.stats, &statsRc);
    // 4. the road (probe L3)
    const int newMove = IntAtPod(c, kMoveOff, kMoveField), newAi = IntAtPod(c, kAiOff, kAiField);
    const int refMove = anchor != 0 ? IntAtPod(anchor, kMoveOff, kMoveField) : -1, refAi = anchor != 0 ? IntAtPod(anchor, kAiOff, kAiField) : -1;   /* the camera road: no member to compare (recruit is called) */
    std::vector<swfallen::SquadRow> r1; std::vector< ::Character*> c1; int alive1 = 0, dead1 = 0;
    OwnFactionRows(&r1, &c1, &alive1, &dead1);
    const int road = swfallen::RoadDecide(s.animal, newMove, newAi, refMove, refAi);
    int recruitRc = 0, squadRestored = 0;
    std::string camDropped;   /* the camera road: its new squad removed when the character is not in it */
    if (road == swfallen::kRoadCreateRecruit)
    {
        ++g_backRecruit;
        recruitRc = HireRecruitNoEdit(c);
        void* const recruitSquad = SquadPod(c);
        if (recruitSquad != (void*)squad) squadRestored = HireSetFaction(c, LocalPlayerFaction(), squad) == 1 ? 1 : -1;
        if (squadRestored != 1 && camPlatoon != 0 && SquadPod(c) != (void*)squad)
            camDropped = DropWords(DropNewSquad(camPlatoon, (void*)squad));   /* the hire step's squad kept the character: the new one, empty, removed */
        // PROBE-START: P163
#ifdef SW_DEV_BUILD
        P163Recruit(uid, recruitRc, recruitSquad, (void*)squad);   /* the DEV build's only */
#endif
        // PROBE-END: P163
    }
    const int moveAfter = IntAtPod(c, kMoveOff, kMoveField), aiAfter = IntAtPod(c, kAiOff, kAiField);
    // 5. the SPAWN on the normal road
    ::Faction* f = c->getOwnerFactionDirect();
    SendContextFor(uid, c);   // CONTEXT before SPAWN, as every announce: the copy is built in the squad's context
    const bool sent = net::SendSpawn(uid, s.templateName, pos.x, pos.y, pos.z, WireFactionName(f, true), false, c);
    if (sent) NoteAnnouncedOnTake(uid); else NoteNotAnnounced(uid);
    if (haveLook) OwnLookQueue(uid, look);
    else WatchLocalRoll(uid);   // no record kept: its own look and its empty kit go out by the settle send
    // 6. off the list: out of this game's copy, and the TAKE to the world server
    swfallen::Fallen gone;
    swfallen::FallenTake(&g_list, n, &gone);
    unsigned int newIndex = 0, newSerial = 0;
    HandPod(c, &newIndex, &newSerial);
    swfallen::Taken tk; tk.uid = s.uid; tk.newSerial = newSerial; tk.kind = swfallen::kUpTake; tk.takenUnix = (unsigned long long)std::time(0);   /* the clock a snapshot's diedUnix uses */
    std::vector<char> tb; swfallen::EncodeTake(&tb, s.uid, newSerial, tk.takenUnix);
    const bool takeSent = StoreSendFallen(tb);
    tk.epoch = g_worldEpoch;
    if (takeSent) { ++g_takesSent; tk.gen = StoreLinkGen(); tk.sentMs = ::GetTickCount(); } else ++g_takesNotSent;
    g_lastBackUid = uid;
    g_backHere.insert(uid);
    g_backRowOf[uid] = s.uid;
    g_taken.push_back(tk);
    g_unsaved.push_back(s.uid);
    std::string uniqueWords;
    if (s.unique)
    {
        ++g_backUniques;
        uniqueWords = s.sid.empty() ? std::string(" | named character: NO string id kept - the world server cannot mark it brought back")
                                    : " | named character '" + s.sid + "': " + WorldStateBroughtBack(s.sid);
    }
    ++g_backs;
    Pending p;
    p.uid = uid; p.deadUid = s.uid; p.name = s.name; p.raceBefore = s.race; p.tmpl = s.templateName; p.made = madeWords; p.road = road;
    p.animal = s.animal; p.at = ::GetTickCount(); p.statsHave = s.statsHave;
    std::memcpy(p.stats, s.stats, sizeof(p.stats));
    if (haveLook) g_pending.push_back(p);
    std::vector<swfallen::SquadRow> r2; std::vector< ::Character*> c2; int alive2 = 0, dead2 = 0;
    OwnFactionRows(&r2, &c2, &alive2, &dead2);
    const std::string line = "entry " + N(n) + " uid=" + N(uid) + " (was uid " + N(s.uid) + ") name='" + s.name + "' template='"
        + s.templateName + "' animal=" + N(s.animal) + " place='" + swfallen::PlaceWords(s.place) + "'"
        + (besideUid != 0 ? std::string(" squad of the named squadmate") : " squad " + N(want < 0 ? 0 : want) + " of " + N(squads)) + "=" + X(squad)
        + " beside uid=" + N(anchorUid)
        + (inCam ? std::string(" rule=allowed (camera road: buildings only)")
                 : " rule=allowed (free, enemies within 50 m=0, enemies near that cannot fight=" + N(enemies.unable)
                   + (unableText.empty() ? std::string() : ":" + unableText)
                   + ", unreadable near=" + N(enemies.unknown) + ")")
        + " at=" + F1(pos.x) + "," + F1(pos.y) + "," + F1(pos.z)
        + " items rolled=" + N(itemsRolled) + " cleared=" + N(cleared) + " after=" + N(itemsAfterStrip)
        + " race at creation='" + raceMade + "'"
        + " named=" + N(named ? 1 : 0) + " stats=" + N(statsSet ? 1 : 0) + "(rc " + N(statsRc) + ")"
        + " | probe after create: own-faction characters " + N(countBefore) + " -> " + N(alive1)
        + " move+0x20 new/member=" + N(newMove) + "/" + N(refMove) + " +0x1A0+0xDC new/member=" + N(newAi) + "/" + N(refAi)
        + " dialogue package=not read -> road=" + swfallen::RoadWord(road)
        + (road == swfallen::kRoadCreateRecruit ? " recruit=" + N(recruitRc) + " squadRestored=" + N(squadRestored) : std::string())
        + " after: move+0x20=" + N(moveAfter) + " +0x1A0+0xDC=" + N(aiAfter) + " squad=" + X(SquadPod(c))
        + " own-faction characters=" + N(alive2) + " playerFaction=" + N(IsPlayerFaction(f) ? 1 : 0)
        + " | CONTEXT+SPAWN sent=" + N(sent ? 1 : 0) + (sent ? std::string() : std::string(" (left to the announce pass)"))
        + " look=" + (haveLook ? "waits for the body" : "none kept - own look and empty kit by the settle send")
        + " | TAKE (new serial " + N(newSerial) + ") " + (takeSent ? "sent to the world server - final once this game's save has it" : "NOT sent (no link) - sent when the link is up")
        + " list=" + N((long long)g_list.size()) + uniqueWords
        + " | fee " + FeeWords(fee, cnt) + " money " + N(moneyBefore) + " -> " + N(moneyAfter)
        + (adminJob ? std::string(" | an admin's /revive: free, the host's resurrection option not applied") : std::string())
        + (inCam ? std::string(" | CAMERA ROAD (") + swtab::CameraRoadWhy(camRoad) + "; " + swtab::TallyWords(own) + "): at the spot " + F1(pos.x) + "," + F1(pos.y) + "," + F1(pos.z) + " (terrain height " + F1(pos.y)
                   + "; no water level is read) " + spotDetail + " in a new squad " + X(squad) + camDropped : std::string());
    if (inCam) ++g_camBack;
    DebugLog("[FALLEN] " + tag + line);
    return std::string(sent ? "ok" : "error") + " resurrect " + line;
}

std::string ResurrectLever(const std::string& args)
{
    std::istringstream is(args);
    std::string first; is >> first;
    const char* const usage = "error resurrect usage: resurrect list | resurrect <n> [squad <i> | beside <uid>] | resurrect killlast | resurrect killother <uid>"
                              " | resurrect host on|off | resurrect host fee <amount> | resurrect host growth steady|steep | resurrect price | resurrect money <n> | resurrect cap <n>"
                              " | resurrect tab [open | select <row> | mate <i> | press | confirm | cancel | report | remove <row|uid>]";
    std::string extra;
    if (first == "old046")   /* DEV TEST: resurrect old046 <uid>|squadof:<sid>|squadof:newest [id <n>] - a death in the forms a 0.4.6 game left (see below) */
    {
#ifdef SW_DEV_BUILD
        /* <uid> (or squadof:, a living member of an own squad picked as `kill squadof:` picks him - OwnSquadKillPick), a living character
           of this game's own player faction, is killed through `kill uid:<n>`'s road (KillOwnUidLever); its
           snapshot (TakeSnapshot) then sends its fallen row in form 4 (no write number) and writes its died note as 0.4.6 did (no handle
           index, no uid). id <n>: the row carries uid <n>, which names no character here and no listed row. One [FALLEN] old046 (TEST) line. */
        const char* const u046 = "error resurrect old046: usage resurrect old046 <uid>|squadof:<sid>|squadof:newest [id <n>]";
        unsigned int uid = 0, id = 0; std::string who, kw, lab;
        if (!(is >> who)) return u046;
        if (who.compare(0, 8, "squadof:") == 0) { if (OwnSquadKillPick(who.substr(8), &uid, &lab) != 1) return "error resurrect old046: " + lab; }
        else uid = (unsigned int)std::strtoul(who.c_str(), 0, 10);
        if (uid == 0) return u046;
        if (is >> kw) { if (kw != "id" || !(is >> id) || id == 0 || (is >> extra)) return u046; }
        ::Character* c = FindSpawned(uid);
        if (c == 0) return "error resurrect old046: uid " + N(uid) + " is not on this game";
        if (!net::IsUidMine(uid) || !IsPlayerFaction(c->getOwnerFactionDirect())) return "error resurrect old046: uid " + N(uid) + " is not a character of this player's own faction";
        if (c->hasDied()) return "error resurrect old046: uid " + N(uid) + " is already dead";
        if (g_seen.count(uid) != 0) return "error resurrect old046: uid " + N(uid) + " already has a death snapshot in this world";
        if (id != 0)
        {
            bool named = FindSpawned(id) != 0;
            for (size_t k = 0; k < g_list.size() && !named; ++k) if (g_list[k].uid == id) named = true;
            if (named) return "error resurrect old046: id " + N(id) + " names a character here or a listed row - it must name nobody";
        }
        g_old046[uid] = id != 0 ? id : uid;
        const std::string k = KillOwnUidLever(uid);
        if (k.compare(0, 3, "ok ") != 0 || k.find(" isDead=1") == std::string::npos) { g_old046.erase(uid); return "error resurrect old046: the kill did not take - " + k; }
        return "ok resurrect old046 uid=" + N(uid) + " rowUid=" + N(id != 0 ? id : uid) + (lab.empty() ? std::string() : " (" + lab + ")") + " killed (" + k + ") - its snapshot sends the row in form 4 with a 0.4.6 died note ([FALLEN] old046 (TEST) line)";
#else
        return "error resurrect old046: TEST-ONLY lever - the test build only";
#endif
    }
    if (first == "host")   /* TEST: a host option to the world server, as the host's options screen would send it */
    {
        std::string a, b; is >> a;
        std::string key, value;
        if (a == "on" || a == "off") { key = swfee::kKeyOn; value = a; }
        else if (a == "fee" && (is >> b)) { key = swfee::kKeyAmount; value = b; }
        else if (a == "growth" && (is >> b)) { key = swfee::kKeyGrowth; value = b; }
        else return usage;
        if (is >> extra) return usage;
        if (!swfee::OptionValueOk(key, value)) return "error resurrect host: '" + value + "' is not a legal value for " + key;
        if (!StoreSendOption(key, value)) return "error resurrect host: no world-server link - the option is kept by the world server, not by this game";
        ++g_feeOptionsSent;
        DebugLog("[FALLEN] host option (TEST) " + key + "=" + value + " sent to the world server (it keeps it only from the host)");
        return "ok resurrect host " + key + "=" + value + " sent";
    }
    if (first == "price")   /* TEST: A, the rule and the price as a bring-back would read them now */
    {
        if (is >> extra) return usage;
        const swfallen::BackCount cnt = AliveNow();
        const swfee::Price p = swfee::PriceFor(g_optAmount, g_optGrowth, cnt.alive);
        int money = 0;
        const int mr = PurseMoneyPod(PursePod(), &money);
        std::vector<swfallen::SquadRow> pr; std::vector< ::Character*> pc; int pa = 0, pd = 0;
        OwnFactionRows(&pr, &pc, &pa, &pd);
        const swtab::OwnTally own = TallyRows(pr, pc);
        const int camRoad = swtab::CameraRoadOffered(own);
        g_feeLast = cnt; g_feeLastPrice = p.price;
        const std::string line = std::string("resurrection=") + (g_optOn ? "on" : "off") + " " + FeeWords(p, cnt) + " money=" + (mr == 1 ? N(money) : std::string("unread"))
                               + " backRows=" + N((long long)g_back.size()) + " pending=" + N((long long)PendingNow())
                               + " | " + swtab::TallyWords(own) + " camRoad=" + N(camRoad) + " waived=" + N(WaivedNow(p.price, camRoad, own, mr, money))
                               + " moneyHeld=" + N(StoreOwnMoneyHeld());
        DebugLog("[FALLEN] price (TEST) " + line);
        return "ok resurrect price " + line;
    }
    if (first == "money")   /* TEST: this player's money field is set */
    {
        std::string v;
        if (!(is >> v) || (is >> extra)) return usage;
        const long long m = swfee::AmountCode(v);
        if (m < 0) return "error resurrect money: 0 .. 2147483647";
        int before = 0;
        void* own = PursePod();
        if (PurseMoneyPod(own, &before) != 1 || PurseSetPod(own, (int)m) != 1) return "error resurrect money: this player's purse does not read";
        DebugLog("[FALLEN] money (TEST): " + N(before) + " -> " + N(m));
        return "ok resurrect money " + N(m) + " was=" + N(before);
    }
    if (first == "killlast")   /* TEST: the character this lever last brought back dies (the engine's death steps, as `kill`) */
    {
        if (is >> extra) return usage;
        if (g_lastBackUid == 0) return "error resurrect killlast: nothing brought back in this game yet";
        DebugLog("[FALLEN] killlast (TEST): uid " + N(g_lastBackUid) + ", the last character brought back here");
        return KillLever(g_lastBackUid);
    }
    if (first == "killother")   /* TEST: the first living character of this player's faction driven here, other than <uid>, dies */
    {
        unsigned int keep = 0;
        if (!(is >> keep) || keep == 0 || (is >> extra)) return usage;
        std::vector<swfallen::SquadRow> kr; std::vector< ::Character*> kc; int ka = 0, kd = 0;
        OwnFactionRows(&kr, &kc, &ka, &kd);
        for (size_t i = 0; i < kr.size(); ++i)
        {
            const unsigned int u = FindSpawnedUid(kc[i]);
            if (!kr[i].alive || u == 0 || u == keep || g_backHere.count(u) != 0) continue;
            ++g_killOther;
            DebugLog("[FALLEN] killother (TEST): uid " + N(u) + ", the first living character of this player's faction other than uid " + N(keep));
            return KillLever(u);
        }
        return "error resurrect killother: no other living character of this player's faction here that this game did not bring back";
    }
    if (first == "cap")   /* TEST-ONLY (T-556): BRING BACK's character limit lowered to <n> for this game; 0 the game's own */
    {
        long long n = -1;
        if (!(is >> n) || n < 0 || n > 100000 || (is >> extra)) return usage;
        g_capTest = (int)n;
        int gameLimit = 0;
        const int gameRead = CharacterLimitPod(&gameLimit);
        int inForce = 0;
        const int forceRead = LimitInForce(&inForce);
        std::vector<swfallen::SquadRow> cr; std::vector< ::Character*> cc; int ca = 0, cd = 0;
        OwnFactionRows(&cr, &cc, &ca, &cd);
        const std::string line = "cap=" + N(n) + " game's limit=" + (gameRead ? N(gameLimit) : std::string("unread")) + " in force="
                               + (forceRead ? N(inForce) : std::string("none")) + " living=" + N(ca) + " atLimit=" + N(swtab::AtCharacterLimit(forceRead, inForce, ca));
        DebugLog("[FALLEN] cap (TEST): " + line);
        return "ok resurrect cap " + line;
    }
    if (first == "tab")   /* TEST: the FALLEN tab's own controls, fired as a click (fallentab.cpp) */
    {
        std::string rest; std::getline(is, rest);
        return FallenTabCommand(rest);
    }
    if (first == "list" || first.empty())
    {
        if (is >> extra) return usage;
        std::string out = "ok resurrect list count=" + N((long long)g_list.size()) + " (from " + (g_tableGen < 0 ? std::string("no table") : g_tableGen == StoreLinkGen() ? std::string("the world server, this link") : std::string("an earlier link")) + ")";
        for (size_t i = 0; i < g_list.size(); ++i)
        {
            const swfallen::Fallen& s = g_list[i];
            const std::string row = N((long long)i) + ": uid=" + N(s.uid) + " name='" + s.name + "' template='" + s.templateName
                + "' race='" + s.race + "' unique=" + N(s.unique) + (s.unique ? " sid='" + s.sid + "'" : std::string()) + " animal=" + N(s.animal) + " died=" + N((long long)s.diedUnix)
                + " at=" + F1(s.x) + "," + F1(s.z) + " place='" + swfallen::PlaceWords(s.place) + "' cause=" + swfallen::CauseWord(s.cause)
                + " day=" + N(s.day) + " how='" + swtab::CauseWords(s.why) + "'";
            DebugLog("[FALLEN] list " + row);
            out += " | " + row;
        }
        return out;
    }
    std::istringstream ns(first);
    int n = -1; ns >> n;
    int want = -1;
    unsigned int besideUid = 0;
    std::string kw;
    if (is >> kw)
    {
        if (kw == "squad") { if (!(is >> want) || want < 0) return usage; }
        else if (kw == "beside") { if (!(is >> besideUid) || besideUid == 0) return usage; }
        else return usage;
        if (is >> extra) return usage;
    }
    if (ns.fail() || n < 0) return usage;
    BringBackOut out;
    return BringBack("TEST", args, n, want, besideUid, -1, &out);
}

BringBackOut ResurrectBringBackFor(unsigned int deadUid, unsigned int besideUid, long long expectPrice)
{
    BringBackOut out;
    int n = -1;
    for (size_t i = 0; i < g_list.size(); ++i) if (g_list[i].uid == deadUid) { n = (int)i; break; }
    if (n < 0 || besideUid == 0)
    {
        out.refusal = swtab::kRefFailed;
        DebugLog("[FALLEN] bring-back (tab) uid " + N(deadUid) + " beside uid " + N(besideUid) + " refused: "
                 + (n < 0 ? "the row is no longer on this game's copy of the list" : "no squadmate picked") + " | tab words: failed");
        return out;
    }
    BringBack("tab", "row uid=" + N(deadUid) + " beside " + N(besideUid) + " shown price " + N(expectPrice), n, -1, besideUid, expectPrice, &out);
    return out;
}

BringBackOut ResurrectBringBackHere(unsigned int deadUid, long long expectPrice)
{
    BringBackOut out;
    int n = -1;
    for (size_t i = 0; i < g_list.size(); ++i) if (g_list[i].uid == deadUid) { n = (int)i; break; }
    if (n < 0)
    {
        out.refusal = swtab::kRefFailed;
        ++g_camNoRow;
        DebugLog("[FALLEN] bring-back (tab) uid " + N(deadUid) + " where the camera is looking refused: the row is no longer on this game's copy of the list | tab words: failed");
        return out;
    }
    BringBack("tab", "row uid=" + N(deadUid) + " where the camera is looking, shown price " + N(expectPrice), n, -1, 0, expectPrice, &out, 1);
    return out;
}

int ResurrectAdminRevive(const std::string& name, BringBackOut* out)
{
    *out = BringBackOut();
    std::vector<std::string> names;
    for (size_t i = 0; i < g_list.size(); ++i) names.push_back(swfallen::FallenName(g_list[i]));
    const int n = admintool::FallenPick(names, name);
    if (n < 0)
    {
        DebugLog("[FALLEN] bring-back (admin) /revive: no row of that name on this game's copy of the list (" + N((long long)g_list.size()) + " row(s))");
        return 0;
    }
    const unsigned int deadUid = g_list[(size_t)n].uid;
    out->name = names[(size_t)n];
    const int camRoad = ResurrectCameraRoadOffered();
    if (camRoad != swtab::kCamNo)
    {   /* nobody to come back beside: where this player's camera is looking */
        BringBack("admin", "/revive row uid=" + N(deadUid) + " where this player's camera is looking (" + swtab::CameraRoadWhy(camRoad) + ")", n, -1, 0, -1, out, 1, 1);
        return 1;
    }
    std::vector<FallenMate> mates;
    ResurrectFreeMates(&mates);
    std::vector<int> selected;
    for (size_t i = 0; i < mates.size(); ++i) selected.push_back(mates[i].selected);
    const std::vector<int> order = swtab::AdminMateOrder(selected);
    if (order.empty())
    {
        out->refusal = swtab::kRefNoMate;
        DebugLog("[FALLEN] bring-back (admin) /revive row uid=" + N(deadUid) + " refused: no living character of this player is known to be free, and the state of one does not read | tab words: noMate");
        return 1;
    }
    for (size_t k = 0; k < order.size(); ++k)
    {
        const FallenMate& m = mates[(size_t)order[k]];
        int row = -1;   /* a refused try leaves the list as it was; looked up again all the same */
        for (size_t i = 0; i < g_list.size(); ++i) if (g_list[i].uid == deadUid) { row = (int)i; break; }
        if (row < 0) { const std::string keep = out->name; *out = BringBackOut(); out->name = keep; out->refusal = swtab::kRefFailed; break; }
        BringBack("admin", "/revive row uid=" + N(deadUid) + " beside " + N(m.uid) + " (squadmate " + N((long long)k + 1) + " of " + N((long long)order.size()) + ")",
                  row, -1, m.uid, -1, out, 0, 1);
        if (out->ok || !swtab::NextMateAfter(out->refusal)) break;
    }
    return 1;
}

int ResurrectCameraRoadOffered()
{
    std::vector<swfallen::SquadRow> rows; std::vector< ::Character*> chars; int alive = 0, dead = 0;
    OwnFactionRows(&rows, &chars, &alive, &dead);
    return swtab::CameraRoadOffered(TallyRows(rows, chars));
}

/* T-1135 review fold 1 (hire.cpp GiveTakeAll): this game's own living characters of its player faction (OwnFactionRows - the count
   BRING BACK judges the limit by) and the game's character limit as the engine's recruit reads it (CharacterLimitPod; the TEST cap is
   BRING BACK's own and is not applied). 1 the limit read, 0 not. MAIN THREAD. */
int OwnLivingAndLimit(int* alive, int* limit)
{
    std::vector<swfallen::SquadRow> rows; std::vector< ::Character*> chars; int dead = 0;
    OwnFactionRows(&rows, &chars, alive, &dead);
    return CharacterLimitPod(limit);
}

void ResurrectTabRead(FallenTabRead* out)
{
    *out = FallenTabRead();
    out->on = g_optOn; out->amount = g_optAmount; out->growth = g_optGrowth;
    const swfallen::BackCount cnt = AliveNow(&out->alive);
    const long long rulePrice = swfee::PriceFor(g_optAmount, g_optGrowth, cnt.alive).price;
    int money = 0;
    out->moneyRead = PurseMoneyPod(PursePod(), &money) == 1 ? 1 : 0;
    out->money = out->moneyRead ? money : 0;
    for (size_t i = 0; i < g_list.size(); ++i) out->rows.push_back(swtab::RowFor(g_list[i]));
    std::vector<swfallen::SquadRow> own; std::vector< ::Character*> chars; int alive = 0, dead = 0;
    OwnFactionRows(&own, &chars, &alive, &dead);
    const swtab::OwnTally tally = TallyRows(own, chars);
    out->camRoad = swtab::CameraRoadOffered(tally);
    out->waived = WaivedNow(rulePrice, out->camRoad, tally, out->moneyRead, out->money);
    out->price = out->waived ? 0 : rulePrice;   /* what BringBack would take now */
    int limit = 0;
    const int limitRead = LimitInForce(&limit);
    out->atLimit = swtab::AtCharacterLimit(limitRead, limit, alive);   /* the button greyed at the limit */
}

/* PlayerInterface::isObjectSelected 0x7F4180 (bool, PlayerInterface* this, RootObject*): a character of the player's faction
   is looked up by its hand in the player's selection (PlayerInterface+0x208); the PlayerInterface is GameWorld+0x580
   (handoff.cpp FocusCameraPod). 1 selected, 0 not, -1 unread (no table row, no world, a fault). */
static unsigned long long kRsIsSelectedRva = 0; static coop::AddrReg kRsIsSelectedRva_reg("PlayerInterfaceIsObjectSelected", &kRsIsSelectedRva);
typedef bool (*IsObjectSelectedFn)(void* playerInterface, void* object);
static int SelectedInGamePod(void* character)
{
    if (kRsIsSelectedRva == 0 || character == 0) return -1;
    __try
    {
        void* gw = (void*)coop::GameWorldPtr();
        if (gw == 0) return -1;
        void* pi = *(void**)((char*)gw + 0x580);
        if (pi == 0) return -1;
        return ((IsObjectSelectedFn)coop::AddrAbs(kRsIsSelectedRva))(pi, character) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

void ResurrectFreeMates(std::vector<FallenMate>* out)
{
    out->clear();
    std::vector<swfallen::SquadRow> rows; std::vector< ::Character*> chars; int alive = 0, dead = 0;
    OwnFactionRows(&rows, &chars, &alive, &dead);
    std::vector<unsigned long long> order;   /* squads in the order their first member appears */
    for (size_t i = 0; i < rows.size(); ++i) if (std::find(order.begin(), order.end(), rows[i].squad) == order.end()) order.push_back(rows[i].squad);
    for (size_t q = 0; q < order.size(); ++q)
    {
        std::string squadName;
        bool squadRead = false;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (rows[i].squad != order[q] || !rows[i].alive) continue;
            const unsigned int uid = FindSpawnedUid(chars[i]);
            swfallen::MateState m;
            ReadMate(chars[i], uid, &m);
            if (swfallen::BesideVerdict(m) != swfallen::kBesideOk) continue;
            if (!squadRead)
            {
                squadRead = true;
                void* pl = PlatoonPod((void*)(uintptr_t)order[q]);
                if (pl != 0) NameOf(pl, &squadName);
            }
            FallenMate fm; fm.uid = uid; fm.squad = squadName;
            fm.selected = SelectedInGamePod(chars[i]) == 1 ? 1 : 0;
            NameOf(chars[i], &fm.name);
            out->push_back(fm);
        }
    }
}

int ResurrectRemoveRow(unsigned int deadUid)
{
    size_t at = g_list.size();
    for (size_t i = 0; i < g_list.size(); ++i) if (g_list[i].uid == deadUid) { at = i; break; }
    if (deadUid == 0 || at == g_list.size())
    {
        ++g_removesNotSent;
        SW_RATELOG(s_rlRemoveLines, "[FALLEN] REMOVE of uid", (unsigned long long)(deadUid), SW_UIDKEY, "[FALLEN] REMOVE of uid " + N(deadUid) + " NOT asked: no such row on this game's copy of the list (" + N((long long)g_list.size()) + " row(s))");
        return 0;
    }
    const int gen = StoreWelcomedThisLink() != 0 ? StoreLinkGen() : -1;
    std::vector<char> b; swfallen::EncodeRemove(&b, deadUid);
    if (gen < 0 || !StoreSendFallen(b))
    {
        ++g_removesNotSent;
        SayRemove(deadUid, 0, swfallen::FallenName(g_list[at]));   /* fold 1: the failure on the game's message line */
        SW_RATELOG(s_rlRemoveLines, "[FALLEN] REMOVE of uid", (unsigned long long)(deadUid), SW_UIDKEY, "[FALLEN] REMOVE of uid " + N(deadUid) + " NOT asked: no world-server link - the row stays on the list");
        return -1;
    }
    swfallen::Taken tk; tk.uid = deadUid; tk.kind = swfallen::kUpRemove; tk.epoch = g_worldEpoch; tk.gen = gen; tk.sentMs = ::GetTickCount(); tk.tries = 1;
    tk.world = StoreWorldStamp(); tk.name = swfallen::FallenName(g_list[at]);   /* fold 2: its world; fold 1: the message line's name */
    for (size_t i = 0; i < g_taken.size(); ) { if (g_taken[i].uid == deadUid && g_taken[i].kind == swfallen::kUpRemove) g_taken.erase(g_taken.begin() + (long)i); else ++i; }
    g_taken.push_back(tk);
    g_removeAnswer.erase(deadUid);
    const bool named = g_list[at].unique != 0;
    g_list.erase(g_list.begin() + (long)at);   /* hidden until a TABLE drops it (TableApply) */
    ++g_removesSent;
    SW_RATELOG(s_rlRemoveLines, "[FALLEN] REMOVE of uid", (unsigned long long)(deadUid), SW_UIDKEY, "[FALLEN] REMOVE of uid " + N(deadUid) + std::string(named ? " (named)" : "") + " asked of the world server - the row is hidden until its list drops it (removesSent=" + N(g_removesSent) + ")");
    return 1;
}

int ResurrectRemoveAnswer(unsigned int deadUid)
{
    std::map<unsigned int, int>::iterator it = g_removeAnswer.find(deadUid);
    if (it == g_removeAnswer.end()) return 0;
    const int a = it->second;
    g_removeAnswer.erase(it);
    return a;
}

void ResurrectWorldTeardown()
{
    for (int i = 0; i < kRing; ++i) ::InterlockedExchange64(&g_ring[i], 0);
    g_list.clear(); g_table.clear(); g_pendWire.clear(); g_back.clear(); g_backHere.clear(); g_backRowOf.clear();
    g_reconWanted = true;
    g_unsaved.clear();   /* this world's bring-backs no finished save holds: the next load judges them (SettlePending) */
    g_pendWanted = true; g_pendWaiting = 0; g_pendSent.clear(); g_pendSaid.clear(); g_pendClaims.clear();
    ++g_worldEpoch;      /* g_taken, g_addWait and g_savedOwed stay: the world server has not answered them yet */
    g_tableGen = -1; g_askedGen = -1; g_tableSaid.clear();
    g_seen.clear();
    g_pending.clear();
    g_killDue.clear(); g_waitSaid.clear(); g_waitUids.clear(); g_waitSigLast = -1;   /* T-1578: this world's load rule (the rows' write numbers stay: the next load's overlay reads them) */
    OwnLookWorldTeardown();
}

// The placement counters for the REPORT line: allowed (and how many named their squadmate), refusals per reason, near characters
// whose enemy test did not read, and the snapshots' town (known / none / no town list).
static std::string BesideReport()
{
    std::string r = " besideAllowed=" + N(g_besideAllowed) + " besideNamed=" + N(g_besideNamed) + " besideRefused[";
    for (int i = 1; i < swfallen::kBesideCodes; ++i) r += std::string(i > 1 ? "," : "") + swfallen::BesideTag(i);
    r += "]=";
    for (int i = 1; i < swfallen::kBesideCodes; ++i) r += std::string(i > 1 ? "," : "") + N(g_besideRefused[i]);
    return r + " enemyUnknown=" + N(g_enemyUnknown) + " enemyUnable=" + N(g_enemyUnable) + " enemyListBad=" + N(g_enemyListBad) + " place[known,none,noList]=" + N(g_placeKnown) + "," + N(g_placeNone) + "," + N(g_placeNoList)
             + " killOther=" + N(g_killOther)
             + " camRoad[back,alive,noRow,squadFailed]=" + N(g_camBack) + "," + N(g_camAlive) + "," + N(g_camNoRow)
             + "," + N(g_camSquadFailed)
             + " camSpot[notLoaded,noGround,byBuilding,listUnread,noCamera]=" + N(g_camSpot[swtab::kSpotNotLoaded]) + "," + N(g_camSpot[swtab::kSpotNoGround])
             + "," + N(g_camSpot[swtab::kSpotByBuilding]) + "," + N(g_camSpot[swtab::kSpotListUnread])
             + "," + N(g_camSpot[swtab::kSpotNoCamera])
             + " camSquad[removed,kept,removeFault]=" + N(g_camSquadRemoved) + "," + N(g_camSquadKept) + "," + N(g_camSquadRemoveFault)
             + " charLimit[refused,unread]=" + N(g_atLimit) + "," + N(g_limitUnread)
             + " p163Lines=" + N(g_p163Lines);
}

// The fee counters for the REPORT line: the host options as this game holds them, bring-backs charged / free, the total taken,
// refusals (off, short money, money unread), prices not taken after the create, host-option sends, the last count and price, and
// the back rows of the last TABLE.
static std::string FeeReport()
{
    return " fee[on,amount,growth]=" + N(g_optOn) + "," + N(g_optAmount) + "," + swfee::GrowthName(g_optGrowth)
         + " feeCharged=" + N(g_feeCharged) + " feeTotal=" + N(g_feeTotal) + " feeFree=" + N(g_feeFree)
         + " feeRefused[off,short,moneyUnread,pendingFull,priceChanged]=" + N(g_feeRefusedOff) + "," + N(g_feeRefusedShort) + "," + N(g_feeMoneyUnread) + "," + N(g_feePendingFull) + "," + N(g_feePriceChanged)
         + " feeUnpaid=" + N(g_feeUnpaid) + " hostOptionsSent=" + N(g_feeOptionsSent)
         + " lastAlive[all,bySerial,byName]=" + N(g_feeLast.alive) + "," + N(g_feeLast.bySerial) + "," + N(g_feeLast.byName)
         + " lastPrice=" + N(g_feeLastPrice) + " backRows=" + N((long long)g_back.size());
}

std::string ResurrectReportLine()
{
    return "[FALLEN] REPORT noted=" + N(g_noted) + " ringFull=" + N(g_ringFull) + " notMine=" + N(g_notMine)
         + " snapshots=" + N(g_snaps) + " animals=" + N(g_snapAnimals) + " uniques=" + N(g_snapUniques)
         + " gone=" + N(g_snapGone) + " notOwnFaction=" + N(g_snapNotOwnFaction) + " noStats=" + N(g_snapNoStats)
         + " noLook=" + N(g_snapNoLook) + " adds=" + N(g_adds) + " addsNotSent=" + N(g_addsNotSent) + " tables=" + N(g_tables)
         + " tableMalformed=" + N(g_tableMalformed) + " asks=" + N(g_asks) + " list=" + N((long long)g_list.size())
         + " takesSent=" + N(g_takesSent) + " takesNotSent=" + N(g_takesNotSent) + " takesResent=" + N(g_takesResent)
         + " takenWaiting=" + N((long long)g_taken.size()) + " namedBack=" + N(g_backUniques) + " addsResent=" + N(g_addsResent)
         + " addsWaiting=" + N((long long)g_addWait.size()) + " addsDropped=" + N(g_addsDropped) + " aliveSent=" + N(g_aliveSent) + " aliveHeldByNote=" + N(g_aliveHeldByNote) + " fallenKilled=" + N(g_fallenKilled) + " fallenWaitUnknown=" + N(g_fallenWaitUnknown) + " fallenWaitingNow=" + N((long long)g_waitUids.size()) + " fallenKillFault=" + N(g_fallenKillFault) + " backOriginalHere=" + N(g_backOriginalHere)
         + " savedSent=" + N(g_savedSent) + " undoSent=" + N(g_undoSent) + " unsaved=" + N((long long)g_unsaved.size())
         + " savedOwed=" + N((long long)g_savedOwed.size()) + " pending=" + N((long long)g_pendWire.size()) + " settledLoads=" + N(g_reconRuns)
         + " pend[looks,waitingNow,waitsSaid,closedRecord,notSent]=" + N(g_pendLooks) + "," + N((long long)g_pendWaiting) + "," + N(g_pendWaits) + "," + N(g_pendClosed) + "," + N(g_pendNotSent)
         + " broughtBack=" + N(g_backs) + " refused=" + N(g_backRefused) + " recruitRoad=" + N(g_backRecruit)
         + " lookApplied=" + N(g_backLookApplied) + " lookFailed=" + N(g_backLookFailed) + " repeat=" + N(g_snapRepeat)
         + " blocked=" + N(g_snapBlocked) + " fault=" + N(g_snapFault)
         + " removes[sent,notSent,resent,done,givenUp,otherWorld]=" + N(g_removesSent) + "," + N(g_removesNotSent) + "," + N(g_removesResent) + "," + N(g_removesDone) + "," + N(g_removesGivenUp) + "," + N(g_removesOtherWorld)
         + " removeLine[shown,dropped,waiting]=" + N(g_removeSaid) + "," + N(g_removeSayDropped) + "," + N((long long)g_removeSay.size())
         + BesideReport() + FeeReport();
}

} // namespace coop

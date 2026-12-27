// doors.cpp - E45 (P8e / B8).  See doors.h for the engine facts and the design; build/read-doors.md
// (F632) is the read they come from and F633 is the observation they explain.
#include "doors.h"
#include "addresses.h"   /* P8h: kXxxRva below is filled from the address table, not hard-coded */
#include "items.h"          /* ObjectPositionKey, AreaVerdictForDoor, ObjectKeyDoorCounts - the P7n key builder and decision 40's holder rule, CALLED and not copied (lesson 11) */
#include "store.h"          /* B12 (decision 52): StoreQueueWrite - a door change refused for want of a notebook is journaled */
#include "../common/queuejournal.h"   /* B12: coopqueue::kQueueFamilyDoor */
#include "../common/keycap.h"   /* T-1401: who moved a door - per door, its first 10 changes, then one count a minute */
#include "store.h"          /* EngineWritesBlocked - the one predicate every engine write asks */
#include "net/session.h"    /* SendDoorState, SessionLinked */
#include "../common/doorsync.h"   /* P8n: the last-actor rule, the terminal-state test, the churn give-up and the first-sighting rule - PURE, and swept by src/coop-test/test_main.cpp */
#include "../common/doorrec.h"   /* a world door as one world-server record - its id, bytes and the write, lay and removal rules */
#include "coop_log.h"
#include "config.h"   /* RoleIsSingle - a single-player game has no world server to miss */
#include "hooks.h"   /* mig1: coop::AddHook (own MinHook) */
#include "zones.h"   /* T-160: NearestBuildingWhere - the `doortest nearest` lever */
#include "../common/dooronstop.h"   /* TEST-ONLY `dooronstop` */
#include "spawn.h"          /* T-1309: FindSpawnedUid - the unlock job's actor's uid (lock-free, any thread) */
#include "playerfaction.h"  /* T-1309: IsPlayerFaction, IsStandInFaction, StandInSlotOf - the actor's faction (any thread) */
#include "policy.h"         /* T-1309: PolicyTeammateSlot - a teammate's faction (any thread) */
#include "../common/wayout.h"   /* the locked doors that hold a character in (DoorsLockedIn) */
#include "../common/doorsense.h"   /* the door step's sensing-list guard: the site check, the stub and its REPORT part - PURE */
#include "game/GameWorld.h"   /* `doortest gone` (DEV): this game's loaded characters, activeCharacters() */
#include "worldgen.h"   /* `doortest gone` (DEV): ModRemovalNote, DestroyLocalObject - the mod's own removal of a person */
#include "../common/takeone.h"   /* T-1199 fold 1: cooptake1::RepeatSays - the per-door repeat line */
namespace coop { void* BuildTaskPiece(void* task); }   /* build.cpp (T-1704): the building a task's target hand names. ANY THREAD */
#include "game/Faction.h"   /* T-1309: Faction::getName - the actor's faction name */
#include "game/gamelayout.h"   /* T-1309: RootObjectBase_owner / RootObjectBase_shownName */
#include <Windows.h>
#include <intrin.h>
#include <cstring>
#include <cstdio>
#include <string>
#include <map>
#include <vector>

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
#include "../common/reportlog.h"   /* T-1623: the [DOOR] unlocked / open refused lines */
static swlogbudget::Gate s_rlDoorReplayWaitSaid;   /* [DOOR] outage queue */
static swlogbudget::Gate s_rlDoorsL3791;   /* [DOOR] a door */
static swlogbudget::Gate s_rlDoorsL3988;   /* [DOOR] an unlock job */
static swlogbudget::Gate s_rlDrBad;   /* [DOORREC] record */
static swlogbudget::Gate s_rlDrOrdStateLines;   /* [DOOR] record state door */
static swlogbudget::Gate s_rlDrStateApplied, s_rlDrStateOwed;   /* [DOOR] record state applied / owed (T-1546 e) */
static swlogbudget::Gate s_rlDrHealthLines, s_rlDrConfirmLines;   /* [DOORREC] written health only / confirmed (T-1546 e) */
static swlogbudget::Gate s_rlDrMarkStored;   /* [DOORREC] unheld change stored */

namespace coop {
void PcaAreaLeftOwe(int c);   /* build.cpp, any thread: area c owes its 'area left' clean-up (DoorsRecAreaLeft among it) the next time it is not loaded */
int BuildBuildingIsPlayers(void* building);   /* build.cpp: 1 = a player owns the building (its doors are its piece record's), -1 unreadable */
void BuildDoorEngineRoads(unsigned long long* hitRva, unsigned long long* repairRva);   /* build.cpp: the hooked door hit / repair step, 0 = not hooked */
int DoorWhoCurrent(uintptr_t retRva, char* out, int cap);   /* T-1401: who moves the door now (defined beside UnlockJobActorSide) */
void DoorUnlockSay(const char* key, long before, long after, long holderWord);   /* T-1623: the [DOOR] unlocked line - namespace coop, defined beside DoorChangeLine */

namespace {

/* ============================ THE ENGINE, ALL OF IT IN ONE BLOCK ============================
   Every RVA and every offset below is build/read-doors.md's, and every prologue was read out of
   build/bin/kenshi_x64.exe for THIS build rather than taken from a header (F530: header RVAs are
   wrong for this binary).  A prologue that does not match at install means the address is not the
   function this file believes it is, and the hook is REFUSED with a line that says so (F038). */
unsigned long long kDoorSenseReadRva = 0; static coop::AddrReg kDoorSenseReadRva_reg("DoorSenseHandRead", &kDoorSenseReadRva);   /* Steam_1.0.65 0x33D6D5, 1.0.68 0x33D735 - a patch site, not a function: the door helper's read of a sensed character (common/doorsense.h) */
unsigned long long kSetDoorOpenAmountRva = 0; static coop::AddrReg kSetDoorOpenAmountRva_reg("SetDoorOpenAmount", &kSetDoorOpenAmountRva);   /* P8h: the address table fills this. Steam_1.0.65 0x298CD0 */   /* the funnel: the only writer of +0x37C; node + physics + navmesh */
unsigned long long kOpenDoorRva = 0; static coop::AddrReg kOpenDoorRva_reg("OpenDoor", &kOpenDoorRva);   /* P8h: the address table fills this. Steam_1.0.65 0x297000 */   /* state = OPENING if CLOSED; 6 callers; no lock check */
unsigned long long kCloseDoorRva = 0; static coop::AddrReg kCloseDoorRva_reg("CloseDoor", &kCloseDoorRva);   /* P8h: the address table fills this. Steam_1.0.65 0x298C10 */   /* state = CLOSING if OPEN and not broken; 4 callers */
unsigned long long kSetDoorStateRva = 0; static coop::AddrReg kSetDoorStateRva_reg("SetDoorState", &kSetDoorStateRva);   /* P8h: the address table fills this. Steam_1.0.65 0x298FC0 */   /* THE SETTER: +0x380 = s, then setDoorOpenAmount((float)(s==OPEN), false) */
/* setupPhysicalUT 0x29CC50 forces a finished GATE to OPEN and then calls the funnel.  The call is at
   0x29D1CD, so the RETURN ADDRESS the funnel sees for the forced open is 0x29D1D2 (Confirmed from
   the shipped exe: the bytes at 0x29D198 are the isGate call, the build-state test,
   MOV [rbx+0x380],r14d and an E8 to the funnel's incremental-link thunk 0x481DA).  The function's
   other two calls into the funnel return to 0x29CCCD and 0x29D1EF. */
/* THE LOCK CALLS (Confirmed from the 1.0.65 bytes; doorsync.h names what each one does).  lockButton is
   hooked (the player's press) and called only by the doortest lever, never by the applier - its sound is
   posted on the fixed object 0x6E and heard everywhere.  Its DataPanelLine argument is never read - its body
   overwrites RDX before any read of it - so it is called with 0.  lockDoor and unlockDoor dereference DoorStuff+0x370 (the DoorLock) with no test, so
   they are called only on a door whose DoorLock pointer was read as non-zero. */
unsigned long long kLockDoorRva = 0; static coop::AddrReg kLockDoorRva_reg("LockDoor", &kLockDoorRva);   /* Steam_1.0.65 0x2969B0: locked = 1 if CLOSED and settled; wantsToLock = 1.  2 callers: its thunk and DoorStuff::update's re-lock when a closing door lands */
unsigned long long kUnlockDoorRva = 0; static coop::AddrReg kUnlockDoorRva_reg("UnlockDoor", &kUnlockDoorRva);   /* Steam_1.0.65 0x569940: locked = 0, gate code recomputed.  No caller in the image */
unsigned long long kUpdateGateCodeRva = 0; static coop::AddrReg kUpdateGateCodeRva_reg("UpdateGateCodeState", &kUpdateGateCodeRva);   /* Steam_1.0.65 0x297250: the door's gate code recomputed (the route-finding's view of its lock).  lockButton calls it after its lock; unlockDoor ends in it */
unsigned long long kLockButtonRva = 0; static coop::AddrReg kLockButtonRva_reg("LockButton", &kLockButtonRva);   /* Steam_1.0.65 0x5465D0: the player's lock button - sound, wantsToLock flipped, the lock follows it */
static unsigned long long kSetupForcedOpenRet = 0; static coop::AddrReg kSetupForcedOpenRet_reg("SetupForcedOpenRet", &kSetupForcedOpenRet);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x29D1D2 */
static unsigned long long kSetupOpenAmountRet = 0; static coop::AddrReg kSetupOpenAmountRet_reg("SetupOpenAmountRet", &kSetupOpenAmountRet);   /* physics setup's second open-amount write (open amount = 1 if the state is open, else 0), just after the forced open. Steam_1.0.65 0x29D1EF */
static unsigned long long kDoorInitialStateRet = 0; static coop::AddrReg kDoorInitialStateRet_reg("DoorInitialStateRet", &kDoorInitialStateRet);   /* a building's "initial door state" pass: its door loop ends each door with SetDoorState(door, 0). Steam_1.0.65 0x5529EE */
static unsigned long long kDoorLoadFromSaveRet = 0; static coop::AddrReg kDoorLoadFromSaveRet_reg("DoorLoadFromSaveRet", &kDoorLoadFromSaveRet);   /* DoorStuff::_loadFromSerialise: the saved state written, then its open amount. Steam_1.0.65 0x2A07ED */

const size_t kDoorState   = 0x380;   /* int  DoorState */
const size_t kDoorOpenAmt = 0x37C;   /* float 0.0 shut .. 1.0 open */
const size_t kDoorLockPtr = 0x370;   /* DoorLock* */
const size_t kDoorWants   = 0x384;   /* bool wantsToLock */
const size_t kDoorBroken  = 0x3EC;   /* bool _isBroken */
const size_t kLockLocked  = 0x20;    /* DoorLock::locked */
const size_t kDoorRecLockLevel = 0x00, kDoorRecLockBroken = 0x21;   /* the DoorLock's level (0..100) and its broken flag */
const size_t kVtGetPos    = 0x40;    /* RootObjectBase::getPosition - slot 8, three 4-byte copies out of +0x48 */
const size_t kVtIsGate    = 0x3D8;   /* Building::isGate  -> GatewayBuilding* or 0 */
/* THE DOOR'S OWN BUILDING, AS A PLAIN FIELD.  DoorStuff::isGate's whole body is
   `mov rcx,[rcx+0x368]; mov rax,[rcx]; jmp [rax+0x3D8]` (the bytes are quoted at DoorGatePod below),
   so +0x368 is the parent Building a door hangs on: a gate's door names its GatewayBuilding, a house
   door names its house.  Read, not Confirmed - and it is used for ONE thing only, as a second
   candidate for the active-zone walk test, where a wrong pointer can only fail to match. */
const size_t kDoorParent  = 0x368;
/* THE PARENT'S DOOR ARRAY - the other half of +0x368, and the only building -> door route this tree
   has.  `lektor<Building*> doors` at Building+0x1B8 is an empty allocator base, then count, maxSize
   and the element pointer.  Confirmed in the decompile by three independent walkers: Building::getDoor
   0xF7040 (count at +0x1C0, elements at +0x1C8), Building::hasAnOpenDoor 0x548F10 (the same loop,
   stride 8) and Building::destroyDoors 0x547DA0, which empties the count AND nulls each door's +0x368
   - that last one is what makes the parent round trip in DoorResolveByKey a real test.  The element
   type is Building* and the engine converts it with the virtual +0x3C8; THIS ROAD NEVER MAKES THAT
   CALL - it treats an element as a candidate door and proves it with DoorPlausible and DoorReadPod. */
const size_t kBldDoorsCount = 0x1C0;   /* uint32 count */
const size_t kBldDoorsStuff = 0x1C8;   /* Building** stuff, stride 8 */
/* AN ABSURDITY CLAMP, NOT A BUDGET.  lektor push_back (0xDA030) REALLOCATES the element pointer when
   the array grows, so a count read off an array that is growing can be anything at all; a building
   claiming more doors than this is refused whole rather than read. */
const int kDoorArrayMax = 256;

const unsigned char kPrologueFunnel[8]    = { 0x40, 0x56, 0x41, 0x55, 0x41, 0x56, 0x48, 0x83 };
const unsigned char kPrologueOpenDoor[8]  = { 0x48, 0x83, 0xEC, 0x48, 0x83, 0xB9, 0x80, 0x03 };
const unsigned char kPrologueCloseDoor[8] = { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8B };
const unsigned char kPrologueSetState[8]  = { 0x33, 0xC0, 0x83, 0xFA, 0x01, 0x89, 0x91, 0x80 };
const unsigned char kPrologueLockDoor[8]   = { 0x83, 0xB9, 0x80, 0x03, 0x00, 0x00, 0x00, 0x75 };
const unsigned char kPrologueUnlockDoor[8] = { 0x48, 0x8B, 0x81, 0x70, 0x03, 0x00, 0x00, 0xC6 };
const unsigned char kPrologueLockButton[8] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83 };
const unsigned char kPrologueUpdateGateCode[9] = { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9 };

typedef void          (*SetDoorOpenAmountFn)(void* door, float amount, unsigned char force);
typedef unsigned char (*OpenCloseDoorFn)(void* door);
typedef void          (*SetDoorStateFn)(void* door, int state);
typedef void*         (*GetPositionFn)(void* obj, float* out);
typedef void*         (*IsGateFn)(void* obj);
typedef void          (*LockDoorFn)(void* door);
typedef void          (*LockButtonFn)(void* door, void* panelLine);

SetDoorOpenAmountFn orig_setDoorOpenAmount = 0;
OpenCloseDoorFn     orig_openDoor = 0;
OpenCloseDoorFn     orig_closeDoor = 0;
SetDoorStateFn      g_setDoorState = 0;   /* CALLED, never hooked - the applier */
LockDoorFn          orig_lockDoor = 0;
LockButtonFn        orig_lockButton = 0;
/* THE ENGINE ENTRY POINTS THE APPLIER CALLS (g_lockButton: the doortest lever only), each set only when its
   prologue matched at install.  They
   are the ENTRIES and not the trampolines, so a call goes through this file's own detour exactly as an
   engine caller's would, and the row records what the call did (as this game's own write). */
OpenCloseDoorFn     g_playOpen = 0;
OpenCloseDoorFn     g_playClose = 0;
LockDoorFn          g_lockDoor = 0;
LockDoorFn          g_unlockDoor = 0;
LockButtonFn        g_lockButton = 0;
LockDoorFn          g_updateGateCode = 0;   /* updateGateCodeState, after each lock-making step of the applier */
uintptr_t           g_base = 0;

bool  g_on = true;
int   g_hooked = 0;            /* how many of the five detours armed */
int   g_setterOk = 0;          /* the applier's prologue matched */
DWORD g_mainThread = 0;

/* ============================ THE COUNTERS ============================
   Every early return has one and no two events share a number (lesson 1 / lesson 12). */
long long g_doorPublished = 0;               /* DOOR_STATE messages this game put on the wire */
long long g_doorApplied = 0;                 /* engine writes made from the holder's state - THE TOTAL; the three below are SPANS inside it */
long long g_doorAppliedOnArrival = 0;        /*   ... the first time this game hears about a door and disagrees */
long long g_doorReapplyAfterForcedOpen = 0;  /*   ... setupPhysicalUT forced this game's gate open under a holder that says shut */
long long g_doorRevertedNotHolder = 0;       /*   ... RETIRED by P8n and ABSENT from the readout (F172): under the last-actor rule the applier never reverts an engine writer, so this span cannot fire.  The declaration stays as the obituary the next reader of the readout needs. */
long long g_doorKeyUnbuildable = 0;          /* a change was seen and the door could not be NAMED - items.cpp splits the builder's five reasons apart */
long long g_doorSeenChanges = 0;             /* state CHANGES seen at the funnel or at openDoor/closeDoor */
long long g_doorSuppressedSameState = 0;     /* funnel calls that were not a change (the ramp calls it every frame) */
long long g_doorRowsOverflow = 0;            /* a door was seen and the registry was full */
long long g_doorHeldOverflow = 0;            /* a holder state arrived and the table was full */
long long g_doorOutOverflow = 0;             /* a change could not be queued for the sender */
long long g_doorReadFault = 0;               /* a guarded read of a door faulted */
long long g_doorRetUnreadable = 0;           /* _ReturnAddress landed outside the game image */
long long g_doorLinesSuppressed = 0;         /* P060 lines over the budget */
long long g_doorPublishNotHolder = 0;        /* a local change on a door this game does not hold - not published */
long long g_doorPublishNoLink = 0;           /* a change with no session link to send it on */
long long g_doorApplyNoSetter = 0;           /* an arriving state could not be applied: setDoorState's prologue did not match at install */
long long g_doorApplyBlocked = 0;            /* EngineWritesBlocked() at the drain - nothing is written and the next tick tries again */
long long g_doorApplyUnresolved = 0;         /* a holder state whose key names no door this game has seen */
long long g_doorApplyIneffective = 0;        /* the write was made and the state did not change (lesson 14) */
long long g_doorGaveUp = 0;                  /* three ineffective corrections on one door - stopped trying */
/* ---- T-160: THE PLAYED SWING AND THE APPLIED LOCK ---- */
long long g_doorPlayStarted = 0;             /* applies made by openDoor / closeDoor (a SPAN of doorApplied) */
long long g_doorBrokenKept = 0;              /* words to close a broken door not applied: it keeps its own state (DoorBrokenKeeps) */
long long g_doorRecBrokenOpened = 0;         /* broken doors the record's apply found closed and opened */
long long g_doorRecBreak = 0, g_doorRecMend = 0, g_doorRecLevel = 0, g_doorRecLockBroken = 0, g_doorRecHealth = 0;   /* the record's apply, per value written */
long long g_doorRecMendReArmed = 0;          /* doors the record mended whose row takes the holder's word again (DoorsRecApply) */
long long g_doorSnapped = 0;                 /* applies made by setDoorState (the other SPAN): played + snapped = doorApplied */
long long g_doorAppliedRecord = 0;           /* engine writes made from a door's laid world-server record (a SPAN of doorApplied) */
/* T-1429 s4 (owner 1788): every door's open / shut state is in its world-server record - the record's state applied on a lay (every
   door / an ordinary one), the writes that carried an ordinary door's state, and the two record-state lines' session caps */
long long g_drStateApplied = 0, g_drOrdStateApplied = 0, g_drOrdStateWrites = 0;
volatile LONG g_drStateApplyLines = 0, g_drOrdStateLines = 0;
long long g_drStateLinesSuppressed = 0;
long long g_drStateOwedWritten = 0, g_drStateOwedNone = 0, g_drStateOwedLost = 0;   /* review fold 2: owed state writes at an area's leave: written / nothing to write / not writable here (counted, lined) */
long long g_drStatePaced = 0, g_drStateHeldLive = 0, g_drStateNotReal = 0;   /* review S2: state-only writes made to wait; S1: arrival lays that kept the live word; B1: lays of an older build's record that left an ordinary door's state */
/* the engine's door state as a word (doorsync.h: 0 closed, 1 open, 2 opening, 3 closing) */
const char* DrStateWord(int s) { return s == 0 ? "shut" : (s == 1 ? "open" : (s == 2 ? "opening" : (s == 3 ? "closing" : "unknown"))); }
long long g_doorPlayRefused = 0;             /* openDoor / closeDoor left the door unmoved - snapped instead */
long long g_doorPlayLanded = 0;              /* played swings that reached the holder's state */
long long g_doorPlayInterrupted = 0;         /* played swings another writer moved before they landed */
long long g_doorPlayOverdue = 0;             /* played swings not landed inside kDoorPlayLandMs - finished with a snap */
long long g_doorPlayFrames = 0;              /* funnel changes that were a played swing's own frames - never reported */
long long g_doorRelockOurs = 0;              /* the engine's re-lock at the landing of a swing this game played - its own write */
volatile LONGLONG g_doorOwnOnlyRefused = 0;   /* T-1199 (owner 1480): opens of another non-teammate player's locked door refused under Owner only */
volatile LONGLONG g_doorOwnOnlyLockPress = 0;   /* this game's presses of such a door's lock button not run (detour_lockButton) */
/* T-1199 fold 4: what a refused AI open did to the opener's task (DoorTaskEndPod): ended = the end flag set (the order's one refusal),
   again = a second refusal of the same order before the task system's cancel, done = the action had already reported the task done,
   noTask = the task could not be read (refused as before, the action keeps trying). The panel's opens have no task and are none of these. */
volatile LONGLONG g_doorOwnOnlyTaskEnded = 0, g_doorOwnOnlyTaskAgain = 0, g_doorOwnOnlyTaskDone = 0, g_doorOwnOnlyNoTask = 0;
long long g_doorLockApplied = 0;             /* visits that brought this game's lock word to the holder's */
long long g_doorLockLocks = 0, g_doorLockUnlocks = 0;   /* lockDoor / unlockDoor calls the applier made */
long long g_doorLockWantsCleared = 0;        /* the applier's direct write wantsToLock = 0, as lockButton writes it */
long long g_doorLockSetLocked = 0;           /* the applier's direct write DoorLock::locked = 1, as the NPC lock action 0x337630 writes it */
long long g_doorLockIneffective = 0;         /* a lock write that left the lock word unchanged */
long long g_doorLockGaveUp = 0;              /* rows that stopped being lock-corrected after kDoorLockGiveUpN ineffective visits */
long long g_doorLockNoLockObject = 0;        /* lock disagreements on a door with no DoorLock - once per event */
long long g_doorLockNoCall = 0;              /* lock disagreements needing lockDoor / unlockDoor whose prologue did not match - once per event */
long long g_doorLockUnseenLocal = 0;         /* a live lock word no detour saw and this game did not write - its own world's, reported or adopted */
long long g_doorPlayLandReported = 0;        /* played swings that landed with a change of this game's own inside them - reported at the landing */
long long g_doorRowRecycled = 0;             /* a registry row whose key no longer rebuilds - freed, never written */
long long g_doorMsgMalformed = 0;
long long g_doorOffThread = 0;               /* funnel calls that were not on the main thread */
long long g_doorSelfWrite = 0;               /* the funnel firing because OUR OWN applier called setDoorState */
/* ---- review-p8e C-1: THE ENGINE'S OWN ACTIVE-ZONE WALK, AND WHAT IT REFUSES ---- */
long long g_doorDroppedInactive = 0;         /* rows the engine's active-zone walk no longer lists - dropped BEFORE any call through them */
long long g_doorActiveViaDoor = 0;           /* the walk test passed on the DOOR object itself */
long long g_doorActiveViaOwner = 0;          /* ... on the door's parent building (a gate's GatewayBuilding, or the house) */
long long g_doorZoneDeactivations = 0;       /* ZoneMapContent::deactivate fan-outs this registry saw, any thread */
long long g_doorPurgeSweeps = 0;             /* main-thread sweeps that ran because of one */
/* ---- P8n: THE LAST-ACTOR RULE, AND WHAT IT REPLACED ----
   Every one of these exists because build/read-door-churn.md could not answer a question with the
   counters that were there.  doorRevertedNotHolder is RETIRED: under the last-actor rule the applier
   never reverts an engine writer, so that span can no longer fire and a counter that cannot fire is
   a silent zero (F172).  Its slot on the verdict line is taken by appliedHolderWord. */
long long g_doorAppliedHolderWord = 0;       /* ... a state the HOLDER published arrived and this game followed it */
long long g_doorActorReported = 0;           /* engine-originated changes SENT to the holder as an actor report */
long long g_doorActorReceived = 0;           /* actor reports that arrived here */
long long g_doorAdopted = 0;                 /* ... that this game, as the holder, adopted and republished */
long long g_doorAdoptedLocal = 0;            /* this game, as the holder, adopted its OWN actor's change */
long long g_doorActorIgnoredNotHolder = 0;   /* ... an actor report for a door this game does not hold */
long long g_doorActorUnnameable = 0;         /* ... an actor report whose key names no door here */
long long g_doorActorSuperseded = 0;         /* ... an actor report replaced by a newer one before a tick could consume it */
long long g_doorLastActorKept = 0;           /* the applier declined to revert: an engine actor moved this door */
long long g_doorMidSwingSkipped = 0;         /* the door was OPENING or CLOSING - left alone, re-checked next tick */
long long g_doorUndone = 0;                  /* corrections a NON-self writer reversed before the next agreement */
long long g_doorGaveUpChurn = 0;             /* rows that stopped being corrected because of that churn */
long long g_doorPublishDroppedInactive = 0;  /* a SPAN inside droppedInactive: the drain's drop, which also loses the queued publish */
long long g_doorRowsForgotten = 0;          /* P15 fold 1: rows dropped by DoorsForgetOwner - a setDestroyed flip on their building was about to run */
long long g_doorOwnerRouteRefused = 0;      /* P15 fold 1: the owner is still active but its door array no longer lists the row's door - the owner route refused */
long long g_doorFirstSighting = 0;           /* a row registering with was = -1 - NOT a local writer */
/* ---- P8n-b: WHAT review-p8n's TEN FINDINGS COST IN NUMBERS.  Every one of these exists because a
   path that used to book nothing now books something, and a counter that cannot fire is a silent
   zero (F172). ---- */
long long g_doorActorRowUnusable = 0;        /* ... an actor report resolved without adoption: no applier, the row had given up, or its read faulted */
long long g_doorChurnReArmed = 0;            /* rows that gave up on churn and were re-armed by 30 s of continuous agreement */
long long g_doorHolderWordRefusedOwnKey = 0; /* a HOLDER publish refused because THIS game holds that door's patch of map */
long long g_doorOriginUnknown = 0;           /* MSG_DOOR_STATE whose trailing origin byte was neither 0 nor 1 - ignored whole */
long long g_doorReportRetried = 0;           /* actor reports re-queued because the holder's word had not landed */
long long g_doorReportAbandoned = 0;         /* ... and reports dropped when the fifteen-second bound expired */
long long g_doorReportNoHolder = 0;          /* an actor report sent while THIS game's area picture named nobody for the door */
/* ---- P8n-c: WHAT review-p8n-b's SEVEN FINDINGS COST IN NUMBERS.  Every path that stores or drops a
   holder's word, or declines to re-open an abandoned report, now books something (F172). ---- */
long long g_doorReportSuppressedAbandoned = 0;    /* M-1: a report verdict on a row whose report was already abandoned - no new episode */
long long g_doorReportDroppedTeardown = 0;        /* reports still pending when the world was torn down and the registry cleared */
/* ---- P8o (T236g, 2026-09-18): THE KEY THE HOLDER COULD NOT NAME, RESOLVED THROUGH THE PARENT
   BUILDING.  asked == found + missedNoBuilding + missedNoDoor + refusedChecks,
   exactly: every exit of DoorResolveByKey books ONE of them and returns.  gateMultiLeaf, recycledRow
   and deferred are SIDE COUNTS and not outcomes - the first two happen inside a resolve that went on to
   answer, and a DEFERRED row was never asked (asked is not incremented for it), so none of the three
   belongs in the identity.  P8o-b (review-p8o M-1) RETIRED refusedTeardown: the apply loop this is
   reached from has already returned on EngineWritesBlocked(), so it could never fire, and F172 says a
   span that cannot fire is retired from the line rather than printed as zero. ---- */
long long g_doorResolveAsked = 0;              /* an actor report for a key no row answers, and the walk was asked */
long long g_doorResolveFound = 0;              /* ... a live door was named and a row was made for it */
long long g_doorResolveMissedNoBuilding = 0;   /* the walk listed no building at all, or no gateway building with that key */
long long g_doorResolveMissedNoDoor = 0;       /* buildings were read and none of their doors rebuilt this key */
long long g_doorResolveRefusedChecks = 0;      /* a candidate door was refused by a check, or the row table was full, and nothing matched */
long long g_doorResolveGateMultiLeaf = 0;      /* a gate key was answered doors[0] of a gateway with more than one leaf - ambiguous */
long long g_doorResolveRecycledRow = 0;        /* RowFor answered a row whose key was a door that used to live at this address - dropped and remade */
long long g_doorResolveDeferred = 0;           /* a second key needed a resolve on the same tick and was left pending for a later one */
long long g_doorHolderWordStoredLoading = 0;      /* M-2: a holder word STORED because this game's area picture had not settled */
long long g_doorHolderWordStoredUnanswerable = 0; /* L-4: ... and stored because the holder question could not be asked at all */
long g_doorWorstUndone = 0;
char g_doorWorstKey[64] = { 0 };
volatile LONG g_doorPurgePending = 0;
/* P8n-b (review-p8n L-9): g_doorLines is RETIRED and ABSENT - it was incremented on every P060 line
   and read by nothing at all, so it was never a measurement of anything.  The number that matters is
   what the budget REFUSED (p060Suppressed), and that one is printed.  Its obituary stays here for the
   next reader of the readout (F172).  Note also that the per-key budget r->lines is reset when a row
   is re-created, so a door whose zone unloads and reloads gets a fresh twenty lines. */
volatile LONG g_doorWorstScanPending = 0;    /* P8n-b (L-7): the funnel asks; the MAIN TICK writes the worst key */
swlogbudget::Gate g_qDoorGiveUp;             /* the churn give-up line: about 5 a minute per door */
/* P8n-c (review-p8n-b L-5): THE REFUSAL LINE IS PER ROW, WHICH IS WHAT THE DOCS ALREADY CLAIMED.
   g_doorRefusedOwnKeyLogged was ONE global latch, so the first refused door in the run silenced the
   line for every other door - and the docs said "logged once per run BY KEY".  The latch is now
   r->refusedLogged, and the total is bounded by this budget so many refusing rows cannot flood. */
volatile LONG g_doorRefusedOwnKeyLines = 0;
/* P8n-c (review-p8n-b L-7): ONE THREAD AT A TIME INSIDE DebugLog ON THIS ROAD.  A per-row latch and a
   global budget both let two threads giving up on two DIFFERENT rows pass together and interleave
   inside DebugLog, which is not thread-safe.  This is claimed by compare-exchange around the CALL. */
volatile LONG g_doorLogInFlight = 0;
/* P8n-c (review-p8n-b M-3): 1 = some row is given up on churn, so the once-a-second re-arm sweep has
   work.  The sweep clears it on a pass that finds none, so the idle cost is one interlocked read. */
volatile LONG g_doorChurnWatch = 0;
volatile LONG g_doorLockSweepPending = 0;    /* some row's lockSweep is set (detour_closeDoor); DoorsTick takes it */
volatile LONG g_dirty = 0;                   /* the tick's whole pre-check: nothing to do while this is 0 */
volatile LONG g_gen = 0;                     /* this game's monotonic publish generation */
/* What a (re)loading game's doors cost and get, printed on the reload[...] report line:
   firstSightingKept - a door seen for the first time: this game's load, not published (its record is laid instead);
   loadWriteKept - a known door written by an engine load-time writer: this game's load, not published;
   genForgotten - held newest-wins records forgotten because their publisher entered the world;
   genRefused - door messages refused as not newer than the record kept for their publisher (DoorGenStale);
   giveUpReArmed - rows given up on ineffective corrections, tried again on a new accepted word;
   heldEvicted - held-table entries taken for a new key while the table was full. */
long long g_doorFirstSightingKept = 0, g_doorGenForgotten = 0;
long long g_doorGiveUpReArmed = 0, g_doorHeldEvicted = 0;
long long g_doorGenRefused = 0;
long long g_doorLoadWriteKept = 0;
/* A holder word on this game, on the reload line as word[...]: storedNoRow - a word stored for a door with no row here;
   droppedWithRow - a row whose door has a stored word, dropped by the active-zone check; reFindAsked / reFound / reFindMissed - such
   a word's door looked up again through its building when the word was next due, and whether it was found; linesSuppressed - the
   holder-word lines past their key's own budget or the session total (DoorWordLine). */
long long g_doorWordStoredNoRow = 0, g_doorWordDroppedWithRow = 0;
long long g_doorWordReFindAsked = 0, g_doorWordReFound = 0, g_doorWordReFindMissed = 0, g_doorWordLinesSuppressed = 0;
volatile LONG g_doorWordLines = 0;
unsigned long g_doorHeldStamp = 0;           /* the held table's use counter (DoorHeldRow::lastUse) */
/* B12-a / B12 (decision 52): THE DOOR ROAD'S OWN NO-NOTEBOOK NUMBERS, which did not exist before this
   build - the verdict was collapsed into "nobody holds it" and an actor report went out anyway.
   queued is a change written into the outage journal; payloadRefused is one the journal would not take, and
   is the number that says a door change was lost. said is 1 once the text below has been printed.
   B12-c (review-b12 H-2): they are booked at the R4 REFUSAL - the moment the area gate answers "past the
   grace with no notebook" - and NOT in place of the drain's answer. A session-link actor report is not a
   durable write and keeps flowing with or without a notebook (decision 47); what is journaled is the
   holder's own state write, re-published with a fresh generation when the notebook returns. */
long long g_doorQueuedNoNotebook = 0, g_doorQueuePayloadRefused = 0;
long long g_doorNoNotebookSaid = 0;
/* OUR OWN APPLY RE-ENTERS THE FUNNEL, and it must not be mistaken for the world moving a door.
   setDoorState tail-jumps into setDoorOpenAmount, so every correction we make rings our own detour.
   Without this flag the applier would (a) queue its own write for publication, and (b) mark the row
   as locally written, which is the term the three apply reasons are told apart by - so the number
   for "this game had never heard about this door" could never be reached and would read 0 forever
   (F172: a counter that cannot fire is a silent zero).  Set on the MAIN thread around the setter
   only; a worker inside the funnel at the same instant reads it as set, which costs at worst one
   attributed write and never a wrong engine action. */
volatile LONG g_applying = 0;
/* THE DOOR WHOSE PLAYED CLOSE HAS JUST LANDED.  DoorStuff::update 0x298FF0 writes CLOSED through the
   funnel and then, in the same call, calls lockDoor when wantsToLock is set (the call at 0x2990A4, after
   the funnel call at 0x29905F - Confirmed from the 1.0.65 bytes).  That re-lock is part of the close this
   game played, not something its world did, so the lockDoor detour takes it as this game's own write
   when it names this door.  Main thread only; DoorsTick clears it, so it never outlives the frame. */
void* volatile g_playLandedDoor = 0;
/* THE UNPAUSED CLOCK the landing bound of a played swing is measured on (coopdoor::DoorPlayOverdue).  The
   engine's door update does not move a door while the pause byte is set, so DoorsTick adds a frame's time
   only while it is clear.  One frame adds at most kDoorClockStepCapMs, so a load hitch is not counted as a
   swing's time either.  Written on the main thread only. */
unsigned long long kDoorPauseByteRva = 0; static coop::AddrReg kDoorPauseByteRva_reg("PauseByte", &kDoorPauseByteRva);   /* Steam_1.0.65 0x2133969 (the same row store.cpp reads) */
volatile long g_doorUnpausedMs = 0;
unsigned long g_doorClockLastMs = 0;
const unsigned long kDoorClockStepCapMs = 1000;

/* ============================ THE REGISTRY ============================
   A door this game has SEEN through the funnel.  Fixed arrays, claimed with interlocked writes: the
   funnel runs on a thread build/read-doors.md 7.5 could not name, so the discipline is worldgen.cpp's
   - no allocation, no CRT formatting outside a fixed buffer, nothing that can block.
   WHY THE FUNNEL POPULATES IT: setupPhysicalUT calls the funnel UNCONDITIONALLY for every door whose
   physics body is created (the call at 0x29D1EA), so a door this game's own engine has set up is in
   this table from that moment on.
   P8o (T236g) CORRECTS THE REST OF WHAT STOOD HERE.  It said an arriving key could therefore be
   resolved without a building walk, and that is false: the purge sweep FREES the row of a door whose
   zone deactivated, so a door that still exists can have no row at all - 24 actor reports for one
   such door were booked unnameable and dropped.  A key with no row is now resolved through the
   parent building's door array (DoorResolveByKey below).  The funnel is still what CREATES rows; the
   walk is the fallback, asked only for a key somebody has actually reported. */
const int kDoorKeyCap  = 64;
const int kDoorRows    = 256;
const int kDoorHeldCap = 256;
/* AS WIDE AS THE REGISTRY: room for a queued change of every registered door at once.  An overflow is
   still counted (overflow[out]). */
const int kDoorOutCap  = 256;

struct DoorRow
{
    void* door;                 /* claimed with InterlockedCompareExchangePointer; 0 = free */
    /* THE BUILDING THIS DOOR HANGS ON, recorded at row creation - when the pointer was handed to us
       by the engine and was live by construction - and NEVER re-read afterwards.  It is the second
       candidate for the active-zone walk test; see DoorRowStillActive. */
    void* owner;
    volatile long ready;        /* 1 = the key is written and the row may be read */
    char key[kDoorKeyCap];
    volatile long state;        /* the state we last saw (0..3), -1 unknown */
    volatile long locked;
    volatile long gate;
    volatile long forcedOpen;   /* setupPhysicalUT forced this door open since the last correction */
    volatile long localWrite;   /* something OTHER than our own applier moved this door since the last correction */
    volatile long ineffective;  /* consecutive corrections that did not take */
    volatile long gaveUp;
    /* ---- P8n ---- */
    volatile long corrected;    /* our applier wrote this door and no agreement has been reached since */
    volatile long undone;       /* undone corrections inside the current five-second window */
    volatile long undoneTotal;  /* ... and the count that is never reset, which is what worstChurn reports */
    volatile long churnFirstMs; /* when that window opened (GetTickCount, wraps harmlessly - the maths is unsigned) */
    volatile long gaveUpChurn;  /* this row now follows the last actor and this game stops correcting it */
    volatile long holderWord;   /* a state the HOLDER published arrived for this key since the last agreement */
    volatile long applies;      /* engine writes this game has made on this door */
    volatile long src;          /* who last moved it here: 0 self (own world), 1 holder (our applier), 2 actor */
    volatile long lastChangeMs;
    volatile long lastRet;      /* the return address of the last non-self writer - who it was, by number */
    volatile long lines;        /* P060 lines spent on THIS key (the budget is per key, not global) */
    /* ---- P8n-b ---- */
    volatile long churnAgreeing;  /* the re-arm clock is running on this row */
    volatile long churnAgreeMs;   /* ... and this is when the agreement started */
    volatile long churnLogged;    /* the give-up line for this row has been claimed (interlocked, L-7) */
    volatile long reportPending;  /* an actor report for this row is out and the holder's word has not landed */
    volatile long reportFirstMs;  /* when that report was first made - the abandon bound measures from here */
    volatile long reportLastMs;   /* ... and when it was last queued - the retry period measures from here */
    /* ---- P8n-c ---- */
    volatile long reportAbandoned;/* M-1: the fifteen-second bound expired and this door has not AGREED since */
    volatile long refusedLogged;  /* L-5: the own-key refusal line for THIS row has been spent */
    /* ---- T-160 ---- */
    volatile long playTarget;     /* the terminal state a swing this game played is heading for, -1 none */
    volatile long playStartMs;    /* when that swing was started - the landing bound measures from here */
    volatile long lockIneffective;/* consecutive lock visits that did not move the lock word */
    volatile long lockGaveUp;     /* this row is not lock-corrected until the two games agree about its lock */
    volatile long lockStuck;      /* this lock disagreement could not be applied and has been counted - once per event */
    volatile long lockSweep;      /* a close that did nothing on this door: the next tick compares its lock word */
    /* ---- the door's world-server record ---- */
    volatile long recLaid;        /* its record was laid on this door (or seeded from it, or its own is shown) since the row was made */
    volatile long recDirty;       /* the engine's hit or a repair flipped this door's broken flag: the next tick writes its record */
    volatile long recChange;      /* a stored fact was written straight into this door (its lock level): the next tick writes or holds it as a change */
    volatile long recHeld;        /* a change of this door was held before its record was laid: the lay writes the facts it moved (recHeldMask) */
    volatile long recOwn;         /* laid showing its own (no record; another game or nobody held the area): seeded if this game takes it */
    volatile long recWait;        /* its lay waits: 1 for a stored record or this game's seed's confirmation (the arrival lays it again), 2 for
                                     the holder answer (the area map's next change or the area picture settling lays it again) */
    volatile long recLines;       /* record lines spent on this door (DrLine's per-door budget) */
    volatile long recHeldMask;    /* the stored facts (doorrec kDrCh* bits) the held changes moved: the lay takes only these from the door */
    long recBaseHave;             /* MAIN THREAD: recBase* are the door's stored facts before any held change (taken while it is not laid) */
    long recBaseState, recBaseLock, recBaseBroken, recBaseHasLock, recBaseLevel, recBaseLockBroken;
    float recBaseHardness;
    volatile long recGone;        /* T-1082 review LOW 3: its piece was dismantled and its record's removal queued - never written, seeded or laid again */
    volatile long recHealthNew;   /* T-1333 fold 3: this laid door changed (a hit's or a repair's health, a break) after its record and the change is
                                     not written yet (held, or its send failed): a lay of this game's own record keeps the door's health */
    volatile long recHealthDirty; /* T-1333 fold 4 (review MED 1): a health-only change noted (DoorsRecNoteHealthChanged), written by the door tick
                                     once its pace allows (doorrec kDrHealthPaceMs) */
    unsigned long recHealthLastAt; /* T-1333 fold 4: the last write carrying this door's health (DrWriteRow) - DOOR TICK only */
    long recHealthHaveLast;
    volatile long recArrived;     /* T-1429 s4 review S1: another game's record arrived for this door after its area was laid - its next lay keeps a held live word */
    volatile long recStateDirty;  /* T-1429 s4 review S2: a state-only change waits for its pace (doorrec kDrStatePaceMs), written by the door tick */
    unsigned long recStateLastAt; /* ... the last write carrying this door's state (DrWriteRow) - DOOR TICK only */
    long recStateHaveLast;
    long recStateOwed;            /* review fold 2: the settled state a waiting state-only write owes (0 / 1, -1 none) and the door's position then -
                                     written at the area's leave without reading the door (DrStateOwedFlush) */
    float recStateOwedPos[3];
    long recWasLaid;              /* MAIN THREAD: the door was laid since this row was made - it shows this game's newest state of it, so a lost write
                                     is sent again from the door itself (doorrec::DoorRecLostLay) */
    /* ---- T-1401: who last moved it, as named at the move that named one (an open task's character, the panel's button), so the
       terminal state the ramp reaches later is named too. Written and read under whoLatch (any thread). ---- */
    volatile long whoLatch;
    unsigned long whoAt;
    char whoText[200];
    /* ---- T-1401 fold (F1161, T2494 A's 566 lock): a lock word changed while the door was mid-swing is not queued (only a terminal
       state is), so the terminal state's line carries the word under the swing's actor; these name the lock change in that line. ---- */
    volatile long lockMidSwing;
    unsigned long lockMidAt;
    const char* volatile lockMidWhere;
    volatile long lockOwn;        /* this game's own world changed the lock inside the swing now running (coopdoor::DoorSwingLockOwn) */
};
DoorRow g_rows[kDoorRows];
/* T-1400 (F1184 design A): the areas with owed door keys (written on the main thread; RowFor reads it on any thread - a byte) and the
   wake a door registering in such an area raises; the owed keys themselves are g_drOwed (beside DrRecNoDoor, main thread). */
unsigned char g_drOwedHas[64 * 64];
unsigned char g_drOwedWakeArea[64 * 64];
volatile LONG g_drOwedWake = 0;

struct DoorHeldRow
{
    volatile long used;
    char key[kDoorKeyCap];
    volatile long state, locked;
    volatile long gen;
    volatile long fromPeer;
    /* ---- P8n: AN ACTOR REPORT IS A ONE-SHOT AND IT DOES NOT OVERWRITE THE HOLDER'S ANSWER UNTIL
       THIS GAME HAS ESTABLISHED THAT IT IS THE HOLDER.  The question needs the door's position,
       which is a virtual call through a stored pointer, so it can only be asked on the main thread
       after the active-zone walk has passed - i.e. in DoorsTick and never at message arrival. ---- */
    volatile long pendingActor;
    volatile long actorState;
    volatile long actorLocked;   /* the reporting game's lock word - it becomes `locked` only if this game adopts the report */
    volatile long lastUse;       /* g_doorHeldStamp when this key was last looked up - the eviction order */
    volatile long reFind;        /* 1 = the row of this word's door was dropped by the active-zone check: look the door up again */
    volatile long wordLines;     /* holder-word lines spent on THIS key (DoorWordLine's per-key budget) */
    volatile long recWord;       /* the held word was laid from the door's record and not yet applied (the apply's record reason) */
    volatile long ofRecord;      /* the held word is a laid record's, no live word since: a newer record's lay replaces it (doorrec::DoorRecArrivalKeepsLive) */
    volatile long wordDue;       /* a live word this game writes the record of, as the holder of the key's area (doorrec::DoorRecWordPack; 0 = none) */
};
DoorHeldRow g_held[kDoorHeldCap];

/* P8n: `reportIfNotHolder` tells an ordinary local change (1) from the holder's republish after it adopted another game's report (0).
   An ordinary change on a door this game does not hold is SENT to the holder as an actor report - that is the whole last-actor rule;
   the republish is the holder's own answer and is refused once this game no longer holds the door.  Every local change and adopted
   report has its door record written by the holder of the key's area (DrWriteRow asks it). */
struct DoorOutRow { volatile long used; char key[kDoorKeyCap]; long state, locked, reportIfNotHolder;
                    long retries; unsigned long firstFailMs;
                    char who[200]; };   /* T-1401: who made the change (the drain's [DOOR] change line); "" = not named */   /* M7b slice 4 fold 1 (F8): a failed actor report's retries */
DoorOutRow g_out[kDoorOutCap];

/* ============================ GUARDED READS (POD ONLY - C2712) ============================ */
int DoorPlausible(const void* p)
{
    if (p == 0 || g_base == 0) return 0;
    __try
    {
        const uintptr_t v = *(const uintptr_t*)p;                 /* the vtable pointer */
        return (v > g_base && v < g_base + 0x10000000u) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* state, doorOpenAmount, locked, wantsToLock and broken in ONE frame, so a fault cannot leave half of
   them read and half stale.  0 = the read faulted, or the state is not one of the four the enum has -
   which is itself the cheapest test that this pointer is a DoorStuff. */
int DoorReadPod(void* door, int* state, int* doaTenths, int* locked, int* wants, int* broken)
{
    __try
    {
        const int s = *(const int*)((const char*)door + kDoorState);
        if (s < 0 || s > 3) return 0;
        {
            const float a = *(const float*)((const char*)door + kDoorOpenAmt);
            const void* lk = *(void* const*)((const char*)door + kDoorLockPtr);
            int t = (int)(a * 10.0f);
            int lo = 0;
            if (t < 0) t = 0; else if (t > 10) t = 10;
            if (lk != 0) lo = (*(const unsigned char*)((const char*)lk + kLockLocked) != 0) ? 1 : 0;
            *state = s; *doaTenths = t; *locked = lo;
            *wants  = (*(const unsigned char*)((const char*)door + kDoorWants) != 0) ? 1 : 0;
            *broken = (*(const unsigned char*)((const char*)door + kDoorBroken) != 0) ? 1 : 0;
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* RootObjectBase::getPosition through vtable slot 8 - the same read the box key builder makes, and
   the one lesson 15's trap does not apply to (three 4-byte copies out of +0x48, no layer choice). */
int DoorPosPod(void* obj, float* pos)
{
    __try
    {
        void** vt = *(void***)obj;
        float v[3];
        v[0] = 0; v[1] = 0; v[2] = 0;
        ((GetPositionFn)vt[kVtGetPos / 8])(obj, v);
        pos[0] = v[0]; pos[1] = v[1]; pos[2] = v[2];
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* Building::isGate through the vtable.  On a DoorStuff it forwards to the PARENT's slot (the
   bytes at 0x2ADB80 are mov rcx,[rcx+0x368]; mov rax,[rcx]; jmp [rax+0x3D8]), so asking the DOOR
   answers about the gate it belongs to - which is exactly the object whose key names it. */
void* DoorGatePod(void* door)
{
    __try
    {
        void** vt = *(void***)door;
        return ((IsGateFn)vt[kVtIsGate / 8])(door);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The parent Building, as a guarded PLAIN READ - no virtual call, nothing dereferenced beyond the one
   field.  Read once, at row creation, off a pointer the engine has just handed us. */
int DoorParentPod(void* door, void** out)
{
    *out = 0;
    __try { *out = *(void* const*)((const char*)door + kDoorParent); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *out = 0; return 0; }
}
/* P8o: THE PARENT'S DOOR ARRAY, COPIED WHOLE IN ONE SEH FRAME.  The count, the element pointer AND
   the elements come out inside a single frame, so a push_back that reallocates the array mid-read
   cannot leave this road holding a pointer into freed storage - what it walks afterwards is a private
   copy.  `rawCountOut` is the count AS READ, before the buffer cap, because "this gateway has more
   than one leaf" is a fact about the engine's array and not about our buffer.  1 = read, and a count
   of 0 is the ordinary answer for a building with no doors; 0 = the read faulted or the count was
   absurd.  POD ONLY, no temporaries - this function has a __try (C2712). */
int DoorArrayPod(void* building, void** out, int cap, int* countOut, int* rawCountOut)
{
    *countOut = 0;
    *rawCountOut = 0;
    __try
    {
        const unsigned int n = *(const unsigned int*)((const char*)building + kBldDoorsCount);
        if (n > (unsigned int)kDoorArrayMax) return 0;
        *rawCountOut = (int)n;
        if (n == 0) return 1;
        {
            void** const stuff = *(void** const*)((const char*)building + kBldDoorsStuff);
            unsigned int k;
            if (stuff == 0) return 0;
            for (k = 0; k < n && k < (unsigned int)cap; ++k) out[k] = stuff[k];
            *countOut = (int)k;
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *countOut = 0; *rawCountOut = 0; return 0; }
}
/* P15 fold 1 (review-p15 CRASH 1b): DOES THE BUILDING'S DOOR ARRAY LIST THIS DOOR RIGHT NOW?  1 = yes; 0 = no, an empty array, an
   absurd count or a faulted read.  A pointer compare per element and nothing read out of any element, so a freed door is never
   touched here.  The array is the one DoorArrayPod copies (count +0x1C0, elements +0x1C8, stride 8), and the resolver below already
   treats an element as the DoorStuff pointer itself (parent == b round trip).  POD ONLY - this function has a __try (C2712). */
int DoorOwnerListsPod(void* building, void* door)
{
    __try
    {
        const unsigned int n = *(const unsigned int*)((const char*)building + kBldDoorsCount);
        if (n == 0 || n > (unsigned int)kDoorArrayMax) return 0;
        {
            void* const* const stuff = *(void* const* const*)((const char*)building + kBldDoorsStuff);
            unsigned int k;
            if (stuff == 0) return 0;
            for (k = 0; k < n; ++k)
                if (stuff[k] == door) return 1;
        }
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* P8n: ONE NAME FOR THE CLOCK the churn window measures.  GetTickCount is a millisecond counter that
   wraps every 49.7 days; every comparison made of it here is an UNSIGNED difference, which is correct
   across the wrap.  It is not a game clock and is not used as one - it bounds a five-second window
   and nothing else (principle 1: the recurring check is the tick, this is only the window). */
unsigned long GetCurrentTickMs() { return (unsigned long)::GetTickCount(); }

int PrologueMatches(uintptr_t rva, const unsigned char* want, int n)
{
    __try
    {
        const unsigned char* p = (const unsigned char*)(g_base + rva);
        for (int i = 0; i < n; ++i) if (p[i] != want[i]) return 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void ApplySetterPodInner(void* door, int state)
{
    __try { g_setDoorState(door, state); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
}
/* The flag is raised OUTSIDE the __try frame and lowered after it, so a fault inside the engine
   cannot leave this game permanently unable to tell its own writes from the world's. */
void ApplySetterPod(void* door, int state)
{
    ::InterlockedExchange(&g_applying, 1);
    ApplySetterPodInner(door, state);
    ::InterlockedExchange(&g_applying, 0);
}

/* 1 = the engine's pause byte is set; 0 when it is clear, has no address row, or the read faults. */
int DoorGamePausedPod()
{
    if (kDoorPauseByteRva == 0 || g_base == 0) return 0;
    __try { return (*(volatile const unsigned char*)(g_base + (uintptr_t)kDoorPauseByteRva) != 0) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* MAIN THREAD, once per DoorsTick: the unpaused clock moves on by this frame's time unless the game is paused. */
void DoorClockAdvance()
{
    const unsigned long now = GetCurrentTickMs();
    if (g_doorClockLastMs != 0)
    {
        unsigned long d = now - g_doorClockLastMs;
        if (d > kDoorClockStepCapMs) d = kDoorClockStepCapMs;
        if (DoorGamePausedPod() == 0) ::InterlockedExchangeAdd(&g_doorUnpausedMs, (long)d);
    }
    g_doorClockLastMs = now;
}

/* T-160: the engine's own open / close and lock calls, and the two direct lock writes the engine's own code
   makes where no call produces the word, each inside the same g_applying bracket as the setter, so the
   detours they pass through record them as this game's own write. */
void ApplyPlayPodInner(OpenCloseDoorFn fn, void* door)
{
    __try { fn(door); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
}
void ApplyPlayPod(OpenCloseDoorFn fn, void* door)
{
    ::InterlockedExchange(&g_applying, 1);
    ApplyPlayPodInner(fn, door);
    ::InterlockedExchange(&g_applying, 0);
}
void ApplyLockPodInner(int step, void* door)
{
    __try
    {
        if (step == coopdoor::kDoorLockStepLock) g_lockDoor(door);
        else if (step == coopdoor::kDoorLockStepUnlock) g_unlockDoor(door);
        else if (step == coopdoor::kDoorLockStepClearWants)
            *(volatile unsigned char*)((char*)door + kDoorWants) = 0;   /* as lockButton 0x5465D0 writes it */
        else if (step == coopdoor::kDoorLockStepSetLocked)
        {
            unsigned char* lk = *(unsigned char* const*)((const char*)door + kDoorLockPtr);
            if (lk != 0) *(volatile unsigned char*)(lk + kLockLocked) = 1;   /* as the NPC lock action 0x337630 writes it */
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
}
void ApplyLockPod(int step, void* door)
{
    ::InterlockedExchange(&g_applying, 1);
    ApplyLockPodInner(step, door);
    ::InterlockedExchange(&g_applying, 0);
}
/* 1 = the door's DoorLock pointer reads non-zero - the three lock calls dereference it with no test. */
int DoorHasLockPod(void* door)
{
    __try { return (*(void* const*)((const char*)door + kDoorLockPtr) != 0) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* After a lock-making step of the applier (lockDoor, or the direct locked = 1): the engine's updateGateCodeState
   0x297250 on the door, as lockButton 0x5465D0 calls it after its lock and DoorStuff::update 0x298FF0 recomputes
   the same after its re-lock, so the door's gate code matches its lock.  unlockDoor 0x569940 ends in this same
   function, so the unlock step needs nothing more. */
void DoorGateCodePod(void* door)
{
    __try { g_updateGateCode(door); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
}

/* ============================ THE KEY ============================
   THE P7n POSITION KEY, built by the ONE builder the box road uses (items.cpp's ItBoxKeyBuild,
   reached through ObjectPositionKey), so a door and a box can never be named by two different
   formats.  A house door IS a Building and gets its own key; a town GATE's state lives on a child
   DoorStuff, so the key is the GATEWAY BUILDING's with "gate" appended - which also makes it
   impossible for a gate's door key to collide with the gate building's own box key.
   1 = built, 0 = not, and the reason is counted inside items.cpp (population 2 = the door road, so
   a door's key failure can never be read as an item-layer one). */
int DoorKeyBuild(void* door, char* out, int cap, int* isGateOut, void** ownerOut)
{
    void* gate = DoorGatePod(door);
    *isGateOut = (gate != 0) ? 1 : 0;
    if (ownerOut != 0)
    {
        void* parent = 0;
        /* THE BUILDING THE WALK TEST WILL ASK ABOUT.  A gate names its GatewayBuilding, which
           isGate has just returned; anything else names whatever +0x368 holds.  0 is a legal
           answer and simply means the row has one candidate rather than two. */
        if (gate != 0) *ownerOut = gate;
        else if (DoorParentPod(door, &parent) != 0) *ownerOut = parent;
        else *ownerOut = 0;
    }
    /* P8o-b: mode 0 - the VIRTUAL position, which is right here and stays: a detour was handed this
       pointer by the engine itself.  Only the resolver, which finds its own pointers, reads the field. */
    if (gate != 0) return ObjectPositionKey(gate, out, cap, "gate", 2, 0);
    return ObjectPositionKey(door, out, cap, "", 2, 0);
}

/* ============================ THE TABLES ============================ */
DoorRow* RowFor(void* door, const char* keyIfNew, int gate, void* owner)
{
    int i;
    for (i = 0; i < kDoorRows; ++i)
        if (g_rows[i].door == door && g_rows[i].ready != 0) return &g_rows[i];
    if (keyIfNew == 0) return 0;
    for (i = 0; i < kDoorRows; ++i)
    {
        if (g_rows[i].door != 0) continue;
        if (::InterlockedCompareExchangePointer(&g_rows[i].door, door, 0) != 0) continue;
        std::strncpy(g_rows[i].key, keyIfNew, kDoorKeyCap - 1);
        g_rows[i].key[kDoorKeyCap - 1] = 0;
        g_rows[i].owner = owner;
        g_rows[i].state = -1; g_rows[i].locked = -1; g_rows[i].gate = gate;
        g_rows[i].forcedOpen = 0; g_rows[i].localWrite = 0; g_rows[i].ineffective = 0; g_rows[i].gaveUp = 0;
        g_rows[i].corrected = 0; g_rows[i].undone = 0; g_rows[i].undoneTotal = 0;
        g_rows[i].churnFirstMs = 0; g_rows[i].gaveUpChurn = 0; g_rows[i].holderWord = 0;
        g_rows[i].applies = 0; g_rows[i].src = 0; g_rows[i].lastChangeMs = (long)::GetTickCount();
        g_rows[i].lastRet = 0; g_rows[i].lines = 0; g_rows[i].whoLatch = 0; g_rows[i].whoAt = 0; g_rows[i].whoText[0] = 0;
        g_rows[i].lockMidSwing = 0; g_rows[i].lockMidAt = 0; g_rows[i].lockMidWhere = 0; g_rows[i].lockOwn = 0;   /* T-1401 fold (F1161) */
        g_rows[i].churnAgreeing = 0; g_rows[i].churnAgreeMs = 0; g_rows[i].churnLogged = 0;
        g_rows[i].reportPending = 0; g_rows[i].reportFirstMs = 0; g_rows[i].reportLastMs = 0;
        g_rows[i].reportAbandoned = 0; g_rows[i].refusedLogged = 0;
        g_rows[i].playTarget = -1; g_rows[i].playStartMs = 0; g_rows[i].lockIneffective = 0; g_rows[i].lockGaveUp = 0; g_rows[i].lockStuck = 0;
        g_rows[i].lockSweep = 0;
        g_rows[i].recLaid = 0; g_rows[i].recDirty = 0; g_rows[i].recChange = 0; g_rows[i].recHeld = 0; g_rows[i].recOwn = 0; g_rows[i].recWait = 0; g_rows[i].recLines = 0; g_rows[i].recHeldMask = 0; g_rows[i].recBaseHave = 0;
        g_rows[i].recGone = 0; g_rows[i].recHealthNew = 0;
        g_rows[i].recHealthDirty = 0; g_rows[i].recHealthLastAt = 0; g_rows[i].recHealthHaveLast = 0;   /* T-1333 fold 4 */
        g_rows[i].recArrived = 0; g_rows[i].recStateDirty = 0; g_rows[i].recStateLastAt = 0; g_rows[i].recStateHaveLast = 0;   /* T-1429 s4 review */
        g_rows[i].recStateOwed = -1; g_rows[i].recStateOwedPos[0] = g_rows[i].recStateOwedPos[1] = g_rows[i].recStateOwedPos[2] = 0.0f;   /* review fold 2 */
        g_rows[i].recWasLaid = 0;
        ::InterlockedExchange(&g_rows[i].ready, 1);
        ::InterlockedExchange(&g_dirty, 1);   /* a door registering in an area whose records are laid is laid on the next tick */
        {   /* T-1400: a door registering in an area with owed keys wakes their look-up by key (DrOwedTick, the main thread) */
            const int oc = doorrec::DrKeyArea(keyIfNew);
            if (oc >= 0 && oc < 64 * 64 && g_drOwedHas[oc] != 0) { g_drOwedWakeArea[oc] = 1; ::InterlockedExchange(&g_drOwedWake, 1); }
        }
        return &g_rows[i];
    }
    ::InterlockedIncrement64(&g_doorRowsOverflow);
    return 0;
}
DoorRow* RowByKey(const char* key)
{
    for (int i = 0; i < kDoorRows; ++i)
        if (g_rows[i].ready != 0 && std::strcmp(g_rows[i].key, key) == 0) return &g_rows[i];
    return 0;
}
/* The live row of this door pointer, or 0.  A pointer compare only - nothing is read through it. */
DoorRow* RowByDoor(void* door)
{
    for (int i = 0; i < kDoorRows; ++i)
        if (g_rows[i].ready != 0 && g_rows[i].door == door) return &g_rows[i];
    return 0;
}
/* P8o: DOES THIS KEY NAME A GATE?  DoorKeyBuild appends the word "gate" VERBATIM to the gateway
   building's key (ObjectPositionKey(gate, ..., "gate", 2, 0) in DoorKeyBuild above), and every other
   door key ends in
   the last digit of the position, so the suffix is the whole discriminator. */
int DoorKeyIsGate(const char* key)
{
    const size_t n = std::strlen(key);
    if (n < 4) return 0;
    return (std::strcmp(key + (n - 4), "gate") == 0) ? 1 : 0;
}
DoorHeldRow* HeldFor(const char* key, int makeIt)
{
    int i, take = -1, haveBest = 0, bestHasWord = 0;
    unsigned long best = 0;
    for (i = 0; i < kDoorHeldCap; ++i)
        if (g_held[i].used != 0 && std::strcmp(g_held[i].key, key) == 0)
        { g_held[i].lastUse = (long)++g_doorHeldStamp; return &g_held[i]; }
    if (makeIt == 0) return 0;
    for (i = 0; i < kDoorHeldCap; ++i)
        if (g_held[i].used == 0) { take = i; break; }
    if (take < 0)
    {
        /* FULL: of the entries whose door is not loaded here and that have no report waiting (coopdoor::DoorHeldEvictable),
           one holding no holder word is taken before one that holds one, and among equals the one used longest ago
           (coopdoor::DoorHeldBetterVictim) - so a stored word and its message counter are forgotten only when every candidate
           holds one.  The rank test runs first, so the row lookup is asked only of a candidate better than the best so far. */
        for (i = 0; i < kDoorHeldCap; ++i)
        {
            const int hasWord = (g_held[i].state >= 0) ? 1 : 0;
            if (coopdoor::DoorHeldBetterVictim(hasWord, (unsigned long)g_held[i].lastUse, bestHasWord, best, haveBest) == 0) continue;
            if (coopdoor::DoorHeldEvictable((int)g_held[i].used, RowByKey(g_held[i].key) != 0 ? 1 : 0,
                                            (int)g_held[i].pendingActor) == 0) continue;
            take = i; best = (unsigned long)g_held[i].lastUse; bestHasWord = hasWord; haveBest = 1;
        }
        if (take < 0) { ++g_doorHeldOverflow; return 0; }
        ++g_doorHeldEvicted;
    }
    i = take;
    std::strncpy(g_held[i].key, key, kDoorKeyCap - 1);
    g_held[i].key[kDoorKeyCap - 1] = 0;
    g_held[i].state = -1; g_held[i].locked = -1; g_held[i].gen = -1; g_held[i].fromPeer = -1;
    g_held[i].pendingActor = 0; g_held[i].actorState = -1; g_held[i].actorLocked = -1;
    g_held[i].reFind = 0;
    g_held[i].wordLines = 0; g_held[i].recWord = 0; g_held[i].ofRecord = 0; g_held[i].wordDue = 0;
    g_held[i].lastUse = (long)++g_doorHeldStamp;
    g_held[i].used = 1;
    return &g_held[i];
}
/* M7b slice 4 fold 1 (review 2026-10-02 F8): AN ACTOR REPORT THAT WAS NOT SENT STAYS QUEUED. The drain frees an entry before it
   sends; an actor report SendDoorState refused (the holder's game not in the world, no road) is queued again with its retry count,
   for at most kDoorReportRetryMs from its first failure (then given up, counted). A newer entry for the same door supersedes it - an
   older state is never sent after a newer one. */
const unsigned long kDoorReportRetryMs = 30000;
long long g_doorReportSendRetried = 0, g_doorReportRetryGaveUp = 0, g_doorReportRetrySuperseded = 0, g_doorReportRetryFull = 0;
long long g_doorUnsureRequeued = 0;   /* T-1400 review 5: publishes queued again because the building list was unsettled (not sendRetried) */
int DoorOutPendingFor(const char* key, int skip)
{
    for (int j = 0; j < kDoorOutCap; ++j)
        if (j != skip && g_out[j].used != 0 && std::strncmp(g_out[j].key, key, kDoorKeyCap) == 0) return 1;
    return 0;
}
void DoorOutRetry(const char* key, long st, long lk, long rep, long tries, unsigned long firstFail, int how, int unsure = 0)
{
    const unsigned long now = (unsigned long)::GetTickCount();
    const unsigned long first = (tries > 0) ? firstFail : now;
    if (coopdoor::DoorRetryGivesUp(how, now - first, kDoorReportRetryMs) != 0) { ++g_doorReportRetryGaveUp; return; }
    if (DoorOutPendingFor(key, -1) != 0) { ++g_doorReportRetrySuperseded; return; }
    for (int i = 0; i < kDoorOutCap; ++i)
    {
        if (g_out[i].used != 0) continue;
        if (::InterlockedCompareExchange(&g_out[i].used, 1, 0) != 0) continue;
        std::strncpy(g_out[i].key, key, kDoorKeyCap - 1);
        g_out[i].key[kDoorKeyCap - 1] = 0;
        g_out[i].state = st; g_out[i].locked = lk; g_out[i].reportIfNotHolder = rep;
        g_out[i].retries = tries + 1; g_out[i].firstFailMs = first;
        g_out[i].who[0] = 0;   /* T-1401: a retry is not a new change (no line) */
        ::InterlockedExchange(&g_dirty, 1);
        if (unsure != 0) ++g_doorUnsureRequeued; else ++g_doorReportSendRetried;   /* F8: not g_doorReportRetried (line ~152, the holder-word re-queue) */
        return;
    }
    ++g_doorReportRetryFull;
}
/* 1 = queued for the sender; 0 = the send queue is full, the change is dropped and overflow[out] counts it. */
int QueueOut(const char* key, int state, int locked, int reportIfNotHolder, const char* who = 0)
{
    for (int i = 0; i < kDoorOutCap; ++i)
    {
        if (g_out[i].used != 0) continue;
        if (::InterlockedCompareExchange(&g_out[i].used, 1, 0) != 0) continue;
        std::strncpy(g_out[i].key, key, kDoorKeyCap - 1);
        g_out[i].key[kDoorKeyCap - 1] = 0;
        g_out[i].state = state; g_out[i].locked = locked;
        g_out[i].reportIfNotHolder = reportIfNotHolder;
        g_out[i].retries = 0; g_out[i].firstFailMs = 0;   /* fold 1 (F8) */
        _snprintf(g_out[i].who, sizeof g_out[i].who - 1, "%s", (who != 0) ? who : "");   /* T-1401 */
        g_out[i].who[sizeof g_out[i].who - 1] = 0;
        ::InterlockedExchange(&g_dirty, 1);
        return 1;
    }
    ::InterlockedIncrement64(&g_doorOutOverflow);
    return 0;
}

/* ============================ P060 ============================
   ONE LINE PER STATE CHANGE, never per call: the ramp calls the funnel every frame and a settled door
   costs nothing.  `ret` is _ReturnAddress() - base, so the six openDoor callers and the four
   closeDoor callers of build/read-doors.md 2.3 are told apart BY NUMBER rather than by guesswork -
   that is what answers "who opened the gate".  DebugLog is not thread-safe and this can run on a
   worker, so the line budget is claimed with an interlocked increment exactly as towngen's P025 and
   P027 do, and what it refused is a number rather than a silence. */
/* P8n: THE BUDGET IS PER KEY, NOT GLOBAL.  In T236d one runaway door spent the whole global 400
   between t=22.4 s and t=157.2 s and blinded the log for every other door for the remaining 232 s of
   the run - the tail of the very loop the lines were printed to show could not be seen.  Twenty
   lines per key is enough to show a door's shape and cannot be spent by somebody else's door.  The
   ceiling is therefore kDoorRows x kP060PerKeyBudget = 5,120 lines rather than 400, and what the
   budget refused is still a number (p060Suppressed) rather than a silence. */
const LONG kP060PerKeyBudget = 20;
/* P8n-b (review-p8n L-7): the churn give-up line's own budget.  One line per row is already latched
   per row, but a world with many rows churning could still spend an unbounded number of DebugLog
   calls off the main thread, so the total is bounded and what it refuses is counted. */
/* P8n-c (review-p8n-b L-5): the own-key refusal line's budget.  It is latched per ROW now rather than
   once for the run, so the total needs a ceiling of its own; sixteen names sixteen different doors,
   which is far more than a diagnosis needs and far less than a registry-full of them. */
const LONG kDoorRefusedOwnKeyLineBudget = 16;
void P060Line(DoorRow* r, const char* key, int was, int now, int doaTenths, int locked, int wants, int broken,
              int gate, const char* hold, uintptr_t retRva, const char* where)
{
    if (r == 0 || ::InterlockedIncrement(&r->lines) > kP060PerKeyBudget)
    { ::InterlockedIncrement64(&g_doorLinesSuppressed); return; }
#ifdef SW_DEV_BUILD   /* T-910: the P060 line is the DEV build's only (the budget above still counts) */
    {
        char b[352];
        _snprintf(b, 351, "[DOORSTATE] door key=%s was=%d now=%d doa=%d locked=%d wants=%d broken=%d gate=%d hold=%s ret=0x%llX at=%s",
                  key, was, now, doaTenths, locked, wants, broken, gate, hold,
                  (unsigned long long)retRva, where);
        b[351] = 0;
        DebugLog(b);
    }
#else
    (void)key; (void)was; (void)now; (void)doaTenths; (void)locked; (void)wants; (void)broken; (void)gate; (void)hold; (void)retRva; (void)where;
#endif
}
/* The holder verdict, asked ONLY where it can be asked: items.cpp's AreaVerdictForDoor is the box
   road's own ItAreaVerdictAt and one of its arms reads main-thread state.  Off the main thread the
   probe prints `unknown` rather than a number it is not entitled to (lesson 12: report the input you
   actually had, not the answer you wish you had). */
const char* HoldWord(void* door, int onMain)
{
    if (onMain == 0) return "unknown";
    {
        float pos[3];
        pos[0] = 0; pos[1] = 0; pos[2] = 0;
        if (DoorPosPod(door, pos) == 0) return "unreadable";
        {
            const int v = AreaVerdictForDoor(pos);
            if (v == 1) return "me";
            if (v == 2) return "peer";
            return "none";
        }
    }
}

/* THE ENGINE'S LOAD-TIME DOOR WRITERS, by the return address the detours read (RetRva): their writes are this game's load, never an
   actor (coopdoor::DoorChangeReportsIfNotHolder).  The list is the address table's return-address rows for them: physics setup's
   forced open and its open-amount write, a building's initial door state pass, and a door's load from the save.  A row the table
   did not fill reads 0 and matches nothing. */
int DoorRetIsLoadWriter(uintptr_t retRva)
{
    unsigned long long writers[4];
    writers[0] = kSetupForcedOpenRet;
    writers[1] = kSetupOpenAmountRet;
    writers[2] = kDoorInitialStateRet;
    writers[3] = kDoorLoadFromSaveRet;
    return coopdoor::DoorRetIsLoadWriter((unsigned long long)retRva, writers, 4);
}

/* T-1401 (F1128, F1136): who made a local change - named now (DoorWhoCurrent: an open task's character, the panel's Open button),
   kept on the row; when nothing names one now, the row's name from a move of this door within 30 s (the open edge names it, the
   ramp's terminal state comes later); else 'the engine / unknown'. ANY THREAD. */
void DoorWhoNow(DoorRow* r, uintptr_t retRva, const char* where, char* out, int cap)
{
    char cur[200];
    const unsigned long now = GetCurrentTickMs();
    out[0] = 0;
    if (DoorWhoCurrent(retRva, cur, (int)sizeof cur) != 0)
    {
        if (::InterlockedCompareExchange(&r->whoLatch, 1, 0) == 0)
        {
            std::strncpy(r->whoText, cur, sizeof r->whoText - 1);
            r->whoText[sizeof r->whoText - 1] = 0;
            r->whoAt = now;
            ::InterlockedExchange(&r->whoLatch, 0);
        }
        _snprintf(out, cap - 1, "%s", cur);
    }
    else
    {
        int got = 0;
        if (::InterlockedCompareExchange(&r->whoLatch, 1, 0) == 0)
        {
            if (r->whoText[0] != 0 && (unsigned long)(now - r->whoAt) <= 30000ul)
            { _snprintf(out, cap - 1, "%s (named at its move %lu ms earlier)", r->whoText, (unsigned long)(now - r->whoAt)); got = 1; }
            ::InterlockedExchange(&r->whoLatch, 0);
        }
        if (got == 0) _snprintf(out, cap - 1, "the engine / unknown (no open task or panel button seen; entry %s, caller ret 0x%llX)", where != 0 ? where : "?", (unsigned long long)retRva);
    }
    out[cap - 1] = 0;
}

void DrFactsBefore(void* door);   /* beside DrBaseTake: the door's facts before a change, where it has none */
int DrBreakMeasured(const DoorRow* r);
/* THE ONE PLACE A CHANGE IS RECORDED, so the funnel and the two edge detours cannot drift apart. */
/* `ours` = 1: the caller already knows this change is this game's own write (the re-lock at the landing of
   a swing this game played). */
void NoteDoor(void* door, uintptr_t retRva, const char* where, int ours)
{
    if (!g_on) return;
    if (DoorPlausible(door) == 0) { ::InterlockedIncrement64(&g_doorReadFault); return; }
    {
        int state = 0, doa = 0, locked = 0, wants = 0, broken = 0;
        if (DoorReadPod(door, &state, &doa, &locked, &wants, &broken) == 0)
        { ::InterlockedIncrement64(&g_doorReadFault); return; }
        {
            char key[kDoorKeyCap];
            int gate = 0;
            /* The building this door hangs on, read HERE - the engine has just handed us `door`, so
               this is the one moment the pointer is live by construction (review-p8e C-1). */
            void* owner = 0;
            const int onMain = (::GetCurrentThreadId() == g_mainThread) ? 1 : 0;
            key[0] = 0;
            if (onMain == 0) ::InterlockedIncrement64(&g_doorOffThread);
            if (DoorKeyBuild(door, key, kDoorKeyCap, &gate, &owner) == 0)
            { ::InterlockedIncrement64(&g_doorKeyUnbuildable); return; }
            {
                DoorRow* r = RowFor(door, key, gate, owner);
                if (r == 0) return;
                /* A forced open from physics setup is remembered whatever else is true of it: it is
                   the one write the holder's answer has to survive (F633). */
                if (kSetupForcedOpenRet != 0 && retRva == kSetupForcedOpenRet)
                { ::InterlockedExchange(&r->forcedOpen, 1); ::InterlockedExchange(&g_dirty, 1); }
                /* THE LOCK WORD IS PART OF WHAT CHANGES.  A lock pressed on a door that does not move
                   reaches this function only from the lock detours, and it is as much a change to share
                   as a swing is. */
                const int word = coopdoor::DoorLockWord(locked, wants);
                if (r->state == (long)state && r->locked == (long)word)
                { ::InterlockedIncrement64(&g_doorSuppressedSameState); return; }
                {
                    const int was = (int)r->state;
                    const int applying = (::InterlockedCompareExchange(&g_applying, 0, 0) != 0) ? 1 : 0;
                    /* A SWING THIS GAME PLAYED: its frames are its own write until it lands
                       (coopdoor::DoorPlayNote).  Only a STATE change is classified - a lock word moving
                       on its own during a swing is somebody else's. */
                    int played = 0, landReport = 0;
                    if (applying == 0 && ours == 0 && r->state != (long)state)
                    {
                        const int v = coopdoor::DoorPlayNote((int)r->playTarget, state);
                        if (v == coopdoor::kDoorPlayOwned) played = 1;
                        else if (v == coopdoor::kDoorPlayLanded)
                        {
                            played = 1;
                            landReport = coopdoor::DoorPlayLandReport((int)r->localWrite, (int)r->locked, word);
                            ::InterlockedExchange(&r->playTarget, -1);
                            ::InterlockedIncrement64(&g_doorPlayLanded);
                            if (state == coopdoor::kDoorClosed && onMain != 0)
                                ::InterlockedExchangePointer((void* volatile*)&g_playLandedDoor, door);
                        }
                        else if (v == coopdoor::kDoorPlayBroken)
                        {
                            ::InterlockedExchange(&r->playTarget, -1);
                            ::InterlockedIncrement64(&g_doorPlayInterrupted);
                        }
                    }
                    const int self = (applying != 0 || ours != 0 || played != 0) ? 1 : 0;
                    const unsigned long nowMs = GetCurrentTickMs();
                    ::InterlockedExchange(&r->lockOwn, (long)coopdoor::DoorSwingLockOwn((int)r->lockOwn, was, state, self, (int)r->locked, word));
                    ::InterlockedExchange(&r->state, (long)state);
                    ::InterlockedExchange(&r->locked, (long)word);
                    ::InterlockedExchange(&r->lastChangeMs, (long)nowMs);
                    P060Line(r, key, was, state, doa, locked, wants, broken, gate,
                             self != 0 ? "self" : HoldWord(door, onMain), retRva,
                             applying != 0 ? "apply" : (played != 0 ? "play" : (ours != 0 ? "relock" : where)));
                    /* OUR OWN CORRECTION IS NOT THE WORLD MOVING A DOOR.  It is recorded above (the
                       row must track what the door actually says) and then it stops here: it is not
                       a change to publish, it is not a local writer to revert, and counting it as
                       either would make both numbers mean two things. */
                    if (self != 0)
                    {
                        ::InterlockedExchange(&r->src, 1);
                        ::InterlockedIncrement64(&g_doorSelfWrite);
                        if (played != 0) { ::InterlockedIncrement64(&g_doorPlayFrames); ::InterlockedExchange(&g_dirty, 1); }
                        /* A SWING THAT LANDS WITH THIS GAME'S OWN CHANGE INSIDE IT (coopdoor::DoorPlayLandReport):
                           a lock pressed, or written by the NPC lock action, while the door was mid-way was not
                           queued - only a terminal state is - so it goes out now, on the holder as its word. */
                        if (landReport != 0)
                        {
                            ::InterlockedExchange(&r->localWrite, 1);
                            ::InterlockedIncrement64(&g_doorPlayLandReported);
                            QueueOut(key, state, word, 1, "this game (its own lock change, made while a swing it played was moving)");
                        }
                        return;
                    }
                    ::InterlockedExchange(&r->lastRet, (long)(retRva & 0xFFFFFFFFu));
                    /* ---- P8n: A CORRECTION THAT A NON-SELF WRITER HAS JUST UNDONE.  This is the
                       number the shipped guard could not produce: it measured whether our own write
                       LANDED (it always did), never whether it STAYED landed.  The consume is one
                       interlocked exchange so a second thread inside the funnel cannot count the same
                       correction twice.  The churn window itself is a plain read-modify-write of the
                       row and can under-count under a race, which costs a later give-up and never a
                       wrong engine action. ---- */
                    if (::InterlockedExchange(&r->corrected, 0) != 0)
                    {
                        coopdoor::DoorChurn c;
                        c.undone = (long)r->undone;
                        c.firstMs = (unsigned long)(long)r->churnFirstMs;
                        c.gaveUp = (int)r->gaveUpChurn;
                        /* P8n-b (M-4): an undone correction IS a disagreement, so it resets the
                           re-arm clock on this row rather than letting a stale one run through it. */
                        c.agreeing = 0; c.agreeSinceMs = 0;
                        if (coopdoor::DoorChurnNoteUndone(&c, nowMs) != 0)
                        {
                            /* P8n-b (review-p8n L-7): AN INTERLOCKED LATCH AND THE FILE'S OWN BUDGET.
                               This runs on the funnel's thread, DebugLog is NOT thread-safe, and what
                               made the line "once" was a plain read-modify-write of the row - two
                               threads could pass it together and interleave inside DebugLog.  The
                               claim is now one compare-exchange, and the line is spent out of a
                               budget exactly as P060Line's is, with the refusal counted. */
                            /* P8n-c (review-p8n-b L-7): AND THE CALL ITSELF IS CLAIMED, NOT ONLY
                               THE ROW AND THE BUDGET.  Neither of those is mutual exclusion: two
                               threads giving up on two DIFFERENT rows each pass their own row latch,
                               each take a slot out of the budget, and both are inside DebugLog - which
                               is NOT thread-safe - at the same instant.  One global compare-exchange
                               around the call makes that impossible; a thread that finds it held drops
                               its line and counts the refusal rather than racing for it. */
                            if (::InterlockedCompareExchange(&r->churnLogged, 1, 0) == 0)
                            {
                                const int giveGate = QuietLogDecide(&g_qDoorGiveUp, "[DOOR] giving up", swlogbudget::KeyOf(key), key);
                                if (giveGate != kLogGateDrop
                                    && ::InterlockedCompareExchange(&g_doorLogInFlight, 1, 0) == 0)
                                {
                                    char gb[288];
                                    _snprintf(gb, 287,
                                              "[DOOR] giving up on '%s' - %ld corrections inside %lu ms were each UNDONE by a"
                                              " local writer, so this game stops correcting it and the door follows the LAST"
                                              " ACTOR until thirty seconds of agreement re-arm it.  ret of the last writer = 0x%lX",
                                              key, (long)c.undone, (unsigned long)(nowMs - c.firstMs),
                                              (unsigned long)(retRva & 0xFFFFFFFFu));
                                    gb[287] = 0;
                                    if (giveGate == kLogGateWrite) DebugLog(gb); else { HeldLineKeep(gb); ::InterlockedIncrement64(&g_doorLinesSuppressed); }
                                    ::InterlockedExchange(&g_doorLogInFlight, 0);
                                }
                                else ::InterlockedIncrement64(&g_doorLinesSuppressed);
                            }
                            ::InterlockedIncrement64(&g_doorGaveUpChurn);
                            /* P8n-c (M-3): the re-arm sweep has work now. */
                            ::InterlockedExchange(&g_doorChurnWatch, 1);
                        }
                        ::InterlockedExchange(&r->undone, c.undone);
                        ::InterlockedExchange(&r->churnFirstMs, (long)c.firstMs);
                        ::InterlockedExchange(&r->gaveUpChurn, (long)c.gaveUp);
                        ::InterlockedIncrement64(&g_doorUndone);
                        ::InterlockedIncrement(&r->undoneTotal);
                        ::InterlockedExchange(&r->churnAgreeing, 0);
                        /* P8n-b (review-p8n L-7): THE WORST KEY IS NAMED ON THE MAIN TICK AND NOWHERE
                           ELSE.  This ran on the funnel's thread and did a plain compare followed by a
                           64-byte strncpy into two shared globals, so the readout could print a torn
                           key beside somebody else's total - a number that reads as a measurement and
                           is not one.  The detour raises a flag; DoorsTick takes the max and the name
                           from the rows' own interlocked totals. */
                        ::InterlockedExchange(&g_doorWorstScanPending, 1);
                        ::InterlockedExchange(&g_dirty, 1);
                    }
                    /* ---- P8n: A FIRST SIGHTING IS NOT A WRITER.  A row freed by the liveness test is
                       re-created by the door's next funnel call with was = -1, and the shipped code
                       booked that as a local writer - so an apply that was this game hearing about the
                       door for the first time was attributed to "a local writer moved it". ---- */
                    /* WHO MADE THE CHANGE decides what it is (coopdoor::DoorChangeReportsIfNotHolder): a write by an engine
                       load-time writer, or a first sighting, is this game's load - never published and not a local writer; a call
                       into openDoor / closeDoor / lockButton is an act on the door - an actor report and a local write, even
                       on a row that is new. */
                    const int rep = coopdoor::DoorChangeReportsIfNotHolder(was, DoorRetIsLoadWriter(retRva),
                                                                            coopdoor::DoorEntryIsAction(where));
                    if (rep == 0)
                    {
                        ::InterlockedExchange(&r->src, 0);
                        if (was < 0) ::InterlockedIncrement64(&g_doorFirstSighting);
                    }
                    else
                    {
                        ::InterlockedExchange(&r->src, 2);
                        ::InterlockedExchange(&r->localWrite, 1);
                    }
                    ::InterlockedExchange(&r->ineffective, 0);
                    ::InterlockedIncrement64(&g_doorSeenChanges);
                    /* OPENING and CLOSING NEVER GO ON THE WIRE - they are animation and the receiver
                       derives them.  Only a terminal state is queued, and under the last-actor rule
                       that queued change is ALSO the actor report a non-holder sends to the holder:
                       the drain asks who holds the door at the moment it sends. */
                    /* A change that is this game's load (rep 0, above) is not published: a door's world facts come from its
                       world-server record, laid when its area's records are here, and an ordinary door's resting swing is each
                       game's own. */
                    char whoW[200];   /* T-1401: who made it (named at the open edge too, so the terminal state finds it) */
                    whoW[0] = 0;
                    if (rep != 0) DoorWhoNow(r, retRva, where, whoW, (int)sizeof whoW);
                    /* T-1401 fold (F1161): THE LOCK WORD MOVED WHILE THE DOOR WAS MID-SWING (a lock press on an opening or closing door,
                       T2494 A's 566 lock).  Nothing is queued for it here, so the swing's terminal state below carries the word - and
                       its line now says the word changed mid-swing and by which entry, not only who moved the door. */
                    if (rep != 0 && state != 0 && state != 1 && was == state)
                    {
                        r->lockMidWhere = where; r->lockMidAt = nowMs;
                        ::InterlockedExchange(&r->lockMidSwing, 1);
                    }
                    if ((state == 0 || state == 1) && rep != 0 && ::InterlockedExchange(&r->lockMidSwing, 0) != 0)
                    {
                        char note[96];
                        const char* lw = r->lockMidWhere;
                        _snprintf(note, sizeof note - 1, "; lock word changed mid-swing (entry %s, %lu ms earlier)", lw != 0 ? lw : "?",
                                  (unsigned long)(nowMs - r->lockMidAt));
                        note[sizeof note - 1] = 0;
                        size_t n = std::strlen(whoW);
                        const size_t nl = std::strlen(note);
                        if (n + nl > sizeof whoW - 1) n = sizeof whoW - 1 - nl;
                        std::memcpy(whoW + n, note, nl + 1);
                    }
                    if ((state == 0 || state == 1) && rep != 0) QueueOut(key, state, word, rep, whoW);
                    else if (state == 0 || state == 1)
                    {
                        if (was < 0) ::InterlockedIncrement64(&g_doorFirstSightingKept);
                        else ::InterlockedIncrement64(&g_doorLoadWriteKept);
                        ::InterlockedExchange(&g_dirty, 1);
                    }
                    else ::InterlockedExchange(&g_dirty, 1);
                }
            }
        }
    }
}

/* ---- T-1199 fold 1 (owner 1480; review MEDIUM): WHO OPENS A DOOR ----
   openDoor 0x297000 has six callers (build/read-doors.md 2.3); a character opens a door through two AI task actions (Steam_1.0.65
   0x336FC0 "start opening the door" and 0x3370B0 "the same with a lock test first", build/decomp_336fc0.txt / decomp_3370b0.txt), both
   (task, who) like Task_UnlockDoor's step: who vt+0x48 is the character running the task, its vt+0x58 its faction, and the faction's
   +0x250 (its PlayerInterface) the engine's own "a player's" test, made in both actions. Their detours record that class in a TLS slot
   for the length of the action (any thread - the AI worker runs tasks too); detour_openDoor reads it. The door panel's Open button
   (DoorStuff::openButton 0x546520, the player's own panel) is told by its return address (row DoorOpenButtonOpenRet). Every other
   caller - a melee bash, a dialogue, a purchase, this game's door applier - has no opener here and is never refused. */
unsigned long long kDoorOpenActRva = 0; static coop::AddrReg kDoorOpenActRva_reg("DoorOpenTaskAction", &kDoorOpenActRva);   /* Steam_1.0.65 0x336FC0, 1.0.68 0x337000 */
unsigned long long kDoorOpenLockActRva = 0; static coop::AddrReg kDoorOpenLockActRva_reg("DoorOpenLockTestTaskAction", &kDoorOpenLockActRva);   /* Steam_1.0.65 0x3370B0, 1.0.68 0x3370F0 */
unsigned long long kDoorOpenButtonRet = 0; static coop::AddrReg kDoorOpenButtonRet_reg("DoorOpenButtonOpenRet", &kDoorOpenButtonRet);   /* ret: Steam_1.0.65 0x5465B7, 1.0.68 0x547047 */
const unsigned char kPrologueDoorOpenAct[8] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83 };
const unsigned char kPrologueDoorOpenLockAct[8] = { 0x40, 0x56, 0x48, 0x83, 0xEC, 0x40, 0x83, 0x79 };
enum { kOpenerNone = 0, kOpenerMine = 1, kOpenerOther = 2 };
DWORD g_doorOpenerTls = TLS_OUT_OF_INDEXES;   /* TlsAlloc, not __declspec(thread): this DLL is loaded after the process started */
volatile LONG64 g_doorOpenActMine = 0, g_doorOpenActOther = 0;
typedef void (*DoorOpenActFn)(void* task, void* who);
typedef void* (*DoorGetPtrFn)(void* self);
DoorOpenActFn orig_doorOpenAct = 0;
DoorOpenActFn orig_doorOpenLockAct = 0;
/* T-1199 fold 4: the running open action as its detour records it - its opener class and its own `who` (the task context whose
   *(who+0x50)+0x20 the engine's locked branch ends). On DoorOpenActRun's stack; the TLS slot holds its address for the action's length. */
struct DoorOpenActNow { int cls; void* who; int modRefused; };   /* modRefused: T-1623 - the mod's Owner-only refusal ran inside this action */
int DoorOpenerNow()
{
    const DWORD t = g_doorOpenerTls;
    const DoorOpenActNow* const a = (t == TLS_OUT_OF_INDEXES) ? 0 : (const DoorOpenActNow*)::TlsGetValue(t);
    return (a == 0) ? kOpenerNone : a->cls;
}
void* DoorOpenerWho()
{
    const DWORD t = g_doorOpenerTls;
    const DoorOpenActNow* const a = (t == TLS_OUT_OF_INDEXES) ? 0 : (const DoorOpenActNow*)::TlsGetValue(t);
    return (a == 0) ? 0 : a->who;
}
/* the action's opener class: kOpenerMine = this game's player's character, kOpenerOther = any other character, kOpenerNone unread.
   POD ONLY (C2712). */
int DoorOpenerPod(void* who)
{
    if (who == 0 || DoorPlausible(who) == 0) return kOpenerNone;
    __try
    {
        void* c = ((DoorGetPtrFn)((*(void***)who)[0x48 / 8]))(who);
        if (c == 0 || DoorPlausible(c) == 0) return kOpenerNone;
        void* f = ((DoorGetPtrFn)((*(void***)c)[0x58 / 8]))(c);
        if (f == 0 || DoorPlausible(f) == 0) return kOpenerOther;
        return (*(void* const*)((const char*)f + 0x250) != 0) ? kOpenerMine : kOpenerOther;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return kOpenerNone; }
}
/* T-1623 [DOOR] open refused (src/common/reportlog.h): the opener's cancel flag, *(*(who+0x50)+0x20)+0x26D - the byte DoorTaskEndPod
   writes and the engine's locked-door branch sets - read with plain guarded loads: 1 / 0, -1 unread. ANY THREAD. */
int DoorCancelBytePod(void* who)
{
    if (who == 0 || DoorPlausible(who) == 0) return -1;
    __try
    {
        const char* const ai = *(const char* const*)((const char*)who + 0x50);
        if (ai == 0) return -1;
        const char* const tk = *(const char* const*)(ai + 0x20);
        if (tk == 0 || DoorPlausible((void*)tk) == 0) return -1;
        return (*(volatile const unsigned char*)(tk + 0x26D) != 0) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* the running open action's character (who's vt+0x48, as DoorOpenerPod reads it); 0 unread. ANY THREAD */
void* DoorOpenerCharPod(void* who)
{
    if (who == 0 || DoorPlausible(who) == 0) return 0;
    __try
    {
        void* const ch = ((DoorGetPtrFn)((*(void***)who)[0x48 / 8]))(who);
        return (ch != 0 && DoorPlausible(ch) != 0) ? ch : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* detour_openDoor's Owner-only refusal marks the open action it runs inside, so its cancel is not taken for the engine's lock */
void DoorOpenerMarkRefused()
{
    const DWORD t = g_doorOpenerTls;
    DoorOpenActNow* const a = (t == TLS_OUT_OF_INDEXES) ? 0 : (DoorOpenActNow*)::TlsGetValue(t);
    if (a != 0) a->modRefused = 1;
}
/* the line, once the lock-test action set the cancel flag (0 -> 1) and the mod's own refusal did not: the opener's uid and whether
   it is this game's player's. The action's own thread (often the AI worker): FindSpawnedUid is lock-free, the gate any-thread; the
   door is not named (only an engine lookup of the task's hand finds it). */
static swlogbudget::Gate s_rlDoorRefused;
void DoorRefusedNote(void* who, int openerCls, int cancelAfter, int modRefused)
{
    if (swreportlog::DoorRefusedDue(0, cancelAfter, modRefused) == 0) return;
    const unsigned int openerUid = FindSpawnedUid(DoorOpenerCharPod(who));
    const int gate = QuietLogDecide(&s_rlDoorRefused, "[DOOR] open refused by a lock", swreportlog::DoorRefusedKey(openerUid), SW_UIDKEY);
    if (gate != kLogGateDrop) RateLogOut(gate, swreportlog::DoorRefusedLine(openerUid, openerCls));
}
void DoorOpenActRun(DoorOpenActFn fn, void* task, void* who)
{
    const DWORD t = g_doorOpenerTls;
    if (t == TLS_OUT_OF_INDEXES) { fn(task, who); return; }
    void* const prev = ::TlsGetValue(t);
    DoorOpenActNow now;
    now.cls = DoorOpenerPod(who);
    now.who = who;
    now.modRefused = 0;
    const int cancelBefore = (fn == orig_doorOpenLockAct) ? DoorCancelBytePod(who) : -1;   /* T-1623: the lock-test action's [DOOR] open refused line */
    if (now.cls == kOpenerMine) ::InterlockedIncrement64(&g_doorOpenActMine); else if (now.cls == kOpenerOther) ::InterlockedIncrement64(&g_doorOpenActOther);
    ::TlsSetValue(t, &now);
    __try { fn(task, who); }
    __finally { ::TlsSetValue(t, prev); }
    if (cancelBefore == 0) DoorRefusedNote(who, now.cls, DoorCancelBytePod(who), now.modRefused);
}
/* T-1199 fold 4 (option A): END THE OPENER'S TASK AS THE ENGINE'S LOCKED DOOR DOES. The lock-test action 0x3370B0, on a locked door,
   calls FUN_140019538(*(*(who+0x50)+0x20)) - `*(u8*)(p + 0x26D) = 1`, nothing else (build/decomp_3370b0.txt, decomp_19538.txt) - and
   returns; the task system's next look (0x50CE90) takes +0x26D as a cancel (0x50C5F0) before +0x26C (done). Transcribed, as build.cpp's
   BdHjEndPod and items.cpp's GrFinishTaskPod make the same write. ON THE ACTION'S OWN THREAD (the AI worker or the main thread), inside
   the action, where the engine's own locked branch makes it. kT1DoorTaskEnded = set now; kT1DoorTaskAgain = already set (an earlier
   refusal of this order, the cancel not yet run); kT1DoorTaskDone = the action already reported the task done (+0x26C, its own
   'door OPEN' branch) - left alone, so a done task is not turned into a cancel; kT1DoorTaskNoTask = unreadable / fault. POD ONLY. */
int DoorTaskEndPod(void* who)
{
    if (who == 0 || DoorPlausible(who) == 0) return cooptake1::kT1DoorTaskNoTask;
    __try
    {
        char* const ai = *(char* const*)((const char*)who + 0x50);
        if (ai == 0) return cooptake1::kT1DoorTaskNoTask;
        char* const p = *(char* const*)(ai + 0x20);
        if (p == 0 || DoorPlausible(p) == 0) return cooptake1::kT1DoorTaskNoTask;
        volatile unsigned char* const stop = (volatile unsigned char*)(p + 0x26D);
        if (*stop != 0) return cooptake1::kT1DoorTaskAgain;
        if (*(volatile const unsigned char*)(p + 0x26C) != 0) return cooptake1::kT1DoorTaskDone;
        *stop = 1;
        return cooptake1::kT1DoorTaskEnded;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return cooptake1::kT1DoorTaskNoTask; }
}
/* T-1704 (owner 2251): THE BASH JOB'S STEP (Task_BashDoor vt+0x10, Steam_1.0.65 0x348BB0; build/decomp_348bb0.txt). The engine runs it for
   Smash (123, 226, 290), for a plain Open on a locked door and for every other goal behind one. Before each blow it notes a crime
   against the door's owner (0x851DB0) and trains the character, and it never reads the hit's answer - so a blow refused at the hit alone
   would be a crime that did nothing, swung for ever. Under Owner only, when the character is a player's outside the owner's team, the
   step is not run at all: no swing, no crime, no damage. DoorTaskEndPod ends the bash itself; an Open order above it stays, so the
   character waits at the door and goes in once it is unlocked. Asked at every step, so by the setting at that moment. ANY THREAD. */
unsigned long long kBashStepRva = 0; static coop::AddrReg kBashStepRva_reg("BashDoorTaskStep", &kBashStepRva);   /* Steam_1.0.65 0x348BB0, 1.0.68 0x348C10 */
const unsigned char kPrologueBashStep[8] = { 0x48, 0x8B, 0xC4, 0x55, 0x57, 0x41, 0x54, 0x41 };
DoorOpenActFn orig_bashStep = 0;
void detour_bashStep(void* task, void* who)
{
    if (BasePolicyValue() == kPolicyOwner)
    {
        void* const ch = DoorOpenerCharPod(who);
        void* const piece = (ch != 0) ? BuildTaskPiece(task) : 0;
        int as = -1, os = -1;
        if (piece != 0 && PolicyBlowRefused(ch, piece, &as, &os) != 0)
        {
            PolicyBlowRefusedNote(ch, piece, as, os, 1, DoorTaskEndPod(who));
            return;
        }
    }
    orig_bashStep(task, who);
}
void detour_doorOpenAct(void* task, void* who) { DoorOpenActRun(orig_doorOpenAct, task, who); }
void detour_doorOpenLockAct(void* task, void* who) { DoorOpenActRun(orig_doorOpenLockAct, task, who); }
/* the per-door repeat count of refused opens: sixteen doors, the oldest replaced. *n = this door's refusals, *span = ms since its first.
   1 = write a line (cooptake1::RepeatSays: the 1st, 2nd, 4th, 8th ...). ANY THREAD (one slim lock, no allocation, no engine call). */
struct DoorOoRep { void* door; long n; DWORD first; };
const int kDoorOoRepCap = 16;
DoorOoRep g_doorOoRep[kDoorOoRepCap];
int g_doorOoNext = 0;
SRWLOCK g_doorOoLock = SRWLOCK_INIT;
volatile LONG g_doorOwnOnlyLines = 0;
volatile LONG64 g_doorOwnOnlyMaxPerDoor = 0;   /* the most refusals one door has had - a climbing number is a character trying again and again */
int DoorOwnOnlyRepeat(void* door, long* n, DWORD* span)
{
    const DWORD now = ::GetTickCount();
    ::AcquireSRWLockExclusive(&g_doorOoLock);
    int k = -1;
    for (int i = 0; i < kDoorOoRepCap; ++i) if (g_doorOoRep[i].door == door) { k = i; break; }
    if (k < 0)
    {
        k = g_doorOoNext; g_doorOoNext = (g_doorOoNext + 1) % kDoorOoRepCap;
        g_doorOoRep[k].door = door; g_doorOoRep[k].n = 0; g_doorOoRep[k].first = now;
    }
    *n = ++g_doorOoRep[k].n;
    *span = now - g_doorOoRep[k].first;
    if ((LONG64)*n > g_doorOwnOnlyMaxPerDoor) g_doorOwnOnlyMaxPerDoor = (LONG64)*n;
    ::ReleaseSRWLockExclusive(&g_doorOoLock);
    return cooptake1::RepeatSays(*n);
}

uintptr_t RetRva(void* ret)
{
    const uintptr_t r = (uintptr_t)ret;
    if (g_base == 0 || r < g_base || r > g_base + 0x10000000u)
    { ::InterlockedIncrement64(&g_doorRetUnreadable); return 0; }
    return r - g_base;
}

/* ============================ THE THREE DETOURS ============================ */
void detour_setDoorOpenAmount(void* door, float amount, unsigned char force)
{
    const uintptr_t ret = RetRva(_ReturnAddress());
    if (orig_setDoorOpenAmount != 0) orig_setDoorOpenAmount(door, amount, force);
    NoteDoor(door, ret, "funnel", 0);
}
unsigned char detour_openDoor(void* door)
{
    const uintptr_t ret = RetRva(_ReturnAddress());
    /* T-1199 (owner 1480; fold 1): under Owner only another non-teammate player's LOCKED door does not open for THIS GAME'S PLAYER, whether
       or not its owner is in the world - refused BEFORE the engine's open (it returns 0, the engine's "nothing opened"; nothing changes, so
       nothing is published). A door that is not locked opens and is published as under Everyone: its lock is read here and now on this game
       (DoorsLockShuts). The opener: an AI open action's own character (DoorOpenerNow) or the door panel's Open button (its return address).
       The button takes the lock off before it calls the open, so at a press the lock cannot be read any more and the door counts as locked
       (the engine offers the button to the owner's team only). Town people, raiders, other games' copies, the door applier and the purchase
       replay (g_applying) are never refused. No text is shown.
       Fold 4 (option A): a refused AI open also ends the opener's task the way the engine's locked door does (DoorTaskEndPod), so the
       order is refused once and the character stops at the shut door; the panel's Open button has no task and is only refused. */
    const int openerMine = (ret != 0 && kDoorOpenButtonRet != 0 && ret == (uintptr_t)kDoorOpenButtonRet) ? 1 : ((DoorOpenerNow() == kOpenerMine) ? 1 : 0);
    const int fromPanel = (ret != 0 && kDoorOpenButtonRet != 0 && ret == (uintptr_t)kDoorOpenButtonRet) ? 1 : 0;
    if (openerMine != 0 && PolicyDoorOpenRefused(door, (::InterlockedCompareExchange(&g_applying, 0, 0) != 0) ? 1 : 0, openerMine,
                                                 (fromPanel != 0) ? 1 : DoorsLockShuts(door)) != 0)
    {
        const long long n = ::InterlockedIncrement64(&g_doorOwnOnlyRefused);
        DoorOpenerMarkRefused();   /* T-1623: this refusal's cancel is not the engine's lock */
        int task = cooptake1::kT1DoorTaskPanel;
        if (cooptake1::DoorRefusalEndsTask(1, fromPanel, (DoorOpenerNow() == kOpenerMine) ? 1 : 0) != 0)
        {
            task = DoorTaskEndPod(DoorOpenerWho());
            if (task == cooptake1::kT1DoorTaskEnded) ::InterlockedIncrement64(&g_doorOwnOnlyTaskEnded);
            else if (task == cooptake1::kT1DoorTaskAgain) ::InterlockedIncrement64(&g_doorOwnOnlyTaskAgain);
            else if (task == cooptake1::kT1DoorTaskDone) ::InterlockedIncrement64(&g_doorOwnOnlyTaskDone);
            else ::InterlockedIncrement64(&g_doorOwnOnlyNoTask);
        }
        long perDoor = 0;
        DWORD spanMs = 0;
        (void)DoorOwnOnlyRepeat(door, &perDoor, &spanMs);
        if (cooptake1::DoorRefusalSays(task, perDoor) != 0 && ::InterlockedIncrement(&g_doorOwnOnlyLines) <= 24
            && ::InterlockedCompareExchange(&g_doorLogInFlight, 1, 0) == 0)
        {
            char b[560];
            _snprintf(b, 559, "[DOOR] open refused door=%p ret=0x%llX by=%s task=%s n=%lld thisDoor=%ld in %lu ms - Owner only: another player's locked door"
                              " (not a teammate's), its owner in the world or not, opened by this game's player; the"
                              " engine's open did not run%s", door, (unsigned long long)ret, fromPanel != 0 ? "panel" : "ai-open",
                      task == cooptake1::kT1DoorTaskPanel ? "none" : (task == cooptake1::kT1DoorTaskEnded ? "ended" : "unread"),
                      n, perDoor, (unsigned long)spanMs,
                      task == cooptake1::kT1DoorTaskEnded ? "; the order is ended as at a locked door (its impossible flag)"
                          : (task == cooptake1::kT1DoorTaskNoTask ? "; the opener's task could not be read - the action will try again" : ""));
            b[559] = 0;
            DebugLog(b);
            ::InterlockedExchange(&g_doorLogInFlight, 0);
        }
        return 0;
    }
    DrFactsBefore(door);
    const unsigned char rc = (orig_openDoor != 0) ? orig_openDoor(door) : 0;
    NoteDoor(door, ret, "openDoor", 0);
    return rc;
}
unsigned char detour_closeDoor(void* door)
{
    const uintptr_t ret = RetRva(_ReturnAddress());
    DrFactsBefore(door);
    const unsigned char rc = (orig_closeDoor != 0) ? orig_closeDoor(door) : 0;
    NoteDoor(door, ret, "closeDoor", 0);
    /* A close that did nothing is how the NPC lock action 0x337630 begins on a door that is already shut; its
       lock write follows and no detour sees it, so the door's row is marked and the next tick compares its lock
       word (DoorLockSweepRow).  Only a door with a DoorLock can be locked and only a door with a live row can be
       compared, so a no-op close on any other door marks nothing and costs no tick. */
    if (rc == 0 && ::InterlockedCompareExchange(&g_applying, 0, 0) == 0 && DoorHasLockPod(door) != 0)
    {
        DoorRow* r = RowByDoor(door);
        if (r != 0)
        {
            ::InterlockedExchange(&r->lockSweep, 1);
            ::InterlockedExchange(&g_doorLockSweepPending, 1);
            ::InterlockedExchange(&g_dirty, 1);
        }
    }
    return rc;
}
/* T-160: THE TWO ENGINE PATHS THAT CHANGE A LOCK WITHOUT MOVING THE DOOR.  lockButton is the player's
   lock press; lockDoor is DoorStuff::update's re-lock when a closing door lands with wantsToLock set.
   Without them a lock pressed on a shut door would never be seen at all - the funnel only runs when a
   door moves.
   Under Owner only a press on another non-teammate player's door is not run (it would lock the owner's door, or take their lock off):
   the engine offers the button to the owner's team only, and this holds for a press that comes all the same (the doortest lever). */
void detour_lockDoor(void* door)
{
    const uintptr_t ret = RetRva(_ReturnAddress());
    const int ours = (door != 0 && ::InterlockedCompareExchangePointer((void* volatile*)&g_playLandedDoor, 0, door) == door) ? 1 : 0;
    if (orig_lockDoor != 0) orig_lockDoor(door);
    if (ours != 0) ::InterlockedIncrement64(&g_doorRelockOurs);
    NoteDoor(door, ret, "lockDoor", ours);
}
void detour_lockButton(void* door, void* panelLine)
{
    const uintptr_t ret = RetRva(_ReturnAddress());
    if (PolicyDoorOpenRefused(door, (::InterlockedCompareExchange(&g_applying, 0, 0) != 0) ? 1 : 0, 1, 1) != 0)
    {
        const long long n = ::InterlockedIncrement64(&g_doorOwnOnlyLockPress);
        if (cooptake1::RepeatSays((long)n) != 0)
        {
            char b[200];
            _snprintf(b, 199, "[DOOR] lock press refused door=%p n=%lld - Owner only: another player's door (not a teammate's); its lock is unchanged", door, n);
            b[199] = 0;
            DebugLog(b);
        }
        return;
    }
    DrFactsBefore(door);
    if (orig_lockButton != 0) orig_lockButton(door, panelLine);
    NoteDoor(door, ret, "lockButton", 0);
}

/* ============================ IS THE ENGINE STILL HOLDING THIS DOOR? ============================
   review-p8e C-1.  items.cpp settled this for the box road and the door road did not have it: a
   __try-guarded read-back of a Building* is NOT enough, because a building the engine has DEACTIVATED
   but not destroyed still reads back its own instance id and passes every such test (F544 measured a
   resolve of a box in a zone that had unloaded 56 s earlier).  The only test that says THE ENGINE
   STILL HAS THIS OBJECT is membership in the engine's own walk of active zones, and it dereferences
   nothing - a pointer compare.  The door registry makes TWO virtual calls through every stored
   pointer on every dirty tick (isGate, vtable +0x3D8, and getPosition, +0x40, both inside the key
   re-derivation), so the walk test comes FIRST, before any of them.
   TWO CANDIDATES, AND THAT IS NOT BELT AND BRACES.  containers.md "Doors and gates" records that
   whether a DoorStuff appears in the ZoneMapContent::things walk AT ALL is NOT ESTABLISHED, and the
   safe enumeration the engine itself uses is parent building -> its doors array.  So a row carries
   the building it was born on as well, and either pointer being listed proves the door is in a live
   zone.  `activeVia[door,owner]` is what settles that open question, in one run, for free: door > 0
   says a DoorStuff IS walked; door == 0 with owner > 0 says only the parent is.
   A ROW THAT FAILS BOTH IS DROPPED, NOT WRITTEN.  Same rule as the box cache's `boxCacheNotListed`:
   the walk can also fall short (LoadedBuildings truncates at 64 zones, 20,000 things or 4096
   buildings, and says so through `walkTruncated`), and a row refused for that reason is a door this
   game stops correcting until its next funnel call re-registers it - which is the price of never
   calling through a pointer the engine has let go. */
int DoorRowStillActive(DoorRow* r)
{
    if (ObjectStillActive(r->door) != 0) { ++g_doorActiveViaDoor; return 1; }
    {
        void* owner = r->owner;
        if (owner != 0 && owner != r->door && ObjectStillActive(owner) != 0)
        {
            /* P15 fold 1 (review-p15 CRASH 1b): A LIVE OWNER IS NOT A LIVE DOOR.  setDestroyed(1) deletes a building's doors while the
               building itself stays active (GameWorld::destroy 0x798F50, "door in setDestroyed"), so the owner route used to pass a row
               whose door had just been freed, and DoorPlausible passes on a just-freed object.  The owner route now holds only while
               the owner's own door array still lists this door.  DoorsForgetOwner drops such rows before the flip; this is the second
               line for a flip it did not see. */
            if (DoorOwnerListsPod(owner, r->door) != 0) { ++g_doorActiveViaOwner; return 1; }
            ++g_doorOwnerRouteRefused;
        }
    }
    return 0;
}
/* T-1400 (F1184 design C): the same test, answered UNSURE instead of "not active" when the building list could not settle
   (ItBoxWalkNow's unsettled end lists nothing). The five drop sites ask this one: on unsure the entry is neither dropped nor used
   that tick (unsureSkips), and the site is asked again. */
long long g_doorUnsureSkips = 0;
int DoorRowActiveAnswer(DoorRow* r)
{
    if (DoorRowStillActive(r) != 0) return coopdoor::kDoorActiveYes;
    return coopdoor::DoorActiveAnswer(0, ObjectWalkUnsettled());
}
/* Free the row.  `ready` falls first, so no other reader can take the key while the pointer is being
   cleared, and the pointer is cleared with the interlocked store RowFor's claim expects. */
void DropRow(DoorRow* r)
{
    ::InterlockedExchange(&r->ready, 0);
    ::InterlockedExchangePointer(&r->door, 0);
    r->owner = 0;
}
/* The held entry for a key, without touching its eviction stamp. */
DoorHeldRow* HeldPeek(const char* key)
{
    for (int i = 0; i < kDoorHeldCap; ++i)
        if (g_held[i].used != 0 && std::strcmp(g_held[i].key, key) == 0) return &g_held[i];
    return 0;
}
/* WHAT HAPPENS TO A HOLDER WORD ON THIS GAME, one line per event naming the door.  THE BUDGET IS PER KEY, as P060's is: a key with a
   held entry prints at most kDoorWordLinePerKey lines, so one town's doors cannot spend the line a gate needs; a key naming a gate
   (coopdoor::DoorKeyNamesGate) prints within that budget whatever the session total says and does not spend the total; every other
   line also needs room in the session total of kDoorWordLineBudget (coopdoor::DoorWordLinePrints).  What is refused is counted
   (word[...linesSuppressed] on the reload line).  The call is claimed as the give-up line's is, because DebugLog is not thread-safe. */
const LONG kDoorWordLineBudget = 40;
const LONG kDoorWordLinePerKey = 4;
void DoorWordLine(const char* key, int state, const char* what)
{
    DoorHeldRow* h = HeldPeek(key);
    const int isGate = coopdoor::DoorKeyNamesGate(key);
    const long keyLines = (h != 0) ? (long)::InterlockedIncrement(&h->wordLines) : 0;
    const long total = (h != 0 && isGate != 0) ? 0 : (long)::InterlockedIncrement(&g_doorWordLines);
    if (coopdoor::DoorWordLinePrints((h != 0) ? 1 : 0, keyLines, total, isGate, kDoorWordLinePerKey, kDoorWordLineBudget) == 0
        || ::InterlockedCompareExchange(&g_doorLogInFlight, 1, 0) != 0)
    { ::InterlockedIncrement64(&g_doorWordLinesSuppressed); return; }
    {
        char b[320];
        _snprintf(b, 319, "[DOOR] holder word key=%s state=%d: %s", key, state, what);
        b[319] = 0;
        DebugLog(b);
    }
    ::InterlockedExchange(&g_doorLogInFlight, 0);
}
/* A ROW THE ACTIVE-ZONE CHECK REFUSED IS DROPPED - and when the holder's word for its door is stored here, the word is marked to look
   its door up again through the parent building (DoorResolveByKey) when it is next due: the check can refuse a door that is still
   loaded (a truncated walk), and unmarked the word would wait for the engine to move the door before it applied. */
void DrOwedNoteDrop(const char* key);   /* T-1400: beside the owed keys (DrRecNoDoor) */
int DrMarkJudge(const std::string key, const std::set<int>* newly, int inLay);   /* a door change nobody could store, judged again (beside DrLostSettle) */
void DropRowKeepWord(DoorRow* r)
{
    DrOwedNoteDrop(r->key);   /* T-1400: a dropped entry whose door has a record in a laid area is owed - looked for by its key on the next event */
    DoorHeldRow* h = HeldPeek(r->key);
    if (h != 0 && coopdoor::DoorDropMarksReFind((long)h->state) != 0)
    {
        ::InterlockedExchange(&h->reFind, 1);
        ++g_doorWordDroppedWithRow;
        DoorWordLine(r->key, (int)h->state, "its door row was dropped by the active-zone check - the door is looked up again when"
                     " the word is next due");
        ::InterlockedExchange(&g_dirty, 1);
    }
    DropRow(r);
}

/* ============================ P8o: KEY -> DOOR, THE LONG WAY ROUND (T236g) ============================
   A row used to be created only by this game's own setDoorState detours - before this function, NoteDoor
   was RowFor's only caller - so a holder whose zone had reloaded had NO row for the key its peer
   reported: 24 reports were booked lastActor.unnameable and dropped, and the two games disagreed about
   that door for about 100 s.  This is the capability that was missing - name a live door from a key
   alone - and it is asked ONLY when an actor report has arrived for a key no row answers.
   MAIN THREAD, AND IT MAKES NO VIRTUAL CALL AT ALL (P8o-b, review-p8o H-1).  It walks a MEMO, and the
   off-thread zoneDeactivate detour in items.cpp documents the window where a worker frees an object the
   main thread's still-current-looking list contains; SEH catches a fault but NOT a call through a mapped
   garbage vtable slot, which is the use-after-free class this project has paid for twice.  So: the
   position comes from the +0x48 field through the one key builder's POD mode, and whether a key names a
   gate is read off THE KEY and never asked of the object.  Every read here is a plain read under SEH.
   IT ADDS NO WALK.  ObjectActiveBuildingCount is the box road's own memoised loaded-buildings list -
   the same one DoorRowStillActive tests against - so at most one walk happens per generation however
   many keys ask.  THE COST, HONESTLY: per building ONE POD snapshot of the door array, and the count is
   0 for most of them; per candidate door four checks and, for a NON-GATE key, one key build and one
   strcmp.  FOR A GATE KEY IT IS ONE KEY BUILD PER LISTED BUILDING - the gate key is the gateway
   building's own key plus a word, so each building has to be named to be ruled out - and that loop stops
   at the building that matches (review-p8o L-2).  The tick asks for at most one key (review-p8o M-3).
   EVERY SPECULATIVE KEY BUILD PASSES countIt = 0 (review-p8o M-4), so doorKeyUnbuildable, the builder's
   own refusal split and keySidHashed keep counting real doors at the detours and not candidates here.
   ON SUCCESS THE ROW IS MADE AS NoteDoor MAKES IT - RowFor with the key, the gate flag and the owner
   building - and NOTHING ELSE IS DECIDED HERE: the caller's existing adopt path (DoorRecvDecide,
   ApplyToRow) runs unchanged on the row this returns.
   IT SITS HERE, below DropRow, and not beside RowByKey where it started: it needs DropRow for the
   recycled-address row (review-p8o M-2), and this tree does not forward-declare a thing inside the
   namespace that defines it.
   EVERY EXIT BOOKS ONE COUNTER, so asked == found + missedNoBuilding + missedNoDoor + refusedChecks,
   and the readout can check it. */
DoorRow* DoorResolveByKey(const char* key)
{
    int i, n, isGateKey;
    int sawRefusedCheck = 0;
    int gateBuildingSeen = 0;
    ++g_doorResolveAsked;
    if (key == 0 || key[0] == 0) { ++g_doorResolveRefusedChecks; return 0; }
    isGateKey = DoorKeyIsGate(key);
    n = ObjectActiveBuildingCount();
    if (n <= 0) { ++g_doorResolveMissedNoBuilding; return 0; }
    for (i = 0; i < n; ++i)
    {
        void* b = ObjectActiveBuildingAt(i);
        void* elems[kDoorArrayMax];
        int cnt = 0, raw = 0, lim, j;
        /* review-p8o L-2: A GATE KEY NAMES ONE BUILDING, so the walk stops at it - the previous pass
           set this flag and there is nothing left for the remaining buildings to answer. */
        if (isGateKey != 0 && gateBuildingSeen != 0) break;
        if (b == 0) continue;
        if (isGateKey != 0)
        {
            /* A GATE KEY IS THE GATEWAY BUILDING'S OWN KEY PLUS THE WORD, so the building is named
               directly - and doors[0] is then the only answer the key can have, because every leaf of
               one gateway shares that single key.  A gateway with more than one leaf is counted as
               ambiguous below rather than guessed at twice.  THE BUILDING'S KEY IS BUILT IN POD MODE
               AND UNCOUNTED: a listed building is exactly the kind of pointer H-1 is about. */
            char bkey[kDoorKeyCap];
            bkey[0] = 0;
            if (ObjectPositionKey(b, bkey, kDoorKeyCap, "gate", 3, 1) == 0) continue;   /* P8o-c: countIt 3 books nothing */
            if (std::strcmp(bkey, key) != 0) continue;
            gateBuildingSeen = 1;
        }
        if (DoorArrayPod(b, elems, kDoorArrayMax, &cnt, &raw) == 0) continue;
        if (cnt <= 0) continue;
        lim = (isGateKey != 0) ? 1 : cnt;
        for (j = 0; j < lim; ++j)
        {
            void* d = elems[j];
            void* parent = 0;
            char again[kDoorKeyCap];
            int st = 0, doa = 0, lk = 0, wants = 0, broken = 0;
            int plausible, stateOk, parentOk, keyEqual, verdict;
            if (d == 0) continue;
            /* THE ORDER MATTERS AND IT IS THE FIRST RULE OF THIS PROJECT: nothing is read out of this
               pointer until DoorPlausible has looked at its vtable slot (review-p8e C-1), and the key
               is built last because it is the most work. */
            plausible = DoorPlausible(d);
            stateOk   = (plausible != 0 && DoorReadPod(d, &st, &doa, &lk, &wants, &broken) != 0) ? 1 : 0;
            parentOk  = (stateOk != 0 && DoorParentPod(d, &parent) != 0 && parent == b) ? 1 : 0;
            again[0] = 0;
            if (isGateKey != 0)
            {
                /* THE GATE BUILDING'S KEY HAS ALREADY MATCHED, EXACTLY, and for a gate that key IS the
                   door's key - DoorKeyBuild builds it from the gateway and never from the leaf.  So
                   nothing is asked of the door here, and isGate (a virtual) is not called. */
                keyEqual = parentOk;
                if (keyEqual != 0)
                { std::strncpy(again, key, kDoorKeyCap - 1); again[kDoorKeyCap - 1] = 0; }
            }
            else
            {
                /* A NON-GATE KEY IS BUILT FROM THE DOOR ITSELF, in the non-gate shape, for every
                   candidate - and a gate door's non-gate-shaped key can never equal a non-gate key, so
                   asking the object whether it is a gate buys nothing and costs a virtual call. */
                keyEqual = (parentOk != 0
                            && ObjectPositionKey(d, again, kDoorKeyCap, "", 3, 1) != 0   /* P8o-c: countIt 3 books nothing */
                            && std::strcmp(again, key) == 0) ? 1 : 0;
            }
            verdict = coopdoor::DoorResolveAccept(plausible, stateOk, parentOk, keyEqual);
            if (verdict == coopdoor::kDoorResolveRefusedCheck) { sawRefusedCheck = 1; continue; }
            if (verdict != coopdoor::kDoorResolveAccept) continue;   /* a live door, but not this key's */
            {
                DoorRow* r = RowFor(d, again, isGateKey, b);
                /* review-p8o M-2: RowFor MATCHES AN EXISTING ROW BY POINTER FIRST, and an address the
                   engine has recycled can carry a live row whose key is the door that USED to be here.
                   Such a row would be adopted under the wrong name, so it is dropped - the same answer
                   ApplyToRow gives a row whose key no longer rebuilds - and remade for this key. */
                if (r != 0 && std::strcmp(r->key, key) != 0)
                {
                    ++g_doorResolveRecycledRow;
                    DropRow(r);
                    r = RowFor(d, again, isGateKey, b);
                    if (r != 0 && std::strcmp(r->key, key) != 0) r = 0;
                }
                /* A ROW THAT COULD NOT BE SEATED IS A REFUSAL OF THIS CANDIDATE and is booked as one;
                   a full table stays separable because overflow.rows counts that cause alone. */
                if (r == 0) { sawRefusedCheck = 1; continue; }
                if (isGateKey != 0 && raw > 1) ++g_doorResolveGateMultiLeaf;
                ++g_doorResolveFound;
                ::InterlockedExchange(&g_dirty, 1);
                return r;
            }
        }
    }
    if (isGateKey != 0 && gateBuildingSeen == 0) { ++g_doorResolveMissedNoBuilding; return 0; }
    if (sawRefusedCheck != 0) { ++g_doorResolveRefusedChecks; return 0; }
    ++g_doorResolveMissedNoDoor;
    return 0;
}

/* ============================ THE APPLY ============================
   MAIN THREAD, and behind EngineWritesBlocked() - the same predicate ClockWorldLive() asks, so a
   state arriving inside a world load or a teardown WAITS instead of writing into a world that is
   being built or freed.  setDoorState 0x298FC0 writes +0x380 and tail-jumps into the funnel, which
   snaps the amount, moves the Ogre node and every physics actor and crosses the openness threshold -
   so NavMesh::setDoorState 0x3A5F30 fires and the receiving game's PATHING follows (read-doors 5.2).
   IT SNAPS: no swing, no sound.  The two-tier animated applier read-doors 5.3 describes is NOT in
   this build - the REFUSED list in build/prep-p8e.md says why.
   `reason`: 1 = the first time this game hears about the door, 2 = a forced open from physics setup,
   3 = a local writer moved a door this game does not hold.  Three events, three numbers, one apply. */
/* P8n: WHO HOLDS THIS DOOR'S PATCH OF MAP.  A VIRTUAL CALL through the stored pointer (getPosition,
   vtable +0x40) followed by items.cpp's own area verdict, so it may only be asked AFTER
   DoorRowStillActive has passed (review-p8e C-1), and it is asked only when the answer changes what
   happens - never on the agreement path, which must stay free.
   1 = this game holds it, 0 = it does not, -1 = the position could not be read. */
int DoorWeHold(DoorRow* r)
{
    float pos[3];
    pos[0] = 0; pos[1] = 0; pos[2] = 0;
    if (DoorPosPod(r->door, pos) == 0) return -1;
    return (AreaVerdictForDoor(pos) == 1) ? 1 : 0;
}

/* P8n-c (review-p8n-b M-2): WHICH OF THE FOUR ANSWERS THIS GAME HAS ABOUT THE DOOR A HOLDER WORD
   NAMES.  Same discipline as DoorWeHold - the engine's own active-zone walk first, then the guarded
   virtual read of the position, then items.cpp's own verdict - but it reports a LOADING picture as
   loading instead of as a settled "mine", which is the whole of M-2(a).  Every way of failing to ask
   the question is one answer, kDoorAreaUnanswerable, and the caller stores the word for it. */
int DoorAreaForRow(DoorRow* rr)
{
    float rpos[3];
    if (rr == 0 || DoorRowStillActive(rr) == 0 || DoorPlausible(rr->door) == 0)
        return coopdoor::kDoorAreaUnanswerable;
    rpos[0] = 0; rpos[1] = 0; rpos[2] = 0;
    if (DoorPosPod(rr->door, rpos) == 0) return coopdoor::kDoorAreaUnanswerable;
    return AreaVerdictForDoorSettled(rpos);
}

/* P8n-b (review-p8n M-2): TAKE THE PENDING REPORT, ONCE.  1 = this call is the one that consumed it,
   so exactly one counter is raised for exactly one arriving report. */
int DoorTakePending(DoorHeldRow* h)
{
    return (::InterlockedExchange(&h->pendingActor, 0) != 0) ? 1 : 0;
}

/* P8n-b (review-p8n M-2): EVERY EXIT ABOVE THE ADOPT BLOCK RESOLVES THE PENDING REPORT, and each one
   resolves it TERMINALLY - a report left pending on a path that books nothing is a report the
   `received` identity cannot account for, and re-deciding it next tick on the same unusable row would
   have booked it twice or never.  Which bucket, and why, per exit:
     - the applier was REFUSED at install (its prologue did not match) - that is true for the whole
       run, so the report can never be adopted here: rowUnusable;
     - the row gave up after three corrections that did not take - the engine is refusing our writes
       on this door, so adopting a state we cannot write is a claim we cannot keep: rowUnusable;
     - a guarded read of the door faulted - this game cannot act on the row this tick and has no
       standing to serialise anybody's report: rowUnusable;
     - the engine's own active-zone walk no longer lists the row, or the key no longer rebuilds: the
       row is DROPPED, which is exactly what `unnameable` means - this game can no longer name that
       door - and it is the same book the tick loop makes when RowByKey finds nothing. */
/* T-160: THE HOLDER'S LOCK WORD, APPLIED WITH THE ENGINE'S OWN LOCK WRITES.  Called once the two
   games agree about OPEN / CLOSED (midSwing 0), or for a word that arrived during a swing (midSwing 1,
   coopdoor::DoorLockMidSwing: a moving door takes the steps of an open one); the row has passed the active-zone walk and the key re-derivation, and
   the lock is to be applied.  One write per step (coopdoor::DoorLockStep), the door re-read
   after each and the row given the word the write left - so the unseen-lock test never takes this game's own
   apply for a local write.  A step that leaves the word unchanged ends the visit as ineffective, and
   kDoorLockGiveUpN such visits in a row stop the lock correction on this row until the two games agree about
   the lock again (lesson 14).  Returns a coopdoor::kDoorLockStuck* reason; kDoorLockStuckNone = applied or
   still on its way. */
int DoorApplyLock(DoorRow* r, DoorHeldRow* h, int midSwing)
{
    int n, lockRefused = 0;
    if (DoorHasLockPod(r->door) == 0) return coopdoor::kDoorLockStuckNoLock;
    for (n = 0; n < coopdoor::kDoorLockStepsPerVisit; ++n)
    {
        int s = 0, d = 0, l = 0, w = 0, b = 0;
        if (DoorReadPod(r->door, &s, &d, &l, &w, &b) == 0) { ++g_doorReadFault; return coopdoor::kDoorLockStuckNone; }
        {
            const int before = coopdoor::DoorLockWord(l, w);
            const int step = coopdoor::DoorLockStepAfterRefusal(
                coopdoor::DoorLockStep((midSwing != 0 && coopdoor::DoorStateIsTerminal(s) == 0) ? coopdoor::kDoorOpen : s, before,
                                       midSwing != 0 ? coopdoor::DoorSwingHeardWord(s, before, (int)h->locked) : (int)h->locked), s, lockRefused);
            if (step == coopdoor::kDoorLockStepNone)
            {
                ++g_doorLockApplied;
                ::InterlockedExchange(&r->lockIneffective, 0);
                return coopdoor::kDoorLockStuckNone;
            }
            if (step == coopdoor::kDoorLockStepWait) { ::InterlockedExchange(&g_dirty, 1); return coopdoor::kDoorLockStuckNone; }
            if ((step == coopdoor::kDoorLockStepLock && g_lockDoor == 0)
                || (step == coopdoor::kDoorLockStepUnlock && g_unlockDoor == 0))
                return coopdoor::kDoorLockStuckNoCall;
            ApplyLockPod(step, r->door);
            if ((step == coopdoor::kDoorLockStepLock || step == coopdoor::kDoorLockStepSetLocked) && g_updateGateCode != 0)
                DoorGateCodePod(r->door);
            if (step == coopdoor::kDoorLockStepLock) ++g_doorLockLocks;
            else if (step == coopdoor::kDoorLockStepUnlock) ++g_doorLockUnlocks;
            else if (step == coopdoor::kDoorLockStepClearWants) ++g_doorLockWantsCleared;
            else ++g_doorLockSetLocked;
            {
                int s2 = 0, d2 = 0, l2 = 0, w2 = 0, b2 = 0;
                if (DoorReadPod(r->door, &s2, &d2, &l2, &w2, &b2) == 0) { ++g_doorReadFault; return coopdoor::kDoorLockStuckNone; }
                ::InterlockedExchange(&r->locked, (long)coopdoor::DoorLockWord(l2, w2));
                if (swreportlog::DoorUnlockDue(step == coopdoor::kDoorLockStepUnlock ? 1 : 0, (long)before, (long)coopdoor::DoorLockWord(l2, w2)) != 0)
                    DoorUnlockSay(r->key, (long)before, (long)coopdoor::DoorLockWord(l2, w2), (long)h->locked);   /* T-1623 */
                if (coopdoor::DoorLockWord(l2, w2) == before)
                {
                    /* lockDoor refused a CLOSED door that has not settled: the next step is the direct lock write
                       (coopdoor::DoorLockStepAfterRefusal), not an ineffective visit. */
                    if (step == coopdoor::kDoorLockStepLock && s2 == coopdoor::kDoorClosed && lockRefused == 0)
                    { lockRefused = 1; continue; }
                    ++g_doorLockIneffective;
                    if (::InterlockedIncrement(&r->lockIneffective) >= coopdoor::kDoorLockGiveUpN)
                    {
                        ::InterlockedExchange(&r->lockGaveUp, 1);
                        ::InterlockedExchange(&r->lockIneffective, 0);
                        ++g_doorLockGaveUp;
                        DebugLog(std::string("[DOOR] the lock of '") + r->key + "' did not move for the engine's"
                                 " own lock writes three visits in a row - left as it is until the two games agree"
                                 " about it (doorLockGaveUp)");
                        return coopdoor::kDoorLockStuckGaveUp;
                    }
                    ::InterlockedExchange(&g_dirty, 1);   /* revisited until it takes, gives up or is stuck */
                    return coopdoor::kDoorLockStuckNone;
                }
            }
        }
    }
    ::InterlockedExchange(&g_dirty, 1);
    return coopdoor::kDoorLockStuckNone;
}

/* THE LOCK SWEEP OF ONE LIVE ROW (coopdoor::DoorLockSweepQueues): a row a no-op close marked, whether or not the
   other game has ever named the door.  The same order as ApplyToRow - the active-zone walk first, then the read,
   and the key re-derived (two virtual calls) only for a row whose word moved - and the same writes as its
   unseen-lock branch, so a door the other game has named is not queued twice. */
void DoorLockSweepRow(DoorRow* r)
{
    int state = 0, doa = 0, locked = 0, wants = 0, broken = 0, word;
    {
        const int act = DoorRowActiveAnswer(r);   /* T-1400: unsure - kept, and swept again on the next tick */
        if (act == coopdoor::kDoorActiveUnsure)
        {
            ++g_doorUnsureSkips;
            ::InterlockedExchange(&r->lockSweep, 1); ::InterlockedExchange(&g_doorLockSweepPending, 1); ::InterlockedExchange(&g_dirty, 1);
            return;
        }
        if (act != coopdoor::kDoorActiveYes) { ++g_doorDroppedInactive; DropRowKeepWord(r); return; }
    }
    if (DoorPlausible(r->door) == 0) return;
    if (DoorReadPod(r->door, &state, &doa, &locked, &wants, &broken) == 0) { ++g_doorReadFault; return; }
    word = coopdoor::DoorLockWord(locked, wants);
    if (coopdoor::DoorLockSweepQueues(state, (int)r->state, word, (int)r->locked) == 0) return;
    {
        char again[kDoorKeyCap];
        int gate = 0;
        again[0] = 0;
        if (DoorKeyBuild(r->door, again, kDoorKeyCap, &gate, 0) == 0 || std::strcmp(again, r->key) != 0)
        { ++g_doorRowRecycled; DropRow(r); return; }
    }
    ::InterlockedExchange(&r->locked, (long)word);
    ::InterlockedExchange(&r->localWrite, 1);
    /* a lock word found before the door's lay is engine work: taken into its facts before any held change (DoorsTick's record step, before the
       drain), never held - unless the lay ended with the link: then it is a change of play (an unlock job, a picked lock), measured from them */
    if (r->recLaid == 0 && DrBreakMeasured(r) == 0) r->recBaseHave = 0;
    ++g_doorLockUnseenLocal;
    QueueOut(r->key, state, word, 1, "the engine / unknown (a lock word no detour saw, found by the lock sweep)");
}

int ApplyToRow(DoorRow* r, DoorHeldRow* h, int reason)
{
    if (g_setterOk == 0 || g_setDoorState == 0)
    { ++g_doorApplyNoSetter; if (DoorTakePending(h) != 0) ++g_doorActorRowUnusable; return 0; }
    if (r->gaveUp != 0) { if (DoorTakePending(h) != 0) ++g_doorActorRowUnusable; return 0; }
    /* FIRST, AND BEFORE EVERY READ AND EVERY CALL BELOW (review-p8e C-1).  The key re-derivation
       further down is itself the unsafe operation - it makes two virtual calls through this stored
       pointer - so it can never be what establishes the pointer is safe to use. */
    {
        const int act = DoorRowActiveAnswer(r);
        if (act == coopdoor::kDoorActiveUnsure)
        {   /* T-1400: kept, nothing read through it; a pending report stays pending and the tick asks again */
            ++g_doorUnsureSkips;
            ::InterlockedExchange(&g_dirty, 1);
            return 0;
        }
        if (act != coopdoor::kDoorActiveYes)
        {
            ++g_doorDroppedInactive;
            if (DoorTakePending(h) != 0) ++g_doorActorUnnameable;
            DropRowKeepWord(r);
            return 0;
        }
    }
    if (DoorPlausible(r->door) == 0)
    { if (DoorTakePending(h) != 0) ++g_doorActorRowUnusable; return 0; }
    {
        int state = 0, doa = 0, locked = 0, wants = 0, broken = 0;
        if (DoorReadPod(r->door, &state, &doa, &locked, &wants, &broken) == 0)
        { ++g_doorReadFault; if (DoorTakePending(h) != 0) ++g_doorActorRowUnusable; return 0; }
        /* AND THEN the key is re-derived and compared, as a SECOND test and not the first one: the
           walk test above has already established that the engine still has this object, so the two
           virtual calls in here are safe to make.  It answers the other question - is this the same
           DOOR - which membership in the walk cannot: an address recycled by another live building
           passes the walk and fails this.  A row whose key no longer rebuilds is FREED, never
           written. */
        {
            char again[kDoorKeyCap];
            int gate = 0;
            again[0] = 0;
            if (DoorKeyBuild(r->door, again, kDoorKeyCap, &gate, 0) == 0 || std::strcmp(again, r->key) != 0)
            {
                ++g_doorRowRecycled;
                if (DoorTakePending(h) != 0) ++g_doorActorUnnameable;
                DropRow(r);
                return 0;
            }
        }
        /* ---- P8n STEP 1: AN ACTOR REPORT FROM THE PEER, CONSUMED EXACTLY ONCE.  Only the holder
           serialises, so the report is adopted here or it is dropped here, and either way the
           pending flag falls - a report that stayed pending would be re-decided every tick. ---- */
        if (h->pendingActor != 0)
        {
            const int weHoldIt = DoorWeHold(r);
            const int what = coopdoor::DoorRecvDecide(coopdoor::kDoorOriginActor, weHoldIt);
            ::InterlockedExchange(&h->pendingActor, 0);
            if (what == coopdoor::kDoorRecvAdopt)
            {
                /* THE HOLDER ADOPTS AND REPUBLISHES.  Adopting makes the reported state this game's
                   own answer for the door; the apply below then makes this game's engine agree, and
                   the republish is what lets every other game - the reporter included - stop. */
                ::InterlockedExchange(&h->state, (long)h->actorState);
                ::InterlockedExchange(&h->ofRecord, 0);
                if (coopdoor::DoorLockWordValid((int)h->actorLocked) != 0)
                    ::InterlockedExchange(&h->locked, h->actorLocked);
                ::InterlockedExchange(&r->localWrite, 0);
                ::InterlockedExchange(&r->holderWord, 1);
                ::InterlockedExchange(&r->lockGaveUp, 0);
                ::InterlockedExchange(&r->lockStuck, 0);
                QueueOut(r->key, (int)h->actorState, (int)h->locked, 0, "another game (its actor report, adopted here as the holder)");
                ++g_doorAdopted;
                /* P8n-b (review-p8n M-1): AND THE APPLY BELOW IS BOOKED AS THE HOLDER'S WORD.  `reason`
                   is computed by the caller from r->holderWord BEFORE this adopt can set it, so every
                   holder adopt-apply was landing in the arrival span and appliedHolderWord could not
                   see an adoption at all.  A forced open from physics setup still outranks it (F633),
                   which is why reason 2 is left alone.  The identity
                   doorApplied = onArrival + reapplyAfterForcedOpen + appliedHolderWord therefore holds
                   with an adoption counted as the holder's word, which is what the docs say it is. */
                if (reason != 2) reason = 3;
            }
            else ++g_doorActorIgnoredNotHolder;
        }
        /* P8n: NOTHING HAS BEEN HEARD ABOUT THIS DOOR YET.  The row was visited only so the actor
           report above could be consumed - there is no holder answer to compare a live state against,
           and the terms the apply reasons are told apart by must survive untouched until there is. */
        if (h->state != 0 && h->state != 1) return 0;
        /* ---- P8n STEP 2: THE DECISION, made by src/common/doorsync.h and not by this file. ---- */
        {
            coopdoor::DoorDecideIn in;
            int act = 0;
            in.liveState   = state;
            in.holderState = (int)h->state;
            in.localWrite  = (int)r->localWrite;
            in.forcedOpen  = (int)r->forcedOpen;
            in.weHold      = -1;
            in.gaveUp      = (int)r->gaveUp;
            in.gaveUpChurn = (int)r->gaveUpChurn;
            act = coopdoor::DoorDecide(in);
            /* kDoorActReport is the ONLY verdict that depends on who holds the door, so the verdict
               is asked there and nowhere else rather than being computed up front and carried. */
            if (act == coopdoor::kDoorActReport)
            {
                in.weHold = DoorWeHold(r);
                act = coopdoor::DoorDecide(in);
            }
            /* T-160: THE STATES AGREE - NOW THE LOCK.  The same last-actor rule decides it
               (coopdoor::DoorLockDecide), and agreement is only agreement when the lock agrees too. */
            if (act == coopdoor::kDoorActNothing && state == (int)h->state)
            {
                const int word = coopdoor::DoorLockWord(locked, wants);
                /* A LOCK NO DETOUR SAW (coopdoor::DoorLockUnseenWrite).  The row holds the word this game last
                   saw or wrote, so a live word that differs is this game's own world - the NPC lock action
                   0x337630 locking a door that was already shut is the known writer.  It is a local change
                   like a hooked one: queued (for the holder, or as the holder's word) and never undone. */
                if (coopdoor::DoorLockUnseenWrite(word, (int)r->locked) != 0)
                {
                    ::InterlockedExchange(&r->locked, (long)word);
                    ::InterlockedExchange(&r->localWrite, 1);
                    ++g_doorLockUnseenLocal;
                    QueueOut(r->key, state, word, 1, "the engine / unknown (a lock word no detour saw)");
                }
                act = coopdoor::DoorLockDecide(word, (int)h->locked, (int)r->localWrite, -1);
                if (act == coopdoor::kDoorActReport)
                    act = coopdoor::DoorLockDecide(word, (int)h->locked, (int)r->localWrite, DoorWeHold(r));
                if (act == coopdoor::kDoorActLock)
                {
                    int why = coopdoor::kDoorLockStuckGaveUp;
                    if (r->lockGaveUp == 0)
                    {
                        why = DoorApplyLock(r, h, 0);
                        if (why == coopdoor::kDoorLockStuckNone) return 0;
                    }
                    /* THE LOCK CANNOT BE APPLIED HERE (no DoorLock, no lock call, or a lock that gave up) and the
                       open / closed state agrees: the row takes the agreement clears below as for full
                       agreement, and the event is counted once - the latch falls when the locks agree, when this
                       game adopts a word, or when a new holder word lands. */
                    if (::InterlockedExchange(&r->lockStuck, 1) == 0)
                    {
                        if (why == coopdoor::kDoorLockStuckNoLock) ++g_doorLockNoLockObject;
                        else if (why == coopdoor::kDoorLockStuckNoCall) ++g_doorLockNoCall;
                    }
                    act = coopdoor::kDoorActNothing;
                }
                else if (act == coopdoor::kDoorActNothing)
                {
                    ::InterlockedExchange(&r->lockGaveUp, 0);
                    ::InterlockedExchange(&r->lockStuck, 0);
                }
            }
            if (act == coopdoor::kDoorActGaveUp)
            {
                /* P8n-b (review-p8n M-4, MANAGER RULING): a row given up on churn is not dead for the
                   run - thirty seconds of continuous agreement re-arms it.
                   P8n-c (review-p8n-b M-3, MANAGER RULING): AND THAT CLOCK IS NO LONGER READ HERE.
                   Reading it here meant holding g_dirty up for the whole thirty seconds so the tick
                   would keep running, which ran the WHOLE of DoorsTick - a 256-slot publish scan, a
                   256-slot apply scan, DoorRowStillActive's linear walk-list test per row and a key
                   re-derivation with two virtual calls - at frame rate for thirty seconds because ONE
                   row had given up.  DoorChurnReArmSweep now reads it at most once a second and only
                   while g_doorChurnWatch says some row is given up.  Nothing else is done here. */
                /* T-160: THE LANDING BOUND OF A SWING THIS GAME PLAYED.  A row given up on churn never reaches
                   the waiting arm below, so a swing that has not landed inside the bound stops being this game's
                   own write here - a later change to the door is the world's again.  No snap: the row is given
                   up. */
                if (coopdoor::DoorPlayOverdue((int)r->playTarget, (unsigned long)(long)r->playStartMs, (unsigned long)g_doorUnpausedMs) != 0)
                {
                    ::InterlockedExchange(&r->playTarget, -1);
                    ++g_doorPlayOverdue;
                }
                return 0;
            }
            if (act == coopdoor::kDoorActNothing)
            {
                /* AGREEMENT IS THE COMMON CASE AND IT MUST BE FREE.  It also CLEARS every term the
                   apply reasons are told apart by: whatever moved this door last, the two games agree
                   about it now, so the next disagreement is a new event and not a continuation. */
                ::InterlockedExchange(&r->forcedOpen, 0);
                ::InterlockedExchange(&r->localWrite, 0);
                ::InterlockedExchange(&r->ineffective, 0);
                ::InterlockedExchange(&r->holderWord, 0);
                ::InterlockedExchange(&r->corrected, 0);
                ::InterlockedExchange(&r->undone, 0);
                /* P8n-b (L-6): agreement is what an outstanding actor report was waiting for. */
                ::InterlockedExchange(&r->reportPending, 0);
                /* P8n-c (M-1): AND AGREEMENT IS THE ONLY THING THAT CLEARS THE ABANDON.  This is the
                   terminal-state compare - the two games agree about this door now - so whatever made
                   this game give up reporting it is over and a LATER disagreement is a new event
                   entitled to its own fifteen seconds.  Nothing else clears it, which is what makes
                   "a door nobody holds does not report for ever" true rather than claimed. */
                ::InterlockedExchange(&r->reportAbandoned, 0);
                ::InterlockedExchange(&h->recWord, 0);   /* the record's word is on the door */
                return 0;
            }
            if (act == coopdoor::kDoorActWaitMidSwing)
            {
                /* THE DOOR IS SWINGING.  h->state is only ever 0 or 1, so a door at 2 OPENING or
                   3 CLOSING can never equal it - which is exactly how the shipped code came to snap
                   an animating door every tick (T236d: every revert read was=2 now=0).  Leave it,
                   and come back: the ramp's landing writes a terminal state through the funnel, which
                   is a change, which marks the tick dirty on its own. */
                ++g_doorMidSwingSkipped;
                ::InterlockedExchange(&g_dirty, 1);
                /* Its LOCK is not left: a word that arrived during the swing is on the door before it lands, so the landing reports it. */
                if (r->lockGaveUp == 0 && coopdoor::DoorLockMidSwing(state, coopdoor::DoorLockWord(locked, wants), (int)r->locked, (int)h->locked,
                                                                     (int)r->holderWord, (int)r->lockOwn) != 0)
                    (void)DoorApplyLock(r, h, 1);
                /* ... unless it is a swing THIS game played that has not landed inside the bound: it is
                   finished with a snap to the holder's state, which is what the swing was for. */
                if (coopdoor::DoorPlayOverdue((int)r->playTarget, (unsigned long)(long)r->playStartMs, (unsigned long)g_doorUnpausedMs) == 0)
                    return 0;
                ::InterlockedExchange(&r->playTarget, -1);
                ++g_doorPlayOverdue;
                DebugLog(std::string("[DOOR] a swing this game played on '") + r->key + "' did not land inside "
                         + "the bound - finished with a snap to the holder's state (doorPlayOverdue)");
            }
            if (act == coopdoor::kDoorActReport)
            {
                /* LAST ACTOR WINS.  An engine writer moved this door on this game and this game does
                   not hold it: the change was already queued for the holder at the funnel (NoteDoor's
                   QueueOut) and the applier's whole job here is to NOT put it back.  This is the
                   number that used to be doorRevertedNotHolder = 2652. */
                ++g_doorLastActorKept;
                /* P8n-b (review-p8n L-6): AND THE REPORT IS RECURRENCE-COVERED.  The change was queued
                   for the holder ONCE, at the funnel, and this verdict did not even mark the tick
                   dirty - so a report lost on the wire, or one whose holder never adopted it, left the
                   two games disagreeing with nothing ever asking again.  The row now carries the
                   report until the holder's word lands (the agreement and the apply both clear it) or
                   the bound expires, and both outcomes are numbers. */
                /* P8n-c (review-p8n-b M-1): AND THE ABANDON IS STICKY.  P8n-b cleared reportPending
                   on the abandon and left nothing on the row, so the next dirty tick saw pending == 0
                   and opened a fresh fifteen-second episode - the bound the docs state was never
                   enforced past one episode.  The latch is the enforcement, and only agreement lifts
                   it (the terminal-state arm above). */
                {
                    const unsigned long nowMs = GetCurrentTickMs();
                    const int what = coopdoor::DoorReportDecide(
                        (int)r->reportAbandoned, (int)r->reportPending, nowMs,
                        (unsigned long)(long)r->reportFirstMs, (unsigned long)(long)r->reportLastMs);
                    if (what == coopdoor::kDoorReportSuppressed)
                    {
                        /* No new episode, no send, and the tick is NOT marked dirty - there is
                           nothing left to come back for until the two games agree again. */
                        ++g_doorReportSuppressedAbandoned;
                        return 0;
                    }
                    if (what == coopdoor::kDoorReportAbandon)
                    {
                        ::InterlockedExchange(&r->reportPending, 0);
                        ::InterlockedExchange(&r->reportAbandoned, 1);
                        ++g_doorReportAbandoned;
                        DrMarkJudge(r->key, 0, 0);   /* a marked change no holder took: the world's record is laid now, not before */
                        return 0;
                    }
                    if (what == coopdoor::kDoorReportOpen)
                    {
                        ::InterlockedExchange(&r->reportPending, 1);
                        ::InterlockedExchange(&r->reportFirstMs, (long)nowMs);
                        ::InterlockedExchange(&r->reportLastMs, (long)nowMs);
                    }
                    else if (what == coopdoor::kDoorReportRetry)
                    {
                        QueueOut(r->key, state, (int)r->locked, 1, "(the same change: its report to the holder sent again)");
                        ::InterlockedExchange(&r->reportLastMs, (long)nowMs);
                        ++g_doorReportRetried;
                    }
                    ::InterlockedExchange(&g_dirty, 1);
                }
                return 0;
            }
            if (act == coopdoor::kDoorActAdoptLocal)
            {
                /* ... and on the holder the same event makes this game's own state the answer: this stops
                   the game reverting its own door on the next tick, and sends nothing.  A change made while
                   this game held the area went out at the drain (live word and record); one made while nobody
                   held it did neither - it is marked, and the judge below sends and writes it. */
                ::InterlockedExchange(&h->state, (long)state);
                ::InterlockedExchange(&h->ofRecord, 0);
                ::InterlockedExchange(&h->locked, (long)coopdoor::DoorLockWord(locked, wants));
                ::InterlockedExchange(&r->localWrite, 0);
                ::InterlockedExchange(&r->holderWord, 0);
                ::InterlockedExchange(&r->lockGaveUp, 0);
                ::InterlockedExchange(&r->lockStuck, 0);
                ++g_doorAdoptedLocal;
                DrMarkJudge(r->key, 0, 0);
                return 0;
            }
        }
        if (coopdoor::DoorBrokenKeeps(broken, (int)h->state) != 0)
        {   /* a broken door stands open until a repair mends it: the word to close it is not applied, and the row stops asking until
               a new word lands (the door's own state is what this game shows) */
            ++g_doorBrokenKept;
            ::InterlockedExchange(&r->holderWord, 0);
            ::InterlockedExchange(&r->forcedOpen, 0);
            return 0;
        }
        /* T-160: PLAYED OR SNAPPED (coopdoor::DoorApplyHow).  A played swing is measured by what the
           engine call left behind - OPENING or CLOSING - and a call that left the door unmoved falls
           through to the snap on the same visit. */
        int expect = (int)h->state;
        {
            const int target = (int)h->state;
            OpenCloseDoorFn call = (target == coopdoor::kDoorOpen) ? g_playOpen : g_playClose;
            int how = coopdoor::DoorApplyHow(reason, state, target, call != 0 ? 1 : 0);
            if (how == coopdoor::kDoorApplyPlay)
            {
                int s1 = 0, d1 = 0, l1 = 0, w1 = 0, b1 = 0;
                ::InterlockedExchange(&r->playTarget, (long)target);
                ::InterlockedExchange(&r->playStartMs, g_doorUnpausedMs);
                ApplyPlayPod(call, r->door);
                if (DoorReadPod(r->door, &s1, &d1, &l1, &w1, &b1) != 0 && s1 == coopdoor::DoorPlayStartedState(target))
                {
                    expect = s1;
                    ++g_doorPlayStarted;
                    ::InterlockedExchange(&g_dirty, 1);   /* the WaitMidSwing arm watches the landing bound */
                }
                else
                {
                    ::InterlockedExchange(&r->playTarget, -1);
                    ++g_doorPlayRefused;
                    how = coopdoor::kDoorApplySnap;
                }
            }
            if (how == coopdoor::kDoorApplySnap)
            {
                ApplySetterPod(r->door, target);
                ++g_doorSnapped;
            }
        }
        {
            /* LESSON 14: A CORRECTIVE MEASURES ITS OWN EFFECT AND GIVES UP.  A fix that cannot fail
               visibly retries forever - 22,375 times on one character, in this project's own
               history - and "it ran 22,000 times" is not evidence it did anything. */
            int s2 = 0, d2 = 0, l2 = 0, w2 = 0, b2 = 0;
            if (DoorReadPod(r->door, &s2, &d2, &l2, &w2, &b2) == 0 || s2 != expect)
            {
                ++g_doorApplyIneffective;
                if (::InterlockedIncrement(&r->ineffective) >= 3)
                {
                    ::InterlockedExchange(&r->gaveUp, 1);
                    ++g_doorGaveUp;
                    DebugLog(std::string("[DOOR] giving up on '") + r->key + "' - three corrections in a row"
                             " did not change the state.  The door stays as this game's own writers left it.");
                }
                return 0;
            }
            ::InterlockedExchange(&r->ineffective, 0);
            ::InterlockedExchange(&r->state, (long)expect);
        }
        ++g_doorApplied;
        if (reason == 2) ++g_doorReapplyAfterForcedOpen;
        else if (reason == 3) ++g_doorAppliedHolderWord;
        else if (reason == 4)
        {
            ++g_doorAppliedRecord;
            /* T-1429 s4: the record's open / shut state put on the door at its lay - every door's (an ordinary door's since s4) */
            ++g_drStateApplied;
            if (r->gate == 0) ++g_drOrdStateApplied;
            ::InterlockedIncrement(&g_drStateApplyLines);
            const int sw_qd = QuietLogDecide(&s_rlDrStateApplied, "[DOOR] record state applied door", LogKeyOf(r->key), LogKeyText(r->key));   /* T-1546 e */
            if (sw_qd != kLogGateDrop)
            {
                char sb[200];
                _snprintf(sb, 199, "[DOOR] record state applied door=%s %s (was %s)%s", r->key, DrStateWord((h != 0) ? (int)h->state : -1), DrStateWord(state),
                          r->gate != 0 ? " (gate)" : " (ordinary)");
                sb[199] = 0;
                RateLogOut(sw_qd, sb);
            }
            if (sw_qd != kLogGateWrite) ++g_drStateLinesSuppressed;
        }
        else ++g_doorAppliedOnArrival;
        if (h != 0) ::InterlockedExchange(&h->recWord, 0);
        DoorWordLine(r->key, (h != 0) ? (int)h->state : -1,
                     reason == 2 ? "applied to its door (after a forced open)"
                                 : (reason == 3 ? "applied to its door (a new holder word)"
                                                : (reason == 4 ? "applied to its door (its world-server record)" : "applied to its door (the door registered here)")));
        ::InterlockedIncrement(&r->applies);
        /* P8n: THE CORRECTION IS NOW ON THE RECORD AS A CORRECTION.  If a non-self writer moves this
           door before the two games agree, NoteDoor consumes this flag and counts an `undone` - which
           is the measurement the shipped give-up was missing. */
        ::InterlockedExchange(&r->corrected, 1);
        ::InterlockedExchange(&r->forcedOpen, 0);
        ::InterlockedExchange(&r->localWrite, 0);
        ::InterlockedExchange(&r->holderWord, 0);
        ::InterlockedExchange(&r->reportPending, 0);   /* P8n-b (L-6): the holder's word landed */
        return 1;
    }
}

/* ============================ A WORLD DOOR'S RECORD ON THE WORLD SERVER ============================
   Each door of a building no player owns has one record (src/common/doorrec.h): a gate's open / closed state, the lock word, broken,
   the lock's level, hardness and broken flag, and the door's health. The holder of the door key's area writes it once per change -
   the drain for every local change and adopted report it sends, DoorsTick when the engine's hit or a repair flips (after the lay)
   the door's broken flag (an ordinary door's swing moves none of its facts and writes nothing) - and seeds it at its lay of the area
   when the door has none, or once it holds an area whose door it showed as its own. A change made before the lay, while the holder is
   not known, or while a refused seed's stored record or this game's own seed's confirmation is awaited is held with the stored facts
   it moved, and the lay writes only those over the record it has then. Every
   game lays the record on the door when the area's record list is complete (DoorsRecAreaLay, from build.cpp's per-area apply), for a
   door that registers later in a laid area, and when a newer record arrives for a laid area. A ruined building's door records and a
   rebuilt town's records that name no live door are removed by the area's holder, queued until the area's list is complete here and the
   removal is sent. Nothing here runs on a clock: a waiting lay is tried again by the event that ends its wait (the stored record's
   arrival, the area map's change, the area picture settling). T-1082: a player's piece's door (built, or a house bought in town) has a
   door record too, of its own field set only - the lock word, a gate's open / closed state and the lock's hardness
   (doorrec::DoorRecPlayerFields); its lock level, broken flags and health are its piece record's (build.cpp), never written, compared
   or laid here. A dismantled piece's door records are removed by the area's holder as a ruined building's are (DoorsRecPieceDismantled).
   A write still unanswered when its link went is lost (DrLostSettle): the confirmed copy is the known one again, and at the area's lay
   on the new link its holder sends the change again, while a game that no longer holds the area lays the world's record.
   MAIN THREAD, all of it, except DoorsRecNoteBrokenChanged. */
struct DoorRecKept
{
    doorrec::DoorRec r;
    int have;                 /* r is a record this game received or wrote */
    unsigned int floorGen;    /* the highest stored generation a refusal named */
    int rewrites;             /* writes made again after a refusal, since the last arrival */
    int pending;              /* r is this game's write, sent and not confirmed (the world server's answer) or taken back by an arrival since */
    long long sentStamp;      /* the stamp the pending write was sent with: the world server's answer names it (DoorRecordEcho) */
    long sentLink;            /* the world-server link it was sent on: no answer comes for it on another (DrLostSettle) */
    int lost;                 /* lostRec is this game's write whose link went before its answer: sent again or given up at the door's lay */
    doorrec::DoorRec lostRec;
    int resent;               /* the pending write carries a lost change: refused for good, the door is laid from the world's record */
    doorrec::DoorRec conf;    /* the confirmed copy: the last record that arrived from the world server, or this game's write it took - a refused write puts it back */
    int confHave;
    int awaitStored;          /* this door's seed was refused (a record exists): nothing of it is written until the stored record arrives */
    int markTries;            /* the pending write carries a marked change refused that many times already (DrMark) */
    DoorRecKept() : have(0), floorGen(0), rewrites(0), pending(0), sentStamp(0), sentLink(0), lost(0), resent(0), confHave(0), awaitStored(0), markTries(0) {}
};
std::map<std::string, DoorRecKept> g_drec;   /* door record id -> the record */
unsigned char g_drAreaLaid[64 * 64];         /* build.cpp's area index (sx * 64 + sy): this area's records are laid on this load */
unsigned char g_drRebuilt[64 * 64];          /* 1 = the area's town was rebuilt here and the area is not laid since; 2 = laid since: swept at the lay or the next area map */
long long g_drWritten = 0, g_drSeeded = 0, g_drLaidN = 0, g_drOwnShown = 0, g_drRecNoDoor = 0, g_drHeld = 0, g_drNoChange = 0, g_drNotHolder = 0;
long long g_drSendFailed = 0, g_drArrived = 0, g_drArrivedOlder = 0, g_drBad = 0, g_drRefused = 0, g_drRewrites = 0, g_drRemoved = 0;
long long g_drGone = 0, g_drBrokenNoted = 0;
long long g_drHealthNoted = 0, g_drHealthWrites = 0, g_drHealthLaid = 0;   /* T-1333 fold 3: a town door's health noted by the hit / repair hooks, written, laid */
long long g_drHealthPaced = 0;               /* T-1333 fold 4: health notes that joined a change already waiting for its pace (each a write saved) */
int g_drHealthWaitN = 0;                     /* T-1333 fold 4, DOOR TICK: doors whose health-only change waits for its pace, and the earliest time one is due */
unsigned long g_drHealthWaitDue = 0;
LONG g_drHealthLines = 0;
/* T-1546 e: the health-only writes' "written" lines, the "confirmed" lines and the '[DOOR] record state' lines refill per door key (about
   5 a minute each, then a count line); the lines a gate holds are counted in linesSuppressed */
long long g_drKindUnread = 0;                /* T-1082: a door whose building could not be read - no record either way */
long long g_drPlayerWritten = 0, g_drPlayerLaid = 0;   /* T-1082: a player's piece's door: record writes and seeds sent / lays */
long long g_drPieceGone = 0;                 /* T-1082: door record removals queued for a dismantled piece */
long long g_drKindByRecord = 0;              /* T-1082 review MED 1: a door this game sees as a town's, written or laid as a player's by its record's mark */
long long g_drGoneRowSkip = 0;               /* T-1082 review LOW 3: a write or lay of a row whose piece was dismantled, skipped */
volatile LONG g_drPieceGoneOffMain = 0;      /* T-1082: dismantles off the main thread, handed to DoorsTick (DoorsRecPieceDismantled) */
long long g_drHeldWritten = 0, g_drLayWaited = 0, g_drOwnReseeded = 0, g_drKeyClash = 0, g_drUndone = 0, g_drGoneQueued = 0, g_drGoneDropped = 0;
long long g_drLinesSuppressed = 0;
long long g_drConfirmed = 0;                 /* this game's writes the world server's answer confirmed (DoorRecordEcho) */
LONG g_drConfirmLines = 0;
long g_drResetLink = -1;                     /* the world-server link the area marks were last reset for (DoorsRecLinkReset): a lost write is looked at only after it */
/* writes whose link went unanswered; of those: written again, given up (another game holds the area or changed the door), stored after
   all, the door back at the world's record; and records laid over an older record's held word */
long long g_drLost = 0, g_drLostSent = 0, g_drLostWorld = 0, g_drLostStored = 0, g_drLostNoChange = 0, g_drRecOverRec = 0;
/* a queued removal of a door record: its id and the area of its key */
struct DrGone { std::string id; int c; };
std::vector<DrGone> g_drGoneQ;               /* removals not sent yet (DrGoneFlush) */
std::vector<DrGone> g_drRuin;                /* the door records of the building whose ruin flip is running (DoorsRecRuinBefore) */
/* T-1082: door keys of pieces a dismantle off the main thread took away, for the next DoorsTick (DoorsRecPieceDismantled). POD, guarded
   by g_drOffLock (interlocked); a full list counts the key lost (g_drOffLost) */
const int kDrOffCap = 32;
char g_drOffKey[kDrOffCap][kDoorKeyCap];
volatile LONG g_drOffN = 0;
volatile LONG g_drOffLock = 0;
volatile LONG g_drOffLost = 0;
typedef char DrPieceKeyCapCheck[(kDoorsPieceKeyCap == kDoorKeyCap) ? 1 : -1];   /* doors.h's key cap is the door key's */
void* g_drRuinBuilding = 0;
unsigned char g_drWaitSaid[64 * 64];         /* the area's "holder not known" line was printed (DrWaitSay) */
const LONG kDrLineBudget = 60;               /* the record lines' session total (a gate's lines do not spend it) */
const LONG kDrLinePerKey = 4;                /* ... and each door's own budget */
volatile LONG g_drLines = 0;
const size_t kDoorLockHardness = 0x04;   /* the DoorLock's hardness (float), after its level at +0 (the lock layout build.cpp reads: +0 level, +4 hardness, +0x20 locked, +0x21 broken) */
/* POD ONLY (C2712) */
int DrHardnessPod(void* door, float* out)
{
    __try
    {
        const char* lk = *(const char* const*)((const char*)door + kDoorLockPtr);
        *out = (lk != 0) ? *(const float*)(lk + kDoorLockHardness) : 0.0f;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int DrHardnessWritePod(void* door, float v)
{
    __try
    {
        char* lk = *(char* const*)((const char*)door + kDoorLockPtr);
        if (lk != 0) *(float*)(lk + kDoorLockHardness) = v;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the area index of a door key (its "@x,y@" field); -1 when its area square is off the grid */
int DrSecOfKey(const char* key)
{
    return doorrec::DrKeyArea(key);
}
/* a record mark was set on row r (laid, waiting, arrived, a paced state write): DoorsRecAreaLeft clears or writes it, so the row's area
   owes that clean-up - the row's area may not be loaded now */
void DrRowAreaOwe(const DoorRow* r)
{
    if (r != 0) PcaAreaLeftOwe(DrSecOfKey(r->key));
}
/* The record road's holder answer for area c: the holder of the key's area, as the world server judges a door record (its id's area),
   asked through items.cpp's settled verdict at the area's centre point - not at the door's own position, which can lie across an area
   line from its key. 1 this game, 0 another game or nobody, -1 not known yet (coopdoor::DoorAreaHoldAnswer). */
int DrHoldOfArea(int c)
{
    if (c < 0 || c >= 64 * 64) return -1;
    Sector s;
    s.x = c / 64; s.y = c % 64;
    float p[3] = { 0.0f, 0.0f, 0.0f };
    SectorCentrePointTS(s, p);
    return coopdoor::DoorAreaHoldAnswer(AreaVerdictForDoorSettled(p));
}
int DrHoldOfKey(const char* key)
{
    return DrHoldOfArea(DrSecOfKey(key));
}
/* One record line about the door of row r: at most kDrLinePerKey per door and kDrLineBudget in all (a gate's within its own budget
   whatever the total), the holder-word lines' rule (coopdoor::DoorWordLinePrints); what is refused is counted (linesSuppressed). */
void DrLine(DoorRow* r, const std::string& text)
{
    const int isGate = (r != 0 && r->gate != 0) ? 1 : 0;
    const long keyLines = (r != 0) ? (long)::InterlockedIncrement(&r->recLines) : 0;
    const long total = (r != 0 && isGate != 0) ? 0 : (long)::InterlockedIncrement(&g_drLines);
    if (coopdoor::DoorWordLinePrints((r != 0) ? 1 : 0, keyLines, total, isGate, kDrLinePerKey, kDrLineBudget) == 0) { ++g_drLinesSuppressed; return; }
    DebugLog("[DOORREC] " + text);
}
/* the door's live values as a record (no generation, writer or flags); 0 = a read faulted */
int DrReadLive(DoorRow* r, doorrec::DoorRec* out)
{
    int s = 0, d = 0, l = 0, w = 0, b = 0, br = 0, hl = 0, lv = 0, lb = 0;
    float h = 0.0f, mx = 0.0f, hd = 0.0f;
    if (DoorReadPod(r->door, &s, &d, &l, &w, &b) == 0 || DoorsRecReadPod(r->door, &h, &mx, &br, &hl, &lv, &lb) == 0 || DrHardnessPod(r->door, &hd) == 0) return 0;
    out->key = r->key;
    out->gate = (r->gate != 0) ? 1 : 0;
    out->state = doorrec::DoorRecSettledState(s);   /* T-1429 s4: a door between the two is stored at the end it is moving to */
    out->lockWord = coopdoor::DoorLockWord(l, w);
    out->broken = br; out->hasLock = hl; out->lockLevel = lv; out->lockBroken = lb; out->hardness = hd; out->health = h;
    return 1;
}
std::string DrRecText(const doorrec::DoorRec& r)
{
    char b[240];
    _snprintf(b, 239, "gate=%d state=%d lockWord=%d broken=%d hasLock=%d level=%d hardness=%.3f lockBroken=%d health=%.1f gen=%u writer=%d%s",
              r.gate, r.state, r.lockWord, r.broken, r.hasLock, r.lockLevel, (double)r.hardness, r.lockBroken, (double)r.health, r.generation,
              r.writerSlot, (r.flags & doorrec::kDrFlagSeed) != 0 ? " (seed)" : "");
    b[239] = 0;
    return std::string(b);
}
/* T-1082: the door's kind for its record - 1 it hangs on a player's piece (a built house or gate, or a house bought in town: its record
   carries the player field set only, doorrec::DoorRecPlayerFields), 0 a town's door (the whole record), -1 its building could not be
   read (no record). The building is read off the live door (a gate's gateway building, else its parent), never the row's recorded
   owner, at every write and lay - a purchase turns a town door into a player's door under the same key and record */
int DrDoorKind(DoorRow* r)
{
    void* parent = 0;
    void* gate = DoorGatePod(r->door);
    void* b = (gate != 0) ? gate : ((DoorParentPod(r->door, &parent) != 0) ? parent : 0);
    if (b == 0) return -1;
    const int p = BuildBuildingIsPlayers(b);
    return (p < 0) ? -1 : ((p != 0) ? 1 : 0);
}
/* T-1082 review MED 1: the kind the door's record is written and laid as - this game's own view (DrDoorKind), except that a record
   kept for the door and marked as a player's (health -1, doorrec::DoorRecKindFor) makes it a player's door whatever that view says: a
   game that still sees a town door (the purchase not arrived yet) lays only its lock word, a gate's state and its hardness from that
   record - never level, broken flags or health - and writes its change of the door as a player write (the player field set, the mark
   kept), never a town write over the player record. *byRecord (may be 0) = 1 when the record overrode this game's view. */
int DrRecKind(DoorRow* r, int* byRecord)
{
    if (byRecord != 0) *byRecord = 0;
    const int local = DrDoorKind(r);
    if (local != 0) return local;
    const std::string id = doorrec::MakeDoorRecId(r->key);
    if (id.empty()) return local;
    std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(id);
    const int have = (k != g_drec.end() && k->second.have != 0 && k->second.r.key == r->key) ? 1 : 0;
    const int kind = doorrec::DoorRecKindFor(local, have, (have != 0) ? k->second.r : doorrec::DoorRec());
    if (kind != local && byRecord != 0) *byRecord = 1;
    return kind;
}
/* 1 = the answer is in and nobody holds area c (DrHoldOfArea says 0 for that and for another game alike) */
int DrNobodyHoldsArea(int c)
{
    if (c < 0 || c >= 64 * 64) return 0;
    Sector s;
    s.x = c / 64; s.y = c % 64;
    float p[3] = { 0.0f, 0.0f, 0.0f };
    SectorCentrePointTS(s, p);
    return (AreaVerdictForDoorSettled(p) == coopdoor::kDoorAreaNobody) ? 1 : 0;
}
/* This game's write of record id still unanswered when its link went is lost (doorrec::DoorRecLinkSettle): the confirmed copy is the
   known one again. Asked at the link reset and before a stored record is compared with the kept copy (the new link's records can come
   before the reset). */
void DrLostSettle(const std::string& id, DoorRecKept& k)
{
    if (doorrec::DoorRecLinkSettle(StoreNotebookLinkGen(), k.sentLink, &k.pending, &k.sentStamp, &k.r, &k.have, k.conf, k.confHave, &k.lost, &k.lostRec) == 0) return;
    k.rewrites = 0; k.resent = 0;
    ++g_drLost;
    DebugLog("[DOORREC] write " + id + " was not answered before its link went - " + (k.have != 0 ? "the confirmed copy is the known one again" : "no record is known again")
             + "; looked at again at the door's next lay - " + DrRecText(k.lostRec));
}
/* ---- A DOOR CHANGE NOBODY COULD STORE (doorrec.h DoorRecMarkDecide has the rule) ----
   One mark per door key: a state or lock change made here while nobody held the door's area or with no link to the world server, or in a write
   the world server refused because this game had just stopped holding it. Kept beside the rows, so a row dropped and made again for the same door keeps it. It ends
   when this game's write goes out (DrSend), when a holder's word or another game's record arrives, when its report ends unanswered, when
   the door is again as the world has it, at the area's leave (one no holder ever heard of goes on as a lost write, DrMarkToLost), at the door's own destroy and with the world. A new world-server link keeps it
   (DoorsRecLinkReset). MAIN THREAD. */
struct DrMark : public doorrec::DoorRecMark
{
    void* door;               /* the door it was made on: compared only, never read through */
    DrMark() : door(0) {}
};
std::map<std::string, DrMark> g_drMark;   /* door key -> its mark */
/* marks made; ended because the write went out / a holder's word says the same / a newer word or record says otherwise / the area was
   left / the report ended unanswered / the door is again as the world has it / the door or the world ended */
long long g_drMarkMade = 0, g_drMarkStored = 0, g_drMarkGiven = 0, g_drMarkOlder = 0, g_drMarkLeft = 0, g_drMarkUnanswered = 0, g_drMarkNoNeed = 0, g_drMarkGone = 0;
const char* const kDrMarkWho = "this game (a change it could not store when it was made, sent now)";
/* the mark of door `key` ends, counted in *book; 1 = there was one */
int DrMarkEnd(const std::string& key, long long* book)
{
    if (g_drMark.empty() || g_drMark.erase(key) == 0) return 0;
    ++*book;
    return 1;
}
/* the facts held for row r's lay are exactly `mask` */
void DrHeldSet(DoorRow* r, int mask)
{
    ::InterlockedExchange(&r->recHeldMask, (long)mask);
    ::InterlockedExchange(&r->recHeld, (mask != 0) ? 1 : 0);
}
/* the slot the area map names as area c's holder; -1 = none or not known */
int DrHolderSlotOf(int c)
{
    if (c < 0 || c >= 64 * 64) return -1;
    Sector s;
    s.x = c / 64; s.y = c % 64;
    return AreaHolderSlotTS(s);
}
/* 1 = area c's record list is complete here */
int DrListHere(int c) { return (c >= 0 && c < 64 * 64 && g_drAreaLaid[c] != 0) ? 1 : 0; }
DrMark* DrMarkSet(DoorRow* r, const std::string& id, int bits, int state, int lockWord)
{
    const int fresh = (g_drMark.find(r->key) == g_drMark.end()) ? 1 : 0;
    std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(id);
    const int conf = (k != g_drec.end() && k->second.confHave != 0) ? 1 : 0;
    DrMark& m = g_drMark[r->key];
    doorrec::DoorRecMarkPut(&m, fresh, bits, state, lockWord, DrListHere(DrSecOfKey(r->key)), conf, (conf != 0) ? k->second.conf.generation : 0u, (conf != 0) ? k->second.conf.writerSlot : 0);
    m.door = r->door;
    if (fresh != 0) ++g_drMarkMade;
    DrRowAreaOwe(r);   /* ended by the area's clean-up (DoorsRecAreaLeft) */
    return &m;
}
/* DrWriteRow's change of row r is not written, because this game does not hold the area. changed: a state or lock change made here;
   measured: mask was measured from the world's record; noLink: the world server is not heard (DrNoWord), so no game can store it */
void DrMarkNote(DoorRow* r, const std::string& id, int mask, const doorrec::DoorRec& live, int changed, int measured, int noLink = 0)
{
    std::map<std::string, DrMark>::iterator it = g_drMark.find(r->key);
    const int bits = mask & (doorrec::kDrChState | doorrec::kDrChLock);
    if (it != g_drMark.end() && measured != 0 && bits == 0) { DrMarkEnd(r->key, &g_drMarkNoNeed); return; }
    const int mark = doorrec::DoorRecMarkBits((noLink != 0) ? 1 : DrNobodyHoldsArea(DrSecOfKey(r->key)), changed, mask);
    if (mark != 0) { DrMarkSet(r, id, mark, live.state, live.lockWord); return; }
    if (it != g_drMark.end() && changed != 0)
    {   /* another game holds the area: the running report carries the door as it is now */
        it->second.mask |= bits; it->second.state = live.state; it->second.lockWord = live.lockWord;
    }
}
/* This game's write of the door's record went out (DrSend): the marked change is in it. A report of another game's still waiting on this
   door was made before that game heard this one: the holder's own change stands, and its live word answers the reporter. Returns the
   refusals the change has met so far (0 also with no mark), kept with the write for a refusal of this one (DrMarkRefused). */
int DrMarkSent(const std::string& id, const doorrec::DoorRec& rec)
{
    std::map<std::string, DrMark>::const_iterator it = g_drMark.find(rec.key);
    if (it == g_drMark.end()) return 0;
    const int refusals = it->second.refusals;
    DrMarkEnd(rec.key, &g_drMarkStored);
    DoorHeldRow* h = HeldPeek(rec.key.c_str());
    if (h != 0 && DoorTakePending(h) != 0) ++g_doorActorSuperseded;
    const int q = QuietLogDecide(&s_rlDrMarkStored, "[DOORREC] unheld change stored", LogKeyOf(id), LogKeyText(id));
    if (q == kLogGateDrop) { ++g_drLinesSuppressed; return refusals; }
    RateLogOut(q, "[DOORREC] unheld change stored: " + id + " key='" + rec.key + "' was changed here when no game could store it - this game holds its area now - " + DrRecText(rec));
    return refusals;
}
/* Another game's word for the door came in - a holder's live word (live 1, ApplyDoorState) or its record (live 0, DoorRecordArrive): it is
   newer than the marked change, whether it says the same (the change reached that game) or not. The door follows it. */
void DrMarkWordHeard(const std::string& key, int state, int lockWord, int live)
{
    std::map<std::string, DrMark>::iterator it = g_drMark.find(key);
    if (it == g_drMark.end()) return;
    const int mask = it->second.mask;
    const int same = doorrec::DoorRecMarkSameWord(mask, it->second.state, it->second.lockWord, state, lockWord);
    DrMarkEnd(key, (same != 0) ? &g_drMarkGiven : &g_drMarkOlder);
    if (live == 0)
    {   /* the word held here is older than that record - this game's own from when it held the area, or an older record's: the lay replaces it */
        DoorHeldRow* h = HeldPeek(key.c_str());
        if (h != 0) ::InterlockedExchange(&h->ofRecord, 1);
    }
    DoorRow* r = RowByKey(key.c_str());
    if (r == 0 || r->recLaid != 0) return;
    /* its lay waited with the mark: it holds the marked facts no more, and keeps a live word (the holder's record comes behind it) */
    if (r->recHeld != 0) DrHeldSet(r, doorrec::DoorRecHeldLess((int)r->recHeldMask, mask));
    if (live == 0) return;
    ::InterlockedExchange(&r->recArrived, 1);
    DrRowAreaOwe(r);
}
/* The report of a marked door the apply no longer visits (the row gave up correcting it, or the applier was refused): run from the judge, so
   at each area map, with the report road's own retry and limit (coopdoor::DoorReportDecide). */
void DrMarkReportStep(DoorRow* r, const doorrec::DoorRec& live)
{
    const unsigned long now = GetCurrentTickMs();
    const int what = coopdoor::DoorReportDecide((int)r->reportAbandoned, (int)r->reportPending, now, (unsigned long)(long)r->reportFirstMs, (unsigned long)(long)r->reportLastMs);
    if (what == coopdoor::kDoorReportAbandon)
    {
        ::InterlockedExchange(&r->reportPending, 0);
        ::InterlockedExchange(&r->reportAbandoned, 1);
        ++g_doorReportAbandoned;
    }
    else if (what == coopdoor::kDoorReportRetry && DoorOutPendingFor(r->key, -1) == 0
             && QueueOut(r->key, live.state, live.lockWord, 1, "(the same change: its report to the holder sent again)") != 0)
    {
        ::InterlockedExchange(&r->reportLastMs, (long)now);
        ++g_doorReportRetried;
    }
}
/* THE MARK OF DOOR `key`, JUDGED NOW (doorrec::DoorRecMarkSee, DoorRecMarkJudge) from the area's holder, the door and its record as they are; returns what
   was decided (kDrMarkNone: no mark, or it ended here). newly: the areas this applied map newly gives this game (0 = not asked by a map).
   inLay: asked by the door's own lay, which writes and sends the change itself. */
int DrMarkJudge(const std::string key, const std::set<int>* newly, int inLay)
{
    std::map<std::string, DrMark>::iterator it = g_drMark.find(key);
    if (it == g_drMark.end()) return doorrec::kDrMarkNone;
    if (EngineWritesBlocked()) return doorrec::kDrMarkWait;
    DrMark& m = it->second;
    const int c = DrSecOfKey(key.c_str());
    const int weHold = DrHoldOfArea(c);
    const int holder = doorrec::DoorRecMarkHolderOnLink((g_drResetLink == StoreNotebookLinkGen()) ? 1 : 0, DrListHere(c),
                                                        doorrec::DoorRecMarkHolder(weHold, (weHold == 0) ? DrNobodyHoldsArea(c) : 0));
    const int slot = (holder == doorrec::kDrHolderOther) ? DrHolderSlotOf(c) : -1;
    doorrec::DoorRecMarkSee(&m, holder, slot, AreaMapApplySeqTS(), (newly != 0 && newly->find(c) != newly->end()) ? 1 : 0);
    DoorRow* r = RowByKey(key.c_str());
    if (r == 0 || DoorRowStillActive(r) == 0 || DoorPlausible(r->door) == 0) return doorrec::kDrMarkWait;   /* no door in hand: the next map asks again */
    if (r->recGone != 0) { DrMarkEnd(key, &g_drMarkGone); return doorrec::kDrMarkNone; }
    doorrec::DoorRec live;
    if (DrReadLive(r, &live) == 0) { ++g_doorReadFault; return doorrec::kDrMarkWait; }
    if (r->door != m.door)
    {   /* the engine made this door again: only one that shows the change still carries it (its lay looks at one not laid, DrLayRow) */
        if (inLay == 0 && r->recLaid == 0) return doorrec::kDrMarkWait;
        if (doorrec::DoorRecMarkSameWord(m.mask, m.state, m.lockWord, live.state, live.lockWord) == 0) { DrMarkEnd(key, &g_drMarkGone); return doorrec::kDrMarkNone; }
        m.door = r->door;
    }
    const std::string id = doorrec::MakeDoorRecId(key);
    std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(id);
    const int have = (k != g_drec.end() && k->second.have != 0 && k->second.r.key == key) ? 1 : 0;
    const int conf = (k != g_drec.end() && k->second.confHave != 0) ? 1 : 0;
    const int real = (have != 0 && (k->second.r.gate != 0 || doorrec::DoorRecStateReal(k->second.r.flags) != 0)) ? 1 : 0;
    const int place = (holder == doorrec::kDrHolderOther && DoorAreaForRow(r) == coopdoor::kDoorAreaMine) ? 1 : 0;
    if (holder == doorrec::kDrHolderOther && m.reported != 0 && (g_setterOk == 0 || g_setDoorState == 0 || r->gaveUp != 0 || r->gaveUpChurn != 0)) DrMarkReportStep(r, live);
    const int what = doorrec::DoorRecMarkJudge(m, holder, place, conf, (conf != 0) ? k->second.conf.generation : 0u, (conf != 0) ? k->second.conf.writerSlot : 0, real, StoreMySlot(),
                                               (int)r->reportPending, (int)r->reportAbandoned);
    if (what == doorrec::kDrMarkStore)
    {   /* the change goes out as this game's: its live word, then the record from the door as it is (DoorsTick, DrWriteRow - which ends the
           mark). A door not laid is written and sent by its lay; one already on its way, or waiting for its write's pace, is not sent twice. */
        if (inLay != 0 || r->recLaid == 0 || r->recStateDirty != 0 || DoorOutPendingFor(key.c_str(), -1) != 0) return what;
        DoorHeldRow* h = HeldFor(key.c_str(), 1);
        if (QueueOut(key.c_str(), live.state, live.lockWord, 1, kDrMarkWho) == 0 || h == 0) return what;   /* the send queue is full: the next map asks again */
        ::InterlockedExchange(&h->state, (long)live.state);   /* the holder's own state is the area's word */
        ::InterlockedExchange(&h->locked, (long)live.lockWord);
        ::InterlockedExchange(&h->recWord, 0);
        ::InterlockedExchange(&h->ofRecord, 0);
        ::InterlockedExchange(&r->localWrite, 0);
        ::InterlockedExchange(&r->holderWord, 0);
        return what;
    }
    if (what == doorrec::kDrMarkSay)
    {   /* said once, no report to wait for: with no real record the holder's own record of the door decides; on ground this game holds, its live
           word is the holder's there and every game's door follows it. The holder of the key's area writes the record from it (DrWordTake) */
        if (QueueOut(key.c_str(), live.state, live.lockWord, 1, kDrMarkWho) == 0) return doorrec::kDrMarkWait;
        if (place != 0)
        {
            DoorHeldRow* h = HeldFor(key.c_str(), 1);
            if (h != 0)
            {
                ::InterlockedExchange(&h->state, (long)live.state);
                ::InterlockedExchange(&h->locked, (long)live.lockWord);
                ::InterlockedExchange(&h->recWord, 0);
                ::InterlockedExchange(&h->ofRecord, 0);
            }
            if (inLay != 0 || r->recLaid == 0) { ::InterlockedExchange(&r->recArrived, 1); DrRowAreaOwe(r); }   /* its lay keeps this live word */
        }
        DrMarkEnd(key, &g_drMarkGiven);
        return what;
    }
    if (what == doorrec::kDrMarkReport)
    {
        DoorHeldRow* h = HeldFor(key.c_str(), 1);
        if (h == 0) return doorrec::kDrMarkWait;
        /* the world's word is its record's, and this door differs by a change made here: the report road (ApplyToRow) keeps the door as it is
           and tells the holder. The episode starts anew for this holder - what was sent before it was named reached nobody - and its first
           send comes a retry period from now, so a holder with a change of its own on this door is heard first. */
        const long now = (long)GetCurrentTickMs();
        ::InterlockedExchange(&h->state, (long)k->second.r.state);
        ::InterlockedExchange(&h->locked, (long)k->second.r.lockWord);
        ::InterlockedExchange(&h->recWord, 0);
        ::InterlockedExchange(&h->ofRecord, 1);
        ::InterlockedExchange(&r->localWrite, 1);
        ::InterlockedExchange(&r->holderWord, 0);
        ::InterlockedExchange(&r->reportAbandoned, 0);
        ::InterlockedExchange(&r->reportFirstMs, now);
        ::InterlockedExchange(&r->reportLastMs, now);
        ::InterlockedExchange(&r->reportPending, 1);
        m.reported = 1; m.reportedTo = slot;
        ::InterlockedExchange(&g_dirty, 1);
        return what;
    }
    if (what == doorrec::kDrMarkLayWorld || what == doorrec::kDrMarkOlder)
    {   /* the world's record is laid: on the next tick, or by the lay that asked */
        const int bits = m.mask;
        DrMarkEnd(key, (what == doorrec::kDrMarkOlder) ? &g_drMarkOlder : &g_drMarkUnanswered);
        ::InterlockedExchange(&r->localWrite, 0);
        if (r->recHeld != 0) DrHeldSet(r, doorrec::DoorRecHeldLess((int)r->recHeldMask, bits));
        ::InterlockedExchange(&r->recWait, 0);
        if (inLay == 0) ::InterlockedExchange(&r->recLaid, 0);
        ::InterlockedExchange(&g_dirty, 1);
        return what;
    }
    if (what == doorrec::kDrMarkOver) DrMarkEnd(key, &g_drMarkNoNeed);
    return what;
}
long long g_drWordTaken = 0;   /* live words of another game taken for the record (DrWordTake) */
/* A holder's live word for door `key` was stored (ApplyDoorState): with the key's area held here, the door tick writes the record from it
   (DrWordTick). A later word replaces it. */
void DrWordTake(DoorHeldRow* h, const std::string& key, int state, int lockWord)
{
    const std::string id = doorrec::MakeDoorRecId(key);
    std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(id);
    const int have = (k != g_drec.end() && k->second.have != 0 && k->second.r.key == key) ? 1 : 0;
    const int me = StoreMySlot();
    const int self = (me >= 0 && coopdoor::DoorHeldPublisherKnown((long)h->fromPeer) != 0 && net::PlayerSlotOfKey((unsigned int)h->fromPeer) == me) ? 1 : 0;
    const int due = (id.empty() || doorrec::DoorRecWordWrites(DrHoldOfKey(key.c_str()), self, have, (have != 0) ? k->second.r : doorrec::DoorRec(), state, lockWord) == 0)
                    ? 0 : doorrec::DoorRecWordPack(state, lockWord);
    ::InterlockedExchange(&h->wordDue, (long)due);
}
/* The words taken join the tick's record writes (DrWriteRow), the road of a report this game adopts. After the tick's lays: a lay puts the
   record's word in the held row, and the word taken is newer. A door with no row here keeps its word until it has one. */
void DrWordTick(std::vector<doorrec::DoorRecTickEntry>* tick)
{
    for (int i = 0; i < kDoorHeldCap; ++i)
    {
        DoorHeldRow* h = &g_held[i];
        if (h->used == 0 || h->wordDue == 0 || RowByKey(h->key) == 0) continue;
        const int w = (int)::InterlockedExchange(&h->wordDue, 0);
        if (w == 0) continue;
        ::InterlockedExchange(&h->state, (long)doorrec::DoorRecWordState(w));
        ::InterlockedExchange(&h->locked, (long)doorrec::DoorRecWordLock(w));
        ::InterlockedExchange(&h->recWord, 0);
        ::InterlockedExchange(&h->ofRecord, 0);
        tick->push_back(doorrec::DoorRecTickMake(std::string(h->key), doorrec::DoorRecWordState(w), doorrec::DoorRecWordLock(w)));
        ++g_drWordTaken;
    }
}
/* the words of area c not written yet are dropped (c < 0: all): its next lay shows the world's record, which can be newer by then */
void DrWordForget(int c)
{
    for (int i = 0; i < kDoorHeldCap; ++i)
        if (g_held[i].used != 0 && g_held[i].wordDue != 0 && (c < 0 || DrSecOfKey(g_held[i].key) == c)) ::InterlockedExchange(&g_held[i].wordDue, 0);
}
/* The lay of row r asks for its mark. A state or lock change held for the lay while the holder was not known is marked here once the map
   says nobody holds the area (the lay would put the record over it), and is the mark's from then on. The change of a mark that stands is a
   held change of this lay alone: *heldHere is what the row holds itself, put back when the lay ends without taking the change. */
int DrMarkAtLay(DoorRow* r, const std::string& id, const doorrec::DoorRec& live, int* heldHere)
{
    *heldHere = (r->recHeld != 0) ? (int)r->recHeldMask : 0;
    if (g_drMark.find(r->key) == g_drMark.end())
    {
        if ((*heldHere & (doorrec::kDrChState | doorrec::kDrChLock)) == 0) return doorrec::kDrMarkNone;
        const int bits = doorrec::DoorRecMarkBits(DrNobodyHoldsArea(DrSecOfKey(r->key)), 1, *heldHere);
        if (bits == 0) return doorrec::kDrMarkNone;
        DrMarkSet(r, id, bits, live.state, live.lockWord);
        DrHeldSet(r, doorrec::DoorRecHeldLess(*heldHere, bits));
    }
    const int v = DrMarkJudge(r->key, 0, 1);
    *heldHere = (r->recHeld != 0) ? (int)r->recHeldMask : 0;
    std::map<std::string, DrMark>::const_iterator it = g_drMark.find(r->key);
    if (it != g_drMark.end()) DrHeldSet(r, *heldHere | it->second.mask);
    return v;
}
/* The world server refused this game's write `sent` because this game had just stopped holding the area, and the record before it is the
   known one again: the state or lock it carried is marked, and judged at once - told to a holder already named here, else it waits.
   before: the refusals that change had met already (DrMarkSent). */
void DrMarkRefused(const std::string& id, const doorrec::DoorRec& sent, const doorrec::DoorRec& known, int before)
{
    DoorRow* r = RowByKey(sent.key.c_str());
    if (r == 0 || r->recGone != 0) return;
    const int bits = doorrec::DoorRecChangeMaskFor(doorrec::DoorRecIsPlayer(sent), 1, known, sent) & (doorrec::kDrChState | doorrec::kDrChLock);
    if (bits == 0) return;
    doorrec::DoorRecMarkRefuse(DrMarkSet(r, id, bits, sent.state, sent.lockWord), before, AreaMapApplySeqTS());
    DrMarkJudge(r->key, 0, 0);
}
/* 1 = the world server is not heard: no link, or no fresh area map. Nobody stores a change now, and a holder read here is no answer. */
int DrNoWord() { return (!RoleIsSingle() && (!net::SideRoadOpen() || !RelayMapFresh())) ? 1 : 0; }
/* The mark of door `key`, whose door is gone from here, goes on as a lost write (doorrec::DoorRecMarkLostRec): the door's next lay sends it if
   this game holds the area then; another holder's record is laid and the change is given up (DoorRecLostLay). With no record known it just ends. */
void DrMarkToLost(const std::string& key)
{
    std::map<std::string, DrMark>::const_iterator it = g_drMark.find(key);
    if (it == g_drMark.end()) return;
    const std::string id = doorrec::MakeDoorRecId(key);
    std::map<std::string, DoorRecKept>::iterator f = g_drec.find(id);
    if (f != g_drec.end() && (f->second.have != 0 || f->second.lost != 0) && (f->second.have != 0 ? f->second.r.key : f->second.lostRec.key) == key)
    {
        DoorRecKept& k = f->second;
        if (doorrec::DoorRecLinkSettle(k.sentLink + 1, k.sentLink, &k.pending, &k.sentStamp, &k.r, &k.have, k.conf, k.confHave, &k.lost, &k.lostRec) != 0)
        { k.rewrites = 0; k.resent = 0; }   /* an unanswered write of this game's: the change goes over it */
        k.lostRec = (k.lost != 0) ? doorrec::DoorRecMarkLostRec(k.lostRec, it->second, k.lostRec.generation + 1u, k.lostRec.writerSlot)   /* that write may be stored after all: this change is the one after it */
                                  : doorrec::DoorRecMarkLostRec(k.r, it->second, doorrec::DoorRecNextGen(1, k.r.generation, k.floorGen), StoreMySlot());
        k.lost = 1;
        ++g_drLost;
        DebugLog("[DOORREC] the change of " + id + " nobody could store is kept as a lost write (its door is gone from here); looked at again at the door's next lay - " + DrRecText(k.lostRec));
    }
    DrMarkEnd(key, &g_drMarkLeft);
}
/* the marks of area c end (c < 0: every mark), counted in *book */
void DrMarkEndArea(int c, long long* book)
{
    for (std::map<std::string, DrMark>::iterator it = g_drMark.begin(); it != g_drMark.end();)
    {
        if (c >= 0 && DrSecOfKey(it->first.c_str()) != c) { ++it; continue; }
        g_drMark.erase(it++);
        ++*book;
    }
}
/* The record written by this game, sent as a RECORD at the door's position. Kept here at once as the newest (the next change is measured
   and numbered from it); the world server's answer naming its stamp confirms it (DoorRecordEcho), and a refusal of a pending write
   puts back the confirmed copy (DoorRecRefuseArrive). 1 = sent. */
int DrSend(const std::string& id, doorrec::DoorRec rec, const float* pos, int seed, const std::string& what, int quiet = 0)
{
    const int me = StoreMySlot();
    if (me < 0) { ++g_drSendFailed; return 0; }
    DoorRecKept& k = g_drec[id];
    rec.flags = ((seed != 0) ? doorrec::kDrFlagSeed : 0u) | doorrec::kDrFlagState;   /* T-1429 s4 review B1: this build's state byte is real */
    rec.generation = doorrec::DoorRecNextGen(k.have, k.r.generation, k.floorGen);
    rec.writerSlot = me;
    std::vector<char> b;
    if (!doorrec::EncodeDoorRec(&b, rec)) { ++g_drBad; ErrorLog("[DOORREC] write " + id + " NOT made: the record does not encode (" + DrRecText(rec) + ")"); return 0; }
    long long stamp = 0;
    if (!StoreSendDoorRecord(id, pos[0], pos[1], pos[2], b, &stamp))
    {
        ++g_drSendFailed;
        DebugLog("[DOORREC] write " + id + " not sent (no world-server link): " + what);
        return 0;
    }
    k.pending = 1;
    k.sentStamp = stamp;   /* the world server's answer names it: that confirms this write (DoorRecordEcho) */
    k.sentLink = StoreNotebookLinkGen();
    if (k.lost != 0) { k.lost = 0; k.resent = 1; ++g_drLostSent; }   /* this write carries the door's state, the lost change with it */
    k.r = rec; k.have = 1;
    if (seed != 0) ++g_drSeeded; else ++g_drWritten;
    k.markTries = DrMarkSent(id, rec);   /* a change made while nobody held the area is in this write */
    if (quiet == 1) { ++g_drLinesSuppressed; return 1; }   /* T-1333 fold 3 / T-1546 e: a health-only write its gate held - counted */
    const std::string sw_t = std::string("[DOORREC] ") + (seed != 0 ? "seeded " : "written ") + id + " key='" + rec.key + "' " + what + " - " + DrRecText(rec);
    if (quiet == 2) { ++g_drLinesSuppressed; HeldLineKeep(sw_t); return 1; }
    DebugLog(sw_t);
    return 1;
}
/* The door's stored facts before any held change (doorrec::DoorRecBaseDue): taken when the row stops being laid (a link reset, a refused
   write), right before this game changes a door not laid while the world server is not heard (DrFactsBefore), and else by DoorsTick's
   record step, which runs before the drain. Engine work before the lay (a repair step at load, a lock word the lock sweep finds) is taken
   into them, never held. A change made before they were first taken becomes part of them, so the record wins that one. */
void DrBaseTake(DoorRow* r, const doorrec::DoorRec& live)
{
    r->recBaseState = live.state; r->recBaseLock = live.lockWord; r->recBaseBroken = live.broken; r->recBaseHasLock = live.hasLock;
    r->recBaseLevel = live.lockLevel; r->recBaseLockBroken = live.lockBroken; r->recBaseHardness = live.hardness;
    r->recBaseHave = 1;
}
void DrBaseRetake(DoorRow* r)
{
    if (r == 0 || DoorRowStillActive(r) == 0 || DoorPlausible(r->door) == 0) return;
    doorrec::DoorRec live;
    if (DrReadLive(r, &live) != 0) DrBaseTake(r, live);
}
/* MAIN THREAD, right before this game opens, closes or locks a door (the engine-call detours): with the world server not heard its area can
   stay without a lay for minutes, and a tick after the change would take the changed door for the facts before it. With a holder heard the
   lay follows the load at once, and the load's own door work stays part of the facts. */
void DrFactsBefore(void* door)
{
    if (!g_on || ::GetCurrentThreadId() != g_mainThread || ::InterlockedCompareExchange(&g_applying, 0, 0) != 0 || DoorPlausible(door) == 0
        || EngineWritesBlocked() || DrNoWord() == 0) return;   /* a world's own load is engine work too */
    DoorRow* r = RowByDoor(door);
    if (r == 0)
    {
        char key[kDoorKeyCap];
        int gate = 0;
        void* owner = 0;
        key[0] = 0;
        if (DoorKeyBuild(door, key, kDoorKeyCap, &gate, &owner) != 0) r = RowFor(door, key, gate, owner);
    }
    if (r != 0 && doorrec::DoorRecBaseDue((int)r->recLaid, (int)r->recBaseHave) != 0) DrBaseRetake(r);
}
/* a break of row r, or a lock word the lock sweep finds on it, is measured, not taken into its facts (doorrec::DoorRecBreakMeasured) */
int DrBreakMeasured(const DoorRow* r)
{
    return doorrec::DoorRecBreakMeasured((int)r->recLaid, (int)r->recHeld, (int)r->recWasLaid, (int)r->recBaseHave, (r->recLaid != 0) ? 0 : DrNoWord());
}
/* the facts before any held change as a record (key, gate and health from live) */
doorrec::DoorRec DrBaseRec(const DoorRow* r, const doorrec::DoorRec& live)
{
    doorrec::DoorRec b = live;
    b.state = (int)r->recBaseState; b.lockWord = (int)r->recBaseLock; b.broken = (int)r->recBaseBroken; b.hasLock = (int)r->recBaseHasLock;
    b.lockLevel = (int)r->recBaseLevel; b.lockBroken = (int)r->recBaseLockBroken; b.hardness = r->recBaseHardness;
    return b;
}
/* One line per area saying its doors wait for the holder answer - a world with no notebook can leave it not
   known for good; the rows wait on the area map and the area picture settling, never on a clock. */
void DrWaitSay(int c)
{
    if (c < 0 || c >= 64 * 64 || g_drWaitSaid[c] != 0) return;
    g_drWaitSaid[c] = 1;
    char b[320];
    _snprintf(b, 319, "[DOORREC] area %d,%d: the holder of the area is not known here (no settled area map; a world with no notebook can stay"
              " so) - its doors' lays and held changes wait for the next area map or the area picture settling", c / 64, c % 64);
    b[319] = 0;
    DebugLog(b);
}
/* T-1429 s4: one line per door record write that carries an ORDINARY door's open / shut state (doorrec::DoorRecOrdinaryStateWrite),
   refilling per door (T-1546 e), counted on the door record report */
void DrOrdStateSay(const char* key, int gate, int words, int state, int player)
{
    if (doorrec::DoorRecOrdinaryStateWrite(gate, words) == 0) return;
    ++g_drOrdStateWrites;
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((::InterlockedIncrement(&g_drOrdStateLines), (sw_qd = QuietLogDecide(&s_rlDrOrdStateLines, "[DOOR] record state door", 0, 0)) == kLogGateDrop)) { ++g_drStateLinesSuppressed; return; }
    char sb[200];
    _snprintf(sb, 199, "[DOOR] record state door=%s %s (ordinary%s)", key, state == 1 ? "open" : "shut", player != 0 ? ", a player's piece's door" : "");
    sb[199] = 0;
    RateLogOut(sw_qd, sb);
}
/* A change on the door of row r: its record is written, held for the lay, or not written, as doorrec::DoorRecWriteDecide says. st / lk:
   the state and lock word the change published (the drain's entry), -1 = read off the door. The holder asked is the holder of the key's
   area (DrHoldOfKey), the one the world server judges the write by. A laid door's change is measured from its record, a door not laid
   from its facts before any held change - so only a stored fact the change moved is held (an ordinary door's swing moves none).
   tickMoved: the facts moved between the entries of one tick merged into this one write (doorrec::DoorRecTickMerge), named in its line. */
void DrWriteRow(DoorRow* r, int st, int lk, int tickMoved = 0)
{
    if (r == 0 || DoorRowStillActive(r) == 0 || DoorPlausible(r->door) == 0) return;
    if (r->recGone != 0) { ++g_drGoneRowSkip; return; }   /* review LOW 3: its piece was dismantled and its record's removal queued */
    int byRecord = 0;
    const int player = DrRecKind(r, &byRecord);   /* review MED 1: a record marked as a player's wins over this game's view */
    if (player < 0) { ++g_drKindUnread; return; }
    if (byRecord != 0) ++g_drKindByRecord;
    doorrec::DoorRec live;
    if (DrReadLive(r, &live) == 0) { ++g_doorReadFault; return; }
    if (st == coopdoor::kDoorClosed || st == coopdoor::kDoorOpen) live.state = st;
    if (lk >= 0 && coopdoor::DoorLockWordValid(lk) != 0) live.lockWord = lk;
    /* T-1082: a player door's record carries the lock word, its open / shut state (T-1429 s4) and the hardness only, with health -1 as its mark; a town
       door's its live values with health never below 0 (review MED 1) */
    live = (player != 0) ? doorrec::DoorRecPlayerFields(live) : doorrec::DoorRecTownFields(live);
    const std::string id = doorrec::MakeDoorRecId(r->key);
    if (id.empty()) return;
    std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(id);
    const int kept = doorrec::DoorRecKeptFor((k != g_drec.end() && k->second.have != 0) ? 1 : 0, (k != g_drec.end() && k->second.r.key == r->key) ? 1 : 0);
    const int have = (kept == doorrec::kDrKeptSame) ? 1 : 0;
    const int await = (k != g_drec.end() && doorrec::DoorRecAwaitWrite(k->second.awaitStored, k->second.pending, k->second.r.flags) != 0) ? 1 : 0;
    const int laid = (r->recLaid != 0) ? 1 : 0;
    if (laid == 0 && r->recBaseHave == 0) DrBaseTake(r, live);
    int mask = (laid != 0) ? doorrec::DoorRecChangeMaskFor(player, have, have != 0 ? k->second.r : live, live)
                           : doorrec::DoorRecChangeMaskFor(player, 1, DrBaseRec(r, live), live);
    const int noWord = DrNoWord();
    const int weHold = (noWord != 0) ? -1 : DrHoldOfKey(r->key);
    if (noWord != 0 && kept != doorrec::kDrKeptClash)
    {   /* the state and lock are marked: the holder named next stores them or is told of them (DrMarkJudge); a break or the health is held */
        mask = doorrec::DoorRecNoLinkTakes(mask, (int)r->recWasLaid, (g_drMark.find(r->key) != g_drMark.end()) ? 1 : 0, (int)r->recBaseLock, live.lockWord);
        DrMarkNote(r, id, mask, live, 1, (laid != 0 && have != 0) ? 1 : 0, 1);
        mask = doorrec::DoorRecNoLinkLeft(mask);
        if (mask == 0) { ::InterlockedExchange(&r->recHealthNew, 0); return; }   /* its health is as the record has it */
    }
    const int v = doorrec::DoorRecWriteDecide(weHold, laid, mask, await, (kept == doorrec::kDrKeptClash) ? 1 : 0);
    if (v == doorrec::kDrSkipKeyClash)
    {
        ++g_drKeyClash;
        DrLine(r, "change of '" + std::string(r->key) + "' NOT written: record " + id + " is kept for another key ('" + k->second.r.key + "')");
        ::InterlockedExchange(&r->recHealthNew, 0);
        return;
    }
    if (v == doorrec::kDrHoldUntilLaid)
    {   /* the lay writes the facts this change moved over the record it lays (DrLayRow, doorrec::DoorRecHeldMerge) */
        ++g_drHeld;
        const long before = (r->recHeld != 0) ? (long)r->recHeldMask : 0;
        ::InterlockedExchange(&r->recHeldMask, before | (long)mask);
        ::InterlockedExchange(&r->recHeld, 1);
        if (laid != 0)
        {   /* laid, but the holder is not known or a stored record or this game's seed's confirmation is awaited: laid again, and a
               later change is measured from the door as it is now */
            ::InterlockedExchange(&r->recLaid, 0);
            DrBaseTake(r, live);
        }
        if (await != 0) ::InterlockedExchange(&r->recWait, 1);
        else if (weHold < 0) { ::InterlockedExchange(&r->recWait, 2); DrWaitSay(DrSecOfKey(r->key)); }
        if (await != 0 || weHold < 0) DrRowAreaOwe(r);
        ::InterlockedExchange(&g_dirty, 1);
        DrLine(r, "change of " + id + " held until the lay:" + doorrec::DoorRecChangeWords(mask)
                  + (await != 0 ? " (a stored record or this game's seed's confirmation is awaited)" : (weHold < 0 ? " (the holder of its area is not known yet)" : "")));
        return;
    }
    /* T-1333 fold 3: the door is no newer than the record once nothing is left to write (no change, or another game's record wins) */
    const int lost = (laid != 0 && k != g_drec.end() && k->second.lost != 0) ? 1 : 0;
    if (v == doorrec::kDrSkipNoChange)
    {
        ++g_drNoChange; ::InterlockedExchange(&r->recHealthNew, 0);
        if (lost != 0) { g_drec[id].lost = 0; ++g_drLostNoChange; }   /* the door is as the world's record has it: nothing to send again */
        if (laid != 0 && have != 0) DrMarkEnd(r->key, &g_drMarkNoNeed);
        return;
    }
    if (v == doorrec::kDrSkipNotHolder)
    {
        ++g_drNotHolder; ::InterlockedExchange(&r->recHealthNew, 0);
        /* with nobody holding the area no game writes this change: it is marked and judged again (recStateOwed: a state that waited for its pace) */
        DrMarkNote(r, id, mask, live, (st >= 0 || lk >= 0 || r->recStateOwed >= 0) ? 1 : 0, (laid != 0 && have != 0) ? 1 : 0);
        if (lost != 0)
        {   /* the area changed hands between the lay that sent the change again and this write: the door is laid again, from the world's record */
            ::InterlockedExchange(&r->recLaid, 0);
            ::InterlockedExchange(&g_dirty, 1);
        }
        return;
    }
    if (v != doorrec::kDrWrite) return;
    float pos[3] = { 0.0f, 0.0f, 0.0f };
    if (DoorPosPod(r->door, pos) == 0) return;
    const int words = doorrec::DoorRecTickWords(mask, tickMoved);
    if (doorrec::DoorRecStatePaceWaits(words, (int)r->recStateHaveLast, (unsigned int)r->recStateLastAt, (unsigned int)GetCurrentTickMs()) != 0)
    {   /* T-1429 s4 review S2: a state-only change inside its pace - the door tick writes the door's state when the pace is up */
        r->recStateOwed = live.state;   /* review fold 2: and an area leave before then writes this one at once */
        r->recStateOwedPos[0] = pos[0]; r->recStateOwedPos[1] = pos[1]; r->recStateOwedPos[2] = pos[2];
        if (lost != 0) g_drec[id].lostRec = doorrec::DoorRecLostNewest(g_drec[id].lostRec, live);   /* an area leave writes the owed state over it */
        if (::InterlockedExchange(&r->recStateDirty, 1) == 0) ++g_drStatePaced;
        DrRowAreaOwe(r);   /* an area leave before the pace is up writes it (DoorsRecAreaLeft) */
        ::InterlockedExchange(&g_dirty, 1);
        return;
    }
    /* T-1333 fold 3: a write moved by health alone (a hit or a repair that broke or mended nothing) - its line is capped */
    int quiet = 0;   /* T-1546 e: a health-only write's line - 0 written, 1 held, 2 held and kept in the recent-lines record */
    if (words == doorrec::kDrChHealth)
    {
        ::InterlockedIncrement(&g_drHealthLines);
        const int d = QuietLogDecide(&s_rlDrHealthLines, "[DOORREC] written health only", LogKeyOf(id), LogKeyText(id));
        quiet = (d == kLogGateWrite) ? 0 : (d == kLogGateRecord) ? 2 : 1;
    }
    if (DrSend(id, live, pos, 0, "changed:" + doorrec::DoorRecChangeWords(words)
                                 + (player != 0 ? " (a player's piece's door)" : "") + (byRecord != 0 ? " (by its record; this game sees a town door)" : ""), quiet)
        != 0)
    {
        ::InterlockedExchange(&r->recHealthNew, 0);
        if (player != 0) ++g_drPlayerWritten;
        if ((mask & doorrec::kDrChHealth) != 0)
        {
            ++g_drHealthWrites;
            r->recHealthLastAt = GetCurrentTickMs(); r->recHealthHaveLast = 1;   /* T-1333 fold 4: the next health-only write waits its pace from here */
        }
        DrOrdStateSay(r->key, live.gate, words, live.state, player);   /* T-1429 s4 */
        if ((words & doorrec::kDrChState) != 0)
        {   /* review S2: the next state-only write waits its pace from here; a waiting one is carried by this write */
            r->recStateLastAt = GetCurrentTickMs(); r->recStateHaveLast = 1;
            ::InterlockedExchange(&r->recStateDirty, 0);
            r->recStateOwed = -1;
        }
    }
}
/* The lay of one door whose area's record list is complete (doorrec::DoorRecLayDecide): its record onto the door - the held word the
   door road applies (a gate's state, the lock word) and the record's broken, lock level, hardness and lock broken written now (its
   health only with a broken flag that differs, DoorRecLayHealth); or, on the holder with a change held for the row, the facts the held
   change moved written over the record (DoorRecHeldMerge) and that laid; or, with no record, the holder's seed from its own door. 1 laid, 2 seeded, 3 its
   own shown (no record and another game or nobody holds the area, a player's piece, no id, a key clash, a send that failed), 4 the
   held change written, 5 a lost write's change queued again (doorrec::DoorRecLostLay), 0 not now (the row went, a read faulted, or it
   waits for the holder answer or a stored record). */
/* ---- T-1391 fix attempt 2 (F1774 / F1775) ----
   THE DOORS OF A PIECE BY ITS KEY: a building's doors are kept in the area file inside the BUILDING's record ('state<i>' ...), but each
   door's record is named by the DOOR's own key (MakeDoorRecId of DoorKeyBuild's key). Every door row laid here notes its building's key
   (the piece key build.cpp makes: ObjectPositionKey mode 1) and that building's door keys in its door array's order (DoorArrayPod - the
   order 'state<i>' is saved in), once per door key: the own-work check (store.cpp ZoneOwnWorkCheck) finds door i's record by it, also
   after the area left. A registry, filled at the lay (an event), never a sweep. MAIN THREAD */
std::map<std::string, std::vector<std::string> > g_drPieceDoorKeys;   /* piece key -> its door keys by door index */
std::map<std::string, int> g_drDoorKeyNoted;                         /* door keys whose building was noted */
std::map<std::string, int> g_drSeedOwed;                             /* T-1391: piece keys placed by this game (DoorsRecPlacedHere) */
std::map<std::string, int> g_drSeedQueued;                           /* door keys whose seed was queued at the placement */
std::map<std::string, int> g_drSeedSaid;                             /* review fold: door keys whose 'link up - seeded at the lay' was said */
std::map<void*, std::string> g_drSeedOwedPtr;                        /* review fold MAJOR 3: the placed buildings by pointer (dropped at DoorsForgetOwner) */
long long g_drSeedAtPlace = 0, g_drSeedAtPlaceUp = 0, g_drSeedAtPlaceFail = 0, g_drPieceDoorsNoted = 0;
const size_t kDrPieceDoorKeysCap = 8192;
std::string DrOwnerKeyOf(DoorRow* r)
{
    if (r == 0 || r->owner == 0 || r->gate != 0) return std::string();
    char k[kDoorKeyCap];
    k[0] = 0;
    if (ObjectPositionKey(r->owner, k, kDoorKeyCap, "", 2, 1) == 0 || k[0] == 0) return std::string();
    return std::string(k);
}
void DrPieceDoorsNoteOf(void* owner, const std::string& ownerKey, const char* rowKey)
{
    if (owner == 0 || ownerKey.empty() || (rowKey != 0 && g_drDoorKeyNoted.count(rowKey) != 0)) return;
    if (g_drPieceDoorKeys.size() >= kDrPieceDoorKeysCap && g_drPieceDoorKeys.count(ownerKey) == 0) return;
    void* elems[kDoorArrayMax];
    int cnt = 0, raw = 0;
    if (DoorArrayPod(owner, elems, kDoorArrayMax, &cnt, &raw) == 0 || cnt <= 0) return;
    std::vector<std::string> keys;
    for (int i = 0; i < cnt; ++i)
    {
        char key[kDoorKeyCap];
        int gate = 0;
        key[0] = 0;
        if (DoorPlausible(elems[i]) == 0 || DoorKeyBuild(elems[i], key, kDoorKeyCap, &gate, 0) == 0) key[0] = 0;
        keys.push_back(std::string(key));
        if (key[0] != 0) g_drDoorKeyNoted[std::string(key)] = 1;
    }
    g_drPieceDoorKeys[ownerKey] = keys;
    ++g_drPieceDoorsNoted;
}
void DrPieceDoorsNote(DoorRow* r, const std::string& ownerKey) { if (r != 0) DrPieceDoorsNoteOf(r->owner, ownerKey, r->key); }
/* the seed at placement (doorrec::DoorSeedAtPlaceDue), from the lay's wait: one line per door */
void DrSeedAtPlace(DoorRow* r, const std::string& ownerKey, const doorrec::DoorRec& live, const float* pos, const std::string& id, int haveRec, int await)
{
    if (ownerKey.empty() || g_drSeedOwed.count(ownerKey) == 0) return;
    const int noNotebook = (AreaVerdictForDoor(pos) == coopdoor::kDoorAreaNoNotebook) ? 1 : 0;
    const int queuedAlready = g_drSeedQueued.count(r->key) != 0 ? 1 : 0;
    if (doorrec::DoorSeedAtPlaceDue(1, haveRec, await, noNotebook, queuedAlready) == 0)
    {
        if (noNotebook == 0 && queuedAlready == 0 && haveRec == 0 && await == 0 && g_drSeedSaid.count(r->key) == 0)
        {
            g_drSeedSaid[r->key] = 1;   /* said once: the lay seeds it (review fold: never blocks a later seed with the link down) */
            ++g_drSeedAtPlaceUp;
            DebugLog("[DOORREC] door " + id + " key='" + r->key + "' of piece '" + ownerKey + "' placed here: the link is up - seeded at the lay once the area map names its holder");   /* not DrLine: its 60-line session budget is spent by then (T2731 A: 179 lines) */
        }
        return;
    }
    std::vector<char> pay;
    const int st = (live.state == coopdoor::kDoorOpen) ? coopdoor::kDoorOpen : coopdoor::kDoorClosed;
    const int ok = (DoorStateToBytes(r->key, st, live.lockWord, &pay) != 0 && coop::StoreQueueWrite(coopqueue::kQueueFamilyDoor, id, pay) != 0) ? 1 : 0;
    if (ok != 0) g_drSeedQueued[r->key] = 1;   /* review fold: a failed queue is tried again at the next look */
    char b[64];
    _snprintf(b, 63, " (state %d lockWord %d)", st, live.lockWord); b[63] = 0;
    if (ok != 0) ++g_drSeedAtPlace; else ++g_drSeedAtPlaceFail;
    if (ok == 0 && g_drSeedSaid.count(r->key) != 0) return;   /* re-check fold: a failed queue said once per key, the rest counted (door REPORT seedAtPlace) */
    if (ok == 0) g_drSeedSaid[r->key] = 2;
    DebugLog(std::string("[DOORREC] door record SEEDED at placement: ") + id + " key='" + r->key + "' of piece '" + ownerKey + "'" + b
              + (ok != 0 ? " - queued in the outage journal under the door's record id (the link is down), published when it returns"
                         : " - could NOT be queued (a defect)"));
}
/* review fold MAJOR 3: a placed piece's door seeded NOW from its row - at the placement (its door array read then) and at each tick for a
   row of a placed building whose area is not laid (an area first loaded in the outage gets no lay); the lay's own road stays for the
   link-up case, g_drSeedQueued keeps one seed per door. MAIN THREAD */
void DrSeedRowNow(DoorRow* r, const std::string& ownerKey)
{
    if (r == 0 || r->door == 0 || r->ready == 0 || r->gate != 0 || g_drSeedQueued.count(r->key) != 0 || DoorPlausible(r->door) == 0) return;
    const std::string id = doorrec::MakeDoorRecId(r->key);
    if (id.empty()) return;
    doorrec::DoorRec live;
    float pos[3] = { 0.0f, 0.0f, 0.0f };
    if (DrReadLive(r, &live) == 0 || DoorPosPod(r->door, pos) == 0) return;
    DrPieceDoorsNote(r, ownerKey);
    std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(id);
    const int haveRec = (k != g_drec.end() && k->second.have != 0 && k->second.r.key == r->key) ? 1 : 0;
    const int await = (k != g_drec.end() && doorrec::DoorRecAwaitWrite(k->second.awaitStored, k->second.pending, k->second.r.flags) != 0) ? 1 : 0;
    DrSeedAtPlace(r, ownerKey, live, pos, id, haveRec, await);
}
int DrLayRow(DoorRow* r)
{
    {
        const int act = DoorRowActiveAnswer(r);   /* T-1400: unsure - kept, and laid by a later tick (recLaid stays 0) */
        if (act == coopdoor::kDoorActiveUnsure) { ++g_doorUnsureSkips; ::InterlockedExchange(&g_dirty, 1); return 0; }
        if (act != coopdoor::kDoorActiveYes) { ++g_doorDroppedInactive; DropRowKeepWord(r); return 0; }
    }
    if (DoorPlausible(r->door) == 0) return 0;
    {
        char again[kDoorKeyCap];
        int gate = 0;
        again[0] = 0;
        if (DoorKeyBuild(r->door, again, kDoorKeyCap, &gate, 0) == 0 || std::strcmp(again, r->key) != 0) { ++g_doorRowRecycled; DropRow(r); return 0; }
    }
    if (r->recGone != 0)
    {   /* review LOW 3: its piece was dismantled and its record's removal queued - the dying door seeds and lays nothing */
        ++g_drGoneRowSkip;
        ::InterlockedExchange(&r->recLaid, 1);
        ::InterlockedExchange(&r->recHeld, 0);
        DrRowAreaOwe(r);
        return 3;
    }
    int byRecord = 0;
    const int player = DrRecKind(r, &byRecord);   /* review MED 1: a record marked as a player's wins over this game's view */
    if (player < 0)
    {   /* review LOW 5: its building did not read - NOT laid (no record either way); laid again by the area map's next change or the
           area picture settling, a held change kept for it */
        ++g_drKindUnread;
        ::InterlockedExchange(&r->recWait, 2);
        DrRowAreaOwe(r);
        return 0;
    }
    if (byRecord != 0) ++g_drKindByRecord;
    ::InterlockedExchange(&r->recLaid, 1);
    ::InterlockedExchange(&r->recOwn, 0);
    ::InterlockedExchange(&r->recWait, 0);
    DrRowAreaOwe(r);
    const std::string id = doorrec::MakeDoorRecId(r->key);
    if (id.empty()) { ::InterlockedExchange(&r->recHeld, 0); return 3; }
    for (size_t q = 0; q < g_drGoneQ.size(); ++q)   /* the removal of the door that stood here waits for the area's holder: its record is not laid on this one, the area map lays the row again */
        if (g_drGoneQ[q].id == id) { ::InterlockedExchange(&r->recLaid, 0); ::InterlockedExchange(&r->recWait, 2); return 0; }
    doorrec::DoorRec live;
    float pos[3] = { 0.0f, 0.0f, 0.0f };
    if (DrReadLive(r, &live) == 0 || DoorPosPod(r->door, pos) == 0) { ++g_doorReadFault; ::InterlockedExchange(&r->recLaid, 0); return 0; }
    const std::string ownerKey = (r->gate == 0) ? DrOwnerKeyOf(r) : std::string();   /* T-1391 fix attempt 2 */
    DrPieceDoorsNote(r, ownerKey);
    {   /* a marked door the engine made again without the change: laid below as a lost write */
        std::map<std::string, DrMark>::const_iterator mk = g_drMark.find(r->key);
        if (mk != g_drMark.end() && mk->second.door != r->door
            && doorrec::DoorRecMarkSameWord(mk->second.mask, mk->second.state, mk->second.lockWord, live.state, live.lockWord) == 0) DrMarkToLost(r->key);
    }
    std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(id);
    const int kept = doorrec::DoorRecKeptFor((k != g_drec.end() && k->second.have != 0) ? 1 : 0, (k != g_drec.end() && k->second.r.key == r->key) ? 1 : 0);
    if (kept == doorrec::kDrKeptClash)
    {
        ++g_drKeyClash;
        ::InterlockedExchange(&r->recHeld, 0);
        DrLine(r, "door '" + std::string(r->key) + "' NOT laid: record " + id + " is kept for another key ('" + k->second.r.key + "')");
        return 3;
    }
    const int haveRec = (kept == doorrec::kDrKeptSame) ? 1 : 0;
    const int await = (k != g_drec.end() && doorrec::DoorRecAwaitWrite(k->second.awaitStored, k->second.pending, k->second.r.flags) != 0) ? 1 : 0;
    const int lost = (k != g_drec.end() && k->second.lost != 0 && k->second.lostRec.key == r->key) ? 1 : 0;
    if (lost != 0 && g_drResetLink != StoreNotebookLinkGen())
    {   /* the link reset has not run on this link: its area lay, with the new link's records and holder, decides the lost write */
        ::InterlockedExchange(&r->recLaid, 0);
        return 0;
    }
    if (r->recStateDirty != 0 && ::InterlockedExchange(&r->recStateDirty, 0) != 0)
    {   /* T-1429 s4 review S2: a state change waiting for its pace is this game's newer fact - held, so the lay writes it over the record (the
           holder) instead of laying the record's older state on the door */
        ::InterlockedExchange(&r->recHeldMask, (long)r->recHeldMask | (long)doorrec::kDrChState);
        ::InterlockedExchange(&r->recHeld, 1);
    }
    int heldHere = 0;
    const int markDo = DrMarkAtLay(r, id, live, &heldHere);   /* a change made while nobody held the area: held for this lay while its mark stands */
    const int held = (r->recHeld != 0) ? 1 : 0;
    /* the holder is asked only where its answer decides the lay */
    int weHold = ((haveRec != 0 && held == 0 && lost == 0) || await != 0) ? 0 : DrHoldOfKey(r->key);
    if ((lost != 0 || held != 0) && haveRec != 0) weHold = doorrec::DoorRecLostHold(weHold, DrNobodyHoldsArea(DrSecOfKey(r->key)));   /* nobody named yet: a held break waits too */
    weHold = doorrec::DoorRecMarkLayHold(markDo, haveRec, weHold);
    const int what = doorrec::DoorRecLayDecide(haveRec, weHold, (held != 0 || lost != 0) ? 1 : 0, await);
    if (what == doorrec::kDrLayWait)
    {
        ++g_drLayWaited;
        DrSeedAtPlace(r, ownerKey, live, pos, id, haveRec, await);   /* T-1391 fix attempt 2: a new piece's door seeded at its placement */
        ::InterlockedExchange(&r->recLaid, 0);
        ::InterlockedExchange(&r->recWait, (await != 0) ? 1 : 2);   /* laid again by the arrival, or by the area map / the picture settling */
        DrRowAreaOwe(r);
        DrHeldSet(r, heldHere);   /* the mark keeps its change: on the row it would outlive the mark */
        if (await == 0 && markDo == doorrec::kDrMarkNone) DrWaitSay(DrSecOfKey(r->key));   /* a marked door waits for a holder, not for the answer */
        return 0;
    }
    const int heldMask = (int)r->recHeldMask;
    ::InterlockedExchange(&r->recHeld, 0);
    ::InterlockedExchange(&r->recHeldMask, 0);
    r->recBaseHave = 0;   /* laid: a later change is measured from the record (the facts before a held change are taken again if it is laid again) */
    const long carried = r->recWasLaid;
    r->recWasLaid = 1;
    const int lostDo = doorrec::DoorRecLostLay(lost, what, (carried != 0) ? 1 : 0);
    const char* const lostWho = "this game (a change the world server never got, sent again)";
    if (lostDo == doorrec::kDrLostWorldWins)
    {
        g_drec[id].lost = 0; ++g_drLostWorld;
        DebugLog("[DOORREC] the unanswered write of " + id + " is given up: another game holds its area - the world's record is laid - " + DrRecText(k->second.r));
    }
    if (lostDo == doorrec::kDrLostSendDoor)
    {   /* the door keeps what it shows: it goes out as a change of this game's (the live word, then the record: DoorsTick), and every fact
           that differs from the world's record rides in that write (DrWriteRow, which ends the lost write) */
        if (QueueOut(r->key, live.state, live.lockWord, 1, lostWho) == 0)
        {   /* the send queue is full: laid again on the next tick, after this tick's drain */
            ::InterlockedExchange(&r->recLaid, 0);
            ::InterlockedExchange(&g_dirty, 1);
            return 0;
        }
        DoorHeldRow* lh = HeldFor(r->key, 1);
        if (lh != 0)
        {   /* the holder's own state is the area's word */
            ::InterlockedExchange(&lh->state, (long)live.state);
            ::InterlockedExchange(&lh->locked, (long)live.lockWord);
            ::InterlockedExchange(&lh->recWord, 0);
            ::InterlockedExchange(&lh->ofRecord, 0);
        }
        ::InterlockedExchange(&r->recArrived, 0);
        ::InterlockedExchange(&r->localWrite, 0);
        ::InterlockedExchange(&r->holderWord, 0);
        DebugLog("[DOORREC] the unanswered write of " + id + " is sent again from its door - " + DrRecText(live) + " over " + DrRecText(k->second.r));
        return 5;
    }
    if (what == doorrec::kDrLaySeed)
    {   /* T-1082: a player's piece's door seeds its own field set only */
        const int sent = DrSend(id, (player != 0) ? doorrec::DoorRecPlayerFields(live) : doorrec::DoorRecTownFields(live), pos, 1,
                                std::string((held != 0) ? "at this game's lay of the area (the door had no record; a change made before the lay rides with it)"
                                                        : "at this game's lay of the area (the door had no record)") + (player != 0 ? " (a player's piece's door)" : ""));
        if (sent != 0 && player != 0) ++g_drPlayerWritten;
        if (sent != 0) ::InterlockedExchange(&r->recHealthNew, 0);
        if (sent != 0 && lostDo == doorrec::kDrLostSeeded) QueueOut(r->key, live.state, live.lockWord, 1, lostWho);   /* its live word was lost with the write */
        else if (sent != 0 && markDo == doorrec::kDrMarkStore) QueueOut(r->key, live.state, live.lockWord, 1, kDrMarkWho);   /* it had no live word: nobody held the area */
        return (sent != 0) ? 2 : 3;
    }
    if (what == doorrec::kDrLayOwn) { ++g_drOwnShown; ::InterlockedExchange(&r->recOwn, 1); ::InterlockedExchange(&r->recHealthNew, 0); return 3; }   /* seeded if this game takes the area (DoorsRecMapEvent) */
    doorrec::DoorRec rec = k->second.r;
    int heldWritten = 0;
    if (lostDo == doorrec::kDrLostLayCopy)
    {   /* the door was loaded again since: the lost copy, as this kind of door takes it (with a change held since over it), is laid on it
           below, then sent */
        rec = doorrec::DoorRecLostCopyFor(player, rec, k->second.lostRec);
        if (held != 0) rec = (player != 0) ? doorrec::DoorRecPlayerHeldMerge(rec, live, heldMask)
                                           : doorrec::DoorRecHeldMerge(rec, doorrec::DoorRecTownFields(live), heldMask);
    }
    else if (what == doorrec::kDrLayWriteHeld)
    {   /* only the stored facts the held changes moved are this game's (doorrec::DoorRecHeldMerge); every other fact stays the
           record's, so the save's lock, level or health never ride above the world's record */
        const doorrec::DoorRec merged = (player != 0) ? doorrec::DoorRecPlayerHeldMerge(rec, live, heldMask)
                                                      : doorrec::DoorRecHeldMerge(rec, doorrec::DoorRecTownFields(live), heldMask);
        const int mask = doorrec::DoorRecChangeMaskFor(player, 1, rec, merged);
        if (mask != 0)
        {
            DrLine(r, "held change written at the lay: " + id + " key='" + r->key + "' -" + doorrec::DoorRecChangeWords(mask) + " over " + DrRecText(rec));
            if (DrSend(id, merged, pos, 0, "a change made before the lay, written at the lay:" + doorrec::DoorRecChangeWords(mask)) == 0)
            {   /* not sent: the door keeps its own and the change is written at the area's next lay */
                ::InterlockedExchange(&r->recHeld, 1);
                ::InterlockedExchange(&r->recHeldMask, (long)heldMask);
                r->recWasLaid = carried;
                DrHeldSet(r, heldHere);   /* a marked change stays the mark's: judged again at the next area map */
                return 3;
            }
            ++g_drHeldWritten;
            if (player != 0) ++g_drPlayerWritten;
            if ((mask & doorrec::kDrChHealth) != 0) ++g_drHealthWrites;   /* T-1333 fold 3 */
            DrOrdStateSay(r->key, merged.gate, mask, merged.state, player);   /* T-1429 s4 */
            heldWritten = 1;
            rec = k->second.r;   /* the record just written (DrSend keeps it): laid below, so every fact not held is the world's */
        }
        else if (markDo == doorrec::kDrMarkStore) DrMarkEnd(r->key, &g_drMarkNoNeed);   /* the door is as the world's record has it */
    }
    DoorHeldRow* h = HeldFor(r->key, 1);
    if (h != 0)
    {   /* the held word is the door road's cache of the area's word: it takes the laid value, so the apply below and every later
           comparison start from the record and not from this game's save */
        /* T-1429 s4: every door's (a gate's only before); review B1: an older build's record leaves an ordinary door's state; review S1:
           another game's record arriving after the area's lay leaves a live word held here (doorrec::DoorRecLayState) */
        /* a held word that is only an older record's gives way too (doorrec::DoorRecArrivalKeepsLive) */
        const int arrivedNow = (int)::InterlockedExchange(&r->recArrived, 0);
        const int arrived = (lostDo == doorrec::kDrLostLayCopy) ? 0 : doorrec::DoorRecArrivalKeepsLive(arrivedNow, (int)h->ofRecord);
        const int real = doorrec::DoorRecStateReal(rec.flags);
        const int heldNow = (int)h->state;
        if (arrivedNow != 0 && arrived == 0 && real != 0 && heldNow != rec.state) ++g_drRecOverRec;
        const int laidState = doorrec::DoorRecLayState(rec.gate, real, arrived, rec.state, heldNow, live.state);
        if (rec.gate == 0 && real == 0) ++g_drStateNotReal;
        else if (arrived != 0 && (heldNow == 0 || heldNow == 1)) ++g_drStateHeldLive;
        ::InterlockedExchange(&h->state, (long)laidState);
        ::InterlockedExchange(&h->ofRecord, ((rec.gate != 0 || real != 0) && (arrived == 0 || (heldNow != 0 && heldNow != 1))) ? 1 : 0);
        ::InterlockedExchange(&h->locked, (long)rec.lockWord);
        ::InterlockedExchange(&h->recWord, 1);
    }
    ::InterlockedExchange(&r->localWrite, 0);
    ::InterlockedExchange(&r->holderWord, 1);
    ::InterlockedExchange(&r->lockGaveUp, 0);
    ::InterlockedExchange(&r->lockStuck, 0);
    /* T-1082: a player's piece's door takes its lock level, broken flags and health from its piece record only - none of them is laid
       from this record (its held word above carries the lock word and its open / shut state, T-1429 s4); review MED 1: so does a door this game still
       sees as a town's when its record is marked as a player's (DrRecKind) */
    /* T-1333 fold 3: a town door takes the record's health (its holder keeps it current), unless this game's own record is older than
       this door (a change of it not written yet - doorrec::DoorRecDoorNewer): then the door keeps its own and is written on the next tick */
    const int doorNewer = (player == 0 && heldWritten == 0 && lostDo != doorrec::kDrLostLayCopy) ? doorrec::DoorRecDoorNewer((int)r->recHealthNew, rec.writerSlot, StoreMySlot(), DrHoldOfKey(r->key)) : 0;   /* fold 4: and it holds the area now */
    const float layHealth = doorrec::DoorRecLayHealth(rec.broken, live.broken, rec.health, live.health, doorNewer);
    const int wrote = (player == 0) ? DoorsRecApply(r->door, layHealth, rec.broken, rec.hasLock, rec.lockLevel, rec.lockBroken) : 0;
    const int healthLaid = (player == 0 && wrote > 0 && layHealth != live.health) ? 1 : 0;
    if (wrote > 0 && (live.broken != 0) != (rec.broken != 0))
    {   /* T-1488 (log only): the record broke or mended this door here, and whose write it was - its own line, keyed by the door key, the
           first lines of each door in full, then a count a minute (coop_log.h SW_QUIETLOG; not DrLine's per-door budget) */
        static swlogbudget::Gate s_qDrBrokenByRec;
        char t[96]; _snprintf(t, 95, " gen=%u writer=%d", rec.generation, rec.writerSlot); t[95] = 0;
        SW_QUIETLOG(s_qDrBrokenByRec, "[DOORREC] door broken or mended by record", swlogbudget::KeyOf(r->key), r->key,
                    std::string("[DOORREC] door ") + (rec.broken != 0 ? "broken" : "mended") + " by record key='" + r->key + "'" + t);
    }
    if (healthLaid != 0) ++g_drHealthLaid;
    if (doorNewer != 0 && layHealth == live.health && doorrec::DrHealthDiffers(rec.health, live.health) != 0)
    {   /* the door's own change, kept: the next tick writes it (by the holder of the key's area only, DrWriteRow) */
        ::InterlockedExchange(&r->recDirty, 1);
        ::InterlockedExchange(&g_dirty, 1);
    }
    else ::InterlockedExchange(&r->recHealthNew, 0);
    const int hard = doorrec::DoorRecLayHardness(rec.hasLock, live.hasLock, rec.hardness, live.hardness);
    if (hard != 0) DrHardnessWritePod(r->door, rec.hardness);
    ::InterlockedExchange(&g_dirty, 1);
    ++g_drLaidN;
    if (player != 0) ++g_drPlayerLaid;
    DrLine(r, "laid " + id + " key='" + r->key + "' " + DrRecText(rec) + (wrote > 0 ? " - broken, lock or health written on the door" : "")
              + (healthLaid != 0 ? " - its health laid" : "") + (doorNewer != 0 ? " - this game's own change of the door, not written yet, kept" : "")
              + (hard != 0 ? " - the lock's hardness written on the door" : "")
              + (player != 0 ? " (a player's piece's door: its lock word, its state and its hardness only)" : "")
              + (byRecord != 0 ? " (by its record; this game sees a town door)" : ""));
    if (lostDo == doorrec::kDrLostLayCopy)
    {   /* and it goes out as a change of this game's, as above */
        if (QueueOut(r->key, rec.state, rec.lockWord, 1, lostWho) == 0)
        {
            r->recWasLaid = carried;
            ::InterlockedExchange(&r->recLaid, 0);
            return 0;
        }
        DebugLog("[DOORREC] the unanswered write of " + id + " is laid on its door, loaded again since, and sent again - " + DrRecText(rec));
        return 5;
    }
    if (heldWritten != 0 && markDo == doorrec::kDrMarkStore) QueueOut(r->key, rec.state, rec.lockWord, 1, kDrMarkWho);   /* the marked change goes out live too */
    return (heldWritten != 0) ? 4 : 1;
}
/* the records of area c this game holds whose door has no row here - a key that drifted, or a door gone with its building */
int DrRecNoDoor(int c)
{
    int n = 0;
    for (std::map<std::string, DoorRecKept>::const_iterator it = g_drec.begin(); it != g_drec.end(); ++it)
    {
        int sx = -1, sy = -1;
        if (it->second.have == 0 || doorrec::DoorRecIdParse(it->first, &sx, &sy) == 0 || doorrec::DrAreaIndex(sx, sy) != c) continue;
        if (RowByKey(it->second.r.key.c_str()) == 0) ++n;
    }
    return n;
}
/* ============ T-1400 (T-1353 folded, owner 1750 a; F1184 design A): THE OWED DOOR KEYS ============
   A door record of a laid area whose door has no entry here is owed (doorrec::DrOwedSet): added by the lay, by an arriving record and
   by the five drop sites (doorrec::DoorRecOwed*), and looked for by its KEY in one walk of the listed buildings (DoorResolveAreaKeys)
   on events - the area's lay, a door registering in the area (RowFor's wake), the building list settling with another count
   (ObjectWalkCountStamp) - never on a clock. A key found is laid onto its door at once (DrLayRow, the lay's own road). Forgotten
   when the area is left, the link resets or its record is removed. MAIN THREAD. */
doorrec::DrOwedSet g_drOwed;
struct DrOwedTally { int found; int registered; };
std::map<int, DrOwedTally> g_drOwedTally;   /* per owed area, since it was first owed: keys found by key, keys whose door registered by itself */
long long g_drOwedAdded = 0, g_drOwedFound = 0, g_drOwedRegistered = 0, g_drOwedDroppedOnLeave = 0, g_drOwedForgotten = 0, g_drOwedWalks = 0;
long long g_drOwedStampSeen = -1;
long long g_drOwedTorn = 0;   /* review 4: look-up walks discarded because a zone went away during them */
int DrOwedAdd(int c, const std::string& key)
{
    if (c < 0 || c >= 64 * 64 || g_drOwed.Add(c, key) == 0) return 0;
    ++g_drOwedAdded;
    if (g_drOwedTally.find(c) == g_drOwedTally.end()) { DrOwedTally t; t.found = 0; t.registered = 0; g_drOwedTally[c] = t; }
    g_drOwedHas[c] = 1;
    PcaAreaLeftOwe(c);   /* dropped by the area's clean-up (DrOwedLeave) */
    return 1;
}
/* area c owes nothing any more: its one line (when it was owed since the last leave) and its marks cleared */
void DrOwedEmptied(int c)
{
    if (c < 0 || c >= 64 * 64) return;
    g_drOwedHas[c] = 0; g_drOwedWakeArea[c] = 0;
    std::map<int, DrOwedTally>::iterator t = g_drOwedTally.find(c);
    if (t == g_drOwedTally.end()) return;
    char b[240];
    _snprintf(b, 239, "[DOORREC] area %d,%d: no door record owed any more - %d found by key, %d registered by the engine", c / 64, c % 64,
              t->second.found, t->second.registered);
    b[239] = 0;
    DebugLog(b);
    g_drOwedTally.erase(t);
}
/* DropRowKeepWord: the dropped entry's door is owed when it has a record and its area is laid (a drop before the lay is the lay's) */
void DrOwedNoteDrop(const char* key)
{
    if (key == 0 || key[0] == 0) return;
    const int c = DrSecOfKey(key);
    if (c < 0 || c >= 64 * 64) return;
    std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(doorrec::MakeDoorRecId(key));
    if (doorrec::DoorRecOwedAtDrop((k != g_drec.end() && k->second.have != 0) ? 1 : 0, g_drAreaLaid[c]) == 0) return;
    DrOwedAdd(c, std::string(key));
}
/* the area was left (or the link reset): its owed keys are dropped - its next lay owes them again */
void DrOwedLeave(int c)
{
    if (c < 0 || c >= 64 * 64) return;
    g_drOwedDroppedOnLeave += (long long)g_drOwed.Leave(c);
    g_drOwedTally.erase(c);
    g_drOwedHas[c] = 0; g_drOwedWakeArea[c] = 0;
}
/* its record was removed: owed nowhere */
void DrOwedForgetKey(const std::string& key)
{
    const int n = g_drOwed.ForgetKey(key);
    if (n == 0) return;
    g_drOwedForgotten += (long long)n;
    const int c = DrSecOfKey(key.c_str());
    if (c >= 0 && c < 64 * 64 && g_drOwed.Count(c) == 0) DrOwedEmptied(c);
}
/* the lay of area c: every record of it with no entry here is owed; returns how many were newly owed */
int DrOwedAtLay(int c)
{
    int n = 0;
    for (std::map<std::string, DoorRecKept>::const_iterator it = g_drec.begin(); it != g_drec.end(); ++it)
    {
        int sx = -1, sy = -1;
        if (doorrec::DoorRecIdParse(it->first, &sx, &sy) == 0 || doorrec::DrAreaIndex(sx, sy) != c) continue;
        const std::string& key = it->second.r.key;
        if (doorrec::DoorRecOwedAtLay(it->second.have, (RowByKey(key.c_str()) != 0) ? 1 : 0) == 0) continue;
        n += DrOwedAdd(c, key);
    }
    return n;
}
/* ONE walk of the listed buildings for area c's owed keys, each door looked at as DoorResolveByKey looks at it (DoorPlausible first,
   the POD reads, the parent check, the key built last and uncounted; a gate key names its gateway building and doors[0] only), its
   entry made by RowFor with the recycled-address answer, and laid at once in a laid area (DrLayRow, the lay's own road). Keys whose
   door registered by itself are owed no more first. Returns the keys found by key. MAIN THREAD. */
int DoorResolveAreaKeys(int c, int* walked = 0)
{
    if (walked != 0) *walked = 0;
    if (c < 0 || c >= 64 * 64) return 0;
    g_drOwedWakeArea[c] = 0;
    std::map<int, std::set<std::string> >::const_iterator ai = g_drOwed.a.find(c);
    if (ai == g_drOwed.a.end()) { g_drOwedHas[c] = 0; return 0; }
    const std::vector<std::string> keys(ai->second.begin(), ai->second.end());
    std::map<int, DrOwedTally>::iterator t = g_drOwedTally.find(c);
    int anyGate = 0, anyPlain = 0;
    for (size_t k = 0; k < keys.size(); ++k)
    {
        if (RowByKey(keys[k].c_str()) != 0)
        {
            g_drOwed.Found(c, keys[k]); ++g_drOwedRegistered;
            if (t != g_drOwedTally.end()) ++t->second.registered;
            continue;
        }
        if (DoorKeyIsGate(keys[k].c_str()) != 0) anyGate = 1; else anyPlain = 1;
    }
    if (g_drOwed.Count(c) == 0) { DrOwedEmptied(c); return 0; }
    if (EngineWritesBlocked()) return 0;   /* the next event asks again */
    const long long gen0 = BoxWalkGen();   /* review 4: a zone taken apart during the walk discards it (InteriorPieceIds' guard) */
    const int n = ObjectActiveBuildingCount();
    ++g_drOwedWalks;
    if (walked != 0) *walked = 1;
    if (n <= 0 && ObjectWalkUnsettled() != 0)
    {   /* review 1: the list could not settle - asked again on the next tick (it settles when the zone churn stops) */
        g_drOwedWakeArea[c] = 1; ::InterlockedExchange(&g_drOwedWake, 1);
        if (walked != 0) *walked = 0;
        return 0;
    }
    int found = 0;
    std::vector<DoorRow*> laidNow;
    std::vector<std::string> foundKeys;
    for (int i = 0; i < n && g_drOwed.Count(c) != 0; ++i)
    {
        void* b = ObjectActiveBuildingAt(i);
        void* elems[kDoorArrayMax];
        int cnt = 0, raw = 0, gateHere = 0;
        char bkey[kDoorKeyCap];
        if (b == 0) continue;
        bkey[0] = 0;
        if (anyGate != 0 && ObjectPositionKey(b, bkey, kDoorKeyCap, "gate", 3, 1) != 0 && g_drOwed.Has(c, std::string(bkey)) != 0) gateHere = 1;   /* countIt 3 books nothing */
        if (gateHere == 0 && anyPlain == 0) continue;
        if (DoorArrayPod(b, elems, kDoorArrayMax, &cnt, &raw) == 0 || cnt <= 0) continue;
        const int lim = (gateHere != 0) ? 1 : cnt;
        for (int j = 0; j < lim; ++j)
        {
            void* d = elems[j];
            void* parent = 0;
            char again[kDoorKeyCap];
            int st = 0, doa = 0, lk = 0, wants = 0, broken = 0, keyEqual = 0;
            if (d == 0) continue;
            const int plausible = DoorPlausible(d);
            const int stateOk = (plausible != 0 && DoorReadPod(d, &st, &doa, &lk, &wants, &broken) != 0) ? 1 : 0;
            const int parentOk = (stateOk != 0 && DoorParentPod(d, &parent) != 0 && parent == b) ? 1 : 0;
            again[0] = 0;
            if (gateHere != 0)
            {
                keyEqual = parentOk;
                if (keyEqual != 0) { std::strncpy(again, bkey, kDoorKeyCap - 1); again[kDoorKeyCap - 1] = 0; }
            }
            else
                keyEqual = (parentOk != 0 && ObjectPositionKey(d, again, kDoorKeyCap, "", 3, 1) != 0   /* countIt 3 books nothing */
                            && g_drOwed.Has(c, std::string(again)) != 0) ? 1 : 0;
            if (coopdoor::DoorResolveAccept(plausible, stateOk, parentOk, keyEqual) != coopdoor::kDoorResolveAccept) continue;
            DoorRow* r = RowFor(d, again, gateHere, b);
            if (r != 0 && std::strcmp(r->key, again) != 0)
            {   /* review-p8o M-2's answer, as DoorResolveByKey gives it: a recycled address's row is dropped and remade for this key */
                ++g_doorResolveRecycledRow;
                DropRow(r);
                r = RowFor(d, again, gateHere, b);
                if (r != 0 && std::strcmp(r->key, again) != 0) r = 0;
            }
            if (r == 0) continue;
            g_drOwed.Found(c, std::string(again));
            foundKeys.push_back(std::string(again));
            ++found; ++g_drOwedFound;
            if (t != g_drOwedTally.end()) ++t->second.found;
            laidNow.push_back(r);
            static swlogbudget::Gate s_qDrOwedKey;   /* each area's found-key lines: about 5 a minute */
            const int owedGate = QuietLogDecide(&s_qDrOwedKey, "[DOORREC] owed key found", (unsigned long long)c, 0);
            if (owedGate != kLogGateWrite) ++g_drLinesSuppressed;
            if (owedGate != kLogGateDrop)
            {
                char kb[320];
                _snprintf(kb, 319, "[DOORREC] owed key=%s found by key (area %d,%d)", again, c / 64, c % 64);
                kb[319] = 0;
                if (owedGate == kLogGateWrite) DebugLog(kb); else HeldLineKeep(kb);
            }
        }
    }
    if (BoxWalkGen() != gen0)
    {   /* review 4: a zone went away during the walk - the entries it made are dropped unused and their keys owed again, for the
           next tick (the walk's own lines stand; owedTorn counts these) */
        for (size_t k = 0; k < laidNow.size(); ++k)
            if (laidNow[k]->ready != 0 && std::strcmp(laidNow[k]->key, foundKeys[k].c_str()) == 0) DropRow(laidNow[k]);
        for (size_t k = 0; k < foundKeys.size(); ++k) g_drOwed.Add(c, foundKeys[k]);
        if (t != g_drOwedTally.end()) t->second.found -= (int)foundKeys.size();
        g_drOwedFound -= (long long)foundKeys.size();
        ++g_drOwedTorn;
        g_drOwedHas[c] = 1; g_drOwedWakeArea[c] = 1; ::InterlockedExchange(&g_drOwedWake, 1);
        PcaAreaLeftOwe(c);   /* the keys owed again are dropped by the area's clean-up (DrOwedLeave) */
        if (walked != 0) *walked = 0;
        return 0;
    }
    if (g_drAreaLaid[c] != 0)
        for (size_t k = 0; k < laidNow.size(); ++k)
        {
            DoorRow* r = laidNow[k];
            if (r->door == 0 || r->ready == 0 || r->recLaid != 0 || r->recWait != 0) continue;
            if (r->recBaseHave == 0) DrBaseRetake(r);   /* as the tick takes a door's facts before its lay */
            DrLayRow(r);
        }
    g_drOwedWakeArea[c] = 0;   /* the walk's own RowFor calls woke it */
    if (g_drOwed.Count(c) == 0) DrOwedEmptied(c);
    return found;
}
/* review 1 (T-1400): a zone of area c finished loading (build.cpp's zone scan walked it) - its owed keys are looked up by key on the next
   tick. An event; nothing when the area owes nothing. */
void DrOwedAreaLoaded(int c)
{
    if (c < 0 || c >= 64 * 64 || g_drOwedHas[c] == 0) return;
    g_drOwedWakeArea[c] = 1;
    ::InterlockedExchange(&g_drOwedWake, 1);
}
/* review 3 (T-1400): every owed key forgotten - the link reset (no area laid) and the world's teardown */
void DrOwedClearAll()
{
    while (!g_drOwed.a.empty()) DrOwedLeave(g_drOwed.a.begin()->first);
    g_drOwedTally.clear();
    std::memset(g_drOwedHas, 0, sizeof(g_drOwedHas));
    std::memset(g_drOwedWakeArea, 0, sizeof(g_drOwedWakeArea));
    ::InterlockedExchange(&g_drOwedWake, 0);
    g_drOwedStampSeen = -1;
}
/* DoorsTick, above its idle gate, only while a key is owed: a door registered in an owed area, or the building list settled with
   another count - the areas concerned are looked up by key, one walk each */
void DrOwedTick()
{
    if (g_drOwed.a.empty() || EngineWritesBlocked()) return;
    const long long stamp = ObjectWalkCountStamp(0);
    const int listMoved = (stamp != g_drOwedStampSeen) ? 1 : 0;
    const int woken = (::InterlockedExchange(&g_drOwedWake, 0) != 0) ? 1 : 0;
    if (listMoved == 0 && woken == 0) return;
    std::vector<int> areas;
    for (std::map<int, std::set<std::string> >::const_iterator it = g_drOwed.a.begin(); it != g_drOwed.a.end(); ++it)
        if (listMoved != 0 || g_drOwedWakeArea[it->first] != 0) areas.push_back(it->first);
    int walkedAll = 1;
    for (size_t i = 0; i < areas.size(); ++i)
    {
        int w = 0;
        DoorResolveAreaKeys(areas[i], &w);
        if (w == 0) walkedAll = 0;
    }
    if (walkedAll != 0) g_drOwedStampSeen = ObjectWalkCountStamp(0);   /* this walk's own settling is not a new event; a skipped walk keeps it owed (review 1) */
}
/* the removal of door record id (c: the area of its key) is queued, once */
void DrGoneQueue(const std::string& id, int c)
{
    for (size_t i = 0; i < g_drGoneQ.size(); ++i)
        if (g_drGoneQ[i].id == id) return;
    DrGone g;
    g.id = id; g.c = c;
    g_drGoneQ.push_back(g);
    ++g_drGoneQueued;
}
/* The queued removals of area c (c < 0: of every area), each as doorrec::DoorRecGoneDecide says: sent and forgotten here, kept (the
   area's list not complete here, the holder not known, the link down), or dropped. Returns the removals sent. */
int DrGoneFlush(int c)
{
    int sent = 0;
    size_t i = 0;
    while (i < g_drGoneQ.size())
    {
        const DrGone g = g_drGoneQ[i];
        if (c >= 0 && g.c != c) { ++i; continue; }
        const int listDone = (g.c >= 0 && g.c < 64 * 64 && g_drAreaLaid[g.c] != 0) ? 1 : 0;
        const int weHold = (listDone != 0) ? DrHoldOfArea(g.c) : -1;
        std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(g.id);
        const int v = doorrec::DoorRecGoneDecide(listDone, weHold, (k != g_drec.end() && k->second.have != 0) ? 1 : 0);
        if (v == doorrec::kDrGoneWait) { ++i; continue; }
        if (v == doorrec::kDrGoneSend)
        {
            if (!StoreSendDoorGone(g.id)) { ++i; continue; }   /* not sent: tried again at the area's next lay or the next area map */
            if (k != g_drec.end()) DrOwedForgetKey(k->second.r.key);   /* T-1400 */
            g_drec.erase(g.id);
            ++sent; ++g_drRemoved;
            DebugLog("[DOORREC] removed " + g.id + " from the world server");
        }
        else ++g_drGoneDropped;
        g_drGoneQ.erase(g_drGoneQ.begin() + i);
    }
    return sent;
}
/* Whether door key `key` names a live door here: doorrec::kDrResolveFound (a row, or the walk finds the door - DoorResolveByKey then
   makes its row), kDrResolveNoDoor (a complete walk of the loaded buildings finds no door for it), kDrResolveUnsure (no building
   listed, a check refused or a full registry - DoorResolveByKey's own exit counters say which). */
int DrKeyResolve(const char* key)
{
    if (RowByKey(key) != 0) return doorrec::kDrResolveFound;
    if (ObjectActiveBuildingCount() <= 0) return doorrec::kDrResolveUnsure;
    const long long noDoor = (long long)g_doorResolveMissedNoDoor, noBuilding = (long long)g_doorResolveMissedNoBuilding;
    if (DoorResolveByKey(key) != 0) return doorrec::kDrResolveFound;
    return ((long long)g_doorResolveMissedNoDoor != noDoor || (long long)g_doorResolveMissedNoBuilding != noBuilding) ? doorrec::kDrResolveNoDoor : doorrec::kDrResolveUnsure;
}
/* Area c's town was rebuilt here and the area is laid since (g_drRebuilt 2): its holder queues the removal of the area's door records
   whose key names no live door here (DrKeyResolve, doorrec::DoorRecRebuiltRemoveList - a registry row missing is not enough: a walk
   that cannot tell keeps the record); another game drops the mark; with the holder not known it waits for the next area map. Run from
   the lay and the area map event (DoorsRecMapEvent), never on a clock. */
void DrRebuiltSweep(int c)
{
    if (c < 0 || c >= 64 * 64 || g_drRebuilt[c] == 0) return;
    const int laid = (g_drRebuilt[c] == 2 && g_drAreaLaid[c] != 0) ? 1 : 0;
    const int v = doorrec::DoorRecRebuiltDecide(laid, (laid != 0) ? DrHoldOfArea(c) : -1);
    if (v == doorrec::kDrRebuiltWait) return;
    g_drRebuilt[c] = 0;
    if (v != doorrec::kDrRebuiltSweep) return;
    std::vector<std::string> ids, keys;
    for (std::map<std::string, DoorRecKept>::const_iterator it = g_drec.begin(); it != g_drec.end(); ++it)
    {
        int sx = -1, sy = -1;
        if (it->second.have == 0 || doorrec::DoorRecIdParse(it->first, &sx, &sy) == 0 || doorrec::DrAreaIndex(sx, sy) != c) continue;
        ids.push_back(it->first);
        keys.push_back(it->second.r.key);
    }
    std::vector<int> rs;
    for (size_t i = 0; i < keys.size(); ++i) rs.push_back(DrKeyResolve(keys[i].c_str()));
    const std::vector<std::string> gone = doorrec::DoorRecRebuiltRemoveList(ids, rs);
    for (size_t i = 0; i < gone.size(); ++i) DrGoneQueue(gone[i], c);
    char b[260];
    _snprintf(b, 259, "[DOORREC] area %d,%d: its town was rebuilt here - %d door record(s) that name no live door here are removed, %d kept"
              " (a live door answers, or the walk could not tell)", c / 64, c % 64, (int)gone.size(), (int)(ids.size() - gone.size()));
    b[259] = 0;
    DebugLog(b);
    DrGoneFlush(c);
}

/* ============ P8n-c (review-p8n-b M-3): THE RE-ARM CLOCK, ON ITS OWN CADENCE ============
   MAIN THREAD, above the idle gate, at most once every kDoorReArmSweepMs and only while
   g_doorChurnWatch says at least one row has given up on churn - so the idle cost is one interlocked
   read per tick and the busy cost is one 256-slot pass per SECOND over rows that have given up, not a
   whole DoorsTick per FRAME for thirty seconds.  It makes no engine WRITE: it reads the door's own
   state through the guarded POD read, after the engine's own active-zone walk has listed the row, and
   asks src/common/doorsync.h whether thirty seconds of continuous agreement have passed.  A row it
   re-arms marks the tick dirty ONCE, so the applier gets a look at a row it may now correct again. */
void DoorChurnReArmSweep(unsigned long nowMs)
{
    int any = 0;
    int i;
    for (i = 0; i < kDoorRows; ++i)
    {
        DoorRow* r = &g_rows[i];
        if (r->door == 0 || r->ready == 0) continue;
        if (r->gaveUpChurn == 0 || r->gaveUp != 0) continue;
        any = 1;                                  /* a row still given up keeps the sweep armed */
        if (DoorRowStillActive(r) == 0) continue; /* never a call through a pointer the engine let go */
        {
            const DoorHeldRow* h = HeldFor(r->key, 0);
            coopdoor::DoorChurn c;
            int s2 = 0, d2 = 0, l2 = 0, w2 = 0, b2 = 0;
            c.undone = (long)r->undone;
            c.firstMs = (unsigned long)(long)r->churnFirstMs;
            c.gaveUp = 1;
            c.agreeing = (int)r->churnAgreeing;
            c.agreeSinceMs = (unsigned long)(long)r->churnAgreeMs;
            if (h != 0 && (h->state == 0 || h->state == 1)
                && DoorReadPod(r->door, &s2, &d2, &l2, &w2, &b2) != 0
                && coopdoor::DoorStateIsTerminal(s2) != 0 && s2 == (int)h->state)
            {
                if (coopdoor::DoorChurnNoteAgreement(&c, nowMs) != 0) ++g_doorChurnReArmed;
            }
            else coopdoor::DoorChurnNoteDisagreement(&c);
            ::InterlockedExchange(&r->undone, c.undone);
            ::InterlockedExchange(&r->churnFirstMs, (long)c.firstMs);
            ::InterlockedExchange(&r->gaveUpChurn, (long)c.gaveUp);
            ::InterlockedExchange(&r->churnAgreeing, (long)c.agreeing);
            ::InterlockedExchange(&r->churnAgreeMs, (long)c.agreeSinceMs);
            if (c.gaveUp == 0)
            {
                ::InterlockedExchange(&r->churnLogged, 0);
                ::InterlockedExchange(&g_dirty, 1);
            }
        }
    }
    if (any == 0) ::InterlockedExchange(&g_doorChurnWatch, 0);
}

} // namespace

/* T-1391 fix attempt 2 (doors.h); review fold MAJOR 3: the building's doors read NOW (its door array, as DrPieceDoorsNote), each
   registered and seeded at once; a door made later registers by itself and is seeded at the tick (DrSeedRowNow) or its lay */
void DoorsRecPlacedHere(const std::string& pieceKey, void* building)
{
    if (pieceKey.empty()) return;
    if (g_drSeedOwed.size() >= kDrPieceDoorKeysCap) g_drSeedOwed.erase(g_drSeedOwed.begin());
    g_drSeedOwed[pieceKey] = 1;
    if (building == 0) return;
    if (g_drSeedOwedPtr.size() >= kDrPieceDoorKeysCap) g_drSeedOwedPtr.erase(g_drSeedOwedPtr.begin());
    g_drSeedOwedPtr[building] = pieceKey;
    DrPieceDoorsNoteOf(building, pieceKey, 0);
    void* elems[kDoorArrayMax];
    int cnt = 0, raw = 0;
    if (DoorArrayPod(building, elems, kDoorArrayMax, &cnt, &raw) == 0) return;
    for (int i = 0; i < cnt; ++i)
    {
        char key[kDoorKeyCap];
        int gate = 0;
        void* owner = 0;
        key[0] = 0;
        if (DoorPlausible(elems[i]) == 0 || DoorKeyBuild(elems[i], key, kDoorKeyCap, &gate, &owner) == 0 || key[0] == 0 || gate != 0) continue;
        DoorRow* r = RowFor(elems[i], key, gate, owner);
        if (r != 0) DrSeedRowNow(r, pieceKey);
    }
}
/* re-check fold nit: an own piece taken down (build.cpp PieceRecRemoved) - its entries leave, whether or not any door was noted */
void DoorsRecPieceGone(const std::string& pieceKey)
{
    g_drSeedOwed.erase(pieceKey);
    std::map<std::string, std::vector<std::string> >::iterator it = g_drPieceDoorKeys.find(pieceKey);
    if (it != g_drPieceDoorKeys.end())
    {
        for (size_t q = 0; q < it->second.size(); ++q) { g_drDoorKeyNoted.erase(it->second[q]); g_drSeedQueued.erase(it->second[q]); g_drSeedSaid.erase(it->second[q]); }
        g_drPieceDoorKeys.erase(it);
    }
    for (std::map<void*, std::string>::iterator p = g_drSeedOwedPtr.begin(); p != g_drSeedOwedPtr.end();) { if (p->second == pieceKey) g_drSeedOwedPtr.erase(p++); else ++p; }
}
/* review fold MAJOR 2: a piece's door keys leave every T-1391 map when its doors' records are removed (dismantle / ruin / gone) */
void DrPieceDoorKeysForget(const std::string& doorKey)
{
    g_drDoorKeyNoted.erase(doorKey); g_drSeedQueued.erase(doorKey); g_drSeedSaid.erase(doorKey);
    for (std::map<std::string, std::vector<std::string> >::iterator it = g_drPieceDoorKeys.begin(); it != g_drPieceDoorKeys.end();)
    {
        bool has = false;
        for (size_t q = 0; q < it->second.size() && !has; ++q) has = (it->second[q] == doorKey);
        if (has) { g_drSeedOwed.erase(it->first); g_drPieceDoorKeys.erase(it++); }
        else ++it;
    }
}
int DoorsKeysOfPiece(const std::string& pieceKey, std::vector<std::string>* out)
{
    out->clear();
    std::map<std::string, std::vector<std::string> >::const_iterator it = g_drPieceDoorKeys.find(pieceKey);
    if (it == g_drPieceDoorKeys.end()) return 0;
    *out = it->second;
    return 1;
}
int DoorsRecContentHere(const std::string& doorKey, int* state, int* lockWord)
{
    *state = 0; *lockWord = 0;
    std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(doorrec::MakeDoorRecId(doorKey));
    if (k == g_drec.end() || k->second.have == 0 || k->second.r.key != doorKey) return 0;
    *state = k->second.r.state; *lockWord = k->second.r.lockWord;
    return 1;
}

/* T-860: the holder answer of area c as the door road asks it (DrHoldOfArea: 1 this game, 0 another game or nobody, -1 not known
   yet) and the area's centre point - spawn.cpp's cage record road judges and places a cage record as a door record is. */
int DoorAreaHoldOf(int c) { return DrHoldOfArea(c); }
void DoorAreaCentre(int c, float* p)
{
    p[0] = 0.0f; p[1] = 0.0f; p[2] = 0.0f;
    if (c < 0 || c >= 64 * 64) return;
    Sector s;
    s.x = c / 64; s.y = c % 64;
    SectorCentrePointTS(s, p);
}

/* ============================ THE PUBLIC HALF ============================ */

/* P15 fold 1 (review-p15 CRASH 1a), MAIN THREAD: see doors.h.  The building is live (the caller is about to call setDestroyed on it),
   so its door array is read once, POD, before the flip; a row is dropped when its recorded owner IS the building, or its door is one
   the array lists (a row registered with no owner).  A row still being claimed (ready 0) is left to its claimer, as the purge sweep
   does - the owner-route test above refuses it later if its door is gone.  The holder table is keyed by KEY and is kept: the doors a
   repair makes under the same keys take the holder's state as ordinary new rows. */
void DoorsForgetOwner(void* building)
{
    void* elems[kDoorArrayMax];
    int cnt = 0, raw = 0, i, j;
    if (building == 0) return;
    g_drSeedOwedPtr.erase(building);   /* T-1391 review fold MAJOR 3: the pointer names no placed building after this */
    if (DoorArrayPod(building, elems, kDoorArrayMax, &cnt, &raw) == 0) cnt = 0;
    for (i = 0; i < kDoorRows; ++i)
    {
        DoorRow* r = &g_rows[i];
        void* d = r->door;
        int mine;
        if (d == 0 || r->ready == 0) continue;
        mine = (r->owner == building) ? 1 : 0;
        for (j = 0; mine == 0 && j < cnt; ++j)
            if (elems[j] == d) mine = 1;
        if (mine == 0) continue;
        ++g_doorRowsForgotten;
        DrMarkEnd(r->key, &g_drMarkGone);   /* the door goes with its building: one made again takes the world's record */
        DropRow(r);
    }
}

/* ============================ A WORLD DOOR'S RECORD: THE PUBLIC HALF (see doors.h) ============================ */
void DoorsRecAreaLay(int c)
{
    if (c < 0 || c >= 64 * 64 || g_drAreaLaid[c] != 0) return;
    g_drAreaLaid[c] = 1;
    PcaAreaLeftOwe(c);   /* its laid mark and its rebuilt mark's 2 are the clean-up's (DoorsRecAreaLeft) - a lay may run for an area not loaded (the test lever) */
    int removed = DrGoneFlush(c);   /* before the lay: a door built where a removed one stood never takes its lock */
    int laid = 0, seeded = 0, own = 0, heldWritten = 0, waiting = 0;
    if (!EngineWritesBlocked())
    {
        for (int i = 0; i < kDoorRows; ++i)
        {
            if (g_rows[i].door == 0 || g_rows[i].ready == 0 || g_rows[i].recLaid != 0 || DrSecOfKey(g_rows[i].key) != c) continue;
            const int v = DrLayRow(&g_rows[i]);
            if (v == 1) ++laid; else if (v == 2) ++seeded; else if (v == 3) ++own; else if (v == 4) ++heldWritten;
            else if (g_rows[i].recWait != 0) ++waiting;
        }
    }
    ::InterlockedExchange(&g_dirty, 1);   /* a door of the area that registers later (or one a blocked tick left) is laid by DoorsTick */
    if (g_drRebuilt[c] == 1) g_drRebuilt[c] = 2;   /* a rebuilt town's area: swept now, its buildings scanned and its doors laid (DrRebuiltSweep) */
    if (!EngineWritesBlocked()) DrRebuiltSweep(c);   /* else at the next area map */
    removed += DrGoneFlush(c);
    /* T-1400: the records with no door entry here are owed and looked up by key now (one walk); the rest wait for an event */
    const int owedNew = DrOwedAtLay(c);
    int layWalked = 0;
    const int byKey = (g_drOwed.Count(c) != 0) ? DoorResolveAreaKeys(c, &layWalked) : 0;
    if (layWalked != 0) g_drOwedStampSeen = ObjectWalkCountStamp(0);   /* review 1: only a walk that ran takes the list's stamp */
    const int noDoor = DrRecNoDoor(c);   /* owed after the look-up */
    g_drRecNoDoor += noDoor;
    char b[520];
    _snprintf(b, 519, "[DOORREC] area %d,%d records laid: %d door(s) laid from their record, %d seeded, %d held change(s) written over their record,"
              " %d showing their own (no record and another game or nobody holds the area, or a player's piece), %d waiting for the holder"
              " answer or a stored record, %d record(s) with no door here after the look-up by key (%d owed, %d found by key), %d queued removal(s) sent",
              c / 64, c % 64, laid, seeded, heldWritten, own, waiting, noDoor, owedNew, byKey, removed);
    b[519] = 0;
    DebugLog(b);
}
/* T-1429 s4 review fold 2: a state-only write still waiting for its pace when the door's area is left is written NOW - one event, not a
   timer - from the state kept when it was made to wait (the door is not read: it may be gone with the area), over the record kept here,
   while this game still holds the key's area (doorrec::DoorRecStateOwedFlush); otherwise dropped and counted with one line (capped).
   With a lost write for the door (DrLostSettle) the state goes out over that write's facts, which the kept record lacks; not written,
   the lost write takes the state and the door's next lay decides both. */
void DrStateOwedFlush(DoorRow* r, const char* why)
{
    if (r == 0 || r->recStateDirty == 0 || ::InterlockedExchange(&r->recStateDirty, 0) == 0) return;
    const int owed = (int)r->recStateOwed;
    r->recStateOwed = -1;
    const std::string id = doorrec::MakeDoorRecId(r->key);
    std::map<std::string, DoorRecKept>::iterator k = id.empty() ? g_drec.end() : g_drec.find(id);
    const int have = (k != g_drec.end() && k->second.have != 0 && k->second.r.key == r->key) ? 1 : 0;
    const int lost = (k != g_drec.end() && k->second.lost != 0 && k->second.lostRec.key == r->key) ? 1 : 0;
    const int await = (k != g_drec.end() && doorrec::DoorRecAwaitWrite(k->second.awaitStored, k->second.pending, k->second.r.flags) != 0) ? 1 : 0;
    const int weHold = DrHoldOfKey(r->key);
    const int recState = doorrec::DoorRecOwedRecState(have, lost, (have != 0) ? k->second.r.state : -1);
    if (doorrec::DoorRecStateOwedFlush(owed, weHold, have, recState, await) != 0)
    {
        doorrec::DoorRec rec = k->second.r;   /* the record this game keeps (a player door's field set stays one) */
        if (lost != 0) rec = doorrec::DoorRecLostCopyFor(doorrec::DoorRecIsPlayer(rec), rec, k->second.lostRec);
        rec.state = owed;
        if (DrSend(id, rec, r->recStateOwedPos, 0, std::string("a state change owed by its pace, written at once at ") + why + " (s4)") != 0)
        {
            ++g_drStateOwedWritten;
            r->recStateLastAt = GetCurrentTickMs(); r->recStateHaveLast = 1;
            DrOrdStateSay(r->key, rec.gate, doorrec::kDrChState, owed, doorrec::DoorRecIsPlayer(rec));
            return;
        }
    }
    else if (owed == 0 || owed == 1) { if (weHold == 1 && have != 0 && await == 0) { ++g_drStateOwedNone; return; } }
    if (weHold == 0 && have != 0 && (owed == 0 || owed == 1) && owed != k->second.r.state && DrNobodyHoldsArea(DrSecOfKey(r->key)) != 0)
        DrMarkSet(r, id, doorrec::kDrChState, owed, (int)r->locked);   /* the area was given up to nobody before the pace let it be written */
    if (lost != 0 && (owed == 0 || owed == 1)) k->second.lostRec.state = owed;
    ++g_drStateOwedLost;
    ::InterlockedIncrement(&g_drStateApplyLines);
    const int sw_qd = QuietLogDecide(&s_rlDrStateOwed, "[DOOR] record state owed door", LogKeyOf(r->key), LogKeyText(r->key));   /* T-1546 e */
    if (sw_qd != kLogGateWrite) ++g_drStateLinesSuppressed;
    if (sw_qd != kLogGateDrop)
    {
        char sb[260];
        _snprintf(sb, 259, "[DOOR] record state owed door=%s %s NOT written at %s (holder=%d record=%d awaited=%d) - the live sync carries it; the area's holder writes the door's next change",
                  r->key, DrStateWord(owed), why, weHold, have, await);
        sb[259] = 0;
        RateLogOut(sw_qd, sb);
    }
    else ++g_drStateLinesSuppressed;
}
void DoorsRecAreaLoaded(int c) { DrOwedAreaLoaded(c); }
void DoorsRecAreaLeft(int c)
{
    if (c < 0 || c >= 64 * 64) return;
    const int unheard = (g_drAreaLaid[c] == 0 || DrNoWord() != 0) ? 1 : 0;   /* not laid on this link (left before it came up), or left with the world server silent */
    g_drAreaLaid[c] = 0;
    DrOwedLeave(c);   /* T-1400: its owed keys too - its next lay owes them again */
    if (g_drRebuilt[c] == 2) g_drRebuilt[c] = 1;   /* swept after the area's next lay */
    for (int i = 0; i < kDoorRows; ++i)
        if (g_rows[i].door != 0 && g_rows[i].ready != 0 && DrSecOfKey(g_rows[i].key) == c)
        {
            /* T-1429 s4 review fold 2: a state write its pace still owes is written now, while the area map may still name this game */
            if (g_rows[i].recStateDirty != 0) DrStateOwedFlush(&g_rows[i], "the area's leave");
            ::InterlockedExchange(&g_rows[i].recLaid, 0);
            ::InterlockedExchange(&g_rows[i].recWait, 0);
            ::InterlockedExchange(&g_rows[i].recArrived, 0);   /* review fold 2: the next lay is the area's own load lay, never an arrival's */
        }
    if (unheard != 0)
    {   /* no holder ever heard of these changes: each goes on as a lost write, sent at the area's next lay if this game holds it then. A change made
           where another game holds the area is given up there: with its door gone there is nothing to report it from */
        std::vector<std::string> keys;
        for (std::map<std::string, DrMark>::const_iterator it = g_drMark.begin(); it != g_drMark.end(); ++it)
            if (DrSecOfKey(it->first.c_str()) == c) keys.push_back(it->first);
        for (size_t i = 0; i < keys.size(); ++i) DrMarkToLost(keys[i]);
    }
    DrMarkEndArea(c, &g_drMarkLeft);   /* its next load lays the world's record */
    DrWordForget(c);
}
void DoorsRecLinkReset()
{
    std::memset(g_drAreaLaid, 0, sizeof(g_drAreaLaid));
    CageRecAreaReset(0);   /* T-1552: the cage road's area marks too (spawn.cpp) */
    DrOwedClearAll();   /* T-1400: no area is laid, so none owes */
    for (int c = 0; c < 64 * 64; ++c)
        if (g_drRebuilt[c] == 2) g_drRebuilt[c] = 1;
    /* the area's record list on the new link says whether a record exists: a refused seed's wait ends with it */
    for (std::map<std::string, DoorRecKept>::iterator it = g_drec.begin(); it != g_drec.end(); ++it)
    {
        it->second.awaitStored = 0;
        DrLostSettle(it->first, it->second);   /* no answer comes on this link for a write sent on an earlier one */
    }
    g_drResetLink = StoreNotebookLinkGen();
    /* a change nobody could store stays marked: its door's lay on this link waits with it (DrMarkAtLay) until the holder named now stores it or
       was told of it; another game's newer record in this link's list ends it (DoorRecordArrive) */
    for (std::map<std::string, DrMark>::iterator m = g_drMark.begin(); m != g_drMark.end(); ++m) doorrec::DoorRecMarkNewLink(&m->second);
    DrWordForget(-1);
    /* every row is laid again; a change held for a row stays held, and its lay writes it */
    for (int i = 0; i < kDoorRows; ++i)
        if (g_rows[i].door != 0 && g_rows[i].ready != 0)
        {
            ::InterlockedExchange(&g_rows[i].recLaid, 0);
            ::InterlockedExchange(&g_rows[i].recWait, 0);
            ::InterlockedExchange(&g_rows[i].recArrived, 0);   /* review fold 2: every lay on the new link is an area lay */
            /* the reset runs when the link goes and when the next one is up: a change made in between is measured from the door as it is now */
            if (!EngineWritesBlocked() && doorrec::DoorRecBaseAtReset((int)g_rows[i].recBaseHave, (g_drMark.find(g_rows[i].key) != g_drMark.end()) ? 1 : 0, (int)g_rows[i].recHeld) != 0)
                DrBaseRetake(&g_rows[i]);
        }
}
void DoorsRecAreaRebuilt(int c)
{
    if (c < 0 || c >= 64 * 64) return;
    g_drRebuilt[c] = (g_drAreaLaid[c] != 0) ? 2 : 1;   /* laid already: swept at the next area map (DoorsRecMapEvent) */
    if (g_drRebuilt[c] == 2) PcaAreaLeftOwe(c);   /* the area's clean-up turns 2 back to 1 (DoorsRecAreaLeft) */
    char b[200];
    _snprintf(b, 199, "[DOORREC] area %d,%d: its town was rebuilt here - its holder removes the area's door records that name no live door, at the area's lay or (laid already) the next area map",
              c / 64, c % 64);
    b[199] = 0;
    DebugLog(b);
}
void DoorsRecMapEvent(const std::set<int>* newly)
{
    if (EngineWritesBlocked()) return;
    int asked = 0, reseeded = 0;
    std::map<int, int> hold;
    for (int i = 0; i < kDoorRows; ++i)
    {
        DoorRow* r = &g_rows[i];
        if (r->door == 0 || r->ready == 0) continue;
        if (r->recStateDirty != 0 && DrHoldOfKey(r->key) == 0) DrStateOwedFlush(r, "a hand-over of its area");   /* review fold 2: dropped and counted */
        if (r->recWait == 2) { ::InterlockedExchange(&r->recWait, 0); ++asked; continue; }   /* its lay asks the holder answer again */
        if (newly == 0 || r->recOwn == 0 || r->recLaid == 0) continue;
        const int c = DrSecOfKey(r->key);
        if (c < 0 || newly->find(c) == newly->end()) continue;
        std::map<int, int>::const_iterator a = hold.find(c);
        const int w = (a != hold.end()) ? a->second : (hold[c] = DrHoldOfArea(c));
        std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(doorrec::MakeDoorRecId(r->key));
        if (doorrec::DoorRecOwnRecheck(1, (k != g_drec.end() && k->second.have != 0) ? 1 : 0, w) == 0) continue;
        ++g_drOwnReseeded; ++reseeded;
        ::InterlockedExchange(&r->recOwn, 0);
        ::InterlockedExchange(&r->recLaid, 0);   /* laid again on the next tick, which seeds it */
    }
    if (!g_drMark.empty())
    {   /* the changes nobody could store, against the holders this map names (a judge can end its mark: the keys are taken first) */
        std::vector<std::string> marked;
        for (std::map<std::string, DrMark>::const_iterator it = g_drMark.begin(); it != g_drMark.end(); ++it) marked.push_back(it->first);
        for (size_t i = 0; i < marked.size(); ++i) DrMarkJudge(marked[i], newly, 0);
    }
    if (asked != 0 || reseeded != 0) ::InterlockedExchange(&g_dirty, 1);
    for (int c = 0; c < 64 * 64; ++c)
        if (g_drRebuilt[c] == 2) DrRebuiltSweep(c);
    if (!g_drGoneQ.empty()) DrGoneFlush(-1);
}
void DoorsRecNoteBrokenChanged(void* door, int brokenNow, const char* why)
{
    DoorRow* r = (door != 0) ? RowByDoor(door) : 0;
    if (r == 0) return;
    {   /* T-1488 (log only): the door broke or mended here, by what (the caller names it) and whether this game holds the door's area
           (asked on the main thread only; "?" on another); keyed by the door key, the first lines of each door in full, then a count a
           minute (coop_log.h SW_QUIETLOG; not DrLine's per-door budget). ANY THREAD: two threads on the gate can only miscount. */
        static swlogbudget::Gate s_qDrBrokenNoted;
        const unsigned long m = StoreMainThreadId();
        const int onMain = (m != 0 && ::GetCurrentThreadId() == (DWORD)m) ? 1 : 0;
        const int hold = onMain != 0 ? DrHoldOfKey(r->key) : -2;
        char t[64];
        if (hold == 1) _snprintf(t, 63, "this game (slot %d)", StoreMySlot());
        else _snprintf(t, 63, "%s", hold == 0 ? "another game or nobody" : hold == -1 ? "not known yet" : "? (not the main thread)");
        t[63] = 0;
        SW_QUIETLOG(s_qDrBrokenNoted, "[DOORREC] door broken or mended here", swlogbudget::KeyOf(r->key), r->key,
                    std::string("[DOORREC] door ") + (brokenNow != 0 ? "broken" : "mended") + " by " + (why != 0 ? why : "?") + " key='" + r->key
                    + "' holder=" + t);
    }
    ::InterlockedIncrement64(&g_drBrokenNoted);
    ::InterlockedExchange(&r->recDirty, 1);
    ::InterlockedExchange(&g_dirty, 1);
}
void DoorsRecNoteHealthChanged(void* door)
{
    DoorRow* r = (door != 0) ? RowByDoor(door) : 0;
    if (r == 0) return;
    ::InterlockedIncrement64(&g_drHealthNoted);
    /* T-1333 fold 4 (review MED 1): paced on the door tick (doorrec kDrHealthPaceMs) - a note while one waits joins it (healthPaced) */
    if (::InterlockedExchange(&r->recHealthDirty, 1) != 0) ::InterlockedIncrement64(&g_drHealthPaced);
    ::InterlockedExchange(&g_dirty, 1);
}
int DoorsRecNoteChanged(void* door)
{
    DoorRow* r = (door != 0) ? RowByDoor(door) : 0;
    if (r == 0) return 0;
    ::InterlockedExchange(&r->recChange, 1);
    ::InterlockedExchange(&g_dirty, 1);
    return 1;
}
void DoorRecordArrive(const std::string& id, const std::vector<char>& bytes)
{
    ++g_drArrived;
    doorrec::DoorRec r;
    const int d = bytes.empty() ? doorrec::kDrShort : doorrec::DecodeDoorRec(&bytes[0], bytes.size(), &r);
    if (d != doorrec::kDrOk || doorrec::MakeDoorRecId(r.key) != id)
    {
        ++g_drBad;
        if (const int sw_qd = QuietLogDecide(&s_rlDrBad, "[DOORREC] record", 0, 0))
            RateLogErr(sw_qd, "[DOORREC] record " + id + " received but NOT kept: " + (d != doorrec::kDrOk ? std::string(doorrec::DoorDecodeWhy(d)) : std::string("its key makes another id")));
        return;
    }
    DoorRecKept& k = g_drec[id];
    DrLostSettle(id, k);   /* before the compare: against a lost write the stored record would read as older and be dropped */
    if (doorrec::DoorRecArrivalTakes(k.have, k.r.generation, r.generation) == 0) { ++g_drArrivedOlder; return; }
    if (k.lost != 0 && doorrec::DoorRecLostStands(k.lostRec, k.confHave, k.conf, r, StoreMySlot()) == 0)
    {   /* stored after all, or another game changed the door since: the world's record is laid */
        k.lost = 0;
        if (r.writerSlot == StoreMySlot()) ++g_drLostStored; else ++g_drLostWorld;
        DebugLog("[DOORREC] the unanswered write of " + id + (r.writerSlot == StoreMySlot() ? " was stored after all - " : " is given up: another game changed the door since - ") + DrRecText(r));
    }
    const int awaited = k.awaitStored;
    const int seedWas = doorrec::DoorRecSeedUnconfirmed(k.pending, k.r.flags);
    k.r = r; k.have = 1; k.rewrites = 0; k.pending = 0; k.awaitStored = 0; k.resent = 0;
    k.conf = r; k.confHave = 1;   /* the confirmed copy a refused write puts back */
    {   /* another game's newer record ends a marked change of this door: that record is laid below */
        std::map<std::string, DrMark>::iterator mk = g_drMark.find(r.key);
        if (mk != g_drMark.end() && doorrec::DoorRecMarkArrive(&mk->second, DrListHere(DrSecOfKey(r.key.c_str())), r.generation, r.writerSlot, StoreMySlot()) != 0)
            DrMarkWordHeard(r.key, r.state, r.lockWord, 0);
    }
    /* another game's write, the stored record a refused seed waited for, or this game's seed confirmed, for a door with a row here (or a
       row waiting on a stored record): laid again on the next tick when its area is laid, which writes a change held meanwhile */
    DoorRow* row = RowByKey(r.key.c_str());
    if (row == 0)
    {   /* T-1400: a record of a laid area whose door has no entry here is owed - looked up by its key at the next tick (one walk) */
        const int oc = DrSecOfKey(r.key.c_str());
        if (oc >= 0 && oc < 64 * 64 && doorrec::DoorRecOwedAtArrive(g_drAreaLaid[oc], 0) != 0 && DrOwedAdd(oc, r.key) != 0)
        { g_drOwedWakeArea[oc] = 1; ::InterlockedExchange(&g_drOwedWake, 1); ::InterlockedExchange(&g_dirty, 1); }
    }
    if (row != 0 && (r.writerSlot != StoreMySlot() || awaited != 0 || seedWas != 0 || row->recWait == 1))
    {
        {   /* T-1429 s4 review S1: another game's record after the area's lay - its lay keeps a live word held here (doorrec::DoorRecLayState) */
            const int ac = DrSecOfKey(r.key.c_str());
            if (r.writerSlot != StoreMySlot() && ac >= 0 && ac < 64 * 64 && doorrec::DoorRecArrivalMarks(g_drAreaLaid[ac]) != 0)
            {
                ::InterlockedExchange(&row->recArrived, 1);
                DrRowAreaOwe(row);   /* cleared by the area's clean-up (DoorsRecAreaLeft) */
            }
        }
        ::InterlockedExchange(&row->recLaid, 0);
        ::InterlockedExchange(&row->recWait, 0);
        ::InterlockedExchange(&g_dirty, 1);
    }
}
/* the removal of door record id was lost with its link and the record is still stored: queued again (DrGoneFlush says when it goes) */
void DoorRecGoneLost(const std::string& id)
{
    int sx = -1, sy = -1;
    if (doorrec::DoorRecIdParse(id, &sx, &sy) != 0) DrGoneQueue(id, doorrec::DrAreaIndex(sx, sy));
}
void DoorRecordGone(const std::string& id)
{
    std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(id);
    if (k != g_drec.end()) DrOwedForgetKey(k->second.r.key);   /* T-1400 */
    if (k != g_drec.end()) DrMarkEnd(k->second.r.key, &g_drMarkGone);   /* its holder removed the door */
    if (g_drec.erase(id) != 0) { ++g_drGone; DebugLog("[DOORREC] record " + id + " removed on the world server - forgotten here"); }
}
/* The world server took this game's write of door record id: its RECORD_SEQ answer names the stamp the write was sent with (the record
   itself goes to every other game, never back here). The pending write sent with that stamp is confirmed - the kept copy (what was
   sent) becomes the confirmed copy - and a row whose change was held only for this game's seed's confirmation is laid again on the
   next tick, which writes the held change once over the record (DrLayRow, doorrec::DoorRecHeldMerge). */
void DoorRecordEcho(const std::string& id, int hasStamp, long long stamp)
{
    std::map<std::string, DoorRecKept>::iterator it = g_drec.find(id);
    if (it == g_drec.end()) return;
    DoorRecKept& k = it->second;
    if (doorrec::DoorRecEchoConfirms(k.pending, k.sentStamp, hasStamp, stamp) == 0) return;
    k.pending = 0; k.sentStamp = 0; k.rewrites = 0; k.resent = 0;
    k.conf = k.r; k.confHave = 1;   /* the confirmed copy a later refused write puts back */
    ++g_drConfirmed;
    ::InterlockedIncrement(&g_drConfirmLines);
    const int sw_qd = QuietLogDecide(&s_rlDrConfirmLines, "[DOORREC] confirmed", LogKeyOf(id), LogKeyText(id));   /* T-1546 e */
    if (sw_qd != kLogGateDrop)
    {
        char b[32];
        _snprintf(b, 31, " gen=%u", k.r.generation);
        b[31] = 0;
        RateLogOut(sw_qd, "[DOORREC] confirmed " + id + b);
    }
    if (sw_qd != kLogGateWrite) ++g_drLinesSuppressed;
    DoorRow* row = RowByKey(k.r.key.c_str());
    if (row != 0 && row->recWait == 1)
    {   /* its lay waited on this confirmation (or a stored record, which it waits on again): laid again on the next tick */
        ::InterlockedExchange(&row->recLaid, 0);
        ::InterlockedExchange(&row->recWait, 0);
        ::InterlockedExchange(&g_dirty, 1);
    }
}
void DoorRecRefuseArrive(const std::string& id, int reason, unsigned int storedGen, unsigned int sentGen)
{
    ++g_drRefused;
    DoorRecKept& k = g_drec[id];
    if (storedGen > k.floorGen) k.floorGen = storedGen;
    const int next = doorrec::DoorRecRefuseNext(reason, k.rewrites);
    const int undo = doorrec::DoorRecRefuseRestores(k.pending, k.confHave, k.conf.generation, sentGen);
    const doorrec::DoorRec sent = k.r;
    if (undo != 0) { k.r = k.conf; k.have = k.confHave; k.pending = 0; ++g_drUndone; }
    char b[96];
    _snprintf(b, 95, " (stored generation %u, sent %u)", storedGen, sentGen);
    b[95] = 0;
    DebugLog("[DOORREC] write " + id + " REFUSED - " + coopbrec::BoxRefuseWhy(reason) + b
             + (undo != 0 ? " - the kept copy is put back to the last one that arrived from the world server" : "")
             + (next == doorrec::kDrRefuseRewrite ? " - written again above it" : (next == doorrec::kDrRefuseTakeStored ? " - the stored record wins and is laid when it arrives" : " - dropped")));
    if (next == doorrec::kDrRefuseTakeStored)
    {
        {   /* the world server sends the stored record after this refusal: it is laid, and nothing of this door is written before it -
               whether or not a copy was put back */
            k.awaitStored = 1;
            DoorRow* wr = RowByKey(sent.key.c_str());
            if (wr != 0)
            {
                ::InterlockedExchange(&wr->recLaid, 0);
                ::InterlockedExchange(&wr->recWait, 1);   /* laid again by the arrival */
                DrRowAreaOwe(wr);   /* cleared by the area's clean-up (DoorsRecAreaLeft) */
                if (!EngineWritesBlocked() && doorrec::DoorRecBaseDue(0, (int)wr->recBaseHave) != 0) DrBaseRetake(wr);   /* a change made until then is measured from the door as it is now */
            }
        }
        return;
    }
    if (doorrec::DoorRecRefuseShowsOwn(reason, k.have) != 0)
    {   /* seeded again once the area map names this game the holder (T1819: seeds sent on the presumption were refused, never retried) */
        DoorRow* ow = RowByKey(sent.key.c_str());
        if (ow != 0) { ::InterlockedExchange(&ow->recOwn, 1); ++g_drOwnShown; }
        return;
    }
    if (next != doorrec::kDrRefuseRewrite || undo == 0)
    {   /* only the pending write is written again */
        DoorRow* back = (undo != 0 && k.resent != 0 && k.have != 0) ? RowByKey(sent.key.c_str()) : 0;
        if (back != 0)
        {   /* a lost change sent again and refused for good (another game holds the area): the door follows the world's record */
            ::InterlockedExchange(&back->recLaid, 0);
            ::InterlockedExchange(&g_dirty, 1);
        }
        if (doorrec::DoorRecMarkRefused(reason, undo, k.resent, k.have) != 0) DrMarkRefused(id, sent, k.r, k.markTries);
        if (undo != 0) k.resent = 0;
        return;
    }
    ++k.rewrites;
    DoorRow* row = RowByKey(sent.key.c_str());
    float pos[3] = { 0.0f, 0.0f, 0.0f };
    if (row != 0 && DoorRowStillActive(row) != 0 && DoorPlausible(row->door) != 0 && DoorPosPod(row->door, pos) != 0)
    {
        ++g_drRewrites;
        DrSend(id, sent, pos, 0, std::string("written again above the generation a refusal named"));
    }
}
void DoorsRecRuinBefore(void* building)
{
    g_drRuin.clear();
    g_drRuinBuilding = building;
    void* elems[kDoorArrayMax];
    int cnt = 0, raw = 0;
    if (building == 0 || DoorArrayPod(building, elems, kDoorArrayMax, &cnt, &raw) == 0) return;
    for (int i = 0; i < cnt; ++i)
    {
        char key[kDoorKeyCap];
        int gate = 0;
        key[0] = 0;
        if (DoorPlausible(elems[i]) == 0 || DoorKeyBuild(elems[i], key, kDoorKeyCap, &gate, 0) == 0) continue;
        const std::string id = doorrec::MakeDoorRecId(key);
        if (id.empty()) continue;
        DrGone g;
        g.id = id; g.c = DrSecOfKey(key);
        g_drRuin.push_back(g);
    }
}
/* T-1082 (see doors.h). ANY THREAD: guarded reads, the door key, and on the main thread the rows' owner pointers. */
int DoorsRecPieceKeysRead(void* building, DoorsPieceKeys* out, int onMain)
{
    if (out == 0) return 0;
    out->n = 0;
    if (building == 0) return 0;
    void* elems[kDoorArrayMax];
    int cnt = 0, raw = 0;
    if (DoorArrayPod(building, elems, kDoorArrayMax, &cnt, &raw) == 0) cnt = 0;
    for (int i = 0; i < cnt && out->n < kDoorsPieceKeysMax; ++i)
    {
        char key[kDoorKeyCap];
        int gate = 0;
        key[0] = 0;
        if (DoorPlausible(elems[i]) == 0 || DoorKeyBuild(elems[i], key, kDoorKeyCap, &gate, 0) == 0 || key[0] == 0) continue;
        std::memcpy(out->key[out->n], key, kDoorKeyCap);
        out->key[out->n][kDoorKeyCap - 1] = 0;
        ++out->n;
    }
    if (onMain == 0) return out->n;
    for (int i = 0; i < kDoorRows && out->n < kDoorsPieceKeysMax; ++i)
    {   /* the rows whose recorded owner is the piece (a gate's names its gateway building), each key once */
        const DoorRow* r = &g_rows[i];
        if (r->door == 0 || r->ready == 0 || r->owner != building || r->key[0] == 0) continue;
        int dup = 0;
        for (int j = 0; j < out->n && dup == 0; ++j) if (std::strcmp(out->key[j], r->key) == 0) dup = 1;
        if (dup != 0) continue;
        std::strncpy(out->key[out->n], r->key, kDoorKeyCap - 1);
        out->key[out->n][kDoorKeyCap - 1] = 0;
        ++out->n;
    }
    return out->n;
}
/* MAIN THREAD: the door records of the given keys are queued for removal and the queue flushed (doorrec::DoorRecGoneDecide: the
   holder of each key's area sends it once that area's record list is complete here; another game drops it). Returns those queued. */
int DrPieceGoneQueue(const char (*keys)[kDoorKeyCap], int n, const char* how, int markRows)
{
    int queued = 0, marked = 0;
    for (int i = 0; i < n; ++i)
    {
        const std::string id = doorrec::MakeDoorRecId(keys[i]);
        if (id.empty()) continue;
        DrPieceDoorKeysForget(keys[i]);   /* T-1391 review fold MAJOR 2 */
        DrGoneQueue(id, DrSecOfKey(keys[i]));
        ++queued; ++g_drPieceGone;
        for (int j = 0; markRows != 0 && j < kDoorRows; ++j)
        {   /* review LOW 3: the dying door's row can be live for a frame after the removal is sent - a change of it then must not seed a
               fresh record (DrWriteRow / DrLayRow skip a row marked gone; a door built again on the spot gets a new row) */
            DoorRow* r = &g_rows[j];
            if (r->door == 0 || r->ready == 0 || r->recGone != 0 || std::strcmp(r->key, keys[i]) != 0) continue;
            ::InterlockedExchange(&r->recGone, 1);
            ++marked;
        }
    }
    if (queued == 0) return 0;
    const int sent = DrGoneFlush(-1);
    char b[400];
    _snprintf(b, 399, "[DOORREC] dismantle%s: %d door record removal(s) of the piece queued, %d removal(s) sent now (the rest wait for their"
              " area's record list or the link, or are dropped where another game holds the area or no record exists); %d door row(s) marked gone",
              how, queued, sent, marked);
    b[399] = 0;
    DebugLog(b);
    return queued;
}
void DoorsRecPieceDismantled(const DoorsPieceKeys* keys, int before, int after, int onMain)
{
    if (keys == 0 || keys->n <= 0 || doorrec::DoorRecDismantleRemoves(before, after) == 0) return;
    if (onMain != 0) { DrPieceGoneQueue(keys->key, keys->n, "", 1); return; }
    ::InterlockedIncrement(&g_drPieceGoneOffMain);
    while (::InterlockedCompareExchange(&g_drOffLock, 1, 0) != 0) ::SwitchToThread();
    for (int i = 0; i < keys->n; ++i)
    {
        if (g_drOffN >= kDrOffCap) { ::InterlockedIncrement(&g_drOffLost); continue; }
        std::memcpy(g_drOffKey[g_drOffN], keys->key[i], kDoorKeyCap);
        ++g_drOffN;
    }
    ::InterlockedExchange(&g_drOffLock, 0);
    ::InterlockedExchange(&g_dirty, 1);
}
/* MAIN THREAD (DoorsTick): the keys a dismantle off the main thread handed over */
void DrPieceGoneDrain()
{
    if (g_drOffN == 0) return;
    static char keys[kDrOffCap][kDoorKeyCap];   /* MAIN THREAD only */
    while (::InterlockedCompareExchange(&g_drOffLock, 1, 0) != 0) ::SwitchToThread();
    const int n = (int)g_drOffN;
    std::memcpy(keys, g_drOffKey, sizeof(keys));
    g_drOffN = 0;
    ::InterlockedExchange(&g_drOffLock, 0);
    DrPieceGoneQueue(keys, n, " (off the main thread, taken by the door tick)", 1);
}
/* T-1082 review MED 2 (see doors.h). A gate's door key is its gateway building's position key with "gate" appended (DoorKeyBuild), and
   the gateway building is the gate piece, keyed in the same 64-character room as build.cpp's piece keys - so the piece key plus
   "gate" names the gate's door record when the piece was a gate (any other piece's has no record and the removal is dropped). A house
   door's key is the DOOR's own position key, which cannot be formed from the piece key: a house whose copy was already gone keeps its
   door records here (removed by the dismantle step on a game that ran it). No row is marked gone: the copy is gone, and a gate built
   again on the spot may own the key next. */
void DoorsRecPieceGoneByKey(const char* pieceKey, int onMain)
{
    if (pieceKey == 0 || pieceKey[0] == 0) return;
    const size_t n = std::strlen(pieceKey);
    if (n + 4 >= (size_t)kDoorKeyCap) return;   /* DoorKeyBuild fails the same way: such a gate has no door key, so no record */
    DoorsPieceKeys k;
    std::memcpy(k.key[0], pieceKey, n);
    std::memcpy(k.key[0] + n, "gate", 5);
    k.n = 1;
    if (onMain == 0) { DoorsRecPieceDismantled(&k, 0, 1, 0); return; }   /* handed to the next DoorsTick as a dismantle's keys */
    DrPieceGoneQueue(k.key, 1, " (a REMOVE whose copy was already gone: the gate's door key from the piece key)", 0);
}
void DoorsRecRuinAfter(void* building, int ruined)
{
    if (building != g_drRuinBuilding || ruined == 0) { g_drRuin.clear(); g_drRuinBuilding = 0; return; }
    for (size_t i = 0; i < g_drRuin.size(); ++i) DrGoneQueue(g_drRuin[i].id, g_drRuin[i].c);
    const int sent = DrGoneFlush(-1);
    if (!g_drRuin.empty())
    {
        char b[260];
        _snprintf(b, 259, "[DOORREC] ruin: %d door record removal(s) of the building queued, %d removal(s) sent now (the rest wait for their"
                  " area's record list or the link, or are dropped where another game holds the area or no record exists)", (int)g_drRuin.size(), sent);
        b[259] = 0;
        DebugLog(b);
    }
    g_drRuin.clear();
    g_drRuinBuilding = 0;
}

/* ---- A PICKED LOCK ON THE DOOR ROAD ----
   The lock pick's tick 0x297E10 (lock, skill difference, amount), called each tick by the pick-lock job, writes only the lock's locked
   byte (+0x20 = 0) when it succeeds - none of the door road's hooks sees that until the door next moves. Hooked: after the engine's
   tick, a lock that went from locked to unlocked and belongs to a door (the lock's owner +0x08 is a door whose DoorLock +0x370 is this
   lock and whose parent lists it) is noted, so the door road carries the unlock - every door, a town's too. Cages, boxes and shackles
   use the same routine and are left to their own roads (coopdoor::LockPickedRule); T-1061: every other lock it opened is handed to
   items.cpp (BoxLockPickNote), which takes a box's and leaves a cage's (the prisoner road) and shackles' (no box). */
unsigned long long kLockPickTickRva = 0; static coop::AddrReg kLockPickTickRva_reg("LockPickTick", &kLockPickTickRva);   /* Steam_1.0.65 0x297E10, 1.0.68 0x297E50 */
const unsigned char kPrologueLockPick[8] = { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0xF3, 0x0F };
const size_t kLockOwner = 0x08;   /* DoorLock+0x08: the object the lock belongs to (0x297E10 calls its vt+0x228 on success) */
typedef unsigned char (*LockPickTickFn)(void* lock, float skillDiff, float amount);
LockPickTickFn orig_lockPickTick = 0;
volatile LONG64 g_doorPicked = 0, g_lockPickedNotDoor = 0;
void BoxLockPickNote(void* lock, void* owner);   /* items.cpp, this namespace (T-1061): a box's lock the pick tick opened - ANY THREAD, queued for the main thread */
/* the lock's locked byte and its owner, in one guarded frame. POD ONLY (C2712) */
int LockPickReadPod(void* lock, int* locked, void** owner)
{
    __try
    {
        *locked = (*(const unsigned char*)((const char*)lock + kLockLocked) != 0) ? 1 : 0;
        *owner = *(void* const*)((const char*)lock + kLockOwner);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
unsigned char detour_lockPickTick(void* lock, float skillDiff, float amount)
{
    const uintptr_t ret = RetRva(_ReturnAddress());
    int l0 = 0, l1 = 0;
    void* o0 = 0;
    void* own = 0;
    const int r0 = (lock != 0) ? LockPickReadPod(lock, &l0, &o0) : 0;
    const unsigned char rc = orig_lockPickTick(lock, skillDiff, amount);
    if (r0 == 0 || LockPickReadPod(lock, &l1, &own) == 0) return rc;
    void* parent = 0;
    int index = -1, s = 0, d = 0, lk = 0, wt = 0, br = 0;
    const int doorLock = (own != 0 && DoorPlausible(own) != 0 && DoorsLockOf(own) == lock && DoorReadPod(own, &s, &d, &lk, &wt, &br) != 0
                          && DoorsDoorOfParent(own, &parent, &index) != 0) ? 1 : 0;
    if (coopdoor::LockPickedRule(l0, l1, doorLock) != 0)
    {
        const long long n = (long long)::InterlockedIncrement64(&g_doorPicked);
        NoteDoor(own, ret, "pickLock", 0);
        if (const int sw_qd = QuietLogDecide(&s_rlDoorsL3791, "[DOOR] a door", 0, 0))
        {
            char t[200];
            _snprintf(t, 199, "[DOOR] a door's lock was picked here (door %p, index %d in its piece) - noted on the door road; doorPicked=%lld", own, index, n);
            t[199] = 0;
            RateLogOut(sw_qd, t);
        }
    }
    else if (l0 != 0 && l1 == 0)
    {
        ::InterlockedIncrement64(&g_lockPickedNotDoor);
        BoxLockPickNote(lock, own);   /* T-1061: a chest's pick goes to the box's record road (items.cpp tells a box from a cage or shackles) */
    }
    return rc;
}
int DoorsLockSweepMark(void* door);   /* below, with the lever's helpers */

/* T-1199 fold 1 (MEDIUM, review): build.cpp's house-purchase replay opens the bought house's doors through the hooked openDoor - the door
   applier's flag is raised around that open, so this game's copy opens as the buyer's did. Returns the flag before. MAIN THREAD. */
long DoorsApplyingSet(long v) { return (long)::InterlockedExchange(&g_applying, (v != 0) ? 1 : 0); }

/* ---- THE PLAYER'S UNLOCK JOB ON THE DOOR ROAD (T-1082) ----
   Task_UnlockDoor's step (its vtable slot 2; Steam_1.0.65 0x33D3C0, build/decomp_33d3c0.txt), run each tick by the character's AI -
   which can be the AI worker thread (AITaskSytem::update4Frame), so this detour is ANY THREAD - counts the task's progress (+0x80)
   down and at or below 0 writes the door lock's locked byte (+0x20 = 0) directly: no call the door road watches, so a player's unlock
   reached the other game only when some other event on that door happened to run. Hooked: while the task's progress is above 0 the
   step's own target is found as the step itself finds it (the reference at task+0x10: the handle table's lookup 0x9F8050 when its +0x18
   reads 0, else hand::getCharacter 0x7974F0 and hand::asBuilding 0x791D70 on the character's +0x300) and its door lock read
   (getDoorLock, vt+0x400) BEFORE the engine's step - the task is never read after the step, which may end the task - and the lock's
   locked byte read again after it. An unlock of a door's lock (coopdoor::UnlockJobStepOutcome) marks that door's row for the lock sweep
   (DoorsLockSweepMark): the next door tick compares the row's word with the live one and sends the change as this game's own
   (DoorLockSweepRow) - an event, no timer. The door: the lock's owner (+0x08) when it is a door whose lock is this one and whose parent
   lists it (as the pick tick finds it), else the target itself or one of the target's doors whose lock is this one.
   T-1309: the step runs for ANY character's unlock job (a town's own character's too), and the mark does not ask who ran it; the
   [DOOR] line names the actor (UnlockJobActorPod below) - a player's or not. */
unsigned long long kUnlockJobStepRva = 0; static coop::AddrReg kUnlockJobStepRva_reg("UnlockDoorTaskStep", &kUnlockJobStepRva);   /* Steam_1.0.65 0x33D3C0, 1.0.68 0x33D420 (Task_UnlockDoor vtable slot 2 in both) */
static unsigned long long kUjHandleResRva = 0; static coop::AddrReg kUjHandleResRva_reg("CraftSelectedBuilding", &kUjHandleResRva);   /* Steam_1.0.65 0x9F8050: (table, reference) -> object */
static unsigned long long kUjHandleTabRva = 0; static coop::AddrReg kUjHandleTabRva_reg("CraftSelectionGlobal", &kUjHandleTabRva);   /* var: Steam_1.0.65 0x2132F50, the table the step hands 0x9F8050 */
static unsigned long long kUjHandCharRva = 0; static coop::AddrReg kUjHandCharRva_reg("Hand_asCharacter", &kUjHandCharRva);   /* Steam_1.0.65 0x7974F0 */
static unsigned long long kUjHandBldRva = 0; static coop::AddrReg kUjHandBldRva_reg("HandGetBuilding", &kUjHandBldRva);   /* Steam_1.0.65 0x791D70 */
const unsigned char kPrologueUnlockJob[8] = { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C };
const size_t kUjTaskRef = 0x10, kUjTaskRefKind = 0x18, kUjTaskProgress = 0x80, kUjCharHand = 0x300, kUjVtGetDoorLock = 0x400;
const size_t kUjCtxWorker = 0x48;   /* T-1309: the step's 2nd argument vt+0x48 = the character running the task (decomp_33d3c0; build.cpp kHjCtxWorker) */
typedef void (*UnlockJobStepFn)(void* task, void* who);
typedef void* (*UjHandleResFn)(void* table, const void* ref);
typedef void* (*UjHandFn)(const void* hand);
typedef void* (*UjGetPtrFn)(void* self);
UnlockJobStepFn orig_unlockJobStep = 0;
volatile LONG64 g_unlockJobUnlocks = 0, g_unlockJobMarked = 0, g_unlockJobNoRow = 0, g_unlockJobNotDoor = 0, g_unlockJobUnresolved = 0, g_unlockJobOffMain = 0;
volatile LONG64 g_doorLeverMarked = 0, g_doorLeverNoRow = 0;
/* the step's target and its door lock, found as the step finds them, and the lock's locked byte - BEFORE the step. POD ONLY (C2712).
   1 = read (*target, *lock, *locked set); 0 = the task's progress is at or below 0 (the unlock is done), no target, no lock, or a fault */
int UnlockJobLockPod(void* task, void** target, void** lock, int* locked)
{
    *target = 0; *lock = 0; *locked = 0;
    if (g_base == 0) return 0;
    __try
    {
        const char* t = (const char*)task;
        if (!(*(const float*)(t + kUjTaskProgress) > 0.0f)) return 0;
        void* obj = 0;
        if (*(const int*)(t + kUjTaskRefKind) == 0 && kUjHandleResRva != 0 && kUjHandleTabRva != 0)
            obj = ((UjHandleResFn)(g_base + (uintptr_t)kUjHandleResRva))((void*)(g_base + (uintptr_t)kUjHandleTabRva), t + kUjTaskRef);
        if (obj == 0 && kUjHandCharRva != 0 && kUjHandBldRva != 0)
        {
            void* c = ((UjHandFn)(g_base + (uintptr_t)kUjHandCharRva))(t + kUjTaskRef);
            if (c != 0) obj = ((UjHandFn)(g_base + (uintptr_t)kUjHandBldRva))((const char*)c + kUjCharHand);
        }
        if (obj == 0) return 0;
        void* lk = ((UjGetPtrFn)((*(void***)obj)[kUjVtGetDoorLock / 8]))(obj);
        if (lk == 0) return 0;
        *target = obj;
        *lock = lk;
        *locked = (*(const unsigned char*)((const char*)lk + kLockLocked) != 0) ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *target = 0; *lock = 0; *locked = 0; return 0; }
}
/* the door whose lock `lock` is: its owner (+0x08) as the pick tick finds it, else `target` itself, else one of target's doors. 0 = none */
void* UnlockJobDoorOf(void* lock, void* owner, void* target)
{
    void* parent = 0;
    int index = -1, s = 0, d = 0, lk = 0, wt = 0, br = 0;
    if (owner != 0 && DoorPlausible(owner) != 0 && DoorsLockOf(owner) == lock && DoorReadPod(owner, &s, &d, &lk, &wt, &br) != 0
        && DoorsDoorOfParent(owner, &parent, &index) != 0) return owner;
    if (target == 0) return 0;
    if (DoorPlausible(target) != 0 && DoorsLockOf(target) == lock && DoorReadPod(target, &s, &d, &lk, &wt, &br) != 0) return target;
    for (int i = 0; i < 32; ++i)
    {
        void* dr = DoorsKeptDoorAt(target, i);
        if (dr == 0) break;
        if (DoorsLockOf(dr) == lock) return dr;
    }
    return 0;
}
/* T-1309: WHO RAN THE UNLOCK JOB. The step's second argument `who` is the task's caller context; its vt+0x48 returns the character
   running the task - the step's own read (build/decomp_33d3c0.txt: `(**(code **)(*param_2 + 0x48))(param_2)`, the object its
   "Character_Unlock_Success" sound and its +0xC4 read are taken from) and the read build.cpp's BdHjWorkerPod makes of the same
   slot-2 context (kHjCtxWorker, Task_Build / Task_AddMaterialsToBuilding). The character's name: RootObjectBase::shownName +0x18
   (game/gamelayout.h; Character::setName 0x5CB840 writes this+0x18 - spawn.cpp names1); its faction: RootObjectBase::owner +0x10
   (game/gamelayout.h, asserted in game/layout_asserts.inl); the faction's name: the engine's Faction::getName (gamecalls.cpp).
   ANY THREAD, POD ONLY (C2712). 1 = a character read (*ch set; the name / faction may still be empty / 0), 0 = none or a fault. */
int UnlockJobActorPod(void* who, void** ch, void** fac, char* name, int nameCap, char* facName, int facCap)
{
    *ch = 0; *fac = 0; name[0] = 0; facName[0] = 0;
    if (who == 0 || DoorPlausible(who) == 0) return 0;
    __try
    {
        void* c = ((UjGetPtrFn)((*(void***)who)[kUjCtxWorker / 8]))(who);
        if (c == 0 || DoorPlausible(c) == 0) return 0;
        *ch = c;
        {
            const std::string* s = (const std::string*)((const char*)c + gamelayout::RootObjectBase_shownName);
            const size_t n = s->size();
            if (n < (size_t)nameCap) { std::memcpy(name, s->c_str(), n); name[n] = 0; }
        }
        void* f = *(void* const*)((const char*)c + gamelayout::RootObjectBase_owner);
        if (f != 0 && DoorPlausible(f) != 0)
        {
            *fac = f;
            const std::string* fs = &((::Faction*)f)->getName();
            const size_t n = fs->size();
            if (n < (size_t)facCap) { std::memcpy(facName, fs->c_str(), n); facName[n] = 0; }
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return (*ch != 0) ? 1 : 0; }
}
/* the actor's faction as this game sees it: this game's player's, a teammate's or another player's (a stand-in), or not a player's.
   ANY THREAD (PolicyTeammateSlot, IsStandInFaction, StandInSlotOf: pointer compares and the team table's any-thread copy; IsPlayerFaction:
   one guarded read of Faction +0x250). */
void UnlockJobActorSide(void* fac, char* out, int cap);
/* T-1401: who moves a door NOW, on this thread: the character of the open task running (DoorOpenerWho - its name, faction, whose
   it is and its uid), or this game's player through the door panel's Open button (by its return address). 1 = named, 0 = not.
   ANY THREAD (UnlockJobActorPod's guarded reads; FindSpawnedUid and IsUidMineAnyThread are any-thread). */
int DoorWhoCurrent(uintptr_t retRva, char* out, int cap)
{
    out[0] = 0;
    void* const w = DoorOpenerWho();
    if (w != 0)
    {
        void* ch = 0;
        void* fac = 0;
        char nm[64], fn[64], side[48];
        nm[0] = 0; fn[0] = 0;
        if (UnlockJobActorPod(w, &ch, &fac, nm, (int)sizeof nm, fn, (int)sizeof fn) != 0)
        {
            UnlockJobActorSide(fac, side, (int)sizeof side);
            const unsigned int uid = FindSpawnedUid(ch);
            _snprintf(out, cap - 1, "'%s' of faction '%s' (%s; uid %u, %s) through its open task", nm, fn, side, uid,
                      uid == 0 ? "no game shares it" : (net::IsUidMineAnyThread(uid) ? "run by this game" : "a copy of another game's"));
        }
        else _snprintf(out, cap - 1, "a character (not read) through its open task");
        out[cap - 1] = 0;
        return 1;
    }
    if (kDoorOpenButtonRet != 0 && retRva == (uintptr_t)kDoorOpenButtonRet)
    {
        _snprintf(out, cap - 1, "this game's player (the door panel's Open button)");
        out[cap - 1] = 0;
        return 1;
    }
    return 0;
}
void UnlockJobActorSide(void* fac, char* out, int cap)
{
    if (fac == 0) { _snprintf(out, cap - 1, "no faction"); out[cap - 1] = 0; return; }
    const int mate = PolicyTeammateSlot(fac);
    if (mate >= 0) _snprintf(out, cap - 1, "a teammate's, slot %d", mate);
    else if (IsStandInFaction((::Faction*)fac)) _snprintf(out, cap - 1, "another player's, slot %d", StandInSlotOf((::Faction*)fac));
    else if (IsPlayerFaction((::Faction*)fac)) _snprintf(out, cap - 1, "this game's player's");
    else _snprintf(out, cap - 1, "not a player's");
    out[cap - 1] = 0;
}
void detour_unlockJobStep(void* task, void* who)
{
    void* target = 0;
    void* lock = 0;
    int l0 = 0;
    const int have = (task != 0) ? UnlockJobLockPod(task, &target, &lock, &l0) : 0;
    orig_unlockJobStep(task, who);
    if (have == 0 || l0 == 0) return;   /* the task is not read again from here on */
    int l1 = 1;
    void* own = 0;
    if (LockPickReadPod(lock, &l1, &own) == 0 || l1 != 0) return;
    if (::GetCurrentThreadId() != g_mainThread) ::InterlockedIncrement64(&g_unlockJobOffMain);
    const long long n = (long long)::InterlockedIncrement64(&g_unlockJobUnlocks);
    void* door = UnlockJobDoorOf(lock, own, target);
    const int o = coopdoor::UnlockJobStepOutcome(l0, l1, door != 0 ? 1 : 0, (door != 0 && RowByDoor(door) != 0) ? 1 : 0);
    const char* said = "nothing";
    if (o == coopdoor::kUnlockJobMark)
    {
        if (DoorsLockSweepMark(door) != 0) { ::InterlockedIncrement64(&g_unlockJobMarked); said = "its row marked for the lock sweep"; }
        else { ::InterlockedIncrement64(&g_unlockJobNoRow); said = "its row went before the mark"; }
    }
    else if (o == coopdoor::kUnlockJobNoRow) { ::InterlockedIncrement64(&g_unlockJobNoRow); said = "no row for this door here - not marked"; }
    else if (o == coopdoor::kUnlockJobNotDoor) { ::InterlockedIncrement64(&g_unlockJobNotDoor); said = "the lock is no door's - not marked"; }
    int sw_qe2 = kLogGateDrop;   /* T-1546 e: a held line reaches the recent-lines record */
    if ((sw_qe2 = QuietLogDecide(&s_rlDoorsL3988, "[DOOR] an unlock job", 0, 0)) != kLogGateDrop && ::InterlockedCompareExchange(&g_doorLogInFlight, 1, 0) == 0)
    {
        /* T-1309: the actor named (read after the step: `who` is the caller's context, not the task) */
        void* ch = 0;
        void* fac = 0;
        char nm[64], fn[64], side[48], by[240];
        if (UnlockJobActorPod(who, &ch, &fac, nm, (int)sizeof nm, fn, (int)sizeof fn) != 0)
        {
            UnlockJobActorSide(fac, side, (int)sizeof side);
            _snprintf(by, 239, "uid=%u '%s' of faction '%s' (%s)", FindSpawnedUid(ch), nm, fn, side);
        }
        else _snprintf(by, 239, "(the actor is not read)");
        by[239] = 0;
        char t[480];
        _snprintf(t, 479, "[DOOR] an unlock job unlocked a lock (door %p, lock %p, target %p, thread=%s) by %s - %s; unlockJob=%lld",
                  door, lock, target, ::GetCurrentThreadId() == g_mainThread ? "main" : "other", by, said, n);
        t[479] = 0;
        RateLogOut(sw_qe2, t);
        ::InterlockedExchange(&g_doorLogInFlight, 0);
    }
}

/* THE DOOR STEP'S SENSING-LIST GUARD (common/doorsense.h). The AI's door helper reads every sensed character the lookup returns
   with no null check; a character that left the world since the sensing pass built the list comes back null and the step crashed
   on it. At install the helper's bytes are checked (site-7 .. site+0x9A, both builds) and the read's 8 bytes become a jump to a
   stub that skips a gone character to the loop's own next entry and counts it. Any difference: not patched, one line says why. */
int g_dsState = -1;                          /* 1 on, 0 off, -1 no address row (doorsense::StateWord) */
volatile long long* g_dsGone = 0;            /* the stub page's counter (written by the stub on the AI thread) */
const char* g_dsWhy = "not installed";
int DsReadPod(uintptr_t at, unsigned char* out, size_t n) { __try { std::memcpy(out, (const void*)at, n); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
void* DsAllocNear(uintptr_t site)   /* a page within a rel32 jump of the site, searched downward in 64 KB steps (build.cpp's BdTpAllocNear) */
{
    const uintptr_t gran = 0x10000, start = site & ~(gran - 1);
    for (uintptr_t i = 1; i < 0x7000; ++i)
    {
        if (start <= i * gran) break;
        void* p = ::VirtualAlloc((void*)(start - i * gran), 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (p != 0) return p;
    }
    return 0;
}
int DoorSenseInstall()
{
    if (kDoorSenseReadRva == 0) { g_dsState = -1; g_dsWhy = "no address row"; return 0; }
    g_dsState = 0;
    const uintptr_t site = g_base + (uintptr_t)kDoorSenseReadRva;
    unsigned char w[doorsense::kWindowLen];
    if (DsReadPod(site - doorsense::kBeforeOff, w, sizeof w) == 0) { g_dsWhy = "the helper's bytes could not be read"; return 0; }
    if (doorsense::CheckWindow(w, &g_dsWhy) == 0) return 0;
    unsigned char* page = (unsigned char*)DsAllocNear(site);
    if (page == 0) { g_dsWhy = "no page for the stub within reach of the site"; return 0; }
    unsigned char s[doorsense::kStubLen], j[doorsense::kSiteLen];
    if (doorsense::BuildStub(s, (unsigned long long)(uintptr_t)page, (unsigned long long)site, (unsigned long long)(uintptr_t)(page + doorsense::kCounterOff)) != doorsense::kStubLen
        || doorsense::BuildSiteJump(j, (unsigned long long)site, (unsigned long long)(uintptr_t)page) == 0)
    { ::VirtualFree(page, 0, MEM_RELEASE); g_dsWhy = "the stub page is out of reach"; return 0; }
    std::memcpy(page, s, sizeof s);   /* the page is fresh (zeroed): the counter starts at 0 */
    ::FlushInstructionCache(::GetCurrentProcess(), page, sizeof s);
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)site, doorsense::kSiteLen, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(page, 0, MEM_RELEASE); g_dsWhy = "VirtualProtect refused"; return 0; }
    std::memcpy((void*)site, j, sizeof j);
    DWORD ignored = 0;
    ::VirtualProtect((void*)site, doorsense::kSiteLen, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, doorsense::kSiteLen);
    g_dsGone = (volatile long long*)(page + doorsense::kCounterOff);
    unsigned char after[doorsense::kSiteLen];
    if (DsReadPod(site, after, sizeof after) == 0 || std::memcmp(after, j, sizeof j) != 0)
    { g_dsWhy = "written, but the site does not read back as the jump to the stub"; return 0; }
    g_dsState = 1;
    g_dsWhy = "patched (the site reads back as the jump to the stub)";
    return 1;
}
long long DoorSenseGone() { return g_dsGone == 0 ? 0 : ::InterlockedCompareExchange64((volatile LONGLONG*)g_dsGone, 0, 0); }

void InstallDoors()
{
    g_base = (uintptr_t)::GetModuleHandleA(0);
    g_mainThread = ::GetCurrentThreadId();   /* provisional (preload); DoorsTick replaces it */
    std::memset(g_rows, 0, sizeof(g_rows));
    std::memset(g_held, 0, sizeof(g_held));
    std::memset(g_out, 0, sizeof(g_out));
    DoorSenseInstall();   /* at plugin start, with the other door hooks: before a game is loaded, so no AI step is running the 8 bytes */
    DebugLog(std::string("[DOOR] sensing-list guard (the door step skips a character that left the world): ") + doorsense::StateWord(g_dsState) + " - " + g_dsWhy);

    /* THE APPLIER IS VERIFIED BEFORE IT IS EVER CALLED.  It is not hooked, so nothing else would
       ever notice a wrong address: 29 bytes that write +0x380 and tail-jump into the funnel. */
    g_setterOk = PrologueMatches(kSetDoorStateRva, kPrologueSetState, 8);
    if (g_setterOk != 0) g_setDoorState = (SetDoorStateFn)(g_base + kSetDoorStateRva);
    else ErrorLog("[DOOR] setDoorState 0x298FC0 does not carry the prologue read-doors read out of this exe -"
                  " NO door state is applied on this game, and doorApplyNoSetter counts every refusal");

    if (PrologueMatches(kSetDoorOpenAmountRva, kPrologueFunnel, 8) == 0)
        ErrorLog("[DOOR] setDoorOpenAmount 0x298CD0 prologue mismatch - the funnel is NOT hooked, so no door change is seen");
    else if (coop::AddHook((void*)(g_base + kSetDoorOpenAmountRva), (void*)&detour_setDoorOpenAmount, (void**)&orig_setDoorOpenAmount) != coop::SUCCESS)
        ErrorLog("[DOOR] AddHook setDoorOpenAmount 0x298CD0 FAILED - no door change is seen");
    else ++g_hooked;

    /* The applier's open / close calls are judged on the engine's own bytes, read here BEFORE the detours below patch them;
       they then enter through those detours, inside the applying bracket, as the lock calls do. */
    const int openBytesOk = (kOpenDoorRva != 0 && PrologueMatches(kOpenDoorRva, kPrologueOpenDoor, 8) != 0) ? 1 : 0;
    const int closeBytesOk = (kCloseDoorRva != 0 && PrologueMatches(kCloseDoorRva, kPrologueCloseDoor, 8) != 0) ? 1 : 0;
    if (openBytesOk == 0)
        ErrorLog("[DOOR] openDoor 0x297000 prologue mismatch - the OPENING edge is not named by its originator");
    else if (coop::AddHook((void*)(g_base + kOpenDoorRva), (void*)&detour_openDoor, (void**)&orig_openDoor) != coop::SUCCESS)
        ErrorLog("[DOOR] AddHook openDoor 0x297000 FAILED");
    else ++g_hooked;

    if (closeBytesOk == 0)
        ErrorLog("[DOOR] closeDoor 0x298C10 prologue mismatch - the CLOSING edge is not named by its originator");
    else if (coop::AddHook((void*)(g_base + kCloseDoorRva), (void*)&detour_closeDoor, (void**)&orig_closeDoor) != coop::SUCCESS)
        ErrorLog("[DOOR] AddHook closeDoor 0x298C10 FAILED");
    else ++g_hooked;

    {   /* T-1199 fold 1: the two AI open actions - who opens a door (the Owner only door refusal is for this game's player only) */
        if (g_doorOpenerTls == TLS_OUT_OF_INDEXES) g_doorOpenerTls = ::TlsAlloc();
        int got = 0;
        if (g_doorOpenerTls != TLS_OUT_OF_INDEXES && kDoorOpenActRva != 0 && PrologueMatches(kDoorOpenActRva, kPrologueDoorOpenAct, 8) != 0
            && coop::AddHook((void*)(g_base + kDoorOpenActRva), (void*)&detour_doorOpenAct, (void**)&orig_doorOpenAct) == coop::SUCCESS) ++got;
        if (g_doorOpenerTls != TLS_OUT_OF_INDEXES && kDoorOpenLockActRva != 0 && PrologueMatches(kDoorOpenLockActRva, kPrologueDoorOpenLockAct, 8) != 0
            && coop::AddHook((void*)(g_base + kDoorOpenLockActRva), (void*)&detour_doorOpenLockAct, (void**)&orig_doorOpenLockAct) == coop::SUCCESS) ++got;
        char oa[320];
        _snprintf(oa, 319, "[DOOR] door open actions hooked %d of 2 (0x%llX, 0x%llX), panel open ret 0x%llX - under Owner only another player's locked door"
                           " is refused to this game's player's characters only%s", got, kDoorOpenActRva, kDoorOpenLockActRva,
                  kDoorOpenButtonRet, (got == 2) ? "" : " - NOT BOTH: an open by an action not hooked is never refused");
        oa[319] = 0;
        if (got == 2) DebugLog(oa); else ErrorLog(oa);
    }
    /* T-1704: the bash job's step */
    if (kBashStepRva != 0 && PrologueMatches(kBashStepRva, kPrologueBashStep, 8) != 0
        && coop::AddHook((void*)(g_base + kBashStepRva), (void*)&detour_bashStep, (void**)&orig_bashStep) == coop::SUCCESS)
        DebugLog("[DOOR] bash step hooked - under Owner only a player's character outside the owner's team does not smash a player's door or gate");
    else ErrorLog("[DOOR] bash step NOT hooked - under Owner only such a character's blows still do no damage, but its bash job swings on");

    /* T-160: THE CALLS THE APPLIER MAKES, each taken only when its prologue matched.  A refused open /
       close leaves that direction SNAPPED (DoorApplyHow); a refused lock call leaves that step undone and
       counted (doorLockNoCall). */
    if (openBytesOk != 0) g_playOpen = (OpenCloseDoorFn)(g_base + kOpenDoorRva);
    if (closeBytesOk != 0) g_playClose = (OpenCloseDoorFn)(g_base + kCloseDoorRva);
    if (kUnlockDoorRva != 0 && PrologueMatches(kUnlockDoorRva, kPrologueUnlockDoor, 8) != 0) g_unlockDoor = (LockDoorFn)(g_base + kUnlockDoorRva);
    else ErrorLog("[DOOR] unlockDoor 0x569940 prologue mismatch - the holder's unlock is not applied on this game");
    if (kUpdateGateCodeRva != 0 && PrologueMatches(kUpdateGateCodeRva, kPrologueUpdateGateCode, 9) != 0) g_updateGateCode = (LockDoorFn)(g_base + kUpdateGateCodeRva);
    else ErrorLog("[DOOR] updateGateCodeState 0x297250 prologue mismatch - a lock this game applies leaves the door's gate code as it was");

    if (kLockDoorRva == 0 || PrologueMatches(kLockDoorRva, kPrologueLockDoor, 8) == 0)
        ErrorLog("[DOOR] lockDoor 0x2969B0 prologue mismatch - the re-lock of a closing door is not seen and the holder's lock is not applied");
    else
    {
        g_lockDoor = (LockDoorFn)(g_base + kLockDoorRva);
        if (coop::AddHook((void*)(g_base + kLockDoorRva), (void*)&detour_lockDoor, (void**)&orig_lockDoor) != coop::SUCCESS)
            ErrorLog("[DOOR] AddHook lockDoor 0x2969B0 FAILED - the re-lock of a closing door is not seen");
        else ++g_hooked;
    }
    if (kLockPickTickRva == 0 || PrologueMatches(kLockPickTickRva, kPrologueLockPick, 8) == 0)
        ErrorLog("[DOOR] lock pick tick 0x297E10 prologue mismatch (or no address row) - a picked lock is carried only when the door next moves");
    else if (coop::AddHook((void*)(g_base + kLockPickTickRva), (void*)&detour_lockPickTick, (void**)&orig_lockPickTick) != coop::SUCCESS)
        ErrorLog("[DOOR] AddHook lock pick tick 0x297E10 FAILED - a picked lock is carried only when the door next moves");
    else DebugLog("[DOOR] lock pick tick 0x297E10 hooked: a door's picked lock is noted on the door road");
    {   /* review fold 1: the line names this build's address (1.0.65 0x33D3C0, 1.0.68 0x33D420) */
        char uj[240];
        const char* what = 0;
        if (kUnlockJobStepRva == 0 || PrologueMatches(kUnlockJobStepRva, kPrologueUnlockJob, 8) == 0)
            what = "prologue mismatch (or no address row) - a player's unlock job is carried only when the door next moves";
        else if (coop::AddHook((void*)(g_base + kUnlockJobStepRva), (void*)&detour_unlockJobStep, (void**)&orig_unlockJobStep) != coop::SUCCESS)
            what = "AddHook FAILED - a player's unlock job is carried only when the door next moves";
        if (what != 0)
        {
            _snprintf(uj, 239, "[DOOR] unlock job step 0x%llX: %s", kUnlockJobStepRva, what);
            uj[239] = 0;
            ErrorLog(uj);
        }
        else
        {
            _snprintf(uj, 239, "[DOOR] unlock job step 0x%llX hooked (Task_UnlockDoor): an unlock job's unlock (any character's) marks the door's row for the lock sweep", kUnlockJobStepRva);
            uj[239] = 0;
            DebugLog(uj);
        }
    }
    if (kLockButtonRva == 0 || PrologueMatches(kLockButtonRva, kPrologueLockButton, 8) == 0)
        ErrorLog("[DOOR] lockButton 0x5465D0 prologue mismatch - a lock press is not seen");
    else
    {
        g_lockButton = (LockButtonFn)(g_base + kLockButtonRva);
        if (coop::AddHook((void*)(g_base + kLockButtonRva), (void*)&detour_lockButton, (void**)&orig_lockButton) != coop::SUCCESS)
            ErrorLog("[DOOR] AddHook lockButton 0x5465D0 FAILED - a lock press is not seen");
        else ++g_hooked;
    }

    {
        char b[288];
        _snprintf(b, 287, "[DOOR] installed: %d of 5 detours armed, applier %s, swing calls %d/2, lock calls %d/2"
                          " (a door belongs to the game that HOLDS its patch of map)",
                  g_hooked, g_setterOk != 0 ? "ready" : "REFUSED",
                  (g_playOpen != 0 ? 1 : 0) + (g_playClose != 0 ? 1 : 0),
                  (g_lockDoor != 0 ? 1 : 0) + (g_unlockDoor != 0 ? 1 : 0));
        b[287] = 0;
        DebugLog(b);
    }
}

/* review-p8e C-1.  ANY THREAD, INSIDE THE ENGINE'S OWN ZONE TEARDOWN.  Two interlocked integer writes
   and nothing else - no walk, no log, no allocation, no lock - which is the only thing an off-thread
   detour may safely do here (the same rule P7a wrote for the box cache's half of this hook).  The
   sweep itself is main-thread work and happens on the next DoorsTick; the `dirty` mark is what makes
   that tick happen when nothing else has changed.  AN INVALIDATION MUST NOT BE SKIPPED, so this runs
   before the deactivate detour's own thread test and again on the way out. */
void DoorsOnZoneDeactivate()
{
    ::InterlockedIncrement64(&g_doorZoneDeactivations);
    ::InterlockedExchange(&g_doorPurgePending, 1);
    ::InterlockedExchange(&g_dirty, 1);
}

/* P8n-b (review-p8n L-8).  session.cpp's OnDoorState refuses a message whose trailing origin byte is
   neither 0 nor 1 - it used to fall through to the HOLDER arm, so a corrupted byte, or a future
   build's third origin, was taken as authority.  The counter lives here with the rest of the door
   road's numbers rather than in the session layer. */
void NoteDoorOriginUnknown() { ::InterlockedIncrement64(&g_doorOriginUnknown); }

void SetDoorsOn(bool on) { g_on = on; DebugLog(std::string("[DOOR] doors ") + (on ? "on" : "off")); }

void DoorsWorldTeardown()
{
    CageRecAreaReset(1);   /* T-1552: the cage road's area marks and cage objects are of this world (spawn.cpp) */
    /* P8n-c (review-p8n-b): THE MEMSET BELOW DROPS EVERY REPORT STILL OUT, AND IT SAID NOTHING.
       An actor report the holder never answered was neither retried nor abandoned nor agreed with -
       it simply ceased to exist with the world, and the `report` identities could not account for it
       (F172).  Counted before the tables are cleared, which is the only moment it can be counted. */
    {
        int i;
        for (i = 0; i < kDoorRows; ++i)
            if (g_rows[i].door != 0 && g_rows[i].ready != 0 && g_rows[i].reportPending != 0)
                ++g_doorReportDroppedTeardown;
    }
    /* The registry names doors in the world being destroyed and the holder table names keys that
       belong to it: a recycled address or a re-used key must never answer for the next world. */
    std::memset(g_rows, 0, sizeof(g_rows));
    std::memset(g_held, 0, sizeof(g_held));
    std::memset(g_out, 0, sizeof(g_out));
    ::InterlockedExchange(&g_dirty, 0);
    ::InterlockedExchange(&g_doorLockSweepPending, 0);
    ::InterlockedExchange(&g_doorPurgePending, 0);   /* the rows it would have swept are gone with the world */
    ::InterlockedExchange(&g_doorChurnWatch, 0);     /* P8n-c: and no row survives to be re-armed */
    g_drec.clear();   /* the door records name doors of the world being destroyed; the next world's arrive with its feed */
    DrMarkEndArea(-1, &g_drMarkGone);
    std::memset(g_drAreaLaid, 0, sizeof(g_drAreaLaid));
    g_drRuin.clear(); g_drRuinBuilding = 0;
    g_drGoneQ.clear();
    /* T-1082 review LOW 4: a dismantle's door keys handed over off the main thread name the world being destroyed */
    while (::InterlockedCompareExchange(&g_drOffLock, 1, 0) != 0) ::SwitchToThread();
    g_drOffN = 0;
    ::InterlockedExchange(&g_drOffLock, 0);
    std::memset(g_drRebuilt, 0, sizeof(g_drRebuilt));
    std::memset(g_drWaitSaid, 0, sizeof(g_drWaitSaid));
    DrOwedClearAll();   /* T-1400 review 3: the owed keys name doors of the world being destroyed */
    g_drPieceDoorKeys.clear(); g_drDoorKeyNoted.clear(); g_drSeedOwed.clear(); g_drSeedQueued.clear(); g_drSeedSaid.clear(); g_drSeedOwedPtr.clear();   /* T-1391 review fold MAJOR 2: the world's door keys */
}

/* ============ B12 (decision 52): ONE DOOR CHANGE, SAVED AND READ BACK ============
   Three fields - the key, the terminal state and the lock - and nothing else: `gen` is deliberately NOT
   saved, because a replay must take a FRESH one (ApplyDoorState filters an old gen out per publisher,
   doors.cpp:1194, so a replayed old number would be silently dropped by the receiver). The key cannot
   carry a tab, a CR or an LF or the line would split, so such a key is refused rather than written. */
int DoorStateToBytes(const char* key, int state, int locked, std::vector<char>* out)
{
    if (key == 0 || out == 0 || key[0] == 0) return 0;
    if (state != coopdoor::kDoorClosed && state != coopdoor::kDoorOpen) return 0;
    std::string o = "d1\t";
    for (int i = 0; key[i] != 0; ++i)
    {
        if (key[i] == '\t' || key[i] == '\r' || key[i] == '\n') return 0;
        o += key[i];
    }
    o += '\t';
    o += (state == coopdoor::kDoorOpen) ? '1' : '0';
    o += '\t';
    o += (char)('0' + (coopdoor::DoorLockWordValid(locked) != 0 ? locked : 0));
    out->assign(o.begin(), o.end());
    return 1;
}
int DoorsQueueReplay(const std::vector<char>& payload)
{
    std::string s(payload.begin(), payload.end());
    std::vector<std::string> f; std::string::size_type at = 0;
    while (at <= s.size())
    {
        const std::string::size_type t = s.find('\t', at);
        if (t == std::string::npos) { f.push_back(s.substr(at)); break; }
        f.push_back(s.substr(at, t - at)); at = t + 1;
    }
    if (f.size() != 4 || f[0] != "d1" || f[1].empty() || f[1].size() >= (size_t)kDoorKeyCap
        || (f[2] != "0" && f[2] != "1") || f[3].size() != 1 || f[3][0] < '0' || f[3][0] > '3')
    {
        ++g_doorQueuePayloadRefused;
        ErrorLog("[DOOR] outage queue: a journaled door change could not be read back and is DROPPED - that"
                 " change is lost. This is a defect and not a state: the journal is written and read by one"
                 " build and the whole file is rewritten on every change.");
        return -1;   /* B12-c (review-b12 M-4): a BAD ENTRY, not a replay. It leaves the file and is counted as what it is */
    }
    /* B12-d (recheck-b12): THE VERDICT IS ASKED HERE, NOW, before anything is published - the journal
       could only see 'no notebook', which says nothing about who holds the door. With the notebook back
       this game's own area picture answers; only a SETTLED 'mine' earns the holder's word. Anything else
       is dropped and counted as not-mine-now (the store books droppedNotMineNow on the -2 below), and
       the other game's own state stands - exactly what the zone arm does (decision 40 asked at the write).
       THE GEN IS TAKEN NOW, not saved with the entry - see DoorStateToBytes above. */
    {
        DoorRow* rr = RowByKey(f[1].c_str());
        const int area = DoorAreaForRow(rr);
        /* T-1391 (manager 2026-11-20; a departure from B12-d above): only a SETTLED 'another game holds it' (verdict 2) drops the entry.
           'Loading' (0), 'nobody' (3) and 'unanswerable' (4) are not final - the replay ran ~1 s into play while the engine was still
           loading the areas (F1565) - so the entry is KEPT (-3) and asked again at this game's next area map (StoreQueueReplayTick re-run
           from the AREAMAP arrival - the event that settles who holds it; no timer). No world server judges a door write, so it is never
           sent without this verdict. */
        const int act = coopdoor::DoorReplayVerdictAct(area);
        if (act != coopdoor::kDoorReplaySend)
        {
            char vb[16]; _snprintf(vb, 15, "%d", area); vb[15] = 0;
            if (act == coopdoor::kDoorReplayDrop)
            {
                DebugLog("[DOOR] outage queue: the queued state for '" + f[1] + "' is DROPPED - now that the notebook"
                         " is back this game's area picture says another game holds that door (verdict " + std::string(vb)
                         + "), so the other game's own state stands (asked at the write; counted as droppedNotMineNow).");
                return -2;
            }
            static long long s_doorReplayWaitSaid = 0;
            if (const int sw_qd = (++s_doorReplayWaitSaid, QuietLogDecide(&s_rlDoorReplayWaitSaid, "[DOOR] outage queue", 0, 0)))
                RateLogOut(sw_qd, "[DOOR] outage queue: the queued state for '" + f[1] + "' is KEPT - its area is not settled here yet (verdict " + std::string(vb)
                         + ": 0 loading, 3 nobody, 4 unanswerable); it is asked again at this game's next area map and dropped only when another game holds it");
            return -3;
        }
    }
    if (!net::SendDoorState(f[1], (f[2] == "1") ? coopdoor::kDoorOpen : coopdoor::kDoorClosed,
                            (int)(f[3][0] - '0'),
                            (unsigned int)::InterlockedIncrement(&g_gen), coopdoor::kDoorOriginHolder,
                            0))   /* M7b slice 4 (C4): no position read here - WORLD on the notebook road (sideNoArea) */
        return 0;
    ++g_doorPublished;
    DebugLog("[DOOR] outage queue: re-published '" + f[1] + "' state=" + f[2] + " lockWord=" + f[3]
             + " with a fresh generation - it was refused while the notebook was unreachable and is written"
             " now; the door's record is written with it when the change moves one of its facts");
    DrWriteRow(RowByKey(f[1].c_str()), (f[2] == "1") ? coopdoor::kDoorOpen : coopdoor::kDoorClosed, (int)(f[3][0] - '0'));
    return 1;
}

/* A PLAYER ENTERED THE WORLD: the newest-wins record kept for its door messages is forgotten, so a restarted game's new counter
   is not refused (coopdoor::DoorGenForgetOnArrival).  arrivedSlot -1 = the arrival names no single player.  The publisher on record
   is a player key (negative as a long); -1 is the empty marker (coopdoor::DoorHeldPublisherKnown). */
void DoorsForgetPublisherGen(int arrivedSlot)
{
    for (int i = 0; i < kDoorHeldCap; ++i)
    {
        int heldSlot;
        if (g_held[i].used == 0) continue;
        heldSlot = (coopdoor::DoorHeldPublisherKnown((long)g_held[i].fromPeer) != 0)
                   ? net::PlayerSlotOfKey((unsigned int)g_held[i].fromPeer) : -1;
        if (coopdoor::DoorGenForgetOnArrival((long)g_held[i].gen, heldSlot, arrivedSlot) == 0) continue;
        g_held[i].gen = -1;
        g_held[i].fromPeer = -1;
        ++g_doorGenForgotten;
    }
}

/* AN ACCEPTED WORD FOR A DOOR WHOSE ROW GAVE UP ON INEFFECTIVE CORRECTIONS tries the row again (coopdoor::DoorWordReArmsGiveUp). */
void DoorReArmGiveUp(DoorRow* r)
{
    if (r == 0 || coopdoor::DoorWordReArmsGiveUp(1, (int)r->gaveUp) == 0) return;
    ::InterlockedExchange(&r->ineffective, 0);
    ::InterlockedExchange(&r->gaveUp, 0);
    ++g_doorGiveUpReArmed;
}

void ApplyDoorState(const std::string& key, int state, int locked, unsigned int gen, unsigned int fromPeer,
                    int origin)
{
    if (key.empty() || key.size() >= (size_t)kDoorKeyCap || (state != 0 && state != 1)
        || coopdoor::DoorLockWordValid(locked) == 0)
    { ++g_doorMsgMalformed; return; }
    {
        DoorHeldRow* h = HeldFor(key.c_str(), 1);
        if (h == 0) return;
        /* NEWEST WINS, and a change of PUBLISHER resets the comparison: an area can change hands and
           the new holder's own counter is not the old one's.  Actor reports and holder publishes come
           off the SAME per-game counter, so one ordering covers both. */
        /* M7b slice 4 fold 1 (F2): the publisher keyed as a PLAYER - a road switch keeps the age check */
        if (coopdoor::DoorGenStale(h->fromPeer, h->gen, (long)net::PlayerKeyNow(fromPeer), (long)gen) != 0) { ++g_doorGenRefused; return; }
        if (origin == coopdoor::kDoorOriginActor)
        {
            /* P8n-c (review-p8n-b M-2b): the ordering state is taken by a message that is ACCEPTED.
               An actor report always is - the holder rule decides it later, in DoorsTick. */
            h->gen = (long)gen; h->fromPeer = (long)net::PlayerKeyNow(fromPeer);
            /* ... and its lock word waits beside its state: it becomes this game's answer only if this
               game holds the door and adopts the report. */
            ::InterlockedExchange(&h->actorLocked, (long)locked);
            DoorReArmGiveUp(RowByKey(key.c_str()));   /* a holder whose row gave up adopts the report instead of dropping it */
            /* P8n: AN ACTOR REPORT DOES NOT BECOME THE HOLDER'S ANSWER HERE.  Whether this game holds
               the door needs the door's position - a virtual call through a stored pointer - so the
               question waits for DoorsTick, where the active-zone walk has already passed. */
            ++g_doorActorReceived;
            ::InterlockedExchange(&h->actorState, (long)state);
            if (::InterlockedExchange(&h->pendingActor, 1) != 0) ++g_doorActorSuperseded;
        }
        else
        {
            /* THE HOLDER HAS SPOKEN, AND THAT SUPERSEDES A LOCAL ACTOR'S CLAIM.  This is the whole of
               the conflict rule: two actors inside one round trip resolve to the holder's most recent
               adopted state, because the holder is the serialisation point and nothing else is. */
            DoorRow* rr = RowByKey(key.c_str());
            /* ---- P8n-b (review-p8n M-5, MANAGER RULING): A HOLDER PUBLISH FOR A DOOR **THIS** GAME
               HOLDS IS REFUSED.  The area picture is two local answers and not one agreed one, so both
               games can believe they hold one door - and under the last-actor rule that state is a
               MUTUAL REVERT with only the churn give-up as a backstop.
               P8n-c (review-p8n-b L-6) CORRECTS WHAT STOOD HERE.  It said "the peer converges on the
               actor report it receives", and in the both-hold case that is false: each game holds the
               door in its own picture, so each SENDS a holder word and each REFUSES the other's, and
               NO actor report exists on either side to converge on - a holder does not report, it
               publishes.  What this refusal actually buys is that neither game overwrites the other,
               which is strictly better than the mutual revert; the two backstops that end the state
               are the churn give-up (three undone corrections in five seconds stops this game
               correcting the row) and this refusal itself, which costs one counter per message
               instead of an engine write per tick.  The state ends for real when the area pictures
               agree again.
               The question is asked ONLY where it is legal to ask it: main thread, and after the
               engine's OWN active-zone walk still lists the row (review-p8e C-1).
               P8n-c (review-p8n-b M-2a): AND ONLY A SETTLED ANSWER EARNS A REFUSAL.  The verdict this
               used to read collapses a LOADING area picture into "mine" (items.cpp's kPicLoading arm,
               entered while engine writes are blocked OR no area map has arrived for this world yet),
               so before the first AREAMAP landed this game refused EVERY holder publish it received.
               Loading stores the word, exactly as an unanswerable question does, and both are counted
               (L-4: an arm that books nothing is a silent zero). ---- */
            const int area = DoorAreaForRow(rr);
            const int what = coopdoor::DoorHolderWordDecide(area);
            /* P8n-c (M-2b): AND A REFUSED MESSAGE TAKES NOTHING.  The three lines below used to run
               BEFORE the refusal returned, so a discarded word consumed the holder's generation: the
               holder's next publish was no longer newer than what this game held, the ordering filter
               dropped it, and the holder had no reason to resend.  Refusing a word and eating its
               sequence number is how a refusal becomes permanent. */
            if (coopdoor::DoorWordAdvancesGen(what) != 0)
            { h->locked = locked; h->gen = (long)gen; h->fromPeer = (long)net::PlayerKeyNow(fromPeer); }
            if (what == coopdoor::kDoorWordRefuse)
            {
                ++g_doorHolderWordRefusedOwnKey;
                /* P8n-c (L-5): the latch is PER ROW, which is what the docs already claimed, and the
                   total is budgeted so many refusing doors cannot flood the log. */
                if (rr != 0 && ::InterlockedCompareExchange(&rr->refusedLogged, 1, 0) == 0)
                {
                    if (::InterlockedIncrement(&g_doorRefusedOwnKeyLines) <= kDoorRefusedOwnKeyLineBudget)
                    {
                        char rb[352];
                        _snprintf(rb, 351,
                                  "[DOOR] REFUSING a holder publish for '%s' - this game's area picture is SETTLED"
                                  " and says this game holds that door's patch of map, so the other game's word is"
                                  " not authority for it.  Both games believing they hold one door is the"
                                  " mutual-revert state: each publishes, each refuses, and neither"
                                  " overwrites the other until the pictures agree.  The message's generation is NOT"
                                  " consumed, so the holder's next publish is not filtered out.  Counted as"
                                  " holderWordRefusedOwnKey and logged once per door.",
                                  key.c_str());
                        rb[351] = 0;
                        DebugLog(rb);
                    }
                    else ::InterlockedIncrement64(&g_doorLinesSuppressed);
                }
                return;
            }
            if (what == coopdoor::kDoorWordStoreLoading) ++g_doorHolderWordStoredLoading;
            else if (what == coopdoor::kDoorWordStoreUnanswerable) ++g_doorHolderWordStoredUnanswerable;
            h->state = state;
            ::InterlockedExchange(&h->recWord, 0);   /* a newer holder word than the laid record */
            ::InterlockedExchange(&h->ofRecord, 0);
            DrMarkWordHeard(key, state, locked, 1);
            DrWordTake(h, key, state, locked);
            if (rr != 0)
            {
                ::InterlockedExchange(&rr->localWrite, 0);
                ::InterlockedExchange(&rr->holderWord, 1);
                ::InterlockedExchange(&rr->lockGaveUp, 0);
                ::InterlockedExchange(&rr->lockStuck, 0);
                DoorReArmGiveUp(rr);
            }
            else
            {
                ++g_doorWordStoredNoRow;
                /* The word is marked to look its door up through its building (reFind, DoorResolveByKey, the one look-up per tick):
                   unmarked it would wait until the engine moved the door. */
                ::InterlockedExchange(&h->reFind, 1);
                DoorWordLine(key.c_str(), state, "stored - this game has no row for the door; the door is looked up through its building"
                             " when the word is next due");
            }
        }
        ::InterlockedExchange(&g_dirty, 1);
    }
}

/* T-1401 (F1128, F1136): A LOCAL DOOR / GATE CHANGE, WHO MADE IT - written as the drain takes it (open / shut, the lock word, by
   whom). Per door: its first 10 changes, then one summary a minute naming who (swkeycap). MAIN THREAD. */
swkeycap::Cap g_doorWhoCap(10, 1024);
void DoorWhoSummaryLine(const swkeycap::Summary& s)
{
    DebugLog("[DOOR] changes of '" + s.key + "': " + std::to_string((unsigned long long)s.held) + " more in the last " + std::to_string((unsigned long long)(s.spanMs / 1000u))
             + " s were not written (each door's first 10 are, then this summary a minute) - by: " + (s.kinds.empty() ? std::string("not named") : s.kinds));
}
void DoorChangeLine(const char* key, long st, long lk, long rep, const char* who)
{
    const std::string w = (who != 0 && who[0] != 0) ? std::string(who) : std::string("the engine / unknown");
    const size_t cut = w.find(" (");
    swkeycap::Summary s;
    const int v = swkeycap::Judge(&g_doorWhoCap, std::string(key), ::GetTickCount(), cut == std::string::npos ? w : w.substr(0, cut), &s);
    if (v == swkeycap::kWrite)
    {
        char t[480];
        _snprintf(t, 479, "[DOOR] change key=%s -> %s lockWord=%ld (%s) by %s", key, st == coopdoor::kDoorClosed ? "shut" : "open", lk,
                  rep != 0 ? "this game's change" : "the holder's republish", w.c_str());
        t[479] = 0;
        DebugLog(t);
    }
    else if (v == swkeycap::kSummaryDue) DoorWhoSummaryLine(s);
}
/* T-1623 [DOOR] unlocked (src/common/reportlog.h): an unlock step this game's applier made moved the door's lock word - under its
   own cap (g_doorUnlockCap: each door's first 10 lines, then one summary line a minute), apart from the change lines' g_doorWhoCap.
   MAIN THREAD. */
swkeycap::Cap g_doorUnlockCap(10, 1024);
void DoorUnlockSummaryLine(const swkeycap::Summary& s)
{
    DebugLog("[DOOR] unlocked lines of '" + s.key + "': " + std::to_string((unsigned long long)s.held) + " more in the last "
             + std::to_string((unsigned long long)(s.spanMs / 1000u)) + " s were not written (each door's first 10 are, then this summary a minute)");
}
void DoorUnlockSay(const char* key, long before, long after, long holderWord)
{
    swkeycap::Summary s;
    const int v = swkeycap::Judge(&g_doorUnlockCap, std::string(key), ::GetTickCount(), std::string(), &s);
    if (v == swkeycap::kWrite) DebugLog(swreportlog::DoorUnlockLine(std::string(key), before, after, holderWord));
    else if (v == swkeycap::kSummaryDue) DoorUnlockSummaryLine(s);
}
void DoorWhoFlush(bool all)
{
    std::vector<swkeycap::Summary> v;
    swkeycap::Flush(&g_doorWhoCap, ::GetTickCount(), all, &v);
    for (size_t i = 0; i < v.size(); ++i) DoorWhoSummaryLine(v[i]);
    std::vector<swkeycap::Summary> u;   /* T-1623: the unlocked lines' own cap */
    swkeycap::Flush(&g_doorUnlockCap, ::GetTickCount(), all, &u);
    for (size_t i = 0; i < u.size(); ++i) DoorUnlockSummaryLine(u[i]);
}
#ifdef SW_DEV_BUILD
void DoorTestGoneTick();   /* below, beside `doortest gone` */
void DoorOnStopTick();     /* below, after DoorTestCommand */
#endif
void DoorsTick()
{
    ::InterlockedExchangePointer((void* volatile*)&g_playLandedDoor, 0);
    DoorClockAdvance();
#ifdef SW_DEV_BUILD
    DoorTestGoneTick();   /* `doortest gone`'s armed check (DEV) */
    DoorOnStopTick();   /* `dooronstop` (DEV): before the publish below, so a lock goes out this tick */
#endif
    if (!g_on) return;
    {   /* T-1401: the door changes' counts a minute old, looked at every 5 s (above the idle gate: a quiet door's count still comes) */
        static unsigned long s_whoFlushAt = 0;
        const unsigned long nowW = GetCurrentTickMs();
        if ((unsigned long)(nowW - s_whoFlushAt) >= 5000ul) { s_whoFlushAt = nowW; DoorWhoFlush(false); }
    }
    /* THE ARRIVAL EDGE IS ABOVE THE IDLE GATE: a player entering the world restarts its door messages' counter, so the newest-wins
       record kept for it is forgotten even when nothing local has changed.  Nothing is re-offered: a door's world facts reach an
       arriving game through its world-server record. */
    {
        static long s_arrCursor = 0;   /* M11 C2: a player ENTERING THE WORLD (the old link's up edge is the session peer's) */
        int arrivedSlot = -1;
        if (StoreArrivalsSince(kArrServeDoors, &s_arrCursor, &arrivedSlot) > 0)
            DoorsForgetPublisherGen(arrivedSlot);
    }
    /* ---- P8n-c (review-p8n-b M-3, MANAGER RULING): THE CHURN RE-ARM CLOCK, JUDGED ONCE A SECOND.
       It sits ABOVE the idle gate because a row that has given up produces no events at all - that is
       what giving up means - so a clock that only runs on a dirty tick would never run.  It is
       ALSO not allowed to hold the tick busy, which is what P8n-b did.  The cost when nothing has
       given up is the one interlocked read below; when something has, it is one 256-slot pass per
       SECOND over the rows that gave up, and no engine write is made on it.  Skipped while engine
       writes are blocked for the same reason the apply loop is: a world being built or freed. ---- */
    {
        static unsigned long s_lastReArmMs = 0;
        if (::InterlockedCompareExchange(&g_doorChurnWatch, 0, 0) != 0 && !EngineWritesBlocked())
        {
            const unsigned long nowMs = GetCurrentTickMs();
            if (s_lastReArmMs == 0 || (unsigned long)(nowMs - s_lastReArmMs) >= coopdoor::kDoorReArmSweepMs)
            {
                s_lastReArmMs = nowMs;
                DoorChurnReArmSweep(nowMs);
            }
        }
    }
    /* THE DOOR RECORDS run on events (DoorsRecAreaLay, DoorsRecMapEvent, DoorRecordArrive), never on a clock: a waiting lay is
       tried again by the event that ends its wait. */
    /* THE IDLE COST IS THEN ONE INTERLOCKED READ.  Every event that could need work sets the flag -
       a change at a detour, a forced open, an arriving state, the link edge above - so this is
       events over timers rather than a sweep looking for something to do. */
    /* T-1333 fold 4: a door's paced health-only change waiting for its time wakes the tick then (one compare while one waits) */
    if (g_drHealthWaitN != 0 && (long)(GetCurrentTickMs() - g_drHealthWaitDue) >= 0 && !EngineWritesBlocked()) ::InterlockedExchange(&g_dirty, 1);
    if (!g_drOwed.a.empty()) DrOwedTick();   /* T-1400: owed door keys - looked up by key on a door registering or the building list settling */
    if (::InterlockedCompareExchange(&g_dirty, 0, 0) == 0) return;
    ::InterlockedExchange(&g_dirty, 0);
    g_mainThread = ::GetCurrentThreadId();

    /* ---- 0. THE ZONE-DEACTIVATE PURGE (review-p8e C-1).  The engine has taken a zone apart since the
       last tick, so every row is re-tested against its active-zone walk and the ones it no longer
       lists are dropped.  This is the box cache's belt-and-braces half and it does the same job: the
       per-row test at every use is what makes the guarantee TRUE, and this is what keeps obviously
       dead rows from being asked about at all - including rows for a door nothing will ever touch
       again, which no per-use test would ever reach.  It costs one shared walk, memoised for the
       generation the deactivation itself just bumped. ---- */
    if (::InterlockedExchange(&g_doorPurgePending, 0) != 0)
    {
        ++g_doorPurgeSweeps;
        g_drSeedOwedPtr.clear();   /* T-1391 re-check fold MAJOR: a zone went away - no placed building's address is trusted after it (the key check stands too) */
        int purgeUnsure = 0;
        for (int p = 0; p < kDoorRows; ++p)
        {
            if (g_rows[p].door == 0 || g_rows[p].ready == 0) continue;
            const int act = DoorRowActiveAnswer(&g_rows[p]);
            if (act == coopdoor::kDoorActiveYes) continue;
            if (act == coopdoor::kDoorActiveUnsure) { ++g_doorUnsureSkips; purgeUnsure = 1; continue; }   /* T-1400: kept; the purge runs again */
            ++g_doorDroppedInactive;
            DropRowKeepWord(&g_rows[p]);   /* a stored holder word's door is looked up again through its building */
        }
        if (purgeUnsure != 0) { ::InterlockedExchange(&g_doorPurgePending, 1); ::InterlockedExchange(&g_dirty, 1); }
    }

    /* ---- P8n-b (review-p8n L-7).  THE WORST-CHURN KEY, TAKEN HERE AND NOWHERE ELSE.  NoteDoor runs
       on a thread build/read-doors.md could not name; it now only raises a flag, and the max and the
       name are read on this thread out of the rows' own interlocked totals. ---- */
    if (::InterlockedExchange(&g_doorWorstScanPending, 0) != 0)
    {
        for (int w = 0; w < kDoorRows; ++w)
        {
            if (g_rows[w].door == 0 || g_rows[w].ready == 0) continue;
            if ((long)g_rows[w].undoneTotal <= g_doorWorstUndone) continue;
            g_doorWorstUndone = (long)g_rows[w].undoneTotal;
            std::strncpy(g_doorWorstKey, g_rows[w].key, kDoorKeyCap - 1);
            g_doorWorstKey[kDoorKeyCap - 1] = 0;
        }
    }

    /* ---- THE LOCK SWEEP: the rows a no-op close marked (detour_closeDoor), before the publish so a lock found
       here goes out this tick.  Left pending while engine writes are blocked; the apply step keeps the tick dirty. ---- */
    if (!EngineWritesBlocked() && ::InterlockedExchange(&g_doorLockSweepPending, 0) != 0)
    {
        for (int q = 0; q < kDoorRows; ++q)
            if (g_rows[q].door != 0 && g_rows[q].ready != 0 && ::InterlockedExchange(&g_rows[q].lockSweep, 0) != 0)
                DoorLockSweepRow(&g_rows[q]);
    }

    /* ---- THE DOOR RECORDS: a broken flag the engine's hit or a repair flipped is written for a laid door (by the holder of the key's
       area only, DrWriteRow); before the door's lay it is engine work (a repair step at load) and is taken into the door's facts
       before any held change, never held. A door not laid gets those facts taken (before the drain below, so a lock word the lock
       sweep just found is taken too), and a door that registered in an area whose records are laid is laid now (a row waiting for the
       holder answer or a stored record is left to the event that ends its wait).  Left while engine writes are blocked.
       A stored fact written straight into a door (its lock level) is a change of its own, written or held like a lock change.
       The writes these ask for join the tick's changes and are made after the publish, one per door (drTick). ---- */
    std::vector<doorrec::DoorRecTickEntry> drTick;
    if (!EngineWritesBlocked())
    {
        DrPieceGoneDrain();   /* T-1082: door records of pieces a dismantle off the main thread took away */
        const unsigned long drNow = GetCurrentTickMs();   /* T-1333 fold 4: the health pace's clock */
        int drWaitN = 0;
        unsigned long drWaitDue = 0;
        for (int q = 0; q < kDoorRows; ++q)
        {
            DoorRow* rq = &g_rows[q];
            if (rq->door == 0 || rq->ready == 0) continue;
            int drPushed = 0;
            if (rq->recDirty != 0 && ::InterlockedExchange(&rq->recDirty, 0) != 0)
            {
                if (DrBreakMeasured(rq) != 0)
                {   /* T-1333 fold 3: newer than its record until the tick's write takes it (DrWriteRow) */
                    ::InterlockedExchange(&rq->recHealthNew, 1);
                    drTick.push_back(doorrec::DoorRecTickMake(std::string(rq->key), -1, -1));
                    drPushed = 1;
                }
                else DrBaseRetake(rq);
            }
            if (rq->recHealthDirty != 0)
            {   /* T-1333 fold 4 (review MED 1): a health-only change (a hit's or a repair step's), written at most once every
                   kDrHealthPaceMs per door; a break, a mend or a lock change above is not paced, and its write carries the health */
                if (drPushed != 0 || rq->recLaid == 0)
                {
                    if (::InterlockedExchange(&rq->recHealthDirty, 0) != 0 && drPushed == 0 && DrBreakMeasured(rq) == 0) DrBaseRetake(rq);
                }
                else if (doorrec::DoorRecHealthPaceDue((int)rq->recHealthHaveLast, (unsigned int)rq->recHealthLastAt, (unsigned int)drNow, doorrec::kDrHealthPaceMs) != 0)
                {
                    if (::InterlockedExchange(&rq->recHealthDirty, 0) != 0)
                    {
                        ::InterlockedExchange(&rq->recHealthNew, 1);
                        drTick.push_back(doorrec::DoorRecTickMake(std::string(rq->key), -1, -1));
                    }
                }
                else
                {   /* not yet: newer than its record; the tick wakes for it at its time (g_drHealthWaitDue, above the idle gate) */
                    ::InterlockedExchange(&rq->recHealthNew, 1);
                    const unsigned long due = rq->recHealthLastAt + (unsigned long)doorrec::kDrHealthPaceMs;
                    if (drWaitN == 0 || (long)(due - drWaitDue) < 0) drWaitDue = due;
                    ++drWaitN;
                }
            }
            if (rq->recChange != 0 && ::InterlockedExchange(&rq->recChange, 0) != 0)
            {
                drTick.push_back(doorrec::DoorRecTickMake(std::string(rq->key), -1, -1));
                drPushed = 1;
            }
            if (rq->recStateDirty != 0 && rq->recLaid != 0 && drPushed == 0)
            {   /* T-1429 s4 review S2: a state-only change waiting for its pace - written from the door as it is once the pace is up (the
                   trailing write); a write pushed above carries it; a row not laid keeps it for its lay (DrLayRow holds it) */
                if (doorrec::DoorRecHealthPaceDue((int)rq->recStateHaveLast, (unsigned int)rq->recStateLastAt, (unsigned int)drNow, doorrec::kDrStatePaceMs) != 0)
                {
                    if (::InterlockedExchange(&rq->recStateDirty, 0) != 0) drTick.push_back(doorrec::DoorRecTickMake(std::string(rq->key), -1, -1));
                }
                else
                {
                    const unsigned long due = rq->recStateLastAt + (unsigned long)doorrec::kDrStatePaceMs;
                    if (drWaitN == 0 || (long)(due - drWaitDue) < 0) drWaitDue = due;
                    ++drWaitN;
                }
            }
            if (rq->door == 0 || rq->ready == 0) continue;
            if (doorrec::DoorRecBaseDue((int)rq->recLaid, (int)rq->recBaseHave) != 0) DrBaseRetake(rq);
            if (rq->recLaid == 0 && rq->recWait == 0)
            {
                const int c = DrSecOfKey(rq->key);
                if (c >= 0 && g_drAreaLaid[c] != 0) DrLayRow(rq);
                else if (!g_drSeedOwedPtr.empty() && rq->owner != 0 && !net::SideRoadOpen())
                {   /* review fold MAJOR 3: a placed piece's door in an area not laid, the link down - seeded now */
                    std::map<void*, std::string>::iterator sp = g_drSeedOwedPtr.find(rq->owner);
                    if (sp != g_drSeedOwedPtr.end() && g_drSeedQueued.count(rq->key) == 0)
                    {   /* re-check fold MAJOR: the address alone never names the piece - its building's key, read now, must be the placed one */
                        const std::string nowKey = DrOwnerKeyOf(rq);
                        if (nowKey != sp->second) g_drSeedOwedPtr.erase(sp);
                        else DrSeedRowNow(rq, nowKey);
                    }
                }
            }
        }
        DrWordTick(&drTick);
        g_drHealthWaitN = drWaitN; g_drHealthWaitDue = drWaitDue;   /* T-1333 fold 4 */
    }

    /* ---- 1. PUBLISH.  The holder, and only the holder, puts a change on the wire - and writes the door's record for a change. ---- */
    for (int i = 0; i < kDoorOutCap; ++i)
    {
        if (g_out[i].used == 0) continue;
        {
            char key[kDoorKeyCap];
            long st, lk, rep;
            std::strncpy(key, g_out[i].key, kDoorKeyCap - 1);
            key[kDoorKeyCap - 1] = 0;
            st = g_out[i].state; lk = g_out[i].locked; rep = g_out[i].reportIfNotHolder;
            const long outTries = g_out[i].retries; const unsigned long outFirstFail = g_out[i].firstFailMs;   /* fold 1 (F8) */
            if (outTries == 0) DoorChangeLine(key, st, lk, rep, g_out[i].who);   /* T-1401: who made it */
            ::InterlockedExchange(&g_out[i].used, 0);
            if (outTries > 0 && DoorOutPendingFor(key, i) != 0) { ++g_doorReportRetrySuperseded; continue; }   /* fold 1 (F8): a newer state for the door is queued */
            if (!net::SideRoadOpen())   /* M7b slice 4 (C4): the character stream's road - the notebook or the session link */
            {   /* nothing can be sent; a change made here is marked for the next link (DrWriteRow) */
                ++g_doorPublishNoLink;
                if (rep != 0 && !RoleIsSingle()) drTick.push_back(doorrec::DoorRecTickMake(std::string(key), (int)st, (int)lk));
                continue;
            }
            {
                /* Decision 40's holder rule, asked of the DOOR'S OWN position - not the player's -
                   through the same function the box road asks (lesson 11). */
                DoorRow* r = RowByKey(key);
                float pos[3];
                pos[0] = 0; pos[1] = 0; pos[2] = 0;
                if (r == 0 || DoorPlausible(r->door) == 0) { ++g_doorPublishNotHolder; continue; }
                /* review-p8e C-1: DoorPosPod below is a VIRTUAL CALL through a stored pointer, so the
                   engine's active-zone walk is asked here for the same reason it is asked in
                   ApplyToRow - a queued change can outlive the zone whose door it names.
                   P8n: THE DROP IS NO LONGER SILENT.  It loses the queued publish AND frees the row,
                   and only droppedInactive - which also covers the apply and the sweep - said so.
                   58 of the holder's ~98 terminal changes went this way in T236d. */
                {
                    const int act = DoorRowActiveAnswer(r);
                    if (act == coopdoor::kDoorActiveUnsure)
                    {   /* T-1400: kept, and the change queued again under its own rule (review 5): an actor report for a while, a
                           holder's republish until sent (coopdoor::DoorUnsentDecide's split; the origin needs the position, not read here) */
                        ++g_doorUnsureSkips;
                        DoorOutRetry(key, st, lk, rep, outTries, outFirstFail,
                                     (rep == 0) ? coopdoor::kDoorUnsentRetryUntilSent : coopdoor::kDoorUnsentRetryTimed, 1);
                        continue;
                    }
                    if (act != coopdoor::kDoorActiveYes)
                    {
                        ++g_doorDroppedInactive; ++g_doorPublishDroppedInactive; DropRowKeepWord(r); continue;
                    }
                }
                if (DoorPosPod(r->door, pos) == 0) { ++g_doorPublishNotHolder; continue; }
                {
                    /* P8n: the holder question is asked LIVE, at the moment of commitment (principle
                       2), and it decides what KIND of message this is rather than whether there is
                       one: the holder publishes, anybody else reports to the holder. */
                    const int verdict = AreaVerdictForDoor(pos);
                    /* B12-c (review-b12 H-2), decision 52 AND decision 47 together. THE R4 REFUSAL IS WHERE
                       THE JOURNAL GOES, AND THE DRAIN BELOW IS UNTOUCHED BY IT. Past decision 44's grace
                       the ladder refuses the durable write, so the holder's own state write is written down
                       here and re-published with a FRESH generation when the notebook returns. What is NOT
                       queued and never was is the ACTOR REPORT the drain may send below: that is a
                       game-to-game message from a non-holder to the holder (M7b slice 4: on the character
                       stream's road), it is not a durable write, and it must keep flowing whether or not there is one. B12-a
                       suppressed it and was wrong to; that arm is retired. */
                    /* B12-d (recheck-b12): ONLY A REAL LOCAL CHANGE IS JOURNALED (rep != 0). The holder's
                       republish after an adopt (reportIfNotHolder = 0) is not this game's change and is not
                       journaled either; and whether this game
                       may publish the entry is asked AGAIN at the replay, where the notebook is back (the
                       no-notebook verdict here says nothing about who holds the door). */
                    if (verdict == coopdoor::kDoorAreaNoNotebook && rep != 0)
                    {
                        int queued = 0;
                        {
                            std::vector<char> pay;
                            if (DoorStateToBytes(key, (int)st, (int)lk, &pay) != 0
                                && coop::StoreQueueWrite(coopqueue::kQueueFamilyDoor, doorrec::MakeDoorRecId(std::string(key)).empty() ? std::string(key) : doorrec::MakeDoorRecId(std::string(key)), pay) != 0)   /* T-1391 fold 2 (S5): journaled under the door's RECORD id, so the replay's seq check (QueueReplayDecide) sees another writer's newer state of it and the entry is never sent over it */
                            { ++g_doorQueuedNoNotebook; queued = 1; }
                            else ++g_doorQueuePayloadRefused;
                        }
                        if (g_doorNoNotebookSaid == 0)
                        {
                            ++g_doorNoNotebookSaid;
                            DebugLog(std::string("[DOOR] NO NOTEBOOK: past the outage grace this game"
                                     " writes no durable door state (the door road takes the box road's own"
                                     " ladder). The holder's state write for '") + key
                                     + "' and every one after it while the notebook is away is "
                                     + (queued ? std::string("QUEUED until it returns and re-published then"
                                                             " with a fresh generation")
                                               : std::string("LOST - it could not be written into the outage"
                                                             " journal either, which is a defect"
                                                             ))
                                     + ". The actor report to the area holder is NOT affected and"
                                     " still goes out. The numbers are"
                                     " doorOutageQueue[queued,payloadRefused] in the report line below.");
                        }
                    }
                    const int weHoldIt = (verdict == 1) ? 1 : 0;
                    /* every real local change (rep) and every adopted report this game publishes as the holder has its record written -
                       by the holder of the key's area, which DrWriteRow asks, whoever holds the door's position - once per door after
                       this loop, from the door's final values (two landings of one engine update are one change) */
                    if (rep != 0 || verdict == 1) drTick.push_back(doorrec::DoorRecTickMake(std::string(key), (int)st, (int)lk));
                    const int how = coopdoor::DoorDrainDecide(weHoldIt, (int)rep);
                    if (how == coopdoor::kDoorSendRefuse) { ++g_doorPublishNotHolder; continue; }
                    /* P8n-b (review-p8n M-5): THE OTHER HALF OF THE OPEN POINT, as far as this game can
                       see it.  A report sent while this game's own area picture names NOBODY for the
                       door may reach no holder at all, and nothing would then adopt it.  Whether the
                       PEER holds it cannot be known from here - only the half that can be is counted. */
                    if (how == coopdoor::kDoorSendActor && verdict == 0) ++g_doorReportNoHolder;
                    {
                        const int origin = (how == coopdoor::kDoorSendActor)
                                           ? coopdoor::kDoorOriginActor : coopdoor::kDoorOriginHolder;
                        if (net::SendDoorState(std::string(key), (int)st, (int)lk,
                                               (unsigned int)::InterlockedIncrement(&g_gen), origin, pos))   /* M7b slice 4 (C4): routed by the door's sector */
                        {
                            if (origin == coopdoor::kDoorOriginActor) ++g_doorActorReported;
                            else ++g_doorPublished;
                        }
                        else
                        {   /* not sent: an actor report is kept for a while, an adopt's republish until it is sent (coopdoor::DoorUnsentDecide) */
                            const int how = coopdoor::DoorUnsentDecide(origin, (int)rep);
                            if (how != coopdoor::kDoorUnsentDrop) DoorOutRetry(key, st, lk, rep, outTries, outFirstFail, how);
                        }
                    }
                }
            }
        }
    }

    /* ---- THE TICK'S DOOR RECORDS: one write per door the tick changed, from its final state and lock word, naming every fact the
       tick's changes moved (doorrec::DoorRecTickMerge).  A door changed again on a later tick writes again. ---- */
    {
        const std::vector<doorrec::DoorRecTickWrite> drw = doorrec::DoorRecTickMerge(drTick);
        for (size_t i = 0; i < drw.size(); ++i) DrWriteRow(RowByKey(drw[i].key.c_str()), drw[i].state, drw[i].lockWord, drw[i].moved);
    }

    /* ---- 2. APPLY.  Every door this game has that the holder has spoken about. ---- */
    if (EngineWritesBlocked()) { ++g_doorApplyBlocked; ::InterlockedExchange(&g_dirty, 1); return; }
    /* review-p8o M-3: THE TICK'S WHOLE RESOLVE BUDGET.  One key per tick may be looked up the long
       way; the loop below leaves the others pending rather than consuming them. */
    int resolvedThisTick = 0;
    /* P8o-c (recheck-p8o): THE BUDGET ROTATES.  The scan used to start at slot 0 every tick, so one
       key that a peer keeps re-reporting and that never resolves took the whole budget every tick and
       every higher slot stayed deferred for ever.  The scan now starts one past the slot that spent
       last tick's attempt, so every pending key gets its turn in at most kDoorHeldCap ticks. */
    static int s_heldCursor = 0;
    for (int k = 0; k < kDoorHeldCap; ++k)
    {
        const int i = (s_heldCursor + k) % kDoorHeldCap;
        if (g_held[i].used == 0) continue;
        /* P8n: a row whose holder state is still unknown is visited ONLY when it carries an actor
           report waiting to be adopted - which is the ordinary first event on a door the holder has
           never published about, and which the old gate would have left pending for ever. */
        if (coopdoor::DoorHeldVisited((long)g_held[i].state, (int)g_held[i].pendingActor) == 0) continue;
        {
            DoorRow* r = RowByKey(g_held[i].key);
            /* P8o (T236g): BEFORE GIVING UP ON THE NAME, ASK THE PARENT BUILDING.  A row is created by
               this game's own setDoorState detours, so a reloaded zone leaves the holder unable to
               name a door its peer keeps reporting - 24 reports dropped here and about 100 s of
               visible disagreement.  Asked only for a key carrying a PENDING ACTOR REPORT.
               ONE RESOLVE PER TICK (review-p8o M-3): the walk reads every listed building and, for a
               gate key, names each one, so a burst of unnameable keys must not multiply it.  The
               first key that needs it gets it; the rest KEEP their pending report - nothing is
               consumed and nothing is booked unnameable for them - and the tick is left dirty so a
               later one tries them.  The pending-report consume below is what bounds a key to one
               attempt per report, so no latch is needed (review-p8o L-1). */
            /* A STORED HOLDER WORD WHOSE ROW THE ACTIVE-ZONE CHECK DROPPED (reFind, DropRowKeepWord) is looked up the same way,
               once per drop, out of the same one-per-tick budget; a look-up deferred by the budget keeps its mark. */
            if (r == 0 && coopdoor::DoorHeldResolveDue((int)g_held[i].pendingActor, (int)g_held[i].reFind) != 0)
            {
                const int reFinding = (g_held[i].pendingActor == 0) ? 1 : 0;
                if (resolvedThisTick != 0)
                {
                    ++g_doorResolveDeferred;
                    ::InterlockedExchange(&g_dirty, 1);
                    continue;
                }
                resolvedThisTick = 1;
                s_heldCursor = (i + 1) % kDoorHeldCap;   /* P8o-c: next tick starts past this slot */
                const long hadReFind = ::InterlockedExchange(&g_held[i].reFind, 0);
                r = DoorResolveByKey(g_held[i].key);
                if (reFinding != 0 && hadReFind != 0)
                {
                    ++g_doorWordReFindAsked;
                    if (r != 0) ++g_doorWordReFound; else ++g_doorWordReFindMissed;
                    DoorWordLine(g_held[i].key, (int)g_held[i].state,
                                 r != 0 ? "its door was found again through its building"
                                        : "its door was not found among the loaded buildings - the word waits for the door to register");
                }
            }
            /* An entry with no holder word and no actor report has nothing to apply. */
            if (g_held[i].state < 0 && g_held[i].pendingActor == 0) continue;
            if (r == 0)
            {
                ++g_doorApplyUnresolved;
                /* P8n: AN ACTOR REPORT FOR A DOOR THIS GAME CANNOT NAME IS CONSUMED, NOT LEFT
                   PENDING - so `received` stays an exact sum of what happened to each report. */
                if (::InterlockedExchange(&g_held[i].pendingActor, 0) != 0) ++g_doorActorUnnameable;
                continue;
            }
            {
                /* THE THREE REASONS, AND EACH ONE IS REACHABLE.  A forced open from physics setup
                   beats everything (it is the F633 mechanism); otherwise a state the HOLDER published
                   has arrived since the last agreement and this game follows it; and a disagreement
                   with neither of those behind it is this game hearing about the door for the first
                   time.  A word laid from the door's world-server record (recWord) is the fourth, and a forced open
                   outranks it too.  P8n retired the old third arm ("a local writer moved a door this game does
                   not hold, and we put it back"): under the last-actor rule the applier never reverts
                   an engine writer, so that arm could no longer fire at all. */
                const int reason = (r->forcedOpen != 0) ? 2 : ((g_held[i].recWord != 0) ? 4 : ((r->holderWord != 0) ? 3 : 1));
                ApplyToRow(r, &g_held[i], reason);
            }
        }
    }
}

void ReportDoors()
{
    DoorWhoFlush(true);   /* T-1401: every held count first, so a report (and a bug report) carries them */
    {   /* T-1400 */
        char ds[80];
        doorsense::ReportPart(ds, sizeof ds, g_dsState, DoorSenseGone());   /* the gone characters the door step met and skipped */
        char ob[400];
        _snprintf(ob, 399, "[DOOR] REPORT owed keys: owedAdded=%lld owedFound=%lld owedRegistered=%lld owedDroppedOnLeave=%lld"
                  " owedForgotten=%lld owedWalks=%lld owedTorn=%lld owedAreasNow=%d unsureSkips=%lld unsureRequeued=%lld%s",
                  g_drOwedAdded, g_drOwedFound, g_drOwedRegistered, g_drOwedDroppedOnLeave, g_drOwedForgotten, g_drOwedWalks, g_drOwedTorn,
                  g_drOwed.Areas(), g_doorUnsureSkips, g_doorUnsureRequeued, ds);
        ob[399] = 0;
        DebugLog(ob);
    }
    {
        char wl[240];
        _snprintf(wl, 239, "[DOOR] REPORT log caps: changeLines[doors,full,held,summaries]=%u,%llu,%llu,%llu (each door's first 10 changes in full, then one count a minute)",
                  (unsigned int)g_doorWhoCap.rows.size(), g_doorWhoCap.full, g_doorWhoCap.held, g_doorWhoCap.summaries);
        wl[239] = 0;
        DebugLog(wl);
    }
    {
        char rb[1700];
        _snprintf(rb, 1699, "[DOORREC] report: written=%lld seeded=%lld laid=%lld ownShown=%lld recordNoDoor=%lld heldBeforeLay=%lld heldWritten=%lld"
                  " layWaited=%lld ownReseeded=%lld noChange=%lld notHolder=%lld keyClash=%lld sendFailed=%lld arrived=%lld arrivedOlder=%lld bad=%lld"
                  " confirmed=%lld refused=%lld undone=%lld rewrites=%lld removed=%lld goneQueued=%lld goneDropped=%lld goneWaiting=%u gone=%lld kindUnread=%lld playerWritten=%lld playerLaid=%lld pieceGone=%lld pieceGoneOffMain=%ld offLost=%ld kindByRecord=%lld goneRowSkip=%lld"
                  " brokenNoted=%lld healthNoted=%lld healthWrites=%lld healthLaid=%lld healthPaced=%lld appliedRecord=%lld linesSuppressed=%lld kept=%u"
                  " unheld[marked,stored,given,older,left,unanswered,noNeed,gone,now]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%u wordTaken=%lld",
                  g_drWritten, g_drSeeded, g_drLaidN, g_drOwnShown, g_drRecNoDoor, g_drHeld, g_drHeldWritten,
                  g_drLayWaited, g_drOwnReseeded, g_drNoChange, g_drNotHolder, g_drKeyClash, g_drSendFailed, g_drArrived, g_drArrivedOlder, g_drBad,
                  g_drConfirmed, g_drRefused, g_drUndone, g_drRewrites, g_drRemoved, g_drGoneQueued, g_drGoneDropped, (unsigned int)g_drGoneQ.size(), g_drGone, g_drKindUnread,
                  g_drPlayerWritten, g_drPlayerLaid, g_drPieceGone, (long)g_drPieceGoneOffMain, (long)g_drOffLost, g_drKindByRecord, g_drGoneRowSkip,
                  (long long)g_drBrokenNoted, g_drHealthNoted, g_drHealthWrites, g_drHealthLaid, g_drHealthPaced, g_doorAppliedRecord, g_drLinesSuppressed, (unsigned int)g_drec.size(),
                  g_drMarkMade, g_drMarkStored, g_drMarkGiven, g_drMarkOlder, g_drMarkLeft, g_drMarkUnanswered, g_drMarkNoNeed, g_drMarkGone, (unsigned int)g_drMark.size(), g_drWordTaken);
        rb[1699] = 0;
        DebugLog(rb);
    }
    {
        char lb[240];
        _snprintf(lb, 239, "[DOORREC] report writes lost with their link: lost=%lld sentAgain=%lld worldKept=%lld storedAfterAll=%lld noChange=%lld recordOverRecord=%lld",
                  g_drLost, g_drLostSent, g_drLostWorld, g_drLostStored, g_drLostNoChange, g_drRecOverRec);
        lb[239] = 0;
        DebugLog(lb);
    }
    {   /* T-1429 s4 */
        char sr[300];
        _snprintf(sr, 299, "[DOOR] REPORT record state (s4): stateApplied=%lld ordinaryStateApplied=%lld ordinaryStateWrites=%lld stateLinesSuppressed=%lld"
                  " statePaced=%lld stateHeldLive=%lld stateNotReal=%lld stateOwed[written,none,lost]=%lld,%lld,%lld",
                  g_drStateApplied, g_drOrdStateApplied, g_drOrdStateWrites, g_drStateLinesSuppressed, g_drStatePaced, g_drStateHeldLive, g_drStateNotReal,
                  g_drStateOwedWritten, g_drStateOwedNone, g_drStateOwedLost);
        sr[299] = 0;
        DebugLog(sr);
    }
    long long keyUnbuildable = 0, keyHashed = 0;
    ObjectKeyDoorCounts(&keyUnbuildable, &keyHashed);
    {
        char b[3584];   /* P8o + B12: resolve[...] and doorOutageQueue[...] both ride here; grown so no token can truncate the tail (F172) */
        _snprintf(b, 3583,
            "[DOOR] doors=%s hooks=%d/5 applier=%d doorPublished=%lld doorApplied=%lld"
            " applySpans[onArrival,reapplyAfterForcedOpen,appliedHolderWord]=%lld,%lld,%lld"
            " doorKeyUnbuildable=%lld keyBuilderRefusals=%lld keySidHashed=%lld"
            " seenChanges=%lld suppressedSameState=%lld selfWrite=%lld offThread=%lld readFault=%lld retUnreadable=%lld"
            " publish[notHolder,noLink]=%lld,%lld"
            " apply[noSetter,blocked,unresolved,ineffective,gaveUp,rowRecycled]=%lld,%lld,%lld,%lld,%lld,%lld"
            " overflow[rows,held,out]=%lld,%lld,%lld msgMalformed=%lld p060Suppressed=%lld"
            " droppedInactive=%lld activeVia[door,owner]=%lld,%lld zoneDeactivations=%lld purgeSweeps=%lld"
            " lastActor[reported,received,adopted,adoptedLocal,ignoredNotHolder,unnameable,superseded,kept,midSwingSkipped,rowUnusable]"
            "=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
            " churn[undone,gaveUpChurn,reArmed,worstUndone]=%lld,%lld,%lld,%ld worstChurnKey=%s"
            " holderWordRefusedOwnKey=%lld holderWordStored[loading,unanswerable]=%lld,%lld originUnknown=%lld"
            " report[retried,abandoned,suppressedAbandoned,noHolder,droppedTeardown]=%lld,%lld,%lld,%lld,%lld"
            " resolve[asked,found,missedNoBuilding,missedNoDoor,refusedChecks,gateMultiLeaf,recycledRow,deferred]"
            "=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
            " publishDroppedInactive=%lld firstSighting=%lld"
            " doorOutageQueue[queued,payloadRefused]=%lld,%lld"
            " seedAtPlace[queued,linkUp,failed]=%lld,%lld,%lld",
            g_on ? "on" : "off", g_hooked, g_setterOk,
            g_doorPublished, g_doorApplied,
            g_doorAppliedOnArrival, g_doorReapplyAfterForcedOpen, g_doorAppliedHolderWord,
            g_doorKeyUnbuildable, keyUnbuildable, keyHashed,
            g_doorSeenChanges, g_doorSuppressedSameState, g_doorSelfWrite, g_doorOffThread, g_doorReadFault, g_doorRetUnreadable,
            g_doorPublishNotHolder, g_doorPublishNoLink,
            g_doorApplyNoSetter, g_doorApplyBlocked, g_doorApplyUnresolved, g_doorApplyIneffective,
            g_doorGaveUp, g_doorRowRecycled,
            g_doorRowsOverflow, g_doorHeldOverflow, g_doorOutOverflow,
            g_doorMsgMalformed, g_doorLinesSuppressed,
            g_doorDroppedInactive, g_doorActiveViaDoor, g_doorActiveViaOwner,
            g_doorZoneDeactivations, g_doorPurgeSweeps,
            g_doorActorReported, g_doorActorReceived, g_doorAdopted, g_doorAdoptedLocal,
            g_doorActorIgnoredNotHolder, g_doorActorUnnameable, g_doorActorSuperseded,
            g_doorLastActorKept, g_doorMidSwingSkipped,
            g_doorActorRowUnusable,
            g_doorUndone, g_doorGaveUpChurn, g_doorChurnReArmed, g_doorWorstUndone,
            g_doorWorstKey[0] != 0 ? g_doorWorstKey : "none",
            g_doorHolderWordRefusedOwnKey,
            g_doorHolderWordStoredLoading, g_doorHolderWordStoredUnanswerable, g_doorOriginUnknown,
            g_doorReportRetried, g_doorReportAbandoned, g_doorReportSuppressedAbandoned,
            g_doorReportNoHolder, g_doorReportDroppedTeardown,
            g_doorResolveAsked, g_doorResolveFound, g_doorResolveMissedNoBuilding,
            g_doorResolveMissedNoDoor, g_doorResolveRefusedChecks, g_doorResolveGateMultiLeaf,
            g_doorResolveRecycledRow, g_doorResolveDeferred,
            g_doorPublishDroppedInactive, g_doorFirstSighting,
            g_doorQueuedNoNotebook, g_doorQueuePayloadRefused, g_drSeedAtPlace, g_drSeedAtPlaceUp, g_drSeedAtPlaceFail);
        b[3583] = 0;
        DebugLog(b);
    }
    {
        char t0[896];
        _snprintf(t0, 895, "[DOOR] reload[firstSightingKept,genForgotten,giveUpReArmed,heldEvicted]"
                  "=%lld,%lld,%lld,%lld loadWriteKept=%lld genRefused=%lld"
                  " word[storedNoRow,droppedWithRow,reFindAsked,reFound,reFindMissed,linesSuppressed]=%lld,%lld,%lld,%lld,%lld,%lld",
                  g_doorFirstSightingKept, g_doorGenForgotten,
                  g_doorGiveUpReArmed, g_doorHeldEvicted, g_doorLoadWriteKept, g_doorGenRefused,
                  g_doorWordStoredNoRow, g_doorWordDroppedWithRow, g_doorWordReFindAsked, g_doorWordReFound,
                  g_doorWordReFindMissed, g_doorWordLinesSuppressed);
        t0[895] = 0;
        DebugLog(t0);
    }
    {   /* T-160 */
        char t1[800];
        _snprintf(t1, 799, "[DOOR] swing[played,snapped,refused,landed,interrupted,overdue,frames,relockOurs,landReported]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                  " lock[applied,locks,unlocks,wantsCleared,lockedSet,ineffective,gaveUp,noLockObject,noCall,unseenLocal]=%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld"
                  " ownOnlyOpenRefused=%lld ownOnlyTaskEnded=%lld ownOnlyNoTask=%lld ownOnlyTask[again,done]=%lld,%lld"
                  " ownOnlyMaxPerDoor=%lld openAct[mine,other]=%lld,%lld ownOnlyLockPress=%lld",
                  g_doorPlayStarted, g_doorSnapped, g_doorPlayRefused, g_doorPlayLanded, g_doorPlayInterrupted,
                  g_doorPlayOverdue, g_doorPlayFrames, g_doorRelockOurs, g_doorPlayLandReported,
                  g_doorLockApplied, g_doorLockLocks, g_doorLockUnlocks, g_doorLockWantsCleared, g_doorLockSetLocked,
                  g_doorLockIneffective, g_doorLockGaveUp, g_doorLockNoLockObject, g_doorLockNoCall, g_doorLockUnseenLocal,
                  (long long)g_doorOwnOnlyRefused, (long long)g_doorOwnOnlyTaskEnded, (long long)g_doorOwnOnlyNoTask,
                  (long long)g_doorOwnOnlyTaskAgain, (long long)g_doorOwnOnlyTaskDone, (long long)g_doorOwnOnlyMaxPerDoor,
                  (long long)g_doorOpenActMine, (long long)g_doorOpenActOther, (long long)g_doorOwnOnlyLockPress);   /* T-1199, fold 1; fold 4 */
        t1[799] = 0;
        DebugLog(t1);
    }
    {   /* T-1082 */
        char uj[240];
        _snprintf(uj, 239, "[DOOR] unlockJob[unlocks,marked,noRow,notDoor,offMain]=%lld,%lld,%lld,%lld,%lld leverMark[marked,noRow]=%lld,%lld",
                  (long long)g_unlockJobUnlocks, (long long)g_unlockJobMarked, (long long)g_unlockJobNoRow, (long long)g_unlockJobNotDoor,
                  (long long)g_unlockJobOffMain, (long long)g_doorLeverMarked, (long long)g_doorLeverNoRow);
        uj[239] = 0;
        DebugLog(uj);
    }
    {   /* M7b slice 4 fold 1 (F8) */
        char f8[200];
        _snprintf(f8, 199, "[DOOR] reportRetry[retried,gaveUp,superseded,full]=%lld,%lld,%lld,%lld",
                  g_doorReportSendRetried, g_doorReportRetryGaveUp, g_doorReportRetrySuperseded, g_doorReportRetryFull);
        f8[199] = 0;
        DebugLog(f8);
    }
    {   /* P15 fold 1 */
        char f1[320];
        _snprintf(f1, 319, "[DOOR] ownerForget[rowsForgotten,ownerRouteRefused]=%lld,%lld (rows dropped before a setDestroyed flip on their"
                  " building; owner-route passes refused because the owner's door array no longer lists the door)",
                  g_doorRowsForgotten, g_doorOwnerRouteRefused);
        f1[319] = 0;
        DebugLog(f1);
    }
    DebugLog("[DOOR]   | doorOutageQueue[queued,payloadRefused] counts the HOLDER'S OWN"
             " state writes refused past the outage grace with no notebook. `queued` are in the outage"
             " journal beside the notebook's folder and are re-published with a FRESH generation at the next"
             " link-up (an old generation would be filtered out by the receiver); `payloadRefused` is a write"
             " the journal would not take, and is a door change LOST. SESSION-LINK DOOR MESSAGES ARE NEVER"
             " QUEUED: the actor report a non-holder sends the holder is not a durable write, reaches no"
             " notebook, and keeps flowing with or without one - suppressed it for one"
             " build and retired that arm. Both numbers read 0 by construction on every run before"
             " rather than by absence, because the verdict was collapsed before the drain saw it.");
    DebugLog("[DOOR]   |  doorApplied = onArrival + reapplyAfterForcedOpen + appliedHolderWord (SPANS inside it,"
             " not extra buckets).  doorKeyUnbuildable is the door road's own count at the detour and"
             " keyBuilderRefusals is items.cpp's count of the same events split by the builder's five reasons -"
             " they measure the SAME event from two sides and are expected to agree.  DOOR SYNC SHARES THE STATE AND NOT"
             " THE CAUSE: OPENING and CLOSING never go on the wire.  A holder's change to a settled door is PLAYED"
             " with the engine's own openDoor / closeDoor (swing[played], the engine's own swing and sound) and"
             " everything nobody watched move is SNAPPED (swing[snapped]): played + snapped = doorApplied.  The"
             " holder's LOCK WORD (locked + wantsToLock) is applied once the states agree, with the engine's own"
             " lockDoor / unlockDoor and the two direct writes the engine's own code makes (lock[...]), silently; a"
             " live lock word no detour saw is this game's own (unseenLocal).  DOOR SYNC IS STILL A COMPENSATION with a row in docs/parity-register.md, but"
             " THE RULE WAS REWRITTEN: the five AI task actions and the player's own click are let through locally"
             " and are NOT REVERTED BY THE APPLIER - the change is reported to the area holder, which adopts and"
             " republishes it (see the footer below).  The span that counted the old revert is retired and absent from the"
             " verdict line rather than printed as zero.");
    DebugLog("[DOOR]   |  NO CALL IS MADE THROUGH A STORED DOOR POINTER UNTIL THE ENGINE'S"
             " OWN ACTIVE-ZONE WALK STILL LISTS IT.  droppedInactive is rows dropped by that test - at the apply,"
             " at the publish, and in the sweep a ZoneMapContent::deactivate schedules - and each one is a door"
             " this game stops correcting until its next funnel call re-registers it, never a call through a"
             " pointer the engine has let go.  activeVia[door,owner] says WHICH pointer the walk listed and"
             " settles the question containers.md leaves open: door > 0 means a DoorStuff is itself walked;"
             " door = 0 with owner > 0 means only the parent building is, and the row is alive on that alone."
             " zoneDeactivations is the fan-out from items.cpp's ONE hook on ZoneMapContent::deactivate (two"
             " subscribers, not two detours) and purgeSweeps the main-thread sweeps they caused.  The walk is"
             " SHARED with the box road, list, memo and generation, so items' boxResolveWalks counts walks"
             " caused by either road.");
    DebugLog("[DOOR]   | A HOLDER NOW NAMES A DOOR ITS OWN ENGINE HAS NEVER MOVED."
             " A DoorRow is created by this game's setDoorState detours, so a holder whose zone had"
             " reloaded held no row for the key its peer kept reporting - 24 reports booked unnameable and"
             " dropped, about 100 s of visible disagreement.  An actor report for a key no row answers now"
             " resolves through the PARENT BUILDING: the SAME memoised loaded-buildings walk the liveness"
             " test uses, each building's door array (count at +0x1C0, elements at +0x1C8, stride 8, copied"
             " whole inside one SEH frame), and the key rebuilt FROM THE DOOR by the one builder the"
             " detours use, compared EXACTLY - there is no nearest-position fallback, because a swinging"
             " door never moves the field the key is built from.  THE WALK MAKES NO VIRTUAL CALL."
             " It reads a memo a worker's zone teardown can outdate, and SEH catches a fault but not a call"
             " through a garbage vtable slot - so the position comes from the +0x48 field through the key"
             " builder's POD mode and the gate test is read off the KEY, never asked of the object.  Its"
             " key builds are UNCOUNTED, so doorKeyUnbuildable and the builder's refusal split still count"
             " real doors at the detours.  IDENTITY: resolve.asked = found + missedNoBuilding +"
             " missedNoDoor + refusedChecks.  missedNoBuilding is the walk listing no building at all, or"
             " no gateway building whose own key matched a gate key; missedNoDoor is buildings read and no"
             " door of theirs rebuilding this key, i.e. the door is not loaded here; refusedChecks is a"
             " candidate refused by DoorPlausible, by a state outside 0..3 or by the parent round trip - or"
             " a row that could not be seated, which overflow.rows counts on its own - with nothing"
             " matched.  THREE SIDE COUNTS, none of them in the identity: gateMultiLeaf is inside found,"
             " because every leaf of one gateway shares ONE key, so a two-leaf gateway can only ever be"
             " answered doors[0] and that answer is ambiguous; recycledRow is inside found too - RowFor"
             " matched an existing row by POINTER whose key was the door that used to live at that address,"
             " and it was dropped and remade under this key; deferred is a key that needed the walk on a"
             " tick that had already spent it (ONE resolve per tick) and that KEPT its pending report for a"
             " later tick, so asked was never incremented for it.  LASTACTOR.UNNAMEABLE HAS THREE BOOKING"
             " SITES and is not an identity with the resolve misses: the row was no longer in the active"
             " zone walk, the row's key no longer rebuilds, or the resolve above could not name the key."
             " This names the door; it does not change the adopt rule - a named door whose area verdict is"
             " not ours still books ignoredNotHolder.");
    DebugLog("[DOOR]   | DOOR STATE FOLLOWS THE LAST ACTOR AND THE AREA HOLDER SERIALISES CONFLICTS."
             " An ENGINE-originated change on either game is NOT REVERTED BY THE APPLIER; a later holder word or"
             " an adopted report may supersede it - CONVERGENT, NOT FROZEN (two deliberate"
             " paths do supersede an engine change - the applier's holder arm clears localWrite when the holder"
             " publishes, and the holder consumes a pending actor report before it reads the live state)."
             " On a game that does not hold the"
             " door it is SENT to the holder (lastActor.reported), the holder ADOPTS it (lastActor.adopted),"
             " applies it and republishes, and everyone converges on the last actor.  lastActor.kept is the"
             " applier declining to revert - it is the number that read 2652 as doorRevertedNotHolder,"
             " and THAT SPAN IS RETIRED FROM THIS LINE rather than printed as zero; its slot is"
             " appliedHolderWord.  IDENTITIES: doorApplied = onArrival + reapplyAfterForcedOpen +"
             " appliedHolderWord, WITH A HOLDER'S ADOPTION COUNTED AS appliedHolderWord (the adopt"
             " IS the holder's word for that door); received = adopted + ignoredNotHolder + unnameable +"
             " superseded + rowUnusable, and rowUnusable is the bucket for a report resolved without"
             " adoption because this game's row for the door could not be used at all.  churn.reArmed follows the"
             " ruling: a row given up on churn is re-armed by thirty seconds of continuous agreement, so no door"
             " is dead for the run.  holderWordRefusedOwnKey counts this: a HOLDER publish for a door THIS game"
             " holds is refused, which is what removes the both-games-hold mutual revert; report.noHolder is the"
             " half of the neither-holds case this game can see (its own picture named nobody).  originUnknown is"
             " a DOOR_STATE whose trailing origin byte was neither 0 nor 1 - IGNORED whole rather than taken as"
             " the holder's word. report.retried/abandoned is the actor report's own recurrence: it is"
             " re-queued every 2 s until the holder's word lands and dropped after 15 s. publishDroppedInactive is"
             " a SPAN inside droppedInactive (the other two sites are the apply and the sweep); worstUndone is"
             " the largest per-key undone total and worstChurnKey names that door.  A door mid-swing (2 OPENING"
             " or 3 CLOSING) is LEFT ALONE and counted as midSwingSkipped - the holder's state is only ever 0"
             " or 1, so comparing it against an animating door is what made every revert read was=2 now=0."
             " churn.undone counts corrections a NON-self writer reversed before the next agreement, and 3 of"
             " them inside 5 s stops this game correcting that row (gaveUpChurn, logged once by key).  The "
             "budget is now 20 lines PER KEY, so one runaway door cannot blind the log for every other door.");
    DebugLog("[DOOR]   |  AN ABANDONED REPORT STAYS ABANDONED UNTIL THE DOOR AGREES."
             " report.abandoned used to clear the pending flag and leave nothing on the row, so the next dirty"
             " tick opened a fresh 15 s episode and the documented bound held for one episode only.  A per-row"
             " latch now suppresses every later report verdict until the terminal-state compare AGREES - counted"
             " as report.suppressedAbandoned - and a disagreement after an agreement gets the full bound again."
             " report.droppedTeardown is reports still pending when a world was torn down, which the memset used"
             " to swallow.  holderWordRefusedOwnKey is now earned ONLY by a SETTLED area picture: the verdict the"
             " refusal reads answers MINE for a LOADING picture by design (a game must act on its own world while"
             " it loads), so before the first area map arrived this game refused EVERY holder publish - those are"
             " holderWordStored.loading now, stored exactly as before, and holderWordStored.unanswerable is the"
             " arm where the question could not be asked at all.  A REFUSED message no longer consumes the"
             " sender's generation, so the holder's next publish is not filtered out by the ordering test - a"
             " refusal that ate the sequence number was a refusal that never ended.  The churn re-arm clock is"
             " read by a sweep at most once a SECOND while some row is given up, instead of holding the tick"
             " dirty (and therefore running the whole 256-slot tick every frame) for thirty seconds.");
    /* ---- P8n: THE PER-KEY STATE DUMP.  build/read-door-churn.md had to reconstruct per-key state from
       a truncated line stream and could not bracket the event; one line per row at report time settles
       in one readout what that read needed 400 log lines and arithmetic to guess at. ---- */
    DebugLog("[DOOR]   |  per-key state follows.  now = the last state the detours saw (the funnel sees every"
             " write, so it is the live value and no engine call is made at report time); src = who last moved"
             " it HERE - self this game's own world at first sighting, actor an engine writer here, holder our"
             " applier writing the area holder's answer; t = SECONDS.TENTHS since that change; applies = engine writes"
             " this game made on this door; undone = corrections a local writer reversed; held = the holder"
             " state this game is holding it to, -1 = nothing heard; ret = the last non-self writer's return"
             " address, which is what names WHO moved it.");
    {
        int i;
        int shown = 0;
        const unsigned long nowMs = GetCurrentTickMs();
        for (i = 0; i < kDoorRows; ++i)
        {
            if (g_rows[i].door == 0 || g_rows[i].ready == 0) continue;
            {
                const DoorHeldRow* h = HeldFor(g_rows[i].key, 0);
                const unsigned long dt = nowMs - (unsigned long)(long)g_rows[i].lastChangeMs;
                const long srcv = g_rows[i].src;
                char sb[352];
                ++shown;
                _snprintf(sb, 351,
                    "[DOOR] state key=%s now=%ld src=%s t=%lu.%lu applies=%ld undone=%ld held=%ld"
                    " gaveUp=%ld,%ld ret=0x%lX",
                    g_rows[i].key, (long)g_rows[i].state,
                    srcv == 1 ? "holder" : (srcv == 2 ? "actor" : "self"),
                    (unsigned long)(dt / 1000u), (unsigned long)((dt % 1000u) / 100u),
                    (long)g_rows[i].applies, (long)g_rows[i].undoneTotal,
                    h != 0 ? (long)h->state : (long)-1,
                    (long)g_rows[i].gaveUp, (long)g_rows[i].gaveUpChurn,
                    (unsigned long)(long)g_rows[i].lastRet);
                sb[351] = 0;
                DebugLog(sb);
            }
        }
        {
            char cb[160];
            _snprintf(cb, 159, "[DOOR] state rows=%d of %d", shown, kDoorRows);
            cb[159] = 0;
            DebugLog(cb);
        }
    }
}

/* PROBE P068 (B1): a door's state and open amount for `nearlist`, through the same guarded read the door road uses. */
int DoorOpenStatePod(void* door, int* state, int* openTenths)
{
    int lk = 0, wants = 0, broken = 0;
    return DoorReadPod(door, state, openTenths, &lk, &wants, &broken);
}

/* ============ T-160: TEST LEVER `doortest` (TEST-ONLY) ============
   doortest open|close|lock <nearest|last|key>  - this game moves one door the way its own world would: open / close
       through the engine's DoorStuff::openDoor / closeDoor (the calls a character's open uses), lock through
       DoorStuff::lockButton (the player's lock press - it flips the lock).  Not inside the applier's bracket, so the
       detours see an ordinary change and the door road shares it exactly as it shares a character's.
   doortest npclock <nearest|last|key>  - what the NPC lock action 0x337630 does: closeDoor, then DoorLock::locked = 1
       written directly (wantsToLock untouched) - a lock no detour sees.  Its Character_Lock sound is not played.
   doortest show <nearest|next|last|key|held>  - a read: the door's state, open amount and lock word; `held` lists
       every holder word this game has received, beside the live state of its door here.
   doortest break <target>  - the engine's door hit (DoorStuff vt+0x1F0, 0x29D650 - what the bash-door step calls) through the door's
       vtable, so detour_doorHit runs it and notices the broken flag it flips, until the door reads broken (at most kDoorTestHitCalls).
   doortest mend <target>  - the engine's repair step (addConstructionProgress, vt+0x230, 0x558B10 - setBroken(0) once health is above
       0) through the vtable, so detour_progress runs it and notices the flip, until the door reads mended (at most kDoorTestMendCalls).
       Neither writes the record: the mod's own noticing does, on the next door tick. Both are refused where that noticing would not
       write it once (coopdoor::DoorTestRecRefusal) and on a building found by distance beyond kDoorTestNearMax.
   `gate` = the door of the gate nearest the watched player (kDoorTestNearMax); open / close on it is an NPC's use of the gate.
   `nearest` = a door of the building nearest the watched player that has one (zones.cpp NearestBuildingWhere); `next`
   = the same, skipping the building of the door the previous doortest named; `last` = the door the previous doortest
   named, found again by its key in this game's active zones (as a key target is), never by a stored pointer.  MAIN
   THREAD, behind EngineWritesBlocked(). */
namespace {
char  g_testKey[kDoorKeyCap] = { 0 };
void* g_testSkipBuilding = 0;   /* `next`: set only for the length of its NearestBuildingWhere call */
/* The building's first door that is a plausible DoorStuff naming this building as its parent, or 0. */
void* DoorTestFirstDoor(void* building)
{
    void* elems[8];
    int cnt = 0, raw = 0, k;
    if (DoorArrayPod(building, elems, 8, &cnt, &raw) == 0) return 0;
    for (k = 0; k < cnt; ++k)
    {
        void* parent = 0;
        int s = 0, d = 0, l = 0, w = 0, b = 0;
        if (DoorPlausible(elems[k]) == 0) continue;
        if (DoorParentPod(elems[k], &parent) == 0 || parent != building) continue;
        if (DoorReadPod(elems[k], &s, &d, &l, &w, &b) == 0) continue;
        return elems[k];
    }
    return 0;
}
int DoorTestHasDoor(void* building) { return (DoorTestFirstDoor(building) != 0) ? 1 : 0; }
int DoorTestHasOtherDoor(void* building) { return (building != g_testSkipBuilding && DoorTestHasDoor(building) != 0) ? 1 : 0; }
/* a building whose first door is a gate's (isGate through the door answers about its gateway) */
int DoorTestHasGate(void* building)
{
    void* d = DoorTestFirstDoor(building);
    return (d != 0 && DoorGatePod(d) != 0) ? 1 : 0;
}
const double kDoorTestNearMax = 3000.0;    /* world units: a building found by distance for break / mend / gate is at most this far from the watched player */
const int kDoorTestHitCalls = 200;         /* break: the engine's hit is called until the door reads broken, at most this many times */
const int kDoorTestMendCalls = 300;        /* mend: the engine's repair step is called until the door reads mended, at most this many times */
const float kDoorTestHitCut = 100.0f, kDoorTestHitBlunt = 100.0f;   /* each hit's cut and blunt (the engine weighs and clamps them) */
const float kDoorTestRepairAmount = 10.0f;   /* each repair step's amount (the engine scales it by the door's repair rate) */
const size_t kVtDoorHit = 0x1F0, kVtDoorRepair = 0x230;
struct DoorTestDamage { float f0, f4, f8, fC; unsigned long long q10, q18; };   /* the hit's damage: cut +0, blunt +4, the rest zero (build.cpp BdHitDamage) */
typedef unsigned long long (*DoorTestHitFn)(void* t, unsigned long long one, void* dmg, void* attacker, unsigned long long five, unsigned long long six);
typedef void (*DoorTestRepairFn)(void* b, float amount);
/* POD ONLY (C2712): the routine the door's vtable slot at off reaches, 0 = unreadable. The game's vtable slots hold short
   jump stubs (E9 rel32), so the stubs are followed - at most 4 - until the address equals target (the hooked routine, whose own
   first bytes are the hook's jump and must not be followed) or the bytes are not a jump. */
unsigned long long DoorTestSlotPod(void* door, size_t off, unsigned long long target)
{
    __try
    {
        unsigned long long a = (unsigned long long)(uintptr_t)((*(void***)door)[off / 8]);
        for (int i = 0; i < 4 && a != 0 && a != target; ++i)
        {
            const unsigned char* p = (const unsigned char*)(uintptr_t)a;
            if (p[0] != 0xE9) break;
            a = a + 5 + (unsigned long long)(long long)*(const int*)(p + 1);
        }
        return a;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* one engine hit as the bash-door step makes it: (door, 1, &damage, attacker 0, 0, 1). POD ONLY */
int DoorTestHitPod(void* door)
{
    __try
    {
        DoorTestDamage d;
        std::memset(&d, 0, sizeof d);
        d.f0 = kDoorTestHitCut;
        d.f4 = kDoorTestHitBlunt;
        ((DoorTestHitFn)((*(void***)door)[kVtDoorHit / 8]))(door, 1ULL, &d, 0, 0ULL, 1ULL);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* one engine repair step on the door. POD ONLY */
int DoorTestRepairPod(void* door)
{
    __try { ((DoorTestRepairFn)((*(void***)door)[kVtDoorRepair / 8]))(door, kDoorTestRepairAmount); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* MAIN THREAD: `doortest break|mend` on one door - refused where the mod's own noticing would not write its record once; else the engine
   routine is called until the broken flag flips. The record write is left to the noticing and the next door tick. */
std::string DoorTestBreakMend(int opc, void* door, const std::string& key, double dist)
{
    const int isBreak = (opc == coopdoor::kDoorTestOpBreak) ? 1 : 0;
    const std::string opw = (isBreak != 0) ? "break" : "mend";
    unsigned long long hitRva = 0, repRva = 0;
    BuildDoorEngineRoads(&hitRva, &repRva);
    const unsigned long long want = (isBreak != 0) ? hitRva : repRva;
    const size_t off = (isBreak != 0) ? kVtDoorHit : kVtDoorRepair;
    const unsigned long long slot = (want != 0 && g_base != 0) ? DoorTestSlotPod(door, off, (unsigned long long)g_base + want) : 0;
    const int roadReady = (want != 0 && g_base != 0 && slot == (unsigned long long)g_base + want) ? 1 : 0;
    float h0 = 0.0f, mx = 0.0f;
    int b0 = 0, hl = 0, lv = 0, lb = 0;
    if (DoorsRecReadPod(door, &h0, &mx, &b0, &hl, &lv, &lb) == 0) return "error doortest " + opw + ": the door's health and broken flag did not read";
    DoorRow* r = RowByDoor(door);
    const int player = (r != 0 && DrRecKind(r, 0) != 0) ? 1 : 0;   /* a player's piece's broken flag is its piece record's (or unreadable) */
    const int hold = DrHoldOfKey(key.c_str());
    const int laid = (r != 0 && r->recLaid != 0) ? 1 : 0;
    const int gate = DoorKeyIsGate(key.c_str());
    char dw[32];
    if (dist >= 0.0) _snprintf(dw, 31, "%.0f", dist); else _snprintf(dw, 31, "-");
    dw[31] = 0;
    const int why = coopdoor::DoorTestRecRefusal(opc, (r != 0) ? 1 : 0, player, roadReady, b0, hold, laid);
    char o[700];
    if (why != coopdoor::kDoorTestRecOk)
    {
        _snprintf(o, 699, "[DOORTEST] TEST LEVER %s REFUSED key=%s gate=%d dist=%s broken=%d hold=%d laid=%d: %s", opw.c_str(), key.c_str(), gate, dw,
                  b0, hold, laid, coopdoor::DoorTestRecWhy(why));
        o[699] = 0;
        DebugLog(o);
        return "error " + std::string(o);
    }
    const long long noted0 = g_drBrokenNoted;
    const int limit = (isBreak != 0) ? kDoorTestHitCalls : kDoorTestMendCalls;
    int calls = 0, fault = 0, b1 = b0;
    float h1 = h0;
    while (calls < limit && ((isBreak != 0) ? (b1 == 0) : (b1 != 0)))
    {
        if (((isBreak != 0) ? DoorTestHitPod(door) : DoorTestRepairPod(door)) == 0) { fault = 1; break; }
        ++calls;
        if (DoorsRecReadPod(door, &h1, &mx, &b1, &hl, &lv, &lb) == 0) { fault = 1; break; }
    }
    const int flipped = ((b1 != 0) != (b0 != 0)) ? 1 : 0;
    const char* res = (fault != 0) ? "FAULTED" : (flipped != 0 ? "CALLED" : "NOT DONE");
    _snprintf(o, 699, "[DOORTEST] TEST LEVER %s %s key=%s gate=%d dist=%s: the engine's %s (vt+0x%X -> 0x%llX) called %d time(s)%s - health %.2f -> %.2f of %.2f,"
              " broken %d -> %d; brokenNoted +%lld (the next door tick writes its record: [DOORREC] written ... changed:)",
              opw.c_str(), res, key.c_str(), gate, dw, (isBreak != 0) ? "door hit" : "repair step", (unsigned)off, want, calls,
              (flipped == 0 && fault == 0) ? " and the flag did not flip" : "", (double)h0, (double)h1, (double)mx, b0, b1, g_drBrokenNoted - noted0);
    o[699] = 0;
    DebugLog(o);
    return std::string((fault == 0 && flipped != 0) ? "ok " : "error ") + o;
}
/* The live row of a key in this game's active zones: the row the funnel made, or the parent-building walk's
   (DoorResolveByKey); 0 when neither names it or its zone is no longer active. */
DoorRow* DoorTestRowByKey(const char* key)
{
    DoorRow* r = RowByKey(key);
    if (r == 0) r = DoorResolveByKey(key);
    if (r == 0 || DoorRowStillActive(r) == 0) return 0;
    return r;
}
void DoorTestPressLockPod(void* door)
{
    __try { g_lockButton(door, 0); }
    __except (EXCEPTION_EXECUTE_HANDLER) { }
}
std::string DoorTestLine(const char* what, void* door, const char* key)
{
    int s = 0, d = 0, l = 0, w = 0, b = 0;
    char o[320];
    if (DoorReadPod(door, &s, &d, &l, &w, &b) == 0) return std::string("error doortest: the door read faulted");
    _snprintf(o, 319, "%s key=%s state=%d doa=%d lockWord=%d (locked=%d wants=%d) broken=%d hold=%s",
              what, key, s, d, coopdoor::DoorLockWord(l, w), l, w, b, HoldWord(door, 1));
    o[319] = 0;
    return std::string(o);
}
} // namespace

#ifdef SW_DEV_BUILD
/* `doortest gone [uid]` (DEV lever): a character that left the world put in a bashing NPC's sensing list on purpose, so that the door
   step's guard (DoorSenseInstall) is seen skipping it. The bashing NPC: <uid>, else this game's own loaded NPCs whose running task is the
   bash-door task, in the world's order. Its sensing list, read as the door helper reads it (doorsense::kSenseObjVt / kSenseBeginOff /
   kSenseEndOff: the character's vt+0x68 object, a vector of 40-byte hands, begin +0x68 / end +0x70 - 1.0.65 0x33D669..0x33D6B6), is copied, each 40-byte hand entry resolved through Hand_asCharacter, and the first entry that is no player's, not the
   basher and run by this game (doorsense::GonePick) is removed through ModRemovalNote + DestroyLocalObject (the game's destroy). The list
   keeps that entry until the sensing pass (0x859A00, first in the AI's periodic step 0x510820) rebuilds it from the world, so the door
   steps in between meet it. One line; one more line kGoneCheckMs later with the count again (DoorTestGoneTick). MAIN THREAD, behind
   EngineWritesBlocked(). */
const size_t kGoneEntryLen = doorsense::kEntryLen;   /* one entry: the hand's vtable and five words, the distance, a byte (decomp_8591a0) */
typedef void* (*GoneSenseObjFn)(void* self);
const size_t kGoneBodyOff = 0x648, kGoneTaskOff = 0x68;   /* Character -> CharBody -> the running task (clothing.cpp kToolCharBodyOff / kToolCurTaskOff) */
const int kGoneMaxEntries = 64;
const unsigned long kGoneCheckMs = 2000;
int g_goneArmed = 0;
unsigned long g_goneAt = 0;
unsigned int g_goneUid = 0;
long g_goneFrame = 0;
long long g_goneBefore = 0;
/* the list's entries copied into buf (at most cap); *total = the list's own count. The door helper's own road: the character's vt+0x68
   (it returns the sensing object), then the vector at +0x68 (begin) / +0x70 (end), 40 bytes an entry. 1 read; 0 no sensing object
   (*total -1) or begin / end that are not whole entries (*total -2); -1 a fault */
int GoneListPod(const void* c, unsigned char* buf, int cap, int* n, int* total)
{
    *n = 0; *total = 0;
    __try
    {
        void* const* vt = *(void* const* const*)c;
        if (vt == 0) { *total = -1; return 0; }
        const char* so = (const char*)((GoneSenseObjFn)vt[doorsense::kSenseObjVt / sizeof(void*)])((void*)c);
        if (so == 0) { *total = -1; return 0; }
        const unsigned long long beg = *(const unsigned long long*)(so + doorsense::kSenseBeginOff);
        const unsigned long long end = *(const unsigned long long*)(so + doorsense::kSenseEndOff);
        int cnt = 0;
        if (doorsense::SenseListCount(beg, end, &cnt) == 0) { *total = -2; return 0; }
        *total = cnt;
        const int k = cnt < cap ? cnt : cap;
        if (k > 0) std::memcpy(buf, (const void*)(uintptr_t)beg, (size_t)k * kGoneEntryLen);
        *n = k;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void* GoneHandCharPod(const void* hand)
{
    if (kUjHandCharRva == 0 || g_base == 0) return 0;
    __try { return ((UjHandFn)(g_base + (uintptr_t)kUjHandCharRva))(hand); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void* GoneTaskPod(const void* c)
{
    __try { const char* body = *(const char* const*)((const char*)c + kGoneBodyOff); return body != 0 ? *(void* const*)(body + kGoneTaskOff) : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void* GoneFactionPod(const void* c)
{
    __try { return *(void* const*)((const char*)c + gamelayout::RootObjectBase_owner); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void GoneNamePod(const void* c, char* out, int cap)
{
    out[0] = 0;
    __try
    {
        const std::string* s = (const std::string*)((const char*)c + gamelayout::RootObjectBase_shownName);
        const size_t n = s->size();
        if (n < (size_t)cap) { std::memcpy(out, s->c_str(), n); out[n] = 0; }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; }
}
int GoneIsBasher(void* c)
{
    void* t = GoneTaskPod(c);
    if (t == 0 || DoorPlausible(t) == 0) return 0;
    const unsigned int vt = PolicyVtableRvaPod(t);
    char cls[96];
    cls[0] = 0;
    if (vt == 0 || PolicyClassNamePod(vt, cls, (int)sizeof cls) == 0) return 0;
    return doorsense::IsBashTaskClass(cls);
}
int GonePlayerSide(void* c)
{
    void* f = GoneFactionPod(c);
    if (f == 0 || DoorPlausible(f) == 0) return 0;
    return (PolicyTeammateSlot(f) >= 0 || IsStandInFaction((::Faction*)f) || IsPlayerFaction((::Faction*)f)) ? 1 : 0;
}
void GoneCheckOut(const char* when)
{
    if (g_goneArmed == 0) return;
    g_goneArmed = 0;
    const long long now = DoorSenseGone();
    char b[240];
    _snprintf(b, 239, "[DOORTEST] gone check (%s): removed uid=%u %.1f s ago (frame %ld, now %ld) senseGoneSkipped before=%lld now=%lld (+%lld)",
              when, g_goneUid, (double)(unsigned long)(GetCurrentTickMs() - g_goneAt) / 1000.0, g_goneFrame, MainFrameCount(), g_goneBefore, now, now - g_goneBefore);
    b[239] = 0;
    DebugLog(b);
}
/* MAIN THREAD, every door tick: the armed check's line once kGoneCheckMs have passed */
void GoneArmTick();
void DoorTestGoneTick()
{
    if (g_goneArmed != 0 && (unsigned long)(GetCurrentTickMs() - g_goneAt) >= kGoneCheckMs) GoneCheckOut("due");
    GoneArmTick();   /* `doortest gone arm` */
}
/* the removal itself, on one basher: its list copied and resolved, GonePick's entry removed. 1 removed (*marker = the removed entry's
   hand bytes, *line the [DOORTEST] gone line), 0 not removed (*why says why; *line set when the destroy refused), -1 the list unread */
int GoneRemoveFrom(void* b, const char* tag, long frame, long long before, unsigned char* marker, unsigned int* removedUid, std::string* line, std::string* why)
{
    static unsigned char buf[kGoneMaxEntries * kGoneEntryLen];
    int n = 0, total = 0;
    const int lr = GoneListPod(b, buf, kGoneMaxEntries, &n, &total);
    if (lr != 1)
    {
        *why = lr < 0 ? std::string("a bashing NPC's sensing list read faulted")
             : (total == -1 ? std::string("a bashing NPC has no sensing object (its vt+0x68 answered 0)") : std::string("a bashing NPC's sensing list's begin / end are not whole 40-byte entries"));
        return -1;
    }
    doorsense::GoneEntry e[kGoneMaxEntries];
    void* who[kGoneMaxEntries];
    unsigned int uids[kGoneMaxEntries];
    for (int i = 0; i < n; ++i)
    {
        who[i] = GoneHandCharPod(buf + (size_t)i * kGoneEntryLen);
        e[i].resolved = (who[i] != 0 && DoorPlausible(who[i]) != 0) ? 1 : 0;
        e[i].basher = (who[i] == b) ? 1 : 0;
        e[i].player = e[i].resolved != 0 ? GonePlayerSide(who[i]) : 0;
        uids[i] = e[i].resolved != 0 ? FindSpawnedUid(who[i]) : 0;
        e[i].mine = (uids[i] != 0 && net::IsUidMine(uids[i])) ? 1 : 0;
    }
    int pick = -1;
    if (doorsense::GonePick(1, e, n, &pick) != doorsense::kGoneRemove)
    {
        int res = 0, pl = 0, ba = 0, mi = 0;
        for (int i = 0; i < n; ++i) { res += e[i].resolved; pl += e[i].player; ba += e[i].basher; mi += (e[i].resolved != 0 && e[i].mine != 0) ? 1 : 0; }
        char w[200];
        _snprintf(w, 199, "no entry of a bashing NPC's sensing list is a non-player character run by this game (count %d, read %d: resolved %d, players %d, the basher %d, this game's %d)", total, n, res, pl, ba, mi);
        w[199] = 0;
        *why = w;
        return 0;
    }
    char bn[64], rn[64];
    GoneNamePod(b, bn, (int)sizeof bn);
    GoneNamePod(who[pick], rn, (int)sizeof rn);
    const unsigned int bu = FindSpawnedUid(b);
    std::memcpy(marker, buf + (size_t)pick * kGoneEntryLen + doorsense::kHandOff, doorsense::kHandLen);
    *removedUid = uids[pick];
    GoneCheckOut("replaced");   /* a check still armed is written now, before this removal re-arms it */
    coop::ModRemovalNote(who[pick]);
    const bool removed = coop::DestroyLocalObject(who[pick]);
    char l[440];
    _snprintf(l, 439, "[DOORTEST] gone%s: basher uid=%u '%s' list=%d (read %d) entry %d uid=%u '%s' %s frame=%ld senseGoneSkipped before=%lld",
              tag, bu, bn, total, n, pick, uids[pick], rn, removed ? "removed through the game's destroy" : "NOT removed (the destroy refused)", frame, before);
    l[439] = 0;
    DebugLog(l);
    *line = l;
    if (removed) { g_goneArmed = 1; g_goneAt = GetCurrentTickMs(); g_goneUid = uids[pick]; g_goneFrame = frame; g_goneBefore = before; return 1; }
    *why = "the destroy refused";
    return 0;
}
/* `doortest gone arm <seconds> [count]`: armed, the door-hit hook notes the uid of an NPC of this game that hits a door (any thread); the
   door tick (main thread) takes it as the basher when it is on the bash-door task and removes from its list as `doortest gone` does,
   then again each time the removed entry has left its list (the sensing pass rebuilt it), up to count; disarmed on count or time. */
int g_armOn = 0, g_armDone = 0, g_armCount = 0;
unsigned long g_armAt = 0, g_armLimitMs = 0;
unsigned int g_armBasher = 0;
unsigned char g_armMarker[doorsense::kHandLen];
volatile LONG g_armHitUid = 0;   /* written by the hit hook (any thread), taken by the tick */
volatile LONG64 g_armHitsSeen = 0, g_armHitsNoted = 0;   /* hits the hook met while armed / noted (an NPC run by this game) */
long long g_armTakes = 0, g_armNotBasher = 0, g_armNoEntry = 0, g_armRefusedLines = 0;
unsigned long g_armRefusedLineAt = 0;
void DoorTestGoneNoteHit(void* attacker)
{
    if (g_armOn == 0) return;
    ::InterlockedIncrement64(&g_armHitsSeen);
    if (attacker == 0 || g_armHitUid != 0) return;
    const unsigned int u = FindSpawnedUid(attacker);   /* lock-free, any thread */
    if (u != 0 && net::IsUidMineAnyThread(u) && ::InterlockedCompareExchange(&g_armHitUid, (LONG)u, 0) == 0) ::InterlockedIncrement64(&g_armHitsNoted);
}
/* this game's own NPCs on the bash-door task (first: first, when it is one), at most 16. MAIN THREAD. */
void GoneBashers(void* first, std::vector<void*>* out)
{
    if (first != 0 && DoorPlausible(first) != 0 && GonePlayerSide(first) == 0 && GoneIsBasher(first) != 0) out->push_back(first);
    if (coop::GameWorldPtr() == 0) return;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end() && out->size() < 16; ++it)
    {
        void* ch = (void*)*it;
        if (ch == first || DoorPlausible(ch) == 0) continue;
        const unsigned int u = FindSpawnedUid(ch);
        if (u == 0 || !net::IsUidMine(u) || GonePlayerSide(ch) != 0) continue;
        if (GoneIsBasher(ch) != 0) out->push_back(ch);
    }
}
void GoneArmOff(const char* why)
{
    char b[320];
    _snprintf(b, 319, "[DOORTEST] gone arm: disarmed - %s (%d of %d removals, %.1f s armed) hits[seen,noted]=%lld,%lld takes=%lld notBasher=%lld noEntry=%lld senseGoneSkipped=%lld",
              why, g_armDone, g_armCount, (double)(unsigned long)(GetCurrentTickMs() - g_armAt) / 1000.0, (long long)g_armHitsSeen, (long long)g_armHitsNoted,
              g_armTakes, g_armNotBasher, g_armNoEntry, DoorSenseGone());
    b[319] = 0;
    DebugLog(b);
    g_armOn = 0; g_armBasher = 0;
    ::InterlockedExchange(&g_armHitUid, 0);
}
/* MAIN THREAD, every door tick while armed */
void GoneArmTick()
{
    if (g_armOn == 0) return;
    if (EngineWritesBlocked()) return;
    const unsigned long el = (unsigned long)(GetCurrentTickMs() - g_armAt);
    ::Character* bc = g_armBasher != 0 ? FindSpawned(g_armBasher) : 0;
    const int live = (bc != 0 && DoorPlausible(bc) != 0 && GoneIsBasher((void*)bc) != 0) ? 1 : 0;
    int inList = 0;
    if (live != 0)
    {
        static unsigned char lb[kGoneMaxEntries * kGoneEntryLen];
        int n = 0, total = 0;
        inList = (GoneListPod((void*)bc, lb, kGoneMaxEntries, &n, &total) == 1) ? doorsense::MarkerInList(lb, n, g_armMarker) : 1;   /* unread: wait */
    }
    const LONG hit = g_armHitUid;
    const int step = doorsense::ArmStep(1, el, g_armLimitMs, g_armDone, g_armCount, g_armBasher != 0 ? 1 : 0, live, inList, hit != 0 ? 1 : 0);
    if (step == doorsense::kArmDisarmCount) { GoneArmOff("count reached"); return; }
    if (step == doorsense::kArmDisarmTime) { GoneArmOff("time up"); return; }
    if (step == doorsense::kArmDropBasher) { g_armBasher = 0; return; }   /* it left the bash: the next hit names a basher */
    if (step != doorsense::kArmRemove) return;
    /* the held basher's list was rebuilt: it again; a noted hit: the hitter first, then every other basher of this game - the hitter's own
       list may hold nobody else of this game (the sensing pass lists only characters within the two bodies' reach, decomp_8591a0:84-86) */
    std::vector<void*> cands;
    if (g_armBasher != 0) cands.push_back((void*)bc);
    else
    {
        ::InterlockedExchange(&g_armHitUid, 0);
        ++g_armTakes;
        GoneBashers((void*)FindSpawned((unsigned int)hit), &cands);
        if (cands.empty()) ++g_armNotBasher;
    }
    char tag[48];
    _snprintf(tag, 47, " (armed %d of %d)", g_armDone + 1, g_armCount);
    tag[47] = 0;
    std::string why = "no NPC run by this game is on the bash-door task";
    for (size_t i = 0; i < cands.size(); ++i)
    {
        std::string line;
        unsigned int ru = 0;
        const int rc = GoneRemoveFrom(cands[i], tag, MainFrameCount(), DoorSenseGone(), g_armMarker, &ru, &line, &why);
        if (rc == 1) { ++g_armDone; g_armBasher = FindSpawnedUid(cands[i]); return; }
    }
    if (!cands.empty()) ++g_armNoEntry;
    g_armBasher = 0;   /* the next hit tries again */
    /* the take found nothing to remove: said, the first kArmRefusedLines takes in full, then at most one line each kArmRefusedEveryMs */
    const unsigned long now = GetCurrentTickMs();
    if (doorsense::ArmRefusedLineDue(g_armRefusedLines, (unsigned long)(now - g_armRefusedLineAt), g_armRefusedLineAt != 0 ? 1 : 0) != 0)
    {
        ++g_armRefusedLines; g_armRefusedLineAt = now;
        char rl[360];
        _snprintf(rl, 359, "[DOORTEST] gone arm: a hit by uid=%ld, %d basher(s) of this game looked at - nothing removed: %s (takes=%lld notBasher=%lld noEntry=%lld) frame=%ld",
                  (long)hit, (int)cands.size(), why.c_str(), g_armTakes, g_armNotBasher, g_armNoEntry, MainFrameCount());
        rl[359] = 0;
        DebugLog(rl);
    }
}
std::string DoorTestGone(const std::string& arg)
{
    if (::GetCurrentThreadId() != g_mainThread) return "error doortest gone: not on the main thread";
    if (EngineWritesBlocked()) return "error doortest gone: engine writes blocked (a load or a teardown)";
    if (kUjHandCharRva == 0 || g_base == 0) return "error doortest gone: no Hand_asCharacter row";
    if (coop::GameWorldPtr() == 0) return "error doortest gone: no world";
    if (arg.compare(0, 3, "arm") == 0)
    {
        int secs = 0, cnt = 0;
        if (doorsense::ArmParse(arg.c_str(), &secs, &cnt) == 0) return "error doortest gone: usage `doortest gone arm <seconds 1..3600> [count 1..64]`";
        if (g_armOn != 0) GoneArmOff("re-armed");
        g_armDone = 0; g_armCount = cnt; g_armLimitMs = (unsigned long)secs * 1000ul; g_armAt = GetCurrentTickMs(); g_armBasher = 0;
        ::InterlockedExchange64(&g_armHitsSeen, 0); ::InterlockedExchange64(&g_armHitsNoted, 0);
        g_armTakes = 0; g_armNotBasher = 0; g_armNoEntry = 0; g_armRefusedLines = 0; g_armRefusedLineAt = 0;
        ::InterlockedExchange(&g_armHitUid, 0);
        g_armOn = 1;
        char b[200];
        _snprintf(b, 199, "[DOORTEST] gone arm: armed for %d s, up to %d removals - the first door hit by an NPC of this game on the bash-door task starts them; frame=%ld senseGoneSkipped=%lld",
                  secs, cnt, MainFrameCount(), DoorSenseGone());
        b[199] = 0;
        DebugLog(b);
        return std::string("ok ") + b;
    }
    std::vector<void*> bashers;
    if (!arg.empty())
    {
        unsigned int want = 0;
        if (std::sscanf(arg.c_str(), "%u", &want) != 1 || want == 0) return "error doortest gone: usage `doortest gone [uid]`";
        ::Character* c = FindSpawned(want);
        if (c != 0 && DoorPlausible(c) != 0) bashers.push_back((void*)c);
    }
    else
    {
        const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
        if (all.size() <= 20000)
            for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end() && bashers.size() < 16; ++it)
            {
                void* ch = (void*)*it;
                if (DoorPlausible(ch) == 0) continue;
                const unsigned int u = FindSpawnedUid(ch);
                if (u == 0 || !net::IsUidMine(u) || GonePlayerSide(ch) != 0) continue;
                if (GoneIsBasher(ch) != 0) bashers.push_back(ch);
            }
    }
    const long long before = DoorSenseGone();
    const long frame = MainFrameCount();
    std::string why = "no NPC run by this game is bashing a door";
    int pick = -1;
    if (bashers.empty()) doorsense::GonePick(0, 0, 0, &pick);   /* kGoneNoBasher: nothing looked at */
    for (size_t bi = 0; bi < bashers.size(); ++bi)
    {
        unsigned char mk[doorsense::kHandLen];
        unsigned int ru = 0;
        std::string line;
        const int rc = GoneRemoveFrom(bashers[bi], "", frame, before, mk, &ru, &line, &why);
        if (rc == 1) return "ok " + line;
        if (!line.empty()) return "error " + line;
    }
    char nl[300];
    _snprintf(nl, 299, "[DOORTEST] gone: %s (%d bashing NPC(s) looked at) - nothing done, frame=%ld senseGoneSkipped=%lld", why.c_str(), (int)bashers.size(), frame, before);
    nl[299] = 0;
    DebugLog(nl);
    return std::string("error ") + nl;
}
#endif

std::string DoorTestCommand(const std::string& argIn)
{
    std::string op, target;
    {
        const size_t sp = argIn.find(' ');
        op = argIn.substr(0, sp);
        target = (sp == std::string::npos) ? std::string() : argIn.substr(sp + 1);
        while (!target.empty() && target[0] == ' ') target.erase(0, 1);
    }
#ifdef SW_DEV_BUILD
    if (op == "gone") return DoorTestGone(target);   /* DEV lever: a gone character in a bashing NPC's sensing list */
#endif
    if (op == "dropall")
    {   /* T-1400 TEST-ONLY: `doortest dropall <x,y>` - every door entry of area square x,y is dropped through the apply site's own
           road (DropRowKeepWord, site apply), as T2507's drops were, then the area is left and laid again at once (DoorsRecAreaLeft,
           DoorsRecAreaLay): its lay meets records with no entry - the owed keys' road. Only an area whose records are laid here. */
        int sx = -1, sy = -1;
        if (std::sscanf(target.c_str(), "%d,%d", &sx, &sy) != 2) return "error doortest dropall: usage `doortest dropall <x,y>` (an area square)";
        const int c = doorrec::DrAreaIndex(sx, sy);
        if (c < 0) return "error doortest dropall: the area square is off the grid";
        if (::GetCurrentThreadId() != g_mainThread) return "error doortest dropall: not on the main thread";
        if (EngineWritesBlocked()) return "error doortest dropall: engine writes blocked (a load or a teardown)";
        if (g_drAreaLaid[c] == 0) return "error doortest dropall: the area's door records are not laid here (is it loaded?)";
        int dropped = 0, gates = 0;
        for (int i = 0; i < kDoorRows; ++i)
        {
            if (g_rows[i].door == 0 || g_rows[i].ready == 0 || DrSecOfKey(g_rows[i].key) != c) continue;
            if (coopdoor::DoorKeyNamesGate(g_rows[i].key) != 0) ++gates;
            DropRowKeepWord(&g_rows[i]);
            ++dropped;
        }
        char db[240];
        _snprintf(db, 239, "[DOORTEST] dropall area=%d,%d dropped=%d gates=%d - the area left and laid again now", sx, sy, dropped, gates);
        db[239] = 0;
        DebugLog(db);
        DoorsRecAreaLeft(c);
        DoorsRecAreaLay(c);
        return std::string("ok ") + db;
    }
    int opc = 0, tgt = 0, keyAt = 0;
    if (coopdoor::DoorTestParse(argIn.c_str(), &opc, &tgt, &keyAt) == 0)
        return "error doortest: usage `doortest open|close|lock|npclock|show|break|mend <nearest|next|last|gate|key>` or `doortest show held`";
    if (::GetCurrentThreadId() != g_mainThread) return "error doortest: not on the main thread";
    if (EngineWritesBlocked()) return "error doortest: engine writes blocked (a load or a teardown)";
    if (op == "show" && target == "held")
    {
        int n = 0;
        for (int i = 0; i < kDoorHeldCap; ++i)
        {
            if (g_held[i].used == 0) continue;
            DoorRow* r = RowByKey(g_held[i].key);
            char hb[200];
            _snprintf(hb, 199, "[DOORTEST] held key=%s holderState=%ld holderLockWord=%ld", g_held[i].key,
                      (long)g_held[i].state, (long)g_held[i].locked);
            hb[199] = 0;
            if (r != 0 && DoorRowStillActive(r) != 0) DebugLog(std::string(hb) + " | " + DoorTestLine("here", r->door, r->key));
            else DebugLog(std::string(hb) + " | here: no live row");
            ++n;
        }
        char nb[64];
        _snprintf(nb, 63, "ok doortest show held: %d", n);
        nb[63] = 0;
        return std::string(nb);
    }
    void* door = 0;
    std::string key;
    double nearDist = -1;
    if (target == "nearest")
    {
        std::string err;
        double dist = -1;
        void* b = NearestBuildingWhere(&DoorTestHasDoor, &dist, &err);
        if (b == 0) return "error doortest nearest: " + err;
        nearDist = dist;
        door = DoorTestFirstDoor(b);
        if (door == 0) return "error doortest nearest: the building's door did not read back";
    }
    else if (target == "gate")
    {
        std::string err;
        double dist = -1;
        void* b = NearestBuildingWhere(&DoorTestHasGate, &dist, &err);
        if (b == 0) return "error doortest gate: no gate in this game's active zones (" + err + ")";
        nearDist = dist;
        door = DoorTestFirstDoor(b);
        if (door == 0) return "error doortest gate: the gate's door did not read back";
    }
    else if (target == "next")
    {
        std::string err;
        double dist = -1;
        void* b = 0;
        DoorRow* r = (g_testKey[0] != 0) ? DoorTestRowByKey(g_testKey) : 0;
        if (r == 0) return "error doortest next: no door named yet, or it is not in this game's active zones";
        g_testSkipBuilding = r->owner;
        b = NearestBuildingWhere(&DoorTestHasOtherDoor, &dist, &err);
        g_testSkipBuilding = 0;
        if (b == 0) return "error doortest next: " + err;
        nearDist = dist;
        door = DoorTestFirstDoor(b);
        if (door == 0) return "error doortest next: the building's door did not read back";
    }
    else if (target.compare(0, 4, "bld:") == 0)
    {   /* T-1199 fold 2 (TEST-ONLY): bld:<building key>[#<i>] - door i of that building, found as dooruse finds it */
        std::string e;
        double dd = -1;
        door = DoorsLeverDoor(target, &key, &dd, &e);
        if (door == 0) return "error doortest: " + e;
    }
    else
    {
        const std::string want = (target == "last") ? std::string(g_testKey) : target;
        if (want.empty()) return "error doortest last: no door named yet";
        DoorRow* r = DoorTestRowByKey(want.c_str());
        if (r == 0) return "error doortest: no door with that key in this game's active zones: " + want;
        door = r->door;
        key = r->key;
    }
    if (DoorPlausible(door) == 0) return "error doortest: the door is not plausible";
    if (coopdoor::DoorTestNearRadiusApplies(opc, tgt) != 0 && nearDist > kDoorTestNearMax)
    {
        char rb[200];
        _snprintf(rb, 199, "error doortest %s %s: the nearest building is %.0f units from the watched player, beyond the lever's %.0f",
                  op.c_str(), target.c_str(), nearDist, kDoorTestNearMax);
        rb[199] = 0;
        return std::string(rb);
    }
    {
        char kb[kDoorKeyCap];
        int gate = 0;
        kb[0] = 0;
        if (DoorKeyBuild(door, kb, kDoorKeyCap, &gate, 0) == 0) return "error doortest: the door's key could not be built";
        if (!key.empty() && key != kb) return "error doortest: the door no longer carries the key " + key;
        key = kb;
    }
    std::strncpy(g_testKey, key.c_str(), kDoorKeyCap - 1);
    g_testKey[kDoorKeyCap - 1] = 0;
    if (op == "show")
    {
        const std::string rid = doorrec::MakeDoorRecId(key);
        std::map<std::string, DoorRecKept>::const_iterator kr = g_drec.find(rid);
        const std::string rec = rid.empty() ? std::string(" | record: the key makes no door id")
                              : ((kr != g_drec.end() && kr->second.have != 0) ? " | record " + rid + ": " + DrRecText(kr->second.r) : " | record " + rid + ": none here");
        const std::string line = DoorTestLine("[DOORTEST] show", door, key.c_str()) + rec;
        DebugLog(line);
        return "ok " + line;
    }
    if (opc == coopdoor::kDoorTestOpBreak || opc == coopdoor::kDoorTestOpMend)
    {
        (void)DoorTestRowByKey(key.c_str());   /* a door the road has not seen yet gets its row as NoteDoor makes it (DoorResolveByKey) */
        return DoorTestBreakMend(opc, door, key, nearDist);
    }
    {
        const std::string before = DoorTestLine("before", door, key.c_str());
        if (before.compare(0, 6, "error ") == 0) return before;
        if (op == "open")
        {
            if (g_playOpen == 0) return "error doortest: openDoor did not pass its prologue check";
            ApplyPlayPodInner(g_playOpen, door);
        }
        else if (op == "close")
        {
            if (g_playClose == 0) return "error doortest: closeDoor did not pass its prologue check";
            ApplyPlayPodInner(g_playClose, door);
        }
        else if (op == "lock")
        {
            if (g_lockButton == 0 || DoorHasLockPod(door) == 0) return "error doortest: no lock button call, or the door has no lock";
            DoorTestPressLockPod(door);
        }
        else
        {
            if (g_playClose == 0 || DoorHasLockPod(door) == 0) return "error doortest: no closeDoor call, or the door has no lock";
            ApplyPlayPodInner(g_playClose, door);
            ApplyLockPodInner(coopdoor::kDoorLockStepSetLocked, door);   /* outside the applier's bracket: the world's write */
        }
        {
            const std::string line = "[DOORTEST] " + op + " " + before + " -> " + DoorTestLine("after", door, key.c_str());
            DebugLog(line);
            return "ok " + line;
        }
    }
}

#ifdef SW_DEV_BUILD
/* TEST-ONLY `dooronstop <flip|lock>:<door key|last> ...` (DEV; src/common/dooronstop.h says why): armed while the world server runs, it
   changes those doors in one tick as `doortest` does once the server's area map has stopped coming, and reads each door and its write
   back when the map is too old to write by. Only a door whose area this game holds and whose record is laid here is armed. Two minutes
   of a running server end it. [DOORTEST] onstop lines. MAIN THREAD
   Beside doors: `wall:<town wall key>=<damage>`, `cage:<x,y>`, `camp:<x,y>`, `shop:<x,y>` (build.cpp TbOnStopWall, spawn.cpp CageOnStop, camp.cpp
   CampOnStop, items.cpp ShopOnStop: each changed through its own writer). `dooronstop show <the same words>` only reads: what this game shows
   and keeps of each now - of every recorded cage and shop of the area - on any game, server silent or not. */
int TbOnStopWall(int step, const std::string& key, float damage, std::string* said);
int CageOnStop(int step, int area, std::string* target, std::string* said);
void CageOnStopShow(int area, std::vector<std::string>* out);
int CampOnStop(int step, int area, std::string* said);
int ShopOnStop(int step, int area, std::string* target, std::string* said);
void ShopOnStopShow(int area, std::vector<std::string>* out);
namespace {
const char* OnStopKind(int kind)
{
    return kind == coopdoor::kOnStopWall ? "wall" : kind == coopdoor::kOnStopCage ? "cage" : kind == coopdoor::kOnStopCamp ? "camp" : kind == coopdoor::kOnStopShop ? "shop" : "door";
}
std::string OnStopName(const coopdoor::OnStopStep& s)
{
    char b[48];
    _snprintf(b, 47, " area=%d,%d", s.area >= 0 ? s.area / 64 : -1, s.area >= 0 ? s.area % 64 : -1);
    b[47] = 0;
    return std::string(OnStopKind(s.kind)) + (s.area >= 0 ? std::string(b) : std::string()) + " key=" + s.key;
}
/* a change that is no door: step 0 armed (its target found), 1 made now, 2 read back (1 = sent, not answered) */
int OnStopOther(int step, coopdoor::OnStopStep& s, std::string* said)
{
    if (s.kind == coopdoor::kOnStopWall) return TbOnStopWall(step, s.key, (float)s.hit, said);
    if (step == 0 && DrHoldOfArea(s.area) != 1) { *said = "this game does not hold its area"; return 0; }
    if (s.kind == coopdoor::kOnStopCage) return CageOnStop(step, s.area, &s.key, said);
    if (s.kind == coopdoor::kOnStopCamp) return CampOnStop(step, s.area, said);
    return ShopOnStop(step, s.area, &s.key, said);
}
std::vector<coopdoor::OnStopStep> g_onStop;
int g_onStopPhase = 0;            /* 0 idle, 1 armed, 2 changed and not read back yet */
int g_onStopSilent = 0;           /* silent ticks in a row */
unsigned long g_onStopAt = 0;     /* when it was armed */
const unsigned long kOnStopArmMs = 120000ul;
double OnStopMapAge()
{
    Sector s;
    s.x = 0; s.y = 0;
    double age = -1.0;
    AreaProbeTS(s, 0, &age);   /* the clock the 5 s test reads */
    return age;
}
std::string OnStopAge(double age)
{
    char b[48];
    _snprintf(b, 47, "mapAge=%.2f s", age);
    b[47] = 0;
    return std::string(b);
}
}   /* namespace */
std::string DoorOnStopCommand(const std::string& arg)
{
    std::vector<coopdoor::OnStopStep> v;
    const int show = (arg.compare(0, 5, "show ") == 0) ? 1 : 0;
    if (coopdoor::DoorOnStopParse(show != 0 ? arg.substr(5) : arg, &v) == 0)
        return "error dooronstop: usage dooronstop [show] <flip|lock>:<door key|last> | wall:<town wall key>=<damage> | <cage|camp|shop>:<x,y> ... (1 to 8)";
    if (::GetCurrentThreadId() != g_mainThread) return "error dooronstop: not on the main thread";
    if (EngineWritesBlocked()) return "error dooronstop: engine writes blocked (a load or a teardown)";
    if (show != 0)
    {
        for (size_t i = 0; i < v.size(); ++i)
        {
            std::vector<std::string> l;
            std::string said;
            const std::string name = OnStopName(v[i]);
            if (v[i].kind == coopdoor::kOnStopCage) CageOnStopShow(v[i].area, &l);
            else if (v[i].kind == coopdoor::kOnStopShop) ShopOnStopShow(v[i].area, &l);
            else if (v[i].kind == coopdoor::kOnStopCamp) { (void)CampOnStop(3, v[i].area, &said); l.push_back(said); }
            else if (v[i].kind == coopdoor::kOnStopWall) { (void)TbOnStopWall(3, v[i].key, 0.0f, &said); l.push_back(said); }
            else
            {
                DoorRow* r = DoorTestRowByKey(v[i].key == "last" ? g_testKey : v[i].key.c_str());
                l.push_back(r != 0 ? DoorTestLine("live", r->door, r->key) : std::string("no live row"));
            }
            if (l.empty()) l.push_back("no record here");
            for (size_t j = 0; j < l.size(); ++j) DebugLog("[DOORTEST] onstop show " + name + ": " + l[j]);
        }
        return "ok dooronstop show";
    }
    const double age = OnStopMapAge();
    if (age < 0.0 || age >= coopdoor::kOnStopDueS) return "error dooronstop: the world server's area map does not come (" + OnStopAge(age) + ") - it is armed while the server runs";
    std::vector<coopdoor::OnStopStep> ok;
    for (size_t i = 0; i < v.size(); ++i)
    {
        if (v[i].kind != coopdoor::kOnStopDoor)
        {
            std::string said;
            const int can = OnStopOther(0, v[i], &said);
            DebugLog(std::string("[DOORTEST] onstop ") + (can != 0 ? "armed " : "NOT armed ") + OnStopName(v[i]) + ": " + said);
            if (can != 0) ok.push_back(v[i]);
            continue;
        }
        if (v[i].key == "last") v[i].key = g_testKey;
        DoorRow* r = v[i].key.empty() ? 0 : DoorTestRowByKey(v[i].key.c_str());
        const int hold = (r != 0) ? DrHoldOfKey(r->key) : -1;
        const char* why = (r == 0) ? "no door with that key in this game's active zones" : (hold != 1) ? "this game does not hold its area" : (r->recLaid == 0) ? "its record is not laid here" : 0;
        if (why != 0) { DebugLog("[DOORTEST] onstop NOT armed key=" + v[i].key + ": " + why); continue; }
        DebugLog(DoorTestLine("[DOORTEST] onstop armed", r->door, r->key) + (v[i].lock != 0 ? " - its lock button" : " - opened if shut, shut if open"));
        ok.push_back(v[i]);
    }
    char b[96];
    _snprintf(b, 95, "dooronstop armed=%d of %d", (int)ok.size(), (int)v.size());
    b[95] = 0;
    if (ok.empty()) return "error " + std::string(b);
    g_onStop.swap(ok);
    g_onStopPhase = 1; g_onStopSilent = 0; g_onStopAt = GetCurrentTickMs();
    return "ok " + std::string(b);
}
void DoorOnStopTick()
{
    if (g_onStopPhase == 0) return;
    const double age = OnStopMapAge();
    if (g_onStopPhase == 1)
    {
        g_onStopSilent = (age >= coopdoor::kOnStopSilentS) ? g_onStopSilent + 1 : 0;
        const int j = coopdoor::DoorOnStopJudge(age, g_onStopSilent);
        if (j == coopdoor::kOnStopWait)
        {
            if ((unsigned long)(GetCurrentTickMs() - g_onStopAt) < kOnStopArmMs) return;
            g_onStopPhase = 0;
            DebugLog("[DOORTEST] onstop EXPIRED: the world server did not fall silent - no door changed");
            return;
        }
        if (j == coopdoor::kOnStopLate || EngineWritesBlocked())
        {
            g_onStopPhase = 0;
            DebugLog("[DOORTEST] onstop TOO LATE: " + OnStopAge(age) + (EngineWritesBlocked() ? ", engine writes blocked" : "") + " - no door changed");
            return;
        }
        DebugLog("[DOORTEST] onstop FIRED: the world server is silent, " + OnStopAge(age));
        for (size_t i = 0; i < g_onStop.size(); ++i)
        {
            if (g_onStop[i].kind != coopdoor::kOnStopDoor)
            {
                std::string made;
                const int did = OnStopOther(1, g_onStop[i], &made);
                DebugLog("[DOORTEST] onstop " + OnStopName(g_onStop[i]) + (did != 0 ? " CHANGED: " : " NOT changed: ") + made);
                continue;
            }
            DoorRow* r = DoorTestRowByKey(g_onStop[i].key.c_str());
            int s = 0, d = 0, l = 0, w = 0, b = 0;
            if (r == 0 || DoorReadPod(r->door, &s, &d, &l, &w, &b) == 0) { DebugLog("[DOORTEST] onstop key=" + g_onStop[i].key + ": the door is gone or did not read"); continue; }
            const char* const op = (g_onStop[i].lock != 0) ? "lock " : ((doorrec::DoorRecSettledState(s) != 0) ? "close " : "open ");
            const std::string said = DoorTestCommand(op + g_onStop[i].key);   /* writes its own [DOORTEST] line, before and after */
            if (said.compare(0, 3, "ok ") != 0) DebugLog("[DOORTEST] onstop key=" + g_onStop[i].key + ": " + said);
        }
        g_onStopPhase = 2;
        return;
    }
    if (age >= coopdoor::kOnStopDueS && age < coopdoor::kOnStopReadS) return;
    /* the map is too old to write by, its link went (no age), or a map came after all */
    int waiting = 0;
    for (size_t i = 0; i < g_onStop.size(); ++i)
    {
        if (g_onStop[i].kind != coopdoor::kOnStopDoor)
        {
            std::string said;
            const int out = OnStopOther(2, g_onStop[i], &said);
            waiting += out;
            DebugLog("[DOORTEST] onstop readback " + OnStopName(g_onStop[i]) + (out != 0 ? " | its write is SENT, NOT ANSWERED: " : " | NO write of it is waiting for an answer: ") + said);
            continue;
        }
        DoorRow* r = DoorTestRowByKey(g_onStop[i].key.c_str());
        std::map<std::string, DoorRecKept>::const_iterator k = g_drec.find(doorrec::MakeDoorRecId(g_onStop[i].key));
        const int sent = (k != g_drec.end() && k->second.pending != 0 && k->second.r.key == g_onStop[i].key) ? 1 : 0;
        waiting += sent;
        DebugLog((r != 0 ? DoorTestLine("[DOORTEST] onstop readback", r->door, r->key) : "[DOORTEST] onstop readback key=" + g_onStop[i].key + " no live row")
                 + (sent != 0 ? " | its write is SENT, NOT ANSWERED: " : " | NO write of it is waiting for an answer: ")
                 + (k != g_drec.end() && k->second.have != 0 ? DrRecText(k->second.r) : std::string("no record here")));
    }
    char b[160];
    _snprintf(b, 159, "[DOORTEST] onstop DONE: %d of %d change(s) with a write sent and not answered, %s%s", waiting, (int)g_onStop.size(), OnStopAge(age).c_str(),
              (age >= 0.0 && age < coopdoor::kOnStopDueS) ? " - A MAP CAME: the world server is not stopped" : "");
    b[159] = 0;
    DebugLog(b);
    g_onStopPhase = 0;
    g_onStop.clear();
}
#endif

/* T-1199 fold 2 TEST-ONLY (items.cpp `dooruse`): the door `target` names, found as `doortest` finds it - `nearest` (a door of the building
   nearest the watched player that has one, at most kDoorTestNearMax away), `last` (the door the previous doortest / dooruse named,
   found again by its key) or a door key. The door is remembered as `last`, so `doortest show last` reads the same door afterwards.
   *key = its key, *dist = the building's distance for `nearest` (-1 otherwise); 0 = none, *err says why. MAIN THREAD. */
void* DoorsLeverDoor(const std::string& target, std::string* key, double* dist, std::string* err)
{
    key->clear(); err->clear(); *dist = -1;
    if (::GetCurrentThreadId() != g_mainThread) { *err = "not on the main thread"; return 0; }
    if (EngineWritesBlocked()) { *err = "engine writes blocked (a load or a teardown)"; return 0; }
    void* door = 0;
    if (target == "nearest")
    {
        void* b = NearestBuildingWhere(&DoorTestHasDoor, dist, err);
        if (b == 0) { *err = "nearest: " + *err; return 0; }
        if (*dist > kDoorTestNearMax)
        {
            char rb[160];
            _snprintf(rb, 159, "nearest: the nearest building with a door is %.0f units from the watched player, beyond %.0f", *dist, kDoorTestNearMax);
            rb[159] = 0;
            *err = rb;
            return 0;
        }
        door = DoorTestFirstDoor(b);
        if (door == 0) { *err = "nearest: the building's door did not read back"; return 0; }
    }
    else if (target.compare(0, 4, "bld:") == 0)
    {   /* bld:<the building's full position key>[#<i>] - door i (default 0) of that loaded building (ObjectByPositionKey, as buyhouse
           finds a house; DoorsKeptDoorAt, as bldset doorlock finds its door) */
        std::string bk = target.substr(4);
        int idx = 0;
        const size_t h = bk.rfind('#');
        if (h != std::string::npos)
        {
            const std::string n = bk.substr(h + 1);
            if (n.empty() || n.size() > 2 || n.find_first_not_of("0123456789") != std::string::npos) { *err = "bld: the door index after # must be 0..31"; return 0; }
            idx = 0;
            for (size_t q = 0; q < n.size(); ++q) idx = idx * 10 + (n[q] - '0');
            bk = bk.substr(0, h);
        }
        if (bk.empty() || idx > 31) { *err = "bld: usage bld:<building key>[#<door 0..31>]"; return 0; }
        void* b = ObjectByPositionKey(bk.c_str());
        if (b == 0) { *err = "bld: no loaded building at the key " + bk; return 0; }
        door = DoorsKeptDoorAt(b, idx);
        if (door == 0) { *err = "bld: the building " + bk + " has no door " + std::to_string((long long)idx); return 0; }
    }
    else
    {
        const std::string want = (target == "last") ? std::string(g_testKey) : target;
        if (want.empty()) { *err = "last: no door named yet"; return 0; }
        DoorRow* r = DoorTestRowByKey(want.c_str());
        if (r == 0) { *err = "no door with that key in this game's active zones: " + want; return 0; }
        door = r->door;
        *key = r->key;
    }
    if (DoorPlausible(door) == 0) { *err = "the door is not plausible"; return 0; }
    char kb[kDoorKeyCap];
    int gate = 0;
    kb[0] = 0;
    if (DoorKeyBuild(door, kb, kDoorKeyCap, &gate, 0) == 0) { *err = "the door's key could not be built"; return 0; }
    if (!key->empty() && *key != kb) { *err = "the door no longer carries the key " + *key; return 0; }
    *key = kb;
    std::strncpy(g_testKey, kb, kDoorKeyCap - 1);
    g_testKey[kDoorKeyCap - 1] = 0;
    return door;
}
/* T-1199 fold 2: the Owner only door counters as the [DOOR] report prints them (openAct[mine,other], ownOnlyOpenRefused,
   ownOnlyMaxPerDoor). ANY THREAD (plain reads of interlocked counters). */
void DoorsOwnOnlyCounts(long long* actMine, long long* actOther, long long* refused, long long* maxPerDoor)
{
    *actMine = (long long)g_doorOpenActMine;
    *actOther = (long long)g_doorOpenActOther;
    *refused = (long long)g_doorOwnOnlyRefused;
    *maxPerDoor = (long long)g_doorOwnOnlyMaxPerDoor;
}

/* P18 fold 1: the openDoor address (the table's OpenDoor row) for a bought house's doors (build.cpp); 0 = no row */
unsigned long long DoorsOpenDoorRva() { return kOpenDoorRva; }

/* KEPT (build.cpp's kept lay and keptlist): door `index` of the building's own door list - a plausible door that names the building
   as its parent - or 0. ANY THREAD: guarded reads only (the unlock job's hook calls it on the AI worker thread too). */
void* DoorsKeptDoorAt(void* building, int index)
{
    void* elems[32];
    int cnt = 0, raw = 0;
    if (building == 0 || index < 0 || index >= 32 || DoorArrayPod(building, elems, 32, &cnt, &raw) == 0 || index >= cnt) return 0;
    void* parent = 0;
    int s = 0, d = 0, l = 0, w = 0, b = 0;
    if (DoorPlausible(elems[index]) == 0 || DoorParentPod(elems[index], &parent) == 0 || parent != building) return 0;
    if (DoorReadPod(elems[index], &s, &d, &l, &w, &b) == 0) return 0;
    return elems[index];
}
/* T-1429 v3 TEST-ONLY (statedump's door kind): door `index` of the building's door array - a plausible door that reads, WHATEVER its
   parent names (a gateway's leaves name the gateway; DoorsKeptDoorAt keeps only the building's own) - or 0; and its key as the door
   records build it (DoorKeyBuild: the house door's own P7n key, a gate's GATEWAY key + "gate") - the key both games share. ANY THREAD
   (guarded reads). */
void* DoorsDumpDoorAt(void* building, int index)
{
    void* elems[32];
    int cnt = 0, raw = 0;
    if (building == 0 || index < 0 || index >= 32 || DoorArrayPod(building, elems, 32, &cnt, &raw) == 0 || index >= cnt) return 0;
    int s = 0, d = 0, l = 0, w = 0, b = 0;
    if (DoorPlausible(elems[index]) == 0 || DoorReadPod(elems[index], &s, &d, &l, &w, &b) == 0) return 0;
    return elems[index];
}
int DoorsDumpKey(void* door, char* out, int cap, int* isGate)
{
    *isGate = 0;
    if (door == 0 || cap <= 0) return 0;
    out[0] = 0;
    return DoorKeyBuild(door, out, cap, isGate, 0);
}
/* a door's state, lock and wants-to-lock as keptlist prints them */
std::string DoorsKeptRead(void* door)
{
    int s = 0, d = 0, l = 0, w = 0, b = 0;
    char o[96];
    if (door == 0 || DoorReadPod(door, &s, &d, &l, &w, &b) == 0) return std::string("unreadable");
    _snprintf(o, 95, "state=%d locked=%d wants=%d", s, l, w);
    o[95] = 0;
    return std::string(o);
}
/* T-1082, ANY THREAD: mark a door's live row for the lock sweep - the next door tick compares the row's lock word with the live one
   and sends a change as this game's own (DoorLockSweepRow; the holder publishes it, a non-holder reports it to the holder).
   1 = marked, 0 = the door has no live row here. Pointer compares and interlocked stores only. */
int DoorsLockSweepMark(void* door)
{
    DoorRow* r = (door != 0) ? RowByDoor(door) : 0;
    if (r == 0) return 0;
    ::InterlockedExchange(&r->lockSweep, 1);
    ::InterlockedExchange(&g_doorLockSweepPending, 1);
    ::InterlockedExchange(&g_dirty, 1);
    return 1;
}
/* T-1082, the bldset doorlock lever (build.cpp, MAIN THREAD): the door's row marked after DoorsKeptApply - its unlockDoor call is
   not watched - counted for the report. 1 = marked */
int DoorsLeverLockMark(void* door)
{
    if (DoorsLockSweepMark(door) != 0) { ::InterlockedIncrement64(&g_doorLeverMarked); return 1; }
    ::InterlockedIncrement64(&g_doorLeverNoRow);
    return 0;
}
/* KEPT: a door laid back as it was kept, through the engine's own calls outside the applier's bracket (as doortest moves a door).
   closeDoor, openDoor and lockDoor are hooked, so the door road sees what they change like any change on this game; unlockDoor
   0x569940 is NOT hooked, so an unlock made here reaches the door road only when the caller marks the door's row for the lock sweep
   (the bldset doorlock lever does, DoorsLeverLockMark; the kept lay does not). Locked: closeDoor first when it is not closed, then lockDoor (it locks
   a closed, settled door and otherwise sets wants-to-lock, so a door still swinging shut locks as it lands) and the engine's gate-code
   update. Not locked: unlockDoor when it is locked, lockDoor for a kept wants-to-lock, then openDoor / closeDoor to the kept state
   (a door kept opening is laid open, one kept closing closed).
   The words returned name each call made and the door's state after them. */
std::string DoorsKeptApply(void* door, int state, int locked, int wants)
{
    int s = 0, d = 0, l = 0, w = 0, b = 0;
    if (DoorReadPod(door, &s, &d, &l, &w, &b) == 0) return std::string("the door read faulted - nothing laid");
    std::string did;
    const int hasLock = DoorHasLockPod(door);
    if (locked != 0)
    {
        if (s != coopdoor::kDoorClosed && g_playClose != 0) { ApplyPlayPodInner(g_playClose, door); did += " closeDoor"; }
        if (l == 0 && g_lockDoor != 0 && hasLock != 0) { ApplyLockPodInner(coopdoor::kDoorLockStepLock, door); DoorGateCodePod(door); did += " lockDoor gateCode"; }
        else if (l == 0) did += " (no lock call or no lock on the door)";
    }
    else
    {
        if (l != 0 && g_unlockDoor != 0 && hasLock != 0) { ApplyLockPodInner(coopdoor::kDoorLockStepUnlock, door); did += " unlockDoor"; }
        if (wants != 0 && w == 0 && g_lockDoor != 0 && hasLock != 0) { ApplyLockPodInner(coopdoor::kDoorLockStepLock, door); did += " lockDoor(wants)"; }
        int s1 = s, d1 = 0, l1 = 0, w1 = 0, b1 = 0;
        DoorReadPod(door, &s1, &d1, &l1, &w1, &b1);
        const int wantOpen = (state == coopdoor::kDoorOpen || state == coopdoor::kDoorOpening) ? 1 : 0;
        if (wantOpen != 0 && s1 != coopdoor::kDoorOpen && s1 != coopdoor::kDoorOpening && g_playOpen != 0) { ApplyPlayPodInner(g_playOpen, door); did += " openDoor"; }
        else if (wantOpen == 0 && s1 != coopdoor::kDoorClosed && s1 != coopdoor::kDoorClosing && g_playClose != 0) { ApplyPlayPodInner(g_playClose, door); did += " closeDoor"; }
    }
    DoorReadPod(door, &s, &d, &l, &w, &b);
    char o[200];
    _snprintf(o, 199, "calls:%s - now state=%d locked=%d wants=%d", did.empty() ? " none" : did.c_str(), s, l, w);
    o[199] = 0;
    return std::string(o);
}
/* the door's lock now, by the engine's own test (cooptake1::DoorLockShuts); a door or lock that cannot be read counts as locked. ANY THREAD */
int DoorsLockShuts(void* door)
{
    __try
    {
        const char* const d = (const char*)door;
        const char* const lk = *(const char* const*)(d + kDoorLockPtr);
        if (lk == 0) return cooptake1::DoorLockShuts(1, 0, 0, 0, 0, 0);
        return cooptake1::DoorLockShuts(1, 1, *(const unsigned char*)(lk + kLockLocked), *(const unsigned char*)(lk + kDoorRecLockBroken),
                                        *(const unsigned char*)(d + kDoorBroken), *(const int*)(lk + kDoorRecLockLevel));
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return cooptake1::DoorLockShuts(0, 0, 0, 0, 0, 0); }
}
/* ---- THE DOORS THAT HOLD A VISITOR IN (wayout.cpp, /unstuck; the rules are common/wayout.h THE LOCKED DOORS) ---- */
const size_t kDoorSetUp = 0x360;     /* bool isSetupComplete: the three places below are filled in, in game units of the world */
const size_t kDoorShutAt = 0x3B0, kDoorOuterAt = 0x3BC, kDoorInnerAt = 0x3C8;
const size_t kDoorHalfSize = 0x288;  /* the second half of the building's box +0x27C (centre, half-size) */
/* 1 = *v holds the closed door's middle, half its size, its outer and its inner point; 0 = not set up yet, its model not loaded, or unread */
int DoorPlacePod(const void* door, float* v)
{
    static const size_t at[4] = { kDoorShutAt, kDoorHalfSize, kDoorOuterAt, kDoorInnerAt };
    __try
    {
        const char* const d = (const char*)door;
        if (*(const unsigned char*)(d + kDoorSetUp) == 0) return 0;
        for (int i = 0; i < 4; ++i) for (int k = 0; k < 3; ++k) v[i * 3 + k] = *(const float*)(d + at[i] + (size_t)k * 4);
        return v[3] > 0.0f ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* 1 = this door of a loaded house is not open and this game's player may not open it now, by the question the open itself is refused with */
int DoorHoldsNow(void* door)
{
    int s = 0, amount = 0, l = 0, w = 0, b = 0;
    if (DoorPlausible(door) == 0 || DoorReadPod(door, &s, &amount, &l, &w, &b) == 0 || s == coopdoor::kDoorOpen || s == coopdoor::kDoorOpening) return 0;
    return PolicyDoorOpenRefused(door, 0, 1, DoorsLockShuts(door)) != 0 ? 1 : 0;
}
int DoorsLockedIn(const wayout::Spot& at, int area, wayout::Doors* list)
{
    if (RoleIsSingle() || BasePolicyValue() != kPolicyOwner) return 0;   /* PolicyDoorOpenRefused refuses nothing then */
    Sector sec = SectorOf(at.p[0], at.p[2]);
    const int part = area == 0 ? 4 : (area <= 4 ? area - 1 : area);   /* the character's own area first: its doors always have room in the list */
    sec.x += part % 3 - 1; sec.y += part / 3 - 1;
    if (sec.x < 0 || sec.x > 63 || sec.y < 0 || sec.y > 63 || wayout::AreaAway((unsigned int)(sec.x + 256 * sec.y), at) > wayout::kWide) return 1;
    static BuildingList houses;
    int cut = 0;
    const int n = LoadedBuildingsInSector(sec.x, sec.y, &houses, &cut);
    if (n < 0 || cut != 0) ++list->unread;
    for (int i = 0; i < n; ++i)
    {
        void* elems[32];
        int cnt = 0, raw = 0;
        if (DoorArrayPod(houses[i], elems, 32, &cnt, &raw) == 0) continue;
        for (int k = 0; k < cnt; ++k)
        {
            if (DoorHoldsNow(elems[k]) == 0) continue;
            float v[12];
            if (DoorPlacePod(elems[k], v) == 0) { ++list->unread; continue; }
            wayout::Spot shut;
            for (int c = 0; c < 3; ++c) shut.p[c] = v[c];
            if (wayout::FlatDist(shut, at) > wayout::kWide) continue;
            wayout::Door d;
            d.door = elems[k]; d.house = houses[i]; d.area[0] = sec.x; d.area[1] = sec.y; d.met = 0;
            wayout::DoorBox(&d, v, v + 3, v + 6, v + 9);
            wayout::DoorAdd(list, d);
        }
    }
    return 1;
}
int DoorsStillHold(const wayout::Door* doors, int count)
{
    static BuildingList houses;
    int n = 0;
    for (int i = 0; i < count; ++i)
    {
        const wayout::Door& d = doors[i];
        if (i == 0 || d.area[0] != doors[i - 1].area[0] || d.area[1] != doors[i - 1].area[1]) n = LoadedBuildingsInSector(d.area[0], d.area[1], &houses, 0);
        int here = 0;
        for (int k = 0; k < n && here == 0; ++k) if (houses[k] == d.house) here = 1;
        /* the house and the door are read only once the engine lists them */
        if (here == 0 || DoorOwnerListsPod((void*)d.house, (void*)d.door) == 0 || DoorHoldsNow((void*)d.door) == 0) return 0;
    }
    return 1;
}
/* KEPT / TEST-ONLY (build.cpp's kept lay, bldstate, bldset): the door's DoorLock (+0x370); 0 = none or unreadable */
void* DoorsLockOf(void* door)
{
    if (door == 0) return 0;
    __try { return *(void* const*)((const char*)door + kDoorLockPtr); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* ---- A BUILT PIECE'S DOORS ON ITS RECORD (build.cpp PcrDoorsRead / PcdApplyDoors / BdDoorHitHere) ---- */
const size_t kDoorRecHealth = 0x164, kDoorRecHealthMax = 0x188;   /* the door's health (vt+0x228 returns this+0x160; the hit and the repair move +4) and its max */
const size_t kVtDoorSetBroken = 0x310;   /* DoorStuff::setBroken (1.0.65 0x2ADC60): writes +0x3EC only */
typedef void (*DoorSetBrokenFn)(void* door, bool broken);
/* 1 = the door's parent (+0x368) lists it, at *indexOut. ANY THREAD: guarded plain reads and pointer compares only */
int DoorsDoorOfParent(void* door, void** parentOut, int* indexOut)
{
    *parentOut = 0;
    *indexOut = -1;
    void* parent = 0;
    if (door == 0 || DoorParentPod(door, &parent) == 0 || parent == 0) return 0;
    void* elems[32];
    int cnt = 0, raw = 0;
    if (DoorArrayPod(parent, elems, 32, &cnt, &raw) == 0) return 0;
    for (int i = 0; i < cnt; ++i) if (elems[i] == door) { *parentOut = parent; *indexOut = i; return 1; }
    return 0;
}
/* POD ONLY (C2712): one guarded frame */
int DoorsRecReadPod(void* door, float* health, float* maxHealth, int* broken, int* hasLock, int* level, int* lockBroken)
{
    __try
    {
        const char* c = (const char*)door;
        const char* lk = *(const char* const*)(c + kDoorLockPtr);
        *health = *(const float*)(c + kDoorRecHealth);
        *maxHealth = *(const float*)(c + kDoorRecHealthMax);
        *broken = (*(const unsigned char*)(c + kDoorBroken) != 0) ? 1 : 0;
        *hasLock = (lk != 0) ? 1 : 0;
        *level = (lk != 0) ? *(const int*)(lk + kDoorRecLockLevel) : 0;
        *lockBroken = (lk != 0 && *(const unsigned char*)(lk + kDoorRecLockBroken) != 0) ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int DoorsRecSetBrokenPod(void* door, int broken)
{
    __try
    {
        void** vt = *(void***)door;
        ((DoorSetBrokenFn)vt[kVtDoorSetBroken / 8])(door, broken != 0);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* health, and (writeLock) the lock's level and broken flag */
int DoorsRecWritePod(void* door, float health, int writeLock, int level, int lockBroken)
{
    __try
    {
        char* c = (char*)door;
        *(float*)(c + kDoorRecHealth) = health;
        if (writeLock != 0)
        {
            char* lk = *(char* const*)(c + kDoorLockPtr);
            if (lk != 0) { *(int*)(lk + kDoorRecLockLevel) = level; *(unsigned char*)(lk + kDoorRecLockBroken) = (unsigned char)(lockBroken != 0 ? 1 : 0); }
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the lock's locked = 0, as the engine's hit writes it when the door breaks */
int DoorsRecUnlockPod(void* door)
{
    __try
    {
        unsigned char* lk = *(unsigned char* const*)((const char*)door + kDoorLockPtr);
        if (lk != 0) *(volatile unsigned char*)(lk + kLockLocked) = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* MAIN THREAD. Health and the lock first; then a break the way the engine's hit makes it - setBroken(1), the unlock, openDoor (inside
   the applier's bracket, as the door road applies a received word) - or a mend after the health: setBroken(0) */
int DoorsRecApply(void* door, float health, int broken, int hasLock, int level, int lockBroken)
{
    float h0 = 0.0f, mx = 0.0f;
    int b0 = 0, hl = 0, lv0 = 0, lb0 = 0;
    if (door == 0 || DoorsRecReadPod(door, &h0, &mx, &b0, &hl, &lv0, &lb0) == 0) return -1;
    int changed = 0;
    const int lockDiff = (hl != 0 && hasLock != 0 && (lv0 != level || (lb0 != 0) != (lockBroken != 0))) ? 1 : 0;
    if (h0 != health || lockDiff != 0)
    {
        if (DoorsRecWritePod(door, health, lockDiff, level, lockBroken) == 0) return -1;
        if (h0 != health) ++g_doorRecHealth;
        if (lockDiff != 0 && lv0 != level) ++g_doorRecLevel;
        if (lockDiff != 0 && (lb0 != 0) != (lockBroken != 0)) ++g_doorRecLockBroken;
        changed = 1;
    }
    if (b0 == 0 && broken != 0)
    {
        if (DoorsRecSetBrokenPod(door, 1) == 0) return -1;
        DoorsRecUnlockPod(door);
        if (g_playOpen != 0) ApplyPlayPod(g_playOpen, door);
        ++g_doorRecBreak;
        changed = 1;
    }
    else if (b0 != 0 && broken == 0)
    {
        if (DoorsRecSetBrokenPod(door, 0) == 0) return -1;
        ++g_doorRecMend;
        DoorRow* rr = RowByDoor(door);
        if (rr != 0)
        {   /* while the door was broken the door road's broken keep cleared this row's holder word, so nothing would put the
               holder's state back until the door next changes: the row is marked as holding the holder's word again and the door
               tick is woken, so its apply pass plays the holder's stored state onto the mended door */
            ::InterlockedExchange(&rr->holderWord, 1);
            ::InterlockedExchange(&g_dirty, 1);
            ++g_doorRecMendReArmed;
        }
        changed = 1;
    }
    else if (b0 != 0 && broken != 0)
    {   /* broken here and in the record: a broken door stands open - one that reads closed (or closing) is opened the way the break
           above opens it */
        int s = 0, d = 0, l = 0, wn = 0, bk = 0;
        if (g_playOpen != 0 && DoorReadPod(door, &s, &d, &l, &wn, &bk) != 0 && bk != 0 && (s == coopdoor::kDoorClosed || s == coopdoor::kDoorClosing))
        {
            ApplyPlayPod(g_playOpen, door);
            ++g_doorRecBrokenOpened;
            changed = 1;
        }
    }
    return changed;
}
int DoorsRecRepair(void* door, float gain)
{
    float h0 = 0.0f, mx = 0.0f;
    int b0 = 0, hl = 0, lv = 0, lb = 0;
    if (door == 0 || !(gain > 0.0f) || DoorsRecReadPod(door, &h0, &mx, &b0, &hl, &lv, &lb) == 0) return 0;
    float h1 = h0 + gain;
    if (mx > 0.0f && h1 > mx) h1 = mx;
    if (DoorsRecWritePod(door, h1, 0, 0, 0) == 0) return 0;
    if (b0 != 0 && h1 > 0.0f) DoorsRecSetBrokenPod(door, 0);
    return 1;
}
/* the pieceLive REPORT line's door counts (DoorsRecCountsOut) */
void DoorsRecCounts(long long* out, int n)
{
    const long long v[10] = { g_doorRecBreak, g_doorRecMend, g_doorRecLevel, g_doorRecLockBroken, g_doorRecHealth, g_doorBrokenKept,
                              g_doorRecBrokenOpened, g_doorRecMendReArmed, (long long)g_doorPicked, (long long)g_lockPickedNotDoor };
    for (int i = 0; i < n && i < 10; ++i) out[i] = v[i];
}
/* TEST-ONLY (bldstate, bldset): the door's state and its lock's locked byte, through the guarded door read */
int DoorsTestStatePod(void* door, int* state, int* locked)
{
    int d = 0, w = 0, b = 0;
    *state = -1; *locked = -1;
    if (door == 0) return 0;
    return DoorReadPod(door, state, &d, locked, &w, &b);
}
/* TEST-ONLY (bldset doorpick): one call of the lock pick's tick at its entry, so the hook (detour_lockPickTick) runs as for the
   pick-lock job. POD ONLY (C2712) */
int DoorsTestPickCallPod(void* lock, float skillDiff, float amount)
{
    __try { ((LockPickTickFn)(g_base + (uintptr_t)kLockPickTickRva))(lock, skillDiff, amount); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the pick's progress (+0x18) and threshold (+0x1C), read as floats (their type is not read from the code) */
int DoorsTestPickReadPod(void* lock, float* progress, float* threshold)
{
    __try
    {
        *progress = *(const float*)((const char*)lock + 0x18);
        *threshold = *(const float*)((const char*)lock + 0x1C);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* TEST-ONLY (bldset doorpick), MAIN THREAD: the lock pick's tick called with a large skill difference and amount until the lock
   reads unlocked or maxCalls calls are made - only while the tick is hooked here, so the door road notes the pick as the pick-lock
   job's would be */
std::string DoorsTestPick(void* door, int maxCalls, int* lockedBefore, int* lockedAfter)
{
    *lockedBefore = -1; *lockedAfter = -1;
    void* lk = DoorsLockOf(door);
    void* own = 0;
    if (lk == 0 || LockPickReadPod(lk, lockedBefore, &own) == 0) return std::string("REFUSED (no lock on the door, or it did not read)");
    if (orig_lockPickTick == 0 || kLockPickTickRva == 0)
    {
        *lockedAfter = *lockedBefore;
        return std::string("REFUSED (the lock pick tick is not hooked here: no address row or a prologue mismatch)");
    }
    const long long picked0 = (long long)g_doorPicked;
    float p0 = 0.0f, t0 = 0.0f, p1 = 0.0f, t1 = 0.0f;
    DoorsTestPickReadPod(lk, &p0, &t0);
    int locked = *lockedBefore, calls = 0, fault = 0;
    while (locked != 0 && calls < maxCalls)
    {
        if (DoorsTestPickCallPod(lk, 100.0f, 100.0f) == 0) { fault = 1; break; }
        ++calls;
        if (LockPickReadPod(lk, &locked, &own) == 0) { fault = 1; break; }
    }
    *lockedAfter = locked;
    DoorsTestPickReadPod(lk, &p1, &t1);
    char o[300];
    _snprintf(o, 299, "CALLED the lock pick tick %d time(s)%s (skill difference 100, amount 100): locked %d -> %d;"
              " lock+0x18/+0x1C as floats %g/%g -> %g/%g; doorPicked +%lld", calls, fault != 0 ? " FAULTED" : "", *lockedBefore, locked,
              p0, t0, p1, t1, (long long)g_doorPicked - picked0);
    o[299] = 0;
    return std::string(o);
}

} // namespace coop

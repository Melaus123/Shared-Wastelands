// policy.cpp - see policy.h. E36 / decision 40.
//
// ENGINE FACTS THIS FILE RESTS ON (build/read-locks.md; Ghidra decompiles, the game was not launched):
//
//  * `OwnedByAPlayerFaction(Building*)` 0x546340 is `?isThePlayer@Building@@QEBA_NXZ`, i.e.
//    `bool Building::isThePlayer() const` (review-p6h LOW-4), and THE RVA BELOW IS THAT SYMBOL'S. RE_Kenshi's
//    function-pointer table (RE_Kenshi\RVAs\Steam_1.0.65.br) holds 0x00546340 in SLOT 1256, which is the slot
//    `?isThePlayer@Building@@QEBA_NXZ` resolves to - tools/resolve_stub.py, re-run and
//    re-checked at P6r's patch time (2026-09-04). Re-check it in one command:
//        python tools/resolve_stub.py isThePlayer
//    The number is KEPT as a constant rather than resolved in the plugin, because resolve_stub.py is an offline
//    tool and nothing at runtime reads that table. So the tie is made where it can be made: build/patch_p6r.py
//    refuses to run at all unless the table still answers 0x546340 for slot 1256. If the game or that table
//    updates, the next patch STOPS instead of hooking whatever now lives at this address - which is what F020's
//    never-hardcode-an-RVA rule is protecting against, kept in the only place a build-time-only resolver can
//    keep it. Verified as well by decompile, prologue read and xref scan. The engine's own name is the narrower one -
//    `isThePlayer` - and it is worth keeping in mind when reading the caller list: it is
//        `getOwnerFaction() != 0 && getOwnerFaction()->isPlayer(Faction+0x250) != 0`
//    and it is the ONLY ownership term in the engine's container access gate,
//    `UseableStuff::getDefaultTask` 0x2991F0, where it SHORT-CIRCUITS the whole storage-box branch: a box a
//    player faction owns never has its lock consulted at all, and a box it does not own gives LOOT_TARGET when
//    unlocked and MOVE_CUS_ORDERED / PICK_LOCK when locked.
//
//  * XREFS, read out of the shipped binary rather than assumed (build/patch_p6h.py's own scan of .text for
//    E8/E9 rel32 targets, 2026-09-04): there is exactly ONE reference to 0x546340 in .text - a `jmp` thunk at
//    RVA 0x53913 - and SIXTEEN calls to that thunk, two of them inside getDefaultTask (0x2991F9 the container
//    branch, 0x2992AD the cage branch). Hooking 0x546340 therefore catches every out-of-line caller.
//
//  * ONLY TWO OF THOSE SIXTEEN CALLERS ARE THE CLICK GATE (review-p6h HIGH-3). The other fourteen are
//    ProductionBuilding::captureSaveState and restoreSaveState, NavMeshGenerator::generateTaskBT (a worker
//    thread), RootObjectFactory::createBuilding, PlayerInterface::buildingSelected x6, DoorStuff::getGUIData,
//    setupMiningResourceLevel and two unnamed - none of which decision 40 reasoned about, and two of which
//    branch on the answer during ordinary load and save. The detour therefore remaps ONLY when the return
//    address is one of getDefaultTask's own two call sites, and every other caller gets orig's answer untouched.
//
//  * `UseableStuff::getMouseCursor` 0x546C30 and `DoorStuff::getMouseCursor` 0x547010 do NOT appear in that
//    caller list: both INLINE the same two reads (`getOwnerFaction()`, then `+0x250`). Until P6m that made a real
//    UI-versus-behaviour mismatch - under `shared` the CLICK on a locked peer box looted it while the CURSOR
//    still showed the pick-lock icon. Neither function has a single direct caller: each is reached only through
//    a vtable slot that points at a `jmp` thunk into its body (0x3BCBE for 0x546C30, four vtable slots;
//    0x4EC7E for 0x547010, one), so hooking the BODY catches every dispatch, exactly as the 0x546340 hook does.
//    Both are hooked below as PURE RETURN-VALUE REMAPS - orig is called, and only its ANSWER changes.
//
//  * SIX CLICK-HANDLER CALL SITES ARE ANSWERED TOO, SINCE P6U - AND SINCE P7C THE DOOR PANEL'S IS NOT
//    (review-p6u HIGH-1 and HIGH-3). P6u put SEVEN GUI return addresses in the set and described all seven as
//    presentation. Six of them are `PlayerInterface::buildingSelected` 0x7FBB40, which is NOT panel
//    construction: it picks the mouse cursor and IT ISSUES THE ORDER (addOrderSelectedCharacters 0x7F9280,
//    newPlayerTaskSelectedCharacters 0x7F9AB0, addTaskNearestSelectedCharacter 0x7FA2D0, playerMove 0x7F9CB0;
//    there is no datapanel call anywhere in the function). Those six STAY - a peer building clicking like ours
//    is what decision 40 asks for, and 0x7FBF92 is where a storage box's click is gated (the bullet below).
//    THE SEVENTH, 0x3044BF, IS OUT. It is `DoorStuff::getGUIData` 0x3040E0, which keeps the answer in
//    `r14b` and tests it four times; two of those blocks bind `DoorStuff::openButton` 0x546520 and
//    `DoorStuff::lockButton` 0x5465D0 as datapanel delegates. `lockButton` toggles `wantsToLock` (+0x384),
//    writes `DoorLock+0x20` and recomputes the navmesh gate code (updateGateCodeState 0x297250), and
//    `DoorLock::serialise` 0x29FF90 round-trips that into the building's own zone record - so answering that
//    one site puts a LOCK BUTTON ON THE OTHER PLAYER'S DOOR, and a press of it is a cross-player world-state
//    write with nothing on the wire to carry it. Until door locks are synced (E37) the peer's door panel stays
//    the stranger's, and the site is counted as `ownedByPeerDoorPanelPassedThrough` rather than left silent.
//    Note the route: the lock button hangs off getGUIData, NOT off buildingSelected - I scanned
//    0x7FBB40..0x7FC579 for every rel32 and every rip-relative displacement that could reach 0x5465D0 or its
//    thunk 0x51F6E and there are none - which is why the containment is this one constant and not one of the
//    six. The nine non-GUI callers - serialise, loadFromSerialise, the navmesh, createBuilding,
//    setupMiningResourceLevel and the two unnamed - still get the engine's own answer and are still counted as
//    `ownedByPeerPassedThrough`.
//
//  * WHICH CLASS A PLAYER'S STORAGE BOX IS HAS NEVER BEEN ESTABLISHED, AND IT DECIDES WHETHER THE CLICK GATE
//    EVER MATTERED FOR ONE (review-p6m HIGH-1; PROBE P029 measures it). The cursor remap reaches five classes
//    through the two hooked bodies; the click gate reaches exactly one of them, because slot 131
//    (`getDefaultTask`) is a DIFFERENT function in each. Read out of the shipped binary by an RTTI walk
//    plus a resolve of each vtable's slot-131 thunk (2026-09-04, the game was not launched):
//        StorageBuilding  vtable 0x16AF7A8  getDefaultTask 0x2AB390 = `B8 1A 00 00 00 C3` -> constant 0x1A
//        UseableStuff     vtable 0x16B11C8  getDefaultTask 0x2991F0 = THE GATED ONE
//        ResearchBuilding vtable 0x16B18C8  getDefaultTask 0x2ADDA0 = constant 0x57
//        TurretBuilding   vtable 0x16D2F28  getDefaultTask 0x4401B0 = constant 0x92
//        DoorStuff        vtable 0x16B0AB8  getDefaultTask 0x2ADBC0 = 0x48/0x49 by [this+0x380], no faction term
//        LightBuilding    vtable 0x16E9B58  getDefaultTask 0x2991F0 = THE GATED ONE (but its cursor is the
//                                            constant 0x14 at 0x546D30, so its own half of the pair is absent)
//    THREE OF THOSE ARE CONSTANT RETURNS WITH NO OWNERSHIP TERM AT ALL. P6U SHIPPED THE WRONG CONCLUSION FROM
//    THAT, AND P7C CORRECTS IT (review-p6u HIGH-2). The sentence this file used to carry - "if a player's
//    storage box is a StorageBuilding, the shared click gate has never applied to one" - is FALSE, and it was
//    already false in the commit that installed it. `StorageBuilding::getDefaultTask` really is a constant
//    with no ownership term; the ownership decision for a CLICK on one simply never lived there. IT LIVES AT
//    `PlayerInterface::buildingSelected` 0x7FBF92, which is one of the six sites answered above:
//        0x7FBF86  ff 90 18 04 00 00   call [rax+0x418]   ; vtable slot 131 -> 0x1A for a StorageBuilding
//        0x7FBF89  44 8b e8            mov  r13d,eax      ; the task is taken FIRST
//        0x7FBF92  e8 7c 79 85 ff      call 0x53913       ; ...and THEN the ownership question is asked
//        0x7FC18E  41 83 fd 1a         cmp  r13d,0x1A     ; the "ours" dispatcher handles the box task by name
//    SO THE `shared` REMAP DOES REACH PLAYER BOXES - through the click handler, not through getDefaultTask -
//    and review-p6m HIGH-1's practical concern is closed by code rather than by a run. What a run still owes
//    is the CLASS itself: PROBE P029 logs the box's vtable RVA against the table above, which is the half only
//    a run can supply. Read `ownedByPeerAnswered` (getDefaultTask's own two sites) accordingly: 0 there is the
//    EXPECTED reading for a StorageBuilding box, and `ownedByPeerAnsweredClick` is where its gate shows up.
//    ONE CAVEAT, AND IT IS NOT COUNTED (review-p6u MEDIUM-2): the "ours" dispatcher then runs an INLINED
//    ownership test at 0x7FC241 - `getOwnerFaction()` followed by `cmp qword ptr [rax+0x250],0` - which this hook
//    cannot reach, because it is not a call. If the `coop-peer` stand-in does not carry Faction+0x250 (that is
//    PROBE P028's bit, still unmeasured) the click still ends in a message rather than an order. So
//    `ownedByPeerAnsweredClick` climbing means THE GATE ANSWERED, not THE ORDER WENT OUT.
//
//  * `Building::owner` is +0x10 and its faction's string id is `Faction+0x240 -> GameData+0x58`. That string
//    is what a zone record carries under "owner faction ID", and it is what store.cpp's TranslateZoneOwners
//    swaps: a zone the OTHER game wrote has <my player faction id> rewritten to "coop-peer" before any
//    Building exists. Both real player factions carry the SAME string id on disk - which is exactly why the
//    swap has to exist - so on this game "coop-peer" IS the peer's player faction, and my own id is mine.
#include "policy.h"
#include "addresses.h"   /* P8h: kXxxRva below is filled from the address table, not hard-coded */
#include "store.h"
#include "playerfaction.h"
#include "net/session.h"          /* PlayerSlotOfKey: the requester's slot from the key its request arrived with */
#include "../common/slotwire.h"   /* stand1: coop-p<n> ids */
#include "team.h"                  /* T-546 step 4: the team index - a teammate's building opens to this player */
#include "zones.h"                 /* NearestBuildingWhere: the `team access` lever's building */
#include "../common/teameffect.h"  /* T-546 step 4: MemberOpens */
#include "../common/crimewire.h"   /* T-546 step 4b: SightStubBuild - the same cell stub crime.cpp's sight1 patch uses */
#include "../common/teamorders.h" /* T-546 step 7: the orders a teammate's character is not offered */
#include "peace.h"   /* T-546 (owner 512): the team set the isAllyOf / isEnemyOf detours answer from */
#include "relations.h"               /* T-942: the other player's side towards this game's player (friend), and its change count */
#include "../common/nametag.h"       /* T-942: kFriendly - the ally level */
#include "../common/thingaccess.h"   /* T-942: own / teammate / friend / stranger (owner 1187 a, 1188) */
#include "../common/reportlog.h"   /* T-1623: the [STEAL] take / window lines */
#include "../common/npcsense.h"      /* T-943: the NPC senses' and memory's player tests, their forms and the teammate list */
#include "game/GameWorld.h"       /* T-546 step 7: the `team orders` lever walks activeCharacters() */
#include "game/Faction.h"         /* T-1191: the `itemtest bfac` line names the building's faction (getName) */
#include "../common/rcgive.h"     /* T-1191: BFac / BFacText - that line's pure form */
#include "coop_log.h"
#include "hooks.h"   /* coop::AddHook (own MinHook) / HookStatus - same include items.cpp uses for its four hooks */
#include "speech.h"  /* T-737: TalkCursorHoverEnter / Leave - the talk cursor's test runs only inside characterSelected */
#include "../common/squadtownguard.h"   /* the site, the check and the stub for a squad with no town */
#include "../common/teamstub.h"   /* T-1128: the house / research bench sites' expected bytes and the teammate cells' write */
#include "../common/talkvisit.h"   /* whose place a talk's visit or attack comes to */
#include "towngen.h"              /* TownGenKeyOfWords: the [VISIT] line's town */
#include "../common/shopfallback.h"   /* T-1381 fix attempt 1: the shopping fallback refused in another player's town */
#include "../common/farmwire.h"   /* T-1128 HIGH 1: WorkerIsCopy / MineWorkerSkip - the copy worker's step skipped, as factory work */
#include "spawn.h"                /* T-1128 HIGH 1: FindSpawnedUid (address compares, any thread) */
#include "config.h"               /* T-1128 HIGH 1: RoleIsSingle (any thread) */
#include "replicate.h"            /* T-1167: IsDownedCharacter - the mod's one downed predicate (the trade's awake test) */
#include "tradewin.h"             /* T-1167: the TRADE window */
#include "playerstab.h"            /* T-1406: the PLAYERS tab's own invite rule and request (PlayersTabInvites / PlayersTabInviteSend) */
#include "../common/tradewin.h"   /* T-1167: the approved mock-up's words ("Out of trading range") */
#include "../common/tradewire.h"  /* T-1167 piece 2: the answers to the other player's ASK (tradew::Answer) */

#include "../common/takeone.h"    /* T-1199: cooptake1::DoorOpenRefuse / OpenRefuse / OtherPlayerOwner - the pure decisions */
#include "../common/raidroll.h"   /* T-1555 F2391: CampOwnerSlot - the owner slot of a raid campaign's target faction */
#include <Windows.h>
#include <intrin.h>   /* _ReturnAddress: which of OwnedByAPlayerFaction's sixteen callers is asking */
#include <sstream>
#include <cstdio>
#include <cmath>    /* T-1122: std::sqrt - the [RAIDCAMP] team-near line's distance */
#include <cstring>   /* strcmp: the stand-in guard compares the faction's OWN string id, not only its address */

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlAssaultSaid;   /* [RAIDCAMP] assault gate */
static swlogbudget::Gate s_rlInvSaid;   /* [POLICY] inv line */
static swlogbudget::Gate s_rlNodeLeftSaid;   /* [POLICY] T-1222 world-node left */
static swlogbudget::Gate s_rlPolicyL2353;   /* [POLICY] box open refused */
static swlogbudget::Gate s_rlTeamLeftSaid;   /* [POLICY] T-1250 teammate left */
static swlogbudget::Gate s_rlMoneyFree;   /* [POLICY] no-trade pair */
static swlogbudget::Gate s_rlTrSaid;   /* [POLICY] tr line */

namespace {

/* PS/PN rather than S/N: every module here keeps its own, and two identically named helpers reachable in one
   translation unit is the C2668 shape the project's build notes warn about. */
template <class T> std::string PS(const T& v) { std::ostringstream o; o << v; return o.str(); }
std::string PN(long long v) { char b[32]; sprintf(b, "%lld", v); return b; }
/* an RVA is unreadable in decimal: the sampled return addresses are printed the way every address in this
   project's notes is written, and -1 (never seen) is printed as such rather than as 0xFFFFFFFFFFFFFFFF. */
std::string PH(long long v) { if (v < 0) return std::string("-1"); char b[32]; sprintf(b, "0x%llX", (unsigned long long)v); return b; }

// the module's own copy, as every module here keeps one (identity.cpp's rule)
bool Plaus(const void* p) { return p != 0 && (uintptr_t)p > 0x10000 && (uintptr_t)p < 0x00007FFFFFFFFFFFull; }

const char* const kPeerSid = "coop-peer";   /* stand1: the protocol-67 id - a save may still carry it */
/* stand1 (docs/design-profiles1.md s2 Required 4): a stand-in BY ITS OWN RECORD ID - coop-p<n> (one per player slot), or a
   save's legacy coop-peer. The owner test asks this, not "is it the peer". */
bool IsStandInSid(const char* s) { return s != 0 && (coopslot::StandInSlotOfId(std::string(s)) >= 0 || std::strcmp(s, kPeerSid) == 0); }
/* `?isThePlayer@Building@@QEBA_NXZ` = RVA-table SLOT 1256 (RE_Kenshi\RVAs\Steam_1.0.65.br), asserted
   equal to this value by build/patch_p6r.py before it would edit a line of source; also verified by decompile,
   prologue read and an xref scan of .text. The header comment says why the number is kept here rather than
   resolved at runtime, and gives the one command that re-checks it. */
unsigned long long kOwnedByAPlayerFactionRva = 0; static coop::AddrReg kOwnedByAPlayerFactionRva_reg("OwnedByAPlayerFaction", &kOwnedByAPlayerFactionRva);   /* P8h: the address table fills this. Steam_1.0.65 0x546340 */

// THE TWO CALL SITES INSIDE UseableStuff::getDefaultTask 0x2991F0, AS RETURN ADDRESSES. Read out of the shipped
// kenshi_x64.exe on 2026-09-04 (PE section map + rel32 scan; the game was not launched):
//     0x2991F9: E8 15 A7 DB FF -> the thunk 0x53913 -> 0x546340   =>  returns to 0x2991FE   (container branch)
//     0x2992AD: E8 61 A6 DB FF -> the thunk 0x53913 -> 0x546340   =>  returns to 0x2992B2   (state-8 / lock branch)
// A five-byte E8 call returns to the byte after it, and the thunk is a bare tail `jmp` that adds no frame, so
// the address on the detour's stack is getDefaultTask's own. These are RVAs and are compared against
// _ReturnAddress() - g_base; a return address from anywhere else is a caller decision 40 never reasoned about.
static unsigned long long kGetDefaultTaskRet1 = 0; static coop::AddrReg kGetDefaultTaskRet1_reg("GetDefaultTaskRet1", &kGetDefaultTaskRet1);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x2991FE */
static unsigned long long kGetDefaultTaskRet2 = 0; static coop::AddrReg kGetDefaultTaskRet2_reg("GetDefaultTaskRet2", &kGetDefaultTaskRet2);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x2992B2 */

// THE SIX CLICK-HANDLER CALL SITES, AS RETURN ADDRESSES (P6u put seven here; P7c removed the door panel's -
// see kDoorPanelRetNotAnswered below and review-p6u HIGH-3). Same method and same binary as the two above -
// every one re-read out of the shipped kenshi_x64.exe, and every one cross-checked against the .pdata
// RUNTIME_FUNCTION table so "inside that function" is the unwind table's answer rather than a guess. All six
// lie inside `PlayerInterface::buildingSelected` 0x7FBB40..0x7FC579
// (?buildingSelected@PlayerInterface@@QEAA_NPEAVBuilding@@AEBVVector3@Ogre@@_N@Z, exports_all.txt:5445):
//     0x7FBB89: E8 85 7D 85 FF -> 0x53913  =>  returns to 0x7FBB8E   a `false` can report the click unconsumed
//     0x7FBC6F: E8 9F 7C 85 FF -> 0x53913  =>  returns to 0x7FBC74   after DoorStuff::isLocked - which cursor
//     0x7FBCE6: E8 28 7C 85 FF -> 0x53913  =>  returns to 0x7FBCEB   a `true` -> addOrderSelectedCharacters
//     0x7FBF92: E8 7C 79 85 FF -> 0x53913  =>  returns to 0x7FBF97   THE STORAGE-BOX CLICK GATE (header above)
//     0x7FC313: E8 FB 75 85 FF -> 0x53913  =>  returns to 0x7FC318   a `false` also needs Inventory::isEmpty
//     0x7FC345: E8 C9 75 85 FF -> 0x53913  =>  returns to 0x7FC34A   cursor 0x18 and a different order branch
// THIS FUNCTION IS NOT PANEL CONSTRUCTION. It picks the cursor and issues the order; it contains no datapanel
// call at all. Answering these six is what makes a peer building CLICK the way ours does under `shared`, which
// is decision 40's whole point - and it is a BEHAVIOUR change, which is how the register now describes it.
// THE NINE NON-GUI CALLERS STAY OUT, and that is the point of the gate: 0x2A2177 (captureSaveState), 0x2A24A1
// (restoreSaveState) - both run on ordinary load and save - 0x3CD74E (the navmesh, a worker thread),
// 0x57E565 (createBuilding), 0x29C792 (setupMiningResourceLevel) and the two unnamed. NEVER REMAP THOSE.
static unsigned long long kClickRets[6] = { 0, 0, 0, 0, 0, 0 };   /* stage 7/9: rows ClickRet1..6. Steam_1.0.65 0x7FBB8E 0x7FBC74 0x7FBCEB 0x7FBF97 0x7FC318 0x7FC34A */
static coop::AddrReg kClickRet1_reg("ClickRet1", &kClickRets[0]);
static coop::AddrReg kClickRet2_reg("ClickRet2", &kClickRets[1]);
static coop::AddrReg kClickRet3_reg("ClickRet3", &kClickRets[2]);
static coop::AddrReg kClickRet4_reg("ClickRet4", &kClickRets[3]);
static coop::AddrReg kClickRet5_reg("ClickRet5", &kClickRets[4]);
static coop::AddrReg kClickRet6_reg("ClickRet6", &kClickRets[5]);
/* review-p6u LOW-3: the count is DERIVED, never kept in step by hand - a constant added or removed above
   without editing a separate count would silently truncate the set or over-read the array. */
const unsigned int kClickRetCount = (unsigned int)(sizeof(kClickRets) / sizeof(kClickRets[0]));

// THE ONE GUI SITE THAT IS DELIBERATELY NOT ANSWERED (P7c; review-p6u HIGH-3). This is the return address
// inside `DoorStuff::getGUIData(DatapanelGUI*, int)` 0x3040E0..0x304E40:
//     0x3044BA: E8 54 F4 D4 FF -> 0x53913  =>  returns to 0x3044BF, then `44 0F B6 F0` movzx r14d,al
// The answer is KEPT in r14b and tested four times (0x3046EA / 0x30490F / 0x304B37 / 0x304D77). Two of those
// blocks bind datapanel delegates: 0x304914 `lea rbx,[rip-0x2EBCB7]` -> thunk 0x18C64 -> DoorStuff::openButton
// 0x546520, and 0x304D7C `lea rdi,[rip-0x2B2E15]` -> thunk 0x51F6E -> DoorStuff::lockButton 0x5465D0.
// ANSWERING IT WOULD PUT A LOCK BUTTON ON THE OTHER PLAYER'S DOOR. lockButton toggles wantsToLock (+0x384),
// writes DoorLock+0x20 and calls updateGateCodeState 0x297250 (which recomputes the navmesh gate code), and
// DoorLock::serialise 0x29FF90 writes lock level / locked / broken / hardness into the building's own
// GAMESTATE_BUILDING (0x23) record - the record store.cpp's TranslateZoneOwners carries between the games.
// There is no per-faction lock state in the engine's record and NOTHING on the wire syncs a door lock, so a
// press would be a cross-player world-state write with no arbitration. Until door locks are synced (E37) this
// site gets the engine's own answer and is counted as `ownedByPeerDoorPanelPassedThrough`.
static unsigned long long kDoorPanelRetNotAnswered = 0; static coop::AddrReg kDoorPanelRetNotAnswered_reg("DoorPanelRetNotAnswered", &kDoorPanelRetNotAnswered);   /* stage 7/9: Steam_1.0.65 0x3044BF.  NOT in kClickRets above, and must not be put back
    there without a door-lock sync on the wire (E37). It is named and counted rather than deleted so that the
    exclusion is a visible decision instead of an absence nobody can see. */

// The two cursor functions, and the cursor numbers they return. Every value below is read out of
// build/decomp_546c30.txt and build/decomp_547010.txt, not guessed - see the header comment.
unsigned long long kUseableCursorRva = 0; static coop::AddrReg kUseableCursorRva_reg("UseableCursor", &kUseableCursorRva);   /* P8h: the address table fills this. Steam_1.0.65 0x546C30 */   /* UseableStuff::getMouseCursor - body; vtable thunk 0x3BCBE */
unsigned long long kDoorCursorRva = 0; static coop::AddrReg kDoorCursorRva_reg("DoorCursor", &kDoorCursorRva);   /* P8h: the address table fills this. Steam_1.0.65 0x547010 */   /* DoorStuff::getMouseCursor    - body; vtable thunk 0x4EC7E */
const unsigned int kCursorOwnUse       = 0x9;      /* 0x546C30's answer for ANY player-faction-owned object, locked or not */
const unsigned int kCursorPickLock     = 0xF;      /* a STRANGER's locked object, in both functions */
const unsigned int kCursorLoot         = 0x18;     /* a stranger's lootable container (0x546C30) */
const unsigned int kCursorTypeEightNoContainer = 0xD;   /* 0x546C30, no container and type 8: nobody has characterised it */
const unsigned long long kCursorOwnLockedDoor = 0xE;    /* 0x547010's answer for MY OWN locked door */

uintptr_t g_base = 0;
void* g_peerFaction = 0;          // MAIN THREAD writes, the detour reads: a plain aligned pointer
int   g_peerIsPlayer = -1;        // P028's answer: -1 never observed
bool  g_p028Said = false, g_saidUnknown = false;

// the five the brief names, in this order: basePolicy[checks,allowedShared,allowedOwner,refusedOwner,locked]
volatile LONGLONG g_checks = 0, g_allowedShared = 0, g_allowedOwner = 0, g_refusedOwner = 0, g_locked = 0;
// and the ones that would otherwise be silent
volatile LONGLONG g_unknownEvaluated = 0, g_notPlayerOwned = 0, g_ownerUnreadable = 0, g_lockedRefusedFallback = 0,
                  g_ownedByPeerAnswered = 0, g_hookInstalled = 0;
// review-p6h HIGH-1: how many requests were judged as coming from a PEER because they arrived over the wire.
// It is the number that would have read 0 while the defect was live on a client game, since every request from
// the host took the local branch instead.
volatile LONGLONG g_policyRequesterFromPeer = 0;
// review-p6h HIGH-2: this game's own player faction sid could not be read (mineUnreadable), or the lookup
// resolved to the `coop-peer` stand-in itself (mineWasStandIn, review-p6h MEDIUM-3). Two causes, two counters,
// because one of them means "the read failed" and the other means "the read succeeded and returned the wrong
// faction", and they have different repairs.
// P6u / review-p6m MEDIUM-1: these three are now DISJOINT - one refusal increments exactly one of them, so
// they can be read straight off the report line without subtracting. `mineNotYetKnown` is the one that is not
// a failure at all: LocalPlayerFaction() resolved nothing, which is what a world still loading looks like.
volatile LONGLONG g_mineUnreadable = 0, g_mineWasStandIn = 0, g_mineNotYetKnown = 0;
// review-p6h HIGH-3, narrowed by P7c: an answer this hook WOULD have remapped, handed back unchanged because
// the caller is not in the answered set. Since P7c this is the NINE NON-GUI callers only - serialise,
// loadFromSerialise, the navmesh, createBuilding, setupMiningResourceLevel and the two unnamed. The door
// datapanel is also passed through but has its OWN counter (`ownedByPeerDoorPanelPassedThrough`), because a
// subset hidden inside a total is what review-p6m MEDIUM-1 had to be paid to unpick. The two RVAs below are
// the first two DISTINCT return addresses seen doing it, kept so a run can name the caller instead of
// guessing; -1 means never seen, and a synthetic 0 is never sampled (LOW-2). Written without allocation.
volatile LONGLONG g_ownedByPeerPassedThrough = 0;
volatile LONGLONG g_retSample1 = -1, g_retSample2 = -1;
// The cursor remap (the P6h mismatch, closed): answers changed, and the one answer deliberately NOT changed.
volatile LONGLONG g_cursorRemapped = 0, g_cursorOtherAnswer = 0, g_cursorHooks = 0;
// P7c / review-p6u HIGH-1 + MEDIUM-4: answers changed at the SIX `PlayerInterface::buildingSelected` sites.
// P6u called this `ownedByPeerAnsweredPanel` and split the seven GUI sites click-versus-panel, which was the
// WRONG SEAM: six of the seven are the click/cursor handler and exactly one is the door datapanel. The seam
// that matters is now the one the counters are on. THIS NUMBER MEANS "THE GATE ANSWERED", NOT "THE ORDER WENT
// OUT" - the ours-path for task 0x1A then runs an INLINED ownership test at 0x7FC241 that no hook can reach
// (review-p6u MEDIUM-2), so a click can still end in a message. Counting that would need a second hook on a
// mid-function address; it is owed, not silently implied.
volatile LONGLONG g_ownedByPeerAnsweredClick = 0;
/* doors1 (user decisions 2026-09-24, .modding/02-project-rules.md): under `shared` the "answer the other player's building
   as ours" remap now reaches STORAGE BOXES ONLY (StorageBuilding, the class P029 measured for a player's box) until the user
   decides boxes. Doors keep the owner's lock (no unlock button, no own-door task path for the other player: pick or break
   it), and beds, benches, research and turrets get the engine's stranger behaviour, as at an NPC faction's building. */
static unsigned long long kVtStorageBuilding = 0; static coop::AddrReg kVtStorageBuilding_reg("StorageBuildingVt", &kVtStorageBuilding);   /* stage 7/9: the address table fills this. Steam_1.0.65 0x16AF7A8 - the class table above */
volatile LONGLONG g_ownedByPeerStranger = 0, g_cursorStranger = 0, g_doorCursorStranger = 0;
/* review-doors1 2: the first two DISTINCT classes (vtable RVAs) that lost the remap, so a run names them. */
volatile LONGLONG g_strangerVt1 = -1, g_strangerVt2 = -1;
void PolicySampleStrangerVt(LONGLONG rva)
{
    if (rva == 0) return;
    if (g_strangerVt1 == (LONGLONG)-1) ::InterlockedCompareExchange64(&g_strangerVt1, rva, (LONGLONG)-1);
    if (g_strangerVt1 == rva) return;
    if (g_strangerVt2 == (LONGLONG)-1) ::InterlockedCompareExchange64(&g_strangerVt2, rva, (LONGLONG)-1);
}
/* review-doors1 4: the class test without PolicyVtableRvaPod's rttiOutOfImage count (the cursor hook runs every hovered
   frame and would swamp P029's counter). 0 = unreadable / outside the module. NO std::string (C2712). */
unsigned int PolicyVtableRvaQuietPod(void* obj);
// P7c / review-p6u HIGH-3: the door datapanel's site 0x3044BF, passed through on purpose. DISJOINT from
// `ownedByPeerPassedThrough` (which is now the nine non-GUI callers only), because a subset counter hidden
// inside a total is exactly the defect review-p6m MEDIUM-1 charged for. Every increment is one peer door whose
// datapanel was built with the STRANGER's answer, i.e. one door that did not offer its lock button.
volatile LONGLONG g_ownedByPeerDoorPanelPassedThrough = 0;
/* T-546 step 4 (decision 481): a teammate's building opens to this game's player whatever the policy and whatever its class.
   allowedMember: requests the gate allowed because requester and owner share a team; click / doorPanel / cursor / doorCursor:
   engine answers made "this player's own" for a teammate's building at the click sites, the door panel and the two cursors. */
volatile LONGLONG g_allowedMember = 0, g_memberClick = 0, g_memberDoorPanel = 0, g_memberCursor = 0, g_memberDoorCursor = 0;
volatile LONGLONG g_friendCursor = 0;   /* T-1241: an allowed friend's object (kit table, swaccess::CursorLikeOwn) shown with this player's own cursor */
volatile LONGLONG g_memberCursorOther = 0;   /* a teammate's type-8 useable with no container: counted, not remapped (as for anyone) */
/* T-1222 (owner 1444): a world resource node (an ore rock) is nobody's - allowedWorldNode: requests the gate allowed for one;
   click / cursor: engine answers made "this player's own" for one at the answered click sites and the useable cursor */
volatile LONGLONG g_allowedWorldNode = 0, g_worldNodeClick = 0, g_worldNodeCursor = 0;
// P7c / review-p6u MEDIUM-3: a vtable pointer, a Complete Object Locator or a TypeDescriptor that fell OUTSIDE
// this module's image, rejected by the P029 walk. It also counts the case where the image size itself could
// not be read - the walk fails CLOSED rather than falling back to a looser bound - and `imageSize` on the
// report line is what tells those two apart.
volatile LONGLONG g_rttiOutOfImage = 0;
// The module's real SizeOfImage, read out of the PE header once at InstallPolicy. 0 means the header could not
// be read, and the P029 walk then answers `unreadable` for everything.
unsigned int g_imageSize = 0;
// `ownedByPeerAnswered` USED TO BE THE CURSOR GAP'S ONLY NUMBER, on the reasoning that nothing in this plugin
// is ever called on an inlined cursor path so no code here could see the mismatch happen. P6m makes that false:
// the two cursor functions are hooked through their own bodies and `cursorRemapped` counts the answers changed
// there, so the gap has a real number instead of an upper bound. `ownedByPeerAnswered` now means only what its
// name says - answers this hook changed at getDefaultTask's two call sites.

// ---- pure SEH-guarded reads. No std::string is constructed in any function carrying __try (C2712). --------
int CopyStdStringPod(const void* s, char* buf, int cap)
{
    __try
    {
        const size_t len = *(const size_t*)((const char*)s + 0x10);
        const size_t res = *(const size_t*)((const char*)s + 0x18);
        const char* p = (res >= 16) ? *(const char* const*)s : (const char*)s;
        size_t n = len; if (n > (size_t)(cap - 1)) n = (size_t)(cap - 1);
        for (size_t i = 0; i < n; ++i) buf[i] = p[i];
        buf[n] = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
// Faction+0x240 -> GameData, GameData+0x58 -> the std::string stringID. 1 ok, 0 unreadable, -1 faulted.
int FactionSidPod(void* faction, char* buf, int cap)
{
    if (!Plaus(faction)) return 0;
    __try
    {
        const void* gd = *(const void* const*)((const char*)faction + 0x240);
        if (!Plaus(gd)) return 0;
        return CopyStdStringPod((const char*)gd + 0x58, buf, cap) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int IsPlayerFieldPod(void* faction, void** out)
{
    if (!Plaus(faction)) return 0;
    __try { *out = *(void**)((char*)faction + 0x250); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// The building's own getOwnerFaction (virtual slot +0x58). A door OVERRIDES it to forward to its parent building,
// which is why the virtual is called rather than +0x10 being read flat. (An earlier version of this comment
// named that override "DoorStuff::getOwnerFactionDirect 0x2AD6F0"; review-p6h LOW-5 read the bytes there and they are
// mid-instruction, not a prologue. Nothing uses the address - the virtual slot is what is called - so the name
// is dropped rather than replaced by another unverified one.)
typedef void* (*GetFactionVFn)(void*);
void* FactionOfBuildingPod(void* building)
{
    if (!Plaus(building) || ((uintptr_t)building & 7)) return 0;
    __try
    {
        void** vt = *(void***)building;
        if (!Plaus(vt)) return 0;
        void* fn = vt[0x58 / 8];
        if (!Plaus(fn)) return 0;
        return ((GetFactionVFn)fn)(building);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// THE ONE READER OF THIS GAME'S OWN PLAYER FACTION SID. Both the requester's identity and the building's
// classification need it, and review-p6h HIGH-2 is what happens when the same fact is read twice and the two
// reads disagree about what a failure means: the building read failed CLOSED and the local read failed OPEN,
// twelve lines apart. One reader, three distinguishable answers, and every caller uses the distinction.
//
//   1  read, and it is this game's own player faction
//   0  not readable - no faction manager, no player faction in it, or the string could not be read
//   2  READ, but it resolved to the `coop-peer` stand-in itself (review-p6h MEDIUM-3): LocalPlayerFactionImpl
//      returns the FIRST faction in the manager array with Faction+0x250 set, and PROBE P028 exists precisely
//      because the stand-in may be one of those. Array order almost certainly favours the real faction (it is
//      created at world load, the stand-in later), so this is expected to read 0 forever - which is exactly why
//      it is counted rather than assumed.
int LocalPlayerSidPod(char* buf, int cap)
{
    void* mine = (void*)coop::LocalPlayerFaction();   /* qualified: this helper sits in the anonymous namespace, so unqualified lookup does not reach coop:: from here */
    if (mine == 0) return 3;   /* P6u: NOTHING resolved - a distinct state, not a read failure. See below. */
    if (coop::IsStandInFaction((::Faction*)mine)) return 2;   /* stand1 fold (2b): ANY player's stand-in or a save's coop-peer, by address */
    if (FactionSidPod(mine, buf, cap) != 1) return 0;
    if (buf[0] == 0) return 0;
    // P6u / review-p6m MEDIUM-2: THE POINTER TEST ABOVE IS BLIND IN THE ONE WINDOW THAT MATTERS. g_peerFaction
    // is not set until PolicyNotePeerFaction runs, from playerfaction.cpp's CreatePeer - and a stand-in REUSED
    // from the save's records is already in the faction manager array before that. LocalPlayerFactionImpl
    // returns the FIRST faction in that array with Faction+0x250 set, so if the stand-in precedes the real
    // player faction it is what comes back, the address test cannot fire, and this function used to answer 1
    // with the "coop-peer" sid in `buf`. BasePolicyAllows then computes ownerIsPlayerSide with BOTH of its
    // terms equal to the same string, so THIS GAME'S OWN buildings classify as NPC-owned - which the policy
    // deliberately allows. That is review-p6h HIGH-2's fail-open, restored for the length of that window.
    // The sid has just been read, so the guard costs one strcmp and does not depend on g_peerFaction at all.
    if (IsStandInSid(buf)) return 2;   /* stand1: coop-p<n> (or a save's coop-peer) - a stand-in, by its own id */
    return 1;
}

void Bump(volatile LONGLONG* c, bool count) { if (count) ::InterlockedIncrement64(c); }
// ---- T-546 step 4 (decision 481): A TEAMMATE'S BASE -----------------------------------------------------------
// The slot of the player whose stand-in `faction` is: the stand-in table (a pointer compare), else the faction's own record id
// coop-p<n>; -1 for anything else. ANY THREAD.
// The slot a faction's own record id coop-p<n> names, -1 for any other id or an unreadable one. No heap: the id is read into a
// stack buffer and parsed in place (the hook runs on the navmesh worker too). ANY THREAD.
int RecordSlotPod(void* faction)
{
    char id[64]; id[0] = 0;
    if (FactionSidPod(faction, id, 64) != 1) return -1;
    const size_t pl = std::strlen(coopslot::kStandInPrefix);
    if (std::strncmp(id, coopslot::kStandInPrefix, pl) != 0 || id[pl] == 0) return -1;
    if (id[pl] == '0' && id[pl + 1] != 0) return -1;   /* no leading zero, as coopslot::ParseSlotNum */
    int n = 0;
    for (const char* p = id + pl; *p != 0; ++p)
    {
        if (*p < '0' || *p > '9') return -1;
        n = n * 10 + (*p - '0');
        if (n > coopslot::kSlotMax) return -1;
    }
    return n;
}
int StandInSlotAnyPod(void* faction)
{
    if (!Plaus(faction)) return -1;
    int s = coop::StandInSlotOf((::Faction*)faction);   /* pointer compares */
    if (s < 0) s = RecordSlotPod(faction);
    return s;
}
// This game's player is in a team (one load of the team index). ANY THREAD.
bool MineInTeam() { return coop::TeamNoOfSlotAnyThread(coop::MySlotForWire()) != 0; }
// `faction` (a building's owner) is the faction of a player who shares this game's player's team: a stand-in met this session or
// the coop-p<n> faction the save carries (by its record id, as MemberRequest reads the id). ANY THREAD.
bool TeammateFaction(void* faction)
{
    return coop::TeamSameAnyThread(coop::MySlotForWire(), StandInSlotAnyPod(faction));
}
// The cursor hooks' test: the object belongs to a teammate (nothing is read while this game's player is in no team).
bool CursorTeammateObject(void* self) { return MineInTeam() && TeammateFaction(FactionOfBuildingPod(self)); }
// A REQUEST (the item road's gate): the requester and the building's owner are two players who share a team. The slot of a
// faction id: coop-p<n> names n, this game's own player faction's id names this game's slot. Nothing about the building is
// read unless the requester is in a team. ANY CALLER.
bool MemberRequest(void* building, const std::string& requesterSid)
{
    const int me = coop::MySlotForWire();
    if (me < 0 || requesterSid.empty()) return false;
    char mine[160]; mine[0] = 0;
    const bool mineRead = LocalPlayerSidPod(mine, 160) == 1;
    int asker = coopslot::StandInSlotOfId(requesterSid);
    if (asker < 0 && mineRead && requesterSid == std::string(mine)) asker = me;
    if (asker < 0 || coop::TeamNoOfSlotAnyThread(asker) == 0) return false;
    char ownerSid[160]; ownerSid[0] = 0;
    if (FactionSidPod(FactionOfBuildingPod(building), ownerSid, 160) != 1 || ownerSid[0] == 0) return false;
    int owner = coopslot::StandInSlotOfId(std::string(ownerSid));
    if (owner < 0 && mineRead && std::strcmp(ownerSid, mine) == 0) owner = me;
    return swteam::MemberOpens(owner, asker, coop::TeamNoOfSlotAnyThread(owner), coop::TeamNoOfSlotAnyThread(asker));
}

// ---- the OwnedByAPlayerFaction hook -----------------------------------------------------------------------
typedef char (*OwnedByAPlayerFactionFn)(void*);
OwnedByAPlayerFactionFn orig_OwnedByAPlayerFaction = 0;

// Allocation-free: two aligned reads, one guarded virtual call, one interlocked add. It is called from sixteen
// sites, one of them on the navmesh worker thread, and one of decision 40's modes is the only reason it exists.
//
// ONLY `shared` ARMS IT. Under kPolicyUnknown a REQUEST is judged as shared (and says so), but the engine's own
// answer is left alone: unknown means no notebook process has spoken, and quietly opening the other player's
// locked buildings on the strength of silence is the one outcome this whole file exists to prevent. Under
// `owner` and `locked` the engine's answer stands too, by design - `locked` IS the engine's answer.
//
// AND ONLY EIGHT OF THE SIXTEEN CALLERS ARE ANSWERED (review-p6h HIGH-3, review-p6u HIGH-1/HIGH-3). Decision
// 40's justification was one function - UseableStuff::getDefaultTask, where this test short-circuits the whole
// storage-box branch - and the remap is still gated on _ReturnAddress(). The answered set is now getDefaultTask's
// OWN TWO call-site returns plus the SIX inside PlayerInterface::buildingSelected, which is the click/cursor
// handler and is where a StorageBuilding box's click gate actually lives (0x7FBF92). EVERYONE ELSE GETS ORIG'S
// ANSWER, and that deliberately includes DoorStuff::getGUIData's 0x3044BF: answering it hangs a LOCK button
// off the other player's door, which writes state no message carries (E37, door lock sync). Two of the nine
// (ProductionBuilding::captureSaveState and restoreSaveState) branch on the answer during ordinary load and
// save, and one runs on the navmesh worker thread; those must never be remapped.
// The faction test is done FIRST so the pass-through counter means exactly "an answer this hook would have
// changed" rather than "a caller that reached here" - the extra virtual getOwnerFaction() that costs (review-p6h
// LOW-6) is the price of the counter meaning what its name says.
// P7c: is this return address one of the SIX click-handler sites? A linear scan of six aligned constants - no
// allocation, no lock, and it runs only after the faction test has already said this is a peer building.
bool PolicyIsClickRet(uintptr_t rva)
{
    for (unsigned int i = 0; i < kClickRetCount; ++i)
        if (kClickRets[i] != 0 && rva == (uintptr_t)kClickRets[i]) return true;   /* an empty row is no caller */
    return false;
}
// review-p6u LOW-2, both halves. (1) A SYNTHETIC 0 is not a caller: the detour computes rva=0 when g_base is
// unset or the return address is below it, and sampling that made `ownedByPeerOtherCallerRva=0x0` read like a
// real RVA instead of "could not compute". (2) The CAS LOSER used to return without ever trying slot 2, so two
// threads arriving together could leave the second slot empty forever; it now falls through and re-reads.
void PolicySampleRet(LONGLONG rva)
{
    if (rva == 0) return;
    if (g_retSample1 == (LONGLONG)-1) ::InterlockedCompareExchange64(&g_retSample1, rva, (LONGLONG)-1);
    if (g_retSample1 == rva) return;
    if (g_retSample2 == (LONGLONG)-1) ::InterlockedCompareExchange64(&g_retSample2, rva, (LONGLONG)-1);
}
char detour_OwnedByAPlayerFaction(void* building)
{
    const void* ret = _ReturnAddress();
    const char a = orig_OwnedByAPlayerFaction(building);
    if (a != 0) return a;
    /* T-546 step 4 (decision 481): a TEAMMATE's building is answered as this player's own at the answered sites below (the click
       gate, the click handler, the door panel) whatever the policy and whatever its class. While this game's player is in no team
       nothing more is read than before; the caller is worked out first, so a caller that is never answered (the navmesh worker,
       serialise, createBuilding ...) costs the stand-in pointer compare it always did and never reaches the teammate test. */
    const uintptr_t base = g_base;
    const uintptr_t rva = (base != 0 && (uintptr_t)ret > base) ? ((uintptr_t)ret - base) : 0;
    const bool clickGate = (kGetDefaultTaskRet1 != 0 && rva == (uintptr_t)kGetDefaultTaskRet1)
                        || (kGetDefaultTaskRet2 != 0 && rva == (uintptr_t)kGetDefaultTaskRet2);   /* an empty row is no caller */
    const bool clickHandler = !clickGate && PolicyIsClickRet(rva);
    /* T-1222 (owner 1444): a world resource node (an ore rock) is nobody's - at the click gate and the click handler it opens for
       this player whatever the policy and the team, as single player opens a rock after its miner's claim (the claim itself is
       skipped, build.cpp detour_setfaction). The node test is made only at those sites (main thread); every other caller keeps
       orig's answer. */
    if (swaccess::NodeClickOpens(a, clickGate || clickHandler, (clickGate || clickHandler) ? coop::WorldNodeLiveAnyThread(building) : 0))
    {
        ::InterlockedIncrement64(&g_worldNodeClick);
        return 1;
    }
    const bool shared = coop::BasePolicyValue() == coop::kPolicyShared;
    const bool inTeam = MineInTeam();
    if (!inTeam && !shared) return a;
    const bool doorPanel = !clickGate && !clickHandler && kDoorPanelRetNotAnswered != 0 && rva == (uintptr_t)kDoorPanelRetNotAnswered;
    const bool answered = clickGate || clickHandler || doorPanel;
    if (!answered && !shared) return a;   /* a team never changes these callers' answer */
    void* const fac = FactionOfBuildingPod(building);
    const bool standIn = coop::IsStandInFaction((::Faction*)fac);   /* stand1 fold (2b): a save's coop-peer too - pointer compares */
    if (!answered)
    {
        if (standIn)
        {
            PolicySampleRet((LONGLONG)rva);
            ::InterlockedIncrement64(&g_ownedByPeerPassedThrough);
        }
        return a;
    }
    const bool member = inTeam && TeammateFaction(fac);   /* the answered sites only (main thread) */
    /* owner 1192 a: under `shared` every other player's box opens on a click, a stranger's included; whether a take from it shows
       stealing is the stealing decision's (the kit: a teammate's or an allowed friend's does not, a stranger's does) */
    if (!member && (!standIn || !shared)) return a;
    if (doorPanel)
    {
        // P7c: the door datapanel's own site is counted APART from the nine engine callers, so a run can say
        // how many times a peer door's panel was built with the stranger's answer - i.e. how many times the
        // lock button was NOT offered. The two are disjoint: one event increments exactly one of them.
        /* T-546 step 4: a teammate's door panel offers this player the owner's buttons - open and lock. A lock press is this
           player's own lockButton, which doors.cpp sees and sends to the other games (T-160). */
        if (member) { ::InterlockedIncrement64(&g_memberDoorPanel); return 1; }
        ::InterlockedIncrement64(&g_ownedByPeerDoorPanelPassedThrough);
        return a;
    }
    /* T-546 step 4: a teammate's building of any class - doors, boxes, beds, benches, turrets - is this player's own */
    if (member) { ::InterlockedIncrement64(&g_memberClick); return 1; }
    /* doors1: only a storage box is answered as ours; every other class of the other player's building keeps the
       engine's stranger answer. The vtable is read here, where the building is known live (a click site, main thread). */
    {
        const unsigned int vt = PolicyVtableRvaQuietPod(building);
        if (vt != kVtStorageBuilding) { ::InterlockedIncrement64(&g_ownedByPeerStranger); PolicySampleStrangerVt((LONGLONG)vt); return a; }
    }
    // P7c: the click HANDLER's answers are counted apart from the click GATE's. If `ownedByPeerAnsweredClick`
    // reads 0 while `cursorRemapped` climbs, the handler is not being reached at all. And for a StorageBuilding
    // box it is `ownedByPeerAnsweredClick`, not `ownedByPeerAnswered`, that its click gate shows up in - the
    // box task is a constant read at 0x7FBF86 and the ownership question is asked afterwards, at 0x7FBF92.
    if (clickHandler) ::InterlockedIncrement64(&g_ownedByPeerAnsweredClick);
    else ::InterlockedIncrement64(&g_ownedByPeerAnswered);
    return 1;
}

// ---- the two getMouseCursor hooks: what the CURSOR says, made to match what the CLICK does ----------------
//
// P6h shipped the click side and disclosed the mismatch: under `shared` a locked peer box looted on click while
// the cursor still showed pick-lock, because both cursor functions inline the ownership test and the 0x546340
// hook cannot reach them. These two detours close it WITHOUT touching a lock or any other engine state: orig is
// called, and only the number it returns is changed, only under `shared`, and only when the object's faction is
// the coop-peer stand-in. If either hook fails to install the cursor simply behaves as it did in P6h.
typedef unsigned int (*UseableCursorFn)(void*);          /* 0x546C30 returns a 32-bit enum (decomp: undefined4) */
typedef unsigned long long (*DoorCursorFn)(void*);       /* 0x547010's return is 64-bit in the decompile; carried whole so an unremapped answer is returned byte-for-byte */
UseableCursorFn orig_UseableCursor = 0;
DoorCursorFn    orig_DoorCursor    = 0;

bool CursorIsPeerObject(void* self)
{
    if (coop::BasePolicyValue() != coop::kPolicyShared) return false;
    return coop::IsStandInFaction((::Faction*)FactionOfBuildingPod(self));   /* stand1 fold (2b) */   /* stand1: ANY player's stand-in (owner 1192 a: a stranger's too) */
}
// 0xF (a stranger's locked box) and 0x18 (a stranger's lootable container) both become 9, which is what the
// engine itself returns for a box a player faction owns - it returns it BEFORE consulting the lock at all, so
// the same answer covers the locked and the unlocked peer box, and it is exactly what the click now does.
unsigned int detour_UseableCursor(void* self)
{
    const unsigned int a = orig_UseableCursor(self);
    if (a != kCursorPickLock && a != kCursorLoot && a != kCursorTypeEightNoContainer) return a;
    /* T-1222 (owner 1444): a world resource node (an ore rock) shows this player's own cursor, as its click now opens it - the
       stranger's loot / pick-lock answers only; a type-8 answer stays as it is (below) */
    if (swaccess::NodeClickOpens(0, a != kCursorTypeEightNoContainer, (a != kCursorTypeEightNoContainer) ? coop::WorldNodeLiveAnyThread(self) : 0))
    {
        ::InterlockedIncrement64(&g_worldNodeCursor);
        return kCursorOwnUse;
    }
    const bool mate = CursorTeammateObject(self);   /* T-546 step 4: a teammate's object of any class, whatever the policy */
    /* T-1241 (run T2056): an allowed friend's object (the kit table's class, as the take's stealing decision reads it) is shown as a
       teammate's - one answer for the cursor and the take (swaccess::CursorLikeOwn) */
    const bool member = swaccess::CursorLikeOwn(mate, mate ? (int)swaccess::kTeam : coop::PolicyKitClassOf(FactionOfBuildingPod(self)));
    if (!member && !CursorIsPeerObject(self)) return a;
    if (!member)
    {
        const unsigned int vt = PolicyVtableRvaQuietPod(self);   /* doors1: boxes only */
        if (vt != kVtStorageBuilding) { ::InterlockedIncrement64(&g_cursorStranger); PolicySampleStrangerVt((LONGLONG)vt); return a; }
    }
    if (a == kCursorTypeEightNoContainer)
    {
        // A type-8 useable with no container and no lock. An own one answers 9, so this IS a mismatch - but
        // nothing has characterised what such an object is, and remapping an answer we cannot name is how a UI
        // stops matching behaviour. Counted, not changed; the register carries it as the residual.
        ::InterlockedIncrement64(mate ? &g_memberCursorOther : &g_cursorOtherAnswer);
        return a;
    }
    ::InterlockedIncrement64(mate ? &g_memberCursor : (member ? &g_friendCursor : &g_cursorRemapped));
    return kCursorOwnUse;
}
// A door's own locked answer is 0xE and a stranger's is 0xF; both sides answer 0xC unlocked. UNTIL doors1 the 0xF was
// remapped to 0xE under `shared`; since the user's decision (2026-09-24: the owner's lock holds) it is only counted.
unsigned long long detour_DoorCursor(void* self)
{
    const unsigned long long a = orig_DoorCursor(self);
    if (a != (unsigned long long)kCursorPickLock) return a;
    /* T-546 step 4 (decision 481): a teammate's locked door shows this player's own locked-door cursor, whatever the policy */
    if (CursorTeammateObject(self)) { ::InterlockedIncrement64(&g_memberDoorCursor); return kCursorOwnLockedDoor; }
    if (!CursorIsPeerObject(self)) return a;
    /* doors1 (user decision 2026-09-24): the other player's locked door keeps the stranger's pick-lock cursor - the owner's
       lock holds; they pick or break it. Counted, never remapped. */
    ::InterlockedIncrement64(&g_doorCursorStranger);
    return a;
}

// P7c / review-p6u MEDIUM-3: THE REAL SizeOfImage, out of our own PE header, once. The P029 walk used to bound
// itself with a literal 0x08000000, which is 3.6x the module - it admitted ~93 MB of address space past the
// end of kenshi_x64.exe, so a vtable belonging to another loaded module could come back as a "kenshi_x64.exe
// RVA" and invite comparison against the six-vtable table in the log line. Measured on the shipped exe
// (2026-09-04, the game was not launched): e_lfanew = 0x130, PE00, optional-header magic 0x20B (PE32+),
// SizeOfImage = 0x232C000 at optional-header + 0x38. Every offset below is asserted before it is used, and the
// whole read is inside __try, so a header that is not what we expect yields 0 and the walk then refuses
// everything - fail CLOSED, and visibly, because `imageSize` is on the report line.
// NO std::string IS CONSTRUCTED HERE (C2712), and there is no C++11 in it.
unsigned int PolicySizeOfImagePod(uintptr_t base)
{
    if (base == 0) return 0;
    __try
    {
        if (*(const unsigned short*)base != 0x5A4Du) return 0;                    /* 'MZ' */
        const long lfanew = *(const long*)(base + 0x3C);
        if (lfanew <= 0 || lfanew > 0x10000) return 0;
        const uintptr_t nt = base + (uintptr_t)lfanew;
        if (*(const unsigned int*)nt != 0x00004550u) return 0;                    /* 'PE\0\0' */
        if (*(const unsigned short*)(nt + 0x18) != 0x020Bu) return 0;             /* PE32+ optional header */
        const unsigned int sz = *(const unsigned int*)(nt + 0x18 + 0x38);         /* SizeOfImage */
        if (sz < 0x1000u) return 0;
        return sz;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

}   // namespace

namespace coop {

// T-805: the build gate's member test - the cursor hooks' own (MineInTeam, then TeammateFaction). ANY THREAD.
bool PolicyTeammateFaction(void* faction) { return faction != 0 && MineInTeam() && TeammateFaction(faction); }

// ---- PROBE P029: WHICH CONCRETE CLASS IS THIS BUILDING? -------------------------------------------------
//
// review-p6m HIGH-1's open leg. The click gate reaches ONE class and the cursor remap reaches five, and
// nothing in the repo says which of them a player-built storage container actually is - items.cpp identifies a
// box by `UseableStuff+0x430` and by `HandleManager::getBuilding_UseableStuff`, both of which accept every
// subclass. The answer decides what `ownedByPeerAnswered == 0` MEANS in a run's report.
//
// TWO READS, AND THE SPLIT BETWEEN THEM IS DELIBERATE.
//   PolicyVtableRvaPod    reads the object's vtable POINTER. It touches the building, so it is called where
//                         the building is known live - in items.cpp's box detour, beside the instance id and
//                         the position that are read there for exactly this reason (by the time the drain
//                         runs, the object may be gone).
//   PolicyClassNamePod    takes the RVA and reads NOTHING but this module's own image: a vtable lives in
//                         .rdata, which is never freed, so the name can be resolved at LOG time long after the
//                         building itself has been destroyed. That is what keeps the probe off the
//                         use-after-free path this file's neighbours have already paid for twice.
//                         SINCE P7C THAT SENTENCE IS ENFORCED RATHER THAN ASSERTED (review-p6u MEDIUM-3): the
//                         bound is the module's real SizeOfImage, and the Complete Object Locator pointer is
//                         bounded to the image too - it used to be checked only by `Plaus`, a canonical
//                         user-space test that would happily follow a garbage vtable to arbitrary heap.
//                         Everything rejected is counted as `rttiOutOfImage`.
//
// The RTTI shape, for anyone reading this without the MSVC layout to hand: vtable[-1] is a pointer to the
// Complete Object Locator; its first dword is the signature (1 on x64), and the dword at +12 is the RVA of the
// TypeDescriptor, whose name begins at +0x10 and reads `.?AV<ClassName>@@`. Every step is guarded and the whole
// walk sits inside __try, so a garbage vtable yields "unreadable" and never a fault. NO std::string IS
// CONSTRUCTED IN EITHER FUNCTION - both carry __try, and that is the C2712 rule this project's build notes name.
/* P7c / review-p6u MEDIUM-3. The bound is the module's REAL SizeOfImage (0x232C000 on the shipped exe), read
   from the PE header at InstallPolicy by PolicySizeOfImagePod. The literal it replaced, 0x08000000, was 3.6x
   the image. A 0 here means the header could not be read and the walk refuses everything - the safe direction,
   and `imageSize` on the report line says which of the two a zero answer was. */
unsigned int PolicyImageRvaCap() { return g_imageSize; }

unsigned int PolicyVtableRvaPod(void* obj)
{
    if (!Plaus(obj) || ((uintptr_t)obj & 7) || g_base == 0) return 0;
    const uintptr_t imgCap = (uintptr_t)PolicyImageRvaCap();
    __try
    {
        const uintptr_t vt = (uintptr_t)*(void**)obj;
        if (vt <= g_base) return 0;
        const uintptr_t rva = vt - g_base;
        if (imgCap == 0 || rva >= imgCap) { ::InterlockedIncrement64(&g_rttiOutOfImage); return 0; }
        return (unsigned int)rva;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

}   // namespace coop (briefly: the quiet reader lives beside the counting one but in the file's anonymous scope)
namespace {
unsigned int PolicyVtableRvaQuietPod(void* obj)
{
    if (!Plaus(obj) || ((uintptr_t)obj & 7) || g_base == 0 || g_imageSize == 0) return 0;
    __try
    {
        const uintptr_t vt = (uintptr_t)*(void**)obj;
        if (vt <= g_base || vt - g_base >= (uintptr_t)g_imageSize) return 0;
        return (unsigned int)(vt - g_base);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
}   // namespace
namespace coop {

int PolicyClassNamePod(unsigned int vtRva, char* buf, int cap)
{
    if (buf == 0 || cap < 8) return 0;
    buf[0] = 0;
    if (vtRva == 0 || g_base == 0) return 0;
    /* P7c / review-p6u MEDIUM-3: every RVA below is bounded by the module's REAL SizeOfImage. `imgCap` is
       deliberately NOT called `cap` - that name is this function's BUFFER capacity, and shadowing it would
       silently re-bound the copy loop below. imgCap == 0 means the PE header could not be read, and the walk
       then refuses everything rather than falling back to a looser bound. */
    const uintptr_t imgCap = (uintptr_t)PolicyImageRvaCap();
    if (imgCap == 0 || (uintptr_t)vtRva < 8 || (uintptr_t)vtRva >= imgCap) { ::InterlockedIncrement64(&g_rttiOutOfImage); return 0; }
    __try
    {
        const char* const vt = (const char*)(g_base + (uintptr_t)vtRva);
        const char* const col = *(const char* const*)(vt - 8);
        if (!Plaus(col)) return 0;
        /* The COL must live in THIS module too. `Plaus` only says "a canonical user-space address", which would
           follow a garbage vtable to arbitrary committed heap; the signature and `.?AV` tests make a false
           positive unlikely, not impossible. Bounded here, and the rejection is counted. */
        if ((uintptr_t)col < g_base || (uintptr_t)col + 16 > g_base + imgCap) { ::InterlockedIncrement64(&g_rttiOutOfImage); return 0; }
        if (*(const unsigned int*)col != 1u) return 0;   /* the x64 COL signature; anything else is not one */
        const unsigned int ptd = *(const unsigned int*)(col + 12);
        const uintptr_t nameRva = (uintptr_t)ptd + 0x10;
        if (ptd == 0 || nameRva + 4 > imgCap) { ::InterlockedIncrement64(&g_rttiOutOfImage); return 0; }
        const char* const n = (const char*)(g_base + nameRva);
        if (n[0] != '.' || n[1] != '?' || n[2] != 'A' || n[3] != 'V') return 0;
        int i = 0;
        /* the copy stops at the buffer, at the NUL, OR at the end of the image - whichever comes first. */
        while (i < cap - 1 && nameRva + (uintptr_t)i < imgCap && n[i] != 0) { buf[i] = n[i]; ++i; }
        buf[i] = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { buf[0] = 0; return 0; }
}

/* ---- T-546 step 4b (decision 481): A TEAMMATE'S BOX OPENS ON A PLAIN CLICK --------------------------------------------------
   PlayerInterface::buildingSelected 0x7FBB40, after the click handler's ownership question at 0x7FBF92 (answered "own" for a
   teammate's building by the hook above) and with the box task 0x1A, tests the box's owner once more, inline, where no hook can
   reach (Confirmed by capstone on both Steam builds, 1.0.65 shown):
     0x7FC22D  call [rax+0x2F0] ; cmp eax, 9 ; jne LOOT          a type-9 object...
     0x7FC23E  call [rax+0x58]                                   ...its owner faction (rax)
     0x7FC241  48 83 B8 50 02 00 00 00   cmp qword [rax+0x250], 0   has a PlayerInterface?
     0x7FC249  75 5F                     jne 0x7FC2AA (LOOT: the loot order, task 0x1A, addTaskNearestSelectedCharacter)
     0x7FC24B  ...                       else "Hold down the ALT key to steal items"
   A stand-in has no PlayerInterface (it is not the player faction here), so a teammate's box answered "own" still ended in the
   steal line. THE FIX, the smallest sound road: the 8-byte compare is replaced (E9 rel32 + 3 NOPs) by a jump to a stub on a page of
   its own - crime.cpp's sight1 stub, built by the same pure coopcrime::SightStubBuild - which re-does the compare (ZF=0 for a
   player faction, exactly as before), else compares the owner against CELLS holding this game's teammates' factions (ZF=0 on a
   match: the jne takes the loot road), else re-does the compare (ZF=1: the steal line, as before), and jumps back to the jne,
   which stays where it is. It reads only rax and its own page, calls nothing and touches no other register. The cells are written
   by the main thread (PolicyTeammateFactions, from team.cpp) only when they change; empty while this game's player is in no team,
   so nothing changes for anyone else. Not giving the stand-in a PlayerInterface: that pointer makes the engine treat a faction
   as THE player's (LocalPlayerFaction, every isPlayer test) - far wider than this one test. Written once at InstallPolicy (the
   preload stage). The click handler only runs on the main thread. */
namespace {
unsigned long long kBoxOwnerTestRva = 0; static AddrReg kBoxOwnerTestRva_reg("BuildingSelectedBoxOwnerTest", &kBoxOwnerTestRva);   /* Steam_1.0.65 0x7FC241 - a patch site, not a function */
const unsigned char kBoxTestOrig[10] = { 0x48, 0x83, 0xB8, 0x50, 0x02, 0x00, 0x00, 0x00, 0x75, 0x5F };
const int kBoxCells = 16;              /* a team's other players (swteam::kMaxMembers + 1 players at most) */
const size_t kBoxCellsOff = 0x400;     /* off the stub's cache line, as sight1 */
struct BoxCells { volatile LONG64 hits; void* volatile cell[kBoxCells]; };   /* hits at +0, cell k at +8+8k (SightStubBuild's layout) */
typedef char kBoxCellsCoverTeam[(kBoxCells >= (int)swteam::kMaxMembers + 1) ? 1 : -1];
typedef char kBoxStubBeforeCells[(50 + 13 * kBoxCells <= (int)kBoxCellsOff) ? 1 : -1];
typedef char kBoxCellsInPage[((int)kBoxCellsOff + 8 + 8 * kBoxCells <= 0x1000) ? 1 : -1];
BoxCells* g_boxCells = 0;
const char* g_boxWhy = "not tried";
int g_boxHeld = 0;
int BoxReadPod(const void* p, unsigned char* out, size_t n) { __try { std::memcpy(out, p, n); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
void* BoxAllocNear(uintptr_t site)   /* a page within a rel32 jump of the site, searched downward in 64 KB steps (crime.cpp's SightAllocNear) */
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
/* the 8-byte owner test `cmp qword [rax+0x250], 0` at `site` (`orig` = it and the 2-byte jcc after it, which stays) replaced by a
   jump to the sight stub for that test on a page of its own; outCells / outWhy get the result */
int Test8Patch(uintptr_t site, const unsigned char* orig, BoxCells*& outCells, const char*& outWhy)
{
    unsigned char now[10];
    if (!BoxReadPod((const void*)site, now, 10)) { outWhy = "the site could not be read"; return 0; }
    if (std::memcmp(now, orig, 10) != 0) { outWhy = "the 10 bytes at the site are not the expected test (another mod?)"; return 0; }
    unsigned char* stub = (unsigned char*)BoxAllocNear(site);
    if (stub == 0) { outWhy = "no page for the stub within a jump of the site"; return 0; }
    const long long rel = (long long)((intptr_t)stub - (intptr_t)(site + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(stub, 0, MEM_RELEASE); outWhy = "the stub page is out of jump range"; return 0; }
    BoxCells* cells = (BoxCells*)(stub + kBoxCellsOff);
    for (int k = 0; k < kBoxCells; ++k) cells->cell[k] = 0;
    cells->hits = 0;
    if (coopcrime::SightStubBuild(stub, (unsigned long long)site, kBoxCells, (int)kBoxCellsOff) != 50 + 13 * kBoxCells)
    { ::VirtualFree(stub, 0, MEM_RELEASE); outWhy = "the stub came out at an unexpected length"; return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), stub, 0x1000);
    unsigned char patch[8];
    patch[0] = 0xE9;
    const int rel32 = (int)rel;
    std::memcpy(patch + 1, &rel32, 4);
    patch[5] = patch[6] = patch[7] = 0x90;
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)site, 8, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(stub, 0, MEM_RELEASE); outWhy = "VirtualProtect refused"; return 0; }
    std::memcpy((void*)site, patch, 8);
    DWORD ignored = 0;
    ::VirtualProtect((void*)site, 8, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, 8);
    outCells = cells;
    outWhy = "patched";
    return 1;
}
int BoxTestPatch(uintptr_t site) { return Test8Patch(site, kBoxTestOrig, g_boxCells, g_boxWhy); }

/* ---- T-923 (owner 919, F1038): A TEAMMATE'S OUTPOST DOES NOT REFUSE THIS PLAYER'S BUILDING AS "TOO CLOSE TO ANOTHER TOWN" ---------
   The build cursor's near-town rule (the preview's vt+0xC8, 0x4DAFB0) puts the town it found near the cursor in preview+0x90, then
   exempts it only when that town's faction is a player faction (Read, capstone on both Steam builds, 1.0.65 shown; 1.0.68 0x4DBCA2):
     0x4DB20F  call [rax+0x58]                                    the town's faction (rax; null-checked by the same call at 0x4DB1FD)
     0x4DB212  48 39 98 50 02 00 00   cmp qword [rax+0x250], rbx  its PlayerInterface* against rbx (= 0: xor r15d,r15d / mov ebx,r15d
                                                                  at 0x4DAFFA, never written again before here; calls keep rbx)
     0x4DB219  74 07                  je 0x4DB222                 EQUAL (ZF=1): no PlayerInterface - not a player: the town is kept
     0x4DB21B  4C 89 BE 90 00 00 00   mov [rsi+0x90], r15         NOT EQUAL (ZF=0): a player faction - the town is forgotten (r15 = 0)
     0x4DB222  mov rcx,[rsi+0x90] ; test ; je ...                 no town left: nothing refuses, the player's own road
   So at this site ZF=0 means "a player": the same polarity as the sight / box stubs (their jne / je read ZF=0 as a player). A
   teammate's outpost town is shown here under that teammate's stand-in faction (build.cpp's outpost town, F1038), which has no
   PlayerInterface, so the teammate's building was refused. THE FIX: the 7-byte compare is replaced (E9 rel32 + 2 NOPs, ending at the
   je) by a jump to coopcrime::SightStubBuild's stub built with THIS compare's own 7 bytes: it re-does the compare (a player faction:
   ZF=0, as before), else compares the faction against cells holding this game's teammates' factions (a match: `cmp rax, 0` with
   rax non-zero, so ZF=0 - the player's answer, the town is forgotten, counted in hits), else re-does the compare (ZF=1, as before),
   and jumps back to the je at site + 7. Every other flag the je does not read. It reads only rax, rbx and its own page, calls
   nothing and writes no register. The cells are the box stub's (PolicyTeammateFactions, main thread, only when they change: this
   game's current teammates' stand-ins, empty with no team, so a player who left the team stops matching at the next table change);
   any thread may run the stub (the preview runs on the main thread). Not giving the stand-in a PlayerInterface: see the box test above.
   Written once at InstallPolicy (the preload stage). Only this site: the preview's other faction test (0x4DB234, for a town it keeps)
   is never reached for a town forgotten here. */
unsigned long long kNearTownTestRva = 0; static AddrReg kNearTownTestRva_reg("PreviewTownOwnerTest", &kNearTownTestRva);   /* Steam_1.0.65 0x4DB212 - a patch site, not a function */
const unsigned char kNearTownOrig[9] = { 0x48, 0x39, 0x98, 0x50, 0x02, 0x00, 0x00, 0x74, 0x07 };   /* the compare, then its je */
const int kNearTownTestLen = 7;
typedef char kNearStubBeforeCells[(2 * kNearTownTestLen + 34 + 13 * kBoxCells <= (int)kBoxCellsOff) ? 1 : -1];
BoxCells* g_nearCells = 0;
const char* g_nearWhy = "not tried";
int g_nearHeld = 0;
int NearTownTestPatch(uintptr_t site)
{
    unsigned char now[9];
    if (!BoxReadPod((const void*)site, now, 9)) { g_nearWhy = "the site could not be read"; return 0; }
    if (std::memcmp(now, kNearTownOrig, 9) != 0) { g_nearWhy = "the 9 bytes at the site are not the expected test (another mod?)"; return 0; }
    unsigned char* stub = (unsigned char*)BoxAllocNear(site);
    if (stub == 0) { g_nearWhy = "no page for the stub within a jump of the site"; return 0; }
    const long long rel = (long long)((intptr_t)stub - (intptr_t)(site + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(stub, 0, MEM_RELEASE); g_nearWhy = "the stub page is out of jump range"; return 0; }
    BoxCells* cells = (BoxCells*)(stub + kBoxCellsOff);
    for (int k = 0; k < kBoxCells; ++k) cells->cell[k] = 0;
    cells->hits = 0;
    if (coopcrime::SightStubBuild(stub, (unsigned long long)site, kBoxCells, (int)kBoxCellsOff, kNearTownOrig, kNearTownTestLen)
        != coopcrime::SightStubLenFor(kNearTownTestLen, kBoxCells))
    { ::VirtualFree(stub, 0, MEM_RELEASE); g_nearWhy = "the stub came out at an unexpected length"; return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), stub, 0x1000);
    unsigned char patch[kNearTownTestLen];
    patch[0] = 0xE9;
    const int rel32 = (int)rel;
    std::memcpy(patch + 1, &rel32, 4);
    patch[5] = patch[6] = 0x90;
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)site, kNearTownTestLen, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(stub, 0, MEM_RELEASE); g_nearWhy = "VirtualProtect refused"; return 0; }
    std::memcpy((void*)site, patch, kNearTownTestLen);
    DWORD ignored = 0;
    ::VirtualProtect((void*)site, kNearTownTestLen, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, kNearTownTestLen);
    g_nearCells = cells;
    g_nearWhy = "patched";
    return 1;
}

/* ---- T-923 (decision 967): A GROUPED CONFIRM TAKES A TEAMMATE'S OUTPOST AS THE GROUP'S PLAYER TOWN ----------------------------
   The placement confirm 0x4DA6F0 picks each piece's town (0x4D6300, preview+0x90; build.cpp's town pick lets it be a teammate's
   outpost town), then keeps as the group's town the town of any piece whose faction is a player faction (Read, capstone on both
   Steam builds, 1.0.65 shown; 1.0.68 0x4DB333):
     0x4DA8A0  call [rax+0x58]                               the piece's town's faction (rax)
     0x4DA8A3  48 83 B8 50 02 00 00 00   cmp qword [rax+0x250], 0   its PlayerInterface*
     0x4DA8AB  74 07                     je 0x4DA8B4                 no PlayerInterface: not taken
     0x4DA8AD  4C 8B AF 90 00 00 00      mov r13, [rdi+0x90]         a player's town: the group's town (r13)
   The group's town is given to every piece of the group that asked for one and got none (a piece far from any town); with none, the
   confirm takes this player's nearest player town within 16000 (0x926F70, which only counts PlayerInterface factions) or founds
   'Your Outpost' at the pieces' centre. So a group one of whose pieces joined a teammate's outpost and another found no town would
   split: the far piece into another town or a new outpost. THE FIX: the box test's stub (the same 8-byte test, the same cells): a
   teammate's stand-in faction answers ZF=0, as a player's - the teammate's town becomes the group's town; every other faction as
   before. The stub reads only rax and its own page; the cells are written with the others (PolicyTeammateFactions), empty with no
   team. Written once at InstallPolicy. The confirm runs on the main thread. */
unsigned long long kGroupTownTestRva = 0; static AddrReg kGroupTownTestRva_reg("PlacementGroupTownTest", &kGroupTownTestRva);   /* Steam_1.0.65 0x4DA8A3 - a patch site, not a function */
const unsigned char kGroupTownOrig[10] = { 0x48, 0x83, 0xB8, 0x50, 0x02, 0x00, 0x00, 0x00, 0x74, 0x07 };
BoxCells* g_groupCells = 0;
const char* g_groupWhy = "not tried";
int g_groupHeld = 0;

/* ---- T-1128 (owner 1188, 1194 a): A TEAMMATE'S HOUSE TAKES THIS PLAYER'S BUILDING PIECES ---------------------------------------
   The place test 0x4DAFB0 asks the host test 0x4D5F30 whether a piece placed inside a building may go there; for a building owned
   by a faction the test answers 1 only when that faction is a player faction (Read, build/decomp_4d5f30.txt:93-95; capstone on both
   Steam builds, 1.0.65 shown, 1.0.68 0x4D6CB2 the same bytes):
     0x4D5F76  45 33 E4               xor r12d, r12d          r12 = 0; the only later write (0x4D6199, mov r12d,1) is on the other
                                                              road, which returns at 0x4D6200 and never reaches this compare
     0x4D621F  call [rax+0x58]                                the host building's owner faction (rax)
     0x4D6222  4C 39 A0 50 02 00 00   cmp qword [rax+0x250], r12   its PlayerInterface* against 0
     0x4D6229  0F 85 95 00 00 00      jne 0x4D62C4            NOT EQUAL (ZF=0): a player faction - `mov al,1`, the piece may go here
     0x4D622F  ...                                            EQUAL (ZF=1): not a player's - "Can't place in a building you don't own"
   So ZF=0 means "a player", the polarity of the box / near-town stubs. A teammate's house is owned on this game by that teammate's
   stand-in faction, which has no PlayerInterface, so the teammate's house refused this player's pieces (T1668, P191). THE FIX:
   the 7-byte compare is replaced (E9 rel32 + 2 NOPs, ending at the jne) by a jump to SightStubBuild's stub (crimewire.h) built with
   THIS compare's own 7 bytes: it re-does the compare (a player faction: ZF=0, as before), else compares the faction against cells
   holding this game's teammates' factions (a match: `cmp rax, 0` with rax non-zero, so ZF=0 - the jne takes the allowed road,
   counted in hits), else re-does the compare (ZF=1, as before) and jumps back to the jne at site + 7. It reads only rax, r12 and
   its own page, calls nothing and writes no register. The cells are written with the others (PolicyTeammateFactions, main thread,
   only when they change), empty with no team: a friend's or a stranger's house keeps the engine's rule. The piece itself is then
   handed to the house owner by build.cpp's BdHandToHouseOwner (boxowner.h HouseOwnerOfNewPiece), as the owner rules say.
   Written once at InstallPolicy (the preload stage). */
unsigned long long kHouseOwnerTestRva = 0; static AddrReg kHouseOwnerTestRva_reg("PlacementHostOwnerTest", &kHouseOwnerTestRva);   /* Steam_1.0.65 0x4D6222 - a patch site, not a function */
using teamstub::kHouseOwnerOrig;      /* the compare, then its jne (src/common/teamstub.h, shared with the tests) */
using teamstub::kHouseOwnerTestLen;
using teamstub::kHouseOwnerOrigLen;
typedef char kHouseStubBeforeCells[(2 * kHouseOwnerTestLen + 34 + 13 * kBoxCells <= (int)kBoxCellsOff) ? 1 : -1];
BoxCells* g_houseCells = 0;
const char* g_houseWhy = "not tried";
int g_houseHeld = 0;
int HouseOwnerTestPatch(uintptr_t site)
{
    unsigned char now[kHouseOwnerOrigLen];
    if (!BoxReadPod((const void*)site, now, kHouseOwnerOrigLen)) { g_houseWhy = "the site could not be read"; return 0; }
    if (std::memcmp(now, kHouseOwnerOrig, kHouseOwnerOrigLen) != 0) { g_houseWhy = "the 13 bytes at the site are not the expected test (another mod?)"; return 0; }
    unsigned char* stub = (unsigned char*)BoxAllocNear(site);
    if (stub == 0) { g_houseWhy = "no page for the stub within a jump of the site"; return 0; }
    const long long rel = (long long)((intptr_t)stub - (intptr_t)(site + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(stub, 0, MEM_RELEASE); g_houseWhy = "the stub page is out of jump range"; return 0; }
    BoxCells* cells = (BoxCells*)(stub + kBoxCellsOff);
    for (int k = 0; k < kBoxCells; ++k) cells->cell[k] = 0;
    cells->hits = 0;
    if (coopcrime::SightStubBuild(stub, (unsigned long long)site, kBoxCells, (int)kBoxCellsOff, kHouseOwnerOrig, kHouseOwnerTestLen)
        != coopcrime::SightStubLenFor(kHouseOwnerTestLen, kBoxCells))
    { ::VirtualFree(stub, 0, MEM_RELEASE); g_houseWhy = "the stub came out at an unexpected length"; return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), stub, 0x1000);
    unsigned char patch[kHouseOwnerTestLen];
    patch[0] = 0xE9;
    const int rel32 = (int)rel;
    std::memcpy(patch + 1, &rel32, 4);
    patch[5] = patch[6] = 0x90;
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)site, kHouseOwnerTestLen, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(stub, 0, MEM_RELEASE); g_houseWhy = "VirtualProtect refused"; return 0; }
    std::memcpy((void*)site, patch, kHouseOwnerTestLen);
    DWORD ignored = 0;
    ::VirtualProtect((void*)site, kHouseOwnerTestLen, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, kHouseOwnerTestLen);
    g_houseCells = cells;
    g_houseWhy = "patched";
    return 1;
}

/* ---- T-1128 (owner 1188, 1194 a): A TEAMMATE'S RESEARCH BENCH WORKS FOR THIS PLAYER'S CHARACTER -----------------------------------
   ResearchBuilding::operate 0x29B890 (1.0.68 0x29B8D0; the ResearchBuilding vtable's +0x4B0 through the thunk 0xD378), run for a
   character working the bench, tests the bench's owner twice, each time with the 8-byte test the box stub replaces (Read, capstone
   on both Steam builds, 1.0.65 shown):
     0x29B8D0  call [rax+0x58]                                the bench's owner faction (rax; null-checked by the same call at 0x29B8BE)
     0x29B8D3  48 83 B8 50 02 00 00 00   cmp qword [rax+0x250], 0   has a PlayerInterface?
     0x29B8DB  0F 84 18 01 00 00         je 0x29B9F9 (the end)      EQUAL (ZF=1): not a player's - nothing happens
     0x29B8E1  call 0x2974F0 (thunk 0x29537)                  the worker's science training (decomp_2974f0.txt: worker+0x450 stats
                                                              and the bench's own +0x160 / +0x158 / +0x1A4 / +0x3F8 / +0x3A4)
     0x29B908  call [rax+0x58] (null-checked at 0x29B8F9)
     0x29B90B  48 83 B8 50 02 00 00 00   cmp qword [rax+0x250], 0
     0x29B913  0F 84 E0 00 00 00         je 0x29B9F9
     0x29B919  ...                       the research progress: the bench's vt+0x3C0 (0x297AF0) x vt+0x368 (0x296DC0) x the time step,
                                         one entry appended to the engine's list at 0x2133678 - the owner faction is not used again
                                         (the callees vt+0x520 / vt+0x518 / 0x3BA61 inside those two were not read)
   1.0.68: 0x29B913 / 0x29B94B, the same bytes. So ZF=0 means "a player" here too (the je skips on ZF=1). A teammate's bench is owned
   on this game by that teammate's stand-in faction, so this player's character worked it for nothing. THE FIX: each 8-byte test is
   replaced (E9 rel32 + 3 NOPs, ending at the je) by the box test's stub (Test8Patch: the original compare, else the teammate cells -
   a match gives ZF=0, counted in hits - else the original compare again), back to the je at site + 8. The check covers the test
   and the je's two opcode bytes (its rel32 stays in place and is not changed). The cells are written with the others
   (PolicyTeammateFactions); a friend's or a stranger's bench keeps the engine's rule. Written once at InstallPolicy. */
unsigned long long kResearchWorkTestRva = 0; static AddrReg kResearchWorkTestRva_reg("ResearchBenchWorkOwnerTest", &kResearchWorkTestRva);   /* Steam_1.0.65 0x29B8D3 - a patch site, not a function */
unsigned long long kResearchProgressTestRva = 0; static AddrReg kResearchProgressTestRva_reg("ResearchBenchProgressOwnerTest", &kResearchProgressTestRva);   /* Steam_1.0.65 0x29B90B - a patch site, not a function */
using teamstub::kResearchTestOrig;   /* the test, then its je's opcode (src/common/teamstub.h, shared with the tests) */
typedef char kResearchOrigIsTest8[(teamstub::kResearchOrigLen == 10 && teamstub::kResearchTestLen == 8) ? 1 : -1];   /* Test8Patch's shape */
BoxCells* g_resWorkCells = 0;
BoxCells* g_resProgCells = 0;
const char* g_resWorkWhy = "not tried";
const char* g_resProgWhy = "not tried";
int g_resHeld = 0;
/* ---- A TEAMMATE'S WALL TAKES THIS PLAYER'S TURRETS AND LAMPS --------------------------------------------------------------------
   The build cursor's step that puts a piece onto a wall (1.0.65 0x4DCD10 / 1.0.68 0x4DD7A0, called from the preview's move
   0x4DD2C0) takes the building under the mouse and, outside the inside-a-building mode (player global +0x298 = 0), asks (Read,
   capstone on both Steam builds, 1.0.65 shown; 1.0.68 0x4DD96D the same bytes):
     0x4DCEDA  call [rax+0x58]                                 the wall's faction (rax)
     0x4DCEDD  48 83 B8 50 02 00 00 00   cmp qword [rax+0x250], 0   its PlayerInterface*
     0x4DCEE5  0F 84 80 03 00 00         je 0x4DD26B                 EQUAL (ZF=1): not a player's - the piece is not put on the wall
     0x4DCEEB  ...                                              NOT EQUAL (ZF=0): the wall's nearest free mount is taken
   It is the only owner test on this road: a piece on a mount skips the host test 0x4D5F30, and the click and the confirm ask for the
   town only. A teammate's wall belongs here to that teammate's stand-in faction, which has no PlayerInterface. THE FIX: the box
   test's stub (Test8Patch) with the teammate cells, back to the je at site + 8. The cells are written with the others
   (PolicyTeammateFactions), empty with no team: a friend's, a stranger's and every NPC wall keeps the engine's answer. The piece is
   then handed to the wall's owner by build.cpp's detour_create (coopown::MountDecidesOwner). Written once at InstallPolicy. */
unsigned long long kMountWallTestRva = 0; static AddrReg kMountWallTestRva_reg("PlacementMountOwnerTest", &kMountWallTestRva);   /* Steam_1.0.65 0x4DCEDD - a patch site, not a function */
using teamstub::kMountWallTestOrig;   /* the test, then its je's opcode (src/common/teamstub.h, shared with the tests) */
typedef char kMountWallOrigIsTest8[(teamstub::kMountWallOrigLen == 10 && teamstub::kMountWallTestLen == 8) ? 1 : -1];   /* Test8Patch's shape */
BoxCells* g_mountCells = 0;
const char* g_mountWhy = "not tried";
int g_mountHeld = 0;
/* the teammate cells of one stub set to the given factions (MAIN THREAD, PolicyTeammateFactions); the count held */
int MateCellsWrite(BoxCells* c, void* const* facs, int n) { return teamstub::MateCellsWrite(c->cell, kBoxCells, facs, n); }

/* ---- T-1150 (owner 1491 a): THIS PLAYER'S WORKERS HAUL INTO A TEAMMATE'S STORAGE AND MACHINES ------------------------------------
   The engine's 'nearest finished building that takes item kind X' search (1.0.65 0x59A240 / 1.0.68 0x59ACD0: storage, production,
   furnace and crafting buildings that are built and accept the item; called by hauling 0x997A80 at 0x997B17 / 0x997B9A and the orders object's 0x5A2200 /
   0x5A4F10) keeps a building of the searcher's own faction; for any other faction it asks 'counts as the player' (0x855CF0 through
   0x4110A) on the searcher and then, inline (Read, capstone on both Steam builds, 1.0.65 shown; 1.0.68 0x59AE2A the same bytes):
     0x59A397  call [rax+0x58]                               the building's owner faction (rax)
     0x59A39A  48 83 B8 50 02 00 00 00   cmp qword [rax+0x250], 0   its PlayerInterface*
     0x59A3A2  0F 84 BC 00 00 00         je 0x59A464                 EQUAL (ZF=1): not a player's - the building is skipped
     0x59A3A8  test r15, r15 ...                                     NOT EQUAL (ZF=0): a player's building stays a candidate
   A teammate's buildings on this game belong to that teammate's stand-in faction, which has no PlayerInterface, so this player's
   workers never hauled into them (row T-1150, 05-findings 'T-943 THE THREE UNCLEAR SITES READ'). THE FIX: the 8-byte test is
   replaced (E9 rel32 + 3 NOPs, ending at the je) by the box test's stub (Test8Patch: the original test - a player faction keeps the
   engine's answer - else the teammate cells, a match giving ZF=0 and counted in hits, else the original test again, ZF=1 as before),
   back to the je at site + 8. The cells are the team table's factions, written with the others (PolicyTeammateFactions, main thread,
   only when they change; emptied while a world loads or is torn down, team.cpp), and compared at the moment of the test - a player
   who leaves the team stops matching at the next table change. Teammates only: a friend's and a stranger's buildings and every NPC
   faction keep the engine's skip, whatever the base-access option (that option gates friends' chests; teammates always share the
   whole base - swaccess::Classify, rulesfile.h). A searcher that does not count as the player (an NPC, a teammate's copy here)
   never reaches the test. The search may run on the AI worker thread: the stub reads only rax and its own page, calls nothing and
   writes no register. What a haul then puts into the teammate's building goes, where another game holds the box, as a box give to
   the holder (items.cpp ItOwnerGive); what is inside a player's building is that building owner's (boxowner.h decision 2), as
   the game treats any storage (the item itself carries no owner here - Inferred). Written once at InstallPolicy. */
unsigned long long kHaulSearchTestRva = 0; static AddrReg kHaulSearchTestRva_reg("HaulStoreSearchOwnerTest", &kHaulSearchTestRva);   /* Steam_1.0.65 0x59A39A - a patch site, not a function */
using teamstub::kHaulSearchTestOrig;   /* the test, then its je's opcode (src/common/teamstub.h, shared with the tests) */
typedef char kHaulOrigIsTest8[(teamstub::kHaulSearchOrigLen == 10 && teamstub::kHaulSearchTestLen == 8) ? 1 : -1];   /* Test8Patch's shape */
BoxCells* g_haulCells = 0;
const char* g_haulWhy = "not tried";
int g_haulHeld = 0;

/* ---- T-1150 SECOND GATE: THE SEARCH'S CANDIDATE LIST KEEPS A TEAMMATE'S BUILDING ------------------------------------------------
   The search above takes its candidates from the engine's gather (1.0.65 0x8CAFD0 / 1.0.68 0x8CBEA0, called by the search at
   1.0.65 0x59A2C2, row HaulSearchGatherRet = its return 0x59A2C7 / 1.0.68 0x59AD57): the worker's town's buildings in range, else
   the nearest town's, else every loaded area's (0x9FF7C0 / 0x9FAB00). For a searcher of a player faction both roads ask the
   engine's owner filter (row OwnershipsMayUse, 1.0.65 0x6207A0 / 1.0.68 0x621230: bool(record, building, who)) with the player's
   one global ownership record (0x794B00). Read (decomp 1.0.65): the filter keeps the record's own faction's and its own town's
   buildings; for any other faction it drops an enemy's (0x6B2380) and then EVERY building with an inventory (vt+0x160) - a box,
   a furnace, a machine - so a teammate's stand-in-owned storage never reached the compare at 0x59A39A. THE FIX (per site, F1038):
   the gather is hooked and, only when called from the storage search (its return address), marks this thread for the call; the
   filter is hooked and, only while that mark is set and only where the engine dropped the building, keeps a building whose owner
   faction (vt+0x58) is in the teammate cells above (g_haulCells, the same team list). T-1250 widens the filter's pass to its other
   callers (below, teamstub::MayUsePass); the storage search's own passes are still counted on their own (g_haulPoolHits). Only
   built when the compare is patched (g_haulCells, whose cells the filter reads): without it a kept teammate's building would be
   skipped at 0x59A39A anyway. A searcher that does not count as the player is still skipped there.
   The search may run on the AI worker thread: the mark is a thread slot (TlsAlloc - this DLL loads late), and the cells are read
   as the stub reads them. Written once at InstallPolicy. */
unsigned long long kHaulGatherRva = 0;    static AddrReg kHaulGatherRva_reg("HaulCandidatesGather", &kHaulGatherRva);     /* Steam_1.0.65 0x8CAFD0 */
unsigned long long kHaulFilterRva = 0;    static AddrReg kHaulFilterRva_reg("OwnershipsMayUse", &kHaulFilterRva);         /* Steam_1.0.65 0x6207A0 */
unsigned long long kHaulGatherRetRva = 0; static AddrReg kHaulGatherRetRva_reg("HaulSearchGatherRet", &kHaulGatherRetRva); /* Steam_1.0.65 0x59A2C7 - ret */
typedef void (*HaulGatherFn)(void* who, void* list, unsigned int kinds);
typedef char (*HaulFilterFn)(void* record, void* building, void* who);
HaulGatherFn orig_HaulGather = 0;
HaulFilterFn orig_HaulFilter = 0;
DWORD g_haulPoolTls = TLS_OUT_OF_INDEXES;
volatile LONGLONG g_haulPoolHits = 0;
int g_haulPoolHooked = 0;
const char* g_haulPoolWhy = "not tried";

/* ---- T-1250 (parity with T-1150, owner 1187 a / 1499): A TEAMMATE'S BUILDINGS PASS THE FILTER FOR EVERY JOB ----------------------
   The filter above is also asked by the engine's other building finders, which all dropped a teammate's building with an inventory
   (Read, decomp 1.0.65; the T-1250 design read): the nearest allies' building 0x8C9700, the special-function building 0x8CDD10
   (machines), the building scorer 0x8CF8A0, the turrets finder 0x8DA0A0, the cages finder 0x8DA640 (BuildingFinder_Cages: building
   function type 8, vt+0x2F0, is a cage), and the area gathers 0x9FF7C0 / 0x9FAB00 only when their caller hands them an ownership
   record (decomp_9ff7c0.txt:59-66): the haul gather 0x8CAFD0 (above) and the prisoner gatherings' cage checks 0x290B30 /
   0x295AD0 (both then drop any cage whose owner faction is a player's, +0x250). The gathers' other twelve callers hand none - eight
   tutorial triggers 0x98CFC0-0x9957A0, the crafting panel 0x2BED40, 0x340300, the outpost placing 0x4D6300 and 0x7B5A10 - and get
   the relation test 0x6B22E0 (ally flag, or standing 50 or more) of the faction they pass, mostly this game's player faction
   [PlayerInterface+0x2A0], never this filter; a teammate's stand-in passes that test while the team pin holds this game's side at
   ally (100). The table search 0x8C97A0 refuses on its own test (vt+0x290) whatever the filter says. So, for ANY caller, a building the engine dropped is kept when its owner faction (vt+0x58) is a teammate's (the
   cells above) AND the ownership record asked about is this game's own player faction's: record+0x70 (the filter compares it with
   the building's faction, decomp_6207a0.txt:16) holds a PlayerInterface at +0x250 (coop::IsPlayerFaction, the engine's own player
   test; a stand-in faction has none). An NPC's, a teammate's copy's (its stand-in faction) and every other faction's question keeps
   the engine's answer; friends and strangers are never in the cells. One caller is left out by its return address: the bed cost
   0x330A70 (row BedCostMayUseRet, 1.0.65 0x330BB2 / 1.0.68 0x330BF2). Read (decomp_330a70.txt): it answers 0 (free) for a bed of
   an allied town faction before it asks the filter; a refusal there answers -1 (may not use); a pass goes on to 'public beds': -1
   in a town that sells none, else 0 (free) when 0x791D20(town+0xD0) answers 0, else 'bed usage cost' - a pass could make a
   teammate's bed free or charged, so it is left to the engine.
   Without that row every caller but the storage search keeps the engine's answer. Counted: the job passes (g_mayUseJobHits) with
   the last caller's return address (an RVA, for a run's readout: which finder asked), and the bed cost's teammate refusals left to
   the engine (g_mayUseBedLeft). ANY THREAD (the finders run on the AI worker thread). Written once at InstallPolicy. */
unsigned long long kBedCostRetRva = 0; static AddrReg kBedCostRetRva_reg("BedCostMayUseRet", &kBedCostRetRva);   /* Steam_1.0.65 0x330BB2 - ret */
volatile LONGLONG g_mayUseJobHits = 0;
volatile LONGLONG g_mayUseJobLastRet = 0;
volatile LONGLONG g_mayUseBedLeft = 0;


const char* g_shopFbWhy = "not tried";   /* T-1381 fix attempt 1: the shopping fallback detour's install (detour_ShopFallback) */

/* ---- T-1381 FIX ATTEMPT 1 (H-T1381-shopfallback; F1124, F1146, F1147): NO SHOPPING FALLBACK INTO ANOTHER PLAYER'S TOWN -------------
   The 'Shopping' goal's target pick (1.0.65 0x998920 / 1.0.68 0x9997F0) asks findShop for each needed item, else - only when the
   town owner's player-interface pointer (+0x250) is 0 - asks 0x9FB2E0 / 0x9FC1B0 (row ShopFallbackRandom) for a random building of
   that town (decomp build/decomp_998920.txt). On each game only this game's player faction has that pointer, so the copy of the
   other player's town (owned here by that player's stand-in, build.cpp's town founding) took the fallback and NPCs went for that
   player's house (T2481: 42 picks of the joiner's house on the host's game). This detour reads the town's owner (vt+0x58, the
   read the pick makes, under the crash guard): a player's stand-in -> counted, a capped line (src/common/shopfallback.h), and 'no
   building' without calling the engine - what the engine does for this game's own player's town (the pick then has no target);
   every other town (NPC-owned, this player's own, owner unread) asks the engine as before. The fallback's only caller is that
   pick (both exes: one call each, through the thunk 1.0.65 0x754F / 1.0.68 0x7554). ANY THREAD (the AI worker runs the pick):
   guarded reads, interlocked counters; the line's names are read only for a line that is written. */
unsigned long long kShopFallbackRva = 0; static AddrReg kShopFallbackRva_reg("ShopFallbackRandom", &kShopFallbackRva);   /* Steam_1.0.65 0x9FB2E0 */
typedef void* (*ShopFallbackFn)(void* mgr, void* town, void* a3, void* a4);
ShopFallbackFn orig_ShopFallback = 0;
volatile LONGLONG g_shopFbRefused = 0;   /* another player's towns answered 'no building' */
volatile LONGLONG g_shopFbAsked = 0;     /* towns passed to the engine's fallback */
}   // namespace (T-1381 review fold: closed for the declaration below, reopened at once)
int PolicyOtherPlayerFaction(void* fac);   /* namespace coop, defined below (T-1199 fold 1): a stand-in, or a saved player faction not this game's */
namespace {   /* the same unnamed namespace, reopened (T-1381) */
/* is the faction another player's here - a stand-in, or a saved player faction not yet resolved to one (after a load, before that
   player joins, or alone in a world holding other players' towns) - PolicyOtherPlayerFaction, pointer compares and guarded reads, under
   the crash guard (T-1381 review fold MED); 1 yes */
int ShopOtherPlayerPod(void* f)
{
    if (f == 0) return 0;
    __try { return PolicyOtherPlayerFaction(f) != 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the faction's name (Faction::getName) copied as plain bytes under the crash guard; 1 read, 0 not */
int ShopFacNamePod(void* f, char* out, int cap)
{
    out[0] = 0;
    if (f == 0) return 0;
    __try
    {
        const char* s = (const char*)&((::Faction*)f)->getName();
        const size_t n = *(const size_t*)(s + 0x10), res = *(const size_t*)(s + 0x18);
        if (n > 4096 || res < n) return 0;
        const char* p = (res >= 16) ? *(const char* const*)s : s;
        int i = 0;
        for (; i < cap - 1 && (size_t)i < n; ++i) out[i] = p[i];
        out[i] = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return 0; }
}
/* the refusal's line (no __try here: std::string) */
void ShopFallbackSay(void* town, void* owner, long long n)
{
    std::string tn;
    if (!NameOf(town, &tn)) tn = "(unread)";
    char on[64];
    if (ShopFacNamePod(owner, on, (int)sizeof on) == 0) _snprintf_s(on, sizeof on, _TRUNCATE, "%s", "(unread)");
    char line[420];
    _snprintf_s(line, sizeof line, _TRUNCATE,
                "[POLICY] shopping fallback refused: town '%.60s' owned by %s (another player's town) - as single player for a player's town;"
                " refused=%lld%s",
                tn.c_str(), on, n, n == shopfb::kSayFirst ? " (the first 10 refusals are written; from here the 100th, 1000th, 10000th ...; the count is on the policy REPORT)" : "");
    DebugLog(std::string(line));
}
void* detour_ShopFallback(void* mgr, void* town, void* a3, void* a4)
{
    void* const owner = FactionOfBuildingPod(town);   /* the town's owner faction: vt+0x58 under the crash guard */
    void* b = 0;
    if (shopfb::Decide(owner != 0 ? 1 : 0, ShopOtherPlayerPod(owner)) == shopfb::kRefuse)
    {
        const LONGLONG n = ::InterlockedIncrement64(&g_shopFbRefused);
        if (shopfb::SayRefusal(n) != 0) ShopFallbackSay(town, owner, n);
    }
    else
    {
        ::InterlockedIncrement64(&g_shopFbAsked);
        b = orig_ShopFallback(mgr, town, a3, a4);
    }
    return b;
}

/* ANY THREAD: the storage search's own call marks this thread for the gather's length; every other caller runs the engine's as is */
void detour_HaulGather(void* who, void* list, unsigned int kinds)
{
    if (g_haulPoolTls == TLS_OUT_OF_INDEXES || kHaulGatherRetRva == 0
        || (unsigned long long)(uintptr_t)_ReturnAddress() != (unsigned long long)(g_base + (uintptr_t)kHaulGatherRetRva))
    {
        orig_HaulGather(who, list, kinds);
        return;
    }
    LPVOID prev = ::TlsGetValue(g_haulPoolTls);
    ::TlsSetValue(g_haulPoolTls, (LPVOID)1);
    __try { orig_HaulGather(who, list, kinds); }
    __finally { ::TlsSetValue(g_haulPoolTls, prev); }
}

/* ANY THREAD: the engine's answer, except a building it dropped whose owner faction is a teammate's is kept while the storage search
   gathers on this thread (T-1150), or for any other caller but the bed cost when the record asked about is this game's player
   faction's (T-1250) */
char detour_HaulFilter(void* record, void* building, void* who)
{
    const char keep = orig_HaulFilter(record, building, who);
    if (keep != 0 || building == 0 || record == 0 || g_haulCells == 0 || g_haulPoolTls == TLS_OUT_OF_INDEXES) return keep;
    typedef void* (*FactionOfFn)(void*);
    void* fac = (*(FactionOfFn*)(*(char**)building + 0x58))(building);   /* the building's owner faction, as the filter reads it */
    const int mate = teamstub::MateCellsHas(g_haulCells->cell, kBoxCells, fac);
    if (mate == 0) return keep;
    const int inSearch = (::TlsGetValue(g_haulPoolTls) != 0) ? 1 : 0;
    const unsigned long long ret = (unsigned long long)(uintptr_t)_ReturnAddress();
    /* no row: every caller is taken as the bed cost, so only the storage search's pass is given */
    const int bedCost = (kBedCostRetRva == 0 || ret == (unsigned long long)(g_base + (uintptr_t)kBedCostRetRva)) ? 1 : 0;
    /* the record's faction (non-zero: the engine answers 1 at once for a record without one) - this game's player faction? */
    const int asker = (inSearch == 0 && bedCost == 0) ? (coop::IsPlayerFaction(*(::Faction**)((char*)record + 0x70)) ? 1 : 0) : 0;
    const int pass = teamstub::MayUsePass((int)keep, inSearch, mate, asker, bedCost);
    if (pass == teamstub::kMayUseKeptSearch) { ::InterlockedIncrement64(&g_haulPoolHits); return 1; }
    if (pass == teamstub::kMayUseKeptJob)
    {
        ::InterlockedIncrement64(&g_mayUseJobHits);
        ::InterlockedExchange64(&g_mayUseJobLastRet, (LONGLONG)(ret - (unsigned long long)g_base));
        return 1;
    }
    if (inSearch == 0 && bedCost != 0 && kBedCostRetRva != 0) ::InterlockedIncrement64(&g_mayUseBedLeft);
    return keep;
}

/* ---- T-1250: THIS PLAYER'S HUNGRY CHARACTERS EAT FROM A TEAMMATE'S FOOD STORES ---------------------------------------------------
   The eating search BuildingFinder_LootFoodAndStuff (1.0.65 0x8D9D50 / 1.0.68 0x8DAC20) does not ask the filter above: it keeps a
   building owned by the eater's own faction, else skips it for any eater whose faction is a player's - the 8-byte test at 1.0.65
   0x8D9DD4 / 1.0.68 0x8DACA4 and its jne (bytes and polarity: src/common/teamstub.h, EatStubBuild). THE FIX: the test is replaced
   (E9 rel32 + 3 NOPs, ending at the jne) by that stub on its own page: the original test (an eater of a non-player faction keeps the
   engine's answer), else the building's owner [rsi+0x10] against the teammate cells - a match keeps the building (ZF=1, counted in
   hits) - else the original test again (skipped as before). The cells are the team table's factions, written with the others
   (PolicyTeammateFactions, main thread, only when they change), empty with no team: a friend's or a stranger's stores and every NPC
   faction's keep the engine's rule. The search may run on the AI worker thread: the stub reads only rax, rsi and its own page and
   writes no register. The food itself is then taken by the eat task, which sends the take to the game that holds the box
   (items.cpp, the take-one road). Written once at InstallPolicy. */
unsigned long long kFoodSearchTestRva = 0; static AddrReg kFoodSearchTestRva_reg("FoodStoreSearchOwnerTest", &kFoodSearchTestRva);   /* Steam_1.0.65 0x8D9DD4 - a patch site, not a function */
using teamstub::kFoodSearchTestOrig;   /* the test, then its jne's opcode (src/common/teamstub.h, shared with the tests) */
typedef char kFoodOrigIsTest8[(teamstub::kFoodSearchOrigLen == 10 && teamstub::kFoodSearchTestLen == 8) ? 1 : -1];
typedef char kEatStubBeforeCells[(65 + 13 * kBoxCells <= (int)kBoxCellsOff) ? 1 : -1];
BoxCells* g_eatCells = 0;
const char* g_eatWhy = "not tried";
int g_eatHeld = 0;
int EatTestPatch(uintptr_t site)
{
    unsigned char now[teamstub::kFoodSearchOrigLen];
    if (!BoxReadPod((const void*)site, now, teamstub::kFoodSearchOrigLen)) { g_eatWhy = "the site could not be read"; return 0; }
    if (std::memcmp(now, kFoodSearchTestOrig, teamstub::kFoodSearchOrigLen) != 0) { g_eatWhy = "the 10 bytes at the site are not the expected test (another mod?)"; return 0; }
    unsigned char* stub = (unsigned char*)BoxAllocNear(site);
    if (stub == 0) { g_eatWhy = "no page for the stub within a jump of the site"; return 0; }
    const long long rel = (long long)((intptr_t)stub - (intptr_t)(site + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(stub, 0, MEM_RELEASE); g_eatWhy = "the stub page is out of jump range"; return 0; }
    BoxCells* cells = (BoxCells*)(stub + kBoxCellsOff);
    for (int k = 0; k < kBoxCells; ++k) cells->cell[k] = 0;
    cells->hits = 0;
    if (teamstub::EatStubBuild(stub, (unsigned long long)site, kBoxCells, (int)kBoxCellsOff) != teamstub::EatStubLenFor(kBoxCells))
    { ::VirtualFree(stub, 0, MEM_RELEASE); g_eatWhy = "the stub came out at an unexpected length"; return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), stub, 0x1000);
    unsigned char patch[8];
    patch[0] = 0xE9;
    const int rel32 = (int)rel;
    std::memcpy(patch + 1, &rel32, 4);
    patch[5] = patch[6] = patch[7] = 0x90;
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)site, 8, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(stub, 0, MEM_RELEASE); g_eatWhy = "VirtualProtect refused"; return 0; }
    std::memcpy((void*)site, patch, 8);
    DWORD ignored = 0;
    ::VirtualProtect((void*)site, 8, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, 8);
    g_eatCells = cells;
    g_eatWhy = "patched";
    return 1;
}

/* ---- T-1250 fix attempt 2 (design A): A TEAMMATE'S OUTPOST PASSES THE TWO ENGINE TOWN GATES ON THIS GAME --------------------------
   Run T2167: the host's hungry character fetched food in its own outpost; this game's character, inside the teammate's outpost
   beside its stocked store, kept the town it had before ('Sho-Battai') and 'Getting food' never said yes - the two gates below,
   both asking for this game's OWN player faction, which a teammate's outpost (shown here under the teammate's stand-in faction)
   never is (bug class 'an engine rule gated on "player faction" that the mod's stand-in factions fail'; bytes and rules:
   src/common/teamstub.h, kTownGateTestOrig).
   GATE 1: the town update's own-faction town search (1.0.65 call 0x5A47D8, row TownUpdateOwnSearchRet = its return 0x5A47DD /
   1.0.68 0x5A526D): the call's rel32 points at a jump page near it, to TeamTownSearch, which calls the original first with the same
   six arguments; only with a team, and only when no town of this game's own player faction covers the spot at the caller's 1.25x
   (TownContainsPoint 0x925E80, the caller's own test), it asks the same search once per teammate faction and returns the nearest
   teammate town that covers the spot (teamstub::TeamTownTakeMate / TeamTownNearer). The caller then tests it at 1.25x again and
   makes it the character's town, as it does for an own outpost. 0x927040 itself and its 34 other callers are not changed.
   GATE 2: 'Getting food''s town test (row GetFoodTownGateTest, 1.0.65 0x59B261 / 1.0.68 0x59BCF1): `test al,al / je` is replaced
   by teamstub::TownGateStubBuild's stub - the engine's yes stands; a no becomes a yes when the town's owner field (+0x10, the field
   0x951190 compares) is a teammate's faction (counted in hits), else the no stands. Every ask is counted (calls).
   Both read the team table's factions (PolicyTeammateFactions, main thread, only when they change; empty with no team, so with
   no team nothing changes: gate 1 returns the engine's answer without asking more, gate 2's cells match nothing). A friend's,
   a stranger's and every NPC faction's town keeps the engine's rule. Both may run on the AI worker thread: gate 1 calls only the
   two engine reads the caller itself makes; gate 2 reads al, rsi and its own page.
   NOT CHANGED (design A): the 'is at home town' AI condition 0x997110 and the nearest friendly town 0x926AD0 (the home point of a
   squad with no home building) - both still ask town+0x10 / the town's set for the character's own faction, so they stay false
   for a teammate's outpost. Written once at InstallPolicy. */
unsigned long long kTownUpdOwnRetRva = 0; static AddrReg kTownUpdOwnRetRva_reg("TownUpdateOwnSearchRet", &kTownUpdOwnRetRva);   /* Steam_1.0.65 0x5A47DD - ret (the call at 0x5A47D8) */
unsigned long long kTeamTownInsideRva = 0; static AddrReg kTeamTownInsideRva_reg("TownContainsPoint", &kTeamTownInsideRva);    /* Steam_1.0.65 0x925E80 (town, pos, scale): the spot is in the town */
unsigned long long kTownGateTestRva = 0; static AddrReg kTownGateTestRva_reg("GetFoodTownGateTest", &kTownGateTestRva);       /* Steam_1.0.65 0x59B261 - a patch site, not a function */
using teamstub::kTownGateTestOrig;   /* test al,al / je rel32 (src/common/teamstub.h, shared with the tests) */
typedef char kTownStubBeforeCells[(72 + 13 * kBoxCells <= (int)kBoxCellsOff) ? 1 : -1];
typedef char kTownCallsInPage[((int)kBoxCellsOff + (int)sizeof(BoxCells) + 8 <= 0x1000 && (int)sizeof(BoxCells) == 8 + 8 * kBoxCells) ? 1 : -1];
const unsigned char kTeamTownNearestHead[11] = { 0x48, 0x8B, 0xC4, 0x4C, 0x89, 0x48, 0x20, 0x48, 0x89, 0x50, 0x10 };   /* 0x927040 [0x927F10]'s first 11 bytes (row TownListNearest) */
const float kTeamTownScale = 1.25f;   /* the caller's own scale for the own-faction town (1.0.65 0x168AA14 = 1.25, Confirmed in the T-1250 check) */
typedef void* (*TeamTownNearestFn)(void* list, const float* pos, void* faction, void* left, void* p5, int kind);
typedef char (*TeamTownInsideFn)(void* town, const float* pos, float scale);
TeamTownNearestFn g_town1Orig = 0;   /* the call's own target (the thunk), read from the site */
void* volatile g_town1Cells[kBoxCells];   /* gate 1's teammate factions (main thread writes, any thread reads) */
int g_town1Held = 0;
const char* g_town1Why = "not tried";
volatile LONG64 g_town1Calls = 0, g_town1Hits = 0, g_town1Faults = 0;
BoxCells* g_town2Cells = 0;
volatile LONG64* g_town2Calls = 0;   /* on the stub's page, after the cells */
int g_town2Held = 0;
const char* g_town2Why = "not tried";

/* ANY THREAD (the town update runs in the AI's periodic step): the engine's answer, except - with a team, when no town of this
   game's own player faction covers the spot - the nearest teammate's town that does */
void* TeamTownSearch(void* list, const float* pos, void* faction, void* left, void* p5, int kind)
{
    void* own = g_town1Orig(list, pos, faction, left, p5, kind);
    ::InterlockedIncrement64(&g_town1Calls);
    if (faction == 0 || pos == 0 || kTeamTownInsideRva == 0) return own;
    void* mates[kBoxCells];
    int n = 0;
    for (int k = 0; k < kBoxCells; ++k) { void* c = g_town1Cells[k]; if (c != 0 && c != faction) mates[n++] = c; }
    if (n == 0) return own;   /* no team: nothing else asked */
    const TeamTownInsideFn inside = (TeamTownInsideFn)(g_base + (uintptr_t)kTeamTownInsideRva);
    int ownCovers = 0;
    void* best = 0;
    float bestD2 = 0.0f;
    __try
    {
        ownCovers = (own != 0 && inside(own, pos, kTeamTownScale) != 0) ? 1 : 0;
        for (int i = 0; i < n && ownCovers == 0; ++i)
        {
            void* t = g_town1Orig(list, pos, mates[i], left, p5, kind);
            if (t == 0 || inside(t, pos, kTeamTownScale) == 0) continue;
            const float* c = (const float*)((const char*)t + 0x48);   /* x at +0x48, z at +0x50: what the search measures */
            const float dx = c[0] - pos[0], dz = c[2] - pos[2];
            const float d2 = dx * dx + dz * dz;
            if (teamstub::TeamTownNearer(best != 0 ? 1 : 0, bestD2, d2) != 0) { best = t; bestD2 = d2; }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { ::InterlockedIncrement64(&g_town1Faults); return own; }
    if (teamstub::TeamTownTakeMate(ownCovers, best != 0 ? 1 : 0) == 0) return own;
    ::InterlockedIncrement64(&g_town1Hits);
    return best;
}
/* ---- T-1633 (b) (owner 2162): THE [FOOD] LINE - A PLAYER'S CHARACTER WHOSE 'GETTING FOOD' CHECK SAID NO ---------------------------
   The check (row GetFoodCheck, optional:foodlog: 1.0.65 0x59B140 / 1.0.68 0x59BBD0, the same 16 bytes at both - checked by the
   address table at start AND again here before the hook goes in, swreportlog::FoodHeadMatches) answers a float; 0.0 is its no
   (src/common/reportlog.h section 9). detour_FoodCheck returns its answer unchanged on every road. On a 0.0 it
   reads (crash-guarded) what the check itself read: the eater (+0x2F8) and its faction (vt+0x58, the call the check makes), and
   only for a player's character (the faction's +0x250, the engine's own player test) that is hungry by the hunger need's own test
   ([AI+0x318]+0x60 at or below the game's limit, row FoodNeedHungerLimit - review fold 1) the record's town (+0x18 -> +0x88), the
   town's faction (vt+0x58) and the spot (+0x18 -> +0xC8). A non-player's no is never noted. The note is a fixed-size slot of a
   64-slot ring (no string, no allocation, interlocked only); a repeat (the same character and reason as its filter slot holds) is
   skipped there. The check may run on the AI worker thread. MAIN THREAD (PolicyKitTick -> FoodDrain): each note becomes one line per
   character per reason (swreportlog::FoodOnceDue) through a QuietLogDecide gate keyed by the uid; a no-town no is named
   outside-town-radius when the nearest town of the eater's side (TownListNearest, kind 10 as the town update asks) does not cover the
   spot at 1.25 (TownContainsPoint). The refusal's road is LOG ONLY. Counted on the policy REPORT food[..].
   A TEAMMATE'S HOUSE IN AN NPC TOWN: BEFORE the check runs, MateHouseTownNow does for a teammate's house what the check itself does a
   moment later, on the same thread, for this player's own (teamstub.h MateHouseTownStep: the rule): this player's faction goes into the
   town's set (+0xE8) through the engine's own two calls (rows FactionSetNodeNew, FactionSetInsert, the calls at 1.0.65 0x59B1FF and
   0x59B216). The check's own gate then says yes. The set is written once per town of a loaded world; the check's own insert, run on every
   ask, finds an entry already there. The game saves and reloads it with the town. WHO READS THE SET (1.0.65): the towns' test vt+0x2C0 (0x951190, the base's
   0x9503A0), asked by this check, by 'is at home town' 0x997110 and by the nearest friendly town 0x926AD0 (a squad with no home
   building) - both now answer for this player as they do for the house's owner; and the town's info text 0x922B00, which lists the names. */
}   // namespace (T-1633: closed for the declaration below, reopened at once)
int ObjRecordNamePod(const void* obj, char* out, int cap);   /* items.cpp: an object's record name (the game data's name), any thread; 1 read */
int ObjectPositionKey(void* obj, char* out, int cap, const char* suffix, int countIt, int podPos);   /* items.cpp (items.h): the P7n key, for the no-trade line */
int BoxLockKind(void* b);   /* items.cpp (T-1370): what a lock belongs to - cooptake1::kT1Lock*. ANY THREAD */
namespace {   /* the same unnamed namespace, reopened (T-1633) */
unsigned long long kFoodCheckRva = 0; static AddrReg kFoodCheckRva_reg("GetFoodCheck", &kFoodCheckRva);   /* Steam_1.0.65 0x59B140, 1.0.68 0x59BBD0 (optional:foodlog) */
unsigned long long kFoodHungerLimitRva = 0; static AddrReg kFoodHungerLimitRva_reg("FoodNeedHungerLimit", &kFoodHungerLimitRva);   /* Steam_1.0.65 0x16EECA0 (ro, 2.4), 1.0.68 0x16EFDD0 (optional:foodlog) */
unsigned long long kFoodNearestRva = 0; static AddrReg kFoodNearestRva_reg("TownListNearest", &kFoodNearestRva, coop::kAddrUseCallOnly);   /* Steam_1.0.65 0x927040: called only */
unsigned long long kFoodTownListRva = 0; static AddrReg kFoodTownListRva_reg("TownList", &kFoodTownListRva);   /* Steam_1.0.65 0x21330A0 (var): a POINTER to the TownList */
typedef float (*FoodCheckFn)(void* self, void* a2, void* a3, void* a4);
typedef void* (*FoodFacFn)(void* self);
unsigned long long kFacSetNodeRva = 0; static AddrReg kFacSetNodeRva_reg("FactionSetNodeNew", &kFacSetNodeRva, coop::kAddrUseCallOnly);   /* Steam_1.0.65 0x5ACA70 (set, &faction): a new entry (optional:mate-house-food) */
unsigned long long kFacSetInsertRva = 0; static AddrReg kFacSetInsertRva_reg("FactionSetInsert", &kFacSetInsertRva, coop::kAddrUseCallOnly);   /* Steam_1.0.65 0x3831B0 (set, answer, entry, 0): frees an entry already held (optional:mate-house-food) */
unsigned long long kFoodHandBldRva = 0; static AddrReg kFoodHandBldRva_reg("HandGetBuilding", &kFoodHandBldRva);   /* Steam_1.0.65 0x791D70 */
FoodCheckFn orig_FoodCheck = 0;
const size_t kFoodRec = 0x18, kFoodRecTown = 0x88, kFoodRecPos = 0xC8, kFoodEater = 0x2F8, kFoodVtFaction = 0x58, kFoodFacPlayer = 0x250;
const size_t kFoodHungerObj = 0x318, kFoodHungerAt = 0x60;   /* the hunger need's read (decomp_5972a0.txt:13): [AI+0x318]+0x60 */
float g_foodHungerLimit = 0.0f;   /* read once at install from the game's own constant (row FoodNeedHungerLimit) */
int g_foodHungerLimitRead = 0;
const int kFoodRingCap = 64, kFoodSeenCap = 64, kFoodSaidCap = 256;
const float kFoodTownScale = 1.25f;   /* the town update's own scale (1.0.65 0x168AA14), as gate 1 */
struct FoodNote { volatile LONG64 seq; void* ch; void* town; void* townFac; void* eaterFac; void* houseFac; float pos[3]; int reason; };   /* houseFac: kFoodTownTook only */
FoodNote g_foodRing[kFoodRingCap];
volatile LONG64 g_foodHead = 0;
long long g_foodTail = 0;   /* MAIN THREAD */
void* volatile g_foodSeen[kFoodSeenCap];
volatile LONG64 g_foodCalls = 0, g_foodNo = 0, g_foodNoted = 0, g_foodRepeat = 0, g_foodFaults = 0, g_foodNotHungry = 0;
long long g_foodLines = 0, g_foodAgain = 0, g_foodLost = 0;   /* MAIN THREAD */
int g_foodHook = 0;
struct FoodSaid { unsigned int uid; unsigned int said; };
FoodSaid g_foodSaid[kFoodSaidCap];
int g_foodSaidNext = 0;
swlogbudget::Gate s_rlFood;
/* the eater's faction and whether it is a player's: 1 a player's, 0 not, -1 faulted */
int FoodEaterPod(void* self, void** ch, void** fac)
{
    *ch = 0; *fac = 0;
    __try
    {
        void* c = *(void* const*)((const char*)self + kFoodEater);
        if (c == 0) return 0;
        void* f = ((FoodFacFn)*(void* const*)(*(const char* const*)c + kFoodVtFaction))(c);
        if (f == 0) return 0;
        *ch = c; *fac = f;
        return *(void* const*)((const char*)f + kFoodFacPlayer) != 0 ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* the hunger the game's hunger need reads, the same way: [AI+0x318]+0x60 (a plain float read, crash-guarded); 1 read, 0 not */
int FoodHungerPod(void* self, float* hunger)
{
    *hunger = 0.0f;
    __try
    {
        const char* m = *(const char* const*)((const char*)self + kFoodHungerObj);
        if (m == 0) return 0;
        *hunger = *(const float*)(m + kFoodHungerAt);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the record's town, the town's faction and the spot; 1 read, 0 faulted */
int FoodTownPod(void* self, void** town, void** townFac, float* pos)
{
    *town = 0; *townFac = 0; pos[0] = pos[1] = pos[2] = 0.0f;
    __try
    {
        const char* rec = *(const char* const*)((const char*)self + kFoodRec);
        if (rec == 0) return 0;
        for (int i = 0; i < 3; ++i) pos[i] = ((const float*)(rec + kFoodRecPos))[i];
        void* t = *(void* const*)(rec + kFoodRecTown);
        *town = t;
        if (t != 0) *townFac = ((FoodFacFn)*(void* const*)(*(const char* const*)t + kFoodVtFaction))(t);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* ANY THREAD: the town's own test vt+0x2C0 - its faction is fac, or fac is in its set; 0 also when it could not be asked */
const size_t kTownVtHas = 0x2C0, kTownFacSet = 0xE8, kFoodVtWhere = 0x1D8;
typedef char (*TownHasFn)(void* town, void* faction);
int FoodTownHasPod(void* town, void* fac)
{
    __try { return ((TownHasFn)*(void* const*)(*(const char* const*)town + kTownVtHas))(town, fac) != 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* ANY THREAD: one note queued (fixed size, interlocked, no allocation) */
void FoodNotePut(void* ch, void* town, void* townFac, void* eaterFac, void* houseFac, const float* pos, int reason)
{
    const LONG64 idx = ::InterlockedIncrement64(&g_foodHead) - 1;
    FoodNote& n = g_foodRing[(size_t)(idx % kFoodRingCap)];
    ::InterlockedExchange64(&n.seq, 0);
    n.ch = ch; n.town = town; n.townFac = townFac; n.eaterFac = eaterFac; n.houseFac = houseFac;
    n.pos[0] = pos[0]; n.pos[1] = pos[1]; n.pos[2] = pos[2]; n.reason = reason;
    ::InterlockedExchange64(&n.seq, idx + 1);   /* a full barrier: the fields above are visible before the slot reads as written */
}
/* the engine's side of teamstub::MateHouseTownStep, for the check of `self`: the reads the check itself makes and its two set calls.
   Every member runs inside MateHouseTownNow's guard */
struct MateHouseEngine
{
    char* ch; void* town; void* townFac; void* houseFac;
    static void* FactionOf(void* o) { return ((FoodFacFn)*(void* const*)(*(const char* const*)o + kFoodVtFaction))(o); }
    void* EaterFaction() { return ch != 0 ? FactionOf(ch) : 0; }
    void* TownFaction() { townFac = town != 0 ? FactionOf(town) : 0; return townFac; }
    void* HouseFaction()
    {   /* 'where am I' (vt+0x1D8, a hand) -> the building, or 0 */
        const void* const where = ((FoodFacFn)*(void* const*)(*(const char* const*)ch + kFoodVtWhere))(ch);
        void* const b = where != 0 ? ((void* (*)(const void*))(g_base + (uintptr_t)kFoodHandBldRva))(where) : 0;
        houseFac = b != 0 ? FactionOf(b) : 0;
        return houseFac;
    }
    int IsPlayers(void* f) { return *(void* const*)((const char*)f + kFoodFacPlayer) != 0 ? 1 : 0; }
    int TownHas(void* f) { return ((TownHasFn)*(void* const*)(*(const char* const*)town + kTownVtHas))(town, f) != 0 ? 1 : 0; }
    void TownAdd(void* f)
    {
        void* const set = (char*)town + kTownFacSet;
        void* key = f;
        void* answer[2] = { 0, 0 };   /* the entry's place and whether it is new */
        void* const entry = ((void* (*)(void*, void**))(g_base + (uintptr_t)kFacSetNodeRva))(set, &key);
        ((void* (*)(void*, void**, void*, char))(g_base + (uintptr_t)kFacSetInsertRva))(set, answer, entry, 0);
    }
};
int g_mateHouseOn = 0;   /* 1 = the hook and its three calls are there (set at install) */
volatile LONG64 g_mateHouseAdded = 0, g_mateHouseAlready = 0, g_mateHouseFaults = 0;
/* the check's own thread, before the check */
void MateHouseTownNow(void* self)
{
    __try
    {
        MateHouseEngine e;
        const char* const rec = *(const char* const*)((const char*)self + kFoodRec);
        e.ch = *(char* const*)((const char*)self + kFoodEater);
        e.town = rec != 0 ? *(void* const*)(rec + kFoodRecTown) : 0;
        e.townFac = 0; e.houseFac = 0;
        const int r = teamstub::MateHouseTownStep(e, g_town1Cells, kBoxCells);
        if (r == teamstub::kMateHouseAlready) ::InterlockedIncrement64(&g_mateHouseAlready);
        if (r != teamstub::kMateHouseAdded) return;
        ::InterlockedIncrement64(&g_mateHouseAdded);
        const float none[3] = { 0.0f, 0.0f, 0.0f };
        FoodNotePut(e.ch, e.town, e.townFac, 0, e.houseFac, none, swreportlog::kFoodTownTook);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { ::InterlockedIncrement64(&g_mateHouseFaults); }
}
/* ANY THREAD: after the check said no - a player's character's note queued */
void FoodNoteRefusal(void* self)
{
    void* ch = 0; void* eaterFac = 0;
    const int player = FoodEaterPod(self, &ch, &eaterFac);
    if (player < 0) { ::InterlockedIncrement64(&g_foodFaults); return; }
    if (player != 1) return;   /* not a player's character: never noted */
    float hunger = 0.0f;
    const int hungerRead = FoodHungerPod(self, &hunger);
    if (swreportlog::FoodHungry(hungerRead, hunger, g_foodHungerLimitRead, g_foodHungerLimit) == 0) { ::InterlockedIncrement64(&g_foodNotHungry); return; }   /* review fold 1: only a hungry character */
    void* town = 0; void* townFac = 0;
    float pos[3];
    if (FoodTownPod(self, &town, &townFac, pos) == 0) { ::InterlockedIncrement64(&g_foodFaults); return; }
    int mate = 0;
    if (town != 0 && townFac != 0)
    {
        if (townFac == eaterFac) mate = 1;
        for (int k = 0; k < kBoxCells && mate == 0; ++k) if (g_town1Cells[k] != 0 && g_town1Cells[k] == townFac) mate = 1;
        if (mate == 0) mate = FoodTownHasPod(town, eaterFac);   /* a house of this player's or a teammate's there: the no came later */
    }
    const int reason = swreportlog::FoodRefusalReason(1, player, town != 0 ? 1 : 0, mate);
    if (reason == swreportlog::kFoodNone) return;
    const unsigned long long key = swreportlog::FoodSeenKey((unsigned long long)(uintptr_t)ch, reason);
    const int slot = swreportlog::FoodSeenSlot(key, kFoodSeenCap);
    if ((unsigned long long)(uintptr_t)g_foodSeen[slot] == key) { ::InterlockedIncrement64(&g_foodRepeat); return; }
    ::InterlockedExchangePointer((void* volatile*)&g_foodSeen[slot], (void*)(uintptr_t)key);
    FoodNotePut(ch, town, townFac, eaterFac, 0, pos, reason);
    ::InterlockedIncrement64(&g_foodNoted);
}
/* the hook: a teammate's house first, then the check, its answer returned unchanged on every road */
float detour_FoodCheck(void* self, void* a2, void* a3, void* a4)
{
    if (g_mateHouseOn != 0 && self != 0) MateHouseTownNow(self);
    const float r = orig_FoodCheck(self, a2, a3, a4);
    ::InterlockedIncrement64(&g_foodCalls);
    if (r == 0.0f && self != 0)
    {
        ::InterlockedIncrement64(&g_foodNo);
        FoodNoteRefusal(self);
    }
    return r;
}
/* MAIN THREAD: the nearest town of faction f to pos and whether it covers pos at 1.25; 1 found, 0 none, -1 no rows / faulted */
int FoodNearestPod(void* f, const float* pos, void** town, int* covers, float* dist)
{
    *town = 0; *covers = 0; *dist = -1.0f;
    if (g_base == 0 || kFoodNearestRva == 0 || kFoodTownListRva == 0 || kTeamTownInsideRva == 0 || f == 0) return -1;
    __try
    {
        void* list = *(void* const*)(g_base + (uintptr_t)kFoodTownListRva);
        if (list == 0) return -1;
        void* t = ((TeamTownNearestFn)(g_base + (uintptr_t)kFoodNearestRva))(list, pos, f, 0, 0, 10);
        if (t == 0) return 0;
        *town = t;
        *covers = ((TeamTownInsideFn)(g_base + (uintptr_t)kTeamTownInsideRva))(t, pos, kFoodTownScale) != 0 ? 1 : 0;
        const float* c = (const float*)((const char*)t + 0x48);   /* x at +0x48, z at +0x50: what the search measures */
        const float dx = c[0] - pos[0], dz = c[2] - pos[2];
        *dist = std::sqrt(dx * dx + dz * dz);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
std::string FoodTownName(void* t)
{
    if (t == 0) return std::string();
    char n[96];
    return ObjRecordNamePod(t, n, (int)sizeof n) != 0 ? std::string(n) : std::string("unread");
}
std::string FoodFacName(void* f)
{
    if (f == 0) return std::string();
    char n[96];
    return ShopFacNamePod(f, n, (int)sizeof n) != 0 ? std::string(n) : std::string("unread");
}
int FoodFacIsPlayerPod(void* f)
{
    __try { return (f != 0 && *(void* const*)((const char*)f + kFoodFacPlayer) != 0) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* MAIN THREAD: one note's line - a refusal once per character per reason, a town that took this player's faction each time */
void FoodSay(const FoodNote& n)
{
    const unsigned int uid = FindSpawnedUid(n.ch);
    if (n.reason == swreportlog::kFoodTownTook)
    {
        DebugLog(swreportlog::FoodTownTookLine(uid, FoodTownName(n.town), FoodFacName(n.townFac), FoodFacName(n.houseFac)));
        return;
    }
    int at = -1;
    for (int i = 0; i < kFoodSaidCap; ++i) if (g_foodSaid[i].uid == uid && g_foodSaid[i].said != 0) { at = i; break; }
    if (at < 0) { at = g_foodSaidNext; g_foodSaidNext = (g_foodSaidNext + 1) % kFoodSaidCap; g_foodSaid[at].uid = uid; g_foodSaid[at].said = 0; }
    int reason = n.reason;
    void* nearest = 0;
    float dist = -1.0f;
    if (reason == swreportlog::kFoodNoTown)
    {
        int covers = 0, found = FoodNearestPod(n.eaterFac, n.pos, &nearest, &covers, &dist);
        for (int k = 0; k < kBoxCells && found != 1; ++k)
            if (g_town1Cells[k] != 0 && g_town1Cells[k] != n.eaterFac) found = FoodNearestPod(g_town1Cells[k], n.pos, &nearest, &covers, &dist);
        reason = swreportlog::FoodRefineNoTown(reason, found == 1 ? 1 : 0, covers);
    }
    if (swreportlog::FoodOnceDue(&g_foodSaid[at].said, reason) == 0) { ++g_foodAgain; return; }
    const int gate = QuietLogDecide(&s_rlFood, "[FOOD] refused", (unsigned long long)uid, SW_UIDKEY);
    if (gate == kLogGateDrop) return;
    int mate = 0;
    for (int k = 0; k < kBoxCells && n.townFac != 0; ++k) if (g_town1Cells[k] == n.townFac) mate = 1;
    const int game = swreportlog::FoodTownGame(n.town != 0 ? 1 : 0, (n.townFac != 0 && n.townFac == (void*)coop::LocalPlayerFaction()) ? 1 : 0, mate,
                                               FoodFacIsPlayerPod(n.townFac));
    ++g_foodLines;
    RateLogOut(gate, swreportlog::FoodLine(uid, reason, FoodTownName(n.town), game, FoodFacName(n.townFac), FoodFacName(n.eaterFac),
                                           n.pos[0], n.pos[1], n.pos[2], FoodTownName(nearest), (double)dist));
}
/* MAIN THREAD: the notes queued since the last drain; a slot overwritten before it was read is counted lost */
void FoodDrain()
{
    const long long head = (long long)g_foodHead;
    g_foodLost += swreportlog::FoodRingCatchUp(head, &g_foodTail, kFoodRingCap);   /* a full ring: the oldest notes are gone, counted */
    while (g_foodTail < head)
    {
        FoodNote& s = g_foodRing[(size_t)(g_foodTail % kFoodRingCap)];
        const LONG64 want = (LONG64)g_foodTail + 1;
        const int slot = swreportlog::FoodSlotRead((long long)::InterlockedCompareExchange64(&s.seq, 0, 0), g_foodTail);
        if (slot == swreportlog::kFoodSlotWait) break;   /* claimed, still being written: the next drain */
        if (slot == swreportlog::kFoodSlotLost) { ++g_foodLost; ++g_foodTail; continue; }   /* a later note took the slot */
        FoodNote n;
        n.seq = 0; n.ch = s.ch; n.town = s.town; n.townFac = s.townFac; n.eaterFac = s.eaterFac; n.houseFac = s.houseFac;
        n.pos[0] = s.pos[0]; n.pos[1] = s.pos[1]; n.pos[2] = s.pos[2]; n.reason = s.reason;
        const LONG64 after = ::InterlockedCompareExchange64(&s.seq, 0, 0);
        ++g_foodTail;
        if (after != want) { ++g_foodLost; continue; }   /* overwritten while copied */
        FoodSay(n);
    }
}
std::string FoodReportPart()
{
    std::string t = " food[hook,calls,no,notHungry,noted,repeat,faults]=" + PN((long long)g_foodHook) + "," + PN((long long)g_foodCalls) + "," + PN((long long)g_foodNo);
    t += "," + PN((long long)g_foodNotHungry) + "," + PN((long long)g_foodNoted) + "," + PN((long long)g_foodRepeat) + "," + PN((long long)g_foodFaults);
    t += " foodLines[written,again,lost]=" + PN(g_foodLines) + "," + PN(g_foodAgain) + "," + PN(g_foodLost);
    t += " teamHouseFood[on,townsJoined,alreadyIn,faults]=" + PN((long long)g_mateHouseOn) + "," + PN((long long)g_mateHouseAdded)
       + "," + PN((long long)g_mateHouseAlready) + "," + PN((long long)g_mateHouseFaults);
    return t;
}
/* at InstallPolicy: the hook goes in only when the row is there and the start check accepted it (addresses.h AddrEntryUsable). A missing
   hunger limit switches off only the [FOOD] refusal lines; a missing set or building row only the teammate's house */
void FoodHookInstall()
{
    const std::string off = " - no [FOOD] lines, and this player's hungry characters do not eat in a teammate's house in an NPC town";
    if (kFoodCheckRva == 0) { DebugLog("[FOOD] the 'Getting food' check hook is NOT installed: no address row GetFoodCheck (not in this game's table, or its bytes did not match)" + off); return; }
    unsigned char lim[4];
    if (kFoodHungerLimitRva == 0) DebugLog("[FOOD] no address row FoodNeedHungerLimit (the hunger need's limit) - no refusal lines");
    else if (!BoxReadPod((const void*)(g_base + (uintptr_t)kFoodHungerLimitRva), lim, 4)) ErrorLog("[FOOD] the hunger need's limit could not be read - no refusal lines");
    else
    {
        std::memcpy(&g_foodHungerLimit, lim, 4);
        g_foodHungerLimitRead = 1;
    }
    if (coop::AddrEntryUsable(kFoodCheckRva) == 0)
    { ErrorLog("[FOOD] the 'Getting food' check hook is NOT installed: the start check did not accept its address row" + off); return; }
    g_mateHouseOn = (kFoodHandBldRva != 0 && kFacSetNodeRva != 0 && kFacSetInsertRva != 0 && coop::AddrEntryUsable(kFacSetNodeRva) != 0
                     && coop::AddrEntryUsable(kFacSetInsertRva) != 0) ? 1 : 0;
    if (coop::AddHook((void*)(g_base + (uintptr_t)kFoodCheckRva), (void*)&detour_FoodCheck, (void**)&orig_FoodCheck) != coop::SUCCESS)
    { g_mateHouseOn = 0; ErrorLog("[FOOD] AddHook on the 'Getting food' check FAILED" + off); return; }
    g_foodHook = 1;
    DebugLog(std::string("[FOOD] the 'Getting food' check hook is installed (its answer is returned unchanged)")
             + (g_mateHouseOn != 0 ? " - this player's hungry characters eat in a teammate's house in an NPC town, as its owner does"
                                   : " - an address row of the town's faction set is missing: a teammate's house in an NPC town still feeds only its owner"));
}

/* at install: the site must be `call rel32` whose target (through its E9 thunk) starts with 0x927040's own bytes; the target is kept
   as the original, a page near the site gets `jmp [rip] -> TeamTownSearch`, and the call's rel32 is pointed at it */
int TeamTownGate1Install(uintptr_t site)
{
    unsigned char c[5], th[5], head[11];
    if (!BoxReadPod((const void*)site, c, 5) || c[0] != 0xE8) { g_town1Why = "the site is not a call (another mod?)"; return 0; }
    int rel = 0;
    std::memcpy(&rel, c + 1, 4);
    const uintptr_t target = site + 5 + (intptr_t)rel;
    uintptr_t body = target;
    if (!BoxReadPod((const void*)target, th, 5)) { g_town1Why = "the call's target could not be read"; return 0; }
    if (th[0] == 0xE9) { int r2 = 0; std::memcpy(&r2, th + 1, 4); body = target + 5 + (intptr_t)r2; }
    /* the game's own bytes there (AddrGameCode): the function is only called, so another mod's hook on it changes nothing here */
    if (coop::AddrGameCode((unsigned long long)(body - g_base), head, 11) == 0 || std::memcmp(head, kTeamTownNearestHead, 11) != 0) { g_town1Why = "the call's target is not the town list's nearest-town search (another mod?)"; return 0; }
    unsigned char* page = (unsigned char*)BoxAllocNear(site);
    if (page == 0) { g_town1Why = "no page for the jump within reach of the site"; return 0; }
    const long long nrel = (long long)((intptr_t)page - (intptr_t)(site + 5));
    if (nrel > 0x7FFFFFF0LL || nrel < -0x7FFFFFF0LL) { ::VirtualFree(page, 0, MEM_RELEASE); g_town1Why = "the jump page is out of reach"; return 0; }
    const unsigned long long to = (unsigned long long)(uintptr_t)&TeamTownSearch;
    page[0] = 0xFF; page[1] = 0x25; page[2] = page[3] = page[4] = page[5] = 0x00;
    std::memcpy(page + 6, &to, 8);
    {   /* the written jump page becomes execute-read (T-940) */
        DWORD was = 0;
        if (!::VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &was)) { ::VirtualFree(page, 0, MEM_RELEASE); g_town1Why = "the jump page could not be made execute-read"; return 0; }
    }
    ::FlushInstructionCache(::GetCurrentProcess(), page, 14);
    g_town1Orig = (TeamTownNearestFn)target;
    const int r32 = (int)nrel;
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)(site + 1), 4, PAGE_EXECUTE_READWRITE, &oldProt)) { g_town1Orig = 0; ::VirtualFree(page, 0, MEM_RELEASE); g_town1Why = "VirtualProtect refused"; return 0; }
    std::memcpy((void*)(site + 1), &r32, 4);
    DWORD ignored = 0;
    ::VirtualProtect((void*)(site + 1), 4, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, 5);
    g_town1Why = "patched";
    return 1;
}
/* at install: the 8 bytes at the site must be exactly `test al,al / je rel32` (kTownGateTestOrig, the same je distance on both
   builds); the je's target is kept as the refusal, the stub is built on its own page and the site becomes `jmp stub` + 3 NOPs */
int TeamTownGate2Install(uintptr_t site)
{
    unsigned char now[teamstub::kTownGateOrigLen];
    if (!BoxReadPod((const void*)site, now, teamstub::kTownGateOrigLen)) { g_town2Why = "the site could not be read"; return 0; }
    if (std::memcmp(now, kTownGateTestOrig, teamstub::kTownGateOrigLen) != 0) { g_town2Why = "the 8 bytes at the site are not the expected test (another mod?)"; return 0; }
    int jrel = 0;
    std::memcpy(&jrel, now + 4, 4);
    const unsigned long long refuseTo = (unsigned long long)(site + 8 + (intptr_t)jrel);
    unsigned char* stub = (unsigned char*)BoxAllocNear(site);
    if (stub == 0) { g_town2Why = "no page for the stub within a jump of the site"; return 0; }
    const long long rel = (long long)((intptr_t)stub - (intptr_t)(site + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(stub, 0, MEM_RELEASE); g_town2Why = "the stub page is out of jump range"; return 0; }
    BoxCells* cells = (BoxCells*)(stub + kBoxCellsOff);
    for (int k = 0; k < kBoxCells; ++k) cells->cell[k] = 0;
    cells->hits = 0;
    volatile LONG64* calls = (volatile LONG64*)(stub + kBoxCellsOff + sizeof(BoxCells));
    *calls = 0;
    if (teamstub::TownGateStubBuild(stub, (unsigned long long)site, refuseTo, kBoxCells, (int)kBoxCellsOff) != teamstub::TownGateStubLenFor(kBoxCells))
    { ::VirtualFree(stub, 0, MEM_RELEASE); g_town2Why = "the stub came out at an unexpected length"; return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), stub, 0x1000);
    unsigned char patch[8];
    patch[0] = 0xE9;
    const int rel32 = (int)rel;
    std::memcpy(patch + 1, &rel32, 4);
    patch[5] = patch[6] = patch[7] = 0x90;
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)site, 8, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(stub, 0, MEM_RELEASE); g_town2Why = "VirtualProtect refused"; return 0; }
    std::memcpy((void*)site, patch, 8);
    DWORD ignored = 0;
    ::VirtualProtect((void*)site, 8, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, 8);
    g_town2Calls = calls;
    g_town2Cells = cells;
    g_town2Why = "patched";
    return 1;
}

/* ---- T-1309 (owner 1187 a, 512): A TEAMMATE'S GATE OR DOOR IS "MINE" TO THIS PLAYER'S CHARACTERS, AS THE OWNER'S OWN ----------------
   The lock / unlock tasks (77 / 78 / 79 / 80, the player's unlock order 140, 162, 198) start only when the task-condition 0x46, the
   engine's "is this object mine" test isObjectMine (row TaskObjectMineFactionTest's function: 1.0.65 0x5A3180 / 1.0.68 0x5A3C10),
   says yes; the bash / smash tasks (81 / 123 / 226 / 272 / 287 / 290) ask it negated. Its one reference (Read, a full rel32 scan of
   the 1.0.65 exe: the E9 thunk 0xABA0 and one `lea` of that thunk) is the condition table's registration at 0x61553D (`mov ecx,0x46`),
   so it is asked only by the task-start check 0x60EEB0 - on the AI worker thread and on the main thread for a player's order. The
   test ends with the faction compare (teamstub.h kMineFactionTestOrig: `cmp rax, rdi / sete al`, rax the asking character's faction,
   rdi the object's, rsi the object). A teammate's gate or house door is owned on this game by that teammate's stand-in faction, so
   B's unlock order on A's gate failed on this compare (T2268, F-T1309-MINE). THE FIX (design B, the compare only): the 6 bytes become
   a jump to teamstub::MineStubBuild's stub - the same faction is the engine's yes, as before; otherwise the stub calls MineTeamAsk
   with both factions and the object, and that answer is the result. MineTeamAsk (ANY THREAD: reads the cells below, the factions'
   PlayerInterface field and the three object calls the engine itself made a moment earlier, all inside __try) applies
   teamstub::MineTeamAnswer: yes only when one side is a CURRENT teammate's stand-in (the cells PolicyTeammateFactions writes on the
   main thread when the team table changes; empty with no team), the other side is this game's player faction (its PlayerInterface)
   or another teammate's, and the object is not on the engine's own-cage road; a stranger's, a non-team player's, a town's and an
   NPC's object keep the engine's no, and with no team nothing is asked past the empty cells. Under owner 512 this also makes a
   teammate's door "mine" for the bash tasks (a teammate does not bash it), and answers a teammate's copy asking about this player's
   own building the same way (copies do not decide tasks here - their decisions are gated - so that side is the rule, not a road
   seen in a run). The earlier answers of the test (the cage road's no, the occupant list's yes, the faction's +0x80 list's yes) are
   untouched: they jump past the site to the epilogue. Written once at InstallPolicy. */
unsigned long long kMineFactionTestRva = 0; static AddrReg kMineFactionTestRva_reg("TaskObjectMineFactionTest", &kMineFactionTestRva);   /* Steam_1.0.65 0x5A3341 - a patch site, not a function */
using teamstub::kMineFactionTestOrig;   /* the compare and the epilogue's first two loads (src/common/teamstub.h, shared with the tests) */
void* volatile g_mineCells[kBoxCells];   /* this game's current teammates' factions (main thread writes, any thread reads) */
int g_mineHeld = 0;
const char* g_mineWhy = "not tried";
int g_minePatched = 0;
volatile LONG64 g_mineAsks = 0, g_mineHits = 0, g_mineCage = 0, g_mineFaults = 0;
typedef int (*MineKindFn)(void* thing);
typedef void* (*MinePtrFn)(void* thing);
/* the engine's own-cage road for this object (decomp_5a3180:23-27): kind (vt+0x20) 0, vt+0x78 non-null with +0x128 set, building
   function (vt+0x2F0) 8; -1 when a read faults */
int MineCagePod(void* thing)
{
    __try
    {
        void** vt = *(void***)thing;
        if (((MineKindFn)vt[0x20 / 8])(thing) != 0) return 0;
        void* const own = ((MinePtrFn)vt[0x78 / 8])(thing);
        if (own == 0 || *(void* const*)((const char*)own + 0x128) == 0) return 0;
        return (((MineKindFn)vt[0x2F0 / 8])(thing) == 8) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int MinePlayerPod(void* faction)   /* 1 the faction has a PlayerInterface (this game's player faction), 0 not, -1 a fault */
{
    __try { return (*(void* const*)((const char*)faction + 0x250) != 0) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* ANY THREAD - called by the stub only when the two factions differ (the engine's answer would be no); returns the answer (al) */
int MineTeamAsk(void* askerFac, void* objFac, void* thing)
{
    ::InterlockedIncrement64(&g_mineAsks);
    if (askerFac == 0 || objFac == 0 || thing == 0) return 0;
    const int askerMate = teamstub::MateCellsHas(g_mineCells, kBoxCells, askerFac);
    const int objMate = teamstub::MateCellsHas(g_mineCells, kBoxCells, objFac);
    if (askerMate == 0 && objMate == 0) return 0;   /* no team, or no teammate's faction on either side: the engine's no */
    const int askerPlayer = askerMate != 0 ? 0 : MinePlayerPod(askerFac);
    const int objPlayer = objMate != 0 ? 0 : MinePlayerPod(objFac);
    if (askerPlayer < 0 || objPlayer < 0) { ::InterlockedIncrement64(&g_mineFaults); return 0; }
    if (teamstub::MineTeamAnswer(0, askerMate, askerPlayer, objMate, objPlayer, 0) == 0) return 0;
    const int cage = MineCagePod(thing);
    if (cage < 0) { ::InterlockedIncrement64(&g_mineFaults); return 0; }
    if (teamstub::MineTeamAnswer(0, askerMate, askerPlayer, objMate, objPlayer, cage) == 0) { ::InterlockedIncrement64(&g_mineCage); return 0; }
    ::InterlockedIncrement64(&g_mineHits);
    return 1;
}
/* at install: the 16 bytes at the site must be exactly kMineFactionTestOrig; the stub is built on its own page (then execute-read)
   and the site becomes `jmp stub` + 1 NOP */
int MineTestInstall(uintptr_t site)
{
    unsigned char now[teamstub::kMineFactionOrigLen];
    if (!BoxReadPod((const void*)site, now, teamstub::kMineFactionOrigLen)) { g_mineWhy = "the site could not be read"; return 0; }
    if (std::memcmp(now, kMineFactionTestOrig, teamstub::kMineFactionOrigLen) != 0) { g_mineWhy = "the 16 bytes at the site are not the expected compare (another mod?)"; return 0; }
    unsigned char* stub = (unsigned char*)BoxAllocNear(site);
    if (stub == 0) { g_mineWhy = "no page for the stub within a jump of the site"; return 0; }
    const long long rel = (long long)((intptr_t)stub - (intptr_t)(site + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(stub, 0, MEM_RELEASE); g_mineWhy = "the stub page is out of jump range"; return 0; }
    if (teamstub::MineStubBuild(stub, (unsigned long long)site, (unsigned long long)(uintptr_t)&MineTeamAsk) != teamstub::kMineStubLen)
    { ::VirtualFree(stub, 0, MEM_RELEASE); g_mineWhy = "the stub came out at an unexpected length"; return 0; }
    {   /* the written stub page becomes execute-read (T-940); it holds no cells */
        DWORD was = 0;
        if (!::VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &was)) { ::VirtualFree(stub, 0, MEM_RELEASE); g_mineWhy = "the stub page could not be made execute-read"; return 0; }
    }
    ::FlushInstructionCache(::GetCurrentProcess(), stub, 0x1000);
    unsigned char patch[teamstub::kMineFactionTestLen];
    patch[0] = 0xE9;
    const int rel32 = (int)rel;
    std::memcpy(patch + 1, &rel32, 4);
    patch[5] = 0x90;
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)site, teamstub::kMineFactionTestLen, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(stub, 0, MEM_RELEASE); g_mineWhy = "VirtualProtect refused"; return 0; }
    std::memcpy((void*)site, patch, teamstub::kMineFactionTestLen);
    DWORD ignored = 0;
    ::VirtualProtect((void*)site, teamstub::kMineFactionTestLen, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, teamstub::kMineFactionTestLen);
    g_minePatched = 1;
    g_mineWhy = "patched";
    return 1;
}

/* ---- A SQUAD WITH NO TOWN LOOKS FOR A PLACE TO SIT (src/common/squadtownguard.h: the site, the bytes, the stub) ------------------
   The engine's step takes the squad's town unread and crashes when it has none; with the test in place such a squad goes the step's own
   "no target" way. Counted on the REPORT line; the first one of a session is logged with its squad's template. Without the row, or with
   other bytes at the site, nothing is written. */
unsigned long long kSquadTownEmptyRva = 0; static AddrReg kSquadTownEmptyRva_reg("TaskSquadTownEmptyTest", &kSquadTownEmptyRva);   /* a patch site, not a function */
const char* g_squadTownWhy = "not tried";
int g_squadTownPatched = 0;
volatile LONG64 g_squadTownCaught = 0;
volatile LONG g_squadTownFirst = 0;   /* 0 none yet, 1 its template is being read, 2 to be logged, 3 logged */
char g_squadTownTemplate[128];
/* ANY THREAD - called by the stub: the squad of `package` has no town. Package+0x88 is its squad */
void SquadTownEmptyNote(const void* package)
{
    ::InterlockedIncrement64(&g_squadTownCaught);
    if (g_squadTownFirst != 0 || ::InterlockedCompareExchange(&g_squadTownFirst, 1, 0) != 0) return;
    void* squad = 0;
    if (!BoxReadPod((const char*)package + 0x88, (unsigned char*)&squad, sizeof squad)) squad = 0;
    if (squad == 0 || coop::SquadTemplateSidPod(squad, g_squadTownTemplate, (int)sizeof g_squadTownTemplate) != 1) g_squadTownTemplate[0] = 0;
    ::InterlockedExchange(&g_squadTownFirst, 2);
}
int SquadTownInstall(uintptr_t site)
{
    unsigned char now[squadtown::kSiteLen];
    if (!BoxReadPod((const void*)site, now, (size_t)squadtown::kSiteLen)) { g_squadTownWhy = "the site could not be read"; return 0; }
    if (squadtown::SiteIsOurs(now) != 1) { g_squadTownWhy = "the 32 bytes at the site are not the expected ones (another mod?)"; return 0; }
    unsigned char* stub = (unsigned char*)BoxAllocNear(site);
    if (stub == 0) { g_squadTownWhy = "no page for the stub within a jump of the site"; return 0; }
    const long long rel = (long long)((intptr_t)stub - (intptr_t)(site + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(stub, 0, MEM_RELEASE); g_squadTownWhy = "the stub page is out of jump range"; return 0; }
    if (squadtown::StubBuild(stub, (unsigned long long)site, (unsigned long long)(uintptr_t)&SquadTownEmptyNote) != squadtown::kStubLen)
    { ::VirtualFree(stub, 0, MEM_RELEASE); g_squadTownWhy = "the stub came out at an unexpected length"; return 0; }
    DWORD was = 0;
    if (!::VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &was)) { ::VirtualFree(stub, 0, MEM_RELEASE); g_squadTownWhy = "the stub page could not be made execute-read"; return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), stub, 0x1000);
    unsigned char patch[squadtown::kPatchLen];
    squadtown::SitePatch(patch, (int)rel);
    DWORD oldProt = 0, ignored = 0;
    if (!::VirtualProtect((void*)site, squadtown::kPatchLen, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(stub, 0, MEM_RELEASE); g_squadTownWhy = "VirtualProtect refused"; return 0; }
    std::memcpy((void*)site, patch, squadtown::kPatchLen);
    ::VirtualProtect((void*)site, squadtown::kPatchLen, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, squadtown::kPatchLen);
    g_squadTownPatched = 1;
    g_squadTownWhy = "patched";
    return 1;
}
/* MAIN THREAD (PolicyKitTick): the one line of the first catch */
void SquadTownEmptyLook()
{
    if (g_squadTownFirst != 2) return;
    ::InterlockedExchange(&g_squadTownFirst, 3);
    DebugLog(std::string("[POLICY] a squad with no town looked for a place to sit - template '") + (g_squadTownTemplate[0] != 0 ? g_squadTownTemplate : "?")
             + "'; it found none instead of crashing the game (first only, the count: squadTownEmpty[...] on the REPORT)");
}

/* ---- T-1122 (owner 1499, manager decision 2026-11-05): A TEAMMATE'S TOWN PASSES THE ASSAULT'S PLAYER-TOWN TEST -------------------
   Package_PassingByTownAssault slot 12 (0x290410 / 1.0.68 0x290450, the assault-start test; T-1122 block below) goes on only for a
   town whose faction is a player faction (Read, capstone on both Steam builds, 1.0.65 shown; build/decomp_290410.txt):
     0x290481  call [rdx+0x58]                                 the town's faction (rax; the town rsi = the squad's target, null-checked)
     0x290484  48 83 B8 50 02 00 00 00   cmp qword [rax+0x250], 0   its PlayerInterface*
     0x29048C  0F 84 26 01 00 00         je 0x2905B8                EQUAL (ZF=1): not a player's town - return 0, no assault
   So ZF=0 means "a player": the research bench's polarity. A teammate's outpost town is held on this game under the teammate's
   stand-in faction (no PlayerInterface), so the raid on it never started its assault there (T2071: the borrower B holds A's outpost
   as A's stand-in town). What follows the gate reads no PlayerInterface (Read): the town's faction again (vt+0x58), the squad
   faction's relations +0x78 with the town's faction through 0x6B22E0 (an ally test: the faction pointer and the relation table only,
   decomp_6b22e0), 0x7ABC10 on the squad, 0x28FFE0 with the squad's faction (decomp_28ffe0), the town's vt+0x2F0 (Town 0x951180:
   town+0x3B0 != 0; TownBase 0x9502B0: 0), then the owner-faction search (the T-1122 sites below, with the team rule). THE FIX: the
   research bench's stub on this test (Test8Patch, the same 8-byte test): a faction in its cells answers ZF=0, as a player's; this
   game's own player faction as before (its PlayerInterface); every other faction as before (teamstub::AssaultTownGate). THE CELLS
   (AssaultCellsFill): this game's current teammates' stand-ins, and the stand-in of a player whose town a live campaign goes to,
   whichever game writes that campaign's record. While this game is in charge of the land at the outpost of a player outside its team,
   the raiders there are run here (another game's lent to it), and without the second kind of cell they would stand there and never
   assault. A base with nobody there stays safe: the same test still asks for a character of the town's owner - or of one of the
   owner's teammates, the search the team rule repeats - less than 2500 from the town (decomp_290410: the owner's find-near with
   0x16ADF20, an empty list returns 0; decomp_6b9c80: the awake characters on this game only), and a player who is not in the world has
   none on any game. The stub reads only rax and its own page. Written once at InstallPolicy. */
unsigned long long kAssaultTownTestRva = 0; static AddrReg kAssaultTownTestRva_reg("AssaultTownPlayerTest", &kAssaultTownTestRva);   /* Steam_1.0.65 0x290484 - a patch site, not a function */
using teamstub::kAssaultTownTestOrig;   /* the test, then its je's opcode (src/common/teamstub.h, shared with the tests) */
typedef char kAssaultOrigIsTest8[(teamstub::kAssaultTownOrigLen == 10 && teamstub::kAssaultTownTestLen == 8) ? 1 : -1];   /* Test8Patch's shape */
BoxCells* g_assaultCells = 0;
const char* g_assaultWhy = "not tried";
int g_assaultHeld = 0;
long long g_assaultSaidAt = 0;   /* MAIN THREAD: the hits at the last line */
int g_assaultSaid = 0;
const int kAssaultSayCap = 5;
DWORD g_assaultLookAt = 0;
DWORD g_assaultFillAt = 0;   /* MAIN THREAD: AssaultCellsFill's last run */

/* ---- T-1128 review HIGH 1: A COPY WORKER'S RESEARCH IS COUNTED ON ITS OWN GAME ONLY ---------------------------------------------
   ResearchBuilding::operate (row ResearchOperate: 1.0.65 0x29B890 / 1.0.68 0x29B8D0, the ResearchBuilding vtable's +0x4B0 on both
   builds - the slot ProductionBuilding::operate fills, items.cpp detour_prodOperate) is void(bench, Character* who, float dt): rcx the
   bench, rdx the worker (kept in rdi and passed as the worker to the science training 0x2974F0, which reads who+0x450), xmm2 the time
   step (Read, capstone). With the bench stubs above, a COPY of another game's character working a teammate's bench would add progress
   on this game while its own game counts the same work (and finished research is merged across the team: team.cpp) - the work counted
   twice, as T1321 found for machines. So operate is skipped for a copy worker exactly as factory and farm work are (T-610:
   farmwire.h WorkerIsCopy / MineWorkerSkip): each game counts only its own characters' work. This deliberately also changes the bench
   owner's own game: another player's copy working your own bench no longer counts there either - its own game counts it (the single
   count rule). The step is reached through the vtable slot the work task calls from Character::threadedUpdate (the AI worker thread,
   as for ProductionBuilding::operate - farm.cpp T-853 #9), so only the any-thread copy test is used: FindSpawnedUid (address
   compares) and the owned mirror (net::IsUidMineAnyThread); a "not mine" from an inexact mirror is no proof and the step runs (the
   T-610 fail-safe). A lone game is never touched. Hooked once at InstallPolicy. */
typedef void (*ResearchOperateFn)(void* bench, void* who, float dt);
unsigned long long kResearchOperateRva = 0; static AddrReg kResearchOperateRva_reg("ResearchOperate", &kResearchOperateRva);   /* Steam_1.0.65 0x29B890 - ResearchBuilding::operate, vtable +0x4B0 */
ResearchOperateFn orig_researchOperate = 0;
int g_resHook = 0;
volatile LONG64 g_resCopySkipped = 0;
void detour_researchOperate(void* bench, void* who, float dt)
{
    if (who != 0 && !RoleIsSingle())
    {
        const unsigned int whoUid = FindSpawnedUid(who);
        const int whoCopy = (whoUid != 0) ? coopfarm::WorkerIsCopy(whoUid, net::IsUidMineAnyThread(whoUid) ? 1 : 0,
                                                                   net::OwnedMirrorExactAnyThread() ? 1 : 0) : 0;
        if (coopfarm::MineWorkerSkip(0, whoCopy) != 0) { ::InterlockedIncrement64(&g_resCopySkipped); return; }
    }
    orig_researchOperate(bench, who, dt);
}

/* ---- T-968: ANOTHER PLAYER'S OUTPOST COPY KEEPS THE WORLD OBJECTS THE OWNER'S GAME KEEPS NEAR IT ---------------------------------
   The foliage routine (0x6D20C0, which places an area's scattered world objects - world buildings and boxes among them) leaves an
   object marked avoid-towns out when it stands inside the nearest town's no-foliage range (town+0x384, squared, against the
   distance to the town's centre), unless that town's faction (town+0x10, in rcx) is a player faction. Bytes, the same on both
   Steam builds (Confirmed; 1.0.65 0x6D229E, 1.0.68 0x6D25EE):
     48 83 B9 50 02 00 00 00   cmp qword [rcx+0x250], 0     the faction's PlayerInterface*
     75 34                     jne KEEP                     ZF=0: a player faction - the object is kept, whatever the range
   So ZF=0 means "a player", the polarity of the box / near-town stubs. Another player's outpost is shown on this game as a copy
   town under that player's stand-in faction, which has no PlayerInterface, so this game left out objects inside the copy's range
   that the owner's game keeps (a world box missing on one game only). THE FIX: the 8-byte test is replaced (E9 rel32 + 3 NOPs,
   ending at the jne) by a jump to coopcrime::SightStubBuild's stub built for rcx: it re-does the test (a player faction: ZF=0,
   as before), else compares the faction against cells holding EVERY stand-in faction on this game (a match: `cmp rcx, 0` with rcx
   non-zero, ZF=0 - kept, counted in hits), else re-does the test (ZF=1, as before) and jumps back to the jne at site + 8. The
   cells hold every stand-in, not only teammates': the owner's game keeps these objects near its own town whoever looks, so the
   copy must keep them for every other player's town (parity), team or not. The cells hold every other player's faction on this
   game - each stand-in in playerfaction.cpp's table, an old save's coop-peer, and each coop-p<n> record the loaded world carries
   for another slot (read at the world's first main-loop tick, before the first area read, because the save's record enters the
   table only when its player is resolved) - written on the main thread at each change (PolicyStandInFactions, from
   playerfaction.cpp StandInCellsRefresh). A faction keeps its cell while it stays (coopcrime::StableCellsPlace), so the stub
   never misses one while the set changes; each cell is written only when it changes. The stub reads only rcx
   and its own page, calls nothing and writes no register; any thread may run it (the routine's thread is not known). Town+0x384
   has no other reader (the only float read of it is this routine's), so this changes only which avoid-towns objects this game
   keeps near another player's town. Not giving the stand-in a PlayerInterface: see the box test above. Written once at
   InstallPolicy (the preload stage). */
unsigned long long kFoliageTownTestRva = 0; static AddrReg kFoliageTownTestRva_reg("FoliageTownOwnerTest", &kFoliageTownTestRva);   /* Steam_1.0.65 0x6D229E - a patch site, not a function */
const unsigned char kFoliageTownOrig[10] = { 0x48, 0x83, 0xB9, 0x50, 0x02, 0x00, 0x00, 0x00, 0x75, 0x34 };   /* the test, then its jne */
const int kFoliageTestLen = 8;
const int kFoliageCells = coop::kStandInTableCap + 1;   /* every stand-in the table can hold, and an old save's coop-peer */
struct FoliageCells { volatile LONG64 hits; void* volatile cell[kFoliageCells]; };   /* hits at +0, cell k at +8+8k (SightStubBuild's layout) */
typedef char kFoliageStubBeforeCells[(2 * kFoliageTestLen + 34 + 13 * kFoliageCells <= (int)kBoxCellsOff) ? 1 : -1];
typedef char kFoliageCellsInPage[((int)kBoxCellsOff + 8 + 8 * kFoliageCells <= 0x1000) ? 1 : -1];
FoliageCells* g_foliageCells = 0;
const char* g_foliageWhy = "not-tried";   /* one word: it is printed in the REPORT token */
int g_foliageHeld = 0;                     /* factions in the cells (MAIN THREAD) */
int g_foliageDrops = 0;                    /* stand-ins that did not fit at the last table write (MAIN THREAD) */
const void* g_foliagePlaced[kFoliageCells];   /* the placement the cells carry (MAIN THREAD; kept while the stub is not patched too) */
volatile LONG g_foliageReadGen = -1;          /* the world generation of the last first-area-read note (PolicyFoliageAreaRead) */
volatile LONG g_foliageAtFirstRead = -1;      /* factions in the cells at this world's first area read; -1 none read yet */
int FoliageTownTestPatch(uintptr_t site)
{
    unsigned char now[10];
    if (!BoxReadPod((const void*)site, now, 10)) { g_foliageWhy = "unreadable"; return 0; }
    if (std::memcmp(now, kFoliageTownOrig, 10) != 0) { g_foliageWhy = "not-expected"; return 0; }
    unsigned char* stub = (unsigned char*)BoxAllocNear(site);
    if (stub == 0) { g_foliageWhy = "no-page"; return 0; }
    const long long rel = (long long)((intptr_t)stub - (intptr_t)(site + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(stub, 0, MEM_RELEASE); g_foliageWhy = "out-of-range"; return 0; }
    FoliageCells* cells = (FoliageCells*)(stub + kBoxCellsOff);
    for (int k = 0; k < kFoliageCells; ++k) cells->cell[k] = 0;
    cells->hits = 0;
    if (coopcrime::SightStubBuild(stub, (unsigned long long)site, kFoliageCells, (int)kBoxCellsOff, 0, kFoliageTestLen, coopcrime::kSightRegRcx)
        != coopcrime::SightStubLenFor(kFoliageTestLen, kFoliageCells))
    { ::VirtualFree(stub, 0, MEM_RELEASE); g_foliageWhy = "bad-length"; return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), stub, 0x1000);
    unsigned char patch[kFoliageTestLen];
    patch[0] = 0xE9;
    const int rel32 = (int)rel;
    std::memcpy(patch + 1, &rel32, 4);
    patch[5] = patch[6] = patch[7] = 0x90;
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)site, kFoliageTestLen, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(stub, 0, MEM_RELEASE); g_foliageWhy = "protect-refused"; return 0; }
    std::memcpy((void*)site, patch, kFoliageTestLen);
    DWORD ignored = 0;
    ::VirtualProtect((void*)site, kFoliageTestLen, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, kFoliageTestLen);
    g_foliageCells = cells;
    g_foliageWhy = "patched";
    return 1;
}

/* ---- T-942 (owner 1187 a, 1188, 1189 a): ANOTHER PLAYER'S BOX AND CHARACTER - TEAMMATE / FRIEND / STRANGER ----------------------
   THE KIT TABLE: every other player's faction on this game (the stand-in list PolicyStandInFactions keeps, and this game's teammates
   PolicyTeammateFactions gives) with its class from swaccess::Classify (src/common/thingaccess.h): teammate (the team table),
   friend allowed / refused (that player's side towards this game's player is ally - its players tab - and the host's base-access
   option is / is not `shared`), stranger. Written on the MAIN THREAD only (PolicyKitTick, when the team, a standing between players,
   the option or this game's slot changes; pruned at once when a faction list changes, so a freed faction never stays); read by any
   thread (count first set to 0, then the rows, then the count - a reader in between finds nothing and keeps the engine's answer).
   This game's own player faction is never in it: it is told by its PlayerInterface (Faction+0x250).
   THE SITES (Read, build/decomp_*.txt for 1.0.65; bytes by capstone on both Steam exes):
   1  the stealing decision 0x710B70 (1.0.68 0x711740), InventoryGUI's 'is this move stealing?' for every item move between two
      windows (box or character on each side; 0x713150 right-click / shift-click, 0x714990 drop, 0x7118C0) and the box window's
      'Stealing chance' label (0x711D50:71): a function hook. The engine's answer first (it also makes the windows' records); a
      'stealing' answer becomes 'not stealing' when the side least this player's own is a teammate's or an allowed friend's, and
      (T-1222, before the table is asked) for a move between an ore rock's window and this player's own (NodeTakeClearsStealing).
   2  the item hover cursor 0x7FB8A0: `cmp qword [rax+0x250],0 ; jne` at 0x7FBA00 (1.0.68 0x7FC5A0), then the +0x1D0 test and the
      stealing cursor 0x15 / ALT hint: a cell stub (crime.cpp's sight stub) - a teammate's or allowed friend's owner takes the jne as
      a player faction does.
   3  the trade / loot window choice 0x790D00 (row ShowTradeWindow; 1.0.68 0x7918A0): `cmp qword [rax+0x250],0 ; setne bpl` at
      0x790DD8 (1.0.68 0x791978) on the other side's faction - bpl set opens its window with the +9 / +10 'free' flags (no stealing)
      and no shop window: the same cell stub; and a function hook that picks the window for another player's thing
      (swaccess::WindowFor): a box, or a character down or carried (the function's own test, Character_inRagdoll 0x7D08A0,
      decomp_790d00.txt:61), opens as a loot window (2) - stealing shown for anyone but a teammate or an allowed friend, no crime
      (crime.cpp refuses crimes between players); an AWAKE character (T-1167, owner 1633 / 1634: one trade system, teammates
      included - T-942's teammate "like own" window is retired) never opens the engine's window: the call is skipped and the
      player trade's own checks (TradeDivertAwake, the T-1167 block) open the mod's TRADE window, show "Out of trading range",
      or open nothing.
   4  the box click (buildingSelected's inline owner test 0x7FC241, the box stub above): its cells now hold the same teammate +
      allowed-friend set, written here.
   OWNER-MESSAGE HOOK POINT (not built here): the moves these sites allow reach the other player's box or character through
   items.cpp ItCrossTransfer (the mover's side) and ApplyItemRequest (the game that holds the box applies it). */
const int kKitCap = kFoliageCells + kBoxCells;
void* volatile g_kitFac[kKitCap];
volatile LONG g_kitWho[kKitCap];
volatile LONG g_kitN = 0;
void* g_kitMates[kBoxCells];   /* MAIN THREAD: the teammates PolicyTeammateFactions last gave */
int g_kitMatesN = 0;
bool g_kitDirty = true;        /* MAIN THREAD: a faction list changed - classify at the next tick */
long long g_kitRelEp = -1;
int g_kitPol = -1, g_kitMe = -2;
void* g_kitMine = 0;
void* volatile g_kitMineAny = 0;   /* T-1122: this game's own player faction for any thread - set with the table, 0 while engine writes are blocked */
DWORD g_kitAt = 0;
long long g_kitBuilds = 0;     /* full classifications */
int g_kitLike = 0, g_kitLikeDrops = 0;   /* teammates + allowed friends in the stub cells; those past the cells */
int g_kitCount[swaccess::kWhoCount];     /* the table's rows by class at the last write (MAIN THREAD) */
/* the per-site counters: [team, friend allowed, friend refused, stranger] (swaccess::CounterOf) */
volatile LONG64 g_stealJudged[swaccess::kCounters];   /* site 1: the engine said 'stealing' (team / friend cleared, the rest kept) */
volatile LONG64 g_stealOffMain = 0;                    /* site 1 judged off the main thread (the engine's thread is measured, not assumed) */
volatile LONG64 g_stealWorldNode = 0;                  /* site 1: a rock's window and this player's own - 'stealing' cleared (T-1222) */
volatile LONG64 g_tradeJudged[swaccess::kCounters];   /* site 3: window opens on another player's thing */
volatile LONG64 g_tradeNoWindow = 0;                   /* site 3: an awake character of a stranger / refused friend: no window */
volatile LONG64 g_tradeNever = 0;                      /* site 3: the caller's choice changed to 'never a shop window' */
volatile LONG64 g_tradeDivert = 0;                     /* site 3 (T-1167): an awake character of another player - the engine's window skipped, the TRADE road asked */
int g_stealHook = 0, g_tradeHook = 0;
/* T-1571: the money-trade question of a window pair, and the open shop's owner */
int g_moneyPairHook = 0, g_moneyTraderHook = 0;        /* 1 hooked, 0 not installed, -1 AddHook failed, -2 no row, -3 the stealing decision is not hooked */
volatile LONG64 g_moneyFreeTeam = 0;                   /* the engine said 'money' for this player's own window and a teammate's building: answered no */
volatile LONG64 g_moneyFreeNode = 0;                   /* the same for a rock */
volatile LONG64 g_moneyFreeOffMain = 0;                /* of both, asked off the main thread (counted, not logged) */
volatile LONG64 g_moneyTraderFound = 0;                /* the open shop found among all windows where the engine's one pair did not name it */
volatile LONG64 g_moneyTraderNone = 0;                 /* looked for, none open: the engine's own answer kept */
FoliageCells* g_hoverCells = 0;
const char* g_hoverWhy = "not-tried";
FoliageCells* g_tradeCells = 0;
const char* g_tradeWhy = "not-tried";
const void* g_kitPlaced[kFoliageCells];   /* the placement the hover and trade cells carry (MAIN THREAD) */
const void* g_boxPlaced[kBoxCells];       /* the placement the box click cells carry (MAIN THREAD) */
unsigned long long kStealFlagRva = 0; static AddrReg kStealFlagRva_reg("InventoryGUI_stealFlag", &kStealFlagRva);   /* Steam_1.0.65 0x710B70 */
unsigned long long kMoneyPairRva = 0; static AddrReg kMoneyPairRva_reg("IsTradingForMoney", &kMoneyPairRva);   /* Steam_1.0.65 0x70F340 / 1.0.68 0x70FF10 - HOOKED */
unsigned long long kMoneyTraderRva = 0; static AddrReg kMoneyTraderRva_reg("TradingForMoney", &kMoneyTraderRva);   /* Steam_1.0.65 0x710240 / 1.0.68 0x710E10 - HOOKED */
unsigned long long kMoneyWindowsRva = 0; static AddrReg kMoneyWindowsRva_reg("InvGuiRecordMap", &kMoneyWindowsRva);   /* Steam_1.0.65 0x2131B90: the open windows' table (read only) */
unsigned long long kItemHoverOwnerTestRva = 0; static AddrReg kItemHoverOwnerTestRva_reg("ItemHoverOwnerTest", &kItemHoverOwnerTestRva);   /* Steam_1.0.65 0x7FBA00 - a patch site */
unsigned long long kTradeTargetOwnerTestRva = 0; static AddrReg kTradeTargetOwnerTestRva_reg("TradeWindowTargetOwnerTest", &kTradeTargetOwnerTestRva);   /* Steam_1.0.65 0x790DD8 - a patch site */
unsigned long long kKitShowTradeRva = 0; static AddrReg kKitShowTradeRva_reg("ShowTradeWindow", &kKitShowTradeRva);   /* Steam_1.0.65 0x790D00 */
unsigned long long kKitInRagdollRva = 0; static AddrReg kKitInRagdollRva_reg("Character_inRagdoll", &kKitInRagdollRva);   /* Steam_1.0.65 0x7D08A0: down or carried */
const unsigned char kItemHoverOrig[10] = { 0x48, 0x83, 0xB8, 0x50, 0x02, 0x00, 0x00, 0x00, 0x75, 0x12 };   /* the test, then its jne */
const unsigned char kTradeTargetOrig[10] = { 0x48, 0x83, 0xB8, 0x50, 0x02, 0x00, 0x00, 0x00, 0x40, 0x0F };   /* the test, then setne bpl's first bytes */
typedef char kKitPolicyShared[(swaccess::kPolicyShared == coop::kPolicyShared && swaccess::kPolicyOwner == coop::kPolicyOwner
                               && swaccess::kPolicyLocked == coop::kPolicyLocked && swaccess::kPolicyUnknown == coop::kPolicyUnknown) ? 1 : -1];

int KitClassOfPod(void* faction)
{
    if (!Plaus(faction)) return swaccess::kNotPlayer;
    void* pi = 0;
    if (IsPlayerFieldPod(faction, &pi) != 1) return swaccess::kNotPlayer;
    if (pi != 0) return swaccess::kOwn;
    const int n = (int)g_kitN;
    for (int k = 0; k < n && k < kKitCap; ++k)
        if (g_kitFac[k] == faction) return (int)g_kitWho[k];
    return swaccess::kNotPlayer;
}
/* the 8-byte owner test at `site` (`orig` = it and the 2 bytes after it) replaced by a jump to the sight stub with kFoliageCells
   cells (rax holds the faction); out / why get the result. Written once at InstallPolicy. */
int KitStubPatch(uintptr_t site, const unsigned char* orig, FoliageCells*& out, const char*& why)
{
    unsigned char now[10];
    if (!BoxReadPod((const void*)site, now, 10)) { why = "unreadable"; return 0; }
    if (std::memcmp(now, orig, 10) != 0) { why = "not-expected"; return 0; }
    unsigned char* stub = (unsigned char*)BoxAllocNear(site);
    if (stub == 0) { why = "no-page"; return 0; }
    const long long rel = (long long)((intptr_t)stub - (intptr_t)(site + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(stub, 0, MEM_RELEASE); why = "out-of-range"; return 0; }
    FoliageCells* cells = (FoliageCells*)(stub + kBoxCellsOff);
    for (int k = 0; k < kFoliageCells; ++k) cells->cell[k] = 0;
    cells->hits = 0;
    if (coopcrime::SightStubBuild(stub, (unsigned long long)site, kFoliageCells, (int)kBoxCellsOff) != coopcrime::SightStubLenFor(8, kFoliageCells))
    { ::VirtualFree(stub, 0, MEM_RELEASE); why = "bad-length"; return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), stub, 0x1000);
    unsigned char patch[8];
    patch[0] = 0xE9;
    const int rel32 = (int)rel;
    std::memcpy(patch + 1, &rel32, 4);
    patch[5] = patch[6] = patch[7] = 0x90;
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)site, 8, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(stub, 0, MEM_RELEASE); why = "protect-refused"; return 0; }
    std::memcpy((void*)site, patch, 8);
    DWORD ignored = 0;
    ::VirtualProtect((void*)site, 8, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, 8);
    out = cells;
    why = "patched";
    return 1;
}
void KitAdd(const void** facs, int* who, int* n, const void* f, int cls)
{
    if (f == 0 || *n >= kKitCap) return;
    for (int i = 0; i < *n; ++i) if (facs[i] == f) return;
    facs[*n] = f; who[*n] = cls; ++*n;
}
/* MAIN THREAD. The table and every stub's cells written again. classify: each faction judged afresh (its standing read through
   the engine's accessor - only while engine writes are allowed); otherwise (a faction list changed) a faction keeps the class it
   had, except that one no longer a teammate is a stranger until the next tick judges it. Nothing is kept while engine writes are
   blocked (a world loading or torn down: the factions may be freed). */
void KitBuild(bool classify)
{
    const void* facs[kKitCap];
    int who[kKitCap];
    int n = 0;
    void* mineAny = 0;
    if (!coop::EngineWritesBlocked())
    {
        const int pol = coop::BasePolicyValue();
        ::Faction* mine = coop::LocalPlayerFaction();
        if (Plaus(mine)) mineAny = (void*)mine;
        for (int k = 0; k < g_kitMatesN; ++k) KitAdd(facs, who, &n, g_kitMates[k], swaccess::kTeam);
        for (int k = 0; k < kFoliageCells; ++k)
        {
            const void* f = g_foliagePlaced[k];
            if (f == 0) continue;
            const bool mate = coop::PolicyTeammateFaction((void*)f);
            int cls = swaccess::kStranger;
            if (mate) cls = swaccess::kTeam;
            else if (classify)
            {
                /* that player's own side towards this game's player, as its players tab set it - no team fold */
                float v = 0.0f; unsigned flags = 0;
                const int read = Plaus(mine) ? coop::RelationsTheirSideRaw((::Faction*)f, mine, &v, &flags) : 0;
                cls = swaccess::Classify(false, true, false, swaccess::TabAlly(read, v, (flags & 1u) != 0), pol);
            }
            else
            {
                const int was = KitClassOfPod((void*)f);
                if (was == swaccess::kFriendAllowed || was == swaccess::kFriendRefused) cls = swaccess::Classify(false, true, false, true, pol);
            }
            KitAdd(facs, who, &n, f, cls);
        }
    }
    ::InterlockedExchange(&g_kitN, 0);
    for (int k = 0; k < kKitCap; ++k)
    {
        g_kitWho[k] = (k < n) ? (LONG)who[k] : 0;
        g_kitFac[k] = (k < n) ? (void*)facs[k] : 0;
    }
    ::InterlockedExchange(&g_kitN, (LONG)n);
    g_kitMineAny = mineAny;
    for (int c = 0; c < swaccess::kWhoCount; ++c) g_kitCount[c] = 0;
    for (int k = 0; k < n; ++k) if (who[k] >= 0 && who[k] < swaccess::kWhoCount) ++g_kitCount[who[k]];
    /* the stubs' cells: teammates and allowed friends - a faction keeps its cell while it stays */
    const void* like[kKitCap];
    int likeDrops = 0;
    const int nl = swaccess::LikeOwnList(facs, who, n, like, kKitCap, &likeDrops);
    const void* next[kFoliageCells];
    int drops = 0;
    g_kitLike = coopcrime::StableCellsPlace(g_kitPlaced, like, nl, next, kFoliageCells, &drops);
    g_kitLikeDrops = drops + likeDrops;
    for (int k = 0; k < kFoliageCells; ++k)
    {
        g_kitPlaced[k] = next[k];
        if (g_hoverCells != 0 && g_hoverCells->cell[k] != next[k]) g_hoverCells->cell[k] = (void*)next[k];
        if (g_tradeCells != 0 && g_tradeCells->cell[k] != next[k]) g_tradeCells->cell[k] = (void*)next[k];
    }
    const void* nextBox[kBoxCells];
    int boxDrops = 0;
    g_boxHeld = coopcrime::StableCellsPlace(g_boxPlaced, like, nl, nextBox, kBoxCells, &boxDrops);
    for (int k = 0; k < kBoxCells; ++k)
    {
        g_boxPlaced[k] = nextBox[k];
        if (g_boxCells != 0 && g_boxCells->cell[k] != nextBox[k]) g_boxCells->cell[k] = (void*)nextBox[k];
    }
}
/* a list changed: freed factions leave at once, the classes are judged again at the next tick */
void KitListChanged() { KitBuild(false); g_kitDirty = true; }

/* ---- T-1122 (owner 1499): A RAID COUNTS THE BASE OWNER'S TEAMMATES AS THE OWNER'S OWN -----------------------------------------------
   Three engine tests on a raid's road look for characters of the town owner's faction through that faction's find-near (vtable slot
   0, row Faction_findNear, 1.0.65 0x6BA4D0 / 1.0.68 0x6BA820: void(faction, list, centre, radius, flag) - it walks THAT faction's
   own squads (+0x210 count, +0x218 array, 0x6B9C80 per squad) and appends what it finds to the list; decomp_6ba4d0). Each makes the
   list itself, calls the search with radius 2500 (the float 0x16ADF20) and frees the list (Read, build/decomp_*.txt for 1.0.65):
   1 announce - the announcement task's update (0x355710) starts the talk only when its owner test (row
     TaskMakeAnnouncement_ownerNear, 0x354930 / 0x354990) answers 'count (+8) != 0'; the centre is the speaker's spot (vt+0x38)
     (decomp_354930; Confirmed T2071: with only the owner's teammate at the base the test found 0 and the raid waited);
   2 assaultStart - Package_PassingByTownAssault (vtable 1.0.65 0x16ADCB8, RTTI .?AVPackage_PassingByTownAssault@@) slot 12 (row
     PassingByTownAssault_canStart, 0x290410 / 0x290450): for a town whose faction has a PlayerInterface (+0x250 != 0 - so only on the
     game whose player owns the town; another player's stand-in town returns 0 before the search), not allied to the raiders, and two
     more engine tests, it answers 1 only when the search around the town's spot (vt+0x40, flag 0) finds someone (decomp_290410);
   3 assaultTargets - the same package's slot 6 (row PassingByTownAssault_fillTargets, 0x290080 / 0x2900C0): the raiders' target
     list (+0xD8) is filled with every character the search around the town's spot finds (decomp_290080).
   A teammate is another faction, so none of the three counted one. THE FIX (owner 1499: a teammate imitates being in the same
   faction, with its benefits and its negatives): each of the three is hooked and marks this thread with its site while the engine's
   own runs (a thread slot, as the T-1150 storage search's mark above); the find-near is hooked and, only for the marked site's own
   call (its return address inside that site's function) and only once per mark, repeats the same search (the same list, centre,
   radius and flag) for each other faction whose player shares a team with the town owner's player: for the two yes / no tests only
   when the engine found nobody, stopping at the first that finds someone; for the target list always, every teammate's
   (teamstub::RaidNearWiden / RaidNearStopAtFirst). The candidates: this game's own player faction and every other player's faction
   the kit table holds (stand-ins and the coop-p<n> records a save carries); a faction's player is its slot (StandInSlotAnyPod; this
   game's own faction - the one with a PlayerInterface - is MySlotForWire), the team rule is teamstub::RaidNearSameTeam (team.cpp
   TeamSameAnyThread's rule) on the any-thread team index. A town of an NPC faction (no player's slot), or an owner in no team, adds
   nothing; outside a mark the find-near is the engine's as is. What is added goes into the site's own list, used as the engine uses
   it (a count, or the targets) and freed by the engine. ANY THREAD (the sites run where the engine runs the AI); the kit table and
   the own-faction pointer are read as the kit's other readers read them (written on the main thread, emptied while engine writes
   are blocked). Each call the rule changed is recorded; the first kRaidNearRecs a session for each site are printed on the main
   thread as [RAIDCAMP] lines, then only counted. Hooked once at InstallPolicy. */
unsigned long long kRaidFindNearRva = 0;      static AddrReg kRaidFindNearRva_reg("Faction_findNear", &kRaidFindNearRva);                         /* Steam_1.0.65 0x6BA4D0 */
unsigned long long kRaidOwnerNearRva = 0;     static AddrReg kRaidOwnerNearRva_reg("TaskMakeAnnouncement_ownerNear", &kRaidOwnerNearRva);        /* Steam_1.0.65 0x354930 */
unsigned long long kRaidAssaultStartRva = 0;  static AddrReg kRaidAssaultStartRva_reg("PassingByTownAssault_canStart", &kRaidAssaultStartRva);   /* Steam_1.0.65 0x290410 */
unsigned long long kRaidAssaultTargetsRva = 0; static AddrReg kRaidAssaultTargetsRva_reg("PassingByTownAssault_fillTargets", &kRaidAssaultTargetsRva);   /* Steam_1.0.65 0x290080 */
/* each site's function length (tools/gen_table_1068.py: the whole function, the same bytes on 1.0.65 and 1.0.68): its find-near
   call's return address lies inside it */
const unsigned long long kRaidSiteLen[4] = { 0, 399, 450, 470 };
typedef bool (*RaidOwnerNearFn)(void* task, void* obj, void* speaker, unsigned long long a4);
typedef unsigned long long (*RaidPackageFn)(void* package, unsigned long long a2, unsigned long long a3, unsigned long long a4);
typedef void (*RaidFindNearFn)(void* faction, void* list, void* centre, float radius, unsigned char flag);
typedef void (*RaidGetPosFn)(void*, float*);
RaidFindNearFn orig_RaidFindNear = 0;
RaidOwnerNearFn orig_RaidOwnerNear = 0;
RaidPackageFn orig_RaidAssaultStart = 0;
RaidPackageFn orig_RaidAssaultTargets = 0;
DWORD g_raidNearTls = TLS_OUT_OF_INDEXES;
uintptr_t g_raidSiteAt[4] = { 0, 0, 0, 0 };   /* each site's function start in this process (InstallPolicy) */
int g_raidNearHooked[4] = { 0, 0, 0, 0 };     /* [0] the find-near, [site] that site: 1 hooked */
const char* g_raidNearWhy = "not tried";
volatile LONGLONG g_raidNearTests[4] = { 0, 0, 0, 0 }, g_raidNearEngine[4] = { 0, 0, 0, 0 }, g_raidNearTeamFound[4] = { 0, 0, 0, 0 }, g_raidNearTeamNone[4] = { 0, 0, 0, 0 };
volatile LONGLONG g_raidNearFaults = 0, g_raidNearOutside = 0;
const int kRaidNearRecs = 8;   /* per site */
struct RaidNearRec { volatile LONG ready; int ownerSlot, foundSlot, own, before, added, posRead; void* owner; void* found; float c[3]; float radius, dist; };
RaidNearRec g_raidNearRec[4][kRaidNearRecs];
volatile LONG g_raidNearClaimed[4] = { 0, 0, 0, 0 };
int g_raidNearPrinted[4] = { 0, 0, 0, 0 };   /* MAIN THREAD */

/* the find-near list's count (+8; each site reads this count). 1 read, 0 faulted. */
int RaidListCountPod(const void* list, int* n)
{
    __try { *n = *(const int*)((const char*)list + 0x08); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the centre the search was given (the speaker's spot, or the town's), and entry `at`'s position (the list's data +0x10; RootObject
   vt+0x40 getPosition, as BuildingPosPod reads a building's - Inferred for the characters the list holds). 1 both read, 0 not. */
int RaidNearPosPod(const void* centre, const void* list, int at, float* c, float* pos)
{
    __try
    {
        const float* v = (const float*)centre; c[0] = v[0]; c[1] = v[1]; c[2] = v[2];
        void* const* data = *(void* const* const*)((const char*)list + 0x10);
        void* o = data[at];
        if (!Plaus(o)) return 0;
        void** vt = *(void***)o;
        float p[3] = { 0, 0, 0 };
        ((RaidGetPosFn)vt[8])(o, p);
        pos[0] = p[0]; pos[1] = p[1]; pos[2] = p[2];
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* ANY THREAD: the engine's search for one candidate faction, fault-guarded. The candidate comes from the kit table, which the main
   thread rewrites (KitBuild) while this runs on the AI thread, so the faction may have been freed between the read and the call.
   POD arguments only (no C++ objects here: __try). 1 searched, 0 faulted. */
int RaidFindNearPod(void* faction, void* list, void* centre, float radius, unsigned char flag)
{
    __try { orig_RaidFindNear(faction, list, centre, radius, flag); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* ANY THREAD: one call a teammate changed - kept for the main thread's line (the first kRaidNearRecs a session for each site) */
void RaidNearRecord(int site, void* owner, int ownerSlot, void* found, int foundSlot, int own, int before, int added, const void* centre, const void* list, int firstAt, float radius)
{
    if (site < 1 || site > teamstub::kRaidSites) return;
    const LONG i = ::InterlockedIncrement(&g_raidNearClaimed[site]) - 1;
    if (i < 0 || i >= kRaidNearRecs) return;
    RaidNearRec& r = g_raidNearRec[site][i];
    r.owner = owner; r.ownerSlot = ownerSlot; r.found = found; r.foundSlot = foundSlot; r.own = own; r.before = before; r.added = added; r.radius = radius;
    r.c[0] = r.c[1] = r.c[2] = 0.0f; r.dist = -1.0f;
    float pos[3] = { 0, 0, 0 };
    r.posRead = RaidNearPosPod(centre, list, firstAt, r.c, pos);
    if (r.posRead == 1)
    {
        const float dx = pos[0] - r.c[0], dy = pos[1] - r.c[1], dz = pos[2] - r.c[2];
        r.dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    ::InterlockedExchange(&r.ready, 1);
}
/* ANY THREAD: the same search for each faction of a player who shares the town owner player's team (the yes / no sites: until one
   finds someone; the target list: every one). `before` = what the engine's own search left in the list. */
void RaidNearTeam(int site, void* owner, void* list, void* centre, float radius, unsigned char flag, int before)
{
    const int me = coop::MySlotForWire();
    void* pi = 0;
    const int piRead = IsPlayerFieldPod(owner, &pi);
    if (piRead == -1) { ::InterlockedIncrement64(&g_raidNearFaults); return; }
    const int ownerSlot = (piRead == 1 && pi != 0) ? me : StandInSlotAnyPod(owner);
    const unsigned ownerTeam = coop::TeamNoOfSlotAnyThread(ownerSlot);
    if (ownerSlot < 0 || ownerTeam == 0) return;   /* an NPC faction's town, or an owner in no team: the engine's answer */
    const int kCand = kKitCap + 1;
    void* cand[kCand]; int slot[kCand]; unsigned team[kCand]; int own[kCand];
    int n = 0;
    void* const mine = g_kitMineAny;
    if (Plaus(mine) && mine != owner) { cand[n] = mine; slot[n] = me; team[n] = coop::TeamNoOfSlotAnyThread(me); own[n] = 1; ++n; }
    const int kn = (int)g_kitN;
    for (int k = 0; k < kn && k < kKitCap && n < kCand; ++k)
    {
        void* const f = g_kitFac[k];
        if (!Plaus(f) || f == owner || f == mine) continue;
        cand[n] = f; slot[n] = StandInSlotAnyPod(f); team[n] = coop::TeamNoOfSlotAnyThread(slot[n]); own[n] = 0; ++n;
    }
    int pick[kCand];
    const int np = teamstub::RaidNearPick(ownerSlot, ownerTeam, slot, team, n, pick, kCand);
    int total = before, firstK = -1, firstAt = before, faulted = 0;
    for (int i = 0; i < np; ++i)
    {
        const int k = pick[i];
        /* a fault stops the repeats for this call; what the list holds stays as the engine's site sees it */
        if (RaidFindNearPod(cand[k], list, centre, radius, flag) != 1) { ::InterlockedIncrement64(&g_raidNearFaults); faulted = 1; break; }
        int got = 0;
        if (RaidListCountPod(list, &got) != 1)
        {
            ::InterlockedIncrement64(&g_raidNearFaults);
            if (firstK >= 0) ::InterlockedIncrement64(&g_raidNearTeamFound[site]);   /* an earlier teammate's search already added */
            return;
        }
        if (got > total)
        {
            if (firstK < 0) { firstK = k; firstAt = total; }
            total = got;
            if (teamstub::RaidNearStopAtFirst(site) != 0) break;
        }
    }
    if (firstK < 0) { if (faulted == 0) ::InterlockedIncrement64(&g_raidNearTeamNone[site]); return; }
    ::InterlockedIncrement64(&g_raidNearTeamFound[site]);
    RaidNearRecord(site, owner, ownerSlot, cand[firstK], slot[firstK], own[firstK], before, total - before, centre, list, firstAt, radius);
}
/* ---- A TALK'S VISIT OR ATTACK COMES TO THE PLAYER WHO TALKED, WHOSE GAME EVER RUNS THE SPEAKER (src/common/talkvisit.h: the engine's
   block, its bytes, the rules) ----------------------------------------------------------------------------------------------------
   A dialogue line that starts a campaign asks for the nearest outpost of the talker's faction only when that faction is this game's own
   player's; for another player's stand-in the start was skipped. Two places of Dialogue::_doActions (1.0.65 0x67FAD0) are changed, both
   or neither, once at InstallPolicy:
     THE TEST (row TalkVisitOwnerTest) - the sight stub with the foliage stub's cells: every other player's faction on this game,
       written by PolicyStandInFactions. A faction keeps its cell while it stays and each cell is one aligned write, so a thread that
       reads them meanwhile never misses a player who was there; the world's teardown empties them. The teammates are looked for in the
       same cells.
     THE CALL (its return: row TalkVisitTownCallRet) of the nearest-town search (row TownListNearestOfFaction) - TalkVisitTown below,
       which asks talkvisit::Choose. Whether the player of a cell is in the world now is a number beside the cell (g_visitHere), written
       once a second on the main thread from the world server's list of players: the list itself is the main thread's alone.
   Lines run on the main thread and on the AI's: nothing here logs, allocates or locks. The search only compares the faction's address
   with each town's, so a faction that is being freed is never read by it. The first talkvisit::kSayCap asks are kept as plain values, the
   town by its handle's words, and logged by TalkVisitLook. */
unsigned long long kVisitTestRva = 0;    static AddrReg kVisitTestRva_reg("TalkVisitOwnerTest", &kVisitTestRva);          /* Steam_1.0.65 0x680A3B - a patch site, not a function */
unsigned long long kVisitCallRetRva = 0; static AddrReg kVisitCallRetRva_reg("TalkVisitTownCallRet", &kVisitCallRetRva);   /* Steam_1.0.65 0x680A7B - ret (the call at 0x680A76, a patch site) */
unsigned long long kVisitNearestRva = 0; static AddrReg kVisitNearestRva_reg("TownListNearestOfFaction", &kVisitNearestRva, coop::kAddrUseCallOnly);   /* Steam_1.0.65 0x926CE0 (town list, spot, faction, a town left out) */
typedef void* (*VisitNearestFn)(void* towns, const float* spot, void* faction, void* except);
VisitNearestFn g_visitOrig = 0;       /* the call's own target, read from the site */
FoliageCells* g_visitCells = 0;
volatile LONG g_visitHere[kFoliageCells];   /* cell k's player: 0 = known not to be in the world now, 1 = in it or not known */
DWORD g_visitHereAt = 0;              /* MAIN THREAD; 0 = write them at the next look */
int g_visitOn = 0;                    /* 1 = both places are changed */
const char* g_visitWhy = "not tried";
volatile LONG64 g_visitAsks = 0, g_visitOwn = 0, g_visitMate = 0, g_visitNone = 0, g_visitFaults = 0;
struct VisitRec { volatile LONG ready; int slot, from; int words[5]; };
VisitRec g_visitRec[talkvisit::kSayCap];
volatile LONG g_visitClaimed = 0;
int g_visitPrinted = 0;               /* MAIN THREAD */
const size_t kVisitTownWords = 0x60;  /* a town's handle (+0x58) after its class pointer: the five words the engine copies into a waiting campaign (decomp_9c8540) */
const size_t kVisitTownPos = 0x48;    /* the town's spot as the search reads it: x, y, z */

/* the engine's search for one faction (talkvisit::FindFn) */
struct VisitAsk { void* towns; const float* spot; void* except; };
void* VisitFind(void* ctx, void* faction, const float** at)
{
    const VisitAsk* const a = (const VisitAsk*)ctx;
    void* const t = g_visitOrig(a->towns, a->spot, faction, a->except);
    *at = t != 0 ? (const float*)((const char*)t + kVisitTownPos) : 0;
    return t;
}
/* talkvisit::Choose under a guard: 1 = asked, 0 = a fault (*town 0). No C++ object */
int VisitChoosePod(VisitAsk* a, void* faction, int slot, unsigned team, const talkvisit::Cand* c, int n, void** town, int* from)
{
    __try { *town = talkvisit::Choose(faction, slot, team, c, n, a->spot, &VisitFind, a, from); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *town = 0; *from = talkvisit::kNone; return 0; }
}
/* every player a town can be asked for: this game's own, and the player of each cell. ANY THREAD: a faction is only compared, or read
   under a guard for the slot its record names */
int VisitCands(talkvisit::Cand* out)
{
    int n = 0;
    void* const mine = g_kitMineAny;
    if (Plaus(mine)) { const int me = coop::MySlotForWire(); out[n].faction = mine; out[n].slot = me; out[n].team = coop::TeamNoOfSlotAnyThread(me); out[n].here = 1; ++n; }
    for (int k = 0; g_visitCells != 0 && k < kFoliageCells; ++k)
    {
        void* const f = g_visitCells->cell[k];
        if (!Plaus(f)) continue;
        const int s = StandInSlotAnyPod(f);
        out[n].faction = f; out[n].slot = s; out[n].team = coop::TeamNoOfSlotAnyThread(s); out[n].here = g_visitHere[k] != 0 ? 1 : 0; ++n;
    }
    return n;
}
/* ANY THREAD, in the engine's place: the town a talk's visit or attack goes to, 0 none (nothing starts) */
void* TalkVisitTown(void* towns, const float* spot, void* faction, void* except)
{
    ::InterlockedIncrement64(&g_visitAsks);
    void* pi = 0;
    const int own = (IsPlayerFieldPod(faction, &pi) == 1 && pi != 0) ? 1 : 0;
    const int slot = own != 0 ? coop::MySlotForWire() : StandInSlotAnyPod(faction);
    talkvisit::Cand c[kFoliageCells + 1];
    const int n = VisitCands(c);
    VisitAsk a; a.towns = towns; a.spot = spot; a.except = except;
    void* town = 0; int from = talkvisit::kNone;
    if (VisitChoosePod(&a, faction, slot, coop::TeamNoOfSlotAnyThread(slot), c, n, &town, &from) != 1) ::InterlockedIncrement64(&g_visitFaults);
    ::InterlockedIncrement64(from == talkvisit::kOwn ? &g_visitOwn : from == talkvisit::kTeammate ? &g_visitMate : &g_visitNone);
    if (g_visitClaimed < talkvisit::kSayCap)
    {
        const LONG i = ::InterlockedIncrement(&g_visitClaimed) - 1;
        if (i < talkvisit::kSayCap)
        {
            VisitRec& r = g_visitRec[i];
            r.slot = slot; r.from = from;
            if (town == 0 || BoxReadPod((const char*)town + kVisitTownWords, (unsigned char*)r.words, sizeof r.words) == 0) std::memset(r.words, 0, sizeof r.words);
            ::InterlockedExchange(&r.ready, 1);
        }
    }
    return town;
}
/* MAIN THREAD (PolicyKitTick): who is in the world now, and the lines of the asks kept since the last look */
void TalkVisitLook()
{
    const DWORD t = ::GetTickCount();
    if (g_visitCells != 0 && (g_visitHereAt == 0 || (DWORD)(t - g_visitHereAt) >= 1000u))
    {
        g_visitHereAt = t != 0 ? t : 1;
        for (int k = 0; k < kFoliageCells; ++k)
        {
            void* const f = g_visitCells->cell[k];
            const int s = f != 0 ? StandInSlotAnyPod(f) : -1;
            const LONG here = (s >= 0 && coop::StoreRosterSlotInWorld(s) == 0) ? 0 : 1;   /* -1, no list on this link: not known */
            if (g_visitHere[k] != here) g_visitHere[k] = here;
        }
    }
    while (g_visitPrinted < talkvisit::kSayCap && g_visitRec[g_visitPrinted].ready != 0)
    {
        const VisitRec& r = g_visitRec[g_visitPrinted];
        ++g_visitPrinted;
        DebugLog(talkvisit::Line(r.slot, r.from, r.from != talkvisit::kNone ? coop::TownGenKeyOfWords(r.words) : std::string(), g_visitPrinted));
    }
}
std::string TalkVisitReportPart()
{
    return " talkVisit[on,cellPasses,asks,own,teammate,none,faults]=" + PN((long long)g_visitOn) + "," + PN(g_visitCells != 0 ? (long long)g_visitCells->hits : 0)
         + "," + PN((long long)g_visitAsks) + "," + PN((long long)g_visitOwn) + "," + PN((long long)g_visitMate) + "," + PN((long long)g_visitNone) + "," + PN((long long)g_visitFaults);
}
/* the four bytes after a call's E8 written; 1 done */
int VisitCallAim(uintptr_t call, int rel)
{
    DWORD was = 0, ignored = 0;
    if (!::VirtualProtect((void*)(call + 1), 4, PAGE_EXECUTE_READWRITE, &was)) return 0;
    std::memcpy((void*)(call + 1), &rel, 4);
    ::VirtualProtect((void*)(call + 1), 4, was, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)call, 5);
    return 1;
}
/* once, at InstallPolicy. Every byte from the test to the call must be the engine's and the call must lead to the row's search, else
   nothing is written; the call is changed first, and put back when the test cannot be */
int TalkVisitInstall()
{
    if (kVisitTestRva == 0 || kVisitCallRetRva == 0 || kVisitNearestRva == 0) { g_visitWhy = "no address row"; return 0; }
    if (talkvisit::RowsBelongTogether(kVisitTestRva, kVisitCallRetRva) == 0) { g_visitWhy = "the two address rows do not name one place"; return 0; }
    const uintptr_t test = g_base + (uintptr_t)kVisitTestRva, call = test + (uintptr_t)talkvisit::kCallOff;
    unsigned char now[talkvisit::kBlockLen], th[5];
    if (!BoxReadPod((const void*)test, now, (size_t)talkvisit::kBlockLen)) { g_visitWhy = "the site could not be read"; return 0; }
    if (talkvisit::BlockIsOurs(now) != 1) { g_visitWhy = "the bytes at the site are not the expected ones (another mod?)"; return 0; }
    int wasRel = 0;
    std::memcpy(&wasRel, now + talkvisit::kCallOff + 1, 4);
    const uintptr_t target = call + 5 + (intptr_t)wasRel;
    uintptr_t body = target;
    if (!BoxReadPod((const void*)target, th, 5)) { g_visitWhy = "the call's target could not be read"; return 0; }
    if (target != g_base + (uintptr_t)kVisitNearestRva && th[0] == 0xE9) { int r2 = 0; std::memcpy(&r2, th + 1, 4); body = target + 5 + (intptr_t)r2; }   /* through the engine's own jump table */
    if (body != g_base + (uintptr_t)kVisitNearestRva) { g_visitWhy = "the call does not lead to the nearest-town search (another mod?)"; return 0; }
    unsigned char* page = (unsigned char*)BoxAllocNear(call);
    if (page == 0) { g_visitWhy = "no page for the jump within reach of the call"; return 0; }
    const long long rel = (long long)((intptr_t)page - (intptr_t)(call + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(page, 0, MEM_RELEASE); g_visitWhy = "the jump page is out of reach"; return 0; }
    const unsigned long long to = (unsigned long long)(uintptr_t)&TalkVisitTown;
    page[0] = 0xFF; page[1] = 0x25; page[2] = page[3] = page[4] = page[5] = 0x00;   /* jmp [rip] -> the address after it */
    std::memcpy(page + 6, &to, 8);
    DWORD was = 0;
    if (!::VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &was)) { ::VirtualFree(page, 0, MEM_RELEASE); g_visitWhy = "the jump page could not be made execute-read"; return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), page, 14);
    g_visitOrig = (VisitNearestFn)target;   /* before the call is changed */
    if (VisitCallAim(call, (int)rel) == 0) { ::VirtualFree(page, 0, MEM_RELEASE); g_visitWhy = "VirtualProtect refused the call"; return 0; }
    if (KitStubPatch(test, talkvisit::kBlockOrig, g_visitCells, g_visitWhy) == 0) { VisitCallAim(call, wasRel); return 0; }   /* the page stays: the call may not have been put back */
    g_visitOn = 1;
    return 1;
}
/* ---- T-1497 (owner rule 1579 a; H-T1497-ownerlogin, F2206 / F2207 design B): A WAITING RAID STARTS WHEN A TEAM PLAYER'S CAMERA IS NEAR
   The announcement update (row TaskMakeAnnouncement_update, 1.0.65 0x355710 / 1.0.68 0x355770) asks this game's camera point (row
   GameWorld_cameraCenter, 0x785450 / 0x785F90: GameWorld+0x580 the PlayerInterface, 0x7F1DC0 its camera's centre node) and starts the
   talk only when `Ogre::Vector3::distance(speaker, point) <= 2500` (decomp_355710:89-92) AND the owner test 0x354930 answers yes
   (:94). The holding game's own camera is far from an absent player's base, so the owner logging in never started a waiting raid
   (F2206). THE FIX (teamstub::RaidCam*): the update is hooked and marks this thread with a context (a second thread slot); the camera
   read is hooked and acts only under that mark and only for the update's own call (its return address inside the update's 685 bytes),
   once per mark. When this game's own point passes, nothing changes. When it fails and a FRESH camera of another game (spawn.cpp
   FightDetailCamsAnyThread, the T-1481 CAM_VIEW cameras) has its estimated point within 2500 by the same comparison, the read answers
   the speaker's own position (so the engine's comparison passes) and keeps those cameras' slots; inside the owner test the find-near
   (marked 'announce', T-1122 above) names the base owner's faction, and teamstub::RaidCamTeamPick keeps the answer only when one of
   those cameras is the owner's or a teammate's; otherwise - an NPC town, an owner in no team, a non-team player's camera, or an owner
   test that answered without asking the find-near - the owner test answers no, as the engine's own camera test would have. ANY
   THREAD (the AI worker). A team camera that started the talk (the task's +0x78 set, decomp_355710:101) is recorded; the first
   kRaidNearRecs a session are printed on the main thread as [RAIDCAMP] lines, then only counted (the REPORT's raidTeamCam). */
unsigned long long kRaidAnnounceRva = 0;   static AddrReg kRaidAnnounceRva_reg("TaskMakeAnnouncement_update", &kRaidAnnounceRva);   /* Steam_1.0.65 0x355710 */
unsigned long long kRaidCamPointRva = 0;   static AddrReg kRaidCamPointRva_reg("GameWorld_cameraCenter", &kRaidCamPointRva);        /* Steam_1.0.65 0x785450 */
const unsigned long long kRaidAnnounceLen = 685;   /* the update's whole function, the same 685 bytes on 1.0.65 and 1.0.68 (capstone); its camera read returns at +0x213 */
const size_t kRaidTaskStartedOff = 0x78;           /* the task's 'talk started' byte (decomp_355710:101) */
typedef void (*RaidAnnounceFn)(void* task, void* speaker);
typedef float* (*RaidCamPointFn)(void* gameWorld, float* out);
typedef float* (*RaidSpeakerPosFn)(void* obj, float* out);   /* vt+0x38: the speaker's spot, as the update reads it (decomp_355710:90) */
RaidAnnounceFn orig_RaidAnnounce = 0;
RaidCamPointFn orig_RaidCamPoint = 0;
DWORD g_raidCamTls = TLS_OUT_OF_INDEXES;
uintptr_t g_raidAnnounceAt = 0;
int g_raidCamHooked = 0;   /* 1 both hooked, -1 an AddHook failed, -2 no row, -3 the T-1122 owner test is not hooked, -4 no thread slot */
volatile LONGLONG g_raidCamTests = 0, g_raidCamOwn = 0, g_raidCamNear = 0, g_raidCamNotTeam = 0, g_raidCamTeam = 0, g_raidCamStarted = 0, g_raidCamFaults = 0;
struct RaidCamCtx
{
    void* task; void* speaker; int asked, nearN, decided, pick, ownerYes, ownerSlot; void* owner; float sp[3];
    int slot[teamstub::kRaidCamMax]; unsigned team[teamstub::kRaidCamMax]; float dist[teamstub::kRaidCamMax];
};
struct RaidCamRec { volatile LONG ready; int slot, ownerSlot; float dist; float sp[3]; void* speaker; char owner[64]; };
RaidCamRec g_raidCamRec[kRaidNearRecs];
volatile LONG g_raidCamClaimed = 0;
int g_raidCamPrinted = 0;   /* MAIN THREAD */

/* the speaker's spot (vt+0x38), guarded. 1 read, 0 faulted. */
int RaidSpeakerPosPod(void* speaker, float* p)
{
    __try
    {
        if (!Plaus(speaker)) return 0;
        float o[3] = { 0, 0, 0 };
        const float* q = ((RaidSpeakerPosFn)((*(void***)speaker)[7]))(speaker, o);
        if (q == 0) return 0;
        p[0] = q[0]; p[1] = q[1]; p[2] = q[2];
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the task's 'talk started' byte, guarded: 1 set, 0 clear, -1 faulted */
int RaidTaskStartedPod(const void* task)
{
    __try { return *((const unsigned char*)task + kRaidTaskStartedOff) != 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* ANY THREAD, the update's own camera read under its mark: step 1 (teamstub::RaidCamNear). `q` is the engine's own result (the
   update's stack vector); written only when this game's point fails and another game's fresh camera is near. */
void RaidCamStep1(RaidCamCtx* c, float* q)
{
    ::InterlockedIncrement64(&g_raidCamTests);
    if (q == 0 || RaidSpeakerPosPod(c->speaker, c->sp) != 1) { ::InterlockedIncrement64(&g_raidCamFaults); return; }
    const float own[3] = { q[0], q[1], q[2] };
    if (teamstub::RaidCamPasses(teamstub::RaidCamDist(c->sp, own)) != 0) { ::InterlockedIncrement64(&g_raidCamOwn); return; }
    int slot[teamstub::kRaidCamMax]; float eye[3 * teamstub::kRaidCamMax], fwd[3 * teamstub::kRaidCamMax]; unsigned long at[teamstub::kRaidCamMax];
    const int n = coop::FightDetailCamsAnyThread(slot, eye, fwd, at, teamstub::kRaidCamMax);
    int in[teamstub::kRaidCamMax]; float dist[teamstub::kRaidCamMax];
    const int m = teamstub::RaidCamNear(c->sp, eye, fwd, at, n, (unsigned long)::GetTickCount(), in, dist, teamstub::kRaidCamMax);
    if (m <= 0) return;
    for (int i = 0; i < m; ++i) { c->slot[i] = slot[in[i]]; c->team[i] = coop::TeamNoOfSlotAnyThread(slot[in[i]]); c->dist[i] = dist[i]; }
    c->nearN = m;
    q[0] = c->sp[0]; q[1] = c->sp[1]; q[2] = c->sp[2];   /* the engine's comparison passes; the owner test decides whether it stands */
    ::InterlockedIncrement64(&g_raidCamNear);
}
/* ANY THREAD, inside the owner test (the find-near's 'announce' call): step 2 - is a near camera the owner's or a teammate's? */
void RaidCamStep2(void* owner)
{
    if (g_raidCamTls == TLS_OUT_OF_INDEXES) return;
    RaidCamCtx* const c = (RaidCamCtx*)::TlsGetValue(g_raidCamTls);
    if (c == 0 || c->nearN <= 0 || c->decided != 0) return;
    c->decided = 1;
    c->owner = owner;
    void* pi = 0;
    const int piRead = IsPlayerFieldPod(owner, &pi);
    if (piRead == -1) { ::InterlockedIncrement64(&g_raidCamFaults); return; }
    c->ownerSlot = (piRead == 1 && pi != 0) ? coop::MySlotForWire() : StandInSlotAnyPod(owner);
    c->pick = teamstub::RaidCamTeamPick(c->ownerSlot, coop::TeamNoOfSlotAnyThread(c->ownerSlot), c->slot, c->team, c->nearN);
}
/* ANY THREAD: the owner test's answer under a near-camera mark - kept only for a team camera */
bool RaidCamOwnerAnswer(void* task, bool ans)
{
    if (g_raidCamTls == TLS_OUT_OF_INDEXES) return ans;
    RaidCamCtx* const c = (RaidCamCtx*)::TlsGetValue(g_raidCamTls);
    if (c == 0 || c->nearN <= 0 || c->task != task) return ans;
    if (c->pick < 0) { ::InterlockedIncrement64(&g_raidCamNotTeam); return false; }   /* the engine's own camera test said no: it stands */
    ::InterlockedIncrement64(&g_raidCamTeam);
    c->ownerYes = ans ? 1 : 0;
    return ans;
}
/* ANY THREAD: the announcement a team camera started - kept for the main thread's line (the first kRaidNearRecs a session) */
void RaidCamRecord(const RaidCamCtx* c)
{
    const LONG i = ::InterlockedIncrement(&g_raidCamClaimed) - 1;
    if (i < 0 || i >= kRaidNearRecs) return;
    RaidCamRec& r = g_raidCamRec[i];
    r.slot = c->slot[c->pick]; r.dist = c->dist[c->pick]; r.ownerSlot = c->ownerSlot; r.speaker = c->speaker;
    r.sp[0] = c->sp[0]; r.sp[1] = c->sp[1]; r.sp[2] = c->sp[2];
    r.owner[0] = 0;
    if (c->owner != 0) ShopFacNamePod(c->owner, r.owner, (int)sizeof r.owner);
    ::InterlockedExchange(&r.ready, 1);
}
/* ANY THREAD: the announcement update, its thread marked with this call's context; a team camera's start recorded */
void detour_RaidAnnounce(void* task, void* speaker)
{
    RaidCamCtx c;
    std::memset(&c, 0, sizeof c);
    c.task = task; c.speaker = speaker; c.pick = -1; c.ownerSlot = -1;
    LPVOID prev = ::TlsGetValue(g_raidCamTls);
    ::TlsSetValue(g_raidCamTls, (LPVOID)&c);
    __try { orig_RaidAnnounce(task, speaker); }
    __finally { ::TlsSetValue(g_raidCamTls, prev); }
    if (c.nearN > 0 && c.pick >= 0 && c.ownerYes != 0 && RaidTaskStartedPod(task) == 1)
    {
        ::InterlockedIncrement64(&g_raidCamStarted);
        RaidCamRecord(&c);
    }
}
/* ANY THREAD: the camera point read - the engine's own; for the update's own call under its mark (once), step 1 */
float* detour_RaidCamPoint(void* gameWorld, float* out)
{
    float* const q = orig_RaidCamPoint(gameWorld, out);
    if (g_raidCamTls == TLS_OUT_OF_INDEXES) return q;
    RaidCamCtx* const c = (RaidCamCtx*)::TlsGetValue(g_raidCamTls);
    if (c == 0 || c->asked != 0) return q;
    const unsigned long long ret = (unsigned long long)(uintptr_t)_ReturnAddress();
    if (teamstub::RaidNearCallInside(ret, (unsigned long long)g_raidAnnounceAt, kRaidAnnounceLen) == 0) return q;
    c->asked = 1;
    RaidCamStep1(c, q);
    return q;
}
/* ANY THREAD: the three sites - the engine's own, with this thread marked with the site for its length */
bool detour_RaidOwnerNear(void* task, void* obj, void* speaker, unsigned long long a4)
{
    ::InterlockedIncrement64(&g_raidNearTests[teamstub::kRaidSiteAnnounce]);
    LPVOID prev = ::TlsGetValue(g_raidNearTls);
    ::TlsSetValue(g_raidNearTls, (LPVOID)(uintptr_t)teamstub::kRaidSiteAnnounce);
    bool ans = false;
    __try { ans = orig_RaidOwnerNear(task, obj, speaker, a4); }
    __finally { ::TlsSetValue(g_raidNearTls, prev); }
    return RaidCamOwnerAnswer(task, ans);   /* T-1497: under a near-camera mark, kept only for a team camera */
}
unsigned long long detour_RaidAssaultStart(void* package, unsigned long long a2, unsigned long long a3, unsigned long long a4)
{
    ::InterlockedIncrement64(&g_raidNearTests[teamstub::kRaidSiteAssaultStart]);
    LPVOID prev = ::TlsGetValue(g_raidNearTls);
    ::TlsSetValue(g_raidNearTls, (LPVOID)(uintptr_t)teamstub::kRaidSiteAssaultStart);
    unsigned long long ans = 0;
    __try { ans = orig_RaidAssaultStart(package, a2, a3, a4); }
    __finally { ::TlsSetValue(g_raidNearTls, prev); }
    return ans;
}
unsigned long long detour_RaidAssaultTargets(void* package, unsigned long long a2, unsigned long long a3, unsigned long long a4)
{
    ::InterlockedIncrement64(&g_raidNearTests[teamstub::kRaidSiteAssaultTargets]);
    LPVOID prev = ::TlsGetValue(g_raidNearTls);
    ::TlsSetValue(g_raidNearTls, (LPVOID)(uintptr_t)teamstub::kRaidSiteAssaultTargets);
    unsigned long long ans = 0;
    __try { ans = orig_RaidAssaultTargets(package, a2, a3, a4); }
    __finally { ::TlsSetValue(g_raidNearTls, prev); }
    return ans;
}
/* ANY THREAD: the engine's search first; for a marked site's own call (once per mark), the teammates' as that site needs */
void detour_RaidFindNear(void* faction, void* list, void* centre, float radius, unsigned char flag)
{
    orig_RaidFindNear(faction, list, centre, radius, flag);
    if (g_raidNearTls == TLS_OUT_OF_INDEXES) return;
    const int site = (int)(uintptr_t)::TlsGetValue(g_raidNearTls);
    if (site < 1 || site > teamstub::kRaidSites) return;
    const unsigned long long ret = (unsigned long long)(uintptr_t)_ReturnAddress();
    if (teamstub::RaidNearCallInside(ret, (unsigned long long)g_raidSiteAt[site], kRaidSiteLen[site]) == 0) { ::InterlockedIncrement64(&g_raidNearOutside); return; }
    ::TlsSetValue(g_raidNearTls, (LPVOID)0);   /* the site's one search; the site's __finally puts the mark back as it was */
    if (site == teamstub::kRaidSiteAnnounce) RaidCamStep2(faction);   /* T-1497: whose team a near camera must be on */
    int n = 0;
    if (list == 0 || RaidListCountPod(list, &n) != 1) { ::InterlockedIncrement64(&g_raidNearFaults); return; }
    if (teamstub::RaidNearWiden(site, n != 0 ? 1 : 0) == 0) { ::InterlockedIncrement64(&g_raidNearEngine[site]); return; }
    RaidNearTeam(site, faction, list, centre, radius, flag, n);
}
std::string RaidNearF(float v) { char b[32]; _snprintf(b, 31, "%.0f", v); b[31] = 0; return b; }
std::string RaidNearWho(int slot)
{
    const std::string nm = coop::TeamPlayerName(slot);
    return "slot " + PN((long long)slot) + (nm.empty() ? std::string() : " '" + nm + "'");
}
/* the REPORT's per-site figures: name:hooked,tests,engineFound,teamFound,teamNone */
std::string RaidNearSiteText(int site)
{
    return std::string(teamstub::RaidSiteName(site)) + ":" + PN((long long)g_raidNearHooked[site]) + "," + PN((long long)g_raidNearTests[site]) + "," + PN((long long)g_raidNearEngine[site])
         + "," + PN((long long)g_raidNearTeamFound[site]) + "," + PN((long long)g_raidNearTeamNone[site]);
}
/* MAIN THREAD (PolicyKitTick): each recorded call's line, in order, site by site */
void RaidNearLook()
{
    if (g_assaultCells != 0 && QuietLogPass(&s_rlAssaultSaid, "[RAIDCAMP] assault gate", 0, 0))
    {   /* the assault gate: a line when its teammate count rose (looked at once a second), kAssaultSayCap lines a session */
        const DWORD now = ::GetTickCount();
        if ((DWORD)(now - g_assaultLookAt) >= 1000u)
        {
            g_assaultLookAt = now;
            const long long h = (long long)g_assaultCells->hits;
            if (h > g_assaultSaidAt)
            {
                g_assaultSaidAt = h;
                ++g_assaultSaid;
                DebugLog("[RAIDCAMP] assault gate: another player's town (a teammate's, or the target of a live campaign) passed the assault-start test's player-town gate (Package_PassingByTownAssault 0x290410) as this player's own, opened "
                         + PN(h) + " so far");
            }
        }
    }
    for (int site = 1; site <= teamstub::kRaidSites; ++site)
        while (g_raidNearPrinted[site] < kRaidNearRecs && g_raidNearRec[site][g_raidNearPrinted[site]].ready != 0)
        {
            const RaidNearRec& r = g_raidNearRec[site][g_raidNearPrinted[site]];
            ++g_raidNearPrinted[site];
            const char* what = site == teamstub::kRaidSiteAnnounce ? "the announcement's owner test (the talk starts only when someone is found)"
                             : site == teamstub::kRaidSiteAssaultStart ? "the assault's start test (Package_PassingByTownAssault: the assault starts only when someone is found)"
                             : "the assault's target list (Package_PassingByTownAssault: the raiders' targets are who is found)";
            const char* at = site == teamstub::kRaidSiteAnnounce ? "the speaker" : "the town";
            DebugLog(std::string("[RAIDCAMP] team near site=") + teamstub::RaidSiteName(site) + ": " + what + " - the engine's search found " + PN((long long)r.before)
                     + " of the town owner's faction (" + RaidNearWho(r.ownerSlot) + ", faction " + PH((long long)(uintptr_t)r.owner) + ") within " + RaidNearF(r.radius)
                     + " of " + at + " at " + (r.posRead == 1 ? RaidNearF(r.c[0]) + "," + RaidNearF(r.c[2]) : std::string("?"))
                     + "; teammates' factions added " + PN((long long)r.added) + ", the first from " + RaidNearWho(r.foundSlot) + ", faction " + PH((long long)(uintptr_t)r.found)
                     + (r.own == 1 ? " (this game's own player faction)" : " (another player's faction on this game)")
                     + ", " + (r.dist >= 0.0f ? RaidNearF(r.dist) + " u from " + at : std::string("its distance not read"))
                     + " - counted as the owner's (#" + PN((long long)g_raidNearPrinted[site]) + " for this site"
                     + (g_raidNearPrinted[site] == kRaidNearRecs ? "; the last such line this session, the REPORT's raidTeamNear counts the rest)" : ")"));
        }
    while (g_raidCamPrinted < kRaidNearRecs && g_raidCamRec[g_raidCamPrinted].ready != 0)
    {   /* T-1497: an announcement a team player's camera started (owner rule 1579 a) */
        const RaidCamRec& r = g_raidCamRec[g_raidCamPrinted];
        ++g_raidCamPrinted;
        DebugLog("[RAIDCAMP] announcement started by a team camera: slot=" + PN((long long)r.slot) + " dist=" + RaidNearF(r.dist)
                 + " leader=" + PH((long long)(uintptr_t)r.speaker) + " at " + RaidNearF(r.sp[0]) + "," + RaidNearF(r.sp[2])
                 + " town=the base of '" + std::string(r.owner) + "' (" + RaidNearWho(r.ownerSlot) + ") - this game's own camera was further than "
                 + RaidNearF(teamstub::kRaidCamRadius) + " (#" + PN((long long)g_raidCamPrinted)
                 + (g_raidCamPrinted == kRaidNearRecs ? "; the last such line this session, the REPORT's raidTeamCam counts the rest)" : ")"));
    }
}


/* site 1: InventoryGUI's stealing decision. Its windows' owners: window vt+0x80 (the owner object), then vt+0x58 (its faction) - the
   two calls 0x710B70 itself makes on its first window (decomp_710b70.txt:44-45) and 0x713150 on the other (:119). */
typedef char (*StealFlagFn)(void*, void*);
StealFlagFn orig_StealFlag = 0;
typedef void* (*KitGetFn)(void*);
int KitWindowOwnerPod(void* win, void** owner, void** fac)
{
    __try
    {
        *owner = 0;
        *fac = 0;
        if (!Plaus(win)) return 0;
        void* o = ((KitGetFn)((*(void***)win)[0x80 / 8]))(win);
        if (!Plaus(o)) return 0;
        *owner = o;
        *fac = ((KitGetFn)((*(void***)o)[0x58 / 8]))(o);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *owner = 0; *fac = 0; return 0; }
}
int KitObjectFactionPod(void* obj, void** fac)
{
    __try
    {
        *fac = 0;
        if (!Plaus(obj)) return 0;
        *fac = ((KitGetFn)((*(void***)obj)[0x58 / 8]))(obj);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* T-1623 [STEAL] take: the last answer detour_StealFlag gave ON THE MAIN THREAD (n counts the notes; the item hooks compare it across
   the engine's move, so the answer the move itself used is read without asking the engine again). answer: the answer returned;
   engine: the engine's own; cls: the pair's class (-1 not judged); slot: the player slot of the side the class names (-1 none). Any
   other thread notes nothing. */
struct StealSeen { long long n; int answer; int engine; int cls; int slot; };
StealSeen g_stealSeen = { 0, -1, -1, -1, -1 };
bool StealSeenMain()
{
    const unsigned long m = coop::StoreMainThreadId();
    return m != 0 && ::GetCurrentThreadId() == (DWORD)m;
}
void StealSeenNote(char answer, char engine, int cls, int slot)
{
    if (!StealSeenMain()) return;
    ++g_stealSeen.n;
    g_stealSeen.answer = (answer != 0) ? 1 : 0; g_stealSeen.engine = (engine != 0) ? 1 : 0; g_stealSeen.cls = cls; g_stealSeen.slot = slot;
}
void StealSeenAnswer(int answer) { if (StealSeenMain()) g_stealSeen.answer = answer; }
/* the player slot of the window side the pair's class names (the clicked side when both sides have that class); -1 none */
int StealSideSlot(int wa, int wb, void* fa, void* fb)
{
    void* const named = (swaccess::PairClass(wa, wb) == wa) ? fa : fb;
    return (named != 0) ? StandInSlotAnyPod(named) : -1;
}
char detour_StealFlag(void* clicked, void* other)
{
    const char a = orig_StealFlag(clicked, other);
    StealSeenNote(a, a, -1, -1);   /* T-1623: the engine's answer, kept until the mod's own below replaces it */
    if (a == 0 || clicked == other) return a;
    void* oa = 0;
    void* ob = 0;
    void* fa = 0;
    void* fb = 0;
    if (KitWindowOwnerPod(clicked, &oa, &fa) != 1 || KitWindowOwnerPod(other, &ob, &fb) != 1) return a;
    const int wa = KitClassOfPod(fa), wb = KitClassOfPod(fb);
    if (StealSeenMain()) StealSeenNote(a, a, swaccess::PairClass(wa, wb), StealSideSlot(wa, wb, fa, fb));   /* T-1623: main thread only */
    const unsigned long m = coop::StoreMainThreadId();
    /* T-1222 (owner 1452): a rock's window and this player's own - before the kit table's early return, so a single-player game and a
       game whose table is not written yet clear it too. The world-node read is made only on the side facing this player's own. */
    const int na = (wb == swaccess::kOwn) ? coop::WorldNodeLiveAnyThread(oa) : 0;
    const int nb = (wa == swaccess::kOwn) ? coop::WorldNodeLiveAnyThread(ob) : 0;
    if (swaccess::NodeTakeClearsStealing(a, na, wa, nb, wb))
    {
        ::InterlockedIncrement64(&g_stealWorldNode);
        if (m == 0 || ::GetCurrentThreadId() != (DWORD)m) ::InterlockedIncrement64(&g_stealOffMain);
        StealSeenAnswer(0);   /* T-1623: the world-node rule cleared it */
        return (char)0;
    }
    if (g_kitN == 0) return a;
    const int cls = swaccess::PairClass(wa, wb);
    const int c = swaccess::CounterOf(cls);
    if (c < 0) return a;
    ::InterlockedIncrement64(&g_stealJudged[c]);
    if (m == 0 || ::GetCurrentThreadId() != (DWORD)m) ::InterlockedIncrement64(&g_stealOffMain);
    StealSeenAnswer(swaccess::ClearsStealing(cls) ? 0 : 1);   /* T-1623: the mod's answer for a teammate's or a friend's thing */
    return swaccess::ClearsStealing(cls) ? (char)0 : a;
}
/* site 3: is `obj` a character (vt+0x20 == 1, decomp_790d00.txt:52), and is it down or carried (Character_inRagdoll, the test the
   function itself makes at :61); 1 = a character read, 0 = not a character, -1 unreadable (then judged as not down) */
typedef char (*KitInRagdollFn)(void*);
typedef int (*KitTypeFn)(void*);
int KitCharacterPod(void* obj, int* down)
{
    *down = 0;
    __try
    {
        if (!Plaus(obj)) return -1;
        if (((KitTypeFn)((*(void***)obj)[0x20 / 8]))(obj) != 1) return 0;
        if (kKitInRagdollRva != 0 && g_base != 0) *down = ((KitInRagdollFn)(g_base + (uintptr_t)kKitInRagdollRva))(obj) != 0 ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *down = 0; return -1; }
}
/* T-1571: IS THIS PAIR OF WINDOWS A MONEY TRADE (1.0.65 0x70F340) - the engine's "no" kept; its "yes" answered no for this player's own
   window and a current teammate's building or a rock (swaccess::MoneyPairFree). Nothing is read unless the engine said yes, which takes an
   open shop. Owners, factions and the team table are read as detour_StealFlag reads them, on the engine's own thread. */
typedef char (*MoneyPairFn)(void* gui, void* sendingTo);
typedef void* (*MoneyTraderFn)();
MoneyPairFn orig_MoneyPair = 0;
MoneyTraderFn orig_MoneyTrader = 0;
/* vt+0x20 of a window's owner: 0 a building, 1 a character, another value something else; -1 unreadable */
int MoneyOwnerTypePod(void* obj)
{
    __try { return Plaus(obj) ? ((KitTypeFn)((*(void***)obj)[0x20 / 8]))(obj) : -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* is `owner` (its faction's class `who`) a free side: *node 1 = a rock. The type is read first: the world-node read is a building's only */
bool MoneyFreeOwner(void* owner, int who, int* building, int* node)
{
    *node = 0;
    *building = (MoneyOwnerTypePod(owner) == 0) ? 1 : 0;
    if (*building == 1 && who != swaccess::kTeam) *node = coop::WorldNodeLiveAnyThread(owner);
    return swaccess::MoneyFreeSide(who, *building, *node);
}
/* MAIN THREAD: the building's key is built from its position */
void MoneyFreeSay(void* box, int node, int ownFirst)
{
    const int sw_qd = QuietLogDecide(&s_rlMoneyFree, "[POLICY] no-trade pair", (unsigned long long)(uintptr_t)box, 0);
    if (sw_qd == kLogGateDrop) return;
    char k[160]; k[0] = 0;
    if (ObjectPositionKey(box, k, (int)sizeof(k), "", 3, 0) == 0) k[0] = 0;
    const std::string far_ = (node == 1) ? "an ore rock" : "a teammate's building";
    RateLogOut(sw_qd, "[POLICY] no trade: " + (ownFirst ? "this player's own window -> " + far_ : far_ + " -> this player's own window")
             + " key=" + std::string(k[0] != 0 ? k : "(unread)") + " - the engine said money (a shop is open), answered no; so far team "
             + PN((long long)g_moneyFreeTeam) + " rock " + PN((long long)g_moneyFreeNode));
}
char detour_MoneyPair(void* gui, void* sendingTo)
{
    const char a = orig_MoneyPair(gui, sendingTo);
    if (a == 0 || gui == sendingTo) return a;
    void* oa = 0;
    void* ob = 0;
    void* fa = 0;
    void* fb = 0;
    if (KitWindowOwnerPod(gui, &oa, &fa) != 1 || KitWindowOwnerPod(sendingTo, &ob, &fb) != 1) return a;
    const int wa = KitClassOfPod(fa), wb = KitClassOfPod(fb);
    if ((wa == swaccess::kOwn) == (wb == swaccess::kOwn)) return a;   /* exactly one side is this player's own */
    const int ownFirst = (wa == swaccess::kOwn) ? 1 : 0;
    void* const other = ownFirst ? ob : oa;
    int building = 0, node = 0;
    MoneyFreeOwner(other, ownFirst ? wb : wa, &building, &node);
    if (!swaccess::MoneyPairFree(a, wa, ownFirst ? 0 : building, ownFirst ? 0 : node, wb, ownFirst ? building : 0, ownFirst ? node : 0)) return a;
    ::InterlockedIncrement64(node == 1 ? &g_moneyFreeNode : &g_moneyFreeTeam);
    if (StealSeenMain()) MoneyFreeSay(other, node, ownFirst);
    else ::InterlockedIncrement64(&g_moneyFreeOffMain);
    return (char)0;
}
char MoneyAskPod(void* a, void* b)
{
    __try { return orig_MoneyPair(a, b); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the open windows, in the engine's own order: InvGuiRecordMap is a VS2010 std::map<InventoryGUI*, record> - the head node at +8, the size
   at +0x10; a node's left / parent / right at +0 / +8 / +0x10, the window at +0x18, its record's inventory window at +0x20, the head mark at
   +0x51 (the walk of decomp_70d100). Read only: an entry the engine would drop is skipped, never removed. */
const int kMoneyWinCap = 64;
int MoneyWindowsPod(void** out)
{
    int n = 0;
    __try
    {
        char* const map = (char*)(g_base + (uintptr_t)kMoneyWindowsRva);
        char* const head = *(char**)(map + 8);
        if (!Plaus(head) || *(unsigned long long*)(map + 0x10) == 0) return 0;
        char* node = *(char**)head;
        for (int step = 0; step < 4 * kMoneyWinCap && node != head && n < kMoneyWinCap; ++step)
        {
            if (!Plaus(node) || node[0x51] != 0) break;
            void* const win = *(void**)(node + 0x18);
            if (win != 0 && *(void**)(node + 0x20) != 0) out[n++] = win;
            char* next = *(char**)(node + 0x10);
            int guard = 0;
            if (next[0x51] == 0)
            {
                while ((*(char**)next)[0x51] == 0 && ++guard < 64) next = *(char**)next;
            }
            else
            {
                next = *(char**)(node + 8);
                while (next[0x51] == 0 && node == *(char**)(next + 0x10) && ++guard < 64) { node = next; next = *(char**)(next + 8); }
            }
            node = next;
        }
        return n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return n; }
}
/* the owner of the open window this player's own window trades with for money, a free side never; 0 = none open */
void* MoneyShopOwner()
{
    void* win[kMoneyWinCap];
    void* own[kMoneyWinCap];
    const int n = MoneyWindowsPod(win);
    int who[kMoneyWinCap];
    for (int i = 0; i < n; ++i)
    {
        void* fac = 0;
        if (KitWindowOwnerPod(win[i], &own[i], &fac) != 1) own[i] = 0;
        who[i] = (own[i] != 0) ? KitClassOfPod(fac) : swaccess::kNotPlayer;
    }
    void* best = 0;
    int bestRank = -1;
    for (int i = 0; i < n; ++i)
    {
        if (own[i] == 0 || who[i] == swaccess::kOwn) continue;
        int building = 0, node = 0;
        if (MoneyFreeOwner(own[i], who[i], &building, &node)) continue;
        const int rank = swaccess::TraderRank(building, who[i]);
        if (rank <= bestRank) continue;
        for (int k = 0; k < n; ++k)
        {
            if (own[k] == 0 || who[k] != swaccess::kOwn) continue;
            if (MoneyAskPod(win[i], win[k]) == 0 && MoneyAskPod(win[k], win[i]) == 0) continue;
            best = own[i];
            bestRank = rank;
            break;
        }
    }
    return best;
}
/* THE OPEN SHOP'S OWNER, 0 = no money trade open (1.0.65 0x710240). The engine's answer kept unless a free side stood in the one pair it
   asked about (swaccess::TraderLookAgain): the shop's price multiplier 0x710B20, the tooltips and this mod's own shop reads hang on it. */
void* detour_MoneyTrader()
{
    const LONG64 before = g_moneyFreeTeam + g_moneyFreeNode;
    void* const named = orig_MoneyTrader();
    if (g_moneyPairHook != 1) return named;
    const bool changed = (g_moneyFreeTeam + g_moneyFreeNode) != before;
    bool namedFree = false;
    if (named != 0)
    {
        void* fac = 0;
        int building = 0, node = 0;
        if (KitObjectFactionPod(named, &fac) == 1) namedFree = MoneyFreeOwner(named, KitClassOfPod(fac), &building, &node);
    }
    if (!swaccess::TraderLookAgain(named != 0, namedFree, changed)) return named;
    void* const shop = MoneyShopOwner();
    ::InterlockedIncrement64(shop != 0 ? &g_moneyTraderFound : &g_moneyTraderNone);
    return (shop != 0) ? shop : named;
}
/* All or nothing: a pair answered no with the shop's owner not looked for would change the shop's prices, and with the stealing decision not
   hooked that decision, which asks the same question last (decomp_710b70), would answer 'stealing' for the pair instead. */
void MoneyInstall()
{
    if (g_stealHook != 1) g_moneyPairHook = -3;
    else if (kMoneyPairRva == 0 || kMoneyTraderRva == 0 || kMoneyWindowsRva == 0) g_moneyPairHook = -2;
    else
    {
        g_moneyTraderHook = (coop::AddHook((void*)(g_base + (uintptr_t)kMoneyTraderRva), (void*)&detour_MoneyTrader, (void**)&orig_MoneyTrader) == coop::SUCCESS) ? 1 : -1;
        if (g_moneyTraderHook == 1)
            g_moneyPairHook = (coop::AddHook((void*)(g_base + (uintptr_t)kMoneyPairRva), (void*)&detour_MoneyPair, (void**)&orig_MoneyPair) == coop::SUCCESS) ? 1 : -1;
        else g_moneyPairHook = -1;
    }
    const std::string line = "[POLICY] money trade question (1.0.65 0x70F340, the open shop's owner 0x710240): " + PN((long long)g_moneyPairHook) + ","
        + PN((long long)g_moneyTraderHook) + " (1 hooked, 0 not tried, -1 AddHook failed, -2 no row, -3 the stealing decision is not hooked)"
        + (g_moneyPairHook == 1 ? " - items moved between this player's own window and a teammate's building or an ore rock are no trade; a shop is one as before"
                                : " - the engine's own answer everywhere: with a shop open such a move is paid for");
    if (g_moneyPairHook == -1) ErrorLog(line); else DebugLog(line);
}
/* site 3: the trade / loot window choice for another player's thing (swaccess::WindowFor) */
int TradeDivertAwake(void* player, void* other);   /* T-1167: defined in the T-1167 block below (this same unnamed namespace) */
const int kTrDivertLoot = 100;   /* T-1167 fold (review MEDIUM): TradeDivertAwake's answer for a character the trade road does not count as awake */
/* T-1623 [STEAL] window (src/common/reportlog.h): the window decision below for another player's thing, watched from the point its
   answer is known to the end of its block. A return inside the block is no window (skipped) or the mod's TRADE window (diverted, the
   kTradeWin answer); falling through to the engine's call (fell 1) opens the type it then holds (opened: written only when the type
   changed). The window call's own thread; one gate keyed by the player's uid. */
swlogbudget::Gate g_rlStealWindow;
struct StealWindowWatch
{
    void* player; void* other; int who, character, down, asked, want, fell; const int* typeNow;
    StealWindowWatch(void* pl, void* ot, int w, int ch, int dn, int as, int wa, const int* tn)
        : player(pl), other(ot), who(w), character(ch), down(dn), asked(as), want(wa), fell(0), typeNow(tn) {}
    ~StealWindowWatch()
    {
        const int mod = (fell != 0) ? swreportlog::kModOpened : ((want == swaccess::kTradeWin) ? swreportlog::kModDiverted : swreportlog::kModSkipped);
        const int shown = (fell != 0) ? *typeNow : want;
        if (swreportlog::StealWindowDue(asked, shown, mod) == 0) return;
        const unsigned int playerUid = FindSpawnedUid(player);
        const int gate = QuietLogDecide(&g_rlStealWindow, "[STEAL] window", swreportlog::StealKey(playerUid), SW_UIDKEY);
        if (gate == kLogGateDrop) return;
        const std::string thing = (character != 0) ? "uid=" + swreportlog::Dec((long long)FindSpawnedUid(other)) : std::string("building");
        RateLogOut(gate, swreportlog::StealWindowLine(playerUid, thing, who, character, down, asked, shown, mod));
    }
private:
    StealWindowWatch(const StealWindowWatch&);
    StealWindowWatch& operator=(const StealWindowWatch&);
};
typedef void (*KitShowTradeFn)(void*, void*, void*, int);
KitShowTradeFn orig_KitShowTrade = 0;
volatile LONG64 g_ownOnlyOpenRefused = 0;   /* T-1199 fold 1: loot window opens refused under Owner only (design B) */
void detour_KitShowTrade(void* gui, void* player, void* other, int type)
{
    {   /* T-1199 fold 1 (design B, decision 1348 a, owner 1480): another non-teammate player's box or machine under Owner only does not
           open - the call is skipped, as for a stranger's awake character (no window, no text); whether or not its owner is in the world */
        int oslot = -1;
        if (other != 0 && coop::PolicyBoxOpenRefused(other, &oslot) != 0)
        {
            const long long n = (long long)::InterlockedIncrement64(&g_ownOnlyOpenRefused);
            if (const int sw_qd = QuietLogDecide(&s_rlPolicyL2353, "[POLICY] box open refused", 0, 0))
            {
                char b[360];
                _snprintf(b, 359, "[POLICY] box open refused obj=%p owner=slot%d type=%d n=%lld - Owner only: another player's chest or machine"
                                  " (not a teammate's), its owner in the world or not: the loot window did not open,"
                                  " no text shown", other, oslot, type, n);
                b[359] = 0;
                RateLogOut(sw_qd, b);
            }
            return;
        }
    }
    if (g_kitN != 0 && other != 0)
    {
        void* fac = 0;
        if (KitObjectFactionPod(other, &fac) == 1)
        {
            const int who = KitClassOfPod(fac);
            const int c = swaccess::CounterOf(who);
            if (c >= 0)
            {
                ::InterlockedIncrement64(&g_tradeJudged[c]);
                int down = 0;
                const int character = KitCharacterPod(other, &down);
                const int want = swaccess::WindowFor(who, character == 1, down != 0, type);
                StealWindowWatch stealWindow(player, other, who, character == 1 ? 1 : 0, down != 0 ? 1 : 0, type, want, &type);   /* T-1623: the [STEAL] window line at this block's end */
                if (want == swaccess::kTradeWin)
                {   /* T-1167: the TRADE window, "Out of trading range", or no window (an awake enemy); a character the trade road does not
                       count as awake (its one awake test: knocked out, dead, or down by IsDownedCharacter - a pose, a bed, crawling) gets the
                       loot window as before, never no window (T-1167 fold, review MEDIUM) */
                    ::InterlockedIncrement64(&g_tradeDivert);
                    if (TradeDivertAwake(player, other) != kTrDivertLoot) return;
                    ::InterlockedIncrement64(&g_tradeNever); type = swaccess::kTradeNever;
                    stealWindow.fell = 1;
                }
                else
                {
                    if (want == swaccess::kNoWindow) { ::InterlockedIncrement64(&g_tradeNoWindow); return; }
                    if (want != type) { ::InterlockedIncrement64(&g_tradeNever); type = want; }
                    stealWindow.fell = 1;
                }
            }
        }
    }
    orig_KitShowTrade(gui, player, other, type);
}

/* ---- T-943 (owner 1187 a, 1188): NPCS ON THIS GAME TREAT A TEAMMATE'S CHARACTERS AS THIS GAME'S PLAYER'S OWN ---------------------
   The NPC senses (AI worker thread) and NPC memory ask inline, at 23 sites, whether a character's faction is a player faction (its
   PlayerInterface at Faction+0x250); a teammate's characters on this game carry that player's stand-in faction, which has none, so
   NPCs took them for strangers. Each site's compare (8 bytes `cmp qword [rax+0x250],0`, or 7 bytes `cmp qword [rax+0x250],reg` with
   reg = 0 there) is replaced (E9 rel32, NOPs to the compare's end; the jcc after it stays) by a jump to coopcrime::SightStubBuild's
   stub built with that compare's own bytes, on a page of its own (swnpc::SiteAt, src/common/npcsense.h: the sites, their forms and
   the 10 bytes each must hold, the same in Steam 1.0.65 and 1.0.68): a player faction keeps the engine's answer; a faction in the
   stub's cells answers as a player faction and is counted in the cells' hits (the per-site counter on the report line); any other
   faction keeps the engine's answer. The stub reads only rax, the compare's zero register and its own page; it calls nothing and
   writes no register.
   THE LIST: the cells hold this game's current TEAMMATES' factions only (swnpc::MateList of what team.cpp CellsTick gives
   PolicyTeammateFactions - not the kit table, which also holds allowed friends): written on the MAIN THREAD when the team table is
   read again, emptied while a world loads or is torn down and when the table copy is dropped (team.cpp), each faction keeping its
   cell while it stays (coopcrime::StableCellsPlace); read lock-free by the AI worker thread and any other (one aligned pointer per
   cell: a reader sees the old or the new faction in a cell, never a torn one; a cell is compared, never followed).
   Left with the engine's own answer: 0x858B5F, the 7 tests in 0x853E40, the NPC-side tests in 0x856C40, 0x8561AA / 0x85624A,
   0x671F32 (the NPC's own faction), and crime.cpp's 0x858D13 / 0x85635D and speech.cpp's P26 stage 6 (their own rules).
   Not covered: the allied / enemy player events 0x42 / 0x43 (sites 1 - 3; site 23 lets an enemy teammate reach 0x8587B0 at all) still weigh the NPC faction's standing towards the
   teammate's stand-in faction, not towards this game's player faction.
   SITES 24 AND 25 (CharMovement's 'move to a character' 0x65D9F0, which may run on the AI worker thread): a mover that is not a
   player heads for its REMEMBERED position of a target that counts as the player (the engine's 0x855CF0 on the target: site 24),
   and moves that end point a fixed distance for a player target (site 25: the 8-byte compare above, on the same target, kept in
   rdi). Site 24 is a call, not a compare (swnpc::kCallPlayer): its `E8 rel32` is replaced by a call to swnpc::CallStubBuild's stub,
   which calls the same target first (the engine's answer kept) and, only where that answered no, reads the target's faction as the
   engine's function does (the character's vtable +0x58) and answers yes for a faction in the cells. That stub keeps the stack
   16-byte aligned and clobbers only the scratch registers the original call clobbers. It has no unwind data: an exception thrown inside either of its two
   calls could not be unwound through it.
   SITE 26 (the senses' 'inside my private building' 0x8516F0, 1.0.68 0x8525C0; called only by the sense check 0x8587B0 on the AI
   worker thread): its last gate is the 8-byte compare above on the TARGET's faction (decomp_8516f0.txt:28). A teammate's
   character is refused there (+0x250 = 0 on its stand-in faction), so an NPC would never raise event 9 for it inside a private
   building; patched, a teammate's faction answers as a player faction and the owner's vt+0x290 check after it still runs. */
BoxCells* g_npcCells[swnpc::kSites];          /* each site's stub cells; 0 = not patched */
const char* g_npcWhy[swnpc::kSites];          /* each site's install result */
const void* g_npcPlaced[kBoxCells];           /* MAIN THREAD: the teammates the cells carry, by cell */
int g_npcHeld = 0, g_npcDrops = 0, g_npcPatched = 0;
long long g_npcSaidAt[swnpc::kSites];         /* MAIN THREAD: each site's hit count at its last log line */
int g_npcSaid[swnpc::kSites];                 /* MAIN THREAD: each site's log lines so far (swnpc::kSayCap at most) */
DWORD g_npcLookAt = 0;
unsigned long long g_npcRva[swnpc::kSites];
static AddrReg g_npcRva0_reg(swnpc::SiteAt(0).row, &g_npcRva[0]);     /* Steam_1.0.65 0x8589B7 - a patch site */
static AddrReg g_npcRva1_reg(swnpc::SiteAt(1).row, &g_npcRva[1]);     /* Steam_1.0.65 0x858FE6 */
static AddrReg g_npcRva2_reg(swnpc::SiteAt(2).row, &g_npcRva[2]);     /* Steam_1.0.65 0x8590EC */
static AddrReg g_npcRva3_reg(swnpc::SiteAt(3).row, &g_npcRva[3]);     /* Steam_1.0.65 0x856E1B */
static AddrReg g_npcRva4_reg(swnpc::SiteAt(4).row, &g_npcRva[4]);     /* Steam_1.0.65 0x857108 */
static AddrReg g_npcRva5_reg(swnpc::SiteAt(5).row, &g_npcRva[5]);     /* Steam_1.0.65 0x85714D */
static AddrReg g_npcRva6_reg(swnpc::SiteAt(6).row, &g_npcRva[6]);     /* Steam_1.0.65 0x8573CC */
static AddrReg g_npcRva7_reg(swnpc::SiteAt(7).row, &g_npcRva[7]);     /* Steam_1.0.65 0x8582A5 */
static AddrReg g_npcRva8_reg(swnpc::SiteAt(8).row, &g_npcRva[8]);     /* Steam_1.0.65 0x670E16 */
static AddrReg g_npcRva9_reg(swnpc::SiteAt(9).row, &g_npcRva[9]);     /* Steam_1.0.65 0x671006 */
static AddrReg g_npcRva10_reg(swnpc::SiteAt(10).row, &g_npcRva[10]);  /* Steam_1.0.65 0x6738FF */
static AddrReg g_npcRva11_reg(swnpc::SiteAt(11).row, &g_npcRva[11]);  /* Steam_1.0.65 0x6739BC */
static AddrReg g_npcRva12_reg(swnpc::SiteAt(12).row, &g_npcRva[12]);  /* Steam_1.0.65 0x673AD9 */
static AddrReg g_npcRva13_reg(swnpc::SiteAt(13).row, &g_npcRva[13]);  /* Steam_1.0.65 0x67439C */
static AddrReg g_npcRva14_reg(swnpc::SiteAt(14).row, &g_npcRva[14]);  /* Steam_1.0.65 0x674D62 */
static AddrReg g_npcRva15_reg(swnpc::SiteAt(15).row, &g_npcRva[15]);  /* Steam_1.0.65 0x677CBB */
static AddrReg g_npcRva16_reg(swnpc::SiteAt(16).row, &g_npcRva[16]);  /* Steam_1.0.65 0x677CE6 */
static AddrReg g_npcRva17_reg(swnpc::SiteAt(17).row, &g_npcRva[17]);  /* Steam_1.0.65 0x677D5C */
static AddrReg g_npcRva18_reg(swnpc::SiteAt(18).row, &g_npcRva[18]);  /* Steam_1.0.65 0x677DC7 */
static AddrReg g_npcRva19_reg(swnpc::SiteAt(19).row, &g_npcRva[19]);  /* Steam_1.0.65 0x677DF4 */
static AddrReg g_npcRva20_reg(swnpc::SiteAt(20).row, &g_npcRva[20]);  /* Steam_1.0.65 0x677E67 */
static AddrReg g_npcRva21_reg(swnpc::SiteAt(21).row, &g_npcRva[21]);  /* Steam_1.0.65 0x677E84 */
static AddrReg g_npcRva22_reg(swnpc::SiteAt(22).row, &g_npcRva[22]);  /* Steam_1.0.65 0x8586A8 - site 23, the watch-list return */
static AddrReg g_npcRva23_reg(swnpc::SiteAt(23).row, &g_npcRva[23]);  /* Steam_1.0.65 0x65DA7D - site 24, the call to 0x855CF0 */
static AddrReg g_npcRva24_reg(swnpc::SiteAt(24).row, &g_npcRva[24]);  /* Steam_1.0.65 0x65DADD - site 25, the end point's player test */
static AddrReg g_npcRva25_reg(swnpc::SiteAt(25).row, &g_npcRva[25]);  /* Steam_1.0.65 0x8517F4 - site 26, inside my private building */
typedef char kNpcSitesRegistered[(swnpc::kSites == 26) ? 1 : -1];   /* one AddrReg line above per site */
/* 'counts as the player' (Steam_1.0.65 0x855CF0): only compared with site 24's call target, never called or patched here */
unsigned long long g_npcCalleeRva = 0;
static AddrReg g_npcCalleeRva_reg("NpcCountsAsPlayer", &g_npcCalleeRva, kAddrUseCallOnly);
typedef char kNpcCallStubBeforeCells[(65 + 13 * kBoxCells <= (int)kBoxCellsOff) ? 1 : -1];   /* swnpc::CallStubLenFor(kBoxCells) */
typedef char kNpcStubBeforeCells[(2 * 8 + 34 + 13 * kBoxCells <= (int)kBoxCellsOff) ? 1 : -1];

/* a call site (swnpc::kCallPlayer): its call to 'counts as the player' replaced by a call to its stub, which calls the same target
   first; the cells start with the teammates already known. The call must reach this build's NpcCountsAsPlayer (directly or through
   one jump) and be followed by `test al, al`, else the site is left alone. Written once at InstallPolicy (the preload stage). */
int NpcCallSitePatch(int k, uintptr_t site)
{
    if (g_npcCalleeRva == 0) { g_npcWhy[k] = "no-callee-row"; return 0; }
    unsigned char now[swnpc::kCallCheckLen], hop[swnpc::kCallLen];
    if (!BoxReadPod((const void*)site, now, swnpc::kCallCheckLen)) { g_npcWhy[k] = "unreadable"; return 0; }
    const unsigned long long dest = swnpc::CallDest(now, (unsigned long long)site);
    if (dest == 0 || !BoxReadPod((const void*)(uintptr_t)dest, hop, swnpc::kCallLen)) { g_npcWhy[k] = "not-expected"; return 0; }
    if (!swnpc::CallSiteOk(now, (unsigned long long)site, hop, (unsigned long long)(g_base + (uintptr_t)g_npcCalleeRva)))
    { g_npcWhy[k] = "not-expected"; return 0; }
    unsigned char* stub = (unsigned char*)BoxAllocNear(site);
    if (stub == 0) { g_npcWhy[k] = "no-page"; return 0; }
    const long long rel = (long long)((intptr_t)stub - (intptr_t)(site + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(stub, 0, MEM_RELEASE); g_npcWhy[k] = "out-of-range"; return 0; }
    BoxCells* cells = (BoxCells*)(stub + kBoxCellsOff);
    for (int c = 0; c < kBoxCells; ++c) cells->cell[c] = (void*)g_npcPlaced[c];
    cells->hits = 0;
    if (swnpc::CallStubBuild(stub, dest, kBoxCells, (int)kBoxCellsOff) != swnpc::CallStubLenFor(kBoxCells))
    { ::VirtualFree(stub, 0, MEM_RELEASE); g_npcWhy[k] = "bad-length"; return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), stub, 0x1000);
    unsigned char patch[swnpc::kCallLen];
    patch[0] = 0xE8;
    const int rel32 = (int)rel;
    std::memcpy(patch + 1, &rel32, 4);
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)site, (SIZE_T)swnpc::kCallLen, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(stub, 0, MEM_RELEASE); g_npcWhy[k] = "protect-refused"; return 0; }
    std::memcpy((void*)site, patch, (size_t)swnpc::kCallLen);
    DWORD ignored = 0;
    ::VirtualProtect((void*)site, (SIZE_T)swnpc::kCallLen, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, (SIZE_T)swnpc::kCallLen);
    g_npcCells[k] = cells;
    g_npcWhy[k] = "patched";
    ++g_npcPatched;
    return 1;
}
/* site k's compare replaced by a jump to its stub; the cells start with the teammates already known. Written once at InstallPolicy
   (the preload stage, before any NPC thinks). */
int NpcSitePatch(int k, uintptr_t site)
{
    const swnpc::Site& s = swnpc::SiteAt(k);
    if (s.form == swnpc::kCallPlayer) return NpcCallSitePatch(k, site);
    const int L = swnpc::TestLen(s.form);
    unsigned char want[swnpc::kCheckLen], now[swnpc::kCheckLen];
    swnpc::Expected(k, want);
    if (!BoxReadPod((const void*)site, now, swnpc::kCheckLen)) { g_npcWhy[k] = "unreadable"; return 0; }
    if (std::memcmp(now, want, swnpc::kCheckLen) != 0) { g_npcWhy[k] = "not-expected"; return 0; }
    unsigned char* stub = (unsigned char*)BoxAllocNear(site);
    if (stub == 0) { g_npcWhy[k] = "no-page"; return 0; }
    const long long rel = (long long)((intptr_t)stub - (intptr_t)(site + 5));
    if (rel > 0x7FFFFFF0LL || rel < -0x7FFFFFF0LL) { ::VirtualFree(stub, 0, MEM_RELEASE); g_npcWhy[k] = "out-of-range"; return 0; }
    BoxCells* cells = (BoxCells*)(stub + kBoxCellsOff);
    for (int c = 0; c < kBoxCells; ++c) cells->cell[c] = (void*)g_npcPlaced[c];
    cells->hits = 0;
    if (coopcrime::SightStubBuild(stub, (unsigned long long)site, kBoxCells, (int)kBoxCellsOff, swnpc::TestBytes(s.form), L)
        != coopcrime::SightStubLenFor(L, kBoxCells))
    { ::VirtualFree(stub, 0, MEM_RELEASE); g_npcWhy[k] = "bad-length"; return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), stub, 0x1000);
    unsigned char patch[8];
    patch[0] = 0xE9;
    const int rel32 = (int)rel;
    std::memcpy(patch + 1, &rel32, 4);
    for (int i = 5; i < L; ++i) patch[i] = 0x90;
    DWORD oldProt = 0;
    if (!::VirtualProtect((void*)site, (SIZE_T)L, PAGE_EXECUTE_READWRITE, &oldProt)) { ::VirtualFree(stub, 0, MEM_RELEASE); g_npcWhy[k] = "protect-refused"; return 0; }
    std::memcpy((void*)site, patch, (size_t)L);
    DWORD ignored = 0;
    ::VirtualProtect((void*)site, (SIZE_T)L, oldProt, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, (SIZE_T)L);
    g_npcCells[k] = cells;
    g_npcWhy[k] = "patched";
    ++g_npcPatched;
    return 1;
}
/* MAIN THREAD: this game's teammates' factions into every patched site's cells (n = 0: emptied) */
void NpcCellsWrite(void* const* facs, int n)
{
    const void* mates[kBoxCells];
    int over = 0;
    const int m = swnpc::MateList((const void* const*)facs, n, mates, kBoxCells, &over);
    const void* next[kBoxCells];
    int drops = 0;
    g_npcHeld = coopcrime::StableCellsPlace(g_npcPlaced, mates, m, next, kBoxCells, &drops);
    g_npcDrops = drops + over;
    for (int c = 0; c < kBoxCells; ++c) g_npcPlaced[c] = next[c];
    for (int k = 0; k < swnpc::kSites; ++k)
    {
        BoxCells* cells = g_npcCells[k];
        if (cells == 0) continue;
        for (int c = 0; c < kBoxCells; ++c) if (cells->cell[c] != next[c]) cells->cell[c] = (void*)next[c];
    }
}
/* MAIN THREAD, looked at once a second: a site whose teammate count rose since its last line gets a line, swnpc::kSayCap lines
   per site at most (the report line keeps counting) */
void NpcHitsLook()
{
    if (g_npcPatched == 0) return;
    const DWORD now = ::GetTickCount();
    if ((DWORD)(now - g_npcLookAt) < 1000u) return;
    g_npcLookAt = now;
    for (int k = 0; k < swnpc::kSites; ++k)
    {
        if (g_npcCells[k] == 0) continue;
        const long long h = (long long)g_npcCells[k]->hits;
        if (!swnpc::SayNow(h, g_npcSaidAt[k], g_npcSaid[k])) continue;
        g_npcSaidAt[k] = h;
        ++g_npcSaid[k];
        DebugLog("[POLICY] NPC site " + PN((long long)(k + 1)) + " (" + swnpc::SiteAt(k).what + "): a teammate's character taken as this game's player, hits "
                 + PN(h) + (g_npcSaid[k] == swnpc::kSayCap ? " - the last line for this site; the report line keeps counting" : ""));
    }
}
/* the report's per-site counts, site 1 first; -1 = not patched */
std::string NpcHitsText()
{
    std::string t;
    for (int k = 0; k < swnpc::kSites; ++k)
        t += (k ? "," : "") + PN(g_npcCells[k] != 0 ? (long long)g_npcCells[k]->hits : -1);
    return t;
}
}   // namespace

/* ---- T-546 step 7 (owner 512 / 512-a): A TEAMMATE'S CHARACTERS ANSWER THIS PLAYER'S ORDERS AS ITS OWN CHARACTERS DO ------------
   "As if one person owned both sets": the engine's own decisions (src/common/teamorders.h holds the reads and the orders kept). Five
   hooks, each changing an answer only for a teammate's character and passing every other call through untouched:
     PlayerInterface::isEnemy 0x79C040 - "not an enemy", the answer it gives this player's own faction before anything else (so a
       right-click is never an attack, and the menu never takes its enemy branch); asked by the menu builder at its own call site
       (return 0x7A6C8E) inside a menu build, it also marks the build's list as one for a teammate's character;
     PlayerInterface::characterSelected 0x7FA870 (a right-click or a hover on a character) - marks the call as one on a teammate's
       character for the sneaking test;
     the sneaking test 0x5C8CC0 - "not sneaking" at the right-click's one call site on the non-enemy branch (return 0x7FB0E1) inside
       such a call, so a sneaking selected character is not offered the stealth knock-out (the cursor and the order both come after it);
     ContextMenu::showContextMenu 0x7A6020 - finds before the build the character the orders are built for (the clicked character, or
       the person in a clicked bed or cage, whose orders go to a nested menu), which decides the cage branch: it never asks isEnemy;
     the menu's fill 0x7A7440 - the list built for a teammate's character keeps only what the base game offers on one's own character
       (kidnap becomes carry) before the menu is made from it; the furniture's own list is never touched.
   The flags a hook sets are put back on every exit, a C++ exception from the engine's code included (the scope objects below).
   The cells hold this game's teammates' factions (written by the main thread through PolicyTeammateFactions, read by any thread); they
   are empty while this game's player is in no team, and every hook then answers as the engine. Shown nowhere: the engine simply does
   not offer the orders, as it does not for the player's own characters. Installed at InstallPolicy (the preload stage).
   T-1022 (owner 1246 a): the list built for ANOTHER player's character outside the team (speech.cpp's conversation-start speaker test,
   TalkPlayerCharacter) loses Talk only, in a cage or not (teamorders.h TalkOffered / FilterForOtherPlayer), with or without a team;
   every other order on it stays as the engine built it. */
namespace {
unsigned long long kPiIsEnemyRva = 0;    static AddrReg kPiIsEnemyRva_reg("PlayerInterface_isEnemy", &kPiIsEnemyRva);                   /* Steam_1.0.65 0x79C040 */
unsigned long long kCharSelectedRva = 0; static AddrReg kCharSelectedRva_reg("PlayerInterface_characterSelected", &kCharSelectedRva);   /* Steam_1.0.65 0x7FA870 */
unsigned long long kSneakTestRva = 0;    static AddrReg kSneakTestRva_reg("Character_sneakingTest", &kSneakTestRva);                    /* Steam_1.0.65 0x5C8CC0 */
unsigned long long kSneakClickRet = 0;   static AddrReg kSneakClickRet_reg("SneakTestClickRet", &kSneakClickRet);                      /* Steam_1.0.65 0x7FB0E1 (ret) */
unsigned long long kShowMenuRva = 0;     static AddrReg kShowMenuRva_reg("ContextMenu_showContextMenu", &kShowMenuRva);                 /* Steam_1.0.65 0x7A6020 */
unsigned long long kMenuFillRva = 0;     static AddrReg kMenuFillRva_reg("ContextMenu_fill", &kMenuFillRva);                            /* Steam_1.0.65 0x7A7440 */
unsigned long long kMenuEnemyRet = 0;    static AddrReg kMenuEnemyRet_reg("ShowMenuIsEnemyRet", &kMenuEnemyRet);                       /* Steam_1.0.65 0x7A6C8E (ret) */
unsigned long long kOrdHandCharRva = 0;  static AddrReg kOrdHandCharRva_reg("Hand_asCharacter", &kOrdHandCharRva);                     /* Steam_1.0.65 0x7974F0 hand::getCharacter */
typedef char (*PiIsEnemyFn)(void* pi, void* who);
typedef void (*CharSelectedFn)(void* pi, void* who);
typedef unsigned long long (*SneakTestFn)(void* ch);
typedef void (*ShowMenuFn)(void* menu, char show, void* target);
typedef void (*MenuFillFn)(void* menu, void* list, void* name, unsigned long long sub);
PiIsEnemyFn orig_piIsEnemy = 0;
CharSelectedFn orig_charSelected = 0;
SneakTestFn orig_sneakTest = 0;
ShowMenuFn orig_showMenu = 0;
MenuFillFn orig_menuFill = 0;
const int kOrdCells = 16;
void* volatile g_ordCells[kOrdCells];
volatile LONG g_ordHeld = 0;
const size_t kPiMenu = 0x48;                     /* the ContextMenu inside PlayerInterface (newPlayerTask 0x7F9AB0 closes it as showContextMenu(pi + 0x48, 0, 0)) */
const size_t kPiTargetMode = 0x2F1;              /* PlayerInterface: set, characterSelected hands the character to its target-picking call 0x7F8460 and returns */
const size_t kPiClickByte = 0x2F3;               /* PlayerInterface: the click byte - set, characterSelected / buildingSelected give the order; 0, they only pick the cursor */
const size_t kListCount = 8, kListData = 0x10;   /* the menu's order list (lektor<int>): count +8, array +0x10 */
const size_t kOrdInSomething = 0x2F8;            /* Character: int inSomething, 1 bed, 2 cage */
const size_t kOrdRace = 0x2E0, kRaceCarriable = 0x7A, kOrdCarrying = 0x348;   /* Character: its race record, that record's bool carriable; bool isCarryingSomething */
const size_t kOrdFurnHandType = 0x308;           /* Character: the furniture hand +0x300's type (+8); 0 = a building's */
const size_t kUseOccupied = 0x3A8, kUseHeldHead = 0x3D8, kUseHeldCount = 0x3E0, kHeldNodeHand = 0x18;   /* the furniture's useable part (Building vtable +0x300) */
volatile LONG64 g_ordEnemyAsked = 0, g_ordEnemyForced = 0, g_ordClicks = 0, g_ordSneakForced = 0, g_ordMenus = 0, g_ordRemoved = 0;
volatile LONG64 g_ordMenuMarks = 0, g_ordReplaced = 0, g_ordForFound = 0;
volatile LONG64 g_ordPeerFound = 0, g_ordPeerMenus = 0, g_ordPeerTalkHidden = 0;   /* T-1022: builds for another player's character outside the team, its lists filtered, Talk entries hidden */
int g_ordHooks = 0;                              /* how many of the five are installed */
std::string g_ordWhy = "not tried";
volatile LONG g_clickMate = 0;                   /* inside characterSelected on a teammate's character */
volatile DWORD g_clickTid = 0;
/* inside showContextMenu (main thread): the build's depth and thread; the isEnemy mark; what was found before the build */
volatile LONG g_menuDepth = 0, g_menuOrdMark = 0, g_menuForTarget = 0, g_menuForOcc = 0, g_menuTargetCage = 0, g_menuOccCage = 0;
volatile LONG g_menuPeerTarget = 0, g_menuPeerOcc = 0;   /* T-1022: the character found before the build is another player's outside the team (clicked: sub 0; in the clicked furniture: sub 1) */
volatile LONG g_menuTradeAdd = 0;   /* T-1167: the clicked character (sub 0) is another player's, awake and no enemy - its list gets order 26 ('Trade') */
int TradeMenuOffer(void* who);      /* T-1167: defined in the T-1167 block below (this same unnamed namespace) */
int TradeFillPod(void* list);
volatile LONG g_menuInviteAdd = 0;   /* T-1406: the clicked character's list (sub 0) gets 'Invite to faction' */
volatile LONG g_menuShut = 0, g_menuShutKind = 0;   /* T-1704: the clicked thing is one Owner only keeps shut for this player (sub 0 loses Smash and pick-lock), and its lock's kind */
volatile LONG64 g_menuShutHidden = 0;               /* ... the entries left out */
int InviteMenuOffer(void* who, LONG* slot);   /* T-1406: defined in the T-1406 block below (this same unnamed namespace) */
int InviteFillPod(void* list);
int InviteLabelPod(void* out);
volatile LONG g_menuLiftAdd = 0;   /* T-1695: the person in the clicked cage (sub 1) gets Pick Up 225: the cage is a teammate's */
int CageLiftOffer(void* who);      /* T-1695: defined beside TradeFillPod below (this same unnamed namespace) */
int CageLiftFillPod(void* list);
volatile LONG64 g_ordLiftOffered = 0, g_ordLiftAdded = 0;
volatile DWORD g_menuTid = 0;
/* the `team orders` lever's capture of the last list the menu was handed (main thread) */
int g_capOn = 0, g_capBuilt = 0, g_capRawN = 0, g_capShownN = 0, g_capSub = 0, g_capCage = 0;
int g_capRaw[64], g_capShown[64];
void* g_capMenu = 0;   /* T-1406: the menu object the fill was handed in a captured build (sub 0) - the invite lever's click */

unsigned long long RvaOfRet(const void* ret)
{
    return (g_base != 0 && (uintptr_t)ret > g_base) ? (unsigned long long)((uintptr_t)ret - g_base) : 0;
}
/* 1 = obj belongs to a teammate's faction (and is a character when wantCharacter), 0 = not, or unreadable. Never faults. ANY THREAD. */
int TeammateObjPod(void* obj, int wantCharacter)
{
    if (obj == 0 || g_ordHeld == 0) return 0;
    __try
    {
        void** vt = *(void***)obj;
        if (!Plaus(vt)) return 0;
        if (wantCharacter != 0)
        {
            typedef int (*TypeFn)(void*);
            if (((TypeFn)vt[0x20 / 8])(obj) != 1) return 0;   /* the object's data type: 1 = a character */
        }
        typedef void* (*FacFn)(void*);
        void* f = ((FacFn)vt[0x58 / 8])(obj);
        return swteamord::TeammateFaction(f, g_ordCells, kOrdCells) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* The character showContextMenu builds the orders for, read before the build as the builder reads it (decomp_7a6b76.txt :120-170):
   a clicked character in a bed or cage whose furniture hand is a building's becomes a click on that furniture, whose person is the
   character itself (*nested = 1); any other clicked character is the one (*nested = 0); for a clicked building, the person its useable
   part (vtable +0x300) holds - occupied +0x3A8, the first held hand at **(+0x3D8) + 0x18 while the count +0x3E0 is not 0, a character
   hand (type 1) resolved by hand::getCharacter (*nested = 1). *cage = that character is in a cage (inSomething 2). 0 = none or
   unreadable. Never faults. MAIN THREAD. */
void* OrdersForPod(void* target, int* nested, int* cage)
{
    *nested = 0; *cage = 0;
    if (target == 0) return 0;
    __try
    {
        void** vt = *(void***)target;
        if (!Plaus(vt)) return 0;
        typedef int (*TypeFn)(void*);
        const int type = ((TypeFn)vt[0x20 / 8])(target);
        void* who = 0;
        if (type == 1)
        {
            who = target;
            if (*(int*)((char*)target + kOrdInSomething) != 0 && *(int*)((char*)target + kOrdFurnHandType) == 0) *nested = 1;
        }
        else if (type == 0 && kOrdHandCharRva != 0)
        {
            typedef char* (*UseFn)(void*);
            char* u = ((UseFn)vt[0x300 / 8])(target);
            if (!Plaus(u) || *(unsigned char*)(u + kUseOccupied) == 0 || *(unsigned long long*)(u + kUseHeldCount) == 0) return 0;
            char* head = *(char**)(u + kUseHeldHead);
            if (!Plaus(head)) return 0;
            char* node = *(char**)head;
            if (!Plaus(node) || *(int*)(node + kHeldNodeHand + 8) != 1) return 0;
            typedef void* (*HandCharFn)(const void*);
            who = ((HandCharFn)(g_base + (uintptr_t)kOrdHandCharRva))(node + kHeldNodeHand);
            if (!Plaus(who)) return 0;
            *nested = 1;
        }
        if (who != 0) *cage = *(int*)((char*)who + kOrdInSomething) == 2 ? 1 : 0;
        return who;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *nested = 0; *cage = 0; return 0; }
}
char detour_piIsEnemy(void* pi, void* who)
{
    const void* const ret = _ReturnAddress();
    const char engine = orig_piIsEnemy(pi, who);
    if (g_ordHeld == 0 || TeammateObjPod(who, 0) == 0) return engine;
    ::InterlockedIncrement64(&g_ordEnemyAsked);
    if (engine != 0) ::InterlockedIncrement64(&g_ordEnemyForced);
    if (swteamord::MenuEnemySite(g_menuDepth > 0, ::GetCurrentThreadId() == g_menuTid, RvaOfRet(ret), kMenuEnemyRet))
    {
        g_menuOrdMark = 1;                        /* the character this build's orders are for is a teammate's */
        ::InterlockedIncrement64(&g_ordMenuMarks);
    }
    return 0;                                     /* as for this player's own faction */
}
struct ClickScope   /* characterSelected's flags, put back on every exit */
{
    LONG mate; DWORD tid;
    ClickScope() : mate(g_clickMate), tid(g_clickTid) {}
    ~ClickScope() { g_clickMate = mate; g_clickTid = tid; }
};
/* T-737: 1 = the player interface's click byte is set (characterSelected gives the order now), 0 = a hover (or unreadable). No C++ object. */
int PiClickPod(void* pi)
{
    __try { return (*((const unsigned char*)pi + kPiClickByte) != 0) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* T-737: on this thread characterSelected (a hover, or a click when the click byte is set - the TEST-ONLY hover levers' calls included)
   or showContextMenu (the order menu's build, which asks 0x679FC0 for its Talk entry) is running for `who` - the talk cursor's test
   (speech.cpp) acts only inside one; the previous mark is put back on every exit. */
struct TalkHoverScope
{
    unsigned long tid; void* who; int kind;
    TalkHoverScope(void* w, int k) : tid(0), who(0), kind(0) { coop::TalkCursorHoverEnter(w, k, &tid, &who, &kind); }
    ~TalkHoverScope() { coop::TalkCursorHoverLeave(tid, who, kind); }
};
void detour_charSelected(void* pi, void* who)
{
    TalkHoverScope talk(who, PiClickPod(pi) ? coop::kTalkScopeClick : coop::kTalkScopeHover);
    if (g_ordHeld == 0 || TeammateObjPod(who, 1) == 0) { orig_charSelected(pi, who); return; }
    ClickScope keep;
    g_clickTid = ::GetCurrentThreadId(); g_clickMate = 1;
    ::InterlockedIncrement64(&g_ordClicks);
    orig_charSelected(pi, who);
}
unsigned long long detour_sneakTest(void* ch)
{
    const void* const ret = _ReturnAddress();
    const unsigned long long r = orig_sneakTest(ch);
    if (g_clickMate == 0) return r;
    if (!swteamord::SneakForcedOff(true, ::GetCurrentThreadId() == g_clickTid, RvaOfRet(ret), kSneakClickRet)) return r;
    if ((r & 0xFFull) != 0) ::InterlockedIncrement64(&g_ordSneakForced);
    return r & ~0xFFull;                          /* "not sneaking": the right-click goes on as for a character that is not sneaking */
}
volatile LONG64 g_blowRefusedHit = 0, g_blowRefusedJob = 0;   /* T-1704: blows a hit hook refused, bash jobs ended before their blow */
struct MenuScope    /* showContextMenu's build state, put back on every exit (a build inside a build included) */
{
    LONG depth, ordMark, forTarget, forOcc, targetCage, occCage, peerTarget, peerOcc, tradeAdd, inviteAdd, liftAdd, shut, shutKind; DWORD tid;
    MenuScope() : depth(g_menuDepth), ordMark(g_menuOrdMark), forTarget(g_menuForTarget), forOcc(g_menuForOcc), targetCage(g_menuTargetCage),
                  occCage(g_menuOccCage), peerTarget(g_menuPeerTarget), peerOcc(g_menuPeerOcc), tradeAdd(g_menuTradeAdd),
                  inviteAdd(g_menuInviteAdd), liftAdd(g_menuLiftAdd), shut(g_menuShut), shutKind(g_menuShutKind), tid(g_menuTid) {}
    ~MenuScope()
    {
        g_menuOrdMark = ordMark; g_menuForTarget = forTarget; g_menuForOcc = forOcc; g_menuTargetCage = targetCage; g_menuOccCage = occCage;
        g_menuPeerTarget = peerTarget; g_menuPeerOcc = peerOcc; g_menuTradeAdd = tradeAdd; g_menuInviteAdd = inviteAdd; g_menuLiftAdd = liftAdd;
        g_menuShut = shut; g_menuShutKind = shutKind;
        g_menuTid = tid; g_menuDepth = depth;
    }
};
void detour_showMenu(void* menu, char show, void* target)
{
    TalkHoverScope talk(target, coop::kTalkScopeMenu);   /* T-737: the menu's Talk entry follows the talk cursor's answer, as a click */
    MenuScope keep;
    g_menuOrdMark = 0; g_menuForTarget = 0; g_menuForOcc = 0; g_menuTargetCage = 0; g_menuOccCage = 0; g_menuPeerTarget = 0; g_menuPeerOcc = 0;
    g_menuTradeAdd = 0; g_menuInviteAdd = 0; g_menuLiftAdd = 0; g_menuShut = 0; g_menuShutKind = 0;
    if (show != 0 && target != 0)
    {
        int shutSlot = -1;
        if (coop::PolicyBoxOpenRefused(target, &shutSlot) != 0) { g_menuShut = 1; g_menuShutKind = coop::BoxLockKind(target); }   /* T-1704: never a character */
        int nested = 0, cage = 0;
        void* who = OrdersForPod(target, &nested, &cage);
        if (who != 0 && nested == 0 && TradeMenuOffer(who) != 0) g_menuTradeAdd = 1;   /* T-1167: the clicked character's own list (sub 0) */
        if (who != 0 && nested == 0) { LONG is = -1; if (InviteMenuOffer(who, &is) != 0) g_menuInviteAdd = 1; }   /* T-1406: the menu's checks (this player's stance) + the PLAYERS tab's rule */
        if (who != 0 && nested != 0 && cage != 0 && CageLiftOffer(who) != 0) g_menuLiftAdd = 1;   /* T-1695: a person of any faction in a teammate's cage */
        if (who != 0 && g_ordHeld != 0 && TeammateObjPod(who, 1) != 0)
        {
            ::InterlockedIncrement64(&g_ordForFound);
            if (nested != 0) { g_menuForOcc = 1; g_menuOccCage = cage; }
            else             { g_menuForTarget = 1; g_menuTargetCage = cage; }
        }
        else if (who != 0 && coop::TalkPlayerCharacter(who) != 0)   /* T-1022: another player's character outside the team, in a cage or not */
        {
            ::InterlockedIncrement64(&g_ordPeerFound);
            if (nested != 0) g_menuPeerOcc = 1; else g_menuPeerTarget = 1;
        }
    }
    g_menuTid = ::GetCurrentThreadId();
    g_menuDepth = keep.depth + 1;
    orig_showMenu(menu, show, target);
}
/* The menu's list: captured for the lever, and filtered in place - filter 1: a teammate's character (FilterForTeammate); filter 2
   (T-1022): another player's character outside the team (FilterForOtherPlayer, Talk goes); filter 3 (T-1704): a chest, door or gate
   Owner only keeps shut for this player, cage = its lock's kind (cooptake1::FilterForShutLock, Smash and pick-lock go). Never faults. */
void MenuListPod(void* list, int filter, int cage, unsigned long long sub)
{
    __try
    {
        unsigned* pn = (unsigned*)((char*)list + kListCount);
        int* d = *(int**)((char*)list + kListData);
        const int n = (int)*pn;
        if (n < 0 || n > 4096 || (n > 0 && !Plaus(d))) return;
        if (g_capOn != 0)
        {
            g_capBuilt = 1; g_capRawN = 0; g_capSub = sub != 0 ? 1 : 0; g_capCage = (filter == 3) ? 0 : cage;
            for (int i = 0; i < n && i < 64; ++i) g_capRaw[g_capRawN++] = d[i];
        }
        int m = n;
        if (filter == 1)
        {
            int removed = 0, replaced = 0;
            m = swteamord::FilterForTeammate(d, n, cage != 0, &removed, &replaced);
            if (m != n) *pn = (unsigned)m;
            if (removed > 0) ::InterlockedExchangeAdd64(&g_ordRemoved, removed);
            if (replaced > 0) ::InterlockedExchangeAdd64(&g_ordReplaced, replaced);
            ::InterlockedIncrement64(&g_ordMenus);
        }
        else if (filter == 2)
        {
            int removed = 0;
            m = swteamord::FilterForOtherPlayer(d, n, &removed);
            if (m != n) *pn = (unsigned)m;
            if (removed > 0) ::InterlockedExchangeAdd64(&g_ordPeerTalkHidden, removed);
            ::InterlockedIncrement64(&g_ordPeerMenus);
        }
        else if (filter == 3)
        {
            int removed = 0;
            m = cooptake1::FilterForShutLock(d, n, cage, 1, &removed);
            if (m != n) *pn = (unsigned)m;
            if (removed > 0) ::InterlockedExchangeAdd64(&g_menuShutHidden, removed);
        }
        if (g_capOn != 0)
        {
            g_capShownN = 0;
            for (int i = 0; i < m && i < 64; ++i) g_capShown[g_capShownN++] = d[i];
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}
void detour_menuFill(void* menu, void* list, void* name, unsigned long long sub)
{
    if (g_capOn != 0 && sub == 0) g_capMenu = menu;   /* T-1406: the invite lever */
    const bool inBuild = g_menuDepth > 0 && ::GetCurrentThreadId() == g_menuTid;
    const bool filter = inBuild && swteamord::MenuFiltered(g_menuOrdMark != 0, sub, g_menuForTarget != 0, g_menuForOcc != 0);
    const bool cage = filter && g_menuOrdMark == 0 && (sub != 0 ? g_menuOccCage : g_menuTargetCage) != 0;
    const bool peer = inBuild && !filter && swteamord::MenuFiltered(false, sub, g_menuPeerTarget != 0, g_menuPeerOcc != 0);   /* T-1022 */
    const bool shut = inBuild && !filter && !peer && sub == 0 && g_menuShut != 0;   /* T-1704: the thing's own list; a person in it has sub 1 */
    if (list != 0 && shut) MenuListPod(list, 3, (int)g_menuShutKind, sub);
    else if (list != 0 && (filter || peer || g_capOn != 0)) MenuListPod(list, filter ? 1 : (peer ? 2 : 0), cage ? 1 : 0, sub);
    if (list != 0 && inBuild && sub != 0 && g_menuLiftAdd != 0) CageLiftFillPod(list);   /* T-1695: after the filters, the caged person's own list */
    if (list != 0 && inBuild && sub == 0 && g_menuTradeAdd != 0) TradeFillPod(list);   /* T-1167: after the filters (the lever's 'shown' capture is updated there) */
    if (list != 0 && inBuild && sub == 0 && g_menuInviteAdd != 0) InviteFillPod(list);   /* T-1406: 'Invite to faction', after Trade (shown last: the largest number) */
    orig_menuFill(menu, list, name, sub);
}
int OrdHook(unsigned long long rva, void* detour, void** orig, const char* what)
{
    if (rva == 0) { g_ordWhy += std::string(" ") + what + ":no-row"; return 0; }
    if (coop::AddHook((void*)(g_base + (uintptr_t)rva), detour, orig) != coop::SUCCESS) { g_ordWhy += std::string(" ") + what + ":hook-failed"; return 0; }
    ++g_ordHooks;
    return 1;
}
void InstallTeamOrders()
{
    g_ordWhy.clear();
    OrdHook(kPiIsEnemyRva, (void*)&detour_piIsEnemy, (void**)&orig_piIsEnemy, "isEnemy");
    OrdHook(kCharSelectedRva, (void*)&detour_charSelected, (void**)&orig_charSelected, "characterSelected");
    if (kSneakClickRet != 0) OrdHook(kSneakTestRva, (void*)&detour_sneakTest, (void**)&orig_sneakTest, "sneakingTest");
    else g_ordWhy += " sneakingTest:no-ret-row";
    OrdHook(kShowMenuRva, (void*)&detour_showMenu, (void**)&orig_showMenu, "showContextMenu");
    OrdHook(kMenuFillRva, (void*)&detour_menuFill, (void**)&orig_menuFill, "menuFill");
    if (kMenuEnemyRet == 0) g_ordWhy += " menuEnemySite:no-ret-row";
    if (kOrdHandCharRva == 0) g_ordWhy += " handGetCharacter:no-row";
    if (g_ordHooks == 5 && kMenuEnemyRet != 0 && kOrdHandCharRva != 0)
        DebugLog("[POLICY] team orders: 5 of 5 hooks installed (PlayerInterface::isEnemy, characterSelected, the sneaking test at the right-click's call site, showContextMenu, the menu's fill; the menu builder's isEnemy site and hand::getCharacter found) - a teammate's character is offered what one's own character is offered");
    else ErrorLog("[POLICY] team orders: " + PN((long long)g_ordHooks) + " of 5 hooks installed (" + g_ordWhy + ") - a teammate's character may still be offered an attack");
}
std::string TeamOrdersTokens()
{
    return " teamOrders[hooks,cells,enemyAsked,enemyForced,clicks,sneakForced,menus,removed,menuMarks,forFound,replaced,peerFound,peerMenus,peerTalkHidden,cageLiftOffered,cageLiftAdded]=" + PN((long long)g_ordHooks) + "," + PN((long long)g_ordHeld)
         + "," + PN(g_ordEnemyAsked) + "," + PN(g_ordEnemyForced) + "," + PN(g_ordClicks) + "," + PN(g_ordSneakForced) + "," + PN(g_ordMenus) + "," + PN(g_ordRemoved)
         + "," + PN(g_ordMenuMarks) + "," + PN(g_ordForFound) + "," + PN(g_ordReplaced)
         + "," + PN(g_ordPeerFound) + "," + PN(g_ordPeerMenus) + "," + PN(g_ordPeerTalkHidden)
         + "," + PN(g_ordLiftOffered) + "," + PN(g_ordLiftAdded)
         + " ownOnlySmash[blowRefused,jobEnded,menuHidden]=" + PN(g_blowRefusedHit) + "," + PN(g_blowRefusedJob) + "," + PN(g_menuShutHidden);
}
}   // namespace

/* ---- T-1167 piece 1 (owner 1633 / 1634 / 1635): THE PLAYER TRADE WINDOW - THE RIGHT-CLICK ENTRY, ITS LABEL AND THE CLICK ----------
   One trade system with every other player whose characters are not hostile, teammates included (1633); the approved mock-up is
   src/common/tradewin.h's words, the window tradewin.cpp. Pure rules: src/common/teamorders.h (TradeOffered, TradeFillAdds,
   TradeToFront, TradeLabel, InTradeRange, TradeClick). The sites (Steam 1.0.65 addresses; build/decomp_*.txt):
     THE ENTRY: the menu's fill 0x7A7440 (hooked above) - the list built for the clicked character (sub 0) of ANOTHER player (its
       faction a player's stand-in or coop-p<n> record, StandInSlotAnyPod), AWAKE (not knocked out +0x5B9, not dead +0x5BC, not down
       - the mod's one downed predicate IsDownedCharacter) and not an enemy (PlayerInterface::isEnemy through its hooked entry, which
       answers no for a teammate) gets order 26 when it lacks it, through the engine's own list add (lektor<int> push 0xEE210: count
       +8, capacity +0xC, array +0x10, grows by doubling; row LektorIntPushBack), moved to the front. The fill copies the list into
       an ordered set (0x7A7440 :150-230), so the menu shows its entries by number either way.
     THE LABEL: the order's word 0x79A730 (std::string* (out, task, target); its only caller is the fill, :274; row
       ContextMenu_orderLabel) - order 26 on another player's AWAKE character reads 'Trade' (owner 1634), written in place over the
       engine's answer (its 'Loot' word, DAT_141713b84 :249: a stand-in faction has no player interface); knocked out the engine's
       word stays. The word is English, as the approved mock-up (the engine's own 'Trade' passes its translation, 0x1400A9580).
     THE CLICK: the order pre-check 0x5D0EB0 (char (actor, task, target), 1 = refused; row Character_orderPreCheck) - giveOrder
       0x5D1640 asks it first and gives nothing and clears nothing when it answers 1 (decomp_5d1640.txt:28-50). Order 26 from this
       player's own character to another player's awake, not-hostile character answers 1 and opens the TRADE window, or shows
       "Out of trading range" (the game's own words) when the two stand further apart on the ground (x, z) than the engine's trade
       range: the squared distance against its own constant (0x70C6C0 :67 / :93-95, DAT_1416878B4 = 1000000.0, i.e. 1000 units;
       row TradeRangeSq, read live, logged once). Everything else - a knocked-out character's loot road included - is the
       engine's own pre-check. Main thread only (another thread's ask is the engine's).
     THE FALLBACK: an awake player's character reaching the engine's window 0x790D00 by any other road (site 3 above,
       swaccess::WindowFor kTradeWin) takes the same decision (TradeDivertAwake): the TRADE window, the range words, or none.
   PIECE 2: the window opens on the clicking game, which asks the other player's game through the world server (TRADE 94,
   src/common/tradewire.h; tradewin.cpp); that game answers through PolicyTradeAsked below. */
namespace {
unsigned long long kLektorIntPushRva = 0; static AddrReg kLektorIntPushRva_reg("LektorIntPushBack", &kLektorIntPushRva);          /* Steam_1.0.65 0xEE210, 1.0.68 0xEE250 */
unsigned long long kOrderLabelRva = 0;    static AddrReg kOrderLabelRva_reg("ContextMenu_orderLabel", &kOrderLabelRva);           /* Steam_1.0.65 0x79A730, 1.0.68 0x79B2D0 */
unsigned long long kOrderPreCheckRva = 0; static AddrReg kOrderPreCheckRva_reg("Character_orderPreCheck", &kOrderPreCheckRva);    /* Steam_1.0.65 0x5D0EB0, 1.0.68 0x5D1940 */
unsigned long long kTradeRangeSqRva = 0;  static AddrReg kTradeRangeSqRva_reg("TradeRangeSq", &kTradeRangeSqRva);                 /* Steam_1.0.65 0x16878B4, 1.0.68 0x16888B4 (ro) */
unsigned long long kTrAddOrderRva = 0;    static AddrReg kTrAddOrderRva_reg("AddOrder", &kTrAddOrderRva);                         /* Steam_1.0.65 0x5D1640 - the lever's giveOrder */
unsigned long long kTrAddOrderArgRva = 0; static AddrReg kTrAddOrderArgRva_reg("AddOrderArgGlobal", &kTrAddOrderArgRva);          /* Steam_1.0.65 0x2246C68 - its 7th argument */
typedef void (*LektorIntPushFn)(void* list, int value);
typedef void* (*OrderLabelFn)(void* out, int task, void* target);
typedef char (*OrderPreCheckFn)(void* actor, int task, void* target);
typedef void (*TrAddOrderFn)(void* who, void* a2, int taskType, void* target, char shift, char clearOld, unsigned long long a7);
OrderLabelFn orig_orderLabel = 0;
OrderPreCheckFn orig_orderPreCheck = 0;
int g_trHooks = 0;
std::string g_trWhy = "not tried";
const size_t kTrKo = 0x5B9, kTrDead = 0x5BC;           /* Character: knocked out / dead bytes (hire.cpp KoDeadPod) */
const size_t kTrStrSize = 0x10, kTrStrCap = 0x18;      /* the engine's std::string: text inline under 16, else a pointer at +0 */
volatile LONG64 g_trMenuAsked = 0, g_trMenuOffered = 0, g_trAdded = 0, g_trAddFault = 0, g_trLabels = 0, g_trLabelFault = 0;
volatile LONG64 g_trPrechecks = 0, g_trWindow = 0, g_trRefused = 0, g_trEngine = 0, g_trOffMain = 0, g_trDiverts = 0, g_trDivertNone = 0, g_trDivertLoot = 0, g_trMenuNoOwnSel = 0;
int g_trSaid = 0, g_trUnsaid = 0;
int g_trLast = -1;                                     /* the last decision (swteamord::kClick*), -1 none - the lever reads it */
float g_trRangeSq = 0.0f;
int g_trRangeRead = 0;                                 /* 0 not yet, 1 read, -1 no row / unreadable */

/* what the trade decisions read about one character (MAIN THREAD) */
struct TrFacts { int character; int slot; int other; int teammate; int awake; int enemy; unsigned int uid; int stance; int you; int them; int engine; };   /* T-1406: stance (1 read from the PLAYERS tab, 0 no row, -1 off main), you / them (nametag levels), engine (isEnemy, -1 unread) */
int TrTypeFacPod(void* obj, int* type, void** fac)
{
    *type = -1; *fac = 0;
    __try
    {
        void** vt = *(void***)obj;
        if (!Plaus(vt)) return 0;
        *type = ((int (*)(void*))vt[0x20 / 8])(obj);
        *fac = ((void* (*)(void*))vt[0x58 / 8])(obj);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *type = -1; *fac = 0; return 0; }
}
int TrKoDeadPod(void* ch, int* ko, int* dead)
{
    __try { const unsigned char* p = (const unsigned char*)ch; *ko = p[kTrKo] != 0 ? 1 : 0; *dead = p[kTrDead] != 0 ? 1 : 0; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *ko = 1; *dead = 1; return 0; }
}
int TrIsEnemyCallPod(void* pi, void* ch, int* ans)
{
    __try { *ans = ((PiIsEnemyFn)(g_base + (uintptr_t)kPiIsEnemyRva))(pi, ch) != 0 ? 1 : 0; return 1; }   /* the hooked entry: a teammate is no enemy */
    __except (EXCEPTION_EXECUTE_HANDLER) { *ans = 1; return 0; }
}
int TrIsEnemyPod(void* ch, int* ans)
{
    *ans = 1;
    void* pi = 0;
    if (kPiIsEnemyRva == 0 || g_base == 0 || IsPlayerFieldPod((void*)coop::LocalPlayerFaction(), &pi) != 1 || !Plaus(pi)) return 0;
    return TrIsEnemyCallPod(pi, ch, ans);
}
/* T-1406 (T2524 L4, F1206): THE hostile answer for ANOTHER player's character (f filled by TrFactsOf, f->other == 1), shared by the
   menu's Trade and Invite offers, Trade's word, Trade's click, Invite's click and the other game's ASKED: the stance the PLAYERS tab
   shows (swteamord::PeerHostile - Trade and Invite: either side hostile, F1214), the engine's isEnemy only when the tab has
   no row for that player or off the main thread. Fills f->stance / you / them / engine for the decision lines. 1 = hostile. */
int TrPeerHostile(void* who, TrFacts* f, int kind)
{
    int e = 1;
    f->engine = TrIsEnemyPod(who, &e) == 1 ? e : -1;   /* the hooked entry (a teammate is no enemy); unread = an enemy */
    int you = nametag::kUnknown, them = nametag::kUnknown, mate = 0;
    const unsigned long m = coop::StoreMainThreadId();
    f->stance = (m != 0 && ::GetCurrentThreadId() == (DWORD)m) ? coop::PlayersTabStance(f->slot, &you, &them, &mate) : -1;
    f->you = you; f->them = them;
    return swteamord::PeerHostile(kind, f->stance == 1, f->teammate != 0 || mate != 0, you == nametag::kHostile, them == nametag::kHostile, e != 0) ? 1 : 0;
}
/* the stance values a decision used, for the [TRADE] / [INVITE] lines */
std::string TrStanceText(const TrFacts& f)
{
    return " stance: tab=" + PN((long long)f.stance) + " you=" + PN((long long)f.you) + " them=" + PN((long long)f.them)
         + " (0 ally, 1 neutral, 2 hostile, -1 unread) engineEnemy=" + PN((long long)f.engine);
}
int TrPosPod(void* obj, float* pos)
{
    __try { void** vt = *(void***)obj; float v[3] = { 0, 0, 0 }; ((void (*)(void*, float*))vt[0x40 / 8])(obj, v); pos[0] = v[0]; pos[1] = v[1]; pos[2] = v[2]; return 1; }   /* vt+0x40 getPosition */
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int TrRangeSqPod(float* out)
{
    __try { *out = *(const float*)(g_base + (uintptr_t)kTradeRangeSqRva); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *out = 0.0f; return 0; }
}
/* the engine's trade range constant, read once and logged once (0 = no row or unreadable: never in range) */
float TrRangeSq()
{
    if (g_trRangeRead != 0) return g_trRangeSq;
    float v = 0.0f;
    g_trRangeRead = (kTradeRangeSqRva != 0 && g_base != 0 && TrRangeSqPod(&v) == 1) ? 1 : -1;
    g_trRangeSq = g_trRangeRead == 1 ? v : 0.0f;
    char b[96];
    _snprintf(b, sizeof b, "%.1f (squared; %.1f units on the ground)", (double)g_trRangeSq, g_trRangeSq > 0.0f ? std::sqrt((double)g_trRangeSq) : 0.0);
    b[sizeof b - 1] = 0;
    DebugLog(std::string("[TRADE] the engine's trade range constant (row TradeRangeSq) = ") + (g_trRangeRead == 1 ? std::string(b) : std::string("NOT READ - every trade click reads out of range")));
    return g_trRangeSq;
}
/* who: its player slot when it is ANOTHER player's character, its awake state and (wantEnemy) the engine's isEnemy answer */
void TrFactsOf(void* who, bool wantEnemy, TrFacts* f)
{
    f->character = 0; f->slot = -1; f->other = 0; f->teammate = 0; f->awake = 0; f->enemy = 1; f->uid = 0;
    f->stance = 0; f->you = nametag::kUnknown; f->them = nametag::kUnknown; f->engine = -1;
    if (!Plaus(who)) return;
    int type = -1; void* fac = 0;
    if (TrTypeFacPod(who, &type, &fac) != 1 || type != 1) return;
    f->character = 1;
    const int me = coop::MySlotForWire();
    const int s = StandInSlotAnyPod(fac);
    f->slot = s;
    f->other = (me >= 0 && s >= 0 && s != me) ? 1 : 0;
    if (f->other == 0) return;
    f->teammate = coop::TeamSameAnyThread(me, s) ? 1 : 0;
    int ko = 1, dead = 1;
    TrKoDeadPod(who, &ko, &dead);
    f->awake = (ko == 0 && dead == 0 && !coop::IsDownedCharacter((::Character*)who)) ? 1 : 0;
    if (wantEnemy) f->enemy = TrPeerHostile(who, f, swteamord::kHostileForTrade);   /* T-1406: the PLAYERS tab's stance, either side */
    f->uid = coop::FindSpawnedUid(who);
}
/* the actor is this game's player's own character (its faction holds the player interface) */
int TrActorOwn(void* actor)
{
    int type = -1; void* fac = 0; void* pi = 0;
    if (!Plaus(actor) || TrTypeFacPod(actor, &type, &fac) != 1 || type != 1) return 0;
    return (IsPlayerFieldPod(fac, &pi) == 1 && pi != 0) ? 1 : 0;
}
int TrInRange(void* a, void* b, int* read)
{
    float pa[3], pb[3];
    *read = (TrPosPod(a, pa) == 1 && TrPosPod(b, pb) == 1) ? 1 : 0;
    return (*read == 1 && swteamord::InTradeRange(pa[0], pa[2], pb[0], pb[2], TrRangeSq())) ? 1 : 0;
}
void TrSay(const std::string& line)
{
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlTrSaid, "[POLICY] tr line", LogKindKey(line), 0)) == kLogGateDrop) { ++g_trUnsaid; return; }
    ++g_trSaid;
    RateLogOut(sw_qd, line);
}
/* the decision for order 26 from `actor` on `target`, acted on: the window opened, or the range words shown. MAIN THREAD. `road` =
   "precheck" or "divert". Returns swteamord::kClick*. */
int TrDecideAndAct(void* actor, void* target, int task, const char* road)
{
    TrFacts f;
    TrFactsOf(target, true, &f);
    const int own = TrActorOwn(actor);
    int posRead = 0;
    const int inRange = (own != 0 && f.other != 0 && f.awake != 0 && f.enemy == 0) ? TrInRange(actor, target, &posRead) : 0;
    const int d = swteamord::TradeClick(task, own != 0, f.other != 0, f.awake != 0, f.enemy != 0, inRange != 0);
    g_trLast = d;
    int opened = 0;
    if (d == swteamord::kClickWindow) opened = coop::TradeWinOpen(actor, target, f.slot);
    else if (d == swteamord::kClickRefused) coop::StoreShowPlayerLine(swtrade::OutOfRange());
    if (f.other != 0 || std::strcmp(road, "divert") == 0)
        TrSay("[TRADE] " + std::string(road) + " task=" + PN((long long)task) + " actor=" + PN((long long)coop::FindSpawnedUid(actor)) + " target=" + PN((long long)f.uid)
              + " awake=" + PN((long long)f.awake) + " enemy=" + PN((long long)f.enemy) + " range=" + PN((long long)inRange) + " -> " + swteamord::ClickWord(d)
              + " (own actor=" + PN((long long)own) + " slot=" + PN((long long)f.slot) + " teammate=" + PN((long long)f.teammate)
              + (d == swteamord::kClickWindow ? std::string(" window ") + (opened == 1 ? "opened" : opened == 2 ? "already open" : "NOT opened") : std::string())
              + (d == swteamord::kClickRefused ? std::string(posRead ? " - 'Out of trading range' shown" : " - a position did not read; 'Out of trading range' shown") : std::string()) + ";"
              + TrStanceText(f) + ")");
    return d;
}

/* T-1167 fold (review LOW): one of this player's OWN characters is selected - the click roads give the order from a selected
   character of this player's faction only (0x7FA870 :150-169), so a teammate's selected character alone would get an entry that
   does nothing. Shared by Trade's and Invite's menu offers (T-1406). */
int TrOwnSelected()
{
    void* sel[32];
    const int ns = coop::SelectedCharacters(sel, 32);
    int own = 0;
    for (int i = 0; i < ns && own == 0; ++i) own = TrActorOwn(sel[i]);
    return own;
}
/* THE ENTRY: called by showMenu's detour for the clicked character - 1 = its list gets order 26 */
int TradeMenuOffer(void* who)
{
    TrFacts f;
    TrFactsOf(who, true, &f);   /* T-1406 (T2524 L4): the enemy answer is the PLAYERS tab's stance, either side (TrPeerHostile) */
    if (f.other == 0) return 0;
    ::InterlockedIncrement64(&g_trMenuAsked);
    if (f.awake == 0) return 0;
    if (!swteamord::TradeOffered(true, true, f.enemy != 0)) return 0;
    const int own = TrOwnSelected();
    if (own == 0) { ::InterlockedIncrement64(&g_trMenuNoOwnSel); return 0; }
    ::InterlockedIncrement64(&g_trMenuOffered);
    return 1;
}
/* the list (the fill's lektor<int>): 26 added through the engine's own list add when it lacks it, then moved to the front; the
   lever's 'shown' capture updated. 1 added, 0 not needed, -1 no row or a fault. Never faults. */
int TradeFillPod(void* list)
{
    if (kLektorIntPushRva == 0 || g_base == 0) return -1;
    __try
    {
        int n = (int)*(unsigned*)((char*)list + kListCount);
        int* d = *(int**)((char*)list + kListData);
        if (n < 0 || n > 4096 || (n > 0 && !Plaus(d))) return -1;
        if (!swteamord::TradeFillAdds(true, d, n)) return 0;
        ((LektorIntPushFn)(g_base + (uintptr_t)kLektorIntPushRva))(list, swteamord::kLoot);
        n = (int)*(unsigned*)((char*)list + kListCount);   /* read again: the add may have moved the array */
        d = *(int**)((char*)list + kListData);
        if (n <= 0 || n > 4096 || !Plaus(d)) return -1;
        swteamord::TradeToFront(d, n);
        if (g_capOn != 0) { g_capShownN = 0; for (int i = 0; i < n && i < 64; ++i) g_capShown[g_capShownN++] = d[i]; }
        ::InterlockedIncrement64(&g_trAdded);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { ::InterlockedIncrement64(&g_trAddFault); return -1; }
}
/* T-1695: PICK UP ON A PERSON IN A TEAMMATE'S CAGE (swteamord::CageLiftOffered). Read as the menu builder reads them: the selected
   character is the last of this player's own in the selection, and any of those carrying somebody hides the entry. An unread byte
   counts against the entry. MAIN THREAD. */
int CageLiftReadPod(void* who, void* const* sel, int n, int* carriable, int* carries)
{
    __try
    {
        const char* race = *(const char* const*)((const char*)who + kOrdRace);
        *carriable = Plaus(race) && race[kRaceCarriable] != 0 ? 1 : 0;
        for (int i = 0; i < n; ++i) if (((const char*)sel[i])[kOrdCarrying] != 0) *carries = 1;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int CageLiftOffer(void* who)
{
    if (g_ordHeld == 0 || TeammateObjPod(coop::CageHolding(who), 0) == 0) return 0;
    void* sel[512];   /* the selection walk's own limit */
    const int ns = coop::SelectedCharacters(sel, 512);
    int own = 0, carriable = 0, carries = 0;
    for (int i = 0; i < ns; ++i) if (TrActorOwn(sel[i]) != 0) sel[own++] = sel[i];
    if (CageLiftReadPod(who, sel, own, &carriable, &carries) == 0) return 0;
    if (!swteamord::CageLiftOffered(true, carriable != 0, own > 0, own > 0 && sel[own - 1] == who, carries != 0)) return 0;
    ::InterlockedIncrement64(&g_ordLiftOffered);
    return 1;
}
/* 225 added through the engine's own list add when the list lacks it: 1 added, 0 not needed, -1 no row or a fault. Never faults. */
int CageLiftFillPod(void* list)
{
    if (kLektorIntPushRva == 0 || g_base == 0) return -1;
    __try
    {
        const int n = (int)*(unsigned*)((char*)list + kListCount);
        const int* d = *(int**)((char*)list + kListData);
        if (n < 0 || n > 4096 || (n > 0 && !Plaus(d))) return -1;
        if (!swteamord::CageLiftFillAdds(true, d, n)) return 0;
        ((LektorIntPushFn)(g_base + (uintptr_t)kLektorIntPushRva))(list, swteamord::kCarry);
        if (g_capOn != 0 && g_capShownN < 64) g_capShown[g_capShownN++] = swteamord::kCarry;   /* the list as MenuListPod captured it, and this one */
        ::InterlockedIncrement64(&g_ordLiftAdded);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* THE LABEL: 'Trade' written over the engine's answer in place (its capacity always holds 5 letters: 15 inline at least) */
int TrLabelWritePod(void* out, const char* w, size_t n)
{
    __try
    {
        char* s = (char*)out;
        const unsigned long long cap = *(const unsigned long long*)(s + kTrStrCap);
        char* buf = cap >= 16 ? *(char**)s : s;
        if (cap < (unsigned long long)n || !Plaus(buf)) return 0;
        std::memcpy(buf, w, n); buf[n] = 0;
        *(unsigned long long*)(s + kTrStrSize) = (unsigned long long)n;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void* detour_orderLabel(void* out, int task, void* target)
{
    void* const r = orig_orderLabel(out, task, target);
    if (swteamord::InviteLabelled(task)) { if (out != 0) InviteLabelPod(out); return r; }   /* T-1406: 'Invite to faction' (the engine's word for the number is "") */
    if (task != swteamord::kLoot || target == 0 || out == 0) return r;
    TrFacts f;
    TrFactsOf(target, true, &f);   /* T-1167 fold (review LOW): the isEnemy answer too - an enemy keeps the engine's word, as the entry and the click */
    if (swteamord::TradeLabel(task, f.character != 0, f.other != 0, f.awake != 0, f.enemy != 0) != swteamord::kLabelTrade) return r;
    const char* w = swteamord::TradeWord();
    if (TrLabelWritePod(out, w, std::strlen(w)) == 1) ::InterlockedIncrement64(&g_trLabels);
    else ::InterlockedIncrement64(&g_trLabelFault);
    return r;
}
/* THE CLICK */
char detour_orderPreCheck(void* actor, int task, void* target)
{
    if (task != swteamord::kLoot || actor == 0 || target == 0) return orig_orderPreCheck(actor, task, target);
    const unsigned long m = coop::StoreMainThreadId();
    if (m == 0 || ::GetCurrentThreadId() != (DWORD)m) { ::InterlockedIncrement64(&g_trOffMain); return orig_orderPreCheck(actor, task, target); }
    ::InterlockedIncrement64(&g_trPrechecks);
    const int d = TrDecideAndAct(actor, target, task, "precheck");
    if (d == swteamord::kClickEngine) { ::InterlockedIncrement64(&g_trEngine); return orig_orderPreCheck(actor, task, target); }
    ::InterlockedIncrement64(d == swteamord::kClickWindow ? &g_trWindow : &g_trRefused);
    return (char)1;   /* no order given, nothing cleared (giveOrder stops at a refusal) */
}
int TrHook(unsigned long long rva, void* detour, void** orig, const char* what)
{
    if (rva == 0) { g_trWhy += std::string(" ") + what + ":no-row"; return 0; }
    if (coop::AddHook((void*)(g_base + (uintptr_t)rva), detour, orig) != coop::SUCCESS) { g_trWhy += std::string(" ") + what + ":hook-failed"; return 0; }
    ++g_trHooks;
    return 1;
}
void InstallTradeHooks()
{
    g_trWhy.clear();
    TrHook(kOrderLabelRva, (void*)&detour_orderLabel, (void**)&orig_orderLabel, "orderLabel");
    TrHook(kOrderPreCheckRva, (void*)&detour_orderPreCheck, (void**)&orig_orderPreCheck, "orderPreCheck");
    if (kLektorIntPushRva == 0) g_trWhy += " listAdd:no-row";
    if (kTradeRangeSqRva == 0) g_trWhy += " tradeRange:no-row";
    if (g_trHooks == 2 && kLektorIntPushRva != 0 && kTradeRangeSqRva != 0)
        DebugLog("[POLICY] player trade: 2 of 2 hooks installed (the order's label, the order pre-check; the engine's list add and trade range found) - another player's awake, not-hostile character offers 'Trade', which opens the TRADE window");
    else ErrorLog("[POLICY] player trade: " + PN((long long)g_trHooks) + " of 2 hooks installed (" + g_trWhy + ") - the Trade entry or its window may be missing");
}
std::string TradeTokens()
{
    return " trade[hooks,menuAsked,menuOffered,added,addFault,labels,labelFault,prechecks,window,refused,engine,offMain,diverts,divertNone,unsaid]="
         + PN((long long)g_trHooks) + "," + PN(g_trMenuAsked) + "," + PN(g_trMenuOffered) + "," + PN(g_trAdded) + "," + PN(g_trAddFault)
         + "," + PN(g_trLabels) + "," + PN(g_trLabelFault) + "," + PN(g_trPrechecks) + "," + PN(g_trWindow) + "," + PN(g_trRefused)
         + "," + PN(g_trEngine) + "," + PN(g_trOffMain) + "," + PN(g_trDiverts) + "," + PN(g_trDivertNone) + "," + PN((long long)g_trUnsaid)
         + " tradeFold[divertLoot,menuNoOwnSelected]=" + PN(g_trDivertLoot) + "," + PN(g_trMenuNoOwnSel)
         + coop::TradeWinReportToken();
}
/* THE FALLBACK (site 3): an awake player's character reached the engine's window by another road - the same decision, as order 26 */
int TradeDivertAwake(void* player, void* other)
{
    ::InterlockedIncrement64(&g_trDiverts);
    TrFacts f;
    TrFactsOf(other, false, &f);
    if (f.other == 0 || f.awake == 0) { ::InterlockedIncrement64(&g_trDivertLoot); return kTrDivertLoot; }   /* not awake by the trade's own test: the loot window */
    const unsigned long m = coop::StoreMainThreadId();
    if (m == 0 || ::GetCurrentThreadId() != (DWORD)m) { ::InterlockedIncrement64(&g_trDivertNone); return swteamord::kClickEngine; }
    const int d = TrDecideAndAct(player, other, swteamord::kLoot, "divert");
    if (d == swteamord::kClickEngine) ::InterlockedIncrement64(&g_trDivertNone);   /* no window at all: the engine's is skipped */
    return d;
}
/* the `team orders` lever's label of one order on `target`, through the label's hooked entry; "" unreadable. The engine's string is
   made in a raw buffer and read; a word of 16 letters or more is left on the engine's heap (TEST-ONLY lever: a few bytes a call). */
int TrLabelOfPod(int task, void* target, char* out, int cap)
{
    out[0] = 0;
    if (kOrderLabelRva == 0 || g_base == 0) return 0;
    unsigned char raw[32];
    std::memset(raw, 0, sizeof raw);
    *(unsigned long long*)(raw + kTrStrCap) = 15;
    __try
    {
        ((OrderLabelFn)(g_base + (uintptr_t)kOrderLabelRva))(raw, task, target);
        const unsigned long long n = *(const unsigned long long*)(raw + kTrStrSize), c = *(const unsigned long long*)(raw + kTrStrCap);
        const char* p = c >= 16 ? *(const char* const*)raw : (const char*)raw;
        if (!Plaus(p) || n >= (unsigned long long)cap) return 0;
        std::memcpy(out, p, (size_t)n); out[n] = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return -1; }
}
std::string TrLabelsOf(const int* t, int n, void* target)
{
    if (t == 0 || n <= 0 || target == 0) return "none";
    std::string s;
    for (int i = 0; i < n; ++i)
    {
        char w[96];
        const int ok = TrLabelOfPod(t[i], target, w, (int)sizeof w);
        if (i) s += ",";
        s += PN((long long)t[i]) + ":" + (ok == 1 ? std::string(w) : ok < 0 ? std::string("FAULTED") : std::string("?"));
    }
    return s;
}
/* the lever's giveOrder: shift 0, the old orders cleared, as a plain right-click order (medical.cpp PlayerOrderGivePod). 1 given, -1 faulted */
int TrGiveOrderPod(void* actor, void* target)
{
    __try
    {
        const unsigned long long a7 = *(const unsigned long long*)(g_base + (uintptr_t)kTrAddOrderArgRva);
        ((TrAddOrderFn)(g_base + (uintptr_t)kTrAddOrderRva))(actor, 0, swteamord::kLoot, target, 0, 1, a7);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
}   // namespace

/* ---- T-1406 (owner 1757, mock-up 1758): 'INVITE TO FACTION' IN THE RIGHT-CLICK MENU ON ANOTHER PLAYER'S CHARACTER ---------------
   The PLAYERS tab's INVITE TO FACTION, offered on the character itself. Pure rules: src/common/teamorders.h (kInviteOrder,
   InviteOffered, InviteFillAdds, InviteLabelled, InviteWord, InviteCaught). The sites (Steam 1.0.65 addresses; build/decomp_*.txt):
     THE ENTRY: the menu's fill 0x7A7440 (hooked above, the same detour as Trade's) - the clicked character's list (sub 0) gets the
       mod-chosen number kInviteOrder (0x1406, unused by the engine) through the engine's list add 0xEE210, only when Trade's own
       checks passed (TradeMenuOffer: another player's, awake, not an enemy, one of this player's own characters selected), the
       PLAYERS tab's own rule would show INVITE TO FACTION for that player (playerstab.cpp PlayersTabInvites: teamscreens.h ViewFor
       .right == kActInvite - online, in no faction of players, this player not a mere member), and all three hooks are in.
     THE WORD: the order's word 0x79A730 (Trade's detour, never a second hook) - 'Invite to faction' (17 letters, more than the 15
       an inline string holds) set through the engine's own string assign 0x69CD0 (row StdString_assign).
     THE CLICK: newPlayerTask 0x7F9AB0 (row PlayerInterface_newPlayerTask; the menu's click 0x7A7370 calls it with the button's number
       and the menu's target hand +0xA8) - the number is caught and never passed on (it would reach the task table 0x281F90, which
       adds an empty row): the hand's character's player is sent the tab's own invitation (PlayersTabInviteSend -> Request "invite",
       as INVITE TO FACTION's press), then the menu is closed as 0x7F9AB0 closes it: showContextMenu(pi + 0x48, 0, 0), then
       0x6E1D00(&ForgottenGUI) (row ForgottenGui_refreshSelected; decomp_6e1d00.txt / decomp_729040.txt: it hands the object whose
       hand the GUI keeps at +0x2C0 to the panel at +0x10's refresh 0x729040 - that panel's item box emptied and refilled for it).
   MAIN THREAD (the menu's build and its click). */
namespace {
unsigned long long kNewPlayerTaskRva = 0;  static AddrReg kNewPlayerTaskRva_reg("PlayerInterface_newPlayerTask", &kNewPlayerTaskRva);   /* Steam_1.0.65 0x7F9AB0, 1.0.68 0x7FA650 */
unsigned long long kStrAssignRva = 0;      static AddrReg kStrAssignRva_reg("StdString_assign", &kStrAssignRva);                         /* Steam_1.0.65 0x69CD0, 1.0.68 0x69D10 */
unsigned long long kGuiRefreshSelRva = 0;  static AddrReg kGuiRefreshSelRva_reg("ForgottenGui_refreshSelected", &kGuiRefreshSelRva);    /* Steam_1.0.65 0x6E1D00, 1.0.68 0x6E2050 */
unsigned long long kInvGuiRva = 0;         static AddrReg kInvGuiRva_reg("ForgottenGui", &kInvGuiRva);                                   /* Steam_1.0.65 0x2132750: the GUI object itself */
typedef void (*NewPlayerTaskFn)(void* pi, int task, void* hand, void* a4, void* a5, char a6);
typedef void* (*StrAssignFn)(void* str, const char* text, unsigned long long n);
typedef void (*GuiRefreshSelFn)(void* gui);
NewPlayerTaskFn orig_newPlayerTask = 0;
int g_invHooks = 0;                                    /* the click hook (the entry and the word ride the menu's and Trade's) */
std::string g_invWhy = "not tried";
const size_t kInvHandType = 8;                         /* hand: its type (+8), 1 = a character (0x7F9AB0 reads the same field) */
volatile LONG64 g_invAsked = 0, g_invOffered = 0, g_invNoTrade = 0, g_invNoRule = 0, g_invNoHooks = 0, g_invAdded = 0, g_invAddFault = 0;
volatile LONG64 g_invLabels = 0, g_invLabelFault = 0, g_invClicks = 0, g_invSent = 0, g_invNotSent = 0, g_invNoTarget = 0, g_invCloseFault = 0;
int g_invSaid = 0, g_invUnsaid = 0;

void InvSay(const std::string& line)
{
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlInvSaid, "[POLICY] inv line", LogKindKey(line), 0)) == kLogGateDrop) { ++g_invUnsaid; return; }
    ++g_invSaid;
    RateLogOut(sw_qd, line);
}
/* every piece the entry needs is in: the menu's build and fill hooks, Trade's word hook, the click hook, and the engine functions */
bool InviteHooksAll()
{
    return orig_showMenu != 0 && orig_menuFill != 0 && orig_orderLabel != 0 && orig_newPlayerTask != 0 && g_invHooks == 1
        && kLektorIntPushRva != 0 && kStrAssignRva != 0 && kGuiRefreshSelRva != 0 && kInvGuiRva != 0 && kShowMenuRva != 0 && kOrdHandCharRva != 0 && g_base != 0;
}
/* T-1406 (T2516 leg 4, log only): the engine's own isEnemy answer under the hook (the hook says 'no' only for a teammate). -1 unread.
   Never faults. MAIN THREAD. */
int InvEngineEnemyPod(void* who)
{
    void* pi = 0;
    if (orig_piIsEnemy == 0 || IsPlayerFieldPod((void*)coop::LocalPlayerFaction(), &pi) != 1 || !Plaus(pi)) return -1;
    __try { return orig_piIsEnemy(pi, who) != 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* T-1406 (T2516 leg 4, log only): the menu check's own enemy answer (the hooked entry Trade's check reads, `menuEnemy`), the engine's
   answer under it, the TEST peace switch, and the clicked character's faction against the factions `relate @slot:<n>` and
   `relate @peer` name, with this player's standing towards the character's own faction (the same inserting accessor the engine's
   enemy test reads). MAIN THREAD (the menu's build). */
std::string InvEnemyFactionText(void* who, int slot, int menuEnemy)
{
    int type = -1; void* fv = 0;
    TrTypeFacPod(who, &type, &fv);
    ::Faction* f = Plaus(fv) ? (::Faction*)fv : 0;
    ::Faction* me = coop::LocalPlayerFaction();
    ::Faction* rs = slot >= 0 ? coop::RelationsFactionFromWire(coopslot::SlotWire(slot, std::string())) : 0;
    ::Faction* rp = coop::PeerFaction();
    float v = 0.0f; unsigned fl = 0u;
    const int read = (f != 0 && Plaus(me)) ? coop::RelationsTheirSideRaw(me, f, &v, &fl) : 0;
    char b[48];
    _snprintf(b, sizeof b, "%.1f", (double)v);
    b[sizeof b - 1] = 0;
    return " enemy: menu=" + PN((long long)menuEnemy) + " engine=" + PN((long long)InvEngineEnemyPod(who)) + " peace=" + PN((long long)(coop::PeaceOnAnyThread() ? 1 : 0))
         + "; faction: target='" + (f != 0 ? coop::RelationsWireSid(f) : std::string("(none)")) + "'"
         + " relate@slot:" + PN((long long)slot) + "='" + (Plaus(rs) ? coop::RelationsWireSid(rs) : std::string("(none)")) + "' same=" + PN((long long)((f != 0 && f == rs) ? 1 : 0))
         + " relate@peer='" + (Plaus(rp) ? coop::RelationsWireSid(rp) : std::string("(none)")) + "' same=" + PN((long long)((f != 0 && f == rp) ? 1 : 0))
         + "; me->target faction=" + (read == 1 ? std::string(b) + " flags=" + PN((long long)fl) : std::string("unread"));
}
/* THE ENTRY: called by showMenu's detour for the clicked character (sub 0) - 1 = its list gets the entry (*slot = that player).
   Another player's character only (an NPC or this player's own says nothing); one [INVITE] line per decision on one. */
int InviteMenuOffer(void* who, LONG* slot)
{
    *slot = -1;
    TrFacts f;
    TrFactsOf(who, false, &f);
    if (f.other == 0) return 0;
    ::InterlockedIncrement64(&g_invAsked);
    /* T-1406 (T2524 L4, owner 1758 a; F1214): the menu's own checks - awake, NEITHER side hostile as the PLAYERS tab shows it
       (TrPeerHostile; the tab's rule below answers the same, teamscreens.h InviteStanceAllows), one of this player's own characters
       selected */
    const int hostile = TrPeerHostile(who, &f, swteamord::kHostileForInvite);
    const int own = (f.awake != 0 && hostile == 0) ? TrOwnSelected() : 0;
    const int menuChecks = (f.awake != 0 && hostile == 0 && own != 0) ? 1 : 0;
    const bool hooks = InviteHooksAll();
    const int tab = (menuChecks != 0 && hooks) ? coop::PlayersTabInvites(f.slot) : 0;
    const bool offered = swteamord::InviteOffered(menuChecks != 0, tab != 0, hooks);
    if (offered) { ::InterlockedIncrement64(&g_invOffered); *slot = (LONG)f.slot; }
    else ::InterlockedIncrement64(menuChecks == 0 ? &g_invNoTrade : !hooks ? &g_invNoHooks : &g_invNoRule);
    const int e = f.engine;   /* the hooked isEnemy entry's answer (log only) */
    std::string why;
    if (offered) why = "'Invite to faction' offered";
    else if (menuChecks == 0) why = "not offered - the menu's checks failed (awake=" + PN((long long)f.awake) + " hostile=" + PN((long long)hostile) + "; else none of this player's own characters selected)";
    else if (!hooks) why = "not offered - " + PN((long long)g_invHooks) + " of 1 click hook in (" + g_invWhy + ") or a menu / word hook missing";
    else why = "not offered - the PLAYERS tab's rule shows no INVITE TO FACTION for that player (in a faction of players, offline, or this player a member)";
    InvSay("[INVITE] right-click on slot " + PN((long long)f.slot) + "'s character uid=" + PN((long long)f.uid) + ": " + why + " (teammate=" + PN((long long)f.teammate) + " trade=" + PN((long long)(g_menuTradeAdd != 0 ? 1 : 0)) + ";"
           + TrStanceText(f) + ";" + InvEnemyFactionText(who, f.slot, e) + ")");
    return offered ? 1 : 0;
}
/* the list (the fill's lektor<int>): the number added through the engine's own list add when it lacks it; the lever's 'shown'
   capture updated. 1 added, 0 not needed, -1 no row or a fault. Never faults. */
int InviteFillPod(void* list)
{
    if (kLektorIntPushRva == 0 || g_base == 0) return -1;
    __try
    {
        int n = (int)*(unsigned*)((char*)list + kListCount);
        int* d = *(int**)((char*)list + kListData);
        if (n < 0 || n > 4096 || (n > 0 && !Plaus(d))) return -1;
        if (!swteamord::InviteFillAdds(true, d, n)) return 0;
        ((LektorIntPushFn)(g_base + (uintptr_t)kLektorIntPushRva))(list, swteamord::kInviteOrder);
        n = (int)*(unsigned*)((char*)list + kListCount);   /* read again: the add may have moved the array */
        d = *(int**)((char*)list + kListData);
        if (g_capOn != 0 && n > 0 && n <= 4096 && Plaus(d)) { g_capShownN = 0; for (int i = 0; i < n && i < 64; ++i) g_capShown[g_capShownN++] = d[i]; }
        ::InterlockedIncrement64(&g_invAdded);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { ::InterlockedIncrement64(&g_invAddFault); return -1; }
}
/* THE WORD: 'Invite to faction' set through the engine's own string assign (it grows the string with the engine's allocator) */
int InviteLabelPod(void* out)
{
    if (kStrAssignRva == 0 || g_base == 0) { ::InterlockedIncrement64(&g_invLabelFault); return 0; }
    const char* w = swteamord::InviteWord();
    const unsigned long long n = (unsigned long long)std::strlen(w);
    __try
    {
        ((StrAssignFn)(g_base + (uintptr_t)kStrAssignRva))(out, w, n);
        ::InterlockedIncrement64(&g_invLabels);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { ::InterlockedIncrement64(&g_invLabelFault); return -1; }
}
/* the click's target: the character the menu's hand names (hand::getCharacter), 0 when it is not a character or does not read */
void* InvHandCharPod(void* hand)
{
    if (hand == 0 || kOrdHandCharRva == 0 || g_base == 0) return 0;
    __try
    {
        if (*(const int*)((const char*)hand + kInvHandType) != 1) return 0;
        typedef void* (*HandCharFn)(const void*);
        void* who = ((HandCharFn)(g_base + (uintptr_t)kOrdHandCharRva))(hand);
        return Plaus(who) ? who : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the engine's own closing steps of 0x7F9AB0: the menu closed (showContextMenu(pi + 0x48, 0, 0)), then 0x6E1D00(&ForgottenGUI) */
int InvClosePod(void* pi)
{
    if (pi == 0 || kShowMenuRva == 0 || kGuiRefreshSelRva == 0 || kInvGuiRva == 0 || g_base == 0) return 0;
    __try
    {
        ((ShowMenuFn)(g_base + (uintptr_t)kShowMenuRva))((char*)pi + kPiMenu, 0, 0);
        ((GuiRefreshSelFn)(g_base + (uintptr_t)kGuiRefreshSelRva))((void*)(g_base + (uintptr_t)kInvGuiRva));
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* THE CLICK */
void InviteClick(void* pi, void* hand)
{
    ::InterlockedIncrement64(&g_invClicks);
    void* who = InvHandCharPod(hand);
    TrFacts f;
    TrFactsOf(who, false, &f);
    const int slot = f.other != 0 ? f.slot : -1;   /* review fold: only the slot the click itself names - never an earlier menu's */
    std::string r;
    if (slot < 0) { ::InterlockedIncrement64(&g_invNoTarget); r = "not sent: the menu's target is not another player's character"; }
    else if (TrPeerHostile(who, &f, swteamord::kHostileForInvite) != 0)   /* T-1406 (T2524 L4): the menu's own answer, again at the click */
    { ::InterlockedIncrement64(&g_invNotSent); r = "not sent: a side between this player and slot " + PN((long long)slot) + " is hostile (" + TrStanceText(f) + ")"; }
    else
    {
        r = coop::PlayersTabInviteSend(slot);
        ::InterlockedIncrement64(r.compare(0, 3, "ok ") == 0 ? &g_invSent : &g_invNotSent);
    }
    const int closed = InvClosePod(pi);
    if (closed != 1) ::InterlockedIncrement64(&g_invCloseFault);
    InvSay("[INVITE] right-click 'Invite to faction' clicked: slot " + PN((long long)slot)
           + (slot >= 0 ? " (the menu's target uid=" + PN((long long)f.uid) + ")" : std::string(" (the menu's target did not read as another player's character)"))
           + " -> " + r + (closed == 1 ? std::string(" (menu closed)") : std::string(" (the menu's closing steps did not run: ") + (closed < 0 ? "FAULTED)" : "a row missing)")));
}
void detour_newPlayerTask(void* pi, int task, void* hand, void* a4, void* a5, char a6)
{
    if (!swteamord::InviteCaught(task)) { orig_newPlayerTask(pi, task, hand, a4, a5, a6); return; }
    InviteClick(pi, hand);   /* never passed on: the task table would add an empty row for the number */
}
void InstallInviteHooks()
{
    g_invWhy.clear();
    if (kNewPlayerTaskRva == 0) g_invWhy += " newPlayerTask:no-row";
    else if (coop::AddHook((void*)(g_base + (uintptr_t)kNewPlayerTaskRva), (void*)&detour_newPlayerTask, (void**)&orig_newPlayerTask) != coop::SUCCESS) g_invWhy += " newPlayerTask:hook-failed";
    else ++g_invHooks;
    if (kStrAssignRva == 0) g_invWhy += " stringAssign:no-row";
    if (kGuiRefreshSelRva == 0) g_invWhy += " guiRefresh:no-row";
    if (kInvGuiRva == 0) g_invWhy += " forgottenGui:no-row";
    if (InviteHooksAll())
        DebugLog("[POLICY] right-click invite: the click hook installed (newPlayerTask); the menu's build / fill and the order's word hooks in; the engine's list add, string assign and closing step found - another player's character the PLAYERS tab could invite offers 'Invite to faction'");
    else ErrorLog("[POLICY] right-click invite: NOT offered - " + PN((long long)g_invHooks) + " of 1 click hook (" + g_invWhy + "); menu build " + PN((long long)(orig_showMenu != 0 ? 1 : 0))
                  + ", fill " + PN((long long)(orig_menuFill != 0 ? 1 : 0)) + ", word " + PN((long long)(orig_orderLabel != 0 ? 1 : 0)));
}
std::string InviteTokens()
{
    return " invite[hooks,all,asked,offered,noTrade,noRule,noHooks,added,addFault,labels,labelFault,clicks,sent,notSent,noTarget,closeFault,unsaid]="
         + PN((long long)g_invHooks) + "," + PN((long long)(InviteHooksAll() ? 1 : 0)) + "," + PN(g_invAsked) + "," + PN(g_invOffered) + "," + PN(g_invNoTrade)
         + "," + PN(g_invNoRule) + "," + PN(g_invNoHooks) + "," + PN(g_invAdded) + "," + PN(g_invAddFault) + "," + PN(g_invLabels) + "," + PN(g_invLabelFault)
         + "," + PN(g_invClicks) + "," + PN(g_invSent) + "," + PN(g_invNotSent) + "," + PN(g_invNoTarget) + "," + PN(g_invCloseFault) + "," + PN((long long)g_invUnsaid);
}
}   // namespace

/* TEST-ONLY lever `tradetest order <targetUid> [actorUid] | status | press accept|cancel` (command_channel.cpp). order: the actor
   (actorUid, else the first selected character, else this game's first player character) is given order 26 on the target through
   the engine's own giveOrder 0x5D1640 - shift 0, the old orders cleared, as a plain right-click order - so the pre-check hook
   decides as for a click. MAIN THREAD. (This part of the file is already inside namespace coop.) */
std::string PolicyTradeTest(const std::string& args)
{
    std::istringstream is(args);
    std::string sub; is >> sub;
    if (sub == "status") return TradeWinStatus();
    if (sub == "press") { std::string w; is >> w; return TradeWinPress(w); }
    if (sub == "offer")
    {   /* T-1167 piece 2: offer <itemKey|name> <n> - the name may hold spaces; the last word is n */
        std::string rest; std::getline(is, rest);
        while (!rest.empty() && (rest[rest.size() - 1] == ' ' || rest[rest.size() - 1] == '\r' || rest[rest.size() - 1] == '\n' || rest[rest.size() - 1] == '\t')) rest.erase(rest.size() - 1);
        size_t b = 0; while (b < rest.size() && rest[b] == ' ') ++b;
        rest = rest.substr(b);
        const size_t sp = rest.rfind(' ');
        if (sp == std::string::npos) return "error tradetest offer: usage offer <itemKey|name> <n>";
        std::string item = rest.substr(0, sp);
        while (!item.empty() && item[item.size() - 1] == ' ') item.erase(item.size() - 1);
        return TradeWinOfferLever(item, rest.substr(sp + 1));
    }
    if (sub == "cats") { std::string t; is >> t; return TradeWinCatsLever(t); }
    if (sub == "drop") { std::string rest; std::getline(is, rest); return TradeWinDropLever(rest); }   /* T-1167 piece 3 build 4 */
    if (sub != "order") return "error tradetest: order <targetUid> [actorUid] | status | press accept|cancel | offer <itemKey|name> <n> | cats <n> | drop [x y]";
    unsigned int targetUid = 0, actorUid = 0;
    is >> targetUid;
    if (!(is >> actorUid)) actorUid = 0;
    if (EngineWritesBlocked()) return "error tradetest order: no world loaded";
    if (kTrAddOrderRva == 0 || kTrAddOrderArgRva == 0 || g_base == 0) return "error tradetest order: giveOrder is not in the address table (AddOrder / AddOrderArgGlobal)";
    if (g_trHooks != 2) return "error tradetest order: " + PN((long long)g_trHooks) + " of 2 trade hooks installed (" + g_trWhy + ")";
    void* target = targetUid != 0 ? (void*)FindSpawned(targetUid) : 0;
    if (target == 0) return "error tradetest order: no loaded character uid " + PN((long long)targetUid);
    {   /* T-1167 fold (review LOW): an NPC (or this player's own) target is refused - the lever never gives a real loot order there */
        TrFacts tf;
        TrFactsOf(target, false, &tf);
        if (tf.other == 0) return "error tradetest order: uid " + PN((long long)targetUid) + " is not another player's character - no order given";
    }
    void* actor = actorUid != 0 ? (void*)FindSpawned(actorUid) : FirstSelectedCharacter();
    if (actor == 0) actor = (void*)SpawnFirstPlayerCharacter();
    if (actor == 0) return "error tradetest order: no character of this game to give the order";
    const LONG64 pre0 = g_trPrechecks;
    g_trLast = -1;
    const int g = TrGiveOrderPod(actor, target);
    const std::string r = "tradetest order actor=" + PN((long long)FindSpawnedUid(actor)) + " target=" + PN((long long)targetUid)
                        + " prechecks+" + PN((long long)(g_trPrechecks - pre0)) + " last=" + (g_trLast < 0 ? std::string("none") : std::string(swteamord::ClickWord(g_trLast)))
                        + " windowOpen=" + (TradeWinIsOpen() ? "1" : "0");
    DebugLog("[TRADE] TEST-ONLY " + r + (g == 1 ? std::string() : std::string(" (giveOrder FAULTED)")));
    return (g == 1 ? "ok " : "error ") + r;
}

/* T-1167 piece 2: the other player's game asked (ASKED): may this game open the window for the asker's character `askerUid` (player
   `fromSlot`) and this player's own character `myUid`? The same facts as the click: the asker's character loaded here, of that
   player, awake and no enemy by this game's isEnemy; this player's own character loaded, its own and awake; the two in the engine's
   trade range on the ground. MAIN THREAD (tradewin.cpp's tick). */
int PolicyTradeAsked(unsigned askerUid, unsigned myUid, int fromSlot, void** mine, void** theirs)
{
    *mine = 0; *theirs = 0;
    void* t = askerUid != 0 ? (void*)FindSpawned(askerUid) : 0;
    void* m = myUid != 0 ? (void*)FindSpawned(myUid) : 0;
    if (t == 0) return tradew::kAnsGone;                                       /* the asker's character is not loaded here */
    if (m == 0 || TrActorOwn(m) == 0) return tradew::kAnsNotPlayers;           /* the named character is not this player's own */
    TrFacts f;
    TrFactsOf(t, true, &f);
    if (f.other == 0 || f.slot != fromSlot || f.enemy != 0) return tradew::kAnsNotPlayers;   /* not that player's, or an enemy here (piece 4: its own word) */
    int ko = 1, dead = 1;
    TrKoDeadPod(m, &ko, &dead);
    if (f.awake == 0 || ko != 0 || dead != 0 || coop::IsDownedCharacter((::Character*)m)) return tradew::kAnsGone;   /* either side is not awake */
    int posRead = 0;
    if (TrInRange(m, t, &posRead) == 0) return tradew::kAnsRange;
    *mine = m; *theirs = t;
    return tradew::kAnsOpen;
}

long long PolicyGroupTownHits(const char** why)
{
    if (why != 0) *why = g_groupWhy;
    return g_groupCells != 0 ? (long long)g_groupCells->hits : -1;
}
int PolicyTeammateSlot(void* faction)
{
    if (faction == 0 || !MineInTeam()) return -1;
    const int me = coop::MySlotForWire();
    const int s = StandInSlotAnyPod(faction);
    return (me >= 0 && s >= 0 && s != me && coop::TeamSameAnyThread(me, s)) ? s : -1;
}
int PolicyOtherPlayerSlot(void* faction) { return StandInSlotAnyPod(faction); }
int PolicyTeammateSlotIsMate(int slot)
{
    if (slot < 0 || !MineInTeam()) return 0;
    const int me = coop::MySlotForWire();
    return (me >= 0 && slot != me && coop::TeamSameAnyThread(me, slot)) ? 1 : 0;
}
int PolicyTeammateFactionList(void** out, int cap)
{
    if (!MineInTeam()) return 0;
    int n = 0;
    for (int k = 0; k < kOrdCells && n < cap; ++k)
    {
        void* f = g_ordCells[k];
        if (f != 0 && PolicyTeammateSlot(f) >= 0) out[n++] = f;
    }
    return n;
}
/* T-1242: is `b` a research bench - its vtable's +0x4B0 slot is ResearchBuilding::operate (row ResearchOperate; the slot holds a jump
   stub, 0xD378 on 1.0.65, so up to two E9 jumps are followed). 1 yes, 0 another building, -1 unreadable / no row. ANY THREAD. */
int PolicyIsResearchBench(void* b)
{
    if (kResearchOperateRva == 0 || g_base == 0 || !Plaus(b)) return -1;
    __try
    {
        void** vt = *(void***)b;
        if (!Plaus(vt)) return -1;
        const unsigned char* p = (const unsigned char*)vt[0x4B0 / 8];
        const uintptr_t want = g_base + (uintptr_t)kResearchOperateRva;
        for (int hop = 0; hop < 3 && Plaus(p); ++hop)
        {
            if ((uintptr_t)p == want) return 1;
            if (p[0] != 0xE9) return 0;
            p = p + 5 + *(const int*)(p + 1);
        }
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
long long PolicyNearTownHits(const char** why)
{
    if (why != 0) *why = g_nearWhy;
    return g_nearCells != 0 ? (long long)g_nearCells->hits : -1;
}
/* T-1240 (T2039 LEG R): the house owner stub's teammate-match count (-1 = not patched; *why the install answer) and the factions its
   cells hold now - the very values the stub compares the host's owner against. Any thread (plain reads of the stub's page). */
long long PolicyHouseOwnerHits(const char** why)
{
    if (why != 0) *why = g_houseWhy;
    return g_houseCells != 0 ? (long long)g_houseCells->hits : -1;
}
long long PolicyMountWallHits(const char** why)
{
    if (why != 0) *why = g_mountWhy;
    return g_mountCells != 0 ? (long long)g_mountCells->hits : -1;
}
#ifdef SW_DEV_BUILD
/* TEST-ONLY (DEV build): the code standing at the site now - the engine's own test, or the jump and its stub - copied to a page of its
   own and run for `faction` (teamstub::MountAskBuild). The stub's own hit count does not move. */
int PolicyMountWallAsk(void* faction)
{
    if (kMountWallTestRva == 0 || g_base == 0 || !Plaus(faction)) return -1;
    const uintptr_t site = g_base + (uintptr_t)kMountWallTestRva;
    unsigned char now[8];
    static unsigned char stub[teamstub::kMountAskPage];
    if (!BoxReadPod((const void*)site, now, 8)) return -1;
    int have = 0, rel = 0;
    if (now[0] == 0xE9)
    {
        std::memcpy(&rel, now + 1, 4);
        have = BoxReadPod((const void*)(site + 5 + (intptr_t)rel), stub, sizeof stub);
    }
    unsigned char* const pg = (unsigned char*)::VirtualAlloc(0, (size_t)teamstub::kMountAskPage, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (pg == 0) return -1;
    int ans = -1;
    if (teamstub::MountAskBuild(pg, (unsigned long long)(uintptr_t)pg, now, have != 0 ? stub : 0, coopcrime::SightStubLenFor(teamstub::kMountWallTestLen, kBoxCells),
                                (unsigned long long)site) != 0)
    {
        ::FlushInstructionCache(::GetCurrentProcess(), pg, (size_t)teamstub::kMountAskPage);
        typedef int (*AskFn)(void*);
        __try { ans = ((AskFn)(void*)(pg + teamstub::kMountAskHead))(faction); }
        __except (EXCEPTION_EXECUTE_HANDLER) { ans = -1; }
    }
    ::VirtualFree(pg, 0, MEM_RELEASE);
    return ans;
}
#endif
int PolicyHouseOwnerCells(void** out, int cap)
{
    int n = 0;
    if (g_houseCells == 0) return 0;
    for (int k = 0; k < kBoxCells && n < cap; ++k)
    {
        void* const f = g_houseCells->cell[k];
        if (f != 0) out[n++] = f;
    }
    return n;
}

/* the assault gate's cells (teamstub::AssaultCellsPick): at each change of the team or of the stand-ins, and once a second for the
   campaigns' targets */
static void AssaultCellsFill()
{
    if (g_assaultCells == 0) return;
    g_assaultFillAt = ::GetTickCount();
    void* facs[kFoliageCells]; int slots[kFoliageCells]; int targets[kFoliageCells];
    const int nt = coop::TownGenRaidTargetSlots(targets, kFoliageCells);
    for (int k = 0; k < kFoliageCells; ++k)
    {
        facs[k] = nt > 0 ? (void*)g_foliagePlaced[k] : 0;
        slots[k] = facs[k] != 0 ? StandInSlotAnyPod(facs[k]) : -1;
    }
    void* want[kBoxCells];
    const int n = teamstub::AssaultCellsPick(g_kitMates, g_kitMatesN, facs, slots, kFoliageCells, targets, nt, want, kBoxCells);
    g_assaultHeld = MateCellsWrite(g_assaultCells, want, n);
}

void PolicyStandInFactions(void* const* facs, int n)
{
    /* T-968: the foliage stub's cells - each faction given keeps the cell it holds, a new one takes an empty cell, a gone one's cell
       is cleared; those past the cells are counted */
    const void* next[kFoliageCells];
    int drops = 0;
    const int held = coopcrime::StableCellsPlace(g_foliagePlaced, (const void* const*)facs, facs != 0 ? n : 0, next, kFoliageCells, &drops);
    for (int k = 0; k < kFoliageCells; ++k) g_foliagePlaced[k] = next[k];
    g_foliageHeld = held;
    g_foliageDrops = drops;
    KitListChanged();   /* T-942: the kit table reads the same list */
    if (g_visitCells != 0)   /* a talk's visit: the same factions, each in the same cell */
        for (int k = 0; k < kFoliageCells; ++k)
            if (g_visitCells->cell[k] != next[k]) { g_visitHere[k] = 1; g_visitCells->cell[k] = (void*)next[k]; }
    g_visitHereAt = 0;     /* who is in the world is asked again at the next look */
    AssaultCellsFill();    /* the assault gate's cells come from the same list */
    if (g_foliageCells == 0) return;
    for (int k = 0; k < kFoliageCells; ++k)
        if (g_foliageCells->cell[k] != next[k]) g_foliageCells->cell[k] = (void*)next[k];
}

int PolicyFoliageAreaRead(long worldGen)
{
    /* T-968: the factions in the foliage cells at this world's first area read, once per world generation; -1 after the first */
    if (::InterlockedExchange(&g_foliageReadGen, (LONG)worldGen) == (LONG)worldGen) return -1;
    const LONG held = (LONG)g_foliageHeld;
    ::InterlockedExchange(&g_foliageAtFirstRead, held);
    return (int)held;
}

void PolicyTeammateFactions(void* const* facs, int n)
{
    /* T-546 (owner 512): the team set (this game's player faction and these factions) the isAllyOf / isEnemyOf detours answer
       from - kept whether or not the box stub is patched */
    coop::PeaceTeamFactions((n > 0 && facs != 0) ? (void*)coop::LocalPlayerFaction() : 0, facs, n);
    {   /* T-546 step 7: the team-orders cells, kept whether or not the box stub is patched */
        LONG held = 0;
        for (int k = 0; k < kOrdCells; ++k)
        {
            void* want = (k < n && facs != 0) ? facs[k] : 0;
            if (want != 0) ++held;
            if (g_ordCells[k] != want) g_ordCells[k] = want;
        }
        ::InterlockedExchange(&g_ordHeld, held);
    }
    if (g_nearCells != 0)
    {   /* T-923: the near-town owner stub's cells, kept whether or not the box stub is patched */
        int nheld = 0;
        for (int k = 0; k < kBoxCells; ++k)
        {
            void* want = (k < n && facs != 0) ? facs[k] : 0;
            if (want != 0) ++nheld;
            if (g_nearCells->cell[k] != want) g_nearCells->cell[k] = want;
        }
        g_nearHeld = nheld;
    }
    if (g_groupCells != 0)
    {   /* T-923: the grouped confirm's player-town stub's cells */
        int gheld = 0;
        for (int k = 0; k < kBoxCells; ++k)
        {
            void* want = (k < n && facs != 0) ? facs[k] : 0;
            if (want != 0) ++gheld;
            if (g_groupCells->cell[k] != want) g_groupCells->cell[k] = want;
        }
        g_groupHeld = gheld;
    }
    /* T-1128: the house owner test's and the research bench tests' cells */
    if (g_houseCells != 0) g_houseHeld = MateCellsWrite(g_houseCells, facs, n);
    if (g_mountCells != 0) g_mountHeld = MateCellsWrite(g_mountCells, facs, n);   /* a turret or a lamp on a teammate's wall */
    {   /* both bench stubs take the same factions: one count */
        int rheld = 0;
        if (g_resWorkCells != 0) rheld = MateCellsWrite(g_resWorkCells, facs, n);
        if (g_resProgCells != 0) rheld = MateCellsWrite(g_resProgCells, facs, n);
        g_resHeld = rheld;
    }
    if (g_haulCells != 0) g_haulHeld = MateCellsWrite(g_haulCells, facs, n);   /* T-1150: the haul search's building owner test */
    if (g_eatCells != 0) g_eatHeld = MateCellsWrite(g_eatCells, facs, n);      /* T-1250: the eating search's building owner test */
    g_town1Held = teamstub::MateCellsWrite(g_town1Cells, kBoxCells, facs, n);   /* T-1250 fix attempt 2: gate 1, the town update's teammate towns */
    g_mineHeld = teamstub::MateCellsWrite(g_mineCells, kBoxCells, facs, n);   /* T-1309: the 'is this object mine' test's teammates */
    if (g_town2Cells != 0) g_town2Held = MateCellsWrite(g_town2Cells, facs, n);   /* T-1250 fix attempt 2: gate 2, 'Getting food''s town test */
    NpcCellsWrite(facs, n);   /* T-943: the NPC senses' and memory's cells - teammates only */
    /* T-942: the box click cells are the kit's (teammates and allowed friends), written by KitBuild */
    g_kitMatesN = 0;
    for (int k = 0; k < n && k < kBoxCells && facs != 0; ++k) if (facs[k] != 0) g_kitMates[g_kitMatesN++] = facs[k];
    AssaultCellsFill();   /* T-1122: the assault-start test's player-town gate */
    KitListChanged();
}

void PolicyKitTick()
{
    FoodDrain();     /* T-1633 (b): the [FOOD] notes the 'Getting food' hook queued, written here on the main thread */
    NpcHitsLook();   /* T-943: the first lines of each NPC site's teammate count */
    if ((DWORD)(::GetTickCount() - g_assaultFillAt) >= 1000u) AssaultCellsFill();   /* a campaign's record came, or it is over */
    RaidNearLook();  /* T-1122: the [RAIDCAMP] lines of the raid tests a teammate answered */
    SquadTownEmptyLook();   /* the first squad with no town that looked for a place to sit */
    TalkVisitLook();   /* the [VISIT] lines of the talks that asked for an outpost */
    /* T-942: the kit table judged again when anything it depends on changed - a faction list (KitListChanged), a standing between
       players (the relations change count), the base-access option, this game's slot or player faction; standing changes at most
       four times a second. Nothing is judged while engine writes are blocked (the table was emptied when they were). */
    if (coop::EngineWritesBlocked())
    {
        if (g_kitN != 0 || g_kitLike != 0 || g_kitMineAny != 0) KitBuild(false);
        g_kitDirty = true;
        return;
    }
    const long long relEp = coop::RelationsPlayerPairEpoch();
    const int pol = coop::BasePolicyValue();
    const int me = coop::MySlotForWire();
    void* const mine = (void*)coop::LocalPlayerFaction();
    if (!g_kitDirty && relEp == g_kitRelEp && pol == g_kitPol && me == g_kitMe && mine == g_kitMine) return;
    const DWORD now = ::GetTickCount();
    if (!g_kitDirty && pol == g_kitPol && me == g_kitMe && mine == g_kitMine && (DWORD)(now - g_kitAt) < 250u) return;
    g_kitDirty = false;
    g_kitRelEp = relEp; g_kitPol = pol; g_kitMe = me; g_kitMine = mine; g_kitAt = now;
    ++g_kitBuilds;
    KitBuild(true);
}
int PolicyKitClassOf(void* faction) { return KitClassOfPod(faction); }
int PolicyMoneyFreeMove(void* building, void* mine)
{
    if (g_moneyPairHook != 1) return 0;
    void* fb = 0;
    void* fm = 0;
    if (KitObjectFactionPod(building, &fb) != 1 || KitObjectFactionPod(mine, &fm) != 1) return 0;
    const int wb = KitClassOfPod(fb);
    int isBuilding = 0, node = 0;
    MoneyFreeOwner(building, wb, &isBuilding, &node);
    return swaccess::MoneyPairFree(1, KitClassOfPod(fm), 0, 0, wb, isBuilding, node) ? 1 : 0;
}
long long PolicyMoneyTraderFound() { return (long long)g_moneyTraderFound; }
int PolicyMoneyFreeBox(void* building, void** fac)
{
    *fac = 0;
    if (g_moneyPairHook != 1 || KitObjectFactionPod(building, fac) != 1) return 0;
    int isBuilding = 0, node = 0;
    return MoneyFreeOwner(building, KitClassOfPod(*fac), &isBuilding, &node) ? 1 : 0;
}
long long PolicyStealSeenCount() { return StealSeenMain() ? g_stealSeen.n : -1; }
int PolicyStealSeen(long long* n, int* answer, int* engine, int* cls, int* slot)
{
    *n = g_stealSeen.n; *answer = g_stealSeen.answer; *engine = g_stealSeen.engine; *cls = g_stealSeen.cls; *slot = g_stealSeen.slot;
    return (StealSeenMain() && g_stealSeen.n != 0) ? 1 : 0;
}

void InstallWorldNodeLeftOpen();   /* T-1222: below, beside the left-click lever's gate reads */
void InstallPolicy()
{
    g_base = (uintptr_t)::GetModuleHandleA(0);
    /* P7c / review-p6u MEDIUM-3: the P029 walk's bound, read from our own PE header rather than guessed at. */
    g_imageSize = PolicySizeOfImagePod(g_base);
    InstallTeamOrders();   /* T-546 step 7 */
    InstallTradeHooks();   /* T-1167 piece 1: the order's label and the order pre-check (the entry rides the menu fill above) */
    InstallInviteHooks();  /* T-1406: the right-click 'Invite to faction' entry's click (its entry and word ride the two above) */
    coop::HookStatus h = coop::AddHook((void*)(g_base + kOwnedByAPlayerFactionRva), (void*)&detour_OwnedByAPlayerFaction, (void**)&orig_OwnedByAPlayerFaction);
    if (h != coop::SUCCESS)
        ErrorLog("[POLICY] AddHook OwnedByAPlayerFaction 0x546340 FAILED - the `shared` base policy cannot make the other player's STORAGE BOXES behave as ours, so a LOCKED peer box will still refuse to open (an unlocked one is lootable either way, which is the engine's own rule). Doors, beds, benches and turrets are the engine's stranger behaviour either way (doors1)");
    else
    {
        g_hookInstalled = 1;
        DebugLog("[POLICY] hook installed: OwnedByAPlayerFaction 0x546340 (the engine's only ownership term in UseableStuff::getDefaultTask 0x2991F0 - one thunk at 0x53913, sixteen callers). It answers the CLICK GATE and the CLICK HANDLER, and nothing else: the remap runs when the return address is 0x2991FE or 0x2992B2 (UseableStuff::getDefaultTask's own two call sites, counted as ownedByPeerAnswered) or one of the SIX PlayerInterface::buildingSelected sites 0x7FBB8E / 0x7FBC74 / 0x7FBCEB / 0x7FBF97 / 0x7FC318 / 0x7FC34A (counted as ownedByPeerAnsweredClick - renamed from ownedByPeerAnsweredPanel, which was the wrong seam: buildingSelected issues the ORDER, it is not panel construction, and 0x7FBF97 is where a StorageBuilding box's click gate lives). P7C REMOVED DoorStuff::getGUIData's site 0x3044BF FROM THAT SET: answering it hangs DoorStuff::lockButton 0x5465D0 off the other player's door panel, and a press writes wantsToLock/DoorLock+0x20 into the zone record with nothing on the wire to carry it - so under `shared` a peer's door offers no lock button until door locks are synced, and the site is counted as ownedByPeerDoorPanelPassedThrough. The remaining nine callers - serialise, loadFromSerialise, the navmesh, createBuilding, setupMiningResourceLevel and two unnamed - get the engine's own answer, counted as ownedByPeerPassedThrough. The probe's RTTI walk is bounded by this module's real SizeOfImage = " + PH((long long)g_imageSize) + " (0 = the PE header could not be read, and the walk then refuses every vtable)");

        coop::HookStatus hu = coop::AddHook((void*)(g_base + kUseableCursorRva), (void*)&detour_UseableCursor, (void**)&orig_UseableCursor);
        if (hu != coop::SUCCESS)
            ErrorLog("[POLICY] AddHook UseableStuff::getMouseCursor 0x546C30 FAILED - under `shared` a locked box of the other player's will LOOT on click while the cursor still shows the pick-lock icon (the mismatch, unclosed)");
        else ::InterlockedIncrement64(&g_cursorHooks);

        coop::HookStatus hd = coop::AddHook((void*)(g_base + kDoorCursorRva), (void*)&detour_DoorCursor, (void**)&orig_DoorCursor);
        if (hd != coop::SUCCESS)
            ErrorLog("[POLICY] AddHook DoorStuff::getMouseCursor 0x547010 FAILED - only the doors1 door-cursor counter is lost; the other player's locked door shows the stranger's pick-lock icon either way (user decision 2026-09-24)");
        else ::InterlockedIncrement64(&g_cursorHooks);

        if (kBoxOwnerTestRva == 0) g_boxWhy = "no address row";
        else BoxTestPatch(g_base + (uintptr_t)kBoxOwnerTestRva);
        DebugLog(std::string("[POLICY] box test (PlayerInterface::buildingSelected's inline owner test, 1.0.65 0x7FC241): ") + g_boxWhy
                 + (g_boxCells != 0 ? " - a teammate's box clicked as this player's own takes the loot road, not the steal line; every other owner as before" : " - a teammate's type-9 box still ends in the steal line"));
        DebugLog("[POLICY] cursor hooks installed: " + PN(g_cursorHooks) + " of 2 (UseableStuff::getMouseCursor 0x546C30 via vtable thunk 0x3BCBE, DoorStuff::getMouseCursor 0x547010 via vtable thunk 0x4EC7E; neither has a direct caller, so the vtable is the only route and hooking the body catches it). PURE RETURN-VALUE REMAP under `shared` only, and since doors1 only for a STORAGE BOX (StorageBuilding): a peer box's 0xF/0x18 answer becomes 9, the answer the engine gives for our own box. A peer door keeps the stranger's pick-lock cursor (user decision 2026-09-24: the owner's lock holds - pick or break it); beds, benches, research and turrets keep the engine's stranger answer. No lock and no other engine state is written");
    }
    /* T-923: the build cursor's near-town owner test (independent of the hooks above) */
    if (kNearTownTestRva == 0) g_nearWhy = "no address row";
    else NearTownTestPatch(g_base + (uintptr_t)kNearTownTestRva);
    DebugLog(std::string("[POLICY] near-town owner test: ") + g_nearWhy
             + (g_nearCells != 0 ? " (the build cursor's 'too close to another town' rule, 1.0.65 0x4DB212: a teammate's town is passed as this player's own; every other town as before)"
                                 : " - a teammate's outpost still refuses this player's building as too close to another town"));
    /* T-923: the grouped confirm's player-town test */
    if (kGroupTownTestRva == 0) g_groupWhy = "no address row";
    else Test8Patch(g_base + (uintptr_t)kGroupTownTestRva, kGroupTownOrig, g_groupCells, g_groupWhy);
    DebugLog(std::string("[POLICY] grouped-confirm player-town test: ") + g_groupWhy
             + (g_groupCells != 0 ? " (the placement confirm's group town, 1.0.65 0x4DA8A3: a teammate's outpost town counts as a player's town; every other town as before)"
                                  : " - a grouped placement beside a teammate's outpost may still found its own outpost for a piece that found no town"));
    /* T-1128: a teammate's house (the host test's owner compare) and a teammate's research bench (operate's two owner tests) */
    if (kHouseOwnerTestRva == 0) g_houseWhy = "no address row";
    else HouseOwnerTestPatch(g_base + (uintptr_t)kHouseOwnerTestRva);
    if (kResearchWorkTestRva == 0) g_resWorkWhy = "no address row";
    else Test8Patch(g_base + (uintptr_t)kResearchWorkTestRva, kResearchTestOrig, g_resWorkCells, g_resWorkWhy);
    if (kResearchProgressTestRva == 0) g_resProgWhy = "no address row";
    else Test8Patch(g_base + (uintptr_t)kResearchProgressTestRva, kResearchTestOrig, g_resProgCells, g_resProgWhy);
    /* T-1128 HIGH 1: a copy worker's research step skipped (each game counts only its own characters' work) */
    const char* resHookWhy = "no address row";
    if (kResearchOperateRva != 0)
    {
        if (coop::AddHook((void*)(g_base + kResearchOperateRva), (void*)&detour_researchOperate, (void**)&orig_researchOperate) == coop::SUCCESS) { g_resHook = 1; resHookWhy = "hooked"; }
        else resHookWhy = "AddHook FAILED";
    }
    {
        const int patched = (g_houseCells != 0 ? 1 : 0) + (g_resWorkCells != 0 ? 1 : 0) + (g_resProgCells != 0 ? 1 : 0);
        DebugLog("[POLICY] teammate's house and research bench: " + PN((long long)patched) + " of 3 patched - house owner test (1.0.65 0x4D6222): "
                 + g_houseWhy + "; research bench work test (0x29B8D3): " + g_resWorkWhy + "; research progress test (0x29B90B): " + g_resProgWhy
                 + "; research operate copy-worker skip (0x29B890): " + resHookWhy
                 + (g_resHook != 0 ? "" : " (a copy of another game's character working a bench may count research here as well as on its own game)")
                 + (patched == 3 ? " - this player's pieces may go inside a teammate's house and this player's character researches at a teammate's bench; friends' and strangers' as before"
                                 : " - where not patched, a teammate's house still refuses this player's pieces / a teammate's bench gives no research"));
    }
    if (kMountWallTestRva == 0) g_mountWhy = "no address row";
    else Test8Patch(g_base + (uintptr_t)kMountWallTestRva, kMountWallTestOrig, g_mountCells, g_mountWhy);
    DebugLog(std::string("[POLICY] wall mount owner test: ") + g_mountWhy
             + (g_mountCells != 0 ? " (the build cursor's step onto a wall, 1.0.65 0x4DCEDD: a teammate's wall takes this player's turrets and lamps; every other wall as before)"
                                  : " - a teammate's wall still refuses this player's turrets and lamps"));
    /* T-1150: the haul search's building owner test - this player's workers take a teammate's storage and machines */
    if (kHaulSearchTestRva == 0) g_haulWhy = "no address row";
    else Test8Patch(g_base + (uintptr_t)kHaulSearchTestRva, kHaulSearchTestOrig, g_haulCells, g_haulWhy);
    DebugLog(std::string("[POLICY] haul search owner test (1.0.65 0x59A39A): ") + g_haulWhy
             + (g_haulCells != 0 ? " - this player's workers haul into a teammate's storage and machines; friends', strangers' and NPC factions' as before"
                                 : " - this player's workers still skip a teammate's storage and machines"));
    /* T-1150 second gate: the search's candidate list keeps a teammate's building (filter hooked first: it acts only on the mark) */
    if (g_haulCells == 0) g_haulPoolWhy = "the owner test is not patched";
    else if (kHaulGatherRva == 0 || kHaulFilterRva == 0 || kHaulGatherRetRva == 0) g_haulPoolWhy = "no address row";
    else if ((g_haulPoolTls = ::TlsAlloc()) == TLS_OUT_OF_INDEXES) g_haulPoolWhy = "no thread slot";
    else if (coop::AddHook((void*)(g_base + kHaulFilterRva), (void*)&detour_HaulFilter, (void**)&orig_HaulFilter) != coop::SUCCESS)
        g_haulPoolWhy = "AddHook owner filter 0x6207A0 FAILED";
    else if (coop::AddHook((void*)(g_base + kHaulGatherRva), (void*)&detour_HaulGather, (void**)&orig_HaulGather) != coop::SUCCESS)
        g_haulPoolWhy = "AddHook candidate gather 0x8CAFD0 FAILED";
    else { g_haulPoolHooked = 1; g_haulPoolWhy = "hooked"; }
    DebugLog(std::string("[POLICY] haul search candidate filter (1.0.65 0x6207A0 from 0x59A2C2): ") + g_haulPoolWhy
             + (g_haulPoolHooked != 0 ? " - the storage search's candidates keep a teammate's storage and machines"
                                      : " - the storage search's candidates still drop a teammate's storage and machines"));
    DebugLog(std::string("[POLICY] the filter's other callers (machines, cages, the allies' and scored buildings, the area jobs): ")
             + (g_haulPoolHooked == 0 ? "off (the filter is not hooked) - a teammate's buildings stay refused for those jobs"
                : kBedCostRetRva == 0 ? "off (no BedCostMayUseRet row) - a teammate's buildings stay refused for those jobs"
                                      : "on - this player's characters may use a teammate's buildings for every job but a bed's cost; NPCs', copies' and other factions' questions as before"));
    /* T-1381 fix attempt 1: the shopping goal's random-building fallback refuses another player's town */
    if (kShopFallbackRva == 0) g_shopFbWhy = "no address row";
    else if (coop::AddHook((void*)(g_base + kShopFallbackRva), (void*)&detour_ShopFallback, (void**)&orig_ShopFallback) != coop::SUCCESS)
        g_shopFbWhy = "AddHook 0x9FB2E0 FAILED";
    else g_shopFbWhy = "hooked";
    DebugLog(std::string("[POLICY] shopping fallback (1.0.65 0x9FB2E0): ") + g_shopFbWhy
             + (std::strcmp(g_shopFbWhy, "hooked") == 0
                ? " - an NPC shopping in another player's town gets no random building there (as single player for a player's town); NPC towns as before"
                : " - an NPC shopping in another player's town may still pick a random building there, that player's house too"));
    /* T-1250: the eating search's building owner test - this player's hungry characters eat from a teammate's food stores */
    if (kFoodSearchTestRva == 0) g_eatWhy = "no address row";
    else EatTestPatch(g_base + (uintptr_t)kFoodSearchTestRva);
    DebugLog(std::string("[POLICY] eating search owner test (1.0.65 0x8D9DD4): ") + g_eatWhy
             + (g_eatCells != 0 ? " - this player's hungry characters eat from a teammate's food stores; friends', strangers' and NPC factions' as before"
                                : " - this player's hungry characters still skip a teammate's food stores"));
    /* T-1250 fix attempt 2 (design A): a teammate's outpost passes the town update's own-town search (gate 1) and 'Getting food''s
       town test (gate 2); 'is at home town' 0x997110 and the homeless squad's friendly town 0x926AD0 are not changed */
    if (kTownUpdOwnRetRva == 0) g_town1Why = "no address row";
    else if (kTeamTownInsideRva == 0) g_town1Why = "no TownContainsPoint row";
    else TeamTownGate1Install(g_base + (uintptr_t)kTownUpdOwnRetRva - 5);
    if (kTownGateTestRva == 0) g_town2Why = "no address row";
    else TeamTownGate2Install(g_base + (uintptr_t)kTownGateTestRva);
    FoodHookInstall();   /* T-1633 (b): the hook on 'Getting food' - the [FOOD] lines, a teammate's house in an NPC town */
    DebugLog(std::string("[POLICY] town gates: gate1 (the town update's own-town search, 1.0.65 call 0x5A47D8) ") + g_town1Why
             + ", gate2 (the 'Getting food' town test, 1.0.65 0x59B261) " + g_town2Why
             + ((g_town1Orig != 0 && g_town2Cells != 0)
                ? " - a teammate's outpost becomes the town of any character on this game (this player's and the NPCs, as on the owner's game) where no own town covers the spot, and 'Getting food' passes it; friends', strangers' and NPC towns as before; 'is at home town' and a homeless squad's friendly town not changed"
                : " - a teammate's outpost is still not any character's town on this game for fetching food"));
    /* T-1309: a teammate's gate or door is 'mine' to this player's characters (the lock / unlock tasks' condition 0x46) */
    if (kMineFactionTestRva == 0) g_mineWhy = "no address row";
    else MineTestInstall(g_base + (uintptr_t)kMineFactionTestRva);
    DebugLog(std::string("[POLICY] 'is this object mine' faction compare (1.0.65 0x5A3341): ") + g_mineWhy
             + (g_minePatched != 0 ? " - this player's characters may lock and unlock a teammate's gates and doors as their own (and do not bash them); strangers', non-team players', towns' and NPCs' as before"
                                   : " - a teammate's gates and doors still refuse this player's lock and unlock orders"));
    if (kSquadTownEmptyRva == 0) g_squadTownWhy = "no address row";
    else SquadTownInstall(g_base + (uintptr_t)kSquadTownEmptyRva);
    DebugLog(std::string("[POLICY] a squad with no town looking for a place to sit (1.0.65 0x2940C1): ") + g_squadTownWhy
             + (g_squadTownPatched != 0 ? " - it finds none" : " - the engine's own code stands: it crashes there"));
    /* T-1122: a raid counts the base owner's teammates as the owner's own (the find-near hooked first: it acts only on a site's mark) */
    if (kRaidFindNearRva == 0) g_raidNearWhy = "no find-near row";
    else if ((g_raidNearTls = ::TlsAlloc()) == TLS_OUT_OF_INDEXES) g_raidNearWhy = "no thread slot";
    else if (coop::AddHook((void*)(g_base + kRaidFindNearRva), (void*)&detour_RaidFindNear, (void**)&orig_RaidFindNear) != coop::SUCCESS)
        g_raidNearWhy = "AddHook faction find-near 0x6BA4D0 FAILED";
    else
    {
        g_raidNearHooked[0] = 1; g_raidNearWhy = "find-near hooked";
        const unsigned long long rva[4] = { 0, kRaidOwnerNearRva, kRaidAssaultStartRva, kRaidAssaultTargetsRva };
        void* const det[4] = { 0, (void*)&detour_RaidOwnerNear, (void*)&detour_RaidAssaultStart, (void*)&detour_RaidAssaultTargets };
        void** const orig[4] = { 0, (void**)&orig_RaidOwnerNear, (void**)&orig_RaidAssaultStart, (void**)&orig_RaidAssaultTargets };
        for (int site = 1; site <= teamstub::kRaidSites; ++site)
        {
            if (rva[site] == 0) { g_raidNearHooked[site] = -2; continue; }
            g_raidSiteAt[site] = g_base + (uintptr_t)rva[site];   /* before the hook: the find-near reads it */
            g_raidNearHooked[site] = (coop::AddHook((void*)g_raidSiteAt[site], det[site], orig[site]) == coop::SUCCESS) ? 1 : -1;
        }
    }
    /* T-1497: the announcement's camera test also passes for a team player's camera (needs the T-1122 owner test and find-near) */
    if (kRaidAnnounceRva == 0 || kRaidCamPointRva == 0) g_raidCamHooked = -2;
    else if (g_raidNearHooked[0] != 1 || g_raidNearHooked[teamstub::kRaidSiteAnnounce] != 1) g_raidCamHooked = -3;
    else if ((g_raidCamTls = ::TlsAlloc()) == TLS_OUT_OF_INDEXES) g_raidCamHooked = -4;
    else
    {
        g_raidAnnounceAt = g_base + (uintptr_t)kRaidAnnounceRva;   /* before the hooks: the camera read checks its caller against it */
        g_raidCamHooked = (coop::AddHook((void*)g_raidAnnounceAt, (void*)&detour_RaidAnnounce, (void**)&orig_RaidAnnounce) == coop::SUCCESS
                           && coop::AddHook((void*)(g_base + (uintptr_t)kRaidCamPointRva), (void*)&detour_RaidCamPoint, (void**)&orig_RaidCamPoint) == coop::SUCCESS) ? 1 : -1;
    }
    DebugLog(std::string("[POLICY] raid announcement camera test (update 1.0.65 0x355710, camera point 0x785450): ") + PN((long long)g_raidCamHooked)
             + " (1 hooked, -1 AddHook failed, -2 no row, -3 the owner test not hooked, -4 no thread slot)"
             + (g_raidCamHooked == 1 ? " - a raid waiting at a base also starts its talk when the camera of a player on the base owner's team (the owner or a teammate) is within 2500 of its leader; NPC towns and non-team cameras as before"
                                     : " - a raid waiting at a base starts its talk only near this game's own camera"));
    /* T-1122: the assault-start test's player-town gate - a teammate's town passes as a player's */
    if (kAssaultTownTestRva == 0) g_assaultWhy = "no address row";
    else Test8Patch(g_base + (uintptr_t)kAssaultTownTestRva, kAssaultTownTestOrig, g_assaultCells, g_assaultWhy);
    DebugLog(std::string("[POLICY] assault-start player-town gate (1.0.65 0x290484): ") + g_assaultWhy
             + (g_assaultCells != 0 ? " - a raid's assault on a teammate's town, or on another player's town a live campaign goes to, may start as on this player's own; every other town as before"
                                    : " - a raid's assault on a teammate's town still never starts here"));
    DebugLog(std::string("[POLICY] raid sites that look for the town owner's characters (find-near 1.0.65 0x6BA4D0): ") + g_raidNearWhy
             + "; announce (0x354930)=" + PN((long long)g_raidNearHooked[1]) + " assaultStart (0x290410)=" + PN((long long)g_raidNearHooked[2])
             + " assaultTargets (0x290080)=" + PN((long long)g_raidNearHooked[3]) + " (1 hooked, -1 AddHook failed, -2 no row)"
             + (g_raidNearHooked[0] == 1 ? " - a raid's announcement, assault start and targets count a player of the base owner's team as the owner's own; an NPC town and a non-team player as before"
                                         : " - a raid still looks for the base owner's own faction only"));
    /* T-942: another player's box and character - the stealing decision, the item hover cursor, the trade / loot window choice */
    if (kStealFlagRva == 0) DebugLog("[POLICY] stealing decision: no address row - another player's box or downed character shows stealing for everyone");
    else if (coop::AddHook((void*)(g_base + kStealFlagRva), (void*)&detour_StealFlag, (void**)&orig_StealFlag) != coop::SUCCESS)
        ErrorLog("[POLICY] AddHook stealing decision 0x710B70 FAILED - a teammate's or friend's box and downed character still show stealing");
    else g_stealHook = 1;
    MoneyInstall();   /* T-1571: after the stealing decision's hook, which it needs */
    if (kKitShowTradeRva == 0) DebugLog("[POLICY] trade window choice: no address row");
    else if (coop::AddHook((void*)(g_base + kKitShowTradeRva), (void*)&detour_KitShowTrade, (void**)&orig_KitShowTrade) != coop::SUCCESS)
        ErrorLog("[POLICY] AddHook trade window choice 0x790D00 FAILED - another player's character may still open a shop window");
    else g_tradeHook = 1;
    if (kItemHoverOwnerTestRva == 0) g_hoverWhy = "no-row";
    else KitStubPatch(g_base + (uintptr_t)kItemHoverOwnerTestRva, kItemHoverOrig, g_hoverCells, g_hoverWhy);
    if (kTradeTargetOwnerTestRva == 0) g_tradeWhy = "no-row";
    else KitStubPatch(g_base + (uintptr_t)kTradeTargetOwnerTestRva, kTradeTargetOrig, g_tradeCells, g_tradeWhy);
    DebugLog(std::string("[POLICY] another player's things: stealing decision hook=") + (g_stealHook ? "1" : "0")
             + " trade choice hook=" + (g_tradeHook ? "1" : "0") + " item hover test (1.0.65 0x7FBA00): " + g_hoverWhy
             + " trade window owner test (1.0.65 0x790DD8): " + g_tradeWhy
             + " - a teammate's or allowed friend's box and character are used as this player's own; another player's character never opens a shop window");
    /* T-943: the NPC senses' and memory's player tests - a teammate's character taken as this game's player */
    {
        std::string skipped;
        for (int k = 0; k < swnpc::kSites; ++k)
        {
            if (g_npcRva[k] == 0) g_npcWhy[k] = "no-row";
            else NpcSitePatch(k, g_base + (uintptr_t)g_npcRva[k]);
            if (g_npcCells[k] == 0) skipped += std::string(skipped.empty() ? "" : "; ") + swnpc::SiteAt(k).row + " " + g_npcWhy[k];
        }
        DebugLog("[POLICY] NPC senses and memory: " + PN((long long)g_npcPatched) + " of " + PN((long long)swnpc::kSites)
                 + " player tests patched - an NPC takes a teammate's character as this game's player's own (friends and strangers as any other faction)"
                 + (skipped.empty() ? std::string() : " - NOT PATCHED (the engine's answer stays there): " + skipped));
    }
    /* T-968: the foliage routine's town owner test */
    if (kFoliageTownTestRva == 0) g_foliageWhy = "no-row";
    else FoliageTownTestPatch(g_base + (uintptr_t)kFoliageTownTestRva);
    DebugLog(std::string("[POLICY] foliage town owner test: ") + g_foliageWhy
             + (g_foliageCells != 0 ? " (the foliage routine's avoid-towns rule, 1.0.65 0x6D229E: a town of another player's stand-in keeps the world objects the owner's game keeps; every other town as before)"
                                    : " - NOT PATCHED (no-row: no address row for this build; not-expected: the bytes at the site are not the engine's, another mod?): another player's outpost copy still leaves out world objects marked avoid-towns that the owner's game keeps"));
    InstallWorldNodeLeftOpen();   /* T-1222 (owner 1444): a left click on an ore rock opens its own window */
    TalkVisitInstall();
    DebugLog(std::string("[POLICY] a talk's visit or attack (1.0.65 test 0x680A3B, call 0x680A76): ") + g_visitWhy
             + (g_visitOn != 0 ? " - it comes to the outpost of the player who talked, another player's too; with none of their own, to the nearest teammate's"
                               : " - one started by another player's talk still finds no place and never sets out"));
}

// PROBE P028 - is the `coop-peer` stand-in faction a player faction? Emitted ONCE, on the main thread, the
// moment the stand-in exists. `locked` rests on the answer being 0: if it is 1 the engine will treat the
// peer's boxes as ours and `locked` has to refuse non-owners itself (BasePolicyAllows does, and counts it).
void PolicyNotePeerFaction(void* faction)
{
    g_peerFaction = faction;
    void* ip = 0;
    const int why = IsPlayerFieldPod(faction, &ip);
    g_peerIsPlayer = (why == 1) ? (ip != 0 ? 1 : 0) : -1;
    char sid[160]; sid[0] = 0;
    const int sw = FactionSidPod(faction, sid, 160);
    if (g_p028Said) return;
    g_p028Said = true;
    SW_DEVLOG(std::string("[PROBE] PEERFACTION coop-peer faction=") + PS(faction)
             + " isPlayer=" + (why == 1 ? PS(ip) : std::string(why == 0 ? "unreadable" : "FAULTED"))
             + " sid='" + std::string(sw == 1 ? sid : "?") + "'"
             + " -> locked mode " + (g_peerIsPlayer == 0
                   ? std::string("can lean on the engine's own stranger behaviour (this faction is NOT a player faction, so a locked peer box shows PICK_LOCK exactly as in single-player)")
                   : std::string("CANNOT lean on the engine (the stand-in reads as a player faction, or could not be read) - the plugin refuses non-owners on boxes itself; doors are untouched")));
}

// MAIN THREAD, from playerfaction.cpp's ResetPlayerFactionState: the engine has freed the factions. The hook
// only ever COMPARES this pointer and never dereferences it, so a stale one cannot fault - but a faction
// allocated at the same address in the next world would match it, and every one of that world's buildings
// would then read as the peer's under `shared`. Cleared here, and P028 re-arms so the next world measures its
// own stand-in rather than inheriting the last world's answer.
void PolicyForgetPeerFaction()
{
    g_peerFaction = 0; g_peerIsPlayer = -1; g_p028Said = false;
}

int PolicyPeerIsPlayer() { return g_peerIsPlayer; }

/* T-1199 fold 1 (HIGH, review): another player's faction - a stand-in, or a saved player's faction its record id names (coop-p<n>, not
   this game's slot) before that player is resolved (playerfaction.cpp keeps it out of the stand-in table until then; build.cpp
   BdOwnerIsPlayerSide reads it the same way). ANY THREAD (pointer compares, a guarded record-id read). */
int PolicyOtherPlayerFaction(void* fac)
{
    if (fac == 0) return 0;
    const int si = IsStandInFaction((::Faction*)fac) ? 1 : 0;
    return cooptake1::OtherPlayerOwner(si, (si == 0) ? StandInRecordSlot((::Faction*)fac) : -1, MySlotForWire());
}
/* T-1199 (owner 1480: "widen to doors and machines with inventory"; fold 1): the door's owner faction through the door's own
   getOwnerFaction (a door forwards to its parent building), another player's by PolicyOtherPlayerFaction, the teammate test only while
   this game's player is in a team (decision 481). Only an open of a locked door by this game's player (openerMine) is ever refused.
   role=single: never. */
int PolicyDoorOpenRefused(void* door, int applying, int openerMine, int locked)
{
    if (applying != 0 || openerMine == 0 || locked == 0 || door == 0 || RoleIsSingle()) return 0;
    const int pol = BasePolicyValue();
    if (pol != kPolicyOwner) return 0;   /* the hot path: one int */
    void* const fac = FactionOfBuildingPod(door);
    const int other = PolicyOtherPlayerFaction(fac);
    const int mate = (other != 0 && MineInTeam() && TeammateFaction(fac)) ? 1 : 0;
    return cooptake1::DoorOpenRefuse(pol, applying, other, mate, openerMine, locked);
}
/* T-1199 fold 1 (design B): the loot window's open of `obj` (ForgottenGUI::_showTradeWindow's other party) - a box or a machine with
   inventory of another non-teammate player, under Owner only, whether or not its owner is in the world. A character (awake, down or
   carried) keeps the trade window's own rule; an ore rock is nobody's; an unreadable object or owner is let through. */
int PolicyBoxOpenRefused(void* obj, int* slot)
{
    *slot = -1;
    if (obj == 0 || RoleIsSingle()) return 0;
    const int pol = BasePolicyValue();
    if (pol != kPolicyOwner) return 0;
    int down = 0;
    if (KitCharacterPod(obj, &down) != 0) return 0;   /* 1 a character, -1 unreadable */
    void* fac = 0;
    if (KitObjectFactionPod(obj, &fac) != 1 || fac == 0) return 0;
    const int other = PolicyOtherPlayerFaction(fac);
    if (other == 0) return 0;
    const int node = WorldNodeLiveAnyThread(obj);
    const int mate = (MineInTeam() && TeammateFaction(fac)) ? 1 : 0;
    const int r = cooptake1::OpenRefuse(pol, 0, node, other, mate);
    if (r != 0) *slot = StandInSlotAnyPod(fac);
    return r;
}
/* T-1704 (owner 2251): the blow on a wall, door or gate, before anything of it runs. The attacker's and the piece's factions are read
   here and now; whose they are by the faction itself (this game's player's, another player's by PolicyOtherPlayerFaction), the team by
   the two slots; cooptake1::BlowSidesRefuse joins them. A faction that cannot be read is let through. */
int PolicyBlowRefused(void* attacker, void* piece, int* attackerSlot, int* ownerSlot)
{
    *attackerSlot = -1; *ownerSlot = -1;
    const int pol = BasePolicyValue();
    if (pol != kPolicyOwner || attacker == 0 || piece == 0 || RoleIsSingle()) return 0;
    void* of = 0;
    void* af = 0;
    if (KitObjectFactionPod(piece, &of) != 1 || of == 0 || KitObjectFactionPod(attacker, &af) != 1 || af == 0) return 0;
    cooptake1::BlowSides s;
    s.mySlot = MySlotForWire();
    s.sameFaction = (of == af) ? 1 : 0;
    s.ownerMine = IsPlayerFaction((::Faction*)of) ? 1 : 0;
    s.ownerOther = (s.ownerMine == 0 && PolicyOtherPlayerFaction(of) != 0) ? 1 : 0;
    if (s.ownerMine == 0 && s.ownerOther == 0) return 0;   /* an NPC's or a town's piece: nothing more is read */
    s.atkMine = IsPlayerFaction((::Faction*)af) ? 1 : 0;
    s.atkOther = (s.atkMine == 0 && PolicyOtherPlayerFaction(af) != 0) ? 1 : 0;
    s.ownerSlot = (s.ownerMine != 0) ? -1 : StandInSlotAnyPod(of);
    s.atkSlot = (s.atkOther != 0) ? StandInSlotAnyPod(af) : -1;
    const int os = cooptake1::BlowOwnerSlot(s), as = cooptake1::BlowAttackerSlot(s);
    if (cooptake1::BlowSidesRefuse(pol, s, (os >= 0 && as >= 0 && TeamSameAnyThread(as, os)) ? 1 : 0) == 0) return 0;
    *attackerSlot = as; *ownerSlot = os;
    return 1;
}
static cooptake1::BlowPair g_blowPair[cooptake1::kT1BlowPairs];
static int g_blowPairNext = 0;
static SRWLOCK g_blowPairLock = SRWLOCK_INIT;
void PolicyBlowRefusedNote(void* attacker, void* piece, int attackerSlot, int ownerSlot, int job, int taskEnd)
{
    const LONG64 n = ::InterlockedIncrement64(job != 0 ? &g_blowRefusedJob : &g_blowRefusedHit);
    const unsigned int uid = FindSpawnedUid(attacker);
    ::AcquireSRWLockExclusive(&g_blowPairLock);
    const int first = cooptake1::BlowPairFirst(g_blowPair, cooptake1::kT1BlowPairs, &g_blowPairNext,
                                               uid != 0 ? (unsigned long long)uid : (unsigned long long)(uintptr_t)attacker, (unsigned long long)(uintptr_t)piece);
    ::ReleaseSRWLockExclusive(&g_blowPairLock);
    if (first == 0) return;
    char k[256];
    k[0] = 0;
    if (ObjectPositionKey(piece, k, (int)sizeof k, "", 3, 0) == 0) { k[0] = '?'; k[1] = 0; }
    char line[480];
    _snprintf_s(line, sizeof line, _TRUNCATE, "[POLICY] blow refused (%s): uid=%u of slot%d on slot%d's piece key=%.63s - Owner only: a player outside the owner's team does no damage"
                " to it; %s=%lld (one line per attacker and piece)",
                job == 0 ? "at the hit" : (taskEnd == cooptake1::kT1DoorTaskNoTask ? "bash step not run, its job could not be read" : "bash job ended before the blow"),
                uid, attackerSlot, ownerSlot, k, job != 0 ? "jobEnded" : "blowRefused", (long long)n);
    DebugLog(std::string(line));
}
/* T-1199 fold 2 TEST-ONLY (items.cpp `lootorder nearest-peer`): 1 = obj's owner faction is another player's (PolicyOtherPlayerFaction -
   a stand-in, or a saved player's record before that player is resolved), whatever the policy and the team; *slot = that player's slot
   (-1 unread). A character is never one. MAIN THREAD (the lever's walk). */
int PolicyObjOtherPlayer(void* obj, int* slot)
{
    *slot = -1;
    if (obj == 0) return 0;
    int down = 0;
    if (KitCharacterPod(obj, &down) != 0) return 0;
    void* fac = 0;
    if (KitObjectFactionPod(obj, &fac) != 1 || fac == 0) return 0;
    if (PolicyOtherPlayerFaction(fac) == 0) return 0;
    *slot = StandInSlotAnyPod(fac);
    return 1;
}

// The requester's faction string id AS THIS GAME KNOWS IT.
//
// Both players' real player factions carry the SAME GameData string id, which is precisely why store.cpp's
// TranslateZoneOwners rewrites <my id> to "coop-peer" in every building record a zone the other game wrote
// carries. So on this machine there are exactly two player-side ids: mine, and "coop-peer" for the other
// player - and a remote requester is always the second one. There is no third player today; when there is,
// this is the function that has to learn a per-peer id, and the swap in store.cpp has to learn it with it.
// review-p6h HIGH-1: `local` is the only thing that says "me". The peer id cannot, because the transport gives
// THE HOST peer id 0 (net/transport.h:127; net/enet_transport.cpp:173 hands out 1,2,3... when hosting and a
// literal 0 when connecting), so on a client game every request from the host used to take the local branch.
std::string PolicyRequesterSid(unsigned int requesterPeer, bool local)
{
    if (!local)
    {
        /* The requester's stand-in BY SLOT - coop-p<slot of the player whose request this is>. `requesterPeer` is the key the request
           arrived with: on the world server's road it carries the acting player's slot, on the old game-to-game link it is that link's
           peer (its announced slot). With no slot known the answer is "" and `owner` mode refuses rather than guesses. */
        ::InterlockedIncrement64(&g_policyRequesterFromPeer);
        const int s = net::PlayerSlotOfKey(requesterPeer);
        return s >= 0 ? coopslot::StandInId(s) : std::string();
    }
    char sid[160]; sid[0] = 0;
    if (LocalPlayerSidPod(sid, 160) != 1) return std::string();
    return std::string(sid);
}

/* The request gate's judgement. count = false: nothing is counted or logged (the `team access` lever's own question, so the
   counters keep meaning real requests); *rule names the rule that decided. */
bool PolicyJudge(void* building, const std::string& requesterFactionSid, bool count, const char** rule)
{
    const char* dummy = 0;
    if (rule == 0) rule = &dummy;
    Bump(&g_checks, count);
    /* T-546 step 4 (decision 481): every member's base is open to every member - before the policy, whatever it is.
       T-1222 (owner 1444): a world resource node (an ore rock) is nobody's - every player takes from it, whatever the policy
       (swaccess::JudgeFirst; the rule order is the kit's). */
    const bool member = MemberRequest(building, requesterFactionSid);
    const int pol = BasePolicyValue();
    const int first = swaccess::JudgeFirst(member, member ? 0 : coop::WorldNodeLiveAnyThread(building), pol);
    if (first == swaccess::kJudgeMember) { Bump(&g_allowedMember, count); *rule = "member"; return true; }
    if (first == swaccess::kJudgeWorldNode) { Bump(&g_allowedWorldNode, count); *rule = "world-node"; return true; }
    if (pol == kPolicyUnknown)
    {
        Bump(&g_unknownEvaluated, count);
        if (count && !g_saidUnknown)
        {
            g_saidUnknown = true;
            ErrorLog("[POLICY] no notebook process has said what this world's base access policy is (no relay link, or the WELCOME push has not landed yet). THIS REQUEST IS BEING JUDGED AS `shared`, which is the default - it is NOT the same as having been told `shared`, and it is reported as basepolicy=unknown. Logged once.");
        }
    }
    if (first == swaccess::kJudgeShared) { Bump(&g_allowedShared, count); *rule = "shared"; return true; }

    char ownerSid[160]; ownerSid[0] = 0;
    void* f = FactionOfBuildingPod(building);
    const int why = FactionSidPod(f, ownerSid, 160);
    if (why != 1 || ownerSid[0] == 0)
    {
        // NOT "allow because we could not tell". Under `owner` and `locked` the whole purpose is to restrict,
        // and an unreadable owner is the one case where allowing would silently defeat the mode. It is refused
        // and counted apart from a real refusal, so a run can tell a policy decision from a read failure.
        Bump(&g_ownerUnreadable, count);
        *rule = "owner-unreadable";
        return false;
    }
    const std::string owner(ownerSid);
    // review-p6h HIGH-2, AND THE ORDER IS THE FIX. This read used to happen inside the classification below, so
    // a failure did not refuse - it made every building of MY OWN faction unrecognisable, and an unrecognised
    // building was then classified as NPC-owned, which the policy deliberately allows. Under `owner`/`locked`
    // that opened this game's whole base for as long as the read kept failing, silently, counted as an ordinary
    // bandit chest. It is now checked BEFORE the classification and refuses, exactly as an unreadable BUILDING
    // owner does twelve lines above - the two failures now agree about what "we could not tell" means.
    char mine[160]; mine[0] = 0;
    const int mineWhy = LocalPlayerSidPod(mine, 160);
    if (mineWhy != 1)
    {
        // P6u / review-p6m MEDIUM-1: ONE REFUSAL, ONE COUNTER. `mineWasStandIn` used to be a strict SUBSET of
        // `mineUnreadable` - both were incremented for the same event - so `basePolicy3[...]=7,7` read as
        // "seven read failures, seven of them stand-ins" when it meant "zero read failures", and nothing on
        // the line said to subtract. The three causes are now disjoint and each says what it measures:
        //   3  nothing resolved at all - no faction manager yet, or no faction in it carries +0x250. That is
        //      a world that has not finished loading, not a fault, and it gets its own name.
        //   0  a faction WAS resolved and its string id could not be read, or read empty. A real read failure.
        //   2  it resolved to the `coop-peer` stand-in itself, by address or by its own string id.
        // All three still REFUSE - that half was already right and is unchanged.
        if (mineWhy == 3) Bump(&g_mineNotYetKnown, count);
        else if (mineWhy == 2) Bump(&g_mineWasStandIn, count);
        else Bump(&g_mineUnreadable, count);
        *rule = "mine-unreadable";
        return false;
    }
    // Reached only with BOTH sids read: the owner's (why == 1, non-empty) and this game's own. So `notPlayerOwned`
    // now counts one thing - a sid that was READ and matched no player faction on this machine - and can no
    // longer absorb "my own base, misread", which is the conflation review-p6h named.
    const bool ownerIsPlayerSide = IsStandInSid(owner.c_str()) || (owner == std::string(mine));   /* stand1: any stand-in (coop-p<n>) by id */
    const bool isOwner = !requesterFactionSid.empty() && owner == requesterFactionSid;
    // The rule (swaccess::JudgeAfterReads, the kit's order, T-1222):
    //   not-player-owned  a building owned by a real NPC faction - a town shop counter, a bandit chest, a ruin. The base
    //                     access policy is about PLAYER bases (decision 40: "a hosting option attached to the building's
    //                     owner faction"), so it says nothing here and the engine's own rules stand. INTERPRETATION, stated
    //                     rather than measured: decision 40 does not name this case.
    //   `owner`           the owner only.
    //   kPolicyLocked     the owner always; everybody else falls through to the ENGINE'S lock-and-pick, with no plugin
    //                     refusal at all. That is only true while the peer stand-in is not a player faction, which is what
    //                     P028 measures; if it is one, the engine would treat the peer's boxes as ours and `locked` would
    //                     mean nothing, so we refuse here instead. Doors are untouched either way - nothing in this plugin
    //                     gates a door.
    const int after = swaccess::JudgeAfterReads(pol, ownerIsPlayerSide, isOwner,
                                                (ownerIsPlayerSide && pol != kPolicyOwner && !isOwner) ? (PolicyPeerIsPlayer() != 0) : false);
    switch (after)
    {
    case swaccess::kJudgeNotPlayerOwned: Bump(&g_notPlayerOwned, count); *rule = "not-player-owned"; break;
    case swaccess::kJudgeOwner: Bump(&g_allowedOwner, count); *rule = "owner"; break;
    case swaccess::kJudgeOwnerOnly: Bump(&g_refusedOwner, count); *rule = "owner-only"; break;
    case swaccess::kJudgeLockedOwner: Bump(&g_locked, count); *rule = "owner"; break;
    case swaccess::kJudgeLockedRefused: Bump(&g_locked, count); Bump(&g_lockedRefusedFallback, count); *rule = "locked-refused"; break;
    default: Bump(&g_locked, count); *rule = "locked-engine-lock"; break;
    }
    return swaccess::JudgeAllows(after);
}
bool BasePolicyAllows(void* building, const std::string& requesterFactionSid) { return PolicyJudge(building, requesterFactionSid, true, 0); }

/* T-546 step 4: the `team access <slot> [class]` lever - ownerSlot's nearest loaded building (whose RTTI class name contains
   `cls`, when given), met by this game's player as a click and a hover meet it:
   - the building's OWN getDefaultTask (vtable +0x418, the call PlayerInterface::buildingSelected makes first at 0x7FBF86) and its
     OWN getMouseCursor (vtable +0x410, the slot every hooked class's cursor sits in - 0x16AFBB8 / 0x16B15D8 / 0x16B0EC8 ...), each
     through the engine's dispatch, so whatever hook that class reaches answers and counts as it does for a player: the click gate
     (UseableStuff::getDefaultTask's own isThePlayer sites - memberClick / ownedByPeerAnswered / ownedByPeerStranger) and the
     cursor hooks (memberCursor / memberDoorCursor / cursorRemapped / cursorStranger / doorCursorStranger). The line prints the
     two answers and every counter that moved; a class whose getter has no ownership term moves none.
   - the request gate's judgement (PolicyJudge, NOT counted: the request counters keep meaning real requests).
   The six PlayerInterface::buildingSelected sites and the door panel (DoorStuff::getGUIData) are not called: the first issues the
   order, the second builds a panel. Both getters only read. MAIN THREAD. */
namespace {
int g_accessSlot = -1;
std::string g_accessCls;
int g_accessOwned = 0;            /* buildings of that player's faction the walk met (class or not) */
std::string g_accessClsSeen;      /* their classes, each once, when none matched the asked class (the refusal line names them) */
int AccessWant(void* b)
{
    if (StandInSlotAnyPod(FactionOfBuildingPod(b)) != g_accessSlot) return 0;
    ++g_accessOwned;
    if (g_accessCls.empty()) return 1;
    char cls[128]; cls[0] = 0;
    const unsigned int vt = PolicyVtableRvaQuietPod(b);
    if (vt == 0 || coop::PolicyClassNamePod(vt, cls, 128) != 1) std::strcpy(cls, "?");
    if (std::strstr(cls, g_accessCls.c_str()) != 0) return 1;
    if (g_accessClsSeen.find(cls) == std::string::npos && g_accessClsSeen.size() < 400) g_accessClsSeen += std::string(g_accessClsSeen.empty() ? "" : ",") + cls;
    return 0;
}
/* the refusal's words: how many of that player's buildings were met, and their classes when a class was asked */
std::string AccessMissText()
{
    return PN((long long)g_accessOwned) + " of that player's buildings met" + (g_accessClsSeen.empty() ? std::string() : " (classes: " + g_accessClsSeen + ")");
}
typedef unsigned long long (*VtGetterFn)(void*);
/* the object's own virtual getter at `off`, faulting closed: 1 called (*out = the low 32 bits of the answer), 0 not */
int CallVtGetterPod(void* obj, size_t off, unsigned int* out)
{
    __try
    {
        void** vt = *(void***)obj;
        if (!Plaus(vt) || !Plaus(vt[off / 8])) return 0;
        *out = (unsigned int)(((VtGetterFn)vt[off / 8])(obj) & 0xFFFFFFFFull);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
const size_t kVtGetMouseCursor = 0x410, kVtGetDefaultTask = 0x418;
/* the counters the main thread's own click / hover path bumps (ownedByPeerPassedThrough is left out: the navmesh worker bumps it too) */
const int kAccessCounters = 12;
volatile LONGLONG* const kAccessCounter[kAccessCounters] = { &g_memberClick, &g_ownedByPeerAnswered, &g_ownedByPeerAnsweredClick, &g_ownedByPeerStranger,
    &g_memberCursor, &g_memberCursorOther, &g_cursorRemapped, &g_cursorOtherAnswer, &g_cursorStranger, &g_memberDoorCursor, &g_doorCursorStranger, &g_memberDoorPanel };
const char* const kAccessCounterName[kAccessCounters] = { "memberClick", "ownedByPeerAnswered", "ownedByPeerAnsweredClick", "ownedByPeerStranger",
    "memberCursor", "memberCursorOther", "cursorRemapped", "cursorOtherAnswer", "cursorStranger", "memberDoorCursor", "doorCursorStranger", "memberDoorPanel" };
/* the classes whose getDefaultTask (+0x418) and getMouseCursor (+0x410) were read (policy.cpp's class table; capstone on the
   1.0.65 vtables 0x16AF7A8 / 0x16B11C8 / 0x16B0AB8: 0x2AB390 / 0x2991F0 / 0x2ADBC0 and 0x546C30 / 0x547010) - only these are called */
bool GettersRead(const char* cls)
{
    static const char* const kRead[6] = { ".?AVStorageBuilding@@", ".?AVUseableStuff@@", ".?AVDoorStuff@@", ".?AVResearchBuilding@@", ".?AVTurretBuilding@@", ".?AVLightBuilding@@" };
    for (int i = 0; i < 6; ++i) if (std::strcmp(cls, kRead[i]) == 0) return true;
    return false;
}
std::string MovedSince(const LONGLONG* before)
{
    std::string moved;
    for (int i = 0; i < kAccessCounters; ++i)
    {
        const LONGLONG d = *kAccessCounter[i] - before[i];
        if (d != 0) moved += std::string(moved.empty() ? "" : ",") + kAccessCounterName[i] + "+" + PN((long long)d);
    }
    return moved.empty() ? std::string("none") : moved;
}
long long g_accessProbes = 0;
std::string HexU(unsigned int v) { char b[16]; std::sprintf(b, "0x%X", v); return b; }
}
std::string PolicyTeamAccessProbe(int ownerSlot, const std::string& cls)
{
    const std::string who = "s" + PN((long long)ownerSlot);
    if (EngineWritesBlocked()) return "error team access: no world loaded";
    const int me = MySlotForWire();
    if (ownerSlot == me) return "error team access: " + who + " is this game's own player";
    g_accessSlot = ownerSlot; g_accessCls = cls; g_accessOwned = 0; g_accessClsSeen.clear();
    double dist = 0.0; std::string err; unsigned seen = 0;
    void* b = NearestBuildingWhere(&AccessWant, &dist, &err, &seen);
    g_accessSlot = -1; g_accessCls.clear();
    if (b == 0)
    {
        DebugLog("[TEAM] access " + who + (cls.empty() ? std::string() : " class '" + cls + "'") + ": no loaded building of that player's faction" + (cls.empty() ? std::string() : " of that class") + " (" + err + "; " + PN((long long)seen) + " buildings looked at, " + AccessMissText() + ")");
        return "error team access: no loaded building of " + who + "'s faction";
    }
    ++g_accessProbes;
    const unsigned int vt = PolicyVtableRvaQuietPod(b);
    char name[128]; name[0] = 0;
    if (vt == 0 || PolicyClassNamePod(vt, name, 128) != 1) std::strcpy(name, "?");
    const bool member = TeamSameAnyThread(me, ownerSlot);
    LONGLONG before[kAccessCounters];
    for (int i = 0; i < kAccessCounters; ++i) before[i] = *kAccessCounter[i];
    unsigned int task = 0, cursor = 0;
    const bool read = GettersRead(name);
    const int taskCalled = read ? CallVtGetterPod(b, kVtGetDefaultTask, &task) : 0;
    const int cursorCalled = read ? CallVtGetterPod(b, kVtGetMouseCursor, &cursor) : 0;
    const std::string moved = MovedSince(before);
    const char* rule = "?";
    const bool allowed = PolicyJudge(b, PolicyRequesterSid(0, true), false, &rule);
    DebugLog("[TEAM] access " + who + "'s building " + std::string(name) + " " + PN((long long)dist) + " units away: owner " + who + " team "
             + PN((long long)TeamNoOfSlotAnyThread(ownerSlot)) + ", this player s" + PN((long long)me) + " team " + PN((long long)TeamNoOfSlotAnyThread(me))
             + " -> member=" + (member ? "1" : "0") + "; base policy " + BasePolicyName()
             + (read ? "; getDefaultTask " + (taskCalled ? HexU(task) : std::string("FAULTED")) + ", getMouseCursor " + (cursorCalled ? HexU(cursor) : std::string("FAULTED"))
                     : std::string("; getters not called (a class whose getters were not read)"))
             + "; hooks moved: " + moved
             + "; the request gate would answer " + (allowed ? "allowed" : "REFUSED") + " (" + rule + ", not counted)"
             + " (basePolicyMember allowedMember " + PN(g_allowedMember) + " click " + PN(g_memberClick) + " cursor " + PN(g_memberCursor) + " doorCursor " + PN(g_memberDoorCursor) + "; probes " + PN(g_accessProbes) + ")");
    return std::string("ok team access member=") + (member ? "1" : "0") + " cursor=" + (cursorCalled ? HexU(cursor) : std::string("fault"))
         + " task=" + (taskCalled ? HexU(task) : std::string("fault")) + " hooks=" + moved + " request=" + (allowed ? "allowed" : "refused");
}

/* T-546 step 4b: the `team click <slot> [class]` lever - a REAL click on ownerSlot's nearest loaded building (its RTTI class name
   containing `cls`, when given): the engine's own PlayerInterface::buildingSelected (1.0.65 0x7FBB40) is called for this game's
   player interface with the building and its position, with the interface's click byte (+0x2F3) set for the call and put back
   after it. +0x2F3 is the byte every order in that function is gated on - with it 0 the function only picks the cursor, with it
   set it issues the order (decomp_7fbb40.txt: 0x7F9AB0 / 0x7FA2D0 / 0x7F9CB0 calls each under `*(param_1+0x2f3) != 0`; Read) -
   so the call is a hover-then-click on that building as the mouse makes it: the hooks at the click sites answer and count, the box
   stub answers its owner test, and the order goes to whatever this player has selected. The line lists every main-thread hook
   counter that moved and the box stub's teammate answers. MAIN THREAD (the command channel tick). */
namespace {
unsigned long long kBuildingSelectedRva = 0; static AddrReg kBuildingSelectedRva_reg("PlayerInterfaceBuildingSelected", &kBuildingSelectedRva);   /* Steam_1.0.65 0x7FBB40 */
typedef char (*BuildingSelectedFn)(void* pi, void* building, const float* pos, char flag);
const size_t kFacPlayerInterface = 0x250;
typedef void (*GetPosFn)(void*, float*);
int BuildingPosPod(void* b, float* pos)
{
    __try { void** vt = *(void***)b; float v[3] = { 0, 0, 0 }; ((GetPosFn)vt[8])(b, v); pos[0] = v[0]; pos[1] = v[1]; pos[2] = v[2]; return 1; }   /* vtbl+0x40 getPosition */
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* 1 called (*answer = its bool), 0 faulted; the click byte is put back either way */
int ClickPod(void* pi, void* b, const float* pos, int* answer, int* byteWas)
{
    unsigned char* clickByte = (unsigned char*)pi + kPiClickByte;
    __try
    {
        *byteWas = *clickByte;
        *clickByte = 1;
        const char r = ((BuildingSelectedFn)(g_base + (uintptr_t)kBuildingSelectedRva))(pi, b, pos, 0);
        *clickByte = (unsigned char)*byteWas;
        *answer = r != 0 ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        __try { *clickByte = (unsigned char)*byteWas; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        return 0;
    }
}
void* PlayerInterfacePod(void* faction) { __try { return *(void**)((char*)faction + kFacPlayerInterface); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
long long g_clicks = 0;
}
/* T-1241 (decision 1487 a) TEST-ONLY, READ-ONLY: the cursor this game's hover would show on `building` (any class - a chest may be a
   plain Building with an inventory), for the `cursortest hover` lever (items.cpp). The hover is PlayerInterface::buildingSelected
   with the click byte clear; it SETS the GUI's cursor, so it is not called. Its reads are made here in its own order
   (swaccess::BoxHoverCursor, thingaccess.h, for the order and the sources), each through the building's own virtual as the hover
   makes it; its ownership test is OwnedByAPlayerFaction 0x546340 (decomp_546340: the faction's +0x250 - a read), called through
   the hook's trampoline for the engine's answer and then answered as the hook answers at the hover's sites (swaccess::HoverOwned)
   for the mod's. Nothing is written and no counter moves. MAIN THREAD. */
namespace {
const size_t kPiBusyByte = 0x268, kBldSeatByte = 0x1A0, kInvCount = 0x18, kFacFreeByte = 0x1D0;
const size_t kChrRoadByte = 0x3A8;
struct HoverReads { int engineOwned; int selectable; int busy; int built; int inUse; int seat; int fnType; int kind; int haveInv; int invCount; int factionFree; void* fac;
                    /* T-1241 the getter road (no box): vtable +0x300 and its +0x3A8 byte, where vtable +0x410 leads, and UseableStuff::
                       getMouseCursor's own owner steps (the faction's +0x250, the lock test +0x408) with the engine's answer */
                    int getterRoad; int character; int useableGetter; unsigned int getterRva; int facPlayer; int hasLock; int engineGetter; int liveGetter; };
/* 1 read, 0 faulted or a virtual that is no code pointer. NO std::string (C2712). */
int HoverReadPod(void* b, void* pi, HoverReads* r)
{
    std::memset(r, 0, sizeof(*r));
    __try
    {
        void** vt = *(void***)b;
        if (!Plaus(vt)) return 0;
        const size_t slots[7] = { 0x58, 0x108, 0x228, 0x308, 0x2F0, 0x358, 0x160 };
        for (int i = 0; i < 7; ++i) if (!Plaus(vt[slots[i] / 8])) return 0;
        typedef void* (*PtrFn)(void*);
        typedef char (*ByteFn)(void*);
        typedef const char* (*BytePtrFn)(void*);
        typedef int (*IntFn)(void*);
        r->fac = ((PtrFn)vt[0x58 / 8])(b);
        if (orig_OwnedByAPlayerFaction != 0) r->engineOwned = orig_OwnedByAPlayerFaction(b) != 0 ? 1 : 0;
        else r->engineOwned = (Plaus(r->fac) && *(void**)((char*)r->fac + kFacPlayerInterface) != 0) ? 1 : 0;   /* 0x546340's own test */
        r->selectable = ((ByteFn)vt[0x108 / 8])(b) != 0 ? 1 : 0;
        r->busy = (Plaus(pi) && *((unsigned char*)pi + kPiBusyByte) != 0) ? 1 : 0;
        const char* built = ((BytePtrFn)vt[0x228 / 8])(b);
        r->built = (Plaus((void*)built) && *built != 0) ? 1 : 0;
        r->inUse = ((ByteFn)vt[0x308 / 8])(b) != 0 ? 1 : 0;
        r->seat = *((unsigned char*)b + kBldSeatByte) != 0 ? 1 : 0;
        r->fnType = ((IntFn)vt[0x2F0 / 8])(b);
        r->kind = ((IntFn)vt[0x358 / 8])(b);
        void* inv = ((PtrFn)vt[0x160 / 8])(b);
        r->haveInv = Plaus(inv) ? 1 : 0;
        r->invCount = r->haveInv ? *(int*)((char*)inv + kInvCount) : 0;
        r->factionFree = (Plaus(r->fac) && *((unsigned char*)r->fac + kFacFreeByte) != 0) ? 1 : 0;
        /* T-1241 THE GETTER ROAD (decomp_7fbb40 :115-152): no box -> the hover's +0x300 read, then the building's own getMouseCursor
           (+0x410). For UseableStuff that slot is a jmp thunk into UseableStuff::getMouseCursor (the hooked body, kUseableCursorRva),
           whose answer comes from the hook's trampoline (the engine's own code, no counter); the mod's remap is made by
           swaccess::UseableCursorMod in PolicyBoxHoverRead. Any other getter is not called. */
        r->engineGetter = -1;
        r->liveGetter = -1;
        if (!swaccess::HoverIsBox(r->fnType, r->kind))
        {
            const size_t gslots[3] = { 0x300, 0x410, 0x408 };
            for (int i = 0; i < 3; ++i) if (!Plaus(vt[gslots[i] / 8])) return 0;
            r->getterRoad = 1;
            void* chr = ((PtrFn)vt[0x300 / 8])(b);
            r->character = (Plaus(chr) && *((unsigned char*)chr + kChrRoadByte) != 0) ? 1 : 0;
            const unsigned char* g = (const unsigned char*)vt[0x410 / 8];
            uintptr_t dest = (uintptr_t)g;
            if (g[0] == 0xE9) dest = (uintptr_t)g + 5 + (intptr_t)*(const int*)(g + 1);   /* the vtable's jmp thunk */
            r->getterRva = (g_base != 0 && dest > g_base) ? (unsigned int)(dest - g_base) : 0;
            r->useableGetter = (kUseableCursorRva != 0 && g_base != 0 && dest == g_base + (uintptr_t)kUseableCursorRva) ? 1 : 0;
            if (r->useableGetter != 0)
            {   /* 0x546C30's own owner steps, read for the line: the faction's player interface, then the lock test */
                r->facPlayer = (Plaus(r->fac) && *(void**)((char*)r->fac + kFacPlayerInterface) != 0) ? 1 : 0;
                r->hasLock = ((ByteFn)vt[0x408 / 8])(b) != 0 ? 1 : 0;
                if (orig_UseableCursor != 0) r->engineGetter = (int)orig_UseableCursor(b);
                if (orig_UseableCursor != 0) r->liveGetter = (int)detour_UseableCursor(b);   /* the mod's live answer, as the real hover gets it (its counters move once) */
                else r->engineGetter = (int)((UseableCursorFn)vt[0x410 / 8])(b);   /* no hook: the slot is the engine's own */
            }
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
std::string HoverCursorText(int c) { return c >= 0 ? HexU((unsigned int)c) : (c == swaccess::kHoverNoCursor ? std::string("none") : std::string("unread")); }
}
bool PolicyBoxHoverRead(void* building, std::string* text)
{
    if (EngineWritesBlocked()) { *text = "no world loaded"; return false; }
    if (!Plaus(building)) { *text = "no building"; return false; }
    void* pi = PlayerInterfacePod((void*)LocalPlayerFaction());
    HoverReads r;
    if (HoverReadPod(building, pi, &r) != 1) { *text = "the building's reads faulted (a virtual that is no code pointer, or a read that faulted) - nothing read"; return false; }
    const unsigned int vt = PolicyVtableRvaQuietPod(building);
    char cls[128]; cls[0] = 0;
    if (vt == 0 || PolicyClassNamePod(vt, cls, 128) != 1) std::strcpy(cls, "?");
    char sid[160]; sid[0] = 0;
    if (!Plaus(r.fac) || FactionSidPod(r.fac, sid, 160) != 1 || sid[0] == 0) std::strcpy(sid, "?");
    const int me = MySlotForWire();
    const int ownerSlot = StandInSlotAnyPod(r.fac);
    const bool shared = BasePolicyValue() == kPolicyShared;
    const bool inTeam = MineInTeam();
    const bool member = inTeam && TeammateFaction(r.fac);
    /* T-1241 (run T2056): the cursor hook's member answer - a teammate, or the owner's kit-table class that clears the take's stealing
       (swaccess::CursorLikeOwn, the detour's own call); friend = an allowed friend that is no teammate */
    const int ownerWho = PolicyKitClassOf(r.fac);
    const bool likeOwn = swaccess::CursorLikeOwn(member, ownerWho);
    const bool standIn = Plaus(r.fac) && IsStandInFaction((::Faction*)r.fac);
    const bool hooked = orig_OwnedByAPlayerFaction != 0;
    const int node = (r.engineOwned == 0 && hooked) ? WorldNodeLiveAnyThread(building) : 0;
    const int modOwned = hooked ? swaccess::HoverOwned(r.engineOwned, node, shared, inTeam, member, standIn, vt != 0 && vt == kVtStorageBuilding) : r.engineOwned;
    swaccess::HoverTerms t = { modOwned, r.selectable, r.busy, r.built, r.inUse, r.seat, r.fnType, r.kind, r.haveInv, r.invCount, r.factionFree };
    int cursor = swaccess::BoxHoverCursor(t);
    t.owned = r.engineOwned;
    int engineCursor = swaccess::BoxHoverCursor(t);
    /* T-1241 (run T2045): no box -> the getter road; for a UseableStuff the cursor is UseableStuff::getMouseCursor's answer, which
       reads the owner itself (the faction's +0x250), remapped as the mod's hook remaps it (swaccess::UseableCursorMod) */
    std::string road = "box";
    if (cursor == swaccess::kHoverOwnGetter && r.getterRoad != 0)
    {
        const bool cursorHooked = orig_UseableCursor != 0;
        const int gNode = (r.useableGetter != 0 && cursorHooked && (r.engineGetter == swaccess::kHoverPickLock || r.engineGetter == swaccess::kHoverSteal))
                          ? WorldNodeLiveAnyThread(building) : 0;
        const int mirrorGetter = (r.useableGetter != 0 && cursorHooked)
                              ? swaccess::UseableCursorMod(r.engineGetter, gNode, likeOwn, shared && standIn, vt != 0 && vt == kVtStorageBuilding) : r.engineGetter;
        /* the verdict is the live hook's answer; the mirror is a cross-check, its disagreement printed */
        const int modGetter = (r.useableGetter != 0 && cursorHooked && r.liveGetter >= 0) ? r.liveGetter : mirrorGetter;
        cursor = swaccess::GetterRoadCursor(r.character, r.fnType, r.useableGetter, modGetter);
        engineCursor = swaccess::GetterRoadCursor(r.character, r.fnType, r.useableGetter, r.engineGetter);
        road = "getter (vtable +0x410 -> rva " + HexU(r.getterRva) + (r.useableGetter ? std::string(" = UseableStuff::getMouseCursor") : std::string(", another class's getter - not called"))
             + ") steps: +0x300 character=" + PN((long long)r.character) + " fnType=" + HexU((unsigned int)r.fnType)
             + (r.useableGetter ? " ownerFaction+0x250 playerInterface=" + PN((long long)r.facPlayer) + " inv=" + PN((long long)r.haveInv)
                                  + " hasLock=" + PN((long long)r.hasLock) + " engineGetter=" + HexU((unsigned int)r.engineGetter)
                                  + " (" + swaccess::HoverCursorMeaning(r.engineGetter) + ") modGetter=" + HexU((unsigned int)modGetter)
                                  + " (" + swaccess::HoverCursorMeaning(modGetter) + ") cursorHook=" + std::string(cursorHooked ? "1" : "0")
                                  + " member=" + std::string(member ? "1" : "0") + " peerObject=" + std::string(shared && standIn ? "1" : "0")
                                  + " storageClass=" + std::string(vt != 0 && vt == kVtStorageBuilding ? "1" : "0") + " worldNode=" + PN((long long)gNode)
                                  + " liveHook=" + HexU((unsigned int)r.liveGetter) + " mirror=" + HexU((unsigned int)mirrorGetter)
                                  + std::string(r.liveGetter >= 0 && r.liveGetter != mirrorGetter ? " MIRROR-MISMATCH" : "")
                                : std::string());
    }
    *text = "cursor=" + HoverCursorText(cursor) + " (" + swaccess::HoverCursorMeaning(cursor) + ")"
          + " engineAlone=" + HoverCursorText(engineCursor) + " (" + swaccess::HoverCursorMeaning(engineCursor) + ")"
          + " ours=" + std::string(modOwned ? "1" : "0") + " engineOwned=" + std::string(r.engineOwned ? "1" : "0")
          + " kitWho=" + PN((long long)ownerWho) + " friend=" + std::string(likeOwn && !member ? "1" : "0") + " likeOwn=" + std::string(likeOwn ? "1" : "0")
          + " ownerFaction='" + std::string(sid) + "' ownerSlot=" + PN((long long)ownerSlot) + " thisSlot=" + PN((long long)me)
          + " member=" + std::string(member ? "1" : "0") + " standIn=" + std::string(standIn ? "1" : "0") + " basePolicy=" + BasePolicyName()
          + " class=" + std::string(cls) + " hook=" + std::string(hooked ? "1" : "0")
          + " | reads selectable=" + PN((long long)r.selectable) + " busy=" + PN((long long)r.busy) + " built=" + PN((long long)r.built)
          + " inUse=" + PN((long long)r.inUse) + " seat=" + PN((long long)r.seat) + " fnType=" + HexU((unsigned int)r.fnType) + " kind=" + HexU((unsigned int)r.kind)
          + " box=" + std::string(swaccess::HoverIsBox(r.fnType, r.kind) ? "1" : "0") + " inv=" + PN((long long)r.haveInv) + " items=" + PN((long long)r.invCount)
          + " factionFree=" + PN((long long)r.factionFree) + " worldNode=" + PN((long long)node)
          + " | road=" + road
          + " (PlayerInterface::buildingSelected's hover reads, made in its order; it is not called because it sets the cursor - read-only)";
    return true;
}

std::string PolicyTeamClick(int ownerSlot, const std::string& cls)
{
    const std::string who = "s" + PN((long long)ownerSlot);
    if (EngineWritesBlocked()) return "error team click: no world loaded";
    if (kBuildingSelectedRva == 0 || g_base == 0) return "error team click: no address row for PlayerInterface::buildingSelected";
    const int me = MySlotForWire();
    if (ownerSlot == me) return "error team click: " + who + " is this game's own player";
    void* pi = PlayerInterfacePod((void*)LocalPlayerFaction());
    if (!Plaus(pi)) return "error team click: this game's player faction has no player interface";
    g_accessSlot = ownerSlot; g_accessCls = cls; g_accessOwned = 0; g_accessClsSeen.clear();
    double dist = 0.0; std::string err; unsigned seen = 0;
    void* b = NearestBuildingWhere(&AccessWant, &dist, &err, &seen);
    g_accessSlot = -1; g_accessCls.clear();
    if (b == 0)
    {
        DebugLog("[TEAM] click " + who + (cls.empty() ? std::string() : " class '" + cls + "'") + ": no loaded building of that player's faction" + (cls.empty() ? std::string() : " of that class") + " (" + err + "; " + PN((long long)seen) + " buildings looked at, " + AccessMissText() + ")");
        return "error team click: no loaded building of " + who + "'s faction";
    }
    float pos[3] = { 0, 0, 0 };
    if (BuildingPosPod(b, pos) != 1) return "error team click: the building's position could not be read";
    const unsigned int vt = PolicyVtableRvaQuietPod(b);
    char name[128]; name[0] = 0;
    if (vt == 0 || PolicyClassNamePod(vt, name, 128) != 1) std::strcpy(name, "?");
    const bool member = TeamSameAnyThread(me, ownerSlot);
    LONGLONG before[kAccessCounters];
    for (int i = 0; i < kAccessCounters; ++i) before[i] = *kAccessCounter[i];
    const LONGLONG hits0 = g_boxCells != 0 ? g_boxCells->hits : 0;
    int answer = 0, byteWas = 0;
    const int called = ClickPod(pi, b, pos, &answer, &byteWas);
    ++g_clicks;
    const std::string moved = MovedSince(before);
    const long long boxHits = g_boxCells != 0 ? (long long)(g_boxCells->hits - hits0) : -1;
    DebugLog("[TEAM] click " + who + "'s building " + std::string(name) + " " + PN((long long)dist) + " units away: member=" + (member ? "1" : "0") + "; base policy "
             + BasePolicyName() + "; PlayerInterface::buildingSelected " + (called ? (answer ? std::string("answered 1") : std::string("answered 0")) : std::string("FAULTED"))
             + " (click byte was " + PN((long long)byteWas) + ", put back); hooks moved: " + moved + "; box stub teammate answers +"
             + (boxHits < 0 ? std::string("n/a (not patched: ") + g_boxWhy + ")" : PN(boxHits)) + " (cells held " + PN((long long)g_boxHeld) + "; clicks " + PN(g_clicks) + ")");
    return std::string("ok team click member=") + (member ? "1" : "0") + " called=" + (called ? "1" : "0") + " hooks=" + moved + " boxHits=" + (boxHits < 0 ? std::string("n/a") : PN(boxHits));
}
/* T-1079 TEST-ONLY: the `team click` road on a building the caller names (the rcgive lever's box, found by its key): the engine's own
   PlayerInterface::buildingSelected with the click byte set for the call and put back, so the order goes to whatever this player has
   selected and the engine's own task opens the window. MAIN THREAD. */
int PolicyClickBuilding(void* building, int* answer, int* byteWas)
{
    *answer = 0; *byteWas = -1;
    if (EngineWritesBlocked() || kBuildingSelectedRva == 0 || g_base == 0 || !Plaus(building)) return -1;
    void* pi = PlayerInterfacePod((void*)LocalPlayerFaction());
    if (!Plaus(pi)) return -2;
    float pos[3] = { 0, 0, 0 };
    if (BuildingPosPod(building, pos) != 1) return -3;
    const int called = ClickPod(pi, building, pos, answer, byteWas);
    ++g_clicks;
    return called;
}
/* T-1191 TEST-ONLY: the player's LEFT click on a building (Read, 1.0.65 addresses). PlayerInterface::update 0x800A80 sets +0x2F1 on
   the frame the left button is released (decomp_800a80 :90 - DAT_142132413 the button now, DAT_142132282 last frame) and +0x2F3 on
   the right button's release (:95). The frame's pick 0x7FF6B0 hands the building under the cursor to buildingSelected(pi, b, pos, 0)
   (decomp_7ff6b0 :340). There every order is gated on +0x2F3; with it clear only the cursor is picked, and the tail (decomp_7fbb40
   :346-347) hands the object to the select call 0x7F8460 when +0x2F1 is set -> 0x7F7380(pi, b, 1): the building becomes the selected
   object (+0x250..+0x263 = its hand's ids, decomp_7f7380 :95-99) and its vtable +0x130 runs (:104; ProductionBuilding and
   StorageBuilding: 0x54FA10 - the click sound, then, when built (+0x228) and its faction (+0x58) has a player interface (+0x250),
   ForgottenGUI 0x6E5EA0 shows the building's own inventory window; decomp_54fa10 :34-39). No distance is tested on this road (Read:
   none in 0x7F8460 / 0x7F7380 / 0x54FA10 / 0x6E5EA0); a move out of the window meets the trade check 0x70C6C0 later. The call
   hands the furniture's occupant instead when one holds it (decomp_7fbb40 :124-141), as the game does. MAIN THREAD. */
namespace {
const size_t kPiLeftByte = 0x2F1, kPiSelHand = 0x250, kObjHandIds = 0x60;
int LeftClickPod(void* pi, void* b, const float* pos, int* answer, int* leftWas, int* rightWas)
{
    unsigned char* lb = (unsigned char*)pi + kPiLeftByte;
    unsigned char* rb = (unsigned char*)pi + kPiClickByte;
    __try
    {
        *leftWas = *lb; *rightWas = *rb;
        *lb = 1; *rb = 0;
        const char r = ((BuildingSelectedFn)(g_base + (uintptr_t)kBuildingSelectedRva))(pi, b, pos, 0);
        *lb = (unsigned char)*leftWas; *rb = (unsigned char)*rightWas;
        *answer = r != 0 ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        __try { *lb = (unsigned char)*leftWas; *rb = (unsigned char)*rightWas; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        return 0;
    }
}
/* the interface's selected object is b: its five hand words equal b's hand words (decomp_7f7380 :95-99). -1 unread. */
int SelectedIsPod(void* pi, void* b)
{
    __try { return std::memcmp((const char*)pi + kPiSelHand, (const char*)b + kObjHandIds, 0x14) == 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* 0x54FA10's own test: built (vtable +0x228 -> a byte) and the faction (vtable +0x58) has a player interface (+0x250). -1 unread. */
int SelectGatePod(void* b)
{
    __try
    {
        void** vt = *(void***)b;
        typedef const char* (*BuiltFn)(void*);
        typedef void* (*FacFn)(void*);
        const char* built = ((BuiltFn)vt[0x228 / 8])(b);
        if (!Plaus((void*)built) || *built == 0) return 0;
        void* f = ((FacFn)vt[0x58 / 8])(b);
        if (!Plaus(f)) return 0;
        return *(void**)((char*)f + kFacPlayerInterface) != 0 ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
}
int PolicyLeftClickBuilding(void* building, int* answer, int* leftWas, int* rightWas, int* selected, int* gate)
{
    *answer = 0; *leftWas = -1; *rightWas = -1; *selected = -1; *gate = -1;
    if (EngineWritesBlocked() || kBuildingSelectedRva == 0 || g_base == 0 || !Plaus(building)) return -1;
    void* pi = PlayerInterfacePod((void*)LocalPlayerFaction());
    if (!Plaus(pi)) return -2;
    float pos[3] = { 0, 0, 0 };
    if (BuildingPosPod(building, pos) != 1) return -3;
    *gate = SelectGatePod(building);
    const int called = LeftClickPod(pi, building, pos, answer, leftWas, rightWas);
    ++g_clicks;
    *selected = SelectedIsPod(pi, building);
    return called;
}
namespace {
/* T-1191: the building's own faction field (RootObject +0x10, read flat - not the getter). 1 read, -1 faulted. */
int OwnFactionFieldPod(void* b, void** out)
{
    __try { *out = *(void**)((char*)b + 0x10); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* T-1191: the finished byte the select virtual 0x54FA10 tests (vtable +0x228 -> a byte). 1 / 0, -1 unread. */
int BuiltBytePod(void* b)
{
    __try
    {
        void** vt = *(void***)b;
        typedef const char* (*BuiltFn)(void*);
        const char* built = ((BuiltFn)vt[0x228 / 8])(b);
        if (!Plaus((void*)built)) return -1;
        return *built != 0 ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
}
/* T-1222 (owner 1444): A LEFT CLICK ON A WORLD RESOURCE NODE (an ore rock) OPENS THE ROCK'S OWN INVENTORY WINDOW, on every game and
   whatever the player count (solo with the mod loaded too). The engine's left click selects the building and runs its select virtual
   (Building vtable +0x130 = 1.0.65 0x54FA10 / 1.0.68 0x5504A0 for Building, StorageBuilding and ProductionBuilding alike, through the
   thunk 0x3B741 / 0x3B769; Read from both executables' vtables), which plays the click sound and opens the window only when the
   building is built (vtable +0x228) and its faction has a player interface (+0x250) - ForgottenGUI 0x6E5EA0 / 0x6E6640 called with
   (the GUI object, the building + 0x58) (decomp_54fa10 :34-39). A rock keeps 'No Faction' (its miner's claim is skipped, build.cpp
   detour_setfaction), so the engine opens nothing for anyone. The detour runs the engine's select first, unchanged, and then - only
   for a world node (WorldNodeLiveAnyThread), built, whose window the engine's own gate did not open (swaccess::NodeLeftOpens) - makes
   the same call itself. Every other building (town-owned, abandoned, machines, boxes) costs one world-node read and nothing else.
   Calling the window twice only shows it again (decomp_6e5ea0 :48-52). No message, no wire change. MAIN THREAD (the selection road,
   decomp_7f7380 :84,104); a call on another thread is counted and left alone. */
int ObjectPositionKey(void* obj, char* out, int cap, const char* suffix, int countIt, int podPos);   /* items.cpp (items.h): the P7n key, for the log line */
namespace {
unsigned long long kBuildingOnSelectRva = 0; static AddrReg kBuildingOnSelectRva_reg("BuildingOnSelect", &kBuildingOnSelectRva);   /* Steam_1.0.65 0x54FA10 / 1.0.68 0x5504A0 - HOOKED */
unsigned long long kNodeWindowRva = 0; static AddrReg kNodeWindowRva_reg("ForgottenGuiBuildingWindow", &kNodeWindowRva, kAddrUseCallOnly);   /* Steam_1.0.65 0x6E5EA0 / 1.0.68 0x6E6640 - only called */
unsigned long long kNodeGuiRva = 0; static AddrReg kNodeGuiRva_reg("ForgottenGui", &kNodeGuiRva);   /* Steam_1.0.65 0x2132750: the GUI object itself */
typedef void (*BuildingOnSelectFn)(void* building);
typedef void* (*NodeWindowFn)(void* gui, void* hand);
BuildingOnSelectFn orig_BuildingOnSelect = 0;
const size_t kNodeHandOff = 0x58;   /* the select virtual's own second argument: the building + 0x58 (decomp_54fa10 :37, param_1 + 0xb) */
int g_nodeLeftHook = 0;
volatile LONGLONG g_worldNodeLeftOpen = 0, g_nodeLeftOffMain = 0, g_nodeLeftFault = 0;
long long g_nodeLeftSaid = 0;
DWORD g_nodeLeftSaidAt = 0;
const long long kNodeLeftSayCap = 20;        /* a line for each of the first 20 opens, then at most one every 30 s; the report keeps counting */
const DWORD kNodeLeftSayGapMs = 30000u;
/* 1 called (*win = what it returned), 0 faulted. NO std::string (C2712). */
int NodeWindowPod(void* b, void** win)
{
    *win = 0;
    __try
    {
        *win = ((NodeWindowFn)(g_base + (uintptr_t)kNodeWindowRva))((void*)(g_base + (uintptr_t)kNodeGuiRva), (char*)b + kNodeHandOff);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void NodeLeftSay(void* b, int gate, int shown, void* win)
{
    const DWORD now = ::GetTickCount();
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlNodeLeftSaid, "[POLICY] world-node left", 0, 0)) == kLogGateDrop && (DWORD)(now - g_nodeLeftSaidAt) < kNodeLeftSayGapMs) return;
    ++g_nodeLeftSaid;
    g_nodeLeftSaidAt = now;
    char k[160]; k[0] = 0;
    if (ObjectPositionKey(b, k, (int)sizeof(k), "", 3, 0) == 0) k[0] = 0;
    RateLogOut(sw_qd, "[POLICY] world-node left click: building " + std::string(k[0] != 0 ? k : "(key unread)") + " - the world-node open fired: "
             + (shown == 1 ? std::string("window shown (") + (win != 0 ? "a window" : "no window") + " returned)" : std::string("the window call FAULTED"))
             + "; the engine's own gate was " + PN((long long)gate) + " (0 = it opened nothing); opens " + PN(g_worldNodeLeftOpen)
             + " faults " + PN(g_nodeLeftFault) + (g_nodeLeftSaid == kNodeLeftSayCap ? " - from here at most one line every 30 s; the report keeps counting" : ""));
}
/* T-1250 (owners 1187 a / 1499 / 1554 b): A TEAMMATE'S BUILDING OPENS ITS WINDOW ON A LEFT CLICK, as this player's own does. On this
   game a teammate's machine, bench, cage or box belongs to that player's stand-in faction, which has no player interface, so the
   select virtual's own gate opens nothing (Read, decomp_54fa10 :34-38). For a built building whose owner faction (vtable +0x58) is in
   this game's teammate list (g_kitMates: the team table's factions as PolicyTeammateFactions gives them, the same list every team
   cell set takes; empty with no team, so nothing is read then) the detour makes the ore rock's call (swaccess::TeamLeftOpens).
   Moving items in that window: the engine marks the building's window record +10 only when the owner has a player interface
   (decomp_6e4ea0: entry +8 = 0, +9 = 1, +10 = that test), so its own stealing decision 0x710B70 answers 'stealing' and would send the
   move to the strict place test of 0x70C6C0; the T-942 site-1 hook (detour_StealFlag) answers 'not stealing' for a teammate's pair,
   so the move meets the plain trade range as this player's own building does. MAIN THREAD; a call on another thread is counted. */
volatile LONGLONG g_teamLeftOpen = 0, g_teamLeftFault = 0, g_teamLeftOffMain = 0, g_teamLeftNotMate = 0;
long long g_teamLeftSaid = 0;
DWORD g_teamLeftSaidAt = 0;
/* the building's owner faction as the select virtual reads it (vtable +0x58); 1 read, 0 faulted */
int TeamLeftFacPod(void* b, void** fac)
{
    *fac = 0;
    __try { *fac = ((void* (*)(void*))((*(void***)b)[0x58 / 8]))(b); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *fac = 0; return 0; }
}
void TeamLeftSay(void* b, int gate, int shown, void* win)
{
    const DWORD now = ::GetTickCount();
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlTeamLeftSaid, "[POLICY] teammate left", 0, 0)) == kLogGateDrop && (DWORD)(now - g_teamLeftSaidAt) < kNodeLeftSayGapMs) return;
    ++g_teamLeftSaid;
    g_teamLeftSaidAt = now;
    char k[160]; k[0] = 0;
    if (ObjectPositionKey(b, k, (int)sizeof(k), "", 3, 0) == 0) k[0] = 0;
    RateLogOut(sw_qd, "[POLICY] teammate left click: building " + std::string(k[0] != 0 ? k : "(key unread)") + " (a teammate's) - its window "
             + (shown == 1 ? std::string("shown (") + (win != 0 ? "a window" : "no window") + " returned)" : std::string("call FAULTED"))
             + "; the engine's own gate was " + PN((long long)gate) + " (0 = it opened nothing); opened " + PN(g_teamLeftOpen)
             + " faults " + PN(g_teamLeftFault) + (g_teamLeftSaid == kNodeLeftSayCap ? " - from here at most one line every 30 s; the report keeps counting" : ""));
}
/* T-1488 (log only): returns the teammate test's answer for the left-select log line - 1 a teammate's building, 0 not (or no
   team), -1 not read (another thread, or the owner faction's read faulted); what the function does is unchanged */
int TeamLeftOpen(void* b)
{
    if (g_kitMatesN <= 0) return 0;   /* no team: nothing is read */
    const unsigned long m = coop::StoreMainThreadId();
    if (m != 0 && ::GetCurrentThreadId() != (DWORD)m) { ::InterlockedIncrement64(&g_teamLeftOffMain); return -1; }
    void* fac = 0;
    if (TeamLeftFacPod(b, &fac) != 1) return -1;
    const int mate = teamstub::MateCellsHas(g_kitMates, g_kitMatesN, fac);
    if (mate != 1) { ::InterlockedIncrement64(&g_teamLeftNotMate); return mate; }
    const int gate = SelectGatePod(b);
    if (!swaccess::TeamLeftOpens(mate, BuiltBytePod(b), gate)) return mate;
    void* win = 0;
    const int shown = NodeWindowPod(b, &win);
    ::InterlockedIncrement64(shown == 1 ? &g_teamLeftOpen : &g_teamLeftFault);
    TeamLeftSay(b, gate, shown, win);
    return mate;
}
/* T-1488 (log only): one line per left select of a building - its position key, whether it is a world node and whether it is a
   teammate's; keyed per building, the first lines of each in full, then a count a minute (coop_log.h SW_QUIETLOG). Main thread only
   (the key is built from the building's position, as NodeLeftSay / TeamLeftSay build it). */
swlogbudget::Gate g_qLeftSelect;
void LeftSelectLog(void* b, int node, int mate)
{
    const unsigned long m = coop::StoreMainThreadId();
    if (m != 0 && ::GetCurrentThreadId() != (DWORD)m) return;
    char k[160]; k[0] = 0;
    if (ObjectPositionKey(b, k, (int)sizeof(k), "", 3, 0) == 0) k[0] = 0;
    SW_QUIETLOG(g_qLeftSelect, "[POLICY] left select building", swlogbudget::KeyOf(k), k,
                "[POLICY] left select building key=" + std::string(k[0] != 0 ? k : "(key unread)") + " node=" + PN((long long)node)
                + " mate=" + PN((long long)mate));
}
void detour_BuildingOnSelect(void* b)
{
    orig_BuildingOnSelect(b);
    if (g_base == 0 || kNodeWindowRva == 0 || kNodeGuiRva == 0 || !Plaus(b)) return;
    const int node = coop::WorldNodeLiveAnyThread(b);
    if (node != 1) { const int mate = TeamLeftOpen(b); LeftSelectLog(b, node, mate); return; }   /* T-1250: a teammate's building; every other building: the engine's select alone */
    LeftSelectLog(b, node, -1);   /* T-1488 (log only): a world node - the teammate test is not made on this road */
    const unsigned long m = coop::StoreMainThreadId();
    if (m != 0 && ::GetCurrentThreadId() != (DWORD)m) { ::InterlockedIncrement64(&g_nodeLeftOffMain); return; }
    const int gate = SelectGatePod(b);
    if (!swaccess::NodeLeftOpens(node, BuiltBytePod(b), gate)) return;
    void* win = 0;
    const int shown = NodeWindowPod(b, &win);
    ::InterlockedIncrement64(shown == 1 ? &g_worldNodeLeftOpen : &g_nodeLeftFault);
    NodeLeftSay(b, gate, shown, win);
}
}
/* T-1619 TEST-ONLY (policy.h): the left click's window call for `cursortest open <key> select` - NodeWindowPod (ForgottenGUI's
   building window, 1.0.65 0x6E5EA0, given the building + 0x58) under its own fault guard, the call detour_BuildingOnSelect makes;
   the engine's select virtual, its gate, the log lines and the counters are not touched. 1 called (*win = what it returned),
   0 the call faulted, -1 not called (an address row missing, an implausible building, or not the main thread). MAIN THREAD. */
int PolicyNodeWindowOpen(void* b, void** win)
{
    *win = 0;
    if (g_base == 0 || kNodeWindowRva == 0 || kNodeGuiRva == 0 || !Plaus(b)) return -1;
    const unsigned long m = StoreMainThreadId();
    if (m != 0 && ::GetCurrentThreadId() != (DWORD)m) return -1;
    return NodeWindowPod(b, win);
}
void InstallWorldNodeLeftOpen()
{
    const char* why = "hooked";
    if (kBuildingOnSelectRva == 0 || kNodeWindowRva == 0 || kNodeGuiRva == 0) why = "no address row";
    else if (coop::AddHook((void*)(g_base + kBuildingOnSelectRva), (void*)&detour_BuildingOnSelect, (void**)&orig_BuildingOnSelect) != coop::SUCCESS) why = "AddHook FAILED";
    else g_nodeLeftHook = 1;
    if (g_nodeLeftHook != 0)
        DebugLog("[POLICY] world-node left click: hook installed on the building select virtual (1.0.65 0x54FA10) - a left click on an ore rock opens its own inventory window through ForgottenGUI (1.0.65 0x6E5EA0) when the engine's own gate opened nothing; every other building as before");
    else
        ErrorLog(std::string("[POLICY] world-node left click: NOT installed (") + why + ") - a left click on an ore rock opens no window (the right click's take still works)");
}
std::string PolicyBuildingFactionText(void* building)
{
    rcgive::BFac r;
    if (!Plaus(building)) return rcgive::BFacText(r);
    void* own = 0;
    if (OwnFactionFieldPod(building, &own) == 1) r.own = (own != 0) ? 1 : 0;
    r.built = BuiltBytePod(building);
    void* f = FactionOfBuildingPod(building);
    r.resolved = Plaus(f) ? 1 : 0;
    if (r.resolved == 1)
    {
        r.local = (f == (void*)coop::LocalPlayerFaction()) ? 1 : 0;
        void* pc = 0;
        if (IsPlayerFieldPod(f, &pc) == 1) r.controller = (pc != 0) ? 1 : 0;
        r.standIn = StandInSlotAnyPod(f);
        char sid[96]; sid[0] = 0;
        if (FactionSidPod(f, sid, (int)sizeof(sid)) == 1) r.id = sid;
        r.name = ((::Faction*)f)->getName();
    }
    return rcgive::BFacText(r);
}

/* T-546 step 7: the `team orders <slot>` lever (TEST-ONLY). For this game's own first character and for the first character of player
   `slot`'s faction: the engine's PlayerInterface::isEnemy through its hooked address; the engine's interaction menu built on the
   character (ContextMenu::showContextMenu(pi + 0x48, 1, it), then closed as newPlayerTask closes it) with the last list the engine made
   (sub 1 = the nested menu of a person in a bed or cage; cage 1 = filtered as for a caged character), the list it was shown, and the
   shown orders the base game does not offer on one's own character (withheldShown); and the engine's right-click handler
   characterSelected as a hover (the click byte held at 0 for the call, put back; not made while the player interface is picking a
   target), with the sneaking answers the hook changed. MAIN THREAD. */
namespace {
void* FactionOfPod(void* obj)
{
    __try { void** vt = *(void***)obj; if (!Plaus(vt)) return 0; typedef void* (*FacFn)(void*); return ((FacFn)vt[0x58 / 8])(obj); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void* FirstCharacterOf(void* faction)
{
    if (faction == 0 || coop::GameWorldPtr() == 0) return 0;
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return 0;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        void* ch = (void*)*it;
        if (Plaus(ch) && FactionOfPod(ch) == faction) return ch;
    }
    return 0;
}
int OrdIsEnemyPod(void* pi, void* ch, int* ans)
{
    __try { *ans = ((PiIsEnemyFn)(g_base + (uintptr_t)kPiIsEnemyRva))(pi, ch) != 0 ? 1 : 0; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int OrdMenuPod(void* pi, void* ch)
{
    __try
    {
        ((ShowMenuFn)(g_base + (uintptr_t)kShowMenuRva))((char*)pi + kPiMenu, 1, ch);
        ((ShowMenuFn)(g_base + (uintptr_t)kShowMenuRva))((char*)pi + kPiMenu, 0, 0);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { coop::TalkCursorFaultReset(); return 0; }   /* T-737: the scope's destructor did not run */
}
/* The hover: 1 made, 0 faulted, 2 not made - the player interface is picking a target (+0x2F1 set), where characterSelected hands the
   character to its target-picking call, which gives an order whatever the click byte says. */
int OrdHoverPod(void* pi, void* ch)
{
    unsigned char* clickByte = (unsigned char*)pi + kPiClickByte;
    unsigned char was = 0;
    __try
    {
        if (*((unsigned char*)pi + kPiTargetMode) != 0) return 2;
        was = *clickByte;
        *clickByte = 0;
        ((CharSelectedFn)(g_base + (uintptr_t)kCharSelectedRva))(pi, ch);
        *clickByte = was;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        __try { *clickByte = was; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        coop::TalkCursorFaultReset();   /* T-737: the characterSelected scope's destructor did not run */
        return 0;
    }
}
std::string OrdersOn(void* pi, void* ch, std::string* shownOut, std::string* withheldOut)
{
    *shownOut = "none"; *withheldOut = "none";
    if (ch == 0) return "no loaded character";
    int enemy = 0;
    const int e = OrdIsEnemyPod(pi, ch, &enemy);
    g_capOn = 1; g_capBuilt = 0; g_capRawN = 0; g_capShownN = 0; g_capSub = 0; g_capCage = 0;
    const int m = OrdMenuPod(pi, ch);
    g_capOn = 0;
    const LONG64 sneak0 = g_ordSneakForced, clicks0 = g_ordClicks;
    const int h = OrdHoverPod(pi, ch);
    const std::string raw = swteamord::ListText(g_capRaw, g_capRawN), shown = swteamord::ListText(g_capShown, g_capShownN);
    const std::string notOwn = swteamord::NotOwnIn(g_capShown, g_capShownN, g_capCage != 0);
    if (g_capBuilt != 0) { *shownOut = shown; *withheldOut = notOwn; }
    return std::string("isEnemy=") + (e ? PN((long long)enemy) : std::string("FAULTED"))
         + " menu=" + (!m ? std::string("FAULTED") : g_capBuilt ? std::string("built sub=") + PN((long long)g_capSub) + " cage=" + PN((long long)g_capCage)
                                                               + " engineList=[" + raw + "] shown=[" + shown + "] withheldShown=[" + notOwn + "]"
                                                               : std::string("not built (no selected character?)"))
         + (g_capBuilt != 0 ? " labels=[" + TrLabelsOf(g_capShown, g_capShownN, ch) + "]" : std::string())   /* T-1167: the word each shown entry gets */
         + " hover=" + (h == 1 ? std::string("ok") : h == 2 ? std::string("skipped (picking a target)") : std::string("FAULTED"))
         + " teammateClicks+" + PN((long long)(g_ordClicks - clicks0)) + " sneakForced+" + PN((long long)(g_ordSneakForced - sneak0));
}
}
std::string PolicyTeamOrders(int slot)
{
    const std::string who = "s" + PN((long long)slot);
    if (EngineWritesBlocked()) return "error team orders: no world loaded";
    if (kPiIsEnemyRva == 0 || kShowMenuRva == 0 || kCharSelectedRva == 0 || g_base == 0) return "error team orders: an address row is missing";
    if (g_ordHooks != 5) return "error team orders: " + PN((long long)g_ordHooks) + " of 5 hooks installed";
    if (kMenuEnemyRet == 0 || kOrdHandCharRva == 0) return "error team orders: the menu builder's isEnemy site or hand::getCharacter has no row";
    const int me = MySlotForWire();
    if (slot == me) return "error team orders: " + who + " is this game's own player";
    void* pi = PlayerInterfacePod((void*)LocalPlayerFaction());
    if (!Plaus(pi)) return "error team orders: this game's player faction has no player interface";
    ::Faction* theirs = StandInForSlot(slot);
    if (theirs == 0) theirs = StandInRecordFaction(slot);
    const bool member = TeamSameAnyThread(me, slot);
    const LONG64 forced0 = g_ordEnemyForced, removed0 = g_ordRemoved;
    std::string ownShown, ownWithheld, mateShown, mateWithheld;
    const std::string own = OrdersOn(pi, FirstCharacterOf((void*)LocalPlayerFaction()), &ownShown, &ownWithheld);
    const std::string mate = theirs != 0 ? OrdersOn(pi, FirstCharacterOf((void*)theirs), &mateShown, &mateWithheld) : std::string("no faction for that player here");
    DebugLog("[TEAM] orders " + who + ": member=" + (member ? "1" : "0") + " cells=" + PN((long long)g_ordHeld) + " | own character: " + own + " | " + who
             + "'s character: " + mate + " | enemyForced+" + PN((long long)(g_ordEnemyForced - forced0)) + " removed+" + PN((long long)(g_ordRemoved - removed0)) + " |" + TeamOrdersTokens());
    return std::string("ok team orders member=") + (member ? "1" : "0") + " ownShown=" + ownShown + " ownWithheld=" + ownWithheld
         + " theirShown=" + mateShown + " theirWithheld=" + mateWithheld;
}

#ifdef SW_DEV_BUILD
std::string PolicyTestMenuLists(void* obj)
{
    if (obj == 0 || EngineWritesBlocked() || g_ordHooks != 5 || kShowMenuRva == 0) return "menu not built (no object, no world or a hook missing)";
    void* pi = PlayerInterfacePod((void*)LocalPlayerFaction());
    if (!Plaus(pi)) return "menu not built (no player interface)";
    const LONG64 h0 = g_menuShutHidden;
    g_capOn = 1; g_capBuilt = 0; g_capRawN = 0; g_capShownN = 0; g_capSub = 0; g_capCage = 0;
    const int m = OrdMenuPod(pi, obj);
    g_capOn = 0;
    if (m == 0) return "menu FAULTED";
    if (g_capBuilt == 0) return "menu not built (no selected character?)";
    return "menu engineList=[" + swteamord::ListText(g_capRaw, g_capRawN) + "] shown=[" + swteamord::ListText(g_capShown, g_capShownN) + "] smashOrPickHidden+" + PN((long long)(g_menuShutHidden - h0));
}
#endif
/* T-1406 TEST-ONLY lever `team invitemenu <slot>|npc [click]`: the engine's own interaction menu built on the first loaded character of
   player <slot>'s faction on this game (npc: the loaded character of no player's faction nearest this game's first character) (ContextMenu::showContextMenu(pi + 0x48, 1, it), the same build as `team orders`), the list it
   was shown and whether it holds 'Invite to faction' (the number kInviteOrder) with the word it reads; with `click`, while the
   entry is shown, the menu's own click road is taken as 0x7A7370 takes it - newPlayerTask through its hooked entry with the entry's
   number and the menu's target hand (+0xA8 of the menu object the fill was handed) - so the click hook sends the invitation and
   closes the menu; otherwise the menu is closed as newPlayerTask closes it. MAIN THREAD. */
namespace {
int InvLeverClickPod(void* pi, void* menu)
{
    __try
    {
        ((NewPlayerTaskFn)(g_base + (uintptr_t)kNewPlayerTaskRva))(pi, swteamord::kInviteOrder, (char*)menu + 0xA8, 0, 0, 0);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int InvLeverClosePod(void* pi)
{
    __try { ((ShowMenuFn)(g_base + (uintptr_t)kShowMenuRva))((char*)pi + kPiMenu, 0, 0); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { coop::TalkCursorFaultReset(); return -1; }
}
/* the loaded character nearest `from` whose faction is no player's (not this game's, no stand-in or record of another player) */
void* InvNearestNpc(void* from)
{
    float p[3];
    if (from == 0 || TrPosPod(from, p) != 1 || coop::GameWorldPtr() == 0) return 0;
    void* const mine = (void*)LocalPlayerFaction();
    const GameHashSet< ::Character*>::type& all = coop::GameWorldPtr()->activeCharacters();
    if (all.size() > 20000) return 0;
    void* best = 0; float bestD = 0.0f;
    for (GameHashSet< ::Character*>::type::const_iterator it = all.begin(); it != all.end(); ++it)
    {
        void* ch = (void*)*it;
        if (!Plaus(ch) || ch == from) continue;
        void* f = FactionOfPod(ch);
        if (f == 0 || f == mine || StandInSlotAnyPod(f) >= 0) continue;
        float q[3];
        if (TrPosPod(ch, q) != 1) continue;
        const float d = (q[0] - p[0]) * (q[0] - p[0]) + (q[2] - p[2]) * (q[2] - p[2]);
        if (best == 0 || d < bestD) { best = ch; bestD = d; }
    }
    return best;
}
int InvLeverOpenPod(void* pi, void* ch)
{
    __try { ((ShowMenuFn)(g_base + (uintptr_t)kShowMenuRva))((char*)pi + kPiMenu, 1, ch); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { coop::TalkCursorFaultReset(); return -1; }   /* T-737: the scope's destructor did not run */
}
}
std::string PolicyInviteMenuTest(int slot, bool click)
{
    const std::string who = slot < 0 ? std::string("npc") : "s" + PN((long long)slot);   /* slot -1: the nearest loaded NPC */
    if (EngineWritesBlocked()) return "error team invitemenu: no world loaded";
    if (kShowMenuRva == 0 || kNewPlayerTaskRva == 0 || g_base == 0) return "error team invitemenu: an address row is missing";
    if (slot >= 0 && slot == MySlotForWire()) return "error team invitemenu: " + who + " is this game's own player";
    void* pi = PlayerInterfacePod((void*)LocalPlayerFaction());
    if (!Plaus(pi)) return "error team invitemenu: this game's player faction has no player interface";
    void* ch = 0;
    if (slot < 0) ch = InvNearestNpc(FirstCharacterOf((void*)LocalPlayerFaction()));
    else
    {
        ::Faction* theirs = StandInForSlot(slot);
        if (theirs == 0) theirs = StandInRecordFaction(slot);
        ch = theirs != 0 ? FirstCharacterOf((void*)theirs) : 0;
    }
    if (ch == 0) return slot < 0 ? std::string("error team invitemenu: no loaded NPC near this game's first character") : "error team invitemenu: no loaded character of " + who + "'s faction on this game";
    const unsigned uid = FindSpawnedUid(ch);
    const LONG64 sent0 = g_invSent, notSent0 = g_invNotSent, clicks0 = g_invClicks;
    g_capOn = 1; g_capBuilt = 0; g_capRawN = 0; g_capShownN = 0; g_capSub = 0; g_capCage = 0; g_capMenu = 0;
    const int opened = InvLeverOpenPod(pi, ch);
    g_capOn = 0;
    void* const menu = g_capMenu;
    const bool shown = g_capBuilt != 0 && swteamord::HasOrder(g_capShown, g_capShownN, swteamord::kInviteOrder);
    const int inv = swteamord::kInviteOrder;
    const std::string word = shown ? TrLabelsOf(&inv, 1, ch) : std::string("none");
    const std::string list = g_capBuilt != 0 ? swteamord::ListText(g_capShown, g_capShownN) : std::string("not built");
    int clicked = 0;
    if (opened == 1 && click && shown && menu != 0) clicked = InvLeverClickPod(pi, menu);   /* the click hook closes the menu */
    const int closed = clicked == 1 ? 1 : InvLeverClosePod(pi);
    const std::string r = "team invitemenu " + who + " target uid=" + PN((long long)uid) + " menu=" + (opened == 1 ? std::string("built") : std::string("FAULTED"))
                        + " shown=[" + list + "] invite=" + (shown ? "1" : "0") + " word=" + word
                        + (click ? std::string(" click=") + (clicked == 1 ? "taken" : clicked < 0 ? "FAULTED" : shown ? "no menu object" : "no entry")
                                   + " clicks+" + PN((long long)(g_invClicks - clicks0)) + " sent+" + PN((long long)(g_invSent - sent0)) + " notSent+" + PN((long long)(g_invNotSent - notSent0))
                                 : std::string())
                        + " closed=" + (closed == 1 ? "1" : "FAULTED")
                        + (clicked == 1 ? std::string(" (TEST-ONLY: unlike the real click 0x7A7370, the menu is not closed a second time and its three mouse-state values are not cleared after newPlayerTask)") : std::string());
    DebugLog("[INVITE] TEST-ONLY " + r);
    return (opened == 1 && closed == 1 && clicked >= 0 ? "ok " : "error ") + r;
}

std::string PolicyReport()
{
    /* ` basepolicy=` itself is printed by store.cpp's ReportStore, beside the link state it belongs with. */
    return std::string(" basePolicy[checks,allowedShared,allowedOwner,refusedOwner,locked]=" + PN(g_checks) + "," + PN(g_allowedShared) + "," + PN(g_allowedOwner) + "," + PN(g_refusedOwner) + "," + PN(g_locked)
         + " basePolicy2[unknownEvaluated,notPlayerOwned,ownerUnreadable,lockedRefusedFallback,peerIsPlayer,hook]=" + PN(g_unknownEvaluated) + "," + PN(g_notPlayerOwned) + "," + PN(g_ownerUnreadable) + "," + PN(g_lockedRefusedFallback) + "," + PN((long long)PolicyPeerIsPlayer()) + "," + PN(g_hookInstalled)
         + " basePolicy3[mineUnreadable,mineWasStandIn,mineNotYetKnown,policyRequesterFromPeer]=" + PN(g_mineUnreadable) + "," + PN(g_mineWasStandIn) + "," + PN(g_mineNotYetKnown) + "," + PN(g_policyRequesterFromPeer)
         + " basePolicyMember[allowedMember,click,doorPanel,cursor,doorCursor,cursorOther]=" + PN(g_allowedMember) + "," + PN(g_memberClick) + "," + PN(g_memberDoorPanel) + "," + PN(g_memberCursor) + "," + PN(g_memberDoorCursor) + "," + PN(g_memberCursorOther)
         + " friendCursor=" + PN(g_friendCursor)
         + " basePolicyWorldNode[allowed,click,cursor,leftOpen,leftHook,leftOffMain,leftFault]=" + PN(g_allowedWorldNode) + "," + PN(g_worldNodeClick) + "," + PN(g_worldNodeCursor)
         + "," + PN(g_worldNodeLeftOpen) + "," + PN((long long)g_nodeLeftHook) + "," + PN(g_nodeLeftOffMain) + "," + PN(g_nodeLeftFault)
         + " teamWindow[opened,faults,offMain,notMate,mates]=" + PN(g_teamLeftOpen) + "," + PN(g_teamLeftFault) + "," + PN(g_teamLeftOffMain)
         + "," + PN(g_teamLeftNotMate) + "," + PN((long long)g_kitMatesN)
         + TeamOrdersTokens()
         + TradeTokens()   /* T-1167: the player trade's entry, label, click and window */
         + InviteTokens()  /* T-1406: the right-click 'Invite to faction' entry */
         + " nearTownTeammateHits=" + (g_nearCells != 0 ? PN((long long)g_nearCells->hits) : std::string("n/a")) + " nearTownCellsHeld=" + PN((long long)g_nearHeld)
         + " foliageTown[patched,why,cells,hits,drops]=" + PN(g_foliageCells != 0 ? 1 : 0) + "," + g_foliageWhy + "," + PN((long long)g_foliageHeld)
         + "," + PN(g_foliageCells != 0 ? (long long)g_foliageCells->hits : 0) + "," + PN((long long)g_foliageDrops)
         + " foliageCellsAtFirstAreaRead=" + PN((long long)g_foliageAtFirstRead)
         + " teamBox[patched,cellsHeld,hits]=" + PN(g_boxCells != 0 ? 1 : 0) + "," + PN((long long)g_boxHeld) + "," + PN(g_boxCells != 0 ? (long long)g_boxCells->hits : 0)
         + " teamHouse[patched,cellsHeld,hits]=" + PN(g_houseCells != 0 ? 1 : 0) + "," + PN((long long)g_houseHeld) + "," + PN(g_houseCells != 0 ? (long long)g_houseCells->hits : 0)
         + " teamWallMount[patched,cellsHeld,hits]=" + PN(g_mountCells != 0 ? 1 : 0) + "," + PN((long long)g_mountHeld) + "," + PN(g_mountCells != 0 ? (long long)g_mountCells->hits : 0)
         + " teamResearch[patched,cellsHeld,workHits,progressHits,hook,copySkipped]=" + PN((long long)((g_resWorkCells != 0 ? 1 : 0) + (g_resProgCells != 0 ? 1 : 0))) + "," + PN((long long)g_resHeld)
         + "," + PN(g_resWorkCells != 0 ? (long long)g_resWorkCells->hits : 0) + "," + PN(g_resProgCells != 0 ? (long long)g_resProgCells->hits : 0)
         + "," + PN((long long)g_resHook) + "," + PN((long long)g_resCopySkipped)
         + " teamHaul[patched,cellsHeld,hits]=" + PN(g_haulCells != 0 ? 1 : 0) + "," + PN((long long)g_haulHeld) + "," + PN(g_haulCells != 0 ? (long long)g_haulCells->hits : 0)
         + " teamHaulPool[hooked,hits]=" + PN((long long)g_haulPoolHooked) + "," + PN((long long)g_haulPoolHits)
         + " teamMayUse[on,jobHits,lastRet,bedLeft]=" + PN((long long)((g_haulPoolHooked != 0 && kBedCostRetRva != 0) ? 1 : 0)) + "," + PN((long long)g_mayUseJobHits)
         + "," + PH((long long)g_mayUseJobLastRet) + "," + PN((long long)g_mayUseBedLeft)
         + " teamEat[patched,cellsHeld,hits]=" + PN(g_eatCells != 0 ? 1 : 0) + "," + PN((long long)g_eatHeld) + "," + PN(g_eatCells != 0 ? (long long)g_eatCells->hits : 0)
         + " teamTown[gate1,gate2,cellsHeld,gate1Calls,gate1Hits,gate1Faults,gate2Calls,gate2Hits]=" + PN(g_town1Orig != 0 ? 1 : 0) + "," + PN(g_town2Cells != 0 ? 1 : 0)
         + "," + PN((long long)g_town1Held) + "," + PN((long long)g_town1Calls) + "," + PN((long long)g_town1Hits) + "," + PN((long long)g_town1Faults)
         + "," + PN(g_town2Calls != 0 ? (long long)*g_town2Calls : 0) + "," + PN(g_town2Cells != 0 ? (long long)g_town2Cells->hits : 0)
         + FoodReportPart()   /* T-1633 (b) */
         + " raidTeamNear[site:hooked,tests,engineFound,teamFound,teamNone]=" + RaidNearSiteText(1) + ";" + RaidNearSiteText(2) + ";" + RaidNearSiteText(3)
         + " teamMine[patched,cellsHeld,asks,hits,cageNo,faults]=" + PN((long long)g_minePatched) + "," + PN((long long)g_mineHeld) + "," + PN((long long)g_mineAsks)
         + "," + PN((long long)g_mineHits) + "," + PN((long long)g_mineCage) + "," + PN((long long)g_mineFaults)
         + " squadTownEmpty[patched,caught]=" + PN((long long)g_squadTownPatched) + "," + PN((long long)g_squadTownCaught)
         + TalkVisitReportPart()
         + " assaultGateTeam[patched,cellsHeld,opened]=" + PN(g_assaultCells != 0 ? 1 : 0) + "," + PN((long long)g_assaultHeld) + "," + PN(g_assaultCells != 0 ? (long long)g_assaultCells->hits : 0)
         + " raidTeamNearOther[findNearHooked,faults,outside]=" + PN((long long)g_raidNearHooked[0]) + "," + PN((long long)g_raidNearFaults) + "," + PN((long long)g_raidNearOutside)
         + " raidTeamCam[hooked,tests,ownNear,otherNear,notTeam,team,started,faults]=" + PN((long long)g_raidCamHooked) + "," + PN((long long)g_raidCamTests) + "," + PN((long long)g_raidCamOwn)
         + "," + PN((long long)g_raidCamNear) + "," + PN((long long)g_raidCamNotTeam) + "," + PN((long long)g_raidCamTeam) + "," + PN((long long)g_raidCamStarted) + "," + PN((long long)g_raidCamFaults)
         + " ownedByPeerAnswered=" + PN(g_ownedByPeerAnswered)
         + " ownedByPeerAnsweredClick=" + PN(g_ownedByPeerAnsweredClick)
         + " doors1[ownedByPeerStranger,cursorStranger,doorCursorStranger]=" + PN(g_ownedByPeerStranger) + "," + PN(g_cursorStranger) + "," + PN(g_doorCursorStranger)
         + " strangerVt=" + PH(g_strangerVt1 < 0 ? 0 : g_strangerVt1) + "," + PH(g_strangerVt2 < 0 ? 0 : g_strangerVt2)
         + " (doors1: cursorOtherAnswer now counts storage boxes only; ownedByPeerAnswered - the getDefaultTask half - can no longer rise, only ownedByPeerAnsweredClick)"
         + " ownedByPeerPassedThrough=" + PN(g_ownedByPeerPassedThrough)
         + " ownedByPeerDoorPanelPassedThrough=" + PN(g_ownedByPeerDoorPanelPassedThrough)
         + " ownedByPeerOtherCallerRva=" + PH(g_retSample1) + "," + PH(g_retSample2)
         + " rttiOutOfImage=" + PN(g_rttiOutOfImage) + " imageSize=" + PH((long long)g_imageSize)
         + " cursorRemapped=" + PN(g_cursorRemapped) + " cursorOtherAnswer=" + PN(g_cursorOtherAnswer) + " cursorHooks=" + PN(g_cursorHooks)
         + " kit[rows,team,friend,friendRefused,stranger,likeOwnCells,cellDrops,builds]=" + PN((long long)g_kitN) + "," + PN((long long)g_kitCount[swaccess::kTeam])
         + "," + PN((long long)g_kitCount[swaccess::kFriendAllowed]) + "," + PN((long long)g_kitCount[swaccess::kFriendRefused]) + "," + PN((long long)g_kitCount[swaccess::kStranger])
         + "," + PN((long long)g_kitLike) + "," + PN((long long)g_kitLikeDrops) + "," + PN(g_kitBuilds)
         + " kitSteal[hook,team,friend,friendRefused,stranger,offMain]=" + PN((long long)g_stealHook) + "," + PN((long long)g_stealJudged[0]) + "," + PN((long long)g_stealJudged[1])
         + "," + PN((long long)g_stealJudged[2]) + "," + PN((long long)g_stealJudged[3]) + "," + PN((long long)g_stealOffMain)
         + " kitStealWorldNode=" + PN((long long)g_stealWorldNode)
         + " kitMoney[hook,traderHook,team,node,offMain,traderFound,traderNone]=" + PN((long long)g_moneyPairHook) + "," + PN((long long)g_moneyTraderHook)
         + "," + PN((long long)g_moneyFreeTeam) + "," + PN((long long)g_moneyFreeNode) + "," + PN((long long)g_moneyFreeOffMain)
         + "," + PN((long long)g_moneyTraderFound) + "," + PN((long long)g_moneyTraderNone)
         + " kitTrade[hook,team,friend,friendRefused,stranger,madeNever,noWindow,tradeDivert]=" + PN((long long)g_tradeHook) + "," + PN((long long)g_tradeJudged[0]) + "," + PN((long long)g_tradeJudged[1])
         + "," + PN((long long)g_tradeJudged[2]) + "," + PN((long long)g_tradeJudged[3]) + "," + PN((long long)g_tradeNever) + "," + PN((long long)g_tradeNoWindow) + "," + PN((long long)g_tradeDivert)
         + " ownOnlyOpenRefused=" + PN((long long)g_ownOnlyOpenRefused)   /* T-1199 fold 1 */
         + " kitHover[why,hits]=" + std::string(g_hoverWhy) + "," + PN(g_hoverCells != 0 ? (long long)g_hoverCells->hits : -1)
         + " kitTradeOwner[why,hits]=" + std::string(g_tradeWhy) + "," + PN(g_tradeCells != 0 ? (long long)g_tradeCells->hits : -1)
         + " kitNpc[patched,sites,mates,cellDrops]=" + PN((long long)g_npcPatched) + "," + PN((long long)swnpc::kSites) + "," + PN((long long)g_npcHeld)
         + "," + PN((long long)g_npcDrops) + " kitNpcHits[site1..site26]=" + NpcHitsText()
         + " shopFallbackRefused=" + PN((long long)g_shopFbRefused) + " shopFallback[hooked,asked]="
         + PN(std::strcmp(g_shopFbWhy, "hooked") == 0 ? 1 : 0) + "," + PN((long long)g_shopFbAsked)   /* T-1381 fix attempt 1 */
         );
}

}

/* T-1122 THE ROLLER (owner decision 1577 c; towngen.cpp's roller block): every player faction this game knows another player's bases
   under - the kit table's stand-ins and save records (StandInSlotAnyPod >= 0) - one per player slot (a stand-in made or reused here
   before a save record), at most cap; and a faction's player slot. MAIN THREAD. */
namespace coop {
int PolicyTeamBaseFactions(void** facs, int* slots, int cap)
{
    int m = 0;
    const int n = (int)g_kitN;
    for (int k = 0; k < n && k < kKitCap; ++k)
    {
        void* const f = g_kitFac[k];
        if (!Plaus(f)) continue;
        const int s = StandInSlotAnyPod(f);
        if (s < 0) continue;
        int at = -1;
        for (int j = 0; j < m; ++j) if (slots[j] == s) at = j;
        if (at >= 0)
        {
            if (coop::StandInSlotOf((::Faction*)f) >= 0 && coop::StandInSlotOf((::Faction*)facs[at]) < 0) facs[at] = f;
            continue;
        }
        if (m >= cap) continue;
        facs[m] = f; slots[m] = s; ++m;
    }
    return m;
}
/* T-1555 F2391: the raid roller's and the raid record's owner of a target faction - THIS game's own player faction is this game's slot
   (a raid on this player's own base), as MemberRequest decides it; the address test cannot mistake a stand-in for it (the stand-in
   test runs first, and LocalPlayerFaction answering a stand-in is refused). */
int PolicyFactionSlot(void* faction)
{
    const int s = StandInSlotAnyPod(faction);
    if (s >= 0 || !Plaus(faction)) return s;
    void* const mine = (void*)coop::LocalPlayerFaction();
    const int isMine = (mine != 0 && mine == faction && !coop::IsStandInFaction((::Faction*)mine)) ? 1 : 0;
    return raidroll::CampOwnerSlot(s, isMine, coop::MySlotForWire());
}
}   /* namespace coop */

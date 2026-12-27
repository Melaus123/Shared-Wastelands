// zones.h - M-A: map sectors, the loaded set on this instance, and the notebook's area map as this game reads it.
//
// The world is a 64x64 grid of 4608-unit sectors (origin offset 147456); the loaded set is the union of the
// sectors around every player-faction character (.modding/03-systems/zones.md, 2026-09-02). Decision 1-3 of
// docs/authority-model.md: each instance owns the sectors it loaded FIRST; the host keeps the map and tie-breaks.
// Step 1 (this file): both instances know and log their loaded set and report it to the notebook every second.
// M2 (decisions 32/44/54): the session-link half - the client's set to the host, the host's first-loader owner map
// and its SECTORMAP back - is DELETED; the notebook's AREAMAP is the one map. Nothing is simulated
// differently yet - this is the map the later milestones (M-D handoff, M-E host entering) act on.
#pragma once
#include <string>
#include <utility>
#include <vector>
#include "../common/growlist.h"   /* BuildingList: a building list without a fixed length */
namespace townrefill { struct PlacedTown; }   /* common/townrefill.h */
namespace coop {

struct Sector { int x, y; };
// World position -> sector (the engine's own formula, ZoneManager::sectorRecord 0x9B1EC0: Confirmed constants).
Sector SectorOf(float x, float z);
std::string SectorString(const Sector& s);

// MAIN THREAD. Once per second: recompute this instance's loaded set (probes the engine's own
// `isZoneLoadedT` on a 7x7 ring around the watched player's sector), log it, and report it to the notebook (AREAS).
void ZonesTick();
// T-492, MAIN THREAD: one more each second ZonesTick spends (only rises) - the rebuild restore's once-a-second re-checks ride it.
long long ZonesSecondCount();
// `report`: the loaded set as a [VERDICT] record (M2: the host's sectormap record went with the A6 owner map).
void ReportZones();
std::string BuildingsCommand();     // piece 3b lever: buildings in the active zones by owner faction
std::string TownsCommand();         // P4c lever: every town in the engine's TownList, nearest first (sid, sector, position, held-by-host)
bool TownPlacedRead(void* town, std::string* key, std::string* repl, std::string* fac, float* x, float* y, float* z);   // MAIN THREAD: key / applied version / owner / position of a placed town
void* TownFindByKey(const std::string& key);   // MAIN THREAD: the placed town with that key, or 0
int TownOnList(const void* town);   // MAIN THREAD: 1 = the engine's list of towns holds this very object now (a camp, a nest or a freed town: 0); the object itself is not read
// MAIN THREAD: every town of the engine's list (placed key, the name it shows now, position, area square); false = the list, or one town of it, did not read (*out empty)
bool TownPlacedList(std::vector<townrefill::PlacedTown>* out);
std::string TownParityCommand();    // TEST, read-only: one [TOWNPARITY] row per placed town (key, repl, fac) + a digest line
std::string TownListCommand();      // towns1: every town, one [TOWNS] town line each (name, sid, sector, position)
// The engine's TownList as (record name, distance on the ground from x,z) - the same guarded reads as `towns`; a town whose row
// does not read is left out. false = no town list. *faults = the towns left out. MAIN THREAD.
bool TownDistances(float x, float z, std::vector<std::pair<std::string, float> >* out, unsigned* faults);
std::string TownNearCommand();      // T-795 step 4 (TEST, read-only): `townnear` - the nearest town to the player and its distance (townnear.h)
std::string OwnBuildingCommand();   // piece 3b lever: the nearest building becomes my player faction's
void* NearestBuildingWhere(int (*want)(void*), double* dist, std::string* err, unsigned* seen = 0);   // P18 fold 1: the nearest building `want` accepts (buyhouse nearest)
// E22c (P6e), MAIN THREAD: every BUILDING in this game's currently active zones, written into the caller's
// buffer as plain pointers. Nothing is dereferenced by the caller on the strength of this list alone - the
// point of it is that a pointer the engine no longer lists is a pointer nothing may touch, which is how the
// item layer's box-key cache is invalidated at a zone unload without a hook for one. Returns the count
// written; the list grows to hold every one. This is the walk `buildings` and `ownbuilding` already do, called rather
// than copied, so the two cannot drift apart.
/* P6w (review-p6n HIGH-1): `inactiveSkipped` IS GONE, and so is the test that fed it. P6n added it on the
   premise that getAllActiveZones can list a zone the engine has stopped keeping. The first half of that is
   true - 0xA09840 applies no test and copies every node of the manager's set - but the conclusion is not:
   ZoneManager::deactivateZone 0xA09BB0 ERASES the zone from that same set (boost unordered_set::erase
   0x9F0100 on the container at ZoneManager+0x168108, which is exactly the object 0xA09840 walks: +0x168120
   bucket index, +0x168128 size, +0x168140 buckets - both decompiles read, Confirmed), so an ordinarily
   unloaded zone is gone from the list before this walk can see it. MEMBERSHIP IN THE LIST IS THE LIVENESS
   TEST. The one path that does leave the entry standing, ZoneManager::deactivateAll 0xA098E0, nulls the
   ZoneMap's content pointer, which PlausiblePod already skips. `zonesSeen` stays: it is the walk's own total
   and it may be 0. */
/* `truncated` is set to 1 when something loaded may be missing from the list: a zone whose object array would not read, or no memory
   for a longer list - so a caller using membership in the result as a LIVENESS test can tell "the engine has dropped it" from "the walk
   could not list it". A zone whose CONTENT pointer will not read is skipped and deliberately not flagged: that is a zone that is going
   (deactivateAll), so nothing live is lost. Neither the number of buildings nor the number of active zones is limited. */
typedef growlist::GrowList<void*> BuildingList;   /* a static one starts empty; `list[i]` reads it as a plain array */
int LoadedBuildings(BuildingList* out, int* zonesSeen = 0, int* truncated = 0);
/* One number for what LoadedBuildings would walk right now: every active zone, its content, its object array and every pointer in it, read
   without touching an object. The same number as before means no object was added, removed or replaced by another address since. 0 = it
   could not be read (never equal to anything). MAIN THREAD. */
unsigned long long LoadedBuildingsStamp();
/* Whether the engine's own list of active zones holds the area (sx, sy) or one touching it: 1 yes (or a listed zone's area did not read),
   0 no, -1 = the list could not be read or is empty. The engine's list and not this mod's copy of it: the engine takes a zone out in the
   call that unloads it and puts it in when it loads, while the copy follows up to a second later. MAIN THREAD. */
int ActiveZoneNear(int sx, int sy);
/* T-274: LoadedBuildings restricted to the active zone of sector (sx, sy) (ZoneMap+0x18/+0x1C) - the same zone list, the same per-zone
   walk and `truncated` flag. -1 = the zone list could not be read; else the count written (0 = no such active zone). MAIN THREAD.
   The second form is for a caller that wants no more than `cap`; there a full list also raises `truncated`. */
int LoadedBuildingsInSector(int sx, int sy, BuildingList* out, int* truncated);
int LoadedBuildingsInSector(int sx, int sy, void** out, int cap, int* truncated);
/* PROBE-START: P085 - per active zone: sector, ZoneMapContent+0xA8 fresh (-1 no content), ZoneMap+0x24, ZoneMap+0xA8; returns the count. MAIN THREAD. */
int LoadedZoneFreshness(int* sx, int* sy, int* fresh, int* hasFile, int* mapA8, int cap);
/* par1: the sector (ZoneMap+0x18/+0x1C) of every active zone with a readable content pointer - the list LoadedBuildings
   walks, read without walking any object. MAIN THREAD. -1 = the zone list could not be read (not "no zones"). */
int ActiveZoneSectors(int* sx, int* sy, int cap);
/* PROBE-END: P085 */
/* inv5 (kept from phase 0 by phase 1): every ITEM lying on the ground in this game's active zones (ZoneMapContent::items, the
   unordered_set<hand> at +0x110 that saveItems writes), each hand resolved through the engine's own hand::getItem 0x791D90
   (table). Read-only. MAIN THREAD. Returns the count written; `truncated` 1 = a zone or the cap cut the walk short. */
int LoadedGroundItems(void** out, int cap, int* zonesSeen, int* truncated, int* unread = 0);
/* T-1039 fold 1: `unread` (may be 0) = 1 when the zone list could not be read (0 items is then NOT "none here"), plus one per active
   zone whose content could not be read (skipped). A caller proving absence needs it 0 as well as `truncated`. */
// M-D - does ANOTHER game have this sector loaded? M2: answered from the NOTEBOOK'S area map alone (OtherLoadedTS == 1).
// With no fresh map it answers false, so a caller that must not read that as 'nobody has it' asks RelayMapFresh() first.
// OwnedByOther (the A6 owner map) and PeerZonesFresh (the session-link clock) are deleted. ANY THREAD.
bool OtherHasSector(const Sector& s);
// H030: true while the notebook's loaded-by map is younger than its 5-s grace. A stale map answers NOTHING - T131's
// host read 'stale' as 'holds nothing' and unloaded 48 live copies. During a notebook outage the announce pass freezes
// on this (the freeze rule, zones.cpp OtherHasSector). Takes g_heldLock.
bool RelayMapFresh();
/* M7a3-owed: the count of applied (non-empty, freshness-stamping) area maps - "a new map arrived" for the owed hand-overs. ANY THREAD. */
unsigned AreaMapApplySeqTS();
/* the same number, and *fresh = 1 while that map still counts for who holds an area (HeldByOtherTS, AreaHolderSlotTS: 5 s), read under one lock. ANY THREAD. */
unsigned AreaMapApplySeqFreshTS(int* fresh);
/* M7a3-owed: the sector's holder set - the effective loaded mask (seat bits), up to n words. 1 read from a fresh map, -1 no fresh
   map, 0 out of range (all three zero what is not read). ANY THREAD. */
int SectorHoldersTS(const Sector& s, unsigned* words, int n);
/* P97 (p97-zonesh, owner 334 a / 337 a): F666's bounded no-map wait is RETIRED - with no fresh area map every
   gate refuses on every game until the map is back. */
void ZonesInitLocks();
/* T-1442 step 1b (F1421): the area update hook 0xA0A960 (preload, main thread; logs its state) and the unload hook's mark (items.cpp
   detour_zoneDeactivate, ANY THREAD - two interlocked writes): the area report is owed and ZonesTick sends it at its next run */
void InstallZonesAreaUpdate();
/* T-1008 (owner 1971 road b): the squad keep check hook 0x4FEBD0 (preload, main thread; logs its state) - a stand-in squad standing in its own
   loaded area is kept at an area side this game has not loaded (zones.cpp detour_SquadKeepCheck) */
void InstallSquadKeepCheck();
void ZonesAreaUnloadBegin();   /* fold 1b-3: at the unload hook's entry - the event (unnamed outside the area update) and the unload in flight */
void ZonesAreaUnloadEnd();     /* fold 1b-3: at the unload hook's return (both arms' __finally) */
/* P6j (verify-p6c HIGH-2): MAIN THREAD - the notebook process's player-sector table and its clock, dropped. Called
   at link-down beside the slot reset, because the table is that link's numbering: the relay broadcasts every row to
   every game INCLUDING the one that wrote it, and once this game has no slot of its own it can no longer recognise
   its own row by number. A table with no fresh clock answers "no table" (low stays -2) and the tie-break falls back
   to the session role, which is the designed outage behaviour - exactly one of the two games invents. */
void ZonesForgetPeerSectors();
/* P6q (review-p6j HIGH-1): `keepRelayGrid` != 0 KEEPS the four relay-written grids (held, mine, owner, otherLoaded)
   and their two clocks, and empties everything else exactly as before. It is passed 1 at a world teardown while the
   notebook process is linked, because the relay republishes the whole map every second.
   P6x (review-p6q MEDIUM-3) - THE BOUND ON WHAT THIS CAN HOLD IS 5 s SINCE THE LAST AREAMAP, NOT ONE SECOND. One
   second is the relay's PUBLICATION interval; the cap every reader of these clocks applies is 5 s, and past it they
   all answer -1. So the kept map cannot freeze - it expires by itself 5 s after the last AREAMAP - and equally this
   only covers a world load whose towns are built inside that window; a longer load reaches them with held = -1
   again. A map at most 5 s since the last AREAMAP beats
   "no map" at the instant a loading world generates its towns, and "no map" is what made AreaViewTS answer held = -1
   and the bar-fly gate drain a town's residents for the life of that world. NO DEFAULT ARGUMENT - every caller has
   to answer the question, because getting it wrong in the other direction keeps a frozen map with nothing to
   refresh it. What is emptied in BOTH cases: this game's own loaded grid and loaded set, its player sector and both
   halos (M2: the session-link-only containers it also emptied are deleted). */
/* W1-b (T240; review 2026-09-22 H2/H3): the EFFECTIVE area map (coopdrop::AreaEffectiveMask) - a reporter listed in an AREAMAP is
   taken exactly, one absent from it keeps its last known bits. ZonesForgetEffectiveMask forgets a departed player in it and is called ONLY from the
   session peer-gone path (WorldsyncPeerGone) and PLAYER_GONE (WorldsyncPlayerGone, M8): not at a notebook link-down - the peer did not go anywhere when the notebook did,
   and the map is carried unchanged through the outage (M2 freeze rule; the relay-absent fills are deleted). The two counters feed the [ADOPT] REPORT line. All three any thread, under g_heldLock. */
int ZonesForgetEffectiveMask(int slot);   /* M8: slot >= 0 forgets and arms that slot's bit only; -1 = every bit, as before. M9 (T-197): the bit is the SEAT the slot's column holds (returns 1; 0 when it has no column yet - it is armed at the first map that lists it); -1 returns 256 */
std::string ZonesAreaMapCounters();   /* M9: "rows,seats,rekeyed,bytes areaMapOdd[rekeyDropped,malformed]=d,m" for the report line */
long long ZonesAnnounceAbsentReporter();   /* maps in which a slot other than mine was carried because it was absent from the map */
void ZonesDisarmDropOnAbsence();              /* W1-c: session link came back - the peer did not leave */
long long ZonesEffDroppedAfterPeerGone();   /* W1-c: maps that dropped a slot armed by the session peer-gone */
int  ZonesEffCarriedCells();               /* latest map: sectors whose effective mask differs from the map's own mask */
void ZonesForgetHeldGrid(int keepRelayGrid);               /* world teardown: the locked sector grids are emptied as described above */                    // review-p4b HIGH-1: init the sector-grid lock once, main thread
int  HostHoldsSectorTS(const Sector& s);
int  OtherLoadedTS(const Sector& s);      /* T215: any thread; 1 another game has this area LOADED, 0 not, -1 no fresh relay map */
int  OtherSeesAreaTS(const Sector& s);    /* T-1587 (F2577): any thread; OtherLoadedTS, and 1 too where the world server keeps the area for a game cut off with it open (the reconnect window, areaaway.h) - the ground close's question only */
int  HeldByOtherTS(const Sector& s);      /* decision 31(b): any thread, either side; 1 held by another player, 0 not, -1 no fresh map */   // P4b: any thread; 1 held by the host, 0 not, -1 no fresh map (client side)
int  MineHeldTS(const Sector& s);         /* decision 35: any thread; 1 = I hold this area myself, 0 = I do not, -1 = no fresh map */
void ZonesKeepLentForget(void* platoon);   /* T-1356 review fold 4: a lent copy's row in the keep-check hook's move table goes (its copy destroyed). MAIN THREAD */
void ZonesKeepLentForgetAll(const char* why);   /* T-1356 review fold 4: the whole move table goes (world teardown, session end). MAIN THREAD */
void ZonesSlotsSeenReset(const char* why);   /* review-recruit3 5b: forget the slots seen (world teardown, a new notebook link); any thread */
int  ZonesSlotsSeen();   /* recruit3: player slots seen in this world (the relay's sector table, sticky, plus my own slot); any thread */
std::string RecruitListCommand(const std::string& arg);   /* recruit3 `recruitlist <x> <z> <r>`: read-only, loaded characters near a point by faction; MAIN THREAD */
void ApplyRelayPlayerSectors(const char* buf, int n, const char* ages = 0);   /* area2 fold: ages = n bytes, each row's age in tenths of a second (255 unknown), or 0 */   /* E25 / decision 37 amended: MSG_PLAYERSECTORS from the notebook process - {u8 slot, i32 x, i32 y} * n, already past the count byte. MAIN THREAD (the store link's receive); the table it fills is read from any thread under g_heldLock. n == 0 (buf may be 0) is a FRESH answer meaning "no game reported a player sector inside the relay's window", not a missing one. */
void AreaViewTS(const Sector& s, int* held, int* mine, int* otherLoaded, int* loadedHere, int* ring1, int* peerRing1, int* peerRing1LowestSlot = 0, int* presumedEmptyOffer = 0, int* ring1PartyOnly = 0);   /* T-1076 (owner decision 1076 c): `ring1` is 1 next to ANY of this game's player characters (the engine's 'p' marks on its active-zone list), not only the followed one; `ring1PartyOnly` = 1 when only a non-followed character gave it */   /* P6j (verify-p6c MEDIUM-4): `presumedEmptyOffer` is 1 when the relay table was FRESH, named nobody else beside this sector, and this game's own player IS beside it - the input configuration in which the ring-1 presumption would be granted with nothing to yield to. It is an OFFER and not an outcome: this function cannot see the held/mine/loadedHere answers that short-circuit above the grant, which is precisely why the counter moved out of here and into MayInventFromView. 0 in every other case, including a table that is not fresh. */   /* E25 re-designed (verify-p5t HIGH-1): `peerRing1LowestSlot` is the LOWEST relay slot, other than mine, whose player is within ring 1 of this sector; -1 = the relay table is fresh and nobody else is beside it; -2 = there is no fresh relay table, so `peerRing1` was answered from the replicated puppets instead and no slot is known. MySlotLower() takes exactly this value. */   /* E25 (review-p5p HIGH-1): `peerRing1` is 1 when the sector is within Chebyshev distance 1 of the OTHER player's last-known position - the same question as `ring1`, asked about them. 0 when they are not, when nothing of theirs is replicated here, or when their last sample is older than the relay's own 10 s ownership grace. Same lock, same read as `ring1`, so the two cannot come from different ticks. */   /* E13 attempt 2: `ring1` is 1 when the sector is within Chebyshev distance 1 of THIS game's own player (a locked copy of the player sector, so it comes off the same read as the grids); 0 otherwise, never -1 - it has no clock and no map behind it */   /* review-p5f MEDIUM-2: all the area grids under ONE g_heldLock acquisition; any pointer may be 0; -1 = no fresh map. `loadedHere` (decision 37 amended) is THIS game's own loaded set and has no clock: 1 or 0, never -1 */
int AreaHolderSlotSeqTS(const Sector& s, int* mapFresh, unsigned* mapSeq);   /* T-1429 F1630 item 1: ANY THREAD - AreaHolderSlotAgeTS, and *mapSeq (when not 0) = the arrival number (AreaMapApplySeqTS) of the map the answer came from, read under the same lock */
int AreaHolderSlotAgeTS(const Sector& s, int* mapFresh);   /* T-1129 part 3: ANY THREAD - AreaHolderSlotTS, and *mapFresh (when not 0) = 1 when the map is no older than 5 s, 0 when it is stale or none (then -1 means "unknown", not "nobody") */
int AreaHolderSlotTS(const Sector& s);   /* M7b slice 2 (T-197): ANY THREAD - the slot the relay's map names as this sector's HOLDER, under g_heldLock with AreaViewTS's 5 s freshness; -1 = unknown (no fresh map, no row, a row naming nobody, off the grid). Decided on (net/session.cpp: an item message goes to it), not a probe. */
// PROBE-START: P025
void AreaProbeTS(const Sector& s, int* owner, double* heldAge);   /* P025 (F527/E13): ANY THREAD, under the same g_heldLock as AreaViewTS - the relay map's OWNER SLOT for this sector (-1 the row says nobody, -2 no row at all) and the age in seconds of the map that filled it (-1 = never filled). Diagnostic only: nothing decides on it. */
// PROBE-END: P025
/* P6j (verify-p6c MEDIUM-2): THE TEARDOWN REFUSAL'S OWN ANSWER. MayInventFromView used to return a bare 0 while the
   engine was freeing the world, which every caller was already using for "another player holds this area, or nobody
   does" - so a teardown was booked to a pre-existing cause at all four of them and read, in the log, as the very
   defect the P025 probe was added to catch. -2 is a fifth answer and every caller must test it BEFORE its `may < 0`
   no-map arm, because it is negative too. */
const int kInventTeardown = -2;
int  MayInventFromView(int held, int mine, int loadedHere, int ring1, int peerRing1, int mySlotLower, int presumedEmptyOffer);   /* ring 1 from any player character of this game yields to a lower slot beside the area as the followed character's does: every game's player-sector list carries all its parties (loadedzones::Ring1Grants) */   /* P6j: `presumedEmptyOffer` comes out of the SAME AreaViewTS read as the rest of the view and is counted only if the ring-1 grant is actually reached */   /* E25 (review-p5p HIGH-1): the ring-1 presumption YIELDS. Both players standing within two sectors of each other each presumed the shared town was theirs alone; now, when the other player is within ring 1 of it too, only the lower relay slot invents. */
/* B9-b (review-b9 M-3). MySlotLower, PLUS THE ONE FACT ITS ANSWER ALONE CANNOT CARRY: did a real slot
   comparison decide, or did the SESSION ROLE? It falls back to the role on TWO inputs - no slot of my own,
   and no fresh relay table (peerRing1LowestSlot == -2) - and the second happens with a perfectly good
   slot, so a caller testing StoreMySlot() >= 0 mis-reads it as a slot decision. *byRoleOut is 1 exactly
   when the role decided. MySlotLower is this function with the flag thrown away, so the two cannot drift
   apart (lesson 11: remove the hand). ANY THREAD. */
int  MySlotLowerEx(int peerRing1LowestSlot, int* byRoleOut);
int  MySlotLower(int peerRing1LowestSlot);   /* E25 re-designed (verify-p5t MEDIUM-2): a REAL comparison - is my relay slot lower than every slot whose player is within ring 1 of the area AreaViewTS was just asked about? With no relay slot there is no shared ordering to compare, so the session role decides (the host is the lower one) instead of both games answering "lower" as they did before. ANY THREAD. */   /* E13 attempt 2 (H047): the fifth answer - an unclaimed area within ring 1 of this game's own player is this game's to invent in, because nobody else is loading it */   /* review-p5g Q5: the decision 37 rule over a view already read - so a gate can label its refusal from the SAME locked read that decided it */
int  MayMakeFromView(int held, int mine);   /* T-1261 (owner decision 1531): THE CREATION GATES' ANSWER (town squads, building residents, bar crowds, the character factory, and their re-offers) - 1 = the world server names THIS game the area's holder; 0 = another game holds it or nobody does yet (residents and bar crowds set aside and re-offered after the naming; other groups asked for again by the engine; a wake held for the naming; a character skipped - T-1261 fold); -1 = no fresh map; -2 = kInventTeardown. `held` / `mine` from one AreaViewTS read. loadedzones::HolderMakes is the rule. ANY THREAD */
int  MayInventHereTS(const Sector& s);   /* decision 37 with the loaded-here / ring-1 presumptions (NOT a creation gate since T-1261 - those ask MayMakeFromView): 1 = this game holds the area, or nobody does and it presumes it; 0 = someone else holds it, or nobody does and it does not presume; -1 = no fresh map; -2 = kInventTeardown, the engine is freeing the world (P6j) */
// P1c: the engine's own answer for one world position (ZoneManager::isZoneLoadedT).
bool IsPositionLoadedHere(float x, float y, float z);
/* P6w (review-p6n MEDIUM-2): THE SAME QUESTION WITH ITS THIRD ANSWER KEPT. 1 loaded, 0 not loaded,
   -1 THE QUESTION COULD NOT BE ASKED (no ZoneManager, or the engine probe faulted). IsPositionLoadedHere is
   this function with -1 folded into false, which is the safe direction for every caller that only wants a
   yes - but a caller that DROPS A PLAYER'S MOVE on the answer has to be able to say which of the two nos it
   got, because during a world transition the manager is unreadable for ~10-12 s and every drop in that window
   is a "could not ask" reported as an area answer. The two shared counters posLoadedFault / posLoadedNoZm
   cannot answer it: worldsync and store increment them too, so the box path's share cannot be subtracted. */
int IsPositionLoadedHereTri(float x, float y, float z);
/* mmo8a3: MAIN THREAD ONLY. The engine's own ZoneMap+0xB1 "loaded" byte for the zone holding (x, z) - set only after that
   zone's saved buildings are all created, cleared first thing at its unload. 1 loaded, 0 not, -1 refused off the main
   thread / no ZoneManager / faulted. Used by build.cpp for RESTORE rows only; every other caller keeps IsPositionLoadedHere. */
int ZoneBuildingsInHereTri(float x, float y, float z);
/* T-274: the same ZoneMap+0xB1 byte by SECTOR (0..63 each; outside = 0). 1 loaded, 0 not, -1 refused off the main thread / no
   ZoneManager / faulted (counted as ZoneBuildingsInHereTri's are). ZoneBuildingsInHereTri is the sector arithmetic + this; build.cpp's
   per-zone scan (BdZoneScanTick) polls it for every active zone. */
int ZoneLoadedSectorTri(int sx, int sy);
/* MAIN THREAD. The engine's keep flags for one area: 1 when its ZoneMap +0xB1 or +0xB0 byte is set (the pair the engine's
   own side-neighbour test reads, 0xA088A0), 0 neither or off the grid, -1 refused off the main thread / no ZoneManager / faulted. */
int ZoneKeepSectorTri(int sx, int sy);
/* T-936: MAIN THREAD. The ZoneMap of area (sx, sy) (*zone) and its own area words +0x18 / +0x1C (*rx / *ry). 1 read, 0 off the
   grid, -1 refused off the main thread / no ZoneManager / faulted. build.cpp's town wake checks the words name (sx, sy) first. */
int ZoneMapOfSectorPod(int sx, int sy, void** zone, int* rx, int* ry);
/* MAIN THREAD. Would this game's engine keep a squad whose centre stands at (x, z): cooplo::EngineKeepsAt over the live
   flags of the area and its four side neighbours (off the grid = no neighbour = no narrowing), with kKeepMarginUnits. 1 keeps, 0 not,
   -1 unreadable (the caller retries next tick or refuses). */
int EngineKeepsHere(float x, float z);
void ZoneBuildingsGateRefusals(long long* offMain, long long* noZm);   /* mmo8a3: ZoneBuildingsInHereTri's -1s off the main thread / with no ZoneManager */
Sector MyPlayerSector();
Sector MyLastPlayerSector();   /* T-1402, MAIN THREAD: the player's square as last seen this launch - kept after the world closes (-1,-1 = none yet); a bug report's stored square */
void ForgetLastPlayerSector();   /* T-1402 fold 4, MAIN THREAD: the store's folders now name another world (store.cpp SetStoreDirsFor) - the last square is -1,-1 until this world's first tick */
// PROBE-START: P119 - MAIN THREAD: the engine's activation text for a sector; the distance to the nearest sector this game has not loaded
std::string P119ZoneText(int sx, int sy);
float P119EdgeDist(float x, float z);
// PROBE-END: P119
int PeerPlayerSectorsTS(int* slots, int* xs, int* ys, int cap);   /* M7a A1 build 1 [a1b1-zh0]: this link's fresh player-sector rows (every slot), -1 = no fresh table. ANY THREAD */
void ZonesAreasLeave(const char* why);   /* M6 fold 1: MAIN THREAD - one empty AREAS if the last one listed sectors (world teardown, no world), or at the teardown of a world reported (coopdrop::AreasLeaveDue) */
bool SectorInMyRing(const Sector& s, int ring);
bool SectorLoadedHere(const Sector& s);   /* MAIN THREAD: is s in this game's actually-loaded set (the same set the relay is told about) */
/* B10-b (review-b10 M-6): ANY THREAD. Fills xyz[3] with the world position of a sector's CENTRE, at the
   height ZonesTick's own probe pass last used, so a caller holding only a sector can ask the engine the same
   live "is this point loaded" question the box road asks. */
void SectorCentrePointTS(const Sector& s, float* xyz);
int  SectorLoadedHereTS(const Sector& s);   /* review-p5i CRASH-2: ANY THREAD - the same question over the locked 64x64 grid, never the std::vector the main thread reassigns every second. 1 loaded here, 0 not (out of range is 0); no clock, because this game's own loaded set is never stale, only empty */
double SectorReportedAgoTS(const Sector& s);   /* fold 3 (T1506): ANY THREAD - seconds since this game last SENT a loaded report naming the area; -1 = never (the world server's 'loaded' reads that report) */
void ZonesNoteReported(const std::vector<Sector>& loaded);   /* fold 4 (review): only a report the world server takes */
std::string ZonesAreaQuietCommand(int x, int y, int on);   /* T-772 T1544 TEST-ONLY, MAIN THREAD: `areaquiet <x>,<y> on|off` - this game's AREAS report leaves that area out (so the other games send no people there while on - see zones.cpp); one status line */
std::string ZonesAreaMapHoldCommand(int x, int y, int secs);   /* T-1100 TEST-ONLY, MAIN THREAD: `areamaphold <x>,<y> <secs>` - every area map for secs s keeps this game's present view of who holds that area (0 = release at the next map); one status line */
int AreaLastHolderTS(const Sector& s, int mySlot, int* lastNamed, double* givenUpAt);   /* T-1322: ANY THREAD - who was last in charge of s: zonerec::kLh* (nobody and this game last / another last / never; a game is; not known), the last slot named on this link and when nobody was named after it */
int AreaHolderBeforeMeTS(const Sector& s, int mySlot);   /* T-1100: ANY THREAD - the holder this game's area map named for s just before it named mySlot; -1 when the last holder named is not mySlot or none came before */
unsigned ZonesReportSeqTS();                   /* fold 4 (review): ANY THREAD - taken loaded reports counted (an event) */
unsigned SectorReportSeqTS(const Sector& s);   /* fold 4 (review): ANY THREAD - the number of the last taken report naming the area; 0 none on this link */
int  AreaMapRawViewTS(const Sector& s, int slot, int* holderOut);   /* fold 4 (review): ANY THREAD - the LAST area map of this link verbatim (no clock, a frozen holder named as the world server names it): `slot`'s loaded bit 1 / 0, -1 no map on this link; *holderOut its holder (-1 nobody) */
unsigned PieceMapSeqTS();                      /* fold 4 (review): ANY THREAD - area maps applied, empty ones too (an event) */   /* fold 3 (T1506): MAIN THREAD - a loaded report naming these areas was sent now */
/* B9 (design-e46-store 2.3); M2 (decisions 32/44/54). ANY THREAD, under g_heldLock like every other TS reader.
   DOES ANOTHER GAME HAVE THIS SECTOR LOADED - the writer ladder's R2 input.
     1  = the notebook's effective area map says another game has it loaded (map fresh within 5 s)
     0  = the map is fresh and no other game has it
    -1  = no fresh notebook map (an outage, the first seconds of a link), or a sector out of range
   UNTIL M2 this read the other game's own MSG_ZONES report over the SESSION link, precisely so R2 could still
   answer while the notebook was silent. That is the no-notebook fallback decision 44 retires: with no fresh map
   this answers -1 and R2 does not decide. It is OtherLoadedTS except that out of range is -1, not 0. */
int  PeerSectorLoadedTS(const Sector& s);
int  HolderLoadedTS(const Sector& s);   /* T-1261 fold (review LOW 4): ANY THREAD - is the area's naming confirmed: 1 = the holder the fresh map names has the area in its loaded bits; 0 = it does not (an unconfirmed assignment, or a holder past its report); -1 = no fresh map, nobody named, a frozen holder, off the grid */
int  SlotMapLoadedTS(const Sector& s, int slot);   /* inv4 fold: ANY THREAD - `slot`'s bit in the notebook's effective loaded map; 1 / 0 / -1 no fresh map */
int  AreaSquadViewTS(const Sector& s, int* holderOut, int* slots, int* bits, int cap, int* nOut, int* sideBits = 0);   /* T-650 fold 1 (review L1): ANY THREAD - ONE locked read of the area's holder and every seated slot's loaded bit; 1 fresh, 0 not, -1 off the grid. sideBits (cap * 4, may be 0) = each row's bit in the W, E, S, N side neighbours (off the grid = 1) */
void AreaMapFreeze(double silenceSec);   /* T-1586 gap 1 (F2563): MAIN THREAD - the lease's copy of the area map, its freshness judged silenceSec before the copy (the last message heard) */
int  AreaSquadViewFrozen(const Sector& s, int* holderOut, int* slots, int* bits, int cap, int* nOut, int* sideBits = 0);   /* T-1586 gap 1: MAIN THREAD - AreaSquadViewTS's answer from that copy, fresh as it was at the freeze */
double MyMapLoadedSinceTS(const Sector& s);       /* inv4 fold: ANY THREAD - when my bit appeared in that cell (0 = clear) */
int ZonesSendLoadingMark();   /* T-1547: MAIN THREAD - one AREAS with the loading mark now (the last report's list); 1 sent, 0 nothing to build on, -1 send failed */
int ZonesLoadField();   /* T-1550: MAIN THREAD - the zone manager's loading field (0 not loading, 1..5 a load's steps; -1 unreadable) */
#ifdef SW_DEV_BUILD
int ZonesLoadedCount();   /* T-1522: MAIN THREAD - how many areas this game had loaded at its last list read (the [ZONES] REPORT's loaded=) */
#endif

} // namespace coop

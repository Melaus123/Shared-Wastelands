// store.h - the shared sleeping-record store, phase 1 (decisions 8/14/15/17/18/19; resolves F447; design in
// docs/persistence-service.md, engine facts in .modding/03-systems/platoon-lifecycle.md, F451-F454).
//
// What it does: when this engine puts a populated squad it OWNS to sleep, the squad's record container (the engine's
// own snapshot of every character, one GameDataContainer per platoon for life) is written with the engine's own
// file format and its position, then sent to the peer. When this engine wakes a squad, a NEWER record from the store
// is loaded into that container and the sleeping position set before the engine builds the characters. A record
// arriving for a squad that is asleep here moves its sleeping position, so the engine wakes it where the last owner
// left it (that is how a squad the other player walked into our area appears - the sticky-ownership flow).
// Phase 1 limits: the host holds the canonical files (one shared PC); squads unknown locally are counted, not created
// (P1b: addUnloadedSquad); facing is not carried; the file save's `moreData` is null (measured on the first run).
#pragma once
#include <string>
#include <vector>
#include <utility>
#include <map>
#include <set>
#include "../common/townrefill.h"   /* townrefill::Tally - StoreTownRecordTally */
#include "../common/playermods.h"   /* T-247: coopmods::ModList, playermods flags - StoreWorldMods */
class Faction;
namespace sameid { struct SleeperFacts; }   /* src/common/sameidpair.h */
namespace moneyw { struct Ledger; }   /* T-810: src/common/moneywire.h */
namespace swteam { struct WorkSum; }   /* teamwire.h: one topic's steps and level (a pointer here, so no include) */
namespace coopwrel { struct Row; }   /* T-1383: worldrelwire.h - the creator's save standings (saverel.h's Table), a pointer here */
namespace coopgrec { struct GroundGone; }   /* T-1587: groundrec.h - a gone row (StoreSendGroundGone) */
namespace coop {
void InstallStore();                         // hooks Platoon::deactivate (post) and Platoon::activate (pre)
void InstallFontGuard();                     // T-730 (fontguard.cpp, fontguard.h): InstallStore calls it before the title screen is built
void InstallFontHeaders();                   // (fontguard.cpp, fontguard.h): the font rebuild's hook - the mod's table headers re-set after it
void StoreTick();                            // MAIN THREAD, 1 Hz: link-up edge -> index load + push to the peer
// E24.1 (review-p5o HIGH-1): has the notebook finished handing this game its opening picture of the world?
// 0 = no relay link, or the WELCOME's push is still arriving; 1 = the push is over and the notebook has said
// everything it was going to say unprompted. Until it is 1, "the notebook does not know this id" is unanswerable.
int  StoreWelcomePushDone();
// T-313 (world-server protocol 63): has THIS WORLD's record-feed snapshot - every unique state and every record the notebook
// held when this game asked, then the last page's END marker - been applied by the drain? 0 at the title, through a load and
// until then; reset at every load, quit to menu and new link. Until it is 1, "the notebook does not know this id" is unanswerable.
int  StoreSnapshotApplied();
int  StoreStandInCapFull();   // T-1443 fold 3, MAIN THREAD: the area stand-in pass may make no more placeholder stand-ins in this world (kStandInTableCap / 2 made)
// T-985 step 2B: have the world server's records of ONE area all arrived here (its AREA_DONE, or the whole feed's AREA_DONE all=1)?
// Cleared where StoreSnapshotApplied is reset. sec = an items.cpp sector index (x * 64 + y); -1 = no area (only the whole feed
// answers); kStoreAreaAny = any area done. oldAnswer = the whole-feed answer the gate used before 2B: a differing answer is counted
// (gateDisagree on the [STORE] REPORT line) and the new one returned. Any thread (interlocked reads).
enum { kAreaGateAreaRead = 0, kAreaGateLoadRecord = 1, kAreaGateGroundWrite = 2, kAreaGateGroundScan = 3, kAreaGateBoxHold = 4, kAreaGateBoxTick = 5, kAreaGateTown = 6, kAreaGateSpotRoll = 7, kAreaGateCount = 8 };
const int kStoreAreaAny = -2;
int  StoreAreaDoneSec(int sec, int oldAnswer, int gate);
int  StoreAreaDoneXY(int x, int y, int oldAnswer, int gate);   // sector x, y (area key y * 64 + x, zones.cpp Key()); -1, -1 = no area
int  StoreRecordsAllInQuiet();   // T-1497 fix 2 review fold 1: StoreAreaDoneXY(-1, -1, ..)'s answer (the whole feed's AREA_DONE) without counting against any gate; any thread
void ReportStore();
void StorePumpCapSet(int n);                 // TEST-ONLY (verb pumpcap): n > 0 = each world-server intake call handles at most n messages, no time budget; 0 = the normal rule
// T-239 (owner 191 A / 192): true while the player may not save, load or start a new game by hand - the title is down AND this is a
// multiplayer world (SaveRedirectWanted). Every hand-save road asks this one function (store.cpp: the save funnel, the quickload
// hook, the new-game pump refusal; ui.cpp: the pause menu greying). MAIN THREAD.
bool HandSaveBlocked();
// T-1414 (owner 1763 / 1764): a Level Editor shown in a multiplayer world is closed here, on the frame after its show, through the
// engine's own editor toggle; one capped [EDITOR] line per close. Called each frame after the engine loop. MAIN THREAD.
void StoreEditorOffTick();
// T-1462 (owner 1838 / 1839): the game's short on-screen message line (ShowHandRefusedLine's road: "shown" / "declined" / "raised");
// the rebuild_navmesh hooks' TEST-ONLY 'asks as the key step' flag (editorkey rebuildnav), and their refusal counts (hooksOn 1 = both
// installed). MAIN THREAD.
const char* StoreShowMessageLine(const char* text);
#ifdef SW_DEV_BUILD
void StoreNavKeyAsKey(int on);   /* TEST-ONLY, DEV build */
#endif
void StoreNavKeyCounts(long long* fixRefused, long long* rebuildRefused, int* hooksOn);
// T-927: the game menu's show or hide has just run; `visible` is its panel read then (UiPauseMenuPanelVisible: 1 shown, anything
// else taken as closed). Under Slowest wins, in a session, in a world, an open game menu is this player's pause vote. MAIN THREAD.
void ClockGameMenuVisible(int visible);
// review-session S6: the session peer's link went down. Logs what the store keeps and why; resets
// nothing, because nothing it holds is a fact about the peer (see the definition).
void StorePeerGone();
void SetStoreOn(bool on);
void SetZoneStateOn(bool on);   // piece 3a: zone capture + load override (default OFF until piece 3b)
#ifdef SW_DEV_BUILD
std::string WentBackNextCommand(const std::string& arg);   // TEST-ONLY, DEV build, MAIN THREAD: `wentbacknext on|off|show` - the next join with an earlier save runs as one into a world that went back
std::string ZoneOwnNextCommand(const std::string& arg);   // T-1372 TEST-ONLY, DEV build, MAIN THREAD: `zoneownnext <x.y>|off|show` - the next game start loads that area from the save's own file, not the shared world's copy (one [ZONE] zoneownnext line)
#endif
/* T-948 b: Character::moveToNewSquad 0x5CDA50 refuses another game's character (store.cpp detour_sqMove) - except inside this pair, on
   this thread: the mod's own deliberate move of a copy. Nests. Nothing calls it today. Any thread. */
void StoreSquadMovePassBegin();
void StoreSquadMovePassEnd();
/* T-1552 F2590 (T3564): a copy of another game's squad follows its owner's split - the men queued by another game's record arrivals are moved
   into the squad of the newest stored record listing each (squadsplit.h CopyMoveDecide). MAIN THREAD, at the K2 safe point (combat.cpp). */
void CopyApplyOwnerMoves();
void CopyMovesEvent(const std::string& id);   /* review fold D1: an event naming squad id (arrived, bound, woke) - its booked failures retried */
/* E47-S2 (P8f re-prepared): the 30-second heartbeat for this game's AWAKE world groups (F660). `heartbeat on|off`; the
   publisher ships OFF and the registry and its counters run either way. The dirty marks are MAIN THREAD (a worker's is
   dropped - the 30 s floor covers it). cause: kHbCauseItem (an item move) / kHbCauseWake / kHbCauseSquad (a member's death, a
   member in or out) / kHbCauseMoney (the squad's money) / kHbCauseHome (its home building) - T-1084; every cause but a wake marks a
   change to the record; kHbCauseRecord (T-1084 step 3: R5 asks a group's record written now, even unchanged -
   store.cpp ArAskWrites) is not one. */
void SetHeartbeatOn(bool on);
void StoreMarkSquadDirty(void* platoon, int cause);
void StoreMarkSquadDirtyByUid(unsigned int uid, int cause);   /* uid 0 = a storage box (zone state): a silent no-op */
/* T-1557 (slaveblock.h): the slave block's apply events - a body made / adopted or a key learnt (ANY THREAD, queued), the queue taken at the
   slave tick (MAIN THREAD), one of our slaves changed (MAIN THREAD), the escape hold's question (ANY THREAD), a destroyed uid (MAIN THREAD) */
void StoreSlaveBlockBodyHere(unsigned int uid);
void SlaveOwnerCopyMade(unsigned int uid);   /* spawn.cpp: a copy made - a slave copy's owner kept for it is applied at the next safe point */
void StoreSlaveBlockTick();
void StoreSlaveBlockChanged(unsigned int uid, void* c);
bool StoreSlaveAwaitingAnyThread(unsigned int uid, int* pendingOut = 0);   // ANY THREAD: *pendingOut 1 = waiting only as a queued body not judged yet
void StoreSlaveEscapeHeldNote(unsigned int uid, int pending = 0);          // ANY THREAD: an escape held; pending as StoreSlaveAwaitingAnyThread said
void StoreSlaveEscapePassedNote(unsigned int uid);   // ANY THREAD (T-1557 fold D2): a waiting slave's 1 -> 2 from a caller that is not the automatic escape - passed
void StoreSlaveBlockForget(unsigned int uid);
/* decision 2034 = A (slaveblock.h ReturnBook): a returning captive armed at its owner's restore - the setter detour's hold (ANY THREAD: true
   held, its placement queued for the slave tick), the periodic check that left it a slave (ANY THREAD: its distance read at the slave
   tick), its own squad put away (store.cpp) */
bool StoreSlaveReturnHoldAnyThread(unsigned int uid, int cur, int want, int caller);
bool StoreSlaveReturnAnyArmed();
void StoreSlaveReturnPassedAnyThread(unsigned int uid);
void StoreSlaveReturnSquadAway(const std::string& id);
const int kHbCauseItem = 0, kHbCauseWake = 1, kHbCauseSquad = 2, kHbCauseMoney = 3, kHbCauseHome = 4, kHbCauseRecord = 5;
/* T-1429 (F2378 step 4, store.cpp HbNoteMoveAndArrival): an awake squad this game writes first appears awake with no record on the
   world server (squadevent.h EarlyMark) - a change to the record, as the causes above. (6 was the move mark: review fold 1 sends a move
   as a position-only record instead - HbSendMovePos.) */
const int kHbCauseMove = 6, kHbCauseEarly = 7;   /* T-1552 fold A: 6 again - a step without this game's writer grant marks a whole record (squadevent.h MoveRoad) */
/* T-1429 (F2378 step 2): a member of a squad this game writes was hurt (a hit, a wound, a knockout, its limb health crossing a band, a
   note the full ring could not take), lost a limb, or a skill reached another whole level (squadevent.h "hurt, limbs and stats") -
   changes to the record */
const int kHbCauseHurt = 8, kHbCauseLimb = 9, kHbCauseStats = 10;
/* T-1429 (F2378 step 2): an engine writer of health, limbs or stats ran on this character - noted after the engine's call by its hook.
   `why` is one of kHurtWhy* (the same numbers as squadevent.h kHurt*; store.cpp checks). The squad this game writes that holds it is
   marked (kHbCauseHurt / Limb / Stats), found by the member index - a map find. ANY THREAD - a player character (or a copy of one) is not
   noted (squadevent.h HurtNotes); off the main thread the address is queued in the hurt ring (interlocked only: nothing read, allocated,
   locked or logged; a full ring sets the character's drop bit - squadevent.h HurtDropBit) and the store's 1 Hz block marks its squad. */
const int kHurtWhyHit = 0, kHurtWhyRanged = 1, kHurtWhyLimb = 2, kHurtWhyKnockout = 3, kHurtWhyLevel = 4;
/* MAIN THREAD: 1 = a squad whose record this game writes holds the character - *id its record, marked changed; the record holds what the
   character carries now once its next whole write (items.cpp SpotTakerWrote) is stored (SpotTakerStored). 0 = no such squad */
int StoreTakerSquad(void* character, std::string* id);
void StoreNoteHurt(const void* character, int why);
/* T-1084: a character died (worldstate.cpp detour_declareDead, after the engine's call): the awake world squad this game writes
   that holds it is marked due (kHbCauseSquad). ANY THREAD - off the main thread the address is queued, never read, and the store's
   1 Hz block marks its squad (store.cpp SqEventDrainTick). */
void StoreNoteSquadEvent(void* character);
/* T-1442 step 3: a character died (worldstate.cpp detour_declareDead, after the engine's call, not a death applied from the shared
   state): noted for store.cpp DeadEventDrainTick, which judges its group the next frame and, on a wipe-out, deletes it then. ANY THREAD -
   interlocked only (src/common/deadevent.h), nothing read, allocated, locked or logged. */
void StoreNoteDeath(void* character);
/* T-1084: a pot's home building changed (spawn.cpp detour_setHomeBuilding: the 28 bytes of its home hand differ after the engine's
   call) / a shop squad's stock and money were set (items.cpp detour_refreshBuildingInventory: the squad's own address, or its active
   part). The world squad this game writes that owns it is marked due. ANY THREAD - off the main thread the address is queued, never read. */
void StoreNoteSquadHome(void* pot);
/* T-1334: a pot's home blanked (spawn.cpp detour_removeOwned: set before Ownerships::removeOwnedObject, empty after). The squad is marked
   due as for a move, and its next record written by this game sends its home as none ("-"). caller: the engine's code that called
   removeOwnedObject (its return address), for the [STORE] home blanked line. ANY THREAD - off the main thread queued. */
void StoreNoteSquadHomeBlank(void* pot, void* caller);
/* T-1610 c: an NPC group came up in area sx,sy - causelines::kAgFromSave / kAgFromRecord / kAgMadeNew / kAgRefused - for that area's
   [AREA] npc groups line (StoreTick writes it 20 s after the area's last group). ANY THREAD. */
void StoreAreaGroupNote(int sx, int sy, int kind);
void StoreNoteSquadRestock(void* squadOrActive);
int  StoreTradeCallHookOn();   /* 1 = every trade call on a squad's money is seen here (detour_takeMoney is in) */
// P2 item 1: connect to SharedWastelandsServer.exe (empty address = back to the in-game store). `store server <addr> <port>`.
bool SetStoreServer(const std::string& address, unsigned short port);
// Harness lever: move the awake platoon named worldId by (dx, dz) - `platoonnudge <id> <dx> <dz>`.
bool PlatoonNudge(const std::string& worldId, float dx, float dz);
// T-1590 piece 2 (b) TEST-ONLY lever: `hometown set <squad world id | same | from <town>> to <town sid | townpop id>` | `hometown show <squad>` (store.cpp HomeTownLever). MAIN THREAD
std::string HomeTownLever(const std::string& args);
// A copy of another game's squad carries that squad's id (CONTEXT) and its birth flag (squadbirth.h): the copy's kept byte is set from
// the flag (unknown: kept, so this engine puts it to sleep instead of destroying it).
void StoreBindPlatoon(void* platoon, const std::string& worldId, int birth);
// T-1429 copy settings (F1457): a copy of another game's squad gets the settings its newest record carries (base town, resident,
// imprisoned, squad number, a trader's restock; the type stays the announce's) - why: "made" (spawn.cpp, after the bind), "record",
// "takeover". The take-over only OWES the fill (CopySettingsOwe); it runs at the store's tick (CopySetOwedTick) or before any record
// write of the copy (CopySettingsOwedRun). MAIN THREAD.
void CopySettingsFromRecord(void* platoon, const std::string& worldId, const char* why);
void CopySettingsOwe(void* platoon, const char* why);
void CopySettingsOwedRun(void* platoon, const std::string& worldId, const char* road);
void CopySetOwedTick();
// A squad's birth flag (squadbirth.h: 1 born kept, 0 born not kept) noted at its creation. ANY THREAD.
void StoreBirthNote(void* platoon, int birth);
// The birth flag CONTEXT publishes for a squad: the one noted at its creation, copy or record, else its bound record's known flag; a
// flag read off the squad's own kept byte is -1 (squadbirth.h BirthToPublish). MAIN THREAD.
int StoreBirthOfPlatoon(void* platoon);
void StoreLinkFromWelcome(const std::string& address, unsigned short port);   /* E38 / decision 42: the notebook address the host published in its session WELCOME - opened at the title screen, before the world loads */
void StoreRoleLeftSingle();                         /* E38 / decision 43: a `join` or `store server` verb took this game out of single-player - read the record index that was skipped at start */
/* a group made here from a world record that carries no home key (written before the key existed) - its
   platoon and its record's position (posKnown 0 = the record has none). */
struct KeylessGroup { void* platoon; float x, z; int posKnown; KeylessGroup() : platoon(0), x(0.0f), z(0.0f), posKnown(0) {} };
int StoreKeylessRecordGroups(const std::string& townSid, KeylessGroup* out, int cap);   /* MAIN THREAD - those still bound here whose record names this town or names none ("" = every town); -1 = more than cap. One whose record has gained a key since leaves the list and its home is owed (StoreGiveOwedHomes) */
void StoreGiveOwedHomeTowns(const std::string& townPopId, void* town);   /* MAIN THREAD (towngen.cpp TpEvent, a town's check-up) - T-1590 piece 2 (b): the squads made from their world records whose home town was owed (hometownrec.h) are given this town now, unless a home building was set since */
/* MAIN THREAD (spawn.cpp's camp events): the squads made from their records whose home town is a camp not built here then (hometownrec.h).
   Given `town`, now this game's camp of that list key - returns the entries that ended; the camp left the world's list - the entries
   dropped; the list keys of the camps owed, added to *keys; a squad about to wake, given its camp when that stands */
int StoreGiveOwedCampHomes(const std::string& campKey, void* town);
int StoreDropOwedCampHomes(const std::string& campKey);
void StoreDropOwedCampsOffList();   /* the world's whole camp list has arrived: the entries whose camp it lacks dropped */
void StoreOwedCampKeys(std::set<std::string>* keys);
void StoreOwedHomeWoke(void* platoon);
void StoreOwedHomeAreaLoaded(int sx, int sy);   /* MAIN THREAD (build.cpp's zone scan) - an area has finished loading here: the squads made from their world records whose home building stands in it are given it in the next frames (store.cpp HomeOwedLookTick) */
int StoreGiveOwedHomes(const char* buildingKey, void* building);   /* MAIN THREAD - the groups made from their world records while this building (its position key) was not loaded here are given it as their home now (towngen.cpp TownGenGiveHomeTo); returns how many the building's residents hand now names */
void StoreNoteCopyHome(void* platoon, const std::string& worldId, const unsigned char* handRaw32, int buildingSent, int buildingResolved);   /* MAIN THREAD - a copy just built (spawn.cpp PrepareContextForSpawn): a building sent that did not resolve here leaves its home owed, given by the store's once-a-second owed-home check (store.cpp CopyHomeOwedTick) once that building is loaded here [t755-copyhome-owe] */
void StoreCopyHomeCheck(const std::string& worldId, int reused, int buildingSent);   /* MAIN THREAD - T-1508: a copy of another game's group just built (reused 0) or re-used (reused 1) by an announcement (spawn.cpp PrepareContextForSpawn) is listed for the once-a-second check against its record's home (store.cpp CopyHomeCheckTick, coopstore::CopyHomeCheckDecide); buildingSent 1 = the announcement named a building (its own owed road has it) */
std::string StoreHomeReport();   /* the home[...] counts for the [TG] report line (plain counter reads) */
void StoreHomeGiven(void* platoon, void* town, int byName);   /* MAIN THREAD: this game gave the squad `town` as its home town. byName 1: told by a name several towns share (hometownrec.h HtByName), so its loaded home building may still correct it and no placed key is sent or recorded for it; 0: known, an earlier note of the squad goes */
int  StoreHomeByName(const void* platoon, const void* town);   /* 1 = the squad's present home town `town` is one given by name; 0 for one the engine set since */
void StoreHomeClearGroup(const std::string& worldId);   /* MAIN THREAD, review MED 2 - one group's home key marked "-" (a copy's home that is a player's house, spawn.cpp) */
int StoreSetPersistentPod(void* platoon, int on);   /* Platoon::setPersistentSquad (0x7EB230): 1 called, 0 faulted, -1 no address row (T-805 b, build.cpp's buy callback) */
int StoreHomeClearForBuilding(const char* buildingKey);   /* MAIN THREAD - a house a player bought (build.cpp P18, here or applied from another game): every group whose home key names it is marked "-" (coopstore::kMetaHomeCleared, no home); returns how many */
int StoreTownPeoplePending(const char* townSid, int askSx, int askSy, char* holderOut, int holderCap);   /* decision 34 / T-580, ANY thread: does the notebook hold this town's creation back - townpending::kTownNotListed / kTownElsewhere / kTownHeld (src/common/townpending.h). (askSx, askSy) = the area the creation is for (-1 unread); holderOut (may be 0) names the note that holds it */
void StorePreTownWaitRefused(const char* townSid, const char* holder);   /* T-985 C2b fold 2, ANY thread: a town creation refused as held (holder = StoreTownPeoplePending's holder text) - counted and the town named when the holder is the load's town wait */
int StoreBuildingPeoplePending(const char* townSid, const char* buildingKey, void* bldTemplate, float bx, float bz, int askSx, int askSy, char* holderOut, int holderCap);   /* T-698, MAIN THREAD: StoreTownPeoplePending's answer for ONE building - only a held note homed at buildingKey, or a keyless note of the building's resident template (bldTemplate, may be 0) at (bx, bz), holds it; a note that cannot be told (no record here, a template or its position not known) holds every building of its town (townpending::NoteHoldsBuilding) */
int StoreTownRecordTally(const townrefill::TownId& town, townrefill::Tally* out);   /* MAIN THREAD - what this world's records say about one placed town's groups (deleted, or living: placed here, waiting here, elsewhere, unplaceable, creation failed); 1 = counted */
std::string StoreWorldStamp();   /* MAIN THREAD - the world this game is in now (townrefill::WorldStamp of its world name and the world id it holds); an unsent REFILLED or RECORD_GONE waits with it */
std::string StoreGoneTownReport();   /* the goneTown[...] counts for the [TG] report line (plain counter reads) */
int StoreTownGoneUnsent(const townrefill::TownId& town);   /* MAIN THREAD - this game's gones naming this town not sent to the world server yet */
int StoreRecordFacts(const std::string& worldId, int* owner, long long* writtenAt, int* gone, std::string* home);   /* T-984 (TEST lever's read), MAIN THREAD: 1 = a record of this world id is held here (*owner = the slot that wrote it, *writtenAt its stamp - 0 = a position-only entry, *gone = wiped out / thrown away); *home = the home key the records carry (g_homeOf: "" none, "-" cleared) either way */
/* T-1402 (owner 1740 a), MAIN THREAD: what a bug report reads of map square x,y - *mirrorFile = this game's mirror copy of its area
   file, <world>\<mirror>\zone.X.Y.zone ("" = no mirror folder yet); *serverDir = the world server's folder (where it writes <id>.platoon
   and <id>.meta) only when this game runs the world server - the hosting game, in a world folder of its own (not a joined one) - else "";
   returns 1 with *owner / *writtenAt / *seq = this game's record of zone.X.Y (who wrote it, when, the world server's seq), 0 = none held
   here (*owner -1). Names only: no file is opened. */
int StoreAreaReportFiles(int x, int y, std::string* mirrorFile, std::string* serverDir, int* owner, long long* writtenAt, unsigned long long* seq);
/* T-1402 (run T2493, F1163), MAIN THREAD: why StoreAreaReportFiles names no world-server folder, in words - not the hosting game; the
   hosting game whose world is kept here as joined (the world server keeps the world in another folder: this game's own folder for it
   holds no world.txt naming the world's id - the bench's world server, started with its own --root); no folder for the world. */
std::string StoreAreaServerNoneWhy();
int StoreRecordsHomedAt(const std::string& buildingKey);   /* MAIN THREAD - living world records whose group's home building is this key (the town refill's home test) */
int StoreTownGoneThisLaunch(const townrefill::TownId& town);   /* MAIN THREAD - groups of this town this game deleted since it started */
std::string StorePendNoteCommand(const std::string& op, const std::string& town, float x, float z, const std::string& kind = std::string(), const std::string& homeKey = std::string());   /* TEST-ONLY (pendnote verb, T-580), main thread: test notes in decision 34's pending set; kind "" / stale / asleep picks the note's id; kind home (T-1099): a note homed at building homeKey */
std::string StoreTestCommand(const std::string& arg);   /* TEST-ONLY (storetest verb), main thread: storetest nopos <worldId or part of one> | storetest nopos off | (T-1334, DEV build) storetest home show|drop <buildingKey> | storetest home move <buildingKey> <toBuildingKey> */
std::string StorePersonTripCommand(const std::string& arg);   /* TEST-ONLY (persontrip verb), main thread: persontrip check <worldId> - an awake group saved, cut, assembled again and compared */
std::string DialoguePauseTestCommand(const std::string& arg);   /* TEST-ONLY (talkpause verb), main thread: talkpause on|off - a conversation window pauses the game as in single player */
void NoteTownPeople(const std::string& worldId, const std::string& town);   /* main thread: a received note names its home town ("" = none) */
int StoreCaptorSlots(void* platoon, std::string* wid, std::map<int, unsigned int>* out);   /* MAIN THREAD: the players the squad's record of this world names as its people's captor (captormem.h), and those told since the world was loaded (StoreCaptorAdd), by world slot; how many. *wid the id its record is kept by */
int StoreCaptorAdd(void* platoon, int slot, unsigned int tags);   /* MAIN THREAD: this game was told that the player of this slot caged one of the squad's people; 1 = new, its record does not say so yet */
std::string StoreCaptorReportText();
std::string StoreWorldIdOf(void* platoon);   /* P4p: the group's id string (Platoon+0x78), "" if unreadable */
/* T-1429 s17 (src/common/uidkeep.h): the uid the squad's record here lists for a member handle (serial, type), 0 none; *listRead
   1 read / 0 no record or list / -1 unread, *writer uidkeep::WriterVerdict for the squad, *wid its id, *keySerial / *keyType the
   dialogue lock key listed beside the handle (0 none). MAIN THREAD. */
/* PROBE-START: P377 */ void StoreP377Body(void* platoon, unsigned int uid, int listedTaken, int how, unsigned int listed, unsigned int serial, unsigned int type, unsigned int index, unsigned int hcont, unsigned int hstamp, const std::string& tmpl, float x, float y, float z);   /* T-1429 T3633: a body of a squad loaded with an empty file name. MAIN THREAD */ /* PROBE-END: P377 */
unsigned int StoreUidKeepListed(void* platoon, unsigned int serial, unsigned int type, unsigned int index, int* listRead, int* writer, std::string* wid, unsigned int* keySerial, unsigned int* keyType, unsigned int* keyIndex);
bool StoreUkLinkUp();                                /* T-1552s re-check fold 1: the world-server link is up (a 'no writer' then is the world server's own answer). MAIN THREAD */
#ifdef SW_DEV_BUILD
std::string StoreSquadRecPlant(const std::string& rest);   /* T-1629 TEST-ONLY lever `squadrec plant <squad> from <other squad>` (DEV build): in this game's file of a sleeping squad, one listed person given the save handle of a person the other squad's record lists under another template (F2634's shape); one [SQUADREC] line; the status line. MAIN THREAD */
#endif
std::string StoreSquadRecDamage(const std::string& wid, int server);   /* DEV lever `squadrec damage`: squad wid's record file here (server 0) or the world server's stored file (server 1; refused unless this game's folder is the world server's own, coopown::SquadRecServerFileHere) damaged (coopown::DamageRecordBytes); the status line. MAIN THREAD */
int StoreSquadRecHere(const std::string& wid);       /* DEV lever: 1 = squad wid is a town squad (its record names a town) with a record file here. MAIN THREAD */
void StoreUkRecordAsk(const std::string& wid);      /* T-1552s: squad wid's list here does not read while people of it wait - its record asked once from the world server (the records FETCH). MAIN THREAD */
void StoreUkWriteDrop(const std::string& wid);      /* T-1552s review fold 6: squad wid went to sleep - its held write is dropped, not marked. MAIN THREAD */
void StoreUkWriteRelease(const std::string& wid);   /* T-1552s (owner 2104): a wait of squad wid ended - a write held for its record goes out once none of its people waits for it. MAIN THREAD */
unsigned int StoreUidListedPeek(void* platoon, unsigned int serial, unsigned int type, unsigned int index);   /* T-1586 (F2573): the same listed uid when the list reads (0 otherwise); sends nothing, logs nothing. MAIN THREAD */
unsigned int StoreUidListedElsewhere(void* platoon, unsigned int serial, unsigned int type, unsigned int index, int* records, std::string* listedIn, int* writer, unsigned int* keySerial, unsigned int* keyType, unsigned int* keyIndex, std::string* memberTemplate, std::string* uidsSeen = 0, const std::string* bodyTemplate = 0, std::string* refused = 0);   /* T-1586 (T3452): the uid exactly one OTHER squad record here lists for the handle when the body's own squad's record lists nothing of its serial + type (*records how many list it, -1 not asked; *listedIn, *writer that record's id and writer verdict - not known while the link is down; *memberTemplate the template it stores for the member; T-1629 (F2634): with *bodyTemplate the body's template, an entry (keyed or old) whose stored template is not it lists another person - not counted, *refused names it); sends nothing, logs nothing. MAIN THREAD */
int StoreSquadWriterAskId(const std::string& wid);   /* T-1586 (T3452) review fold 2: the take this game has a basis for, else the ask 'am I still the registered writer?', for squad id wid by SwAskSend's rule (once per wake); 1 = sent now. MAIN THREAD */
int StoreSquadWriterAskOutId(const std::string& wid);   /* T-1586 (T3452) review fold 2: 1 = this game's take or ask for squad id wid is unanswered on a live link; read live, sends nothing. MAIN THREAD */
std::string StoreUkIdxToken();   /* fold 4 (F2601): the handle index catch-ups and their ms, for the REPORT. MAIN THREAD */
int StoreUkListWhole();     /* attempt 2 (F2601): 1 = this link's record feed has finished (a record absent now is a new person's). MAIN THREAD */
int StoreRecordFactionSame(void* platoon, const std::string& wid);   /* 1 = squad record wid here is of the faction platoon's squad is in; 0 = another one, or either did not read. MAIN THREAD */
int StoreUkOfflineLong();   /* attempt 2 (F2601): 1 = the link has been down longer than the list's grace. MAIN THREAD */
void StoreUidElseMoved(void* platoon, const std::string& from, unsigned int uid);   /* T-1586 (T3452) review fold 3: uid adopted from squad from's record for a body of platoon's squad - from's writes keep him listed until the echo of a write of platoon's squad listing him. MAIN THREAD */
void StoreUidElseCounts(long long* set, long long* ended, long long* cut, long long* capSkipped, long long* writes);   /* T-1586 (T3452) review fold 3: the REPORT's elseKept counts */
void StoreUidElseForget(unsigned int uid);   /* T-1586 (T3452) re-check fold 1: uid's body here destroyed (the uid finished) - an old squad's keep of him ends. MAIN THREAD */
int StoreUidRemadeKeep(void* platoon, unsigned int uid, std::string* wid);   /* T-1586 (F2573) fold 3: a re-made second body of uid in the squad was removed - uid stays on the squad's list though his copy is here; returns the uids the list holds (-1 unread), *wid its id. MAIN THREAD */
int StoreSquadWriterHere(void* platoon);   /* T-1552: 1 = this game is the registered writer of the squad now (uidkeep::WriterVerdict 1), else 0; read live, sends nothing. MAIN THREAD */
int StoreSquadWriterAsk(void* platoon);   /* T-1552: the RUNS take when this game runs the squad (T-1586 T3462: store.cpp SwSweepRunsTake), else the ask 'am I still the registered writer?' for the squad by store.cpp SwAskSend's rule; 1 = sent now. MAIN THREAD */
int StoreSquadWriterAskOut(void* platoon);   /* T-1552: 1 = this game's take or ask for the squad is unanswered on a live link; read live, sends nothing. MAIN THREAD */

/* T-1575 F2440: the uid the player's own squad records list for a handle of a body of this game's own player faction (store.cpp) */
unsigned int StoreOwnUidListed(void* platoon, unsigned int serial, unsigned int type, unsigned int index, int* indexRead, unsigned int* keySerial, unsigned int* keyType, unsigned int* keyIndex);
/* T-1429: a person left the squad wid by a hire or a recruit - the squad's record here, when this game writes it, is written again without
   the uid in its list and sent. 1 written again, 0 nothing listed or not this game's to write, -1 not read or not written. MAIN THREAD.
   StoreRecordIdOf: the squad's record id (the bound id first, else the engine's), read before the person moves; "" none. */
std::string StoreRecordIdOf(void* platoon);
/* the world squad the records here place the person uid in - the newest one listing him (personrec::OwnerOf), read through the uid
   index. "" = not known: no list names him, his newest record is deleted, or a list that could name him (or that of `squad`, the squad
   asked about) does not read. MAIN THREAD. */
std::string StorePersonSquadHere(unsigned int uid, const std::string& squad);
int StoreUidKeepLeft(const std::string& wid, unsigned int uid);   /* a hire or a recruit */
int StoreUidKeepLeft(const std::string& wid, unsigned int uid, unsigned int why);   /* why: personrec::kSetGoneLeft, or kSetGoneDeleted for a person the engine deleted here while the squad sleeps */
/* a person of the squad wid left the world for good (the engine deleted him, or another person stands at his address under the handle the
   record lists for him): his uid goes on the squad's gone list, which this game's next
   set of the squad carries. Returns uidkeep::GoneRoute: kGoneWriter (this game writes the record), kGoneNotWriter (filed; the record is its
   writer's, whose next write lists only its members), kGoneRefused (off the main thread, no id or uid, or the list full). MAIN THREAD. */
int StoreSetGoneNote(const std::string& wid, unsigned int uid);
/* the same for a person the engine deleted here as "wandered out of zone" while others of the squad stay awake: filed by the store's tick
   personrec::kGoneWanderMs later (link-up time; sooner when no other game is in the world), and only when no other game runs him by then and he has no body here (GoneWanderStep) - until then, and
   when another game took him over, he stays on the squad's list. The answer is the road he would take now. MAIN THREAD. */
int StoreSetGoneWander(const std::string& wid, unsigned int uid);
void StoreMoneyOrigin(void* platoon, const void* own, int* decided, int* copy, int* savedUnknown);   /* who gave that squad's pot its money, for the announce pass (coopsquad::MoneyMadeHere) */
int StoreMoneyNoFigure(void* platoon, const void* own, int people, int sx, int sy);   /* its record carried no money: 0 no, 1 not yet, 2 ready (coopsquad::MoneyNoFigure) */
void StoreMoneyFigured(void* platoon);   /* that squad's money is known now: its record is written with it */
/* T-1552 F2451: 1 = this game built platoon from its squad's record (CreateUnknownSquad), 0 not. MAIN THREAD. */
int StoreMadeFromRecord(void* platoon);
/* T-1552 F2451: 1 = the record bodyWid here lists uid and owns him over the record holderWid by the world server's rule (recordbuild.h
   OtherRecordOwns; a record stamped 0 here left out); 0 not, or a list did not read. MAIN THREAD. */
int StoreRecordOwnsOver(const std::string& bodyWid, const std::string& holderWid, unsigned int uid);
std::string SquadBuildToken();   /* the REPORT's squadBuild words (store.cpp, beside CreateUnknownSquad) */
// P1b (b): the platoon is being destroyed by us (a live announcement superseded a sleeping copy) - forget it.
void StoreUnbindPlatoon(void* platoon);
// P1c: a SLEEPING platoon of this faction with this world id, from the engine's own list (0 if none).
void* FindSleepingPlatoon(::Faction* f, const std::string& worldId);
/* T-1555 F2392: the sleeping platoon of squad worldId a road may remove as a copy - `self` when the sleeping list holds it, else the first of
   that id that is not this game's own raid squad (a lent raid squad's original is never taken); `road` names the remover in its line. MAIN THREAD. */
void* StoreFindSleepingCopy(::Faction* f, const std::string& worldId, void* self, const char* road);
void* FindAwakePlatoon(::Faction* f, const std::string& worldId, const void* skip = 0);      // P3: the faction's ACTIVE list, by id (0 if none); skip: a platoon the search passes over (the announcement's own squad here)
/* a sleeping copy of squad worldId was put away for another game's: the squad waits, and is built again from its record once nobody runs it
   and no copy of it stands here (LoadedWaitTick). MAIN THREAD. */
void StoreSleeperWaits(const std::string& worldId);
/* THIS GAME'S SLEEPING COPY of squad worldId (never skip, never its own raid squad) and what the rule asks of it (sameidpair.h SleeperFacts:
   its origin, this game's part in the squad, the announcer at announcerSlot, the record's people list); announcerRuns, handedOver and
   playerSide are the caller's. copy: the sleeper itself when the caller holds it (a wake), else 0 = looked up. 0 = none. Reads only. MAIN THREAD. */
void* StoreSleeperFacts(::Faction* f, const std::string& worldId, const void* skip, void* copy, int announcerSlot, sameid::SleeperFacts* out);
long StoreWorldGenNow();            /* inv7e2 fold: this game's world-load generation (g_worldGen) */
unsigned int StoreWorldLoadAgeMs(); /* ms since this game's current world load reached its first running tick; squadorigin.h kLoadAgeUnknown before that. Any thread. */
void StoreNoteLinkDown();           /* inv7e2 fold: the game link went down / the session was left - remember the world-load generation. Any thread. */
long StoreWorldGenAtLinkDown();     /* inv7e2 fold: -1 until the first link down */
int PlatoonSessionMemberUids(void* platoon, unsigned int* out, int cap);   /* inv7e2: the session uids of the live members; -1 = unreadable or more than cap */
int StorePlatoonMineMembers(void* platoon);   /* M7a3f4 item 1 [m7a3f4-sh0]: live members this game runs (retired-before-destroy rows too); -1 = unreadable */
int StoreArHoldPeople(void* platoon);   /* T-1084 step 3: 1 = a save's group held pending (its area's records not all here yet) - its people are not adopted until it is settled; the first sight of a group loaded awake is decided here when the sweep sees it first. MAIN THREAD */
int StoreIdBoundElsewhere(void* platoon, const std::string& worldId);   /* 1 = another squad here is bound to worldId; MAIN THREAD */
void StoreNameSettled(void* platoon, const std::string& worldId);   /* the squad bound to worldId now carries it as its engine id too: the id's entry names it, unless another squad here still answers to it; MAIN THREAD */
int StoreSeatListed(void* platoon, unsigned int uid);   /* 1 = the squad's record lists uid, everybody in it has a number and nobody has this one; 0 = not listed, or the list did not read; -1 = not yet: he stands in it, somebody in it has no number, or its people did not read; MAIN THREAD */
int StoreIsWakeDup(void* platoon);   /* 1 = a save copy whose wake was refused beside this game's live copy of the squad (its people are not adopted; it is destroyed); MAIN THREAD */
void StoreSquadHoldFill(void* platoon);   /* T-1657, MAIN THREAD: a squad made here for another game's people, or a person announced into one - it counts as whole while they arrive and live (src/common/squadhold.h) */
std::string StoreSquadHoldReport();   /* T-1657: the squadHold REPORT line */
void StoreCtxSleptForget(void* platoon);   /* T-1229 fold 1: the platoon reused for the other game's live announcement - its last sleep's take-back answer (g_ctxSleptMine and the counts) no longer holds; MAIN THREAD */
int StoreCtxSleptCounts(void* platoon, int* chars, int* known, int* mine);   /* T-1229: 1 = a context platoon whose last sleep here held a person this game runs (the wake rule's g_ctxSleptMine), with that sleep's member counts (0s if not kept); 0 = not; MAIN THREAD */
int PlatoonHasSessionMembers(void* platoon);                          // section 13: 1 if any live member is a session uid
int StoreIdOriginSlot(void* faction, const std::string& worldId, const void* skip, int* mySlot, int* numberBlock, int* why);   /* the squad's origin slot (squadorigin.h: its number's block, or for a save squad the game that runs it now; -1 = no answer); skip = a platoon not to read; *mySlot = this game's slot (-1 = no relay); *numberBlock = the number's own block; *why = the source that decided it (sqorigin::kBy...) */
int StorePlatoonCopyOrigin(void* platoon, void* faction, const std::string& worldId);   /* sameidpair.h kCopyLive / kCopyFromRecord / kCopyFromSave: where this game's platoon of the squad came from. MAIN THREAD */
int StorePlatoonOwnCopyOrigin(void* platoon, const std::string& worldId);   /* the same, under the platoon's own faction - what CONTEXT carries (sameidpair.h WireOfOrigin); kCopyUnknown unreadable. MAIN THREAD */
int StorePlatoonActiveChars(void* platoon);                           /* inv7a3: the platoon's live member count, -1 if unreadable */
int StoreRetireLocalCopy(void* platoon);
int StorePlatoonBound(void* platoon);   /* 1 = the store keeps this squad (it answers 'persistent' for it), 0 = the engine's own rule decides. MAIN THREAD */
int StoreLastKeepAnswer(void* platoon, unsigned int maxAgeMs);   /* T-1484 fold: the 'persistent' answer the keep hook (detour_isPersistent, 0x7EB9D0) last gave the game for this squad on the main thread - 1 kept, 0 not; -1 none within maxAgeMs (or off the main thread). Reads only. MAIN THREAD */
void StoreNoteOtherRunRemoved(void* platoon, unsigned int uid, int kind, int deadRead);   /* T-850, MAIN THREAD: a living person (deadRead 0) its squad here (the Platoon read at the removal) lost - kind sqbirth::kLost*: another game's puppet put away by this engine (1), a copy removed on its runner's say-so alive (2), this game's own person offered at its put-away (3); the squad's destroy keeps its record while such a person lives elsewhere */
void StoreHandOverJudge(const std::string& id, int toSlot, long long released, long long kept);   /* T-850 (T2230), MAIN THREAD: handoff.cpp's XFER ACK passed `released` people of squad `id` to the game in toSlot and kept `kept` here - the heartbeat's writer re-check runs for it now (sqwreg::HandOverStep), so the release goes out */
void StoreRunHeldSettle(unsigned int uid);   /* T-850 fold 1b, MAIN THREAD: handoff.cpp - the release of uid ended (taken, asleep / cancelled, no longer this game's): the squad deletes held for it are decided */
int StorePlacedHeldAnyHere();   /* T-1627 last check: 1 = on the main thread with a held squad delete open (reads the held list only there); else 0 - the destroy hook asks nothing more */
void StorePlacedHeldUnloaded(const void* character, int hasUid, int justUnloaded, int reasonClass);   /* T-1627 re-check fold 3, MAIN THREAD: worldgen.cpp's destroy detour, an unload removal of a character before its uid row is retired (hasUid: its uid read there) - a held prisoner put away with no uid drops his old squad's held delete (nothing deleted) */
void StoreOtherRunDied(unsigned int uid);   /* T-850 fold 1, MAIN THREAD: the runner's DESPAWN of a copy (it died) */
void StoreDeadBodyEnded(void* platoon, int offThread, unsigned int uid, int justUnloaded, const char* reason, int deadState);   /* spawn.cpp, MAIN THREAD: the engine ended the body of a person of platoon (rotted, eaten, burned) - a dead one goes on the squad's gone list (removalreason.h DeadBodyGone); offThread 1: platoon is only looked up by address */
void StoreDeadBodyNoUid(void* platoon, int offThread, const void* body, unsigned int serial, unsigned int type, unsigned int index, const std::string& bodyTemplate, int justUnloaded, const char* reason, int deadState);   /* the same for a body with no uid: his handle and template name him, and any doubt leaves him listed */
void StoreDeadBodyOffThread();   /* any thread: such an end of a body with no uid off the main thread, counted */
void StoreNoteUnloadEmptied(void* platoon, int offThread);   /* T-999 fold 3, MAIN THREAD: spawn.cpp's UNLOAD removal of a character notes its squad (the Platoon, 0 = none) - a bound squad emptied by the engine's own unload keeps its discard to its destroy; offThread = 1: counted, not noted */
void StoreModRemovalElseNext(unsigned int uid);   /* attempt 2 (F2601 third body): the next StoreModRemovalMark is the removal of a second body of uid, which another squad's record lists (worldsync.cpp TakenRemakeDrain). MAIN THREAD */
void StoreModRemovalMark(void* platoon, int livingAfter);   /* T-1080: this game is about to remove a person of platoon; livingAfter = its living members left (-1 not read) - a squad left with nobody living keeps its record at its discard */
void StoreOrphanEmptiedSquad(void* faction, void* active, void* platoonHint, int havePos, float x, float z, const void* const* gone, int goneN);   /* havePos / x / z: where the last person removed stood; gone: the people removed (compared by address only); platoonHint: their squad read before the destroy, looked up by address in the sleeping list when the squad is no longer awake - a squad this game's save split off another game's people is removed once empty (squadorigin.h SaveSplitDrop) */   /* T-300 fix 2, MAIN THREAD: the orphan purge removed people of this ActivePlatoon - another game's file-built squad in an area another game holds is thrown away once empty; a world NPC squad's copy forgets its record stamp once empty (squadwriter.h NpcPurgeForgetStamp) */
bool PlatoonWipe(const std::string& worldId);
// Owner 1205 a, TEST-ONLY lever `clearnear <x> <z> <r>` / `clearnear here <r>` (src/common/clearnear.h): every AWAKE outside squad
// with a member within r of (x, z) - `here`: of this game's watched player character - that this game runs is removed through
// PlatoonWipe (wandering groups only); player-side squads, squads the run spawned, a town's own squads (a home town that is a real
// town - a nest home is not kept) and squads this game does not run are kept. `here` also sweeps around each other player's
// character this game knows. One [CLEARNEAR] line per wiped squad. Returns the status line
// `ok clearnear wiped=<n> base=<n> kept=<n> (players=<n> runSpawned=<n> notHolder=<n> town=<n>) faults=<n>`.
// MAIN THREAD.
std::string ClearNearLever(const std::string& args);
// T-1385 TEST-ONLY `lentcopytp <units> [waitS]` (command_channel.cpp): the point <units> from this game's newest lent copy
// that woke here before and now sleeps KEPT (its lend open, asleep, not given back), toward the centre of the copy's own area, so this
// game's player stands beside it and the copy's spot lies inside this game's wake box. 1 = found (*x, *z the point, *what the copy,
// its spot and area); 0 = no such copy now. MAIN THREAD.
int LentCopyKeptAsleepPoint(float units, float* x, float* z, std::string* what);
// T-1243 TEST-ONLY lever `zonedamage <zone id> before|after <offset> <length>` (src/common/zonecheck.h): the next send of that area
// record by this game has <length> bytes from <offset> set to zero, before this game's own check (it must refuse the send) or after it
// (the world server must refuse it). One use per arming. Returns the status line. MAIN THREAD.
// T-1243 (owner 1523): `mirror` - this game's next mirror write of that area record: its mirror FILE is damaged after the write and
// the send, and the kept record table is written again to match it.
std::string ZoneDamageLever(const std::string& args);
// The run's own spawns, kept by clearnear: a character a spawn lever made (by its uid) and a squad a lever made (by its Platoon).
// MAIN THREAD; bounded sets, written only by the TEST-ONLY spawn levers.
void ClearNearNoteRunUid(unsigned int uid);
void ClearNearNoteRunSquad(void* platoon);
// E30-3 (P6p) lever, MAIN THREAD: quit through the GAME'S OWN pause-menu exit path, so a harness run
// exercises the P6l hook on the confirm dialog's accept path without a human pressing Escape (F010: the
// engine ignores injected input, so there is no other way to reach it). Returns false and logs WHY if it
// refuses - the hook did not arm, no world is running, the quit is already latched, or this is not the
// main thread; it never calls the engine on a refusal. true means the engine's exit path was entered and
// the game is on its way out.
bool QuitViaMenu();
bool KillNamed(const std::string& nameSubstring);   /* E21 (T223) lever, MAIN THREAD: declare dead the first LOADED character whose game-data name contains this substring and whose Character::isUnique says it is a named character. `platoonkill nearest` picks by distance and T223 got a passing group; this picks by name. */
bool PlatoonKill(const std::string& worldId);       // T203 lever: every member declared dead through the engine (the natural wipe-out chain)       // T199 lever: destroy a group as the engine would after a wipe-out (the delete path end to end)
#ifdef SW_DEV_BUILD
std::string DecaySquadLever(int killN, float hours, int awayN = 0, int woundN = 0);   /* TEST-ONLY, MAIN THREAD: the biggest awake world squad here - killN > 0: its last killN living members declared dead; awayN > 0: the bodies of its last awayN living members put away, they stay on its list; woundN > 0: its last woundN living members lose 60 of the left arm's health; else its dead members rot after <hours> in-game hours */
#endif
int  StoreRecordCreated(void* platoon);            // P4e: a group created asleep -> the notebook now (1 ok, 0 off, -1 failed)
void StoreOwnRaidNote(void* platoon);              /* T-1122 own raid squads: a raid squad the creation gate made here (towngen.cpp) - ANY THREAD */
void StoreAdminDestroyBegin();                     // P4e: our own destroys (retire/supersede) are not "gone"
void StoreAdminDestroyEnd();
/* M2 (decisions 32/44/54): ApplyRemoteGone and StoreWorldListed were the session link's RECORD_GONE / WORLD_LISTED entries - deleted. */
void ApplyDeletedBits(const std::string& faction, const std::vector<char>& bits, const char* from);
int  StoreAreasTaken();   /* fold 4 (review): 1 = the world server takes this game's AREAS now (a world-road game only after its IN_WORLD on this link) */
void StoreAreaFileNote(const int* xy, int count, const int* playerXY, int playerCount);   /* MAIN THREAD: one zone tick's loaded areas and player-character areas (as StoreSendAreas takes them) for this game's area file - written, read back at the next join and measured; nothing is filtered by it */
int StoreLoadMarkHeld();   // T-1547: MAIN THREAD - 1 from the loader's own pause press to its loading field's 0: every AREAS this game sends carries the loading mark
int  StoreNewGameScreenNow();   /* T-1665, MAIN THREAD: 1 = the new-game character screen is open now (not the hiring editor) */
int  StoreAreasScreenSent();    /* T-1665, MAIN THREAD: 1 = the last area report on the wire said so */
long long StoreAreasScreenReports();   /* T-1665: area reports sent with that bit */
int  StoreSendAreasSkip();   /* T-1576 (F2445), MAIN THREAD: why the last StoreSendAreas refused (areawatch::Gate; kGateNone = it sent) - log only */
bool StoreSendAreas(const int* xy, int count, const int* playerXY, int playerCount, int loading, int worldLeft = 0);   // worldLeft 1 = the world it reported is gone (coopdrop::kAreasFlagWorldLeft); decision 1556: loading 1 = the AREAS loading mark (coopdrop::kAreasFlagLoading); my loaded areas (x,y pairs) to the world server, then this game's player-character areas (x,y pairs, the followed character's first, at most coopdrop::kAreasPlayerSectorsMax); playerCount 0 = not known, and the world server drops this game's rows
bool StoreProfileFactionName(const std::string& name, const char* why, int rename);   /* names2a: MAIN THREAD - PROFILES kind 3 (a load) or 5 (rename != 0: the player renamed), my faction's name for my profile's notebook row; false = not sent now (no profile / link down) */
bool StoreProfileFactionSeen(unsigned num, const std::string& name);   /* T-368, MAIN THREAD: PROFILES kind 6 - this game has the FACTION answer naming `name` for profile num; false = not sent (another pick, link down) */
bool StoreFactionNameTakenInWorld(const std::string& name);   /* T-368, MAIN THREAD: another profile of this world (connected or not) has this faction name (coopprof::FactionTakenIn over the world's TAKEN list; false in single player) */
std::string StoreTakenFactionsText();                          /* T-368, MAIN THREAD: that list and its counters, for a log line */
bool StoreProfileRequest(int kind, unsigned num, const std::string& name);   /* prof1: MAIN THREAD - PROFILES up (1 NEW <name>, 2 DELETE <num>); false = the notebook link is down */
/* prof3 (design-mpmenu1 section 8) - THE YOUR PROFILES SCREEN'S HALF IN THE STORE.  MAIN THREAD, all of them: the PROFILES
   answer is read by PumpLink (main thread), and ui.cpp reads these from its title tick (main thread). */
struct StoreProfRow { unsigned num; std::string name, faction; long long lastPlayed; StoreProfRow() : num(0), lastPlayed(0) {} };
void StoreProfilesByPanel();       /* the panel's Host / Join armed this connection: its profile list waits for the player's pick */
int  StoreProfilesPanelDriven();   /* 1 = armed by the panel AND shared_wastelands.cfg has no TEST profile= (else the automatic pick runs, as before) */
void StoreProfilesPanelGone();     /* review-prof3 D1: the panel latched itself off - the automatic rule takes the profile pick */
int  StoreProfilesWaiting();       /* 1 = panel-driven, a list has come, this game is in the world's waiting room and has picked nothing yet */
int  StoreLobbyAnswerGen();        /* T552, MAIN THREAD: the link generation the world's lobby list came on (still in the lobby, link up), -1 none */
long long StoreProfilesPanel(std::vector<StoreProfRow>* rows, unsigned* cap, unsigned* select, std::string* say, int* verdict);   /* the last answer handed to the screen; returns its change number (0 = none yet) */
int  StoreOpenSaveName(char* out, int cap);   /* PP6 fold-2 F2, MAIN THREAD: SaveFileSystem+0x120, the open save's name (the PP5 redirect's read) - 1 = read into out, 0 = unreadable */
int  StoreAutoLoadFacts(std::string* folder, int* found, int* quickSave, int* neverPlayed, std::string* profName);   /* T-201 PP6': MAIN THREAD - 1 = the pick is admitted and its folder decided */
bool StoreSpImportRequest(const std::string& name, const std::string& folder, unsigned ask = 0);   /* T-1383: ask - the creator's tick boxes (worldhist::kAskDead 1 / kAskRelations 2) */   /* T-1096, MAIN THREAD: NEW PROFILE with import from a single-player save (PROFILES kind 7); false = not a single-player save or the link is down */
unsigned StoreSpImportWord();   /* T-1096: the last PROFILES answer's import word (spimport::kWord*; 0 = none sent) */
unsigned StoreSpAnswerGen();    /* T-1383 fold: answers carrying an import word so far */
bool StoreSpImportReask();      /* T-1383 fold: ask the world again what this player may import (PROFILES kind 8) - false = not sent */
int  StoreSpImportMoving();   /* T-1096 part 3, MAIN THREAD: 1 while the carry StoreResetCarryMoving reports is an import from single player */
int  StoreSpImportSaves(std::vector<std::pair<std::string, unsigned long long> >* rows);   /* T-1096, MAIN THREAD: the single-player saves (folder, quick.save FILETIME), newest first */
int  StoreResetCarryPost(const std::string& folder);   /* T-36 S2, MAIN THREAD: PostLoadChecked(folder), or Kenshi's IMPORT GAME in its place when the pick is carried into the reset world - the same return codes */
int  StoreResetCarryMoving();   /* T-36, MAIN THREAD: 1 while this pick is carried into the reset world (decided, its own save not yet made) - the HOST GAME / JOIN line says so */
int  StoreWorldWentBack(unsigned long long* at);   /* MAIN THREAD: 1 = this stay's world went back to an earlier save of it since this player's own save here was made (from the
                                                      WELCOME until the title); *at = when it was loaded back, unix seconds, 0 = not known. For the notice; may be asked every frame */
int  StoreNewGameReshowTake();
int  StoreNewGameReshowPending();   /* 1 = a refused NEW GAME's window is shown again on the next title tick (not taken) - MAIN THREAD */
int  StoreSaveRequestCode(const void* saveMgr);   /* T-201 PP6': SaveManager+0xA0, the pending request code (-1 unreadable) - MAIN THREAD */   /* T-201 PP6' fold (F1): 1 once after a refused NEW GAME - the title pump shows the NEW GAME window again */
bool StoreProfilePickFromPanel(unsigned num);   /* PLAY: ProfilePick(num), the same pick the automatic rule makes; false = nothing waits for a pick */
/* M5a (T-197 piece 4; store protocol 59) - THE LIVE ROAD THROUGH THE NOTEBOOK, MAIN THREAD. StoreLiveReady: this game's
   notebook link is up, welcomed and speaks this build's store protocol (a WELCOME of another protocol is no link), so a
   live game-to-game message can go through it. StoreSendLive: one LIVE (53) up - {route, target, inner type, inner payload}
   (src/common/liveenvelope.h); false = not sent (live[...,sendFailed] on the [STORE] REPORT line). A caller takes EXACTLY ONE
   road per message and never retries a refused one on the session link. StoreLiveGen: the welcomed notebook link's
   generation while StoreLiveReady(), else 0 - it changes once per new welcomed link. M16 fold 3 (T775): `reliable` picks
   the link's channel - true = reliable (channel 0), false = unreliable and unsequenced (channel 1, the latest-wins MOVE and
   STATE, exactly as on the session link); the world server forwards a LIVE with the reliability it arrived with. */
bool StoreLiveReady();
/* T-1122 build (src/common/raidsquad.h): MSG_RAID_LEND's arrival (net/session.cpp OnRaidLend) - fromPeer the transport's sender key */
void ApplyRaidLend(const char* p, size_t n, unsigned int fromPeer);
/* T-1122 redesign (b): MSG_RAID_END's arrival (net/session.cpp OnRaidEnd) - fromPeer the transport's sender key */
void ApplyRaidEnd(const char* p, size_t n, unsigned int fromPeer);
/* T-1122 awake hand (owner 1524, src/common/raidsquad.h): MAIN THREAD. The sender, at each ordinary hand-over send (handoff.cpp: the
   forced and follow-leader XFER, their resends, the RELEASE offer and its resend) - the squad by its awake object `ap`, or (ap 0) by its
   faction and engine id: when its raid campaign was made on this game, AWAKE goes to toSlot first. 1 = sent. */
/* T-1122 whole or none (owner 1581 a, 2026-11-09): returns raidsq::kLgWholeAtReceiver (1) the block went - the receiver takes all or none,
   kLgOrdinary (0) not a lent squad here, kLgHoldBack (-1) a lent squad whose block does not go - NOT handed over (no XFER, no RELEASE offer) */
int RaidAwakeHandSend(void* ap, void* faction, const std::string& squadId, unsigned int keyUid, int toSlot, int whole = 1);
void RaidLentWholeNote(int which);   /* T-1122 whole or none: the raidLendWhole token's counters (raidsq::kLw*) */   /* whole: T-1122 re-check fold 5 (0 = a member was held back from this hand-over) */
/* the receiver: 1 = an AWAKE block (or an applied awake row) names this hand-over key uid - its members' carried goals are not issued */
int RaidAwakeBlockHas(unsigned int keyUid);
/* the receiver, after the take: the block applied to the squad it took (ap: that uid's awake squad here, 0 none) */
void RaidAwakeTaken(unsigned int keyUid, void* ap, int whole);
void RaidAwakeTakeNote(unsigned int keyUid, int whole);   /* T-1122 fix A re-check fold (2): every take's fullness by its key uid (1 all named taken, 0 part), block or not */   /* whole (T-1122 fix A review fold 1): every member the hand-over message named was taken here (1), part (0) */
/* handoff.cpp: the awake squad (ActivePlatoon) of uid when this game runs uid (*mine 1), else 0 */
void* HandoffMySquadApOf(unsigned int uid, int* mine);
/* T-1122 review fold 3 (handoff.cpp): 1 = uid is in an open RELEASE offer of this game (the RELEASE road decides it first). MAIN THREAD. */
int HandoffReleaseHolds(unsigned int uid);

/* T-978 BUBBLE: 1 = the conversation window now open had its opening pause skipped (T-288's g_dlgPauseSuppressed). MAIN THREAD. */
int StoreDlgPauseSkipped();
bool StoreSendLive(unsigned int route, unsigned int target, unsigned int innerType, const std::vector<char>& inner, bool reliable);
long StoreLiveGen();
/* MAIN THREAD: what the link to the world server still holds undelivered (net::ITransport::SendQueued) - a bulk sender that
   can wait sends only while it is nearly idle. false = no welcomed link, or the link cannot say. */
bool StoreLiveSendQueued(long long* packets, long long* bytes);
/* M11a S3 (T-197; manager decisions 4(a), 7(a), 2026-09-30), MAIN THREAD. StoreSendHostClosingLive: the world's operator's
   SESSION_CLOSING, ALSO sent LIVE route WORLD (net/session.cpp SessionSendClosing); false = this game is not the operator on a
   welcomed link. StoreWorldRoadPing: a world-road game's PING to the operator by LIVE SLOT (the `ping` verb when no session link is
   up); false = not on the world road, no operator known, or no link. */
bool StoreSendHostClosingLive(const char* why);
bool StoreWorldRoadPing(const char* why);
/* M6 (T-197 piece 6, store protocol 60): StoreLiveProbe - MAIN THREAD, the `liveprobe` command (TEST ONLY): one LIVE AREA
   probe for this game's player sector; the status line. StoreNoteCatchupAnswer - the catch-up answer's counters.
   WorldsyncCatchupAsk (defined in worldsync.cpp) - MAIN THREAD, the drain: answer one CATCHUP ASK. */
std::string StoreLiveProbe();
void StoreNoteCatchupAnswer(bool decoded, bool sent, long long chars);
void WorldsyncCatchupAsk(const std::vector<char>& payload);
bool StoreSendTeam(const std::vector<char>& payload);   /* T-546 step 3: MAIN THREAD - an encoded TEAM request to the world server; false = the link is down */
bool StoreSendFallen(const std::vector<char>& payload);   /* T-556: MAIN THREAD - an encoded FALLEN request (ADD / TAKE / ASK) to the world server; false = the link is down */
// T-810 (money.cpp; src/common/moneywire.h): this game's money and the ledger its pp.money record carries. MAIN THREAD.
// StoreMoneyReady: 1 = the money may change now - a records store open and writing, a live world, no records restore waiting,
// the money record neither off nor held, and the ledger read from the store (else 0, *why says what is missing).
// StoreMoneyLedger: the ledger the next pp.money write carries (0 while it is not read for this store, world and load).
// StoreMoneyRead: 1 = *money read. StoreMoneyTake: the game's own take (Ownerships::takeMoney) - 1 taken, 0 refused (short),
// -1 no purse or a fault. StoreMoneyAdjust: the purse moved by `delta` in place, as the records restore sets it - 1 done, 0 it
// would pass an int, -1 no purse. StoreMoneyWriteNow: pp.money handed to the writer now, *seq its number; false = not written.
// StoreMoneyOnDisk: the write numbered `seq` (0 = one read from disk) is on disk. StoreSendMoney: one MONEY message to the
// world server (false = the link is down). StoreMoneyLink: the welcomed link's number, -1 while there is none.
int  StoreMoneyReady(std::string* why);
moneyw::Ledger* StoreMoneyLedger();
int  StoreMoneyRead(int* money);
int  StoreMoneyTake(int amount);
int  StoreMoneyAdjust(int delta);
// T-478 TEST-ONLY (the `money` lever): StoreMoneyPay - the game's own Ownerships::takeMoney with ANY amount (a negative amount is a
// gift): 1 taken or given, 0 refused (short), -1 no purse or a fault. MAIN THREAD.
int  StoreMoneyPay(int amount);
bool StoreMoneyWriteNow(unsigned long long* seq);
bool StoreMoneyOnDisk(unsigned long long seq);
bool StoreSendMoney(unsigned type, const std::vector<char>& payload);
bool StoreSendTrade(const std::vector<char>& payload);   /* T-1167 piece 2: MAIN THREAD - one TRADE up message (src/common/tradewire.h); false = the link is down */
long StoreMoneyLink();
// StoreMoneyEdge: a number raised by every WELCOME, link going down and profile pick - what came on the link before it is
// another WELCOME's. StoreMoneyBaseReads: raised each time the ledger is taken anew (another world load, store or profile).
// StoreMoneyReady also answers 0 ("game-saving") from a save's request until it lands - no money moves while a save is made -
// and ("ledger-write") until a ledger taken from the loaded save is handed to the pp.money writer.
long StoreMoneyEdge();
long long StoreMoneyBaseReads();
bool StoreSendDlgSaid(const std::vector<char>& payload);   /* T-1516 design B: MAIN THREAD - an encoded DLG_SAID (CHANGE / CHANGE_IF) to the world server; false = the link is down */
bool StoreDlgSaidLinkUp();   /* T-1516 design B: MAIN THREAD - the world-server link is up (else the said table is not used: single-player behaviour) */
double StoreJoinShiftHours();         /* T-1516 review 2: MAIN THREAD - how far the join jump moved this game's clock in this world epoch (hours, + forward; 0 = not jumped) */
std::string StoreLoadedSaveWorld();   /* T-1516 review 2: MAIN THREAD - the world stamp of the keyed save of this world the load gate last let in ("" = none) */
double StoreSharedHoursNow();   /* T-1516 design B: MAIN THREAD - the world server's clock interpolated to now, < 0 = none yet */
int StoreCopySettingsOwed(void* platoon);   /* MAIN THREAD - 1 = the squad came to this game and its record's settings (its refill timer too) are still to be put on it */
int StoreClockIsWorlds();       /* MAIN THREAD - 1 = this game's clock is the world's now (coopclock::ClockIsWorlds): the world server's clock came on this link, the join jump landed in this world, the two agree */
bool StoreSendDlgLock(const std::vector<char>& payload);   /* T-1429 s14: MAIN THREAD - an encoded DLG_LOCK (SEED or CHANGE) to the world server; false = the link is down */
bool StoreSendWorldRel(const std::vector<char>& payload);   /* par24: MAIN THREAD - an encoded WORLD_REL (SEED or CHANGE) to the notebook; false = the link is down */
/* T-1383 (F1069): MAIN THREAD - the save's own faction standings (saverel.h) while this world is the one the creator's import with
   "bring relations" made: 1 = *table holds them (read once per world from the source save's quick.save), 0 = not that world,
   -1 = that world but the save could not be read (the walk offers today's values). *pairs: the table's size. */
int StoreCreatorSaveRelations(const std::map<std::string, coopwrel::Row>** table, long long* pairs);
bool StoreSendTownVer(const std::vector<char>& b);   /* MAIN THREAD - an encoded TOWN_VER WRITE to the world server; false = the link is down */
bool StoreTownVerLinkUp();                           /* MAIN THREAD - the world-server link is up and speaks this protocol */
bool StoreSendCamp(const std::vector<char>& b);      /* T-929, MAIN THREAD - an encoded CAMP message to the world server; false = the link is down */
bool StoreCampLinkUp();                              /* T-929, MAIN THREAD - the world-server link is up and speaks this protocol */
bool StoreSendTownBar(const std::vector<char>& payload);   /* refill1: MAIN THREAD - encoded TOWN_BAR rows to the notebook; false = the link is down */
bool StoreSendOwed(const std::vector<char>& payload);   /* T-581: MAIN THREAD - one encoded OWED up message (src/common/owedpop.h); false = the link is down */
bool StoreSendTownLoss(const std::vector<char>& payload);   /* MAIN THREAD - one encoded TOWN_LOSS up message (REFILLED, src/common/townrefill.h); false = the link is down */
long StoreSaveRequestSeq();   /* ANY THREAD - how many save requests the engine has accepted in this process (the save hook counts them) */
long StoreSaveInFlightSeq(long upTo);   /* MAIN THREAD - the highest request number, not above upTo (0 = no bound), among the saves still being watched to their finish (0 = none) */
bool StoreSendResearch(const std::vector<char>& payload);   /* loot2b: MAIN THREAD - an encoded RESEARCH_BOX (one lifted box) to the notebook */
bool StoreSendResearchTake(const std::vector<char>& payload);   /* loot2c: MAIN THREAD - an encoded RESEARCH_TAKE (one take row) to the notebook */
bool StoreSendUniqueState(const std::string& sid, int state, int playerInvolved);   /* E5 / decision 31(c): MAIN THREAD - a named character's state to the notebook */
int StoreRaidLentState(void* platoon, int* ended);   /* T-1356, ANY thread: 1 = the platoon is a lent raid copy here (*ended: its lend ended here), 0 = not lent - one lock, nothing allocated (store.cpp) */
std::string StoreRaidLentName(void* platoon);   /* T-1356 design H, MAIN THREAD: "id=<squad id> serial=<lend serial>" of a lent copy, for the keep-check hook's lines (store.cpp) */
unsigned long StoreMainThreadId();   /* review-p5j MEDIUM-2, ANY thread: the id the store captured at its first tick, or 0 while it is not yet known (which a caller must read as "not the main thread") */
int KillNamedIsUniquePod(void* c);   /* towns2: Character::isUnique 0x505ED0 under SEH (the killnamed lever's own call) - 1 unique, 0 ordinary, -1 fault; MAIN THREAD */
int StoreSleepersTakenSlot(void* platoon, void* faction, const std::string& wid);   /* T-1318 attempt 4: the sleeping squad's own records all given to one slot (that slot), -1 not, -2 unread, -3 given to more than one slot (store.cpp SleepersTakenSlotNow). MAIN THREAD */
int StoreSleepersHands(void* platoon, std::vector<std::string>* hands, std::vector<int>* dead = 0);   /* a4 fold 2 (re-check LOW-B): dead - each record's death, the same order (1 a corpse, 0 alive, -1 unread; coopown::GdcCharDeadOf) */   /* T-1318 a4 fold 1 (review HIGH-1): the sleeping squad's 0x24 records' hands ("" no hand) - 1 read (one or more records), 0 not. MAIN THREAD */
int StoreIsDeadPod(void* character);        /* par6 fold (review-par6 #3): Character::hasDied under SEH - 1 dead, 0 alive, -1 fault */
int StoreDeclareDeadPod(void* character);   /* review-p5j HIGH-2, MAIN THREAD: Character::declareDead 0x7A5660 under SEH - the platoonkill lever's own path, now shared with the world-state apply */
std::string StoreModsRefusal(long long* seq);   // settings5 S5, MAIN THREAD: the player-facing mods refusal ("" = none) and its change number
// T-247, MAIN THREAD: the last mods REFUSE's login note (coopstore kModsLogin*) and its change number - the JOIN AS ADMIN box's line
unsigned StoreModsRefusalLogin(long long* seq);
int StoreModsRefusalLoginWrong();   // T-247, MAIN THREAD: 1 = the last mods REFUSE says the login shown at the door was wrong (or locked out)
unsigned StoreModsRefusalLockWait(); // T-247 review fold (FIX 2), MAIN THREAD: the login lockout's wait (s) the last mods REFUSE named; 0 = not locked out
int StoreModsRefusalOrderOnly(coopmods::ModList* world);   // T-1375, MAIN THREAD: 1 = the last mods REFUSE was the same mods in another order; *world = the world's list it carried
unsigned StoreModsRefusalFlags();    // owner 1703, MAIN THREAD: the last mods REFUSE's flags (playermods kRefuseListed: JOIN AS ADMIN is offered)
int StoreModsRefusalLoginNotListed(); // owner 1703, MAIN THREAD: 1 = the last mods REFUSE says the admin password was right but this player is not on the admin list
// T-247 (owner 1692), MAIN THREAD: JOIN AS ADMIN's typed password, shown as the login part of the next door answer ("" = none, the
// remembered one as before). Memory only, never logged. Remembered for this world like a typed /login when the world server takes it
// (StoreJoinAdminAnswered, from admin.cpp's RESULT), wiped either way.
void SetJoinAdminPassword(const std::string& password);
void StoreJoinAdminAnswered(unsigned code);
// T-247 review fold (FIX 1), MAIN THREAD: the password is kept only for the world whose mods REFUSE it answers, and wiped at every end of
// that join attempt - the RESULT, a refused retry, the WELCOME's standing without a login, the title, another world's door.
void StoreJoinAdminEnded(const char* why);
// T-247, MAIN THREAD: the world's mod list as PLAYER_MODS last said it on this link (GAME OPTIONS' MODS tab); 0 = none said yet
int StoreWorldMods(int* haveList, coopmods::ModList* list, std::string* by, std::string* at, unsigned* flags, long long* seq);
// MAIN THREAD: the world's list as this game last heard it, in the form USE MY MODS sends (coopmods::ModsShownOf)
std::string StoreModsShown();
// T-247: the mod list this game's HELLO carried (its own mods)
const coopmods::ModList& StoreOwnMods();
// MAIN THREAD: the mods question was answered on HOST GAME for the world being started, so it is not asked again in this stay
void StoreModsAskedAtTitle();
int StoreWrongWorldRefusal(std::string* opened, std::string* theirs);   // T-201 N1 fold, MAIN THREAD: 1 = a WELCOME was refused as another world since the last leave
void StoreLeftAtTitle();                       // T-201 N1, MAIN THREAD: ConfigLeave - the refusal and the profile lobby belong to the link just closed
/* A WORLD LEFT (src/common/titleleave.h). StoreWorldLeftOff: MAIN THREAD, ConfigLeave - the store is off and the left world's index and
   deleted marks are put aside until a HOST or JOIN press leaves single player (StoreRoleLeftSingle). StoreTitleReturnTick: MAIN THREAD, the
   top of every frame - the leave a return to the title owes. The rest are ANY THREAD: StoreWorldLeft 1 = the store is off after a leave;
   StoreLeftRefuses 1 = nothing may be sent or queued for the world (the store is off, or this player is back at the title and the leave
   is not made yet); StoreLeftForTitle 1 = this game went back to the title since it started, from any world - HOST and JOIN wait for a restart;
   StoreAtReturnTitle 1 = this player stands at that title now, whatever the engine's own title pointer and frame count say, until a load, an
   import or a new game resets the world. */
void StoreWorldLeftOff(const char* why);
void StoreTitleReturnTick();
int  StoreWorldLeft();
int  StoreLeftRefuses();
int  StoreLeftForTitle();
int  StoreAtReturnTitle();
#ifdef SW_DEV_BUILD
std::string StoreTitleReturnAsk(const std::string& dropSid);   // TEST-ONLY `titlereturn [<sid>]`: drops that item when one is named, and asks for the reset below; its status line
void StoreTitleReturnLever();        // TEST-ONLY, the end of the main loop's frame: the reset asked for, made; then the title, made and updated
void StoreTitleLeverDown();          // TEST-ONLY, detour_resetGame: that title hidden and deleted
#endif
/* M11a S1 (store protocol 61; src/common/joinstage.h) - THE WORLD ROAD (every joining game). MAIN THREAD. */
bool StoreJoinViaWorld();                                  // role=client: every joining game takes the world road
int  StoreJoinGateVerdict();                               // coopjoin::JoinGate - 0 = a load may go ahead
int  StoreJoinGateRefuses(const char* where);              // the world road only: 1 = refused (said and counted), 0 = go ahead / the session road
int  StoreJoinGateAsk(const char* where, int holdKind, const std::string& name);   // as StoreJoinGateRefuses; 2 = refused for the operator alone and HELD (coopjoin::JoinHoldKind)
int  StoreJoinHoldPoll(int holdKind);                      // a held load of that kind: 0 = none (never held, or dropped), 1 = still held, 2 = start it now (the hold ends here)
int  StoreRosterInWorldSlots(std::vector<int>* slots);   // T-1576 (F2445), MAIN THREAD: every slot IN_WORLD on THIS link's PLAYERS roster (this game's own included); -1 = no roster on this link
int  StoreRosterListsSlotNow(int slot);   // T-1460, MAIN THREAD: 1 = THIS link's PLAYERS roster lists that slot (any stage), 0 = it does not, -1 = no roster on this link
int  StoreRosterSlotInWorld(int slot);   // M7a fold F1, MAIN THREAD: 1 = that slot is IN_WORLD on THIS link's PLAYERS roster, 0 = it is not, -1 = no roster on this link / no slot
int  StoreRosterNames(std::vector<std::string>* others);   // the other players on THIS link's PLAYERS roster; -1 = no roster on this link
int  StoreWorldPlayerCount();                              // MAIN THREAD: every player number the world server ever gave in this world (THIS link's PLAYERS roster); -1 = no roster on this link
int  StoreRosterOpOf(int slot);   // MAIN THREAD: that slot's op bits (coopjoin::kRosterOp*) on THIS link's PLAYERS roster; -1 = no roster on this link / not listed
int  StoreRosterNameOf(int slot, std::string* name);   // MAIN THREAD: the player name the last PLAYERS roster gives that slot; 1 = a name, 0 = listed without one or not listed, -1 = no roster yet
/* M11 C1 (T-197, to-do M11; src/common/presence.h): is another player in this world - the old game-to-game link up, OR this link's
   PLAYERS roster shows another slot IN_WORLD. The seven single-writer sites ask this instead of the old link alone. */
bool PlayersPresent();      // ANY THREAD (the old link: read live on the main thread, StorePresenceOldLinkTS's per-frame copy on any other - review-p5d CRASH-1; + the roster's copy below)
void StorePresenceTick();                // MAIN THREAD, every frame (WorldGenTick): copies the roster's answers for any thread; [PRESENCE] logged on a change
int  StoreRosterOtherInWorldTS();        // ANY THREAD: 1 = another slot IN_WORLD on this link's roster, 0 = none, -1 = no roster (as of the last tick)
int  StoreRosterLowestInWorldTS();       // ANY THREAD: the lowest IN_WORLD slot on this link's roster (this game's own included); -1 = none / no roster
int  StorePresenceOldLinkTS();           // ANY THREAD: the old game-to-game link was up at the last tick (the zones workers' copy)
void StorePresenceTieNote(int byRoster); // ANY THREAD: the area tie-break's no-table arm was decided by the roster (1) or by the session role (0)
/* M11 C2 (T-197, row M11; src/common/arrivals.h): WHICH OTHER PLAYER HAS JUST ENTERED THE WORLD. The old link coming up is the
   session peer's arrival; the roster's IN_WORLD for the same slot is the same arrival (merged, either order); any other slot reaching
   IN_WORLD while this game is in the world is a new one. Every function below: MAIN THREAD (off it, the record is not fed). */
enum ArrivalServeSite { kArrServeDoors = 0, kArrServeBuild = 1, kArrServeParity = 2, kArrServeInvNet = 3, kArrServeSettings = 4,
                        kArrServeOrphan = 5, kArrServeCrime = 6, kArrServeRelations = 7, kArrServeCount = 8 };
void StoreArrivalTick();                 // feeds the old link into the arrival record (StorePresenceTick, and every ask below)
long StorePeerEpoch();                   // the "generation changed" sites' key: moves once per arrival and once per old-link down (two games: as SessionLinkGen)
int  StoreArrivalsSince(int site, long* cursor, int* serveTo);   // arrivals since *cursor (moved to now); *serveTo: the one slot to address, -1 = everyone; counted per site
void StoreArrivalNoteServed(int site);   // a "generation changed" site re-sent (counted per site)
int  StorePeerHere(unsigned int peer);   // ONE PARTICULAR PLAYER: 1 = here - the session peer by the old link (as before), another by this link's roster
long StorePeerGen(unsigned int peer);    // that player's epoch - the session peer: SessionLinkGen(); another: its own arrival count (negative)
int  StorePeerByLink(unsigned int peer);  // 1 = that player is judged by the old link now (mparrive::PeerByLink); a raw link id always is
int  StorePeerHereAs(unsigned int peer, int byLink);   // StorePeerHere judged the way a hold chose when it was made (byLink: StorePeerByLink then)
long StorePeerGenAs(unsigned int peer, int byLink);    // StorePeerGen judged that way - one key per hold (mparrive::PeerGenIn)
int  StoreMeInWorldNow();            // 1 = this link's roster lists THIS game IN_WORLD (MAIN THREAD)
int  StoreOtherBeyondLinkInWorld();      // 1 = this link's roster shows another slot IN_WORLD that is not the old link's peer - with that link never up in this process, any other slot IN_WORLD (mparrive::OthersInWorldBeyondLink)
int  StorePlayerReachable(int slot);     // 1 = a send meant for that player (-1 = any other game) can go now: the session peer by the old link, another by the world-server road (mparrive::Reachable); session link up -> 1 for -1. Off the main thread: the old link's per-frame copy
int  StoreArrivalRoundTarget(int to, int owedOrActive);   // whom a round owed for an arrival goes to: `to`, or -1 = every game (mparrive::RoundTarget)
int StoreRefusedReason();                      // mp1, MAIN THREAD: why the notebook refuses this game (coopstore::StoreRefuseReason), -1 = not refused
std::string StoreModVersionRefusal();          // T-1578, MAIN THREAD: the mod-version sentence (owner 2099) while refusal 17 or a protocol refusal naming another version stands, else ""
int StoreRefusedWorldModVersion(unsigned* world);   // T-1578 fold 2, MAIN THREAD: 1 + the world's packed mod version when the standing refusal named it, else 0
void SetHostPassword(const std::string& password);       // MAIN THREAD: the password this game hosts with ("" = none) - memory only, never logged
bool HostPasswordBlank(const std::string& box);           // T-1255 (re-check #1): the PASSWORD box's text is no password once trimmed, as SetHostPassword takes it
int  StoreHostHasPassword();                             // MAIN THREAD: 1 = SetHostPassword's password is not empty (whether, never what)
void SetJoinPassword(const std::string& password);       // MAIN THREAD: the password for the current join ("" = none) - memory only, never logged; a password refusal's stop ends
int StoreWorldPwHas(const std::string& worldDir);   // MAIN THREAD, T-1255 D (owner 1515): the world in worldDir has a world password of its own - 1 (its line, or a saved lock that applies), 0 none, -1 not known (rules.txt or auth.txt could not be read); reads both files - once per pick, never per frame
bool StoreWriteWorldPassword(const std::string& worldDir, const std::string& worldName, bool writeWorld, const std::vector<std::pair<std::string, std::string> >& firstRows, bool keepTicked);   // MAIN THREAD, at HOST (T-1255 A, owner 1516 a: keepTicked = the KEEP RUNNING box at the press; ticked with an empty PASSWORD box the world keeps the world password it has, worldpw::HostWritesWorld): SetHostPassword's password after "world password =" (writeWorld) and, when that line is empty, a long random owner password after "owner password =" in the world's rules.txt (owner 1369 b / 1371); T-1202: firstRows = the host's GAME OPTIONS rows for a world's first start (rulesfile::FirstStartRows; empty = none), written in the same step
bool StoreLoginPasswordForLink(std::string* out);   // MAIN THREAD: the owner or admin password this game logs in with by itself on this link (the host's owner password from rules.txt, else the one remembered for this world at this link's place - owner 1380 / 1379); false = none. Never logged.
void StoreLoginPasswordRemember(const std::string& worldId, const std::string& password);   // MAIN THREAD: after a typed /login this world's server took as the owner or an admin, the password is remembered for that world at the place this link dialled (owner 1380). Never logged.
bool StoreLoginPasswordForget(const std::string& worldId);   // MAIN THREAD: a remembered login the world server answered as a wrong password is forgotten for this link's place and that world (never on the host's game); true = it is gone. Never logged.
int StoreDoorLoginSentThisLink();                  // MAIN THREAD: 1 = this link's door answer carried a login proof (the world server logs this game in at its admission when it is right)
bool StoreNewHostToken(std::string* hex);                // MAIN THREAD, before the world server starts: this hosting's new secret, as hex for its --host-token - never logged
bool StoreHostToken(unsigned char out[32]);              // MAIN THREAD: this hosting's secret (the Steam bridge shows it in each STEAM_ID); false = this game started no world server
// THE ADMIN ROAD (admin.cpp). StoreSendAdmin: one ADMIN_LOGIN / ADMIN_REQ up (false = the link is down or not welcomed). StoreLinkWorldId: the world id
// this link's WELCOME named ("" = none) - the admin proof is bound to it. MAIN THREAD.
bool StoreSendAdmin(unsigned type, const std::vector<char>& payload);
std::string StoreLinkWorldId();
std::string StoreWriteHeldNow();     // MAIN THREAD: a save of the running world is being made - what this game holds back is written now; the counts for the log line
bool StoreHeldAllUp();               // MAIN THREAD: every record of this player's written so far is with the world server
bool StoreSendHostRun(const std::vector<char>& payload);   // MAIN THREAD: one HOST_RUN up (src/common/hostrun.h); false = the link is down or not welcomed
bool StoreSendReportThread(const std::vector<char>& payload);   // MAIN THREAD: one REPORT_THREAD up (src/common/serverlog.h); false = the link is down or not welcomed
std::string StoreHeldWorldId();                                 // MAIN THREAD: the id of the multiplayer world this game holds, its link up or not ("" = single player, or none)
std::string StoreAccessTest(const std::string& args);    // TEST-ONLY `accesstest`: the hosting game writes its world's access.txt
std::string StoreNetThrottle(const std::string& word);   // T-1168 TEST-ONLY `netthrottle off|on`: this game's ENet links, and (hosting) netthrottle.request for its world server
std::string StoreReportPauseLever(const std::string& arg);   // T-1547 TEST-ONLY `reportpause <s> [nextload]`: no area report leaves this game for s seconds - from now, or (nextload, T3247) from its next loading mark, after the marked report leaves. MAIN THREAD
#ifdef SW_DEV_BUILD
int StoreLoadPauses(long long* loads);   // T-1522: 1 = this game's area loader paused the game in the load running now; *loads = such loads so far. MAIN THREAD
#endif
int StoreReportPauseMarkSend();   // T-1547: the loading mark's send (ZonesSendLoadingMark's result), then an armed TEST-ONLY reportpause starts. MAIN THREAD (LoadKeepPressed)
void StoreReportPauseStep();   // T-1547 TEST-ONLY: the reportpause end line once its time is up. MAIN THREAD, every frame
std::string StoreLoopStallLever(const std::string& arg);   // T-1547 TEST-ONLY `loopstall <s>`: (hosting) loopstall.request for its world server - its main loop sleeps s seconds once. MAIN THREAD
int  StoreMySlot();                                      // decision 32: my slot in the relay's order (-1 unknown)
bool StoreDirJoined();                                   // true = this game's records folder is a world this computer joins, not its own. MAIN THREAD
int  StoreSleepCagedHands(int sx, int sy, std::vector<unsigned int>* hands5, int* readArea, int* unreadArea, int* readOther, int* unreadOther, int* skippedOther);   // T-1616 (c), MAIN THREAD: the cages the sleeping squads' saved people sit in (five hand words each) and the squads read / not read in area (sx, sy) and in other areas loaded here, and those skipped in areas not loaded here; 0 walked, -1 not
int  StoreAreaLoadedVersion(const std::string& zoneId, unsigned long long* seq, int* writer, long long* at);   // T-1429 machine age (fold 1: and its writtenAt), MAIN THREAD: the loaded copy's version and writer slot (1 = a load seen)
void OwnGiveSaveArm(const std::string& why);             // T-1135, MAIN THREAD: a character was given or received - the save after character creation's road is armed (it starts as soon as the leave save is wanted)
void* StoreLookalikeEnsure(const std::string& copySid);  // T-1096 (owner 1234 e), MAIN THREAD: the look-alike record a copy id ('<original id>~i<slot>') names - found, or made from its original; 0 = none
void* StoreBackLookalike(const std::string& copySid, std::string* why, bool* made);  // T-1021, MAIN THREAD: a bring-back's race look-alike ('<template id>~r<f|m><race id>') found or made now and put on the world's look-alike list; 0 = none (*why)
void* StoreLookalikeAtBuild(const std::string& copySid); // T-1096, MAIN THREAD: the look-alike a squad member's build needs (worldstate.cpp detour_loadInstance) - found, or made now; 0 = none
void StoreLookalikeLeftOut(const char* copySid, void* activePlatoon);         // T-1096, ANY THREAD: a member of the build's group (its ActivePlatoon) on this look-alike was left out of its build (counted with its squad; its copy is made at the next tick)
void StoreLookalikeBuilt(const char* copySid);           // T-1096, ANY THREAD: a member on this look-alike was built - it is no longer left out
int  StoreLookalikeLeftCount();                          // T-1096, ANY THREAD: look-alike members left out and not built again, of any squad (the import's save hold counts only the imported squads' share)
void StoreApplyBlockToNewFaction(void* faction);         // MAIN THREAD: a faction made after this world's number block was applied (a stand-in) takes this game's block
/* B9 (design-e46-store 2.2, decision 44). ANY THREAD: how many milliseconds this game has been unable to
   see the notebook process. 0 while the link is up. The clock starts at the store's FIRST tick, so a game
   that never reaches the notebook at all still ages - "we have never had one" is an outage and not an
   exemption. Read by the writer ladder's R4 and by nothing else. */
long long StoreNotebookDownMs();
/* THE GRACE R4 REFUSES AFTER. One named constant so the user can move it after one run: past this, a game
   with no notebook stops writing boxes and shop stock and says so out loud, rather than guessing quietly. */
const long long kNoNotebookRefuseMs = 60000;
// P6j (verify-p6c HIGH-2), ANY thread: the last slot this game was ever given, which SURVIVES a link drop while
// StoreMySlot() does not. It exists for exactly one question - "is this row of the notebook's player-sector table
// my own echo?" - which a game with no current slot cannot otherwise answer, because the relay broadcasts every
// row to every game including its author. -1 = no slot has ever been assigned in this process.
int  StoreLastKnownSlot();
// T-1391 fix A2, MAIN THREAD: this game's own side - the slot it holds now, else the slot it last held in THIS world (ZoneOwnSideSlot); -1 not known
int  StoreOwnSideSlot();
// P6q (review-p6j MEDIUM-1), ANY thread: THE LINK GENERATION. A slot belongs to the numbering that issued it, and
// every link-up edge is a new numbering. (Since B13 / prof1 the notebook keys slots by PROFILE in slots.txt and never
// hands a slot to anybody else - the old "first-free index in HELLO order" reason is gone. A slot is still read only for
// the link whose WELCOME gave it: M4 fold L1/L2 - g_mySlot comes only from a matching WELCOME, and a uid is minted only
// under this link's WELCOME.)
// StoreLinkGen() counts those edges (it starts at 0 and the first connection makes it 1). StoreWelcomedThisLink()
// is 1 only once the WELCOME of the CURRENT generation has been processed, which is the first moment this game can
// recognise its own row in the notebook's player-sector table. Both are interlocked reads of a plain aligned long.
// P6x (review-p6q LOW-2): StoreWelcomedThisLink reads the WELCOME generation FIRST and the link generation second,
// which is what makes "a link-up edge landing between the two reads answers 0" true. The other order left both
// reads holding the old generation, so they agreed and the answer was 1 for a link whose WELCOME had not arrived.
int  StoreLinkGen();
int  StoreRecordListWhole();   /* T-1724, ANY thread: 1 = every record of the world server has reached this game on this link (UkListWhole) */
int  StoreWelcomedThisLink();
/* U2, MAIN THREAD ONLY: is the notebook link actually up RIGHT NOW?  StoreWelcomedThisLink() compares
   generations and can still answer 1 for a link that has since dropped (see the paragraph above), so the
   MULTIPLAYER panel's "connected" test is the AND of the two.  This dereferences g_link, which the main
   thread deletes in SetStoreServer - off-thread callers must read StoreRelayLinked() instead. */
bool StoreLinkIsUp();
/* The link to the world server is up and not refused, whether or not its WELCOME has come: a player with no profile picked
   waits in the profile lobby, which holds the WELCOME back until the pick. MAIN THREAD ONLY. */
bool StoreLinkConnected();
/* MAIN THREAD ONLY: the world-server link's state as coopstore::StoreSocketState (src/common/storelink.h) - down / connecting /
   up and welcomed / up and not welcomed / up and refused. config.cpp's title re-dial reads it. */
int  StoreLinkSockState();
/* MAIN THREAD ONLY: why the last dial of the world server could not look its address up (net::ITransport::LookupError), 0 = it could.
   Every dial sets it, a re-dial too: config.cpp ConfigTitleTick reads it right after a JOIN's first dial, and nothing else does. */
int  StoreDialLookupError();
/* MAIN THREAD ONLY, like StoreLinkSockState: 1 while the world-server link can still deliver a WELCOME (connecting, up
   mid-handshake, or welcomed), 0 when it is down, absent or refused (coopstore::StoreSockCouldArm). The load waits read it. */
int  StoreLinkCouldArm();
/* MAIN THREAD ONLY: one re-dial of the world-server link - the link closed (quietly), then, when dialAgain, dialled at addr:port.
   SetStoreServer alone keeps a non-null link to the same address, so a re-dial is always this pair. Used by StoreRedialTick in a
   world and by config.cpp's title re-dial. */
void RedialClearAndDial(const std::string& addr, unsigned short port, int dialAgain);
/* TEST-ONLY `worldaway <seconds 5-600>`, MAIN THREAD: this game's world-server link (up and welcomed, a world running) is closed
   here - the world server sees this player leave - and the re-dial is held for that long; then StoreRedialTick dials it again at
   once, as after any outage (this game's world stays loaded: its next WELCOME brings the tables, the rows owed and the records).
   Returns the status. */
std::string StoreWorldAwayLever(const std::string& args);
std::string StoreStampSkewLever(const std::string& arg);   /* T-1578 group D TEST-ONLY: `stampskew <+-seconds>` - the record stamps' clock skew (store.cpp StoreStampClock) */
#ifdef SW_DEV_BUILD
std::string StoreModVerClaimLever(const std::string& arg);   /* T-1578 T3473 TEST-ONLY (DEV build): `modverclaim <major.minor.patch> | off` - the mod version this game's HELLO names (store.cpp) */
#endif
int StoreRedialWanted();
bool StoreSendLeasePlan(const std::vector<char>& b);   /* T-1586: MAIN THREAD - this game's taker plan up (LEASE_PLAN); false = no welcomed link */
void StoreLeaseRead(int* mySlot, int* rosterKnown, std::vector<int>* inWorld);   /* T-1586 gap 1 fold: MAIN THREAD - the lease's slot and roster of this link */   /* T-1586 gap 1 (F2563): MAIN THREAD - 1 while a re-dial target is set (this game means to come back to the world server) */
/* TEST-ONLY, MAIN THREAD: "" when `worldaway <sec>` would close the link now, else the refusal it would give (its own checks) */
std::string StoreWorldAwayRefusal(long long sec);
/* loot2c part B, MAIN THREAD: one line on the game's own message system (ShowGameMessagePod). 1 shown, 0 declined, -1 raised. */
int StoreShowPlayerLine(const std::string& line);
/* T-556 MAIN THREAD: the game clock's day number (the clock's own int, as the money bar's day is counted); -1 when the clock does
   not read. */
int StoreGameDay();
/* U2 / W2b (decision 58), MAIN THREAD (it reads ConfigWorldKey): this game's world folder,
   %LOCALAPPDATA%\kenshi\save\coop-store\<world>, built by coopworld::WorldDir - the same construction
   SharedWastelandsServer.exe uses for its --world, so the plugin and the notebook name the same folder by construction
   (6a lesson 11). The panel passes the WORLD NAME, not this path; it names the folder in its log line. */
std::string StoreNotebookDir();
/* mp3, MAIN THREAD: the shared-world helper's TOP folder - storedir= when present, else <save root>\coop-store - with one
   folder per world inside it. The MULTIPLAYER panel's Host a game screen lists, makes and deletes worlds there. */
std::string StoreTopDir();
/* T-924 FOLD 3, MAIN THREAD: this game's own data folder for the world it is in (g_dirCanonical: the world's own folder for a world run
   on this computer, its joined folder for a world joined - one per world; made by the record index read, EnsureStoreDirs); "" before a
   world is set */
std::string StoreDataDir();
/* T-1020 re-check (LOW 2), MAIN THREAD: StoreDataDir() is final for this link - the notebook's WELCOME set it (StoreArmWorldIndex("storeLink")
   names the folder with the link's world id, then LoadIndex sets g_indexLoaded, never cleared; a later WELCOME does not move it). Before
   that it is this computer's same-name folder, which a joining game must not write into (nor make). */
bool StoreDataDirFinal();
/* every missing folder level of d made (EnsureDir) */
void StoreEnsureDir(const std::string& d);
/* T-1020: the folder that will hold `file`, every missing level made (coopdir::EnsureFileDir on the real disk). 0 = there;
   1 = could not be made, counted in *failed, log it now (first time for *said); 2 = could not be made, counted, already said.
   *bad = the level that could not be made. */
int StoreEnsureFileDir(const std::string& file, long long* failed, int* said, std::string* bad);
/* MAIN THREAD (the title panel): a deleted world's saves on this computer, deleted for good - every save folder in Kenshi's
   save root whose key file carries worldId whatever world name it carries, or names worldName with no id (saves from before world
   ids; swdel::WorldDeleteFind) and
   each records store named for those profiles in <data>\\players, by id and as named before ids. Called by DELETE WORLD before the
   world folder. The save folder this game plays from, its profile's records stores and any store open now stay (in use). Stops at
   the first folder Windows will not let go: 1, else 0; *summary = what was deleted, what stayed in use and where it stopped. */
/* T-1584 MAIN THREAD (the title panel): THE ONE-TIME BACKUP BEFORE AN UPDATE (src/common/updatebackup.h). StartHost: the HOST press on a
   world whose format.txt says 3 - the copy starts on its own worker thread (1); -1 = another backup has not been collected yet (HOST is
   refused, never rides on it). Poll, each title frame: 0 no job, 1 running (*line the
   start line), 2 just ended (*line the end line; the world is marked done whatever the outcome). */
int StoreUpdateBackupStartHost(const std::string& folder, const std::string& worldName, unsigned int found);   /* found: the world folder's format number, 0 = no format.txt */
int StoreUpdateBackupPoll(int* side, std::string* line);
int StoreUpdateBackupBusy(int* side);   /* 1 while the worker runs (*side its side, may be 0): HOST is refused and the panel's other actions wait */
int StoreUpdateBackupProgress(std::string* words, int* percent);   /* the progress panel's words (a line break, then the time left or nothing yet) and its bar; 0 = no panel now */
int StoreUpdateBackupPickHeld();   /* 1 while a profile pick held through the backup may still be sent: the admit clock does not count */
void StoreUpdateBackupForgetPick(const std::string& why);   /* the join failed or was cancelled: a held pick is never sent */
bool StoreUpdateBackupHoldPick(unsigned num);   /* ProfilePick: true = the pick waits while a backup runs (StoreUpdateBackupPoll sends it after) */
void StoreUpdateBackupLobby(const std::string& world, const std::string& worldId);   /* the one-time backup of this player's own stores and saves (a joiner's; a host's when the HOST press made none), judged at the lobby's first answer */
void StoreUpdateBackupMarkStore(const std::string& dir);   /* a records store this release opens is marked */
void StoreUpdateBackupAbandon(const std::string& why);   /* CANCEL: the running copy is abandoned at the next poll (a failed attempt, marked) */
int StoreUpdateBackupTakePickDropped();   /* 1 once after the poll dropped a held pick: the press fails at once (LoadFail) */
#ifdef SW_DEV_BUILD
std::string StoreUpdateBackupAgain(const std::string& worldName);   /* TEST-ONLY: format.txt back to 3 and the records stores' marks out */
std::string StoreUpdateBackupCheck(const std::string& folder);      /* TEST-ONLY: a backup's notes file re-checked row by row */
#endif
int StoreWorldDeleteLeftovers(const std::string& worldName, const std::string& worldId, const std::string& person, std::string* summary);   /* worldId = world.txt line 2 ("" = none: only saves and stores with no id go); person = this player's id as the world knows it (StoreWorldPlayerId, read before anything is deleted; "" = ConfigPlayerId()) */
/* MAIN THREAD: one folder deleted for good, never through the Recycle Bin. path must lie strictly inside root (both made full
   paths first, swdel::PathInside); a link or junction inside is removed, never followed; lastName = a file of the top folder deleted
   after everything else (0 = none); mark = 1: the being-deleted marker (swdel::kDeleteMarkFile) is written first and deleted last,
   so a delete that stops leaves a folder NEW WORLD and the next title-screen start finish. 1 = deleted, 0 = stopped or refused
   (*failPath / *failErr = where, and Windows' error - 0 when refused before anything was touched; what was deleted before a stop
   stays deleted), -1 = no such folder. The counts go to the log under tag. */
int StoreDeleteTree(const std::string& path, const std::string& root, const std::string& tag, const char* lastName, int mark, std::string* failPath, unsigned long* failErr);
/* MAIN THREAD: a deleted profile's save folder(s) and records store(s) in the world worldKey (id worldId), deleted for good -
   person = the id that world knows this player by, num = the profile's number. The folder this game plays from and a store this
   game has open stay (in use). Its line in the unfinished-deletes list (<data folder>\unfinished-deletes.txt) is written before
   anything is deleted and dropped once all of it is gone, so a delete that stops is finished at the next title-screen start.
   false = stopped at a folder Windows would not let go (said in the log). */
bool StoreProfileDeleteSave(const std::string& worldKey, const std::string& worldId, const std::string& person, unsigned num);
/* MAIN THREAD: does this folder carry the being-deleted marker - a world folder whose delete stopped? */
bool StoreWorldFolderUnfinished(const std::string& dir);
/* MAIN THREAD, the title pump, every frame (it does its work once, when the title screen is up): each world-store folder carrying
   the being-deleted marker and no world.txt is deleted (one that still holds world.txt is still listed and left for DELETE WORLD),
   and each profile delete in the unfinished-deletes list is run again. Log lines only. */
void StoreUnfinishedDeletesFinish();
/* MAIN THREAD, the title pump, every frame, a few milliseconds of work each until it is done (once per game start): the downloaded copy
   of each joined world not played for 30 days is deleted, when nothing in it is unsent and no running game has the world open; a second
   game's leftover copy by the same rules. Log lines only (joinedclean.h, joinedcleanfiles.h). */
void StoreJoinedCleanTick();
#ifdef SW_DEV_BUILD
std::string StoreJoinedCleanLever(const std::string& arg);   /* TEST-ONLY (DEV build): `joinedclean old <days> | fixtures` (store.cpp) */
#endif
/* MAIN THREAD: DELETE WORLD's world lock - <world store>\<folder>\ coopprof::kWorldLockFile, opened with no sharing and tried once.
   0 = held by a world server in another process, or not takeable (said in the log under name); else the lock, held until
   StoreWorldLockGive. */
void* StoreWorldLockTake(const std::string& folder, const std::string& name);
void  StoreWorldLockGive(void* lock);
/* T-201 PP6' (owner 178a): DELETE on HOST GAME -> CHANGE, the world not running - its profiles.txt edited here (coopprof::DeleteApply),
   then the profile's save and records store deleted for good (StoreProfileDeleteSave). MAIN THREAD. coopprof::kOk = deleted;
   *say = the PROFILES line, naming the profile by name. */
int  StoreProfileDeleteOffline(const std::string& folder, const std::string& worldKey, unsigned num, const std::string& name, std::string* say, int* box);   /* T-220: box 1 = the CAN'T DELETE box (say empty) */
/* MAIN THREAD: this player's id as the world in <worlds>\<folder> knows it - ConfigPlayerId() through that world's aliases.txt (itself when none). */
std::string StoreWorldPlayerId(const std::string& folder);
/* loot2c x prof1 merge, MAIN THREAD: the id the notebook knows THIS connection by - coopprof::SlotKey(person, picked profile)
   (profile 1 = the bare person id, n >= 2 = "<person>.<n>"; the notebook's g_peerId), or the person id while no profile is
   picked. A research take row must name it, or the notebook refuses the row (takesIdMismatch). */
std::string StorePlayerKey();
/* MAIN THREAD: this player's id as the linked world knows it - the WELCOME's player id when the world's aliases.txt maps this
   install's id to an older one (store protocol 91), else ConfigPlayerId(). The profile id, the profile save folder, StorePlayerKey
   and the per-player world files use it; the HELLO always sends ConfigPlayerId(). */
std::string MyPersonId();
/* W2b, MAIN THREAD: the folder name of the world whose record index this game has read, "" while none is read.
   A settings re-read naming another world is refused while this is set (config.cpp ConfigRearmFromFile). */
std::string StoreIndexWorld();
void StoreNoteWorldSwitchRefused();   /* W2b: counts that refusal - worldSwitchNeedsRestart on the store report */
// E36 / decision 40. The value is one of policy.h's kPolicy* and is written ONLY by store.cpp's MSG_OPTIONS
// handler; `unknown` means no notebook process has told us and is never silently read as `shared`.
int BasePolicyValue();
const char* BasePolicyName();
const char* BasePolicyNameOf(int v);
// E40 / decision 45, MAIN THREAD: record this player's own speed setting (0 = pause, or any pace up to
// coopclock::kClockSpeedMax - the buttons' 1, 2, 5 or a speed mod's) as a VOTE and send it
// to the notebook. It never sets this game's own speed - under decision 45 the only thing that does is the
// notebook's broadcast coming back, so a `speedvote 0` here is a request to pause the world (granted outright
// under `consensus`, and only from the host under `fixed`), not a local pause. false = NaN, negative or above
// kClockSpeedMax.
bool SpeedVoteCommand(float speed);
// T-927 TEST-ONLY lever, MAIN THREAD: `buildmode enter` runs the main bar's BUILD button's own handler (row MainBarBuildButton),
// `buildmode leave` the Esc key's build-mode cancel (row BuildModeCancel) - the engine's own roads to the two build-mode
// togglePause calls. Logs `[TIME] T-927 TEST-ONLY buildmode ..` with the engine's build-mode flag before / after. false = refused,
// faulted, or build mode did not change. Definition and the Read: store.cpp.
bool BuildModeCommand(const std::string& args);
#ifdef SW_DEV_BUILD
// T-1499 TEST-ONLY lever, DEV build, MAIN THREAD: `pausekey` - what the game's pause key does: the engine's userPause through its hooked
// entry with the key's own argument (pause byte == 0), as the player's press. "ok pausekey paused|unpaused" / "error pausekey <why>".
std::string PauseKeyCommand();
// T-1536 TEST-ONLY lever, DEV build, MAIN THREAD: `speedkey <x>` - what the game's speed keys do: the engine's setGameSpeed through its
// hooked entry with speed x and the key's sound flag, as the player's press. "ok speedkey <x>" / "error speedkey <why>".
std::string SpeedKeyCommand(float speed);
// TEST-ONLY lever, DEV build, MAIN THREAD: `pauseflag` - sets the engine's pause flag as a stray pause does: togglePause(world, true)
// through its hooked entry with no player press, printing the pause byte before and after. "ok pauseflag set|not-set" / "error pauseflag <why>".
std::string PauseFlagCommand();
#endif
// A test-only lever, MAIN THREAD: `gamespeed <x>` writes x straight into the engine's speed global as a speed mod
// does (no button, key or setter call); *was = the value before. 0 written, -1 no speed global, -2 faulted.
int GameSpeedTestWrite(float speed, float* was);
// The same lever's sweep form: the write repeated every everyMs from `from` to `to` by `step`. 0 started, -1 no speed global.
int GameSpeedTestSweep(float from, float to, float step, unsigned int everyMs);
// MAIN THREAD, from the clock tick: the sweep's next write, when it is due.
void GameSpeedSweepTick();
// T-1183 TEST-ONLY lever, MAIN THREAD: `timeskip <hours>` moves this game's clock forward through the join jump's write set
// (the engine's load-path clock restore 0x66D0C0); `timeskip show` reads only. Returns the status line; logs [TIME] T-1183
// timeskip lines with the clock before and after, the shared clock, and any refusal. Definition: store.cpp.
std::string TimeSkipTestCommand(const std::string& arg);
// E40 / decision 45, MAIN THREAD: "fixed", "consensus", "vote", "locked", "latest" (T-1499), or "unknown (no notebook clock yet)". The value is the
// mode byte carried in the notebook's CLOCK message, which the notebook derives from its own options.txt row -
// one authority for the rule, never two that can disagree.
const char* TimeModeName();
// MAIN THREAD: the same rule in GAME OPTIONS' words ("Admin only", "Slowest wins", "Everyone agrees", "Latest choice wins", "Normal speed only"); "" until
// a CLOCK has said it. The PLAYERS tab's GAME SPEED line.
std::string TimeModeWords();
// MAIN THREAD: ask the notebook process to store an option. The relay accepts it only from the game it calls
// the authority and broadcasts the stored map back to everyone; false here means only that it could not be
// SENT (no relay link), never that it was refused - a refusal is the relay's to log and to not broadcast.
bool StoreSendOption(const std::string& key, const std::string& value);
// settings2 S2, MAIN THREAD: several keys in one OPTIONS message (same contract: false = not sent).
bool StoreSendOptions(const std::vector<std::pair<std::string, std::string> >& kv);
bool StoreSendOptions(const std::vector<std::pair<std::string, std::string> >& kv, bool fill);   /* fill: a first hosting's settings, stored and not said */
// settings2 S2, MAIN THREAD: the notebook calls this game the world's authority on the current link.
bool StoreIsWorldAuthority();
int  StoreTearingDown();                                 // P6c (p5z MEDIUM-2), ANY thread: the engine is tearing the world down - nothing may be invented while it is. P6q (review-p6j LOW-1): an INTERLOCKED read, because the callers that matter are worker threads and a stale `false` here means "invent into a world the engine is freeing right now". P6x (review-p6q MEDIUM-2): the flag behind it is a DEPTH (raised in TeardownBroadcast, lowered in TeardownBroadcastLateFlags) and this answers depth > 0, so a nested teardown's lower cannot open the gate while an outer teardown is still freeing the world
/* ============ P7v (design-noworld-queue 6) - THREE CAUSES, THREE ANSWERS, ONE VERDICT ============
   StoreWorldSettled() was ONE BOOL carrying THREE causes, and review-p7p H-1 is what that cost: the arm has one
   answer (kBoxMine) and P7p gave it a second cause (a stale map during LIVE PLAY), which turned a stale
   SINGLE-writer state into a TWO-writer state about ten seconds after a relay wedge. One bool cannot carry three
   causes. ANY THREAD (an interlocked read of one cached long, refreshed once per StoreTick), read LIVE at each
   commitment.
     kPicLoading    - EngineWritesBlocked(), or a world is running and NO area map has arrived since THIS world's
                      load. ANSWER: MINE. Refusing here is review-p6z H-3 / review-p6o H-4 - a client whose whole
                      world loads with empty shops, because RootObjectFactory::createRandomSquad's initial
                      stocking runs inside this window.
     kPicNoNotebook - no session link, or no notebook link. ANSWER: the designed no-relay routing, untouched.
     kPicStale      - a world is running, both links are up, a map DID arrive for this world, and it is older
                      than kAreaMapStaleMs. ANSWER: FALL TO THE SAME SINGLE-WRITER ROUTING kPicNoNotebook uses -
                      not MINE and not REFUSE. Staleness is SYMMETRIC (the relay broadcasts to every peer from
                      one loop), so MINE means two writers on every box and shop, and REFUSE means NOBODY writes:
                      every box move reverted at every box on both machines, and a createRandomSquad during live
                      play stocked by nobody. net::SessionIsHost() is written once at StartHost/StartClient and
                      never again - exactly one game answers 1 and BOTH AGREE AT EVERY INSTANT - so the routing
                      has neither harm. That is review-p7p H-1's own repair shape, in its own words.
     kPicFresh      - otherwise. The holder rule, untouched.
   THE PRIMARY SIGNAL FOR "THE NOTEBOOK IS NOT ANSWERING" IS ENet'S OWN LINK DROP - an event, not the timer. The
   relay broadcasts an AREAMAP to every peer every second from inside the same accept loop as enet_host_service,
   so a relay that has stopped sending maps has also stopped servicing ENet and the peer drops inside ENet's own
   5-30 s window. kAreaMapStaleMs is sized at the TOP of that window precisely so the freshness never fires ahead
   of the event; its only job is the case the event cannot see - a relay that services its socket and stops
   broadcasting. P7p's 10 s fired BEFORE the drop in the common case, which is mechanically how it made live play
   worse. */
const int kPicLoading = 0, kPicNoNotebook = 1, kPicStale = 2, kPicFresh = 3;
int StoreAreaPictureVerdict();
/* ====== P7v (build/design-noworld-queue.md) - ONE ARRIVAL QUEUE, ONE MAY-I-WRITE QUESTION ======
   THE CLASS OF DEFECT THIS REPLACES, not the three bugs. P7f, P7h and P7p each added a second, unaware drop
   policy, and each made one arm answer two causes. So: every inbound thing that could touch engine memory - the
   notebook's records, gone-marks and unique states, the peer's records and gone-marks, every session message the
   welcome-only pump used to defer, and the two teardown ACTIONS (SessionLeave and OnPeerGone) - is appended to
   ONE FIFO arrival queue in one arrival order across both links and is never dispatched anywhere else. ONE
   predicate is asked at exactly one place, the drain, live, at the top of every entry. NOTHING is dropped to
   make room. Entries are removed by NO edge-driven walk: an edge bumps a generation and the drain discards stale
   entries lazily when it reaches them, and any gone-mark discarded on any path sets decision 30's permanent bit
   FIRST - so a delete can never be lost behind a surviving record whatever order the queue is in. */
/* THE ORIGIN of an entry. The two message-number spaces OVERLAP (net::MSG_DELETED_BITS is 36 and the store
   link's UNIQUE_STATE is 36), which is why type and origin are SEPARATE FIELDS and never one merged kind:
   P7p's kDeferRecordSession made one number mean two things. */
const int kOriginNotebook = 0, kOriginSession = 1, kOriginLocal = 2, kOriginRelay = 3;   /* M5a (T-197 piece 4): RELAY = a live game-to-game message another game sent THROUGH THE NOTEBOOK (LIVE, 53). It arrives on the notebook link, so it carries and is judged by that link's generation and its saturation stops polling that link; it is dispatched by the session layer's own handler, with the sender id 0x80000000 | the origin's slot (src/common/liveenvelope.h), never a transport peer id. Its own origin, so its bound, its back-pressure and its discards are counted apart. */
/* THE SCOPE, and it is stated per KIND, not per origin. A world-generation bump is the right key for live-world
   session traffic (it names a uid of an engine world instance that no longer exists) and the WRONG key for
   persistent records: under decision 32 the world is the notebook's, a local reload rebuilds the same world, and
   the queued index is exactly what should be applied to it. Dropping the notebook's opening push because the
   player loaded a save would discard the thing the load gate exists to wait for. */
const int kScopeSave = 0, kScopeWorld = 1;
/* LEVEL = superseded by the next one for the same subject, so it COLLAPSES IN PLACE at enqueue (keeping the
   EARLIER slot, so a level can never overtake an edge that preceded it) and the queue does not grow. EDGE = a
   state change with no periodic reconciliation anywhere in this build, so a lost edge is a permanent divergence
   (review-p7h H-3) and an edge is NEVER dropped to make room. THE DEFAULT IS EDGE. */
const int kClassEdge = 0, kClassLevel = 1;
/* The three ACTION kinds. They ride kOriginLocal, so they cannot collide with any message number. */
const int kActPeerGone = 1, kActSessionLeave = 2, kActResendHello = 3;
/* P7w (F599): the drain tells the session layer when it DISCARDS one of the three, because two of them
   carry state that outlives the entry - kActSessionLeave's latch holds the session poll loop shut and is
   cleared only inside SessionLeave. Declared here beside the kinds it takes. */
/* THE ONE PREDICATE FOR "AN ENGINE WRITE MUST NOT HAPPEN RIGHT NOW". ANY THREAD. Renamed from
   NoWorldForRecords because it now gates ACTIONS as well as records, and it gains the engine-teardown depth.
     !GameplayRunning()   F337's frame-counter test, the only honest "is there a world" this build has. P7v
                          lifts its one writer to the top of the frame (SoakRefreshRunning), so it is no longer
                          a frame stale for readers inside the session pump.
     g_loadDepth != 0     raised at the top of detour_resetGame, of detour_worldTeardown and (P7v) of THE WHOLE
                          of detour_loadGame, lowered in each one's __finally. A save loaded from a RUNNING
                          world leaves GameplayRunning() reading TRUE for the entire load.
     StoreTearingDown()   the engine-teardown DEPTH. At HEAD this term adds nothing - both callers of
                          TeardownBroadcast already hold the load depth across it - so it is a DEFENSIVE term
                          against a third caller and it is written down as such rather than claimed as a fix.
     back at the title    a multiplayer world was reset with no load asked for, and the leave (the top of the next frame) is not made yet.
   ONE PREDICATE, NEVER A COPY, AND THE ENUMERATION NOW NAMES THE ACTIONS (review-p7p M-7): the enqueue's
   deferred stamp, the drain (per entry), both no-world detectors, the clock/speed/weather applies, the picture
   verdict's loading term, and the two teardown ACTION kinds that used to run straight out of the welcome-only
   pump - review-p7h H-1's engine-touching path inside the window this header used to declare closed. */
bool EngineWritesBlocked();
/* T-546 step 5: a load's own-record restore (money, research, map, faction) is armed and has not run yet - the team's standing
   writes wait for it, so the save's record does not overwrite them. MAIN THREAD. */
bool StoreOwnRestorePending();
/* 1 = this load's money record is not laid yet (its restore has not run, or the record is held), so the purse may show the save's older
   balance; 0 = the purse is this player's present balance. MAIN THREAD. */
int StoreOwnMoneyHeld();
/* 1 = this world load's own pp.build rows were read and handed to the restore (own records on, the row record readable or absent); 0 =
   not (own records off, unreadable, refused, disarmed, an import). Meaningful once StoreOwnRestorePending() is false. MAIN THREAD. */
int StoreOwnBuildRowsRead();
/* T-546 step 6 (shared research; team.cpp, src/common/teamresearch.h). MAIN THREAD unless said.
   StoreResearchTakeOwnFinished: the techs (stringIDs) the Research::setResearched hook saw finished on this game since the last
   take - this game's own player's finishes - and how many were dropped past the list's cap.
   StoreResearchFinished: this game's finished techs (Research::save's "finished<i>") and its queue's length; false = unreadable (*why).
   StoreResearchLoadUnion: the techs of `team` this game lacks and knows, appended to its own record (every finished tech taken
   out of its queue, the rest of the queue kept) and loaded ONCE through Research::load (no toast); *added = how many; "" = done
   (also when nothing was missing), else why not.
   StoreResearchApply: one tech, by the road this game's queue allows at that moment (teamresearch.h ResearchApplyRoute; *route):
   the engine's setResearched (its "Research complete" toast and sound) - asOwn: through the hook, as this player's own finish
   (the TEST-ONLY lever, refused for a tech queued behind the front); else as a teammate's, which the hook does not report - or,
   for a teammate's tech queued behind the front, one Research::load (no toast). 1 = applied, 0 = not (*why), -1 = fault.
   A fault in either switches the research category OFF for the process (StoreResearchOff; logged once).
   StoreResearchQueue: this game's research queue now, front first (stringID, progress), and as text. StoreResearchQueueTech:
   TEST-ONLY - the engine's own Research::addToQueue (the research screen's "add"); "" = queued, else why not (*detail: the
   research level). StoreResearchNameOf: a tech's name in this game's data (the stringID when it has none). StoreResearchLevel:
   this game's research level now (Research+0x170, what the queue's "add" checks a tech's level against), -1 = unreadable.
   StoreResearchBenchLevel: the level this game's OWN research benches give - the highest level the engine passed to
   Research::setLevel since the world was loaded (its only caller is a player-faction bench's completion; the mod's own setLevel
   calls are not counted), -1 when the setLevel hook is not installed. StoreResearchRaiseLevel: this game's level raised to `level`
   through the engine's setLevel (raise only; not counted as a bench's); "" = done (*now = the level after), else why not. */
int StoreResearchLevel();
int StoreResearchBenchLevel();
std::string StoreResearchRaiseLevel(int level, int* now);
void StoreResearchTakeOwnFinished(std::vector<std::string>* out, long long* dropped);
bool StoreResearchFinished(std::vector<std::string>* sids, long long* queued, std::string* why);
std::string StoreResearchLoadUnion(const std::vector<std::string>& team, int* added, std::string* detail);
int StoreResearchApply(const std::string& sid, bool asOwn, std::string* name, std::string* why, int* route);
bool StoreResearchOff();
bool StoreResearchQueue(std::vector<std::pair<std::string, float> >* q, std::string* text, std::string* why);
std::string StoreResearchQueueTech(const std::string& sid, std::string* name, std::string* detail);
/* TEST-ONLY (`team research bookshort`): the next ASK this game answers as a bench's writer reads every asked bench as holding no Books -
   it answers 'short' and takes nothing; one ASK */
void StoreBookTestShortNext();
// T-1242 (src/common/bookshare.h): one RESEARCH_BOOK (an ASK from a teammate's game, its ANSWER, a GIVEBACK or DONE, an ACK), fromPeer =
// the sender; StoreBookTick: a hold's end by time or by a holder that left, the owed GIVEBACK / DONE sent again (a WELCOME, a holder back
// in the world). StoreBookTakeNeed: the engine's take 0x82DA30's need, lowered by the teammates' share while this game queues with their
// Books (items.cpp detour_researchConsume). StoreBookWorldTeardown: this world's hold and holder records go (TeardownBroadcast). MAIN THREAD.
void StoreBookNote(const char* p, size_t n, unsigned int fromPeer);
void StoreBookTick();
int StoreBookTakeNeed(void* data, int need);
void StoreBookWorldTeardown();
std::string StoreResearchNameOf(const std::string& sid);
/* T-928: research progress shared with teammates. StoreResearchTakeWork: this game's own steps per topic (teamwire.h WORK:
   the progress each Research::addProgress call added to the front entry) and each topic's latest level (the front's progress
   after the last call) the hook took since the last call.
   StoreResearchWorkApply: a teammate's WORK written into this game's front entry's progress, with no engine call, when `sid`
   is this game's front topic now: the larger of the progress plus the step and the level, never lower (teamwire.h
   WorkArriveVerdict / WorkTarget; *won = kWtStep / kWtLevel / kWtNone; *before / *after = the front's progress around the
   write, -1 = not read); kWaNoChange = nothing to write; off the main thread nothing is written (kWaOffMain); after a write
   the research window, when open, is redrawn as the engine does. MAIN THREAD.
   StoreResearchWorkInTeam: team.cpp says each frame whether the player is in a team with a world (the hook logs its calls only
   then). StoreResearchFront: this game's front topic ("" = an empty queue) and its progress; 1 = read, 0 = not. MAIN THREAD.
   StoreResearchWorkText: the hook's counters. */
void StoreResearchTakeWork(std::vector<swteam::WorkSum>* out);
int StoreResearchWorkApply(bool myTeam, const std::string& sid, float amount, float level, float* before, float* after, int* won);
void StoreResearchWorkInTeam(bool on);
int StoreResearchFront(std::string* sid, float* prog);
std::string StoreResearchWorkText();
/* TEST-ONLY (src/common/carrycheck.h; store.cpp): `carryread [<tag>] [full]` - read-only, this player's finished research, map
   knowledge and faction standings, each as a count and an exact sum on a [CARRY] line, so a read before RESET WORLD and one after
   it compare; `carryset research <techStringID|any> | map <townStringID|town name|any> [explored] | standing <faction>` - one
   change of each through the engine's own setter, made before the reset. The command status. MAIN THREAD. */
std::string CarryReadCommand(const std::string& args);
std::string CarrySetCommand(const std::string& args);
/* crime6 / crime10: this game's own absolute world hours - the double at clock+0xA0 the bounty map's times are measured
   against (crime9 answer 1) - -1 when unreadable. crime.cpp logs it and clamps every bounty time it writes to it.
   MAIN THREAD. */
double LocalWorldHours();
// save2 (user decision 2026-09-25): a test save through SaveManager::save (the Save menu's door, our detour included), isAutosave
// = 1. 1 accepted, 0 another save pending (retry), -1 unreadable, -3 refused by the profile-folder redirect (T-251 fold item 2:
// never retried). MAIN THREAD. The caller checks the name.
int StoreRequestTestSave(void* saveMgr, const std::string& name);
// T-1027 TEST-ONLY (`saveatload`, command_channel.cpp): JOIN_STAGE IN_WORLD sends of this process so far, and the player's awake
// squads read in now (PlayerSquadsReadNow: 0 = no faction list / a squad list unreadable). MAIN THREAD.
long long StoreJoinInWorldSentCount();
int StoreSaveAtLoadSquadsRead(int* awake, int* read, int* unreadable);
// Owner 204 TEST-ONLY (`handkey save|load`): the engine's own SaveManager::save("quicksave", 0) (F5) or load("quicksave") (F9)
// through the hooked entry - nothing else. 1 called (the engine's function ran), 2 refused by our hook's multiplayer rule (the
// engine's function not called), 3 save refused by the folder redirect (not called), -2 that hook is not installed (not called),
// -1 no SaveManager. MAIN THREAD.
int StoreHandKey(void* saveMgr, int load);
#ifdef SW_DEV_BUILD
// TEST-ONLY (DEV build, `handkey import <save folder>`): an import request posted from a running world, as Kenshi's import window posts it. 1 posted,
// 0 a request is pending, -1 no SaveManager, -2 the load hook is not installed, -3 the post did not take, -4 no such save. MAIN THREAD.
int StoreHandImport(void* saveMgr, const std::string& name);
#endif
// 1 = the save left the request pump, the SaveFileSystem copy finished and <slot>\quick.save exists; 2 = finished but no
// quick.save (failed); 0 running; -1 unreadable. -2 from StoreRequestTestSave = the save hook is not installed.
int StoreTestSaveDone(const void* saveMgr, const std::string& name, std::string* dirOut, unsigned long long notBeforeFt = 0);   /* mmo4 fold: notBeforeFt (a FILETIME, 0 = unchecked) - 3 = quick.save exists but is older than that (2 s slack) */
/* THE ARRIVAL QUEUE'S ONE ENTRY POINT. MAIN THREAD. `type` is the message number as it arrived (or an action
   kind), `origin` says which numbering it belongs to, `subject` is a LEVEL's key (a uid; 0 for edges) and
   `peer` is the sender's peer id for session entries. */
void InQueueEnqueue(int type, int origin, int scope, int cls, unsigned int subject, unsigned int peer, const std::vector<char>& payload);
/* THE ONE DRAIN. MAIN THREAD. Called twice a frame - from CommandChannelTick just below net::SessionTick and
   from StoreTick just below PumpLink - which is ONE function over ONE FIFO with ONE head cursor, and it
   preserves today's latency exactly: a message polled this frame is still applied this frame. */
void InQueueDrain();
/* MAIN THREAD, the first statement of each frame (CommandChannelTick): closes the last frame's copy-budget tally into the burst
   book (one [SPAWNPACE] line per burst) and starts the next; the frame's two drains share one budget (spawnpace.h). */
void SpawnPaceFrameStart();
/* the copy budget's counts, for the spawn REPORT line */
std::string SpawnPaceToken();
/* BACK-PRESSURE, MAIN THREAD: has this origin passed the high-water mark? The pump stops polling that origin's
   socket while it has (ENet then buffers, and reliable channels retransmit - which is precisely the pre-P7h
   behaviour that lost nothing), and both load gates stop waiting on a saturated queue, because the thing they
   are waiting for cannot be enqueued. */
int InQueueSaturated(int origin);
/* THE NOTEBOOK LINK'S GENERATION, ANY THREAD, bumped on the notebook link's UP and DOWN edges. Separate from
   StoreLinkGen(), which moves on the UP edge only and is what the WELCOME/AREAMAP slot comparisons key on: this
   one has to move on BOTH edges or an entry queued before a drop would survive it. */
long StoreNotebookLinkGen();
unsigned long long StoreGroundIdMint();   /* T-1533 D1, MAIN THREAD: a new ground item id from this game's granted block; 0 = none (no block on this link yet) */
int StoreGroundIdReady();                 /* T-1533 D1: 1 = an id can be minted now */
std::string StoreGroundIdReport();        /* T-1533 D1: the minter's counts for the REPORT line */
/* P7f (review-p6z C-1), RENAMED BY P7p (review-p7f M-1). MAIN THREAD: a record-class message ARRIVED with no
   world. It is booked ABOVE the refusals of the function it sits in, so it counts arrivals - a malformed
   UNIQUE_STATE at the title screen books it without touching anything. This number is a WINDOW REPORT, and a
   non-zero here is not by itself a defect. Exported so worldstate.cpp books the same one. */
void StoreNoteRecordArrivedNoWorld(const char* what);
/* P7p (review-p7f M-1) - THE ACCEPTANCE TOKEN, AND THE ONE THAT MUST READ 0. MAIN THREAD: booked immediately
   before the FIRST engine-touching call of an apply that is running with no world, which is review-p6z C-1's own
   shape. Exported for the same reason as the one above. */
void StoreNoteRecordEngineTouchNoWorld(const char* what);
/* P7v: StoreQueueSessionRecord / StoreQueueSessionGone are RETIRED. The classification table in net/session.cpp
   routes MSG_RECORD and MSG_RECORD_GONE into InQueueEnqueue before any handler runs, so net::OnRecord and
   net::OnRecordGone have ceased to be inbound entry points - their decode-and-apply bodies survive as the
   drain's replay, reached only through net::SessionDispatchQueued. M2: both are now deleted - the session link
   drops RECORD and RECORD_GONE at the poll, because the notebook alone carries them. */
/* ============ B12 (decision 52): THE OUTAGE QUEUE ============
   A write decision 44 refused because the notebook process is unreachable is WRITTEN DOWN instead of being
   lost, and re-issued at the next link-up. `family` is one of coopqueue::kQueueFamily* (box, door, zone);
   `recordKey` is the NOTEBOOK RECORD the entry's conflict is decided against - the box family's sector zone
   record, the zone family's own id, and for a door a key that resolves to no record at all, which is
   correct: a door has no notebook record, so nothing can have changed it and its entries always replay.
   `payload` is the family's own saved write. Returns 1 when the write waits for the world server - in the journal, or, when that is
   full, in a file of its own; a full journal refuses nothing.
   MAIN THREAD ONLY (it reads the record index and rewrites the journal file); an off-thread call is
   refused, counted and said, never served. */
int StoreQueueWrite(int family, const std::string& recordKey, const std::vector<char>& payload);
bool StoreSendGroundRecord(const std::string& id, float x, float y, float z, const std::vector<char>& bytes, long long* stampOut);   /* T-697 step 2, MAIN THREAD: the area holder's ground record as a RECORD at the area centre; false = no link (nothing queued) */
bool StoreSendPieceRecord(const std::string& id, float x, float y, float z, const std::vector<char>& bytes, long long* stampOut);   /* MAIN THREAD: a piece's record as a RECORD at the piece's position (the stamp sent, which RECORD_SEQ carries back); false = no link (nothing queued) */
bool StoreSendDoorRecord(const std::string& id, float x, float y, float z, const std::vector<char>& bytes, long long* stampOut);   /* MAIN THREAD: a world door's record (doors.cpp) as a RECORD at the door's position; false = no link (nothing queued) */
bool StoreSendBldgRecord(const std::string& id, float x, float y, float z, const std::vector<char>& bytes, long long* stampOut);   /* T-1333, MAIN THREAD: a town building's record (build.cpp) as a RECORD at its area's centre; false = no link */
bool StoreSendBldgGone(const std::string& id);   /* T-1333, MAIN THREAD: a building record's removal (RECORD_GONE) - a rebuilt town; false = not sent */

bool StoreSendRaidCampRecord(const std::string& id, const std::vector<char>& bytes, long long* stampOut);   /* T-1555, MAIN THREAD: a raid campaign record (towngen.cpp) as a RECORD at position 0,0,0 */
bool StoreSendRaidRollRecord(const std::string& id, const std::vector<char>& bytes, long long* stampOut);   /* T-1497 fix 2, MAIN THREAD: a raid roller record (towngen.cpp) as a RECORD at position 0,0,0 (no area); false = no link */
bool StoreSendTownPriceRecord(const std::string& id, float x, float y, float z, const std::vector<char>& bytes, long long* stampOut);   /* MAIN THREAD: a town's price record (items.cpp) as a RECORD at the town's position; false = not sent (no link) */
bool StoreSendSpotRecord(const std::string& id, float x, float y, float z, const std::vector<char>& bytes, long long* stampOut);   /* MAIN THREAD: an area's item spot record (items.cpp) as a RECORD at the spot's position; false = not sent (no link) */
bool StoreSendTownPopRecord(const std::string& id, float x, float y, float z, const std::vector<char>& bytes, long long* stampOut);   /* T-1590, MAIN THREAD: a town's population record (towngen.cpp) as a RECORD at the town's position; false = not sent (no link) */
bool StoreSendTownTimeRecord(const std::string& id, float x, float y, float z, const std::vector<char>& bytes, long long* stampOut);   /* T-4, MAIN THREAD: a town's clock record (towngen.cpp) as a RECORD at the town's position; false = no link */
bool StoreSendCampLaidRecord(const std::string& id, const std::vector<char>& bytes, long long* stampOut);   /* T-1429 design b, MAIN THREAD: an area's camp mark (camp.cpp) as a RECORD; false = no link */
unsigned long long StoreZoneContentBase(const std::string& zoneId);   /* T-1429 design b, MAIN THREAD: the stored copy's seq the area loaded here was made from (0 = not known) */
int AfLeaseHeldHere(int x, int y);   /* T-1429 design b, MAIN THREAD: 1 = this game holds area x.y's creation lease (its LEASE write is queued) */
bool StoreSendCageRecord(const std::string& id, float x, float y, float z, const std::vector<char>& bytes, long long* stampOut);   /* T-860, MAIN THREAD: a cage's lock record (spawn.cpp) as a RECORD at its area's centre; false = no link */
bool StoreSendDoorGone(const std::string& id);   /* MAIN THREAD: a door record's removal (RECORD_GONE) - a ruined building's doors; false = not a door record id, or not sent */
bool StoreSendBoxStale(const std::string& id, unsigned int base, unsigned int why);   /* MAIN THREAD: BOX_STALE (109) - this game, the box's writer, could not write it as it stands; false = not sent */
bool StoreSendGroundGone(const std::string& id, const coopgrec::GroundGone& g);   /* MAIN THREAD: GROUND_GONE (114, protocol 218) - a gone row this game noted, to the world server at once; false = not sent */
bool StoreSendBoxAsk(const std::vector<std::string>& ids);   /* MAIN THREAD: BOX_ASK (81) for the boxes whose writes the link lost; false = not sent */

bool StoreSendBoxRecord(const std::string& id, float x, float y, float z, const std::vector<char>& bytes, long long* stampOut = 0);   /* T-823, MAIN THREAD: a box writer's record as a RECORD at the box's position; false = no link (nothing queued); *stampOut = the stamp the world server's RECORD_SEQ echo carries back */
bool StoreSendBoxGone(const std::string& id);   /* MAIN THREAD: a box record's removal (RECORD_GONE); false = not a box record id, or not sent now (re-sent at the relink) */
/* The two per-family replays, defined in items.cpp and doors.cpp beside the live writes they re-issue
   (the journal's drain in store.cpp calls them; it does not carry a second copy of either write - lesson
   11). Each returns 1 when the entry is finished with and 0 when the send could not go out, which leaves
   the entry in the journal to re-arm at the next link-up. */
int ItQueueReplayBox(const std::vector<char>& payload);
int DoorsQueueReplay(const std::vector<char>& payload);

bool StoreRelayLinked();                                 // the relay link is up   // decision 30: a faction's bitmap arrived (OR-merged)                           // decision 28: the host's "world listed" marker arrived   // P4e: a gone mark arrived
/* the game in `slot` answered NOT-LIVE for a person whose copy here stood in the context platoon of squad `worldId` (net/session.cpp's
   roster withdrawal): noted, so the context removal re-creates the squad from its record when that platoon is destroyed (CtxDropTick). MAIN THREAD */
void StoreNoteRunnerWithdrew(const std::string& worldId, int slot);
/* squad `worldId`'s context platoon was destroyed here after a NOT-LIVE withdrawal emptied it (spawn.cpp RetireContextPlatoonAfterWithdraw):
   re-created asleep from its record when the note and the record allow it (store.cpp CtxRecreateAfterRunnerRestart). MAIN THREAD */
void StoreRecreateAfterRunnerWithdrew(const std::string& worldId);
/* a new context platoon was made for squad `worldId` (spawn.cpp): its NOT-LIVE note, if any, is forgotten. MAIN THREAD */
void StoreForgetRunnerWithdrew(const std::string& worldId);
int StoreRecreateSleepingFromRecord(const std::string& worldId, int runnerRestart);   // F492: after a peer drop (runnerRestart 0) or a runner's restart (1), the last sleep record becomes the sleeping copy again                              // section 13: engine-unload this save's own awake copy (no record)
// A record from the peer (net): stored, and applied to a local sleeping squad of that id.
void ApplyRemoteRecord(const std::string& worldId, const std::string& squadSid, const std::string& factionName,
                       float x, float y, float z, long long writtenAt, int owner, const std::vector<char>& bytes, unsigned recFlags = 0);   /* recFlags: the RECORD's flags byte (factionkey.h) */
/* tickwait (coop.cpp): the AI-worker wait's counters, printed on the [SAVE] hb[ line */
std::string TickWaitToken();
/* PROBE P113 (T-341): the p113squad lever (store.cpp, end of file) and its 1 Hz tick */
std::string P113SquadLever(const std::string& args);
/* T-1429 s10 TEST lever, read-only: squadset [<radius>] - the bound squads near the player and their six settings ([SQSET] lines) */
std::string StoreSquadSetLever(const std::string& args);
void P113LeverTick();
}

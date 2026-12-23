// worldstate.h - E5 / decision 31(c): the unique-NPC state map is the whole of "what has happened in this world"
// in 1.0.65 (docs/persistence-service.md 24; engine facts in .modding/03-systems/world-states.md).
//
// This game watches the engine's own writers of that map, queues every change it makes itself to the main thread,
// and sends it to the notebook process as UNIQUE_STATE. A state arriving from the notebook is written back through
// the engine's own setter, behind a re-entrancy flag so the write does not bounce straight out again.
//
// ---- THE RULES (E20, amended by E27; the long form and the engine facts are in worldstate.cpp's header) ----
// A named character can be loaded on BOTH games at once, so every rule here turns on ONE question, asked on the
// main thread: which of FOUR things is the character carrying this record?
//
//   OURS      - we own the uid. We are the only game allowed to PUBLISH its state. A received DEAD kills it
//               through the engine's own death call; a received alive/imprisoned is refused and RE-ASSERTED.
//   A TWIN    - this save's OWN character, registered under the peer's uid by AdoptExistingTwin because both
//               players run the same save (spawn.h IsTwinUid). It is NOT a copy somebody else built: it is the
//               SAME INDIVIDUAL. It never publishes (the owner speaks for it), but a received DEAD DOES kill it,
//               because the owner's death of that individual is the truth about that individual.
//   A GHOST   - a body the spawn factory built here for the peer's character. It never publishes and a received
//               DEAD NEVER kills it: the owner's own character stream does not carry death to it, so a kill here
//               would put a corpse on this game the owner never made. Its table entry is written; its body is not.
//   NOTHING   - no loaded character carries the record (a squad unload, a respawn clear). Nobody is left to ask,
//               so the shadow's last-known-owner flag decides, and "never established" means do not publish.
//
// E27 amends three things. A RE-ASSERT IS DAMPED: never the state this game last sent for that id, and at most one
// per id per 5 s - the hand-off deliberately leaves both games owning one uid for a round trip, and without a
// damper the two re-assert reflexes answer each other at link speed. THE OWNED-HERE FLAG IS CLEARED when this game
// releases ownership (WorldStateOnOwnershipReleased above). AN APPLY REFRESHES THAT FLAG from the classification -
// ours 1, twin or ghost 0, nothing loaded unchanged - including the apply whose state already matches, which is
// the commonest one once two games have converged and previously established nothing at all.
#pragma once
#include <string>
#include <vector>
#include <utility>
namespace coop {
void InstallWorldState();     // preload, main thread: the FIVE hooks (declareDead, uniqueStateUpdate, the squad-unload writer, the shared setter, and the respawn clear)
void WorldStateTick();        // MAIN THREAD, every frame: drains the detours' ring, reads the state map (E19: the only reader) and sends what changed
int WsTemplateIsUnique(void* gd);        // MAIN THREAD: 1 = the character template is flagged "unique", 0 = not or no such field (its bool-field table walked, nothing inserted), -1 = the read faulted
int WsUniqueSlotPod(void* gd);           // MAIN THREAD: 1 = this game's unique-state entry for the template holds it (+8: the game's own 0x591720 refuses to make it); 0 = no entry or an empty slot; -1 = fault
void* WsTemplateBySid(const char* sid);  // MAIN THREAD: the record with that stringID in the base game-data container, 0 if none
int WsUniqueMarkMade(void* gd);          // TEST-ONLY squadtest, MAIN THREAD: the 'already made' slot written as the engine's character maker writes it; 1 written, 2 already held, 0 no map / address, -1 fault
void* WsLoadedBodyOf(void* gd, int* dead);   // TEST-ONLY squadtest, MAIN THREAD: a loaded body of that template (0 none); *dead 1 dead, 0 alive, -1 unreadable
void WorldStateImportLoad(int on);   // T-1096, MAIN THREAD (store.cpp): 1 from a single-player import's post to its first save's arm; 0 otherwise
int WorldStateImportLoading();       // T-1096 (owner 1234 e), ANY THREAD: 1 while that window is open - store.cpp's look-alike pass makes the import's named characters copies
// T-1383 (F1049), MAIN THREAD: the engine's named-character table walked (read only) - *dead = (text id, player involved) of every
// state-0 row; counts = entries read, dead, alive, imprisoned, other, no text id; *tableCount = the table's own count. Returns the
// entries read, or -1 (no address, or a table this walk does not understand: nothing is used).
int WorldStateDeadWalk(std::vector<std::pair<std::string, int> >* dead, long long counts[6], long long* tableCount);
long long WorldStateGeneration();   // MAIN THREAD: grows by one whenever a named character's state changes on this game (seen in the drain, or applied from the world); towns2 reads it
void WorldStateWorldTeardown();   // MAIN THREAD, from the store's teardown broadcast: the shadow, the register and the ring all name the world being destroyed
void ApplyRemoteUniqueState(const std::string& sid, int state, int playerInvolved, unsigned int back);   // MAIN THREAD: a state from the notebook; back = how many times the world server says that character was brought back
// T-1498 (H-T1498-townrulers, F2215 A) - THE WORLD'S VALUE per named character (src/common/uniqslot.h WorldValueNote): received
// states, this game's sends the link took (dead stays dead, as the world server stores them) and the world creator's WORLD_START
// dead list; never written into the engine's table. MAIN THREAD ONLY (off it: false / -1, counted).
bool WsWorldValue(const char* sid, int* state, int* playerInvolved);   // true = the world has a row (*state 0 dead / 1 alive / 2 imprisoned); false = no row = ALIVE, not involved
bool WsWorldValueRow(const char* sid, int* state, int* provisional);   // T-1557 fold R2: as WsWorldValue, with the row's provisional flag (1 = a WORLD_START row not confirmed yet)
bool WsWorldValuesIn();                                                // true once this world's record download is applied (StoreSnapshotApplied)
void WsWorldNoteWorldStart(const std::string& sid, int playerInvolved); // store.cpp: one dead row of the WORLD_START the link took (an id already held is left as it is)
int WsRecordSid(void* gd, char* out, int cap);                         // a named character's record -> its string id (1 = read)
int WsOwnStateOf(void* gd);                                            // THIS game's table for that record (0/1/2; -1 unread) - for the log only
// T-1498 CLASS FIX (F2223 design A) - THE WORLD'S VALUES AS AN ANY-THREAD SNAPSHOT, keyed by the engine's record pointer: rebuilt on
// the main thread (WorldStateTick) whenever the world's values change or the download flag turns, read under the sets' lock. The
// lookup allocates nothing and may be called on ANY thread (the engine's squad spawner runs isTrue on a worker).
int WsWorldSnapIn();                                          // ANY THREAD: 1 = the snapshot was built after this world's record download was applied
int WsWorldSnapGet(void* gd, int* state, int* playerInvolved); // ANY THREAD: 1 = a world row (*state 0/1/2), 0 = no row, -1 = no snapshot (before the download)
int WsRaidCaller(const void* ret);                            // ANY THREAD: cooptv::kTvCallRaidStart / kTvCallRaidFinder / kTvCallOther for an engine return address
std::string WsWorldSnapReport();                              // MAIN THREAD: " wsSnap[...]" for the worldstate detail line (built in WorldStateDetail)

// T-556 (owner 493) - MAIN THREAD: this game has just brought a named character back (resurrect.cpp, right after the new
// character exists and the TAKE went to the world server). The map entry, which reads DEAD, is written ALIVE at once the way the
// engine's own periodic update writes ALIVE into an existing entry, and until the world server confirms the bring-back (its
// UNIQUE_STATE with back > 0) a DEAD it sends for that id does not kill the character here. Returns a line for the log.
std::string WorldStateBroughtBack(const std::string& sid);

// E27 / review-p5q HIGH-3 - MAIN THREAD: this game has just given a character's ownership away (handoff.cpp's ACK
// path, immediately after net::ReleaseLocalOwner). The shadow's "we owned this record" flag is the ONLY thing the
// send gate has left to go on once the character is no longer loaded here, and nothing else can put it back to 0
// in time: after the hand-off the character is still loaded here as a puppet, so only a later rung entry that
// reaches the drain before the engine unloads the squad would demote it - a race the hand-off exists BECAUSE we
// are losing. Losing it meant publishing for a character the peer now owns. `character` is the Character*; the
// shadow row is found by its game-data record (Character+0x40), which is what the state map is keyed by. A
// character with no shadow row, or one that never claimed ownership, is a no-op.
// E32 (verify-p5u MEDIUM-1): BY UID FIRST. `character` is FindSpawned's answer, and FindSpawned returns 0 for a
// RETIRED row - which is the state of every squad the engine's unload countdown is already running on, i.e. exactly
// the squads a hand-off is about. The clear then did nothing and the flag stayed set. The uid is carried by the ACK
// itself, so it is passed straight in and the row is found through the record this game last saw that uid carrying;
// the Character* stays as the fallback for a uid nothing has been recorded for.
void WorldStateOnOwnershipReleased(unsigned int uid, const void* character);
// E32 (verify-p5t MEDIUM-4): the set of ids the NOTEBOOK has named is not world state and does not go at a world
// teardown - but it does go when the notebook link drops, because the next notebook may be a different one with a
// different key list, and the first-sight rule reads that list to decide whether a record is news.
void WorldStateNotebookReset();
// TEST-ONLY (`uniqueforce <sid> dead|alive|show`) - MAIN THREAD: this game's own table entry for that named character is
// written DEAD or ALIVE the way the apply writes it and the shadow learns it, so nothing is sent; show reads the entry, the
// slot, the template's unique flag and the two sets (dead, and alive in another game). Returns the status line.
std::string WorldStateForceLocal(const std::string& sid, const std::string& what);
std::string WorldStateReport();   // "sent,recv,applied,unknownSid,unchanged" - THE DRAIN'S SENDS ONLY (E27 gave the apply's re-assert its own counters): the wire total for unique states is sent + reassertSent, and a pre-E27 run's `sent` is not comparable with a later one's   // the [STORE] REPORT token
std::string WorldStateDetail();   // the writer/ring detail that follows it
}

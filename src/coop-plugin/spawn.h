// spawn.h - M1: create a character from a template, locally and across the link.
#pragma once

#include <string>
#include <vector>   /* T-1096 part 2: SquadIdsHere */
#include "../common/statewire.h"   // POSE (read-poses): coopstate::PoseWire
namespace fightdetail { struct Melee; }   /* T-1481: common/fightdetail.h - the fight detail phase's melee counters */

// F316: SafeReadPosition returns a position by pointer, so the type must be complete here. It is a
// header-only value type, so this costs nothing that the .cpp files were not already paying.
#include <ogre/OgreVector3.h>

// Global scope: the engine's Character, not a coop:: one. Declaring it inside the
// namespace would mint a distinct coop::Character that shadows the real type.
class Character;
class ActivePlatoon;   // T-556: CreateOwnInSquad

namespace coop {

// Spawn a character from a game-data template near the captured target.
// If a network session is UP, also replicates the spawn to the peer so both
// instances create the same character, at the same world position, with the same uid.
// uid == 0 means "allocate a new one" (the local/originating case).
// lever1 TEST-ONLY: the character is marked as made by the spawn lever (items.cpp LeverMarkMade, levermade.h); a non-empty label
// (`spawn .. as <label>`, checked by the caller) also becomes its name, which its SPAWN's NAME carries to the other game.
bool SpawnTemplate(const std::string& templateName, float dx, float dz,
                   unsigned int uid, bool replicate, const std::string& label = std::string());

// P11 (test-only lever capturetest): the `spawn` road (AllocateUid / CreateAt / SetLocalOwner / SendSpawn / WatchLocalRoll,
// as SpawnTemplate with replicate) anchored on a registered character (own or copy) instead of the captured reference, in
// `factionName` (empty = the reference's, as `spawn`), the new uid handed back. CreateAt still needs `watchplayer`.
bool SpawnTemplateNear(const std::string& templateName, unsigned int anchorUid, float dx, float dz,
                       const std::string& factionName, bool keepContainer, unsigned int* uidOut);
// squadtest (TEST-ONLY): SpawnTemplateNear's creation without its SPAWN - the record templateSid (else the shown name) is made,
// registered under a uid minted here and owned by this game, and no other game is told yet; the caller changes it first
// (squadtest hires it) and then announces it with SpawnAnnounceOwn. A uid needs the world-server link. MAIN THREAD.
bool SpawnOwnLocalNear(const std::string& templateName, const std::string& templateSid, unsigned int anchorUid, float dx, float dz,
                       const std::string& factionName, unsigned int* uidOut, ::Character** charOut);
// squadtest (TEST-ONLY) on a game with no uids (single player): the record templateSid made by RootObjectFactory::create near
// anchor in factionName - no uid, no row in the spawn index, announced to nobody. 0 when refused (an [LIFE] line says why).
// MAIN THREAD.
::Character* SpawnPlainNear(const std::string& templateSid, const std::string& templateName, ::Character* anchor, float dx, float dz,
                            const std::string& factionName);
// One own character announced to the other games as it stands now: CONTEXT, then SPAWN with its current faction (the wire name
// a sent SPAWN uses), then its look and kit once its roll has settled. False when it is not this game's, is not readable, or the
// SPAWN could not be sent. MAIN THREAD.
bool SpawnAnnounceOwn(unsigned int uid);
// squadtest (TEST-ONLY): the CHARACTER record with that stringID, its shown name in *name; 0 if none. MAIN THREAD.
void* SpawnCharacterRecord(const std::string& sid, std::string* name);
// squadtest (TEST-ONLY) `first`: the watched player character when it is a living member of this game's player faction, else
// the first living one in the engine's active-character list; 0 if none. Needs no uid. MAIN THREAD.
::Character* SpawnFirstPlayerCharacter();
// T-556: a new character of this player's own faction (LocalPlayerFaction, passed to the creation core explicitly) made at
// `pos` into `squad`, owned here, NOT announced (the caller sends CONTEXT + SPAWN). MAIN THREAD.
bool CreateOwnInSquad(const std::string& templateName, const std::string& templateSid, const Ogre::Vector3& pos, ActivePlatoon* squad, float age, unsigned int* uidOut);
// T-556: a character's current name, cut as MSG_NAME cuts it (false = unreadable / empty); and the engine's setName on a
// character this game drives (its rename is sent like any other). MAIN THREAD.
bool NameOf(const void* c, std::string* out);
bool NameSetOwn(::Character* c, const std::string& name);
// T-1153 TEST-ONLY levers: the first character of the player's selection (0 = none / no world / a fault), and `renametest <name> [uid]`
// - the loaded character <uid> or, with none, that character, when it is this game's own, renamed through NameSetOwn ("ok renametest uid=.. name=.. was=.." or "error ..."). MAIN THREAD.
void* FirstSelectedCharacter();
// T-1135: the characters of the player's selection (the same read), up to cap, into out; -1 = no world or a read faulted. MAIN THREAD.
int SelectedCharacters(void** out, int cap);
// The cage (pole, torture seat) a character is in, from its own furniture hand; 0 = in none, or unreadable. MAIN THREAD, reads only.
void* CageHolding(void* character);
std::string RenameTestCommand(const std::string& arg);
// P11: what `tasks <uid>` prints, handed back - the adopted goal and hasPendingOrders (-1 = unreadable). False = not readable here.
bool TaskGoalOf(unsigned int uid, std::string* goal, int* hasPendingOrders);
// T-608 fold: the same read from a character pointer - any loaded character, in the spawn index or not (a town NPC). MAIN THREAD.
bool TaskGoalOfChar(::Character* c, std::string* goal, int* hasPendingOrders);
/* T-1623 (src/common/reportlog.h CarryLetGoTail): a carried body about to be put down (handoff.cpp detour_lhDropped, before the
   engine's call; `ret` its caller) - its carrier here, the carrier's running task's class and the caller are noted for the "own let
   go" line. ANY THREAD: guarded reads, no lock, no allocation. */
void CarryDropMemoNote(void* body, const void* ret);

// Apply an inbound SPAWN message (payload decoded by the session layer).
// F115: faction and container mode arrive WITH the message. They used to be read from this
// instance's own `spawnfaction`/`spawncontainer` state, which the sender never set, so the
// two copies were different characters despite sharing a uid, template and position.
// P1: `age` (0..1, already clamped by the decoder) is the owner's CharacterAnimal +0x700 and goes into
// the factory's create() in place of the 0.0 every copy had, so a copied animal is its owner's size.
bool ApplyRemoteSpawn(unsigned int uid, const std::string& templateName, const std::string& templateSid,   /* T-922: "" = none */
                      float x, float y, float z,
                      const std::string& factionName, bool keepContainer, float age,
                      const unsigned int* stats44 = 0);   // S1: the owner's 44 stat values, 0 = none carried

// Look up a locally-created object by uid. Returns 0 if this instance has no counterpart
// for that uid - which is a legitimate state, not an error (F079: pre-session spawns are
// never backfilled, so the peer may hold uids we have never seen).
// P033 / M7 - register a character the ENGINE created (world population) as one we own.
// Returns a fresh uid, or 0 if unreadable or already registered. See the note at the definition
// for why "already registered" returns 0 rather than the existing uid.
// `tablesFull` (optional, out) distinguishes the two reasons this returns 0, which need OPPOSITE
// responses: "already ours / restored from retirement" means skip this character, while "the uid
// tables are full" means the registration was refused (mirror1 fold, review-mirror1 #3: skipped and
// retried on a later tick - it never stops the sweep, rows are released since mirror1). Conflating them let one region stream-out shut
// world replication off for a session with a false reason.
// `noUid` (optional, out): M4 (owner 203) - true when no uid could be minted (no notebook slot yet, or the counter is
// spent; counted in AllocateUid). Nothing was registered; the caller retries on a later tick.
unsigned int AdoptExisting(::Character* c, bool* tablesFull = 0, bool* noUid = 0);
void UidKeepListedUnderOther(int n);            /* store.cpp UkPut: n listed handles alive here under another uid */
enum { kUidRoadTaken = 1, kUidRoadAdopted = 2, kUidRoadMinted = 3, kUidRoadOwn = 4 };   /* T-1552: how a uid came to be this game's (spawn.cpp g_uidRoad) */
void UidRoadTaken(unsigned int uid);            /* net/session.cpp TakeLocalOwner: uid taken over from another game - its road noted */
std::string UidRoadText(unsigned int uid);      /* store.cpp UkPut's listed-under-another-uid line: how uid came to be this game's, and how long ago */
void UidKeepWaitDue(const std::string& wid, int kind);   /* an event of squad wid (uidkeep::kDueRecord / kDueWriter): its waiting bodies are decided again */
void UidKeepWaitEndSquad(const std::string& wid);        /* squad wid went to sleep here: its waiting bodies' waits end */
void UidKeepRecordArrived(const std::string& wid);       /* T-1552s owner 2110 (store.cpp RECV): a copy of squad wid's record arrived from the world server - a fresh copy for its waiting people. MAIN THREAD */
long long UidKeepStuckUnread();                          /* T-1552s review fold 1: squads said stuck on an unread record this world (store.cpp's REPORT) */
int UidKeepRecordWaiters(const std::string& wid);       /* T-1552s (owner 2104): the bodies here waiting for squad wid's record to read - its writes are held while any wait */
void UidKeepWaitAllDue();                                /* ANY THREAD: an event of every squad (uidkeep::kDueAll) - every waiting body is decided again */
void UidKeepPlayerGone();                                /* MAIN THREAD (net/session.cpp OnPlayerGone): a player left - every waiting body is decided again, counted playerGoneWakes */
void UidKeepNoteDestroyed(const void* obj);              /* ANY THREAD (RetireOnDestroy): a body waiting for its uid is destroyed - its wait ends */
bool UidAnyPlayersChar(unsigned int uid);                /* uid is a player's character: this game's own (UidWasPlayerChar) or another player's (the player-character table) */
#ifdef SW_DEV_BUILD
unsigned int OtherPlayerCharHere();   /* T-1586 TEST-ONLY takentest playerchar: the lowest uid of another player's character with a body here and a recorded runner; 0 none. MAIN THREAD */
#endif
int UidKeepHandleHere(unsigned int serial, unsigned int index, int hasIndex, std::string* waitWid, const std::string* wantTemplate);   /* a body here waiting for its uid with the handle (uidkeep::kHere*); T-1629 (F2634): the body carries *wantTemplate too when it reads */
enum { kFmElse = 0, kFmLay = 1, kFmHeld = 2 };   /* T-1629 (F2634): the roads refusing another squad's list entry matched by handle as another person (UidKeepFalseMatchNote) */
void UidKeepFalseMatchNote(int road, const std::string& who, const std::string& text);   /* T-1629 (F2634): a body (who: its key on that road) refused as another person of a reused serial - counted once (ukFalseMatch on the REPORT) with one line. MAIN THREAD */
bool UidWasPlayerChar(unsigned int uid);         /* uid is on the never-release list (g_everPlayerChar): this game's player character */
bool UidTableHasRoom();   // mirror1 fold (review-mirror1 #3): a free uid mirror row exists right now
// T-354: a copy of another game's character this table refused is reported to its owner (MSG_NOT_SHOWN). MAIN THREAD.
long long MirrorPeerRefusals();          // spawnRefusedFull + twinRefusedFull - read around ApplyRemoteSpawn
int MirrorRefusalReasonForWire();        // the last refusal's reason, coopuid::kNs* (1..4)
void NotShownNoteSent(unsigned int uid, unsigned int ownerKey, bool sent);
void NotShownOnNet(int decoded, unsigned int uid, int reason, unsigned int theirRefusals, unsigned int fromKey, bool uidMine);
std::string MirrorTestCapLever(int cap);   // `mirrorcap <n>` - TEST-ONLY
std::string BedHoldLever(const std::string& arg);   // `bedhold on|off` - TEST-ONLY

::Character* FindSpawned(unsigned int uid);
#ifdef SW_DEV_BUILD
std::string SeatOffListAsk(unsigned int uid);   // TEST-ONLY (jobtest offlist <uid>), MAIN THREAD: done at the next K2 safe point
#endif
int UidTakenHere(unsigned int uid);   /* 1 = somebody has this uid now: a live body here, a uid table row whose body is not destroyed, or another game that runs him (net::UidRunsElsewhereNow) - a body built here for it would be a new person. MAIN THREAD */
/* T-1552 F2451 (recordbuild.h): a live registered body here holds the listed uid u, for a build from a squad's record (store.cpp
   CreateUnknownSquad): 1, *platoon its squad (0 unread) and *where that squad's record id ("?" unread); 0 none. MAIN THREAD. */
int UidBodyHere(unsigned int u, void** platoon, std::string* where);
/* T-1429 (F2601, recordbuild.h PlacedByHandle): one row per live character here (GameWorld::activeCharacters), with a uid or without
   one, whose save handle reads - the body, its handle (serial, type, index), its squad (0 unread), that squad's record id
   ("?" unread) and its template's string id ("" unread). Returns 0 (no rows) off the main thread, with no world or an implausible list.
   MAIN THREAD. */
struct HandleBody { void* body; unsigned int serial, type, index; void* platoon; std::string where, tmpl; };
int HandleBodiesHere(std::vector<HandleBody>* out);
int UidKeepElseWriterHere(::Character* c);   /* T-1586 (T3452): 1 = c's own squad's record lists nothing for it, another squad's record this game is the registered writer of lists it free here (recbuild::ElseListedDecide kElseAdopt). MAIN THREAD */
int SquadListedCounts(void* platoon, void** members, int count, int* living, int* noUid, int* listedFree, int* blocked, int* otherUids);   /* T-1586 (T3462): the counts behind squadwriterreg.h ListedRunner, read live from a squad's members; 1 = read. MAIN THREAD */
int UidKeepElseAskOut(::Character* c);   /* T-1586 (T3452) review fold 2: 1 = c is held for the writer of another squad's record listing it and this game's ask or take for that record is unanswered on a live link (the orphan clean-up waits). MAIN THREAD */
const std::string& TakenRemakeListedIn();   /* T-1586 (T3452): the listing record of TakenRemakeCheck's last answer when it came from another squad's record ("" otherwise). MAIN THREAD */
unsigned int UidKeepUnnumberedListing(::Character* c, std::string* from);   /* the uid another squad's record (*from) lists for a body with no uid that is surely its person and stands nowhere else; 0 none. MAIN THREAD */
std::string UidKeepElseToken();   /* T-1586 (T3452): the REPORT's uidKeepElse[..] counts (spawn.cpp UkElseDecide) */
int TakenRemakeCheck(::Character* c, unsigned int* listed, void** platoon, std::string* wid, std::string* name);   /* T-1586 (F2573): recbuild::TakenRemakeDecide for an unregistered body - kWakeSecondBody: a re-made body of a person another game runs, whose copy is here. MAIN THREAD */
void SquadBuildWakeCounts(long long* secondBodyRemoved, long long* reusedUid, long long* removeFailed, long long* playerKept);   /* the REPORT's squadBuild wake counts (spawn.cpp) */
void SquadBuildHolderCounts(long long* removed, long long* reusedUid, long long* playerKept, long long* removeFailed);   /* the REPORT's squadBuild counts of a stale build's body removed for a newer record's body (spawn.cpp) */
// PROBE-START: P323 - T-1416 squad plan / goals / role lines and watched combat edges (spawn.cpp, LOG ONLY, MAIN THREAD)
void P323AiLine(unsigned int uid, const char* moment);   // one [PROBE] BLOW ai line; the uid joins the combat-edge watch
void P323AiLater(unsigned int uid, int seconds);         // one more ai line ("later") that many seconds on
void P323Tick();                                         // the due "later" lines (K2 safe point, from the goal-refill drain)
void P323CombatEdge(unsigned int uid, int on, int wasOn, unsigned int targetUid);   // combat.cpp: an own character's combat edge
void P323AiStrike(unsigned int victimUid);   // T2649: the TEST-ONLY attack lever struck it - a `strike` ai line for each test squad member run here
bool P323IsTestUid(unsigned int uid);         // T2655: a test squad member seen on this game (spawn.cpp)
std::string P323StateText(unsigned int uid);  // T2655: " test= read= role= goals= curGoalType= squad= plan= curPkg= ap98= pl98=" (spawn.cpp)
int P323TreatsAsEnemy(::Character* who, ::Character* other);   // T2655: the engine's AI::treatsAsEnemy 1 / 0, -1 not asked (replicate.cpp)
void P323Blow(unsigned int victimUid, unsigned int attackerUid, int result);   // T2655: a blow on a character this game runs (combat.cpp, the HIT drain)
void P323BlowTick();                          // T2655: the blow lines' 0.5 s follow-ups (combat.cpp CombatTick)
void P323TakeOrderBefore(unsigned int uid);   // T2669: the taker's goal lists read just before the take's carried order (handoff.cpp)
void P323TakeOrder(unsigned int uid, int intentType, unsigned int subjectUid, int outcome);   // T2669: one `takeorder` line (spawn.cpp)
std::string P323TaskTypeName(int type);       // T2669: replicate.cpp's task-type name (replicate.cpp)
// PROBE-END: P323
std::string TemplateSidOf(const void* c);   /* T-922 (templatekey.h): the stringID a SPAWN carries for c's template, "" = none. MAIN THREAD */
std::string TmplNameLever(const std::string& args);   /* T-922 TEST-ONLY lever `tmplname` (command_channel.cpp): a record's shown name read, or set through the engine's renameRecord, by stringID. MAIN THREAD */
void TemplateNoteSentByName();              /* counts a SPAWN sent with no stringID (tmplSentByName) */
void TemplateNoteSidBad();                  /* T-922: counts a SPAWN received whose stringID tail was malformed (tmplSidBad) */
// stale1 (review-stale1): the RAW object the registry holds for uid, 0 if none - no retired / plausibility test and never
// dereferenced by the caller; P034 compares it with a liveness row's address to tell a current row from an out-of-date one.
// MAIN THREAD.
const void* SpawnedRawObject(unsigned int uid);
/* T-1262 TEST-ONLY (LeverNearestNamed kLeverPickDead): every uid the registry holds a row for, in uid order; the caller resolves
   each through FindSpawned, which refuses a retired, released or no-longer-live row. A dead character leaves the engine's
   character-update list but keeps its row. MAIN THREAD. */
void SpawnedUidList(std::vector<unsigned int>* out);
/* T-1604: the characters on the game's death list (GameWorld+0x708; a character that dies is taken off the update list
   activeCharacters walks and kept there). Up to `cap` plausible pointers are written to `out` (*cut = 1 when some were left out);
   answers how many, or -1 when the list could not be read (no world, an implausible size, or a fault). MAIN THREAD. */
int DeathParadeCharacters(::Character** out, int cap, int* cut);
/* The last lasting refusal of the creation core (lostcopy::kCr*: a template or faction not in this game's data, the TEST-ONLY table
   cap), kCrNone when none since the reset. net/session.cpp OnSpawn resets it before a SPAWN and reads it after. MAIN THREAD. */
void CreateRefusalReset();
int  CreateLastRefusal();

// M-B / P064 (H025) - the authority's CONTEXT for a replicated character (squad template, SquadType, home town,
// home building handle, member type). SendContextFor reads it off the live character and sends it (once, after
// SPAWN); ApplyRemoteContext resolves each part on the receiving instance and emits a [VERDICT] context record.
// Nothing is APPLIED to the copy yet - this run measures whether the identities resolve across instances.
bool SendContextFor(unsigned int uid, ::Character* c);
void ApplyRemoteContext(unsigned int uid, const std::string& squadSid, int squadType, const std::string& townSid,
                        const unsigned char* handRaw32, const unsigned char* charRaw32, float bx, float by, float bz, int memberType,
                        const std::string& platoonId, unsigned int peerLoadAgeMs, int senderSlot, int birth, unsigned int peerOriginWire, const std::string& campKey, const std::string& townKey);   // + the home town's placed key (hometownrec.h, "" not known); + the home camp's world camp list key (T-929 part 6, "" none); + where the sender's copy came from (sameidpair.h WireOfOrigin, 0xFFFFFFFF unknown); + the squad's birth flag (squadbirth.h, -1 unknown). P1: + the sender's platoon id; + the age of the sender's current world load in ms (squadorigin.h kLoadAgeUnknown unknown); + the sending game's seat (-1 unknown)
// M-B / H026 - `context on|off`, DEFAULT OFF: when on, a SPAWN whose CONTEXT arrived first creates the copy the way
// the engine creates a town NPC (npc-context.md section 6): a platoon from the same squad template, the same
// SquadType, home town and home building, the copy created INTO that platoon with that home, then the same
// squad-member type. Platoons are shared by (squad, building, town) so squad-mates land in one platoon.
void SetContextApply(bool on);

// F316 - the ONLY safe way to read a character's position. `Character::worldPosition`
// double-dereferences the AnimationClass at `Character+0x448` with no null check of its own, so a
// plausibility check on the character alone does NOT cover it - and a retired pointer must not be
// read at all. Doing this by hand crashed the host in T086; do not write the raw call again.
// Returns false and leaves `out` untouched when the position cannot be read safely.
bool SafeReadPosition(::Character* c, Ogre::Vector3* out);
// Where a fallen character's body lies now: its ragdoll's root part. The engine's own getPosition (SafeReadPosition) answers for such a
// character with a field only the animation update writes, so out of view it can be old. False, and *out left as it was, when the
// character is not in ragdoll, is carried or in a bed / cage (getPosition is right there), or the part is not there. MAIN THREAD.
bool FallenPlaceNow(::Character* c, Ogre::Vector3* out);
#ifdef SW_DEV_BUILD
// TEST-ONLY, read only (statedump): one [REST] body line for every character in ragdoll here - its root part's place, and the old field.
void RestBodiesSay(const std::string& tag);
#endif

// THE ONE WAY TO CALL INTO A CHARACTER POINTER THE MOD STORED EARLIER (a table, a map, a member, a queue). Asks the engine
// in the same frame, before any call that dereferences the character: the object's own handle must resolve through the
// engine's registry to this very address (or the address must be in the engine's active-character set, the second witness
// P034 uses), the handle must be the one the mod's registry stored for this address, and the engine must not have accepted
// a destroy of it (it waits on the kill list). Returns the pointer when the engine still knows it, 0 otherwise; every answer
// is counted (liveCharSkip on the [LIFE] REPORT line).
// Off the main thread (the engine's combat / hit / medical detours) the registry cannot be asked: a pointer that passes the
// other checks and the destroy table is used (counted liveCharUnasked). The main thread's answers are kept for the frame.
// The decision is livechar::Judge (src/common/livechar.h, offline-tested). SafeReadPosition, FindSpawned and MirrorSlot (when
// it hands out the pointer) go through it, so every caller of the character registry gets the engine's word.
::Character* LiveCharacter(::Character* stored);
// The same question, answered as a livechar::Verdict, for a caller that acts differently by reason.
int LiveCharacterVerdict(::Character* stored);
// The engine's factory handed this character to the mod in THIS frame (MAIN THREAD): LiveCharacter answers live for it until
// the frame ends, whether or not the engine's registry has filled its handle yet; from the next frame it asks.
void LiveCharacterBorn(::Character* c);
// The destroy detour (any thread): DoomCapture reads a CHARACTER's handle while the object is whole, before the engine's
// destroy runs (false = not a character with a handle); DoomNote records it once the engine accepted the destroy.
// LiveCharacter refuses that address with that handle until the main thread's per-frame sweep sees neither the handle nor
// the engine's update list name it any more (livechar::DoomEnds) - the kill list has freed it. A 4096-slot table hashed by
// address; a full probe window overwrites its oldest entry, counted doomOverwrote.
struct DoomTicket { const void* obj; unsigned int index; unsigned int serial; unsigned int container; unsigned int containerStamp; };
bool DoomCapture(const void* obj, DoomTicket* t);
void DoomNote(const DoomTicket& t);

// F316 - has this pointer been withdrawn by P034's stale-pointer detection?
bool IsRetiredObject(const void* obj);

// P038 / F319 - the engine is destroying this object RIGHT NOW. Withdraw the pointer permanently.
// Returns true if it was one of ours: a row at its address AND the object's handle is the row's
// (livechar::DestroyIdentityOf). **Called from a detour on an unknown thread**: address compares, one
// SEH-guarded handle read (CaptureObjId), publishes with InterlockedExchange under the row spin lock.
//
// This closes the window P034 cannot: P034 samples liveness two rows per tick, so a character
// stays "alive" in our tables for a fraction of a second after it dies, and three consecutive runs
// crashed inside exactly that window. An event has no window.
bool RetireOnDestroy(const void* obj, const char* reason = 0);   /* PROBE P141: reason = the engine's removal literal, kept on the marked row for the release ring */
// T-304 (2), fold 1: ANY thread, from the destroy detour before anything is retired. True ONLY for the engine's 'eaten' removal
// (debugInfo "eaten", MedicalSystem::gettingEaten) of a registered copy of ANOTHER game's character while that character's
// owner is in this world (mppresence::OwnerInWorld; the same rule whatever the number of players): the
// detour then answers FALSE without destroying (the engine's own 'postponed' answer; counted copyDestroyRefused[eaten]) and the
// copy stays until the owner's DESPAWN. Every other reason goes through. Only the owner removes a character, a corpse included.
bool RefuseEngineDestroyOfCopy(const void* obj, unsigned int uid, const char* debugInfo);
// T-304 (2): MAIN THREAD, every frame (ReplicateTick). Runs NotifyDespawn for this game's own destroys that came off the main
// thread (they carry the uid resolved at the hook's entry), and answers the eating threads' asks RefuseEngineDestroyOfCopy reads.
void DrainOffThreadDespawns();

// F322 - THE DESPAWN PAIR. Until P038 hooked GameWorld::destroy there was no moment at which a
// death could be announced, so the peer kept its copy forever and the worlds diverged by attrition.
//
// NotifyDespawn: called from the destroy detour. Refuses off the main thread and refuses a uid we
// do not author, counting both rather than doing it anyway.
// ApplyRemoteDespawn: MAIN THREAD. Drops the puppet, withdraws the pointer, then destroys the copy.
// F323: the UID, resolved BEFORE the pointer was retired.
// F334: plus the OBJECT (so our own destruction can be identified by identity rather than by a
// window of time, which would also swallow any nested destroy) and `justUnloaded` from the engine's
// own signature (an unload is not a death and must not be announced).
void NotifyDespawn(unsigned int uid, const void* obj, bool justUnloaded, const char* reason, int dead);   /* M7a3: reason = the engine's literal (any thread may pass it - the 85 sites pass .rdata literals); dead = Character::hasDied read at the hook for an AMBIGUOUS reason (1/0, -1 not read) */
void DeadBodyEndedNoUid(const void* obj, int justUnloaded, const char* reason);   /* worldgen.cpp's destroy detour, an object with no uid: a dead person's body that is over (removalreason.h RemovalEndsBody) takes him off his squad's list by his handle */
void NoNumberPersonDeleted(const void* obj, int justUnloaded, const char* reason);   /* LOG ONLY, any thread: this game's engine deleted a person with no network number - queued; DrainOffThreadDespawns says it */
void ApplyRemoteDespawn(unsigned int uid);
// M-A step 2: the owner says we no longer hold this character's sector. Same removal as DESPAWN (the copy is
// dropped, withdrawn and destroyed) but counted apart - it is not a death, and the owner re-announces later.
// A twin or a player-faction character is withdrawn, never destroyed; a save-born NON-player twin is queued for TwinSleepTick
// (src/common/twinsleep.h). kind: twinsleep::kKind* - 0 = its runner still runs it (the UNLOAD's own word cooplo::UnloadClearsGiven 0,
// the return check's NOT ANNOUNCED); 1 = nobody runs it (the default: the UNLOAD's 1, the roster's withdrawals, a member a release
// dropped); 2 = a REVOKE that names no winner (the giver keeps it asleep in its world data): put to sleep here, taken only as the
// last resort. No queued body ends frozen: what cannot be put to sleep ends in this game's take, with an Error.
void ApplyRemoteUnload(unsigned int uid, int kind = 1);
// MAIN THREAD, every frame (command_channel.cpp, before the engine's main loop runs - never inside its faction update):
// the queued twins - taken by this game, left waiting for their runner's SPAWN, or their squads put to sleep (StoreRetireLocalCopy,
// one call per frame) once twinsleep.h's gate opens; a squad's queued members share one timer and are asleep, back or taken within
// about 70 s at most (twinsleep::kBoundSec).
void TwinSleepTick();

// review-session S6 - the peer's link went DOWN while we stayed in the game, so nothing will ever
// send a DESPAWN for the copies it owns here. Same removal as DESPAWN/UNLOAD, counted apart, and
// obeying H030: a twin or a player-faction character of OURS is withdrawn, never destroyed; the
// peer's own player characters are peer-faction copies here and are ordinary puppets.
// Returns 1 destroyed, 0 withdrawn, -1 we hold no copy for that uid. MAIN THREAD.
int DropPeerOwnedCopy(unsigned int uid, int departed = 0);   // T-1007 (J2): departed 1 = PLAYER_GONE's roads (a withdrawn twin is queued), 0 = a link loss
int CopyIsPlayerCharacter(unsigned int uid);   /* a final leave's copy: 1 a player character / player-faction person, 0 an NPC, -1 unreadable, -2 no copy here */
void PlayerCharTableTick();   /* MAIN THREAD (combat.cpp CombatTick): the player-character table's sweep of every character row, every 0.5 s */
int IsUidPlayerCharAnyThread(unsigned int uid);   /* ANY THREAD (the AI worker's melee hit): 1 a player character / player-faction person, 0 an NPC, -1 not in the table */
// inv7a (e47-inv7-replan.md 3.1): once per world generation, at the first frame engine writes are allowed, every stand-in
// character (coop-p<n> / coop-peer by RECORD id) no mirror row knows is destroyed by DropPeerOwnedCopy's route - a caged one
// leaves its cage first (K2 safe point), a carried one is put down, a bedded one gets up; what cannot be handled safely is
// skipped, counted and logged. Returns 1 while the arrival queue must stay held (a cage-out still waiting, <= 5 s), else 0.
// Logs `[SPAWN] standin purge at load: chars= platoons= caged= skipped= faulted=` once per load. MAIN THREAD (InQueueDrain).
int StandinPurgeTick(long worldGen);
// inv7a2 (run T412): the purge's EVENT triggers, MAIN THREAD (InQueueDrain, before StandinPurgeTick). `count` stand-in
// platoons woke since the last drain (noted by the wake hook on any thread); the game link came up (a new generation).
void StandinPurgeOnWake(long count);
// inv7a3 (review-inv7a2 MEDIUM), MAIN THREAD: one woken stand-in platoon (its faction and id read at the drain). It is
// re-checked each tick until its members exist, then a pass runs. platoon 0 / no id = nothing to re-check by: a pass now.
void StandinPurgeNoteWoken(void* platoon, void* faction, const std::string& id, long worldGen);
void StandinPurgeOnLinkUp(long linkGen);
// inv7a-b, MAIN THREAD (the P033 sweep): the sweep met an unregistered stand-in copy (faction RECORD coop-p<n> / coop-peer) -
// one the fallbacks' pass ran before it existed. It is never adopted; a purge pass is asked for (kTrigSweep) ONCE per copy per
// world generation, 5 s after the last pass ended, never after a uid table FULL error (coopsp::SweepRequestDecide).
void StandinPurgeRequest(const void* character);
// orphan1 (T420/T426, decision 37): a non-player, unregistered character standing in an area ANOTHER game holds, seen by
// the P033 adoption pass after link-up (created here while unlinked; nobody announces it). Queued; OrphanPurgeTick removes
// it through the stand-in purge's destroy route, at most 4 per judging pass (one pass per 200 ms), and only once it has
// been noted continuously for 5 s with the game link up for 10 s (review-orphan1). MAIN THREAD, both.
void OrphanNote(void* c, float x, float z);
void OrphanPurgeTick(long worldGen);
void OrphanReportNumbers(long long* removed, long long* skipped);
std::string OrphanReportDetail();   /* " orphanSkip[...]=... orphan[faulted,noted,pending]=..." */

// review-session S6 - retire every platoon the CONTEXT announcements of the player in `slot` created
// here (-1: the old link's peer with no announced slot - every platoon): the store's deactivate pair
// (StoreRetireLocalCopy) then Faction::removeSquad on the sleeping platoon (P1c). Returns how many
// were destroyed. Unlike ForgetContextPlatoons (world teardown) this runs while the world is ALIVE, so
// forgetting alone would strand them in the faction's list. Call AFTER that player's copies have been
// dropped, so its platoons are empty. MAIN THREAD.
int RetirePeerContextPlatoons(int slot);

// F334 - how many destroys were our own despawn call re-entering the hook. Exposed so the
// `[WORLDGEN]` line can print it beside `destroyOurs`, which is where that number is actually read.
long long DespawnSelfReentryCount();
// The destroys whose object was not the character of the row at its address (the row was finished) - another character
// (Char) or no character at all (NotChar) - and the destroys at a dead row's address that stored no handle (not answered),
// printed beside destroyOurs. Any thread.
long long DestroyAddrReusedCharCount();
long long DestroyAddrReusedNotCharCount();
long long DestroyDeadNoHandleCount();

// F322 - record the main thread, called from the in-game pump, so the destroy detour can CHECK
// which thread it is on rather than trusting a one-run measurement.
void NoteMainThread();
/* T-1547 review fold 1: the main thread's frame count (raised at each NoteMainThread, the first statement of every frame). ANY THREAD. */
long MainFrameCount();

// Reverse lookup: the uid we hold for this object, or 0 if it is not a replicated one.
// Called from a detour on an unmeasured thread, so it must not allocate or lock.
unsigned int FindSpawnedUid(const void* obj);

// E27 / review-p5q HIGH-4 - IS THIS UID ONE OF THIS SAVE'S OWN CHARACTERS, ADOPTED UNDER THE PEER'S UID?
// H027: both players run the same save, so the peer's named characters already exist here. AdoptExistingTwin
// registers OUR copy under the peer's uid instead of building a second body, and does NOT call SetLocalOwner -
// so `IsUidMine` is false for it and every ownership test reads it as somebody else's ghost. It is not: it is the
// SAME INDIVIDUAL, and rules that exist to stop us destroying a copy the peer built do not apply to it.
// MAIN THREAD (a std::set find over the twin registry).
bool IsTwinUid(unsigned int uid);
// PROBE-START: P303 - T-1411 (F1199 / F1200) LOG ONLY, MAIN THREAD: the owner's live carry word naming `body` (its carrier uid,
// 0 = none; *ageSec = seconds since the latest STATE that named it, -1 none); the registered carrier whose hand names `body` here
// (0 = none); the engine's being-carried byte (1 / 0). Reads only.
unsigned int P303OwnerWord(unsigned int body, double* ageSec);
unsigned int P303CarrierHere(::Character* body, ::Character** carrier);
int P303Carried(::Character* c);
// PROBE-END: P303
// PROBE-START: P306 - T-1411 (F1236) LOG ONLY, MAIN THREAD: the put-down watch's and the carry's [PROBE] DROP lines (spawn.cpp).
void P306Tick();
// PROBE-END: P306
// A copy of another game's character that no longer stands where its owner's character is (src/common/stalecopy.h). MAIN THREAD.
// RepeatSpawnAct: ApplyRemoteSpawn asks it first, for a uid this game holds a row of - returns stalecopy::kSpawn*: Ignore (a
// repeat; a far copy its owner's fresh MOVE sample says stands where its owner is - the SPAWN came late; the watched player or a
// player-faction character; or a stale copy one of the far branch's checks keeps - knocked down, ragdolled, given up, carried,
// in a cage, bed or building slot; the copy stays), Rebuild (the stale copy was destroyed, the owner's medical words kept, the
// old body's applied-look, SPAWN-death and prison marks forgotten; the SPAWN makes the copy
// at its spot as any fresh copy is made), Retire (nothing is made: the stale copy was destroyed and booked lost at the SPAWN's
// spot, which is not loaded here - or the engine refused the destroy / H030 kept the body, which stands, and nothing is booked).
// RetireCopyOwnerUnloaded: the puppet drive found the owner's target in an area not loaded here - the copy is retired, and booked
// lost at that target only when it was destroyed. Returns RemoveLocalCopy's result, or -2 when nothing was retired (this game's
// own, a twin, a player-faction character, no live copy).
int RepeatSpawnAct(unsigned int uid, float x, float y, float z);
int RetireCopyOwnerUnloaded(unsigned int uid, float x, float y, float z);

// F332 - the same lookup for the DESTROY detour, which needs an identity rather than permission to
// dereference. Answers for a RETIRED slot (withdrawn, still that character) and refuses a DESTROYED
// one (the address's identity is finished and may already belong to something else). Every other
// caller must keep using FindSpawnedUid. Any thread: address compares plus the object's own handle
// (CaptureObjId, SEH-guarded) - the row answers only when that handle is the one it stored, else 0.
// A plain lookup: it marks, counts and logs nothing.
unsigned int FindSpawnedUidForDestroy(const void* obj);
// The destroy hook's call (worldgen.cpp detour_destroy) only: the same answer, and a row whose character the destroyed object
// is not is marked destroyed and counted (destroyAddrReusedChar / NotChar). Any thread.
unsigned int FindSpawnedUidOnDestroy(const void* obj);
// TEST-ONLY (the addrreuse lever): a dead row for `obj` whose stored handle no object carries; the uid, or 0. MAIN THREAD.
unsigned int AddrReuseTestRow(const void* obj);
void AddrReuseTestDrop(const void* obj, unsigned int uid);
// M7a3f3 T-425 [m7a3f3-sh0]: 1 = another game's copy of squad `platoonId` under `faction` is live here (the platoon its CONTEXT built, awake). MAIN THREAD.
int CtxPlatoonLiveForId(const void* faction, const std::string& platoonId);
// the same platoon (*platoonOut, 0 = none awake) and the slot of the game whose person was last built into it (-1 = none or not known). MAIN THREAD.
int CtxPlatoonLiveSlot(const void* faction, const std::string& platoonId, void** platoonOut);

// Enumerate the uid mirror. M5 needs to walk every replicated character every frame (the
// prone/death watch) without going through the std::map, and it needs the OCCUPANCY, because
// the mirror is a fixed array (4096 rows since T-354; 2048 since mirror1 (crash T487); 512 filled in T487).
// (T-354 fold 1: comment updated.)
// A bound that is never reported is not a bound.
// P034/T083 - retire an entry so nothing dereferences its pointer again, WITHOUT removing it (a
// retired row keeps its uid so it can come back; mirror1 releases a row only once its character is
// finished - MirrorReclaimDestroyed, and a despawn). Reversible: a handle that fails to resolve
// may simply have streamed out with its region, and MirrorRestore un-retires it if it comes back.
void MirrorRetire(const void* obj);
void MirrorRestore(const void* obj);

// F334 - PERMANENT retirement: this address's IDENTITY is finished, not merely withdrawn. Use it
// wherever the address has been proven to hold a different object; `MirrorRetire` alone leaves the
// slot eligible for un-retirement and leaves its old uid answerable, and two separate mechanisms
// (F328's adoption guard and F332's destroy lookup) read `destroyed` to mean exactly this.
//
// F336 - **PASS THE UID YOU BELIEVE THIS ADDRESS HAS, and check the return.** The mark is refused
// when the slot has since been re-adopted under a different uid, because the caller's row can
// outlive a destroy-recycle-readopt cycle and would otherwise permanently kill a LIVE row. Returns
// false when refused; refusals are counted.
bool MirrorMarkDestroyed(const void* obj, unsigned int uid);
long long MarkDestroyedDeclinedCount();

// F337 - **CALL THIS WHEN THE MARK IS DECLINED.** A decline means the address was recycled and
// re-adopted under another uid, so YOUR uid's object is gone - and leaving it in the registry
// aliases it onto the new occupant, which `FindSpawned` will happily return. Drops the puppet,
// removes the uid, and announces the despawn if we author it. MAIN THREAD ONLY.
void RetireStaleUid(unsigned int uid);
long long StaleUidRetiredCount();

// F341 - did we once hold this uid and lose it? Distinguishes "we were never told about this
// character" from "we had it and the engine withdrew it", which `FindSpawned` cannot: it answers 0
// for a retired row by design. Retired rows included deliberately.
// **Contract, broader than its one caller (F342):** true means "we held this uid and lost it",
// which covers both a retired mirror row AND a uid `RetireStaleUid` permanently discarded (that one
// has no mirror row at all, so a mirror scan alone answers it backwards). A uid can occupy two
// mirror rows - `MirrorAdd` dedups on the OBJECT, not the uid - so a live uid could read as retired
// if this is called while another row for it resolves; the only caller consults it exactly when
// `FindSpawned` has already returned 0, where that cannot arise.
bool KnownUidRetired(unsigned int uid);
long long LostUidOverflowCount();   // F342: the lost-uid ring dropped this many, 0 = it did not

int  MirrorCapacity();
long long OwnBodiesTaken();   // MAIN THREAD: this player's own bodies given a uid by the adoption so far - it changes when one appears after a load
// T-1125, MAIN THREAD (FarmTick, every 500 ms inside): the [CAGED] in / out / building gone lines - reads only
void CageOccupantWatch();
int  MirrorUsed();
// mirror1 (crash T487): release every row whose identity is finished (`destroyed`), forgetting its
// uid's map entry and puppet without a dereference. MAIN THREAD, never inside a walk of the puppet
// list. Returns how many rows were released.
int  MirrorReclaimDestroyed();
// A copy whose engine handle changed: the rows the liveness check refused are finished (the object untouched) and their owners
// asked for a fresh copy; a row of this game's own at whose address another person stands is finished and its uid withdrawn from the
// other games; an owner's death a copy missed is applied, probe P156's lines are written. MAIN THREAD, every frame
// (ReplicateTick, before the reclaim).
void RehandleTick();
// TEST-ONLY (`handleskew` lever): the copy's stored handle serial - and with `refuse` its stored fingerprint - is changed, so the
// next liveness check meets a handle that is not the stored one. Copies only. MAIN THREAD. Returns the [ATTACK] line or an error.
std::string HandleSkewLever(unsigned int uid, bool refuse);
#ifdef SW_DEV_BUILD
// TEST-ONLY (`handleskew <who> reused | reused-away`): this game's own person is taken for somebody new at a removed person's address
// (away: that person's row was withdrawn before). "ok .." or "error ..". MAIN THREAD.
std::string HandleReusedLever(unsigned int uid, bool away);
#endif
bool MirrorSlot(int i, unsigned int* uid, ::Character** out);

// F155: the BEHAVIOUR of a replicated character, as one short string.
//
// This is the layer every instrument in this project was missing. Health, prone, blood, the
// medical latches, placement error - all of them compare VALUES. None of them compares what a
// character is DOING. So the largest divergence in the system was structurally invisible to the
// entire suite, and a human looking at two screens for ten minutes found it instantly: one
// instance had characters running around chasing, the other had the same characters standing
// still (F154).
//
// Everything it reads was already available - the goal string has been read by P011 since M2 -
// it was simply never part of the routine per-character comparison.
//
// Returns e.g. "goal='Attacking target' orders=1 spd=3.4 pos=-50975.8,1532.6,2932.5"
// MAIN THREAD (it allocates).
std::string BehaviourString(::Character* c);

// P024 / F200 - IS IT FIGHTING, AND WOULD IT LOOK LIKE IT?
//
// The user reported that on the peer, characters move to roughly the right places but show no
// combat animations and no combat marker on their portraits, in fights this project's
// instruments scored as passing. Those numbers were right; nothing measured this layer.
//
// Plain reads of the engine's own combat fields - combat mode (the flag a portrait reads),
// swordStateEnum (which combat animation is chosen), whether a swing is in progress, and the
// animation layer's own idle flag. Nothing is called on the combat object; nothing is written.
//
// Returns e.g. "cc=ok mode=1 state=0:SWORD_SWING next=4:DECISION atk=0.6 tech=1 combo=2 animIdle=0"
// MAIN THREAD (it allocates).
std::string CombatString(::Character* c);

// Log what we have spawned/own, WITH live positions (extends the report command).
void ReportSpawns();

// P025 / F200 - count and describe EVERY character the engine is updating, not only ours.
//
// The user reported that the NPCs in the area differ between instances. Nothing here has ever
// looked beyond the handful of characters we spawn, so every "parity" score in this project was
// scoped to those. Prints a total, how many are ours, and race/faction histograms, all sorted
// so the two instances' lines can be diffed directly.
//
// READ ONLY. Command-triggered, never per-frame.
void WorldCensus();

// P031 / F261 - one line per character, keyed by the engine's `hand` and sorted by it, so the
// two instances' rosters diff line-for-line.
//
// P025 proves the two worlds hold different NUMBERS of people. It cannot prove they hold
// different PEOPLE: with no per-character identity logged, an equal count is equal only in
// aggregate. This answers that, and in doing so measures the thing P-16 Option A's cost turns
// on - whether the save-derived population already matches by handle across processes (in which
// case it needs no replication) or does not (in which case the bill is the whole world).
//
// READ ONLY. Command-triggered, never per-frame.
void WorldRoster();
/* P8a: `roster full [<page>]` - the probe build/read-roster-t236.md 4c asks for.  One line per loaded
   character: uid, mine, puppet, squad, squadType, town, building, sector, spawnCause and the adoption gate
   that would refuse it, sorted by uid so the two games' output diffs line for line, and PAGED at 64 rows
   like boxlist.  Read-only: it creates nothing, moves nothing, sends nothing and touches no counter. */
void WorldRosterFull(int page);

// Log the goal the engine actually adopted for a uid - settles "did it take the task we
// sent" by inspection rather than by inferring it from where the character walked.
void ReportTask(unsigned int uid);
// MAIN THREAD (levers): " orders[queued,pending]=q,p jobSwitch=0|1 standingJobs=n standingTaskTypes=.." - the order system's three lists
// and its job switch (+0x35), read in place.
std::string OrderListWords(::Character* c);
/* T-1212: its three counts - the order queue, the pending orders, the standing jobs. 1 read, 0 not. MAIN THREAD. */
int OrderListCounts(::Character* c, long long* queued, int* pending, int* standing);
/* T-1429 (owner 1972, LOG ONLY): the standing job list read in place - *standing its count, and for the first n (at most cap, 16)
   each job's TaskType (-1 unread), its target hand's five fields (hands[k*5..]: type, container, containerStamp, index, serial) and
   the building that hand names now (0 = not a building hand, or none). 1 read, 0 not. MAIN THREAD. */
int StandingJobsRead(::Character* c, int* standing, int* types, unsigned int* hands, void** buildings, int cap, int* n);
/* T-1429 (owner 1972, LOG ONLY): the characters selected in the PlayerInterface pi, as the order hook's call walks them (at most cap);
   -1 on a fault. MAIN THREAD. */
int SelectedCharactersRead(void* pi, void** out, int cap);
/* T-932 (items.cpp): the job the TEST-ONLY `jobtest work` lever last gave this character - " jobTarget='<building key>' at=x,y,z
   dist=<n>" from (x,y,z), or empty when the lever gave it none. Names the haul target on the tasks line. */
std::string JobTargetWords(unsigned int uid, double x, double y, double z);

// PROBE P009 (diagnostic only, H006): print a character's embedded `hand` - the engine's
// own toString/bool/explainState - for a spawned uid and for the captured player
// character, so the two can be compared. Answers whether factory-created characters are
// addressable by handle at all.
void ReportHandle(unsigned int uid);

// Choose the faction subsequent spawns join. Empty name = the reference character's own
// faction (the original behaviour). Returns false if the name does not resolve.
// Fixes F093/F101: spawning everything into the player's squad made spawned characters
// permanent allies, so no ordered attack could ever be planned.
bool SetSpawnFaction(const std::string& factionName);

// F127/F131: the WHOLE per-part injury record travels, in the engine's own field order:
//   [0] flesh · [1] stunDamage · [2] bandageLevel · [3] splintLevel · [4] limbWear
//   [5] maxHealthBase · [6] age · [7] healthScale
// `MedicalSystem::isCollapse` is literally `flesh - stunDamage + splintLevel < 0`, so sending
// `flesh` alone left both machines with identical flesh and opposite conclusions (F127).
// And the ceiling the engine clamps `flesh` against is `age * maxHealthBase * healthScale -
// limbWear` (F131, read out of clampHealth at 0x644B10), so sending `maxHealthBase`
// alone left two of the three factors behind. Buffers are `parts[maxParts * kPartFloats]`, the parts in wire order (partlist.h).
// All-or-nothing: a partial record puts a wound on the wrong limb, which is worse than none.
const int kPartFloats = 8;
int  SnapshotHealth(unsigned int uid, float* parts, int maxParts, float* blood);
bool ApplyHealth(unsigned int uid, const float* parts, int count, float blood);
int  SnapshotState(unsigned int uid, float* parts, int maxParts, float* blood,
                   int* prone, int* dead, unsigned int* latchBits, float* nextKnockoutAt, float* koTimer);
// True if PoseState had to be CHANGED. H009: with the full record replicated the peer should
// derive the same collapse itself, so this should stop returning true. Kept as a safety net so
// its SILENCE is the measurement. R1-a / R1-a-b: a write CharacterProneSafe says no to is PARKED
// (returns false) with `fromPeer` - the peer whose STATE this is - and applied later by
// ProneParkTick after it re-asks the ownership guard; health and the latch are applied now.
bool ApplyState(unsigned int uid, const float* parts, int count, float blood,
                int prone, int* outWasProne, unsigned int latchBits, float nextKnockoutAt, float koTimer,
                unsigned int fromPeer, unsigned int carryingUid,
                const float* rest);   // R3 (read-ragdoll): where the owner's ragdoll settled, 0 = none

// K1 (read-carry 2026-09-22). The uid of the registered character `uid` carries (Character +0x348 set and its
// carryingObject hand, +0x380, names that character's own hand), 0 = nothing. Reads only; no engine call.
unsigned int CarryingUidOf(unsigned int uid);
int CarriesAnyoneNow(::Character* c);   // 1 = the character's own 'carrying' flag is set, whoever it carries; 0 no or unreadable. Reads only.
// T-1467 (src/common/carryhand.h), MAIN THREAD, reads only: CarrierOfBodyHere - the registered character whose carry hand names `bodyUid`
// here (0 none); CarryFarKeepHere - 1 = this game's copy `carrierUid` carries a body this game runs whose carry hand-over is not refused
// (OWNER AWAY leaves such a copy; replicate.cpp's far branch and RetireCopyOwnerUnloaded ask it).
unsigned int CarrierOfBodyHere(unsigned int bodyUid);
int BodyBeingCarriedHere(unsigned int bodyUid);   // T-1482: the body's own 'being carried' byte - any carrier, registered or not
int CarryFarKeepHere(unsigned int carrierUid);
int CarryBodyIsPlayers(unsigned int uid);   // T-1467 fold HIGH-2: 1 a player's character (own player faction, a stand-in, or a faction whose record id names a player or is unreadable - fold 2), 0 not, -1 not here / unread
// MAIN THREAD, every in-game frame: an owned carrier's carry changed -> StatePush at once (carrySent).
void CarryWatchTick();
// MAIN THREAD, every in-game frame: make each copy carry what its owner's STATE says, through the engine's own
// pickupObject 0x5CF500 / dropCarriedObject 0x5CD750, once both characters pass CharacterBuilt (R1-a).
void CarryApplyTick();
// T-1411 fix attempt 2, fold 2 (F1286; common/carrykeep.h). Once at plugin start: hook the engine's keep-updated test 0x5C6F30
// (row CharacterKeepUpdatedTest) so it also answers 'keep updated' while a character's being-carried byte +0x3D4 is set.
void InstallCarryKeep();
// T-1481 (owner decision 1921 b; common/fightdetail.h, common/camview.h): EVERY PLAYER'S CAMERA COUNTS on that same hook - a
// character another player's camera sees (that game's NPC View Range and view, shared by CAM_VIEW) is kept updated here as if this
// game's own camera saw it. FightDetailTick: MAIN THREAD, every in-game frame after the engine's AI-worker wait - this game's camera
// sent when due, the other games' cameras checked for staleness and published for the hook, the phase's frame time and every-frame
// count. FightDetailCamIn: MAIN THREAD, the store layer's CAM_VIEW arrival (store.cpp) - the sender is the envelope's origin slot.
// T-1494 (owner decision 1926 d): the release mode is near - also a character within the near radius of any player's character.
// FightDetailReport: the phase's [DETAIL] REPORT line (the `report` set). FightDetailCommand: `fightdetail [off|camera|all|near [R]]`
// (TEST-ONLY, DEV only, command_channel.cpp) - the ending phase's REPORT line, the mode, a new phase; the status text.
void FightDetailTick();
void FightDetailCamIn(int originSlot, const void* p, unsigned n);
void FightDetailReport();
int FightDetailCamsAnyThread(int* slot, float* eye, float* fwd, unsigned long* at, int cap);   // T-1497: ANY THREAD - the other games' published fresh cameras (slot, eye, view direction, last message ms); returns how many
int FightDetailPeerCamSees(float x, float y, float z);   // T-1356 review fold 1: ANY THREAD - 1 = another game's published fresh camera sees (x, y, z) by T-1481's remote rule (camview::AnyKeeps), 0 = none
void FightDetailWorldTeardown();   // MAIN THREAD, SpawnWorldTeardown - 'out of the world' sent, every camera forgotten, a new phase next
std::string FightDetailCommand(const std::string& arg);
// combat.cpp (T-1481): the phase's melee counters, read / cleared on the main thread.
void FightDetailMeleeRead(fightdetail::Melee* m);
void FightDetailMeleeReset();
// T-1481: the character's flesh and stun summed over its body parts (MedicalSystem +0x458), guarded - 1 read, 0 not. ANY THREAD
// (the hit detour runs it on the AI worker around the engine's hit); reads only.
int FleshStunSumPod(const void* c, float* flesh, float* stun);
// " carrySent=.. carryApplied=.. ..." for the [MEDICAL] REPORT line.
std::string CarryReportToken();
void CarryExitSaveLog();   // T-1488 (log only), MAIN THREAD: at a leave / quit / host-left save, this game's own bodies a copy carrier holds
// arrest1 (docs/design-arrest.md 3): a decoded MSG_CARRY_BREAK - the game that drives `body` says its carry by `carrier`
// ended there. Acted on only when the sender drives the body and THIS game drives the carrier; the carrier puts its copy of
// the body down at the next CarryApplyTick. MAIN THREAD (the session drain).
void ApplyRemoteCarryBreak(unsigned int body, unsigned int carrier, unsigned int fromPeer);
void CarryBreakNoteDropped();   // a malformed one, or one arriving while the world is being rebuilt
// A conversation's carried-person hand-over (speech.cpp, the talker's game): this game's own `carrier` handed `body` to the other
// game's NPC `taker`. For cooptalk::kTalkHandOverMs, a wish from the NPC's owner that `taker`'s copy carry `body` makes `carrier`
// let go of it here (CarryApplyTick) - the one case where this game's own carrier gives a body up on another game's word.
// MAIN THREAD.
void CarryHandOverNote(unsigned int body, unsigned int carrier, unsigned int taker);
// M7b (T761) TEST-ONLY lever, reached only through the command file (items.cpp CaptureTestArm: `capturetest carry` /
// `capturetest carried`). MAIN THREAD. One [CAPT] capturetest carry / carried line; the returned status line.
std::string CarryTestCommand(const std::string& arg);
/* TEST-ONLY lever: `bedtest <carrierUid> <bodyUid | name <name>> [bedKeySubstring] [type=<n>]` - this game's own carrier is given
   the engine's put-in-bed order on the nearest free bed; `bedtest list [radius] [nearUid]` reads the beds nearby. MAIN THREAD. */
std::string BedTestCommand(const std::string& arg);
/* P43 TEST LEVER `cagetest <copyUid> nearest [faction=<name>] [hours=<n>]`: this game's engine cages the other game's character's copy in
   the nearest free cage (of that faction - the jailing faction is the cage's; T-478) (setPrisonMode at the K2 safe point, as a guard's
   task does) and starts its sentence (notifyStartPrisonSentence, then n game hours, default 24); PrisonWatchCopies then tells the
   owner. [ARREST] cagetest lines. */
std::string CageTestCommand(const std::string& arg);
std::string CageOrderTestCommand(const std::string& arg);   /* T-980 `capturetest cage ...` (TEST-ONLY): the carrier's put-in-cage order */
/* TEST LEVER `treattest <copyUid> <part|all> <bandage 0..1>`: raises the other game's character's copy's bandage values at the K2 safe
   point as a medic's work does; TreatTick then sends MSG_TREAT to the owner. [HEAL] treattest lines. */
std::string TreatTestCommand(const std::string& arg);
/* TEST LEVER `kitgive <ownUid> <itemSid> [n 1..5]`: n items made from the record sid are added to this game's own character at the K2
   safe point through the engine's whole-inventory add. [HEAL] kitgive lines. */
std::string KitGiveCommand(const std::string& arg);
/* TEST LEVER `bailtest <copyUid>`: the bail confirm's own steps for one caged copy of another game's character at the K2 safe
   point (setSlaveState 0 inside the bail context, clearBounty with no faction, the walk-out order 0x85; no money taken), then the
   owner is told as after a real bail. [PRISON] bailtest lines. MAIN THREAD. */
std::string BailTestCommand(const std::string& arg);
/* T-478 step 3 review fold (manager 2026-11-03): would a bail paid HERE free this prisoner (prisonwire.h BailRowFreeable)? And,
   before this game's bail window opens, the caged copies of other games' characters near (x, z) - *found, returned: those that
   fail it, *first the first one. MAIN THREAD. */
bool BailRowFreeableHere(unsigned int uid);
int BailRowsLeftOutNear(float x, float z, int* found, unsigned int* first);
/* T-478 step 5: the selling window this game opens for a slaver another game runs (speech.cpp TkSellOpenLocal). MAIN THREAD.
   SellConfirmHookState: the selling confirm's hook (1 armed). SellRowsNotOwnNear: this game's own character's squad members within
   cooptalk::kTalkSellRowNearUnits (x, z) of the slaver - this game's own ones go to listed[] (*nListed, at most cap); returned:
   how many are not (another game's copy, or no uid), *firstOut the first one's uid; -1 the squad does not read. SellWindowArm:
   before the case runs - the slaver copy's address and uid, the seller and the own rows listed; the confirm runs only for that
   buyer while the copy is live and the session up (spawn.cpp detour_sellConfirm). SellWindowDisarm: the case did not run.
   SellWindowBind (review fold 2026-11-04): right after the case opened the window - binds the note to the engine's current trading
   window and its handler; returned cooptalk::TalkSellBindOutcome - TIED 1, NO WINDOW 0 (the note is cleared), UNTIED 2 (the note is
   kept refusing every confirm of that window; no fall-back to the buyer's address, re-check fold) - the caller refuses the open
   unless TIED; the note is cleared when that window ends without a sale (SlaveTick, one [TALK] line). SellConfirmHookState: -3 = the
   hook is armed but the address table has no TradingWindowCurrent row (the window's end could not be seen); -4 = that row's global
   does not read (re-check fold). */
const int kSellRowsCap = 64;
int SellConfirmHookState();
int SellWindowBind(void* npc);
int SellRowsNotOwnNear(::Character* own, float x, float z, unsigned int* listed, int cap, int* nListed, unsigned int* firstOut);
void SellWindowArm(void* npc, unsigned int npcUid, unsigned int sellerUid, const unsigned int* rows, int n);
void SellWindowDisarm();
/* T-478 step 5 (T2017): the selling window's money as this game reads it, for B's END line. *money = the slaver copy's squad pot
   (KeeperPot; -1 unread). With the window bound (SellWindowBind TIED): the buyer the window's refresh checks (0x727690: handler +0x18
   == 0 ? +8 : +0x10) - *buyerIsSlaver 1 when it is that copy, 0 another, -1 unread - *rows the handler's row count and *cheapest the
   lowest row price (cooptalk::TalkSellCheapest; -1 none or unread). Reads only. Returned: 1 the pot read, 0 not. MAIN THREAD. */
int SellWindowMoneyRead(void* npc, int* money, int* cheapest, long long* rows, int* buyerIsSlaver);
/* TEST LEVER `slavetest <uid> <state 0..3>`: the engine's setSlaveState on that character through the hooked entry, as a task
   would call it - our own character: MSG_SLAVE follows; a copy: refused here and the owner asked when this game runs its area.
   `slavetest own <state 0..3>`: the same on every living own character of this game; the answer counts set and refused.
   [SLAVE] slavetest line. MAIN THREAD. */
std::string SlaveTestCommand(const std::string& arg);
// P42 TEST-ONLY lever `locktest read <uid> | open|close <uid> shackles|cage | escape <uid>` (spawn.cpp): a prisoner's shackle and
// cage locks read, opened or closed as a pick's result at the K2 safe point, or our caged character ordered to escape. [LOCK] lines.
std::string LockTestCommand(const std::string& arg);
// TEST-ONLY lever crimetest bountyset (crime.cpp): the key a bounty on c is stored under for `faction`'s law - GetBountyFaction
// 0x851140 (c's BountyManager, faction), the resolve the prison sentence makes. 1 resolved (*key), 0 no address, -1 faulted.
// MAIN THREAD, K2 safe point.
int BountyKeyForPod(::Character* c, void* faction, void** key);

}   // namespace coop
namespace cooprison { struct PrisonMsg; }
namespace cooptreat { struct TreatMsg; }   /* heal1: src/common/treatwire.h */
namespace coop {
// arrest2 (docs/design-arrest.md 3): a decoded MSG_PRISON - the sender's guard caged its copy of `m.uid`. Acted on only for a
// character THIS game drives: it is caged in this game's copy of the same cage at the next PrisonApplyTick. MAIN THREAD.
void ApplyRemotePrison(const cooprison::PrisonMsg& m, unsigned int fromPeer);
// heal1 (user T305/T307: the guards bandaged the jailed character forever). MAIN THREAD. A medic here raised a copy's per-part
// bandageLevel / splint above what its owner's STATE last wrote -> MSG_TREAT to the owner (TreatTick, every 0.5 s); the owner raises
// its own character's values to them (ApplyRemoteTreat) and pushes a STATE. ApplyHealth keeps the copy's raised values for
// a few seconds so the owner's next STATE, sent before it heard, does not erase them.
void ApplyRemoteTreat(const cooptreat::TreatMsg& m, unsigned int fromPeer);
void TreatNoteDropped();   // malformed, or arrived while the world is being rebuilt
// The engine's per-part treatment step (hooked in medical.cpp) added `amount` to part `part`'s bandage on the copy `uid`, treated by
// a medic that is not a copy. ANY THREAD (its own lock; a full table drops the amount and counts it). TreatTick sends it.
void TreatNoteAdded(unsigned int uid, int part, float amount);
// names1 - a copy carries its owner's character name (MSG_NAME, protocol 64). spawn.cpp "names1" block.
void InstallNames();                                              // hook Character::setName 0x5CB840 (table "Character_rename")
void NameTick();                                                  // MAIN THREAD: send the renames the hook marked
void NameSendWithSpawn(unsigned int uid, const void* character);  // MAIN THREAD: net::SendSpawn, after each SPAWN it sent
void NameNoteRecv(unsigned int uid, const std::string& name, unsigned int fromPeer);   // MAIN THREAD (dispatch)
void NameNoteBad(bool tooLong);
void NameOnCopyReady(unsigned int uid);                           // ApplyRemoteSpawn: a held name is applied to the new copy
void NameForgetUid(unsigned int uid);                             // the uid is retired / despawned
void NameForgetPeer(int slot);                                    // the player in `slot` is gone: its held names are dropped (-1: every held name)
std::string NameReportLine();                                     // "[NAME] REPORT ..."
// slave1: a copy's slave state follows its owner (MSG_SLAVE, protocol 65). Hooks: StateBroadcastData::setSlaveState 0x5A3EB0
// (table "SlaveStateSet") and StateBroadcastData::periodicUpdate 0x5A44C0 ("SlaveStatePeriodic"), both on the AI worker.
void InstallSlaves();
// T-1084: Ownerships::setHomeBuilding hooked - a world squad's home building set by the engine marks its record due (spawn.cpp).
void InstallHomeWatch();
int PlatoonSetHomeBuildingEnginePod(void* platoon, void* building);   // T-1334 TEST-ONLY (DEV): the engine's setHomeBuilding through its hooked entry - 1 called, 0 no row / fault
int PlatoonDropHomeOwnPod(void* platoon);   // T-1334, MAIN THREAD: the engine's own home blanking (removeOwnedObject with the home), unnoted - 1 blanked, 0 no row / still set, -1 fault
long long HomeMoveNotedCount(); long long HomeBlankNotedCount();   // T-1334: the home hooks' noted moves and blanks
std::string HomeBlankWatchReport();   // T-1334: the homeBlankHook[...] counts
// T-307: the AnimationClass layer play hooked (table rows AnimLayerPlay, AnimCtl*, the layer-only tasks): who started each layer state, so a
// refuse-list starter's state is never sent as a pose and any other's is (common/poselayer.h 3, decision 1236 a). MAIN THREAD install; the detour runs on any thread.
void InstallPoseLayerStart();
std::string HomeWatchReport();   // the homeHook[...] counts for the [SAVE] heartbeat line (plain counter reads)
std::string SameIdCopyReport();   /* the same-id copy rule's sameIdCopy[...] and sameIdYield[...] counts for the [SAVE] heartbeat line (MAIN THREAD) */
/* PROBE P140 BEGIN */
/* PROBE P140 (T-806, log only): the cage-use task start 0x357FE0 hooked (table row CageUseStart), and a player's use-cage order
   (task 0x6B) logged per selected character from build.cpp's order / Shift-job hooks. MAIN THREAD install; P140PlayerOrder ANY
   THREAD (the selection is walked on the main thread only). */
void InstallP140();
void P140PlayerOrder(void* pi, int task, void* subject, int queued, const char* road);
/* PROBE P140 END */
/* PROBE P141 BEGIN */
/* PROBE P141 (T-836, log only): a copy the drift digest stops printing. P141CopyFacts: the uid's mirror row against MirrorSlot's
   own checks (*mirrorPass 1 = they pass), the reason in *why (noRow / retired / noObject / implausible, else LiveCharacter's
   verdict name and code), *hasRow 0 = no mirror row names the uid; returns " storedIdx=.. storedSer=.. curIdx=.. curSer=..
   inSomething=.. rowRetired=.. spawned=.. moveRow=.. bedHold=.." (the maps are read on the MAIN THREAD only, '?' elsewhere).
   P141LiveCountsLine: the LiveCharacter verdict counts as one line, "" when no unusable count moved since the last line. Reads only. */
std::string P141CopyFacts(unsigned int uid, int* mirrorPass, int* hasRow, std::string* why);
std::string P141LiveCountsLine();
std::string P141ReleaseRouteText(unsigned int uid, unsigned int nowMs);   /* the newest release of the uid's mirror row: route, when, destroy mark */
/* PROBE P141 END */
void SlaveTick();                                                 // MAIN THREAD: send the owned changes the hooks marked; log refusals
void SlaveSendWithSpawn(unsigned int uid, const void* character); // MAIN THREAD: net::SendSpawn, after each SPAWN it sent
void SlaveNoteRecv(unsigned int uid, int state, unsigned int ownerUid, unsigned int fromPeer, bool ownerSquad);   // MAIN THREAD (dispatch): held for the K2 safe point
void SlaveNoteBad();
void SlaveSafePointDrain();                                       // K2 safe point (combat.cpp): the owner's value set on its copy
void SlaveForgetUid(unsigned int uid);                            // the uid is retired / despawned
void SlaveForgetPeer(int slot);                                   // the player in `slot` is gone: its held states are dropped (-1: every held state)
void InstallCapture();                                            // P11 (items.cpp): task 181 / 182 bodies + strip / dress / owner / shave hooks
void CaptureTick();                                               // P11 MAIN THREAD: send what the slaver bodies recorded; timeouts
void CaptureSafePointDrain();                                     // P11 K2 safe point: apply MSG_CAPTURE (owner) / MSG_CAPTURE_DONE (captor)
void CaptureOnRequest(const char* p, size_t n, unsigned int fromPeer);   // P11 MAIN THREAD (dispatch): queued for the K2 safe point
void CaptureOnDone(const char* p, size_t n, unsigned int fromPeer);      // P11 MAIN THREAD (dispatch): queued for the K2 safe point
void CaptureOnPlaced(const char* p, size_t n, unsigned int fromPeer);    // P11 f3 MAIN THREAD (dispatch): queued for the K2 safe point
void CaptureWorldTeardown();                                      // P11 f3 (items.cpp teardown): held objects name the world that goes
std::string CaptureReportLine();                                  // P11: "[CAPTURE] REPORT ..."
std::string SlaveReportLine();                                    // "[SLAVE] REPORT ..."
void TreatTick();
std::string TreatReportToken();   // " heal1[...]" for the [MEDICAL] REPORT line
void PrisonNoteDropped();   // malformed, or arrived while the world is being rebuilt
void PrisonNoteDeathDroppedLoad();   // a death request that arrived while engine writes are blocked - dropped, never run in the new world
// MAIN THREAD, every in-game frame: (a) a COPY this game's engine caged (a guard's task) is reported to the game that drives
// it; (b) a queued MSG_PRISON cages this game's own character.
void PrisonTick();
// arrest2 (engine read 1): MAIN THREAD, worker paused - the K2 safe point (combat.cpp detour_tsRagdollUpdates). The queued
// cage-ins / cage-outs: isFreeSlot, setPrisonMode, and for this game's own character the cage lock and the sentence.
void PrisonSafePointDrain();
// T-1211, the K2 safe point (farm.cpp SpPutInRound): an owed put-in's live read of the prisoner (-1 unreadable, 0 not in prison mode,
// 1 lying pinned with no building, 2 in a building), its one redo / take-out through setPrisonMode (building 0 = out; 1 called,
// -1 faulted, 0 not called), and its outcome for an own caging held for another game's guard (0 none held, 1 caged, 2 refusal sent).
int PrisonPutInPinned(::Character* c);
int PrisonPutInCall(::Character* c, void* building);
int PrisonPutInOutcome(unsigned int uid);
// T-980, MAIN THREAD (speech.cpp FreedSendDrain): the lock watch's check of one character run now - a copy's lock-open requests
// for its shackles and cage are sent to the owner before the freed message that follows on the same road. Returns the locks that
// read found open (cooprison::kFreedLock* bits) - the freed message's lock byte.
unsigned char RestraintCheckNow(unsigned int uid);
// T-860, MAIN THREAD: the cage record road (src/common/cagerec.h) - a record arrived, this game's write confirmed or refused, a
// record removed (store.cpp / items.cpp), the area map arrived (store.cpp), a teammate's request as the area's holder (items.cpp BoxLockNote).
void CageRecordArrive(const std::string& id, const std::vector<char>& bytes, unsigned recFlags);   /* recFlags: the RECORD flags byte (cagerec.h kRecCageOld) */
void CageRecordEcho(const std::string& id, int hasStamp, long long stamp);
void CageRecRefuseArrive(const std::string& id, int reason, unsigned int storedGen, unsigned int sentGen);
void CageRecordGone(const std::string& id);
void CageRecMapEvent();
void CageRecRequestNote(const std::string& key, int locked, int broken, int level, int query, unsigned int baseGen, int baseLocked, int baseBroken,
                        int baseLevel, unsigned int fromPeer);
void CageRecAnswerNote(const std::string& key, int kind, unsigned int gen, unsigned int fromPeer);
// T-860 fold 2, MAIN THREAD (items.cpp BoxLockPickDrain): the engine's pick tick opened this cage's lock - a change made here, as an event
void CageLockPickNote(void* cage, void* lock);
// T-1552, MAIN THREAD (items.cpp BoxApplyScan, the box lock road's scan): each kept cage record's lock laid on its cage as soon as the
// cage's area is loaded and settled and the cage is found by its key - no caged character needed (cagerec.h CageOnLoad)
void CageLoadLayScan(unsigned long now);   /* unsigned long = DWORD: this header is read by files that do not include windows.h */
int CageRowsAny();   // 1 = this game keeps a cage row (the box tick's scan runs for them even with no box record)
// T-1552 fold 3, MAIN THREAD (build.cpp, beside the door road's DoorsRecAreaLay / DoorsRecAreaLeft): area c's cage records laid on its
// cages / its cages gone (each laid again at the next lay)
void CageRecAreaLay(int c);
void CageRecAreaLeft(int c);
void CageRecAreaReset(int worldGone);   // T-1552: doors.cpp DoorsRecLinkReset (0) / DoorsWorldTeardown (1) - no area laid until its next load event
// T-980, ANY THREAD (speech.cpp FreedNoteEvent, at the engine's unlock event): the character's cage as the event finds it - its
// in-something field and its +0x300 hand's five id fields (20 bytes into hand), plain reads only. 1 in a cage, 0 not, -1 unreadable.
int FreedCageFactsPod(const void* c, unsigned char* hand);
// T-980, MAIN THREAD (speech.cpp FreedSendDrain): the lock of the cage the unlock event found the copy in (FreedCageFactsPod's
// answer and hand), read now; when it reads open and openNow (RestraintCheckNow's byte) has no cage, the cage's open request is
// sent to the owner ahead of the freed message. Returns the freed message's lock byte; *cageAtEvent a cooprison::kFreedCage* value.
unsigned char FreedCageAtEventSend(unsigned int uid, int cagedAtEvent, const unsigned char* hand, unsigned char openNow, int* cageAtEvent);
// T-1296, MAIN THREAD (speech.cpp FreedSendDrain): the freed message's freedLeft - 1 the copy was caged at the event and is out now.
unsigned char FreedCopyLeftCageNow(unsigned int uid, int cagedAtEvent);
// " arrest2[...]" for the [MEDICAL] REPORT line.
std::string PrisonReportToken();
// arrest3 TEST-ONLY lever (`crimetest sentence <hours>`): the sentence of every copy THIS game's guard jailed that is still in
// its cage becomes <hours>, so this game's jailer frees it within a run (a real 2500 bounty is ~50 game hours). Returns how many.
// startAhead > 0: its start also becomes now + that many hours, as a save from a faster clock leaves it.
// MAIN THREAD.
int PrisonTestSentence(float hours, double startAhead);

// R3 (read-ragdoll 2026-09-22): a downed body's RESTING position is shared.
// Owner: the rest position last sent for an owned uid whose ragdoll is settled and not carried / held (false = none).
bool RestOfOwned(unsigned int uid, float* out3);
// MAIN THREAD, the STATE tick: an owned body's ragdoll settled (ragdoll +0x10 flipped to 1), or a settled body moved
// > 20 units since last sent -> StatePush at once (restSent). The place is the ragdoll's root part; not known = nothing sent.
void RestWatchTick();
// MAIN THREAD, every in-game frame: post a copy's move (owner rest - its own root part's place) for the 0x7D38D0 detour,
// once it is ragdolled, settled, not carried / held and CharacterBuilt; verify the effect on the second frame after the
// last step (R3-b). One attempt per owner rest update; a move is forgotten only once the table confirms it is out.
void RestApplyTick();
// Hooks the below-ground rescue 0x7D38D0 (physics/update thread): a pending move is taken and made with the engine's
// translate 0x7D1580, the ragdoll tick 0x7D3060 (as 0x7D38D0 does), then notifyRagdollNeedsAnUpdate 0x7D07B0.
// Allocation-free, lock-free.
void InstallRagdollRest();
// R3-b (review-r3 item 3): did InstallRagdollRest hook 0x7D38D0? False = no copy's ragdoll is ever moved.
bool RagdollRestHookArmed();
// Is this character's ragdoll active (RagdollClass +0x59 or +0x5A)? Reads only, fault-guarded.
bool RagdollActive(::Character* c);
// " restSent=.. restRecorded=.. ..." for the [MEDICAL] REPORT line.
std::string RestReportToken();
// G1 (read-getup, T261), MAIN THREAD, every in-game frame: a copy (not owned here, not carried +0x3D4 / ragdoll +0x5A,
// not in a bed/cage +0x2F8) whose owner's last STATE says up (prone < 3, unconscious latch 0, no KO timer) for > 1.5 s
// but which is still a ragdoll (inRagdoll 0x7D08A0) gets PulseCharacterQuiet - one decision pass, so the queued
// 'Getting up' task (0x41) is adopted and the engine's own get-up runs. Once per 2 s, up to 5 per episode.
void GetupPulseTick();
// " getupPulsed=.. getupDone=.. getupGaveUp=.." for the [MEDICAL] REPORT line.
std::string GetupReportToken();
// MAIN THREAD, every in-game frame: a copy whose owner's latest STATE (bit 7, sneakwire.h) disagrees with the copy's own
// stealth mode is put in or out of it through the engine's Character::setStealthMode 0x5C9F10 - once per STATE, once the
// copy's body is built. The owner side pushes a STATE at once when an owned character's mode changes (RestWatchTick).
void SneakApplyTick();
// " sneak[pushed,setOn,setOff,matched,unreadable,fault,waited,reverted,held,faultSkip]=.. sneakWatched=.." for the [MEDICAL] REPORT line.
std::string SneakReportToken();
// sneaktest <ownUid> on|off - TEST-ONLY lever: this game's own character in or out of sneaking at the next SneakApplyTick.
std::string SneakTestCommand(const std::string& arg);

// POSE (read-poses 2026-09-23, user T262). The owner's IN-PLACE pose travels in STATE (session 50): bed mode (Character
// +0x2F8 == 1) by the bed's building key, or the action it replays every tick (AnimationClass +0x210 name). MAIN THREAD.
// Owner: the pose last computed for an owned uid (false = none, kind 0 is sent).
bool PoseOfOwned(unsigned int uid, coopstate::PoseWire* out);
// Every in-game frame: an owned character's pose changed -> StatePush at once (poseSent). POSE-b: only a LOOPED action
// (AnimationData +0x8A) of an owner standing still is sent; stances, carry lifts, get-ups, idle fidgets, turrets,
// stumbles and cages never are.
void PoseWatchTick();
// OnState: the owner's word on a copy's pose (latest ARRIVAL wins - STATE has no sequence field); PoseApplyTick acts on it.
void NotePoseWant(unsigned int uid, const coopstate::PoseWire& pose, unsigned int fromPeer);
// T-860 / T-859 (owner 1551 a; src/common/actowed.h): an act made here on another game's character - caged, let out, put in a bed,
// a restraint opened (ActOwedNotePrison, from net::SendPrison), the carry of an own body by its carrier ended (ActOwedNoteCarryEnd)
// - is owed until its owner's STATE shows it (ActOwedOnOwnerState, from OnState); the owner's new copy after a relaunch re-binds it
// (ActOwedOnCopyReady) and a missing act is sent again once. Cleared at teardown and at the world-server link's loss. Kills are not owed.
void ActOwedNotePrison(const cooprison::PrisonMsg& m);
void ActOwedNoteCarryEnd(unsigned int body, unsigned int carrier);
bool ActOwedCarryEndOwed(unsigned int body, unsigned int carrier);   // T-1265 fold 1: that carry end is still owed (CarryApplyTick waits)
void ActOwedNotePickup(unsigned int body);                   // fold 1: our carrier picked up another game's character here
void ActOwedOnRefused(unsigned int uid, bool bed, bool final);  // fold 1: REFUSED / BED REFUSED (final = permanent) for an owed act
void ActOwedOnCopyReady(unsigned int uid);
void ActOwedOnOwnerState(unsigned int uid, int poseKind, unsigned int carryingUid, bool dead);
void ActOwedClear(const char* why);
void ActOwedLinkLost();
std::string ActOwedReportToken();
// Every in-game frame: a copy (not carried, not ragdolled, not dead) is put in its bed with setBedMode 0x32E2B0, or has
// its action replayed with playAction 0x51F920; kind 0, a handoff, and 10 s without a confirming STATE undo what was
// applied. An action pose waits until the copy stands within 1.6 of the owner's spot. setBedMode DOES register the copy
// with the bed (vtable +0x4F8) - a bed shared by owner and copy is accepted (v1); no machine is operated.
void PoseApplyTick();
// True while the copy `uid` is posed - its movement drive holds it still and no G1 pulse is armed for it.
bool PoseHoldsCopy(unsigned int uid);
// replicate.cpp: one frame of a posed copy held still (poseHeldFrames).
void PoseNoteHeldFrame();
// T-890 (T1625): the engine's animation update, inside a character's own Character::update on the main thread, clears a
// looped action every frame; the owner's seat / machine task plays it again after that, before the animation picker. A held
// copy's action is therefore played again right after its own update (the same play as PoseApplyTick's). PoseApplyTick plays
// only the first time and when the last after-update play did not happen - one play per frame. The copy gets no task and
// no seat or machine registration. MAIN THREAD (ai_spike.cpp detour_update).
void PoseReplayAfterUpdate(::Character* c);
// T-330 (src/common/aimstamp.h). ANY THREAD: the time the engine's aim code last played its aim motion on character c (its
// AnimationClass, +0x448): 1 and *stamp (and *windowMs, how long that stamp stays fresh at c's own update cadence - aimstamp.h
// FreshMarkWindow), 0 none, -1 not known (the layer-play hook or the aim code's pieces are missing, or c is unreadable).
int AimStampOf(const void* c, unsigned int* stamp, unsigned int* windowMs);
// T-330. MAIN THREAD, a frame of a pause (the game's frame step 0): c's aim stamp, when still inside its window, is carried to now
// (aimstamp.h FreshMarkPause), so the owner's aim word stays as it was through the pause.
void AimStampKeep(const void* c, unsigned int now);
// The engine's aim code (Steam 1.0.65 0x51DA50, 1.0.68 0x51E4E0) as an address in this game, 0 = no table row.
unsigned long long AimCodeAddr();
// MAIN THREAD: c may aim - not carried, not ragdolled, not dead (the pose replay's checks).
bool AimCopyFit(::Character* c);
// combat.cpp, MAIN THREAD (ai_spike.cpp detour_update, right after the copy's Character::update): a copy whose owner aims is
// raised through the engine's aim code; when that ends it is lowered once.
void AimCopyAfterUpdate(::Character* c);
// True while the copy `uid` is held in an ACTION pose (seat / work), not a bed or cage - replicate.cpp turns only those.
bool PoseHoldsActionCopy(unsigned int uid);
/* T-578 SEATS: true while copy uid is held on its owner's seat (POSE kind 4) - the seat places the body; a combat-close snap
   skips it (SnapPuppetToAuthority). PoseSeatNoteSnapGated counts each skip. MAIN THREAD. */
bool PoseSeatHoldsCopy(unsigned int uid);
void PoseSeatNoteSnapGated();
// replicate.cpp: a copy held in an action pose was turned to its owner's streamed facing (poseFacingApplied).
void PoseNoteFacingApplied();
// " poseSent=.. poseAppliedAction=.. ..." for the [MEDICAL] REPORT line.
std::string PoseReportToken();

// Per-limb health readout - M3's real acceptance criterion is that a hit on one instance
// produces MATCHING per-limb health on the other, and until now nothing could read it.
// One line per character, all parts on it, so two instances diff at a glance.
void ReportHealth(unsigned int uid);

// R1-a / R1-a-b: apply the prone writes ApplyState parked, once CharacterProneSafe says yes and
// the ownership guard still accepts the sender; drop a uid that FindSpawned no longer returns.
// Does nothing while EngineWritesBlocked(). MAIN THREAD, every in-game frame beside AppearanceTick.
void ProneParkTick();
// K2 safe point (combat.cpp detour_tsRagdollUpdates), MAIN THREAD, the AI worker idle: a copy made knocked out goes into the engine's
// queue of people whose turn comes first (src/common/koturn.h), so that it lies down soon after it appears.
void KoTurnSafePoint();
// true = this copy's knockdown is held for its looks right now (KnockdownMustWait's record: held, not given up, inside
// coopkolook::kFirstLookWaitMs). The look and clothing gates let an owner-KO copy's first dress through only then. MAIN THREAD.
bool CopyKnockdownHeld(unsigned int uid);

// PROBE P011 (DIAGNOSTIC ONLY, F111): sample a character's goal on the main pump and log
// every CHANGE of goal string / hasPendingOrders for `seconds`. Answers what an accepted order
// actually does in its first seconds - a window no run of this project has ever observed,
// because every previous reading was taken ~2 minutes after the order. Up to 2 at once.
void WatchTask(unsigned int uid, int seconds);
void WatchTaskTick();

// Whether an explicit-faction spawn ALSO keeps the reference character's platoon as its
// container. Only consulted when a faction is set explicitly. Without any `spawncontainer` word a fresh squad is made (T-1142).
// F106: the faction and the container were two decisions welded into one code path, so the
// T029 runaway could not be attributed to either. This separates them so one run can
// compare the two variants directly instead of guessing which mattered.
void SetSpawnContainer(bool keep);
// The `spawncontainer` verb: coopspawn::kSpawnContainerNull / Keep (as SetSpawnContainer) or New (TEST-ONLY: an explicit-faction
// local spawn goes into a fresh empty squad of that faction - SpawnTemplate). MAIN THREAD (the command channel).
void SetSpawnContainerMode(int mode);
bool SetSpawnContainerWith(const std::string& label, std::string* why);   /* T-1467 TEST-ONLY (DEV build): `spawncontainer with:<label>` */

// Enumerate factions present in this save, optionally substring-filtered. Enumerating
// beats guessing a name (F038's lesson, same as templates).
void ListFactions(const std::string& filter, int maxCount);

// List CHARACTER templates present in this install, optionally filtered by a
// case-insensitive substring. Enumerating beats guessing a name (F038's lesson).
void ListTemplates(const std::string& filter, int maxCount);

} // namespace coop
namespace coop { void ForgetContextPlatoons(); void ForgetContextPlatoon(void* platoon); }
/* The names still owed: context squads refused the other game's id because another squad here held it. CtxNameFreed: a squad answering
   to goneId goes - the squads waiting for it are looked at by CtxNameTick (each frame; at once out when none is marked). The looks before
   a save (all) and a hand-over (one squad, by its id or by a person in it). MAIN THREAD. */
namespace coop { int CtxNamesOwed(); void CtxNameFreed(const std::string& goneId); void CtxNameTick(); void CtxNameLook(const char* at); void CtxNameLookId(const std::string& worldId, const char* at); void CtxNameLookUid(unsigned int uid, const char* at); std::string CtxNameReport(); }
namespace coop { void CampHomeGone(const std::string& campKey); void CampHomesOffList(); int CampHomeOwedTo(void* platoon); void CampHomeWoke(void* platoon); void CampOwedKeysChanged(); std::string CampOwedHomeTownId(void* platoon, std::string* campKey); }   /* MAIN THREAD: the camp leaves the world's list (camp.cpp, before it does); the whole list has arrived - the homes owed of camps it lacks end; 1 = the squad is owed a home camp, whatever the list holds; a squad is about to wake (store.cpp detour_activate); store.cpp's own owed camp homes changed; the home-town id of the camp a squad is owed and its list key (*campKey; both "" none) */
namespace coop { int HtTownAskPod(const void* town, void** answer); int SquadTemplateSidPod(const void* platoon, char* out, int cap); }   /* ANY THREAD, guarded: the engine's question to a home town (hometownrec.h kAsk...); a squad's template id (Platoon+0x108), 1 read */
namespace coop { void CampHomeBuilt(const std::string& campKey, void* town); std::string CtxCampHomeToken(); }   /* T-929 part 6, MAIN THREAD: camp.cpp CpRegSet / CampReportToken - the groups owed their home camp */
namespace coop { int EnterSplitCopyPlatoon(const void* faction, void* platoon, const std::string& id, unsigned int uid, int runsHere); }   /* T-1599: a squad CmMove made for an owner's split, on the context list by the announcement road's step (ctxkey.h kCtxEnter*). MAIN THREAD */
namespace coop { std::string ContextKeyOfCopy(unsigned int uid); }   /* the same context platoon's whole map key, "" = none (net/session.cpp's roster withdrawal). MAIN THREAD */
/* the roster's NOT-LIVE withdrawal emptied the context platoon `key` (read before it): retired in the same call through the peer-gone road's
   step and its squad re-created from its record (coopsquad::ContextRetireOnWithdraw decides; spawn.cpp). 1 = retired. MAIN THREAD */
namespace coop { int RetireContextPlatoonAfterWithdraw(const std::string& key, int recorded, int notLive, unsigned int gen); }
namespace coop { std::string ContextWorldIdOfCopy(unsigned int uid); }   /* the world id of the context platoon a registered copy stands in now, "" = none (net/session.cpp's roster withdrawal). MAIN THREAD */
namespace coop { void* ContextPlatoonForActive(void* active); int SlaveStateOfCharacter(const void* c); int IsContextPlatoon(void* platoon); }   /* M7a2 [m7a2-cx2]: IsContextPlatoon - the store's load, wake and sleep hooks (MAIN THREAD) */   /* recruit1 fold: hire.cpp */   // review-p3b: called from the store's world-teardown hook
// review-p3o H2: drop every engine pointer this module caches (g_spawned, the uid mirror and its
// hash index) before GameWorld::_clearAndDestroyGameWorldStuff frees the characters they name.
// MAIN THREAD, and only from the store's world-teardown hook.
namespace coop {   /* M4 fold (store protocol 58): the uid minter's blocks - store.cpp UidBlockTick / UidBlockOnNotebook / link-down, and the sweep. MAIN THREAD */
bool SpawnUidBlockWanted(unsigned int nowMs);
unsigned int SpawnUidSeat();   /* owner 205 A: the seat the notebook's last GRANT on this link named (0xFFFFFFFF = none) */
void SpawnUidBlockAsked(unsigned int nowMs);
void SpawnUidBlockReply(bool decoded, unsigned int kind, unsigned int slot, unsigned int lo, unsigned int hi, long linkGen);   /* M4 fold 2: linkGen = the notebook link generation the answer arrived on */
void SpawnUidBlocksForget();
bool SpawnUidMintReady();   /* L3: can a uid be minted now? M4 fold 2 (L-B): a refusal is counted once per stretch of the same reason; every refused call in uidSweepTicksRefused */
}
namespace coop { void SpawnWorldTeardown(); }
/* hire.cpp: a hired character's NEW squad under a stand-in faction gets the copy-squad id check (spawn.cpp; `active` =
   Character::getSquad's answer, the squad's awake half). MAIN THREAD. */
class Faction;
namespace coop { void CopySquadIdCheckHired(::Faction* faction, void* active); }
/* T-710 (store.cpp OwnRenameDrain): a copy squad loaded from the save under this game's own squad id gets the same id check once its
   characters are read in. 1 renamed, 0 kept (no other squad holds the id), -1 not a stand-in's squad under `id` any more, -2 the check
   could not rename it. MAIN THREAD. */
namespace coop { int CopySquadIdCheckAtLoad(void* platoon, const std::string& id); }
/* T-1474 (store.cpp RaidLendBuildImpl): does any squad on this game hold `id` - every faction (the directory, this game's own player
   faction, the stand-ins), awake and asleep, by the engine's id.  1 held (*holderText, may be 0: its faction and address), 0 no squad
   holds it, -1 not walked (no id, or the faction directory unread). MAIN THREAD. */
namespace coop { int SquadIdHeldHere(const std::string& id, std::string* holderText); }
/* T-1552 F2590 (store.cpp CopyApplyOwnerMoves): the engine half of a copy following its owner's split. CopyOwnerSquadIdCarry (spawn.cpp) -
   a squad made here for the owner's new squad takes the OWNER's id as a context squad does (CarryPeerPlatoonId: the live field and the saved
   entry, refused while any squad here holds it; the caller reads the id back). CopyOwnerSquadSpawn (hire.cpp) - an empty squad of faction f
   at c's position (Faction::spawnEmptySquad, as `sbstage move` makes one), from templateGd, the squad template's GameData (0 = the engine's
   'blank squad'): 1 made (*platoonOut, *apOut), 0 not (*why). CopyOwnerSquadSetup (spawn.cpp) - the engine's template setup on that squad
   while it is still empty (its behaviours; as a context squad gets it), one log line naming `id`: 1 ran, 0 not. CopyOwnerSquadAdd
   (hire.cpp) - c added to the squad ap by its own add (ActivePlatoon slot +0x10), which takes him out of his old squad itself: 1 listed in
   ap after, 0 not listed, -1 the add faulted. MAIN THREAD, at the K2 safe point (the AI worker paused). */
namespace coop { void CopyOwnerSquadIdCarry(::Faction* f, void* platoon, const std::string& id); int CopyOwnerSquadSpawn(::Character* c, ::Faction* f, void* templateGd, void** platoonOut, void** apOut, std::string* why); int CopyOwnerSquadSetup(void* platoon, void* templateGd, const std::string& id); int CopyOwnerSquadAdd(void* ap, ::Character* c); }
/* review fold: CopyOwnerSquadRemove (spawn.cpp) - a squad made for an owner's split that did not take its id or bind removed by the engine's
   own removal under the admin flag (DestroyPlatoonPod; 1 removed). CopyOwnerManAlive (hire.cpp) - 1 the man is not dead (his death byte; knocked out or carried still 1), 0 dead or unread */
namespace coop { int CopyOwnerSquadRemove(::Faction* f, void* platoon); int CopyOwnerManAlive(::Character* c); }
/* T-1552 (re-check of F2590): CopyOwnerPrisonerPackage (hire.cpp) - after a split's add, a caged or carried man's squad given the prisoner
   AI package the engine's own split gives it (sqsplit::CopyPrisonerPackage) - only when the squad is his alone (hisAlone:
   sqsplit::CopySquadHisAlone). Returns the choice (sqsplit::kPkg*); *result 1 set, 0 none to set, -1 the record was not found, -2 the
   setter or its rows failed. MAIN THREAD at the safe point. */
namespace coop { int CopyOwnerPrisonerPackage(void* platoon, ::Character* c, int hisAlone, int* result, std::string* why); }
/* T-1096 part 2 (store.cpp SpImportSquadIds): every squad id this game holds (every faction's awake and asleep lists, this game's own
   faction, the stand-ins) but the squads in `except`, appended to *out: 1 walked, 2 walked with a list unread, 0 not walked. And an
   imported squad's id written as a copy squad's fresh id is (the live id, the state record's "platoon stringID", the content file):
   1 written, 0 no state record, -1 the live id faulted, -2 the id is written but the squad's save file name (its content file) could
   not be renamed (T-1096 fold (review 2026-10-31): the caller holds the save). MAIN THREAD. */
namespace coop { int SquadIdsHere(std::vector<std::string>* out, const std::vector<void*>& except); }
namespace coop { int ImportSquadIdWrite(void* platoon, const std::string& engineId, const std::string& fresh, std::string* note); }
/* another id for a squad whose file the engine has not read: the live id and the saved entry only. The file keeps its name, so a read that
   is not given a record still finds the squad's own people. 1 written, 0 no state record, -1 faulted (nothing written). MAIN THREAD. */
namespace coop { int SquadIdTake(void* platoon, const std::string& id); }
/* snap1 (user decision 2026-09-26): the `snapshot` verb's per-character engine facts. Every engine read is a guarded POD
   frame (spawn.cpp SnapCharFacts). MAIN THREAD. 1 = read (fields that would not read are flagged), 0 = not a live character. */
namespace coop {
struct SnapFacts
{
    int havePos; float x, z;
    int dead;              /* 1 dead, 0 alive, -1 unreadable */
    int haveBlood; float blood;
    int haveHunger; float hunger;   /* par5 (parity P5): MedicalSystem::hunger +0x60 */
    int playerFac;         /* 1 = this game's own player faction */
    char fac[128];         /* "@slot:<n>" for a player faction or a player's stand-in (the wire's slot), else the faction's name with ' ' as '_'; "?" unreadable */
    char town[96];         /* the town sid `roster full` reads (the platoon's Ownerships town); "" none */
};
int SnapCharFacts(void* character, SnapFacts* out);
}
/* A turret named for another game (common/shotgate.h). TurretGunOf: the gun of a turret building, 0 when b is no turret or has no gun
   yet (guarded reads, any thread). TurretKeysOf: the building the five hand numbers name (type first), as its position key and the key
   of the building it stands in or on ("" none), each buffer cap characters: 1 named, 0 not. TurretByKeys: this game's own turret
   building of that name, or 0 with *why a shotgate::kTurret* word (kTurretReadyNow with a building); an answer is kept per name, a miss
   for shotgate::TurretLookDue's time, so many fires cost one look. Both MAIN THREAD. */
namespace coop {
void* TurretGunOf(const void* b);
int   TurretKeysOf(const int* hand5, char* key, char* outer, int cap);
void* TurretByKeys(const char* key, const char* outerKey, int* why);
}

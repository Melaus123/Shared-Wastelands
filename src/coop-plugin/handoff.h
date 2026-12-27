// handoff.h - M-D step 1: SQUAD ownership transfer, forced by the owner leaving the sector (decisions 11-13).
//
// Rule (docs/authority-model.md 10a/10b, user-approved 2026-09-02): the unit is the squad (platoon); a squad
// whose sector is outside the ring around the owner's player is about to be unloaded by the owner's engine
// (6 s countdown), so it is handed to the other instance NOW if that instance has the sector loaded - mid-goal,
// mid-fight. Decision 15 (user, 2026-09-02): ownership is STICKY - no transfer inside an overlap; the goal-boundary
// crossing rule (M-D step 2, T133-T136) is retired. The wire keeps `forced`/reason for a future load balancer.
#pragma once
#include "net/session.h"
#include <string>
#include <vector>
class Character;
namespace coopsquad { struct SquadLeadMsg; }   /* T-1 B1 restructure: src/common/squadlead.h */
namespace cooplo { struct ReleaseMsg; struct ReleaseAckMsg; }   /* src/common/liveowner.h [a1b2-hh0] */
namespace coop {
void HandoffTick();                                                                  // MAIN THREAD, 1 Hz inside
void ApplyRemoteXfer(unsigned int leader, unsigned int reason, const net::XferMember* m, int count, unsigned int fromPeer, const unsigned int* gens, int wholeBits = 0);   /* T-1318 attempt 2: wholeBits - cooplo::kWholeBitLent (T-1122) | kWholeBitWorld (D3, protocol 226) */   /* T-1122 lent flag (protocol 224): lentWhole - the message says "lent squad - whole or none" */   /* M7a A1 build 1 [a1b1-hh0]: + the giver's gen per member */   /* protocol 84: reason (coopsquad::kXferReason*) */
void ApplyRemoteXferAck(unsigned int leader, const unsigned int* takenUids, int count, unsigned int fromPeer, const unsigned int* notInGroup, int notInGroupCount);   // F447. T-1239: + the ACK's tail - members refused as not in the leader's group there
/* M7a A1 build 2 [a1b2-hh1] (design 2.3, 2.5), MAIN THREAD. ReleaseOnPutAway: NotifyDespawn's UNLOAD branch, own uid - collected into this
   frame's RELEASE batch (objWhole 0 = an off-thread destroy drained later: nothing read, its UNLOAD goes). ReleasePendingHas: uid is in an
   open release, this frame's batch, or an XFER awaiting its ACK - its UNLOAD is held. ApplyRemoteRelease / Ack: the RELEASE (68) and
   RELEASE_ACK (69) handlers (net/session.cpp). SquadIdxTaken: net::TakeLocalOwner - out of the squad index. SquadIdxOwnerWithdrew:
   the recorded owner's DESPAWN (unload 0) or UNLOAD / NOT-LIVE answer (unload 1) [review F9]. */
/* justUnloaded / reason: the engine's own flag and reason literal for this removal (both roads); platoon: the person's squad (Platoon) the
   hook read at the removal, 0 unread - off the main thread kept only as a value to compare, never read through. A person the engine's squad
   walk deleted (removalreason.h RemovalIsWanderGone) is decided at the next flush: people of his squad still awake here -> settled GONE (his
   squad's gone list names him under its record name, his UNLOAD goes); nobody awake -> the put-away road as before. */
void ReleaseOnPutAway(unsigned int uid, const void* obj, int objWhole, int justUnloaded = 1, const char* reason = 0, void* platoon = 0);
/* MAIN THREAD. A same-id retire (spawn.cpp: this game's copy of a squad another game's running copy replaces - the yield, or the
   reloaded-copy retire): SameIdWithdrawMark before StoreRetireLocalCopy names the squad's own-uid people (kind kSameIdYield /
   kSameIdReload); their put-away is not offered (ReleaseOnPutAway, releaseSkip yield / reloadRetire) and, put away while their XFER
   flew and not taken, their held UNLOAD goes (ReleaseOpenFromFlight, releaseFlight sameIdUnload). SameIdWithdrawDone after the
   retire's withdrawals drops every entry no XFER flight holds; the flight's end drops the rest; the world teardown clears all.
   kSameIdClearNear: the TEST-ONLY clearnear lever (store.cpp ClearNearLever) marks the own-uid people of a squad it removes, around its
   platoonwipe, the same way - the removed squad leaves the world and is never offered to another game (releaseClearNear). */
/* kSameIdSecondBody: T-1552 F2451 (spawn.cpp SbSecondBodyAtWake) - a stale build's body removed because a newer record's body takes its
   uid here: its put-away is unloaded, never offered (releaseSecondBody); the uid stays this game's, on the new body */
enum { kSameIdYield = 1, kSameIdReload = 2, kSameIdClearNear = 3, kSameIdSecondBody = 4 };
void SameIdWithdrawMark(const unsigned int* uids, int n, int kind);
void SameIdWithdrawDone();
void SameIdWithdrawMarkClearNear(const unsigned int* uids, int n);   /* SameIdWithdrawMark with kind kSameIdClearNear */
long long SameIdClearNearUnoffered();   /* the clearnear-marked put-aways not offered so far (releaseClearNear) */
bool ReleasePendingHas(unsigned int uid);
void ApplyRemoteRelease(const cooplo::ReleaseMsg& m, unsigned int fromPeer);
void ApplyRemoteReleaseAck(const cooplo::ReleaseAckMsg& a, unsigned int fromPeer);
void SquadIdxTaken(unsigned int uid);
void SquadIdxOwnerWithdrew(unsigned int uid, int unload);
void SquadIdxOwnerStillRuns(unsigned int uid);   /* an announce-pass UNLOAD from the recorded owner: `given` stays (counted) */
void HandoffForgetWorldRequest();                /* M7a3f1: world teardown (ZonesForgetHeldGrid, possibly OFF the main thread inside a __finally) - POD request only; the main thread empties the owed state at its next use. g_pending is kept */
/* M7a3f3 T-425 [m7a3f3-hh0]: THE HANDED-OVER SQUADS (handoff.cpp) - (faction, engine squad id) of every squad this game released to another
   game; marked at the ACK, unmarked at a take back (XFER) or a sweep adoption the area rule allows, cleared at world teardown. MAIN THREAD. */
bool SquadKeyOf(::Character* c, void** faction, std::string* id);   /* c's squad: its faction and the engine's squad id; false = no squad / unreadable */
std::string SquadRecordIdOf(::Character* c);   /* T-1557 review F2, MAIN THREAD: c's squad's record id - the one every game shares (the engine's differs on a copy); "" none */
bool HandedOverHas(void* faction, const std::string& id);
bool HandedOverHasId(const std::string& id);   /* any faction: the T-300 drop queue's re-check (it walks every faction by id) */
bool HandedOverAny();
int HandedOverSlot(void* faction, const std::string& id);   /* the one slot a wholly given squad was handed to; -1 = not wholly given or given to several; faction 0 = by id */
/* M7a3f4 [m7a3f4-hh0]: the left-behind notes (a person of the squad left this game without being taken - the squad is not marked, an
   earlier mark has no effect). The sweep, meeting a rebuilt person of a squad, clears its note and its mark (the person is live here
   again). A player gone: the squads handed to that player leave the index (HandedOverForgetPlayer, drained on the main thread). */
bool HandedOverLeftBehindAny();
void HandedOverLeftBehindRebuilt(void* faction, const std::string& id, const void* personAp = 0);   /* T-1318 a4 fold 1 (review LOW-1): personAp - the rebuilt person's awake engine squad (0 unread) */
/* T-1318 a4 fold 1 (review MEDIUM-2): a wake of squad (faction, id) this game let through while the squad index has people of it given
   (store.cpp detour_activate / the off-thread wake's drain) - noted; the sweep removes its re-made bodies whose own hand is given. MAIN THREAD. */
void HandoffNoteWokeWithGiven(void* faction, const std::string& id);
int HandoffWokeWithGiven(void* faction, const std::string& id);
void HandedOverForgetPlayer(int slot);   /* MAIN THREAD - the player in `slot` left: the people handed to it leave the squad index (-1: the whole index) */
void HandoffRevokesPlayerGone(int slot);   /* fold 2 [a1b2f2-hh0] [review G2]: MAIN THREAD - a player left: the REVOKEs waiting from it and owed to it drop (-1: none, counted) */
void HandedOverUnmark(void* faction, const std::string& id, int why);   /* why 0 = a member taken back by hand-over; 1 = adopted by the sweep - no caller since T-1318 (the sweep never adopts a given squad); 2 = T-1046 attempt 2: the engine discarded the squad here (store.cpp destroy hook, kDelDiscard) - its kept part goes (people given stay) */
std::string HandoffReleaseReportToken();     /* [a1b2-hh2]: the release[...] / index[...] tokens of the [net] REPORT line */
bool HandoffPendingHas(unsigned int uid);   /* M4 fold 2 (re-check L-C): this game's XFER naming uid awaits its ACK - MAIN THREAD */
/* T-650 fold 2 (the announce pass's hold, worldsync.cpp): MAIN THREAD. HandoffOtherInWorldHasArea - an IN_WORLD game other than this one
   has the area of (x, z) loaded on the world server's map (1 yes, 0 no, -1 no fresh map); HandoffForcedRefusedFor - this game's forced
   hand-over of uid's squad was refused and is backed off now (the record ends when the squad's sector or receiver changes). */
int HandoffOtherInWorldHasArea(float x, float z);
/* T-1046 fix 2: the keep question's receiver test - the RELEASE's own ReceiversFor at (px, pz), nobody tried (k: -1 hold, 0 nobody,
   >= 1 named; *namesSlot = wantSlot is named), and the position the RELEASE decides an awake squad at. MAIN THREAD. */
int HandoffKeepReceivers(float px, float pz, int wantSlot, int* namesSlot, int* holderOut);
int HandoffSquadKeepPos(void* activePlatoon, float* x, float* z);
void HandoffKeepReceiverCounts(long long* skipped, long long* asked);
/* T-1046 fold 2: a sleeping squad taken person by person (its own records' hands all given to one slot; -1 not), the cheap index test,
   and the index's change count. MAIN THREAD. */
int HandoffSquadHasGiven(void* faction, const std::string& id);
int HandoffSquadKeptPart(void* faction, const std::string& id);   /* T-1046 attempt 2: the people of the squad this game keeps un-offered (keptHere + asleepHere + not yet indexed; not the held batches). MAIN THREAD */
int HandoffSquadHasGivenId(const std::string& id);   /* T-1318: any faction, by id - the given-wait's test (store.cpp GivenWaitTick) */
void HandoffSquadDiscardedId(const std::string& id);   /* T-1046 attempt 2 fold 1: the engine discarded the squad of this world id (held-delete settle, off-thread drain) - its kept part leaves the index. MAIN THREAD */
int HandoffPersonGiven(void* faction, const std::string& id, const void* character);   /* T-1318 fold 1: this person given, by its hand (1), not (0), hand unread (-1) */
void HandoffNoteOtherCopyPutAway(unsigned int uid, const void* obj);   /* T-1318 attempt 5 (D1-R3): another game's living copy put away by this engine - its hand and owner slot noted under its given squad. MAIN THREAD */
int HandoffMembersTakenBy(void* faction, const std::string& id, void* const* members, int n);   /* T-1318 fold 1: an awake squad's members all given to one slot (that slot), else -1 */
int HandoffSquadOpen(void* faction, const std::string& id);   /* T-1318 fold 2: an offer of the squad open here (RELEASE batch / record, XFER flight) - 1; faction 0 any */
int HandoffOpenAny();   /* T-1318 fold 2: any offer open here */
long long HandoffOpenSeq();   /* T-1318 fold 2: bumped when an offer closes */
int HandoffGivenSlotId(const std::string& id);   /* T-1318 fold 2: the one slot the id's given people went to, else -1 */
int HandoffSleepersTakenBy(void* faction, const std::string& id, const std::vector<std::string>& hands);
long long HandoffIdxSeq();   /* review fold: receiver tests skipped (no other game has the area loaded) / run */
bool HandoffForcedRefusedFor(unsigned int uid);
/* T-1467 (owner 1863 a / 1864 a / 1865 a; src/common/carryhand.h): A CARRIED BODY HANDED, ALONE, TO ITS CARRIER'S GAME. MAIN THREAD, all.
   The body's game: HandoffCarryOffer - one XFER (reason coopsquad::kXferReasonCarry) naming only `body`, to the game that runs `carrier`
   (1 sent, 0 not); HandoffCarryState - this carry's carryhand::kHand* state for `body`; HandoffCarryForget - the carry ended here (its
   state goes). The carrier's game: HandoffCarryRefusedHere - this game refused `body`'s carry hand-over and `carrier` still carries it
   (the announce pass's hold ends); HandoffCarryRefusedSweep - refusals whose carry ended go (the announce pass, each second);
   HandoffCarryHoldNote - the announce pass held `carrier` for `body` (counted, its first lines logged).
   T-1467 attempt 2: byCountdown 1 = the offer was triggered by the engine's countdown to put the copy carrier's squad away (its line says so). */
int HandoffCarryOffer(unsigned int body, unsigned int carrier, int byCountdown);
int HandoffCarryState(unsigned int body);
void HandoffCarryForget(unsigned int body);
int HandoffCarryRefusedHere(unsigned int body, unsigned int carrier);
void HandoffCarryRefusedSweep();
void HandoffCarryHoldNote(unsigned int carrier, unsigned int body);
/* a final leaver's NPC (handoff.cpp): the area receiver order asked in the leaver's place at the squad's decision position, without
   the receivers already passed over (k, first slot), and this game's take */
int HandoffGoneFirstReceiver(int goneSlot, unsigned int uid, const std::vector<int>& tried, int* firstOut, std::string* spotOut);   /* T-1586 T3438: *spotOut (may be 0) = the deciding spot, its source and each row's keep test, for the take's line */
int HandoffLeaseFirstReceiver(unsigned int uid, int mySlotAtDown, int rosterKnown, const std::vector<int>& inWorldAtDown, int* firstOut, std::string* spotOut, int* notKeepOut);   /* T-1586 gap 1 (F2563): the lease's ask - the leave's order asked in this game's place from the link-down edge's frozen map and roster */
void HandoffTakeGone(unsigned int uid);
void ReportHandoff();
// `playerteleport dx dz`: move the watched player by (dx, dz) with the engine's own placement - the harness's way
// to make the host's engine unload a sector while the client still holds it.
bool PlayerTeleport(float dx, float dz);
bool PlayerTeleportAbs(float x, float z);   // to an absolute world x,z (y kept)
// P25 fold 2 (T780, TEST): to x,z at height y, or (ground) at the terrain's height there (GroundTerrainHeightAt; refused, logged,
// when there is none). MAIN THREAD. PlayerTeleportGround = the same at the player's own x,z.
bool PlayerTeleportAbsY(float x, float z, bool ground, float y);
bool PlayerTeleportGround();
// T-1205 the admin toolbox's moves: one character this game owns to x, z (the terrain's height there, else y when haveY), focus = the
// camera follows. 1 moved (*yOut = the height), 0 refused or faulted, 2 knocked out (not moved). MAIN THREAD, engine writes allowed.
int AdminMoveCharacter(::Character* c, float x, float z, bool haveY, float y, bool focus, float* yOut);
// decision 2034: one character this game owns to x, y, z at the height given (the engine's teleport). 1 moved, 0 refused or faulted,
// 2 knocked out (not moved). MAIN THREAD, engine writes allowed.
int MoveCharacterAt(::Character* c, float x, float y, float z);
// T-1 B0 (TEST LEVER): `playerteleport peer` - the watched player to about 5 m from this game's copy of the other player's lead
// character (the copy that is its own squad's leader, else the lowest uid). 1 done (*out = "target uid=.. lead=.. dist=.."),
// 0 refused (*out = why), 2 no copy of the other player's characters loaded yet (the command waits and retries).
int PlayerTeleportPeer(std::string* out);
// par23b: the engine's own whole-character teleport (Character::teleport 0x5C9BF0) for ONE character - the same
// call PlayerTeleport makes, exposed for the packbuytest test lever. false = the call faulted.
bool TeleportCharacter(::Character* c, float x, float y, float z);
// `squadnudge dx dz`: move the first squad this instance owns by (dx, dz) - harness lever (T137: proves no transfer
// happens inside an overlap).
bool SquadNudge(float dx, float dz);

// T-1 B1 (owner decisions 104/110): THE SQUAD READER - plain memory reads under SEH, never Character::getSquad 0x790F70 (which
// CREATES a squad, or returns one of the wrong faction, when Character+0x658 is null) and never getSquadLeader 0x791FF0 (it
// WRITES +0xA8). Character+0x658 = ActivePlatoon* (null = no squad); ActivePlatoon+0x78 = Platoon*, whose +0x1D8 must point
// back at the ActivePlatoon; +0xA0 leader; +0x60 member array, +0x58 count; +0xB4/+0xB8/+0xBC the squad position the engine
// sleeps and wakes the squad by (its leader's); +0xE8 the player-squad flag (read as a byte). Read, decompile 2026-09-28.
const int kSquadViewCap = 64;
struct SquadView
{
    void* ap; void* platoon; ::Character* leader;
    ::Character* acting;                    // +0xA8 the engine's acting leader (written by getSquadLeader 0x791FF0 when +0xA0 cannot lead)
    int count;                              // the engine's member count
    int stored;                             // members[] filled (count capped at kSquadViewCap)
    ::Character* members[kSquadViewCap];
    float x, y, z; int posUsable;           // the squad position; posUsable = finite and not the untouched origin
    int playerFlag;                         // ActivePlatoon+0xE8 != 0 (read as the qword the engine compares - review L1)
};
int ReadSquadAt(void* activePlatoon, SquadView* out);   // 1 read; 0 not a squad (null / back-pointer mismatch); -1 faulted
int ReadSquadOf(::Character* c, SquadView* out);        // the same, from a character (+0x658)
void* SquadActivePlatoonOf(::Character* c);             // the verified ActivePlatoon*, 0 = no squad
::Character* SquadOwnerLeaderOf(void* platoon);         // ANY THREAD: the person the squad's slaves belong to (squadwriter.h SquadOwnerChoice); 0 = asleep, nobody, unread
int SquadMemberLive(::Character* c, void** platoon);   // T-1627 (T3716): 1 = c's squad reads awake and lists c (*platoon); 0 not; -1 fault
int SquadOfForHold(::Character* c, void** platoon, void** ap, int* isLeader);   // T-1552 TEST-ONLY hold: 1 = c's squad read (platoon, ap, c is its leader)
// The position that decides which game runs `c`: its squad's position when it is in a squad whose position is usable
// (1, *x/*z set); 0 = no squad or no usable position - the caller keeps the character's own position. The caller keeps its
// player-faction and stand-in short-circuits FIRST.
int SquadDecisionPos(::Character* c, float* x, float* z);
// T-164 B4-3 (M4): the same from an already-read squad (a trader squad with a home building: the home building's position).
int SquadDecisionPosAt(const SquadView& sv, float* x, float* z);
// T-1 B1 restructure (protocol 85): MSG_SQUAD_LEAD from the other game (src/common/squadlead.h) - the acting and formal leader its
// engine has for one of its squads and the members it runs there. The follow pass uses the acting leader AS IS; the formal leader
// becomes the copy squad's +0xA0 through the engine's own ActivePlatoon::setSquadLeader at the K2 safe point. MAIN THREAD (the drain).
void KeeperRestockArrive(const coopsquad::KeeperRestockMsg& m);   /* T-799 D4: MSG_KEEPER_RESTOCK arrived (session.cpp) - written at the safe point */
void ApplyRemoteSquadLead(const coopsquad::SquadLeadMsg& m, unsigned int sender);   /* M7a A1 build 1 [a1b1-hh1]: the book is keyed by the announcing game */
/* M7a A1 build 1 [a1b1-hh2], MAIN THREAD. HandoffRosterPending [review F1]: uid is still being handed on by this game - build 2: an open
   release, this frame's release batch or an XFER naming it awaiting its ACK (ReleasePendingHas; a ROSTER CHECK is answered PENDING). SquadLeadReannounce [review F7]: the squads this game runs whose last announcement went to one of a catch-up ask's sectors announce their leader again at the next pass (fold 1 [a1b1f1-hh0] [F5]).
   HandoffAckWrongSender: XFER_ACKs ignored because they did not come from the XFER's target slot [review F11]. */
bool HandoffRosterPending(unsigned int uid);
// PROBE-START: P119 - MAIN THREAD: an engine put-away of this game's own non-player person (NotifyDespawn, object whole); the frame's batch
// logged per squad at the next HandoffTick; a keep sample of the live squads every 10 s (log only)
void P119NotePutAway(unsigned int uid, const void* obj, const char* reason);
void P119Flush();
// PROBE-END: P119
void SquadLeadReannounce(const std::vector<int>& sectorKeys);
long long HandoffAckWrongSender();
void InstallLeadHooks();   /* T-1442 step 6: set-leader 0x790C00 and remove-member 0x794C00 note their squad after the original */
void* LeadDeadSquadOf(const void* character);   /* T-1442 step 6 review fold S3, ANY THREAD: the squad, read BEFORE the death call */
void LeadNoteDeath(const void* character, void* apBefore);   /* T-1442 step 6 review fold S3, ANY THREAD: the dead character and its squad noted after the death call */
void LeadNoteChar(const void* character, int dead);   /* T-1442 step 6, ANY THREAD (interlocked only): a knocked-out (0) / dead (1) character - its squad announced at the next frame */
void LeadNoteUidGiven(::Character* c);   /* T-1442 step 6 fix a, MAIN THREAD: the adoption sweep gave `c` its uid - its squad noted when `c` is the formal leader */
void SquadLeaderSafePointDrain();                       // K2 safe point (combat.cpp), 1 Hz inside
/* T-1 B3 restructure (protocol 89): a squad's money rides MSG_SQUAD_LEAD. MAIN THREAD, all of them. */
void SquadCatsSafePointDrain();                         // K2 safe point (combat.cpp): copy pots written, taken squads adopted
void SquadCatsAnnounceNow(void* keeper);                // the request road moved the pot of a squad whose leader this game runs
void SquadCatsNoteUndo(int kind, int shortfall);        /* F4 / T-1 B3 fold (M2, L1): 1 undone (shortfall: cats the pot could not give), 0 failed, 2 not the runner any more (nothing owed), 3 the pot changed */
std::string SquadCatsReport();                          // " squadCats[...]=..." for the [XFER] / [KEEPER] REPORT lines
// Owner 110: from the Faction::updateActivePlatoons 0x6BA810 pre-hook (towngen.cpp) - each of this faction's awake squads
// whose members are ALL copies of characters the other game runs, with one member on ground loaded here, gets its
// stay-awake timer (ActivePlatoon+0xB0) refreshed to 4.0 s. MAIN THREAD, once a second per faction.
void CopySquadKeepAwake(void* faction);
/* T-1008 fold (MED-2): 1 = the awake squad `ap` holds a live copy of another player's character (a member the uid table names, not mine,
   puppeted here - HasPuppet), 0 = none read, -1 = the squad does not read. MAIN THREAD, nothing allocated (handoff.cpp). */
int SquadHoldsLiveCopy(void* ap);
/* T-1356 review fold 1: 1 = a member of the awake squad `ap` stands where another game's published camera sees it (FightDetailPeerCamSees),
   0 = none read, -1 = the squad does not read. MAIN THREAD, nothing allocated (handoff.cpp). */
int SquadSeenByPeerCamera(void* ap);
}

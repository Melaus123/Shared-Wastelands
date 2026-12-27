// relations.h - P3 piece 2 (decisions 23/24): faction standings are one world.
// Each player's standing with every world faction is OWNED by that player's own game (the engine there computes it from
// what that player does; it is what that player's save carries). World-vs-world standings are the NOTEBOOK's table (par24, decision 48 - see WorldRel* below; they were the host's). The owner
// forwards every change the engine makes (post-call detours on the six changers + trust) and re-sends its owned entries
// as a snapshot on link-up, on a faction rename, on a world rebuild and on RELSYNC - there is NO periodic re-send (the
// "every ~30 s" this comment said until 2026-09-24 was never in the code; investigations/faction-relations.md); the other
// side writes them straight into its own relation entries (no engine notification, no echo) and refuses a pair it owns
// itself (rel1). Factions travel by stringID; a player faction travels as "@player:<name>", the peer faction as "@peer".
#pragma once
#include <string>
#include <vector>   /* par24 */
class Faction;
namespace coopown { struct FactionRec; }   /* mmo3 */
namespace swteam { struct PlayerSide; struct TeamRec; struct Delta; }   /* T-546 step 5 */
namespace coopcrime { struct CrimeRelEvent; }   /* MSG_CRIME kind 2 (src/common/crimewire.h) */
namespace coop {
void InstallRelations();
void RelationsTick();          // MAIN THREAD, every frame (cheap): link-up snapshot + the periodic re-send
void ReportRelations();
void SetRelationsOn(bool on);
void RelationsSendSnapshot();
void RelationsNoteRelayedDropped();   // M5a fold 1, MAIN THREAD: a relayed standing was dropped with no running world - a RELSYNC is owed
void RelationsForgetQueue();    // world teardown   // send my owned entries now (an event, e.g. my faction was renamed)
void ApplyRemoteRelation(const std::string& ownerSid, const std::string& otherSid, float relation, float trust, float trustNeg,
                         unsigned int flags, unsigned int reason);
// crime3: the wire sid of a faction as relations sends it (MAIN THREAD), and the local faction an arriving sid names.
std::string RelationsWireSid(::Faction* f);
// BETWEEN TWO PLAYERS there are two CHOICES (each player's own) and one STANCE IN EFFECT worked out from them
// (src/common/stancerule.h) - hostile if either chose hostile, ally only if both chose ally. Each engine is given the stance in effect.
// A reader asks for the one it means:
// RelationsTagLevel - the stance in effect as this game's engine reads it (the name tag's colour level): nametag::kFriendly /
// kNeutral / kHostile. MAIN THREAD.
int RelationsTagLevel(::Faction* mine, ::Faction* theirs, int* reads);   // *reads = 1 read, 0 not (neutral returned)
// RelationsStanceLevels - the two choices (mine -> theirs, theirs -> mine), nametag levels, kUnknown when unread: for what an owner
// allows on their own things. MAIN THREAD.
void RelationsStanceLevels(::Faction* mine, ::Faction* theirs, int* you, int* them);
// RelationsTabLevels - the PLAYERS tab's row: both sides, each with its team (a member's is its founder's), and the stance in effect.
void RelationsTabLevels(::Faction* mine, ::Faction* theirs, int* you, int* them, int* inEffect);
// ANY THREAD: the stance in effect is worked out again on the next tick (the teams moved).
void RelationsPlayerPairsDirty();
// store.cpp, around the engine's writing of a save: phase 0 the entries between players hold the owners' choices, phase 1 the stances
// in effect again, so a save never carries a stance in effect as a choice.
void RelationsSaveChoices(int phase, int onMainThread);
// T-942: another player's OWN choice towards this game's player (theirs -> mine), raw: the relation value and the flags (1 ally flag,
// 2 at war), with no team fold - for a player's box, body or building. 1 = read, 0 = not known here. MAIN THREAD -
// the same inserting accessor as above.
int RelationsTheirSideRaw(::Faction* theirs, ::Faction* mine, float* v, unsigned* flags);
// ANY THREAD: a count bumped each time a standing with this game's player faction on either side may have moved (a hooked
// changer, a write from the wire, a put-back) - the PLAYERS tab rebuilds its rows when it moves.
long long RelationsPlayerPairEpoch();
// T-947 fold 1, MAIN THREAD: player `slot`'s own side towards this game's player was written from the wire (a snapshot, a live
// change, a team write) in this world - cleared at world teardown (RelationsForgetQueue). Before it the standing is a save's.
bool RelationsTheirSideIn(int slot);
::Faction* RelationsFactionFromWire(const std::string& sid);
// MSG_CRIME kind 2. A by-event standing change this game's engine made on a world faction towards ANOTHER player's stand-in
// (FactionRelations::affectRelations 0x6B29D0; this game still puts that pair back - it is the other player's) goes to that
// player, whose engine makes the same event against its own faction. ApplyRemoteRelEvent: MAIN THREAD (the session drain),
// queued; RelationsEvApplyDrain: MAIN THREAD at the K2 safe point (crime.cpp CrimeApplyDrain), duplicates refused by (sender,
// seq). RelationsEvText: the counters for the [CRIME] REPORT; RelationsEvAppliedCount: events applied here.
void ApplyRemoteRelEvent(const coopcrime::CrimeRelEvent& e, unsigned int fromPeer);
void RelationsEvApplyDrain();
// A copy's own declareDead (worldstate.cpp detour_declareDead) runs inside this mark: the standing event 5 it raises is not this
// game's to make or to send (coopcrime::CopyDeathEvDecide). ANY THREAD (a thread-local flag); returns the previous mark.
int RelationsCopyDeathMark(int on);
std::string RelationsEvText();
long long RelationsEvAppliedCount();
// P079 (rel2, read-only probe): logs one faction's standing with this game's player faction and with the peer faction, both
// directions. MAIN THREAD. Returns the command status.
std::string RelationProbe(const std::string& sid);
// ally1 (T343): `relation <a> <b>` - both directions of one pair (@me, @peer or a stringID). MAIN THREAD.
std::string RelationPairProbe(const std::string& a, const std::string& b);
// TEST-ONLY `relation change crime|war|peace <faction stringID or name>`: the engine's own changer on an NPC faction and this
// game's player faction as the engine's roads call it (crime: the faction's relations towards this player; war / peace: this
// player's relations towards the faction); `relation of <faction>`: read-only, that faction's standing with every player here.
// MAIN THREAD.
std::string RelationChangeLever(const std::string& kind, const std::string& faction);
std::string RelationOfProbe(const std::string& faction);
::Faction* RelationsNpcFaction(const std::string& key);   /* MAIN THREAD: a world faction here by its stringID or its name, never a player's; 0 = none */
// ally1 (T343): `ally on|off` - MY "mine -> stand-in" relation to 100 / back, through the engine's setRelation. MAIN THREAD.
std::string AllySet(bool on);
// relate1: `relate <target> ally|neutral|hostile` - MY "mine -> stand-in" relation to +100 / 0 / -100 through the engine's
// setRelation; refused for any target that is not another player's faction (met this session, or carried by the save). `ally on|off`
// stays as the alias. MAIN THREAD.
std::string RelateSet(const std::string& target, const std::string& level);
// T-546 step 4: this game's side towards player `slot` (mine -> that player's faction, met this session or carried by the save):
// 1 = read into *v, 0 = not readable here now (no world, no faction of that player, or the entry would not read). MAIN THREAD.
int RelationsMineTowards(int slot, float* v);
// T-546 step 4, THE PIN: this game's side towards teammate `slot` set to ally (+100) through RelateSet's road (setRelation,
// forwarded) when it reads below the pin. 1 written, 0 already at the pin, -1 not readable now, -2 the relate road refused (*why
// says which). *before = the value read.
// MAIN THREAD.
int RelationsPinAlly(int slot, float* before, std::string* why);
/* mmo3: MAIN THREAD. The player faction row (name, platoonIDs, standings both ways with every NPC faction, and the
   choices both ways with every other player - this player's own is in no save) read for the pp.faction record, and laid back after a load (setRelation 0x6B4A30 + direct trust stores; platoonIDs never steps back). */
bool RelationsOwnRecord(coopown::FactionRec* out, std::string* why);
bool RelationsOwnRestore(const coopown::FactionRec& rec, std::string* why, std::string* detail);
/* T-1580 (F2548 a), ANY THREAD (SEH): this player's rank in the faction of a Dialogue's own character (+0x150) - read before a line's
   actions run (hire.cpp DoActionsWithLocks); read again by faction after them; a move marks the pp.faction record due. */
int RelationsRankOfDlgPod(void* dlg, void** fac, int* rank);
int RelationsRankOfFactionPod(void* f, int* rank);
void RelationsRankMoved(void* f, int before, int after);
/* T-1580 piece 2: MAIN THREAD. The player faction's 'known' set looked at once a second: > 0 = NPC factions met since the last
   look (the pp.faction record is due); Forget = the next look only takes the set as it is (a new world). The REPORT line. */
int RelationsKnownTick();
std::string GlobalTrustCommand(const std::string& args);   /* T-1580 TEST-ONLY (DEV build) `globaltrust set <value> | get` - this player's faction's global trust. MAIN THREAD */
void RelationsKnownForget();
void ReportFactionKnown();
/* T-546 step 5, SHARED STANDING (src/common/teamstanding.h; the record: teamwire.h TeamRec). MAIN THREAD.
   RelationsNpcRecordOf: player `slot`'s standing with every NPC faction, both directions - this game's own (slot = this game's,
   or -1) or that player's faction here. RelationsTeamSet: those rows written onto this game's own faction outright as the
   TEAM's write (a departure's NPC standing put back). RelationsPlayerSides: this game's side towards every other player's
   faction here (value and flags), by slot. RelationsMineTowardsFull: one of them.
   RelationsSetMineTowards: this game's side towards player `slot` set to `v` and `flags` (< 0: the ally flag cleared below the
   ally line) - asTeam = the team's write (team reason), else an ordinary row (that player's game shows its sentence); never
   this game's own change. 1 written, -1 no faction of that player here (this world's faction list read; nothing to write),
   -2 the setter raised, -3 not writable now (no world, an engine address missing, or the entry would not read).
   RelationsTeamApplyRecord: the team's record written onto this game's faction (every NPC direction it holds; the stance
   towards every player not in `teammates`), the base for this game's own changes set from it.
   RelationsTeamCollect: the worker threads' changes drained, then this game's own changes since the base - NPC pairs as
   differences, the players whose side this game's own engine or player moved; RelationsTeamUncollect: a gather not sent put back.
   RelationsTeamForgetBase: the world is going, or this game left its team - no base until the record is written again.
   RelationsTeamDropSideMarks: the marks of this game's own side towards these players not gathered yet dropped (players who
   have just left this game's team: the pin's own writes are never their team's stance); the number dropped.
   RelationsSideOwnNo: the number of this game's latest own change of its side towards player `slot` (0 = none since start);
   RelationsSideNoNow: the latest number given (each own side change takes the next). */
bool RelationsNpcRecordOf(int slot, coopown::FactionRec* out, std::string* why);
bool RelationsTeamSet(const coopown::FactionRec& rec, std::string* why, std::string* detail);
void RelationsPlayerSides(std::vector<swteam::PlayerSide>* out);
int RelationsMineTowardsFull(int slot, float* v, unsigned* flags);
int RelationsSetMineTowards(int slot, float v, int flags, bool asTeam, float* before, std::string* why);
bool RelationsTeamApplyRecord(const swteam::TeamRec& rec, const std::vector<int>& teammates, std::string* detail);
void RelationsTeamCollect(std::vector<swteam::Delta>* npc, std::vector<int>* sideSlots);
void RelationsTeamUncollect(const std::vector<swteam::Delta>& npc);
void RelationsTeamForgetBase();
int RelationsTeamDropSideMarks(const std::vector<unsigned>& slots);
unsigned long long RelationsSideOwnNo(int slot);
unsigned long long RelationsSideNoNow();
void RelationsTeamBaseFromRec(const swteam::TeamRec& rec);   /* the founder's SEED as the base until its first record is written */
bool RelationsTeamBaseValid();
std::string RelationsTeamText();   /* the shared-standing counters for `team show` */
long long RelationsTeamEventSkipped();   /* T-546 (owner 512), ANY THREAD: standing changes by event between two team factions not passed to the engine */
/* par24 (parity P24; src/common/worldrelwire.h): WORLD-VS-WORLD standings (no player faction and no stand-in on either side)
   are the NOTEBOOK's table, not the host's: a WELCOME empties this game's copy (WorldRelTableReset), WORLD_REL rows fill it
   (WorldRelNoteRows, store.cpp's drain), the K2 safe point writes them into the engine and, once per world, offers the pairs
   this save holds that the table lacks (WorldRelSafePointDrain); this game's own engine changes go up on the tick. MAIN THREAD. */
void WorldRelTableReset();
void WorldRelNoteRows(const std::vector<char>& payload);
void WorldRelSafePointDrain();
std::string WorldRelCommand(const std::string& args);   /* TEST-ONLY verb `worldrel [set <a> <b> <v> | test | get <a> <b>]` */
}

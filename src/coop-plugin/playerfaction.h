// playerfaction.h - P3 piece 1 (decision 23): each player is their own faction.
// The sender's own PLAYER faction never travels by name (both games' player factions are called "Nameless" by default, so
// a name lookup on the receiver landed the peer's characters in the RECEIVER's player faction - the overlapping player
// cards decision 23 removes). It travels as "@player:<name>" and resolves here to the PEER faction: a runtime faction
// (id "coop-peer") this game creates on first use, named after the peer's own faction name.
#pragma once
#include <string>
#include "../common/panelcap.h"   /* T-1501 part 2: panelcap::Seen - the TEST-ONLY panelshow lever's faction line */
class Faction;
namespace coop {
std::string WireFactionName(::Faction* f, bool sending = false);   // what a SPAWN carries for f (sender side): "@slot:..." for mine, else FactionKey; sending: built for a SPAWN (counted, logged)
::Faction* ResolveWireFaction(const std::string& wire);    // receiver side: "@slot:..." -> that player's faction (a stand-in, created), else FindFactionByKey
int WireFactionStandIn(const std::string& wire);   // T-1008, MAIN THREAD, read-only: 1 = a copy SPAWNed under this wire faction is made in a stand-in faction (ResolveWireFaction's road, nothing created), 0 = not
std::string FactionKey(::Faction* f, bool* isCode = 0);    // factionkey.h: an NPC faction's stringID (*isCode true), a player's faction's name - ANY THREAD where getName is
::Faction* FindFactionByKey(const std::string& key);       // factionkey.h: an NPC faction by stringID, else the faction of that name, else an NPC faction by its record's name - MAIN THREAD
std::string RekeyFactionKey(const std::string& key);       // factionkey.h: a world-store row's key, an NPC faction's name replaced by its stringID - MAIN THREAD
bool IsPlayerFaction(::Faction* f);                        // this game's own player faction (Faction+0x250 PlayerInterface* != 0)
bool IsPeerFaction(::Faction* f);
bool AnyPlayersFaction(::Faction* f);                      // any player's faction: this game's own, a stand-in, or a stand-in record a save carries (an unreadable kind counts as a player's)
::Faction* LocalPlayerFaction();
bool PeerFactionExists();
::Faction* PeerFactionAny();   /* pvp1 (review-pvp1 4): MAIN THREAD - the peer faction created here, else a `coop-peer` a loaded save carries, else 0 */   /* Z1-b: MAIN THREAD - the peer faction created here, or a `coop-peer` the loaded world already has */
::Faction* PeerFaction();                                   // the peer faction created here, 0 if none yet                            // this game's own player faction (0 before a game is loaded)                          // the peer faction created here (0 if none yet)
void ReportPlayerFaction();
void PlayerFactionTick();        // MAIN THREAD: my faction's name vs the last seen - a rename is the standings event
void ResetPlayerFactionState();   // on a game (re)load: the engine freed the factions
/* stand1 (docs/design-profiles1.md s2 Required 1-4): ONE stand-in per player SLOT, record id coop-p<slot>, named after that
   player's faction. IsPeerFaction is now "ANY player's stand-in"; PeerFaction / PeerFactionAny / PeerFactionDisplayName are
   "the one other game on the session link" (its slot learned from its wire names). */
int  MySlotForWire();                         // ANY THREAD: my notebook slot (StoreMySlot, else the last one this process was given); -1 none
int  LinkPeerSlot();                          // the slot the one other game on the session link announced in its wire names; -1 unknown
void NoteLinkPeerSlotAnnounced(int slot);     // M5b, MAIN THREAD: the session peer said its own slot (MSG_PEER_SLOT) - the only way LinkPeerSlot is learnt now
void PlayerFactionOnLinkDown();               // M5b fold 1, MAIN THREAD: the session link's DOWN edge (SessionOnLinkDown / leaving a live link) - LinkPeerSlot is forgotten
int  WireSenderSlot();                        // M5b, MAIN THREAD: the slot of the game whose names are being resolved - the relayed stamp, else the session peer's; -1 unknown
void SetWireRelayedSender(int slot);          // M5a fold 1, MAIN THREAD: the wire names being resolved came THROUGH THE NOTEBOOK from this slot (-1 = the session road)
int  StandInRecordSlot(::Faction* f);         // inv4 fold, ANY THREAD: the slot a faction's record id "coop-p<n>" names (table or not); -2 coop-peer, -1 other, -3 unreadable
int  StandInSlotOf(::Faction* f);             // ANY THREAD: a stand-in's slot (one created or reused here); -1 for anything else
::Faction* StandInForSlot(int slot);          // MAIN THREAD: that slot's stand-in (created or reused here), 0 if none yet
unsigned int StandInRegistrations();          // MAIN THREAD: how many times a stand-in was put in the table (only rises) - a new value = a stand-in appeared or changed
const int kStandInTableCap = 32;              // T-356: the stand-in table's bound (one per player slot this world has seen)
int  StandInList(int* slots, ::Faction** out, int cap);   // T-356, MAIN THREAD: every stand-in in the table (slot, faction), at most cap; the count
bool LegacyPeerFactionExists();              // MAIN THREAD: the loaded world carries a protocol-67 "coop-peer" faction (asked by id)
::Faction* LegacyPeerFaction();              // T-1391 A2 fold 1, MAIN THREAD: that faction (asked by id), 0 = none
bool StandInExistsForSlot(int slot);          // MAIN THREAD: ... or a coop-p<slot> record the loaded world already carries
int  MakeAreaWriterStandIn(int slot, std::string* detail);   // MAIN THREAD, engine writes allowed: a placeholder stand-in "Player <slot>" for a player not seen here yet; 1 made, 0 one exists, -1 not made (*detail why)
::Faction* OwnerFactionForSlot(int slot, bool makePlaceholder);   // MAIN THREAD: my number -> my player faction; another -> its stand-in; makePlaceholder: a save's coop-p<slot> enters the table, else a placeholder is made; 0 none
int  StandInIsPlaceholder(int slot);            // MAIN THREAD: 1 that player's stand-in is a placeholder its player has not named yet, 0 named, -1 not in the table
int  MakeLoadStandIn(int slot, std::string* detail);   // MAIN THREAD, engine writes allowed, while a save loads: the placeholder stand-in a record of the save names (this game's number may be unknown); 1 made, 0 one exists, -1 not made (*detail why)
::Faction* StandInRecordFaction(int slot);      // MAIN THREAD, read-only: the faction a loaded world carries under coop-p<slot> (table or not), 0 none
std::string StandInDisplayName(::Faction* f); // MAIN THREAD: a stand-in's name as this game shows it ("" for anything else)
int  StandInAnyAnyThread();                   // P26s6 fold 1, ANY THREAD: 1 = at least one stand-in (coop-p<n>) is in the table (32 pointer reads)
bool IsStandInFaction(::Faction* f);          // stand1 fold (2b), ANY THREAD: IsPeerFaction, or the protocol-67 `coop-peer` faction this world carries (pointer compare)
void NoteHeldForSlot();                        // stand1 fold (1d), ANY THREAD: a co-op send waited because this game has no slot yet (released by PlayerFactionTick)
::Faction* PeerFactionForTest(const std::string& name);
std::string PeerFactionDisplayName();   /* tags1, MAIN THREAD: the peer faction's name as this game shows it ("" when there is none) */
void PlayerFactionWorldAnswer(int verdict, unsigned num, const std::string& asked, const std::string& name);   // T-368, MAIN THREAD: the world gave profile num's faction another name (coopprof::kFacBack / kFacMoved / kFacDefault / kFacKeep) - applied (and acknowledged) by PlayerFactionTick
void PlayerFactionWorldAnswerForget();   // T-368, MAIN THREAD: a new pick or a leave drops an answer not applied yet
void InstallLoadRaidStandInHook();   // T-1477 A1: the war manager's load is hooked - a running raid's missing stand-in target gets its placeholder before the game's lookup
void InstallFactionNameHooks();   // T-368: the FACTION tab's name box refuses a name another profile of this world holds (Kenshi's own box)
std::string PlayerFactionShownDisplaysText();   // MAIN THREAD: the engine's own faction displays' counters (built, changed) for the teamshown lever
// T-1501 part 2 TEST-ONLY panelshow (command_channel.cpp, DEV build), MAIN THREAD: the character panel builds for `character` are
// watched - its faction's own name read at the arm, the faction line those builds join kept (src/common/panelcap.h); End hands back
// what was seen and the builds counted, and stops watching (1 = the faction name had read).
void PlayerFactionPanelCaptureArm(void* character);
int PlayerFactionPanelCaptureEnd(panelcap::Seen* seen, long long* builds);
#ifdef SW_DEV_BUILD
// TEST-ONLY panelshow goal (command_channel.cpp), MAIN THREAD: Arm watches the goal lines the info panel builds for `character` (a
// [PF] panelgoal line at each change and once a second) and left-clicks him as the player does (1 = made); End stops and hands back what
// was seen.
int PlayerFactionPanelGoalArm(void* character, unsigned int uid);
void PlayerFactionPanelGoalEnd(panelcap::GoalSeen* seen);
#endif
bool RenameMyFaction(const std::string& name);              // 'renamemyfaction <name>': Faction::setName + renameRecord on this game's player faction   // the 'peerfaction <name>' verb: create/rename it without a peer (T159)
}

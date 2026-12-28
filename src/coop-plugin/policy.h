// policy.h - E36 / decision 40 (approved 2026-09-04): THE BASE ACCESS POLICY.
//
// Decision 40 splits two things this project used to run together:
//   AUTHORITY - which game APPLIES a change to a building. Decision 38 part 3: the game holding that patch of
//               map, never the owner, so a base stays usable after its owner logs off. Built in P6e (E22c).
//   ACCESS    - who is ALLOWED to make the change. That is this file, and it is a hosting option on the whole
//               session rather than a property of any one building.
//
// The three modes, verbatim from decision 40:
//   shared - any player may use any player-built box. The co-op default.
//   owner  - only the owning player's faction. Compared BY THE FACTION'S STRING ID, because the engine's own
//            ownership test (Faction+0x250 `isPlayer`) answers "a player faction" and cannot tell two player
//            factions apart at all (build/read-locks.md 1.5).
//   locked - the owner may use it; every other player falls through to THE ENGINE'S OWN lock-and-pick
//            behaviour, which is what a stranger's box already does in single-player. No plugin refusal.
//
// WHO HOLDS THE VALUE. The notebook process (SharedWastelandsServer.exe, options.txt) - see store.h's StoreSendOption and
// store.cpp's MSG_OPTIONS handler, which is the ONLY writer of it on this side.
#pragma once
#include <string>

namespace coop {

// The option, as this game currently knows it. kPolicyUnknown is NOT a synonym for kPolicyShared: it means no
// notebook process has said anything yet, and the first request judged under it says so in the log.
enum { kPolicyUnknown = 0, kPolicyShared = 1, kPolicyOwner = 2, kPolicyLocked = 3 };

// PRELOAD, MAIN THREAD: the three hooks `shared` needs - OwnedByAPlayerFaction 0x546340 (what a CLICK does)
// and the two getMouseCursor bodies 0x546C30 / 0x547010 (what the CURSOR says it will do). The first is scoped
// to UseableStuff::getDefaultTask's own two call sites by return address; the other two are pure return-value
// remaps. See policy.cpp for the addresses, the enum values and where each came from.
void InstallPolicy();
// MAIN THREAD, from playerfaction.cpp the moment the `coop-peer` stand-in faction exists (created or reused).
// Caches the pointer the hook compares against and emits PROBE P028 once.
void PolicyNotePeerFaction(void* faction);
// ANY CALLER. `building` is a Building* (a UseableStuff for a storage box); `requesterFactionSid` is the
// faction string id of whoever is asking, as THIS game knows it - use PolicyRequesterSid to get it.
bool BasePolicyAllows(void* building, const std::string& requesterFactionSid);
// The requester's faction string id.
//
// WHO IS ASKING IS A PROPERTY OF THE CALL PATH, NEVER OF A NUMBER (review-p6h HIGH-1). `local` is true only on
// this game's own pre-send check; every request that arrived over the wire passes local=false and the peer id
// it came from. The old signature read `uid == 0` as "me", but the transport gives peer id 0 to THE HOST
// (net/transport.h:127, net/enet_transport.cpp:173), so on a client game every request from the host was being
// judged as if the local player had made it - `owner` and `locked` did not restrict the host there at all.
// `requesterPeer` is carried for the log and for the day there is a third player; today every remote requester
// is the one `coop-peer` stand-in, because that is the only peer identity this game's zone translator mints.
std::string PolicyRequesterSid(unsigned int requesterPeer, bool local);
// P028's answer: 1 = the stand-in IS a player faction (so `locked` cannot lean on the engine and refuses at the
// plugin level instead), 0 = it is not, -1 = never observed.
int PolicyPeerIsPlayer();
/* T-1199 (owner 1480; fold 1): 1 = under Owner only this door is another non-teammate player's, it is locked and this game's player opens
   it - the open is refused (cooptake1::DoorOpenRefuse). applying: this game's door applier / the purchase replay is opening it;
   openerMine: the opener is this game's player (doors.cpp); locked: the door's lock at that moment (doors.cpp DoorsLockShuts).
   ANY THREAD (pointer compares, guarded record-id reads, the team table's any-thread copy). */
int PolicyDoorOpenRefused(void* door, int applying, int openerMine, int locked);
/* T-1199 fold 1 (design B): 1 = under Owner only `obj` is another non-teammate player's box or machine with inventory (not a character,
   not an ore rock) - its loot window is not opened (cooptake1::OpenRefuse); *slot = that player's slot (-1 unread). ANY THREAD (as
   PolicyDoorOpenRefused): the take gate (items.cpp) and the pick-lock order (build.cpp) ask it too. */
int PolicyBoxOpenRefused(void* obj, int* slot);
/* T-1704 (owner 2251): 1 = under Owner only `attacker` is a player's character outside the team of the player who owns `piece` (a wall,
   door or gate; a door answers with its building's owner) - its blow does no damage (cooptake1::BlowRefuse); the two players' slots
   (-1 unread). Judged by the setting at the call. ANY THREAD (as PolicyDoorOpenRefused). */
int PolicyBlowRefused(void* attacker, void* piece, int* attackerSlot, int* ownerSlot);
/* that refusal counted, and one line per attacker and piece. job: 0 a blow at a hit hook, 1 the bash job ended before its blow (taskEnd:
   what the end-flag write found, cooptake1::kT1DoorTask*). ANY THREAD. */
void PolicyBlowRefusedNote(void* attacker, void* piece, int attackerSlot, int ownerSlot, int job, int taskEnd);
#ifdef SW_DEV_BUILD
/* TEST-ONLY: the right-click menu built on obj and closed again - the engine's list and the list shown. MAIN THREAD. */
std::string PolicyTestMenuLists(void* obj);
#endif
/* T-1199 fold 2 TEST-ONLY: 1 = obj (not a character) is owned by another player's faction, whatever the policy and the team; *slot =
   that player's slot (-1 unread). MAIN THREAD. */
int PolicyObjOtherPlayer(void* obj, int* slot);
// MAIN THREAD: the engine has torn the world down and freed the factions - forget the stand-in's address and
// re-arm P028 for the next world.
void PolicyForgetPeerFaction();
// PROBE P029 (review-p6m HIGH-1's open leg): WHICH CONCRETE CLASS a building is, so a run can say whether a
// player's storage box is a StorageBuilding (whose getDefaultTask is the constant 0x1A, with no ownership term
// in it at all - so the `shared` click gate never applied to one) or a UseableStuff (the one class the gate
// does reach). See policy.cpp for the vtable table these answers are read against.
//
// ANY THREAD, both of them; neither allocates, locks or calls an engine function.
//   PolicyVtableRvaPod   TOUCHES THE OBJECT - call it only where the building is known live (a detour, not a
//                        deferred drain). Returns the vtable pointer minus the module base, or 0 if that could
//                        not be read or does not lie inside this module.
//   PolicyClassNamePod   TOUCHES NOTHING BUT THE IMAGE - it walks the RTTI from the RVA, so it is safe to call
//                        long after the building is gone. Writes `.?AV<ClassName>@@` into `buf` and returns 1,
//                        or leaves `buf` empty and returns 0 when the walk is not cheaply readable.
unsigned int PolicyVtableRvaPod(void* obj);
int PolicyClassNamePod(unsigned int vtRva, char* buf, int cap);
std::string PolicyReport();   // the " basePolicy[...]" tokens for the [STORE] REPORT line
// T-546 step 4 (decision 481): a TEAMMATE's buildings open to this game's player whatever the policy - the request gate
// (BasePolicyAllows: allowedMember), the click sites, the door panel and both cursors answer "this player's own" for a building
// whose owner shares this player's team (team.h's any-thread index). The `team access <slot> [class]` lever: that player's
// nearest loaded building (RTTI class name containing `cls`, when given) met as a click and a hover meet it - its own
// getDefaultTask and getMouseCursor called through the engine's dispatch, so the hooks answer and count - plus the request
// gate's judgement, not counted; one [TEAM] access line. MAIN THREAD. Returns the status.
std::string PolicyTeamAccessProbe(int ownerSlot, const std::string& cls);
// T-1241 (decision 1487 a) TEST-ONLY, READ-ONLY: the cursor this game's hover would show on `building` (any class), with its
// owner faction, whether the mod answers it as this player's own (the OwnedByAPlayerFaction hook at the hover's sites) and the
// engine's reads (swaccess::BoxHoverCursor). Nothing is called that writes; no counter moves. false = not read (*text says why).
// MAIN THREAD.
bool PolicyBoxHoverRead(void* building, std::string* text);
// T-1619 TEST-ONLY: `cursortest open <key> select` - the window call a left click on a world node makes (detour_BuildingOnSelect's
// NodeWindowPod, ForgottenGUI's building window, under its fault guard); nothing else is called. 1 called (*win = what it
// returned), 0 the call faulted, -1 not called (an address row missing, an implausible building, or not the main thread). MAIN THREAD.
int PolicyNodeWindowOpen(void* b, void** win);
// T-546 step 4b: MAIN THREAD - this game's teammates' factions (at most 16; 0 / n = 0 = none) for the box stub, which lets a
// teammate's box clicked as this player's own take the loot road in PlayerInterface::buildingSelected's inline owner test. Each cell
// is written only when it changes.
void PolicyTeammateFactions(void* const* facs, int n);
// T-923: the near-town owner stub's hits (a teammate's town forgotten by the build cursor's "too close to another town" rule as
// a player's own), -1 while the stub is not patched; *why (may be 0) gets the install answer. Any thread.
long long PolicyNearTownHits(const char** why);
// T-1240 (T2039 LEG R): the house owner stub's teammate-match count, -1 while it is not patched (*why, may be 0, the install
// answer); and the factions its cells hold now (at most cap, the count returned). Any thread.
long long PolicyHouseOwnerHits(const char** why);
int PolicyHouseOwnerCells(void** out, int cap);
// The wall mount stub's hits (the build cursor put this player's turret or lamp on a teammate's wall; one per look, not per piece), -1
// while it is not patched; *why (may be 0) gets the install answer. Any thread.
long long PolicyMountWallHits(const char** why);
#ifdef SW_DEV_BUILD
// TEST-ONLY: what the code standing at the cursor's wall owner test answers for a wall of `faction` now (the engine's bytes, or the stub
// with its cells): 1 = the wall takes the piece, 0 = refused, -1 = it could not be asked. MAIN THREAD.
int PolicyMountWallAsk(void* faction);
#endif
// T-968: MAIN THREAD - every other player's faction on this game (the stand-in table, an old save's coop-peer and each coop-p<n>
// record the loaded world carries for another slot; 0 / n = 0 = none) for the foliage stub, which keeps near another player's
// outpost copy the avoid-towns world objects the owner's game keeps. Called at each change; a faction keeps its cell while it
// stays, and each cell is written only when it changes.
void PolicyStandInFactions(void* const* facs, int n);
// T-968: ANY THREAD (the area read's detour) - the factions in the foliage cells, at this world generation's first call only
// (remembered for the REPORT token foliageCellsAtFirstAreaRead); -1 at every later call of the same generation.
int PolicyFoliageAreaRead(long worldGen);
// T-923: the grouped placement confirm's player-town stub's hits (a teammate's outpost town taken as the group's town), -1 while not
// patched; *why (may be 0) gets the install answer. Any thread.
long long PolicyGroupTownHits(const char** why);
// T-923: the slot of a CURRENT teammate whose faction `faction` is (its stand-in, or the coop-p<n> faction a save carries -
// StandInSlotAnyPod; the team from this game's copy of the team table, TeamSameAnyThread); -1 for any other faction, this game's
// own, or while this game's player is in no team. ANY THREAD.
int PolicyTeammateSlot(void* faction);
// The slot of another player whose faction `faction` is (their stand-in here, or the coop-p<n> faction a save carries); -1 for any other
// faction and for this game's own. ANY THREAD.
int PolicyOtherPlayerSlot(void* faction);
// T-923 review LOW 6: 1 = notebook slot `slot` (a SHOW row's owner) is this game's player's CURRENT teammate (the team table), 0 = not.
int PolicyTeammateSlotIsMate(int slot);
// T-923: this game's current teammates' factions (the cells PolicyTeammateFactions keeps, each checked again with
// PolicyTeammateSlot), at most cap; 0 while this game's player is in no team. MAIN THREAD (the cells are written there).
int PolicyTeammateFactionList(void** out, int cap);
// T-1242: 1 = a research bench (its vtable +0x4B0 slot is ResearchBuilding::operate, row ResearchOperate, one E9 stub followed), 0 = not,
// -1 unreadable / no row. Read-only. ANY THREAD.
int PolicyIsResearchBench(void* b);
// T-546 step 4b: the `team click <slot> [class]` lever - a real click (the engine's own buildingSelected) on that player's nearest
// loaded building; one [TEAM] click line with the hook counters that moved. MAIN THREAD. Returns the status.
std::string PolicyTeamClick(int ownerSlot, const std::string& cls);
// T-1079 TEST-ONLY: the same real click on a named building (buildingSelected, the click byte set for the call and put back; the order
// goes to whatever this player has selected). 1 called (*answer = its bool, *byteWas = the click byte before), 0 the call faulted,
// -1 no world / no address row / not a readable object, -2 no player interface, -3 the building's position unread. MAIN THREAD.
int PolicyClickBuilding(void* building, int* answer, int* byteWas);
// T-1191 TEST-ONLY: the player's LEFT click on a named building, as the game makes it - buildingSelected with the left-release byte
// (+0x2F1) set and the right-release byte (+0x2F3) clear for the call, both put back (its tail hands the building to the select call
// 0x7F8460; the building's select virtual opens its own inventory window when its faction has a player interface). 1 called
// (*answer = its bool), 0 faulted, -1 / -2 / -3 as PolicyClickBuilding. *leftWas / *rightWas: the two bytes before; *selected: the
// building is the interface's selected object afterwards (-1 unread); *gate: built and its faction has a player interface (the
// select virtual's own test, -1 unread). MAIN THREAD.
int PolicyLeftClickBuilding(void* building, int* answer, int* leftWas, int* rightWas, int* selected, int* gate);
// T-1191 TEST-ONLY: what the building's faction reads on this game, as one piece of text (rcgive::BFacText): its name and id, its own
// faction field set or empty ("nofac"), this game's player faction or not, its player-controller field, its stand-in slot, the
// finished byte, and the select gate's answer from those two inputs. Reads only. MAIN THREAD.
std::string PolicyBuildingFactionText(void* building);
// T-546 step 7: the `team orders <slot>` lever - for this game's own first character and that player's first character: the engine's
// PlayerInterface::isEnemy, the interaction menu the engine builds on it (the list made and the list shown) and the right-click
// handler as a hover; one [TEAM] orders line. MAIN THREAD. Returns the status.
std::string PolicyTeamOrders(int slot);
// T-1406 TEST-ONLY lever `team invitemenu <slot>|npc [click]` (npc = slot -1: the nearest loaded NPC): the engine's interaction menu
// built on that player's first loaded character here, whether it shows 'Invite to faction' and its word; `click` takes the menu's own click road with the entry's number (the click
// hook sends the PLAYERS tab's invitation and closes the menu). One [INVITE] TEST-ONLY line. MAIN THREAD. Returns the status.
std::string PolicyInviteMenuTest(int slot, bool click);
// T-1167 piece 1 TEST-ONLY lever `tradetest order <targetUid> [actorUid] | status | press accept|cancel`: order 26 given through the
// engine's own giveOrder so the trade pre-check decides as for a click; the TRADE window's state read back; its buttons fired as a
// click. MAIN THREAD (the command channel). Returns the status.
std::string PolicyTradeTest(const std::string& args);
// T-805: `faction` (a building's owner) is the faction of a player who shares this game's player's team - the test the cursor hooks
// make (false while this game's player is in no team). ANY THREAD.
bool PolicyTeammateFaction(void* faction);
// T-942 (owner 1187 a, 1188, 1189 a): MAIN THREAD, every frame (cheap: it compares a few numbers) - the kit table of every other
// player's faction on this game, each judged teammate / friend allowed / friend refused / stranger (src/common/thingaccess.h), judged
// again when the team, a standing between players, the base-access option or this game's slot changes. The stealing decision, the
// item hover cursor, the trade / loot window choice and the box click read it.
void PolicyKitTick();
// T-942: the class of `faction` in the kit table (swaccess::Who: own by its PlayerInterface, else the table's row, else not a
// player). ANY THREAD.
int PolicyKitClassOf(void* faction);
/* T-1623 [STEAL] take (src/common/reportlog.h): the steal-flag hook's answers given on the MAIN THREAD - how many so far
   (PolicyStealSeenCount, -1 off the main thread; the item hooks compare it across the engine's move), and the last one: *answer the
   answer the move used (1 stealing / 0 not), *engine the engine's own, *cls the pair's thing-access class (swaccess::Who, -1 not
   judged), *slot the player slot of the side that class names (-1 none). 1 = an answer was seen. MAIN THREAD. */
long long PolicyStealSeenCount();
int PolicyStealSeen(long long* n, int* answer, int* engine, int* cls, int* slot);
// T-1222 (owner 1444): 1 when the live building is a world resource node (an ore rock: coopown::WorldNodeOf on its own reads, no
// build record), else 0. Defined in build.cpp (BdWorldNodeLive). Guarded reads only - ANY THREAD.
int WorldNodeLiveAnyThread(void* b);
// T-1571: 1 when an item moved between the character `mine` and `building` is no trade whatever shop is open (swaccess::MoneyPairFree:
// `mine` is this game's own player's, `building` a current teammate's or a rock, and the pair hook is in), else 0. MAIN THREAD.
int PolicyMoneyFreeMove(void* building, void* mine);
long long PolicyMoneyTraderFound();   // times the open shop was found among all windows where the engine's one pair did not name it (the report's traderFound)
int PolicyMoneyFreeBox(void* building, void** fac);   // the building's half of it alone: a current teammate's, or a rock; *fac = its owner's faction
#ifdef SW_DEV_BUILD
// T-1222 TEST-ONLY lever claimskip (DEV build): 0 = off (the claim skip does not act - the engine claims a mined rock for the
// miner's faction, as single player), 1 = on (normal), -1 = show. One [MINE] claimskip line; returns 1 while the skip acts.
// Defined in build.cpp. MAIN THREAD.
int ClaimSkipLever(int set);
// TEST-ONLY lever campgive (DEV build): 0 = off (the load may give a camp's piece the outpost that covers it, and a piece a player was
// given stays so), 1 = on (normal), -1 = show. One [CAMP] campgive line; returns 1 while both act. Defined in build.cpp. MAIN THREAD.
int CampGiveLever(int set);
// TEST-ONLY lever camplink (DEV build): 1 = on (each area save writes its camp pieces with a town link no game here has, as another
// game's numbering leaves it; the standing pieces keep theirs), 0 = off (normal), -1 = show. One [CAMP] camplink line, and one per area
// saved. Defined in camp.cpp. MAIN THREAD.
int CampLinkLever(int set);
// TEST-ONLY lever camplist (DEV build): n > 0 = a camp's piece list this game writes is cut at n, and a list of n counts as cut; 0 = off
// (normal), -1 = show. One [CAMP] camplist line; returns the limit. Defined in camp.cpp. MAIN THREAD.
int CampListLever(int cap);
#endif

}

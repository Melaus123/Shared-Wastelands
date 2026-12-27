// team.h - T-546: this game's copy of the world server's player-faction membership table (src/common/teamwire.h).
// TO PLAYERS A TEAM MEMBER IS IN THE TEAM'S FACTION. Each member keeps their own game faction underneath only because every
// game needs its own player faction; that difference must never be visible. Anything a player sees or runs into that shows a
// member as a separate faction - a name, a label, a refusal at a teammate's door, box or house - is a defect to fix, not the
// design. Code that names or tests a member's faction asks the team table first (TeamTagFor for names).
// The world server is the only writer; this game keeps the last table it was sent, its own waiting invitation, and answers each
// RESTORE row it receives once its world is loaded.
// What membership does here (step 4, src/common/teameffect.h): this game's own side towards every teammate is held at ally (the
// pin, through relations.cpp's relate road); the name tags show a teammate in team blue and every player in a team with the
// team's name (tags.cpp, through TeamTagFor); a teammate's buildings open to this game's player whatever the base policy, and
// this game's to them (policy.cpp, through the any-thread team index).
// The shared standing (step 5, src/common/teamstanding.h): the team's standing is ONE record the world server keeps (teamwire.h
// TeamRec); the founder's game seeds it, this game writes its own faction to it at every new record and after every world load,
// and sends its own changes (NPC differences; the founder's stance towards other players) up. The ACCEPT carries this game's
// pre-join standing; its side towards a new teammate as it stood before the pin goes up as a SIDE; a RESTORE row puts both
// sides back before it is answered.
// The shared research (step 6, src/common/teamresearch.h): this game sends its whole finished list once per world load and link
// while its player is in a team, loads the team's whole research it gets back ONCE through the engine's Research::load (its own
// queue kept), applies each tech a teammate finishes through the engine's setResearched, and sends the techs its own player
// finishes (never one applied from a teammate). Leaving or removal takes nothing away.
#pragma once
#include <map>
#include <string>
#include <vector>
class Faction;   /* the engine's faction (game/Faction.h), global namespace */
namespace coop {
// MAIN THREAD (store.cpp's drain): one TEAM message from the world server - a table write, log lines, and RESTORE_DONE sent back.
void TeamArrive(const std::vector<char>& payload);
// MAIN THREAD, every frame (command_channel.cpp): with this game's world loaded, every held RESTORE row is answered, and the
// table is asked for once when this link has not sent one since the copy was cleared.
void TeamTick();
// MAIN THREAD: the copy of the table cleared - a world teardown (leaving to the title, or another load: linkLost false) or the
// world-server link going down (linkLost true: the held RESTORE rows and the waiting invitation go too; the world server sends
// the rows again at the next join).
void TeamForget(const char* why, bool linkLost);
// TEST-ONLY `team invite <slot> | accept | decline | leave | remove <slot> | disband | show | access <slot> [class] | click <slot>
// [class] | orders <slot> | research finish <techStringID> | research queue <techStringID> | research show [<techStringID>]` (access: the nearest loaded building of that player's
// faction met through its own getters and the hooks - policy.cpp PolicyTeamAccessProbe; click: a real click on it through the
// engine's PlayerInterface::buildingSelected - PolicyTeamClick; research finish: the engine's own setResearched through the hook,
// as this player finishing the tech (refused for a tech queued behind the front); research queue: the engine's own
// Research::addToQueue, as the research screen's "add"; research show: read only - this game's finished count, its queue in
// order with each entry's progress, one tech by stringID); orders: this game's own first character and that player's first
// character through the engine's isEnemy, its interaction menu (the list made and shown) and its right-click handler as a hover -
// policy.cpp PolicyTeamOrders.
// MAIN THREAD. Returns the status.
std::string TeamCommand(const std::string& args);
// ANY THREAD: the team number `slot` is in on this game's copy of the table (0 = none, or no table here). Plain loads of an index
// the main thread rewrites at every table change.
unsigned TeamNoOfSlotAnyThread(int slot);
// ANY THREAD: two different players (slots) share a team on this game's copy of the table.
bool TeamSameAnyThread(int a, int b);
// MAIN THREAD: the slots that share this game's player's team on its copy of the table (none without a table or a team).
std::vector<int> TeamMatesOfMine();
// MAIN THREAD: every player in a team on this game's copy of the table -> its team's founder (a founder -> itself). Empty without a table.
std::map<int, int> TeamFounderBySlot();
// MAIN THREAD (476): this game's player is a member (not the founder) and `slot` is outside its team - its stance is the founder's.
bool TeamStanceIsFounders(int slot);
// MAIN THREAD (476, either side): the other members of `slot`'s team when this game's player is not in it (else none).
std::vector<int> TeamFanOutTargets(int slot);
// THE PLAYER'S REQUESTS (the faction screens - playerstab.cpp - and the TEST-ONLY lever send the same message): sub = invite
// <slot> | accept | decline | leave | remove <slot> | disband. invite names this game's own faction; accept carries this game's
// standing at that moment; accept / decline answer the waiting invitation (its box is not shown again). MAIN THREAD. Returns
// "ok team <sub> sent" or "error ...".
std::string TeamRequestSend(const std::string& sub, int slot);
// MAIN THREAD: this game's player's place on its copy of the table - 0 in no faction of players (or no table), 1 the founder,
// 2 a member; *teamName the faction's name and *founderSlot its founder (when in one).
int TeamMyRole(std::string* teamName, int* founderSlot);
// MAIN THREAD: `slot` founded the faction of players it is in.
bool TeamIsFounder(int slot);
// MAIN THREAD: a player's name as the faction screens say it - the roster's name now, else the one it gave earlier this
// session; "" when this game knows neither (no made-up name).
std::string TeamPlayerName(int slot);
// MAIN THREAD: the invitation waiting for this game's player and not answered yet - who sent it, the faction's name, and its
// serial (a new number for each invitation received). false = none.
bool TeamInvitationWaiting(int* fromSlot, std::string* teamName, unsigned* serial);
// MAIN THREAD: this game holds the membership table the current link sent (false while the link is down or before its table) -
// only then is what the screens read of the table current.
bool TeamTableKnown();
long TeamTableNo();   // T-1047 step 5 fold 2: the team table's change number (moves at every table that arrives and every clear), any thread
// MAIN THREAD: this player's teammates changed within teamscreen::kMatesSettleMs - the PLAYERS table waits for the settled values.
bool TeamMatesSettling();
// ANY THREAD: player `slot`'s side towards player `me` moved by the team's own write (the two share a faction, or joined or
// parted within teamscreen::kMateQuietMs) - no notice is shown for it.
bool TeamMateQuietAnyThread(int me, int slot);
// MAIN THREAD: player `slot`'s name tag - *line2 = its faction line (the team's name - the founder's faction name as this game
// shows it - for a player in a team, else `own`), *teammate = that player shares this game's player's team (team blue).
void TeamTagFor(int slot, const std::string& own, std::string* line2, bool* teammate);
// THE SHOWN FACTION NAME (swteam::ShownFactionName): the faction name players see for player `slot`'s faction - the team's name
// (the founder's faction name as this game shows it now) while `slot` is in a team on this game's copy of the table, else `own`.
// Every mod display that names a player's faction asks this, at each use (no text is kept), so a team rename and a leave show at
// the next read. MAIN THREAD.
std::string TeamShownFactionName(int slot, const std::string& own);
// MAIN THREAD: the same for a faction: this game's own player faction or a player's stand-in (by its slot, or the per-slot record a save carries);
// any other faction gives `own`.
std::string TeamShownNameOfFaction(::Faction* f, const std::string& own);
// MAIN THREAD: the player slot whose faction `f` is (this game's own, a stand-in, a save's per-slot record), -1 for any other.
int TeamSlotOfFaction(::Faction* f);
// THE FACTION TAB'S NAME BOX (swteam::TabNameHeld): true while this game's player is a member whose shown name is not its own -
// the box shows the team's name (TeamTick keeps it there; *shown = that name) and the engine's rename handler is not run for an
// edit (playerfaction.cpp). Dirty: the box is looked at again at the next tick (marked by the FACTION screen's builder, the table
// from the world server, a cleared table, the world's rename and a player faction's rename here). HeldEdit counts one edit not handed on.
// EditAction (swteam::TabEditAction, not held): read = the box's read answer (1 read), box = its text - kTeamTabUnread: not read while a
// team name this game wrote may be in it (not handed on; looked at again); kTeamTabTeamNameLeft: the box shows that team name and this
// game's player is not held any more (a leave, a lost link, a cleared table) - *own = the own name to put back, the engine's rename is
// not run; kTeamTabHandOn: the player's own rename. MAIN THREAD.
bool TeamTabNameHeld(std::string* shown);
void TeamTabNameDirty();
long long TeamTabHeldEdit();
enum { kTeamTabHandOn = 0, kTeamTabHeld = 1, kTeamTabUnread = 2, kTeamTabTeamNameLeft = 3 };   /* swteam::kTabEdit* */
int TeamTabEditAction(int read, const std::string& box, std::string* own);
// TeamTabBoxWrote (swteam::TabWroteAfter): this game put `text` into the box (put = it took; kept = the FACTION screen's own box,
// not one the search found) - kept as the team name written while held, else none is left there. TeamTabBoxBuilt: the FACTION
// screen's builder filled the box with the own name (no team name of this game's is in it; looked at again). MAIN THREAD.
void TeamTabBoxWrote(const std::string& text, bool put, bool kept);
void TeamTabBoxBuilt();
// THE RAID LINES (swteam::ShownRaidArg): *out = one argument the engine hands a raid-ended / raid-defeated sentence, with a player
// faction's name (this game's own, every stand-in's) as its shown name; true = it differs. count: the format hook's ask. MAIN THREAD.
bool TeamShownRaidArg(const std::string& arg, std::string* out, bool count);
// THE ENGINE'S OWN DISPLAYS (playerfaction.cpp's hooks: the character panel, the town hover, the dialogue's faction words, the bail
// window): TeamShownRaidArg's (own, shown) names whose shown name differs, copied at every TeamTick for any thread.
// TeamShownNameAnyThread: *out = `name` with a player faction's whole name as its shown name; true = it differs.
// TeamShownAnyDisplay: some name differs now (one read, no lock). ANY THREAD.
bool TeamShownNameAnyThread(const std::string& name, std::string* out);
bool TeamShownAnyDisplay();
// TEST-ONLY `teamshown [me | <slot> | <faction name>]` (DEV build), read only: that player's faction name as each display shows it -
// the shown name, the name tag and PLAYERS row, the recruit refusal, the standing-change line, the outpost label's name, and for
// this game's own the FACTION tab's box as it is and as wanted, a raid-ended line naming that faction as this game would show it, and
// that faction's name in the engine's own displays (panel, town hover, dialogue words, bail window) with their built / changed counts.
// One [TEAM] line; MAIN THREAD.
std::string TeamShownCommand(const std::string& args);
}

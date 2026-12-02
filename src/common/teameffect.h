#pragma once
// TO PLAYERS A TEAM MEMBER IS IN THE TEAM'S FACTION: the member's own faction stays underneath only for technical reasons,
// and any player-visible difference (names, labels, refusals, reactions) is a defect - see team.h.
// T-546 step 4 (t546b): WHAT MEMBERSHIP DOES ON EACH GAME. Pure: the plugin (team.cpp, tags.cpp, relations.cpp, policy.cpp)
// and the offline suite compile this same header. The table itself is src/common/teamwire.h (the world server's, as each
// game last received it).
//
// Owner decisions (2026-10-03, .modding/02-project-rules.md 473-481, page build/pages/player-factions.html):
//   - members are allies to each other: while two players share a team, each game holds ITS OWN side towards every teammate
//     at the engine's top standing (the PIN). Each game writes only its own side, as every standing between players is
//     written (relations.cpp Owned), so the other games learn it through the ordinary forwarding.
//   - 478: a player in a team shows the FOUNDER's faction name; leaving gives the player's own name back.
//   - 479: members see each other's name tags in blue #5a9be6 (nametag.h TeamColour). A player outside the team sees the
//     members' tags in the colour of its own standing with them, with the team's name on line 2.
//   - 481: every member's base is open to every member, whatever the world's base access policy (policy.cpp).
// C++03 (VS2010 v100).
#include "teamwire.h"
#include <string>
#include <vector>
#include <algorithm>
#include <iterator>
#include <utility>   /* std::pair: ShownRaidArg's (own, shown) names */

namespace swteam {

const float kPinRelation = 100.0f;   /* a pinned side's value: the engine's top standing (ally is 50 or more) */
const float kPinSlack = 0.5f;        /* a pinned side read this far below kPinRelation is written back */
const unsigned kSlotIndexCap = 4096; /* slots a game indexes by team (the wire's slot range, team.cpp's any-thread index) */

/* the slots that share `me`'s team on a received table, without `me`, ascending and once each; empty when `me` is in none */
inline std::vector<unsigned> TeammatesOf(const std::vector<WireTeam>& t, unsigned me)
{
    std::vector<unsigned> out;
    const int i = WireTeamOf(t, me, 0);
    if (i < 0) return out;
    if (t[i].founderSlot != me) out.push_back(t[i].founderSlot);
    for (size_t m = 0; m < t[i].memberSlots.size(); ++m) if (t[i].memberSlots[m] != me) out.push_back(t[i].memberSlots[m]);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}
/* two different slots in one team */
inline bool SameTeam(const std::vector<WireTeam>& t, unsigned a, unsigned b)
{
    if (a == b) return false;
    const int ia = WireTeamOf(t, a, 0);
    return ia >= 0 && ia == WireTeamOf(t, b, 0);
}
/* the team NUMBER each slot is in (0 = none), for the slots below kSlotIndexCap; slots at or above it are left out */
inline std::vector<unsigned> TeamIndex(const std::vector<WireTeam>& t)
{
    std::vector<unsigned> idx(kSlotIndexCap, 0u);
    for (size_t i = 0; i < t.size(); ++i)
    {
        const unsigned no = t[i].no == 0 ? 0xFFFFFFFFu : t[i].no;   /* a team numbered 0 still counts as a team */
        if (t[i].founderSlot < kSlotIndexCap) idx[t[i].founderSlot] = no;
        for (size_t m = 0; m < t[i].memberSlots.size(); ++m) if (t[i].memberSlots[m] < kSlotIndexCap) idx[t[i].memberSlots[m]] = no;
    }
    return idx;
}

/* ---------------------------------------------- THE PIN (members are allies) ---------------------------------------------- */
/* pinned: the slots this game holds at ally now; teammates: the slots it must hold (both ascending, once each - TeammatesOf).
   start = teammates not pinned yet; end = pinned slots no longer teammates (left, removed, disbanded, or this game left);
   keep = both. */
struct PinPlan { std::vector<unsigned> start, end, keep; };
inline PinPlan PlanPins(const std::vector<unsigned>& pinned, const std::vector<unsigned>& teammates)
{
    PinPlan p;
    std::set_difference(teammates.begin(), teammates.end(), pinned.begin(), pinned.end(), std::back_inserter(p.start));
    std::set_difference(pinned.begin(), pinned.end(), teammates.begin(), teammates.end(), std::back_inserter(p.end));
    std::set_intersection(pinned.begin(), pinned.end(), teammates.begin(), teammates.end(), std::back_inserter(p.keep));
    return p;
}
/* a pinned side is written back when it was read and stands below the pin (a fight, or a change from another road) */
inline bool PinNeedsWrite(bool read, float relation) { return read && relation < kPinRelation - kPinSlack; }
/* a stance this player may choose towards another player (0 ally, 1 neutral, 2 hostile): towards a teammate only ally - the
   pin holds that side at ally while both share the team */
inline bool StanceAllowedTowards(bool teammate, int level) { return !teammate || level == 0; }

/* ------------------------------------------------------ THE NAME TAG ------------------------------------------------------ */
enum { kTagByStanding = 0, kTagTeam = 1 };
/* the colour class of another player's tag: team blue when that player shares this player's team, else the standing's colour */
inline int TagColourClass(bool sameTeamAsMe) { return sameTeamAsMe ? kTagTeam : kTagByStanding; }
/* line 2 (the faction line): a player in a team shows the team's name - the founder's faction name as this game shows it now
   (founderNow), else the name the team was made with (teamName); a player in no team shows its own faction name */
inline std::string TagFactionLine(const std::string& own, bool inTeam, const std::string& founderNow, const std::string& teamName)
{
    if (!inTeam) return own;
    for (size_t i = 0; i < founderNow.size(); ++i) if (founderNow[i] != ' ' && founderNow[i] != '\t') return founderNow;
    return teamName.empty() ? own : teamName;
}

/* ------------------------------------------------- THE SHOWN FACTION NAME ------------------------------------------------- */
/* the faction name players see for a player's faction - the one answer every display that names a player's faction uses (the
   name tags, the PLAYERS rows, the outpost copy label's fallback, the recruit refusal, the standing-change line, the FACTION
   tab's name box, the raid lines): while that player is in a team the team's name (the line-2 rule above), in no team the faction's own name.
   inTeam and founderNow are read from the team table and the founder's faction at the moment of asking, so a rename shows at
   the next read and a leave gives the own name back. The real faction is never renamed: its name is a save's, the world store's
   key and unique per world. */
inline std::string ShownFactionName(const std::string& own, bool inTeam, const std::string& founderNow, const std::string& teamName)
{
    return TagFactionLine(own, inTeam, founderNow, teamName);
}
/* the FACTION tab's name box on this game is held at the shown name while this game's player is a member (in a team, not its
   founder) whose shown name is not its own: an accepted edit is then not handed to the engine's rename, which would refuse the
   team's name as another faction's ("This faction name already exists"), and the team's name is the founder's to change. The
   founder and a player in no team edit their own name as before. */
inline bool TabNameHeld(bool inTeam, bool founder, const std::string& own, const std::string& shown)
{
    return inTeam && !founder && shown != own;
}
/* the box text this game wants: the shown name while held; else the own name, written only to put the own name back over a team
   name this game wrote (wroteTeamName) - the engine's own box is otherwise left alone. "" = write nothing. */
inline std::string TabBoxWant(bool held, const std::string& own, const std::string& shown, bool wroteTeamName)
{
    if (held) return shown;
    return wroteTeamName ? own : std::string();
}
/* the box's text reaches the engine's rename (on Enter or when the box loses focus) while this game's player is no longer held - a
   leave, a lost link, a cleared table - and the box still shows the team name this game wrote there (wrote): that text is the team's,
   not a name the player chose. The engine's rename would refuse it as another faction's name or write it into the real faction's name
   fields, so the own name is put back instead and the rename is not run. Any other text is the player's own edit. */
inline bool TabEditIsTeamNameLeft(bool held, const std::string& wrote, const std::string& box)
{
    return !held && !wrote.empty() && box == wrote;
}
/* the team name this game wrote into the box (wrote, "" = none) after this game put `text` there; put = the box shows text now (a
   write that did not take changes nothing: the box still shows what it showed). A write into the FACTION screen's own box (kept:
   the box the handler's screen holds at +0x48, or the kept one) records the team name while held and it is the shown name, else
   no team name of this game's is left there. A box found only by the widget search may be a second FactionNameText, so a write
   there can record the team name (more guard against handing it to the engine's rename) but never clears it. */
inline std::string TabWroteAfter(const std::string& wrote, bool put, bool kept, bool held, const std::string& shown, const std::string& text)
{
    if (!put) return wrote;
    if (held && text == shown) return text;
    return kept ? std::string() : wrote;
}
/* what the FACTION tab's handler does with an accepted edit: a member's (held) is not handed on and the box shows the team's name
   again; not held, a box that could not be read (read != 1) while a team name this game wrote may be in it is not handed on (the
   keeper looks again); a box still showing that team name gets the own name back and is not handed on; anything else is the
   player's own rename, handed to the engine */
enum { kTabEditHandOn = 0, kTabEditHeld = 1, kTabEditUnread = 2, kTabEditTeamNameLeft = 3 };
inline int TabEditAction(bool held, int read, const std::string& wrote, const std::string& box)
{
    if (held) return kTabEditHeld;
    if (read != 1) return wrote.empty() ? kTabEditHandOn : kTabEditUnread;
    return TabEditIsTeamNameLeft(false, wrote, box) ? kTabEditTeamNameLeft : kTabEditHandOn;
}
/* the keeper's mark after one look at the box (r: UiFactionTabShow's answer - 2 written, 1 it showed the name already, 0 no box
   yet, -2 no box until the FACTION screen's builder or its handler hands one, -1 not written): it stays up for the next tick only
   when there is no box yet (0) or the write did not take (-1) at most cap times in a row (fails = that count, this one included).
   With the box showing the name, or no box until the builder or the handler (either raises the mark again), it is cleared. */
inline bool TabMarkStays(int r, long long fails, long long cap)
{
    if (r == 0) return true;
    if (r == -1) return fails <= cap;
    return false;
}
/* THE RAID LINES: the engine's four sentences - "{1} against {2} has ended", "{1} against {2} has been defeated", "{1} was defeated
   on their way to {2}", "{1} to {2} has failed" (decomp_9cad50 / decomp_9cb050), {2} the target faction's name - are each given
   their names one argument at a time, and the sentence in the game's language is chosen only when the line is shown. So a name is
   handed on per argument, in every language: an argument that is a player faction's whole name `own` whose shown name differs is
   handed on as the shown name; any other argument (the raid's own name, another faction's, a longer name holding a member's as a
   word) stays as the engine made it. names = (own, shown) pairs. */
inline std::string ShownRaidArg(const std::string& arg, const std::vector<std::pair<std::string, std::string> >& names)
{
    for (size_t k = 0; k < names.size(); ++k)
        if (!names[k].first.empty() && names[k].first == arg && names[k].second != arg) return names[k].second;
    return arg;
}
/* THE ENGINE'S OWN DISPLAYS (the character panel's faction line, the town hover's 'Faction:', the dialogue's faction words, the
   bail window's 'Faction:'): each reads a faction's name itself, so they are handed ShownRaidArg's names. Only the (own, shown)
   pairs whose shown name differs are kept for them - none at all while no player faction here shows another name, so a display
   then costs one read. */
inline std::vector<std::pair<std::string, std::string> > ShownPairsDiffering(const std::vector<std::pair<std::string, std::string> >& names)
{
    std::vector<std::pair<std::string, std::string> > out;
    for (size_t k = 0; k < names.size(); ++k)
        if (!names[k].first.empty() && names[k].second != names[k].first) out.push_back(names[k]);
    return out;
}
/* the dialogue's word swap: of the tags it resolves (the text between the slashes), only these two are a faction's name -
   /TARGETFACTION/ the listener's faction, /PLAYERFACTION/ this game's own (decomp_679aa0) */
inline bool ShownWordTag(const std::string& tag)
{
    return tag == "TARGETFACTION" || tag == "PLAYERFACTION";
}
/* the engine's list of label / value pairs (begin, end; elem bytes apart): empty, or begin <= end, whole elements, at most cap */
inline bool PairListSane(unsigned long long first, unsigned long long last, unsigned long long elem, unsigned long long cap)
{
    if (first == 0) return last == 0;
    if (elem == 0 || last < first || (last - first) % elem != 0) return false;
    return (last - first) / elem <= cap;
}

/* --------------------------------------------------------- BASES ---------------------------------------------------------- */
/* a building whose owner is player ownerSlot opens to player askerSlot as a member's: two different players (slots >= 0) in
   the same team (team numbers from TeamIndex, 0 = none). The owner asking is not a member's case - the policy's owner rule. */
inline bool MemberOpens(int ownerSlot, int askerSlot, unsigned ownerTeam, unsigned askerTeam)
{
    return ownerSlot >= 0 && askerSlot >= 0 && ownerSlot != askerSlot && ownerTeam != 0 && ownerTeam == askerTeam;
}

/* ------------------------------------------------- A PLAYER NAMED IN A NOTICE ------------------------------------------------- */
/* the roster's name (a player connected now), else the name the roster gave that slot earlier this session, else that
   player's faction name as this game shows it, else "s<slot>" */
inline std::string PlayerWords(const std::string& roster, const std::string& remembered, const std::string& faction, unsigned slot)
{
    if (!roster.empty()) return roster;
    if (!remembered.empty()) return remembered;
    if (!faction.empty()) return faction;
    return "s" + U(slot);
}

}   // namespace swteam

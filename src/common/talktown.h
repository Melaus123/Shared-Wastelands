/* src/common/talktown.h - WHOSE OUTPOSTS AND WHOSE ROOM A CONVERSATION'S CONDITIONS ARE ABOUT.
 *
 * Five conditions of the engine's condition check (0x675EC0; build/decomp_675ec0.txt, 1.0.65) ask about "the player" and read the
 * running game's own one:
 *   0x1F the asked character is in a town that is no player's    0x4B ... in a player's town    (the town owner's Faction +0x250)
 *   0x49 the size level of the outpost the speaker stands in (a player's only; "no" for every compare elsewhere)
 *   0x4A the best size level among the player's outposts (-1 = none)
 *   0x4D the asked character can join: the player has room, its average fighting skill is under 25, its NPC type is allowed
 * Here they are judged for the player the conversation is with (speech.cpp TkTownCond): "a player's town" is the talker's own outpost
 * or a teammate's, and in a talk with no player in it any player's outpost. The levels of the other players' outposts come from the world
 * server's outpost list (build.cpp BdTalkTownsPublish), the room from the talker's own game (the talker block, kTalkerRoom).
 *
 * C++03, no Windows, no engine: the plugin and the offline suite run the same rules. */
#ifndef SW_TALKTOWN_H
#define SW_TALKTOWN_H

#include <vector>
#include "talkwire.h"

namespace cooptalk {

const int kCondOutsidePlayerTown = 0x1F, kCondInPlayerTown = 0x4B, kCondTownLevelHere = 0x49, kCondBestTownLevel = 0x4A, kCondRecruitable = 0x4D;

/* the talker as a player slot (0 and up), or: */
const int kTalkerNobody = -1;    /* a talk between NPCs */
const int kTalkerUnread = -2;    /* a player's character whose player is not known: the engine's answer */

/* the best level among the other players' outposts, when the list of them is not here whole (-1 = none of theirs counts) */
const int kBestNotKnown = -2;

/* two player slots share a team (the plugin passes its any-thread look-up) */
typedef bool (*TalkSameTeamFn)(int a, int b);

inline int TalkTownCondIndex(int cond)   /* 0..4, -1 for any other condition */
{
    return cond == kCondOutsidePlayerTown ? 0 : cond == kCondInPlayerTown ? 1 : cond == kCondTownLevelHere ? 2
         : cond == kCondBestTownLevel ? 3 : cond == kCondRecruitable ? 4 : -1;
}

/* the player a line of `speaker` to `listener` is about (slots; -1 = not a player's character, kTalkerUnread = a player's whose slot is
   not known). peer 1: the listener is another player's character whose player the line is judged by (speech.cpp LineTestTalker); else this
   game's own player `me` when the speaker or the listener is theirs. */
inline int TalkTownTalker(int peer, int peerSlot, int speakerMine, int listenerMine, int me)
{
    if (peer) return peerSlot >= 0 ? peerSlot : kTalkerUnread;
    if (speakerMine || listenerMine) return me >= 0 ? me : kTalkerUnread;
    return kTalkerNobody;
}

/* 1 = a town of player slot owner (-1: no player's) is "a player's town" for the talker */
inline int TalkTownIsPlayers(int talker, int owner, TalkSameTeamFn same)
{
    if (owner < 0) return 0;
    if (talker == kTalkerNobody) return 1;
    return (talker == owner || (same != 0 && same(talker, owner))) ? 1 : 0;
}

/* 0x1F / 0x4B (675ec0:234-264, 1025-1032). expect: the condition's value is above 0. engineSays: the running game holds the town's owner for a
   player (+0x250); players: TalkTownIsPlayers. Where the two agree the engine's answer stands. An NPC town counts for 0x1F by its kind
   (Town +0xD8): not 0 (a nest) nor 8 (a nest marker); 4 (ruins) only as the speaker's home, which a player's outpost is not. */
inline bool TalkTownKindCond(int cond, bool expect, int engineSays, int players, int kind, bool engine)
{
    if ((engineSays != 0) == (players != 0)) return engine;
    if (cond == kCondInPlayerTown) return (players != 0) == expect;
    const bool outside = players == 0 && kind != 0 && kind != 8 && kind != 4;
    return outside == expect;
}

/* 0x49 (675ec0:1045-1072): "no" outside a player's town; the level of the running player's own outpost is the engine's to read; another
   player's is `level`, -1 = not known here (the engine's answer, which is "no") */
inline bool TalkTownLevelCond(int cmp, int val, int engineSays, int players, int level, bool engine)
{
    if (players == 0) return false;
    if (engineSays != 0 || level < 0) return engine;
    return TalkRankCond(cmp, val, level);
}

/* 0x4A (675ec0:1080-1118). others: the best level among the outposts of the other players that count for the talker, -1 none,
   kBestNotKnown = the engine's answer. ownCounts: the running player's outposts count too; the engine then answers for those - engine to this compare, ownBelow to "less than val". */
inline bool TalkBestLevelCond(int cmp, int val, int others, int ownCounts, bool engine, bool ownBelow)
{
    if (others == kBestNotKnown) return engine;
    if (!ownCounts) return TalkRankCond(cmp, val, others);
    if (cmp == 1) return engine && others < val;
    if (cmp == 2) return engine || val < others;
    return engine ? others <= val : (others == val && ownBelow);
}

/* 0x4D (675ec0:826-834, 783-788). skill: the average fighting skill (0x884180); type: the NPC type (its class data +0xDC); 1, 2, 3 and 5
   never join. room: the talker's limit less their living characters, kTalkerAbsent = not reported (there is room: the hiring game checks
   again, 0x7FED10) - but while this game lists the player's replies (listing) both the "can join" and the "cannot join" ones then pass:
   the talker's own game keeps the one that applies (as TalkBountyCond). facts 0: skill or type unread - the engine's answer. */
inline bool TalkRecruitCond(bool expect, int facts, float skill, int type, int room, bool listing, bool engine)
{
    if (!facts) return engine;
    bool can = !(25.0f <= skill) && type != 1 && type != 2 && type != 3 && type != 5;
    if (can && room == kTalkerAbsent && listing) return true;
    if (room != kTalkerAbsent && room <= 0) can = false;
    return can == expect;
}

/* the talker's own room as their game reports it (kTalkerRoom). onWay: the people whose hire is asked and not answered yet, each a place
   taken. forced -1: none; else the number a test put in its place */
inline int TalkRoomOf(int limitRead, int limit, int living, int onWay, int forced)
{
    if (forced >= 0) return forced;
    if (!limitRead) return kTalkerAbsent;
    return living + onWay < limit ? limit - living - onWay : 0;
}

/* ONE OUTPOST OF ANOTHER PLAYER: its town in this world (0 = none stands; compared, never read), its player and its size level */
struct TalkTownRow { const void* town; int owner; int level; };

/* the level of the town `town` of player slot owner, -1 = not in the table */
inline int TalkTownLevelOf(const std::vector<TalkTownRow>& rows, const void* town, int owner)
{
    if (town == 0) return -1;
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].town == town && rows[i].owner == owner) return rows[i].level;
    return -1;
}
/* a destroyed town: its rows keep their level, as an outpost with no town here. Its address may be another town's next. Returns how many rows. */
inline int TalkTownForget(std::vector<TalkTownRow>* rows, const void* town)
{
    int n = 0;
    for (size_t i = 0; town != 0 && i < rows->size(); ++i) if ((*rows)[i].town == town) { (*rows)[i].town = 0; ++n; }
    return n;
}
/* 1 = the list the rows come from names every outpost: it came on this world-server link (rowsLink, -1 none came) and was not cut */
inline int TalkTownsWhole(int rowsLink, int linkNow, int cut) { return (rowsLink >= 0 && rowsLink == linkNow && !cut) ? 1 : 0; }
/* the best level among the rows that count for the talker, -1 = none; whole 0 (no table for this world, or TalkTownsWhole's 0): not known */
inline int TalkBestLevelOf(const std::vector<TalkTownRow>& rows, int whole, int talker, TalkSameTeamFn same)
{
    if (!whole) return kBestNotKnown;
    int best = -1;
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].level > best && TalkTownIsPlayers(talker, rows[i].owner, same)) best = rows[i].level;
    return best;
}

}   /* namespace cooptalk */
#endif

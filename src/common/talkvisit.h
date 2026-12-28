/* src/common/talkvisit.h - WHOSE PLACE A TALK'S VISIT OR ATTACK COMES TO (pure: the engine's bytes, the checks, the choice, the line).
 *
 * A dialogue line may start a campaign: a visit, a delivery, an attack. Dialogue::_doActions picks the place it goes to (Read,
 * build/decomp_67fad0.txt:675-705; 1.0.65 shown, 1.0.68 the same 243 bytes with other call targets, compared in both executables):
 *     0x680A29  call 0x794B00 ; mov r13, [rax+0x30]      the home town of the talker's squad - 0 for a player's squad
 *     0x680A38  call [rax+0x58]                          the talker's faction (rax)
 *   TEST, 1.0.65 0x680A3B / 1.0.68 0x6814CB:
 *     +0   48 83 B8 50 02 00 00 00   cmp qword [rax+0x250], 0   is it a player's? (its PlayerInterface*)
 *     +8   74 39                     je +0x43                   no: the squad's home stays the answer
 *     +10  ...                       the speaker (rbx), the talker's faction again (rdi), the speaker's spot (rax)
 *     +44  45 33 C9                  xor r9d, r9d               no town left out
 *     +47  4C 8B C7                  mov r8, rdi
 *     +50  48 8B 0D <rel32>          mov rcx, [the town list]
 *     +59  E8 <rel32>                call                       0x926CE0 / 0x927BB0: the faction's town nearest to the speaker
 *     +64  4C 8B E8                  mov r13, rax
 * and starts nothing when r13 is 0. Only this game's own player's faction has a PlayerInterface here. Another player is held under a
 * stand-in faction, so a line they reached with a speaker this game runs found no place.
 *   THE TEST goes through coopcrime::SightStubBuild's stub (crimewire.h), its cells holding every other player's faction: they pass as a
 *   player. At the test only rax is alive of what the stub reads (loaded again at +17), and the je reads ZF alone.
 *   THE CALL goes to policy.cpp TalkVisitTown: the engine's own search for the talker's faction first; when it finds nothing and the
 *   talker is in a team, the nearest town among the teammates' factions (Choose). A team is one faction to the player (its members'
 *   outposts are theirs too), and an own outpost always comes first. The outpost of a teammate who is not in the world now counts only
 *   within kAwayNear of the talk - the talker is then somebody of the team near it, what a rolled raid on such a base asks for too
 *   (raidroll.h) - else the visit would go where nobody of the team is.
 * Every ask is counted; the first kSayCap of a session are logged. */
#pragma once
#include <cstdio>
#include <cstring>
#include <string>
#include "raidroll.h"
#include "teamstub.h"

namespace talkvisit {

const int kBlockLen = 64;     /* the bytes checked: from the test to the end of the call */
const int kTestLen = 10;      /* the test and its je */
const int kCallOff = 59;      /* the call's place after the test */
const int kSayCap = 20;       /* asks logged a session */
const unsigned char kBlockOrig[kBlockLen] = {
    0x48, 0x83, 0xB8, 0x50, 0x02, 0x00, 0x00, 0x00, 0x74, 0x39, 0x49, 0x8B, 0x9F, 0x50, 0x01, 0x00,
    0x00, 0x49, 0x8B, 0x06, 0x49, 0x8B, 0xCE, 0xFF, 0x50, 0x58, 0x48, 0x8B, 0xF8, 0x4C, 0x8B, 0x03,
    0x48, 0x8D, 0x55, 0xB8, 0x48, 0x8B, 0xCB, 0x41, 0xFF, 0x50, 0x40, 0x48, 0x8B, 0xD0, 0x45, 0x33,
    0xC9, 0x4C, 0x8B, 0xC7, 0x48, 0x8B, 0x0D, 0x00, 0x00, 0x00, 0x00, 0xE8, 0x00, 0x00, 0x00, 0x00 };
/* the two rel32 differ between the versions of the game: the town list's place, and the call's */
inline int BlockByteFree(int i) { return ((i >= 55 && i < 59) || (i >= 60 && i < 64)) ? 1 : 0; }
/* 1 = every byte from the test to the call is the engine's own: only then is anything written */
inline int BlockIsOurs(const unsigned char* now)
{
    if (now == 0) return 0;
    for (int i = 0; i < kBlockLen; ++i) if (BlockByteFree(i) == 0 && now[i] != kBlockOrig[i]) return 0;
    return 1;
}
/* the two address rows name one block: the call's return place is the block's end */
inline int RowsBelongTogether(unsigned long long test, unsigned long long callRet)
{
    return (test != 0 && callRet == test + (unsigned long long)kBlockLen) ? 1 : 0;
}

enum { kNone = 0, kOwn = 1, kTeammate = 2 };
/* 1 = the teammates' towns are asked too: the talker's own faction has none, and the talker is a player in a team */
inline int AskTeammates(int ownFound, int slot, unsigned team) { return (ownFound == 0 && slot >= 0 && team != 0) ? 1 : 0; }
/* the ground distance squared as the engine's search measures it (the height is left out); town and spot are x, y, z */
inline float Dist2(const float* town, const float* spot)
{
    const float dx = town[0] - spot[0], dz = town[2] - spot[2];
    return dz * dz + dx * dx;
}
const float kAwayNear = raidroll::kPresenceRadius;
/* another player of this world: its faction on this game, its slot, that slot's team, 1 = in the world now or not known */
struct Cand { void* faction; int slot; unsigned team; int here; };
/* the engine's nearest-town search for one faction: its town (0 none) and that town's place, x, y, z */
typedef void* (*FindFn)(void* ctx, void* faction, const float** at);
/* THE CHOICE: the town a talk of `faction`'s player (slot, team) leads to, 0 none; *from says whose. The talker's own first; with none,
   the nearest of the players who share the team. Of two as near the first stays */
inline void* Choose(void* faction, int slot, unsigned team, const Cand* c, int n, const float* spot, FindFn find, void* ctx, int* from)
{
    const float* at = 0;
    void* best = find(ctx, faction, &at);
    *from = best != 0 ? kOwn : kNone;
    if (spot == 0 || AskTeammates(best != 0 ? 1 : 0, slot, team) == 0) return best;
    float bestD2 = 0.0f;
    for (int k = 0; k < n; ++k)
    {
        if (c[k].faction == 0 || c[k].faction == faction || teamstub::RaidNearSameTeam(slot, team, c[k].slot, c[k].team) == 0) continue;
        void* const t = find(ctx, c[k].faction, &at);
        if (t == 0 || at == 0) continue;
        const float d2 = Dist2(at, spot);
        if (c[k].here == 0 && !(d2 <= kAwayNear * kAwayNear)) continue;
        if (best == 0 || d2 < bestD2) { best = t; bestD2 = d2; *from = kTeammate; }
    }
    return best;
}
inline const char* FromName(int from) { return from == kOwn ? "own" : from == kTeammate ? "teammate" : "none"; }
/* the line of one ask: slot the talker's player (-1 not known), key the town's (empty: a town with no key known here), nth 1..kSayCap */
inline std::string Line(int slot, int from, const std::string& key, int nth)
{
    char a[32], b[96];
    std::sprintf(a, "%d", slot);
    std::sprintf(b, " (%s) #%d%s", FromName(from), nth, nth >= kSayCap ? " - the last such line this session, the REPORT's talkVisit counts the rest" : "");
    return std::string("[VISIT] a talk asks for an outpost: talker's faction slot=") + a + " -> town key="
         + (from == kNone ? std::string("none") : key.empty() ? std::string("unknown") : key) + b;
}

}   /* namespace talkvisit */

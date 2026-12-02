/* wallchain.h - T-1493 (owner decision 1924 b, 2026-11-29; design read F2175 design B): A WALL PLACED NEAR THE PLACER'S OWN OUTPOST
 * JOINS IT. Pure decisions only (no engine, no game state); offline tests in src/coop-test (t1493_wall_chain*).
 *
 * THE CAUSE (F2169 / F2174, Confirmed): the game judges every new wall against the outpost's reach (2,500 for a walls-only outpost,
 * 1,250 around a house), and walls never enlarge the reach. A wall line run out past the reach goes to the area's own town (Hive Village,
 * Squin, ...), in single player too.
 *
 * THE RULE (owner 1924 b): at the end of each confirmed placement on the PLACING game, a new wall part (the engine's own wall test,
 * vt+0x2C8 non-zero, OR the engine's gate test vt+0x3D8 non-zero - T3109 showed a gate is not taken by the wall test, so gates are
 * taken by their own test, ChainLinePart) that stands at the top level, is this game's
 * player's own, was not handed to a teammate or placed in a host or in a teammate's outpost at the commit (ChainCommitFree), and did not
 * land in one of that player's own outposts JOINS the outpost of the nearest piece already in one of the placer's OWN outposts within kChainDist (centre to
 * centre, x/z). Pieces that joined count as neighbours for the next pass, so a dragged line or walls placed one at a time chain outward;
 * the passes repeat until nothing changes. Each pass judges against the neighbours as they stood at its start, so the answer does not
 * depend on the order the pieces are listed in. A teammate's outpost is never a neighbour (its town's faction is not this player's).
 * The game's own no-build refusals at the click are untouched.
 *
 * kChainDist = 300: dragged walls stand 144-167 apart centre to centre with a 21-unit end piece between (F2175, Confirmed from a
 * player's report); single walls placed end to end ~150 apart. 300 is under twice the widest spacing seen: a neighbour's centre is in
 * reach with room for an angle or a small gap, while a gap of two wall lengths does not chain.
 */
#pragma once
#include <vector>
#include <cmath>

namespace wallchain {

const double kChainDist = 300.0;

/* a commit's new piece is a CANDIDATE: wallPart = the engine's wall test (1 a wall part, 0 not, -1 the call faulted); topLevel = 1 at
   the top level (0 inside a building, -1 a fault); ownerMine = 1 this game's player owns it; townOwnOutpost = 1 its town is one of
   this player's own outposts, 0 another town or none, -1 its town did not read. Anything unread is not a candidate. */
/* the commit's own hand-over state: handed = the slot the commit handed the piece to (-1 kept); inMateTown = 1 the piece landed in a
   teammate's outpost town (handed, or its hand-over failed - it is then taken down or announced by the hand-over roads, never this
   player's to move); inHost = 1 it stands in a host building. 1 = none of these: the piece may be a candidate. */
inline int ChainCommitFree(int handed, int inMateTown, int inHost)
{
    return (handed < 0 && inMateTown == 0 && inHost == 0) ? 1 : 0;
}
/* a piece of a wall line (T3109 / manager: gates in a wall line chain like walls): wallPart = the engine's wall test (vt+0x2C8), gate =
   the engine's gate test (vt+0x3D8: GatewayBuilding 0x57B400 answers itself, Building / WallBuilding 0x0F6BC0 answer 0; a gate's
   vt+0x2C8 is Building's 0x0F6AE0, 0 - why the T3109 gate was not taken). Each 1 yes, 0 no, -1 the call faulted. 1 = a wall or a gate,
   -1 = either read faulted (never a candidate), 0 = neither. The result is ChainCandidate's wallPart. */
inline int ChainLinePart(int wallPart, int gate)
{
    if (wallPart < 0 || gate < 0) return -1;
    return (wallPart == 1 || gate == 1) ? 1 : 0;
}
inline int ChainCandidate(int wallPart, int topLevel, int ownerMine, int townOwnOutpost)
{
    return (wallPart == 1 && topLevel == 1 && ownerMine == 1 && townOwnOutpost == 0) ? 1 : 0;
}
/* a piece is a NEIGHBOUR (an anchor) when it stands at the top level and its town read as a town of THIS game's player's faction -
   never a teammate's or anyone else's outpost */
inline int ChainAnchor(int topLevel, int townRead, int townFactionMine)
{
    return (topLevel == 1 && townRead == 1 && townFactionMine == 1) ? 1 : 0;
}
/* 1 = the two centres are within dist of each other (x / z, edge included) */
inline int ChainWithin(double ax, double az, double bx, double bz, double dist)
{
    const double dx = ax - bx, dz = az - bz;
    return (dx * dx + dz * dz <= dist * dist) ? 1 : 0;
}
/* one piece of the solve: an anchor (outpost >= 0, cand 0) or a candidate (cand 1, outpost -1 until it joins) */
struct Piece
{
    double x, z;
    int outpost;      /* the outpost's number in the caller's own list (0..), -1 none */
    int cand;         /* 1 = a candidate */
    double nearest;   /* a joined candidate: the distance to the piece it joined by */
    int pass;         /* a joined candidate: the pass it joined in (1..), 0 not joined */
};
inline Piece MakeAnchor(double x, double z, int outpost) { Piece p; p.x = x; p.z = z; p.outpost = outpost; p.cand = 0; p.nearest = -1.0; p.pass = 0; return p; }
inline Piece MakeCandidate(double x, double z) { Piece p; p.x = x; p.z = z; p.outpost = -1; p.cand = 1; p.nearest = -1.0; p.pass = 0; return p; }

/* the passes: each candidate not yet joined takes the outpost of the nearest piece (anchor or a candidate joined in an EARLIER pass)
   within dist; equal distances to two outposts go to the lower outpost number (the caller numbers outposts in first-seen order, so a
   tie goes to the outpost seen first). All of a pass's joins are applied together at its
   end. Stops when a pass joins nothing. Returns the number joined; *passes = the passes that joined something. */
inline int ChainSolve(std::vector<Piece>* ps, double dist, int* passes)
{
    std::vector<Piece>& v = *ps;
    int joined = 0, used = 0;
    for (;;)
    {
        std::vector<int> to(v.size(), -1);
        std::vector<double> at(v.size(), -1.0);
        int any = 0;
        for (size_t i = 0; i < v.size(); ++i)
        {
            if (v[i].cand != 1 || v[i].outpost >= 0) continue;
            for (size_t j = 0; j < v.size(); ++j)
            {
                if (j == i || v[j].outpost < 0) continue;
                if (ChainWithin(v[i].x, v[i].z, v[j].x, v[j].z, dist) == 0) continue;
                const double dx = v[i].x - v[j].x, dz = v[i].z - v[j].z;
                const double d2 = dx * dx + dz * dz;
                if (to[i] < 0 || d2 < at[i] || (d2 == at[i] && v[j].outpost < to[i])) { to[i] = v[j].outpost; at[i] = d2; }
            }
            if (to[i] >= 0) any = 1;
        }
        if (any == 0) break;
        ++used;
        for (size_t i = 0; i < v.size(); ++i)
        {
            if (to[i] < 0) continue;
            v[i].outpost = to[i];
            v[i].nearest = std::sqrt(at[i]);
            v[i].pass = used;
            ++joined;
        }
    }
    if (passes != 0) *passes = used;
    return joined;
}

}   /* namespace wallchain */

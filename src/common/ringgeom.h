// ringgeom.h - the TEST-ONLY lever `buildtest ringpiece` (DEV build): where piece k of a closed ring of wall pieces goes and which way it
// faces. Pure, offline-tested. A ring of n pieces, each `side` long, is a regular n-sided figure around (cx, cz); piece k runs from corner k
// to corner k+1 (piece n-1 back to corner 0, so the ring closes). A wall piece's position is its START and its end is position +
// orientation * (0, 0, length) (build.cpp BdWallEndsPod), so the piece is placed at corner k turned to the heading atan2(dx, dz) - the
// convention of buildnear::ChainHeadingDeg and build.cpp BdQuatYawDeg. No engine type and no logging here.
#pragma once
#include <math.h>
#include <stdlib.h>

namespace ringgeom {

const int kMinPieces = 3, kMaxPieces = 64;
const float kMinSide = 5.0f, kMaxSide = 400.0f;
const double kPi = 3.14159265358979323846;

/* 1 when the lever's numbers make a ring: 3..64 pieces, a side of 5..400 units, k one of the pieces */
inline int ArgsOk(float side, int n, int k)
{
    return (n >= kMinPieces && n <= kMaxPieces && side >= kMinSide && side <= kMaxSide && k >= 0 && k < n) ? 1 : 0;
}

/* the distance from the centre to each corner of a regular n-sided ring whose sides are `side` long */
inline float Radius(float side, int n)
{
    return (float)(side / (2.0 * sin(kPi / n)));
}

/* corner k, at 360*k/n degrees from +z toward +x */
inline void Corner(float cx, float cz, float side, int n, int k, float* x, float* z)
{
    const double r = Radius(side, n), a = 2.0 * kPi * (double)(k % n) / (double)n;
    *x = (float)(cx + r * sin(a));
    *z = (float)(cz + r * cos(a));
}

/* a ring with a gate - four pieces on an isosceles trapezoid whose top side is the gate (`gate` long) and whose other three sides
   are walls (`side` long), so it closes with the engine's own piece lengths. Corners clockwise from the top left: C0 (cx - gate/2,
   cz + h/2), C1 (cx + gate/2, cz + h/2), C2 (cx + side/2, cz - h/2), C3 (cx - side/2, cz - h/2), h = sqrt(side^2 - ((side - gate)/2)^2);
   piece 0 (the gate) runs C0 -> C1, pieces 1..3 (walls) C1 -> C2 -> C3 -> C0. 1 when the numbers make one: a side of 5..400 and a gate of 5..side. */
const int kGatedPieces = 4;
inline int GatedOk(float side, float gate, int k)
{
    return (side >= kMinSide && side <= kMaxSide && gate >= kMinSide && gate <= side && k >= 0 && k < kGatedPieces) ? 1 : 0;
}
inline float GatedHeight(float side, float gate)
{
    const double o = (side - gate) / 2.0;
    return (float)sqrt((double)side * side - o * o);
}
inline void GatedCorner(float cx, float cz, float side, float gate, int k, float* x, float* z)
{
    const float h = GatedHeight(side, gate);
    switch (k % kGatedPieces)
    {
    case 0: *x = cx - gate / 2.0f; *z = cz + h / 2.0f; break;
    case 1: *x = cx + gate / 2.0f; *z = cz + h / 2.0f; break;
    case 2: *x = cx + side / 2.0f; *z = cz - h / 2.0f; break;
    default: *x = cx - side / 2.0f; *z = cz - h / 2.0f; break;
    }
}
inline void GatedPiece(float cx, float cz, float side, float gate, int k, float* sx, float* sz, float* headingDeg)
{
    float ex = 0.0f, ez = 0.0f;
    GatedCorner(cx, cz, side, gate, k, sx, sz);
    GatedCorner(cx, cz, side, gate, (k + 1) % kGatedPieces, &ex, &ez);
    *headingDeg = (float)(atan2((double)(ex - *sx), (double)(ez - *sz)) * 180.0 / kPi);
}

/* the gate with a CLEARANCE: the game refuses a gate whose end touches a wall already standing ("Too close to another building."). The top
   side is made gate + 2 * gap long and the gate is set in its middle, so each gate end is `gap` units from a wall end; walls 1..3 still
   start on the previous wall's end. gap 0 is GatedPiece's ring. 1 when the numbers make one: GatedOk with the widened top side, a gap of
   0..kMaxGap. */
const float kMaxGap = 20.0f;
inline int GatedGapOk(float side, float gate, float gap, int k)
{
    return (gap >= 0.0f && gap <= kMaxGap && gate >= kMinSide && GatedOk(side, gate + 2.0f * gap, k) != 0) ? 1 : 0;
}
inline void GatedGapPiece(float cx, float cz, float side, float gate, float gap, int k, float* sx, float* sz, float* headingDeg)
{
    const float slot = gate + 2.0f * gap;
    GatedPiece(cx, cz, side, slot, k, sx, sz, headingDeg);
    if ((k % kGatedPieces) == 0) *sx += gap;   /* the top side runs C0 -> C1 along +x: the gate starts gap units in */
}
/* `gate=<length>[,<gap>]` (the request line's character set has no '/'): 1 and the two numbers when it reads whole; gap 0 when absent */
inline int ParseGateSpec(const char* s, float* gate, float* gap)
{
    if (s == 0 || s[0] != 'g' || s[1] != 'a' || s[2] != 't' || s[3] != 'e' || s[4] != '=') return 0;
    char* e = 0;
    const double g = strtod(s + 5, &e);
    if (e == s + 5) return 0;
    double c = 0.0;
    if (*e == ',')
    {
        const char* b = e + 1;
        c = strtod(b, &e);
        if (e == b) return 0;
    }
    if (*e != 0) return 0;
    *gate = (float)g; *gap = (float)c;
    return 1;
}

/* `ringcheck`: the candidate centres, nearest first - a square grid `step` apart, `rings` squares out from the asked centre
   ((2 * rings + 1)^2 spots). Spot 0 is the centre; ring m (1..rings) holds 8m spots walked x = +m (z upward), z = +m (x downward),
   x = -m (z downward), z = -m (x upward). 1 and the offset for i < ScanCount, 0 otherwise. */
const int kMaxScanRings = 6;
inline int ScanCount(int rings)
{
    return (rings >= 0 && rings <= kMaxScanRings) ? (2 * rings + 1) * (2 * rings + 1) : 0;
}
inline int ScanOffset(int i, int rings, float step, float* dx, float* dz)
{
    if (i < 0 || i >= ScanCount(rings)) return 0;
    if (i == 0) { *dx = 0.0f; *dz = 0.0f; return 1; }
    int m = 1;
    while ((2 * m + 1) * (2 * m + 1) <= i) ++m;
    const int p = i - (2 * m - 1) * (2 * m - 1), t = p % (2 * m);
    int x = 0, z = 0;
    switch (p / (2 * m))
    {
    case 0: x = m; z = -m + 1 + t; break;
    case 1: x = m - 1 - t; z = m; break;
    case 2: x = -m; z = m - 1 - t; break;
    default: x = -m + 1 + t; z = -m; break;
    }
    *dx = x * step; *dz = z * step;
    return 1;
}

/* `ringcheck`: the six spots whose ground heights ringcheck reads for each centre - the widened top side's four corners
   C0..C3 (every wall end) and the gate's two ends. Spot s: 0..3 corner C0..C3, 4 the gate's start, 5 the gate's end (the gate runs
   +x along the top side, `gate` long). 1 and the spot for s in 0..kFlatSpots-1, 0 otherwise. */
const int kFlatSpots = 6;
inline int FlatSpot(float cx, float cz, float side, float gate, float gap, int s, float* x, float* z)
{
    if (s < 0 || s >= kFlatSpots) return 0;
    if (s < 4) { GatedCorner(cx, cz, side, gate + 2.0f * gap, s, x, z); return 1; }
    float hd = 0.0f;
    GatedGapPiece(cx, cz, side, gate, gap, 0, x, z, &hd);
    if (s == 5) *x += gate;
    return 1;
}
/* the highest minus the lowest of n heights; 0 for n < 1 */
inline float HeightSpread(const float* h, int n)
{
    if (h == 0 || n < 1) return 0.0f;
    float lo = h[0], hi = h[0];
    for (int i = 1; i < n; ++i) { if (h[i] < lo) lo = h[i]; if (h[i] > hi) hi = h[i]; }
    return hi - lo;
}
/* `ringcheck`: the centres to ask, flattest first. The spread is only an ORDER - whether a centre is used is the game's
   own place test and click checks. spread[i] is centre i's HeightSpread; readable[i] is 0 when one of its heights could not be read
   (that centre is left out, as is a spread that is not a number >= 0). Fills order[] with the kept centres' indices, smallest spread
   first, equal spreads in scan order (nearest first); returns how many. n outside 0..ScanCount(kMaxScanRings) gives 0. */
inline int FlatOrder(const float* spread, const int* readable, int n, int* order)
{
    if (spread == 0 || readable == 0 || order == 0 || n < 0 || n > ScanCount(kMaxScanRings)) return 0;
    int m = 0;
    for (int i = 0; i < n; ++i)
    {
        if (readable[i] == 0 || !(spread[i] >= 0.0f)) continue;
        int j = m;
        while (j > 0 && spread[order[j - 1]] > spread[i]) { order[j] = order[j - 1]; --j; }
        order[j] = i;
        ++m;
    }
    return m;
}

/* `ringpiece`: the engine pulls a wall or gate preview onto a standing piece's free end, as it does for a player, and that pull is what
   closes a ring. So a piece is clicked where the engine put its preview and the game's own place test and click checks decide - no distance
   limit of the lever's own. SnapSpotReads: 1 when the preview's spot was read (read != 0) and its x and z are numbers within +-1e6; 0 =
   the piece is not clicked. SnapDistance: the x / z distance from the asked spot to the preview's spot (the ringpiece line's snap=), -1
   when that spot does not read. */
inline int SnapSpotReads(int read, const float* at)
{
    if (read == 0 || at == 0) return 0;
    return (at[0] >= -1.0e6f && at[0] <= 1.0e6f && at[2] >= -1.0e6f && at[2] <= 1.0e6f) ? 1 : 0;
}
inline float SnapDistance(int read, const float* at, const float* asked)
{
    if (SnapSpotReads(read, at) == 0 || asked == 0) return -1.0f;
    const double dx = (double)at[0] - (double)asked[0], dz = (double)at[2] - (double)asked[2];
    return (float)sqrt(dx * dx + dz * dz);
}

/* piece k: its start (corner k) and its heading in degrees toward corner k+1, in (-180, 180] */
inline void Piece(float cx, float cz, float side, int n, int k, float* sx, float* sz, float* headingDeg)
{
    float ex = 0.0f, ez = 0.0f;
    Corner(cx, cz, side, n, k, sx, sz);
    Corner(cx, cz, side, n, (k + 1) % n, &ex, &ez);
    *headingDeg = (float)(atan2((double)(ex - *sx), (double)(ez - *sz)) * 180.0 / kPi);
}

}   // namespace ringgeom

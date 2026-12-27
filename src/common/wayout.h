#pragma once
#include <math.h>
#include <string.h>
#include <string>
/* wayout.h - whether a character is trapped by the game's own walking map, the nearest open ground it can be put on, and which line
   /unstuck answers: the choices and the search over many frames, pure so the offline suite runs them. The engine reads are in
   coop-plugin/wayout.cpp.

   THE QUESTION. The game's route test (1.0.65 0x3A5D40 / 1.0.68 0x3A5E80) answers whether the walking map links one spot to another.
   It is asked from the character's floor to outdoor points around it, 900 to 3500 away. One link = free. The test looks only at links: a
   door is a face of the map that is marked open or shut, never a missing link, so a house with a shut or locked door still has a way
   out. An answer that is missing is never taken as 'no way'.

   LOCKED IN. So a second question is asked where a door can hold this player (THE LOCKED DOORS below): the character is trapped too when
   every way out leads through a shut door or gate this player may not open now. */

namespace wayout {

/* an answer of the engine's map calls: busy = another thread held the map, nothing was read; rebuilding = only Asker::Map says it */
enum { kBusy = -1, kNo = 0, kYes = 1, kUnasked = 2, kRebuilding = 3 };
inline const char* AnswerWord(int a) { return a == kYes ? "way" : (a == kNo ? "none" : (a == kBusy ? "busy" : "not-asked")); }

const int kNoPiece = -1;                    /* the face key of a spot that is off the walking map */
const int kNaturalMark = -1;                /* a face's mark: natural ground; a door, a gate's or a building's space has another */
const int kMarkUnread = -2147483647 - 1;
const float kFloorReach = 1000.0f;          /* a character off the map is judged from the nearest floor within this */
const float kGoalDrop = 10.0f;              /* the engine finds a goal's face by looking straight up from it, so a goal is handed over this far below its floor */
const float kWaterHeight = 100.0f;          /* the game's water surface (0x1682250 in 1.0.65, F1212) */
const float kDryAbove = 2.0f;               /* dry ground is higher than the water by more than this */
const float kFar = 900.0f;                  /* a spot counts only with a way to other ground more than this far from it */

struct Spot { float p[3]; };

inline Spot GoalUnder(const Spot& s) { Spot g = s; g.p[1] -= kGoalDrop; return g; }
inline float Dist(const Spot& a, const Spot& b)
{
    const float x = a.p[0] - b.p[0], y = a.p[1] - b.p[1], z = a.p[2] - b.p[2];
    return sqrtf(x * x + y * y + z * z);
}
inline float FlatDist(const Spot& a, const Spot& b)
{
    const float x = a.p[0] - b.p[0], z = a.p[2] - b.p[2];
    return sqrtf(x * x + z * z);
}

/* THE OUTER POINTS: four rings of eight. Two asked spots are farther apart than twice the reach, so no point is found twice. A point the
   search moved nearer than kOuterMin is not used */
const int kOuterRings = 4, kOuterDirs = 8, kOuters = kOuterRings * kOuterDirs;
const float kOuterReach = 200.0f, kOuterMin = 800.0f;
const int kOutersNeeded = 3;                /* fewer usable points than this prove nothing */
inline void OuterSample(int i, float* dx, float* dz)
{
    static const float ring[kOuterRings] = { 900.0f, 1500.0f, 2500.0f, 3500.0f };
    const float r = ring[i / kOuterDirs], a = 0.785398163f * (float)(i % kOuterDirs);
    *dx = r * cosf(a);
    *dz = r * sinf(a);
}
/* one outer point: goalOk = the engine finds its face again as a goal (a route to a goal it cannot find reads 'none' whatever the links
   are); route = the character's */
struct Outer { Spot at; int found; int key; int mark; int goalOk; int route; float dist; };
inline int OuterUsable(const Outer& o) { return (o.found == kYes && o.goalOk == kYes) ? 1 : 0; }

/* the face the routes are asked from: the character's own, else the nearest floor's; kNoPiece = neither */
inline int StartKey(int own, int floorFound, int floorKey) { return own != kNoPiece ? own : (floorFound == kYes ? floorKey : kNoPiece); }

enum { kCantTell = 0, kFree = 1, kTrapped = 2 };
inline int Judge(int startKey, const Outer* o, int n)
{
    if (startKey == kNoPiece) return kCantTell;
    int none = 0, busy = 0;
    for (int i = 0; i < n; ++i)
    {
        if (o[i].found == kBusy || (o[i].found == kYes && o[i].goalOk == kBusy)) { ++busy; continue; }
        if (OuterUsable(o[i]) == 0) continue;
        if (o[i].route == kYes) return kFree;
        if (o[i].route == kNo) ++none; else ++busy;
    }
    return (busy == 0 && none >= kOutersNeeded) ? kTrapped : kCantTell;
}
inline const char* VerdictWord(int v) { return v == kFree ? "FREE" : (v == kTrapped ? "TRAPPED" : "CAN'T-TELL"); }

/* ---- THE MAP'S OWN FACES ----
   A face key is its map piece's place in the world's list (top ten bits) and the face's number in the piece. A piece holds its own rows
   and two lists a cut in the map makes: rows that stand in for its own (a table gives the new place, -1 = not cut) and rows added, counted
   on from its own. The four readers below follow the engine's own (1.0.65 0x2FAD30 the corners of an edge, 0x3A3D70 a face's edges, both
   kinds, and the neighbour over each). Plain memory reads: the caller guards them. */
const int kFaceCorners = 64, kFaceLinks = 96;   /* the map files hold at most 36 and 14 */
struct Face
{
    int key, mark;
    int inside;              /* 1 = of a building's inside */
    int corners, links;
    int cut;                 /* 1 = it has more corners or links than fit here */
    Spot corner[kFaceCorners];   /* game units */
    int link[kFaceLinks];        /* the keys of the faces beside it */
};
inline int FaceKey(int place, int face) { return (int)(((unsigned int)place << 22) | ((unsigned int)face & 0x3FFFFFu)); }
inline int PlaceOf(int key) { return (int)((unsigned int)key >> 22); }
inline int FaceOf(int key) { return (int)((unsigned int)key & 0x3FFFFFu); }
inline int InsideId(unsigned int pieceId) { return pieceId > 0xFFFFu ? 1 : 0; }

const size_t kPcFaces = 0x10, kPcEdges = 0x20, kPcCorners = 0x30, kPcMarks = 0x40, kPcMarkStep = 0x48, kPcTurn = 0x70;
const size_t kPcEdgeCuts = 0xD0, kPcFaceCuts = 0xE0, kPcCutFaces = 0xF0, kPcCutEdges = 0x100, kPcMadeFaces = 0x110, kPcMadeEdges = 0x120;
const size_t kPcMadeCorners = 0x130, kPcCutMarks = 0x160, kPcMadeMarks = 0x180;
const size_t kPcCount = 8;                  /* each list: its address, then how many rows */
const size_t kFaceRow = 16, kEdgeRow = 20, kCornerRow = 16;
const unsigned char kEdgeOther = 0x40;      /* an edge whose neighbour is of another piece: its key is whole */

inline int PcInt(const char* p, size_t at) { return *(const int*)(p + at); }
inline const char* PcPtr(const char* p, size_t at) { return *(const char* const*)(p + at); }
inline int FaceCount(const char* piece) { return PcInt(piece, kPcFaces + kPcCount) + PcInt(piece, kPcMadeFaces + kPcCount); }
/* row i of one of the piece's lists; 0 = no such row */
inline const char* PcRow(const char* piece, int i, size_t own, size_t cuts, size_t cut, size_t made, size_t size)
{
    const int n = PcInt(piece, own + kPcCount);
    if (i < 0 || i >= n + PcInt(piece, made + kPcCount)) return 0;
    if (i >= n) return PcPtr(piece, made) + (size_t)(i - n) * size;
    const int c = PcInt(piece, cuts + kPcCount) != 0 ? ((const int*)PcPtr(piece, cuts))[i] : -1;
    return c == -1 ? PcPtr(piece, own) + (size_t)i * size : PcPtr(piece, cut) + (size_t)c * size;
}
inline int FaceMark(const char* piece, int face)
{
    const int own = PcInt(piece, kPcFaces + kPcCount), step = PcInt(piece, kPcMarkStep);
    if (step == 0 || face < 0 || face >= FaceCount(piece)) return kMarkUnread;
    if (face >= own) return ((const int*)PcPtr(piece, kPcMadeMarks))[(size_t)(face - own) * (size_t)step];
    const int c = PcInt(piece, kPcFaceCuts + kPcCount) != 0 ? ((const int*)PcPtr(piece, kPcFaceCuts))[face] : -1;
    return c == -1 ? ((const int*)PcPtr(piece, kPcMarks))[(size_t)face * (size_t)step] : ((const int*)PcPtr(piece, kPcCutMarks))[(size_t)c * (size_t)step];
}
/* corner i in game units: turned and moved by the piece, then from the map's units (a tenth, counted from `origin`) */
inline int CornerAt(const char* piece, int i, const float* origin, Spot* out)
{
    const int n = PcInt(piece, kPcCorners + kPcCount);
    if (i < 0 || i >= n + PcInt(piece, kPcMadeCorners + kPcCount)) return 0;
    const float* v = (const float*)(i < n ? PcPtr(piece, kPcCorners) + (size_t)i * kCornerRow : PcPtr(piece, kPcMadeCorners) + (size_t)(i - n) * kCornerRow);
    const float* t = (const float*)(piece + kPcTurn);
    for (int k = 0; k < 3; ++k) out->p[k] = (t[k] * v[0] + t[4 + k] * v[1] + t[8 + k] * v[2] + t[12 + k] - origin[k]) * 10.0f;
    return 1;
}
/* a face of the piece at `place`: kYes, kNo = no such face, or one the cuts have taken away */
inline int ReadFace(const char* piece, unsigned int pieceId, int place, int face, const float* origin, Face* f)
{
    f->key = FaceKey(place, face); f->mark = FaceMark(piece, face); f->inside = InsideId(pieceId);
    f->corners = 0; f->links = 0; f->cut = 0;
    const char* row = PcRow(piece, face, kPcFaces, kPcFaceCuts, kPcCutFaces, kPcMadeFaces, kFaceRow);
    if (row == 0 || f->mark == kMarkUnread) return kNo;
    const int first[2] = { *(const int*)row, *(const int*)(row + 4) }, count[2] = { *(const short*)(row + 8), *(const short*)(row + 10) };
    if (first[0] == -1 || count[0] <= 0) return kNo;
    for (int part = 0; part < 2; ++part)   /* the face's own edges, whose first corners are the face's, then the extra ones, which hold neighbours only */
        for (int i = 0; i < count[part] && first[part] != -1; ++i)
        {
            const char* e = PcRow(piece, first[part] + i, kPcEdges, kPcEdgeCuts, kPcCutEdges, kPcMadeEdges, kEdgeRow);
            if (e == 0) return kNo;
            if (part == 0)
            {
                if (f->corners >= kFaceCorners) f->cut = 1;
                else if (CornerAt(piece, *(const int*)e, origin, &f->corner[f->corners++]) == 0) return kNo;
            }
            const int to = *(const int*)(e + 12);
            if (to == -1) continue;
            if (f->links >= kFaceLinks) { f->cut = 1; continue; }
            f->link[f->links++] = (*(const unsigned char*)(e + 16) & kEdgeOther) != 0 ? to : FaceKey(place, FaceOf(to));
        }
    return kYes;
}

/* seen from above: the face's size in square units, a point inside it (the middle of its surface: a face has no dent, so its middle is in
   it), that point's distance to the nearest edge, and the distance from a point to the face (0 = over it) */
inline float FaceSize(const Face& f)
{
    float a = 0.0f;
    for (int i = 1; i + 1 < f.corners; ++i)
        a += (f.corner[i].p[0] - f.corner[0].p[0]) * (f.corner[i + 1].p[2] - f.corner[0].p[2]) - (f.corner[i].p[2] - f.corner[0].p[2]) * (f.corner[i + 1].p[0] - f.corner[0].p[0]);
    return fabsf(a) * 0.5f;
}
inline int FaceMiddle(const Face& f, Spot* out)
{
    float all = 0.0f, sum[3] = { 0.0f, 0.0f, 0.0f };
    for (int i = 1; i + 1 < f.corners; ++i)
    {
        float u[3], v[3];
        for (int k = 0; k < 3; ++k) { u[k] = f.corner[i].p[k] - f.corner[0].p[k]; v[k] = f.corner[i + 1].p[k] - f.corner[0].p[k]; }
        const float a = u[0] * v[2] - u[2] * v[0];
        all += a;
        for (int k = 0; k < 3; ++k) sum[k] += a * (u[k] + v[k]) / 3.0f;
    }
    if (fabsf(all) < 0.01f) return 0;
    for (int k = 0; k < 3; ++k) out->p[k] = f.corner[0].p[k] + sum[k] / all;
    return 1;
}
inline float EdgeAway(const Spot& a, const Spot& b, const Spot& s)
{
    const float x = b.p[0] - a.p[0], z = b.p[2] - a.p[2], l = x * x + z * z;
    float t = l > 0.0f ? ((s.p[0] - a.p[0]) * x + (s.p[2] - a.p[2]) * z) / l : 0.0f;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    const float dx = a.p[0] + t * x - s.p[0], dz = a.p[2] + t * z - s.p[2];
    return sqrtf(dx * dx + dz * dz);
}
inline float FaceRoom(const Face& f, const Spot& s)
{
    float best = 1.0e9f;
    for (int i = 0; i < f.corners; ++i) { const float d = EdgeAway(f.corner[i], f.corner[(i + 1) % f.corners], s); if (d < best) best = d; }
    return best;
}
inline float FaceAway(const Face& f, const Spot& s)
{
    int left = 0, right = 0;
    for (int i = 0; i < f.corners; ++i)
    {
        const Spot& a = f.corner[i]; const Spot& b = f.corner[(i + 1) % f.corners];
        const float c = (b.p[0] - a.p[0]) * (s.p[2] - a.p[2]) - (b.p[2] - a.p[2]) * (s.p[0] - a.p[0]);
        if (c > 0.0f) ++left; else if (c < 0.0f) ++right;
    }
    return (f.corners > 2 && (left == 0 || right == 0) && left + right > 0) ? 0.0f : FaceRoom(f, s);
}

/* ---- THE SPOT ----
   The middle of the nearest face that is natural ground, dry, big enough, and has a way out: a walk over the map's links from it reaches
   other natural dry ground more than kFar away. The walk crosses water (a character that cannot swim walks on the bed) and open doors,
   and stops only at a shut door, as the engine's own walker does (1.0.65 0x3B57A0).

   WALLED SPACES. The engine numbers every space behind a gate, a player's base as well as a town, and a player's base that cannot be
   reached although it has no gate (1.0.65 0x2EF460, 0x2EE5C0). It writes the number * 16 + the kind of surface into the faces' marks
   (0x2ED420), so plain ground is 16 in space 1, 32 in space 2, and 0 where a number was taken back. For a spot in a walled space only
   ground outside all of them is far ground: a large town with its gates shut is no way out. */
const int kTownMark = 16;                   /* plain ground in walled space 1 */
const int kShutMark = 5;                    /* a shut door */
const float kSizeMin = 400.0f;              /* square units */
const float kRoomMin = 5.0f;                /* the spot is at least this far from every edge of its face: a body stands there */
const float kGroundOff = 30.0f;             /* the ground's height at the spot is this near the face's: nothing lies between them */
const float kNear = 1000.0f, kWide = 3500.0f;   /* faces are looked for within the first, then within the second */
const float kFarSize = 2500.0f;             /* the far ground adds up to at least this many square units: a sliver between rocks is no way out */
const float kAreaSide = 4608.0f;            /* the world is 64 by 64 areas of this side; an outdoor piece's id is its area's x + 256 * its z */

inline int WallCode(int m) { return m > 15 ? m >> 4 : 0; }   /* the walled space a face lies in, 0 = none */
inline int NaturalMark(int m) { return (m == kNaturalMark || (m >= 0 && (m & 15) == 0)) ? 1 : 0; }
inline int GroundFace(const Face& f)   /* natural and dry, all of it */
{
    if (f.inside != 0 || f.corners < 3 || f.cut != 0 || NaturalMark(f.mark) == 0) return 0;
    for (int i = 0; i < f.corners; ++i) if (!(f.corner[i].p[1] > kWaterHeight + kDryAbove)) return 0;
    return 1;
}
/* how far a place is from the area of an outdoor piece's id */
inline float AreaAway(unsigned int id, const Spot& s)
{
    const float x = ((float)(id & 0xFFu) - 32.0f) * kAreaSide, z = ((float)((id >> 8) & 0xFFu) - 32.0f) * kAreaSide;
    const float dx = s.p[0] < x ? x - s.p[0] : (s.p[0] > x + kAreaSide ? s.p[0] - x - kAreaSide : 0.0f);
    const float dz = s.p[2] < z ? z - s.p[2] : (s.p[2] > z + kAreaSide ? s.p[2] - z - kAreaSide : 0.0f);
    return sqrtf(dx * dx + dz * dz);
}
inline int AreasWithin(const Spot& s, float reach)
{
    const int x = (int)floorf(s.p[0] / kAreaSide) + 32, z = (int)floorf(s.p[2] / kAreaSide) + 32;   /* reach is under one area's side */
    int n = 0;
    for (int a = x - 1; a <= x + 1; ++a)
        for (int b = z - 1; b <= z + 1; ++b)
            if (a >= 0 && a < 64 && b >= 0 && b < 64 && AreaAway((unsigned int)(a + 256 * b), s) <= reach) ++n;
    return n;
}

/* why a candidate is taken or refused; kSpotAsk = not known yet, kSpotUnsure = something on its way could not be read */
enum { kSpotAsk = 0, kSpotGood, kSpotLost, kSpotGround, kSpotNoWay, kSpotUnsure, kSpotWhys };
inline const char* SpotWord(int w)
{
    static const char* const n[kSpotWhys] = { "not-asked", "good", "face-lost", "ground-off", "no-way", "unsure" };
    return (w >= 0 && w < kSpotWhys) ? n[w] : "?";
}
/* one candidate; ways = faces of far ground its walk reached, walked = faces the walk read; floor = the face's own height at the spot;
   reached = 1: the asked character has a route to it. asked: 0 = not begun, 1 = its walk runs, 2 = the route is to be asked */
struct Cand { Spot at; int key; int mark; float size; float room; float dist; int asked; int why; int ways; int walked; float floor; int reached; };
inline void CandClear(Cand* c) { memset(c, 0, sizeof *c); c->key = kNoPiece; c->mark = kMarkUnread; }
/* the spot of a face; 0 = the face is no candidate */
inline int CandOf(const Face& f, Cand* c)
{
    CandClear(c);
    if (GroundFace(f) == 0) return 0;
    c->key = f.key; c->mark = f.mark; c->size = FaceSize(f);
    if (c->size < kSizeMin || FaceMiddle(f, &c->at) == 0) return 0;
    c->room = FaceRoom(f, c->at); c->floor = c->at.p[1];
    return c->room >= kRoomMin ? 1 : 0;
}
/* into the list kept nearest first; a face already listed is not listed again, and a full list drops its farthest. 1 = listed, 0 = listed
   before, -1 = one was dropped */
inline int AddCand(Cand* list, int* n, int cap, const Cand& c)
{
    for (int i = 0; i < *n; ++i) if (list[i].key == c.key) return 0;
    int k = *n, got = 1;
    if (k >= cap)
    {
        if (cap <= 0 || list[cap - 1].dist <= c.dist) return -1;
        k = cap - 1; got = -1;
    }
    else ++*n;
    while (k > 0 && list[k - 1].dist > c.dist) { list[k] = list[k - 1]; --k; }
    list[k] = c;
    return got;
}

/* THE WALK from one face over the links, nearest links first: the faces seen are its queue, `slot` finds them again */
const int kWalkFaces = 16384, kWalkSlots = 32768;
struct Walk { int n, next; int out, ways, gone, full, edge; float farSize; int seen[kWalkFaces]; int slot[kWalkSlots]; };   /* edge = 1: a face lay beyond kWide */
inline void WalkSee(Walk* w, int key)
{
    unsigned int h = ((unsigned int)key * 2654435761u) >> 17;
    for (; w->slot[h] != kNoPiece; h = (h + 1u) & (unsigned int)(kWalkSlots - 1)) if (w->slot[h] == key) return;
    if (w->n >= kWalkFaces) { w->full = 1; return; }
    w->slot[h] = key;
    w->seen[w->n++] = key;
}
inline void WalkClear(Walk* w)
{
    w->n = w->next = w->out = w->ways = w->gone = w->full = w->edge = 0; w->farSize = 0.0f;
    memset(w->slot, 0xFF, sizeof w->slot);
}
inline void WalkBegin(Walk* w, int key) { WalkClear(w); WalkSee(w, key); }
/* a set of faces: all zeros = empty, a slot holds the key + 1. A full set takes no more */
struct KeySet { int n; int slot[kWalkSlots]; };
inline unsigned int KeySlot(const KeySet& s, int key)   /* the key's slot, or the free one it would take */
{
    unsigned int h = ((unsigned int)key * 2654435761u) >> 17;
    while (s.slot[h] != 0 && s.slot[h] != key + 1) h = (h + 1u) & (unsigned int)(kWalkSlots - 1);
    return h;
}
inline int SetHas(const KeySet& s, int key) { return s.slot[KeySlot(s, key)] != 0 ? 1 : 0; }
inline void SetAdd(KeySet* s, int key)
{
    const unsigned int h = KeySlot(*s, key);
    if (s->slot[h] != 0 || s->n >= kWalkFaces) return;
    s->slot[h] = key + 1; ++s->n;
}

/* THE LOCKED DOORS: the doors and gates near the character that this game's player may not open now, listed by the engine side with the
   same question that refuses the open. A walk from the character's own face over the map's links, through every other door, tells whether
   they hold it in: it ends at these doors only. Reaching natural dry ground outside all walled spaces and more than kFar away = a way out;
   a walk that ends without it, and met one of these doors, is the space they close, seen whole.

   A door's faces are those the engine marks open or shut with it: the ones that touch the door's box round its closed place, five lower at
   the bottom (1.0.65 0x3A5F30, 0x3A68C0). Only a face marked shut stops the walk: a gate that stands open lets it through. */
const int kDoors = 512, kDoorAreas = 9;     /* doors listed; the areas asked, one a part: the character's own and the eight round it */
const int kDoorFaces = 64;                  /* a doorway's faces read for a character that stands in it */
const float kDoorUnder = 5.0f, kDoorSlack = 2.0f;   /* the engine's search takes a face by its padded box */
struct Door
{
    const void* door; const void* house;    /* names only: nothing is read through them here */
    int area[2];             /* the area the house is listed in */
    float lo[3], hi[3];      /* the box */
    float at[2], out[2];     /* its middle on x and z, and the way from its inner to its outer side */
    int met;                 /* 1 = the character's own walk ended at it */
};
struct Doors { int n, met, more, unread; Door door[kDoors]; };   /* more = the list was full; unread = a locked door, or an area, that could not be read */
/* at = the closed door's middle, half = half its size, outer and inner = the engine's points on its two sides */
inline void DoorBox(Door* d, const float* at, const float* half, const float* outer, const float* inner)
{
    for (int k = 0; k < 3; ++k) { d->lo[k] = at[k] - half[k] - kDoorSlack; d->hi[k] = at[k] + half[k] + kDoorSlack; }
    d->lo[1] -= kDoorUnder;
    d->at[0] = at[0]; d->at[1] = at[2];
    d->out[0] = outer[0] - inner[0]; d->out[1] = outer[2] - inner[2];
}
inline Door* DoorAdd(Doors* l, const Door& d)
{
    if (l->n >= kDoors) { l->more = 1; return 0; }
    l->door[l->n] = d; l->door[l->n].met = 0;
    return &l->door[l->n++];
}
/* the listed door a shut face belongs to, 0 = none */
inline Door* DoorOf(Doors* l, const Face& f)
{
    if (f.mark != kShutMark || f.corners < 1) return 0;
    float lo[3], hi[3];
    for (int k = 0; k < 3; ++k)
    {
        lo[k] = hi[k] = f.corner[0].p[k];
        for (int i = 1; i < f.corners; ++i) { const float v = f.corner[i].p[k]; if (v < lo[k]) lo[k] = v; if (v > hi[k]) hi[k] = v; }
    }
    for (int i = 0; i < l->n; ++i)
    {
        Door& d = l->door[i];
        if (lo[0] <= d.hi[0] && hi[0] >= d.lo[0] && lo[1] <= d.hi[1] && hi[1] >= d.lo[1] && lo[2] <= d.hi[2] && hi[2] >= d.lo[2]) return &d;
    }
    return 0;
}
inline void DoorMet(Doors* l, Door* d) { if (d->met == 0) { d->met = 1; ++l->met; } }
/* above 0 = on its outer side, below 0 = on its inner side */
inline float DoorSide(const Door& d, const Spot& s) { return (s.p[0] - d.at[0]) * d.out[0] + (s.p[2] - d.at[1]) * d.out[1]; }

/* THE SEARCH, over many frames: the first reading (trapped or not), for a trapped character the spot, and with `use` the second reading
   and the spot asked again, both just before the caller moves the character. The spot: the faces within kNear are read, one map piece a
   frame, and the candidates walked from, nearest first; when none has a way out, the faces from there to kWide.

   A frame's part ends once it has used kStepMs; the smallest part is one outer point (two floor searches, two route tests), kFindFaces
   faces of a piece, or kWalkPart faces of a walk. A call that finds the map held is asked again next frame. The answers of one search
   are all about one map: the map's mark is compared before and after every part, and a map that changed or is being rebuilt starts the
   search again from its first reading. (One frame would not hold the map still either: the engine's other threads take it between two
   calls.) A rebuild removes a piece and adds the new one later; until then a route test over it answers 'none'.

   Trapped is judged from a few outer points, and all of them can lie on ground that is cut off itself. So the route from the character to
   the chosen spot is asked too, in both readings: a character that can walk there is not trapped and is not moved.

   A walk that ends without a way out has seen a closed pocket whole, unless it met a face beyond kWide: none of the pocket's faces is
   walked from again or listed as a candidate again. When the list was too short for all candidates, the faces of that reach are read
   again without those already tried.

   A character that is locked in is searched a spot for in the same way, with three differences. The space the doors close is one more
   closed pocket. The spot's far ground lies outside every walled space, whatever space the spot is in; and as every spot's walk stops at
   each shut door, the spot is in nobody's locked space. The route from the character to the spot is not asked: it leads through doors. The
   second reading walks from the character again, with the doors listed anew.

   'No open ground' is said only when all of it was read: an area of the map not loaded, a walk that met a piece not there or grew past
   its list, or more tried faces than are remembered makes the search end as unsure instead. */
const double kStepMs = 1.0;
const double kAgainMs = 1000.0;             /* the second reading begins at least this long after the first ended */
const double kSearchMs = 10000.0;           /* a search longer than this ends without an answer */
const float kMovedMax = 50.0f;              /* a character this far from its first reading is not moved */
const float kOnPointReach = 20.0f;          /* the face at a point already on the map */
const int kFindFaces = 256, kWalkPart = 64; /* faces a part reads */
const int kCands = 64;                      /* candidates kept, nearest first */

/* the verdict's reading; outers = -1: nothing read yet */
struct Reading
{
    Spot pos;                /* the character's position */
    int key;                 /* the face it stands on, kNoPiece = off the walking map */
    unsigned int pieceId;    /* that face's map piece: above 0xFFFF = a building's inside; 0 = unread */
    int mark;                /* that face's mark */
    int floorFound;          /* off the map: whether a floor is near (kUnasked = it stands on the map) */
    Spot floor;              /* that floor */
    int start;               /* StartKey */
    int terrainRead;         /* 1 = terrain holds the ground's height at the position */
    float terrain;
    int code;                /* the enclosure code: 0 = open outside, above 0 = behind that number of door or gate, -1 = none known */
    Outer outer[kOuters];
    int outers;              /* how many were asked: the first way out ends it */
    int verdict;             /* Judge */
};
inline void ReadingClear(Reading* r)
{
    memset(r, 0, sizeof *r);
    r->key = kNoPiece; r->mark = kMarkUnread; r->floorFound = kUnasked; r->start = kNoPiece; r->code = -1; r->outers = -1; r->verdict = kCantTell;
}

/* whether the map is at rest. A finished piece goes from the engine's results to its waiting list and from there into the map, the last
   step under the map's lock; asked in that order, a piece on its way is met at one of the three */
struct RestReads
{
    virtual ~RestReads() {}
    virtual int Results() = 0;   /* 1 = a finished piece is not yet taken over, or this was not read */
    virtual int Waiting() = 0;   /* 1 = a piece waits to be added, or this was not read */
    virtual int Locked() = 0;    /* 1 = another thread holds the map */
};
inline int AtRest(RestReads* r)
{
    if (r->Results() != 0) return kRebuilding;
    if (r->Waiting() != 0) return kRebuilding;
    return r->Locked() != 0 ? kBusy : kYes;
}

/* what the search asks: the engine in the game, a made map in the offline suite. kBusy = the map was held: nothing was answered */
struct Asker
{
    virtual ~Asker() {}
    virtual double Ms() = 0;
    virtual int Map(unsigned int* mark) = 0;   /* kYes = at rest, *mark names it; kRebuilding; kBusy; kNo = no map, or its calls are off */
    virtual int Body(Reading* r) = 0;          /* pos, key, pieceId, mark, terrain, code; kNo = the character cannot be read */
    virtual Spot AskAt(const Spot& from, float dx, float dz) = 0;   /* where a floor is looked for */
    virtual int Outside(const Spot& at, float reach, Spot* out) = 0;
    virtual int Floor(const Spot& at, float reach, int waterToo, Spot* out, int* key) = 0;
    virtual int Route(int key, const Spot& floor) = 0;
    virtual int Mark(int key, int* mark) = 0;
    virtual int Places(int* n) = 0;            /* how many places the world's list of pieces has */
    virtual int Piece(int place, unsigned int* id, int* faces) = 0;   /* kNo = the place is empty */
    virtual int FaceAt(int key, int natural, Face* f) = 0;   /* kNo = no such face, or with `natural` one of another kind (told by its mark alone) */
    virtual int Ground(const Spot& at, float* height) = 0;   /* the terrain's height; kNo = none there, kUnasked = it cannot be read */
    /* the locked doors of one of the kDoorAreas areas round `at`, added to the list; kUnasked = no door can hold this player now */
    virtual int DoorsIn(const Spot& at, int area, Doors* list) { (void)at; (void)area; (void)list; return kUnasked; }
};

/* one part of a reading: kYes = it is whole, kNo = more to ask, kBusy = the same part again, kUnasked = the character cannot be read */
inline int ReadPart(Reading* r, Asker* a)
{
    if (r->outers < 0)
    {
        Reading b;
        ReadingClear(&b);
        const int got = a->Body(&b);
        if (got != kYes) return got == kBusy ? kBusy : kUnasked;
        int floorKey = kNoPiece;
        if (b.key == kNoPiece)
        {
            b.floorFound = a->Floor(b.pos, kFloorReach, 1, &b.floor, &floorKey);
            if (b.floorFound == kBusy) return kBusy;
        }
        b.start = StartKey(b.key, b.floorFound, floorKey);
        b.outers = 0;
        *r = b;
        return b.start == kNoPiece ? kYes : kNo;
    }
    Outer o;
    Spot on;
    float dx, dz;
    memset(&o, 0, sizeof o);
    o.key = kNoPiece; o.mark = kMarkUnread; o.goalOk = kUnasked; o.route = kUnasked;
    OuterSample(r->outers, &dx, &dz);
    o.found = a->Outside(a->AskAt(r->pos, dx, dz), kOuterReach, &o.at);
    if (o.found == kBusy) return kBusy;
    if (o.found == kYes)
    {
        o.dist = FlatDist(o.at, r->pos);
        if (o.dist < kOuterMin) o.found = kNo;
    }
    if (o.found == kYes)
    {
        const int f = a->Floor(o.at, kOnPointReach, 0, &on, &o.key);
        if (f == kBusy) return kBusy;
        if (f != kYes) o.key = kNoPiece;
        if (o.key != kNoPiece && a->Mark(o.key, &o.mark) == kBusy) return kBusy;
        o.goalOk = o.key == kNoPiece ? kNo : a->Route(o.key, o.at);
        if (o.goalOk == kBusy) return kBusy;
        if (OuterUsable(o) != 0) o.route = a->Route(r->start, o.at);
        if (o.route == kBusy) return kBusy;
    }
    r->outer[r->outers++] = o;
    if (o.route != kYes && r->outers < kOuters) return kNo;
    r->verdict = Judge(r->start, r->outer, r->outers);
    return kYes;
}

/* one part of a walk from `from`, which lies in the walled space `wall` (0 = in none): kYes = it is over (out = 1: it reached far ground),
   kNo = more to read, kBusy. A face is judged when it is read, so a link into a shut door or beyond kWide ends there. own = the listed
   doors: the character's own walk, which only they stop; 0 = a spot's walk, which every shut door stops */
inline int WalkStep(Walk* w, const Spot& from, int wall, Doors* own, Asker* a)
{
    Face f;
    for (int i = 0; i < kWalkPart; ++i)
    {
        if (w->next >= w->n) return kYes;
        const int g = a->FaceAt(w->seen[w->next], 0, &f);
        if (g == kBusy) return kBusy;
        const int first = w->next++ == 0 ? 1 : 0;
        if (g != kYes) { ++w->gone; continue; }
        if (first == 0)
        {
            if (f.mark == kShutMark)
            {
                Door* d = own != 0 ? DoorOf(own, f) : 0;
                if (d != 0) DoorMet(own, d);
                if (own == 0 || d != 0) continue;
            }
            const float away = FaceAway(f, from);
            if (away > kWide) { w->edge = 1; continue; }
            if (away > kFar && GroundFace(f) != 0 && (wall == 0 || WallCode(f.mark) == 0))
            {
                ++w->ways; w->farSize += FaceSize(f);
                if (w->farSize >= kFarSize) { w->out = 1; return kYes; }
            }
        }
        if (f.cut != 0) w->full = 1;
        for (int k = 0; k < f.links; ++k) WalkSee(w, f.link[k]);
    }
    return kNo;
}
/* the own walk of a character that stands in a locked doorway begins at the faces beside the doorway on the character's side of it. None
   found, or a doorway too large = the walk is not whole. kYes, or kBusy = the same again */
inline int DoorStart(Walk* w, Doors* l, const Spot& from, int key, const Door& at, Asker* a)
{
    int face[kDoorFaces], n = 1;
    const float side = DoorSide(at, from);
    Face f, g;
    Spot m;
    WalkClear(w);
    face[0] = key;
    for (int i = 0; i < n; ++i)
    {
        int got = a->FaceAt(face[i], 0, &f);
        if (got == kBusy) return kBusy;
        if (got != kYes) { ++w->gone; continue; }
        Door* d = DoorOf(l, f);
        if (d != 0) DoorMet(l, d);
        if (f.cut != 0) w->full = 1;
        for (int k = 0; k < f.links; ++k)
        {
            got = a->FaceAt(f.link[k], 0, &g);
            if (got == kBusy) return kBusy;
            if (got != kYes) { ++w->gone; continue; }
            if (DoorOf(l, g) == 0) { if (FaceMiddle(g, &m) == 0) m = g.corner[0]; if (DoorSide(at, m) * side > 0.0f) WalkSee(w, g.key); continue; }
            int seen = 0;
            for (int j = 0; j < n; ++j) if (face[j] == g.key) seen = 1;
            if (seen != 0) continue;
            if (n >= kDoorFaces) w->full = 1; else face[n++] = g.key;
        }
    }
    if (w->n == 0) w->full = 1;
    return kYes;
}
/* one part of a candidate: kYes = its `why` is known, kNo = more to ask, kBusy. Its face is read again first, and the spot is put at the
   terrain's height. For a good one the route from `start`, the character's face, is asked last (kNoPiece = no character). The spot's own
   face is asked first: a goal the engine cannot find reads 'none' whatever the links are, and then nothing is known. locked = 1: the spot
   is for a character that is locked in: no route is asked, and its far ground lies outside every walled space */
inline int CandPart(Cand* c, Walk* w, int start, int locked, Asker* a)
{
    if (c->asked == 2)
    {
        Spot goal = c->at;
        goal.p[1] = c->floor;
        const int own = a->Route(c->key, goal);
        if (own == kBusy) return kBusy;
        if (own != kYes) { c->why = kSpotUnsure; return kYes; }
        const int r = a->Route(start, goal);
        if (r == kBusy) return kBusy;
        if (r == kYes) c->reached = 1; else if (r != kNo) c->why = kSpotUnsure;
        return kYes;
    }
    if (c->asked == 0)
    {
        Face f;
        Cand now;
        float ground = 0.0f;
        const int g = a->FaceAt(c->key, 1, &f);
        if (g == kBusy) return kBusy;
        if (g != kYes || CandOf(f, &now) == 0) { c->why = kSpotLost; return kYes; }
        now.dist = c->dist;
        const int t = a->Ground(now.at, &ground);
        if (t == kBusy) return kBusy;
        *c = now;
        if (t == kUnasked) { c->why = kSpotUnsure; return kYes; }
        if (t != kYes || fabsf(ground - c->at.p[1]) > kGroundOff || !(ground > kWaterHeight + kDryAbove)) { c->why = kSpotGround; return kYes; }
        c->at.p[1] = ground; c->asked = 1;
        WalkBegin(w, c->key);
        return kNo;
    }
    const int g = WalkStep(w, c->at, locked != 0 ? 1 : WallCode(c->mark), 0, a);
    if (g != kYes) return g;
    c->ways = w->ways; c->walked = w->next;
    c->why = w->out != 0 ? kSpotGood : ((w->gone != 0 || w->full != 0) ? kSpotUnsure : kSpotNoWay);
    if (c->why != kSpotGood || start == kNoPiece || locked != 0) return kYes;
    c->asked = 2;
    return kNo;
}

enum { kIdle = 0, kFirst, kFind, kCheck, kWait, kSecond, kAgain, kPhases };
inline const char* PhaseWord(int p)
{
    static const char* const n[kPhases] = { "idle", "first-reading", "spot-faces", "spot-walks", "pause", "second-reading", "spot-again" };
    return (p >= 0 && p < kPhases) ? n[p] : "?";
}
/* why a search is over: with its answer; dropped (another was started, the world changed or is torn down, the character is no longer the
   same live one, it died); without an answer (too long, no map or its calls are off, the character cannot be read) */
enum { kEndNone = 0, kEndDone, kEndReplaced, kEndWorld, kEndGone, kEndDead, kEndTime, kEndNoMap, kEndUnread, kEnds };
inline const char* EndWord(int e)
{
    static const char* const n[kEnds] = { "none", "done", "replaced", "world", "gone", "dead", "time", "no-map", "unread" };
    return (e >= 0 && e < kEnds) ? n[e] : "?";
}
inline int EndDropped(int e) { return (e == kEndReplaced || e == kEndWorld || e == kEndGone || e == kEndDead) ? 1 : 0; }
/* why a character is not moved */
enum { kMoveOk = 0, kMoveNotTrapped, kMoveNoSpot, kMoveUnsure, kMoveWalked, kMoveSecond, kMoveSpotLost, kMoveReached, kMoves };
inline const char* MoveWord(int m)
{
    static const char* const n[kMoves] = { "ok", "not-trapped", "no-spot", "unsure", "it-moved", "second-reading", "spot-lost", "can-walk-there" };
    return (m >= 0 && m < kMoves) ? n[m] : "?";
}

/* what the locked doors near a character say: no door can hold this player or none is near; a way out that needs none of them; they close
   the space it is in; a door was met but the walk could not see everything */
enum { kLockNone = 0, kLockWay, kLockIn, kLockUnsure, kLocks };
inline const char* LockWord(int l)
{
    static const char* const n[kLocks] = { "no-doors", "way", "locked-in", "unsure" };
    return (l >= 0 && l < kLocks) ? n[l] : "?";
}

/* this frame's facts about the world and the character: running = the world runs and is not torn down; same = the engine still knows it as
   the one the search began with */
struct Now { int running; long world; int same; int dead; Spot pos; };

struct Search
{
    int phase, use, end;
    int only;                /* 1 = the spot search alone, from `place`: no reading of a character (the test lever) */
    Spot place;
    int ready;               /* use, and over with its answer: trapped twice, the spot good twice, the character there: move it now */
    int move;                /* kMoveOk, or why it is not moved */
    long world;
    Reading first, second;
    int whole;               /* 1 = the reading that runs is whole and the locked doors are being asked */
    int lockStep;            /* areas asked, then kDoorAreas = the own walk is to begin, above it = it runs */
    int lock[2], lockWalked[2];   /* the first and the second reading's kLock answer, and the faces its walk read */
    Doors doors;             /* the locked doors of the reading asked last */
    int locked;              /* 1 = the first reading found the character locked in */
    int wide;                /* 0 = the faces within kNear, 1 = those from there to kWide */
    int areas, areasRead;    /* the world's areas within that reach, and how many of their pieces were read whole */
    int piece, face;         /* the next face to read: its piece's place in the world's list, its number */
    int faces, pieces;       /* read so far, both reaches */
    Cand cand[kCands];       /* the candidates of this reach, nearest first */
    int cands, checked;
    int found, dropped;      /* candidates found over both reaches; how many the list had no room for when this reach was last read */
    int reread, rereads;     /* 1 = this reach is read again for those; how many times that was done, both reaches */
    int skipped, left;       /* candidates in a pocket already walked; those never asked, because `tried` was full */
    KeySet tried;            /* the refused candidates' faces, and every face of a closed pocket */
    int best;                /* the spot's place in the list, -1 = none */
    Cand again;              /* the spot asked again */
    int why[kSpotWhys];      /* the checked candidates by why, both reaches */
    int walked;              /* faces the walks read */
    Walk walk;
    int done;                /* the end reached, believed once the map is seen unchanged */
    unsigned int map; int mapKnown;
    int steps, waits, restarts;   /* frames; frames the map was held or being rebuilt; times the map changed */
    double startMs, firstMs, secondMs;   /* begun; the first reading ended; the second one began */
    double usedMs, worstStepMs;
};
inline void Begin(Search* s, int use, long world, double ms)
{
    memset(s, 0, sizeof *s);
    s->phase = kFirst; s->use = use; s->world = world; s->startMs = ms; s->best = -1;
    ReadingClear(&s->first); ReadingClear(&s->second); CandClear(&s->again);
}
/* the spot search alone, from a place: what the nearest open ground would be for a character trapped there */
inline void BeginAt(Search* s, const Spot& place, long world, double ms)
{
    Begin(s, 0, world, ms);
    s->only = 1; s->place = place; s->first.pos = place; s->phase = kFind;
}
inline void Restart(Search* s)
{
    const int steps = s->steps, waits = s->waits, restarts = s->restarts + 1;
    const double used = s->usedMs, worst = s->worstStepMs;
    const Spot place = s->place;
    if (s->only != 0) BeginAt(s, place, s->world, s->startMs); else Begin(s, s->use, s->world, s->startMs);
    s->steps = steps; s->waits = waits; s->restarts = restarts; s->usedMs = used; s->worstStepMs = worst;
}
inline int Finish(Search* s, int end)
{
    s->end = end;
    s->ready = (end == kEndDone && s->use != 0 && s->move == kMoveOk) ? 1 : 0;
    return 1;
}
inline int DropWhy(const Search& s, const Now& n)
{
    if (n.running == 0 || n.world != s.world) return kEndWorld;
    if (n.same == 0) return kEndGone;
    return n.dead != 0 ? kEndDead : kEndNone;
}
/* kYes = the map is at rest and the one every answer so far is about; kBusy = wait; kNo = no map */
inline int LookMap(Search* s, Asker* a)
{
    unsigned int mark = 0;
    const int m = a->Map(&mark);
    if (m == kNo || m == kBusy) return m;
    if (s->mapKnown != 0 && (m == kRebuilding || mark != s->map)) Restart(s);
    if (m == kRebuilding) return kBusy;
    s->map = mark; s->mapKnown = 1;
    return kYes;
}
/* the end of a frame's part though time is left */
const int kPause = 4;
/* one part of the reading of faces: up to kFindFaces of one outdoor piece. A piece whose area is out of reach is passed over */
inline int FindPart(Search* s, Asker* a)
{
    const Spot& from = s->first.pos;
    const float reach = s->wide != 0 ? kWide : kNear;
    unsigned int id = 0;
    int places = 0, faces = 0;
    int g = a->Places(&places);
    if (g != kYes) return kBusy;
    for (; s->piece < places; ++s->piece, s->face = 0)
    {
        g = a->Piece(s->piece, &id, &faces);
        if (g == kBusy) return kBusy;
        if (g == kYes && InsideId(id) == 0 && AreaAway(id, from) <= reach) break;
    }
    if (s->piece >= places) { s->areas = AreasWithin(from, reach); s->phase = kCheck; return kPause; }
    const int to = s->face + kFindFaces < faces ? s->face + kFindFaces : faces;
    Face f;
    Cand c;
    for (; s->face < to; ++s->face)
    {
        g = a->FaceAt(FaceKey(s->piece, s->face), 1, &f);
        if (g == kBusy) return kBusy;
        ++s->faces;
        if (g != kYes || CandOf(f, &c) == 0) continue;
        const float away = FaceAway(f, from);
        if (away > reach || (s->wide != 0 && away <= kNear) || SetHas(s->tried, c.key) != 0) continue;
        c.dist = Dist(c.at, from);
        const int got = AddCand(s->cand, &s->cands, kCands, c);
        if (got != 0 && s->reread == 0) ++s->found;
        if (got < 0) ++s->dropped;
    }
    if (s->face < faces) return kNo;
    ++s->pieces; ++s->areasRead; ++s->piece; s->face = 0;
    return kPause;
}
/* the faces of this reach from the first one again, with an empty list */
inline void ReadReach(Search* s) { s->piece = s->face = s->cands = s->checked = s->areasRead = s->dropped = 0; s->phase = kFind; }
/* one part of the candidates, nearest first: the first with a way out is the spot */
inline int CheckPart(Search* s, Asker* a)
{
    if (s->checked < s->cands)
    {
        Cand& c = s->cand[s->checked];
        if (c.asked == 0 && SetHas(s->tried, c.key) != 0)
        {
            c.why = kSpotNoWay;
            ++s->checked; ++s->why[kSpotNoWay]; ++s->skipped;
            return kNo;
        }
        const int g = CandPart(&c, &s->walk, s->first.start, s->locked, a);
        if (g != kYes) return g;
        ++s->checked; ++s->why[c.why]; s->walked += c.walked;
        if (c.why != kSpotGood)
        {
            SetAdd(&s->tried, c.key);
            if (c.why == kSpotNoWay && s->walk.edge == 0) for (int i = 0; i < s->walk.n; ++i) SetAdd(&s->tried, s->walk.seen[i]);
            return kNo;
        }
        s->best = s->checked - 1;
        if (c.reached != 0) s->move = kMoveReached;
        if (c.reached != 0 || s->use == 0) s->done = kEndDone; else s->phase = kWait;
        return kNo;
    }
    if (s->dropped != 0 && s->tried.n < kWalkFaces) { s->reread = 1; ++s->rereads; ReadReach(s); return kNo; }
    s->left += s->dropped;
    if (s->wide == 0) { s->wide = 1; s->reread = 0; ReadReach(s); return kNo; }
    s->move = (s->left != 0 || s->why[kSpotUnsure] != 0 || s->areasRead < s->areas) ? kMoveUnsure : kMoveNoSpot;
    s->done = kEndDone;
    return kNo;
}
/* one part of the question whether the locked doors hold the character of a whole reading (0 the first, 1 the second): kYes = lock[which]
   is known, kNo = more to ask, kBusy. A walk that went beyond kWide met no wall on its way: that is a way out */
inline int LockPart(Search* s, int which, Asker* a)
{
    const Reading& r = which != 0 ? s->second : s->first;
    Doors& l = s->doors;
    int* const say = &s->lock[which];
    if (s->lockStep < kDoorAreas)
    {
        if (s->lockStep == 0) { l.n = l.met = l.more = l.unread = 0; *say = kLockNone; }
        if (r.start == kNoPiece) return kYes;
        const int g = a->DoorsIn(r.pos, s->lockStep, &l);
        if (g == kBusy) return kBusy;
        if (g == kUnasked) { l.n = 0; s->lockStep = 0; return kYes; }
        if (++s->lockStep < kDoorAreas) return kNo;
        if (l.n == 0) { s->lockStep = 0; return kYes; }
        return kNo;
    }
    if (s->lockStep == kDoorAreas)
    {
        Face f;
        const int g = a->FaceAt(r.start, 0, &f);
        if (g == kBusy) return kBusy;
        const Door* d = g == kYes ? DoorOf(&l, f) : 0;
        if (d == 0) WalkBegin(&s->walk, r.start);
        else if (DoorStart(&s->walk, &l, r.pos, r.start, *d, a) == kBusy) return kBusy;
        ++s->lockStep;
        return kNo;
    }
    const int g = WalkStep(&s->walk, r.pos, 1, &l, a);
    if (g != kYes) return g;
    const Walk& w = s->walk;
    s->lockStep = 0; s->lockWalked[which] = w.next;
    if (w.out != 0 || w.edge != 0 || w.full != 0 || l.met == 0) *say = kLockWay;   /* full = more ground than any locked house or base holds */
    else *say = w.gone != 0 ? kLockUnsure : kLockIn;
    if (*say == kLockIn && which == 0) for (int i = 0; i < w.n; ++i) SetAdd(&s->tried, w.seen[i]);
    return kYes;
}
/* one part: kNo = go on, kBusy and kPause = go on next frame */
inline int Part(Search* s, Asker* a)
{
    if (s->phase == kFirst)
    {
        if (s->whole == 0)
        {
            const int g = ReadPart(&s->first, a);
            if (g == kUnasked) s->done = kEndUnread;
            if (g != kYes) return g == kBusy ? kBusy : kNo;
            s->whole = 1;
        }
        const int l = LockPart(s, 0, a);
        if (l != kYes) return l;
        s->whole = 0;
        s->firstMs = a->Ms();
        s->locked = s->lock[0] == kLockIn ? 1 : 0;
        if (s->locked != 0 || s->first.verdict == kTrapped) s->phase = kFind;
        else { s->move = (s->first.verdict == kFree && s->lock[0] == kLockUnsure) ? kMoveUnsure : kMoveNotTrapped; s->done = kEndDone; }
    }
    else if (s->phase == kFind) return FindPart(s, a);
    else if (s->phase == kCheck) return CheckPart(s, a);
    else if (s->phase == kWait)
    {
        s->secondMs = a->Ms();
        if (s->secondMs - s->firstMs < kAgainMs) return kBusy;
        s->phase = kSecond;
    }
    else if (s->phase == kSecond)
    {
        int g = kYes;
        if (s->whole == 0)
        {
            g = ReadPart(&s->second, a);
            if (g == kBusy || g == kNo) return g;
        }
        if (g == kYes && s->locked != 0)
        {
            s->whole = 1;
            const int l = LockPart(s, 1, a);
            if (l != kYes) return l;
            s->whole = 0;
        }
        if (g == kYes && (s->locked != 0 ? s->lock[1] == kLockIn : s->second.verdict == kTrapped))
        {
            s->again = s->cand[s->best];
            s->again.asked = 0; s->again.why = kSpotAsk;
            s->phase = kAgain;
        }
        else { s->move = s->lock[1] == kLockUnsure ? kMoveUnsure : kMoveSecond; s->done = kEndDone; }
    }
    else if (s->phase == kAgain)
    {
        const int g = CandPart(&s->again, &s->walk, s->second.start, s->locked, a);
        if (g != kYes) return g;
        if (s->again.why != kSpotGood) s->move = kMoveSpotLost;
        else if (s->again.reached != 0) s->move = kMoveReached;
        s->done = kEndDone;
    }
    return kNo;
}
/* one frame of the search. 1 = it is over (end, ready): in the frame of its last answer, or, when the map was held right after it, in the
   first one that finds the map free and unchanged */
inline int Step(Search* s, Asker* a, const Now& n)
{
    if (s->phase == kIdle || s->end != kEndNone) return 1;
    const int drop = DropWhy(*s, n);
    if (drop != kEndNone) return Finish(s, drop);
    const double t0 = a->Ms();
    ++s->steps;
    if (t0 - s->startMs > kSearchMs) return Finish(s, kEndTime);
    if (s->use != 0 && s->phase > kFirst && Dist(n.pos, s->first.pos) >= kMovedMax) { s->move = kMoveWalked; return Finish(s, kEndDone); }
    int m = LookMap(s, a), held = 0, g = kNo;
    if (m == kYes && s->done == kEndNone)
    {
        do { g = Part(s, a); } while (g == kNo && s->done == kEndNone && a->Ms() - t0 < kStepMs);
        held = (g == kBusy && s->phase != kWait) ? 1 : 0;
        m = LookMap(s, a);
    }
    if (m == kNo) return Finish(s, kEndNoMap);
    if (m == kBusy || held != 0) ++s->waits;
    const double ms = a->Ms() - t0;
    s->usedMs += ms;
    if (ms > s->worstStepMs) s->worstStepMs = ms;
    return (m == kYes && s->done != kEndNone) ? Finish(s, s->done) : 0;
}

/* ---- /unstuck ----
   What holds a character is asked before the walking map, and again in the moment it is moved: the map says nothing about somebody in a
   cage, on a shoulder or on the ground. When two fit, the first in this list is said. */
struct Held
{
    int read;                /* 0 = something could not be read */
    int captive;             /* in a cage, chained, or a slave that has not run away */
    int fight;               /* in combat mode, melee or ranged */
    int out;                 /* unconscious */
    int carried, carrying;
    int down;                /* lying, crawling, a limp body, or in a bed or seat */
};
enum { kSayNone = 0, kSayMoved, kSayFree, kSayCaptive, kSayFight, kSayOut, kSayCarried, kSayCarrying, kSayGetUp, kSayNoGround, kSayCant, kSays };
inline int HeldSay(const Held& h)
{
    if (h.read == 0) return kSayCant;
    if (h.captive != 0) return kSayCaptive;
    if (h.fight != 0) return kSayFight;
    if (h.out != 0) return kSayOut;
    if (h.carried != 0) return kSayCarried;
    if (h.carrying != 0) return kSayCarrying;
    return h.down != 0 ? kSayGetUp : kSayNone;
}
/* a search that is over: kSayNone = the character is to be moved now, or the world it ran in is gone */
inline int SearchSay(const Search& s)
{
    if (s.end == kEndWorld) return kSayNone;
    if (s.end != kEndDone) return kSayCant;
    if (s.ready != 0) return kSayNone;
    if (s.move == kMoveNotTrapped) return s.first.verdict == kFree ? kSayFree : kSayCant;
    if (s.move == kMoveSecond) return s.second.verdict == kFree ? kSayFree : kSayCant;
    if (s.move == kMoveReached) return kSayFree;
    return s.move == kMoveNoSpot ? kSayNoGround : kSayCant;
}
inline std::string SayLine(int say, const std::string& who)
{
    static const char* const after[kSays] = { "", " was moved to open ground.", " isn't trapped.", " is a captive.", " is in a fight.", " is knocked out.",
        " is being carried.", " is carrying someone.", " has to get up first.", "", " can't be moved right now." };
    if (say == kSayNoGround) return "There is no open ground near " + who + ".";
    return (say > kSayNone && say < kSays) ? who + after[say] : std::string();
}

/* `waytest [label]`: letters, digits and '-', at most 32; an empty label is '-'. 1 = taken */
inline int LabelOk(const char* s)
{
    int n = 0;
    for (; s[n] != 0; ++n)
    {
        const char c = s[n];
        if (n >= 32 || !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) return 0;
    }
    return 1;
}

}   /* namespace wayout */

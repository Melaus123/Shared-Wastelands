/* wayout.cpp - whether a character is trapped by the game's own walking map, the nearest open ground for it, and the chat command
   /unstuck, which moves it there (wayout.h; the choices and the search are common/wayout.h). It asks the game's own map calls and reads
   the map's own faces; only /unstuck and the TEST-ONLY lever's `go` move anything.

   THE FOUR MAP CALLS (rows optional:wayout - a missing row switches off only this file; 1.0.65 addresses, 1.0.68 = +0x140, the same
   instructions). Each is a member function of the walking map (*NavMeshManagerPtr), takes points in game units, tries the map's
   shared lock (+0x200) once and answers -1 when another thread holds it, never waiting:
     NavRouteTest 0x3A5D40       (map, holder, goal*) - is the face whose key is at holder +0x14 linked to the goal's face; it reads no
                                 other field of the holder, so a holder made here asks for any spot. The goal's face is the first one
                                 straight above the goal, so a goal is handed over a little under its floor (wayout::GoalUnder). It
                                 searches the links between groups of faces with no filter: a door is a mark on a face, not a link.
     NavNearestOutside 0x3A2F50  (map, at*, reach, clearance, out*) - the nearest floor that is no building's inside, no shut door and
                                 no water.
     NavNearestAny 0x3A2E60      (map, at*, reach, clearance, waterToo, out*, key*) - the nearest floor that is no shut door (waterToo 0:
                                 and no water), with its key.
     NavEnclosureCode 0x3A2FB0   (map, at*) - 0 open outside, above 0 the number of the space behind doors or gates, -1 none known (a
                                 door, an inside with no number, off the map) or the map was busy.
   MAIN THREAD: the engine's own memory the searches use, which the calling thread must have. Every engine read and call is in a __try
   helper with no C++ object in its frame. A map call that faults may leave the map's lock held, so after one fault no map call is made
   again in this game's life.

   A REBUILD IN PROGRESS. NavRouteTest answers 0, not -1, when the piece of either face is not there (1.0.65 0x3A5E73, 0x3A5EBA). The
   engine's background loop 0x3AE350 replaces a piece in two steps: 0x3C8B70 takes a finished result, empties the old piece (0x3AB8A0, the
   lock held only there), puts the new one on the map's waiting list (0x3ACD20) and only then takes the result off its list (0x3C9403);
   the add loop takes a piece off the waiting list and adds it under one hold of the lock (0x3AE653). So a result still listed (the job
   record at map +0x290, its list +0xB8), a waiting piece (map +0x278) or a held lock covers that road from end to end, read in this order.
   1.0.68 = +0x140, the same offsets. An area being unloaded, and the links made again after a piece is added, have no such sign here.

   THE FACES are read from the pieces' own lists without a map call (common/wayout.h ReadFace holds the layout). The map counts in tenths
   of a game unit from an origin of its own (map +0x1D8), which is read on both sides of a face. A read is thrown away when the map was
   held on either side of it, and a read that faults is asked again.

   THE COST. A frame's part ends after wayout::kStepMs plus the part it was in: at most two floor searches and two route tests, 256 faces
   of a piece or 64 of a walk. A free character: at most 64 route tests in all. A trapped one: one outdoor piece a frame (the map files hold
   at most 6262 faces in one), one to four pieces within 1000 and up to nine within 3500, then at most 16384 faces for each candidate.
   Under Owner only, each reading also lists the locked doors near the character, one area's buildings a part, and, when there is one, walks
   from the character's face: at most 16384 faces, for one in the open only until it is 900 away.

   /UNSTUCK. The state of the character is read first (WoHeldOf), then the search runs with `use`, and the move waits for the K2 safe point
   (WayOutSafePointDrain): there the character, its owner, its state, its place, the map and the locked doors that held it in are looked at
   once more. That point is in the engine's main loop outside what a pause leaves out (1.0.65 0x7880B9), so a paused game moves the
   character too. A character that is no longer this player's ends the search in that frame. The move is AdminMoveCharacter
   (handoff.cpp), the road of /bring and /tp: the engine's whole-character teleport to the terrain's height, the camera after it; the
   other games' copies and the stored record follow through this game's own move records. Its orders end after the move. */
#include <windows.h>
#include <stdio.h>
#include <vector>
#include <set>
#include "wayout.h"
#include "addresses.h"
#include "coop_log.h"
#include "doors.h"      /* DoorsLockedIn, DoorsStillHold - the doors this game's player may not open now */
#include "spawn.h"
#include "identity.h"   /* CaptureObjId */
#include "store.h"      /* EngineWritesBlocked, StoreWorldGenNow, StoreIsDeadPod */
#include "handoff.h"    /* AdminMoveCharacter - /unstuck; MoveCharacterAt - `waytest <label> go` */
#include "admin.h"      /* AdminOwnsCharacter - /unstuck */
#include "replicate.h"  /* IsDownedCharacter, DropOrdersOnTake */
#include "ai_spike.h"     /* GetTarget - `waytest <label> watched` */
#include "appearance.h"   /* KapiRaceSidOf, RaceBoolOf - the test block's body line */

namespace coop {
int GroundTerrainHeightAt(float x, float z, float* out);   /* combat.cpp: 1 a height, 0 none there, -1 unread */

namespace {
unsigned long long kWoNavRva = 0;     static AddrReg kWoNavRva_reg("NavMeshManagerPtr", &kWoNavRva, kAddrUseCallOnly);      /* 1.0.65 0x2133560 (var), 1.0.68 0x21345C0 */
unsigned long long kWoRouteRva = 0;   static AddrReg kWoRouteRva_reg("NavRouteTest", &kWoRouteRva, kAddrUseCallOnly);       /* 1.0.65 0x3A5D40, 1.0.68 0x3A5E80 */
unsigned long long kWoOutsideRva = 0; static AddrReg kWoOutsideRva_reg("NavNearestOutside", &kWoOutsideRva, kAddrUseCallOnly);   /* 1.0.65 0x3A2F50, 1.0.68 0x3A3090 */
unsigned long long kWoAnyRva = 0;     static AddrReg kWoAnyRva_reg("NavNearestAny", &kWoAnyRva, kAddrUseCallOnly);          /* 1.0.65 0x3A2E60, 1.0.68 0x3A2FA0 */
unsigned long long kWoCodeRva = 0;    static AddrReg kWoCodeRva_reg("NavEnclosureCode", &kWoCodeRva, kAddrUseCallOnly);     /* 1.0.65 0x3A2FB0, 1.0.68 0x3A30F0 */

typedef int (*WoRouteFn)(void* nav, const void* holder, const float* goal);
typedef int (*WoOutsideFn)(void* nav, const float* at, float reach, float clearance, float* out);
typedef int (*WoAnyFn)(void* nav, const float* at, float reach, float clearance, char waterToo, float* out, int* key);
typedef int (*WoCodeFn)(void* nav, const float* at);

const size_t kChMovement = 0x640;     /* Character::movement */
const size_t kMvBody = 0x320;         /* the movement's body on the walking map, 0 = none */
const size_t kBodyKey = 0x14;         /* the face it stands on, -1 = off the map; the route test's holder has its key at the same place */
const size_t kNavWorld = 0x88, kNavOrigin = 0x1D8, kNavLock = 0x200;
const size_t kWorldPieces = 0x20, kPiecesArr = 0x20, kPiecesCount = 0x28, kPieceSize = 0x30, kPieceUid = 0x1A0;
const unsigned kLockHeld = 0x80000000u, kLockWanted = 0x00400000u;   /* either one makes a try for the lock fail */
const int kOpenMark = 4;              /* a face's mark: an open door (wayout::kShutMark a shut one) */
const size_t kPieceFaces = 0x18, kPieceMadeFaces = 0x118;
const size_t kNavWaiting = 0x278, kNavJobs = 0x290, kJobsResults = 0xB8;

struct WoHolder { char before[kBodyKey]; int key; char after[0x28]; };

uintptr_t WoBase() { return (uintptr_t)::GetModuleHandleA(0); }
int g_woFaulted = 0;   /* a map call faulted: the calls are off */
bool WoReady() { return g_woFaulted == 0 && kWoNavRva != 0 && kWoRouteRva != 0 && kWoOutsideRva != 0 && kWoAnyRva != 0 && kWoCodeRva != 0; }

void* WoNavPod()
{
    __try
    {
        void* nav = *(void* const*)(WoBase() + (uintptr_t)kWoNavRva);
        return (nav != 0 && *(void* const*)((const char*)nav + kNavWorld) != 0) ? nav : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* 1 = *key read (kNoPiece when it stands on nothing), 0 = no body or unreadable */
int WoCharKeyPod(const void* c, int* key)
{
    __try
    {
        const char* mv = *(const char* const*)((const char*)c + kChMovement);
        const char* body = mv != 0 ? *(const char* const*)(mv + kMvBody) : 0;
        if (body == 0) return 0;
        *key = *(const int*)(body + kBodyKey);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* how many places the world's list of pieces has; -1 = unread */
int WoPlacesPod(const void* nav)
{
    __try
    {
        const char* world = *(const char* const*)((const char*)nav + kNavWorld);
        const char* pieces = *(const char* const*)(world + kWorldPieces);
        return pieces != 0 ? *(const int*)(pieces + kPiecesCount) : -1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* the piece at a place of that list: 1 = *piece, *id and *faces (its own and those a cut added), 0 = the place is empty, -1 = unread */
int WoPiecePod(const void* nav, int place, const char** piece, unsigned* id, int* faces)
{
    *piece = 0; *id = 0; *faces = 0;
    __try
    {
        const char* world = *(const char* const*)((const char*)nav + kNavWorld);
        const char* pieces = *(const char* const*)(world + kWorldPieces);
        if (pieces == 0 || place < 0 || place >= *(const int*)(pieces + kPiecesCount)) return 0;
        const char* p = *(const char* const*)(*(const char* const*)(pieces + kPiecesArr) + (size_t)place * kPieceSize);
        if (p == 0) return 0;
        *id = *(const unsigned*)(p + kPieceUid);
        *faces = wayout::FaceCount(p);
        *piece = p;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* the id of the map piece a face key belongs to (the key's top ten bits are the piece's place in the world's list), 0 = unread */
unsigned WoPieceIdPod(const void* nav, int key)
{
    const char* piece = 0;
    unsigned id = 0;
    int faces = 0;
    return (key != wayout::kNoPiece && WoPiecePod(nav, wayout::PlaceOf(key), &piece, &id, &faces) == 1) ? id : 0;
}
/* one face (common/wayout.h ReadFace); natural = a face of another kind is told by its mark alone. kYes, kNo = no such face, kBusy = the
   read faulted or the map's origin moved under it */
int WoFacePod(const void* nav, int key, int natural, wayout::Face* f)
{
    const char* piece = 0;
    unsigned id = 0;
    int faces = 0;
    const int got = key != wayout::kNoPiece ? WoPiecePod(nav, wayout::PlaceOf(key), &piece, &id, &faces) : 0;
    if (got != 1) return got == 0 ? wayout::kNo : wayout::kBusy;
    __try
    {
        if (natural != 0 && wayout::NaturalMark(wayout::FaceMark(piece, wayout::FaceOf(key))) == 0) return wayout::kNo;
        const volatile float* o = *(const volatile float* const*)((const char*)nav + kNavOrigin);
        const float origin[3] = { o[0], o[1], o[2] };
        const int r = wayout::ReadFace(piece, id, wayout::PlaceOf(key), wayout::FaceOf(key), origin, f);
        return (o[0] == origin[0] && o[1] == origin[1] && o[2] == origin[2]) ? r : wayout::kBusy;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return wayout::kBusy; }
}
int WoLockedPod(const void* nav)
{
    __try { return (*(const volatile unsigned*)((const char*)nav + kNavLock) & (kLockHeld | kLockWanted)) != 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* a face's mark, found as NavEnclosureCode finds it (common/wayout.h FaceMark); kMarkUnread = no such face */
int WoMarkPod(const void* nav, int key)
{
    const char* piece = 0;
    unsigned id = 0;
    int faces = 0;
    if (key == wayout::kNoPiece || WoPiecePod(nav, wayout::PlaceOf(key), &piece, &id, &faces) != 1) return wayout::kMarkUnread;
    __try { return wayout::FaceMark(piece, wayout::FaceOf(key)); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return wayout::kMarkUnread; }
}
/* the first two of the three reads of a map at rest (wayout::AtRest): 1 = a finished piece not yet taken over / one waiting to be added,
   or unread */
int WoResultsPod(const void* nav)
{
    __try
    {
        const char* jobs = *(const char* const*)((const char*)nav + kNavJobs);
        return (jobs != 0 && *(void* const volatile*)(jobs + kJobsResults) != 0) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
}
int WoWaitingPod(const void* nav)
{
    __try { return *(const volatile unsigned*)((const char*)nav + kNavWaiting) != 0 ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
}
struct WoRest : public wayout::RestReads
{
    const void* nav;
    explicit WoRest(const void* n) : nav(n) {}
    int Results() { return WoResultsPod(nav); }
    int Waiting() { return WoWaitingPod(nav); }
    int Locked() { return WoLockedPod(nav); }
};
/* a number made of every piece in the map: its place, address, id and counts of faces. 0 = unread */
int WoMapMarkPod(const void* nav, unsigned* mark)
{
    __try
    {
        const char* world = *(const char* const*)((const char*)nav + kNavWorld);
        const char* pieces = *(const char* const*)(world + kWorldPieces);
        if (pieces == 0) return 0;
        const char* arr = *(const char* const*)(pieces + kPiecesArr);
        const int n = *(const int*)(pieces + kPiecesCount);
        unsigned h = 2166136261u;
        for (int i = 0; i < n && i < 1024; ++i)
        {
            const char* p = *(const char* const*)(arr + (size_t)i * kPieceSize);
            const unsigned v[5] = { (unsigned)(size_t)p, (unsigned)((unsigned long long)(size_t)p >> 32), p != 0 ? *(const unsigned*)(p + kPieceUid) : 0u,
                                    p != 0 ? *(const unsigned*)(p + kPieceFaces) : 0u, p != 0 ? *(const unsigned*)(p + kPieceMadeFaces) : 0u };
            for (int k = 0; k < 5; ++k) h = (h ^ v[k]) * 16777619u;
        }
        *mark = h;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int WoRoutePod(void* nav, int key, const float* goal)
{
    WoHolder h;
    ::ZeroMemory(&h, sizeof h);
    h.key = key;
    if (g_woFaulted != 0) return wayout::kBusy;
    __try { return ((WoRouteFn)(WoBase() + (uintptr_t)kWoRouteRva))(nav, &h, goal); }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_woFaulted = 1; return wayout::kBusy; }
}
int WoOutsidePod(void* nav, const float* at, float reach, float* out)
{
    if (g_woFaulted != 0) return wayout::kBusy;
    __try { return ((WoOutsideFn)(WoBase() + (uintptr_t)kWoOutsideRva))(nav, at, reach, 0.0f, out); }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_woFaulted = 1; return wayout::kBusy; }
}
int WoAnyPod(void* nav, const float* at, float reach, char waterToo, float* out, int* key)
{
    *key = wayout::kNoPiece;
    if (g_woFaulted != 0) return wayout::kBusy;
    __try { return ((WoAnyFn)(WoBase() + (uintptr_t)kWoAnyRva))(nav, at, reach, 0.0f, waterToo, out, key); }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_woFaulted = 1; return wayout::kBusy; }
}
int WoCodePod(void* nav, const float* at)
{
    if (g_woFaulted != 0) return -1;
    __try { return ((WoCodeFn)(WoBase() + (uintptr_t)kWoCodeRva))(nav, at); }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_woFaulted = 1; return -1; }
}

/* the engine as the search asks it. Map comes first in every frame and gives the others the map they ask */
struct WoEngine : public wayout::Asker
{
    void* nav;
    void* who;
    WoEngine() : nav(0), who(0) {}
    double Ms()
    {
        LARGE_INTEGER f, t;
        ::QueryPerformanceFrequency(&f); ::QueryPerformanceCounter(&t);
        return f.QuadPart != 0 ? 1000.0 * (double)t.QuadPart / (double)f.QuadPart : 0.0;
    }
    int Map(unsigned* mark)
    {
        nav = WoReady() ? WoNavPod() : 0;
        if (nav == 0) return wayout::kNo;
        WoRest rest(nav);
        const int at = wayout::AtRest(&rest);
        if (at != wayout::kYes) return at;
        return WoMapMarkPod(nav, mark) != 0 ? wayout::kYes : wayout::kBusy;
    }
    int Body(wayout::Reading* r)
    {
        Ogre::Vector3 p;
        if (!SafeReadPosition((::Character*)who, &p) || WoCharKeyPod(who, &r->key) == 0) return wayout::kNo;
        r->pos.p[0] = p.x; r->pos.p[1] = p.y; r->pos.p[2] = p.z;
        r->pieceId = WoPieceIdPod(nav, r->key);
        r->terrainRead = GroundTerrainHeightAt(p.x, p.z, &r->terrain) == 1 ? 1 : 0;
        if (r->key != wayout::kNoPiece && Mark(r->key, &r->mark) == wayout::kBusy) return wayout::kBusy;
        return Code(r->pos, &r->code);
    }
    /* the ground there or the water over it; no ground read = the character's own height */
    wayout::Spot AskAt(const wayout::Spot& from, float dx, float dz)
    {
        wayout::Spot at = from;
        float ground = 0.0f;
        at.p[0] += dx; at.p[2] += dz;
        if (GroundTerrainHeightAt(at.p[0], at.p[2], &ground) == 1) at.p[1] = ground > wayout::kWaterHeight ? ground : wayout::kWaterHeight;
        return at;
    }
    int Outside(const wayout::Spot& at, float reach, wayout::Spot* out) { return WoOutsidePod(nav, at.p, reach, out->p); }
    int Floor(const wayout::Spot& at, float reach, int waterToo, wayout::Spot* out, int* key) { return WoAnyPod(nav, at.p, reach, waterToo != 0 ? 1 : 0, out->p, key); }
    int Route(int key, const wayout::Spot& floor) { const wayout::Spot goal = wayout::GoalUnder(floor); return WoRoutePod(nav, key, goal.p); }
    /* read without the map's lock, so a map held on either side of the read is busy */
    int Mark(int key, int* mark)
    {
        const int before = WoLockedPod(nav);
        *mark = WoMarkPod(nav, key);
        return (before == 0 && WoLockedPod(nav) == 0) ? wayout::kYes : wayout::kBusy;
    }
    /* the call answers -1 for a busy map too, so the lock is looked at on both sides of a -1 */
    int Code(const wayout::Spot& floor, int* code)
    {
        const wayout::Spot at = wayout::GoalUnder(floor);
        const int before = WoLockedPod(nav);
        *code = WoCodePod(nav, at.p);
        return (*code == -1 && (before != 0 || WoLockedPod(nav) != 0)) ? wayout::kBusy : wayout::kYes;
    }
    int Places(int* n) { *n = WoPlacesPod(nav); return *n >= 0 ? wayout::kYes : wayout::kBusy; }
    int Piece(int place, unsigned int* id, int* faces)
    {
        const char* piece;
        const int before = WoLockedPod(nav), got = WoPiecePod(nav, place, &piece, id, faces);
        if (before != 0 || got < 0 || WoLockedPod(nav) != 0) return wayout::kBusy;
        return got == 1 ? wayout::kYes : wayout::kNo;
    }
    int FaceAt(int key, int natural, wayout::Face* f)
    {
        const int before = WoLockedPod(nav), got = WoFacePod(nav, key, natural, f);
        return (before != 0 || WoLockedPod(nav) != 0) ? wayout::kBusy : got;
    }
    int Ground(const wayout::Spot& at, float* height)
    {
        const int got = GroundTerrainHeightAt(at.p[0], at.p[2], height);
        return got == 1 ? wayout::kYes : (got == 0 ? wayout::kNo : wayout::kUnasked);
    }
    int DoorsIn(const wayout::Spot& at, int area, wayout::Doors* list) { return DoorsLockedIn(at, area, list) != 0 ? wayout::kYes : wayout::kUnasked; }
};

/* the one search; g_woWho is asked of the engine (WoNow) before anything reads it */
wayout::Search g_wo;           /* phase kIdle = none */
WoEngine g_woEngine;
void* g_woWho = 0;
unsigned int g_woUid = 0;      /* its network number when the search began, 0 = it had none: then its handle's serial is the witness */
unsigned int g_woSerial = 0;
WayOutDone g_woDone = 0;
int g_woInDone = 0;            /* 1 = a search's done is running: it may not start another */

bool WoSerial(const void* c, unsigned int* serial)
{
    ObjId id;
    if (!CaptureObjId(c, &id)) return false;
    *serial = id.serial;
    return true;
}
wayout::Now WoNow()
{
    wayout::Now n;
    ::ZeroMemory(&n, sizeof n);
    n.running = EngineWritesBlocked() ? 0 : 1;
    n.world = StoreWorldGenNow();
    if (n.running == 0 || n.world != g_wo.world || LiveCharacter((::Character*)g_woWho) == 0) return n;
    unsigned int serial = 0;
    Ogre::Vector3 p;
    n.same = g_woUid != 0 ? (FindSpawnedUid(g_woWho) == g_woUid ? 1 : 0) : (WoSerial(g_woWho, &serial) && serial == g_woSerial ? 1 : 0);
    const int dead = n.same != 0 ? StoreIsDeadPod(g_woWho) : 0;
    if (dead < 0 || !SafeReadPosition((::Character*)g_woWho, &p)) { n.same = 0; return n; }
    n.dead = dead;
    n.pos.p[0] = p.x; n.pos.p[1] = p.y; n.pos.p[2] = p.z;
    return n;
}
void WoOver()
{
    WayOutDone done = g_woDone;
    g_woInDone = 1;
    if (done != 0) done(g_wo.end == wayout::kEndDone ? g_woWho : 0, g_wo);
    g_woInDone = 0;
    ::ZeroMemory(&g_wo, sizeof g_wo);
    g_woEngine = WoEngine();
    g_woWho = 0; g_woUid = 0; g_woSerial = 0; g_woDone = 0;
}
}   /* namespace */

int WayOutStart(void* character, bool use, WayOutDone done)
{
    if (g_woInDone != 0) return 0;
    if (g_wo.phase != wayout::kIdle) { wayout::Finish(&g_wo, wayout::kEndReplaced); WoOver(); }
    if (!WoReady()) return -1;
    unsigned int serial = 0;
    if (character == 0 || EngineWritesBlocked() || LiveCharacter((::Character*)character) == 0 || StoreIsDeadPod(character) != 0 || !WoSerial(character, &serial)) return 0;
    g_woWho = character; g_woUid = FindSpawnedUid(character); g_woSerial = serial; g_woDone = done;
    g_woEngine.who = character;
    wayout::Begin(&g_wo, use ? 1 : 0, StoreWorldGenNow(), g_woEngine.Ms());
    return 1;
}

/* ---- /unstuck ---- */
namespace {
const size_t kChProne = 0xE0, kChInside = 0x2F8, kChRanged = 0x2F0, kChChained = 0x320, kChCarrying = 0x348, kChCarried = 0x3D4;
const size_t kChOut = 0x5B9;                 /* MedicalSystem (+0x458) +0x161: unconscious */
const size_t kChBody = 0x648, kBodyFight = 0x8, kFightOn = 0x130, kRangedOn = 0x36;   /* the two combat objects' own 'in combat mode' bytes */
const int kInCage = 2, kProneOut = 4, kSlave = 1;
const DWORD kWoMoveWaitMs = 5000;            /* a move that finds no safe point with the map at rest for this long is given up */

int WoHeldPod(const void* c, wayout::Held* h)
{
    __try
    {
        const char* p = (const char*)c;
        const int prone = *(const int*)(p + kChProne), inside = *(const int*)(p + kChInside);
        const char* body = *(const char* const*)(p + kChBody);
        const char* fight = body != 0 ? *(const char* const*)(body + kBodyFight) : 0;
        const char* ranged = *(const char* const*)(p + kChRanged);
        h->captive = (inside == kInCage || p[kChChained] != 0) ? 1 : 0;
        h->fight = ((fight != 0 && fight[kFightOn] != 0) || (ranged != 0 && ranged[kRangedOn] != 0)) ? 1 : 0;
        h->out = (prone == kProneOut || p[kChOut] != 0) ? 1 : 0;
        h->carried = p[kChCarried] != 0 ? 1 : 0;
        h->carrying = p[kChCarrying] != 0 ? 1 : 0;
        h->down = (prone != 0 || inside != 0) ? 1 : 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* what holds a live character now, from the game's own fields */
wayout::Held WoHeldOf(void* c)
{
    wayout::Held h;
    ::ZeroMemory(&h, sizeof h);
    const int slave = SlaveStateOfCharacter(c);
    h.read = (WoHeldPod(c, &h) != 0 && slave >= 0) ? 1 : 0;
    if (slave == kSlave) h.captive = 1;
    if (h.read != 0 && IsDownedCharacter((::Character*)c)) h.down = 1;
    return h;
}

/* the one /unstuck that runs: its search, then its wait for the safe point */
struct WoAsk
{
    bool on, moving;
    void* who;
    unsigned int uid, serial;
    long world;
    std::string name;
    WayOutSay say;
    wayout::Spot from, to;      /* where the character stood at the last reading; the spot */
    unsigned int map;           /* the map the answers are about */
    std::vector<wayout::Door> doors;   /* the locked doors that hold it in; none = the map alone does */
    DWORD since;                /* the move began to wait */
    WoAsk() : on(false), moving(false), who(0), uid(0), serial(0), world(0), say(0), map(0), since(0) { from.p[0] = from.p[1] = from.p[2] = 0.0f; to = from; }
};
WoAsk g_woAsk;

void WoAskEnd(int line, const char* why)
{
    const WoAsk a = g_woAsk;
    g_woAsk = WoAsk();
    const std::string l = wayout::SayLine(line, a.name);
    DebugLog(std::string("[WAYOUT] unstuck end why=") + why + " line=" + (l.empty() ? "none" : l));
    if (!l.empty() && a.say != 0) a.say(l);
}
/* the search in one line: the verdict, the faces, the candidates and why each checked one was taken or refused, the chosen face */
std::string WoSearchText(const wayout::Search& s)
{
    char l[420], b[200];
    _snprintf_s(l, sizeof l, _TRUNCATE, "faces=%d pieces=%d wide=%d areas[read,wanted]=%d,%d candidates=%d dropped=%d checked=%d why[good,faceLost,groundOff,noWay,unsure]=%d,%d,%d,%d,%d walked=%d",
                s.faces, s.pieces, s.wide, s.areasRead, s.areas, s.found, s.dropped, s.checked, s.why[wayout::kSpotGood], s.why[wayout::kSpotLost], s.why[wayout::kSpotGround], s.why[wayout::kSpotNoWay],
                s.why[wayout::kSpotUnsure], s.walked);
    _snprintf_s(b, sizeof b, _TRUNCATE, " skipped=%d rereads=%d", s.skipped, s.rereads);
    const std::string t = std::string(l) + b;
    if (s.best < 0) return t + " spot=none";
    const wayout::Cand& k = s.cand[s.best];
    _snprintf_s(b, sizeof b, _TRUNCATE, " spot=(%.1f,%.1f,%.1f) face=%08X mark=%d size=%.0f room=%.1f dist=%.1f ways=%d spotWalked=%d", k.at.p[0], k.at.p[1], k.at.p[2], (unsigned)k.key, k.mark, k.size, k.room, k.dist, k.ways, k.walked);
    return t + b;
}
std::string WoFramesText(const wayout::Search& s)
{
    char l[160];
    _snprintf_s(l, sizeof l, _TRUNCATE, "frames=%d waits=%d restarts=%d usedMs=%.2f worstFrameMs=%.2f tookMs=%.0f", s.steps, s.waits, s.restarts, s.usedMs, s.worstStepMs, g_woEngine.Ms() - s.startMs);
    return l;
}
/* the locked doors in one line: how many were listed and how many could not be read, how many the character's walk ended at, what each of
   the two readings says of them and how many faces its walk read */
std::string WoDoorsText(const wayout::Search& s)
{
    char l[200];
    _snprintf_s(l, sizeof l, _TRUNCATE, "doors[listed,unread,full,met]=%d,%d,%d,%d first=%s second=%s walked=%d,%d", s.doors.n, s.doors.unread, s.doors.more, s.doors.met, wayout::LockWord(s.lock[0]),
                s.second.outers >= 0 && s.locked != 0 ? wayout::LockWord(s.lock[1]) : "not-asked", s.lockWalked[0], s.lockWalked[1]);
    return l;
}
void WoAskDone(void*, const wayout::Search& s)
{
    char l[300];
    const wayout::Reading& r = s.first;
    _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] unstuck search uid=%u end=%s verdict=%s second=%s move=%s pos=(%.1f,%.1f,%.1f) outerAsked=%d ", g_woAsk.uid, wayout::EndWord(s.end), wayout::VerdictWord(r.verdict),
                s.second.outers >= 0 ? wayout::VerdictWord(s.second.verdict) : "not-asked", wayout::MoveWord(s.move), r.pos.p[0], r.pos.p[1], r.pos.p[2], r.outers);
    DebugLog(std::string(l) + WoSearchText(s) + " " + WoFramesText(s));
    if (s.lock[0] != wayout::kLockNone || s.doors.unread != 0) DebugLog("[WAYOUT] unstuck " + WoDoorsText(s));
    if (s.ready == 0) { WoAskEnd(wayout::SearchSay(s), wayout::EndWord(s.end)); return; }
    if (s.locked != 0) for (int i = 0; i < s.doors.n; ++i) if (s.doors.door[i].met != 0) g_woAsk.doors.push_back(s.doors.door[i]);
    g_woAsk.moving = true; g_woAsk.from = s.second.pos; g_woAsk.to = s.again.at; g_woAsk.map = s.map; g_woAsk.since = ::GetTickCount();
}
/* 1 = the engine still knows the asked character as the one the search was about, this player's own, alive and still in its place; its
   state is in *h */
int WoAskSame(wayout::Held* h)
{
    void* c = g_woAsk.who;
    if (LiveCharacter((::Character*)c) == 0) return 0;
    unsigned int serial = 0;
    if (g_woAsk.uid != 0 ? FindSpawnedUid(c) != g_woAsk.uid : (!WoSerial(c, &serial) || serial != g_woAsk.serial)) return 0;
    if (!AdminOwnsCharacter(c)) return 0;
    Ogre::Vector3 p;
    if (StoreIsDeadPod(c) != 0 || !SafeReadPosition((::Character*)c, &p)) return 0;
    wayout::Spot at;
    at.p[0] = p.x; at.p[1] = p.y; at.p[2] = p.z;
    *h = WoHeldOf(c);
    return wayout::Dist(at, g_woAsk.from) < wayout::kMovedMax ? 1 : 0;
}
}   /* namespace */

void WayOutUnstuck(void* character, const std::string& name, WayOutSay say)
{
    if (g_woAsk.on && g_woAsk.world != StoreWorldGenNow()) WoAskEnd(wayout::kSayNone, "world");
    if (g_woAsk.on)
    {   /* one at a time: the running one answers for its own character */
        const bool same = character == g_woAsk.who;
        DebugLog(std::string("[WAYOUT] unstuck asked while one runs - ") + (same ? "the same character, not started again" : "another character, refused"));
        if (!same) say(wayout::SayLine(wayout::kSayCant, name));
        return;
    }
    WoAsk a;
    a.on = true; a.who = character; a.uid = FindSpawnedUid(character); a.world = StoreWorldGenNow(); a.name = name; a.say = say;
    int line = wayout::kSayCant;
    if (LiveCharacter((::Character*)character) != 0 && StoreIsDeadPod(character) == 0 && WoSerial(character, &a.serial))
    {
        const wayout::Held h = WoHeldOf(character);
        char l[200];
        _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] unstuck asked uid=%u state[read,captive,fight,out,carried,carrying,down]=%d,%d,%d,%d,%d,%d,%d", a.uid, h.read, h.captive, h.fight, h.out, h.carried, h.carrying, h.down);
        DebugLog(std::string(l));
        line = wayout::HeldSay(h);
    }
    if (line != wayout::kSayNone) { g_woAsk = a; WoAskEnd(line, "state"); return; }
    const int got = WayOutStart(character, true, WoAskDone);
    g_woAsk = a;
    if (got != 1) WoAskEnd(wayout::kSayCant, got < 0 ? "no-map-calls" : "not-started");
}
void WayOutSafePointDrain()
{
    if (!g_woAsk.on || !g_woAsk.moving || EngineWritesBlocked() || g_woAsk.world != StoreWorldGenNow()) return;
    wayout::Held h;
    ::ZeroMemory(&h, sizeof h);
    const int same = WoAskSame(&h), line = wayout::HeldSay(h);
    if (same == 0) { WoAskEnd(wayout::kSayCant, "not-the-same"); return; }
    if (line != wayout::kSayNone) { WoAskEnd(line, "state-at-move"); return; }
    WoEngine now;
    unsigned int mark = 0;
    const int m = now.Map(&mark);
    if (m == wayout::kBusy || m == wayout::kRebuilding) return;   /* the next safe point; WayOutTick ends a wait that is too long */
    if (m != wayout::kYes || mark != g_woAsk.map) { WoAskEnd(wayout::kSayCant, "map-changed"); return; }
    if (!g_woAsk.doors.empty() && DoorsStillHold(&g_woAsk.doors[0], (int)g_woAsk.doors.size()) == 0) { WoAskEnd(wayout::kSayCant, "door-changed"); return; }
    ::Character* c = (::Character*)g_woAsk.who;
    const wayout::Spot to = g_woAsk.to;
    float y = to.p[1];
    const int moved = AdminMoveCharacter(c, to.p[0], to.p[2], true, to.p[1], true, &y);
    const int dropped = moved == 1 ? DropOrdersOnTake(c) : 0;
    char l[200];
    _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] unstuck move uid=%u moved=%d to=(%.1f,%.1f,%.1f) ordersDropped=%d waitedMs=%u", g_woAsk.uid, moved, to.p[0], y, to.p[2], dropped, (unsigned)(::GetTickCount() - g_woAsk.since));
    DebugLog(std::string(l));
    WoAskEnd(moved == 1 ? wayout::kSayMoved : (moved == 2 ? wayout::kSayGetUp : wayout::kSayCant), moved == 1 ? "moved" : "refused");
}
void WayOutTick()
{
    if (g_woAsk.on && g_woAsk.moving)
    {
        if (g_woAsk.world != StoreWorldGenNow()) WoAskEnd(wayout::kSayNone, "world");
        else if (::GetTickCount() - g_woAsk.since > kWoMoveWaitMs) WoAskEnd(wayout::kSayCant, "no-safe-point");
    }
    if (g_wo.phase == wayout::kIdle) return;
    wayout::Now n = WoNow();
    if (n.same != 0 && g_woAsk.on && !g_woAsk.moving && !AdminOwnsCharacter(g_woWho)) n.same = 0;   /* /unstuck: no longer this player's */
    if (wayout::Step(&g_wo, &g_woEngine, n) != 0) WoOver();
}

/* ---- WHAT THE MAP HOLDS OF A HOUSE (housein.cpp) ---- */
namespace {
const int kHrFaces = 8192, kHrWalk = 4096;                 /* a piece's faces read, a walk's faces */
const float kHrDoorPad = 30.0f, kHrFar = 3000.0f;          /* door faces are counted this far round the house's box; a piece whose first face is farther is another house's */
/* from an inside face over the faces' links to open ground: 1 = there, 0 = no way, -1 = cannot tell (a face unread or too big, or the
   walk's limit). shutStops: a face marked as a shut door is not entered. A door's faces may lie in either piece: the walk goes on over them */
int HrWalkOut(const void* nav, int from, bool shutStops)
{
    std::vector<int> list(1, from);
    std::set<int> seen;
    seen.insert(from);
    int unsure = 0;
    wayout::Face f;
    for (size_t i = 0; i < list.size(); ++i)
    {
        if (i >= (size_t)kHrWalk) return -1;
        if (WoFacePod(nav, list[i], 0, &f) != wayout::kYes) { unsure = 1; continue; }
        if (shutStops && f.mark == wayout::kShutMark) continue;
        if (f.inside == 0 && f.mark != kOpenMark && f.mark != wayout::kShutMark) return 1;
        if (f.cut != 0) unsure = 1;
        for (int k = 0; k < f.links; ++k) if (f.link[k] != wayout::kNoPiece && seen.insert(f.link[k]).second) list.push_back(f.link[k]);
    }
    return unsure != 0 ? -1 : 0;
}
struct HrHouse { unsigned id; int in, faces, key, mark, over, beside; float best; };
/* one building's piece: how many of its faces lie in the house's box, and its face at the goal */
void HrInside(const void* nav, int place, unsigned id, int faces, const float* box, const wayout::Spot& goal, HrHouse* h)
{
    ::ZeroMemory(h, sizeof *h);
    h->id = id; h->faces = faces; h->key = wayout::kNoPiece; h->mark = wayout::kMarkUnread; h->best = 1.0e9f;
    int read = 0;
    wayout::Face f;
    wayout::Spot mid;
    for (int k = 0; k < faces && k < kHrFaces; ++k)
    {
        float score = 0.0f, none = 0.0f;
        if (WoFacePod(nav, wayout::FaceKey(place, k), 0, &f) != wayout::kYes || wayout::FaceMiddle(f, &mid) == 0) continue;
        if (read == 0 && housein::BoxAway(box, mid.p) > kHrFar) return;
        ++read;
        if (housein::InBox(box, mid, 0.0f) != 0) ++h->in;
        if (housein::FaceUnderGoal(f, goal, 0.0f, &none) != 0) h->over = 1;
        if (housein::FaceUnderGoal(f, goal, housein::kOnFlat, &score) != 0) h->beside = 1;
        if (score < h->best) { h->best = score; h->key = f.key; h->mark = f.mark; }
    }
    if (housein::PieceIsHouse(h->in, read) == 0) h->in = 0;
}
}   /* namespace */

int WayOutHouseRead(void* character, const float* goalAt, const float* box, housein::MapRead* m)
{
    housein::MapClear(m);
    WoEngine e;   /* its own: a search that runs is not touched */
    e.who = character;
    unsigned mark = 0, after = 0;
    m->rest = e.Map(&mark);
    if (e.nav == 0) return 0;
    m->asked = 1;
    if (m->rest != wayout::kYes) return 1;   /* nothing read now could be trusted */
    wayout::Spot goal, at;
    for (int i = 0; i < 3; ++i) goal.p[i] = goalAt[i];
    int key = wayout::kNoPiece;
    if (WoCharKeyPod(character, &key) != 0 && key != wayout::kNoPiece)
    {
        m->ownId = WoPieceIdPod(e.nav, key);
        m->ownStands = m->ownId != 0 ? 1 : 0;
        m->ownMark = WoMarkPod(e.nav, key);
    }
    HrHouse house;
    ::ZeroMemory(&house, sizeof house);
    int ground = 0;
    const char* piece = 0;
    unsigned id = 0;
    int faces = 0;
    wayout::Face f;
    wayout::Spot mid;
    const int n = WoPlacesPod(e.nav);
    for (int pl = 0; pl < n && pl < 1024; ++pl)
    {
        if (WoPiecePod(e.nav, pl, &piece, &id, &faces) != 1) continue;
        if (wayout::InsideId(id) != 0)
        {
            HrHouse h;
            HrInside(e.nav, pl, id, faces, box, goal, &h);
            if (h.in > house.in) house = h;
            if (h.in == 0) continue;   /* another house's: its door faces are not this one's */
        }
        else if (wayout::AreaAway(id, goal) > housein::kNearHouse + box[3] + box[5]) continue;
        for (int k = 0; k < faces && k < kHrFaces; ++k)
        {
            const int fk = wayout::FaceKey(pl, k);
            if (WoFacePod(e.nav, fk, 0, &f) != wayout::kYes) continue;
            float score = 0.0f;
            const int door = (f.mark == kOpenMark || f.mark == wayout::kShutMark) ? 1 : 0;
            if (door == 0 && f.inside == 0 && ground == 0 && housein::FaceUnderGoal(f, goal, 0.0f, &score) != 0) ground = 1;
            if (door == 0 || wayout::FaceMiddle(f, &mid) == 0 || housein::InBox(box, mid, kHrDoorPad) == 0) continue;
            if (f.mark == kOpenMark) ++m->doorOpen; else ++m->doorShut;
        }
    }
    if (house.in > 0)
    {
        m->houseId = house.id; m->houseFaces = house.faces;
        m->joined = HrWalkOut(e.nav, house.key, false);
        m->passable = m->joined == 1 ? HrWalkOut(e.nav, house.key, true) : m->joined;
        Ogre::Vector3 p;
        if (m->ownStands != 0 && SafeReadPosition((::Character*)character, &p))
        {
            at.p[0] = p.x; at.p[1] = p.y; at.p[2] = p.z;
            m->route = e.Route(house.key, at);
        }
    }
    m->goalOn = house.over != 0 ? housein::kGoalHouse : (ground != 0 ? housein::kGoalOutdoors : (house.beside != 0 ? housein::kGoalHouse : housein::kGoalNone));
    if (m->goalOn == housein::kGoalHouse) m->goalMark = house.mark;
    WoRest rest(e.nav);
    m->whole = (wayout::AtRest(&rest) == wayout::kYes && WoMapMarkPod(e.nav, &after) != 0 && after == mark) ? 1 : 0;
    return 1;
}
int WayOutStandsInside(const void* character)
{
    int key = wayout::kNoPiece;
    void* const nav = WoNavPod();
    if (nav == 0 || WoCharKeyPod(character, &key) == 0 || key == wayout::kNoPiece) return -1;
    const unsigned id = WoPieceIdPod(nav, key);
    return id == 0 ? -1 : wayout::InsideId(id);
}
int WayOutHeldNow(const void* character)
{
    wayout::Held h;
    ::ZeroMemory(&h, sizeof h);
    if (WoHeldPod(character, &h) == 0) return -1;
    return (h.captive != 0 || h.fight != 0 || h.out != 0 || h.carried != 0 || h.down != 0) ? 1 : 0;
}

#ifdef SW_DEV_BUILD
namespace {
const int kWoCandShown = 6;     /* refused candidates listed, nearest first */
std::string g_woTestTag;        /* the running lever's label, and what it was asked */
const char* g_woTestWho = "";

std::string WoKeyText(int key) { char t[24]; if (key == wayout::kNoPiece) return "none"; _snprintf_s(t, sizeof t, _TRUNCATE, "%08X", (unsigned)key); return t; }
std::string WoMarkText(int mark) { char t[24]; if (mark == wayout::kMarkUnread) return "unread"; _snprintf_s(t, sizeof t, _TRUNCATE, "%d", mark); return t; }
void WoCount(const wayout::Reading& r, int* used, int* none)
{
    *used = 0; *none = 0;
    for (int i = 0; i < r.outers; ++i) if (wayout::OuterUsable(r.outer[i]) != 0) { ++*used; if (r.outer[i].route == wayout::kNo) ++*none; }
}

/* the checked candidates that were refused, nearest first, then the search in one line */
void WoTestCands(const std::string& tag, const wayout::Search& s)
{
    char l[520];
    for (int i = 0; i < s.checked && i < kWoCandShown; ++i)
    {
        const wayout::Cand& k = s.cand[i];
        if (i == s.best) break;
        _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] %s refused %d at=(%.1f,%.1f,%.1f) dist=%.1f face=%s mark=%s size=%.0f room=%.1f ways=%d walked=%d why=%s", tag.c_str(), i + 1, k.at.p[0], k.at.p[1], k.at.p[2], k.dist, WoKeyText(k.key).c_str(),
                    WoMarkText(k.mark).c_str(), k.size, k.room, k.ways, k.walked, wayout::SpotWord(k.why));
        DebugLog(std::string(l));
    }
    DebugLog("[WAYOUT] " + tag + " search " + WoSearchText(s));
}
/* a search from a given place: no character was read */
void WoTestSpotLines(const std::string& tag, const wayout::Search& s)
{
    char l[200];
    _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] %s spot-search from=(%.1f,%.1f,%.1f) result=%s ", tag.c_str(), s.place.p[0], s.place.p[1], s.place.p[2], wayout::MoveWord(s.move));
    DebugLog(std::string(l) + WoFramesText(s));
    WoTestCands(tag, s);
}
void WoTestLines(const std::string& tag, void* c, const wayout::Search& s)
{
    const wayout::Reading& r = s.first;
    char l[520], h[64], fl[96];
    if (r.terrainRead != 0) _snprintf_s(h, sizeof h, _TRUNCATE, "%.1f above=%.1f", r.terrain, r.pos.p[1] - r.terrain);
    else _snprintf_s(h, sizeof h, _TRUNCATE, "unread");
    if (r.key != wayout::kNoPiece) _snprintf_s(fl, sizeof fl, _TRUNCATE, "own");
    else if (r.floorFound != wayout::kYes) _snprintf_s(fl, sizeof fl, _TRUNCATE, "none-near");
    else _snprintf_s(fl, sizeof fl, _TRUNCATE, "near(%.1f,%.1f,%.1f) %.1f away", r.floor.p[0], r.floor.p[1], r.floor.p[2], wayout::Dist(r.floor, r.pos));
    _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] %s begin verdict=%s who=%s uid=%u pos=(%.1f,%.1f,%.1f) piece=%s pieceId=%u mark=%s inside=%d terrain=%s code=%d floor=%s",
                tag.c_str(), wayout::VerdictWord(r.verdict), g_woTestWho, g_woUid, r.pos.p[0], r.pos.p[1], r.pos.p[2], WoKeyText(r.key).c_str(), r.pieceId, WoMarkText(r.mark).c_str(), r.pieceId > 0xFFFFu ? 1 : 0, h, r.code, fl);
    DebugLog(std::string(l));
    char race[64];
    if (KapiRaceSidOf((::Character*)c, race, (int)sizeof race) != 1) { race[0] = '?'; race[1] = 0; }
    _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] %s body race=%s swims=%d belowWater=%.1f", tag.c_str(), race, RaceBoolOf((::Character*)c, "swims"), wayout::kWaterHeight - r.pos.p[1]);
    DebugLog(std::string(l));
    for (int i = 0; i < r.outers; ++i)
    {
        const wayout::Outer& o = r.outer[i];
        if (o.found != wayout::kYes) continue;
        _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] %s outer %d at=(%.1f,%.1f,%.1f) dist=%.1f height=%.1f mark=%s goal=%s route=%s", tag.c_str(), i + 1, o.at.p[0], o.at.p[1], o.at.p[2], o.dist, o.at.p[1],
                    WoMarkText(o.mark).c_str(), o.goalOk == wayout::kYes ? "found" : "not-found", wayout::AnswerWord(o.route));
        DebugLog(std::string(l));
    }
    if (s.lock[0] != wayout::kLockNone || s.doors.unread != 0) DebugLog("[WAYOUT] " + tag + " " + WoDoorsText(s));
    for (int i = 0, shown = 0; i < s.doors.n && shown < kWoCandShown; ++i)
    {
        const wayout::Door& d = s.doors.door[i];
        if (d.met == 0) continue;
        ++shown;
        _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] %s locked door %d area=%d,%d at=(%.1f,%.1f,%.1f) box=(%.1f,%.1f,%.1f)", tag.c_str(), shown, d.area[0], d.area[1], d.at[0], (d.lo[1] + d.hi[1] + wayout::kDoorUnder) * 0.5f, d.at[1],
                    d.hi[0] - d.lo[0], d.hi[1] - d.lo[1], d.hi[2] - d.lo[2]);
        DebugLog(std::string(l));
    }
    if (r.verdict == wayout::kTrapped || s.locked != 0) WoTestCands(tag, s);
    int used, none;
    if (s.second.outers >= 0)
    {
        WoCount(s.second, &used, &none);
        _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] %s second verdict=%s msAfterFirst=%.0f pos=(%.1f,%.1f,%.1f) outer[asked,used,none]=%d,%d,%d", tag.c_str(), wayout::VerdictWord(s.second.verdict), s.secondMs - s.firstMs,
                    s.second.pos.p[0], s.second.pos.p[1], s.second.pos.p[2], s.second.outers, used, none);
        DebugLog(std::string(l));
    }
    WoCount(r, &used, &none);
    _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] %s end verdict=%s outer[asked,used,none]=%d,%d,%d move=%s ", tag.c_str(), wayout::VerdictWord(r.verdict), r.outers, used, none, wayout::MoveWord(s.move));
    DebugLog(std::string(l) + WoFramesText(s));
}
void WoTestDone(void* c, const wayout::Search& s)
{
    const std::string tag = g_woTestTag;
    char l[300];
    if (s.end != wayout::kEndDone)
    {
        _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] %s %s why=%s phase=%s use=%d frames=%d waits=%d restarts=%d worstFrameMs=%.2f faulted=%d", tag.c_str(), wayout::EndDropped(s.end) != 0 ? "dropped" : "no-answer",
                    wayout::EndWord(s.end), wayout::PhaseWord(s.phase), s.use, s.steps, s.waits, s.restarts, s.worstStepMs, g_woFaulted);
        DebugLog(std::string(l));
    }
    else
    {
        if (s.only == 0) WoTestLines(tag, c, s);
        else WoTestSpotLines(tag, s);
        if (s.use != 0)
        {
            const wayout::Spot& to = s.again.at;
            const int moved = s.ready != 0 ? MoveCharacterAt((::Character*)c, to.p[0], to.p[1], to.p[2]) : 0;
            _snprintf_s(l, sizeof l, _TRUNCATE, "[WAYOUT] %s go moved=%d uid=%u to=(%.1f,%.1f,%.1f) recheck=%s why=%s", tag.c_str(), moved == 1 ? 1 : 0, g_woUid, to.p[0], to.p[1], to.p[2],
                        s.phase == wayout::kAgain ? wayout::SpotWord(s.again.why) : "not-asked", s.ready == 0 ? wayout::MoveWord(s.move) : (moved == 1 ? "ok" : (moved == 2 ? "knocked-out" : "refused")));
            DebugLog(std::string(l));
        }
    }
    g_woTestTag.clear(); g_woTestWho = "";
}
}

void WayOutTest(const std::string& label, bool watched, bool go, const float* place, std::string* out)
{
    if (wayout::LabelOk(label.c_str()) == 0) { *out = "error waytest: usage waytest [label] [watched | go | spot <x> <y> <z>] - the label: letters, digits and '-', at most 32"; return; }
    void* c = watched ? (void*)GetTarget() : FirstSelectedCharacter();
    const char* who = watched ? "watched" : "selected";
    if (c == 0 && !watched) { c = SpawnFirstPlayerCharacter(); who = "first-player-character"; }
    const std::string tag = label.empty() ? "-" : label;
    const int got = WayOutStart(c, go, WoTestDone);   /* a search still running writes its line under its own label here */
    if (got == 1 && place != 0)
    {   /* the character only stands for the running world here: the search starts from the place */
        wayout::Spot at;
        at.p[0] = place[0]; at.p[1] = place[1]; at.p[2] = place[2];
        wayout::BeginAt(&g_wo, at, StoreWorldGenNow(), g_woEngine.Ms());
    }
    if (got == 1) { g_woTestTag = tag; g_woTestWho = who; *out = "ok waytest " + tag + " started"; return; }
    *out = std::string("error waytest: ") + (got < 0 ? (g_woFaulted != 0 ? "a map call faulted - the map calls are off" : "this executable has no address for the map calls (rows optional:wayout)") : "no live character, or no running world");
    DebugLog("[WAYOUT] " + tag + " " + *out);
}
#endif
}   /* namespace coop */

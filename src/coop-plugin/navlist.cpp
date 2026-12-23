/* navlist.cpp - T-1480 (owner 1892 c): FINAL-FORM RELEASE LOG LINES, tagged [NAVLIST], and ONE ENGINE FIX - the filer's entry
   check (common/navrefile.h; 05-findings F2580): a walking-map piece that reaches the filer still holding a map is emptied by
   the engine's own emptier first, so the filer cannot free the piece's own waiting-list entry and list the freed object again.
   Every other detour calls the engine's own function with the registers it was given and returns its answer; its lines only
   read. DEV builds only: the `navtest stitchrace` lever (NavTestStitchRace below) and the `navtest refile` switch (NavTestRefile
   below) that turns the entry check's empty-first step off for a bench run.

   THE QUESTION (05-findings F2049, F2051; 1.0.65 addresses, 1.0.68 = +0x140 for every walking-map function below). The
   walking-map manager's background loop 0x3AE350 takes a piece from its waiting list (+0x270: count +0x278, array of piece
   pointers +0x280) and reads the piece's map data +0x28 with no empty check (the crash at 0x3AE74B; 1.0.68 0x3AE88B). Five
   engine roads empty (+0x28 = 0, the emptier 0x3AB8A0) or free a piece and never look at that list; which one fires is
   unproven. The lines name the road, and who made the jobs.

   THE HOOKS (rows: addresses/*.txt, optional:navlist - a missing row switches off only these lines):
   1. NavPieceEmpty 0x3AB8A0 (mgr, piece) entry - BACKGROUND (walking-map) THREAD. Only when the piece IS on mgr's waiting
      list: one line with the piece, its id +0x3C, its map +0x28 and the caller named by its return address - route1-filer-dup
      0x3AC855 (0x3AC840, the filer's 'already in add list' free), route2-empty-owner 0x3C8C2F, route3-remove-building 0x3AD79A,
      route4-unload-area 0x3AC91B / 0x3AC981, route5-area-result 0x3ADCD4, add-loop 0x3AE862, else the raw exe offset. 20 lines.
   2. NavResultFile 0x3ACD20 (mgr, piece) entry - BACKGROUND THREAD. When the piece being filed is on the list, or another listed
      piece has its id (the engine's own 'already in add list' test): one line, caller house-box-result 0x3C8D64 / area-result
      0x3AD9CC, 0x3ADBB7. 20 lines.
   3. NavJobRemoveBuilding 0x3AD600 (mgr, hand) and NavJobUnloadArea 0x3AD1C0 (mgr, area) entry - BACKGROUND THREAD. Which
      pieces they free is found through the manager's tree (+0x248) or the area - not cheap to repeat safely here - so one line
      per call made WHILE THE WAITING LIST IS NOT EMPTY (an empty list cannot hold a freed piece): the hand / area and the first
      four waiting pieces. 50 lines for the two.
   4. WalkMapDeferInterior 0x4D2340 (list, building, all) - the deferred interior ask the mod and the game both use - and
      NavInteriorJobMake 0x3ABDE0 (mgr, hand) - the job maker its drain 0x4E3727 (and 0x556E7F directly) calls. Not one line per
      call: a count per building (keyed by the building's hand +0x58, the fields 0x4D2340 copies), by caller module (this mod's
      DLL / the game exe / another module); one [NAVLIST] asks line per building whose 5 s window closed with 2+ asks or 2+ jobs.
      100 lines. MAIN THREAD for the asks (Inferred: the game's two callers and the mod's); the table is under a lock anyway.

   THREADS. DebugLog may be called from any thread (coop_log.h: one lock, the text copied outside it; coop_log.cpp WriteLine).
   Every engine read is in a __try helper with no C++ object in its frame; the lines are formatted into stack buffers. The
   route names are proven at install: each one's call site must be a CALL that leads (through its jump stub) to the hooked
   function in THIS executable - otherwise the line gives the raw offset only. */
#include <windows.h>
#include <intrin.h>   /* _ReturnAddress */
#include <stdio.h>
#include <string.h>
#include "navlist.h"
#include "coop_log.h"
#include "hooks.h"
#include "addresses.h"
#include "../common/navrefile.h"   /* the filer's entry check */

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlNavlistL216;   /* [NAVLIST] piece emptied while */
static swlogbudget::Gate s_rlNavlistL238;   /* [NAVLIST] piece filed while */
static swlogbudget::Gate s_rlNavlistL276;   /* [NAVLIST] */
static swlogbudget::Gate s_rlNavlistL384;   /* [NAVLIST] asks building */

#pragma intrinsic(_ReturnAddress)

namespace coop {
namespace {

unsigned long long kNlEmptyRva = 0;   static AddrReg kNlEmptyRva_reg("NavPieceEmpty", &kNlEmptyRva);          /* Steam_1.0.65 0x3AB8A0, 1.0.68 0x3AB9E0: void (NavMeshManager*, piece*) - empties +0x28 */
unsigned long long kNlFileRva = 0;    static AddrReg kNlFileRva_reg("NavResultFile", &kNlFileRva);            /* Steam_1.0.65 0x3ACD20, 1.0.68 0x3ACE60: (NavMeshManager*, piece*) - files a finished piece */
unsigned long long kNlRmbRva = 0;     static AddrReg kNlRmbRva_reg("NavJobRemoveBuilding", &kNlRmbRva);       /* Steam_1.0.65 0x3AD600, 1.0.68 0x3AD740: (NavMeshManager*, hand*) - job type 2 */
unsigned long long kNlUnloadRva = 0;  static AddrReg kNlUnloadRva_reg("NavJobUnloadArea", &kNlUnloadRva);     /* Steam_1.0.65 0x3AD1C0, 1.0.68 0x3AD300: (NavMeshManager*, area*) - job type 1 */
unsigned long long kNlJobRva = 0;     static AddrReg kNlJobRva_reg("NavInteriorJobMake", &kNlJobRva);         /* Steam_1.0.65 0x3ABDE0, 1.0.68 0x3ABF20: (NavMeshManager*, hand*) - an interior job */
unsigned long long kNlAskRva = 0;     static AddrReg kNlAskRva_reg("WalkMapDeferInterior", &kNlAskRva);       /* Steam_1.0.65 0x4D2340, 1.0.68 0x4D2DD0: (list, building*, char all) - also build.cpp's binding */
unsigned long long kNlStitchRva = 0;  static AddrReg kNlStitchRva_reg("NavStitchJobMake", &kNlStitchRva);    /* Steam_1.0.65 0x3C7080, 1.0.68 0x3C71C0: void (jobs*, piece*) - queues a Stitch job (type 4), jobs = mgr +0x290; the lever's hook */
unsigned long long kNlPartialRva = 0; static AddrReg kNlPartialRva_reg("NavPartialJobMake", &kNlPartialRva); /* Steam_1.0.65 0x3C68E0, 1.0.68 0x3C6A20: void (jobs*, zone*, box*) - queues a Partial job (type 1); the lever's call */

const size_t kMgrWaitCount = 0x278;   /* unsigned, the waiting list's count (dc_3ae350:149-160) */
const size_t kMgrWaitArray = 0x280;   /* piece** */
const size_t kPieceMap = 0x28;        /* the piece's map data - the add loop reads +0x1A4 of it */
const size_t kPieceId = 0x3C;
const size_t kBldHand = 0x58;         /* RootObjectBase::handle; 0x4D2340 copies its +0x08..+0x18 into the list entry */
const unsigned kScanMax = 1024;       /* waiting pieces looked at, at most */

const LONG kRouteLineCap = 20, kFileLineCap = 20, kJobLineCap = 50, kAskLineCap = 100;
const DWORD kAskWindowMs = 5000;

typedef unsigned long long (*Nl4Fn)(void*, void*, void*, void*);
Nl4Fn orig_nlEmpty = 0, orig_nlFile = 0, orig_nlRmb = 0, orig_nlUnload = 0, orig_nlJob = 0, orig_nlAsk = 0;

volatile LONG g_nlEmptyLines = 0, g_nlFileLines = 0, g_nlJobLines = 0;
uintptr_t g_exeLo = 0, g_exeHi = 0, g_modLo = 0, g_modHi = 0;
int g_askHookOn = 0;


/* ---- the routes: each caller's return address is its own table row (ret, optional:navlist - the CALL bytes before it checked
   at start by the address gate); at install a route is named only when that CALL also leads to the hooked function ---- */
unsigned long long kNlRetFilerDup = 0;      static AddrReg kNlRetFilerDup_reg("NavEmptyRetFilerDup", &kNlRetFilerDup);             /* 1.0.65 0x3AC855 in 0x3AC840 */
unsigned long long kNlRetEmptyOwner = 0;    static AddrReg kNlRetEmptyOwner_reg("NavEmptyRetEmptyOwner", &kNlRetEmptyOwner);       /* 0x3C8C2F in 0x3C8B70 */
unsigned long long kNlRetRemoveBld = 0;     static AddrReg kNlRetRemoveBld_reg("NavEmptyRetRemoveBuilding", &kNlRetRemoveBld);     /* 0x3AD79A in 0x3AD600 */
unsigned long long kNlRetUnload1 = 0;       static AddrReg kNlRetUnload1_reg("NavEmptyRetUnloadArea1", &kNlRetUnload1);            /* 0x3AC91B in 0x3AC8B0 */
unsigned long long kNlRetUnload2 = 0;       static AddrReg kNlRetUnload2_reg("NavEmptyRetUnloadArea2", &kNlRetUnload2);            /* 0x3AC981 in 0x3AC8B0 */
unsigned long long kNlRetAreaResult = 0;    static AddrReg kNlRetAreaResult_reg("NavEmptyRetAreaResult", &kNlRetAreaResult);       /* 0x3ADCD4 in 0x3AD800 */
unsigned long long kNlRetAddLoop = 0;       static AddrReg kNlRetAddLoop_reg("NavEmptyRetAddLoop", &kNlRetAddLoop);                /* 0x3AE862 in 0x3AE350 */
unsigned long long kNlRetFileHouse = 0;     static AddrReg kNlRetFileHouse_reg("NavFileRetHouseBox", &kNlRetFileHouse);            /* 0x3C8D64 in 0x3C8B70 */
unsigned long long kNlRetFileArea1 = 0;     static AddrReg kNlRetFileArea1_reg("NavFileRetAreaResult1", &kNlRetFileArea1);         /* 0x3AD9CC in 0x3AD800 */
unsigned long long kNlRetFileArea2 = 0;     static AddrReg kNlRetFileArea2_reg("NavFileRetAreaResult2", &kNlRetFileArea2);         /* 0x3ADBB7 in 0x3AD800 */
unsigned long long kNlRetJobDrain = 0;      static AddrReg kNlRetJobDrain_reg("NavJobRetDrain", &kNlRetJobDrain);                  /* 0x4E3727 in 0x4E3690's drain */
unsigned long long kNlRetJobDirect = 0;     static AddrReg kNlRetJobDirect_reg("NavJobRetDirect", &kNlRetJobDirect);               /* 0x556E7F in 0x5567F0 */
enum { kHkEmpty = 0, kHkFile = 1, kHkJob = 2 };
struct NlRoute { const char* name; int hook; const unsigned long long* row; uintptr_t now; };
NlRoute g_routes[] = {
    { "route1-filer-dup",       kHkEmpty, &kNlRetFilerDup, 0 },
    { "route2-empty-owner",     kHkEmpty, &kNlRetEmptyOwner, 0 },
    { "route3-remove-building", kHkEmpty, &kNlRetRemoveBld, 0 },
    { "route4-unload-area",     kHkEmpty, &kNlRetUnload1, 0 },
    { "route4-unload-area",     kHkEmpty, &kNlRetUnload2, 0 },
    { "route5-area-result",     kHkEmpty, &kNlRetAreaResult, 0 },
    { "add-loop",               kHkEmpty, &kNlRetAddLoop, 0 },
    { "house-box-result",       kHkFile,  &kNlRetFileHouse, 0 },
    { "area-result",            kHkFile,  &kNlRetFileArea1, 0 },
    { "area-result",            kHkFile,  &kNlRetFileArea2, 0 },
    { "deferred-drain",         kHkJob,   &kNlRetJobDrain, 0 },
    { "direct-0x5567F0",        kHkJob,   &kNlRetJobDirect, 0 },
};
const int kRoutes = (int)(sizeof(g_routes) / sizeof(g_routes[0]));

/* The CALL ending at ret leads to fn (directly or through up to two E9 jump stubs). Guarded; no C++ object. */
int NlCallLeadsToPod(uintptr_t ret, uintptr_t fn)
{
    __try
    {
        const unsigned char* p = (const unsigned char*)(ret - 5);
        if (p[0] != 0xE8) return 0;
        uintptr_t t = ret + (uintptr_t)(intptr_t)*(const int*)(p + 1);
        for (int hop = 0; hop < 3; ++hop)
        {
            if (t == fn) return 1;
            if (*(const unsigned char*)t != 0xE9) return 0;
            t = t + 5 + (uintptr_t)(intptr_t)*(const int*)(t + 1);
        }
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
unsigned long long NlHookedRva(int hook) { return hook == kHkEmpty ? kNlEmptyRva : (hook == kHkFile ? kNlFileRva : kNlJobRva); }
const char* NlRouteName(int hook, uintptr_t ret)
{
    for (int i = 0; i < kRoutes; ++i) if (g_routes[i].hook == hook && g_routes[i].now != 0 && g_routes[i].now == ret) return g_routes[i].name;
    return "unnamed";
}
void NlCallerText(int hook, void* ret, char* out, size_t cap)
{
    const uintptr_t r = (uintptr_t)ret;
    if (r >= g_exeLo && r < g_exeHi) _snprintf_s(out, cap, _TRUNCATE, "%s exe+0x%llX", NlRouteName(hook, r), (unsigned long long)(r - g_exeLo));
    else _snprintf_s(out, cap, _TRUNCATE, "outside the exe 0x%llX", (unsigned long long)r);
}

/* The image's span from its own PE header. Guarded. */
int NlImageSpanPod(uintptr_t base, uintptr_t* hi)
{
    __try
    {
        const IMAGE_DOS_HEADER* d = (const IMAGE_DOS_HEADER*)base;
        if (d->e_magic != IMAGE_DOS_SIGNATURE) return 0;
        const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(base + (uintptr_t)d->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
        *hi = base + (uintptr_t)nt->OptionalHeader.SizeOfImage;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* ---- the waiting list ---- */
struct NlListLook
{
    unsigned count;        /* the list's count */
    int slot;              /* the piece's own slot, -1 = not listed */
    const void* sameId;    /* another listed piece with the piece's id, 0 = none */
    int sameIdSlot;
    int id;                /* the piece's id +0x3C */
    const void* map;       /* the piece's +0x28 */
    int shown;             /* first[] filled */
    const void* first[4];
    int firstId[4];
};
/* Guarded; no C++ object. piece may be 0 (only the list's head is read). 1 = read, 0 = faulted. */
int NlListLookPod(const void* mgr, const void* piece, NlListLook* o)
{
    __try
    {
        o->count = 0; o->slot = -1; o->sameId = 0; o->sameIdSlot = -1; o->id = -1; o->map = 0; o->shown = 0;
        if (piece != 0)
        {
            o->id = *(const int*)((const char*)piece + kPieceId);
            o->map = *(const void* const*)((const char*)piece + kPieceMap);
        }
        const unsigned n = *(const unsigned*)((const char*)mgr + kMgrWaitCount);
        const void* const* arr = *(const void* const* const*)((const char*)mgr + kMgrWaitArray);
        o->count = n;
        if (n == 0 || arr == 0) return 1;
        const unsigned lim = n < kScanMax ? n : kScanMax;
        for (unsigned i = 0; i < lim; ++i)
        {
            const void* p = arr[i];
            if (o->shown < 4) { o->first[o->shown] = p; o->firstId[o->shown] = -1; ++o->shown; }
            if (p == 0) continue;
            if (p == piece) { if (o->slot < 0) o->slot = (int)i; continue; }
            if (piece != 0 && o->sameId == 0 && *(const int*)((const char*)p + kPieceId) == o->id) { o->sameId = p; o->sameIdSlot = (int)i; }
        }
        for (int k = 0; k < o->shown; ++k) if (o->first[k] != 0) o->firstId[k] = *(const int*)((const char*)o->first[k] + kPieceId);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void NlFirstText(const NlListLook& L, char* out, size_t cap)
{
    out[0] = 0;
    size_t at = 0;
    for (int k = 0; k < L.shown && at + 1 < cap; ++k)
    {
        const int w = _snprintf_s(out + at, cap - at, _TRUNCATE, "%s0x%p id=%d", k == 0 ? "" : ", ", L.first[k], L.firstId[k]);
        if (w < 0) break;
        at += (size_t)w;
    }
    if (L.count > (unsigned)L.shown && at + 1 < cap) _snprintf_s(out + at, cap - at, _TRUNCATE, ", ...");
}

#ifdef SW_DEV_BUILD
void NlHoldEmptied(void* piece, void* ret);   /* the `navtest stitchrace loaded` hold (below): the emptier and the filer note it */
void NlHoldFiled(void* piece);
#endif
/* ---- 1. the emptier ---- */
void NlEmptyNote(void* mgr, void* piece, void* ret)
{
    NlListLook L;
    if (NlListLookPod(mgr, piece, &L) == 0 || L.slot < 0) return;
    const LONG n = ::InterlockedIncrement(&g_nlEmptyLines);
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlNavlistL216, "[NAVLIST] piece emptied while", 0, 0)) == kLogGateDrop) return;
    char who[96], line[400];
    NlCallerText(kHkEmpty, ret, who, sizeof(who));
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] piece emptied while still on the waiting list: piece=0x%p id=%d map=0x%p slot=%d of %u; caller %s; thread %lu (line %ld of %ld%s)",
                piece, L.id, L.map, L.slot, L.count, who, (unsigned long)::GetCurrentThreadId(), (long)n, (long)kRouteLineCap,
                "");
    RateLogOut(sw_qd, line);
}
unsigned long long detour_nlEmpty(void* mgr, void* piece, void* a3, void* a4)
{
    NlEmptyNote(mgr, piece, _ReturnAddress());
#ifdef SW_DEV_BUILD
    NlHoldEmptied(piece, _ReturnAddress());   /* the loaded hold's 'row unloaded' step; nothing while the lever is not in loaded mode */
#endif
    return orig_nlEmpty(mgr, piece, a3, a4);
}

/* ---- 2. the filer ---- */
void NlFileNote(void* mgr, void* piece, void* ret)
{
    NlListLook L;
    if (NlListLookPod(mgr, piece, &L) == 0 || (L.slot < 0 && L.sameId == 0)) return;
    const LONG n = ::InterlockedIncrement(&g_nlFileLines);
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlNavlistL238, "[NAVLIST] piece filed while", 0, 0)) == kLogGateDrop) return;
    char who[96], how[96], line[440];
    NlCallerText(kHkFile, ret, who, sizeof(who));
    if (L.slot >= 0) _snprintf_s(how, sizeof(how), _TRUNCATE, "the same piece at slot %d", L.slot);
    else _snprintf_s(how, sizeof(how), _TRUNCATE, "another piece 0x%p with the same id at slot %d", L.sameId, L.sameIdSlot);
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] piece filed while already on the waiting list: piece=0x%p id=%d map=0x%p listed as %s of %u; caller %s; thread %lu (line %ld of %ld%s)",
                piece, L.id, L.map, how, L.count, who, (unsigned long)::GetCurrentThreadId(), (long)n, (long)kFileLineCap,
                "");
    RateLogOut(sw_qd, line);
}
/* ---- the filer's entry check (common/navrefile.h): a piece that still holds a map is emptied first ----
   BACKGROUND (walking-map) THREAD: the filer's callers are the pass's result filing (Read). The emptier is called through the hook's
   trampoline (orig_nlEmpty, so its notes above do not count this call), or at its own entry when that hook did not take. */
int g_nlRefileOn = 0;   /* set once at install: 1 = the emptier row resolved, the check runs */
int g_nlFileHook = 0;   /* set once at install: the filer's hook result (1 = on) */
#ifdef SW_DEV_BUILD
volatile LONG g_nlRefileSwitch = 1;   /* `navtest refile off|on`: 0 = the empty-first step is skipped (noted only). Default on */
volatile LONG g_nlRefileNoted = 0;    /* pieces filed still holding a map while the switch was off */
#endif
int NlRefileSwitch()
{
#ifdef SW_DEV_BUILD
    return (int)g_nlRefileSwitch;
#else
    return 1;
#endif
}
volatile LONG g_nlRefiles = 0;
navrefile::MinuteTable g_nlRefileLines;
SRWLOCK g_nlRefileLock = SRWLOCK_INIT;
int NlPieceMapPod(const void* piece, const void** map, int* id)   /* Guarded; no C++ object. 1 = read */
{
    __try { *map = *(const void* const*)((const char*)piece + kPieceMap); *id = *(const int*)((const char*)piece + kPieceId); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *map = 0; *id = -1; return 0; }
}
struct NlFileCall { void* a3; void* a4; unsigned long long r; };
void NlCallEmptier(void*, void* mgr, void* piece)
{
    if (orig_nlEmpty != 0) orig_nlEmpty(mgr, piece, 0, 0);
    else ((Nl4Fn)(g_exeLo + (uintptr_t)kNlEmptyRva))(mgr, piece, 0, 0);
}
void NlCallFiler(void* ctx, void* mgr, void* piece)
{
    NlFileCall* c = (NlFileCall*)ctx;
    c->r = orig_nlFile(mgr, piece, c->a3, c->a4);
}
void NlRefileLine(int id, const void* map)
{
    const LONG total = ::InterlockedIncrement(&g_nlRefiles);
    unsigned held = 0;
    ::AcquireSRWLockExclusive(&g_nlRefileLock);
    const int due = navrefile::LineDue(&g_nlRefileLines, id, (unsigned)::GetTickCount(), &held);
    ::ReleaseSRWLockExclusive(&g_nlRefileLock);
    if (due == 0) return;
    char line[300];
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] a walking-map piece was filed again while it still had a map; emptied first: area id=%d map=0x%p (%u more for this id in the last minute not written; %ld in all)",
                id, map, held, (long)total);
    DebugLog(line);
}
#ifdef SW_DEV_BUILD
void NlRefileOffLine(const void* piece, int id, const void* map)   /* every one: the switch is off only on the bench */
{
    const LONG total = ::InterlockedIncrement(&g_nlRefileNoted);
    char line[300];
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] a walking-map piece was filed again while it still had a map - NOT emptied, test switch off: piece=0x%p area id=%d map=0x%p (%ld in all)",
                piece, id, map, (long)total);
    DebugLog(line);
}
#endif
unsigned long long detour_nlFile(void* mgr, void* piece, void* a3, void* a4)
{
    NlFileNote(mgr, piece, _ReturnAddress());
#ifdef SW_DEV_BUILD
    NlHoldFiled(piece);   /* the loaded hold's 'Partial filed' / 'Stitch filed' steps; nothing while the lever is not in loaded mode */
#endif
    const void* map = 0;
    int id = -1;
    if (g_nlRefileOn == 0 || NlPieceMapPod(piece, &map, &id) == 0) return orig_nlFile(mgr, piece, a3, a4);
#ifdef SW_DEV_BUILD
    if (navrefile::Choice(NlRefileSwitch(), map) == navrefile::kNotedOnly) { NlRefileOffLine(piece, id, map); return orig_nlFile(mgr, piece, a3, a4); }
#endif
    NlFileCall c = { a3, a4, 0 };
    if (navrefile::FileEntry(mgr, piece, map, &NlCallEmptier, &NlCallFiler, &c) != 0) NlRefileLine(id, map);
    return c.r;
}

/* ---- 3. the removal and unload jobs ---- */
int NlHandPod(const void* h, int f[5])   /* +0x08 (0x3ABDE0 makes a job only when it is 0), +0x0C, +0x10, +0x14, +0x18. Guarded */
{
    __try
    {
        for (int i = 0; i < 5; ++i) f[i] = *(const int*)((const char*)h + 8 + 4 * i);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { for (int i = 0; i < 5; ++i) f[i] = 0; return 0; }
}
int NlAreaPod(const void* area, unsigned* a, unsigned* b)   /* the two words at +0x18 0x3AD1C0 names the area by. Guarded */
{
    __try { *a = *(const unsigned*)((const char*)area + 0x18); *b = *(const unsigned*)((const char*)area + 0x1C); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *a = 0; *b = 0; return 0; }
}
void NlJobNote(int unload, void* mgr, void* arg)
{
    NlListLook L;
    if (NlListLookPod(mgr, 0, &L) == 0 || L.count == 0) return;
    const LONG n = ::InterlockedIncrement(&g_nlJobLines);
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlNavlistL276, "[NAVLIST]", 0, 0)) == kLogGateDrop) return;
    char what[120], first[220], line[520];
    if (unload != 0)
    {
        unsigned a = 0, b = 0;
        const int ok = NlAreaPod(arg, &a, &b);
        _snprintf_s(what, sizeof(what), _TRUNCATE, "unload-area job (0x3AD1C0): area=0x%p +0x18=%08X,%08X%s", arg, a, b, ok != 0 ? "" : " (unreadable)");
    }
    else
    {
        int f[5];
        const int ok = NlHandPod(arg, f);
        _snprintf_s(what, sizeof(what), _TRUNCATE, "remove-building job (0x3AD600): hand=%d.%d.%d.%d.%d%s", f[0], f[1], f[2], f[3], f[4], ok != 0 ? "" : " (unreadable)");
    }
    NlFirstText(L, first, sizeof(first));
    _snprintf_s(line, sizeof(line), _TRUNCATE, "[NAVLIST] %s while %u pieces wait to be added (%s); thread %lu (line %ld of %ld%s)",
                what, L.count, first, (unsigned long)::GetCurrentThreadId(), (long)n, (long)kJobLineCap, "");
    RateLogOut(sw_qd, line);
}
unsigned long long detour_nlRmb(void* mgr, void* hand, void* a3, void* a4)
{
    NlJobNote(0, mgr, hand);
    return orig_nlRmb(mgr, hand, a3, a4);
}
unsigned long long detour_nlUnload(void* mgr, void* area, void* a3, void* a4)
{
    NlJobNote(1, mgr, area);
    return orig_nlUnload(mgr, area, a3, a4);
}

/* ---- 4. who asked: a count per building, one line per busy 5 s window ---- */
enum { kModMod = 0, kModExe = 1, kModOther = 2 };
int NlModuleOf(uintptr_t r)
{
    if (r >= g_exeLo && r < g_exeHi) return kModExe;
    if (r >= g_modLo && r < g_modHi) return kModMod;
    return kModOther;
}
struct NlAskRow
{
    int used;
    int key[4];             /* the hand's +0x0C..+0x18 */
    void* b;                /* the building, from the ask (0 when only a job was seen) */
    DWORD start, last;
    int asks, ask[3], immediate;   /* 0x4D2340 by module (kMod*); its 'all' flag set */
    int jobs, jobDrain, jobDirect, jobOther;   /* 0x3ABDE0 by caller */
    uintptr_t firstExeAsk, otherAsk, otherJob;
};
const int kAskRows = 128;
NlAskRow g_ask[kAskRows];
CRITICAL_SECTION g_askCs;
volatile LONG g_askCsInit = 0;
volatile LONG g_askLines = 0;

/* the row of the building with this key (a new one when none, or when its window ended - *closed then holds the ended window,
   *haveClosed = 1, for the caller to summarise after the lock). UNDER g_askCs */
NlAskRow* NlAskRowFor(const int key[4], DWORD now, NlAskRow* closed, int* haveClosed)
{
    *haveClosed = 0;
    NlAskRow* freeRow = 0;
    NlAskRow* oldest = 0;
    for (int i = 0; i < kAskRows; ++i)
    {
        NlAskRow* r = &g_ask[i];
        if (r->used == 0) { if (freeRow == 0) freeRow = r; continue; }
        if (memcmp(r->key, key, sizeof(r->key)) == 0)
        {
            if (now - r->start < kAskWindowMs) return r;
            *closed = *r; *haveClosed = 1;   /* its window ended: summarised by the caller, the row starts again */
            memset(r, 0, sizeof(*r));
            freeRow = r;
            break;
        }
        if (oldest == 0 || (LONG)(r->start - oldest->start) < 0) oldest = r;
    }
    if (freeRow == 0)
    {
        if (oldest == 0) return 0;
        *closed = *oldest; *haveClosed = 1;   /* the table is full: the oldest window closes early */
        memset(oldest, 0, sizeof(*oldest));
        freeRow = oldest;
    }
    freeRow->used = 1;
    memcpy(freeRow->key, key, sizeof(freeRow->key));
    freeRow->start = now;
    return freeRow;
}
void NlModuleName(uintptr_t r, char* out, size_t cap)
{
    out[0] = 0;
    HMODULE m = 0;
    char path[MAX_PATH];
    if (r == 0 || ::GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)r, &m) == 0 || m == 0
        || ::GetModuleFileNameA(m, path, (DWORD)sizeof(path)) == 0)
    {
        _snprintf_s(out, cap, _TRUNCATE, "no module (0x%llX)", (unsigned long long)r);
        return;
    }
    path[sizeof(path) - 1] = 0;
    const char* slash = strrchr(path, '\\');
    _snprintf_s(out, cap, _TRUNCATE, "%s+0x%llX", slash != 0 ? slash + 1 : path, (unsigned long long)(r - (uintptr_t)m));
}
/* a closed window: its line when it had 2+ asks or 2+ jobs. NOT under g_askCs */
void NlAskSummary(const NlAskRow& r)
{
    if (r.asks < 2 && r.jobs < 2) return;
    const LONG n = ::InterlockedIncrement(&g_askLines);
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlNavlistL384, "[NAVLIST] asks building", 0, 0)) == kLogGateDrop) return;
    char game[48], other[160], line[640];
    game[0] = 0; other[0] = 0;
    if (r.firstExeAsk != 0)   /* the game's first caller (1.0.65: exe+0x79D939 or exe+0x7AD1BF, the purchase) */
        _snprintf_s(game, sizeof(game), _TRUNCATE, " first from exe+0x%llX", (unsigned long long)(r.firstExeAsk - g_exeLo));
    if (r.otherAsk != 0 || r.otherJob != 0)
    {
        char m[120];
        NlModuleName(r.otherAsk != 0 ? r.otherAsk : r.otherJob, m, sizeof(m));
        _snprintf_s(other, sizeof(other), _TRUNCATE, "; another module's call from %s", m);
    }
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] asks building=0x%p hand=%d.%d.%d.%d: %d interior walking-map asks in %lu ms (this mod %d, the game %d%s, other %d; with the 'all' flag %d)"
                " and %d interior jobs made (from the deferred drain %d, direct %d, other caller %d)%s (line %ld of %ld%s)",
                r.b, r.key[0], r.key[1], r.key[2], r.key[3], r.asks, (unsigned long)(r.last - r.start), r.ask[kModMod], r.ask[kModExe], game,
                r.ask[kModOther], r.immediate, r.jobs, r.jobDrain, r.jobDirect, r.jobOther, other,
                (long)n, (long)kAskLineCap, "");
    RateLogOut(sw_qd, line);
}
/* the building's hand fields read from building b (+0x58). Guarded */
int NlBldKeyPod(const void* b, int key[4], int* type)
{
    __try
    {
        const char* h = (const char*)b + kBldHand;
        *type = *(const int*)(h + 8);
        for (int i = 0; i < 4; ++i) key[i] = *(const int*)(h + 0x0C + 4 * i);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void NlAskNote(void* b, int all, uintptr_t ret)
{
    if (b == 0) return;   /* the engine's own default entry: no building to count */
    int key[4], type = 0;
    if (NlBldKeyPod(b, key, &type) == 0) return;   /* type: read, not used - 0x4D2340 copies the hand whatever it holds */
    const int mod = NlModuleOf(ret);
    const DWORD now = ::GetTickCount();
    NlAskRow closed;
    int haveClosed = 0;
    ::EnterCriticalSection(&g_askCs);
    NlAskRow* r = NlAskRowFor(key, now, &closed, &haveClosed);
    if (r != 0)
    {
        r->b = b; r->last = now; ++r->asks; ++r->ask[mod];
        if (all != 0) ++r->immediate;
        if (mod == kModExe && r->firstExeAsk == 0) r->firstExeAsk = ret;
        if (mod == kModOther && r->otherAsk == 0) r->otherAsk = ret;
    }
    ::LeaveCriticalSection(&g_askCs);
    if (haveClosed != 0) NlAskSummary(closed);
}
void NlJobAskNote(void* hand, uintptr_t ret)
{
    int f[5];
    if (NlHandPod(hand, f) == 0) return;
    if (f[0] != 0) return;   /* 0x3ABDE0 makes no job for it (its test at +0x08) */
    const int key[4] = { f[1], f[2], f[3], f[4] };
    const char* name = (NlModuleOf(ret) == kModExe) ? NlRouteName(kHkJob, ret) : "";
    const DWORD now = ::GetTickCount();
    NlAskRow closed;
    int haveClosed = 0;
    ::EnterCriticalSection(&g_askCs);
    NlAskRow* r = NlAskRowFor(key, now, &closed, &haveClosed);
    if (r != 0)
    {
        r->last = now; ++r->jobs;
        if (strcmp(name, "deferred-drain") == 0) ++r->jobDrain;
        else if (strcmp(name, "direct-0x5567F0") == 0) ++r->jobDirect;
        else { ++r->jobOther; if (r->otherJob == 0 && NlModuleOf(ret) != kModExe) r->otherJob = ret; }
    }
    ::LeaveCriticalSection(&g_askCs);
    if (haveClosed != 0) NlAskSummary(closed);
}
unsigned long long detour_nlAsk(void* list, void* b, void* all, void* a4)
{
    NlAskNote(b, ((unsigned char)(uintptr_t)all) != 0 ? 1 : 0, (uintptr_t)_ReturnAddress());
    return orig_nlAsk(list, b, all, a4);
}
unsigned long long detour_nlJob(void* mgr, void* hand, void* a3, void* a4)
{
    NlJobAskNote(hand, (uintptr_t)_ReturnAddress());
    return orig_nlJob(mgr, hand, a3, a4);
}

int NlHook(unsigned long long rva, void* detour, void** orig)
{
    if (rva == 0) return -2;
    return (AddHook((void*)(g_exeLo + (uintptr_t)rva), detour, orig) == SUCCESS && *orig != 0) ? 1 : -1;
}
const char* NlHookWord(int r) { return r == 1 ? "on" : (r == -2 ? "no row" : "did not take"); }

/* ---- DEV builds only: the `navtest stitchrace` lever ----
   When on, right after the engine queues a Stitch job for a piece (its maker hooked; the add loop calls it on the walking-map
   thread), the lever queues two more jobs behind it: a Partial job (type 1) for the same zone and the Stitch job's own box,
   through the engine's Partial maker, and then a second Stitch job for the same piece, through the Stitch maker's trampoline.
   All three makers append to the same job queue (jobs +0x88 head, +0x90 the last job's next field = job +0x60, +0x98 its lock -
   1.0.68 decomp_3c71c0 / decomp_3c6760); the engine's one walking-map worker takes jobs in queue order and the results are filed
   in that order (decomp_3ce2f0 / decomp_3ce030), so the queue reads Stitch, Partial, Stitch: the Partial result files the
   piece again, and the second Stitch result reaches the filer after it - the order the filer's entry check covers.
   Staged once per area id and at most kStitchTripleCap times per game life (a staged Partial can lead the engine to queue a
   new Stitch, which would otherwise stage again without end). The lever's own calls run with g_nlStitchLeverThread set to
   this thread, and the hook passes any Stitch call it sees on that thread straight through (a re-entry guard: the trampoline
   does not reach the hook, and the guard holds should the Partial maker call the hooked Stitch maker). One [NAVLIST]
   stitchrace line per staged triple, with the area id. The Stitch maker's hook is installed in DEV builds only and passes every
   call through unchanged while the lever is off.
   `navtest stitchrace loaded` (g_nlStitchRace 2): the player's form (05-findings F2324) - the forced second Stitch result must
   reach the filer AFTER the add loop has LOADED the piece the Partial result filed. Only Stitch, Partial are queued at staging;
   the second Stitch job is held (navrefile::Hold, one piece at a time) and queued at the first Stitch-maker call after the
   piece is loaded (the add loop's own calls, on the walking-map thread, no job lock held - the maker takes the queue's lock
   itself). One stitchrace line per step: staged, each filing (the 2nd = 'Partial filed'), 'piece loaded before Stitch filed'
   with the forced job queued, 'Stitch filed' (the refile step on/off, whether the piece held a map, its world slot), and 'row
   unloaded' (the piece emptied by a road other than the add loop, with the caller's name). */
#ifdef SW_DEV_BUILD
const size_t kJobsTail = 0x90, kJobNextField = 0x60, kJobZone = 0x00, kJobBox = 0x30, kJobPiece = 0x50, kJobType = 0x58;
const int kJobTypeStitch = 4;
const LONG kStitchLineCap = 200;
const int kStitchTripleCap = 20;
typedef void (*NlStitchFn)(void*, void*);
typedef void (*NlPartialFn)(void*, void*, const float*);
NlStitchFn orig_nlStitch = 0;
int g_nlStitchHook = -2;   /* NlHook's answer */
volatile LONG g_nlStitchRace = 0, g_nlStitchLines = 0, g_nlStitchTriples = 0;   /* g_nlStitchRace: 0 off, 1 on, 2 loaded */
const LONG kStitchLoaded = 2;
const size_t kMapWorldSlot = 0x1A4;   /* the map's index in the walking world, < 0 not added (dc_3ae350 add loop) */
navrefile::Hold g_nlHold = { 0, navrefile::kHoldIdle, 0 };   /* under g_nlHoldLock */
int g_nlHoldId = -1;
SRWLOCK g_nlHoldLock = SRWLOCK_INIT;
volatile LONG g_nlStitchLeverThread = 0;   /* the thread inside the lever's own maker calls, 0 none */
int g_nlStitchIds[kStitchTripleCap];       /* the area ids already staged; g_nlStitchIdCount of them, under g_nlStitchIdLock */
int g_nlStitchIdCount = 0;
SRWLOCK g_nlStitchIdLock = SRWLOCK_INIT;
/* 1 = id taken for staging now (a new id, under the cap); 0 = already staged, or the cap reached (*capped = 1) */
int NlStitchTakeId(int id, int* capped)
{
    int took = 0;
    *capped = 0;
    ::AcquireSRWLockExclusive(&g_nlStitchIdLock);
    int seen = 0;
    for (int i = 0; i < g_nlStitchIdCount; ++i) if (g_nlStitchIds[i] == id) { seen = 1; break; }
    if (seen == 0)
    {
        if (g_nlStitchIdCount >= kStitchTripleCap) *capped = 1;
        else { g_nlStitchIds[g_nlStitchIdCount++] = id; took = 1; }
    }
    ::ReleaseSRWLockExclusive(&g_nlStitchIdLock);
    return took;
}
/* the Stitch job just queued for piece, at the queue's tail: its zone and box (centre, half-size: 6 floats). Guarded; no C++
   object. 1 = found; 0 = the tail is not that job (a worker already took it) */
int NlStitchJobPod(const void* jobs, const void* piece, void** zone, float box[6], int* id)
{
    __try
    {
        const char* job = *(const char* const*)((const char*)jobs + kJobsTail) - kJobNextField;
        if (*(const void* const*)(job + kJobPiece) != piece || (*(const int*)(job + kJobType) & 7) != kJobTypeStitch) return 0;
        *zone = *(void* const*)(job + kJobZone);
        for (int i = 0; i < 6; ++i) box[i] = *(const float*)(job + kJobBox + 4 * i);
        *id = *(const int*)((const char*)piece + kPieceId);
        return *zone != 0 ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the job at the queue's tail: its type (& 7) and zone. Guarded; no C++ object. 1 = read */
int NlTailJobPod(const void* jobs, int* type, void** zone)
{
    __try
    {
        const char* job = *(const char* const*)((const char*)jobs + kJobsTail) - kJobNextField;
        *type = *(const int*)(job + kJobType) & 7;
        *zone = *(void* const*)(job + kJobZone);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *type = -1; *zone = 0; return 0; }
}
void NlStitchLine(const char* text)
{
    const LONG n = ::InterlockedIncrement(&g_nlStitchLines);
    if (n > kStitchLineCap) return;
    char line[400];
    _snprintf_s(line, sizeof(line), _TRUNCATE, "[NAVLIST] stitchrace: %s; thread %lu (line %ld of %ld)", text, (unsigned long)::GetCurrentThreadId(), (long)n, (long)kStitchLineCap);
    DebugLog(line);
}
volatile LONG g_nlStitchCapSaid = 0;
/* the piece's map and that map's world slot (map +0x1A4). Guarded; no C++ object. 1 = read */
int NlMapSlotPod(const void* piece, const void** map, int* slot)
{
    __try
    {
        *map = *(const void* const*)((const char*)piece + kPieceMap);
        *slot = *map != 0 ? *(const int*)((const char*)*map + kMapWorldSlot) : -1;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { *map = 0; *slot = -1; return 0; }
}
void NlHoldPoll(void* jobs, LONG me);
volatile LONG g_nlBoxEmptySaid = 0;   /* the 'box is empty' Partial-dropped line, at most 5 */
void* g_nlHoldJobs = 0;   /* the job queue the held piece's Stitch went to (mgr +0x290), under g_nlHoldLock */
const char* NlHoldPhaseWord(int phase)
{
    return phase == navrefile::kHoldWaitPartial ? "waiting for the Partial result" : (phase == navrefile::kHoldWaitLoad ? "waiting for the load"
         : (phase == navrefile::kHoldQueued ? "forced Stitch queued, not yet filed" : (phase == navrefile::kHoldFiled ? "forced Stitch filed" : "idle")));
}
void NlHoldFiled(void* piece)
{
    if (g_nlStitchRace != kStitchLoaded) return;
    const void* map = 0;
    int slot = -1;
    ::AcquireSRWLockExclusive(&g_nlHoldLock);
    const int other = (g_nlHold.phase == navrefile::kHoldWaitLoad && piece != g_nlHold.piece) ? 1 : 0;
    void* jobs = g_nlHoldJobs;
    const int say = navrefile::HoldOnFile(&g_nlHold, piece);
    const int id = g_nlHoldId, filings = g_nlHold.filings;
    ::ReleaseSRWLockExclusive(&g_nlHoldLock);
    /* another piece's filing: no job lock is held here (decomp_3c8b70: the filer call at :265, its locks +0xC8 / +0x110 taken
       after it), so the held Stitch may be queued now if the held piece is loaded */
    if (other != 0 && jobs != 0) NlHoldPoll(jobs, (LONG)::GetCurrentThreadId());
    if (say == navrefile::kSayNothing) return;
    NlMapSlotPod(piece, &map, &slot);
    char text[360];
    if (say == navrefile::kSayStitchFiled)
    {
        const int choice = g_nlRefileOn != 0 ? navrefile::Choice(NlRefileSwitch(), map) : navrefile::kFileAsIs;
        _snprintf_s(text, sizeof(text), _TRUNCATE,
                    "loaded hold: Stitch filed - area id=%d piece=0x%p; the piece held a map: %s (map=0x%p world slot %d); refile step %s -> %s",
                    id, piece, map != 0 ? "yes" : "no", map, slot, (g_nlRefileOn != 0 && NlRefileSwitch() != 0) ? "ON" : "OFF",
                    choice == navrefile::kEmptyFirst ? "emptied first" : (choice == navrefile::kNotedOnly ? "filed as it is (noted, NOT emptied)" : "filed as it is"));
    }
    else
        _snprintf_s(text, sizeof(text), _TRUNCATE, "loaded hold: %s - area id=%d piece=0x%p filing %d since staged; map at entry 0x%p world slot %d",
                    say == navrefile::kSayStitchOneFiled ? "the engine's Stitch result filed" : (say == navrefile::kSayPartialFiled ? "Partial filed (the forced Stitch waits for the load)" : "filed again (noted only)"),
                    id, piece, filings, map, slot);
    NlStitchLine(text);
}
void NlHoldEmptied(void* piece, void* ret)
{
    if (g_nlStitchRace != kStitchLoaded) return;
    const int addLoop = (kNlRetAddLoop != 0 && (uintptr_t)ret == g_exeLo + (uintptr_t)kNlRetAddLoop) ? 1 : 0;
    const int owner = (kNlRetEmptyOwner != 0 && (uintptr_t)ret == g_exeLo + (uintptr_t)kNlRetEmptyOwner) ? 1 : 0;   /* a result being filed onto it */
    ::AcquireSRWLockExclusive(&g_nlHoldLock);
    const int phase = g_nlHold.phase;
    const int say = navrefile::HoldOnEmpty(&g_nlHold, piece, (addLoop != 0 || owner != 0) ? 1 : 0);
    const int id = g_nlHoldId;
    ::ReleaseSRWLockExclusive(&g_nlHoldLock);
    if (say == navrefile::kSayNothing) return;
    const void* map = 0;
    int slot = -1;
    NlMapSlotPod(piece, &map, &slot);
    char who[96], text[360];
    NlCallerText(kHkEmpty, ret, who, sizeof(who));
    _snprintf_s(text, sizeof(text), _TRUNCATE, "loaded hold: %s - area id=%d piece=0x%p map=0x%p world slot %d; caller %s",
                say == navrefile::kSayUnloaded ? "row unloaded after the forced Stitch was filed; hold ended, order met"
                : (say == navrefile::kSayEndedUnmet ? (phase == navrefile::kHoldWaitPartial ? "hold ended UNMET, Partial dropped: never filed - the piece emptied for unloading first"
                                                                                                : "hold ended UNMET, the piece emptied for unloading before its forced Stitch was filed")
                   : (owner != 0 ? "the piece emptied by the pass filing step before a result is filed onto it (the Partial arriving), still held" : "the piece emptied by the add loop, still held")),
                id, piece, map, slot, who);
    if (say != navrefile::kSayEmptiedWaiting) NlStitchLine(text);
    else { char t2[420]; _snprintf_s(t2, sizeof(t2), _TRUNCATE, "%s (%s)", text, NlHoldPhaseWord(phase)); NlStitchLine(t2); }
}
/* at a Stitch-maker call on the walking-map thread: queue the held Stitch once its piece is loaded */
void NlHoldPoll(void* jobs, LONG me)
{
    ::AcquireSRWLockExclusive(&g_nlHoldLock);
    void* piece = (void*)g_nlHold.piece;
    const void* map = 0;
    int slot = -1;
    const int got = (g_nlHold.phase == navrefile::kHoldWaitLoad) ? NlMapSlotPod(piece, &map, &slot) : 0;
    const int say = navrefile::HoldPoll(&g_nlHold, (got != 0 && map != 0 && slot >= 0) ? 1 : 0);
    const int id = g_nlHoldId;
    ::ReleaseSRWLockExclusive(&g_nlHoldLock);
    if (say != navrefile::kSayQueueStitch) return;
    ::InterlockedExchange(&g_nlStitchLeverThread, me);
    orig_nlStitch(jobs, piece);   /* the trampoline: the engine's Stitch maker itself */
    void* zone2 = 0;
    float box2[6] = { 0, 0, 0, 0, 0, 0 };
    int id2 = -1;
    const int atTail = NlStitchJobPod(jobs, piece, &zone2, box2, &id2);
    ::InterlockedExchange(&g_nlStitchLeverThread, 0);
    char text[360];
    _snprintf_s(text, sizeof(text), _TRUNCATE,
                "loaded hold: piece loaded before Stitch filed - area id=%d piece=0x%p map=0x%p world slot %d; the forced Stitch job queued now (%s)",
                id, piece, map, slot, atTail != 0 ? "at the queue's tail" : "not seen at the queue's tail");
    NlStitchLine(text);
}
void detour_nlStitch(void* jobs, void* piece)
{
    orig_nlStitch(jobs, piece);
    if (g_nlStitchRace == 0 || kNlPartialRva == 0) return;
    const LONG me = (LONG)::GetCurrentThreadId();
    if (g_nlStitchLeverThread == me) return;   /* a Stitch call made from inside the lever's own calls: passed through, never staged */
    const int loadedMode = g_nlStitchRace == kStitchLoaded ? 1 : 0;
    if (loadedMode != 0)
    {
        NlHoldPoll(jobs, me);
        ::AcquireSRWLockShared(&g_nlHoldLock);
        const int busy = navrefile::HoldBusy(g_nlHold);
        ::ReleaseSRWLockShared(&g_nlHoldLock);
        if (busy != 0) return;   /* one held piece at a time */
    }
    if (g_nlStitchTriples >= kStitchTripleCap) return;
    void* zone = 0;
    float box[6] = { 0, 0, 0, 0, 0, 0 };
    int id = -1;
    char text[360];
    if (NlStitchJobPod(jobs, piece, &zone, box, &id) == 0)
    {
        _snprintf_s(text, sizeof(text), _TRUNCATE, "the Stitch job for piece 0x%p was no longer at the queue's tail; nothing staged", piece);
        NlStitchLine(text);
        return;
    }
    if (!(box[3] > 0.0f && box[4] > 0.0f && box[5] > 0.0f))   /* the engine's Partial maker queues nothing for such a box */
    {
        if (loadedMode != 0 && ::InterlockedIncrement(&g_nlBoxEmptySaid) <= 5)
        {
            _snprintf_s(text, sizeof(text), _TRUNCATE, "loaded hold: Partial dropped, not queued - area id=%d piece=0x%p: the Stitch job's box is empty (half-size %.1f,%.1f,%.1f); nothing staged",
                        id, piece, box[3], box[4], box[5]);
            NlStitchLine(text);
        }
        return;
    }
    int capped = 0;
    if (NlStitchTakeId(id, &capped) == 0)
    {
        if (capped != 0 && ::InterlockedCompareExchange(&g_nlStitchCapSaid, 1, 0) == 0)
        {
            _snprintf_s(text, sizeof(text), _TRUNCATE, "%d triples staged, the most for one game life; nothing more staged", kStitchTripleCap);
            NlStitchLine(text);
        }
        return;
    }
    ::InterlockedExchange(&g_nlStitchLeverThread, me);
    ((NlPartialFn)(g_exeLo + (uintptr_t)kNlPartialRva))(jobs, zone, box);
    if (loadedMode != 0)
    {
        ::InterlockedExchange(&g_nlStitchLeverThread, 0);
        int ptype = -1;
        void* pzone = 0;
        const int pseen = NlTailJobPod(jobs, &ptype, &pzone);
        if (pseen == 0 || ptype != 1 || pzone != zone)
            _snprintf_s(text, sizeof(text), _TRUNCATE, "loaded hold: Partial queued? not seen - area id=%d: no Partial job for zone 0x%p at the queue's tail after the Partial maker (%s type %d zone 0x%p) - a worker may have taken it, or the maker queued nothing; held anyway",
                        id, zone, pseen != 0 ? "tail" : "tail unreadable,", ptype, pzone);
        else _snprintf_s(text, sizeof(text), _TRUNCATE, "loaded hold: Partial queued - area id=%d zone 0x%p, a type-1 job at the queue's tail", id, zone);
        NlStitchLine(text);
        ::AcquireSRWLockExclusive(&g_nlHoldLock);
        navrefile::HoldStart(&g_nlHold, piece);
        g_nlHoldId = id;
        g_nlHoldJobs = jobs;
        ::ReleaseSRWLockExclusive(&g_nlHoldLock);
        const LONG holds = ::InterlockedIncrement(&g_nlStitchTriples);
        _snprintf_s(text, sizeof(text), _TRUNCATE,
                    "loaded hold %ld of %d staged for area id=%d - Stitch, Partial queued for piece=0x%p (zone 0x%p, box centre %.1f,%.1f,%.1f half-size %.1f,%.1f,%.1f); the second Stitch held until the piece is loaded after the Partial result is filed",
                    (long)holds, kStitchTripleCap, id, piece, zone, box[0], box[1], box[2], box[3], box[4], box[5]);
        NlStitchLine(text);
        return;
    }
    orig_nlStitch(jobs, piece);   /* the trampoline: the engine's Stitch maker itself, not this hook */
    void* zone2 = 0;
    float box2[6] = { 0, 0, 0, 0, 0, 0 };
    int id2 = -1;
    const int secondAtTail = NlStitchJobPod(jobs, piece, &zone2, box2, &id2);
    ::InterlockedExchange(&g_nlStitchLeverThread, 0);
    const LONG triples = ::InterlockedIncrement(&g_nlStitchTriples);
    _snprintf_s(text, sizeof(text), _TRUNCATE,
                "triple %ld of %d staged for area id=%d - Stitch, Partial, Stitch queued for piece=0x%p (zone 0x%p, box centre %.1f,%.1f,%.1f half-size %.1f,%.1f,%.1f); the second Stitch job %s",
                (long)triples, kStitchTripleCap, id, piece, zone, box[0], box[1], box[2], box[3], box[4], box[5],
                secondAtTail != 0 ? "is at the queue's tail" : "was not seen at the queue's tail (a worker may have taken it already)");
    NlStitchLine(text);
}
#endif


}   /* namespace */

void InstallNavList()
{
    static int s_done = 0;
    if (s_done != 0) return;
    s_done = 1;
    g_exeLo = (uintptr_t)::GetModuleHandleA(0);
    if (NlImageSpanPod(g_exeLo, &g_exeHi) == 0) g_exeHi = g_exeLo;
    HMODULE self = 0;
    if (::GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&InstallNavList, &self) != 0 && self != 0)
    {
        g_modLo = (uintptr_t)self;
        if (NlImageSpanPod(g_modLo, &g_modHi) == 0) g_modHi = g_modLo;
    }
    ::InitializeCriticalSection(&g_askCs);
    ::InterlockedExchange(&g_askCsInit, 1);
    /* the route names, proven on this executable before any hook changes an entry */
    int named = 0;
    for (int i = 0; i < kRoutes; ++i)
    {
        NlRoute& r = g_routes[i];
        const unsigned long long fn = NlHookedRva(r.hook);
        if (*r.row == 0 || fn == 0) continue;
        const uintptr_t cand = g_exeLo + (uintptr_t)*r.row;
        if (NlCallLeadsToPod(cand, g_exeLo + (uintptr_t)fn) != 0) { r.now = cand; ++named; }
    }
    const int hEmpty = NlHook(kNlEmptyRva, (void*)&detour_nlEmpty, (void**)&orig_nlEmpty);
    g_nlRefileOn = (kNlEmptyRva != 0) ? 1 : 0;   /* before the filer's hook: the check needs the emptier's row only */
    const int hFile = NlHook(kNlFileRva, (void*)&detour_nlFile, (void**)&orig_nlFile);
    g_nlFileHook = hFile;
    const int hRmb = NlHook(kNlRmbRva, (void*)&detour_nlRmb, (void**)&orig_nlRmb);
    const int hUnload = NlHook(kNlUnloadRva, (void*)&detour_nlUnload, (void**)&orig_nlUnload);
    const int hJob = NlHook(kNlJobRva, (void*)&detour_nlJob, (void**)&orig_nlJob);
    const int hAsk = NlHook(kNlAskRva, (void*)&detour_nlAsk, (void**)&orig_nlAsk);
    g_askHookOn = (hAsk == 1) ? 1 : 0;
#ifdef SW_DEV_BUILD
    if (kNlPartialRva != 0) g_nlStitchHook = NlHook(kNlStitchRva, (void*)&detour_nlStitch, (void**)&orig_nlStitch);   /* the lever's; passes through while off */
#endif
    char line[500];
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] walking-map hooks: emptier %s, filer %s (its entry check - a piece that still has a map is emptied first: %s), remove-building job %s, unload-area job %s, interior job maker %s, deferred interior ask %s; %d of %d caller names proven on this executable",
                NlHookWord(hEmpty), NlHookWord(hFile), (hFile == 1 && g_nlRefileOn != 0) ? "on" : "off", NlHookWord(hRmb), NlHookWord(hUnload), NlHookWord(hJob),
                NlHookWord(hAsk), named, kRoutes);
    DebugLog(line);
}


void NavListTick()
{
    if (g_askCsInit == 0) return;
    const DWORD now = ::GetTickCount();
    for (int guard = 0; guard < kAskRows; ++guard)
    {
        NlAskRow closed;
        int have = 0;
        ::EnterCriticalSection(&g_askCs);
        for (int i = 0; i < kAskRows; ++i)
            if (g_ask[i].used != 0 && now - g_ask[i].start >= kAskWindowMs) { closed = g_ask[i]; memset(&g_ask[i], 0, sizeof(g_ask[i])); have = 1; break; }
        ::LeaveCriticalSection(&g_askCs);
        if (have == 0) return;
        NlAskSummary(closed);
    }
}

int NavListModAsksInWindow(void* b)
{
    if (g_askHookOn == 0 || g_askCsInit == 0 || b == 0) return -1;
    int n = 0;
    const DWORD now = ::GetTickCount();
    ::EnterCriticalSection(&g_askCs);
    for (int i = 0; i < kAskRows; ++i)
        if (g_ask[i].used != 0 && g_ask[i].b == b && now - g_ask[i].start < kAskWindowMs) { n = g_ask[i].ask[kModMod]; break; }
    ::LeaveCriticalSection(&g_askCs);
    return n;
}

#ifdef SW_DEV_BUILD
void NavTestStitchRace(const char* arg, char* out, size_t cap)
{
    const int on = (arg != 0 && strcmp(arg, "on") == 0) ? 1 : ((arg != 0 && strcmp(arg, "loaded") == 0) ? (int)kStitchLoaded : 0);
    if (arg == 0 || (on == 0 && strcmp(arg, "off") != 0)) { _snprintf_s(out, cap, _TRUNCATE, "error navtest stitchrace <on|off|loaded>"); return; }
    if (on != 0 && (g_nlStitchHook != 1 || kNlPartialRva == 0))
    {
        _snprintf_s(out, cap, _TRUNCATE, "error navtest stitchrace: %s", kNlPartialRva == 0 ? "no row NavPartialJobMake" : (g_nlStitchHook == -2 ? "no row NavStitchJobMake" : "the Stitch maker's hook did not take"));
        return;
    }
    ::InterlockedExchange(&g_nlStitchRace, on);
    ::AcquireSRWLockExclusive(&g_nlHoldLock);   /* a new mode drops any held piece (never touched again) */
    navrefile::HoldClear(&g_nlHold);
    g_nlHoldId = -1;
    g_nlHoldJobs = 0;
    ::ReleaseSRWLockExclusive(&g_nlHoldLock);
    _snprintf_s(out, cap, _TRUNCATE, "ok navtest stitchrace %s (triples staged so far %ld of %d; the filer's entry check %s)", on == (int)kStitchLoaded ? "loaded" : (on != 0 ? "on" : "off"), (long)g_nlStitchTriples, kStitchTripleCap,
                g_nlRefileOn != 0 ? "on" : "off");
    char line[300];
    _snprintf_s(line, sizeof(line), _TRUNCATE, "[NAVLIST] stitchrace lever %s", out + 3);
    DebugLog(line);
}
void NavTestRefile(const char* arg, char* out, size_t cap)
{
    const int on = (arg != 0 && strcmp(arg, "on") == 0) ? 1 : 0;
    if (arg == 0 || (on == 0 && strcmp(arg, "off") != 0)) { _snprintf_s(out, cap, _TRUNCATE, "error navtest refile <off|on>"); return; }
    if (g_nlRefileOn == 0 || g_nlFileHook != 1)
    {
        _snprintf_s(out, cap, _TRUNCATE, "error navtest refile: the filer's entry check is not running here (%s)", g_nlRefileOn == 0 ? "no row NavPieceEmpty" : "the filer's hook did not take");
        return;
    }
    ::InterlockedExchange(&g_nlRefileSwitch, on);
    _snprintf_s(out, cap, _TRUNCATE, "ok navtest refile %s (the filer's empty-first step %s; %ld pieces noted not emptied so far, %ld emptied first so far)",
                on != 0 ? "on" : "off", on != 0 ? "ON - a piece filed still holding a map is emptied first" : "OFF - a piece filed still holding a map is noted, NOT emptied",
                (long)g_nlRefileNoted, (long)g_nlRefiles);
    char line[300];
    _snprintf_s(line, sizeof(line), _TRUNCATE, "[NAVLIST] refile switch %s", out + 3);
    DebugLog(line);
}
#endif

}   /* namespace coop */

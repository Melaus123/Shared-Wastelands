/* navlist.cpp - T-1480 (owner 1892 c): FINAL-FORM RELEASE LOG LINES, tagged [NAVLIST]. NOT A PROBE AND NO BEHAVIOUR CHANGE:
   every detour calls the engine's own function with the registers it was given and returns its answer; the lines only read.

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

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlNavlistL216;   /* [NAVLIST] piece emptied while */
static swlogbudget::Gate s_rlNavlistL238;   /* [NAVLIST] piece filed while */
static swlogbudget::Gate s_rlNavlistL276;   /* [NAVLIST] */
static swlogbudget::Gate s_rlNavlistL384;   /* [NAVLIST] asks building */
static swlogbudget::Gate s_rlP343EmptyLines;   /* [NAVLIST] P343 emptier */
static swlogbudget::Gate s_rlP343FileLines;   /* [NAVLIST] P343 filer */
static swlogbudget::Gate s_rlP343JobLines;   /* [NAVLIST] P343 interior job */

#pragma intrinsic(_ReturnAddress)

namespace coop {
namespace {

unsigned long long kNlEmptyRva = 0;   static AddrReg kNlEmptyRva_reg("NavPieceEmpty", &kNlEmptyRva);          /* Steam_1.0.65 0x3AB8A0, 1.0.68 0x3AB9E0: void (NavMeshManager*, piece*) - empties +0x28 */
unsigned long long kNlFileRva = 0;    static AddrReg kNlFileRva_reg("NavResultFile", &kNlFileRva);            /* Steam_1.0.65 0x3ACD20, 1.0.68 0x3ACE60: (NavMeshManager*, piece*) - files a finished piece */
unsigned long long kNlRmbRva = 0;     static AddrReg kNlRmbRva_reg("NavJobRemoveBuilding", &kNlRmbRva);       /* Steam_1.0.65 0x3AD600, 1.0.68 0x3AD740: (NavMeshManager*, hand*) - job type 2 */
unsigned long long kNlUnloadRva = 0;  static AddrReg kNlUnloadRva_reg("NavJobUnloadArea", &kNlUnloadRva);     /* Steam_1.0.65 0x3AD1C0, 1.0.68 0x3AD300: (NavMeshManager*, area*) - job type 1 */
unsigned long long kNlJobRva = 0;     static AddrReg kNlJobRva_reg("NavInteriorJobMake", &kNlJobRva);         /* Steam_1.0.65 0x3ABDE0, 1.0.68 0x3ABF20: (NavMeshManager*, hand*) - an interior job */
unsigned long long kNlAskRva = 0;     static AddrReg kNlAskRva_reg("WalkMapDeferInterior", &kNlAskRva);       /* Steam_1.0.65 0x4D2340, 1.0.68 0x4D2DD0: (list, building*, char all) - also build.cpp's binding */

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

/* PROBE-START: P343 (forward declarations - the probe's block is after NlHookWord) */
void P343EmptyNote(void* mgr, void* piece, void* ret);
void P343FileNote(void* mgr, void* piece, void* ret);
void P343JobNote(void* hand, uintptr_t ret);
int P343LoadingPod(const void* b, int* loading);
/* PROBE-END: P343 */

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
    P343EmptyNote(mgr, piece, _ReturnAddress());   /* PROBE P343 */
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
unsigned long long detour_nlFile(void* mgr, void* piece, void* a3, void* a4)
{
    NlFileNote(mgr, piece, _ReturnAddress());
    P343FileNote(mgr, piece, _ReturnAddress());   /* PROBE P343 */
    return orig_nlFile(mgr, piece, a3, a4);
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
    int lastMod, lastLoading, lastLoadingOk;   /* PROBE P343: the last ask's module (kMod*) and the building's partsLoading then */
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
    int loading = 0;   /* PROBE P343 */
    const int loadingOk = P343LoadingPod(b, &loading);   /* PROBE P343 */
    const DWORD now = ::GetTickCount();
    NlAskRow closed;
    int haveClosed = 0;
    ::EnterCriticalSection(&g_askCs);
    NlAskRow* r = NlAskRowFor(key, now, &closed, &haveClosed);
    if (r != 0)
    {
        r->lastMod = mod; r->lastLoading = loading; r->lastLoadingOk = loadingOk;   /* PROBE P343 */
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
    P343JobNote(hand, (uintptr_t)_ReturnAddress());   /* PROBE P343 */
    return orig_nlJob(mgr, hand, a3, a4);
}

int NlHook(unsigned long long rva, void* detour, void** orig)
{
    if (rva == 0) return -2;
    return (AddHook((void*)(g_exeLo + (uintptr_t)rva), detour, orig) == SUCCESS && *orig != 0) ? 1 : -1;
}
const char* NlHookWord(int r) { return r == 1 ? "on" : (r == -2 ? "no row" : "did not take"); }

/* ===== PROBE-START: P343 (T-1480, F2065) - LOG ONLY, reads only, no engine write, every build form =====
   QUESTION: does the engine's filer 0x3ACE60 (1.0.68) file the house's shared walking-map piece while that SAME OBJECT is
   still on the waiting list (two results for one house filed in one pass) - it would then free the listed piece and list it
   again, and the add loop's read at 0x3AE88B would be the crash? Lines tagged "[NAVLIST] P343":
   pass   the pass's filing step (row NavPassFileStep, 1.0.65 0x3C8B70 / 1.0.68 0x3C8CB0; its only caller is the pass 0x3AE490,
          row NavPassRetPass) is hooked: a pass number; its finished-job list (+0xB8, next at job +0x60, Read 0x3C9543..0x3C9551)
          is read BEFORE the engine files it (type +0x58 & 7, result +0x50 and its id +0x3C, the house key the step looks the
          piece up by: type 3 [job +0x18], types 0-2 [job] + 0x18, type 4 none); after it, one line per pass that filed a
          result: each piece filed, how many times, its ids; 80 lines (a pass with a piece filed twice or a same-id hit: 120).
   filer  every filing: is THE SAME OBJECT on the list, or another object with its id; the job(s) of that id from the pass's
          list (type, house key); the pass. A line only for a hit; 100 lines.
   emptier 0x3AB9E0 on a listed piece: the caller (route names as above) and the pass; 60 lines.
   job    every interior job made (0x3ABF20): its caller, the house's asks in its 5 s window by module (this mod / the game /
          another), the last asker and the house's partsLoading (+0x230) read at that ask; 60 lines.
   Then counts only, in a 10 s summary line (NavListTick, MAIN THREAD) whenever a count other than the pass count moved.
   crash  crashwatch.cpp P343CrashNote: the add loop's map read (found by its own bytes) - rbx, its +0x3C / +0x28, the list.
   THREADS: pass / filer / emptier run on the walking-map thread; the pass's tables are touched only by the thread holding
   g_p343Busy; counters are interlocked; DebugLog is thread-safe. Every engine read is in a __try helper with no C++ object.
   REMOVAL: when T-1480's cause is proven or excluded - this block, the forward-declaration block, every line commented
   'PROBE P343' here and in crashwatch.cpp, navlist.h's P343 block, and the rows NavPassFileStep / NavPassRetPass. */
unsigned long long kP343PassRva = 0;  static AddrReg kP343PassRva_reg("NavPassFileStep", &kP343PassRva);   /* Steam_1.0.65 0x3C8B70, 1.0.68 0x3C8CB0: void (step*) - files the pass's finished jobs */
unsigned long long kP343RetPass = 0;  static AddrReg kP343RetPass_reg("NavPassRetPass", &kP343RetPass);    /* 1.0.65 0x3AE45B / 1.0.68 0x3AE59B: the pass 0x3AE490's call to it */

const size_t kP343StepJobs = 0xB8, kP343JobNext = 0x60, kP343JobType = 0x58, kP343JobResult = 0x50, kP343JobKey3 = 0x18, kP343HolderKey = 0x18;
const size_t kP343BldPartsLoading = 0x230;   /* build.cpp kBPartsLoading: an int, the building's model parts still loading */
const int kP343Jobs = 64, kP343Pieces = 48, kP343Freed = 16;   /* kP343Freed: a power of two (a ring) */
const LONG kP343PassCap = 80, kP343PassHitCap = 120,   /* one pass-line count: a pass without a hit logs while it is under 80, a pass with one while under 120 */
           kP343FileCap = 100, kP343EmptyCap = 60, kP343JobCap = 60;
const DWORD kP343SummaryMs = 10000;

Nl4Fn orig_p343Pass = 0;
uintptr_t g_p343PassRetNow = 0;   /* the pass's return address, proven at install; 0 = not proven */
int g_p343Installed = 0, g_p343PassHook = 0;
volatile LONG g_p343Pass = 0, g_p343Busy = 0, g_p343Tid = 0, g_p343Overlap = 0, g_p343NotFromPass = 0;
volatile LONG g_p343PassLines = 0, g_p343FileLines = 0, g_p343EmptyLines = 0, g_p343JobLines = 0;
volatile LONG g_p343Files = 0, g_p343FilesInPass = 0, g_p343SameObj = 0, g_p343OtherSameId = 0, g_p343PassesFiled = 0, g_p343PassesHit = 0;
volatile LONG g_p343EmptyListed = 0, g_p343EmptyListedInPass = 0, g_p343JobsMade = 0, g_p343JobsMod = 0, g_p343JobsGame = 0, g_p343JobsNoAsk = 0;
LONG g_p343SumSeen = -1;   /* MAIN THREAD */
DWORD g_p343SumAt = 0;
LONG g_p343SumDue = 0;   /* MAIN THREAD: summaries due (a count moved); the first 60 are written, then every 6th up to 120 in all -
                            after that only a summary whose HIT counts moved (release review 2026-11-28, MED 1: no end before) */
LONG g_p343SumWritten = 0, g_p343SumHits = -1;   /* MAIN THREAD: summaries written; the hit counts at the last one */
const LONG kP343SumFirst = 60, kP343SumEvery = 6, kP343SumMax = 120;

/* the pass's own tables: ONLY the walking-map thread holding g_p343Busy */
struct P343Job { const void* job; int type; int resultId; int key[5]; int keyOk; };
P343Job g_p343Job[kP343Jobs];
int g_p343JobN = 0, g_p343JobMore = 0;
struct P343Piece { const void* piece; int firstId, lastId, times, sameObj, otherSameId; };
P343Piece g_p343Piece[kP343Pieces];
int g_p343PieceN = 0, g_p343PieceLost = 0, g_p343PassFiles = 0;
LONG g_p343CurPass = 0;
/* pieces filed while the same object was listed (the crash note looks the crashed piece up here): any thread writes, interlocked slot */
struct P343FreedRow { const void* volatile piece; volatile LONG pass; };
P343FreedRow g_p343FreedRing[kP343Freed];
volatile LONG g_p343FreedAt = 0;

int P343InPass() { return (g_p343Busy != 0 && g_p343Tid == (LONG)::GetCurrentThreadId()) ? 1 : 0; }
int P343LoadingPod(const void* b, int* loading)   /* Guarded */
{
    __try { *loading = *(const int*)((const char*)b + kP343BldPartsLoading); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { *loading = 0; return 0; }
}
void P343JobFieldsPod(P343Job* j)   /* Guarded; fields left at -1 / 0 when a read faults */
{
    __try
    {
        const char* job = (const char*)j->job;
        j->type = *(const int*)(job + kP343JobType) & 7;
        const char* res = *(const char* const*)(job + kP343JobResult);
        if (res != 0) j->resultId = *(const int*)(res + kPieceId);
        const char* key = 0;
        if (j->type == 3) key = *(const char* const*)(job + kP343JobKey3);
        else if (j->type != 4) { const char* holder = *(const char* const*)job; if (holder != 0) key = holder + kP343HolderKey; }
        if (key != 0) { for (int i = 0; i < 5; ++i) j->key[i] = *(const int*)(key + 8 + 4 * i); j->keyOk = 1; }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}
void P343SnapPod(const void* step)   /* the step's finished jobs, before the engine files them. Guarded; no C++ object */
{
    g_p343JobN = 0; g_p343JobMore = 0;
    __try
    {
        const char* job = *(const char* const*)((const char*)step + kP343StepJobs);
        while (job != 0 && g_p343JobN < kP343Jobs)
        {
            P343Job* j = &g_p343Job[g_p343JobN];
            j->job = job; j->type = -1; j->resultId = -1; j->keyOk = 0;
            for (int i = 0; i < 5; ++i) j->key[i] = 0;
            ++g_p343JobN;
            job = *(const char* const*)(job + kP343JobNext);
        }
        g_p343JobMore = (job != 0) ? 1 : 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_p343JobMore = -1; }
    for (int k = 0; k < g_p343JobN; ++k) P343JobFieldsPod(&g_p343Job[k]);
}
/* the pass's jobs whose result carries this id, as text (at most 3 shown) */
void P343JobsOfId(int id, char* out, size_t cap)
{
    out[0] = 0;
    size_t at = 0;
    int n = 0;
    for (int k = 0; k < g_p343JobN; ++k)
    {
        const P343Job& j = g_p343Job[k];
        if (j.resultId != id) continue;
        ++n;
        if (n > 3 || at + 1 >= cap) continue;
        const int w = j.keyOk != 0
            ? _snprintf_s(out + at, cap - at, _TRUNCATE, "%sjob type %d house key %d.%d.%d.%d.%d", at == 0 ? "" : ", ", j.type, j.key[0], j.key[1], j.key[2], j.key[3], j.key[4])
            : _snprintf_s(out + at, cap - at, _TRUNCATE, "%sjob type %d (no house key)", at == 0 ? "" : ", ", j.type);
        if (w < 0) break;
        at += (size_t)w;
    }
    if (n == 0) _snprintf_s(out, cap, _TRUNCATE, "no job with this id in the pass's list (%d jobs read%s)", g_p343JobN, g_p343JobMore > 0 ? ", more not read" : "");
    else if (n > 3 && at + 1 < cap) _snprintf_s(out + at, cap - at, _TRUNCATE, " (%d jobs with this id)", n);
}

/* ---- the pass ---- */
int P343PassBegin(void* step, uintptr_t ret)
{
    const LONG n = ::InterlockedIncrement(&g_p343Pass);
    if (g_p343PassRetNow != 0 && ret != g_p343PassRetNow) ::InterlockedIncrement(&g_p343NotFromPass);
    if (::InterlockedCompareExchange(&g_p343Busy, 1, 0) != 0) { ::InterlockedIncrement(&g_p343Overlap); return 0; }
    g_p343CurPass = n; g_p343PieceN = 0; g_p343PieceLost = 0; g_p343PassFiles = 0;
    P343SnapPod(step);
    ::InterlockedExchange(&g_p343Tid, (LONG)::GetCurrentThreadId());
    return 1;
}
void P343PassEnd()
{
    ::InterlockedExchange(&g_p343Tid, 0);
    int hit = 0;
    for (int k = 0; k < g_p343PieceN; ++k)
        if (g_p343Piece[k].times >= 2 || g_p343Piece[k].sameObj != 0 || g_p343Piece[k].otherSameId != 0) hit = 1;
    if (g_p343PassFiles > 0) ::InterlockedIncrement(&g_p343PassesFiled);
    if (hit != 0) ::InterlockedIncrement(&g_p343PassesHit);
    const LONG cap = hit != 0 ? kP343PassHitCap : kP343PassCap;
    if (g_p343PassFiles > 0 && g_p343PassLines < cap)
    {
        const LONG n = ::InterlockedIncrement(&g_p343PassLines);
        if (n <= cap)
        {
            char list[640], line[1000];
            list[0] = 0;
            size_t at = 0;
            for (int k = 0; k < g_p343PieceN && at + 1 < sizeof(list); ++k)
            {
                const P343Piece& p = g_p343Piece[k];
                const int w = _snprintf_s(list + at, sizeof(list) - at, _TRUNCATE, "%s0x%p id=%d x%d%s%s%s", k == 0 ? "" : "; ", p.piece, p.firstId, p.times,
                                          p.lastId != p.firstId ? " (its id changed between filings)" : "", p.sameObj != 0 ? " SAME OBJECT WAS LISTED" : "",
                                          p.otherSameId != 0 ? " another listed piece had its id" : "");
                if (w < 0) break;
                at += (size_t)w;
            }
            int types[5] = { 0, 0, 0, 0, 0 };
            for (int k = 0; k < g_p343JobN; ++k) if (g_p343Job[k].type >= 0 && g_p343Job[k].type < 5) ++types[g_p343Job[k].type];
            _snprintf_s(line, sizeof(line), _TRUNCATE,
                        "[NAVLIST] P343 pass %ld filed %d results into %d pieces%s: %s%s; the pass's job list held %d%s (type 0:%d 1:%d 2:%d 3:%d 4:%d); thread %lu (line %ld of %ld%s)",
                        (long)g_p343CurPass, g_p343PassFiles, g_p343PieceN, hit != 0 ? " - A PIECE FILED TWICE OR A LISTED ID MET" : "", list,
                        g_p343PieceLost > 0 ? " (more pieces not tracked)" : "", g_p343JobN, g_p343JobMore > 0 ? "+" : (g_p343JobMore < 0 ? " (read faulted)" : ""),
                        types[0], types[1], types[2], types[3], types[4], (unsigned long)::GetCurrentThreadId(), (long)n, (long)cap,
                        n != cap ? "" : (hit != 0 ? ", line cap reached - counted only from here" : ", the cap for passes without a hit reached - only passes with a hit logged from here, to line 120"));
            DebugLog(line);
        }
    }
    ::InterlockedExchange(&g_p343Busy, 0);
}
void P343PassDrop()   /* the filing step unwound (an exception left it): free the pass's tables, no line */
{
    ::InterlockedExchange(&g_p343Tid, 0);
    ::InterlockedExchange(&g_p343Busy, 0);
}
/* no C++ object in this function (the __try / __finally rule): an unwinding filing step cannot leave g_p343Busy held */
unsigned long long detour_p343Pass(void* step, void* a2, void* a3, void* a4)
{
    const int mine = P343PassBegin(step, (uintptr_t)_ReturnAddress());
    unsigned long long r = 0;
    __try { r = orig_p343Pass(step, a2, a3, a4); }
    __finally { if (mine != 0 && AbnormalTermination()) P343PassDrop(); }
    if (mine != 0) P343PassEnd();
    return r;
}

/* ---- the filer (inside detour_nlFile) ---- */
void P343FileNote(void* mgr, void* piece, void* ret)
{
    NlListLook L;
    if (NlListLookPod(mgr, piece, &L) == 0) return;
    ::InterlockedIncrement(&g_p343Files);
    const int inPass = P343InPass();
    const int same = (L.slot >= 0) ? 1 : 0, other = (L.sameId != 0) ? 1 : 0;
    const LONG pass = inPass != 0 ? g_p343CurPass : g_p343Pass;
    if (inPass != 0)
    {
        ::InterlockedIncrement(&g_p343FilesInPass);
        ++g_p343PassFiles;
        P343Piece* p = 0;
        for (int k = 0; k < g_p343PieceN; ++k) if (g_p343Piece[k].piece == piece) { p = &g_p343Piece[k]; break; }
        if (p == 0 && g_p343PieceN < kP343Pieces)
        {
            p = &g_p343Piece[g_p343PieceN++];
            p->piece = piece; p->firstId = L.id; p->times = 0; p->sameObj = 0; p->otherSameId = 0;
        }
        if (p != 0) { p->lastId = L.id; ++p->times; p->sameObj |= same; p->otherSameId |= other; }
        else ++g_p343PieceLost;
    }
    if (same != 0)
    {
        ::InterlockedIncrement(&g_p343SameObj);
        const LONG k = (::InterlockedIncrement(&g_p343FreedAt) - 1) & (kP343Freed - 1);
        g_p343FreedRing[k].pass = pass;
        g_p343FreedRing[k].piece = piece;
    }
    if (other != 0) ::InterlockedIncrement(&g_p343OtherSameId);
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((same == 0 && other == 0) || (sw_qd = QuietLogDecide(&s_rlP343FileLines, "[NAVLIST] P343 filer", 0, 0)) == kLogGateDrop) return;
    const LONG n = ::InterlockedIncrement(&g_p343FileLines);
    char who[96], how[120], jobs[300], line[900];
    NlCallerText(kHkFile, ret, who, sizeof(who));
    if (same != 0) _snprintf_s(how, sizeof(how), _TRUNCATE, "THE SAME OBJECT is on the list at slot %d%s", L.slot, other != 0 ? " (and another object with its id)" : "");
    else _snprintf_s(how, sizeof(how), _TRUNCATE, "another object 0x%p with its id is on the list at slot %d", L.sameId, L.sameIdSlot);
    if (inPass != 0) P343JobsOfId(L.id, jobs, sizeof(jobs));
    else _snprintf_s(jobs, sizeof(jobs), _TRUNCATE, "not inside the pass's filing step");
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] P343 filer: piece=0x%p id=%d map=0x%p - %s, %u listed; pass %ld; %s; caller %s; thread %lu (line %ld of %ld%s)",
                piece, L.id, L.map, how, L.count, (long)pass, jobs, who, (unsigned long)::GetCurrentThreadId(), (long)n, (long)kP343FileCap,
                "");
    RateLogOut(sw_qd, line);
}

/* ---- the emptier (inside detour_nlEmpty) ---- */
void P343EmptyNote(void* mgr, void* piece, void* ret)
{
    NlListLook L;
    if (NlListLookPod(mgr, piece, &L) == 0 || L.slot < 0) return;
    ::InterlockedIncrement(&g_p343EmptyListed);
    const int inPass = P343InPass();
    if (inPass != 0) ::InterlockedIncrement(&g_p343EmptyListedInPass);
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlP343EmptyLines, "[NAVLIST] P343 emptier", 0, 0)) == kLogGateDrop) return;
    const LONG n = ::InterlockedIncrement(&g_p343EmptyLines);
    char who[96], line[500];
    NlCallerText(kHkEmpty, ret, who, sizeof(who));
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] P343 emptier: piece=0x%p id=%d map=0x%p is on the list at slot %d of %u; caller %s; pass %ld (%s); thread %lu (line %ld of %ld%s)",
                piece, L.id, L.map, L.slot, L.count, who, (long)(inPass != 0 ? g_p343CurPass : g_p343Pass), inPass != 0 ? "inside its filing step" : "outside the filing step",
                (unsigned long)::GetCurrentThreadId(), (long)n, (long)kP343EmptyCap, "");
    RateLogOut(sw_qd, line);
}

/* ---- the interior job maker (inside detour_nlJob, after NlJobAskNote) ---- */
const char* P343ModWord(int m) { return m == kModMod ? "this mod" : (m == kModExe ? "the game" : (m == kModOther ? "another module" : "no ask seen")); }
void P343JobNote(void* hand, uintptr_t ret)
{
    int f[5];
    if (NlHandPod(hand, f) == 0 || f[0] != 0) return;   /* 0x3ABDE0 / 0x3ABF20 makes no job for it */
    ::InterlockedIncrement(&g_p343JobsMade);
    const int key[4] = { f[1], f[2], f[3], f[4] };
    int found = 0, byMod = 0, byGame = 0, byOther = 0, lastMod = -1, loading = 0, loadingOk = 0;
    if (g_askCsInit != 0)
    {
        ::EnterCriticalSection(&g_askCs);
        for (int i = 0; i < kAskRows; ++i)
        {
            const NlAskRow& r = g_ask[i];
            if (r.used == 0 || memcmp(r.key, key, sizeof(r.key)) != 0) continue;
            found = 1; byMod = r.ask[kModMod]; byGame = r.ask[kModExe]; byOther = r.ask[kModOther];
            if (r.asks > 0) { lastMod = r.lastMod; loading = r.lastLoading; loadingOk = r.lastLoadingOk; }
            break;
        }
        ::LeaveCriticalSection(&g_askCs);
    }
    if (byMod > 0) ::InterlockedIncrement(&g_p343JobsMod);
    else if (byGame > 0 || byOther > 0) ::InterlockedIncrement(&g_p343JobsGame);
    else ::InterlockedIncrement(&g_p343JobsNoAsk);
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlP343JobLines, "[NAVLIST] P343 interior job", 0, 0)) == kLogGateDrop) return;
    const LONG n = ::InterlockedIncrement(&g_p343JobLines);
    char who[96], ld[48], line[600];
    if (NlModuleOf(ret) == kModExe) _snprintf_s(who, sizeof(who), _TRUNCATE, "%s exe+0x%llX", NlRouteName(kHkJob, ret), (unsigned long long)(ret - g_exeLo));
    else NlModuleName(ret, who, sizeof(who));
    if (lastMod < 0) _snprintf_s(ld, sizeof(ld), _TRUNCATE, "not known");
    else if (loadingOk != 0) _snprintf_s(ld, sizeof(ld), _TRUNCATE, "%d", loading);
    else _snprintf_s(ld, sizeof(ld), _TRUNCATE, "unreadable");
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] P343 interior job: house key=%d.%d.%d.%d made from %s; the house's asks in its 5 s window: this mod %d, the game %d, other %d%s; last ask from %s, partsLoading at that ask %s; pass now %ld; thread %lu (line %ld of %ld%s)",
                key[0], key[1], key[2], key[3], who, byMod, byGame, byOther, found != 0 ? "" : " (no ask row)", P343ModWord(lastMod), ld,
                (long)g_p343Pass, (unsigned long)::GetCurrentThreadId(), (long)n, (long)kP343JobCap, "");
    RateLogOut(sw_qd, line);
}

/* ---- the summary (NavListTick, MAIN THREAD) and the install ---- */
void P343Summary()
{
    if (g_p343Installed == 0) return;
    const DWORD now = ::GetTickCount();
    if (g_p343SumAt != 0 && now - g_p343SumAt < kP343SummaryMs) return;
    g_p343SumAt = now;
    const LONG seen = g_p343Files + g_p343EmptyListed + g_p343JobsMade + g_p343Overlap + g_p343NotFromPass;   /* the pass count alone moving writes no line */
    if (seen == g_p343SumSeen) return;
    g_p343SumSeen = seen;
    const LONG due = ++g_p343SumDue;   /* the counts are running totals: a skipped summary loses nothing the next one does not show */
    if (due > kP343SumFirst && (due - kP343SumFirst) % kP343SumEvery != 0) return;
    const LONG hits = g_p343SameObj + g_p343OtherSameId + g_p343EmptyListed + g_p343PassesHit;   /* the counts the question turns on */
    if (g_p343SumWritten >= kP343SumMax && hits == g_p343SumHits) return;
    ++g_p343SumWritten;
    g_p343SumHits = hits;
    /* a detail-line count can pass its cap by a racing thread's increment (that line is not written): shown capped */
    const LONG passL = g_p343PassLines < kP343PassHitCap ? g_p343PassLines : kP343PassHitCap, fileL = g_p343FileLines < kP343FileCap ? g_p343FileLines : kP343FileCap;
    const LONG emptyL = g_p343EmptyLines < kP343EmptyCap ? g_p343EmptyLines : kP343EmptyCap, jobL = g_p343JobLines < kP343JobCap ? g_p343JobLines : kP343JobCap;
    char line[1000];
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] P343 summary: passes %ld (filing step entered from elsewhere %ld, overlapping %ld); passes that filed %ld, with a piece filed twice or a listed id met %ld;"
                " results filed %ld (%ld inside a pass) - while THE SAME OBJECT was listed %ld, while another listed object had the id %ld; emptied while listed %ld (%ld inside a pass);"
                " interior jobs %ld (house asked by this mod %ld, by the game or another module only %ld, no ask seen %ld); detail lines pass %ld (passes without a hit to %ld, with one to %ld),"
                " filer %ld/%ld, emptier %ld/%ld, job %ld/%ld; summary %ld (the first %ld, then every %ldth to %ld, then only when a hit count moves)",
                (long)g_p343Pass, (long)g_p343NotFromPass, (long)g_p343Overlap, (long)g_p343PassesFiled, (long)g_p343PassesHit,
                (long)g_p343Files, (long)g_p343FilesInPass, (long)g_p343SameObj, (long)g_p343OtherSameId, (long)g_p343EmptyListed, (long)g_p343EmptyListedInPass,
                (long)g_p343JobsMade, (long)g_p343JobsMod, (long)g_p343JobsGame, (long)g_p343JobsNoAsk,
                (long)passL, (long)kP343PassCap, (long)kP343PassHitCap, (long)fileL, (long)kP343FileCap, (long)emptyL, (long)kP343EmptyCap,
                (long)jobL, (long)kP343JobCap, (long)due, (long)kP343SumFirst, (long)kP343SumEvery, (long)kP343SumMax);
    DebugLog(line);
}
void P343Install(int hEmpty, int hFile, int hJob)
{
    if (kP343PassRva != 0 && kP343RetPass != 0 && NlCallLeadsToPod(g_exeLo + (uintptr_t)kP343RetPass, g_exeLo + (uintptr_t)kP343PassRva) != 0)
        g_p343PassRetNow = g_exeLo + (uintptr_t)kP343RetPass;
    const int hPass = NlHook(kP343PassRva, (void*)&detour_p343Pass, (void**)&orig_p343Pass);
    g_p343PassHook = (hPass == 1) ? 1 : 0;
    g_p343Installed = 1;
    char line[400];
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] P343 probe (log only, T-1480): pass filing step %s (its caller the pass %s); filer notes %s, emptier notes %s, interior job notes %s; crash note at the add loop's map read",
                NlHookWord(hPass), g_p343PassRetNow != 0 ? "proven" : "not proven", NlHookWord(hFile), NlHookWord(hEmpty), NlHookWord(hJob));
    DebugLog(line);
}
/* ===== PROBE-END: P343 ===== */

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
    const int hFile = NlHook(kNlFileRva, (void*)&detour_nlFile, (void**)&orig_nlFile);
    const int hRmb = NlHook(kNlRmbRva, (void*)&detour_nlRmb, (void**)&orig_nlRmb);
    const int hUnload = NlHook(kNlUnloadRva, (void*)&detour_nlUnload, (void**)&orig_nlUnload);
    const int hJob = NlHook(kNlJobRva, (void*)&detour_nlJob, (void**)&orig_nlJob);
    const int hAsk = NlHook(kNlAskRva, (void*)&detour_nlAsk, (void**)&orig_nlAsk);
    g_askHookOn = (hAsk == 1) ? 1 : 0;
    char line[400];
    _snprintf_s(line, sizeof(line), _TRUNCATE,
                "[NAVLIST] T-1480 log hooks (log only, nothing changed): emptier %s, filer %s, remove-building job %s, unload-area job %s, interior job maker %s, deferred interior ask %s; %d of %d caller names proven on this executable",
                NlHookWord(hEmpty), NlHookWord(hFile), NlHookWord(hRmb), NlHookWord(hUnload), NlHookWord(hJob), NlHookWord(hAsk), named, kRoutes);
    DebugLog(line);
    P343Install(hEmpty, hFile, hJob);   /* PROBE P343 */
}

/* PROBE-START: P343 - read by crashwatch.cpp's crash note: no lock, no allocation, no C runtime call */
long NavListP343Pass() { return (long)g_p343Pass; }
long NavListP343FreedPass(const void* piece)   /* the NEWEST ring entry at this address (an address can be reused) */
{
    if (piece == 0) return 0;
    const LONG next = g_p343FreedAt;
    for (LONG k = 1; k <= kP343Freed; ++k)
    {
        const LONG i = (next - k) & (kP343Freed - 1);
        if (g_p343FreedRing[i].piece == piece) return (long)g_p343FreedRing[i].pass + 1;   /* pass + 1: pass 0 is a real pass, 0 = not found */
    }
    return 0;
}
unsigned long long NavListAddLoopRetRva() { return kNlRetAddLoop; }
/* PROBE-END: P343 */

void NavListTick()
{
    P343Summary();   /* PROBE P343 */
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

}   /* namespace coop */

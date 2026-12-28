// freshserial.cpp - a new handle whose serial comes out 0 gets the next draw (src/common/freshserial.h).
//
// The engine makes a new handle in four places, each `call random; mulss 4e9; cvttss2si`:
//   HandleList::add 1.0.65 0xD1BE0, 1.0.68 0xD1C20 - everything that stands in a container: people, buildings, items
//   HandleContainerList::add 0x39E120 / 0x39E260 - a squad's own handle
//   the map zone's setup 0x399B90 / 0x399CD0 and the town's 0x92B490 / 0x92C360 - their own handles
// (a fifth use of the factor, the character constructor's 0x621960 / 0x6223F0, is his portrait's number and no handle).
// Only the random call of those four is redirected: the function itself writes the handle into the object and tells the object
// before it returns, so a detour around it would come too late, and the random function has many other callers. No other draw
// changes. rand() keeps one sequence per thread; the redirect runs and draws on the caller's thread.
#include "freshserial.h"
#include "addresses.h"
#include "coop_log.h"
#include "identity.h"       // ObjId, CaptureObjId - the staged person's handle as it stands
#include "spawn.h"          // FindSpawnedUid
#include "../common/freshserial.h"
#include <Windows.h>
#include <cstdio>
#include <cstring>

namespace coop {
namespace {
/* each row is the call itself; optional: without it only that kind of handle keeps the engine's 0 */
unsigned long long kThingRva = 0; static AddrReg kThingRva_reg("HandleAddSerialCall", &kThingRva);         /* Steam_1.0.65 0xD1C47, 1.0.68 0xD1C87 */
unsigned long long kSquadRva = 0; static AddrReg kSquadRva_reg("SquadHandleSerialCall", &kSquadRva);       /* Steam_1.0.65 0x39E181, 1.0.68 0x39E2C1 */
unsigned long long kZoneRva = 0; static AddrReg kZoneRva_reg("ZoneHandleSerialCall", &kZoneRva);           /* Steam_1.0.65 0x399D1F, 1.0.68 0x399E5F */
unsigned long long kTownRva = 0; static AddrReg kTownRva_reg("TownHandleSerialCall", &kTownRva);           /* Steam_1.0.65 0x92B622, 1.0.68 0x92C4F2 */

freshserial::DrawFn g_fsDraw = 0;   /* the engine's own random function (through its jump thunk), set before the first call is redirected */
const int kPersonType = 1;          /* the engine's object type of a character */
volatile LONG g_fsPeople = 0, g_fsThings = 0, g_fsContainers = 0;   /* 0 draws settled, by what the handle is for. ANY THREAD */
LONG g_fsLogged = 0;                /* MAIN THREAD: their sum at the last count line */

/* POD only: the object's type through its vtable slot +0x20, the call the engine makes right after the draw; -1 faulted */
int FsTypePod(const void* obj)
{
    typedef int (*TypeFn)(const void*);
    __try { return ((TypeFn)(*(void***)obj)[4])(obj); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

#ifdef SW_DEV_BUILD
/* TEST-ONLY `sbstage zeroserial`: the next N people's draws come out 0 before the rule sees them; the rule can be off for a control */
volatile LONG g_zsLeft = 0, g_zsRuleOff = 0, g_zsHead = 0, g_zsDropped = 0;
struct ZsRow { const void* obj; unsigned int serial; int ruleOff; volatile LONG ready; };
const int kZsRows = 64;
ZsRow g_zsRows[kZsRows];
/* takes one of the staged 0 draws for a person; ANY THREAD */
int ZsTake(const void* obj)
{
    if (g_zsLeft <= 0 || obj == 0 || FsTypePod(obj) != kPersonType) return 0;
    for (;;)
    {
        const LONG left = g_zsLeft;
        if (left <= 0) return 0;
        if (::InterlockedCompareExchange(&g_zsLeft, left - 1, left) == left) return 1;
    }
}
void ZsNote(const void* obj, float v, int ruleOff)
{
    ZsRow& r = g_zsRows[(unsigned long)(::InterlockedIncrement(&g_zsHead) - 1) % kZsRows];
    if (r.ready != 0) { ::InterlockedIncrement(&g_zsDropped); return; }
    r.obj = obj; r.serial = freshserial::SerialOf(v); r.ruleOff = ruleOff;
    ::InterlockedExchange(&r.ready, 1);
}
#endif

/* the value a new handle's serial is made of. obj: the thing the handle is for, 0 for a container. ANY THREAD */
float FsValue(const void* obj)
{
    float v = g_fsDraw();
#ifdef SW_DEV_BUILD
    const int staged = ZsTake(obj);
    if (staged != 0) v = 0.0f;
    if (g_zsRuleOff != 0) { if (staged != 0) ZsNote(obj, v, 1); return v; }
#endif
    int again = 0;
    v = freshserial::Settle(g_fsDraw, v, &again);
    if (again != 0) ::InterlockedIncrement(obj == 0 ? &g_fsContainers : FsTypePod(obj) == kPersonType ? &g_fsPeople : &g_fsThings);
#ifdef SW_DEV_BUILD
    if (staged != 0) ZsNote(obj, v, 0);
#endif
    return v;
}
float FsForThing(const void* obj) { return FsValue(obj); }
float FsForContainer() { return FsValue(0); }

int FsReadPod(uintptr_t at, unsigned char* out, size_t n) { __try { std::memcpy(out, (const void*)at, n); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
/* a page within a rel32 jump of the site, searched downward in 64 KB steps */
unsigned char* FsPageNear(uintptr_t site)
{
    const uintptr_t gran = 0x10000, start = site & ~(gran - 1);
    for (uintptr_t i = 1; i < 0x7000 && start > i * gran; ++i)
    {
        void* p = ::VirtualAlloc((void*)(start - i * gran), 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (p != 0) return (unsigned char*)p;
    }
    return 0;
}
void FsJump(unsigned char* at, const void* to)   /* jmp [rip+0] and the address behind it: 14 bytes */
{
    const unsigned long long a = (unsigned long long)(uintptr_t)to;
    at[0] = 0xFF; at[1] = 0x25; at[2] = at[3] = at[4] = at[5] = 0x00;
    std::memcpy(at + 6, &a, 8);
}
const size_t kStubThing = 0x00, kStubContainer = 0x20;
unsigned char* g_fsPage = 0;

/* the jump page, once: HandleList::add keeps the object in rbp at its call, handed on as the first argument; the container's stub has none */
int FsMakePage(uintptr_t site)
{
    if (g_fsPage != 0) return 1;
    unsigned char* p = FsPageNear(site);
    if (p == 0) return 0;
    p[kStubThing] = 0x48; p[kStubThing + 1] = 0x8B; p[kStubThing + 2] = 0xCD;   /* mov rcx, rbp */
    FsJump(p + kStubThing + 3, (const void*)&FsForThing);
    FsJump(p + kStubContainer, (const void*)&FsForContainer);
    DWORD was = 0;
    if (!::VirtualProtect(p, 0x1000, PAGE_EXECUTE_READ, &was)) { ::VirtualFree(p, 0, MEM_RELEASE); return 0; }
    ::FlushInstructionCache(::GetCurrentProcess(), p, 0x40);
    g_fsPage = p;
    return 1;
}
/* one call redirected: it must be `call rel32` to the engine's random function (its own bytes, equal in 1.0.65 and 1.0.68 but for two
   distances). "" = redirected, else why not (that call stays the engine's) */
const char* FsRedirect(unsigned long long rva, int thing)
{
    if (rva == 0) return "no address row";
    const uintptr_t site = (uintptr_t)::GetModuleHandleA(0) + (uintptr_t)rva;
    unsigned char c[12], th[5], h[22];
    if (FsReadPod(site, c, 12) == 0 || c[0] != 0xE8) return "not a call (another mod?)";
    /* mov edi,[rbx+28h] / mov rax,[rbp+0]: the object is in rbp here */
    static const unsigned char kAfter[7] = { 0x8B, 0x7B, 0x28, 0x48, 0x8B, 0x45, 0x00 };
    if (thing != 0 && std::memcmp(c + 5, kAfter, 7) != 0) return "the code after the call is not the known one";
    int rel = 0;
    std::memcpy(&rel, c + 1, 4);
    const uintptr_t target = site + 5 + (intptr_t)rel;
    uintptr_t body = target;
    if (FsReadPod(target, th, 5) == 0) return "the call's target could not be read";
    if (th[0] == 0xE9) { int r2 = 0; std::memcpy(&r2, th + 1, 4); body = target + 5 + (intptr_t)r2; }
    static const unsigned char kHead[6] = { 0x48, 0x83, 0xEC, 0x28, 0xFF, 0x15 };
    static const unsigned char kTail[12] = { 0x66, 0x0F, 0x6E, 0xC0, 0xF3, 0x0F, 0xE6, 0xC0, 0xF2, 0x0F, 0x59, 0x05 };
    /* the game's own bytes there (addresses.h AddrGameCode): the function has no address row, its bytes name it; it is only called, so
       another mod's hook on it changes nothing here */
    if (coop::AddrGameCode((unsigned long long)(body - (uintptr_t)::GetModuleHandleA(0)), h, 22) == 0 || std::memcmp(h, kHead, 6) != 0 || std::memcmp(h + 10, kTail, 12) != 0) return "the call's target is not the engine's random function (another mod?)";
    if (g_fsDraw != 0 && (uintptr_t)g_fsDraw != target) return "the call's target is another function than the first one's";
    if (FsMakePage(site) == 0) return "no page for the jump within reach";
    const long long d = (long long)(intptr_t)(g_fsPage + (thing != 0 ? kStubThing : kStubContainer)) - (long long)(intptr_t)(site + 5);
    if (d > 0x7FFFFFF0LL || d < -0x7FFFFFF0LL) return "the jump page is out of reach";
    g_fsDraw = (freshserial::DrawFn)target;
    const int r32 = (int)d;
    DWORD was = 0;
    if (!::VirtualProtect((void*)(site + 1), 4, PAGE_EXECUTE_READWRITE, &was)) return "VirtualProtect refused";
    std::memcpy((void*)(site + 1), &r32, 4);
    DWORD ignored = 0;
    ::VirtualProtect((void*)(site + 1), 4, was, &ignored);
    ::FlushInstructionCache(::GetCurrentProcess(), (void*)site, 5);
    return "";
}
} // namespace

void InstallFreshSerial()
{
    const char* const name[4] = { "things", "squads", "zones", "towns" };
    const unsigned long long rva[4] = { kThingRva, kSquadRva, kZoneRva, kTownRva };
    std::string line = "[SERIAL] a new handle's serial that comes out 0 is drawn again:";
    int ok = 0;
    for (int i = 0; i < 4; ++i)
    {
        const std::string why = FsRedirect(rva[i], i == 0 ? 1 : 0);
        if (why.empty()) ++ok;
        line += std::string(" ") + name[i] + "=" + (why.empty() ? std::string("1") : "0 (" + why + ")");
    }
    if (ok == 4) DebugLog(line); else ErrorLog(line);
}

void FreshSerialSafePoint()
{
#ifdef SW_DEV_BUILD
    for (int i = 0; i < kZsRows; ++i)
    {
        if (g_zsRows[i].ready == 0) continue;
        const ZsRow r = g_zsRows[i];
        ::InterlockedExchange(&g_zsRows[i].ready, 0);
        const unsigned int uid = FindSpawnedUid(r.obj);
        ObjId id; std::memset(&id, 0, sizeof(id));
        const int read = (uid != 0 && CaptureObjId(r.obj, &id)) ? 1 : 0;   /* a numbered body only: another may be gone already */
        char z[260];
        _snprintf_s(z, sizeof(z), _TRUNCATE, "[SBSTAGE] zeroserial person obj=0x%llX uid=%u drew 0, rule=%s: serial handed on=%u, his serial now=%s%u left=%ld dropped=%ld",
                    (unsigned long long)(uintptr_t)r.obj, uid, r.ruleOff != 0 ? "off" : "on", r.serial, read != 0 ? "" : "unread ", read != 0 ? (unsigned int)id.serial : 0u, (long)g_zsLeft, (long)g_zsDropped);
        DebugLog(z);
    }
#endif
    const LONG people = g_fsPeople, things = g_fsThings, containers = g_fsContainers, sum = people + things + containers;
    if (sum == g_fsLogged) return;
    g_fsLogged = sum;
    char b[200];
    _snprintf_s(b, sizeof(b), _TRUNCATE, "[SERIAL] new handles whose serial came out 0 and was drawn again, this session: people=%ld buildings and items=%ld squads, zones and towns=%ld",
                (long)people, (long)things, (long)containers);
    DebugLog(b);
}

std::string FreshSerialStage(const std::string& word, const std::string& value, const std::string& more)
{
#ifdef SW_DEV_BUILD
    int count = -1, rule = -1;
    if (!freshserial::ParseStage(word, value, more, &count, &rule)) return "error sbstage zeroserial: usage sbstage zeroserial next <0..40> | rule on|off";
    if (g_fsDraw == 0) return "error sbstage zeroserial: the engine's draw is not redirected (the [SERIAL] line at the start says why)";
    if (count >= 0) ::InterlockedExchange(&g_zsLeft, (LONG)count);
    if (rule >= 0) ::InterlockedExchange(&g_zsRuleOff, rule != 0 ? 0 : 1);
    char b[160];
    _snprintf_s(b, sizeof(b), _TRUNCATE, "ok sbstage zeroserial left=%ld rule=%s", (long)g_zsLeft, g_zsRuleOff != 0 ? "off" : "on");
    DebugLog(std::string("[SBSTAGE] ") + (b + 11));
    return b;
#else
    (void)word; (void)value; (void)more;
    return "error sbstage zeroserial: TEST-ONLY lever - the test build only";
#endif
}

} // namespace coop

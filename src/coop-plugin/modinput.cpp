// modinput.cpp - TEST-ONLY (DEV build): `modkeys` (the words: common/modinput.h). A test game's window is never in front, and another mod's
// plugin that asks Windows for its keys then sees none. This lever answers for Windows, for that one plugin only: the entries of the
// plugin's own import table for the functions below are pointed at the answers here, nothing else in the process changes.
//   GetForegroundWindow, GetActiveWindow, GetFocus   this game's own window
//   IsIconic                                         our window is not minimised
//   GetAsyncKeyState, GetKeyState, GetKeyboardState  the keys the lever presses are down, every other key is up
//   GetCursorPos, SetCursorPos                       a point kept here: the real mouse pointer is neither read nor moved
// After `front off` the entries stay and pass every question on to Windows; `off` puts them back. One plugin at a time.
// A plugin that got a function another way (GetProcAddress, DirectInput) is not reached: `front on` names what it found.
// `aim` holds the game's own mouse point (MyGUI's and the engine's mouse state, as `buildingclick` does) on a character or a pixel.
// THREADS: the words, the tick and the report run on the main thread; the answers run on whichever thread asks - plain data only.
#include "modinput.h"
#ifdef SW_DEV_BUILD
#include "addresses.h"
#include "coop_log.h"
#include "spawn.h"          /* FindSpawned, FindSpawnedUid, SafeReadPosition, FirstSelectedCharacter */
#include "tags.h"           /* TagsScreenSpot */
#include "../common/modinput.h"
#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <string>

namespace coop {
int UiTestMouseTo(int x, int y, int* w, int* h, std::string* over);          /* ui.cpp - TEST-ONLY */
int LeverNameUid(const std::string& w, unsigned int* uid, std::string* label);   /* items.cpp - TEST-ONLY: name:<N> | spawned:<T> | made:<label> */
namespace {
unsigned long long kMiMouseAt = 0; static AddrReg kMiMouseAt_reg("InputMouseAt", &kMiMouseAt);              /* four floats: the mouse as fractions of the screen x, y, then in pixels x, y */
unsigned long long kMiOverUi = 0; static AddrReg kMiOverUi_reg("InputMouseOverGui", &kMiOverUi);            /* byte: a window is under the mouse */

enum { kFnFront = 0, kFnActive, kFnFocus, kFnIconic, kFnAsync, kFnKey, kFnKeyboard, kFnGetCur, kFnSetCur, kFnCount };
const char* const kFnName[kFnCount] = { "GetForegroundWindow", "GetActiveWindow", "GetFocus", "IsIconic", "GetAsyncKeyState", "GetKeyState", "GetKeyboardState", "GetCursorPos", "SetCursorPos" };

/* read on any thread */
volatile LONG g_miFront = 0;                 /* 1 = the lever answers, 0 = Windows does */
void* volatile g_miWindow = 0;               /* this game's window */
void* volatile g_miReal[kFnCount];           /* what the entry held before; kept after `off` for a call still on its way */
volatile LONG g_miAsked[kFnCount];           /* questions since the entries were replaced */
volatile LONG g_miCurX = 0, g_miCurY = 0;    /* the plugin's mouse pointer, screen pixels */
volatile LONG g_miCurSets = 0, g_miFaults = 0;
struct MiKey { volatile LONG press, startMs, holdMs, downAsks, first, endMs, presses, downAll, asks; };
MiKey g_miKeys[256];                         /* by virtual key number */

/* main thread only */
struct MiEntry { void** at; int fn; };
const int kMiEntries = 32;
MiEntry g_miEntries[kMiEntries];
int g_miEntryN = 0;
HMODULE g_miModule = 0;
std::string g_miDll;                         /* "" = no entry is replaced */
bool g_miUsed = false;
bool g_miTold[256];                          /* this press's end is in the log */
struct MiAim { int what; unsigned int uid; int x, y; std::string label; int state; LONG frames, held; MiAim() : what(modinput::kDoAimOff), uid(0), x(0), y(0), state(-2), frames(0), held(0) {} };
MiAim g_miAim;

/* ---- the answers, ANY THREAD ---- */
/* is the key down for the plugin at this ask; a press that is over ends here */
int MiDown(int vk, int* first)
{
    const int k = modinput::KeyAsked(vk);
    if (first != 0) *first = 0;
    if (k == 0) return 0;
    MiKey& s = g_miKeys[k];
    ::InterlockedIncrement(&s.asks);
    const LONG press = s.press;
    int down = 0;
    if (press != modinput::kPressUp)
    {
        const LONG now = (LONG)::GetTickCount();
        if (modinput::PressOver(press, (unsigned int)(now - s.startMs), s.downAsks, (unsigned int)s.holdMs) != 0)
        {
            if (::InterlockedCompareExchange(&s.press, modinput::kPressUp, press) == press) s.endMs = now;
        }
        else down = 1;
    }
    if (first != 0) *first = ::InterlockedExchange(&s.first, 0) != 0 ? 1 : 0;
    if (down != 0) { ::InterlockedIncrement(&s.downAsks); ::InterlockedIncrement(&s.downAll); }
    return down;
}
HWND WINAPI MiGetForegroundWindow()
{
    ::InterlockedIncrement(&g_miAsked[kFnFront]);
    return g_miFront != 0 ? (HWND)g_miWindow : ((HWND (WINAPI*)())g_miReal[kFnFront])();
}
HWND WINAPI MiGetActiveWindow()
{
    ::InterlockedIncrement(&g_miAsked[kFnActive]);
    return g_miFront != 0 ? (HWND)g_miWindow : ((HWND (WINAPI*)())g_miReal[kFnActive])();
}
HWND WINAPI MiGetFocus()
{
    ::InterlockedIncrement(&g_miAsked[kFnFocus]);
    return g_miFront != 0 ? (HWND)g_miWindow : ((HWND (WINAPI*)())g_miReal[kFnFocus])();
}
BOOL WINAPI MiIsIconic(HWND w)
{
    ::InterlockedIncrement(&g_miAsked[kFnIconic]);
    return (g_miFront != 0 && w == (HWND)g_miWindow) ? FALSE : ((BOOL (WINAPI*)(HWND))g_miReal[kFnIconic])(w);
}
SHORT WINAPI MiGetAsyncKeyState(int vk)
{
    ::InterlockedIncrement(&g_miAsked[kFnAsync]);
    if (g_miFront == 0) return ((SHORT (WINAPI*)(int))g_miReal[kFnAsync])(vk);
    int first = 0;
    const int down = MiDown(vk, &first);
    return modinput::AsyncAnswer(down, first);
}
SHORT WINAPI MiGetKeyState(int vk)
{
    ::InterlockedIncrement(&g_miAsked[kFnKey]);
    if (g_miFront == 0) return ((SHORT (WINAPI*)(int))g_miReal[kFnKey])(vk);
    return modinput::AsyncAnswer(MiDown(vk, 0), 0);
}
BOOL WINAPI MiGetKeyboardState(PBYTE to)
{
    ::InterlockedIncrement(&g_miAsked[kFnKeyboard]);
    if (g_miFront == 0) return ((BOOL (WINAPI*)(PBYTE))g_miReal[kFnKeyboard])(to);
    __try
    {
        for (int i = 0; i < 256; ++i) to[i] = 0;
        for (int i = 1; i < 256; ++i) if (g_miKeys[i].presses != 0 && MiDown(i, 0) != 0) to[i] = 0x80;
        return TRUE;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { ::InterlockedIncrement(&g_miFaults); return FALSE; }
}
BOOL WINAPI MiGetCursorPos(LPPOINT p)
{
    ::InterlockedIncrement(&g_miAsked[kFnGetCur]);
    if (g_miFront == 0) return ((BOOL (WINAPI*)(LPPOINT))g_miReal[kFnGetCur])(p);
    __try { p->x = g_miCurX; p->y = g_miCurY; return TRUE; }
    __except (EXCEPTION_EXECUTE_HANDLER) { ::InterlockedIncrement(&g_miFaults); return FALSE; }
}
BOOL WINAPI MiSetCursorPos(int x, int y)
{
    ::InterlockedIncrement(&g_miAsked[kFnSetCur]);
    if (g_miFront == 0) return ((BOOL (WINAPI*)(int, int))g_miReal[kFnSetCur])(x, y);
    g_miCurX = x; g_miCurY = y;
    ::InterlockedIncrement(&g_miCurSets);
    return TRUE;
}
void* MiAnswer(int fn)
{
    switch (fn)
    {
    case kFnFront: return (void*)&MiGetForegroundWindow;
    case kFnActive: return (void*)&MiGetActiveWindow;
    case kFnFocus: return (void*)&MiGetFocus;
    case kFnIconic: return (void*)&MiIsIconic;
    case kFnAsync: return (void*)&MiGetAsyncKeyState;
    case kFnKey: return (void*)&MiGetKeyState;
    case kFnKeyboard: return (void*)&MiGetKeyboardState;
    case kFnGetCur: return (void*)&MiGetCursorPos;
    case kFnSetCur: return (void*)&MiSetCursorPos;
    }
    return 0;
}

/* ---- the import entries, MAIN THREAD, plain data ---- */
int MiFindPod(HMODULE m, modinput::ImportHit* hits, int cap)   /* -1 no 64-bit module, -2 faulted */
{
    __try { return modinput::FindImports((const unsigned char*)m, kFnName, kFnCount, hits, cap); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}
int MiEntryGetPod(void** at, void** v)
{
    __try { *v = *at; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the entry set to `to` while it still holds `only`. 1 = done, 0 = it holds something else, -1 = not writable or faulted */
int MiEntrySetPod(void** at, void* to, void* only)
{
    __try
    {
        DWORD old = 0, back = 0;
        if (*at != only) return 0;
        if (::VirtualProtect(at, sizeof(void*), PAGE_READWRITE, &old) == 0) return -1;
        ::InterlockedExchangePointer(at, to);
        ::VirtualProtect(at, sizeof(void*), old, &back);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int MiMousePod(const float* ms)
{
    __try
    {
        char* const m = (char*)::GetModuleHandleA(0);
        for (int i = 0; i < 4; ++i) ((float*)(m + kMiMouseAt))[i] = ms[i];
        *(unsigned char*)(m + kMiOverUi) = 0;
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* ---- this game's window ---- */
struct MiWin { DWORD pid; HWND best; LONG area; int ogre; };
BOOL CALLBACK MiWinProc(HWND h, LPARAM lp)
{
    MiWin* const f = (MiWin*)lp;
    DWORD pid = 0;
    ::GetWindowThreadProcessId(h, &pid);
    if (pid != f->pid || ::IsWindowVisible(h) == 0 || ::GetWindow(h, GW_OWNER) != 0) return TRUE;
    char cls[64];
    cls[0] = 0;
    ::GetClassNameA(h, cls, (int)sizeof cls);
    const int ogre = std::strncmp(cls, "Ogre", 4) == 0 ? 1 : 0;   /* the class the game's renderer makes its window with */
    RECT r;
    if (::GetWindowRect(h, &r) == 0) return TRUE;
    const LONG area = (r.right - r.left) * (r.bottom - r.top);
    if (f->best == 0 || ogre > f->ogre || (ogre == f->ogre && area > f->area)) { f->best = h; f->area = area; f->ogre = ogre; }
    return TRUE;
}
HWND MiGameWindow()
{
    MiWin f;
    f.pid = ::GetCurrentProcessId(); f.best = 0; f.area = 0; f.ogre = 0;
    ::EnumWindows(MiWinProc, (LPARAM)&f);
    return f.best;
}
/* the plugin's pointer put on a pixel of the window */
void MiPointer(int x, int y)
{
    POINT p;
    p.x = x; p.y = y;
    if (::ClientToScreen((HWND)g_miWindow, &p) != 0) { g_miCurX = p.x; g_miCurY = p.y; }
}

std::string Num(long long v) { char b[32]; ::sprintf_s(b, sizeof b, "%lld", v); return b; }
void Say(const std::string& s) { DebugLog("[MODKEYS] (TEST) " + s); }

/* GetForegroundWindow=120 GetAsyncKeyState=2280 .. - the replaced functions and how often each was asked */
std::string MiAskedText()
{
    std::string s;
    for (int f = 0; f < kFnCount; ++f)
    {
        bool have = false;
        for (int i = 0; i < g_miEntryN; ++i) if (g_miEntries[i].fn == f) have = true;
        if (have) s += (s.empty() ? "" : " ") + std::string(kFnName[f]) + "=" + Num(g_miAsked[f]);
    }
    return s.empty() ? std::string("none") : s;
}
std::string MiAimText()
{
    if (g_miAim.what == modinput::kDoAimOff) return "off";
    return (g_miAim.what == modinput::kDoAimAt ? Num(g_miAim.x) + "," + Num(g_miAim.y) : g_miAim.label) + (g_miAim.state == 1 ? " (held at " + Num(g_miAim.x) + "," + Num(g_miAim.y) + ")" : " (NOT held)")
        + " frames=" + Num(g_miAim.held) + "/" + Num(g_miAim.frames);
}
void MiSummary(const std::string& why)
{
    std::string pressed, asked;
    for (int k = 1; k < 256; ++k)
    {
        const MiKey& s = g_miKeys[k];
        if (s.presses != 0) pressed += " " + modinput::KeyName(k) + ":presses=" + Num(s.presses) + ",answered-down=" + Num(s.downAll) + (s.press != modinput::kPressUp ? ",still down" : "");
        if (s.asks != 0) asked += " " + modinput::KeyName(k);
    }
    Say(why + ": " + (g_miDll.empty() ? std::string("no plugin") : g_miDll) + " front=" + (g_miFront != 0 ? "on" : "off") + " | asked: " + MiAskedText() + " | keys pressed:" + (pressed.empty() ? std::string(" none") : pressed)
        + " | keys it asks for:" + (asked.empty() ? std::string(" none") : asked) + " | pointer set " + Num(g_miCurSets) + " time(s) | aim " + MiAimText() + " | faults=" + Num(g_miFaults));
}

std::string MiSelected()
{
    void* const c = FirstSelectedCharacter();
    return c == 0 ? std::string("no character is selected here") : "selected character uid=" + Num(FindSpawnedUid(c));
}

std::string MiFrontOn(const std::string& dll)
{
    const HMODULE m = ::GetModuleHandleA(dll.c_str());
    if (m == 0) { Say(dll + " front on: NOT LOADED in this game - nothing replaced"); return "error modkeys " + dll + " is not loaded"; }
    if (!g_miDll.empty() && m != g_miModule) { Say(dll + " front on: refused, " + g_miDll + " is still held - modkeys " + g_miDll + " off first"); return "error modkeys " + g_miDll + " is held - off first"; }
    const HWND w = MiGameWindow();
    if (w == 0) { Say(dll + " front on: this game has no window - nothing replaced"); return "error modkeys no game window"; }
    g_miWindow = (void*)w;
    if (!g_miDll.empty())
    {
        ::InterlockedExchange(&g_miFront, 1);
        Say(dll + " front on: answering again | asked: " + MiAskedText() + " | " + MiSelected());
        return "ok modkeys " + dll + " front on";
    }
    modinput::ImportHit hits[kMiEntries];
    const int n = MiFindPod(m, hits, kMiEntries);
    if (n <= 0)
    {
        Say(dll + " front on: " + (n == 0 ? "none of the functions is in its import table - it gets them another way" : (n == -1 ? "no 64-bit module" : "its import table could not be read (memory fault)")) + " - nothing replaced");
        return "error modkeys " + dll + " nothing to replace";
    }
    std::memset((void*)g_miKeys, 0, sizeof g_miKeys);
    std::memset((void*)g_miAsked, 0, sizeof g_miAsked);
    std::memset(g_miTold, 0, sizeof g_miTold);
    g_miCurSets = 0; g_miFaults = 0;
    RECT r;
    if (::GetClientRect(w, &r) != 0) MiPointer((int)(r.right / 2), (int)(r.bottom / 2));
    g_miEntryN = 0;
    std::string found, failed;
    /* the answers pass on to Windows until every entry is set */
    ::InterlockedExchange(&g_miFront, 0);
    for (int i = 0; i < n && i < kMiEntries; ++i)
    {
        void** const at = (void**)((char*)m + hits[i].slot);
        const int fn = hits[i].name;
        void* real = 0;
        if (MiEntryGetPod(at, &real) == 0 || real == 0) { failed += " " + std::string(kFnName[fn]); continue; }
        if (real != MiAnswer(fn)) g_miReal[fn] = real;   /* else: an earlier `off` could not write this entry */
        if (MiEntrySetPod(at, MiAnswer(fn), real) != 1) { failed += " " + std::string(kFnName[fn]); continue; }
        g_miEntries[g_miEntryN].at = at;
        g_miEntries[g_miEntryN].fn = fn;
        ++g_miEntryN;
        found += " " + std::string(kFnName[fn]);
    }
    if (g_miEntryN == 0) { Say(dll + " front on: found but NOT replaced:" + failed); return "error modkeys " + dll + " nothing replaced"; }
    g_miModule = m;
    g_miDll = dll;
    ::InterlockedExchange(&g_miFront, 1);
    char cls[64];
    cls[0] = 0;
    ::GetClassNameA(w, cls, (int)sizeof cls);
    Say(dll + " front on: found " + Num(n) + ", replaced " + Num(g_miEntryN) + ":" + found + (failed.empty() ? std::string() : " | NOT replaced:" + failed) + " | window " + cls + " | " + MiSelected());
    return "ok modkeys " + dll + " front on replaced=" + Num(g_miEntryN);
}
std::string MiOff(const std::string& dll)
{
    MiSummary(dll + " off");
    ::InterlockedExchange(&g_miFront, 0);
    g_miAim = MiAim();
    int back = 0, other = 0, bad = 0;
    const bool there = ::GetModuleHandleA(dll.c_str()) == g_miModule;
    for (int i = 0; there && i < g_miEntryN; ++i)
    {
        const int r = MiEntrySetPod(g_miEntries[i].at, g_miReal[g_miEntries[i].fn], MiAnswer(g_miEntries[i].fn));
        if (r == 1) ++back; else if (r == 0) ++other; else ++bad;
    }
    Say(dll + " off: " + (there ? Num(back) + " of " + Num(g_miEntryN) + " entries put back" : std::string("the plugin is gone, nothing to put back")) + (other != 0 ? ", " + Num(other) + " hold something else by now and were left" : std::string())
        + (bad != 0 ? ", " + Num(bad) + " could NOT be written" : std::string()));
    const bool whole = there && back == g_miEntryN;
    g_miEntryN = 0;
    g_miDll.clear();
    g_miModule = 0;
    return whole ? "ok modkeys " + dll + " off" : "error modkeys " + dll + " off: not every entry put back";
}
std::string MiPress(const modinput::Cmd& c)
{
    const std::string name = modinput::KeyName(c.vk);
    if (g_miFront == 0) { Say(name + ": refused, front is off - the plugin sees no key of the lever"); return "error modkeys front is off"; }
    MiKey& s = g_miKeys[c.vk];
    const LONG now = (LONG)::GetTickCount();
    if (c.press == modinput::kPressUp)
    {
        const LONG was = ::InterlockedExchange(&s.press, modinput::kPressUp);
        if (was != modinput::kPressUp) s.endMs = now;
        Say(name + " up: " + (was == modinput::kPressUp ? std::string("it was up already") : "let go"));
        return "ok modkeys " + name + " up";
    }
    ::InterlockedExchange(&s.press, modinput::kPressUp);
    s.startMs = now; s.endMs = now; s.holdMs = (LONG)c.ms; s.downAsks = 0; s.first = 1;
    ::InterlockedIncrement(&s.presses);
    g_miTold[c.vk] = false;
    ::InterlockedExchange(&s.press, c.press);
    const std::string how = c.press == modinput::kPressTap ? std::string("tap") : (c.press == modinput::kPressDown ? std::string("down") : Num((long long)c.ms) + " ms");
    Say(name + " " + how + ": pressed | asked so far: " + MiAskedText() + " | " + name + " asked " + Num(s.asks) + " time(s) | aim " + MiAimText() + " | " + MiSelected());
    return "ok modkeys " + name + " " + how;
}
std::string MiAimSet(const modinput::Cmd& c)
{
    if (c.what == modinput::kDoAimOff) { Say("aim off, was " + MiAimText()); g_miAim = MiAim(); return "ok modkeys aim off"; }
    if (kMiMouseAt == 0 || kMiOverUi == 0) { Say("aim: refused, an address of the mouse state is missing"); return "error modkeys an address of the mouse state is missing"; }
    MiAim a;
    a.what = c.what; a.x = c.x; a.y = c.y;
    if (c.what == modinput::kDoAimWho)
    {
        const int got = LeverNameUid(c.who, &a.uid, &a.label);
        if (got == 0) { unsigned int v = 0; a.uid = 0; for (size_t i = 0; i < c.who.size() && c.who[i] >= '0' && c.who[i] <= '9'; ++i) v = v * 10 + (unsigned int)(c.who[i] - '0'); a.uid = v; }
        if (got < 0 || a.uid == 0 || FindSpawned(a.uid) == 0) { Say("aim " + c.who + ": no such character here" + (got < 0 ? " (" + a.label + ")" : std::string())); return "error modkeys aim: no such character here"; }
        a.label = c.who + " uid=" + Num(a.uid);
    }
    g_miAim = a;
    Say("aim " + MiAimText() + ": held from the next frame");
    return "ok modkeys aim";
}
}   /* namespace */

std::string ModInputCommand(const std::string& args)
{
    modinput::Cmd c;
    std::string why;
    if (modinput::Parse(args, &c, &why) == 0) { Say("refused: " + why); return "error modkeys " + why; }
    g_miUsed = true;
    if (c.what == modinput::kDoFrontOn) return MiFrontOn(c.dll);
    if (g_miDll.empty() || modinput::Upper(c.dll) != modinput::Upper(g_miDll))
    {
        const bool loaded = ::GetModuleHandleA(c.dll.c_str()) != 0;
        Say(c.dll + (loaded ? " is loaded, but the lever does not hold it - front on first" : " is NOT LOADED in this game"));
        return "error modkeys " + c.dll + (loaded ? " front on first" : " is not loaded");
    }
    switch (c.what)
    {
    case modinput::kDoFrontOff:
        ::InterlockedExchange(&g_miFront, 0);
        Say(g_miDll + " front off: Windows answers again, the entries stay | asked: " + MiAskedText());
        return "ok modkeys " + g_miDll + " front off";
    case modinput::kDoKey: return MiPress(c);
    case modinput::kDoAimWho: case modinput::kDoAimAt: case modinput::kDoAimOff: return MiAimSet(c);
    case modinput::kDoShow: MiSummary(g_miDll + " show"); return "ok modkeys " + g_miDll + " show";
    case modinput::kDoOff: return MiOff(g_miDll);
    }
    return "error modkeys";
}

void ModInputTick()
{
    if (g_miDll.empty()) return;
    const LONG now = (LONG)::GetTickCount();
    for (int k = 1; k < 256; ++k)
    {
        MiKey& s = g_miKeys[k];
        if (s.presses == 0 || g_miTold[k]) continue;
        const LONG press = s.press;
        if (press != modinput::kPressUp)
        {   /* a press nobody asks about ends here */
            if (modinput::PressOver(press, (unsigned int)(now - s.startMs), s.downAsks, (unsigned int)s.holdMs) == 0) continue;
            if (::InterlockedCompareExchange(&s.press, modinput::kPressUp, press) == press) s.endMs = now;
        }
        g_miTold[k] = true;
        Say(modinput::KeyName(k) + " over: down for " + Num(s.endMs - s.startMs) + " ms, answered as down " + Num(s.downAsks) + " time(s)" + (s.downAsks == 0 ? " - THE PLUGIN NEVER ASKED" : ""));
    }
    MiAim& a = g_miAim;
    if (a.what == modinput::kDoAimOff) return;
    ++a.frames;
    int state = 0, w = 0, h = 0;
    std::string over;
    float sx = (float)a.x, sy = (float)a.y;
    if (a.what == modinput::kDoAimWho)
    {
        ::Character* const c = FindSpawned(a.uid);
        Ogre::Vector3 p;
        float vx = 0, vy = 0, vz = 0;
        if (c == 0 || !SafeReadPosition(c, &p)) state = -1;
        else if (TagsScreenSpot(p.x, p.y + 10.0f, p.z, &sx, &sy, &vx, &vy, &vz) == 1) state = 1;   /* the chest */
    }
    else state = 1;
    if (state == 1 && (UiTestMouseTo((int)sx, (int)sy, &w, &h, &over) == 0 || w <= 0 || h <= 0)) state = 0;
    if (state == 1)
    {
        const float ms[4] = { sx / (float)w, sy / (float)h, sx, sy };
        if (MiMousePod(ms) == 0) { ::InterlockedIncrement(&g_miFaults); state = 0; }
        else { a.x = (int)sx; a.y = (int)sy; ++a.held; MiPointer(a.x, a.y); }
    }
    if (state != a.state)
    {
        a.state = state;
        Say("aim " + MiAimText() + (state == 1 ? (over.empty() ? std::string(": on the screen") : ": on the screen, the window part '" + over + "' covers it") : (state == 0 ? std::string(": NOT on the screen") : std::string(": the character is gone here"))));
    }
}

void ModInputReport()
{
    if (g_miUsed) MiSummary("REPORT");
}
}   /* namespace coop */
#endif

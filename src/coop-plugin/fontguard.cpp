// fontguard.cpp - T-730: a MyGUI text with no font answers its font name with an empty name instead of crashing; and the mod's
// table column headers are set to their font again after each of the game's font rebuilds (below the font guard).
//
// Kenshi's title screen refreshes the fonts of its texts (1.0.68 0x3E7F30, under the title screen's show 0x912E80) by asking each
// MyGUI EditText for its font name. MyGUI's EditText::getFontName (MyGUIEngine_x64.dll) is `mov rax,[rcx+0xE0]; add rax,8; ret`:
// with no font (+0xE0 null) it answers address 8, and the next read (FontManager::getByName, 8+0x10) faults. A text has no font
// when Kenshi builds its options panel (on the first key press or mouse button) before any font has loaded. The detour below
// answers such a text with an empty name, and MyGUI's setFontName("") then picks the default font. Every other text runs
// MyGUI's own body: that path takes no lock, allocates nothing and logs nothing, because it runs at every font refresh.
//
// THE TABLE HEADERS. The game's font rebuild ForgottenGUI::changeFontSize (1.0.65 0x3E8060, 1.0.68 0x3E81A0; row
// ForgottenGui_changeFontSize) remakes every loaded font's texture - the old texture is handed to the renderer's destroy before
// the new one is made (MyGUIEngine_x64.dll 0x184579-0x1845D2) - and then walks MyGUI's widget tree (1.0.65 0x3E7DF0) setting
// each text's font again (TextBox::setFontName(getFontName())), so each text draws with the new texture. The walk goes down
// normal children only, with two special cases (a TabControl's tab buttons, a Window's caption); it never enters a
// MultiListBox's HeaderPlace skin part, where addColumn puts the column header buttons. The rebuild runs after an Options close
// and after a resource reload (its callers 1.0.65 0x911FB0 and 0x6E94D0, both through its entry). The detour below calls the
// game's rebuild first and then, on the main thread, sets the font again on every header button of the mod's two tables
// (PLAYERS, FALLEN) - the call the walk makes for the texts it reaches - so no header keeps drawing with a destroyed texture.
// The game's own tables are left as the game leaves them. RE_Kenshi also hooks this function; the address gate accepts its
// jump and our hook goes on top (addresses.cpp, hooks.cpp: "hooks, may chain").
#include <mygui/MyGUI_Widget.h>
#include <mygui/MyGUI_Button.h>
#include <mygui/MyGUI_TextBox.h>
#include <windows.h>
#include <string>
#include <cstdio>
#include <cstring>
#include "fontguard.h"
#include "hooks.h"
#include "coop_log.h"
#include "addresses.h"   /* the ForgottenGui_changeFontSize row */
#include "playerstab.h"   /* PlayersTabListPtr */
#include "fallentab.h"    /* FallenTabListPtr */
#include "store.h"        /* StoreMainThreadId */
#include "../common/logbudget.h"   /* the rebuild line's gate */
#include "../common/fontguard.h"   /* swfont: the body bytes, the jumps, the guard's test, the empty name's layout; the header rules */

namespace {

const char* const kGetFontNameExport =
    "?getFontName@EditText@MyGUI@@UEBAAEBV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@XZ";

typedef const void* (*GetFontNameFn)(const void* self);
GetFontNameFn g_origGetFontName = 0;
volatile LONG g_fontlessAnswered = 0;
volatile LONG g_fontlessLogged = 0;

/* The empty name handed back: one permanent object laid out as the game runtime's std::string, never freed or moved, so the
   reference MyGUI receives stays valid however long it is held. Writable, so a stray write into it cannot fault. */
swfont::RuntimeString g_emptyName = { { 0 }, 0, swfont::kInlineCapacity };

const void* detour_editTextGetFontName(const void* self)
{
    const void* font = *(const void* const*)((const char*)self + swfont::kEditTextFontOffset);
    if (swfont::FontGuardNeeded(font) == 0) return g_origGetFontName(self);
    ::InterlockedIncrement(&g_fontlessAnswered);
    if (::InterlockedCompareExchange(&g_fontlessLogged, 1, 0) == 0)
        DebugLog("[FONTGUARD] a text with no font was asked its font name - answered with an empty"
                 " name so it takes the default font instead of crashing");
    return &g_emptyName;
}

/* Copies n bytes from p; 0 when the read faults. No C++ objects in this function (it holds an SEH frame). */
int ReadCodeBytes(const void* p, unsigned char* out, int n)
{
    __try
    {
        std::memcpy(out, p, (size_t)n);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return 0;
    }
}

std::string HexOf(const unsigned char* b, int n)
{
    if (b == 0 || n <= 0) return "none";
    std::string s;
    char t[8];
    for (int i = 0; i < n; ++i)
    {
        std::sprintf(t, i == 0 ? "%02X" : " %02X", (unsigned int)b[i]);
        s += t;
    }
    return s;
}

std::string OffsetText(unsigned long long at, HMODULE dll)
{
    char t[64];
    std::sprintf(t, "0x%llX", at - (unsigned long long)dll);
    return t;
}

void NotInstalled(const std::string& reason, const unsigned char* b, int n)
{
    ErrorLog("[FONTGUARD] NOT installed - " + reason + " (body bytes: " + HexOf(b, n) + ")");
}

/* ---- the table headers after a font rebuild ---- */
static unsigned long long kChangeFontSizeRva = 0; static coop::AddrReg kChangeFontSizeRva_reg("ForgottenGui_changeFontSize", &kChangeFontSizeRva);   /* Steam_1.0.65 0x3E8060, 1.0.68 0x3E81A0, optional:fontheaders - hooked */
/* The game's rebuild takes no arguments (it reads none - its decompile); the four argument registers are passed through as they
   came, so the call is the same whatever they hold. */
typedef void (*ChangeFontSizeFn)(void* a, void* b, void* c, void* d);
ChangeFontSizeFn g_origChangeFontSize = 0;
volatile LONG g_rebuilds = 0;          /* rebuilds seen */
volatile LONG g_headersReset = 0;      /* header buttons set to their font again */
volatile LONG g_headersSkipped = 0;    /* header buttons left: no font name */
volatile LONG g_headerFaults = 0;      /* a table whose re-set raised a memory fault or a C++ exception (the rest of it skipped) */
volatile LONG g_rebuildsOffThread = 0; /* rebuilds on a thread other than the main one: nothing re-set */
swlogbudget::Gate s_rlRebuild;         /* the one line per rebuild */

/* Sets the font again on each button inside `table`'s HeaderPlace; *reset / *skipped count them. */
void RefontHeadersCpp(MyGUI::Widget* table, int* reset, int* skipped)
{
    MyGUI::Widget* hp = coop::TableHeaderPlace(table);
    if (hp == 0) return;
    const size_t n = hp->getChildCount();
    for (size_t i = 0; i < n; ++i)
    {
        MyGUI::Widget* w = hp->getChildAt(i);
        MyGUI::Button* b = w != 0 ? w->castType<MyGUI::Button>(false) : 0;
        const std::string name = b != 0 ? b->getFontName() : std::string();   /* a copy: the name lives inside the font object */
        if (swfont::HeaderChildRefont(b != 0 ? 1 : 0, (unsigned long long)name.size()) == 0)
        {
            if (b != 0) ++*skipped;
            continue;
        }
        b->setFontName(name);
        ++*reset;
    }
}
int RefontHeadersCatching(MyGUI::Widget* table, int* reset, int* skipped)
{
    try { RefontHeadersCpp(table, reset, skipped); return 1; } catch (...) { return 0; }
}
/* 1 done, 0 a C++ exception or a memory fault (counted by the caller). No C++ object in this frame (it holds an SEH frame). */
int RefontHeadersGuarded(void* table, int* reset, int* skipped)
{
    __try { return RefontHeadersCatching((MyGUI::Widget*)table, reset, skipped); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

/* MAIN THREAD only (swfont::HeadersWhere): each of the mod's tables that exists gets its headers re-set. One line per rebuild
   (rate-limited). */
void HeadersAfterRebuild()
{
    ::InterlockedIncrement(&g_rebuilds);
    const int where = swfont::HeadersWhere(coop::StoreMainThreadId(), (unsigned long)::GetCurrentThreadId());
    if (where != swfont::kHeadersRun)
    {
        if (where == swfont::kHeadersOffThread) ::InterlockedIncrement(&g_rebuildsOffThread);
        SW_RATELOG(s_rlRebuild, "[FONTGUARD] font rebuild", 0, 0, std::string("[FONTGUARD] font rebuild: table headers not re-set - ")
                   + (where == swfont::kHeadersOffThread ? "the rebuild ran off the main thread" : "no world yet (no table of the mod exists)"));
        return;
    }
    void* const tables[2] = { coop::PlayersTabListPtr(), coop::FallenTabListPtr() };
    int reset[2] = { 0, 0 }, skipped[2] = { 0, 0 }, faulted[2] = { 0, 0 };
    for (int t = 0; t < 2; ++t)
    {
        if (tables[t] == 0) continue;
        if (RefontHeadersGuarded(tables[t], &reset[t], &skipped[t]) == 0) { faulted[t] = 1; ::InterlockedIncrement(&g_headerFaults); }
        ::InterlockedExchangeAdd(&g_headersReset, (LONG)reset[t]);
        ::InterlockedExchangeAdd(&g_headersSkipped, (LONG)skipped[t]);
    }
    char b[200];
    std::sprintf(b, "[FONTGUARD] font rebuild: table headers re-set=%d (players %s%d, fallen %s%d) skipped=%d faults=%d rebuilds=%ld",
                 reset[0] + reset[1], tables[0] != 0 ? "" : "no table ", reset[0], tables[1] != 0 ? "" : "no table ", reset[1],
                 skipped[0] + skipped[1], faulted[0] + faulted[1], (long)g_rebuilds);
    SW_RATELOG(s_rlRebuild, "[FONTGUARD] font rebuild", 0, 0, std::string(b));
}
void HeadersAfterRebuildCatching() { try { HeadersAfterRebuild(); } catch (...) { ::InterlockedIncrement(&g_headerFaults); } }
void HeadersAfterRebuildGuarded()
{
    __try { HeadersAfterRebuildCatching(); } __except (EXCEPTION_EXECUTE_HANDLER) { ::InterlockedIncrement(&g_headerFaults); }
}

/* The game's rebuild first, whole; then the mod's table headers. */
void detour_changeFontSize(void* a, void* b, void* c, void* d)
{
    g_origChangeFontSize(a, b, c, d);
    HeadersAfterRebuildGuarded();
}

/* the HeaderPlace lookup: Widget::getSkinWidgetsByName is protected; naming it through a class derived from Widget yields a pointer
   to Widget's own member, which any Widget can be called through. Never made. */
typedef MyGUI::VectorWidgetPtr (MyGUI::Widget::* SkinByNamePm)(const std::string&);
struct SkinPartPeek : MyGUI::Widget
{
    static SkinByNamePm SkinByName() { return &SkinPartPeek::getSkinWidgetsByName; }
};

}   /* namespace */

namespace coop {

void InstallFontGuard()
{
    HMODULE dll = ::GetModuleHandleW(L"MyGUIEngine_x64.dll");
    if (dll == 0) { NotInstalled("MyGUIEngine_x64.dll is not loaded in this process", 0, 0); return; }
    FARPROC exported = ::GetProcAddress(dll, kGetFontNameExport);
    if (exported == 0) { NotInstalled("MyGUIEngine_x64.dll does not export EditText::getFontName", 0, 0); return; }
    unsigned long long at = (unsigned long long)exported;
    unsigned char head[6];
    int hops = 0;
    for (;;)
    {
        if (ReadCodeBytes((const void*)at, head, 6) == 0)
        {
            NotInstalled("the code at DLL offset " + OffsetText(at, dll) + " could not be read", 0, 0);
            return;
        }
        unsigned long long next = 0;
        const int kind = swfont::FontGuardJump(head, 6, at, &next);
        if (kind == swfont::kNoJump) break;
        if (hops >= swfont::kMaxJumps)
        {
            NotInstalled("more than 4 jumps from the export, the last at DLL offset " + OffsetText(at, dll), head, 6);
            return;
        }
        if (kind == swfont::kJumpIndirect)
        {
            unsigned long long target = 0;
            if (ReadCodeBytes((const void*)next, (unsigned char*)&target, 8) == 0)
            {
                NotInstalled("the jump slot of the jump at DLL offset " + OffsetText(at, dll) + " could not be read", head, 6);
                return;
            }
            next = target;
        }
        at = next;
        ++hops;
    }
    unsigned char body[swfont::kBodySize];
    if (ReadCodeBytes((const void*)at, body, swfont::kBodySize) == 0)
    {
        NotInstalled("the body at DLL offset " + OffsetText(at, dll) + " could not be read", head, 6);
        return;
    }
    if (swfont::FontGuardBodyMatches(body, swfont::kBodySize) == 0)
    {
        NotInstalled("the body at DLL offset " + OffsetText(at, dll) + " is not the `48 8B 81 E0 00 00 00 48 83 C0 08 C3` this build"
                     " was read against", body, swfont::kBodySize);
        return;
    }
    const HookStatus h = AddHook((void*)at, (void*)&detour_editTextGetFontName, (void**)&g_origGetFontName);
    if (h != SUCCESS || g_origGetFontName == 0)
    {
        NotInstalled("AddHook failed at DLL offset " + OffsetText(at, dll), body, swfont::kBodySize);
        return;
    }
    unsigned char after[5] = { 0, 0, 0, 0, 0 };   /* the hook counts as installed only when the patched bytes read back as a jump */
    if (ReadCodeBytes((const void*)at, after, 5) == 0 || after[0] != 0xE9)
    {
        NotInstalled("AddHook answered SUCCESS but the body does not start with the hook's jump at DLL offset " + OffsetText(at, dll), after, 5);
        return;
    }
    DebugLog("[FONTGUARD] installed on MyGUI EditText::getFontName (body bytes verified; the patched bytes read back as the hook's jump)");
}

MyGUI::Widget* TableHeaderPlace(MyGUI::Widget* table)
{
    if (table == 0) return 0;
    const MyGUI::VectorWidgetPtr v = (table->*SkinPartPeek::SkinByName())(std::string("HeaderPlace"));
    return v.empty() ? 0 : v[0];
}

void InstallFontHeaders()
{
    if (kChangeFontSizeRva == 0)
    {
        ErrorLog("[FONTGUARD] table headers NOT installed - this game build has no ForgottenGui_changeFontSize address (an optional"
                 " row): after a font rebuild the PLAYERS / FALLEN column headers keep the old texture this run");
        return;
    }
    void* const at = (void*)coop::AddrAbs(kChangeFontSizeRva);
    const HookStatus h = at != 0 ? AddHook(at, (void*)&detour_changeFontSize, (void**)&g_origChangeFontSize) : FAIL;
    if (h != SUCCESS || g_origChangeFontSize == 0)
    {
        char b[220];
        std::sprintf(b, "[FONTGUARD] table headers NOT installed - the hook on the game's font rebuild (rva 0x%llX) failed: after a font"
                        " rebuild the PLAYERS / FALLEN column headers keep the old texture this run", kChangeFontSizeRva);
        ErrorLog(b);
        return;
    }
    char b[200];
    std::sprintf(b, "[FONTGUARD] table headers installed on the game's font rebuild (rva 0x%llX): the PLAYERS / FALLEN column headers"
                    " are set to their font again after each rebuild", kChangeFontSizeRva);
    DebugLog(b);
}

void ReportFontGuard()
{
    char b[260];
    std::sprintf(b, "[FONTGUARD] fontless texts answered=%ld fontRebuilds=%ld headersReset=%ld headersSkipped=%ld headerFaults=%ld"
                    " rebuildsOffThread=%ld headersHook=%s",
                 (long)::InterlockedCompareExchange(&g_fontlessAnswered, 0, 0), (long)::InterlockedCompareExchange(&g_rebuilds, 0, 0),
                 (long)::InterlockedCompareExchange(&g_headersReset, 0, 0), (long)::InterlockedCompareExchange(&g_headersSkipped, 0, 0),
                 (long)::InterlockedCompareExchange(&g_headerFaults, 0, 0), (long)::InterlockedCompareExchange(&g_rebuildsOffThread, 0, 0),
                 g_origChangeFontSize != 0 ? "on" : "off");
    DebugLog(b);
}

}   /* namespace coop */

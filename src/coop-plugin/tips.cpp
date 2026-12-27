// tips.cpp - see tips.h. Engine facts (Read from both executables, whose code is the same here; addresses are Steam 1.0.65 / 1.0.68):
//   The tutorial list is one object (row TutorialListGlobal). +0x191 = Kenshi's tutorials are switched on. +0x130 / +0x138 = first / end
//   of the row pointers, from the top of the screen down: the arrange step sets them from the bottom of the panel, the last one first,
//   without a scroll bar: about 21 rows fit, the first ones of a longer list stand above the screen's edge.
//   +0x150 = a hash map from entry to row: +0x168 bucket count, +0x170 size, +0x188 the buckets; the bucket after the last holds the
//   chain of all nodes (node: +0 next, +0x10 entry, +0x18 row). +0x128 = the entry whose page is open.
//   An entry (0x88 bytes, made by its constructor): +0x08 number (-1), +0x10 title, +0x40 pages, +0x48 page count, +0x50 room. A page (0x38
//   bytes): +0x08 text, +0x30 "can be skipped". Both constructors are the game's; the entry's title is empty and its pages none until set.
//   The adder 0x975B50 / 0x976A20 (list, vector of entries, blink) makes a row for each entry that has none, at the end, and arranges.
//   The remover 0x973000 / 0x973ED0 (list, entry) closes the entry's page when it is open, deletes its row, arranges, and marks the entry
//   ended in the tutorial manager's own list when it is in there. The row's X, the page's Dismiss and the page's FINISH all end in it.
//   Nobody but the tutorial manager frees an entry, and only the ones in its own lists. The list's clear (a load, the return to the title)
//   and the options (tutorials off, RESET TUTORIALS) delete rows only. The manager's state file (__tutorials.data) holds numbers of
//   entries in its own lists. So the four entries here live as long as the game, are never given to the manager, and are laid in again
//   whenever the list was emptied.
//   Switching the tutorials on puts Kenshi's own rows back only into an empty list; switching them off empties it, and nothing is laid
//   in while they are off, so the mod's rows never stand in that way.
#include <string>
#include <mygui/MyGUI_Gui.h>
#include <mygui/MyGUI_Widget.h>
#include <mygui/MyGUI_LayerManager.h>
#include <windows.h>
#include "tips.h"
#include "addresses.h"
#include "hooks.h"
#include "coop_log.h"
#include "config.h"   /* ConfigDataDir */
#include "u8file.h"
#include "store.h"    /* HandSaveBlocked, EngineWritesBlocked */
#include "soak.h"     /* GameplayRunning */
#include "ping.h"     /* ChatKeyName */
#include "ui.h"       /* UiDriveCommand - the TEST-ONLY lever's click */
#include "../common/tips.h"
#include "../common/playerstab.h"   /* EscapeHash */

namespace coop {
namespace {

unsigned long long kTipEntryCtorRva = 0; AddrReg kTipEntryCtorRva_reg("TutorialEntry_ctor", &kTipEntryCtorRva, kAddrUseCallOnly);
unsigned long long kTipPageCtorRva = 0;  AddrReg kTipPageCtorRva_reg("TutorialPage_ctor", &kTipPageCtorRva, kAddrUseCallOnly);
unsigned long long kTipAddRva = 0;       AddrReg kTipAddRva_reg("TutorialList_add", &kTipAddRva, kAddrUseCallOnly);
unsigned long long kTipRemoveRva = 0;    AddrReg kTipRemoveRva_reg("TutorialList_remove", &kTipRemoveRva);   /* hooked */
unsigned long long kTipArrangeRva = 0;   AddrReg kTipArrangeRva_reg("TutorialList_arrange", &kTipArrangeRva, kAddrUseCallOnly);
unsigned long long kTipListRva = 0;      AddrReg kTipListRva_reg("TutorialListGlobal", &kTipListRva);

typedef void* (*EntryCtorFn)(void* self);
typedef void* (*PageCtorFn)(void* self, const std::string& text, bool skippable);
typedef void  (*AddFn)(void* list, const void* entries, bool blink);
typedef void  (*RemoveFn)(void* list, void* entry);
typedef void  (*ArrangeFn)(void* list);

const int kListRowsFirst = 0x130, kListRowsEnd = 0x138, kListOpen = 0x128, kListOn = 0x191;
const int kMapBuckets = 0x168, kMapSize = 0x170, kMapTable = 0x188;
const int kNodeEntry = 0x10, kNodeRow = 0x18;
const int kEntryNumber = 0x08, kEntryTitle = 0x10, kEntryPages = 0x40, kEntryPageCount = 0x48, kEntryPageRoom = 0x50;
const int kPageText = 0x08;
const int kMaxRows = 256;
const DWORD kLookMs = 250;

RemoveFn orig_remove = 0;
int g_hook = 0;                          /* 1 = the tips are possible */
int g_off = 0;                           /* a fault or a list of another shape: none for the rest of this run */
volatile LONG g_ownRemove = 0;           /* the mod itself is taking its rows out */
volatile LONG g_closedNow[tips::kCount]; /* a tip's row was removed by the player, not written yet */
tips::Closed g_closed;
int g_cfgRead = 0;
int g_built = 0;
bool g_laid = false;                     /* laid in since the last time they were taken out */
bool g_saidNone = false;                 /* this world: the line for "nothing to lay in" is written */
bool g_saidOff = false;                  /* this world: the line for "tutorials are off" is written */
DWORD g_lookedAt = 0;
unsigned long g_lastCode = 0;

/* the entries and their one page each: made once by the game's constructors, never freed, so nothing dangles behind a cleared list */
__declspec(align(16)) char g_entry[tips::kCount][0x90];
__declspec(align(16)) char g_page[tips::kCount][0x40];
void* g_pages[tips::kCount][1];

std::string N(long long v) { char b[32]; _snprintf(b, 31, "%lld", v); b[31] = 0; return b; }
int Filter(unsigned long code) { g_lastCode = code; return EXCEPTION_EXECUTE_HANDLER; }

int TipOfEntry(const void* entry)
{
    for (int i = 0; i < tips::kCount; ++i) if (entry == (const void*)g_entry[i]) return i;
    return -1;
}

/* THE HOOK (the main thread's clicks, and the engine's own ends): only takes note; the file is written by the next tick */
void detour_remove(void* list, void* entry)
{
    if (g_built != 0 && ::InterlockedCompareExchange(&g_ownRemove, 0, 0) == 0)
    {
        const int i = TipOfEntry(entry);
        if (i >= 0) ::InterlockedExchange(&g_closedNow[i], 1);
    }
    orig_remove(list, entry);
}

/* ---- the engine calls and reads: each in a guarded function with no local object that has a destructor ---- */
struct List
{
    void* list;
    int   on;
    int   rows;
    void* open;
    void* row[kMaxRows];     /* from the top */
    void* entry[kMaxRows];   /* the entry of that row */
};
enum { kReadOk = 1, kReadNone = 0, kReadFault = -1, kReadShape = -2 };
int ReadList(List* s)
{
    __try
    {
        s->list = 0; s->on = 0; s->rows = 0; s->open = 0;
        char* const g = *(char* const*)AddrAbs(kTipListRva);
        if (g == 0) return kReadNone;
        s->list = g;
        s->on = *(const unsigned char*)(g + kListOn) != 0 ? 1 : 0;
        s->open = *(void* const*)(g + kListOpen);
        void** const first = *(void** const*)(g + kListRowsFirst);
        void** const end = *(void** const*)(g + kListRowsEnd);
        const unsigned long long size = *(const unsigned long long*)(g + kMapSize);
        if (end < first || (size_t)(end - first) > (size_t)kMaxRows || size != (unsigned long long)(end - first)) return kReadShape;
        const int n = (int)(end - first);
        for (int r = 0; r < n; ++r) { s->row[r] = first[r]; s->entry[r] = 0; }
        if (n > 0)
        {
            void** const table = *(void** const*)(g + kMapTable);
            const unsigned long long buckets = *(const unsigned long long*)(g + kMapBuckets);
            if (table == 0 || buckets == 0 || buckets > 0x100000ull) return kReadShape;
            int seen = 0;
            for (char* node = (char*)table[buckets]; node != 0; node = *(char**)node)
            {
                if (++seen > n) return kReadShape;
                void* const row = *(void**)(node + kNodeRow);
                for (int r = 0; r < n; ++r) if (s->row[r] == row) { s->entry[r] = *(void**)(node + kNodeEntry); break; }
            }
            for (int r = 0; r < n; ++r) if (s->entry[r] == 0) return kReadShape;
        }
        s->rows = n;
        return kReadOk;
    }
    __except (Filter(GetExceptionCode())) { return kReadFault; }
}
/* 1 made, 0 the entry is not the shape above, -1 a fault. The page is made with an empty text, so the words' memory is this module's
   alone (TextPod) and never the game's. */
int BuildPod(int i, const std::string* empty, const char* title)
{
    __try
    {
        char* const e = g_entry[i];
        ((EntryCtorFn)AddrAbs(kTipEntryCtorRva))(e);
        if (*(const int*)(e + kEntryNumber) != -1 || *(const unsigned long long*)(e + kEntryPageCount) != 0) return 0;
        ((PageCtorFn)AddrAbs(kTipPageCtorRva))(g_page[i], *empty, true);
        ((std::string*)(e + kEntryTitle))->assign(title);
        g_pages[i][0] = g_page[i];
        *(void***)(e + kEntryPages) = g_pages[i];
        *(unsigned long long*)(e + kEntryPageCount) = 1;
        *(unsigned long long*)(e + kEntryPageRoom) = 1;
        return 1;
    }
    __except (Filter(GetExceptionCode())) { return -1; }
}
int TextPod(int i, const std::string* text)
{
    __try { ((std::string*)(g_page[i] + kPageText))->assign(text->data(), text->size()); return 1; }
    __except (Filter(GetExceptionCode())) { return -1; }
}
int AddPod(void* list, void** entries, int n)
{
    void** v[3] = { entries, entries + n, entries + n };   /* the vector's first / end / room, all the adder reads */
    __try { ((AddFn)AddrAbs(kTipAddRva))(list, v, false); return 1; }
    __except (Filter(GetExceptionCode())) { return -1; }
}
int OrderPod(void* list, void* const* rows, int n)
{
    __try
    {
        void** const first = *(void** const*)((char*)list + kListRowsFirst);
        for (int r = 0; r < n; ++r) first[r] = rows[r];
        ((ArrangeFn)AddrAbs(kTipArrangeRva))(list);
        return 1;
    }
    __except (Filter(GetExceptionCode())) { return -1; }
}
/* Takes out the tips that a good read of the list paired with a row, and no other: the remover asks the map whether an entry has a row,
   but never whether the row stands in the vector - for a row that is only in the map it would move the memory behind the list. */
int RemovePod(void* list, const bool* there)
{
    int r = 1;
    ::InterlockedExchange(&g_ownRemove, 1);
    __try { for (int i = 0; i < tips::kCount; ++i) if (there[i]) orig_remove(list, g_entry[i]); }
    __except (Filter(GetExceptionCode())) { r = -1; }
    ::InterlockedExchange(&g_ownRemove, 0);
    return r;
}

/* ---- tips.cfg: beside player.cfg in the data folder, written whole through a temp file and a rename ---- */
std::string CfgPath()
{
    std::string d = ConfigDataDir();
    if (d.empty()) return std::string();
    const char c = d[d.size() - 1];
    if (c != '\\' && c != '/') d += '\\';
    return d + "tips.cfg";
}
void CfgLoad()
{
    if (g_cfgRead != 0) return;
    g_cfgRead = 1;
    const std::string path = CfgPath();
    if (path.empty()) return;
    HANDLE h = U8CreateFile(path.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return;   /* none closed yet */
    char buf[1024];
    DWORD got = 0;
    const BOOL ok = ::ReadFile(h, buf, (DWORD)sizeof(buf), &got, 0);
    ::CloseHandle(h);
    if (!ok) { ErrorLog("[TIPS] tips.cfg could not be read - no tip counts as closed"); return; }
    g_closed = tips::Parse(std::string(buf, (size_t)got));
}
bool CfgSave()
{
    const std::string path = CfgPath();
    if (path.empty()) return false;
    const std::string tmp = path + ".new", body = tips::Format(g_closed);
    HANDLE h = U8CreateFile(tmp.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    const BOOL ok = ::WriteFile(h, body.data(), (DWORD)body.size(), &wrote, 0);
    ::FlushFileBuffers(h);
    ::CloseHandle(h);
    if (ok && wrote == (DWORD)body.size() && U8MoveFileEx(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    U8DeleteFile(tmp.c_str());
    return false;
}

/* ---- the work ---- */
void There(const List& s, bool* there);
void TurnOff(const std::string& why)
{
    g_off = 1;
    char code[32];
    _snprintf(code, 31, "0x%08lX", g_lastCode); code[31] = 0;
    std::string s = "[TIPS] off for the rest of this run: " + why + (g_lastCode != 0 ? std::string(" (code ") + code + ")" : std::string());
    if (g_laid && g_built != 0)
    {
        static List now;   /* too large for the stack of a frame; the main thread only */
        if (ReadList(&now) != kReadOk) s += "; the tips stay where they are - the list does not read whole";
        else
        {
            bool there[tips::kCount];
            There(now, there);
            s += RemovePod(now.list, there) == 1 ? "; the tips were taken out" : "; taking the tips out faulted too";
        }
    }
    g_laid = false;
    ErrorLog(s);
}
/* the list read; false = nothing to do now (no list) or the tips were turned off */
bool Read(List* s)
{
    const int r = ReadList(s);
    if (r == kReadOk) return true;   /* s->list holds the list, or 0, whatever the answer */
    if (r == kReadFault) TurnOff("Kenshi's tutorial list could not be read");
    else if (r == kReadShape) TurnOff("Kenshi's tutorial list is not the shape this mod knows");
    return false;
}
void There(const List& s, bool* there)
{
    for (int i = 0; i < tips::kCount; ++i) there[i] = false;
    for (int r = 0; r < s.rows; ++r) { const int i = TipOfEntry(s.entry[r]); if (i >= 0) there[i] = true; }
}
std::string g_builtKey;   /* the chat key named in the entries' texts */
/* the entries made (once), their page texts set for the chat key of now */
bool Build()
{
    const std::string now = ChatKeyName();   /* Kenshi's Controls page, row Chat */
    const std::string key = playerstab::EscapeHash(now);
    for (int i = 0; i < tips::kCount; ++i)
    {
        const std::string text = tips::Text(i, key), empty;
        int r = g_built != 0 ? 1 : BuildPod(i, &empty, tips::Title(i));
        if (r == 1) r = TextPod(i, &text);
        if (r == 1) continue;
        TurnOff(r == 0 ? "a tutorial entry is not the shape this mod knows" : "making a tutorial entry faulted");
        return false;
    }
    g_built = 1;
    g_builtKey = now;
    return true;
}
/* the tips' rows moved below every other row: 0 = they stood there, 1 = moved, -1 = a fault, the tips are off */
int ToBottom(const List& s)
{
    int tipOf[kMaxRows], order[kMaxRows];
    void* rows[kMaxRows];
    for (int r = 0; r < s.rows; ++r) tipOf[r] = TipOfEntry(s.entry[r]);
    if (tips::Order(tipOf, s.rows, order) == 0) return 0;
    for (int k = 0; k < s.rows; ++k) rows[k] = s.row[order[k]];
    if (OrderPod(s.list, rows, s.rows) == 1) return 1;
    TurnOff("arranging Kenshi's tutorial list faulted");
    return -1;
}
void TakeOut(const char* why)
{
    if (!g_laid) return;
    static List s;   /* too large for the stack of a frame; the main thread only */
    if (!Read(&s)) { g_laid = false; return; }
    bool there[tips::kCount];
    There(s, there);
    int n = 0;
    for (int i = 0; i < tips::kCount; ++i) if (there[i]) ++n;
    if (n > 0 && RemovePod(s.list, there) != 1) { g_laid = false; TurnOff("taking the tips out faulted"); return; }
    g_laid = false;
    DebugLog("[TIPS] taken out (" + std::string(why) + "): " + N(n) + " row(s)" + (n == 0 ? " - the game had emptied its list already" : ""));
}
void LayIn()
{
    static List s;   /* as above */
    if (!Read(&s)) return;
    CfgLoad();
    if (s.on == 0)
    {
        if (!g_saidOff) DebugLog("[TIPS] none shown: Kenshi's tutorials are switched off");
        g_saidOff = true;
        return;
    }
    g_saidOff = false;
    bool there[tips::kCount];
    There(s, there);
    const std::string chatKey = ChatKeyName();
    if (g_built != 0 && !chatKey.empty() && chatKey != g_builtKey)   /* the player gave the chat another key */
    {
        if (!Build()) return;
        DebugLog("[TIPS] the chat tip names the key " + chatKey);
    }
    tips::Closed out = g_closed;
    if (chatKey.empty()) out.on[tips::kChat] = true;   /* the chat has no key: its tip has nothing true to say */
    int which[tips::kCount];
    const int n = tips::ToLay(true, out, there, which);
    if (n == 0)
    {
        if (!g_laid && !g_saidNone) DebugLog("[TIPS] laid in 0; skipped as closed before: " + tips::ClosedTitles(g_closed));
        g_saidNone = true;
        if (ToBottom(s) == 1) DebugLog("[TIPS] moved below the row(s) Kenshi added since: " + N(s.rows) + " row(s) in all");
        return;
    }
    if (!Build()) return;
    void* entries[tips::kCount];
    for (int k = 0; k < n; ++k) entries[k] = g_entry[which[k]];
    g_laid = true;   /* from here on there may be rows to take out */
    if (AddPod(s.list, entries, n) != 1) { TurnOff("laying the tips in faulted"); return; }
    const int kenshis = s.rows;
    if (!Read(&s)) return;
    There(s, there);
    for (int k = 0; k < n; ++k)
        if (!there[which[k]]) { TurnOff("Kenshi's tutorial list did not take a tip"); return; }
    if (ToBottom(s) < 0) return;
    DebugLog("[TIPS] laid in " + N(n) + " below " + N(kenshis) + " row(s); skipped as closed before: " + tips::ClosedTitles(g_closed));
}
void KeepClosed()
{
    for (int i = 0; i < tips::kCount; ++i)
    {
        if (::InterlockedExchange(&g_closedNow[i], 0) == 0) continue;
        g_closed.on[i] = true;
        const bool ok = CfgSave();
        const std::string line = std::string("[TIPS] closed by the player: '") + tips::Title(i) + "' - "
                                 + (ok ? "stays away on this PC (tips.cfg)" : "stays away until the game is closed (tips.cfg could not be written)");
        if (ok) DebugLog(line); else ErrorLog(line);
    }
}
void TickBody()
{
    KeepClosed();
    const DWORD now = ::GetTickCount();
    if (now - g_lookedAt < kLookMs) return;
    g_lookedAt = now;
    const bool running = GameplayRunning(), mp = HandSaveBlocked(), loading = EngineWritesBlocked();
    if (tips::Wanted(running, mp, loading)) LayIn();
    else if (tips::Unwanted(running, mp, loading)) TakeOut("not a multiplayer world");
}

}   /* namespace */

void InstallTips()
{
    if (kTipEntryCtorRva == 0 || kTipPageCtorRva == 0 || kTipAddRva == 0 || kTipRemoveRva == 0 || kTipArrangeRva == 0 || kTipListRva == 0)
    {
        ErrorLog("[TIPS] a row of Kenshi's tutorial list is not in the address table - no tips are shown");
        return;
    }
    if (AddHook((void*)AddrAbs(kTipRemoveRva), (void*)&detour_remove, (void**)&orig_remove) != SUCCESS)
    {
        ErrorLog("[TIPS] TutorialList_remove AddHook FAILED - no tips are shown");
        return;
    }
    g_hook = 1;
}

void TipsTick()
{
    if (g_hook != 1 || g_off != 0) return;
    try { TickBody(); }
    catch (...) { TurnOff("a C++ exception in the tips' frame work"); }
}

void TipsTitleTick()
{
    if (g_hook != 1 || g_off != 0) return;
    try
    {
        KeepClosed();
        TakeOut("the world was left");
        g_saidNone = false;
        g_saidOff = false;
    }
    catch (...) { TurnOff("a C++ exception in the tips' title work"); }
}

#ifdef SW_DEV_BUILD
namespace {
/* an entry's title, cut at cap; "" when it cannot be read */
void TitlePod(const void* entry, char* out, int cap)
{
    out[0] = 0;
    __try
    {
        const char* const s = (const char*)entry + kEntryTitle;
        const unsigned long long len = *(const unsigned long long*)(s + 0x10), room = *(const unsigned long long*)(s + 0x18);
        const char* const p = room >= 16 ? *(const char* const*)s : s;
        int n = 0;
        for (; n < cap - 1 && (unsigned long long)n < len; ++n) out[n] = p[n];
        out[n] = 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; }
}
std::string TitleOf(const void* entry) { char b[96]; TitlePod(entry, b, 96); return b; }
const int kRowNameButton = 0xA0, kRowCloseButton = 0xA8;
/* the middle of a row's button on the screen, when the mouse would hit that button there */
__declspec(noinline) int ButtonSpotInner(const void* row, int at, int* x, int* y)
{
    MyGUI::Widget* const b = *(MyGUI::Widget* const*)((const char*)row + at);
    MyGUI::LayerManager* const lm = MyGUI::LayerManager::getInstancePtr();
    if (b == 0 || lm == 0) return 0;
    const MyGUI::IntCoord c = b->getAbsoluteCoord();
    *x = c.left + c.width / 2;
    *y = c.top + c.height / 2;
    int depth = 0;
    for (MyGUI::Widget* p = lm->getWidgetFromPoint(*x, *y); p != 0 && depth < 80; p = p->getParent(), ++depth) if (p == b) return 1;
    return 0;
}
int ButtonSpot(const void* row, int at, int* x, int* y)
{
    __try { return ButtonSpotInner(row, at, x, y); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
std::string CommandBody(const std::string& args)
{
    const size_t sp = args.find(' ');
    const std::string what = args.substr(0, sp), rest = sp == std::string::npos ? std::string() : args.substr(sp + 1);
    if (what == "forget" && rest.empty())
    {
        g_cfgRead = 1;
        g_closed = tips::Closed();
        g_saidNone = false;
        const bool ok = CfgSave();
        DebugLog(std::string("[TIPS] the closed tips are forgotten") + (ok ? " (tips.cfg)" : " for this run only (tips.cfg could not be written)"));
        return "ok tips forget";
    }
    static List s;
    const int r = ReadList(&s);
    if (r != kReadOk) return "error tips: Kenshi's tutorial list was not read (" + N(r) + ")";
    if (what == "list" && rest.empty())
    {
        std::string line = "[TIPS] list: " + N(s.rows) + " row(s), tutorials " + (s.on != 0 ? "on" : "off") + ", open " + (s.open != 0 ? "'" + TitleOf(s.open) + "'" : std::string("none"));
        int mine = 0;
        for (int k = 0; k < s.rows; ++k)
        {
            const bool own = TipOfEntry(s.entry[k]) >= 0;
            if (own) ++mine;
            line += " | " + N(k + 1) + " '" + TitleOf(s.entry[k]) + "'" + (own ? " (the mod's)" : "");
        }
        DebugLog(line);
        return "ok tips list rows=" + N(s.rows) + " own=" + N(mine);
    }
    if (what == "x" || what == "open")
    {
        int k = atoi(rest.c_str());   /* a row's number from the top, or one of the mod's by its word in tips.cfg */
        for (int i = 0; i < tips::kCount; ++i)
            if (rest == tips::Word(i)) for (int r2 = 0; r2 < s.rows; ++r2) if (TipOfEntry(s.entry[r2]) == i) k = r2 + 1;
        if (k < 1 || k > s.rows) return "error tips " + what + ": no row " + rest + " (the list has " + N(s.rows) + ")";
        int x = 0, y = 0;
        if (ButtonSpot(s.row[k - 1], what == "x" ? kRowCloseButton : kRowNameButton, &x, &y) != 1) return "error tips " + what + ": the mouse would not hit row " + N(k);
        DebugLog("[TIPS] " + what + " row " + N(k) + " '" + TitleOf(s.entry[k - 1]) + "' - a click at " + N(x) + "," + N(y));
        return (UiDriveCommand("uiclick", "point:" + N(x) + "," + N(y)) ? "ok tips " : "error tips refused ") + what + " " + N(k);
    }
    return "error tips usage: tips list | x <row or word> | open <row or word> | forget";
}
}   /* namespace */
std::string TipsCommand(const std::string& args)
{
    if (g_hook != 1) return "error tips: not set up";
    if (g_off != 0) return "error tips: off after a fault";
    try { return CommandBody(args); }
    catch (...) { return "error tips threw"; }
}
#endif

}   /* namespace coop */

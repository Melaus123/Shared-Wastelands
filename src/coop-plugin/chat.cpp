// chat.cpp - IN-GAME TEXT CHAT, as version A of build/pages/chatwindow/index.html shows it.
//
// WHAT THE PLAYER SEES. The chat has no box. The chat key (row "Chat" on Kenshi's Controls page: Enter until changed; in a world, with
// no text box focused, no pause menu and no modal window up) opens it: the messages, each row on a dark strip, and under them one row,
// [ EVERYONE v ] (the who-to button, as wide as its words) and [ type a message or /help... ] to the right edge. While the mouse is
// over the chat's rectangle - or during a drag, with the who-to list or CHAT OPTIONS open (chatwire::BarShows) - a thin bar (CHAT,
// OPTIONS, X) stands over the messages and an even ground lies behind them; the chat is dragged by the bar and resized at its
// bottom-right corner. Their room is always kept, so they come and go without moving anything. While they do not show, the messages
// and the bar's room take no clicks and no wheel: those are the game's. The wheel over the messages scrolls them while the chat is open.
// Enter sends and closes; Esc closes without sending and the pause menu does
// not open (ui.cpp detour_pauseMenuShow asks ChatTakesEscape first). Tab steps EVERYONE -> MY FACTION -> the last player
// messaged -> EVERYONE. The up and down arrows bring back this player's own last sent lines (chatrecall.h; never one that may hold a
// password). The who-to button opens a list with a search line; clicking a player's name on a chat line sets the who-to to that
// player; the PLAYERS tab's MESSAGE button opens the chat with its selected player set. A talk line's name is gold, the words round it
// white (everyone), green (faction) or pink (private); the who-to word and the typed text have the colour the message will have. Closed,
// only the messages (on their strips) stay, exactly where they were, each fading after 10 seconds; nothing of them takes a click.
// A message that cannot go leaves a grey line and the typed text in the box.
//
// THE PLACE. Until the player drags or resizes the chat it stands just above Kenshi's character panel, whose top edge is read off the
// screen (PanelTop) twice a second: it goes up at once when the panel would be under it, and down again only while nothing of it
// shows. Place, size and opacity are kept in chat.cfg in the data folder, with whether the player chose the place.
//
// OPTIONS AND SOUNDS. The bar's OPTIONS button opens CHAT
// OPTIONS, a Kenshi_WindowC with one row per message kind - its label at the left, a Kenshi_TickBoxSkin tick box at the right -
// then OPACITY with its slider (how dark the strips and the ground are; the strips never go), and CLOSE. A received message plays its kind's sound (chatwire::SoundToPlay: every kind Prospect_Click, owner 2026-10-17) when that kind's tick is on and the chat is closed; there is no rate limit. The game's own interface
// clicks are posted the same way: AK::SoundEngine::PostEvent(event, object 0x6E, ...) - table row SoundPostEvent (1.0.65
// 0xA860C0, 1.0.68 0xA86F90; e.g. the game's Prospect_Click at 1.0.65 0x720E07). The three switches are kept in chat.cfg
// (sound_everyone, sound_faction, sound_direct), read apart from the window's keys so a damaged place never loses them.
//
// THE ROAD. A message is one kInnerChat (src/common/chatwire.h) through the world server's relay - everyone by route WORLD, a
// player by route SLOT, a faction as one SLOT copy to each other member in the world. The server stamps the sender's slot; the
// name shown is this game's own name for that slot. "X joined / left the world." come from this game's own copy of who is in
// the world, diffed every half second; the first look after entering the world, and the first after this game's own link to
// the world server comes back, only take note. A message goes only with the link up and the world's player list known (a
// faction of one needs neither). A received line is kept only when it is this game's: a faction line from a member of this
// player's faction, a private line naming this game's slot, and at most 5 lines a second from any one player.
//
// LOGS: counts, kinds and slots only - never a typed or received word.
//
// THE RULES OF ui.cpp HOLD HERE: no widget pointer is kept across frames (every widget is found by name, every name starts
// "SWChat" and holds no '_'); click and key handlers only write interlocked values that the tick reads; every MyGUI call runs
// behind an SEH frame with no C++ object in it (C2712); a memory fault, or the third C++ throw, takes the chat down for the rest
// of the process after removing whatever of it is on screen.

#include "coop_log.h"
#include <mygui/MyGUI_Gui.h>
#include <mygui/MyGUI_Widget.h>
#include <mygui/MyGUI_Button.h>
#include <mygui/MyGUI_TextBox.h>
#include <mygui/MyGUI_EditBox.h>
#include <mygui/MyGUI_ScrollView.h>
#include <mygui/MyGUI_ScrollBar.h>
#include <mygui/MyGUI_Window.h>
#include <mygui/MyGUI_InputManager.h>
#include <mygui/MyGUI_RenderManager.h>
#include <mygui/MyGUI_KeyCode.h>
#include <string>
#include <vector>
#include <map>
#include <cstdlib>
#include <cstdio>
#include "chat.h"
#include "admin.h"                         /* AdminTyped: a slash line is a command, never chat */
#include "../common/adminauth.h"           /* SlashLine */
#include "ui.h"                           /* UiPauseMenuVisible, UiMenuCommand */
#include "store.h"                         /* StoreSendLive, StoreLiveReady, StoreMySlot, StoreRosterSlotInWorld, StoreWorldPlayerCount */
#include "team.h"                          /* TeamMatesOfMine, TeamPlayerName */
#include "playerstab.h"                    /* PlayersTabPlayerWords */
#include "config.h"                        /* ConfigDataDir, ConfigFilePlayerName */
#include "soak.h"                          /* GameplayRunning */
#include "addresses.h"                     /* AddrReg, AddrAbs, AddrOk: the SoundPostEvent row */
#include "../common/chatwire.h"
#include "../common/liverelay.h"           /* kInnerChat */
#include "../common/liveenvelope.h"        /* kRouteWorld, kRouteSlot */
#include "../common/arrivals.h"            /* mparrive::InWorldDiff */
#include "../common/bugreport.h"           /* coopbug::CaptionToPlain */
#include "../common/playerstab.h"          /* playerstab::EscapeHash */
#include "../common/slotwire.h"            /* coopslot::PlaceholderName */
#include "../common/pingwire.h"          /* T-1393: a ping's chat words */
#include "modkeyread.h"                    /* the chat key, as the player has bound it */
#include "../common/chatrecall.h"         /* the player's own last sent lines, for the arrows */
#include "../common/chatlink.h"           /* CHATLINK: item links - the words, the colours, the bytes */
#include "items.h"                        /* CHATLINK: ItemLinkUnderMouse - the item under the mouse */

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include "u8file.h"

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlEnterOpenSwallowed;   /* [CHAT] the Enter that */
static swlogbudget::Gate s_rlLinkMiss;   /* [CHAT] link click */
static swlogbudget::Gate s_rlPlace;   /* [CHAT] place above */

namespace coop {

namespace {

/* the widgets: one name each, all "SWChat..." */
const char* const kBg       = "SWChatBg";         /* what lies behind: a root under the chat's own, holding the two even fills */
const char* const kGround   = "SWChatGround";     /* the fill behind the messages */
const char* const kBarBg    = "SWChatBarGround";  /* the fill behind the bar */
const char* const kRoot     = "SWChatRoot";
const char* const kHead     = "SWChatHead";       /* the bar: CHAT, OPTIONS, X; dragging it moves the chat */
const char* const kTitle    = "SWChatTitle";
const char* const kClose    = "SWChatClose";
const char* const kView     = "SWChatLines";
const char* const kCanvas   = "SWChatCanvas";
const char* const kToBtn    = "SWChatToBtn";
const char* const kEdit     = "SWChatEdit";
const char* const kHint     = "SWChatHint";
const char* const kOpLbl    = "SWChatOpacityLabel";
const char* const kOpBar    = "SWChatOpacity";
const char* const kGrip     = "SWChatGrip";
const char* const kMeasure  = "SWChatMeasure";
const char* const kPop      = "SWChatToList";
const char* const kPopEdit  = "SWChatToSearch";
const char* const kPopHint  = "SWChatToSearchHint";
const char* const kPopRows  = "SWChatToRows";
const char* const kOptBtn   = "SWChatOptionsBtn";  /* the bar's OPTIONS */
const char* const kOpt      = "SWChatOptions";     /* the CHAT OPTIONS window */
const char* const kOptClose = "SWChatOptionsClose";
const char* const kOptLbl[3]  = { "SWChatOptLabel0", "SWChatOptLabel1", "SWChatOptLabel2" };   /* by chatwire::Kind */
const char* const kOptTick[3] = { "SWChatOptTick0", "SWChatOptTick1", "SWChatOptTick2" };

const int kPad = 8;
const int kCtlH = 30;

/* ---- the clock: GetTickCount carried past its 49-day wrap ---- */
long long NowMs()
{
    static DWORD last = 0;
    static long long high = 0;
    const DWORD t = ::GetTickCount();
    if (t < last) high += 0x100000000LL;
    last = t;
    return high + (long long)t;
}
std::string N(long long v) { char b[32]; _snprintf(b, 31, "%lld", v); b[31] = 0; return std::string(b); }
int Clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* ---- what the player pressed: written by the handlers, taken by the tick ---- */
enum { kActNone = 0, kActClose = 2, kActToList = 3, kActSearchPick = 4, kActAccept = 5, kActOptions = 6, kActOptClose = 7 };   /* kActAccept: Enter in the typing line; kActOptions: OPTIONS; kActOptClose: CHAT OPTIONS' CLOSE */
volatile LONG g_act = kActNone;
volatile LONG g_esc = 0;          /* an ESC meant for the open window */
volatile LONG g_tabN = 0;         /* Tab presses while typing */
volatile LONG g_recallN = 0;      /* arrow presses while typing: up minus down */
volatile LONG g_wheelN = 0;       /* wheel turns over a clickable name on a message: up minus down */
volatile LONG g_uiUp = 0;         /* the window is open: ESC is the chat's */
volatile LONG g_off = 0;          /* the chat took itself down after a fault */
volatile LONG g_escTook = 0;      /* pause-menu shows refused while the window was open */
volatile LONG g_pickHas = 0, g_pickTo = 0, g_pickWhy = 0;   /* a TO picked: 1 from the list, 2 a clicked name */
volatile LONG g_openReq = 0, g_openSlot = -1;              /* the PLAYERS tab's MESSAGE */
volatile LONG g_drag = 0, g_dragSerial = 0, g_pressX = 0, g_pressY = 0, g_dragX = 0, g_dragY = 0, g_released = 0;   /* 1 move, 2 size */
volatile LONG g_opNew = -1;       /* the slider's new position, -1 none */
volatile LONG g_searchDirty = 0;
volatile LONG g_escHold = 0;      /* the window closed on an ESC: that ESC's pause-menu show is still refused (EscHoldOn) */
volatile LONG g_escClosedTick = 0;
const DWORD kEscHoldMs = 500;
volatile LONG g_tickFlip[3] = { 0, 0, 0 };   /* clicks on CHAT OPTIONS' tick boxes, by chatwire::Kind, taken by the tick */
volatile LONG g_soundOff = 0;                /* the sound call faulted once: no message sound for the rest of the process */

void OnAccept(MyGUI::EditBox*)       { ::InterlockedExchange(&g_act, kActAccept); }
void OnClose(MyGUI::Widget*)         { ::InterlockedExchange(&g_act, kActClose); }
void OnToBtn(MyGUI::Widget*)         { ::InterlockedExchange(&g_act, kActToList); }
void OnOptBtn(MyGUI::Widget*)        { ::InterlockedExchange(&g_act, kActOptions); }
void OnOptClose(MyGUI::Widget*)      { ::InterlockedExchange(&g_act, kActOptClose); }
void OnTick0(MyGUI::Widget*)         { ::InterlockedIncrement(&g_tickFlip[0]); }
void OnTick1(MyGUI::Widget*)         { ::InterlockedIncrement(&g_tickFlip[1]); }
void OnTick2(MyGUI::Widget*)         { ::InterlockedIncrement(&g_tickFlip[2]); }
void OnSearchAccept(MyGUI::EditBox*) { ::InterlockedExchange(&g_act, kActSearchPick); }
void OnSearchChange(MyGUI::EditBox*) { ::InterlockedExchange(&g_searchDirty, 1); }
void OnKey(MyGUI::Widget*, MyGUI::KeyCode key, MyGUI::Char)
{
    if (key == MyGUI::KeyCode::Escape) ::InterlockedExchange(&g_esc, 1);
    else if (key == MyGUI::KeyCode::Tab) ::InterlockedIncrement(&g_tabN);
}
/* the typing line's keys. The press that opened the chat, and its repeats while it is held, are not typing (modkeys::OpenPress): MyGUI
   has already put the letter in at the cursor when it tells us, so it is taken out again here, before anything is drawn. */
modkeys::OpenPress g_openPress;
long long g_openLetters = 0;
void OnLineKey(MyGUI::Widget* w, MyGUI::KeyCode key, MyGUI::Char c)
{
    if (!g_openPress.Takes((unsigned)key.getValue()))
    {
        if (key == MyGUI::KeyCode::ArrowUp) ::InterlockedIncrement(&g_recallN);
        else if (key == MyGUI::KeyCode::ArrowDown) ::InterlockedDecrement(&g_recallN);
        else OnKey(w, key, c);
        return;
    }
    MyGUI::EditBox* e = w != 0 ? w->castType<MyGUI::EditBox>(false) : 0;
    if (e == 0 || c < 32 || e->getTextLength() == 0) return;
    const size_t at = e->getTextCursor();
    if (at == 0) return;
    e->eraseText(at - 1, 1);
    ++g_openLetters;
}
void OnLineKeyUp(MyGUI::Widget*, MyGUI::KeyCode key) { g_openPress.Released((unsigned)key.getValue()); }
void PickFrom(MyGUI::Widget* w, const char* key, LONG why)
{
    if (w == 0) return;
    const std::string& s = w->getUserString(key);
    if (s.empty()) return;
    ::InterlockedExchange(&g_pickTo, (LONG)atoi(s.c_str()));
    ::InterlockedExchange(&g_pickWhy, why);
    ::InterlockedExchange(&g_pickHas, 1);
}
void OnPickRow(MyGUI::Widget* w)   { PickFrom(w, "to", 1); }
void OnNameClick(MyGUI::Widget* w) { PickFrom(w, "slot", 2); }
void OnNameWheel(MyGUI::Widget*, int rel) { if (rel > 0) ::InterlockedIncrement(&g_wheelN); else if (rel < 0) ::InterlockedDecrement(&g_wheelN); }
void DragStart(int left, int top, LONG kind)
{
    ::InterlockedExchange(&g_pressX, left); ::InterlockedExchange(&g_pressY, top);
    ::InterlockedExchange(&g_dragX, left);  ::InterlockedExchange(&g_dragY, top);
    ::InterlockedIncrement(&g_dragSerial);
    ::InterlockedExchange(&g_drag, kind);
}
void OnHeadPress(MyGUI::Widget*, int left, int top, MyGUI::MouseButton b) { if (b == MyGUI::MouseButton::Left) DragStart(left, top, 1); }
void OnGripPress(MyGUI::Widget*, int left, int top, MyGUI::MouseButton b) { if (b == MyGUI::MouseButton::Left) DragStart(left, top, 2); }
void OnDrag(MyGUI::Widget*, int left, int top, MyGUI::MouseButton) { ::InterlockedExchange(&g_dragX, left); ::InterlockedExchange(&g_dragY, top); }
void OnRelease(MyGUI::Widget*, int, int, MyGUI::MouseButton)
{
    if (::InterlockedExchange(&g_drag, 0) != 0) ::InterlockedExchange(&g_released, 1);
}
void OnOpacity(MyGUI::ScrollBar*, size_t pos) { ::InterlockedExchange(&g_opNew, (LONG)(pos > 100 ? 100 : pos)); }

/* ---- the chat's state: MAIN THREAD ---- */
enum { kStNone = 0, kStFeed = 1, kStOpen = 2 };
int g_st = kStNone;
chatwire::Ring g_ring;
int g_to = chatwire::kToEveryone;
int g_lastSlot = -1;              /* the last player messaged (this session only) */
chatwire::Cfg g_cfg;
int g_cfgRead = 0;
long long g_cfgDirtyMs = 0;
int g_vw = 0, g_vh = 0;
bool g_linesDirty = false, g_layoutDirty = false;
int g_builtW = -1;
bool g_over = false;              /* the bar and the ground show (chatwire::BarShows) */
bool g_overLever = false;         /* TEST-ONLY `chat over on`: they show without the mouse */
int g_panelTop = 0, g_panelTopVh = 0;   /* the panel's top edge as last read, and the screen height it was read at */
long long g_placeMs = 0;          /* when the character panel's place was last read */
chatrecall::Recall g_recall;
unsigned g_shownRgb = 0;          /* the typing line's colour as last set, 0xRRGGBB */
int g_rowH = 22;
bool g_pop = false, g_popDirty = false;
std::string g_search;
std::vector<int> g_in;            /* the other players in the world at the last look */
bool g_needSeed = true;
long long g_inMs = 0;
bool g_enterWas = false;
coop::ModKeyRead g_chatKey(modkeys::kChat);   /* the key that opens the chat: Kenshi's Controls page, row "Chat", Enter until the player changes it */
/* The box was opened by an Enter press (Enter being the chat key) and no later Enter press has been seen. The game can hand that same press to the
   typing line a frame later, once the line has the keys; taken as a send of an empty line it would close the box at once.
   While this is set, an Enter in an EMPTY typing line does nothing; the next real Enter press clears it. */
bool g_enterOpenHeld = false;
long long g_enterOpenSwallowed = 0;
long long g_fadeMs = 0;
LONG g_escSeen = 0, g_dragSeen = 0;
chatwire::Cfg g_dragFrom;
std::string g_shownTo, g_rectShown, g_partsShown;
struct Words { std::string name, faction; long long ms; bool have; Words() : ms(0), have(false) {} };
std::map<int, Words> g_words;
/* one label of a line, laid out at the canvas width it was measured for */
struct Piece
{
    int x, row, w, colour, slot; bool click; std::string text;
    int rgb;               /* CHATLINK: an item link's own colour (0xRRGGBB); -1 = the line's colour */
    chatlink::Link link;   /* CHATLINK: the link this piece shows, when rgb >= 0 (v2's click reads it) */
    Piece() : x(0), row(0), w(0), colour(0), slot(-1), click(false), rgb(-1) {}
};
std::map<long long, std::vector<Piece> > g_pieces;   /* by line seq */
int g_piecesW = -1;
long long g_softStrikes = 0;
volatile LONG g_lastCode = 0;
long long g_throwLogMs = 0;
bool g_busyPrev = true;           /* another text field had the keys, or a modal window was up, at the end of the last tick */
std::map<int, chatwire::InRate> g_inRate;   /* received lines a second, by sender */
long long g_dropBad = 0, g_dropNotMate = 0, g_dropNotMine = 0, g_dropFast = 0, g_dropLogMs = 0;
chatwire::Sounds g_sounds;        /* the three sound switches (chat.cfg), all on until the file says otherwise */
bool g_optOpen = false;           /* CHAT OPTIONS is up */
long long g_soundPlayed[3] = { 0, 0, 0 }, g_soundQuiet = 0, g_soundRefused = 0, g_soundLogMs = 0;   /* counts only */
bool g_soundNoAddrSaid = false;

/* ---- widgets ---- */
MyGUI::Widget* Find(MyGUI::Gui* gui, const char* name) { return gui->findWidgetT(std::string(name), false); }
template <class T> T* As(MyGUI::Widget* w) { return w != 0 ? w->castType<T>(false) : 0; }
MyGUI::Widget* Mk(MyGUI::Widget* parent, const char* type, const char* skin, int l, int t, int w, int h, const char* name)
{
    if (parent == 0) return 0;
    return parent->createWidgetT(std::string(type), std::string(skin), MyGUI::IntCoord(l, t, w > 1 ? w : 1, h > 1 ? h : 1),
                                 MyGUI::Align::Default, std::string(name));
}
/* a root widget of `type` on the "Info" layer (above the menus, as REPORT A BUG's window), or "Popup" when Info is unknown */
MyGUI::Widget* MkRootT(MyGUI::Gui* gui, const char* type, const char* skin, const MyGUI::IntCoord& c, const char* name)
{
    static const char* const kLayers[2] = { "Info", "Popup" };
    for (int k = 0; k < 2; ++k)
    {
        MyGUI::Widget* w = gui->createWidgetT(std::string(type), std::string(skin), c, MyGUI::Align::Default, std::string(kLayers[k]), std::string(name));
        if (w == 0) return 0;
        if (w->getLayer() != 0) return w;
        gui->destroyWidget(w);
    }
    return 0;
}
MyGUI::Widget* MkRoot(MyGUI::Gui* gui, const char* skin, const MyGUI::IntCoord& c, const char* name) { return MkRootT(gui, "Widget", skin, c, name); }
void ViewSize(int* vw, int* vh)
{
    *vw = 1280; *vh = 720;
    MyGUI::RenderManager* rm = MyGUI::RenderManager::getInstancePtr();
    if (rm != 0) { const MyGUI::IntSize& s = rm->getViewSize(); if (s.width > 0 && s.height > 0) { *vw = s.width; *vh = s.height; } }
}
MyGUI::Colour Lit() { return MyGUI::Colour(0.871f, 0.845f, 0.810f, 1.0f); }
MyGUI::Colour Dim() { return MyGUI::Colour(0.55f, 0.55f, 0.55f, 1.0f); }
MyGUI::Colour Col(int c) { const chatwire::Rgb r = chatwire::ColourRgb(c); return MyGUI::Colour(r.r, r.g, r.b, 1.0f); }
/* every caption goes through EscapeHash: a typed '#' is never read as a colour code */
void SetText(MyGUI::Widget* w, const std::string& s)
{
    MyGUI::TextBox* t = As<MyGUI::TextBox>(w);
    if (t != 0) t->setCaption(MyGUI::UString(playerstab::EscapeHash(s)));
}
void Style(MyGUI::Widget* w, const std::string& s, MyGUI::Align a, const MyGUI::Colour& c)
{
    MyGUI::TextBox* t = As<MyGUI::TextBox>(w);
    if (t == 0) return;
    SetText(w, s);
    t->setTextAlign(a);
    t->setTextColour(c);
}
bool Inside(MyGUI::Widget* w, MyGUI::Widget* top)
{
    for (int d = 0; w != 0 && d < 40; ++d, w = w->getParent()) if (w == top) return true;
    return false;
}

/* ---- names ---- */
const Words& WordsOf(int slot, long long now)
{
    Words& w = g_words[slot];
    if (!w.have || now - w.ms > 1000)
    {
        std::string n, f;
        PlayersTabPlayerWords(slot, &n, &f);
        if (n.empty()) n = coopslot::PlaceholderName(slot);
        w.name = n; w.faction = f; w.ms = now; w.have = true;
    }
    return w;
}
std::string MyName()
{
    const int me = StoreMySlot();
    std::string n = me >= 0 ? TeamPlayerName(me) : std::string();
    if (n.empty()) n = ConfigFilePlayerName();
    if (n.empty() && me >= 0) n = coopslot::PlaceholderName(me);
    return n;
}
std::string ToWords(int to, long long now)
{
    if (to == chatwire::kToEveryone) return chatwire::EveryoneWord();
    if (to == chatwire::kToFaction) return chatwire::FactionWord();
    return WordsOf(to, now).name;
}
std::string ToLog(int to)
{
    if (to == chatwire::kToEveryone) return "everyone";
    if (to == chatwire::kToFaction) return "faction";
    return "slot " + N(to);
}
const char* KindLog(int kind) { return kind == chatwire::kFaction ? "faction" : (kind == chatwire::kPrivate ? "private" : "everyone"); }
void Push(chatwire::Entry e, long long now)
{
    e.ms = now;
    g_ring.Push(e);
    g_linesDirty = true;
}
void PushGrey(int lineKind, int slot, const std::string& name, const std::string& sentence, long long now)
{
    chatwire::Entry e;
    e.lineKind = lineKind; e.slot = slot; e.name = name; e.text = sentence;
    Push(e, now);
}
/* a received line dropped: counted, and one log line at most every 5 seconds - counts and slots only */
void InDropped(long long* counter, const char* why, int slot, long long now)
{
    ++*counter;
    if (g_dropLogMs != 0 && now - g_dropLogMs < 5000) return;
    g_dropLogMs = now;
    DebugLog(std::string("[CHAT] in dropped (") + why + ") from slot " + N(slot) + " - dropped so far: malformed " + N(g_dropBad)
             + ", not a mate " + N(g_dropNotMate) + ", not for this player " + N(g_dropNotMine) + ", too fast " + N(g_dropFast));
}
/* ESC: when the window closes on one, the engine's own ESC handler (which runs after the tick) may still ask for the pause
   menu - refused while that ESC is held and for kEscHoldMs after the close */
void EscHoldStart()
{
    ::InterlockedExchange(&g_escClosedTick, (LONG)::GetTickCount());
    ::InterlockedExchange(&g_escHold, 1);
}
bool EscHoldOn()
{
    if (::InterlockedCompareExchange(&g_escHold, 0, 0) == 0) return false;
    const DWORD since = ::GetTickCount() - (DWORD)::InterlockedCompareExchange(&g_escClosedTick, 0, 0);
    if ((::GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 || since < kEscHoldMs) return true;
    ::InterlockedExchange(&g_escHold, 0);
    return false;
}

/* ---- chat.cfg: beside player.cfg in the data folder, written whole through a temp file and a rename ---- */
std::string CfgPath()
{
    std::string d = ConfigDataDir();
    if (d.empty()) return std::string();
    const char c = d[d.size() - 1];
    if (c != '\\' && c != '/') d += '\\';
    return d + "chat.cfg";
}
bool ReadSmall(const std::string& path, std::string* out)
{
    HANDLE h = U8CreateFile(path.c_str(), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return false;
    char buf[4096];
    DWORD got = 0;
    const BOOL ok = ::ReadFile(h, buf, (DWORD)sizeof(buf), &got, 0);
    ::CloseHandle(h);
    if (!ok) return false;
    out->assign(buf, (size_t)got);
    return true;
}
bool WriteSmall(const std::string& path, const std::string& body)
{
    const std::string tmp = path + ".new";
    HANDLE h = U8CreateFile(tmp.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    const BOOL ok = ::WriteFile(h, body.data(), (DWORD)body.size(), &wrote, 0);
    ::FlushFileBuffers(h);
    ::CloseHandle(h);
    if (!ok || wrote != (DWORD)body.size()) { U8DeleteFile(tmp.c_str()); return false; }
    if (!U8MoveFileEx(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { U8DeleteFile(tmp.c_str()); return false; }
    return true;
}
std::string PlaceWords(const chatwire::Cfg& c)
{
    return N(c.x) + " " + N(c.y) + " " + N(c.w) + " " + N(c.h);
}
std::string SoundWords()
{
    return "everyone=" + N(g_sounds.on[chatwire::kEveryone]) + " faction=" + N(g_sounds.on[chatwire::kFaction]) + " private=" + N(g_sounds.on[chatwire::kPrivate]);
}
void CfgLoad(int vw, int vh)
{
    if (g_cfgRead) return;
    g_cfgRead = 1;
    std::string text;
    chatwire::Cfg c;
    const std::string path = CfgPath();
    const bool read = !path.empty() && ReadSmall(path, &text);
    chatwire::SoundsParse(read ? text : std::string(), &g_sounds);   /* on their own: a damaged place keeps them */
    DebugLog("[CHAT] sounds " + SoundWords() + (read ? " (chat.cfg)" : " (no chat.cfg: all on)"));
    if (read && chatwire::CfgParse(text, &c))
    {
        const bool chosen = chatwire::PlaceChosen(c, vw, vh);
        g_cfg = chosen ? chatwire::FitRect(c, vw, vh) : chatwire::FirstRect(vw, vh, chatwire::PanelTopGuess(vh));
        g_cfg.chosen = chosen ? 1 : 0;
        g_cfg.opacity = c.opacity;
        DebugLog("[CHAT] place " + PlaceWords(g_cfg) + (chosen ? " read opacity=" : " first (chat.cfg holds no place of the player's own) opacity=") + N(g_cfg.opacity));
    }
    else
    {
        g_cfg = chatwire::FirstRect(vw, vh, chatwire::PanelTopGuess(vh));
        DebugLog("[CHAT] place " + PlaceWords(g_cfg) + " first opacity=" + N(g_cfg.opacity) + " (no chat.cfg)");
    }
}
void CfgSave()
{
    g_cfgDirtyMs = 0;
    const std::string path = CfgPath();
    if (path.empty() || !WriteSmall(path, chatwire::CfgFormat(g_cfg, g_sounds)))
    { ErrorLog("[CHAT] place " + PlaceWords(g_cfg) + " NOT saved (chat.cfg could not be written)"); return; }
    DebugLog("[CHAT] place " + PlaceWords(g_cfg) + " saved opacity=" + N(g_cfg.opacity) + " sounds " + SoundWords());
}

/* ---- the first place: above Kenshi's character panel ---- */
/* `w`'s child from one of Kenshi's layout files: its name is the layout's own, after a prefix the game puts before a '_' */
MyGUI::Widget* LayoutChild(MyGUI::Widget* w, const char* name)
{
    if (w == 0) return 0;
    const std::string want(name);
    const size_t n = w->getChildCount();
    for (size_t i = 0; i < n; ++i)
    {
        MyGUI::Widget* c = w->getChildAt(i);
        if (c == 0) continue;
        const std::string& s = c->getName();
        if (s == want) return c;
        if (s.size() > want.size() && s[s.size() - want.size() - 1] == '_' && s.compare(s.size() - want.size(), want.size(), want) == 0) return c;
    }
    return 0;
}
/* the top edge of the character panel on screen (Kenshi_MainPanel.layout): the highest of its name plate, its health panel and, while
   it shows, its bounty plate. The name plate moves up when the player unfolds the panel. false = not found, or not a place such
   a panel can have. */
bool PanelTop(MyGUI::Gui* gui, int vh, int* top)
{
    MyGUI::EnumeratorWidgetPtr roots = gui->getEnumerator();
    while (roots.next())
    {
        MyGUI::Widget* r = roots.current();
        MyGUI::Widget* ext = LayoutChild(LayoutChild(r, "InformationPanel"), "ExtendingPanel");
        MyGUI::Widget* name = LayoutChild(ext, "NamePanel");
        MyGUI::Widget* med = LayoutChild(r, "MedicalPanel");
        if (name == 0 || med == 0) continue;
        MyGUI::Widget* bounty = LayoutChild(ext, "BountyPanel");
        int t = name->getAbsoluteTop();
        if (med->getAbsoluteTop() < t) t = med->getAbsoluteTop();
        if (bounty != 0 && bounty->getInheritedVisible() && bounty->getAbsoluteTop() < t) t = bounty->getAbsoluteTop();
        if (t < vh / 4 || t > vh) return false;
        *top = t;
        return true;
    }
    return false;
}
/* the chat's place while the player has not chosen one, looked at twice a second (always when `force`: the screen's size is new):
   up at once when the panel rose, down only while nothing of the chat shows */
void PlaceTick(MyGUI::Gui* gui, long long now, bool force)
{
    if (g_cfg.chosen == 1 || ::InterlockedCompareExchange(&g_drag, 0, 0) != 0) return;
    if (!force && now - g_placeMs < 500) return;
    g_placeMs = now;
    int top = 0;
    const bool read = PanelTop(gui, g_vh, &top);
    if (read) { g_panelTop = top; g_panelTopVh = g_vh; }
    else if (g_panelTopVh == g_vh) top = g_panelTop;   /* not to be read just now: where it was last, so the chat does not jump */
    else top = chatwire::PanelTopGuess(g_vh);
    chatwire::Cfg c = chatwire::FirstRect(g_vw, g_vh, top);
    c.opacity = g_cfg.opacity;
    if (c.x == g_cfg.x && c.y == g_cfg.y && c.w == g_cfg.w && c.h == g_cfg.h) return;
    MyGUI::Widget* root = Find(gui, kRoot);
    if (!force && root != 0 && root->getVisible() && c.y > g_cfg.y) return;
    g_cfg = c;
    g_layoutDirty = true; g_linesDirty = true;
    if (const int sw_qd = QuietLogDecide(&s_rlPlace, "[CHAT] place above", 0, 0))
        RateLogOut(sw_qd, "[CHAT] place " + PlaceWords(g_cfg) + " above the character panel (its top " + N(top) + (read ? ", read off the screen)" : ", the safe measure: the panel was not found)"));
}

/* ---- building ---- */
void DropPop(MyGUI::Gui* gui)
{
    MyGUI::Widget* p = Find(gui, kPop);
    if (p != 0) gui->destroyWidget(p);
    g_pop = false;
}
void DropOpt(MyGUI::Gui* gui)
{
    MyGUI::Widget* o = Find(gui, kOpt);
    if (o != 0) gui->destroyWidget(o);
    g_optOpen = false;
}
void DropAll(MyGUI::Gui* gui)
{
    DropPop(gui);
    DropOpt(gui);
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::Widget* r = Find(gui, kRoot);
    if (r != 0)
    {
        if (im != 0 && Inside(im->getKeyFocusWidget(), r)) im->resetKeyFocusWidget();
        gui->destroyWidget(r);
    }
    MyGUI::Widget* b = Find(gui, kBg);
    if (b != 0) gui->destroyWidget(b);
    g_pieces.clear(); g_piecesW = -1; g_builtW = -1; g_shownTo.clear(); g_rectShown.clear(); g_partsShown.clear();
    g_over = false; g_shownRgb = 0;
}
bool BuildAll(MyGUI::Gui* gui)
{
    DropAll(gui);
    const MyGUI::IntCoord c(g_cfg.x, g_cfg.y, g_cfg.w, g_cfg.h);
    MyGUI::Widget* bg = MkRoot(gui, "PanelEmpty", c, kBg);
    if (bg == 0) return false;
    MyGUI::Widget* root = MkRoot(gui, "PanelEmpty", c, kRoot);
    if (root == 0) { gui->destroyWidget(bg); return false; }
    const int kRow = chatwire::kRowH, kBar = chatwire::kBarH;
    MyGUI::Widget* ground = Mk(bg, "Widget", "WhiteSkin", 0, kBar, c.width, 60, kGround);
    MyGUI::Widget* barBg = Mk(bg, "Widget", "WhiteSkin", 0, 0, c.width, kBar, kBarBg);
    MyGUI::Widget* view  = Mk(root, "ScrollView", "Kenshi_ScrollViewEmpty", 0, kBar, c.width, 60, kView);
    MyGUI::Widget* head  = Mk(root, "Widget", "PanelEmpty", 0, 0, c.width, kBar, kHead);
    MyGUI::Widget* title = Mk(head, "TextBox", "Kenshi_TextboxPaintedText", 0, 0, 60, kBar, kTitle);
    MyGUI::Widget* optB  = Mk(head, "Button", "Kenshi_Button1", 0, 0, 64, 24, kOptBtn);
    MyGUI::Widget* close = Mk(head, "Button", "Kenshi_CloseButtonSkin", 0, 0, 24, 24, kClose);
    MyGUI::Widget* toB   = Mk(root, "Button", "Kenshi_Button1", 0, 0, 100, kRow, kToBtn);
    MyGUI::Widget* edit  = Mk(root, "EditBox", "Kenshi_EditBox", 0, 0, 100, kRow, kEdit);
    MyGUI::Widget* hint  = Mk(root, "TextBox", "Kenshi_TextboxStandardText", 0, 0, 100, kRow, kHint);
    MyGUI::Widget* grip  = Mk(root, "Widget", "PanelEmpty", 0, 0, chatwire::kGripSize, chatwire::kGripSize, kGrip);   /* after the typing line: it lies on its corner */
    MyGUI::Widget* meas  = Mk(root, "TextBox", "Kenshi_TextboxStandardText", 0, 0, 10, 10, kMeasure);
    MyGUI::EditBox* e = As<MyGUI::EditBox>(edit);
    MyGUI::ScrollView* sv = As<MyGUI::ScrollView>(view);
    if (ground == 0 || barBg == 0 || head == 0 || As<MyGUI::TextBox>(title) == 0 || As<MyGUI::Button>(close) == 0 || sv == 0
        || As<MyGUI::Button>(toB) == 0 || e == 0 || As<MyGUI::TextBox>(hint) == 0
        || As<MyGUI::Button>(optB) == 0 || grip == 0 || As<MyGUI::TextBox>(meas) == 0)
    { DropAll(gui); return false; }
    bg->setNeedMouseFocus(false);
    ground->setNeedMouseFocus(false); barBg->setNeedMouseFocus(false);
    ground->setColour(MyGUI::Colour(24.0f / 255.0f, 19.0f / 255.0f, 16.0f / 255.0f, 1.0f));
    barBg->setColour(MyGUI::Colour(42.0f / 255.0f, 40.0f / 255.0f, 37.0f / 255.0f, 1.0f));
    barBg->setAlpha(chatwire::kBarAlpha);
    root->setNeedMouseFocus(false);    /* ShowOver says what of it takes the mouse */
    Style(title, chatwire::WindowTitle(), MyGUI::Align::Left | MyGUI::Align::VCenter, Lit());
    title->setNeedMouseFocus(false);   /* a press on the title reaches the bar under it: the drag */
    Style(hint, chatwire::TypeHint(), MyGUI::Align::Left | MyGUI::Align::VCenter, Dim());
    hint->setNeedMouseFocus(false);
    meas->setNeedMouseFocus(false); meas->setAlpha(0.0f);
    As<MyGUI::Button>(optB)->setCaption(MyGUI::UString(chatwire::OptionsWord()));
    As<MyGUI::Button>(optB)->setTextColour(Lit());
    optB->eventMouseButtonClick += MyGUI::newDelegate(OnOptBtn);
    optB->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    sv->setVisibleHScroll(false);
    sv->setCanvasAlign(MyGUI::Align::Left | MyGUI::Align::Top);   /* the messages keep their place when the scroll bar comes and goes */
    e->setEditMultiLine(false);
    e->setMaxTextLength(chatwire::kMaxChars);
    e->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter);
    e->eventEditSelectAccept += MyGUI::newDelegate(OnAccept);
    e->eventKeyButtonPressed += MyGUI::newDelegate(OnLineKey);
    e->eventKeyButtonReleased += MyGUI::newDelegate(OnLineKeyUp);
    close->eventMouseButtonClick += MyGUI::newDelegate(OnClose);
    toB->eventMouseButtonClick += MyGUI::newDelegate(OnToBtn);
    toB->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    head->eventMouseButtonPressed += MyGUI::newDelegate(OnHeadPress);
    head->eventMouseDrag += MyGUI::newDelegate(OnDrag);
    head->eventMouseButtonReleased += MyGUI::newDelegate(OnRelease);
    grip->eventMouseButtonPressed += MyGUI::newDelegate(OnGripPress);
    grip->eventMouseDrag += MyGUI::newDelegate(OnDrag);
    grip->eventMouseButtonReleased += MyGUI::newDelegate(OnRelease);
    g_linesDirty = true; g_layoutDirty = true;
    return true;
}

/* the width `s` takes on screen, read off the hidden measuring box */
int Measure(MyGUI::TextBox* m, const std::string& s)
{
    m->setCaption(MyGUI::UString(playerstab::EscapeHash(s)));
    return m->getTextSize().width;
}

/* one row of the messages, measured the same way */
int RowH(MyGUI::TextBox* m)
{
    m->setCaption(MyGUI::UString("Ag"));
    return Clamp(m->getTextSize().height + 2, 14, 48);
}

/* the bar, the ground, the messages' scroll bar and whether the messages take the mouse: all follow g_over. Nothing here moves. */
void ShowOver(MyGUI::Gui* gui)
{
    const bool open = g_st == kStOpen, on = open && g_over;
    MyGUI::Widget* root = Find(gui, kRoot);
    MyGUI::Widget* bg = Find(gui, kBg);
    MyGUI::Widget* head = Find(gui, kHead);
    MyGUI::ScrollView* sv = As<MyGUI::ScrollView>(Find(gui, kView));
    if (bg != 0) bg->setVisible(on);
    if (head != 0) head->setVisible(on);
    MyGUI::Button* opt = on ? As<MyGUI::Button>(Find(gui, kOptBtn)) : 0;
    if (opt != 0) opt->setTextColour(Lit());   /* its skin dulls the word once the mouse has been on it */
    if (sv == 0) return;
    if (root != 0) { root->setNeedMouseFocus(on); root->setInheritsPick(open && !on); }   /* with the bar the gaps between the parts are the chat's too; without it only the who-to button and the typing line are; closed, nothing is */
    sv->setVisibleVScroll(on);
    if (!on)
    {
        /* MyGUI hides a scroll bar that shows only when the canvas fits the view: one pixel high for a moment, then as it was */
        const MyGUI::IntSize cs = sv->getCanvasSize();
        const MyGUI::IntPoint at = sv->getViewOffset();
        sv->setCanvasSize(cs.width, 1);
        sv->setCanvasSize(cs.width, cs.height);
        sv->setViewOffset(at);
    }
    sv->setNeedMouseFocus(on);     /* the wheel, the names and the scroll bar; else a click or a wheel turn there is the game's */
}
void ShowOpacity(MyGUI::Gui* gui)
{
    MyGUI::Widget* ground = Find(gui, kGround);
    if (ground != 0) ground->setAlpha(chatwire::GroundAlpha(g_cfg.opacity));
    g_fadeMs = 0;                  /* the strips take it at the next FadeTick */
}
/* does the bar show? The mouse is over the chat when MyGUI's own mouse position is inside the chat's rectangle (g_cfg) - no widget is
   asked, as the messages take the mouse only while the answer is yes. */
void OverTick(MyGUI::Gui* gui)
{
    chatwire::BarFacts f;
    f.open = g_st == kStOpen; f.lever = g_overLever; f.drag = ::InterlockedCompareExchange(&g_drag, 0, 0) != 0;
    f.list = g_pop; f.options = g_optOpen; f.was = g_over;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0)
    {
        const MyGUI::IntPoint p = im->getMousePosition();
        f.modal = im->isModalAny();
        f.inside = chatwire::RectHas(g_cfg, p.left, p.top);
        if (im->isCaptureMouse() && Inside(im->getMouseFocusWidget(), Find(gui, kRoot))) f.drag = true;   /* a press that began on the chat (its scroll bar) and slid past the edge */
    }
    f.button = (::GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0 || (::GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0 || (::GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0;
    const bool on = chatwire::BarShows(f);
    if (on == g_over) return;
    g_over = on;
    ShowOver(gui);
}

/* THE PLACE OF EVERYTHING, from g_cfg, the mode and the measured words (chatwire::WindowLayout). Closed (the feed) keeps the
   lines exactly where the open chat shows them. */
void Layout(MyGUI::Gui* gui)
{
    g_layoutDirty = false;
    MyGUI::Widget* root = Find(gui, kRoot);
    MyGUI::Widget* bg = Find(gui, kBg);
    if (root == 0 || bg == 0) return;
    const bool open = g_st == kStOpen;
    const int W = g_cfg.w, H = g_cfg.h;
    root->setCoord(MyGUI::IntCoord(g_cfg.x, g_cfg.y, W, H));
    bg->setCoord(MyGUI::IntCoord(g_cfg.x, g_cfg.y, W, H));
    /* the who-to button as wide as its caption (the narrowest until UpdateOpenBits first sets it), the typing line what is left */
    MyGUI::TextBox* m = As<MyGUI::TextBox>(Find(gui, kMeasure));
    const int titleW = m != 0 ? Measure(m, chatwire::WindowTitle()) : 40;
    const int optW = m != 0 ? Measure(m, chatwire::OptionsWord()) : 75;
    const int toW = m != 0 && !g_shownTo.empty() ? Measure(m, g_shownTo) : 0;
    chatwire::WinLayout L;
    chatwire::WindowLayout(W, H, titleW, optW, toW, &L);
    /* the messages' area holds whole rows only, its bottom edge kept: with no box round it a row cut in half would hang in the air */
    MyGUI::ScrollView* sv = As<MyGUI::ScrollView>(Find(gui, kView));
    if (sv != 0 && m != 0)
    {
        g_rowH = RowH(m);
        const int in = L.view.h - (sv->getHeight() - sv->getViewCoord().height);   /* less its skin's own edges */
        if (in > g_rowH) { L.view.y += in % g_rowH; L.view.h -= in % g_rowH; }
    }
    struct Place { const char* name; chatwire::WinBox b; int row; };   /* row: 1 = shown exactly while the chat is open */
    const Place ps[] = {
        { kGround, L.ground, 0 }, { kBarBg, L.bar, 0 }, { kHead, L.bar, 0 }, { kTitle, L.title, 0 }, { kOptBtn, L.opt, 0 }, { kClose, L.close, 0 },
        { kView, L.view, 0 }, { kToBtn, L.toBtn, 1 }, { kEdit, L.edit, 1 }, { kHint, L.hint, 1 }, { kGrip, L.grip, 1 }
    };
    for (size_t i = 0; i < sizeof(ps) / sizeof(ps[0]); ++i)
    {
        MyGUI::Widget* w = Find(gui, ps[i].name);
        if (w == 0) continue;
        const chatwire::WinBox& b = ps[i].b;
        w->setCoord(MyGUI::IntCoord(b.x, b.y, b.w > 1 ? b.w : 1, b.h > 1 ? b.h : 1));
        if (ps[i].row != 0) w->setVisible(open);
    }
    ShowOver(gui);
    ShowOpacity(gui);
    root->setVisible(true);
    if (open)
    {
        const MyGUI::IntCoord c = root->getAbsoluteCoord();
        const std::string r = "x=" + N(c.left) + " y=" + N(c.top) + " w=" + N(c.width) + " h=" + N(c.height);
        if (r != g_rectShown) { g_rectShown = r; DebugLog("[UI] rect chat " + r); }
        const std::string parts = "bar h=" + N(L.bar.h) + " options x=" + N(L.opt.x) + " w=" + N(L.opt.w) + " close x=" + N(L.close.x)
                                + " lines y=" + N(L.view.y) + " h=" + N(L.view.h) + " row y=" + N(L.edit.y) + " h=" + N(L.edit.h)
                                + " to w=" + N(L.toBtn.w) + " edit x=" + N(L.edit.x) + " w=" + N(L.edit.w);
        if (parts != g_partsShown) { g_partsShown = parts; DebugLog("[UI] rect chat parts " + parts); }
    }
}

/* ---- the lines ---- */
/* `text` cut into rows: the first `firstW` wide, the rest `fullW`; at spaces where it can, inside a word only when one word is
   wider than a row (never inside a character) */
std::vector<std::string> Wrap(MyGUI::TextBox* m, const std::string& text, int firstW, int fullW)
{
    std::vector<std::string> out;
    std::string cur;
    int avail = firstW;
    size_t i = 0;
    while (i < text.size())
    {
        size_t j = i;
        while (j < text.size() && text[j] == ' ') ++j;
        while (j < text.size() && text[j] != ' ') ++j;
        const std::string cand = cur + text.substr(i, j - i);
        if (Measure(m, cand) <= avail) { cur = cand; i = j; continue; }
        if (!cur.empty())
        {
            out.push_back(cur); cur.clear(); avail = fullW;
            while (i < j && text[i] == ' ') ++i;
            continue;
        }
        std::string piece;
        size_t k = i;
        while (k < j)
        {
            size_t n = k + 1;
            while (n < j && chatwire::IsCont((unsigned char)text[n])) ++n;
            const std::string more = piece + text.substr(k, n - k);
            if (!piece.empty() && Measure(m, more) > avail) break;
            piece = more; k = n;
        }
        out.push_back(piece); avail = fullW; i = k;
    }
    if (!cur.empty() || out.empty()) out.push_back(cur);
    return out;
}
/* ---- CHATLINK: a line with item links in it (src/common/chatlink.h) ----
   The words after the name, cut into runs: each plain word (with the spaces before it) and each link is one run; a run goes on the
   row while it fits and starts the next row when it does not (a link wider than a whole row is cut inside, as Wrap cuts a long
   word). Runs of one look next to each other on one row are one label. */
struct LinkRun { std::string words; int rgb; chatlink::Link link; };
void LinkPush(std::vector<Piece>* ps, int row, int x, int colour, const LinkRun& r, MyGUI::TextBox* m)
{
    Piece p; p.x = x; p.row = row; p.text = r.words; p.w = Measure(m, r.words) + 4; p.colour = colour; p.rgb = r.rgb; p.link = r.link;
    ps->push_back(p);
}
void LinkFlow(MyGUI::TextBox* m, const std::string& post, int x0, int cw, int colour, std::vector<Piece>* ps)
{
    std::vector<LinkRun> runs;
    const std::vector<chatlink::Seg> segs = chatlink::Split(post);
    for (size_t s = 0; s < segs.size(); ++s)
    {
        if (segs[s].link) { LinkRun r; r.words = segs[s].text; r.rgb = (int)chatlink::LinkRgb(segs[s].k); r.link = segs[s].k; runs.push_back(r); continue; }
        const std::string& t = segs[s].text;
        size_t i = 0;
        while (i < t.size())
        {
            size_t j = i;
            while (j < t.size() && t[j] == ' ') ++j;
            while (j < t.size() && t[j] != ' ') ++j;
            LinkRun r; r.words = t.substr(i, j - i); r.rgb = -1; runs.push_back(r);
            i = j;
        }
    }
    int row = 0, x = x0;
    LinkRun cur; cur.rgb = -2;   /* the label being filled; -2 = none yet */
    int curX = x0;
    for (size_t k = 0; k < runs.size(); ++k)
    {
        LinkRun r = runs[k];
        int w = Measure(m, r.words);
        if (x + w > cw && x > 0)
        {
            if (cur.rgb != -2 && !cur.words.empty()) LinkPush(ps, row, curX, colour, cur, m);
            cur.rgb = -2; cur.words.clear();
            ++row; x = 0; curX = 0;
            size_t a = 0;
            while (a < r.words.size() && r.words[a] == ' ') ++a;
            r.words = r.words.substr(a);
            w = Measure(m, r.words);
        }
        while (w > cw && !r.words.empty())   /* wider than a whole row: as much as fits, then the rest on the next row */
        {
            size_t n = 0, last = 0;
            while (n < r.words.size())
            {
                size_t e = n + 1;
                while (e < r.words.size() && chatwire::IsCont((unsigned char)r.words[e])) ++e;
                if (last != 0 && Measure(m, r.words.substr(0, e)) > cw) break;
                last = e; n = e;
            }
            LinkRun head = r; head.words = r.words.substr(0, last);
            if (cur.rgb != -2 && !cur.words.empty()) LinkPush(ps, row, curX, colour, cur, m);
            LinkPush(ps, row, 0, colour, head, m);
            cur.rgb = -2; cur.words.clear();
            ++row; x = 0; curX = 0;
            r.words = r.words.substr(last);
            w = Measure(m, r.words);
        }
        if (r.words.empty()) continue;
        if (cur.rgb != r.rgb || (r.rgb >= 0 && !cur.words.empty()))   /* a link is always its own label */
        {
            if (cur.rgb != -2 && !cur.words.empty()) LinkPush(ps, row, curX, colour, cur, m);
            cur = r; curX = x;
        }
        else cur.words += r.words;
        x += w;
    }
    if (cur.rgb != -2 && !cur.words.empty()) LinkPush(ps, row, curX, colour, cur, m);
    if (ps->empty() || runs.empty()) { Piece p; p.x = x0; p.row = 0; p.w = 4; p.colour = colour; ps->push_back(p); }
}
MyGUI::Colour RgbCol(int rgb) { return MyGUI::Colour(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, 1.0f); }
/* v2's hook: a link's label is made here. It carries the link's sid, level and kind; it takes no clicks yet (a click on it will
   open the item's stat panel - wire the label's eventMouseButtonClick here and setNeedMouseFocus(true)). */
void ChatLinkLabelMade(MyGUI::Widget* l, const chatlink::Link& k)
{
    l->setUserString("linksid", k.sid);
    l->setUserString("linklevel", N(k.level));
    l->setUserString("linkkind", std::string(1, k.kind));
}
/* the links put in the typing line since it was last empty, in order; SendText swaps their words for the link (chatlink::Expand) */
std::vector<chatlink::Link> g_links;   /* a link whose words were deleted from the line is dropped (chatlink::Prune) at a click and at the send */
long long g_linkPut = 0, g_linkMiss = 0, g_linkSent = 0;
bool g_midWas = false;

void PartsOf(const chatwire::Entry& e, std::string* pre, std::string* nm, std::string* post)
{
    pre->clear(); nm->clear(); post->clear();
    if (e.lineKind == chatwire::kLineTalk) { chatwire::LineParts(e.kind, e.dir, e.name, e.text, pre, nm, post); return; }
    if (e.slot >= 0 && !e.name.empty() && e.text.compare(0, e.name.size(), e.name) == 0) { *nm = e.name; *post = e.text.substr(e.name.size()); return; }
    *post = e.text;
}
const std::vector<Piece>& PiecesOf(MyGUI::TextBox* m, const chatwire::Entry& e, int cw, int me)
{
    std::map<long long, std::vector<Piece> >::iterator it = g_pieces.find(e.seq);
    if (it != g_pieces.end()) return it->second;
    std::vector<Piece>& ps = g_pieces[e.seq];
    std::string pre, nm, post;
    PartsOf(e, &pre, &nm, &post);
    const int colour = chatwire::LineColour(e.lineKind, e.kind);
    int x = 0;
    if (!pre.empty()) { Piece p; p.x = x; p.row = 0; p.w = Measure(m, pre); p.colour = colour; p.slot = -1; p.click = false; p.text = pre; ps.push_back(p); x += p.w; }
    if (!nm.empty())
    {
        Piece p; p.x = x; p.row = 0; p.w = Measure(m, nm); p.colour = chatwire::NameColour(e.lineKind, e.kind); p.slot = e.slot; p.text = nm;
        p.click = e.slot >= 0 && e.slot != me;   /* another player's name: clicking it sets the who-to to that player */
        ps.push_back(p); x += p.w;
    }
    if (chatlink::HasLink(post)) { LinkFlow(m, post, x, cw, colour, &ps); return ps; }   /* CHATLINK */
    const std::vector<std::string> rows = Wrap(m, post, cw - x, cw);
    for (size_t r = 0; r < rows.size(); ++r)
    {
        Piece p; p.x = r == 0 ? x : 0; p.row = (int)r; p.text = rows[r]; p.w = Measure(m, rows[r]) + 4; p.colour = colour; p.slot = -1; p.click = false;
        ps.push_back(p);
    }
    return ps;
}
/* the width the messages are wrapped to: the scroll bar's room is left free whether it shows or not, so opening, closing and the
   mouse coming over the chat never wrap a line anew */
int LinesW(MyGUI::ScrollView* sv)
{
    const int w = sv->getWidth() - chatwire::kScrollW;
    return w > 40 ? w : 40;
}
void RebuildLines(MyGUI::Gui* gui, long long now)
{
    MyGUI::ScrollView* sv = As<MyGUI::ScrollView>(Find(gui, kView));
    MyGUI::TextBox* m = As<MyGUI::TextBox>(Find(gui, kMeasure));
    if (sv == 0 || m == 0) return;
    MyGUI::Widget* old = Find(gui, kCanvas);
    if (old != 0) gui->destroyWidget(old);
    const MyGUI::IntCoord vc = sv->getViewCoord();
    const int cw = LinesW(sv);
    if (cw != g_piecesW) { g_pieces.clear(); g_piecesW = cw; }
    g_rowH = RowH(m);
    const int me = StoreMySlot();
    /* names first seen before they were known (a line that came in before its sender's name) */
    for (size_t i = 0; i < g_ring.lines.size(); ++i)
    {
        chatwire::Entry& e = g_ring.lines[i];
        if (e.name.empty() && e.slot >= 0) e.name = WordsOf(e.slot, now).name;
    }
    int rows = 0;
    for (size_t i = 0; i < g_ring.lines.size(); ++i)
    {
        const std::vector<Piece>& ps = PiecesOf(m, g_ring.lines[i], cw - 6, me);
        int most = 0;
        for (size_t k = 0; k < ps.size(); ++k) if (ps[k].row > most) most = ps[k].row;
        rows += most + 1;
    }
    const int total = rows * g_rowH;
    const int canvasH = total > vc.height ? total : vc.height;
    const int top = canvasH - total;   /* few lines sit at the bottom, by the typing line (or where it was) */
    MyGUI::Widget* canvas = Mk(sv, "Widget", "PanelEmpty", 0, 0, cw, canvasH, kCanvas);
    if (canvas == 0) return;
    canvas->setInheritsPick(true);   /* the canvas itself is never picked; a name label on it is */
    int y = top;
    for (size_t i = 0; i < g_ring.lines.size(); ++i)
    {
        const chatwire::Entry& e = g_ring.lines[i];
        const std::vector<Piece>& ps = PiecesOf(m, e, cw - 6, me);
        int most = 0;
        const std::string ms = N(e.ms), seq = N(e.seq);
        for (size_t k = 0; k < ps.size(); ++k)
        {
            const Piece& p = ps[k];
            if (p.row > most) most = p.row;
            if (k == 0 || ps[k - 1].row != p.row)
            {
                /* the row's dark strip, made before its words so it draws under them: from 3 before the first word to 3 past the last
                   word's end (words sit 3 in from the canvas's left, so the strip shows on both sides), the row's full height. WhiteSkin is the game's own flat fill (common_skins.xml), tinted black. It
                   takes no clicks, so a name on it still does; FadeTick fades it with its line ("band"). */
                int left = 0, right = 0;
                bool any = false;
                for (size_t j = k; j < ps.size() && ps[j].row == p.row; ++j)
                {
                    if (ps[j].text.empty()) continue;
                    if (!any || ps[j].x < left) left = ps[j].x;
                    if (!any || ps[j].x + ps[j].w > right) right = ps[j].x + ps[j].w;
                    any = true;
                }
                MyGUI::Widget* band = any ? Mk(canvas, "Widget", "WhiteSkin", left, y + p.row * g_rowH, right - left + 6, g_rowH, "") : 0;
                if (band != 0)
                {
                    band->setColour(MyGUI::Colour(0.0f, 0.0f, 0.0f, 1.0f));
                    band->setAlpha(chatwire::StripAlpha(g_cfg.opacity));
                    band->setNeedMouseFocus(false);
                    band->setUserString("ms", ms);
                    band->setUserString("band", "1");
                }
            }
            if (p.text.empty()) continue;
            MyGUI::Widget* l = Mk(canvas, "TextBox", "Kenshi_TextboxStandardText", p.x + 3, y + p.row * g_rowH, p.w, g_rowH, "");
            if (l == 0) continue;
            Style(l, p.text, MyGUI::Align::Left | MyGUI::Align::VCenter, p.rgb >= 0 ? RgbCol(p.rgb) : Col(p.colour));
            if (p.rgb >= 0) ChatLinkLabelMade(l, p.link);   /* CHATLINK */
            l->setUserString("ms", ms);
            l->setUserString("seq", seq);
            l->setNeedMouseFocus(p.click);
            if (p.click) { l->setUserString("slot", N(p.slot)); l->eventMouseButtonClick += MyGUI::newDelegate(OnNameClick); l->eventMouseWheel += MyGUI::newDelegate(OnNameWheel); }
        }
        y += (most + 1) * g_rowH;
    }
    /* drop the measured rows of lines no longer kept */
    if (g_pieces.size() > g_ring.lines.size() && !g_ring.lines.empty())
    {
        const long long oldest = g_ring.lines[0].seq;
        while (!g_pieces.empty() && g_pieces.begin()->first < oldest) g_pieces.erase(g_pieces.begin());
    }
    sv->setCanvasSize(cw, canvasH);
    sv->setViewOffset(MyGUI::IntPoint(0, -1000000));   /* the newest line in view (MyGUI clamps to the bottom) */
    g_builtW = cw;
    g_linesDirty = false;
    g_fadeMs = 0;
}
int ViewW(MyGUI::Gui* gui)
{
    MyGUI::ScrollView* sv = As<MyGUI::ScrollView>(Find(gui, kView));
    return sv != 0 ? LinesW(sv) : -1;
}
/* wheel turns over a player's name, which takes the mouse for its click: the messages scroll as they do beside it */
void WheelTick(MyGUI::Gui* gui)
{
    const LONG n = ::InterlockedExchange(&g_wheelN, 0);
    MyGUI::ScrollView* sv = n != 0 && g_st == kStOpen ? As<MyGUI::ScrollView>(Find(gui, kView)) : 0;
    if (sv == 0) return;
    int y = sv->getViewOffset().top + (int)n * 50;
    if (y > 0) y = 0;
    sv->setViewOffset(MyGUI::IntPoint(0, y));   /* MyGUI clamps to the bottom */
}
/* closed: each line fully shown for 10 s, then faded out; the feed hidden when nothing shows. Open: every line at full. A
   row's strip fades with its line, at StripAlpha of the line's alpha, and is not counted: `shown` counts words only. */
int FadeTick(MyGUI::Gui* gui, long long now, bool force)
{
    if (!force && g_fadeMs != 0 && now - g_fadeMs < 100) return -1;
    g_fadeMs = now;
    MyGUI::Widget* canvas = Find(gui, kCanvas);
    MyGUI::Widget* root = Find(gui, kRoot);
    if (canvas == 0 || root == 0) return 0;
    int shown = 0;
    const size_t n = canvas->getChildCount();
    for (size_t i = 0; i < n; ++i)
    {
        MyGUI::Widget* l = canvas->getChildAt(i);
        if (l == 0) continue;
        const float a = g_st == kStOpen ? 1.0f : chatwire::FadeAlpha(now - _atoi64(l->getUserString("ms").c_str()));
        const bool band = !l->getUserString("band").empty();
        if (a > 0.0f && !band) ++shown;
        const float want = band ? a * chatwire::StripAlpha(g_cfg.opacity) : a;
        const float was = l->getAlpha();
        if (was - want > 0.01f || want - was > 0.01f) l->setAlpha(want);
    }
    root->setVisible(g_st == kStOpen || shown > 0);
    return shown;
}

/* ---- the who-to list ---- */
struct PopRow { int to; std::string text; bool sep; };
void FillPopRows(MyGUI::Gui* gui, long long now)
{
    g_popDirty = false;
    MyGUI::Widget* pop = Find(gui, kPop);
    MyGUI::Widget* toB = Find(gui, kToBtn);
    if (pop == 0 || toB == 0) return;
    MyGUI::EditBox* se = As<MyGUI::EditBox>(Find(gui, kPopEdit));
    if (se != 0) g_search = coopbug::CaptionToPlain(se->getCaption().asUTF8());
    MyGUI::Widget* hint = Find(gui, kPopHint);
    if (hint != 0) hint->setVisible(g_search.empty());
    MyGUI::Widget* old = Find(gui, kPopRows);
    if (old != 0) gui->destroyWidget(old);
    std::vector<PopRow> rows;
    { PopRow r; r.to = chatwire::kToEveryone; r.text = chatwire::EveryoneWord(); r.sep = false; rows.push_back(r); }
    { PopRow r; r.to = chatwire::kToFaction; r.text = chatwire::FactionWord(); r.sep = false; rows.push_back(r); }
    { PopRow r; r.to = 0; r.text = chatwire::SeparatorWord(); r.sep = true; rows.push_back(r); }
    int players = 0;
    for (size_t i = 0; i < g_in.size(); ++i)
    {
        const Words& w = WordsOf(g_in[i], now);
        if (!chatwire::SearchMatch(w.name, g_search)) continue;
        PopRow r; r.to = g_in[i]; r.text = w.name + (w.faction.empty() ? std::string() : "   " + w.faction); r.sep = false;
        rows.push_back(r); ++players;
    }
    const int rowH = g_rowH + 6;
    const int popW = pop->getWidth();
    const int listY = kPad + kCtlH + 4;
    const int H = listY + (int)rows.size() * rowH + kPad;
    MyGUI::Widget* box = Mk(pop, "Widget", "PanelEmpty", kPad, listY, popW - 2 * kPad, (int)rows.size() * rowH, kPopRows);
    if (box == 0) return;
    box->setInheritsPick(true);
    for (size_t i = 0; i < rows.size(); ++i)
    {
        MyGUI::Widget* l = Mk(box, "TextBox", "Kenshi_TextboxStandardText", 4, (int)i * rowH, popW - 2 * kPad - 8, rowH, "");
        if (l == 0) continue;
        Style(l, rows[i].text, MyGUI::Align::Left | MyGUI::Align::VCenter, rows[i].sep ? Dim() : Lit());
        if (rows[i].sep) { l->setNeedMouseFocus(false); continue; }
        l->setUserString("to", N(rows[i].to));
        l->eventMouseButtonClick += MyGUI::newDelegate(OnPickRow);
    }
    /* above the who-to button (the chat sits low on the screen), below it when there is no room above */
    const MyGUI::IntCoord tc = toB->getAbsoluteCoord();
    int y = tc.top - H;
    if (y < 0) y = tc.top + tc.height;
    pop->setCoord(MyGUI::IntCoord(tc.left, y, popW, H));
    DebugLog("[CHAT] tolist rows=" + N((long long)rows.size() - 1) + " players=" + N(players) + " search chars=" + N((long long)chatwire::Utf8Chars(g_search)));
}
void OpenPop(MyGUI::Gui* gui, long long now)
{
    DropPop(gui);
    const int popW = Clamp(g_cfg.w * 70 / 100, 240, 420);
    MyGUI::Widget* pop = MkRoot(gui, "Kenshi_GenericWindowSkin", MyGUI::IntCoord(g_cfg.x, g_cfg.y, popW, 200), kPop);
    if (pop == 0) return;
    MyGUI::EditBox* se = As<MyGUI::EditBox>(Mk(pop, "EditBox", "Kenshi_EditBox", kPad, kPad, popW - 2 * kPad, kCtlH, kPopEdit));
    MyGUI::Widget* hint = Mk(pop, "TextBox", "Kenshi_TextboxStandardText", kPad + 8, kPad, popW - 2 * kPad - 16, kCtlH, kPopHint);
    if (se == 0 || hint == 0) { DropPop(gui); return; }
    Style(hint, chatwire::SearchHint(), MyGUI::Align::Left | MyGUI::Align::VCenter, Dim());
    hint->setNeedMouseFocus(false);
    se->setEditMultiLine(false);
    se->setMaxTextLength(40);
    se->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter);
    se->eventEditTextChange += MyGUI::newDelegate(OnSearchChange);
    se->eventEditSelectAccept += MyGUI::newDelegate(OnSearchAccept);
    se->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    g_search.clear();
    g_pop = true;
    FillPopRows(gui, now);
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im != 0) im->setKeyFocusWidget(se);
}

/* ---- CHAT OPTIONS: Kenshi_WindowC with a capitals title; per message kind a row with the label (Kenshi_GenericTextBoxFlat) at the left
   and a Kenshi_TickBoxSkin tick box (35 x 33, selected = on) at the right; then a row with OPACITY and its slider; CLOSE (Kenshi_Button1)
   bottom-right. Over the middle of the chat but never lower than its bottom, kept on screen. The tick boxes only count clicks (OnTick0..2); the tick flips the switches and shows them. ---- */
const int kTickW = 35, kTickH = 33, kOptRowH = 40;
const int kOptRows = chatwire::kSoundKinds + 1;
const int kOptBarW = 188, kOptBarH = 24;   /* the slider with its two arrows */
bool OpenOpt(MyGUI::Gui* gui)
{
    DropOpt(gui);
    MyGUI::TextBox* m = As<MyGUI::TextBox>(Find(gui, kMeasure));
    int labelW = 0;
    for (int k = 0; k < chatwire::kSoundKinds; ++k)
    {
        const int w = m != 0 ? Measure(m, chatwire::SoundLabel(k)) : 260;
        if (w > labelW) labelW = w;
    }
    const int closeW = Clamp((m != 0 ? Measure(m, chatwire::CloseWord()) : 50) + 40, 100, 200);
    const int opW = (m != 0 ? Measure(m, chatwire::OpacityWord()) : 70) + 16;
    const int W = Clamp((labelW > opW + kOptBarW - kTickW ? labelW : opW + kOptBarW - kTickW) + kTickW + 64, 360, 640);
    MyGUI::Widget* raw = MkRootT(gui, "Window", "Kenshi_WindowC", MyGUI::IntCoord(g_cfg.x, g_cfg.y, W, 240), kOpt);
    MyGUI::Window* win = As<MyGUI::Window>(raw);
    MyGUI::Widget* cl = win != 0 ? win->getClientWidget() : 0;
    if (cl == 0) { if (raw != 0) gui->destroyWidget(raw); return false; }
    win->setMovable(false);
    win->setCaption(MyGUI::UString(chatwire::OptionsTitle()));
    /* the window as tall as its frame and the rows; a chat lower than the window has it end where the chat does, so it is not over the
       character panel when the chat is not */
    const int clientH = kPad + kOptRows * kOptRowH + kPad + kCtlH + kPad;
    const int H = clientH + (raw->getHeight() - cl->getHeight());
    const int x = Clamp(g_cfg.x + (g_cfg.w - W) / 2, 0, g_vw > W ? g_vw - W : 0);
    const int y = Clamp(g_cfg.h > H ? g_cfg.y + (g_cfg.h - H) / 2 : g_cfg.y + g_cfg.h - H, 0, g_vh > H ? g_vh - H : 0);
    raw->setCoord(MyGUI::IntCoord(x, y, W, H));
    const int cw = cl->getWidth(), ch = cl->getHeight();
    typedef void (*TickFn)(MyGUI::Widget*);
    static const TickFn kTickFns[3] = { OnTick0, OnTick1, OnTick2 };
    for (int k = 0; k < chatwire::kSoundKinds; ++k)
    {
        const int top = kPad + k * kOptRowH;
        MyGUI::Widget* lbl = Mk(cl, "TextBox", "Kenshi_GenericTextBoxFlat", 12, top, cw - 12 - kTickW - 24, kTickH, kOptLbl[k]);
        MyGUI::Button* tick = As<MyGUI::Button>(Mk(cl, "Button", "Kenshi_TickBoxSkin", cw - 12 - kTickW, top, kTickW, kTickH, kOptTick[k]));
        if (As<MyGUI::TextBox>(lbl) == 0 || tick == 0) { gui->destroyWidget(raw); return false; }
        Style(lbl, chatwire::SoundLabel(k), MyGUI::Align::Left | MyGUI::Align::VCenter, Lit());
        lbl->setNeedMouseFocus(false);
        tick->setStateSelected(g_sounds.on[k] != 0);
        tick->eventMouseButtonClick += MyGUI::newDelegate(kTickFns[k]);
        tick->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    }
    const int opTop = kPad + chatwire::kSoundKinds * kOptRowH, opX = cw - 12 - kOptBarW;
    MyGUI::Widget* opL = Mk(cl, "TextBox", "Kenshi_GenericTextBoxFlat", 12, opTop, opX - 12 - 4, kTickH, kOpLbl);
    MyGUI::ScrollBar* opB = As<MyGUI::ScrollBar>(Mk(cl, "ScrollBar", "Kenshi_ScrollBar", opX, opTop + (kTickH - kOptBarH) / 2, kOptBarW, kOptBarH, kOpBar));
    if (As<MyGUI::TextBox>(opL) == 0 || opB == 0) { gui->destroyWidget(raw); return false; }
    Style(opL, chatwire::OpacityWord(), MyGUI::Align::Left | MyGUI::Align::VCenter, Lit());
    opL->setNeedMouseFocus(false);
    opB->setScrollRange(101);
    opB->setScrollPage(5);
    opB->setScrollPosition((size_t)Clamp(g_cfg.opacity, 0, 100));
    opB->eventScrollChangePosition += MyGUI::newDelegate(OnOpacity);
    MyGUI::Button* close = As<MyGUI::Button>(Mk(cl, "Button", "Kenshi_Button1", cw - 12 - closeW, ch - kPad - kCtlH, closeW, kCtlH, kOptClose));
    if (close == 0) { gui->destroyWidget(raw); return false; }
    close->setCaption(MyGUI::UString(chatwire::CloseWord()));
    close->setTextColour(Lit());
    close->eventMouseButtonClick += MyGUI::newDelegate(OnOptClose);
    close->eventKeyButtonPressed += MyGUI::newDelegate(OnKey);
    g_optOpen = true;
    const MyGUI::IntCoord c = raw->getAbsoluteCoord();
    DebugLog("[UI] rect chat options x=" + N(c.left) + " y=" + N(c.top) + " w=" + N(c.width) + " h=" + N(c.height) + " client h=" + N(ch)
             + " slider x=" + N(opB->getAbsoluteLeft()) + " y=" + N(opB->getAbsoluteTop()) + " w=" + N(opB->getWidth()) + " h=" + N(opB->getHeight()));
    return true;
}
/* the clicks on the tick boxes since the last tick: an odd count flips that kind's switch (saved about a second later), and the
   boxes show the switches */
void OptTick(MyGUI::Gui* gui, long long now)
{
    bool changed = false;
    for (int k = 0; k < chatwire::kSoundKinds; ++k)
    {
        const LONG n = ::InterlockedExchange(&g_tickFlip[k], 0);
        if (!g_optOpen || (n & 1) == 0) continue;
        g_sounds.on[k] = g_sounds.on[k] != 0 ? 0 : 1;
        changed = true;
    }
    if (changed) { g_cfgDirtyMs = now; DebugLog("[CHAT] sounds " + SoundWords() + " (options)"); }
    if (!g_optOpen) return;
    if (Find(gui, kOpt) == 0) { g_optOpen = false; return; }
    for (int k = 0; k < chatwire::kSoundKinds; ++k)
    {
        MyGUI::Button* b = As<MyGUI::Button>(Find(gui, kOptTick[k]));
        if (b != 0 && b->getStateSelected() != (g_sounds.on[k] != 0)) b->setStateSelected(g_sounds.on[k] != 0);
    }
}

/* ---- opening, closing, sending ---- */
void FocusEdit(MyGUI::Gui* gui)
{
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::Widget* e = Find(gui, kEdit);
    if (im != 0 && e != 0) im->setKeyFocusWidget(e);
}
bool EnsureBuilt(MyGUI::Gui* gui)
{
    if (Find(gui, kRoot) != 0 && Find(gui, kBg) != 0) return true;
    if (!BuildAll(gui)) { ErrorLog("[CHAT] the window could not be built (a Kenshi skin was not made)"); return false; }
    if (g_st == kStNone) g_st = kStFeed;
    return true;
}
void Open(MyGUI::Gui* gui, const char* how, int to, long long now)
{
    if (!EnsureBuilt(gui)) return;
    g_to = to;
    g_st = kStOpen;
    Layout(gui);
    FocusEdit(gui);
    ::InterlockedExchange(&g_uiUp, 1);
    DebugLog(std::string("[CHAT] box opened (") + how + ") to=" + ToLog(g_to));
    (void)now;
}
void Close(MyGUI::Gui* gui, const char* why, bool clearText)
{
    g_enterOpenHeld = false;
    g_openPress.End();
    DropPop(gui);
    DropOpt(gui);
    if (clearText) { MyGUI::EditBox* e = As<MyGUI::EditBox>(Find(gui, kEdit)); if (e != 0) e->setCaption(MyGUI::UString("")); }
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::Widget* r = Find(gui, kRoot);
    if (im != 0 && r != 0 && Inside(im->getKeyFocusWidget(), r)) im->resetKeyFocusWidget();   /* the game's keys work again */
    if (im != 0 && r != 0 && Inside(im->getMouseFocusWidget(), r)) im->_resetMouseFocusWidget();   /* a wheel turn or a click with the mouse at rest is the game's at once */
    g_recall.End();
    g_st = kStFeed;
    g_over = false;
    g_linesDirty = true;   /* the newest lines in view again, when the player had scrolled up */
    Layout(gui);
    ::InterlockedExchange(&g_uiUp, 0);
    DebugLog(std::string("[CHAT] box closed (") + why + ")");
}
/* the other members of this player's faction on this game's table (*all, in the world or not), and those of them in the
   world now (read only when the link is up - SendPlan decides on *all alone without it) */
std::vector<int> MatesInWorld(int* all)
{
    std::vector<int> out;
    const std::vector<int> m = TeamMatesOfMine();
    const int me = StoreMySlot();
    *all = 0;
    for (size_t i = 0; i < m.size(); ++i)
    {
        if (m[i] == me) continue;
        ++*all;
        if (StoreRosterSlotInWorld(m[i]) == 1) out.push_back(m[i]);
    }
    return out;
}
/* one message's wire text, as it is (no link is made here), to whoever TO names: returns the chatwire::Plan that was followed.
   SendText's tail; the `chattest garbage` lever calls it directly, so its broken link codes reach the wire as written */
int SendWire(const std::string& text, long long now)
{
    const int kind = g_to == chatwire::kToEveryone ? chatwire::kEveryone : (g_to == chatwire::kToFaction ? chatwire::kFaction : chatwire::kPrivate);
    int mateCount = 0;
    const std::vector<int> mates = kind == chatwire::kFaction ? MatesInWorld(&mateCount) : std::vector<int>();
    const bool targetIn = kind == chatwire::kPrivate && StoreRosterSlotInWorld(g_to) == 1;
    const bool listKnown = StoreWorldPlayerCount() >= 0 && (kind != chatwire::kFaction || TeamTableKnown());   /* no player list or faction table on this link yet (just after it came back): not connected */
    std::vector<chatwire::Route> routes;
    int plan = chatwire::SendPlan(kind, g_to, mateCount, mates, targetIn, listKnown, StoreLiveReady(), &routes);
    const long long chars = (long long)chatwire::Utf8Chars(text);
    if (plan == chatwire::kPlanSend)
    {
        std::vector<char> bytes;
        int sent = 0;
        if (chatwire::Encode(kind, kind == chatwire::kPrivate ? g_to : -1, text, &bytes))
            for (size_t i = 0; i < routes.size(); ++i)
            {
                const unsigned route = routes[i].route == chatwire::kRouteSlotNo ? (unsigned)cooplive::kRouteSlot : (unsigned)cooplive::kRouteWorld;
                if (StoreSendLive(route, (unsigned)routes[i].target, cooplive::kInnerChat, bytes, true)) ++sent;
            }
        if (sent == 0) plan = chatwire::kPlanNotConnected;
        else
        {
            DebugLog(std::string("[CHAT] sent ") + KindLog(kind) + " to=" + ToLog(g_to) + " chars=" + N(chars)
                     + (kind == chatwire::kFaction ? " copies=" + N(sent) : std::string()));
            chatwire::Entry e;
            e.kind = kind; e.dir = chatwire::kOut; e.text = text;
            if (kind == chatwire::kPrivate) { e.slot = g_to; e.name = WordsOf(g_to, now).name; g_lastSlot = g_to; }
            else { e.slot = StoreMySlot(); e.name = MyName(); }
            Push(e, now);
            return plan;
        }
    }
    if (plan == chatwire::kPlanSelfOnly)
    {
        DebugLog("[CHAT] to=self only chars=" + N(chars));
        chatwire::Entry e;
        e.kind = chatwire::kFaction; e.dir = chatwire::kOut; e.text = text; e.slot = StoreMySlot(); e.name = MyName();
        Push(e, now);
        return plan;
    }
    if (plan == chatwire::kPlanGone)
    {
        const std::string name = WordsOf(g_to, now).name;
        DebugLog("[CHAT] refused gone (" + ToLog(g_to) + ") - TO stays on that player, so a second Enter sends nothing");
        PushGrey(chatwire::kLineGone, g_to, name, chatwire::GoneLine(name), now);
        return plan;
    }
    DebugLog("[CHAT] refused not-connected (" + ToLog(g_to) + ")");
    PushGrey(chatwire::kLineNotConnected, -1, std::string(), chatwire::NotConnectedLine(), now);
    return chatwire::kPlanNotConnected;
}
/* one message to whoever TO names: the links put in the typing line made links (Prune, Expand), then SendWire. Returns the
   chatwire::Plan that was followed; *wire (when given) = the text that went to SendWire */
int SendText(const std::string& typed, long long now, std::string* wire = 0)
{
    if (!g_links.empty()) g_links = chatlink::Prune(typed, g_links);   /* CHATLINK: a link whose words were deleted is not sent */
    const std::string text = g_links.empty() ? typed : chatlink::Expand(typed, g_links, chatwire::kMaxBytes);   /* CHATLINK: the links' words become links */
    if (!g_links.empty()) g_linkSent += chatlink::HasLink(text) ? 1 : 0;
    if (wire != 0) *wire = text;
    return SendWire(text, now);
}
/* the typing line sent (Enter): returns the plan, -1 when there was no line or nothing typed, kSentCommand when the line was a
   command taken by this game (admin.cpp AdminTyped) and sent as no chat; *wire as SendText's */
const int kSentCommand = -2;
int SendFromBox(MyGUI::Gui* gui, long long now, std::string* wire = 0)
{
    MyGUI::EditBox* e = As<MyGUI::EditBox>(Find(gui, kEdit));
    if (e == 0) return -1;
    std::string raw = e->getCaption().asUTF8(), plain = coopbug::CaptionToPlain(raw);
    std::string text = chatwire::CleanTyped(plain);
    if (adminauth::SlashLine(text))
    {   /* a line starting with '/' is a command, never chat - in every world, linked or not. The box is cleared and closed first, so a
           /login password leaves the typing line at once; every copy of the line made here is wiped (admin.cpp keeps the password
           only until its proof is made). Keep takes only a known command that carries no password. */
        g_recall.Keep(text);
        g_links.clear();
        Close(gui, "a command (not sent as chat)", true);
        if (!raw.empty()) ::SecureZeroMemory(&raw[0], raw.size());
        if (!plain.empty()) ::SecureZeroMemory(&plain[0], plain.size());
        coop::AdminTyped(&text);
        if (!text.empty()) ::SecureZeroMemory(&text[0], text.size());
        return kSentCommand;
    }
    if (text.empty()) { Close(gui, "nothing typed", true); return -1; }
    std::string went;
    const int plan = SendText(text, now, &went);
    if (wire != 0) *wire = went;
    if (plan == chatwire::kPlanSend || plan == chatwire::kPlanSelfOnly) { g_recall.Keep(went, g_to); Close(gui, "sent", true); }   /* kept with its links' codes */
    /* gone / not connected: the window stays open with the text in the line, to send again */
    return plan;
}
void Pick(MyGUI::Gui* gui, int to, const char* how)
{
    g_to = to;
    DropPop(gui);
    FocusEdit(gui);
    DebugLog(std::string("[CHAT] to=") + ToLog(g_to) + " (" + how + ")");
}
void PickFirst(MyGUI::Gui* gui, long long now)
{
    for (size_t i = 0; i < g_in.size(); ++i)
        if (chatwire::SearchMatch(WordsOf(g_in[i], now).name, g_search)) { Pick(gui, g_in[i], "search"); return; }
}

/* ---- Enter, which sends the line, from the key's state: only on the press. The key that OPENS the chat is g_chatKey ---- */
bool EnterPressed()
{
    const bool down = (::GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
    const bool edge = down && !g_enterWas;
    g_enterWas = down;
    return edge;
}
/* a text box the player can type into has the keys, or a modal window is up. The game's own screen widget ('Root') holds the
   keys during ordinary play, so key focus alone is not typing: only an editable EditBox counts. */
bool OtherBusy()
{
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im == 0) return false;
    if (im->isModalAny()) return true;
    MyGUI::Widget* w = im->getKeyFocusWidget();
    MyGUI::EditBox* e = w != 0 ? w->castType<MyGUI::EditBox>(false) : 0;
    return e != 0 && !e->getEditReadOnly();
}
bool KeyMayOpen()
{
    if (!coop::ModKeyOwnWindow()) return false;
    /* typing elsewhere or a modal window up - this tick or at the end of the last one, so the Enter that confirms another
       text field or closes a message box does not open the chat on the same press (the chat key being Enter) */
    if (OtherBusy() || g_busyPrev) return false;
    if (UiPauseMenuVisible() == 1) return false;
    return true;
}

/* ---- who is in the world: join / leave lines ---- */
void JoinTick(long long now)
{
    if (now - g_inMs < 500) return;
    g_inMs = now;
    const int me = StoreMySlot();
    /* this game's own link down, or this game not in the world yet: nothing is said, and the next look only takes note */
    if (!StoreLiveReady() || me < 0 || StoreRosterSlotInWorld(me) != 1) { g_needSeed = true; return; }
    const int count = StoreWorldPlayerCount();
    if (count < 0) { g_needSeed = true; return; }
    /* slot numbers are the world's player numbers; looked at a little past the count in case they are not 0..count-1 */
    const int bound = count + 16 < 1024 ? count + 16 : 1024;
    std::vector<int> now_in;
    for (int s = 0; s < bound; ++s) if (s != me && StoreRosterSlotInWorld(s) == 1) now_in.push_back(s);
    if (g_needSeed)
    {
        g_in = now_in; g_needSeed = false;
        DebugLog("[CHAT] in-world set taken (" + N((long long)g_in.size()) + " other players) - no join lines for them");
        return;
    }
    std::vector<int> arrived, left;
    mparrive::InWorldDiff(g_in, now_in, &arrived, &left);
    for (size_t i = 0; i < arrived.size(); ++i)
    {
        const std::string name = WordsOf(arrived[i], now).name;
        PushGrey(chatwire::kLineJoin, arrived[i], name, chatwire::JoinLine(name), now);
        DebugLog("[CHAT] join slot " + N(arrived[i]));
    }
    for (size_t i = 0; i < left.size(); ++i)
    {
        const std::string name = WordsOf(left[i], now).name;
        PushGrey(chatwire::kLineLeave, left[i], name, chatwire::LeaveLine(name), now);
        DebugLog("[CHAT] leave slot " + N(left[i]));
    }
    if (!arrived.empty() || !left.empty()) g_popDirty = g_pop;
    g_in = now_in;
}

void TakeDown(MyGUI::Gui* gui, const char* why)
{
    const bool had = g_st != kStNone || !g_ring.lines.empty();
    if (g_cfgDirtyMs != 0) CfgSave();   /* a change of the last second (opacity, a sound switch) is not lost with the world */
    if (gui != 0) DropAll(gui);
    g_optOpen = false; g_overLever = false; g_over = false;
    g_recall.Clear();
    g_ring.Clear(); g_in.clear(); g_needSeed = true; g_words.clear(); g_inRate.clear();
    g_to = chatwire::kToEveryone; g_lastSlot = -1;   /* the last player messaged is not kept past the session */
    g_st = kStNone; g_pop = false;
    ::InterlockedExchange(&g_uiUp, 0);
    if (had) DebugLog(std::string("[CHAT] taken down (") + why + ")");
}

/* the typed text and the who-to word in the colour the message will have. Set every frame: a button's skin gives its caption its own
   colour each time the mouse comes or goes. The codes after item links in the typing line follow the colour (chatwire::Recolour). */
void LineColourTick(MyGUI::Gui* gui)
{
    const int c = chatwire::ToColour(g_to);
    const unsigned rgb = chatwire::ColourHex(c);
    MyGUI::EditBox* e = As<MyGUI::EditBox>(Find(gui, kEdit));
    if (rgb != g_shownRgb)
    {
        if (e != 0 && !g_links.empty())
        {
            const std::string was = e->getCaption().asUTF8(), is = chatwire::Recolour(was, g_shownRgb, rgb);
            if (is != was) { const size_t at = e->getTextCursor(); e->setCaption(MyGUI::UString(is)); e->setTextCursor(at); }
        }
        g_shownRgb = rgb;
    }
    if (e != 0) e->setTextColour(Col(c));
    MyGUI::Button* b = As<MyGUI::Button>(Find(gui, kToBtn));
    if (b != 0) b->setTextColour(Col(c));
}
/* the arrows pressed since the last frame (up minus down): the typing line shows the player's own earlier or later sent line, or at the
   end what they were typing, with its item links as links again. A line that may hold a password stays where it is, uncopied. */
void RecallTick(MyGUI::Gui* gui, int steps)
{
    MyGUI::EditBox* e = steps != 0 ? As<MyGUI::EditBox>(Find(gui, kEdit)) : 0;
    if (e == 0) return;
    std::string raw = e->getCaption().asUTF8(), line = coopbug::CaptionToPlain(raw);
    if (!raw.empty()) ::SecureZeroMemory(&raw[0], raw.size());
    if (chatrecall::Secret(line)) { if (!line.empty()) ::SecureZeroMemory(&line[0], line.size()); return; }
    if (!g_links.empty()) line = chatlink::Expand(line, chatlink::Prune(line, g_links), chatwire::kMaxBytes);
    std::string show;
    bool changed = false;
    int to = g_to;
    for (int i = 0; i < 40 && steps != 0; ++i)
    {
        if (!g_recall.Step(steps > 0, line, &show, &to)) break;
        changed = true;
        steps += steps > 0 ? -1 : 1;
    }
    if (!changed) return;
    if (to != g_to) { g_to = to; DebugLog("[CHAT] to=" + ToLog(g_to) + " (with the recalled line)"); }
    LineColourTick(gui);
    g_links.clear();
    std::string caption;
    const std::vector<chatlink::Seg> segs = chatlink::Split(show);
    for (size_t s = 0; s < segs.size(); ++s)
    {
        if (!segs[s].link) { caption += playerstab::EscapeHash(segs[s].text); continue; }
        caption += chatlink::Tagged(segs[s].k, g_shownRgb);
        g_links.push_back(segs[s].k);
    }
    e->setCaption(MyGUI::UString(caption));
    e->setTextCursor(e->getTextLength());
}
void UpdateOpenBits(MyGUI::Gui* gui, long long now)
{
    MyGUI::EditBox* e = As<MyGUI::EditBox>(Find(gui, kEdit));
    MyGUI::Widget* hint = Find(gui, kHint);
    const std::string to = ToWords(g_to, now) + "  v";
    if (to != g_shownTo)
    {
        g_shownTo = to;
        MyGUI::Button* b = As<MyGUI::Button>(Find(gui, kToBtn));
        if (b != 0) b->setCaption(MyGUI::UString(playerstab::EscapeHash(to)));
        Layout(gui);   /* the who-to button takes its new caption's width; Layout shows the whole row, so the hint is set after it */
    }
    LineColourTick(gui);
    if (e != 0 && hint != 0) hint->setVisible(e->getTextLength() == 0);
    /* typing goes to the chat while it is open: the box, or the who-to list's search line */
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    MyGUI::Widget* root = Find(gui, kRoot);
    MyGUI::Widget* pop = Find(gui, kPop);
    if (im == 0 || root == 0) return;
    if (im->isModalAny()) return;   /* a modal window up keeps the keys */
    MyGUI::Widget* f = im->getKeyFocusWidget();
    if (Inside(f, root) || (pop != 0 && Inside(f, pop))) return;
    MyGUI::Widget* want = pop != 0 ? Find(gui, kPopEdit) : Find(gui, kEdit);
    if (want != 0) im->setKeyFocusWidget(want);
}
void DragTick(MyGUI::Gui* gui)
{
    const LONG serial = ::InterlockedCompareExchange(&g_dragSerial, 0, 0);
    if (serial != g_dragSeen) { g_dragSeen = serial; g_dragFrom = g_cfg; }
    const LONG kind = ::InterlockedCompareExchange(&g_drag, 0, 0);
    if (kind != 0 && g_st == kStOpen)
    {
        const int dx = (int)g_dragX - (int)g_pressX, dy = (int)g_dragY - (int)g_pressY;
        chatwire::Cfg c = g_dragFrom;
        if (kind == 1) { c.x += dx; c.y += dy; } else { c.w += dx; c.h += dy; }
        c.opacity = g_cfg.opacity;
        c.chosen = 1;   /* the player's own place from the first pixel on */
        c = chatwire::FitRect(c, g_vw, g_vh);
        if (c.x != g_cfg.x || c.y != g_cfg.y || c.w != g_cfg.w || c.h != g_cfg.h) { g_cfg = c; Layout(gui); }
    }
    if (::InterlockedExchange(&g_released, 0) != 0) { CfgSave(); g_linesDirty = true; }
}
std::string StateLine(MyGUI::Gui* gui, long long now)
{
    const int shown = gui != 0 ? FadeTick(gui, now, true) : 0;
    return "[CHAT] state to=" + ToLog(g_to) + " open=" + N(g_st == kStOpen ? 1 : 0) + " lines=" + N((long long)g_ring.lines.size())
         + " opacity=" + N(g_cfg.opacity) + " shown=" + N(shown) + " place=" + PlaceWords(g_cfg) + " last=" + N(g_lastSlot)
         + " in-dropped=" + N(g_dropBad + g_dropNotMate + g_dropNotMine + g_dropFast)
         + " options=" + N(g_optOpen ? 1 : 0) + " sounds " + SoundWords() + " sound-played=" + N(g_soundPlayed[0]) + "/" + N(g_soundPlayed[1])
         + "/" + N(g_soundPlayed[2]) + " sound-quiet=" + N(g_soundQuiet) + " sound-refused=" + N(g_soundRefused)
         + " over=" + N(g_over ? 1 : 0) + " chosen=" + N(g_cfg.chosen == 1 ? 1 : 0) + " kept=" + N((long long)g_recall.kept.size());
}

/* ---- CHATLINK: Shift + middle-click on an item puts a link to it in the typing line ----
   The button and Shift are read from the keys' own state, as Enter is (EnterPressed): Kenshi takes its mouse through DirectInput,
   and this only READS the state. What is under the mouse is MyGUI's own mouse-focus widget - an inventory window's section grid
   (its item icons take no mouse: Kenshi_InventoryItem.layout NeedMouse false); items.cpp says which item of which window's
   inventory that cell holds. Only while the chat's typing line is open; a click on the chat itself does nothing. */
bool LinkClickPressed()
{
    const bool down = (::GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0;
    const bool edge = down && !g_midWas;
    g_midWas = down;
    if (!edge || (::GetAsyncKeyState(VK_SHIFT) & 0x8000) == 0) return false;
    HWND fg = ::GetForegroundWindow();
    DWORD pid = 0;
    return fg != 0 && (::GetWindowThreadProcessId(fg, &pid), pid) == ::GetCurrentProcessId();
}
const char* LinkMissWords(int why)
{
    switch (why)
    {
    case kLinkNoWindow:   return "not an inventory window's grid";
    case kLinkNoSection:  return "the window's section was not found";
    case kLinkEmpty:      return "an empty cell";
    case kLinkNoTable:    return "the window map is not bound";
    default:              return "unreadable";
    }
}
/* the link to `f` put in the typing line `e` at its cursor - the one step the Shift + middle-click (LinkTick) and the `chattest link`
   lever share: 1 put; 0 not a link (the item has no name); -1 refused, the line already holds kMaxLinksInLine links; -2 refused,
   the line has no room for its words */
int LinkPut(MyGUI::Gui* gui, MyGUI::EditBox* e, const coop::ItemLinkFacts& f)
{
    chatlink::Link k;
    if (!chatlink::Make(f.name, f.model, f.sid, f.type, f.level, f.artifact != 0, &k)) return 0;
    if (!g_links.empty()) g_links = chatlink::Prune(coopbug::CaptionToPlain(e->getCaption().asUTF8()), g_links);   /* deleted links do not count */
    if (g_links.size() >= chatlink::kMaxLinksInLine)
    {
        DebugLog("[CHAT] link click: the line already holds " + N((long long)g_links.size()) + " links");
        return -1;
    }
    const std::string shown = chatlink::Shown(k);
    const size_t add = chatwire::Utf8Chars(shown);
    if (e->getTextLength() + add > e->getMaxTextLength())
    {
        DebugLog("[CHAT] link click: the line has no room for it (" + N((long long)add) + " more characters)");
        return -2;
    }
    LineColourTick(gui);   /* the line's colour is the one the code after the link goes back to */
    const size_t at = e->getTextCursor();
    e->insertText(MyGUI::UString(chatlink::Tagged(k, g_shownRgb)), at);
    e->setTextCursor(at + add);
    g_links.push_back(k);
    FocusEdit(gui);
    ++g_linkPut;
    DebugLog("[CHAT] link put in the line (kind " + std::string(1, k.kind) + " level " + N(k.level) + " type " + N(f.type)
             + " links " + N((long long)g_links.size()) + " put " + N(g_linkPut) + " sent " + N(g_linkSent) + ")");
    return 1;
}
void LinkTick(MyGUI::Gui* gui, bool click)
{
    MyGUI::EditBox* e = As<MyGUI::EditBox>(Find(gui, kEdit));
    if (e == 0) return;
    if (e->getTextLength() == 0 && !g_links.empty()) g_links.clear();   /* an empty line has no links */
    if (!click) return;
    MyGUI::InputManager* im = MyGUI::InputManager::getInstancePtr();
    if (im == 0 || im->isModalAny()) return;
    MyGUI::Widget* w = im->getMouseFocusWidget();
    if (w == 0 || Inside(w, Find(gui, kRoot)) || (Find(gui, kPop) != 0 && Inside(w, Find(gui, kPop)))) return;
    const MyGUI::IntPoint mp = im->getMousePosition();
    coop::ItemLinkFacts f;
    int why = kLinkNoWindow;
    for (int d = 0; w != 0 && d < 3; ++d, w = w->getParent())   /* the grid, or a child of it */
    {
        const MyGUI::IntCoord c = w->getAbsoluteCoord();
        why = coop::ItemLinkUnderMouse(w, w->getName().c_str(), c.left, c.top, c.width, c.height, mp.left, mp.top, &f);
        if (why == kLinkFound || why == kLinkEmpty || why == kLinkUnreadable) break;
    }
    if (why != kLinkFound || LinkPut(gui, e, f) == 0)
    {
        if (const int sw_qd = (++g_linkMiss, QuietLogDecide(&s_rlLinkMiss, "[CHAT] link click", 0, 0))) RateLogOut(sw_qd, std::string("[CHAT] link click: no item (") + (why == kLinkFound ? "the item has no name" : LinkMissWords(why)) + ")");
    }
}

void TickBody()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    if (gui == 0) return;
    if (!GameplayRunning()) { if (g_st != kStNone || !g_ring.lines.empty()) TakeDown(gui, "the world is not running"); return; }
    const long long now = NowMs();
    int vw = 0, vh = 0;
    ViewSize(&vw, &vh);
    CfgLoad(vw, vh);
    const bool sized = vw != g_vw || vh != g_vh;
    if (sized) { g_vw = vw; g_vh = vh; g_cfg = chatwire::FitRect(g_cfg, vw, vh); g_layoutDirty = true; g_linesDirty = true; }
    PlaceTick(gui, now, sized);
    JoinTick(now);
    const LONG took = ::InterlockedCompareExchange(&g_escTook, 0, 0);
    if (took != g_escSeen) { g_escSeen = took; DebugLog("[CHAT] esc took the pause menu's show"); }
    const int act = (int)::InterlockedExchange(&g_act, kActNone);
    const int esc = (int)::InterlockedExchange(&g_esc, 0);
    const int tabs = (int)::InterlockedExchange(&g_tabN, 0);
    const int recall = (int)::InterlockedExchange(&g_recallN, 0);
    const int pickHas = (int)::InterlockedExchange(&g_pickHas, 0);
    const int openReq = (int)::InterlockedExchange(&g_openReq, 0);
    const bool enter = EnterPressed();   /* every frame, so a held key is one press */
    const bool linkClick = LinkClickPressed();   /* CHATLINK: Shift + middle-click, every frame for the same reason */
    const unsigned chatKey = g_chatKey.Pressed();   /* every frame too */
    if (g_openPress.key != 0) g_openPress.Look(coop::ModKeyIsDown(g_openPress.key));
    if (g_openPress.key == 0 && g_openLetters != 0)
    {
        DebugLog("[CHAT] the press that opened the box was kept out of the typing line (times " + N(g_openLetters) + ")");
        g_openLetters = 0;
    }
    if (enter && g_st == kStOpen) g_enterOpenHeld = false;   /* a new press while the box is open is the player's own Enter */
    if (g_st != kStOpen)
    {
        if (openReq) Open(gui, "players-tab", (int)g_openSlot, now);
        else if (chatKey != 0 && KeyMayOpen())
        {
            Open(gui, modkeys::IsEnter(chatKey) ? "enter" : ("the key " + coop::ModKeyShown(chatKey)).c_str(), g_to, now);
            if (g_st == kStOpen) { g_enterOpenHeld = modkeys::IsEnter(chatKey); g_openPress.Begin(chatKey); }
        }
    }
    else
    {
        if (openReq) { g_to = (int)g_openSlot; DropPop(gui); DebugLog("[CHAT] to=" + ToLog(g_to) + " (players-tab)"); }
        if (pickHas) Pick(gui, (int)g_pickTo, g_pickWhy == 2 ? "name" : "list");
        for (int i = 0; i < tabs && i < 8; ++i) g_to = chatwire::TabNext(g_to, g_lastSlot);
        if (tabs > 0) DebugLog("[CHAT] to=" + ToLog(g_to) + " (tab)");
        RecallTick(gui, recall);
        if (act == kActToList) { if (g_pop) DropPop(gui); else OpenPop(gui, now); }
        else if (act == kActOptions)
        {
            if (g_optOpen) { DropOpt(gui); DebugLog("[CHAT] options closed (OPTIONS)"); }
            else if (OpenOpt(gui)) DebugLog("[CHAT] options opened");
            else ErrorLog("[CHAT] the options window could not be built (a Kenshi skin was not made)");
            FocusEdit(gui);
        }
        else if (act == kActOptClose) { DropOpt(gui); FocusEdit(gui); DebugLog("[CHAT] options closed (close)"); }
        else if (act == kActSearchPick) PickFirst(gui, now);
        else if (act == kActAccept)
        {
            MyGUI::EditBox* line = As<MyGUI::EditBox>(Find(gui, kEdit));
            const bool empty = line == 0 || chatwire::CleanTyped(coopbug::CaptionToPlain(line->getCaption().asUTF8())).empty();
            if (g_enterOpenHeld && empty)
            {
                if (const int sw_qd = (++g_enterOpenSwallowed, QuietLogDecide(&s_rlEnterOpenSwallowed, "[CHAT] the Enter that", 0, 0))) RateLogOut(sw_qd, "[CHAT] the Enter that opened the box reached the typing line - not taken as a send (" + N(g_enterOpenSwallowed) + ")");
            }
            else SendFromBox(gui, now);
        }
        else if (act == kActClose) Close(gui, "close", true);
        if (esc && g_st == kStOpen)
        {
            if (g_pop) { DropPop(gui); FocusEdit(gui); }
            else if (g_optOpen) { DropOpt(gui); FocusEdit(gui); DebugLog("[CHAT] options closed (esc)"); }
            else { Close(gui, "esc", true); EscHoldStart(); }
        }
        OptTick(gui, now);
        if (g_st == kStOpen) LinkTick(gui, linkClick);   /* CHATLINK */
    }
    if (g_st == kStNone && !g_ring.lines.empty() && !EnsureBuilt(gui)) return;
    if (g_st == kStNone) return;
    if (Find(gui, kRoot) == 0 || Find(gui, kBg) == 0) { if (!BuildAll(gui)) { g_st = kStNone; ::InterlockedExchange(&g_uiUp, 0); return; } }
    DragTick(gui);
    const LONG op = ::InterlockedExchange(&g_opNew, -1);
    if (op >= 0 && op != g_cfg.opacity)
    {
        g_cfg.opacity = (int)op;
        ShowOpacity(gui);
        g_cfgDirtyMs = now;
    }
    if (g_layoutDirty) Layout(gui);
    OverTick(gui);
    WheelTick(gui);
    if ((g_linesDirty || g_builtW != ViewW(gui)) && ::InterlockedCompareExchange(&g_drag, 0, 0) != 2) RebuildLines(gui, now);
    if (g_pop && (g_popDirty || ::InterlockedExchange(&g_searchDirty, 0) != 0)) FillPopRows(gui, now);
    FadeTick(gui, now, false);
    if (g_st == kStOpen) UpdateOpenBits(gui, now);
    if (g_cfgDirtyMs != 0 && now - g_cfgDirtyMs > 1000) CfgSave();
    ::InterlockedExchange(&g_uiUp, g_st == kStOpen ? 1 : 0);
}
__declspec(noinline) void TickInner()
{
    EscHoldOn();                 /* an ESC hold that is over ends here, so a later ESC opens the pause menu again */
    TickBody();
    g_busyPrev = OtherBusy();    /* read by the next tick's chat key */
}

/* ---- the lever (TEST-ONLY): only fixed words and numbers, never free text ---- */
std::vector<std::string> g_cmdArgs;
std::string g_cmdResult;
bool ParseTo(const std::string& s, int* to)
{
    if (s == "everyone") { *to = chatwire::kToEveryone; return true; }
    if (s == "faction") { *to = chatwire::kToFaction; return true; }
    if (s.empty() || s.size() > 5) return false;
    for (size_t i = 0; i < s.size(); ++i) if (s[i] < '0' || s[i] > '9') return false;
    *to = atoi(s.c_str());
    return true;
}
std::string Arg(size_t i) { return i < g_cmdArgs.size() ? g_cmdArgs[i] : std::string(); }
bool FillSample(MyGUI::Gui* gui, int k)
{
    MyGUI::EditBox* e = As<MyGUI::EditBox>(Find(gui, kEdit));
    if (e == 0 || k < 1 || k > chatwire::kSampleCount) return false;
    e->setCaption(MyGUI::UString(playerstab::EscapeHash(chatwire::Sample(k))));
    return true;
}
/* TEST-ONLY `chattest link <1-40> [uid]` / `chattest garbage` (command_channel `chattest`, which sends `test ...` to this lever):
   link: the typing line opened (TO kept) and emptied, then <n> links to the first item in the inventory of the loaded character
     <uid> (none given: the first selected character) put in it through LinkPut - the Shift + middle-click's own step, its 16-link and room checks included - and the
     line sent through SendFromBox, Enter's own send (Prune, Expand, encode). The result says how many were put, refused and sent.
   garbage: a line of three broken link codes (chatlink::GarbageLine) sent through SendWire with Expand skipped, so the receivers'
     `[CHAT] in ... links=0` line shows their Split read it as plain text. */
void TestInner(MyGUI::Gui* gui, long long now)
{
    const std::string what = Arg(1);
    if (what == "garbage" && Arg(2).empty())
    {
        const std::string text = chatlink::GarbageLine();
        size_t links = 0, plain = 0;
        chatlink::Count(text, &links, &plain);
        const int plan = SendWire(text, now);
        g_cmdResult = "ok chattest garbage plan=" + N((long long)plan) + " links=" + N((long long)links) + " plain=" + N((long long)plain);
        DebugLog("[CHAT] " + g_cmdResult);
        return;
    }
    const std::string ns = Arg(2);
    bool digits = !ns.empty() && ns.size() <= 2;
    for (size_t i = 0; i < ns.size(); ++i) if (ns[i] < '0' || ns[i] > '9') digits = false;
    const int n = digits ? atoi(ns.c_str()) : 0;
    const std::string us = Arg(3);   /* the optional character uid */
    unsigned long long uv = 0;
    bool uidOk = us.size() <= 10;
    for (size_t i = 0; i < us.size(); ++i) { if (us[i] < '0' || us[i] > '9') uidOk = false; else uv = uv * 10 + (unsigned long long)(us[i] - '0'); }
    if (!us.empty() && (uv == 0 || uv > 0xFFFFFFFFULL)) uidOk = false;
    if (what != "link" || n < 1 || n > 40 || !uidOk) { g_cmdResult = "error chattest usage: chattest link <1-40> [uid] | chattest garbage"; return; }
    const unsigned int uid = (unsigned int)uv;
    unsigned int used = 0;
    coop::ItemLinkFacts f;
    const int why = coop::ItemLinkFirstOfCharacter(&f, uid, &used);
    if (why != kLinkFound)
    {
        g_cmdResult = std::string("error chattest link: no item (") + (why == kLinkNoWindow ? (uid != 0 ? "no loaded character has this uid" : "no character selected")
                      : (why == kLinkEmpty ? (uid != 0 ? "the character carries nothing" : "the selected character carries nothing") : "the inventory could not be read"))
                      + ") uid=" + N((long long)used);
        DebugLog("[CHAT] " + g_cmdResult);
        return;
    }
    if (g_st != kStOpen) Open(gui, "lever", g_to, now);
    MyGUI::EditBox* e = g_st == kStOpen ? As<MyGUI::EditBox>(Find(gui, kEdit)) : 0;
    if (e == 0) { g_cmdResult = "error chattest link: the chat is not open"; return; }
    e->setCaption(MyGUI::UString());
    g_links.clear();
    int put = 0, full = 0, room = 0, noName = 0;
    for (int i = 0; i < n; ++i)
    {
        const int r = LinkPut(gui, e, f);
        if (r == 1) ++put; else if (r == -1) ++full; else if (r == -2) ++room; else ++noName;
    }
    const size_t held = g_links.size();
    std::string wire;
    const int plan = SendFromBox(gui, now, &wire);
    size_t links = 0, plain = 0;
    chatlink::Count(wire, &links, &plain);
    g_cmdResult = "ok chattest link asked=" + N((long long)n) + " put=" + N((long long)put) + " refused-full=" + N((long long)full)
                + " refused-room=" + N((long long)room) + " no-name=" + N((long long)noName) + " held=" + N((long long)held)
                + " plan=" + N((long long)plan) + " sent-links=" + N((long long)links) + " plain=" + N((long long)plain) + " uid=" + N((long long)used);
    DebugLog("[CHAT] " + g_cmdResult);
}
/* the most words each command has: a command with more is refused, so no free text rides in on one */
size_t MaxWords(const std::string& v)
{
    if (v == "test") return 4;   /* chattest link <n> [uid] | chattest garbage */
    if (v == "open" || v == "click" || v == "opacity" || v == "tick" || v == "over" || v == "arrow") return 2;
    if (v == "send") return 4;
    if (v == "fill" || v == "tolist") return 3;
    if (v == "move") return 5;
    return 1;   /* state, tab, esc, close, options, and a verb the lever does not have */
}
__declspec(noinline) void CmdInner()
{
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    const long long now = NowMs();
    const std::string verb = Arg(0);
    if (g_cmdArgs.size() > MaxWords(verb)) { g_cmdResult = "error chat usage: more words than the command takes"; return; }
    if (verb == "state") { g_cmdResult = StateLine(gui, now); DebugLog(g_cmdResult); g_cmdResult = "ok chat " + g_cmdResult.substr(7); return; }
    if (gui == 0 || !GameplayRunning()) { g_cmdResult = "error chat no-world"; return; }
    if (verb == "test") { TestInner(gui, now); return; }   /* TEST-ONLY chattest */
    int to = 0;
    if (verb == "open")
    {
        if (!ParseTo(Arg(1), &to)) { g_cmdResult = "error chat usage: open everyone|faction|<slot>"; return; }
        if (g_st == kStOpen) { g_to = to; DebugLog("[CHAT] to=" + ToLog(g_to) + " (lever)"); }
        else Open(gui, "lever", to, now);
        g_cmdResult = g_st == kStOpen ? "ok chat open" : "error chat not-built";
        return;
    }
    if (verb == "send")
    {
        const int k = atoi(Arg(3).c_str());
        if (!ParseTo(Arg(1), &to) || Arg(2) != "sample" || k < 1 || k > chatwire::kSampleCount) { g_cmdResult = "error chat usage: send everyone|faction|<slot> sample <1-4>"; return; }
        if (g_st != kStOpen) Open(gui, "lever", to, now); else g_to = to;
        MyGUI::EditBox* line = As<MyGUI::EditBox>(Find(gui, kEdit));
        if (g_st != kStOpen || line == 0 || !FillSample(gui, k)) { g_cmdResult = "error chat not-open"; return; }
        line->eventEditSelectAccept(line);   /* the typing line's own Enter: the next tick sends */
        g_cmdResult = "ok chat send";
        return;
    }
#ifdef SW_DEV_BUILD
    if (verb == "over")
    {
        /* the bar and the ground as if the mouse were over the chat, until `off` or the world is left: for pictures */
        if (Arg(1) != "on" && Arg(1) != "off") { g_cmdResult = "error chat usage: over on|off"; return; }
        g_overLever = Arg(1) == "on";
        g_cmdResult = "ok chat over " + Arg(1);
        return;
    }
#endif
    if (g_st != kStOpen && verb != "move" && verb != "opacity") { g_cmdResult = "error chat not-open"; return; }
    if (verb == "fill")
    {
        const int k = atoi(Arg(2).c_str());
        g_cmdResult = (Arg(1) == "sample" && FillSample(gui, k)) ? "ok chat fill" : "error chat usage: fill sample <1-4>";
        return;
    }
    if (verb == "tolist")
    {
        if (!g_pop) OpenPop(gui, now);
        if (!g_pop) { g_cmdResult = "error chat tolist not-built"; return; }
        if (Arg(1) == "search")
        {
            const std::string letters = Arg(2);
            for (size_t i = 0; i < letters.size(); ++i)
                if (!((letters[i] >= 'a' && letters[i] <= 'z') || (letters[i] >= 'A' && letters[i] <= 'Z') || (letters[i] >= '0' && letters[i] <= '9')))
                { g_cmdResult = "error chat usage: tolist search <letters>"; return; }
            MyGUI::EditBox* se = As<MyGUI::EditBox>(Find(gui, kPopEdit));
            if (se != 0) se->setCaption(MyGUI::UString(letters));
            FillPopRows(gui, now);
        }
        MyGUI::Widget* rows = Find(gui, kPopRows);
        g_cmdResult = "ok chat tolist rows=" + N(rows != 0 ? (long long)rows->getChildCount() - 1 : -1);
        return;
    }
#ifdef SW_DEV_BUILD
    if (verb == "arrow")
    {   /* one press of the up or down arrow in the typing line: OnLineKey's own count, taken at the next tick */
        if (Arg(1) != "up" && Arg(1) != "down") { g_cmdResult = "error chat usage: arrow up|down"; return; }
        if (Arg(1) == "up") ::InterlockedIncrement(&g_recallN); else ::InterlockedDecrement(&g_recallN);
        g_cmdResult = "ok chat arrow " + Arg(1);
        return;
    }
#endif
    if (verb == "tab") { ::InterlockedIncrement(&g_tabN); g_cmdResult = "ok chat tab"; return; }
    if (verb == "click")
    {
        const int n = atoi(Arg(1).c_str());
        if (n < 1 || (size_t)n > g_ring.lines.size()) { g_cmdResult = "error chat usage: click <line from the newest, 1 = newest>"; return; }
        if (g_linesDirty) RebuildLines(gui, now);
        const std::string seq = N(g_ring.lines[g_ring.lines.size() - (size_t)n].seq);
        MyGUI::Widget* canvas = Find(gui, kCanvas);
        const size_t c = canvas != 0 ? canvas->getChildCount() : 0;
        for (size_t i = 0; i < c; ++i)
        {
            MyGUI::Widget* l = canvas->getChildAt(i);
            if (l != 0 && l->getUserString("seq") == seq && !l->getUserString("slot").empty())
            { l->eventMouseButtonClick(l); g_cmdResult = "ok chat click slot " + l->getUserString("slot"); return; }
        }
        g_cmdResult = "error chat click: that line has no player's name to click";
        return;
    }
    if (verb == "opacity")
    {
        const int v = atoi(Arg(1).c_str());
        if (Arg(1).empty() || v < 0 || v > 100) { g_cmdResult = "error chat usage: opacity <0-100>"; return; }
        MyGUI::ScrollBar* sb = As<MyGUI::ScrollBar>(Find(gui, kOpBar));
        if (sb != 0) sb->setScrollPosition((size_t)v);
        ::InterlockedExchange(&g_opNew, v);
        g_cmdResult = "ok chat opacity";
        return;
    }
    if (verb == "move")
    {
        chatwire::Cfg c;
        c.x = atoi(Arg(1).c_str()); c.y = atoi(Arg(2).c_str()); c.w = atoi(Arg(3).c_str()); c.h = atoi(Arg(4).c_str()); c.opacity = g_cfg.opacity; c.chosen = 1;
        if (Arg(4).empty()) { g_cmdResult = "error chat usage: move <x> <y> <w> <h>"; return; }
        g_cfg = chatwire::FitRect(c, g_vw > 0 ? g_vw : 1280, g_vh > 0 ? g_vh : 720);
        g_layoutDirty = true; g_linesDirty = true;
        if (Find(gui, kRoot) != 0) Layout(gui);
        CfgSave();
        g_cmdResult = "ok chat move " + PlaceWords(g_cfg);
        return;
    }
    if (verb == "esc")
    {
        /* the engine's own pause-menu show while the window is open: detour_pauseMenuShow must refuse it */
        const bool r = UiMenuCommand("ingame");
        g_cmdResult = std::string("ok chat esc show-said=") + (r ? "1" : "0") + " menu-visible=" + N(UiPauseMenuVisible());
        return;
    }
    if (verb == "close") { Close(gui, "lever", true); g_cmdResult = "ok chat close"; return; }
    if (verb == "options")
    {
        /* OPTIONS' own handler: the next tick opens (or closes) CHAT OPTIONS, as a click would */
        MyGUI::Widget* b = Find(gui, kOptBtn);
        if (b == 0) { g_cmdResult = "error chat options not-built"; return; }
        b->eventMouseButtonClick(b);
        g_cmdResult = "ok chat options";
        return;
    }
    if (verb == "tick")
    {
        /* a tick box's own handler (1 EVERYONE, 2 MY FACTION, 3 private): the next tick flips that switch, as a click would */
        const int k = atoi(Arg(1).c_str());
        if (k < 1 || k > chatwire::kSoundKinds) { g_cmdResult = "error chat usage: tick <1-3>"; return; }
        MyGUI::Widget* t = g_optOpen ? Find(gui, kOptTick[k - 1]) : 0;
        if (t == 0) { g_cmdResult = "error chat tick: the options window is not open"; return; }
        t->eventMouseButtonClick(t);
        g_cmdResult = "ok chat tick " + N(k);
        return;
    }
    g_cmdResult = "error chat usage: open|send|fill|tolist|tab|click|opacity|move|esc|close|options|tick|over|arrow|state";
}
__declspec(noinline) void CmdCatching() { try { CmdInner(); } catch (...) { g_cmdResult = "error chat threw"; } }
/* a C++ throw out of the frame work: counted (ChatTick turns the chat off at the third), one log line at most every 5 s */
__declspec(noinline) void TickCatching()
{
    try { TickInner(); }
    catch (...)
    {
        ++g_softStrikes;
        const long long now = NowMs();
        if (g_throwLogMs == 0 || now - g_throwLogMs > 5000)
        {
            g_throwLogMs = now;
            DebugLog("[CHAT] a C++ exception in the chat's frame work (" + N(g_softStrikes) + " so far; the third turns the chat off)");
        }
    }
}

int Filter(unsigned long code) { ::InterlockedExchange(&g_lastCode, (LONG)code); return EXCEPTION_EXECUTE_HANDLER; }
int IsMemoryFault(unsigned long c) { return (c == 0xC0000005ul || c == 0xC0000006ul || c == 0xC00000FDul || c == 0x80000001ul || c == 0x80000002ul) ? 1 : 0; }
/* the SEH frames: no local object with a destructor in any of them */
int TickGuarded()
{
    __try { TickCatching(); }
    __except (Filter(GetExceptionCode())) { return 1; }
    return 0;
}
int CmdGuarded()
{
    __try { CmdCatching(); }
    __except (Filter(GetExceptionCode())) { return 1; }
    return 0;
}
const char* g_downWhy = "";
__declspec(noinline) void TakeDownInner() { TakeDown(MyGUI::Gui::getInstancePtr(), g_downWhy); }
__declspec(noinline) void TakeDownCatching() { try { TakeDownInner(); } catch (...) {} }
int TakeDownGuarded()
{
    __try { TakeDownCatching(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
    return 0;
}
void Latch(const char* where)
{
    const unsigned long code = (unsigned long)(LONG)g_lastCode;
    const int mem = IsMemoryFault(code);
    if (!mem) ++g_softStrikes;
    const int off = (mem || g_softStrikes >= 3) ? 1 : 0;
    char b[300];
    _snprintf(b, 299, "[CHAT] a MyGUI call faulted in %s (code 0x%08lX, %s) - %s", where, code,
              mem ? "a memory fault" : "a C++ throw or other", off ? "the chat is OFF for the rest of this process" : "retried on the next frame");
    b[299] = 0;
    ErrorLog(b);
    if (!off) return;
    ::InterlockedExchange(&g_off, 1);
    ::InterlockedExchange(&g_uiUp, 0);
    g_downWhy = "the chat was turned off after a fault";
    TakeDownGuarded();
}
/* ---- the message sound: AK::SoundEngine::PostEvent(const char* event, AkGameObjectID object, AkUInt32 flags, AkCallbackFunc,
   void* cookie, AkUInt32 externals, AkExternalSourceInfo*, AkPlayingID) - the game's own export, bound through the table row
   SoundPostEvent. Every interface click the game plays is this call with object 0x6E and the rest 0 (1.0.65 0x720E01..0x720E12
   for Prospect_Click; 71 such calls post General_Click). Returns the playing id, 0 when the engine refused the event. ---- */
/* rk1: CALL-ONLY - this mod only calls the export through this address (PostEventGuarded / SetSwitchGuarded below), never
   hooks or writes it, so another mod's 5-byte jump at its start is accepted by the gate (addresses.h, src/common/addrhooked.h) */
unsigned long long kSoundPostEventRva = 0; AddrReg kSoundPostEventRva_reg("SoundPostEvent", &kSoundPostEventRva, kAddrUseCallOnly);
typedef unsigned long (*PostEventFn)(const char*, unsigned long long, unsigned long, void*, void*, unsigned long, void*, unsigned long);
const unsigned long long kUiSoundObject = 0x6E;
/* the SEH frame: no local object with a destructor */
int PostEventGuarded(PostEventFn fn, const char* ev, unsigned long* id)
{
    __try { *id = fn(ev, kUiSoundObject, 0, 0, 0, 0, 0, 0); }
    __except (Filter(GetExceptionCode())) { return 1; }
    return 0;
}
/* T-546: AK::SoundEngine::SetSwitch(const char* group, const char* state, AkGameObjectID object) - the game's own export by name
   (1.0.65 0xA82010, ?SetSwitch@SoundEngine@AK@@YA?AW4AKRESULT@@PEBD0_K@Z), bound through the table row SoundSetSwitch. The game
   plays its notification sounds with two calls (1.0.65 FUN_140257cc0, called by Research::setResearched for its research-complete
   sound): SetSwitch("Notifications", state, 0x6E) then PostEvent("Notifications", 0x6E, 0...). The state (e.g. "Thing_Complete")
   is a STATE of the switch group "Notifications", not an event: posted alone it is refused (run T1314). Returns an AKRESULT,
   1 = AK_Success (the export returns 15 when either name is unknown). */
/* rk1: CALL-ONLY, as SoundPostEvent above */
unsigned long long kSoundSetSwitchRva = 0; AddrReg kSoundSetSwitchRva_reg("SoundSetSwitch", &kSoundSetSwitchRva, kAddrUseCallOnly);
typedef unsigned long (*SetSwitchFn)(const char*, const char*, unsigned long long);
const char* const kNotificationEvent = "Notifications";   /* the switch group AND the event the game posts after setting it */
/* the SEH frame: no local object with a destructor */
int SetSwitchGuarded(SetSwitchFn fn, const char* group, const char* state, unsigned long* res)
{
    __try { *res = fn(group, state, kUiSoundObject); }
    __except (Filter(GetExceptionCode())) { return 1; }
    return 0;
}
/* a received message of `kind` was kept: its sound, when chatwire::SoundToPlay says so. Counts only in the log, at most one line
   every 5 seconds (no rate limit on the sound itself). A fault turns the message sounds off for the rest of the process. */
void PlayMessageSound(int kind, long long now)
{
    /* no sound before the world runs and the player's sound switches are read (CfgLoad on the first in-game frame): the line is not
       shown then (TakeDown), and the switches are not known yet (review T-815 #1) */
    if (!g_cfgRead || !GameplayRunning()) { ++g_soundQuiet; return; }
    const char* ev = chatwire::SoundToPlay(g_sounds, kind, g_st == kStOpen);
    if (ev == 0) { ++g_soundQuiet; return; }
    if (::InterlockedCompareExchange(&g_soundOff, 0, 0) != 0) return;
    const unsigned long long at = AddrOk() != 0 ? AddrAbs(kSoundPostEventRva) : 0ull;
    if (at == 0)
    {
        if (!g_soundNoAddrSaid) { g_soundNoAddrSaid = true; ErrorLog("[CHAT] no message sound: the address table has no usable SoundPostEvent row"); }
        return;
    }
    unsigned long id = 0;
    if (PostEventGuarded((PostEventFn)at, ev, &id) != 0)
    {
        ::InterlockedExchange(&g_soundOff, 1);
        char b[200];
        _snprintf(b, 199, "[CHAT] the message sound call faulted (code 0x%08lX) - message sounds are OFF for the rest of this process", (unsigned long)(LONG)g_lastCode);
        b[199] = 0;
        ErrorLog(b);
        return;
    }
    if (id == 0) ++g_soundRefused; else ++g_soundPlayed[kind];
    if (g_soundLogMs != 0 && now - g_soundLogMs < 5000) return;
    g_soundLogMs = now;
    DebugLog(std::string("[CHAT] sound ") + KindLog(kind) + (id == 0 ? " refused by the sound engine" : " played") + " - so far played everyone "
             + N(g_soundPlayed[0]) + ", faction " + N(g_soundPlayed[1]) + ", private " + N(g_soundPlayed[2]) + "; refused " + N(g_soundRefused)
             + "; quiet (switch off or window open) " + N(g_soundQuiet));
}

/* the third C++ throw out of the frame work: the chat goes for the rest of the process, as after a memory fault */
void LatchThrows()
{
    ErrorLog("[CHAT] a C++ exception in the chat's frame work for the third time - the chat is OFF for the rest of this process");
    ::InterlockedExchange(&g_off, 1);
    ::InterlockedExchange(&g_uiUp, 0);
    g_downWhy = "the chat was turned off after a fault";
    TakeDownGuarded();
}

}   // namespace

void ChatTick()
{
    if (::InterlockedCompareExchange(&g_off, 0, 0) != 0) return;
    if (TickGuarded() != 0) { Latch("a world"); return; }
    if (g_softStrikes >= 3) LatchThrows();
}

void ChatTitleTick()
{
    if (::InterlockedCompareExchange(&g_off, 0, 0) != 0) return;
    if (g_st == kStNone && g_ring.lines.empty()) return;
    g_downWhy = "the world was left";
    if (TakeDownGuarded() != 0) Latch("the title screen");
}

int ChatTakesEscape()
{
    if (::InterlockedCompareExchange(&g_off, 0, 0) != 0) return 0;
    if (::InterlockedCompareExchange(&g_uiUp, 0, 0) == 0)
    {
        if (!EscHoldOn()) return 0;   /* the ESC that just closed the window: the menu stays shut for it too */
        ::InterlockedIncrement(&g_escTook);
        return 1;
    }
    ::InterlockedExchange(&g_esc, 1);
    ::InterlockedIncrement(&g_escTook);
    return 1;
}

void ChatLiveIn(int originSlot, const void* p, unsigned n)
{
    if (::InterlockedCompareExchange(&g_off, 0, 0) != 0) return;
    try
    {
        const long long now = NowMs();
        int kind = 0, target = -1;
        std::string text;
        if (!chatwire::Decode(p, (size_t)n, &kind, &target, &text)) { InDropped(&g_dropBad, "malformed", originSlot, now); return; }
        const int me = StoreMySlot();
        if (originSlot == me) return;
        const int verdict = chatwire::AcceptIn(kind, target, me, kind == chatwire::kFaction && TeamSameAnyThread(me, originSlot));
        if (verdict == chatwire::kInNotMate) { InDropped(&g_dropNotMate, "a faction line from outside this faction", originSlot, now); return; }
        if (verdict != chatwire::kInTake) { InDropped(&g_dropNotMine, "a private line for another player", originSlot, now); return; }
        if (!chatwire::RateTake(&g_inRate[originSlot], now)) { InDropped(&g_dropFast, "more lines a second than are kept", originSlot, now); return; }
        chatwire::Entry e;
        e.kind = kind; e.dir = chatwire::kIn; e.slot = originSlot; e.text = text;   /* the name is found by the tick */
        Push(e, now);
        size_t inLinks = 0, inPlain = 0;
        chatlink::Count(text, &inLinks, &inPlain);   /* CHATLINK: the links this line draws (Split's reading) and its plain bytes */
        DebugLog(std::string("[CHAT] in ") + KindLog(kind) + " from slot " + N(originSlot) + " chars=" + N((long long)chatwire::Utf8Chars(text))
                 + " links=" + N((long long)inLinks) + " plain=" + N((long long)inPlain));
        PlayMessageSound(kind, now);
    }
    catch (...) { DebugLog("[CHAT] a C++ exception reading a chat message; it is dropped"); }
}

void ChatOpenTo(int slot)
{
    ::InterlockedExchange(&g_openSlot, (LONG)slot);
    ::InterlockedExchange(&g_openReq, 1);
}
/* T-810: a money line, kept as a join line is (the name in it clickable when the sentence starts with it) */
void ChatMoneyLine(int slot, const std::string& name, const std::string& sentence)
{
    PushGrey(chatwire::kLineMoney, slot, name, sentence, NowMs());
    DebugLog("[CHAT] money line kept (slot " + N(slot) + ")");
}
/* a grey notice line (hire.cpp's refused recruit), on the money line's road */
void ChatNoticeLine(int slot, const std::string& name, const std::string& sentence)
{
    PushGrey(chatwire::kLineMoney, slot, name, sentence, NowMs());
    DebugLog("[CHAT] notice line kept (slot " + N(slot) + ")");
}
/* T-1393: the name a ping shows - this player's own name for this game's slot (or slot -1: this player before the slot is
   known), else this game's name for that slot, as a chat line names its sender */
std::string ChatPlayerName(int slot)
{
    if (slot < 0 || slot == StoreMySlot()) return MyName();
    return WordsOf(slot, NowMs()).name;
}
/* T-1393: a ping's chat line ("<name> pinged a spot." / "... on the map.", pingwire::ChatLine), kept as a notice line is but in the
   normal chat text colour (chatwire kLinePing); a
   teammate's ping (sound true) plays the chat message sound of a teammate's message - the MY FACTION kind, so it is switched off
   with that chat sound and quiet while the chat window is open, as a message is */
void ChatPingLine(int slot, int kind, bool sound)
{
    const long long now = NowMs();
    const std::string name = ChatPlayerName(slot);
    PushGrey(chatwire::kLinePing, slot, name, pingwire::ChatLine(name, kind), now);   /* review fold 10: the normal chat text colour */
    if (sound) PlayMessageSound(chatwire::kFaction, now);
    DebugLog("[CHAT] ping line kept (slot " + N(slot) + ", " + pingwire::KindWord(kind) + (sound ? ", sound asked)" : ")"));
}
/* T-546: an interface sound by event name on the message sounds' road (PostEventGuarded, kUiSoundObject, g_soundOff) */
int ChatPlayUiEvent(const char* ev)
{
    if (ev == 0 || !GameplayRunning()) return -1;
    if (::InterlockedCompareExchange(&g_soundOff, 0, 0) != 0) return -2;
    const unsigned long long at = AddrOk() != 0 ? AddrAbs(kSoundPostEventRva) : 0ull;
    if (at == 0) return -3;
    unsigned long id = 0;
    if (PostEventGuarded((PostEventFn)at, ev, &id) != 0)
    {
        ::InterlockedExchange(&g_soundOff, 1);
        char b[240];
        _snprintf(b, 239, "[CHAT] the interface sound call (%.40s) faulted (code 0x%08lX) - message and interface sounds are OFF for the rest of this process", ev, (unsigned long)(LONG)g_lastCode);
        b[239] = 0;
        ErrorLog(b);
        return -2;
    }
    return id == 0 ? 0 : 1;
}
/* T-546: one of the game's notification sounds by its "Notifications" switch state, exactly as the game plays it (FUN_140257cc0):
   SetSwitch("Notifications", state, 0x6E) then PostEvent("Notifications"). Same gates and fault latch as ChatPlayUiEvent. */
int ChatPlayNotification(const char* state, unsigned long* switchResult)
{
    if (switchResult != 0) *switchResult = 0;
    if (state == 0 || !GameplayRunning()) return -1;
    if (::InterlockedCompareExchange(&g_soundOff, 0, 0) != 0) return -2;
    const unsigned long long sw = AddrOk() != 0 ? AddrAbs(kSoundSetSwitchRva) : 0ull;
    const unsigned long long at = AddrOk() != 0 ? AddrAbs(kSoundPostEventRva) : 0ull;
    if (sw == 0 || at == 0) return -3;
    unsigned long res = 0;
    if (SetSwitchGuarded((SetSwitchFn)sw, kNotificationEvent, state, &res) != 0)
    {
        ::InterlockedExchange(&g_soundOff, 1);
        char b[240];
        _snprintf(b, 239, "[CHAT] the sound switch call (Notifications/%.40s) faulted (code 0x%08lX) - message and interface sounds are OFF for the rest of this process", state, (unsigned long)(LONG)g_lastCode);
        b[239] = 0;
        ErrorLog(b);
        return -2;
    }
    if (switchResult != 0) *switchResult = res;
    if (res != 1) return -4;
    unsigned long id = 0;
    if (PostEventGuarded((PostEventFn)at, kNotificationEvent, &id) != 0)
    {
        ::InterlockedExchange(&g_soundOff, 1);
        char b[240];
        _snprintf(b, 239, "[CHAT] the interface sound call (Notifications/%.40s) faulted (code 0x%08lX) - message and interface sounds are OFF for the rest of this process", state, (unsigned long)(LONG)g_lastCode);
        b[239] = 0;
        ErrorLog(b);
        return -2;
    }
    return id == 0 ? 0 : 1;
}

std::string ChatCommand(const std::string& args)
{
    if (::InterlockedCompareExchange(&g_off, 0, 0) != 0) return "error chat off";
    g_cmdArgs.clear();
    size_t i = 0;
    while (i < args.size())
    {
        while (i < args.size() && args[i] == ' ') ++i;
        size_t j = i;
        while (j < args.size() && args[j] != ' ') ++j;
        if (j > i) g_cmdArgs.push_back(args.substr(i, j - i));
        i = j;
    }
    g_cmdResult.clear();
    if (CmdGuarded() != 0) { Latch("the chat lever"); return "error chat faulted"; }
    return g_cmdResult;
}

}   // namespace coop

// dlgsaid.cpp - T-1516 design B (owner decision 2039 a, 2026-12-04; F2447): A LIMITED DIALOGUE LINE COUNTS ONCE PER WORLD OR ONCE
// PER PLAYER. The game side of the world server's said table (src/common/dlgsaidwire.h holds the rows, the wire, the merge rule
// and the offer test).
//
// WHAT THE ENGINE KEEPS (Read, F2447; decomp_6784a0.txt:426-427, decomp_674890.txt:74-75, decomp_683170.txt:27-28): each dialogue
// line object holds its wait in hours (+0x268, a float; once-only = 5000) and the world time it was last said (+0x270, a double;
// -99.0 = never, dlgsd::kLineNever) - the MARK, set by the line-text routine 0x674890 (sayLine 0x682F10) and by replyClicked 0x683170, each followed at
// once by _doActions 0x67FAD0 with the same conversation and line - one per line id for the whole game; the line test 0x6784A0
// refuses the line while wait > 0 and the time since the mark is under the wait; the game's own save keeps the mark.
// ACTIVE ONLY IN A MULTIPLAYER WORLD (review folds 3 / 4): while the world-server link is up AND the line test's hook AND the
// _doActions hook are installed. Otherwise nothing here touches a mark or refuses a line - the engine's own marks and test decide,
// exactly as single player - with one exception (re-check 2026-12-04 item 1, dlgsd::MarkTaken): while the link is down in the SAME
// game of the world the mod was last linked in (no world loaded since - dlgsd::SameGame on StoreWorldGenNow), marks are still taken at
// the mark and their lines refused until recorded (the queue waits for the link, L6), so play's marks never wait on the lines for a load
// pass. Such a mark is KEPT ON THE LINE (fold 4, dlgsd::KeepOnLine) - the engine refuses the line itself and any save keeps it - and set
// back only when the world's row for it is in (DlgSaidNoteRows, dlgsd::RowConfirms) or when its row is this game's own (no row to wait
// for); a load pass skips a line that still holds a kept mark (dlgsd::StillKept), so the carry road never records it twice.
// WHILE ACTIVE. (1) THE MARK (review 2, M1-M3): hire.cpp detour_doActions' entry - before any line action or skip road - asks
// DlgSaidMarked; a marked limited line is set back to never and queued with THAT conversation's speaker (+0x150) and hearer (its
// target, +0x158) read there and then (DlgSaidAtMark); the hearer is classified at once: this game's own player's character (its
// faction), another player's character copy (TkPeerTarget) with the slot its faction's record id names (StandInRecordSlot, L7), or
// no player. Until the safe point records its row the line is refused for every scope (dlgsd::OfferUndecided - review 2, fold 3).
// No sweep: every engine mark reaches _doActions' entry (both marking routines call it next), and the load passes carry the rest.
// (2) The scope: 'W' for a world line (dlgsaidlist.h; a speaker-dependent line when the speaker's template is flagged unique) -
// no hearer needed (L4); for any other line the key of the player whose character heard it (this game's key, or the slot's key from
// the world server's KEYS list); fold 5 (re-check M1): a mark is never set back without a row sent and awaited - a key the KEYS push
// can still bring is HELD (dlgsd::UnsentRoad); a line heard by no player (this game's own 'N' row, memory only, never sent) or a hearer
// that cannot be known LEAVES the engine's mark on the line (g_left, skipped by load passes), so a save keeps it as single player does.
// Fold 6 (re-check 2026-12-05 MED a / b): such a left mark - and one the world answered 'no row' for (its player left the server) -
// is written into the LEFT BOOK (dlgsd::LeftBook; a file per world and player in this game's own data folder, LeftBookPath), and the
// load pass reads the book first: a mark it names stays on its line and is never carried as this player's row after a relaunch.
// Fold 5 M2: every sent row waits in g_awaiting for the world's answer and is sent again at the link's return (Resend). (3) The line test's hook (speech.cpp detour_lineTest) asks DlgSaidOffer first,
// measured on the world server's clock (StoreSharedHoursNow); before the first CLOCK a timed line with a row is refused and a mark
// is held, its line refused, until the clock arrives. (4) THE LOAD PASSES (a world or area file read - DlgSaidArmLoad - and 10 s
// later; the link back or the mod becoming active): every mark found is carried (SEED, first writer) only when its source is this
// world (dlgsd::CarryDecide: a loaded save must be a keyed save of this world - store.cpp StoreLoadedSaveWorld; play while unlinked
// is), its time moved onto the world server's clock by dlgsd::CarryHours against this game's engine clock as it was for that mark (a
// save's marks: the join jump this world epoch made, StoreJoinShiftHours, taken back off - dlgsd::CarryLocalNow); then set back. The
// play pass is owed only when the mod begins taking marks again (dlgsd::PlayArmOnActive): marks left on the lines while it was not.
// A FULL QUEUE (item 3, dlgsd::MarkRoad): the engine's mark stays on the line, the mark waits (its line refused) until there is room.
// THREADS: the line test and the mark run on any thread; the copy, the queues, the undecided lines and the caches are under one
// critical section that is a LEAF (nothing outside this file is called while it is held - review 2 lock check); engine reads are POD
// helpers inside __try; sends, template reads, the load pass are MAIN THREAD (the K2 safe point, the worker paused).
// Lines: [DLGSAID] - one line per line id and refusal class per launch; REPORT once a minute when a counter moved.
#include <windows.h>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "dlgsaid.h"
#include "addresses.h"
#include "store.h"          /* StoreSendDlgSaid, StoreDlgSaidLinkUp, StorePlayerKey, StoreWorldStamp, StoreSharedHoursNow, LocalWorldHours, StoreJoinShiftHours, StoreLoadedSaveWorld, StoreMainThreadId, EngineWritesBlocked */
#include "worldstate.h"     /* WsTemplateIsUnique - a unique character's template (the test dlglock.cpp keys "U=<sid>" by) */
#include "playerfaction.h"  /* LocalPlayerFaction, StandInRecordSlot */
#include "coop_log.h"
#include "game/GameWorld.h"
#include "game/GameData.h"
#include "game/GameDataManager.h"
#include "../common/dlgsaidwire.h"
#include "../common/blindlines.h"   /* which events get a line (log only) */
#include "../common/townrefill.h"   /* SameWorld - a kept row of another world is dropped */
#include "../common/dirlevels.h"    /* coopdir::kDirReady - the left book's folder (StoreEnsureFileDir) */
#include "u8file.h"                 /* U8fopen - the left book under the data folder */

namespace coop {

extern unsigned long long kDlgLockGetDataRva;   /* dlglock.cpp: DialogDataManager::getData(GameData*) - the line object of a GameData */

namespace {

const size_t kLineDataOff = 0x1D8, kLineWaitOff = 0x268, kLineSaidOff = 0x270, kCharDataOff = 0x40, kCharFacOff = 0x10, kDlgMeOff = 0x150;
const int kTypeDialogueLine = 0x13;    /* itemType DIALOGUE_LINE (speech.cpp kTkTypeDialogueLine) */
const DWORD kLoadAgainMs = 10000;
const size_t kQueueCap = 1024, kWaitCap = 65536, kLoggedCap = 4096;
const char* const kLocalScope = "N";   /* this game's own row for a line heard by no player: never sent */

typedef void* (*GetDataFn)(void* gd);

struct Cs { CRITICAL_SECTION c; Cs() { ::InitializeCriticalSection(&c); } };
Cs g_cs;
struct Lock { Lock() { ::EnterCriticalSection(&g_cs.c); } ~Lock() { ::LeaveCriticalSection(&g_cs.c); } };

/* a mark read at the mark: the line, its speaker's template (a speaker-dependent line) and its hearer's class and slot */
struct Said { std::string sid; void* line; void* tmpl; double wait; int hear; int slot; double mark; int onLine; };
/* a row sent (or kept for the link) whose world answer is not in yet (fold 4; fold 5: every sent mark's row - re-sent at the link's
   return, M2). onLine: its mark is kept on the line until the answer (set back then); 0: set back at the mark (written back on 'no row') */
struct Await { void* line; double mark; int onLine; int how; dlgsd::WireRow row; std::string world; };
struct Carry { std::string sid; double wait, mark, localNow; };

/* under g_cs (a leaf: no call out of this file while held) */
dlgsd::Table g_copy;                   /* this game's copy of the world server's table */
dlgsd::Table g_local;                  /* this game's own rows (scope 'N'): lines heard by no player; per world */
std::string g_myKey;                   /* StorePlayerKey, refreshed at each safe point */
double g_now = -1.0;                   /* the world server's clock, refreshed at each safe point (< 0 = no CLOCK yet) */
std::map<void*, int> g_uniq;           /* a speaker's template -> 1 unique / 0 not (read on the main thread); per world */
std::map<int, std::string> g_keys;     /* the world server's KEYS: player slot -> key */
std::map<std::string, int> g_undecided;/* line -> its marks queued or held whose row is not decided yet: refused meanwhile (fold 3) */
std::vector<Said> g_queue;             /* marks read at the mark, for the safe point; kept across a link drop (L6) */
std::vector<Said> g_waiting;           /* marks the full queue could not take: the engine's mark left on the line, the line undecided (item 3) */
std::multimap<std::string, Await> g_awaiting;   /* Key(line, scope) -> rows sent, waiting for the world's answer (kept marks set back then; fold 4 / 5) */
std::map<void*, double> g_left;        /* line -> a mark left on its line with no world row (fold 5 M1: no player heard it, or not knowable): load passes skip it */
std::vector<std::pair<std::string, double> > g_leftNew;   /* fold 6: left marks (line id, mark) for the safe point to write into the left book */
std::vector<std::pair<dlgsd::WireRow, int> > g_answersLater;   /* fold 6 (re-check c): world answers that came while engine writes were blocked */
std::set<std::string> g_logged;        /* line + refusal class already logged this launch */
std::vector<std::string> g_logQ;       /* lines for the safe point to write */
void* volatile g_myFaction = 0;        /* LocalPlayerFaction, refreshed at each safe point */
volatile LONG g_active = 0;            /* 1 = linked and hooked: the mod decides limited lines (else single-player behaviour) */
volatile LONG g_marking = 0;           /* 1 = marks are taken at _doActions (dlgsd::MarkTaken): linked, or unlinked in the same game of this world */
int (*g_peerTest)(void*) = 0;          /* speech.cpp TkPeerTarget: 1 = a character of another player's stand-in faction (any thread) */

/* MAIN THREAD */
int g_hookOn = 0, g_markHookOn = 0;
dlgsd::PendingBook g_pending;
std::vector<void*> g_limited;          /* every limited line object, listed at the load pass */
std::vector<Said> g_held;              /* marks waiting for the first CLOCK; per world */
std::vector<Carry> g_carry;            /* carried marks waiting for the first CLOCK and this player's key; per world */
volatile LONG g_armSave = 0, g_armPlay = 0;   /* a load pass owed: a world / area file read (the save's marks) / the link back (play's marks) */
volatile LONG g_resendOwed = 0;        /* fold 5 M2: the link came back (WELCOME) - every unanswered row is sent again */
std::vector<dlgsd::PendingBook::P> g_overflow;   /* fold 5 M2: rows the full kept book could not take, moved in when it has room */
std::string g_overflowWorld;
dlgsd::LeftBook g_leftBook;            /* fold 6: the left book of g_bookWorld / g_bookKey (read from its file once per world and player) */
std::string g_bookWorld, g_bookKey;
int g_bookLoaded = 0;
DWORD g_loadAgainAt = 0, g_reportAt = 0;
int g_loadAgain = 0, g_againSave = 0, g_againPlay = 0;
std::string g_world;                   /* the world the per-world caches are of (dlgsd::WorldStep: an unknown id does not replace it) */
long g_mpGen = -1;                     /* StoreWorldGenNow when the mod was last linked in g_world (-1 = not in this world) */

volatile LONG64 g_tested = 0, g_offered = 0, g_refused = 0, g_refusedOnce = 0, g_refusedWait = 0, g_refusedNoClock = 0, g_refusedUndecided = 0, g_uniqueUnknown = 0,
                g_keyUnknownOffered = 0, g_stamped = 0, g_markUnread = 0, g_queueFull = 0, g_waitFull = 0, g_resetFault = 0, g_inactive = 0;
long long g_said = 0, g_sent = 0, g_sendFailed = 0, g_kept = 0, g_keptSent = 0, g_keptOtherWorld = 0, g_keptFull = 0, g_echo = 0, g_relayed = 0, g_rows = 0,
          g_refusedByServer = 0, g_noRowAtServer = 0, g_malformed = 0, g_loadResets = 0, g_loadPasses = 0, g_carryNotThisWorld = 0, g_worldDropped = 0,
          g_localRows = 0, g_playerRows = 0, g_otherPlayerRows = 0, g_worldRows = 0, g_keyUnknown = 0, g_scopeUnknown = 0, g_heldForClock = 0, g_heldFull = 0,
          g_carried = 0, g_carrySent = 0, g_keysIn = 0, g_worldCleared = 0, g_waitTaken = 0, g_worldUnknown = 0, g_keptOnLine = 0, g_keptConfirmed = 0,
          g_keptNoRow = 0, g_leftOnLine = 0, g_keptRestored = 0, g_heldForKeys = 0, g_resent = 0, g_answerOlder = 0, g_fullRetried = 0, g_fullLost = 0,
          g_awaitFull = 0, g_leftNoRow = 0, g_leftFromBook = 0, g_leftBooked = 0, g_leftBookFailed = 0, g_leftBookFull = 0, g_bookRows = 0,
          g_bookWait = 0, g_answersDeferred = 0, g_answersLaterFull = 0;
int g_leftBookFailSaid = 0;
std::string g_lastReport;

std::string N(long long v) { char b[32]; std::sprintf(b, "%lld", v); return b; }
bool OnMain() { const unsigned long mt = StoreMainThreadId(); return mt != 0 && ::GetCurrentThreadId() == mt; }

/* the line's wait (+0x268), mark (+0x270) and stringID (at most cap bytes; sid 0 = not read). 1 read, -1 unreadable. No C++ object. */
int LinePod(const void* line, double* wait, double* said, char* sid, int cap, int* n)
{
    *n = 0;
    if (line == 0) return -1;
    __try
    {
        *wait = (double)*(const float*)((const char*)line + kLineWaitOff);
        *said = *(const double*)((const char*)line + kLineSaidOff);
        if (sid != 0)
        {
            const ::GameData* gd = *(::GameData* const*)((const char*)line + kLineDataOff);
            if (gd == 0) return -1;
            const std::string& s = gd->stringID;
            if (s.empty() || s.size() > (size_t)cap) return -1;
            std::memcpy(sid, s.data(), s.size());
            *n = (int)s.size();
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* the mark set back to 'never'. 1 written, -1 faulted */
int ResetPod(void* line)
{
    __try { *(double*)((char*)line + kLineSaidOff) = dlgsd::kLineNever; return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* a kept mark set back only while the line still holds THAT mark (dlgsd::StillKept). 1 set back, 0 left, -1 faulted.
   Fold 6 (approved): one atomic compare-and-swap like RestorePod - a mark the engine sets in between on another thread is never wiped */
int ResetKeptPod(void* line, double mark)
{
    if (!dlgsd::LineMarked(mark)) return 0;   /* 'never' (or not a number) is no kept mark */
    const LONG64 kNever = (LONG64)dlgsd::DoubleBits(dlgsd::kLineNever);
    const LONG64 had = (LONG64)dlgsd::DoubleBits(mark);
    __try { return ::InterlockedCompareExchange64((volatile LONG64*)((char*)line + kLineSaidOff), kNever, had) == had ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* a mark set back at the mark written back onto its line (still 'never'): the engine refuses the line here and a save keeps it.
   Fold 6 (re-check c): one atomic compare-and-swap on the double's bits - a mark the engine sets in between on another thread
   (hire.cpp detour_doActions) is never overwritten */
int RestorePod(void* line, double mark)
{
    const LONG64 kNever = (LONG64)dlgsd::DoubleBits(dlgsd::kLineNever);
    const LONG64 want = (LONG64)dlgsd::DoubleBits(mark);
    __try { return ::InterlockedCompareExchange64((volatile LONG64*)((char*)line + kLineSaidOff), want, kNever) == kNever ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void* ReadPtrPod(const void* p, size_t off)
{
    if (p == 0) return 0;
    __try { return *(void* const*)((const char*)p + off); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void* GetLinePod(GetDataFn fn, void* gd)
{
    __try { return fn(gd); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
std::string Sid(void* line)
{
    char b[dlgsd::kMaxLine + 1]; double w = 0.0, m = -1.0; int n = 0;
    return LinePod(line, &w, &m, b, (int)dlgsd::kMaxLine, &n) == 1 ? std::string(b, (size_t)n) : std::string();
}

/* NOT under g_cs: the uniqueness of a speaker's template (-1 not known; read and kept when on the main thread) */
int UniqueOf(void* tmpl, bool onMain)
{
    if (tmpl == 0) return -1;
    {
        Lock l;
        std::map<void*, int>::const_iterator it = g_uniq.find(tmpl);
        if (it != g_uniq.end()) return it->second;
    }
    if (!onMain) return -1;
    const int u = WsTemplateIsUnique(tmpl);
    if (u >= 0) { Lock l; if (g_uniq.size() < 65536) g_uniq[tmpl] = u; }
    return u;
}
/* NOT under g_cs, ANY THREAD: who a character is (dlgsd::kHear*) - this game's own player's by its faction, another player's character
   copy by its stand-in faction (TkPeerTarget: pointer compares and a guarded record-id read) and that faction's "coop-p<n>" slot */
int HearerFacts(int read, void* hearer, int* slot)
{
    *slot = -1;
    if (read == 0 || hearer == 0) return dlgsd::HearerOf(read, 0, 0, 0, -1);
    void* const fac = ReadPtrPod(hearer, kCharFacOff);
    const int mine = (fac != 0 && fac == g_myFaction) ? 1 : 0;
    const int peer = (mine == 0 && g_peerTest != 0 && g_peerTest(hearer) == 1) ? 1 : 0;
    if (peer != 0) *slot = StandInRecordSlot((::Faction*)fac);
    return dlgsd::HearerOf(1, 1, mine, peer, *slot);
}
/* under g_cs: the listener class and key of a hearer */
int ListenerOf(int hear, int slot, std::string* key)
{
    key->clear();
    if (hear == dlgsd::kHearMine) *key = g_myKey;
    else if (hear == dlgsd::kHearSlot) { std::map<int, std::string>::const_iterator s = g_keys.find(slot); if (s != g_keys.end()) *key = s->second; }
    return dlgsd::ListenerClass(hear, key->empty() ? 0 : 1);
}
int CheckRow(const dlgsd::Table& t, const std::string& sid, const std::string& scope, double wait, double now)
{
    dlgsd::Table::const_iterator it = t.find(dlgsd::Key(sid, scope));
    return dlgsd::Offer(wait, it != t.end() ? 1 : 0, it != t.end() ? it->second : -1.0, now);
}
/* under g_cs: a mark left on its line with no world row (fold 5 M1; fold 6: also a 'no row' answer) - load passes skip it while the
   line holds it, and it goes into the left book at the safe point so a relaunch's load pass reads whose it is (re-check MED a / b) */
void LeaveMark(void* line, const std::string& sid, double mark)
{
    g_left[line] = mark;
    if (g_leftNew.size() < kWaitCap) g_leftNew.push_back(std::make_pair(sid, mark)); else ++g_leftBookFull;
}
/* the worse of two answers (a refusal wins) */
int Worse(int a, int b) { if (a < 0 || b < 0) return a < b ? a : b; return a > b ? a : b; }
/* under g_cs: one undecided mark of a line decided (or dropped) */
void Decided(const std::string& sid)
{
    std::map<std::string, int>::iterator it = g_undecided.find(sid);
    if (it != g_undecided.end() && --it->second <= 0) g_undecided.erase(it);
}

void Report()
{
    const std::string r = "active=" + N((long long)g_active) + " marking=" + N((long long)g_marking) + " hook=" + N(g_hookOn) + " markHook=" + N(g_markHookOn) + " tested=" + N((long long)g_tested) + " offered=" + N((long long)g_offered)
        + " refused=" + N((long long)g_refused) + " refusedOnce=" + N((long long)g_refusedOnce) + " refusedWait=" + N((long long)g_refusedWait)
        + " refusedNoClock=" + N((long long)g_refusedNoClock) + " refusedUndecided=" + N((long long)g_refusedUndecided) + " keyUnknownOffered=" + N((long long)g_keyUnknownOffered)
        + " uniqueUnknown=" + N((long long)g_uniqueUnknown) + " stamped=" + N((long long)g_stamped) + " markUnread=" + N((long long)g_markUnread) + " said=" + N(g_said)
        + " worldRows=" + N(g_worldRows) + " playerRows=" + N(g_playerRows) + " otherPlayerRows=" + N(g_otherPlayerRows) + " localRows=" + N(g_localRows)
        + " keyUnknown=" + N(g_keyUnknown) + " scopeUnknown=" + N(g_scopeUnknown) + " heldForClock=" + N(g_heldForClock) + " heldFull=" + N(g_heldFull)
        + " sent=" + N(g_sent) + " sendFailed=" + N(g_sendFailed) + " kept=" + N(g_kept) + " keptSent=" + N(g_keptSent) + " keptOtherWorld=" + N(g_keptOtherWorld)
        + " keptFull=" + N(g_keptFull) + " echo=" + N(g_echo) + " relayed=" + N(g_relayed) + " rowsPushed=" + N(g_rows) + " refusedByServer=" + N(g_refusedByServer)
        + " noRowAtServer=" + N(g_noRowAtServer) + " keysIn=" + N(g_keysIn) + " malformed=" + N(g_malformed) + " carried=" + N(g_carried) + " carrySent=" + N(g_carrySent)
        + " carryNotThisWorld=" + N(g_carryNotThisWorld) + " loadResets=" + N(g_loadResets) + " loadPasses=" + N(g_loadPasses) + " limited=" + N((long long)g_limited.size())
        + " worldCleared=" + N(g_worldCleared) + " worldDropped=" + N(g_worldDropped) + " resetFault=" + N((long long)g_resetFault) + " queueFull=" + N((long long)g_queueFull)
        + " waitFull=" + N((long long)g_waitFull) + " waitTaken=" + N(g_waitTaken) + " worldUnknown=" + N(g_worldUnknown)
        + " keptOnLine=" + N(g_keptOnLine) + " keptConfirmed=" + N(g_keptConfirmed) + " keptNoRow=" + N(g_keptNoRow) + " leftOnLine=" + N(g_leftOnLine)
        + " keptRestored=" + N(g_keptRestored) + " awaiting=" + N((long long)g_awaiting.size())
        + " heldForKeys=" + N(g_heldForKeys) + " resent=" + N(g_resent) + " answerOlder=" + N(g_answerOlder) + " fullRetried=" + N(g_fullRetried)
        + " fullLost=" + N(g_fullLost) + " awaitFull=" + N(g_awaitFull) + " overflow=" + N((long long)g_overflow.size())
        + " leftNoRow=" + N(g_leftNoRow) + " leftFromBook=" + N(g_leftFromBook) + " leftBooked=" + N(g_leftBooked) + " bookRows=" + N(g_bookRows)
        + " leftBookFailed=" + N(g_leftBookFailed) + " leftBookFull=" + N(g_leftBookFull) + " bookWait=" + N(g_bookWait)
        + " answersDeferred=" + N(g_answersDeferred) + " answersLaterFull=" + N(g_answersLaterFull)
        + " inactiveTests=" + N((long long)g_inactive);
    if (r == g_lastReport) return;
    g_lastReport = r;
    DebugLog("[DLGSAID] REPORT " + r);
}

bool SendRow(const dlgsd::WireRow& w, int how)
{
    std::vector<dlgsd::WireRow> v(1, w);
    std::vector<char> m;
    if (!dlgsd::Encode(&m, how == 2 ? dlgsd::kSeed : (how == 1 ? dlgsd::kChangeIf : dlgsd::kChange), v)) return false;
    return StoreSendDlgSaid(m);
}
/* MAIN THREAD: one row to the world server now, or kept for the link (how: 0 CHANGE, 1 CHANGE_IF, 2 SEED); a row the full book cannot
   take waits in the overflow and is moved in when the book has room (fold 5, re-check M2) */
void SendOrKeep(const dlgsd::WireRow& w, int how, const std::string& world)
{
    if (g_pending.rows.empty() && g_overflow.empty() && SendRow(w, how)) { ++g_sent; return; }
    ++g_sendFailed;
    if (!g_pending.rows.empty() && townrefill::SameWorld(g_pending.world, world) != 1) g_keptOtherWorld += (long long)g_pending.KeepIf(0);
    if (!g_overflow.empty() && townrefill::SameWorld(g_overflowWorld, world) != 1) { g_keptOtherWorld += (long long)g_overflow.size(); g_overflow.clear(); }
    g_pending.world = world;
    if (g_pending.Add(w, how) == 1) { ++g_kept; return; }
    ++g_keptFull;
    if (g_overflow.size() < kWaitCap) { dlgsd::PendingBook::P p; p.row = w; p.ifOnce = how; g_overflow.push_back(p); g_overflowWorld = world; }
    else ++g_fullLost;   /* past the overflow too: an awaited row is still sent again at the link's return */
}
void FlushPending(const std::string& world)
{
    if (!g_overflow.empty() && townrefill::SameWorld(g_overflowWorld, world) != 1) { g_keptOtherWorld += (long long)g_overflow.size(); g_overflow.clear(); }
    for (;;)
    {
        if (g_pending.rows.empty() && g_overflow.empty()) return;
        if (!g_pending.rows.empty() && townrefill::SameWorld(g_pending.world, world) != 1) g_keptOtherWorld += (long long)g_pending.KeepIf(0);
        for (std::map<std::string, dlgsd::PendingBook::P>::iterator it = g_pending.rows.begin(); it != g_pending.rows.end();)
        {
            if (!SendRow(it->second.row, it->second.ifOnce)) return;   /* the link is down again: the rest wait */
            ++g_keptSent;
            g_pending.rows.erase(it++);
        }
        if (g_overflow.empty()) return;
        g_pending.world = world;   /* the book has room again: the overflow's rows move in (M2) and go next */
        const size_t moved = g_pending.TakeFrom(&g_overflow);
        g_fullRetried += (long long)moved;
        if (moved == 0) return;
    }
}
/* MAIN THREAD, the link back (fold 5, re-check M2): every row sent and not answered (the link dropped first, or it waited past the
   book) is sent again - the world server takes a once-only row first-writer (store_main.cpp CHANGE_IF: MergeIf), so a repeat changes
   nothing there; rows of another world are dropped */
void Resend(const std::string& world)
{
    std::map<std::string, std::pair<dlgsd::WireRow, int> > rows;
    {
        Lock l;
        for (std::multimap<std::string, Await>::iterator a = g_awaiting.begin(); a != g_awaiting.end();)
        {
            if (townrefill::SameWorld(a->second.world, world) != 1) { ++g_keptOtherWorld; g_awaiting.erase(a++); continue; }
            std::map<std::string, std::pair<dlgsd::WireRow, int> >::iterator r = rows.find(a->first);
            if (r == rows.end() || a->second.row.hours > r->second.first.hours) rows[a->first] = std::make_pair(a->second.row, a->second.how);
            ++a;
        }
    }
    for (std::map<std::string, std::pair<dlgsd::WireRow, int> >::const_iterator r = rows.begin(); r != rows.end(); ++r)
    { SendOrKeep(r->second.first, r->second.second, world); ++g_resent; }
}

/* MAIN THREAD: one mark into the world's said table (or this game's own row). kRecorded, or held: kHeldClock (no CLOCK yet) /
   kHeldKeys (the hearer's player key not known yet - fold 5 M1) */
enum { kHeldClock = 0, kRecorded = 1, kHeldKeys = 2 };
int Record(Said& s, double now, const std::string& world)
{
    if (now < 0.0) return kHeldClock;
    const int cls = dlgsd::ClassOf(s.sid);
    const int uniq = cls == dlgsd::kClassSpeaker ? UniqueOf(s.tmpl, true) : 0;
    dlgsd::WireRow w;
    int how = 0;
    {
        Lock l;
        std::string key;
        const int lis = ListenerOf(s.hear, s.slot, &key);
        const int rec = dlgsd::RecordScope(dlgsd::IsWorldLine(cls, uniq), lis);   /* a world line needs no hearer (L4) */
        const int road = dlgsd::UnsentRoad(rec, s.hear, g_keys.empty() ? 0 : 1);
        if (road != dlgsd::kRoadSend && s.onLine == 0)
        {   /* fold 5 M1: no row to wait for yet - a mark set back at the mark is written back: the engine refuses the line here, a save keeps it */
            const int r = RestorePod(s.line, s.mark);
            if (r == 1) { s.onLine = 1; ++g_keptRestored; } else if (r < 0) ::InterlockedIncrement64(&g_resetFault);
        }
        if (road == dlgsd::kRoadHoldKeys) return kHeldKeys;   /* still undecided (its line refused) - recorded once the KEYS push / this player's key is in */
        ++g_said;
        Decided(s.sid);
        if (road == dlgsd::kRoadLeave)
        {   /* fold 5 M1: no durable row - the engine's mark stays on the line (never set back here); load passes skip it while it holds it */
            if (s.onLine != 0) { LeaveMark(s.line, s.sid, s.mark); ++g_leftOnLine; }
            if (rec == dlgsd::kRecNoPlayer) { dlgsd::Merge(&g_local, s.sid, kLocalScope, now, dlgsd::kChange); ++g_localRows; }
            else if (rec == dlgsd::kRecKeyUnknown) ++g_keyUnknown;   /* a hearer whose player cannot be known: nothing recorded (counted) */
            else ++g_scopeUnknown;
            return kRecorded;
        }
        w.line = s.sid;
        w.scope = rec == dlgsd::kRecWorld ? std::string(dlgsd::WorldScope()) : key;
        w.hours = now;
        how = dlgsd::IsOnceOnly(s.wait) ? 1 : 0;
        if (rec == dlgsd::kRecWorld) ++g_worldRows; else if (key == g_myKey) ++g_playerRows; else ++g_otherPlayerRows;
        dlgsd::Merge(&g_copy, w.line, w.scope, w.hours, dlgsd::kChange);   /* offered no more from now; the echo brings the world's stamp */
        if (s.onLine != 0 || g_awaiting.size() < kWaitCap)
        {   /* fold 4: a kept mark is set back when the world's answer is in; fold 5 M2: every row is sent again at the link's return until answered */
            Await a; a.line = s.line; a.mark = s.mark; a.onLine = s.onLine; a.how = how; a.row = w; a.world = world;
            g_awaiting.insert(std::make_pair(dlgsd::Key(w.line, w.scope), a));
        }
        else ++g_awaitFull;
    }
    SendOrKeep(w, how, world);
    return kRecorded;
}
/* MAIN THREAD: a carried mark (review fold 5) - false = held (no CLOCK or no player key yet) */
bool SendCarry(const Carry& c, double now, const std::string& world)
{
    dlgsd::WireRow w;
    {
        Lock l;
        w.line = c.sid;
        w.scope = dlgsd::ClassOf(c.sid) == dlgsd::kClassWorld ? std::string(dlgsd::WorldScope()) : g_myKey;
        if (!dlgsd::ScopeOk(w.scope) || now < 0.0) return false;
        w.hours = dlgsd::CarryHours(now, c.localNow, c.mark);
        if (w.hours < 0.0) return true;   /* a mark that is not a world time: dropped (counted as carried, not sent) */
        dlgsd::MergeIf(&g_copy, w.line, w.scope, w.hours);   /* first writer, as the world server takes it */
        /* fold 5 M1: a save's mark of a non-world line may be one no player heard (left on its line, a save keeps it): this game's own
           'N' row too, so a reload refuses it for a no-player hearer as the saving game did */
        if (!dlgsd::IsWorldScope(w.scope)) dlgsd::MergeIf(&g_local, w.line, kLocalScope, w.hours);
    }
    ++g_carrySent;
    SendOrKeep(w, 2, world);
    return true;
}

/* THE LEFT BOOK (fold 6, re-check MED a / b; dlgsd::LeftBook): this game's own per-world data folder (StoreDataDir - one per world,
   kept across launches, as the research take journal beside it), one file per player key. MAIN THREAD, all of them. */
std::string LeftBookPath(const std::string& myKey)
{
    const std::string d = StoreDataDir();
    if (d.empty() || myKey.empty()) return std::string();
    std::string k = myKey;
    for (size_t i = 0; i < k.size(); ++i) { const char c = k[i]; if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) k[i] = '_'; }
    return d + "\\dlgsaid_left_" + k + ".txt";
}
/* the book of this world and player read (once per world and player). 1 = ready (no file = an empty book), 0 = not yet: the data folder
   is not final for this link (store.h StoreDataDirFinal) or no player key - the load pass waits for it */
int LeftBookLoad(const std::string& world, const std::string& myKey)
{
    if (g_bookLoaded != 0 && townrefill::SameWorld(g_bookWorld, world) == 1 && g_bookKey == myKey) return 1;
    if (!StoreDataDirFinal() || myKey.empty()) return 0;
    const std::string path = LeftBookPath(myKey);
    if (path.empty()) return 0;
    g_leftBook.clear();
    std::FILE* f = U8fopen(path.c_str(), "rb");
    if (f != 0)
    {
        std::string text, w, l;
        char buf[4096];
        size_t got = 0;
        while ((got = std::fread(buf, 1, sizeof(buf), f)) > 0) text.append(buf, got);
        std::fclose(f);
        size_t at = 0;
        while (at < text.size())
        {
            size_t e = text.find('\n', at);
            if (e == std::string::npos) e = text.size();
            double h = -1.0;
            if (dlgsd::LeftRowParse(text.substr(at, e - at), &w, &l, &h) == 1 && townrefill::SameWorld(w, world) == 1 && dlgsd::LeftAdd(&g_leftBook, l, h) == 1) ++g_bookRows;
            at = e + 1;
        }
    }
    g_bookWorld = world; g_bookKey = myKey; g_bookLoaded = 1;
    return 1;
}
/* the left marks since the last safe point appended to the book (a mark already in it is not written twice); they wait while the
   book cannot be read yet */
void LeftBookFlush(const std::string& world, const std::string& myKey)
{
    { Lock l; if (g_leftNew.empty()) return; }
    if (LeftBookLoad(world, myKey) != 1) return;
    std::vector<std::pair<std::string, double> > add;
    { Lock l; add.swap(g_leftNew); }
    std::string text;
    long long n = 0;
    for (size_t i = 0; i < add.size(); ++i)
    {
        const std::string row = dlgsd::LeftRowText(world, add[i].first, add[i].second);
        if (row.empty()) { ++g_leftBookFailed; continue; }
        if (dlgsd::LeftHas(g_leftBook, add[i].first, add[i].second) == 1) continue;
        if (dlgsd::LeftAdd(&g_leftBook, add[i].first, add[i].second) != 1) { ++g_leftBookFull; continue; }
        text += row; ++n;
    }
    if (text.empty()) return;
    const std::string path = LeftBookPath(myKey);
    std::string bad;
    if (path.empty() || StoreEnsureFileDir(path, &g_leftBookFailed, &g_leftBookFailSaid, &bad) != coopdir::kDirReady) { g_leftBookFailed += n; return; }
    std::FILE* f = U8fopen(path.c_str(), "ab");
    if (f == 0) { g_leftBookFailed += n; return; }
    const size_t w = std::fwrite(text.data(), 1, text.size(), f);
    const int fl = std::fflush(f);
    std::fclose(f);
    if (w != text.size() || fl != 0) { g_leftBookFailed += n; return; }
    g_leftBooked += n;
}

/* MAIN THREAD (the K2 safe point, the worker paused - no mark is between its stamp and _doActions' entry): every DIALOGUE_LINE of the
   game data (mods' too) - each limited line listed, each mark carried when its source is this world (dlgsd::CarryDecide), then set back */
void LoadPass(int armSave, int armPlay, const std::string& world)
{
    ++g_loadPasses;
    if (kDlgLockGetDataRva == 0 || GameWorldPtr() == 0) return;
    const GetDataFn fn = (GetDataFn)((uintptr_t)::GetModuleHandleA(0) + (uintptr_t)kDlgLockGetDataRva);
    const int how = dlgsd::CarryDecide(armSave, armPlay, townrefill::SameWorld(StoreLoadedSaveWorld(), world));
    /* the clock order: the mark and this game's clock are read here together; a save's mark is on the save's clock, so the join jump
       this world epoch made (0 until it lands) is taken back off (dlgsd::CarryLocalNow) */
    const double localNow = dlgsd::CarryLocalNow(how, LocalWorldHours(), StoreJoinShiftHours());
    /* a mark kept on its line (fold 4: queued, waiting, held or sent and awaiting the world's row) is play's, already read with its
       hearer: not this pass's while the line still holds it (dlgsd::StillKept) - the carry road never records it twice */
    std::map<void*, double> kept;
    {
        Lock l;
        for (size_t i = 0; i < g_queue.size(); ++i) if (g_queue[i].onLine != 0) kept[g_queue[i].line] = g_queue[i].mark;
        for (size_t i = 0; i < g_waiting.size(); ++i) if (g_waiting[i].onLine != 0) kept[g_waiting[i].line] = g_waiting[i].mark;
        for (std::multimap<std::string, Await>::const_iterator a = g_awaiting.begin(); a != g_awaiting.end(); ++a) if (a->second.onLine != 0) kept[a->second.line] = a->second.mark;
        for (std::map<void*, double>::const_iterator f = g_left.begin(); f != g_left.end(); ++f) kept[f->first] = f->second;   /* fold 5 M1 */
    }
    for (size_t i = 0; i < g_held.size(); ++i) if (g_held[i].onLine != 0) kept[g_held[i].line] = g_held[i].mark;
    lektor<GameData*> list;
    GameWorldPtr()->gamedata.listRecordsOfType(list, (itemType)kTypeDialogueLine);
    std::vector<void*> lim;
    std::map<void*, double> leftNow;
    long long reset = 0, carried = 0, notThis = 0;
    for (lektor<GameData*>::iterator it = list.begin(); it != list.end(); ++it)
    {
        if (*it == 0) continue;
        void* line = GetLinePod(fn, *it);
        double wait = 0.0, said = -1.0; int n = 0;
        if (line == 0 || LinePod(line, &wait, &said, 0, 0, &n) != 1 || !(wait > 0.0)) continue;
        lim.push_back(line);
        if (dlgsd::LineNever(said)) continue;
        const std::map<void*, double>::const_iterator k = kept.find(line);
        if (k != kept.end() && dlgsd::StillKept(said, k->second) != 0) continue;
        /* fold 6 (re-check MED a): whose mark this is comes from the record - the left book (written when it was left: no player heard it,
           its hearer never knowable, or the world answered 'no row') - never from the bare mark: a left mark stays on its line */
        const std::string sid = how != dlgsd::kCarryNo ? Sid(line) : std::string();
        const int found = dlgsd::FoundRoad(how, dlgsd::LeftHas(g_leftBook, sid, said));
        if (found == dlgsd::kFoundLeft) { leftNow[line] = said; continue; }
        if (found == dlgsd::kFoundReset) ++notThis;
        else
        {
            Carry c; c.sid = sid; c.wait = wait; c.mark = said; c.localNow = localNow;
            if (!c.sid.empty() && dlgsd::HoursOk(said)) { g_carry.push_back(c); ++carried; }
        }
        if (ResetPod(line) == 1) ++reset; else ::InterlockedIncrement64(&g_resetFault);
    }
    if (!leftNow.empty())
    {
        Lock l;
        for (std::map<void*, double>::const_iterator f = leftNow.begin(); f != leftNow.end(); ++f) g_left[f->first] = f->second;
    }
    g_leftFromBook += (long long)leftNow.size();
    g_limited.swap(lim);
    g_loadResets += reset;
    g_carried += carried;
    g_carryNotThisWorld += notThis;
    /* LOG ONLY: this pass runs at every area's load - said for the first of a world and for one that did something, else counted */
    static std::string s_saidFor;
    static long long s_quiet = 0;
    const std::string passOf = N((long long)how) + "|" + world;
    const int first = (s_saidFor != passOf) ? 1 : 0;
    if (blindlines::LoadPassSaid(first, carried, notThis, (long long)leftNow.size()) == 0) { ++s_quiet; return; }
    s_saidFor = passOf;
    const long long quiet = s_quiet; s_quiet = 0;
    DebugLog("[DLGSAID] load pass (" + std::string(how == dlgsd::kCarrySave ? "this world's save" : (how == dlgsd::kCarryPlay ? "play while unlinked" : "not this world's save"))
             + "): " + N((long long)g_limited.size()) + " limited dialogue lines of " + N((long long)list.size()) + ", " + N(carried)
             + " said marks carried into the world's said table, " + N(notThis) + " not carried (not this world's), all set back to never; "
             + N((long long)leftNow.size()) + " left on their lines (the left book: no player's row); " + N(quiet) + " passes with nothing to carry since the last such line");
}

}   // namespace

void DlgSaidHookState(int on, int (*peerTest)(void*)) { g_hookOn = on != 0 ? 1 : 0; g_peerTest = peerTest; }

void DlgSaidMarkHookState(int on)
{
    g_markHookOn = on != 0 ? 1 : 0;
    if (g_markHookOn == 0)
        ErrorLog("[DLGSAID] the Dialogue::_doActions hook is not installed in this game version - limited dialogue lines keep"
                 " single-player behaviour (each game's own said marks decide, untouched)");
}

bool DlgSaidOffer(void* line, void* dlg, void* listener)
{
    if (g_active == 0 && g_marking == 0) { ::InterlockedIncrement64(&g_inactive); return true; }   /* not in a multiplayer world: the engine decides, as single player */
    double wait = 0.0, said = -1.0;
    char sid[dlgsd::kMaxLine + 1];
    int n = 0;
    if (LinePod(line, &wait, &said, sid, (int)dlgsd::kMaxLine, &n) != 1 || !(wait > 0.0)) return true;   /* not limited (or unreadable): the engine decides */
    ::InterlockedIncrement64(&g_tested);
    const std::string s(sid, (size_t)n);
    const int cls = dlgsd::ClassOf(s);
    void* const tmpl = cls == dlgsd::kClassSpeaker ? ReadPtrPod(ReadPtrPod(dlg, kDlgMeOff), kCharDataOff) : 0;
    const int uniq = cls == dlgsd::kClassSpeaker ? UniqueOf(tmpl, OnMain()) : 0;
    const int world = dlgsd::IsWorldLine(cls, uniq);
    if (world < 0) ::InterlockedIncrement64(&g_uniqueUnknown);
    int slot = -1;
    const int hear = world != 1 ? HearerFacts(1, listener, &slot) : dlgsd::kHearNone;   /* read live, outside the lock */
    int r = dlgsd::kOfferFree;
    const char* scopeName = "world";
    {
        Lock l;
        if (world != 0) r = CheckRow(g_copy, s, dlgsd::WorldScope(), wait, g_now);
        if (world != 1)
        {
            std::string key;
            const int lis = ListenerOf(hear, slot, &key);
            int p = dlgsd::kOfferFree;
            if (lis == dlgsd::kLisPlayer) p = CheckRow(g_copy, s, key, wait, g_now);
            else if (lis == dlgsd::kLisNone) p = CheckRow(g_local, s, kLocalScope, wait, g_now);
            else ::InterlockedIncrement64(&g_keyUnknownOffered);   /* a player whose key is not known here: the world's rows cannot be read for it */
            if (p < 0 && r >= 0) scopeName = lis == dlgsd::kLisNone ? "local" : "player";
            r = Worse(r, p);
        }
        std::map<std::string, int>::const_iterator u = g_undecided.find(s);
        if (r > 0 && u != g_undecided.end()) scopeName = "undecided";
        r = dlgsd::OfferUndecided(r, u != g_undecided.end() ? u->second : 0);   /* said here, its row not decided yet (fold 3) */
        if (r < 0)
        {
            const char* why = r == dlgsd::kOfferOnceUsed ? "a once-only line already said" : (r == dlgsd::kOfferNoClock ? "said before, no world clock yet"
                              : (r == dlgsd::kOfferUndecided ? "said here, its row not decided yet" : "its wait has not passed"));
            const std::string k = s + "|" + N(r);
            if (g_logged.size() < kLoggedCap && g_logged.insert(k).second)
                g_logQ.push_back("line " + s + " REFUSED (" + why + ", " + scopeName + " row) - once per line and reason this launch");
        }
    }
    if (r == dlgsd::kOfferOnceUsed) ::InterlockedIncrement64(&g_refusedOnce);
    else if (r == dlgsd::kOfferWaiting) ::InterlockedIncrement64(&g_refusedWait);
    else if (r == dlgsd::kOfferNoClock) ::InterlockedIncrement64(&g_refusedNoClock);
    else if (r == dlgsd::kOfferUndecided) ::InterlockedIncrement64(&g_refusedUndecided);
    if (r < 0) { ::InterlockedIncrement64(&g_refused); return false; }
    ::InterlockedIncrement64(&g_offered);
    return true;
}

bool DlgSaidMarked(void* line)
{
    if (g_marking == 0) return false;   /* single-player behaviour: the engine's mark stays */
    double wait = 0.0, said = -1.0; int n = 0;
    return LinePod(line, &wait, &said, 0, 0, &n) == 1 && wait > 0.0 && dlgsd::LineMarked(said);
}

void DlgSaidAtMark(void* line, void* speaker, void* hearer, int read)
{
    if (g_marking == 0) return;
    double wait = 0.0, said = -1.0;
    char sid[dlgsd::kMaxLine + 1];
    int n = 0;
    if (LinePod(line, &wait, &said, sid, (int)dlgsd::kMaxLine, &n) != 1 || !(wait > 0.0) || !dlgsd::LineMarked(said)) return;
    if (read == 0) ::InterlockedIncrement64(&g_markUnread);   /* a world line is still recorded; any other is counted keyUnknown */
    Said q;
    q.sid.assign(sid, (size_t)n);
    q.line = line;
    q.tmpl = read != 0 ? ReadPtrPod(speaker, kCharDataOff) : 0;
    q.wait = wait;
    q.hear = HearerFacts(read, hearer, &q.slot);   /* THAT conversation's hearer, now - before any line action runs */
    q.mark = said;
    q.onLine = dlgsd::KeepOnLine((int)g_active);   /* fold 4: unlinked (or the world not known) - the engine's mark stays until the world's row is in */
    Lock l;   /* ResetPod below is this file's own guarded write: the lock stays a leaf */
    const int road = dlgsd::MarkRoad(g_queue.size(), kQueueCap, g_waiting.size(), kWaitCap);
    if (road == dlgsd::kMarkQueue)
    {
        if (q.onLine == 0 && ResetPod(line) != 1) { ::InterlockedIncrement64(&g_resetFault); return; }   /* the engine's mark stays: it refuses the line locally */
        if (q.onLine != 0) ++g_keptOnLine;
        ::InterlockedIncrement64(&g_stamped);
        g_queue.push_back(q);
        ++g_undecided[q.sid];
        return;
    }
    /* item 3: never dropped - the engine's mark stays on the line; the mark waits for room (its line refused meanwhile) */
    ::InterlockedIncrement64(&g_queueFull);
    if (road == dlgsd::kMarkWait) { q.onLine = 1; g_waiting.push_back(q); ++g_undecided[q.sid]; }
    else ::InterlockedIncrement64(&g_waitFull);
    const std::string k = q.sid + "|full";
    if (g_logged.size() < kLoggedCap && g_logged.insert(k).second)
        g_logQ.push_back("line " + q.sid + ": the mark queue is full - the game's own mark is left on the line" + std::string(road == dlgsd::kMarkWait
                         ? " and the line refused until the mark is queued (queueFull)" : " and the waiting list is full too (waitFull): its own mark refuses it here") + " - once per line this launch");
}

namespace {
/* under g_cs: the world server's answer (or a relayed / pushed row) for a sent row's line and scope (fold 4) - the world's table now
   carries it: a kept mark is set back (only while the line still holds that mark). Fold 5 N1: a repeatable line's waiting row is covered
   only by a world row at least as new as it was sent with (dlgsd::AnswerCovers) - an older answer leaves a newer mark waiting.
   REFUSED 'no row': nothing recorded - the mark stays on the line (one set back at the mark is written back, M1) */
void ConfirmKept(const dlgsd::WireRow& r, int kind)
{
    const std::pair<std::multimap<std::string, Await>::iterator, std::multimap<std::string, Await>::iterator> rg = g_awaiting.equal_range(dlgsd::Key(r.line, r.scope));
    const int yes = dlgsd::RowConfirms(kind, r.hours);
    for (std::multimap<std::string, Await>::iterator a = rg.first; a != rg.second;)
    {
        if (yes == 0)
        {
            ++g_keptNoRow;
            int held = 0;
            if (a->second.onLine == 0) { const int w = RestorePod(a->second.line, a->second.mark); if (w == 1) { ++g_keptRestored; held = 1; } else if (w < 0) ::InterlockedIncrement64(&g_resetFault); }
            else { double wt = 0.0, now = -1.0; int n = 0; held = (LinePod(a->second.line, &wt, &now, 0, 0, &n) == 1 && dlgsd::StillKept(now, a->second.mark) == 1) ? 1 : 0; }
            /* fold 6 (re-check MED b): no player's row will ever hold it - left on its line and into the left book, so no load pass
               (this launch or the next) carries it as this player's */
            if (held != 0) { LeaveMark(a->second.line, r.line, a->second.mark); ++g_leftNoRow; }
            g_awaiting.erase(a++);
            continue;
        }
        if (dlgsd::AnswerCovers(kind, r.hours, a->second.row.hours, a->second.how == 1 ? 1 : 0) == 0) { ++g_answerOlder; ++a; continue; }
        if (a->second.onLine != 0)
        {
            if (ResetKeptPod(a->second.line, a->second.mark) < 0) ::InterlockedIncrement64(&g_resetFault);
            ++g_keptConfirmed;
        }
        g_awaiting.erase(a++);
    }
}
}   // namespace

void DlgSaidNoteRows(const std::vector<char>& payload)
{
    int kind = 0;
    std::vector<dlgsd::WireRow> in;
    if (dlgsd::Decode(payload.empty() ? 0 : &payload[0], payload.size(), &kind, &in) == 0)
    { ++g_malformed; DebugLog("[DLGSAID] a malformed DLG_SAID from the world server - ignored"); return; }
    /* fold 6 (re-check c): ConfirmKept writes marks on the lines - not while engine writes are blocked (a load or teardown): the
       answer waits for the safe point's check (read before the lock: it stays a leaf) */
    const bool writesBlocked = EngineWritesBlocked();
    Lock l;
    if (kind == dlgsd::kKeys)
    {
        for (size_t i = 0; i < in.size(); ++i) { g_keys[std::atoi(in[i].line.c_str())] = in[i].scope; ++g_keysIn; }
        return;
    }
    for (size_t i = 0; i < in.size(); ++i)
    {
        if (kind == dlgsd::kRefused && in[i].hours == -1.0) g_copy.erase(dlgsd::Key(in[i].line, in[i].scope));   /* review fold 7 */
        else dlgsd::Merge(&g_copy, in[i].line, in[i].scope, in[i].hours, dlgsd::kRows);   /* the world server's row replaces this game's copy */
        if (!writesBlocked) ConfirmKept(in[i], kind);
        else if (g_answersLater.size() < kWaitCap) { g_answersLater.push_back(std::make_pair(in[i], kind)); ++g_answersDeferred; }
        else ++g_answersLaterFull;   /* its row stays awaited: sent again at the link's return */
        if (kind == dlgsd::kRefused && in[i].hours == -1.0) { ++g_noRowAtServer; ++g_refusedByServer; continue; }
        if (kind == dlgsd::kEcho) ++g_echo;
        else if (kind == dlgsd::kRefused) ++g_refusedByServer;
        else if (kind == dlgsd::kRows) ++g_rows;
        else ++g_relayed;
    }
}

void DlgSaidLinkReset()
{
    {
        Lock l;
        g_copy.clear();   /* the WELCOME push refills it */
        g_keys.clear();   /* the KEYS push refills it; g_local, the queue and the undecided lines stay - a world change clears them (2 / 6) */
    }
    ::InterlockedExchange(&g_resendOwed, 1);   /* fold 5 M2: the safe point sends every unanswered row again once the link is active */
    /* no play pass armed here (re-check item 1): in the same game the marks made while the link is down are taken at the mark
       (dlgsd::MarkTaken); the safe point arms one only when the mod was not taking them (dlgsd::PlayArmOnActive) */
}

void DlgSaidArmLoad() { ::InterlockedExchange(&g_armSave, 1); }

void DlgSaidSafePoint()
{
    const DWORD now = ::GetTickCount();
    if (now - g_reportAt >= 60000) { g_reportAt = now; Report(); }
    g_myFaction = (void*)LocalPlayerFaction();
    const double hours = StoreSharedHoursNow();
    const std::string world = StoreWorldStamp();
    const std::string myKey = StorePlayerKey();   /* read before the lock: it stays a leaf */
    const long gen = StoreWorldGenNow();   /* fold 4 item 2: a world load or a quit to the title - not a frame-counter edge */
    const int step = dlgsd::WorldStep(g_world, world);   /* outside the lock (item 5); an unknown id is neither same nor changed (item 4) */
    const int hooked = (g_hookOn != 0 && g_markHookOn != 0 && GameWorldPtr() != 0) ? 1 : 0;
    std::vector<std::string> logs;
    {
        Lock l;
        g_myKey = myKey;
        g_now = hours;
        logs.swap(g_logQ);
        if (step == dlgsd::kWorldChanged)
        {   /* review folds 2 / 6: another world - its caches, its queued, waiting and held marks and its carries go; a waiting mark's
               engine mark is set back like a queued one's (ResetPod: this file's own guarded write) */
            g_worldDropped += (long long)(g_queue.size() + g_waiting.size() + g_held.size() + g_carry.size());
            /* fold 4 item 3: a kept mark of that world is set back only while its line still holds THAT mark (dlgsd::StillKept) - a mark
               a load wrote since (the new world's save) is left for the new world's load pass to decide, whichever runs first */
            for (size_t i = 0; i < g_queue.size(); ++i) if (g_queue[i].onLine != 0 && ResetKeptPod(g_queue[i].line, g_queue[i].mark) < 0) ::InterlockedIncrement64(&g_resetFault);
            for (size_t i = 0; i < g_waiting.size(); ++i) if (g_waiting[i].onLine != 0 && ResetKeptPod(g_waiting[i].line, g_waiting[i].mark) < 0) ::InterlockedIncrement64(&g_resetFault);
            for (size_t i = 0; i < g_held.size(); ++i) if (g_held[i].onLine != 0 && ResetKeptPod(g_held[i].line, g_held[i].mark) < 0) ::InterlockedIncrement64(&g_resetFault);
            for (std::multimap<std::string, Await>::const_iterator a = g_awaiting.begin(); a != g_awaiting.end(); ++a)
                if (a->second.onLine != 0 && ResetKeptPod(a->second.line, a->second.mark) < 0) ::InterlockedIncrement64(&g_resetFault);
            for (std::map<void*, double>::const_iterator f = g_left.begin(); f != g_left.end(); ++f)
                if (ResetKeptPod(f->first, f->second) < 0) ::InterlockedIncrement64(&g_resetFault);
            g_left.clear(); g_leftNew.clear(); g_answersLater.clear();   /* fold 6: those marks were just set back; that world's answers go */
            g_local.clear(); g_uniq.clear(); g_undecided.clear(); g_queue.clear(); g_waiting.clear(); g_awaiting.clear();
            g_held.clear(); g_carry.clear();
            ++g_worldCleared;
        }
    }
    for (size_t i = 0; i < logs.size(); ++i) DebugLog("[DLGSAID] " + logs[i]);
    if (step == dlgsd::kWorldChanged) { g_mpGen = -1; ::InterlockedExchange(&g_marking, 0); }
    if (step != dlgsd::kWorldUnknown) g_world = world; else ++g_worldUnknown;
    if (step != dlgsd::kWorldUnknown) LeftBookFlush(world, myKey);   /* fold 6: the left marks into this world's left book */
    const int linkActive = (hooked != 0 && StoreDlgSaidLinkUp() && step != dlgsd::kWorldUnknown) ? 1 : 0;
    if (dlgsd::PlayArmOnActive(linkActive, g_marking != 0 ? 1 : 0)) ::InterlockedExchange(&g_armPlay, 1);   /* marks may be on the lines: carried first */
    if (linkActive == 0)
    {   /* unlinked (or the world not known): the link's work waits (L6); marks are still taken in the same game of this world (item 1) */
        ::InterlockedExchange(&g_active, 0);
        ::InterlockedExchange(&g_marking, dlgsd::MarkTaken(0, dlgsd::SameGame(g_mpGen, gen), hooked));
        return;
    }
    if (EngineWritesBlocked()) return;
    {   /* fold 6 (re-check c): the world's answers that came while engine writes were blocked - their kept marks decided now */
        Lock l;
        std::vector<std::pair<dlgsd::WireRow, int> > later;
        later.swap(g_answersLater);
        for (size_t i = 0; i < later.size(); ++i) ConfirmKept(later[i].first, later[i].second);
    }
    /* fold 6 (re-check MED a): a load pass reads the left book first - while it cannot be read yet (the data folder not final for this
       link) the pass waits, its arms kept, so no left mark is carried as this player's */
    if (LeftBookLoad(world, myKey) != 1) { if (g_armSave != 0 || g_armPlay != 0 || g_loadAgain != 0) ++g_bookWait; }
    else
    {
        const LONG armSave = ::InterlockedExchange(&g_armSave, 0), armPlay = ::InterlockedExchange(&g_armPlay, 0);
        if (armSave != 0 || armPlay != 0) { LoadPass(armSave, armPlay, world); g_loadAgain = 1; g_loadAgainAt = now; g_againSave = armSave != 0 ? 1 : 0; g_againPlay = armPlay != 0 ? 1 : 0; }
        else if (g_loadAgain != 0 && now - g_loadAgainAt >= kLoadAgainMs) { g_loadAgain = 0; LoadPass(g_againSave, g_againPlay, world); }   /* marks restored after the first pass */
    }
    g_mpGen = gen;
    ::InterlockedExchange(&g_marking, 1);
    ::InterlockedExchange(&g_active, 1);   /* from here the line test's hook decides from the table and the mark is read at _doActions */
    if (::InterlockedExchange(&g_resendOwed, 0) != 0) Resend(world);   /* fold 5 M2: the unanswered rows first - this pass's new rows are not sent twice */
    std::vector<Said> q;
    {   /* the queue, then the marks that waited for room (item 3): recorded with their hearer; a kept mark stays on its line until the
           world's row is in (fold 4) */
        Lock l;
        q.swap(g_queue);
        size_t take = 0;
        for (; take < g_waiting.size() && q.size() < kQueueCap; ++take) q.push_back(g_waiting[take]);
        g_waiting.erase(g_waiting.begin(), g_waiting.begin() + (std::ptrdiff_t)take);
        g_waitTaken += (long long)take;
    }
    const size_t wasHeld = g_held.size();
    q.insert(q.begin(), g_held.begin(), g_held.end());
    g_held.clear();
    for (size_t i = 0; i < q.size(); ++i)
    {
        const int got = Record(q[i], hours, world);
        if (got != kRecorded)
        {   /* no world clock yet, or the hearer's key not known yet (fold 5 M1): held, its line refused (undecided), recorded at a later safe point */
            if (g_held.size() < kQueueCap) { g_held.push_back(q[i]); if (i >= wasHeld) { if (got == kHeldKeys) ++g_heldForKeys; else ++g_heldForClock; } }
            else
            {   /* item 3's sibling: never dropped - back to the waiting list (its line stays refused), taken again when there is room */
                ++g_heldFull;
                Lock l;
                if (g_waiting.size() < kWaitCap) g_waiting.push_back(q[i]);
                else
                {   /* fold 4 item 4: no room anywhere - the mark is left on its line (written back if it was set back at the mark): the
                       engine refuses the line here, a save keeps it, and a later load pass carries it */
                    ::InterlockedIncrement64(&g_waitFull);
                    if (q[i].onLine == 0 && RestorePod(q[i].line, q[i].mark) == 1) ++g_keptRestored;
                    Decided(q[i].sid);
                }
            }
        }
    }
    if (!g_carry.empty())
    {
        std::vector<Carry> keep;
        for (size_t i = 0; i < g_carry.size(); ++i) if (!SendCarry(g_carry[i], hours, world)) keep.push_back(g_carry[i]);
        g_carry.swap(keep);
    }
    FlushPending(world);
}

}   // namespace coop

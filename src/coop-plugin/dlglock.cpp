// dlglock.cpp - T-1429 s14 (owner decision 1846 a, 2026-11-21; F1833, F1853): A USED CONVERSATION LINE STAYS USED FOR EVERY PLAYER.
// The game side of the world server's dialogue lock table (src/common/dlglockwire.h holds the rows, the wire and the merge rule).
//
// WHAT THE ENGINE KEEPS (Read, build/decomp_67fad0.txt:158-283 and 1203-1208; the disassembly of 0x6A3AA0; T2755 Confirmed): each
// character's Dialogue (Character+0x280, its +0x150 the character) holds a std::map<DialogLineData*, bool> at +0x30 (head +0x38,
// size +0x40; node left +0 / parent +8 / right +0x10, key +0x18, value byte +0x20, nil byte +0x29). The offer check 0x6A52E0 refuses
// a conversation whose row is 1; a row 0 overrides the line's own 'locked' setting. Dialogue::_doActions is its only writer in play:
// the line's 'unlocks' (+0x2A0: each listed 0, the current conversation Dialogue+0x190 1), 'unlock but keep me' (+0x2B8: 0) and
// 'locks' (+0x288: 1) lists, and effect 0x24 'lock this dialog' (Dialogue+0x190 set 1 through operator[] 0x6A3AA0). 0x67C7D0 only
// reads those lists from the game data into the line object (decomp_67c7d0:245-252) - it writes no table. The game's own save keeps
// the table (F1853). NOT carried here: the world-wide said-time +0x270 on the line object (the game's own
// save keeps it - F2447; T-1516 design B carries it in the world server's said table: dlgsaid.cpp, src/common/dlgsaidwire.h) and
// the line's once-only byte +0x1E0 (no reader found).
//
// THE ROADS. (1) A line runs on the main thread: the table before and after g_doActionsOrig (hire.cpp detour_doActions), the changed
// rows to the world server as CHANGE - only when this game runs the NPC (net::IsUidMine) and this game holds the NPC's lasting key.
// (2) A line runs off the main thread: its Dialogue goes on a lock-free ring; the K2 safe point compares the table with the snapshot
// it last saw of that uid (none = the rows are offered as SEED, first writer). (3) The world server's rows (WELCOME push, another
// game's change or seed, this game's echo) go into this game's copy of the table; the K2 safe point writes them into each loaded
// character holding that key (owned or copy) through
// the engine's own operator[] 0x6A3AA0 (1.0.68 0x6A32B0, row DialogueLockMapIndex, optional:dlglock) - never while this game has a
// change of that row the world server has not answered. (4) Written again when this game takes control of the NPC
// (TakeLocalOwner) and 10 s after an area file load; at that pass this game also offers its own NPCs' tables (SEED, first writer).
// THE KEY (dlglockwire.h ChooseKey / KeyBook): a NAMED character's rows are keyed by its template's stringID ("U=<sid>"), which this
// game works out from the body it holds - the same on every game, through unload, re-adoption, hand-over and relaunch; any other
// character's by the lasting key this game holds for its uid - its own world body's handle (AdoptExisting), or the key its owner's
// CONTEXT carried - never by the handle of a copy. A character whose template does not read has no key until it does: its changes
// are kept (KeepForTemplate), never sent under its lasting key.
// Lines: [DLGLOCK], capped 60 per launch; REPORT once a minute when a counter moved.
#include <windows.h>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <cstdio>
#include "dlglock.h"
#include "addresses.h"
#include "spawn.h"          /* FindSpawned, FindSpawnedUid, MirrorSlot, MirrorCapacity */
#include "store.h"          /* StoreSendDlgLock, EngineWritesBlocked, StoreMainThreadId */
#include "identity.h"       /* CaptureObjId - a world body's own handle, its lasting key */
#include "worldstate.h"     /* WsTemplateIsUnique, WsRecordSid - a named character's template key */
#include "net/session.h"    /* net::IsUidMine */
#include "coop_log.h"
#include "game/GameWorld.h"
#include "game/GameData.h"
#include "game/GameDataManager.h"
#include "../common/dlglockwire.h"
#include "../common/townrefill.h"   /* SameWorld - a kept change of another world is dropped */

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlDlglockL109;   /* [DLGLOCK] */
static swlogbudget::Gate s_rlKeyListedLines;   /* [DLGLOCK] key from the */

namespace coop {

unsigned long long kDlgLockIndexRva = 0; static AddrReg kDlgLockIndexRva_reg("DialogueLockMapIndex", &kDlgLockIndexRva, kAddrUseCallOnly);   /* Steam_1.0.65 0x6A3AA0 (1.0.68 0x6A32B0): std::map<DialogLineData*, bool>::operator[] - the row insert effect 0x24 calls */
unsigned long long kDlgLockGetDataRva = 0; static AddrReg kDlgLockGetDataRva_reg("DialogDataManagerGetData", &kDlgLockGetDataRva, kAddrUseCallOnly);   /* Steam_1.0.65 0x6AE090: DialogDataManager::getData(GameData*) - a hash lookup, 0 when absent (speech.cpp's row, read here too) */

namespace {

const size_t kCharDlg = 0x280, kDlgMeOff = 0x150, kDlgTable = 0x30, kLineData = 0x1D8, kCharData = 0x40;   /* kCharData: the character's game-data template (worldstate.cpp kCharDataOff) */
const int kTableCap = 1024;            /* a larger table reads as unreadable (counted) */
const long long kLineCap = 60;
const DWORD kLoadDelayMs = 10000;

typedef unsigned char* (*MapIndexFn)(void* map, void* const* key);
typedef void* (*GetDataFn)(void* gd);

struct Ent { void* line; int val; };
Ent g_buf[kTableCap];                  /* MAIN THREAD only */

dlglk::Table g_dl;                     /* this game's copy of the world server's table */
dlglk::SendBook g_book;
dlglk::PendingBook g_pending;           /* F1907 SHOULD-FIX 3: CHANGE rows the link could not take, sent when it is up */
DWORD g_pendingTryAt = 0;
int g_flushSoon = 0;                    /* a WELCOME of this world: the kept rows are tried at the next safe point, not after the 1 s wait */
std::set<std::string> g_applyNpc;      /* NPC keys whose rows are owed a write */
std::vector<unsigned int> g_taken;     /* uids this game took control of */
std::map<unsigned int, std::map<void*, int> > g_shadow;   /* uid -> its character's table as last seen (the off-main road's 'before';
                                                             by uid, so a Dialogue address the engine reuses never compares) */
dlglk::KeyBook g_keys;                 /* uid -> the character's lasting key */
long long g_keyWorld = 0, g_keyTravelled = 0, g_keyDropped = 0, g_keyForgot = 0, g_noSnap = 0, g_snapAtKey = 0;
long long g_keyNewBeforeRows = 0;   /* T-1575 F2495 review fold 7: a key minted with its index while no lock row had arrived here (an old key's rows could not be seen) */
long long g_keyOldKept = 0;   /* T-1575 F2495: world bodies keyed by their own handle that kept the old key 'S=;T=' (rows under it, no other uid holds it - rule 1) */
long long g_keyListed = 0, g_keyListedSame = 0, g_keyListedLines = 0;   /* world bodies keyed by the key their squad's record lists: another than
                                                                            their own handle / the same; the lines of the first */
const long long kKeyListedLineCap = 20;
#ifdef SW_DEV_BUILD
unsigned int g_dltUid = 0;             /* TEST-ONLY dlglocktest: the character and conversation armed for the next safe point (uid 0 = none) */
std::string g_dltSid;
#endif
long long g_keyTmpl = 0, g_keyTmplFault = 0, g_keyTmplNoSid = 0, g_keyTmplSidFail = 0, g_keyNotNamed = 0;
long long g_tmplKept = 0, g_tmplQueued = 0, g_tmplDropped = 0, g_tmplWaitFull = 0, g_tmplSeedSkipped = 0;
dlglk::HoldBook g_hold;                /* changes held while their NPC's template does not read (KeepForTemplate) */
std::set<unsigned int> g_tmplFailSeen; /* uids whose template read failed (each counted once) */
DWORD g_tmplWaitAt = 0;
int g_applyAll = 0;

void* volatile g_ring[256];
volatile LONG g_ringW = 0, g_ringR = 0;
volatile LONG g_loadArmed = 0, g_loadArmedAt = 0;

long long g_lines = 0, g_linesOver = 0;
long long g_sent = 0, g_sendFailed = 0, g_notMine = 0, g_noKey = 0, g_noConv = 0, g_gone = 0, g_unread = 0;
long long g_recv = 0, g_malformed = 0, g_echoes = 0, g_heldForEcho = 0;
long long g_applied = 0, g_same = 0, g_noChar = 0, g_noLine = 0, g_noAddr = 0, g_faults = 0, g_blocked = 0;
long long g_seedOffered = 0, g_seedPasses = 0, g_ownerTaken = 0, g_notLoaded = 0;
long long g_queued = 0, g_queueFull = 0, g_queueSent = 0, g_queueOtherWorld = 0, g_queueNotMine = 0, g_queueRefused = 0;
volatile LONGLONG g_offMain = 0, g_ringLost = 0;   /* any thread */
std::string g_lastReport;
DWORD g_reportAt = 0;

std::string N(long long v) { char b[32]; std::sprintf(b, "%lld", v); return b; }
void Say(const std::string& s)
{
    int sw_qd = kLogGateDrop;   /* T-1546 d */
    if ((sw_qd = QuietLogDecide(&s_rlDlglockL109, "[DLGLOCK]", 0, 0)) == kLogGateDrop) { ++g_linesOver; return; }
    ++g_lines;
    RateLogOut(sw_qd, "[DLGLOCK] " + s);
}
bool OnMain() { const unsigned long mt = StoreMainThreadId(); return mt != 0 && ::GetCurrentThreadId() == mt; }

/* the character's Dialogue when it reads as one (its +0x150 is the character), else 0 */
void* DialogueOfPod(void* c)
{
    if (c == 0) return 0;
    __try
    {
        void* d = *(void* const*)((const char*)c + kCharDlg);
        if (d == 0 || *(void* const*)((const char*)d + kDlgMeOff) != c) return 0;
        return d;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void* SpeakerPod(void* dlg)
{
    if (dlg == 0) return 0;
    __try { return *(void* const*)((const char*)dlg + kDlgMeOff); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the table: *n rows (the first cap into out). 1 read, -1 a fault, an implausible shape or more than cap rows. No C++ object. */
int TablePod(const void* dlg, Ent* out, int cap, int* n)
{
    *n = 0;
    if (dlg == 0) return -1;
    __try
    {
        const char* head = *(const char* const*)((const char*)dlg + kDlgTable + 8);
        const long long size = *(const long long*)((const char*)dlg + kDlgTable + 0x10);
        if (head == 0 || size < 0 || size > cap) return -1;
        if (*(const unsigned char*)(head + 0x29) == 0) return -1;   /* the head is the nil node */
        const char* node = *(const char* const*)head;               /* head's left: the smallest node */
        int guard = 0;
        while (node != head)
        {
            if (++guard > cap || node == 0 || *(const unsigned char*)(node + 0x29) != 0) return -1;
            out[*n].line = *(void* const*)(node + 0x18); out[*n].val = *(const unsigned char*)(node + 0x20) != 0 ? 1 : 0;
            ++*n;
            const char* r = *(const char* const*)(node + 0x10);
            if (*(const unsigned char*)(r + 0x29) == 0)
            {
                node = r;
                for (int d = 0; d < 64; ++d) { const char* l = *(const char* const*)node; if (*(const unsigned char*)(l + 0x29) != 0) break; node = l; }
            }
            else
            {
                const char* p = *(const char* const*)(node + 8);
                for (int d = 0; d < 64 && *(const unsigned char*)(p + 0x29) == 0 && node == *(const char* const*)(p + 0x10); ++d) { node = p; p = *(const char* const*)(node + 8); }
                node = p;
            }
        }
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
/* the line object's GameData stringID, at most cap bytes; -1 unreadable */
int LineSidPod(const void* line, char* out, int cap)
{
    if (line == 0) return -1;
    __try
    {
        const ::GameData* gd = *(::GameData* const*)((const char*)line + kLineData);
        if (gd == 0) return -1;
        const std::string& s = gd->stringID;
        const size_t n = s.size();
        if (n == 0 || n > (size_t)cap) return -1;
        std::memcpy(out, s.data(), n);
        return (int)n;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
std::string LineSid(const void* line)
{
    char b[dlglk::kMaxConv + 1];
    const int n = LineSidPod(line, b, (int)dlglk::kMaxConv);
    return n > 0 ? std::string(b, (size_t)n) : std::string();
}
void* GetLinePod(GetDataFn fn, void* gd)
{
    __try { return fn(gd); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* the engine's operator[] on the table, then the value written: 1 written, -1 faulted */
int WritePod(MapIndexFn fn, void* dlg, void* line, int val)
{
    __try
    {
        void* key = line;
        unsigned char* v = fn((char*)dlg + kDlgTable, &key);
        if (v == 0) return -1;
        *v = (unsigned char)(val ? 1 : 0);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

/* the character's game-data template, 0 when it does not read */
void* CharTemplatePod(const void* c)
{
    if (c == 0) return 0;
    __try { return *(void* const*)((const char*)c + kCharData); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
/* true the first time a template read fails for `uid` (its failure counted once, not at every retry) */
bool FirstFail(unsigned int uid) { return g_tmplFailSeen.size() < dlglk::kMaxKeys && g_tmplFailSeen.insert(uid).second; }
/* MAIN THREAD: the held changes of `uid` (KeepForTemplate) the moment its template has been read - under its key into the link's kept
   rows and this game's copy, sent as CHANGE_IF at the next safe point (the world server takes a row only while it still holds the
   value the change was made from), before any write of the world's rows can overwrite the engine's table. Dropped when they are of
   another world, when this game no longer runs the NPC (the world's rows are written back), or when it has no key. */
void ReleaseHeld(unsigned int uid)
{
    if (!g_hold.Has(uid)) return;
    const std::string world = StoreWorldStamp();
    if (townrefill::SameWorld(g_hold.world, world) != 1) { g_tmplDropped += (long long)g_hold.KeepIf(0); return; }
    const std::string npc = g_keys.KeyOf(uid);
    std::vector<dlglk::WireRow> w;
    if (!net::IsUidMine(uid) || g_hold.Release(uid, npc, &w) == 0)
    {
        const long long n = (long long)g_hold.Drop(uid);
        g_tmplDropped += n;
        if (npc.empty()) g_noKey += n; else g_applyNpc.insert(npc);
        return;
    }
    if (!g_pending.rows.empty() && townrefill::SameWorld(g_pending.world, world) != 1) g_queueOtherWorld += (long long)g_pending.KeepIf(0);
    g_pending.world = world;
    long long q = 0;
    for (size_t i = 0; i < w.size(); ++i)
    {
        dlglk::Merge(&g_dl, w[i].npc, w[i].conv, w[i].val, dlglk::kChange);
        if (g_pending.Add(w[i]) == 1) ++q; else ++g_queueFull;
    }
    g_queued += q; g_tmplQueued += q;
    g_flushSoon = 1;
    Say("held change npc=" + npc + " uid=" + N(uid) + " rows=" + N(q) + " - its template read: queued, sent as CHANGE_IF");
}
/* the uid's template looked at once (c: its body here, 0 = looked up): a named character's template key is kept for it, any other
   character is noted 'not named' - only when the flag itself says so. 1 = a named character's key noted now; 0 = nothing new
   (looked at before, or the book is full); -1 = it did not read (no body, the flag read failed, or a named character's stringID
   did not read): nothing noted, asked again at the next key-making point. release 0: the caller releases the uid's held changes itself
   (DlgLockNoteWorldBody, once the body's key is noted) */
int NoteTemplateOf(unsigned int uid, void* c, int release = 1)
{
    if (uid == 0 || g_keys.TemplateKnown(uid)) return 0;
    if (c == 0) c = FindSpawned(uid);
    void* gd = CharTemplatePod(c);
    if (gd == 0) return -1;
    const int named = WsTemplateIsUnique(gd);
    if (named < 0) { if (FirstFail(uid)) ++g_keyTmplFault; return -1; }
    std::string sid;
    if (named == 1)
    {
        char b[512];   /* larger than any key: a stringID too long for one reads, and TemplateKeyFor refuses it below */
        if (WsRecordSid(gd, b, (int)sizeof(b)) != 1) { if (FirstFail(uid)) ++g_keyTmplSidFail; return -1; }
        sid = b;
    }
    const std::string tk = dlglk::TemplateKeyFor(named, sid);
    if (named == 1 && tk.empty()) ++g_keyTmplNoSid;   /* named, but its stringID cannot be a key: its lasting key stands */
    if (g_keys.NoteTemplate(uid, tk) != 1) return 0;
    if (release != 0) ReleaseHeld(uid);   /* changes held while it did not read go now, wherever the read happened */
    if (tk.empty()) { if (named != 1) ++g_keyNotNamed; return 0; }
    ++g_keyTmpl;
    return 1;
}
/* the key of the character named `uid` (c: its body here, 0 = looked up): a named character's template key, else the lasting key
   held for the uid ("" = none: no row, plain game behaviour). While its template does not read it has none: a named character's
   rows never go under its lasting key. */
std::string NpcKeyOf(unsigned int uid, void* c)
{
    if (uid == 0 || NoteTemplateOf(uid, c) < 0) return std::string();
    return g_keys.KeyOf(uid);
}
/* the table as a map (MAIN THREAD); false = not read */
bool ReadTable(void* dlg, std::map<void*, int>* out)
{
    out->clear();
    int n = 0;
    if (TablePod(dlg, g_buf, kTableCap, &n) != 1) return false;
    for (int i = 0; i < n; ++i) (*out)[g_buf[i].line] = g_buf[i].val;
    return true;
}

/* MAIN THREAD: changes of an NPC this game runs whose template did not read (NoteTemplateOf -1) go into the hold book (dlglockwire.h
   HoldBook) - whether it is a named character is not known. A seed is not held (a later pass offers the table again). */
void KeepForTemplate(unsigned int uid, const std::vector<std::pair<void*, int> >& rows, int kind, const std::map<void*, int>* before)
{
    if (kind != dlglk::kChange) { g_tmplSeedSkipped += (long long)rows.size(); return; }
    const std::string world = StoreWorldStamp();
    if (!g_hold.rows.empty() && townrefill::SameWorld(g_hold.world, world) != 1) g_tmplDropped += (long long)g_hold.KeepIf(0);
    g_hold.world = world;
    long long kept = 0;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        dlglk::WireRow r; r.conv = LineSid(rows[i].first); r.val = rows[i].second; r.uid = uid;
        if (before != 0) { std::map<void*, int>::const_iterator b = before->find(rows[i].first); r.from = (b != before->end()) ? b->second : dlglk::kFromNone; }
        const int a = g_hold.Add(r);
        if (a == 1) ++kept; else if (a == 0) ++g_noConv; else ++g_tmplWaitFull;
    }
    g_tmplKept += kept;
    Say("change uid=" + N(uid) + " rows=" + N(kept) + " HELD - the NPC's template did not read (named or not unknown); sent once it reads");
}
/* MAIN THREAD, every safe point: held rows of an NPC this game no longer runs are dropped (the game that runs it decides them; the
   world's rows are written back); for the rest the template is asked again at most once a second - a read releases them
   (NoteTemplateOf -> ReleaseHeld). */
void RetryTemplateWait(DWORD now)
{
    if (g_hold.rows.empty()) return;
    const bool look = (now - g_tmplWaitAt >= 1000);
    if (look) g_tmplWaitAt = now;
    std::vector<unsigned int> uids;
    for (std::map<unsigned int, std::map<std::string, dlglk::WireRow> >::const_iterator it = g_hold.rows.begin(); it != g_hold.rows.end(); ++it) uids.push_back(it->first);
    for (size_t i = 0; i < uids.size(); ++i)
    {
        const unsigned int uid = uids[i];
        if (!net::IsUidMine(uid))
        {
            g_tmplDropped += (long long)g_hold.Drop(uid);
            const std::string k = NpcKeyOf(uid, 0);
            if (!k.empty()) g_applyNpc.insert(k);   /* the world's rows are written back */
            continue;
        }
        if (g_keys.TemplateKnown(uid)) ReleaseHeld(uid);
        else if (look) (void)NoteTemplateOf(uid, 0);   /* a read releases them */
    }
}

/* rows of one character to the world server (kind CHANGE or SEED); MAIN THREAD. Returns the rows sent. before: the table before the
   line ran (CHANGE) - a row the link cannot take is kept with the value it changed from (sent later as CHANGE_IF) and the NPC's uid. */
long long SendRows(void* dlg, const std::vector<std::pair<void*, int> >& rows, int kind, const char* why, const std::map<void*, int>* before = 0)
{
    if (rows.empty()) return 0;
    void* c = SpeakerPod(dlg);
    const unsigned int uid = (c != 0) ? FindSpawnedUid(c) : 0u;
    if (uid == 0 || !net::IsUidMine(uid)) { if (kind == dlglk::kChange) g_notMine += (long long)rows.size(); return 0; }
    if (NoteTemplateOf(uid, c) < 0) { KeepForTemplate(uid, rows, kind, before); return 0; }   /* never under the lasting key of a maybe-named NPC */
    const std::string npc = NpcKeyOf(uid, c);
    if (npc.empty())
    {
        g_noKey += (long long)rows.size();
        if (kind == dlglk::kChange) Say("change uid=" + N(uid) + " rows=" + N((long long)rows.size()) + " NOT SENT - this game holds no lasting key for the NPC (made during play and not loaded from a save, or its owner sent none) (skipped-no-key)");
        return 0;
    }
    std::vector<dlglk::WireRow> w;
    std::string words;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        dlglk::WireRow r; r.npc = npc; r.conv = LineSid(rows[i].first); r.val = rows[i].second; r.uid = uid;
        if (before != 0) { std::map<void*, int>::const_iterator b = before->find(rows[i].first); r.from = (b != before->end()) ? b->second : dlglk::kFromNone; }
        if (r.conv.empty() || !dlglk::RowOk(r.npc, r.conv, r.val)) { ++g_noConv; continue; }
        w.push_back(r);
        if (i < 6) words += (words.empty() ? "" : ";") + r.conv + "=" + N(r.val);
    }
    if (w.empty()) return 0;
    std::vector<std::vector<char> > msgs;
    bool ok = dlglk::EncodeChunks(&msgs, kind, w);
    for (size_t m = 0; ok && m < msgs.size(); ++m) ok = StoreSendDlgLock(msgs[m]);
    if (!ok)
    {
        g_sendFailed += (long long)w.size();
        if (kind == dlglk::kChange)
        {   /* F1907 SHOULD-FIX 3: kept and sent when the link is up (FlushPending); this game's copy holds the change meanwhile */
            const std::string world = StoreWorldStamp();
            if (!g_pending.rows.empty() && townrefill::SameWorld(g_pending.world, world) != 1) g_queueOtherWorld += (long long)g_pending.KeepIf(0);
            g_pending.world = world;
            for (size_t i = 0; i < w.size(); ++i)
            {
                dlglk::Merge(&g_dl, w[i].npc, w[i].conv, w[i].val, dlglk::kChange);
                if (g_pending.Add(w[i]) == 1) ++g_queued; else ++g_queueFull;
            }
        }
    }
    else
    {
        if (kind == dlglk::kChange) for (size_t i = 0; i < w.size(); ++i) { g_book.Sent(dlglk::Key(w[i].npc, w[i].conv)); dlglk::Merge(&g_dl, w[i].npc, w[i].conv, w[i].val, dlglk::kChange); }
        if (kind == dlglk::kChange) g_sent += (long long)w.size(); else g_seedOffered += (long long)w.size();
    }
    if (kind == dlglk::kChange || !ok)
        Say(std::string(kind == dlglk::kChange ? "change" : "seed") + " npc=" + npc + " uid=" + N(uid) + " rows=" + N((long long)w.size()) + " [" + words
            + (w.size() > 6 ? ";..." : "") + "] " + (ok ? "sent" : (kind == dlglk::kChange ? "NOT SENT (the world server link is down) - kept, sent when it is up" : "NOT SENT (the world server link is down)")) + " (" + why + ")");
    return ok ? (long long)w.size() : 0;
}

/* F1907 SHOULD-FIX 3, MAIN THREAD: the kept CHANGE rows sent once the link takes them (tried at most once a second, and at the
   first safe point after a WELCOME of this world). A row of an NPC this game no longer runs is dropped (the game that runs it now
   decides its rows; the world's row, held back while kept, is written here instead). The rest go as CHANGE_IF with the value each
   row changed from: the world server takes a row only while its own row still holds that value, so a change kept here never
   overwrites a newer change another game made meanwhile (that row comes back REFUSED with the world's value, written here). A part
   sent before a later part failed is sent again with the rest - the world's row then holds the new value and the repeat is refused
   with that same value. */
void FlushPending(DWORD now)
{
    if (g_pending.rows.empty()) return;
    if (g_flushSoon == 0 && now - g_pendingTryAt < 1000) return;
    g_flushSoon = 0;
    g_pendingTryAt = now;
    std::vector<dlglk::WireRow> all, w;
    g_pending.All(&all);
    long long notMine = 0;
    for (size_t i = 0; i < all.size(); ++i)
    {
        if (all[i].uid != 0 && net::IsUidMine(all[i].uid)) { w.push_back(all[i]); continue; }
        g_pending.rows.erase(dlglk::Key(all[i].npc, all[i].conv));
        g_applyNpc.insert(all[i].npc);
        ++notMine;
    }
    if (notMine > 0) { g_queueNotMine += notMine; Say("kept change rows=" + N(notMine) + " DROPPED - this game no longer runs the NPC"); }
    if (w.empty()) return;
    std::vector<std::vector<char> > msgs;
    if (!dlglk::EncodeChunks(&msgs, dlglk::kChangeIf, w)) return;
    for (size_t m = 0; m < msgs.size(); ++m) if (!StoreSendDlgLock(msgs[m])) return;   /* still down: kept */
    for (size_t i = 0; i < w.size(); ++i) { g_book.Sent(dlglk::Key(w[i].npc, w[i].conv)); dlglk::Merge(&g_dl, w[i].npc, w[i].conv, w[i].val, dlglk::kChange); }
    g_sent += (long long)w.size(); g_queueSent += (long long)w.size();
    Say("kept change rows=" + N((long long)w.size()) + " sent as CHANGE_IF (the world server link is up again)");
    g_pending.rows.clear();
}

/* MAIN THREAD: the character's table as its uid's snapshot when it has none - taken when the character gets its key, so its first
   line run off the main thread is compared (CHANGE), not offered as SEED. A held snapshot is kept: a line on the ring compares
   against it. */
void SnapshotIfNone(unsigned int uid, void* c)
{
    if (uid == 0 || c == 0 || g_shadow.find(uid) != g_shadow.end()) return;
    void* dlg = DialogueOfPod(c);
    std::map<void*, int> t;
    if (dlg != 0 && ReadTable(dlg, &t)) { g_shadow[uid] = t; ++g_snapAtKey; }
}

/* the uid of a Dialogue's character (0 = not a replicated one: it never sends) */
unsigned int UidOfDlg(void* dlg)
{
    void* c = SpeakerPod(dlg);
    return c != 0 ? FindSpawnedUid(c) : 0u;
}
/* the changed rows of one Dialogue against a 'before' table, sent; the snapshot updated. MAIN THREAD. */
void CompareAndSend(void* dlg, const std::map<void*, int>& before, const std::map<void*, int>& after, const char* why)
{
    std::vector<std::pair<void*, int> > ch;
    int gone = 0;
    dlglk::Changed(before, after, &ch, &gone);
    g_gone += gone;
    const unsigned int uid = UidOfDlg(dlg);
    if (uid != 0) g_shadow[uid] = after;
    if (!ch.empty()) SendRows(dlg, ch, dlglk::kChange, why, &before);
}
/* F1907 NIT: a table with no 'before' (no snapshot of its uid yet): which rows the line changed is not known, so they are offered
   as SEED - a row the world server lacks is taken, a held one stays - never as CHANGE over the world's newer rows. MAIN THREAD. */
void OfferUnknown(void* dlg, const std::map<void*, int>& after, const char* why)
{
    ++g_noSnap;
    const unsigned int uid = UidOfDlg(dlg);
    if (uid != 0) g_shadow[uid] = after;
    if (after.empty()) return;
    std::vector<std::pair<void*, int> > all(after.begin(), after.end());
    SendRows(dlg, all, dlglk::kSeed, why);
}

/* a named character seen for the first time: the world's rows of its template key are written at the next safe point. MAIN THREAD. */
void NoteKeyNow(unsigned int uid, void* c)
{
    if (NoteTemplateOf(uid, c) != 1) return;
    g_applyNpc.insert(g_keys.KeyOf(uid));
    SnapshotIfNone(uid, c != 0 ? c : (void*)FindSpawned(uid));
}
/* every loaded character with that NPC key (owned or copy) */
void CharsOfKey(const std::map<std::string, std::vector<void*> >& idx, const std::string& npc, std::vector<void*>* out)
{
    out->clear();
    std::map<std::string, std::vector<void*> >::const_iterator it = idx.find(npc);
    if (it != idx.end()) *out = it->second;
}
void BuildIndex(std::map<std::string, std::vector<void*> >* idx)
{
    idx->clear();
    const int cap = MirrorCapacity();
    for (int i = 0; i < cap; ++i)
    {
        unsigned int u = 0; ::Character* ch = 0;
        if (!MirrorSlot(i, &u, &ch) || u == 0 || ch == 0) continue;
        NoteKeyNow(u, ch);
        const std::string k = NpcKeyOf(u, ch);
        if (k.empty()) continue;
        std::vector<void*>& v = (*idx)[k];
        bool have = false;
        for (size_t j = 0; j < v.size(); ++j) if (v[j] == (void*)ch) have = true;
        if (!have) v.push_back(ch);
    }
}
/* "table npc=.. uid=.. mine|copy rows=<n> [<conv>=<v>;..]" - the character's table read back (the first 8 rows) */
void SayTable(const std::string& npc, void* c, void* dlg, const char* when)
{
    std::map<void*, int> t;
    const unsigned int uid = FindSpawnedUid(c);
    const std::string who = "table npc=" + npc + " uid=" + N(uid) + " " + (uid != 0 && net::IsUidMine(uid) ? "mine" : "copy");
    if (!ReadTable(dlg, &t)) { Say(who + " rows=? (the table did not read) (" + when + ")"); return; }
    std::string w; int i = 0;
    for (std::map<void*, int>::const_iterator it = t.begin(); it != t.end() && i < 8; ++it, ++i) { const std::string s = LineSid(it->first); w += (i ? ";" : "") + (s.empty() ? std::string("?") : s) + "=" + N(it->second); }
    Say(who + " rows=" + N((long long)t.size()) + " [" + w + (t.size() > 8 ? ";..." : "") + "] (" + when + ")");
}
/* the world rows of one NPC written into one character's table; MAIN THREAD, safe point */
void ApplyNpc(const std::string& npc, void* c)
{
    void* dlg = DialogueOfPod(c);
    if (dlg == 0) { ++g_noChar; return; }
    if (kDlgLockIndexRva == 0 || kDlgLockGetDataRva == 0 || GameWorldPtr() == 0) { ++g_noAddr; return; }
    const uintptr_t base = (uintptr_t)::GetModuleHandleA(0);
    const MapIndexFn idxFn = (MapIndexFn)(base + (uintptr_t)kDlgLockIndexRva);
    const GetDataFn getFn = (GetDataFn)(base + (uintptr_t)kDlgLockGetDataRva);
    std::map<void*, int> have;
    if (!ReadTable(dlg, &have)) { ++g_unread; return; }
    const std::string from = npc + "|";
    const unsigned int hu = FindSpawnedUid(c);
    int wrote = 0;
    for (dlglk::Table::const_iterator it = g_dl.lower_bound(from); it != g_dl.end() && it->first.compare(0, from.size(), from) == 0; ++it)
    {
        if (g_book.Waiting(it->first) || g_pending.Has(it->first)) { ++g_heldForEcho; continue; }   /* this game's own change goes first */
        const std::string conv = it->first.substr(from.size());
        if (g_hold.Holds(hu, conv)) { ++g_heldForEcho; continue; }   /* this game's change, held while its template did not read, goes first */
        ::GameData* gd = GameWorldPtr()->gamedata.getData(conv);
        void* line = (gd != 0) ? GetLinePod(getFn, gd) : 0;
        if (line == 0) { ++g_noLine; if (g_noLine <= 5) Say("write npc=" + npc + " conv=" + conv + " REFUSED - the conversation has no line object on this game"); continue; }
        std::map<void*, int>::const_iterator h = have.find(line);
        if (dlglk::ApplyStep(h != have.end() ? 1 : 0, h != have.end() ? h->second : 0, it->second) == 0) { ++g_same; continue; }
        if (WritePod(idxFn, dlg, line, it->second) != 1) { ++g_faults; Say("write npc=" + npc + " conv=" + conv + " FAULTED in operator[] 0x6A3AA0"); continue; }
        ++g_applied; ++wrote;
        have[line] = it->second;
        const unsigned int uid = FindSpawnedUid(c);
        Say("write npc=" + npc + " uid=" + N(uid) + " " + (uid != 0 && net::IsUidMine(uid) ? "mine" : "copy") + " conv=" + conv + "=" + N(it->second) + " (the world's row)");
    }
    if (wrote > 0) { const unsigned int su = FindSpawnedUid(c); if (su != 0) g_shadow[su] = have; SayTable(npc, c, dlg, "after the world's rows were written"); }   /* written here, not by a line: never sent back as this game's change */
}

/* the after-load pass: every loaded character's rows written, then this game's own NPCs' tables offered (SEED) */
void LoadPass()
{
    ++g_seedPasses;
    std::map<std::string, std::vector<void*> > idx;
    BuildIndex(&idx);
    g_shadow.clear();
    for (std::map<std::string, std::vector<void*> >::const_iterator it = idx.begin(); it != idx.end(); ++it)
    {
        const std::string from = it->first + "|";
        dlglk::Table::const_iterator r = g_dl.lower_bound(from);
        const bool rows = (r != g_dl.end() && r->first.compare(0, from.size(), from) == 0);
        for (size_t j = 0; j < it->second.size(); ++j)
        {
            if (rows) ApplyNpc(it->first, it->second[j]);
            void* dlg = DialogueOfPod(it->second[j]);
            if (rows && dlg != 0) SayTable(it->first, it->second[j], dlg, "after-load");
            std::map<void*, int> now;
            if (dlg == 0 || !ReadTable(dlg, &now)) continue;
            { const unsigned int su = FindSpawnedUid(it->second[j]); if (su != 0) g_shadow[su] = now; }
            if (now.empty()) continue;
            std::vector<std::pair<void*, int> > all(now.begin(), now.end());
            SendRows(dlg, all, dlglk::kSeed, "after-load seed");
        }
    }
}

void Report()
{
    const std::string r = "sent=" + N(g_sent) + " sendFailed=" + N(g_sendFailed) + " notMine=" + N(g_notMine) + " skippedNoKey=" + N(g_noKey)
        + " noConv=" + N(g_noConv) + " gone=" + N(g_gone) + " unread=" + N(g_unread) + " recv=" + N(g_recv) + " malformed=" + N(g_malformed)
        + " echoes=" + N(g_echoes) + " heldForEcho=" + N(g_heldForEcho) + " applied=" + N(g_applied) + " same=" + N(g_same)
        + " refusedNoChar=" + N(g_noChar) + " refusedNoLine=" + N(g_noLine) + " refusedNoAddr=" + N(g_noAddr) + " faults=" + N(g_faults) + " notLoaded=" + N(g_notLoaded)
        + " blocked=" + N(g_blocked) + " seedOffered=" + N(g_seedOffered) + " loadPasses=" + N(g_seedPasses) + " ownerTaken=" + N(g_ownerTaken)
        + " queued=" + N(g_queued) + " queueFull=" + N(g_queueFull) + " queueSent=" + N(g_queueSent) + " queueOtherWorld=" + N(g_queueOtherWorld) + " queueNotMine=" + N(g_queueNotMine)
        + " queueRefused=" + N(g_queueRefused) + " kept=" + N((long long)g_pending.rows.size())
        + " keyWorld=" + N(g_keyWorld) + " keyListed=" + N(g_keyListed) + " keyListedSame=" + N(g_keyListedSame) + " keyOldKept=" + N(g_keyOldKept) + " keyNewBeforeRows=" + N(g_keyNewBeforeRows) + " keyTravelled=" + N(g_keyTravelled) + " keyDropped=" + N(g_keyDropped) + " keyForgot=" + N(g_keyForgot) + " keyFull=" + N(g_keys.full) + " keys=" + N((long long)g_keys.keys.size()) + " keyTemplate=" + N(g_keyTmpl) + " keyNotNamed=" + N(g_keyNotNamed) + " keyTemplateFault=" + N(g_keyTmplFault) + " keyTemplateNoSid=" + N(g_keyTmplNoSid) + " keyTemplateSidFail=" + N(g_keyTmplSidFail) + " tmplKept=" + N(g_tmplKept) + " tmplQueued=" + N(g_tmplQueued) + " tmplDropped=" + N(g_tmplDropped) + " tmplFull=" + N(g_tmplWaitFull) + " tmplWaiting=" + N((long long)g_hold.Count()) + " seedNoTemplate=" + N(g_tmplSeedSkipped) + " noSnapshot=" + N(g_noSnap) + " snapshotAtKey=" + N(g_snapAtKey)
        + " offMain=" + N((long long)g_offMain) + " ringLost=" + N((long long)g_ringLost) + " rows=" + N((long long)g_dl.size()) + " lines=" + N(g_lines) + " over=" + N(g_linesOver);
    if (r == g_lastReport) return;
    g_lastReport = r;
    DebugLog("[DLGLOCK] REPORT " + r);
}

}   // namespace

void DlgLockBefore(void* dlg, DlgLockSnap* s)
{
    s->dlg = dlg; s->ok = 0; s->n = 0;
    Ent e[128];
    int n = 0;
    if (dlg == 0) return;
    if (TablePod(dlg, e, 128, &n) != 1)
    {   /* F1907 NIT: a table over 128 rows is read whole into its uid's snapshot - the after-read compares against it */
        const unsigned int uid = UidOfDlg(dlg);
        std::map<void*, int> whole;
        if (uid != 0 && ReadTable(dlg, &whole)) g_shadow[uid] = whole;
        return;
    }
    for (int i = 0; i < n; ++i) { s->line[i] = e[i].line; s->val[i] = (unsigned char)e[i].val; }
    s->n = n; s->ok = 1;
}

void DlgLockAfter(DlgLockSnap* s)
{
    if (s == 0 || s->dlg == 0) return;
    std::map<void*, int> after;
    if (!ReadTable(s->dlg, &after)) { ++g_unread; return; }
    std::map<void*, int> before;
    if (s->ok == 1) { for (int i = 0; i < s->n; ++i) before[s->line[i]] = s->val[i]; }
    else
    {   /* the 128-row read failed: the uid's snapshot is the 'before' (DlgLockBefore read a larger table whole into it) */
        std::map<unsigned int, std::map<void*, int> >::const_iterator sh = g_shadow.find(UidOfDlg(s->dlg));
        if (sh == g_shadow.end()) { OfferUnknown(s->dlg, after, "a line ran on the main thread, no snapshot"); return; }
        before = sh->second;
    }
    CompareAndSend(s->dlg, before, after, "a line ran on the main thread");
}

void DlgLockOffMain(void* dlg)
{
    if (dlg == 0) return;
    ::InterlockedIncrement64(&g_offMain);
    const LONG w = ::InterlockedIncrement(&g_ringW) - 1;
    void* old = ::InterlockedExchangePointer((PVOID volatile*)&g_ring[(unsigned)w & 255u], dlg);
    if (old != 0) ::InterlockedIncrement64(&g_ringLost);   /* a slot not drained yet: that line's change is seen at the next after-load pass */
}

void DlgLockNoteRows(const std::vector<char>& payload)
{
    int kind = 0;
    std::vector<dlglk::WireRow> in;
    if (dlglk::Decode(payload.empty() ? 0 : &payload[0], payload.size(), &kind, &in) == 0)
    { ++g_malformed; Say("a malformed DLG_LOCK from the world server - ignored"); return; }
    for (size_t i = 0; i < in.size(); ++i)
    {
        ++g_recv;
        const std::string k = dlglk::Key(in[i].npc, in[i].conv);
        dlglk::Merge(&g_dl, in[i].npc, in[i].conv, in[i].val, dlglk::kRows);   /* the world server's row replaces this game's copy */
        if (kind == dlglk::kEcho) { ++g_echoes; if (!g_book.Echo(k)) continue; }
        else if (kind == dlglk::kRefused)
        {   /* a kept change the world server did not take (another game changed the row after it was made): the world's row is written */
            ++g_queueRefused;
            if (g_queueRefused <= 5) Say("kept change npc=" + in[i].npc + " conv=" + in[i].conv + " REFUSED by the world server (changed by another game since) - its row " + N(in[i].val) + " is written");
            if (!g_book.Echo(k)) continue;
        }
        else if (g_book.Waiting(k)) continue;   /* written when this game's own send is answered */
        if (g_pending.Has(k)) continue;   /* F1907 SHOULD-FIX 3: this game's kept change is sent first; its echo writes the row */
        g_applyNpc.insert(in[i].npc);
    }
}

void DlgLockLinkReset()
{
    g_dl.clear();
    g_book.Clear();
    g_applyNpc.clear();
    {   /* the lasting keys name uids of one world: a WELCOME of another world drops them (a book noted before any WELCOME is that world's) */
        const std::string w = StoreWorldStamp();
        if (!g_keys.world.empty() && townrefill::SameWorld(g_keys.world, w) != 1) { g_keyDropped += (long long)g_keys.keys.size(); g_keys.Clear(); g_shadow.clear(); g_tmplFailSeen.clear(); }
        g_keys.world = w;
    }
    /* F1907 SHOULD-FIX 3: kept changes survive the relink (they are sent once it is up) - only those of this world */
    if (!g_pending.rows.empty() && townrefill::SameWorld(g_pending.world, StoreWorldStamp()) != 1)
    {
        const size_t n = g_pending.KeepIf(0);
        g_queueOtherWorld += (long long)n;
        Say("kept change rows=" + N((long long)n) + " DROPPED - made in another world");
    }
    if (!g_pending.rows.empty()) g_flushSoon = 1;   /* this world's link is up: the kept rows go at the next safe point */
    if (!g_hold.rows.empty() && townrefill::SameWorld(g_hold.world, StoreWorldStamp()) != 1) g_tmplDropped += (long long)g_hold.KeepIf(0);   /* held changes of another world */
}

void DlgLockOwnerTaken(unsigned int uid)
{
    if (uid == 0) return;
    if (!OnMain()) { g_applyAll = 1; return; }
    ++g_ownerTaken;
    g_taken.push_back(uid);
}

void DlgLockArmLoad()
{
    ::InterlockedExchange(&g_loadArmedAt, (LONG)::GetTickCount());
    ::InterlockedExchange(&g_loadArmed, 1);
}

#ifdef SW_DEV_BUILD
/* TEST-ONLY dlglocktest, at the K2 safe point: the conversation g_dltSid locked on the character g_dltUid here exactly as the line effect
   'lock this dialog' locks it - the engine's operator[] on the character's table, the row set 1 - between the same before / after reads a
   played line's actions get (DlgLockBefore / DlgLockAfter), so the change goes to the world server as that line's would (when it holds
   the character's key). A character this game does not run is refused: a copy's row is never sent, so the copy here would show a lock
   the world does not hold. One [DLG] line. */
static void DltRun()
{
    const unsigned int uid = g_dltUid;
    const std::string sid = g_dltSid;
    g_dltUid = 0; g_dltSid.clear();
    if (!net::IsUidMine(uid))
    {
        DebugLog("[DLG] dlglocktest uid=" + N(uid) + " conv=" + sid + " REFUSED - this game does not run the character (a copy's row is not sent)");
        return;
    }
    void* c = FindSpawned(uid);
    void* dlg = c != 0 ? DialogueOfPod(c) : 0;
    ::GameData* gd = (dlg != 0 && kDlgLockIndexRva != 0 && kDlgLockGetDataRva != 0) ? GameWorldPtr()->gamedata.getData(sid) : 0;
    const uintptr_t base = (uintptr_t)::GetModuleHandleA(0);
    void* line = gd != 0 ? GetLinePod((GetDataFn)(base + (uintptr_t)kDlgLockGetDataRva), gd) : 0;
    if (line == 0)
    {
        DebugLog("[DLG] dlglocktest uid=" + N(uid) + " conv=" + sid + " REFUSED - " + std::string(dlg == 0 ? "no character with a dialogue here"
                 : gd == 0 ? "no such conversation here, or the table's engine calls are not resolved" : "the conversation has no line object"));
        return;
    }
    DlgLockSnap s;
    DlgLockBefore(dlg, &s);
    const int w = WritePod((MapIndexFn)(base + (uintptr_t)kDlgLockIndexRva), dlg, line, 1);
    DlgLockAfter(&s);
    const std::string key = NpcKeyOf(uid, c);
    DebugLog("[DLG] dlglocktest uid=" + N(uid) + " conv=" + sid + " key=" + (key.empty() ? std::string("none") : key) + (net::IsUidMine(uid) ? " mine" : " copy")
             + (w == 1 ? " LOCKED (row 1 written; sent as this game's change when it runs the character and holds its key)" : " FAULTED in operator[]"));
}
#endif

void DlgLockSafePoint()
{
    const DWORD now = ::GetTickCount();
    if (now - g_reportAt >= 60000) { g_reportAt = now; Report(); }
    if (EngineWritesBlocked() || GameWorldPtr() == 0) { if (!g_applyNpc.empty() || !g_taken.empty()) ++g_blocked; return; }
#ifdef SW_DEV_BUILD
    if (g_dltUid != 0) DltRun();   /* TEST-ONLY dlglocktest */
#endif
    RetryTemplateWait(now);   /* changes kept while their NPC's template did not read */
    FlushPending(now);   /* F1907 SHOULD-FIX 3 */
    /* the off-main ring: each Dialogue's table against the shadow copy */
    if ((LONG)(g_ringW - g_ringR) > 256) g_ringR = g_ringW - 256;   /* F1907 NIT: overrun - the overwritten slots were counted ringLost */
    for (int i = 0; i < 256 && g_ringR != g_ringW; ++i)
    {
        void* dlg = ::InterlockedExchangePointer((PVOID volatile*)&g_ring[(unsigned)g_ringR & 255u], 0);
        if (dlg == 0) break;   /* F1907 NIT: a slot claimed but not filled yet - read at the next safe point, never skipped */
        ++g_ringR;
        std::map<void*, int> after;
        if (!ReadTable(dlg, &after)) { ++g_unread; continue; }
        std::map<unsigned int, std::map<void*, int> >::const_iterator sh = g_shadow.find(UidOfDlg(dlg));
        if (sh == g_shadow.end()) { OfferUnknown(dlg, after, "a line ran off the main thread, no snapshot"); continue; }
        CompareAndSend(dlg, sh->second, after, "a line ran off the main thread");
    }
    if (::InterlockedCompareExchange(&g_loadArmed, 0, 0) != 0 && now - (DWORD)::InterlockedCompareExchange(&g_loadArmedAt, 0, 0) >= kLoadDelayMs)
    {
        ::InterlockedExchange(&g_loadArmed, 0);
        g_applyAll = 0; g_applyNpc.clear(); g_taken.clear();
        LoadPass();
        return;
    }
    if (g_applyNpc.empty() && g_taken.empty() && g_applyAll == 0) return;
    std::map<std::string, std::vector<void*> > idx;
    BuildIndex(&idx);
    std::set<std::string> want;
    if (g_applyAll != 0) { for (std::map<std::string, std::vector<void*> >::const_iterator it = idx.begin(); it != idx.end(); ++it) want.insert(it->first); }
    else want.swap(g_applyNpc);
    for (size_t i = 0; i < g_taken.size(); ++i)
    {
        const std::string k = NpcKeyOf(g_taken[i], FindSpawned(g_taken[i]));
        if (k.empty()) { ++g_noKey; continue; }
        want.insert(k);
        SnapshotIfNone(g_taken[i], FindSpawned(g_taken[i]));   /* this game runs it now: its next off-main line compares */
    }
    g_applyNpc.clear(); g_taken.clear(); g_applyAll = 0;
    std::vector<void*> chars;
    for (std::set<std::string>::const_iterator k = want.begin(); k != want.end(); ++k)
    {
        CharsOfKey(idx, *k, &chars);
        if (chars.empty()) { ++g_notLoaded; continue; }   /* not loaded here (or its handle differs here): written by the after-load pass when it is */
        for (size_t j = 0; j < chars.size(); ++j) ApplyNpc(*k, chars[j]);
    }
}

/* a body this game took from its own world - the save, an area file or the engine's population: the key its squad's stored record
   lists beside its handle (listedSerial / listedType, 0 = none - the key the person's rows were filed under by the game that first ran
   him), else its own handle (the file's handle when it came from one), is its lasting key (dlglk::WorldBodyKey); a named character's
   rows are keyed by its template, worked out from this body FIRST, so a named character keeps its own handle and never takes the
   listed key or counts as keyListed. One capped line per key taken from the record. MAIN THREAD. */
void DlgLockNoteWorldBody(unsigned int uid, void* c, unsigned int listedSerial, unsigned int listedType, unsigned int listedIndex)
{
    if (uid == 0 || c == 0) return;
    const int named = NoteTemplateOf(uid, c, 0);   /* before the key: WorldBodyKey asks Named; its held changes are released below */
    ObjId id = ObjId();
    const bool own = CaptureObjId(c, &id) && ObjIdValid(id) && id.serial != 0;
    unsigned int ks = 0, kt = 0, ki = dlglk::kNoKeyIndex;
    const int how = dlglk::WorldBodyKey(own ? id.serial : 0u, own ? id.type : 0u, listedSerial, listedType, g_keys.Named(uid), &ks, &kt,
                                        own ? id.index : dlglk::kNoKeyIndex, listedIndex, &ki);   /* T-1575 F2495: a key by its own handle is minted "S=;T=;I=" */
    if (how == dlglk::kWorldKeyOwn && ki != dlglk::kNoKeyIndex && dlglk::OldKeyHolds(g_dl, g_keys, uid, ks, kt) == 1) { ki = dlglk::kNoKeyIndex; ++g_keyOldKept; }   /* rule 1: rows under the old key stay his */
    else if (how == dlglk::kWorldKeyOwn && ki != dlglk::kNoKeyIndex && g_dl.empty()) ++g_keyNewBeforeRows;   /* review fold 7: counted, not re-keyed later */
    const int handle = (ks != 0 && g_keys.NoteWorld(uid, ks, kt, ki) == 1) ? 1 : 0;
    if (g_keys.TemplateKnown(uid)) ReleaseHeld(uid);   /* changes held while its template did not read go under the key just noted */
    if (handle != 0) ++g_keyWorld;
    if (handle != 0 && how == dlglk::kWorldKeyListedSame) ++g_keyListedSame;
    if (handle != 0 && how == dlglk::kWorldKeyListed)
    {
        ++g_keyListed;
        if (const int sw_qd = (++g_keyListedLines, QuietLogDecide(&s_rlKeyListedLines, "[DLGLOCK] key from the", (unsigned long long)(uid), SW_UIDKEY)))
            RateLogOut(sw_qd, "[DLGLOCK] key from the squad record uid=" + N(uid) + " key=" + (ki != dlglk::kNoKeyIndex ? dlglk::NpcKeyFull((int)ks, (int)kt, (int)ki) : dlglk::NpcKey((int)ks, (int)kt)) + " (its own handle "
                     + dlglk::NpcKeyFull((int)id.serial, (int)id.type, (int)id.index) + ")"
                     + (g_keyListedLines == kKeyListedLineCap ? std::string(" (the last such line - the count is the REPORT's keyListed)") : std::string()));
    }
    if (handle == 0 && named != 1) return;
    if (!NpcKeyOf(uid, c).empty()) g_applyNpc.insert(NpcKeyOf(uid, c));   /* the world's rows of the key are written at the next safe point */
    SnapshotIfNone(uid, c);
}

/* the key the owner's CONTEXT carried (net/session.cpp OnContext); a uid this game runs keeps its own. A named character's key is
   its template's, worked out here from the body this game holds whatever the CONTEXT carried. MAIN THREAD. */
void StoreSlaveBlockBodyHere(unsigned int uid); void StoreSlaveBlockForget(unsigned int uid);   /* T-1557: store.cpp (store.h) - the slave block's apply events */
void DlgLockNoteContextKey(unsigned int uid, unsigned int serial, unsigned int type, unsigned int index)
{
    const int r = g_keys.NoteTravelled(uid, serial, type, (uid != 0 && net::IsUidMine(uid)) ? 1 : 0, index);   /* T-1575 F2495: with the key's index */
    const int named = NoteTemplateOf(uid, 0);
    if (r == 1 || named == 1)
    {   /* a key learnt late (a copy, a new owner that held none): the world's rows of it are written at the next safe point */
        if (r == 1) ++g_keyTravelled;
        if (!NpcKeyOf(uid, 0).empty()) g_applyNpc.insert(NpcKeyOf(uid, 0));
        SnapshotIfNone(uid, FindSpawned(uid));
    }
    else if (r == 2) { ++g_keyDropped; if (g_keys.KeyOf(uid).empty()) g_shadow.erase(uid); }
    StoreSlaveBlockBodyHere(uid);   /* T-1557: a key learnt here - slaves waiting for this character as their owner are resolved at the slave tick */
}

/* spawn.cpp MirrorReclaimDestroyed: the uid's character is destroyed and the uid is finished (uids never repeat in a world) - its
   key and snapshot go, so the book holds only live characters. MAIN THREAD. */
void DlgLockForgetUid(unsigned int uid)
{
    if (g_keys.Forget(uid) == 1) ++g_keyForgot;
    g_shadow.erase(uid);
    g_tmplDropped += (long long)g_hold.Drop(uid);   /* the uid is finished: its held changes go */
    g_tmplFailSeen.erase(uid);
    StoreSlaveBlockForget(uid);   /* T-1557: a destroyed slave waits for nobody */
}

/* the key this game's CONTEXT for `uid` carries (spawn.cpp SendContextFor). MAIN THREAD. */
bool DlgLockKeyForContext(unsigned int uid, unsigned int* serial, unsigned int* type, unsigned int* index)
{
    return g_keys.Raw(uid, serial, type, index) == 1;   /* T-1575 F2495: *index the key's index (kNoKeyIndex: an old key) */
}

/* T-1557 (slaveblock.h): the key every game shares for the character named `uid` - the same key its lock rows are filed under (a named
   character's template key, else its lasting key; "" none). MAIN THREAD. */
std::string DlgLockKeyOfUid(unsigned int uid) { return NpcKeyOf(uid, 0); }
/* T-1557: the live character here whose shared key is `key` (*uidOut its uid), 0 none - a walk of the registered characters, as the
   after-load pass's index. A key names one person in a world; the first live body found is taken. MAIN THREAD. */
void* DlgLockFindByKey(const std::string& key, unsigned int* uidOut)
{
    *uidOut = 0;
    if (key.empty()) return 0;
    const int cap = MirrorCapacity();
    std::vector<std::string> ks; std::vector<unsigned int> us; std::vector< ::Character*> bodies;   /* the live characters the key may name */
    for (int i = 0; i < cap; ++i)
    {
        unsigned int u = 0; ::Character* ch = 0;
        if (!MirrorSlot(i, &u, &ch) || u == 0 || ch == 0) continue;
        const std::string k = NpcKeyOf(u, ch);
        if (dlglk::KeyNames(key, k) == 0) continue;   /* T-1575 F2495: exact, or an OLD wanted key "S=;T=" against the full key of its serial + type */
        ::Character* live = FindSpawned(u);
        if (live == 0) continue;   /* a retired or released row */
        ks.push_back(k); us.push_back(u); bodies.push_back(live);
    }
    const int at = dlglk::KeyPick(ks, key, false);   /* the exact key first; else the one rule-1 match - twins: none (no member order in this walk), the slave waits */
    if (at < 0) return 0;
    *uidOut = us[(size_t)at];
    return bodies[(size_t)at];
}

#ifdef SW_DEV_BUILD
/* TEST-ONLY `dlglocktest <uid> <dialog id>` (command_channel.cpp): armed here, run at the next K2 safe point (DltRun). MAIN THREAD. */
int LeverNameUid(const std::string& w, unsigned int* uid, std::string* label);   /* items.cpp - TEST-ONLY: uid | name:<N> | spawned:<T> */
std::string DlgLockTestArm(const std::string& arg)
{
    /* the character: a uid, or name:<Name>[#k] / spawned:<Template>[#k] / made:<label> (LeverNameUid) - uids are given out per game and
       differ from run to run, so a request names the character */
    char who[256] = { 0 }, sid[256] = { 0 };
    if (std::sscanf(arg.c_str(), "%255s %255s", who, sid) != 2) return "error dlglocktest: usage dlglocktest <uid | name:<Name>[#k] | spawned:<Template>[#k]> <dialog id>";
    unsigned int uid = 0; std::string label;
    const int named = LeverNameUid(who, &uid, &label);
    if (named < 0) return "error dlglocktest: " + std::string(who) + " - " + label;
    if (named == 0 && std::sscanf(who, "%u", &uid) != 1) uid = 0;
    if (uid == 0) return "error dlglocktest: usage dlglocktest <uid | name:<Name>[#k] | spawned:<Template>[#k]> <dialog id>";
    if (!net::IsUidMine(uid)) return "error dlglocktest: uid " + N(uid) + " is not run by this game (a copy's row is not sent to the world)";
    g_dltUid = uid; g_dltSid = sid;
    DebugLog("[DLG] dlglocktest uid=" + N(uid) + " conv=" + g_dltSid + " ARMED - locked at the next safe point");
    return "ok dlglocktest armed";
}
#endif

}   // namespace coop

// ownupload.cpp - T-885 piece 1 "Upload" (docs/design-ownrec.md sections 1, 2 and 6; owner 1734 / 1745 a / 1752 a).
//
// WHAT IT DOES. Every record this game writes into the player's own records folder goes to the world server right after its
// local commit (OWNREC PUT, src/common/ownrecwire.h), and the world server answers once its copy is on its disk (OK: stored,
// duplicate, superseded or refused). The OUTBOX is not a second copy: it is the records folder itself plus own.sent, which says
// per key the W (write number) and R (the world server's receipt) the world server last confirmed. A record whose W is above
// its own.sent line - or a text file whose bytes differ from the confirmed copy - is unconfirmed, and every unconfirmed record
// is sent again at every WELCOME (a join, a reconnect). Nothing on a timer. In this piece NOTHING READS THE SERVER'S COPY.
//   own.sent missing    = nothing confirmed yet (an older world's first upload: every key is sent once);
//   own.sent unreadable = NOTHING is sent this session, said once (the class "missing and unreadable treated as one answer").
// TEST-ONLY lever `ownrec compare` (each key: local W, the W / R the world server confirmed) and `ownrec hold on|off` (nothing
// is sent while on; local writes go on and are sent at `off` or at the next WELCOME of a later life).
// T-885 PIECE 2 "Take" (design section 3): before every load (PreloadHoldsTitleLoad) the game asks the world server what it holds
// (INDEX), fetches every key the world holds newer than its own (GET / REC / END), commits them into the records folder with the
// world's W (OwnStoreEnqueue; text files whole), raises its write counter to the world's highest W, and then sets own.sent to the
// INDEX - so own.sent is corrected at every join, not only by OKs. A record whose local W is above the world's is kept and sent
// (1745 a). At the title nothing is sent on a link until its take has finished (a folder older than the world's copy must not
// send its text files first). Review fold (2026-11-17): an indexed record is judged by its committed index entry (a file locked
// just now is not a missing one); a key not taken is asked again (3 rounds), then keeps its own.sent row and is held from the outbox
// while its copy is the one the take saw; no answer for 60 s begins the take again (twice at most), then releases the load; a taken
// record keeps its own write time. T-1578 (owner 2091 / 2078): before a fetched copy is filed over a newer local one, the local copy is
// KEPT (and sent) when the world's copy is byte for byte this folder's <key>.rec.prev - its own earlier write - else set aside whole in
// <records folder>\recover\own\ (TakeOwnCopyKept, OwnRecoverSetAside; at most once per key per take, the newest 5 per key kept; a
// failed set-aside leaves the local copy unreplaced and held from the upload); a world copy filed is noted in own.fromworld so it never
// counts as this folder's own previous copy; no player-visible text.
// MAIN THREAD ONLY. Plain file reads of the records folder; no engine call.
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "ownstore.h"
#include "coop_log.h"
#include "u8file.h"
#include "../common/ownrecwire.h"
#include "../common/fileprobe.h"
#include "../common/busyread.h"   /* T-1496 (F2188): a note file another program holds for a moment - wait for it, bounded */

/* T-1546 d: the gates of this file's lines that had a limit for the whole run - each about 5 full lines a minute per
   subject, then one count line a minute (the log header's SW_RATELOG / QuietLogDecide) */
#include "../common/logbudget.h"   /* T-1546 d: the gates below */
static swlogbudget::Gate s_rlTkSendFailed;   /* [OWNREC] take */
static swlogbudget::Gate s_rlFetchNoNote;    /* [OWNREC] fetch (T-1578 second re-check fold: a world copy not filed for want of its own.fromworld note) */

namespace coop { void HolderTakeBegins(); void HolderRowsAtIndex(const swholder::Views& v, unsigned long long top); }   /* store.cpp: the person holder table (src/common/personholder.h, in ownrecwire.h) */
namespace coop {

bool StoreSendAdmin(unsigned type, const std::vector<char>& payload);   /* store.cpp (store.h): one message up the world-server link; false = down or not welcomed */
std::string StoreLinkWorldId();                                         /* store.cpp (store.h): "" unless the link is up and welcomed (protocol agreed) */
long StoreNotebookLinkGen();                                            /* store.cpp (store.h): +1 at every new world-server link */

namespace {

std::string g_upDir, g_upStore;                                   /* the records folder the outbox belongs to, and its name */
int g_upSentState = -1;                                           /* -1 not read yet; ownrecw::kSentNone / kSentRead / kSentUnreadable */
std::map<std::string, ownrecw::SentRow> g_upSent;                 /* own.sent in memory */
std::set<std::string> g_upPending;                                /* keys to look at and send */
ownrecw::Flight g_upFlight;                                       /* review folds 2 / 3: the copies on this link not yet answered (ONE per key, at most ownrecw::kWindow) and the keys waiting behind one */
std::map<std::string, std::pair<unsigned long long, unsigned int> > g_upSettled;    /* key -> (W, CRC) answered superseded / refused this session: not sent again */
std::map<std::string, DWORD> g_upRetry;                           /* key -> when a local read failed (tried again 1 s later) */
int g_upResendDue = 0, g_upHold = 0, g_upUnreadableSaid = 0;
long long g_upSentN = 0, g_upConfirmed = 0, g_upDuplicate = 0, g_upSuperseded = 0, g_upRefused = 0;
long long g_upResent = 0, g_upLocalUnread = 0, g_upLocalChanged = 0, g_upTooBig = 0, g_upOkMalformed = 0, g_upOkNotInFlight = 0, g_upSentWriteFail = 0;
long long g_upLines = 0, g_upWelcomes = 0;
/* T-885 piece 2: the take - one exchange per (link, store) */
enum { kTkNone = 0, kTkAsked = 1, kTkFetch = 2, kTkWrite = 3, kTkDone = 4, kTkBusy = 5 };   /* T-1496: kTkBusy = the INDEX is in, a note file is busy - re-read each step */
struct TakeSt
{
    int phase; unsigned int token; long linkGen; std::string store;
    ownrecw::IndexMsg idx; ownrecw::TakePlan plan; size_t next, localHad; std::vector<std::string> batch; std::set<std::string> batchGot, failed;
    std::vector<std::string> taken; DWORD startMs, progressMs; unsigned int restarts, rounds;
    std::map<std::string, ownrecw::LocalVer> local;               /* T-1496: every key's local state, read at the INDEX (kept while the take waits) */
    std::map<std::string, std::pair<int, unsigned long> > busy;   /* T-1496: note file -> (coopbusy class, Windows error) of its last read that failed */
    std::map<std::string, unsigned long> unreadErr;               /* T-1496: key -> the Windows error of its last failed read (for the refusal line) */
    unsigned long long busyFromMs;                                /* T-1496: TakeNowMs of the first busy read; 0 = no wait began */
    std::set<std::string> asideDone, asideHeld;                   /* T-1578 review fold (finding 3): keys set aside in this take (once each); keys whose set-aside failed - not replaced, held from the upload */
    TakeSt() : phase(kTkNone), token(0), linkGen(-1), next(0), localHad(0), startMs(0), progressMs(0), restarts(0), rounds(0), busyFromMs(0) {}
};
TakeSt g_tk;
unsigned int g_tkToken = 0;
bool g_tkDoneValid = false; long g_tkDoneGen = -1; std::string g_tkDoneStore;
/* T-1578 group D: g_tkNoList - this take ended with no INDEX while the link was still up (ownrecw::TakeNoIndexRefuses): the load is refused;
   g_tkDropList / g_tkAskDropped - the TEST-ONLY `ownrec droplist on|off` lever and whether this take's index ask was dropped by it;
   counters ownrecver[staleBase,noListRefused,askDropped] */
bool g_tkNoList = false, g_tkDropList = false, g_tkAskDropped = false;
long long g_upStaleBase = 0, g_tkNoListRefused = 0, g_tkAskDroppedN = 0;
/* T-1578 group D review BLOCK 1: g_upSentLog - per key the (W, CRC) of each copy sent this session (ownrecw::SentLogNote); g_upFetch - a GET
   outside a take for the world's copy after a staleBase answer from another game's write: token -> (key, the refused copy's W and CRC);
   counters ownrecver2[lostAnswer,fetchSent,fetched,fetchSkipped,fetchFailed,waitLink] */
std::map<std::string, std::map<unsigned long long, unsigned int> > g_upSentLog;
struct UpFetch { std::string key; unsigned long long w; unsigned int crc; UpFetch() : w(0), crc(0) {} };
/* g_upClash - keys whose world copy another game moved on (a real clash): nothing of them goes up this session, the next load lays the
   world's copy. The player is not told (owner decision 2096: the local save is a backup; normal online games give no notice) - the
   [OWNREC] log line says it */
std::set<std::string> g_upClash;
std::map<unsigned int, UpFetch> g_upFetch;
unsigned int g_upFetchSeq = 0;
long long g_upLostAnswer = 0, g_upFetchSent = 0, g_upFetched = 0, g_upFetchSkipped = 0, g_upFetchFailed = 0, g_tkWaitLink = 0;
bool g_tkDoneRefused = false;   /* fold round 2: the last take ended REFUSED (ownrecw::TakeRefuses) - the load gate refuses its load; cleared when the load request goes away (OwnTakeLoadGone), so the next load takes again */
std::string g_tkNoUpStore;      /* fold round 2: a store whose take was refused - nothing of it goes up until a take of it ends clean */
DWORD g_tkHeardMs = 0; bool g_tkHeard = false;   /* fold round 2: the last time any message arrived on the world server's link (OwnTakeHeard) */
long long g_tkRestarted = 0, g_tkReleased = 0, g_tkRefetch = 0, g_tkUnread = 0, g_tkRefusedN = 0;
long long g_tkTakes = 0, g_tkRows = 0, g_tkGot = 0, g_tkSame = 0, g_tkNewer = 0, g_tkOnly = 0, g_tkFailed = 0, g_tkStale = 0, g_tkMalformed = 0, g_tkStatusBad = 0;
long long g_tkSentFixed = 0, g_tkSendFailed = 0, g_tkLastMs = -1, g_tkNotOpen = 0;
long long g_tkFinishes = 0;   /* T-1578 review fold 6: takes finished in this process (an event the fallen list's waiting rows look again on) */
/* T-1578 (owner 2091 / 2078): at a fetched key's REC (TakeOwnCopyKept) - ownPrevKept: a newer local copy kept because the world's copy is
   this folder's previous copy byte for byte (it goes up); setAside: a newer local copy (or a text file's other bytes) copied whole into
   <records folder>\recover\own\ before the world's copy replaced it; setAsideFail: one that could not be read or written there (the
   world's copy replaces it all the same - the server wins); g_tkOwnLines caps their log lines */
long long g_tkOwnPrevKept = 0, g_tkSetAside = 0, g_tkSetAsideFail = 0, g_tkOwnLines = 0;
/* review fold (findings 1, 3): own.fromworld in memory and its state (ownrecw kSentNone / kSentRead / kSentUnreadable, -1 not read); a write of
   it that failed; set-asides removed past the newest five of their key; keys a failed set-aside held unreplaced and held from the upload */
ownrecw::WorldFiled g_upWorldFiled; int g_upWorldFiledState = -1;
bool g_upWorldFiledBad = false;   /* second re-check fold: an own.fromworld.bad-* file is in the records folder - B is refused for every key */
long long g_upWorldFiledRenamed = 0;
long long g_upWorldFiledFail = 0, g_tkSetAsidePruned = 0, g_tkAsideHeldN = 0;
long long g_tkBusyWaits = 0, g_tkBusyReadAfter = 0, g_tkBusyRefused = 0;   /* T-1496: note files waited for / read within the bound / still busy at it */

std::string N(long long v) { char b[32]; _snprintf(b, 31, "%lld", v); b[31] = 0; return b; }
std::string U(unsigned long long v) { char b[32]; _snprintf(b, 31, "%llu", v); b[31] = 0; return b; }
std::string H8(unsigned int v) { char b[16]; _snprintf(b, 15, "%08x", v); b[15] = 0; return b; }
bool LineDue() { return ownrecw::LogThis(++g_upLines, 200); }   /* the per-record lines: the first 200, then every 100th */
std::string Leaf(const std::string& dir)
{
    const std::string::size_type s = dir.find_last_of("\\/");
    return s == std::string::npos ? dir : dir.substr(s + 1);
}

/* own.sent written whole: temp file, flushed, renamed over the old one (never in place) */
bool WriteSent()
{
    if (g_upDir.empty()) return false;
    const std::string path = g_upDir + "\\" + ownrecw::kSentFile, tmp = path + "." + N((long long)::GetCurrentProcessId()) + ".tmp";
    const std::string body = ownrecw::SentText(g_upSent);
    HANDLE h = U8CreateFile(tmp.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    BOOL ok = body.empty() ? TRUE : ::WriteFile(h, body.data(), (DWORD)body.size(), &wrote, 0);
    if (ok && wrote != (DWORD)body.size()) ok = FALSE;
    if (ok) ok = ::FlushFileBuffers(h);
    ::CloseHandle(h);
    if (!ok || !U8MoveFileEx(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { U8DeleteFile(tmp.c_str()); return false; }
    return true;
}

void LoadSent()
{
    const coopstore::FileProbe p = coopstore::ProbeFile(g_upDir + "\\" + ownrecw::kSentFile);
    g_upSentState = ownrecw::SentParse(p.kind, p.kind == coopstore::kFileReadable ? std::string(p.bytes.begin(), p.bytes.end()) : std::string(), &g_upSent);
    for (std::map<std::string, ownrecw::SentRow>::const_iterator fr = g_upSent.begin(); fr != g_upSent.end(); ++fr)   /* T-1578 group D: a copy sent before the last quit is this game's own */
        if ((fr->second.fw != 0 || fr->second.ow != 0) && (g_upSentLog.size() < ownrecw::kSentLogKeys || g_upSentLog.count(fr->first) != 0))
        {
            if (fr->second.ow != 0) ownrecw::SentLogNote(&g_upSentLog[fr->first], fr->second.ow, fr->second.ocrc);
            if (fr->second.fw != 0) ownrecw::SentLogNote(&g_upSentLog[fr->first], fr->second.fw, fr->second.fcrc);
        }
    if (g_upSentState == ownrecw::kSentUnreadable)
    {
        if (!g_upUnreadableSaid)
            ErrorLog("[OWNREC] own.sent of store " + g_upStore + " exists but cannot be read (" + (p.kind == coopstore::kFileReadable ? std::string("a line does not parse")
                     : "Windows error " + N((long long)p.err)) + ") - NOTHING is sent to the world server this session; what is unconfirmed is judged again at the next start");
        g_upUnreadableSaid = 1;
    }
    else DebugLog("[OWNREC] store " + g_upStore + ": own.sent " + (g_upSentState == ownrecw::kSentNone ? std::string("none - nothing confirmed yet, every record will be sent")
                  : "read, " + N((long long)g_upSent.size()) + " confirmed key(s)"));
}

/* this key's local version: W, its bytes (read from the records folder) and CRC. 1 = have it, 0 = nothing to send (none committed,
   no file, the file is not what the index names - a newer commit is landing and its own note follows), -1 = a read failed (try later;
   T-1496: `failed`, when given, gets that read's probe - its Windows error and size - without its bytes) */
int LocalOf(const std::string& key, unsigned long long* w, std::vector<char>* bytes, unsigned int* crc, unsigned int* people, bool readBytes, unsigned long long* at = 0,
            coopstore::FileProbe* failed = 0)
{
    const bool text = ownrecw::IsTextKey(key);
    unsigned long long seq = 0; long long len = 0; unsigned int icrc = 0; int chars = 0; long long wat = 0;
    if (!text && !OwnStoreCommittedLine(key, &seq, &len, &icrc, &chars, &wat)) return 0;
    if (at != 0) *at = (!text && wat > 0) ? (unsigned long long)wat : 0ULL;   /* review fold (finding 5): the record's own write time goes with it */
    if (!text && !readBytes) { *w = seq; *crc = icrc; *people = (unsigned int)(chars < 0 ? 0 : chars); return 1; }
    coopstore::FileProbe p = coopstore::ProbeFile(g_upDir + "\\" + (text ? key : coopown::RecFile(key)));
    if (text && p.kind == coopstore::kFileAbsent) return 0;
    if (p.kind != coopstore::kFileReadable && p.kind != coopstore::kFileAbsent) { ++g_upLocalUnread; if (failed != 0) { *failed = p; failed->bytes.clear(); } return -1; }
    unsigned int fcrc = p.kind == coopstore::kFileReadable ? coopstore::Crc32(p.bytes.empty() ? "" : &p.bytes[0], p.bytes.size()) : 0u;
    if (!text && (p.kind == coopstore::kFileAbsent || fcrc != icrc || (long long)p.bytes.size() != len))
    {   /* T-885 piece 2 fold round 2 (re-check fix 1 minor): <key>.rec is not the indexed copy - as the overlay's loader does, the indexed copy
           may be the kept <key>.rec.prev (a write that landed its file and not its index); sent from there. In neither file = 0 (it is gone). */
        const bool liveOther = p.kind == coopstore::kFileReadable;
        p = coopstore::ProbeFile(g_upDir + "\\" + coopown::PrevFile(key));
        if (p.kind != coopstore::kFileReadable && p.kind != coopstore::kFileAbsent) { ++g_upLocalUnread; if (failed != 0) { *failed = p; failed->bytes.clear(); } return -1; }
        fcrc = p.kind == coopstore::kFileReadable ? coopstore::Crc32(p.bytes.empty() ? "" : &p.bytes[0], p.bytes.size()) : 0u;
        if (p.kind == coopstore::kFileAbsent || fcrc != icrc || (long long)p.bytes.size() != len) { if (liveOther) ++g_upLocalChanged; return 0; }
    }
    *w = text ? ownrecw::TextW(OwnSeqNow(), g_upSent, key) : seq;
    *crc = fcrc; *people = text ? 0u : (unsigned int)(chars < 0 ? 0 : chars);
    if (bytes != 0) bytes->swap(p.bytes);
    return 1;
}

/* 1 sent, 0 nothing to send, -1 try again later */
int SendOne(const std::string& key)
{
    const bool text = ownrecw::IsTextKey(key);
    ownrecw::Put m; m.store = g_upStore; m.key = key;
    if (g_upClash.count(key) != 0) return 0;   /* T-1578 group D: another game moved the world's copy on - nothing of this key goes up until the next load lays the world's copy */
    const int lo = LocalOf(key, &m.w, &m.bytes, &m.crc, &m.people, true, &m.at);
    if (lo <= 0) return lo;
    { const std::map<std::string, ownrecw::SentRow>::const_iterator sb = g_upSent.find(key); m.base = sb != g_upSent.end() ? sb->second.r : 0ULL; }   /* T-1578 group D: the receipt this copy was made from (the world server compares and sets on it) */
    if (!ownrecw::Unconfirmed(g_upSent, key, text, m.w, m.crc)) return 0;
    const std::pair<unsigned long long, unsigned int> ver(m.w, m.crc);
    std::map<std::string, std::pair<unsigned long long, unsigned int> >::const_iterator st = g_upSettled.find(key);
    if (st != g_upSettled.end() && st->second == ver) return 0;
    std::map<std::string, std::pair<unsigned long long, unsigned int> >::const_iterator inf = g_upFlight.inflight.find(key);
    if (inf != g_upFlight.inflight.end())
    {   /* review fold 2: one copy of a key on the wire at a time - a newer one waits for the answer, then is judged again */
        if (inf->second != ver) g_upFlight.waiting.insert(key);
        return 0;
    }
    if (m.bytes.size() > ownrecw::kMaxRecord)
    {
        ++g_upTooBig;
        ErrorLog("[OWNREC] " + key + " W=" + U(m.w) + " is " + N((long long)m.bytes.size()) + " bytes, over the " + N((long long)ownrecw::kMaxRecord) + "-byte cap - not sent (counted tooBig)");
        g_upSettled[key] = ver;
        return 0;
    }
    m.len = (unsigned int)m.bytes.size();
    std::vector<char> b;
    if (!ownrecw::EncodePut(m, &b)) return 0;
    {   /* T-1578 group D: own.sent names this copy as in flight BEFORE it goes, so after a restart a staleBase answer or the take still knows it as this game's own */
        ownrecw::SentRowFlight(&g_upSent[key], m.w, m.crc);   /* the copy in flight; an unconfirmed one before it kept as the oldest */
        if (!WriteSent()) { ++g_upSentWriteFail; ErrorLog("[OWNREC] own.sent of store " + g_upStore + " could not be written before " + key + " W=" + U(m.w) + " went up - the copy in flight is known in memory only (sentWriteFail=" + N(g_upSentWriteFail) + ")"); }
    }
    if (!StoreSendAdmin(ownrecw::kMsgOwnRec, b)) return -1;
    ownrecw::FlightSent(&g_upFlight, key, m.w, m.crc);
    if (g_upSentLog.size() < ownrecw::kSentLogKeys || g_upSentLog.count(key) != 0) ownrecw::SentLogNote(&g_upSentLog[key], m.w, m.crc);   /* T-1578 group D: this session's copies (StaleBaseRoad) */
    ++g_upSentN;
    WentBackSentNote(key);
    if (LineDue()) DebugLog("[OWNREC] sent " + key + " W=" + U(m.w) + " bytes=" + N((long long)m.len) + " crc=" + H8(m.crc) + " people=" + N((long long)m.people) + " sent=" + N(g_upSentN));
    return 1;
}

/* every key the store has, and the three text files */
void AllKeys(std::vector<std::string>* out)
{
    OwnStoreKeys(out);
    out->push_back("pp.left.notes"); out->push_back("pp.ledger"); out->push_back("pp.handover");
    std::set<std::string> seen; std::vector<std::string> u;
    for (size_t i = 0; i < out->size(); ++i) if (ownrecw::IsTravelKey((*out)[i]) && seen.insert((*out)[i]).second) u.push_back((*out)[i]);
    out->swap(u);
}

}   // namespace

/* a copy sent and not answered yet (own.sent's copy in flight) is not confirmed */
bool OwnUpConfirmedW(const std::string& key, unsigned long long* w)
{
    if (g_upDir.empty() || g_upSentState == ownrecw::kSentUnreadable) return false;
    const std::map<std::string, ownrecw::SentRow>::const_iterator s = g_upSent.find(key);
    if (s == g_upSent.end() || s->second.w == 0) return false;
    *w = s->second.w;
    return true;
}

bool OwnUpIdleNow()
{
    return g_upDir.empty() || (g_upPending.empty() && g_upRetry.empty() && g_upResendDue == 0 && g_upFlight.inflight.empty() && g_upFlight.waiting.empty());
}

void OwnUpOnWelcome()
{
    ownrecw::FlightNewLink(&g_upFlight);   /* a new link: nothing sent on the old one is waiting any more (the re-send judges every key again) */
    g_upResendDue = 1; ++g_upWelcomes;
}

static void LoadWorldFiled();   /* T-1578 review fold (finding 1): below, with the take */
/* the outbox follows the open records store (another store, or none: its own outbox) */
void UpSyncStore()
{
    const std::string dir = OwnStoreDir();
    if (dir != g_upDir)
    {   /* another store (or none): its own outbox */
        g_upDir = dir; g_upStore = Leaf(dir);
        g_upSent.clear(); g_upPending.clear(); ownrecw::FlightNewLink(&g_upFlight); g_upSettled.clear(); g_upRetry.clear();
        g_upClash.clear(); g_upSentLog.clear();   /* T-1578 group D: another store - its own held keys and sent log */
        g_upSentState = -1; g_upUnreadableSaid = 0; g_upResendDue = 1;
        g_upWorldFiled.clear(); g_upWorldFiledState = -1;   /* T-1578 review fold (finding 1): another store - its own own.fromworld */
        if (!dir.empty()) { LoadSent(); LoadWorldFiled(); }
    }
}

void OwnUpTick()
{
    std::vector<std::string> notes;
    OwnStoreUpNotes(&notes);   /* always drained */
    UpSyncStore();
    const std::string dir = g_upDir;
    if (dir.empty()) return;
    for (size_t i = 0; i < notes.size(); ++i) if (ownrecw::IsTravelKey(notes[i])) g_upPending.insert(notes[i]);
    if (g_upSentState == ownrecw::kSentUnreadable) { g_upPending.clear(); return; }
    if (g_upHold != 0) return;   /* TEST-ONLY hold: notes pile up in g_upPending */
    if (WentBackHeld()) return;   /* the world went back: nothing goes up before the people here are checked; the notes stay pending */
    if (!OwnWorldLive() && !OwnTakeDoneFor(g_upStore, StoreNotebookLinkGen())) return;   /* T-885 piece 2: at the title nothing goes up on a link before its take has finished */
    if (!g_tkNoUpStore.empty() && g_tkNoUpStore == g_upStore) return;   /* fold round 2: its take was refused - nothing goes up until a take of it ends clean */
    if (StoreLinkWorldId().empty() || g_upStore != OwnAutoStoreWant()) return;   /* this link's world's own store only */
    const DWORD now = ::GetTickCount();
    for (std::map<std::string, DWORD>::iterator it = g_upRetry.begin(); it != g_upRetry.end();)
    {
        if ((DWORD)(now - it->second) >= 1000) { g_upPending.insert(it->first); g_upRetry.erase(it++); } else ++it;
    }
    if (g_upResendDue != 0)
    {
        g_upResendDue = 0;
        std::vector<std::string> keys; AllKeys(&keys);
        long long n = 0;
        for (size_t i = 0; i < keys.size(); ++i)
        {
            unsigned long long w = 0; unsigned int crc = 0, people = 0;
            const bool text = ownrecw::IsTextKey(keys[i]);
            if (LocalOf(keys[i], &w, 0, &crc, &people, text) != 1) continue;
            if (!ownrecw::Unconfirmed(g_upSent, keys[i], text, w, crc)) continue;
            g_upPending.insert(keys[i]); ++n;
        }
        g_upResent += n;
        DebugLog("[OWNREC] outbox " + N(n) + " re-sent at WELCOME " + N(g_upWelcomes) + " (store " + g_upStore + ", " + N((long long)keys.size()) + " keys, "
                 + N((long long)g_upSent.size()) + " confirmed before" + (g_upSentState == ownrecw::kSentNone ? std::string(", no own.sent - the first upload of this store") : std::string()) + ")");
    }
    /* review fold 3: at most ownrecw::kWindow PUTs unanswered on this link - the next goes when an OK arrives; a key whose copy is in
       flight is left to that answer (SendOne marks it waiting when its bytes moved on) */
    for (std::set<std::string>::iterator it = g_upPending.begin(); it != g_upPending.end();)
    {
        const int may = ownrecw::MaySend(g_upFlight, *it);
        if (may == ownrecw::kWindowFull) break;
        const int r = SendOne(*it);
        if (r < 0) { g_upRetry[*it] = now; g_upPending.erase(it++); continue; }
        g_upPending.erase(it++);
    }
}

/* ======================= T-885 PIECE 2 "Take" (design docs/design-ownrec.md section 3) ======================= */
static bool TakeSend(const std::vector<char>& b)
{
    if (StoreSendAdmin(ownrecw::kMsgOwnRec, b)) return true;
    ++g_tkSendFailed; return false;
}
static std::string KeyList(const std::set<std::string>& s)
{
    std::string all; size_t n = 0;
    for (std::set<std::string>::const_iterator it = s.begin(); it != s.end(); ++it) { if (++n > 12) { all += " ..."; break; } all += (all.empty() ? "" : " ") + *it; }
    return all;
}
/* the take is over (any ending). Clean (an INDEX of status ok, every key taken): own.sent becomes the world's INDEX and the outbox re-judges
   every key. Fold round 2 (fail closed, ownrecw::TakeRefuses): an INDEX of status ok with any key not taken = the LOAD IS REFUSED (store.cpp's
   load gate, the older-records words), own.sent is left as it was and nothing of the store goes up until a take of it ends clean. No INDEX
   on a live link (T-1578 group D, TakeNoIndexStep): the load is refused the same way. An answered INDEX that is not ok (unreadable,
   profile): nothing changes (the older-records check as before). The guard is told; the take is marked done for this link and store. */
static void TakeFinish()
{
    const bool ok = g_tk.idx.status == (unsigned int)ownrecw::kIdxOk;
    std::set<std::string> notTaken = g_tk.failed;
    notTaken.insert(g_tk.plan.unread.begin(), g_tk.plan.unread.end());
    const bool refused = ownrecw::TakeRefuses((int)g_tk.idx.status, notTaken.size()) || g_tkNoList;   /* T-1578 group D: no list on a live link refuses too */
    if (ok && !refused)
    {
        std::map<std::string, ownrecw::SentRow> next = g_upSent;
        const size_t changed = ownrecw::SentFromIndex(g_tk.idx.rows, &next);
        ownrecw::SentKeepRows(g_upSent, g_tk.asideHeld, &next);   /* T-1578 re-check fold (finding 1): a key not replaced keeps its row - fetched again next session, never sent over */
        g_tkSentFixed += (long long)changed;
        g_upSent.swap(next); g_upSentState = ownrecw::kSentRead; g_upUnreadableSaid = 0;
        if (!WriteSent())
        {
            ++g_upSentWriteFail;
            ErrorLog("[OWNREC] take: own.sent of store " + g_upStore + " could not be written from the world's index - it holds in memory; at the next join the index corrects it again"
                     " (sentWriteFail=" + N(g_upSentWriteFail) + ")");
        }
        g_upResendDue = 1;   /* every key judged again against the corrected own.sent (the local-newer ones go up) */
        if (!g_upClash.empty()) { DebugLog("[OWNREC] take: store " + g_tk.store + " taken clean - " + N((long long)g_upClash.size()) + " held key(s) laid from the world's copy, no longer held"); g_upClash.clear(); }   /* T-1578 group D */
        for (std::set<std::string>::const_iterator ah = g_tk.asideHeld.begin(); ah != g_tk.asideHeld.end(); ++ah)
        {   /* T-1578 review fold (finding 3): a newer local copy whose set-aside failed was not replaced - it does not go up either (the server wins); the next take judges it again */
            g_upClash.insert(*ah);
            DebugLog("[OWNREC] take: " + *ah + " - its local copy was not replaced by the world's copy at this take (its set-aside or its own.fromworld note failed); held from the upload this session, its own.sent row kept as before the take");
        }
        if (changed > 0) DebugLog("[OWNREC] take: own.sent corrected by the world's index - " + N((long long)changed) + " row(s) changed");
        if (!g_tkNoUpStore.empty() && g_tkNoUpStore == g_tk.store) { g_tkNoUpStore.clear(); DebugLog("[OWNREC] take: store " + g_tk.store + " was taken clean - its records go up again"); }
    }
    if (refused && g_tkNoList)
    {   /* T-1578 group D (decision 2091, design B): a connected game never loads this PC's copies without the world server's list */
        ++g_tkRefusedN; ++g_tkNoListRefused; g_tkNoUpStore = g_tk.store;
        ErrorLog("[OWNREC] take: LOAD REFUSED - the world server's list for store " + g_tk.store + " did not come after " + N((long long)g_tk.restarts + 1) + " ask(s) though the link is still up;"
                 " this PC's copies are not loaded without it (a local copy is only a backup for what the world server is missing). own.sent is left as it was and nothing of the store"
                 " goes up until a take of it ends clean; the player's next load takes again (refused=" + N(g_tkRefusedN) + ", noListRefused=" + N(g_tkNoListRefused) + ")");
    }
    else if (refused)
    {
        ++g_tkRefusedN; g_tkNoUpStore = g_tk.store;
        ErrorLog("[OWNREC] take: LOAD REFUSED - " + N((long long)notTaken.size()) + " key(s) the world holds a newer copy of were not taken after " + N((long long)g_tk.rounds)
                 + " round(s): " + KeyList(notTaken) + " - loading this PC's older copies would let the next save overwrite the world's newer ones. own.sent is left as it was"
                 " and nothing of store " + g_tk.store + " goes up until a take of it ends clean; the player's next load takes again (refused=" + N(g_tkRefusedN) + ")");
    }
    OwnTakeGuard(g_tk.store, !g_tk.taken.empty());
    g_tkLastMs = (long long)(DWORD)(::GetTickCount() - g_tk.startMs);
    if (ok)
    {
        DebugLog("[OWNREC] taken from the world: " + N((long long)g_tk.taken.size()) + " keys (local " + (g_tk.localHad == 0 ? std::string("none") : N((long long)g_tk.localHad) + " keys")
                 + ") - store " + g_tk.store + ", world rows " + N((long long)g_tk.idx.rows.size()) + ", same " + N((long long)g_tk.plan.same) + ", not taken " + N((long long)notTaken.size())
                 + ", local only " + N((long long)g_tk.plan.only.size()) + ", in " + N(g_tkLastMs) + " ms" + (refused ? std::string("; NOT every key taken - the load is refused")
                 : g_tk.idx.rows.empty() ? std::string("; the world holds nothing for this player - the older-records check stays as it was")
                 : std::string("; every key taken - the older-records check judges the folder as always")));
        if (!refused && !g_tk.plan.newer.empty()) DebugLog("[OWNREC] local newer: " + N((long long)g_tk.plan.newer.size()) + " keys - sent (unconfirmed writes made on the world's current copy; the world server compares and sets on each one's receipt)");
    }
    g_tk.phase = kTkDone;
    g_tkDoneValid = true; g_tkDoneRefused = refused; g_tkDoneGen = g_tk.linkGen; g_tkDoneStore = g_tk.store;
    ++g_tkFinishes;
}
static void TakeBegin(long linkGen, const std::string& want, unsigned int restarts)
{
    g_tk = TakeSt(); g_tk.token = ++g_tkToken; g_tk.linkGen = linkGen; g_tk.store = want; g_tk.startMs = g_tk.progressMs = ::GetTickCount(); g_tk.restarts = restarts;
    g_tkNoList = false; g_tkAskDropped = false;
    coop::HolderTakeBegins();
    ownrecw::IndexAsk a; a.token = g_tk.token; a.store = want;
    if (g_tkDropList)
    {   /* TEST-ONLY `ownrec droplist on`: the index ask is not sent - the take waits as for a list that does not come (T-1578 group D proving lever) */
        g_tk.phase = kTkAsked; ++g_tkTakes; g_tkAskDropped = true; ++g_tkAskDroppedN;
        DebugLog("[OWNREC] take: the load is held - TEST-ONLY droplist: the index ask for store " + want + " was DROPPED, not sent (token " + N((long long)g_tk.token) + ", askDropped=" + N(g_tkAskDroppedN) + ")");
        return;
    }
    std::vector<char> b;
    if (!ownrecw::EncodeIndexAsk(a, &b) || !TakeSend(b))
    {
        g_tk.phase = kTkNone;
        if (const int sw_qd = QuietLogDecide(&s_rlTkSendFailed, "[OWNREC] take", 0, 0)) RateLogOut(sw_qd, "[OWNREC] take: the index ask could not be sent - the load stays held and it is asked again (sendFailed=" + N(g_tkSendFailed) + ")");
        return;
    }
    g_tk.phase = kTkAsked; ++g_tkTakes;
    DebugLog("[OWNREC] take: the load is held - asking the world server what it holds for store " + want + " (token " + N((long long)g_tk.token) + ", takes=" + N(g_tkTakes)
             + (restarts != 0 ? ", restart " + N((long long)restarts) + " of " + N((long long)ownrecw::kTakeRestarts) : std::string()) + ")");
}
/* review fold (finding 4): the exchange cannot go on (nothing heard on the link for kTakeStallMs, a malformed answer, a GET that could not be
   sent) - begun again with a new exchange number at most kTakeRestarts times, then the take ends: the keys not fetched count as not taken, so
   the load is REFUSED (fold round 2, TakeFinish); no INDEX = on a live link the load is refused, on a lost link the take goes back to its start and the load gate's link rule decides (T-1578 group D, TakeNoIndexStep) */
static void TakeRestartOrRelease(const std::string& why)
{
    if (ownrecw::TakeTroubleStep(g_tk.restarts) == ownrecw::kTakeRestart)
    {
        ++g_tkRestarted;
        ErrorLog("[OWNREC] take: " + why + " - the take begins again with a new exchange number (restart " + N((long long)g_tk.restarts + 1) + " of " + N((long long)ownrecw::kTakeRestarts)
                 + ", restarted=" + N(g_tkRestarted) + ")");
        const long linkGen = g_tk.linkGen; const std::string store = g_tk.store; const unsigned int restarts = g_tk.restarts + 1;
        TakeBegin(linkGen, store, restarts);
        return;
    }
    ++g_tkReleased;
    const bool noIndex = g_tk.phase == kTkAsked || g_tk.phase == kTkNone;
    if (noIndex) { g_tk.idx = ownrecw::IndexMsg(); g_tk.idx.status = ownrecw::kIdxNoAnswer; }
    const int linkUpNow = (!StoreLinkWorldId().empty() && StoreNotebookLinkGen() == g_tk.linkGen) ? 1 : 0;
    if (noIndex && ownrecw::TakeNoIndexStep(linkUpNow) == ownrecw::kNoIndexRefuse) g_tkNoList = true;   /* T-1578 group D (design B): no list on a live link - the load is refused (TakeFinish) */
    else if (noIndex)
    {   /* the link went down: the take goes back to its start and the load gate's link rule decides - held while a dial is pending (a new take
           on the new link), refused with none, this PC's copies only when no world server can answer at all */
        ++g_tkWaitLink; g_tk.phase = kTkNone;
        ErrorLog("[OWNREC] take: " + why + " and the link is down - no list, so the load is not made from this PC's copies here; it waits for the link (the load gate decides: held while a dial is pending, refused with none) (waitLink=" + N(g_tkWaitLink) + ")");
        return;
    }
    else if (g_tk.phase == kTkFetch)
    {
        for (size_t i = 0; i < g_tk.batch.size(); ++i) if (g_tk.batchGot.count(g_tk.batch[i]) == 0 && g_tk.failed.insert(g_tk.batch[i]).second) ++g_tkFailed;
        for (size_t i = g_tk.next; i < g_tk.plan.get.size(); ++i) if (g_tk.failed.insert(g_tk.plan.get[i]).second) ++g_tkFailed;
    }
    g_tk.rounds = ownrecw::kTakeFetchRounds;   /* no further round */
    g_tk.phase = kTkWrite; g_tk.progressMs = ::GetTickCount();
    ErrorLog("[OWNREC] take: " + why + " after " + N((long long)g_tk.restarts) + " restart(s) - the take ends"
             + (noIndex ? std::string(": no list came though the link is up - the load is REFUSED, never made from this PC's copies alone")
                        : ": " + N((long long)g_tk.failed.size()) + " key(s) not fetched count as not taken (the load is refused if any)") + " (released=" + N(g_tkReleased) + ")");
}
/* the next GET, or the end of the fetch */
static void TakeAskNext()
{
    g_tk.progressMs = ::GetTickCount();
    if (g_tk.next >= g_tk.plan.get.size()) { g_tk.phase = kTkWrite; return; }
    ownrecw::GetMsg g; g.token = g_tk.token;
    g_tk.next = ownrecw::NextBatch(g_tk.plan.get, g_tk.next, g_tk.idx.rows, &g.keys);
    g_tk.batch = g.keys; g_tk.batchGot.clear();
    g_tk.phase = kTkFetch;
    std::vector<char> b;
    if (!ownrecw::EncodeGet(g, &b) || !TakeSend(b)) TakeRestartOrRelease("a GET could not be sent (sendFailed=" + N(g_tkSendFailed) + ")");
}
static void TakePlanFromIndex();   /* T-1496: below TakeOnIndex */
/* T-1496 (F2188): one key's local state into g_tk.local; a note file whose read failed goes into g_tk.busy with its class (coopbusy) */
static void TakeReadLocal(const std::string& k)
{
    ownrecw::LocalVer v; unsigned int people = 0; coopstore::FileProbe bad;
    if (ownrecw::IsTextKey(k))
    {
        const int lo = LocalOf(k, &v.w, 0, &v.crc, &people, true, 0, &bad);
        v.have = lo != 0; v.file = lo;
    }
    else
    {
        v.have = LocalOf(k, &v.w, 0, &v.crc, &people, false) == 1;
        if (v.have) { unsigned long long fw = 0; unsigned int fc = 0, fp = 0; v.file = LocalOf(k, &fw, 0, &fc, &fp, true, 0, &bad); }
    }
    if (v.have && v.file < 0) g_tk.unreadErr[k] = bad.err; else g_tk.unreadErr.erase(k);
    if (ownrecw::IsTextKey(k) && v.have && v.file < 0) g_tk.busy[k] = std::make_pair(coopbusy::BusyReadClass(bad), bad.err);
    else g_tk.busy.erase(k);
    g_tk.local[k] = v;
}
/* T-1496 (F2188): true while the take waits for a busy note file (phase kTkBusy). A note file that cannot be read refuses the load (the
   plan's kept-unreadable key, TakeRefuses) - right for one that will never read, wrong for one another program (a scanner, a cloud-sync
   program, run T3107's harness) holds for a moment. So such a file is read again each take step - once per frame, on the main thread, no
   sleep: the frame and everything else in it go on - until every one reads or coopbusy::kBusyWaitMs (10 s) of REAL time has passed since
   the first busy read. This is the one timed wait in the take, and it is justified: Windows sends no event when another program lets go of
   a file, and an outside hold runs on real time, not on game frames. At the bound (or when a wanted note file can never be read) the wait
   ends and the plan's existing refusal refuses the load, with the Windows error named. A lost link or another store ends it as any take
   (OwnTakeHold begins a new take); the load request going away forgets it (OwnTakeLoadGone). */
/* T-1496: a 64-bit real-time millisecond clock from GetTickCount (GetTickCount64 is not declared for this build's Windows target);
   MAIN THREAD only (the take runs there), so the wrap carry needs no lock. */
static unsigned long long TakeNowMs()
{
    static DWORD s_last = 0; static unsigned long long s_high = 0;
    const DWORD t = ::GetTickCount();
    if (t < s_last) s_high += 0x100000000ULL;
    s_last = t;
    return s_high + t;
}
static bool TakeBusyHolds()
{
    unsigned int again = 0, never = 0;
    for (std::map<std::string, std::pair<int, unsigned long> >::const_iterator it = g_tk.busy.begin(); it != g_tk.busy.end(); ++it)
    {
        if (it->second.first == coopbusy::kReadAgain) ++again;
        else if (it->second.first == coopbusy::kReadNever) ++never;
    }
    const unsigned long long now = TakeNowMs();
    const bool waiting = g_tk.phase == kTkBusy;
    if (!waiting && again != 0) g_tk.busyFromMs = now;
    const int step = coopbusy::BusyWaitDecide(again, never, g_tk.busyFromMs, now);
    if (step == coopbusy::kBusyWait)
    {
        if (!waiting)
        {
            for (std::map<std::string, std::pair<int, unsigned long> >::const_iterator it = g_tk.busy.begin(); it != g_tk.busy.end(); ++it)
            {
                if (it->second.first != coopbusy::kReadAgain) continue;
                ++g_tkBusyWaits;
                ErrorLog("[OWNREC] take: " + it->first + " is busy (held by another program, Windows error " + N((long long)it->second.second) + ") - waiting up to "
                         + N((long long)(coopbusy::kBusyWaitMs / 1000ULL)) + " s; the load stays held and the file is read again each frame (busyWaits=" + N(g_tkBusyWaits) + ")");
            }
            g_tk.phase = kTkBusy;
        }
        return true;
    }
    if (waiting && coopbusy::BusyRefuses(step))
    {
        for (std::map<std::string, std::pair<int, unsigned long> >::const_iterator it = g_tk.busy.begin(); it != g_tk.busy.end(); ++it)
        {
            if (it->second.first != coopbusy::kReadAgain) continue;
            ++g_tkBusyRefused;
            ErrorLog("[OWNREC] take: " + it->first + (step == coopbusy::kBusyRefuseLate ? " still busy after " + N((long long)(coopbusy::kBusyWaitMs / 1000ULL)) + " s"
                     : " still busy after " + U(now - g_tk.busyFromMs) + " ms, and another note file can never be read") + " - this load is refused (Windows error "
                     + N((long long)it->second.second) + ", busyRefused=" + N(g_tkBusyRefused) + ")");
        }
    }
    return false;
}
/* T-1496: OwnTakeHold, phase kTkBusy, each frame: only the busy note files are read again; then the wait goes on or ends (TakeBusyHolds) */
static void TakeBusyStep()
{
    const long long unreadBefore = g_upLocalUnread;
    std::vector<std::string> ks;
    for (std::map<std::string, std::pair<int, unsigned long> >::const_iterator it = g_tk.busy.begin(); it != g_tk.busy.end(); ++it)
        if (it->second.first == coopbusy::kReadAgain) ks.push_back(it->first);
    const unsigned long long now = TakeNowMs();
    for (size_t i = 0; i < ks.size(); ++i)
    {
        TakeReadLocal(ks[i]);
        if (g_tk.busy.count(ks[i]) != 0) continue;
        ++g_tkBusyReadAfter;
        DebugLog("[OWNREC] take: " + ks[i] + " read after " + U(now - g_tk.busyFromMs) + " ms - the take goes on (busyReadAfter=" + N(g_tkBusyReadAfter) + ")");
    }
    g_upLocalUnread = unreadBefore;   /* a file counted unreadable at the INDEX is not counted again at every frame's re-read */
    if (TakeBusyHolds()) return;
    TakePlanFromIndex();
}
static void TakeOnIndex(const ownrecw::IndexMsg& m)
{
    if (g_tk.phase != kTkAsked || m.token != g_tk.token) { ++g_tkStale; return; }
    g_tk.idx = m; g_tk.progressMs = ::GetTickCount();
    if (m.status != (unsigned int)ownrecw::kIdxProfile) coop::HolderRowsAtIndex(m.holders, m.holderTop);   /* the person holder table comes with every answer to a known player, whatever became of his records */
    if (m.status != (unsigned int)ownrecw::kIdxOk)
    {
        ++g_tkStatusBad;
        ErrorLog("[OWNREC] take: the world server offers nothing for store " + g_tk.store + " (" + ownrecw::IdxStatusName((int)m.status) + ") - this game's own copies are used and the"
                 " older-records check stays as it was (statusNotOk=" + N(g_tkStatusBad) + ")");
        g_tk.phase = kTkWrite;
        return;
    }
    g_tkRows += (long long)m.rows.size();
    /* every key either side holds. Review fold (finding 1): an indexed record is judged by the store's committed index entry (W, CRC); its file
       is read only to tell whether it is still that copy (ownrecw::TakeDecide). A text file is its own local state. */
    std::vector<std::string> keys; AllKeys(&keys);
    for (std::map<std::string, ownrecw::Held>::const_iterator it = m.rows.begin(); it != m.rows.end(); ++it) keys.push_back(it->first);
    g_tk.local.clear(); g_tk.busy.clear(); g_tk.unreadErr.clear(); g_tk.busyFromMs = 0;
    for (size_t i = 0; i < keys.size(); ++i) if (g_tk.local.count(keys[i]) == 0) TakeReadLocal(keys[i]);
    /* T-1496 (F2188): a note file another program holds for a moment is waited for (bounded) BEFORE the plan below can refuse the load for it;
       OwnTakeHold steps the wait each frame (TakeBusyStep) and plans when it ends */
    if (TakeBusyHolds()) return;
    TakePlanFromIndex();
}
/* T-1496: the plan from the INDEX (g_tk.idx) and every key's local state (g_tk.local) - at the INDEX, or when a busy note file's wait ends */
static void TakePlanFromIndex()
{
    const ownrecw::IndexMsg& m = g_tk.idx;
    std::map<std::string, ownrecw::LocalVer>& local = g_tk.local;
    std::vector<std::string> unreadNow;
    g_tk.localHad = 0;
    for (std::map<std::string, ownrecw::LocalVer>::const_iterator it = local.begin(); it != local.end(); ++it)
    {
        if (it->second.have && it->second.file < 0) unreadNow.push_back(it->first);
        if (it->second.have) ++g_tk.localHad;
    }
    const std::map<std::string, ownrecw::SentRow> none;
    const std::map<std::string, ownrecw::SentRow>& sentBefore = g_upSentState == ownrecw::kSentRead ? g_upSent : none;
    ownrecw::PlanTake(local, m.rows, sentBefore, &g_tk.plan);
    g_tkSame += (long long)g_tk.plan.same; g_tkNewer += (long long)g_tk.plan.newer.size(); g_tkOnly += (long long)g_tk.plan.only.size(); g_tkUnread += (long long)g_tk.plan.unread.size();
    for (size_t i = 0; i < unreadNow.size(); ++i)
    {
        const std::string& k = unreadNow[i];
        std::map<std::string, ownrecw::Held>::const_iterator sv = m.rows.find(k);
        std::map<std::string, ownrecw::SentRow>::const_iterator sr = sentBefore.find(k);
        const int t = ownrecw::TakeDecide(local[k], sv != m.rows.end() ? sv->second : ownrecw::Held(), ownrecw::IsTextKey(k), sr != sentBefore.end() ? &sr->second : 0);
        std::map<std::string, unsigned long>::const_iterator ue = g_tk.unreadErr.find(k);
        ErrorLog("[OWNREC] take: " + k + " - its file could not be read just now (held by another program? Windows error " + N((long long)(ue != g_tk.unreadErr.end() ? ue->second : 0ul))
                 + ") - " + (ownrecw::IsTextKey(k)
                 ? std::string("its local state cannot be settled, so this load is refused; the next load judges it again")
                 : "judged from its committed index entry W=" + U(local[k].w) + ": " + ownrecw::TakeName(t)));
    }
    OwnTakeRaise(ownrecw::CounterAfterTake(OwnSeqNow(), m.rows));   /* step 5: every later record numbered above the world's highest W */
    DebugLog("[OWNREC] take: the world holds " + N((long long)m.rows.size()) + " keys for store " + g_tk.store + " (highest W " + U(ownrecw::MaxW(m.rows)) + "); here " + N((long long)g_tk.localHad)
             + " - fetching " + N((long long)g_tk.plan.get.size()) + ", same " + N((long long)g_tk.plan.same) + ", local newer " + N((long long)g_tk.plan.newer.size()) + ", local only " + N((long long)g_tk.plan.only.size())
             + ", kept unreadable " + N((long long)g_tk.plan.unread.size()));
    for (size_t i = 0; i < g_tk.plan.get.size() && i < 40; ++i)
    {
        const std::string& k = g_tk.plan.get[i];
        const ownrecw::LocalVer& v = local[k]; const ownrecw::Held& h = g_tk.idx.rows[k];
        DebugLog("[OWNREC] take: fetch " + k + " world W=" + U(h.w) + " R=" + U(h.r) + " crc=" + H8(h.crc) + " here " + (v.have ? "W=" + U(v.w) + " crc=" + H8(v.crc) + (v.file == 0 ? std::string(" (its file is not that copy)") : std::string()) : std::string("none")));
    }
    g_tk.next = 0;
    TakeAskNext();
}
/* T-1578 review fold (finding 1), MAIN THREAD: own.fromworld read with the outbox (UpSyncStore) and rewritten whole (temp, flushed, renamed)
   each time the take or a fetch files a world copy of an indexed key - (B) is refused for a copy this folder got from the world */
static void LoadWorldFiled()
{
    const coopstore::FileProbe p = coopstore::ProbeFile(g_upDir + "\\" + ownrecw::kWorldFiledFile);
    g_upWorldFiledState = ownrecw::WorldFiledParse(p.kind, p.kind == coopstore::kFileReadable ? std::string(p.bytes.begin(), p.bytes.end()) : std::string(), &g_upWorldFiled);
    U8FindData fd;   /* second re-check fold: a renamed-aside unreadable file is still here - B stays refused */
    HANDLE fh = U8FindFirstFile((g_upDir + "\\" + ownrecw::kWorldFiledFile + ".bad-*").c_str(), &fd);
    g_upWorldFiledBad = fh != INVALID_HANDLE_VALUE;
    if (fh != INVALID_HANDLE_VALUE) ::FindClose(fh);
    if (g_upWorldFiledState == ownrecw::kSentUnreadable)
        ErrorLog("[OWNREC] " + std::string(ownrecw::kWorldFiledFile) + " of store " + g_upStore + " exists but cannot be read - no newer local copy is kept over a world copy this session (it is set aside instead)");
}
/* true = the note is on disk (a text key needs none). Re-check fold (finding 2): a file that could not be read is read again first (a
   lock at the session's start). Second re-check fold: one still unreadable is renamed aside (own.fromworld.bad-<unix>[-k], never over an
   earlier one), and a fresh own.fromworld is begun from this session's notes - the world's copy is filed, and B stays refused while the
   renamed file is in the folder (g_upWorldFiledBad); when even the rename fails (the file held by another program), false - the caller
   does not file the world's copy and the next load fetches it again. Re-check fold (finding 3): the rewrite keeps only the keys the
   records folder holds, and this key. */
static bool NoteWorldFiled(const std::string& key, unsigned long long w, unsigned int crc)
{
    if (ownrecw::IsTextKey(key)) return true;
    if (g_upDir.empty()) return false;
    if (g_upWorldFiledState != ownrecw::kSentRead && g_upWorldFiledState != ownrecw::kSentNone)
    {
        const ownrecw::WorldFiled mem = g_upWorldFiled;
        LoadWorldFiled();
        if (g_upWorldFiledState != ownrecw::kSentRead && g_upWorldFiledState != ownrecw::kSentNone)
        {
            const std::string bad = g_upDir + "\\" + ownrecw::kWorldFiledFile;
            const long long now = (long long)std::time(0);
            std::string aside;
            for (unsigned int k = 0; k < 100 && aside.empty(); ++k)
            {
                const std::string to = g_upDir + "\\" + ownrecw::WorldFiledBadName(now, k);
                if (U8MoveFileEx(bad.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) aside = to;   /* no REPLACE_EXISTING: never over an earlier one */
                else if (::GetLastError() != ERROR_ALREADY_EXISTS && ::GetLastError() != ERROR_FILE_EXISTS) break;
            }
            g_upWorldFiled = mem;
            if (aside.empty()) { ++g_upWorldFiledFail; return false; }
            ++g_upWorldFiledRenamed; g_upWorldFiledBad = true; g_upWorldFiledState = ownrecw::kSentNone;
            ErrorLog("[OWNREC] " + std::string(ownrecw::kWorldFiledFile) + " of store " + g_upStore + " stayed unreadable - renamed aside as " + aside + " and begun afresh; no newer local copy"
                     " is kept over a world copy while it is there (worldFiledRenamed=" + N(g_upWorldFiledRenamed) + ")");
        }
        for (ownrecw::WorldFiled::const_iterator it = mem.begin(); it != mem.end(); ++it)
            for (size_t i = 0; i < it->second.size(); ++i) ownrecw::WorldFiledNote(&g_upWorldFiled, it->first, it->second[i].first, it->second[i].second);
    }
    ownrecw::WorldFiledNote(&g_upWorldFiled, key, w, crc);
    {
        std::vector<std::string> held; OwnStoreKeys(&held);
        std::set<std::string> live(held.begin(), held.end()); live.insert(key);
        ownrecw::WorldFiledKeepOnly(&g_upWorldFiled, live);
    }
    const std::string path = g_upDir + "\\" + ownrecw::kWorldFiledFile, tmp = path + "." + N((long long)::GetCurrentProcessId()) + ".tmp";
    const std::string body = ownrecw::WorldFiledText(g_upWorldFiled);
    HANDLE h = U8CreateFile(tmp.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    BOOL ok = h != INVALID_HANDLE_VALUE;
    if (ok) { DWORD wrote = 0; ok = body.empty() ? TRUE : ::WriteFile(h, body.data(), (DWORD)body.size(), &wrote, 0); if (ok && wrote != (DWORD)body.size()) ok = FALSE; if (ok) ok = ::FlushFileBuffers(h); ::CloseHandle(h); }
    if (ok && U8MoveFileEx(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { g_upWorldFiledState = ownrecw::kSentRead; return true; }
    U8DeleteFile(tmp.c_str());
    ++g_upWorldFiledFail;
    return false;
}
/* T-1578 (C), MAIN THREAD: the local copy of key (its committed copy, read whole as LocalOf reads it) copied into the holding folder
   <records folder>\recover\own\<key>.<unix>[-k].rec (a text file: .text) before the world's copy replaces it. The folder is reached by its
   extended-length path (ownrecw::LongPathOf), so a long path does not fail it. Each file is created only when absent (CREATE_NEW) - an
   earlier one is never written over; the next free name is tried (ownrecw::RecoverOwnName). done (the take's): a key set aside once in
   this take is not set aside again (a re-asked key) - true at once. After a set-aside, that key's set-asides beyond the newest
   ownrecw::kRecoverOwnKeep are removed (only names RecoverOwnName makes for that key). true = the local copy is held in the folder;
   false = it is not - the caller then does NOT replace it. Logged (capped), counted; no player-visible text. */
/* re-check fold (finding 3): the path made full and normal by Windows (GetFullPathNameW: '.' and '..' resolved, '/' made '\\'); as given when that fails */
static std::string FullPathOf(const std::string& p)
{
    const DWORD need = U8GetFullPathName(p.c_str(), 0, 0, 0);
    if (need == 0) return p;
    std::vector<char> buf((size_t)need + 1, 0);
    const DWORD n = U8GetFullPathName(p.c_str(), (DWORD)buf.size(), &buf[0], 0);
    return (n == 0 || n >= (DWORD)buf.size()) ? p : std::string(&buf[0], n);
}
static bool OwnRecoverSetAside(const std::string& key, bool text, unsigned long long srvW, const char* where, std::set<std::string>* done)
{
    if (done != 0 && done->count(key) != 0) return true;
    unsigned long long w = 0; unsigned int crc = 0, people = 0; std::vector<char> bytes;
    const int lo = g_upDir.empty() ? 0 : LocalOf(key, &w, &bytes, &crc, &people, true);
    const bool say = ownrecw::LogThis(++g_tkOwnLines, 40);
    if (lo != 1 || bytes.empty())
    {
        ++g_tkSetAsideFail;
        if (say) ErrorLog("[OWNREC] " + std::string(where) + ": " + key + " - the local copy could NOT be read to be set aside (local read " + N((long long)lo)
                          + ") - it is NOT replaced by the world's copy W=" + U(srvW) + " at this " + where + " (setAsideFail=" + N(g_tkSetAsideFail) + ")");
        return false;
    }
    const std::string rec = ownrecw::LongPathOf(FullPathOf(g_upDir + "\\recover")), dir = rec + "\\own";   /* re-check fold (finding 3): normalised ('..' resolved) before the prefix */
    U8CreateDirectory(rec.c_str(), 0); U8CreateDirectory(dir.c_str(), 0);
    const long long now = (long long)std::time(0);
    std::string path;
    for (unsigned int k = 0; k < ownrecw::kRecoverOwnTries && path.empty(); ++k)
    {
        const std::string tryPath = dir + "\\" + ownrecw::RecoverOwnName(key, text, now, k);
        HANDLE h = U8CreateFile(tryPath.c_str(), GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, 0);   /* never over an earlier one */
        if (h == INVALID_HANDLE_VALUE) { if (::GetLastError() == ERROR_FILE_EXISTS) continue; break; }
        DWORD wrote = 0;
        BOOL ok = ::WriteFile(h, &bytes[0], (DWORD)bytes.size(), &wrote, 0);
        if (ok && wrote != (DWORD)bytes.size()) ok = FALSE;
        if (ok) ok = ::FlushFileBuffers(h);
        ::CloseHandle(h);
        if (!ok) { U8DeleteFile(tryPath.c_str()); break; }   /* the file this call made, cut short */
        path = tryPath;
    }
    if (path.empty())
    {
        ++g_tkSetAsideFail;
        if (say) ErrorLog("[OWNREC] " + std::string(where) + ": " + key + " - the local copy W=" + U(w) + " could NOT be set aside in " + dir + " - it is NOT replaced by the world's copy W="
                          + U(srvW) + " at this " + where + " (setAsideFail=" + N(g_tkSetAsideFail) + ")");
        return false;
    }
    ++g_tkSetAside;
    if (done != 0) done->insert(key);
    std::vector<std::string> names;
    U8FindData fd;
    HANDLE fh = U8FindFirstFile((dir + "\\*").c_str(), &fd);
    if (fh != INVALID_HANDLE_VALUE)
    {
        do { if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) names.push_back(std::string(fd.cFileName)); } while (U8FindNextFile(fh, &fd));
        ::FindClose(fh);
    }
    const std::vector<std::string> old = ownrecw::RecoverOwnPrune(names, key, ownrecw::kRecoverOwnKeep);
    long long pruned = 0;
    for (size_t i = 0; i < old.size(); ++i) if (U8DeleteFile((dir + "\\" + old[i]).c_str())) { ++pruned; ++g_tkSetAsidePruned; }
    if (say) DebugLog("[OWNREC] " + std::string(where) + ": " + key + " - the local copy " + (text ? "crc=" + H8(crc) : "W=" + U(w)) + " (" + N((long long)bytes.size())
                      + " bytes) was set aside whole in " + path + " before the world's copy W=" + U(srvW) + " replaces it (setAside=" + N(g_tkSetAside)
                      + (pruned != 0 ? ", " + N(pruned) + " older set-aside(s) of this key removed - the newest " + N((long long)ownrecw::kRecoverOwnKeep) + " are kept" : std::string()) + ")");
    return true;
}
/* T-1578 (owner 2091 / 2078: the server always wins; a local copy is a backup for what the server is MISSING), MAIN THREAD, at a fetched
   key's REC before the world's copy is filed (ownrecw::TakeRecRoad): (B) an indexed key whose local copy is newer and whose world copy is,
   byte for byte, this folder's <key>.rec.prev (the copy the records writer rotated aside under the newer one) AND not a copy this folder
   filed from the world (own.fromworld - review fold, finding 1: a fetched copy of another game's write under a later local write is not
   this folder's own) - the world holds this folder's own earlier write, so the newer local copy is this player's own later progress the
   world never got (a 0.4.6 folder with no or an unreadable own.sent, or whose last session lost the world's 'stored' answer): KEPT, not
   filed over, counted with the local-newer keys - the clean take's own.sent from the index then sends it on the world's receipt; true.
   (C) any other newer local copy, or a text file with other bytes, is set aside whole (OwnRecoverSetAside, once per key per take); when
   that fails the local copy is NOT replaced at this take and is held from the upload this session (g_tk.asideHeld -> g_upClash at the
   take's end); true. Otherwise the world's copy is filed as before (an indexed one noted in own.fromworld); false. */
static bool TakeOwnCopyKept(const ownrecw::RecMsg& m, const ownrecw::Held& named)
{
    const bool text = ownrecw::IsTextKey(m.key);
    std::map<std::string, ownrecw::LocalVer>::const_iterator lv = g_tk.local.find(m.key);
    const ownrecw::LocalVer local = lv != g_tk.local.end() ? lv->second : ownrecw::LocalVer();
    bool ownPrev = false;
    if (!text && ownrecw::LocalNewerThan(local, named) && !g_upDir.empty())
    {
        const coopstore::FileProbe pv = coopstore::ProbeFile(g_upDir + "\\" + coopown::PrevFile(m.key));
        ownPrev = ownrecw::ServerCopyIsOwnPrev(local, named, m.bytes, pv.kind == coopstore::kFileReadable, pv.bytes,
                                               ownrecw::WorldFiledGuard(g_upWorldFiledBad, g_upWorldFiledState, g_upWorldFiled, m.key, named.w, named.crc));
    }
    const int road = ownrecw::TakeRecRoad(text, local, named, ownPrev);
    if (road == ownrecw::kRecKeepLocal)
    {
        ++g_tkOwnPrevKept; ++g_tkNewer; g_tk.plan.newer.push_back(m.key);
        if (ownrecw::LogThis(++g_tkOwnLines, 40))
            DebugLog("[OWNREC] take: " + m.key + " - the world's copy W=" + U(named.w) + " is this folder's previous copy byte for byte; the local copy W=" + U(local.w)
                     + " is this player's own later write the world never got - kept, not filed over, and sent on the world's receipt (ownPrevKept=" + N(g_tkOwnPrevKept) + ")");
        return true;
    }
    if (road == ownrecw::kRecSetAside && !OwnRecoverSetAside(m.key, text, named.w, "take", &g_tk.asideDone))
    {
        g_tk.asideHeld.insert(m.key); ++g_tkAsideHeldN;
        return true;
    }
    if (!NoteWorldFiled(m.key, named.w, named.crc))
    {   /* re-check fold (finding 2): a world copy filed with no note on disk could later pass as this folder's own previous copy - not filed */
        g_tk.asideHeld.insert(m.key); ++g_tkAsideHeldN;
        if (ownrecw::LogThis(++g_tkOwnLines, 40))
            ErrorLog("[OWNREC] take: " + m.key + " - " + std::string(ownrecw::kWorldFiledFile) + " could not be read or written, so the world's copy W=" + U(named.w)
                     + " is NOT filed at this take (the local copy stays, held from the upload; the next load fetches it again) (worldFiledFail=" + N(g_upWorldFiledFail) + ")");
        return true;
    }
    return false;
}
static void TakeOnRec(const ownrecw::RecMsg& m)
{
    const OwnFilingWorldCopy filing;
    if (g_tk.phase != kTkFetch || m.token != g_tk.token) { ++g_tkStale; return; }
    bool inBatch = false;
    for (size_t i = 0; i < g_tk.batch.size(); ++i) if (g_tk.batch[i] == m.key) { inBatch = true; break; }
    if (!inBatch || !g_tk.batchGot.insert(m.key).second) { ++g_tkStale; return; }
    g_tk.progressMs = ::GetTickCount();
    const ownrecw::Held& named = g_tk.idx.rows[m.key];
    const int why = ownrecw::RecAccept(named, m);
    if (why != ownrecw::kRecTake)
    {
        g_tk.failed.insert(m.key); ++g_tkFailed;
        ErrorLog("[OWNREC] take: " + m.key + " W=" + U(named.w) + " NOT taken (" + ownrecw::RecWhyName(why) + ") - asked again, up to " + N((long long)ownrecw::kTakeFetchRounds) + " rounds (failed=" + N(g_tkFailed) + ")");
        return;
    }
    if (TakeOwnCopyKept(m, named)) return;   /* T-1578 (B): this folder's own later write, kept and sent; (C): any other newer local copy set aside first */
    if (ownrecw::IsTextKey(m.key))
    {
        if (!OwnTextReplace(m.key, std::string(m.bytes.begin(), m.bytes.end())))
        {
            g_tk.failed.insert(m.key); ++g_tkFailed;
            ErrorLog("[OWNREC] take: " + m.key + " could not be written into the records folder - asked again, up to " + N((long long)ownrecw::kTakeFetchRounds) + " rounds (failed=" + N(g_tkFailed) + ")");
            return;
        }
    }
    else OwnStoreEnqueue(m.key, m.bytes, named.crc, named.w, (long long)named.at, (int)named.people);   /* step 4: a committed record with the world's W and its own write time (review fold, finding 5: the overlay's save-time rule compares the real write time), by the records writer thread */
    g_tk.taken.push_back(m.key); ++g_tkGot;
}
/* T-1578 group D review BLOCK 1: the world's copy after a staleBase answer from another game's write (a GET outside a take), filed in the
   records folder whatever the running game wrote since (the server wins). own.sent is NOT moved: the key stays held (g_upClash) and the
   next load's take, seeing the world moved on, lays the world's copy even if the running game writes the key again before then. */
static void FetchOnRec(const ownrecw::RecMsg& m)
{
    const OwnFilingWorldCopy filing;
    std::map<unsigned int, UpFetch>::iterator f = g_upFetch.find(m.token);
    if (f == g_upFetch.end() || f->second.key != m.key) { ++g_tkStale; return; }
    const UpFetch want = f->second; g_upFetch.erase(f);
    const bool ok = m.found && coopstore::Crc32(m.bytes.empty() ? "" : &m.bytes[0], m.bytes.size()) == m.h.crc && ownrecw::ContentReadable(m.key, m.bytes.empty() ? "" : &m.bytes[0], m.bytes.size());
    if (!ok) { ++g_upFetchFailed; ErrorLog("[OWNREC] fetch " + m.key + ": the world's copy did not come whole - not filed; the next load takes it (fetchFailed=" + N(g_upFetchFailed) + ")"); return; }
    unsigned long long w = 0; unsigned int crc = 0, people = 0;
    if (LocalOf(m.key, &w, 0, &crc, &people, false) == 1 && (w != want.w || crc != want.crc)) ++g_upFetchSkipped;   /* fetchSkipped now counts a local edit made since the refusal - filed over all the same */
    {   /* T-1578 (C): the local copy this game wrote and the world refused (or a later edit of it) holds other bytes than the world's copy -
           set aside whole before the world's copy replaces it */
        const bool text = ownrecw::IsTextKey(m.key);
        unsigned long long lw = 0; unsigned int lc = 0, lp = 0;
        if (LocalOf(m.key, &lw, 0, &lc, &lp, text) == 1 && lc != m.h.crc && !OwnRecoverSetAside(m.key, text, m.h.w, "fetch", 0))
            return;   /* review fold (finding 3): not set aside - not replaced; the key stays held (g_upClash) and the next load's take judges it */
    }
    if (!NoteWorldFiled(m.key, m.h.w, m.h.crc))   /* review fold (finding 1): a world copy filed here is never this folder's own previous copy */
    {   /* re-check fold (finding 2): its note is not on disk - not filed; the key stays held (g_upClash) and the next load's take fetches it again */
        if (const int sw_qd = QuietLogDecide(&s_rlFetchNoNote, "[OWNREC] fetch", 0, 0))
            RateLogOut(sw_qd, "[OWNREC] fetch " + m.key + ": " + std::string(ownrecw::kWorldFiledFile) + " could not be read, renamed or written, so the world's copy W=" + U(m.h.w)
                       + " is NOT filed; the key stays held and the next load fetches it again (worldFiledFail=" + N(g_upWorldFiledFail) + ")");
        return;
    }
    OwnStoreEnqueue(m.key, m.bytes, m.h.crc, m.h.w, (long long)m.h.at, (int)m.h.people);
    ++g_upFetched;
    DebugLog("[OWNREC] fetch " + m.key + ": the world's copy W=" + U(m.h.w) + " R=" + U(m.h.r) + " filed in the records folder - laid at the next load; the key stays held until then (fetched=" + N(g_upFetched) + ")");
}
static void TakeOnEnd(const ownrecw::EndMsg& m)
{
    if (g_tk.phase != kTkFetch || m.token != g_tk.token) { ++g_tkStale; return; }
    if (m.status != (unsigned int)ownrecw::kEndOk)
        ErrorLog("[OWNREC] take: the world server ended a GET with status " + std::string(ownrecw::EndStatusName((int)m.status)) + " - its keys count as not fetched this round");
    for (size_t i = 0; i < g_tk.batch.size(); ++i)
    {
        if (g_tk.batchGot.count(g_tk.batch[i]) != 0) continue;
        g_tk.failed.insert(g_tk.batch[i]); ++g_tkFailed;
        ErrorLog("[OWNREC] take: " + g_tk.batch[i] + " - the world server's answer ended without it - asked again, up to " + N((long long)ownrecw::kTakeFetchRounds) + " rounds (failed=" + N(g_tkFailed) + ")");
    }
    TakeAskNext();
}
void OwnTakeOnAnswer(unsigned int kind, const std::vector<char>& payload)
{
    const char* p = payload.empty() ? 0 : &payload[0];
    if (kind == (unsigned int)ownrecw::kIndex) { ownrecw::IndexMsg m; if (ownrecw::DecodeIndex(p, payload.size(), &m)) { TakeOnIndex(m); return; } }
    else if (kind == (unsigned int)ownrecw::kRec) { ownrecw::RecMsg m; if (ownrecw::DecodeRec(p, payload.size(), &m)) { if (ownrecw::IsFetchToken(m.token)) FetchOnRec(m); else TakeOnRec(m); return; } }
    else { ownrecw::EndMsg m; if (ownrecw::DecodeEnd(p, payload.size(), &m)) { if (ownrecw::IsFetchToken(m.token)) { if (m.found == 0) g_upFetch.erase(m.token); return; } TakeOnEnd(m); return; } }   /* T-1578 group D: a fetch's END (a fetch found nothing: forgotten) */
    ++g_tkMalformed;
    ErrorLog("[OWNREC] take: a malformed answer (kind " + N((long long)kind) + ", " + N((long long)payload.size()) + " bytes) - ignored (malformed=" + N(g_tkMalformed) + ")");
    if (g_tk.phase == kTkAsked || g_tk.phase == kTkFetch) TakeRestartOrRelease("a malformed answer from the world server");   /* review fold (finding 4): bounded */
}
bool OwnTakeDoneFor(const std::string& store, long linkGen)
{
    return g_tkDoneValid && g_tkDoneGen == linkGen && !store.empty() && g_tkDoneStore == store;
}
/* T-1575 F2440 review fold (store.cpp OwnUkIndexLoad): the last take ended without the world server's index (ownrecw::TakeUnfinished) -
   *store its store */
bool OwnTakeUnfinished(std::string* store)
{
    store->clear();
    if (!g_tkDoneValid || g_tk.phase != kTkDone) return false;
    *store = g_tkDoneStore;
    return ownrecw::TakeUnfinished((int)g_tk.idx.status);
}
/* fold round 2: the take on this link for this store ended refused - the load gate refuses the load (store.cpp WorldKeyLoadVerdict) */
bool OwnTakeRefusedFor(const std::string& store, long linkGen)
{
    return g_tkDoneRefused && OwnTakeDoneFor(store, linkGen);
}
/* T-1578 (owner 2078), MAIN THREAD (store.cpp OwnOverlayPrepare): the take of this store on this link ended with the world server's index
   read and not refused - the load that follows knows its own records (the fallen list's load rule may act on them) */
long long OwnTakeFinishes() { return g_tkFinishes; }   /* T-1578 review fold 6 */
/* T-1578 (a fallen row with no write number), MAIN THREAD (store.cpp's overlay prepare): the clean take's index row for key - its write
   number and its stored write time (ownrecw::Held::at, the record's own write time; 0 = none held) */
bool OwnTakeServerRow(const std::string& store, long linkGen, const std::string& key, unsigned long long* w, unsigned long long* at)
{
    *w = 0; *at = 0;
    if (!OwnTakeCleanFor(store, linkGen)) return false;
    std::map<std::string, ownrecw::Held>::const_iterator it = g_tk.idx.rows.find(key);
    if (it == g_tk.idx.rows.end() || !it->second.have) return false;
    *w = it->second.w; *at = it->second.at;
    return true;
}
int OwnTakeSquadRows(const std::string& store, long linkGen)
{
    if (!OwnTakeCleanFor(store, linkGen)) return -1;
    int n = 0;
    for (std::map<std::string, ownrecw::Held>::const_iterator it = g_tk.idx.rows.begin(); it != g_tk.idx.rows.end(); ++it)
        if (it->second.have && coopown::IsSquadKey(it->first)) ++n;
    return n;
}
long long OwnTakeGotCount() { return (long long)g_tk.taken.size(); }
bool OwnTakeCleanFor(const std::string& store, long linkGen)
{
    return OwnTakeDoneFor(store, linkGen) && !g_tkDoneRefused && g_tk.phase == kTkDone && g_tk.store == store && g_tk.idx.status == (unsigned int)ownrecw::kIdxOk;
}
/* F2578 fold (a): the clean take's index holds at least one row - the world server has copies of this player's records to win */
bool OwnTakeCleanWithRows(const std::string& store, long linkGen)
{
    return OwnTakeCleanFor(store, linkGen) && !g_tk.idx.rows.empty();
}
/* F2578 fold (b), MAIN THREAD: a record held at a load (the world server's copy wins) - the world's copy is asked for once now and filed in
   the records folder (FetchOnRec), so it is on disk for the next load; the key is held from the upload too (g_upClash). 1 = asked. */
long long g_upServerWinsFetch = 0, g_upServerWinsFetchFailed = 0;
int OwnServerWinsFetch(const std::string& key)
{
    if (key.empty() || ownrecw::IsTextKey(key)) return 0;
    g_upClash.insert(key); g_upPending.erase(key);
    std::map<std::string, ownrecw::Held>::const_iterator it = g_tk.idx.rows.find(key);
    ownrecw::GetMsg g; g.token = ownrecw::kFetchTokenBit | (++g_upFetchSeq & 0x7FFFFFFFu); g.keys.push_back(key);
    std::vector<char> b;
    if (g_upFetch.size() < 256 && ownrecw::EncodeGet(g, &b) && TakeSend(b))
    {
        UpFetch& f = g_upFetch[g.token]; f.key = key; f.w = it != g_tk.idx.rows.end() ? it->second.w : 0; f.crc = it != g_tk.idx.rows.end() ? it->second.crc : 0u;
        ++g_upFetchSent; ++g_upServerWinsFetch;
        DebugLog("[OWNREC] fetch " + key + ": held at this load (the world server's copy wins) - the world's copy is asked for now and filed for the next load (serverWinsFetch=" + N(g_upServerWinsFetch) + ")");
        return 1;
    }
    ++g_upFetchFailed; ++g_upServerWinsFetchFailed;
    ErrorLog("[OWNREC] fetch " + key + ": held at this load - the world's copy could not be asked for now; the next load takes it (serverWinsFetchFailed=" + N(g_upServerWinsFetchFailed) + ")");
    return 0;
}
/* fold round 2: the load request went away (refused or not) - a refused take is forgotten, so the next load takes again */
void OwnTakeLoadGone()
{
    if (g_tk.phase == kTkBusy)
    {   /* T-1496: a busy note file's wait whose load went away is forgotten - the next load takes again from its own INDEX (its own 10 s) */
        g_tk.phase = kTkNone;
        DebugLog("[OWNREC] take: the load's request went away while a note file was busy - the wait is dropped; the next load takes again (store " + g_tk.store + ")");
    }
    if (!g_tkDoneValid || !g_tkDoneRefused) return;
    g_tkDoneValid = false; g_tkDoneRefused = false;
    DebugLog("[OWNREC] take: the refused load's request is gone - the next load takes again (store " + g_tkDoneStore + ")");
}
/* fold round 2: PumpLink, a message arrived on the world server's link - progress for the take's stall timer */
void OwnTakeHeard()
{
    g_tkHeardMs = ::GetTickCount(); g_tkHeard = true;
}
int OwnTakeHold(long linkGen)
{
    std::string want;
    const int ready = OwnTakeStoreReady(&want);
    if (ready == 0) return 0;   /* nothing to take: records off, no profile folder, or a test's store */
    if (OwnTakeDoneFor(want, linkGen)) return 0;
    if (ready < 0)
    {
        ++g_tkNotOpen;
        ErrorLog("[OWNREC] take: the records store '" + want + "' did not open - nothing is taken from the world server; the load goes as it would (notOpen=" + N(g_tkNotOpen) + ")");
        g_tk = TakeSt(); g_tk.phase = kTkDone; g_tk.linkGen = linkGen; g_tk.store = want; g_tk.idx.status = ownrecw::kIdxProfile;
        g_tkDoneValid = true; g_tkDoneGen = linkGen; g_tkDoneStore = want;
        return 0;
    }
    UpSyncStore();
    if (g_tk.phase == kTkNone || g_tk.phase == kTkDone || g_tk.linkGen != linkGen || g_tk.store != want)
    {   /* a new take: on this link, for this store (one begun again after an ask that could not be sent keeps its restart count) */
        const unsigned int keep = (g_tk.phase == kTkNone && g_tk.linkGen == linkGen && g_tk.store == want) ? g_tk.restarts : 0u;
        TakeBegin(linkGen, want, keep);
        return 1;
    }
    if (g_tk.phase == kTkBusy)
    {   /* T-1496 (F2188): a note file another program holds - read again this frame; the load stays held until it reads or the 10 s bound */
        TakeBusyStep();
        if (g_tk.phase == kTkBusy) return 1;
    }
    if (g_tk.phase == kTkAsked || g_tk.phase == kTkFetch)
    {   /* review fold (finding 4): the world server's answers are still arriving - unless nothing came for kTakeStallMs; fold round 2: ANY
           message heard on the link counts (a busy server answers the take only after its queued writes) */
        const DWORD nowMs = ::GetTickCount();
        const unsigned int since = ownrecw::TakeQuietMs((unsigned int)nowMs, (unsigned int)g_tk.progressMs, (unsigned int)(g_tkHeard ? g_tkHeardMs : g_tk.progressMs));
        if (!ownrecw::TakeStalled(since)) return 1;
        TakeRestartOrRelease("nothing heard from the world server for " + N((long long)since / 1000) + " s");
        if (g_tk.phase != kTkWrite) return 1;
    }
    if (g_tk.phase != kTkWrite) return 1;
    OwnStoreStat d; OwnStoreStats(&d);
    if (d.queued != 0 || d.busy != 0)
    {   /* step 4: the records writer has not committed every fetched record yet; past kTakeStallMs the ones not committed count as not taken */
        if (!ownrecw::TakeStalled((unsigned int)(DWORD)(::GetTickCount() - g_tk.progressMs))) return 1;
        ErrorLog("[OWNREC] take: the records writer has not committed the fetched records in " + N((long long)ownrecw::kTakeStallMs / 1000) + " s - the ones not committed count as not taken");
    }
    for (size_t i = 0; i < g_tk.taken.size(); ++i)
    {   /* each fetched indexed record must now be the committed one */
        const std::string& k = g_tk.taken[i];
        if (ownrecw::IsTextKey(k)) continue;
        const ownrecw::Held& h = g_tk.idx.rows[k];
        unsigned long long seq = 0; long long len = 0; unsigned int crc = 0; int chars = 0;
        if (OwnStoreCommittedLine(k, &seq, &len, &crc, &chars) && seq == h.w && crc == h.crc) continue;
        g_tk.failed.insert(k); ++g_tkFailed; --g_tkGot;
        ErrorLog("[OWNREC] take: " + k + " W=" + U(h.w) + " was fetched but the records writer did not commit it (committed seq=" + U(seq) + ") (failed=" + N(g_tkFailed) + ")");
    }
    std::vector<std::string> kept;
    for (size_t i = 0; i < g_tk.taken.size(); ++i) if (g_tk.failed.count(g_tk.taken[i]) == 0) kept.push_back(g_tk.taken[i]);
    g_tk.taken.swap(kept);
    ++g_tk.rounds;
    if (ownrecw::TakeFetchAgain(g_tk.failed.size(), g_tk.rounds))
    {   /* review fold (finding 3 a): a key not taken is asked again before the load is released (a new exchange number) */
        ++g_tkRefetch;
        DebugLog("[OWNREC] take: " + N((long long)g_tk.failed.size()) + " key(s) not taken - asked again (round " + N((long long)g_tk.rounds + 1) + " of " + N((long long)ownrecw::kTakeFetchRounds)
                 + ", token " + N((long long)g_tkToken + 1) + "): " + KeyList(g_tk.failed));
        g_tk.plan.get.assign(g_tk.failed.begin(), g_tk.failed.end()); g_tk.failed.clear(); g_tk.next = 0; g_tk.token = ++g_tkToken;
        TakeAskNext();
        return 1;
    }
    TakeFinish();
    return 0;
}

void OwnUpOnOk(const std::vector<char>& payload)
{
    {   /* T-885 piece 2: the take's answers */
        const unsigned int kind = ownrecw::KindOf(payload.empty() ? 0 : &payload[0], payload.size());
        if (kind == (unsigned int)ownrecw::kIndex || kind == (unsigned int)ownrecw::kRec || kind == (unsigned int)ownrecw::kEnd) { OwnTakeOnAnswer(kind, payload); return; }
    }
    ownrecw::Ok ok;
    if (!ownrecw::DecodeOk(payload.empty() ? 0 : &payload[0], payload.size(), &ok))
    {
        ++g_upOkMalformed;
        ErrorLog("[OWNREC] a malformed OWNREC answer of " + N((long long)payload.size()) + " bytes - ignored (okMalformed=" + N(g_upOkMalformed) + ")");
        return;
    }
    unsigned int crc = 0; bool wake = false;
    const bool mine = ownrecw::FlightAnswer(&g_upFlight, ok.key, ok.w, &crc, &wake);   /* review fold 2: the one copy of this key in flight - its CRC, never a later copy's */
    if (!mine) ++g_upOkNotInFlight;
    if (wake) g_upPending.insert(ok.key);   /* a newer copy waited behind this one: judged again now (sent if it still differs) */
    const std::string head = "[OWNREC] " + std::string(ownrecw::VerdictName((int)ok.verdict)) + " " + ok.key + " W=" + U(ok.w) + " R=" + U(ok.r);
    if (ok.verdict == ownrecw::kStored || ok.verdict == ownrecw::kDuplicate)
    {
        if (ok.verdict == ownrecw::kStored) ++g_upConfirmed; else ++g_upDuplicate;
        if (!mine) { if (LineDue()) DebugLog(head + " - not the copy in flight on this link (an earlier send); the record is judged again at the next WELCOME"); return; }
        if (ownrecw::ApplyOk(&g_upSent, ok, crc) && !WriteSent())
        {
            ++g_upSentWriteFail;
            ErrorLog("[OWNREC] own.sent of store " + g_upStore + " could not be written - the confirmation holds in memory; at the next start the record is sent again"
                     " and answered duplicate (sentWriteFail=" + N(g_upSentWriteFail) + ")");
        }
        if (LineDue()) DebugLog(head + " confirmed=" + N(g_upConfirmed) + " duplicate=" + N(g_upDuplicate));
        return;
    }
    if (mine) g_upSettled[ok.key] = std::make_pair(ok.w, crc);   /* not sent again this session; judged again at the next start */
    if (ok.verdict == ownrecw::kSuperseded && ok.why == (unsigned int)ownrecw::kWhyStaleBase)
    {   /* T-1578 group D (decision 2091; review BLOCK 1): the copy was made from an older receipt than the world's (ownrecw::StaleBaseRoad) */
        ++g_upSuperseded; ++g_upStaleBase;
        const std::map<std::string, ownrecw::SentRow>::const_iterator sb = g_upSent.find(ok.key);
        const unsigned long long baseWas = sb != g_upSent.end() ? sb->second.r : 0ULL;
        const std::map<std::string, std::map<unsigned long long, unsigned int> >::const_iterator lg = g_upSentLog.find(ok.key);
        const bool sentHere = (lg != g_upSentLog.end() && ownrecw::SentLogHas(lg->second, ok.hw, ok.hcrc))
                              || ownrecw::SentRowIsMine(sb != g_upSent.end() ? &sb->second : 0, ok.hw, ok.hcrc);   /* the sent log, or own.sent's unconfirmed copies (past the log's key cap too) */
        const std::string what = "[OWNREC] REFUSED RE-SEND " + ok.key + " W=" + U(ok.w) + " local base R=" + U(baseWas) + " server R=" + U(ok.r) + " (server W=" + U(ok.hw) + " crc=" + H8(ok.hcrc) + ")";
        if (ownrecw::StaleBaseRoad(sentHere) == ownrecw::kStaleLostAnswer)
        {   /* this game's own earlier copy, its answer lost: own.sent takes it and the refused copy goes up again on base R */
            ++g_upLostAnswer;
            ownrecw::SentRow& row = g_upSent[ok.key]; row.w = ok.hw; row.r = ok.r; row.crc = ok.hcrc;
            if (row.ow != 0 && row.ow <= ok.hw) { row.ow = 0; row.ocrc = 0; }   /* the oldest unconfirmed copy is confirmed by the held one */
            if (!WriteSent()) { ++g_upSentWriteFail; ErrorLog("[OWNREC] own.sent of store " + g_upStore + " could not be written - the row holds in memory (sentWriteFail=" + N(g_upSentWriteFail) + ")"); }
            g_upSettled.erase(ok.key); g_upPending.insert(ok.key);
            ErrorLog(what + " - the world holds this game's own earlier copy (its answer was lost): own.sent takes it and this copy goes up again on base R=" + U(ok.r) + " (lostAnswer=" + N(g_upLostAnswer) + ")");
            return;
        }
        /* another game moved the world's copy on (owner rule 2091: the server wins; the running game cannot lay it mid-game): the key is HELD -
           nothing of it goes up this session (g_upClash) and own.sent's base is left alone, so the next load's take sees the world moved on
           and lays the world's copy; the world's copy is also fetched and filed in the records folder now (FetchOnRec). The player is not
           told (owner decision 2096) - only this log line says it */
        g_upClash.insert(ok.key); g_upPending.erase(ok.key);
        std::string fetch = "a text file is not fetched while playing - the next load takes the world's copy";
        if (!ownrecw::IsTextKey(ok.key))
        {
            ownrecw::GetMsg g; g.token = ownrecw::kFetchTokenBit | (++g_upFetchSeq & 0x7FFFFFFFu); g.keys.push_back(ok.key);
            std::vector<char> b;
            if (g_upFetch.size() < 256 && ownrecw::EncodeGet(g, &b) && TakeSend(b))
            { UpFetch& f = g_upFetch[g.token]; f.key = ok.key; f.w = ok.w; f.crc = crc; ++g_upFetchSent; fetch = "the world's copy is fetched into the records folder (laid at the next load)"; }
            else { ++g_upFetchFailed; fetch = "the world's copy could not be asked for now - the next load takes it"; }
        }
        ErrorLog(what + " - another game moved the world's copy on since this game last confirmed it: the key is held (nothing of it goes up this session) and the next load lays the world's copy; " + fetch + " (staleBase=" + N(g_upStaleBase) + ", held=" + N((long long)g_upClash.size()) + ")");
        return;
    }
    if (ok.verdict == ownrecw::kSuperseded)
    {
        ++g_upSuperseded;
        if (LineDue()) DebugLog(head + " - the world holds a higher W for this key; not sent again this session (superseded=" + N(g_upSuperseded) + ")");
        return;
    }
    ++g_upRefused;
    ErrorLog(head + " why=" + ownrecw::WhyName((int)ok.why) + " - the world server did not keep it; not sent again this session (refused=" + N(g_upRefused) + ")");
}

std::string OwnUpReportToken()
{
    return " ownrec[sent,confirmed,duplicate,superseded,refused]=" + N(g_upSentN) + "," + N(g_upConfirmed) + "," + N(g_upDuplicate) + "," + N(g_upSuperseded) + "," + N(g_upRefused)
         + " ownrecx[resent,pending,inflight,localUnread,localChanged,tooBig,okMalformed,okNotInFlight,sentWriteFail,hold,sentFile,confirmedKeys]=" + N(g_upResent)
         + "," + N((long long)(g_upPending.size() + g_upRetry.size())) + "," + N((long long)g_upFlight.inflight.size()) + "," + N(g_upLocalUnread) + "," + N(g_upLocalChanged)
         + "," + N(g_upTooBig) + "," + N(g_upOkMalformed) + "," + N(g_upOkNotInFlight) + "," + N(g_upSentWriteFail) + "," + N((long long)g_upHold)
         + "," + (g_upSentState == ownrecw::kSentNone ? "none" : g_upSentState == ownrecw::kSentRead ? "read" : g_upSentState == ownrecw::kSentUnreadable ? "UNREADABLE" : "notYet")
         + "," + N((long long)g_upSent.size())
         + " ownrecwin[cap,high,waiting]=" + N((long long)ownrecw::kWindow) + "," + N((long long)g_upFlight.high) + "," + N((long long)g_upFlight.waiting.size())   /* review fold 3: the window and its high-water */
         + " ownrectake[takes,rows,got,same,localNewer,localOnly,failed,stale,malformed,statusNotOk,sentFixed,sendFailed,notOpen,lastMs,phase,restarted,released,refetchRounds,unreadKept,refused]=" + N(g_tkTakes) + "," + N(g_tkRows) + "," + N(g_tkGot)
         + "," + N(g_tkSame) + "," + N(g_tkNewer) + "," + N(g_tkOnly) + "," + N(g_tkFailed) + "," + N(g_tkStale) + "," + N(g_tkMalformed) + "," + N(g_tkStatusBad) + "," + N(g_tkSentFixed)
         + "," + N(g_tkSendFailed) + "," + N(g_tkNotOpen) + "," + N(g_tkLastMs) + "," + N((long long)g_tk.phase)
         + "," + N(g_tkRestarted) + "," + N(g_tkReleased) + "," + N(g_tkRefetch) + "," + N(g_tkUnread) + "," + N(g_tkRefusedN)   /* T-885 piece 2 (+ review fold) */
         + " ownrecbusy[waits,readAfter,refused]=" + N(g_tkBusyWaits) + "," + N(g_tkBusyReadAfter) + "," + N(g_tkBusyRefused)   /* T-1496: busy note files at the take */
         + " ownrecver[staleBase,noListRefused,askDropped]=" + N(g_upStaleBase) + "," + N(g_tkNoListRefused) + "," + N(g_tkAskDroppedN)   /* T-1578 group D */
         + " ownrecver2[lostAnswer,fetchSent,fetched,editedSinceRefusal,fetchFailed,waitLink,heldKeys]=" + N(g_upLostAnswer) + "," + N(g_upFetchSent) + "," + N(g_upFetched) + "," + N(g_upFetchSkipped) + "," + N(g_upFetchFailed) + "," + N(g_tkWaitLink) + "," + N((long long)g_upClash.size())
         + " ownrecown[ownPrevKept,setAside,setAsideFail,setAsidePruned,asideHeld,worldFiledFail,worldFiledKeys]=" + N(g_tkOwnPrevKept) + "," + N(g_tkSetAside) + "," + N(g_tkSetAsideFail)
         + "," + N(g_tkSetAsidePruned) + "," + N(g_tkAsideHeldN) + "," + N(g_upWorldFiledFail) + "," + N((long long)g_upWorldFiled.size())
         + " ownrecfw[renamedAside,badAsidePresent]=" + N(g_upWorldFiledRenamed) + "," + N((long long)(g_upWorldFiledBad ? 1 : 0));   /* T-1578 (B, C) and its review fold */
}

/* TEST-ONLY: `ownrec compare` | `ownrec hold on|off` */
int OwnUpCommand(const std::string& argIn, std::string* status)
{
    std::string arg = argIn;
    while (!arg.empty() && arg[arg.size() - 1] == ' ') arg.erase(arg.size() - 1);
    if (arg == "hold on" || arg == "hold off")
    {
        g_upHold = arg == "hold on" ? 1 : 0;
        DebugLog(std::string("[OWNREC] TEST-ONLY hold ") + (g_upHold ? "ON: nothing is sent to the world server; local writes go on (" : "OFF: what waited is sent now (")
                 + N((long long)(g_upPending.size() + g_upRetry.size())) + " waiting)");
        *status = std::string("ok ownrec hold ") + (g_upHold ? "on" : "off");
        return 1;
    }
    if (arg == "droplist on" || arg == "droplist off")
    {   /* T-1578 group D TEST-ONLY: while on, a take's index ask is not sent (the load waits for a list that does not come); off sends a dropped ask now */
        g_tkDropList = arg == "droplist on";
        const bool resend = !g_tkDropList && g_tkAskDropped && g_tk.phase == kTkAsked;
        DebugLog(std::string("[OWNREC] TEST-ONLY droplist ") + (g_tkDropList ? "ON: a take's index ask is dropped, not sent" : resend ? "OFF: the dropped index ask is sent now" : "OFF"));
        if (resend) { const long linkGen = g_tk.linkGen; const std::string store = g_tk.store; const unsigned int restarts = g_tk.restarts; TakeBegin(linkGen, store, restarts); }   /* copies: TakeBegin resets g_tk first */
        *status = std::string("ok ownrec droplist ") + (g_tkDropList ? "on" : "off");
        return 1;
    }
    if (arg == "compare")
    {
        if (g_upDir.empty()) { *status = "error ownrec compare no-store"; DebugLog("[OWNREC] compare: no records store is open"); return 0; }
        std::vector<std::string> keys; AllKeys(&keys);
        long long equal = 0, unequal = 0, none = 0, flying = 0;
        for (size_t i = 0; i < keys.size(); ++i)
        {
            const std::string& k = keys[i];
            const bool text = ownrecw::IsTextKey(k);
            unsigned long long w = 0; unsigned int crc = 0, people = 0;
            const int lo = LocalOf(k, &w, 0, &crc, &people, text);
            if (lo != 1) { if (lo == 0 && text) continue; ++none; DebugLog("[OWNREC] compare " + k + " local=unread"); continue; }
            std::map<std::string, ownrecw::SentRow>::const_iterator s = g_upSent.find(k);
            const bool eq = !ownrecw::Unconfirmed(g_upSent, k, text, w, crc);
            const bool inFlight = !eq && g_upFlight.inflight.count(k) != 0;   /* sent on this link, its answer not here yet: not a disagreement */
            if (eq) ++equal; else if (inFlight) ++flying; else ++unequal;
            std::map<std::string, std::pair<unsigned long long, unsigned int> >::const_iterator st = g_upSettled.find(k);
            DebugLog("[OWNREC] compare " + k + " local W=" + U(w) + (text ? " crc=" + H8(crc) : std::string()) + " server "
                     + (s == g_upSent.end() ? std::string("none") : "W=" + U(s->second.w) + " R=" + U(s->second.r) + (text ? " crc=" + H8(s->second.crc) : std::string()))
                     + (eq ? " EQUAL" : inFlight ? " IN-FLIGHT" : " UNEQUAL") + (st != g_upSettled.end() ? " (answered superseded / refused this session)" : std::string()));
        }
        DebugLog("[OWNREC] compare: store " + g_upStore + " keys=" + N(equal + unequal + none + flying) + " equal=" + N(equal) + " unequal=" + N(unequal) + " inFlight=" + N(flying) + " unread=" + N(none)
                 + OwnUpReportToken());
        *status = "ok ownrec compare keys=" + N(equal + unequal + none + flying) + " equal=" + N(equal) + " unequal=" + N(unequal) + " inFlight=" + N(flying) + " refused=" + N(g_upRefused);
        return 1;
    }
    *status = "error ownrec usage: ownrec compare | ownrec hold on|off";
    return 0;
}

}   // namespace coop

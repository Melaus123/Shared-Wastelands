#pragma once
// T-1429 s17: A CHARACTER KEEPS ITS IDENTITY NUMBER (the mod's uid) THROUGH ITS SQUAD'S SLEEP AND WAKE, A
// RELAUNCH AND ON EVERY GAME. The number travels INSIDE the squad's own stored record (the engine's .platoon file the world server
// keeps): at every write of that record the squad-state record (type 0x1E) carries one string field (coopown::kRecUidKeepKey, ownrec.h)
// listing, per member, the member's engine handle (serial + type - the handle the file gives the body on every game that loads it,
// identity.h) and its uid. When a body is adopted, a game that is the squad's registered writer (the world server's per-squad writer
// register, squadwriterreg.h) and finds the body's handle listed gives it the listed uid instead of minting one; any other game mints
// as before, and the next write of the record stores what this game minted (with no list, local state fills it: one road).
//
// The pure half: the list's text form and its bounds, the list a write stores, the writer verdict and the adoption decision. No clock,
// no disk, no engine, no plugin state - the plugin (store.cpp, spawn.cpp) and the offline suite compile this same code.
//
// THE TEXT: "<serial>.<type>=<uid>;" per member, or "<serial>.<type>=<uid>@<keySerial>.<keyType>;" when the member's dialogue lock key
// is known - the "S=<keySerial>;T=<keyType>" key its lock rows are filed under (dlglockwire.h KeyBook: the handle of the body the
// person's first game took from its world, which a later game's copy of the person need not share). Decimal, at most kMaxEntries
// members and kMaxText bytes. The key part is optional: an entry without it is whole, so a list written without key parts reads as it
// always did. No entry has a zero serial, a zero uid or a key part with a zero key serial; no handle and no uid is listed twice. A text
// that breaks any of that is not used at all (Decode false -> mint).
#include <string>
#include <vector>
#include <cstdio>
#include <map>

namespace uidkeep {

const unsigned int kMaxEntries = 256;    // a squad's members (the plugin reads at most 512; a list past this is cut, never read past)
const size_t       kMaxText    = 14080;  // 256 entries of five 10-digit numbers and their five marks (55 bytes each); Encode stops before it
const unsigned int kWaitMs     = 8000;   // a body waits this long for the world server to grant this game the squad, then mints
const size_t       kWaitCap    = 256;    // bodies waiting at once; past it a new body does not wait (it is minted)

struct Entry
{
    unsigned int serial, type, uid;
    unsigned int keySerial, keyType;   // the member's dialogue lock key (keySerial 0 = none listed)
    Entry() : serial(0), type(0), uid(0), keySerial(0), keyType(0) {}
    Entry(unsigned int s, unsigned int t, unsigned int u) : serial(s), type(t), uid(u), keySerial(0), keyType(0) {}
    Entry(unsigned int s, unsigned int t, unsigned int u, unsigned int ks, unsigned int kt) : serial(s), type(t), uid(u), keySerial(ks), keyType(ks != 0 ? kt : 0) {}
};

// the entry listed for the handle (serial, type), 0 = not listed
inline const Entry* Find(const std::vector<Entry>& e, unsigned int serial, unsigned int type)
{
    if (serial == 0) return 0;
    for (size_t i = 0; i < e.size(); ++i) if (e[i].serial == serial && e[i].type == type) return &e[i];
    return 0;
}
// the uid listed for the handle (serial, type), 0 = not listed
inline unsigned int Lookup(const std::vector<Entry>& e, unsigned int serial, unsigned int type)
{
    const Entry* x = Find(e, serial, type);
    return x != 0 ? x->uid : 0;
}
inline bool HasUid(const std::vector<Entry>& e, unsigned int uid)
{
    for (size_t i = 0; i < e.size(); ++i) if (e[i].uid == uid) return true;
    return false;
}
// appends x when it is whole and neither its handle nor its uid is listed yet and the list has room; 1 = appended
inline int AddEntry(std::vector<Entry>* e, const Entry& x)
{
    if (x.serial == 0 || x.uid == 0 || e->size() >= kMaxEntries) return 0;
    if (Lookup(*e, x.serial, x.type) != 0 || HasUid(*e, x.uid)) return 0;
    e->push_back(x);
    if (x.keySerial == 0) e->back().keyType = 0;   // no key: no key type either
    return 1;
}

inline std::string Encode(const std::vector<Entry>& in)
{
    std::vector<Entry> e;
    for (size_t i = 0; i < in.size(); ++i) AddEntry(&e, in[i]);
    std::string s;
    for (size_t i = 0; i < e.size(); ++i)
    {
        char b[80];
        if (e[i].keySerial != 0) _snprintf(b, 79, "%u.%u=%u@%u.%u;", e[i].serial, e[i].type, e[i].uid, e[i].keySerial, e[i].keyType);
        else _snprintf(b, 79, "%u.%u=%u;", e[i].serial, e[i].type, e[i].uid);
        b[79] = 0;
        if (s.size() + std::string(b).size() > kMaxText) break;   // never a text Decode refuses
        s += b;
    }
    return s;
}

// one decimal number at s[*at] up to the mark `end` or `alt` (alt 0 = `end` only; *got the mark found); false = no digits, more
// than 10, past 0xFFFFFFFF or not followed by either mark
inline bool NumAtOr(const std::string& s, size_t* at, char end, char alt, unsigned int* out, char* got)
{
    unsigned long long v = 0;
    size_t n = 0;
    while (*at < s.size() && s[*at] >= '0' && s[*at] <= '9')
    {
        if (++n > 10) return false;
        v = v * 10u + (unsigned long long)(s[*at] - '0');
        ++*at;
    }
    if (n == 0 || v > 0xFFFFFFFFull || *at >= s.size() || (s[*at] != end && (alt == 0 || s[*at] != alt))) return false;
    *got = s[*at];
    ++*at;
    *out = (unsigned int)v;
    return true;
}
// one decimal number at s[*at] up to the mark `end` (NumAtOr with no second mark)
inline bool NumAt(const std::string& s, size_t* at, char end, unsigned int* out)
{
    char got = 0;
    return NumAtOr(s, at, end, 0, out, &got);
}
// true = the text is a whole list (an empty text is an empty list); false = not used (out emptied)
inline bool Decode(const std::string& s, std::vector<Entry>* out)
{
    out->clear();
    if (s.size() > kMaxText) return false;
    size_t at = 0;
    while (at < s.size())
    {
        Entry x;
        char got = 0;
        if (!NumAt(s, &at, '.', &x.serial) || !NumAt(s, &at, '=', &x.type) || !NumAtOr(s, &at, ';', '@', &x.uid, &got)) { out->clear(); return false; }
        if (got == '@' && (!NumAt(s, &at, '.', &x.keySerial) || !NumAt(s, &at, ';', &x.keyType) || x.keySerial == 0)) { out->clear(); return false; }   // a key part is whole or the list is not used
        if (AddEntry(out, x) != 1) { out->clear(); return false; }   // a zero, a repeat or past the cap: the list is not this game's to guess at
    }
    return true;
}

// A PERSON LEFT THE SQUAD (a hire or a recruit took them into a player's squad): the stored list's text without the entry for uid.
// 1 = removed (*out the list without it, empty when it was the only entry; *gone, when given, the removed entry - its handle names the
// person's character in the record); 0 = uid 0 or not listed; -1 = the text is not a whole list (Decode false). On 0 and -1 *out is the
// text unchanged and *gone is left as it was.
inline int RemoveUid(const std::string& text, unsigned int uid, std::string* out, Entry* gone = 0)
{
    *out = text;
    std::vector<Entry> e;
    if (!Decode(text, &e)) return -1;
    if (uid == 0 || !HasUid(e, uid)) return 0;
    std::vector<Entry> kept;
    for (size_t i = 0; i < e.size(); ++i)
    {
        if (e[i].uid != uid) kept.push_back(e[i]);
        else if (gone != 0) *gone = e[i];
    }
    *out = Encode(kept);
    return 1;
}

// MAY THIS GAME WRITE THE PERSON WHO LEFT OUT OF THE SQUAD'S RECORD HERE (store.cpp StoreUidKeepLeft): 1 = yes - this game's owner field
// is known (meKnown), the record's owner field is this game's (ownerMine), no other game runs the squad (otherRuns 0) and the world server
// has not refused this game's writes of it (refusedHere 0). 0 = no: the record is left to its writer, whose next write lists only the
// members it runs (ForWrite).
inline int LeftWriter(int meKnown, int ownerMine, int otherRuns, int refusedHere)
{
    return (meKnown != 0 && ownerMine != 0 && otherRuns == 0 && refusedHere == 0) ? 1 : 0;
}

// THE STAMP A REWRITE OF A SQUAD'S RECORD CARRIES - the heartbeat's rule (store.cpp, the heartbeat's record build: max(now, last + 1)):
// now, or one past the stamp the record here has (hadLast 1) when that stamp is now or later. The world server keeps a record only when
// its stamp is newer than the one it holds, and the stamp here never moves back.
inline long long StampAfter(long long now, int hadLast, long long last)
{
    return (hadLast != 0 && last >= now) ? last + 1 : now;
}

// THE LIST A WRITE STORES. live: the squad's members as read now (handle and uid; uid 0 = not numbered here yet); membersRead 0 = the
// squad's people could not be read (asleep, or the read failed) - the list the record had goes on unchanged. Otherwise one entry per
// member: its uid here, else the uid the record listed for its handle (a body woken but not adopted yet keeps its number), and its
// lock key: the key the record listed for its handle, else the key this game holds for it (live) - the key is minted once, by the
// person's first game, and kept: a game that adopted the body before the list reached it holds the body's own handle as its key, and
// that key never replaces the listed one (the person's rows stay under the key they were filed under); members gone from the squad
// drop out.
inline std::vector<Entry> ForWrite(const std::vector<Entry>& live, int membersRead, const std::vector<Entry>& prior)
{
    std::vector<Entry> e;
    if (membersRead == 0) { for (size_t i = 0; i < prior.size(); ++i) AddEntry(&e, prior[i]); return e; }
    for (size_t i = 0; i < live.size(); ++i)
    {
        const Entry* p = Find(prior, live[i].serial, live[i].type);
        const unsigned int u = live[i].uid != 0 ? live[i].uid : (p != 0 ? p->uid : 0);
        const bool keyListed = p != 0 && p->keySerial != 0;
        AddEntry(&e, Entry(live[i].serial, live[i].type, u, keyListed ? p->keySerial : live[i].keySerial, keyListed ? p->keyType : live[i].keyType));
    }
    return e;
}

// IS THIS GAME THE SQUAD'S WRITER - the world server's writer register (squadwriterreg.h) granted it the squad on this link: 1 granted;
// 0 no - another game is listed as running it, the world server refused this game's writes, the world server holds no writer for it
// (nothing to grant: a record only this game has), or no world-server link (no grant can come); -1 not known yet (this game's take is
// out or not sent yet - the caller sends it - or this link's list of other games' squads has not ended)
inline int WriterVerdict(int granted, int otherRuns, int refusedHere, int noWriter, int linkUp)
{
    if (otherRuns != 0 || refusedHere != 0 || linkUp == 0 || noWriter != 0) return 0;
    return granted != 0 ? 1 : -1;
}

enum { kUseListed = 1, kWait = 2, kMintNotListed = 10, kMintNotWriter = 11, kMintBusy = 12, kMintPlayer = 13, kMintUnread = 14, kMintWaitedOut = 15 };
// THE ADOPTION DECISION. playerFaction: the body is this game's own player's (0 no; anything else - also unreadable - keeps its own
// road). listRead: 1 the squad's record list was read (listed its uid for the body, 0 none), 0 no list or no record, -1 the record or
// the body's handle did not read. busyHere: the listed uid already names another body here (BusyWhy).
// waitedOut: the body has waited kWaitMs for the writer verdict.
inline int AdoptDecide(int playerFaction, int listRead, unsigned int listed, int writer, int busyHere, int waitedOut)
{
    if (playerFaction != 0) return kMintPlayer;
    if (listRead < 0) return kMintUnread;
    if (listRead == 0 || listed == 0) return kMintNotListed;
    if (busyHere != 0) return kMintBusy;
    if (writer == 0) return kMintNotWriter;
    if (writer < 0) return waitedOut != 0 ? kMintWaitedOut : kWait;
    return kUseListed;
}
inline const char* WhyName(int k)
{
    return k == kUseListed ? "listed" : k == kWait ? "waits for the writer register" : k == kMintNotListed ? "the squad record does not list the body"
         : k == kMintNotWriter ? "another game writes the squad" : k == kMintBusy ? "the listed uid names another body here"
         : k == kMintPlayer ? "a player's own character" : k == kMintUnread ? "the record or the body's handle did not read"
         : k == kMintWaitedOut ? "the writer register did not answer in time" : "?";
}
// WHAT MAKES THE LISTED UID ANOTHER BODY'S HERE, first match: a live registered body other than the one being decided, a uid table row
// not destroyed whose body is not that one (a retired body that may come back), another game runs the uid now. kBusyNone: none
enum { kBusyNone = 0, kBusyLiveBody = 1, kBusyMirrorRow = 2, kBusyOtherOwner = 3 };
inline int BusyWhy(int liveBody, int mirrorRow, int otherOwner)
{
    return liveBody != 0 ? kBusyLiveBody : mirrorRow != 0 ? kBusyMirrorRow : otherOwner != 0 ? kBusyOtherOwner : kBusyNone;
}
inline const char* BusyName(int k)
{
    return k == kBusyLiveBody ? "live body" : k == kBusyMirrorRow ? "mirror row" : k == kBusyOtherOwner ? "other owner" : k == kBusyNone ? "none" : "?";
}
// the wait since firstMs has run out (tick wrap safe)
inline int WaitedOut(unsigned int firstMs, unsigned int nowMs) { return (unsigned int)(nowMs - firstMs) >= kWaitMs ? 1 : 0; }

// THE WAIT BOOK: the bodies waiting for the grant, by address, with the handle serial they had when their wait began. A row ends at the
// body's adoption (own or as a copy), at the world's end, when it is older than twice the wait (a body destroyed mid-wait), and when the
// address holds a body with another handle (a new body at a freed address waits afresh).
struct WaitBook
{
    struct Row { unsigned int serial, since, uid; };   /* uid: the uid the squad's record lists for the body (T-1508 fold: the load gap asks by uid) */
    std::map<const void*, Row> rows;
    void Prune(unsigned int nowMs)
    {
        for (std::map<const void*, Row>::iterator it = rows.begin(); it != rows.end(); )
            if ((unsigned int)(nowMs - it->second.since) >= 2u * kWaitMs) rows.erase(it++); else ++it;
    }
    // 1 = the body has waited kWaitMs (or the book is full: no wait), 0 = it waits (its row noted now when new)
    int Note(const void* body, unsigned int serial, unsigned int nowMs, unsigned int listedUid = 0)
    {
        Prune(nowMs);
        std::map<const void*, Row>::iterator it = rows.find(body);
        if (it != rows.end() && it->second.serial == serial) return WaitedOut(it->second.since, nowMs);
        if (it == rows.end() && rows.size() >= kWaitCap) return 1;
        Row r; r.serial = serial; r.since = nowMs; r.uid = listedUid; rows[body] = r;
        return 0;
    }
    bool Waiting(const void* body, unsigned int serial, unsigned int nowMs) const
    {
        std::map<const void*, Row>::const_iterator it = rows.find(body);
        return it != rows.end() && it->second.serial == serial && WaitedOut(it->second.since, nowMs) == 0;   // another handle: another body, not waiting
    }
    void Erase(const void* body) { rows.erase(body); }
    void Clear() { rows.clear(); }
    // T-1508 fold: 1 when a body still waits (not waited out at nowMs) to be registered under uid - that uid's body is on its way here
    int WaitingFor(unsigned int uid, unsigned int nowMs) const
    {
        if (uid == 0) return 0;
        for (std::map<const void*, Row>::const_iterator it = rows.begin(); it != rows.end(); ++it)
            if (it->second.uid == uid && WaitedOut(it->second.since, nowMs) == 0) return 1;
        return 0;
    }
};

// THE YIELD (net/session.cpp OnSpawn): another game's SPAWN of a uid this game once ran is taken as a copy's when this game holds no body of
// it - none live under it and no retired row that may come back. 1 = yield
inline int SpawnYields(int ownedHere, int liveBody, int retiredMayReturn)
{
    return (ownedHere != 0 && liveBody == 0 && retiredMayReturn == 0) ? 1 : 0;
}

// THE RELEASE ON THE RUNNER'S SPAWN (T-1508, net/session.cpp UidKeepReleaseOnWord, called from OnSpawn only): ownership changes on a
// SPAWN, never on a data message. ownedHere: the uid is in this game's own set; noBodyHere: the yield's 'no body here' (SpawnYields: none
// live, no put-away body that may come back); wasPlayer: the uid was ever this game's player character this session (spawn.cpp
// UidWasPlayerChar - owner 1867: a player's character is never handed to another game); reRegistered: LoadReRegistered for this uid.
// Not this game's: nothing to decide (OnSpawn goes on as any copy's); a body here: kept (the SPAWN is refused); a player character: kept,
// counted apart; not re-registered yet: the load gap - kept, the SPAWN held for its replay; else released - the sender is its owner.
enum { kWordNotOwn = 0, kWordKeep = 1, kWordRelease = 2, kWordLoadGap = 3, kWordPlayerKept = 4 };
inline int ReleaseOnWord(int ownedHere, int noBodyHere, int wasPlayer, int reRegistered)
{
    if (ownedHere == 0) return kWordNotOwn;
    if (noBodyHere == 0) return kWordKeep;
    if (wasPlayer != 0) return kWordPlayerKept;
    return reRegistered != 0 ? kWordRelease : kWordLoadGap;
}
// THE END OF A WORLD LOAD'S RE-REGISTRATION, FOR ONE UID (spawn.cpp UidKeepLoadReRegistered): gapClosed: the load gap has closed
// (LoadGapCloses); waitingForUid: a body waits for the writer register's answer to be registered under this very uid (WaitBook::WaitingFor).
inline int LoadReRegistered(int gapClosed, int waitingForUid)
{
    return (gapClosed != 0 && waitingForUid == 0) ? 1 : 0;
}
// THE LOAD GAP CLOSES (worldsync.cpp, the adoption sweep): open from the process start and from each world teardown; closed at the first
// sweep pass that finds nothing left to adopt while a world is up and no load or teardown runs (worldUpNoLoad: !EngineWritesBlocked() -
// gameplay frames advance, the load depth is 0 - store.cpp g_loadDepth, raised across loadGame and resetGame -, no teardown). One rule for a
// save load, a new game, a new-game join and the first world of a process; a load that adopts nothing closes it too; an empty pass inside a
// load does not. 1 = it closes now.
inline int LoadGapCloses(int worldUpNoLoad, int nothingLeft, int closedAlready)
{
    return (closedAlready == 0 && worldUpNoLoad != 0 && nothingLeft != 0) ? 1 : 0;
}
// A SPAWN refused in the load gap is kept (one per uid, the newest wins) and, at each sweep pass that finds nothing left once the gap
// closed (net/session.cpp UidKeepHeldSpawnRetry), asked again: still the gap - kept; released or no longer this game's - queued again; a
// body here or a player character - dropped (its replay would only be refused, and spawnUidOwnRefused must read 0).
enum { kHeldSpawnKeep = 0, kHeldSpawnRequeue = 1, kHeldSpawnDrop = 2 };
inline int HeldSpawnAct(int word)
{
    return word == kWordLoadGap ? kHeldSpawnKeep : (word == kWordRelease || word == kWordNotOwn) ? kHeldSpawnRequeue : kHeldSpawnDrop;
}
// THE NEVER-RELEASE LIST (spawn.cpp g_everPlayerChar, owner 1867): mine: this game runs the uid; ownFaction: its body's faction is THIS
// game's own player faction (1), another faction (0), unreadable (-1); listed: the uid is on the list. Added when this game's own player
// faction holds it; removed when this game sees its body in another faction (a dismissal); else unchanged.
enum { kEverNone = 0, kEverAdd = 1, kEverLeave = 2 };
inline int EverPlayerStep(int mine, int ownFaction, int listed)
{
    if (ownFaction == 1) return (mine != 0 && listed == 0) ? kEverAdd : kEverNone;
    return (ownFaction == 0 && listed != 0) ? kEverLeave : kEverNone;
}
// THE HELD CONTEXT (T-1508 fold, F2359): the relayed-stream gate's answer for a message about a person this game still counts as its
// own. A CONTEXT (squad, town, house) for one it has no body of is HELD - not refused, not applied - one per uid, the newest wins, with
// its sender; every other kind, and any kind for a person with a body here, is refused as before. 1 = hold.
inline int GateHoldsContext(int isContext, int ownedHere, int noBodyHere)
{
    return (isContext != 0 && ownedHere != 0 && noBodyHere != 0) ? 1 : 0;
}
// What a SPAWN does with the CONTEXT held for its uid. haveHeld: one is held; sameSender: the SPAWN's sender is the held one's;
// word: ReleaseOnWord's answer for this SPAWN. Another sender's SPAWN: dropped. The sender's SPAWN released the person: applied (before
// the copy's squad is built). The load gap: kept for the SPAWN's replay. A body here or a player character: dropped - the person is this
// game's. Not this game's any more (left the own set by another road since): dropped as stale - the sender's later CONTEXTs pass the gate.
enum { kHeldNone = 0, kHeldApply = 1, kHeldKeep = 2, kHeldDropOurs = 3, kHeldDropOther = 4, kHeldDropStale = 5 };
inline int HeldContextAtSpawn(int haveHeld, int sameSender, int word)
{
    if (haveHeld == 0) return kHeldNone;
    if (sameSender == 0) return kHeldDropOther;
    return word == kWordRelease ? kHeldApply : word == kWordLoadGap ? kHeldKeep : (word == kWordKeep || word == kWordPlayerKept) ? kHeldDropOurs : kHeldDropStale;
}
inline const char* HeldActName(int a)
{
    return a == kHeldApply ? "applied - its sender's SPAWN released the person" : a == kHeldKeep ? "kept - the SPAWN came in the load gap"
         : a == kHeldDropOurs ? "dropped - the person is this game's (a body here, or a player character)" : a == kHeldDropOther ? "dropped - another sender's SPAWN"
         : a == kHeldDropStale ? "dropped - the person is no longer this game's" : "none";
}

// ANOTHER GAME RUNS THE UID NOW (net/session.cpp UidRunsElsewhereNow, the busy check's third answer). The owner record (g_owner) keeps its
// row through its owner's UNLOAD; a per-uid mark (g_ownerRunsNowhere) says the owner's last word put the person away. mine: this game
// runs the uid; ownerSlot: the recorded owner's player slot (-1 = no record or no player's slot); marked: the mark is on. 1 = runs elsewhere
inline int RunsElsewhere(int mine, int ownerSlot, int marked)
{
    return (mine == 0 && ownerSlot >= 0 && marked == 0) ? 1 : 0;
}
// WHAT A WORD DOES TO THE MARK
enum { kMarkKeep = 0, kMarkSet = 1, kMarkClear = 2 };
// the owner's UNLOAD: one that runs the person nowhere (cooplo::UnloadClearsGiven 1 - put away asleep, reloaded, retired) sets the mark;
// any other (the owner still runs the person) clears it
inline int MarkAfterUnload(int unloadClearsGiven) { return unloadClearsGiven == 1 ? kMarkSet : kMarkClear; }
// an owner record written: a NEW owner (a SPAWN, a release, this game taking it, an OWNER_MOVED hand-over, a ROSTER re-key) runs the
// person, so the mark clears; the SAME owner's record re-keyed (its link number to its player slot: PEER_SLOT) keeps it
inline int MarkAfterOwnerRecord(int sameOwner) { return sameOwner != 0 ? kMarkKeep : kMarkClear; }

}  // namespace uidkeep

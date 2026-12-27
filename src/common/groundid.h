#pragma once
/* src/common/groundid.h - T-1533 D1 (owner decisions 2005 / 2006: every saved or synced object gets its own stable id): THE GROUND
 * ITEM'S OWN ID, ITS NUMBER BLOCKS AND THE CARRY-OVER OF ITEMS NAMED BEFORE IDS.
 *
 * A ground item's id is 64 bits: (the minting game's SEAT << 32) | a 32-bit counter from 1 - never 0. The seat is the one the game
 * holds among the games connected to the world server now (uidblock.h, owner 205 A); the world server keeps, per seat, the highest
 * ground counter it ever handed out, for the world's life (ground_seats.txt, written BEFORE a grant is sent, never stepped back, on
 * the world reset's KEEP list), and grants a game blocks of kGroundIdBlockSize counters of its seat - the character uid pattern with
 * its own counters. So no id repeats: not after a restart, not after another player sat on the seat.
 *
 * WHO MINTS: the game that drops the item, at the drop (items.cpp GrOnDropFound), from its own granted block. A drop made while this
 * game holds no block is NEVER withheld (review 2026-12-04, HIGH 1): it is published at once under its old name (its key, no id) and
 * its area's holder gives it its id at its next publish / record write - the world loot road below. Never id 0 or a stand-in.
 * An item nobody dropped in play (world loot) or one named before ids is given its id by its area's holder - the only writer of the
 * area's ground (GroundAcceptRule) - the first time it publishes the item (an ADD, its record row: items.cpp GrNamePublish, GrcApply).
 *
 * The id rides as the tail of the item's name ("<key>^<16 hex>", groundkey.h GroundNameIdOf), so every message, record row, gone row
 * and hand-over line that carries the name carries the id; a ground record (groundrec.h format 4) stores it in a column of its own.
 *
 * UID_BLOCK (52) kinds 6-9 (store protocol 192), the same 16 bytes {u32 kind, u32 seat, u32 lo, u32 hi} as uidblock.h:
 *   6 GROUND_ASK        game -> world server: give me a block of ground ids (seat: information only)
 *   7 GROUND_GRANT      world server -> game: ground counters lo..hi of `seat` are this game's to mint
 *   8 GROUND_EXHAUSTED  world server -> game: the seat's ground counters are spent
 *   9 GROUND_FAILED     world server -> game: nothing granted (no seat, or ground_seats.txt unreadable / not written); asked again later
 *
 * Pure: no global, no OS call. C++03 (VS2010 v100).
 */

#include <map>
#include <string>
#include <vector>
#include "groundkey.h"

namespace coopgid {

const unsigned int kGroundIdBlockSize = 1024;   /* a block per ~1,000 drops; 4,194,304 blocks per seat */
const unsigned int kGroundIdCounterMax = 0xFFFFFFFFu;
const unsigned int kGroundIdSeatMax = 0x3FFu;   /* the seats uidblock.h hands out: 0-1023 */
const unsigned int kGroundIdAskNum = 3, kGroundIdAskDen = 4;   /* ask for the next block once 3/4 of the current one is used */
enum { kGbAsk = 6, kGbGrant = 7, kGbExhausted = 8, kGbFailed = 9 };

inline unsigned long long GroundIdMake(unsigned int seat, unsigned int n) { return ((unsigned long long)(seat & 0x3FFu) << 32) | (unsigned long long)n; }
inline unsigned int GroundIdSeat(unsigned long long id) { return (unsigned int)(id >> 32); }
inline unsigned int GroundIdCounter(unsigned long long id) { return (unsigned int)(id & 0xFFFFFFFFull); }

/* ---- names ---- */
inline std::string NameBase(const std::string& name) { return name.substr(0, (size_t)coopground::GroundNameBaseLen(name.c_str())); }
inline unsigned long long NameId(const std::string& name) { return coopground::GroundNameIdOf(name.c_str()); }
/* the key (or an old name) with `id` as its tail; a name that already carries an id keeps it. "" = id 0 or no room. */
inline std::string NameWithId(const std::string& keyOrName, unsigned long long id)
{
    if (id == 0 || keyOrName.empty()) return std::string();
    if (NameId(keyOrName) != 0) return keyOrName;
    char out[coopground::kGroundKeyCap];
    int at = coopground::GroundAppendStr(out, (int)sizeof out, 0, keyOrName.c_str());
    at = coopground::GroundNameAppendId(out, (int)sizeof out, at, id);
    return at < 0 ? std::string() : std::string(out);
}
/* "id=<16 hex>" for a log line, "id=none" when the name carries none */
inline std::string IdText(const std::string& name)
{
    const unsigned long long id = NameId(name);
    if (id == 0) return "id=none";
    const int b = coopground::GroundNameBaseLen(name.c_str());
    return "id=" + name.substr((size_t)b + 1);
}

/* ---- one game's ground-id minting state (the client side) ----
   seat = the seat the blocks belong to (kNoSeat none); the current block [curNext, curHi] (spent when curNext > curHi or curHi == 0)
   and one spare [nextLo, nextHi] (0 = none); grantedHi = the highest counter accepted for `seat` (a grant at or below it is stale and
   refused); gen = the world-server link generation the blocks were granted on (blocks of another link are dropped, never used). */
const unsigned int kNoSeat = 0xFFFFFFFFu;
struct GroundIdMinter
{
    unsigned int seat, curHi, nextLo, nextHi, grantedHi, askedAt;
    unsigned long long curNext;
    int asked, exhausted;
    long gen;
    long long minted, noBlock, blocksTaken, blocksRefused, asks, staleDropped;
    GroundIdMinter() : seat(kNoSeat), curHi(0), nextLo(0), nextHi(0), grantedHi(0), askedAt(0), curNext(0), asked(0), exhausted(0), gen(-1),
                       minted(0), noBlock(0), blocksTaken(0), blocksRefused(0), asks(0), staleDropped(0) {}
};
inline int GidCurLive(const GroundIdMinter& m) { return (m.curHi != 0 && m.curNext != 0 && m.curNext <= (unsigned long long)m.curHi) ? 1 : 0; }
inline void GidPromote(GroundIdMinter* m)
{
    if (GidCurLive(*m) || m->nextLo == 0) return;
    m->curNext = m->nextLo; m->curHi = m->nextHi; m->nextLo = 0; m->nextHi = 0;
}
/* the link went down (or another link's blocks were found): the seat and its blocks are dropped - wasted, never repeated */
inline void GidForget(GroundIdMinter* m)
{
    m->seat = kNoSeat; m->curHi = 0; m->curNext = 0; m->nextLo = 0; m->nextHi = 0; m->grantedHi = 0; m->asked = 0; m->askedAt = 0; m->exhausted = 0;
}
inline void GidLinkCheck(GroundIdMinter* m, long gen)
{
    if (m->seat != kNoSeat && m->gen != gen) { ++m->staleDropped; GidForget(m); }
}
/* A GRANT of counters lo..hi of `seat` on link generation gen. 1 taken (current, or the spare); 0 refused and counted. */
inline int GidGrant(GroundIdMinter* m, unsigned int seat, unsigned int lo, unsigned int hi, long gen)
{
    GidLinkCheck(m, gen);
    if (seat > kGroundIdSeatMax || lo == 0 || lo > hi) { ++m->blocksRefused; return 0; }
    if (m->seat != seat) { GidForget(m); m->seat = seat; }
    m->gen = gen;
    if (lo <= m->grantedHi) { ++m->blocksRefused; return 0; }
    GidPromote(m);
    if (!GidCurLive(*m)) { m->curNext = lo; m->curHi = hi; }
    else if (m->nextLo == 0) { m->nextLo = lo; m->nextHi = hi; }
    else { ++m->blocksRefused; return 0; }
    m->grantedHi = hi; m->asked = 0; m->exhausted = 0; ++m->blocksTaken;
    return 1;
}
inline void GidNoMore(GroundIdMinter* m, unsigned int seat, long gen)
{
    GidLinkCheck(m, gen);
    if (seat <= kGroundIdSeatMax && m->seat != seat) { GidForget(m); m->seat = seat; }
    m->gen = gen; m->exhausted = 1; m->asked = 0;
}
/* 1 = an id can be minted now on link generation gen */
inline int GidCanMint(GroundIdMinter* m, int linked, long gen)
{
    if (linked == 0) return 0;
    GidLinkCheck(m, gen);
    if (m->seat == kNoSeat) return 0;
    GidPromote(m);
    return GidCurLive(*m);
}
/* THE ONE MINT. The new id, or 0 = none (no block on this link: counted noBlock; the caller waits for the next GRANT) */
inline unsigned long long GidMint(GroundIdMinter* m, int linked, long gen)
{
    if (GidCanMint(m, linked, gen) == 0) { ++m->noBlock; return 0; }
    const unsigned int n = (unsigned int)m->curNext;
    ++m->curNext; ++m->minted;
    return GroundIdMake(m->seat, n);
}
/* Ask the world server now? Linked, not told EXHAUSTED, and: no block, or 3/4 of the current one used and no spare - with no ask out,
   or the last one unanswered for retryMs. */
inline int GidWanted(GroundIdMinter* m, int linked, long gen, unsigned int nowMs, unsigned int retryMs)
{
    if (linked == 0) return 0;
    GidLinkCheck(m, gen);
    if (m->exhausted != 0) return 0;
    if (m->seat != kNoSeat)
    {
        GidPromote(m);
        if (m->nextLo != 0) return 0;
        if (GidCurLive(*m))
        {
            const unsigned long long left = (unsigned long long)m->curHi + 1ull - m->curNext;   /* ids not yet minted in the block */
            const unsigned long long size = (unsigned long long)kGroundIdBlockSize;
            if (left * kGroundIdAskDen > size * (kGroundIdAskDen - kGroundIdAskNum)) return 0;
        }
    }
    return (m->asked == 0 || (unsigned int)(nowMs - m->askedAt) >= retryMs) ? 1 : 0;
}
inline void GidAsked(GroundIdMinter* m, unsigned int nowMs) { m->asked = 1; m->askedAt = nowMs; ++m->asks; }

/* ---- the world server's book: per seat, the highest ground counter ever handed out (ground_seats.txt) ---- */
/* floorAll (re-check 2026-12-05, LOW 6b): this start's floor for EVERY seat (GidBookStartPad) - never written to the file; a seat
   granted a block is written with its own number above it */
struct GidBook { std::map<unsigned int, unsigned int> high; unsigned int floorAll; GidBook() : floorAll(0) {} };
inline unsigned int GidBookHigh(const GidBook& b, unsigned int seat)
{
    std::map<unsigned int, unsigned int>::const_iterator it = b.high.find(seat);
    const unsigned int h = it == b.high.end() ? 0u : it->second;
    return h > b.floorAll ? h : b.floorAll;
}
/* the next `size` counters of `seat` after the highest handed out (the last block cut at kGroundIdCounterMax). 1 granted (*lo..*hi,
   the book raised - the caller writes it BEFORE it sends the grant); 0 the seat's counters are spent; -1 a bad seat or size 0. */
inline int GidBookGrant(GidBook* b, unsigned int seat, unsigned int size, unsigned int* lo, unsigned int* hi)
{
    if (seat > kGroundIdSeatMax || size == 0) return -1;
    const unsigned int high = GidBookHigh(*b, seat);
    if (high >= kGroundIdCounterMax) return 0;
    const unsigned int room = kGroundIdCounterMax - high;
    const unsigned int last = high + (size < room ? size : room);
    b->high[seat] = last;
    *lo = high + 1; *hi = last;
    return 1;
}
inline std::string GidU32Text(unsigned int v)
{
    char tmp[16]; int n = 0;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v != 0u);
    std::string s;
    while (n > 0) s += tmp[--n];
    return s;
}
inline bool GidParseU32(const std::string& s, unsigned int* out)
{
    if (s.empty() || s.size() > 10) return false;
    unsigned long long v = 0;
    for (size_t i = 0; i < s.size(); ++i) { if (s[i] < '0' || s[i] > '9') return false; v = v * 10ull + (unsigned long long)(s[i] - '0'); }
    if (v > 0xFFFFFFFFull) return false;
    *out = (unsigned int)v;
    return true;
}
/* ground_seats.txt: one line per seat, "g1<TAB>seat<TAB>high" */
inline std::string GidBookFormat(const GidBook& b)
{
    std::string s;
    for (std::map<unsigned int, unsigned int>::const_iterator it = b.high.begin(); it != b.high.end(); ++it)
        s += "g1\t" + GidU32Text(it->first) + "\t" + GidU32Text(it->second) + "\n";
    return s;
}
/* unreadable lines are counted in *bad and skipped (the world server then grants nothing); a seat named twice keeps the HIGHER number */
inline void GidBookParse(const std::string& text, GidBook* out, int* bad)
{
    int nb = 0;
    size_t at = 0;
    while (at < text.size())
    {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at);
        at = e + 1;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        if (line.empty()) continue;
        const size_t t1 = line.find('\t');
        const size_t t2 = (t1 == std::string::npos) ? std::string::npos : line.find('\t', t1 + 1);
        unsigned int seat = 0, high = 0;
        if (t1 == std::string::npos || t2 == std::string::npos || line.find('\t', t2 + 1) != std::string::npos || line.substr(0, t1) != "g1"
            || !GidParseU32(line.substr(t1 + 1, t2 - t1 - 1), &seat) || !GidParseU32(line.substr(t2 + 1), &high) || seat > kGroundIdSeatMax)
        { ++nb; continue; }
        std::map<unsigned int, unsigned int>::iterator it = out->high.find(seat);
        if (it == out->high.end()) out->high[seat] = high;
        else if (high > it->second) it->second = high;
    }
    if (bad != 0) *bad = nb;
}

/* ---- THE CARRY-OVER (pure): the area holder's first apply of a record written before ids ----
   Review 2026-12-04 (item 3): a carried id is DECIDED BY THE RECORD ITSELF, never minted from the applying game's block - holder A
   could carry an old row, announce its id and lose the area before writing format 4, and holder C, applying the same old record,
   would have minted a second id for the same row. Now every holder that applies one record (area, generation) gives each old row the
   same id. Carried ids have a space of their own above every minted id (a minted id is seat << 32 | counter, seat <= 0x3FF): bit 63 |
   area (12 bits, sx * 64 + sy) << 51 | the record's generation (32 bits) << 19 | the row's index (19 bits; kGrMaxRows is 1,024).
   Never 0; 0 = the row cannot have one (area off the grid, index past 2^19). */
const unsigned long long kCarriedIdFlag = 0x8000000000000000ull;
inline unsigned long long GroundIdCarried(int sx, int sy, unsigned int generation, size_t row)
{
    if (sx < 0 || sx >= 64 || sy < 0 || sy >= 64 || row >= ((size_t)1 << 19)) return 0;
    return kCarriedIdFlag | ((unsigned long long)(sx * 64 + sy) << 51) | ((unsigned long long)generation << 19) | (unsigned long long)row;
}
inline int GroundIdIsCarried(unsigned long long id) { return (id & kCarriedIdFlag) != 0 ? 1 : 0; }
/* names: the record's row names, in the record's order. A row that carries an id keeps it; every other row takes its carried id
   (GroundIdCarried of its own index). Two rows of one old name (two packs in one tenth) get two different ids - nothing doubled,
   nothing lost: the row count and every row's key part are unchanged. Returns the rows given an id; *left = rows still without one. */
inline int GidCarryOver(std::vector<std::string>* names, int sx, int sy, unsigned int generation, int* left)
{
    int given = 0, l = 0;
    for (size_t i = 0; i < names->size(); ++i)
    {
        if (NameId((*names)[i]) != 0) continue;
        const std::string nn = NameWithId((*names)[i], GroundIdCarried(sx, sy, generation, i));
        if (nn.empty()) { ++l; continue; }
        (*names)[i] = nn; ++given;
    }
    if (left != 0) *left = l;
    return given;
}

/* ---- review 2026-12-04 (item 2): THE RECORD WRITER'S IDS FOR ITEMS NOT YET PUBLISHED ----
   Naming an item is not publishing it. The area holder's record write gives an item that carries no name (world loot) its id, but
   does NOT bind it in the name table - that table says what was published to the other games (the shared-ground compare passes a
   named item over), and its 4,096 rows are not to be filled with loose loot. The id is kept here by the item's address while it lies
   within kRecIdWindowTenths flat of where it was seen, same sid (an address reused by another object is another item), so every
   record write and the item's first publish (items.cpp GrNamePublish takes it from here) carry one id. */
struct RecIdRow { coopground::GroundKeyParts cur; unsigned long long id; int area; coopground::ObjId obj; };
typedef std::map<const void*, RecIdRow> RecIdMap;
const long long kRecIdWindowTenths = 50;
inline unsigned long long RecIdOf(const RecIdMap& m, const void* addr, const coopground::GroundKeyParts& cur)
{
    const RecIdMap::const_iterator it = m.find(addr);
    if (addr == 0 || it == m.end()) return 0;
    const long long d2 = coopground::GroundKeyDist2XZ(it->second.cur, cur);
    return (d2 >= 0 && d2 <= kRecIdWindowTenths * kRecIdWindowTenths) ? it->second.id : 0;
}
inline void RecIdPut(RecIdMap* m, const void* addr, const coopground::GroundKeyParts& cur, unsigned long long id, int area)
{
    if (addr == 0 || id == 0) return;
    RecIdRow r; r.cur = cur; r.id = id; r.area = area;
    (*m)[addr] = r;
}
/* a walk of the ground saw the item at `addr` lying at `cur`, its own words `obj`: the id kept for it follows it, as a name does (groundname.h
   NameFollowPlan) - within the window, or the very object however far it slid. Its area is where it lies now. 1 = followed past the window */
inline int RecIdFollow(RecIdMap* m, const void* addr, const coopground::GroundKeyParts& cur, const coopground::ObjId& obj)
{
    const RecIdMap::iterator it = m->find(addr);
    if (addr == 0 || it == m->end()) return 0;
    RecIdRow& r = it->second;
    const long long d2 = coopground::GroundKeyDist2XZ(r.cur, cur);
    if (d2 < 0) return 0;   /* another sid */
    if (coopground::ObjIdDiffer(r.obj, obj) != 0) { m->erase(it); return 0; }   /* the address holds another object now */
    const int within = (d2 <= kRecIdWindowTenths * kRecIdWindowTenths) ? 1 : 0;
    if (within == 0 && coopground::ObjIdSame(r.obj, obj) == 0) return 0;
    r.cur = cur; r.area = cur.sx * 64 + cur.sy;
    if (obj.ok != 0) r.obj = obj;
    return within == 0 ? 1 : 0;
}
inline int RecIdForget(RecIdMap* m, const void* addr) { return m->erase(addr) != 0 ? 1 : 0; }
/* an area's whole record write saw `seen`: that area's rows for any other address are dropped. Returns the rows dropped. */
inline int RecIdKeepSeen(RecIdMap* m, int area, const std::vector<const void*>& seen)
{
    std::map<const void*, int> s;
    for (size_t i = 0; i < seen.size(); ++i) s[seen[i]] = 1;
    int dropped = 0;
    for (RecIdMap::iterator it = m->begin(); it != m->end(); )
    {
        if (it->second.area == area && s.find(it->first) == s.end()) { m->erase(it++); ++dropped; }
        else ++it;
    }
    return dropped;
}

/* ---- review 2026-12-04 (item 6): THE BOOK'S FLOORS AT THE WORLD SERVER'S START ----
   GidBookTakeHigher: every seat of `other` raises `into` to the higher number. GidBookFromBackup: the backup copy (ground_seats.txt.1,
   worldkeep.h) is the book as it was before its last rewrite, and a rewrite records ONE grant of at most kGroundIdBlockSize counters
   (store_main.cpp OnGroundIdAsk) - so each seat of the backup raised by one block is never below the lost book. GidBookRaiseFromNames:
   every minted id found in the stored ground records (rows and gone rows) raises its seat to at least its counter - an id a record
   holds is never handed out again even with both books lost (a carried id - groundid.h GroundIdCarried - is no seat's). Each returns
   the seats raised. */
inline int GidBookTakeHigher(GidBook* into, const GidBook& other)
{
    int raised = 0;
    for (std::map<unsigned int, unsigned int>::const_iterator it = other.high.begin(); it != other.high.end(); ++it)
        if (it->second > GidBookHigh(*into, it->first)) { into->high[it->first] = it->second; ++raised; }
    return raised;
}
inline int GidBookFromBackup(GidBook* b)
{
    int raised = 0;
    for (std::map<unsigned int, unsigned int>::iterator it = b->high.begin(); it != b->high.end(); ++it)
    {
        const unsigned int h = it->second;
        it->second = (h > kGroundIdCounterMax - kGroundIdBlockSize) ? kGroundIdCounterMax : h + kGroundIdBlockSize;
        ++raised;
    }
    return raised;
}
inline int GidBookRaiseFromNames(GidBook* b, const std::vector<std::string>& names)
{
    int raised = 0;
    for (size_t i = 0; i < names.size(); ++i)
    {
        const unsigned long long id = NameId(names[i]);
        if (id == 0 || GroundIdIsCarried(id) != 0 || GroundIdSeat(id) > kGroundIdSeatMax) continue;
        const unsigned int seat = GroundIdSeat(id), n = GroundIdCounter(id);
        if (n > GidBookHigh(*b, seat)) { b->high[seat] = n; ++raised; }
    }
    return raised;
}
/* ---- re-check 2026-12-05 (LOW 6b / 6c / 6d): THE BOOK AT THE WORLD SERVER'S START ----
   GidBookLoad: the book from ground_seats.txt (mainState 0 none, 1 read, 2 unreadable) and its backup ground_seats.txt.1 (bakState):
   each seat at the higher of the two (a backup higher than the book - an older book restored - is never lost). *unreadable 1 = the
   book is unreadable and no backup was read: nothing is granted. *keepBackup 1 = the book is unreadable: its next rewrite must NOT
   copy it over the good backup (store_main.cpp WriteGroundIds). The caller then raises the floors from the stored records
   (GidBookRaiseFromNames) and last pads (GidBookStartPad). */
inline void GidBookLoad(int mainState, const GidBook& mainBook, int bakState, const GidBook& bakBook, GidBook* out, int* unreadable, int* keepBackup)
{
    *out = GidBook();
    if (mainState == 1) GidBookTakeHigher(out, mainBook);
    if (bakState == 1) GidBookTakeHigher(out, bakBook);
    *unreadable = (mainState == 2 && bakState != 1) ? 1 : 0;
    *keepBackup = (mainState == 2) ? 1 : 0;
}
/* GidBookStartPad: EVERY seat one block (kGroundIdBlockSize) above the highest the book, its backup and the stored records give - a
   seat in the book raised by a block, and every other seat (floorAll) above the first block: a grant written to a book that was then
   lost or replaced by an older copy (one grant per rewrite) is never handed out again, whichever seat it went to. Returns the seats
   raised in the book. */
inline int GidBookStartPad(GidBook* b)
{
    int raised = 0;
    for (std::map<unsigned int, unsigned int>::iterator it = b->high.begin(); it != b->high.end(); ++it)
    {
        const unsigned int h = it->second;
        it->second = (h > kGroundIdCounterMax - kGroundIdBlockSize) ? kGroundIdCounterMax : h + kGroundIdBlockSize;
        ++raised;
    }
    b->floorAll = kGroundIdBlockSize;
    return raised;
}
/* rows of `names` that carry no id */
inline int GidCountMissing(const std::vector<std::string>& names)
{
    int n = 0;
    for (size_t i = 0; i < names.size(); ++i) if (NameId(names[i]) == 0) ++n;
    return n;
}

/* ---- T-1561: THE ID IN THE ITEM'S OWN SAVED RECORD ----
   The area file keeps each ground item's id. After the item's own save (Item vtable +0x258, a fresh record each save) an item NOT in an
   inventory that has an id on this game - its name's id, else the id kept apart for it (RecIdOf) - gets one text field, kGidFieldName,
   in the record that save returns: the id as 16 lowercase hex digits (GidFieldText). After the item's own load (+0x260) the field is
   read back (GidFieldParse) and, at the main thread's next ground pass, the id goes back into this game's tables for that item
   (GidLoadAct). The game writes every field of the record and its loader reads only the names it knows (T3705, Confirmed). An item
   with no id here gets no field: ids are minted only by the drop's game and by the area's holder (above); the holder's record write
   runs just before the area file write (store.cpp detour_saveLevelData) and gives its unnamed loot an id first. */
const char* const kGidFieldName = "mp ground id";
inline std::string GidFieldText(unsigned long long id)
{
    if (id == 0) return std::string();
    static const char hx[] = "0123456789abcdef";
    char out[17];
    for (int i = 0; i < 16; ++i) out[i] = hx[(int)((id >> (60 - 4 * i)) & 0xFull)];
    out[16] = 0;
    return std::string(out);
}
/* 1 = exactly 16 hex digits (either case), not all zero; *idOut the id (0 otherwise) */
inline int GidFieldParse(const std::string& text, unsigned long long* idOut)
{
    if (idOut != 0) *idOut = 0;
    if (text.size() != 16) return 0;
    unsigned long long v = 0;
    for (size_t i = 0; i < text.size(); ++i)
    {
        const char ch = text[i];
        int d = -1;
        if (ch >= '0' && ch <= '9') d = ch - '0';
        else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
        if (d < 0) return 0;
        v = (v << 4) | (unsigned long long)d;
    }
    if (v == 0) return 0;
    if (idOut != 0) *idOut = v;
    return 1;
}
/* the save's choice for one item: kGsfStamp = write the field; otherwise why not. invRead 0 = the in-inventory byte (+0xD8) unreadable;
   onMain 0 = the save runs off the main thread (this game's id tables are main-thread tables: not read there) */
enum { kGsfStamp = 0, kGsfInInventory = 1, kGsfUnread = 2, kGsfOffMain = 3, kGsfNoId = 4 };
inline int GidStampDecide(int onMain, int invRead, int inInv, unsigned long long id)
{
    if (invRead == 0) return kGsfUnread;
    if (inInv != 0) return kGsfInInventory;
    if (onMain == 0) return kGsfOffMain;
    if (id == 0) return kGsfNoId;
    return kGsfStamp;
}
/* the load's choice for one item whose record carried id `id`, at the main thread's ground pass (the item lies on the ground):
   namedHere: a name row stands for the item at its own address (hereId = that name's id, 0 = a name with no id);
   orphanRow: a row carrying `id` is an orphan (its item went with a zone and has not come back) - it is this item;
   liveElsewhere: another LIVE item of the same template carries `id` (a name row or a kept-apart row at another address whose object
   still lies there - the caller checks).
   kGlKnown: the item already carries the id; kGlConflict: another id here, or another live item holds the id (most likely this read-back
   is a second copy) - nothing in the tables changes, counted; kGlBindId: its name with no id takes the id (groundname.h NameBind's
   carry-over); kGlRebind: the orphan row is given this address (the id, not the place, says which orphan); kGlPut: the id is kept apart
   for the item (RecIdPut), as a record write keeps one for loot it has not published. A live holder elsewhere is a conflict in every
   case; rows at addresses that no longer hold the item are dropped by the caller. */
enum { kGlKnown = 0, kGlConflict = 1, kGlBindId = 2, kGlRebind = 3, kGlPut = 4 };
inline int GidLoadAct(unsigned long long id, int namedHere, unsigned long long hereId, int orphanRow, int liveElsewhere)
{
    if (namedHere != 0 && hereId == id) return kGlKnown;
    if (liveElsewhere != 0) return kGlConflict;
    if (namedHere != 0) return (hereId == 0) ? kGlBindId : kGlConflict;
    if (orphanRow != 0) return kGlRebind;
    return kGlPut;
}
/* a read-back kept for an address (a likely double, items.cpp g_gidKept) is that address's id only while the object there is of its
   template and within the RecIdOf window of where it was kept - an address reused by another item, even of the same template elsewhere,
   never takes it */
inline int GidKeptFits(const coopground::GroundKeyParts& kept, const coopground::GroundKeyParts& now)
{
    const long long d2 = coopground::GroundKeyDist2XZ(kept, now);
    return (d2 >= 0 && d2 <= kRecIdWindowTenths * kRecIdWindowTenths) ? 1 : 0;
}
/* one reading thread's open area item-list reads: a read inside a read (the same thread) only deepens it; the read-backs it queued are
   released when the outermost read returns. GidReadEnd: 1 = that was the outermost (release now). */
inline void GidReadBegin(int* depth) { ++*depth; }
inline int GidReadEnd(int* depth)
{
    if (*depth > 0) --*depth;
    return (*depth == 0) ? 1 : 0;
}
/* the addresses other than `addr` whose kept-apart row carries `id` (into *out; the caller decides which still hold a live item) */
inline void RecIdOthers(const RecIdMap& m, const void* addr, unsigned long long id, std::vector<const void*>* out)
{
    if (id == 0) return;
    for (RecIdMap::const_iterator it = m.begin(); it != m.end(); ++it)
        if (it->first != addr && it->second.id == id) out->push_back(it->first);
}

}   /* namespace coopgid */

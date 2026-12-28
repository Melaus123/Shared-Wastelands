#pragma once
/* src/common/spotrec.h - AN AREA'S ITEM SPOTS (the loose items on tables and shelves inside town buildings) AS ONE WORLD-SERVER
 * RECORD, and the pure rules it follows.
 *
 * Each item spot keeps, on the spot object, the item it holds (+0x140 / +0x148, type 0xB = empty) and, once emptied, the time it
 * fills again (+0x16C, a float of the engine's game clock: the clock at the moment it emptied plus a random wait drawn from
 * +0x164 / +0x168; the spot update 0x549E60 rolls a new item through 0x547ED0 once the clock passes it). The engine saves both only
 * in the area file, so a spot that refilled and was emptied again after the area file's last save comes back empty and overdue
 * from that file, and rolls again at once: a second item for one refill. This record holds the world's copy of those facts.
 *
 * One record per area square, id `spots.<sx>.<sy>` (sectors 0..63, plain decimal, no leading zero). One row per spot the area's
 * holder saw change in play; a spot no row names is decided by the area file, as before. The record's bytes (the `.platoon` file on
 * the world server, message 28 RECORD on the wire), little-endian:
 *
 *   u32 marker 'SPR1' | u32 format (kSrFormat) | u32 generation | i32 writer slot | i32 sx | i32 sy | u32 rows (<= kSrMaxRows)
 *   ROWS (rows x): i32 x10 | i32 y10 | i32 z10 (the spot's mark: its position in tenths, spotsync.h SpotMarkFromPos - the key every
 *     spot road already uses) | u32 state (kSrEmpty / kSrHeld) | f64 refill (kSrEmpty: the time the spot fills again, on the WORLD
 *     SERVER'S clock in game hours - SrToShared; kSrHeld: 0) | u32 length + name (kSrHeld: the held item's shared name, 1..kSrNameMax
 *     bytes, no control byte; kSrEmpty: length 0)
 *   Nothing follows the last row.
 *
 * A record that is cut short, carries an unknown marker, format or state, an area square out of 0..63, two rows of one mark, a row
 * that is not whole and in range, more rows than the cap, or bytes after the last row DECODES TO REFUSED.
 *
 * THE WORLD SERVER'S RULE (SpotRecJudgeWrite, townpop.h TownPopJudgeWrite's rule): a write is taken only from the game the area map
 * names as the holder of the area, naming that game as its writer, and only at the stored generation + 1 (1 when nothing is stored);
 * the very same bytes at the stored generation are a harmless repeat (nothing written). Any other write is refused with boxrec.h's
 * BOX_REFUSE, and a refusal of a well-formed write is also answered with the stored record. Never removed.
 *
 * THE GAME'S RULE: only the area's holder WRITES, at the engine's own spot events - a spot update that empties the spot (its refill
 * time) and a holder's roll that fills it (its item) - never on a timer. Every game LAYS the record at each spot update, before the
 * engine's step: a row that says the spot is empty until time T keeps an empty spot from filling before T (the spot's own refill time
 * is raised to T, never lowered - SrFloorDecide). While the world server's records of the area are not in yet, the holder's roll is
 * withheld (SrRollHold): the spot asks again at its next update.
 *
 * THE ORDER: a row that says a spot was emptied goes to the world server only after the record of the squad that took the item is stored
 * there (SrRow.wait, SrBagStored). The other way round, a game that ends between the two leaves the item on neither side: the bag comes
 * back without it and the row has it removed from the shelf. A row that never goes out costs at most a second copy.
 *
 * AN ITEM THE AREA'S FILE PUT BACK AFTER IT WAS TAKEN: a spot restored with an item from an area file older than the record (the item
 * was taken after that file was saved, and the game ended before the next save) is judged once, at the spot's updates after the restore
 * (SrShelfDecide): the record says the spot is empty until a time that has not come, so the item is a second copy and the area's holder
 * removes it. Anything not known removes nothing. While another game holds the area the judgement waits: a stale copy here becomes the
 * area's own item once this game holds it.
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "boxrec.h"   /* the byte helpers and the refusal reasons the record shares */

namespace spotrec {

const unsigned int kProtocol = 232;   /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 and older: see groundrec.h */
const unsigned int kSrMarker = 0x31525053u;   /* 'S','P','R','1' little-endian */
const unsigned int kSrFormat = 1u;
const unsigned int kSrMaxRows = 2048u;
const unsigned int kSrNameMax = 160u;         /* groundkey.h kGroundKeyCap: room for any shared item name */
const unsigned int kSrRowMaxBytes = 12u + 4u + 8u + 4u + kSrNameMax;
const unsigned int kSrHeaderBytes = 28u;
const unsigned int kSrMaxBytes = kSrHeaderBytes + kSrMaxRows * kSrRowMaxBytes;
const double kSrHoursMax = 1e9;
const int kSrMarkMax = 2000000000;            /* a mark coordinate beyond this is not a position in tenths */
const unsigned int kSrEmpty = 0u, kSrHeld = 1u;
const double kSrFloorSlackHours = 0.05;       /* the two clocks drift a little between updates: a spot within this of the kept time is left alone */

/* decode results: anything but kSrOk is a refused record */
const int kSrOk = 0, kSrShort = 1, kSrBadMarker = 2, kSrBadFormat = 3, kSrBadRecord = 4, kSrTrailing = 5, kSrTooBig = 6;

struct SrRow
{
    int x10, y10, z10;      /* the spot's mark (spotsync.h SpotMark) */
    unsigned int state;     /* kSrEmpty / kSrHeld */
    double refill;          /* kSrEmpty: the refill time on the world server's clock (game hours); kSrHeld: 0 */
    std::string name;       /* kSrHeld: the held item's shared name; kSrEmpty: empty */
    unsigned int wait;      /* this game only, never on the wire and never compared: not 0 = the row is not written yet, it waits for the
                               record of the squad that took the item (the number names that wait, SrRowRelease ends it) */
    SrRow() : x10(0), y10(0), z10(0), state(kSrEmpty), refill(0.0), wait(0u) {}
};
struct SpotRec
{
    unsigned int generation; int writerSlot; int sx, sy;
    std::vector<SrRow> rows;
    SpotRec() : generation(0), writerSlot(-1), sx(-1), sy(-1) {}
};

inline bool SrSquareOk(int v) { return v >= 0 && v <= 63; }
inline std::string MakeSpotRecId(int sx, int sy)
{
    if (!SrSquareOk(sx) || !SrSquareOk(sy)) return std::string();
    char b[32];
    std::sprintf(b, "spots.%d.%d", sx, sy);
    return b;
}
/* 1 = `id` is spots.<sx>.<sy> exactly (plain decimal 0..63, no sign, no leading zero, nothing after) */
inline int SpotRecIdParse(const std::string& id, int* sx, int* sy)
{
    if (id.compare(0, 6, "spots.") != 0) return 0;
    int v[2] = { -1, -1 };
    size_t at = 6;
    for (int k = 0; k < 2; ++k)
    {
        const size_t st = at;
        int n = 0;
        while (at < id.size() && id[at] >= '0' && id[at] <= '9' && at - st < 2) { n = n * 10 + (id[at] - '0'); ++at; }
        if (at == st || (at - st > 1 && id[st] == '0') || !SrSquareOk(n)) return 0;
        v[k] = n;
        if (k == 0) { if (at >= id.size() || id[at] != '.') return 0; ++at; }
    }
    if (at != id.size()) return 0;
    if (sx != 0) *sx = v[0];
    if (sy != 0) *sy = v[1];
    return 1;
}
inline bool IsSpotRecId(const std::string& id) { return SpotRecIdParse(id, 0, 0) == 1; }

inline bool SrHourOk(double h) { return h == h && h >= -kSrHoursMax && h <= kSrHoursMax; }
inline bool SrNameOk(const std::string& s)
{
    if (s.empty() || s.size() > kSrNameMax) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 0x20 || s[i] == 0x7F) return false;
    return true;
}
inline bool SrMarkOk(int v) { return v >= -kSrMarkMax && v <= kSrMarkMax; }
inline bool SrRowOk(const SrRow& r)
{
    if (!SrMarkOk(r.x10) || !SrMarkOk(r.y10) || !SrMarkOk(r.z10)) return false;
    if (r.state == kSrEmpty) return SrHourOk(r.refill) && r.name.empty();
    if (r.state == kSrHeld) return r.refill == 0.0 && SrNameOk(r.name);
    return false;
}
inline bool SrSameMark(const SrRow& a, const SrRow& b) { return a.x10 == b.x10 && a.y10 == b.y10 && a.z10 == b.z10; }
inline bool SrSameRow(const SrRow& a, const SrRow& b) { return SrSameMark(a, b) && a.state == b.state && a.refill == b.refill && a.name == b.name; }
/* the row of this mark in rows; -1 = none */
inline int SrFind(const std::vector<SrRow>& rows, int x10, int y10, int z10)
{
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].x10 == x10 && rows[i].y10 == y10 && rows[i].z10 == z10) return (int)i;
    return -1;
}
inline bool SpotRecValid(const SpotRec& r)
{
    if (!SrSquareOk(r.sx) || !SrSquareOk(r.sy) || r.rows.size() > kSrMaxRows) return false;
    for (size_t i = 0; i < r.rows.size(); ++i)
    {
        if (!SrRowOk(r.rows[i])) return false;
        for (size_t j = 0; j < i; ++j) if (SrSameMark(r.rows[i], r.rows[j])) return false;
    }
    return true;
}

inline bool EncodeSpotRec(std::vector<char>* out, const SpotRec& r)
{
    if (out == 0 || !SpotRecValid(r)) return false;
    std::vector<char> b;
    coopbrec::BrPutU32(&b, kSrMarker); coopbrec::BrPutU32(&b, kSrFormat); coopbrec::BrPutU32(&b, r.generation);
    coopbrec::BrPutU32(&b, (unsigned int)r.writerSlot); coopbrec::BrPutU32(&b, (unsigned int)r.sx); coopbrec::BrPutU32(&b, (unsigned int)r.sy);
    coopbrec::BrPutU32(&b, (unsigned int)r.rows.size());
    for (size_t i = 0; i < r.rows.size(); ++i)
    {
        const SrRow& w = r.rows[i];
        coopbrec::BrPutU32(&b, (unsigned int)w.x10); coopbrec::BrPutU32(&b, (unsigned int)w.y10); coopbrec::BrPutU32(&b, (unsigned int)w.z10);
        coopbrec::BrPutU32(&b, w.state);
        unsigned long long u = 0; std::memcpy(&u, &w.refill, 8); coopbrec::BrPutU64(&b, u);
        coopbrec::BrPutStr(&b, w.name);
    }
    if (b.size() > (size_t)kSrMaxBytes) return false;
    out->swap(b);
    return true;
}
inline int DecodeSpotRec(const char* p, size_t size, SpotRec* out)
{
    if (p == 0 || size < 8u) return kSrShort;
    if (size > (size_t)kSrMaxBytes) return kSrTooBig;
    size_t off = 0;
    unsigned int marker = 0, format = 0, n = 0;
    SpotRec r;
    coopbrec::BrGet4(p, size, &off, &marker);
    if (marker != kSrMarker) return kSrBadMarker;
    coopbrec::BrGet4(p, size, &off, &format);
    if (format != kSrFormat) return kSrBadFormat;
    if (!coopbrec::BrGet4(p, size, &off, &r.generation) || !coopbrec::BrGet4(p, size, &off, &r.writerSlot)
        || !coopbrec::BrGet4(p, size, &off, &r.sx) || !coopbrec::BrGet4(p, size, &off, &r.sy) || !coopbrec::BrGet4(p, size, &off, &n))
        return kSrShort;
    if (n > kSrMaxRows) return kSrBadRecord;
    r.rows.reserve(n);
    for (unsigned int i = 0; i < n; ++i)
    {
        SrRow w;
        unsigned long long u = 0;
        if (!coopbrec::BrGet4(p, size, &off, &w.x10) || !coopbrec::BrGet4(p, size, &off, &w.y10) || !coopbrec::BrGet4(p, size, &off, &w.z10)
            || !coopbrec::BrGet4(p, size, &off, &w.state) || !coopbrec::BrGet8(p, size, &off, &u))
            return kSrShort;
        std::memcpy(&w.refill, &u, 8);
        unsigned int len = 0;
        if (!coopbrec::BrGet4(p, size, &off, &len)) return kSrShort;
        if (len > kSrNameMax) return kSrBadRecord;
        if (size - off < (size_t)len) return kSrShort;
        w.name.assign(p + off, len);
        off += len;
        r.rows.push_back(w);
    }
    if (off != size) return kSrTrailing;
    if (!SpotRecValid(r)) return kSrBadRecord;
    if (out) *out = r;
    return kSrOk;
}
inline const char* SpotRecDecodeWhy(int why)
{
    return why == kSrOk ? "ok" : why == kSrShort ? "cut short" : why == kSrBadMarker ? "not a spot record (wrong marker)"
         : why == kSrBadFormat ? "an unknown format" : why == kSrBadRecord ? "a field out of range" : why == kSrTrailing ? "bytes after the last row"
         : why == kSrTooBig ? "larger than the byte cap" : "malformed";
}

/* ---- the world server ---- */
/* One write of spot record `id` from slot senderSlot; holderSlot: the slot the area map names as the area's holder (-1 nobody);
   exists / storedGen: a stored record and its generation; sameBytes: the bytes equal the stored file. coopbrec::kBrAccept, kBrRepeat
   (nothing to write) or a refusal reason. *out (when not 0) gets the decoded record when it read. */
inline int SpotRecJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int holderSlot, int exists,
                             unsigned int storedGen, int sameBytes, SpotRec* out)
{
    if (SpotRecIdParse(id, 0, 0) == 0) return coopbrec::kBrRefuseBadId;
    SpotRec r;
    if (DecodeSpotRec(p, size, &r) != kSrOk) return coopbrec::kBrRefuseUnreadable;
    if (out != 0) *out = r;
    if (MakeSpotRecId(r.sx, r.sy) != id) return coopbrec::kBrRefuseWrongBox;
    if (senderSlot < 0 || r.writerSlot != senderSlot) return coopbrec::kBrRefuseWriter;
    if (holderSlot < 0 || senderSlot != holderSlot) return coopbrec::kBrRefuseNotWriter;
    const unsigned int base = (exists != 0) ? storedGen : 0u;
    if (exists != 0 && r.generation == storedGen && sameBytes != 0) return coopbrec::kBrRepeat;
    if (r.generation == base + 1u) return coopbrec::kBrAccept;
    if (r.generation < base) return coopbrec::kBrRefuseOlder;
    if (r.generation == base) return coopbrec::kBrRefuseSameGen;
    return coopbrec::kBrRefuseNotNext;
}

/* ---- the clock: a refill time is kept on the world server's clock, laid on this game's ---- */
/* 1 = converted: the same distance from now on the other clock. 0 = either clock unknown (< 0) or the result out of range. */
inline int SrToShared(double localT, double localNow, double sharedNow, double* out)
{
    if (localNow < 0.0 || sharedNow < 0.0 || !SrHourOk(localT)) return 0;
    const double v = localT - localNow + sharedNow;
    if (!SrHourOk(v)) return 0;
    *out = v;
    return 1;
}
inline int SrToLocal(double sharedT, double localNow, double sharedNow, double* out)
{
    if (localNow < 0.0 || sharedNow < 0.0 || !SrHourOk(sharedT)) return 0;
    const double v = sharedT - sharedNow + localNow;
    if (!SrHourOk(v)) return 0;
    *out = v;
    return 1;
}

/* ---- the game's decisions ---- */
/* THE LAY, at every spot update before the engine's step. rowState: the row of this spot's mark (-1 = none); spotEmpty: the spot holds
   no item (+0x148 == 0xB); spotRefill: its refill time (+0x16C); rowLocal: the row's refill time on this game's clock (haveLocal 0 =
   this game's clock or the world server's is not known). 1 = write rowLocal into the spot's refill time: an empty spot never fills
   before the time the world keeps for it (raised, never lowered - a later time the engine drew stands). */
inline int SrFloorDecide(int rowState, int spotEmpty, float spotRefill, int haveLocal, double rowLocal)
{
    if (rowState != (int)kSrEmpty || spotEmpty == 0 || haveLocal == 0) return 0;
    return ((double)spotRefill < (double)(float)rowLocal - kSrFloorSlackHours) ? 1 : 0;
}
/* A HELD ROW ON AN EMPTY SPOT (the lay, every game): the record says the spot holds `name` but the spot is empty (an area file older than
   the record). When the area's ground gone list carries a spot-flagged gone row naming that item (goneSpotNamed: SrGoneSpotNamed) it was
   taken and its emptied write never reached the world server: the spot is TAKEN - the roll is held and its refill time set to now plus
   the engine's minimum wait (SrTakenRefill). Otherwise the spot ROLLS: an older file only swaps one item for another. */
const int kSrHeldNone = 0, kSrHeldTaken = 1, kSrHeldRoll = 2;
inline int SrHeldEmptyDecide(int rowState, int spotEmpty, int goneSpotNamed)
{
    if (rowState != (int)kSrHeld || spotEmpty != 1) return kSrHeldNone;
    return goneSpotNamed != 0 ? kSrHeldTaken : kSrHeldRoll;
}
/* 1 = a gone row of the area's ground list carries spotFlag and names `name` (G: a gone row with .name and .flags) */
template <class G> inline int SrGoneSpotNamed(const std::vector<G>& gone, const std::string& name, unsigned int spotFlag)
{
    if (name.empty()) return 0;
    for (size_t i = 0; i < gone.size(); ++i) if ((gone[i].flags & spotFlag) != 0u && gone[i].name == name) return 1;
    return 0;
}
/* a taken spot's refill time on this game's clock: now plus the engine's minimum wait (+0x164, a negative one taken as 0); a later time
   the spot already keeps stands */
inline float SrTakenRefill(float spotRefill, double localNow, float minWait)
{
    const double t = localNow + (minWait > 0.0f ? (double)minWait : 0.0);
    return ((double)spotRefill >= t) ? spotRefill : (float)t;
}
/* THE EMPTIED WRITE (the holder): the refill time the engine drew (drawn, on the world server's clock) against the row this game holds for
   the spot - a row that already says empty until a later time keeps that time (the engine drew a fresh one when the old file's item was
   removed by its gone entry); else the drawn time */
inline double SrEmptiedRefill(const SrRow* row, double drawn)
{
    if (row != 0 && row->state == kSrEmpty && row->refill > drawn) return row->refill;
    return drawn;
}
/* THE ROLL'S HOLD (the holder's roll only): 1 = withhold it - this game is linked to a world server and that server's records of the
   spot's area are not in yet, or a refill time the record keeps could not be laid (no clock); the spot asks again at its next
   update (the engine's own recurrence). An unlinked game never holds. */
inline int SrRollHold(int linked, int recordsIn, int floorUnlaid)
{
    if (linked == 0) return 0;
    return (recordsIn == 0 || floorUnlaid != 0) ? 1 : 0;
}
/* a row set at a spot event: 1 = changed (added or replaced), 0 = the same row is already there, -1 = a new row and the record is full */
inline int SrSetRow(std::vector<SrRow>* rows, const SrRow& w)
{
    const int i = SrFind(*rows, w.x10, w.y10, w.z10);
    if (i >= 0) { if (SrSameRow((*rows)[(size_t)i], w)) return 0; (*rows)[(size_t)i] = w; return 1; }
    if (rows->size() >= (size_t)kSrMaxRows) return -1;
    rows->push_back(w);
    return 1;
}

/* ---- the game: what it knows of one area's record (townpop.h TpKeep's rule) and the rows it changed that are not stored yet ---- */
struct SrKeep
{
    int haveAcc; SpotRec acc;        /* the last record the world server accepted or sent */
    int inflight; long long stamp;   /* a write in flight and its stamp (its echo names it) */
    SpotRec sent;                    /* the write in flight */
    int refused; unsigned int floorGen;   /* a refusal named the stored generation floorGen: the next write is floorGen + 1 */
    int waiting;                     /* refused: no write until a record arrives or a new link */
    int mapWait;                     /* refused as not the holder while this game holds the area here: no write until an area map names
                                        this game the holder (SrOnMapEvent) or a new link */
    int refuseSaid;                  /* a not-holder refusal of this area was logged; the next ones are counted until a write is stored */
    std::vector<SrRow> pend;         /* this game's changed rows the world server has not stored yet */
    SrKeep() : haveAcc(0), inflight(0), stamp(0), refused(0), floorGen(0), waiting(0), mapWait(0), refuseSaid(0) {}
};
/* the rows this game holds as the area's: the accepted record's, with this game's changed rows over them */
inline std::vector<SrRow> SrWorking(const SrKeep& k)
{
    std::vector<SrRow> rows;
    if (k.haveAcc != 0) rows = k.acc.rows;
    for (size_t i = 0; i < k.pend.size(); ++i) SrSetRow(&rows, k.pend[i]);
    return rows;
}
/* the row this game holds for one mark (a changed row first, else the accepted record's); 0 = none */
inline const SrRow* SrRowOf(const SrKeep& k, int x10, int y10, int z10)
{
    int i = SrFind(k.pend, x10, y10, z10);
    if (i >= 0) return &k.pend[(size_t)i];
    if (k.haveAcc == 0) return 0;
    i = SrFind(k.acc.rows, x10, y10, z10);
    return i >= 0 ? &k.acc.rows[(size_t)i] : 0;
}
inline unsigned int SrNextGen(const SrKeep& k)
{
    const unsigned int base = (k.refused != 0) ? k.floorGen : (k.haveAcc != 0 ? k.acc.generation : 0u);
    return base + 1u;
}
/* 1 = a changed row may be written: one that waits for no taker's record */
inline int SrRowsReady(const SrKeep& k)
{
    for (size_t i = 0; i < k.pend.size(); ++i) if (k.pend[i].wait == 0u) return 1;
    return 0;
}
/* 1 = a changed row still waits under that number (0: it was written over by a later event at its spot, or dropped) */
inline int SrRowWaits(const SrKeep& k, unsigned int wait)
{
    if (wait == 0u) return 0;
    for (size_t i = 0; i < k.pend.size(); ++i) if (k.pend[i].wait == wait) return 1;
    return 0;
}
/* that wait is over: its row may be written. The number of rows freed */
inline int SrRowRelease(SrKeep* k, unsigned int wait)
{
    int n = 0;
    if (wait == 0u) return 0;
    for (size_t i = 0; i < k->pend.size(); ++i) if (k->pend[i].wait == wait) { k->pend[i].wait = 0u; ++n; }
    return n;
}
/* 1 = write now: rows that wait for no taker's record are owed, nothing is in flight and no refusal waits (for a record, or for an area
   map naming this game) */
inline int SrWriteDue(const SrKeep& k) { return (SrRowsReady(k) != 0 && k.inflight == 0 && k.waiting == 0 && k.mapWait == 0) ? 1 : 0; }
inline SpotRec SrNextRecord(const SrKeep& k, int writerSlot, int sx, int sy)
{
    SpotRec r;
    r.generation = SrNextGen(k); r.writerSlot = writerSlot; r.sx = sx; r.sy = sy;
    if (k.haveAcc != 0) r.rows = k.acc.rows;
    for (size_t i = 0; i < k.pend.size(); ++i) if (k.pend[i].wait == 0u) SrSetRow(&r.rows, k.pend[i]);   /* a waiting row stays out: the stored row of its spot goes along as it is */
    return r;
}
inline void SrOnWrite(SrKeep* k, const SpotRec& sent, long long stamp) { k->inflight = 1; k->stamp = stamp; k->sent = sent; k->waiting = 0; }
/* the world server stored this game's write sent with `stamp`: it is the accepted record; a changed row it carries is stored */
inline void SrOnEcho(SrKeep* k, long long stamp)
{
    if (k->inflight == 0 || stamp != k->stamp) return;
    k->haveAcc = 1; k->acc = k->sent; k->inflight = 0; k->refused = 0; k->mapWait = 0; k->refuseSaid = 0;
    std::vector<SrRow> left;
    for (size_t i = 0; i < k->pend.size(); ++i)
    {
        const int j = SrFind(k->acc.rows, k->pend[i].x10, k->pend[i].y10, k->pend[i].z10);
        if (j < 0 || !SrSameRow(k->acc.rows[(size_t)j], k->pend[i])) left.push_back(k->pend[i]);
    }
    k->pend.swap(left);
}
/* the world server refused this game's write. Not the holder (kBrRefuseWriter / kBrRefuseNotWriter): while this game still holds the
   area here (stillHolder 1: the world server's area map had not caught up) the rows stay owed and wait for the next area map that names
   this game the holder (SrOnMapEvent), never retried on a timer; else they are dropped - the area's holder decides its spots. Otherwise the rows stay owed, the
   next write is storedGen + 1, and it waits for the stored record the refusal names (storedGen != 0) - townpop.h TpRefuseWaits. */
inline void SrOnRefuse(SrKeep* k, int why, unsigned int storedGen, int stillHolder = 0)
{
    k->inflight = 0;
    const int notHolder = (why == coopbrec::kBrRefuseWriter || why == coopbrec::kBrRefuseNotWriter) ? 1 : 0;
    if (notHolder != 0 && stillHolder == 0) k->pend.clear();
    k->mapWait = (notHolder != 0 && stillHolder != 0) ? 1 : 0;
    if (why != coopbrec::kBrRefuseHeld) { k->refused = 1; k->floorGen = storedGen; }
    k->waiting = (why != coopbrec::kBrRefuseHeld && notHolder == 0 && storedGen != 0u) ? 1 : 0;
}
/* an area map arrived (store.cpp, each applied map): rows waiting on a not-holder refusal - holderHere 1 (the map names this game the
   area's firm holder): the wait ends, 1 = write them now; 0 (another game holds it): the rows are dropped, the holder decides its spots;
   -1 (not known yet): they keep waiting for the next map. 0 = nothing to write */
inline int SrOnMapEvent(SrKeep* k, int holderHere)
{
    if (k == 0 || k->mapWait == 0) return 0;
    if (holderHere < 0) return 0;
    k->mapWait = 0;
    if (holderHere == 0) { k->pend.clear(); return 0; }
    return SrWriteDue(*k);
}
/* a refusal's log line: a not-holder refusal (kBrRefuseWriter / kBrRefuseNotWriter) is logged once per area until a write of it is
   stored (SrOnEcho), the rest counted; any other refusal is logged each time. 1 = log it */
inline int SrRefuseLogDue(SrKeep* k, int why)
{
    const int notHolder = (why == coopbrec::kBrRefuseWriter || why == coopbrec::kBrRefuseNotWriter) ? 1 : 0;
    if (k == 0 || notHolder == 0) return 1;
    if (k->refuseSaid != 0) return 0;
    k->refuseSaid = 1;
    return 1;
}
/* the retry at a spot update in the area: rows owed, nothing in flight, no wait, and at least kSrRetryGapMs since the last try (a send
   that found no link; a not-holder refusal waits for an area map instead - SrWriteDue) */
const unsigned int kSrRetryGapMs = 2000u;
inline int SrRetryDue(const SrKeep& k, unsigned int sinceTryMs) { return (SrWriteDue(k) != 0 && sinceTryMs >= kSrRetryGapMs) ? 1 : 0; }
/* a new link (its WELCOME): a write sent before the link dropped may never be answered - it counts as not stored; its rows stay owed */
inline int SrOnLinkNew(SrKeep* k)
{
    k->waiting = 0; k->mapWait = 0;
    if (k->inflight == 0) return 0;
    k->inflight = 0;
    return 1;
}
/* a record from the world server: taken when newer than the accepted one (or at its generation from another writer), or when it is the
   stored record a refusal named. 1 = taken. */
inline int SrOnArrive(SrKeep* k, const SpotRec& r)
{
    const int named = (k->refused != 0 && r.generation == k->floorGen) ? 1 : 0;
    if (named == 0 && k->haveAcc != 0
        && (r.generation < k->acc.generation || (r.generation == k->acc.generation && r.writerSlot == k->acc.writerSlot))) return 0;
    k->haveAcc = 1; k->acc = r; k->refused = 0; k->waiting = 0;
    return 1;
}

/* ---- THE TAKER'S RECORD ---- */
/* The own squad record of the character that took a spot's item. need: a write number handed out after the pick, so every record of the
   squad made later has a larger one and holds the item. confirmed: the highest write number of that squad's record the world server
   confirmed (0 = none). skipAt / skipRef: the squad's last write left out because its bytes were those of the record numbered skipRef,
   and the last write number handed out by then (0 / 0 = none): at or past need, that record holds the item already. */
struct SrBag { unsigned long long need, confirmed, skipAt, skipRef; SrBag() : need(0), confirmed(0), skipAt(0), skipRef(0) {} };
/* 1 = the world server holds a record of the squad made after the pick */
inline int SrBagStored(const SrBag& b)
{
    if (b.need == 0 || b.confirmed == 0) return 0;
    if (b.confirmed > b.need) return 1;
    return (b.skipRef != 0 && b.skipAt >= b.need && b.confirmed >= b.skipRef) ? 1 : 0;
}
/* Another squad this game writes. wrote: the stamp of its first whole write made from the live squad after the pick (0 = none yet). A
   squad's stamps only rise, but one can lie ahead of the clock (two writes in one second), so the clock at the pick says nothing: a write
   counts because it was made after the pick, and an answer because it names that write or a later one. */
inline void SrSquadWrote(long long* wrote, long long stamp) { if (*wrote == 0) *wrote = stamp; }
inline int SrSquadStored(long long wrote, long long storedStamp) { return (wrote != 0 && storedStamp >= wrote) ? 1 : 0; }

/* ---- AN ITEM A SPOT WAS RESTORED WITH (the area's file, the spot's load-from-save) AGAINST THE RECORD ---- */
/* The facts of one judgement. linked / recordsIn: this game is linked to a world server and that server's records of the spot's area are
   in. holder: 1 this game is the area's firm holder, 0 another game holds it, -1 not known. held: 1 the spot still holds the very item it
   was restored with and that item lies there, 0 it does not (taken, gone, another item), -1 it is the spot's but does not lie there yet.
   rowState: the record's row of the spot (-1 none). rowRefill: that row's refill time, sharedNow: the hour now, both on the world server's
   clock. localNow: this game's clock (each < 0 = not known). fileRefill: the refill time the spot was restored with. */
struct SrShelf
{
    int linked, recordsIn, holder, held, rowState;
    double rowRefill, sharedNow, localNow;
    float fileRefill;
    SrShelf() : linked(0), recordsIn(0), holder(-1), held(-1), rowState(-1), rowRefill(0.0), sharedNow(-1.0), localNow(-1.0), fileRefill(0.0f) {}
};
const int kSrShelfWait = 0, kSrShelfRemove = 1, kSrShelfNotHeld = 2, kSrShelfNoRow = 3, kSrShelfFilled = 4, kSrShelfDue = 5, kSrShelfNewerFile = 6;
const double kSrFileSlackHours = 0.5;   /* the file's refill time against the row's: two clocks' drift and a float's rounding; a tie keeps the item */
/* kSrShelfWait = a fact is not known yet, or another game holds the area: asked again at the spot's next update, nothing removed. kSrShelfRemove = the item was taken after
   the area's file was saved: the row says the spot is empty until a time more than kSrFloorSlackHours away, and the file is older than that
   emptying. Anything else keeps the item for good:
   - kSrShelfDue: the spot may fill by now, so the item may be the refill of a holder whose 'filled' write never arrived;
   - kSrShelfNewerFile: the engine draws a spot's refill time when the spot empties, keeps it on the spot while the next item lies there and
     saves it with the item. A restored refill time that is the row's (or later) proves the file was saved AFTER the emptying the row names,
     so its item came later - whatever the clock says now (a clock set back) and whoever made the item (a roll no row was written for). */
inline int SrShelfDecide(const SrShelf& s)
{
    if (s.held == 0) return kSrShelfNotHeld;
    if (s.linked == 0 || s.recordsIn == 0 || s.holder != 1 || s.held < 0) return kSrShelfWait;
    if (s.rowState < 0) return kSrShelfNoRow;
    if (s.rowState != (int)kSrEmpty) return kSrShelfFilled;
    double rowLocal = 0.0;
    if (SrToLocal(s.rowRefill, s.localNow, s.sharedNow, &rowLocal) == 0) return kSrShelfWait;
    if (!(s.rowRefill - s.sharedNow > kSrFloorSlackHours)) return kSrShelfDue;
    /* the file's time was written on its writer's clock: compared with the row's on either clock, the earlier of the two decides */
    const double emptiedUntil = (rowLocal < s.rowRefill) ? rowLocal : s.rowRefill;
    if (!((double)s.fileRefill < emptiedUntil - kSrFileSlackHours)) return kSrShelfNewerFile;
    return kSrShelfRemove;
}
/* the spots restored with an item and not judged yet: spot -> the item's hand words, the refill time it was restored with and the spot's
   area (sx * 64 + sy, -1 not known). The spot's address is the key and is compared only; a new restore at that address replaces the row. */
struct SrRestored { unsigned int hand[5]; float fileRefill; int area; SrRestored() : fileRefill(0.0f), area(-1) { for (int i = 0; i < 5; ++i) hand[i] = 0u; } };
typedef std::map<const void*, SrRestored> SrRestoredMap;
const size_t kSrRestoredCap = 8192;
/* 1 = noted, 0 = the list is full (that spot is never judged: its item stays) */
inline int SrRestoredNote(SrRestoredMap* m, const void* spot, const SrRestored& q)
{
    if (m->size() >= kSrRestoredCap && m->find(spot) == m->end()) return 0;
    (*m)[spot] = q;
    return 1;
}
inline const SrRestored* SrRestoredFind(const SrRestoredMap& m, const void* spot)
{
    const SrRestoredMap::const_iterator f = m.find(spot);
    return f == m.end() ? 0 : &f->second;
}
/* the area was unloaded: its spots are gone, and come back through a new restore. The number of rows dropped */
inline int SrRestoredAway(SrRestoredMap* m, int area)
{
    int n = 0;
    if (area < 0) return 0;
    for (SrRestoredMap::iterator i = m->begin(); i != m->end(); ) { if (i->second.area == area) { m->erase(i++); ++n; } else ++i; }
    return n;
}
/* JUDGED ONCE: any answer but kSrShelfWait ends the spot's row. 1 = ended */
inline int SrRestoredEnd(SrRestoredMap* m, const void* spot, int decision)
{
    if (decision == kSrShelfWait) return 0;
    m->erase(spot);
    return 1;
}

}   /* namespace spotrec */

#pragma once
/* src/common/townpop.h - ONE TOWN'S OR NEST'S POPULATION STATE AS ONE WORLD-SERVER RECORD (T-1590 piece 1, design A; F2530), and
 * the pure rules it follows. Each town and nest keeps a population keeper (Town+0xE0) whose values change in play and are saved
 * only in each player's own save: two resident groups, each with a target that grows towards a cap (save keys pop / popd and
 * pop2 / popd2), the dead and started marks (ded / started), the time of death (tod, Town+0x140) and the artifact list the
 * engine empties once it has handed the artifacts out (Town+0x238 = 0, 0x931A90). This record holds the world's copy of them, so a
 * crash, a restart or a new joiner gets the world's state instead of one save's old copy. The world server's record always wins;
 * the save is only a backup, used while the world server holds no record for the town.
 *
 * One record per town or nest, id `townpop.<sx>.<sy>.<sid>`: the same town name the town clock record uses (towntime.h) - sx / sy
 * the town's OWN area square (0..63, from the town's position; it never moves), sid the town's string id. The square is part of the
 * name only so the world server can find the game that holds the town's area; one record names one town, never an area. The
 * record's bytes (the `.platoon` file on the world server, message 28 RECORD on the wire), little-endian:
 *
 *   u32 marker 'TPP1' | u32 format (kTpFormat) | u32 generation | i32 writer slot | i32 sx | i32 sy | u32 length + sid (1..kTpSidMax
 *   bytes, no control byte) | f32 pop (group 1 target) | i32 popd (group 1 cap) | f32 pop2 (group 2 target) | i32 popd2 (group 2
 *   cap) | u32 flags (kTpFlagDead, kTpFlagStarted, kTpFlagArtifactsOut; no other bit) | f64 tod (the in-game hour of death, as the
 *   engine keeps it). Nothing follows.
 *
 * A record that is cut short, carries an unknown marker, format or flag bit, an area square out of 0..63, a bad sid, a target or
 * hour that is not a finite number in range, a cap out of 0..kTpPeopleMax, or bytes after the last field DECODES TO REFUSED.
 *
 * THE WORLD SERVER'S RULE (TownPopJudgeWrite, townverwire.h TvJudgeWrite's shape): a write is taken only from the game the area map
 * names as the holder of the town's area, naming that game as its writer, and only at the stored generation + 1 (1 when nothing is
 * stored); the very same bytes at the stored generation are a harmless repeat (nothing written). Any other write is refused with
 * boxrec.h's BOX_REFUSE, and a refusal for the holder or the generation is also answered with the stored record. Never removed.
 *
 * THE GAME'S RULE: every game LAYS the accepted record over its own values once the world server's records of the town's area are
 * in (a new load, a newer record), leaving the engine's growth stamps alone so counted growth time is kept; a game holding a record
 * that says the artifacts were handed out skips the engine's hand-out and leaves the list empty, and a linked game whose records of
 * the area are not in yet holds the hand-out until they are. Only the holder WRITES, at engine events, and
 * only when a whole person, a cap, a mark, the hour of death or the artifact state changed.
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "boxrec.h"   /* the byte helpers and the refusal reasons the record shares */

namespace townpop {

const unsigned int kProtocol = 232;   /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. */
const unsigned int kTpMarker = 0x31505054u;    /* 'T','P','P','1' little-endian */
const unsigned int kTpFormat = 1u;
const unsigned int kTpSidMax = 96u;
const unsigned int kTpMaxBytes = 512u;
const int kTpPeopleMax = 100000;               /* a target or cap above this is not a population */
const double kTpHoursMax = 1e9;
const unsigned int kTpFlagDead = 1u, kTpFlagStarted = 2u, kTpFlagArtifactsOut = 4u, kTpFlagsAll = 7u;

/* decode results: anything but kTpOk is a refused record */
const int kTpOk = 0, kTpShort = 1, kTpBadMarker = 2, kTpBadFormat = 3, kTpBadRecord = 4, kTpTrailing = 5, kTpTooBig = 6;

/* the population values the record carries, as read from (or laid on) one town */
struct TpVals
{
    float pop, pop2;          /* group 1 / group 2 target (people, grows towards the cap) */
    int popd, popd2;          /* group 1 / group 2 cap */
    int dead, started, artifactsOut;
    double tod;               /* the in-game hour of death (Town+0x140) */
    TpVals() : pop(0.0f), pop2(0.0f), popd(0), popd2(0), dead(0), started(0), artifactsOut(0), tod(0.0) {}
};

struct TownPopRec
{
    unsigned int generation;
    int writerSlot;
    int sx, sy;
    std::string sid;
    TpVals v;
    TownPopRec() : generation(0), writerSlot(0), sx(0), sy(0) {}
};

/* ---- the id ---- */
inline bool TpSidOk(const std::string& s)
{
    if (s.empty() || s.size() > kTpSidMax) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7F) return false;
    return true;
}
inline bool TpSquareOk(int v) { return v >= 0 && v <= 63; }
/* "" when the square or the sid is not valid */
inline std::string MakeTownPopId(int sx, int sy, const std::string& sid)
{
    if (!TpSquareOk(sx) || !TpSquareOk(sy) || !TpSidOk(sid)) return std::string();
    char b[32];
    std::sprintf(b, "townpop.%d.%d.", sx, sy);
    return std::string(b) + sid;
}
/* any spelling of the prefix counts (file names ignore case); only the spelling MakeTownPopId makes parses */
inline bool IsTownPopId(const std::string& id)
{
    static const char kPrefix[] = "townpop.";
    if (id.size() < 8) return false;
    for (size_t i = 0; i < 8; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
/* 1 = exactly a spelling MakeTownPopId makes (its square and sid into the pointers that are not 0); 0 = not a town population id */
inline int TownPopIdParse(const std::string& id, int* sx, int* sy, std::string* sid)
{
    if (id.size() < 8 || id.compare(0, 8, "townpop.") != 0) return 0;
    size_t at = 8;
    int v[2] = { 0, 0 };
    for (int k = 0; k < 2; ++k)
    {
        const size_t s = at;
        int n = 0;
        while (at < id.size() && id[at] >= '0' && id[at] <= '9' && at - s < 2) { n = n * 10 + (id[at] - '0'); ++at; }
        if (at == s || at >= id.size() || id[at] != '.') return 0;
        v[k] = n;
        ++at;
    }
    const std::string rest = id.substr(at);
    if (MakeTownPopId(v[0], v[1], rest) != id) return 0;   /* no leading zero, square in range, sid valid */
    if (sx) *sx = v[0];
    if (sy) *sy = v[1];
    if (sid) *sid = rest;
    return 1;
}

/* ---- validity and bytes ---- */
inline bool TpTargetOk(float f) { return f == f && f >= 0.0f && f <= (float)kTpPeopleMax; }
inline bool TpCapOk(int c) { return c >= 0 && c <= kTpPeopleMax; }
inline bool TpHourOk(double h) { return h == h && h >= -kTpHoursMax && h <= kTpHoursMax; }
inline bool TpValsOk(const TpVals& v)
{
    return TpTargetOk(v.pop) && TpTargetOk(v.pop2) && TpCapOk(v.popd) && TpCapOk(v.popd2) && TpHourOk(v.tod)
        && (v.dead == 0 || v.dead == 1) && (v.started == 0 || v.started == 1) && (v.artifactsOut == 0 || v.artifactsOut == 1);
}
inline bool TownPopRecValid(const TownPopRec& r)
{
    return coopbrec::BrSlotOk(r.writerSlot) && !MakeTownPopId(r.sx, r.sy, r.sid).empty() && TpValsOk(r.v);
}
inline unsigned int TpFlagsOf(const TpVals& v)
{
    return (v.dead != 0 ? kTpFlagDead : 0u) | (v.started != 0 ? kTpFlagStarted : 0u) | (v.artifactsOut != 0 ? kTpFlagArtifactsOut : 0u);
}
inline void TpPutF32(std::vector<char>* b, float f) { unsigned int u = 0; std::memcpy(&u, &f, 4); coopbrec::BrPutU32(b, u); }
inline void TpPutF64(std::vector<char>* b, double d) { unsigned long long u = 0; std::memcpy(&u, &d, 8); coopbrec::BrPutU64(b, u); }
/* false = nothing written (*out emptied): the record breaks TownPopRecValid */
inline bool EncodeTownPopRec(std::vector<char>* out, const TownPopRec& r)
{
    if (out == 0) return false;
    out->clear();
    if (!TownPopRecValid(r)) return false;
    coopbrec::BrPutU32(out, kTpMarker);
    coopbrec::BrPutU32(out, kTpFormat);
    coopbrec::BrPutU32(out, r.generation);
    coopbrec::BrPutU32(out, (unsigned int)r.writerSlot);
    coopbrec::BrPutU32(out, (unsigned int)r.sx);
    coopbrec::BrPutU32(out, (unsigned int)r.sy);
    coopbrec::BrPutStr(out, r.sid);
    TpPutF32(out, r.v.pop);
    coopbrec::BrPutU32(out, (unsigned int)r.v.popd);
    TpPutF32(out, r.v.pop2);
    coopbrec::BrPutU32(out, (unsigned int)r.v.popd2);
    coopbrec::BrPutU32(out, TpFlagsOf(r.v));
    TpPutF64(out, r.v.tod);
    return true;
}
/* kTpOk: *out holds the record; anything else: refused, *out untouched */
inline int DecodeTownPopRec(const char* p, size_t size, TownPopRec* out)
{
    if (p == 0 || size < 8u) return kTpShort;
    if (size > (size_t)kTpMaxBytes) return kTpTooBig;
    size_t off = 0;
    unsigned int marker = 0, format = 0;
    TownPopRec r;
    coopbrec::BrGet4(p, size, &off, &marker);
    if (marker != kTpMarker) return kTpBadMarker;
    coopbrec::BrGet4(p, size, &off, &format);
    if (format != kTpFormat) return kTpBadFormat;
    if (!coopbrec::BrGet4(p, size, &off, &r.generation) || !coopbrec::BrGet4(p, size, &off, &r.writerSlot)
        || !coopbrec::BrGet4(p, size, &off, &r.sx) || !coopbrec::BrGet4(p, size, &off, &r.sy))
        return kTpShort;
    unsigned int len = 0;
    if (!coopbrec::BrGet4(p, size, &off, &len)) return kTpShort;
    if (len == 0 || len > kTpSidMax) return kTpBadRecord;
    if (size - off < (size_t)len) return kTpShort;
    r.sid.assign(p + off, len);
    off += len;
    unsigned int flags = 0;
    unsigned long long tod = 0;
    if (!coopbrec::BrGet4(p, size, &off, &r.v.pop) || !coopbrec::BrGet4(p, size, &off, &r.v.popd)
        || !coopbrec::BrGet4(p, size, &off, &r.v.pop2) || !coopbrec::BrGet4(p, size, &off, &r.v.popd2)
        || !coopbrec::BrGet4(p, size, &off, &flags) || !coopbrec::BrGet8(p, size, &off, &tod))
        return kTpShort;
    if (off != size) return kTpTrailing;
    if ((flags & ~kTpFlagsAll) != 0) return kTpBadRecord;
    r.v.dead = (flags & kTpFlagDead) != 0 ? 1 : 0;
    r.v.started = (flags & kTpFlagStarted) != 0 ? 1 : 0;
    r.v.artifactsOut = (flags & kTpFlagArtifactsOut) != 0 ? 1 : 0;
    std::memcpy(&r.v.tod, &tod, 8);
    if (!TownPopRecValid(r)) return kTpBadRecord;
    if (out) *out = r;
    return kTpOk;
}
inline const char* TownPopDecodeWhy(int why)
{
    return why == kTpOk ? "ok" : why == kTpShort ? "cut short" : why == kTpBadMarker ? "not a town population record (wrong marker)"
         : why == kTpBadFormat ? "an unknown format" : why == kTpBadRecord ? "a field out of range" : why == kTpTrailing ? "bytes after the last field"
         : why == kTpTooBig ? "larger than the byte cap" : "malformed";
}

/* ---- the world server ---- */
/* One write of town population record `id` from slot senderSlot; holderSlot: the slot the area map names as the holder of the id's
   area (-1 nobody); exists / storedGen: a stored record and its generation; sameBytes: the bytes equal the stored file.
   coopbrec::kBrAccept, kBrRepeat (nothing to write) or a refusal reason. *out (when not 0) gets the decoded record when it read. */
inline int TownPopJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int holderSlot, int exists,
                             unsigned int storedGen, int sameBytes, TownPopRec* out)
{
    if (TownPopIdParse(id, 0, 0, 0) == 0) return coopbrec::kBrRefuseBadId;
    TownPopRec r;
    if (DecodeTownPopRec(p, size, &r) != kTpOk) return coopbrec::kBrRefuseUnreadable;
    if (out != 0) *out = r;
    if (MakeTownPopId(r.sx, r.sy, r.sid) != id) return coopbrec::kBrRefuseWrongBox;
    if (senderSlot < 0 || r.writerSlot != senderSlot) return coopbrec::kBrRefuseWriter;
    if (holderSlot < 0 || senderSlot != holderSlot) return coopbrec::kBrRefuseNotWriter;
    const unsigned int base = (exists != 0) ? storedGen : 0u;
    if (exists != 0 && r.generation == storedGen && sameBytes != 0) return coopbrec::kBrRepeat;
    if (r.generation == base + 1u) return coopbrec::kBrAccept;
    if (r.generation < base) return coopbrec::kBrRefuseOlder;
    if (r.generation == base) return coopbrec::kBrRefuseSameGen;
    return coopbrec::kBrRefuseNotNext;
}
/* 1 = a refusal of a well-formed write (it decoded): the world server answers it with its stored record when it can send one, and
   names that record's generation in BOX_REFUSE's stored-generation field; it puts 0 there ("none stored", records start at 1)
   when it sends none - re-check fold LOW 6, no new message. 0 = the write did not decode (bad id, unreadable, empty): nothing is
   sent. */
inline int TpRefusalSendsStored(int why)
{
    return (why == coopbrec::kBrRefuseWrongBox || why == coopbrec::kBrRefuseWriter || why == coopbrec::kBrRefuseNotWriter
            || why == coopbrec::kBrRefuseOlder || why == coopbrec::kBrRefuseSameGen || why == coopbrec::kBrRefuseNotNext) ? 1 : 0;
}
/* the stored generation the world server names in its refusal: the stored one when it sends that record with it, else 0 */
inline unsigned int TpRefusalNamedGen(int why, int sendsRecord, unsigned int storedGen)
{
    return (TpRefusalSendsStored(why) != 0 && sendsRecord != 0) ? storedGen : 0u;
}
/* THE GAME after a refusal: 1 = wait (no write, no lay) - for the stored record the refusal named (storedGen != 0), or, for a write
   that did not decode (a defect here), until a new link; 0 = "none stored": write again at the next event, at generation 1; or the
   stored file could not be read (kBrRefuseHeld, nothing was judged): write again at the next event, at the generation it had. */
inline int TpRefuseWaits(int why, unsigned int storedGen)
{
    if (why == coopbrec::kBrRefuseHeld) return 0;
    if (TpRefusalSendsStored(why) == 0) return 1;
    return storedGen != 0u ? 1 : 0;
}
/* WHAT A STORED FILE SAYS, read once after a restart (fileprobe.h's three answers), for the town population and town price records:
   kTpStoredNone = no file, or a file that does not decode; kTpStoredYes = a record that decodes; kTpStoredUnknown = the file is
   there and could not be read now (held by another program, a short or failed read). Only None and Yes are kept (TpStoredCaches);
   Unknown is asked again at the next write, and that write is refused with no stored copy (kBrRefuseHeld), so its writer writes
   again at the town's next event. */
const int kTpStoredNone = 0, kTpStoredYes = 1, kTpStoredUnknown = -1;
inline int TpStoredVerdict(int fileAbsent, int fileReadable, int decodes)
{
    if (fileAbsent != 0) return kTpStoredNone;
    if (fileReadable == 0) return kTpStoredUnknown;
    return (decodes != 0) ? kTpStoredYes : kTpStoredNone;
}
inline int TpStoredCaches(int verdict) { return (verdict == kTpStoredUnknown) ? 0 : 1; }

/* ---- the game: what it knows (the accepted record apart from the one in flight) ---- */
struct TpKeep
{
    int haveAcc; TownPopRec acc;     /* the last record the world server accepted or sent */
    int have; TownPopRec r;          /* the working record: acc, or this game's write in flight */
    int inflight; long long stamp;   /* a write in flight and its stamp (its echo names it) */
    int refused; unsigned int floorGen;   /* a refusal named the stored generation floorGen: the next write is floorGen + 1 */
    int waiting;                     /* refused: no write and no lay until a record arrives or a new link (review LOW 6) */
    unsigned int sentGen;            /* the highest generation this game has sent (lowered only by a record a refusal named) */
    TpKeep() : haveAcc(0), have(0), inflight(0), stamp(0), refused(0), floorGen(0), waiting(0), sentGen(0) {}
};
/* the generation of this game's next write: the stored generation a refusal named + 1, else the accepted one + 1 (1 when none) */
inline unsigned int TpNextGen(const TpKeep& k)
{
    const unsigned int base = (k.refused != 0) ? k.floorGen : (k.haveAcc != 0 ? k.acc.generation : 0u);
    return base + 1u;
}
inline void TpOnWrite(TpKeep* k, const TownPopRec& sent, long long stamp)
{
    k->have = 1; k->r = sent; k->inflight = 1; k->stamp = stamp; k->waiting = 0;
    if (sent.generation > k->sentGen) k->sentGen = sent.generation;
}
/* the world server stored this game's write sent with `stamp` */
inline void TpOnEcho(TpKeep* k, long long stamp)
{
    if (k->inflight == 0 || stamp != k->stamp) return;
    k->haveAcc = 1; k->acc = k->r; k->inflight = 0; k->refused = 0;
}
/* the world server refused this game's write: back to the accepted record; the next write is storedGen + 1, and nothing is written
   or laid until a record arrives (the stored one, sent with a holder / generation refusal) or a new link */
inline void TpOnRefuse(TpKeep* k, unsigned int storedGen, int why = coopbrec::kBrRefuseOlder)
{
    if (why != coopbrec::kBrRefuseHeld) { k->refused = 1; k->floorGen = storedGen; }   /* a held-file refusal names no stored generation */
    k->waiting = TpRefuseWaits(why, storedGen);
    k->inflight = 0;
    k->have = k->haveAcc;
    if (k->haveAcc != 0) k->r = k->acc;
}
/* a new link (its WELCOME): a write sent before the link dropped may never be answered - it counts as not stored (re-check fold A):
   back to the accepted record, and the highest generation sent goes back to it, so the next record that arrives is laid (the
   server always wins) and the holder writes again from what is laid; a refusal's wait ends. 1 = a write in flight was given up. */
inline int TpOnLinkNew(TpKeep* k)
{
    k->waiting = 0;
    k->sentGen = (k->haveAcc != 0) ? k->acc.generation : 0u;
    if (k->inflight == 0) return 0;
    k->inflight = 0;
    k->have = k->haveAcc;
    if (k->haveAcc != 0) k->r = k->acc;
    return 1;
}
/* a record from the world server (stored there): taken as the accepted record when newer (or at the accepted generation from
   another writer), or when it is the stored record a refusal named (the server's copy wins, even when lower than what this game
   sent); the working one unless this game's own newer write is in flight. 1 = taken. */
inline int TpOnArrive(TpKeep* k, const TownPopRec& r)
{
    const int named = (k->refused != 0 && r.generation == k->floorGen) ? 1 : 0;
    if (named == 0 && k->haveAcc != 0
        && (r.generation < k->acc.generation || (r.generation == k->acc.generation && r.writerSlot == k->acc.writerSlot))) return 0;
    k->haveAcc = 1; k->acc = r; k->refused = 0; k->waiting = 0;
    if (named != 0) k->sentGen = r.generation;
    if (k->inflight == 0 || r.generation >= k->r.generation) { k->inflight = 0; k->have = 1; k->r = r; }
    return 1;
}

/* ---- the game's decisions ---- */
/* 1 = something the record carries differs between the record and the town: a whole person in either group (the targets are
   compared rounded down - the engine makes a person only when the rounded-down target passes the living count, 0x8F8740), a cap,
   a mark, the hour of death or the artifact state. A fraction of growth alone is never a change. */
inline int TpChanged(const TpVals& rec, const TpVals& now)
{
    if (std::floor(rec.pop) != std::floor(now.pop) || std::floor(rec.pop2) != std::floor(now.pop2)) return 1;
    if (rec.popd != now.popd || rec.popd2 != now.popd2) return 1;
    if (rec.dead != now.dead || rec.started != now.started || rec.artifactsOut != now.artifactsOut) return 1;
    return (rec.tod != now.tod) ? 1 : 0;
}
/* What this game has laid on (or written from) a town: the town object and the record. Emptied with the world (towngen.cpp). */
struct TpLaid
{
    const void* town; unsigned int gen; int writer;
    TpLaid() : town(0), gen(0), writer(-1) {}
};
/* THE LAY DECISION, on every game: 1 = lay the accepted record over the town's values now. Only once the world server's records of
   the town's area are in (recordsIn); never while this game's write is in flight or a refusal's wait lasts; never a record older
   than this game's own write that this town object still carries (review HIGH 1: the holder's unconfirmed change is not undone);
   then whenever the accepted record is not the one already on this town object (a new load, a newer record) - or forced (the
   engine's resident step just raised a non-holder's cap and target). */
inline int TpLayDecide(const TpKeep& k, const TpLaid& laid, const void* town, int recordsIn, int force)
{
    if (k.haveAcc == 0 || recordsIn == 0 || town == 0) return 0;
    if (k.inflight != 0 || k.waiting != 0) return 0;
    if (k.acc.generation < k.sentGen && laid.town == town) return 0;
    if (force != 0) return 1;
    return (laid.town != town || laid.gen != k.acc.generation || laid.writer != k.acc.writerSlot) ? 1 : 0;
}
/* THE WRITE DECISION, on the holder only: 1 = write the town's values as the next record. Only the holder (held), only once the
   records are in and the town carries the accepted record or this game's own write (current), never while a write is in flight
   or a refusal's wait lasts; a first record when none is known, else only on a change (TpChanged). */
inline int TpWriteDecide(int held, int recordsIn, int current, const TpKeep& k, const TpVals& now)
{
    if (held == 0 || recordsIn == 0 || current == 0 || k.inflight != 0 || k.waiting != 0) return 0;
    if (!TpValsOk(now)) return 0;
    return (k.have == 0 || TpChanged(k.r.v, now) != 0) ? 1 : 0;
}
/* T3397 (the false 'dead'; review fold): THE DEAD MARK THE HOLDER WRITES, decided from the engine's own per-group death fact read
   live at the moment of writing. The engine's keeper byte +8 is set by 0x927440, called from the town update 0x8F7A80 when the
   resident list is empty or no listed group passes the engine's group test 0x7AC7B0 (1.0.68: +0x1F0 declared dead -> not intact;
   else the cached intact byte +0x100) - so also while this game's resident gate holds the residents back after the area loads, and
   while the listed groups are copies another game runs (T3397: dead=1 written, cleared by T-1341 4.5 s later). The real fact is
   the group's own declared-dead byte (Platoon+0x1F0), whoever runs the group:
   - byte clear: 0 (alive, or revived);
   - the list read, at least one group, every listed group declared dead, none unreadable or gone: 1 (a real death);
   - anything else (an empty list - never a death by itself -, a group not declared dead, a list or group unread, a hand that no
     longer resolves): the record's value is kept (recDead when a record is known here, haveRec), so the other values are still
     written; with no record known, -1 - nothing is written (no record is better than a wrong one; the save stays the backup).
   KNOWN LIMIT (Inferred): a town whose dead groups the engine drops from the list before a check-up reads them declared dead is
   recorded as alive; for a town 0x927440 sets no other fact (vt+0x338 is empty for towns - only a nest's 0x92F010 sets tod). */
inline int TpDeadToWrite(int byteDead, int haveRec, int recDead, int listRead, int groups, int declaredDead, int unreadOrGone)
{
    if (byteDead == 0) return 0;
    if (listRead != 0 && groups > 0 && unreadOrGone == 0 && declaredDead == groups) return 1;
    if (haveRec != 0) return recDead != 0 ? 1 : 0;
    return -1;
}
/* 1 = the world's record says the artifacts were handed out */
inline int TpArtifactsSkip(int haveAcc, int recordsIn, int accArtifactsOut)
{
    return (haveAcc != 0 && recordsIn != 0 && accArtifactsOut != 0) ? 1 : 0;
}
/* THE ARTIFACT STEP, on every game, at the engine's hand-out (0x931A90): RUN it as the engine would (no world-server link - nothing
   to ask; or the records are in and none says handed out), SKIP it and leave the list empty (the record says handed out), or HOLD
   it (linked, the area's records not in yet - review MED 3: a joiner's save may still list artifacts the world handed out long
   ago); a held hand-out is asked again at the town's first check-up once the records are in - an engine event, no timer. */
enum { kTpArtRun = 0, kTpArtSkip = 1, kTpArtHold = 2 };
inline int TpArtifactsStep(int linked, int recordsIn, int haveAcc, int accArtifactsOut)
{
    if (linked != 0 && recordsIn == 0) return kTpArtHold;
    return TpArtifactsSkip(haveAcc, recordsIn, accArtifactsOut) != 0 ? kTpArtSkip : kTpArtRun;
}
/* A HELD hand-out at the town's check-up (re-check fold MED 3): 1 = ask again now (through the hook, which decides run / skip /
   hold) - the area's records are in, or the link is lost (it then runs as an unlinked game's: the engine's own hand-out); 0 = keep
   holding. The hold follows the town by its record id, so a replaced town object is asked with the object the check-up has. */
inline int TpArtHeldAskNow(int linked, int recordsIn)
{
    return (linked == 0 || recordsIn != 0) ? 1 : 0;
}
/* The record the holder writes: the town's values, the next generation, this game as the writer. */
inline TownPopRec TpNextRecord(const TpKeep& k, int writerSlot, int sx, int sy, const std::string& sid, const TpVals& now)
{
    TownPopRec n;
    n.generation = TpNextGen(k);
    n.writerSlot = writerSlot;
    n.sx = sx; n.sy = sy; n.sid = sid;
    n.v = now;
    return n;
}

}  // namespace townpop

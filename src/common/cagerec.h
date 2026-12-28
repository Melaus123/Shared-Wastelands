#pragma once
/* src/common/cagerec.h - ONE CAGE'S LOCK AS ONE WORLD-SERVER RECORD (T-860).
 *
 * A cage's lock (locked, broken, level) is a fact of the cage, not of the prisoner sitting in it. It has one source: this record,
 * written only by the game the area map names as the holder of the cage's area, on a real change of the lock (the engine's lock,
 * unlock, pick or break of the cage, the caging's close, a teammate's request the holder took). Every game lays the record's lock onto
 * its own cage as soon as the cage itself is loaded there, with or without anyone in it (T-1552: the box lock road's moment - the
 * cage's area loaded and settled, after the engine's load has written the save's lock, so the record beats the save; CageOnLoad,
 * spawn.cpp CageRecAreaLay at the door road's area event). A record arriving after that load is laid at its arrival; a cage the load
 * cannot find is looked for again by a 1 s scan, and laid meanwhile at the lock watch's first read of someone caged in it (CageOnRead).
 * That scan also reads each laid cage nobody sits in: a lock change there is this game's change (CageEmptyChanged); a cage counts as
 * occupied only while the character last read in it is still read in THAT cage (CageOccupied), and the cage a character leaves - read
 * in another cage or out of every cage - is read once at that read (CageLeftDecide). A world converted from an older folder format
 * carries a marker: its cage records stored before it come marked old, and the host's game rewrites an empty cage's old record once from
 * the cage's saved lock (CageRepairDecide; empty: nobody in it read live, and no sleeping squad's saved person record in it - CageSavedOccupied) - written itself when it holds the area, else sent to the holder as its change. A game that does not hold the area never writes: its change is a request to the holder (BOX_LOCK kind kBlmCage, boxrec.h),
 * kept applied here until the holder's record answers it. The prisoner road's cage lock word is retired (prisonwire.h); shackles
 * stay on it.
 *
 * One record per cage, id `cage.<sx>.<sy>.#<hash>.<x10>.<z10>` - the box record id of the cage's position key (boxrec.h
 * MakeBoxRecId: area square, hashed record name, x and z; no height, as games match a cage by sector, record, x and z) with the
 * prefix `cage.` in place of `box.`. The full key travels in the record, and a record is taken only under the id its key makes. The
 * record's bytes (the `.platoon` file on the world server, message 28 RECORD on the wire), little-endian:
 *
 *   u32 marker 'CAG1' | u32 format (kCrFormat) | u32 flags (kCrFlagSeed: the holder's first record of the cage, from its own live
 *   lock) | u32 generation | i32 writer slot | u32 length + the cage's position key (1..kCrKeyMax bytes, no control byte) |
 *   u8 locked | u8 broken | i32 lock level (0..kCrLevelMax). Nothing follows.
 *
 * A record cut short, with an unknown marker, format or flag, a key that makes no cage id, a byte flag other than 0 or 1, a level out
 * of range or bytes after its last field DECODES TO REFUSED.
 *
 * THE WORLD SERVER'S RULE (CageJudgeWrite, as doorrec.h DoorJudgeWrite): only the holder of the id's area writes, and the record names
 * that game as its writer; a seed is taken only while no record of that id exists (the refused seeder is sent the stored record); any
 * other write carries a generation above the stored one (the very same bytes at the stored generation are a harmless repeat). A
 * removal is taken only from the area's holder. A refusal is boxrec.h's BOX_REFUSE; a taken write is answered with RECORD_SEQ.
 * World-server protocol 147 carries it (a world server of 146 would keep a `cage.` record as a squad's).
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "lostwrite.h"   /* a write whose answer can no longer come */
#include "boxrec.h"   /* the cage id is the box id of its key; the refusal reasons and BOX_REFUSE are shared */

namespace cagerec {

const unsigned int kProtocol = 232;            /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries cage records */


const unsigned int kCrMarker = 0x31474143u;    /* 'C','A','G','1' little-endian */
const unsigned int kCrFormat = 1u;
const unsigned int kCrFlagSeed = 1u;
const unsigned int kCrKeyMax = 255u;           /* fold 1 (L5): the box key's cap (coopbrec::kBrKeyMax) */
const unsigned int kCrMaxBytes = 320u;
const int kCrLevelMax = 100000;
const int kCrMaxSlot = 65535;

/* decode results: anything but kCrOk is a refused record */
const int kCrOk = 0, kCrShort = 1, kCrBadMarker = 2, kCrBadFormat = 3, kCrBadRecord = 4, kCrTrailing = 5, kCrTooBig = 6;

struct CageLock
{
    int locked, broken, level;
    CageLock() : locked(0), broken(0), level(0) {}
    CageLock(int l, int b, int v) : locked(l), broken(b), level(v) {}
};
inline bool CageLockSame(const CageLock& a, const CageLock& b) { return a.locked == b.locked && a.broken == b.broken && a.level == b.level; }
/* the level a cage's lock carries in this record and its decisions: the level of the cage's PIECE record when that knows it (piecerec.h
   flag bit 11 - the owner's roll at the cage's make; a copy made under a stand-in faction holds its own, 0), else the engine's */
inline int CageLevelOfPiece(int liveLevel, int pieceKnown, int pieceLevel) { return pieceKnown != 0 ? pieceLevel : liveLevel; }
inline bool CageLockValid(const CageLock& l)
{
    return (l.locked == 0 || l.locked == 1) && (l.broken == 0 || l.broken == 1) && l.level >= 0 && l.level <= kCrLevelMax;
}

struct CageRec
{
    unsigned int flags, generation;
    int writerSlot;
    std::string key;
    CageLock lock;
    CageRec() : flags(0), generation(0), writerSlot(0) {}
};

/* ---- the id ---- */
inline bool CrKeyOk(const std::string& k)
{
    if (k.empty() || k.size() > (size_t)kCrKeyMax) return false;
    for (size_t i = 0; i < k.size(); ++i) { const unsigned char c = (unsigned char)k[i]; if (c < 0x20 || c == 0x7F) return false; }
    return true;
}
/* the cage id of a cage's position key; "" when the key is not a position key on the grid */
inline std::string MakeCageRecId(const std::string& key)
{
    if (!CrKeyOk(key)) return std::string();
    const std::string b = coopbrec::MakeBoxRecId(key);
    if (b.size() < 5 || b.compare(0, 4, "box.") != 0) return std::string();
    return "cage." + b.substr(4);
}
/* any spelling of the prefix counts (file names ignore case); only the spelling MakeCageRecId makes parses */
inline bool IsCageRecId(const std::string& id)
{
    static const char kPrefix[] = "cage.";
    if (id.size() < 5) return false;
    for (size_t i = 0; i < 5; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
/* 1 = a spelling MakeCageRecId makes (its area square into sx / sy when not 0); 0 = not a cage id */
inline int CageRecIdParse(const std::string& id, int* sx, int* sy)
{
    if (id.size() < 6 || id.compare(0, 5, "cage.") != 0) return 0;
    int a = -1, b = -1;
    int haveY = 0;
    if (coopbrec::BoxRecIdParse("box." + id.substr(5), &a, &b, 0, 0, 0, 0, &haveY) == 0 || haveY != 0) return 0;
    if (sx) *sx = a;
    if (sy) *sy = b;
    return 1;
}
/* the plugin's area index of a cage id's area square (sx * 64 + sy); -1 not a cage id */
inline int CageRecIdArea(const std::string& id)
{
    int sx = -1, sy = -1;
    if (CageRecIdParse(id, &sx, &sy) == 0 || sx < 0 || sx > 63 || sy < 0 || sy > 63) return -1;
    return sx * 64 + sy;
}

/* ---- validity and bytes ---- */
inline bool CageRecValid(const CageRec& r)
{
    return (r.flags & ~kCrFlagSeed) == 0 && r.writerSlot >= 0 && r.writerSlot <= kCrMaxSlot && !MakeCageRecId(r.key).empty() && CageLockValid(r.lock);
}
inline void CrPutU32(std::vector<char>* b, unsigned int v) { const size_t at = b->size(); b->resize(at + 4); std::memcpy(&(*b)[at], &v, 4); }
inline bool CrGet4(const char* p, size_t size, size_t* off, void* v)
{
    if (*off > size || size - *off < 4) return false;
    std::memcpy(v, p + *off, 4);
    *off += 4;
    return true;
}
inline bool CrGet1(const char* p, size_t size, size_t* off, int* v)
{
    if (*off >= size) return false;
    *v = (int)(unsigned char)p[*off];
    *off += 1;
    return true;
}
/* false = nothing written (*out emptied): the record breaks CageRecValid */
inline bool EncodeCageRec(std::vector<char>* out, const CageRec& r)
{
    if (out == 0) return false;
    out->clear();
    if (!CageRecValid(r)) return false;
    CrPutU32(out, kCrMarker);
    CrPutU32(out, kCrFormat);
    CrPutU32(out, r.flags);
    CrPutU32(out, r.generation);
    CrPutU32(out, (unsigned int)r.writerSlot);
    CrPutU32(out, (unsigned int)r.key.size());
    out->insert(out->end(), r.key.begin(), r.key.end());
    out->push_back((char)r.lock.locked);
    out->push_back((char)r.lock.broken);
    CrPutU32(out, (unsigned int)r.lock.level);
    return true;
}
/* kCrOk: *out holds the record; anything else: refused, *out untouched */
inline int DecodeCageRec(const char* p, size_t size, CageRec* out)
{
    if (p == 0 || size < 24u) return kCrShort;
    if (size > (size_t)kCrMaxBytes) return kCrTooBig;
    size_t off = 0;
    unsigned int marker = 0, format = 0, len = 0, lv = 0;
    CageRec r;
    CrGet4(p, size, &off, &marker);
    if (marker != kCrMarker) return kCrBadMarker;
    CrGet4(p, size, &off, &format);
    if (format != kCrFormat) return kCrBadFormat;
    if (!CrGet4(p, size, &off, &r.flags) || !CrGet4(p, size, &off, &r.generation) || !CrGet4(p, size, &off, &r.writerSlot) || !CrGet4(p, size, &off, &len))
        return kCrShort;
    if (len == 0 || len > kCrKeyMax) return kCrBadRecord;
    if (size - off < (size_t)len) return kCrShort;
    r.key.assign(p + off, len);
    off += len;
    if (!CrGet1(p, size, &off, &r.lock.locked) || !CrGet1(p, size, &off, &r.lock.broken) || !CrGet4(p, size, &off, &lv)) return kCrShort;
    r.lock.level = (int)lv;
    if (off != size) return kCrTrailing;
    if (!CageRecValid(r)) return kCrBadRecord;
    if (out) *out = r;
    return kCrOk;
}
inline const char* CageDecodeWhy(int why)
{
    return why == kCrOk ? "ok" : why == kCrShort ? "cut short" : why == kCrBadMarker ? "not a cage record (wrong marker)"
         : why == kCrBadFormat ? "an unknown format" : why == kCrBadRecord ? "a field out of range" : why == kCrTrailing ? "bytes after the last field"
         : why == kCrTooBig ? "larger than the byte cap" : "malformed";
}

/* ---- the world server ---- */
/* One write of cage record `id` from slot senderSlot; holderSlot: the slot the area map names as the holder of the id's area (-1
   nobody); exists / storedGen: a stored record and its generation; sameBytes: the bytes equal the stored file. coopbrec::kBrAccept,
   kBrRepeat (nothing to write) or a refusal reason. *out (when not 0) gets the decoded record when it read. */
inline int CageJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int holderSlot, int exists, unsigned int storedGen,
                          int sameBytes, CageRec* out)
{
    if (CageRecIdParse(id, 0, 0) == 0) return coopbrec::kBrRefuseBadId;
    CageRec r;
    if (DecodeCageRec(p, size, &r) != kCrOk) return coopbrec::kBrRefuseUnreadable;
    if (out != 0) *out = r;
    if (MakeCageRecId(r.key) != id) return coopbrec::kBrRefuseWrongBox;
    if (senderSlot < 0 || r.writerSlot != senderSlot) return coopbrec::kBrRefuseWriter;
    if (holderSlot < 0 || senderSlot != holderSlot) return coopbrec::kBrRefuseNotWriter;
    if (exists != 0)
    {
        if ((r.flags & kCrFlagSeed) != 0) return coopbrec::kBrRefuseSeedExists;
        if (r.generation < storedGen) return coopbrec::kBrRefuseOlder;
        if (r.generation == storedGen) return (sameBytes != 0) ? coopbrec::kBrRepeat : coopbrec::kBrRefuseSameGen;
    }
    return coopbrec::kBrAccept;
}
/* a removal of cage record `id`: only the area's holder removes one */
inline int CageJudgeRemove(const std::string& id, int senderSlot, int holderSlot)
{
    if (CageRecIdParse(id, 0, 0) == 0) return coopbrec::kBrRefuseBadId;
    if (senderSlot < 0 || holderSlot < 0 || senderSlot != holderSlot) return coopbrec::kBrRefuseNotWriter;
    return coopbrec::kBrAccept;
}

/* ---- the game ---- */
/* a received record is kept when nothing is kept for its id or its generation is not below the kept one */
inline int CageArrivalTakes(int haveKept, unsigned int keptGen, unsigned int gen) { return (haveKept == 0 || gen >= keptGen) ? 1 : 0; }
/* the next generation this game writes: above the record it knows and above any generation a refusal named */
inline unsigned int CageNextGen(int haveRec, unsigned int gen, unsigned int floorGen)
{
    unsigned int g = (haveRec != 0) ? gen : 0u;
    if (floorGen > g) g = floorGen;
    return g + 1u;
}
/* What a refusal of this game's write asks. Older / the same generation with other bytes: another write is stored past it - the
   kept copy goes back to the confirmed one and the cage is read again (its live lock, if it still differs, is written above the
   stored generation; at most kCrRewriteCap times). A seed where a record exists: the stored record wins - the world server sends it,
   and it is laid. Not the writer: the confirmed copy is put back and this game's change is held as a request, routed again at the
   next area map (kCrRefuseHold). Anything else: dropped. */
const int kCrRefuseRewrite = 0, kCrRefuseTakeStored = 1, kCrRefuseHold = 2, kCrRefuseDrop = 3;
const int kCrRewriteCap = 3;
inline int CageRefuseNext(int reason, int rewrites)
{
    if (reason == coopbrec::kBrRefuseOlder || reason == coopbrec::kBrRefuseSameGen) return rewrites < kCrRewriteCap ? kCrRefuseRewrite : kCrRefuseDrop;
    if (reason == coopbrec::kBrRefuseSeedExists) return kCrRefuseTakeStored;
    if (reason == coopbrec::kBrRefuseNotWriter) return kCrRefuseHold;
    return kCrRefuseDrop;
}
/* the world server's RECORD_SEQ names the stamp this game's write was sent with: it confirms that pending write */
inline int CageEchoConfirms(int pending, long long sentStamp, int hasStamp, long long echoStamp)
{
    return (pending != 0 && hasStamp != 0 && sentStamp != 0 && echoStamp == sentStamp) ? 1 : 0;
}
/* ---- the game: one cage on this game, and what each event makes it do (spawn.cpp runs the actions and sends) ----
   THE ORDER RULE (fold 1): a record decides a cage only when it is newer than the cage's lock here. A lock this game set itself - its own
   change (a pick, the lever, its caging's close, a release, an engine caging of its own character during play) - is kept as PEND until
   a record HOLDING THAT LOCK arrives (the holder took it) or this game writes it as the holder: no record without it is ever laid over
   it, whatever order records arrive in (a third game's question answered with the older record cannot undo it). A lock this game did
   not set (the save's, laid by its load) is older than any record, so the record is laid over it - except a record the world server
   marks old (kRecCageOld) on an empty cage, which the host's game replaces once with that saved lock (CageRepairDecide: written when it holds the area, else sent to the holder as a change). A change on a game that does not hold
   the area is sent to the holder at once (BOX_LOCK kBlmCage); with nobody holding it is held and sent on the area map's arrival that
   names a holder (an event). Every request is answered: kBlmCageTaken (with the generation written), kBlmCageStale (the holder's record moved
   past the one the change was made over), kBlmCageNotHolder or kBlmCageNone (fold 2). */
const int kCaNothing = 0, kCaLay = 1, kCaMarkLaid = 2, kCaSeed = 3, kCaWrite = 4, kCaAsk = 5, kCaQuery = 6, kCaHeld = 7, kCaTaken = 8;
const int kCwSeed = 0, kCwLive = 1, kCwRequest = 2;   /* what a write of this game carried: a seed, its own change, a teammate's request */
const unsigned long kCageLayRetryMs = 5000;           /* a lay queued for the safe point and not seen on the cage by then is queued again */
struct CageState
{
    int have; CageRec r;               /* kept: this game's newest write as soon as sent, else the newest record taken */
    int confHave; CageRec conf;        /* confirmed: the last record taken from the world server, or this game's write it took */
    int laid; unsigned int laidGen;    /* the kept record's lock is on this game's cage */
    int layQueued; unsigned long layAt;
    int pending; long long sentStamp; int sentKind; unsigned int floorGen; int rewrites;   /* this game's write awaiting the world server */
    int pend, pendSent, heldSaid; CageLock pendLock;   /* this game's own change, in no record this game has yet */
    unsigned int pendBaseGen; CageLock pendBaseLock;   /* fold 2: the record the change was made over (0 = none) - sent with it */
    unsigned int takenGen;             /* fold 2: the holder took the change as this generation: any record of it or newer ends it */
    unsigned int waitGen;              /* fold 2: the holder said its record of this generation is newer: no older record is laid meanwhile */
    int pendRevert;                    /* fold 2 (LOW-1): the change returns the cage to the record's lock after a request went out - sent all the same */
    int fwd; CageLock fwdLock;         /* a teammate's request this game took as the holder whose write was refused: sent on */
    unsigned int fwdBaseGen; CageLock fwdBaseLock;   /* the record that request was made over (0 = not known: the holder takes it as it is) */
    int fwdSent;                       /* a lost write's lock sent on as a request and not answered yet: kept until it is, sent again at the next area map */
    int queried, noneAnswer, blocked;
    long sentLink;                     /* the link this game's last write went out on */
    int lost; CageRec lostRec;         /* that write was never answered and its link is gone (lostwrite.h): its lock is pend, or fwd, again */
    unsigned int lostTakenGen;         /* the generation another holder took the change as before the link went: it may never have been stored */
    int waitList;                      /* this game writes no change before the new link's records of the area are in: one may be newer */
    CageState() : have(0), confHave(0), laid(0), laidGen(0), layQueued(0), layAt(0), pending(0), sentStamp(0), sentKind(kCwSeed), floorGen(0),
                  rewrites(0), pend(0), pendSent(0), heldSaid(0), pendBaseGen(0), takenGen(0), waitGen(0), pendRevert(0), fwd(0), fwdBaseGen(0), fwdSent(0), queried(0), noneAnswer(0), blocked(0),
                  sentLink(0), lost(0), lostTakenGen(0), waitList(0) {}
};
inline void CagePendSet(CageState& s, const CageLock& l)
{
    if (s.lost != 0 && s.pend == 0) { s.fwd = 0; s.fwdSent = 0; }   /* a change made here since is newer than the lost write */
    s.lost = 0;
    s.lostTakenGen = 0;
    s.pend = 1; s.pendSent = 0; s.heldSaid = 0; s.pendLock = l; s.takenGen = 0; s.pendRevert = 0;
    s.pendBaseGen = (s.have != 0) ? s.r.generation : 0u;
    s.pendBaseLock = (s.have != 0) ? s.r.lock : l;
}
/* THE READ OF A CAGED CHARACTER'S CAGE (the lock watch, after the load's own writes and the re-caging). live: the cage's lock here;
   hold: the holder of the cage's area - 1 this game, 0 another game, -1 nobody or not known yet; changedHere: this read's lock is this
   game's own change (CageCagedLive: an engine caging of its own character during play); now: ms. Returns the action:
   kCaLay (queue the record's lock for the safe point), kCaMarkLaid (the cage already holds it), kCaSeed (the holder's first record, from
   its live lock), kCaWrite (the holder writes pendLock), kCaAsk (send pendLock to the holder), kCaQuery (no record: ask the holder for
   its lock - this game's read is the save's and is never sent), kCaHeld (nobody holds the area: the change stays here; said once),
   kCaTaken (the record holds this game's change), kCaNothing. */
inline int CageHoldNow(const CageState& s, int hold);   /* below */
inline int CageOnRead(CageState& s, const CageLock& live, int hold, int changedHere, unsigned long now)
{
    hold = CageHoldNow(s, hold);   /* not the writer until the next area map, or the new link's records are not in yet: held */
    if (s.layQueued != 0 && now - s.layAt >= kCageLayRetryMs) s.layQueued = 0;
    const int same = (s.have != 0 && CageLockSame(s.r.lock, live)) ? 1 : 0;
    if (changedHere != 0 && !(s.pend != 0 && CageLockSame(s.pendLock, live))) CagePendSet(s, live);
    if (s.pend != 0 && !CageLockSame(s.pendLock, live))
    {   /* nothing lays a record while a change is pending, so the cage moved again here: its lock now is the change (or none) */
        if (same != 0 && s.pendSent == 0 && s.takenGen == 0) { s.pend = 0; }   /* undone before it went out: nothing to send */
        else
        {   /* made over this game's own change in flight: that change is its base, so the holder takes it after the first */
            const int revert = same; const CageLock prevLock = s.pendLock; const unsigned int prevGen = (s.takenGen != 0) ? s.takenGen : s.pendBaseGen;
            const int inFlight = (s.pendSent != 0 || s.takenGen != 0) ? 1 : 0;
            CagePendSet(s, live); s.pendRevert = revert;
            if (inFlight != 0) { s.pendBaseLock = prevLock; s.pendBaseGen = prevGen; }
        }   /* fold 2 (LOW-1): a request in flight is followed by this newer lock, never dropped */
    }
    if (s.pend == 0)
    {
        if (s.have == 0)
        {
            if (hold == 1) return (s.pending != 0) ? kCaNothing : kCaSeed;
            if (hold == 0) return (s.queried != 0 || s.noneAnswer != 0) ? kCaNothing : kCaQuery;
            return kCaNothing;
        }
        if (s.laid == 0 || s.laidGen != s.r.generation)
        {
            if (s.waitGen != 0 && s.r.generation < s.waitGen) return kCaNothing;   /* the holder's newer record is on its way */
            if (same != 0) { s.laid = 1; s.laidGen = s.r.generation; s.layQueued = 0; return kCaMarkLaid; }
            if (s.layQueued != 0) return kCaNothing;
            s.layQueued = 1; s.layAt = now;
            return kCaLay;
        }
        if (same != 0) return kCaNothing;
        CagePendSet(s, live);   /* a change after the lay: the engine moved this cage's lock here */
    }
    if (same != 0 && s.pendRevert == 0) { s.pend = 0; s.pendSent = 0; s.laid = 1; s.laidGen = s.r.generation; s.layQueued = 0; return kCaTaken; }
    if (hold == 1) return (s.pending != 0 && s.sentKind == kCwSeed) ? kCaNothing : kCaWrite;
    if (hold == 0) return (s.pendSent != 0 || s.takenGen != 0) ? kCaNothing : kCaAsk;
    if (s.heldSaid != 0) return kCaNothing;
    s.heldSaid = 1;
    return kCaHeld;
}
/* T-1552 THE CAGE'S OWN LOAD (the box lock road's moment: the cage's area loaded and settled, the cage object found by its key - no
   caged character needed), or a record arriving while the cage is loaded. live: the cage's lock read from the cage object. Returns
   kCaLay (write the kept record's lock onto the cage now; CageOnLoadLaid after the write), kCaMarkLaid (the cage already holds it) or
   kCaNothing (no record, the kept record is already laid, this game's own change waits - it is newer - or the holder's newer record
   is on its way). A record saying unlocked is laid as it says. */
inline int CageOnLoad(CageState& s, const CageLock& live)
{
    if (s.have == 0 || s.pend != 0) return kCaNothing;
    if (s.laid != 0 && s.laidGen == s.r.generation) return kCaNothing;
    if (s.waitGen != 0 && s.r.generation < s.waitGen) return kCaNothing;
    if (CageLockSame(s.r.lock, live)) { s.laid = 1; s.laidGen = s.r.generation; s.layQueued = 0; return kCaMarkLaid; }
    return kCaLay;
}
inline void CageOnLoadLaid(CageState& s) { s.laid = 1; s.laidGen = s.r.generation; s.layQueued = 0; }
/* the cage's area left this game after a load found the cage (its object is gone; the next load writes the save's lock again): the
   record is laid again at that load - unless a change of this game waits (it is newer and is sent, not overwritten) */
inline void CageOnAreaLeft(CageState& s)
{
    if (s.pend != 0 && s.lost != 0)
    {   /* a lost write's lock: the cage that showed it is gone, and the save's lock at the next load is no newer change - it is sent as a request */
        if (s.fwd == 0) { s.fwd = 1; s.fwdSent = 0; s.fwdLock = s.pendLock; s.fwdBaseGen = s.pendBaseGen; s.fwdBaseLock = s.pendBaseLock; }   /* else a teammate's newer request is held */
        s.pend = 0; s.pendSent = 0;
    }
    if (s.pend == 0) { s.laid = 0; s.layQueued = 0; }
}
/* A WRITE OF THIS GAME STILL UNANSWERED WHEN ITS LINK WENT IS LOST (lostwrite.h): the confirmed copy is the known one again. Its lock is
   this game's change again (pend) when this game's cage shows it - its own change, or a teammate's request laid here: no older record is
   laid over it meanwhile - else a request to send on (fwd). A lost first record is made again from the cage. 1 = one was lost. */
inline int CageLinkSettle(CageState& s, long link)
{
    const CageLock mine = s.r.lock;
    const unsigned int gen = s.r.generation;
    const int shown = (s.laid != 0 && s.laidGen == gen) ? 1 : 0;
    if (lostwrite::LostSettle(link, s.sentLink, &s.pending, &s.sentStamp, &s.r, &s.have, s.conf, s.confHave, &s.lost, &s.lostRec) == 0) return 0;
    s.rewrites = 0; s.waitList = 1;
    if (s.pend != 0)
    {   /* a newer change of this game waits: it goes over the record known now */
        s.lost = 0;
        if (s.pendBaseGen == gen) { s.pendBaseGen = (s.have != 0) ? s.r.generation : 0u; s.pendBaseLock = (s.have != 0) ? s.r.lock : s.pendLock; }
    }
    else if (s.sentKind == kCwSeed) { s.lost = 0; s.laid = 0; }
    else if (s.sentKind == kCwLive || shown != 0) { s.lost = 0; CagePendSet(s, mine); s.lost = 1; }
    else
    {
        s.fwd = 1; s.fwdSent = 0; s.fwdLock = mine; s.laid = 0;
        s.fwdBaseGen = (s.have != 0) ? s.r.generation : 0u;
        s.fwdBaseLock = (s.have != 0) ? s.r.lock : mine;
    }
    return 1;
}
/* A NEW LINK: this game's lost write, and what the holder told it before - a generation it took this game's change as, or a newer record it
   named, may be a write that was lost the same way. The change is asked again; a record at or past that generation still ends it. */
inline int CageLinkReset(CageState& s, long link)
{
    const int lost = CageLinkSettle(s, link);
    if (s.takenGen != 0) { s.lostTakenGen = s.takenGen; s.takenGen = 0; }
    s.pendSent = 0; s.fwdSent = 0; s.waitGen = 0;
    return lost;
}
/* the area's records of this link are all in. 1 = the row waited for them */
inline int CageListIn(CageState& s) { const int was = s.waitList; s.waitList = 0; return was; }
/* T-1552 fold 1: the safe point's lay of a lay the lock watch queued - the kept record NOW, never the lock frozen at the queue (a newer
   record may have been laid at once since, by the load lay or an arrival). 1 = lay *out (the kept record's lock); 0 = nothing (no
   record, this game's own change waits, the kept record is already laid, or the holder's newer record is on its way) */
inline int CageSafeLay(const CageState& s, CageLock* out)
{
    if (s.have == 0 || s.pend != 0 || (s.laid != 0 && s.laidGen == s.r.generation) || (s.waitGen != 0 && s.r.generation < s.waitGen)) return 0;
    if (out != 0) *out = s.r.lock;
    return 1;
}
/* T-1552 fold 2: the load scan's read of a cage nobody is read caged in (occupied: someone is - the lock watch's own read decides then).
   No engine event names a lock or unlock of such a cage, so 1 = its lock moved here since the kept record was laid: this game's
   change, routed as the watch routes one (CagePendSet, then written by the holder or sent to it) */
inline int CageEmptyChanged(const CageState& s, const CageLock& live, int occupied)
{
    return (occupied == 0 && s.have != 0 && s.pend == 0 && s.laid != 0 && s.laidGen == s.r.generation && !CageLockSame(s.r.lock, live)) ? 1 : 0;
}
/* fold 2 (MED-1): an engine caging of this game's own character during play, decided from events, not from time. freeAfterLoad: the
   watch read the character out of any cage after this game's load ended (the own-record restore edge has run - StoreOwnRestorePending
   false; a character the load re-cages is caged from its first read and never read free); firstCagedRead: this read is that caging's
   first; recordAfterFree: a record of the cage arrived after that free read (the record may then be newer than the caging, so it is
   laid). 1 = the cage's lock is this caging's, newer than the record kept before it: a change made here. The mod's own cagings are
   marked where they are made (PrisonOwnCagedTail, cagetest - CageLockChangedHere). */
inline int CageCagedLive(int mine, int freeAfterLoad, int firstCagedRead, int recordAfterFree)
{
    return (mine != 0 && freeAfterLoad != 0 && firstCagedRead != 0 && recordAfterFree == 0) ? 1 : 0;
}
/* this game wrote rec (sent): kind kCwSeed / kCwLive (its live lock - the cage holds it) / kCwRequest (a teammate's - laid at the next read) */
inline void CageOnWrote(CageState& s, const CageRec& rec, long long stamp, int kind)
{
    s.pending = 1; s.sentStamp = stamp; s.sentKind = kind; s.r = rec; s.have = 1;
    if (kind != kCwRequest) { s.laid = 1; s.laidGen = rec.generation; s.layQueued = 0; }
    if (kind == kCwLive) { s.pend = 0; s.pendSent = 0; s.lostTakenGen = 0; }
    else if (s.lost != 0) { s.pend = 0; s.pendSent = 0; s.fwd = 0; s.fwdSent = 0; }   /* the lost lock itself sent on, or a teammate's newer one over it */
    s.lost = 0;
}
inline void CageOnAsked(CageState& s, int query) { if (query != 0) s.queried = 1; else s.pendSent = 1; }
/* A record of the cage from the world server. liveKnown / live: this game's cage read now (a change made since the last read, on a laid
   cage, becomes PEND before the record is taken - it is newer than a record that does not hold it). 1 = kept, 0 = older (dropped). */
/* mySlot: this game's slot. A lost write (CageLinkSettle, asked before this) that no longer stands ends here: stored after all, or another
   game's newer record, which is laid - it is never overwritten by the lost change. */
inline int CageOnArrive(CageState& s, const CageRec& rec, int liveKnown, const CageLock& live, int mySlot = -1)
{
    if (CageArrivalTakes(s.have, s.r.generation, rec.generation) == 0) return 0;
    const int lostPend = s.pend;   /* a lost write's lock is pend, or fwd when nothing is pending */
    const int ended = (s.lost != 0 && lostwrite::LostStands(s.lostRec, s.confHave, s.conf, rec, mySlot) == 0) ? 1 : 0;
    if (liveKnown != 0 && s.pend == 0 && s.have != 0 && s.laid != 0 && s.laidGen == s.r.generation && !CageLockSame(s.r.lock, live)) CagePendSet(s, live);
    s.r = rec; s.have = 1; s.conf = rec; s.confHave = 1; s.pending = 0; s.queried = 0; s.noneAnswer = 0; s.rewrites = 0;
    if (s.pend != 0 && (CageLockSame(rec.lock, s.pendLock) || (s.takenGen != 0 && rec.generation >= s.takenGen) || (s.lostTakenGen != 0 && rec.generation >= s.lostTakenGen)))
    { s.pend = 0; s.pendSent = 0; s.takenGen = 0; s.lostTakenGen = 0; }   /* the record holds this game's change, or is at or past the generation that took it */
    if (s.waitGen != 0 && rec.generation >= s.waitGen) s.waitGen = 0;
    if (s.laidGen != rec.generation) s.laid = 0;
    if (ended != 0 && s.lost != 0) { s.lost = 0; s.pend = 0; s.pendSent = 0; s.laid = 0; if (lostPend == 0) { s.fwd = 0; s.fwdSent = 0; } }   /* laid 0: the cage may show the lost write under this very generation (lost 0 already: a newer change here, just read, stands) */
    return 1;
}
/* the world server took this game's write sent with that stamp */
inline int CageOnEcho(CageState& s, int hasStamp, long long stamp)
{
    if (CageEchoConfirms(s.pending, s.sentStamp, hasStamp, stamp) == 0) return 0;
    s.pending = 0; s.conf = s.r; s.confHave = 1; s.rewrites = 0;
    return 1;
}
/* The world server refused this game's write (CageRefuseNext). The kept copy goes back to the confirmed one. A refused CHANGE (this
   game's own, or a teammate's it took) is never lost to an older stored record: its own change is PEND again (written above the stored
   generation at the next read when this game holds the area, else sent to the holder), a teammate's is FWD (sent on). A refused seed
   leaves the stored record to win (it is sent back on SeedExists). Not the writer: held until the next area map. */
inline int CageOnRefuse(CageState& s, int reason, unsigned int storedGen)
{
    const int next = CageRefuseNext(reason, s.rewrites);
    const CageLock mine = s.r.lock;
    const int kind = s.sentKind;
    if (s.pending != 0) { s.r = s.conf; s.have = s.confHave; s.pending = 0; }
    if (storedGen > s.floorGen) s.floorGen = storedGen;
    if (kind == kCwSeed || next == kCrRefuseDrop) { s.laid = 0; return next; }
    if (next == kCrRefuseHold) s.blocked = 1;
    if (next == kCrRefuseRewrite || next == kCrRefuseTakeStored) ++s.rewrites;
    if (kind == kCwLive) CagePendSet(s, mine); else { s.fwd = 1; s.fwdSent = 0; s.fwdLock = mine; s.fwdBaseGen = 0; s.fwdBaseLock = mine; }
    return next;
}
/* where this game's pending change, or a teammate's request it holds to send on (fwd), goes now: kCaWrite (this game holds the area),
   kCaAsk (another game does), kCaNothing (nobody - kept). Asked at THE AREA MAP'S ARRIVAL (an event - a held change is sent then, with no
   read needed: the prisoner may have left the cage), and for fwd also at a read. */
inline int CageHoldNow(const CageState& s, int hold) { return ((s.blocked != 0 || s.waitList != 0) && hold == 1) ? -1 : hold; }   /* not the writer until the next area map; no write before the new link's records are in */
inline int CagePendRoute(const CageState& s, int hold) { hold = CageHoldNow(s, hold); return (s.pend == 0 || s.takenGen != 0) ? kCaNothing : (hold == 1) ? kCaWrite : (hold == 0) ? kCaAsk : kCaNothing; }
inline int CageFwdRoute(const CageState& s, int hold) { hold = CageHoldNow(s, hold); return (s.fwd == 0) ? kCaNothing : (hold == 1) ? kCaWrite : (hold == 0 && s.fwdSent == 0) ? kCaAsk : kCaNothing; }
/* the request went to the area's holder: a lost write's lock stays here until that game answers (its answer, or a record, ends it), any other
   is the holder's now */
inline void CageOnFwdAsked(CageState& s) { if (s.lost != 0 && s.pend == 0) s.fwdSent = 1; else { s.fwd = 0; s.fwdSent = 0; } }
/* A TEAMMATE'S CHANGE THAT NAMES NO RECORD IT WAS MADE OVER (baseGen 0), while this game, the holder, waits for the new link's records: its
   asker may keep no copy of it, and nothing in it says whether a record is newer. 1 = held here as a request, written or sent on once the
   records are in; 0 = decided now (CageRequestDecide). */
inline int CageHoldRequest(CageState& s, int hold, int query, unsigned int baseGen, const CageLock& req)
{
    if (hold != 1 || query != 0 || baseGen != 0 || s.waitList == 0 || s.blocked != 0) return 0;
    if (s.pend == 0) s.lost = 0;   /* it takes the place of a lost request */
    s.fwd = 1; s.fwdSent = 0; s.fwdLock = req; s.fwdBaseGen = 0; s.fwdBaseLock = req;
    return 1;
}
inline void CageOnMapEvent(CageState& s)
{
    s.blocked = 0; s.heldSaid = 0; s.pendSent = 0; s.fwdSent = 0;
    if (s.have == 0) { s.queried = 0; s.noneAnswer = 0; }
}
/* the holder's answer to this game's request or question (BOX_LOCK kind, gen): kBlmCageTaken - written as gen: the change ends at the
   first record of gen or newer (already here: now); kBlmCageStale - the holder's record moved past the one the change was made over: the
   change ends and the holder's record (gen) is laid, no older one meanwhile; kBlmCageNotHolder - the change stays here and is sent again
   at the next area map; kBlmCageNone - nobody has a record or the cage loaded: this cage keeps the save's lock (an older world - not
   repaired) until the area map changes. */
inline void CageOnAnswer(CageState& s, int kind, unsigned int gen)
{
    if (s.fwdSent != 0 && s.pend == 0 && (kind == coopbrec::kBlmCageTaken || kind == coopbrec::kBlmCageStale)) { s.fwd = 0; s.fwdSent = 0; s.lost = 0; }   /* the lost lock is the holder's now, or its record is newer */
    if (kind == coopbrec::kBlmCageTaken)
    {
        if (s.pend == 0) return;
        s.takenGen = (gen != 0) ? gen : 1u;
        if (s.have != 0 && s.r.generation >= s.takenGen) { s.pend = 0; s.pendSent = 0; s.takenGen = 0; s.laid = (s.laid != 0 && s.laidGen == s.r.generation) ? 1 : 0; }
    }
    else if (kind == coopbrec::kBlmCageStale)
    {
        s.pend = 0; s.pendSent = 0; s.takenGen = 0; s.laid = 0;
        if (!(s.have != 0 && s.r.generation >= gen)) s.waitGen = gen;
    }
    else if (kind == coopbrec::kBlmCageNotHolder) s.heldSaid = 0;   /* pendSent stays: not asked again before the area map changes */
    else if (kind == coopbrec::kBlmCageNone) s.noneAnswer = 1;
}
/* THE HOLDER'S ANSWER TO A TEAMMATE (BOX_LOCK kBlmCage / kBlmCageQuery). A change is written whether or not this game has the cage
   loaded, and answered kBlmCageTaken with the generation written (kCqWrite) - unless it is stale (below). A question is answered with the kept record written again one generation up (kCqRewrite) or a seed from this game's live
   lock (kCqSeedLive); else BOX_LOCK kBlmCageNone (kCqNone). A game that does not hold the area answers kBlmCageNotHolder (kCqNotHolder). */
/* fold 2 (MED-2): a change is STALE (not written; answered kBlmCageStale with the holder's generation) when the holder's record moved past
   the record the change was made over - a newer generation holding ANOTHER lock (baseGen: that record's generation, 0 = the asker had
   none; baseLock: its lock). A newer generation with the same lock (a question answered by writing the record again) moved nothing, so
   the change is still taken. A resend of a change already taken is stale too (the record holds it): nothing is written twice. */
const int kCqWrite = 0, kCqStale = 1, kCqRewrite = 2, kCqSeedLive = 3, kCqNone = 4, kCqNotHolder = 5;
inline int CageRequestDecide(int hold, int query, int haveRec, int liveRead, unsigned int recGen, const CageLock& recLock, unsigned int baseGen,
                             const CageLock& baseLock)
{
    if (hold != 1) return kCqNotHolder;
    if (query == 0)
    {
        if (haveRec != 0 && baseGen != 0 && recGen > baseGen && !CageLockSame(recLock, baseLock)) return kCqStale;
        return kCqWrite;
    }
    if (haveRec != 0) return kCqRewrite;
    return liveRead != 0 ? kCqSeedLive : kCqNone;
}
/* T-980 FREED at the prisoner's owner (fold 1, H1): the freer's game read the cage open as it freed the copy (cageBit), and that open is
   a change on the freer's game, sent to the cage's holder. When every other check would raise the event (raiseOtherwise) and the
   owner's cage still reads locked, the owner opens its own cage first - the same change, routed to the holder too - and raises the
   event in the same pass; nothing waits for the record. 1 = open the cage, then raise. */
inline int FreedCageOpenFirst(int raiseOtherwise, int cageBit, int cageLockedHere) { return (raiseOtherwise != 0 && cageBit != 0 && cageLockedHere != 0) ? 1 : 0; }

/* the prisoner road's lock word: a cage's lock is no longer sent on it (its record is its one source); shackles still are */
inline int PrisonRoadSendsLock(int isCage) { return isCage != 0 ? 0 : 1; }

/* ---- the cage a character leaves (T-1616 a) ----
   The lock watch keeps each caged character's last cage (spawn.cpp g_cgLastCage). A read of that character in another cage, or out of
   every cage, leaves the last one: 1 = read the cage it left once, now. */
inline int CageLeftOnRead(int hadLast, const std::string& lastId, const std::string& nowId) { return (hadLast != 0 && lastId != nowId) ? 1 : 0; }
/* the empty-cage read skips a cage only while the character last read in it is read in THIS cage (its last cage): a character moved to
   another cage, or read free, leaves the cage to that read. knownLast: the character has a last cage; lastId: it. */
inline int CageOccupied(unsigned int uid, int knownLast, const std::string& lastId, const std::string& id)
{
    return (uid != 0 && knownLast != 0 && lastId == id) ? 1 : 0;
}
/* The cage a character left, read once (live: its lock now; old: its kept record came marked kRecCageOld; hold as CageOnRead's).
   kClChange: the lock differs from the kept record (or from this game's own change still waiting) - routed as a change made here
   (spawn.cpp CageChangeAtEvent: written by the holder, sent to it, or held). kClRestamp: the lock is the record's, but the record is
   marked old and this game holds the area - written again as it is, so it is no longer marked. kClNothing: no record, the record is
   not on this cage yet (its lock is the save's, not a change), or nothing moved. */
const int kClNothing = 0, kClChange = 1, kClRestamp = 2;
inline int CageLeftDecide(const CageState& s, const CageLock& live, int old, int hold)
{
    if (s.have == 0) return kClNothing;
    if (s.pend != 0) return CageLockSame(s.pendLock, live) ? kClNothing : kClChange;
    if (s.laid == 0 || s.laidGen != s.r.generation) return kClNothing;
    if (!CageLockSame(s.r.lock, live)) return kClChange;
    return (old != 0 && hold == 1 && s.pending == 0 && s.blocked == 0) ? kClRestamp : kClNothing;
}

/* ---- a converted world's marker and the one-time repair (T-1616 c) ----
   Every build before this marker's could miss an empty cage's lock change in its cage records (a cage-to-cage move left the old
   cage's record unwritten). A world folder raised from a format below kCageMarkFromBelow (v0.4.6's world is format 3) is marked: its
   conversion leaves the file swnames::kCageMarkFile saying
   "pending": the game's HOST press writes it with its update backup, before it raises the folder's format; the world server writes it
   when it raises the folder itself. The world server, at its start once its record counter is known, replaces "pending" with that
   counter N, once. From then on every cage record it sends whose stored version is N or below carries kRecCageOld in the RECORD flags
   byte; any write it takes is stored above N, so a record written once after the marker is never marked again (that write is its done
   mark). File: one line, swcagemark<TAB>pending or swcagemark<TAB><N>. */
const unsigned int kCageMarkFromBelow = 4u;   /* swformat::kWorldFolderFormat's step 3 -> 4 - which came with the one-time backup before an
                                                update, builds before the marker; a world those builds raised to 4 carries no marker, so its
                                                cage records are never marked old and never repaired (accepted) */
const unsigned int kRecCageOld = 32u;         /* bit 5 of the RECORD flags byte (personrec.h: bit 3 kRecSet, bit 4 kRecToWriter) - set only by
                                                the world server as it sends a cage record; never stored (taken off any RECORD that arrives) */
const int kCmNone = 0, kCmPending = 1, kCmSeq = 2, kCmBad = 3;
inline int CageMarkParse(bool exists, const std::string& text, unsigned long long* seq)
{
    if (seq != 0) *seq = 0ULL;
    if (!exists) return kCmNone;
    std::string line = text.substr(0, text.find_first_of("\r\n"));
    if (line.compare(0, 11, "swcagemark\t") != 0) return kCmBad;
    line.erase(0, 11);
    if (line == "pending") return kCmPending;
    if (line.empty() || line.size() > 19 || line.find_first_not_of("0123456789") != std::string::npos) return kCmBad;
    unsigned long long v = 0ULL;
    for (size_t i = 0; i < line.size(); ++i) v = v * 10ULL + (unsigned long long)(line[i] - '0');
    if (seq != 0) *seq = v;
    return kCmSeq;
}
inline std::string CageMarkText(int pending, unsigned long long seq)
{
    if (pending != 0) return "swcagemark\tpending\n";
    char b[24]; std::sprintf(b, "%llu", seq);
    return std::string("swcagemark\t") + b + "\n";
}
/* 1 = a conversion from fromFormat leaves the marker (state: the file as it reads now - one already there, pending or resolved, is kept:
   a world is marked once) */
inline int CageMarkAtConvert(unsigned int fromFormat, int state) { return (fromFormat < kCageMarkFromBelow && state == kCmNone) ? 1 : 0; }
/* 1 = the world server sends this record marked old: a cage record stored at or below the resolved marker */
inline int CageRecSentOld(int isCage, int state, unsigned long long markSeq, unsigned long long recSeq)
{
    return (isCage != 0 && state == kCmSeq && recSeq <= markSeq) ? 1 : 0;
}
/* ---- who sits in a cage at its load: the saved person records (T-1616 c) ----
   A cage's prisoner whose squad sleeps does not exist as a character yet: the cage's user count (+0x3E0) reads 0 until the squad wakes
   and its people load, and which game wakes the squad, and when, varies (F2623, T3696). The fact valid from the load on is the prisoner's
   saved person record, read from the file the squad's wake would load: its int field "in something" is kInSomethingCage and its five
   int fields "in whatTYPE" / "in whatC" / "in whatCS" / "in whatI" / "in whatS" are the cage's own hand (RootObjectBase::handle: type,
   container, container serial, index, serial). The engine writes those fields as signed ints; the cage's hand is read as unsigned words:
   both are compared as unsigned 32-bit words (an S above 2^31 reads negative in the record). */
const int kInSomethingCage = 2;
struct CageHand { unsigned int w[5]; };   /* type, C, CS, I, S */
inline CageHand CageHandOfWords(const unsigned int* w5) { CageHand h; for (int i = 0; i < 5; ++i) h.w[i] = w5[i]; return h; }
/* the hand a saved record's "in what" fields name, as the engine wrote them (signed) */
inline CageHand CageHandOfSaved(int type, int c, int cs, int idx, int s)
{
    CageHand h; h.w[0] = (unsigned int)type; h.w[1] = (unsigned int)c; h.w[2] = (unsigned int)cs; h.w[3] = (unsigned int)idx; h.w[4] = (unsigned int)s;
    return h;
}
inline int CageHandSame(const CageHand& a, const CageHand& b) { for (int i = 0; i < 5; ++i) if (a.w[i] != b.w[i]) return 0; return 1; }
/* 1 = this saved person record sits in a cage: "in something" is kInSomethingCage and all five "in what" fields are there (haveWhat 1) */
inline int CageSavedInCage(int inSomething, int haveWhat) { return (inSomething == kInSomethingCage && haveWhat != 0) ? 1 : 0; }
/* 1 = one of the saved people's cages (each one CageSavedInCage said yes to) is this cage */
inline int CageSavedOccupied(const std::vector<CageHand>& saved, const CageHand& cage)
{
    for (size_t i = 0; i < saved.size(); ++i) if (CageHandSame(saved[i], cage) != 0) return 1;
    return 0;
}
/* Which sleeping squads the saved-occupant walk reads (store.cpp StoreSleepCagedHands). inArea: the squad's sleep spot is in the cage's
   own area; loadedHere: the zone grid's answer for the squad's area (zones.cpp SectorLoadedHereTS, 1 = loaded here). A squad of the
   cage's own area is always read - the cage object exists, so its area is loaded, while the grid is rebuilt on the zone tick and may
   not mark it yet. A squad of any other area is read only when the grid marks that area loaded here; the rest are skipped (counted -
   CageRepairDecide's accepted risk). 1 = read, 0 = skipped. */
inline int CageSavedSquadRead(int inArea, int loadedHere) { return (inArea != 0 || loadedHere == 1) ? 1 : 0; }

/* THE ONE-TIME REPAIR, decided at the cage's load lay (spawn.cpp CageLoadLayOne) for a kept record not yet on this cage - the cage
   still holds the lock the save gave it. Only the world owner's game repairs: the converted world is its save, so only its cages hold
   that save's locks (a joiner's own save is another one). host: 1 this game is the world owner's (spawn.cpp: the hosting setting, on a
   world this computer does not join - with or without a session); old: the record came marked kRecCageOld; hold: 1 this game holds the
   area, 0 another game, -1 nobody or not known yet. Who sits in the cage, read once per area lay (spawn.cpp CageSavedRead): live - the
   cage's user count (+0x3E0) is not 0, or a character the lock watch read caged is in THIS cage (CageOccupied); saved - a sleeping
   squad's saved person record names this cage (CageSavedOccupied); unread - the cage's own hand or user count did not read, or a
   squad that could hold its prisoner could not be read (a sleeping squad whose sleep spot is in the cage's area and whose bytes - each
   copy its wake could build it from - did not all read or parse, or one waking with its people not made yet).
   kCrpLay: lay the record as any record (not marked old, or this game is not the host). kCrpLayLive / kCrpLaySaved / kCrpLayUnread:
   lay the old record as any record - someone sits in the cage (read live, or in the saved records), or whether someone does could not
   be read; never repaired from an unread (the record stays marked old and is decided again at the area's next lay). kCrpWait: the cage
   is empty but the area's holder is not known yet - decided again at the next scan. kCrpWrite: this game holds the area and writes the
   empty cage's saved lock as its record (the empty cage's own lock wins over the old record). kCrpAsk: another game holds the area -
   the world server takes a cage record only from the area's holder (CageJudgeWrite) - so the saved lock becomes this game's change made
   over the old record (CagePendSet), sent to the holder (BOX_LOCK kBlmCage): the holder writes it a generation up (stored above the
   marker, so never marked old again) and every game lays it at its arrival; a holder's record that moved past the old one to another
   lock is newer and wins (kBlmCageStale). The holder writes a host's ask without its own occupancy read: the host decided from the
   save the converted world is.
   Accepted risk: the record's write time is not compared with the save's. A record written correctly after the host's last save (a
   cage unlocked, then the game closed without saving) is replaced by the save's older lock. Not guarded because the two times are not
   one clock - each is the wall clock of the PC that wrote it, and a cage's writer and the area's uploader can be different PCs - and
   the save's time does not reach this decision when the area was loaded from the game's own save file (store.cpp ZoneContentBaseOnLoad
   keeps no time for that load).
   Accepted risk: a world served by a world server with no world owner's game playing in it (only joiners) is never repaired - no game
   decides host 1, so its old records are laid as any record, as before the repair.
   Accepted risk: a sleeping squad whose sleep spot is in an area this game has not loaded (any area but the cage's own -
   CageSavedSquadRead) is not read; the walk counts it as skipped on the `[CAGELOCK] saved occupants` line. A squad split across areas,
   its sleep spot in such an area and a member saved in this cage, would leave the cage judged empty and repaired open. Not read
   because the walk runs on the main thread at every lay of an area with an old record and reads each squad's file; a prisoner's squad
   slept on the cage's own spot in every case seen (T3696: Outlaw_0..3 at 43,11, each saved in one of the four occupied cages there). */
const int kCrpLay = 0, kCrpWait = 1, kCrpWrite = 2, kCrpAsk = 3, kCrpLayLive = 4, kCrpLaySaved = 5, kCrpLayUnread = 6;
inline int CageRepairDecide(int host, int old, int hold, int occupiedLive, int occupiedSaved, int unread)
{
    if (old == 0 || host == 0) return kCrpLay;
    if (occupiedLive != 0) return kCrpLayLive;
    if (occupiedSaved != 0) return kCrpLaySaved;
    if (unread != 0) return kCrpLayUnread;
    if (hold != 1 && hold != 0) return kCrpWait;
    return (hold == 1) ? kCrpWrite : kCrpAsk;
}
/* 1 = the decision lays the record as any record (CageOnLoad decides the lay) */
inline int CageRepairLays(int rp) { return (rp == kCrpLay || rp == kCrpLayLive || rp == kCrpLaySaved || rp == kCrpLayUnread) ? 1 : 0; }

}   /* namespace cagerec */

#pragma once
/* src/common/doorrec.h - ONE WORLD DOOR AS ONE WORLD-SERVER RECORD.
 *
 * One record per door (a town's house doors and its gates; T-1082: a player's piece's doors too, carrying only the lock word, its
 * open / closed state (T-1429 s4: every door's; a gate's only before) and the lock's hardness - DoorRecPlayerFields - and health -1 as its mark), id `door.<sx>.<sy>.#<hash8>`: the door's
 * area square (the "@x,y@" field of its position key, 0..63 each, plain decimal) and the FNV-1a hash of its whole key in eight
 * lower-case hex digits. The key is the door road's own (doors.cpp DoorKeyBuild: a house door's position key, a gate's gateway
 * building key with "gate" appended) and travels in the record, so a reader checks that the record it holds names that very door
 * (two keys hashed to one id are told apart: the record's key must make the id it is stored under, and a lay matches by key). The
 * record's bytes (the `.platoon` file on the world server, message 28 RECORD on the wire), little-endian:
 *
 *   u32 marker 'DOR1' | u32 format (kDrFormat) | u32 flags (kDrFlagSeed: written at the holder's first load of the area, not for a
 *   change; kDrFlagState, T-1429 s4 review B1: the state byte is the door's real open / shut state - set on every write of game protocol
 *   237 and later; a record without it was written before, when an ordinary door's state byte was not its fact) | u32 generation | i32 writer slot | u32 length + the door's key (1..kDrKeyMax bytes, no control byte) | u8 gate |
 *   u8 state (0 closed, 1 open - the world's fact for EVERY door since T-1429 s4 (owner 1788: everything is saved to the server); a
 *   gate's only before, when an ordinary door's swing was each game's own; a door between the two is stored at the end it is moving
 *   to, DoorRecSettledState) | u8 lock word
 *   (bit 0 locked, bit 1 wants to lock - doorsync.h DoorLockWord) | u8 broken | u8 has a lock | i32 lock level (0..kDrLevelMax) |
 *   u8 lock broken | f32 lock hardness | f32 door health. Nothing follows.
 *
 * A record that is cut short, carries an unknown marker, format or flag, a key that makes no door id, a byte flag other than 0 or
 * 1, a state or lock word out of range, a level out of range, a number that is not finite, or bytes after its last field DECODES TO
 * REFUSED.
 *
 * THE WORLD SERVER'S RULE (DoorJudgeWrite): only the game the area map names as the holder of the door's area writes, and the record
 * names that game as its writer; a seed is taken only while no record of that id exists (the first writer won, and the refused seeder is sent the stored record); any other write
 * carries a generation above the stored one (the very same bytes at the stored generation are a harmless repeat, nothing is
 * written). A record is removed (RECORD_GONE) only by the area's holder: a ruined building's doors leave with it, and so do a rebuilt town's records that name no door (DoorJudgeRemove).
 * A refused write is answered with boxrec.h's BOX_REFUSE message and reasons (the game routes a door id to the door table).
 * A taken write is answered to its writer alone with RECORD_SEQ, naming the stamp the write was sent with (the record itself is
 * forwarded to every other game, never back to its writer): it confirms the writer's pending write (DoorRecEchoConfirms).
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <map>
#include <set>
#include "lostwrite.h"   /* a write whose answer can no longer come: the rules every kind of record shares */
#include "boxrec.h"   /* the refusal reasons and the BOX_REFUSE message the door record shares */

namespace doorrec {

const unsigned int kProtocol = 232;            /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries door records */



const unsigned int kDrMarker = 0x31524F44u;    /* 'D','O','R','1' little-endian */
const unsigned int kDrFormat = 1u;
const unsigned int kDrFlagSeed = 1u;
const unsigned int kDrFlagState = 2u;          /* T-1429 s4 review B1: the state byte is real for every door (a 237 write); absent = only a gate's is */
const unsigned int kDrKeyMax = 63u;            /* doors.cpp kDoorKeyCap - 1 */
const unsigned int kDrMaxBytes = 256u;
const int kDrMaxSector = 63;
const int kDrLevelMax = 100000;
const float kDrMaxNumber = 1.0e7f;

/* decode results: anything but kDrOk is a refused record */
const int kDrOk = 0, kDrShort = 1, kDrBadMarker = 2, kDrBadFormat = 3, kDrBadRecord = 4, kDrTrailing = 5, kDrTooBig = 6;

struct DoorRec
{
    unsigned int flags, generation;
    int writerSlot;
    std::string key;
    int gate, state, lockWord, broken, hasLock, lockLevel, lockBroken;
    float hardness, health;
    DoorRec() : flags(0), generation(0), writerSlot(0), gate(0), state(0), lockWord(0), broken(0), hasLock(0), lockLevel(0), lockBroken(0),
                hardness(0.0f), health(0.0f) {}
};

/* ---- the id ---- */
/* the area square a door key names: its "@x,y@" field, as doorsync.h DoorKeySector reads it (at most four digits each). 1 = read. */
inline int DrKeySector(const char* key, int* sx, int* sy)
{
    if (key == 0 || sx == 0 || sy == 0) return 0;
    const char* p = key;
    int x = 0, y = 0, nx = 0, ny = 0;
    while (*p != 0 && *p != '@') ++p;
    if (*p != '@') return 0;
    ++p;
    while (*p >= '0' && *p <= '9') { if (++nx > 4) return 0; x = x * 10 + (*p - '0'); ++p; }
    if (nx == 0 || *p != ',') return 0;
    ++p;
    while (*p >= '0' && *p <= '9') { if (++ny > 4) return 0; y = y * 10 + (*p - '0'); ++p; }
    if (ny == 0 || *p != '@') return 0;
    *sx = x; *sy = y;
    return 1;
}
inline unsigned int DrHash(const std::string& s)
{
    unsigned int h = 2166136261u;
    for (size_t i = 0; i < s.size(); ++i) { h ^= (unsigned char)s[i]; h *= 16777619u; }
    return h;
}
inline bool DrKeyOk(const std::string& k)
{
    if (k.empty() || k.size() > (size_t)kDrKeyMax) return false;
    for (size_t i = 0; i < k.size(); ++i) { const unsigned char c = (unsigned char)k[i]; if (c < 0x20 || c == 0x7F) return false; }
    return true;
}
/* the door id of a door key; "" when the key is not a door key whose area square is on the grid */
inline std::string MakeDoorRecId(const std::string& key)
{
    int sx = -1, sy = -1;
    if (!DrKeyOk(key) || DrKeySector(key.c_str(), &sx, &sy) == 0 || sx < 0 || sx > kDrMaxSector || sy < 0 || sy > kDrMaxSector) return std::string();
    char b[48];
    std::sprintf(b, "door.%d.%d.#%08x", sx, sy, DrHash(key));
    return std::string(b);
}
/* any spelling of the prefix counts (file names ignore case); only the spelling MakeDoorRecId makes parses */
inline bool IsDoorRecId(const std::string& id)
{
    static const char kPrefix[] = "door.";
    if (id.size() < 5) return false;
    for (size_t i = 0; i < 5; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
inline int DrParseSector(const std::string& s, size_t* at, char stop, int* out)
{
    size_t i = *at;
    int v = 0, digits = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9')
    {
        if (digits > 0 && v == 0) return 0;   /* a leading zero: not the one spelling MakeDoorRecId makes */
        v = v * 10 + (s[i] - '0');
        ++digits; ++i;
        if (v > kDrMaxSector) return 0;
    }
    if (digits == 0 || i >= s.size() || s[i] != stop) return 0;
    *at = i + 1;
    *out = v;
    return 1;
}
/* 1 = exactly a spelling MakeDoorRecId makes (its area square into sx / sy when not 0); 0 = not a door id */
inline int DoorRecIdParse(const std::string& id, int* sx, int* sy)
{
    if (id.compare(0, 5, "door.") != 0) return 0;
    size_t at = 5;
    int a = 0, b = 0;
    if (DrParseSector(id, &at, '.', &a) == 0 || DrParseSector(id, &at, '.', &b) == 0) return 0;
    if (at >= id.size() || id[at] != '#') return 0;
    ++at;
    if (id.size() - at != 8) return 0;
    for (size_t i = at; i < id.size(); ++i) { const char c = id[i]; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0; }
    if (sx) *sx = a;
    if (sy) *sy = b;
    return 1;
}
/* the plugin's area index of an area square (build.cpp's sx * 64 + sy); -1 off the grid */
inline int DrAreaIndex(int sx, int sy) { return (sx < 0 || sx > kDrMaxSector || sy < 0 || sy > kDrMaxSector) ? -1 : sx * 64 + sy; }

/* ---- validity ---- */
inline bool DrNumberOk(float f) { return f == f && f > -kDrMaxNumber && f < kDrMaxNumber; }
inline bool DrBit(int v) { return v == 0 || v == 1; }
inline bool DoorRecValid(const DoorRec& r)
{
    return (r.flags & ~(kDrFlagSeed | kDrFlagState)) == 0 && !MakeDoorRecId(r.key).empty() && DrBit(r.gate) && DrBit(r.state) && r.lockWord >= 0 && r.lockWord <= 3
        && DrBit(r.broken) && DrBit(r.hasLock) && r.lockLevel >= 0 && r.lockLevel <= kDrLevelMax && DrBit(r.lockBroken)
        && DrNumberOk(r.hardness) && DrNumberOk(r.health);
}

/* ---- bytes ---- */
inline void DrPutU32(std::vector<char>* b, unsigned int v) { const size_t at = b->size(); b->resize(at + 4); std::memcpy(&(*b)[at], &v, 4); }
inline void DrPutF32(std::vector<char>* b, float v) { const size_t at = b->size(); b->resize(at + 4); std::memcpy(&(*b)[at], &v, 4); }
inline bool DrGet4(const char* p, size_t size, size_t* off, void* v)
{
    if (*off > size || size - *off < 4) return false;
    std::memcpy(v, p + *off, 4);
    *off += 4;
    return true;
}
inline bool DrGet1(const char* p, size_t size, size_t* off, int* v)
{
    if (*off >= size) return false;
    *v = (int)(unsigned char)p[*off];
    *off += 1;
    return true;
}
/* false = nothing written (*out emptied): the record breaks DoorRecValid */
inline bool EncodeDoorRec(std::vector<char>* out, const DoorRec& r)
{
    if (out == 0) return false;
    out->clear();
    if (!DoorRecValid(r)) return false;
    DrPutU32(out, kDrMarker);
    DrPutU32(out, kDrFormat);
    DrPutU32(out, r.flags);
    DrPutU32(out, r.generation);
    DrPutU32(out, (unsigned int)r.writerSlot);
    DrPutU32(out, (unsigned int)r.key.size());
    out->insert(out->end(), r.key.begin(), r.key.end());
    out->push_back((char)r.gate); out->push_back((char)r.state); out->push_back((char)r.lockWord); out->push_back((char)r.broken);
    out->push_back((char)r.hasLock);
    DrPutU32(out, (unsigned int)r.lockLevel);
    out->push_back((char)r.lockBroken);
    DrPutF32(out, r.hardness);
    DrPutF32(out, r.health);
    return true;
}
/* kDrOk: *out holds the record; anything else: refused, *out untouched */
inline int DecodeDoorRec(const char* p, size_t size, DoorRec* out)
{
    if (p == 0 || size < 24u) return kDrShort;
    if (size > (size_t)kDrMaxBytes) return kDrTooBig;
    size_t off = 0;
    unsigned int marker = 0, format = 0, len = 0, lv = 0;
    DoorRec r;
    DrGet4(p, size, &off, &marker);
    if (marker != kDrMarker) return kDrBadMarker;
    DrGet4(p, size, &off, &format);
    if (format != kDrFormat) return kDrBadFormat;
    if (!DrGet4(p, size, &off, &r.flags) || !DrGet4(p, size, &off, &r.generation) || !DrGet4(p, size, &off, &r.writerSlot) || !DrGet4(p, size, &off, &len))
        return kDrShort;
    if (len == 0 || len > kDrKeyMax) return kDrBadRecord;
    if (size - off < (size_t)len) return kDrShort;
    r.key.assign(p + off, len);
    off += len;
    if (!DrGet1(p, size, &off, &r.gate) || !DrGet1(p, size, &off, &r.state) || !DrGet1(p, size, &off, &r.lockWord) || !DrGet1(p, size, &off, &r.broken)
        || !DrGet1(p, size, &off, &r.hasLock) || !DrGet4(p, size, &off, &lv) || !DrGet1(p, size, &off, &r.lockBroken)
        || !DrGet4(p, size, &off, &r.hardness) || !DrGet4(p, size, &off, &r.health)) return kDrShort;
    r.lockLevel = (int)lv;
    if (off != size) return kDrTrailing;
    if (!DoorRecValid(r)) return kDrBadRecord;
    if (out) *out = r;
    return kDrOk;
}
inline const char* DoorDecodeWhy(int why)
{
    return why == kDrOk ? "ok" : why == kDrShort ? "cut short" : why == kDrBadMarker ? "not a door record (wrong marker)"
         : why == kDrBadFormat ? "an unknown format" : why == kDrBadRecord ? "a field out of range" : why == kDrTrailing ? "bytes after the last field"
         : why == kDrTooBig ? "larger than the byte cap" : "malformed";
}

/* ---- the world server ---- */
/* One write of door record `id` from slot `senderSlot`; holderSlot: the slot the area map names as the holder of the record's area
   (-1 nobody); exists / storedGen: a stored record and its generation; sameBytes: the bytes equal the stored file. coopbrec::kBrAccept,
   kBrRepeat (nothing to write) or a coopbrec refusal reason. *out (when not 0) gets the decoded record when it read. */
inline int DoorJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int holderSlot, int exists, unsigned int storedGen,
                          int sameBytes, DoorRec* out)
{
    if (DoorRecIdParse(id, 0, 0) == 0) return coopbrec::kBrRefuseBadId;
    DoorRec r;
    if (DecodeDoorRec(p, size, &r) != kDrOk) return coopbrec::kBrRefuseUnreadable;
    if (out != 0) *out = r;
    if (MakeDoorRecId(r.key) != id) return coopbrec::kBrRefuseWrongBox;
    if (senderSlot < 0 || r.writerSlot != senderSlot) return coopbrec::kBrRefuseWriter;
    if (holderSlot < 0 || senderSlot != holderSlot) return coopbrec::kBrRefuseNotWriter;
    if (exists != 0)
    {
        if ((r.flags & kDrFlagSeed) != 0) return coopbrec::kBrRefuseSeedExists;
        if (r.generation < storedGen) return coopbrec::kBrRefuseOlder;
        if (r.generation == storedGen) return (sameBytes != 0) ? coopbrec::kBrRepeat : coopbrec::kBrRefuseSameGen;
    }
    return coopbrec::kBrAccept;
}
/* A removal of door record `id`: only the area's holder removes one (a ruined building's doors). */
inline int DoorJudgeRemove(const std::string& id, int senderSlot, int holderSlot)
{
    if (DoorRecIdParse(id, 0, 0) == 0) return coopbrec::kBrRefuseBadId;
    if (senderSlot < 0 || holderSlot < 0 || senderSlot != holderSlot) return coopbrec::kBrRefuseNotWriter;
    return coopbrec::kBrAccept;
}

/* ---- the game ---- */
/* the area index of a door key: its "@x,y@" field - the area the world server judges the door's record by (its holder is the holder of
   the id's area, which is the key's, not the area the door's position falls in); -1 when the key names no area on the grid */
inline int DrKeyArea(const char* key)
{
    int sx = -1, sy = -1;
    if (DrKeySector(key, &sx, &sy) == 0) return -1;
    return DrAreaIndex(sx, sy);
}
/* T-1429 s4: THE SETTLED STATE. The engine's door state (doorsync.h: 0 closed, 1 open, 2 opening, 3 closing) as the record's: a door
   between the two is stored at the end it is moving to - opening is open, closing is closed - so a door caught mid-swing is laid where
   its swing would have left it, and a swing and its landing are one change (the landing moves nothing). Any other value reads closed. */
inline int DoorRecSettledState(int engineState) { return (engineState == 1 || engineState == 2) ? 1 : 0; }
/* T-1429 s4 review B1: 1 = the record's state byte is the door's real state (kDrFlagState). A record without the mark was written by a game
   of protocol 236 or older: its state byte is real for a gate only (an ordinary town door's held a seed's stale state, a player's door's a
   forced 0) - such a record never moves an ordinary door's open / shut, and its first write by this build carries the door's own state. */
inline int DoorRecStateReal(unsigned int flags) { return ((flags & kDrFlagState) != 0) ? 1 : 0; }
/* which of the record's facts a door's live values change: the open / closed state (every door's since T-1429 s4), the lock word, broken, the lock's
   level or hardness, the lock's broken flag, and (T-1333 fold 3, owner 1083 a) a town door's health - a hit's or a repair's health
   alone writes the record, so a half-bashed door looks the same on every game. Health rides with any write. */
const int kDrChState = 1, kDrChLock = 2, kDrChBroken = 4, kDrChLevel = 8, kDrChLockBroken = 16;
const int kDrChHardness = 32;   /* T-1082: a player's piece's door's lock hardness (a town door's rides kDrChLevel with its level) */
const int kDrChHealth = 64;     /* T-1333 fold 3: a town door's health (a player's piece's door's lives on its piece record: never this bit) */
const float kDrHealthEps = 0.01f;   /* T-1333 fold 3: health closer than this to the record's is no change (a hit moves it by ~1 of 16) */
/* 1 = two healths differ by more than kDrHealthEps (a NaN on either side differs) */
inline int DrHealthDiffers(float a, float b)
{
    const float d = a - b;
    return (d > kDrHealthEps || d < -kDrHealthEps || d != d) ? 1 : 0;
}
inline int DoorRecChangeMask(int haveRec, const DoorRec& rec, const DoorRec& live)
{
    if (haveRec == 0) return kDrChState | kDrChLock | kDrChBroken | kDrChLevel | kDrChLockBroken;   /* T-1429 s4: the state of every door */
    int m = 0;
    if (live.state != rec.state) m |= kDrChState;   /* T-1429 s4: an ordinary door's open / shut too */
    if (live.lockWord != rec.lockWord) m |= kDrChLock;
    if (live.broken != rec.broken) m |= kDrChBroken;
    if (live.hasLock != 0 && (live.lockLevel != rec.lockLevel || live.hardness != rec.hardness)) m |= kDrChLevel;
    if (live.hasLock != 0 && live.lockBroken != rec.lockBroken) m |= kDrChLockBroken;
    if (DrHealthDiffers(live.health, rec.health) != 0) m |= kDrChHealth;   /* T-1333 fold 3 */
    return m;
}
/* the words of a change mask, for the write's log line */
inline std::string DoorRecChangeWords(int m)
{
    std::string s;
    if (m & kDrChState) s += " open/closed";
    if (m & kDrChLock) s += " lock";
    if (m & kDrChBroken) s += " broken";
    if (m & kDrChLevel) s += " lock-level";
    if (m & kDrChLockBroken) s += " lock-broken";
    if (m & kDrChHardness) s += " lock-hardness";
    if (m & kDrChHealth) s += " health";
    return s.empty() ? std::string(" nothing") : s;
}
/* Whether this game writes the record for a door change. weHold: the holder of the key's area is this game (1), another game or nobody
   (0), not known yet (-1); laid: the row's record is laid; mask: DoorRecChangeMask; awaitStored: this door's seed was refused because
   the world has a record, and that record has not arrived yet; keyClash: the record kept under this id names another door (two keys
   hashed to one id). A change made before the lay, while the holder is not known, or while the stored record is awaited is HELD: the
   row is marked with the facts it moved and its lay writes only those over the record it has then (kDrLayWriteHeld,
   DoorRecHeldMerge) - nothing is ever written above a generation this game has not received. A change that moves none of the stored
   facts (a swing's landing: the record keeps the settled state) is neither written nor held; mask is measured from the record for a laid door and from the door's
   facts before any held change for one not laid. awaitStored also covers this game's own seed not yet confirmed (DoorRecAwaitWrite). */
const int kDrWrite = 0, kDrSkipNotHolder = 1, kDrHoldUntilLaid = 2, kDrSkipNoChange = 3, kDrSkipKeyClash = 4;
inline int DoorRecWriteDecide(int weHold, int laid, int mask, int awaitStored, int keyClash)
{
    if (keyClash != 0) return kDrSkipKeyClash;
    if (weHold == 0) return kDrSkipNotHolder;
    if (mask == 0) return kDrSkipNoChange;
    if (weHold < 0 || laid == 0 || awaitStored != 0) return kDrHoldUntilLaid;
    return kDrWrite;
}
/* A door at the lay (its area's record list is complete here). haveRec: a record of this door is kept; weHold as above; heldChange: a
   change of this door was held (DoorRecWriteDecide); awaitStored as above. A record with no held change is laid. The holder with a
   held change writes the facts it moved over the record (DoorRecHeldMerge, the newer facts); another game with one lays the record
   (while nobody holds the area, a state or lock change is marked and the lay waits: DoorRecMarkLayHold).
   No record: the holder seeds one from its own door, another game shows its own door until the holder's seed arrives. It waits (the
   row is tried again by the event that ends the wait) while a stored record or this game's seed's confirmation is awaited and the
   door has no record or a held change, or while the holder is not known and the answer decides. */
const int kDrLayWait = 0, kDrLayRecord = 1, kDrLaySeed = 2, kDrLayOwn = 3, kDrLayWriteHeld = 4;
/* T-1391 fix attempt 2 (F1774 / F1775): A NEW PIECE'S DOOR IS SEEDED AT ITS PLACEMENT, under the DOOR's own key. A door of a piece this
   game placed (placedHere) with no record (haveRec 0) and none awaited (await 0) whose lay waits because no holder can be named: with the
   link down (noNotebook) its record's state is queued in the outage journal under the door's record id, as every own door change
   with the link down is (doors.cpp's publish), once per door (queuedAlready). With the link up the lay seeds it once the area map names
   this game its holder (kDrLaySeed) - nothing queued. 1 = queue the seed now */
inline int DoorSeedAtPlaceDue(int placedHere, int haveRec, int await, int noNotebook, int queuedAlready)
{
    return (placedHere != 0 && haveRec == 0 && await == 0 && noNotebook != 0 && queuedAlready == 0) ? 1 : 0;
}
inline int DoorRecLayDecide(int haveRec, int weHold, int heldChange, int awaitStored)
{
    if (awaitStored != 0 && (haveRec == 0 || heldChange != 0)) return kDrLayWait;
    if (haveRec != 0 && heldChange == 0) return kDrLayRecord;
    if (weHold < 0) return kDrLayWait;
    if (haveRec != 0) return (weHold == 1) ? kDrLayWriteHeld : kDrLayRecord;
    return (weHold == 1) ? kDrLaySeed : kDrLayOwn;
}
/* the health a lay writes on a town door (T-1333 fold 3: the record's health is kept current by its holder - every hit's and repair's
   health is written): the record's, unless the door is newer than the record - doorNewer: this game's own door changed after this
   game's own record of it was written (a change not written yet: held, or its send failed), and the broken flags agree. A broken
   flag that differs always lays the record's health with it (a break or a mend carries its health), as the lay writes the broken flag. */
inline float DoorRecLayHealth(int recBroken, int liveBroken, float recHealth, float liveHealth, int doorNewer)
{
    if (recBroken != liveBroken) return recHealth;
    return (doorNewer != 0) ? liveHealth : recHealth;
}
/* doorNewer for DoorRecLayHealth: the row's own unwritten change (healthNew) counts only over a record this game wrote itself - another
   game's record (the area's holder's) is newer than anything this game did to the door - and (T-1333 fold 4, review LOW 3) only while
   this game holds the key's area now (weHold 1): a game that wrote the record and no longer holds the area takes the record */
inline int DoorRecDoorNewer(int healthNew, int recWriter, int mySlot, int weHold)
{
    return (healthNew != 0 && mySlot >= 0 && recWriter == mySlot && weHold == 1) ? 1 : 0;
}
/* T-1333 fold 4 (review MED 1): a town door's HEALTH-ONLY change (a hit or a repair step that broke or mended nothing) is written at
   most once every kDrHealthPaceMs per door; one noted sooner waits on the door tick until its time is up, so the last value is always
   written (the final write). A break, a mend and a lock change are not paced. 250 ms: the engine's repair step runs every frame (about
   60 a second), so a repair costs 4 writes a second per door instead of 60, and another game's view of the door lags by a quarter
   second at most - the same gap as a player door's repair asks (buildwire.h kBuildDoorRepairGapMs). */
const unsigned int kDrHealthPaceMs = 250u;
/* 1 = a waiting health-only change of a door is written now: no write carrying its health yet (haveLast 0), or the last one (lastAt)
   gapMs or more before now (wrap-safe) */
inline int DoorRecHealthPaceDue(int haveLast, unsigned int lastAt, unsigned int now, unsigned int gapMs)
{
    return (haveLast == 0 || (unsigned int)(now - lastAt) >= gapMs) ? 1 : 0;
}
/* T-1429 s4 review S2: a STATE-ONLY change of a door (its open / shut alone, every door's) is written at most once every kDrStatePaceMs
   per door; one settled sooner waits on the door tick until its time is up and is then written from the door as it is (the trailing
   write: the last settled state is always written - a door that came back to its record's state writes nothing). A change carrying any
   other fact is not paced and carries the state. 1000 ms: a door an NPC walks through (open, then shut a few seconds later) writes each
   settle; a door flapping faster writes once a second, never at the tick rate. 1 = this write waits. */
const unsigned int kDrStatePaceMs = 1000u;
inline int DoorRecStatePaceWaits(int words, int haveLast, unsigned int lastAt, unsigned int now)
{
    return (words == kDrChState && DoorRecHealthPaceDue(haveLast, lastAt, now, kDrStatePaceMs) == 0) ? 1 : 0;
}
/* T-1429 s4 review fold 2: A STATE CHANGE OWED BY ITS PACE when the door's area is left (the tick's trailing write needs a laid row, and the
   door may be gone with the area): written at once, from the state kept when the write was made to wait (no door read), over the record
   this game keeps - only while this game still holds the key's area (weHold 1; the world server takes no other game's write), with a record
   of the door kept here (haveRec), nothing awaited (a refused seed's stored record or this game's unconfirmed seed), and only when the owed
   state differs from that record's (a door that came back to it writes nothing). owedState: 0 / 1, else nothing owed. 1 = write it now.
   A hand-over seen only by a later area map (this game no longer holds the area) cannot be written by this game: dropped and counted -
   the live sync has carried the state to every game, and the new holder writes the door's next change. */
inline int DoorRecStateOwedFlush(int owedState, int weHold, int haveRec, int recState, int awaitStored)
{
    if (owedState != 0 && owedState != 1) return 0;
    if (weHold != 1 || haveRec == 0 || awaitStored != 0) return 0;
    return (owedState != recState) ? 1 : 0;
}
/* T-1429 s4 review S1: a record arriving from another game marks its door's next lay as an arrival's (DoorRecLayState) only when the
   door's area is already laid here - an arrival before the area's lay is part of that lay. 1 = mark it. */
inline int DoorRecArrivalMarks(int areaLaid) { return (areaLaid != 0) ? 1 : 0; }
/* a door laid showing its own (no record; another game or nobody held the key's area): once this game holds that area and still has
   no record, the door is laid again, which seeds it. 1 = lay it again. */
inline int DoorRecOwnRecheck(int ownShown, int haveRec, int weHold) { return (ownShown != 0 && haveRec == 0 && weHold == 1) ? 1 : 0; }
/* the record kept under a door's id, against the door: none kept, kept for this door, or kept for another key (a hash collision -
   that door is neither laid from it nor written, and counted) */
const int kDrKeptNone = 0, kDrKeptSame = 1, kDrKeptClash = 2;
inline int DoorRecKeptFor(int haveKept, int sameKey) { return (haveKept == 0) ? kDrKeptNone : ((sameKey != 0) ? kDrKeptSame : kDrKeptClash); }
/* the state a lay gives the door road's held word (T-1429 s4, with review B1 / S1). heldState: the door road's live word for the door here
   (0 / 1 known, else not); liveState: the door's own settled state; arrival: the lay follows ANOTHER game's record arriving for an area
   already laid here (not the area's own lay at its load). The rule:
   - a record whose state is not real (no kDrFlagState, an older build's) and an ordinary door: the old rule - a word already held, else the
     door's own (it is not moved by the record);
   - a record arriving after the area's lay while this game holds a live word for the door: the live word stays. The live sync and the
     record share no clock (the live word carries the holder's per-game publish count, the record its own generation), so their ages
     cannot be compared; the holder publishes a change live BEFORE it writes its record, so the live word is never older than the record
     that follows it, and a later swing's live word would otherwise be swung back by the record of the one before (review S1);
   - otherwise the record's: every door's at the area's lay (a relaunch, a new joiner, a rebuild), a gate's as always.
   The door road applies it through the engine's own setter or open / close call (doors.cpp ApplyToRow, the record's reason) - the road a
   gate's laid state always took. */
inline int DoorRecLayState(int gate, int stateReal, int arrival, int recState, int heldState, int liveState)
{
    const int heldKnown = (heldState == 0 || heldState == 1) ? 1 : 0;
    if (gate == 0 && stateReal == 0) return (heldKnown != 0) ? heldState : DoorRecSettledState(liveState);
    if (arrival != 0 && heldKnown != 0) return heldState;
    return (recState == 1) ? 1 : 0;
}
/* A queued removal of a door record (a ruined building's door, or a rebuilt town's record that names no door): kept while the key's
   area has no complete record list here or its holder is not known (a record not yet arrived is not a missing one); then sent by the
   holder when a record is kept for it, else dropped (none exists, or another game holds the area). A send that fails stays queued. */
const int kDrGoneWait = 0, kDrGoneSend = 1, kDrGoneDrop = 2;
inline int DoorRecGoneDecide(int listDone, int weHold, int haveRec)
{
    if (listDone == 0 || weHold < 0) return kDrGoneWait;
    return (weHold == 1 && haveRec != 0) ? kDrGoneSend : kDrGoneDrop;
}
/* An area whose town was rebuilt here (its saved buildings replaced): once the rebuild has run and the area's record list is complete
   and laid, and its holder is known, the holder removes the area's door records that name no live door here (DoorRecRebuiltRemoveList); another game drops the mark. */
const int kDrRebuiltWait = 0, kDrRebuiltSweep = 1, kDrRebuiltDrop = 2;
inline int DoorRecRebuiltDecide(int rebuiltAndLaid, int weHold)
{
    if (rebuiltAndLaid == 0 || weHold < 0) return kDrRebuiltWait;
    return (weHold == 1) ? kDrRebuiltSweep : kDrRebuiltDrop;
}
/* the next generation this game writes: above the record it knows and above any generation a refusal named */
inline unsigned int DoorRecNextGen(int haveRec, unsigned int gen, unsigned int floorGen)
{
    unsigned int g = (haveRec != 0) ? gen : 0u;
    if (floorGen > g) g = floorGen;
    return g + 1u;
}
/* a received record is kept when nothing is kept for its id or its generation is not below the kept one */
inline int DoorRecArrivalTakes(int haveKept, unsigned int keptGen, unsigned int gen) { return (haveKept == 0 || gen >= keptGen) ? 1 : 0; }
/* What a refusal of this game's write asks: older or the same generation with other bytes - another write is stored past it, so the
   change is written again above it (at most kDrRewriteCap times per record); a seed where a record exists - the stored record wins:
   the world server sends it back, it is laid, and nothing of this door is written until it has arrived; anything else - dropped. */
const int kDrRefuseRewrite = 0, kDrRefuseTakeStored = 1, kDrRefuseDrop = 2;
const int kDrRewriteCap = 3;
inline int DoorRecRefuseNext(int reason, int rewrites)
{
    if (reason == coopbrec::kBrRefuseOlder || reason == coopbrec::kBrRefuseSameGen) return rewrites < kDrRewriteCap ? kDrRefuseRewrite : kDrRefuseDrop;
    if (reason == coopbrec::kBrRefuseSeedExists) return kDrRefuseTakeStored;
    return kDrRefuseDrop;
}
/* A write refused because this game is not the door's writer while no record of the door is kept here (a seed sent on the area-map
   presumption before the world server named this game the area's holder - T1819): the door shows its own again, so the area map that
   names this game the holder seeds it (DoorsRecMapEvent); a refused change of a door that has a record keeps the record. 1 = shows its
   own. */
inline int DoorRecRefuseShowsOwn(int reason, int haveAfter) { return (reason == coopbrec::kBrRefuseNotWriter && haveAfter == 0) ? 1 : 0; }
/* The kept copy of a door record is this game's newest write as soon as it is sent (the next change is measured and numbered from it),
   and the last record that arrived from the world server is kept as the confirmed copy. A refusal of a write above the confirmed copy
   while this game's writes are pending (not taken back by an arrival since) puts the confirmed copy back, so a write the world server
   never took is not kept as the world's, whichever pending write was refused. 1 = put it back. */
inline int DoorRecRefuseRestores(int pending, int confHave, unsigned int confGen, unsigned int sentGen)
{
    return (pending != 0 && (confHave == 0 || sentGen > confGen)) ? 1 : 0;
}
/* The facts the holder writes at the lay for a change held before it: the stored facts the held changes moved (heldMask, the
   DoorRecChangeMask bits) from the door's live values, every other fact from the record - the save's lock, level or health never ride
   above the world's record. Health comes with the broken flag (a break or a mend carries it) or its own bit (T-1333 fold 3: a hit's or
   a repair's health held before the lay), else the record's. The open / closed state rides its bit for every door (T-1429 s4). */
inline DoorRec DoorRecHeldMerge(const DoorRec& rec, const DoorRec& live, int heldMask)
{
    DoorRec m = rec;
    /* T-1429 s4: every door's; review B1: over an older build's record (no kDrFlagState) an ordinary door's state byte is no fact, so the
       write that marks the record real carries the door's own state, whatever the held changes were */
    if ((heldMask & kDrChState) != 0 || (live.gate == 0 && DoorRecStateReal(rec.flags) == 0)) m.state = live.state;
    if ((heldMask & kDrChLock) != 0) m.lockWord = live.lockWord;
    if ((heldMask & kDrChLock) != 0 && (live.lockWord & 1) != 0) m.state = live.state;   /* a locked door is shut: never written open and locked */
    if ((heldMask & kDrChBroken) != 0) { m.broken = live.broken; m.health = live.health; }
    if ((heldMask & kDrChHealth) != 0) m.health = live.health;   /* T-1333 fold 3 */
    if ((heldMask & kDrChLevel) != 0 && live.hasLock != 0) { m.hasLock = live.hasLock; m.lockLevel = live.lockLevel; m.hardness = live.hardness; }
    if ((heldMask & kDrChLockBroken) != 0 && live.hasLock != 0) { m.hasLock = live.hasLock; m.lockBroken = live.lockBroken; }
    if ((heldMask & kDrChHardness) != 0 && live.hasLock != 0) { m.hasLock = live.hasLock; m.hardness = live.hardness; }
    return m;
}
/* this game's own seed, sent and not yet confirmed (the world server's answer, DoorRecEchoConfirms): nothing is written above it, as while a refused seed's stored record
   is awaited - if the world server holds another game's seed, a write above this game's would be taken over theirs and the stored
   record that follows the refusal dropped as older. 1 = unconfirmed. */
inline int DoorRecSeedUnconfirmed(int pending, unsigned int flags) { return (pending != 0 && (flags & kDrFlagSeed) != 0) ? 1 : 0; }
/* a change of this door waits (is held) rather than written: a refused seed's stored record, or this game's unconfirmed seed */
inline int DoorRecAwaitWrite(int awaitStored, int pending, unsigned int flags)
{
    return (awaitStored != 0 || DoorRecSeedUnconfirmed(pending, flags) != 0) ? 1 : 0;
}
/* the world server's answer to this game's taken write (RECORD_SEQ) names the stamp the write was sent with: it confirms the pending
   write sent with that stamp (the kept copy is what was sent, and becomes the confirmed copy). Another stamp, no stamp, no stamp kept
   or no pending write confirms nothing. 1 = confirmed. */
inline int DoorRecEchoConfirms(int pending, long long sentStamp, int hasStamp, long long echoStamp)
{
    return (pending != 0 && hasStamp != 0 && sentStamp != 0 && echoStamp == sentStamp) ? 1 : 0;
}
/* ---- A WRITE LOST WITH ITS LINK ----
   "Sent" is not "stored": the world server can stop between taking the bytes and storing them, and its answer never comes on a later
   link. A write still pending when its link is gone (sentLink: the link it was sent on, link: the one now) is LOST until the stored
   record says otherwise: the kept copy goes back to the confirmed one (what every other game lays), and the lost copy is kept beside
   it for the door's lay (DoorRecLostLay). 1 = this call put the confirmed copy back. */
inline int DoorRecLinkSettle(long link, long sentLink, int* pending, long long* sentStamp, DoorRec* r, int* have, const DoorRec& conf, int confHave,
                             int* lost, DoorRec* lostRec)
{
    return lostwrite::LostSettle(link, sentLink, pending, sentStamp, r, have, conf, confHave, lost, lostRec);
}
/* A record arriving for a door whose write is lost. This game's own: the lost write or a later one means it was stored after all, an
   earlier one that the lost change is still missing. Another game's: the confirmed copy again (sent anew on this link) changes
   nothing, any other means that game changed the door since - the world's record wins. 1 = the write is still lost. */
inline int DoorRecLostStands(const DoorRec& lostRec, int confHave, const DoorRec& conf, const DoorRec& arrived, int mySlot)
{
    return lostwrite::LostStands(lostRec, confHave, conf, arrived, mySlot);
}
/* the holder answer for the lay of a door with a lost write: while nobody holds its area the lay waits for the next area map (this game
   may be named then) instead of giving the change up. weHold as DoorRecWriteDecide's */
inline int DoorRecLostHold(int weHold, int nobodyHolds) { return lostwrite::LostHold(weHold, nobodyHolds); }
/* What the lay of a door with a lost write does (what: DoorRecLayDecide's answer, asked with the lost write as a held change; carried:
   the door here was laid since its row was made, so it shows this game's newest state, a change made after the link went down
   included). The holder of the area sends the change again - from the door when it carries it, else (the area was loaded again since)
   the lost copy is laid on the door first. Another game holds the area: the world's record is laid and the change is dropped. No
   record in the world: the holder seeds, and its state goes out live too. A lay that waits, or shows its own, keeps the lost write. */
const int kDrLostNone = 0, kDrLostSendDoor = 1, kDrLostLayCopy = 2, kDrLostWorldWins = 3, kDrLostSeeded = 4;
inline int DoorRecLostLay(int lost, int what, int carried)
{
    if (lost == 0) return kDrLostNone;
    if (what == kDrLayWriteHeld) return (carried != 0) ? kDrLostSendDoor : kDrLostLayCopy;
    if (what == kDrLayRecord) return kDrLostWorldWins;
    return (what == kDrLaySeed) ? kDrLostSeeded : kDrLostNone;
}
/* Whether the lay of a record that arrived after its area's lay keeps the held word (DoorRecLayState's arrival): only a LIVE word is
   kept. A held word an earlier record's lay put there (heldOfRecord) is that older record's, so the newer record is laid - without
   this a door whose live word never came (the links were just made) would stay at the older record's state. */
inline int DoorRecArrivalKeepsLive(int arrived, int heldOfRecord) { return (arrived != 0 && heldOfRecord == 0) ? 1 : 0; }
/* The stamp of a door write: the clock's second, or one past the last write's (last) - never the same twice. The world server's answer
   names a write by its stamp, so of two writes in one second the first one's answer would confirm the second too, and the second's loss
   would never be seen. */
inline long long DoorRecNextStamp(long long last, long long now) { return (now > last) ? now : last + 1; }
/* The kept record's state as DoorRecStateOwedFlush asks for it: -1 (written whatever the owed state is) while a write is lost - the kept
   record is the world's then, and the lost write's other facts are still missing there. */
inline int DoorRecOwedRecState(int have, int lost, int recState) { return (have != 0 && lost == 0) ? recState : -1; }
/* A write of a door with a lost write that waits for its pace: the lost write is the door as it is now (live, its lock too), numbered as
   the lost one was. */
inline DoorRec DoorRecLostNewest(const DoorRec& lostRec, const DoorRec& live)
{
    DoorRec n = live;
    n.flags = lostRec.flags; n.generation = lostRec.generation; n.writerSlot = lostRec.writerSlot;
    return n;
}
/* ---- A DOOR CHANGE NOBODY COULD STORE ----
   Only the holder of a door's area writes its record, so an open, a shut or a lock made here while NOBODY holds the area has no writer: it
   is MARKED, and judged again at the events that can end its wait (an applied area map, the end of its report, the door's lay) - never on
   a clock. A write of this game's the world server refused because this game had just stopped holding the area is marked too, with
   `refused` set. The mark is apart from a lost write, which outlives the area's leave on purpose: a mark ends there. */
/* the facts a mark carries: the open / closed state and the lock word. A hit's or a repair's health alone, or another game holding the
   area (its report road tells that holder), marks nothing. mask: DoorRecChangeMask's bits; changed: the write is a state or lock change
   made here */
inline int DoorRecMarkBits(int nobodyHolds, int changed, int mask)
{
    return (nobodyHolds != 0 && changed != 0) ? (mask & (kDrChState | kDrChLock)) : 0;
}
/* a refused write is marked: refused as not the holder's, the confirmed copy put back (undone), a record of the door kept (a door with none
   shows its own and is seeded, DoorRecRefuseShowsOwn), and not itself a lost change sent again (resent: that door is laid instead) */
inline int DoorRecMarkRefused(int reason, int undone, int resent, int haveAfter)
{
    return (reason == coopbrec::kBrRefuseNotWriter && undone != 0 && resent == 0 && haveAfter != 0) ? 1 : 0;
}
/* who holds the area of a marked door. weHold as DoorRecWriteDecide's; nobodyHolds tells its 0 apart */
const int kDrHolderUnknown = 0, kDrHolderNobody = 1, kDrHolderThis = 2, kDrHolderOther = 3;
inline int DoorRecMarkHolder(int weHold, int nobodyHolds)
{
    if (weHold == 1) return kDrHolderThis;
    if (weHold < 0) return kDrHolderUnknown;
    return (nobodyHolds != 0) ? kDrHolderNobody : kDrHolderOther;
}
/* The holder a mark is judged by. Only an answer of the link in use counts, with the area's record list here: until then the world can hold a
   newer record of the door this game has not seen, and the change must not go out over it. linkReset: the door records were reset for the
   link in use; listHere: the area's record list is complete on it */
inline int DoorRecMarkHolderOnLink(int linkReset, int listHere, int holder) { return (linkReset != 0 && listHere != 0) ? holder : kDrHolderUnknown; }
/* While the world server is not heard (no link, or no fresh area map) no game can store a change, whoever held the area: its state and lock
   are marked, and the facts left here (mask: DoorRecChangeMask's bits), a break or the health, are held for the door's lay. */
inline int DoorRecNoLinkLeft(int mask) { return mask & ~(kDrChState | kDrChLock); }
/* 1 = the world's record is newer than the marked change: another game wrote one that is not the record the change was made over (base; no
   base: the area's record list was here and had none for the door - a list still on its way is DoorRecMarkArrive's).
   This game's own record is never newer: its write ends the mark when it goes out */
inline int DoorRecMarkRecordNewer(int baseHave, unsigned int baseGen, int baseWriter, int have, unsigned int gen, int writer, int mySlot)
{
    if (have == 0 || (mySlot >= 0 && writer == mySlot)) return 0;
    return (baseHave != 0 && gen == baseGen && writer == baseWriter) ? 0 : 1;
}
/* the marked change's report to another game that holds the area: not begun for this holder, running (sent again until it ends), ended
   with no holder's word, or over because the door is again as the holder has it */
const int kDrReportNone = 0, kDrReportRunning = 1, kDrReportEnded = 2, kDrReportAgreed = 3;
inline int DoorRecMarkReport(int begun, int pending, int abandoned)
{
    if (begun == 0) return kDrReportNone;
    if (abandoned != 0) return kDrReportEnded;
    return (pending != 0) ? kDrReportRunning : kDrReportAgreed;
}
/* WHAT A MARKED DOOR DOES NOW.
   - the world's record is newer: the mark ends and that record is laid (kDrMarkOlder);
   - this game holds the area: the door goes out live and its record is written (kDrMarkStore), whatever another game changed on the same
     door meanwhile - but a refused write waits while `refused` stands (DoorRecMarkSee ends that);
   - nobody holds it, or the holder is not known: the mark waits;
   - another game holds it: the change is reported to it (kDrMarkReport) and the door is left as it is while the report runs; only a report
     that ended with no answer lays the world's record (kDrMarkLayWorld), and one that ended in agreement is over (kDrMarkOver). */
const int kDrMarkNone = 0, kDrMarkWait = 1, kDrMarkStore = 2, kDrMarkReport = 3, kDrMarkLayWorld = 4, kDrMarkOlder = 5, kDrMarkOver = 6, kDrMarkSay = 7;
inline int DoorRecMarkDecide(int marked, int holder, int recordNewer, int refused, int report)
{
    if (marked == 0) return kDrMarkNone;
    if (recordNewer != 0) return kDrMarkOlder;
    if (holder == kDrHolderThis) return (refused != 0) ? kDrMarkWait : kDrMarkStore;
    if (holder != kDrHolderOther) return kDrMarkWait;
    if (report == kDrReportNone) return kDrMarkReport;
    if (report == kDrReportRunning) return kDrMarkWait;
    return (report == kDrReportEnded) ? kDrMarkLayWorld : kDrMarkOver;
}
/* the holder answer for the lay of a marked door (markDo: DoorRecMarkDecide's): while the mark waits or its report runs, a door that has a
   record waits too (-1) instead of being put back to that record; with no record there is nothing to lay over it */
inline int DoorRecMarkLayHold(int markDo, int haveRec, int weHold)
{
    return (haveRec != 0 && (markDo == kDrMarkWait || markDo == kDrMarkReport)) ? -1 : weHold;
}
/* 1 = a holder's live word (state, lockWord) says what the marked change made: the change reached that holder */
inline int DoorRecMarkSameWord(int mask, int markState, int markLock, int state, int lockWord)
{
    return (((mask & kDrChState) == 0 || markState == state) && ((mask & kDrChLock) == 0 || markLock == lockWord)) ? 1 : 0;
}
/* THE MARK OF ONE DOOR, and the events that move it (the door road keeps one per door key and feeds it, doors.cpp DrMark). */
struct DoorRecMark
{
    int mask;                 /* what was changed: kDrChState, kDrChLock */
    int state, lockWord;      /* the door's state and lock word as the change left them */
    int baseOpen;             /* the area's record list was not here yet at the change: the first record to come was there before it */
    int baseHave;             /* the world's record the change was made over: any, its generation and writer */
    unsigned int baseGen;
    int baseWriter;
    int refused;              /* the world server refused its write: it waits (DoorRecMarkSee ends the wait) */
    int refusals;             /* ... that often in a row under one holder view */
    unsigned int refusedMap;  /* the area map in force at the refusal */
    int reported, reportedTo; /* its report was begun, and to which slot (-1 = not known) */
    DoorRecMark() : mask(0), state(0), lockWord(0), baseOpen(0), baseHave(0), baseGen(0), baseWriter(0), refused(0), refusals(0), refusedMap(0), reported(0), reportedTo(-1) {}
};
/* A change is marked. fresh: the door had no mark, so its base is taken: the confirmed record kept here (confHave, confGen, confWriter);
   listHere: the area's record list is complete here */
inline void DoorRecMarkPut(DoorRecMark* m, int fresh, int bits, int state, int lockWord, int listHere, int confHave, unsigned int confGen, int confWriter)
{
    if (fresh != 0)
    {
        m->baseOpen = (listHere == 0) ? 1 : 0;
        m->baseHave = (confHave != 0) ? 1 : 0; m->baseGen = (confHave != 0) ? confGen : 0u; m->baseWriter = (confHave != 0) ? confWriter : 0;
    }
    m->mask |= bits; m->state = state; m->lockWord = lockWord;
    m->refused = 0; m->reported = 0; m->reportedTo = -1;
}
/* A record of the marked door arrived. 1 = it is newer than the change, whose mark ends. The first one of a list that was still on its way
   at the change is what the world already had: the change was made over it. */
inline int DoorRecMarkArrive(DoorRecMark* m, int listHere, unsigned int gen, int writer, int mySlot)
{
    const int first = (m->baseOpen != 0 && listHere == 0) ? 1 : 0;
    m->baseOpen = 0;
    if (first != 0) { m->baseHave = 1; m->baseGen = gen; m->baseWriter = writer; return 0; }
    return DoorRecMarkRecordNewer(m->baseHave, m->baseGen, m->baseWriter, 1, gen, writer, mySlot);
}
/* the marked change's write was refused. before: the refusals the write already carried (its earlier mark's); mapSeq: the map in force */
inline void DoorRecMarkRefuse(DoorRecMark* m, int before, unsigned int mapSeq)
{
    m->refused = 1; m->refusals = before + 1; m->refusedMap = mapSeq;
}
/* A new world-server link: the change stays marked over the record it was made over (base), so the new link's list still tells a newer record
   from that one. What the old link's games were told or answered is over: a report is begun again, a refused write may go. */
inline void DoorRecMarkNewLink(DoorRecMark* m)
{
    m->refused = 0; m->refusals = 0; m->refusedMap = 0; m->reported = 0; m->reportedTo = -1;
}
/* THE CHANGE KEPT WHILE THE WORLD SERVER IS NOT HEARD. A door never laid here (wasLaid 0) shows its save's state, and the world's record of it,
   not seen yet, can hold another player's lock: with no mark on it, an opening or a shutting alone is no change to keep - its lay takes the
   record. A lock set or taken off (baseLock, liveLock: the words before and now) counts, with the state; a locked door opened by one who may
   (its lock word stays above 0) does not. Returns the mask left. */
inline int DoorRecNoLinkTakes(int mask, int wasLaid, int marked, int baseLock, int liveLock)
{
    const int lockMoved = ((mask & kDrChLock) != 0 && (baseLock != 0) != (liveLock != 0)) ? 1 : 0;
    return (wasLaid == 0 && marked == 0 && lockMoved == 0) ? (mask & ~(kDrChState | kDrChLock)) : mask;
}
/* THE FACTS A CHANGE IS MEASURED FROM on a door not laid (DrBaseTake): they must be the door as it was before the change. 1 = they are taken
   now: the row has none and is not laid - asked when a link reset ends its lay, right before this game changes the door, and by the tick. */
inline int DoorRecBaseDue(int laid, int baseHave) { return (laid == 0 && baseHave == 0) ? 1 : 0; }
/* the same at a link reset: facts already there are taken again too, unless a change measured from them still waits (a mark, or held for the lay) */
inline int DoorRecBaseAtReset(int baseHave, int marked, int held) { return (baseHave == 0 || (marked == 0 && held == 0)) ? 1 : 0; }
/* 1 = a break, or a lock word no engine call named, noted on a door is a change of play, measured from its facts: its record is laid, or the world server is not heard (noWord) and
   either a change is held already or the door was laid before its lay ended (wasLaid). Else it is the load's own repair step, part of the facts. */
inline int DoorRecBreakMeasured(int laid, int held, int wasLaid, int baseHave, int noWord)
{
    return (laid != 0 || (noWord != 0 && (held != 0 || (wasLaid != 0 && baseHave != 0)))) ? 1 : 0;
}
/* The marked change of a door this game no longer has (its area was left while the world server was not heard) as a LOST WRITE of this game's:
   the marked facts over the record known here (base), numbered gen as this game's next write. */
inline DoorRec DoorRecMarkLostRec(const DoorRec& base, const DoorRecMark& m, unsigned int gen, int mySlot)
{
    DoorRec r = base;
    if ((m.mask & kDrChState) != 0) { r.state = m.state; r.flags |= kDrFlagState; }
    if ((m.mask & kDrChLock) != 0) r.lockWord = m.lockWord;
    r.generation = gen; r.writerSlot = mySlot;
    return r;
}
/* how many maps after its last refusal a change refused `refusals` times in a row goes out again: 1, 2, 4, 8 .. */
inline unsigned int DoorRecMarkMapGap(int refusals)
{
    const int n = refusals - 1;
    return 1u << (n < 0 ? 0 : (n > 20 ? 20 : n));
}
/* The holder of the area as the map in force (mapSeq) says it, seen by the mark. newly: this map newly gives this game the area.
   A refused write may go again once the holder has changed. The loss of the area can also stay hidden here (two maps read as one, a map
   passed over while a world loads): then this game is named holder before and after, and no change of holder ever comes. So a map that
   names this game ends the wait too, after DoorRecMarkMapGap maps: the wait ends however the area came back, and a view that stays wrong
   is answered with ever rarer writes, not one per map. A report belongs to the holder it was begun for: another one is told afresh. */
inline void DoorRecMarkSee(DoorRecMark* m, int holder, int holderSlot, unsigned int mapSeq, int newly)
{
    if (holder == kDrHolderNobody || holder == kDrHolderOther || newly != 0) { m->refused = 0; m->refusals = 0; }
    else if (holder == kDrHolderThis && m->refused != 0 && mapSeq - m->refusedMap >= DoorRecMarkMapGap(m->refusals)) m->refused = 0;
    if (holder == kDrHolderNobody || holder == kDrHolderThis) m->reported = 0;
    if (holder == kDrHolderOther && m->reported != 0 && holderSlot >= 0)
    {
        if (m->reportedTo >= 0 && m->reportedTo != holderSlot) m->reported = 0;
        else m->reportedTo = holderSlot;
    }
}
/* DoorRecMarkDecide for the mark as it stands, with two cases in which another game holds the area but no report can run: the change is
   said once and the mark ends (kDrMarkSay).
   - holdsPlace: the door stands across the area line from its key and this game holds the ground it stands on. The live road goes by that
     ground: this game's word is the holder's there and nobody answers it, so there is no report to wait for;
   - no record tells the world's state (realRec 0): nothing can be told to differ from it.
   have, gen, writer: the confirmed record kept; pending, abandoned: the row's report as the door road runs it. */
inline int DoorRecMarkJudge(const DoorRecMark& m, int holder, int holdsPlace, int have, unsigned int gen, int writer, int realRec, int mySlot, int pending, int abandoned)
{
    const int v = DoorRecMarkDecide(1, holder, DoorRecMarkRecordNewer(m.baseHave, m.baseGen, m.baseWriter, have, gen, writer, mySlot), m.refused,
                                    DoorRecMarkReport(m.reported, pending, abandoned));
    if (holder != kDrHolderOther || v == kDrMarkOlder) return v;
    return (holdsPlace != 0 || (realRec == 0 && v == kDrMarkReport)) ? kDrMarkSay : v;
}
/* The change held for a door's lay without the facts `bits` (a mark took them over, or a newer word ended them). A mark's facts are a held
   change only while a lay runs: left on the door they would outlive the mark. */
inline int DoorRecHeldLess(int heldMask, int bits) { return heldMask & ~bits; }
/* A HOLDER'S LIVE WORD FOR A DOOR WHOSE KEY LIES IN THIS GAME'S AREA. A door can stand across the area line from its key: the game that holds
   the ground sends the live word, and only the holder of the key's area may write the record - so the change is written by the game that
   takes the word. 1 = write it: this game holds the key's area (weHoldKey, settled), the word is another game's, and its state or lock
   differs from the record kept here (this game's own write counts at once, so a word said again writes nothing). */
inline int DoorRecWordWrites(int weHoldKey, int fromSelf, int haveRec, const DoorRec& rec, int state, int lockWord)
{
    if (weHoldKey != 1 || fromSelf != 0) return 0;
    if (haveRec == 0) return 1;
    return (rec.state != state || rec.lockWord != lockWord) ? 1 : 0;
}
/* such a word kept until the door tick writes it: 0 = none, else its state (0 / 1) and lock word (0..3) */
inline int DoorRecWordPack(int state, int lockWord) { return 1 + (state != 0 ? 1 : 0) + 2 * (lockWord & 3); }
inline int DoorRecWordState(int packed) { return (packed - 1) & 1; }
inline int DoorRecWordLock(int packed) { return ((packed - 1) >> 1) & 3; }
/* A rebuilt town's area: the kept records whose key names no live door here are removed - no row, and a complete walk of the loaded
   buildings finds no door for it (kDrResolveNoDoor); a live door, or a walk that could not tell, keeps the record. ids[i] is judged by
   resolve[i]; returns the ids to remove. */
const int kDrResolveFound = 0, kDrResolveNoDoor = 1, kDrResolveUnsure = 2;
inline std::vector<std::string> DoorRecRebuiltRemoveList(const std::vector<std::string>& ids, const std::vector<int>& resolve)
{
    std::vector<std::string> out;
    for (size_t i = 0; i < ids.size() && i < resolve.size(); ++i)
        if (resolve[i] == kDrResolveNoDoor) out.push_back(ids[i]);
    return out;
}
/* ---- T-1082: A PLAYER'S PIECE'S DOOR ----
   A door of a player's piece (a house or gate a player built, or a house a player bought in town - the buyer's piece from the purchase)
   has its lock level, broken flags and health on its piece record (piecerec.h, the LIVE part's doors) - their one source. Its door
   record carries only the facts no piece record holds: the lock word, its open / closed state (T-1429 s4: every door's - the piece
   record's LIVE doors carry health, level and flags only, no state, so the door record stays its one source) and the lock's hardness (with
   whether the door has a lock, which says only whether the hardness means anything). Its other fields are 0, and nothing of them is
   compared, merged or laid for it. A bought house's door keeps the record its town door had (same key, same id): the purchase changes
   which fields are read, and its first write as a player's door drops the rest.
   THE MARK (review MED 1): a player door's record carries health -1 (kDrPlayerMark; DrNumberOk accepts it, no format change) and a
   town door's never less than 0 (DoorRecTownFields), so the record says its own kind. A game whose own view of the door still says
   town (the purchase not arrived yet) reads the record's kind (DoorRecKindFor): it lays only the lock word, a gate's state and the
   hardness from a player record - never level, broken flags or health - and its change of that door is written as a player write
   (the player field set, the mark kept), never a town write over it. */
const int kDrPlayerFacts = kDrChState | kDrChLock | kDrChHardness;
const float kDrPlayerMark = -1.0f;
inline int DoorRecIsPlayer(const DoorRec& r) { return (r.health < 0.0f) ? 1 : 0; }
/* the kind a door's record is written and laid as: localKind is this game's own view (1 a player's piece, 0 a town's, -1 unreadable -
   no record either way); a kept record of the door marked as a player's makes it a player door whatever that view says */
inline int DoorRecKindFor(int localKind, int haveRec, const DoorRec& rec)
{
    if (localKind < 0) return -1;
    return (haveRec != 0 && DoorRecIsPlayer(rec) != 0) ? 1 : localKind;
}
/* a town door's record as written: its live values, health never below 0 (a negative health would read as the player mark) */
inline DoorRec DoorRecTownFields(const DoorRec& live)
{
    DoorRec t = live;
    if (!(t.health >= 0.0f)) t.health = 0.0f;
    return t;
}
inline DoorRec DoorRecPlayerFields(const DoorRec& live)
{
    DoorRec p;
    p.flags = live.flags; p.generation = live.generation; p.writerSlot = live.writerSlot;
    p.key = live.key;
    p.gate = live.gate;
    p.state = live.state;   /* T-1429 s4: every door's (a gate's only before) */
    p.lockWord = live.lockWord;
    p.hasLock = live.hasLock;
    p.hardness = (live.hasLock != 0) ? live.hardness : 0.0f;
    p.health = kDrPlayerMark;   /* the record's own kind (review MED 1) */
    return p;
}
/* which of a player door's facts its live values change (both read through DoorRecPlayerFields) */
inline int DoorRecPlayerChangeMask(int haveRec, const DoorRec& rec, const DoorRec& live)
{
    if (haveRec == 0) return kDrChState | kDrChLock | (live.hasLock != 0 ? kDrChHardness : 0);   /* T-1429 s4: every door's state */
    int m = 0;
    if (live.state != rec.state) m |= kDrChState;
    if (live.lockWord != rec.lockWord) m |= kDrChLock;
    if (live.hasLock != 0 && live.hardness != rec.hardness) m |= kDrChHardness;
    return m;
}
/* the change mask of a door of either kind: a player's piece's door (player 1) reads its own field set only */
inline int DoorRecChangeMaskFor(int player, int haveRec, const DoorRec& rec, const DoorRec& live)
{
    return (player != 0) ? DoorRecPlayerChangeMask(haveRec, DoorRecPlayerFields(rec), DoorRecPlayerFields(live))
                         : DoorRecChangeMask(haveRec, rec, live);
}
/* the record the holder writes at the lay for a player door's held change: the player facts the held changes moved from the door, the
   rest of its field set from the record, nothing else (a bought house's town record loses its other fields with it) */
inline DoorRec DoorRecPlayerHeldMerge(const DoorRec& rec, const DoorRec& live, int heldMask)
{
    return DoorRecPlayerFields(DoorRecHeldMerge(DoorRecPlayerFields(rec), DoorRecPlayerFields(live), heldMask & kDrPlayerFacts));
}
/* The lost write as a door of this kind takes it (player: 1 a player's piece's door, 0 a town's). A lost player write carries none of a
   town door's facts (level 0, health -1): when the purchase was lost with it the door is a town's again, and only the state and the lock
   word come from it - level, broken flags, hardness and health stay the world's record's (known). A player's door takes the player field
   set only, its mark kept. */
inline DoorRec DoorRecLostCopyFor(int player, const DoorRec& known, const DoorRec& lostRec)
{
    if (player != 0) return DoorRecPlayerFields(lostRec);
    if (DoorRecIsPlayer(lostRec) == 0) return lostRec;
    DoorRec o = known;
    o.state = lostRec.state; o.lockWord = lostRec.lockWord;
    o.flags |= (lostRec.flags & kDrFlagState);
    return o;
}
/* whether a lay writes the record's lock hardness on the door: both have a lock and the two differ (a door of either kind) */
inline int DoorRecLayHardness(int recHasLock, int liveHasLock, float recHardness, float liveHardness)
{
    return (recHasLock != 0 && liveHasLock != 0 && recHardness != liveHardness) ? 1 : 0;
}
/* A piece taken away by a dismantle (the engine's step, the mod's REMOVE, the panel's own): its isDismantled read before and after the
   step (-1 not read) - only a real 0 -> 1 flip takes the piece away, and with it its doors' records, queued as a ruin's are and sent by
   the holder of each key's area (DoorRecGoneDecide), so a piece built again on the same spot starts from its own door (bug class 483:
   a record that outlives what it marks). 1 = remove. */
inline int DoorRecDismantleRemoves(int before, int after) { return (before == 0 && after == 1) ? 1 : 0; }

/* ONE RECORD PER DOOR PER TICK. A door can change more than once inside one engine update (a lever lock of an open door: the door
   shuts, then the engine's lock lands on it), and a stored fact can be written straight into a door (its lock level). Every such change
   of the tick is gathered as an entry and merged here: each door gets ONE write, in the order of its first entry, with its final state
   and lock word (the last entry that carries each; -1 = read off the door at the write) and the facts moved between the tick's own
   entries (moved: kDrChState, kDrChLock). The facts moved since the door's record are measured at the write itself. */
struct DoorRecTickEntry { std::string key; int state; int lockWord; };
struct DoorRecTickWrite { std::string key; int state; int lockWord; int entries; int moved; };
inline DoorRecTickEntry DoorRecTickMake(const std::string& key, int state, int lockWord)
{
    DoorRecTickEntry e;
    e.key = key; e.state = (state >= 0) ? DoorRecSettledState(state) : -1; e.lockWord = lockWord;   /* T-1429 s4: a swing counts at its end */
    return e;
}
inline std::vector<DoorRecTickWrite> DoorRecTickMerge(const std::vector<DoorRecTickEntry>& in)
{
    std::vector<DoorRecTickWrite> out;
    for (size_t i = 0; i < in.size(); ++i)
    {
        const DoorRecTickEntry& e = in[i];
        if (e.key.empty()) continue;
        size_t j = 0;
        while (j < out.size() && out[j].key != e.key) ++j;
        if (j == out.size())
        {
            DoorRecTickWrite n;
            n.key = e.key; n.state = -1; n.lockWord = -1; n.entries = 0; n.moved = 0;
            out.push_back(n);
        }
        DoorRecTickWrite& w = out[j];
        if (e.state >= 0)
        {
            if (w.state >= 0 && w.state != e.state) w.moved |= kDrChState;
            w.state = e.state;
        }
        if (e.lockWord >= 0)
        {
            if (w.lockWord >= 0 && w.lockWord != e.lockWord) w.moved |= kDrChLock;
            w.lockWord = e.lockWord;
        }
        ++w.entries;
    }
    return out;
}
/* the facts a merged write names: those it moved since the door's record (mask) and those moved between the tick's entries (tickMoved;
   the open / closed state of every door since T-1429 s4). Nothing when the write moved nothing since the record - a change and its
   undo inside one tick is no change, and no write. */
inline int DoorRecTickWords(int mask, int tickMoved)
{
    if (mask == 0) return 0;
    return mask | (tickMoved & (kDrChState | kDrChLock));
}
/* T-1429 s4: a write that carries an ORDINARY door's open / closed state (its state moved, the door is no gate) - the one the record
   line '[DOOR] record state' names. 1 = it does. */
inline int DoorRecOrdinaryStateWrite(int gate, int words) { return (gate == 0 && (words & kDrChState) != 0) ? 1 : 0; }

/* T-1400 (T-1353 folded, owner 1750 a; F1184 design A): THE OWED DOOR KEYS. A door record of a laid area whose door has no entry in the
   door road here is OWED: its key is kept per area until the door is found by its key (one walk of the listed buildings, on an event) or
   registers by itself, its record is removed, or the area is left. Who adds a key: the lay (a record with no entry), a record arriving for
   a laid area with no entry, and the five drop sites (the dropped entry has a record and its area is laid - a drop before the lay is the
   lay's to add). Never a clock. */
inline int DoorRecOwedAtLay(int haveRec, int hasRow) { return (haveRec != 0 && hasRow == 0) ? 1 : 0; }
inline int DoorRecOwedAtArrive(int areaLaid, int hasRow) { return (areaLaid != 0 && hasRow == 0) ? 1 : 0; }
inline int DoorRecOwedAtDrop(int haveRec, int areaLaid) { return (haveRec != 0 && areaLaid != 0) ? 1 : 0; }
struct DrOwedSet
{
    std::map<int, std::set<std::string> > a;   /* area index -> its owed door keys */
    /* 1 = newly owed */
    int Add(int c, const std::string& key)
    {
        if (c < 0 || key.empty()) return 0;
        return a[c].insert(key).second ? 1 : 0;
    }
    /* the key is owed no more (its door found, or registered); 1 = it was owed. An area left with no key is forgotten. */
    int Found(int c, const std::string& key)
    {
        std::map<int, std::set<std::string> >::iterator it = a.find(c);
        if (it == a.end() || it->second.erase(key) == 0) return 0;
        if (it->second.empty()) a.erase(it);
        return 1;
    }
    /* its record was removed: owed in no area */
    int ForgetKey(const std::string& key)
    {
        int n = 0;
        for (std::map<int, std::set<std::string> >::iterator it = a.begin(); it != a.end();)
        {
            n += (int)it->second.erase(key);
            if (it->second.empty()) a.erase(it++); else ++it;
        }
        return n;
    }
    /* the area was left (or the link reset): its keys are dropped; returns how many */
    int Leave(int c)
    {
        std::map<int, std::set<std::string> >::iterator it = a.find(c);
        if (it == a.end()) return 0;
        const int n = (int)it->second.size();
        a.erase(it);
        return n;
    }
    int Count(int c) const
    {
        std::map<int, std::set<std::string> >::const_iterator it = a.find(c);
        return (it == a.end()) ? 0 : (int)it->second.size();
    }
    int Has(int c, const std::string& key) const
    {
        std::map<int, std::set<std::string> >::const_iterator it = a.find(c);
        return (it != a.end() && it->second.find(key) != it->second.end()) ? 1 : 0;
    }
    int Areas() const { return (int)a.size(); }
};

}   /* namespace doorrec */

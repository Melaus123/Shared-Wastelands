#pragma once
/* src/common/camplaid.h - T-1429 CAMP NOTE design (F1608, after review F1605; replaces design (b)'s version-keyed camp mark): WHICH
 * CAMPS ARE LAID IN AN AREA is written INSIDE THE AREA FILE (the camp note), and the pieces one game laid for a camp go to the others
 * as one small world-server record per area (the camp pieces record). Pure rules and formats the furniture step, the note, the record
 * and the world server share.
 *
 * WHY. The engine lays a camp's pieces (furniture, small buildings, boxes - the camp maker 0x92F250) at the furniture step 0x937570,
 * from a random sequence, on every visit (F1591). Design A1 keeps the laid pieces in the engine's own area save (the 'needs saving'
 * hook, campgame.h CampPieceSaveAnswer - main-thread saves only, so the pieces and the note written in the same save always agree).
 *
 * THE KEY of one nest entry (one furniture step): <town>|<template id>|<building>
 *   town      a camp on the world's camp list: its CampKey (campwire.h, kind@x,z - the same text on every game); any other town: the
 *             town's position key (items.h ObjectPositionKey - record id, area, position in tenths; F1608 Q5 - two towns of one type in
 *             one area square no longer share it)
 *   template  the camp template's record id (the queue item's +0x28, the step's 2nd argument)
 *   building  the nest building's position key (ObjectPositionKey), or "centre" for the town's own entry (no building)
 * Read path (decomp_927540:70-78): the runner takes the queue item and calls the town's table slot +0x388 = 0x937570 with (town,
 * item+0x28, &item+0x30, the building resolved from item+0x40) - the hooked step (camp.cpp detour_cpDebris) gets exactly those four.
 *
 * THE CAMP NOTE (store.cpp CampNoteBeforeSave / CampNoteAfterLoad): one record of type 0x1E in the area file beside the town note,
 * fields file ("1" once whole) / zone / n / k0..k<n-1> (the keys, each once). Its order against the step (step 0 of the build, Read):
 * the area file is read inside ZoneMapContent::_activate 0x9FEC00 (decomp_9fec00:147), which sets its done byte (:406-408); 0xA0D890
 * waits for that byte (a0d890:82) before state 3 sets up the towns - 'Town loaded' 0x92E390 (decomp_a0dbe0:216) queues the nest
 * entries (0x928110) that the runner 0x927540 later hands to the step; so the note is read BEFORE any step of that load.
 *   READ (CampNoteOnRead): every area file read REPLACES the area's note (no note in the file = empty: a base-game-data read, or a save
 *     made before the note); a read that finds no file changes nothing.
 *   ADD: a step that lays here, and a camp pieces record applied here, add the key.
 *   WRITE: every main-thread save of the area writes the note it holds (off-thread saves keep no camp piece and carry no note).
 *
 * THE STEP (CampNoteStepDecide): 'make nothing' = no camp pieces (the camp maker's count is 0) and no loose items (CampStepMakesLoose);
 *   the engine's step still runs, for its ground meshes. The key is in the note -> make nothing (the area copy loaded here carries the
 *   camp); else this game is
 *   the area's CAMP LAYER - single player, the world-server link down, or the world server's area-load answer named this game (areafresh.h
 *   kLayerYou; also this game's own fresh map naming it the holder when it asked nothing) -> the engine's step lays, the key goes into the
 *   note and (online) into the area's camp pieces record; else ('owed': the answer named another game, or no answer while the link is up -
 *   F1612 item 1) -> make nothing: the layer's record brings the pieces. A key that cannot be built (or a step off the main thread) makes
 *   nothing while the keep is on (F1612 item 5: no saved piece without its note entry).
 *
 * THE CAMP PIECES RECORD, id `camplaid.<sx>.<sy>` (the area's square, 0..63), bytes little-endian (a `.platoon` file on the world
 * server, message 28 RECORD on the wire):
 *   u32 marker 'CLD1' | u32 format (kClFormat 3) | u32 generation | i32 writer slot | i32 sx | i32 sy | u32 n (0..kClEntryMax) |
 *   n x { u32 length + key (1..kClKeyMax bytes, no control byte) | u32 m (0..kClPieceMax) |
 *         m x { u32 length + record id (1..kClSidMax) | f32 x, y, z | f32 qw, qx, qy, qz | u8 inside (format 3 only) } } - keys strictly
 *   rising (each once). T-1429 F1753 design (a), format 3: `inside` is what the camp maker did with the piece on the camp's game - 0 made
 *   outdoors (no parent), 1 made inside the camp's nest building (the building the key's building part names), 2 not known; read on the
 *   camp's game from the piece's own parent (CampPieceInsideFact). The decoder also takes format 2 (no byte): each piece reads 2 (not
 *   known), and only such an old record's piece is placed by the point lookup (the guess F1723 found wrong at a shack's edge).
 * A record cut short, with an unknown marker or format, a square out of 0..63, a bad / repeated / unsorted key, a piece count over the
 * cap, a position or rotation that is not a finite number, or bytes after the last field DECODES TO REFUSED. A key once in the record
 * keeps its pieces (CampLaidWithEntry: the first layer's pieces stand). Box loot inside camp pieces is NOT carried.
 *   APPLY (CampLaidApplyPick): a game applies an entry only while its area's note lacks that key - live (the record arrives while the
 *   area is loaded here) or after a load - making each piece as the camp maker does, then adds the key to its note.
 *   WORLD SERVER (CampLaidJudgeWrite): towntime.h's rule - the area's holder only, naming itself as writer, a rising generation, the same
 *   bytes again a repeat; a refusal is answered (BOX_REFUSE, the stored record with an older / same-generation one). Never removed; a
 *   world reset drops it with the area's other records (worldreset.h MOVE: a `.platoon` record file).
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "boxrec.h"   /* the byte helpers and the refusal reasons the record shares */
#include "poskey.h"   /* T-1429 F1671: a piece's square (the engine's own sector formula) */

namespace camplaid {

const unsigned int kProtocol = 232;            /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries camplaid records (T-1429; the camp note design keeps 174 - unreleased; 176: record format 3, the inside byte - F1753, unreleased) */
const unsigned int kClMarker = 0x31444C43u;    /* 'C','L','D','1' little-endian */
const unsigned int kClFormat = 3u;             /* 3 (T-1429 F1753 design a): each piece carries its inside byte; 2: the camp pieces record without it (still read: inside 2); format 1, design (b)'s key -> seq mark, is refused */
const unsigned int kClFormatNoInside = 2u;     /* the last format without the inside byte (DecodeCampLaidRec takes it: every piece reads kClInsideUnknown) */
const int kClInsideOut = 0, kClInsideNest = 1, kClInsideUnknown = 2;   /* F1753: a piece's inside byte - outdoors / inside the camp's nest building / not known */
const unsigned int kClKeyMax = 240u;
const unsigned int kClPartMax = 160u;
const unsigned int kClSidMax = 96u;
const unsigned int kClEntryMax = 128u;
const unsigned int kClPieceMax = 256u;          /* pieces of one camp. The game data's largest camp lays at most 192: its centre points times each piece record's count and half as much
                                                  again (0x937570); camps seen in logs lay up to 99. A mod's larger camp is cut, counted and said (CampLaidWithEntries cutPieces).
                                                  A game or world server with the old limit refuses a longer list: 232 and later hold it, 0.5.2 (231) does not */
const unsigned int kClPieceMaxBefore = 64u;     /* the limit up to 0.5.2: a stored list of exactly this many may be cut (CampListCut) - a stored list never grows */
const unsigned int kClMaxBytes = 262144u;
const int kCnNoteMax = 256;                    /* keys one area's note holds (the rest are not written; counted) */
const int kClOk = 0, kClShort = 1, kClBadMarker = 2, kClBadFormat = 3, kClBadRecord = 4, kClTrailing = 5, kClTooBig = 6;

struct CampPiece { std::string sid; float x, y, z, qw, qx, qy, qz; int inside; CampPiece() : x(0), y(0), z(0), qw(1), qx(0), qy(0), qz(0), inside(kClInsideUnknown) {} };
struct CampLaidEntry { std::string key; std::vector<CampPiece> pieces; };
struct CampLaidRec
{
    unsigned int generation;
    int writerSlot;
    int sx, sy;
    std::vector<CampLaidEntry> laid;   /* strictly rising by key */
    CampLaidRec() : generation(0), writerSlot(0), sx(0), sy(0) {}
};

/* ---- the id ---- */
inline bool ClSquareOk(int v) { return v >= 0 && v <= 63; }
inline std::string MakeCampLaidId(int sx, int sy)
{
    if (!ClSquareOk(sx) || !ClSquareOk(sy)) return std::string();
    char b[32];
    std::sprintf(b, "camplaid.%d.%d", sx, sy);
    return std::string(b);
}
/* any spelling of the prefix counts (file names ignore case); only the spelling MakeCampLaidId makes parses */
inline bool IsCampLaidId(const std::string& id)
{
    static const char kPrefix[] = "camplaid.";
    if (id.size() < 9) return false;
    for (size_t i = 0; i < 9; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
/* 1 = exactly a spelling MakeCampLaidId makes (its square into the pointers that are not 0); 0 = not a camplaid id */
inline int CampLaidIdParse(const std::string& id, int* sx, int* sy)
{
    if (id.size() < 12 || id.compare(0, 9, "camplaid.") != 0) return 0;
    size_t at = 9;
    int v[2] = { 0, 0 };
    for (int k = 0; k < 2; ++k)
    {
        const size_t s = at;
        int n = 0;
        while (at < id.size() && id[at] >= '0' && id[at] <= '9' && at - s < 2) { n = n * 10 + (id[at] - '0'); ++at; }
        if (at == s) return 0;
        if (k == 0) { if (at >= id.size() || id[at] != '.') return 0; ++at; }
        v[k] = n;
    }
    if (at != id.size() || MakeCampLaidId(v[0], v[1]) != id) return 0;   /* no leading zero, square in range, nothing after */
    if (sx) *sx = v[0];
    if (sy) *sy = v[1];
    return 1;
}

/* ---- the key ---- */
inline bool ClTextOk(const std::string& s, size_t cap)
{
    if (s.empty() || s.size() > cap) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7F) return false;
    return true;
}
/* the whole key; town = a list camp's CampKey or the town's position key; building "" = the town's own entry ("centre"). "" when a
   part is missing / not clean or the key is too long */
inline std::string CampLaidKey(const std::string& town, const std::string& tpl, const std::string& building)
{
    if (!ClTextOk(town, kClPartMax) || !ClTextOk(tpl, kClPartMax)) return std::string();
    const std::string b = building.empty() ? std::string("centre") : building;
    if (!ClTextOk(b, kClPartMax)) return std::string();
    const std::string k = town + "|" + tpl + "|" + b;
    return k.size() <= kClKeyMax ? k : std::string();
}
/* the town part of a key ("" when the key has no '|') */
inline std::string CampLaidKeyTown(const std::string& key)
{
    const size_t b = key.find('|');
    return b == std::string::npos ? std::string() : key.substr(0, b);
}
/* T-1429 review fold F1612 item 6: the key's building part - the nest building's position key; "" for the town's own entry ("centre") */
inline std::string CampLaidKeyBuilding(const std::string& key)
{
    const size_t e = key.rfind('|');
    if (e == std::string::npos || key.find('|') == e) return std::string();
    const std::string b = key.substr(e + 1);
    return b == "centre" ? std::string() : b;
}

/* ---- the record ---- */
inline bool ClFinite(float f) { return f == f && f < 3.0e38f && f > -3.0e38f; }
inline bool CampPieceValid(const CampPiece& p)
{
    return ClTextOk(p.sid, kClSidMax) && ClFinite(p.x) && ClFinite(p.y) && ClFinite(p.z) && ClFinite(p.qw) && ClFinite(p.qx) && ClFinite(p.qy) && ClFinite(p.qz)
        && p.inside >= kClInsideOut && p.inside <= kClInsideUnknown;
}
/* T-1429 F1753 design (a): A PIECE'S INSIDE FACT ON THE CAMP'S GAME, read from the piece itself right after the camp maker made it. top: the
   piece's parent words (build.cpp BdBuildingTopLevelPod: 1 top level - no parent hand, no layout; 0 inside a building; -1 a fault);
   parentIsNest: 1 = the building its parent hand / layout names (items.cpp LayoutOuterBuilding) IS the step's nest building, 0 = another
   building, none or not read. The camp maker puts a piece only inside the step's nest building or loose (decomp_92f250:188, 260-270), so
   a piece inside any other building is a mismatch: not known (2), never guessed - the caller logs and counts it (*mismatch = 1). */
inline int CampPieceInsideFact(int top, int parentIsNest, int* mismatch)
{
    if (mismatch != 0) *mismatch = 0;
    if (top == 1) return kClInsideOut;
    if (top == 0 && parentIsNest == 1) return kClInsideNest;
    if (top == 0 && mismatch != 0) *mismatch = 1;
    return kClInsideUnknown;
}
/* F1753: how the apply makes one piece - kMakeOutdoors, kMakeInNest, kMakeWaitNest (inside, its nest building not here yet: the entry
   waits for it - never made outdoors, no timer), kMakeNestGone (inside, but its nest building is GONE by the one rule CampNestGone: NOT
   made - it lived in a building that no longer exists; the record only adds entries, so an old layout's entry stays for good, and furniture
   must not stand floating where the building was), kMakeOldGuess (an old record's piece, inside not known: the point lookup decides as
   before F1753, counted). nestHere: the key's nest building is standing here now; nestGone: CampNestGone said gone. */
const int kMakeOutdoors = 0, kMakeInNest = 1, kMakeWaitNest = 2, kMakeNestGone = 3, kMakeOldGuess = 4;
inline int CampPieceMakeRoad(int inside, int nestHere, int nestGone)
{
    if (inside == kClInsideOut) return kMakeOutdoors;
    if (inside == kClInsideNest) return nestHere ? kMakeInNest : (nestGone ? kMakeNestGone : kMakeWaitNest);
    return kMakeOldGuess;
}
/* T-1429 F1753 review fold (MEDIUM, re-check fold): THE ONE 'NEST GONE' RULE, the same whatever this game saw before - ended by an event, no
   history, no timer. The nest's square follows from its position key (CampNestSquareOfKey). A nest still not found is gone (destroyed,
   moved, or never in this world's copy) only when that square is LOADED here now (squareLoaded: its buildings are placed - a file read alone
   is not enough, the read can come before the placing), its file read belongs to this load (readThisLoad), and the entry's town has run a
   camp step AFTER that read (townStepSeq > readStepSeq: the town's last step number against the step count stamped at the square's read -
   a step of the town from before the square came is not enough). Anything less: the entry waits for the next event. 1 = gone. */
inline int CampNestGone(int nestHere, int squareLoaded, int readThisLoad, long townStepSeq, long readStepSeq)
{
    return (nestHere == 0 && squareLoaded != 0 && readThisLoad != 0 && townStepSeq > 0 && townStepSeq > readStepSeq) ? 1 : 0;
}
/* the square a nest building's position key names ("<sid>@<sx>,<sy>@<x10>,<z10>,<y10>", poskey.h); 1 = read */
inline int CampNestSquareOfKey(const std::string& bk, int* sx, int* sy)
{
    char sid[poskey::kSidRoom]; long x10 = 0, z10 = 0; int x = -1, y = -1;
    if (bk.empty() || poskey::ParseKeySpot(bk.c_str(), sid, (int)sizeof sid, &x, &y, &x10, &z10) != 1 || x < 0 || x > 63 || y < 0 || y > 63) return 0;
    *sx = x; *sy = y;
    return 1;
}
/* LOW 1 (review fold): an entry whose inside piece could not be made because its nest building did not read (CampPieceMake why 5) keeps its
   key OUT of the square's note - the square's next event (a camp step, an area read, a square settled here) tries it again; no timer. */
inline int CampEntryNoteAfterMake(int nestUnread) { return nestUnread == 0 ? 1 : 0; }
inline bool CampLaidRecValid(const CampLaidRec& r)
{
    if (!ClSquareOk(r.sx) || !ClSquareOk(r.sy) || r.laid.size() > kClEntryMax) return false;
    for (size_t i = 0; i < r.laid.size(); ++i)
    {
        if (!ClTextOk(r.laid[i].key, kClKeyMax) || r.laid[i].pieces.size() > kClPieceMax) return false;
        if (i > 0 && !(r.laid[i - 1].key < r.laid[i].key)) return false;
        for (size_t j = 0; j < r.laid[i].pieces.size(); ++j) if (!CampPieceValid(r.laid[i].pieces[j])) return false;
    }
    return true;
}
inline void ClPutF(std::vector<char>* out, float f) { unsigned int u = 0; std::memcpy(&u, &f, 4); coopbrec::BrPutU32(out, u); }
inline bool ClGetF(const char* p, size_t size, size_t* off, float* f) { unsigned int u = 0; if (!coopbrec::BrGet4(p, size, off, &u)) return false; std::memcpy(f, &u, 4); return true; }
inline bool EncodeCampLaidRec(std::vector<char>* out, const CampLaidRec& r)
{
    if (out == 0) return false;
    out->clear();
    if (!CampLaidRecValid(r)) return false;
    coopbrec::BrPutU32(out, kClMarker);
    coopbrec::BrPutU32(out, kClFormat);
    coopbrec::BrPutU32(out, r.generation);
    coopbrec::BrPutU32(out, (unsigned int)r.writerSlot);
    coopbrec::BrPutU32(out, (unsigned int)r.sx);
    coopbrec::BrPutU32(out, (unsigned int)r.sy);
    coopbrec::BrPutU32(out, (unsigned int)r.laid.size());
    for (size_t i = 0; i < r.laid.size(); ++i)
    {
        coopbrec::BrPutStr(out, r.laid[i].key);
        coopbrec::BrPutU32(out, (unsigned int)r.laid[i].pieces.size());
        for (size_t j = 0; j < r.laid[i].pieces.size(); ++j)
        {
            const CampPiece& p = r.laid[i].pieces[j];
            coopbrec::BrPutStr(out, p.sid);
            ClPutF(out, p.x); ClPutF(out, p.y); ClPutF(out, p.z); ClPutF(out, p.qw); ClPutF(out, p.qx); ClPutF(out, p.qy); ClPutF(out, p.qz);
            out->push_back((char)(unsigned char)p.inside);   /* format 3: the inside byte (F1753) */
        }
    }
    if (out->size() > (size_t)kClMaxBytes) { out->clear(); return false; }
    return true;
}
inline bool ClGetStr(const char* p, size_t size, size_t* off, std::string* s, int* bad, unsigned int cap)
{
    unsigned int n = 0;
    if (!coopbrec::BrGet4(p, size, off, &n)) return false;
    if (n == 0 || n > cap) { *bad = 1; return false; }
    if (size - *off < n) return false;
    s->assign(p + *off, p + *off + n);
    *off += n;
    if (!ClTextOk(*s, cap)) { *bad = 1; return false; }
    return true;
}
/* kClOk: *out holds the record; anything else: refused, *out untouched */
inline int DecodeCampLaidRec(const char* p, size_t size, CampLaidRec* out)
{
    if (p == 0 || size < 8u) return kClShort;
    if (size > (size_t)kClMaxBytes) return kClTooBig;
    size_t off = 0;
    unsigned int marker = 0, format = 0, n = 0;
    CampLaidRec r;
    coopbrec::BrGet4(p, size, &off, &marker);
    if (marker != kClMarker) return kClBadMarker;
    coopbrec::BrGet4(p, size, &off, &format);
    if (format != kClFormat && format != kClFormatNoInside) return kClBadFormat;   /* F1753: format 2 still reads - every piece 'not known' */
    if (!coopbrec::BrGet4(p, size, &off, &r.generation) || !coopbrec::BrGet4(p, size, &off, &r.writerSlot)
        || !coopbrec::BrGet4(p, size, &off, &r.sx) || !coopbrec::BrGet4(p, size, &off, &r.sy) || !coopbrec::BrGet4(p, size, &off, &n))
        return kClShort;
    if (n > kClEntryMax) return kClBadRecord;
    for (unsigned int i = 0; i < n; ++i)
    {
        CampLaidEntry e; int bad = 0; unsigned int m = 0;
        if (!ClGetStr(p, size, &off, &e.key, &bad, kClKeyMax)) return bad ? kClBadRecord : kClShort;
        if (!coopbrec::BrGet4(p, size, &off, &m)) return kClShort;
        if (m > kClPieceMax) return kClBadRecord;
        for (unsigned int j = 0; j < m; ++j)
        {
            CampPiece c;
            if (!ClGetStr(p, size, &off, &c.sid, &bad, kClSidMax)) return bad ? kClBadRecord : kClShort;
            if (!ClGetF(p, size, &off, &c.x) || !ClGetF(p, size, &off, &c.y) || !ClGetF(p, size, &off, &c.z) || !ClGetF(p, size, &off, &c.qw)
                || !ClGetF(p, size, &off, &c.qx) || !ClGetF(p, size, &off, &c.qy) || !ClGetF(p, size, &off, &c.qz)) return kClShort;
            if (format == kClFormat)
            {   /* F1753: the inside byte - 0, 1 or 2; anything else is a field out of range */
                if (off >= size) return kClShort;
                const unsigned char in = (unsigned char)p[off++];
                if (in > (unsigned char)kClInsideUnknown) return kClBadRecord;
                c.inside = (int)in;
            }
            else c.inside = kClInsideUnknown;
            e.pieces.push_back(c);
        }
        r.laid.push_back(e);
    }
    if (off != size) return kClTrailing;
    if (!CampLaidRecValid(r)) return kClBadRecord;
    if (out) *out = r;
    return kClOk;
}
inline const char* CampLaidDecodeWhy(int why)
{
    return why == kClOk ? "ok" : why == kClShort ? "cut short" : why == kClBadMarker ? "not a camplaid record (wrong marker)"
         : why == kClBadFormat ? "an unknown format" : why == kClBadRecord ? "a field out of range" : why == kClTrailing ? "bytes after the last field"
         : why == kClTooBig ? "larger than the byte cap" : "malformed";
}
/* ONE CAMP, TWO KEY FORMS. A list camp's step is keyed by the camp's list key; a step that runs before this game holds the list, or that a
   game without a list ran, by the town's position key. Notes and records hold both, so every compare of keys goes through these:
   CampLaidKeySame - the same text, or the same record and building parts with town parts that name one camp (CampTownSame, below);
   CampNoteHas - the note holds the key in either form. */
inline int CampLaidKeySame(const std::string& a, const std::string& b);
inline int CampNoteHas(const std::set<std::string>& note, const std::string& key)
{
    if (note.count(key) != 0) return 1;
    for (std::set<std::string>::const_iterator i = note.begin(); i != note.end(); ++i) if (CampLaidKeySame(*i, key)) return 1;
    return 0;
}
/* the entry index of `key` in either form (the same text first), -1 = not in the record */
inline int CampLaidFind(const CampLaidRec& r, const std::string& key)
{
    for (size_t i = 0; i < r.laid.size(); ++i) if (r.laid[i].key == key) return (int)i;
    for (size_t i = 0; i < r.laid.size(); ++i) if (CampLaidKeySame(r.laid[i].key, key)) return (int)i;
    return -1;
}
/* 1 = entry i is a second entry of a camp the record already holds in the other form, and the other one stands for the camp (more pieces,
   else the earlier): entry i is never applied, so a stored record with both forms makes one camp */
inline int CampLaidSecond(const CampLaidRec& r, size_t i)
{
    for (size_t j = 0; j < r.laid.size(); ++j)
    {
        if (j == i || CampLaidKeySame(r.laid[j].key, r.laid[i].key) == 0) continue;
        if (r.laid[j].pieces.size() > r.laid[i].pieces.size() || (r.laid[j].pieces.size() == r.laid[i].pieces.size() && j < i)) return 1;
    }
    return 0;
}
/* an entry's size in an encoded record (EncodeCampLaidRec) */
inline size_t CampLaidEntryBytes(const std::string& key, const std::vector<CampPiece>& ps)
{
    size_t n = 8u + key.size();
    for (size_t i = 0; i < ps.size(); ++i) n += 33u + ps[i].sid.size();
    return n;
}
/* the record after adding entries `add` (key -> pieces): a key already in the record keeps its pieces (the first layer's stand); a new
   key is added while the record has room (kClEntryMax keys, kClMaxBytes bytes; *capped counts those left out) and its pieces cut to
   pieceMax (*cutPieces counts the ones left out). Returns the keys added. */
inline int CampLaidWithEntries(const CampLaidRec& before, const std::map<std::string, std::vector<CampPiece> >& add, CampLaidRec* out, int* capped, long long* cutPieces = 0, unsigned int pieceMax = kClPieceMax)
{
    size_t bytes = 28u;   /* the record's seven words before its entries */
    for (size_t i = 0; i < before.laid.size(); ++i) bytes += CampLaidEntryBytes(before.laid[i].key, before.laid[i].pieces);
    long long cutP = 0;
    std::map<std::string, std::vector<CampPiece> > m;
    for (size_t i = 0; i < before.laid.size(); ++i) m[before.laid[i].key] = before.laid[i].pieces;
    int added = 0, cut = 0;
    for (std::map<std::string, std::vector<CampPiece> >::const_iterator a = add.begin(); a != add.end(); ++a)
    {
        if (!ClTextOk(a->first, kClKeyMax) || m.count(a->first) != 0) continue;
        int have = 0;   /* the camp in the other form: one entry a camp */
        for (std::map<std::string, std::vector<CampPiece> >::const_iterator h = m.begin(); h != m.end() && have == 0; ++h) have = CampLaidKeySame(h->first, a->first);
        if (have != 0) continue;
        if (m.size() >= (size_t)kClEntryMax) { ++cut; continue; }
        std::vector<CampPiece> ps;
        long long over = 0;
        for (size_t j = 0; j < a->second.size(); ++j) if (CampPieceValid(a->second[j])) { if (ps.size() < (size_t)pieceMax && ps.size() < (size_t)kClPieceMax) ps.push_back(a->second[j]); else ++over; }
        const size_t eb = CampLaidEntryBytes(a->first, ps);
        if (bytes + eb > (size_t)kClMaxBytes) { ++cut; continue; }
        bytes += eb; cutP += over;
        m[a->first] = ps; ++added;
    }
    if (out != 0)
    {
        CampLaidRec r = before;
        r.laid.clear();
        for (std::map<std::string, std::vector<CampPiece> >::const_iterator i = m.begin(); i != m.end(); ++i) { CampLaidEntry e; e.key = i->first; e.pieces = i->second; r.laid.push_back(e); }
        *out = r;
    }
    if (capped) *capped = cut;
    if (cutPieces) *cutPieces = cutP;
    return added;
}
/* 1 = every key of `want` is in `rec` (the write that carries them is stored) */
inline int CampLaidCoversKeys(const CampLaidRec& rec, const std::map<std::string, std::vector<CampPiece> >& want)
{
    for (std::map<std::string, std::vector<CampPiece> >::const_iterator a = want.begin(); a != want.end(); ++a) if (CampLaidFind(rec, a->first) < 0) return 0;
    return 1;
}
/* A NEW LINK: no answer comes for a write sent on the last one - none is out any more, and none waits for a word of that link. The keys such
   a write carried are still to be written: they go at the next event (the area's HELD, which the world server says again to the holder on
   each new link, or its stored record's arrival, which ends the keys it carries). Returns how many writes were out. */
template <class OUTS>
inline int CampLaidLinkForget(OUTS* out, int* inflight, int* waitHolder)
{
    const int n = (int)out->size();
    out->clear(); *inflight = 0; *waitHolder = 0;
    return n;
}
/* the generation of this game's next write: one above the accepted one or the floor a refusal named, whichever is higher */
inline unsigned int CampLaidNextGen(int haveAcc, unsigned int accGen, unsigned int floorGen)
{
    const unsigned int base = (haveAcc != 0 && accGen > floorGen) ? accGen : floorGen;
    return base + 1u;
}
/* T-1429 review fold F1612 item 8: a piece of area (sx, sy)'s record is applied only in that square or a square beside it (a camp laid at a
   square's edge spills over by less than a square; anything further is a bad record) - psx / psy: the piece's square */
inline int CampPieceInBound(int sx, int sy, int psx, int psy)
{
    return (psx >= 0 && psx < 64 && psy >= 0 && psy < 64 && psx - sx <= 1 && sx - psx <= 1 && psy - sy <= 1 && sy - psy <= 1) ? 1 : 0;
}
/* T-1429 review fold F1612 item 8: ONE TICK'S SHARE of an apply - the picked entries (CampLaidApplyPick, in order) taken whole while their
   pieces stay within maxPieces (the first is always taken); the rest wait for the next tick */
const int kClApplyTickPieces = 64;
inline std::vector<int> CampLaidApplyShare(const CampLaidRec& rec, const std::vector<int>& pick, int maxPieces)
{
    std::vector<int> v; int n = 0;
    for (size_t i = 0; i < pick.size(); ++i)
    {
        const int m = (pick[i] >= 0 && pick[i] < (int)rec.laid.size()) ? (int)rec.laid[pick[i]].pieces.size() : 0;
        if (!v.empty() && n + m > maxPieces) break;
        v.push_back(pick[i]); n += m;
    }
    return v;
}
/* APPLY: the entries of `rec` whose key the area's note lacks, in record order */
inline std::vector<int> CampLaidApplyPick(const CampLaidRec& rec, const std::set<std::string>& note)
{
    std::vector<int> v;
    for (size_t i = 0; i < rec.laid.size(); ++i) if (CampNoteHas(note, rec.laid[i].key) == 0 && CampLaidSecond(rec, i) == 0) v.push_back((int)i);
    return v;
}

/* ---- T-1429 F1671 (design decided 2026-11-20): EACH PLACED PIECE BELONGS TO THE SQUARE THAT HOLDS ITS OWN POSITION ----
   F1670: a camp laid across a square's edge has pieces in two squares; an area file carries only the pieces standing inside its own
   square, so 'the centre square's note lists the key' never meant 'every piece of the camp is here'. Now (1) a camp key goes into the note
   of EVERY square its pieces stand in (and the centre's, whose note the camp step reads), and (2) the record is applied PER SQUARE: when a
   square's area file has been read and the square is loaded here, each entry with pieces standing in that square whose key that SQUARE's
   note lacks has those pieces made, then its key goes into that square's note; a square whose note has the key trusts its own file
   (pieces destroyed there stay gone). The record stays keyed by the camp's centre square; a square finds the records with pieces in it
   through an index built as records arrive (CampLaidIndexAdd) - no sweep of every record. Square key: x * 64 + y (-1 off the grid). */
inline int CampSqKey(int x, int y) { return (x >= 0 && x < 64 && y >= 0 && y < 64) ? x * 64 + y : -1; }
inline int CampPieceSquare(const CampPiece& p) { int x = -1, y = -1; poskey::SectorOf(p.x, p.z, &x, &y); return CampSqKey(x, y); }
/* T-1429 F1753 review fold (MEDIUM): ONE ENTRY'S PLAN IN SQUARE sq (the apply, camp.cpp ClApplySquare) by each piece's road
   (CampPieceMakeRoad): a piece marked inside whose nest is neither here nor gone makes the WHOLE entry wait (returns 0: nothing made, key
   not noted); otherwise returns 1 - the entry applies and counts settled: outdoor pieces made, inside pieces made in the nest, inside pieces
   of a GONE nest dropped (not made), old-record pieces by the point lookup. Only pieces standing in sq are counted. */
struct CampNestPlan { int wait, outdoors, inNest, dropped, oldGuess; CampNestPlan() : wait(0), outdoors(0), inNest(0), dropped(0), oldGuess(0) {} };
inline int CampEntryNestPlan(const CampLaidEntry& e, int sq, int nestHere, int nestGone, CampNestPlan* p)
{
    CampNestPlan c;
    for (size_t j = 0; j < e.pieces.size(); ++j)
    {
        if (CampPieceSquare(e.pieces[j]) != sq) continue;
        const int r = CampPieceMakeRoad(e.pieces[j].inside, nestHere, nestGone);
        if (r == kMakeWaitNest) ++c.wait; else if (r == kMakeOutdoors) ++c.outdoors; else if (r == kMakeInNest) ++c.inNest; else if (r == kMakeNestGone) ++c.dropped; else ++c.oldGuess;
    }
    if (p != 0) *p = c;
    return c.wait == 0 ? 1 : 0;
}
/* the pieces of entry e standing in square sq */
inline int CampLaidPiecesInSquare(const CampLaidEntry& e, int sq)
{
    int n = 0;
    for (size_t i = 0; i < e.pieces.size(); ++i) if (sq >= 0 && CampPieceSquare(e.pieces[i]) == sq) ++n;
    return n;
}
/* the squares a list of pieces stands in (the laid step notes the key in each) */
inline void CampPiecesSquares(const std::vector<CampPiece>& ps, std::set<int>* out)
{
    for (size_t i = 0; i < ps.size(); ++i) { const int k = CampPieceSquare(ps[i]); if (k >= 0) out->insert(k); }
}
/* the squares a record touches: its own square (its note is the camp step's) and every square beside it (CampPieceInBound) that a piece of
   one of its entries stands in - a piece further away is a bad record, never applied (F1612 item 8) */
inline void CampLaidSquaresOf(const CampLaidRec& rec, std::set<int>* out)
{
    const int own = CampSqKey(rec.sx, rec.sy);
    if (own < 0) return;
    out->insert(own);
    for (size_t i = 0; i < rec.laid.size(); ++i)
        for (size_t j = 0; j < rec.laid[i].pieces.size(); ++j)
        {
            const int k = CampPieceSquare(rec.laid[i].pieces[j]);
            if (k >= 0 && CampPieceInBound(rec.sx, rec.sy, k / 64, k % 64)) out->insert(k);
        }
}
/* THE INDEX: square -> the record ids with pieces in it (and each record under its own square); add-only within a world */
inline void CampLaidIndexAdd(std::map<int, std::set<std::string> >* idx, const std::string& id, const CampLaidRec& rec)
{
    std::set<int> sq;
    CampLaidSquaresOf(rec, &sq);
    for (std::set<int>::const_iterator i = sq.begin(); i != sq.end(); ++i) (*idx)[*i].insert(id);
}
/* THE PER-SQUARE PICK: the entries of rec applied in square (qx, qy) given THAT square's note - an entry touches the square when a piece of it
   stands there (the square in bound of the record's own) or the square is the record's own (its key goes into the centre's note even with
   no piece there: the camp step reads that note); a touching entry whose key the note has is skipped (*skipped, in record order) */
inline std::vector<int> CampLaidSquarePick(const CampLaidRec& rec, int qx, int qy, const std::set<std::string>& note, std::vector<int>* skipped)
{
    std::vector<int> v;
    const int sq = CampSqKey(qx, qy);
    if (sq < 0 || CampPieceInBound(rec.sx, rec.sy, qx, qy) == 0) return v;
    const int own = (qx == rec.sx && qy == rec.sy) ? 1 : 0;
    for (size_t i = 0; i < rec.laid.size(); ++i)
    {
        if (!own && CampLaidPiecesInSquare(rec.laid[i], sq) == 0) continue;
        if (CampNoteHas(note, rec.laid[i].key) != 0) { if (skipped != 0) skipped->push_back((int)i); continue; }
        if (CampLaidSecond(rec, i) != 0) continue;
        v.push_back((int)i);
    }
    return v;
}
/* AN ENTRY'S READINESS in a square: its town must be here; in a square that is not the record's own, the record's own square must be loaded
   here too (its camp town and the nest building the maker puts pieces inside stand there) - else it waits (applied again at the next camp
   step or the next square applied here) */
enum { kSqReady = 0, kSqWaitTown = 1, kSqWaitOwn = 2 };
inline int CampLaidSquareReady(int townFound, int ownSquare, int ownSquareLoaded)
{
    if (townFound == 0) return kSqWaitTown;
    if (ownSquare == 0 && ownSquareLoaded == 0) return kSqWaitOwn;
    return kSqReady;
}
/* ONE TICK'S SHARE of a square's apply: items (each with its piece count in the square) taken whole while within maxPieces (the first always
   taken); returns how many are taken - the rest wait for the next tick */
inline int CampApplyShareCount(const std::vector<int>& counts, int maxPieces)
{
    int n = 0, t = 0;
    for (size_t i = 0; i < counts.size(); ++i) { if (t != 0 && n + counts[i] > maxPieces) break; n += counts[i]; ++t; }
    return t;
}

/* ---- the camp note ---- */
/* a read of the area file: fileOk = the engine read a file (0 = no such file: the note stays); keys = the note's keys (none: no note in
   the file - a base-game-data read or an older save - the note becomes empty). Bad keys are dropped. Returns the keys kept. */
inline int CampNoteOnRead(std::set<std::string>* note, int fileOk, const std::vector<std::string>& keys)
{
    if (note == 0 || fileOk == 0) return -1;
    note->clear();
    for (size_t i = 0; i < keys.size() && (int)note->size() < kCnNoteMax; ++i) if (ClTextOk(keys[i], kClKeyMax)) note->insert(keys[i]);
    return (int)note->size();
}
/* the note's "n" field: 0..kCnNoteMax, -1 = not a count */
inline int CampNoteCountParse(const std::string& t)
{
    if (t.empty() || t.size() > 4) return -1;
    int n = 0;
    for (size_t i = 0; i < t.size(); ++i) { if (t[i] < '0' || t[i] > '9') return -1; n = n * 10 + (t[i] - '0'); }
    if (t.size() > 1 && t[0] == '0') return -1;
    return n <= kCnNoteMax ? n : -1;
}

/* ---- the furniture step ---- */
enum { kStepKeepOff = 0, kStepNoteHad = 1, kStepLaid = 2, kStepOwed = 3, kStepNoKey = 4, kStepUnbuilt = 5, kStepRecordHad = 6 };
enum { kLayerUnknown = 0, kLayerYou = 1, kLayerOther = 2 };   /* areafresh.h's layer byte, as this load's answer */
/* keepOn: the camp keep is on; onMain: the main thread; keyOk: the entry's key was built; inNote: the key is in the area's note;
   single: single player; linkUp: the world-server link is up; layer: the world server's answer for this load of the area (kLayerYou also
   when this game's fresh area map names it the area's holder and it asked nothing - store.cpp AfDecide).
   T-1429 review fold F1612 THE ROOT RULE (item 5): every camp piece the keep saves has its key in the area's note - so while the keep is on
   a step that cannot note its key (it did not build, or the step ran off the main thread / did not read) MAKES NOTHING (kStepNoKey):
   pieces with no note entry would be saved and laid again at the next load. Item 1: with the link up, only an answer naming this game lays -
   no answer (kLayerUnknown) is owed, so two games never both lay while the link is up; single player or the link down lays here. */
/* T-1429 re-check fold F1617 item 3: a key that cannot be built ON THE MAIN THREAD (town / building position or record id unread) is
   kStepUnbuilt - the engine lays it and its pieces are left out of the save (camp.cpp g_cpUnsaved: the 'needs saving' check answers the
   engine's own 'no'), so nothing doubles at the next load and no game is left without a camp; off the main thread kStepNoKey stays (no
   piece can be read there). */
/* inRecord: the area's stored camp pieces record, known here, names the key - the camp was laid and the other games were told of it, though
   the area was loaded without a saved file (no note). While the link is up it is kStepRecordHad: this step makes no pieces, the record's own
   apply makes them and notes the key. In single player or with the link down the record decides nothing. */
inline int CampNoteStepDecide(int keepOn, int onMain, int keyOk, int inNote, int single, int linkUp, int layer, int inRecord = 0)
{
    if (!keepOn) return kStepKeepOff;
    if (!onMain) return kStepNoKey;
    if (!keyOk) return kStepUnbuilt;
    if (inNote) return kStepNoteHad;
    if (inRecord && !single && linkUp) return kStepRecordHad;
    if (single || !linkUp || layer == kLayerYou) return kStepLaid;
    return kStepOwed;
}
/* 1 = the engine's camp maker makes pieces in this step (else its count is 0) */
inline int CampLaidStepMakes(int step) { return (step == kStepKeepOff || step == kStepLaid || step == kStepUnbuilt) ? 1 : 0; }
/* 1 = the engine makes its loose items (eggs, bones, 'loot spawn' items) in this step: only where it makes its pieces, so one game lays
   both. Else the area's first-load byte, by which the engine decides them, reads 0 for the call (camp.cpp CpStepNoLoose); a step off
   the main thread leaves the byte alone (the area loader writes it on the main thread) and is counted. groundLacks: a kStepRecordHad step
   whose area's ground record lists nothing (the camp's game ended before its loose items were recorded) - it makes them, and still no pieces. */
inline int CampStepMakesLoose(int step, int groundLacks = 0) { return (CampLaidStepMakes(step) != 0 || (step == kStepRecordHad && groundLacks != 0)) ? 1 : 0; }
/* A STEP KEPT FOR ITS LOOSE ITEMS ONLY: the camp's pieces come from the stored record, but its loose items may never have been recorded
   (their game ended first), and this game may be the one to make them only later - when it is the area's holder and the area's ground
   record is all here. CampLooseKeep, at the step: 1 = kept. haveNow: the record names the key while the link is up (record-had, or note-had
   by the record's own apply); firstLoad: the area's first-load byte (0 = a saved area file brought the items, -1 = the step ran untouched);
   madeHere: this load made this key's items; answer: GroundNestHere when this game is the holder (1 = the items are known), else -1. */
inline int CampLooseKeep(int step, int inRecord, int single, int linkUp, int noLoose, int firstLoad, int madeHere, int answer)
{
    if (single != 0 || linkUp == 0 || inRecord == 0 || (step != kStepRecordHad && step != kStepNoteHad)) return 0;
    return (noLoose != 0 && firstLoad > 0 && madeHere == 0 && answer <= 0) ? 1 : 0;
}
/* CampLooseDecide, once this game is the area's holder: place 1 = the step's town and building are the same live objects, 0 = one is not
   found now, -1 = another object stands there (its own step decides). kLooseRun = the engine's step makes the loose items and no pieces;
   kLooseWait = asked again; the others end it. */
enum { kLooseRun = 0, kLooseWait = 1, kLooseHad = 2, kLooseGone = 3 };
inline int CampLooseDecide(int madeHere, int place, int firstLoad, int answer)
{
    if (madeHere != 0) return kLooseHad;
    if (place < 0) return kLooseGone;
    if (place == 0) return kLooseWait;
    if (firstLoad == 0 || answer > 0) return kLooseHad;
    return (firstLoad < 0 || answer < 0) ? kLooseWait : kLooseRun;
}
inline const char* CampLooseName(int d)
{
    return d == kLooseRun ? "run" : d == kLooseWait ? "waits - its town, the area's first-load byte or the area's ground record is not all here" : d == kLooseHad ? "ended - its loose items are known here (made, saved, recorded, or told by another game)" : "ended - another town or building stands there now";
}
inline const char* CampLaidStepName(int step)
{
    return step == kStepNoteHad ? "note-had" : step == kStepRecordHad ? "record-had" : step == kStepLaid ? "laid" : step == kStepOwed ? "owed" : step == kStepNoKey ? "no-key" : step == kStepUnbuilt ? "unbuilt" : "keep-off";
}
/* T-1429 re-check fold F1617 item 1 (THE BLOCKER, design (b)): AN OWED STEP IS KEPT - its town, template record, point, building and key -
   and run later through the engine's own step (orig_cpDebris, the same arguments) on the event that makes this game the area's camp layer:
   the world server's HELD message (areafresh.h kHeld: this game became the area's holder and no other game is its layer) or a late answer
   naming this game. At that event: the key in the area's note or in the area's camp pieces record -> dropped (the layer's pieces are here or
   coming); the town or the building no longer the same live object (not on the engine's lists, or its position key changed) -> dropped;
   else run. inNote / inRecord / townSame / buildingSame: 1 = so. namesWait 1 = no town was found and this game's camps have no list keys yet
   (campgame.h CampNamesState kNamesWait): the step's town may be a camp, which only its list key finds - the step stays kept and is
   decided once the camps are named; a town still not found then is dropped. */
enum { kKeptRun = 0, kKeptDropKeyHere = 1, kKeptDropGone = 2, kKeptWaitNames = 3 };
inline int CampKeptDecide(int inNote, int inRecord, int townSame, int buildingSame, int namesWait = 0)
{
    if (inNote != 0 || inRecord != 0) return kKeptDropKeyHere;
    if (buildingSame == 0) return kKeptDropGone;
    if (townSame == 0) return namesWait != 0 ? kKeptWaitNames : kKeptDropGone;
    return kKeptRun;
}
inline const char* CampKeptName(int d)
{
    return d == kKeptRun ? "run" : d == kKeptDropKeyHere ? "dropped - its key is in the note or the record" : d == kKeptWaitNames ? "stays kept - this game's camps are not named by the world's list yet"
         : "dropped - its town or building is gone";
}
/* T-1429 re-check fold F1617 item 6: THE CAMP MAKER'S DUPLICATE CHECK (decomp_92f250:330-378, Read): a piece made where a loaded building of
   the same record already stands - squared distance under DAT_14167b308 (the same constant is the y of the maker's default up vector
   Vector3(0, it, 0), :224 - 1.0, Inferred) - is destroyed and the loaded one kept. The apply makes no piece there (the same outcome). */
const float kClDupDist2 = 1.0f;
inline int CampPieceDuplicate(int sameRecord, float dx, float dy, float dz) { return (sameRecord != 0 && dx * dx + dy * dy + dz * dz < kClDupDist2) ? 1 : 0; }

/* ---- the world server ---- */
/* One write of camplaid record `id` from slot senderSlot; holderSlot: the slot the area map names as the area's holder (-1 nobody);
   exists / storedGen / sameBytes: a stored record, its generation, the bytes equal the stored file. coopbrec::kBrAccept, kBrRepeat or a
   refusal reason. */
inline int CampLaidJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int holderSlot, int exists,
                              unsigned int storedGen, int sameBytes, CampLaidRec* out)
{
    int sx = 0, sy = 0;
    if (CampLaidIdParse(id, &sx, &sy) == 0) return coopbrec::kBrRefuseBadId;
    CampLaidRec r;
    if (DecodeCampLaidRec(p, size, &r) != kClOk) return coopbrec::kBrRefuseUnreadable;
    if (out != 0) *out = r;
    if (r.sx != sx || r.sy != sy) return coopbrec::kBrRefuseWrongBox;
    if (senderSlot < 0 || r.writerSlot != senderSlot) return coopbrec::kBrRefuseWriter;
    if (holderSlot < 0 || senderSlot != holderSlot) return coopbrec::kBrRefuseNotWriter;
    if (exists != 0)
    {
        if (r.generation < storedGen) return coopbrec::kBrRefuseOlder;
        if (r.generation == storedGen) return (sameBytes != 0) ? coopbrec::kBrRepeat : coopbrec::kBrRefuseSameGen;
    }
    return coopbrec::kBrAccept;
}
/* 1 = a refusal the world server answers with its stored record too (the writer's view is behind the stored one) */
inline int CampLaidRefusalSendsStored(int why) { return (why == coopbrec::kBrRefuseOlder || why == coopbrec::kBrRefuseSameGen) ? 1 : 0; }
/* T-1429 re-check fold F1627 item 1 (THE BLOCKER): A CAMP PIECES WRITE IS JUDGED BY WHETHER ITS SENDER WAS THE AREA'S HOLDER WHEN IT LAID -
   the world server records that fact when the write ARRIVES (the game sends each write when it lays, on the same ordered line as the area
   report that passes the holder), not when a write held behind an earlier one is judged (a hand-over in between would refuse it and the
   new holder's HELD would lay its keys again). arrivalFact: 1 = the sender was the holder at arrival, 0 = it was not, -1 = not recorded
   (the holder now is used). Returns the holder slot the judge (CampLaidJudgeWrite) takes. */
inline int CampLaidHolderForJudge(int senderSlot, int arrivalFact, int holderNow)
{
    if (arrivalFact > 0 && senderSlot >= 0) return senderSlot;
    if (arrivalFact == 0) return -1;
    return holderNow;
}
/* 1 = every key of `r` is in `have` */
inline int CampLaidRecHasAll(const CampLaidRec& have, const CampLaidRec& r)
{
    for (size_t i = 0; i < r.laid.size(); ++i) if (CampLaidFind(have, r.laid[i].key) < 0) return 0;
    return 1;
}
/* F1627 item 1: PER KEY THE FIRST WRITER WINS (append-only) - the world server's whole decision on one camp pieces write. The judge as
   CampLaidJudgeWrite (holderAtLay from CampLaidHolderForJudge); then, with a stored record readable (stored != 0): an accepted write is
   stored as the stored record plus the write's keys it lacks (a key already stored keeps its pieces - never replaced, never dropped), at
   the write's generation; a write refused as older / at the stored generation that carries keys the stored record lacks is TAKEN the same
   way at the stored generation + 1 (a late write of a game that laid as the holder is never lost); one that carries nothing new stays
   refused (the stored record goes back with the answer). *out = the record to store; *grown = 1 when it is not the write as sent (the
   world server sends the stored record back to the writer once it has landed). */
inline int CampLaidTakeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int holderAtLay, int exists, const CampLaidRec* stored,
                             unsigned int storedGen, int sameBytes, CampLaidRec* out, int* grown)
{
    if (grown != 0) *grown = 0;
    CampLaidRec w;
    const int why = CampLaidJudgeWrite(id, p, size, senderSlot, holderAtLay, exists, storedGen, sameBytes, &w);
    if (out != 0) *out = w;
    if (exists == 0 || stored == 0) return why;
    if (why != coopbrec::kBrAccept && why != coopbrec::kBrRefuseOlder && why != coopbrec::kBrRefuseSameGen) return why;
    std::map<std::string, std::vector<CampPiece> > add;
    for (size_t i = 0; i < w.laid.size(); ++i) add[w.laid[i].key] = w.laid[i].pieces;
    CampLaidRec m; int capped = 0;
    const int added = CampLaidWithEntries(*stored, add, &m, &capped);
    if (why != coopbrec::kBrAccept && added == 0) return why;
    m.generation = why == coopbrec::kBrAccept ? w.generation : storedGen + 1u;
    m.writerSlot = senderSlot; m.sx = w.sx; m.sy = w.sy;
    int same = (why == coopbrec::kBrAccept && m.laid.size() == w.laid.size()) ? 1 : 0;
    for (size_t i = 0; same != 0 && i < m.laid.size(); ++i)
    {
        const CampLaidEntry& a = m.laid[i]; const CampLaidEntry& b = w.laid[i];
        if (a.key != b.key || a.pieces.size() != b.pieces.size()) { same = 0; break; }
        for (size_t j = 0; j < a.pieces.size(); ++j)
        {
            const CampPiece& x = a.pieces[j]; const CampPiece& y = b.pieces[j];
            if (x.sid != y.sid || x.x != y.x || x.y != y.y || x.z != y.z || x.qw != y.qw || x.qx != y.qx || x.qy != y.qy || x.qz != y.qz || x.inside != y.inside) { same = 0; break; }
        }
    }
    if (grown != 0) *grown = same ? 0 : 1;
    if (out != 0) *out = m;
    return coopbrec::kBrAccept;
}
/* T-1429 re-check fold F1627 items 2 / 5: THE LAYER A STEP USES - decided at the step from the live holding fact, never only from the ask
   (an answer naming this game is not taken back when the area passes to another game during a long load). layerAtLoad: this load's answer
   (kLayerYou after a HELD); holdsNow: 1 = this game's fresh area map names it the holder, 0 = another game, -1 = not known (no fresh map, link
   down); askedThisLoad: this load asked the world server; mapAfterRead (F1630 item 1): 1 = the map holdsNow came from ARRIVED AFTER this
   load's area-file read (CampMapAfterRead). kLayerYou only for the holder now - with its answer or a HELD naming it, or a holder's own load
   that asked nothing (no answer and no HELD will come) once an area map received after the load's read names it the holder. A map that
   arrived before the read is not enough, however fresh (up to 5 s): the area may have passed to another game since (F1630 item 1 - this
   game unloads the area, the world server hands it to another game, this game reloads it within 5 s: its map from before still names it).
   The next map (the world server sends one about every second) settles it: naming this game, the kept steps run at the tick. A holder now
   whose answer named another game waits for its HELD (sent once the previous layer's writes settled); not the holder (or not known) never lays. */
inline int CampLayerAtStep(int layerAtLoad, int holdsNow, int askedThisLoad, int mapAfterRead)
{
    if (holdsNow != 1) return layerAtLoad == kLayerUnknown ? kLayerUnknown : kLayerOther;
    if (layerAtLoad == kLayerYou) return kLayerYou;
    if (layerAtLoad == kLayerUnknown && askedThisLoad == 0 && mapAfterRead != 0) return kLayerYou;
    return layerAtLoad;
}
/* F1630 item 1: 1 = the area map numbered mapSeq (zones.cpp AreaMapApplySeqTS, one more per map that arrives) arrived after the read
   numbered readMapSeq (the map number when this load's area file was read; readThisLoad: that read belongs to this load) - an event, the
   next map, not a timer. Wraps. */
inline int CampMapAfterRead(int readThisLoad, unsigned int readMapSeq, unsigned int mapSeq) { return (readThisLoad != 0 && (int)(mapSeq - readMapSeq) > 0) ? 1 : 0; }
/* T-1429 re-check fold F1634: THE MAP NUMBER A LOAD'S 'AFTER' IS COUNTED FROM - every load has one, file read or not (a never-saved area hands
   the engine no file, so its load records no read; a failed file read records none either): this load's area-file read (readThisLoad) when
   it has one, else the map number at this load's start (startThisLoad: the engine's 'load decided' for the area, store.cpp
   detour_afZoneMapActivate, main thread), else the map number at the area's last unload (unloadSeq: 0 when the area was never unloaded this
   session - then a map that arrived before the load cannot name this game for an earlier load of it). Returns which (kMark*). */
enum { kMarkRead = 1, kMarkStart = 2, kMarkUnload = 3 };
inline int CampLoadMark(int readThisLoad, unsigned int readSeq, int startThisLoad, unsigned int startSeq, unsigned int unloadSeq, unsigned int* mark)
{
    if (readThisLoad != 0) { if (mark != 0) *mark = readSeq; return kMarkRead; }
    if (startThisLoad != 0) { if (mark != 0) *mark = startSeq; return kMarkStart; }
    if (mark != 0) *mark = unloadSeq;
    return kMarkUnload;
}
/* F1634: THE LAYER A FILE READ LEAVES ON THE LOAD - a load may hold its layer before its read now (its start, a HELD, an answer taken for
   this load): waiting = the answer to this load's ask kept for the read (-1 none); keepOld = the load's layer so far belongs to THIS load
   (oldLayer). A HELD (kLayerYou) of this load stands; else this load's answer; else the layer so far; else not known. */
inline int CampLayerAtRead(int waiting, int keepOld, int oldLayer)
{
    if (keepOld != 0 && oldLayer == kLayerYou) return kLayerYou;
    if (waiting >= 0) return waiting;
    return keepOld != 0 ? oldLayer : (int)kLayerUnknown;
}
/* T-1429 re-check fold F1627 item 4: this game's camp pieces writes out to the world server, by generation (each write's own: a refusal or
   an answer ends only its write) - the next write's generation: CampLaidNextGen, and above every generation this game has sent for the
   record (haveSent / hiSent: the highest) - a refusal of one write while another is out never lets a generation be used twice */
inline unsigned int CampLaidPipedGen(int haveSent, unsigned int hiSent, int haveAcc, unsigned int accGen, unsigned int floorGen)
{
    const unsigned int next = CampLaidNextGen(haveAcc, accGen, floorGen);
    if (haveSent == 0) return next;
    return hiSent + 1u > next ? hiSent + 1u : next;
}

/* T-1429 F1638 SHOULD: 'after' counted from the load's mark (CampLoadMark) - STRICT when the mark is the unload fallback and the area was
   never unloaded this session (unloadedEver 0: no unload recorded, the mark is 0): no map is 'after' it, so a map from before the load
   never makes this game the layer (a stale map with another game the real holder would lay the camp twice); the HELD, or a read / start
   of a later load, decides instead. The step counts it (campMarkNever[markNever]). */
inline int CampMapAfterMark(int which, int unloadedEver, unsigned int mark, unsigned int mapSeq)
{
    if (which == kMarkUnload && unloadedEver == 0) return 0;
    return CampMapAfterRead(1, mark, mapSeq);
}
/* T-1429 F1645 (3): THE FORM OF A KEY'S TOWN PART, told by its real shape - a camp on the world's camp list: its CampKey
   "<kind>@<x>,<z>" (campwire.h: one '@', two whole numbers after it); any other town: its position key
   "<sid>@<sx>,<sy>@<x10>,<z10>,<y10>" (poskey.h: two '@', three numbers after the last). Each goes to its own lookup (camp.cpp
   CpTownOfKeyPart); anything else names no town. Both forms hold '@' - the old test 'an @ in it = a list key' sent every position key to
   the list lookup, so a town not on the camp list was never found (F1645 (3)). */
enum { kTownKeyNone = 0, kTownKeyList = 1, kTownKeyPosition = 2 };
inline int CampTownKeyForm(const std::string& tp)
{
    if (tp.empty()) return kTownKeyNone;
    char sid[poskey::kSidRoom]; int sx = 0, sy = 0; long x10 = 0, z10 = 0, y10 = 0;
    if (poskey::ParseKeySpotH(tp.c_str(), sid, (int)sizeof sid, &sx, &sy, &x10, &z10, &y10) == 1) return kTownKeyPosition;
    const size_t at = tp.rfind('@');
    if (at == std::string::npos || at == 0 || tp.find('@') != at) return kTownKeyNone;
    const char* const end = tp.c_str() + tp.size();
    long x = 0, z = 0;
    const char* p = poskey::ReadKeyLong(tp.c_str() + at + 1, end, &x);
    if (p == 0 || p >= end || *p != ',') return kTownKeyNone;
    p = poskey::ReadKeyLong(p + 1, end, &z);
    return p == end ? kTownKeyList : kTownKeyNone;
}
/* T-1429 F1688 design D1: THE TOWN OF A POSITION KEY OVER THE ENGINE'S EVERY-TOWN LIST. A step's town part is a position key when its town is
   an ordinary town (not a world camp-list camp); the engine's camp array never holds such a town, so the old lookup over it never found it
   and every held-back step of that town was dropped 'town same 0' (T2706). The walk (camp.cpp CpTownOfPosKeyAll) feeds each live town here:
   only a town whose record id fits the key's id field has its own position key built, and only an EXACT key match counts; two exact matches
   name no town (never a guess between twins); a key that is not a position key names none. */
enum { kAllTownNone = -1, kAllTownTwins = -2, kAllTownNotKey = -3 };
struct CampAllTownFind
{
    char sid[poskey::kSidRoom];   /* the key's record-id field (the plain id, or '#' + its hash when the key had to hash it) */
    int ok;                       /* 1 = the key parsed as a position key */
    int idHits;                   /* towns whose record id fits the key's */
    int matches;                  /* towns whose own position key equals the key exactly */
    int first;                    /* the first exact match's row; -1 = none */
};
inline int CampAllTownFindStart(const std::string& tp, CampAllTownFind* f)
{
    f->sid[0] = 0; f->ok = 0; f->idHits = 0; f->matches = 0; f->first = -1;
    int sx = 0, sy = 0; long x10 = 0, z10 = 0, y10 = 0;
    f->ok = poskey::ParseKeySpotH(tp.c_str(), f->sid, (int)sizeof f->sid, &sx, &sy, &x10, &z10, &y10) == 1 ? 1 : 0;
    return f->ok;
}
/* does a town of record id townSid fit the key's id field? equal, or the key's hashed form of that id (poskey::ComposeOrHash) */
inline int CampAllTownIdFits(const CampAllTownFind& f, const char* townSid)
{
    if (f.ok == 0 || townSid == 0 || townSid[0] == 0) return 0;
    if (std::strcmp(f.sid, townSid) == 0) return 1;
    if (f.sid[0] != '#') return 0;
    char hashed[16]; int at = 0;
    at = poskey::AppendStr(hashed, (int)sizeof hashed, at, "#");
    at = poskey::AppendHex8(hashed, (int)sizeof hashed, at, poskey::SidHash32(townSid));
    return at >= 0 && std::strcmp(f.sid, hashed) == 0 ? 1 : 0;
}
/* 1 = two town parts name one camp: the same text, or a list key and a position key of the same kind whose places lie within kClCampDist
   (the reach within which a camp of this game is taken for a list camp: campgame.h kCampMatchDist). Two keys of one form are one camp only
   as the same text. */
const float kClCampDist = 4.0f;
inline int CampTownSame(const std::string& a, const std::string& b)
{
    if (a == b) return 1;
    const int fa = CampTownKeyForm(a), fb = CampTownKeyForm(b);
    if (!((fa == kTownKeyList && fb == kTownKeyPosition) || (fa == kTownKeyPosition && fb == kTownKeyList))) return 0;
    const std::string& lk = fa == kTownKeyList ? a : b;
    const std::string& pk = fa == kTownKeyList ? b : a;
    const size_t at = lk.rfind('@');
    CampAllTownFind f;
    if (CampAllTownFindStart(pk, &f) == 0 || CampAllTownIdFits(f, lk.substr(0, at).c_str()) == 0) return 0;
    char sid[poskey::kSidRoom]; int sx = 0, sy = 0; long x10 = 0, z10 = 0, y10 = 0, x = 0, z = 0;
    if (poskey::ParseKeySpotH(pk.c_str(), sid, (int)sizeof sid, &sx, &sy, &x10, &z10, &y10) != 1) return 0;
    const char* const end = lk.c_str() + lk.size();
    const char* p = poskey::ReadKeyLong(lk.c_str() + at + 1, end, &x);
    if (p == 0 || p >= end || poskey::ReadKeyLong(p + 1, end, &z) == 0) return 0;
    const float dx = (float)(x10 - x * 10) / 10.0f, dz = (float)(z10 - z * 10) / 10.0f;
    return dx * dx + dz * dz <= kClCampDist * kClCampDist ? 1 : 0;
}
inline int CampLaidKeySame(const std::string& a, const std::string& b)
{
    if (a == b) return 1;
    const size_t pa = a.find('|'), pb = b.find('|');
    if (pa == std::string::npos || pb == std::string::npos || a.compare(pa, std::string::npos, b, pb, std::string::npos) != 0) return 0;
    return CampTownSame(a.substr(0, pa), b.substr(0, pb));
}
/* `key` with its town part as the list key listTown, for a step held before its camp had one; unchanged when listTown is no list key or is
   not the camp the key names */
inline std::string CampLaidKeyListed(const std::string& key, const std::string& listTown)
{
    const size_t bar = key.find('|');
    if (bar == std::string::npos || CampTownKeyForm(listTown) != kTownKeyList || CampTownSame(key.substr(0, bar), listTown) == 0) return key;
    return listTown + key.substr(bar);
}
/* one id-fitting town at row: its own position key (0 = did not build) against the key, exactly */
inline void CampAllTownSee(CampAllTownFind* f, int row, const char* townKey, const std::string& tp)
{
    ++f->idHits;
    if (townKey == 0 || townKey[0] == 0 || tp != townKey) return;
    if (f->matches == 0) f->first = row;
    ++f->matches;
}
/* the walk's answer: the one exact match's row, or kAllTownNone / kAllTownTwins / kAllTownNotKey */
inline int CampAllTownResult(const CampAllTownFind& f)
{
    if (f.ok == 0) return kAllTownNotKey;
    if (f.matches == 0) return kAllTownNone;
    if (f.matches > 1) return kAllTownTwins;
    return f.first;
}
/* T-1429 F1645 (2): a layer answer's text - the world server names 'other' also when NO game holds the area (store_main.cpp AfLayerFor:
   askerHolds is 0 with no holder); this game's own fresh area map tells the two apart (holderSlot -1 = no holder). Log text only: the
   decision is the answer's layer, unchanged. */
inline const char* CampAnswerLayerText(int layer, int mapFresh, int holderSlot, int mySlot)
{
    if (layer == kLayerYou) return "this game";
    if (layer != kLayerOther) return "not said";
    if (mapFresh == 0) return "another game or no holder yet (this game's area map is not fresh)";
    if (holderSlot == -1) return "no holder yet";
    if (mySlot >= 0 && holderSlot == mySlot) return "not this game when asked (this game's area map names it the holder now - its HELD decides)";   /* F1654 NIT */
    return "another game";
}
/* T-1429 F1648 design (B), review fold F1654: THE RE-LINK - a game that loaded another game's copy of an area keeps that game's camp pieces
   from the file; each piece's saved town link holds the saving game's own town numbers (F1646), so the engine linked it to its default town
   ('Nowhere', TownList+0x180F8). Each such piece of key K is moved to THIS game's camp town of K through the engine's own set-town road
   (build.cpp BdBuildingSetTownPod). The pieces of K are the camp pieces record's own list for K (record id + spot: CampPieceDuplicate, the
   maker's own duplicate test) - the note is not changed. F1654 item 1: NO HOLDER GATE - the holder may have loaded a copy another game saved
   (A lays and leaves, B alone holds and reads A's file); each piece's own town is the fact (CampRelinkPiece). GATE: never in single player,
   never without the area's record or while the area is not loaded here. */
enum { kRlGateNo = 0, kRlGateRun = 1 };
inline int CampRelinkGate(int single, int haveRecord, int loaded)
{
    return (single != 0 || haveRecord == 0 || loaded == 0) ? (int)kRlGateNo : (int)kRlGateRun;
}
/* the record's entries a pass looks at: those whose key is in the area's note (the pieces came with the area file - an entry the note lacks
   is made here by the apply, with this game's town) and that are not settled this load (done) */
inline std::vector<int> CampRelinkPick(const CampLaidRec& rec, const std::set<std::string>& note, const std::set<std::string>& done)
{
    std::vector<int> r;
    for (size_t i = 0; i < rec.laid.size(); ++i) if ((note.count(rec.laid[i].key) != 0 || (CampNoteHas(note, rec.laid[i].key) != 0 && CampLaidSecond(rec, i) == 0)) && done.count(rec.laid[i].key) == 0) r.push_back((int)i);
    return r;
}
/* ONE PIECE (F1654 item 3): not found here; already linked to this game's town of K (left alone - the engine's circle fallback found it, or
   this game's own maker made it); LEFT ALONE when its town is any other real town (only a piece the load left in the engine's default town,
   or whose link names no live town, is the file's orphan) or a player owns it; else moved - or, standing inside a building, it follows its
   host's move */
enum { kRlNotFound = 0, kRlRight = 1, kRlMove = 2, kRlInside = 3, kRlLeave = 4, kRlUnread = 5 };   /* kRlUnread: F1659 B1 (CampRelinkPieceOfLink) */
inline int CampRelinkPiece(int found, int linkedToTown, int townIsFallback, int playerOwned, int topLevel)
{
    if (found == 0) return kRlNotFound;
    if (linkedToTown != 0) return kRlRight;
    if (townIsFallback == 0 || playerOwned != 0) return kRlLeave;
    return topLevel == 0 ? kRlInside : kRlMove;
}
/* ONE KEY after a pass (F1654 item 2): its town not here - waits for the town; a piece not found or the building read cut - waits for the
   pieces (the next event: the area's pieces listed again, a town built, a camp step); else settled for this load. Every event runs the same
   pass on the facts of that moment, so the order of 'pieces loaded' and 'town here' never matters - only the last state counts. */
/* REVIEW FOLD F1659 N1: a key with a piece whose move faulted or whose town words did not read (faultOrUnread) is not settled either - it
   waits (kRlKeyWaitFault) and is passed again at the next event; a key that faulted on kRlFaultTriesMax passes in this world gives up
   (kRlKeyGaveUp: settled for this load, counted and said once) - a piece that always fails never loops. faultPassesBefore: this key's
   passes with a fault or an unread piece before this one, in this world. The give-up comes before the pieces' wait (bounded either way). */
enum { kRlKeyWaitTown = 0, kRlKeyWaitPieces = 1, kRlKeyDone = 2, kRlKeyWaitFault = 3, kRlKeyGaveUp = 4 };
const int kRlFaultTriesMax = 5;
inline int CampRelinkKeyAfter(int townFound, long long notFound, int readCut, long long faultOrUnread, int faultPassesBefore)
{
    if (townFound == 0) return kRlKeyWaitTown;
    if (faultOrUnread > 0 && faultPassesBefore + 1 >= kRlFaultTriesMax) return kRlKeyGaveUp;
    if (notFound > 0 || readCut != 0) return kRlKeyWaitPieces;
    return faultOrUnread > 0 ? (int)kRlKeyWaitFault : (int)kRlKeyDone;
}
/* REVIEW FOLD F1659 B1: A PIECE'S STORED TOWN LINK - its own town words (Building +0x1D8, what the engine and the load set), NEVER the
   engine's name lookup (0xF6BE0: the building's link only when it names a live town, else the NEAREST town by position - an orphan near this
   camp's town read 'already right' and was never moved, one near another town was left alone). pieceRead / townRead: the piece's words and
   this game's camp town's own words read (0 = a fault); pieceHand / townHand: the five words (type first, 0xB = none); kind: the town lists
   for the piece's words (build.cpp BdTownOfWordsPod: 1 the wilderness town 'Nowhere', 2 a player's town, 3 a world town, 0 none or a dead
   town, -1 the lists did not read). RIGHT = the piece's words ARE this town's own words (all five, exact - no list needed); WILD = none /
   empty words, the wilderness town, no live town or a dead one; OTHER = another live town; UNREAD = a fault, the town's words unknown or the
   lists did not read (never moved, never 'right' - the key waits) */
enum { kRlLinkUnread = -1, kRlLinkOther = 0, kRlLinkRight = 1, kRlLinkWild = 2 };
inline int CampRelinkHandKnown(const int* h)
{
    if (h[0] == 0xB) return 0;
    for (int i = 0; i < 5; ++i) if (h[i] != 0) return 1;
    return 0;
}
inline int CampRelinkLinkOf(int pieceRead, const int* pieceHand, int townRead, const int* townHand, int kind)
{
    if (pieceRead == 0 || townRead == 0 || CampRelinkHandKnown(townHand) == 0) return kRlLinkUnread;
    if (CampRelinkHandKnown(pieceHand) == 0) return kRlLinkWild;
    if (std::memcmp(pieceHand, townHand, 5 * sizeof(int)) == 0) return kRlLinkRight;
    if (kind < 0) return kRlLinkUnread;
    return (kind == 0 || kind == 1) ? (int)kRlLinkWild : (int)kRlLinkOther;
}
/* ONE PIECE FROM ITS STORED LINK (F1659 B1): not found; its words not read - kRlUnread (not moved, not 'right', counted; the key waits);
   else CampRelinkPiece with 'linked to this town' = RIGHT and 'the load's fallback' = WILD */
inline int CampRelinkPieceOfLink(int found, int link, int playerOwned, int topLevel)
{
    if (found == 0) return kRlNotFound;
    if (link == kRlLinkUnread) return kRlUnread;
    return CampRelinkPiece(1, link == kRlLinkRight ? 1 : 0, link == kRlLinkWild ? 1 : 0, playerOwned, topLevel);
}
/* A CAMP'S PIECE THAT CAME IN AS A PLAYER'S. createBuilding ends by giving a stored building the faction of its town, and a building whose
   town link names no live town answers with the NEAREST town (0xF6BE0) - so a camp piece from another game's copy, standing near an
   outpost, loads as that outpost's and its player's. The plain game stores no camp piece, so it never meets this.
   WHAT TELLS IT FROM A PLAYER'S: the camp mark (Building +0x241), stored with the piece. Its writers: the camp maker, this mod where it
   makes a camp's piece (build.cpp CampPieceFinishPod) or gives one back, and one small engine setter with no direct caller found - no
   placement by a player is known to write it. And nothing a player did to it: a house with an inside can be bought, a placement a player
   made carries a placement number. Any doubt keeps the piece the player's.
   givenBack: the piece's record is the mark that names a give-back (piecerec::PieceGivenBack) - as good as the camp mark, for a copy this
   game built from the old record: such a copy has no camp mark, and it is given back (and marked) whoever owns it.
   playerOwned / playersTown: a player's faction owns it / its own town words name a player's outpost (this game's or the copy of
   another player's); campOwnerNpc: the camp's town has an owner here and it is no player's; the rest 1 yes, 0 no, -1 not read. */
enum { kGbNone = 0, kGbGive = 1, kGbKeepUnmarked = 2, kGbKeepInside = 3, kGbKeepHasInside = 4, kGbKeepPlaced = 5, kGbKeepUnread = 6, kGbCount = 7 };
inline int CampGiveBack(int playerOwned, int playersTown, int campOwnerNpc, int marked, int topLevel, int hasInside, int placed, int givenBack)
{
    if (playerOwned == 0 && playersTown == 0 && (givenBack == 0 || marked != 0)) return kGbNone;
    if (playerOwned < 0 || campOwnerNpc == 0 || marked < 0 || topLevel < 0 || hasInside < 0 || placed < 0) return kGbKeepUnread;
    if (marked == 0 && givenBack == 0) return kGbKeepUnmarked;
    if (topLevel == 0) return kGbKeepInside;
    if (hasInside != 0) return kGbKeepHasInside;
    return placed != 0 ? (int)kGbKeepPlaced : (int)kGbGive;
}
/* 1 = the standing piece is a camp's and in the camp's hands: a stale record or saved row of it (no placement number) takes nothing */
inline int CampPieceHeld(int playerOwned, int marked, int topLevel, int hasInside, int placed)
{
    return (playerOwned == 0 && marked == 1 && topLevel == 1 && hasInside == 0 && placed == 0) ? 1 : 0;
}
/* A PIECE RECORD MEETS A CAMP'S PIECE. The mark that names a give-back (givenBack) takes nothing down on any game, whatever the building
   standing there looks like: it stands, only the rows end (kCrStands). A live record with no placement number over a piece the camp holds is
   the old mistake: nothing of it is laid, it ends too (kCrEnds). A piece with a placement number of its own, and every other removal mark
   (a piece taken down, a wall replaced in place, a piece filed again under another key), run as ever (kCrNone). */
enum { kCrNone = 0, kCrStands = 1, kCrEnds = 2 };
inline int CampRecordMeets(int held, int removed, int givenBack, int placed)
{
    if (placed != 0) return kCrNone;
    if (givenBack != 0) return kCrStands;
    return (removed == 0 && held != 0) ? (int)kCrEnds : (int)kCrNone;
}
/* MAY A GAME TAKE THE PIECE AS ITS OWN AGAIN (a scan that finds it, a saved row, a first look's write)? 0 = no: its record is the mark that
   names a give-back and nothing of the piece here has a placement number. So no game writes over that mark, and two games never end and
   make the record in turns. */
inline int CampMayTakeAgain(int givenBack, int placed) { return (givenBack == 0 || placed != 0) ? 1 : 0; }
/* IS A GIVE-BACK MARK UNDER ANOTHER KEY THIS PIECE'S? A copy built from a record can stand a rounding step off it, so its own (live) key is
   not the mark's. Same template and square; a tenth on x and z, and a height one piece's can differ by (stacked furniture stands more than a
   unit apart). alias 1: this game noted this live key for the copy it filed under the mark's key - then up to the one unit inside which the
   camp maker never leaves two of a template (kClDupDist2).
   NEVER ANOTHER PIECE'S: known (the piece has a placement number, a record, a held saved row or another player's row under its own key: that
   says whose it is); marksNear (two marks in reach name nobody); stands: what the building search finds at the mark's key - 1 this very
   piece, 0 nothing, -1 another piece or no sure answer. Of two pieces side by side the search finds the mark's own, or refuses. */
const long kCampNearTenths = 1, kCampNearHighTenths = 5, kCampAliasTenths = 10;
inline int CampKeysNear(const std::string& live, const std::string& mark, long side, long high)
{
    coopbrec::BoxKeyParts a, b;
    if (coopbrec::BoxKeyParse(live, &a) == 0 || coopbrec::BoxKeyParse(mark, &b) == 0 || a.haveY == 0 || b.haveY == 0) return 0;
    const long dy = a.y10 > b.y10 ? a.y10 - b.y10 : b.y10 - a.y10;
    return (dy <= high && poskey::SameSpotSameRecord(a.sid.c_str(), a.sx, a.sy, a.x10, a.z10, b.sid.c_str(), b.sx, b.sy, b.x10, b.z10, side) != 0) ? 1 : 0;
}
inline int CampMarkIsOf(const std::string& live, const std::string& mark, int alias, int known, int marksNear, int stands)
{
    if (known != 0 || stands < 0) return 0;
    if (alias != 0) return CampKeysNear(live, mark, kCampAliasTenths, kCampAliasTenths);
    return (marksNear == 1 && stands == 1) ? CampKeysNear(live, mark, kCampNearTenths, kCampNearHighTenths) : 0;
}
/* THE CAUSE, SHUT WHERE IT IS DECIDED. createBuilding asks its area pick (0x9279C0) for a stored piece whose town link names no live town
   here, and the pick answers with the outpost that covers the spot. 1 = this piece is a camp's: it is given the wilderness town 'Nowhere',
   what the pick itself answers outside every town. So it never enters an outpost's list and keeps its stored owner, and the camp's pass
   moves it to its camp if the camp's list names it (an unlisted one stays in 'Nowhere'). savedMark: the camp mark in its stored state ("flags", kCampSavedFlag; -1 = not read); pickedPlayers: the answer is
   a player's outpost; storedWhose: its stored owner is a player (a camp's house someone bought, a piece taken before): the engine's answer
   stands and the give-back's own rules decide. A piece the camp maker lays, or a player builds, has no stored state and never asks this. */
const int kCampSavedFlag = 4;
inline int CampPickNowhere(int savedMark, int pickedPlayers, int storedPlayers) { return (savedMark == 1 && pickedPlayers != 0 && storedPlayers == 0) ? 1 : 0; }
/* A CAMP'S PIECE NO LIST NAMES. Up to 0.5.2 a camp's list was cut at 64 and the rest of its pieces are in no list, so the camp's pass never
   sees them. A piece that carries the camp mark (or whose record is a give-back's), is a player's and is in no list belongs to a camp that
   COULD HAVE LAID IT - all of: its list is cut (testCap: the test lever's own limit, 0 = none); its template's "debris building" list
   (what the camp maker lays, 0x937570) names the piece's record, or a record the camp's owner puts in the place of one that list names
   (createBuilding asks the town's faction, 0x7F3BD0, in an area loaded for the first time); the piece stands within kCampLaidReach of the
   point the camp was laid around, the reach within which the list was gathered. Never by which of two camps is nearer. */
const float kCampLaidReach = 2000.0f;
inline int CampListCut(size_t pieces, unsigned int testCap)
{
    return (pieces == (size_t)kClPieceMaxBefore || pieces >= (size_t)kClPieceMax || (testCap != 0 && pieces == (size_t)testCap)) ? 1 : 0;
}
/* templateLays: 1 = the camp lays this record, 0 = it does not, -1 = not known yet: the camp's town is not here, so neither is the owner whose
   replacements count - it could have, and the piece waits for that town (CampUnlistedOf) */
inline int CampLaysOf(int inLays, int ownerRead) { return inLays != 0 ? 1 : ownerRead != 0 ? 0 : -1; }
inline int CampCouldHaveLaid(int listCut, int templateLays, float dx, float dz)
{
    return (listCut != 0 && templateLays != 0 && dx * dx + dz * dz <= kCampLaidReach * kCampLaidReach) ? 1 : 0;
}
/* fits: the camps that could have laid it; townsHere: how many of them stand here; owners: the different owners of those. One camp: it is
   that camp's (kUnCamp). Several of one owner: not a player's, but no fact says which camp's - that owner, in 'Nowhere' (kUnNowhere).
   Several of different owners, or none: it stays as it is. A camp not here yet: asked again when a camp's town comes (kUnWait). */
enum { kUnNone = 0, kUnCamp = 1, kUnNowhere = 2, kUnSeveral = 3, kUnWait = 4 };
inline int CampUnlistedOf(int fits, int townsHere, int owners)
{
    if (fits <= 0) return kUnNone;
    if (townsHere < fits) return kUnWait;
    return fits == 1 ? (int)kUnCamp : owners == 1 ? (int)kUnNowhere : (int)kUnSeveral;
}
/* the point an entry's camp was laid around: its nest building's spot, else its town's - from the key alone. 1 = read */
inline int CampLaidKeyPoint(const std::string& key, float* x, float* z)
{
    const std::string b = CampLaidKeyBuilding(key), t = b.empty() ? CampLaidKeyTown(key) : b;
    char sid[poskey::kSidRoom]; int sx = 0, sy = 0; long x10 = 0, z10 = 0, y10 = 0;
    const int form = CampTownKeyForm(t);
    if (form == kTownKeyPosition && poskey::ParseKeySpotH(t.c_str(), sid, (int)sizeof sid, &sx, &sy, &x10, &z10, &y10) == 1) { *x = (float)x10 / 10.0f; *z = (float)z10 / 10.0f; return 1; }
    if (form != kTownKeyList) return 0;
    const char* const end = t.c_str() + t.size();
    long lx = 0, lz = 0;
    const char* const p = poskey::ReadKeyLong(t.c_str() + t.rfind('@') + 1, end, &lx);
    if (p == 0 || p >= end || poskey::ReadKeyLong(p + 1, end, &lz) == 0) return 0;
    *x = (float)lx; *z = (float)lz;
    return 1;
}
/* the template part of a key ("" when it has none) */
inline std::string CampLaidKeyTemplate(const std::string& key)
{
    const size_t a = key.find('|'), e = key.rfind('|');
    return (a == std::string::npos || a == e) ? std::string() : key.substr(a + 1, e - a - 1);
}
/* a town link as another game's numbering leaves it: the same kind and place in the list, a number nobody here has (the containerSerial
   word) - for the test lever that writes a camp's pieces so. step: another number when the first one is taken. 0 = the link names no town */
inline int CampForeignWords(const int* in, unsigned int step, int* out)
{
    if (CampRelinkHandKnown(in) == 0) return 0;
    std::memcpy(out, in, 5 * sizeof(int));
    out[2] = (int)(((unsigned int)in[2] ^ 0x2D5A7C31u) + step);
    return 1;
}

}   // namespace camplaid

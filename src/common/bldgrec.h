#pragma once
/* src/common/bldgrec.h - T-1333 (design a): ONE TOWN BUILDING AS ONE WORLD-SERVER RECORD.
 *
 * One record per town (world) building the engine lets take damage - a WallBuilding piece (a town's wall segments and towers; plain
 * Building and GatewayBuilding take no damage, the vt+0x1F0 hit returns 0; doors keep their own door records, doorrec.h). Its id is
 * `bldg.<sx>.<sy>.#<hash8>`: the area square of the building's position key (its "@x,y@" field, 0..63 each, plain decimal) and the
 * FNV-1a hash of the whole key in eight lower-case hex digits - the door record's id rule (doorrec.h MakeDoorRecId) with its own
 * prefix. The key travels in the record, so a reader checks that the record names that very building. The record's bytes (the
 * `.platoon` file on the world server, message 28 RECORD on the wire), little-endian:
 *
 *   u32 marker 'BLD1' | u32 format (kBgFormat) | u32 flags (kBgFlagSeed: this game's first write of a building it had no record of;
 *   kBgFlagRemoved: an admin deleted the building - every game takes it down wherever it lays the record) |
 *   u32 generation | i32 writer slot | u32 length + the building's key (1..kBgKeyMax bytes, no control byte) | u8 ruined (+0x1A1) |
 *   f32 wall health (the progress +0x164 of its construction state) | f32 its full health (+0x188, needed). Nothing follows (format 1).
 *   T-1554 (F2385 design c), format 2 (kBgFormatLive): then u32 length + the piece record's LIVE part (piecerec.h PieceLivePut /
 *   PieceLiveGet) - a machine's switch, gets battery, battery, input stocks and work bar, and a farm's crop, of a building NO PLAYER OWNS
 *   (a town's generator, battery, light, mine or farm: BgLiveClassKept), written by the area holder (build.cpp TbLiveNote) at the piece
 *   record's own steps (a twentieth of the battery / stocks / bar - PieceLiveDue; a hundredth of the crop - PieceFarmDue) and laid on every
 *   game with the area's records (TbLayOne: PwLiveApply, FarmRecordLay). A town crafting bench's part also carries its craft section (flag bit
 *   7: the craft list, repeat flag and section switches - piecerec.h's craft part), noted by the holder at each look of the bench (build.cpp
 *   TbLiveNoteCraft: a change of the list, switches or repeat, or an order's progress leaving its band - BgLiveDue); the bench's own change
 *   calls (the window's add, removal and repeat, a served ask, the craft step) mark the bench for that look. It is laid with the area's
 *   records (TbLiveLay: BgCraftLayHere, then CraftPartApply). The part carries only those values (BgLiveOk). Nothing follows.
 *
 * A record that is cut short, carries an unknown marker, format or flag, a key that makes no id, a ruined byte other than 0 or 1, a
 * health that is not finite or is below 0, or bytes after its last field DECODES TO REFUSED.
 *
 * THE WORLD SERVER'S RULE (BldgJudgeWrite, the door record's DoorJudgeWrite): only the game the area map names as the holder of the
 * building's area writes, and the record names that game as its writer; a seed is taken only while no record of that id exists (the
 * refused seeder is sent the stored record); any other write carries a generation above the stored one (the very same bytes at the
 * stored generation are a harmless repeat). A record is removed (RECORD_GONE) only by the area's holder: a town rebuilt for a new
 * version (TOWN_VER) loses the area's building records (BldgJudgeRemove). Refusals ride boxrec.h's BOX_REFUSE; a taken write is
 * answered to its writer with RECORD_SEQ and forwarded to every other game.
 *
 * A WALL GROUP: walls joined in a group share ONE health - the group's construction state lives at the lead's own +0x160 (the
 * CARRIER), and every member's vt+0x228 returns it. Each piece has its own record (its own ruin flag); the group's health is written
 * on the record of the carrier AT THE WRITE. The engine groups an area's walls again at each load and the carrier can move, so at a
 * lay the group's health is taken from the NEWEST STANDING RECORD of any wall in the group the engine made at THAT load
 * (BgGroupHealthWinners: this game's own write not yet confirmed, else the world server's seq - never a clock) and laid ONCE, through
 * the group's current carrier (BgLayActionFrom: isCarrier), never once per member.
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>
#include <map>
#include "boxrec.h"    /* the refusal reasons and the BOX_REFUSE message the building record shares */
#include "doorrec.h"   /* the key's area square and hash (DrKeySector, DrHash), the id's area parse (DrParseSector) */
#include "piecerec.h"  /* T-1554: the LIVE part a format-2 record carries (PieceLivePut / PieceLiveGet) and its step rules */

namespace bldgrec {

const unsigned int kProtocol = 232;            /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one; and a town crafting bench's building record carries its craft section (LIVE part flag bit 7: its craft list, repeat flag and section switches; kBgMaxBytes grown for it) - a world server or game of 218 refuses that record; so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries building records */


const unsigned int kBgMarker = 0x31444C42u;    /* 'B','L','D','1' little-endian */
const unsigned int kBgFormat = 1u;
const unsigned int kBgFormatLive = 2u;         /* T-1554: a LIVE part follows the full health */
const unsigned int kBgFlagSeed = 1u;
const unsigned int kBgFlagRemoved = 2u;       /* an admin deleted this building: it is taken down wherever the record is laid, also in a rebuilt town */
const unsigned int kBgFlagOrder = 4u;         /* only with kBgFlagRemoved: the admin's order is still open - no game takes the building down yet, and the world server ends it (done: this flag goes; anything else, a restart of its own too: both go) */
const unsigned int kBgFlagsDelete = kBgFlagRemoved | kBgFlagOrder;
const unsigned int kBgFlagsKnown = kBgFlagSeed | kBgFlagsDelete;
const unsigned int kBgKeyMax = 63u;            /* build.cpp kKeyCap - 1 (the position key ObjectPositionKey writes) */
const unsigned int kBgLiveFlags = piecerec::kPrLiveFlagOn | piecerec::kPrLiveFlagGets | piecerec::kPrLiveFlagBar | piecerec::kPrLiveFlagNoPower
                                 | piecerec::kPrLiveFlagFarm | piecerec::kPrLiveFlagCraft;   /* the LIVE part's flag bits a building record carries */
const unsigned int kBgLiveMaxBytes = 12u + 4u * piecerec::kPrLiveMaxStocks + 8u + 20u
                                     + piecerec::kPrCraftFixedBytes + piecerec::kPrCraftMax * piecerec::kPrCraftEntryMaxBytes + piecerec::kPrCraftCountBytes
                                     + piecerec::kPrCraftSmithBytes;   /* flags, battery, count | stocks | bar, state | crop | craft section (T-1587: its finish count; T-1558: its smith) */
const unsigned int kBgMaxBytes = 24u + kBgKeyMax + 9u + 4u + kBgLiveMaxBytes;   /* format 1's longest (24 + 63 + 9) and format 2's u32 + kBgLiveMaxBytes */
const int kBgMaxSector = 63;
const float kBgMaxNumber = 1.0e7f;
const int kBgBands = 20;                       /* THE STEP: a hit writes when the health crosses a twentieth of full (piecerec.h kPieceLiveDoorBands) */

/* decode results: anything but kBgOk is a refused record */
const int kBgOk = 0, kBgShort = 1, kBgBadMarker = 2, kBgBadFormat = 3, kBgBadRecord = 4, kBgTrailing = 5, kBgTooBig = 6;

struct BldgRec
{
    unsigned int flags, generation;
    int writerSlot;
    std::string key;
    int ruined;
    float progress, needed;
    piecerec::PieceLive live;   /* T-1554: a town machine's or farm's live values (have 0 = none: format 1) */
    BldgRec() : flags(0), generation(0), writerSlot(0), ruined(0), progress(0.0f), needed(0.0f) {}
};

/* ---- the id ---- */
inline bool BgKeyOk(const std::string& k)
{
    if (k.empty() || k.size() > (size_t)kBgKeyMax) return false;
    for (size_t i = 0; i < k.size(); ++i) { const unsigned char c = (unsigned char)k[i]; if (c < 0x20 || c == 0x7F) return false; }
    return true;
}
/* the record id of a building key; "" when the key is not one whose area square is on the grid */
inline std::string MakeBldgRecId(const std::string& key)
{
    int sx = -1, sy = -1;
    if (!BgKeyOk(key) || doorrec::DrKeySector(key.c_str(), &sx, &sy) == 0 || sx < 0 || sx > kBgMaxSector || sy < 0 || sy > kBgMaxSector) return std::string();
    char b[48];
    std::sprintf(b, "bldg.%d.%d.#%08x", sx, sy, doorrec::DrHash(key));
    return std::string(b);
}
/* any spelling of the prefix counts (file names ignore case); only the spelling MakeBldgRecId makes parses */
inline bool IsBldgRecId(const std::string& id)
{
    static const char kPrefix[] = "bldg.";
    if (id.size() < 5) return false;
    for (size_t i = 0; i < 5; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
/* 1 = exactly a spelling MakeBldgRecId makes (its area square into sx / sy when not 0); 0 = not a building record id */
inline int BldgRecIdParse(const std::string& id, int* sx, int* sy)
{
    if (id.compare(0, 5, "bldg.") != 0) return 0;
    size_t at = 5;
    int a = 0, b = 0;
    if (doorrec::DrParseSector(id, &at, '.', &a) == 0 || doorrec::DrParseSector(id, &at, '.', &b) == 0) return 0;
    if (at >= id.size() || id[at] != '#') return 0;
    ++at;
    if (id.size() - at != 8) return 0;
    for (size_t i = at; i < id.size(); ++i) { const char c = id[i]; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0; }
    if (sx) *sx = a;
    if (sy) *sy = b;
    return 1;
}
/* the plugin's area index (sx * 64 + sy) of a building key; -1 when the key names no area on the grid */
inline int BgKeyArea(const std::string& key)
{
    int sx = -1, sy = -1;
    if (doorrec::DrKeySector(key.c_str(), &sx, &sy) == 0 || sx < 0 || sx > kBgMaxSector || sy < 0 || sy > kBgMaxSector) return -1;
    return sx * 64 + sy;
}

/* ---- validity ---- */
inline bool BgNumberOk(float f) { return f == f && f >= 0.0f && f < kBgMaxNumber; }
/* 1 = a LIVE part a building record may carry: none (have 0), or one in range (piecerec PieceLiveValid) holding only the power values
   (switch, gets battery, battery, stocks, bar and work state), a farm's crop and a crafting bench's craft section - no doors, outpost
   link, town fact, pause or lock level (a town building's doors keep their door records; the rest are a player's piece's) */
inline bool BgLiveOk(const piecerec::PieceLive& l)
{
    if (l.have == 0) return true;
    if (l.have != 1 || !piecerec::PieceLiveValid(l)) return false;
    if (l.hasDoors != 0 || l.hasTown != 0 || l.townFact != 0u || l.hasPause != 0 || l.hasLock != 0) return false;
    return l.hasPower != 0 || l.hasFarm != 0 || l.hasCraft != 0;   /* a part that carries nothing is not written */
}
inline bool BldgRecValid(const BldgRec& r)
{
    return (r.flags & ~kBgFlagsKnown) == 0 && (r.flags & kBgFlagsDelete) != kBgFlagOrder && !MakeBldgRecId(r.key).empty() && (r.ruined == 0 || r.ruined == 1) && BgNumberOk(r.progress) && BgNumberOk(r.needed)
           && BgLiveOk(r.live);
}

/* ---- bytes ---- */
/* false = nothing written (*out emptied): the record breaks BldgRecValid */
inline bool EncodeBldgRec(std::vector<char>* out, const BldgRec& r)
{
    if (out == 0) return false;
    out->clear();
    if (!BldgRecValid(r)) return false;
    doorrec::DrPutU32(out, kBgMarker);
    doorrec::DrPutU32(out, r.live.have != 0 ? kBgFormatLive : kBgFormat);
    doorrec::DrPutU32(out, r.flags);
    doorrec::DrPutU32(out, r.generation);
    doorrec::DrPutU32(out, (unsigned int)r.writerSlot);
    doorrec::DrPutU32(out, (unsigned int)r.key.size());
    out->insert(out->end(), r.key.begin(), r.key.end());
    out->push_back((char)r.ruined);
    doorrec::DrPutF32(out, r.progress);
    doorrec::DrPutF32(out, r.needed);
    if (r.live.have != 0)
    {   /* T-1554: the LIVE part, its length first */
        std::vector<char> lv;
        piecerec::PieceLivePut(&lv, r.live);
        if (lv.empty() || lv.size() > (size_t)kBgLiveMaxBytes) { out->clear(); return false; }
        doorrec::DrPutU32(out, (unsigned int)lv.size());
        out->insert(out->end(), lv.begin(), lv.end());
    }
    return true;
}
/* kBgOk: *out holds the record; anything else: refused, *out untouched */
inline int DecodeBldgRec(const char* p, size_t size, BldgRec* out)
{
    if (p == 0 || size < 24u) return kBgShort;
    if (size > (size_t)kBgMaxBytes) return kBgTooBig;
    size_t off = 0;
    unsigned int marker = 0, format = 0, len = 0;
    BldgRec r;
    doorrec::DrGet4(p, size, &off, &marker);
    if (marker != kBgMarker) return kBgBadMarker;
    doorrec::DrGet4(p, size, &off, &format);
    if (format != kBgFormat && format != kBgFormatLive) return kBgBadFormat;
    if (!doorrec::DrGet4(p, size, &off, &r.flags) || !doorrec::DrGet4(p, size, &off, &r.generation) || !doorrec::DrGet4(p, size, &off, &r.writerSlot)
        || !doorrec::DrGet4(p, size, &off, &len)) return kBgShort;
    if (len == 0 || len > kBgKeyMax) return kBgBadRecord;
    if (size - off < (size_t)len) return kBgShort;
    r.key.assign(p + off, len);
    off += len;
    if (!doorrec::DrGet1(p, size, &off, &r.ruined) || !doorrec::DrGet4(p, size, &off, &r.progress) || !doorrec::DrGet4(p, size, &off, &r.needed)) return kBgShort;
    if (format == kBgFormatLive)
    {   /* T-1554: the LIVE part - exactly its length, read by the piece record's own reader, carrying only what BgLiveOk allows */
        unsigned int ll = 0;
        if (!doorrec::DrGet4(p, size, &off, &ll)) return kBgShort;
        if (ll == 0 || ll > kBgLiveMaxBytes) return kBgBadRecord;
        if (size - off < (size_t)ll) return kBgShort;
        unsigned int lf = 0;
        size_t lo = 0;
        if (!doorrec::DrGet4(p + off, ll, &lo, &lf) || (lf & ~kBgLiveFlags) != 0) return kBgBadRecord;
        if (piecerec::PieceLiveGet(p + off, ll, &r.live) == 0) return kBgBadRecord;
        off += ll;
    }
    if (off != size) return kBgTrailing;
    if (!BldgRecValid(r)) return kBgBadRecord;
    if (out) *out = r;
    return kBgOk;
}
inline const char* BldgDecodeWhy(int why)
{
    return why == kBgOk ? "ok" : why == kBgShort ? "cut short" : why == kBgBadMarker ? "not a building record (wrong marker)"
         : why == kBgBadFormat ? "an unknown format" : why == kBgBadRecord ? "a field out of range" : why == kBgTrailing ? "bytes after the last field"
         : why == kBgTooBig ? "larger than the byte cap" : "malformed";
}

/* ---- the world server ---- */
/* One write of building record `id` from slot `senderSlot`; holderSlot: the slot the area map names as the holder of the record's
   area (-1 nobody); exists / storedGen: a stored record and its generation; sameBytes: the bytes equal the stored file.
   coopbrec::kBrAccept, kBrRepeat (nothing to write) or a coopbrec refusal reason - the door record's rule, unchanged. */
inline int BldgJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int holderSlot, int exists, unsigned int storedGen,
                          int sameBytes, BldgRec* out)
{
    if (BldgRecIdParse(id, 0, 0) == 0) return coopbrec::kBrRefuseBadId;
    BldgRec r;
    if (DecodeBldgRec(p, size, &r) != kBgOk) return coopbrec::kBrRefuseUnreadable;
    if (out != 0) *out = r;
    if (MakeBldgRecId(r.key) != id) return coopbrec::kBrRefuseWrongBox;
    if (senderSlot < 0 || r.writerSlot != senderSlot) return coopbrec::kBrRefuseWriter;
    if (holderSlot < 0 || senderSlot != holderSlot) return coopbrec::kBrRefuseNotWriter;
    if (exists != 0)
    {
        if ((r.flags & kBgFlagSeed) != 0) return coopbrec::kBrRefuseSeedExists;
        if (r.generation < storedGen) return coopbrec::kBrRefuseOlder;
        if (r.generation == storedGen) return (sameBytes != 0) ? coopbrec::kBrRepeat : coopbrec::kBrRefuseSameGen;
    }
    return coopbrec::kBrAccept;
}
/* A removal of building record `id`: only the area's holder removes one (a town rebuilt for a new version) */
inline int BldgJudgeRemove(const std::string& id, int senderSlot, int holderSlot)
{
    if (BldgRecIdParse(id, 0, 0) == 0) return coopbrec::kBrRefuseBadId;
    if (senderSlot < 0 || holderSlot < 0 || senderSlot != holderSlot) return coopbrec::kBrRefuseNotWriter;
    return coopbrec::kBrAccept;
}

/* ---- the game: which change is written ---- */
/* the health step of a wall: 0 at no health, 1..kBgBands below full, kBgBands + 1 at full (piecerec.h PieceLiveBandOf's rule) */
inline int BgBand(float progress, float needed)
{
    if (!(needed > 0.0f) || !(needed < kBgMaxNumber)) needed = 1.0f;
    if (!(progress > 0.0001f)) return 0;
    if ((double)progress >= (double)needed * (1.0 - 1e-6)) return kBgBands + 1;
    int b = 1 + (int)std::floor((double)progress / (double)needed * (double)kBgBands);
    if (b > kBgBands) b = kBgBands;
    if (b < 1) b = 1;
    return b;
}
/* what the engine just did to the building: its hit 0x29D520, its ruin flip setDestroyed 0x5567F0, its repair 0x558B10 */
const int kBgCauseHit = 1, kBgCauseRuin = 2, kBgCauseRepair = 3;
/* the facts a change moved against the building's record (no record: a whole, standing wall - the area file's state is never written
   as a change of its own): kBgChRuin the ruin flag, kBgChStep the health crossed a step. A repair counts only when it ADDS health (or
   makes a ruin whole); a hit only lowers it. */
const int kBgChRuin = 1, kBgChStep = 2;
inline int BgChangeMask(int haveRec, const BldgRec& rec, const BldgRec& live, int cause)
{
    const int baseRuined = (haveRec != 0) ? rec.ruined : 0;
    const float baseNeeded = (haveRec != 0 && rec.needed > 0.0f) ? rec.needed : live.needed;
    const float baseProgress = (haveRec != 0) ? rec.progress : baseNeeded;
    int m = 0;
    if (live.ruined != baseRuined) m |= kBgChRuin;
    const int stepMoved = (BgBand(live.progress, live.needed) != BgBand(baseProgress, baseNeeded)) ? 1 : 0;
    if (cause == kBgCauseRepair)
    {
        if ((m & kBgChRuin) != 0 && live.ruined != 0) m &= ~kBgChRuin;   /* a repair never ruins */
        if (stepMoved != 0 && live.progress > baseProgress) m |= kBgChStep;
        return m;
    }
    if (cause == kBgCauseHit)
    {
        if (stepMoved != 0 && live.progress < baseProgress) m |= kBgChStep;
        return m;
    }
    return m & kBgChRuin;   /* a ruin flip: the flag (its health rides with it) */
}
inline std::string BgChangeWords(int m)
{
    std::string s;
    if (m & kBgChRuin) s += " ruin-flag";
    if (m & kBgChStep) s += " health-step";
    return s.empty() ? std::string(" nothing") : s;
}
/* Whether this game writes the record for a change. weHold: the holder of the key's area is this game (1), another game or nobody (0),
   not known (-1); laid: the area's records are laid here (a change seen before the lay is the area file's or the load's, and the
   record wins it); mask: BgChangeMask; selfWrite: the change is the mod's own lay of a record (never written back). */
const int kBgWrite = 0, kBgSkipNotHolder = 1, kBgSkipUnknown = 2, kBgSkipNotLaid = 3, kBgSkipNoChange = 4, kBgSkipSelf = 5;
inline int BgWriteDecide(int weHold, int laid, int mask, int selfWrite)
{
    if (selfWrite != 0) return kBgSkipSelf;
    if (weHold == 0) return kBgSkipNotHolder;
    if (weHold < 0) return kBgSkipUnknown;
    if (laid == 0) return kBgSkipNotLaid;
    if (mask == 0) return kBgSkipNoChange;
    return kBgWrite;
}

/* ---- the game: laying a record ---- */
/* What laying record `rec` on a building whose live values are `live` does, through the engine's own functions (as a player piece's
   copy is made a ruin or whole again, build.cpp): kBgLayWhole - setDestroyed(0) (vt+0x340), kBgLayRuin - setDestroyed(1), kBgLayHealth
   - the construction state's progress set to *healthTo (the HIT result's write, BdApplyStatePod). The ruin flag is every piece's own
   (rec). The health comes from `health` - the group's health record (BgGroupHealthWinners), rec itself for a wall in no group - and
   is laid only on the CARRIER (isCarrier: the building holds its group's state at its own +0x160, or it is in no group) and only when
   both rec and health stand: a group's health is applied once. */
const int kBgLayWhole = 1, kBgLayRuin = 2, kBgLayHealth = 4;
inline int BgLayActionFrom(const BldgRec& rec, const BldgRec& health, const BldgRec& live, int isCarrier, float* healthTo)
{
    int a = 0;
    if (rec.ruined != 0 && live.ruined == 0) a |= kBgLayRuin;
    if (rec.ruined == 0 && live.ruined != 0) a |= kBgLayWhole;
    if (rec.ruined == 0 && health.ruined == 0 && isCarrier != 0 && live.needed > 0.0f)
    {
        float to = health.progress;
        if (health.needed > 0.0f && health.needed != live.needed) to = health.progress / health.needed * live.needed;   /* the record's share of full */
        if (to > live.needed) to = live.needed;
        if (to < 0.0f) to = 0.0f;
        if (std::fabs(to - live.progress) > 0.001f * (live.needed > 1.0f ? live.needed : 1.0f) || (a & kBgLayWhole) != 0)
        {
            a |= kBgLayHealth;
            if (healthTo != 0) *healthTo = to;
        }
    }
    return a;
}
/* a record laid with its own health (a wall in no group, or a lay with no group plan) */
inline int BgLayAction(const BldgRec& rec, const BldgRec& live, int isCarrier, float* healthTo) { return BgLayActionFrom(rec, rec, live, isCarrier, healthTo); }
/* T-1575 (F2579 b): one kept record of a town wall at a lay, as a candidate for its group's health. group: its group as the engine made
   it at THIS load (the caller numbers the groups by their current carrier); pending: this game's own write the world server has not
   answered yet; local: the order of this game's own writes (a counter, no clock); seq: the world server's version of the record (the
   seq it arrived with, or the RECORD_SEQ answer to this game's write; 0 not known); isCarrier: the wall is its group's carrier now. */
struct BgGroupCand
{
    int group, ruined, pending, isCarrier;
    unsigned long long local, seq;
    BgGroupCand() : group(-1), ruined(0), pending(0), isCarrier(0), local(0ULL), seq(0ULL) {}
};
/* 1 = a is newer than b. The world server's seq is ONE counter for every record and only rises (it stamps each taken write with the
   next number), so: this game's write not yet answered is newer than every stored record (it will be stamped above them) - of two
   such writes the later one this game made; else the higher known seq; a record of unknown seq is older than one of known seq. */
inline int BgRecNewer(const BgGroupCand& a, const BgGroupCand& b)
{
    if (a.pending != b.pending) return (a.pending != 0) ? 1 : 0;
    if (a.pending != 0) return (a.local > b.local) ? 1 : 0;
    return (a.seq > b.seq) ? 1 : 0;
}
/* Per candidate, the index of its group's HEALTH RECORD: the newest STANDING record among the group's walls (BgRecNewer); on a tie (no
   seq known for either) the carrier's own record, then the first listed (the caller lists by record id - the same order on every
   game). -1: its group has no standing record. A ruined record keeps its own ruin flag only - its health is never the group's. */
inline std::vector<int> BgGroupHealthWinners(const std::vector<BgGroupCand>& c)
{
    std::vector<int> out(c.size(), -1);
    std::map<int, int> best;
    for (size_t i = 0; i < c.size(); ++i)
    {
        if (c[i].ruined != 0) continue;
        std::map<int, int>::iterator b = best.find(c[i].group);
        if (b == best.end()) { best[c[i].group] = (int)i; continue; }
        const BgGroupCand& w = c[(size_t)b->second];
        if (BgRecNewer(c[i], w) != 0 || (BgRecNewer(w, c[i]) == 0 && c[i].isCarrier != 0 && w.isCarrier == 0)) b->second = (int)i;
    }
    for (size_t i = 0; i < c.size(); ++i)
    {
        std::map<int, int>::const_iterator b = best.find(c[i].group);
        if (b != best.end()) out[i] = b->second;
    }
    return out;
}
/* T-1575: how new this game's copy of one building record is, for BgGroupCand. own: this game's write not answered yet - ranked newest
   (local: the order of this game's own writes, a counter); it ends at the world server's answer (RECORD_SEQ, a refusal), at the arrival
   of the stored copy (taken or older) and at a world-server link reset - the server drops some writes with no answer (a locked file,
   a repeat, a write lost with the link), so the rank never outlives the link it was sent on. seq: the world server's version of the
   copy kept (0 not known); confSeq: the version of the last copy the world server confirmed or sent - put back when a refusal puts
   that copy back. */
struct BgRankBook
{
    int own;
    unsigned long long local, seq, confSeq;
    BgRankBook() : own(0), local(0ULL), seq(0ULL), confSeq(0ULL) {}
};
inline void BgRankOnSend(BgRankBook* b, unsigned long long n) { b->own = 1; b->local = n; b->seq = 0ULL; }
inline void BgRankOnEcho(BgRankBook* b, unsigned long long seq) { b->own = 0; if (seq != 0ULL) b->seq = seq; b->confSeq = b->seq; }
/* the stored copy arrived: taken (not older than the kept copy) - its seq is the kept one's, except a copy of the same generation with
   no seq (another game's link) keeps the known one; older (not taken) - only this game's rank ends */
inline void BgRankOnArrival(BgRankBook* b, int taken, int sameGen, unsigned long long seq)
{
    b->own = 0;
    if (taken == 0) return;
    if (seq != 0ULL || sameGen == 0) b->seq = seq;
    b->confSeq = b->seq;
}
/* a refusal of this game's write (pending: that write was still waiting for its answer here): undone (the confirmed copy put back) -
   its version with it; else the kept copy's version is not known. Nothing pending (the stored copy arrived first and is kept): the
   rank is left as it is - a refusal changes it only for the write it refuses */
inline void BgRankOnRefuse(BgRankBook* b, int pending, int undone)
{
    if (pending == 0) return;
    b->own = 0;
    b->seq = (undone != 0) ? b->confSeq : 0ULL;
}
inline void BgRankOnLinkReset(BgRankBook* b) { b->own = 0; }
inline void BgRankCand(const BgRankBook& b, BgGroupCand* c) { c->pending = b.own; c->local = b.local; c->seq = b.seq; }
/* what a carrier's own record's lay does about its group's health (planned: its group has a health record in the lay's plan):
   kBgGhOwn - its own record's health (no plan, or its own record is the newest), kBgGhNewest - the newer record of another wall of
   the group, kBgGhNone - none (the newest is one this game's building carries already: a link return) */
const int kBgGhOwn = 0, kBgGhNewest = 1, kBgGhNone = 2;
inline int BgCarrierHealth(int planned, int winIsOwn, int winLays) { return (planned == 0 || winIsOwn != 0) ? kBgGhOwn : (winLays != 0 ? kBgGhNewest : kBgGhNone); }
/* 1 = a group's health record is laid on its carrier alone after the records: the carrier's own record's lay did not land (done 0 -
   it has no record, its record was not laid now, or its lay faulted), the record is not carried here already, and (an arrival) the
   group is the arrived record's. Never twice: a landed lay marks the group done. */
inline int BgGroupRestLays(int done, int winLays, int onlyMatches) { return (done == 0 && winLays != 0 && onlyMatches != 0) ? 1 : 0; }
/* 1 = a group's health is NOT laid (counted): its group has a health record that this lay should lay, but its carrier does not stand
   after the lay (its own record says ruin, or the carrier is unreadable) - health is laid only on a standing carrier */
inline int BgGroupHealthSkipped(int haveHealthRec, int carrierStands) { return (haveHealthRec != 0 && carrierStands == 0) ? 1 : 0; }

/* ---- the game: who runs a hit ---- */
/* A melee hit on a TOWN wall (no player owns it) or a town building's door, in a game that is not single-player (multi: RoleIsSingle
   is false - whatever the player count, fold 2: one road for one player or many) and not the mod's own replay. copyAttacker: the blow's attacker is a COPY on this game of a character another game runs (a uid this game does not own - a
   player's character or an NPC; combat.cpp's puppet test for a blow on a character, F349): the blow is DROPPED here (kBgHitDropCopy) -
   the attacker's own game swings it too and counts it there (runs it as the holder, or asks the holder), so a building hit counts once.
   Otherwise, with the damage read, the hit is HELD (kBgHitHold: the hook then decides, BgWallHitKept for a wall; a door is kept only on
   a game that does not hold its area). Any other case runs the engine's hit where it landed. index: a door's index in its building's
   door list (-1 for a wall); maxDoor: the HIT wire's cap. */
const int kBgHitEngine = 0, kBgHitHold = 1, kBgHitDropCopy = 2;
inline int BgTownHitRoute(int target, int index, int maxDoor, int playerOwned, int multi, int damageRead, int replay, int copyAttacker)
{
    if (target == 0 || playerOwned != 0 || multi == 0 || replay != 0) return kBgHitEngine;
    if (copyAttacker != 0) return kBgHitDropCopy;
    if (damageRead == 0) return kBgHitEngine;
    if (index > maxDoor) return kBgHitEngine;
    return kBgHitHold;
}
/* Decision 1609 a: a blow on a PLAYER-BUILT wall or a player piece's door whose attacker is a COPY here of a character another game runs
   (TbAttackerIsCopy - combat.cpp's F349 test) is DROPPED, as a town building's is: the attacker's own game swings it too and sends it to
   the piece's writer (or runs it as the writer), so it counts once. Only while another player is known (no copies otherwise) and never
   for the mod's own replay. target: the hit lands on a wall / a door of a piece. 1 = drop */
inline int BgPlayerHitDropCopy(int target, int playerOwned, int othersKnown, int replay, int copyAttacker)
{
    return (target != 0 && playerOwned != 0 && othersKnown != 0 && replay == 0 && copyAttacker != 0) ? 1 : 0;
}
/* A town WALL's hit the route holds: kept from the engine where it lands (queued for the main thread) unless this game holds the area
   AND the area's records are laid here - then the engine's hit runs at once and its record is written. A holder's hit before the lay
   is kept and run after the lay (the lay would lay the record over it), and a hit while the holder is not known is kept until it is
   (fold 1 A / C). weHold as BgWriteDecide's. 1 = kept */
inline int BgWallHitKept(int weHold, int laid) { return (weHold == 1 && laid != 0) ? 0 : 1; }
/* The main thread's decision for a held town hit (or a town wall repair's gain made here): weHold as BgWriteDecide's; holderSlot the
   holder's slot (-1 unknown); laid: the area's records are laid here; door: a door's hit. This game holds: the engine's hit runs here
   (a repair: its record is written) - a wall's only once the area's records are laid, before that it waits for the lay (kBgHoldToLay,
   run by TbAreaLay). Another game holds: asked of it (HIT ask naming the building's key). Not known: a wall's hit or repair waits for
   the holder to be known (kBgWaitHolder, an area map event); a door's runs here - its door record holds its change until the holder
   is known (doorrec.h kDrHoldUntilLaid). */
const int kBgRunHere = 0, kBgAskHolder = 1, kBgRunLocalNoHolder = 2, kBgHoldToLay = 3, kBgWaitHolder = 4;
inline int BgHeldHitDecide(int weHold, int holderSlot, int laid, int door)
{
    if (weHold == 1) return (laid != 0 || door != 0) ? kBgRunHere : kBgHoldToLay;
    if (weHold == 0 && holderSlot >= 0) return kBgAskHolder;
    return (door != 0) ? kBgRunLocalNoHolder : kBgWaitHolder;
}
/* A town wall REPAIR whose gain the engine already made here, decided by this game as the holder after a wait (for the lay or for
   the holder). laidSince: the area's records were laid here after the repair ran (the lay set the group's health to the record's, so
   the gain is no longer on the wall); haveRec: a record of the wall group's carrier is kept. kBgRepairAddGain: the gain is added again
   over the laid record (TbRepairHere) and written; kBgRepairWriteLive: the wall's health still holds the gain - written as it is
   (BgChangeMask decides). */
const int kBgRepairWriteLive = 0, kBgRepairAddGain = 1;
inline int BgRepairAfterWait(int laidSince, int haveRec) { return (laidSince != 0 && haveRec != 0) ? kBgRepairAddGain : kBgRepairWriteLive; }
/* Fold 2: the kept hits and repair gains of ONE town wall, one entry per wall key (so the kept list is bounded by walls, not by hits,
   and nothing is dropped for its length). hits / cut / blunt: how many hits and their summed damage numbers. They are run again as
   `hits` hits of the average, never as one hit of the sum: the engine's hit 0x29D520 clamps each hit's weighed damage to [10, 60]
   before taking it off the health (Read, build/decomp_29d520.txt and the 1.0.65 exe's constants), so one summed hit would lose
   damage. gainGone: repair gains made here that a lay since then laid a kept record over (no longer on the wall - added again);
   gainLive: gains made at the area's lay count `serial` (still on the wall unless a later lay laid a record over them). */
struct BgWaitSum
{
    int hits;
    double cut, blunt;
    int gainHave;
    double gainGone, gainLive;
    unsigned int serial;
    BgWaitSum() : hits(0), cut(0.0), blunt(0.0), gainHave(0), gainGone(0.0), gainLive(0.0), serial(0u) {}
};
inline void BgWaitAddHits(BgWaitSum* w, int hits, double cut, double blunt)
{
    if (w == 0 || hits <= 0) return;
    w->hits += hits; w->cut += cut; w->blunt += blunt;
}
/* a repair gain made at the area's lay count `serial`; haveRec: a record of the wall group's carrier is kept here (a lay sets the
   group's health from it). Gains made before a lay that laid a record are moved to gainGone, as BgRepairAfterWait decides one. */
inline void BgWaitAddGain(BgWaitSum* w, double gain, unsigned int serial, int haveRec)
{
    if (w == 0 || !(gain > 0.0)) return;
    if (w->gainHave != 0 && w->serial != serial && BgRepairAfterWait(1, haveRec) == kBgRepairAddGain) { w->gainGone += w->gainLive; w->gainLive = 0.0; }
    w->gainLive += gain;
    w->serial = serial;
    w->gainHave = 1;
}
/* a released entry kept again (still waiting) folded into the entry kept since for the same wall: the counts add, gains by their lay */
inline void BgWaitMerge(BgWaitSum* into, const BgWaitSum& from, int haveRec)
{
    if (into == 0) return;
    BgWaitAddHits(into, from.hits, from.cut, from.blunt);
    if (from.gainHave == 0) return;
    into->gainGone += from.gainGone;
    if (into->gainHave == 0) { into->gainLive = from.gainLive; into->serial = from.serial; into->gainHave = 1; return; }
    BgWaitAddGain(into, from.gainLive, from.serial, haveRec);
}
/* The gain the holder adds again over the wall now (the area's lay count serialNow): the gains a lay laid a record over */
inline double BgWaitGainToAdd(const BgWaitSum& w, unsigned int serialNow, int haveRec)
{
    if (w.gainHave == 0) return 0.0;
    return w.gainGone + ((BgRepairAfterWait(w.serial != serialNow ? 1 : 0, haveRec) == kBgRepairAddGain) ? w.gainLive : 0.0);
}
/* How many of a released wall's kept hits are asked of the holder now: as many as the ask list has room for (outUsed of outCap); the
   rest stay kept and go at the next area map - never past the list's cap, where the oldest ask would be dropped */
inline int BgWaitAskNow(int hits, size_t outUsed, size_t outCap)
{
    if (hits <= 0 || outUsed >= outCap) return 0;
    const size_t room = outCap - outUsed;
    return ((size_t)hits < room) ? hits : (int)room;
}
/* The kept list's line: only a wall's FIRST keep writes one; a hit added to a kept wall and a re-keep at an area map (the holder still
   not known, or the holder before its lay) are counted only. 1 = write the line */
inline int BgWaitKeepLine(int created, int rekeep) { return (created != 0 && rekeep == 0) ? 1 : 0; }
/* The asking game's side of the holder's answer to its town WALL REPAIR ask (door -1): 'ruin' - the holder's wall is a ruin while this
   game's own repair ran here (the engine's repair 0x558B10 makes a ruin whole: it resets the progress and calls setDestroyed(0) -
   Read, .modding/05-findings.md:20023) - its wall is laid a ruin again, so it matches the holder (fold 1 D). 1 = lay the ruin */
inline int BgRepairRuinUndo(int repair, int door, int answerRuin) { return (repair != 0 && door < 0 && answerRuin != 0) ? 1 : 0; }
/* The holder's answer to a HIT ask naming a town building: not the holder now - 'not the writer' (the asker asks once more); not loaded
   here - 'not loaded'; a ruined wall takes no hit and no repair gain - 'ruin'; a resend of an ask already run - applied, not run again;
   else run (applied). Values are buildwire.h's HIT verdicts, passed in. */
inline int BgHitAskVerdict(int weHold, int loaded, int ruined, int dup, int vApplied, int vNotWriter, int vNotLoaded, int vRuin)
{
    if (weHold != 1) return vNotWriter;
    if (loaded == 0) return vNotLoaded;
    if (dup != 0) return vApplied;
    if (ruined != 0) return vRuin;
    return vApplied;
}

/* ---- the game: records kept ---- */
/* the next generation this game writes: above the record it knows and above any generation a refusal named */
inline unsigned int BgNextGen(int haveRec, unsigned int gen, unsigned int floorGen) { return doorrec::DoorRecNextGen(haveRec, gen, floorGen); }
/* a received record is kept when nothing is kept for its id or its generation is not below the kept one */
inline int BgArrivalTakes(int haveKept, unsigned int keptGen, unsigned int gen) { return doorrec::DoorRecArrivalTakes(haveKept, keptGen, gen); }
/* a refusal: older / same generation - written again above it (at most doorrec::kDrRewriteCap times); a seed where a record exists -
   the stored record wins (sent back and laid); anything else dropped (the door record's rule) */
inline int BgRefuseNext(int reason, int rewrites) { return doorrec::DoorRecRefuseNext(reason, rewrites); }
/* A town REBUILT here for a new version (TOWN_VER): at the area's first lay after it, the area's kept building records are never laid
   (they describe the old town); the holder removes them from the world server, every game forgets them. A removal whose holder is not
   known yet waits for the area map (an event); another game holding the area drops it (that game removes them). */
const int kBgGoneWait = 0, kBgGoneSend = 1, kBgGoneDrop = 2;
inline int BgGoneDecide(int weHold) { return (weHold < 0) ? kBgGoneWait : ((weHold == 1) ? kBgGoneSend : kBgGoneDrop); }
/* AN ADMIN DELETED IT (kBgFlagRemoved). townOwned: 1 = a town (no player) owns the building now, 0 = a player does, -1 = not
   readable. The flag takes down only a town's building: one bought in the meantime stands, whatever the record says. */
inline int BgRemovedFlag(unsigned int flags) { return (flags & kBgFlagRemoved) != 0 ? 1 : 0; }
/* the two flags as the world server compares them: 0, removed, or removed with its order still open */
inline int BgDeleteBits(unsigned int flags) { return (int)(flags & kBgFlagsDelete); }
inline int BgOrderOpen(unsigned int flags) { return (flags & kBgFlagsDelete) == kBgFlagsDelete ? 1 : 0; }
/* the record says removed: does this game look at the building? With the order open only the game that carries it out (ordered), to answer it (admindelete::RemoveStep) */
inline int BgOrderLets(unsigned int flags, int ordered) { return (BgOrderOpen(flags) == 0 || ordered != 0) ? 1 : 0; }
inline int BgRemovedTakesDown(unsigned int flags, int townOwned) { return (BgRemovedFlag(flags) != 0 && townOwned == 1) ? 1 : 0; }
/* the town was rebuilt for a new version: only the records of deleted buildings stay (the new town has the same building again) */
inline int BgRebuiltKeeps(unsigned int flags) { return BgRemovedFlag(flags); }
/* the flags of this game's next write: a deletion stays on the record through every later write */
inline unsigned int BgWriteFlags(unsigned int recFlags, int seed) { return (recFlags & kBgFlagsDelete) | (seed != 0 ? kBgFlagSeed : 0u); }
/* THE FLAGS ON THE WORLD SERVER. storedBits: the stored record's BgDeleteBits (0 without a record, -1 not readable now); newBits: the
   write's; jobOpen: the writer's game holds an open 'Delete building' job for this very building; bought: a player owns it. A write
   that leaves them as they are stored is an ordinary one. Under such a job alone they are set, both together, on a building no
   player owns, or both taken away while the order is open. 1 = may be written. */
inline int BldgFlagWriteOk(int storedBits, int newBits, int jobOpen, int bought)
{
    if (storedBits < 0) return 0;
    if (storedBits == newBits) return 1;
    if (jobOpen == 0) return 0;
    if (newBits == (int)kBgFlagsDelete) return (storedBits == 0 && bought == 0) ? 1 : 0;
    return (newBits == 0 && storedBits == (int)kBgFlagsDelete) ? 1 : 0;
}
/* a record that says removed is taken off the world server by no game. 1 = may be taken off */
inline int BldgFlagRemoveOk(int storedBits) { return storedBits == 0 ? 1 : 0; }
/* a job ended. byThisJob: the flags were written under it. Done: the building is a deleted one now; ended any other way: the world
   server takes the flags back */
const int kBgJobNothing = 0, kBgJobDone = 1, kBgJobTakeBack = 2;
inline int BldgFlagJobEnd(int byThisJob, int done) { return byThisJob == 0 ? kBgJobNothing : (done != 0 ? kBgJobDone : kBgJobTakeBack); }
/* at the world server's start no job is open: a record whose order is still open (or whose file is held now, -1) is looked at to be
   taken back; a done deletion stays. 1 = looked at */
inline int BldgFlagAtStart(int storedBits) { return (storedBits < 0 || (storedBits & (int)kBgFlagOrder) != 0) ? 1 : 0; }
/* the stored record p[0,n) as the world server ends it, one generation higher: what kBgJobDone - the order flag goes, the building stays
   deleted; kBgJobTakeBack - both go (onlyOpen: only while the order is open). 1 = *out is to be stored, 0 = nothing to do, -1 not
   readable */
inline int BldgFlagSettled(const char* p, size_t n, int what, int onlyOpen, std::vector<char>* out)
{
    BldgRec r;
    if (DecodeBldgRec(p, n, &r) != kBgOk) return -1;
    if (BgRemovedFlag(r.flags) == 0 || ((what == kBgJobDone || onlyOpen != 0) && BgOrderOpen(r.flags) == 0)) return 0;
    r.flags = (what == kBgJobDone) ? kBgFlagRemoved : 0u;
    ++r.generation;
    return EncodeBldgRec(out, r) ? 1 : -1;
}
/* and the time it is stored with: later than the stored one, so a game that says it holds the record of that time is sent this one */
inline long long BldgSettledStamp(long long storedAt) { return storedAt + 1; }

/* ---- T-1554 (F2385 design c): A TOWN MACHINE'S OR FARM'S LIVE VALUES ON ITS BUILDING RECORD ----
   The classes whose live values a building no player owns keeps on its record (RTTI type names, keptwire.h's lists): the power kinds
   (generator, wind generator, a useable machine - a battery among them - and a production machine: a mine, a water pump, a rain
   collector), the farm, the light and the crafting bench (its craft section beside its power values). A furnace, torture rack, storage,
   research bench and turret are not. */
const char* const kBgLiveClasses[] = { ".?AVProductionBuilding@@", ".?AVFarmBuilding@@", ".?AVGeneratorBuilding@@", ".?AVWindGeneratorBuilding@@",
                                       ".?AVRainCollectorBuilding@@", ".?AVUseableStuff@@", ".?AVLightBuilding@@", ".?AVCraftingBuilding@@" };
inline int BgLiveClassKept(const char* cls)
{
    if (cls == 0) return 0;
    for (size_t i = 0; i < sizeof(kBgLiveClasses) / sizeof(kBgLiveClasses[0]); ++i) if (std::strcmp(cls, kBgLiveClasses[i]) == 0) return 1;
    return 0;
}
/* which part of the LIVE part a note carries: the power values (the POWER_STATE look), the crop (the farm drain) or a crafting bench's
   craft section (the bench's look, TbLiveNoteCraft) */
const int kBgLivePower = 1, kBgLiveFarm = 2, kBgLiveCraft = 4;
/* the craft section of from into *to (its other values kept); from without one clears it */
inline void BgLiveCraftCopy(piecerec::PieceLive* to, const piecerec::PieceLive& from)
{
    if (to == 0) return;
    piecerec::PieceCraftClear(to);
    if (from.have == 0 || from.hasCraft == 0) return;
    to->hasCraft = 1; to->craftFlags = from.craftFlags; to->craftInOn = from.craftInOn; to->craftIn = from.craftIn; to->craftTotal = from.craftTotal;
    to->craft = from.craft;
    to->craftCount = from.craftCount;   /* T-1587: the finish count rides with its list */
    to->craftSmith = from.craftSmith;   /* T-1558: and the smith (its known flag in craftFlags) */
}
/* the power values of from into *to (its crop kept); from without power values clears them */
inline void BgLivePowerCopy(piecerec::PieceLive* to, const piecerec::PieceLive& from)
{
    if (to == 0) return;
    const int has = (from.have != 0 && from.hasPower != 0) ? 1 : 0;
    to->hasPower = has; to->on = has != 0 ? from.on : 0; to->gets = has != 0 ? from.gets : 0; to->battery = has != 0 ? from.battery : 0.0f;
    to->n = has != 0 ? from.n : 0;
    for (unsigned int i = 0; i < piecerec::kPrLiveMaxStocks; ++i) to->stock[i] = (has != 0 && (int)i < from.n) ? from.stock[i] : 0.0f;
    to->hasBar = has != 0 ? from.hasBar : 0; to->bar = (has != 0 && from.hasBar != 0) ? from.bar : 0.0f; to->state = (has != 0 && from.hasBar != 0) ? from.state : 0;
}
/* the LIVE part the record carries after a note of `which` (part): the record's own part (base; have 0 = none) with that part replaced */
inline piecerec::PieceLive BgLiveMerge(const piecerec::PieceLive& base, const piecerec::PieceLive& part, int which)
{
    piecerec::PieceLive o;
    o.have = 1;
    BgLivePowerCopy(&o, which == kBgLivePower ? part : base);
    piecerec::PieceFarmCopy(&o, which == kBgLiveFarm ? part : (base.have != 0 ? base : piecerec::PieceLive()));
    BgLiveCraftCopy(&o, which == kBgLiveCraft ? part : base);
    return o;
}
/* THE STEP RULE - 1 = the noted values are written against the record's (rec; haveRec 0 / rec.have 0 = no record or no LIVE part: the
   first write): the crop at the piece record's farm rule (a clear event, or growth / death crossing a hundredth - PieceFarmDue); the power
   values at its machine rule (the switch or gets battery flipped, the battery or a stock crossing a twentieth of full, the stock count,
   a stock rising or emptied, the bar crossing its band - PieceLiveDue; a work state change once it has held stateHeldMs: the POWER_STATE
   look passes the default, kPieceLiveStateHoldMs - its looks are already spaced, so a change is written at once; the town node's note
   (build.cpp TbLiveNoteMine, every 500 ms farm pass) passes its state's real hold time - piecerec PieceLiveStateHeld - so a worker
   flipping between working and idle writes nothing of its own) */
inline int BgLiveDue(int haveRec, const piecerec::PieceLive& rec, const piecerec::PieceLive& now, int which, float capacity, const float* peak, int barBands,
                     unsigned int stateHeldMs = piecerec::kPieceLiveStateHoldMs)
{
    if (which == kBgLiveCraft)
    {   /* the craft section: the list, switches or repeat changed (PieceCraftSameOf), or an order's progress left its band (PieceCraftProgDue) */
        if (now.have == 0 || now.hasCraft == 0) return 0;
        if (haveRec == 0 || rec.have == 0 || rec.hasCraft == 0) return 1;
        return (piecerec::PieceCraftSameOf(rec, now) == 0 || piecerec::PieceCraftProgDue(rec, now) != 0) ? 1 : 0;
    }
    if (which == kBgLiveFarm)
    {
        if (now.hasFarm == 0) return 0;
        if (haveRec == 0 || rec.have == 0 || rec.hasFarm == 0) return 1;
        return piecerec::PieceFarmDue(rec, now);
    }
    if (now.have == 0 || now.hasPower == 0) return 0;
    if (haveRec == 0 || rec.have == 0 || rec.hasPower == 0) return 1;
    return piecerec::PieceLiveDue(rec, peak, capacity, -1, now, -1, barBands, stateHeldMs);
}
/* THE FIRST WRITE: a note the holder made before its area's records were laid is kept (the values are the area save's); at the lay it is
   written as the first record (a seed) only when this game holds the area and no record of it is kept - a kept record was just laid over
   the save's values, so the note is dropped and the next look notes from the laid values. 1 = write it */
inline int BgLivePendWrite(int weHold, int haveRec) { return (weHold == 1 && haveRec == 0) ? 1 : 0; }
/* the lay: which parts of a record's LIVE part are laid on a building no player owns (a wall's record carries none) */
inline int BgLiveLayParts(const BldgRec& rec, int isWall)
{
    if (isWall != 0 || rec.live.have == 0) return 0;
    return (rec.live.hasPower != 0 ? kBgLivePower : 0) | (rec.live.hasFarm != 0 ? kBgLiveFarm : 0) | (rec.live.hasCraft != 0 ? kBgLiveCraft : 0);
}
/* the lay of a craft section: at the area's first lay in this load the record is laid on every game, the area holder's bench included (that
   bench shows the area save's list, the record the last holder's - one that crashed or quit without saving); after it, only on a game that
   does not run the bench (the runner's own list is the section's one source - piecerec PieceCraftApplyPlan). 1 = lay it on this game */
inline int BgCraftLayHere(int firstLay, int runnerHere) { return (firstLay != 0 || runnerHere == 0) ? 1 : 0; }
/* a faulted first lay's retry (build.cpp PccOwed): dropped once a player's change marked the bench since (playerMarked 1) - the retry would
   lay the record's older list over the queue the player just changed on the bench's runner. Any other owed apply is kept. 1 = keep it */
inline int BgCraftRetryKeep(int firstLay, int playerMarked) { return (firstLay != 0 && playerMarked != 0) ? 0 : 1; }
/* T-1554 after T3242: A TOWN NODE'S WORK BAR. A worked node (a mine: a production machine off the power network) sends no POWER_STATE, so
   its bar reached the record only through that send's note - never (T3242: the iron rock's bar 0.344 kept by nothing). Now where its
   MINE_STATE is sent (farm.cpp MsSendRound, on the game running its step) its bar and work state are noted as a power-half note (no new
   kind: the power half carries a bar, and a bar rides only with power values - piecerec PieceLiveValid): the machine's own power read
   (power) with the MINE_STATE read's bar and state. 1 = *out is the note; 0 none - a building a player owns (townOwned not 1: its piece
   record or MINE_STATE carries the bar), the power values unread, or a bar out of range */
inline int BgMineNotePart(int townOwned, const piecerec::PieceLive& power, float bar, int state, piecerec::PieceLive* out)
{
    if (out == 0 || townOwned != 1 || power.have == 0 || power.hasPower == 0 || !piecerec::PrLiveBarOk(bar, state)) return 0;
    *out = power;
    out->hasBar = 1; out->bar = bar; out->state = state;
    return 1;
}

/* ---- TEST-ONLY lever `buildtest townhit <key> <cut> <blunt> [door | door=<i>] [times]` (build.cpp BdTestTownHit) ----
   The words after `townhit`: a town building's whole position key (no space; at most kBgKeyMax bytes), the two damage numbers the
   engine's melee hit weighs (cut, blunt: plain decimals in [0, maxDamage]), then optionally `door` (the building's door 0) or
   `door=<i>` (door i, 0..maxDoor), then optionally how many hits in one safe point (1..200, default 1). door -1 = the building itself
   (a wall). 1 = parsed into *out, 0 = refused (*out untouched). */
struct BgTownHitLever { std::string key; float cut; float blunt; int door; int times; std::string recon; };   /* recon: BgTownHitLeverParseRecon */
inline int BgLeverNumber(const std::string& s, float lo, float hi, float* out)
{
    if (s.empty() || s.size() > 24u) return 0;
    int dot = 0;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] == '.') { if (++dot > 1) return 0; }
        else if (s[i] < '0' || s[i] > '9') return 0;
    }
    if (s == ".") return 0;
    const double v = std::atof(s.c_str());
    if (!(v >= (double)lo && v <= (double)hi)) return 0;
    *out = (float)v;
    return 1;
}
inline int BgTownHitLeverParse(const std::vector<std::string>& w, float maxDamage, int maxDoor, BgTownHitLever* out)
{
    if (w.size() < 3u || w.size() > 5u) return 0;
    const std::string& key = w[0];
    if (key.empty() || key.size() > (size_t)kBgKeyMax || BgKeyArea(key) < 0) return 0;
    for (size_t i = 0; i < key.size(); ++i) if ((unsigned char)key[i] <= 0x20u) return 0;
    BgTownHitLever r;
    r.key = key; r.door = -1; r.times = 1;
    if (!BgLeverNumber(w[1], 0.0f, maxDamage, &r.cut) || !BgLeverNumber(w[2], 0.0f, maxDamage, &r.blunt)) return 0;
    size_t at = 3;
    if (at < w.size() && w[at].compare(0, 4, "door") == 0)
    {
        if (w[at] == "door") r.door = 0;
        else if (w[at].size() > 5u && w[at][4] == '=')
        {
            float d = 0.0f;
            const std::string n = w[at].substr(5);
            if (n.find('.') != std::string::npos || !BgLeverNumber(n, 0.0f, (float)maxDoor, &d)) return 0;
            r.door = (int)d;
        }
        else return 0;
        ++at;
    }
    if (at < w.size())
    {
        float t = 0.0f;
        if (w[at].find('.') != std::string::npos || !BgLeverNumber(w[at], 1.0f, 200.0f, &t)) return 0;
        r.times = (int)t;
        ++at;
    }
    if (at != w.size()) return 0;
    *out = r;
    return 1;
}
/* T-1575 TEST-ONLY (DEV build) `buildtest townhit <key> <cut> <blunt> [door|door=<i>] [times] recon <wallKey|member>`: the words end
   with `recon` and a town wall's whole key (or `member`: a wall of the hit wall's group that is not its lead - the hit wall itself when
   it is not the lead, else the member with the smallest key); the rest parse as BgTownHitLeverParse. A wall only (no door word). The
   hit's group-health record is then written on that wall instead of the lead (BgReconDecide) - the state a moved lead leaves. */
inline int BgTownHitLeverParseRecon(const std::vector<std::string>& w, float maxDamage, int maxDoor, BgTownHitLever* out)
{
    if (w.size() < 2u || w[w.size() - 2] != "recon") return BgTownHitLeverParse(w, maxDamage, maxDoor, out);
    const std::string& on = w[w.size() - 1];
    if (on != "member")
    {
        if (on.empty() || on.size() > (size_t)kBgKeyMax || BgKeyArea(on) < 0) return 0;
        for (size_t i = 0; i < on.size(); ++i) if ((unsigned char)on[i] <= 0x20u) return 0;
    }
    BgTownHitLever r;
    if (BgTownHitLeverParse(std::vector<std::string>(w.begin(), w.end() - 2), maxDamage, maxDoor, &r) == 0 || r.door >= 0) return 0;
    if (on != "member" && BgKeyArea(on) != BgKeyArea(r.key)) return 0;
    r.recon = on;
    *out = r;
    return 1;
}
/* the recon lever's road at the hit's write (and its check before the hit): armedForWall - the lever named this hit wall; onFound -
   the named wall is a loaded town wall; sameGroup - its group's lead now is the hit wall's; onIsLead - it IS that lead; onStands - not a
   ruin. kBgReconOn: the record is written on the named wall (the lead gets none from this hit); kBgReconSkip: refused - the record goes
   to the lead as for any hit; kBgReconNone: not the lever's hit */
const int kBgReconNone = 0, kBgReconOn = 1, kBgReconSkip = 2;
inline int BgReconDecide(int armedForWall, int cause, int onFound, int sameGroup, int onIsLead, int onStands)
{
    if (armedForWall == 0 || cause != kBgCauseHit) return kBgReconNone;
    if (onFound == 0 || sameGroup == 0 || onIsLead != 0 || onStands == 0) return kBgReconSkip;
    return kBgReconOn;
}

/* A LINK RETURN'S LAY: the kept records are laid again when the world-server link comes back. What a building's live values carry
   here is kept per record id (BgCarried): the generation and writer of this game's own write (or its confirmation) and of the record
   laid on it on this load. While the area stayed loaded since its last completed lay (BgAreaStayed: a link return, not a load), a
   record older than that, or the same generation by the same writer, is already on the building - it is kept as this game's copy
   (the next write continues from it) and not laid. A newer generation, or the same one by another writer (this game's write lost and
   another game's stored at that generation), is laid. A load, or an area left and entered again, lays every kept record. */
struct BgCarried
{
    unsigned int gen;
    int writer;   /* the record's writer slot (this game's slot for its own write) */
    int area;
    BgCarried() : gen(0u), writer(-1), area(-1) {}
};
/* a write, a confirmation or a lay of generation gen by writer: kept when not older than what is carried */
inline void BgCarriedNote(BgCarried* c, unsigned int gen, int writer, int area)
{
    if (gen >= c->gen) { c->gen = gen; c->writer = writer; }
    c->area = area;
}
const int kBgReturnSkipOwn = 0, kBgReturnLay = 1;
/* carried 0 = nothing carried for the record */
inline int BgReturnLayDecide(int stayedLoaded, const BgCarried* carried, unsigned int recGen, int recWriter)
{
    if (stayedLoaded == 0 || carried == 0) return kBgReturnLay;
    if (recGen < carried->gen || (recGen == carried->gen && recWriter == carried->writer)) return kBgReturnSkipOwn;
    return kBgReturnLay;
}
/* a refusal of this game's write because a record at or past its generation is stored (older / same generation with other bytes):
   that stored record is another game's, so this game's own generation drops below it. Any other reason changes nothing */
inline void BgCarriedAfterRefuse(BgCarried* c, int reason, unsigned int storedGen, int me)
{
    if (reason != coopbrec::kBrRefuseOlder && reason != coopbrec::kBrRefuseSameGen) return;
    if (c->writer == me && storedGen > 0u && c->gen >= storedGen) c->gen = storedGen - 1u;
}
/* A WRITE LOST WITH ITS LINK (lostwrite.h). K is a kept building record: r / have (the known copy), conf / confHave (the confirmed one),
   pending, sentStamp, sentLink, rewrites, rank, lost / lostRec, resent (the pending write is a lost one sent again). */
/* this game's write went out on `link`: it is the known copy until it is answered; it says what a lost one said, or something newer */
template <class K>
inline void BgNoteSent(K& k, const BldgRec& rec, long long stamp, long link)
{
    k.pending = 1; k.sentStamp = stamp; k.sentLink = link;
    if (k.lost != 0) { k.lost = 0; k.resent = 1; }
    k.r = rec; k.have = 1;
}
/* a pending write that says deleted is never kept as a lost one: its order ended with the link, its admin was told it did not work, and the
   world server takes its flag back. The confirmed copy is the known one again, with its rank. 1 = it was such a write */
template <class K>
inline int BgDeletionDropped(K& k)
{
    if (k.pending == 0 || BgRemovedFlag(k.r.flags) == 0) return 0;
    k.r = k.conf; k.have = k.confHave; k.pending = 0; k.sentStamp = 0; k.rewrites = 0; k.resent = 0;
    BgRankOnRefuse(&k.rank, 1, 1);
    return 1;
}
/* the write was unanswered when its link went: the confirmed copy is the known one again, with its rank. kBgSettleLost: the write is kept
   beside it as lost; kBgSettleDeletion: it said deleted and is dropped; kBgSettleNone: nothing was unanswered */
const int kBgSettleNone = 0, kBgSettleLost = 1, kBgSettleDeletion = 2;
template <class K>
inline int BgLostSettle(K& k, long link)
{
    if (k.sentLink != link && BgDeletionDropped(k) != 0) return kBgSettleDeletion;
    if (lostwrite::LostSettle(link, k.sentLink, &k.pending, &k.sentStamp, &k.r, &k.have, k.conf, k.confHave, &k.lost, &k.lostRec) == 0) return kBgSettleNone;
    k.rewrites = 0; k.resent = 0;
    BgRankOnRefuse(&k.rank, 1, 1);
    return kBgSettleLost;
}
/* a stored record that BgArrivalTakes takes is the known and the confirmed copy. What it says about a lost write: kBgLostStands (or none was
   lost), kBgLostStored (it is that write, or a later one of this game), kBgLostOther (another game's, or one that says deleted, whoever
   wrote it: the world's record wins) */
const int kBgLostStands = 0, kBgLostStored = 1, kBgLostOther = 2;
template <class K>
inline int BgNoteArrived(K& k, const BldgRec& r, int me)
{
    int said = kBgLostStands;
    if (k.lost != 0 && BgRemovedFlag(r.flags) != 0) { k.lost = 0; said = kBgLostOther; }
    if (k.lost != 0 && lostwrite::LostStands(k.lostRec, k.confHave, k.conf, r, me) == 0)
    {
        k.lost = 0;
        said = (r.writerSlot == me) ? kBgLostStored : kBgLostOther;
    }
    k.r = r; k.have = 1; k.pending = 0; k.rewrites = 0; k.resent = 0;
    k.conf = r; k.confHave = 1;
    return said;
}
/* What is done about a lost write once the area's records of the new link are in. hold: 1 this game holds the area, 0 another game, -1 nobody
   known. haveRec: the world has a record. deleted: that record says deleted - the lost write is given up, whoever holds the area. stayedLoaded, carried: the area stayed loaded since, and what the live building carries - the lost
   write itself while nothing was laid over it.
     kBgLostSendShown  sent again as the building stands: it shows the change
     kBgLostSendLay    the lost write itself sent again, then laid: the building shows something else (loaded again, or a record was laid)
     kBgLostLayWorld   given up: the world's record is laid
     kBgLostTakeBack   given up, and the world has no record: nobody confirmed the change, so the building goes back to whole (BgTakenBack)
     kBgLostDrop       given up, and the building does not show it: nothing to lay */
const int kBgLostNothing = 0, kBgLostSendShown = 1, kBgLostSendLay = 2, kBgLostLayWorld = 3, kBgLostTakeBack = 4, kBgLostDrop = 5;
inline int BgLostPlan(int lost, int hold, int haveRec, int stayedLoaded, const BgCarried* carried, unsigned int lostGen, int lostWriter, int deleted = 0)
{
    if (lost != 0 && haveRec != 0 && deleted != 0) return kBgLostLayWorld;
    const int step = lostwrite::LostStep(lost, 1, hold);
    const int shown = (stayedLoaded != 0 && carried != 0 && carried->gen == lostGen && carried->writer == lostWriter) ? 1 : 0;
    if (step == lostwrite::kLostSend) return shown != 0 ? kBgLostSendShown : kBgLostSendLay;
    if (step != lostwrite::kLostWorldWins) return kBgLostNothing;
    if (haveRec != 0) return kBgLostLayWorld;
    return shown != 0 ? kBgLostTakeBack : kBgLostDrop;
}
/* a town wall the world has no record of is whole: the record its lay takes a lost change back with (never sent) */
inline BldgRec BgTakenBack(const BldgRec& lostRec)
{
    BldgRec r = lostRec;
    r.flags = 0; r.generation = 0; r.ruined = 0; r.progress = r.needed;
    return r;
}
/* the area's mark: 1 = its records were laid on this load (the mark set at the load count markLoad, still the count now) */
inline int BgAreaStayed(int laidMark, unsigned int markLoad, unsigned int loadNow) { return (laidMark != 0 && markLoad == loadNow) ? 1 : 0; }
/* 1 = the area's mark and carried generations go: it left the active list, or it loaded again since its last lay */
inline int BgAreaMarkGone(int activeNow, int laidMark, unsigned int markLoad, unsigned int loadNow)
{
    return (laidMark != 0 && (activeNow == 0 || markLoad != loadNow)) ? 1 : 0;
}
/* the area's carried generations forgotten; returns how many */
inline int BgCarriedForgetArea(std::map<std::string, BgCarried>* m, int area)
{
    int n = 0;
    for (std::map<std::string, BgCarried>::iterator it = m->begin(); it != m->end(); )
    {
        if (it->second.area == area) { m->erase(it++); ++n; }
        else ++it;
    }
    return n;
}

}   /* namespace bldgrec */

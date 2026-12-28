#pragma once
/* src/common/groundrec.h - AN AREA'S GROUND ITEMS AS ONE WORLD-SERVER RECORD.
 *
 * One record per area square, id `ground.<sx>.<sy>` (sectors 0..63, plain decimal, no leading zero). Its bytes are the record's
 * payload (the `.platoon` file on the world server, message 28 RECORD on the wire) and are laid out as:
 *
 *   HEADER (kGrHeaderBytes, little-endian):
 *     u32 marker 'GRD1' | u32 format (kGrFormat) | u32 flags (kGrFlagSeed: built from the writer's own ground, not from a stored
 *     record; kGrFlagCapped, T-1587: rows were left out past the caps) | u32 generation | u32 writer slot | i32 sx | i32 sy | u32 rows | u32 cut (rows left out: over kGrMaxRows or
 *     kGrMaxBytes, or cut by the caller before encoding)
 *   ROWS (rows x):
 *     str name (the item's shared name, groundname.h: 1..kGroundKeyCap-1 bytes, no control byte) |
 *     str base sid | str company sid | str material sid | str colour sid   (the item fields a GROUND ADD carries; str = u32 len + bytes) |
 *     u32 quantity | f32 quality | f32 charges | i32 function | i32 level | u8 unique |
 *     f32 x | f32 y | f32 z | f32 rotation w | f32 rotation x | f32 rotation y | f32 rotation z |
 *     u8 marks (kGrHasOwner | kGrHasGear | kGrHasBag | kGrMade; any other bit refuses the record) |
 *     [OWN1 block, ownerwire.h - the stolen mark] [GEM1 block, gearwire.h - uniform and crafter]
 *     [u32 length + BAG1 block, bagwire.h - a backpack's contents with its OWNL / GEML / BAGN tails; never empty]
 *   FORMAT 4 (T-1533 D1, store protocol 192): every row's name is written as two columns - str name (its KEY PART only, no id tail) |
 *     u64 id (the item's own id, groundid.h; 0 = an item named before ids) - and so is every gone row's: str name | u64 id | u32 slot |
 *     u32 stamp. In memory a row's / gone row's `name` is the whole name, the id as its tail (groundkey.h GroundNameIdOf). Formats 3
 *     and 2 are still read (no id column: the name text as it was); the area's holder gives each id-less row an id once at its first
 *     apply and writes format 4 at its next generation (items.cpp GrcApply, groundid.h GidCarryOver).
 *   GONE BLOCK (format 3 and 4 - T-1429 s16, F1796 design b): u32 n (<= kGrMaxGone) | n x { str name (as a row's name) | u32 slot
 *     (the game that noted the item leaving the ground; kGrGoneSlotUnknown = not known) | u32 stamp (unix seconds of that note) }.
 *     A gone row says 'the item of this name or key left this area's ground in play' - a MAP item (one the engine placed, not made
 *     during play) is removed by a record apply only when a gone row names it; no row and no gone row means 'untouched', never 'gone'.
 *   FORMAT 5 (T-1587, store protocol 218): format 4 with a u32 flags word after every gone row's stamp (kGrGoneSpot: a shop spot held
 *     the item). Formats 4, 3 and 2 are still read (their gone rows carry flags 0). The gone block may hold up to kGrMaxGone rows and
 *     is budgeted before the rows (EncodeGroundRecord).
 *   Nothing may follow the last row (format 2) or the gone block (format 3). A format-2 record (before T-1429 s16) reads as one with
 *   no gone rows: its apply removes no map item.
 *
 * A record that is cut short, carries an unknown marker, format, flag or mark bit, names more rows than the cap, holds a row that is
 * not whole and in range, or has bytes after its last row DECODES TO REFUSED: the caller gets no header and no row - never part of
 * the list. The encoder leaves out (counts) a row it cannot write whole, and counts every row past the caps in the header's cut.
 *
 * THE WORLD SERVER'S RULE (GroundAcceptRule): a SEED is taken only when no record of that id exists and its sender holds the area;
 * any later write must come from the game that holds the area now, as an update (not a seed), with a generation higher than the
 * stored one - an equal generation is taken only as a harmless repeat of the very same bytes (kGrRepeat, nothing written), else refused
 * kGrRefuseSameGen (T-697 step 2 fold 1, M2: the box-record rule). A refused write is answered with message kMsgGroundRefuse {str id | u32 reason | u32 stored generation | u32 sent
 * generation}.
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "groundkey.h"   /* kGroundKeyCap: the room a shared name has */
#include "groundid.h"    /* T-1533 D1: a name's id (format 4's id column) */
#include "bagwire.h"     /* a backpack's rows (BAG1); it brings ownerwire.h (OWN1) and gearwire.h (GEM1) */

namespace coopgrec {

const unsigned int kProtocol = 232;            /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries ground records and GROUND_REFUSE (format-3 records: rows and gone rows, T-1429 s16) */







const unsigned int kMsgGroundRefuse = 71u;    /* world server -> the writer: its ground record was not taken, and why */

const unsigned int kGrMarker = 0x31445247u;   /* 'G','R','D','1' little-endian */
const unsigned int kMsgGroundGone = 114u;     /* T-1587 (protocol 218) GROUND_GONE, up only: a game noted a map or spot item leaving an area's
                                                 ground (its own pick or destroy) - {str id | str name | u32 slot | u32 stamp | u32 flags}
                                                 (EncodeGroundGone); the world server folds it into the stored record at once */
const unsigned int kGrFormat = 5u;            /* T-1587 (protocol 218): format 4 with a u32 flags word after every gone row's stamp (kGrGoneSpot); the only format written */
const unsigned int kGrFormatId = 4u;          /* T-1533 D1: format 3 with an id column after every row's and gone row's name: still read (gone flags 0) */
const unsigned int kGrFormatGone = 3u;        /* T-1429 s16 (F1796 design b): the rows, then the gone block, names as text: still read */
const unsigned int kGrFormatNoGone = 2u;      /* the rows alone (before T-1429 s16): still read, as a record with no gone rows; any other format is refused */
/* T-1587 (protocol 218): THE GONE LIST'S HARD BOUND. A map item's gone row never ages out and is never dropped to make room: it ends only
   when its item is seen on the ground again (an ADD here, or a row of the record names it). Its count per area is bounded by the map
   items the area's file placed (they never respawn; a spot item's row ends at its upload echo), so kGrMaxGone is a safety bound, 4x the
   row cap: a note past it is REFUSED and logged by whoever refuses it (groundsync.h kGsNoteFull, the world server's fold), never a
   silent drop. Its worst-case block (kGrGoneRowMaxBytes each) is under half the record's byte cap, and the encoder budgets the gone
   block before the rows, so a full list always fits beside the rows it leaves room for. */
const unsigned int kGrMaxGone = 4096u;
const unsigned int kGrGoneSlotUnknown = 0xFFFFFFFFu;   /* a gone row whose noting game's slot was not known */
const unsigned int kGrGoneSpot = 1u;          /* a gone row's flag (format 5): its item was held by a shop spot as it was picked up - the row keeps
                                                 the spot rule (groundsync.h GsSpotGoneEnds ends it at its upload echo; the world server does not keep it past a write) */
const unsigned int kGrGoneEnd = 2u;           /* GROUND_GONE only, never in a record: the row ENDS - the game that noted it in this life put the item
                                                 back on the ground itself (its own ADD: a drop-back, an undone pick, a partial pick's rest) */
const unsigned int kGrMaxRows = 1024u;        /* rows per area; the rest are counted in the header's cut */
const unsigned int kGrMaxBytes = 31u << 20;   /* per record, as a box record's (boxrec.h kBrMaxBytes): what still crosses the link whole as one
                                                 RECORD, so one pack with thousands of rows does not push an area's other rows out; rows
                                                 that would pass it are counted in the cut */
const unsigned int kGrHeaderBytes = 36u;
const unsigned int kGrRowCountAt = 28u;     /* the header's u32 rows (after marker, format, flags, generation, writer slot, sx, sy) */
const unsigned int kGrCutAt = 32u;          /* the header's u32 cut; the rows follow at kGrHeaderBytes */
const unsigned int kGrFlagSeed = 1u;
const unsigned int kGrFlagClosed = 4u;   /* T-1587 (F2577, protocol 216): set only by the world server on the record it stores, never by a
                                            game's write - this generation's made-in-play rows are not built (groundsync.h GsRecordClosed): every
                                            game that had the area open has closed it, the last one cut off (areaaway.h) and not back within
                                            the reconnect window, so they vanish as the plain game's close drops them (owner 977 b) */
const unsigned int kGrFlagCapped = 2u;   /* T-1587 (protocol 213): the writer's ground had more rows than the caps hold (kGrMaxRows /
                                            kGrMaxBytes) - written anyway with its made-in-play rows first (GrMadeFirst; the area file
                                            restores map items, only the record restores a made one) and the rest counted in the cut,
                                            so the record is not whole (an apply removes nothing) and an area over the cap is never
                                            left unwritten. A world server of 212 refuses the flag. */
const int kGrMaxSector = 63;
const unsigned char kGrHasOwner = 1, kGrHasGear = 2, kGrHasBag = 4;
const unsigned char kGrMade = 8;   /* the row's item was made during play (Item+0x1A0 == 0xB on the game where it is real): the game's own area
                                      close drops such an item from the ground, so an apply never builds it back when it is missing */
/* The made-during-play mark of an object on one game: would the game's own area close keep this item on the ground. The engine
   gives an item the map placed a persist link of its own and turns ANY item picked up into an inventory into one with none (0xB,
   kept after a drop and a save); the area close drops 0xB items from the ground. live: the object's own persist-link read (-1
   unreadable, 0 a link of its own, 1 none - 0xB); mapCopy: 1 = the object lies on the ground as the mod's copy of a map item no
   one picked up (the game's registry of map copies - every object the mod makes starts at 0xB, so its own read cannot tell);
   lost: 1 = that registry refused an entry since the world loaded, so an unlisted object may be one of the mod's. An object with
   a link of its own is the map's (the game writes it with its area); a listed map copy is the map's; an unlisted object with no
   link is made during play unless the registry overflowed; every doubt reads as the map's (the row is rebuilt when missing,
   never lost). 1 = made. */
inline int GrMadeRule(int live, int mapCopy, int lost)
{
    if (live != 1) return 0;
    if (mapCopy != 0 || lost != 0) return 0;
    return 1;
}
/* T-1587 review fold A: THE MARK OF AN OBJECT A GONE ROW NAMES - from the engine's own mark only (live: Item+0x1A0, the persist
   link's type; 0xB = none, set by the item maker for every new item and kept by the engine on any item picked up into an
   inventory, F2567). The registry of map copies is not read: an undone hand-over rebuilds a picked item with its ground mark, and a
   full or off-thread registry reads every unlisted object as the map's - either would make an item back on the ground read as the
   area file's copy, and the world server's take would take its row out. The area file's own copy of a map item carries a link of
   its own (live 0): the map's. live 1, and an unreadable mark (-1), read as made - never the map's for an item a gone row names. */
inline int GrMadeGoneNamed(int live) { return live == 0 ? 0 : 1; }
/* the mark a row or an apply's local item takes: goneNamed 1 (a gone row of the area names it) -> GrMadeGoneNamed, else GrMadeRule */
inline int GrMadeRowRule(int live, int mapCopy, int lost, int goneNamed) { return goneNamed != 0 ? GrMadeGoneNamed(live) : GrMadeRule(live, mapCopy, lost); }
/* The mark of an object the mod makes or moves: one that goes INTO an inventory is made during play whatever its source (the
   engine makes any item picked up 0xB); one that stays on, or goes back onto, the ground as the rest of a stack that never
   entered an inventory keeps the source's mark (the engine keeps the map's own link on the rest of a partial pickup). 1 = made. */
inline int GrMadeOfPlaced(int intoInventory, int srcMade)
{
    if (intoInventory != 0) return 1;
    return (srcMade != 0) ? 1 : 0;
}
/* After a pickup of the object at one address: 1 = its map-copy entry stays. whole: 1 = the whole stack was taken (the object went
   into an inventory, or was merged into a stack there and freed); onGround: that address read now (1 on the ground, 0 not, -1
   unreadable). A whole stack taken is made during play, as the engine makes it - the entry goes; a partial pickup leaves the
   rest, the same object, on the ground with its mark - the entry stays; an address read on the ground again (dropped back
   before this ran, or another object there now) keeps its entry (a doubt reads as the map's). */
inline int GrPickKeepsMapCopy(int whole, int onGround)
{
    if (whole == 0) return 1;
    return (onGround == 1) ? 1 : 0;
}
/* What becomes of an object the mod asked the engine to destroy (GameWorld::destroy 0x798F50). returned: destroy's answer (1 or
   0); inInv: the object's isInInventory byte (Item+0xD8) read right after a 0 answer (1 set, 0 clear); faulted: 1 = the call or
   that read faulted, or there was no world to ask. destroy answers 0 for no object, for an item whose isInInventory is set (a
   refusal: nothing done, the byte still set), and - while the engine's AI worker runs - after filing the object on its own list
   to destroy on a later frame without reading the byte. So a 0 with the byte clear is a queued object, going as a 1 goes; a 0
   with the byte set, or any doubt, is an object still alive. */
const int kGrDestroyKept = 0, kGrDestroyGone = 1, kGrDestroyQueued = 2;
inline int GrDestroyAnswer(int returned, int inInv, int faulted)
{
    if (faulted != 0) return kGrDestroyKept;
    if (returned == 1) return kGrDestroyGone;
    return (inInv == 0) ? kGrDestroyQueued : kGrDestroyKept;
}
const float kGrMaxCoord = 1.0e7f;             /* a world coordinate past this is a bad read (poskey.h's test) */

/* decode results: anything but kGrOk is a refused record */
const int kGrOk = 0, kGrShort = 1, kGrBadMarker = 2, kGrBadFormat = 3, kGrBadHeader = 4, kGrOverCap = 5, kGrBadRow = 6,
          kGrTrailing = 7, kGrTooBig = 8;

/* the world server's answers */
const int kGrAccept = 0, kGrRefuseBadId = 1, kGrRefuseUnreadable = 2, kGrRefuseWrongArea = 3, kGrRefuseWriter = 4,
          kGrRefuseSeedExists = 5, kGrRefuseNoRecord = 6, kGrRefuseNotHolder = 7, kGrRefuseOlder = 8, kGrRefusePosition = 9,
          kGrRefuseSameGen = 10,   /* T-697 step 2 fold 1 (M2): the stored generation again with other bytes (two holders around a holder change) */
          kGrRepeat = 11,          /* not a refusal: the very same bytes again at the stored generation - nothing is written (boxrec.h kBrRepeat) */
          kGrRefuseClosedFlag = 12;   /* T-1587 (F2577): a game's write carrying kGrFlagClosed - only the world server sets it */

struct GroundHeader
{
    unsigned int format, flags, generation, writerSlot;
    int sx, sy;
    unsigned int rows, cut;
    GroundHeader() : format(kGrFormat), flags(0), generation(0), writerSlot(0), sx(0), sy(0), rows(0), cut(0) {}
};

struct GroundRow
{
    std::string name;                                       /* the shared name (groundname.h) */
    std::string baseSid, companySid, materialSid, colorSid; /* the item type and the fields a GROUND ADD carries with it */
    unsigned int qty;
    float quality, charges;
    int functionKind, level;
    unsigned char unique;
    unsigned char made;                                     /* 1 = made during play (the kGrMade mark) */
    float pos[3];                                           /* exact world position x, y, z */
    float rot[4];                                           /* rotation w, x, y, z */
    coopmark::OwnerId owner;                                /* the stolen mark; kind 0 = none */
    gearwire::GearMarks gear;                               /* uniform and crafter; empty = none */
    std::vector<coopbag::BagRow> bag;                       /* a backpack's contents; empty = not a pack, or an empty one */
    GroundRow() : qty(1), quality(0.0f), charges(0.0f), functionKind(0), level(0), unique(0), made(0)
    { pos[0] = pos[1] = pos[2] = 0.0f; rot[0] = 1.0f; rot[1] = rot[2] = rot[3] = 0.0f; }
};

/* T-1429 s16 (F1796 design b): one gone row - an item of this name (or key) left the area's ground in play */
struct GroundGone
{
    std::string name;      /* the item's shared name, or its key when it carried none (GrNameOk) */
    unsigned int slot;     /* the game that noted it leaving (kGrGoneSlotUnknown = not known) */
    unsigned int stamp;    /* unix seconds of that note */
    unsigned int flags;    /* T-1587 (format 5): kGrGoneSpot; any other bit refuses the record */
    GroundGone() : slot(kGrGoneSlotUnknown), stamp(0), flags(0) {}
};
/* the most bytes one format-5 gone row takes: str name (u32 + the key part) | u64 id | u32 slot | u32 stamp | u32 flags */
const unsigned int kGrGoneRowMaxBytes = 4u + (unsigned int)coopground::kGroundKeyCap + 8u + 12u;
typedef char GrGoneBlockFits[(4u + kGrMaxGone * kGrGoneRowMaxBytes <= kGrMaxBytes / 2u) ? 1 : -1];   /* a compile error here = a full gone block could crowd out the rows */

struct GrEncodeStats
{
    unsigned int written, cut, invalid, gearDropped;
    unsigned int goneWritten, goneCut;   /* T-1429 s16: gone rows written / left out (over kGrMaxGone or the byte cap, or an invalid name) */
    GrEncodeStats() : written(0), cut(0), invalid(0), gearDropped(0), goneWritten(0), goneCut(0) {}
};

/* ---- the record id ---- */
/* any spelling of the prefix counts (file names ignore case, so "Ground.3.4" would land on ground.3.4's files); only the
   lower-case spelling GroundRecId makes parses, so another spelling meets the ground rules and is refused by them */
inline bool IsGroundRecId(const std::string& id)
{
    static const char kPrefix[] = "ground.";
    if (id.size() < 7) return false;
    for (size_t i = 0; i < 7; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
/* "" when a sector is out of range */
inline std::string GroundRecId(int sx, int sy)
{
    if (sx < 0 || sx > kGrMaxSector || sy < 0 || sy > kGrMaxSector) return std::string();
    char b[32];
    std::sprintf(b, "ground.%d.%d", sx, sy);
    return std::string(b);
}
inline int GrParseSector(const std::string& s, size_t* at, char stop, int* out)
{
    size_t i = *at;
    int v = 0, digits = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9')
    {
        if (digits > 0 && v == 0) return 0;   /* a leading zero: not the one spelling GroundRecId makes */
        v = v * 10 + (s[i] - '0');
        ++digits; ++i;
        if (v > kGrMaxSector) return 0;
    }
    if (digits == 0) return 0;
    if (stop != 0) { if (i >= s.size() || s[i] != stop) return 0; ++i; }
    else if (i != s.size()) return 0;
    *at = i;
    *out = v;
    return 1;
}
/* 1 = the id is exactly what GroundRecId makes for (*sx, *sy); 0 = not a ground record id (outputs untouched) */
inline int GroundRecIdParse(const std::string& id, int* sx, int* sy)
{
    if (id.compare(0, 7, "ground.") != 0) return 0;
    size_t at = 7;
    int a = 0, b = 0;
    if (GrParseSector(id, &at, '.', &a) == 0 || GrParseSector(id, &at, 0, &b) == 0) return 0;
    if (sx) *sx = a;
    if (sy) *sy = b;
    return 1;
}

/* ---- validity ---- */
inline bool GrFloatOk(float f) { return coopbag::BagFloatOk(f); }
inline bool GrCoordOk(float f) { return GrFloatOk(f) && f > -kGrMaxCoord && f < kGrMaxCoord; }

/* T-1429 (F2336): a ground item's turn - the row's rot (Ogre quaternion w, x, y, z), filled by the writer from the item's own
   rotation (RootObject +0xB0) and handed to Item::activate when a row is laid. A turn is usable when its four numbers are numbers
   and it is a unit quaternion (squared length within kGrTurnSlack of 1); anything else - a read fault, an all-zero turn, a record
   written before the turn was filled (it carries the identity) - is the identity, so such a row is laid unturned, as before. */
const double kGrTurnSlack = 0.02;
inline int GrTurnUsable(const float* q)
{
    if (q == 0) return 0;
    double n = 0.0;
    for (int i = 0; i < 4; ++i) { if (!GrFloatOk(q[i])) return 0; n += (double)q[i] * (double)q[i]; }
    return (n > 1.0 - kGrTurnSlack && n < 1.0 + kGrTurnSlack) ? 1 : 0;
}
/* the turn to write or to lay: q when have != 0 and q is usable, else the identity */
inline void GrTurnPick(int have, const float* q, float* out)
{
    const int ok = (have != 0 && GrTurnUsable(q) != 0) ? 1 : 0;
    for (int i = 0; i < 4; ++i) out[i] = ok != 0 ? q[i] : (i == 0 ? 1.0f : 0.0f);
}
/* 1 = q turns the item (not the identity, q or -q, within 0.001 on each number) - for the log line only */
inline int GrTurnTurned(const float* q)
{
    int same = 1, flip = 1;
    for (int i = 0; i < 4; ++i)
    {
        const float id = (i == 0) ? 1.0f : 0.0f;
        const float a = q[i] - id, b = q[i] + id;
        if (!(a <= 0.001f && a >= -0.001f)) same = 0;
        if (!(b <= 0.001f && b >= -0.001f)) flip = 0;
    }
    return (same != 0 || flip != 0) ? 0 : 1;
}
inline bool GrNameOk(const std::string& s)
{
    if (s.empty() || s.size() >= (size_t)coopground::kGroundKeyCap) return false;
    for (size_t i = 0; i < s.size(); ++i)
    {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7F) return false;
    }
    return true;
}
/* the one row rule both ends apply (the gear marks as they travel: empty, or GearValid) */
inline bool GroundRowValid(const GroundRow& r)
{
    if (!GrNameOk(r.name)) return false;
    if (r.baseSid.empty() || r.baseSid.size() > coopbag::kBagMaxSid) return false;
    if (r.companySid.size() > coopbag::kBagMaxSid || r.materialSid.size() > coopbag::kBagMaxSid || r.colorSid.size() > coopbag::kBagMaxSid) return false;
    if (r.qty < 1 || r.qty > coopbag::kBagMaxQty) return false;
    if (!GrFloatOk(r.quality) || !GrFloatOk(r.charges)) return false;
    for (int i = 0; i < 3; ++i) if (!GrCoordOk(r.pos[i])) return false;
    for (int i = 0; i < 4; ++i) if (!GrFloatOk(r.rot[i])) return false;
    if (!coopmark::OwnerValid(r.owner)) return false;
    if (!gearwire::GearEmpty(r.gear) && !gearwire::GearValid(r.gear)) return false;
    if (r.bag.size() > coopbag::kBagMaxRows) return false;
    for (size_t i = 0; i < r.bag.size(); ++i) if (!coopbag::BagRowValid(r.bag[i])) return false;
    return coopbag::BagNestValid(r.bag);
}
inline bool GroundHeaderValid(const GroundHeader& h)
{
    return (h.format == kGrFormat || h.format == kGrFormatId || h.format == kGrFormatGone || h.format == kGrFormatNoGone) && (h.flags & ~(kGrFlagSeed | kGrFlagCapped | kGrFlagClosed)) == 0 && h.sx >= 0 && h.sx <= kGrMaxSector && h.sy >= 0 && h.sy <= kGrMaxSector
        && h.rows <= kGrMaxRows;
}

/* T-1587 (F2577): the world server's closed mark put on stored record bytes in place - the flags word (bytes 8..11), nothing else
   changes (the generation stays: the mark belongs to it). 1 = set; 0 = the bytes are no ground record header. */
inline int GrMarkClosed(std::vector<char>* b)
{
    if (b == 0 || b->size() < 12) return 0;
    unsigned int marker = 0, format = 0, flags = 0;
    std::memcpy(&marker, &(*b)[0], 4); std::memcpy(&format, &(*b)[4], 4); std::memcpy(&flags, &(*b)[8], 4);
    if (marker != kGrMarker || (format != kGrFormat && format != kGrFormatId && format != kGrFormatGone && format != kGrFormatNoGone)) return 0;
    flags |= kGrFlagClosed;
    std::memcpy(&(*b)[8], &flags, 4);
    return 1;
}

/* ---- bytes ---- */
inline void GrPutU32(std::vector<char>* b, unsigned int v) { const size_t at = b->size(); b->resize(at + 4); std::memcpy(&(*b)[at], &v, 4); }
inline void GrPutF32(std::vector<char>* b, float v) { const size_t at = b->size(); b->resize(at + 4); std::memcpy(&(*b)[at], &v, 4); }
inline void GrPutStr(std::vector<char>* b, const std::string& s) { GrPutU32(b, (unsigned int)s.size()); b->insert(b->end(), s.begin(), s.end()); }
inline void GrSetU32(std::vector<char>* b, size_t at, unsigned int v) { std::memcpy(&(*b)[at], &v, 4); }
/* T-1533 D1 (format 4): a name as its key part and its id column */
inline void GrPutNameId(std::vector<char>* b, const std::string& name)
{
    GrPutStr(b, coopgid::NameBase(name));
    const unsigned long long id = coopgid::NameId(name);
    const size_t at = b->size(); b->resize(at + 8); std::memcpy(&(*b)[at], &id, 8);
}
/* Every test is `size - off < n` with off already <= size. */
inline bool GrGet4(const char* p, size_t size, size_t* off, void* v)
{
    if (*off > size || size - *off < 4) return false;
    std::memcpy(v, p + *off, 4);
    *off += 4;
    return true;
}
inline bool GrGetStr(const char* p, size_t size, size_t* off, unsigned int cap, std::string* s)
{
    unsigned int len = 0;
    if (!GrGet4(p, size, off, &len)) return false;
    if (len > cap || size - *off < (size_t)len) return false;
    s->assign(p + *off, len);
    *off += len;
    return true;
}

/* One row appended whole; false = nothing appended (the row breaks GroundRowValid after its gear is cleaned, or its bag cannot be
   written). *gearDropped: the gear fields emptied by cleaning (gearwire.h GearClean). */
inline bool GrPutRow(std::vector<char>* out, const GroundRow& in, unsigned int* gearDropped)
{
    GroundRow r = in;
    const unsigned int dropped = gearwire::GearClean(in.gear, &r.gear);
    if (gearDropped) *gearDropped = dropped;
    if (!GroundRowValid(r)) return false;
    std::vector<char> b;
    GrPutNameId(&b, r.name);   /* T-1533 D1: format 4's key part and id column */
    GrPutStr(&b, r.baseSid); GrPutStr(&b, r.companySid); GrPutStr(&b, r.materialSid); GrPutStr(&b, r.colorSid);
    GrPutU32(&b, r.qty);
    GrPutF32(&b, r.quality); GrPutF32(&b, r.charges);
    GrPutU32(&b, (unsigned int)r.functionKind); GrPutU32(&b, (unsigned int)r.level);
    b.push_back((char)(r.unique ? 1 : 0));
    for (int i = 0; i < 3; ++i) GrPutF32(&b, r.pos[i]);
    for (int i = 0; i < 4; ++i) GrPutF32(&b, r.rot[i]);
    unsigned char marks = 0;
    if (r.owner.kind != coopmark::kOwnNone) marks |= kGrHasOwner;
    if (!gearwire::GearEmpty(r.gear)) marks |= kGrHasGear;
    if (!r.bag.empty()) marks |= kGrHasBag;
    if (r.made != 0) marks |= kGrMade;
    b.push_back((char)marks);
    if ((marks & kGrHasOwner) != 0 && !coopmark::EncodeOwner(&b, r.owner)) return false;
    if ((marks & kGrHasGear) != 0 && gearwire::EncodeGear(&b, r.gear, 0) != 1) return false;
    if ((marks & kGrHasBag) != 0)
    {
        std::vector<char> bag;
        if (!coopbag::EncodeBagRows(&bag, r.bag)) return false;
        GrPutU32(&b, (unsigned int)bag.size());
        b.insert(b.end(), bag.begin(), bag.end());
    }
    out->insert(out->end(), b.begin(), b.end());
    return true;
}

/* The record for header `h` (its flags, generation, writer slot and sector; h.cut = rows the caller already left out), `rows` and
   `gone` (T-1429 s16), into *out (replaced), always format 5. T-1587: THE GONE BLOCK IS BUDGETED FIRST - its rows (up to kGrMaxGone,
   each with a name GrNameOk takes; the rest counted in st->goneCut, which a caller that bounds its list at kGrMaxGone never sees for
   the bound) are laid out before any row, and the rows then fill what the byte cap leaves (GrGoneBlockFits keeps that at least half
   of it). A row that cannot be written whole is left out and counted in st->invalid; rows past kGrMaxRows or that room are counted in
   the header's cut. false = nothing written (*out emptied): the header is out of range. */
inline bool EncodeGroundRecord(std::vector<char>* out, const GroundHeader& h, const std::vector<GroundRow>& rows, const std::vector<GroundGone>& gone,
                               GrEncodeStats* st)
{
    GrEncodeStats s;
    if (out == 0) return false;
    out->clear();
    GroundHeader hh = h;
    hh.format = kGrFormat; hh.rows = 0;
    if (!GroundHeaderValid(hh)) { if (st) *st = s; return false; }
    std::vector<char> goneBlock;   /* T-1587: the gone block, laid out first */
    GrPutU32(&goneBlock, 0u);
    for (size_t i = 0; i < gone.size(); ++i)
    {
        if (s.goneWritten >= kGrMaxGone || !GrNameOk(gone[i].name)) { ++s.goneCut; continue; }
        GrPutNameId(&goneBlock, gone[i].name);   /* T-1533 D1: an old gone row (id 0) keeps its text form */
        GrPutU32(&goneBlock, gone[i].slot);
        GrPutU32(&goneBlock, gone[i].stamp);
        GrPutU32(&goneBlock, gone[i].flags & kGrGoneSpot);
        ++s.goneWritten;
    }
    GrSetU32(&goneBlock, 0, s.goneWritten);
    GrPutU32(out, kGrMarker);
    GrPutU32(out, hh.format);
    GrPutU32(out, hh.flags);
    GrPutU32(out, hh.generation);
    GrPutU32(out, hh.writerSlot);
    GrPutU32(out, (unsigned int)hh.sx);
    GrPutU32(out, (unsigned int)hh.sy);
    GrPutU32(out, 0u);
    GrPutU32(out, 0u);
    unsigned int cut = h.cut;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (s.written >= kGrMaxRows) { ++cut; ++s.cut; continue; }
        std::vector<char> one;
        unsigned int gd = 0;
        if (!GrPutRow(&one, rows[i], &gd)) { ++s.invalid; continue; }
        s.gearDropped += gd;
        if (out->size() + one.size() + goneBlock.size() > (size_t)kGrMaxBytes) { ++cut; ++s.cut; continue; }
        out->insert(out->end(), one.begin(), one.end());
        ++s.written;
    }
    GrSetU32(out, kGrRowCountAt, s.written);
    GrSetU32(out, kGrCutAt, cut);
    out->insert(out->end(), goneBlock.begin(), goneBlock.end());
    if (st) *st = s;
    return true;
}
inline bool EncodeGroundRecord(std::vector<char>* out, const GroundHeader& h, const std::vector<GroundRow>& rows, GrEncodeStats* st)
{
    return EncodeGroundRecord(out, h, rows, std::vector<GroundGone>(), st);
}

/* T-1587: THE ORDER OF A CAPPED WRITE - the made-in-play rows first, then the map rows, each in their own order (stable). The encoder
   keeps the first kGrMaxRows that fit, so the rows only the record can restore (made rows) are the ones kept. Returns the made rows.
   GrCapFlags: the header flags for a write whose encode cut `cut` rows past the caps - kGrFlagCapped set when any was cut, else clear. */
inline unsigned int GrMadeFirst(const std::vector<GroundRow>& in, std::vector<GroundRow>* out)
{
    out->clear();
    unsigned int made = 0;
    for (size_t i = 0; i < in.size(); ++i) if (in[i].made != 0) { out->push_back(in[i]); ++made; }
    for (size_t i = 0; i < in.size(); ++i) if (in[i].made == 0) out->push_back(in[i]);
    return made;
}
inline unsigned int GrCapFlags(unsigned int flags, unsigned int cut) { return cut != 0 ? (flags | kGrFlagCapped) : (flags & ~kGrFlagCapped); }

/* The header alone (the first kGrHeaderBytes bytes) - what the world server reads back from a stored record's file. */
inline int DecodeGroundHeader(const char* p, size_t size, GroundHeader* out)
{
    if (p == 0 || size < (size_t)kGrHeaderBytes) return kGrShort;
    size_t off = 0;
    unsigned int marker = 0;
    GroundHeader h;
    GrGet4(p, size, &off, &marker);
    if (marker != kGrMarker) return kGrBadMarker;
    GrGet4(p, size, &off, &h.format);
    if (h.format != kGrFormat && h.format != kGrFormatId && h.format != kGrFormatGone && h.format != kGrFormatNoGone) return kGrBadFormat;   /* T-1429 s16: format 2 still reads (no gone rows); T-1533 D1: format 3 still reads (no id column); T-1587: format 4 still reads (no gone flags) */
    GrGet4(p, size, &off, &h.flags);
    GrGet4(p, size, &off, &h.generation);
    GrGet4(p, size, &off, &h.writerSlot);
    GrGet4(p, size, &off, &h.sx);
    GrGet4(p, size, &off, &h.sy);
    GrGet4(p, size, &off, &h.rows);
    GrGet4(p, size, &off, &h.cut);
    if (h.rows > kGrMaxRows) return kGrOverCap;
    if (!GroundHeaderValid(h)) return kGrBadHeader;
    if (out) *out = h;
    return kGrOk;
}

/* T-1533 D1: a name at *off - formats 5 and 4: the key part and its u64 id column (a key part that itself carries a tail, or a name that does
   not fit with its id, is refused); formats 3 and 2: the text as it is */
inline bool GrGetName(const char* p, size_t size, size_t* off, unsigned int format, std::string* name)
{
    if (!GrGetStr(p, size, off, (unsigned int)coopground::kGroundKeyCap - 1u, name)) return false;
    if (format != kGrFormat && format != kGrFormatId) return true;
    unsigned long long id = 0;
    if (*off > size || size - *off < 8) return false;
    std::memcpy(&id, p + *off, 8); *off += 8;
    if (coopgid::NameId(*name) != 0) return false;
    if (id == 0) return true;
    const std::string whole = coopgid::NameWithId(*name, id);
    if (whole.empty()) return false;
    *name = whole;
    return true;
}
/* One row at *off; false = refused (cut, an unknown mark bit, a block that is not whole, a row out of range). */
inline bool GrGetRow(const char* p, size_t size, size_t* off, GroundRow* out, unsigned int format = kGrFormat)
{
    GroundRow r;
    size_t o = *off;
    const unsigned int sidCap = coopbag::kBagMaxSid;
    if (!GrGetName(p, size, &o, format, &r.name)) return false;
    if (!GrGetStr(p, size, &o, sidCap, &r.baseSid) || !GrGetStr(p, size, &o, sidCap, &r.companySid)
        || !GrGetStr(p, size, &o, sidCap, &r.materialSid) || !GrGetStr(p, size, &o, sidCap, &r.colorSid)) return false;
    if (!GrGet4(p, size, &o, &r.qty) || !GrGet4(p, size, &o, &r.quality) || !GrGet4(p, size, &o, &r.charges)
        || !GrGet4(p, size, &o, &r.functionKind) || !GrGet4(p, size, &o, &r.level)) return false;
    if (o >= size) return false;
    r.unique = (unsigned char)(p[o] ? 1 : 0);
    o += 1;
    for (int i = 0; i < 3; ++i) if (!GrGet4(p, size, &o, &r.pos[i])) return false;
    for (int i = 0; i < 4; ++i) if (!GrGet4(p, size, &o, &r.rot[i])) return false;
    if (o >= size) return false;
    const unsigned char marks = (unsigned char)p[o];
    o += 1;
    if ((marks & ~(kGrHasOwner | kGrHasGear | kGrHasBag | kGrMade)) != 0) return false;
    r.made = (unsigned char)((marks & kGrMade) != 0 ? 1 : 0);
    if ((marks & kGrHasOwner) != 0)
    {
        size_t e = 0;
        if (coopmark::DecodeOwner(p, size, o, &r.owner, &e) != coopmark::kOwnOk) return false;
        o = e;
    }
    if ((marks & kGrHasGear) != 0)
    {
        size_t e = 0;
        if (gearwire::DecodeGear(p, size, o, &r.gear, &e) != gearwire::kGearOk) return false;
        o = e;
    }
    if ((marks & kGrHasBag) != 0)
    {
        unsigned int len = 0;
        if (!GrGet4(p, size, &o, &len) || len == 0 || size - o < (size_t)len) return false;
        size_t e = 0;
        if (coopbag::DecodeBagRows(p + o, (size_t)len, 0, &r.bag, &e) != coopbag::kBagOk || e != (size_t)len || r.bag.empty()) return false;
        o += (size_t)len;
    }
    if (!GroundRowValid(r)) return false;
    *off = o;
    *out = r;
    return true;
}

/* The whole record. kGrOk: *hOut, *rowsOut and *goneOut (T-1429 s16: empty for a format-2 record) hold it; anything else: refused,
   and no output is touched. A gone row must be whole, with a name GrNameOk takes; more than kGrMaxGone is refused. */
inline int DecodeGroundRecord(const char* p, size_t size, GroundHeader* hOut, std::vector<GroundRow>* rowsOut, std::vector<GroundGone>* goneOut)
{
    if (p == 0) return kGrShort;
    if (size > (size_t)kGrMaxBytes) return kGrTooBig;
    GroundHeader h;
    const int hr = DecodeGroundHeader(p, size, &h);
    if (hr != kGrOk) return hr;
    size_t off = kGrHeaderBytes;
    std::vector<GroundRow> rows;
    for (unsigned int i = 0; i < h.rows; ++i)
    {
        GroundRow r;
        if (!GrGetRow(p, size, &off, &r, h.format)) return kGrBadRow;   /* cut inside a row, or a row out of range */
        rows.push_back(r);
    }
    std::vector<GroundGone> gone;
    if (h.format == kGrFormat || h.format == kGrFormatId || h.format == kGrFormatGone)
    {   /* T-1429 s16: the gone block */
        unsigned int n = 0;
        if (!GrGet4(p, size, &off, &n)) return kGrShort;
        if (n > kGrMaxGone) return kGrOverCap;
        for (unsigned int i = 0; i < n; ++i)
        {
            GroundGone g;
            if (!GrGetName(p, size, &off, h.format, &g.name) || !GrNameOk(g.name)
                || !GrGet4(p, size, &off, &g.slot) || !GrGet4(p, size, &off, &g.stamp)) return kGrBadRow;
            if (h.format == kGrFormat && (!GrGet4(p, size, &off, &g.flags) || (g.flags & ~kGrGoneSpot) != 0)) return kGrBadRow;   /* T-1587: format 5's flags word */
            gone.push_back(g);
        }
    }
    if (off != size) return kGrTrailing;
    if (hOut) *hOut = h;
    if (rowsOut) rowsOut->swap(rows);
    if (goneOut) goneOut->swap(gone);
    return kGrOk;
}
inline int DecodeGroundRecord(const char* p, size_t size, GroundHeader* hOut, std::vector<GroundRow>* rowsOut)
{
    return DecodeGroundRecord(p, size, hOut, rowsOut, 0);
}
inline const char* GroundDecodeWhy(int why)
{
    return why == kGrOk ? "ok" : why == kGrShort ? "cut short" : why == kGrBadMarker ? "not a ground record (wrong marker)"
         : why == kGrBadFormat ? "an unknown format" : why == kGrBadHeader ? "a header out of range" : why == kGrOverCap ? "more rows than the cap"
         : why == kGrBadRow ? "a row that is not whole or out of range" : why == kGrTrailing ? "bytes after the last row"
         : why == kGrTooBig ? "larger than the byte cap" : "malformed";
}

/* ---- the world server's rule ---- */
/* exists: a record of this id is stored; storedGen: its generation; seed: the write is a seed (kGrFlagSeed); gen: the write's
   generation; senderSlot / holderSlot: the writing game's slot and the slot the area map names as the area's holder (-1 = none);
   sameBytes: 1 when the write's bytes are exactly the stored record's (the server compares them only at the stored generation). */
inline int GroundAcceptRule(int exists, unsigned int storedGen, int seed, unsigned int gen, int senderSlot, int holderSlot, int sameBytes)
{
    const int holds = (senderSlot >= 0 && holderSlot >= 0 && senderSlot == holderSlot) ? 1 : 0;
    if (exists == 0)
    {
        if (seed == 0) return kGrRefuseNoRecord;
        return holds != 0 ? kGrAccept : kGrRefuseNotHolder;
    }
    if (seed != 0) return kGrRefuseSeedExists;
    if (holds == 0) return kGrRefuseNotHolder;
    if (gen < storedGen) return kGrRefuseOlder;
    if (gen == storedGen) return sameBytes != 0 ? kGrRepeat : kGrRefuseSameGen;
    return kGrAccept;
}
/* A whole write judged: the id must parse, the bytes decode, the header's sector match the id and its writer slot be the sender's,
   then GroundAcceptRule. *hOut (may be 0): the decoded header (left default when the bytes do not decode). */
inline int GroundJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int holderSlot, int exists, unsigned int storedGen,
                            int sameBytes, GroundHeader* hOut)
{
    int sx = 0, sy = 0;
    if (GroundRecIdParse(id, &sx, &sy) == 0) return kGrRefuseBadId;
    GroundHeader h;
    if (DecodeGroundRecord(p, size, &h, 0) != kGrOk) return kGrRefuseUnreadable;
    if (hOut) *hOut = h;
    if (h.sx != sx || h.sy != sy) return kGrRefuseWrongArea;
    if (senderSlot < 0 || h.writerSlot != (unsigned int)senderSlot) return kGrRefuseWriter;
    if ((h.flags & kGrFlagClosed) != 0) return kGrRefuseClosedFlag;   /* T-1587 (F2577): the closed mark is the world server's own, never a game's */
    return GroundAcceptRule(exists, storedGen, (h.flags & kGrFlagSeed) != 0 ? 1 : 0, h.generation, senderSlot, holderSlot, sameBytes);
}
inline const char* GroundRefuseWhy(int why)
{
    return why == kGrAccept ? "taken"
         : why == kGrRefuseBadId ? "the id is not ground.<sx>.<sy>"
         : why == kGrRefuseUnreadable ? "the record's bytes are not a whole ground record"
         : why == kGrRefuseWrongArea ? "the record names another area than its id"
         : why == kGrRefuseWriter ? "the record's writer slot is not the sending game's"
         : why == kGrRefuseSeedExists ? "a seed, and the area already has a record (the first writer won)"
         : why == kGrRefuseNoRecord ? "an update, and the area has no record to update (send a seed)"
         : why == kGrRefuseNotHolder ? "the sending game does not hold the area"
         : why == kGrRefuseOlder ? "its generation is lower than the stored record's"
         : why == kGrRefuseSameGen ? "its generation equals the stored record's and its bytes differ"
         : why == kGrRepeat ? "the very same bytes again (taken, nothing written)"
         : why == kGrRefusePosition ? "a position-only update - a ground record is always written whole"
         : why == kGrRefuseClosedFlag ? "it carries the closed mark (header flag 4), which only the world server sets"
         : "refused";
}

/* ---- GROUND_REFUSE (kMsgGroundRefuse): {str id | u32 reason | u32 stored generation | u32 sent generation} ---- */
inline std::vector<char> EncodeGroundRefuse(const std::string& id, int reason, unsigned int storedGen, unsigned int sentGen)
{
    std::vector<char> b;
    GrPutStr(&b, id);
    GrPutU32(&b, (unsigned int)reason);
    GrPutU32(&b, storedGen);
    GrPutU32(&b, sentGen);
    return b;
}
/* 1 = read whole (nothing after it); 0 = refused, outputs untouched */
inline int DecodeGroundRefuse(const std::vector<char>& b, std::string* id, int* reason, unsigned int* storedGen, unsigned int* sentGen)
{
    if (b.empty()) return 0;
    const char* p = &b[0];
    size_t off = 0;
    std::string s;
    unsigned int r = 0, sg = 0, ng = 0;
    if (!GrGetStr(p, b.size(), &off, (unsigned int)coopground::kGroundKeyCap, &s)) return 0;
    if (!GrGet4(p, b.size(), &off, &r) || !GrGet4(p, b.size(), &off, &sg) || !GrGet4(p, b.size(), &off, &ng) || off != b.size()) return 0;
    if (id) *id = s;
    if (reason) *reason = (int)r;
    if (storedGen) *storedGen = sg;
    if (sentGen) *sentGen = ng;
    return 1;
}

/* ---- T-1587 (protocol 218) GROUND_GONE (kMsgGroundGone), up: {str id | str name | u32 slot | u32 stamp | u32 flags} - one gone row a
   game noted for area `id` (its own pick or destroy of a map or spot item), sent at once; with flag kGrGoneEnd, the end of a row that
   game noted in this life (its own ADD put the item back). The name travels whole (its id as its text
   tail). DecodeGroundGone: 1 = read whole, a ground record id, a name GrNameOk takes and only known flag bits. ---- */
inline std::vector<char> EncodeGroundGone(const std::string& id, const GroundGone& g)
{
    std::vector<char> b;
    GrPutStr(&b, id);
    GrPutStr(&b, g.name);
    GrPutU32(&b, g.slot);
    GrPutU32(&b, g.stamp);
    GrPutU32(&b, g.flags);
    return b;
}
inline int DecodeGroundGone(const std::vector<char>& b, std::string* id, GroundGone* g)
{
    if (b.empty()) return 0;
    const char* p = &b[0];
    size_t off = 0;
    std::string s;
    GroundGone r;
    if (!GrGetStr(p, b.size(), &off, (unsigned int)coopground::kGroundKeyCap, &s) || !IsGroundRecId(s)) return 0;
    if (!GrGetStr(p, b.size(), &off, (unsigned int)coopground::kGroundKeyCap - 1u, &r.name) || !GrNameOk(r.name)) return 0;
    if (!GrGet4(p, b.size(), &off, &r.slot) || !GrGet4(p, b.size(), &off, &r.stamp) || !GrGet4(p, b.size(), &off, &r.flags) || off != b.size()) return 0;
    if ((r.flags & ~(kGrGoneSpot | kGrGoneEnd)) != 0) return 0;
    if (id) *id = s;
    if (g) *g = r;
    return 1;
}
/* review fold 5: ONE REPORTED GONE ROW WAITING FOR ITS AREA'S WRITE, as a line of the world server's ground_gone_wait.txt:
   gw1<TAB>id<TAB>name<TAB>slot<TAB>stamp<TAB>flags (no line end); tomb 1: gt1 - an END's mark (review fold C, groundsync.h GsTomb). GrGoneWaitParse: 1 = a whole line of a ground id, a name
   GrNameOk takes and only known flags (kGrGoneSpot, kGrGoneEnd); a trailing CR is ignored. */
inline std::string GrGoneWaitLine(const std::string& id, const GroundGone& g, int tomb = 0)
{
    char num[48];
    std::sprintf(num, "\t%u\t%u\t%u", g.slot, g.stamp, g.flags);
    return std::string(tomb != 0 ? "gt1" : "gw1") + "\t" + id + "\t" + g.name + num;
}
inline int GrGoneWaitParse(std::string line, std::string* id, GroundGone* g, int* tomb = 0)
{
    if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
    std::vector<std::string> p;
    size_t at = 0;
    for (;;) { const size_t t = line.find('\t', at); p.push_back(line.substr(at, t == std::string::npos ? std::string::npos : t - at)); if (t == std::string::npos) break; at = t + 1; }
    if (p.size() != 6 || (p[0] != "gw1" && p[0] != "gt1") || !IsGroundRecId(p[1]) || !GrNameOk(p[2])) return 0;
    unsigned int v[3];
    for (int k = 0; k < 3; ++k)
    {
        const std::string& s = p[3 + k];
        if (s.empty() || s.size() > 10 || s.find_first_not_of("0123456789") != std::string::npos) return 0;
        const unsigned long u = std::strtoul(s.c_str(), 0, 10);
        if (u > 0xFFFFFFFFul) return 0;
        v[k] = (unsigned int)u;
    }
    if ((v[2] & ~(kGrGoneSpot | kGrGoneEnd)) != 0) return 0;
    if (tomb) *tomb = (p[0] == "gt1") ? 1 : 0;
    if (id) *id = p[1];
    if (g) { g->name = p[2]; g->slot = v[0]; g->stamp = v[1]; g->flags = v[2]; }
    return 1;
}

}   /* namespace coopgrec */

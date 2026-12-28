#pragma once
/* src/common/piecerec.h - ONE BUILT PIECE AS ONE WORLD-SERVER RECORD (a building, a wall, a piece of furniture a player placed).
 *
 * One record per piece, id `piece.<sx>.<sy>.#<hash8>.<x10>.<z10>.<y10>`: the piece's position key (poskey.h,
 * `<sid>@<sx>,<sy>@<x10>,<z10>,<y10>`, the key the build messages use) WITH its height part (pieces stack), and its record name
 * always in the hashed form ('#' + 8 lower-case hex digits of poskey::SidHash32, as boxrec.h MakeBoxRecId does; a key that already
 * carries the hashed form keeps it, so both texts of one key give one id). A key with no height, or that is not a position key, makes
 * no id. Numbers are plain decimal with no leading zero; x10, z10 and y10 may be negative. The record's bytes (the `.platoon` file on
 * the world server, message 28 RECORD on the wire) are laid out as:
 *
 *   HEADER (little-endian):
 *     u32 marker 'PCE1' | u32 format (kPrFormat) | u32 generation | i32 writer slot | i32 owner slot (the piece's owner player) |
 *     u32 length + the full piece key (1..kPrKeyMax bytes, no control byte) | u32 placement number (the placement's nonce, 0 = not
 *     known) | u32 flags (kPrFlagSeed: the owner's first record of the piece; kPrFlagRemoved: a removal mark) | u32 body length
 *   BODY, a live piece: u32 length + the PLACE bytes | u32 length + the STATE bytes - one pp.build row (ownrec.h, buildwire.h
 *     EncodeBuild): the PLACE names the header's key and placement number, the STATE names the header's key (its helper tail kept).
 *     Format 2 (kPrFormatLive) adds a third part, u32 length + the LIVE bytes - a power piece's own live values:
 *       u32 flags (bit 0 switch on +0x3B5, bit 1 gets battery +0x3B4) | f32 battery level (+0x3C4) | u32 n 0..kPrLiveMaxStocks |
 *       n x f32 input stock (+0x488, stride 0x20, stock +0) - every value in [0, kPrLiveValueLimit] | T-1047 step 2b: with flags
 *       bit 2 (kPrLiveFlagBar) a production machine's f32 bar *(+0x448) in [0, kPrLiveBarLimit] | i32 work state +0x468 0..2 (2 working,
 *       1 blocked); a LIVE part without bit 2 leaves the bar NOT KNOWN (nothing is written to it). With flags bit 3
 *       (kPrLiveFlagDoors) a built piece's doors follow: u32 n 0..kPrLiveMaxDoors, then per door (its index in the piece's door
 *       list) f32 health (+0x164) in [0, kPrLiveValueLimit] | u32 lock level 0..100 | u32 flags (bit 0 door broken +0x3EC, bit 1
 *       lock broken +0x21, bit 2 has a lock); a part without bit 3 leaves the doors NOT KNOWN. Flags bit 4 (kPrLiveFlagNoPower) marks
 *       a part with NO power values (a piece with doors and no power: bits 0-2 clear, the battery and the stock count zero) - nothing
 *       is written to or owed to a piece's power for it; a part without bit 4 (every part written before it) carries the piece's
 *       power values (switch, gets battery, battery, stocks, bar). T-1047 step 5 (world-server protocol 116): flags bit 5
       (kPrLiveFlagTown) adds, after everything else, u32 outpost id 1..townkeep::kOutpostIdMax - the outpost (the world server's
       id, townkeep.h) its owner's game links the piece to; a part without bit 5 leaves the link NOT KNOWN (a new outpost's pieces
       are seeded before its first report). An older peer refuses a part with bit 5 (an unknown bit).
       Flags bit 6 (kPrLiveFlagFarm, world-server protocol 132) adds, after the outpost link, a player farm's crop: f32 growth (+0x518)
       | f32 death (+0x51C) | f32 plant start (+0x524, the growth its last planting started from) | u32 plants harvested (+0x528)
       0..kPrLiveFarmMaxHarvested | u32 the world clock's minute the crop was read (the count the farm's own load reads, 0xE3DA0 / 0x66C070:
       (hour + day x 24) x 60 + minute; 0 = not known) - the farm save's own numbers, its save time as that minute; the floats finite and under kPrLiveFarmLimit in size.
       A part without bit 6 leaves the crop NOT KNOWN. A peer before protocol 132 refuses a part with bit 6 (an unknown bit).
       T-1192 (world-server protocol 141): flags bit 7 (kPrLiveFlagCraft) adds, after the crop, a crafting bench's craft part: u32 flags
       (kPrCraftRepeat | kPrCraftOutOn | kPrCraftOutHas) | u32 input sections 0..kPrCraftMaxInputs | u32 their switches (bit i = input i on)
       | u32 the list's size 0..kPrCraftTotalMax | u32 n entries carried 0..kPrCraftMax (the list's first ones; fewer than the size only
       when n is kPrCraftMax) | n x (u32 length + the product's record id 1..kPrCraftSidMax | u32 length + the row record's id 0..
       kPrCraftSidMax | f32 progress | u32 mode 0..kPrCraftModeMax). A part without bit 7 leaves the list NOT KNOWN; a peer before 141
       refuses a part with bit 7, and a work state of 3.
       T-1558 (world-server protocol 222): craft flag 16 (kPrCraftSmith) adds, after the finish count, u32 THE BENCH'S SMITH - the uid of
       the character the bench's smith hand (+0x4D0, which only the engine's work step writes) names on the game that runs the bench, 0 =
       none. A craft part without flag 16 leaves the smith NOT KNOWN (each game keeps its own). A peer before 222 refuses craft flag 16.
       T-1427 fold 1 (world-server protocol 165): flags bit 8 (kPrLiveFlagTownFact) adds, after the craft part, THE BUILDER'S TOWN when it is
       no player outpost: u32 kind (kPrTownFactWorld: a world town, then u32 length + its placed key "<its own record's stringID>@<x>,<z>"
       (townverwire.h TvKey: one town record is placed several times), or the stringID alone in a record written before the place was
       carried - 1..kPrTownKeyMax bytes, the stringID 1..kPrTownSidMax, no control byte; kPrTownFactNowhere: the wilderness town 'Nowhere', nothing more). Never with bit 5 (an outpost is named by bit 5). A
       part with neither bit 5 nor bit 8 leaves the town NOT KNOWN (an older record: the copy keeps part 2's rule). A peer before
       protocol 165 refuses a part with bit 8 (an unknown bit).
       T-1429 s3 (world-server protocol 171): flags bit 9 (kPrLiveFlagPauseKnown) says the building's CONSTRUCTION PAUSE (+0x161, the
       'PAUSE CONSTRUCTION' button's byte) is known, and bit 10 (kPrLiveFlagPaused) that it is set; no bytes follow for it. Bit 10 without
       bit 9 is refused. A part without bit 9 leaves the pause NOT KNOWN. A peer before protocol 171 refuses bits 9-10 (unknown bits).
       T-1429 (world-server protocol 181): flags bit 11 (kPrLiveFlagLock) adds, after everything else, u32 THE PIECE'S OWN LOCK LEVEL
       0..kPrLiveLockLevelMax - the level the engine rolls once, when the piece is made (UseableStuff 0x2A08C0: the owning faction's lock
       values), read on the owner's game from its own piece; carried for a cage (a chest's lock is its box record's). A part without bit
       11 leaves the level NOT KNOWN (a copy keeps its own). A peer before protocol 181 refuses bit 11 (an unknown bit). A format-1 record carries no LIVE
 *       part: its live values are NOT KNOWN (never "off"). A removal mark is always format 1.
 *   BODY, a removal mark: u32 reason (buildwire.h kBuildReasonDismantled / kBuildReasonDestroyed / kBuildReasonReplaced) and nothing else.
 *   Nothing may follow the body. The whole record is at most kPrMaxBytes.
 *
 * A record that is cut short, carries an unknown marker, format, flag or slot, names a key that makes no piece id, holds a body that
 * is not one whole PLACE + STATE pair for its key (or one known reason for a removal mark), or has bytes after its body DECODES TO
 * REFUSED: the caller gets no header and no body - never part of a piece. The encoder writes a record whole or not at all.
 *
 * THE WORLD SERVER'S RULE (PieceAcceptRule): ONE WRITER at a time, the box rule (boxrec.h BoxMayWrite): while the piece's owner
 * player's game has the piece's area loaded only that owner writes; otherwise only the area's holder. A SEED (the owner's first
 * record of its own piece) names the sender as the owner and is taken when no record of that id exists, or over a removal mark with a
 * higher generation (a new placement at the spot), and only while the owner's game has the piece's area loaded or nobody holds it
 * (PieceSeedPlaceOk; else kPrRefuseSeedNotLoaded). Any later write is an update from the one writer of
 * the stored record with a generation higher than the stored one - the very same bytes again at the stored generation are a harmless
 * repeat and nothing is written; only a seed replaces a removal mark; only the area's holder may change a record's owner. A record
 * is never removed: a removal is a mark. A refused write is answered with kMsgPieceRefuse {str id | u32 reason | u32 stored generation
 * | u32 sent generation}.
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include "poskey.h"     /* the record name's hash and its hashed form */
#include "boxrec.h"     /* the key reading, the number spelling, the byte helpers and the one-writer rule the piece shares */
#include "buildwire.h"  /* the PLACE and STATE bytes the body carries */
#include "townverwire.h" /* TvKey / TvKeyPos: a world town's placed key */

namespace piecerec {

const unsigned int kProtocol = 232;               /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries piece records and PIECE_REFUSE (116: the LIVE part's outpost link, bit 5; a player farm's crop, bit 6) */





const unsigned int kMsgPieceRefuse = 79u;         /* world server -> the writer: its piece record was not taken, and why */

const unsigned int kPrMarker = 0x31454350u;       /* 'P','C','E','1' little-endian */
const unsigned int kPrFormat = 1u;                /* a record with no LIVE part */
const unsigned int kPrFormatLive = 2u;            /* a live piece's record with its LIVE part (switch, gets battery, battery, input stocks) */
const unsigned int kPrLiveMaxStocks = 16u;        /* a piece's input records carried (powerwire.h kPowerMaxStocks) */
const unsigned int kPrLiveFlagOn = 1u, kPrLiveFlagGets = 2u, kPrLiveFlagBar = 4u, kPrLiveFlagDoors = 8u, kPrLiveFlagNoPower = 16u, kPrLiveFlagTown = 32u, kPrLiveFlagFarm = 64u, kPrLiveFlagCraft = 128u, kPrLiveFlagTownFact = 256u, kPrLiveFlagPauseKnown = 512u, kPrLiveFlagPaused = 1024u, kPrLiveFlagLock = 2048u, kPrLiveFlagsAll = 4095u;   /* bit 2 = the bar and work state follow the stocks; bit 3 = the doors part follows them; bit 4 = no power values (else they are the piece's); bit 5 = the outpost link ends the part (T-1047 step 5) */
const unsigned int kPrLiveFlagsBeforeTown = 31u;  /* the bits a peer before T-1047 step 5 (protocol 115) reads: it refuses any other */
const unsigned int kPrLiveFlagsBeforeFarm = 63u;  /* the bits a peer before protocol 132 reads: it refuses a part with a farm's crop */
const unsigned int kPrLiveFlagsBeforeTownFact = 255u;   /* T-1427 fold 1: the bits a peer before protocol 165 reads: it refuses a part with the builder's world town / 'Nowhere' */
const unsigned int kPrLiveFlagsBeforeLock = 2047u;   /* the bits a peer before world-server protocol 181 reads: it refuses a part with a piece's own lock level (bit 11) */
const unsigned int kPrLiveFlagsBeforePause = 511u;   /* T-1429 s3: the bits a peer before world-server protocol 171 reads: it refuses a part with a building's construction pause (bits 9-10) */
const unsigned int kPrTownFactWorld = 1u, kPrTownFactNowhere = 2u;   /* bit 8's kind: a world (NPC) town by its stringID; the wilderness town */
const unsigned int kPrTownSidMax = 64u;            /* a world town's stringID carried: 1..this bytes */
const unsigned int kPrTownKeyMax = kPrTownSidMax + 24u;   /* its placed key: the stringID and "@<x>,<z>" (two ints: at most 24 bytes) */
const unsigned int kPrLiveFlagsBeforeCraft = 127u; /* T-1192: the bits a peer before protocol 141 reads: it refuses a part with a crafting bench's list */
/* T-1192: A CRAFTING BENCH'S CRAFT PART (flag bit 7, after everything else): the bench's craft list (+0x498, count +0x4B8), its repeat flag
   +0x4CC and the on/off byte (+0xD0) of each input section (+0x480 count, +0x488 records, stride 0x20, section +0x18) and of the output
   section (+0x470) - what the bench's own save 0x2B8400 and load 0x2B8A70 keep and switch, read on the bench's writer */
const unsigned int kPrCraftMax = 16u;              /* entries carried: the list's first ones (craftTotal says how many it holds). A copy holds
                                                      only these: if it becomes the bench's writer, entries past the 16th are not in its list
                                                      (review fold, finding 6 - the record is not widened for it) */
const unsigned int kPrCraftSidMax = 64u;           /* a carried record id's length (the save's "current" / "currentExtraData" words) */
const unsigned int kPrCraftMaxInputs = 16u;        /* input sections whose switch is carried */
const unsigned int kPrCraftTotalMax = 65535u;      /* a list's size carried */
const unsigned int kPrCraftRepeat = 1u, kPrCraftOutOn = 2u, kPrCraftOutHas = 4u, kPrCraftCount = 8u, kPrCraftSmith = 16u, kPrCraftFlagsAll = 31u;   /* repeat; the output section on; there is one; T-1587: the finish count follows the list; T-1558: the smith's uid ends the part */
const unsigned int kPrCraftFlagsBeforeCount = 7u;   /* T-1587: the bits a peer before world-server protocol 220 reads: it refuses a part with a count */
const unsigned int kPrCraftFlagsBeforeSmith = 15u;  /* T-1558: the bits a peer before world-server protocol 222 reads: it refuses a part with a smith */
const int kPrCraftModeMax = 2;                     /* an entry's mode +0x64 as the save writes it: 0, 1, else 2 */
const unsigned int kPrCraftFixedBytes = 20u;       /* flags | inputs | input switches | total | entries */
const unsigned int kPrCraftEntryMaxBytes = 4u + kPrCraftSidMax + 4u + kPrCraftSidMax + 8u;
const unsigned int kPrCraftCountBytes = 4u;         /* T-1587: the finish count's bytes in a craft part */
const unsigned int kPrCraftSmithBytes = 4u;         /* T-1558: the smith's uid's bytes in a craft part */
const float kPrLiveFarmLimit = 1000.0f;           /* a crop's growth, death and plant start: finite and under this in size (farmwire.h kFarmAgeLimit) */
const int kPrLiveFarmMaxHarvested = 512;          /* plants harvested carried: 0..this (farmwire.h kFarmMaxPlants) */
const int kPieceLiveFarmBands = 100;              /* THE STEP COUNT: a growing crop's record is written at each hundredth (1%) of its growth, and of its death (a player farm's crop travels on its record alone) */
const unsigned int kPrTownIdMax = 0x7FFFFFFFu;    /* = townkeep::kOutpostIdMax: an outpost id 1..this */
const unsigned int kPrLiveMaxDoors = 16u;         /* a piece's doors carried, by index in its door list */
const unsigned int kPrLiveDoorBroken = 1u, kPrLiveDoorLockBroken = 2u, kPrLiveDoorHasLock = 4u, kPrLiveDoorFlagsAll = 7u;   /* a door's flags word */
const int kPrLiveLockLevelMax = 100;              /* a lock level carried: 0..100 */
const unsigned int kPrLiveMaxBytes = 12u + 4u * kPrLiveMaxStocks + 8u + 4u + 12u * kPrLiveMaxDoors + 4u + 20u
                                    + kPrCraftFixedBytes + kPrCraftMax * kPrCraftEntryMaxBytes + kPrCraftCountBytes + kPrCraftSmithBytes + 4u + kPrTownKeyMax + 4u;   /* T-1427 fold 1: a world town's fact (8 + its placed key) in place of the 4-byte outpost link - never both */   /* 20: a farm's crop and its clock minute; then a bench's craft part */
const int kPieceLiveDoorBands = 20;               /* a door's health is written when it crosses a twentieth of its max */
const float kPrLiveBarLimit = 2.0f;               /* T-1047 step 2b: a production bar carried: [0, 2] */
const int kPrLiveStateMax = 3;                    /* T-1047 step 2b: a work state +0x468 carried: 0..3 (2 working, 1 blocked; T-1192: 3 a crafting bench with an empty list, 0x2B5640) */
const float kPrLiveValueLimit = 1000000.0f;       /* battery and stock: [0, 1e6] (powerwire.h's range) */
const float kPrLiveEps = 0.0001f;                 /* a level or stock change smaller than this is not a change */
const int kPieceLiveBatteryBands = 20;            /* the battery and each stock are written when they cross a twentieth (5%) of full */
const int kPieceLiveBarBandsWorked = 20;          /* T-1047 step 2b: the bar is written when it crosses a twentieth while a worker worked the
                                                     machine in the last coopfarm::kMineStateWorkedMs (the MINE_STATE window) */
const int kPieceLiveBarBandsIdle = 4;             /* T-1047 step 2b: else when it crosses a quarter */
const unsigned int kPieceLiveStateHoldMs = 1000u; /* T-1047 step 2b review fold 2: a work-state-only change is written once the state has
                                                     held this long - MINE_STATE's own gap (farmwire.h kMineStateGapMs) */
const unsigned int kPrMaxBytes = 4096u;           /* one pp.build row is a few hundred bytes (ownrec.h kBuildRecMaxBytes) */
const unsigned int kPrFlagSeed = 1u, kPrFlagRemoved = 2u, kPrFlagHanded = 4u, kPrFlagHandOff = 8u, kPrFlagsAll = 15u;   /* T-23 (world-server protocol 144): kPrFlagHanded = a HAND-OVER SEED -
                                                   the placer's first record of a piece it placed in another player's outpost or house, naming that player
                                                   (not the sender) the owner; only with kPrFlagSeed (PieceHandSeedOk) */
/* T-1459 (world-server protocol 224): kPrFlagHandOff = A HAND-OFF WRITE - the last LIVE values of another player's piece, sent by the game
   whose writer answer for the piece turned from yes to no (PieceHandOffMark). The world server takes it ahead of the writer rule while the
   stored record is that game's own write directly below it and not itself a hand-off (PieceHandOffOk). Only on an update: never with
   kPrFlagSeed, kPrFlagRemoved or kPrFlagHanded */
const unsigned int kPrKeyMax = coopbuild::kBuildMaxKey;   /* the build messages' key room */
const unsigned int kPrFixedBytes = 24u;           /* marker, format, generation, writer, owner, key length */
const unsigned int kPrHeaderMaxBytes = kPrFixedBytes + kPrKeyMax + 12u;   /* the longest header: what the server reads back from a file */
const unsigned int kPrIdMax = 128u;               /* longer than any id MakePieceRecId makes */
const int kPrMaxSlot = coopbrec::kBrMaxSlot;

/* decode results: anything but kPrOk is a refused record */
const int kPrOk = 0, kPrShort = 1, kPrBadMarker = 2, kPrBadFormat = 3, kPrBadHeader = 4, kPrBadBody = 5, kPrTrailing = 6, kPrTooBig = 7,
          kPrDecodeMax = 7;

/* the world server's answers */
const int kPrAccept = 0, kPrRefuseBadId = 1, kPrRefuseUnreadable = 2, kPrRefuseWrongPiece = 3, kPrRefuseWriter = 4,
          kPrRefuseSeedExists = 5, kPrRefuseNoRecord = 6, kPrRefuseNotWriter = 7, kPrRefuseOlder = 8, kPrRefusePosition = 9,
          kPrRefuseOwnerChange = 10, kPrRefuseSameGen = 11,
          kPrRepeat = 12,                     /* not a refusal: the very same bytes again at the stored generation - nothing is written */
          kPrRefuseSeedNotOwner = 13, kPrRefuseOverRemoval = 14, kPrRefuseGone = 15, kPrRefuseSeedNotLoaded = 16,
          kPrRefuseHandOff = 17,              /* T-1459: a hand-off write whose stored record is not the sender's own write directly below it */
          kPrJudgeMax = 17;

struct PieceHeader
{
    unsigned int format, flags, generation, placement;
    int writerSlot, ownerSlot;
    std::string key;                 /* the full piece key, height included */
    unsigned int bodyBytes;          /* filled by the decoder */
    PieceHeader() : format(kPrFormat), flags(0), generation(0), placement(0), writerSlot(0), ownerSlot(0), bodyBytes(0) {}
};
/* a piece's own live values (the LIVE part); have 0 = not known. hasPower 1 (the default) = the power values (on, gets, battery, stocks,
   bar) are the piece's; 0 = the part carries none (doors only - nothing is applied to the piece's power; written as flag bit 4). T-1047 step 2b: hasBar 1 = a production
   machine's bar and work state are known (bar, state); 0 = not known (a LIVE part without flag bit 2) */
/* T-1192: one craft list entry as the bench's save keeps it: the product's record id (the entry's item, vt+0x18 -> +0x58), the row record's
   (the item's +0xC8; empty = none), the progress +0x0C and the mode +0x64 (0, 1, else 2) */
struct PieceCraftEntry
{
    std::string sid, extra;
    float prog;
    int mode;
    PieceCraftEntry() : prog(0.0f), mode(0) {}
};
struct PieceLive
{
    int have, hasPower, on, gets, n;
    float battery;
    float stock[kPrLiveMaxStocks];
    int hasBar, state;
    float bar;
    int hasDoors, nd;                         /* hasDoors 1 = the doors part is known: nd doors, by index in the piece's door list */
    float doorHealth[kPrLiveMaxDoors];
    int doorLevel[kPrLiveMaxDoors];
    unsigned int doorFlags[kPrLiveMaxDoors];  /* kPrLiveDoorBroken | kPrLiveDoorLockBroken | kPrLiveDoorHasLock */
    int hasTown;                              /* T-1047 step 5: 1 = the outpost link is known (flag bit 5) */
    unsigned int town;                        /* T-1047 step 5: the outpost id the piece is linked to (1..kPrTownIdMax; 0 with hasTown 0) */
    unsigned int townFact;                    /* T-1427 fold 1 (flag bit 8): 0 not carried, kPrTownFactWorld (townSid names it), kPrTownFactNowhere */
    std::string townSid;                      /* the world town's placed key, or its stringID alone (kPrTownFactWorld only) */
    int hasFarm;                              /* 1 = a player farm's crop is known (flag bit 6): the four values below; 0 = not known (all zero) */
    float farmGrowth, farmDeath, farmStart;   /* growth +0x518, death +0x51C, plant start +0x524 */
    int farmHarvested;                        /* plants harvested +0x528 */
    unsigned int farmAt;                      /* the world clock's minute the crop was read (0 = not known) */
    int hasCraft;                             /* T-1192: 1 = a crafting bench's craft part is known (flag bit 7): the five below */
    unsigned int craftFlags, craftInOn;       /* kPrCraftRepeat | kPrCraftOutOn | kPrCraftOutHas; bit i = input section i switched on */
    int craftIn, craftTotal;                  /* the input sections; the entries the bench holds (the first kPrCraftMax carried) */
    std::vector<PieceCraftEntry> craft;
    unsigned int craftCount;                  /* T-1587: the bench's finish count (craft flag kPrCraftCount exactly when not 0) - raised by each
                                                 finished order, written only once the box's stored record holds it (build.cpp PccListStep) */
    unsigned int craftSmith;                  /* T-1558 (craft flag kPrCraftSmith = known): the uid of the character the bench's smith hand
                                                 (+0x4D0) names on the game that runs it, 0 = none; 0 when not known */
    int hasPause, paused;                     /* T-1429 s3 (flag bits 9 / 10): 1 = the building's construction pause (+0x161) is known; then paused 0 / 1 */
    int hasLock, lockLevel;                   /* flag bit 11: 1 = the piece's own lock level (its DoorLock +0x00) is known; then 0..kPrLiveLockLevelMax */
    PieceLive() : have(0), hasPower(1), on(0), gets(0), n(0), battery(0.0f), hasBar(0), state(0), bar(0.0f), hasDoors(0), nd(0), hasTown(0), town(0u), townFact(0u),
                  hasFarm(0), farmGrowth(0.0f), farmDeath(0.0f), farmStart(0.0f), farmHarvested(0), farmAt(0u),
                  hasCraft(0), craftFlags(0u), craftInOn(0u), craftIn(0), craftTotal(0), craftCount(0u), craftSmith(0u), hasPause(0), paused(0), hasLock(0), lockLevel(0)
    {
        for (unsigned int i = 0; i < kPrLiveMaxStocks; ++i) stock[i] = 0.0f;
        for (unsigned int i = 0; i < kPrLiveMaxDoors; ++i) { doorHealth[i] = 0.0f; doorLevel[i] = 0; doorFlags[i] = 0u; }
    }
};
/* A WORLD TOWN'S NAME ON A RECORD: its placed key (cooptv::TvKey), or its stringID alone - 1 = the first */
inline int PrTownKeyPlaced(const std::string& s) { float x = 0.0f, z = 0.0f; return cooptv::TvKeyPos(s, &x, &z); }
/* its stringID, with or without a place */
inline std::string PrTownKeyName(const std::string& s) { return PrTownKeyPlaced(s) != 0 ? s.substr(0, s.rfind('@')) : s; }
/* 1 = a world town's name as carried: a stringID of 1..kPrTownSidMax bytes, with or without its place, no control byte */
inline int PrTownSidOk(const std::string& s)
{
    if (s.empty() || s.size() > kPrTownKeyMax) return 0;
    const std::string name = PrTownKeyName(s);
    if (name.empty() || name.size() > kPrTownSidMax) return 0;
    for (size_t i = 0; i < s.size(); ++i) { const unsigned char c = (unsigned char)s[i]; if (c < 0x20u || c == 0x7Fu) return 0; }
    return 1;
}
struct PieceBody
{
    std::string place, state;        /* a live piece: the pp.build row's PLACE and STATE bytes */
    unsigned int reason;             /* a removal mark: why the piece went */
    PieceLive live;                  /* a live piece's LIVE part (format 2); have 0 = none (format 1) */
    PieceBody() : reason(0) {}
};
/* 1 = the LIVE part carries the piece's power values (a part that exists without flag bit 4): only such a part is booked, queued, owed
   or written onto a piece's power - a doors-only part never is */
inline int PieceLivePowerKnown(const PieceLive& l) { return (l.have != 0 && l.hasPower != 0) ? 1 : 0; }

/* ---- the LIVE part's bytes ---- */
inline bool PrLiveValueOk(float v) { return v == v && v >= 0.0f && v <= kPrLiveValueLimit; }
/* T-1047 step 2b: a production bar in [0, kPrLiveBarLimit] (not a number, or infinite, refused) and a work state 0..kPrLiveStateMax */
inline bool PrLiveBarOk(float bar, int state) { return bar == bar && bar >= 0.0f && bar <= kPrLiveBarLimit && state >= 0 && state <= kPrLiveStateMax; }
/* a door carried: health in [0, kPrLiveValueLimit] (not a number refused), lock level 0..kPrLiveLockLevelMax, no unknown flag bit */
/* a crop's float: a number, finite, and under kPrLiveFarmLimit in size */
inline bool PrLiveFarmFloatOk(float v) { return v == v && v > -kPrLiveFarmLimit && v < kPrLiveFarmLimit; }
inline bool PrLiveDoorOk(float health, int level, unsigned int flags)
{
    return PrLiveValueOk(health) && level >= 0 && level <= kPrLiveLockLevelMax && (flags & ~kPrLiveDoorFlagsAll) == 0u;
}
/* not known is valid (no LIVE part); known: the switch and gets battery 0 / 1, at most kPrLiveMaxStocks stocks, every value in range;
   T-1047 step 2b: hasBar 0 / 1, and a known bar carries a bar and a work state in range (PrLiveBarOk). hasPower 0 / 1; a part with no
   power values carries them as zero (switch and gets battery off, battery 0, no stocks, no bar) */
/* T-1192: a carried record id: 1..kPrCraftSidMax bytes (empty allowed where `empty` says), no control byte */
inline bool PrCraftSidOk(const std::string& s, int empty)
{
    if (s.empty()) return empty != 0;
    if (s.size() > kPrCraftSidMax) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 0x20u || (unsigned char)s[i] == 0x7Fu) return false;
    return true;
}
/* T-1192: not known carries nothing; known: flags known (the output on only where there is one), at most kPrCraftMaxInputs inputs with no
   switch past them, a total in range, at most kPrCraftMax entries and no more than the total - fewer than the total only when full - each
   with a product id, a row id or none, a progress in [0, kPrLiveValueLimit] and a mode 0..kPrCraftModeMax */
inline bool PieceCraftValid(const PieceLive& l)
{
    if (l.hasCraft == 0) return l.craftFlags == 0u && l.craftInOn == 0u && l.craftIn == 0 && l.craftTotal == 0 && l.craft.empty() && l.craftCount == 0u && l.craftSmith == 0u;
    if (l.hasCraft != 1 || (l.craftFlags & ~kPrCraftFlagsAll) != 0u) return false;
    if (((l.craftFlags & kPrCraftCount) != 0u) != (l.craftCount != 0u)) return false;   /* T-1587: the count's flag exactly when it is not 0 */
    if ((l.craftFlags & kPrCraftSmith) == 0u && l.craftSmith != 0u) return false;   /* T-1558: a smith not known carries none (known: any uid, 0 = none) */
    if ((l.craftFlags & kPrCraftOutOn) != 0u && (l.craftFlags & kPrCraftOutHas) == 0u) return false;
    if (l.craftIn < 0 || l.craftIn > (int)kPrCraftMaxInputs || (l.craftInOn >> (unsigned int)l.craftIn) != 0u) return false;
    if (l.craftTotal < 0 || l.craftTotal > (int)kPrCraftTotalMax) return false;
    const size_t n = l.craft.size();
    if (n > kPrCraftMax || n > (size_t)l.craftTotal || (n < (size_t)l.craftTotal && n != kPrCraftMax)) return false;
    for (size_t i = 0; i < n; ++i)
    {
        const PieceCraftEntry& e = l.craft[i];
        if (!PrCraftSidOk(e.sid, 0) || !PrCraftSidOk(e.extra, 1) || !PrLiveValueOk(e.prog) || e.mode < 0 || e.mode > kPrCraftModeMax) return false;
    }
    return true;
}
inline bool PieceLiveValid(const PieceLive& l)
{
    if (l.have == 0) return true;
    if (l.hasPower != 0 && l.hasPower != 1) return false;
    if (l.hasPower == 0 && (l.on != 0 || l.gets != 0 || l.battery != 0.0f || l.n != 0 || l.hasBar != 0)) return false;
    if ((l.on != 0 && l.on != 1) || (l.gets != 0 && l.gets != 1) || (l.hasBar != 0 && l.hasBar != 1)) return false;
    if (l.n < 0 || l.n > (int)kPrLiveMaxStocks || !PrLiveValueOk(l.battery)) return false;
    for (int i = 0; i < l.n; ++i) if (!PrLiveValueOk(l.stock[i])) return false;
    if (l.hasBar != 0 && !PrLiveBarOk(l.bar, l.state)) return false;
    if (l.hasDoors != 0 && l.hasDoors != 1) return false;
    if (l.hasDoors != 0)
    {   /* known doors: at most kPrLiveMaxDoors, each in range */
        if (l.nd < 0 || l.nd > (int)kPrLiveMaxDoors) return false;
        for (int i = 0; i < l.nd; ++i) if (!PrLiveDoorOk(l.doorHealth[i], l.doorLevel[i], l.doorFlags[i])) return false;
    }
    if (l.hasTown != 0 && l.hasTown != 1) return false;
    if (l.hasTown != 0 ? (l.town == 0u || l.town > kPrTownIdMax) : (l.town != 0u)) return false;   /* T-1047 step 5: a known link names an outpost */
    if (l.townFact > kPrTownFactNowhere || (l.townFact != 0u && l.hasTown != 0)) return false;   /* T-1427 fold 1: one town - an outpost OR a fact */
    if (l.townFact == kPrTownFactWorld ? (PrTownSidOk(l.townSid) == 0) : !l.townSid.empty()) return false;
    if (l.hasFarm != 0 && l.hasFarm != 1) return false;
    if (l.hasFarm != 0)
    {   /* a known crop: every float finite and in range, plants harvested 0..kPrLiveFarmMaxHarvested */
        if (!PrLiveFarmFloatOk(l.farmGrowth) || !PrLiveFarmFloatOk(l.farmDeath) || !PrLiveFarmFloatOk(l.farmStart)) return false;
        if (l.farmHarvested < 0 || l.farmHarvested > kPrLiveFarmMaxHarvested) return false;
    }
    else if (l.farmGrowth != 0.0f || l.farmDeath != 0.0f || l.farmStart != 0.0f || l.farmHarvested != 0 || l.farmAt != 0u) return false;   /* not known: nothing carried */
    if ((l.hasPause != 0 && l.hasPause != 1) || (l.paused != 0 && l.paused != 1) || (l.hasPause == 0 && l.paused != 0)) return false;   /* T-1429 s3: a pause is carried only when known */
    if ((l.hasLock != 0 && l.hasLock != 1) || l.lockLevel < 0 || l.lockLevel > kPrLiveLockLevelMax || (l.hasLock == 0 && l.lockLevel != 0)) return false;   /* a lock level is carried only when known */
    return PieceCraftValid(l);
}
inline void PrPutF32(std::vector<char>* b, float v) { unsigned int u = 0; std::memcpy(&u, &v, 4); coopbrec::BrPutU32(b, u); }
inline void PieceLivePut(std::vector<char>* out, const PieceLive& l)
{
    coopbrec::BrPutU32(out, (l.on != 0 ? kPrLiveFlagOn : 0u) | (l.gets != 0 ? kPrLiveFlagGets : 0u) | (l.hasBar != 0 ? kPrLiveFlagBar : 0u)
                            | (l.hasDoors != 0 ? kPrLiveFlagDoors : 0u) | (l.hasPower == 0 ? kPrLiveFlagNoPower : 0u) | (l.hasTown != 0 ? kPrLiveFlagTown : 0u)
                            | (l.hasFarm != 0 ? kPrLiveFlagFarm : 0u) | (l.hasCraft != 0 ? kPrLiveFlagCraft : 0u) | (l.townFact != 0u ? kPrLiveFlagTownFact : 0u)
                            | (l.hasPause != 0 ? kPrLiveFlagPauseKnown : 0u) | (l.hasPause != 0 && l.paused != 0 ? kPrLiveFlagPaused : 0u)   /* T-1429 s3: flags only, no bytes */
                            | (l.hasLock != 0 ? kPrLiveFlagLock : 0u));
    PrPutF32(out, l.battery);
    coopbrec::BrPutU32(out, (unsigned int)l.n);
    for (int i = 0; i < l.n; ++i) PrPutF32(out, l.stock[i]);
    if (l.hasBar != 0) { PrPutF32(out, l.bar); coopbrec::BrPutU32(out, (unsigned int)l.state); }   /* T-1047 step 2b: the bar and the work state */
    if (l.hasDoors != 0)
    {   /* the doors: their count, then each door's health, lock level and flags */
        const int nd = (l.nd < 0) ? 0 : (l.nd > (int)kPrLiveMaxDoors ? (int)kPrLiveMaxDoors : l.nd);   /* PrPutDoorsCount: the count written is the doors written */
        coopbrec::BrPutU32(out, (unsigned int)nd);
        for (int i = 0; i < nd; ++i)
        {
            PrPutF32(out, l.doorHealth[i]); coopbrec::BrPutU32(out, (unsigned int)l.doorLevel[i]); coopbrec::BrPutU32(out, l.doorFlags[i]);
        }
    }
    if (l.hasTown != 0) coopbrec::BrPutU32(out, l.town);   /* T-1047 step 5: the outpost link */
    if (l.hasFarm != 0)
    {   /* a player farm's crop ends the part */
        PrPutF32(out, l.farmGrowth); PrPutF32(out, l.farmDeath); PrPutF32(out, l.farmStart); coopbrec::BrPutU32(out, (unsigned int)l.farmHarvested);
        coopbrec::BrPutU32(out, l.farmAt);
    }
    if (l.hasCraft != 0)
    {   /* T-1192: a crafting bench's craft part ends the part */
        const size_t n = (l.craft.size() > kPrCraftMax) ? kPrCraftMax : l.craft.size();
        coopbrec::BrPutU32(out, l.craftFlags); coopbrec::BrPutU32(out, (unsigned int)l.craftIn); coopbrec::BrPutU32(out, l.craftInOn);
        coopbrec::BrPutU32(out, (unsigned int)l.craftTotal); coopbrec::BrPutU32(out, (unsigned int)n);
        for (size_t i = 0; i < n; ++i)
        {
            const PieceCraftEntry& e = l.craft[i];
            coopbrec::BrPutU32(out, (unsigned int)e.sid.size()); out->insert(out->end(), e.sid.begin(), e.sid.end());
            coopbrec::BrPutU32(out, (unsigned int)e.extra.size()); out->insert(out->end(), e.extra.begin(), e.extra.end());
            PrPutF32(out, e.prog); coopbrec::BrPutU32(out, (unsigned int)e.mode);
        }
        if ((l.craftFlags & kPrCraftCount) != 0u) coopbrec::BrPutU32(out, l.craftCount);   /* T-1587: the finish count after the list */
        if ((l.craftFlags & kPrCraftSmith) != 0u) coopbrec::BrPutU32(out, l.craftSmith);   /* T-1558: the smith's uid ends the craft part */
    }
    if (l.townFact != 0u)
    {   /* T-1427 fold 1: the builder's town when it is no outpost ends the part */
        coopbrec::BrPutU32(out, l.townFact);
        if (l.townFact == kPrTownFactWorld) { coopbrec::BrPutU32(out, (unsigned int)l.townSid.size()); out->insert(out->end(), l.townSid.begin(), l.townSid.end()); }
    }
    if (l.hasLock != 0) coopbrec::BrPutU32(out, (unsigned int)l.lockLevel);   /* the piece's own lock level ends the part */
}
/* 1 = the bytes are exactly one LIVE part in range (into *out, have 1); 0 = refused, *out untouched. T-1047 step 2b: flag bit 2 adds the
   bar (f32) and the work state (i32) after the stocks; a part without it reads with the bar not known (hasBar 0); any other unknown bit,
   a missing or extra byte, or a bar or state out of range is refused. Flag bit 4 reads as hasPower 0, and such a part must carry no
   power values (PieceLiveValid); a part without it (an older part among them) reads as hasPower 1 */
inline int PieceLiveGet(const char* p, size_t size, PieceLive* out)
{
    if (p == 0) return 0;
    size_t at = 0;
    unsigned int fl = 0, n = 0;
    PieceLive l;
    if (!coopbrec::BrGet4(p, size, &at, &fl) || !coopbrec::BrGet4(p, size, &at, &l.battery) || !coopbrec::BrGet4(p, size, &at, &n)) return 0;
    const size_t tail = ((fl & kPrLiveFlagBar) != 0) ? 8u : 0u;
    const size_t doorsAt = ((fl & kPrLiveFlagDoors) != 0) ? 4u : 0u;   /* the doors' count; the doors themselves are measured once it is read */
    const size_t townAt0 = ((fl & kPrLiveFlagTown) != 0) ? 4u : 0u;    /* T-1047 step 5: the outpost link */
    const size_t farmAt = ((fl & kPrLiveFlagFarm) != 0) ? 20u : 0u;    /* a player farm's crop and its clock minute, last */
    const size_t craftAt = ((fl & kPrLiveFlagCraft) != 0) ? (size_t)kPrCraftFixedBytes : 0u;   /* T-1192: a bench's craft part, last (its entries measured as read) */
    const size_t factAt = ((fl & kPrLiveFlagTownFact) != 0) ? 4u : 0u; /* T-1427 fold 1: the town fact's kind, last (a world town's id measured as read) */
    const size_t lockAt = ((fl & kPrLiveFlagLock) != 0) ? 4u : 0u;     /* the piece's own lock level, last of all */
    const size_t townAt = townAt0 + farmAt + craftAt + factAt + lockAt;         /* the bytes after the doors (at least, with a craft part or a town fact) */
    const int varTail = (craftAt != 0 || factAt != 0) ? 1 : 0;         /* a part whose size is known only as it is read */
    if ((fl & ~kPrLiveFlagsAll) != 0 || n > kPrLiveMaxStocks) return 0;
    if (doorsAt == 0 ? (varTail == 0 ? (size - at != (size_t)n * 4u + tail + townAt) : (size - at < (size_t)n * 4u + tail + townAt))
                     : (size - at < (size_t)n * 4u + tail + doorsAt + townAt)) return 0;
    for (unsigned int i = 0; i < n; ++i) if (!coopbrec::BrGet4(p, size, &at, &l.stock[i])) return 0;
    if (tail != 0)
    {
        unsigned int st = 0;
        if (!coopbrec::BrGet4(p, size, &at, &l.bar) || !coopbrec::BrGet4(p, size, &at, &st)) return 0;
        l.hasBar = 1; l.state = (st <= (unsigned int)kPrLiveStateMax) ? (int)st : -1;   /* -1: refused by PieceLiveValid below */
    }
    if (doorsAt != 0)
    {   /* the doors: exactly nd x (health, lock level, flags) to the end */
        unsigned int nd = 0;
        if (!coopbrec::BrGet4(p, size, &at, &nd) || nd > kPrLiveMaxDoors) return 0;
        if (varTail == 0 ? (size - at != (size_t)nd * 12u + townAt) : (size - at < (size_t)nd * 12u + townAt)) return 0;
        for (unsigned int i = 0; i < nd; ++i)
        {
            unsigned int lv = 0;
            if (!coopbrec::BrGet4(p, size, &at, &l.doorHealth[i]) || !coopbrec::BrGet4(p, size, &at, &lv) || !coopbrec::BrGet4(p, size, &at, &l.doorFlags[i])) return 0;
            l.doorLevel[i] = (lv <= (unsigned int)kPrLiveLockLevelMax) ? (int)lv : -1;   /* -1: refused by PieceLiveValid below */
        }
        l.hasDoors = 1; l.nd = (int)nd;
    }
    if (townAt0 != 0)
    {   /* T-1047 step 5: the outpost link (0 or past kPrTownIdMax refused by PieceLiveValid below) */
        if (!coopbrec::BrGet4(p, size, &at, &l.town)) return 0;
        l.hasTown = 1;
    }
    if (farmAt != 0)
    {   /* a player farm's crop (out of range refused by PieceLiveValid below) */
        unsigned int hv = 0;
        if (!coopbrec::BrGet4(p, size, &at, &l.farmGrowth) || !coopbrec::BrGet4(p, size, &at, &l.farmDeath) || !coopbrec::BrGet4(p, size, &at, &l.farmStart)
            || !coopbrec::BrGet4(p, size, &at, &hv) || !coopbrec::BrGet4(p, size, &at, &l.farmAt)) return 0;
        l.hasFarm = 1; l.farmHarvested = (hv <= (unsigned int)kPrLiveFarmMaxHarvested) ? (int)hv : -1;   /* -1: refused by PieceLiveValid below */
    }
    if (craftAt != 0)
    {   /* T-1192: a bench's craft part: each entry's ids measured as read (out of range refused here or by PieceLiveValid below) */
        unsigned int cf = 0, ci = 0, con = 0, tot = 0, cn = 0;
        if (!coopbrec::BrGet4(p, size, &at, &cf) || !coopbrec::BrGet4(p, size, &at, &ci) || !coopbrec::BrGet4(p, size, &at, &con)
            || !coopbrec::BrGet4(p, size, &at, &tot) || !coopbrec::BrGet4(p, size, &at, &cn)) return 0;
        if (cn > kPrCraftMax || ci > kPrCraftMaxInputs || tot > kPrCraftTotalMax) return 0;
        for (unsigned int i = 0; i < cn; ++i)
        {
            PieceCraftEntry e;
            unsigned int len = 0, md = 0;
            if (!coopbrec::BrGet4(p, size, &at, &len) || len > kPrCraftSidMax || size - at < (size_t)len) return 0;
            e.sid.assign(p + at, len); at += len;
            if (!coopbrec::BrGet4(p, size, &at, &len) || len > kPrCraftSidMax || size - at < (size_t)len) return 0;
            e.extra.assign(p + at, len); at += len;
            if (!coopbrec::BrGet4(p, size, &at, &e.prog) || !coopbrec::BrGet4(p, size, &at, &md)) return 0;
            e.mode = (md <= (unsigned int)kPrCraftModeMax) ? (int)md : -1;   /* -1: refused by PieceLiveValid below */
            l.craft.push_back(e);
        }
        unsigned int cc = 0u;
        if ((cf & kPrCraftCount) != 0u && (!coopbrec::BrGet4(p, size, &at, &cc) || cc == 0u)) return 0;   /* T-1587: the finish count */
        l.craftCount = cc;
        unsigned int sm = 0u;
        if ((cf & kPrCraftSmith) != 0u && !coopbrec::BrGet4(p, size, &at, &sm)) return 0;   /* T-1558: the smith's uid (0 = none) */
        l.craftSmith = sm;
        l.hasCraft = 1; l.craftFlags = cf; l.craftIn = (int)ci; l.craftInOn = con; l.craftTotal = (int)tot;
    }
    if (factAt != 0)
    {   /* T-1427 fold 1: the town fact (a kind out of range or a bad id refused here or by PieceLiveValid below) */
        unsigned int kind = 0, len = 0;
        if (!coopbrec::BrGet4(p, size, &at, &kind) || kind == 0u || kind > kPrTownFactNowhere) return 0;
        if (kind == kPrTownFactWorld)
        {
            if (!coopbrec::BrGet4(p, size, &at, &len) || len == 0u || len > kPrTownKeyMax || size - at < (size_t)len) return 0;
            l.townSid.assign(p + at, len); at += len;
        }
        l.townFact = kind;
    }
    if (lockAt != 0)
    {   /* the piece's own lock level (out of range refused by PieceLiveValid below) */
        unsigned int lv = 0;
        if (!coopbrec::BrGet4(p, size, &at, &lv)) return 0;
        l.hasLock = 1; l.lockLevel = (lv <= (unsigned int)kPrLiveLockLevelMax) ? (int)lv : -1;
    }
    if (at != size) return 0;
    l.hasPause = (fl & kPrLiveFlagPauseKnown) != 0 ? 1 : 0; l.paused = (fl & kPrLiveFlagPaused) != 0 ? 1 : 0;   /* T-1429 s3 (paused without known: refused by PieceLiveValid) */
    l.have = 1; l.hasPower = (fl & kPrLiveFlagNoPower) != 0 ? 0 : 1; l.on = (fl & kPrLiveFlagOn) != 0 ? 1 : 0; l.gets = (fl & kPrLiveFlagGets) != 0 ? 1 : 0; l.n = (int)n;
    if (!PieceLiveValid(l)) return 0;
    if (out) *out = l;
    return 1;
}

/* T-1192: 1 = the craft lists name the same entries in the same order (product, row record, mode; the progress not compared) */
inline int PieceCraftListSame(const std::vector<PieceCraftEntry>& a, const std::vector<PieceCraftEntry>& b)
{
    if (a.size() != b.size()) return 0;
    for (size_t i = 0; i < a.size(); ++i) if (a[i].sid != b[i].sid || a[i].extra != b[i].extra || a[i].mode != b[i].mode) return 0;
    return 1;
}
/* T-1192: 1 = the craft parts are the same: both not known, or both known with the same switches, repeat, total and list (progress not
   compared here: T-1429 an order's progress is written on its own band, PieceCraftProgDue) */
inline int PieceCraftSameOf(const PieceLive& a, const PieceLive& b)
{
    if ((a.hasCraft != 0) != (b.hasCraft != 0)) return 0;
    if (a.hasCraft == 0) return 1;
    if (a.craftFlags != b.craftFlags || a.craftIn != b.craftIn || a.craftInOn != b.craftInOn || a.craftTotal != b.craftTotal) return 0;
    if (a.craftCount != b.craftCount) return 0;   /* T-1587: a new finish count is a change to write */
    if (a.craftSmith != b.craftSmith) return 0;   /* T-1558: a new smith is a change to write (its known flag is in craftFlags, compared above) */
    return PieceCraftListSame(a.craft, b.craft);
}
inline void PieceCraftClear(PieceLive* l)
{
    if (l == 0) return;
    l->hasCraft = 0; l->craftFlags = 0u; l->craftInOn = 0u; l->craftIn = 0; l->craftTotal = 0; l->craft.clear(); l->craftCount = 0u; l->craftSmith = 0u;
}
/* T-1192: WHAT A GAME DOES WITH A RECORD'S CRAFT PART (build.cpp PwCraftApply). The bench's writer runs its work from its own list - the
   part's one source - and never takes it back (kPcpNone); so is a part not known on either side (here: the bench here unreadable). Any
   other game: its list names the record's carried entries and holds no more of them (here.craftTotal = what it holds) - the progress,
   switches and repeat are written (kPcpKeep); else its list is emptied and made again from the record's entries (kPcpRebuild) */
const int kPcpNone = 0, kPcpKeep = 1, kPcpRebuild = 2;
inline int PieceCraftApplyPlan(int runnerHere, const PieceLive& rec, const PieceLive& here)
{
    if (runnerHere != 0 || rec.hasCraft == 0 || here.hasCraft == 0) return kPcpNone;
    if (here.craftTotal == (int)here.craft.size() && PieceCraftListSame(rec.craft, here.craft) != 0) return kPcpKeep;
    return kPcpRebuild;
}
/* T-1558: WHAT A GAME DOES WITH A RECORD'S SMITH (build.cpp PccSmithApply). The bench's smith hand (+0x4D0) is what the crafting window
   reads for the smith, material costs, predicted result and critical-success chance; only the engine's work step writes it, from its
   worker, and only the game that runs the bench runs that step. The game that runs the bench never takes the record's smith (its own
   step writes the hand, as the engine does) - kPcsNone; so is a part with no craft part or no smith (a record before protocol 222: no
   change). Any other game: the hand names its own character of the record's uid when it has one (kPcsSet), else it is emptied
   (kPcsEmpty: uid 0 = no smith, or no such character on this game) - the field copied as the running game holds it, never cleared
   when work stops */
const int kPcsNone = 0, kPcsSet = 1, kPcsEmpty = 2;
inline int PieceCraftSmithPlan(int runnerHere, const PieceLive& rec, int charHere)
{
    if (runnerHere != 0 || rec.hasCraft == 0 || (rec.craftFlags & kPrCraftSmith) == 0u) return kPcsNone;
    return (rec.craftSmith != 0u && charHere != 0) ? kPcsSet : kPcsEmpty;
}
/* T-1558 review fold 1: the uid a bench whose hand an apply emptied waits for (build.cpp PccSmithWaitNote) - the record's smith when its
   character is not on this game yet, else 0 (no wait: the hand is as the record says) */
inline unsigned int PieceCraftSmithWaitFor(int plan, const PieceLive& rec)
{
    return (plan == kPcsEmpty && rec.craftSmith != 0u) ? rec.craftSmith : 0u;
}
/* T-1558 review fold 1: WHAT A WAITING BENCH DOES when a character comes to this game (build.cpp PccSmithWaitRun): the bench not here
   now, or run by this game now (its own step writes the hand) - the wait is dropped; its character here - the hand names it; else it
   keeps waiting */
const int kPcwKeep = 0, kPcwSet = 1, kPcwDrop = 2;
inline int PieceCraftSmithWaitPlan(int benchHere, int runnerHere, int charHere)
{
    if (benchHere == 0 || runnerHere != 0) return kPcwDrop;
    return charHere != 0 ? kPcwSet : kPcwKeep;
}
/* T-1558 second review fold 1: THE WAITING BENCHES DECIDED NOW (build.cpp PccSmithWaitRun after a character registered here, with
   charHere; PccSmithWaitPrune at a bench record and before a new wait meets the cap, with charHere 0): a bench whose character is on this
   game now, or a bench that no longer resolves here (unloaded or gone - PieceCraftSmithWaitPlan drops its wait); 1 = decided now, 0 =
   it keeps waiting untouched */
inline int PieceCraftSmithWaitDue(int benchHere, int charHere)
{
    return (benchHere == 0 || charHere != 0) ? 1 : 0;
}
/* T-1558 review fold 2: THE SMITH A CRAFT NOTE CARRIES on the game that runs the bench (build.cpp PccSmithAttach). read: the hand read
   (items.cpp CraftSmithRead) - kPcsReadYes: its uid (0 = it names no character); kPcsReadEmpty: the empty hand (type 0xB), which the
   engine's work step never writes - only a game's apply of a record before it ran the bench - and kPcsReadGone as PieceCraftSmithGoneOf
   leaves it: a hand still holding the copy this game's own apply or wait set, a copy that has since gone from this game - so both are
   read as not known, like kPcsReadNo (unreadable): the stored record's smith is carried, or none known when the stored record has
   none. 1 = known (*uid, 0 = none), 0 = not known */
const int kPcsReadNo = 0, kPcsReadYes = 1, kPcsReadEmpty = 2, kPcsReadGone = 3;
inline int PieceCraftSmithNoteOf(int read, unsigned int readUid, const PieceLive& stored, unsigned int* uid)
{
    *uid = 0u;
    if (read == kPcsReadYes) { *uid = readUid; return 1; }
    if (stored.hasCraft == 0 || (stored.craftFlags & kPrCraftSmith) == 0u) return 0;
    *uid = stored.craftSmith;
    return 1;
}
/* T-1558 second review fold 2: A HAND NAMING NO CHARACTER HERE on the game that runs the bench (build.cpp PccSmithAttach). kPcsReadGone
   says only that this game's character lookup found none. handIsApplied 1: the hand still holds the numbers this game's own apply or
   wait last wrote into it (a copy of another game's smith, since gone from this game) - the smith is not known here: kPcsReadGone is
   kept (PieceCraftSmithNoteOf carries the stored record's smith). handIsApplied 0: the hand is one this game's own work step wrote (its
   own worker, since gone) - the plain game's window shows no smith: kPcsReadYes with uid 0. Any other read is returned as it is */
inline int PieceCraftSmithGoneOf(int read, int handIsApplied)
{
    return (read == kPcsReadGone && handIsApplied == 0) ? kPcsReadYes : read;
}
/* T-1192 review fold: the record's craft part with only the entries whose ids are records on this game (known[i] != 0) - what a copy can
   hold, so a missing id is not a difference at every record (the total less the entries left out) */
inline PieceLive PieceCraftKnownOnly(const PieceLive& rec, const std::vector<int>& known)
{
    PieceLive o = rec;
    o.craft.clear();
    int dropped = 0;
    for (size_t i = 0; i < rec.craft.size(); ++i)
    {
        if (i < known.size() && known[i] != 0) o.craft.push_back(rec.craft[i]);
        else ++dropped;
    }
    o.craftTotal = (rec.craftTotal - dropped >= (int)o.craft.size()) ? rec.craftTotal - dropped : (int)o.craft.size();
    return o;
}
/* T-1192: an entry's mode as the bench's save writes it (0x2B8400): 0, 1, any other value 2 */
inline int PieceCraftModeOf(int raw) { return raw == 0 ? 0 : (raw == 1 ? 1 : 2); }
/* 1 = the doors parts are the same: both not known, or both known with the same doors - lock levels and flags equal, health equal
   (eps 1: within kPrLiveEps) */
inline int PieceDoorsSameOf(const PieceLive& a, const PieceLive& b, int eps)
{
    if ((a.hasDoors != 0) != (b.hasDoors != 0)) return 0;
    if (a.hasDoors == 0) return 1;
    if (a.nd != b.nd) return 0;
    for (int i = 0; i < a.nd && i < (int)kPrLiveMaxDoors; ++i)
    {
        if (a.doorLevel[i] != b.doorLevel[i] || a.doorFlags[i] != b.doorFlags[i]) return 0;
        if (eps != 0 ? (std::fabs(a.doorHealth[i] - b.doorHealth[i]) > kPrLiveEps) : (a.doorHealth[i] != b.doorHealth[i])) return 0;
    }
    return 1;
}

/* ---- the record id ---- */
/* any spelling of the prefix counts (file names ignore case); only the lower-case spelling MakePieceRecId makes parses */
inline bool IsPieceRecId(const std::string& id)
{
    static const char kPrefix[] = "piece.";
    if (id.size() < 6) return false;
    for (size_t i = 0; i < 6; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
inline std::string PieceRecIdOf(const std::string& sid, int sx, int sy, long x10, long z10, long y10)
{
    return "piece." + coopbrec::BrLongText((long)sx) + "." + coopbrec::BrLongText((long)sy) + "." + sid + "." + coopbrec::BrLongText(x10)
         + "." + coopbrec::BrLongText(z10) + "." + coopbrec::BrLongText(y10);
}
/* 1 = the id is exactly a spelling MakePieceRecId makes (its parts into the outputs that are not 0); 0 = not a piece record id
   (outputs untouched). The sid field must be the hashed form, '#' + exactly 8 lower-case hex digits. */
inline int PieceRecIdParse(const std::string& id, int* sx, int* sy, std::string* sid, long* x10, long* z10, long* y10)
{
    if (id.size() > kPrIdMax || id.compare(0, 6, "piece.") != 0) return 0;
    size_t at = 6;
    long a = 0, b = 0;
    if (coopbrec::BrParseLong(id, &at, id.size(), 1, &a) == 0 || at >= id.size() || id[at] != '.') return 0;
    ++at;
    if (coopbrec::BrParseLong(id, &at, id.size(), 1, &b) == 0 || at >= id.size() || id[at] != '.') return 0;
    ++at;
    if (a < 0 || a > coopbrec::kBrMaxSector || b < 0 || b > coopbrec::kBrMaxSector) return 0;
    if (id.size() - at < 10) return 0;
    const std::string s = id.substr(at, 9);
    if (poskey::IsHashedSidField(s.c_str()) == 0) return 0;
    at += 9;
    if (id[at] != '.') return 0;
    ++at;
    long x = 0, z = 0, y = 0;
    if (coopbrec::BrParseLong(id, &at, id.size(), 1, &x) == 0 || at >= id.size() || id[at] != '.') return 0;
    ++at;
    if (coopbrec::BrParseLong(id, &at, id.size(), 1, &z) == 0 || at >= id.size() || id[at] != '.') return 0;
    ++at;
    if (coopbrec::BrParseLong(id, &at, id.size(), 1, &y) == 0 || at != id.size()) return 0;
    if (sx) *sx = (int)a;
    if (sy) *sy = (int)b;
    if (sid) *sid = s;
    if (x10) *x10 = x;
    if (z10) *z10 = z;
    if (y10) *y10 = y;
    return 1;
}
/* The record id of the piece a key names: its record name always in the hashed form, its height kept. "" when the key is not a
   position key with a height (no id is ever guessed for it). */
inline std::string MakePieceRecId(const std::string& fullKey)
{
    if (!coopbrec::BrTextOk(fullKey, kPrKeyMax)) return std::string();
    coopbrec::BoxKeyParts k;
    if (coopbrec::BoxKeyParse(fullKey, &k) == 0 || k.haveY == 0) return std::string();
    std::string field = k.sid;
    if (poskey::IsHashedSidField(field.c_str()) == 0)
    {
        char hashed[16];
        int w = poskey::AppendStr(hashed, (int)sizeof hashed, 0, "#");
        w = poskey::AppendHex8(hashed, (int)sizeof hashed, w, poskey::SidHash32(field.c_str()));
        if (w < 0) return std::string();
        field = hashed;
    }
    const std::string id = PieceRecIdOf(field, k.sx, k.sy, k.x10, k.z10, k.y10);
    return PieceRecIdParse(id, 0, 0, 0, 0, 0, 0) != 0 ? id : std::string();
}
/* the piece's world position from its id (tenths of a unit back to units): the position a RECORD carries (the server's gate wants a
   real one). 1 = read, 0 = not a piece record id. */
inline int PieceRecPosOf(const std::string& id, float* x, float* y, float* z)
{
    long x10 = 0, z10 = 0, y10 = 0;
    if (PieceRecIdParse(id, 0, 0, 0, &x10, &z10, &y10) == 0) return 0;
    if (x) *x = (float)x10 / 10.0f;
    if (y) *y = (float)y10 / 10.0f;
    if (z) *z = (float)z10 / 10.0f;
    return 1;
}

/* THE MARK THAT NAMES A GIVE-BACK: a camp's piece that was once taken for a player's went back to its camp. Its record ends with the reason
   'replaced' and this placement number, which no placement ever draws (build.cpp BdNewNonce). 'Replaced' alone does not say it: an upgraded
   wall, what moves with it and a piece filed again under another key end their old key so too, and there the old copy must go. */
const unsigned int kPrPlacementGivenBack = 0xCA3B9ACCu;
inline int PieceGivenBack(unsigned int flags, unsigned int reason, unsigned int placement)
{
    return ((flags & kPrFlagRemoved) != 0 && reason == (unsigned int)coopbuild::kBuildReasonReplaced && placement == kPrPlacementGivenBack) ? 1 : 0;
}

/* ---- validity ---- */
inline bool PrSlotOk(int slot) { return slot >= 0 && slot <= kPrMaxSlot; }
inline bool PieceHeaderValid(const PieceHeader& h)
{
    return (h.format == kPrFormat || (h.format == kPrFormatLive && (h.flags & kPrFlagRemoved) == 0)) && (h.flags & ~kPrFlagsAll) == 0 && PrSlotOk(h.writerSlot) && PrSlotOk(h.ownerSlot) && !MakePieceRecId(h.key).empty()
        && ((h.flags & kPrFlagHanded) == 0 || ((h.flags & kPrFlagSeed) != 0 && (h.flags & kPrFlagRemoved) == 0 && h.ownerSlot != h.writerSlot))   /* T-23: a hand-over seed names another player */
        && ((h.flags & kPrFlagHandOff) == 0 || (h.flags & (kPrFlagSeed | kPrFlagRemoved | kPrFlagHanded)) == 0);   /* T-1459: a hand-off is an update only */
}
/* the body's own test against its header: a removal mark carries one known reason; a live piece a PLACE of the header's key and
   placement number and a STATE of the same key, each decoding whole */
inline bool PieceBodyValid(const PieceHeader& h, const PieceBody& b)
{
    if ((h.flags & kPrFlagRemoved) != 0)
        return b.reason >= (unsigned int)coopbuild::kBuildReasonDismantled && b.reason <= (unsigned int)coopbuild::kBuildReasonReplaced;
    if (b.place.empty() || b.state.empty() || !PieceLiveValid(b.live)) return false;
    coopbuild::BuildMsg m, st;
    if (coopbuild::DecodeBuildSaved(b.place.data(), b.place.size(), &m) != coopbuild::kBuildDecodeOk || m.kind != coopbuild::kBuildPlace) return false;
    if (m.key != h.key || m.nonce != h.placement) return false;
    if (coopbuild::DecodeBuild(b.state.data(), b.state.size(), &st) != coopbuild::kBuildDecodeOk || st.kind != coopbuild::kBuildState) return false;
    return st.key == h.key;
}

/* ---- bytes ---- */
/* The record for header `h` and body `b`, into *out (replaced). false = nothing written (*out emptied): the header is out of range,
   the body is not valid for it, or the record would pass kPrMaxBytes. */
inline bool EncodePieceRecord(std::vector<char>* out, const PieceHeader& h, const PieceBody& b)
{
    if (out == 0) return false;
    out->clear();
    PieceHeader hh = h;
    hh.format = ((hh.flags & kPrFlagRemoved) == 0 && b.live.have != 0) ? kPrFormatLive : kPrFormat;   /* a removal mark never carries LIVE */
    if (!PieceHeaderValid(hh) || !PieceBodyValid(hh, b)) return false;
    std::vector<char> body;
    if ((hh.flags & kPrFlagRemoved) != 0) coopbrec::BrPutU32(&body, b.reason);
    else
    {
        coopbrec::BrPutStr(&body, b.place); coopbrec::BrPutStr(&body, b.state);
        if (hh.format == kPrFormatLive)
        {
            std::vector<char> lv;
            PieceLivePut(&lv, b.live);
            coopbrec::BrPutStr(&body, std::string(lv.begin(), lv.end()));
        }
    }
    std::vector<char> r;
    coopbrec::BrPutU32(&r, kPrMarker);
    coopbrec::BrPutU32(&r, hh.format);
    coopbrec::BrPutU32(&r, hh.generation);
    coopbrec::BrPutU32(&r, (unsigned int)hh.writerSlot);
    coopbrec::BrPutU32(&r, (unsigned int)hh.ownerSlot);
    coopbrec::BrPutStr(&r, hh.key);
    coopbrec::BrPutU32(&r, hh.placement);
    coopbrec::BrPutU32(&r, hh.flags);
    coopbrec::BrPutU32(&r, (unsigned int)body.size());
    if (r.size() + body.size() > (size_t)kPrMaxBytes) return false;
    r.insert(r.end(), body.begin(), body.end());
    out->swap(r);
    return true;
}
/* The header alone (through the body length) - what the world server reads back from a stored record's file, at most
   kPrHeaderMaxBytes bytes. */
inline int DecodePieceHeader(const char* p, size_t size, PieceHeader* out)
{
    if (p == 0) return kPrShort;
    size_t off = 0;
    unsigned int marker = 0;
    PieceHeader h;
    if (!coopbrec::BrGet4(p, size, &off, &marker)) return kPrShort;
    if (marker != kPrMarker) return kPrBadMarker;
    if (!coopbrec::BrGet4(p, size, &off, &h.format)) return kPrShort;
    if (h.format != kPrFormat && h.format != kPrFormatLive) return kPrBadFormat;
    if (!coopbrec::BrGet4(p, size, &off, &h.generation) || !coopbrec::BrGet4(p, size, &off, &h.writerSlot) || !coopbrec::BrGet4(p, size, &off, &h.ownerSlot))
        return kPrShort;
    unsigned int len = 0;
    {
        size_t o = off;
        if (!coopbrec::BrGet4(p, size, &o, &len)) return kPrShort;
        if (len == 0 || len > kPrKeyMax) return kPrBadHeader;
    }
    if (!coopbrec::BrGetStr(p, size, &off, kPrKeyMax, &h.key)) return kPrShort;
    if (!coopbrec::BrGet4(p, size, &off, &h.placement) || !coopbrec::BrGet4(p, size, &off, &h.flags) || !coopbrec::BrGet4(p, size, &off, &h.bodyBytes))
        return kPrShort;
    if (!PieceHeaderValid(h)) return kPrBadHeader;
    if (h.bodyBytes > kPrMaxBytes) return kPrTooBig;
    if (out) *out = h;
    return kPrOk;
}
/* the length of a decoded header (the body starts there) */
inline size_t PieceHeaderBytes(const PieceHeader& h) { return (size_t)kPrFixedBytes + h.key.size() + 12u; }

/* The whole record. kPrOk: *hOut and *bodyOut hold it; anything else: refused, and neither output is touched. */
inline int DecodePieceRecord(const char* p, size_t size, PieceHeader* hOut, PieceBody* bodyOut)
{
    if (p == 0) return kPrShort;
    if (size > (size_t)kPrMaxBytes) return kPrTooBig;
    PieceHeader h;
    const int hr = DecodePieceHeader(p, size, &h);
    if (hr != kPrOk) return hr;
    const size_t off = PieceHeaderBytes(h);
    if (size - off < (size_t)h.bodyBytes) return kPrShort;
    if (size - off > (size_t)h.bodyBytes) return kPrTrailing;
    PieceBody b;
    size_t at = 0;
    const char* q = p + off;
    const size_t n = (size_t)h.bodyBytes;
    if ((h.flags & kPrFlagRemoved) != 0)
    {
        if (!coopbrec::BrGet4(q, n, &at, &b.reason) || at != n) return kPrBadBody;
    }
    else
    {
        if (!coopbrec::BrGetStr(q, n, &at, kPrMaxBytes, &b.place) || !coopbrec::BrGetStr(q, n, &at, kPrMaxBytes, &b.state)) return kPrBadBody;
        if (h.format == kPrFormatLive)
        {   /* the LIVE part: whole and in range */
            std::string lv;
            if (!coopbrec::BrGetStr(q, n, &at, kPrLiveMaxBytes, &lv) || PieceLiveGet(lv.data(), lv.size(), &b.live) == 0) return kPrBadBody;
        }
        if (at != n) return kPrBadBody;
    }
    if (!PieceBodyValid(h, b)) return kPrBadBody;
    if (hOut) *hOut = h;
    if (bodyOut) { bodyOut->place.swap(b.place); bodyOut->state.swap(b.state); bodyOut->reason = b.reason; bodyOut->live = b.live; }
    return kPrOk;
}
inline const char* PieceDecodeWhy(int why)
{
    return why == kPrOk ? "ok" : why == kPrShort ? "cut short" : why == kPrBadMarker ? "not a piece record (wrong marker)"
         : why == kPrBadFormat ? "an unknown format" : why == kPrBadHeader ? "a header out of range"
         : why == kPrBadBody ? "a body that is not one whole PLACE and STATE (with one whole LIVE part in format 2, or one removal reason) for its key"
         : why == kPrTrailing ? "bytes after the body" : why == kPrTooBig ? "larger than the byte cap" : "malformed";
}

/* ---- the world server's rule ---- */
/* May this game write the piece? The box rule: while the piece's owner player's game has the piece's area loaded only that owner may;
   otherwise only the area's holder. */
inline int PieceMayWrite(int senderSlot, int holderSlot, int ownerSlot, int ownerLoaded)
{
    return coopbrec::BoxMayWrite(senderSlot, holderSlot, ownerSlot, ownerLoaded);
}
/* exists: a record of this id is stored; storedGen / storedOwner / storedRemoved: its generation, owner slot and removal mark;
   storedOwnerLoaded: 1 when the stored owner's game has the area loaded; sameBytes: 1 when the write's bytes are exactly the stored
   record's; seed / removed: the write's flags; gen / sentOwner: its generation and owner slot; sentOwnerLoaded: 1 when the owner the
   write names has the area loaded. */
/* An owner's seed is placed only while the owner's game has the area loaded (or is the area's holder), or nobody holds the area -
   the box rule, with an area nobody holds open to its owner */
inline int PieceSeedPlaceOk(int senderSlot, int holderSlot, int ownerSlot, int ownerLoaded)
{
    return (PieceMayWrite(senderSlot, holderSlot, ownerSlot, ownerLoaded) != 0 || holderSlot < 0) ? 1 : 0;
}
/* T-23 (owner 1460 a): A HAND-OVER SEED - the placer's first record of a piece it placed in another player's outpost or house (handed to
   that player at its placement, decision 967 a), naming that player (ownerSlot, never the sender) the owner. Taken while the sender is
   the piece's one writer by the box rule (the owner's game away and the sender the area's holder), while nobody holds the area, or
   while the sender's own game has the area loaded (senderLoaded) - the placement itself, as an owner's own seed is taken while its game
   has the area loaded (PieceSeedPlaceOk); with the owner's game here that is the only road the piece has to it. A piece with no record
   has no other writer; every later write is the one writer's (PieceMayWrite: the owner while its game has the area loaded, else the
   area's holder). */
inline int PieceHandSeedOk(int senderSlot, int holderSlot, int ownerSlot, int ownerLoaded, int senderLoaded)
{
    if (senderSlot < 0 || ownerSlot < 0 || ownerSlot > kPrMaxSlot || ownerSlot == senderSlot) return 0;
    if (PieceMayWrite(senderSlot, holderSlot, ownerSlot, ownerLoaded) != 0 || holderSlot < 0) return 1;
    return senderLoaded != 0 ? 1 : 0;
}
/* T-1459: A HAND-OFF WRITE (kPrFlagHandOff) is taken ahead of the writer rule only when the sender wrote the stored record (storedWriter),
   its generation is the stored one + 1 (nobody wrote since, no gap), the stored record is live and not itself a hand-off (no chains), the
   write is no removal mark and it names the stored owner. 1 = take it */
inline int PieceHandOffOk(int senderSlot, int storedWriter, unsigned int storedGen, int storedRemoved, int storedHandOff, unsigned int gen,
                          int removed, int sentOwner, int storedOwner)
{
    if (senderSlot < 0 || storedWriter != senderSlot) return 0;
    if (storedHandOff != 0 || storedRemoved != 0 || removed != 0) return 0;
    if (storedGen == 0xFFFFFFFFu || gen != storedGen + 1u) return 0;
    return sentOwner == storedOwner ? 1 : 0;
}
/* handed / senderLoaded (T-23): the write is a hand-over seed (kPrFlagHanded); the sender's game has the area loaded. handOff (T-1459): the
   write is a hand-off (kPrFlagHandOff); storedWriter / storedHandOff: the stored record's writer slot (-1 not known) and its hand-off flag */
inline int PieceAcceptRule(int exists, unsigned int storedGen, int storedOwner, int storedOwnerLoaded, int storedRemoved, int sameBytes,
                           int seed, int removed, unsigned int gen, int sentOwner, int sentOwnerLoaded, int senderSlot, int holderSlot,
                           int handed = 0, int senderLoaded = 0, int handOff = 0, int storedWriter = -1, int storedHandOff = 0)
{
    if (exists != 0 && gen == storedGen && sameBytes != 0) return kPrRepeat;   /* the very same bytes again: nothing to write */
    if (seed != 0 && handed != 0)
    {   /* T-23: a hand-over seed - the same placement rules as an owner's seed, the owner another player */
        if (sentOwner == senderSlot || sentOwner < 0 || senderSlot < 0) return kPrRefuseSeedNotOwner;
        if (exists != 0 && storedRemoved == 0) return kPrRefuseSeedExists;
        if (exists != 0 && gen <= storedGen) return kPrRefuseOlder;   /* over a removal mark: a higher generation only */
        return PieceHandSeedOk(senderSlot, holderSlot, sentOwner, sentOwnerLoaded, senderLoaded) != 0 ? kPrAccept : kPrRefuseSeedNotLoaded;
    }
    if (seed != 0)
    {
        if (sentOwner != senderSlot || senderSlot < 0) return kPrRefuseSeedNotOwner;   /* no game seeds another player's piece */
        if (exists == 0) return PieceSeedPlaceOk(senderSlot, holderSlot, sentOwner, sentOwnerLoaded) != 0 ? kPrAccept : kPrRefuseSeedNotLoaded;
        if (storedRemoved == 0) return kPrRefuseSeedExists;
        if (gen <= storedGen) return kPrRefuseOlder;   /* over a removal mark: a higher generation only */
        return PieceSeedPlaceOk(senderSlot, holderSlot, sentOwner, sentOwnerLoaded) != 0 ? kPrAccept : kPrRefuseSeedNotLoaded;
    }
    if (exists == 0) return kPrRefuseNoRecord;
    if (handOff != 0)   /* T-1459: decided before the writer rule - the sender may no longer be the writer */
        return PieceHandOffOk(senderSlot, storedWriter, storedGen, storedRemoved, storedHandOff, gen, removed, sentOwner, storedOwner) != 0 ? kPrAccept : kPrRefuseHandOff;
    if (PieceMayWrite(senderSlot, holderSlot, storedOwner, storedOwnerLoaded) == 0) return kPrRefuseNotWriter;
    if (gen < storedGen) return kPrRefuseOlder;
    if (gen == storedGen) return kPrRefuseSameGen;
    if (storedRemoved != 0 && removed == 0) return kPrRefuseOverRemoval;   /* only a seed (a new placement) replaces a removal mark */
    if (sentOwner != storedOwner && !(holderSlot >= 0 && senderSlot == holderSlot)) return kPrRefuseOwnerChange;
    return kPrAccept;
}
/* A whole write judged: the id must parse, the bytes decode, the header's key name this id's piece and its writer slot be the
   sender's, then PieceAcceptRule. loadedSlots: the slots whose games the area map shows with the piece's area loaded now. *hOut (may
   be 0): the decoded header (left default when the bytes do not decode). kPrAccept: store it; kPrRepeat: taken, nothing to store;
   anything else: refused. storedWriter / storedHandOff (T-1459): the stored record's writer slot (-1 not known) and hand-off flag */
inline int PieceJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int holderSlot, const std::vector<int>& loadedSlots,
                           int exists, unsigned int storedGen, int storedOwner, int storedRemoved, int sameBytes, PieceHeader* hOut,
                           int storedWriter = -1, int storedHandOff = 0)
{
    if (PieceRecIdParse(id, 0, 0, 0, 0, 0, 0) == 0) return kPrRefuseBadId;
    PieceHeader h;
    if (DecodePieceRecord(p, size, &h, 0) != kPrOk) return kPrRefuseUnreadable;
    if (hOut) *hOut = h;
    if (MakePieceRecId(h.key) != id) return kPrRefuseWrongPiece;
    if (senderSlot < 0 || h.writerSlot != senderSlot) return kPrRefuseWriter;
    return PieceAcceptRule(exists, storedGen, storedOwner, coopbrec::BrSlotIn(loadedSlots, storedOwner), storedRemoved, sameBytes,
                           (h.flags & kPrFlagSeed) != 0 ? 1 : 0, (h.flags & kPrFlagRemoved) != 0 ? 1 : 0, h.generation, h.ownerSlot,
                           coopbrec::BrSlotIn(loadedSlots, h.ownerSlot), senderSlot, holderSlot,
                           (h.flags & kPrFlagHanded) != 0 ? 1 : 0, coopbrec::BrSlotIn(loadedSlots, senderSlot),   /* T-23: a hand-over seed, and the sender's own loaded bit */
                           (h.flags & kPrFlagHandOff) != 0 ? 1 : 0, storedWriter, storedHandOff);   /* T-1459: a hand-off write */
}
inline const char* PieceRefuseWhy(int why)
{
    return why == kPrAccept ? "taken"
         : why == kPrRefuseBadId ? "the id is not piece.<sx>.<sy>.<sid>.<x10>.<z10>.<y10>"
         : why == kPrRefuseUnreadable ? "the record's bytes are not a whole piece record"
         : why == kPrRefuseWrongPiece ? "the record's key names another piece than its id"
         : why == kPrRefuseWriter ? "the record's writer slot is not the sending game's"
         : why == kPrRefuseSeedExists ? "a seed, and the piece already has a live record"
         : why == kPrRefuseNoRecord ? "an update, and the piece has no record to update (send a seed)"
         : why == kPrRefuseNotWriter ? "the sending game is not the piece's one writer (its owner while the owner's game has the area loaded, else the area's holder)"
         : why == kPrRefuseOlder ? "its generation is not above the stored record's"
         : why == kPrRefusePosition ? "a position-only update - a piece record is always written whole"
         : why == kPrRefuseOwnerChange ? "it changes the piece's owner, and only the area's holder may"
         : why == kPrRefuseSameGen ? "its generation equals the stored record's and its bytes differ"
         : why == kPrRepeat ? "the very same bytes again (taken, nothing written)"
         : why == kPrRefuseSeedNotOwner ? "a seed that does not name the sending game as the piece's owner"
         : why == kPrRefuseOverRemoval ? "an update over a removal mark - only a new placement's seed replaces it"
         : why == kPrRefuseSeedNotLoaded ? "a seed while another game holds the piece's area and the owner's game does not have it loaded"
         : why == kPrRefuseGone ? "a removal of the record - a piece record is never removed, a removal is a mark"
         : why == kPrRefuseHandOff ? "a hand-off write, and the stored record is not the sending game's own write directly below it (another game wrote since, a gap, a removal mark, a hand-off already, or another owner)"
         : "refused";
}

/* ---- PIECE_REFUSE (kMsgPieceRefuse): {str id | u32 reason | u32 stored generation | u32 sent generation} ---- */
inline std::vector<char> EncodePieceRefuse(const std::string& id, int reason, unsigned int storedGen, unsigned int sentGen)
{
    return coopbrec::EncodeBoxRefuse(id.size() > kPrIdMax ? id.substr(0, kPrIdMax) : id, reason, storedGen, sentGen);
}
/* 1 = read whole (nothing after it); 0 = refused, outputs untouched */
inline int DecodePieceRefuse(const std::vector<char>& b, std::string* id, int* reason, unsigned int* storedGen, unsigned int* sentGen)
{
    return coopbrec::DecodeBoxRefuse(b, id, reason, storedGen, sentGen);
}

/* ---- a game's intake of an arriving record ----
   Kept per id only when the id is one MakePieceRecId makes, the record decodes whole, its key names that very id and its generation
   is not lower than the copy kept (an equal generation replaces it). Anything else is counted by its reason and never kept. */
const int kPiKeep = 0, kPiBadId = 1, kPiUnreadable = 2, kPiWrongPiece = 3, kPiOlder = 4, kPiMax = 4;
inline int PieceIntakeJudge(const std::string& id, const char* p, size_t size, int haveCopy, unsigned int copyGen,
                            PieceHeader* hOut, PieceBody* bodyOut, int* decodeWhy)
{
    if (decodeWhy) *decodeWhy = kPrOk;
    if (PieceRecIdParse(id, 0, 0, 0, 0, 0, 0) == 0) return kPiBadId;
    PieceHeader h;
    PieceBody b;
    const int d = DecodePieceRecord(p, size, &h, &b);
    if (d != kPrOk) { if (decodeWhy) *decodeWhy = d; return kPiUnreadable; }
    if (MakePieceRecId(h.key) != id) return kPiWrongPiece;
    if (hOut) *hOut = h;
    if (haveCopy != 0 && h.generation < copyGen) return kPiOlder;
    if (bodyOut) { bodyOut->place.swap(b.place); bodyOut->state.swap(b.state); bodyOut->reason = b.reason; bodyOut->live = b.live; }
    return kPiKeep;
}
inline const char* PieceIntakeWhy(int why)
{
    return why == kPiKeep ? "kept" : why == kPiBadId ? "the id is not a piece record id" : why == kPiUnreadable ? "the record does not decode"
         : why == kPiWrongPiece ? "the record's key names another piece" : why == kPiOlder ? "older than the kept copy" : "unknown";
}

/* ---- a game's own write ---- */
/* The generation of this game's next write (boxrec.h BoxWriteGen): 1 = no record known - generation 1; 0 = one above the higher of
   the kept record and this game's last write (or the stored generation a refusal named); -1 = no write (cannot go higher). */
inline int PieceWriteGen(int haveKept, unsigned int keptGen, int haveSent, unsigned int sentGen, unsigned int* gen)
{
    return coopbrec::BoxWriteGen(haveKept, keptGen, haveSent, sentGen, gen);
}
/* What a PIECE_REFUSE changes in this game's own write state - it applies nothing to the piece. Older, the same generation with other
   bytes, or a seed where a live record exists: the stored generation is known, the piece is written again above it (kPwrRaise). No
   record to update: written again as a seed (kPwrSeed). Not the writer, or an owner change: written again once the games may read the
   writer alike (kPwrRetry). Any other reason: the mark is dropped (kPwrNone). */
const int kPwrNone = 0, kPwrRaise = 1, kPwrSeed = 2, kPwrRetry = 3;
inline int PieceRefuseNext(int reason, unsigned int storedGen, int* haveSent, unsigned int* sentGen)
{
    if (reason == kPrRefuseOlder || reason == kPrRefuseSameGen || reason == kPrRefuseSeedExists)
    {
        if (*haveSent == 0 || storedGen > *sentGen) *sentGen = storedGen;
        *haveSent = 1;
        return kPwrRaise;
    }
    if (reason == kPrRefuseNoRecord) { *haveSent = 0; *sentGen = 0; return kPwrSeed; }
    if (reason == kPrRefuseOverRemoval)
    {   /* the stored record is a removal mark: the live piece is a new placement, written as a seed above it */
        if (*haveSent == 0 || storedGen > *sentGen) *sentGen = storedGen;
        *haveSent = 1;
        return kPwrRaise;
    }
    if (reason == kPrRefuseSeedNotLoaded)
    {   /* T-23 review fold 1: a seed refused - no live record is stored (a live one is refused as kPrRefuseSeedExists first): none
           (storedGen 0) or a removal mark (storedGen). The next write is a seed again (PieceSeedDecide): with none stored nothing of
           this game's is stored either; over a removal mark it goes above that mark's generation */
        if (storedGen == 0u) { *haveSent = 0; *sentGen = 0; }
        else { if (*haveSent == 0 || storedGen > *sentGen) *sentGen = storedGen; *haveSent = 1; }
        return kPwrRetry;
    }
    if (reason == kPrRefuseNotWriter || reason == kPrRefuseOwnerChange) return kPwrRetry;
    return kPwrNone;
}

/* ---- when a write is due: ONE WRITE PER CHANGE, sent when the change happens (no clock) ---- */
const int kPeNone = 0, kPePlaced = 1, kPeFinished = 2, kPeDestroyed = 3, kPeBroken = 4, kPeRepaired = 5, kPeRemoved = 6, kPeMats = 7,
          kPeHelp = 8, kPeStarted = 9, kPeStopped = 10, kPeProgress = 11, kPeHit = 12, kPeSeed = 13, kPeFirst = 14, kPeAgain = 15, kPeLive = 16, kPeMax = 16;
inline const char* PieceEventName(int e)
{
    static const char* const n[] = { "none", "placed", "finished", "destroyed", "broken", "repaired", "removed", "mats", "help",
                                     "started", "stopped", "progress", "hit", "seed", "first", "again", "live" };
    return (e >= 0 && e <= kPeMax) ? n[e] : "unknown";
}
/* the tenth of the piece's needed work that progress has reached, 0..10 (a hair of rounding counts as reached) */
inline int PieceTenthOf(float progress, float needed)
{
    double t = (double)progress / (double)needed * 10.0 + 1e-4;
    if (!(t > 0.0)) return 0;
    if (t >= 10.0) return 10;
    return (int)std::floor(t);
}
/* 1 = a write is due. Every event but progress is a change by itself; progress is a change when it crosses a tenth of needed (0.1,
   0.2 .. of needed) - a smaller step is not written. A piece with no needed amount (0 or not a number) changes with any progress. */
inline int PieceWriteDue(float oldProgress, float newProgress, float needed, int event)
{
    if (event != kPeProgress) return (event > kPeNone && event <= kPeMax) ? 1 : 0;
    if (newProgress == oldProgress) return 0;
    if (!(needed > 0.0f) || !coopbuild::BuildFloatOk(needed) || !coopbuild::BuildFloatOk(oldProgress) || !coopbuild::BuildFloatOk(newProgress)) return 1;
    return PieceTenthOf(oldProgress, needed) != PieceTenthOf(newProgress, needed) ? 1 : 0;
}

/* ---- what a game knows the world server stores of a piece ----
   The world server never sends a game its own writes back, so a game's kept copy can lag what the server stores of the game's own
   writes. Each write taken (RECORD_SEQ) and each refusal's word teaches the stored record's generation and whether it is a removal
   mark; the newest of that and the kept copy decides seed or update. */
struct PieceSrvView { int have; unsigned int gen; int removed; PieceSrvView() : have(0), gen(0), removed(0) {} };
/* this game's write of generation gen (a removal mark or not) is stored: it is the stored record unless a newer one is known */
inline void PieceTakenNote(PieceSrvView* v, unsigned int gen, int removed)
{
    if (v == 0 || (v->have != 0 && gen < v->gen)) return;
    v->have = 1; v->gen = gen; v->removed = removed != 0 ? 1 : 0;
}
/* what a refusal says is stored: a live record (a seed where one exists), a removal mark (an update over one), no record, or only a
   generation (older / the same generation: whether it is a removal mark stays as known) */
inline void PieceRefuseLearn(int reason, unsigned int storedGen, PieceSrvView* v)
{
    if (v == 0) return;
    if (reason == kPrRefuseSeedExists) { v->have = 1; v->gen = storedGen; v->removed = 0; }
    else if (reason == kPrRefuseOverRemoval) { v->have = 1; v->gen = storedGen; v->removed = 1; }
    else if (reason == kPrRefuseNoRecord) { v->have = 0; v->gen = 0; v->removed = 0; }
    else if (reason == kPrRefuseSeedNotLoaded)
    {   /* T-23 review fold 1: a refused seed - none stored (storedGen 0), else a removal mark at storedGen */
        if (storedGen == 0u) { v->have = 0; v->gen = 0; v->removed = 0; }
        else if (v->have == 0 || storedGen >= v->gen) { v->have = 1; v->gen = storedGen; v->removed = 1; }
    }
    else if (reason == kPrRefuseOlder || reason == kPrRefuseSameGen)
    {
        if (v->have == 0) v->removed = 0;
        if (v->have == 0 || storedGen > v->gen) v->gen = storedGen;
        v->have = 1;
    }
}
/* 1 = an own live piece's next write is a seed: the newest stored record known (the kept copy, or the server view when its
   generation is higher) is a removal mark (a new placement over it), or none is known and this game has sent nothing */
inline int PieceSeedDecide(int haveKept, unsigned int keptGen, int keptRemoved, int haveSrv, unsigned int srvGen, int srvRemoved, int haveSent)
{
    int have = 0, removed = 0;
    if (haveKept != 0) { have = 1; removed = keptRemoved; }
    if (haveSrv != 0 && (have == 0 || srvGen > keptGen)) { have = 1; removed = srvRemoved; }
    if (have == 0) return haveSent != 0 ? 0 : 1;
    return removed != 0 ? 1 : 0;
}
/* 1 = the first look in this world at an own piece writes nothing (only its snapshot): the kept copy is the newest stored record
   known, live, this game's, WRITTEN by this game, and its body is the piece's own row byte for byte. T-1347: a stored record another
   game wrote (a hand-over seed, or a piece written while its owner was away) is written once by the owner even when the body is the
   same - a helper takes its starting help number from the owner's record (the record road), and the owner becomes the writer */
inline int PieceFirstLookSkip(int event, int haveKept, int keptRemoved, int keptNewest, int keptOwnerMine, int keptWriterMine, int sameBody)
{
    return (event == kPeFirst && haveKept != 0 && keptRemoved == 0 && keptNewest != 0 && keptOwnerMine != 0 && keptWriterMine != 0 && sameBody != 0) ? 1 : 0;
}
/* BUILD STOPPED: 1 = an own piece whose progress moved since its last write in this world is written - asked when its area unloads
   here (PieceStopMoment; no clock) */
inline int PieceStoppedDue(int snapHave, float snapProgress, float progress)
{
    return (snapHave != 0 && progress != snapProgress) ? 1 : 0;
}
/* 1 = a write of this event ends 'the build is moving' (the next progress is 'started'); a progress step, a start, a material
   delivery, a helper confirmation mid-build or a write sent again after a link loss does not */
inline int PieceEventEndsMoving(int event)
{
    return (event == kPeProgress || event == kPeStarted || event == kPeMats || event == kPeHelp || event == kPeAgain || event == kPeLive) ? 0 : 1;
}
/* a write refused as not the writer's (or a seed while another game holds the area) is tried again on a new area map only when this
   game reads itself the writer then (its next change tries it too) */
inline int PieceRetryDue(int newMap, int writerNow) { return (newMap != 0 && writerNow != 0) ? 1 : 0; }
/* the moments 'build stopped' is asked: 1 = written at this moment. The piece's area unloading here is the build stopping; a game
   save is not - the build goes on, and a stop and a start would be written for no change. T-1429: the leave save (the session ends -
   EXIT GAME, leave, the host gone) is a stop as an unload is (kPsmLeave). */
const int kPsmUnload = 0, kPsmSave = 1, kPsmLeave = 2;
inline int PieceStopMoment(int moment) { return (moment == kPsmUnload || moment == kPsmLeave) ? 1 : 0; }
/* another player's piece written here as its writer: only over its kept record when that is live and no removal mark at or above
   its generation is known (a refusal's word) - a write over a removal mark is refused at every hit */
inline int PieceHolderBaseOk(int haveKept, unsigned int keptGen, int keptRemoved, int haveSrv, unsigned int srvGen, int srvRemoved)
{
    if (haveKept == 0 || keptRemoved != 0) return 0;
    return (haveSrv != 0 && srvRemoved != 0 && srvGen >= keptGen) ? 0 : 1;
}
/* another player's piece written here: 1 = the write's STATE part comes from the newest write this game sent (newestGen, newestRemoved:
   the last in the unanswered list) - a write carrying a hit's state is unanswered (flyHit, PieceFlyHit) and that newest write is a live
   record above the kept one. The newest write carries the hit's state or one made from it; the kept record's is the state before the
   hit, and a write taken after the hit's would put the hit back. 0 = from the kept record. */
inline int PieceHolderStateFromFly(int flyHit, int newestRemoved, unsigned int newestGen, unsigned int keptGen)
{
    return (flyHit != 0 && newestRemoved == 0 && newestGen > keptGen) ? 1 : 0;
}

/* ---- the answers to a game's own writes ----
   Each write a game sent and has no answer for is remembered with its generation, whether it is a removal mark, and the stamp it
   was sent with. RECORD_SEQ (taken) carries that stamp back and no generation; PIECE_REFUSE names the generation. One piece's
   answers come in the order its writes were sent, so a write older than the one answered gets no answer (the world server
   answers a repeat of the stored record with nothing) and is dropped with it. A link loss drops them all, with what the game
   knew the server stores: the old link's answers never come, and the next link's feed sends the stored record again. */
/* hit: the write is another player's piece's and carries this game's state after a hit (sent again after a link loss only while
   such a write is unanswered - PieceFlyHit) */
/* carry: a hit's state carried from a write dropped at the cap (carryGen / carryStamp: the newest such dropped write), answered by that
   write's own late answer (PieceFlyCarryAnswered) */
struct PieceFly
{
    unsigned int gen; int removed; long long stamp; int hit;
    int carry; unsigned int carryGen; long long carryStamp;
    unsigned int placement;   /* the placement the write names (0 none known) */
    PieceFly() : gen(0), removed(0), stamp(0), hit(0), carry(0), carryGen(0), carryStamp(0), placement(0) {}
};
const size_t kPieceFlyCap = 16u;   /* unanswered writes remembered per piece (the oldest is dropped past it) */
inline void PieceFlyAdd(std::vector<PieceFly>* f, unsigned int gen, int removed, long long stamp, int hit = 0, unsigned int placement = 0u)
{
    if (f == 0) return;
    PieceFly e; e.gen = gen; e.removed = removed != 0 ? 1 : 0; e.stamp = stamp; e.hit = hit != 0 ? 1 : 0; e.placement = placement;
    if (f->size() >= kPieceFlyCap)
    {   /* the oldest goes; a hit's state it carried (its own or one carried to it) stays in flight on the next oldest, which names the
           dropped write so that write's own answer, arriving after it left the list, still lets the state go */
        const PieceFly old = f->front();
        f->erase(f->begin());
        if (old.hit != 0 || old.carry != 0)
        {
            PieceFly& to = f->empty() ? e : f->front();
            to.carry = 1; to.carryGen = old.gen; to.carryStamp = old.stamp;
        }
    }
    f->push_back(e);
}
/* 1 = an unanswered write carries a hit's state: the state after the hit is the one to send again if the link drops now. A hit's write
   answered (taken or refused) leaves the list, so a later LIVE-only write never sends that old state over a repair made since */
inline int PieceFlyHit(const std::vector<PieceFly>& f)
{
    for (size_t i = 0; i < f.size(); ++i) if (f[i].hit != 0 || f[i].carry != 0) return 1;
    return 0;
}
/* an answer that matched no write in the list (PieceFlyTaken / PieceFlyRefused) answers a write dropped at the cap: a hit's state carried
   from a dropped write at or below the answered one is answered with it, so a repair made since is never overwritten by the old hit
   after a link loss. A taken answer names its stamp (the carried write's own; a stamp is a second, so a dropped write of that same
   second counts as it), a refusal its generation (below every write still listed). */
inline void PieceFlyCarryAnswered(std::vector<PieceFly>* f, int byStamp, long long stamp, unsigned int gen)
{
    if (f == 0 || f->empty()) return;
    const unsigned int oldest = f->front().gen;
    for (size_t i = 0; i < f->size(); ++i)
    {
        PieceFly& e = (*f)[i];
        if (e.carry == 0) continue;
        const int answered = (byStamp != 0) ? (e.carryStamp == stamp ? 1 : 0) : ((gen >= e.carryGen && gen < oldest) ? 1 : 0);
        if (answered != 0) { e.carry = 0; e.carryGen = 0u; e.carryStamp = 0; }
    }
}
/* RECORD_SEQ: the oldest unanswered write sent with this stamp is stored (an answer with no stamp: the oldest write); it and every
   older write are dropped. 1 = a write matched; 0 = none (the view is left alone). */
inline int PieceFlyTaken(std::vector<PieceFly>* f, int hasStamp, long long stamp, PieceSrvView* v)
{
    if (f == 0 || f->empty()) return 0;
    size_t k = 0;
    if (hasStamp != 0)
    {
        while (k < f->size() && (*f)[k].stamp != stamp) ++k;
        if (k == f->size()) { PieceFlyCarryAnswered(f, 1, stamp, 0u); return 0; }   /* a dropped write's answer */
    }
    PieceTakenNote(v, (*f)[k].gen, (*f)[k].removed);
    f->erase(f->begin(), f->begin() + (std::vector<PieceFly>::difference_type)(k + 1));
    return 1;
}
/* T-1615 re-check fold B: the refused write (generation sentGen) is a removal mark still in flight. 1 = it is */
inline int PieceFlyRemovalRefused(const std::vector<PieceFly>& f, unsigned int sentGen)
{
    for (size_t i = 0; i < f.size(); ++i) if (f[i].gen == sentGen && f[i].removed != 0) return 1;
    return 0;
}
/* PIECE_REFUSE: the refused write (the generation it names) and every older write are dropped. 1 = a write matched. */
inline int PieceFlyRefused(std::vector<PieceFly>* f, unsigned int sentGen)
{
    if (f == 0) return 0;
    size_t k = 0;
    while (k < f->size() && (*f)[k].gen != sentGen) ++k;
    if (k == f->size()) { PieceFlyCarryAnswered(f, 0, 0, sentGen); return 0; }   /* a dropped write's answer */
    f->erase(f->begin(), f->begin() + (std::vector<PieceFly>::difference_type)(k + 1));
    return 1;
}
/* the world-server link went down or came up: no unanswered write is answered any more, and the stored record is learned again.
   1 = a write was unanswered - it may be lost with the link, so the piece is written again once with its current state (kPeAgain);
   the list is empty afterwards, so the next link change does not mark it again */
inline int PieceFlyLinkLost(std::vector<PieceFly>* f, PieceSrvView* v)
{
    const int lost = (f != 0 && !f->empty()) ? 1 : 0;
    if (f != 0) f->clear();
    if (v != 0) *v = PieceSrvView();
    return lost;
}
/* an own piece: this game is its writer while the piece's area is loaded here; a refused seed may also go while nobody holds the area */
inline int PieceOwnerWriterNow(int areaLoadedHere, int seedWait, int holderSlot)
{
    return (areaLoadedHere != 0 || (seedWait != 0 && holderSlot < 0)) ? 1 : 0;
}

/* ---- fold 3 (T1506): THE ONE WRITER QUESTION, answered alike by the game and the world server ----
   The world server's answer (PieceJudgeWrite -> PieceAcceptRule): a seed - the sender names itself the owner and PieceSeedPlaceOk
   holds (the owner with the area loaded, or the area's holder, or nobody holds the area); an update or a removal mark - PieceMayWrite
   (the owner while the owner's game has the area loaded, else only the area's holder). "Loaded" is the world server's reading: a
   loaded report from that game naming the area within kGraceSec (store_main.cpp PieceLoadedSlots). The game asks the very same rule
   with its own answers to those inputs - for its own piece, the loaded report it SENT (never the engine's active list, which runs
   ahead of the report through a load freeze). */
const double kPieceReportGraceSec = 10.0;   /* store_main.cpp kGraceSec: a game's loaded report counts this long there */
const double kPieceReportMarginSec = 2.0;   /* read this much shorter here: the write reaches the world server after it is sent */
/* 1 = the world server reads this game as having the area loaded: the area was in a loaded report this game sent reportAgeSec ago
   (< 0 = never), inside the server's window less the margin. The report leaves here before the server stamps it, so its age here is
   never below its age there. */
inline int PieceReportLoaded(double reportAgeSec)
{
    return (reportAgeSec >= 0.0 && reportAgeSec <= kPieceReportGraceSec - kPieceReportMarginSec) ? 1 : 0;
}
/* 1 = the game in mySlot is the piece's one writer now, for a write of this kind. ownerSlot: the owner the write names (for an
   update, the stored record's owner); ownerLoaded: the owner's game has the area loaded (for this game's own piece: its own sent
   report, PieceReportLoaded); holderSlot: the area map's holder (-1 nobody or not known). */
inline int PieceWriterRule(int mySlot, int ownerSlot, int seed, int ownerLoaded, int holderSlot)
{
    if (mySlot < 0) return 0;
    if (seed != 0) return (ownerSlot == mySlot && PieceSeedPlaceOk(mySlot, holderSlot, ownerSlot, ownerLoaded) != 0) ? 1 : 0;
    return PieceMayWrite(mySlot, holderSlot, ownerSlot, ownerLoaded);
}
/* THE SEND GATE - every write of a marked piece, the first and any again, asks it. writerNow: PieceWriterRule now; *lastAnswer: the
   answer the last time it was asked (updated here); *edgeWait: a write was refused as not the writer's and the piece has not changed
   since (a new change clears it). kPsgHold: not the writer - the change is held (the piece stays marked; its latest state is what is
   written); kPsgSend: write now; kPsgWaitEdge: refused while this game read itself the writer, and the answer has not turned from no to
   yes since - nothing is sent until it does, or the piece changes again (no write again on a clock or on each area map). */
const int kPsgHold = 0, kPsgSend = 1, kPsgWaitEdge = 2;
inline int PieceSendGate(int writerNow, int* lastAnswer, int* edgeWait)
{
    const int was = *lastAnswer;
    *lastAnswer = writerNow != 0 ? 1 : 0;
    if (writerNow == 0) return kPsgHold;
    if (*edgeWait != 0)
    {
        if (was != 0) return kPsgWaitEdge;
        *edgeWait = 0;   /* the answer turned from no to yes: the held write goes, once */
    }
    return kPsgSend;
}
/* a write refused as not the writer's was not stored: the next write uses its generation again rather than one above it - unless a
   later write was sent meanwhile, or the refused generation is not above the stored one (the next write then goes above that) */
inline void PieceRetryGen(int haveSent, unsigned int* sentGen, unsigned int refusedGen, unsigned int storedGen)
{
    if (haveSent != 0 && *sentGen == refusedGen && refusedGen > storedGen && refusedGen > 0u) *sentGen = refusedGen - 1u;
}
/* ---- fold 4 (review): the inputs mirrored exactly, and turns only from events ---- */
/* no area map on this link: the holder is not known - never read as 'nobody holds it' (PieceSeedPlaceOk's holderSlot < 0) */
const int kPieceHolderUnknown = 0x7FFFFFFF;
/* T-23: the hand-over seed's send gate - the world server's PieceHandSeedOk over this game's own answers (myLoaded: the loaded report this
   game sent, PieceReportLoaded) */
inline int PieceHandSeedWriterRule(int mySlot, int ownerSlot, int ownerLoaded, int myLoaded, int holderSlot)
{
    return PieceHandSeedOk(mySlot, holderSlot, ownerSlot, ownerLoaded, myLoaded);
}
/* T-23 review fold 5: A HAND-OVER THAT OUTLIVES A RELOAD. A piece this game placed in another player's outpost and handed to that
   player keeps a 'handed here' bit on its copy-list row in pp.build (coopbuild::BuildCopyRec::handed) until the world server is SEEN
   to hold a record of that placement. Asked on each drain for every such row (a registry of these rows - never a sweep) from the real
   fact: the world server's record of the piece's key, read only once the area's record list is complete. rowHere: 0 no registry row
   at the key, 1 this game's hand-over copy row (handed 1), 2 any other row (the owner's PLACE made a copy here, or an own piece).
   haveRecord / recRemoved / recPlacement: the newest stored record this game knows (kept, or the world server's answer to its own
   write); nonce: the row's placement (0 = unknown). livePiece: the save's piece found at the key. */
const int kPhlWait = 0;      /* nothing known yet (the area's list is not complete, or its piece not found yet): asked again */
const int kPhlLanded = 1;    /* the world server holds this placement's record (live, or its removal): the bit is cleared */
const int kPhlOther = 2;     /* another road owns the key now (the owner's copy, an own piece): the bit is cleared */
const int kPhlSession = 3;   /* this game's own hand-over row is here: its hand-over seed road writes it; watched until it lands */
const int kPhlRemake = 4;    /* after a reload: no record of the placement - the hand-over row is made again and its seed written */
inline int PieceHandLoadChoice(int rowHere, int listDone, int haveRecord, int recRemoved, unsigned int recPlacement, unsigned int nonce, int livePiece)
{
    if (rowHere == 2) return kPhlOther;
    if (listDone == 0) return kPhlWait;
    /* a live record, or a removal mark of THIS placement (or of a placement not known - this row's, or the mark's: a remover whose row
       carries placement 0, e.g. an adopted copy): the hand-over landed - never seeded again over a removal (that would bring back a
       piece its owner took down) */
    if (haveRecord != 0 && (recRemoved == 0 || nonce == 0u || recPlacement == 0u || recPlacement == nonce)) return kPhlLanded;
    if (rowHere == 1) return kPhlSession;
    return livePiece != 0 ? kPhlRemake : kPhlWait;
}
/* T-23: the game a helper's work on another player's piece goes to - the piece's one writer: its owner while the owner's game has the
   area loaded (ownerLoaded: the area map's bit), else the area's holder; the owner when no holder is known (nobody, or the unknown mark):
   the work then waits for the owner's game, as before */
inline int PieceWriterSlotOf(int ownerSlot, int ownerLoaded, int holderSlot)
{
    if (ownerLoaded != 0 || holderSlot < 0 || holderSlot == kPieceHolderUnknown) return ownerSlot;
    return holderSlot;
}
/* T-1615 (owner 2131): the owner a removal mark names - this game for its own piece (rmOwner -1), the piece's owner for another player's
   piece this game writes and took down (a team member's dismantle while the owner's game is away: the world server takes it from the
   area's holder, PieceAcceptRule; the owner's game takes its own piece down on its return) */
inline int PieceRemovalOwner(int rmOwner, int mySlot) { return rmOwner >= 0 ? rmOwner : mySlot; }
/* T-23: another player's piece this game writes (its owner's game away): its state after a build step is written at a change a player
   notices - progress crossing a tenth of needed (PieceWriteDue), finished, ruined - and at the first step noted (haveLast 0) */
inline int PieceWorkWriteDue(int haveLast, float lastP, int lastC, int lastD, float p, int c, int d, float needed)
{
    if (haveLast == 0 || c != lastC || d != lastD) return 1;
    return PieceWriteDue(lastP, p, needed, kPeProgress);
}
/* T-23 review fold 4: the writer's work noted between those changes (owed 1: a build step on this game's copy since its last work
   write) is written when the piece's area unloads here (PieceStopMoment), as an own piece's BUILD STOPPED - so a writer that leaves
   loses none of it. copyRow: another player's piece this game holds a copy of; gone: removed or dismantled since */
inline int PieceWorkFlushDue(int moment, int owed, int copyRow, int gone)
{
    return (PieceStopMoment(moment) != 0 && owed != 0 && copyRow != 0 && gone == 0) ? 1 : 0;
}
/* T-23 review fold 4: 1 = that flush goes with no piece here to ask the box rule (its area unloaded: flush 1, piece 0) - the world
   server's writer rule judges it (PcrWriterNow first, as for any write) */
inline int PieceWorkFlushNoPiece(int flush, int pieceHere)
{
    return (flush != 0 && pieceHere == 0) ? 1 : 0;
}
/* T-23 re-check fold: 1 = the writer's owed work (owed 1) is still this game's to flush - writerNow: the world server's writer rule over
   the newest area map (PieceWriterRule; no piece asked, as at the unload flush). 0 once this game is no longer the writer (the owner's
   game came back while the area stays loaded here): the owed work is dropped as a LIVE change is (the owner's game writes the record
   from its own looks), never flushed at a later unload over what the owner wrote meanwhile */
inline int PieceWorkOweKeep(int owed, int writerNow)
{
    return (owed != 0 && writerNow != 0) ? 1 : 0;
}
/* the owner an update is judged against on the world server is the STORED record's (PieceJudgeWrite's storedOwner): the kept copy's
   when it is the newest stored record this game knows, else this game's own taken write (itself). Not known here: a record another
   game wrote after the newest one this game was fed. */
inline int PieceUpdateOwner(int mySlot, int haveKept, unsigned int keptGen, int keptOwner, int haveSrv, unsigned int srvGen)
{
    if (haveKept != 0 && keptOwner >= 0 && (haveSrv == 0 || keptGen >= srvGen)) return keptOwner;
    return mySlot;
}
/* a refusal as not the writer: the two sides disagreed, so this game's answer is NO from here - the next real turn to yes (read
   from an area map newer than the refusal, PieceConfirmReady) writes it once */
inline void PieceRefusedAsWriter(int* lastAnswer, int* edgeWait) { *lastAnswer = 0; *edgeWait = 1; }
/* after a refusal the answer is confirmed only from an area map that arrived after it AND whose inputs for the piece - the holder
   and the judged owner's loaded bit - differ from those saved at the refusal (fold 5 (re-check)): the same inputs were already
   refused, so only a real change counts (the piece changing, or a write of it taken, ends the wait elsewhere). No counter, no clock. */
inline int PieceConfirmReady(unsigned int mapSeqNow, unsigned int mapSeqAtRefusal, int holderNow, int bitNow, int holderAtRefusal, int bitAtRefusal)
{
    if (mapSeqNow == mapSeqAtRefusal) return 0;
    return (holderNow != holderAtRefusal || bitNow != bitAtRefusal) ? 1 : 0;
}
/* a held (or in-flight) piece of an area is asked again only on an EVENT: a new area map, or a loaded report the world server takes
   that names the area (areaReportSeq: the number of the last report naming it). Time passing is no event. */
inline int PieceHeldRecheckDue(unsigned int mapSeq, unsigned int mapSeqSeen, unsigned int areaReportSeq, unsigned int reportSeqSeen)
{
    return (mapSeq != mapSeqSeen || areaReportSeq > reportSeqSeen) ? 1 : 0;
}
/* a piece stays on its area's watch list while a held change waits for an event, or a write of it is unanswered (its writer answer
   is tracked meanwhile) */
inline int PieceWatchKeep(int marked, int waitEvent, int inFlight) { return ((marked != 0 && waitEvent != 0) || inFlight != 0) ? 1 : 0; }

/* ---- the first records of an existing world ----
   The owner's game seeds a record for each of its own live pieces that has none once the area's record list is complete; a lone game
   writes nothing; no game seeds another player's piece (its copy is the stale view); a removed piece is not seeded. */
const int kPsSeed = 0, kPsLone = 1, kPsNotOwn = 2, kPsRemoved = 3, kPsHasRecord = 4, kPsWait = 5;
inline int PieceSeedChoice(int own, int copy, int removed, int haveKept, int haveSent, int listDone, int lone)
{
    if (lone != 0) return kPsLone;
    if (own == 0 || copy != 0) return kPsNotOwn;
    if (removed != 0) return kPsRemoved;
    if (haveKept != 0 || haveSent != 0) return kPsHasRecord;
    if (listDone == 0) return kPsWait;
    return kPsSeed;
}

/* ---- reading the records: THE APPLY ----
   Once a piece's area is loaded here AND the world server has said the area's record list is complete, each kept record of the area
   is applied (and each record that arrives while the area stays loaded): for a piece's existence, its build state and its removal
   the record wins over the area snapshot and the game's own save. No record leaves the piece as loaded (never a removal). */
const unsigned int kGameProtocolRecordFeed = 173u;   /* the game-to-game protocol from which these three facts travel only in the records */
const unsigned int kGameProtocolLiveRecord = 174u;   /* the game-to-game protocol from which a player's power piece's live values travel only in its record (no POWER_STATE) */
const unsigned int kGameProtocolLiveBar = 175u;      /* T-1047 step 2b: the game-to-game protocol from which a player's power piece's production bar and work state travel in its record (no MINE_STATE for it) */
const unsigned int kGameProtocolDoors = 176u;        /* the game-to-game protocol from which a HIT names a door of its piece, or asks the piece's writer to add a door's repair */
const int kPaWait = 0, kPaMake = 1, kPaState = 2, kPaRemove = 3, kPaReown = 4, kPaNone = 5, kPaUnreadable = 6, kPaMax = 6;
inline const char* PieceApplyName(int a)
{
    static const char* const n[] = { "wait", "made", "state", "removed", "reowned", "none", "unreadable" };
    return (a >= 0 && a <= kPaMax) ? n[a] : "unknown";
}
/* areaLoaded: the area is loaded and walked here; listDone: its record list is complete; haveRecord / recordOk: a record is kept and
   decodes whole; removed: it is a removal mark; present: 1 the piece stands here (found at its key), 0 it does not, -1 not known (the
   make and remove roads search again before they act); pending: a placement of the key waits on the make road; ownerRight: the
   standing piece's owner is the record's; sameState: the standing piece already shows the record's state; samePlacement: the
   standing piece is the placement the removal mark ends (a different placement number = rebuilt since, left standing) */
inline int PieceApplyChoice(int areaLoaded, int listDone, int haveRecord, int recordOk, int removed, int present, int pending, int ownerRight,
                            int sameState, int samePlacement)
{
    if (areaLoaded == 0 || listDone == 0) return kPaWait;
    if (haveRecord == 0) return kPaNone;          /* no record: left as loaded - never a removal */
    if (recordOk == 0) return kPaUnreadable;      /* nothing is done with a record that does not read */
    if (removed != 0)
    {
        if (present == 1) return samePlacement != 0 ? kPaRemove : kPaNone;
        return (present < 0 || pending != 0) ? kPaRemove : kPaNone;   /* nothing stands or waits: nothing to take down */
    }
    if (present != 1) return pending != 0 ? kPaNone : kPaMake;   /* a placement (or re-make) of the key already waits: never a second one */
    if (ownerRight == 0) return kPaReown;
    return sameState != 0 ? kPaNone : kPaState;   /* only a real difference goes to a road */
}
/* 1 = the standing piece shows the record's state: complete, destroyed and broken alike, progress within a thousandth of needed, and
   the same delivered materials (materials not read here = not known to be the same) */
inline int PieceStateSame(float recP, float recN, int recC, int recD, int recB, int recNm, const float* recM,
                          float liveP, float liveN, int liveC, int liveD, int liveB, int liveNm, const float* liveM)
{
    if ((recC != 0) != (liveC != 0) || (recD != 0) != (liveD != 0) || (recB != 0) != (liveB != 0)) return 0;
    const float big = recN > liveN ? recN : liveN;
    const float tol = 0.001f * (big > 1.0f ? big : 1.0f);
    if (std::fabs(recP - liveP) > tol) return 0;
    if (liveNm < 0 || recNm != liveNm) return 0;
    for (int i = 0; i < recNm; ++i) if (recM == 0 || liveM == 0 || std::fabs(recM[i] - liveM[i]) > 0.001f) return 0;
    return 1;
}
/* 1 = an own piece's first look in this world writes nothing because a kept record outranks the save: one the area's holder wrote (its
   state is being applied), or a removal mark of this very placement (the piece is being taken down) - never a seed or a first-look
   update over it. Later real changes are written as usual. */
inline int PieceFirstLookYield(int event, int haveKept, int keptWriterMine, int keptRemoved, int samePlacement)
{
    if (event != kPeFirst || haveKept == 0) return 0;
    if (keptRemoved != 0) return samePlacement != 0 ? 1 : 0;
    return keptWriterMine == 0 ? 1 : 0;
}
/* the record's state is written onto every standing or made piece, a finished one included (its delivered materials); its build
   progress only onto an unfinished one - a finished piece's progress is its own (a wall's health) and is never written from here */
inline int PieceApplyStateGoes(int present, int made) { return (present == 1 || made != 0) ? 1 : 0; }
inline int PieceApplyProgressGoes(int recordComplete, int liveComplete) { return (recordComplete == 0 && liveComplete == 0) ? 1 : 0; }
/* an own pp.build row at a world load: a lone game lays it at once (unchanged); online it is held until its area's record list is
   complete, then its record decides - a live record makes the piece from the record (kPpFromRecord), a removal mark drops the row
   (kPpDrop), no record lays the row (kPpLay; the piece then seeds its record). A row whose key makes no record id is laid. */
const int kPpLay = 0, kPpHold = 1, kPpFromRecord = 2, kPpDrop = 3;
inline int PiecePpRowChoice(int lone, int haveId, int listDone, int haveRecord, int recordRemoved)
{
    if (lone != 0 || haveId == 0) return kPpLay;
    if (listDone == 0) return kPpHold;
    if (haveRecord == 0) return kPpLay;
    return recordRemoved != 0 ? kPpDrop : kPpFromRecord;
}

/* PcaApplyOne's inputs. present: an own piece - its current own row (the area's walk registered every own piece standing there);
   another player's piece with a copy row, or with none under a removal mark - the lookup of its key (found 1, a complete empty answer 0,
   else -1); otherwise -1 (the make road searches before it makes) */
inline int PieceApplyPresent(int own, int ownRow, int copyRow, int removed, int lookFound, int lookNone)
{
    if (own != 0) return ownRow != 0 ? 1 : 0;
    if (copyRow != 0 || removed != 0) return lookFound != 0 ? 1 : (lookNone != 0 ? 0 : -1);
    return -1;
}
/* is the standing (or waiting) piece the placement a removal mark ends? An own piece only when both placement numbers are known and
   equal (it is taken down by this game's engine); another player's piece unless both are known and differ (its REMOVE road checks again) */
/* T-1587 LOW-3 (manager ruling: stable ids per object; owner "the server always wins"): a removal mark over a standing piece whose
   placement it does not name. An own piece with both numbers known and different is another object (a later rebuild) the server holds no
   record of: shared as a piece with no record - its PLACE + STATE owed and a seed written over the mark (PieceSeedDecide) - never
   removed (kRmoShare). An own piece with a number not known is left (kRmoUnknown): a scan-registered own row carries placement 0 until
   its pp.build PLACE gives it back (buildwire.h BuildOwnNonceRestore), current copies included. Another player's piece: left (kRmoLeft) */
const int kRmoLeft = 0, kRmoShare = 1, kRmoUnknown = 2;
inline int PieceRemovalOtherAct(int own, unsigned int recPlacement, unsigned int livePlacement)
{
    if (own == 0) return kRmoLeft;
    if (recPlacement == 0u || livePlacement == 0u) return kRmoUnknown;
    return (recPlacement != livePlacement) ? kRmoShare : kRmoLeft;
}
inline int PieceApplySamePlacement(int own, unsigned int recPlacement, unsigned int livePlacement)
{
    if (own != 0) return (recPlacement != 0u && livePlacement != 0u && recPlacement == livePlacement) ? 1 : 0;
    return (recPlacement == 0u || livePlacement == 0u || recPlacement == livePlacement) ? 1 : 0;
}
/* THE PLACEMENTS THIS GAME TOOK DOWN at one piece record id whose removal the world server has not confirmed, oldest first. A removal handed
   to a dying link is lost: the next link lists the piece as standing, and it must not be made again from that record. By the placement number:
   a piece placed there later, by this player or another, is another one. A record with no number (0: a piece read from the save, never
   placed through this mod) is older than every numbered one - each placement draws a number - so any take-down there covers it. */
const size_t kPieceTookCap = 16;
inline int PieceTookHas(const std::vector<unsigned int>& took, unsigned int placement)
{
    if (placement == 0u) return took.empty() ? 0 : 1;
    for (size_t i = 0; i < took.size(); ++i) if (took[i] == placement) return 1;
    return 0;
}
inline void PieceTookNote(std::vector<unsigned int>* took, unsigned int placement)
{
    if (PieceTookHas(*took, placement) != 0) return;
    if (took->size() >= kPieceTookCap) took->erase(took->begin());
    took->push_back(placement);
}
/* the world server stores a record of the id (removed: a removal mark) of `placement`: what was taken down before it is confirmed - and that
   placement too when the record is its removal mark. A live record of a placement taken down here confirms nothing about it, one with no number nothing at all. 1 = changed */
inline int PieceTookStored(std::vector<unsigned int>* took, int removed, unsigned int placement)
{
    if (removed == 0 && placement == 0u) return 0;
    size_t n = 0;
    while (n < took->size() && (*took)[n] != placement) ++n;   /* a mark with no number ends the take-down with none and what is older, all of them where every one has a number */
    if (removed != 0 && n < took->size()) ++n;
    if (n == 0) return 0;
    took->erase(took->begin(), took->begin() + (std::ptrdiff_t)n);
    return 1;
}
/* 1 = an own record's make is not done: it shows a placement taken down here. ownRow 1: a later piece of this player is known to stand there
   (its look may not have finished) - the make's own steps decide, and that piece's owed write is never turned into a removal */
inline int PieceTookNoMake(int own, int choice, int ownRow, const std::vector<unsigned int>& took, unsigned int recPlacement)
{
    return (own != 0 && choice == kPaMake && ownRow == 0 && PieceTookHas(took, recPlacement) != 0) ? 1 : 0;
}
/* the placement an own removal mark names. What the world server holds when it gets there is the newest write still unanswered (writes arrive
   in order), else the kept record of this player (keptLive); a piece standing there by that and taken down here too is the one the other
   games have - a later one built and taken down before any write of it went is known to nobody. Else the last one taken down (nonce) */
inline unsigned int PieceMarkPlacement(const std::vector<unsigned int>& took, const std::vector<PieceFly>& fly, int keptLive, unsigned int keptPlacement, unsigned int nonce)
{
    const int live = fly.empty() ? keptLive : (fly.back().removed != 0 ? 0 : 1);
    const unsigned int held = fly.empty() ? keptPlacement : fly.back().placement;
    return (live != 0 && PieceTookHas(took, held) != 0) ? held : nonce;
}
/* T-1620 (F2633): this game's own live piece at a key whose write state still owes (or wrote) a removal mark - 1 = the piece standing
   there now is a NEW placement (its placement number is not the one the removal mark ends: an upgrade's cancel or a re-upgrade re-keys
   the piece onto a key removed earlier), so its record is written as a placement (a seed), not the removal mark again. 0 = unchanged:
   another player's piece, a row taken down, no removal owed, the same placement, or either placement number unknown (0). */
inline int PieceOwnPlacedAgain(int own, int rowLive, int markRemoved, unsigned int markPlacement, unsigned int livePlacement)
{
    if (own == 0 || rowLive == 0 || markRemoved == 0) return 0;
    if (markPlacement == 0u || livePlacement == 0u) return 0;
    return (markPlacement != livePlacement) ? 1 : 0;
}
/* a held pp.build row's last word: a live record whose body does not decode lays the row (nothing could be made from it); a removal
   mark of another (or an unknown) placement lays it too - only the row of the very placement it ends is retired */
inline int PiecePpRowFinal(int choice, int bodyOk, int samePlacement)
{
    if (choice == kPpFromRecord && bodyOk == 0) return kPpLay;
    if (choice == kPpDrop && samePlacement == 0) return kPpLay;
    return choice;
}

/* THE OWN-PIECE STATE RULE (owner decision 1067 a). ahead: the record is ahead of the standing piece - more progress, or finished while
   the piece is not (a finished piece is never behind a record). */
inline int PieceRecordAhead(float recProgress, int recComplete, float liveProgress, int liveComplete, float needed)
{
    if (liveComplete != 0) return 0;
    if (recComplete != 0) return 1;
    const float tol = 0.001f * (needed > 1.0f ? needed : 1.0f);
    return (recProgress > liveProgress + tol) ? 1 : 0;
}
/* an own standing piece: the area holder's record is written whole where it differs; this game's own record at the area's first apply
   since the world loaded wherever it differs - ahead, behind or tied (owner 2074 "the server always wins", superseding decision 1067's
   'only where ahead'; T-1587) - its progress / finished part, the save's materials kept (the save rolled the inventory back: no item is
   duplicated). After a reconnect in the same world the live piece wins (its newer state is written by the normal change road). */
const int kPoNone = 0, kPoWhole = 1, kPoOwnKeepMats = 2;
/* an apply is its area's first since the world loaded (areaFirst: the area not yet applied on this load), or carries that flag (carried: a
   piece no apply met with a row - T-1587 PcaLookAgainNow - keeps it whenever its record is applied, the area's own apply included) */
inline int PieceApplyFresh(int areaFirst, int carried) { return (areaFirst != 0 || carried != 0) ? 1 : 0; }
inline int PieceOwnStateRule(int writerMine, int firstAfterLoad, int stateSame)
{
    if (writerMine == 0) return stateSame != 0 ? kPoNone : kPoWhole;
    if (firstAfterLoad == 0 || stateSame != 0) return kPoNone;
    return kPoOwnKeepMats;
}
/* the first look also yields to this game's own record (owner 2074, T-1587: whether or not it is ahead of the save - the apply lays it) */
inline int PieceFirstLookYieldOwn(int event, int haveKept, int keptWriterMine, int keptRemoved, int samePlacement)
{
    if (PieceFirstLookYield(event, haveKept, keptWriterMine, keptRemoved, samePlacement) != 0) return 1;
    return (event == kPeFirst && haveKept != 0 && keptRemoved == 0 && keptWriterMine != 0) ? 1 : 0;
}

/* THE SEEN GENERATION: per piece, the highest generation this game applied or wrote in this world. Every apply but an area's first
   since the world loaded takes only a record above it - a reconnect's feed re-sends records this game is already past. */
inline unsigned int PieceSeenGenNote(unsigned int seen, unsigned int gen) { return gen > seen ? gen : seen; }
inline int PieceSeenGenSkip(int firstAfterLoad, int haveSeen, unsigned int seenGen, unsigned int recGen)
{
    return (firstAfterLoad == 0 && haveSeen != 0 && recGen <= seenGen) ? 1 : 0;
}

/* the seen generation (kept only while the piece's area stays loaded here) skips only a state on a present piece: a missing piece is
   made and a removal mark over a present piece removes it whatever was seen */
inline int PieceSeenGenChoice(int choice, int seenSkip) { return (seenSkip != 0 && choice == kPaState) ? kPaNone : choice; }

/* a seen generation counts only within the load of its area it was noted in (each load of an area is counted, link or not) */
inline int PieceSeenGenValid(int haveSeen, unsigned int seenLoad, unsigned int loadNow) { return (haveSeen != 0 && seenLoad == loadNow) ? 1 : 0; }
/* a record that finds a placement of its key waiting is noted as seen only when the waiting entry now carries its state */
inline int PieceWaitNoteSeen(int carriedUpdated) { return carriedUpdated != 0 ? 1 : 0; }

/* ---- this game's own records, and an own piece made from its record ----
   The world server never sends a game its own writes back: the write an accept (RECORD_SEQ) answers - PieceFlyTaken's own match, the
   one with its stamp, else the oldest - is this game's own record of the piece, kept like an arriving one. -1 = no write matches. */
inline int PieceFlyMatch(const std::vector<PieceFly>& f, int hasStamp, long long stamp)
{
    if (f.empty()) return -1;
    if (hasStamp == 0) return 0;
    for (size_t k = 0; k < f.size(); ++k) if (f[k].stamp == stamp) return (int)k;
    return -1;
}
/* present, with an own piece looked up too: its row outlives an area unload, so a reloaded area that lacks the piece reads 0 (made from
   its record) - found 1, a complete empty answer 0, else -1 (the restore road searches again before it makes) */
inline int PieceApplyPresentLive(int own, int ownRow, int copyRow, int removed, int lookFound, int lookNone)
{
    if (own != 0) return ownRow == 0 ? 0 : (lookFound != 0 ? 1 : (lookNone != 0 ? 0 : -1));
    return PieceApplyPresent(own, ownRow, copyRow, removed, lookFound, lookNone);
}
/* an own piece made from its record (decision 1067; owner 2074 "the server always wins", T-1587: the record's state whether or not it is
   ahead of the row). At the area's first apply after a world load the player's items came back from the mod's own continuous records
   (pp.squad), the same kind of snapshot as the piece's pp.build row: with that row at hand the record gives its progress / finished part
   with the row's materials (kPmRecordSaveMats); own rows read and none for the piece (placed and gone within the write gap - its materials left the inventory snapshot
   too): the record whole (kPmRecord). Own rows not read (own records off, or the row record unreadable): the items came from the game
   save - the record's progress / state with no materials, so no item is doubled (kPmRecordNoMats). A reload in the same session (no
   world load since the write): the record whole */
const int kPmRecord = 0, kPmRecordSaveMats = 1, kPmRecordNoMats = 3;   /* 2 (the save's state) retired by T-1587 */
inline int PieceOwnMakeMats(int firstAfterLoad, int rowsRead, int haveSaveRow)
{
    if (firstAfterLoad == 0) return kPmRecord;
    if (rowsRead == 0) return kPmRecordNoMats;
    return (haveSaveRow == 0) ? kPmRecord : kPmRecordSaveMats;
}
/* the held pp.build row is the piece's when its key matches - unless both placement numbers are known and differ (an older row carries
   no number: it is still the piece's row, and its materials are the snapshot's) */
inline int PieceHeldRowMatches(const std::string& rowKey, const std::string& key, unsigned int rowPlacement, unsigned int recPlacement)
{
    if (key.empty() || rowKey != key) return 0;
    return (rowPlacement != 0u && recPlacement != 0u && rowPlacement != recPlacement) ? 0 : 1;
}
/* why a make is asked again, and the event that asks it: own rows not handed yet - the restore point; an unfinished live search - the
   area's next walk (an arriving record of the piece asks it too) */
const int kPlNone = 0, kPlSearch = 1, kPlRows = 2;
const int kPlEvEdge = 1, kPlEvWalk = 2;
inline int PieceLookWhy(int present, int rowsState) { return rowsState < 0 ? kPlRows : (present < 0 ? kPlSearch : kPlNone); }
inline int PieceLookDue(int why, int ev) { return ((why == kPlRows && ev == kPlEvEdge) || (why == kPlSearch && ev == kPlEvWalk)) ? 1 : 0; }
/* an unfinished live search asks its area for one more walk (the walk's end asks the make again), at most kPieceLookRewalkMax times
   for one waiting make: a walk that moves is already walked again by the zone scan itself, so a search still unfinished after that
   many finished walks is not the area still loading - the make then waits for its record's next arrival or the area's next load */
const int kPieceLookRewalkMax = 3;
inline int PieceLookRewalk(int why, int rewalks) { return (why == kPlSearch && rewalks < kPieceLookRewalkMax) ? 1 : 0; }
/* a make on a live search that did not finish (present -1), or at a world load whose own rows are not handed yet (rowsState -1): not
   made on a guess - asked again */
inline int PieceApplyLookUnknown(int own, int choice, int present, int rowsState)
{   /* this game's own pieces only: another player's -1 means "not looked up here" and its placement road searches before it makes */
    if (own == 0) return 0;
    return (choice == kPaMake && (present < 0 || rowsState < 0)) ? 1 : 0;
}
/* an own record's state done on the STATE road: 1 = it landed - the piece is marked for a look (its first look when no baseline is
   booked); 2 = dropped - no look (the piece's old state would be written over a newer record); 0 = another game's copy */
inline int PieceStateDoneNote(int ownRec, int landed) { return ownRec == 0 ? 0 : (landed != 0 ? 1 : 2); }
/* T-1587 (T3390): an own FINISHED piece's record state lays the record's broken flag as well as its materials (the engine's setBroken,
   vt+0x310) - its progress stays its own; a wall keeps its own flag, as on the copy road. 1 = set the flag */
inline int PieceOwnFinishedBrokenGoes(int wall, int liveBroken, int recBroken) { return (wall == 0 && (liveBroken != 0) != (recBroken != 0)) ? 1 : 0; }
/* ... and it has landed only when the materials were written and the piece's flag reads the record's (a wall's is its own): a lay that
   did not take is no first look - the piece's old state is never written over its record from here */
inline int PieceOwnFinishedLanded(int matsOk, int wall, int liveBroken, int recBroken)
{
    if (matsOk == 0) return 0;
    return (wall != 0 || (liveBroken != 0) == (recBroken != 0)) ? 1 : 0;
}
/* kPmRecordNoMats on a record's STATE: every carried material written as 0, progress and the finished part kept */
inline void PieceOwnMakeNoMats(coopbuild::BuildMsg* st)
{
    for (unsigned int i = 0; i < coopbuild::kBuildMaxMats; ++i) st->mats[i] = 0.0f;
}
/* the state of a piece made from its record goes on the STATE road (every kind, walls included); a restore from the save keeps its own
   write - a WALL rebuilt from its build-list row takes the row's state on the STATE road too (T-1408 fold 4, F1256 check: it got no
   progress at all; the STATE road writes a wall the wall's way - an own record's share, a group through its lead) */
const int kMsStateRoad = 0, kMsInline = 1, kMsNone = 2;
inline int PieceMadeStateRoad(int fromRecord, int hasState, int wall)
{
    if (hasState == 0) return kMsNone;
    if (fromRecord != 0 || wall != 0) return kMsStateRoad;
    return kMsInline;
}
/* T-1408: an own piece's state is not written out (its pp.build row, its piece record) while a shared record NEWER than its value is still
   to be applied over it here - the save is not the primary source (owner ruling) - and every hold ends on a real event, never 'never'.
   linked: a world server's link with this game's slot known (no slot: nothing is applied on this link, nothing held); areaLoaded: the
   piece's area is loaded here (its leaving ends the hold - a queued own STATE is dropped then, applied again at the next load);
   newerQueued: a record's STATE of the piece, or of any piece of its wall group, waits on the STATE list with a stamp not below the
   group's live stamp - it may still win (coopbuild::BuildGroupStampMayWin; its apply or drop ends the hold); areaApplied: the area's record list is complete
   on this link (the world server's AREA_DONE names every area, those with no record too - recordfeed.h kFeedAreaDone). The owner's own
   group step is OWED while such a record waits (coopbuild::BuildGroupStepWhat), so its new work never outruns a record still to apply.
   A removed piece is never held (its removal mark is not asked). 1 = held */
inline int PieceOwnRowHold(int linked, int areaLoaded, int newerQueued, int areaApplied)
{
    if (linked == 0 || areaLoaded == 0) return 0;
    if (newerQueued != 0) return 1;
    return areaApplied == 0 ? 1 : 0;
}
/* the first look yields only while the apply it waits for is still to come or still running (the area not applied yet, or a state,
   placement or removal of the piece queued): afterwards it books its baseline from the piece itself and writes where it differs */
inline int PieceFirstLookYieldPending(int yieldWanted, int areaApplied, int applyQueued)
{
    return (yieldWanted != 0 && (areaApplied == 0 || applyQueued != 0)) ? 1 : 0;
}

/* ---- THE LIVE PART: a power piece's own values, ONE WRITE PER CHANGE (no clock) ---- */
/* the band a value is in against full, of `bands` bands (under 1 counts as 1): 0 empty, 1..bands its parts, bands + 1 full (a full of 0
   or not a number counts as 1) - reaching full or empty is a band of its own. T-1047 step 2b: the battery and the stocks have
   kPieceLiveBatteryBands (PieceLiveBand); a production bar (full 1) its worked or idle count (PieceLiveBarBands) */
inline int PieceLiveBandOf(float v, float full, int bands)
{
    if (bands < 1) bands = 1;
    if (!(full > 0.0f) || !(full <= kPrLiveValueLimit)) full = 1.0f;
    if (!(v > kPrLiveEps)) return 0;
    if ((double)v >= (double)full * (1.0 - 1e-6)) return bands + 1;
    int b = 1 + (int)std::floor((double)v / (double)full * (double)bands);
    if (b > bands) b = bands;
    if (b < 1) b = 1;
    return b;
}
inline int PieceLiveBand(float v, float full) { return PieceLiveBandOf(v, full, kPieceLiveBatteryBands); }
/* 1 = v has left the band s was written in, by the band rule WITH HYSTERESIS: reaching empty or full from another band counts at once;
   any other move counts only once v is half a band (a fortieth of full) past the written band's edges - a level hovering on an edge,
   or a battery at full under a flickering load, writes nothing. Leaving full or empty takes the same half-band margin, and a value
   written at full leaves it as the top twentieth does (below full less one and a half twentieths), so a refilled stock's first fall
   out of full costs no write of its own. */
inline int PieceLiveBandLeftOf(float s, float v, float full, int bands)
{
    if (bands < 1) bands = 1;
    if (!(full > 0.0f) || !(full <= kPrLiveValueLimit)) full = 1.0f;
    const int bs = PieceLiveBandOf(s, full, bands), bv = PieceLiveBandOf(v, full, bands);
    if (bs == bv) return 0;
    if (bv == 0 || bv == bands + 1) return 1;   /* reached empty or full */
    const double w = (double)full / (double)bands, x = (double)v;
    double lo = 0.0, hi = 0.0;   /* the written band's edges (empty: 0 to 0) */
    if (bs >= bands) { lo = w * (double)(bands - 1); hi = (double)full; }
    else if (bs >= 1) { lo = w * (double)(bs - 1); hi = w * (double)bs; }
    return (x < lo - 0.5 * w || x >= hi + 0.5 * w) ? 1 : 0;
}
inline int PieceLiveBandLeft(float s, float v, float full) { return PieceLiveBandLeftOf(s, v, full, kPieceLiveBatteryBands); }
/* T-1047 step 2b: the production bar's band count - fine (kPieceLiveBarBandsWorked) while a worker worked the machine in the MINE_STATE
   window (farm.cpp MineWorkedRecently), else coarse (kPieceLiveBarBandsIdle) */
inline int PieceLiveBarBands(int worked) { return worked != 0 ? kPieceLiveBarBandsWorked : kPieceLiveBarBandsIdle; }
/* T-1429 (H-T1429-machineprog, F1721): A BENCH ORDER'S PROGRESS ON ITS OWN BAND. Before, a change of an order's progress alone was never
   written (it rode the next write), so a crafting bench's work could lag its record by a whole order. Now each carried order whose
   progress (the engine's 0..1 - its current order slot is open while below 1.0 - the T1884 crash read; Inferred for the list entry) left its written band of kPieceLiveCraftBands (full 1; empty
   and full at once, any other band half a band past its edge - PieceLiveBandLeftOf) is a change. Both lists must name the same orders
   (PieceCraftSameOf, asked first); a part not known on either side is no progress change. */
const int kPieceLiveCraftBands = 20;
inline int PieceCraftProgDue(const PieceLive& sent, const PieceLive& now)
{
    if (sent.hasCraft == 0 || now.hasCraft == 0) return 0;
    const size_t n = (sent.craft.size() < now.craft.size()) ? sent.craft.size() : now.craft.size();
    for (size_t i = 0; i < n; ++i)
        if (PieceLiveBandLeftOf(sent.craft[i].prog, now.craft[i].prog, 1.0f, kPieceLiveCraftBands) != 0) return 1;
    return 0;
}
/* 1 = now is a change to write against what was written (sent): the switch or gets battery changed; the town grid's on-battery flag
   flipped (sentGrid / nowGrid -1 = not read); the battery left its written band of its capacity (PieceLiveBandLeft: full and empty at
   once, any other band half a band past its edge); the number of input records changed; a stock rose (a fuel item taken), reached 0,
   or left its written band of its peak the same way (peak[i]: the stock's value at its last rise; 0 = not known, full 1). Nothing
   known now (no power values: hasPower 0): no write; nothing written yet (or a write without power values): a write. */
inline int PieceLiveDue(const PieceLive& sent, const float* peak, float capacity, int sentGrid, const PieceLive& now, int nowGrid,
                        int barBands = kPieceLiveBarBandsIdle, unsigned int stateHeldMs = kPieceLiveStateHoldMs)
{
    if (now.have == 0 || now.hasPower == 0) return 0;
    if (sent.have == 0 || sent.hasPower == 0) return 1;
    if (now.hasCraft != 0 && PieceCraftSameOf(sent, now) == 0) return 1;   /* T-1192: a bench's list, switches or repeat changed */
    if (now.hasCraft != 0 && PieceCraftProgDue(sent, now) != 0) return 1;  /* T-1429: an order's progress left its written band */
    if ((sent.on != 0) != (now.on != 0) || (sent.gets != 0) != (now.gets != 0)) return 1;
    if (sentGrid >= 0 && nowGrid >= 0 && (sentGrid != 0) != (nowGrid != 0)) return 1;
    if (now.hasBar != 0)
    {   /* T-1047 step 2b: the bar known now - its first known value, a work state change, or the bar leaving its written band of barBands
           (full 1; empty - an item made - and full at once, any other band half a band past its edge). A bar not known now writes nothing.
           T-1047 step 2b review fold 2: a work state change only once now.state has held kPieceLiveStateHoldMs (stateHeldMs: how long it
           has, PieceLiveStateHeld) - a flapping state writes nothing of its own */
        if (sent.hasBar == 0) return 1;
        if (sent.state != now.state && stateHeldMs >= kPieceLiveStateHoldMs) return 1;
        if (PieceLiveBandLeftOf(sent.bar, now.bar, 1.0f, barBands) != 0) return 1;
    }
    if (PieceLiveBandLeft(sent.battery, now.battery, capacity) != 0) return 1;
    if (sent.n != now.n) return 1;
    for (int i = 0; i < now.n && i < (int)kPrLiveMaxStocks; ++i)
    {
        const float s = sent.stock[i], v = now.stock[i];
        if (v - s > kPrLiveEps) return 1;
        if (!(v > kPrLiveEps) && s > kPrLiveEps) return 1;
        const float full = (peak != 0) ? peak[i] : 0.0f;
        if (PieceLiveBandLeft(s, v, full) != 0) return 1;
    }
    return 0;
}
/* each stock's peak after a write of now over prev: a stock new, risen, or with no peak takes its value; one that fell keeps its peak */
inline void PieceLivePeakNote(float* peak, const PieceLive& prev, const PieceLive& now)
{
    for (int i = 0; i < (int)kPrLiveMaxStocks; ++i)
    {
        if (i >= now.n) { peak[i] = 0.0f; continue; }
        if (prev.have == 0 || prev.hasPower == 0 || i >= prev.n || now.stock[i] - prev.stock[i] > kPrLiveEps || !(peak[i] > kPrLiveEps)) peak[i] = now.stock[i];
    }
}
/* 1 = both known and the same within kPrLiveEps (not known is never the same) */
inline int PieceLiveSame(const PieceLive& a, const PieceLive& b)
{
    if (a.have == 0 || b.have == 0) return 0;
    if ((a.hasPower != 0) != (b.hasPower != 0)) return 0;   /* the power values known on one side only */
    if ((a.on != 0) != (b.on != 0) || (a.gets != 0) != (b.gets != 0) || a.n != b.n) return 0;
    if (std::fabs(a.battery - b.battery) > kPrLiveEps) return 0;
    for (int i = 0; i < a.n && i < (int)kPrLiveMaxStocks; ++i) if (std::fabs(a.stock[i] - b.stock[i]) > kPrLiveEps) return 0;
    if ((a.hasBar != 0) != (b.hasBar != 0)) return 0;   /* T-1047 step 2b: the bar known on one side only */
    if (a.hasBar != 0 && (a.state != b.state || std::fabs(a.bar - b.bar) > kPrLiveEps)) return 0;
    if (PieceDoorsSameOf(a, b, 1) == 0) return 0;   /* the doors known on one side only, or different */
    if (PieceCraftSameOf(a, b) == 0) return 0;      /* T-1192: a bench's craft part known on one side only, or different */
    return 1;
}
/* 1 = exactly the same LIVE part (both not known counts as the same) - the bytes a record would carry */
inline int PieceLiveEqual(const PieceLive& a, const PieceLive& b)
{
    if ((a.have != 0) != (b.have != 0)) return 0;
    if (a.have == 0) return 1;
    if ((a.hasPower != 0) != (b.hasPower != 0)) return 0;
    if (a.on != b.on || a.gets != b.gets || a.n != b.n || a.battery != b.battery) return 0;
    for (int i = 0; i < a.n && i < (int)kPrLiveMaxStocks; ++i) if (a.stock[i] != b.stock[i]) return 0;
    if ((a.hasBar != 0) != (b.hasBar != 0)) return 0;   /* T-1047 step 2b */
    if (a.hasBar != 0 && (a.bar != b.bar || a.state != b.state)) return 0;
    if (PieceDoorsSameOf(a, b, 0) == 0) return 0;
    if ((a.hasFarm != 0) != (b.hasFarm != 0)) return 0;   /* a player farm's crop */
    if (a.hasFarm != 0 && (a.farmGrowth != b.farmGrowth || a.farmDeath != b.farmDeath || a.farmStart != b.farmStart || a.farmHarvested != b.farmHarvested)) return 0;
    if (PieceCraftSameOf(a, b) == 0) return 0;   /* T-1192: a bench's craft part, its progress exactly */
    for (size_t i = 0; a.hasCraft != 0 && i < a.craft.size(); ++i) if (a.craft[i].prog != b.craft[i].prog) return 0;
    return 1;
}
/* THE WRITER SIDE, at each power look. engineHere: this game runs the piece's engine steps (items.cpp ProdWriterDecide) - only it notes
   the values (another game puts its own changes back and asks); the record's one writer is still the send gate's (PieceWriterRule), so a
   mark this game may not write is held there. areaApplied 0: the area's records are not applied here yet - what is noted is forgotten
   (the record outranks the area save's values; its apply writes them first). buildBooked 0: an own piece whose first build look is not
   booked yet - nothing is marked (that first look writes the record whole, the LIVE part with it). No baseline yet: booked from the kept
   record when it holds LIVE values the band rule finds no change from, else marked. Then marked when the band rule finds a change since
   the last write (dueSnap) and since the last mark (dueMarked: a mark that was not written is made again only on a new change), and
   nothing is marked already (a marked write carries the latest values). */
const int kPlnNone = 0, kPlnForget = 1, kPlnBook = 2, kPlnMark = 3;
inline int PieceLiveNoteChoice(int engineHere, int areaApplied, int buildBooked, int haveSnap, int keptLive, int dueKept, int dueSnap, int dueMarked, int marked)
{
    if (engineHere == 0) return kPlnNone;
    if (areaApplied == 0) return kPlnForget;
    if (haveSnap == 0 && keptLive != 0 && dueKept == 0) return kPlnBook;
    if (buildBooked == 0 || marked != 0 || dueMarked == 0) return kPlnNone;
    if (haveSnap != 0 && dueSnap == 0) return kPlnNone;
    return kPlnMark;
}
/* THE APPLY SIDE: a record's LIVE part onto the piece - written now where it stands (kPlaNow; the engine writes only where it differs),
   owed to the piece a make brings (kPlaOwe), or nothing: a removal mark, an unreadable body, no power values (format 1, or a doors-only LIVE part: not known, never
   "off"), a generation this game is already past (seenSkip), or this game's own write while the area stayed loaded since the world
   loaded (the live piece is newer). A LIVE-only difference applies whatever the build state choice is. */
const int kPlaNone = 0, kPlaNow = 1, kPlaOwe = 2;
inline int PieceLiveApplyChoice(int removed, int bodyOk, int haveLive, int seenSkip, int writerMine, int firstAfterLoad, int choice)
{
    if (removed != 0 || bodyOk == 0 || haveLive == 0 || seenSkip != 0) return kPlaNone;   /* haveLive: the part carries power values */
    if (writerMine != 0 && firstAfterLoad == 0) return kPlaNone;
    if (choice == kPaUnreadable || choice == kPaRemove) return kPlaNone;
    return choice == kPaMake ? kPlaOwe : kPlaNow;
}
/* A PIECE'S OWN LOCK LEVEL (flag bit 11). The engine rolls it once, when the piece is made, from the OWNING faction's lock values
   (UseableStuff 0x2A08C0 -> Faction::getRandomLockLevel 0x29D820), so only the owner's own piece holds the real level: a copy made under a
   stand-in faction rolls its own (0 from a blank faction record). Carried for a cage only (a chest's lock is its box record's).
   THE WRITE: what a write of the piece carries - the stored record's level once it is known (nothing changes it after the make; a new
   placement starts from a removal mark, which carries none), else the owner's own cage's level read now, else nothing (another game's
   copy never supplies it). */
const int kPlkNone = 0, kPlkKept = 1, kPlkLive = 2;
inline int PieceLockSource(int keptKnown, int ownPiece, int cage, int liveRead, int ownFact)
{
    if (keptKnown != 0) return kPlkKept;
    return (ownPiece != 0 && cage != 0 && liveRead != 0 && ownFact != 0) ? kPlkLive : kPlkNone;   /* ownFact 0: the area file laid a level the owner has no own fact for */
}
/* THE FIRST SIGHT on the owner's game: a stored record of its own standing cage that does not know the level yet (written before the level
   was carried) is written again by its writer, once, so the level reaches every game. 1 = mark one write */
inline int PieceLockMarkRule(int ownPiece, int writerHere, int removed, int keptKnown, int cage, int liveRead, int ownFact, int marked)
{
    return (ownPiece != 0 && writerHere != 0 && removed == 0 && keptKnown == 0 && cage != 0 && liveRead != 0 && ownFact != 0 && marked == 0) ? 1 : 0;
}
/* THE AREA FILE'S LAY of a cage's own lock (the kept lay, written by whichever game held the area - a copy's level when another player's
   game saved it). Once the record knows the level, the record's is laid over it (kPkkRecord). Before that, on the owner's own cage the
   level the cage held just before the lay (the engine's load of the owner's piece, or its constructor's roll under the owning faction)
   is the owner's own fact: it is put back where the lay changed it (kPkkRestore). None above 0 (kPkkNoFact): the level stays NOT KNOWN
   for this cage - the area file's level is never stored as the owner's. Another game's copy: nothing (kPkkNone) */
const int kPkkNone = 0, kPkkRecord = 1, kPkkSame = 2, kPkkRestore = 3, kPkkNoFact = 4;
inline int PieceLockKeptLayRule(int keptKnown, int ownPiece, int cage, int preLevel, int laidLevel)
{
    if (keptKnown != 0) return kPkkRecord;
    if (ownPiece == 0 || cage == 0) return kPkkNone;
    if (preLevel <= 0) return kPkkNoFact;
    return (preLevel == laidLevel) ? kPkkSame : kPkkRestore;
}
/* THE LAY, on the piece standing here (the record's apply chose to lay its LIVE part - PieceLiveApplyChoice): the record's level written
   where the piece's lock differs. kPllNoLock: not known, the piece no cage, or it has no lock - nothing written */
const int kPllNoLock = 0, kPllSame = 1, kPllWrite = 2;
inline int PieceLockLayRule(int keptKnown, int cage, int lockHere, int liveLevel, int keptLevel)
{
    if (keptKnown == 0 || cage == 0 || lockHere == 0) return kPllNoLock;
    return (liveLevel == keptLevel) ? kPllSame : kPllWrite;
}
/* THE APPLY SIDE'S STATE of a player's piece. landed = the area's records are applied here (areaDone) and the record's LIVE values do not
   wait for the piece: not queued or owed (waits), not dropped at a full queue (dropped: still to come - the piece shows the area save's
   values until an apply lands or the area reloads), and the apply not given up (failed). Only a landed piece takes its switch from the
   record, so an ask is never made from the save's switch. */
inline int PieceLiveLandedRule(int areaDone, int waits, int dropped, int failed)
{
    return (areaDone != 0 && waits == 0 && dropped == 0 && failed == 0) ? 1 : 0;
}
/* 1 = a POWER_STATE naming the piece is dropped here: not landed. The record outranks: its apply writes the values, and a given-up apply
   is tried again at the piece's next record (PieceLiveNewRecord), so the record stays the piece's one road - the writer, which cannot
   know this game gave up, keeps writing records and never sends POWER_STATE for it */
inline int PieceLiveStateDropRule(int landed)
{
    return landed == 0 ? 1 : 0;
}
/* 1 = this game's notes of the piece's values are forgotten (PieceLiveNoteChoice's areaApplied 0): the record's LIVE values wait for the
   piece (waits) or were dropped at a full queue (dropped) - they are still to be written over it. A given-up apply (failed) never blocks
   the notes: nothing is written over the piece until its next record, so what the engine shows is what this game runs */
inline int PieceLivePendingRule(int waits, int dropped, int failed)
{
    (void)failed;
    return (waits != 0 || dropped != 0) ? 1 : 0;
}
/* a new record's LIVE part for the piece is queued (a generation this game has not applied): a given-up apply is tried again with a fresh
   run of faults (the run ended at the give-up); a run still under the cap goes on, so a piece that keeps faulting is given up again
   within the cap whatever its writer's pace. 1 = it had been given up */
inline int PieceLiveNewRecord(int* failed)
{
    const int was = (failed != 0 && *failed != 0) ? 1 : 0;
    if (failed != 0) *failed = 0;
    return was;
}
/* faulted LIVE applies in a row before the piece's apply is given up for this load */
const int kPieceLiveFaultCap = 5;
/* one LIVE apply's result (PwLiveApply: 1 written, 2 nothing to write, 0 no piece here now, -1 a fault) on the piece's run of faults *n:
   a landed apply ends the run, no piece leaves it, a fault adds one. 1 = the run is at cap: the apply is given up */
inline int PieceLiveFaultStep(int* n, int result, int cap)
{
    if (n == 0) return 0;
    if (result > 0) { *n = 0; return 0; }
    if (result == 0) return 0;
    if (*n < cap) ++*n;
    return (*n >= cap) ? 1 : 0;
}

/* ---- T-1047 step 2b: A PRODUCTION MACHINE'S BAR AND WORK STATE ON ITS RECORD ----
   The apply (PwLiveApply): 1 = a record's bar and work state are written onto the piece - the record carries them (recHasBar), the piece
   has an output record here (pieceHasBar), and this game does not run the machine's step (runnerHere 0: the runner's own tick moves its
   bar, never fought). */
inline int PieceLiveBarWrite(int recHasBar, int pieceHasBar, int runnerHere)
{
    return (recHasBar != 0 && pieceHasBar != 0 && runnerHere == 0) ? 1 : 0;
}
/* MINE_STATE's sender (farm.cpp MsSendRound): 1 = not sent - the piece's record carries its bar (carried: a power and a production class)
   and its live values ride that record from this game (recordRoad: build.cpp PwLiveRoad's record road). T-1047 step 2b review fold 4:
   and the record does carry it - the piece's row is on the record road and its last read had a bar (barRead: build.cpp PwRow.barRead);
   a bar refused at its read, or a piece with no row (the table full), keeps MINE_STATE, as nothing else delivers its bar */
inline int PieceBarStateSkip(int carried, int recordRoad, int barRead)
{
    return (carried != 0 && recordRoad != 0 && barRead != 0) ? 1 : 0;
}
/* MINE_STATE's receiver (farm.cpp FarmDrain): 1 = dropped - the POWER_STATE receiver's rule exactly (stateDrop: build.cpp PwStateDrop, a
   player's piece, this game linked, and its record's LIVE values not landed here - PieceLiveStateDropRule) for a piece whose record
   carries the bar; once landed, a MINE_STATE comes only from a runner whose record cannot carry the bar, and is applied */
inline int PieceBarStateDrop(int carried, int stateDrop)
{
    return (carried != 0 && stateDrop != 0) ? 1 : 0;
}

/* ---- T-1047 step 2b review folds ---- */
/* fold 2: the work state's hold clock - *have / *seen / *at: a state seen yet, the state last seen, and the tick it was first seen at.
   Returns how long `state` has held at `tick` (0 when it is new); unsigned arithmetic, so a tick count's wrap is a plain difference */
inline unsigned int PieceLiveStateHeld(int* have, int* seen, unsigned int* at, int state, unsigned int tick)
{
    if (have == 0 || seen == 0 || at == 0) return kPieceLiveStateHoldMs;
    if (*have == 0 || *seen != state) { *have = 1; *seen = state; *at = tick; }
    return tick - *at;
}
/* fold 3: 1 = the worker stopped at this look - a worker worked the machine in the MINE_STATE window at the last look (wasWorked) and
   not at this one */
inline int PieceLiveWorkStopped(int wasWorked, int worked)
{
    return (wasWorked != 0 && worked == 0) ? 1 : 0;
}
/* fold 3: 1 = the worker's stop writes now: its bar is known and the values differ from those written (sent; PieceLiveSame - not
   known counts as different), whatever the bands say */
inline int PieceLiveFinalDue(int stopped, const PieceLive& sent, const PieceLive& now)
{
    return (stopped != 0 && now.have != 0 && now.hasPower != 0 && now.hasBar != 0 && PieceLiveSame(sent, now) == 0) ? 1 : 0;
}
/* fold 1: 1 = the kept record's generation gen is newer than this game's own last write of the piece (haveSent / sentGen: moved by each
   write this game sends) and than the generation this game last took the bar from (takenGen) */
inline int PieceLiveNewerThanMine(int haveSent, unsigned int sentGen, unsigned int takenGen, unsigned int gen)
{
    return ((haveSent == 0 || gen > sentGen) && gen > takenGen) ? 1 : 0;
}
/* fold 1: 1 = a game that runs the machine (runnerHere) takes the record's bar and work state ONCE at a moment (moment: its runner answer
   turned 'here', or the piece's first apply in this load of its area) - the record carries the bar (recHasBar), the piece has an output
   record here (pieceHasBar), another game wrote the record (writerOther) and it is newer than this game's last write
   (PieceLiveNewerThanMine). Outside a moment the runner's own tick moves its bar - never fought (PieceLiveBarWrite) */
inline int PieceLiveBarTake(int moment, int runnerHere, int recHasBar, int pieceHasBar, int writerOther, int newerThanMine)
{
    return (moment != 0 && runnerHere != 0 && recHasBar != 0 && pieceHasBar != 0 && writerOther != 0 && newerThanMine != 0) ? 1 : 0;
}
/* T-1554 review fold: the whole take decision from a kept record's header - its writer (writerSlot against this game's mySlot: another
   game wrote it), its generation (gen) against this game's own last write (haveSent / sentGen) and the generation last taken here
   (takenGen) - and the machine age rule's answer (ageWins 0: a record older than this game's own loaded save never wins). The piece
   record's take (build.cpp PwBarTakeOk) and a town building record's (TbBarTakeOk) both ask it. 1 = take the bar now.
   T-1554 re-check fold: moment kBarTakeAtLoad (the first apply after this game loaded its save of the area) is decided by AGE alone - the
   record is taken when it is newer than this game's own loaded save, whoever wrote it, so a runner that wrote a record and then crashed
   gets its own last bar back at the relaunch (its sent / taken generations, kept in memory only, are not asked). Any other moment
   (kBarTakeInPlay: the runner answer turned 'here', the take-over window) keeps the rule 'another game wrote it after my last write' */
const int kBarTakeNone = 0, kBarTakeInPlay = 1, kBarTakeAtLoad = 2;
inline int PieceLiveBarTakeOf(int moment, int runnerHere, int recHasBar, int pieceHasBar, int writerSlot, int mySlot, int haveSent, unsigned int sentGen,
                              unsigned int takenGen, unsigned int gen, int ageWins)
{
    if (moment == kBarTakeAtLoad) return (runnerHere != 0 && recHasBar != 0 && pieceHasBar != 0 && ageWins != 0) ? 1 : 0;
    const int other = (mySlot >= 0 && writerSlot != mySlot) ? 1 : 0;
    if (PieceLiveBarTake(moment, runnerHere, recHasBar, pieceHasBar, other, PieceLiveNewerThanMine(haveSent, sentGen, takenGen, gen)) == 0) return 0;
    return ageWins != 0 ? 1 : 0;
}
/* T-1459: the record's stocks (fuel) and battery (charge) are written onto the piece by the same test as the bar (PieceLiveBarWrite or a
   take): only on a game that does not run the piece's engine steps, or at a take-over (take: PieceLiveBarTakeOf over the kept record's
   header) - so a late record from the old writer never lands on the game that runs the piece now */
inline int PieceLiveStockWrite(int runnerHere, int take)
{
    return (runnerHere == 0 || take != 0) ? 1 : 0;
}
/* T-1459 review fold 1: the moment a piece record's LIVE apply asks the take at (PieceLiveBarTakeOf) - the first apply in this load of
   the piece's area (first): kBarTakeAtLoad; the take-over window open (open), or this game's live runner answer already 'here' while
   the power row's verdict (asked every second) is not yet (runnerHere, rowHere - the old writer's hand-off landing before the row turns,
   which would else keep its fuel and charge out and never apply them again): kBarTakeInPlay; else kBarTakeNone */
inline int PieceLiveTakeMoment(int first, int open, int runnerHere, int rowHere)
{
    if (first != 0) return kBarTakeAtLoad;
    return (open != 0 || (runnerHere != 0 && rowHere == 0)) ? kBarTakeInPlay : kBarTakeNone;
}
/* T-1459: THE HAND-OFF MARK - asked when the area map (or a taken loaded report) moves, for another player's piece this game wrote as its
   writer (saidBefore: the per-piece writer answer, PcrW.writerSaid, before this event; writerNow: PieceWriterRule now). Only a turn from
   yes to no is a hand-off; its LIVE values noted here since the last write (haveNow / haveSnap / same: liveNow against liveSnap) are
   written on it - a new mark (kPhoMark), or on the write already marked (kPhoRides). Else the reason it is skipped. */
const int kPhoNone = 0, kPhoMark = 1, kPhoRides = 2, kPhoSkipSame = 3, kPhoSkipNoValues = 4, kPhoSkipRemoved = 5, kPhoSkipOwn = 6;
inline int PieceHandOffMark(int saidBefore, int writerNow, int removed, int ownPiece, int haveNow, int haveSnap, int same, int marked)
{
    if (saidBefore == 0 || writerNow != 0) return kPhoNone;   /* stays yes, or no already: no turn */
    if (removed != 0) return kPhoSkipRemoved;
    if (ownPiece != 0) return kPhoSkipOwn;                  /* this game's own piece: its owner writes it at the unload (PcrLiveUnload) */
    if (haveNow == 0 || haveSnap == 0) return kPhoSkipNoValues;
    if (same != 0) return kPhoSkipSame;
    return marked != 0 ? kPhoRides : kPhoMark;
}
inline const char* PieceHandOffMarkWhy(int r)
{
    return r == kPhoMark ? "marked: the last LIVE values noted here differ from those written"
         : r == kPhoRides ? "rides the write already marked"
         : r == kPhoSkipSame ? "skipped: the values noted here equal those written"
         : r == kPhoSkipNoValues ? "skipped: no LIVE values noted here since the last write"
         : r == kPhoSkipRemoved ? "skipped: the piece is taken down"
         : r == kPhoSkipOwn ? "skipped: this game's own piece"
         : "no turn";
}
/* T-1459: THE HAND-OFF'S SEND - a marked hand-off write goes ahead of the send gate (the writer rule now names another game) only while
   the kept record is this game's own last write: its writer slot is this game's (keptWriter), its generation is the one this game last
   sent (sentGen) and nothing newer is known stored (srvHave / srvGen), it is live and not itself a hand-off (the world server takes no
   chain). A write of this game's still unanswered (flying): its answer decides - wait. kPhdPass: send it with kPrFlagHandOff; kPhdWait:
   asked again next drain; else the reason it is dropped (the send gate then holds it as before) */
const int kPhdPass = 0, kPhdWait = 1, kPhdDropNoSent = 2, kPhdDropNoKept = 3, kPhdDropWriter = 4, kPhdDropGen = 5, kPhdDropChain = 6;
inline int PieceHandOffDrain(int mySlot, int haveSent, unsigned int sentGen, int flying, int haveKept, int keptWriter, unsigned int keptGen,
                             int keptRemoved, int keptHandOff, int srvHave, unsigned int srvGen)
{
    if (mySlot < 0 || haveSent == 0) return kPhdDropNoSent;
    if (flying != 0) return kPhdWait;
    if (haveKept == 0 || keptRemoved != 0) return kPhdDropNoKept;
    if (keptWriter != mySlot) return kPhdDropWriter;
    if (keptGen != sentGen || (srvHave != 0 && srvGen > keptGen)) return kPhdDropGen;
    if (keptHandOff != 0) return kPhdDropChain;
    return kPhdPass;
}
inline const char* PieceHandOffDrainWhy(int r)
{
    return r == kPhdPass ? "sent ahead of the writer rule (the stored record is this game's own last write)"
         : r == kPhdWait ? "waits: this game's last write is not answered yet"
         : r == kPhdDropNoSent ? "dropped: this game sent no write of the piece"
         : r == kPhdDropNoKept ? "dropped: no live record of the piece is kept here"
         : r == kPhdDropWriter ? "dropped: another game wrote the stored record"
         : r == kPhdDropGen ? "dropped: the stored generation is not this game's last write"
         : r == kPhdDropChain ? "dropped: the stored record is a hand-off already"
         : "dropped";
}
/* T-1459 (design i): THE TAKE-OVER WRITE - asked at each power decide (every kPwDecideMs) of another player's power piece on the game
   that runs it now (runsHere: the live runner answer). Due when the stored record's writer (keptWriter, the kept live record) is not this
   game, the record's LIVE apply has landed here this load (landed - else the load's take of the record's bar, fuel and charge would see
   this game's own write), the take-over window is closed or never opened (windowOpen - an old writer's hand-off that lands first is still
   taken; written before it, the hand-off would be refused), no write of this game is unanswered (flying - its answer decides), and no
   take-over write was asked over this stored generation yet (askedHave / askedGen). The write carries the current LIVE values (or the
   stored ones), so this game is the stored writer and a later hand-off from it passes PieceHandOffDrain. A stored record this game wrote
   stops it (kPtoMine) unless that record is this game's own hand-off (keptHandOff, kPrFlagHandOff on the kept record): the drain drops a
   hand-off over a hand-off (kPhdDropChain), so the write is due again (kPtoDueHandOff) by the same waits. kPtoDue or kPtoDueHandOff
   (PieceTakeOverDue): mark it; else why not */
const int kPtoDue = 0, kPtoNotRunner = 1, kPtoOwn = 2, kPtoNoKept = 3, kPtoMine = 4, kPtoNotLanded = 5, kPtoWindow = 6, kPtoFlying = 7, kPtoAsked = 8,
          kPtoDueHandOff = 9;
inline int PieceTakeOverWrite(int mySlot, int runsHere, int ownPiece, int haveKept, int keptRemoved, int keptWriter, unsigned int keptGen,
                              int keptHandOff, int landed, int windowOpen, int flying, int askedHave, unsigned int askedGen)
{
    if (mySlot < 0 || runsHere == 0) return kPtoNotRunner;
    if (ownPiece != 0) return kPtoOwn;   /* this game's own piece: no hand-off is sent for it (PieceHandOffMark kPhoSkipOwn) */
    if (haveKept == 0 || keptRemoved != 0) return kPtoNoKept;
    if (keptWriter == mySlot && keptHandOff == 0) return kPtoMine;
    if (landed == 0) return kPtoNotLanded;
    if (windowOpen != 0) return kPtoWindow;
    if (flying != 0) return kPtoFlying;
    if (askedHave != 0 && askedGen == keptGen) return kPtoAsked;
    return (keptWriter == mySlot) ? kPtoDueHandOff : kPtoDue;
}
/* 1 = PieceTakeOverWrite's answer marks the write (kPtoDue or kPtoDueHandOff) */
inline int PieceTakeOverDue(int r)
{
    return (r == kPtoDue || r == kPtoDueHandOff) ? 1 : 0;
}
inline const char* PieceTakeOverWriteWhy(int r)
{
    return r == kPtoDue ? "due: this game runs it and another game wrote the stored record"
         : r == kPtoNotRunner ? "not this game's to run"
         : r == kPtoOwn ? "this game's own piece"
         : r == kPtoNoKept ? "no live record of the piece is kept here"
         : r == kPtoMine ? "this game wrote the stored record"
         : r == kPtoNotLanded ? "waits: the record's LIVE apply has not landed here"
         : r == kPtoWindow ? "waits: the take-over window is open"
         : r == kPtoFlying ? "waits: this game's last write is not answered yet"
         : r == kPtoAsked ? "asked already over this stored generation"
         : r == kPtoDueHandOff ? "due: this game runs it and the stored record is this game's own hand-off"
         : "not due";
}
/* fold 1: 1 = another player's piece's LIVE write goes on the box rule's answer at its last LIVE book or mark (wallLast) instead of asking
   it now - its area unloaded here (unload, no piece here to ask), or the writing left this game (handOff: asked now the box rule names the
   next runner, so the last values run here would never go). Never a hit's write (hit), and only a LIVE write (liveHolder). The world
   server's writer rule judges the write - except a hand-off write (kPrFlagHandOff, let through by PieceHandOffDrain), which it takes
   from the stored record's writer at the stored generation + 1 instead (PieceHandOffOk) */
inline int PieceLiveWallLast(int pieceHere, int hit, int liveHolder, int unload, int handOff, int wallLast)
{
    if (hit != 0 || liveHolder == 0 || wallLast == 0) return 0;
    return ((unload != 0 && pieceHere == 0) || handOff != 0) ? 1 : 0;
}

/* ---- A BUILT PIECE'S DOORS ON ITS RECORD ----
   Each door of a player's piece (its index in the piece's door list, filled from the template in order) carries its health, its lock's
   level, and its door broken / lock broken / has-a-lock flags in the LIVE part. The record's one writer writes them at each event that
   changes a door (its own hit, a repair, a hit or repair asked of it); every other game writes them onto its doors. */
typedef char PrDoorsMatchHit[(kPrLiveMaxDoors == (unsigned int)coopbuild::kBuildHitMaxDoor + 1u) ? 1 : -1];   /* a HIT names any door the record carries */
inline void PieceDoorsClear(PieceLive* l)
{
    if (l == 0) return;
    l->hasDoors = 0; l->nd = 0;
    for (unsigned int i = 0; i < kPrLiveMaxDoors; ++i) { l->doorHealth[i] = 0.0f; l->doorLevel[i] = 0; l->doorFlags[i] = 0u; }
}
/* the doors part of from into *to (the power values of *to kept) */
inline void PieceDoorsCopy(PieceLive* to, const PieceLive& from)
{
    if (to == 0) return;
    PieceDoorsClear(to);
    if (from.hasDoors == 0) return;
    to->hasDoors = 1; to->nd = (from.nd < 0) ? 0 : (from.nd > (int)kPrLiveMaxDoors ? (int)kPrLiveMaxDoors : from.nd);
    for (int i = 0; i < to->nd; ++i) { to->doorHealth[i] = from.doorHealth[i]; to->doorLevel[i] = from.doorLevel[i]; to->doorFlags[i] = from.doorFlags[i]; }
}
/* a door's health band against its max (0 or not a number counts as 1): 0 empty, 1..20 its twentieths, 21 full */
inline int PieceDoorBand(float health, float maxHealth) { return PieceLiveBandOf(health, maxHealth, kPieceLiveDoorBands); }
/* 1 = the doors now are a change to write against the doors last written (sent - the writer's own last write, or the stored record
   it booked): nothing known written; a door more or fewer; a door's broken, lock-broken or has-a-lock flag or its lock level changed;
   or a door's health crossed a twentieth of its max (maxHealth[i]). Doors not known now: no write. */
inline int PieceDoorsDue(const PieceLive& sent, const PieceLive& now, const float* maxHealth)
{
    if (now.hasDoors == 0) return 0;
    if (sent.hasDoors == 0 || sent.nd != now.nd) return 1;
    for (int i = 0; i < now.nd && i < (int)kPrLiveMaxDoors; ++i)
    {
        if (sent.doorFlags[i] != now.doorFlags[i] || sent.doorLevel[i] != now.doorLevel[i]) return 1;
        const float full = (maxHealth != 0) ? maxHealth[i] : 0.0f;
        if (PieceDoorBand(sent.doorHealth[i], full) != PieceDoorBand(now.doorHealth[i], full)) return 1;
    }
    return 0;
}
/* 1 = exactly the same doors (both not known counts as the same) */
inline int PieceDoorsSame(const PieceLive& a, const PieceLive& b) { return PieceDoorsSameOf(a, b, 0); }

/* ---- T-1047 STEP 5: THE OUTPOST LINK ON THE RECORD (owner 1043 / 1102 a) ----
   Every top-level piece's record names the outpost its owner's game links it to, by the world server's outpost id (townkeep.h; never a
   town handle - they differ between games - nor a centre). The writer is the record's one writer (the box rule); the owner's game
   writes its engine's link, any other writer keeps the stored one. Every other game links its copy to its own copy town of that
   outpost (baseshow.h: every game has one) - never over the owner's own engine link on the owner's game - BEFORE the record's LIVE
   power values are written onto the piece, and the relink's power cycle (a switched-on power piece switched off and on, to leave the
   old town's grid and join the new one) is never taken for a player's switch change. PieceLiveSame / PieceLiveEqual compare the power
   and doors values only (PieceLiveEqual the crop too): the link is written and compared by the steps below. */
inline void PieceTownSet(PieceLive* l, unsigned int id)
{
    if (l == 0) return;
    if (id == 0u || id > kPrTownIdMax) { l->hasTown = 0; l->town = 0u; return; }
    l->hasTown = 1; l->town = id;
    l->townFact = 0u; l->townSid.clear();   /* T-1427 fold 1: an outpost replaces a town fact */
}
inline unsigned int PieceTownOf(const PieceLive& l) { return (l.have != 0 && l.hasTown != 0) ? l.town : 0u; }
/* ---- T-1427 fold 1 (owner request 2026-11-18: 'the shared building record carries every important fact, town included'): THE
   BUILDER'S TOWN, WHATEVER IT IS. The record names its town by a key every game resolves to the same town: a player outpost by the
   world server's outpost id (bit 5, above); a world (NPC) town by its placed key (bit 8, kPrTownFactWorld: its own record's stringID and
   its position in whole metres, cooptv::TvKey - fixed game data, the same on every game of one world, which plays one mod list; the
   stringID alone names several towns, and an applied version changes neither part: the engine keeps it beside the town's own record); the wilderness town 'Nowhere' as an
   explicit kind (kPrTownFactNowhere). A town fact is written by the owner's game only while the record names no outpost (an outpost
   link wins: T-1332's move of an own piece out of a non-player town keeps working); any other writer keeps the stored one.
   PieceTownFact is the one form a game handles. */
const int kPtfNone = 0, kPtfOutpost = 1, kPtfWorld = 2, kPtfNowhere = 3;
struct PieceTownFact
{
    int kind;            /* kPtf* */
    unsigned int id;     /* kPtfOutpost: the outpost id */
    std::string sid;     /* kPtfWorld: the town's placed key, or its stringID alone (a record written before the place was carried) */
    PieceTownFact() : kind(kPtfNone), id(0u) {}
};
inline PieceTownFact PieceTownFactOf(const PieceLive& l)
{
    PieceTownFact f;
    if (l.have == 0) return f;
    if (l.hasTown != 0 && l.town != 0u) { f.kind = kPtfOutpost; f.id = l.town; return f; }
    if (l.townFact == kPrTownFactWorld && PrTownSidOk(l.townSid) != 0) { f.kind = kPtfWorld; f.sid = l.townSid; return f; }
    if (l.townFact == kPrTownFactNowhere) f.kind = kPtfNowhere;
    return f;
}
/* T-1427 fold 2 (re-review SHOULD 2): THE ONE DECIDER FOR WHO SETS A COPY'S TOWN - the record's town wins: kTownByOutpost (it names
   its outpost by id) or kTownByFact (the builder's world town / 'Nowhere') - the record link (TlTick) sets it and the [SHOW] link step
   defers; kTownByShow (no record, a removal mark, or a record naming no town - an older build's): the [SHOW] link step may link it
   into its teammate's shown outpost */
const int kTownByShow = 0, kTownByOutpost = 1, kTownByFact = 2;
inline int PieceTownDecider(int haveRecord, int removed, const PieceLive& l)
{
    if (haveRecord == 0 || removed != 0) return kTownByShow;
    const PieceTownFact f = PieceTownFactOf(l);
    if (f.kind == kPtfOutpost) return kTownByOutpost;
    if (f.kind == kPtfWorld || f.kind == kPtfNowhere) return kTownByFact;
    return kTownByShow;
}
/* writes fact f into a LIVE part (kPtfNone: the outpost and the fact both cleared); 0 = f is not carriable (nothing changed) */
inline int PieceTownFactPut(PieceLive* l, const PieceTownFact& f)
{
    if (l == 0) return 0;
    if (f.kind == kPtfOutpost) { if (f.id == 0u || f.id > kPrTownIdMax) return 0; PieceTownSet(l, f.id); return 1; }
    if (f.kind == kPtfWorld && PrTownSidOk(f.sid) == 0) return 0;
    if (f.kind != kPtfNone && f.kind != kPtfWorld && f.kind != kPtfNowhere) return 0;
    l->hasTown = 0; l->town = 0u;
    l->townFact = (f.kind == kPtfWorld) ? kPrTownFactWorld : (f.kind == kPtfNowhere ? kPrTownFactNowhere : 0u);
    l->townSid = (f.kind == kPtfWorld) ? f.sid : std::string();
    return 1;
}
inline int PieceTownFactSame(const PieceTownFact& a, const PieceTownFact& b)
{
    if (a.kind != b.kind) return 0;
    if (a.kind == kPtfOutpost) return a.id == b.id ? 1 : 0;
    if (a.kind == kPtfWorld) return a.sid == b.sid ? 1 : 0;
    return 1;
}
/* 1 = a and b can name the same town: the same fact, or one stringID of which at least one side carries no place */
inline int PieceTownFactAgree(const PieceTownFact& a, const PieceTownFact& b)
{
    if (PieceTownFactSame(a, b) != 0) return 1;
    if (a.kind != kPtfWorld || b.kind != kPtfWorld || (PrTownKeyPlaced(a.sid) != 0 && PrTownKeyPlaced(b.sid) != 0)) return 0;
    return PrTownKeyName(a.sid) == PrTownKeyName(b.sid) ? 1 : 0;
}
/* 1 = `held` says all that `now` says: the same fact, or `now` names by stringID alone the town `held` names with its place */
inline int PieceTownFactCovers(const PieceTownFact& held, const PieceTownFact& now)
{
    if (PieceTownFactSame(held, now) != 0) return 1;
    return (now.kind == kPtfWorld && PrTownKeyPlaced(now.sid) == 0) ? PieceTownFactAgree(held, now) : 0;
}
/* 1 = the engine has the piece in 'Nowhere' while its record names a world town: the record stands. A piece rebuilt or loaded without
   its town comes up in 'Nowhere'; the owner's game moves it to the record's town (PieceOwnOutLink), it never writes 'Nowhere' */
inline int PieceTownNowhereOverKnown(const PieceTownFact& engine, const PieceTownFact& kept)
{
    return (engine.kind == kPtfNowhere && kept.kind == kPtfWorld) ? 1 : 0;
}
/* ---- WHICH WORLD TOWN HERE A RECORD NAMES ----
   WorldTownAt: one live world town of this game - its placed key, its own stringID, its position and its radius (the engine's getter;
   < 0 not read, it then holds nothing). WorldTownOf: the index of the town `want` names, or -1; *how the rule that decided, *hits the
   towns of that stringID.
     a placed key:      kWoPlace  the town at that place. None there (the town moved with a mod's update): kWoMoved, the only town of
                        the stringID, or of several the nearest whose radius holds the spot; else kWoGone - never a guess between several
     a stringID alone:  kWoOnly   the one town that has it. Several: kWoHolds, the nearest of them whose radius holds the spot - the
                        engine's own rule for a building's town (0x9279C0: distance <= radius, the nearest); none holds it:
                        kWoNearest, the nearest of them, as the engine gives a piece no town holds the nearest world town (0x57C1E0); kWoNoSpot: the spot is not known
     kWoNone            no town here has the stringID
   Every game has the same towns, places and record keys, so every game picks the same town. */
struct WorldTownAt { std::string key, name; float x, z, r; WorldTownAt() : x(0.0f), z(0.0f), r(-1.0f) {} };
const int kWoNone = 0, kWoPlace = 1, kWoOnly = 2, kWoHolds = 3, kWoNearest = 4, kWoMoved = 5, kWoGone = 6, kWoNoSpot = 7, kWoMax = 7;
inline const char* WorldTownHowWord(int how)
{
    static const char* const n[] = { "no town of that id here", "by its id and place", "the only town of that id", "of the towns of that id the nearest whose area holds the piece",
                                     "of the towns of that id the nearest (none's area holds the piece)", "no town at that place: the only one of that id, or the one whose area holds the piece",
                                     "no town at that place, and none of the several of that id holds the piece", "several towns of that id and the piece's spot is not known" };
    return (how >= kWoNone && how <= kWoMax) ? n[how] : "?";
}
inline int WorldTownOf(const std::vector<WorldTownAt>& towns, const std::string& want, int spotKnown, float x, float z, int* how, int* hits)
{
    *how = kWoNone; *hits = 0;
    if (want.empty()) return -1;
    const int placed = PrTownKeyPlaced(want);
    if (placed != 0)
        for (size_t i = 0; i < towns.size(); ++i)
            if (towns[i].key == want) { *how = kWoPlace; *hits = 1; return (int)i; }
    const std::string name = PrTownKeyName(want);
    int only = -1, holds = -1, nearest = -1;
    float holdsD = 0.0f, nearestD = 0.0f;   /* squared distances */
    for (size_t i = 0; i < towns.size(); ++i)
    {
        const WorldTownAt& t = towns[i];
        if (t.name != name) continue;
        ++*hits;
        only = (int)i;
        if (spotKnown == 0) continue;
        const float dx = t.x - x, dz = t.z - z, d = dx * dx + dz * dz;
        if (nearest < 0 || d < nearestD) { nearest = (int)i; nearestD = d; }
        if (t.r >= 0.0f && d <= t.r * t.r && (holds < 0 || d < holdsD)) { holds = (int)i; holdsD = d; }
    }
    if (*hits == 0) return -1;
    if (placed != 0)
    {
        const int moved = *hits == 1 ? only : holds;
        *how = moved >= 0 ? kWoMoved : kWoGone;
        return moved;
    }
    if (*hits == 1) { *how = kWoOnly; return only; }
    if (spotKnown == 0) { *how = kWoNoSpot; return -1; }
    if (holds >= 0) { *how = kWoHolds; return holds; }
    *how = kWoNearest;
    return nearest;
}
/* THE PLACE PUT ON A RECORD THAT LACKS IT. Every write of a piece carries it (build.cpp TlFactPlace). The owner's game writes on its
   own-piece check (PieceTownFactMarkDue); for another player's piece this is the mark of the game that runs it. writerHere: this game is
   its writer now; fact: the record's; found: its town was found here; owed: a write of it is marked or unanswered (that write carries the
   place); asked / askedGen: the marks made so far and the stored generation of the last; keptGen: the generation now. One mark a
   generation and kPlaceMarksMax a piece in one world, so a write that is refused or lost never becomes a loop */
const int kPlaceMarksMax = 3;
inline int PieceTownPlaceDue(int writerHere, const PieceTownFact& fact, int found, int owed, int asked, unsigned int askedGen, unsigned int keptGen)
{
    if (writerHere == 0 || found == 0 || owed != 0 || fact.kind != kPtfWorld || PrTownKeyPlaced(fact.sid) != 0) return 0;
    return (asked < kPlaceMarksMax && (asked == 0 || askedGen != keptGen)) ? 1 : 0;
}
inline const char* PieceTownFactWord(int kind)
{
    static const char* const n[] = { "not known", "an outpost", "a world town", "'Nowhere'" };
    return (kind >= kPtfNone && kind <= kPtfNowhere) ? n[kind] : "?";
}
/* the owner's game, one own top-level piece: 1 = a write is marked for its town fact - this game is its writer, the record names no
   outpost (keptLink 0: an outpost link is the ordinary mark's), the engine's town is a world town or 'Nowhere' (engine) and not 'Nowhere'
   over a known town, the stored record does not say so (kept; one that lacks the town's place does not) and no write of it is marked (marked). Looked at on the own-piece check's events, never a timer */
inline int PieceTownFactMarkDue(int ownerHere, int writerHere, unsigned int keptLink, const PieceTownFact& engine, const PieceTownFact& kept,
                                const PieceTownFact& marked)
{
    if (ownerHere == 0 || writerHere == 0 || keptLink != 0u) return 0;
    if (engine.kind != kPtfWorld && engine.kind != kPtfNowhere) return 0;
    if (PieceTownNowhereOverKnown(engine, kept) != 0) return 0;
    return (PieceTownFactCovers(kept, engine) == 0 && PieceTownFactCovers(marked, engine) == 0) ? 1 : 0;
}
/* the fact a write carries when it names no outpost (link 0): on the owner's game its engine's world town or 'Nowhere' (engine, read
   there - kPtfNone when not read or a player's town); any other writer, nothing read, 'Nowhere' over a known town, or the kept town
   named without its place, keeps the stored record's (kept) */
inline PieceTownFact PieceTownFactWrite(int writerIsOwner, const PieceTownFact& engine, const PieceTownFact& kept)
{
    if (writerIsOwner != 0 && (engine.kind == kPtfWorld || engine.kind == kPtfNowhere))
        return (PieceTownNowhereOverKnown(engine, kept) != 0 || PieceTownFactCovers(kept, engine) != 0) ? kept : engine;
    PieceTownFact none;
    return (kept.kind == kPtfWorld || kept.kind == kPtfNowhere) ? kept : none;
}
/* the link a write carries: on the owner's game (writerIsOwner) its engine's link when its outpost id is known (engineId != 0); else -
   another writer, or an outpost whose id is not known here yet - the stored record's (keptId; 0 = not known: none carried) */
inline unsigned int PieceTownWriteId(int writerIsOwner, unsigned int engineId, unsigned int keptId)
{
    return (writerIsOwner != 0 && engineId != 0u) ? engineId : keptId;
}
/* ---- T-1391 fix attempt 2 (F1774 Design 1, F1775): THE TOWN PART IS CAPTURED AT THE CHANGE, while the building stands ----
   The owner's game reads its own top-level piece's town at every change its piece record tracks (build.cpp PcrMarkW: placement, link
   up or down, and every later mark) and keeps the latest capture per piece; a write made when the building no longer stands here (its
   area unloaded before the record could go - the link was down) carries the capture instead of nothing. A player's town whose outpost id
   is not known here yet is OWED: kept as the town's words, never dropped and never replaced by a guess, and filled when the id becomes
   known (the SHOW's own rows - build.cpp PcrTownOwedFill). kPtcNone: nothing to capture (not read); kPtcFact: *out is the town (an
   outpost by its id, a world town, 'Nowhere'); kPtcOwed: a player's town whose id is not known here (*out kPtfNone). */
const int kPtcNone = 0, kPtcFact = 1, kPtcOwed = 2;
inline int PieceTownCaptureOf(int wordsRead, unsigned int idNow, const PieceTownFact& engine, int engineRead, int wordsNameTown, PieceTownFact* out)
{
    *out = PieceTownFact();
    if (wordsRead == 0) return kPtcNone;
    if (idNow != 0u && idNow <= kPrTownIdMax) { out->kind = kPtfOutpost; out->id = idNow; return kPtcFact; }
    if (engine.kind == kPtfWorld || engine.kind == kPtfNowhere) { *out = engine; return kPtcFact; }
    if (engineRead == 0 || wordsNameTown == 0) return kPtcNone;   /* review fold: an unreadable town, or words naming no town - no town part (neither owed nor waiting) */
    if (engine.kind != kPtfOutpost) return kPtcNone;   /* re-check fold: the engine's words name no live town (empty, dead) - no town part */
    return kPtcOwed;   /* a player's town (the engine reads it as an outpost whose id is not known here): its words are kept until its id is known */
}
/* an owed capture at the event of learning ids: 1 = filled (*cap = the outpost, owed cleared) - idNow is the id its words name now */
inline int PieceTownOwedFill(int* owed, unsigned int idNow, PieceTownFact* cap)
{
    if (*owed == 0 || idNow == 0u || idNow > kPrTownIdMax) return 0;
    cap->kind = kPtfOutpost; cap->id = idNow; cap->sid.clear();
    *owed = 0;
    return 1;
}
/* what an owed write of a piece will carry as its town (the own-work check's content compare): the capture when there is one (an owed
   capture whose id is known now: that outpost; still owed: *owedOut = 1, kPtfNone; 'Nowhere' over a known town: the kept record's), else the kept record's town (kPtfNone: no part) */
inline PieceTownFact PieceTownOwedWriteOf(int capHave, int capOwed, const PieceTownFact& cap, unsigned int owedIdNow, const PieceTownFact& kept, int* owedOut)
{
    *owedOut = 0;
    if (capHave != 0 && capOwed == 0) return PieceTownNowhereOverKnown(cap, kept) != 0 ? kept : cap;
    if (capHave != 0)
    {
        PieceTownFact f;
        if (owedIdNow != 0u && owedIdNow <= kPrTownIdMax) { f.kind = kPtfOutpost; f.id = owedIdNow; return f; }
        *owedOut = 1;
        return f;
    }
    return kept;
}
/* 1 = a write is marked for the link: this is the owner's game, it is the piece's writer now, its engine links the piece to a known
   outpost the stored record does not name (keptId) and no write of that link is marked already (markedId) */
inline int PieceTownMarkDue(int ownerHere, int writerHere, unsigned int engineId, unsigned int keptId, unsigned int markedId)
{
    return (ownerHere != 0 && writerHere != 0 && engineId != 0u && engineId != keptId && engineId != markedId) ? 1 : 0;
}
/* T-1332 fold 1 (review 1b): 1 = a link write would be marked but for the writer answer alone - the owner's game, its engine links the
   piece to a known outpost the stored record does not name and no write of it is marked, but this game is not the piece's writer at
   this look. The writer of a piece record is the owner's game while it has the area loaded, whoever holds the area (PieceMayWrite, the
   box rule), so on the owner's game this is a short window (its loaded report not yet taken after a load, a refused write's same
   inputs). The caller notes the area: the next applied area map (the writer's inputs) owes its own-piece check again, as T-1158 step
   6 holds a released piece (kTdHold) - an event, no timer */
inline int PieceTownMarkHeld(int ownerHere, int writerHere, unsigned int engineId, unsigned int keptId, unsigned int markedId)
{
    return (ownerHere != 0 && writerHere == 0 && engineId != 0u && engineId != keptId && engineId != markedId) ? 1 : 0;
}
/* T-1158 step 6 (D3, run T1823): A RELEASED PIECE'S RECORD LETS GO OF ITS DEAD OUTPOST. A rebuilt piece whose lost outpost never came
   back is released from its wait (townkeep.h RestoredWaitStep) still standing in no outpost; nothing else writes a link of 0
   (PieceTownMarkDue wants a known engine id, PieceTownWriteId carries the stored id), so its record would name the dead id for ever
   and the world server keep that outpost's row and send it back at every new link. droppedId: the dead id noted at the release;
   keptId: the id the stored record names now; engineId: the outpost id of the town the engine links the piece to here (0 = none
   known); townLive: that town is a live town of this player whose id is not known here yet (or the town list did not read).
   kTdForget: the record names something else now (rewritten - nothing more to do); kTdHold: not the owner's game or not the piece's
   writer now (kept, tried at the next own-piece check); kTdEngine: the engine knows a real outpost - the ordinary mark writes that id;
   kTdWait: a live town whose id is not known yet (its SAY and SHOW come first); kTdWriteNone: the write carries no outpost */
const int kTdForget = 0, kTdHold = 1, kTdEngine = 2, kTdWait = 3, kTdWriteNone = 4;
inline int PieceTownDropDue(int ownerHere, int writerHere, unsigned int engineId, int townLive, unsigned int keptId, unsigned int droppedId)
{
    if (droppedId == 0u || keptId != droppedId) return kTdForget;
    if (ownerHere == 0 || writerHere == 0) return kTdHold;
    if (engineId != 0u) return kTdEngine;
    if (townLive != 0) return kTdWait;
    return kTdWriteNone;
}
/* THE APPLY STEP for one piece's record on one game */
const int kTlNone = 0, kTlUnknown = 1, kTlOwn = 2, kTlInside = 3, kTlNoTown = 4, kTlSame = 5, kTlRelink = 6, kTlStepMax = 6;
inline const char* PieceTownStepName(int s)
{
    static const char* const n[] = { "none", "link not known", "own piece", "inside a building", "no copy town", "same", "relink" };
    return (s >= 0 && s <= kTlStepMax) ? n[s] : "unknown";
}
/* removed: a removal mark; ownerHere: the record's owner is this game's player (its engine's own link is the truth there); link: the
   record's outpost id (0 = not known); topLevel: the piece stands at the top level (1), inside a building (0: its host's town);
   townHere: this game holds a town for that outpost; inThatTown: the piece's town words are that town's */
inline int PieceTownApplyStep(int removed, int ownerHere, unsigned int link, int topLevel, int townHere, int inThatTown)
{
    if (removed != 0 || link == 0u) return kTlUnknown;
    if (ownerHere != 0) return kTlOwn;
    if (topLevel == 0) return kTlInside;
    if (townHere == 0) return kTlNoTown;
    return inThatTown != 0 ? kTlSame : kTlRelink;
}
/* T-1332 (F-T1332-NOWHERE; owner 1043 / 1093 records win, 1556): THE OWNER'S GAME AND AN OWN PIECE IN A TOWN THAT IS NOT ITS
   PLAYER'S. The owner's engine link wins over the record (kTlOwn) only while it names a live town of this player, or a teammate's
   outpost: the engine founding an outpost relinks the buildings near it before that outpost's id is known here, so there the record
   trails the engine (T-1047 step 5). Any other town - the wilderness town (another game's save guard put its copy there and this
   game's load kept those words: the wilderness town stands on every game under the same words), a dead town, a world town, a
   non-teammate's copy - is not the owner's choice: the record's outpost is, and the piece is moved there. The step of the own-piece
   check (TlOwnOutOfOther) for one own top-level piece.
   removed: a removal mark; topLevel: 1 = stands at the top level (inside a building: its host's town); engine: what the piece's town
   words name here (kOeOwnLive a live town of this player; kOeMate a teammate's outpost; kOeOtherCopy a non-teammate's copy; kOeNone
   none, a dead town or the wilderness town; kOeWorld another live town; kOeUnread the town lists did not read); restored: a piece
   rebuilt from its own record that waits for its outpost (T-1158 step 6 links it, TlRestoredTick); link: the record's outpost id (0 =
   none); townHere: a live town of that outpost stands here for the record's owner's team; inThatTown: the piece's words are its words.
   Steps: kOoNothing; kOoRestored (left to T-1158); kOoUnread (counted refused); kOoKeep (the engine's link stands - kTlOwn's purpose);
   kOoNoRecord (the record names no outpost: nothing to move to); kOoUnresolved (its outpost has no town here: nothing moves); kOoSame;
   kOoMove (to the record's town); kOoPutBack (a non-teammate's copy and no record town here: the put-back pick, as since T-1047 fold 1 -
   never kept in another player's copy) */
const int kOeOwnLive = 0, kOeMate = 1, kOeOtherCopy = 2, kOeNone = 3, kOeWorld = 4, kOeUnread = 5;
/* the `link` PieceOwnOutStep is asked with: the record's outpost id; for a record that names a world town (fact), 1 - 'the record names a
   town' - where the engine has the piece in no live town or in another player's copy, so it is moved to that world town by the same step;
   0 in a live world town: there the engine's town stands and the owner's mark writes it (PieceTownFactMarkDue) */
inline unsigned int PieceOwnOutLink(unsigned int link, const PieceTownFact& fact, int engine)
{
    if (link != 0u) return link;
    return (fact.kind == kPtfWorld && (engine == kOeNone || engine == kOeOtherCopy)) ? 1u : 0u;
}
const int kOoNothing = 0, kOoRestored = 1, kOoUnread = 2, kOoKeep = 3, kOoNoRecord = 4, kOoUnresolved = 5, kOoSame = 6, kOoMove = 7, kOoPutBack = 8;
inline int PieceOwnOutStep(int removed, int topLevel, int engine, int restored, unsigned int link, int townHere, int inThatTown)
{
    if (removed != 0 || topLevel != 1) return kOoNothing;
    if (engine == kOeOtherCopy) return (link != 0u && townHere != 0 && inThatTown == 0) ? kOoMove : kOoPutBack;
    if (restored != 0) return kOoRestored;
    if (engine == kOeUnread || engine < kOeOwnLive || engine > kOeUnread) return kOoUnread;
    if (engine == kOeOwnLive || engine == kOeMate) return kOoKeep;
    if (link == 0u) return kOoNoRecord;
    if (townHere == 0) return kOoUnresolved;
    return inThatTown != 0 ? kOoSame : kOoMove;
}
/* T-1304: the step for a piece whose town the engine picked itself while it was loaded (picked 1: the area file named no town this game
   has). The pick is a guess by nearness, not the owner's choice, so a live town of this player or a teammate's outpost is kept over the
   record only when the record names no outpost: else the piece is moved to the record's outpost, or waits for it (kOoUnresolved: the
   caller hands it to the wait of the rebuilt pieces, which links it, or releases it when that outpost does not come back). A record naming the teammate's outpost it stands in: kOoSame */
inline int PieceOwnPickedStep(int step, int picked, unsigned int link, int townHere, int inThatTown)
{
    if (picked == 0 || step != kOoKeep || link == 0u) return step;
    if (townHere == 0) return kOoUnresolved;
    return inThatTown != 0 ? kOoSame : kOoMove;
}
/* T-1332 fold 1 (review 6a): 1 = the step kept the engine's link OVER a record that names another outpost - kOoKeep (a live town of
   this player or a teammate's outpost) while the record names an outpost (link) whose town the piece is not in (inThatTown 0, or no
   town of it here). This is kTlOwn's purpose at work (the engine founding an outpost relinked the piece before the record follows);
   the caller writes a per-key line for it, so a run can see THAT piece judged, not just a count */
inline int PieceOwnKeptOverRecord(int step, unsigned int link, int inThatTown)
{
    return (step == kOoKeep && link != 0u && inThatTown == 0) ? 1 : 0;
}
inline const char* PieceOwnEngineName(int e)
{
    static const char* const n[] = { "a live town of this player", "a teammate's outpost", "another player's copy", "no live town (none, dead or the wilderness town)", "a world town", "not read" };
    return (e >= kOeOwnLive && e <= kOeUnread) ? n[e] : "unknown";
}
/* T-1047 step 5 fold 1: the marked link stands only while its write is owed or sent and not answered (writeOwed / writeFlying); once
   the write is settled - taken, refused or lost - the mark is dropped (0), so the next look marks it again while the stored record
   still does not name the engine's link (a retry covered by the recurring look, not a one-shot mark) */
inline unsigned int PieceTownMarkStands(unsigned int markedId, int writeOwed, int writeFlying)
{
    return (writeOwed != 0 || writeFlying != 0) ? markedId : 0u;
}
/* T-1047 step 5 fold 1: THE RELINK'S POWER CYCLE, AS AN EVENT. BdBuildingSetTownPod reports what it did to a switched-on power piece:
   kCycleNone (not switched on, not a power piece, or off the network: nothing done), kCycleBack (switched off and on again inside the
   one call: the switch is where it was, so the power look sees no change and nothing is reset - a player's own flip noted before the
   relink keeps its ask), kCycleFailed (switched off, and switching it on again failed: it stays off). The step after it: */
const int kCycleNone = 0, kCycleBack = 1, kCycleFailed = 2;
const int kCycleStepNothing = 0, kCycleStepRecordSwitch = 1, kCycleStepLeftOff = 2;
/* recordPowerKnown: the piece's record carries its LIVE power values. A failed switch-on gets the record's switch written once
   (kCycleStepRecordSwitch: the record's LIVE values queued for the K2 drain, or written right after on that drain); with no record
   values it is left off and counted (kCycleStepLeftOff: the power look then sees the off as any switch change) */
inline int PieceTownCycleStep(int cycle, int recordPowerKnown)
{
    if (cycle != kCycleFailed) return kCycleStepNothing;
    return recordPowerKnown != 0 ? kCycleStepRecordSwitch : kCycleStepLeftOff;
}
/* T-1001 (F1054): A PIECE INSIDE A BUILDING FOLLOWS ITS HOST'S TOWN - the engine's own rule (Read): a building's town is the town of
   its TOP parent (0x296900 walks the layout +0x238 / parent hand +0x88 up and reads that building's town hand +0x1D0), a placement
   inside a building takes its host's town (0x4D6300), and setPowerOn 0x2973B0 leaves / joins the grid of the town 0x296900 gives. So
   when a top-level piece's town is re-written (BdBuildingSetTownPod - every relink road), each piece inside it changes town with it: a
   switched-on power piece inside it is switched off BEFORE the host's words change (it leaves the old town's grid) and on AFTER (it joins
   the new one), and the host's new town words are written onto its own town hand, as the engine's placement gives it. Words: */
const int kInsideLeave = 0, kInsideWrite = 1, kInsideKept = 2, kInsideUnread = 3;
/* pieceTop: the piece's own top-level read (0 = stands inside a building; 1 = top-level; -1 = a fault); hostWritten: the host's copy
   (1 = written); wordsRead / sameAsNew: the piece's own town words read, and equal to the new town's */
inline int InsideWordsStep(int pieceTop, int hostWritten, int wordsRead, int sameAsNew)
{
    if (pieceTop != 0 || hostWritten != 1) return kInsideLeave;   /* not a piece inside it, or the host did not move: nothing written */
    if (wordsRead == 0) return kInsideUnread;
    return sameAsNew != 0 ? kInsideKept : kInsideWrite;
}
/* the inside piece's power, as the host's (kCycle*): wasOn = switched off before the host's copy; onAgain = its switch reads on after */
inline int InsidePowerCycle(int wasOn, int onAgain)
{
    if (wasOn == 0) return kCycleNone;
    return onAgain != 0 ? kCycleBack : kCycleFailed;
}
/* one line per inside piece that changed (words written, power re-switched, a fault): the first `cap`, then every 100th */
inline int InsideLineDue(long long n, long long cap) { return (n > 0 && (n <= cap || n % 100 == 0)) ? 1 : 0; }
/* fold (review LOW 3): a host's interior list - hasInterior: Building+0x1F0 not 0 (1), 0 none, -1 a fault; listed: the list's own size
   (-1 = it did not read). A host with an interior whose list does not read (or whose interior does not read) is counted, never taken for
   "nothing inside" */
const int kInsideListNone = 0, kInsideListRead = 1, kInsideListUnread = 2;
inline int InsideListStep(int hasInterior, int listed)
{
    if (hasInterior == 0) return kInsideListNone;
    return (hasInterior > 0 && listed >= 0) ? kInsideListRead : kInsideListUnread;
}
/* fold (review MED 1): the host's look (its record's kTlSame step - it stands in its town): 1 = this piece inside it is set to the host's
   town (its own words read and are not the host's town's: it loaded before its host - 0x296900 then read its OWN words and it joined that
   town's grid - or a road missed it); 0 = nothing (not an inside piece, words unread, or already the host's town) */
inline int InsideLookStep(int pieceTop, int wordsRead, int sameAsHost)
{
    return (pieceTop == 0 && wordsRead != 0 && sameAsHost == 0) ? 1 : 0;
}

/* ---- A PLAYER FARM'S CROP ON ITS RECORD ----
   A player farm's growth, death, plant start and plants harvested ride its piece record's LIVE part (flag bit 6): its ONE source for a game
   entering its area. The writer is the farm's writer (items.cpp FarmWriterHere, the box rule's ladder); it writes at each clear event - a
   harvest, a replant (resetFarm 0xE48A0: a new plant start, growth back to it, death and harvested to 0), the crop starting to die - and
   at each kPieceLiveFarmBands step of growth or death by the band rule power on player pieces uses (PieceLiveBandLeftOf, full 1). Every
   other game lays the record's crop onto its farm at the area's apply and at each newer record. Between records a non-writer's farm does
   not grow on its own: its growth tick is held (farm.cpp detour_update). The live FARM carries no player farm's crop (farmwire.h
   FarmPublishDueOf / FarmApplyCrop): the record is its one road, on every game. */
inline void PieceFarmClear(PieceLive* l)
{
    if (l == 0) return;
    l->hasFarm = 0; l->farmGrowth = 0.0f; l->farmDeath = 0.0f; l->farmStart = 0.0f; l->farmHarvested = 0; l->farmAt = 0u;
}
/* the crop of from into *to (everything else of *to kept) */
inline void PieceFarmCopy(PieceLive* to, const PieceLive& from)
{
    if (to == 0) return;
    PieceFarmClear(to);
    if (from.hasFarm == 0) return;
    to->hasFarm = 1; to->farmGrowth = from.farmGrowth; to->farmDeath = from.farmDeath; to->farmStart = from.farmStart; to->farmHarvested = from.farmHarvested;
    to->farmAt = from.farmAt;
}
/* the crop as a farm reads it into *l: 1 = in range and set (hasFarm 1, its clock minute not known: the caller sets farmAt), 0 = refused
   (*l's crop not known) */
inline int PieceFarmSet(PieceLive* l, float growth, float death, float start, int harvested)
{
    if (l == 0) return 0;
    PieceFarmClear(l);
    if (!PrLiveFarmFloatOk(growth) || !PrLiveFarmFloatOk(death) || !PrLiveFarmFloatOk(start) || harvested < 0 || harvested > kPrLiveFarmMaxHarvested) return 0;
    l->hasFarm = 1; l->farmGrowth = growth; l->farmDeath = death; l->farmStart = start; l->farmHarvested = harvested;
    return 1;
}
/* the clear events between the crop written (sent) and the crop now: always a write */
const int kPfeNone = 0, kPfeHarvest = 1, kPfeReplant = 2, kPfeDying = 3, kPfeFirst = 4;
inline const char* PieceFarmEventName(int e)
{
    return e == kPfeHarvest ? "harvest" : e == kPfeReplant ? "replant" : e == kPfeDying ? "dying" : e == kPfeFirst ? "first" : "step";
}
/* kPfeFirst: nothing written yet; kPfeReplant: the engine's replant (resetFarm 0xE48A0, the only writer of plant start besides the load:
   every plant's age drawn anew as random x -0.2, plant start their lowest, plants harvested 0) - a new plant start or fewer plants
   harvested; kPfeHarvest: more plants harvested; kPfeDying: death started (from 0) - else kPfeNone. Death falling (a watered crop
   recovering, update 0xE5540: death under 0.6 falls each frame) and growth falling are no event: the band rule writes them */
inline int PieceFarmEvent(const PieceLive& sent, const PieceLive& now)
{
    if (now.hasFarm == 0) return kPfeNone;
    if (sent.hasFarm == 0) return kPfeFirst;
    if (now.farmStart != sent.farmStart || now.farmHarvested < sent.farmHarvested) return kPfeReplant;
    if (now.farmHarvested > sent.farmHarvested) return kPfeHarvest;
    if (!(sent.farmDeath > kPrLiveEps) && now.farmDeath > kPrLiveEps) return kPfeDying;
    return kPfeNone;
}
/* growth's band rule: under ripe (1) against full 1; at or past ripe both, the growth past 1 in its own hundredths from 1 - the update
   (0xE5540) grows a ripe crop on from 1 to its rot point (2, where death starts), so the record carries the real value */
inline int PieceFarmGrowthLeft(float s, float v)
{
    if (s >= 1.0f && v >= 1.0f) return PieceLiveBandLeftOf(s - 1.0f, v - 1.0f, 1.0f, kPieceLiveFarmBands);
    return PieceLiveBandLeftOf(s, v, 1.0f, kPieceLiveFarmBands);
}
/* 1 = the crop now is a change to write against the crop written (sent): a clear event (PieceFarmEvent), or growth (PieceFarmGrowthLeft)
   or death leaving its written band of kPieceLiveFarmBands, up or down (reaching full or empty at once, any other band half a band past
   its edge). A crop not known now: no write */
inline int PieceFarmDue(const PieceLive& sent, const PieceLive& now)
{
    if (now.hasFarm == 0) return 0;
    if (PieceFarmEvent(sent, now) != kPfeNone) return 1;
    if (PieceFarmGrowthLeft(sent.farmGrowth, now.farmGrowth) != 0) return 1;
    if (PieceLiveBandLeftOf(sent.farmDeath, now.farmDeath, 1.0f, kPieceLiveFarmBands) != 0) return 1;
    return 0;
}
/* 1 = exactly the same crop (both not known counts as the same) */
inline int PieceFarmSame(const PieceLive& a, const PieceLive& b)
{
    if ((a.hasFarm != 0) != (b.hasFarm != 0)) return 0;
    if (a.hasFarm == 0) return 1;
    return (a.farmGrowth == b.farmGrowth && a.farmDeath == b.farmDeath && a.farmStart == b.farmStart && a.farmHarvested == b.farmHarvested) ? 1 : 0;
}
/* THE APPLY SIDE: 1 = a record's crop is laid onto this game's farm - the record carries one (recHasFarm), and either it is the area's
   first apply here (firstAfterLoad: the record outranks the area save's crop on every game, the writer's too) or this game does not write
   the farm (writerHere 0: a newer record moves a held farm; the writer's own engine is never fought). seenSkip: a generation this game
   is already past */
inline int PieceFarmApplyRule(int recHasFarm, int seenSkip, int firstAfterLoad, int writerHere)
{
    if (recHasFarm == 0 || seenSkip != 0) return 0;
    return (firstAfterLoad != 0 || writerHere == 0) ? 1 : 0;
}
/* the generation order of the crop laid on a farm here: 1 = a record of generation gen is newer than the last laid (lastGen; haveLast 0 =
   none laid this load) and may be laid; 0 = the same or older (never laid over a newer one) */
inline int PieceFarmGenNewer(int haveLast, unsigned int lastGen, unsigned int gen)
{
    return (haveLast == 0 || gen > lastGen) ? 1 : 0;
}
/* A GAME TAKING THE WRITER ROLE (build.cpp PieceRecFarmNote, on the farm's writer, before any write): 1 = the stored record's crop is
   laid on the farm first - the record carries a crop (recHasFarm) another game wrote (recWriterOther) of a generation newer than the
   last laid here this load (haveLaid 0: none laid), unless it is the very crop this game last wrote (sameAsMine: another game's write
   of the piece carried it on unchanged). 0 = the farm already shows it, or the crop is this game's own */
inline int PieceFarmTakeLay(int recHasFarm, int recWriterOther, int sameAsMine, int haveLaid, unsigned int laidGen, unsigned int recGen)
{
    if (recHasFarm == 0 || recWriterOther == 0 || sameAsMine != 0) return 0;
    return (haveLaid == 0 || recGen > laidGen) ? 1 : 0;
}
/* THE LOAD CATCH-UP FROM THE RECORD (farm.cpp FarmRecordLay at the area's first lay). The farm's load (0xE3DA0) runs the engine's
   catch-up (timeSkip 0xDF6A0) for the hours since the farm's SAVE: the clock's minute count (0x66C070) / 60 (its divisor, 0x141688854)
   less the save time, only when that is over 1 hour (0x14167B308). Once the record's crop is laid, the catch-up owed is the hours
   since the RECORD's minute recAt: 1 = run it for *hours (the same floor); 0 = none (the record's minute not known, not past, or at or
   under the floor) */
const float kFarmClockMinutesPerHour = 60.0f;   /* 0xE3DA0's divisor of the clock's minute count */
const float kFarmCatchUpFloorHours = 1.0f;      /* 0xE3DA0: no catch-up for this many hours or fewer */
inline int PieceFarmCatchUp(unsigned int recAt, unsigned int nowMin, float* hours)
{
    if (hours != 0) *hours = 0.0f;
    if (recAt == 0u || nowMin <= recAt) return 0;
    const float h = (float)(nowMin - recAt) / kFarmClockMinutesPerHour;
    if (!(h > kFarmCatchUpFloorHours)) return 0;
    if (hours != 0) *hours = h;
    return 1;
}
/* THE WAIT OF A FARM'S HELD LOAD CATCH-UP (build.cpp PieceRecFarmLayOwed, farm.cpp FarmDrain): 1 = it waits; 0 = it may run (where
   this game writes the farm). single: a single-player game (nothing waits). areaDone: the farm's area has all its records here and
   they are applied (build.cpp g_pcaDone, set once StoreAreaDoneSec answers for the area); haveSlot: a world-server link (none: no
   records come, nothing waits for them). pending: its record's crop is queued to be laid. recHasFarm: the stored record carries a crop
   (not removed); laidThisLoad: a crop is laid on it since its area loaded. listFull: the laid list or the lay queue is full - whether
   it was laid is not kept then, so the area's records alone answer */
inline int PieceFarmLayOwed(int single, int haveSlot, int areaDone, int pending, int recHasFarm, int laidThisLoad, int listFull)
{
    if (single != 0) return 0;
    if (areaDone == 0) return (haveSlot != 0) ? 1 : 0;
    if (pending != 0) return 1;
    return (recHasFarm != 0 && laidThisLoad == 0 && listFull == 0) ? 1 : 0;
}

/* ---- T-1429 (H-T1429-machineprog; F1719 / F1720 / F1721) -> T-1587 rule 14 (owner 2026-12-09 "the server always wins"; F2526): THE
   RECORD AGAINST THE LOADED SAVE ----
   A machine's work (a producer's bar and work state, its stocks and battery, a bench order's progress) reaches its record in bands; the
   values noted since the last band are flushed to the record before every save that uploads an area (a plain save, an area's own write,
   the created save, the leave save - build.cpp PcrFlushMark). The record wins whenever it exists: 1 = the record's machine values are
   taken. The age comparison that kept the save on an older or tied seq, or by this game's clock with no seqs, is gone (recordKept 0: no
   record here - nothing to take). */
inline int PieceLiveRecordWins(int recordKept)
{
    return recordKept != 0 ? 1 : 0;
}
/* THE LEAVE SAVE'S PIECE FLUSH (T-1429 B). Each piece the leave save marked (as an area unload marks it - PcrLiveUnload, PcrWorkFlush,
   PcrDoorsUnload, the build stopped) is, at each drain tick: sent and its write stored (kPlfConfirmed: no mark left, no write unanswered),
   waiting (kPlfWaits: still marked and not held, or a write in flight - the leave save's drain waits for it), or held (kPlfHeld: still
   marked but this game is not its writer - it is never sent from here and is not waited for; its record keeps the writer's values) */
const int kPlfConfirmed = 0, kPlfWaits = 1, kPlfHeld = 2;
inline int PieceLeaveFlushState(int marked, int held, int inFlight)
{
    if (inFlight != 0) return kPlfWaits;
    if (marked == 0) return kPlfConfirmed;
    return held != 0 ? kPlfHeld : kPlfWaits;
}

}   /* namespace piecerec */

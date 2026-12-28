#pragma once
/* src/common/boxrec.h - ONE BOX'S CONTENTS AS ONE WORLD-SERVER RECORD (a storage box, a shop's stock or a cage's prisoner).
 *
 * One record per box, id `box.<sx>.<sy>.#<hash>.<x10>.<z10>`: the box's position key (poskey.h, `<sid>@<sx>,<sy>@<x10>,<z10>,<y10>`)
 * WITHOUT its height part, because the game matches boxes on sector, record, x and z only (items.cpp BoxKeyNearKey). A PLAYER'S BOX
 * (a storage box whose record names an owner slot) has id `box.<sx>.<sy>.#<hash>.<x10>.<z10>.<y10>` - its height included, as a
 * player-built piece's id is (piecerec.h), because a player's chests stack; a player box's key must carry a height. A player record
 * stored under the id without the height (written by protocol 113 games) is read as that box's record (BoxIntakeJudge kBiLegacy)
 * until the box's next write lands under the new id and the old id is removed. Every id has the
 * record name ALWAYS in its hashed form ('#' + 8 lower-case hex digits of poskey::SidHash32; a key that already carries the hashed
 * form keeps it). Always hashing gives one box one id whatever its key's length (the wire hashes a name only when the key WITH its
 * height is long, so choosing by length would give one box two ids), and makes every id its own file name (no two ids differ only
 * in letter case or punctuation). Numbers are plain decimal with no leading zero; x10 and z10 may be negative. The record's bytes
 * are its payload (the `.platoon` file on the world server, message 28 RECORD on the wire), laid out as:
 *
 *   HEADER (little-endian):
 *     u32 marker 'BOX1' | u32 format (kBrFormat) | u32 generation | i32 writer slot | u8 kind (kBrKindBox / Shop / Cage) |
 *     i32 owner slot (-1 = nobody's; else the player whose game writes the box while it is loaded there, boxowner.h) |
 *     u32 length + the full position key (1..kBrKeyMax bytes, no control byte, height included as the writer had it) |
 *     u32 flags (kBrFlagSeed: built from the writer's own box, not from a stored record; kBrFlagRetired: a bit games of protocol 116
 *     and earlier set, read and ignored, never written; kBrFlagUndos: an undo list follows the body, a shop's record only;
 *     kBrFlagLedger: the box's ledger follows the body and any undo list; kBrFlagLock: the box's LOCK BLOCK ends the record) |
 *     u32 body length
 *   BODY (body length bytes): one PARITY_BOX answer (paritywire.h EncodeParityBox) with status CONTENTS and the header's key -
 *     the item rows with their stolen marks, uniforms, crafters and backpacks' contents. At most kBrMaxRows items.
 *   UNDO LIST (only with kBrFlagUndos): u32 count (1..kBrUndoMax) + count x {u32 asker | u32 epoch | u32 request id}, no key twice -
 *     the cancelled shop trades (shoprec.h) whose undo these contents already hold. It goes into the box's record in the same write
 *     as the undo's change to the box and is carried by every later write of the box until the shop record has the undo stored done,
 *     so a game that loads an older save (the box's stock then comes from this record) never applies the undo a second time.
 *   LEDGER (only with kBrFlagLedger): THE BOX'S LEDGER below ('BJLD' ...), after the undo list when both are there.
 *   TOWN STAMP (only with kBrFlagTown): u32 length + the placed town's key (1..kBrTownStrMax bytes) | u32 the town's reset count
 *     (townverwire.h TownVer.resets) the writer's copy of the box was BUILT with (or the stamp of the stored record it holds, when
 *     higher) - only for a box no player owns standing inside one of that town's buildings. It ends the record, after the lock block.
 *     A town reset (a new version, its count raised) rebuilds the area and deals the box fresh loot and lock, so a stored record stamped
 *     with a lower count than the one this game's copy was built with is not laid (BoxTownResetSkip). A record without it (written
 *     before it existed, or a box in no town building) reads as stamp 0.
 *   LOCK BLOCK (only with kBrFlagLock, T-1061, world-server protocol 145): the box's lock as its writer's engine holds it - u8 locked |
 *     u8 broken | i32 lock level (0..kBrLockLevelMax) | f32 hardness (finite) - after the undo list and the ledger. A box with no
 *     lock object, and a cage (its lock is its own cage record's, cagerec.h - T-860), carries none. A record written before it existed has
 *     none: each game keeps its own lock until the writer next writes the box.
 *   Nothing else may follow. A record with neither is byte for byte the form written before either existed. The whole record is at
 *   most kBrMaxBytes.
 *
 * A record that is cut short, carries an unknown marker, format, flag, kind or slot, names a key that is not a position key, holds
 * a body that is not one whole CONTENTS answer for that key or whose digest is not its items' own, has more items than the cap,
 * carries an undo list that is empty, over its cap, names a key twice or is on a record not a shop's, carries a ledger flag with no
 * whole ledger, carries a lock flag with no whole valid lock block or on a cage's record, or has bytes after its body (after its undo list, after its ledger) DECODES TO REFUSED: the caller gets no header and no item - never part of the box. The encoder writes
 * a box whole or not at all (a box missing some of its items would be the loss this record exists to end).
 *
 * THE WORLD SERVER'S RULE (BoxAcceptRule): ONE WRITER at a time, as boxowner.h. While the box's owner player's game has the box's
 * area loaded, only that owner's game may write or remove the box; otherwise only the area's holder may. A SEED is taken only when
 * no record of that id exists, judged against the owner the seed names (so a game may name itself the owner only while its game has
 * the area loaded; otherwise only the holder seeds); a shop or a cage never has an owner, and no write changes the kind of a box a
 * player owns (T-1130: a box no player owns, stored and sent, may change kind - each game labels it from its own shop list, filled
 * some seconds after a load - unless the change drops the stored record's undo list, an older game's write). Any later write must be an update
 * (not a seed) from the one writer of the stored record (its stored owner is the one tested), with a generation higher than the
 * stored one - an equal generation is taken only as a harmless repeat of the very same bytes, and then nothing is written; only the
 * area's holder may change a record's owner. A removal is taken from the stored record's owner or the area's holder (BoxMayRemove). A refused write
 * is answered with message kMsgBoxRefuse {str id | u32 reason | u32 stored generation | u32 sent generation}; a taken write (and the very
 * same bytes again) with message kMsgBoxTaken {str id | u32 generation} - the writer treats its write as stored only once that arrives.
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "poskey.h"      /* the record name's hash, its hashed form and the sid room */
#include "paritywire.h"  /* the PARITY_BOX item list the record carries as its body */
#include "tickage.h"     /* a stamp's age on the tick clock, 0 for a stamp later than the clock */

namespace coopbrec {

const unsigned int kProtocol = 232;            /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries box records and BOX_REFUSE (a record may carry its undo
                                                 list, kBrFlagUndos, and its ledger, kBrFlagLedger) */


const unsigned int kMsgBoxRefuse = 72u;       /* world server -> the writer: its box record was not taken, and why */
const unsigned int kMsgBoxTaken = 80u;        /* world server -> the writer: its box record of that generation is stored */
const unsigned int kMsgBoxAsk = 81u;          /* a game -> world server, after a link loss: for these boxes, my newest stored write? */
const unsigned int kMsgBoxStale = 109u;       /* the box's writer -> world server: its box could not be written as it stands; {str id | u32 base generation | u32 why} (BOX_STALE below) */
const unsigned int kMsgBoxAsked = 82u;        /* world server -> that game: {str id | u32 generation | u32 pending} - its slot's newest accepted write (0 none) */

const unsigned int kBrMarker = 0x31584F42u;   /* 'B','O','X','1' little-endian */
const unsigned int kBrFormat = 1u;
const unsigned int kBrMaxRows = 65535u;       /* items one box record holds: every item the body's u16 count carries (a PARITY_BOX answer keeps
                                                 cooppar::kParityMaxItems) */
const unsigned int kBrBagMaxRows = 65535u;    /* one pack's rows in a box record, every level counted (a BAGN parent is a u16) */
const int kBrBagMaxDepth = 16;                /* pack levels under a box item in a box record */
const unsigned int kBrBagMaxCell = 65536u;    /* a pack row's cell in a box record */
const unsigned int kBrBagMaxQty = 0x7FFFFFFFu;   /* a pack row's quantity in a box record: any the game's own count holds */
const unsigned int kBrTextMax = 255u;         /* a name in a box record (section, records, a pack row's names): all a u8 length carries */
const unsigned int kBrMaxBytes = 31u << 20;   /* 31 MiB per record (T-1533 O6 / gap 7, store protocol 196; 256 KB before, which a full chest of
                                                 packs passed, leaving the chest with no record at all): the largest a record can be and still
                                                 cross the link whole as one RECORD - livefirst::kJoinMax (32 MiB, ENet's packet cap) less a MiB
                                                 for the RECORD envelope (the suite checks the sum). The largest general chest (18 x 18 = 324
                                                 cells, F728) of items with every field and mark at the plugin's bounds fits with room for about
                                                 two hundred packs of 256 rows each (the suite measures it); a chest past even this is still written whole or not at all, and said */
const unsigned int kBrFlagSeed = 1u;
const unsigned int kBrFlagRetired = 2u;       /* set by games of protocol 116 and earlier on a write after the writer role moved: a
                                                 stored record carrying it still reads; no write carries it */
const unsigned int kBrFlagUndos = 4u;         /* an undo list follows the body (a shop's record only); the encoder sets it from the list */
const unsigned int kBrUndoMax = 64u;          /* undo keys one record carries (twice the shop record's owed cap, shoprec kSrOwedCap) */
const unsigned int kBrFlagLedger = 8u;        /* the record ends with its ledger (THE BOX'S LEDGER below), after any undo list: set by the
                                                 encoder exactly when it is given one */
const unsigned int kBrFlagLock = 16u;         /* T-1061: the record ends with the box's lock block (A CHEST'S LOCK below), after any undo list
                                                 and ledger: set by the encoder exactly when the header says hasLock. A reader of protocol 144
                                                 refuses the flag (BoxHeaderValid) - the protocol 145 bump keeps such a reader out */
const unsigned int kBrFlagTown = 32u;         /* the record ends with its town stamp (TOWN STAMP above), after any lock block: set by the
                                                 encoder exactly when the header says hasTown */
const unsigned int kBrFlagMarksStale = 64u;   /* written by a game that sends BOX_STALE when it cannot write the box: a record without it may be
                                                 older than its area's copy with nothing saying so (keptbox.h) */
const unsigned int kBrTownStrMax = 256u;      /* a town key or version in the stamp (townverwire.h kTvStrMax is no longer) */
const unsigned int kBrLockBytes = 10u;        /* u8 locked | u8 broken | i32 level | f32 hardness */
const int kBrLockLevelMax = 100000;           /* as doorrec.h kDrLevelMax: the engine clamps a new lock to 0..100, a save may hold more */
const float kBrLockNumMax = 1.0e7f;
const unsigned int kBrKeyMax = (unsigned int)cooppar::kParityStrMax;   /* the body carries the key behind a u8 length */
const unsigned int kBrFixedBytes = 25u;       /* marker, format, generation, writer, kind, owner, key length */
const unsigned int kBrHeaderMaxBytes = kBrFixedBytes + kBrKeyMax + 8u;   /* the longest header: what the server reads back from a file */
const unsigned int kBrIdMax = 128u;           /* longer than any id MakeBoxRecId makes (at most 41 bytes) */
const int kBrMaxSector = 63;
const int kBrMaxSlot = 65535;
const int kBrKindBox = 0, kBrKindShop = 1, kBrKindCage = 2, kBrKindMax = 2;
/* the limits a box record's item list is held to (paritywire.h ParityLimits, bagwire.h BagLimits): its own, not a PARITY_BOX answer's */
inline coopbag::BagLimits BoxBagLimits()
{
    coopbag::BagLimits L;
    L.maxRows = kBrBagMaxRows; L.maxSection = kBrTextMax; L.maxSid = kBrTextMax; L.maxQty = kBrBagMaxQty; L.maxCell = kBrBagMaxCell;
    L.maxTail = kBrBagMaxRows; L.maxDepth = kBrBagMaxDepth;
    L.markMax = kBrTextMax; L.crafterMax = kBrTextMax;   /* a mark's or crafter's name the game holds rides whole (a trade's stay at 95) */
    return L;
}
inline cooppar::ParityLimits BoxLimits()
{
    cooppar::ParityLimits L;
    L.maxItems = kBrMaxRows; L.tailMax = kBrMaxRows; L.bag = BoxBagLimits();
    return L;
}
const int kBrNumDigitsMax = 9;                /* a tenth of a world unit past 1e7 units is a bad read (poskey.h); 9 digits never overflow */

/* decode results: anything but kBrOk is a refused record */
const int kBrOk = 0, kBrShort = 1, kBrBadMarker = 2, kBrBadFormat = 3, kBrBadHeader = 4, kBrOverCap = 5, kBrBadBody = 6,
          kBrTrailing = 7, kBrTooBig = 8, kBrBadDigest = 9, kBrBadUndos = 10, kBrBadLock = 11, kBrDecodeMax = 11;

/* the world server's answers */
const int kBrAccept = 0, kBrRefuseBadId = 1, kBrRefuseUnreadable = 2, kBrRefuseWrongBox = 3, kBrRefuseWriter = 4,
          kBrRefuseSeedExists = 5, kBrRefuseNoRecord = 6, kBrRefuseNotWriter = 7, kBrRefuseOlder = 8, kBrRefusePosition = 9,
          kBrRefuseOwnerChange = 10, kBrRefuseOwnerKind = 11, kBrRefuseSameGen = 12,
          kBrRepeat = 13,                  /* not a refusal: the very same bytes again at the stored generation - nothing is written */
          kBrRefuseKindChange = 14,
          kBrRefuseHeld = 15,           /* T-1429 review fold F1612 item 2 (protocol 174, unreleased - design b's unused aheadOfArea, never released, gives way): the stored
                                           camp pieces record's file is held by another program - the writer writes again at its next event */
          kBrRefuseNotNext = 16,        /* T-1590 (protocol 203): its generation is not the stored one + 1 (townpop.h TownPopJudgeWrite) */
          kBrRefuseSaleLower = 17,      /* T-965 (protocol 226): a counter's sale total (BoxSale) lower than the stored one, of another line under the same owner, or of an owner the record does not name */
          kBrJudgeMax = 17;

/* one cancelled shop trade whose undo a shop's box contents hold: the asker's slot, its process epoch and the request id */
struct BoxUndoKey { unsigned int asker, epoch, id; };
inline int BoxUndoHas(const std::vector<BoxUndoKey>& v, unsigned int asker, unsigned int epoch, unsigned int id)
{
    for (size_t i = 0; i < v.size(); ++i) if (v[i].asker == asker && v[i].epoch == epoch && v[i].id == id) return 1;
    return 0;
}
/* T-1061: a box's lock (the engine's DoorLock of the box: +0x20 locked, +0x21 broken, +0x00 level, +0x04 hardness) */
struct BoxLock
{
    int locked, broken, level;
    float hardness;
    BoxLock() : locked(0), broken(0), level(0), hardness(0.0f) {}
};
struct BoxHeader
{
    unsigned int format, flags, generation;
    int writerSlot, kind, ownerSlot;
    std::string key;                 /* the full position key, height included */
    unsigned int bodyBytes;          /* filled by the decoder */
    std::vector<BoxUndoKey> undos;   /* the undo list (kBrFlagUndos), oldest first; empty = none */
    int hasLock;                     /* T-1061: the record carries the lock block (kBrFlagLock); filled by DecodeBoxRecord, read by the encoder */
    BoxLock lock;
    int hasTown;                     /* the record carries the town stamp (kBrFlagTown); filled by DecodeBoxRecord, read by the encoder */
    std::string townKey;             /* the stamp: the placed town's key */
    unsigned int townResets;         /* and the town's reset count the contents were built under */
    BoxHeader() : format(kBrFormat), flags(0), generation(0), writerSlot(0), kind(kBrKindBox), ownerSlot(-1), bodyBytes(0), hasLock(0), hasTown(0), townResets(0) {}
};

/* the parts of a position key */
struct BoxKeyParts
{
    std::string sid;
    int sx, sy, haveY;
    long x10, z10, y10;
    BoxKeyParts() : sx(0), sy(0), haveY(0), x10(0), z10(0), y10(0) {}
};

/* ---- text and numbers ---- */
inline bool BrTextOk(const std::string& s, size_t max)
{
    if (s.empty() || s.size() > max) return false;
    for (size_t i = 0; i < s.size(); ++i)
    {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7F) return false;
    }
    return true;
}
/* One optionally-signed decimal integer in s[*at, end), advancing *at past it. strict = only the spelling BrLongText makes (no
   leading zero, no "-0"). 1 read, 0 not a number. */
inline int BrParseLong(const std::string& s, size_t* at, size_t end, int strict, long* out)
{
    size_t i = *at;
    int neg = 0;
    if (i < end && s[i] == '-') { neg = 1; ++i; }
    const size_t first = i;
    long v = 0;
    while (i < end && s[i] >= '0' && s[i] <= '9')
    {
        if ((int)(i - first) >= kBrNumDigitsMax) return 0;
        v = v * 10 + (long)(s[i] - '0');
        ++i;
    }
    if (i == first) return 0;
    if (strict != 0 && ((s[first] == '0' && i - first > 1) || (neg != 0 && v == 0))) return 0;
    *at = i;
    *out = neg ? -v : v;
    return 1;
}
inline std::string BrLongText(long v)
{
    char b[32];
    std::sprintf(b, "%ld", v);
    return std::string(b);
}

/* ---- the position key ---- */
/* A key taken apart, reading the two '@' separators FROM THE RIGHT (a record name may hold an '@'), the height optional - the
   same reading as the game's resolver. 1 = parsed (sector 0..63, sid 1..poskey::kSidRoom-1 bytes), 0 = not a position key. */
inline int BoxKeyParse(const std::string& key, BoxKeyParts* out)
{
    const size_t at2 = key.rfind('@');
    if (at2 == std::string::npos || at2 == 0) return 0;
    const size_t at1 = key.rfind('@', at2 - 1);
    if (at1 == std::string::npos || at1 == 0) return 0;
    BoxKeyParts k;
    k.sid = key.substr(0, at1);
    if (!BrTextOk(k.sid, (size_t)poskey::kSidRoom - 1)) return 0;
    size_t p = at1 + 1;
    long a = 0, b = 0;
    if (BrParseLong(key, &p, at2, 0, &a) == 0 || p >= at2 || key[p] != ',') return 0;
    ++p;
    if (BrParseLong(key, &p, at2, 0, &b) == 0 || p != at2) return 0;
    if (a < 0 || a > kBrMaxSector || b < 0 || b > kBrMaxSector) return 0;
    k.sx = (int)a; k.sy = (int)b;
    p = at2 + 1;
    if (BrParseLong(key, &p, key.size(), 0, &k.x10) == 0 || p >= key.size() || key[p] != ',') return 0;
    ++p;
    if (BrParseLong(key, &p, key.size(), 0, &k.z10) == 0) return 0;
    if (p < key.size() && key[p] == ',') { ++p; if (BrParseLong(key, &p, key.size(), 0, &k.y10) == 0) return 0; k.haveY = 1; }
    if (p != key.size()) return 0;
    if (out) *out = k;
    return 1;
}

/* ---- the record id ---- */
/* any spelling of the prefix counts (file names ignore case, so "Box.3.4..." would land on box.3.4...'s files); only the
   lower-case spelling MakeBoxRecId makes parses, so another spelling meets the box rules and is refused by them */
inline bool IsBoxRecId(const std::string& id)
{
    static const char kPrefix[] = "box.";
    if (id.size() < 4) return false;
    for (size_t i = 0; i < 4; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
inline std::string BoxRecIdOf(const std::string& sid, int sx, int sy, long x10, long z10)
{
    return "box." + BrLongText((long)sx) + "." + BrLongText((long)sy) + "." + sid + "." + BrLongText(x10) + "." + BrLongText(z10);
}
/* 1 = the id is exactly a spelling MakeBoxRecIdFor makes (the sector, the sid field, x10 and z10 into the outputs that are not 0;
   *haveY 1 and *y10 the height when the id carries one - a player's box); 0 = not a box record id (outputs untouched). The sid field
   must be the hashed form, '#' + exactly 8 lower-case hex digits (it holds no '.'). */
inline int BoxRecIdParse(const std::string& id, int* sx, int* sy, std::string* sid, long* x10, long* z10, long* y10 = 0, int* haveY = 0)
{
    if (id.size() > kBrIdMax || id.compare(0, 4, "box.") != 0) return 0;
    size_t at = 4;
    long a = 0, b = 0;
    if (BrParseLong(id, &at, id.size(), 1, &a) == 0 || at >= id.size() || id[at] != '.') return 0;
    ++at;
    if (BrParseLong(id, &at, id.size(), 1, &b) == 0 || at >= id.size() || id[at] != '.') return 0;
    ++at;
    if (a < 0 || a > kBrMaxSector || b < 0 || b > kBrMaxSector) return 0;
    const size_t dx = id.find('.', at);
    if (dx == std::string::npos || dx <= at) return 0;
    const std::string s = id.substr(at, dx - at);
    if (poskey::IsHashedSidField(s.c_str()) == 0) return 0;
    long x = 0, z = 0, y = 0;
    int hy = 0;
    size_t p = dx + 1;
    if (BrParseLong(id, &p, id.size(), 1, &x) == 0 || p >= id.size() || id[p] != '.') return 0;
    ++p;
    if (BrParseLong(id, &p, id.size(), 1, &z) == 0) return 0;
    if (p < id.size())
    {
        if (id[p] != '.') return 0;
        ++p;
        if (BrParseLong(id, &p, id.size(), 1, &y) == 0 || p != id.size()) return 0;
        hy = 1;
    }
    if (sx) *sx = (int)a;
    if (sy) *sy = (int)b;
    if (sid) *sid = s;
    if (x10) *x10 = x;
    if (z10) *z10 = z;
    if (y10) *y10 = y;
    if (haveY) *haveY = hy;
    return 1;
}

/* The record id of the box a position key names, its record name always in the hashed form (kept as it is when the key already
   carries that form, so both texts of one key give one id). withHeight 0: the height left out (a box no player owns); 1: the height
   included (a player's box) - "" when the key carries no height. "" when the key is not a position key. */
inline std::string MakeBoxRecIdFor(const std::string& fullKey, int withHeight)
{
    if (!BrTextOk(fullKey, kBrKeyMax)) return std::string();
    BoxKeyParts k;
    if (BoxKeyParse(fullKey, &k) == 0) return std::string();
    std::string field = k.sid;
    if (poskey::IsHashedSidField(field.c_str()) == 0)
    {
        char hashed[16];
        int at = poskey::AppendStr(hashed, (int)sizeof hashed, 0, "#");
        at = poskey::AppendHex8(hashed, (int)sizeof hashed, at, poskey::SidHash32(field.c_str()));
        if (at < 0) return std::string();
        field = hashed;
    }
    if (withHeight != 0 && k.haveY == 0) return std::string();
    std::string id = BoxRecIdOf(field, k.sx, k.sy, k.x10, k.z10);
    if (withHeight != 0) id += "." + BrLongText(k.y10);
    return BoxRecIdParse(id, 0, 0, 0, 0, 0) != 0 ? id : std::string();
}
/* the id of a box no player owns (no height) */
inline std::string MakeBoxRecId(const std::string& fullKey) { return MakeBoxRecIdFor(fullKey, 0); }
/* 1 = a player's box: a storage box whose record names an owner slot */
inline int BoxIsPlayerRec(int kind, int ownerSlot) { return (kind == kBrKindBox && ownerSlot >= 0) ? 1 : 0; }
/* ---- validity ---- */
inline bool BrSlotOk(int slot) { return slot >= 0 && slot <= kBrMaxSlot; }
inline bool BoxHeaderValid(const BoxHeader& h)
{
    return h.format == kBrFormat && (h.flags & ~(kBrFlagSeed | kBrFlagRetired | kBrFlagUndos | kBrFlagLedger | kBrFlagLock | kBrFlagTown | kBrFlagMarksStale)) == 0 && BrSlotOk(h.writerSlot)
        && (h.ownerSlot == -1 || BrSlotOk(h.ownerSlot)) && h.kind >= 0 && h.kind <= kBrKindMax && ((h.flags & kBrFlagUndos) == 0 || h.kind == kBrKindShop)
        && ((h.flags & kBrFlagLock) == 0 || h.kind != kBrKindCage)
        && !MakeBoxRecIdFor(h.key, BoxIsPlayerRec(h.kind, h.ownerSlot)).empty();
}
/* an undo list a record may carry: at most kBrUndoMax keys, none twice, and only on a shop's record */
inline bool BoxUndoListValid(const std::vector<BoxUndoKey>& v, int kind)
{
    if (v.empty()) return true;
    if (v.size() > kBrUndoMax || kind != kBrKindShop) return false;
    for (size_t i = 0; i < v.size(); ++i)
        for (size_t j = 0; j < i; ++j) if (v[j].asker == v[i].asker && v[j].epoch == v[i].epoch && v[j].id == v[i].id) return false;
    return true;
}
/* the id a record's header names: with the height for a player's box, without it otherwise */
inline std::string BoxRecIdOfHeader(const BoxHeader& h) { return MakeBoxRecIdFor(h.key, BoxIsPlayerRec(h.kind, h.ownerSlot)); }
/* the items' own fields: a real quantity and finite numbers (the PARITY_BOX decoder already refuses an empty base sid) */
inline bool BoxItemsValid(const std::vector<cooppar::ParityItem>& items)
{
    if (items.size() > kBrMaxRows) return false;
    for (size_t i = 0; i < items.size(); ++i)
    {
        const cooppar::ParityItem& it = items[i];
        if (it.baseSid.empty() || it.quantity < 1) return false;
        if (!coopbag::BagFloatOk(it.quality) || !coopbag::BagFloatOk(it.charges)) return false;
    }
    return true;
}

/* ---- bytes ---- */
inline void BrPutU32(std::vector<char>* b, unsigned int v) { const size_t at = b->size(); b->resize(at + 4); std::memcpy(&(*b)[at], &v, 4); }
inline void BrPutStr(std::vector<char>* b, const std::string& s) { BrPutU32(b, (unsigned int)s.size()); b->insert(b->end(), s.begin(), s.end()); }
/* Every test is `size - off < n` with off already <= size. */
inline bool BrGet4(const char* p, size_t size, size_t* off, void* v)
{
    if (*off > size || size - *off < 4) return false;
    std::memcpy(v, p + *off, 4);
    *off += 4;
    return true;
}
inline bool BrGetStr(const char* p, size_t size, size_t* off, unsigned int cap, std::string* s)
{
    unsigned int len = 0;
    if (!BrGet4(p, size, off, &len)) return false;
    if (len > cap || size - *off < (size_t)len) return false;
    s->assign(p + *off, len);
    *off += len;
    return true;
}

/* ---- THE BOX'S LEDGER: WHICH CHANGES A RECORD HOLDS (kBrFlagLedger, after the body) ----
   Every change a game makes to a player's box has an id from the moment it is journalled, before any write carries it: a write carries
   the id of the change it writes (reserved at the box's first mark after this game's previous write or save; a save seals the reserved
   id with the box as it stood - BoxSeal: a change after the save takes a new id, and a later write carries the sealed id exactly only
   when it writes the box as it stood at that save), and the writer that serves another game's journalled ask records that ask's id in
   the very write that carries the change. A record's ledger is the ledger of the record it was written on with the writer's own entries laid
   on top, so a box's line of records carries every id that reached it, per slot (the slot that made the id): the newest kBlMaxPerSlot of
   each slot - an older id reads below the slot's floor. A write built on a record whose ledger this game does not have starts a new
   line, carrying that record's ids (if known) only as doubt; a seed starts a new line. The load of a save asks, for each change it holds
   unresolved: is the change's id in the stored record's ledger (stored), there as doubt (unsure), or absent from the very line the save
   named and above the slot's floor (not stored)?
   marker 'BJLD' | u64 line | u32 flags (kBlFlagCapped: a slot was left out at the slot cap - an absent id reads unsure) | u32 slots |
   per slot, ascending: u32 slot | u64 floor | u32 n | n x u64 id (ascending, each above the floor; the top bit marks doubt) |
   with kBlFlagCraft only: u32 craft count (not 0) | u32 craft product. THE CRAFT COUNT (T-1587): a crafting bench's box holds one
   finish count - raised in the same write as the made item, carried by every later write as the rest of the ledger is, never pushed
   out - and the finished order's product (poskey::SidHash32 of its record id; 0 not read).
   with kBlFlagCraftWork only (last): u32 work flags (kBwBar: the bar is the bench's; kBwHead: the head order's progress is) | f32 bar |
   f32 head progress | u32 head product (poskey::SidHash32 of the head order's record id; 0 = no order at the head, or its id not read) |
   u32 n (0..kBwMaxInputs) | n x f32 input amount - 20 + 4n bytes, at most 84. THE BENCH'S WORK: the current
   order's progress (the bar, *(+0x448)), the head order's progress (its entry +0x0C) and each input record's partly-used amount
   (+0x488 + 0x20 i, count +0x480), read in the same read as the box's contents - the ingredients a work step took out of the input
   sections and the amounts and progress that step left are one fact in one record. The head product names the order (and so the
   recipe) the progress and amounts belong to: a runner lays them only on a bench whose head order makes that product. Only a crafting
   bench's own write sets it; a write of a box that is no crafting bench carries none.
   with kBlFlagSale only (after the craft parts, last): u64 sale line (not 0) | u32 owner slot | u64 total (not 0). THE SALE TOTAL
   (T-965, owner decisions 2132 / 2174 / 2175): what NPCs paid at this counter while its owner's game had not got the area loaded -
   raised by a unit's price in the very write that carries the counter without that unit, carried by every later write as the rest of
   the ledger is, by whichever game writes the box. It belongs to the record's owner slot; a record with another owner, or a seed,
   starts again under a new line. The world server refuses a lower one (BoxSaleJudge) and books what it grew by to the owner
   (moneywire.h BookShop). A record without it reads as total 0 */
const unsigned int kBlMarker = 0x444C4A42u;   /* 'BJLD' */
const unsigned int kBlMaxPerSlot = 64u, kBlMaxSlots = 256u;
const unsigned int kBlFlagCapped = 1u;
const unsigned int kBlFlagCraft = 2u;   /* T-1587 (world-server protocol 220): the ledger ends with the box's craft finish count and product */
const unsigned int kBlFlagCraftWork = 4u;   /* world-server protocol 220: the ledger ends with the crafting bench's work (bar, head progress, input amounts) */
const unsigned int kBlFlagSale = 8u;        /* world-server protocol 226 (T-965): the ledger ends with the counter's sale total */
const unsigned int kBwBar = 1u, kBwHead = 2u, kBwFlagsAll = 3u;
const unsigned int kBwMaxInputs = 16u;      /* as piecerec.h kPrLiveMaxStocks: the input records carried */
const float kBwValueLimit = 1.0e7f;         /* a carried float: a number, finite, no larger than this either way (an input's amount may sit a hair below 0) */
/* a crafting bench's work as its box's write read it (have 0 = none carried) */
struct BoxCraftWork
{
    int have; unsigned int flags; float bar, head; unsigned int prod; unsigned int n; float amt[kBwMaxInputs];
    BoxCraftWork() : have(0), flags(0u), bar(0.0f), head(0.0f), prod(0u), n(0u) { for (unsigned int i = 0; i < kBwMaxInputs; ++i) amt[i] = 0.0f; }
};
inline bool BwValueOk(float v) { return v == v && v >= -kBwValueLimit && v <= kBwValueLimit; }
/* not carried is valid (nothing set); carried: known flags, at most kBwMaxInputs inputs, every value in range, a value not carried 0 (a
   head product only with a head order) */
inline bool BoxCraftWorkValid(const BoxCraftWork& w)
{
    if (w.have == 0) return w.flags == 0u && w.bar == 0.0f && w.head == 0.0f && w.prod == 0u && w.n == 0u;
    if (w.have != 1 || (w.flags & ~kBwFlagsAll) != 0u || w.n > kBwMaxInputs || !BwValueOk(w.bar) || !BwValueOk(w.head)) return false;
    if (((w.flags & kBwBar) == 0u && w.bar != 0.0f) || ((w.flags & kBwHead) == 0u && (w.head != 0.0f || w.prod != 0u))) return false;
    for (unsigned int i = 0; i < w.n; ++i) if (!BwValueOk(w.amt[i])) return false;
    return true;
}
/* 1 = the two carry the same work (both none, or the same flags, values and amounts) */
inline int BoxCraftWorkSame(const BoxCraftWork& a, const BoxCraftWork& b)
{
    if ((a.have != 0) != (b.have != 0)) return 0;
    if (a.have == 0) return 1;
    if (a.flags != b.flags || a.bar != b.bar || a.head != b.head || a.prod != b.prod || a.n != b.n) return 0;
    for (unsigned int i = 0; i < a.n; ++i) if (a.amt[i] != b.amt[i]) return 0;
    return 1;
}
/* WHAT A RUNNER LAYS FROM THE STORED BOX'S WORK onto its bench (benchInputs: the input records the bench holds here; benchHeadProd: the
   product of the bench's head order, 0 none or not read). Nothing unless the stored work's head product is the bench's head product -
   progress or amounts of another order or recipe are never laid; neither with an order at its head (the work carries no head progress,
   kBwHead, and the bench has no order) is the same product, a head product not read never is. Then the
   bar and the head progress when carried (and, for the head, the bench has an order); the amounts only when the stored work names
   exactly the bench's input records. kBwl* bits */
const unsigned int kBwlBar = 1u, kBwlHead = 2u, kBwlAmounts = 4u;
inline unsigned int BoxCraftWorkLayPlan(const BoxCraftWork& w, int benchInputs, int benchHasBar, int benchHasHead, unsigned int benchHeadProd)
{
    const int noHead = (w.prod == 0u && benchHeadProd == 0u && (w.flags & kBwHead) == 0u && benchHasHead == 0) ? 1 : 0;
    if (w.have == 0 || !BoxCraftWorkValid(w) || (noHead == 0 && (w.prod == 0u || w.prod != benchHeadProd))) return 0u;
    unsigned int p = 0u;
    if ((w.flags & kBwBar) != 0u && benchHasBar != 0) p |= kBwlBar;
    if ((w.flags & kBwHead) != 0u && benchHasHead != 0) p |= kBwlHead;
    if (benchInputs >= 0 && (unsigned int)benchInputs == w.n && w.n > 0u) p |= kBwlAmounts;
    return p;
}
/* WHAT A RUNNER EMPTIES before its bench is cleared (layPlan: BoxCraftWorkLayPlan's bits, 0 when the stored box has no work or it was
   refused): every part of the bench's work the stored box's work does not lay - the bar, the head order's progress, the input amounts. A
   game that did not run the bench shows the old runner's live values from the list (display only, never stored); left on the bench they
   would become real at its first step here. Emptied, the bench holds only what the stored box holds. kBwl* bits */
inline unsigned int BoxCraftWorkEmptyPlan(unsigned int layPlan, int benchInputs, int benchHasBar, int benchHasHead)
{
    unsigned int p = 0u;
    if (benchHasBar != 0) p |= kBwlBar;
    if (benchHasHead != 0) p |= kBwlHead;
    if (benchInputs > 0) p |= kBwlAmounts;
    return p & ~layPlan;
}
/* T-1587: THE WRITES OF ONE LAY, value by value (build.cpp PccWorkLay). The bar IS the current-order slot's progress (+0x448's first
   float). On an EMPTY LIST (listCount <= 0) the bar is never laid or emptied: the engine's craft step does nothing there (decomp_2b5a00
   needs count > 0) and never resets an idle bench, and a slot set with progress < 1.0 over an empty list is the T1884 crash shape (the
   window update reads entry 0). An open slot there (progress < 1.0) is only CLOSED, to 1.0 - powerwire.h CraftSlotPlan's rule (the
   engine's finished state); a closed slot (1.0, as a copy keeps it, items.cpp CrSlotCloseIfEmptyPod) is left. The head progress only
   with an order at the head; the bar, head and input amounts take the stored work's value where the lay plan carries it, else 0 where
   the empty plan names it - and each is written only when it differs from the bench's (a value already so is never written). emptied:
   a value the empty plan or a close changed (the lay's own values are not counted there) */
struct BoxCraftWrites
{
    int barWrite; float barTo; int headWrite; float headTo; unsigned int n; int inWrite[kBwMaxInputs]; float inTo[kBwMaxInputs]; int emptied;
    BoxCraftWrites() : barWrite(0), barTo(0.0f), headWrite(0), headTo(0.0f), n(0u), emptied(0) { for (unsigned int i = 0; i < kBwMaxInputs; ++i) { inWrite[i] = 0; inTo[i] = 0.0f; } }
};
inline BoxCraftWrites BoxCraftWorkWrites(const BoxCraftWork& w, unsigned int layPlan, unsigned int emptyPlan, int hasBar, float bar,
                                          long long listCount, float head, int nIn, const float* inputs)
{
    BoxCraftWrites o;
    if (hasBar != 0 && ((layPlan | emptyPlan) & kBwlBar) != 0u)
    {
        if (listCount <= 0) { if (bar < 1.0f) { o.barWrite = 1; o.barTo = 1.0f; o.emptied = 1; } }
        else
        {
            const float to = ((layPlan & kBwlBar) != 0u) ? w.bar : 0.0f;
            if (to != bar) { o.barWrite = 1; o.barTo = to; if ((layPlan & kBwlBar) == 0u) o.emptied = 1; }
        }
    }
    if (listCount > 0 && ((layPlan | emptyPlan) & kBwlHead) != 0u)
    {
        const float to = ((layPlan & kBwlHead) != 0u) ? w.head : 0.0f;
        if (to != head) { o.headWrite = 1; o.headTo = to; if ((layPlan & kBwlHead) == 0u) o.emptied = 1; }
    }
    const int lay = ((layPlan & kBwlAmounts) != 0u) ? 1 : 0;
    if (nIn > 0 && inputs != 0 && (lay != 0 || (emptyPlan & kBwlAmounts) != 0u))
    {
        o.n = (unsigned int)nIn < kBwMaxInputs ? (unsigned int)nIn : kBwMaxInputs;
        if (lay != 0 && w.n < o.n) o.n = w.n;
        for (unsigned int i = 0; i < o.n; ++i)
        {
            const float to = (lay != 0) ? w.amt[i] : 0.0f;
            if (to != inputs[i]) { o.inWrite[i] = 1; o.inTo[i] = to; if (lay == 0) o.emptied = 1; }
        }
    }
    return o;
}
/* the one line for a bench whose lay emptied a value (o.emptied): each part before -> after, 'unwritten' / 'none' where not written
   (hasHead 0: no order at the head). No work number */
inline std::string BoxCraftEmptiedLine(const char* key, const BoxCraftWrites& o, int hasBar, float bar, int hasHead, float head, const float* inputs)
{
    char buf[160];
    std::string s = "[POWER] craft work emptied key=";
    s += (key != 0 && key[0] != 0) ? std::string(key).substr(0, 63) : std::string("?");
    if (hasBar != 0) { _snprintf(buf, sizeof buf - 1, " bar %.3f->", bar); buf[sizeof buf - 1] = 0; s += buf; } else s += " bar none->";
    if (o.barWrite != 0) { _snprintf(buf, sizeof buf - 1, "%.3f", o.barTo); buf[sizeof buf - 1] = 0; s += buf; } else s += "unwritten";
    if (hasHead != 0) { _snprintf(buf, sizeof buf - 1, " head %.3f->", head); buf[sizeof buf - 1] = 0; s += buf; } else s += " head none->";
    if (o.headWrite != 0) { _snprintf(buf, sizeof buf - 1, "%.3f", o.headTo); buf[sizeof buf - 1] = 0; s += buf; } else s += "none";
    for (unsigned int i = 0; i < o.n; ++i)
    {
        if (o.inWrite[i] == 0) continue;
        _snprintf(buf, sizeof buf - 1, " inputs[%u] %.3f->%.3f", i, inputs != 0 ? inputs[i] : 0.0f, o.inTo[i]);
        buf[sizeof buf - 1] = 0;
        s += buf;
    }
    return s;
}
/* WHAT THE RUNNER'S READ OF ITS BENCH'S WORK FOUND, before the lay (build.cpp PccWorkLay). A production building that is no crafting
   bench (a farm, a generator, a well) has no craft list and no craft work: nothing is laid or emptied on it and it is cleared - its
   craft-list fields are never read (on such a class those offsets hold other fields). On a crafting bench an empty list is a read, not a
   fault (no head order: count 0, head product 0). A read that faults is named (the first that faulted): the bench stays not cleared */
const int kBwrNotCraft = 0, kBwrRead = 1, kBwrFaultProd = 2, kBwrFaultHead = 3, kBwrFaultHeadProd = 4, kBwrFaultWriteProd = 5, kBwrFaultWriteHead = 6;
/* the craft step's own reads of the list (items.cpp CraftStepRoad): before the step (the guard's) and after it (the finish's) */
const int kBwrFaultStepBefore = 7, kBwrFaultStepAfter = 8;
/* THE CRAFT STEP ON A GUARDED BENCH (guarded: the bench's runner, not single player) whose list read before the step faulted: the step
   waits, as on a bench not cleared - it never runs without the box's hold. 1 = wait */
inline int BoxCraftStepFaultWaits(int guarded, int headRead) { return (guarded != 0 && headRead == 0) ? 1 : 0; }
inline int BoxCraftWorkReadVerdict(int craftBench, int prodRead, int headRead, int headProdRead)
{
    if (craftBench == 0) return kBwrNotCraft;
    if (prodRead == 0) return kBwrFaultProd;
    if (headRead == 0) return kBwrFaultHead;
    if (headProdRead == 0) return kBwrFaultHeadProd;
    return kBwrRead;
}
inline const char* BoxCraftWorkFaultName(int v)
{
    switch (v)
    {
    case kBwrFaultProd: return "production part (bar and input amounts)";
    case kBwrFaultHead: return "craft list (count and head order)";
    case kBwrFaultHeadProd: return "head order's product";
    case kBwrFaultWriteProd: return "production part write";
    case kBwrFaultWriteHead: return "head order's progress write";
    case kBwrFaultStepBefore: return "craft list read before a step";
    case kBwrFaultStepAfter: return "craft list read after a step";
    default: return "?";
    }
}
inline const char* BoxCraftWorkFaultWhat(int v)
{
    if (v == kBwrFaultStepBefore) return "the step waits, as on a bench not cleared, and is tried again at its next turn";
    if (v == kBwrFaultStepAfter) return "a finish in that step cannot be seen: it is not counted";
    return "the bench stays not cleared and is tried again at the next look";
}
/* a lay fault's line for one bench: said at its first fault and then at most once per kBwFaultSayGapMs (haveLast 0: never said) */
const unsigned int kBwFaultSayGapMs = 60000u;
inline int BoxCraftWorkFaultSay(int haveLast, unsigned int lastMs, unsigned int nowMs)
{
    return (haveLast == 0 || (unsigned int)(nowMs - lastMs) >= kBwFaultSayGapMs) ? 1 : 0;
}
const unsigned long long kBlDoubt = 0x8000000000000000ULL;
const int kBlAbsent = 0, kBlExact = 1, kBlDoubtful = 2;
inline unsigned long long BlId(unsigned long long e) { return e & ~kBlDoubt; }
/* bit 62: a RETURN's id (itemreturn.h coopret::LedgerId), never an id a game mints from its clock (BoxChangeIdNext, below 2^62) */
const unsigned long long kBlReturnBit = 0x4000000000000000ULL;
inline int BlIsReturnId(unsigned long long e) { return (BlId(e) & kBlReturnBit) != 0ULL ? 1 : 0; }
/* T-1533 F2458: a kept lay's receipt (keptwire.h KeptLedgerId / KeptItemLedgerId: bit 62 with 0x3FFFFFFF - a row's - or 0x3FFFFFFE - an
   item's - in bits 32-61, which no RETURN's id holds). A slot keeps at most kBlMaxReceipts of them, and they leave before its RETURN ids */
const unsigned int kBlMaxReceipts = 16u;
inline int BlIsKeptReceipt(unsigned long long e)
{
    const unsigned long long f = (BlId(e) >> 32) & 0x3FFFFFFFULL;
    return (BlIsReturnId(e) != 0 && (f == 0x3FFFFFFFULL || f == 0x3FFFFFFEULL)) ? 1 : 0;
}
struct BoxLedgerSlot { int slot; unsigned long long floor; std::vector<unsigned long long> ids; BoxLedgerSlot() : slot(-1), floor(0ULL) {} };
/* a counter's sale total (the ledger's kBlFlagSale part): line 0 = none */
struct BoxSale
{
    unsigned long long line; unsigned int owner; unsigned long long total;
    BoxSale() : line(0ULL), owner(0u), total(0ULL) {}
};
inline bool BoxSaleValid(const BoxSale& s) { return s.line == 0ULL ? s.total == 0ULL : (s.total != 0ULL && BrSlotOk((int)s.owner)); }
struct BoxLedger
{
    unsigned long long line; unsigned int flags; std::vector<BoxLedgerSlot> slots;
    unsigned int craftCount, craftProd;   /* T-1587: the crafting bench's finish count (0 none) and its last finished product */
    BoxCraftWork work;                    /* the crafting bench's work, read with the contents this write carries (have 0 = none) */
    BoxSale sale;                         /* T-965: what NPCs paid at this counter while its owner was away (line 0 = none) */
    BoxLedger() : line(0ULL), flags(0u), craftCount(0u), craftProd(0u) {}
};
/* one id of a slot (its top bit: doubt) - a writer's entries not written yet, an ask's carried entries */
struct BoxLedgerEntry
{
    int slot; unsigned long long id;
    BoxLedgerEntry() : slot(-1), id(0ULL) {}
    BoxLedgerEntry(int s, unsigned long long i) : slot(s), id(i) {}
};
/* a new id: above every earlier one of this game (*last), from the wall clock (nowMs) so a later session's ids stay above an earlier
   session's */
inline unsigned long long BoxChangeIdNext(unsigned long long* last, unsigned long long nowMs)
{
    unsigned long long id = (nowMs << 16) & ~kBlDoubt;
    if (id <= *last) id = *last + 1ULL;
    *last = id;
    return id & ~kBlDoubt;
}
inline const BoxLedgerSlot* BoxLedgerSlotOf(const BoxLedger& l, int slot)
{
    for (size_t i = 0; i < l.slots.size(); ++i) if (l.slots[i].slot == slot) return &l.slots[i];
    return 0;
}
inline unsigned long long BoxLedgerFloor(const BoxLedger& l, int slot)
{
    const BoxLedgerSlot* s = BoxLedgerSlotOf(l, slot);
    return s != 0 ? s->floor : 0ULL;
}
/* kBlExact / kBlDoubtful / kBlAbsent */
inline int BoxLedgerFind(const BoxLedger& l, int slot, unsigned long long id)
{
    const BoxLedgerSlot* s = BoxLedgerSlotOf(l, slot);
    if (s == 0 || BlId(id) == 0ULL) return kBlAbsent;
    for (size_t i = 0; i < s->ids.size(); ++i)
        if (BlId(s->ids[i]) == BlId(id)) return (s->ids[i] & kBlDoubt) != 0 ? kBlDoubtful : kBlExact;
    return kBlAbsent;
}
/* e into the ledger (its top bit: doubt). Already there: exact when either is. At or below the slot's floor: nothing (it reads below the
   floor already). Over kBlMaxPerSlot: the oldest leave and the floor rises to them - a clock id's only: a RETURN's id (BlIsReturnId, above
   every clock id) leaving never moves the floor, so the slot's clock ids never read 'too old to tell' and new ones are still taken (T-1533).
   T-1533 F2458 review fold (M3): once no clock id is left to go, a kept receipt (BlIsKeptReceipt, the lowest first) leaves before any
   RETURN id - a receipt gone costs at most a lay made again, a RETURN id gone a RETURN placed again; over kBlMaxReceipts a receipt leaves
   whatever the slot holds. A new slot past kBlMaxSlots is left out (flags). */
inline void BoxLedgerAdd(BoxLedger* l, int slot, unsigned long long e)
{
    const unsigned long long id = BlId(e);
    if (l == 0 || !BrSlotOk(slot) || id == 0ULL) return;
    size_t k = 0;
    while (k < l->slots.size() && l->slots[k].slot < slot) ++k;
    if (k == l->slots.size() || l->slots[k].slot != slot)
    {
        if (l->slots.size() >= kBlMaxSlots) { l->flags |= kBlFlagCapped; return; }
        BoxLedgerSlot ns;
        ns.slot = slot;
        l->slots.insert(l->slots.begin() + (long)k, ns);
    }
    BoxLedgerSlot& s = l->slots[k];
    if (id <= s.floor) return;
    size_t at = 0;
    while (at < s.ids.size() && BlId(s.ids[at]) < id) ++at;
    if (at < s.ids.size() && BlId(s.ids[at]) == id) { if ((e & kBlDoubt) == 0) s.ids[at] = id; return; }
    s.ids.insert(s.ids.begin() + (long)at, e);
    size_t rc = 0;
    for (size_t i = 0; i < s.ids.size(); ++i) if (BlIsKeptReceipt(s.ids[i]) != 0) ++rc;
    while (s.ids.size() > kBlMaxPerSlot || rc > kBlMaxReceipts)
    {
        size_t v = 0;   /* a clock id first (the oldest), then a receipt (the lowest), a RETURN's id last */
        if (rc > kBlMaxReceipts || BlIsReturnId(s.ids[0]) != 0)
            for (size_t i = 0; i < s.ids.size(); ++i) if (BlIsKeptReceipt(s.ids[i]) != 0) { v = i; break; }
        if (BlIsReturnId(s.ids[v]) == 0 && BlId(s.ids[v]) > s.floor) s.floor = BlId(s.ids[v]);
        if (BlIsKeptReceipt(s.ids[v]) != 0) --rc;
        s.ids.erase(s.ids.begin() + (long)v);
    }
}
/* the id leaves the ledger (an ask served and then put back): it reads absent; the floor is unchanged */
inline void BoxLedgerDel(BoxLedger* l, int slot, unsigned long long id)
{
    if (l == 0) return;
    for (size_t k = 0; k < l->slots.size(); ++k)
    {
        if (l->slots[k].slot != slot) continue;
        std::vector<unsigned long long>& v = l->slots[k].ids;
        for (size_t i = 0; i < v.size(); ++i) if (BlId(v[i]) == BlId(id)) { v.erase(v.begin() + (long)i); return; }
        return;
    }
}
/* every id of the ledger as doubt */
inline void BoxLedgerAllDoubt(BoxLedger* l)
{
    for (size_t k = 0; k < l->slots.size(); ++k)
        for (size_t i = 0; i < l->slots[k].ids.size(); ++i) l->slots[k].ids[i] |= kBlDoubt;
}
/* THE LEDGER A WRITE CARRIES. baseHave: the ledger of the record of the generation just below the write is known (*base, line not 0) -
   the write is that ledger with the writer's entries on top; otherwise (a seed, or a base this game does not have) a new line (newLine)
   carrying the newest kept record's ledger (keptHave / kept) as doubt. Then the writer's removals (del) and additions (add). */
inline void BoxLedgerForWrite(int baseHave, const BoxLedger& base, int keptHave, const BoxLedger& kept, unsigned long long newLine,
                              const std::vector<BoxLedgerEntry>& add, const std::vector<BoxLedgerEntry>& del, BoxLedger* out)
{
    if (out == 0) return;
    if (baseHave != 0 && base.line != 0ULL) *out = base;
    else
    {
        *out = (keptHave != 0 && kept.line != 0ULL) ? kept : BoxLedger();
        BoxLedgerAllDoubt(out);
        out->line = newLine;
    }
    for (size_t i = 0; i < del.size(); ++i) BoxLedgerDel(out, del[i].slot, del[i].id);
    for (size_t i = 0; i < add.size(); ++i) BoxLedgerAdd(out, add[i].slot, add[i].id);
}
/* e into a list of entries (exact when either is). 1 = added */
inline int BoxLedgerEntrySet(std::vector<BoxLedgerEntry>* v, int slot, unsigned long long e)
{
    if (v == 0 || slot < 0 || BlId(e) == 0ULL) return 0;
    for (size_t i = 0; i < v->size(); ++i)
        if ((*v)[i].slot == slot && BlId((*v)[i].id) == BlId(e)) { if ((e & kBlDoubt) == 0) (*v)[i].id = BlId(e); return 0; }
    v->push_back(BoxLedgerEntry(slot, e));
    return 1;
}
/* T-1533 F2458 review fold: A KEPT RECEIPT NOT STORED YET, and the version of the box's contents it vouches for. seq: the receipt counter
   when it was recorded - after the lay put its items in the box. A write carries it only when its contents were read at or after that
   (BoxRcpInto: a copy read before the lay never does - M1); it leaves once a kept record holds it exactly (BoxRcpPrune), and the reads
   (BoxRcpStored) look only at the stored record - never at this game's receipts not stored yet (H1) */
struct BoxRcp { int slot; unsigned long long id; unsigned long long seq; BoxRcp() : slot(-1), id(0ULL), seq(0ULL) {} };
inline void BoxRcpSet(std::vector<BoxRcp>* v, int slot, unsigned long long id, unsigned long long seq)
{
    if (v == 0 || slot < 0 || BlId(id) == 0ULL) return;
    for (size_t i = 0; i < v->size(); ++i) if ((*v)[i].slot == slot && BlId((*v)[i].id) == BlId(id)) { (*v)[i].seq = seq; return; }
    BoxRcp r; r.slot = slot; r.id = BlId(id); r.seq = seq;
    v->push_back(r);
}
/* T-1587: a crafting bench's finish count into the ledger a write carries - only ever raised; the finished order's product with it */
inline void BoxLedgerCraftRaise(BoxLedger* l, unsigned int count, unsigned int prod)
{
    if (l == 0 || count == 0u || count <= l->craftCount) return;
    l->craftCount = count; l->craftProd = prod;
}
/* T-965: THE SALE TOTAL A WRITE CARRIES. l: the write's ledger (its base's total in it); ownerSlot: the write's header's owner; seed: the
   box's first record; add: the prices of the sales this write is the first to carry; newLine: the line a total that starts here gets.
   A seed, a box nobody owns and another owner's total start from nothing - the old owner's total stands in the stored record and is
   booked before this write is taken (store_main.cpp). */
inline void BoxSaleForWrite(BoxLedger* l, int seed, int ownerSlot, unsigned long long add, unsigned long long newLine)
{
    if (l == 0) return;
    if (seed != 0 || ownerSlot < 0 || (l->sale.line != 0ULL && l->sale.owner != (unsigned int)ownerSlot)) l->sale = BoxSale();
    if (ownerSlot < 0 || add == 0ULL || (l->sale.line == 0ULL && newLine == 0ULL)) return;
    if (l->sale.line == 0ULL) { l->sale.line = newLine; l->sale.owner = (unsigned int)ownerSlot; }
    l->sale.total = (l->sale.total > 0xFFFFFFFFFFFFFFFFULL - add) ? 0xFFFFFFFFFFFFFFFFULL : l->sale.total + add;
}
/* T-965: the world server's test of a write's sale total (sent, under the header's owner sentOwner) against the stored record's.
   The total names the record's own owner; under the same owner it never goes down and never starts again; under another owner it is a
   new one. 1 = right */
inline int BoxSaleJudge(int exists, int storedOwner, const BoxSale& stored, int sentOwner, const BoxSale& sent)
{
    if (sent.line != 0ULL && (sentOwner < 0 || sent.owner != (unsigned int)sentOwner)) return 0;
    if (exists == 0 || stored.line == 0ULL) return 1;
    if (storedOwner == sentOwner) return (sent.line == stored.line && sent.total >= stored.total) ? 1 : 0;
    return (sent.line != stored.line) ? 1 : 0;
}
/* T-965: 1 = the write ends the stored total (it holds none, or another line's): what that total earned is on paper elsewhere before the
   write is stored. A write that goes on with the total loses nothing of it */
inline int BoxSaleEnds(const BoxSale& stored, const BoxSale& sent) { return (stored.line != 0ULL && sent.line != stored.line) ? 1 : 0; }
/* F2586 (T-1587 review fold L2): THE BENCH'S PART OF THE LEDGER A WRITE WOULD CARRY, for its change check (BoxWriteCheck's craft): the work
   read with the contents, and the finish count - the stored record's (kept, 0 none; a record with no ledger line has none), raised by this
   game's own count not stored yet (myCount / myProd, made at mySeq) only when it was made before these contents were read (mySeq <= readSeq) */
inline BoxLedger BoxCraftCheckPart(const BoxLedger* kept, unsigned int myCount, unsigned int myProd, unsigned long long mySeq,
                                   unsigned long long readSeq, const BoxCraftWork& work)
{
    BoxLedger c;
    if (kept != 0 && kept->line != 0ULL) { c.craftCount = kept->craftCount; c.craftProd = kept->craftProd; }
    if (myCount != 0u && mySeq <= readSeq) BoxLedgerCraftRaise(&c, myCount, myProd);
    c.work = work;
    return c;
}
/* T-1587 review fold (L1): the box tick's stops before its write scan (link down, area records not all here) are counted once a second, as
   the scan runs - not on every call. 1 = count this one (*at stamped; 0 is never a stamp), 0 = within a second of the last counted */
inline int BoxTickStopDue(unsigned long now, unsigned long* at)
{
    if (at == 0) return 0;
    if (*at != 0ul && (unsigned long)(now - *at) < 1000ul) return 0;
    *at = (now != 0ul) ? now : 1ul;
    return 1;
}
/* the receipts a write whose contents were read at receipt counter readSeq carries, onto its additions */
inline void BoxRcpInto(const std::vector<BoxRcp>& v, unsigned long long readSeq, std::vector<BoxLedgerEntry>* add)
{
    for (size_t i = 0; i < v.size(); ++i) if (v[i].seq <= readSeq) (void)BoxLedgerEntrySet(add, v[i].slot, v[i].id);
}
inline void BoxRcpPrune(std::vector<BoxRcp>* v, const BoxLedger& kept)
{
    if (v == 0 || kept.line == 0ULL) return;
    size_t k = 0;
    for (size_t i = 0; i < v->size(); ++i)
    {
        if (BoxLedgerFind(kept, (*v)[i].slot, (*v)[i].id) == kBlExact) continue;
        if (k != i) (*v)[k] = (*v)[i];
        ++k;
    }
    v->resize(k);
}
/* 1 = the stored record holds the receipt exactly - doubt (a write on a new line that did not know its base) does not vouch for the items */
inline int BoxRcpStored(int keptHave, const BoxLedger& kept, int slot, unsigned long long id)
{
    return (keptHave != 0 && kept.line != 0ULL && BoxLedgerFind(kept, slot, id) == kBlExact) ? 1 : 0;
}
/* 1 = the entry was in the list (it leaves) */
inline int BoxLedgerEntryDrop(std::vector<BoxLedgerEntry>* v, int slot, unsigned long long id)
{
    if (v == 0) return 0;
    for (size_t i = 0; i < v->size(); ++i)
        if ((*v)[i].slot == slot && BlId((*v)[i].id) == BlId(id)) { v->erase(v->begin() + (long)i); return 1; }
    return 0;
}
inline int BoxLedgerEntryHas(const std::vector<BoxLedgerEntry>& v, int slot, unsigned long long id)
{
    for (size_t i = 0; i < v.size(); ++i) if (v[i].slot == slot && BlId(v[i].id) == BlId(id)) return 1;
    return 0;
}
/* the entries of a list marked doubt (a change laid again with a part in conflict: its ids no longer say all of it is held) */
inline void BoxLedgerEntryDoubt(std::vector<BoxLedgerEntry>* v, const std::vector<BoxLedgerEntry>& which)
{
    if (v == 0) return;
    for (size_t i = 0; i < v->size(); ++i)
        if (BoxLedgerEntryHas(which, (*v)[i].slot, (*v)[i].id) != 0) (*v)[i].id |= kBlDoubt;
}
/* a kept record's ledger carries an entry as strongly (exact there, or doubt both): it leaves the writer's additions - every write built
   on that record carries it; a removal the record no longer carries leaves the removals once no write of this game waits for its answer
   (writesWaiting 0) - a write still waiting may hold the served ask, and the record its answer makes would carry it again */
inline void BoxLedgerPrune(std::vector<BoxLedgerEntry>* add, std::vector<BoxLedgerEntry>* del, const BoxLedger& kept, int writesWaiting = 0)
{
    if (kept.line == 0ULL) return;
    if (add != 0)
    {
        size_t k = 0;
        for (size_t i = 0; i < add->size(); ++i)
        {
            const int f = BoxLedgerFind(kept, (*add)[i].slot, (*add)[i].id);
            if (f == kBlExact || (f == kBlDoubtful && ((*add)[i].id & kBlDoubt) != 0)) continue;
            if (k != i) (*add)[k] = (*add)[i];
            ++k;
        }
        add->resize(k);
    }
    if (del != 0)
    {
        size_t k = 0;
        for (size_t i = 0; i < del->size(); ++i)
        {
            if (writesWaiting == 0 && BoxLedgerFind(kept, (*del)[i].slot, (*del)[i].id) == kBlAbsent) continue;
            if (k != i) (*del)[k] = (*del)[i];
            ++k;
        }
        del->resize(k);
    }
}
inline void BrPutU64(std::vector<char>* b, unsigned long long v) { BrPutU32(b, (unsigned int)(v & 0xFFFFFFFFULL)); BrPutU32(b, (unsigned int)(v >> 32)); }
inline bool BrGet8(const char* p, size_t size, size_t* off, unsigned long long* v)
{
    unsigned int lo = 0, hi = 0;
    if (!BrGet4(p, size, off, &lo) || !BrGet4(p, size, off, &hi)) return false;
    *v = ((unsigned long long)hi << 32) | (unsigned long long)lo;
    return true;
}
/* THE LEDGER'S CRAFT TAIL: the craft finish count and product (when the count is not 0), then the bench's work (when carried) - the
   bytes BoxLedgerPut ends a ledger with, and the ones a write's change check (BoxWriteCheck) adds. Nothing for a box with neither */
inline void BoxLedgerCraftTailPut(std::vector<char>* t, const BoxLedger& l)
{
    if (t == 0) return;
    if (l.craftCount != 0u) { BrPutU32(t, l.craftCount); BrPutU32(t, l.craftProd); }
    if (l.work.have != 0)
    {
        unsigned int u = 0;
        const unsigned int n = (l.work.n <= kBwMaxInputs) ? l.work.n : kBwMaxInputs;
        BrPutU32(t, l.work.flags);
        std::memcpy(&u, &l.work.bar, 4); BrPutU32(t, u);
        std::memcpy(&u, &l.work.head, 4); BrPutU32(t, u);
        BrPutU32(t, l.work.prod);
        BrPutU32(t, l.work.n);
        for (unsigned int i = 0; i < n; ++i) { std::memcpy(&u, &l.work.amt[i], 4); BrPutU32(t, u); }
    }
}
/* false = not encodable (no line, a slot or an id count out of range) */
inline bool BoxLedgerPut(std::vector<char>* b, const BoxLedger& l)
{
    if (b == 0 || l.line == 0ULL || l.slots.size() > kBlMaxSlots) return false;
    std::vector<char> t;
    if (!BoxCraftWorkValid(l.work)) return false;
    BrPutU32(&t, kBlMarker); BrPutU64(&t, l.line);
    if (!BoxSaleValid(l.sale)) return false;
    BrPutU32(&t, (l.flags & kBlFlagCapped) | (l.craftCount != 0u ? kBlFlagCraft : 0u) | (l.work.have != 0 ? kBlFlagCraftWork : 0u) | (l.sale.line != 0ULL ? kBlFlagSale : 0u));
    BrPutU32(&t, (unsigned int)l.slots.size());
    for (size_t k = 0; k < l.slots.size(); ++k)
    {
        const BoxLedgerSlot& s = l.slots[k];
        if (!BrSlotOk(s.slot) || s.ids.size() > kBlMaxPerSlot) return false;
        BrPutU32(&t, (unsigned int)s.slot); BrPutU64(&t, s.floor); BrPutU32(&t, (unsigned int)s.ids.size());
        for (size_t i = 0; i < s.ids.size(); ++i) BrPutU64(&t, s.ids[i]);
    }
    BoxLedgerCraftTailPut(&t, l);   /* T-1587: the craft count, then the bench's work */
    if (l.sale.line != 0ULL) { BrPutU64(&t, l.sale.line); BrPutU32(&t, l.sale.owner); BrPutU64(&t, l.sale.total); }   /* T-965: the sale total ends the ledger */
    b->insert(b->end(), t.begin(), t.end());
    return true;
}
/* true = *out holds the ledger at *off (moved past it); false = not one whole ledger in range (nothing kept) */
inline bool BoxLedgerGet(const char* p, size_t size, size_t* off, BoxLedger* out)
{
    BoxLedger l;
    unsigned int mk = 0, fl = 0, ns = 0;
    if (p == 0 || !BrGet4(p, size, off, &mk) || mk != kBlMarker || !BrGet8(p, size, off, &l.line) || l.line == 0ULL || !BrGet4(p, size, off, &fl)
        || (fl & ~(kBlFlagCapped | kBlFlagCraft | kBlFlagCraftWork | kBlFlagSale)) != 0 || !BrGet4(p, size, off, &ns) || ns > kBlMaxSlots) return false;
    l.flags = fl & kBlFlagCapped;
    int prev = -1;
    for (unsigned int k = 0; k < ns; ++k)
    {
        BoxLedgerSlot s;
        unsigned int sl = 0, n = 0;
        if (!BrGet4(p, size, off, &sl) || sl > (unsigned int)kBrMaxSlot || (int)sl <= prev || !BrGet8(p, size, off, &s.floor) || !BrGet4(p, size, off, &n)
            || n > kBlMaxPerSlot) return false;
        s.slot = (int)sl; prev = s.slot;
        unsigned long long last = BlId(s.floor);
        for (unsigned int i = 0; i < n; ++i)
        {
            unsigned long long e = 0ULL;
            if (!BrGet8(p, size, off, &e) || BlId(e) <= last) return false;
            last = BlId(e);
            s.ids.push_back(e);
        }
        l.slots.push_back(s);
    }
    if ((fl & kBlFlagCraft) != 0u && (!BrGet4(p, size, off, &l.craftCount) || l.craftCount == 0u || !BrGet4(p, size, off, &l.craftProd))) return false;
    if ((fl & kBlFlagCraftWork) != 0u)
    {   /* the bench's work: out of range refused */
        unsigned int u = 0;
        if (!BrGet4(p, size, off, &l.work.flags) || !BrGet4(p, size, off, &u)) return false;
        std::memcpy(&l.work.bar, &u, 4);
        if (!BrGet4(p, size, off, &u)) return false;
        std::memcpy(&l.work.head, &u, 4);
        if (!BrGet4(p, size, off, &l.work.prod) || !BrGet4(p, size, off, &l.work.n) || l.work.n > kBwMaxInputs) return false;
        for (unsigned int i = 0; i < l.work.n; ++i) { if (!BrGet4(p, size, off, &u)) return false; std::memcpy(&l.work.amt[i], &u, 4); }
        l.work.have = 1;
        if (!BoxCraftWorkValid(l.work)) return false;
    }
    if ((fl & kBlFlagSale) != 0u && (!BrGet8(p, size, off, &l.sale.line) || l.sale.line == 0ULL || !BrGet4(p, size, off, &l.sale.owner)
                                     || !BrGet8(p, size, off, &l.sale.total) || !BoxSaleValid(l.sale))) return false;
    if (out != 0) *out = l;
    return true;
}
/* THE ASK'S ID ON THE ITEM REQUEST (game protocol 180). Every ITEM_REQUEST ends with an 'ASK1' trailer, after every other block (a HOLD /
   LAND's 'HLD1' included): n x (u32 slot | u64 id) | u32 n | u32 slot | u64 ask id | u32 'ASK1' - 20 + 12n bytes. ask id 0: not a
   journalled ask (nothing is recorded); slot: the asker's, the ledger slot the id is recorded under; the n entries (at most
   kAskCarryMax): other games' asks the asker had served into its own change of the box and not written when that change was handed
   over - the writer records them as doubt. */
const unsigned int kAskTailMarker = 0x314B5341u;   /* 'ASK1' */
const size_t kAskTailFixed = 20u;
const unsigned int kAskCarryMax = 32u;
struct AskTail { unsigned long long askId; int slot; std::vector<BoxLedgerEntry> carry; AskTail() : askId(0ULL), slot(-1) {} };
inline void PutAskTail(std::vector<char>* b, const AskTail& t)
{
    const size_t n = t.carry.size() < (size_t)kAskCarryMax ? t.carry.size() : (size_t)kAskCarryMax;
    for (size_t i = 0; i < n; ++i) { BrPutU32(b, (unsigned int)t.carry[i].slot); BrPutU64(b, t.carry[i].id); }
    BrPutU32(b, (unsigned int)n); BrPutU32(b, (unsigned int)t.slot); BrPutU64(b, t.askId); BrPutU32(b, kAskTailMarker);
}
/* the trailer at the end of a message of size bytes. 1 = read (*len: its bytes, to cut off the end); 0 = none there, or not whole */
inline int TakeAskTail(const char* p, size_t size, AskTail* t, size_t* len)
{
    if (p == 0 || size < kAskTailFixed) return 0;
    size_t off = size - kAskTailFixed;
    unsigned int n = 0, sl = 0, mk = 0;
    unsigned long long id = 0ULL;
    if (!BrGet4(p, size, &off, &n) || !BrGet4(p, size, &off, &sl) || !BrGet8(p, size, &off, &id) || !BrGet4(p, size, &off, &mk) || mk != kAskTailMarker)
        return 0;
    if (n > kAskCarryMax || size - kAskTailFixed < (size_t)n * 12u) return 0;
    AskTail r;
    r.askId = id; r.slot = (int)sl;
    off = size - kAskTailFixed - (size_t)n * 12u;
    for (unsigned int i = 0; i < n; ++i)
    {
        unsigned int cs = 0;
        unsigned long long ci = 0ULL;
        if (!BrGet4(p, size, &off, &cs) || !BrGet8(p, size, &off, &ci)) return 0;
        r.carry.push_back(BoxLedgerEntry((int)cs, ci));
    }
    if (t != 0) *t = r;
    if (len != 0) *len = kAskTailFixed + (size_t)n * 12u;
    return 1;
}

/* ---- A CHEST'S LOCK (T-1061, design A): the record's lock block, and the BOX_LOCK message ----
   A box's lock (locked, broken, level, hardness) rides the box's record: its writer reads it from its engine at each write and every
   game lays it onto its box at the area's load (the record beats the save's copy, as doorrec.h's lock does); a game that does not
   write the box lays only the lock (never the rest of the record) as soon as the record arrives. A pick that opens the box on a game
   that does not write it is sent to the writer as BOX_LOCK ASK; the writer opens its own and writes the record, or answers NO with its
   lock, which the picker lays. One record per box, one writer: the lock has no second source. */
const unsigned int kGameProtocolBoxLock = 207u;   /* the game-to-game protocol that carries BOX_LOCK (net/session.cpp asserts it) */
const unsigned int kMsgBoxLock = 85u;             /* net/transport.h MSG_BOX_LOCK, liveenvelope.h kInnerBoxLock (store.cpp asserts) */
const int kBlmAsk = 1, kBlmNo = 2;
/* T-860 (game-to-game protocol 222): a cage's lock (cagerec.h) asked of the holder of the cage's area on the same message - kBlmCage:
   a change made on the asker's game (its lock now: lay it and write the cage's record), kBlmCageQuery: the asker has no record of
   the cage (write your own lock as its first). Hardness is 0 on both; the answer is the cage record itself. */
const int kBlmCage = 3, kBlmCageQuery = 4;
/* T-860 fold 1: the holder's answers that take nothing - kBlmCageNotHolder (this game does not hold the area), kBlmCageNone (no record and
   no cage here); the lock block repeats the asker's */
const int kBlmCageNotHolder = 5, kBlmCageNone = 6;
/* T-860 fold 2: the holder's answers that took a change - kBlmCageTaken (written as generation `gen`; the change ends at any record of
   that generation or newer), kBlmCageStale (the holder's record moved past the one the change was made over: its record, generation
   `gen`, is the newer fact). Every cage kind (3-8) carries after its lock block: u32 gen (a request: the generation of the record its
   change was made over, 0 none; an answer: the holder's) | the base lock block (a request: that record's lock). */
const int kBlmCageTaken = 7, kBlmCageStale = 8;
const unsigned int kGameProtocolCageLock = 222u;
inline bool BoxLockKindOk(int k) { return k >= kBlmAsk && k <= kBlmCageStale; }
inline bool BoxLockValid(const BoxLock& l)
{
    return (l.locked == 0 || l.locked == 1) && (l.broken == 0 || l.broken == 1) && l.level >= 0 && l.level <= kBrLockLevelMax
        && l.hardness == l.hardness && l.hardness <= kBrLockNumMax && l.hardness >= -kBrLockNumMax;
}
inline bool BoxLockSame(const BoxLock& a, const BoxLock& b)
{
    return a.locked == b.locked && a.broken == b.broken && a.level == b.level && a.hardness == b.hardness;
}
inline void BoxLockPut(std::vector<char>* b, const BoxLock& l)
{
    b->push_back((char)(unsigned char)(l.locked != 0 ? 1 : 0));
    b->push_back((char)(unsigned char)(l.broken != 0 ? 1 : 0));
    BrPutU32(b, (unsigned int)l.level);
    unsigned int f = 0;
    std::memcpy(&f, &l.hardness, 4);
    BrPutU32(b, f);
}
/* the block at *off: true with *out filled and *off past it; false = cut short or not a valid lock (*out and *off untouched) */
inline bool BoxLockGet(const char* p, size_t size, size_t* off, BoxLock* out)
{
    if (p == 0 || *off > size || size - *off < (size_t)kBrLockBytes) return false;
    BoxLock l;
    l.locked = (unsigned char)p[*off]; l.broken = (unsigned char)p[*off + 1];
    size_t o = *off + 2;
    unsigned int lv = 0, f = 0;
    BrGet4(p, size, &o, &lv); BrGet4(p, size, &o, &f);
    l.level = (int)lv;
    std::memcpy(&l.hardness, &f, 4);
    if (!BoxLockValid(l)) return false;
    *off = o;
    if (out) *out = l;
    return true;
}

/* WHAT A GAME DOES WITH A RECORD'S LOCK AT ITS APPLY (items.cpp BoxApplyOne). hasBlock: the record carries a lock block; liveHasLock:
   the box here has a lock object; liveSame: its lock is the block already; writer: this game writes the box; needed: (the writer) the
   record is newer than this game's own box (BoxApplyNeeded); askPending: (not the writer) this game's own pick of the box waits for the
   writer's answer. kBlkLay = lay the block onto the box (every game but a writer whose own box is newer: the record beats the save's
   copy); kBlkMark = the writer's own box differs from its record (a lock change of its own not yet written, or a record from before
   the lock block): the box is marked, so its next write carries its lock; kBlkNothing otherwise. */
const int kBlkNothing = 0, kBlkLay = 1, kBlkMark = 2;
inline int BoxLockApplyRule(int hasBlock, int liveHasLock, int liveSame, int writer, int needed, int askPending)
{
    if (liveHasLock == 0) return kBlkNothing;
    if (writer == 0)
    {
        if (hasBlock == 0 || liveSame != 0 || askPending != 0) return kBlkNothing;
        return kBlkLay;
    }
    if (hasBlock != 0 && liveSame != 0) return kBlkNothing;
    if (hasBlock != 0 && needed != 0) return kBlkLay;
    return (needed == 0) ? kBlkMark : kBlkNothing;
}

/* A NEW RECORD RE-ARMS THE LOCK LAY (T-1061 fold 3; items.cpp BoxLockRecordIn, at the record's arrival). A game whose apply of the box
   is over at this load (applyDone: kBasDone - it wrote the box, or found it the record) looks at the box again only when its area
   unloads; if writing passed to another game while this one keeps the area loaded, that writer's records must still lay their lock
   here. hasBlock: the arrived record carries a lock block; recWriter: its writer's slot (-1 none); mySlot: this game's; haveMine /
   mineGen: the record generation this game's box holds (BoxRecW). 1 = the lock alone is laid at the next apply scan (the apply stays
   done); 0 = nothing (this game's own write coming back, no block, the box already that record or newer, or the apply not done - the
   ordinary apply lays it). */
inline int BoxLockRearm(int hasBlock, int recWriter, int mySlot, int applyDone, int haveMine, unsigned int mineGen, unsigned int gen)
{
    if (hasBlock == 0 || applyDone == 0) return 0;
    if (recWriter < 0 || recWriter == mySlot) return 0;
    return (haveMine == 0 || gen > mineGen) ? 1 : 0;
}

/* WHERE A PICK THAT OPENED A BOX HERE GOES (doors.cpp's pick tick hands it over; items.cpp BoxLockPickDrain). verdict: ItBoxWriterAt's
   answer for the box - 1 this game writes it, 2 another game does, 3 nobody does, 4 no answer yet, anything else not a box; linked:
   this game is in a world with other games (a writer to tell); sent: this pick's ASK is out; waitedMs / capMs: since the pick, and the
   longest wait for a writer. kBlrWrite: the box is marked - its record carries the open lock; kBlrAsk: BOX_LOCK ASK to the area's
   writer (the lock stays open here); kBlrWait: looked at again next tick; kBlrRelock: no writer took it - the lock is laid back from
   the record, as a refusal; kBlrDone: the ASK is out and its wait is over (the writer's record or its NO decides from here);
   kBlrNothing: nothing of the record's (not a box, or no other game). */
const int kBlrNothing = 0, kBlrWrite = 1, kBlrAsk = 2, kBlrWait = 3, kBlrRelock = 4, kBlrDone = 5;
inline int BoxLockPickRoute(int verdict, int linked, int sent, unsigned long waitedMs, unsigned long capMs)
{
    if (verdict < 1 || verdict > 4) return kBlrNothing;
    if (verdict == 1) return kBlrWrite;
    if (linked == 0) return kBlrNothing;
    if (sent != 0) return (waitedMs >= capMs) ? kBlrDone : kBlrWait;
    if (verdict == 2) return kBlrAsk;
    return (waitedMs >= capMs) ? kBlrRelock : kBlrWait;   /* nobody to ask yet */
}

/* THE WRITER'S ANSWER TO AN ASK (items.cpp BoxLockNote). mine: ItBoxWriterAt says this game writes the box; found: the box is loaded
   here with a lock object. 1 = take it: the box's lock opens (locked = 0, the pick tick's own write) and the box is marked for a write;
   0 = refuse: NO with this game's lock (or the asker's own, locked, when this game has no box), which the asker lays. */
inline int BoxLockAskTake(int mine, int found) { return (mine != 0 && found != 0) ? 1 : 0; }

/* BOX_LOCK: u8 kind (kBlmAsk / kBlmNo; T-860 kBlmCage / kBlmCageQuery) | u32 length + the box's position key (1..kBrKeyMax, height included, a key BoxKeyParse reads) |
   the lock block (ASK: the picker's lock after the pick, locked 0; NO: the writer's lock, which the picker lays). Nothing follows. */
struct BoxLockMsg
{
    int kind;
    std::string key;
    BoxLock lock;
    unsigned int gen;   /* T-860 fold 2: cage kinds only (above) */
    BoxLock base;
    BoxLockMsg() : kind(0), gen(0) {}
};
inline bool EncodeBoxLockMsg(std::vector<char>* out, const BoxLockMsg& m)
{
    if (out == 0) return false;
    out->clear();
    BoxKeyParts kp;
    if (!BoxLockKindOk(m.kind) || !BrTextOk(m.key, kBrKeyMax) || BoxKeyParse(m.key, &kp) == 0 || !BoxLockValid(m.lock)) return false;
    out->push_back((char)(unsigned char)m.kind);
    BrPutStr(out, m.key);
    BoxLockPut(out, m.lock);
    if (m.kind >= kBlmCage)
    {
        if (!BoxLockValid(m.base)) { out->clear(); return false; }
        BrPutU32(out, m.gen);
        BoxLockPut(out, m.base);
    }
    return true;
}
inline bool DecodeBoxLockMsg(const char* p, size_t size, BoxLockMsg* out)
{
    if (p == 0 || size < 1) return false;
    BoxLockMsg m;
    m.kind = (unsigned char)p[0];
    if (!BoxLockKindOk(m.kind)) return false;
    size_t off = 1;
    if (!BrGetStr(p, size, &off, kBrKeyMax, &m.key) || !BrTextOk(m.key, kBrKeyMax)) return false;
    BoxKeyParts kp;
    if (BoxKeyParse(m.key, &kp) == 0) return false;
    if (!BoxLockGet(p, size, &off, &m.lock)) return false;
    if (m.kind >= kBlmCage && (!BrGet4(p, size, &off, &m.gen) || !BoxLockGet(p, size, &off, &m.base))) return false;
    if (off != size) return false;
    if (out) *out = m;
    return true;
}

/* The record for header `h` (its flags, generation, slots, kind, key and undo list - kBrFlagUndos is set from the list) and `items`,
   into *out (replaced). false = nothing written (*out emptied): the header is out of range, an item is not valid, there are more than
   kBrMaxRows items, the item list will not encode as a PARITY_BOX answer, the undo list is not one a record may carry, or the record
   would pass kBrMaxBytes. led (may be 0): the record's ledger - the ledger flag is set exactly when one with a line is given. After
   the body: the undo list, then the ledger. */
/* a town stamp's town key: 1..kBrTownStrMax bytes, no control byte */
inline bool BoxTownStampValid(const std::string& townKey)
{
    if (townKey.empty() || townKey.size() > kBrTownStrMax) return false;
    for (size_t i = 0; i < townKey.size(); ++i) if ((unsigned char)townKey[i] < 0x20 || (unsigned char)townKey[i] == 0x7F) return false;
    return true;
}
/* why EncodeBoxRecordWhy wrote nothing: the header (or a retired flag), an item's own fields, more than kBrMaxRows items, a name past
   kBrTextMax, a pack's rows past the box record's pack limits, the record past kBrMaxBytes, the undo list / lock / town stamp / ledger,
   or the body would not encode */
const int kBeOk = 0, kBeHeader = 1, kBeItem = 2, kBeRows = 3, kBeText = 4, kBePack = 5, kBeTooBig = 6, kBeExtra = 7, kBeBody = 8;
/* a game's own write check's results (BoxWriteCheck below; BoxWriteWhyOf maps the encoder's) */
const int kBwOk = 0, kBwOverCap = 1, kBwBadItem = 2, kBwBadHeader = 3, kBwTooBig = 4, kBwBadText = 5, kBwBadPack = 6, kBwBadExtra = 7, kBwBadBody = 8;
inline int BoxTextFits(const cooppar::ParityItem& it)
{
    return (it.section.size() <= kBrTextMax && it.baseSid.size() <= kBrTextMax && it.companySid.size() <= kBrTextMax
            && it.materialSid.size() <= kBrTextMax && it.colorSid.size() <= kBrTextMax) ? 1 : 0;
}
inline int BoxPackFits(const std::vector<coopbag::BagRow>& rows)
{
    if (rows.empty()) return 1;
    const coopbag::BagLimits L = BoxBagLimits();
    if (rows.size() > (size_t)L.maxRows || !coopbag::BagNestValid(rows, L)) return 0;
    for (size_t i = 0; i < rows.size(); ++i) if (!coopbag::BagRowValid(rows[i], L)) return 0;
    return 1;
}
inline int EncodeBoxRecordWhy(std::vector<char>* out, const BoxHeader& h, const std::vector<cooppar::ParityItem>& items, const BoxLedger* led = 0)
{
    if (out == 0) return kBeBody;
    out->clear();
    BoxHeader hh = h;
    hh.format = kBrFormat;
    hh.flags &= ~(kBrFlagLedger | kBrFlagUndos | kBrFlagLock | kBrFlagTown);
    if (hh.hasTown != 0)
    {   /* the town stamp: only a valid one */
        if (!BoxTownStampValid(hh.townKey)) return kBeExtra;
        hh.flags |= kBrFlagTown;
    }
    if (led != 0 && led->line != 0ULL) hh.flags |= kBrFlagLedger;
    if (!hh.undos.empty()) hh.flags |= kBrFlagUndos;
    if (hh.hasLock != 0)
    {   /* T-1061: the lock block - only a valid lock, never on a cage (BoxHeaderValid) */
        if (!BoxLockValid(hh.lock)) return kBeExtra;
        hh.flags |= kBrFlagLock;
    }
    if ((hh.flags & kBrFlagRetired) != 0 || !BoxHeaderValid(hh)) return kBeHeader;
    if (items.size() > kBrMaxRows) return kBeRows;
    if (!BoxItemsValid(items)) return kBeItem;
    if (!BoxUndoListValid(hh.undos, hh.kind)) return kBeExtra;
    for (size_t i = 0; i < items.size(); ++i)
    {
        if (BoxTextFits(items[i]) == 0) return kBeText;
        if (BoxPackFits(items[i].bag) == 0) return kBePack;
    }
    cooppar::ParityBox m;
    m.status = cooppar::kParityStatusContents;
    m.key = hh.key;
    m.digest = cooppar::ParityDigestOf(items);
    m.items = items;
    std::vector<char> body;
    if (!cooppar::EncodeParityBox(&body, m, BoxLimits())) return kBeBody;
    std::vector<char> b;
    BrPutU32(&b, kBrMarker);
    BrPutU32(&b, hh.format);
    BrPutU32(&b, hh.generation);
    BrPutU32(&b, (unsigned int)hh.writerSlot);
    b.push_back((char)(unsigned char)hh.kind);
    BrPutU32(&b, (unsigned int)hh.ownerSlot);
    BrPutStr(&b, hh.key);
    BrPutU32(&b, hh.flags);
    BrPutU32(&b, (unsigned int)body.size());
    std::vector<char> lb;
    if ((hh.flags & kBrFlagLedger) != 0 && !BoxLedgerPut(&lb, *led)) return kBeExtra;
    if (b.size() + body.size() + lb.size() > (size_t)kBrMaxBytes) return kBeTooBig;
    b.insert(b.end(), body.begin(), body.end());
    if (!hh.undos.empty())
    {
        BrPutU32(&b, (unsigned int)hh.undos.size());
        for (size_t i = 0; i < hh.undos.size(); ++i) { BrPutU32(&b, hh.undos[i].asker); BrPutU32(&b, hh.undos[i].epoch); BrPutU32(&b, hh.undos[i].id); }
    }
    b.insert(b.end(), lb.begin(), lb.end());
    if ((hh.flags & kBrFlagLock) != 0) BoxLockPut(&b, hh.lock);
    if ((hh.flags & kBrFlagTown) != 0) { BrPutStr(&b, hh.townKey); BrPutU32(&b, hh.townResets); }
    if (b.size() > (size_t)kBrMaxBytes) return kBeTooBig;
    out->swap(b);
    return kBeOk;
}
inline bool EncodeBoxRecord(std::vector<char>* out, const BoxHeader& h, const std::vector<cooppar::ParityItem>& items, const BoxLedger* led = 0)
{
    return EncodeBoxRecordWhy(out, h, items, led) == kBeOk;
}

/* The header alone (through the body length; the body is not needed) - what the world server reads back from a stored record's
   file, at most kBrHeaderMaxBytes bytes. */
inline int DecodeBoxHeader(const char* p, size_t size, BoxHeader* out)
{
    if (p == 0) return kBrShort;
    size_t off = 0;
    unsigned int marker = 0, kind = 0;
    BoxHeader h;
    if (!BrGet4(p, size, &off, &marker)) return kBrShort;
    if (marker != kBrMarker) return kBrBadMarker;
    if (!BrGet4(p, size, &off, &h.format)) return kBrShort;
    if (h.format != kBrFormat) return kBrBadFormat;
    if (!BrGet4(p, size, &off, &h.generation) || !BrGet4(p, size, &off, &h.writerSlot)) return kBrShort;
    if (off >= size) return kBrShort;
    kind = (unsigned char)p[off];
    off += 1;
    h.kind = (int)kind;
    if (!BrGet4(p, size, &off, &h.ownerSlot)) return kBrShort;
    unsigned int len = 0;
    {
        size_t o = off;
        if (!BrGet4(p, size, &o, &len)) return kBrShort;
        if (len == 0 || len > kBrKeyMax) return kBrBadHeader;
    }
    if (!BrGetStr(p, size, &off, kBrKeyMax, &h.key)) return kBrShort;
    if (!BrGet4(p, size, &off, &h.flags) || !BrGet4(p, size, &off, &h.bodyBytes)) return kBrShort;
    if (!BoxHeaderValid(h)) return kBrBadHeader;
    if (h.bodyBytes > kBrMaxBytes) return kBrTooBig;
    if (out) *out = h;
    return kBrOk;
}
/* the length of a decoded header (the body starts there) */
inline size_t BoxHeaderBytes(const BoxHeader& h) { return (size_t)kBrFixedBytes + h.key.size() + 8u; }

/* the undo list at *off (kBrFlagUndos): kBrOk with *out filled and *off past it; kBrShort cut short; kBrBadUndos empty, over the cap
   or a key twice */
inline int BoxUndoListRead(const char* p, size_t size, size_t* off, std::vector<BoxUndoKey>* out)
{
    out->clear();
    unsigned int n = 0;
    if (!BrGet4(p, size, off, &n)) return kBrShort;
    if (n == 0 || n > kBrUndoMax) return kBrBadUndos;
    if (size - *off < (size_t)n * 12u) return kBrShort;
    for (unsigned int i = 0; i < n; ++i)
    {
        BoxUndoKey k;
        BrGet4(p, size, off, &k.asker); BrGet4(p, size, off, &k.epoch); BrGet4(p, size, off, &k.id);
        if (BoxUndoHas(*out, k.asker, k.epoch, k.id) != 0) return kBrBadUndos;
        out->push_back(k);
    }
    return kBrOk;
}
/* The whole record. kBrOk: *hOut and *itemsOut hold it (*ledOut, may be 0: its ledger - line 0 when it carries none); anything else:
   refused, and no output is touched. After the body: the undo list (kBrFlagUndos), then one whole ledger (kBrFlagLedger), then
   nothing. */
inline int DecodeBoxRecord(const char* p, size_t size, BoxHeader* hOut, std::vector<cooppar::ParityItem>* itemsOut, BoxLedger* ledOut = 0)
{
    if (p == 0) return kBrShort;
    if (size > (size_t)kBrMaxBytes) return kBrTooBig;
    BoxHeader h;
    const int hr = DecodeBoxHeader(p, size, &h);
    if (hr != kBrOk) return hr;
    const size_t off = BoxHeaderBytes(h);
    if (size - off < (size_t)h.bodyBytes) return kBrShort;
    BoxLedger led;
    {
        size_t lo = off + (size_t)h.bodyBytes;
        if ((h.flags & kBrFlagUndos) != 0)
        {
            const int ur = BoxUndoListRead(p, size, &lo, &h.undos);
            if (ur != kBrOk) return ur;
        }
        if ((h.flags & kBrFlagLedger) != 0 && !BoxLedgerGet(p, size, &lo, &led)) return kBrTrailing;
        if ((h.flags & kBrFlagLock) != 0)
        {   /* T-1061: the lock block ends the record */
            if (!BoxLockGet(p, size, &lo, &h.lock)) return kBrBadLock;
            h.hasLock = 1;
        }
        if ((h.flags & kBrFlagTown) != 0)
        {   /* the town stamp ends the record */
            if (!BrGetStr(p, size, &lo, kBrTownStrMax, &h.townKey) || !BrGet4(p, size, &lo, &h.townResets) || !BoxTownStampValid(h.townKey)) return kBrTrailing;
            h.hasTown = 1;
        }
        if (lo != size) return kBrTrailing;
    }
    if (h.bodyBytes == 0) return kBrBadBody;
    cooppar::ParityBox m;
    const int br = cooppar::DecodeParityBox(p + off, (size_t)h.bodyBytes, &m, BoxLimits());
    if (br == cooppar::kParityDecodeTooMany && p[off] == (char)cooppar::kParityStatusContents) return kBrOverCap;
    if (br != cooppar::kParityDecodeOk) return kBrBadBody;
    if (m.status != cooppar::kParityStatusContents || m.key != h.key || !BoxItemsValid(m.items)) return kBrBadBody;
    if (m.digest != cooppar::ParityDigestOf(m.items)) return kBrBadDigest;   /* the body's digest must be its own items' */
    if (hOut) *hOut = h;
    if (itemsOut) itemsOut->swap(m.items);
    if (ledOut) *ledOut = led;
    return kBrOk;
}
inline const char* BoxDecodeWhy(int why)
{
    return why == kBrOk ? "ok" : why == kBrShort ? "cut short" : why == kBrBadMarker ? "not a box record (wrong marker)"
         : why == kBrBadFormat ? "an unknown format" : why == kBrBadHeader ? "a header out of range" : why == kBrOverCap ? "more items than the cap"
         : why == kBrBadBody ? "a body that is not one whole item list for its key" : why == kBrTrailing ? "bytes after the body (or a ledger that does not read whole)"
         : why == kBrTooBig ? "larger than the byte cap" : why == kBrBadDigest ? "a body whose digest is not its items' own"
         : why == kBrBadUndos ? "an undo list that is empty, over its cap or names a key twice"
         : why == kBrBadLock ? "a lock block that is cut short or out of range" : "malformed";
}

/* THE UNDO LIST A WRITE OF A SHOP'S BOX CARRIES: the kept record's list, then the keys this game's own undos put into this box that
   it does not hold, less the keys in `done` (the shop record has their undo stored done, or no longer carries the trade), oldest
   first; past kBrUndoMax the oldest go (*dropped counts them). */
inline void BoxUndoCarry(const std::vector<BoxUndoKey>& kept, const std::vector<BoxUndoKey>& local, const std::vector<BoxUndoKey>& done,
                         std::vector<BoxUndoKey>* out, unsigned int* dropped)
{
    out->clear();
    if (dropped != 0) *dropped = 0;
    for (int pass = 0; pass < 2; ++pass)
    {
        const std::vector<BoxUndoKey>& src = (pass == 0) ? kept : local;
        for (size_t i = 0; i < src.size(); ++i)
            if (BoxUndoHas(done, src[i].asker, src[i].epoch, src[i].id) == 0 && BoxUndoHas(*out, src[i].asker, src[i].epoch, src[i].id) == 0)
                out->push_back(src[i]);
    }
    while (out->size() > kBrUndoMax) { out->erase(out->begin()); if (dropped != 0) ++*dropped; }
}
/* T-1130: THE UNDOS AND THE KIND A GAME'S WRITE OF A BOX CARRIES. A box no player owns (ownerSlot -1) carries its undo list (BoxUndoCarry
   over the stored record's keys and this game's own) whatever this game's label says - the label (labelKind: kBrKindShop when this
   game lists the box as a shop piece, else kBrKindBox) is filled some seconds after a load. The write is a shop's (kind 1) whenever it
   carries any undo - the only kind whose record may hold an undo list (BoxUndoListValid, BoxHeaderValid) - so a reader of protocol
   145 takes the list. keptUndos (this game's kept copy of the stored record carries an undo list) is a GUARD, not a case the game
   reaches: items.cpp BoxUndoListFor drops done undos only for a box this game labels a shop (its shop record read), so a write
   labelled plain carries every kept undo and undoCount already decides; were a write ever to carry none over a kept list, it stays a
   shop's - the world server refuses a kind change that drops a stored undo list (BoxKindChangeDropsUndos). A player's box carries
   none and keeps its label. */
inline int BoxCarriesUndos(int ownerSlot) { return ownerSlot < 0 ? 1 : 0; }
inline int BoxWriteKind(int labelKind, int ownerSlot, size_t undoCount, int keptUndos = 0)
{
    return (BoxCarriesUndos(ownerSlot) != 0 && (undoCount > 0 || keptUndos != 0)) ? kBrKindShop : labelKind;
}
/* T-1130 TEST-ONLY lever `boxtest plainkind` (items.cpp BoxTestPlainKind / BoxPlainArmTake): may this game's next write of a box go
   as a PLAIN box (kind 0, no undo list) - the record a shop counter's first save made when it came before the keeper's home listed the
   counter (H-T1130-kindfreeze)? Only over a stored record (haveKept: this game keeps one) that no player owns (keptOwner and the
   write's owner -1), that is a shop's (keptKind 1), and when neither the stored record nor this write carries an undo list (the world
   server refuses a kind change that drops one, BoxKindChangeDropsUndos). A record already plain needs nothing sent. */
const int kPkSend = 0, kPkNoRecord = 1, kPkOwned = 2, kPkUndos = 3, kPkPlainAlready = 4, kPkNotShop = 5;
inline int BoxPlainKindPlan(int haveKept, int keptKind, int keptOwner, int writeOwner, size_t keptUndos, size_t writeUndos)
{
    if (haveKept == 0) return kPkNoRecord;
    if (keptOwner >= 0 || writeOwner >= 0) return kPkOwned;
    if (keptUndos > 0 || writeUndos > 0) return kPkUndos;
    if (keptKind == kBrKindBox) return kPkPlainAlready;
    if (keptKind != kBrKindShop) return kPkNotShop;
    return kPkSend;
}
inline const char* BoxPlainKindWhy(int plan)
{
    switch (plan)
    {
    case kPkSend: return "written plain";
    case kPkNoRecord: return "no stored record of the box is kept here (a first write is a seed - no kind to change)";
    case kPkOwned: return "a player owns the box (its kind never changes)";
    case kPkUndos: return "the stored record or this write carries an undo list (a plain write would drop it - the world server refuses that)";
    case kPkPlainAlready: return "the stored record is a plain box already (kind 0) - nothing to send";
    case kPkNotShop: return "the stored record is not a shop's (kind 1)";
    default: break;
    }
    return "unknown plan";
}
/* the lever's arm lasts windowMs from armedAt (GetTickCount values; the difference wraps as the tick count does) */
inline int BoxPlainKindArmLive(unsigned int now, unsigned int armedAt, unsigned int windowMs)
{
    return (unsigned int)(now - armedAt) < windowMs ? 1 : 0;
}

/* ---- the world server's rule ---- */
/* 1 = slot is one of slots (a slot below 0 never is) */
inline int BrSlotIn(const std::vector<int>& slots, int slot)
{
    if (slot < 0) return 0;
    for (size_t i = 0; i < slots.size(); ++i) if (slots[i] == slot) return 1;
    return 0;
}
/* May this game write (or remove) the box? ONE WRITER, as boxowner.h: while the box's owner player's game has the box's area loaded
   only that owner may; otherwise only the area's holder. senderSlot: the writing game's slot; holderSlot: the slot the area map
   names as the box's area's holder (-1 = none); ownerSlot: the box's owner player's slot (-1 = nobody's); ownerLoaded: 1 when the
   area map shows the OWNER's game with the box's area loaded now. */
inline int BoxMayWrite(int senderSlot, int holderSlot, int ownerSlot, int ownerLoaded)
{
    if (senderSlot < 0) return 0;
    if (ownerSlot >= 0 && ownerLoaded != 0) return senderSlot == ownerSlot ? 1 : 0;
    return (holderSlot >= 0 && senderSlot == holderSlot) ? 1 : 0;
}
/* T-1130: 1 = an update may change the box's kind (storage box, shop or cage): only a box no player owns, the stored record and the
   write both naming nobody (-1). Such a box's kind is each game's LABEL from its own shop list (filled some seconds after a load), so
   two games, or one game a moment apart, may label it differently; refusing the change froze a counter for good. A player's box
   keeps its kind (its record id carries the height, and a shop or a cage never has an owner). */
inline int BoxKindMayChange(int storedOwner, int sentOwner) { return (storedOwner < 0 && sentOwner < 0) ? 1 : 0; }
/* T-1130 fold: 1 = a kind change would lose the stored record's undo list: the stored record carries one (storedUndos 1) and the
   write none. A game of this version writes a box whose kept record carries undos as a shop's (BoxWriteKind), so only an older game's
   write (it labels a counter from its own shop list and sends a plain box with no undo list) changes the kind that way: refused as
   before T-1130, so a cancelled trade's undo is never lost and done twice. */
inline int BoxKindChangeDropsUndos(int storedUndos, int sentUndos) { return (storedUndos != 0 && sentUndos == 0) ? 1 : 0; }
/* T-1130 re-check: 1 = a decoded header says its record carries an undo list (kBrFlagUndos) - what the world server keeps of a stored
   record as BoxJudgeWrite's storedUndos (store_main.cpp BoxStoredHead, from the file's first kBrHeaderMaxBytes bytes; BoxLanded, from
   the bytes it stored) */
inline int BoxHeaderUndos(const BoxHeader& h) { return (h.flags & kBrFlagUndos) != 0 ? 1 : 0; }
/* exists: a record of this id is stored; storedGen / storedOwner / storedKind: its generation, owner slot and kind (storedKind -1 =
   not known: its header could not be read, so any kind may replace it); storedOwnerLoaded: 1 when the stored
   owner's game has the area loaded; sameBytes: 1 when the write's bytes are exactly the stored record's; seed: the write is a seed
   (kBrFlagSeed); gen / sentOwner / kind: the write's generation, owner slot and kind; sentOwnerLoaded: 1 when the owner the write
   names has the area loaded. A seed is judged against the owner it names, an update against the stored owner; a shop or a cage
   never has an owner and no update changes the kind of a box a player owns (BoxKindMayChange) or drops a stored undo list by changing
   the kind (storedUndos / sentUndos: 1 when the stored record / the write carries an undo list, kBrFlagUndos; BoxKindChangeDropsUndos);
   an update must be newer, except the very same bytes again (kBrRepeat: nothing to write); only the holder may change the owner. */
inline int BoxAcceptRule(int exists, unsigned int storedGen, int storedOwner, int storedOwnerLoaded, int sameBytes, int seed, unsigned int gen,
                         int sentOwner, int sentOwnerLoaded, int kind, int senderSlot, int holderSlot, int storedKind,
                         int storedUndos = 0, int sentUndos = 0)
{
    if (exists == 0)
    {
        if (seed == 0) return kBrRefuseNoRecord;
        if (sentOwner >= 0 && kind != kBrKindBox) return kBrRefuseOwnerKind;
        return BoxMayWrite(senderSlot, holderSlot, sentOwner, sentOwnerLoaded) != 0 ? kBrAccept : kBrRefuseNotWriter;
    }
    if (seed != 0) return kBrRefuseSeedExists;
    if (BoxMayWrite(senderSlot, holderSlot, storedOwner, storedOwnerLoaded) == 0) return kBrRefuseNotWriter;
    if (gen < storedGen) return kBrRefuseOlder;
    if (gen == storedGen) return sameBytes != 0 ? kBrRepeat : kBrRefuseSameGen;
    if (storedKind >= 0 && kind != storedKind
        && (BoxKindMayChange(storedOwner, sentOwner) == 0 || BoxKindChangeDropsUndos(storedUndos, sentUndos) != 0)) return kBrRefuseKindChange;
    if (sentOwner >= 0 && kind != kBrKindBox) return kBrRefuseOwnerKind;
    if (sentOwner != storedOwner && !(holderSlot >= 0 && senderSlot == holderSlot)) return kBrRefuseOwnerChange;
    return kBrAccept;
}
/* A whole write judged: the id must parse, the bytes decode, the header's key name this id's box and its writer slot be the
   sender's, then BoxAcceptRule. loadedSlots: the slots whose games the area map shows with the box's area loaded now. storedOwner /
   storedKind: the STORED record's owner slot (-1 = nobody's, or no record) and kind (-1 = not known, or no record); storedUndos: 1 when
   the stored record carries an undo list (its header's kBrFlagUndos; 0 = none, not known or no record). sameBytes: 1 when the bytes are exactly the stored record's (the
   server tests it when the generations are equal). *hOut (may be 0): the decoded header (left default when the bytes do not
   decode). storedSale: the stored record's sale total (BoxSaleJudge). kBrAccept: store it; kBrRepeat: taken, nothing to store; anything
   else: refused. */
inline int BoxJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int holderSlot, const std::vector<int>& loadedSlots,
                         int exists, unsigned int storedGen, int storedOwner, int storedKind, int sameBytes, BoxHeader* hOut, int storedUndos = 0,
                         const BoxSale& storedSale = BoxSale())
{
    if (BoxRecIdParse(id, 0, 0, 0, 0, 0) == 0) return kBrRefuseBadId;
    BoxHeader h;
    BoxLedger led;
    if (DecodeBoxRecord(p, size, &h, 0, &led) != kBrOk) return kBrRefuseUnreadable;
    if (hOut) *hOut = h;
    if (BoxRecIdOfHeader(h) != id) return kBrRefuseWrongBox;
    if (senderSlot < 0 || h.writerSlot != senderSlot) return kBrRefuseWriter;
    const int rule = BoxAcceptRule(exists, storedGen, storedOwner, BrSlotIn(loadedSlots, storedOwner), sameBytes, (h.flags & kBrFlagSeed) != 0 ? 1 : 0,
                         h.generation, h.ownerSlot, BrSlotIn(loadedSlots, h.ownerSlot), h.kind, senderSlot, holderSlot, storedKind,
                         storedUndos, h.undos.empty() ? 0 : 1);
    if (rule != kBrAccept) return rule;
    return BoxSaleJudge(exists, storedOwner, storedSale, h.ownerSlot, led.sale) != 0 ? kBrAccept : kBrRefuseSaleLower;
}
/* A removal judged: the id must parse and the sender be the stored record's owner or the area's holder - whichever of the two is the
   writer now. A removal is sent only when the box's piece is taken down (by its owner's game, perhaps queued while the link was down
   and sent after the writer role moved), when a box's player record is replaced by its record under another id (by the box's writer:
   the area's holder once the box reads as nobody's, while the old owner's game may still have the area loaded), or when a player
   record without the height is replaced: none of these is retried, so the two games that may write the box are both taken. */
inline int BoxMayRemove(int senderSlot, int holderSlot, int ownerSlot, int ownerLoaded)
{
    if (BoxMayWrite(senderSlot, holderSlot, ownerSlot, ownerLoaded) != 0) return 1;
    if (senderSlot < 0) return 0;
    return ((ownerSlot >= 0 && senderSlot == ownerSlot) || (holderSlot >= 0 && senderSlot == holderSlot)) ? 1 : 0;
}
inline int BoxJudgeRemove(const std::string& id, int senderSlot, int holderSlot, int storedOwner, const std::vector<int>& loadedSlots)
{
    if (BoxRecIdParse(id, 0, 0, 0, 0, 0) == 0) return kBrRefuseBadId;
    return BoxMayRemove(senderSlot, holderSlot, storedOwner, BrSlotIn(loadedSlots, storedOwner)) != 0 ? kBrAccept : kBrRefuseNotWriter;
}
inline const char* BoxRefuseWhy(int why)
{
    return why == kBrAccept ? "taken"
         : why == kBrRefuseBadId ? "the id is not box.<sx>.<sy>.<sid>.<x10>.<z10>"
         : why == kBrRefuseUnreadable ? "the record's bytes are not a whole box record"
         : why == kBrRefuseWrongBox ? "the record's key names another box than its id"
         : why == kBrRefuseWriter ? "the record's writer slot is not the sending game's"
         : why == kBrRefuseSeedExists ? "a seed, and the box already has a record (the first writer won)"
         : why == kBrRefuseNoRecord ? "an update, and the box has no record to update (send a seed)"
         : why == kBrRefuseNotWriter ? "the sending game is not the box's one writer (its owner while the owner's game has the area loaded, else the area's holder)"
         : why == kBrRefuseOlder ? "its generation is lower than the stored record's"
         : why == kBrRefusePosition ? "a position-only update - a box record is always written whole"
         : why == kBrRefuseOwnerChange ? "it changes the box's owner, and only the area's holder may"
         : why == kBrRefuseOwnerKind ? "it gives a shop or a cage an owner, and only a storage box has one"
         : why == kBrRefuseSameGen ? "its generation equals the stored record's and its bytes differ"
         : why == kBrRefuseSaleLower ? "its counter's sale total is lower than the stored record's, or is not the record's owner's"
         : why == kBrRepeat ? "the very same bytes again (taken, nothing written)"
         : why == kBrRefuseKindChange ? "it changes the kind (storage box, shop or cage) of a box a player owns, or drops the stored record's undo list"
         : why == kBrRefuseHeld ? "the stored record's file is held by another program (written again at the writer's next event)"
         : why == kBrRefuseNotNext ? "its generation is not the stored record's + 1"
         : "refused";
}

/* ---- BOX_REFUSE (kMsgBoxRefuse): {str id | u32 reason | u32 stored generation | u32 sent generation} ---- */
inline std::vector<char> EncodeBoxRefuse(const std::string& id, int reason, unsigned int storedGen, unsigned int sentGen)
{
    std::vector<char> b;
    BrPutStr(&b, id.size() > kBrIdMax ? id.substr(0, kBrIdMax) : id);
    BrPutU32(&b, (unsigned int)reason);
    BrPutU32(&b, storedGen);
    BrPutU32(&b, sentGen);
    return b;
}
/* 1 = read whole (nothing after it); 0 = refused, outputs untouched */
inline int DecodeBoxRefuse(const std::vector<char>& b, std::string* id, int* reason, unsigned int* storedGen, unsigned int* sentGen)
{
    if (b.empty()) return 0;
    const char* p = &b[0];
    size_t off = 0;
    std::string s;
    unsigned int r = 0, sg = 0, ng = 0;
    if (!BrGetStr(p, b.size(), &off, kBrIdMax, &s)) return 0;
    if (!BrGet4(p, b.size(), &off, &r) || !BrGet4(p, b.size(), &off, &sg) || !BrGet4(p, b.size(), &off, &ng) || off != b.size()) return 0;
    if (id) *id = s;
    if (reason) *reason = (int)r;
    if (storedGen) *storedGen = sg;
    if (sentGen) *sentGen = ng;
    return 1;
}
/* ---- BOX_TAKEN (kMsgBoxTaken): {str id | u32 generation} - sent to the writer alone once a write the rule took (kBrAccept) is on the
   disk, and at once for the very same bytes again (kBrRepeat: that generation is stored already); never for a refused write ---- */
inline int BoxTakenNoteDue(int judge) { return (judge == kBrAccept || judge == kBrRepeat) ? 1 : 0; }
inline std::vector<char> EncodeBoxTaken(const std::string& id, unsigned int gen)
{
    std::vector<char> b;
    BrPutStr(&b, id.size() > kBrIdMax ? id.substr(0, kBrIdMax) : id);
    BrPutU32(&b, gen);
    return b;
}
/* 1 = read whole (nothing after it); 0 = refused, outputs untouched */
inline int DecodeBoxTaken(const std::vector<char>& b, std::string* id, unsigned int* gen)
{
    if (b.empty()) return 0;
    const char* p = &b[0];
    size_t off = 0;
    std::string s;
    unsigned int g = 0;
    if (!BrGetStr(p, b.size(), &off, kBrIdMax, &s) || !BrGet4(p, b.size(), &off, &g) || off != b.size()) return 0;
    if (id) *id = s;
    if (gen) *gen = g;
    return 1;
}

/* ---- BOX_ASKED (kMsgBoxAsked): {str id | u32 generation | u32 pending (1 = writes of the box were still queued on the world server)} */
inline std::vector<char> EncodeBoxAsked(const std::string& id, unsigned int gen, int pending)
{
    std::vector<char> b = EncodeBoxTaken(id, gen);
    BrPutU32(&b, pending != 0 ? 1u : 0u);
    return b;
}
/* 1 = read whole; 0 = refused (cut short, a pending other than 0 / 1, bytes after it), outputs untouched */
inline int DecodeBoxAsked(const std::vector<char>& b, std::string* id, unsigned int* gen, int* pending)
{
    if (b.size() < 4) return 0;
    unsigned int pd = 0;
    std::memcpy(&pd, &b[b.size() - 4], 4);
    if (pd > 1u) return 0;
    const std::vector<char> head(b.begin(), b.end() - 4);
    std::string s; unsigned int g = 0;
    if (DecodeBoxTaken(head, &s, &g) == 0) return 0;
    if (id) *id = s;
    if (gen) *gen = g;
    if (pending) *pending = (int)pd;
    return 1;
}
/* ---- BOX_STALE (kMsgBoxStale): {str id | u32 base generation | u32 why} - the box's writer could not write the box as it stands now
   (owner decision 2052 a), so the stored record - generation `base` or older - is out of date. Sent once per state of the box (BoxStaleDue).
   The world server keeps it as <id>.stale until it stores a record of that id above `base` (BoxStaleClears); a keep-buildings reset lays
   such a chest from its area copy (keptbox.h). ---- */
const unsigned int kBsUnreadable = 1u, kBsOverCap = 2u, kBsBadItem = 3u, kBsBadHeader = 4u, kBsTooBig = 5u, kBsBadText = 6u, kBsBadPack = 7u,
                   kBsBadExtra = 8u, kBsBadBody = 9u, kBsNoGeneration = 10u, kBsEncode = 11u, kBsMax = 11u;
inline unsigned int BoxStaleWhyOfCheck(int cw)
{
    return cw == kBwOverCap ? kBsOverCap : cw == kBwBadItem ? kBsBadItem : cw == kBwBadHeader ? kBsBadHeader : cw == kBwTooBig ? kBsTooBig
         : cw == kBwBadText ? kBsBadText : cw == kBwBadPack ? kBsBadPack : cw == kBwBadExtra ? kBsBadExtra : kBsBadBody;
}
inline const char* BoxStaleWhyName(unsigned int w)
{
    return w == kBsUnreadable ? "unreadable" : w == kBsOverCap ? "overCap" : w == kBsBadItem ? "badItem" : w == kBsBadHeader ? "badHeader"
         : w == kBsTooBig ? "tooBig" : w == kBsBadText ? "badText" : w == kBsBadPack ? "badPack" : w == kBsBadExtra ? "badExtra"
         : w == kBsBadBody ? "badBody" : w == kBsNoGeneration ? "noGeneration" : w == kBsEncode ? "encode" : "?";
}
inline std::vector<char> EncodeBoxStale(const std::string& id, unsigned int base, unsigned int why)
{
    std::vector<char> b = EncodeBoxTaken(id, base);
    BrPutU32(&b, why);
    return b;
}
/* 1 = read whole: a box record id, a why 1..kBsMax, nothing after it; 0 = refused, outputs untouched */
inline int DecodeBoxStale(const std::vector<char>& b, std::string* id, unsigned int* base, unsigned int* why)
{
    if (b.size() < 4) return 0;
    unsigned int w = 0;
    std::memcpy(&w, &b[b.size() - 4], 4);
    if (w < 1u || w > kBsMax) return 0;
    const std::vector<char> head(b.begin(), b.end() - 4);
    std::string s; unsigned int g = 0;
    if (DecodeBoxTaken(head, &s, &g) == 0 || !IsBoxRecId(s)) return 0;
    if (id) *id = s;
    if (base) *base = g;
    if (why) *why = w;
    return 1;
}
/* the game: 1 = send a BOX_STALE for this state of the box (base, why and the items' digest) - not when the last one it sent said the same */
inline int BoxStaleDue(int sent, unsigned int sentBase, unsigned int sentWhy, unsigned int sentDigest, unsigned int base, unsigned int why, unsigned int digest)
{
    return (sent == 0 || sentBase != base || sentWhy != why || sentDigest != digest) ? 1 : 0;
}
/* the base a BOX_STALE names: the newest generation this game knows stored or sent (0 = none) - any write of the box above it is newer */
inline unsigned int BoxStaleBase(int haveKept, unsigned int keptGen, int haveSent, unsigned int sentGen)
{
    unsigned int b = 0;
    if (haveKept != 0) b = keptGen;
    if (haveSent != 0 && sentGen > b) b = sentGen;
    return b;
}
/* <id>.stale beside the record: one line "stale <base> <why>" */
inline std::string EncodeStaleMark(unsigned int base, unsigned int why)
{
    char t[64];
    std::sprintf(t, "stale %u %u\n", base, why);
    return std::string(t);
}
/* 1 = read (*base, *why); 0 = not a mark this build reads */
inline int DecodeStaleMark(const std::string& t, unsigned int* base, unsigned int* why)
{
    unsigned int b = 0, w = 0;
    char tail = 0;
    if (t.size() > 64 || std::sscanf(t.c_str(), "stale %u %u%c", &b, &w, &tail) < 2 || (tail != 0 && tail != '\n' && tail != '\r') || w < 1u || w > kBsMax) return 0;
    if (base) *base = b;
    if (why) *why = w;
    return 1;
}
/* the world server: a record of generation `gen` that landed clears the mark only when it is above the mark's base (an older write still
   queued when the mark came lands at or below it) */
inline int BoxStaleClears(int haveMark, unsigned int markBase, unsigned int gen) { return (haveMark != 0 && gen > markBase) ? 1 : 0; }
/* the reset: the mark stands against the stored record of generation `gen` (a record above the base is newer than the mark) */
inline int BoxStaleStands(int haveMark, unsigned int markBase, unsigned int gen) { return (haveMark != 0 && gen <= markBase) ? 1 : 0; }
/* the world server serves a box record (every road: feed, preload, area answer, relay): 1 = a BOX_STALE notice goes first, on the same
   line - its mark stands against the stored generation. The game keeps such a record for its numbering and never lays it: its own box
   (the area copy) stands until the box's writer writes a newer generation, which clears the mark. */
inline int BoxServeNotice(int haveMark, unsigned int markBase, unsigned int storedGen) { return BoxStaleStands(haveMark, markBase, storedGen); }
/* the game: a kept record of generation `gen` and the newest BOX_STALE notice the world server sent of its id (base). kBlhLay: laid as
   any record; kBlhHeld: never laid - this game's box stands; kBlhClear: the record is newer than the notice - the notice is forgotten
   and the record laid */
const int kBlhLay = 0, kBlhHeld = 1, kBlhClear = 2;
inline int BoxLayHeld(int haveNotice, unsigned int noticeBase, unsigned int gen)
{
    if (haveNotice == 0) return kBlhLay;
    return BoxStaleStands(1, noticeBase, gen) != 0 ? kBlhHeld : kBlhClear;
}
/* the game's write of a box it writes: 1 = written even when its contents are what it last sent - a BOX_STALE of the box is sent or owed,
   or the world server holds its record out of date; only a newer generation stored clears the mark */
inline int BoxStaleForcesWrite(int staleSent, int staleOwed, int held) { return (staleSent != 0 || staleOwed != 0 || held != 0) ? 1 : 0; }
/* the link to the world server dropped: a BOX_STALE the link took may never have reached it - owed again, sent after the next WELCOME */
inline void BoxStaleLinkLost(int* sent, int* owed) { if (*sent != 0) { *owed = 1; *sent = 0; } }
/* the apply scan, a box whose kept record was decided held (latched at latchGen / latchBase): 1 = decide it again - the latch is off, the
   record is no longer held, or the record or the notice changed. Held and unchanged: nothing is decided again (an event, not a scan) */
inline int BoxHeldRedecide(int latched, unsigned int latchGen, unsigned int latchBase, int heldNow, unsigned int gen, unsigned int base)
{
    return (latched == 0 || heldNow == 0 || gen != latchGen || base != latchBase) ? 1 : 0;
}
/* A PLAYER'S BOX WHOSE KEPT RECORD IS HELD OUT OF DATE is written by its owner's game: his box is the one the record lacks, and another
   game writes nothing over the record (BoxHeldNothingNew). What this game does with it now - marked: a change of it is owed already;
   writerNow: this game's writer reading (1 this game, 0 another game, 2 cannot be told yet, -1 the box is not found).
   kBhoWrite: mark it. kBhoAsk: ask again at the next scan. kBhoNo: nothing until this game becomes the box's writer, which is an event */
const int kBhoNo = 0, kBhoWrite = 1, kBhoAsk = 2;
inline int BoxHeldOwnerDoes(int playersBox, int ownerHere, int marked, int writerNow)
{
    if (playersBox == 0 || ownerHere == 0 || marked != 0) return kBhoNo;
    return (writerNow == 1) ? kBhoWrite : (writerNow == 2) ? kBhoAsk : kBhoNo;
}

/* ---- THE GAME'S OWN READING OF A BOX, MADE WRITABLE (owner decision 2052 a: the record holds what the game's own save holds) ----
   As the game's own save and load do: a quantity below 1 becomes 1 (the load's "Item quantity error"), a quality or charges that is not
   a finite number 0; an item with no base record (the game makes none from it) is dropped alone - a pack with the rows inside it - and
   never the whole box. Counted in *st. */
struct BoxFixStats { int qtyFixed, numFixed, noBase, innerLost; BoxFixStats() : qtyFixed(0), numFixed(0), noBase(0), innerLost(0) {} };
inline void BoxFixRows(std::vector<coopbag::BagRow>* rows, BoxFixStats* st)
{
    std::vector<int> dropped(rows->size(), 0);
    std::vector<unsigned int> moved(rows->size(), 0u);   /* a kept row's new 1-based index */
    std::vector<coopbag::BagRow> keep;
    for (size_t i = 0; i < rows->size(); ++i)
    {
        coopbag::BagRow r = (*rows)[i];
        const unsigned int p = r.parent;
        const int inDropped = (p != 0 && (size_t)p <= i && dropped[p - 1] != 0) ? 1 : 0;
        if (inDropped != 0) { dropped[i] = 1; ++st->innerLost; continue; }
        if (r.baseSid.empty()) { dropped[i] = 1; ++st->noBase; continue; }
        if (r.qty < 1u) { r.qty = 1u; ++st->qtyFixed; }
        if (!coopbag::BagFloatOk(r.quality)) { r.quality = 0.0f; ++st->numFixed; }
        if (!coopbag::BagFloatOk(r.charges)) { r.charges = 0.0f; ++st->numFixed; }
        if (p != 0 && (size_t)p <= i) r.parent = moved[p - 1];
        keep.push_back(r);
        moved[i] = (unsigned int)keep.size();
    }
    rows->swap(keep);
}
inline void BoxItemsFix(std::vector<cooppar::ParityItem>* items, BoxFixStats* st)
{
    std::vector<cooppar::ParityItem> keep;
    keep.reserve(items->size());
    for (size_t i = 0; i < items->size(); ++i)
    {
        cooppar::ParityItem& it = (*items)[i];
        if (it.baseSid.empty()) { ++st->noBase; st->innerLost += (int)it.bag.size(); continue; }
        if (it.quantity < 1) { it.quantity = 1; ++st->qtyFixed; }
        if (!coopbag::BagFloatOk(it.quality)) { it.quality = 0.0f; ++st->numFixed; }
        if (!coopbag::BagFloatOk(it.charges)) { it.charges = 0.0f; ++st->numFixed; }
        BoxFixRows(&it.bag, st);
        keep.push_back(it);
    }
    items->swap(keep);
}
/* ---- BOX_ASK (kMsgBoxAsk): {u32 n | n x str id}, at most kBoxAskMaxIds ids ---- */
const size_t kBoxAskMaxIds = 256u;
inline std::vector<char> EncodeBoxAsk(const std::vector<std::string>& ids)
{
    std::vector<char> b;
    const size_t n = ids.size() > kBoxAskMaxIds ? kBoxAskMaxIds : ids.size();
    BrPutU32(&b, (unsigned int)n);
    for (size_t i = 0; i < n; ++i) BrPutStr(&b, ids[i].size() > kBrIdMax ? ids[i].substr(0, kBrIdMax) : ids[i]);
    return b;
}
/* 1 = read whole; 0 = refused (cut short, too many ids, bytes after it), *ids untouched */
inline int DecodeBoxAsk(const std::vector<char>& b, std::vector<std::string>* ids)
{
    if (b.empty()) return 0;
    const char* p = &b[0];
    size_t off = 0;
    unsigned int n = 0;
    if (!BrGet4(p, b.size(), &off, &n) || n > kBoxAskMaxIds) return 0;
    std::vector<std::string> v;
    for (unsigned int i = 0; i < n; ++i)
    {
        std::string s;
        if (!BrGetStr(p, b.size(), &off, kBrIdMax, &s)) return 0;
        v.push_back(s);
    }
    if (off != b.size()) return 0;
    if (ids) ids->swap(v);
    return 1;
}
/* THE WORLD SERVER'S MEMORY OF EACH WRITER'S STORED WRITES: per box record, each writer slot's newest accepted generation (kept beside the
   record's file, so a restart keeps it). A seed starts the record's line again (the record did not exist): the slots before it go. */
inline void BoxSlotGenNote(std::map<int, unsigned int>* m, int slot, unsigned int gen, int seed)
{
    if (m == 0) return;
    if (seed != 0) m->clear();
    if (slot < 0) return;
    std::map<int, unsigned int>::iterator it = m->find(slot);
    if (it == m->end()) (*m)[slot] = gen; else if (gen > it->second) it->second = gen;
}
inline unsigned int BoxSlotGenOf(const std::map<int, unsigned int>& m, int slot)
{
    std::map<int, unsigned int>::const_iterator it = m.find(slot);
    return it == m.end() ? 0u : it->second;
}
/* the text kept beside the record: one "slot generation" line per slot */
inline std::string EncodeSlotGens(const std::map<int, unsigned int>& m)
{
    std::string t;
    for (std::map<int, unsigned int>::const_iterator it = m.begin(); it != m.end(); ++it)
    { char b[48]; std::sprintf(b, "%d %u\n", it->first, it->second); t += b; }
    return t;
}
/* 1 = every line read (an empty text is no slot); 0 = a line that is not "slot generation" - *m untouched */
inline int DecodeSlotGens(const std::string& t, std::map<int, unsigned int>* m)
{
    std::map<int, unsigned int> r;
    size_t at = 0;
    while (at < t.size())
    {
        size_t e = t.find('\n', at);
        if (e == std::string::npos) e = t.size();
        const std::string line = t.substr(at, e - at);
        at = e + 1;
        if (line.empty()) continue;
        size_t p = 0;
        long a = 0, g = 0;
        if (BrParseLong(line, &p, line.size(), 0, &a) == 0 || p >= line.size() || line[p] != ' ') return 0;
        ++p;
        if (BrParseLong(line, &p, line.size(), 0, &g) == 0 || p != line.size() || a < 0 || a > kBrMaxSlot || g < 0) return 0;
        r[(int)a] = (unsigned int)g;
    }
    if (m) m->swap(r);
    return 1;
}
/* BOX_ASKED's answer g (this game's newest stored write of the box) against its writes the link carried and no answer came for
   (chain): the newest of them stored (0 = none) - every one is answered by it (those above g were not stored) */
inline unsigned int BoxAskedStored(const std::vector<unsigned int>& chain, unsigned int g)
{
    unsigned int best = 0;
    for (size_t i = 0; i < chain.size(); ++i) if (chain[i] <= g && chain[i] > best) best = chain[i];
    return best;
}

/* ---- a game's intake of an arriving record ----
   A record that reaches a game (the world server's forward or its feed) is kept in that game's box table only when its id is one
   MakeBoxRecId makes, it decodes whole, its key names that very id, and its generation is not lower than the copy already kept for
   that id (an equal generation replaces the copy: the world server stores one set of bytes per generation). Anything else is
   counted by its reason and never kept - never part of a box. */
const int kBiKeep = 0, kBiBadId = 1, kBiUnreadable = 2, kBiWrongBox = 3, kBiOlder = 4,
          kBiLegacy = 5,   /* a player's box stored under its id without the height: *hOut and *itemsOut hold it, and the caller keeps it
                              under BoxRecIdOfHeader's id unless a record of that id with a generation not lower is kept */
          kBiMax = 5;
/* 1 = an arriving record of generation newGen replaces the kept copy (none kept, or newGen not lower than copyGen) */
inline int BoxKeepArrived(int haveCopy, unsigned int copyGen, unsigned int newGen)
{
    if (haveCopy == 0) return 1;
    return newGen >= copyGen ? 1 : 0;
}
/* kBiKeep: *hOut and *itemsOut hold the record; kBiOlder: *hOut holds its header, *itemsOut untouched; anything else: neither is
   touched. *decodeWhy: the decoder's reason when kBiUnreadable, else kBrOk. */
inline int BoxIntakeJudge(const std::string& id, const char* p, size_t size, int haveCopy, unsigned int copyGen,
                          BoxHeader* hOut, std::vector<cooppar::ParityItem>* itemsOut, int* decodeWhy, BoxLedger* ledOut = 0)
{
    if (decodeWhy) *decodeWhy = kBrOk;
    if (BoxRecIdParse(id, 0, 0, 0, 0, 0) == 0) return kBiBadId;
    BoxHeader h;
    std::vector<cooppar::ParityItem> items;
    BoxLedger led;
    const int d = DecodeBoxRecord(p, size, &h, &items, &led);
    if (d != kBrOk) { if (decodeWhy) *decodeWhy = d; return kBiUnreadable; }
    if (BoxRecIdOfHeader(h) != id)
    {
        if (BoxIsPlayerRec(h.kind, h.ownerSlot) == 0 || MakeBoxRecId(h.key) != id || BoxRecIdOfHeader(h).empty()) return kBiWrongBox;
        if (hOut) *hOut = h;
        if (itemsOut) itemsOut->swap(items);
        if (ledOut) *ledOut = led;
        return kBiLegacy;
    }
    if (hOut) *hOut = h;
    if (BoxKeepArrived(haveCopy, copyGen, h.generation) == 0) return kBiOlder;
    if (itemsOut) itemsOut->swap(items);
    if (ledOut) *ledOut = led;
    return kBiKeep;
}
/* ---- a game's own write of a box record ----
   The record a writer sends: the box read whole, its header naming this game as the writer. No record when the box has more than
   kBrMaxRows items or would pass kBrMaxBytes (a box written in part would lose the rest). */
inline int BoxWriteWhyOf(int be)
{
    return be == kBeOk ? kBwOk : be == kBeHeader ? kBwBadHeader : be == kBeItem ? kBwBadItem : be == kBeRows ? kBwOverCap : be == kBeText ? kBwBadText
         : be == kBePack ? kBwBadPack : be == kBeTooBig ? kBwTooBig : be == kBeExtra ? kBwBadExtra : kBwBadBody;
}
inline const char* BoxWriteWhyName(int cw)
{
    return cw == kBwOk ? "ok" : cw == kBwOverCap ? "more items than a box record holds" : cw == kBwBadItem ? "an item is not valid"
         : cw == kBwBadHeader ? "the header is out of range" : cw == kBwTooBig ? "the record would pass the byte cap"
         : cw == kBwBadText ? "a name longer than a box record carries" : cw == kBwBadPack ? "a pack's rows past a box record's pack limits"
         : cw == kBwBadExtra ? "its undo list, lock, town stamp or ledger is not one a record carries" : "the item list would not encode";
}
/* The record for header h (its generation and flags as they are) and items, into *out (may be 0; emptied unless kBwOk). kBwOk: the
   record; kBwOverCap: more items than kBrMaxRows, or the record would not fit (kBrMaxBytes or the item list's own limits);
   kBwBadItem: an item is not valid (no base record, a quantity below 1, a number that is not finite); kBwBadHeader: the header is out
   of range. Encoding the same box twice with generation 0 and no flags gives the same bytes: the caller's "unchanged" test.
   craft (may be 0): the crafting bench's part of the ledger the write will carry - its finish count and its work (orders' progress, bar,
   input amounts) - added after the record's bytes, so a change to them with the same items is not "unchanged" (F2586). A box with
   neither (or craft 0) gives exactly the bytes it gave before. A counter's sale total (T-965) is added after them the same way.
   These bytes never leave the game. */
const unsigned int kBrProbeCraft = 0x31574342u;   /* 'BCW1': the check's craft part follows (the check's bytes only) */
const unsigned int kBrProbeSale = 0x31534C42u;    /* 'BLS1': the check's sale total follows (the check's bytes only) */
inline int BoxWriteCheck(const BoxHeader& h, const std::vector<cooppar::ParityItem>& items, std::vector<char>* out, const BoxLedger* craft = 0)
{
    if (out) out->clear();
    if (items.size() > kBrMaxRows) return kBwOverCap;
    BoxHeader hh = h;
    hh.format = kBrFormat;
    if (!BoxHeaderValid(hh)) return kBwBadHeader;
    if (!BoxItemsValid(items)) return kBwBadItem;
    std::vector<char> b;
    const int be = EncodeBoxRecordWhy(&b, hh, items);
    if (be != kBeOk) return BoxWriteWhyOf(be);
    if (craft != 0 && (craft->craftCount != 0u || craft->work.have != 0))
    {   /* the bench's count and work, as the write's ledger carries them */
        BrPutU32(&b, kBrProbeCraft);
        BrPutU32(&b, (craft->craftCount != 0u ? kBlFlagCraft : 0u) | (craft->work.have != 0 ? kBlFlagCraftWork : 0u));
        BoxLedgerCraftTailPut(&b, *craft);
    }
    if (craft != 0 && craft->sale.line != 0ULL) { BrPutU32(&b, kBrProbeSale); BrPutU32(&b, craft->sale.owner); BrPutU64(&b, craft->sale.total); }   /* T-965 */
    if (out) out->swap(b);
    return kBwOk;
}
/* The generation of this game's next write. haveKept / keptGen: the record of the box this game holds (received from the world
   server, or this game's own write kept until a refusal takes it back); haveSent / sentGen: this game's own last write of it, or the stored generation a refusal named. 1 = a seed at generation
   1 (no record known); 0 = an update one above the higher of the two; -1 = no write (the generation cannot go higher). */
inline int BoxWriteGen(int haveKept, unsigned int keptGen, int haveSent, unsigned int sentGen, unsigned int* gen)
{
    if (haveKept == 0 && haveSent == 0) { if (gen) *gen = 1u; return 1; }
    unsigned int base = 0;
    if (haveKept != 0) base = keptGen;
    if (haveSent != 0 && sentGen > base) base = sentGen;
    if (base == 0xFFFFFFFFu) return -1;
    if (gen) *gen = base + 1u;
    return 0;
}
/* the copy of a box that is gone from this game's ground may go out: wg = BoxWriteGen's answer. It is an update; a first record only
   for a box built where a removal of the old record was owed (goneSeed) - its own write waited for that removal */
inline int BoxCopyGenOk(int wg, int goneSeed) { return (wg == 0 || (wg == 1 && goneSeed != 0)) ? 1 : 0; }
/* 1 = nothing to write: this game's last write carried these very contents (sameContents: the same key, kind, owner, writer and
   items) and no record newer than that write has reached this game since */
/* T-1533 gap 6: a BOX_ASKED (this game's writes the link lost, or that had no answer) naming this game's newest STORED write below the
   write it last sent, with nothing of it still queued on the world server: that write was never stored and nobody said so - the box is
   written again (its contents not skipped as unchanged) - only when that write is the one this game had sent when it asked (askHave /
   askGen: a write sent after the ask gets its own answer) and another game is not the box's writer now (writerNow, BoxRecWriterNow's
   answer: 0 = another game writes it - never re-marked; 1 = this game; -1 = the box is not loaded here; 2 = cannot be told yet - the
   box is marked and the mark waits until the writer can be read, as any mark does). 1 = write it again */
inline int BoxAskedRewrite(int haveSent, unsigned int sentGen, unsigned int storedGen, int pending, int askHave, unsigned int askGen, int writerNow)
{
    return (haveSent != 0 && pending == 0 && storedGen < sentGen && askHave != 0 && askGen == sentGen && writerNow != 0) ? 1 : 0;
}
inline int BoxWriteUnchanged(int haveSent, unsigned int sentGen, int haveKept, unsigned int keptGen, int sameContents)
{
    if (haveSent == 0 || sameContents == 0) return 0;
    if (haveKept != 0 && keptGen > sentGen) return 0;
    return 1;
}
/* What a BOX_REFUSE changes in this game's own write state - it applies nothing to the box. Older, the same generation with other
   bytes, a seed where a record exists, or a sale total below the stored one: the stored generation is known, so the next write is an
   update above it, made on the stored record (kBwrRaise). No
   record to update: the next write is a seed (kBwrSeed). Not the writer, or an owner change: the games read the box's writer or owner
   differently right now - the write is tried again later, once their reads may agree (kBwrRetry; the write state is unchanged). Any
   other reason: nothing (kBwrNone). */
const int kBwrNone = 0, kBwrRaise = 1, kBwrSeed = 2, kBwrRetry = 3;
inline int BoxRefuseNext(int reason, unsigned int storedGen, int* haveSent, unsigned int* sentGen)
{
    if (reason == kBrRefuseOlder || reason == kBrRefuseSameGen || reason == kBrRefuseSeedExists || reason == kBrRefuseSaleLower)
    {
        if (*haveSent == 0 || storedGen > *sentGen) *sentGen = storedGen;
        *haveSent = 1;
        return kBwrRaise;
    }
    if (reason == kBrRefuseNoRecord) { *haveSent = 0; *sentGen = 0; return kBwrSeed; }
    if (reason == kBrRefuseNotWriter || reason == kBrRefuseOwnerChange) return kBwrRetry;
    return kBwrNone;
}

inline const char* BoxIntakeWhy(int why)
{
    switch (why)
    {
    case kBiKeep: return "kept";
    case kBiBadId: return "the id is not a box record id";
    case kBiUnreadable: return "the record does not decode";
    case kBiWrongBox: return "the record's key names another box";
    case kBiOlder: return "older than the kept copy";
    case kBiLegacy: return "a player's box under its id without the height (kept under its height id)";
    default: return "unknown";
    }
}

/* ---- the stored record put into the box at its area's load ----
   The box's ONE WRITER puts the world server's record into its box once per load of the box's area, after the engine has built the
   box from the area file (whichever copy the game loaded), so the world server's copy wins. A game that does not write the box puts
   nothing into it: its copy follows the writer's. The state of one box's apply at this load (reset when its area leaves the game's
   loaded ground, at world teardown and at a link loss): */
const int kBasNone = 0;       /* not decided yet at this load */
const int kBasWait = 1;       /* waiting: a move not published, items cannot be made yet, the cursor over the box's window, the
                                 writer not known yet, or the stored record a refusal named not here yet */
const int kBasDone = 2;       /* applied, or not needed (the box is that record or a newer one) */
const int kBasNotWriter = 3;  /* another game writes the box now: its moves are not held here (looked at again: a game that
                                 becomes the writer again applies afresh) */
const int kBasRefused = 4;    /* the record was not laid at this load (the swap twice did not give its contents, or the merged swap
                                 twice did not start): this game's box stands and is written as the next generation above that
                                 record - a newer stored record is tried afresh before that write */
const int kBasNoBox = 6;      /* the record's box is not found here (looked for again) */
const int kBasHeldFail = 7;   /* the record was not laid at this load for a reason other than items this game cannot make: nothing
                                 is written from the box and its moves in and out are undone until a later update succeeds (a newer
                                 stored record, the area loaded again, or a link loss) */
const int kBasMax = 7;

/* A TOWN RESET (the town's holder decided a new version and raised the town's reset count, townverwire.h TownVer.resets): the engine
   rebuilds the town's area - at once on the deciding game, at the next visit on a game that had the area loaded or loads a save built
   under the old version (townver.cpp) - and deals its boxes fresh loot and locks. Each game notes per (area, town) the count ITS copy
   was built with (builtWith; -1 = built before any count this game knows, a rebuild still owed). The stamp of a record: its count when
   it names the box's town, else 0 (unstamped, or another town).
   THE APPLY: 1 = a stored record of a box no player owns, standing inside one of a town's buildings (townBox), is NOT laid - exactly
   when this game's copy was rebuilt by a later reset than the record's stamp (builtWith > stamp). The box keeps the engine's fresh loot
   and lock, and its next write becomes the record. Nothing else is skipped: no note of the copy's build (builtKnown 0), a player's box,
   a box in no town building. */
inline unsigned int BoxTownStampOf(int recHasTown, const std::string& recTownKey, unsigned int recResets, const std::string& townKey)
{
    return (recHasTown != 0 && recTownKey == townKey) ? recResets : 0u;
}
inline int BoxTownResetSkip(int playerBox, int townBox, int builtKnown, int builtWith, unsigned int stamp)
{
    if (playerBox != 0 || townBox == 0 || builtKnown == 0 || builtWith < 0) return 0;
    return (unsigned int)builtWith > stamp ? 1 : 0;
}
/* THE WRITE of such a box: the stamp it carries is the count its contents were built under - this game's copy's builtWith, or the
   stamp of the stored record the box holds now (holdsRec: the record's generation is the box's) when higher. kBtsGated = those
   contents are older than the town's count this game knows (known: the copy was not rebuilt yet - a save built under the old version,
   or a version that arrived while the area was loaded; the engine rebuilds it at the next visit): not written, the mark stays, so stale
   contents never go out under a newer stamp; a copy built before any count (builtWith < 0) is gated once a count is known. kBtsNone = no
   stamp (a player's box, a box in no town building, no note of the build, a copy built before any count while none is known). */
enum { kBtsNone = 0, kBtsStamp = 1, kBtsGated = 2 };
inline int BoxTownWriteStamp(int playerBox, int townBox, int builtKnown, int builtWith, int knownHave, unsigned int known, int holdsRec,
                             unsigned int recStamp, unsigned int* stamp)
{
    *stamp = 0u;
    if (playerBox != 0 || townBox == 0 || builtKnown == 0) return kBtsNone;
    long long contents = builtWith;
    if (holdsRec != 0 && (long long)recStamp > contents) contents = (long long)recStamp;
    if (knownHave == 0 && contents < 0) return kBtsNone;   /* T-1575 G4 review fold 5: built before any count, and still none known here */
    if ((knownHave != 0 && contents < (long long)known) || contents < 0) return kBtsGated;
    *stamp = (unsigned int)contents;
    return kBtsStamp;
}
/* 1 = the stored record must be put into this game's box: one is stored, and the box is not already that record or a newer one
   (haveMine 0: nothing put into or written from the box in this world - a game that loaded the world again always applies) */
inline int BoxApplyNeeded(int haveStored, unsigned int storedGen, int haveMine, unsigned int mineGen)
{
    if (haveStored == 0) return 0;
    if (haveMine == 0) return 1;
    return storedGen > mineGen ? 1 : 0;
}
/* T-1533 (F2375): AN AREA PUT AWAY FORGETS EVERY BOX'S VERSION MARK (haveMine / mineGen: 'this game's box is that record'). The
   engine destroys the box objects with the area and the next load rebuilds them from an area file of any age (T3229: a town's only
   saved copy predated its shops' fill), so a mark kept across it describes nothing. It was forgotten for a player's box only; a town
   box kept it and BoxApplyNeeded judged its stored record 'not needed' over an empty box. Forgotten for every box, the next load's
   apply compares the loaded box with the stored record: the same contents settle it (nothing laid); different contents are laid. */
inline void BoxPutAwayMark(int* haveMine, unsigned int* mineGen) { *haveMine = 0; *mineGen = 0; }
/* T-1533 (F2381 design B): the put-away forgets the version mark whenever there is one (BoxPutAwayMark), a town box's as a player's -
   nothing in memory stands for a destroyed box. What keeps an older stored record off a newer area file is that every change of a town
   box reaches the world server before its load is decided: the load waits for this game's owed and unanswered saves of the box
   (BoxApplyOwedWait), then lays the stored record unless the loaded box already holds it. */
/* the reset entered only to forget the mark (no apply state, no hold, no change made while the record could not be known) keeps the
   stored generation a refusal named (knownHave / knownGen): the wait for that newer record goes on. 1 = keep. */
inline int BoxPutAwayKeepKnown(int applyNone, int holdOn, int chgUnknown) { return (applyNone != 0 && holdOn == 0 && chgUnknown == 0) ? 1 : 0; }
/* a write from the copy read at a box's mark awaits its answer (awaitHave, awaitGen); the BOX_TAKEN or BOX_REFUSE of generation `gen`
   ends that wait when it names the same write. 1 = answered. */
inline int BoxSnapAnswered(int awaitHave, unsigned int awaitGen, unsigned int gen) { return (awaitHave != 0 && awaitGen == gen) ? 1 : 0; }
/* T-1533 re-check fold (2): the answer is the COPY's only when it names the copy's generation AND no live write of this game at that
   generation is in its chain (liveAtGen) - an own live write's BOX_TAKEN / BOX_REFUSE never clears the copy's await. 1 = the copy's. */
inline int BoxCopyAnswered(int awaitHave, unsigned int awaitGen, unsigned int gen, int liveAtGen)
{
    return (BoxSnapAnswered(awaitHave, awaitGen, gen) != 0 && liveAtGen == 0) ? 1 : 0;
}
/* T-1533 re-check fold (1): a town box's kept copy is never sent while this game has an unanswered live write of the box (ownUnanswered,
   within the hand-over safety limit): its base counts only confirmed versions, so it would take that write's generation. It stays owed;
   the write's BOX_TAKEN (the copy's base moves to it) or BOX_REFUSE ends the hold and the copy goes at the base+1 then. 1 = hold. */
inline int BoxCopyHoldForOwn(int playerBox, int ownUnanswered) { return (playerBox == 0 && ownUnanswered != 0) ? 1 : 0; }
/* re-check fold (events, not a timer): ownUnanswered is ANY live write still in this game's chain - only its answer (BOX_TAKEN /
   BOX_REFUSE) or a dropped link (the chain is cleared) ends the hold, never the hand-over safety limit. And the copy's generation must
   be above every live write still in the chain (liveHave, liveMax): else it is logged and never sent. 1 = may be sent. */
inline int BoxCopyAboveOwn(unsigned int gen, int liveHave, unsigned int liveMax) { return (liveHave == 0 || gen > liveMax) ? 1 : 0; }
/* T-1533 (F2381 design B) 1: a box change marked off the main thread is queued to it (the box tick and the area save drain the queue),
   never dropped; only a full queue loses it - counted and logged. */
const int kBmqMark = 0, kBmqQueue = 1, kBmqFull = 2;
const size_t kBoxMarkQueueCap = 4096u;
inline int BoxMarkRoad(int onMain, size_t queued)
{
    if (onMain != 0) return kBmqMark;
    return (queued < kBoxMarkQueueCap) ? kBmqQueue : kBmqFull;
}
/* 3: the copy read at the box's mark (snapHave) was read before the area's latest put-away: snapSeq is the area's put-away count when
   it was read, areaSeq the count now; forced = a copy whose write was lost or refused for a retry (it stays the pre-put-away copy).
   1 = a pre-put-away copy. */
inline int BoxSnapAway(int snapHave, unsigned int snapSeq, unsigned int areaSeq, int forced)
{
    if (snapHave == 0) return 0;
    return (forced != 0 || snapSeq != areaSeq) ? 1 : 0;
}
/* 3: a town box owed with a pre-put-away copy is written from that copy first, its area loaded again or not - never from the box read
   now, which the engine may have rebuilt from an older area file. 1 = write the copy. A player's box: 0 (its own roads, unchanged). */
inline int BoxWriteAwayFirst(int playerBox, int marked, int awayCopy) { return (playerBox == 0 && marked != 0 && awayCopy != 0) ? 1 : 0; }
/* 2: the load's apply of a town box's stored record waits while this game owes the box a save from its pre-put-away copy (marked and
   awayCopy) or has a save of it unanswered (unanswered: the copy's write or a live write, e.g. the area save's, not yet answered). The
   world server's BOX_TAKEN / BOX_REFUSE (or the link's loss, which makes it owed again) ends the wait: an event, no clock. 1 = wait. */
inline int BoxApplyOwedWait(int playerBox, int marked, int awayCopy, int unanswered)
{
    if (playerBox != 0) return 0;
    if (unanswered != 0) return 1;
    return (marked != 0 && awayCopy != 0) ? 1 : 0;
}
/* 5: a town box whose area is put away (or whose write finds it gone) with a change owed and no copy of it read: the change is lost
   (counted, logged) - the box is never written later from the box loaded again. A change marked while another game wrote the box
   (notWriter) is that game's to write: no loss here. 1 = lost. */
inline int BoxPutAwayLost(int playerBox, int marked, int snapHave, int notWriter)
{
    return (playerBox == 0 && marked != 0 && snapHave == 0 && notWriter == 0) ? 1 : 0;
}
/* 4: a link lost while a town box's copy write awaits its answer: the copy kept for it (copyKept) is owed again and sent once the link
   and the box's records are back - always sent: re-check fold (F1) forgets the write's fingerprint and number, so the 'nothing changed'
   check never skips it (a copy the world server already stored comes back in the feed: BoxCopyNewerIn). 1 = owed again. */
inline int BoxLinkLostResend(int playerBox, int snapAwait, int copyKept) { return (playerBox == 0 && snapAwait != 0 && copyKept != 0) ? 1 : 0; }
/* T-1533 review fold (H1): a town box's kept copy is a COMPARE-AND-SET write against the stored version it was read from (its base).
   Re-check fold (F2): the base counts only versions the world server CONFIRMED - the kept record (one received from the world server, or
   this game's own write that BOX_TAKEN answered 'stored': BoxTakenArrive keeps it), never this game's unanswered last write (sentGen): a
   copy built on an unanswered write that another game's write then beat would go above that game's change. baseHave 0 = no confirmed
   record was known (the copy can only go as a seed). */
inline void BoxCopyBase(int haveKept, unsigned int keptGen, int* baseHave, unsigned int* base)
{
    *baseHave = (haveKept != 0) ? 1 : 0;
    *base = (haveKept != 0) ? keptGen : 0u;
}
/* F2: this game's OWN write confirmed stored at ownGen while a copy based below it is owed (BOX_TAKEN, its record in the feed, or a
   refusal of the copy naming it): when it sits directly on the copy's base (base+1) only this game moved the box past the base - the
   copy (read after that write was sent) is based on it now and goes above it. Anything else: not this game's alone (a stale loss stays). 1 = raise. */
inline int BoxCopyOwnRaise(int baseHave, unsigned int base, int seed, unsigned int ownGen)
{
    if (seed != 0) return (ownGen == 1u) ? 1 : 0;   /* a seed copy: this game's own first record */
    return (baseHave != 0 && base != 0xFFFFFFFFu && ownGen == base + 1u) ? 1 : 0;
}
/* F3: why a copy sent again is not written by this game - the area holding its place has no holder (noHolder 1), or another game holds it */
inline const char* BoxCopyNotWriterWhy(int noHolder) { return (noHolder != 0) ? "noholder" : "otherwriter"; }
/* the copy's write: numbered base+1 - never one above the newest record known now - so the world server's older / same-generation
   refusal (BoxAcceptRule) refuses a copy whose base another game's write has passed. seed 1 (after a 'no record' refusal): generation 1
   with the seed flag. 0 = write; -1 = no write (no base and no seed, or no generation left). */
inline int BoxCopyGen(int baseHave, unsigned int base, int seed, unsigned int* gen, unsigned int* flags)
{
    if (seed != 0) { *gen = 1u; *flags = kBrFlagSeed; return 0; }
    if (baseHave == 0 || base == 0xFFFFFFFFu) return -1;
    *gen = base + 1u; *flags = 0u;
    return 0;
}
/* 5: a BOX_REFUSE of a town box's copy write (answered: it named that write), by BoxRefuseNext's answer. Older, the same generation or a
   seed where a record exists (kBwrRaise): the copy's base is stale - another game's newer change wins, a logged loss (kBcrStale). Not the
   writer / owner change (kBwrRetry): another game writes the box - a logged loss, never re-sent each pass (kBcrOtherWriter). No record
   (kBwrSeed): the copy goes again as the box's first record (kBcrSeed). Any other reason: the world server's copy wins (logged). */
const int kBcrNotCopy = 0, kBcrStale = 1, kBcrOtherWriter = 2, kBcrSeed = 3, kBcrServerWins = 4;
inline int BoxCopyRefused(int playerBox, int answered, int next)
{
    if (playerBox != 0 || answered == 0) return kBcrNotCopy;
    if (next == kBwrRaise) return kBcrStale;
    if (next == kBwrRetry) return kBcrOtherWriter;
    if (next == kBwrSeed) return kBcrSeed;
    return kBcrServerWins;
}
/* a record of a town box arrived while its copy is owed (copyOwed: a pre-put-away copy or one owed again). This game's own write at the
   copy's generation (base+1, or 1 for a seed): since the base counts only confirmed versions (F2) that write may be the copy or a live
   write sent before the copy was read - either way only this game moved the box, so the copy's base moves to it and the copy stays owed
   (kBcnOwnBase; the same contents again are harmless). Another game's record above the copy's base: the copy is stale - a logged loss
   (kBcnStale). Anything else: nothing. */
const int kBcnNone = 0, kBcnStale = 1, kBcnOwnBase = 2;
inline int BoxCopyNewerIn(int copyOwed, int baseHave, unsigned int base, int seed, unsigned int recGen, int recWriter, int mySlot)
{
    if (copyOwed == 0) return kBcnNone;
    if (mySlot >= 0 && recWriter == mySlot) return (BoxCopyOwnRaise(baseHave, base, seed, recGen) != 0) ? kBcnOwnBase : kBcnNone;
    if (seed != 0 || baseHave == 0) return kBcnStale;   /* no record was known when it was read: any other game's record is newer */
    return (recGen > base) ? kBcnStale : kBcnNone;
}
/* M2: a copy write's wait inherited across a world teardown (tornN of them) ends at the new world session's start (loadDone: the new
   load reached its first running tick) - a loss when it was never answered. 1 = end them now. */
inline int BoxTornAwaitEnds(long long tornN, int loadDone) { return (tornN > 0 && loadDone != 0) ? 1 : 0; }
/* L4: a box change marked off the main thread is queued for a town box only; a player's box keeps its old road (dropped, counted
   markOffMain) - except a crafting bench's work change (craft 1: the craft step's tenth or finish, or an order list change, made on
   the bench's runner, which runs on the AI worker thread): the work rides only in the box's write, so its mark is kept (T-1587).
   1 = marked from the queue. The queue entry's flags: kBmqFlagFill (an engine fill's change), kBmqFlagCraft (a bench's work change). */
const int kBmqFlagFill = 1, kBmqFlagCraft = 2;
inline int BoxMarkQueueKeep(int playerBox, int craft) { return (playerBox == 0 || craft != 0) ? 1 : 0; }
/* A refusal of this game's write named a stored generation (knownGen) above this game's box: the apply waits for that record (or a
   newer one) to arrive here (keptHave / keptGen: the copy this game keeps). No clock: the box table's arrival of the record ends the
   wait; a link loss or the box's area leaving forgets the named generation. */
const int kBrWaitNo = 0, kBrWaitYes = 1;
inline int BoxStoredWait(int knownHave, unsigned int knownGen, int haveMine, unsigned int mineGen, int keptHave, unsigned int keptGen)
{
    if (knownHave == 0 || knownGen <= (haveMine != 0 ? mineGen : 0u)) return kBrWaitNo;
    return (keptHave != 0 && keptGen >= knownGen) ? kBrWaitNo : kBrWaitYes;
}
/* What the swap's answer makes of this load's apply. swapped: the swap's answer (1 the box reads as the record, 0 it does not, -1 held:
   items cannot be made and nothing was removed); tries: the swaps at this load that did not match before this one. A mismatch is
   tried once more; the second ends the apply: this game's box stands and is written as the next generation above the record (it is the
   writer, and its box is what its player sees). */
const unsigned int kBrApplyTries = 2u;
const int kBarApplied = 0, kBarHeld = 1, kBarAgain = 2, kBarRefused = 3;
inline int BoxApplyAfterSwap(int swapped, unsigned int tries)
{
    if (swapped > 0) return kBarApplied;
    if (swapped < 0) return kBarHeld;
    return (tries + 1u < kBrApplyTries) ? kBarAgain : kBarRefused;
}
/* MAY THE WRITER WRITE THE BOX NOW? A writer never writes before its box's apply of the stored record is decided at this load, and
   never writes - least of all a seed - from a box whose contents it never received or over a stored record a refusal named and it
   never saw. A box whose apply ended with its own copy standing (kBasRefused) is written: it becomes the next generation - unless a
   refusal named a newer stored record, which goes in first.
   applyState: this load's kBas*; haveKept: a stored record of the box reached this game; knownAbove: a refusal named a stored
   generation above this game's box; neverRecv: this game holds the box but never received its contents. */
const int kBwgGo = 0, kBwgWaitApply = 1, kBwgNeverRecv = 2;
inline int BoxWriteGate(int applyState, int haveKept, int knownAbove, int neverRecv)
{
    if (neverRecv != 0) return kBwgNeverRecv;
    if (haveKept == 0 && knownAbove == 0) return kBwgGo;   /* no record stored: nothing to put in first (the first write is a seed) */
    if (applyState == kBasRefused) return (knownAbove == 0) ? kBwgGo : kBwgWaitApply;   /* a newer stored record a refusal named goes in first */
    return (applyState == kBasDone) ? kBwgGo : kBwgWaitApply;
}
/* BoxWriteGate's knownAbove (T-823 fold 3): 1 = a refusal named a stored generation (knownGen) above this game's box (mineGen) that
   has not been tried here yet. A box whose apply ended with its own copy standing (kBasRefused) at the stored record refusedGen has
   tried every record up to refusedGen, so a named generation at or below it is spent: the box is written, as refusedGen + 1 or
   above (BoxWriteGen). Without this the named generation stayed above the box's own and the write waited for ever. */
inline int BoxKnownAbove(int knownHave, unsigned int knownGen, int haveMine, unsigned int mineGen, int applyState, unsigned int refusedGen)
{
    if (knownHave == 0 || knownGen <= (haveMine != 0 ? mineGen : 0u)) return 0;
    return (applyState == kBasRefused && knownGen <= refusedGen) ? 0 : 1;
}
/* 1 = a shop restock in the box's area waits: the stock's stored record is not decided yet at this load (a restock before the apply
   would be undone by it; the engine asks for the restock again on its next pass) */
inline int BoxApplyHoldsRestock(int applyState) { return (applyState == kBasNone || applyState == kBasWait || applyState == kBasHeldFail) ? 1 : 0; }
/* 1 = a refusal answers this game's LATEST write of the box (sentGen is the box's generation): the box is then what it was before
   that write */
inline int BoxRefuseLatest(int haveMine, unsigned int mineGen, unsigned int sentGen) { return (haveMine != 0 && sentGen == mineGen) ? 1 : 0; }
/* THE MOVES ON A BOX WAIT FOR ITS STORED RECORD. From its area's load until the stored record is decided at that load, a box this game
   writes and that is not already that record (or a newer one) answers "not now" to every move site - the answer a box gets while this
   game's hand-back of it waits: a player's move between a character and the box is undone and refused, an engine task's take from it
   is refused (the task finds nothing and tries again later), a move inside the box stands and is laid on the baseline saved for the
   wait, and the apply lays the stored record with those moves on top. No clock: the hold ends when the apply is decided (the record
   applied, the box already that record, or the swap twice refused), or when the area leaves; through a link loss the box holds back
   and the wait goes on once the link and its records are back.
   haveKept: a stored record of the box is here; areaLoaded: its area is loaded here; applyState: this load's kBas*; needed:
   BoxApplyNeeded. A box another game writes (kBasNotWriter) is not held here: its copy follows that writer's, and when this game
   becomes its writer again a fresh apply decides it (T-823 fold 3). */
const int kBahNo = 0, kBahHold = 1;
inline int BoxApplyHold(int haveKept, int areaLoaded, int applyState, int needed)
{
    if (haveKept == 0 || areaLoaded == 0 || needed == 0) return kBahNo;
    return (applyState == kBasNone || applyState == kBasWait || applyState == kBasNoBox || applyState == kBasHeldFail) ? kBahHold : kBahNo;
}
/* 1 = the moves on a box in a loaded area with no stored record here wait too: the world server's records for this world have not all
   been applied here (feedDone 0: the feed's last page not applied yet, or no link at all - a game with no world server holds back as
   a game with friends does), and one of them may be this box's. Once they have all been applied with none for the box, the hold ends
   and the box's first write (when it has changed) is a seed. */
inline int BoxApplyHoldUnknown(int feedDone) { return (feedDone == 0) ? 1 : 0; }
/* 1 = a change to a box in a loaded area was made while this game could not know the box's stored record (none here and no link).
   Counted only: the stored record still wins at the apply - a change that was not held as a move is not laid on top of it */
inline int BoxChangeUnknown(int haveKept, int linked) { return (haveKept == 0 && linked == 0) ? 1 : 0; }
/* 1 = a box whose apply ended with its own copy standing (kBasRefused, at the stored record refusedGen) must take a newer stored record
   that arrived since (keptGen above refusedGen) before it is written: the write would otherwise replace that newer record */
inline int BoxRefusedStale(int applyState, int haveKept, unsigned int keptGen, unsigned int refusedGen)
{
    return (applyState == kBasRefused && haveKept != 0 && keptGen > refusedGen) ? 1 : 0;
}
/* A write refused as not the writer's, or as an owner change, waits until this game reads the box differently from that write: 1 = try
   it again now. sentOwner: the owner slot the refused write named (-1 none); nowMine: this game's writer decision now (1 this game,
   0 another game - the write path then drops the mark, -1 the box is not here - the write path drops it, 2 the writer cannot be told
   yet - no answer, nothing changed); nowOwner: the owner slot read now. */
inline int BoxRetryChanged(int sentOwner, int nowMine, int nowOwner)
{
    if (nowMine == 2) return 0;
    if (nowMine != 1) return 1;
    return (nowOwner != sentOwner) ? 1 : 0;
}
/* T-823 fold 3: 1 = a write refused as not the writer's (or as an owner change) is tried again now: this game reads the box
   differently from that write (BoxRetryChanged), or a new area map arrived since the refusal (newMap) - the world server judges
   the writer from the area maps, and its view may lag this game's, so each new map tries the write once more. */
inline int BoxRetryDue(int sentOwner, int nowMine, int nowOwner, int newMap)
{
    if (newMap != 0) return 1;
    return BoxRetryChanged(sentOwner, nowMine, nowOwner);
}

/* ---- a player's box, live on every game ----
   A player's box takes its contents from its world-server record on every game that has its area loaded, at every load and whenever
   a newer record arrives - not only on its writer. Its contents never travel as item moves: the writer writes the whole box, every
   other game swaps the record in. A game that is not the writer shows its own take or put at once and asks the writer (undone on a
   refusal); the record is not swapped in while that ask is open, nor - after it closed - until a record of a generation above every
   record kept while the ask was open arrives (at most kBlvAfterRequestCapMs), so the shown change is not taken back by a record
   written before the ask was served. */
const int kBlvApply = 0, kBlvNotNeeded = 1, kBlvHoldRequest = 2, kBlvHoldPending = 3, kBlvHoldCursor = 4, kBlvHoldAfterRequest = 5,
          kBlvHoldMaker = 6, kBlvMax = 6;
const unsigned int kBlvAfterRequestCapMs = 10000u;  /* after an ask on the box closed: the longest a record not above the ask's waits */
/* 1 = the kept record waits after an ask on the box closed: an ask closed (closed), the kept record (keptGen) is not above the
   newest generation kept or in the box while the ask was open (openGen), and less than kBlvAfterRequestCapMs passed since (sinceMs) */
inline int BoxLiveAfterRequest(int closed, unsigned int keptGen, unsigned int openGen, unsigned int sinceMs)
{
    return (closed != 0 && keptGen <= openGen && sinceMs < kBlvAfterRequestCapMs) ? 1 : 0;
}
/* Is the box a player's box? A kept record decides, under either id (haveH / playerH / atH: the height id's record, kept, a player
   record, kept at; haveN / playerN / atN: the id without the height) - the later kept of two; the box's own owner read (localPlayer)
   only when neither is kept. So every game reads the box as the records say, and the writer and the others agree. */
inline int BoxPlayerDecide(int haveH, int playerH, unsigned int atH, int haveN, int playerN, unsigned int atN, int localPlayer)
{
    if (haveH != 0 && haveN != 0) return ((int)(atN - atH) > 0) ? (playerN != 0 ? 1 : 0) : (playerH != 0 ? 1 : 0);
    if (haveH != 0) return playerH != 0 ? 1 : 0;
    if (haveN != 0) return playerN != 0 ? 1 : 0;
    return localPlayer != 0 ? 1 : 0;
}
/* The live apply's choice on a game that does not write the box. haveMine / mineGen: the record generation this game's box is;
   keptGen: the newest record kept here; requestOpen: this game's own take or put on the box waits for the writer's answer;
   pendingMove: a change in the box not handled yet (the drain's ring, a split, a held remove); cursorBusy: an item is on the cursor
   while the box's window is open; afterRequest: BoxLiveAfterRequest; makerHold: items cannot be made yet. Only a generation above
   this game's box is applied. */
inline int BoxLiveChoice(int haveMine, unsigned int mineGen, unsigned int keptGen, int requestOpen, int pendingMove, int cursorBusy,
                         int afterRequest, int makerHold)
{
    if (BoxApplyNeeded(1, keptGen, haveMine, mineGen) == 0) return kBlvNotNeeded;
    if (requestOpen != 0) return kBlvHoldRequest;
    if (pendingMove != 0) return kBlvHoldPending;
    if (cursorBusy != 0) return kBlvHoldCursor;
    if (afterRequest != 0) return kBlvHoldAfterRequest;
    if (makerHold != 0) return kBlvHoldMaker;
    return kBlvApply;
}
inline const char* BoxLiveWhy(int c)
{
    return c == kBlvApply ? "apply" : c == kBlvNotNeeded ? "not-needed" : c == kBlvHoldRequest ? "request-open" : c == kBlvHoldPending ? "move-pending"
         : c == kBlvHoldCursor ? "cursor-over-window" : c == kBlvHoldAfterRequest ? "after-request" : c == kBlvHoldMaker ? "no-item-maker" : "?";
}
/* 1 = the writer of a player's box decides its stored record again: a record above its box arrived and this game has no change of
   its own waiting to be written - that write goes first, above the stored record */
inline int BoxWriterLiveDue(int haveMine, unsigned int mineGen, unsigned int keptGen, int marked)
{
    return (marked == 0 && BoxApplyNeeded(1, keptGen, haveMine, mineGen) != 0) ? 1 : 0;
}
/* A player's box marked (BoxRecMark): is the change made as the box's writer (its contents are then read at the mark, for the write
   made from that read once the box is gone)? writerNow: this game's writer reading now (1 this game, 0 another game, 2 cannot be told
   yet, -1 the box is not found); roleMine: the last reading (1 this game). Cannot be told: the last reading stands. A FRESH mark (no write owed before it) takes this change's answer whole; a mark over an owed change adds to it - a
   change as the writer sets markWriter, a change after the role moved sets markLater, and neither clears the other. 1 = as the writer. */
inline int BoxMarkRole(int writerNow, int roleMine, int fresh, int* markWriter, int* markLater)
{
    const int asWriter = (writerNow == 1 || (writerNow == 2 && roleMine == 1)) ? 1 : 0;
    if (fresh != 0) { *markWriter = asWriter; *markLater = (asWriter != 0) ? 0 : 1; }
    else if (asWriter != 0) *markWriter = 1;
    else *markLater = 1;
    return asWriter;
}
/* this game's own writes of one box waiting for the world server's answer (BOX_TAKEN or BOX_REFUSE), oldest first: at most this many */
const size_t kBrChainMax = 4u;
/* THE BOX RECORD GOES WITH ITS PIECE. At a player-built piece's removal mark the box records at the piece's position are removed: the
   height id (kBgNew) when a record of it is kept here or this game wrote one, the old id without the height (kBgLegacy) when a player
   record is kept under it. Never a box no player owns. */
const int kBgNew = 1, kBgLegacy = 2;
inline int BoxGoneAtDismantle(int haveNew, int sentNew, int haveLegacy)
{
    return ((haveNew != 0 || sentNew != 0) ? kBgNew : 0) | (haveLegacy != 0 ? kBgLegacy : 0);
}

/* a piece of a deleted town building: 1 = the record of its goods goes, 0 = it stays (a trader's counter). listSays: this game's shop list
   names the piece a counter; keptKind, wroteKind: the label on the record kept here and on this game's last write of it (-1 = none).
   The list fills some seconds after a load, so a label that says counter counts as well; with no label at all nothing says it is a chest */
inline int BoxTownGoneGoes(int listSays, int keptKind, int wroteKind)
{
    if (listSays != 0 || keptKind == kBrKindShop || wroteKind == kBrKindShop) return 0;
    return (keptKind >= 0 || wroteKind >= 0) ? 1 : 0;
}

/* ---- THE WRITER'S JOURNAL OF A PLAYER'S BOX ----
   While this game writes a player's box it keeps the newest record of the box known stored that its contents were built on (the BASE:
   the record put into the box, or this game's own write once BOX_TAKEN or BOX_ASKED says it is stored). Every change to the box -
   whatever made it: a character's move, a split, a merge, part of a stack, an NPC's job, a pack's contents, an item made or used up,
   another game's ask this game served - is the difference between the box's contents and that base. When this game stops writing the
   box, once no write of it waits for its answer, that difference (BoxJrnDiffAll against the box as this game last had it) becomes asks
   of the new writer over the item request road: units the box lost are a TAKE of that cell's item, units it gained a GIVE - a pack moved
   in or out whole with its contents as they are, and a change of the contents of a pack that stays in the box as asks addressed inside
   that pack. The move already happened here, so the answer only keeps or undoes it (BoxJrnEnding), on this game's characters that took
   part (its hints). */
const int kBjTake = 0, kBjPut = 1;
/* T-1346: ONE CHARACTER A PUT'S UNITS CAME FROM (BoxJrnOriginSplit): its uid this session (0 after a load until mapped), its save-stable
   id (hovrec::CharWhere), the section it held the item in, and the units */
struct BoxJrnFrom { std::string where, section; unsigned int uid; int units; BoxJrnFrom() : uid(0), units(0) {} };
struct BoxJrnDelta
{
    int dir;                    /* kBjTake: units the box lost; kBjPut: units it gained */
    cooppar::ParityItem row;    /* the item: a take - the base's row (its cell is where the new writer's box holds it); a put - the row now */
    int quantity;               /* the units */
    int inPack;                 /* 1 = the item is inside a pack that stays in the box: row's section / x / y are the cell in the pack */
    std::string packSection;    /* that pack's cell in the box (as the base holds it) and its record */
    int packX, packY;
    std::string packSid;
    unsigned long long askId;   /* the id an ask of this part carries (reserved at a save or at the hand-over; 0 none yet) */
    std::vector<BoxJrnFrom> from;   /* T-1346, a put only: the characters of this game its units came from, newest first (BoxJrnOriginSplit) -
                                       a refused put is made again only on them, never on another */
    BoxJrnDelta() : dir(0), quantity(0), inPack(0), packX(0), packY(0), askId(0ULL) {}
};
/* an item's identity: everything but its cell and quantity (its record, numbers, marks, uniform, crafter); withBag 1 also a pack's
   contents. The box's change compares items without their contents: a pack's contents are compared on their own (BoxJrnDiffAll) */
inline int BoxJrnKey(const cooppar::ParityItem& it, int withBag, std::string* out)
{
    cooppar::ParityBox m;
    m.status = cooppar::kParityStatusContents; m.key = "j"; m.items.push_back(it);
    m.items[0].section = "s"; m.items[0].x = 0; m.items[0].y = 0; m.items[0].quantity = 1;
    if (withBag == 0) m.items[0].bag.clear();
    /* F2499: a mark by its owner's slot, not its spelling - the stored record carries "@slot:<n>:<name>", this game's own reading
       "@slot:<n>". One owner must give one identity, or an unchanged marked item reads as a take plus a put (in a pack: a change) */
    m.items[0].owner = coopmark::OwnerKeyForm(m.items[0].owner);
    for (size_t r = 0; r < m.items[0].bag.size(); ++r) m.items[0].bag[r].owner = coopmark::OwnerKeyForm(m.items[0].bag[r].owner);
    m.digest = 0;
    std::vector<char> b;
    if (!cooppar::EncodeParityBox(&b, m) || b.empty()) return 0;
    out->assign(&b[0], b.size());
    return 1;
}
inline int BoxJrnIdentity(const cooppar::ParityItem& it, std::string* out) { return BoxJrnKey(it, 0, out); }
inline std::string BoxJrnCell(const cooppar::ParityItem& it)
{
    char n[48];
    std::sprintf(n, "\x01%d,%d", it.x, it.y);
    return it.section + n;
}
/* The box's change: base (the newest stored record it was built on) to now. Per identity, the units it lost are takes from the base's
   cells (first those cells that lost units, then any), the units it gained are puts at today's cells (first those that gained); an item
   only moved inside the box is no change. Takes first, then puts (a put may land where a take emptied). 1 = *out holds it; 0 = an item
   cannot be encoded (*out emptied). */
inline int BoxJrnDiff(const std::vector<cooppar::ParityItem>& base, const std::vector<cooppar::ParityItem>& now, std::vector<BoxJrnDelta>* out)
{
    if (out == 0) return 0;
    out->clear();
    std::vector<std::string> ib(base.size()), in(now.size());
    std::map<std::string, long long> sb, sn;
    std::map<std::string, std::map<std::string, long long> > cb, cn;   /* identity -> cell -> units */
    std::vector<std::string> order;                                   /* identities in the order first seen */
    std::set<std::string> seen;
    for (size_t i = 0; i < base.size(); ++i)
    {
        if (BoxJrnIdentity(base[i], &ib[i]) == 0) return 0;
        sb[ib[i]] += base[i].quantity; cb[ib[i]][BoxJrnCell(base[i])] += base[i].quantity;
        if (seen.insert(ib[i]).second) order.push_back(ib[i]);
    }
    for (size_t i = 0; i < now.size(); ++i)
    {
        if (BoxJrnIdentity(now[i], &in[i]) == 0) { out->clear(); return 0; }
        sn[in[i]] += now[i].quantity; cn[in[i]][BoxJrnCell(now[i])] += now[i].quantity;
        if (seen.insert(in[i]).second) order.push_back(in[i]);
    }
    std::vector<BoxJrnDelta> puts;
    for (size_t o = 0; o < order.size(); ++o)
    {
        const std::string& id = order[o];
        const long long b = sb[id], n = sn[id];
        if (n < b)
        {
            long long need = b - n;
            std::vector<long long> took(base.size(), 0);
            for (int pass = 0; pass < 2 && need > 0; ++pass)
                for (size_t i = 0; i < base.size() && need > 0; ++i)
                {
                    if (ib[i] != id) continue;
                    long long can = (long long)base[i].quantity - took[i];
                    if (pass == 0) { const long long left = cn[id][BoxJrnCell(base[i])]; can = (long long)base[i].quantity - left - took[i]; }
                    if (can <= 0) continue;
                    const long long t = can < need ? can : need;
                    took[i] += t; need -= t;
                }
            for (size_t i = 0; i < base.size(); ++i)
                if (took[i] > 0) { BoxJrnDelta d; d.dir = kBjTake; d.row = base[i]; d.quantity = (int)took[i]; out->push_back(d); }
        }
        else if (n > b)
        {
            long long need = n - b;
            std::vector<long long> got(now.size(), 0);
            for (int pass = 0; pass < 2 && need > 0; ++pass)
                for (size_t i = 0; i < now.size() && need > 0; ++i)
                {
                    if (in[i] != id) continue;
                    long long can = (long long)now[i].quantity - got[i];
                    if (pass == 0) { const long long had = cb[id][BoxJrnCell(now[i])]; can = (long long)now[i].quantity - had - got[i]; }
                    if (can <= 0) continue;
                    const long long t = can < need ? can : need;
                    got[i] += t; need -= t;
                }
            for (size_t i = 0; i < now.size(); ++i)
                if (got[i] > 0) { BoxJrnDelta d; d.dir = kBjPut; d.row = now[i]; d.quantity = (int)got[i]; puts.push_back(d); }
        }
    }
    out->insert(out->end(), puts.begin(), puts.end());
    return 1;
}
/* a row of a pack as an item of its own (its cell inside the pack) */
inline cooppar::ParityItem BoxJrnRowItem(const coopbag::BagRow& r)
{
    cooppar::ParityItem p;
    p.section = r.section; p.x = (int)r.x; p.y = (int)r.y; p.quantity = (int)r.qty;
    p.baseSid = r.baseSid; p.companySid = r.companySid; p.materialSid = r.materialSid; p.colorSid = r.colorSid;
    p.quality = r.quality; p.charges = r.charges; p.functionKind = r.functionKind; p.level = r.level; p.unique = (int)r.unique;
    p.owner = r.owner; p.gear = r.gear;
    return p;
}
/* THE BOX'S WHOLE CHANGE. A pack in both base and now with the very same contents (anywhere in the box) is no change and leaves both
   lists first, so packs of one kind only moved or swapped ask nothing and a pack taken or put whole is the one whose contents went or
   came. Then BoxJrnDiff of the items left (a pack moved in or out whole, with its contents as they are), then, for each pack left in
   both (paired by identity without contents: the same cell first, then in order; a pack taken or put whole is not paired), the change
   of its contents as asks inside it (inPack, at the base pack's cell). Takes first, then puts. A pack whose contents hold a pack and
   changed cannot be addressed one level down: counted in *nested and left out. 1 = *out holds it; 0 = an item cannot be encoded. */
inline int BoxJrnDiffAll(const std::vector<cooppar::ParityItem>& base0, const std::vector<cooppar::ParityItem>& now0, std::vector<BoxJrnDelta>* out, int* nested)
{
    if (nested != 0) *nested = 0;
    if (out == 0) return 0;
    std::vector<cooppar::ParityItem> base, now;
    {   /* the packs with the very same contents on both sides leave (the same cell first, then any) */
        std::vector<std::string> kb(base0.size()), kn(now0.size());
        for (size_t i = 0; i < base0.size(); ++i) if (BoxJrnKey(base0[i], 1, &kb[i]) == 0) { out->clear(); return 0; }
        for (size_t j = 0; j < now0.size(); ++j) if (BoxJrnKey(now0[j], 1, &kn[j]) == 0) { out->clear(); return 0; }
        std::vector<int> gb(base0.size(), 0), gn(now0.size(), 0);
        for (int pass = 0; pass < 2; ++pass)
            for (size_t i = 0; i < base0.size(); ++i)
            {
                if (gb[i] != 0 || base0[i].bag.empty() || base0[i].quantity != 1) continue;
                for (size_t j = 0; j < now0.size(); ++j)
                {
                    if (gn[j] != 0 || now0[j].quantity != 1 || kn[j] != kb[i]) continue;
                    if (pass == 0 && (base0[i].section != now0[j].section || base0[i].x != now0[j].x || base0[i].y != now0[j].y)) continue;
                    gb[i] = 1; gn[j] = 1;
                    break;
                }
            }
        for (size_t i = 0; i < base0.size(); ++i) if (gb[i] == 0) base.push_back(base0[i]);
        for (size_t j = 0; j < now0.size(); ++j) if (gn[j] == 0) now.push_back(now0[j]);
    }
    std::vector<BoxJrnDelta> top;
    if (BoxJrnDiff(base, now, &top) == 0) { out->clear(); return 0; }
    std::vector<std::string> ib(base.size()), in(now.size());
    for (size_t i = 0; i < base.size(); ++i) if (BoxJrnIdentity(base[i], &ib[i]) == 0) { out->clear(); return 0; }
    for (size_t i = 0; i < now.size(); ++i) if (BoxJrnIdentity(now[i], &in[i]) == 0) { out->clear(); return 0; }
    std::vector<int> bOut(base.size(), 0), nOut(now.size(), 0);   /* taken / put whole: not paired */
    for (size_t t = 0; t < top.size(); ++t)
    {
        const cooppar::ParityItem& r = top[t].row;
        if (r.quantity != top[t].quantity) continue;   /* part of a stack: the row stays */
        const std::vector<cooppar::ParityItem>& v = (top[t].dir == kBjTake) ? base : now;
        std::vector<int>& o = (top[t].dir == kBjTake) ? bOut : nOut;
        for (size_t i = 0; i < v.size(); ++i)
            if (o[i] == 0 && v[i].section == r.section && v[i].x == r.x && v[i].y == r.y && v[i].quantity == r.quantity && v[i].baseSid == r.baseSid) { o[i] = 1; break; }
    }
    std::vector<BoxJrnDelta> takes, puts;
    for (size_t t = 0; t < top.size(); ++t) (top[t].dir == kBjTake ? takes : puts).push_back(top[t]);
    std::vector<int> used(now.size(), 0);
    std::vector<std::string> fb(base.size()), fn(now.size());   /* each item with its contents */
    for (size_t i = 0; i < base.size(); ++i) if (BoxJrnKey(base[i], 1, &fb[i]) == 0) { out->clear(); return 0; }
    for (size_t j = 0; j < now.size(); ++j) if (BoxJrnKey(now[j], 1, &fn[j]) == 0) { out->clear(); return 0; }
    /* pass 0 the same contents at the same cell, 1 the same contents anywhere (packs only moved or swapped: no change), 2 the same cell,
       3 in order */
    for (int pass = 0; pass < 4; ++pass)
        for (size_t i = 0; i < base.size(); ++i)
        {
            if (bOut[i] != 0) continue;
            for (size_t j = 0; j < now.size(); ++j)
            {
                if (used[j] != 0 || nOut[j] != 0 || in[j] != ib[i]) continue;
                if (base[i].bag.empty() && now[j].bag.empty()) continue;
                const int sameCell = (base[i].section == now[j].section && base[i].x == now[j].x && base[i].y == now[j].y) ? 1 : 0;
                if (pass <= 1 && fb[i] != fn[j]) continue;
                if ((pass == 0 || pass == 2) && sameCell == 0) continue;
                used[j] = 1; bOut[i] = 2;
                if (fb[i] == fn[j]) break;
                int deep = 0;
                for (size_t r = 0; r < base[i].bag.size(); ++r) if (base[i].bag[r].parent != 0) deep = 1;
                for (size_t r = 0; r < now[j].bag.size(); ++r) if (now[j].bag[r].parent != 0) deep = 1;
                if (deep != 0) { if (nested != 0) ++*nested; break; }
                std::vector<cooppar::ParityItem> rb, rn;
                for (size_t r = 0; r < base[i].bag.size(); ++r) rb.push_back(BoxJrnRowItem(base[i].bag[r]));
                for (size_t r = 0; r < now[j].bag.size(); ++r) rn.push_back(BoxJrnRowItem(now[j].bag[r]));
                std::vector<BoxJrnDelta> dd;
                if (BoxJrnDiff(rb, rn, &dd) == 0) { out->clear(); return 0; }
                for (size_t k = 0; k < dd.size(); ++k)
                {
                    dd[k].inPack = 1; dd[k].packSection = base[i].section; dd[k].packX = base[i].x; dd[k].packY = base[i].y; dd[k].packSid = base[i].baseSid;
                    (dd[k].dir == kBjTake ? takes : puts).push_back(dd[k]);
                }
                break;
            }
        }
    out->clear();
    out->insert(out->end(), takes.begin(), takes.end());
    out->insert(out->end(), puts.begin(), puts.end());
    return 1;
}
/* 1 = the box's change becomes asks of its writer now. waiting: a write of the box waits for its answer (BOX_TAKEN / BOX_REFUSE, or
   BOX_ASKED after a link loss) - its answer moves the base first; writerNow: this game's writer reading of the box now (1 this game,
   0 another game, 2 cannot be told yet, -1 the box is not loaded here); lastMine: the last reading (1 this game); writeOwed: a write of
   the box this game may still send as its writer (a mark with the box's contents read at it). Another game writes the box: asked. Not
   loaded here: asked unless this game was its writer at the last reading and still owes that write. This game, or not told yet: none. */
inline int BoxJrnAskDue(int waiting, int writerNow, int lastMine, int writeOwed)
{
    if (waiting != 0) return 0;
    if (writerNow == 0) return 1;
    if (writerNow != -1) return 0;
    return (lastMine != 1 || writeOwed == 0) ? 1 : 0;
}
/* 1 = a game that has just taken the writer role (roleWas: its reading before, 0 another game) puts the newest stored record into its
   box before its first write: one is kept above what its box is - an old writer's write it never laid */
inline int BoxRoleTakeApply(int roleWas, int haveKept, unsigned int keptGen, int haveMine, unsigned int mineGen)
{
    return (roleWas == 0 && haveKept != 0 && BoxApplyNeeded(1, keptGen, haveMine, mineGen) != 0) ? 1 : 0;
}
/* THE AREA'S BOXES WRITTEN AT ONCE before the area leaves this game's hands (items.cpp BoxRecFlushArea: the area's WRITE round before
   its file, and the engine's save of the area at its unload). A box is written when a change of it is owed here (marked), it is not a
   player's (a player's box has its own journal and snapshot roads), and it lies in that area. A move of it not yet published, or held
   in escrow (pending), never holds it back: the box is written as it stands, and the move's own row ends its item (the taker's copy,
   the ground at the box, or kept), never this box. While a fill runs no box is read (a box mid-fill is never read). */
const int kBfFlush = 0, kBfNotMarked = 1, kBfPlayer = 2, kBfOtherArea = 3, kBfFill = 4;
inline int BoxFlushPick(int marked, int playerBox, int inArea, int pending, int fillsActive)
{
    (void)pending;   /* written as it stands */
    if (marked == 0) return kBfNotMarked;
    if (playerBox != 0) return kBfPlayer;
    if (inArea == 0) return kBfOtherArea;
    if (fillsActive != 0) return kBfFill;
    return kBfFlush;
}
/* Such a write's answer. The world server lands one game's writes in the order they came and answers a box write (BOX_TAKEN, or
   BOX_REFUSE) as it lands; the area record is sent after the boxes, and its landing is what ends a hand-over - so a hand-over never
   ends before the boxes written for it are answered. kBoxFlushAckMs = the world server's hand-over limit (areaclaim.h
   kChargeHandOverMs): a box with no answer by then is logged as timed out. */
const unsigned int kBoxFlushAckMs = 8000u;
/* T-1533 review fold (M2): a box write's wait for its answer. The world server answers every box write it judges (BOX_TAKEN once on
   disk, BOX_REFUSE) except two, with the link up: a stored file held by another program (the write is dropped - store_main.cpp's box
   branch, 'if (storedLocked) return;') and a failed disk write (WriterApplyOne's 'could not write'). Those are bounded by the hand-over
   limit (kBoxFlushAckMs) as a safety limit: 1 = the wait is over (a copy's: a logged loss). */
inline int BoxAwaitOverdue(int await, unsigned int waitedMs) { return (await != 0 && waitedMs >= kBoxFlushAckMs) ? 1 : 0; }
const int kBfaWait = 0, kBfaTaken = 1, kBfaRefused = 2, kBfaTimedOut = 3;
inline int BoxFlushAnswer(int taken, int refused, unsigned int waitedMs)
{
    if (taken != 0) return kBfaTaken;
    if (refused != 0) return kBfaRefused;
    return (waitedMs >= kBoxFlushAckMs) ? kBfaTimedOut : kBfaWait;
}
/* THE NEW WRITER'S WAIT FOR A CHANGE IT SAW. seenHave / seenKeptGen: this game saw a box no player owns change while another game
   wrote it, and kept the stored generation seenKeptGen at that change. As the box's writer, about to put the kept record into the box
   (keptHave / keptGen), a record not above seenKeptGen lacks that change: laid, it would put an older box over the live one. It waits
   (BoxStoredWait, for generation seenKeptGen + 1: the old writer's write of the change, sent before its area record at a hand-over, so
   stored before the role moved, and on its way here) up to kBoxRoleSeenWaitMs (waitedMs: since the wait began); then the kept record is
   laid as before, and counted (kBrsLayOlder). */
const unsigned int kBoxRoleSeenWaitMs = 10000u;   /* the old writer's write lands within the hand-over limit (kBoxFlushAckMs) */
const int kBrsLay = 0, kBrsWait = 1, kBrsLayOlder = 2;
inline int BoxRoleSeenWait(int seenHave, unsigned int seenKeptGen, int keptHave, unsigned int keptGen, unsigned int waitedMs)
{
    if (seenHave == 0) return kBrsLay;
    if (BoxStoredWait(1, seenKeptGen + 1u, 0, 0u, keptHave, keptGen) == kBrWaitNo) return kBrsLay;
    return (waitedMs >= kBoxRoleSeenWaitMs) ? kBrsLayOlder : kBrsWait;
}
/* T-1533 (F2349): WHETHER THE APPLY'S DECISION ENDS A CHANGE SEEN HERE (seenHave / seenKeptGen / roleWaitAt). applyNeeded:
   BoxApplyNeeded's answer; rs: BoxRoleSeenWait's (read only when applyNeeded is 1). Not needed: this game's box is that stored record
   or newer and nothing is laid over it - the seen change is in the live box here (applied to this game's copy, or made here), so the
   wait that guards a lay has nothing left to guard. Laid, or laid older: decided. Only a lay still waiting keeps it. Every reader of
   seenHave (the lay, the RETURN holder's readiness HovRetBoxReady) then reads the apply's own decision: a box decided here never
   waits for a write the apply did not wait for - a wait whose clock nothing started would never end. 1 = clear the three */
inline int BoxSeenSettled(int applyNeeded, int rs)
{
    if (applyNeeded == 0) return 1;
    return (rs == kBrsWait) ? 0 : 1;
}
/* WHETHER AN AREA'S BOXES ARE WRITTEN AT ONCE NOW. saveRoad: the engine's save of the area (not a WRITE round); holdsPutBack: a game
   save has every held item back in its box until it returns (items.cpp g_hdInSave). Read then, a box would be written with an item
   that is out on a hold - its marks stay for the 1 s scan, after the items are lifted out again. An unload's save ends the holds
   before it (HdZoneWrite), so it writes; a WRITE round writes before it puts the holds back. */
const int kBfrRun = 0, kBfrGameSave = 1;
inline int BoxFlushRunPick(int saveRoad, int holdsPutBack)
{
    return (saveRoad != 0 && holdsPutBack != 0) ? kBfrGameSave : kBfrRun;
}
/* WHETHER A CHANGE OF A BOX ANOTHER GAME WRITES IS A CHANGE SEEN HERE (BoxRoleSeenWait). playerBox: a player's box (its journal and
   snapshot roads carry it); notFill: the change is not only an engine fill's (every game fills its own copy, so a fill is no change
   the old writer owes) - a player's move here, a request, or another game's published move applied here. */
inline int BoxSeenNote(int playerBox, int notFill)
{
    return (playerBox == 0 && notFill != 0) ? 1 : 0;
}
/* the stored generation a seen change is waited past: the newest one kept at any change seen (a record above it carries them all) */
inline unsigned int BoxSeenGen(int seenHave, unsigned int seenKeptGen, unsigned int keptNow)
{
    return (seenHave == 0 || keptNow > seenKeptGen) ? keptNow : seenKeptGen;
}
/* the asks one box's change may make (a box holds at most kBrMaxRows items, so its change at most twice that) */
const size_t kBjAskCap = 2u * kBrMaxRows;
/* THE ENDING OF A JOURNALLED ASK. answer: kBjaAccept the writer's yes, kBjaRefuse its no, kBjaTimeout no answer in the request's time,
   kBjaLateYes / kBjaLateNo an answer after that time, kBjaUnsent the ask could not be sent. The move already happened here, so:
   TAKE  yes: kept, and the writer is told to let its removed item go (PLACED ok); no / unsent: the units are removed from this game's
         characters that took part; timeout: removed, and the writer is told PLACED no (a writer that served it puts its removed item
         back at once; one that never did ignores it); a late yes: PLACED no again.
   PUT   yes: kept (the item is in the writer's box), and the writer is told 'give done' (no REVOKE can follow), so it ends its give
         row and stores the box now, not after the row's 20 s - this game lays the stored record again before that, and the item would
         go from sight; no / unsent: the item is made again on the character (first free cell); timeout:
         made again, and the writer is told to drop any copy it built (REVOKE); a late yes: that REVOKE again (its row exists now).
   A late no changes nothing. */
const int kBjaAccept = 0, kBjaRefuse = 1, kBjaTimeout = 2, kBjaLateYes = 3, kBjaLateNo = 4, kBjaUnsent = 5;
const int kBjDoNothing = 0, kBjDoRemoveChar = 1, kBjDoRemake = 2, kBjDoPlacedOk = 4, kBjDoPlacedNo = 8, kBjDoRevoke = 16, kBjDoGiveDone = 32;
inline int BoxJrnEnding(int dir, int answer)
{
    if (dir == kBjTake)
    {
        if (answer == kBjaAccept) return kBjDoPlacedOk;
        if (answer == kBjaRefuse || answer == kBjaUnsent) return kBjDoRemoveChar;
        if (answer == kBjaTimeout) return kBjDoRemoveChar | kBjDoPlacedNo;
        if (answer == kBjaLateYes) return kBjDoPlacedNo;
        return kBjDoNothing;
    }
    if (dir != kBjPut) return kBjDoNothing;
    if (answer == kBjaAccept) return kBjDoGiveDone;
    if (answer == kBjaRefuse || answer == kBjaUnsent) return kBjDoRemake;
    if (answer == kBjaTimeout) return kBjDoRemake | kBjDoRevoke;
    if (answer == kBjaLateYes) return kBjDoRevoke;
    return kBjDoNothing;
}
/* THE JOURNAL'S STATE OF ONE BOX (the game keeps one per player's box; the offline tests drive it the same way).
   open: the base is known. waiting: this game's writes of the box sent and not answered yet, oldest first (at most kBrChainMax).
   lost: the link carried a waiting write and went down - BOX_ASKED answers it after the next WELCOME. askTop: the newest waiting write
   when that BOX_ASK went (BOX_ASKED answers only writes up to it). done: writes no longer waiting whose BOX_TAKEN or feed echo may still
   come (one BOX_ASKED said was not stored, one dropped at the cap) - kept so such a late answer still moves the base. */
struct BoxJrnWrite
{
    unsigned int gen;
    std::vector<cooppar::ParityItem> items;
    unsigned int at;          /* when it was sent (a tick count) */
    unsigned long long chg;   /* the change id it carries in the record's ledger (0 none) */
    BoxJrnWrite() : gen(0), at(0), chg(0ULL) {}
};
struct BoxJrnState
{
    int open;
    unsigned int baseGen;
    std::vector<cooppar::ParityItem> base;
    std::vector<BoxJrnWrite> waiting;
    int lost;
    unsigned int askTop;
    std::vector<BoxJrnWrite> done;
    BoxJrnState() : open(0), baseGen(0), lost(0), askTop(0) {}
};
/* a write no longer waiting is kept in done (at most kBrChainMax, the oldest goes) */
inline void BoxJrnDoneKeep(BoxJrnState* s, const BoxJrnWrite& w)
{
    if (s->done.size() >= kBrChainMax) s->done.erase(s->done.begin());
    s->done.push_back(w);
}
/* the box is the stored record of generation gen (laid here, or this game's own write stored): the base; the writes up to it are
   answered by it */
inline void BoxJrnOpen(BoxJrnState* s, const std::vector<cooppar::ParityItem>& base, unsigned int gen)
{
    if (s == 0) return;
    s->open = 1; s->base = base; s->baseGen = gen;
    size_t k = 0;
    for (size_t i = 0; i < s->waiting.size(); ++i) if (s->waiting[i].gen > gen) { if (k != i) s->waiting[k] = s->waiting[i]; ++k; }
    s->waiting.resize(k);
    if (s->waiting.empty()) { s->lost = 0; s->askTop = 0; }
    k = 0;
    for (size_t i = 0; i < s->done.size(); ++i) if (s->done[i].gen > gen) { if (k != i) s->done[k] = s->done[i]; ++k; }
    s->done.resize(k);
}
/* this game sent a write of the box. 1 = the oldest waiting write had to go to make room (it is never answered here) */
inline int BoxJrnWrote(BoxJrnState* s, unsigned int gen, const std::vector<cooppar::ParityItem>& items, unsigned int at, unsigned long long chg = 0ULL)
{
    if (s == 0) return 0;
    int dropped = 0;
    if (s->waiting.size() >= kBrChainMax) { BoxJrnDoneKeep(s, s->waiting[0]); s->waiting.erase(s->waiting.begin()); dropped = 1; }
    BoxJrnWrite w;
    w.gen = gen; w.items = items; w.at = at; w.chg = chg;
    s->waiting.push_back(w);
    return dropped;
}
/* BOX_TAKEN (or the feed bringing it back): this game's write of generation gen is stored. Found among the waiting or the done writes
   and above the base (or with no base): it is the base; the writes up to it are answered either way. 1 = found (*atOut: when it was
   sent) */
inline int BoxJrnTaken(BoxJrnState* s, unsigned int gen, unsigned int* atOut)
{
    if (s == 0) return 0;
    const BoxJrnWrite* f = 0;
    for (size_t i = 0; i < s->waiting.size() && f == 0; ++i) if (s->waiting[i].gen == gen) f = &s->waiting[i];
    for (size_t i = 0; i < s->done.size() && f == 0; ++i) if (s->done[i].gen == gen) f = &s->done[i];
    if (f == 0) return 0;
    const BoxJrnWrite w = *f;
    if (atOut != 0) *atOut = w.at;
    if (s->open == 0 || gen > s->baseGen) { BoxJrnOpen(s, w.items, gen); return 1; }
    size_t k = 0;   /* not above the base: the base stays; the writes up to it are answered */
    for (size_t i = 0; i < s->waiting.size(); ++i) if (s->waiting[i].gen > gen) { if (k != i) s->waiting[k] = s->waiting[i]; ++k; }
    s->waiting.resize(k);
    if (s->waiting.empty()) { s->lost = 0; s->askTop = 0; }
    return 1;
}
/* BOX_REFUSE: the write of generation gen is not stored - its change is still the box's change against the base. 1 = it was waiting */
inline int BoxJrnRefusedW(BoxJrnState* s, unsigned int gen)
{
    if (s == 0) return 0;
    for (size_t i = 0; i < s->waiting.size(); ++i)
        if (s->waiting[i].gen == gen) { s->waiting.erase(s->waiting.begin() + (long)i); if (s->waiting.empty()) s->lost = 0; return 1; }
    return 0;
}
/* the link went down: its waiting writes are answered by BOX_ASKED */
inline void BoxJrnLinkLost(BoxJrnState* s)
{
    if (s != 0 && !s->waiting.empty()) s->lost = 1;
}
/* a waiting write with no answer for ms (now - its send; a send stamped after now has waited 0): treated as one the link lost.
   1 = it is lost now */
inline int BoxJrnStale(BoxJrnState* s, unsigned int now, unsigned int ms)
{
    if (s == 0 || s->waiting.empty() || s->lost != 0) return 0;
    if (tickage::TickAge(now, s->waiting[0].at) < ms) return 0;
    s->lost = 1;
    return 1;
}
/* a BOX_ASK about the box goes now: the writes it answers are those waiting when the first unanswered ask went (up to the newest then);
   an ask sent again keeps that cut-off, so a write sent between two asks is never answered by them. The cut-off (0 = none) */
inline unsigned int BoxJrnAskSent(BoxJrnState* s)
{
    if (s == 0) return 0;
    if (s->askTop != 0) return s->askTop;
    unsigned int top = 0;
    for (size_t i = 0; i < s->waiting.size(); ++i) if (s->waiting[i].gen > top) top = s->waiting[i].gen;
    s->askTop = top;
    return top;
}
/* BOX_ASKED: g, this game's newest stored write of the box. Of the writes waiting when the ask went (up to askTop), the newest at or
   below g is stored (the base); the others were not stored (kept in done, so a late echo still counts) - unless pending: the world
   server still had writes of the box queued, so those above g keep waiting for their own echo (the feed, or BOX_TAKEN). A write sent
   after the ask keeps waiting for its own BOX_TAKEN. The stored generation (0 = none of them); *atOut: when it was sent */
inline unsigned int BoxJrnAsked(BoxJrnState* s, unsigned int g, unsigned int* atOut, int pending)
{
    if (s == 0) return 0;
    std::vector<unsigned int> gens;
    for (size_t i = 0; i < s->waiting.size(); ++i) if (s->waiting[i].gen <= s->askTop) gens.push_back(s->waiting[i].gen);
    const unsigned int st = BoxAskedStored(gens, g);
    if (st != 0) BoxJrnTaken(s, st, atOut);
    size_t k = 0;
    for (size_t i = 0; i < s->waiting.size(); ++i)
    {
        if (s->waiting[i].gen <= s->askTop && pending == 0) { BoxJrnDoneKeep(s, s->waiting[i]); continue; }
        if (k != i) s->waiting[k] = s->waiting[i];
        ++k;
    }
    s->waiting.resize(k);
    s->lost = 0; s->askTop = 0;
    return st;
}
/* one undo's units still owed after a pass that removed `removed` of them: never below 0, never more than were owed. The units taken */
inline int BoxJrnOwe(int* owed, int removed)
{
    if (owed == 0 || removed <= 0 || *owed <= 0) return 0;
    const int t = removed < *owed ? removed : *owed;
    *owed -= t;
    return t;
}
/* 1 = a hint (a character's part in a change, at hintAt) stays after a stored write sent at writeAt: it came at or after the write's read
   (the same millisecond stays: the hint may be of a change the write did not read) */
inline int BoxJrnHintStays(unsigned int hintAt, unsigned int writeAt) { return ((int)(hintAt - writeAt) >= 0) ? 1 : 0; }
/* A STORED RECORD LAID INTO THE BOX OVER A CHANGE NOT YET STORED (how: 0 the box already held it, 1 it replaced the box, 2 it was laid
   with this game's held moves on top). pending: the change against the old base is not empty; recordHolds: the record already holds
   the box as this game had it. kRbNone: nothing pending; kRbHandOver: another game writes the box - the change goes to it as asks;
   kRbReapply: this game writes the box - its change is laid again on top of the record as its own writes (BoxJrnMergeOnto), and only
   what conflicts is undone on the character; kRbKeep: the held moves are the change, read again from the box. kRbUndo: the character
   side undone whole - only when the change cannot be laid again (the box not here, no item maker). */
const int kRbNone = 0, kRbHandOver = 1, kRbUndo = 2, kRbKeep = 3, kRbReapply = 4;
/* THE GATES BEFORE A SWAP OF A BOX'S CONTENTS (the stored record's apply and the journal's lay again share them), in this order:
   kSwBlocked (engine writes blocked, the world tearing down), kSwPending (a move of the box not published yet), kSwCursor (an item on
   the cursor while the box's window or shop is open), kSwNoMaker (items cannot be made), kSwLoot (this game's research copies still
   in it). kSwGo = swap now; anything else = wait and try again. */
const int kSwGo = 0, kSwBlocked = 1, kSwPending = 2, kSwCursor = 3, kSwNoMaker = 4, kSwLoot = 5;
inline int BoxSwapGate(int blocked, int pendingMoves, int cursorBusy, int viewOpen, int makerHold, int lootBusy)
{
    if (blocked != 0) return kSwBlocked;
    if (pendingMoves != 0) return kSwPending;
    if (cursorBusy != 0 && viewOpen != 0) return kSwCursor;
    if (makerHold != 0) return kSwNoMaker;
    if (lootBusy != 0) return kSwLoot;
    return kSwGo;
}
/* THE LAY AGAIN OF THIS GAME'S CHANGE (items.cpp BoxJrnReapply): wait, or undo it on the character now. Only a passing state waits: a box
   fill running, or a swap gate holding (kSwBlocked .. kSwLoot). The box not loaded here, its contents unreadable (or the change not
   mergeable onto them), or a swap that did not start (more sections than a swap takes, a cell unreadable) do not pass by waiting - a park
   dropped at teardown would leave the items on the character and in the stored box - so the change is undone on the character at once.
   swapRan: 1 until the swap is tried. kRlLay = lay (or laid), kRlWait = wait and try again, kRlUndo = undo on the character now */
const int kRlUndo = 0, kRlLay = 1, kRlWait = -1;
inline int BoxJrnReapplyStep(int fillRunning, int boxHere, int readable, int gate, int swapRan)
{
    if (fillRunning != 0) return kRlWait;
    if (boxHere == 0 || readable == 0) return kRlUndo;
    if (gate != kSwGo) return kRlWait;
    if (swapRan == 0) return kRlUndo;
    return kRlLay;
}
/* A SAVE ABOUT TO BE WRITTEN over a parked change: 1 = undo it on the character now - no write of it waits and it is to be laid again, so
   only the swap's gates hold it, and the save would hold it on the character while the box's stored record lacks it; 0 = leave it (no
   park, its writes' answers still decide it, or it goes to another writer) */
inline int BoxJrnParkSaveUndo(int parked, int writesWaiting, int act)
{
    return (parked != 0 && writesWaiting == 0 && act == kRbReapply) ? 1 : 0;
}
/* THE STORED RECORD BECOMES THE JOURNAL'S BASE (how: 0 the box already held the record, 1 laid over the box, 2 laid with this game's held
   moves on top). how 0: nothing - the box as it is, this game's change in it, is the stored record, so laying the change again or asking
   another writer for it would make it twice. Otherwise a change not yet stored (pending) that the record does not hold is laid again as
   the writer, or handed to the record's writer as asks */
inline int BoxJrnRebaseDo(int how, int roleMine, int pending, int recordHolds)
{
    if (how == 2) return kRbKeep;
    if (how == 0) return kRbNone;
    if (pending == 0 || recordHolds != 0) return kRbNone;
    return (roleMine == 1) ? kRbReapply : kRbHandOver;
}
/* THE BOXES THIS GAME'S OWN GUARDED WRITES CHANGED (a refused move put back, a rollback, a held take returned: the item hooks ring none
   of them, so nothing marks the box). Each building is noted (at most kBoxGuardMax; past that every box counts as noted) and the box's
   journal reads its latest again from the box as it is (items.cpp BoxJrnGuardReread), so the journal never keeps a move the game undid.
   No allocation: the hooks note into it. */
const int kBoxGuardMax = 32;
struct BoxGuardNotes { void* at[kBoxGuardMax]; int n; int all; BoxGuardNotes() : n(0), all(0) { for (int i = 0; i < kBoxGuardMax; ++i) at[i] = 0; } };
inline void BoxGuardNote(BoxGuardNotes* g, void* p)
{
    if (g == 0 || p == 0 || g->all != 0) return;
    for (int i = 0; i < g->n; ++i) if (g->at[i] == p) return;
    if (g->n >= kBoxGuardMax) { g->all = 1; return; }
    g->at[g->n++] = p;
}
inline int BoxGuardHas(const BoxGuardNotes& g, const void* p)
{
    if (p == 0) return 0;
    if (g.all != 0) return 1;
    for (int i = 0; i < g.n; ++i) if (g.at[i] == p) return 1;
    return 0;
}
inline int BoxGuardAny(const BoxGuardNotes& g) { return (g.n > 0 || g.all != 0) ? 1 : 0; }
/* THE JOURNAL'S LATEST READ AGAIN FROM THE BOX AS IT IS (items.cpp BoxJrnReadAgain): for a box this game holds a change of journalled
   (latestHave) and that is loaded here - whatever changed it since its mark, by any road, is then in it - whichever game writes it now:
   the role can leave before the change does (a record laid over it, a write refused as not the writer's). Never when this game marked it
   as not its writer since its last read as the writer (askMix), whatever role is noted: the box then shows this game's own asks at once,
   which are not the journal's change, and the noted role can lag the mark (BoxJrnTick reads before it notes the role). 1 = read it again */
inline int BoxJrnReadAgainDue(int latestHave, int loaded, int askMix)
{
    return (latestHave != 0 && loaded != 0 && askMix == 0) ? 1 : 0;
}
/* a change of a box a guarded write noted (changed since its last read) is unsure when it is held (held) and was not read again (readOk
   0; a parked change is never read again). 1 = unsure */
inline int BoxJrnUnsureAfterRead(int noted, int held, int readOk)
{
    return (noted != 0 && held != 0 && readOk == 0) ? 1 : 0;
}
/* at a save, before any row: is a box with a held change noted? Notes pending (anyNotes) and the box found noted (has) - or the boxes
   cannot be looked up now (canResolve 0: a fill runs, the world is torn down), when any pending note may be its own. 1 = noted */
inline int BoxJrnSaveNoted(int anyNotes, int canResolve, int has)
{
    return (anyNotes != 0 && (canResolve == 0 || has != 0)) ? 1 : 0;
}
/* a box's note consumed (a parked change takes the box as it was read: a later note is a later write). Past the notes' cap every box
   stays noted */
inline void BoxGuardForget(BoxGuardNotes* g, const void* p)
{
    if (g == 0 || p == 0) return;
    for (int i = 0; i < g->n; ++i)
        if (g->at[i] == p) { g->at[i] = g->at[g->n - 1]; g->at[g->n - 1] = 0; --g->n; return; }
}
/* AN UNSURE CHANGE: a guarded write noted its box after the box was last read and it could not be read again, so a part of the change
   may already be put back. Its takes are dropped - left on the character, not laid or asked again (a take put back and taken from the
   box again would be gone from both) - and its puts kept: made again at worst, a copy too many, never a loss (as coopbrec::BoxOwedAct's
   unsure). The count dropped */
inline int BoxJrnUnsureParts(std::vector<BoxJrnDelta>* d)
{
    if (d == 0) return 0;
    int dropped = 0;
    for (size_t i = 0; i < d->size();)
    {
        if ((*d)[i].dir == kBjTake) { d->erase(d->begin() + (long)i); ++dropped; }
        else ++i;
    }
    return dropped;
}
inline void BoxGuardClear(BoxGuardNotes* g) { if (g != 0) { g->n = 0; g->all = 0; } }
/* THIS GAME'S CHANGE LAID AGAIN ON TOP OF A NEWER RECORD, as the writer lays an ask (onto: the box as it is now, the record laid; d: the
   change against the old base). A take removes its units from the box where they still are (the same cell first, then any item of
   that identity) - units no longer there (another game took them) go to *undo with exactly that quantity. A put adds its item at its
   own cell (*putAt: the index in *merged of the item it was laid as, so a refused place undoes it). A whole pack is matched with its
   contents (the same cell first). Inside a pack likewise, in the pack
   of that record at the pack's cell (else any pack of that record): a put into a cell of the pack already used, or with no such pack,
   goes to *undo. 1 = *merged holds the box to lay; 0 = an item cannot be encoded. */
inline int BoxJrnPackAt(const std::vector<cooppar::ParityItem>& v, const BoxJrnDelta& d)
{
    int any = -1;
    for (size_t i = 0; i < v.size(); ++i)
    {
        if (v[i].baseSid != d.packSid) continue;
        if (v[i].section == d.packSection && v[i].x == d.packX && v[i].y == d.packY) return (int)i;
        if (any < 0) any = (int)i;
    }
    return any;
}
inline int BoxJrnMergeOnto(const std::vector<cooppar::ParityItem>& onto, const std::vector<BoxJrnDelta>& d, std::vector<cooppar::ParityItem>* merged,
                           std::vector<BoxJrnDelta>* undo, std::vector<int>* putAt)
{
    if (merged == 0 || undo == 0 || putAt == 0) return 0;
    *merged = onto; undo->clear(); putAt->assign(d.size(), -1);
    for (size_t k = 0; k < d.size(); ++k)
    {
        std::string id, full;
        if (BoxJrnIdentity(d[k].row, &id) == 0 || BoxJrnKey(d[k].row, 1, &full) == 0) return 0;
        if (d[k].dir == kBjTake)
        {
            int need = d[k].quantity;
            for (int pass = 0; pass < 2 && need > 0; ++pass)
            {
                if (d[k].inPack == 0)
                {   /* the item with its contents (a pack another game emptied or filled is not the pack taken here) */
                    for (size_t i = 0; i < merged->size() && need > 0; ++i)
                    {
                        cooppar::ParityItem& m = (*merged)[i];
                        if (pass == 0 && (m.section != d[k].row.section || m.x != d[k].row.x || m.y != d[k].row.y)) continue;
                        std::string mi;
                        if (BoxJrnKey(m, 1, &mi) == 0) return 0;
                        if (mi != full || m.quantity <= 0) continue;
                        const int t = m.quantity < need ? m.quantity : need;
                        m.quantity -= t; need -= t;
                    }
                }
                else
                {
                    const int p = BoxJrnPackAt(*merged, d[k]);
                    if (p < 0) break;
                    std::vector<coopbag::BagRow>& bag = (*merged)[p].bag;
                    for (size_t r = 0; r < bag.size() && need > 0; ++r)
                    {
                        if (bag[r].parent != 0) continue;
                        if (pass == 0 && (bag[r].section != d[k].row.section || (int)bag[r].x != d[k].row.x || (int)bag[r].y != d[k].row.y)) continue;
                        std::string ri;
                        if (BoxJrnIdentity(BoxJrnRowItem(bag[r]), &ri) == 0) return 0;
                        if (ri != id || bag[r].qty == 0) continue;
                        const int t = (int)bag[r].qty < need ? (int)bag[r].qty : need;
                        bag[r].qty -= (unsigned int)t; need -= t;
                    }
                }
            }
            if (need > 0) { BoxJrnDelta u = d[k]; u.quantity = need; undo->push_back(u); }
            continue;
        }
        if (d[k].inPack == 0)
        {
            cooppar::ParityItem it = d[k].row;
            it.quantity = d[k].quantity;
            merged->push_back(it);
            (*putAt)[k] = (int)merged->size() - 1;
            continue;
        }
        const int p = BoxJrnPackAt(*merged, d[k]);
        int used = (p < 0) ? 1 : 0;
        if (p >= 0)
            for (size_t r = 0; r < (*merged)[p].bag.size(); ++r)
            {
                const coopbag::BagRow& b = (*merged)[p].bag[r];
                if (b.parent == 0 && b.qty > 0 && b.section == d[k].row.section && (int)b.x == d[k].row.x && (int)b.y == d[k].row.y) used = 1;
            }
        if (used != 0) { undo->push_back(d[k]); continue; }
        coopbag::BagRow b;
        b.section = d[k].row.section; b.x = (unsigned int)d[k].row.x; b.y = (unsigned int)d[k].row.y; b.qty = (unsigned int)d[k].quantity;
        b.baseSid = d[k].row.baseSid; b.companySid = d[k].row.companySid; b.materialSid = d[k].row.materialSid; b.colorSid = d[k].row.colorSid;
        b.quality = d[k].row.quality; b.charges = d[k].row.charges; b.functionKind = d[k].row.functionKind; b.level = d[k].row.level;
        b.unique = (unsigned char)d[k].row.unique; b.owner = d[k].row.owner; b.gear = d[k].row.gear; b.parent = 0;
        (*merged)[p].bag.push_back(b);
        (*putAt)[k] = p;
    }
    /* stacks and pack rows taken to nothing leave */
    std::vector<cooppar::ParityItem> keep;
    std::vector<int> newIdx(merged->size(), -1);
    for (size_t i = 0; i < merged->size(); ++i)
    {
        cooppar::ParityItem m = (*merged)[i];
        if (m.quantity <= 0) continue;
        std::vector<coopbag::BagRow> rows;
        for (size_t r = 0; r < m.bag.size(); ++r) if (m.bag[r].qty > 0 || m.bag[r].parent != 0) rows.push_back(m.bag[r]);
        m.bag.swap(rows);
        newIdx[i] = (int)keep.size();
        keep.push_back(m);
    }
    for (size_t k = 0; k < putAt->size(); ++k) if ((*putAt)[k] >= 0) (*putAt)[k] = newIdx[(*putAt)[k]];
    merged->swap(keep);
    return 1;
}
/* T-1346: THE BOX'S ORIGIN LEDGER. One row per move of this game's character into (units > 0) or out of (units < 0) a player's box this
   game writes, noted in the drain where the move is tied to that character (the same object, the object merged in, the split's new
   object, the item held on the cursor): uid / at / where / section the character's (as BoxJrnHintRow), the box cell it landed on or left
   (section / x / y; inPack: inside the pack at packSection / packX / packY), the item's record (baseSid, "" unread), and op (0 a whole
   object, 1 a whole object out, 2 a stack's rise, 3 a split). ident is the item's identity as the journal's own diff reads it
   (BoxJrnLedResolve), "" until the box is read. Items made in the box (a restock, a craft, ore, another box's move) have no row. */
struct BoxJrnLedRow
{
    unsigned int uid, at;
    std::string where, section, cell, baseSid, ident;
    int units, op;
    std::string boxSec, packSec;
    int bx, by, inPack, px, py;
    int tried;   /* T-1346 fold 1: 1 = matched at its own reading (BoxJrnLedMatchAt / BoxJrnLedOnRead) - never matched again by a later one; left
                    unmatched it is kept and matched by its kind (baseSid) at the split */
    BoxJrnLedRow() : uid(0), at(0), units(0), op(0), bx(0), by(0), inPack(0), px(0), py(0), tried(0) {}
};
inline std::string BoxJrnPackKey(const std::string& section, int x, int y)
{
    char n[48];
    std::sprintf(n, "\x02%d,%d", x, y);
    return section + n;
}
/* the key a put's units are matched to their ledger rows by: the identity, and the pack's cell for a part inside a pack. "" = an item
   that cannot be encoded */
inline std::string BoxJrnOriginKey(const BoxJrnDelta& d)
{
    std::string id;
    if (BoxJrnIdentity(d.row, &id) == 0) return std::string();
    return (d.inPack != 0) ? id + "\x03" + BoxJrnPackKey(d.packSection, d.packX, d.packY) : id;
}
/* a ledger row's cell key (BoxJrnLedRow::cell) */
inline std::string BoxJrnLedCell(const BoxJrnLedRow& r)
{
    char n[48];
    std::sprintf(n, "\x01%d,%d", r.bx, r.by);
    return (r.inPack != 0) ? BoxJrnPackKey(r.packSec, r.px, r.py) + "\x03" + r.boxSec + n : r.boxSec + n;
}
/* the row's identity from the box as the journal reads it: a rise of a stack (op 2) and a move out read the box BEFORE the move (was),
   a whole object or a split's object landing read it AFTER (now). The item at the row's cell (of the row's record when it is known);
   else the one identity of that record in the box (in the pack); else unresolved. 1 = r->ident set; 0 = unresolved */
inline int BoxJrnLedResolve(BoxJrnLedRow* r, const std::vector<cooppar::ParityItem>& was, const std::vector<cooppar::ParityItem>& now,
                            int passFrom = 0, int passTo = 2)
{
    if (r == 0) return 0;
    const std::vector<cooppar::ParityItem>& v = (r->op == 2 || r->units < 0) ? was : now;
    std::string found, foundSid;
    std::set<std::string> bySid;
    for (int pass = passFrom; pass < passTo && found.empty(); ++pass)
        for (size_t i = 0; i < v.size() && found.empty(); ++i)
        {
            if (r->inPack == 0)
            {
                const cooppar::ParityItem& it = v[i];
                if (!r->baseSid.empty() && it.baseSid != r->baseSid) continue;
                if (pass == 0 && (it.section != r->boxSec || it.x != r->bx || it.y != r->by)) continue;
                std::string id;
                if (BoxJrnIdentity(it, &id) == 0) continue;
                if (pass == 0) { found = id; foundSid = it.baseSid; } else bySid.insert(id);
                continue;
            }
            if (v[i].section != r->packSec || v[i].x != r->px || v[i].y != r->py) continue;
            for (size_t b = 0; b < v[i].bag.size() && found.empty(); ++b)
            {
                const coopbag::BagRow& br = v[i].bag[b];
                if (br.parent != 0 || br.qty == 0) continue;
                if (!r->baseSid.empty() && br.baseSid != r->baseSid) continue;
                if (pass == 0 && (br.section != r->boxSec || (int)br.x != r->bx || (int)br.y != r->by)) continue;
                std::string id;
                if (BoxJrnIdentity(BoxJrnRowItem(br), &id) == 0) continue;
                if (pass == 0) { found = id; foundSid = br.baseSid; } else bySid.insert(id);
            }
        }
    if (found.empty() && !r->baseSid.empty() && bySid.size() == 1) found = *bySid.begin();
    if (found.empty()) return 0;
    if (r->baseSid.empty()) r->baseSid = foundSid;   /* fold 1: the record read, so the row has a kind */
    r->ident = (r->inPack != 0) ? found + "\x03" + BoxJrnPackKey(r->packSec, r->px, r->py) : found;
    return 1;
}
/* T-1346 fold 1 (review H1): A ROW IS MATCHED AT ITS MOVE, AGAINST THE RIGHT READING. The drain reads each box of its moves (its marks)
   before it notes their rows, and the box may be read again later with the item moved on, so a row is matched at its note: a landing
   against the box just after this drain's moves (the newest reading, when it is of this drain); a move out or a stack's rise against the
   box before this drain's first move (BoxJrnLedReads::before - the reading kept at the drain's first reading). The readings a box's rows
   use: */
struct BoxJrnLedReads
{
    std::vector<cooppar::ParityItem> before;   /* the box as read before the first reading of drain `drain` */
    int beforeHave;
    unsigned int drain;                        /* the drain of the box's newest reading (0 none) */
    BoxJrnLedReads() : beforeHave(0), drain(0) {}
};
/* a row's kind: its record (and the pack's cell inside a pack); "" unread */
inline std::string BoxJrnLedKind(const BoxJrnLedRow& r)
{
    if (r.baseSid.empty()) return std::string();
    return (r.inPack != 0) ? r.baseSid + "\x03" + BoxJrnPackKey(r.packSec, r.px, r.py) : r.baseSid;
}
inline std::string BoxJrnDeltaKind(const BoxJrnDelta& d)
{
    if (d.row.baseSid.empty()) return std::string();
    return (d.inPack != 0) ? d.row.baseSid + "\x03" + BoxJrnPackKey(d.packSection, d.packX, d.packY) : d.row.baseSid;
}
/* the row at its note in drain `drain` (latest: the box's newest reading, 0 none). A landing (units > 0, not a rise) is matched against
   latest when that reading is of this drain; else it waits for the box's next reading (tried 0: BoxJrnLedOnRead). A move out or a rise:
   read in this drain - against rd.before; not read in this drain - its newest reading is before the move, and an item held across drains
   left the box before that drain's reading (rd.before): each by the cell first, then by the one identity of its record. With no reading
   of the box at all (latest 0, rd empty: the box is the record laid here, or as read when its last change was asked) it waits too: the
   next reading matches it against that. 1 = matched; 0 = not matched - kept, matched by its kind at the split; -1 = waits for the next
   reading */
inline int BoxJrnLedMatchAt(BoxJrnLedRow* r, const BoxJrnLedReads& rd, const std::vector<cooppar::ParityItem>* latest, unsigned int drain)
{
    if (r == 0) return 0;
    const std::vector<cooppar::ParityItem> none;
    const int fresh = (latest != 0 && rd.drain == drain) ? 1 : 0;
    if (r->op != 2 && r->units > 0)
    {
        if (fresh == 0) { r->tried = 0; return -1; }
        r->tried = 1;
        return BoxJrnLedResolve(r, none, *latest);
    }
    const std::vector<cooppar::ParityItem>* bf = (rd.beforeHave != 0) ? &rd.before : 0;
    if (latest == 0 && bf == 0) { r->tried = 0; return -1; }
    r->tried = 1;
    if (fresh != 0)
    {   /* a stack's rise keeps its stack: else the stack at its cell just after the drain */
        if (bf != 0 && BoxJrnLedResolve(r, *bf, none) != 0) return 1;
        return (r->op == 2 && BoxJrnLedResolve(r, *latest, none, 0, 1) != 0) ? 1 : 0;
    }
    if (latest != 0 && BoxJrnLedResolve(r, *latest, none, 0, 1) != 0) return 1;
    if (bf != 0 && BoxJrnLedResolve(r, *bf, none, 0, 1) != 0) return 1;
    /* fold 2 (re-check N1): a move out is never matched by "the one identity of its record" on this road - the readings may postdate
       the move (a write read the box between a held pickup and its drop), so that one identity can be another item: kept unmatched */
    if (r->units < 0) return 0;
    if (bf != 0 && BoxJrnLedResolve(r, *bf, none, 1, 2) != 0) return 1;
    if (latest != 0 && BoxJrnLedResolve(r, *latest, none, 1, 2) != 0) return 1;
    return 0;
}
/* fold 2 (re-check N1): AN ITEM HELD ON THE CURSOR OUT OF THE BOX is matched at its PICKUP drain (pick: a move-out row built at the
   pickup and matched there by BoxJrnLedMatchAt, against that drain's reading of the box before the move) - the box may be written and
   read again before the drop, and the drop (the row r, noted then with the character it landed on) takes the pickup's identity and
   record. 1 = matched; 0 = the pickup could not match it - kept, matched by its kind at the split */
inline int BoxJrnLedHeldTake(BoxJrnLedRow* r, const BoxJrnLedRow& pick)
{
    if (r == 0) return 0;
    r->tried = 1;
    r->ident = pick.ident;
    if (!pick.baseSid.empty()) r->baseSid = pick.baseSid;
    return r->ident.empty() ? 0 : 1;
}
/* a reading of the box (items) in drain `drain`; prev the reading before it (0 none). The drain's first reading keeps prev as the box
   before the drain's moves (rd->before). Each row still waiting (tried 0) is matched now, once: a landing against items, a move out or a
   rise against prev (a rise's stack may have landed since prev: then the stack at its cell in items, before the one identity of its
   record in prev, which may be another item). The count left unmatched (their indexes in *unmatched) - kept, matched by their kind at the split */
inline int BoxJrnLedOnRead(std::vector<BoxJrnLedRow>* led, BoxJrnLedReads* rd, const std::vector<cooppar::ParityItem>* prev,
                           const std::vector<cooppar::ParityItem>& items, unsigned int drain, std::vector<size_t>* unmatched)
{
    if (rd == 0) return 0;
    if (rd->drain != drain || drain == 0)
    {
        if (prev != 0) { rd->before = *prev; rd->beforeHave = 1; } else { rd->before.clear(); rd->beforeHave = 0; }
        rd->drain = drain;
    }
    if (led == 0) return 0;
    const std::vector<cooppar::ParityItem> none;
    int n = 0;
    for (size_t i = 0; i < led->size(); ++i)
    {
        BoxJrnLedRow& r = (*led)[i];
        if (r.tried != 0 || !r.ident.empty()) continue;
        r.tried = 1;
        int ok = 0;
        if (r.op != 2 && r.units > 0) ok = BoxJrnLedResolve(&r, none, items);
        else
        {
            if (prev != 0) ok = BoxJrnLedResolve(&r, *prev, none, 0, 1);
            if (ok == 0 && r.op == 2 && r.units > 0) ok = BoxJrnLedResolve(&r, items, none, 0, 1);
            if (ok == 0 && prev != 0) ok = BoxJrnLedResolve(&r, *prev, none, 1, 2);
        }
        if (ok == 0) { ++n; if (unmatched != 0) unmatched->push_back(i); }
    }
    return n;
}
/* fold 2 (re-check N2): the send times of this game's writes of the box not stored yet - waiting, and answered not stored whose echo may
   still come (done). A stored write's time prunes the ledger (BoxJrnLedAfter) and cuts a save's change (BoxOwedFromPark) */
inline std::vector<unsigned int> BoxJrnLedCuts(const BoxJrnState& s)
{
    std::vector<unsigned int> c;
    for (size_t i = 0; i < s.waiting.size(); ++i) c.push_back(s.waiting[i].at);
    for (size_t i = 0; i < s.done.size(); ++i) c.push_back(s.done[i].at);
    return c;
}
/* review M2: AT THE LEDGER'S CAP, rows of one character and one item (its identity; a row kept for the kind match: its kind) become one -
   the units summed, the newest row's time and place; a sum of 0 leaves, and so does a row that can never be matched (no identity, no
   record). Rows still waiting for a reading are left as they are. Fold 2 (re-check N2): only rows on the same side of every write sent
   and not stored (cuts, BoxJrnLedCuts) become one, so a stored write's time still prunes exactly the rows it carried. The count of rows
   removed */
inline size_t BoxJrnLedCombine(std::vector<BoxJrnLedRow>* v, const std::vector<unsigned int>* cuts = 0)
{
    if (v == 0) return 0;
    std::map<std::string, size_t> at;
    std::vector<BoxJrnLedRow> out;
    for (size_t i = v->size(); i-- > 0;)
    {
        const BoxJrnLedRow& r = (*v)[i];
        if (r.tried == 0 && r.ident.empty()) { out.push_back(r); continue; }
        std::string g = r.ident.empty() ? BoxJrnLedKind(r) : r.ident;
        if (g.empty()) continue;   /* never matchable */
        char n[24];
        std::sprintf(n, "%u", r.uid);
        std::string side;   /* the row's time bracket: which unstored writes it stays after */
        if (cuts != 0) for (size_t c = 0; c < cuts->size(); ++c) side += (BoxJrnHintStays(r.at, (*cuts)[c]) != 0) ? "1" : "0";
        g = ((r.uid != 0) ? std::string("u") + n : "w" + r.where) + "\x06" + side + (r.ident.empty() ? "\x06K" : "\x06I") + g;
        std::map<std::string, size_t>::iterator f = at.find(g);
        if (f != at.end()) { out[f->second].units += r.units; continue; }
        at[g] = out.size();
        out.push_back(r);
    }
    std::vector<BoxJrnLedRow> keep;
    for (size_t i = out.size(); i-- > 0;) if (out[i].units != 0 || (out[i].tried == 0 && out[i].ident.empty())) keep.push_back(out[i]);
    const size_t removed = v->size() - keep.size();
    v->swap(keep);
    return removed;
}
/* review LOW: a put's origins over the save file's cap (kBoxOwedMaxWho) - origins of one character are summed, then the oldest past the
   cap leave with their units (the put owes less). The units left out */
inline long long BoxJrnFromCap(std::vector<BoxJrnDelta>* d, size_t cap)
{
    long long out = 0;
    if (d == 0) return 0;
    for (size_t k = 0; k < d->size(); ++k)
    {
        std::vector<BoxJrnFrom>& f = (*d)[k].from;
        if (f.size() <= cap) continue;
        std::vector<BoxJrnFrom> m;
        for (size_t i = 0; i < f.size(); ++i)
        {
            size_t j = 0;
            for (; j < m.size(); ++j) if (!f[i].where.empty() && m[j].where == f[i].where) break;
            if (j < m.size()) m[j].units += f[i].units; else m.push_back(f[i]);
        }
        while (m.size() > cap) { out += (long long)m.back().units; (*d)[k].quantity -= m.back().units; m.pop_back(); }
        if ((*d)[k].quantity < 0) (*d)[k].quantity = 0;
        f.swap(m);
    }
    return out;
}
/* T-1346: EACH PUT OF THE BOX'S CHANGE IS GIVEN ONLY THE UNITS THIS GAME'S CHARACTERS PUT IN (led: the box's origin ledger). Per key
   (BoxJrnOriginKey) every character's net (its units in less its units out) is taken; a put of q units keeps G = min(q, the sum of the
   nets, at least 0), given to the characters with a positive net, the newest first, into its `from` (the nets are used up, so two puts
   never share units). The rest (q - G) was made in the box - a restock, a craft, ore - not by a character of this game: it is never
   asked and never made again (*dropped). A put left with no units leaves the list. Takes are not changed. The count of puts changed */
struct BoxJrnOriginNet { unsigned int uid; std::string where, section; long long net; size_t ord; };   /* one character's net in a key */
inline int BoxJrnOriginNetAt(const std::vector<BoxJrnOriginNet>& v, unsigned int uid, const std::string& where)
{
    for (size_t j = 0; j < v.size(); ++j) if ((uid != 0 && v[j].uid == uid) || (uid == 0 && v[j].uid == 0 && v[j].where == where)) return (int)j;
    return -1;
}
inline void BoxJrnOriginNetAdd(std::vector<BoxJrnOriginNet>* v, const BoxJrnLedRow& r, size_t i, long long units)
{
    int j = BoxJrnOriginNetAt(*v, r.uid, r.where);
    if (j < 0) { BoxJrnOriginNet n; n.uid = r.uid; n.where = r.where; n.section = r.section; n.net = 0; n.ord = i; v->push_back(n); j = (int)v->size() - 1; }
    BoxJrnOriginNet& n = (*v)[(size_t)j];
    n.net += units;
    if (units > 0) { n.ord = i; if (!r.section.empty()) n.section = r.section; if (!r.where.empty()) n.where = r.where; }
}
struct BoxJrnOriginCand { int e, k, b; long long avail; size_t ord; };
/* fold 1 (review H1): a row that could not be matched to an item at its reading is kept and matched by its kind (BoxJrnLedKind, the
   delta's BoxJrnDeltaKind): it adds to a put of that kind what its character put in, bounded by the character's net of that kind (its
   positive nets of each identity of the kind plus its unmatched rows' net), so an unmatched move out still offsets that character's puts
   and an unmatched landing still goes back to it. *byKind: the units given by kind */
inline int BoxJrnOriginSplit(std::vector<BoxJrnDelta>* d, const std::vector<BoxJrnLedRow>& led, long long* dropped, long long* byKind = 0)
{
    if (d == 0) return 0;
    typedef BoxJrnOriginNet Net;
    typedef std::map<std::string, std::vector<Net> > NetMap;
    NetMap nets, kinds, budget;
    std::map<std::string, std::string> kindOf;
    for (size_t i = 0; i < led.size(); ++i)
    {
        const BoxJrnLedRow& r = led[i];
        if (r.units == 0) continue;
        const std::string kk = BoxJrnLedKind(r);
        if (!r.ident.empty()) { BoxJrnOriginNetAdd(&nets[r.ident], r, i, r.units); if (!kk.empty()) kindOf[r.ident] = kk; }
        else if (!kk.empty()) BoxJrnOriginNetAdd(&kinds[kk], r, i, r.units);
    }
    for (NetMap::iterator ki = kinds.begin(); ki != kinds.end(); ++ki) budget[ki->first] = ki->second;
    for (NetMap::iterator ni = nets.begin(); ni != nets.end(); ++ni)
    {
        std::map<std::string, std::string>::iterator ko = kindOf.find(ni->first);
        if (ko == kindOf.end() || kinds.count(ko->second) == 0) continue;
        std::vector<Net>& bv = budget[ko->second];
        for (size_t j = 0; j < ni->second.size(); ++j)
        {
            const Net& n = ni->second[j];
            if (n.net <= 0) continue;
            int b = BoxJrnOriginNetAt(bv, n.uid, n.where);
            if (b < 0) { Net z = n; z.net = 0; bv.push_back(z); b = (int)bv.size() - 1; }
            bv[(size_t)b].net += n.net;
        }
    }
    int changed = 0;
    std::vector<BoxJrnDelta> keep;
    for (size_t k = 0; k < d->size(); ++k)
    {
        BoxJrnDelta x = (*d)[k];
        if (x.dir != kBjPut) { keep.push_back(x); continue; }
        x.from.clear();
        const std::string key = BoxJrnOriginKey(x), kk = BoxJrnDeltaKind(x);
        std::vector<Net>* v = 0;
        std::vector<Net>* kv = 0;
        std::vector<Net>* bv = 0;
        if (!key.empty()) { NetMap::iterator f = nets.find(key); if (f != nets.end()) v = &f->second; }
        if (!kk.empty()) { NetMap::iterator f = kinds.find(kk); if (f != kinds.end()) { kv = &f->second; bv = &budget[kk]; } }
        long long sum = 0;
        std::vector<BoxJrnOriginCand> cand;
        for (int side = 0; side < 2; ++side)
        {
            std::vector<Net>* s0 = (side == 0) ? v : kv;
            if (s0 == 0) continue;
            for (size_t j = 0; j < s0->size(); ++j)
            {
                const Net& n = (*s0)[j];
                sum += n.net;
                if (side == 1 && v != 0 && BoxJrnOriginNetAt(*v, n.uid, n.where) >= 0) continue;   /* the same character: one candidate */
                BoxJrnOriginCand c;
                c.e = (side == 0) ? (int)j : -1;
                c.k = (side == 1) ? (int)j : ((kv != 0) ? BoxJrnOriginNetAt(*kv, n.uid, n.where) : -1);
                c.b = (bv != 0) ? BoxJrnOriginNetAt(*bv, n.uid, n.where) : -1;
                const long long e = (c.e >= 0 && (*v)[(size_t)c.e].net > 0) ? (*v)[(size_t)c.e].net : 0;
                const long long kn = (c.k >= 0 && (*kv)[(size_t)c.k].net > 0) ? (*kv)[(size_t)c.k].net : 0;
                c.avail = e + kn;
                if (bv != 0) { const long long b = (c.b >= 0) ? (*bv)[(size_t)c.b].net : 0; if (b < c.avail) c.avail = (b > 0) ? b : 0; }
                c.ord = 0;
                if (e > 0) c.ord = (*v)[(size_t)c.e].ord;
                if (kn > 0 && (*kv)[(size_t)c.k].ord > c.ord) c.ord = (*kv)[(size_t)c.k].ord;
                if (c.avail > 0) cand.push_back(c);
            }
        }
        const long long q = (x.quantity > 0) ? (long long)x.quantity : 0;
        long long g = (sum < q) ? sum : q;
        if (g < 0) g = 0;
        long long left = g;
        while (left > 0 && !cand.empty())
        {   /* the newest character first */
            size_t best = 0;
            for (size_t j = 1; j < cand.size(); ++j) if (cand[j].ord > cand[best].ord) best = j;
            const BoxJrnOriginCand c = cand[best];
            cand.erase(cand.begin() + (long)best);
            const long long t = (c.avail < left) ? c.avail : left;
            long long te = 0;
            if (c.e >= 0) { Net& n = (*v)[(size_t)c.e]; te = (n.net > 0) ? ((n.net < t) ? n.net : t) : 0; n.net -= te; }
            if (t > te && c.k >= 0) (*kv)[(size_t)c.k].net -= (t - te);
            if (c.b >= 0) (*bv)[(size_t)c.b].net -= t;
            if (byKind != 0) *byKind += t - te;
            const Net& who = (c.e >= 0) ? (*v)[(size_t)c.e] : (*kv)[(size_t)c.k];
            BoxJrnFrom o; o.uid = who.uid; o.where = who.where; o.section = who.section; o.units = (int)t;
            x.from.push_back(o);
            left -= t;
        }
        g -= left;
        if (dropped != 0) *dropped += q - g;
        if (g != q) ++changed;
        if (g <= 0) continue;
        x.quantity = (int)g;
        keep.push_back(x);
    }
    d->swap(keep);
    return changed;
}
/* the ledger rows a write sent at writeAt did not read (BoxJrnHintStays): those of the change left after it is stored */
inline std::vector<BoxJrnLedRow> BoxJrnLedAfter(const std::vector<BoxJrnLedRow>& led, unsigned int writeAt)
{
    std::vector<BoxJrnLedRow> v;
    for (size_t i = 0; i < led.size(); ++i) if (BoxJrnHintStays(led[i].at, writeAt) != 0) v.push_back(led[i]);
    return v;
}
inline int BoxJrnWaiting(const BoxJrnState& s) { return s.waiting.empty() ? 0 : 1; }
/* the box's change as asks: latest (the box as this game last had it as its writer) against the base. 1 = *out holds it (empty: no
   change); 0 = no base, or an item cannot be encoded */
inline int BoxJrnPlan(const BoxJrnState& s, const std::vector<cooppar::ParityItem>& latest, std::vector<BoxJrnDelta>* out, int* nested = 0)
{
    if (nested != 0) *nested = 0;
    if (out == 0) return 0;
    out->clear();
    if (s.open == 0) return 0;
    return BoxJrnDiffAll(s.base, latest, out, nested);
}
/* the change has gone to the new writer: the base is the new writer's to make */
inline void BoxJrnClose(BoxJrnState* s)
{
    if (s == 0) return;
    s->open = 0; s->base.clear(); s->baseGen = 0;
}

/* ---- T-1603: A LONE CHANGE THIS GAME MADE TO A PLAYER'S BOX ANOTHER GAME WRITES ----
   A change no pairing took (a combined drop, a unit added or merged, hauling, a last unit removed) is never written here: the box as
   this game left it is compared with the journal's BASE - the writer's last record laid here (BoxJrnRebase opens it at every lay; a
   parity answer swapped in opens it at its reading, BoxLoneSwapped) - and the difference goes to the writer as TAKE / GIVE asks
   (BoxJrnPlan, BoxJrnAsk), each ended on this game's characters by BoxJrnEnding (a refused take leaves the character, a refused put is
   made again on it). The writer's own moves never land on this copy (a player's box follows its record only: ApplyItemMove refuses
   them), so the base is behind the writer only by records not laid yet - and those are laid over the box only after the change is asked.
   THE ROAD IS SERIAL (re-check 3): a lone change waits while any ask of this game on the box is out (a paired take or give, a hold /
   land, or an earlier lone change's asks - each ends by its answer or its 10 s lapse), so nothing of this game is in flight when it is
   planned. The box then still shows this game's paired takes answered yes since the last lay (shown gone, T-338, kept in loneKept): they
   come off a copy of the base exactly once (BoxLoneTakeOff), and once the change is asked the base is the box as read and loneKept is
   emptied - every such take is then in the base's absence, once. A paired give does not show in the box before a record holds it, except
   one that filled up a stack while the rest of that stack is on the cursor: its units, shown at the yes, stand in loneKept as units below
   0 and go onto the copy. Puts are asked only for units this game's characters put in (BoxJrnOriginSplit) and takes only for units they took
   out (BoxLoneTakeSplit): a change of this copy by no character of this game (the engine's own, which the writer's copy makes too) is
   never asked. */
struct BoxLoneUnits
{
    std::string section, sid;   /* the cell's section and the item's record (inPack: the cell inside the pack) */
    int x, y, units;            /* units: above 0 taken and shown gone, below 0 given and shown on the stack in that cell */
    int inPack;                 /* 1 = the units were in a pack in the box: packSection / packX / packY is the pack's cell in the box */
    std::string packSection;
    int packX, packY;
    BoxLoneUnits() : x(0), y(0), units(0), inPack(0), packX(0), packY(0) {}
};
/* T-1603 fold (review M3): a copy of the base with the shown-gone units of this game's own takes taken off, each at its cell (inside its
   pack for a pack's units); units below 0 (a give shown) go onto the stack in their cell. 1 = done (*out); 0 = one cannot be taken off (the base holds no such units at that cell) - the change waits */
inline int BoxLoneTakeOff(const std::vector<cooppar::ParityItem>& base, const std::vector<BoxLoneUnits>& held, std::vector<cooppar::ParityItem>* out)
{
    if (out == 0) return 0;
    std::vector<cooppar::ParityItem> b = base;
    for (size_t h = 0; h < held.size(); ++h)
    {
        const BoxLoneUnits& u = held[h];
        if (u.units == 0) continue;
        int done = 0;
        for (size_t i = 0; i < b.size() && done == 0; ++i)
        {
            cooppar::ParityItem& r = b[i];
            if (u.inPack == 0)
            {
                if (r.baseSid != u.sid || r.section != u.section || r.x != u.x || r.y != u.y || r.quantity < u.units) continue;
                if (r.quantity == u.units) b.erase(b.begin() + (long)i); else r.quantity -= u.units;
                done = 1;
                break;
            }
            if (r.section != u.packSection || r.x != u.packX || r.y != u.packY || r.bag.empty()) continue;
            for (size_t k = 0; k < r.bag.size() && done == 0; ++k)
            {
                coopbag::BagRow& g = r.bag[k];
                if (g.baseSid != u.sid || g.section != u.section || (int)g.x != u.x || (int)g.y != u.y || (long long)g.qty < (long long)u.units) continue;
                if ((long long)g.qty == (long long)u.units) r.bag.erase(r.bag.begin() + (long)k); else g.qty -= (unsigned int)u.units;
                done = 1;
            }
            break;   /* the pack at that cell: found or not, no other row is it */
        }
        if (done == 0) return 0;
    }
    out->swap(b);
    return 1;
}
/* T-1603 fold (review H1, re-check H): A LONE CHANGE'S TAKES ARE THOSE OF THIS GAME'S CHARACTERS ONLY. Each take keeps at most the
   units this game's characters' origin-ledger rows took out of the box (a character's net of an item below 0: its rows' units, a move
   in counted against a move out), matched as BoxJrnOriginSplit matches a put: by the item's identity first, then by its kind through
   the rows matched to no item, then by its kind through rows matched to another item of that kind (an identity read differently at the
   row's reading); its takers go in from, newest first (the ask is made by the first - never by a character that took no part). The rest
   - units this copy lost by no character of this game, or by one the ledger has no row of - is dropped and counted in *dropped.
   Returns the number of takes changed */
struct BoxLoneTakeNet { unsigned int uid; std::string where, section, ident, kind; long long net; size_t ord; };
inline int BoxLoneTakeSplit(std::vector<BoxJrnDelta>* d, const std::vector<BoxJrnLedRow>& led, long long* dropped)
{
    if (d == 0) return 0;
    std::vector<BoxLoneTakeNet> v;
    for (size_t i = 0; i < led.size(); ++i)
    {
        const BoxJrnLedRow& r = led[i];
        if (r.units == 0) continue;
        const std::string kk = BoxJrnLedKind(r);
        if (r.ident.empty() && kk.empty()) continue;
        size_t j = 0;
        for (; j < v.size(); ++j)
            if (v[j].ident == r.ident && v[j].kind == kk && ((r.uid != 0 && v[j].uid == r.uid) || (r.uid == 0 && v[j].uid == 0 && v[j].where == r.where))) break;
        if (j == v.size())
        {
            BoxLoneTakeNet n; n.uid = r.uid; n.where = r.where; n.section = r.section; n.ident = r.ident; n.kind = kk; n.net = 0; n.ord = i;
            v.push_back(n);
        }
        v[j].net += r.units;
        if (r.units < 0) { v[j].ord = i; if (!r.section.empty()) v[j].section = r.section; }
    }
    /* every take's identity match first, then every take's match by kind through unmatched rows, then through rows of another identity:
       a by-kind match never takes a row an identity match of a later take needed (re-check 3) */
    std::vector<BoxJrnDelta> x = *d;
    std::vector<long long> want(x.size(), 0);
    for (size_t k = 0; k < x.size(); ++k) if (x[k].dir == kBjTake) { x[k].from.clear(); want[k] = (x[k].quantity > 0) ? (long long)x[k].quantity : 0; }
    for (int pass = 0; pass < 3; ++pass)
        for (size_t k = 0; k < x.size(); ++k)
        {
            if (x[k].dir != kBjTake || want[k] <= 0) continue;
            const std::string key = BoxJrnOriginKey(x[k]), kk = BoxJrnDeltaKind(x[k]);
            if ((pass == 0 && key.empty()) || (pass != 0 && kk.empty())) continue;
            while (want[k] > 0)
            {
                int best = -1;
                for (size_t j = 0; j < v.size(); ++j)
                {
                    const BoxLoneTakeNet& n = v[j];
                    if (n.net >= 0) continue;
                    const int match = (pass == 0) ? (!n.ident.empty() && n.ident == key)
                                    : (pass == 1) ? (n.ident.empty() && n.kind == kk)
                                                  : (!n.ident.empty() && n.ident != key && n.kind == kk);
                    if (match != 0 && (best < 0 || n.ord > v[(size_t)best].ord)) best = (int)j;
                }
                if (best < 0) break;
                BoxLoneTakeNet& n = v[(size_t)best];
                const long long t = (-n.net < want[k]) ? -n.net : want[k];
                n.net += t;
                want[k] -= t;
                BoxJrnFrom o; o.uid = n.uid; o.where = n.where; o.section = n.section; o.units = (int)t;
                x[k].from.push_back(o);
            }
        }
    int changed = 0;
    std::vector<BoxJrnDelta> keep;
    for (size_t k = 0; k < x.size(); ++k)
    {
        if (x[k].dir != kBjTake) { keep.push_back(x[k]); continue; }
        const long long q = (x[k].quantity > 0) ? (long long)x[k].quantity : 0;
        if (dropped != 0) *dropped += want[k];
        if (want[k] != 0) ++changed;
        if (q - want[k] <= 0) continue;
        x[k].quantity = (int)(q - want[k]);
        keep.push_back(x[k]);
    }
    d->swap(keep);
    return changed;
}
/* T-1603 fold (re-check M): a lone change's plan split into the part this game's own characters made (*own: puts by BoxJrnOriginSplit,
   takes by BoxLoneTakeSplit, each with its characters in from) and the rest (*other: a change of this copy no character of this game
   made - the engine's own, which the writer's copy makes too). Neither is ever asked or laid twice: *own is asked, laid again or ended
   on the characters; *other is never asked */
inline void BoxLoneOwnPart(const std::vector<BoxJrnDelta>& plan, const std::vector<BoxJrnLedRow>& led, std::vector<BoxJrnDelta>* own, std::vector<BoxJrnDelta>* other)
{
    std::vector<BoxJrnDelta> t = plan;
    for (size_t i = 0; i < t.size(); ++i) t[i].askId = (unsigned long long)(i + 1);   /* a tag through the splits (each keeps or drops a part) */
    long long dp = 0, dt = 0;
    (void)BoxJrnOriginSplit(&t, led, &dp);
    (void)BoxLoneTakeSplit(&t, led, &dt);
    std::vector<long long> kept(plan.size(), 0);
    for (size_t i = 0; i < t.size(); ++i)
        if (t[i].askId >= 1 && t[i].askId <= (unsigned long long)plan.size()) kept[(size_t)(t[i].askId - 1)] += t[i].quantity;
    for (size_t i = 0; i < t.size(); ++i) if (t[i].askId >= 1 && t[i].askId <= (unsigned long long)plan.size()) t[i].askId = plan[(size_t)(t[i].askId - 1)].askId;
    if (other != 0)
        for (size_t i = 0; i < plan.size(); ++i)
        {
            const long long rest = (long long)plan[i].quantity - kept[i];
            if (rest <= 0) continue;
            BoxJrnDelta x = plan[i];
            x.quantity = (int)rest;
            x.from.clear();
            other->push_back(x);
        }
    if (own != 0) own->swap(t);
}
/* T-1603 (re-check M, re-check 3): the parts no character of this game made (BoxLoneOwnPart's *other) laid into the base, so the
   writer's road (BoxLoneJournal toWriter) lays again only its own characters' part: a take leaves the row of that item at its cell (else
   any row of that item; in a pack: the pack of that record at that cell, its row at that cell), a put adds to the row of that item at
   its cell (else is a new row there); a row left with no units goes. A put inside a pack is not laid here: it goes to *notLaid (the
   writer's road lays it again - at worst a unit the engine made counted twice, never a character's item lost). 1 = done (*out); 0 = a
   take's units are not in the base, or an item cannot be encoded, or a pack holds a pack */
inline int BoxLoneLayInto(const std::vector<cooppar::ParityItem>& base, const std::vector<BoxJrnDelta>& d, std::vector<cooppar::ParityItem>* out,
                          std::vector<BoxJrnDelta>* notLaid)
{
    if (out == 0) return 0;
    std::vector<cooppar::ParityItem> v = base;
    for (size_t k = 0; k < d.size(); ++k)
    {
        if (d[k].quantity <= 0) continue;
        if (d[k].inPack != 0)
        {
            if (d[k].dir == kBjPut) { if (notLaid != 0) notLaid->push_back(d[k]); continue; }
            std::string id;
            if (BoxJrnIdentity(d[k].row, &id) == 0) return 0;
            cooppar::ParityItem* pk = 0;
            for (size_t i = 0; i < v.size() && pk == 0; ++i)
                if (v[i].section == d[k].packSection && v[i].x == d[k].packX && v[i].y == d[k].packY && v[i].baseSid == d[k].packSid) pk = &v[i];
            if (pk == 0) return 0;
            for (size_t r = 0; r < pk->bag.size(); ++r) if (pk->bag[r].parent != 0) return 0;   /* a pack in the pack: row indexes would move */
            int need = d[k].quantity;
            for (size_t r = 0; r < pk->bag.size() && need > 0;)
            {
                coopbag::BagRow& g = pk->bag[r];
                std::string ri;
                if (g.section != d[k].row.section || (int)g.x != d[k].row.x || (int)g.y != d[k].row.y || BoxJrnIdentity(BoxJrnRowItem(g), &ri) == 0 || ri != id) { ++r; continue; }
                const int t = ((int)g.qty < need) ? (int)g.qty : need;
                g.qty -= (unsigned int)t; need -= t;
                if (g.qty == 0) pk->bag.erase(pk->bag.begin() + (long)r); else ++r;
            }
            if (need > 0) return 0;
            continue;
        }
        std::string full;
        if (BoxJrnKey(d[k].row, 1, &full) == 0) return 0;
        int need = d[k].quantity;
        for (int pass = 0; pass < 2 && need > 0; ++pass)
            for (size_t i = 0; i < v.size() && need > 0;)
            {
                cooppar::ParityItem& m = v[i];
                std::string mi;
                const int here = (m.section == d[k].row.section && m.x == d[k].row.x && m.y == d[k].row.y) ? 1 : 0;
                if ((pass == 0 && here == 0) || (d[k].dir == kBjPut && here == 0) || BoxJrnKey(m, 1, &mi) == 0 || mi != full) { ++i; continue; }
                if (d[k].dir == kBjPut) { m.quantity += need; need = 0; break; }
                const int t = (m.quantity < need) ? m.quantity : need;
                m.quantity -= t; need -= t;
                if (m.quantity <= 0) v.erase(v.begin() + (long)i); else ++i;
            }
        if (need > 0 && d[k].dir == kBjPut) { cooppar::ParityItem it = d[k].row; it.quantity = need; v.push_back(it); need = 0; }
        if (need > 0) return 0;
    }
    out->swap(v);
    return 1;
}
/* WHAT A LONE CHANGE NOT ASKED YET DOES NOW. loaded: the box is here; read: its contents were read; movesOut: a move of the box not
   drained, held on the cursor or as a split, or a hold / land of this game on it unanswered (what it shows in the box is not known);
   baseOpen: the journal has a base; placed: BoxLoneTakeOff took every shown-gone unit off the base (and no more such takes were kept than
   the cap); atLay: a stored record is about to go into the box; owedMs: how long the change has waited. kBlnAsk: the plan goes to the
   writer now; kBlnWait: tried again at the next box tick - a record's lay waits too (fold, review M3); kBlnLost: it cannot be asked - the
   box is not here, or a record waited kBlnLayHoldCapMs and the box does not read - counted and logged (main's drop); kBlnNoBase: no
   record of the box is known under it - counted and logged; kBlnEndHere (re-check M): a record waited kBlnLayHoldCapMs and the box
   reads - on the lay's road the change is ended as a refusal ends it (each part this game's own characters made undone on them, then
   the record goes in); on the writer role's road it is split and laid again as the writer's (BoxLoneJournal toWriter). No wait is
   unbounded at a lay (re-check 3) */
const int kBlnAsk = 0, kBlnWait = 1, kBlnLost = 2, kBlnNoBase = 3, kBlnEndHere = 4;
const unsigned int kBlnLayHoldCapMs = 30000u;   /* the longest a stored record's lay waits for a lone change that cannot be asked yet */
inline int BoxLoneDo(int loaded, int read, int movesOut, int baseOpen, int placed, int atLay, unsigned int owedMs)
{
    if (loaded == 0) return kBlnLost;
    if (baseOpen == 0) return kBlnNoBase;
    if (read == 0 || movesOut != 0 || placed == 0)
    {
        if (atLay == 0 || owedMs < kBlnLayHoldCapMs) return kBlnWait;
        return (read != 0) ? kBlnEndHere : kBlnLost;
    }
    return kBlnAsk;
}
/* the change is asked (its plan handed over, which closed the base of generation gen): the base is the reading it was asked from, so a
   later change here is planned on its own - the asked one is the writer's to answer, and the next record laid here opens the base again */
inline void BoxLoneAsked(BoxJrnState* s, const std::vector<cooppar::ParityItem>& asked, unsigned int gen)
{
    if (s == 0) return;
    BoxJrnOpen(s, asked, gen);
}
/* 1 = the writer's contents may not go over the box now (the re-ask, a parity answer): a lone change is not asked yet, or its asks
   are not all sent */
inline int BoxLoneHoldsBox(int owed, size_t queued) { return (owed != 0 || queued != 0) ? 1 : 0; }
/* T-1603 (review M2, re-checks 3 and 4): THIS GAME TAKES THE BOX'S WRITER ROLE while it has a lone change of the box. asksOut: asks of a
   lone change queued or not answered; newer: a stored record of the old writer this box never laid goes in first (BoxRoleTakeApply);
   yesHeld: every lone ask of this game answered yes since the last lay here is in that record's ledger (BoxLoneLedgerHolds - the box
   here holds them, the record may not yet: the old writer writes after it answers); yesWaitMs: since the first such yes.
   kBlrtWait: the role's first write waits - for the asks' answers, or for a record holding the yeses (at most kBlnLayHoldCapMs); kBlrtOwn:
   no record goes in - the box as it stands, with the change and the yeses, is this game's first write; kBlrtToWriter: the newer record
   (holding the yeses) goes in first and this game's own characters' part of the unasked change is laid again on top of it as the
   writer's. Never a refused ending on this road (no record would follow it); a record older than this game's answered asks is never laid
   here. kBlrtNone: nothing lone. BoxApplyOne, as the writer, lays nothing while BoxLoneHoldsApply: this road decides first */
const int kBlrtNone = 0, kBlrtWait = 1, kBlrtToWriter = 2, kBlrtOwn = 3;
inline int BoxLoneRoleTake(int owed, int asksOut, int newer, int yesHeld, unsigned int yesWaitMs)
{
    if (asksOut != 0) return kBlrtWait;
    if (newer != 0 && yesHeld == 0) return (yesWaitMs < kBlnLayHoldCapMs) ? kBlrtWait : kBlrtOwn;
    if (owed == 0) return kBlrtNone;
    return (newer != 0) ? kBlrtToWriter : kBlrtOwn;
}
inline int BoxLoneHoldsApply(int owed, int asksOut, int yesPending) { return (owed != 0 || asksOut != 0 || yesPending != 0) ? 1 : 0; }
/* 1 = the record's ledger holds every one of this game's (slot's) answered ask ids - or an id at or below the slot's floor (too old to
   tell: the record is long past it) */
inline int BoxLoneLedgerHolds(const BoxLedger& l, int slot, const std::vector<unsigned long long>& ids)
{
    const unsigned long long fl = BlId(BoxLedgerFloor(l, slot));
    for (size_t i = 0; i < ids.size(); ++i)
    {
        if (BlId(ids[i]) == 0ULL) continue;
        if (BoxLedgerFind(l, slot, ids[i]) == kBlAbsent && BlId(ids[i]) > fl) return 0;
    }
    return 1;
}
/* T-1603 fold (review H1): a parity answer of the writer swapped into the box (no lone change owed or queued: it waits for them). The
   base becomes the box as read now (kBlsRebase); unreadable, no base is kept (kBlsNoBase: the kept record is not the box - a later lone
   change has no base and is logged, and the writer's record is laid again); kBlsSkip: this game writes the box, or a writer change of its
   own waits on the journal */
const int kBlsSkip = 0, kBlsRebase = 1, kBlsNoBase = 2;
inline int BoxLoneSwapDo(int roleMine, int latestHave, int parked, int read)
{
    if (roleMine == 1 || latestHave != 0 || parked != 0) return kBlsSkip;
    return (read != 0) ? kBlsRebase : kBlsNoBase;
}

/* ---- THE BOX CHANGES A SAVE HOLDS UNRESOLVED (kBoxOwedFile, beside the save) ----
   A save can hold this game's change of a player's box on the character while the box's stored record may not hold it: a change this
   game wrote and has no answer for, or has not written yet (the journal, a parked change), an ask of a change handed to another writer
   not sent or not answered, an undo on a character not applied yet. Each is an owed row written beside that save, and the next load of
   that save settles it by the ids the change already has (THE BOX'S LEDGER): the newest of this game's writes of it the stored record's
   ledger holds gives the change left after it; each part left is then stored when its ask's id is there, not stored only when the
   ledger is of the very line the row names and every id that could hold the part is absent from it and above the slot's floor (an ask's
   id once the grace for an ask still on its way is over), and unsure otherwise: a seed's new line, a record with no ledger, an id the
   cap left out, a doubt. Nothing is settled from the box's stack counts. Not stored: undone exactly (a take's units leave the character,
   a put is made again); unsure: a take is left on the character and a put is made again - at worst a copy too many, never a loss -
   counted and logged. decided: an undo the game had already decided while its character was not loaded - done as it is.
   who: the characters that took part, by their save-stable ids (hovrec::CharWhere) - a uid names nothing after a load; a row is undone
   only on those characters. */
const char* const kBoxOwedFile = "multiplayer.boxowed";
const unsigned int kBoxOwedMarker = 0x574F4A42u;   /* 'BJOW' */
const unsigned int kBoxOwedFormat = 3u;      /* T-1346: 3 - each part carries its origins (BoxJrnDelta::from); 2 is still read (no origins) */
const unsigned int kBoxOwedFormatOld = 2u;
const unsigned int kBoxOwedMaxRows = 1024u, kBoxOwedMaxWho = 64u, kBoxOwedMaxIds = 64u, kBoxOwedMaxDeltas = 4096u, kBoxOwedMaxStr = 1024u;
struct BoxOwedWho { std::string where; std::string section; };
struct BoxOwedRow
{
    std::string id, key;                              /* the box's record id and key */
    float pos[3];                                     /* where the box was read (0,0,0 unknown) */
    std::vector<BoxOwedWho> who;
    int slot;                                         /* the ledger slot this game's ids are recorded under (-1 unknown) */
    unsigned long long line;                          /* the ledger line those ids go to (0 unknown: an absent id reads unsure) */
    int decided;                                      /* 1 = an undo already decided (ifNone): done as it is */
    int oldForm;                                      /* T-1346: 1 = read from a format-2 file (its puts have no origins: the who rule, once) */
    std::vector<unsigned long long> ids;              /* this game's writes that may hold the change, oldest first - the last may be the id
                                                         the save sealed for the box as it stood (BoxSeal), no write of it sent yet */
    std::vector<std::vector<BoxJrnDelta> > ifStored;  /* by ids: the change left on the character when that write is the newest stored */
    std::vector<BoxJrnDelta> ifNone;                  /* the change left when none of them is (each part with its ask's id, 0 none) */
    BoxOwedRow() : slot(-1), line(0ULL), decided(0), oldForm(0) { pos[0] = 0; pos[1] = 0; pos[2] = 0; }
};
/* an unsure change's row beside a save (BoxJrnUnsureParts on each of its lists): its takes never undone or asked at the load, its puts
   kept. The count dropped */
inline int BoxOwedRowUnsure(BoxOwedRow* r)
{
    if (r == 0) return 0;
    int n = BoxJrnUnsureParts(&r->ifNone);
    for (size_t g = 0; g < r->ifStored.size(); ++g) n += BoxJrnUnsureParts(&r->ifStored[g]);
    return n;
}
/* a journal's change (its state and the box as this game last had it) as an owed row: its writes - waiting, and those answered not
   stored whose echo may still come - oldest first, each by its id with the change left when it is the newest stored; then the change
   not written yet, under the id the save sealed for the box as it stands (pendId, BoxSeal; 0 none), with nothing left. 1 = made; 0 = no base, an item cannot be
   encoded, or a write with no id (that row could never be settled) */
inline int BoxOwedFromPark(const BoxJrnState& s, const std::vector<cooppar::ParityItem>& latest, unsigned long long pendId, BoxOwedRow* r,
                           const std::vector<BoxJrnLedRow>* led = 0, long long* dropped = 0)
{
    if (r == 0) return 0;
    r->ids.clear(); r->ifStored.clear(); r->ifNone.clear();
    if (BoxJrnPlan(s, latest, &r->ifNone) == 0) return 0;
    if (led != 0) (void)BoxJrnOriginSplit(&r->ifNone, *led, dropped);   /* T-1346: a put keeps only its characters' units, with them */
    std::vector<const BoxJrnWrite*> ws;
    for (int pass = 0; pass < 2; ++pass)
    {
        const std::vector<BoxJrnWrite>& v = (pass == 0) ? s.waiting : s.done;
        for (size_t i = 0; i < v.size(); ++i)
        {
            size_t at = ws.size();
            while (at > 0 && ws[at - 1]->gen > v[i].gen) --at;
            ws.insert(ws.begin() + (long)at, &v[i]);
        }
    }
    for (size_t i = 0; i < ws.size(); ++i)
    {
        std::vector<BoxJrnDelta> left;
        if (ws[i]->chg == 0ULL || BoxJrnDiffAll(ws[i]->items, latest, &left, 0) == 0) { r->ids.clear(); r->ifStored.clear(); r->ifNone.clear(); return 0; }
        if (led != 0) (void)BoxJrnOriginSplit(&left, BoxJrnLedAfter(*led, ws[i]->at), 0);   /* the rows after that write's read */
        r->ids.push_back(ws[i]->chg);
        r->ifStored.push_back(left);
    }
    if (pendId != 0ULL) { r->ids.push_back(pendId); r->ifStored.push_back(std::vector<BoxJrnDelta>()); }
    return 1;
}
/* which parked change a save holds as an owed row: this game's own (it is laid again as the writer) with a write of it still waiting (one
   with none was undone on the character before the save: BoxJrnParkSaveUndo), and every change handed to another writer as asks (after a
   quit those asks are never sent: the stored record settles it) */
inline int BoxOwedParkRow(int act, int writesWaiting)
{
    if (act == kRbHandOver) return 1;
    return (act == kRbReapply && writesWaiting != 0) ? 1 : 0;
}
/* the box's journal at a save (this game the writer): its change against its base as an owed row (BoxOwedFromPark). 1 = made; 0 = no
   change, no base, or a row that cannot be made */
inline int BoxOwedFromJournal(const BoxJrnState& s, int latestHave, const std::vector<cooppar::ParityItem>& latest, unsigned long long pendId, BoxOwedRow* r,
                              const std::vector<BoxJrnLedRow>* led = 0, long long* dropped = 0)
{
    if (latestHave == 0 || s.open == 0 || r == 0) return 0;
    if (BoxOwedFromPark(s, latest, pendId, r, led, dropped) == 0) return 0;
    return r->ifNone.empty() ? 0 : 1;
}
/* A SAVE SEALS THE ID ITS ROW NAMES. A row names the change not written yet under one id, with nothing left when that id is stored; the
   box may change again before any write (the link down, a write skipped as unchanged), so the save seals that id with the box as it
   stood (latest) and the id it was reserved as is released - a change after the save takes a new id. A write carries a seal's id
   exactly only when it writes the box as it stood at that save (the save's change is then all of the record's), and as doubt otherwise
   (BoxSealCarry); a doubt stays doubt. A seal leaves once the kept record's ledger carries its id (its line holds it from then on); at
   kBoxSealMax the oldest leaves, carried as doubt. Never written, the id reads absent: the change is not stored. */
struct BoxSeal { unsigned long long id; std::vector<cooppar::ParityItem> items; BoxSeal() : id(0ULL) {} };
const unsigned int kBoxSealMax = 8u;
/* 1 = the two contents are the same box (no part between them) */
inline int BoxSealSame(const std::vector<cooppar::ParityItem>& a, const std::vector<cooppar::ParityItem>& b)
{
    std::vector<BoxJrnDelta> d;
    return (BoxJrnDiffAll(a, b, &d, 0) != 0 && d.empty()) ? 1 : 0;
}
/* the id a seal holds for the box as it stands (latest) that a save may name again; 0 none. Never an id the kept record's ledger
   already carries (keptHave / kept; slot: this game's ledger slot) or one a write still waiting carries as doubt (add): such an id is
   settled, or doubt for good (a doubt stays doubt), so a later change of the same contents named by it would read as unsure at its load
   and its puts be made again on top of the stored ones. The save takes a new id instead (the one reserved at the change's mark) */
inline unsigned long long BoxSealMatch(const std::vector<BoxSeal>& seals, const std::vector<cooppar::ParityItem>& latest, int keptHave,
                                       const BoxLedger& kept, int slot, const std::vector<BoxLedgerEntry>& add)
{
    for (size_t i = seals.size(); i-- > 0;)
    {
        if (BoxSealSame(seals[i].items, latest) == 0) continue;
        const unsigned long long id = seals[i].id;
        if (keptHave != 0 && kept.line != 0ULL && slot >= 0 && BoxLedgerFind(kept, slot, id) != kBlAbsent) continue;
        int doubt = 0;
        for (size_t j = 0; j < add.size(); ++j)
            if (add[j].slot == slot && BlId(add[j].id) == id && (add[j].id & kBlDoubt) != 0) doubt = 1;
        if (doubt == 0) return id;
    }
    return 0ULL;
}
/* id sealed with the box as it stood at the save (items). 1 = a new seal; 0 = already sealed, or no id. At the cap the oldest seal leaves
   into *gone (its id is carried as doubt) */
inline int BoxSealAdd(std::vector<BoxSeal>* seals, unsigned long long id, const std::vector<cooppar::ParityItem>& items, std::vector<unsigned long long>* gone)
{
    if (seals == 0 || BlId(id) == 0ULL) return 0;
    for (size_t i = 0; i < seals->size(); ++i) if ((*seals)[i].id == BlId(id)) return 0;
    while (seals->size() >= kBoxSealMax) { if (gone != 0) gone->push_back(seals->front().id); seals->erase(seals->begin()); }
    BoxSeal n; n.id = BlId(id); n.items = items;
    seals->push_back(n);
    return 1;
}
/* id into the write's entries as doubt (an exact entry of it is taken back) */
inline void BoxSealDoubt(std::vector<BoxLedgerEntry>* add, int slot, unsigned long long id)
{
    if (add == 0 || slot < 0 || BlId(id) == 0ULL) return;
    (void)BoxLedgerEntryDrop(add, slot, id);
    (void)BoxLedgerEntrySet(add, slot, BlId(id) | kBlDoubt);
}
/* THE SEALS A WRITE CARRIES (written: the box the write carries; slot: this game's ledger slot; keptHave / kept: the kept record's
   ledger). A seal the kept ledger carries leaves (its entry too: that line holds it as it is). Every other is in the write's entries -
   exact when the write is the box as it stood at its save, doubt otherwise; an entry already doubt stays doubt. */
inline void BoxSealCarry(std::vector<BoxSeal>* seals, const std::vector<cooppar::ParityItem>& written, int keptHave, const BoxLedger& kept, int slot,
                         std::vector<BoxLedgerEntry>* add)
{
    if (seals == 0 || add == 0 || slot < 0) return;
    size_t k = 0;
    for (size_t i = 0; i < seals->size(); ++i)
    {
        const unsigned long long id = (*seals)[i].id;
        if (keptHave != 0 && kept.line != 0ULL && BoxLedgerFind(kept, slot, id) != kBlAbsent) { (void)BoxLedgerEntryDrop(add, slot, id); continue; }
        int doubtNow = 0;
        for (size_t j = 0; j < add->size(); ++j)
            if ((*add)[j].slot == slot && BlId((*add)[j].id) == id && ((*add)[j].id & kBlDoubt) != 0) doubtNow = 1;
        if (doubtNow == 0)
        {
            if (BoxSealSame((*seals)[i].items, written) != 0) (void)BoxLedgerEntrySet(add, slot, id);
            else BoxSealDoubt(add, slot, id);
        }
        if (k != i) (*seals)[k] = (*seals)[i];
        ++k;
    }
    seals->resize(k);
}
/* a part's ask signature: everything that names it but its quantity, so an ask of the same part handed over later (with more or fewer
   units) carries the id a save already holds. "" = an item that cannot be encoded */
inline std::string BoxJrnAskSig(const BoxJrnDelta& d)
{
    std::string k;
    if (BoxJrnKey(d.row, d.inPack == 0 ? 1 : 0, &k) == 0) return std::string();
    char n[96];
    std::sprintf(n, "\x01%d\x01%d,%d\x01%d\x01%d,%d\x01", d.dir, d.row.x, d.row.y, d.inPack, d.packX, d.packY);
    return k + n + d.row.section + "\x01" + d.packSection + "\x01" + d.packSid;
}
/* each part with no ask id takes its signature's (*idOf, one per box's change), a new one (BoxChangeIdNext) when it has none */
inline void BoxAskIdsAssign(std::map<std::string, unsigned long long>* idOf, std::vector<BoxJrnDelta>* d, unsigned long long* last, unsigned long long nowMs)
{
    if (idOf == 0 || d == 0) return;
    for (size_t i = 0; i < d->size(); ++i)
    {
        if ((*d)[i].askId != 0ULL) continue;
        const std::string sig = BoxJrnAskSig((*d)[i]);
        if (sig.empty()) continue;
        std::map<std::string, unsigned long long>::const_iterator f = idOf->find(sig);
        if (f != idOf->end()) { (*d)[i].askId = f->second; continue; }
        const unsigned long long id = BoxChangeIdNext(last, nowMs);
        (*idOf)[sig] = id;
        (*d)[i].askId = id;
    }
}
/* a row's characters at the load (named: its save-stable ids; mapped: those loaded now; waited: the row's wait for them is over):
   kWhoGo - undo on the mapped ones; kWhoWait - wait for the others; kWhoDrop - none of its own characters (never another character):
   dropped, counted and logged */
const int kWhoWait = 0, kWhoGo = 1, kWhoDrop = 2;
inline int BoxOwedWhoUse(int named, int mapped, int waited)
{
    if (named <= 0) return kWhoDrop;
    if (mapped >= named) return kWhoGo;
    if (waited == 0) return kWhoWait;
    return (mapped > 0) ? kWhoGo : kWhoDrop;
}
/* THE ROW SETTLED BY THE STORED RECORD'S LEDGER (ledHave 0: no record known, or one without a ledger; graceOver: an ask of this game
   still on its way would have been served by now). *left: the parts of the change left on the character; *how, by part: kOpStored (the
   record holds it), kOpUndo (it does not: undone exactly), kOpUnsure (cannot be known). 1 = settled; 0 = wait (a part's ask may still be
   served) */
const int kOpStored = 0, kOpUndo = 1, kOpUnsure = 2;
inline int BoxOwedResolve(const BoxOwedRow& r, int ledHave, const BoxLedger& led, int graceOver, std::vector<BoxJrnDelta>* left, std::vector<int>* how)
{
    if (left == 0 || how == 0) return 0;
    left->clear(); how->clear();
    if (r.decided != 0) { *left = r.ifNone; how->assign(left->size(), kOpUndo); return 1; }
    const int have = (ledHave != 0 && led.line != 0ULL) ? 1 : 0;
    const unsigned long long fl = (have != 0) ? BoxLedgerFloor(led, r.slot) : 0ULL;
    int sure = (have != 0 && r.slot >= 0 && r.line != 0ULL && led.line == r.line && (led.flags & kBlFlagCapped) == 0) ? 1 : 0;
    int found = -1, doubt = 0;
    for (size_t i = r.ids.size(); i-- > 0;)
    {
        const int f = (have != 0) ? BoxLedgerFind(led, r.slot, r.ids[i]) : kBlAbsent;
        if (f == kBlExact) { found = (int)i; break; }
        if (f == kBlDoubtful) doubt = 1;
        if (BlId(r.ids[i]) <= fl) sure = 0;
    }
    const std::vector<BoxJrnDelta>& d = (found >= 0 && (size_t)found < r.ifStored.size()) ? r.ifStored[(size_t)found] : r.ifNone;
    int wait = 0;
    for (size_t k = 0; k < d.size(); ++k)
    {
        const unsigned long long a = d[k].askId;
        const int fa = (have != 0 && a != 0ULL) ? BoxLedgerFind(led, r.slot, a) : kBlAbsent;
        int o = kOpUndo;
        if (fa == kBlExact) o = kOpStored;
        else if (fa == kBlDoubtful || doubt != 0 || sure == 0 || (a == 0ULL && r.ids.empty()) || (a != 0ULL && BlId(a) <= fl)) o = kOpUnsure;
        else if (a != 0ULL && graceOver == 0) wait = 1;
        left->push_back(d[k]);
        how->push_back(o);
    }
    if (wait != 0) { left->clear(); how->clear(); return 0; }
    return 1;
}
/* what a settled part does on the character (coopbrec::BoxJrnEnding's act): not stored - as an unsent ask's ending; unsure - a take
   nothing, a put made again; stored - nothing */
inline int BoxOwedAct(int dir, int how)
{
    if (how == kOpUndo) return BoxJrnEnding(dir, kBjaUnsent);
    if (how == kOpUnsure) return (dir == kBjPut) ? kBjDoRemake : kBjDoNothing;
    return kBjDoNothing;
}
/* does the stored record (rec: the record the row was settled against) show this put? Its item at the put's cell - the same item, at least
   as many units as the box held there at the save. A take, or a part inside a pack, is never judged from the contents: 0 */
inline int BoxOwedRecordShows(const BoxJrnDelta& d, const std::vector<cooppar::ParityItem>& rec)
{
    if (d.dir != kBjPut || d.inPack != 0) return 0;
    std::string want, have;
    if (BoxJrnIdentity(d.row, &want) == 0) return 0;
    for (size_t i = 0; i < rec.size(); ++i)
    {
        const cooppar::ParityItem& r = rec[i];
        if (r.section != d.row.section || r.x != d.row.x || r.y != d.row.y || r.quantity < d.row.quantity) continue;
        if (BoxJrnIdentity(r, &have) != 0 && have == want) return 1;
    }
    return 0;
}
/* UNSURE IS JUDGED PER PART. A row reads unsure as a whole when its id is doubt (a later write of the box differed from the box at the
   save) - but only some parts may differ. Each unsure put the stored record shows at its cell (BoxOwedRecordShows) is stored: the box
   holds it, so it is not made again on the character; an unsure put the record does not show is still made again, a take still left on
   the character (never taken back on a guess). The count made stored */
inline int BoxOwedByPart(const std::vector<BoxJrnDelta>& left, std::vector<int>* how, const std::vector<cooppar::ParityItem>& rec)
{
    if (how == 0 || how->size() != left.size()) return 0;
    int n = 0;
    for (size_t k = 0; k < left.size(); ++k)
        if ((*how)[k] == kOpUnsure && BoxOwedRecordShows(left[k], rec) != 0) { (*how)[k] = kOpStored; ++n; }
    return n;
}
inline void BoxOwedPutF(std::vector<char>* b, float f) { unsigned int u = 0; std::memcpy(&u, &f, 4); BrPutU32(b, u); }
inline bool BoxOwedPutDeltas(std::vector<char>* b, const std::vector<BoxJrnDelta>& d)
{
    if (d.size() > kBoxOwedMaxDeltas) return false;
    BrPutU32(b, (unsigned int)d.size());
    for (size_t k = 0; k < d.size(); ++k)
    {
        if (d[k].packSection.size() > kBoxOwedMaxStr || d[k].packSid.size() > kBoxOwedMaxStr) return false;
        cooppar::ParityBox m;
        m.status = cooppar::kParityStatusContents; m.key = "d"; m.items.push_back(d[k].row); m.digest = cooppar::ParityDigestOf(m.items);
        std::vector<char> body;
        if (!cooppar::EncodeParityBox(&body, m)) return false;
        BrPutU64(b, d[k].askId);
        BrPutU32(b, (unsigned int)d[k].dir); BrPutU32(b, (unsigned int)d[k].quantity); BrPutU32(b, (unsigned int)d[k].inPack);
        BrPutStr(b, d[k].packSection); BrPutU32(b, (unsigned int)d[k].packX); BrPutU32(b, (unsigned int)d[k].packY); BrPutStr(b, d[k].packSid);
        BrPutU32(b, (unsigned int)body.size());
        b->insert(b->end(), body.begin(), body.end());
        const size_t nf = (d[k].from.size() > kBoxOwedMaxWho) ? (size_t)kBoxOwedMaxWho : d[k].from.size();   /* fold 1: the newest (BoxJrnFromCap first) */
        BrPutU32(b, (unsigned int)nf);   /* format 3: the part's origins */
        for (size_t f = 0; f < nf; ++f)
        {
            if (d[k].from[f].where.size() > kBoxOwedMaxStr || d[k].from[f].section.size() > kBoxOwedMaxStr || d[k].from[f].units < 0) return false;
            BrPutStr(b, d[k].from[f].where); BrPutStr(b, d[k].from[f].section); BrPutU32(b, (unsigned int)d[k].from[f].units);
        }
    }
    return true;
}
inline bool BoxOwedGetDeltas(const char* p, size_t size, size_t* off, std::vector<BoxJrnDelta>* out, unsigned int format = kBoxOwedFormat)
{
    unsigned int n = 0;
    if (!BrGet4(p, size, off, &n) || n > kBoxOwedMaxDeltas) return false;
    out->clear();
    for (unsigned int k = 0; k < n; ++k)
    {
        BoxJrnDelta d;
        unsigned int dir = 0, q = 0, ip = 0, px = 0, py = 0, len = 0;
        if (!BrGet8(p, size, off, &d.askId) || !BrGet4(p, size, off, &dir) || !BrGet4(p, size, off, &q) || !BrGet4(p, size, off, &ip)
            || !BrGetStr(p, size, off, kBoxOwedMaxStr, &d.packSection) || !BrGet4(p, size, off, &px) || !BrGet4(p, size, off, &py)
            || !BrGetStr(p, size, off, kBoxOwedMaxStr, &d.packSid) || !BrGet4(p, size, off, &len))
            return false;
        if ((dir != (unsigned int)kBjTake && dir != (unsigned int)kBjPut) || ip > 1u || len > size - *off) return false;
        cooppar::ParityBox m;
        if (cooppar::DecodeParityBox(p + *off, len, &m) != cooppar::kParityDecodeOk || m.items.size() != 1) return false;
        *off += len;
        d.dir = (int)dir; d.quantity = (int)q; d.inPack = (int)ip; d.packX = (int)px; d.packY = (int)py; d.row = m.items[0];
        if (format >= 3u)
        {
            unsigned int nf = 0;
            if (!BrGet4(p, size, off, &nf) || nf > kBoxOwedMaxWho) return false;
            for (unsigned int f = 0; f < nf; ++f)
            {
                BoxJrnFrom o;
                unsigned int u = 0;
                if (!BrGetStr(p, size, off, kBoxOwedMaxStr, &o.where) || !BrGetStr(p, size, off, kBoxOwedMaxStr, &o.section) || !BrGet4(p, size, off, &u)
                    || u > 0x7FFFFFFFu) return false;
                o.units = (int)u;
                d.from.push_back(o);
            }
        }
        out->push_back(d);
    }
    return true;
}
/* marker | format | u32 rows | per row: str id | str key | 3 x f32 pos | u32 n | n x (str where | str section) | u32 slot | u64 line |
   u32 decided | u32 g | g x (u64 id | deltas) | deltas (ifNone); deltas: u32 n | n x (u64 ask id | u32 dir | u32 quantity | u32 inPack |
   str packSection | u32 packX | u32 packY | str packSid | u32 len | the item as a one-item PARITY_BOX | u32 nf | nf x (str where |
   str section | u32 units) - its origins, format 3 only). false = nothing usable (a cap passed, an item not encodable) */
inline bool EncodeBoxOwed(const std::vector<BoxOwedRow>& rows, std::vector<char>* out)
{
    if (out == 0) return false;
    out->clear();
    if (rows.size() > kBoxOwedMaxRows) return false;
    std::vector<char> b;
    BrPutU32(&b, kBoxOwedMarker); BrPutU32(&b, kBoxOwedFormat); BrPutU32(&b, (unsigned int)rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const BoxOwedRow& r = rows[i];
        if (r.id.size() > kBoxOwedMaxStr || r.key.size() > kBoxOwedMaxStr || r.who.size() > kBoxOwedMaxWho || r.ids.size() > kBoxOwedMaxIds
            || r.ifStored.size() != r.ids.size()) return false;
        BrPutStr(&b, r.id); BrPutStr(&b, r.key);
        BoxOwedPutF(&b, r.pos[0]); BoxOwedPutF(&b, r.pos[1]); BoxOwedPutF(&b, r.pos[2]);
        BrPutU32(&b, (unsigned int)r.who.size());
        for (size_t w = 0; w < r.who.size(); ++w)
        {
            if (r.who[w].where.size() > kBoxOwedMaxStr || r.who[w].section.size() > kBoxOwedMaxStr) return false;
            BrPutStr(&b, r.who[w].where); BrPutStr(&b, r.who[w].section);
        }
        BrPutU32(&b, (unsigned int)r.slot); BrPutU64(&b, r.line); BrPutU32(&b, r.decided != 0 ? 1u : 0u);
        BrPutU32(&b, (unsigned int)r.ids.size());
        for (size_t g = 0; g < r.ids.size(); ++g)
        {
            BrPutU64(&b, r.ids[g]);
            if (!BoxOwedPutDeltas(&b, r.ifStored[g])) return false;
        }
        if (!BoxOwedPutDeltas(&b, r.ifNone)) return false;
    }
    out->swap(b);
    return true;
}
/* 1 = *out holds the rows; 0 = not a file of this form (nothing kept). Format 2 is read too: its rows are oldForm, their parts with no
   origins */
inline int DecodeBoxOwed(const char* p, size_t size, std::vector<BoxOwedRow>* out)
{
    if (out == 0) return 0;
    out->clear();
    if (p == 0) return 0;
    size_t off = 0;
    unsigned int mk = 0, fm = 0, n = 0;
    if (!BrGet4(p, size, &off, &mk) || mk != kBoxOwedMarker || !BrGet4(p, size, &off, &fm) || (fm != kBoxOwedFormat && fm != kBoxOwedFormatOld)
        || !BrGet4(p, size, &off, &n) || n > kBoxOwedMaxRows) return 0;
    std::vector<BoxOwedRow> rows;
    for (unsigned int i = 0; i < n; ++i)
    {
        BoxOwedRow r;
        unsigned int pu[3] = { 0, 0, 0 }, nw = 0, ng = 0, sl = 0, dc = 0;
        if (!BrGetStr(p, size, &off, kBoxOwedMaxStr, &r.id) || !BrGetStr(p, size, &off, kBoxOwedMaxStr, &r.key)
            || !BrGet4(p, size, &off, &pu[0]) || !BrGet4(p, size, &off, &pu[1]) || !BrGet4(p, size, &off, &pu[2]) || !BrGet4(p, size, &off, &nw)
            || nw > kBoxOwedMaxWho) return 0;
        for (int k = 0; k < 3; ++k) std::memcpy(&r.pos[k], &pu[k], 4);
        for (unsigned int w = 0; w < nw; ++w)
        {
            BoxOwedWho o;
            if (!BrGetStr(p, size, &off, kBoxOwedMaxStr, &o.where) || !BrGetStr(p, size, &off, kBoxOwedMaxStr, &o.section)) return 0;
            r.who.push_back(o);
        }
        if (!BrGet4(p, size, &off, &sl) || !BrGet8(p, size, &off, &r.line) || !BrGet4(p, size, &off, &dc) || dc > 1u || !BrGet4(p, size, &off, &ng)
            || ng > kBoxOwedMaxIds) return 0;
        r.slot = (int)sl; r.decided = (int)dc; r.oldForm = (fm == kBoxOwedFormatOld) ? 1 : 0;
        for (unsigned int g = 0; g < ng; ++g)
        {
            unsigned long long id = 0ULL;
            std::vector<BoxJrnDelta> d;
            if (!BrGet8(p, size, &off, &id) || !BoxOwedGetDeltas(p, size, &off, &d, fm)) return 0;
            r.ids.push_back(id);
            r.ifStored.push_back(d);
        }
        if (!BoxOwedGetDeltas(p, size, &off, &r.ifNone, fm)) return 0;
        rows.push_back(r);
    }
    if (off != size) return 0;
    out->swap(rows);
    return 1;
}
/* 1 = the file beside a save is that save's: written (fileFt, FILETIME) at or after its quick.save (saveFt); 0 = none, or an earlier
   save's left behind */
inline int BoxOwedFileCurrent(unsigned long long fileFt, unsigned long long saveFt)
{
    return (fileFt != 0ULL && saveFt != 0ULL && fileFt >= saveFt) ? 1 : 0;
}
/* THE COPY IN THE RECORDS STORE, by the save's folder and name: written at the save's request and again as its saveGame pre-hook notes
   its rows (before anything of the save is written), replaced by every request of that save, and removed once the file beside the save
   is written - so a game that ends between the save
   and that file (a crash) still has its rows. It carries the request's time (reqFt, FILETIME): the copy is that save's when the save's
   quick.save was written at or after it (a later request of the save would have replaced it). marker 'BJOC' | u32 lo | u32 hi | the
   rows' bytes (none: no rows) */
const unsigned int kBoxOwedCopyMarker = 0x434F4A42u;   /* 'BJOC' */
inline std::string EncodeBoxOwedCopy(unsigned long long reqFt, const std::string& rows)
{
    std::vector<char> b;
    BrPutU32(&b, kBoxOwedCopyMarker); BrPutU32(&b, (unsigned int)(reqFt & 0xFFFFFFFFULL)); BrPutU32(&b, (unsigned int)(reqFt >> 32));
    std::string t(b.begin(), b.end());
    t += rows;
    return t;
}
inline int DecodeBoxOwedCopy(const char* p, size_t size, unsigned long long* reqFt, std::string* rows)
{
    size_t off = 0;
    unsigned int mk = 0, lo = 0, hi = 0;
    if (p == 0 || !BrGet4(p, size, &off, &mk) || mk != kBoxOwedCopyMarker || !BrGet4(p, size, &off, &lo) || !BrGet4(p, size, &off, &hi)) return 0;
    *reqFt = ((unsigned long long)hi << 32) | (unsigned long long)lo;
    rows->assign(p + off, size - off);
    return 1;
}
/* which file a loading save's rows come from: the file beside it when current, else the copy of its request when the save landed after
   that request, else none */
const int kOwUseNone = 0, kOwUseBeside = 1, kOwUseCopy = 2;
inline int BoxOwedChoose(unsigned long long besideFt, unsigned long long saveFt, int copyHave, unsigned long long copyReqFt)
{
    if (BoxOwedFileCurrent(besideFt, saveFt) != 0) return kOwUseBeside;
    if (copyHave != 0 && saveFt != 0ULL && copyReqFt != 0ULL && copyReqFt <= saveFt) return kOwUseCopy;
    return kOwUseNone;
}
/* T-1280 fold 1c (N1): a landed save whose two owed files were both held keeps its rows in memory (memHave, with its request's time).
   At a load of that save they answer ahead of the copy - which then holds an EARLIER save's rows - unless a file beside is current
   (written after the quick.save: a later save's own). Requested after the quick.save: not that save's. Pure. */
const int kOwUseMemory = 3;
inline int BoxOwedChooseMem(int use, int memHave, unsigned long long memReqFt, unsigned long long saveFt)
{
    if (use == kOwUseBeside || memHave == 0 || saveFt == 0ULL || memReqFt == 0ULL || memReqFt > saveFt) return use;
    return kOwUseMemory;
}
/* the copy's key text: the save's folder as a full path, lower case (one save, however its folder was spelt) */
inline std::string BoxOwedCopyKey(const std::string& fullDir)
{
    std::string low = fullDir;
    for (size_t i = 0; i < low.size(); ++i)
    {
        const char c = low[i];
        if (c >= 'A' && c <= 'Z') low[i] = (char)(c - 'A' + 'a');
        else if (c == '/') low[i] = '\\';
    }
    while (low.size() > 3 && low[low.size() - 1] == '\\') low.erase(low.size() - 1);
    return low;
}
/* EACH WAITING SAVE'S ROWS: taken at its request (the notes so far, *n0), noted at each saveGame pre-hook under the next number (the
   state that save is written with), and at the landing the first note after its request not claimed by an earlier save - two saves
   waiting at once never share one note; none noted since its request: its request's rows stand. 1 = *bytes is the note */
struct BoxOwedGuard { std::map<long long, std::string> hist; long long n; BoxOwedGuard() : n(0) {} };
inline long long BoxOwedGuardAt(const BoxOwedGuard& g) { return g.n; }
inline void BoxOwedGuardNote(BoxOwedGuard* g, const std::string& bytes, size_t cap)
{
    ++g->n;
    g->hist[g->n] = bytes;
    while (g->hist.size() > cap) g->hist.erase(g->hist.begin());
}
/* the note a save waiting since n0 would claim now, without claiming it (its copy in the records store). 1 = *n / *bytes are it */
inline int BoxOwedGuardPeek(const BoxOwedGuard& g, long long n0, long long* n, std::string* bytes)
{
    std::map<long long, std::string>::const_iterator h = g.hist.upper_bound(n0);
    if (h == g.hist.end()) return 0;
    *n = h->first; *bytes = h->second;
    return 1;
}
inline int BoxOwedGuardClaim(BoxOwedGuard* g, long long n0, std::string* bytes)
{
    std::map<long long, std::string>::iterator h = g->hist.upper_bound(n0);
    if (h == g->hist.end()) return 0;
    bytes->swap(h->second);
    g->hist.erase(h);
    return 1;
}
/* THE LOADING SAVE'S ROWS: armed at the load's prepare, bound at the load call's end to the world it made (the world generation moves
   inside the engine's load); a load that made no world drops them. Taken only by the world they are bound to. */
struct BoxOwedArm { int armed; long gen; BoxOwedArm() : armed(0), gen(-1) {} };   /* gen -1: the load call still running */
inline void BoxOwedArmAtPrepare(BoxOwedArm* a) { a->armed = 1; a->gen = -1; }
/* 1 = dropped (the load made no world) */
inline int BoxOwedArmAtLoadEnd(BoxOwedArm* a, long genAtPrepare, long genNow)
{
    if (a->armed == 0 || a->gen != -1) return 0;
    if (genNow == genAtPrepare) { a->armed = 0; return 1; }
    a->gen = genNow;
    return 0;
}
/* 1 = still to be taken by world worldGen (a save written before the take carries them) */
inline int BoxOwedArmBound(const BoxOwedArm& a, long worldGen) { return (a.armed != 0 && a.gen != -1 && a.gen == worldGen) ? 1 : 0; }
/* 1 = world worldGen takes them now (then disarmed); rows bound to another world are dropped */
inline int BoxOwedArmTake(BoxOwedArm* a, long worldGen)
{
    if (a->armed == 0 || a->gen == -1) return 0;
    const int take = (a->gen == worldGen) ? 1 : 0;
    a->armed = 0; a->gen = -1;
    return take;
}

/* T-1346 TEST-ONLY (boxburst, read-T2396): 1 = boxburst's armed cut fires now. armedAt is the drain number when the steps ran (the
   steps run in the command channel's call, after that frame's drain); drainNow the number of the drain that has just ended. The cut
   waits for the first drain that started after the steps - the one that carries their moves - and fires at its end. */
inline int BoxBurstCutDue(int armed, unsigned int armedAt, unsigned int drainNow) { return (armed != 0 && drainNow != armedAt) ? 1 : 0; }

/* ---- A BOX WHOSE CONTENTS COULD NOT BE READ WHOLE ----
   A read of a box fails whole when one item or section of it does not read. What the read was for stays owed: the box's record write (its
   mark), its push to the other games, and on the asking game the contents it asked for.
   THE WRITER reads it again at its next looks (the box scan and the zone poll, about one a second) up to kBuQuickTries failed reads in a row.
   After those it is read on an event: its contents changed, its area is saved, or a read of it for something else went well (another
   game's ask reads it in any case). Most of what makes a box unreadable ends with no event (memory that did not read for a moment, a
   base record or a pack that reads again), so the waiting boxes also take turns: every kBuTurnPolls zone polls ONE of them is read once
   more, in key order and round again (BoxUnreadTurn). A box alone in waiting is read within about kBuTurnPolls seconds of being readable,
   and however many wait, the turns read one box each. The area's save tries the record and the push once more. All this is for a box no
   player owns: a player's box keeps nothing owed after a failed read (BoxNobodys), only the writer's look waits for it too. */
const int kBuQuickTries = 5;
/* 1 = read it now. tries: failed reads in a row (0 = none); sameOwed 0: they belong to an earlier owed change; event: one of the events
   above, or its turn, since the last failed read; areaSave: the area's save reads its owed boxes now */
inline int BoxUnreadReads(int tries, int sameOwed, int event, int areaSave)
{
    if (tries <= 0 || sameOwed == 0 || event != 0 || areaSave != 0) return 1;
    return tries < kBuQuickTries ? 1 : 0;
}
/* the failed reads in a row after one more failed */
inline int BoxUnreadTriesAfter(int tries, int sameOwed)
{
    const int had = (sameOwed != 0 && tries > 0) ? tries : 0;
    return had < kBuQuickTries ? had + 1 : kBuQuickTries;
}
/* THE WRITER'S LOOK. About once a second this game reads again each loaded box it wrote (BoxJrnReadAgain), so a hand-over names the box as
   it is. 1 = this look does not read the box: it could not be read, and either its owed write (marked) does the reading, or, with nothing
   owed, its quick tries are used up and it waits for an event or its turn like a write. sameOwed 0: the failed reads belong to an
   earlier owed change */
inline int BoxUnreadLookWaits(int tries, int marked, int sameOwed, int go)
{
    if (tries <= 0 || sameOwed == 0) return 0;
    if (marked != 0) return 1;
    return BoxUnreadReads(tries, 1, go, 0) == 0 ? 1 : 0;
}
/* 1 = a box no player owns. A PLAYER'S BOX KEEPS NOTHING OWED after a failed read (its write, a push, the write a notice owes): while its
   owner is away another game writes it, with a copy that may be older, and a write made later on the game's own account would put that copy
   above the owner's items. idPlayers: its record's id is a player's box's; recOwner: the owner's slot its kept record names (-1 none);
   liveNone 1: the box itself reads as nobody's now (0: a player's, a shared one, or it could not be read) */
inline int BoxNobodys(int idPlayers, int recOwner, int liveNone) { return (idPlayers == 0 && recOwner < 0 && liveNone != 0) ? 1 : 0; }
/* WHAT A READ OF A BOX FOR ITS RECORD GOT. A crafting bench's record holds its contents and its work (progress, partly used input amounts).
   A read that has the contents and not the work still stands: the items go out at once, with the work last known (BoxWorkLastKnown).
   Held back, they would be known to no game but this one, and if it left then, the next writer would write the bench without them.
   contentsRead: 1 read whole; workRead: 1 read, 0 not a crafting bench, -1 it could not be read. stepKept 0: a craft step began on the bench across the read (powerwire::CraftReadKept). A
   step moves the contents and the work while they are read, so nothing is judged from that read, a failure neither */
const int kBrgWhole = 0, kBrgNoContents = 1, kBrgNoWork = 2, kBrgStep = 3;
inline int BoxReadGot(int contentsRead, int workRead, int stepKept)
{
    if (stepKept == 0) return kBrgStep;
    return contentsRead == 0 ? kBrgNoContents : (workRead < 0 ? kBrgNoWork : kBrgWhole);
}
/* THE WORK A BENCH'S RECORD TAKES WHEN ITS WORK DOES NOT READ. seen: what this game last read of it, and seenCurrent 1: no newer record has
   been stored since (powerwire::CraftDriftOwnCurrent); else the stored record's. have 0 = nothing is known of it. It can lag
   behind the bench by the craft steps run since; the record is owed the bench's own work until that reads again (BoxRecW::workOwed) */
inline BoxCraftWork BoxWorkLastKnown(const BoxCraftWork& seen, int seenCurrent, const BoxCraftWork& stored)
{
    return (seen.have != 0 && seenCurrent != 0) ? seen : stored;
}
/* 1 = the two lists hold the same items: the game's own test of a box against a record (count and digest) */
inline int BoxSameItems(const std::vector<cooppar::ParityItem>& a, const std::vector<cooppar::ParityItem>& b)
{
    return (a.size() == b.size() && cooppar::ParityDigestOf(a) == cooppar::ParityDigestOf(b)) ? 1 : 0;
}
/* A PLAYER'S BOX WHOSE RECORD IS HELD OUT OF DATE, on the game that writes it now. The notice says the record lacks a change only the game
   that sent it has seen. 1 = this game writes nothing above it: the owner's game did not get here (ownerHere 0), the notice is not this
   game's own (toldHere 0), and its box is the held record itself (asRecord 1). Written, that older box would end the notice and be laid
   over the owner's when he is back. A change made here is written as ever, so nobody waits for a player who stays away. A box no player
   owns is changed on every game as it happens, so its next writer's copy has the change: not judged here */
inline int BoxHeldNothingNew(int playersBox, int held, int toldHere, int ownerHere, int asRecord)
{
    return (playersBox != 0 && held != 0 && toldHere == 0 && ownerHere == 0 && asRecord != 0) ? 1 : 0;
}
/* 1 = after contents that did not read, the change stays owed and the copy kept from an earlier mark goes (BoxUnreadEnds' `keeps`): a box
   no player owns */
inline int BoxUnreadKeepsOwed(int nobodys, int got) { return (got == kBrgNoContents && nobodys != 0) ? 1 : 0; }
/* 1 = a read of the box for its record failed and the world server is told the record is out of date: this game writes the box (mine 1) and
   owes a change of it. With nothing owed the record still says what this game last wrote or laid, and nothing would write it again */
inline int BoxUnreadTellsStale(int mine, int marked) { return (mine == 1 && marked != 0) ? 1 : 0; }
/* THE WRITE A NOTICE OWES, for a box no player owns (BoxNobodys). A record the world server holds out of date is laid nowhere, so the box's
   writer owes it a new write whether the box changes again or not - also the game that becomes its writer later, or after a restart. 1 = mark the box now. held: the notice stands
   against the kept record; marked: a write is owed already; laid: the box's stored record was decided at this load, or it has none;
   answerDue: an own write waits for its answer; writerNow 1: this game writes the box (2: cannot be told yet - asked again at the next
   scan). Once per record and notice (had, hadGen, hadBase: the last one marked for): a write that cannot be made is not tried each scan;
   had goes back to 0 when the box is read well after failed reads, and as its area leaves */
inline int BoxStaleOwesWrite(int held, int marked, int laid, int answerDue, int writerNow, int had, unsigned int hadGen, unsigned int hadBase,
                             unsigned int gen, unsigned int base)
{
    if (held == 0 || marked != 0 || laid == 0 || answerDue != 0 || writerNow != 1) return 0;
    return (had == 0 || hadGen != gen || hadBase != base) ? 1 : 0;
}
/* THE TURNS. go: why a waiting box may be read once more - an event, or its turn */
const int kBuGoEvent = 1, kBuGoTurn = 2;
const unsigned int kBuTurnPolls = 5u;
/* 1 = this zone poll (counted in polls) gives one waiting box its turn */
inline int BoxUnreadTurnDue(unsigned int polls) { return polls % kBuTurnPolls == 0u ? 1 : 0; }
/* which box: Offer every waiting box, in any order; Next is the first key after the box of the last turn, else the first of all ("" = none) */
struct BoxUnreadTurn
{
    std::string after, next, first;
    explicit BoxUnreadTurn(const std::string& last) : after(last) {}
    void Offer(const std::string& key)
    {
        if (key.empty()) return;
        if (first.empty() || key < first) first = key;
        if (after < key && (next.empty() || key < next)) next = key;
    }
    const std::string& Next() const { return next.empty() ? first : next; }
};
/* 1 = the safety net leaves the box to its waiting push: while the quick tries run and after an event. Not for a turn: a turn changed
   nothing in the box, and a change no hook saw must still be found between turns */
inline int BoxUnreadPushBlocksNet(int tries, int go) { return BoxUnreadReads(tries, 1, go == kBuGoEvent ? 1 : 0, 0); }
/* 1 = after this failed read of a push the safety net starts again from the box as it is: a fill's row, its quick tries used up. Not after
   a turn's read: the net looks at a box less often than the turns do, and would never find a change */
inline int BoxUnreadNetAfresh(int answerRow, int triesNow, int go) { return (answerRow == 0 && triesNow >= kBuQuickTries && go != kBuGoTurn) ? 1 : 0; }
/* A read of the box for its record write failed. keeps (BoxUnreadKeepsOwed) 1: the copy read at an earlier mark goes (snapHave) - it is
   not what is in the box now, and written when the area leaves or the world ends it would stand above the notice that the record is out
   of date, what was put in since lost, what was taken out made again; the mark stays until a write goes out or the box is gone. Any other
   box: the mark goes and nothing is owed (BoxNobodys); its next change marks it */
inline void BoxUnreadEnds(int keeps, int* marked, int* snapHave)
{
    if (keeps != 0) *snapHave = 0; else *marked = 0;
}
/* WHAT FOLLOWS A READ OF A BOX FOR ITS RECORD, the write's (atWrite 1) and the copy's (0) alike: the mark, the copy kept from an earlier mark
   and whether the world server is told that the record is out of date. got: BoxReadGot; nobodys: BoxNobodys; mine 1: this game writes the
   box. kBraUse: the read stands (with the work or without: BoxReadGot); kBraDrop: it is dropped, nothing is said; kBraTell: dropped, and
   the notice goes. A read a craft step
   began across changes nothing: the mark stays and the box is read again at the next tick. The copy stays too: BoxWrittenEnds left none older
   than the record, so it holds a change the record lacks, and only it can carry that change if the world ends first. A failed copy leaves
   the mark to the write */
const int kBraUse = 0, kBraDrop = 1, kBraTell = 2;
inline int BoxReadAfter(int atWrite, int got, int nobodys, int mine, int* marked, int* snapHave)
{
    if (got == kBrgWhole || got == kBrgNoWork) return kBraUse;
    if (got == kBrgStep) return kBraDrop;
    const int keeps = BoxUnreadKeepsOwed(nobodys, got);
    if (atWrite != 0) { BoxUnreadEnds(keeps, marked, snapHave); return kBraTell; }
    if (keeps != 0) *snapHave = 0;
    return BoxUnreadTellsStale(mine, *marked) != 0 ? kBraTell : kBraDrop;
}
/* The box as it is was written, or is what is stored already: nothing is owed. A player's box: the copy read at its mark goes too. It is no
   newer than that record, and a later mark that takes no copy would have it written above the record when the world ends. (A box no player
   owns reads its copy afresh at each mark, or drops it there) */
inline void BoxWrittenEnds(int playersBox, int* marked, int* snapHave)
{
    *marked = 0;
    if (playersBox != 0) *snapHave = 0;
}
/* THE ASKING GAME, a newer record of a box still owed to it arrived: ask its writer again, or forget the row (this game wrote the record -
   it is the writer itself - or the box is not here) */
const int kBuRecForget = 0, kBuRecAsk = 1;
inline int BoxUnreadRecordIn(int mine, int boxHere) { return (mine == 0 && boxHere != 0) ? kBuRecAsk : kBuRecForget; }
/* THE LINE a failed read writes, per box and field: at most kBuSayCap, and none while the same failure goes on (on: said, and the box has
   not been read whole since). 1 = write it. */
const int kBuSayCap = 3;
inline int BoxUnreadSay(int on, int lines) { return (on == 0 && lines < kBuSayCap) ? 1 : 0; }
/* what the read was for */
const int kUrOther = 0, kUrAnswer = 1, kUrWrite = 2, kUrPush = 3, kUrWork = 4, kUrMax = 4;   /* kUrWork: a crafting bench's work, in the record's read */
inline const char* BoxUnreadRoadName(int road)
{
    return road == kUrAnswer ? "answer" : road == kUrWrite ? "write" : road == kUrPush ? "push" : road == kUrWork ? "work" : "other";
}
/* the test lever's word for it; -1 = none of the four */
inline int BoxUnreadRoadOf(const std::string& word)
{
    for (int r = kUrAnswer; r <= kUrMax; ++r) if (word == BoxUnreadRoadName(r)) return r;
    return -1;
}
/* where it stopped */
const int kUfNone = 0, kUfInventory = 1, kUfSections = 2, kUfSectionName = 3, kUfSectionItems = 4, kUfItem = 5, kUfRecord = 6, kUfBaseName = 7,
          kUfQuality = 8, kUfCharges = 9, kUfFunction = 10, kUfUnique = 11, kUfLevel = 12, kUfQuantity = 13, kUfCell = 14, kUfItemCount = 15,
          kUfPack = 16, kUfLever = 17, kUfBenchWork = 18, kUfMax = 18;
inline const char* BoxUnreadFieldName(int f)
{
    switch (f)
    {
    case kUfInventory: return "inventory";
    case kUfSections: return "sectionCount";
    case kUfSectionName: return "sectionName";
    case kUfSectionItems: return "sectionItemCount";
    case kUfItem: return "itemPointer";
    case kUfRecord: return "baseRecord";
    case kUfBaseName: return "baseName";
    case kUfQuality: return "quality";
    case kUfCharges: return "charges";
    case kUfFunction: return "function";
    case kUfUnique: return "unique";
    case kUfLevel: return "level";
    case kUfQuantity: return "quantity";
    case kUfCell: return "cell";
    case kUfItemCount: return "itemsOverCap";
    case kUfPack: return "packContents";
    case kUfLever: return "testLever";
    case kUfBenchWork: return "benchWork";
    default: return "none";
    }
}

}   /* namespace coopbrec */

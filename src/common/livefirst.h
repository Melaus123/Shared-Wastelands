/* src/common/livefirst.h - T-1118 step (b) (owner decisions 1184 / 1193 b): BIG MESSAGES IN PIECES, LIVE MESSAGES FIRST, on every link
   between a game and the world server. PURE: no Windows.h, no ENet, no globals, no I/O, so the offline suite sweeps exactly what the
   game and the world server compile.

   WHY. An area file (0.3-1.4 MB, up to several MB) went to the network as ONE message, and the network layer (ENet) sends in queue
   order: every live message sent after it (a character's movement, a swing) waited until the whole file had left (T1656, T1660:
   MOVESTOP 0.8-1.2 s behind a 517 KB save). Now:
     - a frame longer than kChunkBytes travels as CHUNK messages (kMsgChunk) of up to kChunkBytes of it each, cut only as the link
       has room and each carrying at most the room left under the budget (PieceBytes; sendbound.h Outbox, live-first mode) and joined back into the whole frame at the far end (Joiner) before anything
       reads it, so every caller above sees exactly the whole message it saw before;
     - the waiting line has a LIVE line (live messages: the LIVE envelope 53, except bug-report LOG_PART pieces and a host's
       closing word toward the world server) that goes before the
       REST line (records and everything else, in order), so a live message passes a record's pieces that have not gone yet;
     - record pieces go to the network only while what it holds is under a BUDGET - about 100 ms of what the link drains (Rate), at
       least kBudgetMin - so a live message waits behind at most that much that was already handed over;
     - BARRIERS: a message a later live message depends on (WELCOME 30, AREAMAP 35, PLAYER_GONE 57 toward a game - the T-1118
       overtake audit; JOIN_STAGE 55 toward the world server) stays on the REST line in order, and no live message queued after it
       passes it - except an AREAMAP whose bytes equal the last one put on the link, which changes nothing at the game but its map
       clock (MapRepeat below);
     - an ANNOUNCE line (a character's CONTEXT, SPAWN, APPEARANCE and CLOTHING) between them: after the LIVE line, before the REST line, under the same
       budget as REST; a live message naming a character (any of them, as the receiver reads them - SubjectsOf) whose announcement
       still waits on this link is held until that announcement has gone (sendbound.h), so the far end never hears of a character
       before its announcement.
   THE CHUNK WIRE. payload = whole frame length u32 | this piece's offset in the frame u32 | the piece (1..kChunkBytes bytes). The pieces
   of one frame go in order, one frame at a time (sendbound.h: a frame that must be cut waits for the one in pieces); live messages may come between them, never
   another frame's pieces. The frame is the transport's own frame (type u8 | length u32 | payload), so the joined frame is read
   exactly as a received packet is. Guaranteed lane only.
   THE STEAM LEG (T-1118 (b) stage 2). A Steam joiner's link to the host's bridge runs the same mode (net/steam_transport.cpp): the
   joiner's link cuts its own big frames and joins the world server's pieces; the bridge's links do NEITHER - a CHUNK the bridge takes
   from one side goes on to the other as it came (HandOn below), never joined there and never cut again (sendbound.h: a CHUNK is
   never cut), so the world server and the joiner join what the other cut. The pieces of a live message wait there on the BULK line, as
   the whole message did where it was cut, and hold back the later messages about its characters (sendbound.h HandOnItem). Every CHUNK is
   a whole Steam message (at most kChunkBytes, 32 KB, under relaysplit's 256 KB piece), so relaysplit's own pieces never meet a CHUNK. The Steam budget is 100 ms of the link's send rate
   (BudgetOf), counted against the bytes Steam has not sent yet. */
#ifndef SW_LIVEFIRST_H
#define SW_LIVEFIRST_H

#include <cstddef>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>
#include "spawnpace.h"   /* MessageSubjects: the characters a message names, per type - the receiver's own list */

namespace livefirst {

const unsigned int kProtocol = 232;     /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries CHUNK (store_main.cpp kProtocol, store.cpp kStoreProtocol) */



const unsigned int kMsgChunk = 88;      /* CHUNK - one piece of a frame too big to go whole; either way, world-server link only */
const size_t kFrameHeader = 5;          /* the transport's frame header: type u8 | payload length u32 */
const size_t kChunkHeader = 8;          /* whole frame length u32 | offset u32 */
const size_t kChunkBytes = 32768;       /* the most frame bytes in one CHUNK; a frame of up to this many bytes goes whole */
const size_t kChunkMinBytes = 4096;     /* the fewest frame bytes a piece cut to the room left carries: each piece costs a header and a send */
const size_t kJoinMax = 33554432;       /* 32 MiB: ENet's packet cap (= relaysplit::kRejoinMax) - the longest frame cut or joined */
const long long kBudgetMin = 16384;     /* record bytes the network may always hold (16 KB) */
const long long kBudgetMax = 1048576;   /* = coopsb::kNetBytesMax: never more than the old bound */
const double kAheadSec = 0.100;         /* the most a live message should wait behind record pieces already handed over */
const double kRateWindowSec = 0.250;    /* the drain rate is measured over windows of at least this long */
const double kRttBucketSec = 15.0;      /* T-1168 (c) review LOW 2: the lowest round trip is the smallest of this bucket and the one before */
const double kRaiseMax = 2.0;           /* T-1168: a window with no record pieces waiting raises the rate to at most this x the rate */

enum { kDirUp = 0, kDirDown = 1 };      /* = coopsb::kDirUp / kDirDown: a game's frames to the world server / the world server's to a game */
enum { kLineRest = 0, kLineLive = 1, kLineAnnounce = 2, kLineBulk = 3 };
enum { kLineAnswer = 4 };   /* T-1279 (T2290): the ANSWER line - an AREA_FRESH CANT toward a game (AreaFreshLine, sendbound.h Outbox) */
enum { kLineAnswerBulk = 5 };   /* T-1320 B: the ANSWER-BULK line - an area answer's RECORD and its FRESH toward a game (AreaAnswerLine; sendbound.h Outbox) */

/* T-1118 (c) (owner decision 1231 c) - BULK ON THE LIVE LINE, DECIDED FROM THE BYTES. The LIVE line has no byte limit, so a burst of
   one kind of live message (T1716: a game's town price tables, 130 frames of about 1.85 KB, 264 KB in front of faction-relation
   messages for 511 ms) went into the network back to back and every live message after it waited. No list of bulk kinds (a new bulk
   kind would fall back to the LIVE line: the same bug again). Instead the waiting line (sendbound.h Outbox) moves a guaranteed frame
   of the LIVE line onto the BULK line - after ANNOUNCE, before REST, under the same byte budget, held by barriers like ANNOUNCE - when
   (size) the one frame is longer than kBulkFrameBytes, or (share) its kind (the LIVE envelope's inner type) from its sender has put
   more than 1 / kBulkShareDiv of the budget on the link within the last kBulkWindowSec, or (sticky) a frame of that kind from that
   sender still waits on the BULK line (no same-kind overtaking). A waiting BULK frame holds later live frames naming the same
   characters (the ANNOUNCE line's per-character gate). Only LIVE envelopes are measured (KindOf); announcements stay on ANNOUNCE.
     kBulkFrameBytes 1024 (the whole frame, header included): a MOVE, a STATE, a HIT, a TASK or a SWING is a fixed record of one
     character, well under it; a town price table (about 1.85 KB) is over it, and a box answer or a big squad's hand-over is
     bulk by any measure (APPEARANCE, about 1.6 KB, rides the ANNOUNCE line and is never measured).
   ORDER KEPT (review of e8d97198): an announcement never leaves before a waiting BULK frame put before it that names one of its
   characters, nor before a live frame held behind one (sendbound.h AnnBlocked); a BULK frame naming no character holds its
   sender's later live frames that name no character only within its ORDER FAMILY (BareFamily: its own kind, or the item road for
   a box's contents) - what such a frame is about cannot be read, so its family keeps its order, but a burst of town price tables
   on a slow link holds no item answer, door or building for the second or more it takes to drain; a ROSTER list (ListOnly)
   is a comparison of lists, so on the BULK line it holds no other frame (it still holds back announcements of its characters).
   THE FIT RULE (sendbound.h Fits): an ANNOUNCE or BULK frame starts only when what the network holds plus the frame itself fits the
   budget, or the network holds nothing - so these lines never take the network past one budget, and a frame longer than the
   budget still goes, alone. The LIVE line keeps no byte limit.
     kBulkShareDiv 4: one kind of one sender may put at most a quarter of the budget (about 25 ms of the link) in front of the other
     live messages per 100 ms - at the 16 KB floor 4 KB, about fifty faction-relation frames of 78 bytes. */
const size_t kBulkFrameBytes = 1024;
const long long kBulkShareDiv = 4;
const double kBulkWindowSec = 0.100;
enum { kBulkNot = 0, kBulkSize = 1, kBulkShare = 2, kBulkSticky = 3 };

const unsigned int kTypeLive = 53, kTypeWelcome = 30, kTypeAreaMap = 35, kTypePlayerGone = 57, kTypeJoinStage = 55;   /* the world-server link's numbers */
const unsigned int kTypePlayers = 54;                         /* PLAYERS: the player list (RosterLine) */
const unsigned int kTypePlayerSectors = 37;                   /* PLAYERSECTORS: sent right after each AREAMAP (MapRepeat) */
const unsigned int kInnerLogPart = 204;                       /* = cooplive::kInnerLogPart (liverelay.h; the offline suite checks) */
const unsigned int kInnerSpawn = 10, kInnerContext = 22;      /* = cooplive::kInnerSpawn / kInnerContext (liveenvelope.h; the offline suite checks) */
const unsigned int kInnerHostClosing = 56;                    /* = cooplive::kInnerHostClosing (liverelay.h; the offline suite checks) */
const unsigned int kInnerCatchupEnd = 201;                    /* = cooplive::kInnerCatchupEnd (liverelay.h; the offline suite checks) */
const unsigned int kInnerAppearance = 15, kInnerClothing = 16; /* = cooplive::kInnerAppearance / kInnerClothing (liveenvelope.h; the offline suite checks) */
const unsigned int kInnerItemMove = 37, kInnerItemRequest = 38, kInnerItemConfirm = 39, kInnerItemPlaced = 40, kInnerItemRevoke = 41,
                   kInnerParityReq = 53, kInnerParityBox = 54, kInnerItemHandover = 79;   /* the item road: = cooplive's (liveenvelope.h; the offline suite checks) */
const unsigned int kInnerDoorState = 42, kInnerBuild = 50;    /* = cooplive::kInnerDoorState / kInnerBuild (liveenvelope.h; the offline suite checks) */
const size_t kLiveUpHeader = 12, kLiveDownHeader = 8;         /* = cooplive::kLiveUpHeader / kLiveDownHeader */

/* The line of a LIVE envelope's inner type, from one table; an inner type not in it is LIVE.
     - LOG_PART (bug-report pieces): REST.
     - CONTEXT and SPAWN, a character's announcement: ANNOUNCE. 60-120 characters are announced at a join or an area entry (120-512
       KB together); on the LIVE line every live message put after them waited 0.6-2.1 s behind them.
     - APPEARANCE (about 1.6 KB) and CLOTHING (about 0.4 KB), the looks sent once after each SPAWN: ANNOUNCE too. On the LIVE line,
       which has no byte limit, a 131-character catch-up's looks (about 257 KB) went back to back and every live message for another
       character waited behind them. Here they follow their own SPAWN in put order under the budget, and count as that character's
       announcements for the per-character gate. Both are guaranteed and never replaced (sendbound.h ClassOf: must-deliver).
     - NAME (51), SLAVE (52) and CRIME (45) are LIVE here: the ones that follow a SPAWN name its character, so the per-character gate
       (SubjectsOf; sendbound.h Outbox) holds them until it has gone; a rename or a crime change on its own stays live. */
struct InnerLine { unsigned int inner; int line; };
inline int LineOfInner(unsigned int inner)
{
    static const InnerLine k[] = { { kInnerLogPart, kLineRest }, { kInnerSpawn, kLineAnnounce }, { kInnerContext, kLineAnnounce },
                                   { kInnerAppearance, kLineAnnounce }, { kInnerClothing, kLineAnnounce } };
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); ++i)
        if (k[i].inner == inner) return k[i].line;
    return kLineLive;
}
/* Which line a guaranteed frame waits on: a well-formed LIVE envelope goes on its inner type's line (LineOfInner); every other frame
   (records, answers, anything unreadable) on the REST line - the safe side. A host's closing word (SESSION_CLOSING) toward the world
   server waits on the REST line too, behind the records put before it: a world server that keeps running without its host ends the
   host's connection at that word and reads nothing behind it. Toward a game it is live. */
inline int LineOf(unsigned int type, const char* p, size_t n, int dir)
{
    if (type != kTypeLive || p == 0) return kLineRest;
    unsigned int inner = 0;
    if (dir == kDirUp) { if (n < kLiveUpHeader) return kLineRest; inner = (unsigned char)p[1]; }
    else if (dir == kDirDown) { if (n < kLiveDownHeader) return kLineRest; inner = (unsigned char)p[2]; }
    else return kLineRest;
    if (dir == kDirUp && inner == kInnerHostClosing) return kLineRest;
    return LineOfInner(inner);
}
/* T-1279 (T2290) - THE WORLD SERVER'S AREA ANSWERS DO NOT WAIT BEHIND THE RECORD STREAM. Every AREA_FRESH went on the REST line,
   in order behind every RECORD forwarded to that game; on a link slower than the record inflow (T2290: 21 MB, 5425 messages
   waiting for one game) a game's answers came minutes late or never, and its held area stayed unloaded. Toward a game, by kind:
     - CANT (any why): the ANSWER line - before every other line (LIVE, ANNOUNCE, BULK, REST) and past an AREAMAP or PLAYER_GONE
       barrier (the game's CANT handling reads neither its area map nor its player list: store.cpp AreaFreshArrive -> CantDecide),
       never past a waiting WELCOME (sendbound.h). UNLESS a RECORD of that same area still waits on that game's link
       (zoneRecordWaiting): then the REST line, in order behind it, as before - a CANT current or fault ends the wait and the copy
       here loads, so it must not overtake a record of the area the game would otherwise have judged first (zonerec.h
       ZoneRecvJudge takes a holder's copy even when it is not newer).
     - WRITE (to the holder): the LIVE line - ahead of the records, but held by a waiting barrier like any live message: the
       holder's gate reads its area map (areafresh.h HolderGate), so it must not pass a changed AREAMAP.
     - FRESH: as a CANT (T-1429 s2 fold 2, review F1364 B): the ANSWER line, unless a RECORD of its area still waits on that link -
       then REST, behind the record it names (its wait ends only when that record is in the game's swap, areafresh.h WaitEndDecide
       kEndFresh; every 10 s re-ask told another FRESH before the bytes came would count as an unmet FRESH). Before fold 2 every FRESH
       went on REST, so a pre-load's settle FRESH - the decision only, no record behind it - waited behind the whole record stream.
   The world server's own constants (= areafresh::kMsgAreaFresh / kWrite / kCant; store_main.cpp and the offline suite check). */
const unsigned int kTypeAreaFresh = 89;
const unsigned int kFreshKindWrite = 2, kFreshKindCant = 3;
const unsigned int kFreshKindLease = 5, kFreshKindWait = 6;   /* T-1429 s2: = areafresh::kLease / kWait - answers, on a CANT's line (s2 fold 1, review F1337 item 6: the Steam bridge's AreaFreshLine too) */
const unsigned int kFreshKindFresh = 4;   /* = areafresh::kFresh (store_main.cpp checks) */
inline int AreaFreshLine(unsigned int kind, int zoneRecordWaiting)
{
    if (kind == kFreshKindCant || kind == kFreshKindLease || kind == kFreshKindWait || kind == kFreshKindFresh) return zoneRecordWaiting != 0 ? (int)kLineRest : (int)kLineAnswer;   /* s2 fold 2 (review F1364 B): FRESH too */
    if (kind == kFreshKindWrite) return kLineLive;
    return kLineRest;
}
/* T-1320 B - THE WORLD SERVER'S OWN LINES FOR AN AREA ANSWER (store_main.cpp AfSend; the Steam bridge keeps AreaFreshLine). The answer's
   RECORD goes on the ANSWER-BULK line (kLineAnswerBulk: after LIVE and ANNOUNCE, ahead of BULK and REST - but behind the opening tables
   that still wait on REST (sendbound.h Outbox::OpeningWaits) - cut in pieces under the budget like REST), and toward a game, by kind:
     - FRESH (kFreshKindFresh): the REST line while a RECORD of its area waits on REST (behind it, as before); otherwise the ANSWER-BULK
       line - behind its own record when that waits there (frames of one area keep their order there; T-1320 (b): the line itself is taken
       out of put order, sendbound.h AnsBulkPick), else ahead of the record stream.
     - CANT: the REST line while a RECORD of its area waits on REST (as AreaFreshLine); the ANSWER-BULK line, behind it, while one waits
       there; otherwise the ANSWER line.
     - WRITE: the LIVE line, as AreaFreshLine.
   onRest / onAnswerBulk: a RECORD of the answer's area waits on that line of the game's link (sendbound.h AnswerGate). */
inline int AreaAnswerLine(unsigned int kind, int onRest, int onAnswerBulk)
{
    if (kind == kFreshKindWrite) return kLineLive;
    if (kind == kFreshKindCant || kind == kFreshKindLease || kind == kFreshKindWait) return onRest != 0 ? (int)kLineRest : (onAnswerBulk != 0 ? (int)kLineAnswerBulk : (int)kLineAnswer);
    if (kind == kFreshKindFresh) return onRest != 0 ? (int)kLineRest : (int)kLineAnswerBulk;
    return kLineRest;
}
/* T-1118 (c): the kind a frame's bytes are measured under on the LIVE line (sendbound.h Outbox, with its sender Item.origin):
   0x100 | the inner type for a well-formed LIVE envelope, 0 for every other frame (never measured: an unchanged AREAMAP or
   PLAYERSECTORS that goes LIVE keeps its place next to its own map). */
inline unsigned int KindOf(unsigned int type, const char* p, size_t n, int dir)
{
    if (type != kTypeLive || p == 0) return 0;
    if (dir == kDirUp) return n < kLiveUpHeader ? 0u : (0x100u | (unsigned int)(unsigned char)p[1]);
    if (dir == kDirDown) return n < kLiveDownHeader ? 0u : (0x100u | (unsigned int)(unsigned char)p[2]);
    return 0;
}
/* T-1118 (c): the ORDER FAMILY of a measured kind (KindOf) among frames that name no character (sendbound.h Bare): a waiting BULK
   frame naming no character holds only its sender's later no-character frames of its own family. Each kind is its own family (a
   town price table, a faction relation; one kind of one sender also keeps its order by the sticky rule), except the WORLD OBJECTS -
   the item road (ITEM_MOVE, ITEM_REQUEST, ITEM_CONFIRM, ITEM_PLACED, ITEM_REVOKE, PARITY_REQ, PARITY_BOX, ITEM_HANDOVER), DOOR_STATE
   and BUILD - one family: a box's contents (PARITY_BOX) put before a move of an item in that box (ITEM_MOVE, owner 0) or an answer
   about one (ITEM_PLACED, a request id only) must reach the receiver first, or it lays the older list over the newer move; a building
   placed (BUILD) must arrive before its door's state or a box inside it, or the receiver does not know what they belong to. An
   unmeasured frame (kind 0) has no family (0). */
const unsigned int kFamilyItems = 0x200;   /* above every KindOf value (0x100 | inner) */
inline unsigned int BareFamily(unsigned int kind)
{
    static const unsigned int k[] = { kInnerItemMove, kInnerItemRequest, kInnerItemConfirm, kInnerItemPlaced, kInnerItemRevoke,
                                      kInnerParityReq, kInnerParityBox, kInnerItemHandover, kInnerDoorState, kInnerBuild };
    if ((kind & ~0xFFu) != 0x100u) return kind;
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); ++i)
        if ((kind & 0xFFu) == k[i]) return kFamilyItems;
    return kind;
}
/* T-1118 (c), review MED: a frame whose characters are a LIST TO COMPARE, not characters it acts on - a ROSTER (70) CHECK (the copies
   a game holds as an owner's), ANSWER (the rows that differ) or HASH (a sum per sector). Its characters' orders, hits and speech do
   not depend on it, so waiting on the BULK line it holds none of them back (sendbound.h BulkNote); it still waits for their
   announcements itself, and still holds back a later announcement of one of them (AnnBlocked). Read from the message's own type,
   as SubjectsOf reads its characters. */
inline bool ListOnly(unsigned int type, const char* p, size_t n, int dir)
{
    const unsigned int k = KindOf(type, p, n, dir);
    return k == (0x100u | (unsigned int)spawnpace::kMsgRoster);
}
/* The characters a LIVE envelope's message names, for the per-character gate: EVERY character, read per inner type exactly as the
   receiver reads them before it makes or uses a copy (spawnpace::MessageSubjects - a target, an attacker, a hirer, a hand-over's
   members, a squad's members ...). kSubjNamed: *uids holds them (no zero, no repeat). kSubjSender: the message speaks for every
   character of its sender (a ROSTER HASH, a list cut short, or a CATCHUP_END - it closes the catch-up whose CONTEXT
   and SPAWN messages its sender put before it), *uids empty. kSubjNone: it names none, or it is not a LIVE envelope.
   *origin: the sender - the origin slot toward a game (kDirDown), 0 toward the world server (every frame there is this game's). */
enum { kSubjNone = 0, kSubjNamed = 1, kSubjSender = 2 };
inline int SubjectsOf(unsigned int type, const char* p, size_t n, int dir, std::vector<unsigned int>* uids, unsigned int* origin)
{
    if (uids == 0 || origin == 0) return kSubjNone;
    uids->clear(); *origin = 0;
    if (type != kTypeLive || p == 0) return kSubjNone;
    size_t at = 0; unsigned int inner = 0;
    if (dir == kDirUp) { if (n < kLiveUpHeader) return kSubjNone; at = kLiveUpHeader; inner = (unsigned char)p[1]; }
    else if (dir == kDirDown)
    {
        if (n < kLiveDownHeader) return kSubjNone;
        at = kLiveDownHeader; inner = (unsigned char)p[2];
        *origin = (unsigned int)(unsigned char)p[0] | ((unsigned int)(unsigned char)p[1] << 8);
    }
    else return kSubjNone;
    if (inner == kInnerCatchupEnd) return kSubjSender;   /* after every announcement of its sender put before it */
    const int r = spawnpace::MessageSubjects(inner, (const unsigned char*)p + at, n - at, uids);
    if (r == spawnpace::kSubjectsSender) { uids->clear(); return kSubjSender; }
    return uids->empty() ? kSubjNone : kSubjNamed;
}
/* A REST frame no live frame sent after it may pass: toward a game the overtake audit's three (WELCOME - a LIVE before it is dropped;
   AREAMAP - item moves judged against a stale holder; PLAYER_GONE - a returning player's new copies destroyed); toward the world
   server JOIN_STAGE (the world server refuses a world-road game's LIVE until its stage says it is in the world). */
inline bool IsBarrier(unsigned int type, int dir)
{
    if (dir == kDirDown) return type == kTypeWelcome || type == kTypeAreaMap || type == kTypePlayerGone;
    return dir == kDirUp && type == kTypeJoinStage;
}

inline bool CutsInto(size_t frameBytes) { return frameBytes > kChunkBytes; }
/* The pieces a frame is cut into when every piece carries kChunkBytes - the fewest; pieces cut to the room left (PieceBytes) are more. */
inline size_t ChunkCount(size_t frameBytes) { return frameBytes <= kChunkBytes ? 1 : (frameBytes + kChunkBytes - 1) / kChunkBytes; }

/* The frame bytes the next piece carries. `any` (a graceful close hands everything over, room or not): kChunkBytes. Otherwise the
   room left under the budget at this moment (budget - netBytes, less the piece's own 13 header bytes), between kChunkMinBytes and
   kChunkBytes: a piece cut here takes what the network holds past the budget by at most one floor-sized piece and its header
   (kChunkMinBytes + 13), so a live message handed over next waits behind about the budget, not the budget plus a whole kChunkBytes
   piece. Not bounded by this: a frame of up to kChunkBytes goes whole, and a CHUNK a bridge passes on is never cut again, so either can
   still take it past the budget by up to kChunkBytes + 13 bytes. */
inline size_t PieceBytes(long long budget, long long netBytes, bool any)
{
    if (any) return kChunkBytes;
    const long long room = budget - netBytes - (long long)(kFrameHeader + kChunkHeader);
    if (room <= (long long)kChunkMinBytes) return kChunkMinBytes;
    if (room >= (long long)kChunkBytes) return kChunkBytes;
    return (size_t)room;
}

/* One CHUNK frame (its own 5-byte header included) carrying frame[offset .. offset + maxBytes) of a frameBytes-long frame, into *out;
   maxBytes 0 or over kChunkBytes counts as kChunkBytes. Answers the frame bytes it carries; 0 (and *out untouched) for bad arguments
   or a frame longer than kJoinMax. The receiver (Joiner) joins pieces of any size from 1 to kChunkBytes. */
inline size_t ChunkEncodeUpTo(const char* frame, size_t frameBytes, size_t offset, size_t maxBytes, std::vector<char>* out)
{
    if (out == 0 || frame == 0 || offset >= frameBytes || frameBytes > kJoinMax) return 0;
    if (maxBytes == 0 || maxBytes > kChunkBytes) maxBytes = kChunkBytes;
    size_t n = frameBytes - offset;
    if (n > maxBytes) n = maxBytes;
    const unsigned int body = (unsigned int)(kChunkHeader + n), total = (unsigned int)frameBytes, at = (unsigned int)offset;
    out->resize(kFrameHeader + body);
    char* p = &(*out)[0];
    p[0] = (char)(unsigned char)kMsgChunk;
    std::memcpy(p + 1, &body, 4);
    std::memcpy(p + 5, &total, 4);
    std::memcpy(p + 9, &at, 4);
    std::memcpy(p + 13, frame + offset, n);
    return n;
}
/* ChunkEncodeUpTo with a full piece: frame[offset .. offset + kChunkBytes). */
inline size_t ChunkEncode(const char* frame, size_t frameBytes, size_t offset, std::vector<char>* out)
{
    return ChunkEncodeUpTo(frame, frameBytes, offset, kChunkBytes, out);
}

/* A joined frame's own header: true when it is a whole frame (declared length = the bytes after the header); *type its type. */
inline bool FrameOk(const std::vector<char>& f, unsigned int* type)
{
    if (f.size() < kFrameHeader) return false;
    unsigned int n = 0;
    std::memcpy(&n, &f[1], 4);
    if ((size_t)n != f.size() - kFrameHeader) return false;
    if (type != 0) *type = (unsigned char)f[0];
    return true;
}

/* The receiver's verdict on one CHUNK. More / Done / Dup (a piece already joined - ignored) are not faults; the rest are, and each
   throws away the frame being joined (a guaranteed stream with a hole in it cannot be trusted past the hole): Short (no header or an
   empty piece), NoFirst (a piece of a frame whose first piece never came), Gap (a piece is missing - lost), Total (the frame length
   changed mid-frame, or the piece runs past it), TooBig (over kJoinMax, or under one frame header), Restart (a new frame's first
   piece while one was open: the open one lost its tail; the new one is now being joined). */
enum { kJoinMore = 0, kJoinDone = 1, kJoinDup = 2, kJoinShort = 3, kJoinNoFirst = 4, kJoinGap = 5, kJoinTotal = 6, kJoinTooBig = 7, kJoinRestart = 8 };
inline bool JoinFault(int v) { return v >= kJoinShort; }
inline const char* JoinWord(int v)
{
    switch (v)
    {
    case kJoinMore: return "more";
    case kJoinDone: return "done";
    case kJoinDup: return "a piece already joined (ignored)";
    case kJoinShort: return "a piece with no header or no bytes";
    case kJoinNoFirst: return "a piece of a message whose first piece never came";
    case kJoinGap: return "a missing piece (the message is lost)";
    case kJoinTotal: return "a piece that disagrees with its message's length";
    case kJoinTooBig: return "a message longer than 32 MiB or shorter than its header";
    case kJoinRestart: return "a new message began before the open one ended (the open one is lost)";
    default: return "unknown";
    }
}

/* One link's joiner: at most one frame open at a time (the sender cuts one frame at a time). Lost() counts every frame thrown away
   part-joined (a fault verdict with a frame open, or a Restart). */
class Joiner
{
public:
    Joiner() : m_total(0), m_open(false), m_lost(0), m_pieces(0), m_lastPieces(0) {}
    void Reset() { if (m_open) ++m_lost; Drop(); }
    bool Open() const { return m_open; }
    size_t Have() const { return m_buf.size(); }
    long long Lost() const { return m_lost; }
    /* The pieces the last whole frame was joined from (repeats not counted); 0 before the first. For the receivers' 'joined from N
       pieces' log lines: pieces are cut to the room left (PieceBytes), so the frame's size no longer says how many there were. */
    size_t LastPieces() const { return m_lastPieces; }
    /* One CHUNK's payload. kJoinDone hands the whole frame over in *whole (swapped out; the joiner is empty again). A Restart whose new
       frame is a single piece answers kJoinDone (the lost open frame is in Lost()). */
    int Feed(const char* p, size_t n, std::vector<char>* whole)
    {
        if (p == 0 || n <= kChunkHeader) { Reset(); return kJoinShort; }
        unsigned int total = 0, at = 0;
        std::memcpy(&total, p, 4);
        std::memcpy(&at, p + 4, 4);
        const size_t piece = n - kChunkHeader;
        if ((size_t)total > kJoinMax || (size_t)total < kFrameHeader) { Reset(); return kJoinTooBig; }
        if ((size_t)at + piece > (size_t)total) { Reset(); return kJoinTotal; }
        int verdict = kJoinMore;
        if (m_open)
        {
            if (at == 0)
            {
                if ((size_t)total == m_total && piece <= m_buf.size() && std::memcmp(&m_buf[0], p + kChunkHeader, piece) == 0) return kJoinDup;
                Reset(); verdict = kJoinRestart;   /* the new frame begins below */
            }
            else if ((size_t)total != m_total) { Reset(); return kJoinTotal; }
            else if ((size_t)at < m_buf.size())
            {
                if ((size_t)at + piece <= m_buf.size()) return kJoinDup;
                Reset(); return kJoinTotal;
            }
            else if ((size_t)at > m_buf.size()) { Reset(); return kJoinGap; }
        }
        if (!m_open)
        {
            if (at != 0) return kJoinNoFirst;
            m_open = true; m_total = total; m_buf.clear();
            /* at most a few pieces up front: the claimed length is only the first piece's word, up to 32 MiB */
            m_buf.reserve((size_t)total < 4 * kChunkBytes ? (size_t)total : 4 * kChunkBytes);
        }
        m_buf.insert(m_buf.end(), p + kChunkHeader, p + n);
        ++m_pieces;
        if (m_buf.size() < m_total) return verdict;
        if (whole != 0) whole->swap(m_buf);
        m_lastPieces = m_pieces;
        Drop();
        return kJoinDone;
    }
private:
    void Drop() { m_buf.clear(); m_total = 0; m_open = false; m_pieces = 0; }
    std::vector<char> m_buf;
    size_t m_total;
    bool m_open;
    long long m_lost;
    size_t m_pieces;       /* pieces joined into the open frame */
    size_t m_lastPieces;   /* LastPieces */
};

/* What a link drains, measured: the bytes that LEFT the network queue (acknowledged, or put on the wire - whichever the caller counts)
   per second, over windows of at least kRateWindowSec in which record pieces waited (a quiet link keeps the last rate, so the next file
   starts at the speed the last one reached). Budget(aheadSec): the record bytes the network may hold - rate x (aheadSec + kAheadSec),
   between kBudgetMin and kBudgetMax; aheadSec is the round trip when the caller's count keeps bytes until they are acknowledged
   (the game's ENet link), 0 when it counts only bytes not yet sent (a Steam link). T-1168 design (c): both ENet ends now count bytes
   until acknowledged and take BudgetLowest (the lowest round trip, not the current one); the world server counts with Confirmed.
   T-1168 (pull request 4 task 6): THE GAME'S LINK ALSO MEASURES WHILE OTHER FRAMES WAIT. After a player walks into a new area the game
   sends a burst of introductions and live frames with no record pieces; measured only while record pieces waited, the rate kept its last
   low value, the budget sat at kBudgetMin and live updates waited ~2 s behind the introductions. Note's 4th argument `othersWait` (the
   game passes "any frame waits in its send line") counts a window too, but such a window may only RAISE the rate: the bytes a link
   drained are a floor on what it can drain, while a window that merely had a frame wait for a moment (a short spike on an idle link,
   light traffic between files) drains little and would pull the rate down. Only a window in which record pieces waited lowers it, as
   before. The 3-argument Note (the world server's call) never sets othersWait: its results are unchanged.
   Review MED-1: a window can be misread high (ENet counts unreliable packets it dropped under congestion as gone; acknowledgements
   arrive in a bunch after a stall), and with no record pieces waiting nothing would bring it down. So such a window raises the rate to
   at most kRaiseMax x the rate it had (when it had one), and the first record window after such a raise takes the smaller of its own
   measurement and the smoothed value - a misread high comes straight down in one window instead of halving over ~1-1.5 s. */
class Rate
{
public:
    Rate() : p223WinAt(-1.0), p223WinDt(0.0), p223WinBytes(0), p223WinKind(0), m_at(-1.0), m_left(0), m_rate(0.0), m_busy(false), m_others(false), m_raised(false), m_rttAt(-1.0), m_rttCur(0.0), m_rttPrev(0.0) {}
    void Note(double now, long long leftTotal, bool busy) { Note(now, leftTotal, busy, false); }
    void Note(double now, long long leftTotal, bool busy, bool othersWait)
    {
        if (m_at < 0.0 || now < m_at || leftTotal < m_left) { m_at = now; m_left = leftTotal; m_busy = busy; m_others = othersWait; return; }
        m_busy = m_busy || busy;
        m_others = m_others || othersWait;
        const double dt = now - m_at;
        if (dt < kRateWindowSec) return;
        const long long d = leftTotal - m_left;
        // PROBE-START: P223 - the window just closed: its bytes, length and kind (1 record pieces waited, 2 only other frames, 0 neither). LOG ONLY.
        p223WinAt = now; p223WinDt = dt; p223WinBytes = d; p223WinKind = m_busy ? 1 : (m_others ? 2 : 0);
        // PROBE-END: P223
        if ((m_busy || m_others) && d > 0)
        {
            const double r = (double)d / dt;
            if (m_busy)
            {
                const double s = m_rate <= 0.0 ? r : 0.5 * m_rate + 0.5 * r;
                m_rate = (m_raised && r < s) ? r : s;   /* MED-1: after an others-only raise, the record window's own measurement if smaller */
                m_raised = false;
            }
            else if (r > m_rate)   /* T-1168: an others-only window only raises it, by at most kRaiseMax x (MED-1) */
            {
                double s = m_rate <= 0.0 ? r : 0.5 * m_rate + 0.5 * r;
                if (m_rate > 0.0 && s > kRaiseMax * m_rate) s = kRaiseMax * m_rate;
                m_rate = s;
                m_raised = true;
            }
        }
        m_at = now; m_left = leftTotal; m_busy = busy; m_others = othersWait;
    }
    double BytesPerSec() const { return m_rate; }
    long long Budget(double aheadSec) const;
    /* T-1168 design (c): THE LINK'S LOWEST ROUND TRIP (seconds) over a SLIDING WINDOW - the smallest round trip noted in the current
       kRttBucketSec bucket and the one before it (ENet's smoothed roundTripTime, read each tick at `now`, seconds). The current round
       trip grows with the queue during a catch-up and would grow the budget with it; a catch-up is shorter than the window, so its
       rise is not followed. Review LOW 2: a LASTING rise (a slower route, 30 -> 230 ms) is followed within one to two buckets
       (15-30 s) instead of sinking the allowance to its floor until a reconnect; a brief dip is kept as long. A clock that goes back
       (a wrap) starts a new bucket and keeps the old one as the previous; a gap of two buckets or more forgets the old one.
       0 = none noted yet; a value of 0 or less is not one. ForgetRoundTrip at a new connection. */
    void NoteRoundTrip(double now, double sec)
    {
        if (!(sec > 0.0)) return;
        if (m_rttAt < 0.0) { m_rttAt = now; m_rttCur = sec; m_rttPrev = 0.0; return; }
        const bool back = now < m_rttAt;
        if (back || now - m_rttAt >= kRttBucketSec)
        {
            m_rttPrev = (back || now - m_rttAt < 2.0 * kRttBucketSec) ? m_rttCur : 0.0;
            m_rttCur = sec; m_rttAt = now;
            return;
        }
        if (sec < m_rttCur) m_rttCur = sec;
    }
    double LowestRoundTrip() const { return (m_rttPrev > 0.0 && m_rttPrev < m_rttCur) ? m_rttPrev : m_rttCur; }
    void ForgetRoundTrip() { m_rttAt = -1.0; m_rttCur = 0.0; m_rttPrev = 0.0; }
    long long BudgetLowest() const;   /* BudgetOf(rate, lowest round trip) */
    // PROBE-START: P223 - the last closed window (read by the world server's P223 lines). LOG ONLY.
    double p223WinAt, p223WinDt; long long p223WinBytes; int p223WinKind;
    // PROBE-END: P223
private:
    double m_at;
    long long m_left;
    double m_rate;
    bool m_busy;
    bool m_others;   /* T-1168: some frame other than (or besides) record pieces waited in this window */
    bool m_raised;   /* MED-1: an others-only window raised the rate since the last measured record window (never set by the 3-argument Note) */
    double m_rttAt, m_rttCur, m_rttPrev;   /* T-1168 (c): the current bucket's start (-1 = none) and lowest, the previous bucket's lowest (s, 0 = none) */
};

/* The record bytes a link's network queue may hold at a drain rate of `bytesPerSec`: rate x (aheadSec + kAheadSec), between kBudgetMin
   and kBudgetMax. A Steam link knows its rate (the send rate it set on Steam) and counts only bytes Steam has not sent: aheadSec 0. */
inline long long BudgetOf(double bytesPerSec, double aheadSec)
{
    if (aheadSec < 0.0) aheadSec = 0.0;
    if (!(bytesPerSec > 0.0)) bytesPerSec = 0.0;
    const double b = bytesPerSec * (aheadSec + kAheadSec);
    if (b <= (double)kBudgetMin) return kBudgetMin;
    if (b >= (double)kBudgetMax) return kBudgetMax;
    return (long long)b;
}
inline long long Rate::Budget(double aheadSec) const { return BudgetOf(m_rate, aheadSec); }
/* T-1168 design (c): THE ALLOWANCE OF BOTH ENET ENDS - the confirmed drain rate x (the link's LOWEST round trip + kAheadSec), between
   kBudgetMin and kBudgetMax; both ends count bytes until the far end acknowledges them, so a round trip of them is in flight. */
inline long long Rate::BudgetLowest() const { return BudgetOf(m_rate, LowestRoundTrip()); }

/* T-1168 design (c) - THE BYTES A LINK'S FAR END HAS CONFIRMED, the world server's count for Rate (the game counts ENet's packet free
   callback instead, enet_transport.cpp SbOnPacketFree; a packet the server shares between games is freed once for all of them, so the
   server cannot count that way): every byte handed to ENet for the link less what ENet still holds for it - not yet sent (`unsent`:
   both outgoing lists' fragment lengths, plus open bundles) or sent and not yet acknowledged (`inTransit`: ENet's reliableDataInTransit).
   A resend moves a command out of the in-transit count and back into an outgoing list (protocol.c 1388-1392), so the sum holds. The
   count NEVER GOES BACK (Rate::Note restarts its window when it does): the largest value seen is kept - a bundle sealed into ENet carries
   a few header bytes the hand-over count did not have, which would read as a step back until acknowledged. ENet's in-transit count is a
   32-bit unsigned number; a read past 2^31 (a wrap under zero) is not believed and leaves the count as it was. */
class Confirmed
{
public:
    Confirmed() : m_total(0) {}
    static bool Wrapped(unsigned int inTransit) { return inTransit > 0x7FFFFFFFu; }
    long long Note(long long handed, long long unsent, unsigned int inTransit)
    {
        if (Wrapped(inTransit)) return m_total;
        const long long c = handed - unsent - (long long)inTransit;
        if (c > m_total) m_total = c;
        return m_total;
    }
    long long Total() const { return m_total; }
private:
    long long m_total;
};
/* What ENet holds for a link until acknowledged (the world server's budget count, as the game's netq_.bytes): unsent plus in transit;
   a wrapped in-transit read counts as nothing in transit. */
inline long long HeldBytes(long long unsent, unsigned int inTransit) { return unsent + (Confirmed::Wrapped(inTransit) ? 0 : (long long)inTransit); }

/* WHEN AN ENET LINE IS FULL, AND WHAT PEOPLE'S POSITIONS MAY TAKE OF IT THEN (sendbound.h Outbox SetPace holds them to it).
   Positions go out without the guarantee, so nothing at the far end answers them and ENet's window does not slow them: on a line too
   small for them they fill its queue, and the guaranteed messages are lost there with them.
   FULL is read from what ENet found lost (an answer that only came late is no loss), never from the round trip. A slot lasts kPaceSlotSec,
   or longer until kPaceSlotSends guaranteed sendings are in it, at most kPaceSlotMaxSec; it is LOSSY when at least kPaceLostMin of them
   were lost and these are kPaceLossPct or more, and the line is full when kPaceLossySlots of the last kPaceSlots slots are. A radio line's
   1 to 2 % spread over the time does not reach that.
   A FAR END THAT STANDS STILL (a game's long frame, a game loading its world) answers everything late, after ENet sent it again: late
   answers beyond their own slot's losses are taken from the slots before it, newest first, so only the newest slot can hold losses that
   are not settled yet. A slot in which nothing at all was answered while something was under way says nothing about the line; its sendings
   and losses are judged with the next slot's, which holds their answers.
   WHAT THE LINE DELIVERS: the guaranteed bytes answered plus the positions' bytes at the share of the guaranteed sendings that arrived, over
   the last kPaceSlots slots.
   THE POSITIONS' SHARE while the line is full: while guaranteed messages wait, a fixed quarter of that (kPaceShare); otherwise all the
   guaranteed ones leave, but never under half of it (kPaceShareAlone). What they leave is taken from the bytes sent while the line loses
   under kPaceLossPct (a steady loss of its own does not cut it slot after slot), and while positions wait it grows by kPaceRaise a slot
   from what it was: a line that has become faster is found so. At kPaceLossPct and more it is taken from the bytes delivered. The
   guaranteed messages are held by their budget (Rate) and by ENet's window, and grow into what is left. So neither starves the other: this
   is the fixed budget per second that games give a connection, with its measure taken from the line instead of from a setting, and the
   split a fixed share instead of a priority for each person.
   NO LONGER FULL: kPaceQuietSlots slots in a row under kPaceLossPct in which the positions had all they asked for - none waited longer than
   kPaceWaitSec, and a newer one replaced a waiting one for at most kPaceHeldPct of their bytes. (Everybody is reported in one burst, and a
   burst spread over a moment is no want: it has gone out before the next one, and nothing is replaced.) So a line is let go only when it
   already carries, at a loss under kPaceLossPct, what positions get when nothing holds them; a line far too small keeps replacing them and
   stays full. A line only just too small fills again: each time that happens within kPaceCalmSec of its release the slots asked for double,
   up to kPaceQuietMost, so it is tried ever more seldom. Waiting for them costs people nothing, as their positions have all they ask for. */
const double kPaceSlotSec = 0.5, kPaceSlotMaxSec = 2.0, kPaceShare = 0.25, kPaceShareAlone = 0.5, kPaceRaise = 1.10, kPaceMinPerSec = 4096.0, kPaceWaitSec = 0.5, kPaceCalmSec = 60.0;
enum { kPaceSlots = 4, kPaceLossySlots = 3, kPaceSlotSends = 30, kPaceLostMin = 4, kPaceLossPct = 10, kPaceHeldPct = 10, kPaceQuietSlots = 4, kPaceQuietMost = 128 };
class Pace
{
public:
    Pace() : m_at(-1.0), m_n(0), m_quiet(0), m_need(kPaceQuietSlots), m_times(0), m_leftAt(-1.0), m_ticks(0), m_waitTicks(0), m_waitMax(0.0), m_full(false), m_line(0.0), m_pos(0.0) {}
    /* What is counted since the connection began: guaranteed bytes answered, bytes gone without the guarantee, bytes of waiting positions a
       newer one replaced; ENet's sendings of guaranteed packets, how many no answer came to in time, how many of those were answered late. */
    struct Counts { long long answered, loose, replaced; unsigned int sent, unanswered, late; Counts() : answered(0), loose(0), replaced(0), sent(0), unanswered(0), late(0) {} };
    /* Each tick: the counts, the guaranteed bytes under way now, whether guaranteed messages wait in the send line, and how long the first
       position there has waited (s, 0 = none waits). A count that went back (a new connection) starts the slot again. */
    void Note(double now, const Counts& c, long long underWay, bool othersWait, double positionWait)
    {
        if (m_at < 0.0 || now < m_at || c.answered < m_base.answered || c.loose < m_base.loose || c.replaced < m_base.replaced || c.sent < m_base.sent || c.unanswered < m_base.unanswered || c.late < m_base.late) { Begin(now, c); return; }
        ++m_ticks; if (othersWait) ++m_waitTicks;
        if (positionWait > m_waitMax) m_waitMax = positionWait;
        const double dt = now - m_at;
        if (dt < kPaceSlotSec || (dt < kPaceSlotMaxSec && c.sent - m_base.sent < (unsigned int)kPaceSlotSends)) return;
        Slot s; s.sec = dt; s.answered = c.answered - m_base.answered; s.loose = c.loose - m_base.loose; s.sent = c.sent - m_base.sent; s.lost = c.unanswered - m_base.unanswered;
        if (s.answered == 0 && underWay > 0)
        {   /* its losses wait for their answers */
            Counts from = c; from.sent = m_base.sent; from.unanswered = m_base.unanswered; from.late = m_base.late;
            Begin(now, from);
            return;
        }
        unsigned int late = c.late - m_base.late;
        const long long replaced = c.replaced - m_base.replaced;
        const bool others = m_waitTicks * 2 > m_ticks, some = m_waitMax > 0.0, held = m_waitMax > kPaceWaitSec || replaced * 100 > s.loose * (long long)kPaceHeldPct;
        Begin(now, c);
        for (int i = kPaceSlots - 1; i > 0; --i) m_slot[i] = m_slot[i - 1];
        m_slot[0] = s; if (m_n < kPaceSlots) ++m_n;
        int lossy = 0;
        Slot a; a.sec = 0.0;
        for (int i = 0; i < m_n; ++i)
        {
            Slot& x = m_slot[i];
            const unsigned int back = late < x.lost ? late : x.lost;
            x.lost -= back; late -= back;
            if (x.lost >= (unsigned int)kPaceLostMin && x.lost * 100 >= x.sent * (unsigned int)kPaceLossPct) ++lossy;
            a.sec += x.sec; a.answered += x.answered; a.loose += x.loose; a.sent += x.sent; a.lost += x.lost;
        }
        const double lossShare = a.sent == 0 ? 0.0 : (a.lost >= a.sent ? 1.0 : (double)a.lost / (double)a.sent);
        const bool lossyNow = lossShare * 100.0 >= (double)kPaceLossPct;
        m_line = ((double)a.answered + (double)a.loose * (1.0 - lossShare)) / a.sec;
        if (!m_full && lossy < kPaceLossySlots) return;
        const bool was = m_full;
        if (!m_full) 
        {
            m_full = true; m_quiet = 0; ++m_times;
            const bool soon = m_leftAt >= 0.0 && now - m_leftAt < kPaceCalmSec;
            m_need = !soon ? (int)kPaceQuietSlots : (m_need * 2 < (int)kPaceQuietMost ? m_need * 2 : (int)kPaceQuietMost);
        }
        const double sure = (double)a.answered / a.sec, gone = (double)a.loose / a.sec;   /* gone = the positions' bytes sent, delivered or not */
        double left = lossyNow ? m_line - sure : gone;
        if (was && !lossyNow && some && m_pos * kPaceRaise > left) left = m_pos * kPaceRaise;
        m_pos = (others ? kPaceShare : kPaceShareAlone) * m_line;
        if (!others && left > m_pos) m_pos = left;
        if (m_pos < kPaceMinPerSec) m_pos = kPaceMinPerSec;
        m_quiet = !lossyNow && !held ? m_quiet + 1 : 0;
        if (m_quiet >= m_need) { m_full = false; m_n = 0; m_leftAt = now; }
    }
    bool Full() const { return m_full; }
    int Times() const { return m_times; }                    /* how often the line became full since the connection began */
    double LinePerSec() const { return m_line; }             /* what the line delivers, bytes per second */
    double PositionsPerSec() const { return m_pos; }         /* what positions may take of it (the last full state's) */
private:
    struct Slot { double sec; long long answered, loose; unsigned int sent, lost; Slot() : sec(0.0), answered(0), loose(0), sent(0), lost(0) {} };
    void Begin(double now, const Counts& c) { m_at = now; m_base = c; m_ticks = 0; m_waitTicks = 0; m_waitMax = 0.0; }
    double m_at; Counts m_base; Slot m_slot[kPaceSlots]; int m_n, m_quiet, m_need, m_times; double m_leftAt; long long m_ticks, m_waitTicks; double m_waitMax; bool m_full; double m_line, m_pos;
};

/* T-1118 (b) stage 2 - A LINK THAT HANDS PIECES ON (the host's Steam bridge: from the world server to a Steam joiner and back). The
   bridge never sees a cut frame whole, so it cannot read a barrier's type from the CHUNK it hands on; this remembers the type from
   each frame's first piece and says which piece is the LAST of a barrier frame - that piece is put on the far side as the barrier.
   Why the last: the sender holds every live frame put after a barrier until the barrier's last piece has gone, so on the wire those
   live frames come after that piece; live frames between the pieces were put before the barrier and may pass it. A last piece of a
   frame whose first piece was not seen here is a barrier too (the safe side: it only holds live frames a little). */
/* A LIVE frame's pieces too: what they hold back is read from the frame itself, so the pieces of a frame of the LIVE line are copied here
   until its last one, which is put with the characters of the whole frame (Live / Last / Frame, sendbound.h HandOnItem): they may lie in
   any piece. Only the last piece needs them: the sender lets a later message about them go after that piece. A LIVE frame whose envelope
   its first piece does not show is not followed, and its last piece is a barrier. */
enum { kPieceNone = 0, kPieceMore = 1, kPieceLast = 2 };   /* sendbound.h Item.piece: no piece handed on / more of its frame follow / the last of its frame */
class HandOn
{
public:
    HandOn() : m_type(0), m_open(false), m_live(false), m_unread(false), m_last(true) {}
    void Reset() { m_type = 0; m_open = false; m_live = false; m_unread = false; std::vector<char>().swap(m_frame); }
    /* The piece LastOfBarrier just read: it belongs to a frame of the LIVE line / it is the last of its frame / that frame's bytes so far
       (its header included; the whole frame at the last piece), kept until the next first piece or Reset. */
    bool Live() const { return m_live; }
    bool Last() const { return m_last; }
    const std::vector<char>& Frame() const { return m_frame; }
    /* One CHUNK's payload handed on toward `dir` (kDirUp / kDirDown): true = put it as a barrier. */
    bool LastOfBarrier(const char* p, size_t n, int dir)
    {
        m_last = true;
        if (p == 0 || n <= kChunkHeader) { Reset(); return false; }
        unsigned int total = 0, at = 0;
        std::memcpy(&total, p, 4);
        std::memcpy(&at, p + 4, 4);
        const char* body = p + kChunkHeader;
        const size_t bytes = n - kChunkHeader;
        if (at == 0)
        {
            Reset();
            m_type = (unsigned char)body[0]; m_open = true;
            if (m_type == kTypeLive)
            {
                const size_t head = kFrameHeader + (dir == kDirUp ? kLiveUpHeader : kLiveDownHeader);
                const int line = bytes < head || (size_t)total > kJoinMax ? -1 : LineOf(m_type, body + kFrameHeader, bytes - kFrameHeader, dir);
                m_live = line == kLineLive;
                m_unread = line != kLineLive && line != kLineRest;
            }
        }
        else if (!m_open || (m_live && (size_t)at != m_frame.size())) Reset();   /* its first piece, or one between, was not seen here */
        if (m_live) m_frame.insert(m_frame.end(), body, body + bytes);
        m_last = (size_t)at + bytes >= (size_t)total;
        if (!m_last) return false;   /* more pieces follow */
        const bool barrier = !m_open || m_unread || IsBarrier(m_type, dir);
        m_open = false;   /* m_live and m_frame stay for the caller */
        return barrier;
    }
private:
    unsigned int m_type;
    bool m_open, m_live, m_unread, m_last;
    std::vector<char> m_frame;
};

/* THE AREAMAP REPEAT. The world server sends every game its AREAMAP (35) every second and PLAYERSECTORS (37) right after it. The
   game judges zone records against the holders in its latest map, so a map whose CONTENT changed is a barrier (live frames put after
   it never pass it). A map whose bytes equal the last one put on the link changes nothing at the game but
   the map's 5-second clock (every holder answer reads -1 once the last map is over 5 s old) - yet as a barrier it would hold every
   later live message behind the whole of a big download, about a second into it. MAPS AND SECTORS ARE LATEST-VALUE: the game applies
   each map whole (store.cpp ~22985), so a newer map makes every earlier one not yet started redundant. So, per link (Reset at a new
   connection; Forget after a refused send), the line (MapLine):
     - the FIRST map since the last Reset or Forget: REST, a barrier - kMapChanged. At an admission the world server puts it right behind
       the CLOCK, the player list and the PLAYER_GONE rows (store_main.cpp OnHello), in front of the opening tables, so REST does not
       hold it behind them; the player list the map is judged by stays ahead of it;
     - any later map while the link's first map still waits on the REST line, while an AREAMAP or a PLAYERSECTORS there is partly sent,
       or when it is over one piece (the LIVE line never cuts): REST - kMapChanged (a barrier) when its bytes differ from the last map
       put here, else kMapRepeatRest (no barrier);
     - otherwise the LIVE line, in put order - kMapChangedLive (a barrier: every live frame put after it stays behind it) when its
       bytes differ, else kMapRepeatLive. T-1320 fix 3 fold 1 (H1): such a map REMOVES every AREAMAP and PLAYERSECTORS still waiting on
       the REST line not started, except one put before a waiting WELCOME or PLAYER_GONE (sendbound.h Outbox::Put) - so a waiting map
       never makes a later one wait behind the REST line; a removed changed map's area set and put order pass to the new map (it holds
       what that one held, and takes its place in put order);
     - a PLAYERSECTORS goes LIVE right after any map that went LIVE, changed or not, when none waits on the REST line and it goes
       whole; otherwise REST - so it never arrives ahead of its own map, nor ahead of an earlier PLAYERSECTORS still on REST.
   On the world server a changed map carries the areas whose holder it changes against LastMap (sendbound.h MapHolderChange) and holds
   only those areas' answer RECORDs on the ANSWER-BULK line; after a Forget the last map the game holds is not known (PrevUnknown):
   the next map holds every area.
   A link that hands frames on (the host's Steam bridge) sees a big map only as CHUNK pieces: the first piece of an AREAMAP or a
   PLAYERSECTORS forgets everything remembered here (Reset), so the next whole one is a first map (REST, behind those pieces - the
   safe side). Frames are whole frames, header included. */
enum { kMapChanged = 0, kMapRepeatLive = 1, kMapRepeatRest = 2, kMapChangedLive = 3 };
/* T-1320 fix 3 fold 1: an AREAMAP's line decision (MapRepeat::Map). changed = its bytes differ from the last map put on the link; first
   = no map was put on it since the last Reset / Forget; firstWaiting = the link's first map still waits on its REST line (whole or
   partly cut); partly = an AREAMAP or a PLAYERSECTORS on that line is partly sent; cuts = it is over one piece (CutsInto). */
inline int MapLine(bool changed, bool first, bool firstWaiting, bool partly, bool cuts)
{
    if (first) return kMapChanged;
    if (firstWaiting || partly || cuts) return changed ? kMapChanged : kMapRepeatRest;
    return changed ? kMapChangedLive : kMapRepeatLive;
}
/* THE PLAYER LIST (PLAYERS 54) WHILE A GAME'S OPENING TABLES STILL WAIT. An area whose holder the list does not show in the world is frozen
   at the game (areadrop.h AreaFrozenDecide), and a player who comes into the world during a slow opening is shown by the next list
   alone. So while the opening tables wait on the link's REST line a new list goes LIVE - unless an earlier list still waits on REST
   (it would arrive after the newer one) or the frame is over one piece (the LIVE line never cuts). Otherwise REST. A PLAYER_GONE put
   before the list still holds it (a barrier), and one put after it still leaves after it (the LIVE line goes first). */
inline int RosterLine(bool openingWaits, bool rosterWaits, bool cuts) { return (openingWaits && !rosterWaits && !cuts) ? (int)kLineLive : (int)kLineRest; }
class MapRepeat
{
public:
    MapRepeat() : m_haveMap(false), m_haveSectors(false), m_mapLive(false), m_everMap(false), m_prevUnknown(false), m_lastFirst(false) {}
    void Reset() { m_map.clear(); m_sectors.clear(); m_haveMap = false; m_haveSectors = false; m_mapLive = false; m_everMap = false; m_prevUnknown = false; m_lastFirst = false; }
    /* T-1320 fix 3 fold 1 (LOW a): a frame on this link was refused - the game holds SOME earlier map, not known which (the refused frame
       may have been the last map put here): forget as Reset does (the next map is a first map, on REST) and mark the last map unknown, so
       the world server's next changed map holds every area (PrevUnknown) instead of comparing against an empty map. */
    void Forget() { Reset(); m_prevUnknown = true; }
    /* T-1320 (b): the last AREAMAP put on this link (whole frame), 0 = none since the last Reset - read before Classify replaces it */
    const std::vector<char>* LastMap() const { return m_haveMap ? &m_map : 0; }
    /* T-1320 fix 3 fold 1: no map was put since a Forget - the game's last map is not known (read before Classify) */
    bool PrevUnknown() const { return m_prevUnknown; }
    /* T-1320 fix 3 fold 1: the last AREAMAP classified was the link's first since the last Reset / Forget (sendbound.h Item.mapFirst) */
    bool LastFirst() const { return m_lastFirst; }
    /* An AREAMAP put on this link; firstWaiting / partly as MapLine. */
    int Map(const char* frame, size_t n, bool firstWaiting, bool partly)
    {
        if (frame == 0 || n == 0) { Reset(); return kMapChanged; }
        const bool changed = !Same(m_haveMap, m_map, frame, n), first = !m_everMap;
        const int v = MapLine(changed, first, firstWaiting, partly, CutsInto(n));
        if (changed) { m_map.assign(frame, frame + n); m_haveMap = true; }
        m_everMap = true; m_prevUnknown = false; m_lastFirst = first;
        m_mapLive = v == kMapRepeatLive || v == kMapChangedLive;
        return v;
    }
    /* A PLAYERSECTORS put on this link: true = the LIVE line - right after a map that went LIVE (changed or not; T-1320 fix 3 fold 1: the
       changed-map test is gone), when none waits on the REST line and it goes whole (it stays right behind its own map: store_main.cpp
       puts the map just before it). Its bytes are remembered either way. */
    bool SectorsLive(const char* frame, size_t n, bool sectorsWaiting)
    {
        const bool mapLive = m_mapLive;
        m_mapLive = false;
        if (frame == 0 || n == 0) { m_sectors.clear(); m_haveSectors = false; return false; }
        if (!Same(m_haveSectors, m_sectors, frame, n)) { m_sectors.assign(frame, frame + n); m_haveSectors = true; }
        return mapLive && !sectorsWaiting && !CutsInto(n);
    }
    /* One guaranteed frame toward a game, whole (header included). An AREAMAP or a PLAYERSECTORS: *line and *barrier set as above,
       true (firstWaiting / partly: MapLine; sectorsWaiting: a PLAYERSECTORS waits on the REST line, whole or partly cut). A CHUNK (a link
       handing pieces on): the first piece of an AREAMAP or a PLAYERSECTORS forgets what is remembered; false, *line and *barrier
       untouched. Any other frame: false, untouched. */
    bool Classify(unsigned int type, const char* frame, size_t n, bool firstWaiting, bool partly, bool sectorsWaiting, int* line, bool* barrier)
    {
        if (type == kMsgChunk)
        {
            if (frame != 0 && n > kFrameHeader + kChunkHeader)
            {
                unsigned int at = 0;
                std::memcpy(&at, frame + kFrameHeader + 4, 4);
                const unsigned int inner = (unsigned char)frame[kFrameHeader + kChunkHeader];
                if (at == 0 && (inner == kTypeAreaMap || inner == kTypePlayerSectors)) Reset();
            }
            return false;
        }
        if (type == kTypeAreaMap)
        {
            const int v = Map(frame, n, firstWaiting, partly);
            *line = (v == kMapRepeatLive || v == kMapChangedLive) ? kLineLive : kLineRest;
            *barrier = v == kMapChanged || v == kMapChangedLive;
            return true;
        }
        if (type == kTypePlayerSectors)
        {
            *line = SectorsLive(frame, n, sectorsWaiting) ? kLineLive : kLineRest;
            *barrier = false;
            return true;
        }
        return false;
    }
private:
    static bool Same(bool have, const std::vector<char>& last, const char* frame, size_t n)
    {
        return have && last.size() == n && std::memcmp(&last[0], frame, n) == 0;
    }
    std::vector<char> m_map, m_sectors;
    bool m_haveMap, m_haveSectors;
    bool m_mapLive;       /* the last AREAMAP put here since the last PLAYERSECTORS went LIVE */
    bool m_everMap;       /* T-1320 fix 3 fold 1: a map was put here since the last Reset / Forget (the next one is not the first) */
    bool m_prevUnknown;   /* T-1320 fix 3 fold 1: Forget ran and no map was put since (PrevUnknown) */
    bool m_lastFirst;     /* T-1320 fix 3 fold 1: LastFirst */
};

/* What a link's waiting line did (sendbound.h Outbox fills it in live-first mode; DrainStats hands it over): chunks = CHUNK messages
   cut, cutFrames = frames cut into them, livePassed = live frames that went to the network while record (REST) frames waited ahead of
   them, liveWaited = live frames that waited at all, liveWaitMaxSec = the longest a live frame waited, barrierHeld = times a live frame
   was held because a barrier waited ahead of it; announceQueued / announceSent = announcements (ANNOUNCE line) that waited / left
   the line, announceWaitMaxSec = the longest an announcement waited on the ANNOUNCE line, gateHeld = live frames held behind an
   announcement of a character they name (their wait counts in liveWaited / liveWaitMaxSec when they leave).
   T-1118 (c): bulkQueued / bulkSent = frames that waited on / left the BULK line, bulkHeld = live frames held behind a waiting BULK
   frame naming one of their characters (also counted in gateHeld), bulkBySize / bulkByShare / bulkBySticky = frames moved off the
   LIVE line (straight out or waiting) by each reason, liveAheadMaxBytes = the most bytes the network held when a guaranteed live frame
   was handed to it, bulkWaitMaxSec = the longest a frame waited on the BULK line. */
struct Stats
{
    long long chunks, cutFrames, livePassed, liveWaited, barrierHeld, announceQueued, announceSent, gateHeld;
    double liveWaitMaxSec, announceWaitMaxSec;
    long long bulkQueued, bulkSent, bulkHeld, bulkBySize, bulkByShare, bulkBySticky, liveAheadMaxBytes;
    double bulkWaitMaxSec;
    Stats() : chunks(0), cutFrames(0), livePassed(0), liveWaited(0), barrierHeld(0), announceQueued(0), announceSent(0), gateHeld(0),
              liveWaitMaxSec(0.0), announceWaitMaxSec(0.0), bulkQueued(0), bulkSent(0), bulkHeld(0), bulkBySize(0), bulkByShare(0),
              bulkBySticky(0), liveAheadMaxBytes(0), bulkWaitMaxSec(0.0) {}
    void Add(const Stats& s)
    {
        chunks += s.chunks; cutFrames += s.cutFrames; livePassed += s.livePassed; liveWaited += s.liveWaited; barrierHeld += s.barrierHeld;
        announceQueued += s.announceQueued; announceSent += s.announceSent; gateHeld += s.gateHeld;
        if (s.liveWaitMaxSec > liveWaitMaxSec) liveWaitMaxSec = s.liveWaitMaxSec;
        if (s.announceWaitMaxSec > announceWaitMaxSec) announceWaitMaxSec = s.announceWaitMaxSec;
        bulkQueued += s.bulkQueued; bulkSent += s.bulkSent; bulkHeld += s.bulkHeld;
        bulkBySize += s.bulkBySize; bulkByShare += s.bulkByShare; bulkBySticky += s.bulkBySticky;
        if (s.liveAheadMaxBytes > liveAheadMaxBytes) liveAheadMaxBytes = s.liveAheadMaxBytes;
        if (s.bulkWaitMaxSec > bulkWaitMaxSec) bulkWaitMaxSec = s.bulkWaitMaxSec;
    }
    /* The maxima restart at each REPORT (the callers' own liveWaitMaxSec / announceWaitMaxSec restart beside these). */
    void RestartBulkMaxima() { liveAheadMaxBytes = 0; bulkWaitMaxSec = 0.0; }
};
/* T-1118 (c): the BULK line's fields, appended at the end of every liveFirst[...] report token (the game's ENet and Steam links, the
   Steam total, the bridge's links, the world server): the names (each with its leading comma) and the values in the same order. */
inline std::string BulkTokenNames() { return ",bulkQueued,bulkSent,bulkHeld,bulkBySize,bulkByShare,bulkBySticky,bulkMaxWaitMs,liveAheadMaxBytes"; }
inline std::string BulkTokenValues(const Stats& s)
{
    std::ostringstream o;
    o << "," << s.bulkQueued << "," << s.bulkSent << "," << s.bulkHeld << "," << s.bulkBySize << "," << s.bulkByShare << "," << s.bulkBySticky
      << "," << (long long)(s.bulkWaitMaxSec * 1000.0) << "," << s.liveAheadMaxBytes;
    return o.str();
}

}   /* namespace livefirst */

#endif   /* SW_LIVEFIRST_H */

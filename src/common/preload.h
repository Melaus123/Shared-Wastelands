/* src/common/preload.h - T-346 slice 1 (owner decisions 255-256, 2026-09-30): THE RECORDS BEFORE THE LOAD (world-server
 * protocol 67). Pure: the world server (src/coop-store/store_main.cpp), the plugin (src/coop-plugin/store.cpp) and the offline
 * suite (src/coop-test) compile this same header.
 *
 * WHY IT EXISTS. Since T-313 a game is sent records only once its world is running (recordfeed.h), so a returning game's load
 * swaps (squad files in detour_loadFromDisk, area files in detour_sfsReadFile) used this game's record table as it last heard
 * it - anything another player changed while this one was away was not in the world as first built. Owner decision 255: this
 * game's copy is only a cache, brought up to date BEFORE the world loads; decision 256 (a): the loading screen may wait.
 *
 * THE EXCHANGE. Four more kinds inside RECORD_FEED (58), after recordfeed.h's 1-4, on reliable channel 0:
 *   up   5 INDEX_ASK  {u32 token, str afterKey, u8 aoiVersion (1 | 2), u8 ring, u16 n, n * (u8 x, u8 y) [, str town]}   the next page of the
 *                                                     world server's record INDEX after that key ("" first). The areas are
 *                                                     this game's area list (its area file, areafile.h); n = 0 (ring 0) when
 *                                                     it has none. The world server only counts the rows against them; the
 *                                                     game itself picks the rows it fetches (PreRowChoose). aoiVersion 2
 *                                                     (T-1365, protocol 157) adds town: a NEW GAME's start record's town
 *                                                     reference (its record id), whose areas the world server names on its
 *                                                     answer (starttown.h); version 1 = no town
 *   down 6 INDEX_PAGE {u32 token, u8 last, u32 n, n * (str key, u64 fileStamp, u64 posAt, u8 x, u8 y, u32 bytes, u8 flags), u16 t, t * (u8 x, u8 y)}   keys
 *                                                     ascending; x,y = the record's area (0xFF,0xFF = none: no area in its
 *                                                     key and no usable position); bytes = its payload's size; flags bit 0
 *                                                     (kPreRowOwn, T-985 C2b fold 3) = a group record whose faction field carries a
 *                                                     name of the asking game's player faction (PreAskerFactionNames: its own, and
 *                                                     the clash and placeholder names a stand-in for the asker's slot takes on
 *                                                     another game), fetched wherever it is (no other bit is valid); fileStamp = the
 *                                                     record's file time (0 = a position-only record), posAt = its position's;
 *                                                     t pairs (T-1365, protocol 157) = the areas of the asked town's placements
 *                                                     (the first page of an ask naming a town; none on any other page, and none
 *                                                     when no area record's note names that town)
 *   up   7 FETCH      {u32 token, u8 resume, u32 n, n * str key}   send these records now (n <= kPreFetchBatch); resume = 1:
 *                                                     the rest of a batch the last FETCH_END cut short (the world server writes
 *                                                     its queue out only on a batch's first FETCH, as the feed on its first page)
 *   down 8 FETCH_END  {u32 token, u32 answered, u32 sent} after the RECORDs (28) that answer that FETCH - the same RECORDs the
 *                                                     feed sends (SendRecordTo), so ordered before this on the one channel.
 *                                                     answered = how many of the FETCH's keys, from the first, this answer
 *                                                     covers: the world server stops once about coopfeed::kFeedPageBytes went out
 *                                                     (always at least one key); the game settles only those and asks again for
 *                                                     the rest (T-346 fold 1, review 2026-09-30 MED: no byte limit before)
 * The game asks at the title, with its load posted and held in the save-request pump (store.cpp SaveRequestPumpBody, under the
 * loading screen SaveManager::load turned on), takes every record the index names NEWER than its own table (PreWant), writes the
 * fetched records into its mirror only (no engine memory - there is no world), and lets the load go when every batch is
 * answered (T-1279: with no time bound while the link is up - PreWaitDecide). A world server one protocol behind would count the
 * new kinds as malformed and never answer, so the pair SHIPS TOGETHER (protocol 66 -> 67). T-1279 (design B): the fetch keeps the
 * ring (T-1175) - an area loaded later in the session waits for its own record at its load (areafresh.h kWaitRecord).
 *
 * WIRE: u8 kind, three zero bytes, then the kind's fields, little-endian (recordfeed.h's helpers); a string is u32 length + bytes
 * (<= coopfeed::kFeedKeyMax). Nothing may follow the last field. */
#ifndef COOP_COMMON_PRELOAD_H
#define COOP_COMMON_PRELOAD_H

#include <cstddef>
#include <cstdio>   /* T-1390: std::sprintf (PreMbText) */
#include <map>
#include <set>
#include <string>
#include <vector>
#include "recordfeed.h"
#include "slotwire.h"   /* T-985 C2b fold 3: coopslot::StandInClashName, PlaceholderName - the names a stand-in for the asker's slot carries */
#include "profiles.h"   /* T-985 C2b fold 3: coopprof::FactionForRow - a name in a profile row's form */

namespace cooppre {

const unsigned int kPreProtocol = 232;   /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries kinds 5-8 (checked against coopfeed::kFeedProtocol) */







enum { kPreIndexAsk = 5, kPreIndexPage = 6, kPreFetch = 7, kPreFetchEnd = 8 };
const size_t kPreIndexPageEntries = 4096;          /* at most this many index rows a page */
const size_t kPreIndexPageBytes = 512u * 1024u;    /* and about this many bytes */
const size_t kPreFetchBatch = 256;                 /* keys per FETCH */
const unsigned int kPreWaitNoteMs = 60000;         /* T-1279 (owner decision 1580 a): NOT a bound - a held load says it is still held every
                                                      this many ms; the load waits for the world server's records with no time limit */
const int kPreGrid = 64;                           /* an area is x,y on the 64 x 64 grid (areafile.h, liverelay.h) */
const int kPreRing = 2;                            /* the ring round the area list that the load's fetch covers (areafile::kRing) */
const int kPreRingMax = 8;                         /* the widest ring an INDEX_ASK may name */
const size_t kPreAreaMax = 4096;                   /* the most areas an INDEX_ASK may carry (areafile::kMaxAreas) */
const unsigned int kPreAoiVersion = 1u;            /* INDEX_ASK's area field */
const unsigned int kPreAoiVersionTown = 2u;        /* T-1365: the area field followed by a NEW GAME's start town (its record id) */
const int kPreNoArea = -1;                         /* an index row's x and y when its record has no area */
const unsigned int kPreRowOwn = 1u;                /* T-985 C2b fold 3: index row flag - a group record carrying a name of the asking game's player faction (PreAskerFactionNames, PreRowOfAskersFaction) */
const unsigned int kPreRowSeq = 0x80u;             /* T-1587 (protocol 208): index row flag - the row carries the world server's version of the record (8 bytes after the flag byte); a row without it (an older world server's) reads as version 0, not known */
const unsigned int kPreRowFlagsKnown = kPreRowOwn | kPreRowSeq;   /* every row flag this build knows; a row with another is refused */

struct IndexEntry
{
    std::string key;
    unsigned long long fileStamp, posAt;
    int ax, ay;              /* the record's area (kPreNoArea, kPreNoArea = none) */
    unsigned int bytes;      /* its payload's size on the world server (0 = none or not known) */
    unsigned int flags;      /* kPreRowOwn (T-985 C2b fold 1); kPreRowSeq is the wire's alone - never kept here */
    unsigned long long seq;  /* T-1587: the world server's version of the record (its seq); 0 = not known (an older world server's row) */
    IndexEntry() : fileStamp(0ULL), posAt(0ULL), ax(kPreNoArea), ay(kPreNoArea), bytes(0u), flags(0u), seq(0ULL) {}
    IndexEntry(const std::string& k, unsigned long long f, unsigned long long p) : key(k), fileStamp(f), posAt(p), ax(kPreNoArea), ay(kPreNoArea), bytes(0u), flags(0u), seq(0ULL) {}
    IndexEntry(const std::string& k, unsigned long long f, unsigned long long p, int x, int y, unsigned int b) : key(k), fileStamp(f), posAt(p), ax(x), ay(y), bytes(b), flags(0u), seq(0ULL) {}
};
struct PreMsg
{
    unsigned int kind, token, last, resume, answered, sent;   /* resume: FETCH; answered, sent: FETCH_END */
    std::string key;                    /* INDEX_ASK: afterKey */
    unsigned int ring;                  /* INDEX_ASK: the ring the game fetches round its areas (0 with no areas) */
    std::vector<int> areas;             /* INDEX_ASK: the game's area list, x,y pairs (empty = none) */
    std::string town;                   /* INDEX_ASK (aoiVersion 2, T-1365): a NEW GAME's start town record id ("" = none) */
    std::vector<int> townAreas;         /* INDEX_PAGE (T-1365): the asked town's areas, x,y pairs (empty = none) */
    std::vector<IndexEntry> entries;    /* INDEX_PAGE */
    std::vector<std::string> keys;      /* FETCH */
    PreMsg() : kind(0), token(0), last(0), resume(0), answered(0), sent(0), ring(0) {}
};

/* one of this header's kinds (the caller then decodes it); recordfeed.h's FeedDecode refuses them */
inline bool IsPreKind(const char* p, size_t n)
{
    if (p == 0 || n < coopfeed::kFeedHeader || p[1] != 0 || p[2] != 0 || p[3] != 0) return false;
    const unsigned int k = (unsigned int)(unsigned char)p[0];
    return k >= (unsigned int)kPreIndexAsk && k <= (unsigned int)kPreFetchEnd;
}

inline bool PreAreaOnGrid(int x, int y) { return x >= 0 && x < kPreGrid && y >= 0 && y < kPreGrid; }
/* areas = x,y pairs, each on the grid, at most kPreAreaMax (empty = no list: ring is sent as 0). Anything else is not encodable
   (appends nothing). */
inline bool PreEncodeIndexAsk(std::vector<char>* b, unsigned int token, const std::string& afterKey, int ring, const std::vector<int>& areas, const std::string& town)
{
    if (afterKey.size() > coopfeed::kFeedKeyMax || town.size() > coopfeed::kFeedKeyMax || ring < 0 || ring > kPreRingMax || areas.size() % 2 != 0 || areas.size() / 2 > kPreAreaMax) return false;
    for (size_t k = 0; k < areas.size(); k += 2) if (!PreAreaOnGrid(areas[k], areas[k + 1])) return false;
    coopfeed::FeedHead(b, kPreIndexAsk); coopfeed::FeedPut32(b, token); coopfeed::FeedPutKey(b, afterKey);
    const unsigned int n = (unsigned int)(areas.size() / 2);
    b->push_back((char)(town.empty() ? kPreAoiVersion : kPreAoiVersionTown)); b->push_back((char)(areas.empty() ? 0 : ring));
    b->push_back((char)(n & 0xFFu)); b->push_back((char)((n >> 8) & 0xFFu));
    for (size_t k = 0; k < areas.size(); k += 2) { b->push_back((char)areas[k]); b->push_back((char)areas[k + 1]); }
    if (!town.empty()) coopfeed::FeedPutKey(b, town);   /* T-1365: version 2 only */
    return true;
}
/* an INDEX_ASK with an area list and no town (version 1) */
inline bool PreEncodeIndexAsk(std::vector<char>* b, unsigned int token, const std::string& afterKey, int ring, const std::vector<int>& areas)
{
    return PreEncodeIndexAsk(b, token, afterKey, ring, areas, std::string());
}
/* an INDEX_ASK with no area list */
inline bool PreEncodeIndexAsk(std::vector<char>* b, unsigned int token, const std::string& afterKey)
{
    return PreEncodeIndexAsk(b, token, afterKey, 0, std::vector<int>());
}
/* entries with a key over the bound are not encodable - the whole page is refused (appends nothing) */
inline bool PreEncodeIndexPage(std::vector<char>* b, unsigned int token, bool last, const std::vector<IndexEntry>& es, const std::vector<int>& townAreas)
{
    for (size_t i = 0; i < es.size(); ++i) if (es[i].key.size() > coopfeed::kFeedKeyMax) return false;
    if (townAreas.size() % 2 != 0 || townAreas.size() / 2 > kPreAreaMax) return false;   /* T-1365: the town's areas, each on the grid */
    for (size_t k = 0; k < townAreas.size(); k += 2) if (!PreAreaOnGrid(townAreas[k], townAreas[k + 1])) return false;
    coopfeed::FeedHead(b, kPreIndexPage); coopfeed::FeedPut32(b, token); b->push_back(last ? (char)1 : (char)0);
    coopfeed::FeedPut32(b, (unsigned int)es.size());
    for (size_t i = 0; i < es.size(); ++i)
    {
        coopfeed::FeedPutKey(b, es[i].key); coopfeed::FeedPut64(b, es[i].fileStamp); coopfeed::FeedPut64(b, es[i].posAt);
        const bool on = PreAreaOnGrid(es[i].ax, es[i].ay);   /* an area off the grid goes as none */
        b->push_back(on ? (char)es[i].ax : (char)0xFF); b->push_back(on ? (char)es[i].ay : (char)0xFF);
        coopfeed::FeedPut32(b, es[i].bytes);
        const unsigned int fl = (es[i].flags & kPreRowOwn) | (es[i].seq != 0ULL ? kPreRowSeq : 0u);   /* T-1587: the version goes only when known */
        b->push_back((char)fl);
        if (es[i].seq != 0ULL) coopfeed::FeedPut64(b, es[i].seq);
    }
    const unsigned int t = (unsigned int)(townAreas.size() / 2);   /* T-1365 */
    b->push_back((char)(t & 0xFFu)); b->push_back((char)((t >> 8) & 0xFFu));
    for (size_t k = 0; k < townAreas.size(); k += 2) { b->push_back((char)townAreas[k]); b->push_back((char)townAreas[k + 1]); }
    return true;
}
/* an INDEX_PAGE naming no town areas */
inline bool PreEncodeIndexPage(std::vector<char>* b, unsigned int token, bool last, const std::vector<IndexEntry>& es)
{
    return PreEncodeIndexPage(b, token, last, es, std::vector<int>());
}
inline bool PreEncodeFetch(std::vector<char>* b, unsigned int token, bool resume, const std::vector<std::string>& keys)
{
    if (keys.size() > kPreFetchBatch) return false;
    for (size_t i = 0; i < keys.size(); ++i) if (keys[i].size() > coopfeed::kFeedKeyMax) return false;
    coopfeed::FeedHead(b, kPreFetch); coopfeed::FeedPut32(b, token); b->push_back(resume ? (char)1 : (char)0); coopfeed::FeedPut32(b, (unsigned int)keys.size());
    for (size_t i = 0; i < keys.size(); ++i) coopfeed::FeedPutKey(b, keys[i]);
    return true;
}
inline void PreEncodeFetchEnd(std::vector<char>* b, unsigned int token, unsigned int answered, unsigned int sent)
{
    coopfeed::FeedHead(b, kPreFetchEnd); coopfeed::FeedPut32(b, token); coopfeed::FeedPut32(b, answered); coopfeed::FeedPut32(b, sent);
}
/* ---- T-1557 F2450 (b) review fold: THE GAME'S MID-GAME FETCH ROAD (header-only and far-owner asks), its batches matched by token ----
   The world server echoes each FETCH's token in its FETCH_END (store_main.cpp OnPreload: PreEncodeFetchEnd(&b, m.token, ...)), so each
   batch carries its own token in kHoTokenBase's range (a held load's tokens count up from 1 and never reach it). A FETCH_END is matched to
   its batch by token, never by order: one with no batch of its token (extra, or from an old link) matches nothing and shifts nothing; the
   batches sent before the matched one got no FETCH_END (answers come in order on one reliable channel) and are handed back as lost, so
   their keys are asked again. No wire change. */
const unsigned int kHoTokenBase = 0x14210000u, kHoTokenMask = 0xFFFF0000u;
inline bool HoTokenOurs(unsigned int token) { return (token & kHoTokenMask) == kHoTokenBase; }
inline unsigned int HoTokenNext(unsigned int* seq)   /* never resets at a new link: an old link's FETCH_END matches no new batch */
{
    *seq = (*seq + 1u) & 0xFFFFu;
    if (*seq == 0u) *seq = 1u;
    return kHoTokenBase | *seq;
}
struct HoBatch { unsigned int token; std::vector<std::string> keys; HoBatch() : token(0) {} };
/* 1 = *out the batch `token` answers (removed, with every batch sent before it moved to *lost); 0 = no batch has this token (nothing changed) */
inline int HoBatchMatch(std::vector<HoBatch>* inFlight, unsigned int token, HoBatch* out, std::vector<HoBatch>* lost)
{
    for (size_t j = 0; j < inFlight->size(); ++j)
    {
        if ((*inFlight)[j].token != token) continue;
        lost->insert(lost->end(), inFlight->begin(), inFlight->begin() + j);
        *out = (*inFlight)[j];
        inFlight->erase(inFlight->begin(), inFlight->begin() + j + 1);
        return 1;
    }
    return 0;
}
/* the keys of a matched batch judged at its FETCH_END, which the game applies after the records that came before it (one queue).
   answered = FETCH_END's answered (the keys covered, from the first), sent = its sent (the records it put on the wire); seen = the keys
   whose RECORD arrived on this game since the batch was sent. A covered key with a record seen is answered; a key past `answered` was
   cut at the answer's byte cap (asked again). A covered key with no record seen is one the world server does not hold - trusted only
   when the unseen covered keys are exactly answered - sent (PreFetchWalk: every held covered key is sent); otherwise it counts as
   answered (the copy here stays, the hold line says the answer brought no record). */
enum { kHoKeyAnswered = 0, kHoKeyNotHeld = 1, kHoKeyCut = 2, kHoKeyNoRecord = 3 };
inline void HoJudgeKeys(const std::vector<std::string>& keys, unsigned int answered, unsigned int sent, const std::set<std::string>& seen, std::vector<int>* out)
{
    out->assign(keys.size(), kHoKeyAnswered);
    size_t unseen = 0;
    for (size_t i = 0; i < keys.size() && i < (size_t)answered; ++i) if (seen.find(keys[i]) == seen.end()) ++unseen;
    const bool trust = answered >= sent && unseen == (size_t)(answered - sent);
    for (size_t i = 0; i < keys.size(); ++i)
    {
        if (i >= (size_t)answered) (*out)[i] = kHoKeyCut;
        else if (seen.find(keys[i]) != seen.end()) (*out)[i] = kHoKeyAnswered;
        else (*out)[i] = trust ? kHoKeyNotHeld : kHoKeyNoRecord;
    }
}
/* the keys a FETCH can carry (PreEncodeFetch refuses a key over coopfeed::kFeedKeyMax): *ok asked now, *bad never askable */
inline void HoSplitAskable(const std::vector<std::string>& keys, std::vector<std::string>* ok, std::vector<std::string>* bad)
{
    for (size_t i = 0; i < keys.size(); ++i) (keys[i].size() > coopfeed::kFeedKeyMax ? bad : ok)->push_back(keys[i]);
}
inline bool PreGetKey(const char* p, size_t n, size_t* at, std::string* out)
{
    if (n - *at < 4) return false;
    const unsigned int len = coopfeed::FeedGet32(p + *at); *at += 4;
    if (len > coopfeed::kFeedKeyMax || n - *at < (size_t)len) return false;
    out->assign(p + *at, (size_t)len); *at += len;
    return true;
}
inline bool PreDecode(const char* p, size_t n, PreMsg* out)
{
    if (!IsPreKind(p, n)) return false;
    PreMsg m; m.kind = (unsigned int)(unsigned char)p[0];
    size_t at = coopfeed::kFeedHeader;
    if (n - at < 4) return false;
    m.token = coopfeed::FeedGet32(p + at); at += 4;
    if (m.kind == (unsigned int)kPreIndexAsk)
    {
        if (!PreGetKey(p, n, &at, &m.key) || n - at < 4) return false;   /* the area field is required: a short ask is refused */
        const unsigned int ver = (unsigned int)(unsigned char)p[at], ring = (unsigned int)(unsigned char)p[at + 1];
        const unsigned int cnt = (unsigned int)(unsigned char)p[at + 2] | ((unsigned int)(unsigned char)p[at + 3] << 8); at += 4;
        if ((ver != kPreAoiVersion && ver != kPreAoiVersionTown) || ring > (unsigned int)kPreRingMax || cnt > kPreAreaMax || (cnt == 0 && ring != 0) || n - at < (size_t)cnt * 2) return false;
        for (unsigned int i = 0; i < cnt; ++i)
        {
            const int x = (int)(unsigned char)p[at], y = (int)(unsigned char)p[at + 1]; at += 2;
            if (!PreAreaOnGrid(x, y)) return false;
            m.areas.push_back(x); m.areas.push_back(y);
        }
        m.ring = ring;
        if (ver == kPreAoiVersionTown && (!PreGetKey(p, n, &at, &m.town) || m.town.empty())) return false;   /* T-1365: version 2 names a town */
    }
    else if (m.kind == (unsigned int)kPreIndexPage)
    {
        if (n - at < 5) return false;
        m.last = (unsigned int)(unsigned char)p[at]; at += 1;
        if (m.last > 1) return false;
        const unsigned int cnt = coopfeed::FeedGet32(p + at); at += 4;
        if (cnt > kPreIndexPageEntries) return false;
        for (unsigned int i = 0; i < cnt; ++i)
        {
            IndexEntry e;
            if (!PreGetKey(p, n, &at, &e.key) || n - at < 23) return false;
            e.fileStamp = coopfeed::FeedGet64(p + at); e.posAt = coopfeed::FeedGet64(p + at + 8);
            const int x = (int)(unsigned char)p[at + 16], y = (int)(unsigned char)p[at + 17];
            e.bytes = coopfeed::FeedGet32(p + at + 18); e.flags = (unsigned int)(unsigned char)p[at + 22]; at += 23;
            if ((e.flags & ~kPreRowFlagsKnown) != 0u) return false;   /* a row flag this build does not know */
            if ((e.flags & kPreRowSeq) != 0u)
            {   /* T-1587: the world server's version of the record */
                if (n - at < 8) return false;
                e.seq = coopfeed::FeedGet64(p + at); at += 8;
                if (e.seq == 0ULL) return false;   /* the flag says known: a 0 is a damaged row */
                e.flags &= ~kPreRowSeq;
            }
            if (x == 0xFF && y == 0xFF) { e.ax = kPreNoArea; e.ay = kPreNoArea; }
            else if (PreAreaOnGrid(x, y)) { e.ax = x; e.ay = y; }
            else return false;   /* half an area, or one off the grid */
            m.entries.push_back(e);
        }
        if (n - at < 2) return false;   /* T-1365: the town's areas follow the rows */
        const unsigned int t = (unsigned int)(unsigned char)p[at] | ((unsigned int)(unsigned char)p[at + 1] << 8); at += 2;
        if (t > kPreAreaMax || n - at < (size_t)t * 2) return false;
        for (unsigned int i = 0; i < t; ++i)
        {
            const int x = (int)(unsigned char)p[at], y = (int)(unsigned char)p[at + 1]; at += 2;
            if (!PreAreaOnGrid(x, y)) return false;
            m.townAreas.push_back(x); m.townAreas.push_back(y);
        }
    }
    else if (m.kind == (unsigned int)kPreFetch)
    {
        if (n - at < 5) return false;
        m.resume = (unsigned int)(unsigned char)p[at]; at += 1;
        if (m.resume > 1) return false;
        const unsigned int cnt = coopfeed::FeedGet32(p + at); at += 4;
        if (cnt > kPreFetchBatch) return false;
        for (unsigned int i = 0; i < cnt; ++i) { std::string k; if (!PreGetKey(p, n, &at, &k)) return false; m.keys.push_back(k); }
    }
    else
    {
        if (n - at < 8) return false;
        m.answered = coopfeed::FeedGet32(p + at); m.sent = coopfeed::FeedGet32(p + at + 4); at += 8;
    }
    if (at != n) return false;
    *out = m;
    return true;
}

/* THE INDEX PAGE (world server): rows strictly after afterKey ("" = from the first), in key order, at most maxEntries and about
   maxBytes (always at least one row while any is left). stamp(record, &fileStamp, &posAt) reads one record's two times. Returns
   whether this page reached the end; *lastKey = the last key put (afterKey when none was). */
template <class V, class Stamp>
inline bool PreIndexWalk(const std::map<std::string, V>& m, const std::string& afterKey, size_t maxEntries, size_t maxBytes, Stamp& stamp,
                         std::vector<IndexEntry>* out, std::string* lastKey)
{
    typename std::map<std::string, V>::const_iterator it = afterKey.empty() ? m.begin() : m.upper_bound(afterKey);
    size_t bytes = 0; std::string last = afterKey;
    for (; it != m.end(); ++it)
    {
        if (!out->empty() && (out->size() >= maxEntries || bytes >= maxBytes)) break;
        if (it->first.size() > coopfeed::kFeedKeyMax) continue;   /* not encodable - never in the index (the feed answers it the same way) */
        IndexEntry e; e.key = it->first; stamp(it->second, &e.fileStamp, &e.posAt);
        bytes += 4 + e.key.size() + 31;   /* the row, with room for its version (T-1587) */
        out->push_back(e); last = it->first;
    }
    *lastKey = last;
    return it == m.end();
}

/* THE FETCH ANSWER (world server; T-346 fold 1): the asked keys in order until about maxBytes have gone out - always at least one
   key while any was asked, so every answer moves the batch on. A key not in m is answered by its absence (deleted since the index;
   its RECORD_GONE reaches every game). snd(record) puts one record on the wire and returns its bytes. Returns how many keys, from
   the first, this answer covers (FETCH_END's answered); *sent = records put, *missing = keys not held. */
template <class V, class Send>
inline unsigned int PreFetchWalk(const std::map<std::string, V>& m, const std::vector<std::string>& keys, size_t maxBytes, Send& snd,
                                 unsigned int* sent, unsigned int* missing)
{
    size_t bytes = 0; size_t i = 0; *sent = 0; *missing = 0;
    for (; i < keys.size(); ++i)
    {
        if (i > 0 && bytes >= maxBytes) break;
        typename std::map<std::string, V>::const_iterator it = m.find(keys[i]);
        if (it == m.end()) { *missing += 1; continue; }
        bytes += snd(it->second); *sent += 1;
    }
    return (unsigned int)i;
}

/* T-1587 (32a; owner 2091 / 2078: the world server always wins): THE WORLD SERVER'S VERSION ORDERS TWO COPIES OF A RECORD, not the
   PC clocks. srvSeq: the version (seq) the world server stamped on its copy (the index row's, or the one a RECORD arrived with; 0 = the
   copy carries none); heldSeq: Record.seq here - the highest version of the record this game has seen (a copy, a position update or the
   echo of its own write; 0 = none: a record made here and never echoed, a row of an older kept table). kSeqNewer / kSeqOlder: the world's
   copy is newer / older by version, whatever the clocks say. kSeqClocks: the versions do not order the two and the clocks decide - the
   copy carries no version, or both name the SAME version (the same stored write: the clocks then differ only where the copy held here
   is not that write's file - a position that came alone with that version's seq (T-346), or this game's own save made from it). A
   record held with no version loses to a copy that has one. */
enum { kSeqClocks = -1, kSeqOlder = 0, kSeqNewer = 1 };
inline int SeqOrder(unsigned long long srvSeq, unsigned long long heldSeq)
{
    if (srvSeq == 0ULL || srvSeq == heldSeq) return kSeqClocks;
    return srvSeq > heldSeq ? kSeqNewer : kSeqOlder;
}
/* a copy from the world server (stamp srvAt) against the record held here (heldAt: its file time for a full record, its position time
   for a position): newer by version (SeqOrder), else by the clocks (a later stamp). *bySeq = 1 when the version decided; *seqOverClock
   = 1 when the version decided against the clocks' answer. 1 = newer. */
inline int CopyNewer(unsigned long long srvSeq, unsigned long long heldSeq, long long srvAt, long long heldAt, int* bySeq, int* seqOverClock)
{
    const int clock = srvAt > heldAt ? 1 : 0;
    const int s = SeqOrder(srvSeq, heldSeq);
    if (bySeq != 0) *bySeq = s != kSeqClocks ? 1 : 0;
    if (seqOverClock != 0) *seqOverClock = (s != kSeqClocks && s != clock) ? 1 : 0;
    return s != kSeqClocks ? s : clock;
}
/* a FULL record arriving from the world server (the feed, a forward, a fetched answer) against the record held here (store.cpp
   RecvTakesOverHeld: ApplyRemoteRecord and the parked area write's retry; PreloadMirrorApply). ownPending: this game holds its own
   unconfirmed save of the record (an area - areafresh::RecvBeatsOwn decides against it at the caller and at the commit; here the
   clocks, as before). toWriter: the world server's stored set of this game's own write sent back - it is this game's own write, so its
   version says nothing against a later own save: taken at the very stamp held or a later one (squadwriter.h RecvStampTakes), never by
   version (T-1587 fold 5: should its echo not have raised the held version first, a later own save is not lost to it). Else CopyNewer.
   1 = taken. */
inline int RecvCopyTakes(int ownPending, int toWriter, unsigned long long arrSeq, unsigned long long heldSeq, long long arrAt, long long heldAt, int* bySeq, int* seqOverClock)
{
    if (bySeq != 0) *bySeq = 0;
    if (seqOverClock != 0) *seqOverClock = 0;
    if (toWriter != 0) return arrAt >= heldAt ? 1 : 0;
    if (ownPending != 0) return arrAt > heldAt ? 1 : 0;
    return CopyNewer(arrSeq, heldSeq, arrAt, heldAt, bySeq, seqOverClock);
}
/* the retry of a parked area copy its arrival already took (store.cpp ZoneParkedWriteTick): the arrival noted the copy's version as the
   one held (StoreNoteRecordSeq), so the same version held means nothing newer landed while it waited - taken; a higher one held -
   dropped. A copy with no version, or over this game's own unconfirmed save: RecvCopyTakes, as at its arrival. 1 = taken. */
inline int ParkedRetryTakes(int ownPending, unsigned long long arrSeq, unsigned long long heldSeq, long long arrAt, long long heldAt, int* bySeq)
{
    if (ownPending == 0 && arrSeq != 0ULL && heldSeq == arrSeq) { if (bySeq != 0) *bySeq = 1; return 1; }
    return RecvCopyTakes(ownPending, 0, arrSeq, heldSeq, arrAt, heldAt, bySeq, 0);
}
/* T-1587 folds 1 / 2: THE VERSION OF THE FILE HELD for a key. Record.seq can run ahead of the file: a copy's seq is noted even where its
   file is not laid (decision 52 - the number names what the world server holds, for a queued write's conflict): a squad set held for
   people missing here (store.cpp SetLay), a position that came alone for a newer file (T-346). Such a copy notes (noted, notedAt,
   notedSeq) the file stamp and Record.seq held BEFORE its seq was noted; while the file held is still that one (heldAt == notedAt) its
   version is notedSeq, else (a file laid since, or nothing noted) Record.seq (heldSeq). */
inline unsigned long long FileSeqOf(int noted, long long notedAt, unsigned long long notedSeq, long long heldAt, unsigned long long heldSeq)
{
    return (noted != 0 && notedAt == heldAt) ? notedSeq : heldSeq;
}
/* T-1587 fold A: the world server's version `seq` of the file at stamp `at` became known (the echo of this game's own write, a world copy
   laid at that stamp): 1 = a note on that very file (notedAt == at) takes it; a note on another file, or no version (0), is left. */
inline int FileVerMove(long long notedAt, long long at, unsigned long long seq)
{
    return (notedAt == at && seq != 0ULL) ? 1 : 0;
}
/* WHICH RECORDS TO FETCH (game): one index row against this game's own table entry. The same "newer" the apply uses (RecvCopyTakes),
   so a fetched record is never one the apply would refuse as not newer: with a file held here and in the row, the row's version
   against the one held (srvSeq, heldSeq - SeqOrder) decides; where the versions do not order them, a full record wins with a LATER
   file time, a position with a later position time. No file held here: a row with one is fetched. Not fetched: a group this game
   holds deleted (the apply refuses it), an area record while this game's area records are off, and - for an area - a position time
   alone (area records carry no position). *seqOverClock = 1 when the version decided against the clocks' answer. */
inline int PreWant(int haveLocal, long long localFile, long long localPos, unsigned long long srvFile, unsigned long long srvPos,
                   int deletedHere, int isZone, int zoneOn, unsigned long long srvSeq = 0ULL, unsigned long long heldSeq = 0ULL, int* seqOverClock = 0)
{
    if (seqOverClock != 0) *seqOverClock = 0;
    if (deletedHere) return 0;
    if (isZone && !zoneOn) return 0;
    if (!haveLocal) return (srvFile > 0ULL || (!isZone && srvPos > 0ULL)) ? 1 : 0;
    const int clock = ((srvFile > 0ULL && (long long)srvFile > localFile) || (!isZone && srvPos > 0ULL && (long long)srvPos > localPos)) ? 1 : 0;
    const int s = (srvFile > 0ULL && localFile > 0) ? SeqOrder(srvSeq, heldSeq) : (int)kSeqClocks;
    if (s == kSeqClocks) return clock;
    if (seqOverClock != 0) *seqOverClock = s != clock ? 1 : 0;
    return s;
}

/* WHICH ROWS THE LOAD'S FETCH COVERS (game): a row whose area lies within `ring` area-squares (Chebyshev, no wrap - the distance
   areafile.h RingDistance measures) of any area of xy (this game's area list, x,y pairs) is IN; one farther is OUT - not fetched
   before the load, left for the feed after it, which still sends every record; a row with no area is NOAREA and always fetched;
   an empty xy (no area list) is NOLIST: every row, as before there was a list. */
enum { kPreAoiNoList = 0, kPreAoiIn = 1, kPreAoiOut = 2, kPreAoiNoArea = 3 };
inline int PreAoiClass(int ax, int ay, const std::vector<int>& xy, int ring)
{
    if (xy.size() < 2) return kPreAoiNoList;
    if (!PreAreaOnGrid(ax, ay)) return kPreAoiNoArea;
    for (size_t k = 0; k + 1 < xy.size(); k += 2)
    {
        int dx = xy[k] - ax, dy = xy[k + 1] - ay;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if ((dx > dy ? dx : dy) <= ring) return kPreAoiIn;
    }
    return kPreAoiOut;
}
/* 1 = the load's fetch may take a row of this class (every class but OUT) */
inline int PreAoiFetches(int cls) { return cls != kPreAoiOut ? 1 : 0; }

/* T-1365 (owner decision 1675): A NEW GAME'S FETCH (game, store.cpp PreloadAoiBegin / PreWantHere). A NEW GAME never uses this
   game's area file or its last save's list - they belong to an older character. Where the list comes from (store.cpp g_preAoiSource):
   0 none, 1 the area file read at the join, 2 the lists noted since, kPreSrcNewGameTown a NEW GAME's start-town areas, kPreSrcNewGameAll
   a NEW GAME with no start-town list. With no start-town list (everyAreas = 1) a row's class is: an area record (isZone) its own class
   (NOLIST: every one newer on the world server is fetched), any other row OUT - left for the feed after the load (the owner's fallback:
   every area record, the rest later). With a start-town list (everyAreas = 0) the row's own class stands (the town's areas and
   kPreRing round them). A NEW GAME's rows are never fetched as the player's own (PreNewGameOwn): an older character's groups are not
   this game's start. */
const int kPreSrcNewGameTown = 3, kPreSrcNewGameAll = 4;
inline int PreSrcIsNewGame(int src) { return (src == kPreSrcNewGameTown || src == kPreSrcNewGameAll) ? 1 : 0; }
inline int PreNewGameClass(int cls, int isZone, int everyAreas) { return (everyAreas != 0 && isZone == 0) ? (int)kPreAoiOut : cls; }
inline int PreNewGameOwn(int own, int newGame) { return newGame != 0 ? 0 : own; }
/* T-1365 fold (review H1): A NEW GAME'S HOLD ANSWERS (store.cpp PreloadHoldsNewGame) and WHEN THE PUMP ASKS ITS PROFILE GATE. The gate
   (ProfileLoadGate) says JOIN_STAGE LOADING to the world server once per LINK; a hold can outlive its link (a re-dial), so the gate is
   asked on the NEW GAME's first frame (kPreNgNotAsked: no hold answer yet) and again on the frame a hold lets it go (kPreNgGoAfterHold) -
   the LOADING then goes on the link in use, and an operator or gate change during a long hold is judged again. Never on a held frame
   (kPreNgHold) nor on a dead-link refusal (kPreNgRefuse); kPreNgGo (let go with no hold) follows a gate asked that same frame. */
enum { kPreNgNotAsked = -1, kPreNgGo = 0, kPreNgHold = 1, kPreNgRefuse = 2, kPreNgGoAfterHold = 3 };
inline int PreNewGameGateAsk(int holdAnswer) { return (holdAnswer == kPreNgNotAsked || holdAnswer == kPreNgGoAfterHold) ? 1 : 0; }
/* T-1365 stage 2: THE FIRST INDEX PAGE OF A NEW GAME'S EXCHANGE THAT ASKED FOR A TOWN. 1 = take the page's town areas as the list
   (kPreSrcNewGameTown) before its rows are judged; 0 = keep every area record (kPreSrcNewGameAll: no town asked, the world server
   named no area for it, or not the first page). */
inline int PreTownListTake(int src, int townAsked, int firstPage, const std::vector<int>& townAreas)
{
    return (src == kPreSrcNewGameAll && townAsked != 0 && firstPage != 0 && townAreas.size() >= 2 && townAreas.size() % 2 == 0 && townAreas.size() / 2 <= kPreAreaMax) ? 1 : 0;
}

/* T-985 C2b fold 2 (re-check MED 1) + fold 3: AN INDEX ROW'S AREA AND FLAGS (world server, store_main.cpp PreIndexAreas). x, y = the
   record's area (off the grid = none); named = its key names its area (an area, ground, box or piece record); ofAskersFaction =
   PreRowOfAskersFaction's answer for the row against PreAskerFactionNames' set. The OWN flag goes only on a group record: an area or
   ground record the asker held is left to the ring, or every area that player ever held would be fetched. */
inline void PreRowPlace(IndexEntry* e, int x, int y, int named, int ofAskersFaction)
{
    if (PreAreaOnGrid(x, y)) { e->ax = x; e->ay = y; } else { e->ax = kPreNoArea; e->ay = kPreNoArea; }
    e->flags = (!named && ofAskersFaction) ? kPreRowOwn : 0u;
}
/* T-985 C2b fold 3 + fold 4 (re-checks, under-fetch): THE NAMES A GROUP RECORD OF THE ASKING GAME'S PLAYER FACTION CAN CARRY in its
   faction field. A game writes a group of a player's faction under that faction's CURRENT name on that game (factionkey.h;
   playerfaction.cpp FactionKey): the asker's own game under its player's name - rowFaction, the faction name in the asker's profile
   row - and another game, which runs that player's characters in its stand-in for the asker's slot (record id coop-p<slot>,
   slotwire.h), under the stand-in's name. That name is built from a BASE - the player's name, the slot's placeholder "Player <slot>"
   (PlaceholderName: a stand-in made before that player was seen there, MakeAreaWriterStandIn), or the literal "Player 2" a stand-in
   takes when its wire name arrives empty (playerfaction.cpp ResolveStandIn) - then " (2)" when the base is the writing game's own
   faction's name (ResolveStandIn, MakeAreaWriterStandIn), then the clash names "<x> (peer)" / "<x> (peer) (p<slot>)" when another
   faction record there carries it (StandInClashName via ClashFreeName, CreatePeer and RenamePeerOnce). So the set is every base,
   each with and without " (2)", each of those plain and in both clash forms. askerSlot = the slot this world gave the asker
   (store_main.cpp SlotOf: the WELCOME's slot, which the asker's game puts in its wire names and every other game keys its stand-in
   by); -1 = none, and only the profile's own name is used. Each name is put in a profile row's form (FactionForRow: trimmed, cut to
   the row's length), the form the world server compares a record's field in, so a long name's forms are cut as its field is. A
   team adds no name: characters never move between engine factions (teamwire.h). Over-matching - another player who really named
   their faction one of these, "Player 2" for every slot, or a name long enough that the cut leaves its forms equal - only fetches a
   group early, never leaves one out. NOT covered: a stand-in kept in a save under the player's OLD name until it is renamed
   (playerfaction.cpp ~205-212), and groups written before the player renamed their faction - their field names no name known here,
   so those groups are left to the ring (they come with the feed). Each name once; an empty name never. */
inline void PreAskerFactionNames(const std::string& rowFaction, int askerSlot, std::vector<std::string>* out)
{
    out->clear();
    const bool slot = askerSlot >= 0 && askerSlot <= coopslot::kSlotMax;
    std::vector<std::string> base;
    if (!rowFaction.empty()) base.push_back(rowFaction);
    if (slot) { base.push_back(coopslot::PlaceholderName(askerSlot)); base.push_back("Player 2"); }
    std::vector<std::string> raw;
    for (size_t i = 0; i < base.size(); ++i)
    {
        std::vector<std::string> forms(1, base[i]);
        if (slot) forms.push_back(base[i] + " (2)");
        for (size_t k = 0; k < forms.size(); ++k)
        {
            raw.push_back(forms[k]);
            if (!slot) continue;
            raw.push_back(coopslot::StandInClashName(forms[k], askerSlot, true, false));
            raw.push_back(coopslot::StandInClashName(forms[k], askerSlot, true, true));
        }
    }
    for (size_t i = 0; i < raw.size(); ++i)
    {
        std::string f;
        if (!coopprof::FactionForRow(raw[i], &f) || f.empty()) continue;
        bool dup = false;
        for (size_t j = 0; j < out->size() && !dup; ++j) dup = (*out)[j] == f;
        if (!dup) out->push_back(f);
    }
}
/* T-985 C2b fold 2 (re-check MED 1) + fold 3: 1 = a record whose key names no area (a group record) and whose faction field
   (recFaction, as the world server stores it, put in a profile row's form - profiles.h FactionForRow) equals one of askerFactions
   (PreAskerFactionNames: every name a group of the asking game's player faction can carry). So the asker's groups another game
   wrote are flagged, under a stand-in's clash or placeholder name too, and the world NPC groups the asker's game wrote as an area's
   holder are not (their field is an NPC faction's code). An empty field or name never matches. */
inline int PreRowOfAskersFaction(int named, const std::string& recFaction, const std::vector<std::string>& askerFactions)
{
    if (named || recFaction.empty()) return 0;
    for (size_t i = 0; i < askerFactions.size(); ++i) if (!askerFactions[i].empty() && askerFactions[i] == recFaction) return 1;
    return 0;
}

/* T-985 C2b fold 1 (review HIGH 1, HIGH 2, LOW 5, LOW 7): THE LOAD'S FETCH CHOICE FOR ONE INDEX ROW (game, store.cpp PreWantHere;
   the offline suite calls it directly). srvCls = PreAoiClass of the row's area (the world server's copy); localCls = the same
   for this game's own copy (its record here or a kept row held beside; kPreAoiNoArea when it has none or none with a position);
   own = the row's kPreRowOwn flag; boxOrPiece = a box or piece record (never fetched: its own table takes it from the feed);
   gated = a kept key the kept-table gate still holds back; beside = that kept row is held beside an index-load record; newer =
   PreWant (the world server's copy is newer than the record here).
   A row is OUTSIDE only when the server's copy AND this game's copy lie outside the ring and it is not a group of the
   asker's player faction: a group whose older copy here stands inside the ring would load early from that copy at its old spot, and the player's
   own groups may have moved since this PC wrote its area file - both are fetched. */
struct PreRowPick
{
    int confirmFirst;   /* the index names the key: a kept key is released BEFORE newer is judged (store.cpp MirrorKeepConfirmed) */
    int confirmAfter;   /* a held-back kept key outside whose copy here is current: released after the judgement */
    int fetch;          /* fetched before the load */
    int skipCount;      /* a newer row left for the feed (preAoi skipped, skippedBytes) */
    int skipSet;        /* named in the list the load detours read (preAoi skippedLoad) - only when the server's copy is newer */
    int held;           /* a kept key that stays held back (preAoi skippedHeld) */
    int staleHeld;      /* of those, one whose kept copy is older than the server's: never released until the server's arrives */
    int byLocal, byOwn; /* fetched only because of this game's copy / only as a group of the asker's player faction */
    PreRowPick() : confirmFirst(0), confirmAfter(0), fetch(0), skipCount(0), skipSet(0), held(0), staleHeld(0), byLocal(0), byOwn(0) {}
};
inline int PreRowOutside(int srvCls, int localCls, int own) { return (srvCls == kPreAoiOut && localCls != kPreAoiIn && !own) ? 1 : 0; }
inline PreRowPick PreRowChoose(int srvCls, int localCls, int own, int boxOrPiece, int gated, int beside, int newer)
{
    PreRowPick p;
    const int out = PreRowOutside(srvCls, localCls, own);
    const int gatedOut = (out && !boxOrPiece && gated) ? 1 : 0;
    if (gatedOut && beside) { p.held = 1; p.skipSet = newer ? 1 : 0; return p; }   /* held beside for the feed; the index-load record loads */
    p.confirmFirst = gatedOut ? 0 : 1;
    if (boxOrPiece) return p;
    if (!newer) { p.confirmAfter = gatedOut; return p; }
    if (out) { p.skipCount = 1; p.skipSet = 1; p.held = gatedOut; p.staleHeld = gatedOut; return p; }
    p.fetch = 1;
    if (srvCls == kPreAoiOut) { if (localCls == kPreAoiIn) p.byLocal = 1; else p.byOwn = 1; }
    return p;
}
/* T-985 C2b fold 1 (review MED 4): at the first feed snapshot's end, 1 = a kept key still held back (stillGated) that this load
   left outside with a newer copy on the world server (staleHeld) stays held - the snapshot was not seen whole, so not carrying
   it says nothing, and releasing it would wake or place the older copy here. */
inline int PreStaleHoldKeeps(int snapshotWhole, int stillGated, int staleHeld) { return (!snapshotWhole && stillGated && staleHeld) ? 1 : 0; }

/* THE STATE (game), one per held load. */
enum { kPhIdle = 0, kPhIndex = 1, kPhFetch = 2, kPhDone = 3, kPhReleased = 4 };
struct PreState
{
    int phase;
    unsigned int token;
    long linkGen;
    std::string afterKey;              /* the last index key seen */
    std::vector<std::string> want;     /* newer on the world server, in index order */
    size_t batchBegin, batchEnd;       /* the FETCH out: want[batchBegin, batchEnd) */
    std::set<std::string> failed;      /* fetched but not written (stays stale) */
    std::set<std::string> settled;     /* answered: written, not newer after all, or not on the world server any more */
    std::map<std::string, unsigned long long> wantFile;   /* a wanted key's file time in the index (only when it named one) */
    std::map<std::string, unsigned long long> wantSeq;    /* T-1587 fold 2: that row's version (only when it named a file and a version) */
    std::set<std::string> posOnly;     /* answered with its position only although the index named a newer file (unreadable there) */
    std::set<std::string> reasked;     /* asked once more for that reason - never twice */
    int resume;                        /* the FETCH out is the rest of a batch an answer cut short */
    unsigned long long pages, rows, cuts;
    PreState() : phase(kPhIdle), token(0), linkGen(0), batchBegin(0), batchEnd(0), resume(0), pages(0ULL), rows(0ULL), cuts(0ULL) {}
};
inline void PreBegin(PreState* s, unsigned int token, long linkGen)
{
    s->phase = kPhIndex; s->token = token; s->linkGen = linkGen; s->afterKey.clear(); s->want.clear();
    s->batchBegin = 0; s->batchEnd = 0; s->failed.clear(); s->settled.clear(); s->pages = 0ULL; s->rows = 0ULL;
    s->wantFile.clear(); s->wantSeq.clear(); s->posOnly.clear(); s->reasked.clear(); s->resume = 0; s->cuts = 0ULL;
}
/* the next FETCH's keys; false (and phase Done) when every wanted key has been asked and answered */
inline bool PreNextBatch(PreState* s, std::vector<std::string>* keys)
{
    keys->clear();
    s->batchBegin = s->batchEnd;
    if (s->batchBegin >= s->want.size()) { s->phase = kPhDone; return false; }
    s->batchEnd = s->batchBegin + kPreFetchBatch < s->want.size() ? s->batchBegin + kPreFetchBatch : s->want.size();
    for (size_t i = s->batchBegin; i < s->batchEnd; ++i) keys->push_back(s->want[i]);
    s->phase = kPhFetch; s->resume = 0;
    return true;
}
enum { kActNone = 0, kActAskIndex = 1, kActFetch = 2, kActDone = 3 };
/* an INDEX_PAGE arrived: kActNone when it is not this held load's (token, phase); else the rows are judged by want(entry) (1 =
   fetch) and the next step named: another INDEX_ASK after s->afterKey, a FETCH of *keys, or Done (nothing newer). */
template <class Want>
inline int PreOnIndexPage(PreState* s, const PreMsg& m, Want& want, std::vector<std::string>* keys)
{
    if (s->phase != kPhIndex || m.kind != (unsigned int)kPreIndexPage || m.token != s->token) return kActNone;
    ++s->pages;
    for (size_t i = 0; i < m.entries.size(); ++i)
    {
        ++s->rows;
        if (!s->afterKey.empty() && m.entries[i].key <= s->afterKey) continue;   /* never twice, never backwards */
        s->afterKey = m.entries[i].key;
        if (want(m.entries[i]))
        {
            s->want.push_back(m.entries[i].key);
            if (m.entries[i].fileStamp > 0ULL) s->wantFile[m.entries[i].key] = m.entries[i].fileStamp;
            if (m.entries[i].fileStamp > 0ULL && m.entries[i].seq > 0ULL) s->wantSeq[m.entries[i].key] = m.entries[i].seq;   /* T-1587 fold 2 */
        }
    }
    if (m.last == 0 && !m.entries.empty()) return kActAskIndex;
    if (m.last == 0) { s->phase = kPhDone; return kActDone; }   /* "more" with no rows would ask forever - the index ends here */
    s->batchEnd = 0;
    return PreNextBatch(s, keys) ? kActFetch : kActDone;
}
/* a FETCH_END arrived (T-346 fold 1): the first m.answered keys of the FETCH out are answered (their RECORDs came first on the
   one channel) - settled unless their write failed; a key answered with its position only although the index named a newer file
   is asked ONCE more (appended to want). The rest of a batch the answer did not cover is asked again (resume); an answer that
   covers none ends the fetch (it would be asked forever - those keys stay not current). Then the next batch, or Done. */
inline int PreOnFetchEnd(PreState* s, const PreMsg& m, std::vector<std::string>* keys)
{
    if (s->phase != kPhFetch || m.kind != (unsigned int)kPreFetchEnd || m.token != s->token) return kActNone;
    const size_t out = s->batchEnd - s->batchBegin;
    const size_t upTo = s->batchBegin + ((size_t)m.answered < out ? (size_t)m.answered : out);
    for (size_t i = s->batchBegin; i < upTo && i < s->want.size(); ++i)
    {
        const std::string k = s->want[i];   /* a copy: the re-ask below appends to want */
        if (s->failed.find(k) == s->failed.end()) { s->settled.insert(k); continue; }
        if (s->posOnly.find(k) != s->posOnly.end() && s->reasked.insert(k).second) { s->failed.erase(k); s->posOnly.erase(k); s->want.push_back(k); }
    }
    if (upTo == s->batchBegin && out > 0) { keys->clear(); s->phase = kPhDone; return kActDone; }
    if (upTo < s->batchEnd)
    {
        s->batchBegin = upTo; s->resume = 1; ++s->cuts; keys->clear();
        for (size_t i = s->batchBegin; i < s->batchEnd; ++i) keys->push_back(s->want[i]);
        return kActFetch;
    }
    return PreNextBatch(s, keys) ? kActFetch : kActDone;
}
/* a RECORD with no payload (its position only) for a key whose index row named a file NEWER than this game's own: the world
   server could not read that file (locked / unreadable - SendRecordTo then sends the position alone), so the key is NOT current.
   T-1587 fold 2: newer is the row's file stamp later than the file held (localFile), or the row's version newer than the version of the
   file held (localSeq; SeqOrder) for a file of another stamp - a row fetched by version with an earlier stamp is short too. */
inline bool PrePositionOnlyShort(const PreState& s, const std::string& key, long long localFile, unsigned long long localSeq = 0ULL)
{
    std::map<std::string, unsigned long long>::const_iterator it = s.wantFile.find(key);
    if (it == s.wantFile.end()) return false;
    if ((long long)it->second > localFile) return true;
    std::map<std::string, unsigned long long>::const_iterator sq = s.wantSeq.find(key);
    return sq != s.wantSeq.end() && (long long)it->second != localFile && SeqOrder(sq->second, localSeq) == kSeqNewer;
}
/* the keys this load would build from a copy that is NOT current: wanted and not settled */
inline void PreStaleKeys(const PreState& s, std::set<std::string>* out)
{
    out->clear();
    for (size_t i = 0; i < s.want.size(); ++i) if (s.settled.find(s.want[i]) == s.settled.end()) out->insert(s.want[i]);
}

/* THE WAIT'S EXIT RULE (game, every pump frame while the load is held) - a recurring check on the state, never a fixed delay.
   T-1279 (owner decision 1580 a, 2026-11-09: "One true world - records win"; the 60 s bound of decision 256 a is gone): the load
   waits until the world server's records are in, however long that takes while its link is up; it never falls back to this game's
   own save-file copies because time passed. The standard of an authoritative server: a client enters only the server's state, and
   never plays a local copy whose writes the server will discard. Inputs: linkOk = the link this exchange began on is up and welcomed;
   linkUpNow = a link is up and welcomed now (and the record index is read) - another generation than the exchange's when linkOk = 0;
   linkCanServe = the world server may still answer this game (its address is set - not the link object, which a failed dial deletes
   while the re-dial keeps the address (review finding 3); it has not refused this game's protocol, named another world or refused
   the join); dialPending = a dial of it is still to come or in flight (the link is connecting or mid-handshake, or the title's re-dial
   has dials left - a joining game only; a host's game never re-dials at the title); stalled = the exchange's own progress fact is
   broken (PreStalled). Go once every batch is answered (Done); on the exchange's link: Restart when stalled (begun again on the same
   link - review finding 2), else Wait; off it: StaleLink when the world server can never answer (the load goes with this game's own
   copies, a logged fault - nothing of this world is written from that game anyway); Restart when a new link is up (what was fetched
   is in the mirror and not asked again); Wait while a dial is pending (the connection-trouble notice covers a long one); Refuse when
   none is (review finding 1, 2026-11-09 owner: not reaching the world server while loading IS being disconnected): the load is
   refused as the join gate refuses it - the request cleared, the loading screen off, the existing CAN'T JOIN box - never loaded
   from the save file. A state that is not in flight (Idle / Released) never holds the load. kPreStaleTimeout is no longer an
   answer (kept: the report's column). */
enum { kPreWait = 0, kPreGo = 1, kPreStaleLink = 2, kPreStaleTimeout = 3, kPreRestart = 4, kPreRefuse = 5 };
inline int PreWaitDecide(int phase, int linkOk, int linkUpNow, int linkCanServe, int dialPending, int stalled)
{
    if (phase == kPhDone) return kPreGo;
    if (phase != kPhIndex && phase != kPhFetch) return kPreGo;
    if (linkOk) return stalled ? kPreRestart : kPreWait;
    if (!linkCanServe) return kPreStaleLink;
    if (linkUpNow) return kPreRestart;
    return dialPending ? kPreWait : kPreRefuse;
}
/* T-1279: THE START OF A HELD LOAD (game, the title load about to dispatch, no exchange yet). linkReady = the link is up and
   welcomed and the record index is read; linkCanServe / dialPending as above. Ask = begin the exchange now; WaitLink = hold the
   load until the link is up (the loading screen stays); NotAsked = no world server can answer this game: the load goes as before
   (not asked); Refuse = the link is down and no dial is pending - refused as PreWaitDecide's kPreRefuse. */
enum { kPreBeginAsk = 0, kPreBeginWaitLink = 1, kPreBeginNotAsked = 2, kPreBeginRefuse = 3 };
inline int PreBeginDecide(int linkReady, int linkCanServe, int dialPending)
{
    if (linkReady) return kPreBeginAsk;
    if (!linkCanServe) return kPreBeginNotAsked;
    return dialPending ? kPreBeginWaitLink : kPreBeginRefuse;
}
/* T-1279 (review finding 2): THE EXCHANGE'S PROGRESS FACT. brokeFact = this exchange's chain of asks is known broken - its next ask
   could not be sent, or an answer was dropped as malformed - so no answer is coming on this link; sinceProgressMs = since the
   exchange began or last moved (an index page, a fetched record or a FETCH_END of its own token). Stalled = broken, or no progress
   for kPreStallMs (a backstop for an answer the world server did not send - longer than one ~512 KB index page or ~1 MB fetch answer
   takes at 8 KB/s, so a slow link is never read as a stall). Stalled on the exchange's link = Restart on the same link (re-armed
   until Done, design principle 4; each restart logged). */
const unsigned int kPreStallMs = 180000;
inline int PreStalled(int brokeFact, unsigned int sinceProgressMs) { return (brokeFact != 0 || sinceProgressMs >= kPreStallMs) ? 1 : 0; }
/* T-1279 fold 2 (re-check E): an answer dropped as malformed breaks the exchange's chain (brokeFact) only while an exchange is in
   flight (Index or Fetch): no answer to its ask is coming, so it begins again on its link at the next held frame, not at kPreStallMs */
inline int PreMalformedBreaks(int phase) { return (phase == kPhIndex || phase == kPhFetch) ? 1 : 0; }
/* T-1279 fold 2 (re-check A): the DONE line's "since the first index ask" - taken when the exchange finishes (PreloadFinish), BEFORE
   the first-ask time is zeroed there; 0 = no index ask was sent */
inline unsigned int PreSinceFirstAsk(unsigned int firstAskMs, unsigned int nowMs) { return firstAskMs != 0 ? (unsigned int)(nowMs - firstAskMs) : 0u; }

/* T-1390 part 2 (owner decision 1715): THE LOADING SCREEN'S PROGRESS LINE while a held load gets the world's records. While the index is
   read (no total yet) "Syncing world..."; while records are fetched "Downloading world  <a> / <b> MB" (owner 1743 a), one decimal each - a = the record bytes received in
   THIS exchange, b = the sum of the byte sizes of the rows this exchange wants (each exchange its own starting point). MB = 1048576
   bytes, rounded to the nearest tenth; a is shown no higher than b (a re-asked row can bring its bytes twice). "" = no line. Pure. */
const unsigned long long kPreProgMb = 1048576ULL;
const unsigned long long kPreProgLogStep = 10ULL * 1048576ULL;   /* one [PRELOAD] progress line at most every 10 MB received ... */
const int kPreProgLogCap = 40;                                     /* ... and at the end; at most this many a session */
inline std::string PreMbText(unsigned long long bytes)
{
    const unsigned long long tenths = (bytes / kPreProgMb) * 10ULL + ((bytes % kPreProgMb) * 10ULL + kPreProgMb / 2ULL) / kPreProgMb;
    char b[48]; std::sprintf(b, "%llu.%llu", tenths / 10ULL, tenths % 10ULL);
    return std::string(b);
}
inline std::string PreProgressText(int phase, unsigned long long got, unsigned long long want, int creating = 0)
{
    if (creating != 0 && phase == kPhDone) return "Creating the world...";   /* owner 2227: a brand-new world - another player's game makes its start areas and this load waits for them */
    if (phase == kPhIndex) return "Syncing world...";   /* owner 1743 a (1739: the earlier words too long, unlike other online games) */
    if (phase != kPhFetch && phase != kPhDone) return std::string();
    return "Downloading world  " + PreMbText(got < want ? got : want) + " / " + PreMbText(want) + " MB";   /* owner 1743 a */
}
/* 1 = log the progress line now: at the end of the fetch, or once got has passed the last logged amount by kPreProgLogStep; never past the cap */
inline int PreProgressLogDue(unsigned long long got, unsigned long long loggedAt, int end, int loggedCount)
{
    if (loggedCount >= kPreProgLogCap) return 0;
    if (end) return 1;
    return got >= loggedAt + kPreProgLogStep ? 1 : 0;
}
/* T-1390 TEST LEVER (owner decision 1720 a; F1105): KENSHI_SW_TEST_PRELOAD_SLOW=<seconds 5-120> keeps the real progress line up
   long enough to be photographed - two holds of that many seconds in a joining game's held load: before the index ask (the checking
   words up) and after the last record, before the load starts ("<b> of <b> MB" up). Test tooling only: no record or world is
   touched. Parse: whole seconds, digits only, 5 to 120; anything else (unset, empty, out of range, not a number) = 0 = off. */
const int kPreTestSlowMinSec = 5, kPreTestSlowMaxSec = 120;
inline int PreTestSlowParse(const char* s)
{
    if (s == 0 || *s == 0) return 0;
    int v = 0;
    for (const char* p = s; *p != 0; ++p)
    {
        if (*p < '0' || *p > '9' || p - s >= 4) return 0;
        v = v * 10 + (*p - '0');
    }
    return (v >= kPreTestSlowMinSec && v <= kPreTestSlowMaxSec) ? v : 0;
}
/* 1 = keep holding this frame: the lever is armed (sec > 0), the exchange's link is up (a lost link ends the hold - the normal rules
   decide), and fewer than sec seconds have passed since the hold began. Off (sec 0) never holds. */
inline int PreTestHold(int sec, int linkOk, unsigned int sinceMs)
{
    return (sec > 0 && linkOk != 0 && sinceMs < (unsigned int)sec * 1000u) ? 1 : 0;
}
/* T-1390 TEST LEVER, the HALF-WAY hold (brief 2026-11-16, item 1): the fetch waits the same seconds once the fetched bytes first pass
   half of the wanted bytes, so a picture shows a part-filled bar. A FETCH asks up to kPreFetchBatch keys, and the world server sends a
   batch's records back to back - a small world (T2472: 46 records, one batch) passes half INSIDE its one batch, where nothing can wait
   without holding records on their road. So, with the lever armed only, the FIRST batch is cut where the wanted bytes (the index's
   sizes, in want order) first reach half: PreTestHalfCut = how many keys it asks (0 = no cut: fewer than 2 keys, nothing wanted, or
   the natural batch ends before half). The world server answers a shorter FETCH as any other; the records' road is not touched. */
inline size_t PreTestHalfCut(const std::vector<unsigned long long>& sizes, size_t batch)
{
    const size_t n = sizes.size();
    if (n < 2 || batch == 0) return 0;
    unsigned long long total = 0ULL;
    for (size_t i = 0; i < n; ++i) total += sizes[i];
    if (total == 0ULL) return 0;
    unsigned long long acc = 0ULL; size_t k = n;
    for (size_t i = 0; i < n; ++i) { acc += sizes[i]; if (acc >= total - acc) { k = i + 1; break; } }   /* acc * 2 >= total, no overflow */
    if (k >= n) k = n - 1;   /* at least one key is left for after the hold */
    return k < batch ? k : 0;
}
/* 1 = the half-way hold begins at this FETCH_END: armed, not taken yet in this load, more is to be fetched, and the fetched bytes have
   reached half of the wanted bytes - or the lever's cut first batch has just been answered (the index's sizes and the records'
   bytes can differ by a little). Off (sec 0) never holds. */
inline int PreTestMidDue(int sec, int done, unsigned long long got, unsigned long long want, int more, int cutAnswered)
{
    if (sec <= 0 || done != 0 || more == 0) return 0;
    if (cutAnswered != 0) return 1;
    return (want > 0ULL && (got >= want || got >= want - got)) ? 1 : 0;   /* got * 2 >= want, no overflow */
}

}   /* namespace cooppre */

#endif

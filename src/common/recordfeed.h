/* src/common/recordfeed.h - T-313: THE RECORD FEED (world-server protocol 63, message 58 RECORD_FEED). Pure: the world server
 * (src/coop-store/store_main.cpp), the plugin (src/coop-plugin/store.cpp) and the offline suite (src/coop-test) compile this same
 * header.
 *
 * WHY IT EXISTS. Until protocol 63 the world server pushed EVERY saved record and every unique state to a game at its WELCOME and
 * forwarded every live RECORD / RECORD_GONE / UNIQUE_STATE to every connected game - including a game waiting at the title
 * screen, which has no world to apply them to. That game's arrival queue for the world-server link filled to 3/4 of its 8 MB
 * bound and the link was refused every 60 s (store.cpp InQueuePressureTick, inQueueRefusedLink).
 *
 * THE RULE. A game is sent records only while it has a world and has ASKED for them:
 *   up   1 ASK      {str afterKey}   turn the feed on and send the next page of records after that key ("" = the first page:
 *                                    BEGIN, every unique state, then records);
 *   up   2 OFF      {}               this game's world is going away - stop the live RECORD / UNIQUE_STATE;
 *   down 3 BEGIN    {u32 records, u32 uniques, u64 seqHigh}              the first page only, before its unique states;
 *   down 4 PAGE_END {str lastKey, u32 sent, u32 gone, u8 last, u8 complete, u64 seqHigh}   after each page's records
 *                                    (protocol 112). gone (T-985 C2b fold 5) = the records the BEGIN counted that were deleted
 *                                    before this page reached them (FeedGoneTake) - the game only reports it. complete (fold 6)
 *                                    = 1 on the LAST page when the world server judged the snapshot whole
 *                                    (FeedSnapshotComplete) - the game's only test of it.
 * The world server subscribes a connection at its ASK (before the page is sent), unsubscribes it at OFF or disconnect, and sends
 * the page and the PAGE_END on reliable channel 0 in one pass - so every live forward queued after the ASK arrives after the
 * page. RECORD_GONE still goes to every game (T-313 review H1: a game not subscribed - the title, a load - is told of a deletion
 * without a group number in no other way, the snapshot lists survivors only, and its push UP would bring the record back; it is
 * one small arrival-queue entry per deletion, applied after the load). DELETED_BITS still go to every game: a deletion made while a game waits at the title is applied there at once, and
 * every RECORD_GONE a game sends deletes a squad group whose bit it also sets and sends.
 * A page is about kFeedPageBytes of record payload (at least one record); the game asks for the next page once its arrival
 * queue holds less than kFeedLowWaterBytes from the world server. The END of the snapshot is the LAST page's PAGE_END, which
 * the game queues behind the records as a MARKER - never a count (the old push ended on a count, and a record with a newer
 * position went out as two messages, which the count did not know).
 *
 * WIRE: u8 kind, three zero bytes, then the kind's fields, little-endian; a string is u32 length + bytes (<= kFeedKeyMax).
 * Nothing may follow the last field. */
#ifndef COOP_COMMON_RECORDFEED_H
#define COOP_COMMON_RECORDFEED_H

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "groundrec.h"   /* T-985 fold 1: IsGroundRecId - a ground record never goes as its header only */
#include "boxrec.h"      /* T-985 fold 1: IsBoxRecId - nor a box record */
#include "piecerec.h"    /* IsPieceRecId - nor a piece record */
#include "shoprec.h"     /* IsShopRecId - nor a shop record */

namespace coopfeed {

const unsigned int kFeedProtocol = 232;     /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries RECORD_FEED (both sides check it at compile time); it moves with store_main.cpp kProtocol, the reason in the commit message (owner 356, 2026-10-02) */







const unsigned int kMsgRecordFeed = 58;    /* 54/55 are effort/m11a's, 57 effort/m8's */
const unsigned int kMsgRecord = 28, kMsgRecordGone = 32, kMsgDeletedBits = 33, kMsgUniqueState = 36;   /* the world server's numbers */
enum { kFeedAsk = 1, kFeedOff = 2, kFeedBegin = 3, kFeedPageEnd = 4 };
/* HELD (up, kind 9 - after preload.h's 5-8): {u8 first, u32 n, n * (str key, u64 fileStamp, u64 posAt, u32 owner)} - the stamps of
   every record in this game's table, in one or more messages sent just before its first-page ASK on the same channel; first = 1 on
   the first message starts the world server's list for this connection over. For that snapshot the world server sends a record the
   game already holds (FeedHeldCovers) as its header only, and every other record in full. */
const unsigned int kFeedHeld = 9;
const size_t kFeedHeldEntries = 2048;          /* at most this many rows a HELD message */
const size_t kFeedHeldBytes = 256u * 1024u;    /* and about this many bytes */
const size_t kFeedHeader = 4;
const size_t kFeedKeyMax = 4096;
const size_t kFeedPageBytes = 1024u * 1024u;          /* ~1 MB of record payload a page */
const size_t kFeedLowWaterBytes = 2u * 1024u * 1024u; /* ask for the next page below 2 MB held from the world server (the bound is 8 MB) */
const size_t kFeedPageRecords = 2048;                  /* review L3: and at most this many records a page (a record may go as two messages) */
const size_t kFeedEntryBound = 16384;                  /* the game's arrival-queue ENTRY bound per origin (store.cpp kInQueueMaxEntriesPerOrigin, checked at compile time) */
const size_t kFeedLowWaterEntries = kFeedEntryBound * 3 / 4 - 2 * kFeedPageRecords - 2;   /* review L3: ask for the next page below this many entries held - a full page and its marker then stay under the 3/4 pressure line */

struct FeedMsg
{
    unsigned int kind;
    std::string key;           /* ASK: afterKey; PAGE_END: lastKey */
    unsigned int records, uniques, sent, last, gone, complete;   /* gone, complete: PAGE_END only (T-985 C2b fold 5, fold 6) */
    unsigned long long seqHigh;
    FeedMsg() : kind(0), records(0), uniques(0), sent(0), last(0), gone(0), complete(0), seqHigh(0ULL) {}
};

inline void FeedPut32(std::vector<char>* b, unsigned int v) { for (int i = 0; i < 4; ++i) b->push_back((char)((v >> (8 * i)) & 0xFFu)); }
inline void FeedPut64(std::vector<char>* b, unsigned long long v) { FeedPut32(b, (unsigned int)(v & 0xFFFFFFFFULL)); FeedPut32(b, (unsigned int)(v >> 32)); }
inline unsigned int FeedGet32(const char* p)
{
    return (unsigned int)(unsigned char)p[0] | ((unsigned int)(unsigned char)p[1] << 8) | ((unsigned int)(unsigned char)p[2] << 16) | ((unsigned int)(unsigned char)p[3] << 24);
}
inline unsigned long long FeedGet64(const char* p) { return (unsigned long long)FeedGet32(p) | ((unsigned long long)FeedGet32(p + 4) << 32); }
inline void FeedHead(std::vector<char>* b, unsigned int kind) { b->push_back((char)kind); b->push_back(0); b->push_back(0); b->push_back(0); }
inline bool FeedPutKey(std::vector<char>* b, const std::string& k)
{
    if (k.size() > kFeedKeyMax) return false;
    FeedPut32(b, (unsigned int)k.size());
    b->insert(b->end(), k.begin(), k.end());
    return true;
}

/* An encode that refuses appends nothing. */
inline bool FeedEncodeAsk(std::vector<char>* b, const std::string& afterKey)
{
    if (afterKey.size() > kFeedKeyMax) return false;
    FeedHead(b, kFeedAsk); FeedPutKey(b, afterKey);
    return true;
}
inline void FeedEncodeOff(std::vector<char>* b) { FeedHead(b, kFeedOff); }
inline void FeedEncodeBegin(std::vector<char>* b, unsigned int records, unsigned int uniques, unsigned long long seqHigh)
{
    FeedHead(b, kFeedBegin); FeedPut32(b, records); FeedPut32(b, uniques); FeedPut64(b, seqHigh);
}
/* gone (T-985 C2b fold 5): FeedGoneTake's count for this page; 0 on the empty LAST page that answers a key over the wire's bound.
   complete (fold 6): FeedSnapshotComplete's answer - written only on the LAST page (a page that is not the last carries 0) */
inline bool FeedEncodePageEnd(std::vector<char>* b, const std::string& lastKey, unsigned int sent, bool last, unsigned long long seqHigh, unsigned int gone = 0, unsigned int complete = 0)
{
    if (lastKey.size() > kFeedKeyMax) return false;
    FeedHead(b, kFeedPageEnd); FeedPutKey(b, lastKey); FeedPut32(b, sent); FeedPut32(b, gone); b->push_back(last ? (char)1 : (char)0);
    b->push_back((last && complete != 0) ? (char)1 : (char)0); FeedPut64(b, seqHigh);
    return true;
}
inline bool FeedDecode(const char* p, size_t n, FeedMsg* out)
{
    if (p == 0 || n < kFeedHeader || p[1] != 0 || p[2] != 0 || p[3] != 0) return false;
    FeedMsg m; m.kind = (unsigned int)(unsigned char)p[0];
    size_t at = kFeedHeader;
    if (m.kind == (unsigned int)kFeedAsk || m.kind == (unsigned int)kFeedPageEnd)
    {
        if (n - at < 4) return false;
        const unsigned int len = FeedGet32(p + at); at += 4;
        if (len > kFeedKeyMax || n - at < (size_t)len) return false;
        m.key.assign(p + at, (size_t)len); at += len;
    }
    if (m.kind == (unsigned int)kFeedAsk || m.kind == (unsigned int)kFeedOff) {}
    else if (m.kind == (unsigned int)kFeedBegin)
    {
        if (n - at < 16) return false;
        m.records = FeedGet32(p + at); m.uniques = FeedGet32(p + at + 4); m.seqHigh = FeedGet64(p + at + 8); at += 16;
    }
    else if (m.kind == (unsigned int)kFeedPageEnd)
    {
        if (n - at < 18) return false;
        m.sent = FeedGet32(p + at); m.gone = FeedGet32(p + at + 4); m.last = (unsigned int)(unsigned char)p[at + 8];
        m.complete = (unsigned int)(unsigned char)p[at + 9]; m.seqHigh = FeedGet64(p + at + 10); at += 18;
        if (m.last > 1 || m.complete > 1 || (m.complete != 0 && m.last == 0)) return false;   /* fold 6: complete only on the LAST page */
    }
    else return false;
    if (at != n) return false;
    *out = m;
    return true;
}

/* ONE ROW OF HELD: one record of the game's table - its file time (0 = a position-only record), its position time, its writer. */
struct HeldRow
{
    std::string key;
    long long fileStamp, posAt;
    unsigned int owner;
    HeldRow() : fileStamp(0), posAt(0), owner(0) {}
    HeldRow(const std::string& k, long long f, long long p, unsigned int o) : key(k), fileStamp(f), posAt(p), owner(o) {}
};
/* the whole table as HELD messages, rows in the given order; always at least one message (an empty table is one message with no
   rows, so the world server's list is started over even then). A key over kFeedKeyMax is left out - that record comes in full. A
   time below 0 goes as 0. */
inline void FeedHeldEncodeAll(const std::vector<HeldRow>& rows, std::vector<std::vector<char> >* out)
{
    out->clear();
    size_t i = 0;
    do
    {
        std::vector<char> b; FeedHead(&b, kFeedHeld); b.push_back(out->empty() ? (char)1 : (char)0);
        const size_t countAt = b.size(); FeedPut32(&b, 0);
        unsigned int n = 0;
        for (; i < rows.size(); ++i)
        {
            if (n > 0 && ((size_t)n >= kFeedHeldEntries || b.size() >= kFeedHeldBytes)) break;
            if (rows[i].key.size() > kFeedKeyMax) continue;
            FeedPutKey(&b, rows[i].key);
            FeedPut64(&b, rows[i].fileStamp > 0 ? (unsigned long long)rows[i].fileStamp : 0ULL);
            FeedPut64(&b, rows[i].posAt > 0 ? (unsigned long long)rows[i].posAt : 0ULL);
            FeedPut32(&b, rows[i].owner);
            ++n;
        }
        for (int k = 0; k < 4; ++k) b[countAt + k] = (char)((n >> (8 * k)) & 0xFFu);
        out->push_back(b);
    } while (i < rows.size());
}
inline bool IsFeedHeldKind(const char* p, size_t n)
{
    return p != 0 && n >= kFeedHeader && p[1] == 0 && p[2] == 0 && p[3] == 0 && (unsigned int)(unsigned char)p[0] == kFeedHeld;
}
inline bool FeedHeldDecode(const char* p, size_t n, unsigned int* first, std::vector<HeldRow>* rows)
{
    if (!IsFeedHeldKind(p, n)) return false;
    size_t at = kFeedHeader;
    if (n - at < 5) return false;
    const unsigned int f = (unsigned int)(unsigned char)p[at]; at += 1;
    if (f > 1) return false;
    const unsigned int cnt = FeedGet32(p + at); at += 4;
    if (cnt > kFeedHeldEntries) return false;
    std::vector<HeldRow> rs;
    for (unsigned int i = 0; i < cnt; ++i)
    {
        if (n - at < 4) return false;
        const unsigned int len = FeedGet32(p + at); at += 4;
        if (len > kFeedKeyMax || n - at < (size_t)len) return false;
        HeldRow r; r.key.assign(p + at, (size_t)len); at += len;
        if (n - at < 20) return false;
        const unsigned long long fs = FeedGet64(p + at), ps = FeedGet64(p + at + 8);
        if (fs > 0x7FFFFFFFFFFFFFFFULL || ps > 0x7FFFFFFFFFFFFFFFULL) return false;
        r.fileStamp = (long long)fs; r.posAt = (long long)ps; r.owner = FeedGet32(p + at + 16); at += 20;
        rs.push_back(r);
    }
    if (at != n) return false;
    *first = f; rows->swap(rs);
    return true;
}
/* ALREADY HELD (world server, each record of a snapshot page): 1 = against the stamps the game said it holds, the game's apply
   (store.cpp ApplyRemoteRecord) refuses this record as not newer - its file time is at least the record's and it is the same
   writer's copy (an area holder's zone record is taken from another writer although not newer, ZoneRecvTakesNotNewer), and its
   position time is at least the record's later time. A record with neither time is never held. */
inline int FeedHeldCovers(long long heldFile, long long heldPos, unsigned int heldOwner, int srvHasFile, long long srvFile, long long srvPos, unsigned int srvOwner)
{
    const long long f = (srvHasFile && srvFile > 0) ? srvFile : 0;
    const long long p = srvPos > 0 ? srvPos : 0;
    if (f == 0 && p == 0) return 0;
    if (f > 0 && (heldFile < f || heldOwner != srvOwner)) return 0;
    if (heldPos < (f > p ? f : p)) return 0;
    return 1;
}
/* the stamp of a held record's header: its later time - the game holds a position time at least this (FeedHeldCovers), so its apply
   refuses the header as not newer */
inline long long FeedHeldHeaderStamp(int srvHasFile, long long srvFile, long long srvPos)
{
    const long long f = (srvHasFile && srvFile > 0) ? srvFile : 0;
    const long long p = srvPos > 0 ? srvPos : 0;
    return f > p ? f : p;
}
/* T-985 fold 1 (review HIGH): a ground record (ground.<sx>.<sy>) or a box record (box.<...>) is never sent as its header only. The
   game's receive hands those to the ground and box tables before any stamp check (store.cpp GroundRecordArrive / BoxRecordArrive),
   and they need the whole contents: an empty ground record is marked unreadable, an empty box record is not kept. Any spelling of
   the prefix counts, as in the id tests. The game leaves them out of its HELD list; the world server never judges them held. */
inline bool FeedHeldKeyListed(const std::string& key)
{
    return !coopgrec::IsGroundRecId(key) && !coopbrec::IsBoxRecId(key) && !piecerec::IsPieceRecId(key) && !shoprec::IsShopRecId(key);   /* a piece or shop record too */
}
/* the world server's judgement for one record of a snapshot page: 0 for a ground, box, piece or shop id (always sent in full,
   FeedHeldKeyListed), else FeedHeldCovers */
inline int FeedHeldCoversKey(const std::string& key, long long heldFile, long long heldPos, unsigned int heldOwner, int srvHasFile, long long srvFile, long long srvPos, unsigned int srvOwner)
{
    if (!FeedHeldKeyListed(key)) return 0;
    return FeedHeldCovers(heldFile, heldPos, heldOwner, srvHasFile, srvFile, srvPos, srvOwner);
}
/* T-1421 (F1215): A HEADER-ONLY RECORD IS 'YOU ALREADY HOLD IT', NOT 'NO RECORD'. The game's receive of a record with no contents of a
   kind whose receiver needs the whole contents (a door, a building, a cage or a town clock record: store.cpp ApplyRemoteRecord) - as
   a conditional fetch's 'not modified' - takes the contents from the copy this game holds: the row its HELD list named (store.cpp
   StoreFeedTick), when that row has a file time, its later time is at least the header's stamp (the world server's own judgement,
   FeedHeldCovers / FeedHeldHeaderStamp) and its file was read with contents. Else the record is asked for in full once (the
   records-before-the-load FETCH, preload.h kPreFetch, which the world server answers with whole RECORDs) and logged; asked once
   already, logged only. A record with contents, or of another kind, is unchanged. */
enum { kHoPass = 0, kHoOwnCopy = 1, kHoAsk = 2, kHoLogOnly = 3 };
inline int FeedHeaderOnlyDecide(int bytesEmpty, int kindNeedsBytes, int heldHave, long long heldFile, long long heldPos, long long headerStamp, int ownRead, int askedBefore)
{
    if (!bytesEmpty || !kindNeedsBytes) return kHoPass;
    if (heldHave && heldFile > 0 && heldPos >= headerStamp && ownRead) return kHoOwnCopy;
    return askedBefore ? kHoLogOnly : kHoAsk;
}

/* WHO GETS A LIVE FORWARD. RECORD and UNIQUE_STATE go only to a subscribed connection; every other type (RECORD_GONE - review H1 - and the
   DELETED_BITS above all) is not the feed's business. Never to the sender, never to a connection that is not connected. */
enum { kFwdSkip = 0, kFwdSend = 1, kFwdWithheld = 2 };
inline bool FeedGatedType(unsigned int t) { return t == kMsgRecord || t == kMsgUniqueState; }   /* review H1: RECORD_GONE is NOT gated - it reaches a game at the title */
inline int FeedForwardDecide(unsigned int msgType, int connected, int isSender, int feedOn)
{
    if (!connected || isSender) return kFwdSkip;
    if (!FeedGatedType(msgType)) return kFwdSend;
    return feedOn ? kFwdSend : kFwdWithheld;
}

/* THE PAGE (world server). Records strictly after afterKey ("" = from the first), in key order, until at least `budget` bytes
   have been sent - always at least one record while any is left. `send(key, value)` sends one and returns its bytes on the wire.
   Returns whether this page reached the end; *lastKey is the last key sent (afterKey when none was). A record inserted before
   the cursor between two pages, changed or deleted, reached the subscribed game as a live forward, so the game ends equal to
   the source (the offline suite's paging test). Review L3: also at most maxRecords records a page. */
template <class V, class Sender>
inline bool FeedPageWalk(const std::map<std::string, V>& m, const std::string& afterKey, size_t budget, size_t maxRecords, Sender& send, std::string* lastKey, unsigned int* sent)
{
    typename std::map<std::string, V>::const_iterator it = afterKey.empty() ? m.begin() : m.upper_bound(afterKey);
    size_t bytes = 0; unsigned int k = 0; std::string last = afterKey;
    for (; it != m.end(); ++it)
    {
        if (k > 0 && (bytes >= budget || (size_t)k >= maxRecords)) break;
        bytes += send(it->first, it->second);
        ++k; last = it->first;
    }
    *lastKey = last; *sent = k;
    return it == m.end();
}
template <class V, class Sender>
inline bool FeedPageWalk(const std::map<std::string, V>& m, const std::string& afterKey, size_t budget, Sender& send, std::string* lastKey, unsigned int* sent)
{
    return FeedPageWalk(m, afterKey, budget, kFeedPageRecords, send, lastKey, sent);
}
/* THE RECORDS A PAGE COULD NOT CARRY BECAUSE THEY WERE DELETED (world server; T-985 C2b fold 5, protocol 112's PAGE_END gone).
   beginKeys = the keys the BEGIN counted (taken with its total) that no page has judged yet; now = the records held now; the page
   walked the keys after afterKey through lastKey (through the end when last). Every BEGIN key in that range is judged here and
   taken out of beginKeys: one still held was paged (FeedPageWalk carries every key of its range), one not held was deleted before
   this page reached it and is counted. Returns that count. A key is judged once, so an ASK repeated for a range counts nothing
   again; a key added after the BEGIN is not in beginKeys, so a record added and deleted while the snapshot was paged is never
   counted. The game reports the counts (store.cpp recordFeed snapshotGone); whether the snapshot is whole is FeedSnapshotComplete's
   (fold 6) - this take empties beginKeys for it. Counted here and not by the game from the
   RECORD_GONEs it is sent: the world server leaves a record out of what it pages when its delete is QUEUED (OnRecordGoneFrom) but
   tells the games only when the files are gone (WriterApplyOne), which can be after the page that walked past the key. */
template <class V>
inline unsigned int FeedGoneTake(std::set<std::string>* beginKeys, const std::map<std::string, V>& now, const std::string& afterKey, const std::string& lastKey, bool last)
{
    if (beginKeys == 0 || (!last && !(afterKey < lastKey))) return 0;   /* a page that is not the last carried a record after afterKey */
    std::set<std::string>::iterator it = afterKey.empty() ? beginKeys->begin() : beginKeys->upper_bound(afterKey);
    const std::set<std::string>::iterator end = last ? beginKeys->end() : beginKeys->upper_bound(lastKey);
    unsigned int n = 0;
    while (it != end)
    {
        if (now.find(*it) == now.end()) ++n;
        beginKeys->erase(it++);
    }
    return n;
}
/* IS THE SNAPSHOT WHOLE (world server; T-985 C2b fold 6, protocol 112's PAGE_END complete - the game's only test of it,
   mirrorkeep::SnapshotWholeForDrop). The world server knows it exactly; the game used to guess it from counts (pages + deleted >=
   the BEGIN's total, an empty last page = a cut), and a count is fooled both ways: a record created after the BEGIN is paged and
   counted, so it hides one whose send was refused (a false whole - the kept-table drop then removes kept records the world
   server still holds); a record created and deleted after a page's last key leaves an empty last page with nothing deleted that
   the BEGIN counted, which looked exactly like a cut (a false not-whole). 1 only when ALL hold:
   - last: this is the LAST page;
   - hasList: this game's BEGIN key list exists (taken at its first-page ASK; an ASK with no BEGIN behind it has nothing to judge);
   - keysLeft == 0: every key the BEGIN counted was judged by a page (FeedGoneTake: paged, or deleted before its page reached it)
     - a key left is one no page range covered (an ASK that skipped past it);
   - !cut: no page was cut (a key over the wire's bound: that page is answered with an empty LAST page, the keys after it unsent);
   - sendFailed == 0: the send path took every record message of this feed (store_main.cpp FeedPageSender).
   A record created after the BEGIN takes no part: it is not a key the BEGIN counted. */
inline unsigned int FeedSnapshotComplete(bool last, bool hasList, size_t keysLeft, bool cut, long long sendFailed)
{
    return (last && hasList && keysLeft == 0 && !cut && sendFailed == 0) ? 1u : 0u;
}

/* THE ASK DECISION (game). The first page is asked on the first tick on which this game is welcomed on a link it speaks and
   has a running world (engine writes not blocked), once per (world generation, link generation) pair; the next page once the
   last PAGE_END said there is more AND this game holds under kFeedLowWaterBytes from the world server. */
struct FeedAskState
{
    int asked;                 /* an ASK("") went out for (worldGen, linkGen) and no OFF since */
    long worldGen, linkGen;
    int paging;                /* an ASK is out and its PAGE_END has not arrived */
    int wantNext;              /* the last PAGE_END said there is more */
    std::string nextKey;
    unsigned int epoch;        /* +1 at every first ASK and every OFF: a marker of another epoch is stale */
    long counterLinkGen;       /* the link the two counters below count on */
    unsigned long long asksSent, endsGot;   /* one PAGE_END answers each ASK, in order, on one link */
    unsigned int firstAsks;    /* T-985 step 2B: first-page ASKs on counterLinkGen - the world server numbers its AREA_DONE by the same count */
    FeedAskState() : asked(0), worldGen(0), linkGen(0), paging(0), wantNext(0), epoch(0), counterLinkGen(-1), asksSent(0ULL), endsGot(0ULL), firstAsks(0) {}
};
enum { kAskNone = 0, kAskFirst = 1, kAskNext = 2 };
inline int FeedAskDecide(const FeedAskState& s, int welcomed, int blocked, long worldGen, long linkGen, size_t heldBytes, size_t heldEntries)
{
    if (!welcomed || blocked) return kAskNone;
    if (!s.asked || s.worldGen != worldGen || s.linkGen != linkGen) return kAskFirst;
    if (s.wantNext && !s.paging && heldBytes < kFeedLowWaterBytes && heldEntries < kFeedLowWaterEntries) return kAskNext;   /* review L3: bytes AND entries */
    return kAskNone;
}
inline int FeedAskDecide(const FeedAskState& s, int welcomed, int blocked, long worldGen, long linkGen, size_t heldBytes)
{
    return FeedAskDecide(s, welcomed, blocked, worldGen, linkGen, heldBytes, 0);
}
/* the ASK the decision named has been SENT */
inline void FeedAskTaken(FeedAskState* s, int act, long worldGen, long linkGen)
{
    if (act != kAskFirst && act != kAskNext) return;
    if (s->counterLinkGen != linkGen) { s->counterLinkGen = linkGen; s->asksSent = 0ULL; s->endsGot = 0ULL; s->firstAsks = 0; }
    ++s->asksSent; s->paging = 1; s->wantNext = 0;
    if (act == kAskFirst) { s->asked = 1; s->worldGen = worldGen; s->linkGen = linkGen; s->nextKey.clear(); ++s->epoch; ++s->firstAsks; }
}
/* a PAGE_END arrived on link `linkGen`: 1 when it answers the LATEST ask (its marker is queued), 0 when it is stale - an
   answer to an ask made before an OFF, or on another link. */
inline int FeedPageEndArrived(FeedAskState* s, long linkGen, const std::string& lastKey, unsigned int last)
{
    if (s->counterLinkGen != linkGen) return 0;
    ++s->endsGot;
    if (s->endsGot != s->asksSent || !s->asked || !s->paging) return 0;
    s->paging = 0;
    if (last == 0) { s->wantNext = 1; s->nextKey = lastKey; } else { s->wantNext = 0; s->nextKey.clear(); }
    return 1;
}
/* the world is going away (every load, and quitting to the menu): returns whether an OFF is owed (an ASK went out) */
inline int FeedOffTaken(FeedAskState* s)
{
    const int was = s->asked;
    s->asked = 0; s->paging = 0; s->wantNext = 0; s->nextKey.clear(); ++s->epoch;
    return was;
}

/* the link to the world server dropped: the world server erased this game's subscription with the connection, so nothing is
   asked any more and no OFF is owed for it (an OFF now would reach the next connection before its WELCOME). The next ASK is a
   first page, on the next welcomed link. */
inline void FeedLinkDropped(FeedAskState* s)
{
    s->asked = 0; s->paging = 0; s->wantNext = 0; s->nextKey.clear();
}

/* Review L4: a BEGIN arrived on link `linkGen` - 1 when it answers the LATEST ask (it comes before that ask's PAGE_END), 0 when
   it is stale like a stale PAGE_END (an ask made before an OFF, or on another link). Read only - the PAGE_END counts. */
inline int FeedBeginArrived(const FeedAskState& s, long linkGen)
{
    return (s.counterLinkGen == linkGen && s.asked && s.paging && s.endsGot + 1ULL == s.asksSent) ? 1 : 0;
}
/* Review L1: an OFF that could not be sent is OWED on the link it was due on (owedLink; -1 none). Retried while that link is
   up; dropped once the link has moved (the world server erased the subscription with the old connection). */
enum { kOffNone = 0, kOffRetry = 1, kOffDrop = 2 };
inline int FeedOffRetryDecide(long owedLink, long curLink, int linkUp)
{
    if (owedLink < 0) return kOffNone;
    if (curLink != owedLink) return kOffDrop;
    return linkUp ? kOffRetry : kOffNone;
}
/* Review M1: THE CACHED NOTEBOOK NUMBER ONLY RISES WITHIN ONE LINK. A feed page (an older number) waits in the arrival queue
   while the RECORD_SEQ echo of this game's own later write (a newer number) is applied at once; the page's drain must not wind
   the number back. A lower number is legitimate only across links (a REPAIR drops the link). 1 = write it. */
/* T-1578 group D (review BLOCK 2): a whole-record rewrite of a g_records entry (store.cpp RecordPutKeepSeq) keeps the entry's world-server
   seq and its link when the new record carries none (0 - a zero carries no information, as at StoreNoteRecordSeq): the seq is the version
   this game's next write or delete names. 1 = keep the old seq. */
inline int RewriteKeepsSeq(unsigned long long newSeq) { return newSeq == 0 ? 1 : 0; }
inline int FeedSeqNoteDecide(unsigned long long cached, long cachedLink, unsigned long long incoming, long curLink)
{
    if (cachedLink != curLink) return 1;
    return incoming >= cached ? 1 : 0;
}

/* THE MARKER (game): {u32 epoch} + the PAGE_END as it arrived, queued behind the page's records and applied by the drain in
   arrival order. The LAST page's marker says this world's snapshot is applied; the FIRST such marker on a link also ends the
   notebook's push for StoreRepushUpTick (index done, repush armed) - once per link, as before. */
enum { kMarkStale = 0, kMarkPage = 1, kMarkEndFirst = 2, kMarkEndAgain = 3 };
inline void FeedMarkerEncode(std::vector<char>* b, unsigned int epoch, const std::vector<char>& pageEnd)
{
    b->clear(); FeedPut32(b, epoch); b->insert(b->end(), pageEnd.begin(), pageEnd.end());
}
inline bool FeedMarkerDecode(const std::vector<char>& b, unsigned int* epoch, FeedMsg* m)
{
    if (b.size() < 4 + kFeedHeader) return false;
    FeedMsg t;
    if (!FeedDecode(&b[4], b.size() - 4, &t) || t.kind != (unsigned int)kFeedPageEnd) return false;
    *epoch = FeedGet32(&b[0]); *m = t;
    return true;
}
inline int FeedMarkerApply(unsigned int markerEpoch, unsigned int curEpoch, unsigned int last, bool* indexDone, bool* snapshotApplied, int* repushPending)
{
    if (markerEpoch != curEpoch) return kMarkStale;
    if (last == 0) return kMarkPage;
    *snapshotApplied = true;
    if (*indexDone) return kMarkEndAgain;
    *indexDone = true; *repushPending = 1;
    return kMarkEndFirst;
}

/* ---- T-985 step 2B: AREA_DONE (down, kind 10) {u32 epoch, u8 all, u32 n, n * u16 area key} ----
   The world server says the records of the named areas (all = 1: of every area) have all been sent for this snapshot. It follows
   the PAGE_END on the same reliable channel; the game queues it behind the records as a marker (FeedMarkerEncode, as the PAGE_END)
   and the drain stamps each named area (or the whole table) with the link generation (store.cpp StoreAreaDoneApply). Each gate that
   read "the feed is done" asks whether ITS OWN AREA is done. Step 2B: the server sends only all = 1, right after the last PAGE_END
   (the empty malformed last page too), so every gate's answer is the old one; store.cpp counts any disagreement (gateDisagree).
   epoch = this connection's count of first-page ASKs (store_main.cpp g_feedFirstAsks; the game's FeedAskState::firstAsks): an
   AREA_DONE of an earlier snapshot on the link is stale. The area key is y * 64 + x (cooplive::AreaKey, zones.cpp Key()). */
const unsigned int kFeedAreaDone = 10;
const int kFeedAreaGrid = 64;
const int kFeedAreaKeys = kFeedAreaGrid * kFeedAreaGrid;   /* 4096 */
const int kFeedAreaNone = -1;                              /* no area: only the whole feed (all = 1) answers */
const int kFeedAreaAny = -2;                               /* any area: the stamp of the last AREA_DONE applied */
const size_t kFeedAreaDoneMax = 4096;                      /* at most this many keys a message */

inline int FeedAreaKey(int x, int y) { return (x >= 0 && x < kFeedAreaGrid && y >= 0 && y < kFeedAreaGrid) ? y * kFeedAreaGrid + x : kFeedAreaNone; }
/* items.cpp's sector index is x * 64 + y (GrcCentre, BoxRecSecOfId): the same sector's area key */
inline int FeedSecXYAreaKey(int sec)
{
    if (sec < 0 || sec >= kFeedAreaKeys) return kFeedAreaNone;
    return FeedAreaKey(sec / kFeedAreaGrid, sec % kFeedAreaGrid);
}
/* "zone.<X>.<Y>" (store.cpp ZoneIdOfPath) -> FeedAreaKey(X, Y); kFeedAreaNone for any other text */
inline int FeedZoneIdAreaKey(const std::string& id)
{
    if (id.size() < 8 || id.compare(0, 5, "zone.") != 0) return kFeedAreaNone;
    size_t at = 5;
    int v[2] = { 0, 0 };
    for (int f = 0; f < 2; ++f)
    {
        int digits = 0, x = 0;
        while (at < id.size() && id[at] >= '0' && id[at] <= '9')
        {
            if (digits >= 3) return kFeedAreaNone;
            x = x * 10 + (id[at] - '0'); ++digits; ++at;
        }
        if (digits == 0) return kFeedAreaNone;
        v[f] = x;
        if (f == 0) { if (at >= id.size() || id[at] != '.') return kFeedAreaNone; ++at; }
    }
    if (at != id.size()) return kFeedAreaNone;
    return FeedAreaKey(v[0], v[1]);
}

struct AreaDoneMsg
{
    unsigned int epoch, all;
    std::vector<unsigned short> keys;
    AreaDoneMsg() : epoch(0), all(0) {}
};
/* An encode that refuses (a key out of the grid, more than kFeedAreaDoneMax keys) appends nothing. */
inline bool FeedEncodeAreaDone(std::vector<char>* b, unsigned int epoch, bool all, const std::vector<unsigned short>& keys)
{
    if (keys.size() > kFeedAreaDoneMax) return false;
    for (size_t i = 0; i < keys.size(); ++i) if ((int)keys[i] >= kFeedAreaKeys) return false;
    FeedHead(b, kFeedAreaDone); FeedPut32(b, epoch); b->push_back(all ? (char)1 : (char)0); FeedPut32(b, (unsigned int)keys.size());
    for (size_t i = 0; i < keys.size(); ++i) { b->push_back((char)(keys[i] & 0xFFu)); b->push_back((char)((keys[i] >> 8) & 0xFFu)); }
    return true;
}
inline bool IsFeedAreaDoneKind(const char* p, size_t n)
{
    return p != 0 && n >= kFeedHeader && p[1] == 0 && p[2] == 0 && p[3] == 0 && (unsigned int)(unsigned char)p[0] == kFeedAreaDone;
}
inline bool FeedAreaDoneDecode(const char* p, size_t n, AreaDoneMsg* out)
{
    if (!IsFeedAreaDoneKind(p, n)) return false;
    size_t at = kFeedHeader;
    if (n - at < 9) return false;
    AreaDoneMsg m;
    m.epoch = FeedGet32(p + at); m.all = (unsigned int)(unsigned char)p[at + 4];
    const unsigned int cnt = FeedGet32(p + at + 5); at += 9;
    if (m.all > 1 || cnt > (unsigned int)kFeedAreaDoneMax) return false;
    if (n - at != (size_t)cnt * 2) return false;
    for (unsigned int i = 0; i < cnt; ++i)
    {
        const unsigned int k = (unsigned int)(unsigned char)p[at] | ((unsigned int)(unsigned char)p[at + 1] << 8); at += 2;
        if ((int)k >= kFeedAreaKeys) return false;
        m.keys.push_back((unsigned short)k);
    }
    *out = m;
    return true;
}
/* THE AREA_DONE MARKER (game): {u32 epoch} + the AREA_DONE as it arrived (FeedMarkerEncode), applied by the drain in arrival order */
inline bool IsFeedAreaDoneMarker(const std::vector<char>& b) { return b.size() >= 4 + kFeedHeader && IsFeedAreaDoneKind(&b[4], b.size() - 4); }
inline bool FeedAreaDoneMarkerDecode(const std::vector<char>& b, unsigned int* epoch, AreaDoneMsg* m)
{
    if (!IsFeedAreaDoneMarker(b)) return false;
    AreaDoneMsg t;
    if (!FeedAreaDoneDecode(&b[4], b.size() - 4, &t)) return false;
    *epoch = FeedGet32(&b[0]); *m = t;
    return true;
}
/* an AREA_DONE arrived on link `linkGen`: 1 when it belongs to this link's latest first-page ASK and that snapshot's last PAGE_END
   has been taken (nothing out, no next page wanted); 0 = stale */
inline int FeedAreaDoneArrived(const FeedAskState& s, long linkGen, unsigned int wireEpoch)
{
    return (s.counterLinkGen == linkGen && s.asked && !s.paging && !s.wantNext && wireEpoch == s.firstAsks) ? 1 : 0;
}
/* THE STAMP (fold, review LOW 4): (generation << 32) | link. The generation (store.cpp g_areaDoneGen) moves at every clear - each
   WELCOME and every world load - so a stamp written before a clear never reads as done after it, on the same link too. -1 = not done. */
inline long long FeedAreaStampMake(long gen, long link) { return (gen < 0 || link < 0) ? -1LL : (((long long)gen << 32) | (long long)(unsigned long)link); }
inline long FeedAreaStampGen(long long stamp) { return stamp < 0 ? -1L : (long)(stamp >> 32); }
/* THE TABLE (game): per area the stamp at which it was done, the whole-table stamp, and the stamp of the last write (any area). The
   plugin writes and reads each with interlocked calls (store.cpp); the offline suite uses these. */
struct AreaDoneTable
{
    volatile long long all, some;
    volatile long long area[kFeedAreaKeys];
    volatile long long stale[kFeedAreaKeys];   /* T-1339: the stamp at which an AREA_STALE named the area (-1 none); it holds in that generation only */
    AreaDoneTable() { Clear(); }
    void Clear() { all = -1; some = -1; for (int i = 0; i < kFeedAreaKeys; ++i) { area[i] = -1; stale[i] = -1; } }
    void Apply(const AreaDoneMsg& m, long long stamp)   /* a partial AREA_DONE (all = 0): its named areas - done, and (T-1339) no longer stale */
    {
        for (size_t i = 0; i < m.keys.size(); ++i) if ((int)m.keys[i] < kFeedAreaKeys) { area[m.keys[i]] = stamp; stale[m.keys[i]] = -1; }
        some = stamp;
    }
    void Stale(const AreaDoneMsg& m, long long stamp)   /* T-1339: an AREA_STALE - its named areas read as not done until their AREA_DONE */
    {
        for (size_t i = 0; i < m.keys.size(); ++i) if ((int)m.keys[i] < kFeedAreaKeys) stale[m.keys[i]] = stamp;
    }
    long long StaleStamp(int k) const { return (k < 0 || k >= kFeedAreaKeys) ? -1 : stale[k]; }
    long long Stamp(int k) const
    {
        if (k == kFeedAreaAny) return some;
        if (k < 0 || k >= kFeedAreaKeys) return -1;
        return area[k];
    }
};
/* THE LAST PAGE'S MARKER (fold, review MED 1 + 2): in 2B it says every area is done - written before g_feedDoneLinkGen, so a gate
   never sees the feed done and its area not. STEP D (filtering): the marker must stop doing this; only AREA_DONE all = 1 may then. */
inline void FeedAreaMarkAll(AreaDoneTable* t, long long stamp) { t->all = stamp; t->some = stamp; }
/* AREA_DONE AT THE DRAIN: all = 1 only counts (the marker set the whole table already) - kAdAllMismatch when the whole table is not at
   this feed's stamp, i.e. it names a feed the marker did not complete; all = 0 stamps its named areas and settles their reads (step C) */
enum { kAdAllCounted = 0, kAdAllMismatch = 1, kAdAreas = 2 };
inline int FeedAreaDoneDecide(long long allStampNow, unsigned int all, long long stamp)
{
    if (all != 0) return (stamp >= 0 && allStampNow == stamp) ? kAdAllCounted : kAdAllMismatch;
    return kAdAreas;
}
/* THE ZONE GATES (the area read, load-from-record): done ON this link in this generation - g_feedDoneLinkGen's meaning, area by area */
inline int FeedAreaDoneOnLink(long long allStamp, long long areaStamp, long gen, long link)
{
    const long long want = FeedAreaStampMake(gen, link);
    return (want >= 0 && (allStamp == want || areaStamp == want)) ? 1 : 0;
}
/* THE SNAPSHOT GATES (ground, boxes, the town): done in this generation, on any link - StoreSnapshotApplied's meaning, area by area */
inline int FeedAreaDoneHeld(long long allStamp, long long areaStamp, long gen)
{
    return (gen >= 0 && (FeedAreaStampGen(allStamp) == gen || FeedAreaStampGen(areaStamp) == gen)) ? 1 : 0;
}
/* ---- T-1339 (protocol 153): AREA_STALE (down, kind 11) {u32 epoch, u32 n, n * u16 area key} ----
   The world server HELD a record write of each named area for this game (the area is outside its interest - src/common/aoifilter.h):
   the game's copy of that area may be older than the world server's. Sent once per area until its catch-up; the catch-up (the area's
   records written since, then AREA_DONE all = 0 naming it) follows on the SAME line, so the STALE always comes before that DONE.
   The game queues it as a marker behind the records (FeedMarkerEncode, as AREA_DONE) and the drain stamps the named areas STALE; from
   then every reader gate reads that area as not done - the whole-table mark of the first download included - until an AREA_DONE
   all = 0 names it (AreaDoneTable::Apply). Epoch and arrival rule: AREA_DONE's (FeedAreaDoneArrived). */
const unsigned int kFeedAreaStale = 11;
inline bool FeedEncodeAreaStale(std::vector<char>* b, unsigned int epoch, const std::vector<unsigned short>& keys)
{
    if (keys.empty() || keys.size() > kFeedAreaDoneMax) return false;
    for (size_t i = 0; i < keys.size(); ++i) if ((int)keys[i] >= kFeedAreaKeys) return false;
    FeedHead(b, kFeedAreaStale); FeedPut32(b, epoch); FeedPut32(b, (unsigned int)keys.size());
    for (size_t i = 0; i < keys.size(); ++i) { b->push_back((char)(keys[i] & 0xFFu)); b->push_back((char)((keys[i] >> 8) & 0xFFu)); }
    return true;
}
inline bool IsFeedAreaStaleKind(const char* p, size_t n)
{
    return p != 0 && n >= kFeedHeader && p[1] == 0 && p[2] == 0 && p[3] == 0 && (unsigned int)(unsigned char)p[0] == kFeedAreaStale;
}
/* into an AreaDoneMsg (all = 0): at least one key, each on the grid, nothing after the last */
inline bool FeedAreaStaleDecode(const char* p, size_t n, AreaDoneMsg* out)
{
    if (!IsFeedAreaStaleKind(p, n)) return false;
    size_t at = kFeedHeader;
    if (n - at < 8) return false;
    AreaDoneMsg m;
    m.epoch = FeedGet32(p + at);
    const unsigned int cnt = FeedGet32(p + at + 4); at += 8;
    if (cnt == 0 || cnt > (unsigned int)kFeedAreaDoneMax || n - at != (size_t)cnt * 2) return false;
    for (unsigned int i = 0; i < cnt; ++i)
    {
        const unsigned int k = (unsigned int)(unsigned char)p[at] | ((unsigned int)(unsigned char)p[at + 1] << 8); at += 2;
        if ((int)k >= kFeedAreaKeys) return false;
        m.keys.push_back((unsigned short)k);
    }
    *out = m;
    return true;
}
inline bool IsFeedAreaStaleMarker(const std::vector<char>& b) { return b.size() >= 4 + kFeedHeader && IsFeedAreaStaleKind(&b[4], b.size() - 4); }
inline bool FeedAreaStaleMarkerDecode(const std::vector<char>& b, unsigned int* epoch, AreaDoneMsg* m)
{
    if (!IsFeedAreaStaleMarker(b)) return false;
    AreaDoneMsg t;
    if (!FeedAreaStaleDecode(&b[4], b.size() - 4, &t)) return false;
    *epoch = FeedGet32(&b[0]); *m = t;
    return true;
}
/* THE OVERRIDE: an AREA_STALE stamp holds in its own generation only (a WELCOME or a world load moves the generation, and the next
   first download carries every latest copy) */
inline int FeedAreaStaleNow(long long staleStamp, long gen) { return (gen >= 0 && staleStamp >= 0 && FeedAreaStampGen(staleStamp) == gen) ? 1 : 0; }
/* EVERY READER GATE (T-1339): done as before (the area's own mark OR the whole table's) AND not stale */
inline int FeedAreaReadyOnLink(long long allStamp, long long areaStamp, long long staleStamp, long gen, long link)
{
    return (FeedAreaDoneOnLink(allStamp, areaStamp, gen, link) != 0 && FeedAreaStaleNow(staleStamp, gen) == 0) ? 1 : 0;
}
inline int FeedAreaReadyHeld(long long allStamp, long long areaStamp, long long staleStamp, long gen)
{
    return (FeedAreaDoneHeld(allStamp, areaStamp, gen) != 0 && FeedAreaStaleNow(staleStamp, gen) == 0) ? 1 : 0;
}
/* THE DETECTOR (game, at an AREA_DONE all = 0 of area k): the world server sends that DONE only behind a catch-up, and every catch-up
   only after an AREA_STALE for the area - so a DONE finding the area NOT stale means records of an area this game read as done were
   arriving late (kAdLate when the area is loaded here - store.cpp lateRecordDone, must stay 0; kAdNotStale when it is not loaded) */
enum { kAdStaleCleared = 0, kAdNotStale = 1, kAdLate = 2 };
inline int FeedAreaDoneStaleJudge(long long staleStamp, long gen, int loadedHere)
{
    if (FeedAreaStaleNow(staleStamp, gen)) return kAdStaleCleared;
    return loadedHere == 1 ? kAdLate : kAdNotStale;
}

/* the settle of named areas: is area k one of them */
inline bool FeedAreaListHas(const std::vector<unsigned short>& keys, int k)
{
    if (k < 0) return false;
    for (size_t i = 0; i < keys.size(); ++i) if ((int)keys[i] == k) return true;
    return false;
}

}   /* namespace coopfeed */

#endif

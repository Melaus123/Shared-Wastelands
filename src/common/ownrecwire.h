/* ownrecwire.h - T-885 piece 1 "Upload" (docs/design-ownrec.md sections 1, 2, 5, 6, 8; owner 1734 / 1745 a / 1746 c / 1747 a / 1752 a).
 *
 * WHAT IT IS FOR. Every record a player's game writes into its own records folder (squads, squad settings, money, research, map,
 * standings, buildings, help, and the three small text files) is sent to the world server right after it lands on the player's
 * disk, and the world server keeps a copy in <world folder>\own\<profile id>\, answering each one only once the copy is on its own
 * disk. In this piece NOTHING READS THE SERVER'S COPY: the player's own folder is still the only source.
 *
 * PIECE 2 "Take" (protocol 163, design sections 3 and 6): BEFORE EVERY LOAD the game asks the world server what it holds for this
 * player (INDEX_ASK -> INDEX), fetches every record the world holds newer than its own (GET -> REC ... END), writes them into its own
 * folder as committed records with the world's W, raises its write counter to the world's highest W, and sets own.sent to the
 * world's INDEX (the class "a cache fed only by received messages"). A record whose local W is above the world's is an unconfirmed
 * write: kept and sent (owner 1745 a). An older folder put back is replaced by the world's copies (owner 1753, no new player text).
 *
 * THE MESSAGE. OWNREC, store-link message 105, world-server protocol 163 (piece 1 was 162). Kinds:
 *   PUT (up)  {u8 1, str store, str key, u64 W, u32 len, u32 crc, u32 people, u64 at, len bytes}   (at: the record's own write time,
 *             unix seconds of the writing PC's own index line; 0 for a text file - piece 2 review fold, finding 5)
 *   OK (down) {u8 2, str key, u64 W, u64 R, u8 verdict, u8 why}
 *   INDEX_ASK (up)  {u8 3, u32 token, str store}
 *   INDEX (down)    {u8 4, u32 token, u8 status, u32 n, n * (str key, u64 W, u64 R, u32 len, u32 crc, u32 people, u64 at)}
 *   GET (up)        {u8 5, u32 token, u32 n, n * str key}
 *   REC (down)      {u8 6, u32 token, str key, u8 found, u64 W, u64 R, u32 crc, u32 people, u64 at, u32 len, len bytes}
 *   END (down)      {u8 7, u32 token, u32 asked, u32 found, u8 status}   (every GET is answered with an END - a malformed one too, status
 *                   malformed, carrying the exchange number read from its first bytes)
 *   str = u16 length + bytes (at most kStrMax); integers little-endian. A PUT over 32 KB goes as CHUNKs (livefirst.h) like any frame.
 * W is the game's write number for that record (own.index's seq; for the three text files the store's write counter when sent);
 * R is the world server's receipt number, taken from the world's own record counter (world.gen keeps it across a reset), never
 * issued twice. The profile is NEVER in the message: the world server takes it from the admitted connection.
 *
 * Pure: no disk, no clock, no engine, no Windows. C++03. The game (src/coop-plugin/ownupload.cpp), the world server
 * (src/coop-store/store_main.cpp) and the offline suite compile this same header.
 */
#ifndef SW_OWNRECWIRE_H
#define SW_OWNRECWIRE_H

#include <string>
#include <vector>
#include <map>
#include <set>
#include <utility>
#include <cstdio>
#include <algorithm>
#include "storemeta.h"   /* coopstore::Crc32 */
#include "ownrec.h"      /* the game's own readers of each record kind */
#include "personholder.h"   /* the holder rows an INDEX ends with */
#include "handrec.h"     /* pp.handover's line reader */
#include "settingsrec.h"   /* T-1580 piece 9 (protocol 198): pp.settings' reader as the game's lay reads it (setrec::Decode) */
#include "moneywire.h"   /* pp.money's reader as the game's load reads it (moneyw::DecodeRec, versions 1 and 2) - review fold 6 */

namespace ownrecw {

const unsigned int kMsgOwnRec = 105u;   /* both ways; the next after PLAYER_MODS 104 */
const unsigned int kProtocol = 232u;    /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): a LIVE's inner message, a ground record, a trade's objects and an own record may be bigger (liveenvelope.h kLiveInnerMax, groundrec.h kGrMaxBytes, tradewire.h kMaxBodyBytes, ownrecwire.h kMaxRecord), and a pack in them may hold more than 256 rows (bagwire.h kBagMaxRows) - a world server or game of 227 refuses one past its own limits; the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries OWNREC (162: PUT / OK; 163: T-885 piece 2's INDEX_ASK / INDEX / GET / REC / END; 164: the merge with effort/t1167b's TRADE) */
enum { kPut = 1, kOk = 2, kIndexAsk = 3, kIndex = 4, kGet = 5, kRec = 6, kEnd = 7 };
/* the four answers (design section 2) */
enum { kStored = 1, kDuplicate = 2, kSuperseded = 3, kRefused = 4 };
/* why a PUT was refused (kWhyNone for every other answer) */
enum { kWhyNone = 0, kWhyMalformed = 1, kWhySize = 2, kWhyCrc = 3, kWhyUnreadable = 4, kWhyKey = 5, kWhyProfile = 6, kWhyConflict = 7,
       kWhyWrite = 8, kWhyStore = 9, kWhyProfileFull = 10, kWhyStaleBase = 11 };   /* staleBase (T-1578 group D): a superseded answer's why - the PUT's base is older than the receipt held */
const unsigned int kMaxRecord = 31u << 20;           /* one record: what still crosses the link whole as one frame (livefirst::kJoinMax less a MiB for the envelope).
                                                        The hand-over lines (pp.handover) hold whole packs, so no smaller size is sure to hold them */
const unsigned long long kMaxProfile = 33554432ULL;  /* 32 MB: one profile's records together */
const size_t kStrMax = 256;
const size_t kKeyMax = 160;
const char* const kOwnDir = "own";                   /* <world folder>\own\<profile id>\ */
const char* const kServerIndex = "own.index";        /* the world server's per-profile index - its line is the commit point */
const char* const kSentFile = "own.sent";            /* the game's outbox file in its records folder */

inline const char* VerdictName(int v)
{
    return v == kStored ? "stored" : v == kDuplicate ? "duplicate" : v == kSuperseded ? "superseded" : v == kRefused ? "refused" : "?";
}
inline const char* WhyName(int w)
{
    switch (w)
    {
    case kWhyNone: return "none"; case kWhyMalformed: return "malformed"; case kWhySize: return "size"; case kWhyCrc: return "crc";
    case kWhyUnreadable: return "unreadable"; case kWhyKey: return "key"; case kWhyProfile: return "profile"; case kWhyConflict: return "conflict";
    case kWhyWrite: return "write"; case kWhyStore: return "store"; case kWhyProfileFull: return "profileFull"; case kWhyStaleBase: return "staleBase";
    default: return "?";
    }
}

/* ---- which records travel (design section 1) ---- */
inline bool KeyCharOk(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'; }
/* the three small text files, sent whole each time they change */
inline bool IsTextKey(const std::string& k) { return k == "pp.left.notes" || k == "pp.ledger" || k == "pp.handover"; }
/* every key that travels: the indexed records (squads, squad settings, the four categories, buildings, help) and the text files.
   A key is a file name in both folders, so only [A-Za-z0-9_.-], never "..", never a leading dot. */
inline bool IsTravelKey(const std::string& k)
{
    if (k.empty() || k.size() > kKeyMax || k[0] == '.' || k.find("..") != std::string::npos) return false;
    for (std::string::size_type i = 0; i < k.size(); ++i) if (!KeyCharOk(k[i])) return false;
    if (IsTextKey(k)) return true;
    if (k == "pp.money" || k == "pp.research" || k == "pp.map" || k == "pp.faction" || k == "pp.build" || k == "pp.help") return true;
    if (k == "pp.outposts") return true;   /* T-1580 piece 1 (protocol 195): the outposts this player has found */
    if (k == "pp.settings") return true;   /* T-1580 piece 9 (protocol 198): the player's AI options, formation and camera (settingsrec.h) */
    if (k.size() > 9 && k.compare(0, 9, "pp.squad.") == 0) return true;
    if (k.size() > 10 && k.compare(0, 10, "pp.sqhead.") == 0) return true;
    return false;
}
/* the world server's folder name for a profile id (profiles.h "<player id>.<n>"): the same safe characters, at most 64 */
inline bool ProfileFolderOk(const std::string& p)
{
    if (p.empty() || p.size() > 64 || p[0] == '.' || p.find("..") != std::string::npos) return false;
    for (std::string::size_type i = 0; i < p.size(); ++i) if (!KeyCharOk(p[i])) return false;
    return true;
}

/* ---- the content check: read to its end with the reader the game's load uses for that kind (the class "a stored copy trusted
   from its checksum alone"). true = readable. ---- */
inline bool TextLinesAll(const std::string& text, int kind)
{
    std::string::size_type from = 0;
    while (from < text.size())
    {
        std::string::size_type nl = text.find('\n', from);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(from, nl - from);
        from = nl + 1;
        while (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        if (line.empty()) continue;
        if (kind == 0) { hovrec::HandLine h; if (hovrec::HandLineParse(line, &h) == 0) return false; }
        else { coopown::LedgerEntry e; if (coopown::LedgerLineParse(line, &e) == 0) return false; }
    }
    return true;
}
inline bool ContentReadable(const std::string& key, const char* p, size_t n)
{
    for (size_t i = 0; IsTextKey(key) && i < n; ++i) if (p[i] == 0) return false;   /* a text file holds no NUL */
    if (key == "pp.left.notes")
    {
        std::vector<coopown::LeftNote> v;
        return coopown::LeftNoteParseAll(std::string(p, p + n), &v) == 0;
    }
    if (key == "pp.ledger") return TextLinesAll(std::string(p, p + n), 1);
    if (key == "pp.handover") return TextLinesAll(std::string(p, p + n), 0);
    if (n == 0) return false;
    const std::vector<char> b(p, p + n);
    if (key.compare(0, 9, "pp.squad.") == 0) { coopown::GdcScanOut o; return coopown::GdcScan(p, n, key, &o); }
    if (key.compare(0, 10, "pp.sqhead.") == 0) { coopown::SquadHead h; return coopown::DecodeSquadHead(b, &h); }
    if (key == "pp.money") { int m = 0, ver = 0; moneyw::Ledger l; return moneyw::DecodeRec(b, &m, &l, &ver); }   /* review fold 6 (T2509): the game writes VERSION 2 (balance + the T-810 ledger, 36 bytes with no rows), which coopown::DecodeMoney (version 1 only) refused */
    if (key == "pp.research") { coopown::ResearchRec r; return coopown::DecodeResearch(b, &r); }
    if (key == "pp.map") { std::vector<coopown::MapRow> r; return coopown::DecodeMap(b, &r); }
    if (key == "pp.faction") { coopown::FactionRec f; return coopown::DecodeFaction(b, &f); }
    if (key == "pp.build") { std::vector<coopown::BuildRow> r; return coopown::DecodeBuildRec(b, &r); }
    if (key == "pp.help") { std::vector<coopown::HelpRecRow> r; return coopown::DecodeHelpRec(b, &r); }
    if (key == "pp.outposts") { std::set<unsigned int> r; return coopown::DecodeOutpostsRec(b, &r); }   /* T-1580 piece 1 */
    if (key == "pp.settings") { setrec::Settings st; return setrec::Decode(b, &st); }   /* T-1580 piece 9: version 1 only, every limit */
    return false;
}

/* ---- the wire ---- */
inline void PutU8(std::vector<char>* b, unsigned int v) { b->push_back((char)(v & 0xFF)); }
inline void PutU16(std::vector<char>* b, unsigned int v) { PutU8(b, v); PutU8(b, v >> 8); }
inline void PutU32(std::vector<char>* b, unsigned int v) { PutU16(b, v & 0xFFFF); PutU16(b, v >> 16); }
inline void PutU64(std::vector<char>* b, unsigned long long v) { PutU32(b, (unsigned int)(v & 0xFFFFFFFFULL)); PutU32(b, (unsigned int)(v >> 32)); }
inline bool PutStr(std::vector<char>* b, const std::string& s)
{
    if (s.size() > kStrMax) return false;
    PutU16(b, (unsigned int)s.size()); b->insert(b->end(), s.begin(), s.end()); return true;
}
struct Cur { const unsigned char* p; size_t n, at; bool bad; };
inline void CurInit(Cur* c, const char* p, size_t n) { c->p = (const unsigned char*)p; c->n = p ? n : 0; c->at = 0; c->bad = false; }
inline unsigned int GetU8(Cur* c) { if (c->bad || c->at + 1 > c->n) { c->bad = true; return 0; } return c->p[c->at++]; }
inline unsigned int GetU16(Cur* c) { const unsigned int a = GetU8(c); return a | (GetU8(c) << 8); }
inline unsigned int GetU32(Cur* c) { const unsigned int a = GetU16(c); return a | (GetU16(c) << 16); }
inline unsigned long long GetU64(Cur* c) { const unsigned long long a = GetU32(c); return a | ((unsigned long long)GetU32(c) << 32); }
inline void GetStr(Cur* c, std::string* s)
{
    const unsigned int n = GetU16(c);
    if (c->bad || n > kStrMax || c->at + n > c->n) { c->bad = true; return; }
    s->assign((const char*)c->p + c->at, n); c->at += n;
}

/* base (T-1578 group D): the world server's receipt R this game last had confirmed for the key (its own.sent row; 0 = none) - the version
   the write was made from (JudgeBase) */
struct Put
{
    std::string store, key; unsigned long long w; unsigned int len, crc, people; unsigned long long at, base; std::vector<char> bytes;
    Put() : w(0), len(0), crc(0), people(0), at(0), base(0) {}
};
/* hw / hcrc (T-1578 group D): with verdict superseded why staleBase, the W and CRC of the copy the world server holds (r is its receipt); 0 otherwise */
struct Ok
{
    std::string key; unsigned long long w, r; unsigned int verdict, why; unsigned long long hw; unsigned int hcrc;
    Ok() : w(0), r(0), verdict(0), why(0), hw(0), hcrc(0) {}
};
inline bool EncodePut(const Put& m, std::vector<char>* b)
{
    b->clear();
    if (m.bytes.size() != (size_t)m.len) return false;
    PutU8(b, kPut);
    if (!PutStr(b, m.store) || !PutStr(b, m.key)) return false;
    PutU64(b, m.w); PutU32(b, m.len); PutU32(b, m.crc); PutU32(b, m.people); PutU64(b, m.at); PutU64(b, m.base);
    b->insert(b->end(), m.bytes.begin(), m.bytes.end());
    return true;
}
/* false = malformed: a wrong kind, a string over its bound, a length that is not exactly the bytes that follow */
inline bool DecodePut(const char* p, size_t n, Put* m)
{
    Cur c; CurInit(&c, p, n);
    if (GetU8(&c) != kPut || c.bad) return false;
    GetStr(&c, &m->store); GetStr(&c, &m->key);
    m->w = GetU64(&c); m->len = GetU32(&c); m->crc = GetU32(&c); m->people = GetU32(&c); m->at = GetU64(&c); m->base = GetU64(&c);
    if (c.bad || c.n - c.at != (size_t)m->len) return false;
    m->bytes.assign(p + c.at, p + c.n);
    return true;
}
inline bool EncodeOk(const Ok& m, std::vector<char>* b)
{
    b->clear(); PutU8(b, kOk);
    if (!PutStr(b, m.key)) return false;
    PutU64(b, m.w); PutU64(b, m.r); PutU8(b, m.verdict); PutU8(b, m.why); PutU64(b, m.hw); PutU32(b, m.hcrc);
    return true;
}
inline bool DecodeOk(const char* p, size_t n, Ok* m)
{
    Cur c; CurInit(&c, p, n);
    if (GetU8(&c) != kOk || c.bad) return false;
    GetStr(&c, &m->key); m->w = GetU64(&c); m->r = GetU64(&c); m->verdict = GetU8(&c); m->why = GetU8(&c); m->hw = GetU64(&c); m->hcrc = GetU32(&c);
    if (c.bad || c.at != c.n || m->verdict < kStored || m->verdict > kRefused) return false;
    return true;
}

/* ---- THE PER-KEY VERDICT (world server; design section 2 "The numbers") ----
   The record has already passed the length, CRC and reader checks. held = what this profile's folder holds for the key.
   Higher W = stored; the same W and the same bytes (len + CRC) = duplicate (nothing written, the OK repeats the receipt R given
   the first time); lower W = superseded. A text file is sent whole with the store's write counter, which may not have moved
   between two changes of it, so for a text key the same W with other bytes is a newer copy (stored); for an indexed record the
   same W with other bytes cannot come from one game (W names one write) and is refused as a conflict. Caps: one record over
   kMaxRecord, or a profile whose records would pass kMaxProfile, is refused (size / profileFull). No clock anywhere. */
struct Held
{
    bool have; unsigned long long w, r; unsigned int len, crc, people; unsigned long long at;   /* at: the record's own write time (finding 5); 0 = not known */
    Held() : have(false), w(0), r(0), len(0), crc(0), people(0), at(0) {}
};
inline int Judge(const Held& h, bool textKey, unsigned long long w, unsigned int len, unsigned int crc, unsigned long long profileBytes, int* why)
{
    *why = kWhyNone;
    if (len > kMaxRecord) { *why = kWhySize; return kRefused; }
    if (h.have && w == h.w && len == h.len && crc == h.crc) return kDuplicate;
    if (h.have && w < h.w) return kSuperseded;
    if (h.have && w == h.w && !textKey) { *why = kWhyConflict; return kRefused; }
    const unsigned long long after = profileBytes - (h.have && profileBytes >= h.len ? h.len : 0) + len;
    if (after > kMaxProfile) { *why = kWhyProfileFull; return kRefused; }
    return kStored;
}
/* ---- T-1578 group D (owner decision 2091: "a local save should never win over a server it only can act as a backup if the server is
   missing information") - COMPARE-AND-SET ON THE RECEIPT. Established practice (optimistic concurrency: an HTTP If-Match / ETag): every
   PUT names the version it was made from - base, the receipt R this game last had confirmed for the key - and the world server takes it
   only while its copy is still that version. Stale = the folder holds a copy (h.have) whose receipt is above the base: another game's
   write moved the world's copy on since this game last confirmed it, so this copy (an unconfirmed write re-sent after a dropout, or made
   on an older folder) does not go in - answered superseded, why staleBase, with the receipt held. No copy held (a first write), the
   receipt itself, or a base above it (the world server lost that confirmed copy: it is missing information) = judged by W as before.
   One copy of a key is in flight at a time (FlightSent), so a game's own chain of writes always names the receipt of the one before. */
inline bool BaseStale(const Held& h, unsigned long long base) { return h.have && base < h.r; }
/* THE GAME AT A staleBase ANSWER (review BLOCK 1): the copy the world holds (hw, hcrc) is one THIS game sent this session (its sent log)
   = kStaleLostAnswer - its own earlier write was stored but the answer was lost (a dropout): the own.sent row becomes the held copy's
   (W, R, CRC) and the refused copy goes up again on base R. Not one it sent = kStaleForeign - another game moved the world's copy on:
   R is adopted as the base, the refused copy is not sent again, the world's copy is fetched and filed in the records folder (laid at the
   next load) and the player is told; a later edit of the key goes up on base R. Never refused silently for the session. */
enum { kStaleLostAnswer = 1, kStaleForeign = 2 };
inline int StaleBaseRoad(bool sentHere) { return sentHere ? (int)kStaleLostAnswer : (int)kStaleForeign; }
/* the sent log: per key, the (W, CRC) of each copy sent this session - at most kSentLogPerKey, the oldest dropped */
const size_t kSentLogPerKey = 16, kSentLogKeys = 4096;
inline void SentLogNote(std::map<unsigned long long, unsigned int>* log, unsigned long long w, unsigned int crc)
{
    if (log == 0) return;
    (*log)[w] = crc;
    while (log->size() > kSentLogPerKey) log->erase(log->begin());
}
inline bool SentLogHas(const std::map<unsigned long long, unsigned int>& log, unsigned long long w, unsigned int crc)
{
    const std::map<unsigned long long, unsigned int>::const_iterator it = log.find(w);
    return it != log.end() && it->second == crc;
}
/* a GET outside a take (the world's copy after a staleBase answer) carries a token with this bit; a take's tokens never do */
const unsigned int kFetchTokenBit = 0x80000000u;
inline bool IsFetchToken(unsigned int token) { return (token & kFetchTokenBit) != 0; }
inline int JudgeBase(const Held& h, bool textKey, unsigned long long w, unsigned int len, unsigned int crc, unsigned long long profileBytes, unsigned long long base, int* why)
{
    *why = kWhyNone;
    if (len <= kMaxRecord && h.have && w == h.w && len == h.len && crc == h.crc) return kDuplicate;
    if (len <= kMaxRecord && BaseStale(h, base)) { *why = kWhyStaleBase; return kSuperseded; }
    return Judge(h, textKey, w, len, crc, profileBytes, why);
}

/* ---- the world server's per-profile index: "or1\t<key>\t<W>\t<R>\t<len>\t<crc hex8>\t<people>\n", one line per key ---- */
inline bool EncodeServerLine(const std::string& key, const Held& h, std::string* out)
{
    if (!IsTravelKey(key)) return false;
    char b[160];
    if (h.at != 0ULL) std::sprintf(b, "\t%llu\t%llu\t%u\t%08x\t%u\t%llu\n", h.w, h.r, h.len, h.crc, h.people, h.at);   /* T-885 piece 2 review fold (finding 5): the record's own write time */
    else std::sprintf(b, "\t%llu\t%llu\t%u\t%08x\t%u\n", h.w, h.r, h.len, h.crc, h.people);   /* no time known: piece 1's seven fields */
    *out = "or1\t" + key + b;
    return true;
}
inline bool SplitTabs(const std::string& lineIn, std::vector<std::string>* f)
{
    std::string line = lineIn;
    while (!line.empty() && (line[line.size() - 1] == '\n' || line[line.size() - 1] == '\r')) line.erase(line.size() - 1);
    f->clear();
    std::string::size_type at = 0;
    for (;;)
    {
        const std::string::size_type t = line.find('\t', at);
        if (t == std::string::npos) { f->push_back(line.substr(at)); break; }
        f->push_back(line.substr(at, t - at)); at = t + 1;
    }
    return true;
}
inline bool ParseHex8(const std::string& s, unsigned int* v)
{
    if (s.size() != 8) return false;
    unsigned int r = 0;
    for (int i = 0; i < 8; ++i)
    {
        const char c = s[i]; unsigned int d;
        if (c >= '0' && c <= '9') d = (unsigned int)(c - '0'); else if (c >= 'a' && c <= 'f') d = (unsigned int)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned int)(c - 'A' + 10); else return false;
        r = (r << 4) | d;
    }
    *v = r; return true;
}
inline bool ParseU32(const std::string& s, unsigned int* v)
{
    unsigned long long u = 0;
    if (!coopown::ParseULL(s, &u) || u > 0xFFFFFFFFULL) return false;
    *v = (unsigned int)u; return true;
}
inline bool ParseServerLine(const std::string& line, std::string* key, Held* h)
{
    std::vector<std::string> f; SplitTabs(line, &f);
    /* 8 fields: with the write time (finding 5); 7: piece 1's line, read with time 0 (the record then loses the overlay's save-time rule
       to a save). Fold round 2 (2026-11-17), KEPT: a 7-field line is written only by a piece-1 world server, and piece 1 is on main only,
       in no released build and not in the hand build effort/hand1117 (none of f4ac413e6 / 10a93e0bd / 48fd98fba / f454bed98 is its
       ancestor; checked with git merge-base) - so such lines exist only in bench worlds. If piece 1 ever ships alone, the world server
       should give a 7-field line its record file's last-write time instead. */
    if ((f.size() != 7 && f.size() != 8) || f[0] != "or1" || !IsTravelKey(f[1])) return false;
    Held x; x.have = true;
    if (!coopown::ParseULL(f[2], &x.w) || !coopown::ParseULL(f[3], &x.r) || !ParseU32(f[4], &x.len) || !ParseHex8(f[5], &x.crc) || !ParseU32(f[6], &x.people)) return false;
    if (f.size() == 8 && !coopown::ParseULL(f[7], &x.at)) return false;
    *key = f[1]; *h = x; return true;
}
/* the whole index: false = a line that does not parse (the whole file is then UNREADABLE - never written over, every PUT of that
   profile refused "store" until an operator looks; the class "missing and unreadable treated as one answer") */
inline bool ParseServerIndex(const std::string& text, std::map<std::string, Held>* out)
{
    out->clear();
    std::string::size_type from = 0;
    while (from < text.size())
    {
        std::string::size_type nl = text.find('\n', from);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = text.substr(from, nl - from);
        from = nl + 1;
        if (line.empty() || line == "\r") continue;
        std::string k; Held h;
        if (!ParseServerLine(line, &k, &h)) { out->clear(); return false; }
        (*out)[k] = h;
    }
    return true;
}
inline std::string ServerIndexText(const std::map<std::string, Held>& m)
{
    std::string all, line;
    for (std::map<std::string, Held>::const_iterator it = m.begin(); it != m.end(); ++it) if (EncodeServerLine(it->first, it->second, &line)) all += line;
    return all;
}
inline unsigned long long ProfileBytes(const std::map<std::string, Held>& m)
{
    unsigned long long t = 0;
    for (std::map<std::string, Held>::const_iterator it = m.begin(); it != m.end(); ++it) t += it->second.len;
    return t;
}
inline unsigned long long MaxReceipt(const std::map<std::string, Held>& m)
{
    unsigned long long t = 0;
    for (std::map<std::string, Held>::const_iterator it = m.begin(); it != m.end(); ++it) if (it->second.r > t) t = it->second.r;
    return t;
}
/* review fold 1 (2026-11-17): THE INDEX IS BUILT ON THE WRITER THREAD FROM THE LANDED WRITES ONLY. The loop's memory (what the folder
   will hold once every queued write lands) judges a PUT; it never builds an index text, so a write that fails can never be named by a
   later write's index. IndexWithJob = the index text one job writes (the landed map with this job's copy); LandJob = what the landed
   map becomes after it (the copy taken only when the whole write landed) and *now = what the index names for the key afterwards. */
inline std::string IndexWithJob(const std::map<std::string, Held>& landed, const std::string& key, const Held& nw)
{
    std::map<std::string, Held> next = landed; next[key] = nw;
    return ServerIndexText(next);
}
inline void LandJob(std::map<std::string, Held>* landed, const std::string& key, const Held& nw, bool ok, Held* now)
{
    if (ok) (*landed)[key] = nw;
    std::map<std::string, Held>::const_iterator it = landed->find(key);
    *now = it != landed->end() ? it->second : Held();
}
/* review fold 8 (2026-11-17): THE COPY THE INDEX NAMES IS NEVER MOVED AWAY OR OVERWRITTEN until a new index names its successor. A write
   whose record file landed and whose index did not leaves <key>.rec holding a copy NO index names (the named one is in <key>.rec.prev).
   The next write of that key may move the live file to .prev only when the live file IS the named copy (its length and CRC are the
   landed line's); otherwise the live file is replaced in place and .prev - the named copy - is kept. Content-based, so it holds after a
   restart too. p/n = the live file's bytes (it exists and was read). */
inline bool LiveIsIndexed(const Held& named, const char* p, size_t n)
{
    return named.have && n == (size_t)named.len && coopstore::Crc32(n == 0 ? "" : p, n) == named.crc;
}
/* the loop's memory after a failed write: put back to what the folder's index names (landedNow) - unless a later write of the same key
   was queued meanwhile (its receipt is in memory now, and it is judged by its own landing) */
inline void MemoryAfterFail(std::map<std::string, Held>* mem, const std::string& key, unsigned long long failedR, const Held& landedNow)
{
    std::map<std::string, Held>::iterator cur = mem->find(key);
    if (cur == mem->end() || cur->second.r != failedR) return;
    if (landedNow.have) cur->second = landedNow; else mem->erase(cur);
}

/* ---- the game's outbox: own.sent, "os1\t<key>\t<W>\t<R>\t<crc hex8>[\t<fW>\t<fcrc hex8>[\t<oW>\t<ocrc hex8>]]\n" - the W and R the world server last confirmed
   per key, and the confirmed bytes' CRC (what tells a changed text file); T-1578 group D: fw / fcrc - the copy last sent and not yet
   confirmed, written BEFORE it is sent (0 = none), so a staleBase answer or a take after a restart still knows this game's own copy;
   ow / ocrc - the OLDEST copy sent and not yet confirmed when a later one went up over it (its answer lost, the later one re-sent): both
   are known until their OKs come ("os1\t<key>\t<W>\t<R>\t<crc>\t<fW>\t<fcrc>\t<oW>\t<ocrc>", 9 fields) ---- */
struct SentRow { unsigned long long w, r; unsigned int crc; unsigned long long fw; unsigned int fcrc; unsigned long long ow; unsigned int ocrc; SentRow() : w(0), r(0), crc(0), fw(0), fcrc(0), ow(0), ocrc(0) {} };
/* the held copy (W, CRC) is one this row says this game sent and has no answer for - the last or the oldest unconfirmed (its answer lost) */
inline bool SentRowIsMine(const SentRow* s, unsigned long long w, unsigned int crc)
{
    return s != 0 && ((s->fw != 0 && s->fw == w && s->fcrc == crc) || (s->ow != 0 && s->ow == w && s->ocrc == crc));
}
/* a copy goes up: it is the copy in flight; one still unconfirmed in flight before it becomes the oldest unconfirmed, unless one is kept already */
inline void SentRowFlight(SentRow* s, unsigned long long w, unsigned int crc)
{
    if (s == 0) return;
    if (s->fw != 0 && s->fw != w && s->ow == 0) { s->ow = s->fw; s->ocrc = s->fcrc; }
    s->fw = w; s->fcrc = crc;
}
/* the file's three answers (design section 2 "Missing vs unreadable"): no file = nothing confirmed yet (send everything); a file
   that cannot be read, or holds a line that does not parse = send NOTHING this session and say so */
enum { kSentNone = 0, kSentRead = 1, kSentUnreadable = 2 };
inline int SentParse(int probeKind /* coopstore::kFileAbsent / kFileUnreadable / kFileReadable */, const std::string& text, std::map<std::string, SentRow>* out)
{
    out->clear();
    if (probeKind == coopstore::kFileAbsent) return kSentNone;
    if (probeKind != coopstore::kFileReadable) return kSentUnreadable;
    std::string::size_type from = 0;
    while (from < text.size())
    {
        std::string::size_type nl = text.find('\n', from);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = text.substr(from, nl - from);
        from = nl + 1;
        if (line.empty() || line == "\r") continue;
        std::vector<std::string> f; SplitTabs(line, &f);
        SentRow r;
        if ((f.size() != 5 && f.size() != 7 && f.size() != 9) || f[0] != "os1" || !IsTravelKey(f[1]) || !coopown::ParseULL(f[2], &r.w) || !coopown::ParseULL(f[3], &r.r) || !ParseHex8(f[4], &r.crc)
            || (f.size() >= 7 && (!coopown::ParseULL(f[5], &r.fw) || !ParseHex8(f[6], &r.fcrc)))
            || (f.size() == 9 && (!coopown::ParseULL(f[7], &r.ow) || !ParseHex8(f[8], &r.ocrc))))
        { out->clear(); return kSentUnreadable; }
        (*out)[f[1]] = r;
    }
    return kSentRead;
}
inline std::string SentText(const std::map<std::string, SentRow>& m)
{
    std::string all;
    for (std::map<std::string, SentRow>::const_iterator it = m.begin(); it != m.end(); ++it)
    {
        if (!IsTravelKey(it->first)) continue;
        char b[160];
        if (it->second.ow != 0) std::sprintf(b, "\t%llu\t%llu\t%08x\t%llu\t%08x\t%llu\t%08x\n", it->second.w, it->second.r, it->second.crc, it->second.fw, it->second.fcrc, it->second.ow, it->second.ocrc);   /* T-1578 group D: and the oldest unconfirmed */
        else if (it->second.fw != 0) std::sprintf(b, "\t%llu\t%llu\t%08x\t%llu\t%08x\n", it->second.w, it->second.r, it->second.crc, it->second.fw, it->second.fcrc);   /* T-1578 group D: the copy in flight */
        else std::sprintf(b, "\t%llu\t%llu\t%08x\n", it->second.w, it->second.r, it->second.crc);
        all += "os1\t" + it->first + b;
    }
    return all;
}
/* is this record unconfirmed? An indexed record: its committed W is above the confirmed one (or none is confirmed). A text file:
   its bytes' CRC differs from the confirmed copy's (or none is confirmed). */
inline bool Unconfirmed(const std::map<std::string, SentRow>& sent, const std::string& key, bool textKey, unsigned long long localW, unsigned int localCrc)
{
    std::map<std::string, SentRow>::const_iterator it = sent.find(key);
    if (it == sent.end()) return true;
    return textKey ? it->second.crc != localCrc : localW > it->second.w;
}
/* a text file's W: the store's write counter now, never below the W last confirmed for it (the counter is raised at every open to
   the highest number the store holds, so it does not go back; the max keeps a confirmed W from being undercut regardless) */
inline unsigned long long TextW(unsigned long long seqNow, const std::map<std::string, SentRow>& sent, const std::string& key)
{
    std::map<std::string, SentRow>::const_iterator it = sent.find(key);
    return (it != sent.end() && it->second.w > seqNow) ? it->second.w : seqNow;
}
/* what an OK does to the outbox: stored and duplicate confirm (key, W, R, the sent bytes' CRC); superseded and refused confirm
   nothing - the record is not sent again this session (a superseded one: the world holds a newer W; a refused one: counted and
   logged) and is judged again at the next start. Returns true when the row changed (own.sent is then rewritten). */
inline bool ApplyOk(std::map<std::string, SentRow>* sent, const Ok& ok, unsigned int sentCrc)
{
    if (ok.verdict != kStored && ok.verdict != kDuplicate) return false;
    SentRow& r = (*sent)[ok.key];
    const bool flightDone = r.fw != 0 && r.fw <= ok.w;   /* T-1578 group D: the copy in flight (or an older one) is confirmed */
    const bool oldestDone = r.ow != 0 && r.ow <= ok.w;   /* ... and the oldest unconfirmed */
    if (r.w == ok.w && r.r == ok.r && r.crc == sentCrc && !flightDone && !oldestDone) return false;
    r.w = ok.w; r.r = ok.r; r.crc = sentCrc;
    if (flightDone) { r.fw = 0; r.fcrc = 0; }
    if (oldestDone) { r.ow = 0; r.ocrc = 0; }
    return true;
}

/* review folds 2 and 3 (2026-11-17): THE GAME'S COPIES IN FLIGHT. ONE copy per key on the wire at a time (a text file's two quick
   changes can share one W, so an OK told by W alone could confirm the wrong bytes; a newer copy WAITS until the one in flight is
   answered, then is sent if it still differs), and at most kWindow unanswered PUTs on a link (the next goes when an OK arrives; the
   re-send at WELCOME goes through the same window). high = the most ever unanswered at once (the REPORT line's window high-water). */
const size_t kWindow = 8;
struct Flight
{
    std::map<std::string, std::pair<unsigned long long, unsigned int> > inflight;   /* key -> (W, CRC) sent, its OK not yet here */
    std::set<std::string> waiting;                                                  /* keys with a newer copy held behind the one in flight */
    size_t high;
    Flight() : high(0) {}
};
enum { kMaySend = 0, kKeyBusy = 1, kWindowFull = 2 };
inline int MaySend(const Flight& f, const std::string& key)
{
    if (f.inflight.count(key) != 0) return kKeyBusy;
    if (f.inflight.size() >= kWindow) return kWindowFull;
    return kMaySend;
}
inline void FlightSent(Flight* f, const std::string& key, unsigned long long w, unsigned int crc)
{
    f->inflight[key] = std::make_pair(w, crc);
    if (f->inflight.size() > f->high) f->high = f->inflight.size();
}
/* an OK: true = the copy in flight for this key (its CRC in *crc), taken off the wire; *wake = a newer copy of the key waited behind it */
inline bool FlightAnswer(Flight* f, const std::string& key, unsigned long long w, unsigned int* crc, bool* wake)
{
    *crc = 0; *wake = false;
    std::map<std::string, std::pair<unsigned long long, unsigned int> >::iterator it = f->inflight.find(key);
    if (it == f->inflight.end() || it->second.first != w) return false;
    *crc = it->second.second;
    f->inflight.erase(it);
    *wake = f->waiting.erase(key) != 0;
    return true;
}
/* a new link (WELCOME): nothing sent on the old one is waiting any more; every unconfirmed key is judged again by the re-send */
inline void FlightNewLink(Flight* f) { f->inflight.clear(); f->waiting.clear(); }

/* ======================= T-885 PIECE 2 "Take" (design sections 3, 6, 8) ======================= */
/* INDEX's status: ok (the rows are what the folder's own.index names - the landed writes only), unreadable (the folder's index could
   not be read at the world server's start: nothing is offered and the game keeps its own copies), profile (the connection has no
   profile the world server can name a folder by) */
enum { kIdxOk = 0, kIdxUnreadable = 1, kIdxProfile = 2, kIdxNoAnswer = 3 /* the game's own: no INDEX came before the take was released - never on the wire */ };
inline const char* IdxStatusName(int s) { return s == kIdxOk ? "ok" : s == kIdxUnreadable ? "unreadable" : s == kIdxProfile ? "profile" : s == kIdxNoAnswer ? "noAnswer" : "?"; }
/* END's status: ok, malformed (the GET could not be read), refused (no profile to name a folder by, or its index unreadable) */
enum { kEndOk = 0, kEndMalformed = 1, kEndRefused = 2 };
inline const char* EndStatusName(int s) { return s == kEndOk ? "ok" : s == kEndMalformed ? "malformed" : s == kEndRefused ? "refused" : "?"; }
const size_t kIndexMaxRows = 8192;             /* far above a real profile (a few dozen keys); a larger count is malformed */
const size_t kGetMaxKeys = 512;                /* one GET's keys */
const unsigned int kGetBatchBytes = 262144u;   /* one GET asks for at most this many bytes of records (always at least one key) */

struct IndexAsk { unsigned int token; std::string store; IndexAsk() : token(0) {} };
/* holders: the person holder rows as the asking player's game sees them (personholder.h), with the table's highest number - every INDEX
   ends with them, so the load that waits for it judges its records by rows read after the records it names had landed */
struct IndexMsg { unsigned int token, status; std::map<std::string, Held> rows; swholder::Views holders; swholder::Num holderTop; IndexMsg() : token(0), status(kIdxOk), holderTop(0) {} };
struct GetMsg { unsigned int token; std::vector<std::string> keys; GetMsg() : token(0) {} };
struct RecMsg { unsigned int token; std::string key; bool found; Held h; std::vector<char> bytes; RecMsg() : token(0), found(false) {} };
struct EndMsg { unsigned int token, asked, found, status; EndMsg() : token(0), asked(0), found(0), status(kEndOk) {} };

inline unsigned int KindOf(const char* p, size_t n) { return (p != 0 && n > 0) ? (unsigned int)(unsigned char)p[0] : 0u; }

inline bool EncodeIndexAsk(const IndexAsk& m, std::vector<char>* b)
{
    b->clear(); PutU8(b, kIndexAsk); PutU32(b, m.token);
    return PutStr(b, m.store);
}
inline bool DecodeIndexAsk(const char* p, size_t n, IndexAsk* m)
{
    Cur c; CurInit(&c, p, n);
    if (GetU8(&c) != kIndexAsk || c.bad) return false;
    m->token = GetU32(&c); GetStr(&c, &m->store);
    return !c.bad && c.at == c.n;
}
inline bool EncodeIndex(const IndexMsg& m, std::vector<char>* b)
{
    b->clear(); PutU8(b, kIndex); PutU32(b, m.token); PutU8(b, m.status);
    if (m.rows.size() > kIndexMaxRows) return false;
    PutU32(b, (unsigned int)m.rows.size());
    for (std::map<std::string, Held>::const_iterator it = m.rows.begin(); it != m.rows.end(); ++it)
    {
        if (!PutStr(b, it->first)) return false;
        PutU64(b, it->second.w); PutU64(b, it->second.r); PutU32(b, it->second.len); PutU32(b, it->second.crc); PutU32(b, it->second.people); PutU64(b, it->second.at);
    }
    swholder::PutViews(b, m.holders, m.holderTop);
    return true;
}
/* false = malformed: a wrong kind, a row count over kIndexMaxRows, a key that does not travel, the same key twice, a byte short or
   more, rows with a status other than ok */
inline bool DecodeIndex(const char* p, size_t n, IndexMsg* m)
{
    Cur c; CurInit(&c, p, n);
    if (GetU8(&c) != kIndex || c.bad) return false;
    m->token = GetU32(&c); m->status = GetU8(&c);
    const unsigned int rows = GetU32(&c);
    if (c.bad || rows > kIndexMaxRows || m->status > (unsigned int)kIdxProfile) return false;
    m->rows.clear();
    for (unsigned int i = 0; i < rows; ++i)
    {
        std::string k; Held h; h.have = true;
        GetStr(&c, &k); h.w = GetU64(&c); h.r = GetU64(&c); h.len = GetU32(&c); h.crc = GetU32(&c); h.people = GetU32(&c); h.at = GetU64(&c);
        if (c.bad || !IsTravelKey(k) || m->rows.count(k) != 0) return false;
        m->rows[k] = h;
    }
    if (c.at > c.n) return false;
    swholder::Cur h(p + c.at, n - c.at);
    if (!swholder::GetViews(&h, &m->holders, &m->holderTop) || h.at != h.n) return false;
    return m->status == (unsigned int)kIdxOk || m->rows.empty();
}
inline bool EncodeGet(const GetMsg& m, std::vector<char>* b)
{
    b->clear(); PutU8(b, kGet); PutU32(b, m.token);
    if (m.keys.empty() || m.keys.size() > kGetMaxKeys) return false;
    PutU32(b, (unsigned int)m.keys.size());
    for (size_t i = 0; i < m.keys.size(); ++i) if (!PutStr(b, m.keys[i])) return false;
    return true;
}
inline bool DecodeGet(const char* p, size_t n, GetMsg* m)
{
    Cur c; CurInit(&c, p, n);
    if (GetU8(&c) != kGet || c.bad) return false;
    m->token = GetU32(&c);
    const unsigned int k = GetU32(&c);
    if (c.bad || k == 0 || k > kGetMaxKeys) return false;
    m->keys.clear();
    for (unsigned int i = 0; i < k; ++i) { std::string s; GetStr(&c, &s); if (c.bad || !IsTravelKey(s)) return false; m->keys.push_back(s); }
    return c.at == c.n;
}
inline bool EncodeRec(const RecMsg& m, std::vector<char>* b)
{
    b->clear(); PutU8(b, kRec); PutU32(b, m.token);
    if (!PutStr(b, m.key)) return false;
    if (!m.found && !m.bytes.empty()) return false;
    PutU8(b, m.found ? 1u : 0u); PutU64(b, m.h.w); PutU64(b, m.h.r); PutU32(b, m.h.crc); PutU32(b, m.h.people); PutU64(b, m.h.at);
    PutU32(b, (unsigned int)m.bytes.size());
    b->insert(b->end(), m.bytes.begin(), m.bytes.end());
    return true;
}
inline bool DecodeRec(const char* p, size_t n, RecMsg* m)
{
    Cur c; CurInit(&c, p, n);
    if (GetU8(&c) != kRec || c.bad) return false;
    m->token = GetU32(&c); GetStr(&c, &m->key);
    const unsigned int f = GetU8(&c);
    m->h = Held(); m->h.w = GetU64(&c); m->h.r = GetU64(&c); m->h.crc = GetU32(&c); m->h.people = GetU32(&c); m->h.at = GetU64(&c);
    const unsigned int len = GetU32(&c);
    if (c.bad || f > 1 || !IsTravelKey(m->key) || len > kMaxRecord || c.n - c.at != (size_t)len || (f == 0 && len != 0)) return false;
    m->found = f == 1; m->h.have = m->found; m->h.len = len;
    m->bytes.assign(p + c.at, p + c.n);
    return true;
}
inline bool EncodeEnd(const EndMsg& m, std::vector<char>* b) { b->clear(); PutU8(b, kEnd); PutU32(b, m.token); PutU32(b, m.asked); PutU32(b, m.found); PutU8(b, m.status); return true; }
inline bool DecodeEnd(const char* p, size_t n, EndMsg* m)
{
    Cur c; CurInit(&c, p, n);
    if (GetU8(&c) != kEnd || c.bad) return false;
    m->token = GetU32(&c); m->asked = GetU32(&c); m->found = GetU32(&c); m->status = GetU8(&c);
    return !c.bad && c.at == c.n && m->found <= m->asked && m->status <= (unsigned int)kEndRefused;
}

/* ---- the world server: which file holds the copy the index names (review fold 8's rule, read side). A write whose record file
   landed and whose index did not leaves <key>.rec holding a copy no index names, and the named copy in <key>.rec.prev; so the live
   file is served only when it IS the named copy (length and CRC), else .prev when it is, else nothing (answered not found, counted;
   the game keeps its own copy). 0 = live, 1 = prev, -1 = neither. ---- */
inline int NamedCopyOf(const Held& named, bool liveRead, const std::vector<char>& live, bool prevRead, const std::vector<char>& prev)
{
    if (!named.have) return -1;
    if (liveRead && LiveIsIndexed(named, live.empty() ? "" : &live[0], live.size())) return 0;
    if (prevRead && LiveIsIndexed(named, prev.empty() ? "" : &prev[0], prev.size())) return 1;
    return -1;
}

/* ---- THE GAME'S DECISION PER KEY AT THE JOIN (design section 3, step 3; owner 1745 a / 1753) ----
   local: the game's committed copy of the key (have, W, CRC); srv: the world's INDEX row; sentRow: the folder's own.sent row for the
   key BEFORE the INDEX corrects it (0 = none).
   - the world holds nothing for the key: kTakeLocalOnly (an unconfirmed record - the outbox sends it).
   - no local copy: kTakeGet.
   - an indexed record: local W above the world's = kTakeLocalNewer (an unconfirmed write: kept and sent) while the world's copy has not
     moved on since the folder's own.sent row (ServerMovedOn, decision 2091), else kTakeGet; the same
     W and bytes = kTakeSame; anything else (a lower W - an older folder put back -, or the same W with other bytes, which one game
     cannot make) = kTakeGet: the world's copy is the truth (1753).
   - a text file (sent whole; its W is the store's counter when it was sent, so W does not order two copies): the same bytes =
     kTakeSame; other bytes are a local change only when the folder's own.sent says the world's copy is the one this folder last had
     confirmed (sentRow's CRC is the world's) - then kTakeLocalNewer; otherwise this folder never had the world's copy confirmed (an
     older folder, or one that lost its own.sent) and the world's copy wins: kTakeGet. */
/* T-885 piece 2 review fold (finding 1): an INDEXED record is judged by the store's own committed index entry (W, CRC) - its file is not the deciding fact.
   file says only whether the file is that copy now (1 yes, 0 absent or not the indexed copy - a crash mid-write, -1 could not be read just
   now - an antivirus lock): the same W and CRC with file 0 = kTakeGet (the world holds that very write: the file is restored, nothing
   rolls back); with file -1 the index decides alone. A TEXT file IS its local state: one that cannot be read now = kTakeKeepUnread
   (its local state is not settled: the take refuses the load - TakeRefuses - and the next load judges it again).
   Fold round 2 (re-check fix 1 minor): 'file' is the INDEXED copy, read from <key>.rec or, as the overlay's loader does, from
   <key>.rec.prev (ownupload.cpp LocalOf). A local W above the world's: file 1 or -1 = kTakeLocalNewer (the outbox sends it - a locked
   file is tried again every second until it reads); file 0 = the indexed copy is in neither file, so it exists nowhere on this PC and
   cannot be sent or loaded: kTakeGet - the world's copy is the newest that still exists, and the overlay's save-time rule (the record's
   own write time) still lets a newer Kenshi save win over it. */
/* T-1578 group D (decision 2091): a local W above the world's is an unconfirmed write, kept and sent (kTakeLocalNewer) only while the
   world's copy has not moved on since this folder last had it confirmed - ServerMovedOn: no own.sent row for the key (this folder never
   had the world's copy confirmed) or the world's receipt above the row's - unless the world's copy is one of the row's own unconfirmed
   copies (fw / fcrc: this folder's last send; ow / ocrc: the oldest it sent with no answer; their answers lost before the game quit). Moved on = kTakeGet: the world's copy is taken and the local
   change is not sent (the server wins; a local copy is only a backup for what the server is missing). */
inline bool ServerMovedOn(const SentRow* sentRow, const Held& srv) { return sentRow == 0 || (srv.r > sentRow->r && !SentRowIsMine(sentRow, srv.w, srv.crc)); }   /* the world's copy is this folder's own unconfirmed send (its answer lost before a quit): not moved on */
enum { kTakeSame = 0, kTakeGet = 1, kTakeLocalNewer = 2, kTakeLocalOnly = 3, kTakeKeepUnread = 4 };
struct LocalVer { bool have; unsigned long long w; unsigned int crc; int file; LocalVer() : have(false), w(0), crc(0), file(1) {} };
inline int TakeDecide(const LocalVer& local, const Held& srv, bool textKey, const SentRow* sentRow)
{
    if (!srv.have) return kTakeLocalOnly;
    if (!local.have) return kTakeGet;
    if (textKey)
    {
        if (local.file < 0) return kTakeKeepUnread;
        if (local.crc == srv.crc) return kTakeSame;
        return (sentRow != 0 && sentRow->crc == srv.crc) ? kTakeLocalNewer : kTakeGet;
    }
    if (local.w > srv.w) return (local.file == 0 || ServerMovedOn(sentRow, srv)) ? kTakeGet : kTakeLocalNewer;
    if (local.w == srv.w && local.crc == srv.crc) return local.file == 0 ? kTakeGet : kTakeSame;
    return kTakeGet;
}
inline const char* TakeName(int t) { return t == kTakeSame ? "same" : t == kTakeGet ? "get" : t == kTakeLocalNewer ? "localNewer" : t == kTakeLocalOnly ? "localOnly" : t == kTakeKeepUnread ? "keepUnread" : "?"; }
/* ---- T-1578 (owner 2091 / 2078: the server always wins; a local copy is a backup that fills only what the server is MISSING) - AT A
   FETCHED KEY'S REC, BEFORE THE WORLD'S COPY IS FILED OVER THE LOCAL ONE (ownupload.cpp TakeOwnCopyKept) ----
   A 0.4.6 folder cannot show its own unconfirmed send: its own.sent rows have no copy in flight (fw / ow), and own.sent may be missing or
   unreadable, so TakeDecide sees the world's copy as moved on (ServerMovedOn) and fetches it over a newer local copy.
   (B) the newer local copy is KEPT when the world's copy is, byte for byte, what this folder keeps of its previous copy - <key>.rec.prev,
   the indexed copy the records writer rotated aside when the newer one was committed: the world's copy is then this folder's own earlier
   write (stored, its answer lost or never recorded), and the newer local copy is this player's own later progress the world never got.
   It is sent on the world's receipt once the take's own.sent is made from the index.
   (C) any other newer local copy (an indexed key's W above the world's), or a text file with other bytes (its order is not known), is
   copied whole into the holding folder before the world's copy replaces it; a key the world's copy merely restores is filed as before. */
enum { kRecLay = 0, kRecKeepLocal = 1, kRecSetAside = 2 };
/* an indexed key's local copy above the world's, and present in a file (file 0: the indexed copy is in neither file - nothing to keep) */
inline bool LocalNewerThan(const LocalVer& local, const Held& srv) { return local.have && srv.have && local.file != 0 && local.w > srv.w; }
/* (B): the world's copy (its bytes, as fetched) is this folder's kept previous copy, byte for byte, under a newer local copy */
/* worldFiled (review fold, finding 1): WorldFiledState of the world's copy - only 0 (not a copy this folder filed from the world) keeps */
inline bool ServerCopyIsOwnPrev(const LocalVer& local, const Held& srv, const std::vector<char>& srvBytes, bool prevRead, const std::vector<char>& prev, int worldFiled)
{
    return worldFiled == 0 && LocalNewerThan(local, srv) && prevRead && !prev.empty() && prev == srvBytes;
}
inline int TakeRecRoad(bool textKey, const LocalVer& local, const Held& srv, bool ownPrev)
{
    if (!local.have) return kRecLay;
    if (textKey) return (local.file > 0 && local.crc != srv.crc) ? kRecSetAside : kRecLay;
    if (!LocalNewerThan(local, srv)) return kRecLay;
    return ownPrev ? kRecKeepLocal : kRecSetAside;
}
/* the holding folder for own records set aside (named like the area files' recover\ set-asides): <records folder>\recover\own\, one file
   per copy, "<key>.<unix seconds>.rec" (a text file: ".text"); the k-th name of the same key and second is "<key>.<unix>-<k>.<ext>". A
   name already there is never written over: the writer creates each file only when it is absent (CREATE_NEW) and tries the next k. */
const unsigned int kRecoverOwnTries = 100;
inline std::string RecoverOwnName(const std::string& key, bool textKey, long long unixNow, unsigned int k)
{
    char b[48];
    if (k == 0) std::sprintf(b, ".%lld", unixNow); else std::sprintf(b, ".%lld-%u", unixNow, k);
    return key + b + (textKey ? ".text" : ".rec");
}
/* ---- T-1578 review fold (finding 1): THE COPIES THIS FOLDER GOT FROM THE WORLD - own.fromworld, "wf1\t<key>\t<W>\t<crc hex8>\n" per
   copy: every indexed copy the take or a fetch filed into the records folder from the world server, by its W and CRC (at most
   kWorldFiledPerKey per key, the oldest dropped). (B) holds only for a .rec.prev that is this folder's OWN earlier write: a world copy
   this folder filed (another game's write - a fetch after a refused upload, then a local write on top rotated it into .rec.prev) is not
   this folder's, and keeping the newer local copy over it would undo that other game's write. The file's three answers as own.sent's:
   none (no file: nothing filed from the world recorded - a 0.4.6 folder), read, unreadable (B is refused for every key). ---- */
const char* const kWorldFiledFile = "own.fromworld";
const size_t kWorldFiledPerKey = 8;
typedef std::map<std::string, std::vector<std::pair<unsigned long long, unsigned int> > > WorldFiled;
inline void WorldFiledNote(WorldFiled* m, const std::string& key, unsigned long long w, unsigned int crc)
{
    if (m == 0 || !IsTravelKey(key)) return;
    std::vector<std::pair<unsigned long long, unsigned int> >& v = (*m)[key];
    for (size_t i = 0; i < v.size(); ++i) if (v[i].first == w && v[i].second == crc) return;
    v.push_back(std::make_pair(w, crc));
    while (v.size() > kWorldFiledPerKey) v.erase(v.begin());
}
inline bool WorldFiledHas(const WorldFiled& m, const std::string& key, unsigned long long w, unsigned int crc)
{
    WorldFiled::const_iterator it = m.find(key);
    if (it == m.end()) return false;
    for (size_t i = 0; i < it->second.size(); ++i) if (it->second[i].first == w && it->second[i].second == crc) return true;
    return false;
}
inline std::string WorldFiledText(const WorldFiled& m)
{
    std::string all;
    for (WorldFiled::const_iterator it = m.begin(); it != m.end(); ++it)
        for (size_t i = 0; i < it->second.size(); ++i)
        {
            char b[64]; std::sprintf(b, "\t%llu\t%08x\n", it->second[i].first, it->second[i].second);
            all += "wf1\t" + it->first + b;
        }
    return all;
}
inline int WorldFiledParse(int probeKind /* coopstore::kFileAbsent / kFileUnreadable / kFileReadable */, const std::string& text, WorldFiled* out)
{
    out->clear();
    if (probeKind == coopstore::kFileAbsent) return kSentNone;
    if (probeKind != coopstore::kFileReadable) return kSentUnreadable;
    std::string::size_type from = 0;
    while (from < text.size())
    {
        std::string::size_type nl = text.find('\n', from);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = text.substr(from, nl - from);
        from = nl + 1;
        if (line.empty() || line == "\r") continue;
        std::vector<std::string> f; SplitTabs(line, &f);
        unsigned long long w = 0; unsigned int crc = 0;
        if (f.size() != 4 || f[0] != "wf1" || !IsTravelKey(f[1]) || !coopown::ParseULL(f[2], &w) || !ParseHex8(f[3], &crc)) { out->clear(); return kSentUnreadable; }
        WorldFiledNote(out, f[1], w, crc);
    }
    return kSentRead;
}
/* re-check fold (finding 3): when own.fromworld is rewritten, only the keys the records folder still holds (live) keep their notes. Pure. */
inline void WorldFiledKeepOnly(WorldFiled* m, const std::set<std::string>& live)
{
    for (WorldFiled::iterator it = m->begin(); it != m->end(); ) { if (live.count(it->first) == 0) m->erase(it++); else ++it; }
}
/* second re-check fold: an own.fromworld that stays unreadable is renamed aside as own.fromworld.bad-<unix>[-k] (never over an earlier one)
   and a fresh one is begun, so the world's copies are filed again; while any such file is in the folder (badAside) B is refused for every
   key - this folder no longer knows which of its copies came from the world, so B errs toward the server. Pure. */
inline std::string WorldFiledBadName(long long unixNow, unsigned int k)
{
    char b[48];
    if (k == 0) std::sprintf(b, ".bad-%lld", unixNow); else std::sprintf(b, ".bad-%lld-%u", unixNow, k);
    return std::string(kWorldFiledFile) + b;
}
/* (B)'s guard: 0 = the world's copy (W, CRC) is not one this folder filed from the world; 1 = it is; -1 = not known (own.fromworld unreadable) */
inline int WorldFiledState(int fileState, const WorldFiled& m, const std::string& key, unsigned long long w, unsigned int crc)
{
    if (fileState == kSentUnreadable || fileState < 0) return -1;
    return WorldFiledHas(m, key, w, crc) ? 1 : 0;
}
inline int WorldFiledGuard(bool badAside, int fileState, const WorldFiled& m, const std::string& key, unsigned long long w, unsigned int crc)
{
    return badAside ? -1 : WorldFiledState(fileState, m, key, w, crc);
}
/* ---- the holding folder's housekeeping (review fold, finding 3): at most kRecoverOwnKeep set-asides per key - the newest by (unix, k);
   only names RecoverOwnName makes for THAT key count (RecoverOwnParse), so another key's set-asides and any other file are never touched ---- */
const size_t kRecoverOwnKeep = 5;
inline bool RecoverOwnParse(const std::string& name, const std::string& key, long long* unixAt, unsigned int* k)
{
    const std::string head = key + ".";
    if (name.size() <= head.size() || name.compare(0, head.size(), head) != 0) return false;
    std::string rest = name.substr(head.size());
    if (rest.size() > 4 && rest.compare(rest.size() - 4, 4, ".rec") == 0) rest.erase(rest.size() - 4);
    else if (rest.size() > 5 && rest.compare(rest.size() - 5, 5, ".text") == 0) rest.erase(rest.size() - 5);
    else return false;
    const std::string::size_type dash = rest.find('-');
    const std::string t = rest.substr(0, dash), kk = dash == std::string::npos ? std::string() : rest.substr(dash + 1);
    unsigned long long tv = 0, kv = 0;
    if (!coopown::ParseULL(t, &tv) || (dash != std::string::npos && (!coopown::ParseULL(kk, &kv) || kv == 0 || kv >= 0xFFFFFFFFULL))) return false;
    *unixAt = (long long)tv; *k = (unsigned int)kv;
    return true;
}
/* the names of key's set-asides beyond the newest `keep` (to be removed), oldest first. Pure. */
inline std::vector<std::string> RecoverOwnPrune(const std::vector<std::string>& names, const std::string& key, size_t keep)
{
    std::vector<std::pair<std::pair<long long, unsigned int>, std::string> > mine;
    for (size_t i = 0; i < names.size(); ++i)
    {
        long long t = 0; unsigned int k = 0;
        if (RecoverOwnParse(names[i], key, &t, &k)) mine.push_back(std::make_pair(std::make_pair(t, k), names[i]));
    }
    std::sort(mine.begin(), mine.end());
    std::vector<std::string> out;
    for (size_t i = 0; i + keep < mine.size(); ++i) out.push_back(mine[i].second);
    return out;
}
/* a folder path in the extended-length form ("\\?\C:\..." / "\\?\UNC\server\share\...") so a set-aside never fails on the 260-character
   limit; already extended or not absolute = unchanged. The W calls (u8file.h) take it as it is. Pure. */
inline std::string LongPathOf(const std::string& in)
{
    std::string p(in);
    for (size_t i = 0; i < p.size(); ++i) if (p[i] == '/') p[i] = '\\';
    if (p.compare(0, 4, "\\\\?\\") == 0) return p;
    if (p.size() >= 3 && ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':' && p[2] == '\\') return "\\\\?\\" + p;
    if (p.size() > 2 && p[0] == '\\' && p[1] == '\\') return "\\\\?\\UNC\\" + p.substr(2);
    return in;
}
/* the whole plan: every key either side holds, judged once. get = the keys to fetch (in key order), newer = local newer, only = local
   only (the world holds none), same = equal. */
struct TakePlan { std::vector<std::string> get, newer, only, unread; size_t same; TakePlan() : same(0) {} };
inline void PlanTake(const std::map<std::string, LocalVer>& local, const std::map<std::string, Held>& srv, const std::map<std::string, SentRow>& sentBefore, TakePlan* out)
{
    *out = TakePlan();
    std::set<std::string> keys;
    for (std::map<std::string, LocalVer>::const_iterator it = local.begin(); it != local.end(); ++it) if (it->second.have) keys.insert(it->first);
    for (std::map<std::string, Held>::const_iterator it = srv.begin(); it != srv.end(); ++it) keys.insert(it->first);
    for (std::set<std::string>::const_iterator k = keys.begin(); k != keys.end(); ++k)
    {
        std::map<std::string, LocalVer>::const_iterator l = local.find(*k);
        std::map<std::string, Held>::const_iterator s = srv.find(*k);
        std::map<std::string, SentRow>::const_iterator r = sentBefore.find(*k);
        const int t = TakeDecide(l != local.end() ? l->second : LocalVer(), s != srv.end() ? s->second : Held(), IsTextKey(*k), r != sentBefore.end() ? &r->second : 0);
        if (t == kTakeGet) out->get.push_back(*k); else if (t == kTakeLocalNewer) out->newer.push_back(*k); else if (t == kTakeLocalOnly) out->only.push_back(*k); else if (t == kTakeKeepUnread) out->unread.push_back(*k); else ++out->same;
    }
}
/* the next GET: from want[from], keys until their bytes (the INDEX's lengths) would pass kGetBatchBytes, or kGetMaxKeys - always at
   least one. Returns the index after the batch. */
inline size_t NextBatch(const std::vector<std::string>& want, size_t from, const std::map<std::string, Held>& srv, std::vector<std::string>* batch)
{
    batch->clear();
    unsigned long long bytes = 0;
    size_t i = from;
    for (; i < want.size() && batch->size() < kGetMaxKeys; ++i)
    {
        std::map<std::string, Held>::const_iterator s = srv.find(want[i]);
        const unsigned long long len = s != srv.end() ? s->second.len : 0ULL;
        if (!batch->empty() && bytes + len > kGetBatchBytes) break;
        batch->push_back(want[i]); bytes += len;
    }
    return i;
}
/* a REC is taken only when it is the copy the INDEX named (W, length, CRC), its bytes carry that CRC, and the game's own reader for
   its kind reads it to its end (the class "a stored copy trusted from its checksum alone"). kRecTake = take, else why not. */
enum { kRecTake = 0, kRecNotFound = 1, kRecNotNamed = 2, kRecCrc = 3, kRecUnreadable = 4 };
inline const char* RecWhyName(int w) { return w == kRecTake ? "take" : w == kRecNotFound ? "notFound" : w == kRecNotNamed ? "notTheIndexedCopy" : w == kRecCrc ? "crc" : w == kRecUnreadable ? "unreadable" : "?"; }
inline int RecAccept(const Held& named, const RecMsg& r)
{
    if (!r.found) return kRecNotFound;
    if (!named.have || r.h.w != named.w || r.h.crc != named.crc || r.bytes.size() != (size_t)named.len) return kRecNotNamed;
    if (coopstore::Crc32(r.bytes.empty() ? "" : &r.bytes[0], r.bytes.size()) != named.crc) return kRecCrc;
    if (!ContentReadable(r.key, r.bytes.empty() ? "" : &r.bytes[0], r.bytes.size())) return kRecUnreadable;
    return kRecTake;
}
/* OWN.SENT CORRECTED BY THE INDEX (design section 8, "a cache fed only by received messages"): after the take, own.sent says exactly
   what the world holds - per key its W, R and CRC. A key fetched or equal is then confirmed; a local-newer key is unconfirmed against
   the world's row (sent); a key the world does not hold has no row (sent); a row for a key the world no longer holds is dropped.
   Returns how many rows changed (added, changed or dropped). */
/* T-1578 re-check fold (finding 1): the keys a take did NOT replace (a failed set-aside, an unsaved own.fromworld note - ownupload.cpp
   g_tk.asideHeld) keep the own.sent row they had BEFORE the take (or none): the world's copy then still looks moved on at the next session
   and is fetched again, never sent over (SentFromIndex alone would name the world's copy confirmed, so the local copy that lost to it
   would go up as local-newer and pass the compare-and-set). Pure. */
inline void SentKeepRows(const std::map<std::string, SentRow>& before, const std::set<std::string>& keep, std::map<std::string, SentRow>* next)
{
    for (std::set<std::string>::const_iterator k = keep.begin(); k != keep.end(); ++k)
    {
        std::map<std::string, SentRow>::const_iterator o = before.find(*k);
        if (o != before.end()) (*next)[*k] = o->second; else next->erase(*k);
    }
}
inline size_t SentFromIndex(const std::map<std::string, Held>& srv, std::map<std::string, SentRow>* sent)
{
    std::map<std::string, SentRow> next;
    for (std::map<std::string, Held>::const_iterator it = srv.begin(); it != srv.end(); ++it)
    {
        SentRow r; r.w = it->second.w; r.r = it->second.r; r.crc = it->second.crc;
        next[it->first] = r;
    }
    size_t changed = 0;
    for (std::map<std::string, SentRow>::const_iterator it = next.begin(); it != next.end(); ++it)
    {
        std::map<std::string, SentRow>::const_iterator o = sent->find(it->first);
        if (o == sent->end() || o->second.w != it->second.w || o->second.r != it->second.r || o->second.crc != it->second.crc) ++changed;
    }
    for (std::map<std::string, SentRow>::const_iterator it = sent->begin(); it != sent->end(); ++it) if (next.count(it->first) == 0) ++changed;
    sent->swap(next);
    return changed;
}
/* the write counter after the take: at least the world's highest W (design section 3, step 5), never lowered */
inline unsigned long long MaxW(const std::map<std::string, Held>& m)
{
    unsigned long long t = 0;
    for (std::map<std::string, Held>::const_iterator it = m.begin(); it != m.end(); ++it) if (it->second.w > t) t = it->second.w;
    return t;
}
inline unsigned long long CounterAfterTake(unsigned long long seqNow, const std::map<std::string, Held>& srv) { const unsigned long long m = MaxW(srv); return m > seqNow ? m : seqNow; }
/* ======================= T-885 piece 2 REVIEW FOLD (2026-11-17) ======================= */
/* FOLD ROUND 2 (2026-11-17, manager's decision): FAIL CLOSED. When the take ends with an INDEX of status ok and any key it should have
   taken is not taken - a key the world holds newer (or the PC lacks) not fetched in kTakeFetchRounds rounds, not committed, or left when
   the progress timeout gave up, or a text key whose file could not be read (its local state not settled) - the LOAD IS REFUSED with the
   existing older-records words, own.sent is left as it was, and nothing goes up for that store until a later take of it ends clean (the
   player's next load takes again). Loading old copies instead would let the first re-save, numbered above the world's highest W, overwrite
   the world's newer copy (re-check finding). An INDEX answered not ok (unreadable, profile) = nothing known to be newer: the load goes with
   this PC's copies and the older-records check as before; NO answer never loads them (T-1578 group D, TakeNoIndexStep). This replaces the first fold's bars (TakeBar / SentKeepRows) and its guard switch
   (TakeReplacesGuard / restoreguard::TakeCoversGuard), which did no extra work once a take that is not complete refuses. */
inline bool TakeRefuses(int status, size_t notTaken) { return status == kIdxOk && notTaken > 0; }
/* T-1575 F2440 review fold: a take that ended without the world server's index (no answer, its index unreadable, the store did not open)
   did not finish - the records here may be older or missing (store.cpp OwnUkIndexLoad: the own uid list counts as unread) */
inline bool TakeUnfinished(int status) { return status != kIdxOk; }
/* T-1578 group D (decision 2091, design B): a take that ends with NO INDEX (no answer after its restarts) never loads this PC's own copies.
   Link still up = kNoIndexRefuse: the load is REFUSED (the player's next load takes again). Link down = kNoIndexWaitLink: the take is
   put back to its start and the load gate's own link rule decides (store.cpp PreloadHoldsTitleLoad, cooppre::PreBeginDecide): held while
   a dial of the world server is pending (a new take on the new link), refused when none is, and the offline road (this PC's copies) only
   when no world server can answer this game at all. */
enum { kNoIndexRefuse = 1, kNoIndexWaitLink = 2 };
inline int TakeNoIndexStep(int linkUpNow) { return linkUpNow != 0 ? (int)kNoIndexRefuse : (int)kNoIndexWaitLink; }
/* a key not taken is asked again before the load is released: kTakeFetchRounds rounds in all (roundsDone = rounds finished) */
const unsigned int kTakeFetchRounds = 3;
inline bool TakeFetchAgain(size_t failed, unsigned int roundsDone) { return failed > 0 && roundsDone < kTakeFetchRounds; }
/* FINDING 4 - THE PROGRESS TIMEOUT. While an answer is awaited (INDEX, or a GET's RECs / END), no answer for kTakeStallMs begins the take
   again with a new exchange number (answers to the old one are dropped as stale), at most kTakeRestarts times; then the take ends with no INDEX
   (TakeNoIndexStep: refused on a live link, back to the load gate's link rule on a lost one). 60 s: every answer counts as progress, and the largest single answer is
   one REC (at most 1 MB) or an INDEX (a few KB for a real profile) - seconds on any link; the rest is the world server's writer queue ahead
   of the read. Three tries of 60 s = 180 s at worst, the records-before-load exchange's own backstop (cooppre::kPreStallMs). The same
   bound covers the records writer committing the fetched records (past it, the ones not committed count as not taken). */
const unsigned int kTakeStallMs = 60000;
const unsigned int kTakeRestarts = 2;
enum { kTakeRestart = 1, kTakeRelease = 2 };
inline bool TakeStalled(unsigned int sinceProgressMs) { return sinceProgressMs >= kTakeStallMs; }
/* Fold round 2 (re-check): the world server answers a take only after every write queued before it, so a busy but working server can be
   quiet on the take for longer than kTakeStallMs; ANY message received on the link (heardAt, PumpLink) counts as progress, not only the
   take's answers. The quiet time = the shorter of the two (tick counts, wrap-safe); a message heard before the take began counts nothing
   (answerAt starts at the take's begin). The restart cap is unchanged. */
inline unsigned int TakeQuietMs(unsigned int now, unsigned int answerAt, unsigned int heardAt)
{
    const unsigned int a = now - answerAt, h = now - heardAt;
    return a < h ? a : h;
}
inline int TakeTroubleStep(unsigned int restartsDone) { return restartsDone < kTakeRestarts ? kTakeRestart : kTakeRelease; }
/* the world server: the exchange number of an ask it cannot read (its bytes 1-4, little-endian), so even a malformed GET gets its END */
inline unsigned int PeekToken(const char* p, size_t n)
{
    if (p == 0 || n < 5) return 0u;
    return (unsigned int)(unsigned char)p[1] | ((unsigned int)(unsigned char)p[2] << 8) | ((unsigned int)(unsigned char)p[3] << 16) | ((unsigned int)(unsigned char)p[4] << 24);
}
/* FINDING 3 (b) - THE WORLD SERVER'S DUPLICATE is answered only once the matching write has LANDED (the same rule as OK stored): judged on
   the writer thread after every write queued before it. landedNow = what the folder's index names for the key then. The matching write
   landed = duplicate; it failed (the index names an older copy, or none) = refused (write), so the game confirms nothing and re-judges. */
inline int DupAfterLanding(const Held& landedNow, unsigned long long w, unsigned int len, unsigned int crc, int* why)
{
    *why = kWhyNone;
    if (landedNow.have && landedNow.w == w && landedNow.len == len && landedNow.crc == crc) return kDuplicate;
    *why = kWhyWrite; return kRefused;
}

/* the log cap: the first `first` lines, then every 100th */
inline bool LogThis(long long n, long long first) { return n <= first || n % 100 == 0; }

/* ---- T-1592 (decision 2081): RESET WORLD WITH ITS RELATIONS BOX UNTICKED - every player's own standings start over too ----
   The reset copies each player's own\<profile>\ folder whole (worldreset.h ResetClassify 'own'); unticked, the copy of pp.faction loses its
   STANDINGS: every row - this player faction's relation and trust with each NPC faction and that faction's with it (both directions), the
   ally / at-war marks, and this player's rank in that faction (T-1580 om3i). Kept: the faction's name, platoonIDs (decision 31(a)'s
   number-block counter - never stepped back), the factions met and the global trust (the player block, T-1580 piece 2). The record is
   STRIPPED, never dropped: a world server that holds no pp.faction lets the game's own copy - the old world's, copied over by the game's
   reset carry (ResetCarryRekey) - go up as the truth (TakeDecide kTakeLocalOnly); a stripped copy with a new receipt is taken over it
   (decision 2091: ServerMovedOn / TakeDecide kTakeGet, TakeRecRoad kRecSetAside), its empty rows lay nothing, and the game's own
   standings after Kenshi's import without the relations switch (spimport::kSwitchRelations not set, worldreset ResetImportFlags) are
   what its next pp.faction write sends.
   ResetStripStandings: 1 = *out holds the record without its rows; 0 = it has none (*out = the bytes as they are); -1 = it does not
   decode (*out untouched: the reset refuses rather than carry standings it cannot take out). */
enum { kStripDone = 1, kStripNothing = 0, kStripUnreadable = -1 };
inline int ResetStripStandings(const std::vector<char>& in, std::vector<char>* out)
{
    coopown::FactionRec f;
    if (!coopown::DecodeFaction(in, &f)) return kStripUnreadable;
    if (f.rows.empty()) { *out = in; return kStripNothing; }
    f.rows.clear();
    coopown::EncodeFaction(f, out);
    return kStripDone;
}
/* The stripped copy's index entry: the same W, people and write time; the stripped bytes' length and CRC; the receipt r the reset gives
   it (ResetStripReceipt) - above every receipt the world had issued, so the copy any game kept of the old one is moved on from. */
inline Held ResetStrippedHeld(const Held& old, const std::vector<char>& bytes, unsigned long long r)
{
    Held h = old;
    h.have = true; h.len = (unsigned int)bytes.size(); h.crc = coopstore::Crc32(bytes.empty() ? "" : &bytes[0], bytes.size()); h.r = r;
    return h;
}
/* the receipt: one above the highest the reset world's own\ folders hold and world.gen's seqHigh (the world's record counter, kept across a
   reset); the world server's start raises its counter above every receipt the folders hold (store_main.cpp OwnRecLoadAll), so it is never
   issued again */
inline unsigned long long ResetStripReceipt(unsigned long long ownHigh, unsigned long long seqHigh)
{
    return (ownHigh > seqHigh ? ownHigh : seqHigh) + 1ULL;
}
/* T-1592 fold (review LOW 3): WHICH own.index THE RESET READS - the world server's start rule (store_main.cpp OwnRecLoadAll): one that could
   not be OPENED refuses (never read past, never written over); a missing or damaged one is replaced by own.index.prev when that reads;
   neither there = nothing has landed. kFile* = coopstore's probe kinds. */
enum { kIdxPickRefuse = -1, kIdxPickNone = 0, kIdxPickLive = 1, kIdxPickPrev = 2 };
inline int ResetIndexPick(int liveKind, const std::string& liveText, int prevKind, const std::string& prevText, std::map<std::string, Held>* out)
{
    out->clear();
    if (liveKind == coopstore::kFileUnreadable) return kIdxPickRefuse;
    if (liveKind == coopstore::kFileReadable && ParseServerIndex(liveText, out)) return kIdxPickLive;
    out->clear();
    if (liveKind == coopstore::kFileAbsent && prevKind == coopstore::kFileAbsent) return kIdxPickNone;
    if (prevKind == coopstore::kFileReadable && ParseServerIndex(prevText, out)) return kIdxPickPrev;
    out->clear();
    return kIdxPickRefuse;
}
/* T-1592 fold (review MED 2): the record a profile with NO pp.faction on the world server gets - an empty one (no rows, no player block:
   it lays nothing; name and platoonIDs are not laid from it - relations.cpp RelationsOwnRestore, PlatoonIdsAfterRestore), at W 1 with the
   reset's receipt, so the game's own copy of the old standings is set aside at its take (TakeDecide kTakeGet, TakeRecRoad kRecSetAside) */
inline void ResetEmptyFaction(std::vector<char>* out) { coopown::FactionRec f; coopown::EncodeFaction(f, out); }
/* ONE PROFILE'S PLAN when the relations box is unticked. idx = its index as ResetIndexPick read it (pick); active = a live row of the
   reset world's profiles.txt; live / prev = <key>.rec and <key>.rec.prev of pp.faction (read or not). r = the receipt it takes when it
   writes. Roads: kPlanSkip (nothing to write), kPlanStrip (the record emptied of its standings), kPlanEmpty (a profile with none gets
   the empty record), kPlanRefuse (*why: the reset is refused - standings it cannot take out are never carried). On a write, *rec holds
   the bytes for both <key>.rec and <key>.rec.prev and *index the folder's new own.index text (also its own.index.prev). */
enum { kPlanRefuse = -1, kPlanSkip = 0, kPlanStrip = 1, kPlanEmpty = 2 };
inline int ResetStripPlan(int pick, std::map<std::string, Held> idx, bool active, bool liveRead, const std::vector<char>& live, bool prevRead,
                          const std::vector<char>& prev, unsigned long long r, std::vector<char>* rec, std::string* index, std::string* why)
{
    const std::string key = coopown::CatKey(coopown::kCatFaction);
    if (pick == kIdxPickRefuse) { *why = "its own records index cannot be read"; return kPlanRefuse; }
    std::map<std::string, Held>::iterator k = idx.find(key);
    if (k == idx.end())
    {
        if (!active) return kPlanSkip;   /* a deleted profile's folder: the world server's start moves it into recycle\ */
        ResetEmptyFaction(rec);
        Held h; h.w = 1;
        idx[key] = ResetStrippedHeld(h, *rec, r);
        *index = ServerIndexText(idx);
        return kPlanEmpty;
    }
    const int at = NamedCopyOf(k->second, liveRead, live, prevRead, prev);
    if (at < 0) { *why = "its " + key + " copy is not the one its index names"; return kPlanRefuse; }
    const int sr = ResetStripStandings(at == 0 ? live : prev, rec);
    if (sr == kStripUnreadable) { *why = "its " + key + " copy does not read"; return kPlanRefuse; }
    if (sr == kStripNothing) return kPlanSkip;
    k->second = ResetStrippedHeld(k->second, *rec, r);
    *index = ServerIndexText(idx);
    return kPlanStrip;
}

/* ---- T-1701 (owner 2256): RESET WORLD WITH ITS BUILDINGS BOX UNTICKED - no building of a player comes back at a later start ----
   The copied own\<profile>\ folder holds the player's buildings (pp.build: every piece placed or bought, its state, the removed-piece
   and copy-list rows), their help on other players' pieces (pp.help) and the numbers of the other players' outposts they have found
   (pp.outposts, nothing else in it). All three name things of the world as it was only - the reset world numbers its outposts from 1
   again, so an old number would show a stranger's new outpost as found - and are replaced by a record with no rows: the keys the game's
   own reset carry leaves behind (coopown::CarryKeyDropped, outpostsToo).
   EMPTIED, never dropped, as the standings above: for a key the world server does not hold, any copy a game still has goes up as the
   truth (TakeDecide kTakeLocalOnly; Judge with nothing held = stored). Over an empty record with a receipt above every one issued, a
   game with no copy takes the empty one (kTakeGet), an old copy is moved on from (ServerMovedOn), and one sent up on an older receipt is
   refused (BaseStale). NOT covered by these rules: a game whose newer copy stands over a previous one that is itself an empty record
   keeps the newer copy and sends it on the new receipt (ServerCopyIsOwnPrev, kRecKeepLocal). Only the carry prevents that, by leaving
   the record behind, so the game has no copy in the reset world's store.
   ResetBuildingsPlan: ONE PROFILE'S PLAN. idx = its index as ResetIndexPick read it (pick); active = a live row of the reset world's
   profiles.txt: it gets all three records whether it had them or not, a deleted profile's folder only in place of one it holds. The records
   take the receipts r, r + 1, r + 2. The old copies are not read: nothing of them is kept, so a damaged one refuses nothing. kPlanSkip = nothing
   to write; kPlanEmpty = *recs holds each key and its bytes (for <key>.rec and <key>.rec.prev), *index the folder's new own.index text
   (also its own.index.prev), *had = records replaced, *rows = the rows their index lines counted; kPlanRefuse = *why. */
inline int ResetBuildingsPlan(int pick, std::map<std::string, Held> idx, bool active, unsigned long long r,
                              std::vector<std::pair<std::string, std::vector<char> > >* recs, std::string* index, long long* had, long long* rows, std::string* why)
{
    recs->clear(); *had = 0; *rows = 0;
    if (pick == kIdxPickRefuse) { *why = "its own records index cannot be read"; return kPlanRefuse; }
    const std::string keys[3] = { coopown::BuildRecKey(), coopown::HelpRecKey(), coopown::OutpostsRecKey() };
    for (int i = 0; i < 3; ++i)
    {
        const std::map<std::string, Held>::const_iterator k = idx.find(keys[i]);
        if (k == idx.end() && !active) continue;
        Held h;
        if (k != idx.end()) { h = k->second; ++*had; *rows += (long long)h.people; } else h.w = 1;
        std::vector<char> b;
        if (i == 0) coopown::EncodeBuildRec(std::vector<coopown::BuildRow>(), &b);
        else if (i == 1) coopown::EncodeHelpRec(std::vector<coopown::HelpRecRow>(), &b);
        else coopown::EncodeOutpostsRec(std::set<unsigned int>(), &b);
        h = ResetStrippedHeld(h, b, r + (unsigned long long)recs->size());
        h.people = 0;
        idx[keys[i]] = h;
        recs->push_back(std::make_pair(keys[i], b));
    }
    if (recs->empty()) return kPlanSkip;
    *index = ServerIndexText(idx);
    return kPlanEmpty;
}

}   /* namespace ownrecw */

#endif

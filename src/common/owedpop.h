#pragma once
// T-581: A TOWN'S FIRST POPULATION THAT WAS SET ASIDE IS KEPT ON THE WORLD SERVER UNTIL IT IS MADE.
// Kenshi makes a building's residents and a town's bar crowd once, at the first load of a never-saved zone. When a game's town
// gate cannot answer yet it SETS THAT WORK ASIDE (townreoffer.h); a zone saved before the work is offered again would otherwise
// stay empty for good. So every piece of set-aside work is an OWED ROW on the world server, per world, until it is made.
// The pure half: the row, its wire form (OWED, world-server kind 63, protocol 87), its file line (owed_people.txt) and the
// decisions both sides take. ONE header compiled into the plugin (towngen.cpp, store.cpp), the world server (store_main.cpp)
// and the offline suite, so the three cannot hold different ideas of one row.
//
// - A ROW: kind (residents of one building / the first bar roll of one town), key (the building's position key - items.cpp
//   ObjectPositionKey - or, for a bar, the town's stringID), the town's stringID, and x / z (where the work stands: the
//   building's position, or the town's).
// - ADD: a game that sets work aside sends the row. The world server keeps it (a second ADD of the same row changes nothing).
// - EXACTLY ONCE: a row is made only by the game the world server has GIVEN it to. A game whose town check-up finds it holds the
//   area with the zone live asks for the row (CLAIM); the world server gives it to the first asker and to nobody else while that
//   game keeps it; the game hands it back (RELEASE) the moment it no longer holds the area with the zone live, and a game that
//   disconnects loses every row it held - once its own release hold (RowHoldDecide, 60 s) runs out with that player still away
//   (T-630: a link close alone releases nothing). Every game hears every row with "yours" / "another game's" / "nobody's".
// - DONE: the row leaves the table. From the game holding it: made, gone (the building no longer exists) or fault (the engine
//   call faulted). Gone, fault and empty hand the row back and are tried again, 5 minutes apart; the third of a kind removes it. From ANY game: has (that game's engine shows the residents / the bar crowd already there).
//   Every game hears GONE and forgets its own copy of the work.
// - MADE WAITS FOR THE MAKER'S SAVE: people a game made live only in that game's memory until a save of its own holds them. So the
//   maker keeps the row - and its claim, wherever its player goes - until its own profile save that was asked for after the make
//   has finished - its quick.save written by that save (SaveIsThisOne) - and only then sends DONE made (SettleNote / SettleDue /
//   SettleStep), again on every new link until the world server's GONE (DoneStep). A crash before that save: the world server sees
//   the game leave, the row is nobody's again and the next holder makes the people. A world closed in the same process forgets its
//   unsaved makes unless a save asked for after them is still being written (SettleKeep), so the row is made again there, once.
//   A game does not say has for a row another game holds (Commit): the holder settles it.
// - DOWN: ROWS (the whole table at WELCOME, in chunks of 256, then every changed row) and GONE.
// WIRE (little-endian, as every world-server message): u32 op, then
//   ADD     u32 kind, str key, str sid, f32 x, f32 z
//   CLAIM   u32 kind, str key            RELEASE  u32 kind, str key            DONE  u32 kind, str key, u32 why
//   ROWS    u32 count 1..256, count x [u32 kind, str key, str sid, f32 x, f32 z, u32 claim]
//   GONE    u32 kind, str key, u32 why
//   REOPEN  u32 kind (residents only), str key, str sid, f32 x, f32 z - the ADD's body, from the empty-building repair (ReopenDecide) -
//           then, when the sender knows it, str town: the town's placed key (townrefill.h), whose recorded losses the judge reads
//   str = u32 length 1..128, the bytes (no control characters).
// FILE LINE: v1<TAB>kind<TAB>key<TAB>sid<TAB>x<TAB>z  (who holds a row is never written: every link ends with the process)
// A row the world server lost (its file unreadable at start, a write that failed before a restart) is settled by every game that had seen it - an accepted trade-off.
#include <string>
#include <vector>
#include <map>
#include <set>
#include "poskey.h"   /* T-1367 review fold: a building key's spot and the near match every key search allows (BoxKeyNearKey's rule) */
#include <cstring>
#include <cstdio>
#include <cstdlib>

namespace owedpop {

const unsigned kMsgOwed = 63;
const unsigned kProtocol = 232;   /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries OWED */








const unsigned kKindResidents = 1, kKindBar = 2;
const unsigned kOpAdd = 1, kOpClaim = 2, kOpRelease = 3, kOpDone = 4, kOpRows = 5, kOpGone = 6;
const unsigned kOpReopen = 7;   /* up: an ADD that may lift the building's filled mark - judged by ReopenDecide, then stored as an ADD */
const unsigned kWhyMade = 1, kWhyHas = 2, kWhyGone = 3, kWhyFault = 4, kWhyAway = 5, kWhyEmpty = 6, kWhyFull = 7;   /* kWhyAway / kWhyFull: GONE only - never sent up (kWhyFull: the world server refused to store the work - the game makes it as before). kWhyEmpty: the engine call ran, chose no residents and nothing refused one */
const unsigned kWhyReopenNotHolder = 8, kWhyReopenTownLoss = 9, kWhyReopenLivingHome = 10, kWhyReopenUnknown = 11;   /* GONE only, never sent up: a REOPEN refused, and why (ReopenRefusalWhy) */
const unsigned kClaimNone = 0, kClaimYou = 1, kClaimOther = 2;
const size_t kMaxRows = 256;
const size_t kStrMax = 128;
const int kTriesMax = 3;             /* a row leaves after its third "gone" or its third "fault" report; each report hands it back */
const double kRetrySpacingSec = 300.0;   /* a row whose gone / fault / empty count rose is not given again for 5 minutes */
const unsigned kReaskMs = 30000;          /* a game asks again for a row it got no answer about after 30 s */
const size_t kRowsPerGame = 2048;    /* rows one game may have stored (counted per connection's slot, rows read from the file excluded) */

// claimant: on the world server, the slot + 1 of the game holding the row (0 = nobody); on a game, kClaim* as that game sees it.
// adder / gones / faults: world server only - the slot + 1 of the game that stored the row (0 = read from the file), and how many
// times the game holding the row reported its building gone / its engine call faulted (in memory: a restart starts them again).
// empties / retryAt: world server only - empty reports, and the time (world server seconds) before which the row is not given again.
struct Row { unsigned kind; std::string key, sid, town; /* town: a REOPEN's only, never in a row's file line or ROWS */ float x, z; int claimant, adder, gones, faults, empties; double retryAt; Row() : kind(0), x(0.0f), z(0.0f), claimant(0), adder(0), gones(0), faults(0), empties(0), retryAt(0.0) {} };
typedef std::map<std::string, Row> Table;   /* keyed by TableKey(kind, key) */

inline std::string TableKey(unsigned kind, const std::string& key) { return std::string(kind == kKindBar ? "b|" : "r|") + key; }
inline const char* KindName(unsigned k) { return k == kKindBar ? "bar" : (k == kKindResidents ? "residents" : "?"); }
inline const char* WhyName(unsigned w)
{
    if (w == kWhyMade) return "made";
    if (w == kWhyHas) return "has";
    if (w == kWhyGone) return "gone";
    if (w == kWhyFault) return "fault";
    if (w == kWhyAway) return "away";
    if (w == kWhyEmpty) return "empty";
    if (w == kWhyFull) return "full";
    if (w == kWhyReopenNotHolder) return "reopen-not-holder";
    if (w == kWhyReopenTownLoss) return "reopen-town-loss";
    if (w == kWhyReopenLivingHome) return "reopen-living-home";
    if (w == kWhyReopenUnknown) return "reopen-unknown";
    return "?";
}
inline const char* ClaimName(int c) { return c == (int)kClaimYou ? "you" : (c == (int)kClaimOther ? "other" : "none"); }
inline bool StrOk(const std::string& s)
{
    if (s.empty() || s.size() > kStrMax) return false;
    for (size_t i = 0; i < s.size(); ++i) { const unsigned char c = (unsigned char)s[i]; if (c < 0x20 || c == 0x7F) return false; }
    return true;
}
inline bool KindOk(unsigned k) { return k == kKindResidents || k == kKindBar; }
inline bool CoordOk(float v) { return v > -1.0e7f && v < 1.0e7f; }   /* NaN fails too */
inline bool RowOk(const Row& r) { return KindOk(r.kind) && StrOk(r.key) && StrOk(r.sid) && CoordOk(r.x) && CoordOk(r.z); }
inline bool UpWhyOk(unsigned w) { return (w >= kWhyMade && w <= kWhyFault) || w == kWhyEmpty; }

// ---- wire ----
inline void PutU32(std::vector<char>* b, unsigned v) { char c[4]; std::memcpy(c, &v, 4); b->insert(b->end(), c, c + 4); }
inline void PutF32(std::vector<char>* b, float v) { char c[4]; std::memcpy(c, &v, 4); b->insert(b->end(), c, c + 4); }
inline void PutStr(std::vector<char>* b, const std::string& s) { PutU32(b, (unsigned)s.size()); b->insert(b->end(), s.begin(), s.end()); }
struct Reader
{
    const char* p; size_t n, at; bool bad;
    Reader(const char* p0, size_t n0) : p(p0), n(n0), at(0), bad(p0 == 0 && n0 != 0) {}
    unsigned U32() { if (bad || n - at < 4) { bad = true; return 0; } unsigned v; std::memcpy(&v, p + at, 4); at += 4; return v; }
    float F32() { if (bad || n - at < 4) { bad = true; return 0.0f; } float v; std::memcpy(&v, p + at, 4); at += 4; return v; }
    std::string Str() { const unsigned len = U32(); if (bad || len == 0 || len > kStrMax || n - at < len) { bad = true; return std::string(); } std::string s(p + at, p + at + len); at += len; if (!StrOk(s)) bad = true; return s; }
    bool Done() const { return !bad && at == n; }
};
inline bool EncodeAdd(std::vector<char>* out, const Row& r)
{
    out->clear();
    if (!RowOk(r)) return false;
    PutU32(out, kOpAdd); PutU32(out, r.kind); PutStr(out, r.key); PutStr(out, r.sid); PutF32(out, r.x); PutF32(out, r.z);
    return true;
}
// REOPEN: a building's residents only (only those are ever marked filled)
inline bool EncodeReopen(std::vector<char>* out, const Row& r)
{
    out->clear();
    if (!RowOk(r) || r.kind != kKindResidents) return false;
    PutU32(out, kOpReopen); PutU32(out, r.kind); PutStr(out, r.key); PutStr(out, r.sid); PutF32(out, r.x); PutF32(out, r.z);
    if (StrOk(r.town)) PutStr(out, r.town);
    return true;
}
// CLAIM / RELEASE
inline bool EncodeKey(std::vector<char>* out, unsigned op, unsigned kind, const std::string& key)
{
    out->clear();
    if ((op != kOpClaim && op != kOpRelease) || !KindOk(kind) || !StrOk(key)) return false;
    PutU32(out, op); PutU32(out, kind); PutStr(out, key);
    return true;
}
// DONE (up, why kWhyMade..kWhyFault) / GONE (down, any why)
inline bool EncodeDone(std::vector<char>* out, unsigned op, unsigned kind, const std::string& key, unsigned why)
{
    out->clear();
    if ((op != kOpDone && op != kOpGone) || !KindOk(kind) || !StrOk(key)) return false;
    if (op == kOpDone && !UpWhyOk(why)) return false;
    PutU32(out, op); PutU32(out, kind); PutStr(out, key); PutU32(out, why);
    return true;
}
// ROWS: each row's claimant field carries kClaim* as the RECEIVING game sees it
inline bool EncodeRows(std::vector<char>* out, const std::vector<Row>& rows)
{
    out->clear();
    if (rows.empty() || rows.size() > kMaxRows) return false;
    PutU32(out, kOpRows); PutU32(out, (unsigned)rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const Row& r = rows[i];
        if (!RowOk(r) || r.claimant < 0 || r.claimant > (int)kClaimOther) { out->clear(); return false; }
        PutU32(out, r.kind); PutStr(out, r.key); PutStr(out, r.sid); PutF32(out, r.x); PutF32(out, r.z); PutU32(out, (unsigned)r.claimant);
    }
    return true;
}
struct Msg { unsigned op, kind, why; std::string key; Row row; std::vector<Row> rows; Msg() : op(0), kind(0), why(0) {} };
// 1 = decoded (every field valid, nothing trailing), 0 = malformed (nothing is taken from it)
inline int Decode(const char* p, size_t n, Msg* m)
{
    *m = Msg();
    Reader r(p, n);
    m->op = r.U32();
    if (r.bad) return 0;
    if (m->op == kOpAdd || m->op == kOpReopen)
    {
        m->row.kind = r.U32(); m->row.key = r.Str(); m->row.sid = r.Str(); m->row.x = r.F32(); m->row.z = r.F32();
        if (m->op == kOpReopen && !r.bad && r.at != r.n) m->row.town = r.Str();
        if (!r.Done() || !RowOk(m->row)) return 0;
        if (m->op == kOpReopen && m->row.kind != kKindResidents) return 0;
        m->kind = m->row.kind; m->key = m->row.key;
        return 1;
    }
    if (m->op == kOpClaim || m->op == kOpRelease)
    {
        m->kind = r.U32(); m->key = r.Str();
        return (r.Done() && KindOk(m->kind)) ? 1 : 0;
    }
    if (m->op == kOpDone || m->op == kOpGone)
    {
        m->kind = r.U32(); m->key = r.Str(); m->why = r.U32();
        if (!r.Done() || !KindOk(m->kind)) return 0;
        return (m->op == kOpGone || UpWhyOk(m->why)) ? 1 : 0;
    }
    if (m->op == kOpRows)
    {
        const unsigned c = r.U32();
        if (r.bad || c == 0 || c > kMaxRows) return 0;
        for (unsigned i = 0; i < c; ++i)
        {
            Row w; w.kind = r.U32(); w.key = r.Str(); w.sid = r.Str(); w.x = r.F32(); w.z = r.F32(); const unsigned cl = r.U32();
            if (r.bad || !RowOk(w) || cl > kClaimOther) return 0;
            w.claimant = (int)cl;
            m->rows.push_back(w);
        }
        return r.Done() ? 1 : 0;
    }
    return 0;
}

// ---- the world server's table (claimant = slot + 1, 0 = nobody) ----
// 1 = a new row (nobody holds it), 0 = the row was already there (unchanged), -1 = not a valid row, kAddFull = `who` already
// stored `cap` rows (refused). who 0 = no owner (a row read from the file); cap 0 = no limit.
const int kAddFull = -2;
inline int TableAddFrom(Table* t, const Row& in, int who, size_t cap)
{
    if (!RowOk(in)) return -1;
    const std::string k = TableKey(in.kind, in.key);
    if (t->find(k) != t->end()) return 0;
    if (who > 0 && cap > 0)
    {
        size_t mine = 0;
        for (Table::const_iterator it = t->begin(); it != t->end(); ++it) if (it->second.adder == who) ++mine;
        if (mine >= cap) return kAddFull;
    }
    Row r = in; r.claimant = 0; r.adder = who; r.gones = 0; r.faults = 0; r.empties = 0; r.retryAt = 0.0;
    (*t)[k] = r;
    return 1;
}
inline int TableAdd(Table* t, const Row& in) { return TableAddFrom(t, in, 0, 0); }
const int kClaimAbsent = 0, kClaimGranted = 1, kClaimHeld = 2, kClaimLater = 3;
// CLAIM from `who` (slot + 1, >= 1) at `now` (world server seconds): granted when nobody holds the row or `who` already does; held
// when another game does; later while a counted report's spacing runs (no answer - the game asks again, AskAgain)
inline int TableClaim(Table* t, unsigned kind, const std::string& key, int who, double now = 0.0)
{
    if (who <= 0) return kClaimHeld;
    const Table::iterator it = t->find(TableKey(kind, key));
    if (it == t->end()) return kClaimAbsent;
    if (it->second.claimant == who) return kClaimGranted;
    if (it->second.claimant != 0) return kClaimHeld;
    if (now < it->second.retryAt) return kClaimLater;
    it->second.claimant = who;
    return kClaimGranted;
}
// AskAgain: a game that sent CLAIM and heard nothing (the row unchanged) asks again after kReaskMs; RELEASE is never repeated
inline int AskAgain(int isClaim, unsigned elapsedMs) { return (isClaim != 0 && elapsedMs >= kReaskMs) ? 1 : 0; }
// the reports that are counted on a row and hand it back (gone, fault, empty)
inline int CountedWhy(unsigned w) { return (w == kWhyGone || w == kWhyFault || w == kWhyEmpty) ? 1 : 0; }
// GoneKeepsLocal: a GONE that leaves this game's own work in place, made here as before (the world server refused to store it)
inline int GoneKeepsLocal(unsigned w) { return w == kWhyFull ? 1 : 0; }
// RELEASE: 1 = `who` held it and nobody does now
inline int TableRelease(Table* t, unsigned kind, const std::string& key, int who)
{
    const Table::iterator it = t->find(TableKey(kind, key));
    if (it == t->end() || who <= 0 || it->second.claimant != who) return 0;
    it->second.claimant = 0;
    return 1;
}
// DONE from `who`:
//   has                     - any game: the work is already there. The row leaves (kDoneRemoved).
//   made                    - the game holding the row: it leaves (kDoneRemoved). Any other game: the work exists all the same
//                             (that game made it while it believed it held the row), so it leaves as "has" (kDoneMadeAsHas).
//   gone / fault / empty    - only the game holding the row (else kDoneRefused): counted on the row and handed back (nobody holds
//                             it; kDoneCounted), not given again for kRetrySpacingSec, then tried again by whichever game holds the
//                             area; the third report of the same kind removes the row (kDoneRemoved). A transient fault, a building
//                             not found while a zone settles, or a re-run that made nobody does not empty the town for good.
const int kDoneAbsent = 0, kDoneRemoved = 1, kDoneRefused = -1, kDoneCounted = 2, kDoneMadeAsHas = 3;
inline int TableDone(Table* t, unsigned kind, const std::string& key, int who, unsigned why, double now = 0.0)
{
    const Table::iterator it = t->find(TableKey(kind, key));
    if (it == t->end()) return kDoneAbsent;
    const bool holder = who > 0 && it->second.claimant == who;
    if (why == kWhyHas) { t->erase(it); return kDoneRemoved; }
    if (why == kWhyMade) { if (who <= 0) return kDoneRefused; t->erase(it); return holder ? kDoneRemoved : kDoneMadeAsHas; }
    if (!holder || CountedWhy(why) == 0) return kDoneRefused;
    int& n = (why == kWhyGone) ? it->second.gones : (why == kWhyFault ? it->second.faults : it->second.empties);
    ++n;
    it->second.claimant = 0;
    it->second.retryAt = now + kRetrySpacingSec;
    if (n >= kTriesMax) { t->erase(it); return kDoneRemoved; }
    return kDoneCounted;
}
// a game left: every row it held is nobody's again; the table keys released are returned
inline std::vector<std::string> TablePeerGone(Table* t, int who)
{
    std::vector<std::string> out;
    if (who <= 0) return out;
    for (Table::iterator it = t->begin(); it != t->end(); ++it) if (it->second.claimant == who) { it->second.claimant = 0; out.push_back(it->first); }
    return out;
}
// T-630: A LINK CLOSE IS NOT A LEAVE. The rows a closed game held - its owed rows, and on the world server its kept-row claims and
// unsaved holder lays - stay its own through THEIR OWN RELEASE HOLD, keyed by its permanent slot: kRowHoldSec, the world server's
// kRestoreGraceSec (60 s: a game re-dials about every 17 s, so it covers three tries; the 10 s PLAYER_GONE hold, peergone.h, does not
// cover one and is not this hold). The same player admitted again within it - a re-dial, an eviction's new connection, a restarted
// game of the same profile - keeps them (rows are kept by slot + 1); past it with the player still away they are released
// (RowHoldApply: TablePeerGone). The world server decides it at the admission (RowHoldReturned) and on its 1 Hz tick (RowHoldTick).
// A slot is given only at admission, with the player id, so every close of a game that may hold rows starts a hold.
const double kRowHoldSec = 60.0;   /* = store_main.cpp kRestoreGraceSec */
const int kRowHoldWait = 0, kRowHoldRelease = 1, kRowHoldKeep = 2;
inline int RowHoldDecide(double closedAt, double now, double holdSec, int admittedAgain)
{
    if (admittedAgain != 0) return kRowHoldKeep;
    return (now - closedAt >= holdSec) ? kRowHoldRelease : kRowHoldWait;
}
// the hold's verdict applied to the table: released (the keys returned) only for kRowHoldRelease
inline std::vector<std::string> RowHoldApply(Table* t, int who, int act)
{
    if (act != kRowHoldRelease) return std::vector<std::string>();
    return TablePeerGone(t, who);
}
// the rows `who` (slot + 1) holds - named on the close's line while they wait for the hold
inline size_t TableHeldBy(const Table& t, int who)
{
    size_t n = 0;
    if (who <= 0) return n;
    for (Table::const_iterator it = t.begin(); it != t.end(); ++it) if (it->second.claimant == who) ++n;
    return n;
}
// the claim field one receiving game is told for a row
inline int ClaimFor(int claimant, int recipient)
{
    if (claimant == 0) return (int)kClaimNone;
    return (recipient > 0 && claimant == recipient) ? (int)kClaimYou : (int)kClaimOther;
}

// ---- the file ----
inline std::string Line(const Row& r)
{
    char b[64]; std::string s = "v1\t";
    _snprintf(b, 63, "%u", r.kind); b[63] = 0; s += b; s += "\t" + r.key + "\t" + r.sid + "\t";
    _snprintf(b, 63, "%.2f\t%.2f", r.x, r.z); b[63] = 0; s += b;
    return s + "\n";
}
// 1 = a row was read into the table, 0 = not a usable v1 line
inline int ParseLine(const std::string& line0, Table* t)
{
    std::string line = line0;
    while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == '\n')) line.erase(line.size() - 1);
    std::vector<std::string> f;
    size_t at = 0;
    for (;;) { const size_t tab = line.find('\t', at); if (tab == std::string::npos) { f.push_back(line.substr(at)); break; } f.push_back(line.substr(at, tab - at)); at = tab + 1; }
    if (f.size() != 6 || f[0] != "v1") return 0;
    char* e = 0;
    const unsigned long kind = std::strtoul(f[1].c_str(), &e, 10); if (e == f[1].c_str() || *e != 0) return 0;
    const double x = std::strtod(f[4].c_str(), &e); if (e == f[4].c_str() || *e != 0) return 0;
    const double z = std::strtod(f[5].c_str(), &e); if (e == f[5].c_str() || *e != 0) return 0;
    Row r; r.kind = (unsigned)kind; r.key = f[2]; r.sid = f[3]; r.x = (float)x; r.z = (float)z;
    return TableAdd(t, r) >= 0 && RowOk(r) ? 1 : 0;
}

// ---- a game's decisions ----
// LoadCause: the load-time gate's set-aside cause once the owed table is known. `cause` is townreoffer::DeferCause's answer,
// `may` zones' MayMakeFromView answer for the work's sector (1 = this game would make it now: the named holder, T-1261), `owed` 1 = the work is an owed
// row this game does not hold (in the table, or sent and not yet back), `lever` the TEST-ONLY `owedtest aside on`. Work this
// game would make now is set aside when it is owed (it is made under a claim, from the check-up) or the lever is on. Every other
// answer stands. The causes are townreoffer::kDefOwed / kDefTestLever (4 / 5 there; repeated here so the header stands alone).
const int kCauseNone = 0, kCauseTestLever = 4, kCauseOwed = 5;
inline int LoadCause(int cause, int may, int owed, int lever)
{
    if (cause != kCauseNone || may != 1) return cause;
    if (lever != 0) return kCauseTestLever;
    if (owed != 0) return kCauseOwed;
    return kCauseNone;
}
// Commit: what the town check-up does with one item of set-aside work, once the facts are read.
//   decide  townreoffer::Decide (0 wait, 1 generate - this game holds the area with the zone live, 2 another game holds it - since the
//           T-1261 fold only once that game's naming is confirmed, townreoffer::OtherConfirmed, so a forget below never acts on a lease
//           the world server may still pass to this game)
//   found   1 = the building was found in this game's live zones (a bar: always 1); 0 = a complete search found none; -1 = unsure
//   has     1 = the engine already shows the work done here (residents homed in the building; a bar list used up, or a fill
//           recorded in the world's bar table); 0 = not done; -1 = could not be read
//   stored  0 = only this game knows it (never reached the world server); 1 = a row in the world server's table;
//           2 = sent on this link and not yet back from the world server
//   claim   kClaimNone / kClaimYou / kClaimOther (meaningful when stored == 1)
// Work already there ends the row (DONE has) from any game, except a row another game holds: that game may have made the people
// and not saved them yet, so it waits and the holder settles the row.
const int kActWait = 0;       // keep it (asked again at the next check-up)
const int kActMake = 1;       // make it now (the engine call)
const int kActClaim = 2;      // ask the world server for the row
const int kActForget = 3;     // settle it on this game only, as the gate settles it (nothing goes to the world server)
const int kActDoneHas = 4;    // DONE has: the work is already there
const int kActDoneGone = 5;   // DONE gone (this game holds the row): the building no longer exists
inline int Commit(int decide, int found, int has, int stored, int claim)
{
    if (has == 1)
    {
        if (stored == 0) return kActForget;
        return (stored == 1 && claim == (int)kClaimOther) ? kActWait : kActDoneHas;
    }
    if (decide != 1 && decide != 2) return kActWait;
    if (found == 0)
    {
        if (stored == 0) return kActForget;
        if (stored == 1 && claim == (int)kClaimYou) return kActDoneGone;
        if (stored == 1 && claim == (int)kClaimNone && decide == 1) return kActClaim;
        return kActWait;
    }
    if (found < 0) return kActWait;
    if (decide == 2) return stored == 0 ? kActForget : kActWait;   /* the holder makes an owed row; this game's own copy is the gate's */
    if (has < 0) return kActWait;
    if (stored == 0) return kActMake;
    if (stored == 2) return kActWait;
    if (claim == (int)kClaimYou) return kActMake;
    if (claim == (int)kClaimNone) return kActClaim;
    return kActWait;
}
// FlushStep: what a game does with one item of its own set-aside work when it sends its work up (once the world server's opening
// push is in, so `inTable` is the whole table). sentGen = the link generation its ADD went out on (0 never, -1 not sendable),
// gen = this link's, acked = its row was seen in the world server's table on some link.
const int kFlushKeep = 0;     // nothing to do (sent on this link, or not sendable)
const int kFlushSend = 1;     // send the ADD
const int kFlushMark = 2;     // the row is in the table already: count it as sent on this link, send nothing
const int kFlushSettle = 3;   // its row was in the table and is gone from it now - made or seen there while this game was away
                              // (the removal was missed): settled, dropped here, never sent again
inline int FlushStep(long sentGen, long gen, int inTable, int acked)
{
    if (sentGen < 0 || sentGen == gen) return kFlushKeep;
    if (inTable != 0) return kFlushMark;
    if (sentGen > 0 && acked != 0) return kFlushSettle;
    return kFlushSend;   /* never sent, or sent and never seen in the table (the link dropped before it arrived) */
}
// BarHas: is a town's first bar roll shown done, for the town check-up? `filled` (this town object's list used up) counts at once,
// as it always did; a fill recorded in the world's bar table, or the owed row removed by the world server (settled), counts only
// while the zone is live and the world is not being freed (may -2), as the check-up's other answers do.
inline int BarHas(int filled, int zoneLive, int may, int filledElsewhere, int settled)
{
    if (filled != 0) return 1;
    return (zoneLive != 0 && may != -2 && (filledElsewhere != 0 || settled != 0)) ? 1 : 0;
}
// AfterRerun: what a residents re-run that ran leaves, from the re-run's own counts (the re-run slot: `made` squads made; `keep` =
// townpending::RerunKeep - none made because decision 34 refused; `givenUp` = townpending::KeptGiveUp on this building's kept re-runs
// this session; `refusedAny` = creations the re-run asked for that any creation gate refused, any cause) and where the work stands
// (`stored`, as in Commit; a re-run is reached only with 0 or 1).
const int kRunLocalDone = 0;       // only this game knew the work: its entry ends, nothing is sent
const int kRunKeep = 1;            // kept: the entry stays and an owed row stays this game's (no DONE)
const int kRunGiveUpLocal = 2;     // given up for the session: the entry ends (only this game knew it)
const int kRunGiveUpRelease = 3;   // given up for the session: the entry ends and the owed row is handed back (RELEASE), never removed
const int kRunDoneMade = 4;        // residents made: DONE made
const int kRunDoneEmpty = 5;       // the call chose no residents and nothing refused one: DONE empty (counted, spaced)
const int kRunRelease = 6;         // nothing made, refused for another cause (no notebook, not the holder, no map...): the entry stays
                                   // and the owed row is handed back (RELEASE, not counted) - like a lost hold
inline int AfterRerun(long long made, int keep, int givenUp, int stored, long long refusedAny)
{
    if (keep != 0) { if (givenUp == 0) return kRunKeep; return stored == 1 ? kRunGiveUpRelease : kRunGiveUpLocal; }
    if (stored != 1) return kRunLocalDone;
    if (made > 0) return kRunDoneMade;
    return refusedAny > 0 ? kRunRelease : kRunDoneEmpty;
}
// KeepClaim: a row this game holds is kept only while this game holds its area with the zone live and the lever is off;
// otherwise it is handed back at once so the game that does hold it can make it.
inline int KeepClaim(int zoneLive, int may, int lever)
{
    return (zoneLive != 0 && may == 1 && lever == 0) ? 1 : 0;
}

// ---- made people wait for the maker's own save ----
// A row whose people this game made is SETTLING on this game: the row stays in the world server's table, and this game's, until a
// save of this game's own profile that was asked for AFTER the make has finished; then DONE made goes. seq = how many save requests
// the engine had accepted when the make was noted (store.cpp counts them); a finished save covers the make when its own request
// number is higher. held = this game held the row when it made it. closed = the world it was made in has closed; closeSeq = the
// highest save request still being written at that moment - only a save numbered up to it can hold the make (SaveSettles).
// T-1363 (the OWED sibling of design C, owner 1666): a make whose row names an area (area = its record's id, "zone.X.Y"; ax / ay its
// sector) also waits for the world server to accept a record of that area written after the make, as KEPT settles a lay (store.cpp
// KeptAreaWritten / KeptAreaEcho): saved = a finished save of this game's own covers it; wrote = a write of the area after the make was
// sent (needStamp its stamp, priorStamp the highest stamp sent for the area before it); echoed = the world server's echo answered that
// write or a later one. DONE made goes when saved AND echoed; if this game's hold of the area ends first AND the map names another
// holder, DONE fault (SettleFaultDue; fold 1: after kSettleFaultGraceMs when a write went after the make). lostSeen / lostMs = when this
// game's hold was first seen ended (SettleHoldClock; 0 = held, or not seen ended).
// area "" = no area known: the save alone settles it, as before.
struct Settle { unsigned kind; std::string key; long seq, closeSeq; int held, closed; std::string area; int ax, ay, saved, wrote, echoed; long long needStamp, priorStamp; int lostSeen; unsigned lostMs;
                Settle() : kind(0), seq(0), closeSeq(0), held(0), closed(0), ax(-1), ay(-1), saved(0), wrote(0), echoed(0), needStamp(0), priorStamp(0), lostSeen(0), lostMs(0) {} };
typedef std::map<std::string, Settle> SettleSet;   /* keyed by TableKey(kind, key) */
// a make noted; a second make of the same row keeps the later request count (the later make must be in the save) and held if either was;
// T-1363: every make starts its save and its echoed record again (the later make must be in both)
inline void SettleNote(SettleSet* s, unsigned kind, const std::string& key, long seq, int held, const std::string& area = std::string(), int ax = -1, int ay = -1)
{
    Settle& e = (*s)[TableKey(kind, key)];
    e.kind = kind; e.key = key;
    if (seq > e.seq) e.seq = seq;
    e.held = (e.held != 0 || held != 0) ? 1 : 0;
    if (!area.empty()) { e.area = area; e.ax = ax; e.ay = ay; }
    e.saved = 0; e.wrote = 0; e.echoed = 0; e.needStamp = 0; e.priorStamp = 0; e.lostSeen = 0; e.lostMs = 0;
}
// T-1363: settled = DONE made may go - saved, and the area's record accepted after the make (or no area known)
inline int SettleSettled(const Settle& e) { return (e.saved != 0 && (e.area.empty() || e.echoed != 0)) ? 1 : 0; }
// T-1363: a write of `area` was sent with `stamp` (`prior` = the highest stamp sent for it before): every make of that area noted before
// it, not yet armed or echoed, waits for this write's echo (or a later write's)
inline void SettleAreaWritten(SettleSet* s, const std::string& area, long long stamp, long long prior)
{
    for (SettleSet::iterator it = s->begin(); it != s->end(); ++it)
        if (!area.empty() && it->second.area == area && it->second.wrote == 0 && it->second.echoed == 0)
        { it->second.wrote = 1; it->second.needStamp = stamp; it->second.priorStamp = prior; }
}
// T-1363: the world server's echo of this game's record `area` with `stamp` (keptwire::EchoAnswersWrite's rule): the armed makes it
// answers are echoed; those already saved leave the set and are returned (each is sent as DONE made)
inline std::vector<Settle> SettleAreaEcho(SettleSet* s, const std::string& area, int hasStamp, long long stamp)
{
    std::vector<Settle> out;
    for (SettleSet::iterator it = s->begin(); it != s->end(); )
    {
        Settle& e = it->second;
        if (!area.empty() && e.area == area && e.wrote != 0 && e.echoed == 0 && hasStamp != 0 && stamp >= e.needStamp && stamp > e.priorStamp) e.echoed = 1;
        if (e.area == area && SettleSettled(e) != 0) { out.push_back(e); s->erase(it++); }
        else ++it;
    }
    return out;
}
// T-1363 fold 1 (review 4a / 4b): the grace for a make whose area record went out after the make but is not echoed yet when this
// game's hold ends. The record (RECORD_SEQ, the REST line) goes out before the world server passes the area on, but the changed
// AREAMAP rides the LIVE line and can overtake it on a busy link, so the hold can read ended while the record is still on its way;
// the world server's hand-over waits at most 8 s (areaclaim.h kChargeHandOverMs) for that record, so 10 s covers that wait plus a
// one-second map period and the echo's trip back. Past it with no echo the record was not taken: fault.
const unsigned kSettleFaultGraceMs = 10000u;
// T-1363 fold 1: this game's hold of the make's area as the map says it (mine: MineHeldTS - 1 holds, 0 does not, -1 no fresh map,
// -2 frozen): held clears the clock; first seen not held starts it (nowMs, GetTickCount); not known leaves it as it is
inline void SettleHoldClock(Settle* e, int mine, unsigned nowMs)
{
    if (mine == 1) { e->lostSeen = 0; e->lostMs = 0; }
    else if (mine == 0 && e->lostSeen == 0) { e->lostSeen = 1; e->lostMs = nowMs; }
}
// T-1363 (fold 1): this game's hold of the make's area ended (mine 0; 1 holds, -1 no fresh map, -2 frozen - not known, waits) before a
// record of it written after the make was accepted, AND the map names ANOTHER holder (other: HeldByOtherTS 1), AND either no write of
// the area went out after the make (wrote 0) or kSettleFaultGraceMs passed since the hold was first seen ended with no echo: the row
// goes back as DONE fault (the counted retry, kTriesMax). Nobody holding the area waits (the world close lapses the make, towngen.cpp
// T392Teardown / OwedTick). A make with no area, or one echoed already, never faults here.
inline int SettleFaultDue(const Settle& e, int mine, int other, unsigned nowMs)
{
    if (e.area.empty() || e.echoed != 0 || mine != 0 || other != 1) return 0;
    if (e.wrote == 0) return 1;
    return (e.lostSeen != 0 && (unsigned)(nowMs - e.lostMs) >= kSettleFaultGraceMs) ? 1 : 0;
}
inline int SaveCovers(long noted, long saveReq) { return saveReq > noted ? 1 : 0; }
// SaveIsThisOne: the folder's quick.save was written by the save asked for at requestFt (FILETIMEs, 100 ns units; 2 s of slack),
// not left there by an earlier save of the same folder (a failed save leaves the old file). requestFt 0 = not known: never counts.
inline int SaveIsThisOne(int fileRead, unsigned long long writeFt, unsigned long long requestFt)
{
    return (fileRead != 0 && requestFt != 0 && writeFt + 20000000ULL >= requestFt) ? 1 : 0;
}
// SaveCredit*: a save asked for again to the same folder while the first one is still being written shares that first save's
// finish (one watch row per folder), so the row keeps the FIRST request's number and time; a make between the two requests then
// waits for a later save. refreshed = the row was still waiting; old* = its values (0 = none).
inline long SaveCreditSeq(int refreshed, long oldSeq, long newSeq) { return (refreshed != 0 && oldSeq > 0) ? oldSeq : newSeq; }
inline unsigned long long SaveCreditFt(int refreshed, unsigned long long oldFt, unsigned long long newFt) { return (refreshed != 0 && oldFt != 0) ? oldFt : newFt; }
// SettleKeep: a settling row stays while its world is open; once that world has closed, only while a save asked for after its
// make is still being written (inFlightSeq = the highest request number still being watched, 0 = none) - that save settles it when
// it finishes; otherwise the make is gone with the world and the entry is dropped (the row is made again).
// (for a closed world's make the caller passes the highest request still watched that is not above its closeSeq)
inline int SettleKeep(int closed, long noted, long inFlightSeq) { return closed == 0 ? 1 : SaveCovers(noted, inFlightSeq); }
// SaveSettles: does the finished save asked for as `saveReq` hold this make? It must have been asked for after the make; for a make
// whose world has closed, also no later than the close (a save asked for after the close is of another world)
inline int SaveSettles(const Settle& e, long saveReq)
{
    return (SaveCovers(e.seq, saveReq) != 0 && (e.closed == 0 || saveReq <= e.closeSeq)) ? 1 : 0;
}
// DoneStep: a row whose save has finished is DONE-owed here until the world server's GONE. Sent once per link (sentGen = the link
// it went out on, gen = this one); while it is owed the check-up leaves the row alone. A row absent from a new link's table was
// settled while this game was away: the entry ends.
const int kDoneKeep = 0, kDoneSend = 1, kDoneDrop = 2;
inline int DoneStep(long sentGen, long gen, int inTable)
{
    if (sentGen == gen) return kDoneKeep;
    return inTable != 0 ? kDoneSend : kDoneDrop;
}
// a save asked for as request `saveReq` has finished: the makes it covers are saved; those settled (T-1363: and their area's record
// accepted, SettleSettled) leave the set and are returned (each is sent as DONE made); a saved make still waiting for its echo stays
inline std::vector<Settle> SettleDue(SettleSet* s, long saveReq)
{
    std::vector<Settle> out;
    for (SettleSet::iterator it = s->begin(); it != s->end(); )
    {
        if (SaveSettles(it->second, saveReq) != 0) it->second.saved = 1;
        if (SettleSettled(it->second) != 0) { out.push_back(it->second); s->erase(it++); }
        else ++it;
    }
    return out;
}
// Checkup: the town check-up's action for one item. A row held back here - settling, or DONE-owed - is left alone (no second
// make, no has, no claim); everything else is Commit.
inline int Checkup(int settling, int decide, int found, int has, int stored, int claim)
{
    return settling != 0 ? kActWait : Commit(decide, found, has, stored, claim);
}
// SettleStep: the once-a-second tick for a row this game made (or holds), by the row's claim as seen here
const int kSetNone = 0;      // not settling: KeepClaim decides whether a held row is kept
const int kSetHold = 1;      // settling: the row is kept wherever this game's player goes (never handed back)
const int kSetReclaim = 2;   // settling, made under a claim, and the row reads nobody's (the world-server link dropped and came back): ask for it again
inline int SettleStep(int settling, int held, int claim)
{
    if (settling == 0) return kSetNone;
    return (held != 0 && claim == (int)kClaimNone) ? kSetReclaim : kSetHold;
}

// ---- T-798 (a): WHY A BUILDING'S RESIDENTS CHECK COULD NOT ANSWER (towngen.cpp T392BuildingHasResidents). 1 = has residents,
// 0 = none, a negative code = could not tell, and why. Every one is read again at the building's next check-up; nothing ends a wait
// by time. Commit waits on any negative `has`.
const int kHasListUnread = -1;    // the town's residents list (its head, a link, or an end within kT798ListMax groups) could not be read
const int kHasGroupUnread = -2;   // a group on the list whose home building could not be read
const int kHasKeyless = -3;       // a group made here from a record with no home key, loaded, of the building's template, at the building
const int kHasHandUnread = -4;    // the building's own residents hand could not be read
const int kHasNoBuilding = -5;    // the building was not found in this game's live zones
const int kHasReasons = 5;
inline const char* HasName(int has)
{
    if (has > 0) return "has-residents";
    if (has == 0) return "none";
    if (has == kHasListUnread) return "residents-list-unread";
    if (has == kHasGroupUnread) return "group-home-unread";
    if (has == kHasKeyless) return "keyless-group-here";
    if (has == kHasHandUnread) return "residents-hand-unread";
    if (has == kHasNoBuilding) return "building-not-found";
    return "unread";
}
// HasSlot: the counter of a could-not-tell code (0 .. kHasReasons - 1); -1 for an answer
inline int HasSlot(int has) { return (has < 0 && has >= -kHasReasons) ? -has - 1 : -1; }
// WhyLogStep: the building's wait line is written when its could-not-tell reason differs from the last one written for it
// (`last`, 0 = none written). 1 = write it.
inline int WhyLogStep(int last, int has) { return (has < 0 && has != last) ? 1 : 0; }
// GroupFaultHolds: a group on a town's residents list whose home read has faulted at `run` check-up rounds in a row (a good read
// clears the run) still makes its town's buildings answer "could not tell" while run < bound; past the bound that one group no longer
// holds, so a group that can never be read does not block its town's empty buildings for ever.
const int kGroupFaultBound = 20;
inline int GroupFaultHolds(int run, int bound) { return run < bound ? 1 : 0; }

// ---- T-798 (c): AN EMPTY BUILDING SET ASIDE AGAIN FROM REAL STATE. The whole of the repair's eligibility, read live at the town's
// check-up: this game holds the building's area with its zone live (heldLive 1), Kenshi's town population fills the building and no
// player owns it (populatable 1), its residents check gave a complete answer of none (has 0), no owed row and no set-aside entry
// of this game's names it, no living world record names it as home (recordsHome 0), no notebook note holds it (noteHolds 0), the
// town has no recorded or this-launch loss (townLoss 0 - a town whose people were killed is the town refill's to judge), and the
// repair did not set it aside before this session nor did a re-run give it up (repairedBefore 0).
// kT392RepairOldWorlds 1: every town qualifies, including towns of worlds that never set any work aside. 0: only a town this world
// has set residents aside in before - an owed row of the town in the world server's table, or a set-aside by this game this session
// (towngen.cpp passes it as townAsideBefore).
const int kT392RepairOldWorlds = 1;
inline int T392MayRepairEmpty(int heldLive, int populatable, int has, int owedRow, int entry, int recordsHome, int noteHolds, int townLoss,
                              int repairedBefore, int townAsideBefore, int repairOldWorlds = kT392RepairOldWorlds)
{
    if (heldLive != 1 || populatable != 1 || has != 0) return 0;
    if (owedRow != 0 || entry != 0 || recordsHome != 0 || noteHolds != 0) return 0;
    if (townLoss != 0 || repairedBefore != 0) return 0;
    if (repairOldWorlds == 0 && townAsideBefore == 0) return 0;
    return 1;
}

// ---- T-798 (d): THE WORLD SERVER'S TWO COMPANION FILES, beside owed_people.txt and apart from it (an older world server rewrites
// owed_people.txt with only the v1 lines it parses, so a new field there would be erased).
// owed_done.txt: one "d1 <kind> <key>" line per building whose residents a DONE made / has reported there (DoneKept); an ADD for one
// of them is answered GONE has.
typedef std::set<std::string> DoneSet;   /* TableKey(kind, key) */
inline int DoneKept(unsigned kind, unsigned why) { return (kind == kKindResidents && (why == kWhyMade || why == kWhyHas)) ? 1 : 0; }
inline int AddIsDone(const DoneSet& d, unsigned kind, const std::string& key) { return d.count(TableKey(kind, key)) != 0 ? 1 : 0; }
// REOPEN: THE FILLED MARK LIFTED WHEN THE GAME HOLDING THE AREA SEES THE BUILDING EMPTY. The mark stops a second roll of a building's
// people where a game's live check cannot see the world server's records; without a way to lift it, a building whose people are gone
// stays empty for good. The empty-building repair sends REOPEN (never ADD) for a building its live check found empty; for a building
// on the filled list the world server reads, at that moment: holder = the slot + 1 its area map names as the holder of the building's
// area (0 = nobody), who = the sender's slot + 1; lossKnown = its town loss table was read (0 = on disk and unreadable); losses = the
// town's recorded losses (a town whose people were killed is the town refill's to judge, never reopened); livingHomes = its records
// naming the building as their group's home (-1 = could not be counted). Accepted: the mark is lifted (ReopenApply, written to
// owed_done.txt) and the REOPEN is stored as the ADD it carries - the holder then claims and makes the row like any owed row, and a
// later DONE made marks it filled again. Refused: GONE with the reason (ReopenRefusalWhy); the mark stays. A REOPEN for a building not
// on the filled list is a plain ADD (nothing to lift).
// T-1367 (F2110 / F2115 design a, owner 1905): lived = the world server's 'people lived here' mark of the building (LivedSet): 1 = a
// record naming the building as its group's home was stored (ever, or since its last accepted REOPEN), 0 = none, -1 = could not
// tell (owed_lived.txt on disk and unreadable). A filled building with no mark had its residents rolled and the roll made nobody -
// 'made, came out empty' - which a live check cannot tell from 'never made'; as in single player that roll is used up, so it is
// refused NEVER LIVED and answered GONE has (the game keeps its repaired mark and does not ask again this session). Only a building
// people lived in is judged as before (holder, town losses, living homes), so T-1090's refill of a building whose people left still
// works. Owner 1908: a building filled before this update carries no mark until a record homed there is stored again - with none it
// counts as final (refused).
const int kReopenAccepted = 0, kReopenNotHolder = 1, kReopenTownLoss = 2, kReopenLivingHome = 3, kReopenUnknown = 4, kReopenNeverLived = 5, kReopenVerdicts = 6;
inline int ReopenDecide(int holder, int who, int lossKnown, unsigned losses, int livingHomes, int lived)
{
    if (who <= 0 || holder != who) return kReopenNotHolder;
    if (lived < 0) return kReopenUnknown;
    if (lived == 0) return kReopenNeverLived;
    if (lossKnown == 0) return kReopenUnknown;
    if (losses > 0) return kReopenTownLoss;
    if (livingHomes < 0) return kReopenUnknown;
    if (livingHomes > 0) return kReopenLivingHome;
    return kReopenAccepted;
}
inline const char* ReopenName(int v)
{
    if (v == kReopenAccepted) return "accepted";
    if (v == kReopenNotHolder) return "notHolder";
    if (v == kReopenTownLoss) return "townLoss";
    if (v == kReopenLivingHome) return "livingHome";
    if (v == kReopenUnknown) return "unknown";
    if (v == kReopenNeverLived) return "neverLived";
    return "?";
}
// the GONE reason a refused verdict answers with (0 for accepted: nothing is answered GONE). NEVER LIVED answers has, the existing
// 'already filled' answer: the game keeps its repaired mark (towngen.cpp OwedArrive), so the used-up roll is not asked for again.
inline unsigned ReopenRefusalWhy(int v)
{
    if (v == kReopenAccepted) return 0;
    if (v == kReopenNeverLived) return kWhyHas;
    if (v == kReopenNotHolder) return kWhyReopenNotHolder;
    if (v == kReopenTownLoss) return kWhyReopenTownLoss;
    if (v == kReopenLivingHome) return kWhyReopenLivingHome;
    return kWhyReopenUnknown;
}
// 1 = a GONE reason that answers a refused REOPEN (the game clears its repaired mark, so its next look reads the building again live)
inline int ReopenRefused(unsigned why) { return (why >= kWhyReopenNotHolder && why <= kWhyReopenUnknown) ? 1 : 0; }
// an accepted verdict lifts the building's filled mark: 1 = it was on the list and is gone from it now
inline int ReopenApply(DoneSet* d, unsigned kind, const std::string& key, int verdict)
{
    if (verdict != kReopenAccepted) return 0;
    return d->erase(TableKey(kind, key)) != 0 ? 1 : 0;
}
// T-1367 (F2115 design a): THE 'PEOPLE LIVED HERE' MARKS - building keys (a record's home, the residents row's key; not TableKey) for
// which a record naming the building as its group's home was stored. Kept in owed_lived.txt, one "l1 <key>" line each, rewritten
// whole on change and moved to the old world at a world reset, like owed_done.txt.
// A building's key drifts slightly across a reload (a layout key's x / z tenths), so a mark answers for its building by the exact key
// or a NEAR one - the rule the game's BoxKeyNearKey applies to homes (store.cpp ReHomeTick): the same text up to the key's last '@'
// (record and sector), x and z within poskey::kTwinDrift tenths, the record in either sid form (poskey::SameSpotSameRecord). The exact
// key is the fast path; a near one is looked for only among the marks sharing that text.
typedef std::set<std::string> LivedSet;
// the mark answering for `key`, exact or near: its iterator, or s.end()
inline LivedSet::const_iterator LivedFind(const LivedSet& s, const std::string& key)
{
    const LivedSet::const_iterator ex = s.find(key);
    if (ex != s.end()) return ex;
    const std::string::size_type at2 = key.rfind('@');
    if (at2 == std::string::npos || at2 == 0) return s.end();
    const std::string prefix = key.substr(0, at2 + 1);
    char ws[poskey::kSidRoom]; int wsx = 0, wsy = 0; long wx = 0, wz = 0;
    if (poskey::ParseKeySpot(key.c_str(), ws, (int)sizeof ws, &wsx, &wsy, &wx, &wz) == 0) return s.end();
    for (LivedSet::const_iterator it = s.lower_bound(prefix); it != s.end() && it->compare(0, prefix.size(), prefix) == 0; ++it)
    {
        char hs[poskey::kSidRoom]; int hsx = 0, hsy = 0; long hx = 0, hz = 0;
        if (poskey::ParseKeySpot(it->c_str(), hs, (int)sizeof hs, &hsx, &hsy, &hx, &hz) == 0) continue;
        if (poskey::SameSpotSameRecord(hs, hsx, hsy, hx, hz, ws, wsx, wsy, wx, wz, poskey::kTwinDrift) != 0) return it;
    }
    return s.end();
}
// a stored record's home marks its building: 1 = the mark is new (the file is rewritten); 0 = no home, a gone record, an unwritable
// key, or the building already marked (by this key or a near one)
inline int LivedNote(LivedSet* s, const std::string& home, int gone)
{
    if (gone != 0 || !StrOk(home) || LivedFind(*s, home) != s->end()) return 0;
    s->insert(home);
    return 1;
}
// the mark a REOPEN reads: 1 = marked (exact or near); 0 = not; -1 = not marked here and the file was on disk and unreadable at start
// (could not tell)
inline int LivedRead(const LivedSet& s, const std::string& key, int loadDeferred) { return LivedFind(s, key) != s.end() ? 1 : (loadDeferred != 0 ? -1 : 0); }
// an accepted REOPEN clears the building's mark - every mark answering for its key, exact or near - so a second roll that also makes
// nobody is final. The number of marks cleared (0 = none)
inline int LivedClear(LivedSet* s, const std::string& key, int verdict)
{
    if (verdict != kReopenAccepted) return 0;
    int n = 0;
    for (LivedSet::const_iterator it = LivedFind(*s, key); it != s->end(); it = LivedFind(*s, key)) { s->erase(it); ++n; }
    return n;
}
inline std::string LivedLineOf(const std::string& key) { return StrOk(key) ? "l1\t" + key + "\n" : std::string(); }
// a REOPEN whose mark was lifted but whose row could not be stored (the sender's table is full): the mark goes back, because the
// sender then makes the people itself and no row will ever report the building done. 1 = the mark was put back
inline int ReopenUndoOnFull(DoneSet* d, unsigned kind, const std::string& key, int lifted, int addResult)
{
    if (lifted == 0 || addResult != kAddFull) return 0;
    return d->insert(TableKey(kind, key)).second ? 1 : 0;
}
inline void LineFields(const std::string& line0, std::vector<std::string>* f)
{
    std::string line = line0;
    while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == '\n')) line.erase(line.size() - 1);
    f->clear();
    size_t at = 0;
    for (;;) { const size_t tab = line.find('\t', at); if (tab == std::string::npos) { f->push_back(line.substr(at)); break; } f->push_back(line.substr(at, tab - at)); at = tab + 1; }
}
inline std::string DoneLineOf(const std::string& tableKey)
{
    if (tableKey.size() < 3 || tableKey[1] != '|') return std::string();
    const unsigned kind = tableKey[0] == 'b' ? kKindBar : kKindResidents;
    char b[32]; _snprintf(b, 31, "d1\t%u\t", kind); b[31] = 0;
    return std::string(b) + tableKey.substr(2) + "\n";
}
// 1 = a building was read into the set, 0 = not a usable d1 line
inline int ParseDoneLine(const std::string& line, DoneSet* d)
{
    std::vector<std::string> f; LineFields(line, &f);
    if (f.size() != 3 || f[0] != "d1") return 0;
    char* e = 0;
    const unsigned long kind = std::strtoul(f[1].c_str(), &e, 10); if (e == f[1].c_str() || *e != 0) return 0;
    if (!KindOk((unsigned)kind) || !StrOk(f[2])) return 0;
    d->insert(TableKey((unsigned)kind, f[2]));
    return 1;
}
// T-1367: 1 = a 'people lived here' mark was read into the set, 0 = not a usable l1 line
inline int ParseLivedLine(const std::string& line, LivedSet* s)
{
    std::vector<std::string> f; LineFields(line, &f);
    if (f.size() != 2 || f[0] != "l1" || !StrOk(f[1])) return 0;
    s->insert(f[1]);
    return 1;
}
// owed_meta.txt: one "m1 <kind> <key> <adder> <gones> <faults> <empties> <seconds of retry spacing left>" line per row - what
// owed_people.txt does not carry. Read after the rows; a line for no row is ignored.
inline std::string MetaLine(const Row& r, double now)
{
    double left = r.retryAt - now;
    if (left < 0.0) left = 0.0;
    if (left > kRetrySpacingSec) left = kRetrySpacingSec;
    char b[128]; _snprintf(b, 127, "m1\t%u\t", r.kind); b[127] = 0;
    std::string s = std::string(b) + r.key;
    _snprintf(b, 127, "\t%d\t%d\t%d\t%d\t%.0f\n", r.adder, r.gones, r.faults, r.empties, left); b[127] = 0;
    return s + b;
}
// 1 = the row's counts were set; 0 = not a usable m1 line, or no such row in the table
inline int ParseMetaLine(const std::string& line, Table* t, double now)
{
    std::vector<std::string> f; LineFields(line, &f);
    if (f.size() != 8 || f[0] != "m1") return 0;
    char* e = 0;
    const unsigned long kind = std::strtoul(f[1].c_str(), &e, 10); if (e == f[1].c_str() || *e != 0 || !KindOk((unsigned)kind)) return 0;
    const Table::iterator it = t->find(TableKey((unsigned)kind, f[2]));
    if (it == t->end()) return 0;
    long v[4];
    for (int i = 0; i < 4; ++i) { v[i] = std::strtol(f[3 + i].c_str(), &e, 10); if (e == f[3 + i].c_str() || *e != 0 || v[i] < 0) return 0; }
    if (v[1] >= kTriesMax || v[2] >= kTriesMax || v[3] >= kTriesMax) return 0;
    double left = std::strtod(f[7].c_str(), &e); if (e == f[7].c_str() || *e != 0 || left < 0.0) return 0;
    if (left > kRetrySpacingSec) left = kRetrySpacingSec;
    it->second.adder = (int)v[0]; it->second.gones = (int)v[1]; it->second.faults = (int)v[2]; it->second.empties = (int)v[3];
    it->second.retryAt = left > 0.0 ? now + left : 0.0;
    return 1;
}

// --owed-seed-key (TEST ONLY, the world server): the building-key substrings it names, '+' between them (a key holds commas); an
// empty piece is dropped. SeedKeyMatches: 1 = --owed-seed-filled may seed this key - it holds one of the substrings, or none were given.
inline std::vector<std::string> SeedKeyList(const std::string& arg)
{
    std::vector<std::string> v;
    size_t a = 0;
    for (;;)
    {
        const size_t c = arg.find('+', a);
        const std::string p = arg.substr(a, c == std::string::npos ? std::string::npos : c - a);
        if (!p.empty()) v.push_back(p);
        if (c == std::string::npos) break;
        a = c + 1;
    }
    return v;
}
inline int SeedKeyMatches(const std::vector<std::string>& subs, const std::string& key)
{
    if (subs.empty()) return 1;
    for (size_t i = 0; i < subs.size(); ++i) if (key.find(subs[i]) != std::string::npos) return 1;
    return 0;
}

}   // namespace owedpop

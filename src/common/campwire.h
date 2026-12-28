/* src/common/campwire.h - ONE LIST OF THE WORLD'S BANDIT CAMPS AND ANIMAL DENS, KEPT BY THE WORLD SERVER (message 93 CAMP, T-929
 * design B). Pure: the world server (src/coop-store/store_main.cpp) and the offline suite (src/coop-test) compile this same header.
 *
 * WHY. Every 2 s the engine's camp spawner (1.0.65 0x8F8370 -> 0x8F6440) picks, for a region under its camp limit, a camp kind
 * (0x57F880, the region's "nests" list) and a random spot (0x8F5480 -> 0x8F4200) and builds the camp (0x582970). Each game draws
 * alone, so each game had its own camps (05-findings "Each game invents its own bandit camps", run T1852). The world's camps are
 * one list here instead: a game PROPOSES the camp its spawner drew, the world server takes it once, and every game builds the same
 * camp at the same spot (the engine's furniture step reseeds from the camp's position, so the same kind + spot gives the same fires,
 * bedrolls and loot).
 *
 * WHAT IS STORED. One record per camp: key = "<kind sid>@<x>,<z>" (CampKey - the spot rounded to whole units, the town-version key
 * form), the kind's sid, the exact spot (the three floats' bits), the region key (the sid of the region's world data, whose camp
 * limit counts the camp) and that limit as the proposer read it, the camp faction's sid and the slot of the game that proposed it.
 *
 * THE LIST EXISTS OR NOT. camps.txt absent = the world has no camp list yet: the first game to say so publishes all its camps as
 * the list (SEED, owner 1376); once taken, the list exists (an empty list is still a list) and every game's camps are made to
 * match it (CampListDiff). camps.txt on disk but unreadable = every write is refused this session (nothing is written over it).
 *
 * WIRE: u8 op, three zero bytes, then by op (a string is u32 length + bytes, <= kCampStrMax, no tab / CR / LF / NUL; a record is
 * str key, str kind, str region, str fac, u32 xbits, u32 ybits, u32 zbits, u32 regionCap, i32 slot). Nothing may follow.
 *   up   1 PROPOSE   record (slot ignored) - the camp this game's spawner drew; nothing is built until the answer
 *   down 2 STORED    record - a stored camp: inside a list (BEGIN..END), an accepted proposal (to every game whose feed is on and
 *                    ALWAYS to its proposer - the proposer's "accepted"), or the stored camp a refused duplicate collided with
 *   down 3 REFUSED   u32 reason, record (the proposal) - to the proposer only (kCampDuplicate is followed by the stored record);
 *                    also the answer to a CAMP message that could not be read (kCampBad, key "?" - the game ends every waiting
 *                    proposal), to a GONE while camps.txt is unreadable (kCampUnreadable, the GONE's key) and to a PROPOSE from a
 *                    connection with no player slot (kCampNotAdmitted, the proposal)
 *   down 4 BEGIN     u32 count, u32 state - the whole list follows (count STORED); state kListNone = no list yet (a SEED is due),
 *                    kListHere = the list, kListUnreadable = camps.txt could not be read this session (a game keeps its own camps)
 *   down 5 END       u32 count - the whole list is here (count = the BEGIN's)
 *   up   6 SEED      record - one camp of this game's save, while the world has no list
 *   up   7 SEED_END  u32 count - this game's seed is whole (count = the SEED records sent since its last SEED_END)
 *   down 8 SEEDED    u32 taken, u32 count - the answer to a SEED_END; then the whole list follows (to every game if taken)
 *   up   9 GONE      str key - the camp is gone from the world (reported by the game running its area)
 *   down 10 REMOVED  str key - to every game whose feed is on and always to the reporter (an unknown key: to the reporter alone)
 *   up   11 NOT_BUILT u32 reason, str key - a game cannot build a stored camp: the engine refused it, or the game has no such kind (a camp
 *                    whose region is not loaded there, or full there, only waits and sends nothing); counted and logged, nothing changes
 * FILE (world folder camps.txt): first line "camps\tv1", then "c1\t<key>\t<kind>\t<region>\t<fac>\t<xbits>\t<ybits>\t<zbits>\t<cap>\t<slot>"
 * one line per camp (bits in hex). */
#ifndef COOP_COMMON_CAMPWIRE_H
#define COOP_COMMON_CAMPWIRE_H

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace campl {

const unsigned int kMsgCamp = 93u;      /* 28-93, 94 (T-1167's TRADE), 95 (T-1383's WORLD_START), 97-103 are taken on the world-server link; 96-103 are admincmd's reserve */
const unsigned int kProtocol = 232u;    /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries CAMP */


const char* const kCampFile = "camps.txt";

enum { kOpPropose = 1, kOpStored = 2, kOpRefused = 3, kOpBegin = 4, kOpEnd = 5, kOpSeed = 6, kOpSeedEnd = 7, kOpSeeded = 8,
       kOpGone = 9, kOpRemoved = 10, kOpNotBuilt = 11 };
/* the world server's answer to a PROPOSE */
enum { kCampAccept = 0, kCampDuplicate = 1, kCampRegionFull = 2, kCampBad = 3, kCampUnreadable = 4, kCampNoList = 5, kCampTooSoon = 6, kCampNotAdmitted = 7, kCampVerdicts = 8 };
/* a BEGIN's list state */
enum { kListNone = 0, kListHere = 1, kListUnreadable = 2 };
/* a game's NOT_BUILT reason */
enum { kNbNoKind = 1, kNbNoFaction = 2, kNbEngineRefused = 3, kNbNotHooked = 4 };
const size_t kCampStrMax = 512;
const unsigned int kCampSeedMax = 4096;
/* THE ENGINE'S OWN RATE. The spawner is WORLD-WIDE (0x8F6440 walks every region of its table, loaded or not - decomp_8f6440) and
   builds at most ONE camp per pass (it returns after a build), one pass every 2 s (0x8F8370's timer, decomp_8f8370). So a single
   player's world gains at most one camp per 2 s. With several games each proposing on its own pass, the world server takes at most
   one camp per kCampPeriodUs whatever the number of games - the single-player rate - and refuses the rest (kCampTooSoon); a refused
   game's spawner draws again on a later pass. */
const long long kCampPeriodUs = 2000000;   /* the most SEED records one game may send before its SEED_END */

struct Camp
{
    std::string key, kind, region, fac;
    float x, y, z;
    unsigned int regionCap;
    int slot;
    Camp() : x(0), y(0), z(0), regionCap(0), slot(-1) {}
};
struct CampMsg
{
    unsigned int op, reason, count, flag;
    Camp rec;
    std::string key;
    CampMsg() : op(0), reason(0), count(0), flag(0) {}
};

inline unsigned int FloatBits(float f) { unsigned int u = 0; std::memcpy(&u, &f, 4); return u; }
inline float BitsFloat(unsigned int u) { float f = 0; std::memcpy(&f, &u, 4); return f; }

/* THE CAMP KEY: the kind + the spot rounded to whole units - the same text on every game for the same camp, because every game builds
   the camp at the record's exact spot. It replaces "a camp of that kind" (the kind's name), which matched any camp of the kind. */
inline std::string CampKey(const std::string& kind, float x, float z)
{
    char b[48];
    _snprintf(b, sizeof(b) - 1, "@%d,%d", (int)std::floor(x + 0.5f), (int)std::floor(z + 0.5f)); b[sizeof(b) - 1] = 0;
    return kind + b;
}

inline bool CampCleanStr(const std::string& s)
{
    if (s.size() > kCampStrMax) return false;
    for (size_t i = 0; i < s.size(); ++i) if (s[i] == '\t' || s[i] == '\r' || s[i] == '\n' || s[i] == 0) return false;
    return true;
}
/* A record any game may hold: a kind, a region, a finite spot that is not the engine's "no spot" (0,0,0), a limit, and the key that
   kind and spot make. */
inline bool CampValid(const Camp& c)
{
    if (c.kind.empty() || c.region.empty() || !CampCleanStr(c.kind) || !CampCleanStr(c.region) || !CampCleanStr(c.fac)) return false;
    const float v[3] = { c.x, c.y, c.z };
    for (int i = 0; i < 3; ++i) if (!(v[i] > -1.0e7f && v[i] < 1.0e7f)) return false;
    if (c.x == 0.0f && c.y == 0.0f && c.z == 0.0f) return false;
    if (c.regionCap == 0) return false;
    return c.key == CampKey(c.kind, c.x, c.z);
}

inline void CampPut32(std::vector<char>* b, unsigned int v) { for (int i = 0; i < 4; ++i) b->push_back((char)((v >> (8 * i)) & 0xFFu)); }
inline unsigned int CampGet32(const char* p)
{
    return (unsigned int)(unsigned char)p[0] | ((unsigned int)(unsigned char)p[1] << 8) | ((unsigned int)(unsigned char)p[2] << 16) | ((unsigned int)(unsigned char)p[3] << 24);
}
inline void CampPutStr(std::vector<char>* b, const std::string& s) { CampPut32(b, (unsigned int)s.size()); b->insert(b->end(), s.begin(), s.end()); }
inline bool CampGetStr(const char* p, size_t n, size_t* at, std::string* out)
{
    if (n < *at + 4) return false;
    const unsigned int len = CampGet32(p + *at);
    if (len > kCampStrMax || n < *at + 4 + len) return false;
    out->assign(p + *at + 4, len);
    *at += 4 + len;
    return CampCleanStr(*out);
}
inline void CampPutRec(std::vector<char>* b, const Camp& c)
{
    CampPutStr(b, c.key); CampPutStr(b, c.kind); CampPutStr(b, c.region); CampPutStr(b, c.fac);
    CampPut32(b, FloatBits(c.x)); CampPut32(b, FloatBits(c.y)); CampPut32(b, FloatBits(c.z)); CampPut32(b, c.regionCap); CampPut32(b, (unsigned int)c.slot);
}
inline bool CampGetRec(const char* p, size_t n, size_t* at, Camp* c)
{
    Camp t;
    if (!CampGetStr(p, n, at, &t.key) || !CampGetStr(p, n, at, &t.kind) || !CampGetStr(p, n, at, &t.region) || !CampGetStr(p, n, at, &t.fac)) return false;
    if (n < *at + 20) return false;
    t.x = BitsFloat(CampGet32(p + *at)); t.y = BitsFloat(CampGet32(p + *at + 4)); t.z = BitsFloat(CampGet32(p + *at + 8));
    t.regionCap = CampGet32(p + *at + 12); t.slot = (int)CampGet32(p + *at + 16);
    *at += 20;
    *c = t;
    return true;
}

/* An encode that refuses appends nothing. Which fields an op carries is the table in the header comment. */
inline bool CampEncode(std::vector<char>* b, const CampMsg& m)
{
    std::vector<char> o;
    o.push_back((char)m.op); o.push_back(0); o.push_back(0); o.push_back(0);
    switch (m.op)
    {
    case kOpPropose: case kOpStored: case kOpSeed:
        if (!CampValid(m.rec)) return false;
        CampPutRec(&o, m.rec); break;
    case kOpRefused:
        if (m.rec.key.empty() || !CampCleanStr(m.rec.key) || !CampCleanStr(m.rec.kind) || !CampCleanStr(m.rec.region) || !CampCleanStr(m.rec.fac)) return false;
        CampPut32(&o, m.reason); CampPutRec(&o, m.rec); break;
    case kOpBegin: CampPut32(&o, m.count); CampPut32(&o, m.flag); break;
    case kOpEnd: case kOpSeedEnd: CampPut32(&o, m.count); break;
    case kOpSeeded: CampPut32(&o, m.flag); CampPut32(&o, m.count); break;
    case kOpGone: case kOpRemoved:
        if (m.key.empty() || !CampCleanStr(m.key)) return false;
        CampPutStr(&o, m.key); break;
    case kOpNotBuilt:
        if (m.key.empty() || !CampCleanStr(m.key)) return false;
        CampPut32(&o, m.reason); CampPutStr(&o, m.key); break;
    default: return false;
    }
    b->insert(b->end(), o.begin(), o.end());
    return true;
}
inline bool CampDecode(const char* p, size_t n, CampMsg* m)
{
    if (p == 0 || n < 4 || p[1] != 0 || p[2] != 0 || p[3] != 0) return false;
    CampMsg t; t.op = (unsigned int)(unsigned char)p[0];
    size_t at = 4;
    switch (t.op)
    {
    case kOpPropose: case kOpStored: case kOpSeed:
        if (!CampGetRec(p, n, &at, &t.rec) || !CampValid(t.rec)) return false; break;
    case kOpRefused:
        if (n < at + 4) return false;
        t.reason = CampGet32(p + at); at += 4;
        if (!CampGetRec(p, n, &at, &t.rec) || t.rec.key.empty()) return false; break;
    case kOpBegin:
        if (n < at + 8) return false;
        t.count = CampGet32(p + at); t.flag = CampGet32(p + at + 4); at += 8;
        if (t.flag > (unsigned int)kListUnreadable) return false; break;
    case kOpEnd: case kOpSeedEnd:
        if (n < at + 4) return false;
        t.count = CampGet32(p + at); at += 4; break;
    case kOpSeeded:
        if (n < at + 8) return false;
        t.flag = CampGet32(p + at); t.count = CampGet32(p + at + 4); at += 8;
        if (t.flag > 1) return false; break;
    case kOpGone: case kOpRemoved:
        if (!CampGetStr(p, n, &at, &t.key) || t.key.empty()) return false; break;
    case kOpNotBuilt:
        if (n < at + 4) return false;
        t.reason = CampGet32(p + at); at += 4;
        if (!CampGetStr(p, n, &at, &t.key) || t.key.empty()) return false; break;
    default: return false;
    }
    if (at != n) return false;
    *m = t;
    return true;
}

/* How many stored camps a region already holds. */
inline unsigned int CampRegionCount(const std::map<std::string, Camp>& list, const std::string& region)
{
    unsigned int n = 0;
    for (std::map<std::string, Camp>::const_iterator it = list.begin(); it != list.end(); ++it) if (it->second.region == region) ++n;
    return n;
}
/* The region's limit a PROPOSE or a SEED record is judged by: the larger of its own reading and every stored camp's of that region. */
inline unsigned int CampRegionCapOf(const std::map<std::string, Camp>& list, const std::string& region, unsigned int proposed)
{
    unsigned int cap = proposed;
    for (std::map<std::string, Camp>::const_iterator it = list.begin(); it != list.end(); ++it) if (it->second.region == region && it->second.regionCap > cap) cap = it->second.regionCap;
    return cap;
}
/* THE WORLD SERVER'S ANSWER TO A PROPOSE (live reads at the moment it is taken): an unreadable camps.txt refuses everything; a record
   that is not valid is refused; a key already stored is a duplicate (the stored camp is sent back); a region whose stored camps
   already reach its limit is full (the limit is the larger of the stored camps' and the proposal's own reading of it - the region's
   world data is the same on every game, so both are the same number); a world with no list yet takes no proposal (its SEED comes
   first - owner 1376 - else one proposal would become the whole list and every joiner's camps would be removed); else it is taken. */
inline int CampDecide(int listUnreadable, int hasList, int valid, int haveKey, unsigned int regionCount, unsigned int regionCap)
{
    if (listUnreadable) return kCampUnreadable;
    if (!hasList) return kCampNoList;
    if (!valid) return kCampBad;
    if (haveKey) return kCampDuplicate;
    if (regionCount >= regionCap) return kCampRegionFull;
    return kCampAccept;
}
/* The rate rule, judged after CampDecide accepted: the last camp taken (by a PROPOSE - a SEED is the save's camps, not new ones) was
   at least kCampPeriodUs ago on the world server's monotonic clock, or none was taken since it started. */
inline int CampRateOk(int haveLast, long long lastUs, long long nowUs) { return (!haveLast || nowUs - lastUs >= kCampPeriodUs) ? 1 : 0; }
inline int CampDecideIn(const std::map<std::string, Camp>& list, int listUnreadable, int hasList, const Camp& c)
{
    const int valid = CampValid(c) ? 1 : 0;
    return CampDecide(listUnreadable, hasList, valid, list.find(c.key) != list.end() ? 1 : 0, valid ? CampRegionCount(list, c.region) : 0u, CampRegionCapOf(list, c.region, c.regionCap));
}
/* Who gets a stored camp or a removal: its proposer / reporter always (that is its answer), every other connected game whose record feed
   is on (a game whose feed is off gets the whole list with its feed's first page or before its first index page). */
inline int CampForwardTo(int connected, int isSender, int feedOn) { return (connected && (isSender || feedOn)) ? 1 : 0; }

/* OWNER 1376 - THE SEED. Taken only while the world has no list (camps.txt absent and readable), from a game whose SEED records since
   its last SEED_END number exactly the count it closes with, and not past kCampSeedMax. A refused seed changes nothing: the seeder is
   sent the list as it stands, like any joiner. The first whole seed wins; a second game's seed is refused because a list now exists. */
inline int CampSeedTake(int hasList, int listUnreadable, unsigned int received, unsigned int declared, int overflowed)
{
    return (!hasList && !listUnreadable && !overflowed && received == declared && declared <= kCampSeedMax) ? 1 : 0;
}
/* The seed's records as the list: invalid ones are dropped, a repeated key keeps its first record, and a region keeps no more than its
   own limit (the save already obeyed it - this only guards the list against a malformed seed). Each dropped record goes to *dropped
   with the reason CampDecideIn gave (the world server logs them). */
struct CampDropped { Camp rec; int why; };
inline std::map<std::string, Camp> CampSeedList(const std::vector<Camp>& seed, int slot, std::vector<CampDropped>* dropped = 0)
{
    std::map<std::string, Camp> out;
    if (dropped != 0) dropped->clear();
    for (size_t i = 0; i < seed.size(); ++i)
    {
        Camp c = seed[i]; c.slot = slot;
        const int v = CampDecideIn(out, 0, 1, c);
        if (v == kCampAccept) out[c.key] = c;
        else if (dropped != 0) { CampDropped d; d.rec = c; d.why = v; dropped->push_back(d); }
    }
    return out;
}

/* OWNER 1376 - A GAME'S CAMPS MADE TO MATCH THE LIST, once the whole list is here: a camp of the list this game does not have is built,
   a camp this game has that the list does not hold is removed. Keys only - the camp key names the same camp on every game. */
inline void CampListDiff(const std::set<std::string>& listKeys, const std::set<std::string>& liveKeys, std::vector<std::string>* toBuild, std::vector<std::string>* toRemove)
{
    toBuild->clear(); toRemove->clear();
    for (std::set<std::string>::const_iterator it = listKeys.begin(); it != listKeys.end(); ++it) if (liveKeys.find(*it) == liveKeys.end()) toBuild->push_back(*it);
    for (std::set<std::string>::const_iterator it = liveKeys.begin(); it != liveKeys.end(); ++it) if (listKeys.find(*it) == listKeys.end()) toRemove->push_back(*it);
}
/* A GONE (the camp left the world): taken only from the game the area map names as the holder of the camp's area (holderSlot = that
   slot, -1 = nobody holds it - then nobody may remove it, and it waits for its area's next holder); an unknown key is already gone. A
   refused GONE is answered with the stored record (the camp stands), an unknown one with REMOVED to the reporter alone. */
enum { kGoneRemove = 0, kGoneUnknown = 1, kGoneNotHolder = 2, kGoneUnreadable = 3 };
inline int CampGoneDecide(int listUnreadable, int have, int holderSlot, int reporterSlot)
{
    if (listUnreadable) return kGoneUnreadable;
    if (!have) return kGoneUnknown;
    return (holderSlot >= 0 && holderSlot == reporterSlot) ? kGoneRemove : kGoneNotHolder;
}
/* A GAME'S PROPOSAL GATE: a game proposes only once the whole list is here, while NONE of its proposals waits for an answer (the engine
   builds one camp per pass, so a game has one proposal out at a time - its spawner's walk stops at the first one), and while the world
   server has not answered "region full" for the region since the region's last removal. The answer (STORED of the key, REFUSED) or the link
   going down ends the wait; the engine's spawner asks again on its own 2 s pass. */
inline int CampMayPropose(int listComplete, int waiting, int regionFullMark) { return (listComplete && !waiting && !regionFullMark) ? 1 : 0; }

/* camps.txt */
inline const char* CampFileHeader() { return "camps\tv1"; }
inline std::string CampFileLine(const Camp& c)
{
    char n[96];
    _snprintf(n, sizeof(n) - 1, "\t%08X\t%08X\t%08X\t%u\t%d", FloatBits(c.x), FloatBits(c.y), FloatBits(c.z), c.regionCap, c.slot); n[sizeof(n) - 1] = 0;
    return "c1\t" + c.key + "\t" + c.kind + "\t" + c.region + "\t" + c.fac + n;
}
inline bool CampHexBits(const std::string& s, unsigned int* out)
{
    if (s.size() != 8) return false;
    for (size_t i = 0; i < 8; ++i) { const char ch = s[i]; if (!((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F') || (ch >= 'a' && ch <= 'f'))) return false; }
    *out = (unsigned int)strtoul(s.c_str(), 0, 16);
    return true;
}
inline bool CampParseLine(const std::string& lineIn, Camp* out)
{
    std::string line = lineIn;
    if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
    std::vector<std::string> f; size_t at = 0;
    for (;;) { const size_t t = line.find('\t', at); if (t == std::string::npos) { f.push_back(line.substr(at)); break; } f.push_back(line.substr(at, t - at)); at = t + 1; }
    if (f.size() != 10 || f[0] != "c1" || f[8].empty() || f[9].empty()) return false;
    for (size_t i = 0; i < f[8].size(); ++i) if (f[8][i] < '0' || f[8][i] > '9') return false;
    Camp c; c.key = f[1]; c.kind = f[2]; c.region = f[3]; c.fac = f[4];
    unsigned int xb = 0, yb = 0, zb = 0;
    if (!CampHexBits(f[5], &xb) || !CampHexBits(f[6], &yb) || !CampHexBits(f[7], &zb)) return false;
    c.x = BitsFloat(xb); c.y = BitsFloat(yb); c.z = BitsFloat(zb);
    c.regionCap = (unsigned int)strtoul(f[8].c_str(), 0, 10); c.slot = atoi(f[9].c_str());
    if (!CampValid(c)) return false;
    *out = c;
    return true;
}
/* The file's text as a list: false when the first line is not the header (then the file is treated as unreadable - never written over). */
inline bool CampParseFile(const std::string& text, std::map<std::string, Camp>* out, long long* bad)
{
    out->clear(); *bad = 0;
    size_t at = 0; bool first = true;
    while (at <= text.size())
    {
        size_t e = text.find('\n', at); if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at);
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        at = e + 1;
        if (first) { if (line != CampFileHeader()) return false; first = false; continue; }
        if (line.empty()) { if (e == text.size()) break; continue; }
        Camp c; if (CampParseLine(line, &c)) (*out)[c.key] = c; else ++*bad;
        if (e == text.size()) break;
    }
    return !first;
}
inline std::string CampFileText(const std::map<std::string, Camp>& list)
{
    std::string body = std::string(CampFileHeader()) + "\n";
    for (std::map<std::string, Camp>::const_iterator it = list.begin(); it != list.end(); ++it) body += CampFileLine(it->second) + "\n";
    return body;
}

}   // namespace campl

#endif   // COOP_COMMON_CAMPWIRE_H

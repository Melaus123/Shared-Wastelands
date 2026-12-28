#pragma once
/* src/common/raidrollrec.h - THE STAND-IN RAID ROLLER'S MEMORY FOR ONE OFFLINE OWNER AS ONE WORLD-SERVER RECORD (T-1497 fix 2,
 * H-T1497-rollermemory, F2212 A+), modelled on towntime.h (one town's clock) and shoprec.h.
 *
 * The stand-in raid roller (towngen.cpp, T-1122) rolls raids for an OFFLINE teammate's base from the game of a teammate. Its roll
 * timer and the repeat stamps of the raid kinds were kept only in that game's memory, keyed by object address: after every restart
 * and on every hand-over of the base's area to another game they were empty - every faction due at once, no repeat limit. They are
 * now one record per (raiding faction, owner) on the world server, read and written by whichever teammate's game rolls.
 *
 * One record per (raiding faction, owner), id `raidroll.<owner slot>.<faction sid>`: the owner's slot (the world binds a profile to
 * one slot for good - profiles.h: a deleted profile's slot is retired, never handed to another profile) and the raiding faction's
 * game-data string id (GameData stringID, stable across sessions). No session id is in it. The record's bytes (the `.platoon` file
 * on the world server, message 28 RECORD on the wire, sent at position 0,0,0 so the world server places it in no area and forwards
 * it to every game - aoi.h AreaOfPos, aoifilter.h ForwardDecide kWhyNoArea), little-endian:
 *
 *   u32 marker 'RRM1' | u32 format (kRrFormat) | u32 generation | i32 writer slot | i32 owner slot | u32 length + faction sid
 *   (1..kRrSidMax bytes, no control byte) | f64 next (the in-game hour this faction's next roll for this owner is due) | u32 n
 *   (0..kRrKindsMax) | n x { u32 length + a campaign kind's string id (its GameData stringID, each once) | f64 stamp (the in-game
 *   hour of this owner's last raid of that kind; 0.0 = never, as the engine's own unset stamp) }. Nothing follows.
 *
 * A record that is cut short, carries an unknown marker or format, a slot out of range, a bad sid or kind id, a repeated kind id, an
 * hour that is not a finite number in [0, kRrHoursMax], or bytes after the last field DECODES TO REFUSED.
 *
 * THE WORLD SERVER'S RULE (RaidRollJudgeWrite): the writer is the record's OWNER'S own game, or a game whose player is on the owner's
 * team (the world server's own team table, teams.txt - store_main.cpp g_team); the record names that game as its writer; a write
 * carries a generation above the stored one (the very same bytes at the stored generation are a harmless repeat, nothing is written);
 * the record's own owner slot and faction sid make its id; a raid roller record is never removed by a game. A refused write is
 * answered with boxrec.h's BOX_REFUSE message and reasons, and a write refused as older or at the stored generation is also answered
 * with the stored record.
 *
 * THE GAME'S RULE (RrStep, RrStaggerNext, RrNextRecord): the roller acts for an owner only once the world server's records are in.
 *   - no record known: next = now + a random draw in [0, kRrPeriodHours) - a stagger, not due at once - written;
 *   - next more than one period ahead of now (the world's clock went back): next = now + kRrPeriodHours, written;
 *   - now past next by MORE than one whole period (missed periods while nobody rolled): next = now + a random draw in
 *     [0, kRrPeriodHours), no roll, written - one staggered roll later, never a burst;
 *   - otherwise now past next: DUE - the timer to now + kRrPeriodHours before the busy test (as the engine's decomp_9ca440:180-185);
 *     busy: that one write, no roll; else the write is a CLAIM and the roll is made only once the world server accepted it (review
 *     fold 2: one roll per period per (owner, faction) across games), the stamps it moved written in a second write;
 *   - else: wait.
 *   - this game's write is kept apart from the last record the world server accepted (RrKeep, towntime.h TtKeep). Review fold 1: a
 *     refused, unanswered or unsent write is KEPT as a floor (never back to an accepted next already past - that re-rolled every round
 *     trip) and written again above the stored generation; a stored record arriving later replaces it only when its next is not
 *     earlier; a writer / not-writer refusal holds the game until a record arrives, the team table changes, a new link or 60 s pass;
 *     an older / same-generation refusal is written again, any other refusal stops the record's writes; a stale refusal is ignored;
 *   - only a game that covers one of the owner's bases now (owner rule 1577 c: it holds the base's area and a team member is within
 *     2500) steps or writes (RrGate) - the timer is shared, so a far teammate's game must not move it.
 *   - DELIBERATE DEPARTURE: the clock-back test allows one period + kRrClockBackSlack (1 h) ahead of now, not one period exactly, so a
 *     next written a moment ago (now + period) by a game whose clock ran slightly ahead is not taken as the clock going back.
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "boxrec.h"   /* the byte helpers and the refusal reasons the raid roller record shares */

namespace raidrollrec {

const unsigned int kProtocol = 232;            /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries raid roller records */

const unsigned int kRrMarker = 0x314D5252u;    /* 'R','R','M','1' little-endian */
const unsigned int kRrFormat = 1u;
const unsigned int kRrSidMax = 96u;
const unsigned int kRrKindsMax = 64u;
const unsigned int kRrMaxBytes = 16384u;
const double kRrHoursMax = 1e9;
const double kRrPeriodHours = 6.0;             /* raidroll.h kRollHours: the engine's war-manager interval */
const double kRrClockBackSlack = 1.0;          /* a next more than one period + this ahead of now = the world's clock went back */

/* decode results: anything but kRrOk is a refused record */
const int kRrOk = 0, kRrShort = 1, kRrBadMarker = 2, kRrBadFormat = 3, kRrBadRecord = 4, kRrTrailing = 5, kRrTooBig = 6;

struct RrKindStamp
{
    std::string kind;    /* the campaign kind's string id */
    double stamp;        /* the in-game hour of this owner's last raid of that kind; 0.0 = never */
    RrKindStamp() : stamp(0.0) {}
};
struct RaidRollRec
{
    unsigned int generation;
    int writerSlot;
    int ownerSlot;
    std::string faction;             /* the raiding faction's string id */
    double next;
    std::vector<RrKindStamp> kinds;
    RaidRollRec() : generation(0), writerSlot(0), ownerSlot(0), next(0.0) {}
};

/* ---- the id ---- */
inline bool RrSidOk(const std::string& s)
{
    if (s.empty() || s.size() > kRrSidMax) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7F) return false;
    return true;
}
/* "" when the slot or the sid is not valid */
inline std::string MakeRaidRollId(int ownerSlot, const std::string& factionSid)
{
    if (!coopbrec::BrSlotOk(ownerSlot) || !RrSidOk(factionSid)) return std::string();
    char b[32];
    std::sprintf(b, "raidroll.%d.", ownerSlot);
    return std::string(b) + factionSid;
}
/* any spelling of the prefix counts (file names ignore case); only the spelling MakeRaidRollId makes parses */
inline bool IsRaidRollId(const std::string& id)
{
    static const char kPrefix[] = "raidroll.";
    if (id.size() < 9) return false;
    for (size_t i = 0; i < 9; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
/* 1 = exactly a spelling MakeRaidRollId makes (its owner slot and faction sid into the pointers that are not 0); 0 = not one */
inline int RaidRollIdParse(const std::string& id, int* ownerSlot, std::string* factionSid)
{
    if (id.size() < 9 || id.compare(0, 9, "raidroll.") != 0) return 0;
    size_t at = 9;
    const size_t s = at;
    long n = 0;
    while (at < id.size() && id[at] >= '0' && id[at] <= '9' && at - s < 5) { n = n * 10 + (id[at] - '0'); ++at; }
    if (at == s || at >= id.size() || id[at] != '.') return 0;
    ++at;
    const std::string rest = id.substr(at);
    if (n > (long)coopbrec::kBrMaxSlot || MakeRaidRollId((int)n, rest) != id) return 0;   /* no leading zero, slot in range, sid valid */
    if (ownerSlot) *ownerSlot = (int)n;
    if (factionSid) *factionSid = rest;
    return 1;
}

/* ---- the kinds' stamps ---- */
inline int RrKindAt(const std::vector<RrKindStamp>& l, const std::string& kind)
{
    for (size_t i = 0; i < l.size(); ++i) if (l[i].kind == kind) return (int)i;
    return -1;
}
/* the stamp of `kind` (0.0 = never / not listed) */
inline double RrStampOf(const RaidRollRec& r, const std::string& kind)
{
    const int at = RrKindAt(r.kinds, kind);
    return at >= 0 ? r.kinds[(size_t)at].stamp : 0.0;
}
/* sets the stamp of `kind` (added when not listed). false = not set: the kind id is not valid, or the list is full */
inline bool RrStampSet(RaidRollRec* r, const std::string& kind, double stamp)
{
    if (!RrSidOk(kind)) return false;
    const int at = RrKindAt(r->kinds, kind);
    if (at >= 0) { r->kinds[(size_t)at].stamp = stamp; return true; }
    if (r->kinds.size() >= kRrKindsMax) return false;
    RrKindStamp k; k.kind = kind; k.stamp = stamp;
    r->kinds.push_back(k);
    return true;
}

/* ---- validity and bytes ---- */
inline bool RrHoursOk(double h) { return h == h && h >= 0.0 && h <= kRrHoursMax; }
inline bool RaidRollRecValid(const RaidRollRec& r)
{
    if (!coopbrec::BrSlotOk(r.writerSlot) || MakeRaidRollId(r.ownerSlot, r.faction).empty()) return false;
    if (!RrHoursOk(r.next) || r.kinds.size() > kRrKindsMax) return false;
    for (size_t i = 0; i < r.kinds.size(); ++i)
    {
        if (!RrSidOk(r.kinds[i].kind) || !RrHoursOk(r.kinds[i].stamp)) return false;
        for (size_t j = 0; j < i; ++j) if (r.kinds[j].kind == r.kinds[i].kind) return false;
    }
    return true;
}
inline void RrPutF64(std::vector<char>* b, double d) { unsigned long long u = 0; std::memcpy(&u, &d, 8); coopbrec::BrPutU64(b, u); }
inline bool RrGetF64(const char* p, size_t size, size_t* off, double* d)
{
    unsigned long long u = 0;
    if (!coopbrec::BrGet8(p, size, off, &u)) return false;
    std::memcpy(d, &u, 8);
    return true;
}
inline bool RrGetStr(const char* p, size_t size, size_t* off, std::string* s, int* bad)
{
    unsigned int len = 0;
    if (!coopbrec::BrGet4(p, size, off, &len)) return false;
    if (len == 0 || len > kRrSidMax) { *bad = 1; return false; }
    if (size - *off < (size_t)len) return false;
    s->assign(p + *off, len);
    *off += len;
    return true;
}
/* false = nothing written (*out emptied): the record breaks RaidRollRecValid */
inline bool EncodeRaidRollRec(std::vector<char>* out, const RaidRollRec& r)
{
    if (out == 0) return false;
    out->clear();
    if (!RaidRollRecValid(r)) return false;
    coopbrec::BrPutU32(out, kRrMarker);
    coopbrec::BrPutU32(out, kRrFormat);
    coopbrec::BrPutU32(out, r.generation);
    coopbrec::BrPutU32(out, (unsigned int)r.writerSlot);
    coopbrec::BrPutU32(out, (unsigned int)r.ownerSlot);
    coopbrec::BrPutStr(out, r.faction);
    RrPutF64(out, r.next);
    coopbrec::BrPutU32(out, (unsigned int)r.kinds.size());
    for (size_t i = 0; i < r.kinds.size(); ++i) { coopbrec::BrPutStr(out, r.kinds[i].kind); RrPutF64(out, r.kinds[i].stamp); }
    return true;
}
/* kRrOk: *out holds the record; anything else: refused, *out untouched */
inline int DecodeRaidRollRec(const char* p, size_t size, RaidRollRec* out)
{
    if (p == 0 || size < 8u) return kRrShort;
    if (size > (size_t)kRrMaxBytes) return kRrTooBig;
    size_t off = 0;
    unsigned int marker = 0, format = 0;
    RaidRollRec r;
    coopbrec::BrGet4(p, size, &off, &marker);
    if (marker != kRrMarker) return kRrBadMarker;
    coopbrec::BrGet4(p, size, &off, &format);
    if (format != kRrFormat) return kRrBadFormat;
    if (!coopbrec::BrGet4(p, size, &off, &r.generation) || !coopbrec::BrGet4(p, size, &off, &r.writerSlot) || !coopbrec::BrGet4(p, size, &off, &r.ownerSlot))
        return kRrShort;
    int bad = 0;
    if (!RrGetStr(p, size, &off, &r.faction, &bad)) return bad ? kRrBadRecord : kRrShort;
    if (!RrGetF64(p, size, &off, &r.next)) return kRrShort;
    unsigned int n = 0;
    if (!coopbrec::BrGet4(p, size, &off, &n)) return kRrShort;
    if (n > kRrKindsMax) return kRrBadRecord;
    for (unsigned int i = 0; i < n; ++i)
    {
        RrKindStamp k;
        if (!RrGetStr(p, size, &off, &k.kind, &bad)) return bad ? kRrBadRecord : kRrShort;
        if (!RrGetF64(p, size, &off, &k.stamp)) return kRrShort;
        r.kinds.push_back(k);
    }
    if (off != size) return kRrTrailing;
    if (!RaidRollRecValid(r)) return kRrBadRecord;
    if (out) *out = r;
    return kRrOk;
}
inline const char* RaidRollDecodeWhy(int why)
{
    return why == kRrOk ? "ok" : why == kRrShort ? "cut short" : why == kRrBadMarker ? "not a raid roller record (wrong marker)"
         : why == kRrBadFormat ? "an unknown format" : why == kRrBadRecord ? "a field out of range" : why == kRrTrailing ? "bytes after the last field"
         : why == kRrTooBig ? "larger than the byte cap" : "malformed";
}

/* ---- the world server ---- */
/* One write of raid roller record `id` from slot senderSlot; senderTeamOfOwner: 1 = the world server's team table puts the sender's
   player on the same team as the id's owner, 0 = not (or not known); exists / storedGen: a stored record and its generation;
   sameBytes: the bytes equal the stored file. coopbrec::kBrAccept, kBrRepeat (nothing to write) or a refusal reason. *out (when not 0)
   gets the decoded record when it read. */
inline int RaidRollJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int senderTeamOfOwner, int exists,
                              unsigned int storedGen, int sameBytes, RaidRollRec* out)
{
    int owner = -1;
    if (RaidRollIdParse(id, &owner, 0) == 0) return coopbrec::kBrRefuseBadId;
    RaidRollRec r;
    if (DecodeRaidRollRec(p, size, &r) != kRrOk) return coopbrec::kBrRefuseUnreadable;
    if (out != 0) *out = r;
    if (MakeRaidRollId(r.ownerSlot, r.faction) != id) return coopbrec::kBrRefuseWrongBox;
    if (senderSlot < 0 || r.writerSlot != senderSlot) return coopbrec::kBrRefuseWriter;
    if (senderSlot != owner && senderTeamOfOwner == 0) return coopbrec::kBrRefuseNotWriter;   /* T-1590 piece 2 (a): the owner's own game writes its engine's roll; a teammate's game rolls for it while it is away */
    if (exists != 0)
    {
        if (r.generation < storedGen) return coopbrec::kBrRefuseOlder;
        if (r.generation == storedGen) return (sameBytes != 0) ? coopbrec::kBrRepeat : coopbrec::kBrRefuseSameGen;
    }
    return coopbrec::kBrAccept;
}
/* 1 = a refusal the world server answers with its stored record too (the writer's view is behind the stored one) */
inline int RrRefusalSendsStored(int why) { return (why == coopbrec::kBrRefuseOlder || why == coopbrec::kBrRefuseSameGen) ? 1 : 0; }

/* ---- the game: what it knows (the accepted record apart from this game's own write - towntime.h TtKeep, with a FLOOR) ----
   Review fold 1 (HIGH-2, LOW-1): this game's own write that the world server has not taken - refused, never answered before a new link,
   or never sent - is NOT thrown away: its `next` (and its stamps) stay this game's working record (the FLOOR). Going back to an accepted
   record whose `next` is already past would roll again at the next update - a re-roll every round trip. A stored record that arrives
   later replaces the working one when its `next` is not earlier; one with an earlier `next` never moves the timer back (its generation
   and the later stamps are taken, the working `next` kept, and the working record is written again).
   Review fold 2 - THE REFUSAL CLASSES (RrRefusalClass): older / same generation (the stored record answers those) = written again
   above the stored generation; writer / not writer = a HOLD: no acting for that owner until a record arrives, the team table changes,
   a new link, or kRrHoldMs (60 s) pass - then the write is tried again; any other reason (bad id, unreadable, wrong box ...) fails the
   same way every time = STOPPED: the floor is kept and nothing more is sent for the record until a record arrives. A refusal is acted on
   only when it answers this row's write in flight (its sent generation is that write's) - a stale one (an earlier write's, another
   world's) is ignored.
   Review fold 2 - THE CLAIM (manager's design): a due roll first WRITES the moved timer (the claim, RrOnWrite isClaim) and rolls only
   once the world server has accepted that write (its echo: kClaimAccepted, taken by RrClaimTake at the next update of the war
   manager). Two games that each cover a base of the same owner cannot both roll one due: only one claim at a generation is stored. A
   refused claim, one lost to a new link, or one overtaken by another game's record never rolls. One write in flight per record. */
const long long kRrHoldMs = 60000;   /* a writer hold ends after this long (review fold 2): the write is tried again */
const long long kRrInFlightMs = 60000;   /* review fold 3: a write unanswered this long is given up (the world server may drop one with no
                                            answer - its stored file held by another program, a failed disk write) and sent again */
enum RrClaim { kClaimNone = 0, kClaimSent, kClaimAccepted };
struct RrKeep
{
    int haveAcc; RaidRollRec acc;    /* the last record the world server accepted or sent */
    int have; RaidRollRec r;         /* the working record: acc, or this game's own write (in flight or kept unsent) */
    int inflight; long long stamp;   /* a write in flight and its stamp (its echo names it) */
    unsigned int floorGen;           /* the stored generation a refusal named */
    int unsent;                      /* r is this game's own write the world server has not taken: kept as the floor, written again */
    int notWriter;                   /* a writer / not-writer refusal holds this game: no acting until it ends (RrHoldEnd) */
    long long holdAtMs;              /* when the hold began (the caller's millisecond clock) */
    long long sentAtMs;              /* review fold 3: when the write in flight was sent (the same clock) - unanswered for kRrInFlightMs = given up */
    int stopped;                     /* an always-failing refusal: the floor kept, nothing more sent until a record arrives */
    int claim;                       /* RrClaim: the write in flight is a due roll's claim / the claim was accepted (the roll is owed) */
    RrKeep() : haveAcc(0), have(0), inflight(0), stamp(0), floorGen(0), unsent(0), notWriter(0), holdAtMs(0), sentAtMs(0), stopped(0), claim(kClaimNone) {}
};
/* the generation of this game's next write: one above the working one or the floor a refusal named, whichever is higher */
inline unsigned int RrNextGen(int haveKept, unsigned int keptGen, unsigned int floorGen)
{
    const unsigned int base = (haveKept != 0 && keptGen > floorGen) ? keptGen : floorGen;
    return base + 1u;
}
/* this game's write sent with `stamp` at nowMs; isClaim: the write is a due roll's claim (the roll waits for its acceptance) */
inline void RrOnWrite(RrKeep* k, const RaidRollRec& sent, long long stamp, int isClaim = 0, long long nowMs = 0)
{
    k->have = 1; k->r = sent; k->inflight = 1; k->stamp = stamp; k->unsent = 0; k->sentAtMs = nowMs;
    k->claim = isClaim != 0 ? kClaimSent : kClaimNone;
}
/* this game's write that could not be sent (no link, no slot, does not encode): kept here as the working record, written at the next
   step; a claim that was not sent never rolls */
inline void RrOnLocal(RrKeep* k, const RaidRollRec& kept) { k->have = 1; k->r = kept; k->inflight = 0; k->unsent = 1; k->claim = kClaimNone; }
/* the world server stored this game's write sent with `stamp`. 1 = that write was a claim: its roll is owed now (RrClaimTake) */
inline int RrOnEcho(RrKeep* k, long long stamp)
{
    if (k->inflight == 0 || stamp != k->stamp) return 0;
    k->haveAcc = 1; k->acc = k->r; k->inflight = 0; k->unsent = 0;
    if (k->claim == kClaimSent) { k->claim = kClaimAccepted; return 1; }
    return 0;
}
/* 1 = the accepted claim's roll is owed: taken now (the caller rolls when it still covers the base and it is not busy, else the claim
   lapses - the timer stays moved, no roll) */
inline int RrClaimTake(RrKeep* k) { if (k->claim != kClaimAccepted) return 0; k->claim = kClaimNone; return 1; }
/* the refusal classes (review fold 2) */
enum RrRefuseClass { kRcResend = 0, kRcHold, kRcStop };
inline int RrRefusalClass(int why)
{
    if (why == coopbrec::kBrRefuseOlder || why == coopbrec::kBrRefuseSameGen) return kRcResend;
    if (why == coopbrec::kBrRefuseWriter || why == coopbrec::kBrRefuseNotWriter) return kRcHold;
    return kRcStop;
}
/* 1 = a refusal that says this game may not write the record at all (it names another writer, or this game is not on the owner's team
   / is the owner): writing again at once would be refused again */
inline int RrRefusalHolds(int why) { return RrRefusalClass(why) == kRcHold ? 1 : 0; }
/* the world server refused a write of this record. Acted on only when it answers this row's write in flight: its sent generation is
   that write's (a reason that could not read the write names generation 0 - taken for the write in flight when its class is STOP).
   The working record (its moved next and stamps) is KEPT as the floor; resend: written again above storedGen; hold: no acting until
   RrHoldEnd; stop: nothing more sent. A refused claim never rolls. 0 = stale (ignored), else 1 + the class. */
inline int RrOnRefuse(RrKeep* k, unsigned int storedGen, unsigned int sentGen, int why, long long nowMs)
{
    const int cls = RrRefusalClass(why);
    if (k->inflight == 0 || !(sentGen == k->r.generation || (sentGen == 0u && cls == kRcStop))) return 0;
    if (storedGen > k->floorGen) k->floorGen = storedGen;
    k->inflight = 0;
    k->claim = kClaimNone;
    if (cls == kRcResend) k->unsent = 1;
    else if (cls == kRcHold) { k->unsent = 1; k->notWriter = 1; k->holdAtMs = nowMs; }
    else { k->unsent = 0; k->stopped = 1; }
    return 1 + cls;
}
/* the hold ends (a new link, kRrHoldMs passed, the team table changed): the kept write is tried again. 1 = a hold was ended */
inline int RrHoldEnd(RrKeep* k) { if (k->notWriter == 0) return 0; k->notWriter = 0; return 1; }
inline int RrHoldTimedOut(const RrKeep& k, long long nowMs, long long holdMs = kRrHoldMs) { return (k.notWriter != 0 && nowMs - k.holdAtMs >= holdMs) ? 1 : 0; }
/* review fold 3: 1 = the write in flight has had no answer for kRrInFlightMs */
inline int RrInFlightTimedOut(const RrKeep& k, long long nowMs, long long ms = kRrInFlightMs) { return (k.inflight != 0 && nowMs - k.sentAtMs >= ms) ? 1 : 0; }
/* review fold 3: the unanswered write is given up as at a new link - kept as the floor, marked unsent, sent again at the next covering
   update; a claim that was only sent never rolls (it lapses). A late echo or refusal of it no longer matches (no write in flight, or
   the next write's stamp / generation) and is ignored as stale. 0 = nothing in flight; 1 = given up; 2 = given up and it was a claim */
inline int RrGiveUpInFlight(RrKeep* k)
{
    if (k->inflight == 0) return 0;
    const int wasClaim = k->claim == kClaimSent ? 1 : 0;
    k->inflight = 0;
    k->unsent = 1;
    if (wasClaim != 0) k->claim = kClaimNone;
    return 1 + wasClaim;
}
/* a new link (its WELCOME): a write sent before the link dropped may never be answered - it is kept as the floor and written again at
   the next step (a claim in flight never rolls); the caller ends a hold too (RrHoldEnd). 1 = a write in flight was given up. */
inline int RrOnLinkNew(RrKeep* k)
{
    if (k->inflight == 0) return 0;
    k->inflight = 0;
    k->unsent = 1;
    if (k->claim == kClaimSent) k->claim = kClaimNone;
    return 1;
}
/* the stored record `a` merged under this game's own write `own`: a's generation, writer and stamps, each stamp the later of the two,
   and the later next. *ownAhead (may be 0) = 1 when own's next or a stamp of own is later than a's (own must be written again) */
inline RaidRollRec RrMergeFloor(const RaidRollRec& own, const RaidRollRec& a, int* ownAhead)
{
    RaidRollRec m = a;
    int ahead = 0;
    if (own.next > a.next) { m.next = own.next; ahead = 1; }
    for (size_t i = 0; i < own.kinds.size(); ++i)
        if (own.kinds[i].stamp > RrStampOf(m, own.kinds[i].kind) && RrStampSet(&m, own.kinds[i].kind, own.kinds[i].stamp)) ahead = 1;
    if (ownAhead != 0) *ownAhead = ahead;
    return m;
}
/* a record from the world server (stored there): it becomes the accepted one when newer (or at the accepted generation from another
   writer) and ends a hold and a stop. The working record: the arrival when this game has no write of its own pending; this game's own
   newer write in flight is left alone; this game's own write in flight coming back (its generation and writer) is its acceptance;
   otherwise the two are merged by the floor rule (never an earlier next) - and a claim in flight it overtakes never rolls. Review fold 3:
   an owed roll (an accepted claim) whose record another game has since written lapses - that game moved the timer after the claim, so
   the roll is no longer this game's to make (this game's own record arriving again is refused above and keeps it). 1 = taken as the
   accepted record. */
inline int RrOnArrive(RrKeep* k, const RaidRollRec& a)
{
    if (k->haveAcc != 0 && (a.generation < k->acc.generation || (a.generation == k->acc.generation && a.writerSlot == k->acc.writerSlot))) return 0;
    k->notWriter = 0; k->stopped = 0;
    if (k->inflight != 0 && a.generation == k->r.generation && a.writerSlot == k->r.writerSlot)
    {   /* this game's own write in flight, sent back by the world server: stored - as its echo */
        k->haveAcc = 1; k->acc = a; k->inflight = 0; k->unsent = 0;
        if (k->claim == kClaimSent) k->claim = kClaimAccepted;
        return 1;
    }
    k->haveAcc = 1; k->acc = a;
    if (k->claim == kClaimAccepted) k->claim = kClaimNone;   /* review fold 3: another game wrote after the accepted claim - the owed roll lapses */
    if (k->inflight != 0 && a.generation < k->r.generation) return 1;   /* this game's newer write is in flight */
    const int pending = (k->have != 0 && (k->inflight != 0 || k->unsent != 0)) ? 1 : 0;
    if (k->inflight != 0 && k->claim == kClaimSent) k->claim = kClaimNone;   /* overtaken: that claim will be refused - it never rolls */
    k->inflight = 0;
    if (pending == 0) { k->have = 1; k->r = a; k->unsent = 0; return 1; }
    int ahead = 0;
    const RaidRollRec m = RrMergeFloor(k->r, a, &ahead);
    k->have = 1; k->r = m; k->unsent = ahead;
    return 1;
}

/* ---- the game: the timer step (pure) ---- */
enum RollStep { kRsNoClock = 0, kRsNew, kRsClockBack, kRsMissed, kRsDue, kRsWait };
inline const char* RollStepName(int s)
{
    return s == kRsNew ? "new" : s == kRsClockBack ? "clockBack" : s == kRsMissed ? "missed" : s == kRsDue ? "due" : s == kRsWait ? "wait" : "noClock";
}
/* have: a record is known for the (faction, owner); next: its next roll hour; now: the in-game hour (< 0 or not a number = no clock) */
inline int RrStep(int have, double next, double now, double periodHours = kRrPeriodHours)
{
    if (!(now == now) || now < 0.0) return kRsNoClock;
    if (have == 0) return kRsNew;
    if (next > now + periodHours + kRrClockBackSlack) return kRsClockBack;
    if (now > next + periodHours) return kRsMissed;
    if (now > next) return kRsDue;
    return kRsWait;
}
/* whole periods missed (the line's N): how many periods now is past next, at least 1 for a kRsMissed step */
inline long RrMissedPeriods(double next, double now, double periodHours = kRrPeriodHours)
{
    if (!(periodHours > 0.0) || !(now > next)) return 0;
    const double n = (now - next) / periodHours;
    return n > 1e9 ? 1000000000L : (long)n;
}
/* the staggered next roll: now + r01 * period, r01 a draw of the roller's generator in [0, 1) (anything else counts as 0) - always in
   [now, now + period) */
inline double RrStaggerNext(double now, double r01, double periodHours = kRrPeriodHours)
{
    if (!(r01 == r01) || r01 < 0.0 || r01 >= 1.0) r01 = 0.0;
    double d = r01 * periodHours;
    if (!(d < periodHours)) d = 0.0;
    const double n = now + d;
    return (n < now + periodHours) ? n : now;   /* the sum rounded up to the period's end: the stagger's start */
}
/* The next hour a step writes (kRsNew / kRsMissed: the stagger; kRsClockBack / kRsDue: now + period); kRsWait / kRsNoClock: next
   unchanged. *writes (may be 0) = 1 when the step writes the record, *rolls (may be 0) = 1 when it rolls. */
inline double RrStepNext(int step, double next, double now, double r01, int* writes, int* rolls, double periodHours = kRrPeriodHours)
{
    int w = 0, ro = 0;
    double n = next;
    if (step == kRsNew || step == kRsMissed) { n = RrStaggerNext(now, r01, periodHours); w = 1; }
    else if (step == kRsClockBack) { n = now + periodHours; w = 1; }
    else if (step == kRsDue) { n = now + periodHours; w = 1; ro = 1; }
    if (writes != 0) *writes = w;
    if (rolls != 0) *rolls = ro;
    return n;
}
/* The record a teammate's game writes: the working record (or a new one) with its next, its stamps and this game as writer */
inline RaidRollRec RrNextRecord(int have, const RaidRollRec& kept, unsigned int floorGen, int writerSlot, int ownerSlot,
                                const std::string& factionSid, double next)
{
    RaidRollRec n;
    if (have != 0) n = kept;
    n.generation = RrNextGen(have, kept.generation, floorGen);
    n.writerSlot = writerSlot;
    n.ownerSlot = ownerSlot;
    n.faction = factionSid;
    n.next = next;
    return n;
}

/* ---- the game: may it act for this owner now (pure; review fold 1 HIGH-1, owner rule 1577 c) ---- */
enum RrGateWhy { kRgAct = 0, kRgWait, kRgRecordsOut, kRgNotWriter, kRgNotCovering, kRgInFlight, kRgStopped, kRgClaimRoll };
inline const char* RrGateName(int g)
{
    return g == kRgAct ? "act" : g == kRgWait ? "wait" : g == kRgRecordsOut ? "recordsOut" : g == kRgNotWriter ? "notWriter" : g == kRgNotCovering ? "notCovering"
         : g == kRgInFlight ? "inFlight" : g == kRgStopped ? "stopped" : "claimRoll";
}
/* recordsIn: the world server's records are all in here; notWriterHold: a holding refusal stands (the team table unchanged since);
   step: RrStep's answer; unsent: this game's own write waits to be written again; coversAny: this game covers at least one of the
   owner's bases NOW (raidroll::Covers == kCoverYes for one: it holds the base's area and a team member is within 2500). A game that
   covers none neither steps nor writes - the shared timer is moved only by the game the owner rule puts in charge. */
inline int RrGate(int recordsIn, int notWriterHold, int step, int unsent, int coversAny)
{
    if (recordsIn == 0) return kRgRecordsOut;
    if (notWriterHold != 0) return kRgNotWriter;
    if ((step == kRsWait || step == kRsNoClock) && unsent == 0) return kRgWait;
    if (coversAny == 0) return kRgNotCovering;
    return kRgAct;
}
/* review fold 2: the gate with the record's own state - an accepted claim's roll is owed first (the caller checks cover and busy then:
   no longer covering or busy = the claim lapses, no roll); one write in flight per record; a stopped record sends nothing; then RrGate */
inline int RrGateKeep(int recordsIn, const RrKeep& k, int step, int coversAny)
{
    if (recordsIn == 0) return kRgRecordsOut;
    if (k.claim == kClaimAccepted) return kRgClaimRoll;
    if (k.inflight != 0) return kRgInFlight;
    if (k.stopped != 0) return kRgStopped;
    return RrGate(1, k.notWriter, step, k.unsent, coversAny);
}

/* ---- T-1590 piece 2 (a): THE OWNER'S OWN GAME (F2530, owner 2078) ----
   The owner's own engine rolls its war managers' raids on it (the war-manager update 0x9CA440 moves the timer wm+0xB0, the start
   0x9C8960 stamps the campaign kind's repeat stamp kind+0x108). Those values were kept only in the owner's save, so a teammate's
   stand-in roller and the owner's own game kept two timers. Now one record per (raiding faction, owner) holds both: the owner's game
   writes its engine's timer and stamps after an update that moved them, and lays the world server's record over the war manager at
   load (the save's values are a backup; the server always wins). */
/* What this game has laid on (or written from) a war manager: the war manager and the record. Emptied with the world. */
struct RrLaid
{
    const void* wm; unsigned int gen; int writer;
    RrLaid() : wm(0), gen(0), writer(-1) {}
};
/* 1 = the engine's timer or one of its kinds' stamps differs from the record (a kind the record does not list counts as 0.0 there;
   an engine stamp of 0.0 the record lists as set counts as a difference too) */
inline int RrOwnChanged(const RaidRollRec& rec, double engineNext, const std::vector<RrKindStamp>& engine)
{
    if (rec.next != engineNext) return 1;
    for (size_t i = 0; i < engine.size(); ++i) if (RrStampOf(rec, engine[i].kind) != engine[i].stamp) return 1;
    return 0;
}
/* THE LAY DECISION on the owner's game: 1 = lay the accepted record's timer and stamps over war manager wm now. Only once the world
   server's records are in; never while this game's own write is in flight or kept unsent (the engine already carries it); then
   whenever the accepted record is not the one already on this war manager (a new load, a newer record). */
inline int RrOwnLayDecide(const RrKeep& k, const RrLaid& laid, const void* wm, int recordsIn)
{
    if (k.haveAcc == 0 || recordsIn == 0 || wm == 0) return 0;
    if (k.inflight != 0 || k.unsent != 0) return 0;
    return (laid.wm != wm || laid.gen != k.acc.generation || laid.writer != k.acc.writerSlot) ? 1 : 0;
}
/* THE WRITE DECISION on the owner's game, after the engine's update: 1 = write the engine's timer and stamps as the next record.
   Only once the records are in; never while a write is in flight, a writer hold or a stop lasts; never before a known record was laid
   on this war manager (the save's older values are not written over the server's); a first record when none is known, else only on a
   change (RrOwnChanged). */
inline int RrOwnWriteDecide(int recordsIn, const RrKeep& k, const RrLaid& laid, const void* wm, double engineNext, const std::vector<RrKindStamp>& engine)
{
    if (recordsIn == 0 || wm == 0 || !RrHoursOk(engineNext)) return 0;
    if (k.inflight != 0 || k.notWriter != 0 || k.stopped != 0) return 0;
    if (k.haveAcc != 0 && laid.wm != wm) return 0;
    if (k.have == 0 || k.unsent != 0) return 1;   /* no record yet, or this game's own write kept unsent (written again) */
    return RrOwnChanged(k.r, engineNext, engine);
}
/* Review M1 (2026-12-09): THE RECORD THE OWNER'S GAME WRITES. With this game's own write kept unsent (RrOnArrive merged a teammate's
   later record into it by the floor rule, and the lay waits for the write), the later value per field of the engine's and the kept
   record's: the later timer, each kind's later stamp, and a kind only the record lists kept - laid on the war manager too, so the
   engine and the record hold the same values and a teammate's later stamp is never written back as the engine's older one. With no
   write kept unsent: the engine's own timer and stamps (as before). */
inline RaidRollRec RrOwnWriteRec(const RrKeep& k, double engineNext, const std::vector<RrKindStamp>& engine)
{
    RaidRollRec m;
    m.next = engineNext; m.kinds = engine;
    if (k.have == 0 || k.unsent == 0) return m;
    if (k.r.next > m.next) m.next = k.r.next;
    for (size_t i = 0; i < k.r.kinds.size(); ++i)
        if (k.r.kinds[i].stamp > RrStampOf(m, k.r.kinds[i].kind)) (void)RrStampSet(&m, k.r.kinds[i].kind, k.r.kinds[i].stamp);
    return m;
}
/* Review M1: 1 = lay RrOwnWriteRec's values on war manager wm before the engine's update, so a teammate's later stamp is on the engine
   before it can start that kind again: this game's own write is kept unsent, none is in flight, the records are in, and this game
   already laid or wrote this war manager (the save's values are never the base) */
inline int RrOwnLaterLayDecide(const RrKeep& k, const RrLaid& laid, const void* wm, int recordsIn)
{
    if (recordsIn == 0 || wm == 0 || k.have == 0 || k.unsent == 0 || k.inflight != 0) return 0;
    return laid.wm == wm ? 1 : 0;
}

/* T3408: the log gate key of a record line (towngen.cpp RrRecLine): the line's kind key (coop_log.h LogKindKey - its words up to the
   first digit, which every "record raidroll.<slot>..." line shares) mixed with the record id, so each record's lines pass their own gate */
inline unsigned long long RrLineGateKey(unsigned long long kindKey, const std::string& id)
{
    unsigned long long h = kindKey ^ 1469598103934665603ull;
    for (size_t i = 0; i < id.size(); ++i) { h ^= (unsigned char)id[i]; h *= 1099511628211ull; }
    return h == 0 ? 1 : h;
}

}  // namespace raidrollrec

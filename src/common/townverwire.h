/* src/common/townverwire.h - ONE TOWN VERSION PER PLACED TOWN, KEPT BY THE WORLD SERVER (message 87 TOWN_VER). Pure: the world
 * server (src/coop-store/store_main.cpp), the game (src/coop-plugin/townver.cpp, store.cpp, zones.cpp) and the offline suite
 * (src/coop-test) compile this same header.
 *
 * WHAT IS STORED. A town can carry other versions (destroyed, abandoned, run by another faction). The engine keeps the applied one
 * as one pointer on the town (Town+0x338, 0 = the town's own record). One record per PLACED town: key = "<the town's own record
 * sid>@<x>,<z>" (its position rounded to whole metres - one town record is placed several times, e.g. Hive Village x8), holding
 * the applied version's sid ("" = the town's own record), the town's owner faction sid after the switch ("" = none read), a
 * revision and the slot of the game that wrote it.
 *
 * WHO WRITES. Only the game that RUNS the town's area (its holder) writes, after the engine's own chooser
 * (ZoneManager::checkForRepopulateTown 0x9FE6D0) ran there, or - for a town the world server holds no record of - its save's
 * version (EVEN the town's normal one, T-1429 F2380 design A: so every town a holder has seen has a record) once the world
 * server's whole list has arrived and holds nothing for the town. THE WORLD SERVER'S RULE (TvJudgeWrite, protocol 183): a write
 * is taken only from the game the area map names as the holder of the town's area (the holder test the town clock record uses,
 * zonerec::AreaRowHeld through store_main.cpp OwedHolderOf at the key's position; nobody holding = refused, as the town clock
 * does) - else REFUSED_NOT_HOLDER carrying the stored record; and only when its revision is the stored one + 1 (1 when nothing is
 * stored) - else REFUSED carrying the stored record (revision 0 = none). The writer takes either record as the truth and applies
 * it at its next chance. So two games can never flip-flop a town, and a game that does not run the area cannot change it.
 *
 * THE RESET COUNT (resets, protocol 189): how many times the town's holder decided a NEW version for it - raised by one exactly when a
 * written version differs from the stored one (TvResetsFor), kept otherwise; a version name can come back (the engine's chooser picks
 * a replacement), the count never does. The world server refuses a write that does not keep it or raise it by one with a new version
 * (TvResetsOk). A record written before it existed reads as 0. Box records carry it as their town stamp (boxrec.h).
 *
 * WIRE: u8 kind, three zero bytes, str key, str ver, str fac, u32 rev, i32 slot, u32 resets; a string is u32 length + bytes (<= kTvStrMax), no
 * tab / CR / LF / NUL inside (the file is tab-separated lines). Nothing may follow the last field.
 *   up   1 WRITE    the holder's decision (slot is ignored - the world server writes the sender's own slot)
 *   down 2 STORED   a record the world server holds: every one before the first index page a game asks for ahead of its load
 *                   (preload.h), every one in the record feed's first page, and each accepted write to every OTHER game whose
 *                   feed is on (TvForwardTo)
 *   down 3 REFUSED  to the writer only: its revision was not stored + 1; carries the stored record (rev 0 = none stored)
 *   down 4 REFUSED_NOT_HOLDER  to the writer only (protocol 183): the world server does not name it the holder of the town's area;
 *                   carries the stored record (rev 0 = none stored). Unlike REFUSED at rev 0 it never stops the writer for good: the
 *                   game may hold the area later and then publish.
 * FILE (world folder town_versions.txt): "v2\t<key>\t<ver>\t<fac>\t<rev>\t<slot>\t<resets>" one line per placed town; a "v1" line
 * (no resets field, written before it existed) reads as resets 0. */
#ifndef COOP_COMMON_TOWNVERWIRE_H
#define COOP_COMMON_TOWNVERWIRE_H

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "poskey.h"   /* T-1429 review fold 3: SectorOf - the area map's cell rule for the key's position */

namespace cooptv {

const unsigned int kMsgTownVer = 87u;   /* 28-86 are taken on the world-server link (store_main.cpp's enum) */
const unsigned int kTvProtocol = 232u;   /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries TOWN_VER */




enum { kTvWrite = 1, kTvStored = 2, kTvRefused = 3, kTvRefusedNotHolder = 4 };
/* 1 = a kind the world server sends its writer instead of storing (both carry the stored record) */
inline int TvIsRefusal(unsigned int kind) { return (kind == (unsigned int)kTvRefused || kind == (unsigned int)kTvRefusedNotHolder) ? 1 : 0; }
const size_t kTvStrMax = 512;

struct TownVer
{
    std::string key, ver, fac;
    unsigned int rev;
    int slot;
    unsigned int resets;   /* THE RESET COUNT above */
    TownVer() : rev(0), slot(-1), resets(0) {}
};
struct TvMsg { unsigned int kind; TownVer rec; TvMsg() : kind(0) {} };

inline bool TvCleanStr(const std::string& s)
{
    if (s.size() > kTvStrMax) return false;
    for (size_t i = 0; i < s.size(); ++i) if (s[i] == '\t' || s[i] == '\r' || s[i] == '\n' || s[i] == 0) return false;
    return true;
}
inline void TvPut32(std::vector<char>* b, unsigned int v) { for (int i = 0; i < 4; ++i) b->push_back((char)((v >> (8 * i)) & 0xFFu)); }
inline unsigned int TvGet32(const char* p)
{
    return (unsigned int)(unsigned char)p[0] | ((unsigned int)(unsigned char)p[1] << 8) | ((unsigned int)(unsigned char)p[2] << 16) | ((unsigned int)(unsigned char)p[3] << 24);
}
inline void TvPutStr(std::vector<char>* b, const std::string& s) { TvPut32(b, (unsigned int)s.size()); b->insert(b->end(), s.begin(), s.end()); }
inline bool TvGetStr(const char* p, size_t n, size_t* at, std::string* out)
{
    if (n < *at + 4) return false;
    const unsigned int len = TvGet32(p + *at);
    if (len > kTvStrMax || n < *at + 4 + len) return false;
    out->assign(p + *at + 4, len);
    *at += 4 + len;
    return TvCleanStr(*out);
}

/* An encode that refuses appends nothing. */
inline bool TvEncode(std::vector<char>* b, unsigned int kind, const TownVer& r)
{
    if (kind < (unsigned int)kTvWrite || kind > (unsigned int)kTvRefusedNotHolder || r.key.empty() || !TvCleanStr(r.key) || !TvCleanStr(r.ver) || !TvCleanStr(r.fac)) return false;
    b->push_back((char)kind); b->push_back(0); b->push_back(0); b->push_back(0);
    TvPutStr(b, r.key); TvPutStr(b, r.ver); TvPutStr(b, r.fac); TvPut32(b, r.rev); TvPut32(b, (unsigned int)r.slot); TvPut32(b, r.resets);
    return true;
}
inline bool TvDecode(const char* p, size_t n, TvMsg* m)
{
    if (p == 0 || n < 4) return false;
    const unsigned int kind = (unsigned int)(unsigned char)p[0];
    if (kind < (unsigned int)kTvWrite || kind > (unsigned int)kTvRefusedNotHolder || p[1] != 0 || p[2] != 0 || p[3] != 0) return false;
    size_t at = 4; TvMsg t; t.kind = kind;
    if (!TvGetStr(p, n, &at, &t.rec.key) || !TvGetStr(p, n, &at, &t.rec.ver) || !TvGetStr(p, n, &at, &t.rec.fac)) return false;
    if (n != at + 12) return false;
    t.rec.rev = TvGet32(p + at); t.rec.slot = (int)TvGet32(p + at + 4); t.rec.resets = TvGet32(p + at + 8);
    if (t.rec.key.empty()) return false;
    *m = t;
    return true;
}

/* THE REVISION RULE (world server): accept a write only when its revision is the stored one + 1 (1 when nothing is stored). */
inline int TvAccept(int haveStored, unsigned int storedRev, unsigned int writeRev)
{
    return writeRev == (haveStored ? storedRev : 0u) + 1u ? 1 : 0;
}
/* THE PLACED-TOWN KEY'S POSITION: "<sid>@<x>,<z>" (TvKey) -> 1 and the whole-metre x / z; 0 = no position after the last '@'. */
inline int TvKeyPos(const std::string& key, float* x, float* z)
{
    const size_t at = key.rfind('@');
    if (at == std::string::npos || at + 1 >= key.size()) return 0;
    const std::string pos = key.substr(at + 1);
    const size_t comma = pos.find(',');
    if (comma == std::string::npos || comma == 0 || comma + 1 >= pos.size() || pos.find(',', comma + 1) != std::string::npos) return 0;
    for (size_t i = 0; i < pos.size(); ++i)
    {
        if (i == comma) continue;
        const char c = pos[i];
        const int lead = (i == 0 || i == comma + 1) ? 1 : 0;
        const int digitNext = (i + 1 < pos.size() && pos[i + 1] >= '0' && pos[i + 1] <= '9') ? 1 : 0;
        if (!((c >= '0' && c <= '9') || (lead && c == '-' && digitNext))) return 0;
    }
    *x = (float)atoi(pos.substr(0, comma).c_str()); *z = (float)atoi(pos.substr(comma + 1).c_str());
    return 1;
}
/* THE AREA A TOWN'S WRITE IS JUDGED BY (T-1429 review fold 3): the key's whole-metre position through the area map's own cell rule
   (poskey::SectorOf - the engine's sector formula, the one the world server's OwedHolderOf uses). The world server has no other
   position for the town (the wire carries key, version, owner, revision, slot), so the game asks the map about this same area - never
   the town's unrounded position, which can fall in the next area within half a metre of its edge. 1 = an area; 0 = no position. */
inline int TvKeySector(const std::string& key, int* sx, int* sy)
{
    float x = 0.0f, z = 0.0f;
    if (!TvKeyPos(key, &x, &z)) return 0;
    poskey::SectorOf(x, z, sx, sy);
    return 1;
}
/* THE WORLD SERVER'S WHOLE RULE for one WRITE (T-1429 F2380 design A, protocol 183). holderSlot: the slot the area map names as
   the holder of the town's area (-1 = nobody, or the key names no position); senderSlot: the writer's slot. The holder test comes
   first (the town clock record's order, towntime.h TownTimeJudgeWrite: nobody holding refuses too); then the revision rule. Every
   refusal is answered with the stored record (TvRefusalKind). */
enum { kTvTake = 0, kTvRefuseRev = 1, kTvRefuseNotHolder = 2 };
inline int TvJudgeWrite(int haveStored, unsigned int storedRev, unsigned int writeRev, int senderSlot, int holderSlot)
{
    if (holderSlot < 0 || senderSlot < 0 || senderSlot != holderSlot) return kTvRefuseNotHolder;
    return TvAccept(haveStored, storedRev, writeRev) ? kTvTake : kTvRefuseRev;
}
/* the message kind that answers a refusal (both carry the stored record) */
inline unsigned int TvRefusalKind(int verdict) { return verdict == kTvRefuseNotHolder ? (unsigned int)kTvRefusedNotHolder : (unsigned int)kTvRefused; }
/* Who gets an accepted write (world server): every connected game but its sender whose record feed is on - a game whose feed is
   off gets the whole list before its first index page or with its feed's first page. */
inline int TvForwardTo(int connected, int isSender, int feedOn) { return (connected && !isSender && feedOn) ? 1 : 0; }
/* THE GAME'S CACHE RULE: what the world server says is the truth. REFUSED / REFUSED_NOT_HOLDER always replace (the stored record
   the writer lost to; rev 0 = nothing stored -> the row is erased by the caller). STORED replaces a row of the same or a lower revision; a lower
   incoming revision is a late duplicate and is dropped. */
inline int TvCacheTake(int haveCached, unsigned int cachedRev, unsigned int kind, unsigned int inRev)
{
    if (!haveCached || TvIsRefusal(kind)) return 1;
    return inRev >= cachedRev ? 1 : 0;
}
/* The holder's publish decision: 0 nothing to say, else the revision to write. After the engine's chooser (fromSave 0): no record +
   the town's own record = nothing (no record already means the normal town). THE SEED (fromSave 1, T-1429 F2380 design A): no
   record = revision 1 even for the town's own record, so the world holds every town its holder has seen. */
inline unsigned int TvPublishRev(int haveRec, const TownVer& rec, const std::string& ver, const std::string& fac, int fromSave = 0)
{
    if (!haveRec) return (ver.empty() && !fromSave) ? 0u : 1u;
    if (rec.ver == ver && rec.fac == fac) return 0u;
    return rec.rev + 1u;
}
/* THE RESET COUNT a write carries: the stored record's, raised by one when the written version differs from the stored one; a town
   with no record here: noRec (1 for a version the chooser just switched, else 0). */
inline unsigned int TvResetsFor(int haveRec, const TownVer& rec, const std::string& ver, unsigned int noRec)
{
    if (!haveRec) return noRec;
    return rec.resets + (ver != rec.ver ? 1u : 0u);
}
/* The world server's check of a write's count (with the revision rule): the count rises by one exactly when the version changes - the
   stored count kept with the stored version (an owner-only change), or raised by one with a new version; nothing stored: 0 or 1. */
inline int TvResetsOk(int haveStored, const TownVer& stored, const TownVer& w)
{
    if (!haveStored) return w.resets <= 1u ? 1 : 0;
    if (w.resets == stored.resets) return w.ver == stored.ver ? 1 : 0;
    return (w.resets == stored.resets + 1u && w.ver != stored.ver) ? 1 : 0;
}
/* A TOWN THE WORLD SERVER HOLDS NO RECORD OF: the town's version from this game's save is published (revision 1) only once the world
   server's whole list is here and holds nothing for the town, the world server has not stopped this game for it (REFUSED at rev 0),
   and this game holds the town's area now. T-1429 F2380 design A: the town's NORMAL version is published too (`hasVersion` no longer
   gates; kept so the callers read the same), so every town a holder has seen gets a record. */
inline int TvSeedDue(int listComplete, int haveRec, int stopped, int hasVersion, int holder)
{
    (void)hasVersion;
    return (listComplete && !haveRec && !stopped && holder == 1) ? 1 : 0;
}
/* WHO QUEUES A SAVE'S OWN VERSION FOR THE SEED: every game whose chooser takes the version path for the town at an activation (the
   caller passes 1), for a town with no record - whatever version its save gave it, the normal one too (T-1429 F2380 design A;
   `hasVersion` no longer gates). Only the game running the area when the seed is due publishes it (TvSeedDue): the area's runner
   can change after the activation, so the queue is not gated on it. A game that never runs the area holds the town as its save
   has it until the runner publishes, and then puts that on. */
inline int TvSeedQueue(int onVersionPath, int haveRec, int hasVersion)
{
    (void)hasVersion;
    return (onVersionPath == 1 && !haveRec) ? 1 : 0;
}
/* THE "BUILT WITH" NOTE INSIDE AN AREA FILE (store.cpp TownNote*, townver.cpp): one record of id kTvNoteId and type 0x1E (the type
   of the engine's own area-file lists), added to the area's container just before the engine writes the file on the main thread, so
   it travels with the file (this game's own save, the world server's copy). String fields: "file" = "1" (set to "0" in memory after
   the write, so a record still in memory is never read as one from a file), "zone" = the area id, "n" = the town count (at most
   kTvNoteCap), and per town i "k<i>" = the placed-town key and "v<i>" = "=" + the version id the area's buildings were built with
   ("=" alone = the town's own record). */
const char* const kTvNoteId = "sw-town-builtwith";
const int kTvNoteCap = 64;
inline std::string TvNoteVerField(const std::string& ver) { return "=" + ver; }
/* 1 = a version field; *ver = the version ("" = the town's own record) */
inline int TvNoteVerParse(const std::string& field, std::string* ver)
{
    if (field.empty() || field[0] != '=') return 0;
    *ver = field.substr(1);
    return 1;
}
/* "c<i>" (since protocol 189): the town's reset count the area's buildings were built with - digits; "n" = built before this game
   knew any count of the town (kTvBuiltBeforeAny); anything else / no field = kTvNoCount (a note written before the field existed).
   The same three meanings hold in the note book and its decisions (TvNoteBook, TvBuiltResets, TvNoteRebuild). */
const int kTvBuiltBeforeAny = -1;
const int kTvNoCount = -2;
inline std::string TvNoteResetsField(int n)
{
    if (n >= 0) { char b[16]; int i = 15; b[i] = 0; do { b[--i] = (char)('0' + n % 10); n /= 10; } while (n > 0 && i > 0); return std::string(b + i); }
    return n == kTvBuiltBeforeAny ? std::string("n") : std::string();
}
inline int TvNoteResetsParse(const std::string& text)
{
    if (text == "n") return kTvBuiltBeforeAny;
    if (text.empty() || text.size() > 9) return kTvNoCount;
    int n = 0;
    for (size_t i = 0; i < text.size(); ++i) { if (text[i] < '0' || text[i] > '9') return kTvNoCount; n = n * 10 + (text[i] - '0'); }
    return n;
}
/* the town count field: digits only, at most kTvNoteCap towns read; -1 = not a count */
inline int TvNoteCountParse(const std::string& text)
{
    if (text.empty() || text.size() > 6) return -1;
    int n = 0;
    for (size_t i = 0; i < text.size(); ++i) { if (text[i] < '0' || text[i] > '9') return -1; n = n * 10 + (text[i] - '0'); }
    return n > kTvNoteCap ? kTvNoteCap : n;
}
/* A REBUILD AT AN ACTIVATION (the engine's rebuild drops the area file's saved buildings and loose items, decomp_9fec00): only when
   the area file this load used carries a note for the town naming another version than the town has now (after the stored record
   was put on). The engine's own base files (TvIsBaseAreaPath) count as a note of "" (the town's base version) for every town of the
   area: a never-visited area is rebuilt once from the town's version, as the game builds one itself. No note for the town (a save or
   world-server copy written before notes existed, or off the main thread) keeps the file's buildings - never a rebuild. Only the
   version and its reset count count (T-1575 G4 review fold 1, below): an owner-only difference never rebuilds. */
/* 1 = an engine base area file (data/newland/leveldata/..., any case, either slash) - not this game's save nor a world-server copy */
inline int TvIsBaseAreaPath(const std::string& path)
{
    std::string p(path);
    for (size_t i = 0; i < p.size(); ++i) { char c = p[i]; if (c == (char)92) c = '/'; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); p[i] = c; }
    return p.find("data/newland/leveldata/") != std::string::npos ? 1 : 0;
}
/* WHERE A READ'S NOTES COME FROM: an engine base file, a save / world-server copy carrying a note, or one carrying none */
enum { kTvNoteNone = 0, kTvNoteFile = 1, kTvNoteBase = 2 };
inline int TvNoteSource(int isBaseFile, int found)
{
    if (isBaseFile) return kTvNoteBase;
    return found ? kTvNoteFile : kTvNoteNone;
}
/* The note one area-file read gives a town: 1 and *ver, or 0 = no note. A base file gives every town of the area "" (its base
   version); a copy with a note gives the town's entry when it has one; a copy with no note gives nothing. */
inline int TvNoteFor(int source, int inFile, const std::string& fileVer, std::string* ver)
{
    if (source == kTvNoteBase) { *ver = std::string(); return 1; }
    if (source == kTvNoteFile && inFile) { *ver = fileVer; return 1; }
    return 0;
}
/* T-1575 G4 review fold 1: THE COUNT REBUILDS TOO. With the town's reset count this game knows now (countNow, -1 = none) a note of the
   version now still rebuilds when its count (noteResets) is below countNow, whatever the name (the town went A -> B -> A while this
   copy was away). A note built before any count (kTvBuiltBeforeAny) is the same as count 0 (a count-0 record: the town was never
   reset in this world), so it rebuilds once countNow is above 0. A note with no count (kTvNoCount: an older file, a base file) is
   kept as before. */
inline int TvNoteRebuild(int hasNote, const std::string& noteVer, const std::string& verNow, int noteResets = kTvNoCount, int countNow = -1)
{
    if (!hasNote) return 0;
    if (noteVer != verNow) return 1;
    if (countNow < 0 || noteResets == kTvNoCount) return 0;
    return (noteResets == kTvBuiltBeforeAny ? 0 : noteResets) < countNow ? 1 : 0;
}
/* WHAT A TOWN'S BUILDINGS IN THE LOADED AREA ARE BUILT WITH after the chooser - the version that area's next write notes for it:
   rebuilt -> the version now; kept with a note -> the note's version (the kept file still shows it: at a save's load pass nothing is
   rebuilt, and the next visit rebuilds); kept with no note -> the version now (no note means keep: the file is taken as matching). */
inline std::string TvAsBuilt(int rebuilt, int hasNote, const std::string& noteVer, const std::string& verNow)
{
    return (!rebuilt && hasNote) ? noteVer : verNow;
}
/* THE RESET COUNT A TOWN'S BUILDINGS IN THE LOADED AREA ARE BUILT WITH after the chooser (noteResets: the note's count, kTvBuiltBeforeAny
   or kTvNoCount; countNow: the count this game knows now, -1 = no record of the town here).
   No count known: rebuilt, or kept with no note -> kTvBuiltBeforeAny (T-1575 G4 review fold 5: kept, so once a count is known this
   copy's town box writes are held until it rebuilds - TvBuiltResolve, TvNoteRebuild); kept with a note -> the note's count as it is
   (kTvNoCount = not known: the book keeps none).
   A count known: rebuilt, or kept with no note -> countNow; kept with a note of the version now -> the note's count (never above
   countNow; a note with no count -> countNow, taken as matching; built before any count -> 0 when countNow is 0, else still
   kTvBuiltBeforeAny); kept with a note of ANOTHER version (a save's load pass: the next visit rebuilds) -> below countNow (the note's
   count when below, built before any count as it is, else countNow - 1; -1 = kTvBuiltBeforeAny). */
inline int TvBuiltResets(int rebuilt, int hasNote, const std::string& noteVer, const std::string& verNow, int noteResets, int countNow)
{
    if (countNow < 0) return (rebuilt || !hasNote) ? kTvBuiltBeforeAny : noteResets;
    if (rebuilt || !hasNote) return countNow;
    if (noteVer == verNow)
    {
        if (noteResets == kTvNoCount) return countNow;
        if (noteResets == kTvBuiltBeforeAny) return countNow == 0 ? 0 : kTvBuiltBeforeAny;
        return noteResets < countNow ? noteResets : countNow;
    }
    if (noteResets == kTvBuiltBeforeAny || (noteResets >= 0 && noteResets < countNow)) return noteResets;
    return countNow - 1;
}
/* T-1575 G4 review fold 5: a copy built before this game knew any count of the town (builtWith kTvBuiltBeforeAny), read once a count is
   known: built with the version a count-0 record names (builtVer == verNow, countNow 0: the town was never reset in this world) it is
   count 0; otherwise it stays kTvBuiltBeforeAny - its town box writes are held (coopbrec::BoxTownWriteStamp) until the area's next load
   rebuilds it (TvNoteRebuild). Any other builtWith is returned as it is. */
inline int TvBuiltResolve(int builtWith, const std::string& builtVer, const std::string& verNow, int countNow)
{
    return (builtWith == kTvBuiltBeforeAny && countNow == 0 && builtVer == verNow) ? 0 : builtWith;
}
/* AN AREA (sector sx, sy of the 64 x 64 map) as one number; -1 = outside the map */
inline int TvAreaIndex(int sx, int sy) { return (sx >= 0 && sx < 64 && sy >= 0 && sy < 64) ? sx * 64 + sy : -1; }
/* THE NOTE BOOK (townver.cpp keeps one, MAIN THREAD). After reading an area's file (decomp_9fec00.txt:147) the engine asks the town
   chooser for the towns placed in that area AND for towns found from it in neighbouring areas (:200, the town nearest a position),
   and a rebuild drops that town's buildings from THIS area's file (:186-191) - so every note is kept per (area loaded, town).
   Read: a file of the area was read (the engine reads its own area's file just before asking the chooser, so the area read last is
   the one being switched on; loaded 0 = no such file, the base files read just before stay its notes). Take: the chooser's note for
   a town from the area read last, once per read. Built: what the town's buildings in that area are built with after the chooser.
   For: the note the area's next write carries - every town the chooser ran for from it and every town its file named. Forget: an
   area whose read cannot be followed (read off the main thread) - nothing taken or written for it until its next read.
   WorldEnded: a world load / teardown began. It runs BEFORE the engine's teardown, which still writes area files, so the book is
   not emptied there: those writes still get their notes (For) and nothing is taken. TeardownDone: the engine's teardown returned -
   a book still ended is emptied, so no write of the next world carries the last world's notes (the next world's areas load after
   that call; were one read before it returned, that read has already emptied the book and its notes stay). */
struct TvNoteBook
{
    typedef std::pair<int, std::string> Key;
    std::map<Key, std::string> note;    /* the note entries of the area's last file read (a save / world-server copy) */
    std::map<Key, std::string> built;   /* what the town's buildings in that area are built with */
    std::map<Key, int> noteN;           /* the reset count of a note entry that carries one (or kTvBuiltBeforeAny) */
    std::map<Key, int> builtN;          /* the reset count the town's buildings in that area are built with (TvBuiltResets; may be kTvBuiltBeforeAny) */
    std::set<Key> taken;                /* notes the chooser took since the area's last read */
    std::map<int, int> source;          /* area -> TvNoteSource of its last file read */
    int last;                           /* the area whose file was read last (-1 none) */
    int ended;                          /* the world ended: the notes serve its teardown's writes only; the next read starts afresh */
    TvNoteBook() : last(-1), ended(0) {}
    void WorldEnded() { ended = 1; last = -1; }
    void Clear() { note.clear(); built.clear(); noteN.clear(); builtN.clear(); taken.clear(); source.clear(); last = -1; ended = 0; }
    void TeardownDone() { if (ended) Clear(); }
    void Forget(int area)
    {
        for (std::map<Key, std::string>::iterator it = note.begin(); it != note.end(); ) { if (it->first.first == area) note.erase(it++); else ++it; }
        for (std::map<Key, std::string>::iterator it = built.begin(); it != built.end(); ) { if (it->first.first == area) built.erase(it++); else ++it; }
        for (std::map<Key, int>::iterator it = noteN.begin(); it != noteN.end(); ) { if (it->first.first == area) noteN.erase(it++); else ++it; }
        for (std::map<Key, int>::iterator it = builtN.begin(); it != builtN.end(); ) { if (it->first.first == area) builtN.erase(it++); else ++it; }
        for (std::set<Key>::iterator it = taken.begin(); it != taken.end(); ) { if (it->first == area) taken.erase(it++); else ++it; }
        source.erase(area);
        if (last == area) last = -1;
    }
    /* resets (may be 0): per entry, the note's reset count (TvNoteResetsParse: kTvNoCount = none) */
    void Read(int area, int loaded, int src, const std::vector<std::pair<std::string, std::string> >& entries, const std::vector<int>* resets = 0)
    {
        if (ended) Clear();
        if (area < 0) { last = -1; return; }
        if (loaded)
        {
            Forget(area);
            source[area] = src;
            if (src == kTvNoteFile)
                for (size_t i = 0; i < entries.size(); ++i)
                {
                    note[Key(area, entries[i].first)] = entries[i].second; built[Key(area, entries[i].first)] = entries[i].second;
                    if (resets != 0 && i < resets->size() && (*resets)[i] >= kTvBuiltBeforeAny) { noteN[Key(area, entries[i].first)] = (*resets)[i]; builtN[Key(area, entries[i].first)] = (*resets)[i]; }
                }
        }
        last = area;
    }
    /* 1 = the chooser's first call for the town since the read (*has, *ver = its note; *resets (may be 0) = the note's count, or
       kTvNoCount); 0 = already taken, or no area read */
    int Take(const std::string& town, int* has, std::string* ver, int* resets = 0)
    {
        *has = 0;
        if (resets != 0) *resets = kTvNoCount;
        if (last < 0 || !taken.insert(Key(last, town)).second) return 0;
        std::map<int, int>::const_iterator s = source.find(last);
        std::map<Key, std::string>::const_iterator n = note.find(Key(last, town));
        *has = TvNoteFor(s != source.end() ? s->second : (int)kTvNoteNone, n != note.end() ? 1 : 0, n != note.end() ? n->second : std::string(), ver);
        std::map<Key, int>::const_iterator nn = noteN.find(Key(last, town));
        if (resets != 0 && *has && nn != noteN.end()) *resets = nn->second;
        return 1;
    }
    /* countNow: the town's reset count this game knows now; -1 = no record of the town here (TvBuiltResets: built then = built before
       any count, kept with a note = the note's count; none known = the book keeps none) */
    void Built(const std::string& town, int rebuilt, int has, const std::string& noteVer, const std::string& verNow, int countNow = -1)
    {
        if (last < 0) return;
        built[Key(last, town)] = TvAsBuilt(rebuilt, has, noteVer, verNow);
        std::map<Key, int>::const_iterator nn = noteN.find(Key(last, town));
        const int n = TvBuiltResets(rebuilt, has, noteVer, verNow, nn != noteN.end() ? nn->second : kTvNoCount, countNow);
        if (n == kTvNoCount) builtN.erase(Key(last, town)); else builtN[Key(last, town)] = n;
    }
    /* 1 = the version the town's buildings in the area are built with is noted (*ver) */
    int BuiltVer(int area, const std::string& town, std::string* ver) const
    {
        std::map<Key, std::string>::const_iterator it = built.find(Key(area, town));
        if (it == built.end()) return 0;
        *ver = it->second;
        return 1;
    }
    /* 1 = the reset count the town's buildings in the area are built with is known (*n, may be kTvBuiltBeforeAny) */
    int BuiltResets(int area, const std::string& town, int* n) const
    {
        std::map<Key, int>::const_iterator it = builtN.find(Key(area, town));
        if (it == builtN.end()) return 0;
        *n = it->second;
        return 1;
    }
    void For(int area, std::vector<std::pair<std::string, std::string> >* out) const
    {
        out->clear();
        for (std::map<Key, std::string>::const_iterator it = built.lower_bound(Key(area, std::string())); it != built.end() && it->first.first == area; ++it)
            out->push_back(std::make_pair(it->first.second, it->second));
    }
};
/* THIS GAME'S OWN WRITE, PENDING. The world server sends nothing back for an accepted write, so a write stays pending until a record
   of its revision or a later one arrives (the list on the next link, another game's forwarded write) or the world server refuses
   it. 1 = still pending. A write still pending when a link's whole list is here was lost on the way: it is sent again, and the
   world server's revision rule decides it. A REFUSAL (either kind) carries the record the world server holds (rev 0 = none): one holding exactly
   the revision below the pending write cannot be a refusal of that write (it would have been accepted), so it answers an earlier
   write and the pending one stays; any other refusal ends it. A REFUSED_NOT_HOLDER ALWAYS ends it (T-1429 review fold 2): the world
   server does not name this game the area's holder, so the write's future is the HELD change below (TvHeldStep), never this write
   sent again on a later whole list (townver.cpp TvResendMine). */
inline int TvMineKeep(unsigned int kind, unsigned int inRev, unsigned int mineRev)
{
    if (kind == (unsigned int)kTvRefusedNotHolder) return 0;
    if (TvIsRefusal(kind)) return (inRev != 0u && inRev + 1u == mineRev) ? 1 : 0;
    return inRev >= mineRev ? 0 : 1;
}
/* THE HELD CHANGE (T-1429 review fold 1). A game is a town's holder FOR WRITING only when the world server's area map names it for the
   town's area (TvKeySector) - "nobody named, loaded here" is not holdership. A version or owner the engine's chooser decided while the
   map names nobody (the load window: the world server names a holder only at the next unmarked area report), and a write the world
   server refused as REFUSED_NOT_HOLDER, is HELD (its version and owner, as the engine left the town) - no clock: each area map that
   arrives decides it. mapNamesMe / mapNamesOther: from one read of the area map (zones AreaViewTS mine / held; 1 = yes).
     kTvHeldWait  - the map names nobody (or there is no fresh map): stays held
     kTvHeldSend  - the map names this game: written with a fresh revision (stored + 1)
     kTvHeldApply - the map names another game: the held change ends and the stored record goes on (the sweep where the town is not
                    loaded here, else its next switch-on through the "built with" note's rebuild) */
enum { kTvHeldWait = 0, kTvHeldSend = 1, kTvHeldApply = 2 };
inline int TvHeldStep(int mapNamesMe, int mapNamesOther)
{
    if (mapNamesMe == 1) return kTvHeldSend;
    if (mapNamesOther == 1) return kTvHeldApply;
    return kTvHeldWait;
}
/* 1 = an answer from the world server turns this game's waiting write into a HELD change: a REFUSED_NOT_HOLDER of a write it was
   waiting on (never dropped; the next area map decides it as above) */
inline int TvRefusalHolds(unsigned int kind, int hadWaitingWrite) { return (kind == (unsigned int)kTvRefusedNotHolder && hadWaitingWrite) ? 1 : 0; }
/* What a queue (the seed, a held change's send) does after one try to write. sent: TvPublish's answer - kTvPubSent written,
   kTvPubNothing nothing to say (the record already matches), kTvPubCannot could not be sent (no link, an encode or send failure).
   1 = the entry ends; 0 = it is kept - a change that could not be sent is never dropped. */
enum { kTvPubNothing = 0, kTvPubSent = 1, kTvPubCannot = -1 };
inline int TvQueueEnds(int sent) { return sent == kTvPubCannot ? 0 : 1; }

/* WHAT THE CHOOSER DETOUR DOES for one town (townver.cpp TownVerChoose):
     kTvEngineAlone  the engine's chooser untouched: not the main thread, a hook or a read missing, a player-owned town (the engine's
                     own gate), or a game in no world-server world
     kTvRefuse       the stored record is put on first; then the engine's chooser runs but no version may qualify, so it neither
                     switches nor marks the town decided - this game does not run the town's area
     kTvStandIn      a town another player owns (a stand-in faction, which fails the engine's player-faction gate): no version may
                     qualify and nothing is put on
     kTvDecide       the stored record is put on first; then the engine decides and a change is published
   T-1498 (F2215 A): `worldIn` = the world server's record download (its named-character values) is applied here. The holder decides
   only then - the chooser answers named-character conditions from the WORLD's values (townver.cpp detour_tvIsTrue), which are not
   whole before the download; until then the holder is refused like a game that does not run the area (no version qualifies, the
   engine does not list the town as decided), so its next switch-on decides it. */
enum { kTvEngineAlone = 0, kTvRefuse = 1, kTvStandIn = 2, kTvDecide = 3 };
inline int TvChooseMode(int onMain, int hooked, int readOk, int playerOwned, int standIn, int inWorld, int holder, int worldIn = 1)
{
    if (!onMain || !hooked || !readOk || playerOwned || !inWorld) return kTvEngineAlone;
    if (standIn) return kTvStandIn;
    return (holder == 1 && worldIn) ? kTvDecide : kTvRefuse;
}

/* T-640 D1 - THE VERSION ASK (townver.cpp TownVerAskOthers), what the town's next load does before the engine tests anything, from
   the same TvChooseMode inputs (onMain / hooked / readOk taken as checked). The values equal coopt2::kVaNone / kVaApplies / kVaUnread.
     kTvStandIn       none: nothing is put on and no version may qualify, on every game - the walk never waits on it
     kTvEngineAlone   a player-owned town: none (the engine's own player gate refuses every version); no world-server world: unread
                      (the load then runs the engine without owner decision 260, which the ask applies)
     kTvRefuse /      the stored record is put on BEFORE choosing (TvApply), and a record that arrives while the town is loaded is not
     kTvDecide        put on until then: a record whose version differs from the town's now, and that this game can put on, applies;
                      otherwise the engine's own test decides (kTvAskEngine). kTvRefuse lets no version qualify on this game, but the
                      holder's chooser runs the same shared states and its record then reaches this game's next load: tested the same. */
enum { kTvAskUnread = -1, kTvAskNone = 0, kTvAskApplies = 1, kTvAskEngine = 2 };
inline int TvAskBefore(int mode, int playerOwned, int recordDiffers)
{
    if (mode == kTvStandIn) return kTvAskNone;
    if (mode == kTvEngineAlone) return playerOwned ? kTvAskNone : kTvAskUnread;
    if (recordDiffers) return kTvAskApplies;
    return kTvAskEngine;
}

/* THE PLACED-TOWN KEY (zones.cpp TownKey prints exactly this): the town's own record sid and its position rounded to whole metres. */
inline std::string TvKey(const std::string& sid, float x, float z)
{
    char b[48];
    _snprintf(b, sizeof(b) - 1, "@%d,%d", (int)std::floor(x + 0.5f), (int)std::floor(z + 0.5f)); b[sizeof(b) - 1] = 0;
    return sid + b;
}

inline std::string TvFileLine(const TownVer& r)
{
    char n[64]; _snprintf(n, sizeof(n) - 1, "\t%u\t%d\t%u", r.rev, r.slot, r.resets); n[sizeof(n) - 1] = 0;
    return "v2\t" + r.key + "\t" + r.ver + "\t" + r.fac + n;
}
inline bool TvParseLine(const std::string& lineIn, TownVer* out)
{
    std::string line = lineIn;
    if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
    std::vector<std::string> f; size_t at = 0;
    for (;;) { const size_t t = line.find('\t', at); if (t == std::string::npos) { f.push_back(line.substr(at)); break; } f.push_back(line.substr(at, t - at)); at = t + 1; }
    if (!((f.size() == 6 && f[0] == "v1") || (f.size() == 7 && f[0] == "v2")) || f[1].empty() || f[4].empty()) return false;
    for (size_t i = 1; i < 4; ++i) if (!TvCleanStr(f[i])) return false;
    for (size_t i = 0; i < f[4].size(); ++i) if (f[4][i] < '0' || f[4][i] > '9') return false;
    TownVer r; r.key = f[1]; r.ver = f[2]; r.fac = f[3]; r.rev = (unsigned int)strtoul(f[4].c_str(), 0, 10); r.slot = atoi(f[5].c_str());
    if (f.size() == 7)
    {
        if (f[6].empty()) return false;
        for (size_t i = 0; i < f[6].size(); ++i) if (f[6][i] < '0' || f[6][i] > '9') return false;
        r.resets = (unsigned int)strtoul(f[6].c_str(), 0, 10);
    }
    if (r.rev == 0) return false;
    *out = r;
    return true;
}

/* OWNER DECISION 260: "player ally / player enemy" conditions are IGNORED in multiplayer; only the named-character conditions
   (dead / imprisoned / alive, player involved) decide. The engine (WorldEventStateQuery::isTrue 0x9A6F30) answers one world state
   = ALL of its "NPC is", "NPC is NOT", "player ally", "player enemy" terms; the chooser then compares that answer with the
   reference's expected bool and weighs a version by its number of references. "Ignore" is applied per world state, inside the
   chooser only:
     kTvEngine    no standing term                       -> the engine's own answer
     kTvExpected  standing terms only (no NPC term)      -> the reference is met whatever it expects (the answer = its expected bool)
     kTvStripped  NPC terms AND standing terms (none in vanilla) -> the engine's answer with the standing terms removed
   The weight is NOT changed (an ignored reference still counts), so a version keeps the specificity its author gave it. */
enum { kTvEngine = 0, kTvExpected = 1, kTvStripped = 2 };
inline int TvIgnoreAction(unsigned long long npcTerms, unsigned long long standingTerms)
{
    if (standingTerms == 0) return kTvEngine;
    return npcTerms == 0 ? kTvExpected : kTvStripped;
}
/* T-1498 (H-T1498-townrulers, F2215 A): ONE WORLD STATE'S NAMED-CHARACTER TERMS answered from the WORLD's values instead of this
   game's own table, in the engine's own shape (build/decomp_9a6f30.txt:18-133). Each term is one node of the query's "NPC is" list
   (isList = 1; query +0x20 count, +0x18 bucket count, +0x38 buckets) or "NPC is NOT" list (isList = 0; +0x60, +0x58, +0x78): the
   named character's record and the wanted state (0 dead, 1 alive, 2 imprisoned); `state` / `playerInvolved` are the world's values
   for it (no row: 1 / 0). The query's "player did it" byte (+0x140) adds, per term:
     "is"     - the state must equal the wanted one; with the byte set and a wanted state other than ALIVE the player must be involved
     "is NOT" - the state must differ from the wanted one; with the byte set and a wanted ALIVE the player must be involved
   1 = every term holds. Inside the chooser the standing terms are ignored (owner decision 260), so for a world state with any NPC
   term this IS the world state's whole answer. */
struct TvNpcTerm { int isList; int wanted; int state; int playerInvolved; };
inline int TvNpcTermsHold(const TvNpcTerm* t, size_t n, int playerFlag)
{
    for (size_t i = 0; i < n; ++i)
    {
        if (t[i].isList)
        {
            if (t[i].state != t[i].wanted) return 0;
            if (playerFlag && t[i].wanted != 1 && !t[i].playerInvolved) return 0;
        }
        else
        {
            if (t[i].state == t[i].wanted) return 0;
            if (playerFlag && t[i].wanted == 1 && !t[i].playerInvolved) return 0;
        }
    }
    return 1;
}
/* T-1498 CLASS FIX (F2223 design A): every OTHER shared engine decision about a named character asks the WORLD's value too, from
   the any-thread snapshot (worldstate.cpp WsWorldSnapGet), not this game's own table.
   OUTSIDE THE TOWN CHOOSER, WorldEventStateQuery::isTrue (townver.cpp TvOutsideIsTrue) - one world state:
     before the record download is in, a query with no named-character term, or a named character with no world row -> kTvOutEngine
     (the engine's own road: its table, where an absent key is ALIVE as a missing world row is);
     else the named-character terms from the world's values (TvNpcTermsHold): not held -> 0 (the engine stops at the first failing
     term too, decomp_9a6f30); held -> the ally / enemy terms (`standingHold`, 1 when the world state has none; owner decision 260
     applies inside the chooser only), as the engine judges them against THIS game's player faction - or, for a line of a talk with
     another player's character, against that player's faction (TvTalkerAnswer below).
   `hasRow[i]` 1 = the world has a row for term i. */
enum { kTvOutEngine = -1 };
inline int TvOutsideAnswer(int downloadIn, const TvNpcTerm* t, const int* hasRow, size_t n, int playerFlag, int standingHold)
{
    if (!downloadIn || n == 0) return kTvOutEngine;
    for (size_t i = 0; i < n; ++i) if (!hasRow[i]) return kTvOutEngine;
    if (!TvNpcTermsHold(t, n, playerFlag)) return 0;
    return standingHold ? 1 : 0;
}
/* THE QUERY one world state is asked with (WorldEventStateQuery, isTrue's first argument; decomp_9a6f30). isTrue reads only this of it:
   four term lists - "NPC is" +0x18, "NPC is NOT" +0x58, player ally +0xD8, player enemy +0x118 - and the byte +0x140. A list = its bucket
   count, +8 its element count, +0x20 its buckets; the first node is buckets[bucket count]. A node: [0] the next one, [2] the record (a
   standing list: the faction, its FactionRelations at +0x78), [3] the value the term expects (a standing list: one byte). */
const size_t kTvQueryBytes = 0x148, kTvQueryRead = 0x141, kTvQueryAlly = 0xD8, kTvQueryEnemy = 0x118, kTvListCount = 8, kTvListBuckets = 0x20;
const int kTvStandingMax = 256;   /* entries of one standing list walked; more = not read */
typedef char (*TvIsTrueFn)(void* query, void* a2, void* a3, void* a4);
typedef char (*TvIsAllyFn)(void* relations, void* playerFaction, void* a3, void* a4);
typedef char (*TvIsEnemyFn)(void* relations, void* playerFaction);
/* The ally / enemy terms for the player faction fac, as isTrue judges them: each entry's test must equal its expected byte. 1 = read,
   *held = they all hold (1 when there are none); 0 = not read (no faction, no test, a list with no buckets or no end). The query is not
   written; the engine's two tests may add a row to a faction's relations (townver.cpp). The caller guards the reads. */
inline int TvStandingWalk(const void* q, void* fac, TvIsAllyFn isAlly, TvIsEnemyFn isEnemy, void* a3, void* a4, int* held)
{
    const char* const p = (const char*)q;
    *held = 1;
    if (*(const unsigned long long*)(p + kTvQueryAlly + kTvListCount) == 0 && *(const unsigned long long*)(p + kTvQueryEnemy + kTvListCount) == 0) return 1;
    if (fac == 0 || isAlly == 0 || isEnemy == 0) return 0;
    for (int l = 0; l < 2; ++l)
    {
        const char* const list = p + (l == 0 ? kTvQueryAlly : kTvQueryEnemy);
        if (*(const unsigned long long*)(list + kTvListCount) == 0) continue;
        void* const* const buckets = *(void* const* const*)(list + kTvListBuckets);
        if (buckets == 0) return 0;
        int n = 0;
        for (void* const* node = (void* const*)buckets[*(const unsigned long long*)list]; node != 0; node = (void* const*)node[0])
        {
            if (++n > kTvStandingMax) return 0;
            void* const rel = *(void* const*)((const char*)node[2] + 0x78);
            const char got = (l == 0) ? isAlly(rel, fac, a3, a4) : isEnemy(rel, fac);
            if (got != *(const char*)(node + 3)) { *held = 0; return 1; }   /* the engine returns 0 at the first mismatch */
        }
    }
    return 1;
}
/* The named-character terms alone, as the engine judges them: isTrue on a copy of the query whose two standing lists count no element. The
   copy shares the nodes; the query itself is not written. 1 / 0. The caller guards the reads. */
inline int TvNamedAlone(const void* q, TvIsTrueFn isTrue, void* a2, void* a3, void* a4)
{
    unsigned long long copy[kTvQueryBytes / 8];
    std::memcpy(copy, q, kTvQueryRead);
    std::memset((char*)copy + kTvQueryAlly + kTvListCount, 0, 8);
    std::memset((char*)copy + kTvQueryEnemy + kTvListCount, 0, 8);
    return isTrue(copy, a2, a3, a4) != 0 ? 1 : 0;
}
/* THE TALKER'S STANDING (owner decision 2292): a dialogue line tested for another player's character by the game that runs the NPC. A
   world state's ally / enemy terms ask about the talking player's faction, not this game's own. This is the answer wherever
   TvOutsideAnswer is kTvOutEngine (no named-character term, no download, a named character with no world row); the engine cannot give it
   whole, because it judges every term in one call and always with its own player.
     standingHold  the ally / enemy terms against the talker's faction: 1 all hold, 0 one fails, -1 not read
     namedHold     the named-character terms alone, as the engine judges them: 1 / 0, -1 not read; 1 when there are none
   Every term must hold (decomp_9a6f30). A failing standing answers 0 whatever the names say; not read -> kTvOutEngine. */
inline int TvTalkerAnswer(int standingHold, int namedHold)
{
    if (standingHold < 0) return kTvOutEngine;
    if (standingHold == 0) return 0;
    if (namedHold < 0) return kTvOutEngine;
    return namedHold ? 1 : 0;
}
/* UniqueNPCManager::getState 0x5E7D60 asked from inside the raid start check 0x9C4000 or the raid finder 0x9C4FB0 (worldstate.cpp
   detour_getState): the world's state of that named character, or kTvOutEngine (no download, no row: the engine's table). */
inline int TvRaidStateAnswer(int downloadIn, int hasRow, int worldState)
{
    if (!downloadIn || !hasRow || worldState < 0 || worldState > 2) return kTvOutEngine;
    return worldState;
}
/* The two raid readers' own use of that state, modelled for the offline suite:
   finder (decomp_9c4fb0:70-71): a special leader is a target candidate while it is NOT DEAD (alive and imprisoned alike);
   start check (decomp_9c4000:18-56): a kind may start when it lists no special leader or at least one is ALIVE (state 1 only). */
inline int TvFinderTakes(int state) { return state != 0 ? 1 : 0; }
inline int TvMayStartLeaders(const int* states, size_t n)
{
    if (n == 0) return 1;
    for (size_t i = 0; i < n; ++i) if (states[i] == 1) return 1;
    return 0;
}
/* Who asked (worldstate.cpp WsRaidCaller, by the return address): the report's per-caller columns. */
enum { kTvCallRaidStart = 0, kTvCallRaidFinder = 1, kTvCallOther = 2, kTvCallClasses = 3 };
inline const char* TvCallName(int c) { return c == kTvCallRaidStart ? "raidStart" : (c == kTvCallRaidFinder ? "raidFinder" : "other"); }
/* The chooser, modelled for the offline suite (build/decomp_9fe6d0.txt): every reference must be met; the version equal to the
   current one is skipped; weight = number of references, 0 never applies; the best is kept only on a STRICTLY greater weight
   (ties go to the earliest). `npcAnswer` = the answer of the world state's NPC terms (1 when it has none). */
struct TvModelRef { unsigned int npcTerms, standingTerms; int npcAnswer, standingAnswer, expected; };
inline int TvModelRefMet(const TvModelRef& r, int ignoreStandings)
{
    int answer;
    const int act = ignoreStandings ? TvIgnoreAction(r.npcTerms, r.standingTerms) : kTvEngine;
    if (act == kTvExpected) return 1;
    if (act == kTvStripped) answer = r.npcAnswer;
    else answer = (r.npcAnswer && (r.standingTerms == 0 || r.standingAnswer)) ? 1 : 0;
    return answer == r.expected ? 1 : 0;
}
inline int TvModelChoose(const std::vector<std::vector<TvModelRef> >& cands, int current, int ignoreStandings)
{
    int best = -1; size_t bestW = 0;
    for (size_t c = 0; c < cands.size(); ++c)
    {
        if ((int)c == current || cands[c].empty()) continue;
        int ok = 1;
        for (size_t i = 0; i < cands[c].size() && ok; ++i) ok = TvModelRefMet(cands[c][i], ignoreStandings);
        if (ok && cands[c].size() > bestW) { best = (int)c; bestW = cands[c].size(); }
    }
    return best;
}

}   /* namespace cooptv */

#endif

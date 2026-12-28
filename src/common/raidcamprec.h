#pragma once
/* src/common/raidcamprec.h - ONE RAID CAMPAIGN AS ONE WORLD-SERVER RECORD (T-1555, F2386 design A with C's claim-first step, manager
 * 2026-12-02), modelled on raidrollrec.h (the stand-in roller's record) and towntime.h.
 *
 * A raid campaign (a faction war manager's campaign object: kind, target, phase +0xC0, times +0x18 / +0x20, squads) lived only in the
 * memory and save of the game whose war manager started it (F2386, Read): a restart reloaded it unchecked, a crash lost every change
 * since that game's save, and another game could not see it - a rejoining player's own war manager rolled a second raid at a base
 * another game's raid already targeted (F2201 Confirmed, F2202 Read). Each campaign is now one record on the world server, written by
 * its starting game at each change (start, phase change, a squad joining or taken out, removal), read by every game.
 *
 * THE ID: raidcamp.<starter slot>.<serial>.<start hour, 16 hex digits>.<faction sid>
 *   - starter slot: the player slot of the game whose war manager started it (a profile keeps its slot for good - profiles.h);
 *   - serial: the campaign's number +0x08, taken from its war manager's counter at the start (decomp_9c8960:56-57). The save keeps the
 *     counter ('fwc id', decomp_9c59c0:36-38; load decomp_9c8ef0:86-90) and the load matches the squads' map to campaigns by this
 *     number (decomp_9c8ef0:427-430) - so it is the campaign's own number across its game's save and load (Read);
 *   - start hour: the raw bits of the in-game hour the start hook saw. A crash reload rewinds the counter (Inferred), so a number can
 *     be given again to a new campaign; the start hour makes that a new id, never a revived old record (manager 2026-12-02, item 3).
 *     The campaign's own times +0x18 / +0x20 are NOT used: the update rewrites both at every phase change (decomp_9c6220:89-90, 126-127);
 *   - faction sid: the raiding faction's GameData string id (last: a sid may hold dots).
 *
 * THE BYTES (the `.platoon` file on the world server, message 28 RECORD, sent at position 0,0,0 so it is placed in no area and goes
 * to every game), little-endian:
 *   u32 'RCM1' | u32 format | u32 generation | i32 writer slot | i32 starter slot | str faction | u32 serial | u64 start (raw f64) |
 *   str kind (the campaign kind's GameData sid) | str target (the target town's GameData sid) | i32 target owner slot (-1 = not a
 *   player's) | f32 tx | f32 tz (the target's ground spot) | i32 phase (0 travelling, 1 assault, 2 over) | f64 t18 | f64 t20 |
 *   u32 n (0..kRcSquadsMax) | n x str squad | (format 2 and 3) key targetKey | (format 3 only) key homeKey | f64 due | key
 *   targetFaction | u32 campSerial. Each str = u32 length (1..kRcSidMax) + bytes, no control byte; a key = u32 length (0..kRcKeyMax)
 *   + bytes, no control byte (targetFaction at most kRcSidMax). Nothing follows. Formats 1 (no key) and 2 (no format-3 tail) are still
 *   read, the missing fields empty / 0; every write is format 3.
 *
 * T-1555 QUEUED CAMPAIGNS (F2411 design c, protocol 188): a campaign the engine queues to start later (the war manager's waiting list
 *   +0xC0 count / +0xC8 items, filled by 0x9C8540 - the dialogue, the end / defeat follow-ups, the start's ally follow-up - and drained
 *   by the war manager's update 0x9CA440) is a record in phase kPhWaiting from the queue: kind = the campaign template's data sid,
 *   target / targetKey / targetOwner / tx / tz = the target town as at a start, homeKey = the raiders' home town's key (the same key
 *   road as the target's: an outpost key or the placed-town key, decisions 2005 / 2006), due = the entry's due time in the war
 *   manager's own clock (the value 0x791080 compares, decomp_9ca440:98; decomp_9c8540:134-137 makes it now + a random delay),
 *   targetFaction = the target faction's sid (the entry's +0x50), campSerial = 0. When the writing game's drain starts the entry, the
 *   SAME record becomes the campaign's (phase travel, campSerial = the engine's campaign number - the load's match for it); when the
 *   engine drops the entry unstarted (10 push-backs, decomp_9ca440:102-127; 100 failed starts, :155-157) the record goes over. A
 *   waiting record is BUSY wherever a live one is (RcBusy: the busy tests and the world server's claim), so a queued raid holds its
 *   town against a rolled start as a running one does. Against ANOTHER QUEUED campaign a busy record holds the town only for its own
 *   kind (RcClaimHolds): the engine's queue refuses the same kind for the same town and nothing else (decomp_9c8540:55-90), and a visit
 *   or attack a player has paid for in a talk must not vanish because another kind is on its way there. The two then follow each
 *   other: the queued one waits at its start while another game's campaign of another kind is live there (RcPromoteWaits), at most
 *   kRcPromoteWaitHours past its due and only while that campaign's game is connected.
 *   ITS ID: raidcamp.<starter>.<queue serial>.<due at the queue, raw f64>.<faction>, the queue serial = a hash of (kind, target, home)
 *   with bit 31 set (RcQueueSerial). An engine campaign number is a per-faction counter that counts up from the save's value
 *   (decomp_9c8960:56-57) and never comes near 2^31 (Inferred), so a queue id and a started campaign's id never meet.
 *   ADOPTION: a waiting record past its due whose writer's game is not connected is taken over by ONE game - the target base's owner's
 *   when it is a connected player's base, else the target area's holder (RcAdopter, the start's holder rule F2386 / F2402); it
 *   re-queues the entry through the engine's own 0x9C8540 with the record's due and becomes the writer (the world server's judge:
 *   RcAdoptMayWrite).
 *   Cut short, unknown marker / format, a field out of range or bytes after the last field = REFUSED.
 *
 * THE TARGET'S KEY (targetKey), fixed when the campaign is claimed and never changed after: the town's data-record name alone does not
 *   tell towns apart - every player town is founded from one record and NPC town names repeat. A player's town: "outpost:<id>" with the
 *   world server's outpost id; any other town: the placed-town key (townverwire.h TvKey: record name + whole-metre position); EMPTY
 *   when not known (a player town whose outpost id is not known yet, a format-1 record). Two records hold the same target by
 *   RcSameTarget: both keys known - the keys equal; a key missing on a player's town - the same owner (the per-owner rule); otherwise
 *   the record name.
 *
 * THE WORLD SERVER'S RULE (RaidCampJudgeWrite) - one writer per campaign, compare-and-set:
 *   - the record names the sender as its writer, and its own fields make its id;
 *   - FIRST WRITE (no stored record): only from the starter; a live one (phase 0 / 1) is refused while another LIVE record holds the
 *     same faction and target (RcSameTarget) - THE CLAIM: the first live record per (faction, target base) wins (kBrRefuseSeedExists);
 *     one from a queue, waiting or started, only while another game's busy record of the same kind does (RcClaimHolds, both rules);
 *   - LATER WRITES: only from the stored writer - the starting game (review fold B: no hand-over; a record stays live while its
 *     starter's game is away, as single player keeps the raid in the save, and the starter's load resumes it); the kind and the target
 *     (its name and its key) never change; a generation above the stored one (the same bytes at the stored generation = a repeat); an OVER record is final.
 *   - THE STAND-IN CLOSE (T-1555 re-check fold): a STAND-IN record (its starter is not its target base's owner - the stand-in roller on
 *     the starter's game raided an offline player's base) may be closed by the TARGET BASE'S OWNER while the starter's game is not
 *     connected (RcOwnerMayClose): an over write naming the owner as writer, above the stored generation, nothing else changed. In
 *     single-player terms the owner's own war manager owns raids on its bases; a stand-in raid exists only while the owner was away -
 *     a starter that left for good would otherwise hold that faction off the owner's bases for ever. A starter that is its target's
 *     owner is never closed by another game (a raid paused in its own save, as single player).
 *   - never removed by a game. A refused write is answered with BOX_REFUSE; a refusal as older, at the stored generation or not the
 *     writer is also answered with the stored record (the game learns who writes it, or that it is over).
 *
 * THE GAME (src/coop-plugin/towngen.cpp, the RAIDREC block): the start hook skips the engine's start only while a live record of
 * another campaign holds (faction, target); before the records are all in it lets the start go (review fold A: the engine moved its
 * 6 h timer already - a skip would lose that raid) and the records-in check claims it then. A campaign's first write is its claim -
 * refused, the campaign goes through the engine's own removal. Every busy test reads the live records. At load, a campaign of the save
 * is matched to the record of its (faction, number) with the latest start hour AT OR BEFORE the loaded clock (review fold C); over or
 * written by another game = removed through the engine's own removal; none = claimed; this game's live records of that faction not
 * matched - started after the loaded clock (dead before a crash), or whose campaign the save does not hold - are closed.
 *
 * Pure: no engine memory, no Windows, no globals. C++03 (VS2010 v100).
 */

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "boxrec.h"   /* the byte helpers and the refusal reasons */

namespace raidcamprec {

const unsigned int kProtocol = 232;            /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187: the world-server protocol (187 carried the raid campaign target key first; 185 raid campaign records; 184 on its branch before T-1547 merged) */

const unsigned int kRcMarker = 0x314D4352u;    /* 'R','C','M','1' little-endian */
const unsigned int kRcFormat = 3u;             /* written: the target key, then the queued campaign's fields (T-1555 queued campaigns) */
const unsigned int kRcFormatKey = 2u;          /* still read: the target key at the end, no queued fields */
const unsigned int kRcFormatNoKey = 1u;        /* still read: no target key */
const unsigned int kRcSidMax = 96u;
const unsigned int kRcKeyMax = 128u;           /* a record name (kRcSidMax) and "@x,z" in whole metres fit */
const unsigned int kRcSquadsMax = 64u;
const unsigned int kRcMaxBytes = 16384u;
const double kRcTimeMax = 1e9;
enum { kPhTravel = 0, kPhAssault = 1, kPhOver = 2, kPhWaiting = 3 };   /* kPhWaiting: a queued campaign not yet started (T-1555 queued campaigns) */
const unsigned int kRcQueueBit = 0x80000000u;   /* a queue id's serial has it; an engine campaign number never does (Inferred, see QUEUED CAMPAIGNS) */
const int kRcOk = 0, kRcShort = 1, kRcBadMarker = 2, kRcBadFormat = 3, kRcBadRecord = 4, kRcTrailing = 5, kRcTooBig = 6;

struct RaidCampRec
{
    unsigned int generation;
    int writerSlot, starterSlot;
    std::string faction;
    unsigned int serial;
    unsigned long long startRaw;     /* the start hour's raw f64 bits */
    std::string kind, target;
    int targetOwner;                 /* the target's player slot; -1 = not a player's */
    float tx, tz;
    int phase;
    double t18, t20;
    std::vector<std::string> squads;
    std::string targetKey;           /* the target's key fixed at the claim (THE TARGET'S KEY above); empty = not known */
    std::string homeKey;             /* format 3: the raiders' home town's key (a queued campaign's); empty = not known */
    double due;                      /* format 3: a queued campaign's due time (the war manager's clock); 0 = none */
    std::string targetFaction;       /* format 3: the target faction's sid (a queued campaign's); empty = not known */
    unsigned int campSerial;         /* format 3: the engine's campaign number once a queued campaign started; 0 = none */
    RaidCampRec() : generation(0), writerSlot(0), starterSlot(0), serial(0), startRaw(0), targetOwner(-1), tx(0.0f), tz(0.0f), phase(kPhTravel), t18(0.0), t20(0.0), due(0.0), campSerial(0) {}
};

inline double RcRawD(unsigned long long r) { double d; std::memcpy(&d, &r, 8); return d; }
inline unsigned long long RcDRaw(double d) { unsigned long long r; std::memcpy(&r, &d, 8); return r; }
inline bool RcSidOk(const std::string& s)
{
    if (s.empty() || s.size() > kRcSidMax) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7F) return false;
    return true;
}
/* a target key: empty, or up to kRcKeyMax bytes with no control byte */
inline bool RcKeyOk(const std::string& s)
{
    if (s.size() > kRcKeyMax) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7F) return false;
    return true;
}
/* a player's town's key: its world-server outpost id; 0 (not known) = empty */
inline std::string RcOutpostKey(unsigned int outpostId)
{
    if (outpostId == 0) return std::string();
    char b[32];
    std::sprintf(b, "outpost:%u", outpostId);
    return std::string(b);
}
/* the outpost id a target key names; 0 = it names none (a placed town's key, or empty) */
inline unsigned int RcOutpostOfKey(const std::string& key)
{
    unsigned int id = 0;
    if (key.compare(0, 8, "outpost:") != 0 || key.size() < 9 || key.size() > 18) return 0;
    for (size_t i = 8; i < key.size(); ++i) { if (key[i] < '0' || key[i] > '9') return 0; id = id * 10u + (unsigned int)(key[i] - '0'); }
    return RcOutpostKey(id) == key ? id : 0;
}
inline bool RcHourOk(double h) { return h == h && h >= 0.0 && h <= kRcTimeMax; }
inline bool RcTimeOk(double t) { return t == t && t >= -kRcTimeMax && t <= kRcTimeMax; }
inline bool RcPosOk(float v) { return v == v && v > -1.0e7f && v < 1.0e7f; }

/* ---- the id ---- */
inline std::string MakeRaidCampId(int starterSlot, unsigned int serial, unsigned long long startRaw, const std::string& factionSid)
{
    if (!coopbrec::BrSlotOk(starterSlot) || !RcSidOk(factionSid) || !RcHourOk(RcRawD(startRaw))) return std::string();
    char b[80];
    std::sprintf(b, "raidcamp.%d.%u.%08X%08X.", starterSlot, serial, (unsigned int)(startRaw >> 32), (unsigned int)(startRaw & 0xFFFFFFFFull));
    return std::string(b) + factionSid;
}
inline std::string RaidCampIdOf(const RaidCampRec& r) { return MakeRaidCampId(r.starterSlot, r.serial, r.startRaw, r.faction); }
/* any spelling of the prefix counts (file names ignore case); only the spelling MakeRaidCampId makes parses */
inline bool IsRaidCampId(const std::string& id)
{
    static const char kPrefix[] = "raidcamp.";
    if (id.size() < 9) return false;
    for (size_t i = 0; i < 9; ++i) { char c = id[i]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != kPrefix[i]) return false; }
    return true;
}
/* 1 = exactly a spelling MakeRaidCampId makes (its parts into the pointers that are not 0); 0 = not one */
inline int RaidCampIdParse(const std::string& id, int* starterSlot, unsigned int* serial, unsigned long long* startRaw, std::string* factionSid)
{
    if (id.size() < 9 || id.compare(0, 9, "raidcamp.") != 0) return 0;
    size_t at = 9;
    unsigned long long n[2] = { 0, 0 };
    for (int f = 0; f < 2; ++f)
    {
        const size_t s = at;
        while (at < id.size() && id[at] >= '0' && id[at] <= '9' && at - s < 10) { n[f] = n[f] * 10 + (unsigned)(id[at] - '0'); ++at; }
        if (at == s || at >= id.size() || id[at] != '.') return 0;
        ++at;
    }
    if (id.size() < at + 17 || id[at + 16] != '.') return 0;
    unsigned long long raw = 0;
    for (size_t i = 0; i < 16; ++i)
    {
        const char c = id[at + i];
        const int v = (c >= '0' && c <= '9') ? c - '0' : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
        if (v < 0) return 0;
        raw = (raw << 4) | (unsigned long long)v;
    }
    const std::string rest = id.substr(at + 17);
    if (n[0] > (unsigned long long)coopbrec::kBrMaxSlot || n[1] > 0xFFFFFFFFull) return 0;
    if (MakeRaidCampId((int)n[0], (unsigned int)n[1], raw, rest) != id) return 0;   /* no leading zero, slot and hour valid, sid valid */
    if (starterSlot) *starterSlot = (int)n[0];
    if (serial) *serial = (unsigned int)n[1];
    if (startRaw) *startRaw = raw;
    if (factionSid) *factionSid = rest;
    return 1;
}

/* ---- validity and bytes ---- */
inline bool RaidCampRecValid(const RaidCampRec& r)
{
    if (!coopbrec::BrSlotOk(r.writerSlot) || RaidCampIdOf(r).empty()) return false;
    if (!RcSidOk(r.kind) || !RcSidOk(r.target)) return false;
    if (r.targetOwner < -1 || r.targetOwner > (int)coopbrec::kBrMaxSlot) return false;
    if (!RcPosOk(r.tx) || !RcPosOk(r.tz) || r.phase < kPhTravel || r.phase > kPhWaiting || !RcTimeOk(r.t18) || !RcTimeOk(r.t20)) return false;
    if (!RcTimeOk(r.due) || !RcKeyOk(r.homeKey) || !(r.targetFaction.empty() || RcSidOk(r.targetFaction))) return false;
    if (r.squads.size() > kRcSquadsMax) return false;
    for (size_t i = 0; i < r.squads.size(); ++i) if (!RcSidOk(r.squads[i])) return false;
    return RcKeyOk(r.targetKey);
}
inline void RcPutF64(std::vector<char>* b, double d) { coopbrec::BrPutU64(b, RcDRaw(d)); }
inline void RcPutF32(std::vector<char>* b, float f) { unsigned int u = 0; std::memcpy(&u, &f, 4); coopbrec::BrPutU32(b, u); }
inline bool RcGetF64(const char* p, size_t size, size_t* off, double* d) { unsigned long long u = 0; if (!coopbrec::BrGet8(p, size, off, &u)) return false; *d = RcRawD(u); return true; }
inline bool RcGetF32(const char* p, size_t size, size_t* off, float* f) { unsigned int u = 0; if (!coopbrec::BrGet4(p, size, off, &u)) return false; std::memcpy(f, &u, 4); return true; }
inline bool RcGetStr(const char* p, size_t size, size_t* off, std::string* s, int* bad)
{
    unsigned int len = 0;
    if (!coopbrec::BrGet4(p, size, off, &len)) return false;
    if (len == 0 || len > kRcSidMax) { *bad = 1; return false; }
    if (size - *off < (size_t)len) return false;
    s->assign(p + *off, len);
    *off += len;
    return true;
}
inline void RcPutKey(std::vector<char>* b, const std::string& k) { coopbrec::BrPutU32(b, (unsigned int)k.size()); b->insert(b->end(), k.begin(), k.end()); }
/* a key: u32 length (0..cap) + bytes; 0 cut short, -1 over the cap, 1 read */
inline int RcGetKey(const char* p, size_t size, size_t* off, std::string* k, unsigned int cap)
{
    unsigned int len = 0;
    if (!coopbrec::BrGet4(p, size, off, &len)) return 0;
    if (len > cap) return -1;
    if (size - *off < (size_t)len) return 0;
    k->assign(p + *off, len);
    *off += len;
    return 1;
}
/* false = nothing written (*out emptied): the record breaks RaidCampRecValid */
inline bool EncodeRaidCampRec(std::vector<char>* out, const RaidCampRec& r)
{
    if (out == 0) return false;
    out->clear();
    if (!RaidCampRecValid(r)) return false;
    coopbrec::BrPutU32(out, kRcMarker);
    coopbrec::BrPutU32(out, kRcFormat);
    coopbrec::BrPutU32(out, r.generation);
    coopbrec::BrPutU32(out, (unsigned int)r.writerSlot);
    coopbrec::BrPutU32(out, (unsigned int)r.starterSlot);
    coopbrec::BrPutStr(out, r.faction);
    coopbrec::BrPutU32(out, r.serial);
    coopbrec::BrPutU64(out, r.startRaw);
    coopbrec::BrPutStr(out, r.kind);
    coopbrec::BrPutStr(out, r.target);
    coopbrec::BrPutU32(out, (unsigned int)r.targetOwner);
    RcPutF32(out, r.tx);
    RcPutF32(out, r.tz);
    coopbrec::BrPutU32(out, (unsigned int)r.phase);
    RcPutF64(out, r.t18);
    RcPutF64(out, r.t20);
    coopbrec::BrPutU32(out, (unsigned int)r.squads.size());
    for (size_t i = 0; i < r.squads.size(); ++i) coopbrec::BrPutStr(out, r.squads[i]);
    RcPutKey(out, r.targetKey);   /* the key may be empty: its length alone */
    RcPutKey(out, r.homeKey);     /* format 3: the queued campaign's fields */
    RcPutF64(out, r.due);
    RcPutKey(out, r.targetFaction);
    coopbrec::BrPutU32(out, r.campSerial);
    return true;
}
/* kRcOk: *out holds the record; anything else: refused, *out untouched */
inline int DecodeRaidCampRec(const char* p, size_t size, RaidCampRec* out)
{
    if (p == 0 || size < 8u) return kRcShort;
    if (size > (size_t)kRcMaxBytes) return kRcTooBig;
    size_t off = 0;
    unsigned int marker = 0, format = 0;
    RaidCampRec r;
    coopbrec::BrGet4(p, size, &off, &marker);
    if (marker != kRcMarker) return kRcBadMarker;
    coopbrec::BrGet4(p, size, &off, &format);
    if (format != kRcFormat && format != kRcFormatKey && format != kRcFormatNoKey) return kRcBadFormat;
    if (!coopbrec::BrGet4(p, size, &off, &r.generation) || !coopbrec::BrGet4(p, size, &off, &r.writerSlot) || !coopbrec::BrGet4(p, size, &off, &r.starterSlot))
        return kRcShort;
    int bad = 0;
    if (!RcGetStr(p, size, &off, &r.faction, &bad)) return bad ? kRcBadRecord : kRcShort;
    if (!coopbrec::BrGet4(p, size, &off, &r.serial) || !coopbrec::BrGet8(p, size, &off, &r.startRaw)) return kRcShort;
    if (!RcGetStr(p, size, &off, &r.kind, &bad)) return bad ? kRcBadRecord : kRcShort;
    if (!RcGetStr(p, size, &off, &r.target, &bad)) return bad ? kRcBadRecord : kRcShort;
    if (!coopbrec::BrGet4(p, size, &off, &r.targetOwner) || !RcGetF32(p, size, &off, &r.tx) || !RcGetF32(p, size, &off, &r.tz)
        || !coopbrec::BrGet4(p, size, &off, &r.phase) || !RcGetF64(p, size, &off, &r.t18) || !RcGetF64(p, size, &off, &r.t20)) return kRcShort;
    unsigned int n = 0;
    if (!coopbrec::BrGet4(p, size, &off, &n)) return kRcShort;
    if (n > kRcSquadsMax) return kRcBadRecord;
    for (unsigned int i = 0; i < n; ++i)
    {
        std::string s;
        if (!RcGetStr(p, size, &off, &s, &bad)) return bad ? kRcBadRecord : kRcShort;
        r.squads.push_back(s);
    }
    if (format >= kRcFormatKey)
    {
        const int k = RcGetKey(p, size, &off, &r.targetKey, kRcKeyMax);
        if (k <= 0) return k < 0 ? kRcBadRecord : kRcShort;
    }
    if (format >= kRcFormat)
    {
        int k = RcGetKey(p, size, &off, &r.homeKey, kRcKeyMax);
        if (k <= 0) return k < 0 ? kRcBadRecord : kRcShort;
        if (!RcGetF64(p, size, &off, &r.due)) return kRcShort;
        k = RcGetKey(p, size, &off, &r.targetFaction, kRcSidMax);
        if (k <= 0) return k < 0 ? kRcBadRecord : kRcShort;
        if (!coopbrec::BrGet4(p, size, &off, &r.campSerial)) return kRcShort;
    }
    if (off != size) return kRcTrailing;
    if (!RaidCampRecValid(r)) return kRcBadRecord;
    if (out) *out = r;
    return kRcOk;
}
inline const char* RaidCampDecodeWhy(int why)
{
    return why == kRcOk ? "ok" : why == kRcShort ? "cut short" : why == kRcBadMarker ? "not a raid campaign record (wrong marker)"
         : why == kRcBadFormat ? "an unknown format" : why == kRcBadRecord ? "a field out of range" : why == kRcTrailing ? "bytes after the last field"
         : why == kRcTooBig ? "larger than the byte cap" : "malformed";
}
inline int RcLive(const RaidCampRec& r) { return (r.phase == kPhTravel || r.phase == kPhAssault) ? 1 : 0; }
/* T-1555 queued campaigns: a queued campaign not yet started */
inline int RcWaiting(const RaidCampRec& r) { return r.phase == kPhWaiting ? 1 : 0; }
/* BUSY: live or waiting - a queued raid holds its town as a running one does (the busy tests and the world server's claim) */
inline int RcBusy(const RaidCampRec& r) { return (RcLive(r) != 0 || RcWaiting(r) != 0) ? 1 : 0; }
/* THE SAME TARGET - the busy test (the game) and the claim (the world server) ask the same question: 1 = raiders fa at target (ta
   record name, ka key, oa owner slot) and raiders fb at (tb, kb, ob) are the same raiders at the same town. Both keys known: the keys
   equal. A key missing and a player's town on either side: the same owner (the per-owner rule - a player's base is never told apart by
   its record name, which every player town shares). Otherwise (no key, no player's town): the record name. */
inline int RcSameTarget(const std::string& fa, const std::string& ta, const std::string& ka, int oa,
                        const std::string& fb, const std::string& tb, const std::string& kb, int ob)
{
    if (fa != fb) return 0;
    if (!ka.empty() && !kb.empty()) return ka == kb ? 1 : 0;
    if (oa >= 0 || ob >= 0) return oa == ob ? 1 : 0;
    return ta == tb ? 1 : 0;
}
inline int RcSameTargetOf(const RaidCampRec& a, const RaidCampRec& b) { return RcSameTarget(a.faction, a.target, a.targetKey, a.targetOwner, b.faction, b.target, b.targetKey, b.targetOwner); }
/* THE STAND-IN CLOSE (T-1555 re-check fold): 1 = slot `closer` may close the live record `r` - a stand-in record (its starter is not the
   target base's owner, the target is a player's), `closer` is that owner, the record still written by its starter, and the starter's
   game is not connected (starterPresent 0). The world server's judge and the owner's game ask the same question. */
/* T-1555 queued campaigns review fold L3: the game that RUNS a record's campaign - its starter, or for a queue-id record (one that may
   have been adopted) its writer. The stand-in close and its presence test key on it */
inline int RcRunnerSlot(const RaidCampRec& r) { return (r.serial & kRcQueueBit) != 0 ? r.writerSlot : r.starterSlot; }
/* starterPresent: the RUNNER's game (RcRunnerSlot) is connected */
inline int RcOwnerMayClose(const RaidCampRec& r, int closer, int starterPresent)
{
    const int runner = RcRunnerSlot(r);
    return (RcLive(r) != 0 && r.targetOwner >= 0 && r.targetOwner != runner && closer == r.targetOwner && r.writerSlot == runner
            && starterPresent == 0) ? 1 : 0;
}

/* ---- T-1555 queued campaigns: the waiting record's pure decisions ---- */
/* THE QUEUE SERIAL: FNV-1a over (kind, target, home) with kRcQueueBit set - a queue id's serial; targetWho = the target's key, or its
   record name when no key is known */
inline unsigned int RcQueueSerial(const std::string& kind, const std::string& targetWho, const std::string& homeKey)
{
    unsigned int h = 2166136261u;
    const std::string* parts[3] = { &kind, &targetWho, &homeKey };
    for (int i = 0; i < 3; ++i)
    {
        for (size_t k = 0; k < parts[i]->size(); ++k) { h ^= (unsigned char)(*parts[i])[k]; h *= 16777619u; }
        h ^= 0x1Fu; h *= 16777619u;   /* a separator: ("ab","c") is not ("a","bc") */
    }
    return h | kRcQueueBit;
}
inline int RcIsQueueSerial(unsigned int serial) { return (serial & kRcQueueBit) != 0 ? 1 : 0; }
/* a queued campaign's id: raidcamp.<starter>.<queue serial>.<due at the queue>.<faction>; empty = not makeable */
inline std::string MakeRaidQueueId(int starterSlot, const std::string& kind, const std::string& targetWho, const std::string& homeKey, double due, const std::string& factionSid)
{
    return MakeRaidCampId(starterSlot, RcQueueSerial(kind, targetWho, homeKey), RcDRaw(due), factionSid);
}
/* the same queued campaign: the raiders, the template and the target (RcSameTarget) - the engine keeps one entry per (template,
   target) in a war manager (decomp_9c8540:55-90) */
inline int RcSameQueue(const RaidCampRec& r, const std::string& fsid, const std::string& kind, const std::string& tsid, const std::string& tkey, int towner)
{
    return (r.kind == kind && RcSameTarget(r.faction, r.target, r.targetKey, r.targetOwner, fsid, tsid, tkey, towner) != 0) ? 1 : 0;
}
/* THE PROMOTION: 1 = r is this game's waiting record of the entry its drain now starts (the same raiders, template and target) - the
   start is claimed under r's id, and r is not counted against it */
inline int RcPromoteMatch(const RaidCampRec& r, int me, const std::string& fsid, const std::string& kind, const std::string& tsid, const std::string& tkey, int towner)
{
    return (RcWaiting(r) != 0 && me >= 0 && r.writerSlot == me && RcSameQueue(r, fsid, kind, tsid, tkey, towner) != 0) ? 1 : 0;
}
/* THE LOAD / RECORDS-IN, a local waiting entry: exact = a record of this entry (same raiders, template, target and due) - its phase and
   whether this game writes it; mineWaiting = this game's waiting record of the same raiders, template and target (the due moved by a
   push-back); heldOther = another game's busy record holds it (RcClaimHolds). kWlKeep: tracked under its record; kWlWrite: a new
   waiting record (a local entry with no record); kWlDrop: the entry goes (its record is live, over or another game's - an older
   save cannot raid twice) */
enum { kWlKeep = 0, kWlWrite = 1, kWlDrop = 2 };
inline int RcWaitLocalDecide(int exact, int exactPhase, int exactWriterMe, int mineWaiting, int heldOther)
{
    if (exact != 0) return (exactPhase == kPhWaiting && exactWriterMe != 0) ? kWlKeep : kWlDrop;
    if (mineWaiting != 0) return kWlKeep;
    return heldOther != 0 ? kWlDrop : kWlWrite;
}
/* THE LOAD, a waiting record: 1 = this game writes it and its war manager has no entry for it (a crash after the queue) - re-queued
   through the engine's own 0x9C8540 with the record's due */
inline int RcWaitReAdd(const RaidCampRec& r, int me, int haveLocal) { return (RcWaiting(r) != 0 && me >= 0 && r.writerSlot == me && haveLocal == 0) ? 1 : 0; }
/* REVIEW FOLD M3 - AN ENTRY'S OWN RECORD: the queue serial its fields make, and its due between the id's due (the queue's) and the
   record's due (push-backs only move it later) - so a reloaded older save's entry finds its record whatever push-backs followed */
inline int RcQueueEntryMatches(const RaidCampRec& v, unsigned int entrySerial, double entryDue)
{
    return (RcIsQueueSerial(v.serial) != 0 && v.serial == entrySerial && entryDue == entryDue && RcRawD(v.startRaw) <= entryDue && entryDue <= v.due) ? 1 : 0;
}
/* A QUEUED CAMPAIGN'S TURN, one record: 1 = this game's (slot me) queued entry of `kind`, due at `due`, waits because v - a record of the
   same raiders at the same town, which the caller has checked - is another game's LIVE campaign of another kind. It never waits for
   ever: not when the game that runs v is away (runnerPresent 0), not later than kRcPromoteWaitHours past the due, not without a clock
   (now NaN) - then the two run side by side, as the engine lets two kinds do within one game. A WAITING record of another kind never
   holds it: two waiting records would hold each other. The same kind is not judged here (RcHoldsStart refuses it) */
const double kRcPromoteWaitHours = 24.0;
inline int RcPromoteWaits(const RaidCampRec& v, int me, const std::string& kind, int runnerPresent, double now, double due)
{
    if (RcLive(v) == 0 || me < 0 || v.writerSlot == me || v.kind == kind || runnerPresent == 0) return 0;
    return now - due <= kRcPromoteWaitHours ? 1 : 0;
}
/* REVIEW FOLD M1 - THE START'S BUSY TEST, one record: 1 = busy record v of these raiders at this town refuses the start. promotingMe:
   this game's slot when the start is the PROMOTION of its own queued entry of `kind` - then a record this game writes does not refuse it
   (the world server's claim exempts them the same way, RcClaimOwnQueue), another game's of the same kind does, and one of another kind
   only while the entry waits for it (waits: RcPromoteWaits); -1 for any other start (a rolled or direct one): every busy record refuses */
inline int RcHoldsStart(const RaidCampRec& v, const std::string& fsid, const std::string& kind, const std::string& tsid, const std::string& tkey, int towner, int promotingMe, int waits)
{
    if (RcBusy(v) == 0 || RcSameTarget(v.faction, v.target, v.targetKey, v.targetOwner, fsid, tsid, tkey, towner) == 0) return 0;
    if (promotingMe < 0) return 1;
    if (v.writerSlot == promotingMe) return 0;
    return (v.kind == kind || waits != 0) ? 1 : 0;
}
/* 1 = w went through a game's queue: it waits there, or it started from there - its id's serial is a queue serial. A queued campaign
   that started while the world server could not be reached arrives as a first write already on its way. The serial is certain to mean
   this: RcQueueSerial alone sets kRcQueueBit, and an engine number counts up by one a campaign from 0 (kRcQueueBit's note) */
inline int RcCameFromQueue(const RaidCampRec& w) { return (RcWaiting(w) != 0 || RcIsQueueSerial(w.serial) != 0) ? 1 : 0; }
/* THE WORLD SERVER'S CLAIM: 1 = stored record s does not hold queued write w's claim because the same game writes both - within one
   game the engine's own queue test decides (decomp_9c8540:55-90), and a follow-up queued while its campaign's record is live is that
   game's own */
inline int RcClaimOwnQueue(const RaidCampRec& s, const RaidCampRec& w) { return (RcCameFromQueue(w) != 0 && s.writerSlot == w.writerSlot) ? 1 : 0; }
/* THE CLAIM, one record - the world server's judge of a first write w and the game's own test of an entry just queued ask this same
   question: 1 = busy record s holds the town against w. A w from a queue (RcCameFromQueue): only another game's record of the same
   raiders, kind and target; any other w, a rolled or direct start: any busy record of the same raiders at the same target */
inline int RcClaimHolds(const RaidCampRec& s, const RaidCampRec& w)
{
    if (RcBusy(s) == 0 || RcClaimOwnQueue(s, w) != 0) return 0;
    if (RcCameFromQueue(w) != 0) return RcSameQueue(s, w.faction, w.kind, w.target, w.targetKey, w.targetOwner);
    return RcSameTargetOf(s, w);
}
/* REVIEW FOLD L1 - a waiting record this game writes whose entry is gone or cannot be queued again: *out = it over. 0 = not this
   game's waiting record */
inline int RcWaitCloseWrite(const RaidCampRec& v, int me, RaidCampRec* out)
{
    if (RcWaiting(v) == 0 || me < 0 || v.writerSlot != me) return 0;
    *out = v; out->phase = kPhOver;
    return 1;
}
/* REVIEW FOLDS M2 / L2 - THE HELD DRAIN: kHoldAll = every waiting entry's start waits (the records not all in - at most maxMs, then it
   gives up until the records are in again); kHoldTracked = only entries with this game's waiting record wait (the world-server link
   down: an adopter may take the record meanwhile, and a writer that cannot be judged never starts beside it); kHoldNone. *since: when
   the records-not-in hold began (0 = none; reset, with *gaveUp, once the records are in - a later outage gets its own full backstop).
   RE-CHECK FOLD N2: the link-down hold has the same backstop (*linkSince / *linkGaveUp, reset once the link is up): past maxMs the
   entry starts and is judged later - THE SAME RULE AS A ROLLED START with the records not all in (RcStartDecide's kStGoLater: start,
   claim later; a refused claim removes the campaign through the engine's own removal) - so a world server gone for the whole session
   does not keep this game's queued raids from ever starting, as in single player */
enum { kHoldNone = 0, kHoldTracked = 1, kHoldAll = 2 };
inline int RcDrainHold(int inSession, int recordsIn, int linkUp, unsigned int nowMs, unsigned int* since, int* gaveUp, unsigned int* linkSince, int* linkGaveUp, unsigned int maxMs)
{
    if (inSession == 0) return kHoldNone;
    int base = kHoldNone;
    if (linkUp != 0) { *linkSince = 0; *linkGaveUp = 0; }
    else if (*linkGaveUp == 0)
    {
        if (*linkSince == 0) *linkSince = nowMs != 0 ? nowMs : 1u;
        if (nowMs - *linkSince > maxMs) *linkGaveUp = 1;
        else base = kHoldTracked;
    }
    if (recordsIn != 0) { *since = 0; *gaveUp = 0; return base; }
    if (*gaveUp != 0) return base;
    if (*since == 0) *since = nowMs != 0 ? nowMs : 1u;
    if (nowMs - *since > maxMs) { *gaveUp = 1; return base; }
    return kHoldAll;
}
/* THE ADOPTER of a waiting record whose writer is away: the target base's owner's game when it is a player's base and that game is
   connected, else the game holding the target's area (the start's holder rule, F2386 / F2402); -1 = none */
inline int RcAdopter(int targetOwner, int ownerPresent, int areaHolder)
{
    if (targetOwner >= 0 && ownerPresent != 0) return targetOwner;
    return areaHolder >= 0 ? areaHolder : -1;
}
/* 1 = game `me` adopts waiting record r now: past its due, its writer not connected, and me is the adopter */
inline int RcAdoptDecide(const RaidCampRec& r, int me, int writerPresent, double now, int adopter)
{
    return (RcWaiting(r) != 0 && me >= 0 && r.writerSlot != me && writerPresent == 0 && now == now && now >= r.due && adopter == me) ? 1 : 0;
}
/* the adoption's write: the stored record with this game as writer (the generation is set at the send) */
inline RaidCampRec RcAdoptWrite(const RaidCampRec& stored, int me) { RaidCampRec r = stored; r.writerSlot = me; return r; }
/* the world server's side: 1 = sender may take over waiting record `stored` with `r` - both waiting, the stored writer not connected,
   r names the sender as writer, the target owner and home unchanged (the kind and target are checked before) */
inline int RcAdoptMayWrite(const RaidCampRec& stored, const RaidCampRec& r, int sender, int writerPresent)
{
    return (RcWaiting(stored) != 0 && RcWaiting(r) != 0 && writerPresent == 0 && sender >= 0 && sender != stored.writerSlot && r.writerSlot == sender
            && r.targetOwner == stored.targetOwner && r.homeKey == stored.homeKey) ? 1 : 0;
}
/* T-1578 (design d) THE REBUILT MARK, no format change: bit 31 of campSerial. An engine campaign number counts up from the save's value
   and never comes near 2^31 (Inferred, as the queue serial's bit - QUEUED CAMPAIGNS), and a started (non-queue) id's own serial is its
   number, so campSerial's bit 31 is free in every record; the world server does not judge campSerial. Set on a record whose campaign
   this game's load rebuilt (RcRebuild), and kept on every later write of it. */
const unsigned int kRcRebuiltBit = 0x80000000u;
inline int RcRebuilt(const RaidCampRec& r) { return (r.campSerial & kRcRebuiltBit) != 0 ? 1 : 0; }
inline void RcMarkRebuilt(RaidCampRec* r) { r->campSerial |= kRcRebuiltBit; }
/* the engine campaign number a record stands for (the load's match): a started campaign's id carries it; a queue id's record carries
   it in campSerial once started. 0 = none (a waiting record, or no record) */
inline int RcCampNoOf(unsigned int idSerial, const RaidCampRec* r, unsigned int* no)
{
    if (RcIsQueueSerial(idSerial) == 0) { *no = idSerial; return 1; }
    if (r == 0 || RcWaiting(*r) != 0) return 0;
    *no = r->campSerial & ~kRcRebuiltBit;   /* T-1578 (design d): the rebuilt mark is not part of the number */
    return 1;
}

/* ---- the world server ---- */
/* One write of raid campaign record `id` from slot senderSlot. exists / storedGen / stored: a stored record, its generation and its
   decoded fields (stored may be 0 when exists is 0); sameBytes: the bytes equal the stored file; claimHeld: another record (not this
   id) holds the town against this write (RcClaimHolds); starterPresent: the stored record's starter's game is connected now (the stand-in close).
   coopbrec::kBrAccept, kBrRepeat (nothing to write) or a refusal reason. *out (when not 0) gets the decoded record when it read. */
inline int RaidCampJudgeWrite(const std::string& id, const char* p, size_t size, int senderSlot, int exists, unsigned int storedGen,
                              const RaidCampRec* stored, int sameBytes, int claimHeld, RaidCampRec* out, int starterPresent = 1, int writerPresent = 1)
{
    if (RaidCampIdParse(id, 0, 0, 0, 0) == 0) return coopbrec::kBrRefuseBadId;
    RaidCampRec r;
    if (DecodeRaidCampRec(p, size, &r) != kRcOk) return coopbrec::kBrRefuseUnreadable;
    if (out != 0) *out = r;
    if (RaidCampIdOf(r) != id) return coopbrec::kBrRefuseWrongBox;
    if (senderSlot < 0 || r.writerSlot != senderSlot) return coopbrec::kBrRefuseWriter;
    if (exists == 0 || stored == 0)
    {
        if (exists != 0) return coopbrec::kBrRefuseUnreadable;   /* a stored record that cannot be read is never written over blind */
        if (senderSlot != r.starterSlot) return coopbrec::kBrRefuseNotWriter;   /* only the starting game makes the record */
        if (RcBusy(r) != 0 && claimHeld != 0) return coopbrec::kBrRefuseSeedExists;   /* THE CLAIM (RcClaimHolds) */
        return coopbrec::kBrAccept;
    }
    if (stored->kind != r.kind || stored->target != r.target || stored->targetKey != r.targetKey) return coopbrec::kBrRefuseKindChange;
    if (RcBusy(*stored) == 0) return (sameBytes != 0 && r.generation == storedGen) ? coopbrec::kBrRepeat : coopbrec::kBrRefuseNotWriter;   /* over is final */
    if (senderSlot != stored->writerSlot && RcAdoptMayWrite(*stored, r, senderSlot, writerPresent) != 0)
        return r.generation <= storedGen ? coopbrec::kBrRefuseOlder : coopbrec::kBrAccept;   /* T-1555 queued campaigns: ADOPTION of a waiting record whose writer is away */
    if (senderSlot != stored->writerSlot)
    {   /* one writer (review fold B: no hand-over) - but a stand-in record whose starter is absent may be CLOSED by its target base's
           owner (compare-and-set: over, above the stored generation, the target owner unchanged) */
        if (RcOwnerMayClose(*stored, senderSlot, starterPresent) == 0 || r.phase != kPhOver || r.targetOwner != stored->targetOwner) return coopbrec::kBrRefuseNotWriter;
        if (r.generation <= storedGen) return coopbrec::kBrRefuseOlder;
        return coopbrec::kBrAccept;
    }
    if (r.generation < storedGen) return coopbrec::kBrRefuseOlder;
    if (r.generation == storedGen) return (sameBytes != 0) ? coopbrec::kBrRepeat : coopbrec::kBrRefuseSameGen;
    return coopbrec::kBrAccept;
}
/* 1 = a refusal the world server answers with its stored record too (when one is stored) */
inline int RcRefusalSendsStored(int why)
{
    return (why == coopbrec::kBrRefuseOlder || why == coopbrec::kBrRefuseSameGen || why == coopbrec::kBrRefuseNotWriter || why == coopbrec::kBrRefuseKindChange) ? 1 : 0;
}

/* ---- the game: what it knows of one record (one write in flight; the latest wanted state kept to send after it) ---- */
const long long kRcInFlightMs = 60000;   /* a write unanswered this long is given up and sent again (raidrollrec.h review fold 3) */
struct RcKeep
{
    int haveAcc; RaidCampRec acc;     /* the last record the world server accepted or sent */
    int inflight; long long stamp; long long sentAtMs; RaidCampRec sent;   /* this game's write in flight */
    int pending; RaidCampRec want;    /* this game's latest state, not yet sent */
    unsigned int floorGen;            /* the stored generation a refusal named */
    int stopped;                      /* an always-failing refusal: nothing more sent until a record arrives */
    RcKeep() : haveAcc(0), inflight(0), stamp(0), sentAtMs(0), pending(0), floorGen(0), stopped(0) {}
};
/* this game's new state of the campaign: sent at the next RcTakeSend (the generation is set there) */
inline void RcQueue(RcKeep* k, const RaidCampRec& want) { k->want = want; k->pending = 1; }
/* 1 = a write is to be sent now: *out = the wanted state at one above every generation known (the accepted, a refusal's floor, the one
   in flight); 0 = nothing (none pending, one in flight, or stopped) */
inline int RcTakeSend(const RcKeep& k, RaidCampRec* out)
{
    if (k.pending == 0 || k.inflight != 0 || k.stopped != 0) return 0;
    unsigned int g = k.floorGen;
    if (k.haveAcc != 0 && k.acc.generation > g) g = k.acc.generation;
    if (k.sent.generation > g) g = k.sent.generation;
    *out = k.want;
    out->generation = g + 1u;
    return 1;
}
inline void RcOnSent(RcKeep* k, const RaidCampRec& sent, long long stamp, long long nowMs) { k->inflight = 1; k->sent = sent; k->stamp = stamp; k->sentAtMs = nowMs; k->pending = 0; }
/* the write could not be sent (no link, does not encode): it stays pending */
inline void RcOnNotSent(RcKeep* k, const RaidCampRec& want) { k->want = want; k->pending = 1; }
/* the world server stored this game's write sent with `stamp`. 1 = it was the write in flight */
inline int RcOnEcho(RcKeep* k, long long stamp)
{
    if (k->inflight == 0 || stamp != k->stamp) return 0;
    k->haveAcc = 1; k->acc = k->sent; k->inflight = 0;
    return 1;
}
/* a stored record arrived. 0 = older than the accepted one (ignored). The write in flight coming back (its generation and writer) is
   its acceptance; a record from another writer ends a stop */
inline int RcOnArrive(RcKeep* k, const RaidCampRec& a)
{
    if (k->haveAcc != 0 && (a.generation < k->acc.generation || (a.generation == k->acc.generation && a.writerSlot == k->acc.writerSlot))) return 0;
    k->haveAcc = 1; k->acc = a; k->stopped = 0;
    if (k->inflight != 0 && a.generation == k->sent.generation && a.writerSlot == k->sent.writerSlot) k->inflight = 0;
    else if (k->inflight != 0 && a.generation >= k->sent.generation) { k->inflight = 0; k->want = k->sent; k->pending = 1; }   /* overtaken: written again above it */
    return 1;
}
/* the refusal classes: written again above the stored generation / the claim lost (the campaign goes) / another game writes it or it
   is over (the campaign goes) / stopped */
enum { kRfStale = 0, kRfResend = 1, kRfClaimLost = 2, kRfForeign = 3, kRfStop = 4 };
inline const char* RcRefuseClassName(int c)
{
    return c == kRfResend ? "resend" : c == kRfClaimLost ? "claim lost" : c == kRfForeign ? "not this game's (another writer, or over)" : c == kRfStop ? "stopped" : "stale";
}
/* the world server refused a write. Acted on only when it answers the write in flight (its sent generation, or 0 for a reason that
   could not read the write). Returns the class. */
inline int RcOnRefuse(RcKeep* k, int why, unsigned int storedGen, unsigned int sentGen)
{
    if (k->inflight == 0 || !(sentGen == k->sent.generation || sentGen == 0u)) return kRfStale;
    k->inflight = 0;
    if (storedGen > k->floorGen) k->floorGen = storedGen;
    if (why == coopbrec::kBrRefuseOlder || why == coopbrec::kBrRefuseSameGen || why == coopbrec::kBrRefuseHeld)
    {
        if (k->pending == 0) { k->want = k->sent; k->pending = 1; }
        return kRfResend;
    }
    if (why == coopbrec::kBrRefuseSeedExists) { k->pending = 0; return kRfClaimLost; }
    if (why == coopbrec::kBrRefuseNotWriter || why == coopbrec::kBrRefuseWriter || why == coopbrec::kBrRefuseKindChange) { k->pending = 0; return kRfForeign; }
    k->stopped = 1;
    return kRfStop;
}
/* a new link, or the write in flight unanswered for kRcInFlightMs: given up and sent again. 1 = a write was in flight */
inline int RcGiveUpInFlight(RcKeep* k)
{
    if (k->inflight == 0) return 0;
    k->inflight = 0;
    if (k->pending == 0) { k->want = k->sent; k->pending = 1; }
    return 1;
}
inline int RcInFlightTimedOut(const RcKeep& k, long long nowMs, long long ms = kRcInFlightMs) { return (k.inflight != 0 && nowMs - k.sentAtMs >= ms) ? 1 : 0; }
/* the record as every game reads it: this game's own state when it writes the record (in flight or pending), else the accepted one.
   0 = nothing known */
inline const RaidCampRec* RcView(const RcKeep& k)
{
    if (k.pending != 0) return &k.want;
    if (k.inflight != 0) return &k.sent;
    return k.haveAcc != 0 ? &k.acc : 0;
}
/* ---- THE GAME'S QUESTIONS OVER EVERY RECORD IT KNOWS. recs: id -> a row whose `k` is the record's RcKeep. keyNow: a target key as it
   reads now (an outpost that stands in for another one resolved); present: 1 = that slot's game is connected, or not known ---- */
typedef std::string (*RcKeyFn)(const std::string& key);
typedef int (*RcPresentFn)(int slot);
/* THE START'S BUSY TEST: 1 = a record other than `except` refuses a start of raiders fsid at (tsid, tkey, towner). promo: game me's
   waiting record when the start is the promotion of its queued entry, 0 for any other start (RcHoldsStart, RcPromoteWaits) */
template <class Row>
inline int RcStartHeld(const std::map<std::string, Row>& recs, const std::string& fsid, const std::string& tsid, const std::string& tkey, int towner,
                       const std::string& except, const RaidCampRec* promo, int me, double now, RcKeyFn keyNow, RcPresentFn present)
{
    const std::string key = keyNow(tkey), kind = promo != 0 ? promo->kind : std::string();
    for (typename std::map<std::string, Row>::const_iterator it = recs.begin(); it != recs.end(); ++it)
    {
        const RaidCampRec* v = RcView(it->second.k);
        if (it->first == except || v == 0 || RcBusy(*v) == 0 || v->faction != fsid) continue;
        RaidCampRec r(*v);
        r.targetKey = keyNow(v->targetKey);
        const int waits = promo != 0 ? RcPromoteWaits(r, me, kind, present(RcRunnerSlot(r)), now, promo->due) : 0;
        if (RcHoldsStart(r, fsid, kind, tsid, key, towner, promo != 0 ? me : -1, waits) != 0) return 1;
    }
    return 0;
}
/* the record game me's waiting record w, its entry due at entryDue, waits for now (RcPromoteWaits); empty = none */
template <class Row>
inline std::string RcWaitsForOf(const std::map<std::string, Row>& recs, const RaidCampRec& w, double entryDue, int me, double now, RcKeyFn keyNow, RcPresentFn present)
{
    if (RcWaiting(w) == 0 || w.writerSlot != me || !(now >= entryDue)) return std::string();
    for (typename std::map<std::string, Row>::const_iterator it = recs.begin(); it != recs.end(); ++it)
    {
        const RaidCampRec* v = RcView(it->second.k);
        if (v != 0 && RcPromoteWaits(*v, me, w.kind, present(RcRunnerSlot(*v)), now, w.due) != 0
            && RcSameTarget(v->faction, v->target, keyNow(v->targetKey), v->targetOwner, w.faction, w.target, keyNow(w.targetKey), w.targetOwner) != 0) return it->first;
    }
    return std::string();
}
/* the slots of the players whose towns a live record goes to, each once, at most cap - whichever game writes the record: a raid's squads
   are run by the game in charge of the land they are on, not by the record's writer */
template <class Row>
inline int RcLiveTargetSlots(const std::map<std::string, Row>& recs, int* out, int cap)
{
    int n = 0;
    for (typename std::map<std::string, Row>::const_iterator it = recs.begin(); it != recs.end() && n < cap; ++it)
    {
        const RaidCampRec* v = RcView(it->second.k);
        if (v == 0 || RcLive(*v) == 0 || v->targetOwner < 0) continue;
        int have = 0;
        for (int k = 0; k < n && have == 0; ++k) if (out[k] == v->targetOwner) have = 1;
        if (have == 0) out[n++] = v->targetOwner;
    }
    return n;
}
/* THE HOLD OF ONE UPDATE (RcDrainHold's mode): 1 = the waiting list is looked at - with no hold too, while this game tracks an entry */
inline int RcHoldLooks(int mode, int tracksAny) { return (mode != kHoldNone || tracksAny != 0) ? 1 : 0; }
/* ... and one entry of it: 1 = its start is held for this update. tracked: it has this game's record; waits: another game's campaign
   goes first (RcWaitsForOf) */
inline int RcHoldEntry(int mode, int tracked, int waits)
{
    if (mode == kHoldAll) return 1;
    if (tracked == 0) return 0;
    return (mode == kHoldTracked || waits != 0) ? 1 : 0;
}
/* T-1578: ONE WRITE OF A CAMPAIGN THIS GAME RUNS (a squad taken out or joining, a phase change, the engine's removal, a claim, a load).
   `now` is the campaign's state as this game reads it (its phase the engine's, or the phase the event names). A record already over
   (RcBusy 0: the accepted copy, or this game's own write of it in flight or pending) is final at the world server - RaidCampJudgeWrite
   refuses every later write of it. When the record is over and the campaign is over too (now.phase kPhOver), nothing is queued and
   kRcEvDrop is returned: the caller drops its local entry for the campaign without a write. Else `now` is queued as this game's write
   (kRcEvWrite) - a record over while the campaign still runs is written and refused as before (its refusal removes the campaign). */
enum { kRcEvWrite = 0, kRcEvDrop = 1 };
inline int RcEventStep(RcKeep* k, const RaidCampRec& now)
{
    const RaidCampRec* v = RcView(*k);
    if (v != 0 && RcBusy(*v) == 0 && now.phase == kPhOver) return kRcEvDrop;
    RcQueue(k, now);
    return kRcEvWrite;
}

/* REVIEW FOLD M2 - THE ADOPTION'S RE-QUEUE: only once the world server has ACCEPTED this game as the writer (the accepted copy - never
   this game's own unsent or unanswered write), the record still waiting and no entry here yet */
inline int RcAdoptReAddNow(const RcKeep& k, int me, int haveLocal)
{
    return (k.haveAcc != 0 && k.inflight == 0 && k.pending == 0 && me >= 0 && k.acc.writerSlot == me && RcWaiting(k.acc) != 0 && haveLocal == 0) ? 1 : 0;
}
/* RE-CHECK FOLD N1 - THE RECORDS-IN CHECK'S RE-QUEUE, from the world server's ACCEPTED copy only (never this game's own unsent or
   unanswered write) and never while this game's adoption write of it is in flight (adoptInFlight) - else a game whose adoption another
   game then wins would queue it too */
inline int RcWaitReAddAccepted(const RcKeep& k, int me, int haveLocal, int adoptInFlight)
{
    return (adoptInFlight == 0 && k.haveAcc != 0 && RcWaitReAdd(k.acc, me, haveLocal) != 0) ? 1 : 0;
}
/* ---- the game's decisions ---- */
/* THE START (the hooked engine start 0x9C8960): skipped only while a live record of ANOTHER campaign holds (faction, target). Review fold
   A: with the world server's records not all in it GOES unclaimed (kStGoLater) - the engine has moved its 6 h timer before the start
   (decomp_9ca440:180-185), so a skip would lose the raid; the records-in check claims it (a refused claim removes it) */
enum { kStGo = 0, kStGoLater = 1, kStHeld = 2 };
inline int RcStartDecide(int recordsIn, int heldLive) { return recordsIn == 0 ? kStGoLater : heldLive != 0 ? kStHeld : kStGo; }
/* REVIEW FOLD C - THE LOAD'S MATCH: a record of this game's (faction, number) matches a campaign of the loaded save only when it started
   at or before the loaded clock; one started after it was made before a crash and is dead (a crash takes the clock and the counter back
   together, so a new campaign can carry its number at an earlier hour) - never matched, closed */
inline int RcStartedByClock(double startHour, double clock) { return (startHour == startHour && clock == clock && startHour <= clock) ? 1 : 0; }
/* THE LOAD (a campaign found in this game's war manager after a load, not made here since): haveRecord / live / writerIsMe of its
   record. kLdClaim: no record - claimed as at a start; kLdKeep: this game's live record - it runs on; kLdHold: over, or written by
   another game - held back (the engine's own removal) */
enum { kLdClaim = 0, kLdKeep = 1, kLdHold = 2 };
inline int RcLoadDecide(int haveRecord, int live, int writerIsMe)
{
    if (haveRecord == 0) return kLdClaim;
    if (live == 0 || writerIsMe == 0) return kLdHold;
    return kLdKeep;
}
/* A LOST CAMPAIGN: a live record this game started and writes whose number is at or above its war manager's reloaded counter was made
   after the save that was loaded (the counter only grows within a run) and is in no war manager any more - closed (phase over) */
inline int RcLostAtLoad(int live, int starterIsMe, int writerIsMe, unsigned int serial, unsigned int counter)
{
    return (live != 0 && starterIsMe != 0 && writerIsMe != 0 && serial >= counter) ? 1 : 0;
}
/* REVIEW FOLD B: a live record is closed only by its starter - the engine's end (phase over / removal) or the starter's load not
   finding its campaign in the save; while the starter's game is away it stays live and keeps the base busy. 1 = the record is this
   game's to settle at its load (RcReloadDecide: rebuilt, or closed when it cannot be) */
inline int RcCloseAtLoad(int live, int starterIsMe, int writerIsMe, int matched) { return (live != 0 && starterIsMe != 0 && writerIsMe != 0 && matched == 0) ? 1 : 0; }
/* T-1578 (design d, the world server wins): THE STARTER'S RELOAD - a live record this game started and writes whose campaign the loaded
   save does not hold (RcCloseAtLoad) is the save being behind, not the raid being over: the campaign is REBUILT from the record by the
   engine's own load steps (decomp_9c8ef0:105-173) under the record's own number and id. Closed (phase over) only when the rebuild cannot
   be made here: haveNumber 0 (no campaign number known - a queue id not yet started), numberInUse 1 (a campaign of that number is in the
   raiders' war manager already - the save's own, or one rebuilt before it: two campaigns of one number would break the save's match of
   squads to campaigns, decomp_9c8ef0:427-430), partsFound 0 (the raiders' war manager, the kind, the target town or a home town not found
   here). A record started after the loaded clock is rebuilt too (the clock went back with this game's save, not the world's raid; the
   match by the loaded clock still keeps it off a save campaign of its number). A record already over is never rebuilt (kRlNone). */
enum { kRlNone = 0, kRlRebuild = 1, kRlClose = 2 };
inline int RcReloadDecide(int live, int starterIsMe, int writerIsMe, int matched, int haveNumber, int numberInUse, int partsFound)
{
    if (RcCloseAtLoad(live, starterIsMe, writerIsMe, matched) == 0) return kRlNone;
    if (haveNumber == 0 || numberInUse != 0 || partsFound == 0) return kRlClose;
    return kRlRebuild;
}
/* T-1578 (design d, owner 2091 - the server's record wins) THE LOAD'S MATCH OF A REBUILT RECORD: a record of this game's (faction, number)
   is a candidate for a save campaign of that number by the loaded clock (2 = started at or before it, REVIEW FOLD C), or - a rebuilt
   record only - by the record existing (1), whatever the clock: a rebuilt late-started raid saved before this game's clock reaches its
   start is matched to its record, never made again. 0 = not a candidate. The load takes the latest start among the clock's candidates
   and only when there is none the latest among the rebuilt ones - so fold C's fresh #5 still wins over a dead #5. */
inline int RcLoadCandidate(int rebuilt, double startHour, double clock)
{
    if (RcStartedByClock(startHour, clock) != 0) return 2;
    return rebuilt != 0 ? 1 : 0;
}
/* T-1578 (design d) review fold 1: THE REBUILD PUT OFF - a campaign with no squad (none of the record's squads in this game at the load
   check) is ended by the engine's next update (decomp_9c6220:69-73, 279-305: squad count 0 -> phase over and the 'defeated' handler),
   which writes the record over. So the campaign is made only once one of its squads is here (kDfMake); until then the record waits
   (kDfWait, the record untouched and live), and after limitMs of the game running with none here it is closed as before (kDfClose). */
enum { kDfMake = 0, kDfWait = 1, kDfClose = 2 };
const unsigned int kRcDeferMs = 120000u;
inline int RcDeferDecide(int anySquadHere, unsigned int waitedMs, unsigned int limitMs) { if (anySquadHere != 0) return kDfMake; return waitedMs >= limitMs ? kDfClose : kDfWait; }
/* re-check fold 1: a put-off record meets a load check run again (the start hook re-arms it when the records were briefly not in) -
   left alone, its wait going on (kDsSkip, never rebuilt twice nor its wait reset); at its step, a campaign of its id already running
   here (made since, e.g. at a squad's wake) drops the entry (kDsDrop - never tried again, which would find its number in use and close
   the running raid); else it is tried (kDsTry) */
enum { kDsTry = 0, kDsSkip = 1, kDsDrop = 2 };
inline int RcDeferAtLoadCheck(int putOff) { return putOff != 0 ? kDsSkip : kDsTry; }
inline int RcDeferAtStep(int runningHere) { return runningHere != 0 ? kDsDrop : kDsTry; }
/* THE REBUILT CAMPAIGN'S PHASE - the engine's load (decomp_9c4cb0:63-71): assault comes back as over unless the kind's flag +0x110 is set */
inline int RcReloadPhase(int phase, int kindKeepsAssault) { return (phase == kPhAssault && kindKeepsAssault == 0) ? kPhOver : phase; }
/* THE STAND-IN CLOSE (T-1555 re-check fold), the owner's game: the over write it sends for a stand-in record of its own base whose
   starter's game is not connected - the stored record with phase over and this game as writer (the generation is set at the send).
   0 = not this game's to close (RcOwnerMayClose) */
inline int RcOwnerCloseWrite(const RaidCampRec& stored, int me, int starterPresent, RaidCampRec* out)
{
    if (RcOwnerMayClose(stored, me, starterPresent) == 0) return 0;
    *out = stored;
    out->phase = kPhOver;
    out->writerSlot = me;
    return 1;
}

}  // namespace raidcamprec

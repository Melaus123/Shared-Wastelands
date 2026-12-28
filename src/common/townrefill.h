#pragma once
// AN EMPTY TOWN THAT NOTHING ACCOUNTS FOR IS REFILLED ONCE; A TOWN WITH A RECORDED LOSS STAYS WIPED.
// The pure half, ONE header compiled into the plugin (store.cpp, towngen.cpp), the world server (store_main.cpp) and the
// offline suite, so the three cannot hold different ideas of one row:
//  - the per-town row the world server keeps in town_losses.txt, its key, its merge, its wire form and its file line;
//  - which town a row, a group's record or a delete belongs to (TownIs, RowOf, GroupTown);
//  - the optional town field a RECORD_GONE carries after its stamp (the deleting game names the group's town);
//  - the world stamp a REFILLED or a RECORD_GONE this game has not sent yet waits with (WorldStamp, SameWorld);
//  - the tally of a town's world records, the refill decision, and the building-by-building refill's rules (FillStart,
//    FillBuilding, FillAfterRun, FillWaitStep, TownFillDone, FillStopDone, FillSkipFilled).
//
// A ROW, keyed by the town's placed key "<record>@<x>,<z>" (townverwire.h TvKey: its own record and its place, the same on every
// game and the same after the town changed to another version) - one record is placed many times (eight Hive Villages), so the
// record's name alone does not name a town:
//   losses    groups of the town the world server deleted - it only grows
//   refilled  1 once the game holding the town refilled its buildings (each building's residents made as Kenshi first made
//             them) - it is never cleared
// A ROW KEYED BY A NAME ALONE (a record id with no place: a row an older version wrote, or the loss of a group whose home town's
// place was not known) stands for EVERY town of that name, for good: nothing stored says which of them it was, and a town that was
// wiped out must never be refilled. A name placed once is that one town either way. Such a row never gets a place later.
// WIRE (TOWN_LOSS), little-endian as every world-server message:
//   down ROWS     {u32 op 1, u32 count 1..256, count x [u32 sidLen 1..128, sid bytes, u32 losses, u32 refilled]}
//                 every row at WELCOME (inside the opening push), each changed row to every connected game after
//   up   REFILLED {u32 op 2, u32 sidLen 1..128, sid bytes} - this game refilled the town's buildings
//   sid = the row's key: a placed key, or a name alone
// RECORD_GONE: {str worldId, u32 stamp lo, u32 stamp hi} then, optionally, {u32 townLen 1..128, town bytes} - the group's home
//   town by its placed key, or by its own record's name alone when its place is not known to the deleting game. A reader that
//   stops after the stamp reads exactly what it read before.
// FILE LINE: v1<TAB>sid<TAB>losses<TAB>refilled   (sid = the row's key)
#include "townverwire.h"   /* TvKeyPos - the placed-town key */
#include <string>
#include <vector>
#include <map>
#include <cstring>
#include <cstdio>
#include <cstdlib>

namespace townrefill {

const unsigned kMsgTownLoss = 64;
const unsigned kProtocol = 232;   /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries TOWN_LOSS and RECORD_GONE's town */







const unsigned kOpRows = 1, kOpRefilled = 2;
const unsigned kMaxRows = 256, kMaxSid = 128, kMaxLosses = 1000000;

struct Row
{
    unsigned losses, refilled;
    Row() : losses(0), refilled(0) {}
};
typedef std::map<std::string, Row> Table;
struct WireRow { std::string sid; Row row; };

inline bool SidOk(const std::string& s)
{
    if (s.empty() || s.size() > kMaxSid) return false;
    for (size_t i = 0; i < s.size(); ++i) if ((unsigned char)s[i] < 0x20) return false;   /* no tab, no newline: the file line stays one line */
    return true;
}
inline bool RowOk(const Row& r) { return r.refilled <= 1 && r.losses <= kMaxLosses; }

// Every side's merge: 1 = the stored row changed (or was new). The loss count only rises; the refilled flag is only set.
inline int Merge(Table* t, const std::string& sid, const Row& in)
{
    if (t == 0 || !SidOk(sid) || !RowOk(in)) return 0;
    Table::iterator it = t->find(sid);
    if (it == t->end()) { (*t)[sid] = in; return 1; }
    int changed = 0;
    if (in.losses > it->second.losses) { it->second.losses = in.losses; changed = 1; }
    if (in.refilled != 0 && it->second.refilled == 0) { it->second.refilled = 1; changed = 1; }
    return changed;
}
// The world server: one more lost group for the town. Returns the town's count after it, 0 = refused (no usable town id).
inline unsigned AddLoss(Table* t, const std::string& sid)
{
    if (t == 0 || !SidOk(sid)) return 0;
    Row& r = (*t)[sid];
    if (r.losses < kMaxLosses) ++r.losses;
    return r.losses;
}
// 1 = the flag was set now, 0 = it was set already (or no usable town id)
inline int MarkRefilled(Table* t, const std::string& sid)
{
    if (t == 0 || !SidOk(sid)) return 0;
    Row& r = (*t)[sid];
    if (r.refilled != 0) return 0;
    r.refilled = 1;
    return 1;
}

/* ---- WHICH TOWN A KEY NAMES ---- */
// 1 = a placed key; 0 = a name alone
inline int KeyPlaced(const std::string& key) { float x = 0.0f, z = 0.0f; return cooptv::TvKeyPos(key, &x, &z); }
inline std::string KeyName(const std::string& key) { return KeyPlaced(key) != 0 ? key.substr(0, key.rfind('@')) : key; }
// ONE TOWN AS A GAME SEES IT NOW: its placed key (the name alone when its place did not read), and the name the engine reads for it now -
// the record of the version it changed to, else its own record's
struct TownId { std::string key, shown; };
inline int TownNamed(const TownId& t, const std::string& name) { return (!name.empty() && (name == t.shown || name == KeyName(t.key))) ? 1 : 0; }
// 1 = `key` (a row's, a delete's, a group's) stands for the town: the same placed key; a name alone (or a town whose place did not
// read): the town's own name or the one it shows now
inline int TownIs(const TownId& t, const std::string& key)
{
    if (KeyPlaced(key) != 0 && KeyPlaced(t.key) != 0) return key == t.key ? 1 : 0;
    return TownNamed(t, KeyName(key));
}
// WHAT THE TABLE SAYS OF A TOWN: its own row and every row by name alone that stands for it
inline Row RowOf(const Table& t, const TownId& town)
{
    Row r;
    for (Table::const_iterator it = t.begin(); it != t.end(); ++it)
    {
        if (TownIs(town, it->first) == 0) continue;
        r.losses = it->second.losses > kMaxLosses - r.losses ? kMaxLosses : r.losses + it->second.losses;
        if (it->second.refilled != 0) r.refilled = 1;
    }
    return r;
}
// 1 = the table has a row of the town's name at another place: which town it is needs the game's town list (RowOfListed)
inline int RowsElsewhere(const Table& t, const TownId& town)
{
    for (Table::const_iterator it = t.begin(); it != t.end(); ++it)
        if (KeyPlaced(it->first) != 0 && it->first != town.key && TownNamed(town, KeyName(it->first)) != 0) return 1;
    return 0;
}

/* ---- WHICH TOWN A GROUP'S HOME IS ---- */
// A group's record names its home town by name; its place comes from what else is held of the group. PlacedTown: every town of the game's
// town list - its placed key, the name it shows now, its position and area square.
struct PlacedTown { std::string key, shown; float x, z; int sx, sy; PlacedTown() : x(0.0f), z(0.0f), sx(-1), sy(-1) {} };
// 2 = `name` is the town's own record's, 1 = only the one of the version it shows now, 0 = neither
inline int PlacedNamed(const PlacedTown& p, const std::string& name)
{
    if (name.empty()) return 0;
    if (name == KeyName(p.key)) return 2;
    return name == p.shown ? 1 : 0;
}
// THE TOWNS OF ONE NAME: each once by its key. only = the one town's key when no other has the name and it is its own record's ("" else:
// a name one town only shows now may have been written for another that showed it before)
struct NamedTowns { std::vector<PlacedTown> of; std::string only; };
inline void TownsNamed(const std::vector<PlacedTown>& towns, const std::string& name, NamedTowns* out)
{
    out->of.clear(); out->only.clear();
    int own = 0;
    for (size_t i = 0; i < towns.size(); ++i)
    {
        const int how = PlacedNamed(towns[i], name);
        if (how == 0) continue;
        size_t j = 0;
        while (j < out->of.size() && out->of[j].key != towns[i].key) ++j;
        if (j < out->of.size()) continue;
        out->of.push_back(towns[i]);
        if (how == 2) ++own;
    }
    if (out->of.size() == 1 && own == 1) out->only = out->of[0].key;
}
// The town of the name that a building at (x, z) is of: the nearest to it of all towns, when every other one of the name is more than
// twice as far. "" = not told.
inline std::string SpotTown(const std::vector<PlacedTown>& towns, const NamedTowns& named, float x, float z)
{
    std::string key;
    float best = -1.0f, next = -1.0f;   /* squared distances */
    for (size_t i = 0; i < named.of.size(); ++i)
    {
        const float dx = named.of[i].x - x, dz = named.of[i].z - z, d = dx * dx + dz * dz;
        if (best < 0.0f || d < best) { next = best; best = d; key = named.of[i].key; }
        else if (next < 0.0f || d < next) next = d;
    }
    if (best < 0.0f || (next >= 0.0f && next <= best * 4.0f)) return std::string();
    for (size_t i = 0; i < towns.size(); ++i)
    {
        const float dx = towns[i].x - x, dz = towns[i].z - z;
        if (dx * dx + dz * dz < best) return std::string();
    }
    return key;
}
// 1 = what stands at (x, z) under the town name `name` (an owed row, a building set aside) is the town's: by its place when it is told,
// else by the name alone. `named` = TownsNamed(towns, name).
inline int SpotIsTown(const std::vector<PlacedTown>& towns, const NamedTowns& named, const TownId& town, const std::string& name, float x, float z)
{
    if (TownNamed(town, name) == 0) return 0;
    const std::string k = named.only.empty() ? SpotTown(towns, named, x, z) : named.only;
    return TownIs(town, k.empty() ? name : k);
}
// RowOf on a game, which knows its towns: a row whose place no town of the list has (a mod update moved the town) counts by its name, for
// every town of it. listRead 0 = the list could not be read: every row of the name counts.
inline Row RowOfListed(const Table& t, const TownId& town, int listRead, const std::vector<PlacedTown>& towns)
{
    Row r = RowOf(t, town);
    for (Table::const_iterator it = t.begin(); it != t.end(); ++it)
    {
        if (TownIs(town, it->first) != 0 || TownNamed(town, KeyName(it->first)) == 0) continue;   /* counted by RowOf, or another name's */
        int listed = 0;
        for (size_t i = 0; i < towns.size() && listRead != 0 && listed == 0; ++i) if (towns[i].key == it->first) listed = 1;
        if (listed != 0) continue;
        r.losses = it->second.losses > kMaxLosses - r.losses ? kMaxLosses : r.losses + it->second.losses;
        if (it->second.refilled != 0) r.refilled = 1;
    }
    return r;
}
// areaRead: the group's record file carries its home town's population id (ownrec.h kRecHomeTownKey, townpop.h: name and area square);
// spotRead: the position its home building's key carries
struct GroupHome { int areaRead, sx, sy, spotRead; std::string sid; float x, z; GroupHome() : areaRead(0), sx(-1), sy(-1), spotRead(0), x(0.0f), z(0.0f) {} };
// The placed key of the group's home town; `named` = TownsNamed(towns, the name its record gives it); "" = not known (the name rule
// stands). The only town of the name, else the one its home building is of (SpotTown). The file's area never decides: an older record can
// hold the first town of the name, written by a game that knew the town by name alone. So the area alone tells nothing, and an area or name in the file that is not the building's town leaves the place unknown.
inline std::string GroupTown(const std::vector<PlacedTown>& towns, const NamedTowns& named, const GroupHome& h)
{
    if (!named.only.empty()) return named.only;
    if (h.spotRead == 0) return std::string();
    const std::string k = SpotTown(towns, named, h.x, h.z);
    if (h.areaRead == 0 || k.empty()) return k;
    for (size_t i = 0; i < named.of.size(); ++i)
        if (named.of[i].key == k) return (named.of[i].sx == h.sx && named.of[i].sy == h.sy && PlacedNamed(named.of[i], h.sid) != 0) ? k : std::string();
    return std::string();
}

// The own record name an unsure loss goes by (GroupTown gave ""): the towns of the name share it, or it is that of the one nearest to the
// home building; `name` itself when neither tells (no town has the name now, or its towns are of several records and no building is known).
inline std::string UnsureTown(const NamedTowns& named, const std::string& name, const GroupHome& h)
{
    std::string own; int several = 0; float best = -1.0f;
    for (size_t i = 0; i < named.of.size(); ++i)
    {
        const std::string k = KeyName(named.of[i].key);
        const float dx = named.of[i].x - h.x, dz = named.of[i].z - h.z, d = dx * dx + dz * dz;
        if (i != 0 && k != KeyName(named.of[0].key)) several = 1;
        if (best < 0.0f || d < best) { best = d; own = k; }
    }
    if (own.empty() || (several != 0 && h.spotRead == 0)) return name;
    return own;
}

inline void PutU32(std::vector<char>* b, unsigned v) { char c[4]; std::memcpy(c, &v, 4); b->insert(b->end(), c, c + 4); }
inline unsigned OpOf(const char* p, size_t n) { unsigned op = 0; if (p == 0 || n < 4) return 0; std::memcpy(&op, p, 4); return op; }

inline bool EncodeRows(std::vector<char>* out, const std::vector<WireRow>& rows)
{
    if (out == 0 || rows.empty() || rows.size() > kMaxRows) return false;
    std::vector<char> b;
    PutU32(&b, kOpRows); PutU32(&b, (unsigned)rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (!SidOk(rows[i].sid) || !RowOk(rows[i].row)) return false;
        PutU32(&b, (unsigned)rows[i].sid.size()); b.insert(b.end(), rows[i].sid.begin(), rows[i].sid.end());
        PutU32(&b, rows[i].row.losses); PutU32(&b, rows[i].row.refilled);
    }
    out->swap(b);
    return true;
}
// 1 = decoded (every row valid, nothing trailing), 0 = malformed (nothing is taken from it)
inline int DecodeRows(const char* p, size_t n, std::vector<WireRow>* out)
{
    if (out == 0) return 0;
    out->clear();
    if (p == 0 || n < 8 || OpOf(p, n) != kOpRows) return 0;
    unsigned count = 0; std::memcpy(&count, p + 4, 4);
    if (count == 0 || count > kMaxRows) return 0;
    size_t at = 8;
    std::vector<WireRow> v;
    for (unsigned i = 0; i < count; ++i)
    {
        unsigned len = 0;
        if (n - at < 4) return 0;
        std::memcpy(&len, p + at, 4); at += 4;
        if (len == 0 || len > kMaxSid || n - at < (size_t)len + 8) return 0;
        WireRow w; w.sid.assign(p + at, len); at += len;
        std::memcpy(&w.row.losses, p + at, 4); std::memcpy(&w.row.refilled, p + at + 4, 4); at += 8;
        if (!SidOk(w.sid) || !RowOk(w.row)) return 0;
        v.push_back(w);
    }
    if (at != n) return 0;
    out->swap(v);
    return 1;
}
inline bool EncodeRefilled(std::vector<char>* out, const std::string& sid)
{
    if (out == 0 || !SidOk(sid)) return false;
    std::vector<char> b;
    PutU32(&b, kOpRefilled); PutU32(&b, (unsigned)sid.size()); b.insert(b.end(), sid.begin(), sid.end());
    out->swap(b);
    return true;
}
// 1 = decoded, 0 = malformed
inline int DecodeRefilled(const char* p, size_t n, std::string* sid)
{
    if (sid == 0) return 0;
    sid->clear();
    if (p == 0 || n < 8 || OpOf(p, n) != kOpRefilled) return 0;
    unsigned len = 0; std::memcpy(&len, p + 4, 4);
    if (len == 0 || len > kMaxSid || n - 8 != (size_t)len) return 0;
    std::string s(p + 8, len);
    if (!SidOk(s)) return 0;
    sid->swap(s);
    return 1;
}

/* T-1578 group D (decision 2091): THE BASE TRAILER. Every RECORD_GONE a game sends ends with the version its delete was made from - the
   world server's seq of the record as this game last knew it (0 = not known) - as a u64 and then the word kGoneBaseMark, after the town /
   mark fields. The body before it is unchanged, and every reader here (GoneIsDiscard, GoneIsWipe, ReadGoneTown, GonePayloadTownKeeps)
   reads the body only (GoneBodyLen), so a forwarded gone reads as before. The trailer is told by its last word: a body never ends with
   it (a stamp's high half, a mark word 0xFFFFFFFF / FE / FD, or a town id's text, which never holds the bytes FC FF FF FF). */
const unsigned kGoneBaseMark = 0xFFFFFFFCu;
inline void AppendGoneBase(std::vector<char>* b, unsigned long long base)
{
    if (b == 0) return;
    PutU32(b, (unsigned)(base & 0xFFFFFFFFULL)); PutU32(b, (unsigned)(base >> 32)); PutU32(b, kGoneBaseMark);
}
// the length of the gone's body (the whole payload less a base trailer). p/n = the whole payload from its u32 id length.
inline size_t GoneBodyLen(const char* p, size_t n)
{
    if (p == 0 || n < 4) return n;
    unsigned len = 0; std::memcpy(&len, p, 4);
    const size_t body = 4 + (size_t)len + 8;
    if ((size_t)len > n || n < body + 12) return n;
    unsigned w = 0; std::memcpy(&w, p + n - 4, 4);
    return w == kGoneBaseMark ? n - 12 : n;
}
// 1 = the payload carries a base trailer (*base set), 0 = none (*base = 0).
inline int GoneBaseOf(const std::vector<char>& payload, unsigned long long* base)
{
    if (base != 0) *base = 0;
    if (payload.empty()) return 0;
    const size_t body = GoneBodyLen(&payload[0], payload.size());
    if (body == payload.size()) return 0;
    unsigned lo = 0, hi = 0; std::memcpy(&lo, &payload[body], 4); std::memcpy(&hi, &payload[body + 4], 4);
    if (base != 0) *base = ((unsigned long long)hi << 32) | lo;
    return 1;
}
/* RECORD_GONE marked DISCARD (squadbirth.h): in place of the town, this one word after the stamp and nothing after it - the squad
   was discarded by its game at an area unload (born not kept), which is no loss of its town */
const unsigned kGoneDiscardMark = 0xFFFFFFFFu;
inline void AppendGoneDiscard(std::vector<char>* b) { if (b != 0) PutU32(b, kGoneDiscardMark); }
// `at` = the byte after the stamp. 1 = the gone is marked DISCARD, 0 = not.
inline int GoneIsDiscard(const char* p, size_t n, size_t at)
{
    n = GoneBodyLen(p, n);   /* T-1578 group D: a base trailer is not the body */
    if (p == 0 || at >= n || n - at != 4) return 0;
    unsigned v = 0; std::memcpy(&v, p + at, 4);
    return v == kGoneDiscardMark ? 1 : 0;
}
/* T-1575 D-orphan review fold LOW a: RECORD_GONE marked WIPE - the squad was wiped out (a death road) but no town is known for it: in place
   of the town, this one word after the stamp and nothing after it. The world server recycles the files of the persons only its shell
   listed (as for a town); it names no town, so no town's loss is counted. Rides world-server protocol 193 (unreleased) */
const unsigned kGoneWipeMark = 0xFFFFFFFEu;
inline void AppendGoneWipe(std::vector<char>* b) { if (b != 0) PutU32(b, kGoneWipeMark); }
// `at` = the byte after the stamp. 1 = the gone is marked WIPE, 0 = not.
inline int GoneIsWipe(const char* p, size_t n, size_t at)
{
    n = GoneBodyLen(p, n);   /* T-1578 group D: a base trailer is not the body */
    if (p == 0 || at >= n || n - at != 4) return 0;
    unsigned v = 0; std::memcpy(&v, p + at, 4);
    return v == kGoneWipeMark ? 1 : 0;
}
/* T-850: the whole RECORD_GONE payload (u32 id length, the id, the stamp's two u32 halves, then the town or the DISCARD word) - 1 = it is
   marked DISCARD, 0 = not, or too short to read (read as no discard: the permanent mark is then kept, as before). */
inline int GonePayloadIsDiscard(const std::vector<char>& payload)
{
    if (payload.size() < 4) return 0;
    unsigned len = 0; std::memcpy(&len, &payload[0], 4);
    if ((size_t)len > payload.size()) return 0;
    const size_t at = 4 + (size_t)len + 8;
    if (at > payload.size()) return 0;
    return GoneIsDiscard(&payload[0], payload.size(), at);
}
/* the whole RECORD_GONE payload marked WIPE (GoneIsWipe) - 1 = it is, 0 = not or too short to read */
inline int GonePayloadIsWipe(const std::vector<char>& payload)
{
    if (payload.size() < 4) return 0;
    unsigned len = 0; std::memcpy(&len, &payload[0], 4);
    if ((size_t)len > payload.size()) return 0;
    const size_t at = 4 + (size_t)len + 8;
    if (at > payload.size()) return 0;
    return GoneIsWipe(&payload[0], payload.size(), at);
}
/* T-1578 (T3469): the world server's answer to an upload made from a copy older than its squad's delete (squadbirth.h GoneNoteJudge): a
   RECORD_GONE payload - u32 id length, the id, the stamp's two u32 halves - then the delete's kind word: DISCARD, WIPE, or none (a plain
   delete); no town and no base trailer */
inline std::vector<char> GoneAnswerPayload(const std::string& id, long long stamp, int discard, int wipe)
{
    std::vector<char> b;
    PutU32(&b, (unsigned)id.size()); b.insert(b.end(), id.begin(), id.end());
    PutU32(&b, (unsigned)((unsigned long long)stamp & 0xFFFFFFFFULL)); PutU32(&b, (unsigned)((unsigned long long)stamp >> 32));
    if (discard != 0) AppendGoneDiscard(&b); else if (wipe != 0) AppendGoneWipe(&b);
    return b;
}
// RECORD_GONE's town, written after the stamp. false = not a usable town id (nothing is written).
inline bool AppendGoneTown(std::vector<char>* b, const std::string& town)
{
    if (b == 0 || !SidOk(town)) return false;
    PutU32(b, (unsigned)town.size()); b->insert(b->end(), town.begin(), town.end());
    return true;
}
// `at` = the byte after the stamp. 1 = a town was read, 0 = none was sent, -1 = the field is malformed.
inline int ReadGoneTown(const char* p, size_t n, size_t at, std::string* out)
{
    if (out == 0) return -1;
    out->clear();
    n = GoneBodyLen(p, n);   /* T-1578 group D: a base trailer is not the body */
    if (at >= n) return 0;
    if (GoneIsDiscard(p, n, at) != 0 || GoneIsWipe(p, n, at) != 0) return 0;   /* a discard names no town; nor does a town-less wipe-out's mark */
    if (p == 0 || n - at < 4) return -1;
    unsigned len = 0; std::memcpy(&len, p + at, 4);
    if (len == 0 || len > kMaxSid || n - at - 4 < (size_t)len) return -1;
    std::string s(p + at + 4, len);
    if (!SidOk(s)) return -1;
    out->swap(s);
    return 1;
}
/* T-1575 D-orphan re-check fold MED 2: RECORD_GONE of a town-named wipe-out marked KEEP - one word after the town and nothing after it: not
   every person the squad's record lists was reported dead (one moved to another squad whose write is not stored yet), so the world server
   keeps (orphans) the files only its shell listed instead of recycling them. The town is read as before (ReadGoneTown reads no further):
   the town's loss is counted as for any wipe-out. Rides world-server protocol 193 (unreleased) */
const unsigned kGoneKeepMark = 0xFFFFFFFDu;
inline void AppendGoneKeep(std::vector<char>* b) { if (b != 0) PutU32(b, kGoneKeepMark); }
// the whole RECORD_GONE payload: a town, then the KEEP word and nothing after it - 1 = it is, 0 = not or not readable
inline int GonePayloadTownKeeps(const std::vector<char>& payload)
{
    if (payload.size() < 4) return 0;
    unsigned len = 0; std::memcpy(&len, &payload[0], 4);
    if ((size_t)len > payload.size()) return 0;
    const size_t at = 4 + (size_t)len + 8;
    std::string town;
    if (at > payload.size() || ReadGoneTown(&payload[0], payload.size(), at, &town) != 1) return 0;
    const size_t k = at + 4 + town.size();
    const size_t bodyN = GoneBodyLen(&payload[0], payload.size());   /* T-1578 group D: a base trailer is not the body */
    if (k > bodyN || bodyN - k != 4) return 0;
    unsigned v = 0; std::memcpy(&v, &payload[k], 4);
    return v == kGoneKeepMark ? 1 : 0;
}
/* T-1575 D-orphan re-check fold MED 2: a wipe-out's delete recycles its persons' files (the WIPE mark, or a town without KEEP) only when
   every person the squad's record here lists (listed, uid known) is in its reported-dead list (listedReported, the gone list g_setGone);
   a list not read here (listRead != 1) recycles nobody. Else their files are kept as orphans, adopted by the record that lists them */
inline int GoneWipeRecycles(int listRead, int listed, int listedReported)
{
    return (listRead == 1 && listedReported >= listed) ? 1 : 0;
}

inline std::string Line(const std::string& sid, const Row& r)
{
    char b[48];
    _snprintf(b, 47, "\t%u\t%u\n", r.losses, r.refilled); b[47] = 0;
    return "v1\t" + sid + b;
}
// 1 = a row was read into the table (merged), 0 = the line is not a v1 row
inline int ParseLine(const std::string& line0, Table* t)
{
    std::string line(line0);
    while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == '\n')) line.erase(line.size() - 1);
    if (t == 0 || line.compare(0, 3, "v1\t") != 0) return 0;
    std::vector<std::string> f;
    size_t s = 3;
    for (;;) { const size_t e = line.find('\t', s); if (e == std::string::npos) { f.push_back(line.substr(s)); break; } f.push_back(line.substr(s, e - s)); s = e + 1; }
    if (f.size() != 3) return 0;
    for (size_t i = 1; i < 3; ++i) { if (f[i].empty() || f[i].size() > 9) return 0; for (size_t k = 0; k < f[i].size(); ++k) if (f[i][k] < '0' || f[i][k] > '9') return 0; }
    Row r;
    r.losses = (unsigned)std::strtoul(f[1].c_str(), 0, 10); r.refilled = (unsigned)std::strtoul(f[2].c_str(), 0, 10);
    if (!SidOk(f[0]) || !RowOk(r)) return 0;
    Merge(t, f[0], r);
    return 1;
}

// THE TOWNS A RECORD_GONE IS COUNTED AGAINST, on the world server. A game names a town after the stamp only when the group died
// (a group emptied by a hire, a merge or a stray delete names none), so no usable sent town = no loss ("" = nothing is counted). It
// sends the placed key, or, when the place is not sure, the town's OWN record name (UnsureTown): a town changes the version it shows,
// never its own record, so the loss goes on standing for it.
inline std::string GoneLossTown(const std::string& sentTown) { return SidOk(sentTown) ? sentTown : std::string(); }
// The second row of an unsure loss: the name the record held there gives, when it is another than the one sent. It can be a version's name,
// and the game may not have known whose; both names then stand for their towns, which only keeps more towns from being refilled. "" = none
// (a placed key needs no second row; "-" is a group with no home town).
inline std::string GoneLossAlso(const std::string& heldTown, const std::string& sentTown)
{
    if (!SidOk(sentTown) || KeyPlaced(sentTown) != 0 || !SidOk(heldTown) || heldTown == "-" || heldTown == sentTown) return std::string();
    return heldTown;
}

// THE WORLD AN UNSENT MESSAGE BELONGS TO. A REFILLED or a RECORD_GONE this game could not send waits for a later link; town ids and
// group ids recur across worlds, so each waits with the stamp of the world it was made in - the world's name and its id ("" = not
// known) - and at a WELCOME only those of the world the game is in now are kept (SameWorld); the rest are dropped.
inline std::string WorldStamp(const std::string& name, const std::string& id) { return name + '\x1f' + id; }
// 1 = the same world: the same name, and the same id or an id not known on either side. A stamp without the separator is no world.
inline int SameWorld(const std::string& was, const std::string& now)
{
    const size_t a = was.find('\x1f'), b = now.find('\x1f');
    if (a == std::string::npos || b == std::string::npos) return 0;
    if (was.compare(0, a, now, 0, b) != 0) return 0;
    const std::string ia = was.substr(a + 1), ib = now.substr(b + 1);
    return (ia.empty() || ib.empty() || ia == ib) ? 1 : 0;
}

// WHAT A TOWN'S WORLD RECORDS SAY ABOUT ITS PEOPLE (the game's StoreTownRecordTally fills it). Every group of the town that has a
// record is counted once: deleted, or living - and a living one is placed here, waiting to be placed here, in an area another
// game runs, unplaceable (no position, or its area cannot be read), or its creation from the record failed here.
struct Tally
{
    int living, placedHere, waitingHere, elsewhere, unplaceable, createFailed, deleted;
    Tally() : living(0), placedHere(0), waitingHere(0), elsewhere(0), unplaceable(0), createFailed(0), deleted(0) {}
};

// THE REFILL DECISION, at one check-up of one town. The engine reads are the caller's.
struct RefillIn
{
    int held;         // 1 = this game holds the town's area, its zone is live here and the town is in loaded range
    int settled;      // 1 = held for the refill's settle time
    int ready;        // 1 = the world server's opening push and this world's record snapshot are in (losses and records are known)
    int playerTown;   // 1 = the town's owner is a player's faction (or could not be read)
    int residents;    // groups on the town's residents list now; -1 = not read
    Tally tally;
    unsigned losses;  // the world server's recorded losses for the town (RowOf)
    unsigned refilled;// the world server's refilled flag (RowOf)
    int goneHere;     // groups of the town this game deleted on a death road since it started, plus its gones naming the town not sent yet
    RefillIn() : held(0), settled(0), ready(0), playerTown(0), residents(-1), losses(0), refilled(0), goneHere(0) {}
};
enum { kRdWaitNotHeld = 0, kRdWaitSettle, kRdWaitReady, kRdSkipPlayerTown, kRdSkipUnread, kRdSkipNotEmpty, kRdSkipRecords, kRdRefuseLoss, kRdSkipRefilled, kRdRefill, kRdN };
inline const char* DecideName(int d)
{
    static const char* const k[kRdN] = { "notHeld", "settling", "notReady", "playerTown", "unread", "notEmpty", "records", "loss", "refilled", "refill" };
    return (d >= 0 && d < kRdN) ? k[d] : "?";
}
// A town with a recorded loss - on the world server, a deleted group of it this game still knows, or a group of it this
// game deleted on a death road since it started or whose gone naming it is not sent yet - is never refilled. The game's own delete
// leaves no trace in the records the tally reads (DeleteEntryHere erases the note and the record), so goneHere is what carries it
// until the world server's row says so.
inline int RefillDecide(const RefillIn& in)
{
    if (in.held == 0) return kRdWaitNotHeld;
    if (in.settled == 0) return kRdWaitSettle;
    if (in.ready == 0) return kRdWaitReady;
    if (in.playerTown != 0) return kRdSkipPlayerTown;
    if (in.residents < 0) return kRdSkipUnread;
    if (in.residents > 0) return kRdSkipNotEmpty;
    if (in.tally.living > 0) return kRdSkipRecords;
    if (in.losses > 0 || in.tally.deleted > 0 || in.goneHere > 0) return kRdRefuseLoss;
    if (in.refilled != 0) return kRdSkipRefilled;
    return kRdRefill;
}
// THE REFILL, BUILDING BY BUILDING. A town starts being refilled on the game that holds its area when the
// refill decision says refill and the empty-town verdict says nothing accounts for it (FillStart). The game lists the town's
// buildings and, a few per frame, decides each one at the moment of acting (FillBuilding): the town's own facts first - this game
// still holds the area, the world server's row shows no loss and no refill, this game deleted none of the town's groups - then the
// building's: a player's (this game's, another player's stand-in, or an owner that cannot be read) is left alone, as is one
// another game's purchase or build row for which still waits here; one Kenshi's town
// population does not fill (populateAllTheBuildings' test) is skipped; one a loaded group or a living world record names as its
// home is skipped; a read that fails waits. Only then are the building's residents made, as Kenshi first made them.
inline int FillStart(int decide, int unexplained, int running) { return (decide == kRdRefill && unexplained != 0 && running == 0) ? 1 : 0; }
struct FillIn
{
    int held;          // 1 = this game holds the town's area, the zone is live and the town in loaded range
    unsigned losses;   // the world server's recorded losses for the town
    unsigned refilled; // the world server's refilled flag
    int goneHere;      // groups of the town this game deleted on a death road since it started, plus its gones not sent yet
    int owner;         // 1 = the building's owner is a player's faction (this game's, another player's, a stand-in) or could not be read
    int populatable;   // 1 = a building Kenshi's town population fills, 0 = not, -1 = unreadable
    int mayHere;       // 1 = this game may make people at the building's own area (decision 34's area answer)
    int home;          // the building's residents read: 1 = a loaded group names it as home, 0 = none, -1 = no complete answer
    int recordsHome;   // living world records whose group's home is this building
    int buildPending;  // another game's purchase or build row for the building still waits here: 1 yes, 0 no, -1 unread
    FillIn() : held(0), losses(0), refilled(0), goneHere(0), owner(1), populatable(-1), mayHere(0), home(-1), recordsHome(0), buildPending(0) {}
};
enum { kFbStopNotHeld = 0, kFbStopLoss, kFbStopRefilled, kFbSkipOwned, kFbSkipNotPop, kFbSkipHome, kFbWait, kFbFill, kFbN };
inline const char* FillName(int v)
{
    static const char* const k[kFbN] = { "notHeld", "loss", "refilled", "owned", "notPopulated", "home", "wait", "fill" };
    return (v >= 0 && v < kFbN) ? k[v] : "?";
}
inline bool FillStops(int v) { return v >= kFbStopNotHeld && v <= kFbStopRefilled; }   // the town's refill ends here, nothing is sent
inline bool FillSkips(int v) { return v >= kFbSkipOwned && v <= kFbSkipHome; }         // the building is handled without being filled
inline int FillBuilding(const FillIn& in)
{
    if (in.held == 0) return kFbStopNotHeld;
    if (in.losses > 0 || in.goneHere > 0) return kFbStopLoss;
    if (in.refilled != 0) return kFbStopRefilled;
    if (in.owner != 0 || in.buildPending > 0) return kFbSkipOwned;
    if (in.populatable == 0) return kFbSkipNotPop;
    if (in.home > 0 || in.recordsHome > 0) return kFbSkipHome;
    if (in.populatable < 0 || in.home < 0 || in.buildPending < 0 || in.mayHere == 0) return kFbWait;
    return kFbFill;
}
// What one engine call for a building leaves: ran = WorldGenRerunPopulate's answer (1 ran, 0 set aside by the gate, -1 no original
// or a fault), made / refused = the groups this call made / the creations refused inside it, tries = calls for this building so far
// (this one included). A call that ran and made groups, or ran and was refused nothing, is done; a set-aside call or one whose every
// creation was refused is tried again later; a fault is tried again up to kFillFaultTries calls and then given up.
const int kFillFaultTries = 3;
enum { kFrDone = 0, kFrRetry, kFrGiveUp };
inline int FillAfterRun(int ran, long long made, long long refused, int tries)
{
    if (ran == 1) return (made == 0 && refused > 0) ? kFrRetry : kFrDone;
    if (ran == 0) return kFrRetry;
    return tries < kFillFaultTries ? kFrRetry : kFrGiveUp;
}
// A BUILDING THAT IS PUT OFF - a read that did not complete, an area this game may not make people in, a key that does not resolve
// to one building, no object factory yet - or whose call is to be repeated is looked at again after the retry gap. Every put-off
// is counted; at kFillWaitCap the building is handled without being filled (kFwGiveUp), so a town's refill always ends.
const int kFillWaitCap = 30;
enum { kFwAgain = 0, kFwGiveUp };
inline int FillWaitStep(int waits) { return waits >= kFillWaitCap ? kFwGiveUp : kFwAgain; }   // waits = the put-offs so far, this one included
// THE TOWN IS DONE when no building of it is left to handle: REFILLED goes once when at least one building was filled (kTdSend);
// a town in which nothing could be filled is dropped without it (kTdNothing), so the row never says refilled for a town still empty.
enum { kTdSend = 1, kTdNothing };
inline int TownFillDone(int filled) { return filled > 0 ? kTdSend : kTdNothing; }
// A REFILL THAT STOPS PART-WAY. When it stops because this game no longer holds the town's area (or the town left loaded range) after
// filling at least one building, those buildings' people exist: the town is marked refilled and REFILLED goes (kTdSend), so no other
// game refills it. A stop for a recorded loss or for another game's refill sends nothing.
inline int FillStopDone(int stop, int filled) { return (stop == kFbStopNotHeld && filled > 0) ? kTdSend : kTdNothing; }
// A building this refill's own call was set aside for (the residents gate set its squads aside; the re-offer makes them later) and
// that now has residents homed there was filled through that re-offer: it counts as filled.
inline int FillSkipFilled(int verdict, int setAsideBefore) { return (verdict == kFbSkipHome && setAsideBefore != 0) ? 1 : 0; }

// T-798: THE TOWN-LEVEL GATE the town refill and the empty-building repair share (towngen.cpp ErTownGate). HoldSettled: this game has
// held the town's area for at least settleMs (heldMs = time since the hold began, read while held). TownGateOpen: held, settled, and
// ready (the opening push, the record snapshot and the relay link are in, so the loss rows, the records and the notes are known).
inline int HoldSettled(int held, unsigned heldMs, unsigned settleMs) { return (held != 0 && heldMs >= settleMs) ? 1 : 0; }
inline int TownGateOpen(int held, int settled, int ready) { return (held != 0 && settled != 0 && ready != 0) ? 1 : 0; }

}   // namespace townrefill

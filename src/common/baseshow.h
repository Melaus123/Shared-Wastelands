#pragma once
/* T-811: TEAMMATES' BASES ON THE MAP (SHOW, world-server kind 78, protocol 100; its keys TOWNS SHOW KEYS since 101). Compiled into the world server (store_main.cpp), the
   game (build.cpp, store.cpp) and the offline suite (test_main.cpp). Pure: no disk, no clock, no engine. Header-only. No C++11.

   Each game says its own outposts to the world server every 5 s (townkeep.h SAY); the world server keeps them per player in
   player-towns.txt, also while that player is offline. SHOW carries, to each game, the outposts of the OTHER players in its player's
   faction of players (the T-546 team: founder and members; a player in no team is sent an empty list) - each with the owner's
   player name. It is sent when a game is admitted, when player-towns.txt changes and when the team table changes, and only when
   the list a game would be sent differs from the last one it was sent.
   The game finds or founds each outpost once - a player town of the owner's stand-in faction at that centre (within
   kSameBaseRadius) is taken, else one is founded the engine's way (TownFoundPlayer) and given the stand-in faction - named
   "<outpost name> (<player name>)" (Label). The town is looked up by its handle words at every use (its address is never kept).
   A base whose row goes, while the list came whole, is taken out of this world the engine's way (TownDestroy) when this game
   founded it and no loaded piece names it as its town (GoneStep), and its model-piece store is empty (StoreKeep); the same before
   every game save, so the save does not hold it, and it is founded again at the next drain. One the store gate keeps through a save
   is in that save: after a reload it is taken up again by its mark (LeftoverMark) and taken out once its store is empty.
   WIRE (little-endian, as every world-server message): u32 flags (kFlagCut: the list was cut, so a missing row is not a removed
   one), u32 count 0..kMaxShowRows, count x ROW
     ROW  i32 owner slot, f32 x, f32 y (height), f32 z, str outpost name (0..128 bytes, no control characters),
          str owner's player name (0..128 bytes, no control characters; empty = not known), u32 size level 0..townkeep::kLevelMax,
          T-1047 step 5 (protocol 116): u32 outpost id 0..townkeep::kOutpostIdMax (0 = none yet), u32 kind (kShowOther 0 / kShowMate 1 /
          kShowOwn 2), 5 x i32 the handle words the owner's game said for the outpost (0 = none said),
          T-940 (protocol 119): f32 anchor x, f32 anchor z - the outpost's fixed anchor (townkeep.h THE FIXED ANCHOR), the centre of
          its building zone (buildnear.h ZoneVerdict),
          T-1580 (F2548 c, protocol 210): i32 open to public - the outpost's Town+0x380 as its owner's game last said it (0 / 1; -1 = not
          said). Every game lays it on its town for the row (PublicLayStep): the owner's game at a load (its own outposts, before its first
          SAY), every other game on its copy at each apply and after each area load here (the engine's town loader 0x3715C0:396-402 sets
          a town this player does not own back to its game data value),
          T-1440 (protocol 223): f32 radius - the outpost's radius as its owner's game last said it (townkeep.h TOWN; 0 < r <=
          townkeep::kRadiusMax, -1 = not said). Every other game keeps it on its copy's record (Shown.radius), its keep-away for
          wandering groups measures the copy with it (KeepAwayRadius), and the copy itself is laid to that size (T-1635, SizeLayStep),
          T-1724 (protocol 231): u32 into - the id of the outpost this one stands in for (onebase.h: overlapping outposts of one
          team are one; 0 = none). Every row carries it, the viewer's own too
   EVERY GAME A COPY (T-1047 step 5, owner 1102 a, 2026-10-25): SHOW carries every player's outposts (RowsForAll): the viewer's own
   (kShowOwn - no copy is made; its id and handle words let the game name its own outposts by id), its teammates' (kShowMate, the
   T-546 team, as before) and every other player's (kShowOther). A teammate's copy is on the map at once; another player's copy is
   made HIDDEN - the engine's own discovered mark cleared (Town vt+0x330(0), TownBase+0x180, and the name-known mark vt+0x348(0)) -
   and the engine's discovery tick (0x92E7E0) discovers it by the game's own rule when this player's people come near it, exactly as
   an undiscovered town (HideStep). The outpost ids this player has discovered (NoteDiscovered: another player's outpost the engine
   marked discovered here, and every outpost shown as a teammate's - seen on the map, so an ex-teammate's stays shown) are kept PER
   SAVE, as the game keeps its own towns' discovered marks (fold 1, manager call 2026-10-25): written beside each save
   (kDiscoveredFile, EncodeDiscovered; store.cpp, the road of multiplayer.money) and read at that save's load, so a copy made again
   (after a save, a reload) is not hidden again and a load of an older save forgets what was discovered after it.
   THE ICON (owner 874 a): the engine draws the growing outpost icon only for a town of this game's own player faction (0x48CEE0:
   Faction+0x250 set -> its icon by Town+0x388, the size level; else by the town type Town+0xD8). build.cpp hooks Town vt+0x378 /
   +0x380 for the towns it shows for a teammate: the icon the engine gives a player outpost of the row's size level
   (IconNameOfLevel: the name 0x48CEE0 writes for that level, written into the call's answer - no town field is touched) and the
   player outposts' map layer (kOutpostMapLayer).
   THE MOD'S OWN BASES ARE KNOWN BY THE TOWN ITSELF (LeftoverMark): a player town owned by a stand-in faction (its record coop-p<slot>)
   that stands at no kept outpost's centre and is named in the label form (LabelForm) - or, with another name (a save holds the
   name of the player's own towns only), stands inside no kept outpost's reach (InKeptReach). A base that a save held, or that
   stood when the game was closed, is so taken up again after a reload: a row at its centre adopts it, else a row of its owner
   whose outpost's reach holds it (MatchReach: the centre moved while this game was away), else it is taken out.
     str = u32 length, the bytes.
   THE PIECES' TOWN (owner 936 / 937, 2026-10-17; protocol 101): each SHOW is followed by TOWNS SHOW KEYS (townkeep.h kOpShowKeys) -
   per shown row the said keys of the outpost's linked pieces (KeyRowsFor). The game links each loaded copy whose key is on a row of
   its owner to the town it shows for that row (LinkStep), re-checked at every look (a copy made later, a town made later, a link on
   the owner's game and a reload all converge); a copy in a shown town that is on no key row of it, while that row is not cut and
   said its key earlier this world (SeenRow: one the engine put there at creation and the row never said stays), is put back in the
   town building creation would choose with the shown towns left out (PutBackPick). Before a base founded here is
   taken out (its row went, or a save was asked for) its copies this game linked are put back the same way, so a save holds none
   linked to it; they are linked again after the save. So the copies of a teammate's
   outpost run their power grid on this game too (no power is ever sent between games: powerwire.h). */
#include <string>
#include <vector>
#include <set>
#include <map>
#include <cstring>
#include <cstdio>
#include "nametag.h"    /* T-947: the name tags' levels and colours - another player's base on the map in the same colour */
#include "townmove.h"   /* T-1551: townmove::IdentityState (ApplyIdentity) */
#include "townkeep.h"   /* the said outposts (TownRow), keptwire's PutU32 / PutStr / TextOk / FloatOk / NearXZ */

namespace baseshow {

const unsigned kMsgShow = 78;
const unsigned kProtocol = 232;   /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries SHOW (101: SHOW KEYS follows each SHOW; 116: every player's outposts, each with its id, kind and handle words; 119: each with its fixed anchor, T-940) */





const int kShowOther = 0, kShowMate = 1, kShowOwn = 2;   /* T-1047 step 5: a SHOW row's kind */
const unsigned kFlagCut = 1;
const size_t kMaxShowRows = 256;   /* teammate outposts in one SHOW */
const size_t kShowMsgBytes = townkeep::kTownsMsgBytes;   /* one SHOW at most: as a TOWNS message */
const float kSameBaseRadius = townkeep::kTownSameRadius;   /* a town this close (x, z) to a row's centre is that row's base */

struct ShowRow
{
    int owner;            /* the owner's player slot */
    float pos[3];         /* the outpost's centre: x, height, z */
    std::string name;     /* the outpost's name as its owner's game reads it */
    std::string ownerName;   /* the owner's player name ("" = not known) */
    int level;            /* the outpost's size level 0..townkeep::kLevelMax */
    unsigned id;          /* T-1047 step 5: the world server's outpost id (townkeep.h; 0 = none yet) */
    int kind;             /* T-1047 step 5: kShowOther, kShowMate or kShowOwn */
    int hand[5];          /* T-1047 step 5: the handle words the owner's game said for the outpost (a town on THAT game only) */
    float anchor[2];      /* T-940: the outpost's fixed anchor x, z (its zone's centre; never moved by the centre's drift) */
    int pub;              /* T-1580: open to public as the owner's game last said it (0 / 1; -1 = not said) */
    float radius;         /* T-1440: the outpost's radius as the owner's game last said it (0 < r <= townkeep::kRadiusMax; -1 = not said) */
    unsigned into;        /* T-1724 (onebase.h): the id of the outpost this one stands in for, the final one; 0 = none */
    ShowRow() : owner(-1), level(0), id(0), kind(kShowMate), pub(-1), radius(-1.0f), into(0) { pos[0] = pos[1] = pos[2] = 0.0f; for (int i = 0; i < 5; ++i) hand[i] = 0; anchor[0] = anchor[1] = 0.0f; }
};

inline bool RowOk(const ShowRow& r)
{
    if (r.owner < 0 || r.owner > townkeep::kOwnerMax || r.level < 0 || r.level > townkeep::kLevelMax) return false;
    if (r.id > townkeep::kOutpostIdMax || r.into > townkeep::kOutpostIdMax || r.kind < kShowOther || r.kind > kShowOwn) return false;
    if (r.pub < -1 || r.pub > 1) return false;   /* T-1580 */
    if (!townkeep::RadiusOk(r.radius)) return false;   /* T-1440 */
    for (int j = 0; j < 3; ++j) if (!keptwire::FloatOk(r.pos[j])) return false;
    if (!keptwire::FloatOk(r.anchor[0]) || !keptwire::FloatOk(r.anchor[1])) return false;   /* T-940 */
    return keptwire::TextOk(r.name, keptwire::kStrMax, true) && keptwire::TextOk(r.ownerName, keptwire::kStrMax, true);
}
inline size_t RowBytes(const ShowRow& r) { return 4 + 12 + 4 + r.name.size() + 4 + r.ownerName.size() + 4 + 4 + 4 + 20 + 8 + 4 + 4 + 4; }   /* T-1580: + open to public; T-1440: + the radius; T-1724: + into */

/* the rows one game is sent: the said outposts of every slot in `mates` (the viewer's teammates), never the viewer's own, each with
   its owner's name; a row that is not sendable is left out. At most kMaxShowRows rows and kShowMsgBytes bytes: *cut = 1 when a row
   was left out for room. */
/* T-1047 step 5: the rows of the kinds in `kinds` (bit 1 << kind), in three passes - the viewer's own, its teammates', every other
   player's - so a cut leaves out other players' rows first */
inline std::vector<ShowRow> RowsOfKinds(const std::vector<townkeep::TownRow>& said, int viewer, const std::set<int>& mates,
                                        const std::map<int, std::string>& names, int* cut, unsigned kinds)
{
    std::vector<ShowRow> out;
    size_t bytes = 8;
    if (cut != 0) *cut = 0;
    const int order[3] = { kShowOwn, kShowMate, kShowOther };
    for (int pass = 0; pass < 3; ++pass)
    {
        if ((kinds & (1u << order[pass])) == 0) continue;
        for (size_t i = 0; i < said.size(); ++i)
        {
            const townkeep::TownRow& t = said[i];
            const int kind = (t.owner == viewer) ? kShowOwn : (mates.count(t.owner) != 0 ? kShowMate : kShowOther);
            if (kind != order[pass]) continue;
            ShowRow r;
            r.owner = t.owner;
            for (int j = 0; j < 3; ++j) r.pos[j] = t.pos[j];
            r.name = townkeep::NameFit(t.name);
            r.level = t.level;
            r.id = t.id;
            r.kind = kind;
            for (int j = 0; j < 5; ++j) r.hand[j] = t.hand[j];
            townkeep::AnchorOf(t, &r.anchor[0], &r.anchor[1]);   /* T-940 */
            r.pub = t.pub;   /* T-1580 */
            r.radius = t.radius;   /* T-1440 */
            r.into = t.into;   /* T-1724 */
            std::map<int, std::string>::const_iterator nm = names.find(t.owner);
            if (nm != names.end()) r.ownerName = townkeep::NameFit(nm->second);
            if (!RowOk(r)) continue;
            if (out.size() >= kMaxShowRows || bytes + RowBytes(r) > kShowMsgBytes) { if (cut != 0) *cut = 1; continue; }
            bytes += RowBytes(r);
            out.push_back(r);
        }
    }
    return out;
}
/* the viewer's teammates' rows alone (kShowMate) */
inline std::vector<ShowRow> RowsFor(const std::vector<townkeep::TownRow>& said, int viewer, const std::set<int>& mates,
                                    const std::map<int, std::string>& names, int* cut)
{
    return RowsOfKinds(said, viewer, mates, names, cut, 1u << kShowMate);
}
/* T-1047 step 5 (owner 1102 a): what the world server sends - every player's outposts: the viewer's own, its teammates', every other
   player's (names: every owner's player name) */
inline std::vector<ShowRow> RowsForAll(const std::vector<townkeep::TownRow>& said, int viewer, const std::set<int>& mates,
                                       const std::map<int, std::string>& names, int* cut)
{
    return RowsOfKinds(said, viewer, mates, names, cut, (1u << kShowOwn) | (1u << kShowMate) | (1u << kShowOther));
}

/* SHOW KEYS (townkeep.h kOpShowKeys): one row per shown row, in its order - the first said outpost of the row's owner at exactly the
   row's centre (RowsFor copies the centre bit for bit), with its name, size level, keys and cut flag, and (T-924) the handle words its
   owner's game said for it - an identity a game matches its copy by (MatchIdent), never a town on another game; the same five words
   the wire always carried (they were 0): no new field, no protocol change. A said row not valid for SHOW KEYS is left out (that row's copies are then not linked on the viewer's game, and none is unlinked) */
inline std::vector<townkeep::TownRow> KeyRowsFor(const std::vector<townkeep::TownRow>& said, const std::vector<ShowRow>& shown)
{
    std::vector<townkeep::TownRow> out;
    for (size_t r = 0; r < shown.size() && out.size() < townkeep::kMaxShowKeyRows; ++r)
        for (size_t i = 0; i < said.size() && shown[r].kind != kShowOwn; ++i)   /* T-1047 step 5: no copy of the viewer's own outpost: no key row */
        {
            const townkeep::TownRow& t = said[i];
            if (t.owner != shown[r].owner || t.pos[0] != shown[r].pos[0] || t.pos[1] != shown[r].pos[1] || t.pos[2] != shown[r].pos[2]) continue;
            townkeep::TownRow k;
            k.owner = t.owner;
            for (int j = 0; j < 3; ++j) k.pos[j] = t.pos[j];
            k.name = townkeep::NameFit(t.name);
            k.keys = t.keys;
            k.cut = t.cut != 0 ? 1 : 0;
            k.level = t.level;
            for (int j = 0; j < 5; ++j) k.hand[j] = t.hand[j];   /* T-924: the owner's own town handle words (0 when its game said none) */
            if (townkeep::RowOk(k, townkeep::kOpShowKeys)) out.push_back(k);
            break;
        }
    return out;
}
inline bool Encode(std::vector<char>* out, unsigned flags, const std::vector<ShowRow>& rows)
{
    if (flags > kFlagCut || rows.size() > kMaxShowRows) return false;
    std::vector<char> b;
    keptwire::PutU32(&b, flags);
    keptwire::PutU32(&b, (unsigned)rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const ShowRow& r = rows[i];
        if (!RowOk(r)) return false;
        unsigned u = 0;
        std::memcpy(&u, &r.owner, 4); keptwire::PutU32(&b, u);
        for (int j = 0; j < 3; ++j) { std::memcpy(&u, &r.pos[j], 4); keptwire::PutU32(&b, u); }
        keptwire::PutStr(&b, r.name);
        keptwire::PutStr(&b, r.ownerName);
        keptwire::PutU32(&b, (unsigned)r.level);
        keptwire::PutU32(&b, r.id);                   /* T-1047 step 5 */
        keptwire::PutU32(&b, (unsigned)r.kind);
        for (int j = 0; j < 5; ++j) { std::memcpy(&u, &r.hand[j], 4); keptwire::PutU32(&b, u); }
        for (int j = 0; j < 2; ++j) { std::memcpy(&u, &r.anchor[j], 4); keptwire::PutU32(&b, u); }   /* T-940 */
        std::memcpy(&u, &r.pub, 4); keptwire::PutU32(&b, u);   /* T-1580 */
        std::memcpy(&u, &r.radius, 4); keptwire::PutU32(&b, u);   /* T-1440 */
        keptwire::PutU32(&b, r.into);   /* T-1724 */
    }
    if (b.size() > kShowMsgBytes) return false;
    out->swap(b);
    return true;
}
/* 1 = read whole and every row valid; 0 = refused (nothing taken) */
inline int Decode(const char* p, size_t n, unsigned* flags, std::vector<ShowRow>* rows)
{
    townkeep::TkReader rd(p, n);
    const unsigned f = rd.U32();
    const unsigned count = rd.U32();
    if (rd.bad || f > kFlagCut || count > kMaxShowRows) return 0;
    std::vector<ShowRow> got;
    for (unsigned i = 0; i < count; ++i)
    {
        ShowRow r;
        r.owner = rd.I32();
        for (int j = 0; j < 3; ++j) r.pos[j] = rd.F32();
        const unsigned ln = rd.U32();
        if (rd.bad || ln > keptwire::kStrMax || n - rd.at < ln) return 0;
        r.name.assign(p + rd.at, ln); rd.at += ln;
        const unsigned lo = rd.U32();
        if (rd.bad || lo > keptwire::kStrMax || n - rd.at < lo) return 0;
        r.ownerName.assign(p + rd.at, lo); rd.at += lo;
        const unsigned lv = rd.U32();
        r.level = lv > (unsigned)townkeep::kLevelMax ? -1 : (int)lv;   /* -1: refused by RowOk */
        r.id = rd.U32();                               /* T-1047 step 5: past kOutpostIdMax refused by RowOk */
        const unsigned kd = rd.U32();
        r.kind = kd > (unsigned)kShowOwn ? -1 : (int)kd;   /* -1: refused by RowOk */
        for (int j = 0; j < 5; ++j) r.hand[j] = rd.I32();
        for (int j = 0; j < 2; ++j) r.anchor[j] = rd.F32();   /* T-940 */
        r.pub = rd.I32();   /* T-1580: past -1..1 refused by RowOk */
        r.radius = rd.F32();   /* T-1440: anything but -1 or 0 < r <= townkeep::kRadiusMax refused by RowOk */
        r.into = rd.U32();   /* T-1724: past kOutpostIdMax refused by RowOk */
        if (rd.bad || !RowOk(r)) return 0;
        got.push_back(r);
    }
    if (rd.bad || rd.at != n) return 0;
    *flags = f;
    rows->swap(got);
    return 1;
}

/* the town's name on the map: "<outpost name> (<player name>)" ("(<player name>)" for an outpost with no name; the outpost name
   alone when no player name is given - the game always gives one). At most keptwire::kStrMax bytes: the player's name is cut to
   kLabelPlayerMax bytes, then the outpost name is shortened, so the label form (LabelForm) is always kept. */
const size_t kLabelPlayerMax = 64;
inline std::string Label(const std::string& base, const std::string& player)
{
    const std::string b = townkeep::NameFit(base);
    std::string pl = townkeep::NameFit(player);
    if (pl.empty()) return b;
    if (pl.size() > kLabelPlayerMax) pl.resize(kLabelPlayerMax);
    const std::string suffix = (b.empty() ? "(" : " (") + pl + ")";
    const size_t room = keptwire::kStrMax - suffix.size();
    return (b.size() > room ? b.substr(0, room) : b) + suffix;
}
/* a name in the label form: it ends with ')' and holds a '(' before it */
inline bool LabelForm(const std::string& name)
{
    if (name.size() < 3 || name[name.size() - 1] != ')') return false;
    const std::string::size_type o = name.rfind('(', name.size() - 2);
    return o != std::string::npos && o + 2 < name.size();
}
/* 1 = a player town this mod made for a teammate: owned by a stand-in (standInSlot >= 0: its faction record is coop-p<slot>), at no
   kept outpost's centre (the reset's own towns are never taken for one), and named in the label form or inside no kept outpost's
   reach (keptReach 0; 1 = inside one, or not known: the kept list is not in) - a kept outpost's town carries no label, and its
   centre can have moved from its row's */
inline int LeftoverMark(int standInSlot, int labelForm, int nearKept, int keptReach = 1)
{
    return (standInSlot >= 0 && nearKept == 0 && (labelForm != 0 || keptReach == 0)) ? 1 : 0;
}
/* an outpost's reach round its centre: the radius its owner's game said, else the engine's own for an outpost without one (0x925FE0) */
const float kReachUnsaid = 2500.0f;
inline float Reach(float saidRadius) { return townkeep::RadiusSaid(saidRadius) ? saidRadius : kReachUnsaid; }
/* 1 = the spot is inside the reach of a kept outpost, whoever's */
inline int InKeptReach(const float* pos, const std::vector<townkeep::TownRow>& kept)
{
    for (size_t k = 0; k < kept.size(); ++k)
        if (keptwire::NearXZ(pos[0], pos[2], kept[k].pos[0], kept[k].pos[2], Reach(kept[k].radius)) != 0) return 1;
    return 0;
}

/* ---- the game's side: what it shows ---- */
struct Shown
{
    int owner;
    float pos[3];
    int hand[5];   /* the town's handle words in THIS game (all 0: none standing now - found or taken at the next apply) */
    int ours;      /* 1 = this game founded the town for the row (it may take it out); 0 = a town that stood already (never taken out here) */
    int level;     /* the row's size level: the outpost icon the map hook draws for it */
    int oursDue;   /* 1 = taken while the kept list was not in and not known as this mod's own: judged once it is (LeftoverMark) */
    int going;     /* 1 = its row went and it is not taken out yet (a loaded piece names it, or the destroy faulted): tried again */
    int drawn;     /* T-811 log: 1 = the map made its marker (the icon hook ran for its town) */
    std::string markSaid;   /* T-811 log: the icon / colour last written in its [TEAMBASE] map marker line ("" = none yet) */
    int ownerHand[5];       /* T-924: the owner's own town handle words, from its key row (all 0: not known) */
    std::set<std::string> keys;   /* T-924: the keys its key row last named (a re-founded outpost keeps its pieces' keys) */
    unsigned id;            /* T-1047 step 5: its row's outpost id (0 = not known) */
    int kind;               /* T-1047 step 5: its row's kind (kShowMate / kShowOther) */
    int hidden;             /* T-1047 step 5: 1 = this game cleared its town's discovered mark (HideStep); its discovery is watched */
    int pub;                /* T-1580: its row's open to public (-1 = not said): laid on its town at each apply and after each area load */
    float radius;           /* T-1440: its row's radius (-1 = not said): the keep-away's radius for its town (KeepAwayRadius), and its town's size (T-1635, SizeLayStep) */
    Shown() : owner(-1), ours(0), level(0), oursDue(0), going(0), drawn(0), id(0), kind(kShowMate), hidden(0), pub(-1), radius(-1.0f) { pos[0] = pos[1] = pos[2] = 0.0f; for (int i = 0; i < 5; ++i) { hand[i] = 0; ownerHand[i] = 0; } }
};
/* T-1440: the radius the outpost's owner's game said for the town with handle words `hand` on this game (a copy record that names
   it - Shown.hand, all 0 never matches): the first SAID radius among the records that name it, so a record whose row said none does
   not hide a later one that said it; -1 = not said (no record names it, or none of those said one) */
inline float SaidRadiusOf(const std::vector<Shown>& shown, const int* hand)
{
    if (!townkeep::HandKnown(hand)) return -1.0f;
    for (size_t i = 0; i < shown.size(); ++i)
        if (townkeep::HandSame(shown[i].hand, hand) && townkeep::RadiusSaid(shown[i].radius)) return shown[i].radius;
    return -1.0f;
}
/* T-1440: the radius the keep-away for wandering groups measures a teammate's town with: the radius its owner's game said when said,
   else the town's own getter's value on this game (own) */
inline float KeepAwayRadius(float said, float own) { return townkeep::RadiusSaid(said) ? said : own; }
/* T-924 IDENTITY: the key row of a SHOW row - the one of the same owner at exactly its centre (KeyRowsFor copies it bit for bit;
   -1 none: the SHOW KEYS for it has not come yet) */
inline int KeyRowOfRow(const ShowRow& r, const std::vector<townkeep::TownRow>& keyRows)
{
    for (size_t k = 0; k < keyRows.size(); ++k)
        if (keyRows[k].owner == r.owner && keyRows[k].pos[0] == r.pos[0] && keyRows[k].pos[1] == r.pos[1] && keyRows[k].pos[2] == r.pos[2]) return (int)k;
    return -1;
}
/* a shown base takes its row's identity: the owner's town handle words when its key row carries them, its keys when it names any
   (a key row with neither leaves what the base knew) */
inline void ShownIdentity(Shown* s, const townkeep::TownRow& keyRow)
{
    if (townkeep::HandKnown(keyRow.hand)) for (int i = 0; i < 5; ++i) s->ownerHand[i] = keyRow.hand[i];
    if (!keyRow.keys.empty()) { s->keys.clear(); s->keys.insert(keyRow.keys.begin(), keyRow.keys.end()); }
}
/* T-1551 (F2368): a base takes its row's identity (ShownIdentity) and the answer says whether the owner's town handle is the one it
   held before (townmove::IdentityState: 1 same, 0 changed, -1 not known) - read BEFORE the write, so a changed handle is never
   compared with itself. hadBase 0: a base new this apply (no handle before it); keyRow 0: no key row yet (nothing written) */
inline int ApplyIdentity(Shown* s, int hadBase, const townkeep::TownRow* keyRow)
{
    const int st = townmove::IdentityState(hadBase != 0 ? s->ownerHand : (const int*)0, keyRow != 0 ? keyRow->hand : (const int*)0);
    if (keyRow != 0) ShownIdentity(s, *keyRow);
    return st;
}
inline int SharesKey(const Shown& s, const townkeep::TownRow& keyRow)
{
    for (size_t k = 0; k < keyRow.keys.size(); ++k) if (s.keys.count(keyRow.keys[k]) != 0) return 1;
    return 0;
}
/* each row's shown base (-1 none), of the same owner, not yet matched, in three passes: 1. the owner's town handle (the row's key
   row carries it and the base knows it, the same words); 2. a shared piece key (an outpost the owner's game founded again, with a new
   handle and a moved centre, still holds its pieces); 3. today's rule, the first within kSameBaseRadius of the row's centre - only
   for a pair whose identity is not known on both sides (a world server that sends zeros, a base taken up before its key row came).
   A matched row whose centre moved keeps its base (no second copy). *gone: the shown bases no row matched, in order */
inline void MatchIdent(const std::vector<Shown>& shown, const std::vector<ShowRow>& rows, const std::vector<townkeep::TownRow>& keyRows,
                       std::vector<int>* rowTo, std::vector<size_t>* gone)
{
    std::vector<int> used(shown.size(), 0);
    rowTo->assign(rows.size(), -1);
    std::vector<int> kr(rows.size(), -1);
    for (size_t r = 0; r < rows.size(); ++r) kr[r] = KeyRowOfRow(rows[r], keyRows);
    for (size_t r = 0; r < rows.size(); ++r)
    {   /* T-1047 step 5, pass 0: the same outpost id (the world server's identity, both sides knowing it) */
        if (rows[r].id == 0) continue;
        for (size_t s = 0; s < shown.size(); ++s)
            if (used[s] == 0 && shown[s].owner == rows[r].owner && shown[s].id == rows[r].id) { used[s] = 1; (*rowTo)[r] = (int)s; break; }
    }
    for (size_t r = 0; r < rows.size(); ++r)
    {
        if ((*rowTo)[r] >= 0) continue;
        if (kr[r] < 0 || !townkeep::HandKnown(keyRows[(size_t)kr[r]].hand)) continue;
        for (size_t s = 0; s < shown.size(); ++s)
            if (used[s] == 0 && shown[s].owner == rows[r].owner && townkeep::HandKnown(shown[s].ownerHand) && townkeep::HandSame(shown[s].ownerHand, keyRows[(size_t)kr[r]].hand))
            { used[s] = 1; (*rowTo)[r] = (int)s; break; }
    }
    for (size_t r = 0; r < rows.size(); ++r)
    {
        if ((*rowTo)[r] >= 0 || kr[r] < 0) continue;
        for (size_t s = 0; s < shown.size(); ++s)
            if (used[s] == 0 && shown[s].owner == rows[r].owner && SharesKey(shown[s], keyRows[(size_t)kr[r]]) != 0)
            { used[s] = 1; (*rowTo)[r] = (int)s; break; }
    }
    for (size_t r = 0; r < rows.size(); ++r)
    {
        if ((*rowTo)[r] >= 0) continue;
        const bool rowHand = kr[r] >= 0 && townkeep::HandKnown(keyRows[(size_t)kr[r]].hand);
        for (size_t s = 0; s < shown.size(); ++s)
            if (used[s] == 0 && shown[s].owner == rows[r].owner && (!rowHand || !townkeep::HandKnown(shown[s].ownerHand))
                && keptwire::NearXZ(shown[s].pos[0], shown[s].pos[2], rows[r].pos[0], rows[r].pos[2], kSameBaseRadius) != 0)
            { used[s] = 1; (*rowTo)[r] = (int)s; break; }
    }
    gone->clear();
    for (size_t s = 0; s < shown.size(); ++s) if (used[s] == 0) gone->push_back(s);
}
/* after MatchIdent, for the rows it left (rowWait 1: waits for its SHOW KEYS, left): a base of the mod's own whose owner's town is not
   known (one taken up from a save) goes to the row of the same owner whose outpost's reach (Reach) holds it - the nearest pair first,
   each base and each row once. Two known ids are never paired (MatchIdent pairs equal ones). So an outpost whose centre moved while
   this game was away keeps its copy (townmove::Decide moves it or founds it again), and no second one is founded beside it */
inline void MatchReach(const std::vector<Shown>& shown, const std::vector<ShowRow>& rows, const std::vector<int>& rowWait, std::vector<int>* rowTo)
{
    std::vector<int> used(shown.size(), 0);
    for (size_t r = 0; r < rowTo->size(); ++r) if ((*rowTo)[r] >= 0) used[(size_t)(*rowTo)[r]] = 1;
    for (;;)
    {
        int br = -1, bs = -1;
        float bd = 0.0f;
        for (size_t r = 0; r < rows.size(); ++r)
        {
            if ((*rowTo)[r] >= 0 || rowWait[r] != 0) continue;
            const float reach = Reach(rows[r].radius);
            for (size_t s = 0; s < shown.size(); ++s)
            {
                if (used[s] != 0 || shown[s].ours == 0 || shown[s].owner != rows[r].owner || townkeep::HandKnown(shown[s].ownerHand)) continue;
                if (shown[s].id != 0 && rows[r].id != 0) continue;
                const float dx = shown[s].pos[0] - rows[r].pos[0], dz = shown[s].pos[2] - rows[r].pos[2];
                const float d2 = dx * dx + dz * dz;
                if (!(d2 <= reach * reach) || (br >= 0 && d2 >= bd)) continue;
                br = (int)r; bs = (int)s; bd = d2;
            }
        }
        if (br < 0) return;
        (*rowTo)[(size_t)br] = bs;
        used[(size_t)bs] = 1;
    }
}
/* a row a copy would be founded for, none standing at its centre: the kept outpost's town that is already that outpost (a reset kept it,
   then its owner built on and the centre moved). pos: the standing towns of the row's owner's stand-in that no row shows; the answer is
   the index of the nearest one inside a kept outpost's reach (InKeptReach) and within the row's own (Reach) that stands at no other
   row's centre, -1 none. It is a kept outpost's: taken, never this mod's to take out */
struct StandSpot { float pos[3]; StandSpot() { pos[0] = pos[1] = pos[2] = 0.0f; } };
inline int KeptStandFor(const std::vector<StandSpot>& at, const std::vector<ShowRow>& rows, size_t r, const std::vector<townkeep::TownRow>& kept)
{
    if (r >= rows.size()) return -1;
    const float reach = Reach(rows[r].radius);
    int best = -1;
    float bd = 0.0f;
    for (size_t i = 0; i < at.size(); ++i)
    {
        const float dx = at[i].pos[0] - rows[r].pos[0], dz = at[i].pos[2] - rows[r].pos[2];
        const float d2 = dx * dx + dz * dz;
        if (!(d2 <= reach * reach) || (best >= 0 && d2 >= bd) || InKeptReach(at[i].pos, kept) == 0) continue;
        int others = 0;
        for (size_t q = 0; q < rows.size() && others == 0; ++q)
            if (q != r) others = keptwire::NearXZ(at[i].pos[0], at[i].pos[2], rows[q].pos[0], rows[q].pos[2], kSameBaseRadius);
        if (others != 0) continue;
        best = (int)i; bd = d2;
    }
    return best;
}
/* with no key rows: today's rule alone (the first not yet matched of the same owner within kSameBaseRadius of the row's centre) */
inline void Match(const std::vector<Shown>& shown, const std::vector<ShowRow>& rows, std::vector<int>* rowTo, std::vector<size_t>* gone)
{
    MatchIdent(shown, rows, std::vector<townkeep::TownRow>(), rowTo, gone);
}
/* the key row of a shown base: the one of the same owner at exactly its centre (BdShowApply gives a base its row's centre bit for bit,
   and KeyRowsFor copies it the same way - so two outposts of one owner within kSameBaseRadius each find their own); else the first
   of the same owner within kSameBaseRadius of it (a base taken up at its town's own position) (-1 none). T-1391 B1 (F1804): between
   the two, the one key row of the same owner whose handle words are the base's owner handle (ownerHand) - the owner's town centre can
   move ~400 units onto new buildings, past kSameBaseRadius; taken only when exactly one row of that owner carries those words (a
   reused handle of an outpost a reset carried is never guessed between) */
inline int KeyRowOf(const Shown& s, const std::vector<townkeep::TownRow>& keyRows)
{
    for (size_t k = 0; k < keyRows.size(); ++k)
        if (keyRows[k].owner == s.owner && keyRows[k].pos[0] == s.pos[0] && keyRows[k].pos[1] == s.pos[1] && keyRows[k].pos[2] == s.pos[2]) return (int)k;
    if (townkeep::HandKnown(s.ownerHand))
    {
        int byHand = -1, n = 0;
        for (size_t k = 0; k < keyRows.size(); ++k)
            if (keyRows[k].owner == s.owner && townkeep::HandKnown(keyRows[k].hand) && townkeep::HandSame(keyRows[k].hand, s.ownerHand)) { if (n == 0) byHand = (int)k; ++n; }
        if (n == 1) return byHand;
    }
    for (size_t k = 0; k < keyRows.size(); ++k)
        if (keyRows[k].owner == s.owner && keptwire::NearXZ(s.pos[0], s.pos[2], keyRows[k].pos[0], keyRows[k].pos[2], kSameBaseRadius) != 0) return (int)k;
    return -1;
}
/* THE KEYS A SHOWN ROW EVER SAID (T1342, 2026-10-18): building creation puts a new piece placed in a player outpost's area into that
   outpost at once - on the owner's game its own outpost, here the town shown for it - before the owner's next key walk says its key.
   So a copy in a shown town whose key that row never said is where the engine put it (left there: the owner's game has it in its
   outpost too); one whose key the row said and no longer says was taken out on the owner's game (put back). One entry per key row
   (owner and centre bit for bit, as KeyRowsFor copies it); a row on no whole list goes with its keys; cleared with the world. Past
   kSeenKeysCap keys a row is full: every key then counts as said (the put-back as before). */
const size_t kSeenKeysCap = 4096;
struct SeenRow
{
    int owner;
    float pos[3];
    int full;
    std::set<std::string> keys;
    SeenRow() : owner(-1), full(0) { pos[0] = pos[1] = pos[2] = 0.0f; }
};
inline bool SeenSameRow(const SeenRow& s, const townkeep::TownRow& r)
{
    return s.owner == r.owner && s.pos[0] == r.pos[0] && s.pos[1] == r.pos[1] && s.pos[2] == r.pos[2];
}
/* a whole SHOW KEYS list: held rows on none of its rows dropped, each row's keys added */
inline void SeenNote(std::vector<SeenRow>* seen, const std::vector<townkeep::TownRow>& rows)
{
    std::vector<SeenRow> kept;
    for (size_t i = 0; i < seen->size(); ++i)
    {
        bool on = false;
        for (size_t r = 0; r < rows.size() && !on; ++r) on = SeenSameRow((*seen)[i], rows[r]);
        if (on) { kept.push_back(SeenRow()); kept.back().owner = (*seen)[i].owner; for (int j = 0; j < 3; ++j) kept.back().pos[j] = (*seen)[i].pos[j];
                  kept.back().full = (*seen)[i].full; kept.back().keys.swap((*seen)[i].keys); }
    }
    seen->swap(kept);
    for (size_t r = 0; r < rows.size(); ++r)
    {
        size_t at = seen->size();
        for (size_t i = 0; i < seen->size(); ++i) if (SeenSameRow((*seen)[i], rows[r])) { at = i; break; }
        if (at == seen->size())
        {
            seen->push_back(SeenRow());
            seen->back().owner = rows[r].owner;
            for (int j = 0; j < 3; ++j) seen->back().pos[j] = rows[r].pos[j];
        }
        SeenRow& s = (*seen)[at];
        for (size_t k = 0; k < rows[r].keys.size() && s.full == 0; ++k)
        {
            if (s.keys.count(rows[r].keys[k]) != 0) continue;
            if (s.keys.size() >= kSeenKeysCap) { s.full = 1; s.keys.clear(); break; }
            s.keys.insert(rows[r].keys[k]);
        }
    }
}
/* 1 = key row `row` said `key` (wire form) at some list held this world, or the row is full */
inline int SeenHas(const std::vector<SeenRow>& seen, const townkeep::TownRow& row, const std::string& key)
{
    for (size_t i = 0; i < seen.size(); ++i)
        if (SeenSameRow(seen[i], row)) return (seen[i].full != 0 || seen[i].keys.count(key) != 0) ? 1 : 0;
    return 0;
}
/* 1 = a copy in a shown town that is on none of its keys may leave it: the base's row went (going), or its key row came (keyRowFound),
   is not cut, and said the copy's key earlier (keySaidOnce: the owner took it out of the outpost; never said = the engine put it
   there at creation, as on the owner's game - it stays) */
inline int UnlinkOk(int going, int keyRowFound, int keyRowCut, int keySaidOnce)
{
    return (going != 0 || (keyRowFound != 0 && keyRowCut == 0 && keySaidOnce != 0)) ? 1 : 0;
}
/* 1 = such a copy is left where the engine put it (counted engineLeft): not going, its key row came, is not cut, never said its key */
inline int EngineLeft(int going, int keyRowFound, int keyRowCut, int keySaidOnce)
{
    return (going == 0 && keyRowFound != 0 && keyRowCut == 0 && keySaidOnce == 0) ? 1 : 0;
}
/* A COPY OF A TEAMMATE'S PIECE AND THE TOWN SHOWN FOR ITS OUTPOST (re-checked at every look, never settled):
   onRow - its key is on the key row of a base shown for its owner; townStands - that base's town stands here; inRowTown - the copy's own
   town handle words are that town's; inShownTown - (not on a row) its words are those of a base shown for its owner; unlinkOk - that
   base's key row came, is not cut and said the copy's key once (UnlinkOk), or the base's row went. kLinkUndo puts it back in the town
   PutBackPick chooses */
const int kLinkNone = 0, kLinkAlready = 1, kLinkDo = 2, kLinkNoTown = 3, kLinkUndo = 4;
inline int LinkStep(int onRow, int townStands, int inRowTown, int inShownTown, int unlinkOk)
{
    if (onRow != 0)
    {
        if (townStands == 0) return kLinkNoTown;
        return inRowTown != 0 ? kLinkAlready : kLinkDo;
    }
    if (inShownTown == 0 || unlinkOk == 0) return kLinkNone;
    return kLinkUndo;
}
/* P47 PUT-BACK: the town a copy leaving a shown town is given - the first choice building creation 0x57C1E0 makes, the nearest town
   whose area holds the spot (0x9279C0: a town whose state +0xD8 is not 8, whose vt+0x270 answers 0, with the spot within its radius
   vt+0x2A0; nearest by x/z distance, strict - of two equal the first stays), here with the going town and every shown town excluded,
   and player towns excluded (0x9279C0's own filter when its flag is set: a teammate's copy is not put in this player's outpost).
   -1 = none: the caller gives the wilderness town (TownList+0x180F8), as 0x9279C0 does.
   WHERE IT DIFFERS FROM 0x9279C0 (read 2026-10-18): (a) the engine looks only at the towns listed in the 3x3 cells of its 64x64 town
   grid (TownList+0xC0, cell by 0xA07C50, handles resolved by 0x9F8230) around the spot; the caller here offers every town of the
   all-towns list - a town whose centre lies outside those cells but whose radius covers the spot can be chosen here and not by the
   engine (following the grid needs two more engine routines in the address table, not worth it for a put-back a load redoes);
   (b) the player-town filter is always on here, the engine's only when its flag is set; (c) the engine starts its best at
   0x7F7FFFFF (the largest float), here the first town in range - the same for any finite distance */
struct PutBackTown { int excluded; int dead; int busy; int playerTown; float d2; float radius; };
inline int PutBackPick(const PutBackTown* c, int n)
{
    int best = -1;
    for (int i = 0; i < n; ++i)
    {
        const PutBackTown& t = c[i];
        if (t.excluded != 0 || t.dead != 0 || t.busy != 0 || t.playerTown != 0) continue;
        if (!(t.d2 <= t.radius * t.radius)) continue;   /* the spot outside its area (or a value that is not a number) */
        if (best < 0 || t.d2 < c[best].d2) best = i;
    }
    return best;
}
/* T-1580 (F2548 c): the open-to-public lay - 1 = write `want` (0 or 1) onto the town; 0 = leave it: not said (-1), the town's mark not
   read (live < 0), or already the same. Exact: the owner's word, whichever way. */
inline int PublicLayStep(int want, int live) { return (want >= 0 && want <= 1 && live >= 0 && live != want) ? 1 : 0; }
/* T-1635 (owner 2165): the size lay - an outpost's copy counts at its owner's full size. The engine's radius getter (vt+0x2A0, 0x925FE0)
   gives a copy its size field Town+0x520 times a multiplier of its kind, so the size that makes the getter answer the owner's said radius
   is said x size / getter. kSizeWrite: *next is that size; else nothing is written: kSizeSame - the getter answers the said radius already
   (within kSizeSameBy); kSizeUnsaid - the owner's game said none; kSizeNoGetter - the getter or the size field is 0, below 0 or no
   finite number (a dead town's getter is 0, a faulted read -1). */
const int kSizeSame = 0, kSizeWrite = 1, kSizeUnsaid = 2, kSizeNoGetter = 3;
const float kSizeSameBy = 0.1f;   /* world units: the rounding of size x multiplier */
const float kSizeMax = 1.0e6f;    /* a getter, size or result past it is not a town's */
inline int SizeUsable(float v) { return (v == v && v > 0.0f && v < kSizeMax) ? 1 : 0; }
inline int SizeLayStep(float said, float size, float getter, float* next)
{
    if (!townkeep::RadiusSaid(said)) return kSizeUnsaid;
    if (SizeUsable(getter) == 0 || SizeUsable(size) == 0) return kSizeNoGetter;
    const float off = said > getter ? said - getter : getter - said;
    if (off <= kSizeSameBy) return kSizeSame;
    const float n = said * size / getter;
    if (SizeUsable(n) == 0) return kSizeNoGetter;
    *next = n;
    return kSizeWrite;
}
/* T-1635: the engine's area town pick (0x9279C0) with its player-town filter on (worldOnly - building creation in an area generated for
   the first time) leaves a player faction's towns out, so on the owner's game a building of the world never joins the outpost whose area it
   stands in. A copy's stand-in faction passes that filter.
   T-1304: this player's own building asks the pick too, when the town it is given is not one of this game's (an area file written by
   another game names that game's copy of the outpost), and with the filter off a copy counts as any town: the building would load into
   another player's outpost. 1 = the pick does not stand, made inside a building creation (creating) and answered with a copy
   (copyPicked): for the world's building with the filter on, for this player's own with the filter on or off. 0 = it stands; another
   player's building (its copy here) always keeps the pick's answer */
const int kPickWorld = 0, kPickMine = 1, kPickOther = 2;   /* whose building is made: nobody's or an NPC's, this game's player's, another player's */
inline int AreaPickLeavesCopy(int worldOnly, int creating, int copyPicked, int whose)
{
    if (creating == 0 || copyPicked == 0) return 0;
    return (whose == kPickMine || (whose == kPickWorld && worldOnly != 0)) ? 1 : 0;
}
/* T-1304: whose a building is by the owner id of its saved state. shared: the id every game's own player faction has (an area file's
   owners are translated for this game before it loads); standInSlot: the player slot a stand-in's id names (-1 = none); legacy: the old
   two-player stand-in id; mySlot: this game's slot (-1 = not known) */
inline int PickSavedWhose(int shared, int legacy, int standInSlot, int mySlot)
{
    if (shared != 0) return kPickMine;
    if (standInSlot >= 0) return standInSlot == mySlot ? kPickMine : kPickOther;
    return legacy != 0 ? kPickOther : kPickWorld;
}
/* T-1304: whose a building is while it is made. A saved owner that is a player decides; else the first of the live owners (the call's, the
   host's, the door's building's) that is a player's. A saved owner that is no player's (savedNamed 1, kPickWorld) with a live owner of
   this player's is not taken as this player's own: the engine's answer stands for it (kPickOther) */
inline int PickWhose(int savedNamed, int savedWhose, const int* live, int n)
{
    if (savedNamed != 0 && savedWhose != kPickWorld) return savedWhose;
    for (int i = 0; i < n; ++i)
        if (live[i] != kPickWorld) return savedNamed != 0 ? kPickOther : live[i];
    return kPickWorld;
}
/* T-1635: the step after a pick that answered the wilderness town (0x57C1E0:400-434): a building whose record has an inside goes to the
   nearest town that is no player faction's within 10,000 - a copy included, where its owner's game leaves the outpost out. copyD2 / worldD2:
   the squared distance of the nearest copy / the nearest town that is no copy (-1 = none). kNearEngine = the step answers no copy, it runs
   as it is; kNearWorld = the nearest world town is the answer; kNearWild = none is near enough: the wilderness town stays */
const int kNearEngine = 0, kNearWorld = 1, kNearWild = 2;
const float kNearTownD2 = 1.0e8f;   /* the engine's own limit (1.0.65 0x16878B0), squared */
inline int AreaNearStep(float copyD2, float worldD2)
{
    if (!(copyD2 >= 0.0f && copyD2 < kNearTownD2)) return kNearEngine;
    const int world = (worldD2 >= 0.0f && worldD2 < kNearTownD2) ? 1 : 0;
    if (world != 0 && worldD2 <= copyD2) return kNearEngine;
    return world != 0 ? kNearWorld : kNearWild;
}
/* T-1304: the town of this player's own building where the engine's pick would end in another player's copy. copyPicked 1: the pick itself
   answered (kCopyStranger) a copy of a player who is no teammate - this player's own town when the pick made again without those copies
   answers one (repickOwn) and the filter that leaves player towns out is off (worldOnly 0), else the wilderness town; kCopyMate: a
   teammate's copy - the engine's answer stands (a piece in a teammate's outpost stays there). kCopyNone: it answered the wilderness town
   - for a building made on its own whose record has an inside (loneHouse) the step after it runs, up to 10,000 away: where any player's
   copy, a teammate's too (copyD2), would win that step over the world's towns (worldD2), or the distances did not read (nearRead 0), the
   wilderness town stays - only a building inside a teammate's area is left in that outpost. kOwnEngine = the engine's answer stands. Whichever town the engine picked, it is not the owner's choice: the
   own-piece check moves the building to its record's outpost (piecerec::PieceOwnOutStep, PieceOwnPickedStep) */
const int kCopyNone = 0, kCopyStranger = 1, kCopyMate = 2;
const int kOwnEngine = 0, kOwnHome = 1, kOwnWild = 2;
inline int AreaPickOwnAnswer(int copyPicked, int worldOnly, int repickOwn, int loneHouse, int nearRead, float copyD2, float worldD2)
{
    if (copyPicked == kCopyMate) return kOwnEngine;
    if (copyPicked != kCopyNone) return (worldOnly == 0 && repickOwn != 0) ? kOwnHome : kOwnWild;
    if (loneHouse == 0) return kOwnEngine;
    return (nearRead != 0 && AreaNearStep(copyD2, worldD2) == kNearEngine) ? kOwnEngine : kOwnWild;
}

/* the icon index the engine gives a player outpost of this size level (0x48CEE0: plevel 1 -> 3, 2 -> 1, 3 -> 2, else 9) - the same index
   it gives a town of that type; IconNameOfLevel is that index's name, which the map hook writes */
inline int IconIndexOfLevel(int level) { return level == 1 ? 3 : level == 2 ? 1 : level == 3 ? 2 : 9; }
const unsigned kOutpostMapLayer = 0;   /* the map layer the engine gives every player outpost (0x48B220) */
/* the icon name 0x48CEE0 writes for a player outpost of this size level (its jump table at 0x48D024: index 9 SmallPlace, 3 Village,
   1 Outpost, 2 Town) */
inline const char* IconNameOfLevel(int level) { return level == 1 ? "Village" : level == 2 ? "Outpost" : level == 3 ? "Town" : "SmallPlace"; }
/* T-811 log (decisions 874 a / 875): the engine's five map-marker colours - each a MyGUI colour (4 floats, 16 bytes), side by side
   from the MapMarkerColourSlots row (1.0.65 0x212E528, 1.0.68 0x212F538) in this order, filled by the map screen's set-up from the
   skin's MarkerAlly / MarkerNeutral / MarkerEnemy / MarkerPlayer / MarkerPlayerSelected (both executables read). The engine's colour
   pick (MapMarkerColour, 0x48E890 / 0x48F320) answers a pointer to one of them. */
const int kMarkerColours = 5;
const unsigned long long kMarkerColourBytes = 16;
const int kMarkerNeutral = 1;   /* the slot the marker refresh (0x48F280) draws when the town's name is not shown (Town vt+0x340 false) */
inline const char* MarkerColourName(int slot)
{
    return slot == 0 ? "ally" : slot == 1 ? "neutral" : slot == 2 ? "enemy" : slot == 3 ? "own" : slot == 4 ? "own-selected" : "?";
}
inline const char* MarkerSkinName(int slot)
{
    return slot == 0 ? "MarkerAlly" : slot == 1 ? "MarkerNeutral" : slot == 2 ? "MarkerEnemy" : slot == 3 ? "MarkerPlayer" : slot == 4 ? "MarkerPlayerSelected" : "?";
}
/* which of the five a colour pointer is (-1 = none of them, or no slots address) */
inline int MarkerColourSlotOf(unsigned long long colour, unsigned long long slots)
{
    if (slots == 0 || colour < slots) return -1;
    const unsigned long long d = colour - slots;
    if (d % kMarkerColourBytes != 0 || d / kMarkerColourBytes >= (unsigned long long)kMarkerColours) return -1;
    return (int)(d / kMarkerColourBytes);
}
/* the slot the map draws (0x48F280): the pick when the town's name is shown, else the neutral slot */
inline int MarkerDrawnSlot(int nameShown, int picked) { return nameShown != 0 ? picked : kMarkerNeutral; }
/* ---- T-947 (decision 968 a, owner 1437 a): ANOTHER PLAYER'S BASE IN THE NAME TAG'S COLOUR OF THIS PLAYER'S STANDING WITH THEM ----
   A copy of another player's outpost is drawn on the map in the colour that player's name tag has here (nametag.h): a teammate's
   team blue, a friendly player's green, a neutral player's yellow, an enemy's red. This player's own towns keep the engine's colour
   (no copy is made of them). The map hook (build.cpp detour_mapMarkerColour) answers the address of one of four static colours, side
   by side kMarkerColourBytes apart in this order and filled by ColourRgba, for a town that is one of the shown copies; every other
   map item goes to the engine's own pick unchanged. A town whose name is not known yet is drawn neutral by the marker refresh
   without asking the pick (MarkerDrawnSlot) - an unnamed far-seen base looks like an unnamed town of anyone. */
const int kColourTeam = 0, kColourFriendly = 1, kColourNeutral = 2, kColourEnemy = 3;
const int kColourClasses = 4;
/* the colour of a copy from the standing (nametag::Level - the worse of both directions, the team folded in) and the team table:
   a teammate team blue whatever the standing reads; a level not read (kUnknown) neutral, as the name tag */
inline int ColourOfStanding(int level, int teammate)
{
    if (teammate != 0) return kColourTeam;
    return level == nametag::kFriendly ? kColourFriendly : level == nametag::kHostile ? kColourEnemy : kColourNeutral;
}
/* the colour's 4 floats as the map reads them (red, green, blue, alpha 1): the name tag's colour of that class */
inline void ColourRgba(int cls, float* rgba)
{
    const nametag::Rgb c = cls == kColourTeam ? nametag::TeamColour()
                         : nametag::LevelColour(cls == kColourFriendly ? nametag::kFriendly : cls == kColourEnemy ? nametag::kHostile : nametag::kNeutral);
    rgba[0] = c.r; rgba[1] = c.g; rgba[2] = c.b; rgba[3] = 1.0f;
}
inline const char* ColourName(int cls)
{
    return cls == kColourTeam ? "team" : cls == kColourFriendly ? "friendly" : cls == kColourNeutral ? "neutral" : cls == kColourEnemy ? "enemy" : "?";
}
/* which of the mod's four colours a colour pointer is (-1 = none of them, or no base address) */
inline int ColourOfPointer(unsigned long long colour, unsigned long long base)
{
    if (base == 0 || colour < base) return -1;
    const unsigned long long d = colour - base;
    if (d % kMarkerColourBytes != 0 || d / kMarkerColourBytes >= (unsigned long long)kColourClasses) return -1;
    return (int)(d / kMarkerColourBytes);
}
/* the [TEAMBASE] line's name of the colour the pick answered: one of the mod's four (team / friendly / neutral / enemy), else one of
   the engine's five (ally / neutral / enemy / own / own-selected), else "?" */
inline const char* PickColourName(unsigned long long colour, unsigned long long slots, unsigned long long modBase)
{
    const int m = ColourOfPointer(colour, modBase);
    if (m >= 0) return ColourName(m);
    const int e = MarkerColourSlotOf(colour, slots);
    return e >= 0 ? MarkerColourName(e) : "?";
}
/* the level the hide step is given (HideStep / NoteDiscovered): a teammate by the team table counts as friendly - on the map at once */
inline int HideLevel(int level, int teammate) { return teammate != 0 ? nametag::kFriendly : level; }
/* T-947 fold 1: a FRIENDLY reading counts for the show / remember step only once that player's own side towards this player came
   from the wire in this world (theirsIn: relations.cpp RelationsTheirSideIn) - a reload restores the save's old standing before the
   real one arrives, and a friendly base once shown stays shown (owner 1437 a). Before that a friendly reading counts as unknown (the
   neutral rule: hidden until discovered); neutral and enemy readings count as they are. A teammate by the table is not gated
   (HideLevel after this). */
inline int ReceivedLevel(int level, int theirsIn) { return (level == nametag::kFriendly && theirsIn == 0) ? (int)nametag::kUnknown : level; }
/* T-947 fold 1: the owners whose shown bases are stepped again at a standing event - those whose hide level (now: owner -> level,
   each owner of a shown base of another player) differs from the one their bases were last stepped with (*last), or that are new;
   *last becomes now (an owner with no shown base is dropped). Ascending owner order */
inline void StandingStepOwners(std::map<int, int>* last, const std::map<int, int>& now, std::vector<int>* due)
{
    due->clear();
    for (std::map<int, int>::const_iterator it = now.begin(); it != now.end(); ++it)
    {
        const std::map<int, int>::const_iterator was = last->find(it->first);
        if (was == last->end() || was->second != it->second) due->push_back(it->first);
    }
    *last = now;
}
const unsigned long kShowRetryMs = 30000;   /* a base that could not be taken out is tried again this long after */
/* a shown base no row names is taken out only when the list came whole */
inline bool RemoveAllowed(unsigned flags) { return (flags & kFlagCut) == 0; }
const int kGoneLeave = 0, kGoneDestroy = 1;
/* a shown base to take out (its row went, or a save): destroyed only when this game founded it, no loaded piece names it as its town,
   the loaded pieces could all be read, and the destroy call is in the address table; else it is left standing */
inline int GoneStep(int ours, int linkedPieces, int linkedUnread, int canDestroy)
{
    return (ours != 0 && linkedPieces == 0 && linkedUnread == 0 && canDestroy != 0) ? kGoneDestroy : kGoneLeave;
}
/* P47 STORE GATE (2026-10-18): a town the mod would destroy (GoneStep said kGoneDestroy) is kept while its model-piece store
   (Town+0x250: the table keyed by building, count +0x28, and the sign-highlight pair list, count +0x90) holds anything, or could not
   be read. createPhysical 0x55FF50 points a building at the store of the town its words name (Building+0x1F8) and adds its pieces;
   the model teardown takes them out through that pointer. A copy re-towned by its words alone (as the engine's own founding 0x4D6300
   does) keeps its pieces in the old town's store until its models are torn down, and TownDestroy 0x92A4F0 visits no building - so a
   destroy now would leave live buildings pointing into a freed town. The store empties when the area's models are torn down (the
   area unloads); the take-out then runs at its next retry. 1 = keep (do not destroy now), 0 = the store is empty */
inline int StoreKeep(int read, unsigned long long keys, unsigned long long signs)
{
    return (read == 0 || keys != 0 || signs != 0) ? 1 : 0;
}
/* the towns a store-gate refusal was logged for (by handle words): 1 = the first time for this town (log it, and note it), 0 = logged
   already, or the list is full (cap: no more are noted; the refusal is still counted) */
struct StoreLogged { int h[5]; };
inline int StoreLogOnce(std::vector<StoreLogged>* seen, const int* h, size_t cap)
{
    for (size_t i = 0; i < seen->size(); ++i) if (std::memcmp((*seen)[i].h, h, sizeof((*seen)[i].h)) == 0) return 0;
    if (seen->size() >= cap) return 0;
    StoreLogged s;
    std::memcpy(s.h, h, sizeof(s.h));
    seen->push_back(s);
    return 1;
}
const int kRowNone = 0, kRowKeep = 1, kRowTake = 2, kRowFound = 3;
/* a row: its own town still stands - keep it; else a town of the owner's stand-in at its centre - take it; else found one (when
   TownFoundPlayer is in the address table) */
inline int RowStep(int ownTownStands, int otherStands, int canFound)
{
    if (ownTownStands != 0) return kRowKeep;
    if (otherStands != 0) return kRowTake;
    return canFound != 0 ? kRowFound : kRowNone;
}

/* ---- T-924 COPY LIST (2026-10-23, T1441): THIS GAME'S COPIES OF ITS TEAMMATES' OUTPOSTS, BY HANDLE WORDS ----
   The engine founds a copy with the local player's faction and its default name; the mod writes the stand-in faction and the label
   after. A copy a save held (its model-piece store kept it, StoreKeep) came back after a reload as THIS player's own town (T1441: the
   same handle, the player's faction, 0 keys), was said to the world server as its own, and a teammate's game founded a copy of it.
   So each game lists the copies it founded or took up - its slot, the copy's handle words and centre, the owner's town handle words
   and name when known - in its world folder: kCopyListFilePrefix + the player key + ".txt". A town whose handle is listed, standing
   within kSameBaseRadius of its listed centre (CopyAt: a handle the engine gave another town since is not taken), is that slot's copy
   whatever its faction or name: taken up again with the stand-in faction and the label written (TakeUpSlot), and never said as this
   player's own (SayOwnTown). T-924 FOLD 1: a row is never dropped when its copy is taken out or its town is gone - an older save
   reloaded can still hold that copy; a row whose town is gone is near harmless (a take-up needs the handle AND the centre) - and past
   kCopyListCap the oldest row goes. The list not read (CopyListState) holds this player's SAY. FILE: TAB-separated, LF line ends (a CR before it read as nothing); line 1 "<kCopyListHeader><TAB>1", then per copy
     C <owner slot> <5 x copy handle word> <x> <y> <z> <5 x owner's town handle word (0: not known)> <owner's outpost name>
   ints decimal, floats the 8 lower-case hex digits of their IEEE bits, the name escaped as zonekeep.h's lists. */
const char* const kCopyListFilePrefix = "shown-town-copies-";
const char* const kCopyListHeader = "shown-town-copies";
const int kCopyListFormat = 1;
const size_t kCopyListCap = 1024;   /* rows kept (kMaxShowRows bases at once, with room for the ones a save held) */
struct CopyRow
{
    int owner;          /* the owner's player slot */
    int hand[5];        /* the copy's town handle words in THIS game */
    float pos[3];       /* the copy town's own centre as read here */
    int ownerHand[5];   /* the owner's own town handle words (all 0: not known) */
    std::string name;   /* the owner's outpost name ("" = not known) */
    CopyRow() : owner(-1) { for (int i = 0; i < 5; ++i) { hand[i] = 0; ownerHand[i] = 0; } pos[0] = pos[1] = pos[2] = 0.0f; }
};
inline bool CopyRowOk(const CopyRow& r)
{
    if (r.owner < 0 || r.owner > townkeep::kOwnerMax || !townkeep::HandKnown(r.hand)) return false;
    for (int j = 0; j < 3; ++j) if (!keptwire::FloatOk(r.pos[j])) return false;
    return keptwire::TextOk(r.name, keptwire::kStrMax, true);
}
/* the row of a handle (-1 none, or no handle) */
inline int CopyFind(const std::vector<CopyRow>& l, const int* h)
{
    if (!townkeep::HandKnown(h)) return -1;
    for (size_t i = 0; i < l.size(); ++i) if (townkeep::HandSame(l[i].hand, h)) return (int)i;
    return -1;
}
/* the row listed for a town of handle h standing at lp: its index when the handle is listed and lp is within kSameBaseRadius of the
   listed centre; -1 none */
inline int CopyAt(const std::vector<CopyRow>& l, const int* h, const float* lp)
{
    const int i = CopyFind(l, h);
    if (i < 0) return -1;
    return keptwire::NearXZ(lp[0], lp[2], l[(size_t)i].pos[0], l[(size_t)i].pos[2], kSameBaseRadius) != 0 ? i : -1;
}
/* at a take-up: the row of CopyAt, or the row of its handle wherever the town stands when the town belongs to the stand-in of the
   row's own slot (standInSlot, -1 none) - a listed copy whose centre moved since it was listed; -1 none */
inline int CopyOf(const std::vector<CopyRow>& l, const int* h, const float* lp, int standInSlot)
{
    const int at = CopyAt(l, h, lp);
    if (at >= 0 || standInSlot < 0) return at;
    const int i = CopyFind(l, h);
    return (i >= 0 && l[(size_t)i].owner == standInSlot) ? i : -1;
}
/* a copy noted (founded, taken up, or its identity learnt): 1 = the list changed. A row of the same handle is updated - an owner's
   handle or name once known is kept when the note has none; a row not valid (no handle) is not noted; a new row past kCopyListCap
   makes room by dropping the oldest. T-924 FOLD 2: a row noted again moves to the newest end (the list runs oldest to newest noted);
   at the cap the oldest row whose handle is not in live (zonekeep::TownHandText of the bases standing now) goes - a live copy's row
   never does; with every row live none goes (*allLive = 1). A move alone answers 0 (the file is written at the next change) */
inline int CopyNote(std::vector<CopyRow>* l, const CopyRow& r, const std::set<std::string>* live = 0, int* allLive = 0)
{
    if (allLive != 0) *allLive = 0;
    if (!CopyRowOk(r)) return 0;
    const int i = CopyFind(*l, r.hand);
    if (i < 0)
    {
        while (l->size() >= kCopyListCap)
        {
            size_t drop = l->size();
            for (size_t k = 0; k < l->size() && drop == l->size(); ++k)
                if (live == 0 || live->count(zonekeep::TownHandText((*l)[k].hand)) == 0) drop = k;
            if (drop == l->size()) { if (allLive != 0) *allLive = 1; break; }
            l->erase(l->begin() + (long)drop);
        }
        l->push_back(r);
        return 1;
    }
    const CopyRow o = (*l)[(size_t)i];
    CopyRow m = r;
    if (!townkeep::HandKnown(m.ownerHand)) for (int j = 0; j < 5; ++j) m.ownerHand[j] = o.ownerHand[j];
    if (m.name.empty()) m.name = o.name;
    const bool same = m.owner == o.owner && m.pos[0] == o.pos[0] && m.pos[1] == o.pos[1] && m.pos[2] == o.pos[2] && townkeep::HandSame(m.ownerHand, o.ownerHand) && m.name == o.name;
    l->erase(l->begin() + i);
    l->push_back(same ? o : m);
    return same ? 0 : 1;
}
/* one report when the list has stayed unread this long (logged = 1 once made) */
const unsigned long kCopyHoldReportMs = 60000;
inline int CopyHoldReport(unsigned long heldMs, int logged) { return (logged == 0 && heldMs >= kCopyHoldReportMs) ? 1 : 0; }
/* THE LIST'S STATE after a look at its file: in - read, or no file (an empty list); held - no file named (no world folder or player
   key yet), the file is there but would not open (locked), or a read error. While held this player's own outposts are not said
   (SayAllowed: a copy among them would be said as its own) and the shown bases are not applied; tried again every kCopyListRetryMs */
const int kCopyListHold = 0, kCopyListIn = 1;
const unsigned long kCopyListRetryMs = 2000;
inline int CopyListState(int pathKnown, int opened, int absent, int readOk)
{
    if (pathKnown == 0) return kCopyListHold;
    if (opened == 0) return absent != 0 ? kCopyListIn : kCopyListHold;
    return readOk != 0 ? kCopyListIn : kCopyListHold;
}
inline int SayAllowed(int listState) { return listState == kCopyListIn ? 1 : 0; }
/* T-924 FOLD 3 (T1442: the list's folder did not exist on a client, read as 'no file' and every write failed unseen): WHY the list is
   in or held - no file named (no data folder or player key yet), the world's data folder not made yet (held: it is made at the record
   index read), no file in the folder (an empty list), the file unreadable (locked, a read error: held), read */
const int kCopyWhyRead = 0, kCopyWhyNoFile = 1, kCopyWhyNoPath = 2, kCopyWhyNoFolder = 3, kCopyWhyUnreadable = 4;
inline int CopyListWhy(int pathKnown, int folderThere, int opened, int fileAbsent, int readOk)
{
    if (pathKnown == 0) return kCopyWhyNoPath;
    if (folderThere == 0) return kCopyWhyNoFolder;
    if (opened == 0) return fileAbsent != 0 ? kCopyWhyNoFile : kCopyWhyUnreadable;
    return readOk != 0 ? kCopyWhyRead : kCopyWhyUnreadable;
}
inline int CopyListStateOf(int why) { return (why == kCopyWhyRead || why == kCopyWhyNoFile) ? kCopyListIn : kCopyListHold; }
inline const char* CopyWhyName(int why)
{
    return why == kCopyWhyRead ? "read" : why == kCopyWhyNoFile ? "no file yet" : why == kCopyWhyNoPath ? "no file named (no data folder or player key yet)"
         : why == kCopyWhyNoFolder ? "the world's data folder is not made yet" : why == kCopyWhyUnreadable ? "the file is there but cannot be read" : "none";
}
/* the list may be written over its file: it was taken from it (readIn) and the file was read whole (or absent), or its bad lines were
   kept aside first (badKept) - never over content that could not be read */
inline int CopyWriteOk(int readIn, int whole, int badKept) { return (readIn != 0 && (whole != 0 || badKept != 0)) ? 1 : 0; }
/* where a file with bad lines is kept aside: <file>.bad, then .bad2 .. .bad<kCopyBadNames> (one already there is never written over) */
const int kCopyBadNames = 9;
inline std::string BadCopyName(const std::string& path, int n) { return n <= 1 ? path + ".bad" : path + ".bad" + zonekeep::ZkNum(n); }
/* a town standing here untracked, at a reload's take-up: the slot it is taken up as a copy of, -1 none. A listed town (listedOwner
   >= 0, CopyAt) is its listed slot's copy whatever its faction or name; else, once this world's kept list is in (markOk), one carrying
   the mod's mark (LeftoverMark) of a slot not this player's */
inline int TakeUpSlot(int listedOwner, int mySlot, int markOk, int standInSlot, int labelForm, int nearKept, int keptReach = 1)
{
    if (listedOwner >= 0 && listedOwner != mySlot) return listedOwner;
    if (markOk != 0 && standInSlot != mySlot && LeftoverMark(standInSlot, labelForm, nearKept, keptReach) != 0) return standInSlot;
    return -1;
}
/* SAY: 1 = a town of this player's faction that is not a listed copy (said as this player's own) */
inline int SayOwnTown(int ownFaction, int listedCopy) { return (ownFaction != 0 && listedCopy == 0) ? 1 : 0; }
/* THE FIRST APPLY (the SHOW KEYS that carries the rows' identity follows each SHOW, as its own message): a row that would have a copy
   founded for it while no whole SHOW KEYS came since its SHOW, and none held names it, waits - at most kShowKeysWaitMs (then founded
   as today) - so a moved outpost is matched to its copy, not founded twice. 1 = wait */
const unsigned long kShowKeysWaitMs = 10000;   /* Guess: the world server sends SHOW KEYS right after SHOW */
inline int FoundWait(int keysSinceShow, int rowHasKeyRow, unsigned long waitedMs)
{
    return (keysSinceShow == 0 && rowHasKeyRow == 0 && waitedMs < kShowKeysWaitMs) ? 1 : 0;
}
/* a row a copy would be founded for, while a town of its owner's stand-in that no row shows stands within its reach and this world's
   kept list is not in (so the town is not taken up yet): 1 = wait for it, at most as long as for the SHOW KEYS */
inline int LoadedWait(int loadedNear, int markOk, unsigned long waitedMs) { return (loadedNear != 0 && markOk == 0 && waitedMs < kShowKeysWaitMs) ? 1 : 0; }
/* ONE APPLY'S PLAN (T-924 fold): rowTo - each row's shown base (MatchIdent, then MatchReach); rowWait - 1 = a row that waits for its SHOW KEYS before a
   copy is founded for it (FoundWait); gone - the unmatched bases to take out; held - the unmatched bases of an owner with a row
   waiting (kept as they are: the identity match runs first once the keys come, at the latest when the wait ends) */
struct ApplyPlan
{
    std::vector<int> rowTo;
    std::vector<int> rowWait;
    std::vector<size_t> gone;
    std::vector<size_t> held;
};
inline void PlanApply(const std::vector<Shown>& shown, const std::vector<ShowRow>& rows, const std::vector<townkeep::TownRow>& keyRows,
                      int keysSinceShow, unsigned long waitedMs, ApplyPlan* p)
{
    std::vector<size_t> unmatched;
    MatchIdent(shown, rows, keyRows, &p->rowTo, &unmatched);
    p->rowWait.assign(rows.size(), 0);
    std::set<int> waitOwners;
    for (size_t r = 0; r < rows.size(); ++r)
        if (FoundWait(keysSinceShow, KeyRowOfRow(rows[r], keyRows) >= 0 ? 1 : 0, waitedMs) != 0) { p->rowWait[r] = 1; waitOwners.insert(rows[r].owner); }
    MatchReach(shown, rows, p->rowWait, &p->rowTo);
    std::set<int> matched(p->rowTo.begin(), p->rowTo.end());
    p->gone.clear();
    p->held.clear();
    for (size_t i = 0; i < unmatched.size(); ++i)
    {
        if (matched.count((int)unmatched[i]) != 0) continue;   /* MatchReach gave it a row */
        if (waitOwners.count(shown[unmatched[i]].owner) != 0) p->held.push_back(unmatched[i]);
        else p->gone.push_back(unmatched[i]);
    }
}
/* ---- T-1047 step 5 (owner 1102 a): ANOTHER PLAYER'S OUTPOST IS HIDDEN UNTIL THIS PLAYER DISCOVERS IT ----
   The engine's own discovery state: Town vt+0x328 reads, vt+0x330 writes the discovered byte TownBase+0x180 (the founding helper
   0x4D06B0 calls vt+0x330(1) and vt+0x348(1); the map's town list 0x490C70 lists only a town whose vt+0x328 answers true; the
   discovery tick 0x92E7E0 calls vt+0x330(1) for a town not yet discovered when a player character is within its type's radius, and
   vt+0x348(1) + vt+0x330(1) nearer still - with "Discovered {1}"). The step for one shown base at an apply or a look:
   kind: its row's kind; madeNow: its town was founded or taken up by this apply; discovered: the town's vt+0x328 (1 yes, 0 no, -1 not
   read); remembered: this player discovered the outpost id earlier (in this save: the discovered set). T-947 (decision 968 a): level -
   this player's live standing with the owner (nametag::Level through HideLevel: a teammate by the team table counts as friendly;
   kUnknown = not given, the rule as before): a FRIENDLY player's outpost is on the map at once, as a teammate's. */
const int kHideNone = 0, kHideHide = 1, kHideShow = 2, kHideNoted = 3;
inline int HideStep(int kind, int madeNow, int discovered, int remembered, int level = nametag::kUnknown)
{
    if (kind == kShowMate) return discovered == 0 ? kHideShow : kHideNone;   /* a teammate's outpost is on the map at once */
    if (kind != kShowOther || discovered < 0) return kHideNone;
    if (level == nametag::kFriendly) return discovered == 0 ? kHideShow : kHideNone;   /* T-947: a friendly player's too */
    if (madeNow != 0) return remembered != 0 ? (discovered == 0 ? kHideShow : kHideNone) : (discovered != 0 ? kHideHide : kHideNone);
    return (discovered == 1 && remembered == 0) ? kHideNoted : kHideNone;   /* discovered by the engine's rule since: remembered */
}
/* T-947 (run T1925: B drew teammate A's base neutral grey - the game had discovered it before the team formed): the engine's
   discovery tick marks a town discovered (vt+0x330) from farther away than it marks its name known (vt+0x348, read back by vt+0x340),
   and the map draws a town whose name is not known in the neutral colour without asking the colour pick (0x48F280) - so the mod's
   colour of the standing never shows. 1 = the show step sets the name mark too: another player's copy (a teammate's or not, every
   standing) discovered here (discovered 1) whose name mark is not set (named 0; -1 not read = left as it is), unless this step
   hides it (kHideHide) or puts it on the map (kHideShow - that write sets both marks) */
inline int NameStep(int kind, int discovered, int named, int step)
{
    if (kind != kShowMate && kind != kShowOther) return 0;
    if (discovered != 1 || named != 0 || step == kHideHide || step == kHideShow) return 0;
    return 1;
}
const size_t kDiscoveredCap = 4096;   /* outpost ids remembered as discovered */
/* T-1047 step 5 fold 1: 1 = the outpost id is noted as discovered by this player now - another player's copy the engine marked
   discovered (its own rule), or a teammate's outpost (on the map at once: seen - so an ex-teammate's stays shown, manager call
   2026-10-25); not when already remembered, nor the player's own (kind kShowOwn: no copy), nor with no id or a mark not read.
   T-947 (owner 1437 a): a FRIENDLY player's outpost (level, as HideStep) is seen too - it stays shown if the standing later falls */
inline int NoteDiscovered(int kind, unsigned id, int discovered, int remembered, int level = nametag::kUnknown)
{
    if (id == 0 || remembered != 0) return 0;
    if (kind == kShowMate) return 1;
    if (kind == kShowOther && level == nametag::kFriendly) return 1;   /* T-947 */
    return (kind == kShowOther && discovered == 1) ? 1 : 0;
}
/* T-1047 step 5 fold 1: the read made BEFORE a copy is taken out (a save, its row gone, a re-found): the discovered mark of its town
   (discovered: vt+0x328, -1 not read) noted into *disc by NoteDiscovered, so a discovery the 5 s look has not seen yet is never lost
   with the town. 1 = noted */
inline int NoteBeforeTakeOut(const Shown& s, int discovered, std::set<unsigned>* disc)
{
    if (disc == 0 || disc->size() >= kDiscoveredCap) return 0;
    if (NoteDiscovered(s.kind, s.id, discovered, disc->count(s.id) != 0 ? 1 : 0) == 0) return 0;
    disc->insert(s.id);
    return 1;
}
/* ---- T-1047 step 5 fold 1: THE DISCOVERED OUTPOSTS BESIDE A SAVE ----
   kDiscoveredFile in the save's folder (store.cpp: made at the save's request, brought up to date at the take-out before the save
   runs - build.cpp BdShowSaveGuard - and written once the save has landed, beside multiplayer.mark; read at that save's load before
   the engine reads a file, and only when written after the save's quick.save - DiscoveredFileCurrent - so an older save's file is
   never taken for it). Text, LF line ends: line 1 "<kDiscoveredHeader><TAB>1", then one "D<TAB><outpost id>" per id. */
const char* const kDiscoveredFile = "multiplayer.outposts";
const char* const kDiscoveredHeader = "discovered-outposts";
const int kDiscoveredFormat = 1;
inline std::string EncodeDiscovered(const std::set<unsigned>& d)
{
    std::string o = std::string(kDiscoveredHeader) + "\t" + zonekeep::ZkNum(kDiscoveredFormat) + "\n";
    size_t n = 0;
    for (std::set<unsigned>::const_iterator it = d.begin(); it != d.end() && n < kDiscoveredCap; ++it)
        if (*it != 0 && *it <= townkeep::kOutpostIdMax) { o += "D\t" + zonekeep::ZkNum((long long)*it) + "\n"; ++n; }
    return o;
}
/* false = not such a file (nothing kept: *out empty); a bad D line refuses the whole file */
inline bool DecodeDiscovered(const std::string& text, std::set<unsigned>* out)
{
    out->clear();
    std::set<unsigned> d;
    std::vector<std::string> f;
    size_t at = 0;
    int lineNo = 0;
    while (at < text.size())
    {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at);
        at = e + 1;
        ++lineNo;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        zonekeep::SplitTabs(line, &f);
        if (lineNo == 1)
        {
            int v = 0;
            if (f.size() != 2 || f[0] != kDiscoveredHeader || !zonekeep::DecInt(f[1], &v) || v != kDiscoveredFormat) return false;
            continue;
        }
        if (line.empty()) continue;
        int id = 0;
        if (f.size() != 2u || f[0] != "D" || !zonekeep::DecInt(f[1], &id) || id <= 0 || d.size() >= kDiscoveredCap) return false;
        d.insert((unsigned)id);
    }
    if (lineNo == 0) return false;
    out->swap(d);
    return true;
}
/* 1 = the file beside a save is that save's: written (fileFt, FILETIME) at or after its quick.save (saveFt); 0 = none, or an older
   save's left behind (a save whose file was not written) */
inline int DiscoveredFileCurrent(unsigned long long fileFt, unsigned long long saveFt)
{
    return (fileFt != 0ULL && saveFt != 0ULL && fileFt >= saveFt) ? 1 : 0;
}
/* ---- T-1047 step 5 fold 1: WHICH OUTPOST A TOWN OR AN ID NAMES ON THIS GAME ----
   Every outpost town this game holds, by id: its own (SHOW kShowOwn rows: the words this game said) and each copy (a shown base).
   team: 1 = the viewer's own or a current teammate's outpost. */
struct IdTown { unsigned id; int owner; int hand[5]; int team; int going; IdTown() : id(0), owner(-1), team(0), going(0) { for (int i = 0; i < 5; ++i) hand[i] = 0; } };
/* the id of the town whose words are w; teamOnly: only an own or teammate's outpost (a player's OWN piece is only ever linked to its
   own team's outposts - never a non-teammate's copy, manager call 2026-10-25); 0 = none */
inline unsigned IdOfHand(const std::vector<IdTown>& t, const int* w, int teamOnly)
{
    if (w == 0 || !townkeep::HandKnown(w)) return 0;
    for (size_t i = 0; i < t.size(); ++i)
        if (t[i].id != 0 && townkeep::HandSame(t[i].hand, w)) return (teamOnly != 0 && t[i].team == 0) ? 0u : t[i].id;
    return 0;
}
/* T-23 review fold 2: the id of the town whose words are w only when that outpost is owner's (the player a piece placed in it was
   handed to: the hand-over seed carries the outpost the piece was placed in, read from the town the piece got here); 0 = none */
inline unsigned IdOfHandOwnedBy(const std::vector<IdTown>& t, const int* w, int owner)
{
    if (w == 0 || owner < 0 || !townkeep::HandKnown(w)) return 0;
    for (size_t i = 0; i < t.size(); ++i)
        if (t[i].id != 0 && t[i].going == 0 && townkeep::HandSame(t[i].hand, w)) return t[i].owner == owner ? t[i].id : 0u;
    return 0;
}
/* 1 = the town at w is a non-teammate's copy (an IdTown that is not team) */
inline int HandIsOtherCopy(const std::vector<IdTown>& t, const int* w)
{
    if (w == 0 || !townkeep::HandKnown(w)) return 0;
    for (size_t i = 0; i < t.size(); ++i) if (townkeep::HandSame(t[i].hand, w)) return t[i].team == 0 ? 1 : 0;
    return 0;
}
/* a piece record's link may name an outpost of its own owner or of the owner's teammate (T-923: a piece placed in a teammate's
   outpost); sameTeam: the two slots are in one team now */
inline int LinkOwnerOk(int outpostOwner, int recordOwner, int sameTeam)
{
    if (outpostOwner < 0 || recordOwner < 0) return 0;
    return (outpostOwner == recordOwner || sameTeam != 0) ? 1 : 0;
}
const int kIdTownNone = -1, kIdTownOwnerBad = -2;
/* the town for a record's link: the index of the first town of that id not going whose owner LinkOwnerOk allows for the record's
   owner (sameTeam[i]: towns[i].owner and the record's owner in one team now); kIdTownOwnerBad = one of that id stands but its owner
   is neither the record's owner nor a teammate of it (refused, counted); kIdTownNone = none here */
inline int TownOfIdFor(const std::vector<IdTown>& t, unsigned id, int recordOwner, const std::vector<int>& sameTeam)
{
    if (id == 0) return kIdTownNone;
    int bad = 0;
    for (size_t i = 0; i < t.size(); ++i)
    {
        if (t[i].id != id || t[i].going != 0) continue;
        if (LinkOwnerOk(t[i].owner, recordOwner, i < sameTeam.size() ? sameTeam[i] : 0) != 0) return (int)i;
        bad = 1;
    }
    return bad != 0 ? kIdTownOwnerBad : kIdTownNone;
}
inline std::string EncodeCopyList(const std::vector<CopyRow>& l)
{
    std::string o = std::string(kCopyListHeader) + "\t" + zonekeep::ZkNum(kCopyListFormat) + "\n";
    for (size_t i = 0; i < l.size(); ++i)
    {
        const CopyRow& r = l[i];
        o += "C\t" + zonekeep::ZkNum(r.owner);
        for (int j = 0; j < 5; ++j) o += "\t" + zonekeep::ZkNum(r.hand[j]);
        for (int j = 0; j < 3; ++j) o += "\t" + zonekeep::FloatHex(r.pos[j]);
        for (int j = 0; j < 5; ++j) o += "\t" + zonekeep::ZkNum(r.ownerHand[j]);
        o += "\t" + zonekeep::Esc(r.name) + "\n";
    }
    return o;
}
/* the rows back, line by line: every good row kept (a handle twice: the later row wins; past kCopyListCap the oldest goes). The answer:
   the lines that could not be read (0 = read whole; an empty file reads as an empty list). A first line that is not this list's
   header of this format counts every line bad and keeps no row (*why names the first bad line) */
inline size_t DecodeCopyList(const std::string& text, std::vector<CopyRow>* out, std::string* why)
{
    out->clear();
    std::vector<CopyRow> rows;
    std::vector<std::string> f;
    size_t at = 0, bad = 0;
    int lineNo = 0;
    bool headerBad = false;
    while (at < text.size())
    {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at);
        at = e + 1;
        ++lineNo;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        const std::string where = "line " + zonekeep::ZkNum(lineNo) + ": ";
        zonekeep::SplitTabs(line, &f);
        if (lineNo == 1)
        {
            int v = 0;
            if (f.size() != 2 || f[0] != kCopyListHeader || !zonekeep::DecInt(f[1], &v) || v != kCopyListFormat) headerBad = true;
            if (headerBad) { ++bad; *why = where + "not a " + kCopyListHeader + " list of format " + zonekeep::ZkNum(kCopyListFormat); }
            continue;
        }
        if (line.empty()) continue;
        if (headerBad) { ++bad; continue; }
        CopyRow r;
        bool ok = f.size() == 16u && f[0] == "C" && zonekeep::DecInt(f[1], &r.owner);
        for (int j = 0; ok && j < 5; ++j) ok = zonekeep::DecInt(f[(size_t)(2 + j)], &r.hand[j]);
        for (int j = 0; ok && j < 3; ++j) ok = zonekeep::HexFloat(f[(size_t)(7 + j)], &r.pos[j]);
        for (int j = 0; ok && j < 5; ++j) ok = zonekeep::DecInt(f[(size_t)(10 + j)], &r.ownerHand[j]);
        ok = ok && zonekeep::Unesc(f[15], &r.name) && CopyRowOk(r);
        if (!ok) { if (bad == 0) *why = where + "a copy line this build cannot read"; ++bad; continue; }
        const int i = CopyFind(rows, r.hand);
        if (i >= 0) rows[(size_t)i] = r;
        else CopyNote(&rows, r);
    }
    out->swap(rows);
    return bad;
}

/* ---- T-1047 step 5 fold 2 ----
   THE OWN-PIECE CHECK'S EVENTS (the owner's game: TlOwnOutOfOther moves an own piece out of a non-teammate's copy, TlOwnMark marks a
   write for a changed engine link). It runs on events only, never as a periodic sweep: one piece at its placement, an area's own
   pieces once that area's records are applied here (a load, a return to it, a reconnect), and every applied area's once the team
   list changes (a teammate added or removed, or the list held again after a connection drop). While this game does not hold the
   team list (a drop, or a reconnect before the list arrives) a teammate's outpost cannot be told from a stranger's: nothing runs, the
   skip is counted, and what was owed runs once the list is held. */
struct OwnCheck
{
    std::vector<unsigned char> owed;   /* by area: its own pieces are to be checked */
    long teamNo;                       /* the team list's change number last seen (-1 = none yet) */
    std::string teamSig;               /* "-" = not held; else "k:" and the teammates' slots */
    long long waits, pieceWaits, runs, teamEvents;
    int waitCounted;                   /* this wait is counted already */
    int anyOwed;                       /* an area may be owed (the per-frame look reads no further while 0) */
    explicit OwnCheck(int areas) : owed((size_t)(areas > 0 ? areas : 0), 0), teamNo(-1), teamSig("-"), waits(0), pieceWaits(0), runs(0), teamEvents(0), waitCounted(0), anyOwed(0) {}
};
inline std::string OwnCheckTeamSig(int held, const std::vector<int>& mates)
{
    if (held == 0) return "-";
    std::set<int> m(mates.begin(), mates.end());
    std::string s("k:");
    char b[16];
    for (std::set<int>::const_iterator i = m.begin(); i != m.end(); ++i) { _snprintf(b, sizeof(b) - 1, "%d,", *i); b[sizeof(b) - 1] = 0; s += b; }
    return s;
}
/* an area's records were applied here: its own pieces owed a check */
inline void OwnCheckAreaApplied(OwnCheck* g, int area)
{
    if (area >= 0 && (size_t)area < g->owed.size()) { g->owed[(size_t)area] = 1; g->anyOwed = 1; }
}
/* the team list's change number now (teamNo) with its signature (OwnCheckTeamSig): a changed team owes every applied area
   (applied[area] != 0) a check. 1 = owed now */
inline int OwnCheckTeamSeen(OwnCheck* g, long teamNo, const std::string& sig, const unsigned char* applied, int n)
{
    if (teamNo == g->teamNo) return 0;
    g->teamNo = teamNo;
    if (sig == g->teamSig) return 0;
    g->teamSig = sig;
    ++g->teamEvents;
    for (int c = 0; c < n && (size_t)c < g->owed.size(); ++c) if (applied[c] != 0) { g->owed[(size_t)c] = 1; g->anyOwed = 1; }
    return 1;
}
/* one piece at its placement: 1 = check it now (the team list is held); 0 = skipped (counted), its area owed for when it is */
inline int OwnCheckPieceNow(OwnCheck* g, int teamHeld, int area)
{
    if (teamHeld != 0) return 1;
    ++g->pieceWaits;
    OwnCheckAreaApplied(g, area);
    return 0;
}
/* 1 = the owed areas are to be checked now (then OwnCheckAreaDone for each one finished); 0 = none owed, or the team list is not held
   (that wait counted once) */
inline int OwnCheckAreasDue(OwnCheck* g, int teamHeld)
{
    if (g->anyOwed == 0) return 0;
    int any = 0;
    for (size_t c = 0; c < g->owed.size() && any == 0; ++c) any = g->owed[c] != 0 ? 1 : 0;
    if (any == 0) { g->anyOwed = 0; return 0; }
    if (teamHeld == 0) { if (g->waitCounted == 0) { g->waitCounted = 1; ++g->waits; } return 0; }
    g->waitCounted = 0;
    ++g->runs;
    return 1;
}
inline void OwnCheckAreaDone(OwnCheck* g, int area)
{
    if (area >= 0 && (size_t)area < g->owed.size()) g->owed[(size_t)area] = 0;
}
/* a world teardown: nothing owed (the next world's areas are owed as their records are applied); the team seen stays */
inline void OwnCheckForgetWorld(OwnCheck* g)
{
    for (size_t c = 0; c < g->owed.size(); ++c) g->owed[c] = 0;
    g->waitCounted = 0; g->anyOwed = 0;
}
/* ONE RELINK OF A PIECE (TlApplyPiece, TlOwnOutOfOther): the link copy is tried only when due - a copy that failed on this piece is
   not tried again until an event changes what it was tried with (the record's generation, the town it stands in, the town it goes
   to) - and the power cycle the copy made is always reported (CycleAfter), after a failed copy too, so a piece left off is written
   back or counted. */
struct LinkFail { unsigned gen; int from[5]; int to[5]; };
struct RelinkOps
{
    virtual int Copy(int* cycle) = 0;          /* the link copy: 1 = written; *cycle = what the power cycle did */
    virtual void CycleAfter(int cycle) = 0;    /* the cycle reported */
    virtual ~RelinkOps() {}
};
const int kRelinkSkipped = -1, kRelinkFailed = 0, kRelinkDone = 1;
inline int LinkRetryDue(const std::map<std::string, LinkFail>& fails, const std::string& key, unsigned gen, const int* from, const int* to)
{
    std::map<std::string, LinkFail>::const_iterator f = fails.find(key);
    if (f == fails.end()) return 1;
    return (f->second.gen != gen || !townkeep::HandSame(f->second.from, from) || !townkeep::HandSame(f->second.to, to)) ? 1 : 0;
}
inline int RelinkPiece(RelinkOps* ops, std::map<std::string, LinkFail>* fails, size_t cap, const std::string& key, unsigned gen,
                       const int* from, const int* to, long long* skipped)
{
    if (LinkRetryDue(*fails, key, gen, from, to) == 0) { if (skipped != 0) ++*skipped; return kRelinkSkipped; }
    int cycle = 0;
    const int set = ops->Copy(&cycle);
    ops->CycleAfter(cycle);
    std::map<std::string, LinkFail>::iterator f = fails->find(key);
    if (set == 1) { if (f != fails->end()) fails->erase(f); return kRelinkDone; }
    if (f != fails->end() || fails->size() < cap)
    {
        LinkFail l;
        l.gen = gen;
        for (int i = 0; i < 5; ++i) { l.from[i] = from[i]; l.to[i] = to[i]; }
        (*fails)[key] = l;
    }
    return kRelinkFailed;
}
/* THE DISCOVERED SET OF A LOADING SAVE (BuildDiscoveredLoaded): armed at the load's prepare, bound at the load call's end to the world
   that load made (the world generation moves inside the engine's load, in its resetGame); a load that ends with no new world (it
   failed) is disarmed. Taken only by the world it was bound to, never by a later one. */
struct DiscArm { int armed; long gen; DiscArm() : armed(0), gen(-1) {} };   /* gen -1: its load call still running */
inline void DiscArmAtPrepare(DiscArm* a) { a->armed = 1; a->gen = -1; }
/* 1 = disarmed (the load made no world) */
inline int DiscArmAtLoadEnd(DiscArm* a, long genAtPrepare, long genNow)
{
    if (a->armed == 0 || a->gen != -1) return 0;
    if (genNow == genAtPrepare) { a->armed = 0; return 1; }
    a->gen = genNow;
    return 0;
}
/* at an apply in world worldGen: 1 = this world takes the set (then disarmed); a set bound to another world is disarmed */
inline int DiscArmTake(DiscArm* a, long worldGen)
{
    if (a->armed == 0 || a->gen == -1) return 0;
    const int take = (a->gen == worldGen) ? 1 : 0;
    a->armed = 0; a->gen = -1;
    return take;
}
/* THE SET EACH WAITING SAVE IS WRITTEN WITH: every save take-out's set kept by its number (at most cap), and each save landing claims
   the first take-out after its request (guardN0) not claimed by an earlier save - two waiting saves never share one set. 1 = found */
inline void DiscGuardNote(std::map<long long, std::set<unsigned> >* hist, long long n, const std::set<unsigned>& set, size_t cap)
{
    (*hist)[n] = set;
    while (hist->size() > cap) hist->erase(hist->begin());
}
inline int DiscGuardClaim(std::map<long long, std::set<unsigned> >* hist, long long guardN0, std::set<unsigned>* out)
{
    std::map<long long, std::set<unsigned> >::iterator h = hist->upper_bound(guardN0);
    if (h == hist->end()) return 0;
    out->swap(h->second);
    hist->erase(h);
    return 1;
}

/* ---- T-1047 step 5 fold 3 ----
   A TOWN EVENT: a town founded, taken up or moved at area (sx, sy) of the 64 x 64 grid owes the own pieces of that area and the 8
   around it a check - a standing building's nearest town can now be that town (the engine's own-outpost founding 0x4D6300 hands
   this player's wilderness buildings to their nearest town once 0x933F40 has founded it, decomp_4d6300:158-180). Gated as every
   event: TlOwnCheckTick runs it only while the team list is held. Returns the areas owed (0 = off the grid). */
const int kOwnTownGrid = 64;
inline int OwnCheckTownAt(OwnCheck* g, int sx, int sy)
{
    if (sx < 0 || sy < 0 || sx >= kOwnTownGrid || sy >= kOwnTownGrid) return 0;
    int n = 0;
    for (int dx = -1; dx <= 1; ++dx)
        for (int dy = -1; dy <= 1; ++dy)
        {
            const int x = sx + dx, y = sy + dy;
            if (x < 0 || y < 0 || x >= kOwnTownGrid || y >= kOwnTownGrid) continue;
            OwnCheckAreaApplied(g, x * kOwnTownGrid + y);
            ++n;
        }
    return n;
}
/* ---- T-1455 (F1733 / F1734, design (b)): A PIECE'S TOWN CHANGED ON ITS OWNER'S GAME ----
   A move to another town wrote no piece record by itself (a write carries the town of its moment, PcrTownFill, and comes only on a
   power-value change, a build event or the own-piece check), so the record kept naming the old town and the other games' copies
   obeyed it (run T2710: a Light Post left in 'Nowhere' off its grid). The change is now an event for the own-piece check: the areas
   around the piece owe a check (OwnCheckTownAt), which reads the live town, compares it with the record and marks the write through
   its own gates (this game the piece's writer now, the team list held, own pieces only). Nothing is carried on the wire.
   TownCarryDue - the mod's own move (BdBuildingSetTownPod): setResult = the town words' copy (1 written); changed = the piece's five
   stored town words differ before and after (TownCarryWordsChanged - not the engine's town lookup, which answers the nearest town
   for a dead stored link); recOwn = the piece's record names this game's slot (the own-piece check's own test). 1 = its area owes a
   check. A copy owes none: its record is its owner's to write, and a copy moved here (a save's take-out and put-back) would only
   re-check this game's untouched pieces around it. */
inline int TownCarryDue(int setResult, int changed, int recOwn)
{
    return (setResult == 1 && changed != 0 && recOwn != 0) ? 1 : 0;
}
/* a piece's five town handle words (Building +0x1D8) before and after a re-town - the mod's copy or the engine's 0x926190 (called
   only from the merge of two of this player's towns 0x930970): 1 = changed (a piece already in that town owes nothing) */
inline int TownCarryWordsChanged(const int* before, const int* after)
{
    for (int i = 0; i < 5; ++i) if (before[i] != after[i]) return 1;
    return 0;
}
/* the hook's queue (any thread in; the main thread drains it at the town-link tick): AREA CELLS of the 64 x 64 grid, each at most once,
   so a merge that re-towns hundreds of pieces in one engine call owes each of their areas once and nothing is dropped (the check then
   looks at this game's own records only, TlOwnCheckTick). kCarryQueued = newly queued, kCarryAlready = queued already, kCarryOffGrid */
const int kCarryCells = kOwnTownGrid * kOwnTownGrid;
const int kCarryOffGrid = 0, kCarryQueued = 1, kCarryAlready = 2;
inline int CarryCellMark(unsigned char* cells, int* any, int sx, int sy)
{
    if (sx < 0 || sy < 0 || sx >= kOwnTownGrid || sy >= kOwnTownGrid) return kCarryOffGrid;
    unsigned char& c = cells[sx * kOwnTownGrid + sy];
    if (c != 0) return kCarryAlready;
    c = 1;
    *any = 1;
    return kCarryQueued;
}
/* a world change (or the drain's take): nothing queued */
inline void CarryCellsClear(unsigned char* cells, int* any)
{
    std::memset(cells, 0, (size_t)kCarryCells);
    *any = 0;
}
/* T-1332: a SHOW's own rows (this player's outposts by id and words) are an event for the own-piece check when they differ from the
   rows held (another link - linkChanged - or a row more or fewer, or a row's id, words, centre or stands-in-for mark changed): the own pieces around each
   row then owe a check, so a piece whose record names an outpost the earlier check could not find here is moved once its row comes.
   1 = an event */
inline int OwnRowsChanged(const std::vector<ShowRow>& held, const std::vector<ShowRow>& now, int linkChanged)
{
    if (linkChanged != 0 || held.size() != now.size()) return 1;
    for (size_t i = 0; i < now.size(); ++i)
    {
        if (held[i].id != now[i].id || held[i].into != now[i].into || held[i].pos[0] != now[i].pos[0] || held[i].pos[2] != now[i].pos[2]) return 1;
        for (int j = 0; j < 5; ++j) if (held[i].hand[j] != now[i].hand[j]) return 1;
    }
    return 0;
}
/* ---- T-1580 piece 6 (design B; owner 2026-12-05: "the world server's records the truth, the save the backup"): AFTER A LOAD THE
   WORLD SERVER NAMES THIS GAME'S OWN OUTPOSTS ----
   An older save brings back an outpost under the name it held then, and the 5 s outpost report (TOWNS SAY, townkeep.h
   ReplaceSlotTowns) would write that name over the world server's newer one. So once per world (a load), before that world's first
   report, each own row of this link (kShowOwn) finds its town - by the row's handle words, else by its id (the kept outpost's town) -
   and a town whose name differs from the row's takes the row's name, through the engine's own name setter (the one the outpost
   panel's name box calls when a name is typed: Town vt+0x10, 1.0.68 0x722D60 -> 0xD3F80; it only sets the name). A town on no row
   keeps its name; a row with no name names nothing. The report waits until that has run for the world, or until no own rows of
   this link have come within the wait (the report then goes as before). Within the wait (a town list read just after a load may
   not hold every town yet) each look names the towns found since; a town is named at most once per world, so a name the player
   types after it was named stays and reaches the world server through the report, unchanged. No protocol change. */
const int kLoadNameWait = 0, kLoadNameRun = 1, kLoadNameGiveUp = 2, kLoadNameDone = 3;
/* the step at a report's look (sinceWorldMs: since the world's first look): run = own rows of this link are held and the wait has
   not run out (the towns not named yet this world are named; the report then goes); done = no run now and this world already ran
   or gave up; give up = no own rows came within waitMs (the report goes, nothing named); else wait (the report is held) */
inline int LoadNameStep(int ranThisWorld, int ownRowsOfLink, unsigned long sinceWorldMs, unsigned long waitMs)
{
    if (ownRowsOfLink != 0 && sinceWorldMs < waitMs) return kLoadNameRun;
    if (ranThisWorld != 0) return kLoadNameDone;
    return sinceWorldMs >= waitMs ? kLoadNameGiveUp : kLoadNameWait;
}
/* 1 = the town takes the row's name: its row was found, the row names it, and the name the report would say for the town (NameFit)
   is not the row's already; 0 = it keeps its name */
inline int LoadNameTake(int rowFound, const std::string& rowName, const std::string& townName)
{
    if (rowFound == 0 || rowName.empty()) return 0;
    return townkeep::NameFit(townName) != rowName ? 1 : 0;
}
/* a copy's apply made or moved its town (founded, taken up, moved or founded again: step a kRow* step, moved 1 = the copy moved):
   a town event. A copy kept where it stood is none - no check at every apply */
inline int CopyTownChanged(int step, int moved) { return (step != kRowKeep || moved != 0) ? 1 : 0; }
/* a placement in another player's town (BdLeaveStrangerTown): 1 = check it now (the team list is held); 0 = not now - every area
   whose records are applied here (applied[area] != 0, the piece's own among them) owed a check for when the list is held */
inline int OwnCheckPlacement(OwnCheck* g, int teamHeld, const unsigned char* applied, int n)
{
    if (OwnCheckPieceNow(g, teamHeld, -1) != 0) return 1;
    for (int c = 0; c < n && (size_t)c < g->owed.size(); ++c) if (applied[c] != 0) OwnCheckAreaApplied(g, c);
    return 0;
}
/* the team-held gate of the own-piece check's engine steps (TlOwnOutOfOther's move, TlOwnMark's mark, the record write's read of
   the engine link): 1 = go on - a top-level piece (topLevel 1) while the team list is held */
inline int OwnStepDue(int teamHeld, int topLevel) { return (teamHeld != 0 && topLevel == 1) ? 1 : 0; }
/* the town-link tick (TlTick): ready = engine writes open, the main thread, no save held or pending; mySlot = this player's slot;
   sinceLook = ms since the last look. The own-piece check runs at every ready tick (an event is checked at once, not at the next
   look); the look of the other games' links once lookMs has passed */
const int kTickOwnCheck = 1, kTickLook = 2;
inline int TownLinkTickPlan(int ready, int mySlot, unsigned sinceLook, unsigned lookMs)
{
    if (ready == 0) return 0;
    return (mySlot >= 0 ? kTickOwnCheck : 0) | (sinceLook >= lookMs ? kTickLook : 0);
}
/* T-1442 step 4 (F1442 design A): a copy of another player's outpost this apply founded, took, founded again, or tracks with this
   id for the first time (step a kRow* step; refound 1 = founded again far away; prevId = the id the base carried before this apply,
   0 = not tracked; going 1 = the base is being put back) - 1 = the id is OWED: the pieces standing here whose records name it are
   linked into it at the next ready frame (TlOwedTick), not at the 5 s look. A copy kept as it was owes nothing (its pieces are in it) */
inline int OwedOnApply(int step, int refound, unsigned prevId, unsigned rowId, int going)
{
    if (rowId == 0 || going != 0) return 0;
    return (step != kRowKeep || refound != 0 || prevId != rowId) ? 1 : 0;
}
/* the owed pass's step for one record: kOwedUntouched = it names no owed id (left to the look); kOwedApply = linked now (TlApplyPiece:
   a piece already in it is a no-op, kTlSame); kOwedLater = the frame's relinks reached the cap - the pass stops, the id stays owed and
   the next frame goes on from this record */
const int kOwedUntouched = 0, kOwedApply = 1, kOwedLater = 2;
inline int OwedPieceStep(int idOwed, int relinks, int cap)
{
    if (idOwed == 0) return kOwedUntouched;
    return relinks >= cap ? kOwedLater : kOwedApply;
}
/* one owed id's pass, across the frames it takes: where the next frame goes on (a record id, "" = the first), and its tally */
struct OwedPass
{
    std::string from;
    long linked, already, left, away, frames;
    OwedPass() : linked(0), already(0), left(0), away(0), frames(0) {}
};
/* one record's outcome: relinked 1 = moved into the town; same 1 = found in it already (kTlSame); notLinkable 1 = a piece the look
   would not link either (not standing here, inside a building, this game's own piece); else left to the 5 s look (refused, no town
   here yet, a failed relink) */
const int kOwedLinked = 0, kOwedAlready = 1, kOwedLeft = 2, kOwedAway = 3;
inline int OwedOutcome(int relinked, int same, int notLinkable)
{
    if (relinked != 0) return kOwedLinked;
    if (same != 0) return kOwedAlready;
    return notLinkable != 0 ? kOwedAway : kOwedLeft;
}
inline void OwedTally(OwedPass* p, int outcome)
{
    if (outcome == kOwedLinked) ++p->linked;
    else if (outcome == kOwedAlready) ++p->already;
    else if (outcome == kOwedAway) ++p->away;
    else ++p->left;
}
/* T-1442 step 4 fold 4: one ready frame of the owed pass (TlOwedTick). recs: the records by record id (a sorted map); ops->LinkOf(rec)
   = the outpost id the record names; ops->Apply(recId, rec) = its outcome (kOwed*; kOwedLinked spends the frame's budget). The ids
   are walked in order, one budget of cap relinks for the frame over all of them; the cap is checked at a record naming the id, before
   it is applied: there the id's pass stops, notes where it goes on (p.from) and the frame ends - that id and the ones after it stay
   owed. An id whose walk reached the end leaves the owed map (into *done, for its line) */
template <class Recs, class Ops>
inline void OwedFrame(std::map<unsigned, OwedPass>* owed, const Recs& recs, int cap, Ops* ops, std::vector<std::pair<unsigned, OwedPass> >* done)
{
    int relinks = 0;
    for (std::map<unsigned, OwedPass>::iterator o = owed->begin(); o != owed->end(); )
    {
        OwedPass& p = o->second;
        ++p.frames;
        for (typename Recs::const_iterator it = recs.lower_bound(p.from); it != recs.end(); ++it)
        {
            if (ops->LinkOf(it->second) != o->first) continue;   /* another outpost's record: untouched */
            if (OwedPieceStep(1, relinks, cap) == kOwedLater) { p.from = it->first; return; }   /* the rest at the next frame */
            const int out = ops->Apply(it->first, it->second);
            if (out == kOwedLinked) ++relinks;
            OwedTally(&p, out);
        }
        if (done != 0) done->push_back(*o);
        owed->erase(o++);
    }
}
/* T-1442 step 4 fold 2 (the kept road): a kept outpost row's pass at its town's founding or taking (BdTownsOwedTick). Progress = a
   piece SETTLED (linked, already in its town, or inside a building - never looked at again this world), so a capped drain that
   settled any piece goes on at the next drain for a row that settled one or that the cap stopped before it was reached (attempted
   0); a row that was reached and settled nothing (only refused pieces), a whole drain, or a capped drain that settled nothing ends
   the pass and the 5 s look is the backstop. Each staying drain settles a piece, so the pass ends (re-check fold) */
inline int KeptOwedStays(int capped, int anySettled, int rowSettled, int rowAttempted)
{
    if (capped == 0 || anySettled == 0) return 0;
    return (rowSettled != 0 || rowAttempted == 0) ? 1 : 0;
}
/* an allowed load (store.cpp LoadGamePrepared): the world generation read BEFORE the prepare (which arms the save's discovered set),
   then the engine's load, then its end with that generation (a load that made no world is disarmed) */
struct DiscLoadOps
{
    virtual long Gen() = 0;
    virtual void Prepare() = 0;
    virtual int Load() = 0;
    virtual void Ended(long genAtPrepare) = 0;
    virtual ~DiscLoadOps() {}
};
inline int DiscLoadRun(DiscLoadOps* o)
{
    const long g = o->Gen();
    o->Prepare();
    const int r = o->Load();
    o->Ended(g);
    return r;
}
/* the discovered set of each save: asked at its request (the take-outs noted so far, the set now as text), noted at each save
   take-out under the next number, and at the landing the set its own take-out noted (DiscGuardClaim) - else its request's text */
struct DiscGuard { std::map<long long, std::set<unsigned> > hist; long long n; DiscGuard() : n(0) {} };
inline std::string DiscGuardAsk(const DiscGuard& g, const std::set<unsigned>& now, long long* n0)
{
    if (n0 != 0) *n0 = g.n;
    return EncodeDiscovered(now);
}
inline void DiscGuardTakeOut(DiscGuard* g, const std::set<unsigned>& set, size_t cap)
{
    ++g->n;
    DiscGuardNote(&g->hist, g->n, set, cap);
}
inline int DiscGuardText(DiscGuard* g, long long n0, std::string* text)
{
    std::set<unsigned> s;
    if (DiscGuardClaim(&g->hist, n0, &s) == 0) return 0;
    *text = EncodeDiscovered(s);
    return 1;
}

}   /* namespace baseshow */


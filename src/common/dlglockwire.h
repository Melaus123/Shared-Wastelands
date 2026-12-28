#pragma once
// T-1429 s14 (owner decision 1846 a, 2026-11-21; F1833, F1853): A USED CONVERSATION LINE STAYS USED FOR EVERY PLAYER.
// The pure half: the world server's table of per-NPC dialogue lock rows (dlglocks.txt, world-server protocol 180, DLG_LOCK 107),
// its wire form, its merge rule and its file line. ONE header compiled into the plugin (dlglock.cpp, store.cpp), the world server
// (store_main.cpp) and the offline suite, so the three cannot hold different ideas of one row. Shaped like worldrelwire.h.
//
// WHAT IS KEPT. The engine keeps, per character, a sorted table (the character's Dialogue object Character+0x280, the
// std::map<DialogLineData*, bool> at +0x30) that the offer check 0x6A52E0 reads: a conversation with a row 1 is refused, a row 0
// overrides the line's own 'locked' setting (T2755 Confirmed "[8914-Dialogue.mod=0;8912-Dialogue.mod=1]"). Dialogue::_doActions
// writes it (the line's lock / unlock / unlock-but-keep-me lists and effect 0x24 'lock this dialog'). The table survives the game's
// own save (F1853 Confirmed) and was lost when control of the NPC moved to another game (T2755 Confirmed). NOT kept here: the
// world-wide said-time (+0x270 on the line object - the game's own save keeps it, F2447; T-1516 design B keeps it in the world
// server's said table instead: dlgsaidwire.h) and the once-only byte (+0x1E0 - no reader found).
//
// A ROW: {npc, conv, val}. npc = the character's KEY (ChooseKey). A NAMED (one-of-a-kind) character's is "U=<stringID>": its
// game-data template's stringID (Character+0x40 -> +0x58), the same in every language (templatekey.h) and on every game, worked
// out by each game from the body it holds - so an unload, a re-adoption from a game's own area file, a hand-over and a relaunch
// keep it, and nothing travels (the engine keeps one entry per named character by its template and the mod keeps one living body
// of it in a world: uniqslot.h). Any other character's is its LASTING KEY "S=<serial>;T=<type>" (ownrec.h HandId's form): the
// handle serial + type of the body the character's world gave it, which travels with the character from game to game in CONTEXT
// (KeyBook below) - a character loaded from a save or an area record carries the handle from the file on every game (identity.h),
// a uid is minted fresh per load. A character with no key gets no row (plain game behaviour, counted). conv = the locked
// conversation's GameData stringID (the line object's +0x1D8 -> stringID, the id the T2755 probe printed). val 0 / 1 as the engine's table holds it.
//
// AUTHORITY (Design B, owner 1846): the WORLD SERVER's table is the record, newest change wins. A game pushes a row (CHANGE) only
// for an NPC its own game runs (net::IsUidMine) and only when the engine's table changed; the world server takes it, answers the
// sender with ECHO (the table's row after the merge) and sends the row to every other linked game. Every row is pushed to a game
// at its WELCOME (ROWS). A game offers its own save's rows (SEED) after its areas load: the first offer of a row wins, so the first
// game into the world sets the starting table (worldrelwire.h's first-writer rule; its operator-hold S2-62 is NOT copied - a lock
// row is one NPC's history, not the world's starting standings). The game writes each row into the character's table (owned or
// copy) through the engine's own row insert (0x6A3AA0 / 1.0.68 0x6A32B0, the call effect 0x24 makes) - when the row arrives,
// when this game takes control of the NPC, and after an area load.
//
// WIRE (DLG_LOCK 107, both ways): {u8 kind, u32 count 1..256, count x [u32 nLen 1..97, npc, u32 cLen 1..128, conv, u8 val 0..1
//   (kind 5 only: u8 from 0..2)]}.
//   kind 1 SEED (up: rows of this game's save; broadcast as 1), 2 CHANGE (up: this game's engine changed the row; broadcast as 2),
//   3 ROWS (down: the WELCOME push), 4 ECHO (down, the sender only: its own CHANGE rows answered with the table's row),
//   5 CHANGE_IF (up: a change kept while the link was down, with the value the row held before it - 0, 1 or 2 no row; the world
//   server takes it only while its row still holds that value or it holds no row (MergeIf), broadcast as 2 and answered ECHO),
//   6 REFUSED (down, the sender only: a CHANGE_IF row the world server did not take, with the table's row - the sender writes it).
// FILE LINE: v1<TAB>npc<TAB>conv<TAB>val
#include <string>
#include <vector>
#include <map>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include "templatekey.h"   /* kMaxSid, SidUsable: a named character's template key */

namespace dlglk {

const unsigned int kMsgDlgLock = 107;     // the world-server message number (store_main.cpp MSG_DLG_LOCK, store.cpp kStoreMsgDlgLock)
const unsigned int kProtocol = 232;       // 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries DLG_LOCK with CHANGE_IF / REFUSED (and whose CONTEXT carries the lasting key)
const unsigned kMaxRows = 256;            // per message
const unsigned kMaxNpc = 2 + templatekey::kMaxSid;   // 97: "U=" and a stringID of up to 95 bytes (an "S=<serial>;T=<type>" key is at most 27)
const unsigned kMaxConv = 128;
const unsigned kMaxTable = 200000;        // the whole table
enum { kSeed = 1, kChange = 2, kRows = 3, kEcho = 4, kChangeIf = 5, kRefused = 6 };
inline bool KindOk(int k) { return k >= kSeed && k <= kRefused; }
const int kFromNone = 2;                  // a CHANGE_IF's 'from' when the sender's table held no row

typedef std::map<std::string, int> Table;   // key: npc + "|" + conv -> 0 / 1
/* from: the row's value before the change (0 / 1 / kFromNone) - on the wire in CHANGE_IF only. uid: the NPC's network id on the
   sending game - never on the wire; a kept row carries it so it is dropped at send time when that game no longer runs the NPC */
struct WireRow { std::string npc, conv; int val, from; unsigned int uid; WireRow() : val(0), from(kFromNone), uid(0) {} };

/* the NPC key: "S=<serial>;T=<type>" with the serial and type as the engine's handle holds them (signed, as ownrec.h HandId) */
inline std::string NpcKey(int serial, int type)
{
    char b[48]; _snprintf(b, 47, "S=%d;T=%d", serial, type); b[47] = 0; return std::string(b);
}
/* T-1575 F2495: the NPC key with the handle's index, "S=<serial>;T=<type>;I=<index>" (ownrec.h HandIdFull's form) - twins of one serial
   and type differ by index. The key check (NpcKeyParse) reads it; keys already filed stay as they are */
inline std::string NpcKeyFull(int serial, int type, int index)
{
    char b[64]; _snprintf(b, 63, "S=%d;T=%d;I=%d", serial, type, index); b[63] = 0; return std::string(b);
}
/* 1 = an integer with an optional '-' and 1..11 digits, *out its value */
inline int ParseInt(const std::string& s, long long* out)
{
    if (s.empty() || s.size() > 12) return 0;
    size_t i = (s[0] == '-') ? 1 : 0;
    if (i >= s.size()) return 0;
    long long v = 0;
    for (; i < s.size(); ++i) { if (s[i] < '0' || s[i] > '9') return 0; v = v * 10 + (s[i] - '0'); }
    *out = (s[0] == '-') ? -v : v;
    return 1;
}
/* 1 = a well-formed NPC key - "S=<serial>;T=<type>" or (T-1575 F2495) "S=<serial>;T=<type>;I=<index>"; the serial 0 (no handle) is
   refused: such a character has no row. *index (optional) the index, -1 none */
inline int NpcKeyParse(const std::string& k, int* serial, int* type, long long* index = 0)
{
    if (index != 0) *index = -1;
    if (k.size() < 7 || k.size() > kMaxNpc || k.compare(0, 2, "S=") != 0) return 0;
    const size_t t = k.find(";T=");
    if (t == std::string::npos) return 0;
    const size_t ip = k.find(";I=", t + 3);
    long long s = 0, ty = 0, ix = -1;
    if (ParseInt(k.substr(2, t - 2), &s) == 0 || ParseInt(k.substr(t + 3, ip == std::string::npos ? std::string::npos : ip - t - 3), &ty) == 0) return 0;
    if (ip != std::string::npos && (ParseInt(k.substr(ip + 3), &ix) == 0 || ix < -2147483648LL || ix > 2147483647LL)) return 0;
    if (s < -2147483648LL || s > 2147483647LL || ty < -2147483648LL || ty > 2147483647LL || s == 0) return 0;
    if ((ip == std::string::npos ? NpcKey((int)s, (int)ty) : NpcKeyFull((int)s, (int)ty, (int)ix)) != k) return 0;   /* one spelling per character */
    if (index != 0) *index = ix;
    if (serial != 0) *serial = (int)s;
    if (type != 0) *type = (int)ty;
    return 1;
}
/* a named character's key: "U=" and a usable stringID (templatekey.h SidUsable) holding no '|' (the table key's separator) */
inline bool TemplateKeyOk(const std::string& k)
{
    if (k.size() < 3 || k.size() > kMaxNpc || k.compare(0, 2, "U=") != 0) return false;
    const std::string sid = k.substr(2);
    return templatekey::SidUsable(sid) && sid.find('|') == std::string::npos;
}
/* named: 1 the character's template is flagged unique (a named character), else not. The template key, "" = none (not named, or
   its stringID cannot be a key) */
inline std::string TemplateKeyFor(int named, const std::string& sid)
{
    if (named != 1) return std::string();
    const std::string k = "U=" + sid;
    return TemplateKeyOk(k) ? k : std::string();
}
/* THE KEY CHOICE: a named character's template key when it has one, else its lasting key ("" = no key: no row) */
/* T-1575 F2495: DOES A STORED KEY NAME THE CHARACTER WHOSE KEY IS `have`? 2 the same key; 1 one is an old key "S=<serial>;T=<type>" (no
   index - filed before keys carried the index) and the other the full key "S=<serial>;T=<type>;I=<index>" of that serial + type: rule 1 -
   the caller takes the unique such match, or the first in member order (an exact match always first); 0 not (two full keys of two indexes
   are twins, never one person). A named key ("U=") matches only itself. */
inline int KeyMatch(const std::string& want, const std::string& have)
{
    if (want.empty() || have.empty()) return 0;
    if (want == have) return 2;
    int ws = 0, wt = 0, hs = 0, ht = 0; long long wi = -1, hi = -1;
    if (NpcKeyParse(want, &ws, &wt, &wi) != 1 || NpcKeyParse(have, &hs, &ht, &hi) != 1) return 0;
    const bool wOld = want.find(";I=") == std::string::npos, hOld = have.find(";I=") == std::string::npos;   /* review L2: the form decides, not the index's sign */
    if (ws != hs || wt != ht || wOld == hOld) return 0;
    return 1;
}
/* review M2: does the WANTED key name the character whose key is `have`? 2 the same key; 1 the wanted key is an old key "S=;T=" and `have`
   the full key of its serial + type (rule 1); 0 not - a full wanted key names only itself (another twin's old key is never his) */
inline int KeyNames(const std::string& want, const std::string& have)
{
    const int m = KeyMatch(want, have);
    return (m == 1 && want.find(";I=") != std::string::npos) ? 0 : m;
}
/* the candidate the wanted key names among `keys` (walk or member order): an exact key first; else a rule-1 match (KeyNames 1) - the first
   such when `ordered` (member order: rule 1's first twin), else only when it is the one such (twins: none). -1 none */
inline int KeyPick(const std::vector<std::string>& keys, const std::string& want, bool ordered)
{
    int first = -1, n = 0;
    for (size_t i = 0; i < keys.size(); ++i)
    {
        const int m = KeyNames(want, keys[i]);
        if (m == 2) return (int)i;
        if (m == 1) { if (first < 0) first = (int)i; ++n; }
    }
    return (ordered || n == 1) ? first : -1;
}
inline std::string ChooseKey(const std::string& templateKey, const std::string& lastingKey) { return templateKey.empty() ? lastingKey : templateKey; }
/* 1 = a well-formed NPC key of either form */
inline int NpcKeyOk(const std::string& k) { return (TemplateKeyOk(k) || NpcKeyParse(k, 0, 0) != 0) ? 1 : 0; }
inline bool ConvOk(const std::string& c)
{
    if (c.empty() || c.size() > kMaxConv) return false;
    for (size_t i = 0; i < c.size(); ++i) { const unsigned char ch = (unsigned char)c[i]; if (ch < 0x20 || ch == '|' || ch == 0x7F) return false; }
    return true;
}
inline bool RowOk(const std::string& npc, const std::string& conv, int val)
{
    return NpcKeyOk(npc) != 0 && ConvOk(conv) && (val == 0 || val == 1);
}
inline std::string Key(const std::string& npc, const std::string& conv) { return npc + "|" + conv; }
inline bool SplitKey(const std::string& k, std::string* npc, std::string* conv)
{
    const size_t p = k.find('|');
    if (p == std::string::npos) return false;
    *npc = k.substr(0, p); *conv = k.substr(p + 1);
    return NpcKeyOk(*npc) != 0 && ConvOk(*conv);
}

// The merge. 1 = the table changed, 0 = nothing to do (a SEED for a row already held, an identical row), -1 = refused (a bad row,
// a bad kind, or a NEW row while the table is full). SEED: first writer wins. CHANGE / ROWS / ECHO: the row replaces what is held.
inline int Merge(Table* t, const std::string& npc, const std::string& conv, int val, int kind)
{
    if (t == 0 || !RowOk(npc, conv, val) || !KindOk(kind)) return -1;
    const std::string k = Key(npc, conv);
    Table::iterator it = t->find(k);
    if (it == t->end())
    {
        if (t->size() >= kMaxTable) return -1;
        (*t)[k] = val;
        return 1;
    }
    if (kind == kSeed) return 0;
    if (it->second == val) return 0;
    it->second = val;
    return 1;
}
// CHANGE_IF (the world server): the row is taken only while the table holds no row of it (no game wrote it since) or still holds
// `from` - the value the sender's row held before its change. -2 = refused: another game changed the row after the sender's change
// was made (the sender is answered REFUSED with the table's row). Otherwise as Merge with CHANGE.
inline int MergeIf(Table* t, const std::string& npc, const std::string& conv, int val, int from)
{
    if (t == 0 || !RowOk(npc, conv, val) || from < 0 || from > kFromNone) return -1;
    Table::const_iterator it = t->find(Key(npc, conv));
    if (it != t->end() && it->second != from) return -2;
    return Merge(t, npc, conv, val, kChange);
}

inline void PutU32(std::vector<char>* b, unsigned v) { char c[4]; std::memcpy(c, &v, 4); b->insert(b->end(), c, c + 4); }
inline bool Encode(std::vector<char>* out, int kind, const std::vector<WireRow>& rows)
{
    if (out == 0 || rows.empty() || rows.size() > kMaxRows || !KindOk(kind)) return false;
    std::vector<char> b;
    b.push_back((char)(unsigned char)kind);
    PutU32(&b, (unsigned)rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const WireRow& w = rows[i];
        if (!RowOk(w.npc, w.conv, w.val)) return false;
        PutU32(&b, (unsigned)w.npc.size()); b.insert(b.end(), w.npc.begin(), w.npc.end());
        PutU32(&b, (unsigned)w.conv.size()); b.insert(b.end(), w.conv.begin(), w.conv.end());
        b.push_back((char)(unsigned char)w.val);
        if (kind == kChangeIf) { if (w.from < 0 || w.from > kFromNone) return false; b.push_back((char)(unsigned char)w.from); }
    }
    out->swap(b);
    return true;
}
// 1 = decoded (every row valid, nothing trailing), 0 = malformed (nothing is taken from it)
inline int Decode(const char* p, size_t n, int* kind, std::vector<WireRow>* out)
{
    if (out == 0 || kind == 0) return 0;
    out->clear();
    if (p == 0 || n < 5) return 0;
    const int k = (int)(unsigned char)p[0];
    if (!KindOk(k)) return 0;
    unsigned count = 0; std::memcpy(&count, p + 1, 4);
    size_t at = 5;
    if (count == 0 || count > kMaxRows) return 0;
    std::vector<WireRow> v;
    for (unsigned i = 0; i < count; ++i)
    {
        WireRow w;
        for (int s = 0; s < 2; ++s)
        {
            unsigned len = 0;
            if (n - at < 4) return 0;
            std::memcpy(&len, p + at, 4); at += 4;
            if (len == 0 || len > (s == 0 ? kMaxNpc : kMaxConv) || n - at < (size_t)len) return 0;
            (s == 0 ? w.npc : w.conv).assign(p + at, len); at += len;
        }
        if (n - at < 1) return 0;
        w.val = (int)(unsigned char)p[at]; at += 1;
        if (k == kChangeIf) { if (n - at < 1) return 0; w.from = (int)(unsigned char)p[at]; at += 1; if (w.from > kFromNone) return 0; }
        if (!RowOk(w.npc, w.conv, w.val)) return 0;
        v.push_back(w);
    }
    if (at != n) return 0;
    *kind = k;
    out->swap(v);
    return 1;
}
/* rows into messages of at most kMaxRows each (every chunk encodes, or none is returned) */
inline bool EncodeChunks(std::vector<std::vector<char> >* out, int kind, const std::vector<WireRow>& rows)
{
    out->clear();
    std::vector<WireRow> chunk;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        chunk.push_back(rows[i]);
        if (chunk.size() >= kMaxRows || i + 1 == rows.size())
        {
            std::vector<char> m;
            if (!Encode(&m, kind, chunk)) { out->clear(); return false; }
            out->push_back(m);
            chunk.clear();
        }
    }
    return true;
}
inline std::string Line(const std::string& npc, const std::string& conv, int val)
{
    return "v1\t" + npc + "\t" + conv + "\t" + (val ? "1" : "0") + "\n";
}
// 1 = a row was read into the table, 0 = the line is not a usable v1 row
inline int ParseLine(const std::string& line0, Table* t)
{
    std::string line(line0);
    while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == '\n')) line.erase(line.size() - 1);
    if (line.compare(0, 3, "v1\t") != 0) return 0;
    std::vector<std::string> f;
    size_t s = 3;
    for (;;) { const size_t e = line.find('\t', s); if (e == std::string::npos) { f.push_back(line.substr(s)); break; } f.push_back(line.substr(s, e - s)); s = e + 1; }
    if (f.size() != 3 || f[2].size() != 1 || (f[2][0] != '0' && f[2][0] != '1')) return 0;
    return Merge(t, f[0], f[1], f[2][0] - '0', kChange) >= 0 ? 1 : 0;
}

// THE CHANGE TEST (the game side, MAIN THREAD): the engine's table of one character before and after a line's actions ran, as
// {line object -> 0/1}. Every key whose value is new or different is a changed row (the engine never erases a row - none of its
// writers does; a key gone from 'after' is counted by the caller, not sent).
template <class K>
inline void Changed(const std::map<K, int>& before, const std::map<K, int>& after, std::vector<std::pair<K, int> >* out, int* gone)
{
    out->clear();
    if (gone != 0) *gone = 0;
    for (typename std::map<K, int>::const_iterator a = after.begin(); a != after.end(); ++a)
    {
        typename std::map<K, int>::const_iterator b = before.find(a->first);
        if (b == before.end() || b->second != a->second) out->push_back(*a);
    }
    if (gone != 0)
        for (typename std::map<K, int>::const_iterator b = before.begin(); b != before.end(); ++b) if (after.find(b->first) == after.end()) ++*gone;
}

// THE WRITE TEST (the game side): may the world server's row be written into this game's engine now? Not while this game has a
// CHANGE of that row the world server has not answered (its ECHO): the row could be older than this game's own change.
// Echo book: key -> unanswered sends.
struct SendBook
{
    std::map<std::string, int> n;
    void Sent(const std::string& k) { ++n[k]; }
    /* true = that was the last unanswered send of k (or k had none: an echo of a send made before a reset) */
    bool Echo(const std::string& k)
    {
        std::map<std::string, int>::iterator it = n.find(k);
        if (it == n.end()) return true;
        if (--it->second > 0) return false;
        n.erase(it);
        return true;
    }
    bool Waiting(const std::string& k) const { return n.find(k) != n.end(); }
    void Clear() { n.clear(); }
};
// F1907 SHOULD-FIX 3: the CHANGE rows this game made while the world-server link was down - kept (the newest value per row) and
// sent when the link is up, instead of being counted and forgotten while the shadow already held them (the world's older row then
// overwrote the change at the next write). While a row is kept, the world's row is never written over it (dlglock.cpp ApplyNpc /
// DlgLockNoteRows). world = the world the rows were made in (store.cpp StoreWorldStamp): rows of another world are dropped, never
// sent into this one.
const unsigned kMaxPending = 4096;
struct PendingBook
{
    std::map<std::string, WireRow> rows;   // Key(npc, conv) -> the row
    std::string world;
    /* 1 kept (a row already kept takes the newer value and keeps the value from before the first kept change - the world's
       row the CHANGE_IF compares with), 0 not kept (the book holds kMaxPending other rows) */
    int Add(const WireRow& r)
    {
        const std::string k = Key(r.npc, r.conv);
        std::map<std::string, WireRow>::iterator it = rows.find(k);
        if (it != rows.end()) { const int from = it->second.from; it->second = r; it->second.from = from; return 1; }
        if (rows.size() >= kMaxPending) return 0;
        rows[k] = r;
        return 1;
    }
    bool Has(const std::string& k) const { return rows.find(k) != rows.end(); }
    void All(std::vector<WireRow>* out) const
    {
        out->clear();
        for (std::map<std::string, WireRow>::const_iterator it = rows.begin(); it != rows.end(); ++it) out->push_back(it->second);
    }
    /* sameWorld 0: every row dropped (their count returned); 1: kept */
    size_t KeepIf(int sameWorld) { if (sameWorld != 0) return 0; const size_t n = rows.size(); rows.clear(); world.clear(); return n; }
    void Clear() { rows.clear(); world.clear(); }
};
// THE HOLD BOOK (dlglock.cpp KeepForTemplate): CHANGE rows of an NPC this game runs, held while its template does not read - whether
// it is a named character is not known, and a named character's rows never go under its lasting key. Per uid and conversation; a
// row held already takes the newer value and keeps the value from before the first held change (the world's row the CHANGE_IF
// compares with); at most kMaxPending rows; the rows of one world. Released under the NPC's key once its template reads.
struct HoldBook
{
    std::map<unsigned int, std::map<std::string, WireRow> > rows;   // uid -> conversation -> the row (npc not set)
    std::string world;
    size_t Count() const
    {
        size_t n = 0;
        for (std::map<unsigned int, std::map<std::string, WireRow> >::const_iterator it = rows.begin(); it != rows.end(); ++it) n += it->second.size();
        return n;
    }
    /* 1 held, 0 refused (no uid, a bad conversation or value), -1 not held (the book holds kMaxPending other rows) */
    int Add(const WireRow& r)
    {
        if (r.uid == 0 || !ConvOk(r.conv) || (r.val != 0 && r.val != 1)) return 0;
        std::map<unsigned int, std::map<std::string, WireRow> >::iterator u = rows.find(r.uid);
        if (u != rows.end())
        {
            std::map<std::string, WireRow>::iterator h = u->second.find(r.conv);
            if (h != u->second.end()) { const int from = h->second.from; h->second = r; h->second.from = from; return 1; }
        }
        if (Count() >= kMaxPending) return -1;
        rows[r.uid][r.conv] = r;
        return 1;
    }
    bool Has(unsigned int uid) const { return rows.find(uid) != rows.end(); }
    bool Holds(unsigned int uid, const std::string& conv) const
    {
        std::map<unsigned int, std::map<std::string, WireRow> >::const_iterator u = rows.find(uid);
        return u != rows.end() && u->second.find(conv) != u->second.end();
    }
    /* the uid's rows dropped (not mine any more, destroyed, no key); their count returned */
    size_t Drop(unsigned int uid)
    {
        std::map<unsigned int, std::map<std::string, WireRow> >::iterator u = rows.find(uid);
        if (u == rows.end()) return 0;
        const size_t n = u->second.size();
        rows.erase(u);
        return n;
    }
    /* the uid's rows as CHANGE_IF rows under `npc` (its 'from' kept), out of the book. 0 = none held, or `npc` is not a usable key
       (they stay held) */
    size_t Release(unsigned int uid, const std::string& npc, std::vector<WireRow>* out)
    {
        out->clear();
        std::map<unsigned int, std::map<std::string, WireRow> >::iterator u = rows.find(uid);
        if (u == rows.end() || NpcKeyOk(npc) == 0) return 0;
        for (std::map<std::string, WireRow>::const_iterator it = u->second.begin(); it != u->second.end(); ++it) { WireRow w = it->second; w.npc = npc; out->push_back(w); }
        rows.erase(u);
        return out->size();
    }
    /* sameWorld 0: every row dropped (their count returned); 1: kept */
    size_t KeepIf(int sameWorld) { if (sameWorld != 0) return 0; const size_t n = Count(); rows.clear(); world.clear(); return n; }
    void Clear() { rows.clear(); world.clear(); }
};
// What one row does to a character's engine table: 0 nothing (the table already holds it), 1 write it (absent or different)
inline int ApplyStep(int haveRow, int haveVal, int rowVal) { return (haveRow != 0 && haveVal == rowVal) ? 0 : 1; }

// THE NPC KEY TRAVELS WITH THE CHARACTER (F1907 SHOULD-FIX 2, design C, 2026-11-29). A character's handle on one game need not be
// its handle on another (a character the world made during play, a copy the mod built with a fresh serial), so a game does not key
// a character's rows by the handle of the body it holds. It holds one lasting key per uid (the mod's network id, which every linked
// game uses to name the character) and keys every row of that character by it:
//   - a body this game took from its own world (spawn.cpp AdoptExisting: the save, an area file or the engine's own population):
//     the key its squad's stored record lists beside the body's handle (uidkeep.h's key part), else the body's own handle serial +
//     type (WorldBodyKey, NoteWorld). A character loaded from a save or an area file carries the file's handle,
//     the same on every game that loaded the same world (identity.h);
//   - a character another game runs: the key the owner's CONTEXT carried (NoteTravelled, net/session.cpp OnContext). The copy
//     here keys its rows by it whatever handle the copy got; after a hand-over the new owner keeps it, and the CONTEXT it sends
//     carries the same key on;
//   - none: a character this game's mod made during play (spawn.cpp CreateAt - its uid never went through AdoptExisting), a copy
//     whose owner sent no key, or a uid never noted. No row of it is read, written or sent (counted skippedNoKey); its engine table
//     is plain game behaviour. Once its owner saves and that save is loaded, the character comes back from the file and is taken
//     from the world (AdoptExisting): its key is then the handle the save gave it (Inferred - the save keeps the handle).
// A travelled key never replaces the key of a uid this game runs (this game's own key goes first); a travelled "none" removes the
// key held for a copy. A NoteWorld replaces whatever the uid held: the uid was minted here for that body just now.
// A NAMED character's key is its template key (tmpl below), worked out by each game from its own body the first time the uid is
// looked at; it stands over the lasting key (still held, and sent in CONTEXT). A travelled "none" or a world note never changes it: a uid names one character, and its template never changes.
const size_t kMaxKeys = 131072;   // uids held at once; a new uid past it gets no key (counted)
const unsigned int kNoKeyIndex = 0xFFFFFFFFu;   // T-1575 F2495: a key without the index - an old key "S=;T=" (uidkeep.h kNoKeyIndex)
// T-1575 F2495: a key minted here keys by the handle's serial, type AND index ("S=;T=;I=", NpcKeyFull) - twins of one serial and type
// differ by index, so each gets his own lock rows. An old key (no index) stays as it is wherever it was listed or carried.
struct KeyBook
{
    struct K { unsigned int serial, type, index; };   /* index: kNoKeyIndex = an old key */
    std::map<unsigned int, K> keys;
    std::string world;            // the world the keys are of (a uid names a character only within one world)
    long long full;
    std::map<unsigned int, std::string> tmpl;   // uid -> a named character's template key; "" = looked at: not named (or no usable stringID)
    KeyBook() : full(0) {}
    /* the uid's template looked at (key "" = not named). 1 noted, 0 not (no uid, already looked at, a bad key, or the book is full) */
    int NoteTemplate(unsigned int uid, const std::string& key)
    {
        if (uid == 0 || tmpl.find(uid) != tmpl.end() || (!key.empty() && !TemplateKeyOk(key))) return 0;
        if (tmpl.size() >= kMaxKeys) { ++full; return 0; }
        tmpl[uid] = key;
        return 1;
    }
    bool TemplateKnown(unsigned int uid) const { return tmpl.find(uid) != tmpl.end(); }
    /* 1 the uid is known here to be a named character (a template key held), 0 not (looked at: not named, or not looked at yet) */
    int Named(unsigned int uid) const
    {
        std::map<unsigned int, std::string>::const_iterator it = tmpl.find(uid);
        return (it != tmpl.end() && !it->second.empty()) ? 1 : 0;
    }
    /* the key the uid's rows are kept under (ChooseKey): its template key when named, else its lasting key; "" none */
    std::string KeyOf(unsigned int uid) const
    {
        std::map<unsigned int, std::string>::const_iterator it = tmpl.find(uid);
        return ChooseKey(it != tmpl.end() ? it->second : std::string(), Of(uid));
    }
    int Put(unsigned int uid, unsigned int serial, unsigned int type, unsigned int index = kNoKeyIndex)
    {
        std::map<unsigned int, K>::iterator it = keys.find(uid);
        if (it == keys.end() && keys.size() >= kMaxKeys) { ++full; return 0; }
        K k; k.serial = serial; k.type = type; k.index = index;
        keys[uid] = k;
        return 1;
    }
    /* 1 noted, 0 not (no uid, no handle, or the book is full) */
    int NoteWorld(unsigned int uid, unsigned int serial, unsigned int type, unsigned int index = kNoKeyIndex)
    {
        if (uid == 0 || serial == 0) return 0;
        return Put(uid, serial, type, index);
    }
    /* the key a CONTEXT carried (serial 0 = the owner has none). 1 noted, 2 a held key removed, 0 nothing changed */
    int NoteTravelled(unsigned int uid, unsigned int serial, unsigned int type, int mine, unsigned int index = kNoKeyIndex)   /* T-1575 F2495: index - the key's index (kNoKeyIndex: an old key, or an old sender) */
    {
        if (uid == 0) return 0;
        std::map<unsigned int, K>::iterator it = keys.find(uid);
        if (mine != 0 && it != keys.end()) return 0;
        if (serial == 0)
        {
            if (mine != 0 || it == keys.end()) return 0;
            keys.erase(it);
            return 2;
        }
        if (it != keys.end() && it->second.serial == serial && it->second.type == type && it->second.index == index) return 0;
        return Put(uid, serial, type, index);
    }
    /* 1 the uid's key (serial / type), 0 none */
    int Raw(unsigned int uid, unsigned int* serial, unsigned int* type, unsigned int* index = 0) const   /* *index: the key's index, kNoKeyIndex an old key */
    {
        *serial = 0; *type = 0;
        if (index != 0) *index = kNoKeyIndex;
        std::map<unsigned int, K>::const_iterator it = keys.find(uid);
        if (it == keys.end()) return 0;
        *serial = it->second.serial; *type = it->second.type;
        if (index != 0) *index = it->second.index;
        return 1;
    }
    /* the uid's NPC key, "" none (T-1575 F2495: "S=;T=;I=" when the key has its index, an old key "S=;T=") */
    std::string Of(unsigned int uid) const
    {
        unsigned int s = 0, t = 0, i = kNoKeyIndex;
        if (Raw(uid, &s, &t, &i) != 1) return std::string();
        return i != kNoKeyIndex ? NpcKeyFull((int)s, (int)t, (int)i) : NpcKey((int)s, (int)t);
    }
    /* the uid's character is destroyed (uids never repeat in a world): its key goes. 1 removed, 0 none held */
    int Forget(unsigned int uid) { const size_t a = keys.erase(uid), b = tmpl.erase(uid); return (a + b) != 0 ? 1 : 0; }
    void Clear() { keys.clear(); tmpl.clear(); world.clear(); }
};
/* T-1575 F2495: AN OLD KEY KEEPS THE PERSON'S ROWS (rule 1). A body keyed by its own handle mints "S=;T=;I=". Rows the table already holds
   under the old key "S=<serial>;T=<type>" stay this person's when the old key names him alone: rows under it are in the table and no other
   uid in the book holds that old key (the first twin noted takes it - the bodies are noted in the squad's member order on adoption, Inferred;
   a later twin mints his indexed key). 1 = key this uid by the old key */
inline int OldKeyHolds(const Table& t, const KeyBook& kb, unsigned int uid, unsigned int serial, unsigned int type)
{
    if (uid == 0 || serial == 0) return 0;
    const std::string pre = NpcKey((int)serial, (int)type) + "|";
    const Table::const_iterator r = t.lower_bound(pre);
    if (r == t.end() || r->first.compare(0, pre.size(), pre) != 0) return 0;
    for (std::map<unsigned int, KeyBook::K>::const_iterator it = kb.keys.begin(); it != kb.keys.end(); ++it)
        if (it->first != uid && it->second.serial == serial && it->second.type == type && it->second.index == kNoKeyIndex) return 0;
    return 1;
}

// THE KEY A WORLD BODY'S ADOPTION NOTES (dlglock.cpp DlgLockNoteWorldBody, from spawn.cpp AdoptExisting). The squad's stored record
// lists, per member, the key the member's lock rows are filed under (uidkeep.h's key part: the handle of the body the person's first
// game took from its world). A body whose handle the record lists WITH a key gets that key back, whichever uid it is given (the listed
// one or a new one) - the key belongs to the person, and a taker's copy has its own handle, under which the rows the first game filed
// would not be found. A body not listed, or listed without a key, keys by its own handle, as before. A NAMED character's rows stay
// under its template key whatever lasting key is noted (KeyBook::KeyOf); one known here to be named keeps its own handle as before.
// bodySerial / bodyType: the body's own handle (serial 0 = not read); listedSerial / listedType: the key the record lists beside it
// (serial 0 = none); named: KeyBook::Named. *serial / *type: the key to note (0 / 0 = none).
enum { kWorldKeyNone = 0, kWorldKeyOwn = 1, kWorldKeyListed = 2, kWorldKeyListedSame = 3, kWorldKeyNamed = 4 };
// T-1575 F2495: bodyIndex the body's handle index (kNoKeyIndex unread), listedIndex the listed key's index (kNoKeyIndex: an old key);
// *index the key's index to note - the body's own for its own handle (a key minted "S=;T=;I="), the listed key's as listed.
inline int WorldBodyKey(unsigned int bodySerial, unsigned int bodyType, unsigned int listedSerial, unsigned int listedType, int named,
                        unsigned int* serial, unsigned int* type, unsigned int bodyIndex = kNoKeyIndex, unsigned int listedIndex = kNoKeyIndex, unsigned int* index = 0)
{
    *serial = 0; *type = 0;
    if (index != 0) *index = kNoKeyIndex;
    if (bodySerial == 0) return kWorldKeyNone;   /* no handle read: nothing to look up or to key by */
    if (named == 1 || listedSerial == 0) { *serial = bodySerial; *type = bodyType; if (index != 0) *index = bodyIndex; return named == 1 ? kWorldKeyNamed : kWorldKeyOwn; }
    *serial = listedSerial; *type = listedType;
    if (index != 0) *index = listedIndex;
    return (listedSerial == bodySerial && listedType == bodyType && (listedIndex == kNoKeyIndex || listedIndex == bodyIndex)) ? kWorldKeyListedSame : kWorldKeyListed;
}

// The lasting key in a CONTEXT (net/session.cpp OnContext): `off` is where the load age starts (after the platoon id); then the
// birth flag, the origin, the camp key {u32 kl <= 512, kl bytes} and the key {u32 serial, u32 type}. 1 = read (*serial / *type;
// 0 / 0 = the owner holds none), 0 = absent - an older sender without the camp key or without the key reads as no key.
// T-1575 F2495 (game-to-game protocol 259): then {u32 index} - the key's index, kNoKeyIndex = an old key "S=;T="; absent (the old
// form) reads as kNoKeyIndex.
inline int ContextLockKey(const char* p, size_t n, size_t off, unsigned int* serial, unsigned int* type, unsigned int* index = 0)
{
    *serial = 0; *type = 0;
    if (index != 0) *index = kNoKeyIndex;
    if (p == 0 || n < off + 16) return 0;
    unsigned int kl = 0; std::memcpy(&kl, p + off + 12, 4);
    if (kl > 512u || n < off + 24 + (size_t)kl) return 0;
    std::memcpy(serial, p + off + 16 + kl, 4); std::memcpy(type, p + off + 20 + kl, 4);
    if (index != 0 && n >= off + 28 + (size_t)kl) std::memcpy(index, p + off + 24 + kl, 4);
    return 1;
}

}   // namespace dlglk

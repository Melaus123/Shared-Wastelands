/* src/common/playermods.h - T-938 + T-247 (owner decisions 1679, 1681, 1686, 1692, 2026-11-15; world-server protocol 158):
 * PLAYER_MODS, THE WORLD SERVER TELLING EVERY GAME WHO HAS WHICH MODS, AND WHAT THE WORLD'S LIST IS.
 *
 * Down only (world server -> game), message 104. Two kinds:
 *   kKindWorld  - the world's list as the world server holds it (mods.txt): whether there is one, who set it and when, the
 *                 DIFFERENT MODS value, and the list itself. Sent to a game at its admission and to every game when the list is
 *                 set (USE MY MODS FOR THIS WORLD) or found changed by hand at a greeting; flags say which, and whether this
 *                 game is an admin to be told the world has no list (the approved page, version 3 section 3).
 *   kKindPlayer - one player's verdict against the world's list: slot, name, verdict, the DIFFERENT MODS value, that player's
 *                 counts and (when it differs) the detail line. Sent to every game for a newcomer, to a newcomer for every game
 *                 already in, and to every game for every game after a list change. Every game logs it (section 8), so a bug
 *                 report from anyone shows who has which mods.
 * Nothing here disconnects anyone (1681).
 *
 * Pure: no global, no operating-system call, no engine header. Compiled into the plugin, the world server and the offline test exe.
 * C++03 (VS2010 v100).
 */
#ifndef SW_PLAYERMODS_H
#define SW_PLAYERMODS_H

#include "modlist.h"
#include <string>
#include <vector>
#include <cstdio>

namespace playermods {

const unsigned int kMsgPlayerMods = 104u;   /* down only */
const unsigned int kMsgModWhole = 119u;     /* up only: {u32 n, n x str} - the mod files read in full (coopmods::ModList::whole) of a game whose greeting went before they were read */
const unsigned int kProtocol = 232u;        /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell; and USE MY MODS (admincmd.h verb 21) carries in extra what its asker was shown of the world's list, and a kKindWorld may carry kFlagAskAgain - a game of 227 would send an empty extra, which is never taken, and refuse the flag. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries PLAYER_MODS */
const size_t kNameMax = 128, kByMax = 128, kAtMax = 16, kDetailMax = 4096;

enum Kind { kKindWorld = 1, kKindPlayer = 2 };
/* kKindWorld flags */
const unsigned kFlagChanged = 1u;     /* the list was just set (by an admin) or found changed by hand: every game is told once */
const unsigned kFlagTellAdmin = 2u;   /* the world has no list (mods.txt is not there) and this game is an admin: asked once, or told when its own list cannot be read whole */
const unsigned kFlagByHand = 4u;      /* the change was a hand edit (or delete) of mods.txt, seen at a greeting; with kFlagTellAdmin and no kFlagChanged: mods.txt is there and cannot be read (TellAdminFlags) */
const unsigned kFlagYouSetIt = 8u;    /* this game's own USE MY MODS set it ("set by you") */
const unsigned kFlagAskAgain = 16u;   /* this game's own USE MY MODS was not taken, because the file says something else than it was shown: this is what it says now */
const unsigned kFlagsKnown = kFlagChanged | kFlagTellAdmin | kFlagByHand | kFlagYouSetIt | kFlagAskAgain;

/* kKindPlayer verdicts */
enum Verdict { kVNotChecked = 0, kVMatch = 1, kVDiffers = 2, kVUnreadable = 3, kVAdminLetIn = 4 };

struct World
{
    unsigned hasList, flags, policy;
    std::string by, at;
    coopmods::ModList list;   /* when hasList */
    World() : hasList(0), flags(0), policy(0) {}
};
/* the flags of a kKindWorld without a list, to an admin at its admission (coopmods::ModsTellAdmin), and back again */
inline unsigned TellAdminFlags(int tell)
{
    return tell == coopmods::kMtNoList ? kFlagTellAdmin : tell == coopmods::kMtUnreadable ? (kFlagTellAdmin | kFlagByHand) : 0u;
}
inline int TellAdminOf(const World& w)
{
    if (w.hasList || !(w.flags & kFlagTellAdmin)) return coopmods::kMtNothing;
    return ((w.flags & kFlagByHand) && !(w.flags & kFlagChanged)) ? coopmods::kMtUnreadable : coopmods::kMtNoList;
}
struct Player
{
    unsigned slot, verdict, policy, nActive, nPlugins;
    std::string name, detail;
    Player() : slot(0), verdict(0), policy(0), nActive(0), nPlugins(0) {}
};

inline void PutStr(std::vector<char>* o, const std::string& s, size_t cap) { coopmods::ModPutU32(o, (unsigned)(s.size() > cap ? cap : s.size())); o->insert(o->end(), s.begin(), s.begin() + (s.size() > cap ? cap : s.size())); }
inline bool GetStr(const std::vector<char>& p, size_t* at, size_t cap, std::string* s)
{
    unsigned n = 0;
    if (!coopmods::ModGetU32(p, at, &n) || n > cap || p.size() - *at < (size_t)n) return false;
    s->assign(p.begin() + *at, p.begin() + *at + n); *at += n;
    return true;
}

/* {u32 kind=1, u32 hasList, u32 flags, u32 policy, str by, str at, [ModList when hasList]} */
inline void EncodeWorld(const World& w, std::vector<char>* out)
{
    out->clear();
    coopmods::ModPutU32(out, kKindWorld); coopmods::ModPutU32(out, w.hasList ? 1u : 0u); coopmods::ModPutU32(out, w.flags & kFlagsKnown);
    coopmods::ModPutU32(out, w.policy ? 1u : 0u);
    PutStr(out, w.by, kByMax); PutStr(out, w.at, kAtMax);
    if (w.hasList) coopmods::ModListEncode(w.list, out);
}
/* {u32 kind=2, u32 slot, str name, u32 verdict, u32 policy, u32 nActive, u32 nPlugins, str detail} */
inline void EncodePlayer(const Player& p, std::vector<char>* out)
{
    out->clear();
    coopmods::ModPutU32(out, kKindPlayer); coopmods::ModPutU32(out, p.slot); PutStr(out, p.name, kNameMax);
    coopmods::ModPutU32(out, p.verdict); coopmods::ModPutU32(out, p.policy ? 1u : 0u);
    coopmods::ModPutU32(out, p.nActive); coopmods::ModPutU32(out, p.nPlugins); PutStr(out, p.detail, kDetailMax);
}
inline bool DecodeWhole(const std::vector<char>& p, std::vector<std::string>* whole) { size_t at = 0; whole->clear(); return coopmods::ModGetRows(p, &at, whole) && at == p.size(); }
/* the kind of a payload, or 0 for none */
inline unsigned KindOf(const std::vector<char>& p) { size_t at = 0; unsigned k = 0; return coopmods::ModGetU32(p, &at, &k) ? k : 0u; }
inline bool DecodeWorld(const std::vector<char>& p, World* w)
{
    *w = World();
    size_t at = 0; unsigned k = 0;
    if (!coopmods::ModGetU32(p, &at, &k) || k != kKindWorld) return false;
    if (!coopmods::ModGetU32(p, &at, &w->hasList) || !coopmods::ModGetU32(p, &at, &w->flags) || !coopmods::ModGetU32(p, &at, &w->policy)) return false;
    if (w->hasList > 1 || (w->flags & ~kFlagsKnown) != 0 || w->policy > 1) return false;
    if (!GetStr(p, &at, kByMax, &w->by) || !GetStr(p, &at, kAtMax, &w->at)) return false;
    if (w->hasList && !coopmods::ModListDecode(p, &at, &w->list)) return false;
    return at == p.size();
}
inline bool DecodePlayer(const std::vector<char>& p, Player* r)
{
    *r = Player();
    size_t at = 0; unsigned k = 0;
    if (!coopmods::ModGetU32(p, &at, &k) || k != kKindPlayer) return false;
    if (!coopmods::ModGetU32(p, &at, &r->slot) || !GetStr(p, &at, kNameMax, &r->name) || !coopmods::ModGetU32(p, &at, &r->verdict)
        || !coopmods::ModGetU32(p, &at, &r->policy) || !coopmods::ModGetU32(p, &at, &r->nActive) || !coopmods::ModGetU32(p, &at, &r->nPlugins)
        || !GetStr(p, &at, kDetailMax, &r->detail)) return false;
    if (r->verdict > (unsigned)kVAdminLetIn || r->policy > 1) return false;
    return at == p.size();
}

/* A connected game's verdict from the HELLO's (coopmods::ModsHelloVerdict) or a re-check's (coopmods::ModsRecheckVerdict). */
inline unsigned VerdictOfHello(int v)
{
    if (v == coopmods::kModsHelloMatch) return kVMatch;
    if (v == coopmods::kModsHelloAdmitDiffers) return kVDiffers;
    if (v == coopmods::kModsHelloAdmitUnreadable) return kVUnreadable;
    if (v == coopmods::kModsHelloAdmitAdmin) return kVAdminLetIn;
    return kVNotChecked;
}
inline unsigned VerdictOfRecheck(int r)
{
    if (r == coopmods::kMrMatch) return kVMatch;
    if (r == coopmods::kMrDiffers) return kVDiffers;
    if (r == coopmods::kMrUnreadable) return kVUnreadable;
    return kVNotChecked;
}

inline std::string Num(unsigned v) { char b[16]; std::sprintf(b, "%u", v); return b; }
inline std::string Counts(unsigned a, unsigned p) { return Num(a) + " mods, " + Num(p) + " DLLs"; }
/* THE LOG LINES EVERY GAME AND THE WORLD SERVER WRITE (the approved page, version 3 section 8). */
inline std::vector<std::string> PlayerLines(const Player& r)
{
    std::vector<std::string> o;
    const std::string who = "[MODS] player '" + r.name + "' (slot " + Num(r.slot) + "): ";
    const std::string counts = "(" + Counts(r.nActive, r.nPlugins) + ")";
    if (r.verdict == kVMatch) o.push_back(who + "mods match the world's list " + counts);
    else if (r.verdict == kVDiffers)
    {
        o.push_back(who + "mods differ from the world's list " + counts + ". " + r.detail);
        o.push_back(who + "let in (DIFFERENT MODS: " + coopmods::ModsPolicyWord((int)r.policy) + ")");
    }
    else if (r.verdict == kVAdminLetIn)
    {
        o.push_back(who + "mods differ from the world's list " + counts + ". " + r.detail);
        o.push_back(who + "mods differ - let in as an admin (DIFFERENT MODS: " + coopmods::ModsPolicyWord((int)r.policy) + ")");
    }
    else if (r.verdict == kVUnreadable) o.push_back(who + "its game could not read its own mod list - not compared (DIFFERENT MODS: " + coopmods::ModsPolicyWord((int)r.policy) + ")");
    else o.push_back(who + "mods not checked - the world has no mod list yet");
    return o;
}
inline std::string NoListLine() { return "[MODS] the world has no mod list yet - nobody's mods are checked; admins are told"; }
inline std::string SetLine(const std::string& by, const coopmods::ModList& m, int byHand)
{
    const size_t mods = coopmods::ModRowsCounted(m.active);
    const bool none = mods == 0 && m.plugins.empty();
    return std::string("[MODS] the world's mod list was ") + (byHand ? "changed by hand in mods.txt" : "set by '" + by + "'") + " ("
         + Counts((unsigned)mods, (unsigned)m.plugins.size()) + (none ? " - a list of no mods" : "") + "); connected players stay";
}
/* the world server's line: `bad` = why a mods.txt that is still there gives no list (coopmods::ModListTextBad), "" = it was deleted */
inline std::string RemovedLine(const std::string& bad)
{
    return bad.empty() ? std::string("[MODS] the world's mod list was removed by hand (mods.txt deleted) - nobody's mods are checked; connected players stay")
                       : "[MODS] the world's mod list can't be used: mods.txt is there but " + bad + " - nobody's mods are checked and the file is left as it is until an admin sets the list; connected players stay";
}
/* a game's line for the same: it is not told which of the two it was */
inline std::string GoneLine() { return "[MODS] the world has no usable mod list any more (mods.txt was deleted by hand, or can't be read as a list - the world server's log says which) - nobody's mods are checked; connected players stay"; }

/* THE RECEIVING GAME'S DEDUPLICATION: a player row already logged with the same words is not logged again (a rejoin, a repeat). */
inline bool RowIsNew(std::vector<std::pair<unsigned, std::string> >* seen, const Player& r)
{
    std::string key = Num(r.verdict) + "|" + Num(r.policy) + "|" + Num(r.nActive) + "|" + Num(r.nPlugins) + "|" + r.name + "|" + r.detail;
    for (size_t i = 0; i < seen->size(); ++i)
        if ((*seen)[i].first == r.slot) { if ((*seen)[i].second == key) return false; (*seen)[i].second = key; return true; }
    seen->push_back(std::make_pair(r.slot, key));
    return true;
}

/* WHAT A GAME SHOWS ITS PLAYER FOR A kKindWorld (the notices of sections 3 and 7). "" = nothing. A list changed: matching = the
   one-line notice; differing = the let-in notice with the new differences (plus the Rejected sentence). No list, admin = section 3; a
   list that cannot be read, admin = what waits for the mods question. */
inline std::string NoticeOfWorld(const World& w, const coopmods::ModList& mine, int admin = 0)
{
    const int tell = TellAdminOf(w);
    if (!w.hasList) return tell == coopmods::kMtUnreadable ? coopmods::ModListUnreadableText() : tell == coopmods::kMtNoList ? coopmods::ModNoListAdminText() : std::string();
    if (!(w.flags & (kFlagChanged | kFlagAskAgain)) || (w.flags & kFlagYouSetIt)) return std::string();
    if (mine.known && coopmods::ModListSame(w.list, mine)) return coopmods::ModChangedMatchText((w.flags & kFlagByHand) ? std::string() : w.by);
    return coopmods::ModChangedDiffersText(coopmods::ModListDiff(w.list, mine), mine.known, coopmods::ModsNextJoinPolicy((int)w.policy, admin, w.list, mine));
}

/* T-247 (owner 1703, 2026-11-16): THE MODS REFUSE AFTER ITS FIRST THREE WORDS {proto, gameProto, reason} - {u32 login note
   (coopstore kModsLogin*), u32 the login lockout's wait in s (kModsLoginLocked, else 0), u32 flags, the world's list (ModListEncode)}.
   kRefuseListed: the joiner's own person id is on the world's admin list (admins.txt) and an admin password is set - only then does its
   MODS DON'T MATCH box offer JOIN AS ADMIN beside OK. It says the joiner's own standing only, never another player's. */
const unsigned kRefuseListed = 1u;
const unsigned kRefuseFlagsKnown = kRefuseListed;
const size_t kRefuseTailAt = 12;   /* after {proto, gameProto, reason} */
struct ModsRefuseTail
{
    unsigned loginNote, lockWait, flags;
    int haveWorld;              /* the world's list came with it */
    coopmods::ModList world;
    ModsRefuseTail() : loginNote(0), lockWait(0), flags(0), haveWorld(0) {}
};
inline void ModsRefuseTailEncode(const ModsRefuseTail& t, std::vector<char>* out)
{
    coopmods::ModPutU32(out, t.loginNote); coopmods::ModPutU32(out, t.lockWait); coopmods::ModPutU32(out, t.flags & kRefuseFlagsKnown);
    coopmods::ModListEncode(t.world, out);
}
/* false = the three words are not all there (*t then says nothing: no note, no flag); a missing or malformed list leaves haveWorld 0 */
inline bool ModsRefuseTailDecode(const std::vector<char>& p, ModsRefuseTail* t)
{
    *t = ModsRefuseTail();
    size_t at = kRefuseTailAt;
    ModsRefuseTail r;
    if (!coopmods::ModGetU32(p, &at, &r.loginNote) || !coopmods::ModGetU32(p, &at, &r.lockWait) || !coopmods::ModGetU32(p, &at, &r.flags)) return false;
    r.flags &= kRefuseFlagsKnown;
    r.haveWorld = coopmods::ModListDecode(p, &at, &r.world) ? 1 : 0;
    *t = r;
    return true;
}
/* the MODS DON'T MATCH box's buttons: OK always; JOIN AS ADMIN only for a joiner the world server says is listed (owner 1703) */
const unsigned kBoxOk = 1u, kBoxJoinAsAdmin = 2u;
inline unsigned ModsRefuseBoxButtons(unsigned flags) { return kBoxOk | ((flags & kRefuseListed) ? kBoxJoinAsAdmin : 0u); }

}   /* namespace playermods */

#endif

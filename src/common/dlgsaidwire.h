#pragma once
// T-1516 design B (owner decision 2039 a, 2026-12-04; F2447): A LIMITED DIALOGUE LINE COUNTS ONCE PER WORLD OR ONCE PER PLAYER.
// The pure half: the world server's SAID table (dlgsaid.txt, DLG_SAID 108, world-server protocol 191) - its wire form, its merge
// rule, who may write a row, the offer test and its file line. ONE header compiled into the plugin (dlgsaid.cpp, store.cpp), the
// world server (store_main.cpp) and the offline suite. Shaped like dlglockwire.h.
//
// WHAT THE ENGINE KEEPS (Read, F2447): one 'last said' game time per dialogue line object (+0x270, a double in world hours; -99.0 =
// never, kLineNever), its wait in hours (+0x268; once-only = a 5000-hour wait), keyed by the line's data id only - so in plain Kenshi a said line
// is used up for every character, and the game's own save carries the time (written only when wait > 0 and time > -1.0). The offer
// check 0x6784A0 (1.0.68 0x678F30) reads wait + last-said against the world clock. DESIGN B: the mod keeps +0x270 at never for every
// limited line (after each world load, and right after each stamp), so the engine's own test always passes and the game's save
// never carries these times; the mod's hook on the offer check decides from this game's copy of the world server's table instead.
//
// A ROW: {line, scope, hours}. line = the line's GameData stringID. scope = "W" (the world: kWorldLines, or a kSpeakerLines line
// whose speaker is a unique character - dlgsaidlist.h) or the talking player's slot key (the id the world server knows the
// player's connection by: store.cpp StorePlayerKey, store_main.cpp g_peerId). hours = the world time the WORLD SERVER stamped from
// its own world clock (g_clockHours) when it took the row; only when it has no clock yet, the sender's own estimate.
//
// WHO WRITES (ServerWriterOk / RecordScope; review fold 1): the game that SAW THE ENGINE'S MARK (+0x270 set) records it - wherever
// the NPC runs. A world row from any admitted game; a player row under the key of the player whose character heard the line (this
// game's own player, or another player's character copy: the key of the player slot that drives it, from the world server's KEYS
// list); the world server takes a player row only when its scope is the sender's own key or an admitted player's key. A line said
// to no player (an NPC, nobody) gets this game's own local row (scope 'N', never sent, never read for a player). Newest said wins.
// LINKED ONLY (review folds 3 / 4): with no world-server link, or with the line test's hook not installed, the mod leaves the
// engine's marks and offer check exactly as single player does.
//
// WIRE (DLG_SAID 108, both ways): {u8 kind, u32 count 1..256, count x [u32 lLen 1..128, line, u32 sLen 1..96, scope, f64 hours]}.
//   kind 2 CHANGE (up: this game recorded the line said; down: another game's row the world server took, with its stamp),
//   3 ROWS (down: the WELCOME push), 4 ECHO (down, the sender only: the table's row after its CHANGE / CHANGE_IF),
//   5 CHANGE_IF (up: a once-only line said - taken only while the table holds no row of it: the first 'said' wins; relayed as 2),
//   6 REFUSED (down, the sender only: a row the world server did not take, with the table's row - hours -1.0 = it holds none),
//   1 SEED (up: a mark carried from this game's own save at a load - taken only while no row is held, its time kept as sent:
//   the engine's mark moved onto the world server's clock by CarryHours; relayed as 2),
//   7 KEYS (down: the admitted players' slots and keys - row line = the slot in decimal, scope = the key, hours = the slot).
// FILE LINE: v1<TAB>line<TAB>scope<TAB>hours
#include <string>
#include <vector>
#include <map>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include "dlgsaidlist.h"   /* kWorldLines / kSpeakerLines: the generated scope lists (tools/dlgsaid_gen.py) */

namespace dlgsd {

const unsigned int kMsgDlgSaid = 108;     // the world-server message number (store_main.cpp MSG_DLG_SAID, store.cpp kStoreMsgDlgSaid)
const unsigned int kProtocol = 232;       // 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 (merged above main's 191; every header pins one number). 192 (unreleased): T-1533 D1 ground item ids (this branch's number, merged over main's 191); 191 (unreleased): T-1516 design B - DLG_SAID 108 and dlgsaid.txt (a world server of 190 or older drops DLG_SAID, so the pair SHIPS TOGETHER)
const unsigned kMaxRows = 256;            // per message
const unsigned kMaxLine = 128;
const unsigned kMaxScope = 96;
const unsigned kMaxTable = 200000;        // the whole table
const double kOnceHours = 5000.0;         // a once-only line's wait (repetition limit 5)
// THE GAME'S 'NEVER SAID' for a line's last-said time (+0x270), T-1516 2026-12-05: the line constructor writes -99.0
// (Read: build/decomp_67a5e0.txt:193) and the line test passes a line when wait <= 0 || said <= -99 || wait <= now - said
// (Read: build/decomp_6784a0.txt:426-427); the 1.0.68 constant at VA 0x1416c0e00 is -99.0 (Confirmed: exe bytes). A reset that
// wrote -1.0 left every limited line 'said at hour -1' (T3313: no line offered while the clock was low). Never the wire's -1.0 'no row'.
const double kLineNever = -99.0;
inline bool LineNever(double said) { return said <= kLineNever; }    // the game's own 'never said' test
inline bool LineMarked(double said) { return said > kLineNever; }    // a mark on the line (NaN: neither)
enum { kSeed = 1, kChange = 2, kRows = 3, kEcho = 4, kChangeIf = 5, kRefused = 6, kKeys = 7 };
inline bool KindOk(int k) { return k >= kSeed && k <= kKeys; }

typedef std::map<std::string, double> Table;   // key: line + "|" + scope -> world hours
struct WireRow { std::string line, scope; double hours; WireRow() : hours(-1.0) {} };

inline bool TextOk(const std::string& s, unsigned cap)
{
    if (s.empty() || s.size() > cap) return false;
    for (size_t i = 0; i < s.size(); ++i) { const unsigned char ch = (unsigned char)s[i]; if (ch < 0x20 || ch == '|' || ch == 0x7F) return false; }
    return true;
}
inline bool LineOk(const std::string& l) { return TextOk(l, kMaxLine); }
inline bool ScopeOk(const std::string& s) { return TextOk(s, kMaxScope); }
inline const char* WorldScope() { return "W"; }
inline bool IsWorldScope(const std::string& s) { return s == WorldScope(); }
inline bool HoursOk(double h) { return h == h && h >= 0.0 && h < 1.0e9; }
inline bool RowOk(const std::string& line, const std::string& scope, double hours) { return LineOk(line) && ScopeOk(scope) && HoursOk(hours); }
/* a row as kind `kind` carries it: a REFUSED row may say 'no row' (hours -1.0); a KEYS row names a slot 0..255 in decimal */
inline bool RowOkAs(int kind, const std::string& line, const std::string& scope, double hours)
{
    if (kind == kRefused && hours == -1.0) return LineOk(line) && ScopeOk(scope);
    if (kind == kKeys)
    {
        if (line.empty() || line.size() > 3 || !ScopeOk(scope)) return false;
        for (size_t i = 0; i < line.size(); ++i) if (line[i] < '0' || line[i] > '9') return false;
        return std::atoi(line.c_str()) <= 255 && hours == (double)std::atoi(line.c_str());
    }
    return RowOk(line, scope, hours);
}
inline std::string Key(const std::string& line, const std::string& scope) { return line + "|" + scope; }
inline bool SplitKey(const std::string& k, std::string* line, std::string* scope)
{
    const size_t p = k.find('|');
    if (p == std::string::npos) return false;
    *line = k.substr(0, p); *scope = k.substr(p + 1);
    return LineOk(*line) && ScopeOk(*scope);
}

// THE SCOPE CLASS of a line (dlgsaidlist.h; a line not listed - every other base line and every mod line - is per player)
enum { kClassPlayer = 0, kClassWorld = 1, kClassSpeaker = 2 };
inline bool InList(const char* const* list, unsigned n, const std::string& sid)
{
    unsigned lo = 0, hi = n;
    while (lo < hi)
    {
        const unsigned mid = (lo + hi) / 2;
        const int c = std::strcmp(list[mid], sid.c_str());
        if (c == 0) return true;
        if (c < 0) lo = mid + 1; else hi = mid;
    }
    return false;
}
inline int ClassOf(const std::string& sid)
{
    if (InList(kWorldLines, kWorldLineCount, sid)) return kClassWorld;
    if (InList(kSpeakerLines, kSpeakerLineCount, sid)) return kClassSpeaker;
    return kClassPlayer;
}
// 1 the line counts once per world, 0 once per player, -1 not known (a speaker-dependent line whose speaker's uniqueness did not read)
inline int IsWorldLine(int cls, int speakerUnique)
{
    if (cls == kClassWorld) return 1;
    if (cls != kClassSpeaker) return 0;
    return speakerUnique == 1 ? 1 : (speakerUnique == 0 ? 0 : -1);
}

// WHO MAY WRITE. The world server: a world row from any admitted game; a player row only under the sender's own key or the key of
// an admitted player (scopeAdmitted: the scope is the key of a connection in the world now).
inline bool ServerWriterOk(const std::string& scope, const std::string& senderKey, int scopeAdmitted)
{
    return IsWorldScope(scope) || (!senderKey.empty() && scope == senderKey) || scopeAdmitted != 0;
}
// The game: which row this game records for a mark it saw. world: IsWorldLine; listener: who heard the line.
enum { kLisNone = 0, kLisPlayer = 1, kLisKeyUnknown = 2 };   /* no player (an NPC or nobody) / a player whose key is known / a player whose key is not known here */
enum { kRecWorld = 1, kRecPlayer = 2, kRecNoPlayer = 3, kRecKeyUnknown = 4, kRecUnknown = 5 };
inline int RecordScope(int world, int listener)
{
    if (world < 0) return kRecUnknown;
    if (world == 1) return kRecWorld;
    if (listener == kLisPlayer) return kRecPlayer;
    return listener == kLisKeyUnknown ? kRecKeyUnknown : kRecNoPlayer;   /* no player heard it: this game's own row, never sent */
}
// THE CARRY (review fold 5): a mark from this game's own save (engine time) onto the world server's clock - the time since it was
// said, measured on this game's engine clock now, before the world server's clock now. -1 = a clock not known.
inline double CarryHours(double serverNow, double localNow, double mark)
{
    if (!HoursOk(serverNow) || !HoursOk(localNow) || !HoursOk(mark)) return -1.0;
    const double since = localNow > mark ? localNow - mark : 0.0;
    return serverNow > since ? serverNow - since : 0.0;
}

// THE OFFER TEST. waitHours: the line's wait (+0x268; 0 = not limited); have / rowHours: the scope's row; nowHours: the world
// server's world clock now (< 0 = not known yet: a timed line with a row is refused until the first CLOCK - review fold 3, decided
// from the world's row, not from a time this game does not have). > 0 offered, < 0 refused.
enum { kOfferFree = 1, kOfferPassed = 2, kOfferOnceUsed = -1, kOfferWaiting = -2, kOfferNoClock = -3, kOfferUndecided = -4 };
inline bool IsOnceOnly(double waitHours) { return waitHours >= kOnceHours - 0.5; }
inline int Offer(double waitHours, int have, double rowHours, double nowHours)
{
    if (!(waitHours > 0.0) || have == 0) return kOfferFree;
    if (IsOnceOnly(waitHours)) return kOfferOnceUsed;
    if (nowHours < 0.0) return kOfferNoClock;
    return (nowHours - rowHours >= waitHours) ? kOfferPassed : kOfferWaiting;
}
inline bool OfferAllowed(int r) { return r > 0; }
// A MARK WHOSE ROW IS NOT DECIDED YET (review 2, fold 3): a line said here and queued, or held for the first CLOCK, is refused for every
// scope until the safe point records its row - a once-only line cannot be said twice before the world's clock arrives.
inline int OfferUndecided(int r, int undecided) { return (undecided > 0 && r > 0) ? (int)kOfferUndecided : r; }

// THE HEARER AT THE MARK (review 2, M1-M3 / L7): read from the conversation the engine marked the line in, at the mark (hire.cpp
// detour_doActions' entry - the call both marking routines make next, with the same conversation and line), never from a remembered
// offer test. read: the conversation read; hearer: its target is a character (+0x158, hand type 1); mine: the hearer's faction is this
// game's own player's; peer: another player's character copy (speech.cpp TkPeerTarget); slot: StandInRecordSlot of its faction
// ("coop-p<n>" -> n, < 0 none) - whose character it is, not which game runs it now.
enum { kHearNone = 0, kHearMine = 1, kHearSlot = 2, kHearUnknown = 3 };
inline int HearerOf(int read, int hearer, int mine, int peer, int slot)
{
    if (read == 0) return kHearUnknown;
    if (hearer == 0) return kHearNone;
    if (mine != 0) return kHearMine;
    if (peer == 0) return kHearNone;
    return slot >= 0 ? kHearSlot : kHearUnknown;
}
// the listener class RecordScope and the offer test use; keyKnown: this game's own key (kHearMine) or the slot's KEYS row (kHearSlot)
inline int ListenerClass(int hear, int keyKnown)
{
    if (hear == kHearNone) return kLisNone;
    if (hear == kHearUnknown || keyKnown == 0) return kLisKeyUnknown;
    return kLisPlayer;
}
// WHO TAKES A LIMITED LINE'S MARK (re-check 2026-12-04, item 1). hooked: both hooks installed and a game world; linkActive: linked
// and the world known (WorldStep not unknown); sameGame: no world has been loaded since the mod was last linked in this world (SameGame,
// store.cpp StoreWorldGenNow - a world load or a quit to the title). 1 = taken at _doActions' entry (set back, queued with its hearer, its line
// refused until recorded): while linked, AND while the link is down in the same game of the same world - so play's marks never wait on
// the lines for a load pass that cannot tell them from a save's. 0 = left to the engine (single-player behaviour).
inline int MarkTaken(int linkActive, int sameGame, int hooked)
{
    if (hooked == 0) return 0;
    return (linkActive != 0 || sameGame != 0) ? 1 : 0;
}
// the play pass an activation owes: only when the mod was not taking marks (marks may be on the lines); a link that comes back while
// marks were taken owes none
inline int PlayArmOnActive(int linkActive, int wasTaking) { return (linkActive != 0 && wasTaking == 0) ? 1 : 0; }

// THE MARK WHEN THE QUEUE IS FULL (re-check item 3): never dropped. Room: set back and queued. No room: the engine's mark stays on the
// line and the mark WAITS (its line refused as undecided) until the safe point has room - then it is set back and recorded. The waiting
// list full too (waitCap, far above the game's limited lines): the engine's mark stays and refuses the line locally, counted.
enum { kMarkQueue = 1, kMarkWait = 2, kMarkLeft = 3 };
inline int MarkRoad(size_t queued, size_t queueCap, size_t waiting, size_t waitCap)
{
    if (queued < queueCap) return kMarkQueue;
    return waiting < waitCap ? kMarkWait : kMarkLeft;
}

// THE MARK KEPT ON THE LINE (fold 4, item 1). A mark taken while the mod is not linked (the link down in the same game, or the world id
// not known) stays on the line - the engine refuses the line itself and any save keeps it - until the world's row is in; a linked mark
// is set back at once (the engine's mark would refuse a per-player line for every hearer here).
inline int KeepOnLine(int active) { return active == 0 ? 1 : 0; }
// a row from the world server for a kept mark's line and scope: 1 = the world's table now carries it (ROWS / ECHO / a relayed CHANGE /
// a REFUSED naming the held row) - set the kept mark back; 0 = REFUSED 'no row' (hours -1): nothing recorded - the mark stays (the
// engine refuses the line here; a keyed save of this world keeps it for the carry road)
inline int RowConfirms(int kind, double hours)
{
    if (kind == kRefused && hours == -1.0) return 0;
    return (kind == kRows || kind == kEcho || kind == kChange || kind == kRefused) ? 1 : 0;
}
// a kept mark is set back (and skipped by a load pass) only while the line still holds THAT mark: another mark (a save loaded since,
// read by the load pass) or 'never' is left alone - so neither a confirmation nor a world change wipes a just-loaded save's mark
inline int StillKept(double markNow, double markTaken) { return (LineMarked(markNow) && markNow == markTaken) ? 1 : 0; }
// THE SAME GAME (fold 4, item 2): the world-load generation (store.cpp g_worldGen - bumped once per world load or quit to the title,
// StoreWorldLoadBegan) is the one the mod was last linked in; never a frame-counter edge
inline int SameGame(long genAtLink, long genNow) { return (genAtLink >= 0 && genAtLink == genNow) ? 1 : 0; }
// A MARK WITH NO WORLD ROW TO SEND (fold 5, re-check M1): never set back unless a durable record exists or is awaited. rec: RecordScope;
// hear: HearerOf; keysIn: the world server's KEYS list has arrived on this link. SEND: a world or player row (awaited). HOLD: the hearer
// is this game's own player or a slot whose key the KEYS push can still bring - held (the line refused as undecided, the engine's mark
// on it) and recorded again at the next safe point. LEAVE: no player heard it (this game's own 'N' row lives only in memory), or a
// hearer / speaker that cannot be known - the engine's mark stays on the line (single-player behaviour in this game: a save keeps it).
enum { kRoadSend = 1, kRoadHoldKeys = 2, kRoadLeave = 3 };
inline int UnsentRoad(int rec, int hear, int keysIn)
{
    if (rec == kRecWorld || rec == kRecPlayer) return kRoadSend;
    if (rec == kRecKeyUnknown && (hear == kHearMine || (hear == kHearSlot && keysIn == 0))) return kRoadHoldKeys;
    return kRoadLeave;
}
// AN ANSWER COVERS A WAITING ROW (fold 5, re-check N1). The wire carries no request id, only the world's row hours: a once-only row is
// covered by any row the world holds (first writer: it never changes); a repeatable row only by a world row at least as new as the
// hours it was sent with (less a slack for this game's copy of the world clock lagging the world server's) - so an older answer of a
// line marked again leaves the newer mark waiting for its own answer.
const double kAnswerSlackHours = 0.25;
inline int AnswerCovers(int kind, double answerHours, double sentHours, int onceOnly)
{
    if (RowConfirms(kind, answerHours) == 0) return 0;
    if (onceOnly != 0) return 1;
    return answerHours >= sentHours - kAnswerSlackHours ? 1 : 0;
}

// THE WORLD THE PER-WORLD CACHES ARE OF (re-check item 4). A stamp is the world's name, 0x1f, its id (townrefill::WorldStamp; "" = the
// id not known). last: the stamp kept (only a known id replaces a kept known id); now: this pass's. An id not known after a known one
// is UNKNOWN - neither the same world nor another: nothing cleared, nothing carried, the kept stamp not overwritten - so world A, then
// no id, then world B is judged against A. An id learnt (no id kept, the same name) is the same world; another name is another world.
enum { kWorldChanged = 0, kWorldSame = 1, kWorldUnknown = 2 };
inline int WorldStep(const std::string& last, const std::string& now)
{
    const size_t b = now.find('\x1f');
    if (b == std::string::npos) return kWorldUnknown;
    const size_t a = last.find('\x1f');
    if (a == std::string::npos) return kWorldChanged;   /* the first world seen */
    if (last.compare(0, a, now, 0, b) != 0) return kWorldChanged;
    const std::string ia = last.substr(a + 1), ib = now.substr(b + 1);
    if (ib.empty()) return ia.empty() ? kWorldSame : kWorldUnknown;
    return (ia.empty() || ia == ib) ? kWorldSame : kWorldChanged;
}

// THE CARRY'S SOURCE (review 2; re-check item 1): armSave - a world or area file was read (the loaded save's marks, on the save's own
// clock); armPlay - the mod began taking marks again (PlayArmOnActive): marks left on the lines while it was not, which are play on top
// of the save this game loaded since (before the mod first linked in this game, or after a load while unlinked), on that save's clock
// before the join jump - so a pending save pass decides them with the save's marks, and they share its join-jump shift. Play's marks
// while the mod takes them (linked, or unlinked in the same game - MarkTaken) never reach a pass. saveThisWorld: the save the load gate
// let in is a keyed save of this world (store.cpp StoreLoadedSaveWorld, SameWorld). A save of another world (decision 59 lets its game
// in) or a single-player save - and play on top of it - carries nothing: its marks are set back and counted.
enum { kCarryNo = 0, kCarrySave = 1, kCarryPlay = 2 };
inline int CarryDecide(int armSave, int armPlay, int saveThisWorld)
{
    if (armSave != 0) return saveThisWorld == 1 ? kCarrySave : kCarryNo;
    return armPlay != 0 ? kCarryPlay : kCarryNo;
}
// the engine clock a carried mark is measured against: a save's mark is on the save's own clock, so this world epoch's join jump
// (store.cpp StoreJoinShiftHours, 0 until it lands) is taken back off this game's clock now; play's marks are on the clock now
inline double CarryLocalNow(int how, double localNow, double joinShift)
{
    if (how != kCarrySave || !(joinShift == joinShift)) return localNow;
    return localNow - joinShift;
}

// THE STAMP (the world server): its own world clock when it has one, else the sender's time (-1 = neither: not taken)
inline double StampHours(double serverHours, double sentHours)
{
    if (HoursOk(serverHours)) return serverHours;
    return HoursOk(sentHours) ? sentHours : -1.0;
}

// The merge. 1 = the table changed, 0 = nothing to do, -1 = refused (a bad row or kind, or a NEW row while the table is full).
// CHANGE (the world server): taken when no row is held or it is later than the row (newest said wins). ROWS / ECHO / REFUSED (a
// game's copy): the world server's row replaces what is held.
inline int Merge(Table* t, const std::string& line, const std::string& scope, double hours, int kind)
{
    if (t == 0 || !RowOk(line, scope, hours) || !KindOk(kind) || kind == kChangeIf || kind == kSeed || kind == kKeys) return -1;
    const std::string k = Key(line, scope);
    Table::iterator it = t->find(k);
    if (it == t->end())
    {
        if (t->size() >= kMaxTable) return -1;
        (*t)[k] = hours;
        return 1;
    }
    if (kind == kChange && hours <= it->second) return 0;
    if (it->second == hours) return 0;
    it->second = hours;
    return 1;
}
// CHANGE_IF (a once-only line's 'said') and SEED (a carried mark): taken only while the table holds no row of it - the first
// 'said' wins. -2 = refused.
inline int MergeIf(Table* t, const std::string& line, const std::string& scope, double hours)
{
    if (t == 0 || !RowOk(line, scope, hours)) return -1;
    if (t->find(Key(line, scope)) != t->end()) return -2;
    return Merge(t, line, scope, hours, kChange);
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
        if (!RowOkAs(kind, w.line, w.scope, w.hours)) return false;
        PutU32(&b, (unsigned)w.line.size()); b.insert(b.end(), w.line.begin(), w.line.end());
        PutU32(&b, (unsigned)w.scope.size()); b.insert(b.end(), w.scope.begin(), w.scope.end());
        char h[8]; std::memcpy(h, &w.hours, 8); b.insert(b.end(), h, h + 8);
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
            if (len == 0 || len > (s == 0 ? kMaxLine : kMaxScope) || n - at < (size_t)len) return 0;
            (s == 0 ? w.line : w.scope).assign(p + at, len); at += len;
        }
        if (n - at < 8) return 0;
        std::memcpy(&w.hours, p + at, 8); at += 8;
        if (!RowOkAs(k, w.line, w.scope, w.hours)) return 0;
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
inline std::string Line(const std::string& line, const std::string& scope, double hours)
{
    char b[48]; _snprintf(b, 47, "%.4f", hours); b[47] = 0;
    return "v1\t" + line + "\t" + scope + "\t" + b + "\n";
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
    if (f.size() != 3 || f[2].empty() || f[2].size() > 24) return 0;
    char* end = 0;
    const double h = std::strtod(f[2].c_str(), &end);
    if (end == 0 || *end != 0) return 0;
    return Merge(t, f[0], f[1], h, kChange) >= 0 ? 1 : 0;
}

// THE KEPT ROWS (the game): 'said' rows recorded while the world-server link was down, sent when it is up - the newest per row;
// world = the world they were made in (store.cpp StoreWorldStamp): rows of another world are dropped, never sent into this one.
const unsigned kMaxPending = 4096;
struct PendingBook
{
    struct P { WireRow row; int ifOnce; };   /* ifOnce: 1 CHANGE_IF, 2 SEED, 0 CHANGE */
    std::map<std::string, P> rows;
    std::string world;
    /* 1 kept, 0 not (the book holds kMaxPending other rows) */
    int Add(const WireRow& r, int ifOnce)
    {
        const std::string k = Key(r.line, r.scope);
        std::map<std::string, P>::iterator it = rows.find(k);
        if (it != rows.end())
        {   /* review 2 (L5): a live mark (CHANGE / CHANGE_IF) replaces a kept carried SEED's kind - the newer time is not refused first-writer */
            if (it->second.ifOnce == 2 && ifOnce != 2) it->second.ifOnce = ifOnce;
            if (r.hours > it->second.row.hours) it->second.row = r;
            return 1;
        }
        if (rows.size() >= kMaxPending) return 0;
        P p; p.row = r; p.ifOnce = ifOnce;
        rows[k] = p;
        return 1;
    }
    size_t KeepIf(int sameWorld) { if (sameWorld != 0) return 0; const size_t n = rows.size(); rows.clear(); world.clear(); return n; }
    /* fold 5 (re-check M2): rows the full book could not take, moved in oldest first while there is room. Returns how many moved */
    size_t TakeFrom(std::vector<P>* over)
    {
        size_t n = 0;
        while (n < over->size() && Add((*over)[n].row, (*over)[n].ifOnce) == 1) ++n;
        over->erase(over->begin(), over->begin() + (std::ptrdiff_t)n);
        return n;
    }
    void Clear() { rows.clear(); world.clear(); }
};

// THE LEFT BOOK (fold 6, re-check 2026-12-05 MED a / b): a mark this game LEFT on its line with no world row - no player heard it
// (this game's own 'N' row), a hearer whose player can never be known, or a row the world server answered 'no row' for (its player
// left the server) - is written down, with its world, in this game's own per-world data folder (dlgsaid.cpp LeftBookPath), so that
// after a relaunch the load pass reads WHO the mark belongs to from that record and leaves it on its line - never carried as this
// player's row from the bare mark. A mark the book does not name is a save's mark of this player (the carry, as before).
const size_t kLeftBookCap = 65536;
typedef std::multimap<std::string, double> LeftBook;   /* line -> a mark left on it (the engine's own world time, as the save keeps it) */
// one book row as text: "L1<tab>world<tab>line<tab>hours<newline>" ("" = not writable: a tab or newline in a field, or bad hours).
// %.17g: the double comes back bit for bit
inline std::string LeftRowText(const std::string& world, const std::string& line, double hours)
{
    if (world.empty() || !LineOk(line) || !HoursOk(hours)) return std::string();
    for (size_t i = 0; i < world.size(); ++i) if (world[i] == '\t' || world[i] == '\n' || world[i] == '\r') return std::string();
    char h[40];
    std::sprintf(h, "%.17g", hours);
    return "L1\t" + world + "\t" + line + "\t" + h + "\n";
}
// one book row read back (text without its newline; a trailing '\r' is taken off). 1 = read, 0 = not a row (skipped)
inline int LeftRowParse(std::string text, std::string* world, std::string* line, double* hours)
{
    if (!text.empty() && text[text.size() - 1] == '\r') text.erase(text.size() - 1);
    if (text.compare(0, 3, "L1\t") != 0) return 0;
    const size_t a = text.find('\t', 3);
    if (a == std::string::npos) return 0;
    const size_t b = text.find('\t', a + 1);
    if (b == std::string::npos || text.find('\t', b + 1) != std::string::npos) return 0;
    const std::string w = text.substr(3, a - 3), l = text.substr(a + 1, b - a - 1), n = text.substr(b + 1);
    if (w.empty() || !LineOk(l) || n.empty()) return 0;
    char* end = 0;
    const double h = std::strtod(n.c_str(), &end);
    if (end == 0 || *end != '\0' || !HoursOk(h)) return 0;
    *world = w; *line = l; *hours = h;
    return 1;
}
// the line still holds the mark the book names: the same engine time (a save that kept it as a float still matches - a relative
// slack of 1e-6, far under any two marks of one line)
inline int LeftMarkSame(double markNow, double markLeft)
{
    if (!LineMarked(markNow) || !HoursOk(markNow) || !HoursOk(markLeft)) return 0;
    const double d = markNow > markLeft ? markNow - markLeft : markLeft - markNow;
    return d <= markLeft * 1.0e-6 + 1.0e-9 ? 1 : 0;
}
inline int LeftHas(const LeftBook& b, const std::string& line, double markNow)
{
    if (line.empty()) return 0;
    const std::pair<LeftBook::const_iterator, LeftBook::const_iterator> r = b.equal_range(line);
    for (LeftBook::const_iterator i = r.first; i != r.second; ++i) if (LeftMarkSame(markNow, i->second) == 1) return 1;
    return 0;
}
// 1 = taken into the book (0 = already there, or the book full)
inline int LeftAdd(LeftBook* b, const std::string& line, double mark)
{
    if (b == 0 || line.empty() || !HoursOk(mark) || b->size() >= kLeftBookCap) return 0;
    const std::pair<LeftBook::iterator, LeftBook::iterator> r = b->equal_range(line);
    for (LeftBook::iterator i = r.first; i != r.second; ++i) if (i->second == mark) return 0;
    b->insert(std::make_pair(line, mark));
    return 1;
}
// A MARK THE LOAD PASS FOUND (fold 6): not this world's source - set back (counted); the book names it as left - it stays on its line
// (this game's own, as single player: the engine refuses it here, a save keeps it); otherwise a save's mark of this player - carried
enum { kFoundReset = 0, kFoundCarry = 1, kFoundLeft = 2 };
inline int FoundRoad(int how, int inLeftBook)
{
    if (how == kCarryNo) return kFoundReset;
    return inLeftBook != 0 ? kFoundLeft : kFoundCarry;
}
// the bits of a double (the mark's compare-and-swap, dlgsaid.cpp RestorePod)
inline long long DoubleBits(double d) { long long b = 0; std::memcpy(&b, &d, sizeof(b)); return b; }

}   // namespace dlgsd

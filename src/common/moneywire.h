// moneywire.h - T-810: PLAYERS GIVE EACH OTHER MONEY (owner decisions 858 and 861). Pure: no disk, no clock, no engine; the
// game plugin (money.cpp, store.cpp, playerstab.cpp), the world server (store_main.cpp) and the offline suite compile it.
//
// THE ROAD, every step on disk before the next:
//   1. The sender's SEND takes the money with the game's own take call (refused when short) and writes the new balance AND an
//      outbox row {transfer number, receiver slot, amount} in ONE own record (pp.money, the record format below). Only when that
//      write is on disk is MONEY_SEND sent; every outbox row not yet acknowledged is sent again on every new world-server link,
//      and a row leaves the outbox only on MONEY_SENT_OK (or, refunded, on a final MONEY_REFUSE).
//   2. The world server records each transfer by (sender, transfer number) in money.txt (written through to the disk) and puts
//      it in the receiver's inbox under the receiver's next inbox number; a transfer number it has seen is acknowledged and not
//      recorded twice. The inbox goes to the receiver's game at its WELCOME and whenever a row lands while it is connected.
//   3. The receiver adds the money once its own records restore has run, writes the balance together with "the highest inbox
//      number applied" in ONE own record, and only when that write is on disk sends MONEY_APPLIED; an inbox number at or below
//      the applied one is not added again. The world server drops inbox rows only up to the number MONEY_APPLIED names.
// Transfer and inbox numbers are (seconds since 1970 << 16) or the next number after the last one, whichever is larger
// (NextNumber): they keep rising even when the file or record that held the last one is lost.
// THE LOAD: the ledger always comes from the same write as the balance (LedgerFrom) - the pp.money record the restore laid the
// balance from, or, when the balance is the save's, the save's own ledger (multiplayer.ledger, SaveLedgerText), taken at the save
// request while no money can move (the game moves none from a save's request until it lands); neither there: the newest pp.money.
#pragma once

#include <string>
#include <vector>
#include <map>
#include <set>
#include <utility>
#include <sstream>
#include <cstring>

namespace moneyw {

/* ---- message numbers and the world-server protocol (store_main.cpp and store.cpp check these at compile time) ---- */
const unsigned kProtocol = 232;       /* 232: the mod list ends with its mod files' checksums in full, and MOD_WHOLE (119) carries those that were not ready at the greeting (playermods.h). 231 (0.5.2): T-1724 (one base, one outpost for a faction) - an outpost row of the SHOW carries the outpost it stands in for (baseshow.h ShowRow into). 230 (unreleased): WORLD_SAVE (118, worldsave.h) and the WELCOME's word that the world went back (storelink.h kWelcomeWentBack). 229 (0.5.2; 228 = a copy of 0.5.2 taken back before its release, refused): the shell of a squad's set may carry the home camp's own list key (ownrec.h kRecHomeCampKey) - a world server or game of 227 refuses such a shell. 227 (0.5.0): the shell of a squad's set may carry the squad record's home town, slave block and stolen marks' owners (ownrec.h RecKnownFields) - a world server or game of 226 refuses such a shell, so the pair SHIPS TOGETHER. 226 (unreleased, SHIPS TOGETHER; renumber if another branch merges first): T-965 - a player's box record's ledger may end with the counter's sale total (boxrec.h kBlFlagSale: what the NPC purchases its area's writer made for its away owner earned), BOX_REFUSE has reason 17 (a total lower than the stored one), and MONEY_DELIVER's sender slots 0xFFFFFFFE / 0xFFFFFFFD / 0xFFFFFFFC name the receiver's own shops (moneywire.h) - a world server or game of 225 refuses such a record and reads such money as a player's gift, so the pair SHIPS TOGETHER. 225 (unreleased, SHIPS TOGETHER; renumber if another branch merges first; 224 is T-1459's, merged: a piece record's header flag 8 kPrFlagHandOff, piecerec.h): T-1460 - PLAYER_GONE ends with u8 flags (peergone.h kPlayerGoneBytes 9, kPgFlagMissed: a row of the snapshot of every player gone now that the world server sends a game at each admission - store_main.cpp GoneSnapshotSend), so a game that was away when a player left runs every effect of that leave - a world server or game of 223 reads such a PLAYER_GONE as malformed, so the pair SHIPS TOGETHER. 223 (unreleased): T-1440 - a TOWN row and a SHOW row end with f32 the outpost's radius as its owner's game reads it with the town's own getter (townkeep.h TownRow.radius, baseshow.h ShowRow.radius; -1 = not said), so every other game's keep-away for wandering groups measures a teammate's outpost with the radius its owner's game holds - a world server or game of 222 refuses such a row as unreadable, so the pair SHIPS TOGETHER. 222 (unreleased): T-1558 - a crafting bench's craft part may end with craft flag 16 and the bench's smith (piecerec.h PieceLive.craftSmith: the uid of the character the bench's smith hand names on the game that runs it, 0 = none), so every other game's crafting window shows the same smith, material costs, predicted result and critical-success chance - a world server or game of 221 refuses such a piece or building record as unreadable, so the pair SHIPS TOGETHER. 221 (unreleased): T-1579 - a game-data id (an item's own id and its maker's, material's and colour's) is carried up to gameid.h kGameIdMax (255) characters in a pack record's and a ground record's rows (bagwire.h kBagMaxSid, was 95) and in a TRADE offer's rows (tradewire.h kMaxKey, was 95) - a world server or game of 220 refuses such a record or offer as unreadable, so the pair SHIPS TOGETHER. 220 (unreleased): T-1587 - a crafting bench's craft part may end with craft flag 8 and its finish count (piecerec.h PieceLive.craftCount), and a box record's ledger may end with ledger flag 2, the box's craft finish count and the finished order's product (boxrec.h kBlFlagCraft): the box write that carries the made item raises the count, the bench's list is written only once the box's stored record holds it, and the next runner removes the finished order from the list's head when the stored box's count is above the stored list's - a world server or game of 219 refuses such a piece, building or box record as unreadable, so the pair SHIPS TOGETHER. 219 (unreleased): T-1587 - spots.<sx>.<sy> records (src/common/spotrec.h: an area's item spots - each changed spot's item or its refill time on the world server's clock - written only by the area's holder at the stored generation + 1, laid by every game before each spot update) - a world server of 218 would keep one as a squad's record and a game of 218 never lays one, so the pair SHIPS TOGETHER. 218 (unreleased): T-1587 - a map item's gone row never ages out (groundrec.h kGrMaxGone is a hard bound that refuses, never drops); a ground record is format 5 (a flags word after every gone row's stamp, kGrGoneSpot); GROUND_GONE (114) up carries a game's gone row, which the world server folds into the stored record at once, and every taken ground write carries the stored gone rows it lacks - a world server of 217 refuses a format-5 record and drops 114, so the pair SHIPS TOGETHER. 217 (unreleased): T-1552 (owner 2108) - QUIT_BYE (113) up: a game quitting on purpose says so as the last message on its link (peergone.h) and the world server sends that player's PLAYER_GONE and SLOT GONE at once instead of after the 10 s hold a dropped link keeps - a world server of 216 logs it as an unknown message and holds the news as before, so the pair SHIPS TOGETHER. 216 (unreleased): T-1587 (F2577) - the AREAMAP ends with an away trailer (areaaway.h: each area the world server keeps, within the reconnect window, for a game whose link dropped with it open) and a ground record may carry header flag 4 kGrFlagClosed (set only by the world server: that generation's made-in-play rows are not built) - a game of 215 reads no away area and refuses a marked ground record as unreadable, so the pair SHIPS TOGETHER. 215 (unreleased): T-1578 - the STORE_HELLO's tail ends with this game's mod version (joinstage.h HelloTail modMajor / modMinor / modPatch) and the world server refuses a game whose mod version is not its own (modversion.h) with REFUSE reason 17 kRefuseModVersion carrying both versions (storelink.h) - a world server of 214 reads no version and a game of 214 sends none, so the pair SHIPS TOGETHER. 214 (unreleased): T-1578 group D - an OWNREC PUT carries the receipt it was made from (ownrecwire.h JudgeBase), a squad RECORD the stored seq it was made from and every RECORD_GONE ends with its base trailer (townrefill.h AppendGoneBase); the world server compares and sets on them; a writer grant (SQUAD_WRITER) ends with the world server's version of the record (squadwriterreg.h WriterReply seq), and the granted game holds its writes of the squad until it has that version - a world server of 213 misreads the longer PUT and a game of 213 sends squad writes and deletes with no base, so the pair SHIPS TOGETHER (213 on its branch until main's T-1587 rule 12 took it). 213 (unreleased): T-1587 rule 12 (F2567 designs A + B) - a ground record may carry header flag 2 kGrFlagCapped (an area over 1024 items is written capped, made-in-play rows first) and a listed made-in-play row is rebuilt at load unless a gone entry names it (the holder's area-close write leaves made rows out when no other game has the area) - a world server of 212 refuses a capped record and a game of 212 would not rebuild a dropped item the world server lists, so the pair SHIPS TOGETHER. 212 (unreleased): T-1586 - LEASE_PLAN (111) up carries a game's taker plan, LEASE_PLAN_OK (112) down confirms it and PLAYER_GONE carries the plan the world server held (src/common/leaseplan.h) - a world server of 210 refuses LEASE_PLAN and a game of 210 misreads the longer PLAYER_GONE, so the pair SHIPS TOGETHER. 211 (unreleased): T-1552 - a squad take may carry basis 3, the ask 'am I still the registered writer?' (granted only to the registered writer, never a take-over) - a world server of 210 refuses it as malformed, so the pair SHIPS TOGETHER. 210 (unreleased): T-1580 (F2548 design A) - a pp.faction record of tag om3i carries this player's rank in each faction, a pp.map record of tag om3e each town's recently-discovered mark, and a TOWNS / SHOW outpost row its open-to-public mark (player-towns.txt and kept-towns.txt format 6) - a world server of 209 or older refuses an om3i / om3e record and misreads a TOWNS or SHOW row of 210, so the pair SHIPS TOGETHER (209 is effort/t1578j's on its branch; whichever merges second renumbers). 209 (unreleased): T-1578 - fallen rows carry the death's own-record write number, which a world server of 208 would refuse, so the pair SHIPS TOGETHER. 208 (unreleased): the world server's record list carries each record's version, which a game of 207 would misread, so the pair SHIPS TOGETHER. 207 (unreleased): a world server of 206 would keep a townprice record as a squad's record, so the pair SHIPS TOGETHER. 206 (unreleased): T-1590 piece 2 - a raid roller record's write is taken from its owner's own game too (its engine's roll; raidrollrec.h RaidRollJudgeWrite) and TOWN_BAR rows carry generation, writer and area square under the holder-only, stored generation + 1 rule (barwire.h BarJudgeWrite; town_bars.txt line v2) - a world server of 205 or older reads a 206 TOWN_BAR row as malformed and refuses the owner's raid roller write, so the pair SHIPS TOGETHER (204 on its branch until main's T-1552g F2534 took 205; renumber if another branch merges first). 205 (unreleased): T-1552g (F2534) - a squad set keeps listed the people its writer has no body for (sent with no person; the world server keeps their parts) and the world server refuses a set that drops a listed person no other stored record lists with no gone reason (its writer is sent the stored record) - a world server of 204 or older would orphan them, so the pair SHIPS TOGETHER (203 became main's T-1590 piece 1 below when main merged in; 204 was effort/t1590b's on its branch, now 206 above; renumber if another branch merges first). 203 (unreleased): T-1590 piece 1 - townpop.<sx>.<sy>.<sid> records (src/common/townpop.h: one town's or nest's population targets and caps, dead / started marks, hour of death and artifacts-handed-out mark, written only by the holder of the town's area at the stored generation + 1) and BOX_REFUSE reason 16 kBrRefuseNotNext - a world server of 200 would keep one as a squad's record, so the pair SHIPS TOGETHER (202 became main's T-1575 F2495 below when main merged in; 201 became main's T-1580 piece 2 below when main merged in; renumber if another branch merges first). 202 (unreleased): T-1575 F2495 - a squad record's members' list names each person by serial, type and index ("<serial>.<type>.<index>=<uid>"; the old "<serial>.<type>=<uid>" still reads) - a game or world server of 201 or older does not read the new list (no uid kept from it), so the pair SHIPS TOGETHER (194 on its branch until main's T-1557 took it; 199 on its branch until main's T-1533 design C took 200; 201 on its branch until main's T-1580 piece 2 took it; renumber if another branch merges first). 201 (unreleased): T-1580 piece 2 - pp.faction 'om3h' carries the player faction's met factions and global trust; ships with its world server (was: 200 - T-1533 design C - box records without the mod's own size limits, BOX_STALE, the reset's seq rule; ships with its world server (197 on its branch; 199 is effort/t1575b's on its branch; renumber if another branch merges first); 198 (unreleased): T-1580 piece 9 - the own record pp.settings (the player's AI options, formation and camera; settingsrec.h; ownrecwire.h IsTravelKey / ContentReadable): a world server of 197 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (196 - 197 are effort/t1533i's on its unmerged branch, skipped; renumber if another branch merges first). 196 (unreleased): T-1533 O5 / O6 - a KEPT row carries up to 1024 box items (512 before) and a box record up to 31 MiB (256 KB before); a world server or game of 192 or older refuses either, so the pair SHIPS TOGETHER (193, 194 and 195 are effort/t1575b's, t1557a's and t1580a's on their branches; renumber if one merges first; 194 and 195 became main's T-1557 and T-1580 below when main merged in); 195 (unreleased): T-1580 piece 1 - the own record pp.outposts (the outposts this player has found; ownrecwire.h IsTravelKey / ContentReadable): a world server of 194 or older refuses its PUT as an unknown key, so the pair SHIPS TOGETHER (193 - 194 are other unreleased branches' numbers; renumber if another branch merges first; 194 became main's T-1557 below when main merged in). 194 (unreleased): T-1557 fold D1 - the slave block's format 2 ('v2;', slaveblock.h): each slave's owner squad world id rides beside its owner key (format 1 still read) - an older game refuses a format-2 block whole and would never restore an owner, so the pair SHIPS TOGETHER. (190 on its branch; 193 is held by the open branch t1575b). T-1557 also: a slave's owner rides its squad record's slave block under a key every game shares (189, before that 187, on its branch; never released). 192 (unreleased): T-1533 D1 ground item ids - UID_BLOCK kinds 6-9 grant each seat's ground id blocks (ground_seats.txt) and a ground record is format 4 (an id column after every row's and gone row's name); 191 (unreleased): T-1516 design B - DLG_SAID 108 and the said table dlgsaid.txt; a world server of 190 or older drops DLG_SAID and a game of 190 or older neither sends it nor refuses lines by it, so the pair SHIPS TOGETHER (189 is effort/t1575a's and 190 effort/t1557a's on their branches; renumber if another branch merges first). 190 is held by other open branches (t1575b, t1557a); 189 (unreleased): T-1575 the box record's town stamp. 188 (unreleased): T-1555 queued campaigns (raid campaign record format 3, a waiting phase). 187 (unreleased): raid campaign target key. 186 (unreleased): T-1554 town machines' live values in the building record (184 on its branch before T-1547 merged). 185 (unreleased): T-1555 raid campaign records. 184 (unreleased): T-1547 the loading keep (was 183 on its branch before T-1553 merged); the world-server protocol that carries the five (99 when T-810 added them; 100 since T-811's SHOW 78; 101 since TOWNS SHOW KEYS) */





const unsigned kMsgSend = 73;         /* game -> server: {u64 transfer, u32 receiver slot, i32 amount} */
const unsigned kMsgSentOk = 74;       /* server -> sender: {u64 transfer} - recorded (or already recorded) */
const unsigned kMsgDeliver = 75;      /* server -> receiver: {u64 inbox number, u32 sender slot (0xFFFFFFFF unknown), i32 amount} */
const unsigned kMsgApplied = 76;      /* receiver -> server: {u64 the highest inbox number applied and on disk} */
const unsigned kMsgRefuse = 77;       /* server -> sender: {u64 transfer, u32 reason} - not recorded */

enum Refusal { kRefuseNone = 0, kRefuseNoPlayer = 1, kRefuseSelf = 2, kRefuseAmount = 3, kRefuseNotSaved = 4 };
/* a final refusal gives the money back to the sender; not-saved (money.txt could not be written) keeps the row, which is sent
   again at the next link */
inline bool RefuseFinal(unsigned why) { return why != (unsigned)kRefuseNotSaved; }
inline const char* RefuseName(unsigned why)
{
    switch (why)
    {
    case kRefuseNoPlayer: return "no-such-player";
    case kRefuseSelf:     return "self";
    case kRefuseAmount:   return "amount";
    case kRefuseNotSaved: return "not-saved";
    default:              return "?";
    }
}

/* ---- numbers ---- */
inline unsigned long long NextNumber(unsigned long long stored, unsigned long long nowSec)
{
    const unsigned long long t = (nowSec & 0x0000FFFFFFFFFFFFULL) << 16;
    return stored > t ? stored : t;
}

/* ---- the wire: little-endian, fixed sizes ---- */
inline void PutU32(std::vector<char>* v, unsigned x) { for (int i = 0; i < 4; ++i) v->push_back((char)((x >> (8 * i)) & 0xFFu)); }
inline void PutU64(std::vector<char>* v, unsigned long long x) { PutU32(v, (unsigned)(x & 0xFFFFFFFFULL)); PutU32(v, (unsigned)(x >> 32)); }
struct Cur { const unsigned char* p; size_t n; size_t at; bool bad; };
inline Cur CurOf(const void* p, size_t n) { Cur c; c.p = (const unsigned char*)p; c.n = p ? n : 0; c.at = 0; c.bad = false; return c; }
inline unsigned GetU32(Cur* c)
{
    if (c->bad || c->at > c->n || c->n - c->at < 4) { c->bad = true; return 0; }
    unsigned x = 0;
    for (int i = 0; i < 4; ++i) x |= (unsigned)c->p[c->at + (size_t)i] << (8 * i);
    c->at += 4;
    return x;
}
inline unsigned long long GetU64(Cur* c) { const unsigned lo = GetU32(c); const unsigned hi = GetU32(c); return ((unsigned long long)hi << 32) | lo; }
inline bool CurEnd(const Cur& c) { return !c.bad && c.at == c.n; }

struct Send { unsigned long long transfer; unsigned toSlot; int amount; Send() : transfer(0), toSlot(0), amount(0) {} };
inline void EncodeSend(std::vector<char>* b, const Send& s) { b->clear(); PutU64(b, s.transfer); PutU32(b, s.toSlot); PutU32(b, (unsigned)s.amount); }
inline bool DecodeSend(const void* p, size_t n, Send* s)
{
    Cur c = CurOf(p, n); Send o;
    o.transfer = GetU64(&c); o.toSlot = GetU32(&c); o.amount = (int)GetU32(&c);
    if (!CurEnd(c)) return false;
    *s = o; return true;
}
inline void EncodeU64(std::vector<char>* b, unsigned long long x) { b->clear(); PutU64(b, x); }   /* SENT_OK {transfer}, APPLIED {upTo} */
inline bool DecodeU64(const void* p, size_t n, unsigned long long* x)
{
    Cur c = CurOf(p, n);
    const unsigned long long v = GetU64(&c);
    if (!CurEnd(c)) return false;
    *x = v; return true;
}
/* T-965 (owner decisions 2132 / 2174 / 2175): the sender slots of a delivery that is what the receiver's own shops earned while the
   player was out of the world - no player's gift. kShopSlot: more of it follows in this push; kShopSlotLast: the last of it, so the
   game says the one line for all (ShopsLine). kShopSlotLive: what the shops earned while the player was in the world, away from the
   town - added with no line, as a sale the player's own game makes */
const unsigned kShopSlot = 0xFFFFFFFEu, kShopSlotLast = 0xFFFFFFFDu, kShopSlotLive = 0xFFFFFFFCu;
inline bool IsShopSlot(unsigned fromSlot) { return fromSlot == kShopSlot || fromSlot == kShopSlotLast; }
struct Deliver { unsigned long long inbox; unsigned fromSlot; int amount; Deliver() : inbox(0), fromSlot(0xFFFFFFFFu), amount(0) {} };
inline void EncodeDeliver(std::vector<char>* b, const Deliver& d) { b->clear(); PutU64(b, d.inbox); PutU32(b, d.fromSlot); PutU32(b, (unsigned)d.amount); }
inline bool DecodeDeliver(const void* p, size_t n, Deliver* d)
{
    Cur c = CurOf(p, n); Deliver o;
    o.inbox = GetU64(&c); o.fromSlot = GetU32(&c); o.amount = (int)GetU32(&c);
    if (!CurEnd(c) || o.amount <= 0 || o.inbox == 0) return false;
    *d = o; return true;
}
struct RefuseMsg { unsigned long long transfer; unsigned why; RefuseMsg() : transfer(0), why(0) {} };
inline void EncodeRefuse(std::vector<char>* b, const RefuseMsg& r) { b->clear(); PutU64(b, r.transfer); PutU32(b, r.why); }
inline bool DecodeRefuse(const void* p, size_t n, RefuseMsg* r)
{
    Cur c = CurOf(p, n); RefuseMsg o;
    o.transfer = GetU64(&c); o.why = GetU32(&c);
    if (!CurEnd(c)) return false;
    *r = o; return true;
}

/* ---- the amount the player types ---- */
enum Amount { kAmtOk = 0, kAmtEmpty = 1, kAmtNotDigits = 2, kAmtZero = 3, kAmtTooMuch = 4 };
const size_t kAmountDigitsMax = 10;   /* the box takes at most this many digits */
/* digits only, at most kAmountDigitsMax of them: what the box keeps of what was typed */
inline std::string DigitsOnly(const std::string& s)
{
    std::string o;
    for (size_t i = 0; i < s.size() && o.size() < kAmountDigitsMax; ++i) if (s[i] >= '0' && s[i] <= '9') o += s[i];
    return o;
}
/* kAmtOk with *out the amount (1..have); no limit beyond what the player has (owner 861) */
inline int ParseAmount(const std::string& s, int have, int* out)
{
    *out = 0;
    if (s.empty()) return kAmtEmpty;
    long long v = 0;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] < '0' || s[i] > '9') return kAmtNotDigits;
        if (v <= 2147483647LL) v = v * 10 + (s[i] - '0');
    }
    if (v == 0) return kAmtZero;
    if (v > 2147483647LL || v > (long long)(have < 0 ? 0 : have)) return kAmtTooMuch;
    *out = (int)v;
    return kAmtOk;
}

/* ---- T-478 (owner 1447 b) TEST-ONLY: the command-file lever `money [<amount>]` (money.cpp MoneyTestCommand) ----
   kLeverShow: nothing after the verb - the money is printed; kLeverSet: *amount 0..kLeverMax; kLeverBad: anything else. */
enum TestLever { kLeverBad = -1, kLeverShow = 0, kLeverSet = 1 };
const long long kLeverMax = 2000000000LL;
inline int TestLeverParse(const std::string& args, int* amount)
{
    *amount = 0;
    size_t b = 0, e = args.size();
    while (b < e && (args[b] == ' ' || args[b] == '\t')) ++b;
    while (e > b && (args[e - 1] == ' ' || args[e - 1] == '\t' || args[e - 1] == '\r' || args[e - 1] == '\n')) --e;
    if (b == e) return kLeverShow;
    long long v = 0;
    for (size_t i = b; i < e; ++i)
    {
        if (args[i] < '0' || args[i] > '9') return kLeverBad;
        if (v <= kLeverMax) v = v * 10 + (args[i] - '0');
    }
    if (v > kLeverMax) return kLeverBad;
    *amount = (int)v;
    return kLeverSet;
}
/* the lever's one line, read back from the purse before and after */
inline std::string TestLeverLine(long long before, long long after)
{
    std::ostringstream o; o << "[TEST] money before=" << before << " after=" << after;
    return o.str();
}

/* ---- the words (owner 861: the box and the two chat lines exactly as approved; the refusal hints and the line for money that
   comes back are the builder's proposals) ---- */
/* money as Kenshi's money bar writes it: c.12,500 (the same as fallentab.h Money and panelstatus.h OptMoneyText) */
inline std::string Cats(long long v)
{
    std::ostringstream o; o << (v < 0 ? 0LL : v);
    const std::string d = o.str();
    std::string r;
    for (size_t i = 0; i < d.size(); ++i) { if (i > 0 && (d.size() - i) % 3 == 0) r += ','; r += d[i]; }
    return "c." + r;
}
inline const char* GiveWord()    { return "GIVE MONEY"; }   /* the PLAYERS tab's button and the box's title */
inline const char* CancelWord()  { return "CANCEL"; }
inline const char* SendWord()    { return "SEND"; }
inline const char* AmountWord()  { return "Amount:"; }
inline const char* DigitsHint()  { return "(digits only)"; }
inline std::string BoxText(const std::string& name, int have) { return "Send money to " + name + ". You have " + Cats(have) + "."; }
inline std::string SentLine(const std::string& name, int amount) { return "You sent " + name + " " + Cats(amount); }
inline std::string GotLine(const std::string& name, int amount)  { return name + " sent you " + Cats(amount); }
inline std::string BackLine(const std::string& name, int amount) { return "Your " + Cats(amount) + " to " + name + " came back."; }
inline std::string ShopsLine(long long sum) { return "Your shops earned " + Cats(sum) + " while you were away."; }   /* T-965: once at a join, for all of it */
/* the box's hint after a refused SEND: 0 = an amount problem (ParseAmount's code in `amt`), 1 = this game cannot send now */
inline const char* RefusedHint(int notNow, int amt)
{
    if (notNow) return "Can't send right now.";
    return amt == kAmtTooMuch ? "You don't have that much." : "Type an amount.";
}
/* every line the box's hint can hold (the box measures them all for its layout); 0 past the last */
inline const char* HintWords(int i)
{
    switch (i)
    {
    case 0:  return DigitsHint();
    case 1:  return RefusedHint(1, kAmtOk);
    case 2:  return RefusedHint(0, kAmtTooMuch);
    case 3:  return RefusedHint(0, kAmtEmpty);
    default: return 0;
    }
}
/* THE HINT'S PLACE in the GIVE MONEY box. W = the box's client width, the text starts at textLeft, the amount box ends at
   editRight, the amount row's top is rowY and its line height lh; need = the widest hint line's width with its inset. Right of
   the amount box when it fits there inside the box's 8 px margin; else on a row of its own under the amount box, from the text's
   left edge, and the box grows by that row (grow). */
struct HintSpot { int x, y, w, h, grow, below; HintSpot() : x(0), y(0), w(0), h(0), grow(0), below(0) {} };
inline HintSpot PlaceHint(int W, int textLeft, int editRight, int rowY, int lh, int need)
{
    HintSpot s; s.h = lh;
    s.x = editRight + 8; s.y = rowY; s.w = W - 8 - s.x;
    if (need <= s.w) return s;
    s.below = 1; s.x = textLeft; s.y = rowY + lh + 6; s.w = W - 8 - textLeft; s.grow = lh + 6;
    return s;
}

/* ---- the sender's and receiver's own ledger, carried in the pp.money record ---- */
struct OutRow { unsigned long long transfer; unsigned toSlot; int amount; OutRow() : transfer(0), toSlot(0), amount(0) {} };
/* T-1167 piece 3 build 2: A HELD ROW - money a player trade's LOCK took out of the purse and holds until the world server's one
   decision: COMMITTED (the world server books it into the other side's inbox under `transfer`, a number reserved from this ledger's
   transfer numbers, so its seen set makes a retry a repeat) or ABORTED (given back to the purse in one write with the row's removal).
   It is never sent as MONEY_SEND (an outbox row is re-sent on every link: a gift before any decision). */
struct HoldRow { unsigned long long trade, transfer; int amount; HoldRow() : trade(0), transfer(0), amount(0) {} };
struct Ledger
{
    unsigned long long nextTransfer;   /* the lowest transfer number the next SEND may take (NextNumber) */
    unsigned long long applied;        /* the highest inbox number whose money is in the balance beside it */
    std::vector<OutRow> out;           /* sent money the world server has not acknowledged yet, oldest first */
    std::vector<HoldRow> held;         /* T-1167 piece 3: a trade lock's money, out of the purse until the decision (pp.money version 3) */
    Ledger() : nextTransfer(0), applied(0) {}
};
const size_t kHeldMax = 16;   /* held rows at most (a game holds one lock at a time; a crash may leave a few until their decisions) */
inline int LedgerFindHold(const Ledger& l, unsigned long long trade)
{
    for (size_t i = 0; i < l.held.size(); ++i) if (l.held[i].trade == trade) return (int)i;
    return -1;
}
/* a trade's held row: 1 made (*made; its transfer number reserved - nextTransfer moves past it), 2 that trade already holds one
   (*made = it, nothing changed: a repeated LOCK_NOW), 0 refused (no trade id, nothing to hold, or the rows are full) */
inline int LedgerAddHold(Ledger* l, unsigned long long nowSec, unsigned long long trade, int amount, HoldRow* made)
{
    const int at = LedgerFindHold(*l, trade);
    if (at >= 0) { *made = l->held[(size_t)at]; return 2; }
    if (trade == 0 || amount <= 0 || l->held.size() >= kHeldMax) return 0;
    HoldRow r; r.trade = trade; r.transfer = NextNumber(l->nextTransfer, nowSec); r.amount = amount;
    l->nextTransfer = r.transfer + 1;
    l->held.push_back(r);
    *made = r;
    return 1;
}
inline bool LedgerDropHold(Ledger* l, unsigned long long trade, HoldRow* gone)
{
    const int at = LedgerFindHold(*l, trade);
    if (at < 0) return false;
    if (gone) *gone = l->held[(size_t)at];
    l->held.erase(l->held.begin() + (long)at);
    return true;
}
const size_t kOutMax = 64;   /* outbox rows at most; a SEND past it is refused (not now) */
inline bool LedgerAddOut(Ledger* l, unsigned long long nowSec, unsigned toSlot, int amount, OutRow* made)
{
    if (l->out.size() >= kOutMax || amount <= 0) return false;
    OutRow r; r.transfer = NextNumber(l->nextTransfer, nowSec); r.toSlot = toSlot; r.amount = amount;
    l->nextTransfer = r.transfer + 1;
    l->out.push_back(r);
    *made = r;
    return true;
}
inline bool LedgerDropOut(Ledger* l, unsigned long long transfer, OutRow* gone)
{
    for (size_t i = 0; i < l->out.size(); ++i)
        if (l->out[i].transfer == transfer) { if (gone) *gone = l->out[i]; l->out.erase(l->out.begin() + (long)i); return true; }
    return false;
}

/* THE pp.money RECORD. Version 1 (mmo3, ownrec.h EncodeMoney): the tag "om3m" (int32 length + bytes) and the int32 balance.
   Version 2 (T-810) adds, after the balance: int32 2, u64 nextTransfer, u64 applied, u32 rows, rows * {u64 transfer, u32
   receiver slot, i32 amount}. A version-1 record reads as an empty ledger.
   Version 3 (T-1167 piece 3 build 2) is version 2 with, after the outbox rows: u32 held rows, rows * {u64 trade id, u64 transfer,
   i32 amount} - a trade lock's money (HoldRow), in the SAME record and so the same write as the balance it left. It is written only
   while a row is held; with none held the record is written as version 2, so a build that knows no version 3 reads it as before.
   Versions 1 and 2 read as no holds. A build without version 3 cannot decode a version-3 record, and the store never writes over a
   pp.money it could not read (store.cpp OwnMoneyBaseLoad, "ledger-unreadable": no money moves that load). */
const int kRecVersion = 2;
const int kRecVersionHeld = 3;
inline void EncodeRec(int money, const Ledger& l, std::vector<char>* out)
{
    out->clear();
    PutU32(out, 4u); out->insert(out->end(), "om3m", "om3m" + 4);
    PutU32(out, (unsigned)money);
    PutU32(out, (unsigned)(l.held.empty() ? kRecVersion : kRecVersionHeld));
    PutU64(out, l.nextTransfer); PutU64(out, l.applied);
    PutU32(out, (unsigned)l.out.size());
    for (size_t i = 0; i < l.out.size(); ++i) { PutU64(out, l.out[i].transfer); PutU32(out, l.out[i].toSlot); PutU32(out, (unsigned)l.out[i].amount); }
    if (l.held.empty()) return;
    PutU32(out, (unsigned)l.held.size());
    for (size_t i = 0; i < l.held.size(); ++i) { PutU64(out, l.held[i].trade); PutU64(out, l.held[i].transfer); PutU32(out, (unsigned)l.held[i].amount); }
}
/* *version: 1 (no ledger: *l empty), 2 (no holds) or 3. false = not a money record of any of them. */
inline bool DecodeRec(const std::vector<char>& b, int* money, Ledger* l, int* version)
{
    Cur c = CurOf(b.empty() ? 0 : &b[0], b.size());
    if (GetU32(&c) != 4u || c.bad || c.n - c.at < 4 || std::memcmp(c.p + c.at, "om3m", 4) != 0) return false;
    c.at += 4;
    const int m = (int)GetU32(&c);
    if (c.bad) return false;
    Ledger o;
    if (CurEnd(c)) { *money = m; *l = o; *version = 1; return true; }
    const int ver = (int)GetU32(&c);
    if (c.bad || (ver != kRecVersion && ver != kRecVersionHeld)) return false;
    o.nextTransfer = GetU64(&c); o.applied = GetU64(&c);
    const unsigned rows = GetU32(&c);
    if (c.bad || rows > (unsigned)kOutMax) return false;
    for (unsigned i = 0; i < rows; ++i)
    {
        OutRow r; r.transfer = GetU64(&c); r.toSlot = GetU32(&c); r.amount = (int)GetU32(&c);
        if (c.bad || r.amount <= 0) return false;
        o.out.push_back(r);
    }
    if (ver == kRecVersionHeld)
    {   /* version 3: at least one held row (an empty list is written as version 2), each a trade, a transfer and money; no trade twice */
        const unsigned holds = GetU32(&c);
        if (c.bad || holds == 0 || holds > (unsigned)kHeldMax) return false;
        for (unsigned i = 0; i < holds; ++i)
        {
            HoldRow h; h.trade = GetU64(&c); h.transfer = GetU64(&c); h.amount = (int)GetU32(&c);
            if (c.bad || h.trade == 0 || h.transfer == 0 || h.amount <= 0 || LedgerFindHold(o, h.trade) >= 0) return false;
            o.held.push_back(h);
        }
    }
    if (!CurEnd(c)) return false;
    *money = m; *l = o; *version = ver;
    return true;
}

/* ---- the receiver: what a delivery does ---- */
enum InKind { kInApply = 0, kInRepeat = 1 };
inline int InDecide(unsigned long long applied, unsigned long long inbox) { return inbox > applied ? kInApply : kInRepeat; }
/* The deliveries waiting (ascending inbox numbers) that are applied now: rows at or below `applied` are repeats (counted in
   *repeats, never added); the rest are taken in order while the balance stays within an int - the first that would not fit
   and everything after it wait. *sum = the money to add, *upTo = the new applied number (= applied when nothing is taken). */
inline size_t ApplyPlan(const std::vector<Deliver>& waiting, unsigned long long applied, int money, long long* sum, unsigned long long* upTo, size_t* repeats)
{
    *sum = 0; *upTo = applied; *repeats = 0;
    size_t taken = 0;
    for (size_t i = 0; i < waiting.size(); ++i)
    {
        if (InDecide(applied, waiting[i].inbox) == kInRepeat) { ++*repeats; continue; }
        if ((long long)money + *sum + (long long)waiting[i].amount > 2147483647LL) break;
        *sum += waiting[i].amount;
        if (waiting[i].inbox > *upTo) *upTo = waiting[i].inbox;
        ++taken;
    }
    return taken;
}

/* ---- what came on the world-server link ---- */
/* Deliveries waiting, SENT_OK acknowledgements and final refusals belong to the WELCOME - the profile - they came under. `edge` is
   the number the game raises at every WELCOME, link going down and profile pick: a new one drops them all (the world server sends
   the inbox again at the next WELCOME and answers a resent transfer again). true = the edge moved. */
struct Inbound
{
    long edge;
    std::map<unsigned long long, Deliver> waiting;   /* by inbox number */
    std::set<unsigned long long> acked;              /* SENT_OK transfers */
    std::map<unsigned long long, unsigned> refused;  /* final REFUSE: transfer -> reason */
    Inbound() : edge(-1) {}
};
inline bool InboundSync(Inbound* in, long edge)
{
    if (in->edge == edge) return false;
    in->edge = edge; in->waiting.clear(); in->acked.clear(); in->refused.clear();
    return true;
}

/* ---- the world server's ledger (money.txt) ---- */
struct InRow
{
    std::string to;                 /* the receiver's profile */
    unsigned long long inbox;       /* the receiver's inbox number */
    std::string from;               /* the sender's profile */
    int amount;
    unsigned long long transfer;    /* the sender's transfer number */
    InRow() : inbox(0), amount(0), transfer(0) {}
};
/* a key money.txt can hold */
inline bool KeyOk(const std::string& k)
{
    if (k.empty() || k.size() > 512) return false;
    for (size_t i = 0; i < k.size(); ++i) if ((unsigned char)k[i] < 0x20 || k[i] == 0x7F) return false;
    return true;
}
/* T-965: WHAT A COUNTER'S SALE TOTAL HAS ALREADY PAID. Each sale total (a counter's box record id and the total's line; boxrec.h BoxSale)
   has one row: the owner's profile and how much of the total is booked. Booking (BookShop) adds what the total grew by to the owner's
   shop money and moves the row in the SAME money.txt write, so a total is paid once whatever is repeated, skipped or restarted - and
   from whichever paper it is read (the counter's record, or an ended total in shop-owed.txt, ShopDebt).
   The shop money is in two parts that never mix. shopWait: earned while the owner was not in the world - the owner's inbox rows at the
   next WELCOME (sender kShopSender), told in one line. shopLive: earned while the owner was in the world, away from the town - inbox
   rows while connected, at most one delivery each kShopPaySec (sender kShopLiveSender), added silently. Neither has a transfer number
   nor is ever in `seen`. */
struct ShopRow { std::string owner; unsigned long long booked; ShopRow() : booked(0) {} };
typedef std::pair<std::string, unsigned long long> ShopKey;   /* a counter's box record id, its total's line */
const char* const kShopSender = "(shops)";
const char* const kShopLiveSender = "(shops-live)";
inline bool IsShopSender(const std::string& from) { return from == kShopSender || from == kShopLiveSender; }
const double kShopPaySec = 60.0;
/* 1 = a connected owner's shop money goes out now: none went before, or the last went a delivery's gap ago */
inline int ShopPayDue(int paidBefore, double sinceSec) { return (paidBefore == 0 || sinceSec >= kShopPaySec) ? 1 : 0; }
struct Book
{
    std::map<std::string, unsigned long long> next;      /* each receiver's next inbox number */
    std::map<std::string, unsigned long long> applied;   /* each receiver's highest MONEY_APPLIED */
    std::set<std::pair<std::string, unsigned long long> > seen;   /* every (sender, transfer number) recorded */
    std::vector<InRow> rows;                             /* the inboxes, in the order the rows were recorded */
    std::map<ShopKey, ShopRow> shops;                    /* T-965: a counter's sale total -> what of it is booked */
    std::map<std::string, unsigned long long> shopWait;  /* T-965: an owner's shop money earned out of the world, until the next WELCOME */
    std::map<std::string, unsigned long long> shopLive;  /* T-965: an owner's shop money earned in the world, until the next delivery */
};
enum SendKind { kSendNew = 0, kSendRepeat = 1, kSendNoPlayer = 2, kSendSelf = 3, kSendAmount = 4 };
inline unsigned SendRefusal(int k)
{
    return k == kSendNoPlayer ? (unsigned)kRefuseNoPlayer : k == kSendSelf ? (unsigned)kRefuseSelf : k == kSendAmount ? (unsigned)kRefuseAmount : (unsigned)kRefuseNone;
}
/* a receiver's next inbox number: above every one it applied, was given or still holds */
inline unsigned long long BookNextInbox(Book* b, const std::string& to, unsigned long long nowSec)
{
    unsigned long long base = b->next[to];
    const unsigned long long ap = b->applied.count(to) ? b->applied[to] : 0;
    if (base <= ap) base = ap + 1;
    for (size_t i = 0; i < b->rows.size(); ++i) if (b->rows[i].to == to && b->rows[i].inbox >= base) base = b->rows[i].inbox + 1;   /* never a number its inbox holds */
    return NextNumber(base, nowSec);
}
/* A transfer from `from`: kSendNew (a row made, *made) / kSendRepeat (already recorded: acknowledged, nothing made) / a refusal.
   `to` = the receiver's profile ("" = the slot names nobody). */
inline int BookSend(Book* b, const std::string& from, unsigned long long transfer, const std::string& to, int amount, unsigned long long nowSec, InRow* made)
{
    if (b->seen.count(std::make_pair(from, transfer)) != 0) return kSendRepeat;
    if (to.empty()) return kSendNoPlayer;
    if (to == from) return kSendSelf;
    if (amount <= 0) return kSendAmount;
    InRow r; r.to = to; r.inbox = BookNextInbox(b, to, nowSec); r.from = from; r.amount = amount; r.transfer = transfer;
    b->next[to] = r.inbox + 1;
    b->seen.insert(std::make_pair(from, transfer));
    b->rows.push_back(r);
    *made = r;
    return kSendNew;
}
/* MONEY_APPLIED from `to`: its rows up to `upTo` leave the inbox; the number dropped */
inline size_t BookApplied(Book* b, const std::string& to, unsigned long long upTo)
{
    unsigned long long& a = b->applied[to];
    if (upTo > a) a = upTo;
    size_t dropped = 0;
    for (size_t i = b->rows.size(); i > 0; --i)
        if (b->rows[i - 1].to == to && b->rows[i - 1].inbox <= upTo) { b->rows.erase(b->rows.begin() + (long)(i - 1)); ++dropped; }
    return dropped;
}
/* a receiver's inbox, ascending */
inline std::vector<InRow> BookRowsFor(const Book& b, const std::string& to)
{
    std::vector<InRow> o;
    for (size_t i = 0; i < b.rows.size(); ++i) if (b.rows[i].to == to) o.push_back(b.rows[i]);
    for (size_t i = 1; i < o.size(); ++i)
        for (size_t j = i; j > 0 && o[j - 1].inbox > o[j].inbox; --j) { InRow t = o[j - 1]; o[j - 1] = o[j]; o[j] = t; }
    return o;
}

/* T-965: what of a counter's total is not booked yet. Another line is a total of its own */
inline unsigned long long BookShopOwed(const Book& b, const std::string& id, unsigned long long line, unsigned long long total)
{
    const std::map<ShopKey, ShopRow>::const_iterator r = b.shops.find(ShopKey(id, line));
    const unsigned long long have = (r != b.shops.end()) ? r->second.booked : 0ULL;
    return total > have ? total - have : 0ULL;
}
inline unsigned long long SumCap(unsigned long long a, unsigned long long b) { return (a > 0xFFFFFFFFFFFFFFFFULL - b) ? 0xFFFFFFFFFFFFFFFFULL : a + b; }
/* a counter's total booked (on a copy of the book, for one write): the amount added to the owner's shop money; 0 = nothing owed, or no
   owner to pay. live: how much of it the owner earned while in the world; the rest was earned out of it */
inline unsigned long long BookShop(Book* b, const std::string& id, const std::string& owner, unsigned long long line, unsigned long long total, unsigned long long live)
{
    if (line == 0ULL || !KeyOk(id) || !KeyOk(owner)) return 0ULL;
    const unsigned long long add = BookShopOwed(*b, id, line, total);
    if (add == 0ULL) return 0ULL;
    ShopRow r; r.owner = owner; r.booked = total;
    b->shops[ShopKey(id, line)] = r;
    const unsigned long long in = live < add ? live : add;
    if (in > 0ULL) { unsigned long long& w = b->shopLive[owner]; w = SumCap(w, in); }
    if (add > in) { unsigned long long& w = b->shopWait[owner]; w = SumCap(w, add - in); }
    return add;
}
/* one part of the owner's shop money into its inbox (on a copy of the book; live 1: earned in the world, 0: out of it): rows made (more
   than one only past an int's range) */
inline size_t BookShopToInbox(Book* b, const std::string& owner, unsigned long long nowSec, int live)
{
    std::map<std::string, unsigned long long>& pot = (live != 0) ? b->shopLive : b->shopWait;
    const std::map<std::string, unsigned long long>::iterator w = pot.find(owner);
    if (w == pot.end()) return 0;
    unsigned long long left = w->second;
    size_t made = 0;
    while (left > 0ULL && made < 16)
    {
        const unsigned long long part = left > 2147483647ULL ? 2147483647ULL : left;
        InRow r; r.to = owner; r.inbox = BookNextInbox(b, owner, nowSec); r.from = (live != 0) ? kShopLiveSender : kShopSender; r.amount = (int)part; r.transfer = 0;
        b->next[owner] = r.inbox + 1;
        b->rows.push_back(r);
        left -= part; ++made;
    }
    if (left == 0ULL) pot.erase(w); else w->second = left;
    return made;
}
/* AN ENDED TOTAL NOT BOOKED: a counter is taken down, or its record starts another total, while money.txt cannot be read or written. The
   total goes into shop-owed.txt (written through to the disk) before the counter's record does, and is booked from there later. Its
   booked row stays while the file lists it, so a total read twice is paid once */
struct ShopDebt { std::string id, owner; unsigned long long line, total, live; ShopDebt() : line(0), total(0), live(0) {} };
inline int DebtListed(const std::vector<ShopDebt>& v, const std::string& id, unsigned long long line)
{
    for (size_t i = 0; i < v.size(); ++i) if (v[i].line == line && v[i].id == id) return 1;
    return 0;
}
inline void DebtNote(std::vector<ShopDebt>* v, const ShopDebt& d)
{
    for (size_t i = 0; i < v->size(); ++i)
        if ((*v)[i].line == d.line && (*v)[i].id == d.id) { if (d.total > (*v)[i].total) { (*v)[i].total = d.total; (*v)[i].live = d.live; } return; }
    v->push_back(d);
}
/* 1 = a booked row stays. exists: the counter has a stored record; read: that record was read whole; storedLine: its total's line (0
   none); listed: shop-owed.txt lists this total. A record that cannot be read says nothing about its total - the row stays, or the
   record read later would be paid again whole */
inline int ShopRowStays(int exists, int read, unsigned long long storedLine, unsigned long long rowLine, int listed)
{
    if (listed != 0) return 1;
    return (exists != 0 && (read == 0 || storedLine == rowLine)) ? 1 : 0;
}
/* the booked rows of a counter whose stored record is gone (keepLine 0) or holds the total keepLine: the others go, but for those
   shop-owed.txt lists. The number that go (b 0: only counted, in `now`) */
inline size_t BookShopDrop(const Book& now, Book* b, const std::string& id, unsigned long long keepLine, const std::vector<ShopDebt>& debts)
{
    size_t n = 0;
    for (std::map<ShopKey, ShopRow>::const_iterator r = now.shops.lower_bound(ShopKey(id, 0ULL)); r != now.shops.end() && r->first.first == id; ++r)
    {
        if (ShopRowStays(keepLine != 0ULL ? 1 : 0, 1, keepLine, r->first.second, DebtListed(debts, id, r->first.second)) != 0) continue;
        if (b != 0) b->shops.erase(r->first);
        ++n;
    }
    return n;
}

/* money.txt: a header line, then tab-separated lines - n <receiver> <next>, a <receiver> <applied>, s <sender> <transfer>,
   r <receiver> <inbox> <sender> <amount> <transfer>, and for shop money (T-965) c <counter's box record id> <owner> <line> <booked>,
   w <owner> <earned out of the world>, l <owner> <earned in the world>. A profile key with a control byte is never written (KeyOk). */
const char* const kFileHeader = "SWMONEY 1";
inline std::string U64Text(unsigned long long v) { std::ostringstream o; o << v; return o.str(); }
inline bool U64Of(const std::string& s, unsigned long long* v)
{
    if (s.empty() || s.size() > 20) return false;
    unsigned long long x = 0;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] < '0' || s[i] > '9') return false;
        const unsigned long long d = (unsigned long long)(s[i] - '0');
        if (x > (0xFFFFFFFFFFFFFFFFULL - d) / 10ULL) return false;
        x = x * 10ULL + d;
    }
    *v = x; return true;
}
inline std::string BookFile(const Book& b)
{
    std::string t = std::string(kFileHeader) + "\n";
    for (std::map<std::string, unsigned long long>::const_iterator it = b.next.begin(); it != b.next.end(); ++it)
        if (KeyOk(it->first)) t += "n\t" + it->first + "\t" + U64Text(it->second) + "\n";
    for (std::map<std::string, unsigned long long>::const_iterator it = b.applied.begin(); it != b.applied.end(); ++it)
        if (KeyOk(it->first)) t += "a\t" + it->first + "\t" + U64Text(it->second) + "\n";
    for (std::set<std::pair<std::string, unsigned long long> >::const_iterator it = b.seen.begin(); it != b.seen.end(); ++it)
        if (KeyOk(it->first)) t += "s\t" + it->first + "\t" + U64Text(it->second) + "\n";
    for (size_t i = 0; i < b.rows.size(); ++i)
    {
        const InRow& r = b.rows[i];
        if (KeyOk(r.to) && KeyOk(r.from)) t += "r\t" + r.to + "\t" + U64Text(r.inbox) + "\t" + r.from + "\t" + U64Text((unsigned long long)r.amount) + "\t" + U64Text(r.transfer) + "\n";
    }
    for (std::map<ShopKey, ShopRow>::const_iterator it = b.shops.begin(); it != b.shops.end(); ++it)
        if (KeyOk(it->first.first) && KeyOk(it->second.owner)) t += "c\t" + it->first.first + "\t" + it->second.owner + "\t" + U64Text(it->first.second) + "\t" + U64Text(it->second.booked) + "\n";
    for (std::map<std::string, unsigned long long>::const_iterator it = b.shopWait.begin(); it != b.shopWait.end(); ++it)
        if (KeyOk(it->first)) t += "w\t" + it->first + "\t" + U64Text(it->second) + "\n";
    for (std::map<std::string, unsigned long long>::const_iterator it = b.shopLive.begin(); it != b.shopLive.end(); ++it)
        if (KeyOk(it->first)) t += "l\t" + it->first + "\t" + U64Text(it->second) + "\n";
    return t;
}
enum LineKind { kLineOk = 0, kLineHeader = 1, kLineBad = 2 };
inline int BookParseLine(const std::string& raw, Book* b)
{
    std::string line = raw;
    if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
    if (line == kFileHeader) return kLineHeader;
    std::vector<std::string> f;
    size_t at = 0;
    for (;;) { const size_t t = line.find('\t', at); f.push_back(line.substr(at, t == std::string::npos ? std::string::npos : t - at)); if (t == std::string::npos) break; at = t + 1; }
    unsigned long long x = 0, y = 0, z = 0;
    if ((f[0] == "n" || f[0] == "a" || f[0] == "s") && f.size() == 3 && KeyOk(f[1]) && U64Of(f[2], &x))
    {
        if (f[0] == "n") { if (x > b->next[f[1]]) b->next[f[1]] = x; }
        else if (f[0] == "a") { if (x > b->applied[f[1]]) b->applied[f[1]] = x; }
        else b->seen.insert(std::make_pair(f[1], x));
        return kLineOk;
    }
    if (f[0] == "r" && f.size() == 6 && KeyOk(f[1]) && KeyOk(f[3]) && U64Of(f[2], &x) && U64Of(f[4], &y) && U64Of(f[5], &z) && y > 0 && y <= 2147483647ULL && x > 0)
    {
        InRow r; r.to = f[1]; r.inbox = x; r.from = f[3]; r.amount = (int)y; r.transfer = z;
        b->rows.push_back(r);
        if (!IsShopSender(r.from)) b->seen.insert(std::make_pair(r.from, r.transfer));
        if (r.inbox + 1 > b->next[r.to]) b->next[r.to] = r.inbox + 1;   /* a lost n line never lets a number be given twice */
        return kLineOk;
    }
    if (f[0] == "c" && f.size() == 5 && KeyOk(f[1]) && KeyOk(f[2]) && U64Of(f[3], &x) && U64Of(f[4], &y) && x > 0 && y > 0)
    {
        ShopRow r; r.owner = f[2]; r.booked = y;
        ShopRow& have = b->shops[ShopKey(f[1], x)];
        if (have.booked < y) have = r;
        return kLineOk;
    }
    if (f[0] == "w" && f.size() == 3 && KeyOk(f[1]) && U64Of(f[2], &x) && x > 0) { b->shopWait[f[1]] = x; return kLineOk; }
    if (f[0] == "l" && f.size() == 3 && KeyOk(f[1]) && U64Of(f[2], &x) && x > 0) { b->shopLive[f[1]] = x; return kLineOk; }
    return kLineBad;
}
/* shop-owed.txt: a header line, then d <counter's box record id> <owner> <line> <total> <earned in the world> (ShopDebt) */
const char* const kDebtHeader = "SWSHOPOWED 1";
inline std::string DebtFile(const std::vector<ShopDebt>& v)
{
    std::string t = std::string(kDebtHeader) + "\n";
    for (size_t i = 0; i < v.size(); ++i)
        if (KeyOk(v[i].id) && KeyOk(v[i].owner)) t += "d\t" + v[i].id + "\t" + v[i].owner + "\t" + U64Text(v[i].line) + "\t" + U64Text(v[i].total) + "\t" + U64Text(v[i].live) + "\n";
    return t;
}
inline int DebtParseLine(const std::string& raw, std::vector<ShopDebt>* v)
{
    std::string line = raw;
    if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
    if (line == kDebtHeader) return kLineHeader;
    std::vector<std::string> f;
    size_t at = 0;
    for (;;) { const size_t t = line.find('\t', at); f.push_back(line.substr(at, t == std::string::npos ? std::string::npos : t - at)); if (t == std::string::npos) break; at = t + 1; }
    ShopDebt d;
    if (f[0] != "d" || f.size() != 6 || !KeyOk(f[1]) || !KeyOk(f[2]) || !U64Of(f[3], &d.line) || !U64Of(f[4], &d.total) || !U64Of(f[5], &d.live) || d.line == 0ULL || d.total == 0ULL) return kLineBad;
    d.id = f[1]; d.owner = f[2];
    DebtNote(v, d);
    return kLineOk;
}

/* ---- THE LOAD'S LEDGER: from the same write as the balance ---- */
/* The balance restored from the pp.money record this load -> that record's ledger. The balance left as the save's -> the save's
   own ledger (multiplayer.ledger) when it is there and names this records store, world and profile. Neither -> the store's
   newest pp.money (a save made before the save's ledger existed, or whose ledger file did not land). */
/* T-810 re-check fold (finding 1): a save whose ledger file says "no ledger was taken at this save" (SaveLedgerNoneText, its reason
   below) is never paired with another write's ledger: unless this load's restore lays the balance from a record, no money moves that
   load and the money record is neither read for it nor written (kFromNone). One reason is the exception: "unreadable" - the world that
   save was made in would itself have paired its balance with the newest pp.money once that read, so that is the pairing the save's
   balance had. A save with no usable ledger file at all (made before the save ledger existed, or an earlier save's file left behind)
   keeps the newest record's, as before. */
enum NoneWhy { kNoneNo = 0, kNoneHeld = 1, kNoneUnreadable = 2, kNoneUndecided = 3, kNoneUnwritable = 4 };
enum LedgerFromKind { kFromRecord = 0, kFromSave = 1, kFromIndex = 2, kFromNone = 3, kFromHeld = 4 };
inline int LedgerFrom(bool restoredFromRecord, bool saveLedgerMatches, int saveNoneWhy = kNoneNo, bool held = false)
{
    if (held) return (int)kFromHeld;   /* T-810 fold 3 (F1): a held money record - no base at all (HeldEnds, below) */
    if (restoredFromRecord) return (int)kFromRecord;
    if (saveLedgerMatches) return (int)kFromSave;
    if (saveNoneWhy != kNoneNo && saveNoneWhy != kNoneUnreadable) return (int)kFromNone;
    return (int)kFromIndex;
}
/* T-810 fold 3 (finding F1): THE MONEY RECORD HELD after a restore refused for a passing reason (the player not there yet, a read fault,
   a check value that fails). While held there is no ledger base (kFromHeld): nothing pairs the save's balance with the
   save's ledger or any other, the money record is never written, no money moves, and a save made meanwhile says "none (held)"
   (SaveLedgerPick). The record's bytes are kept and laid on a later restore tick; the hold ends when they are laid (or at the next load). */
enum HeldEndKind { kHeldStays = 0, kHeldEndsLaid = 1 };
/* laid: the record's balance was laid this tick */
inline int HeldEnds(bool laid)
{
    return laid ? (int)kHeldEndsLaid : (int)kHeldStays;
}
/* THE BALANCE LAID FROM A HELD RECORD: the record's balance plus whatever the purse moved in this world since the hold's first read
   (base) - the game's own trades meanwhile are neither lost nor doubled (base == live: the record's balance as it is). T-810 fold 4
   (finding M1): a result below zero is laid as 0 and the shortfall handed back in *shortfall (else 0) - the record is never held for ever
   and a purse is never negative. false = above a purse's range: never laid (nothing set; the record stays held). */
inline bool HeldLayValue(int recBalance, int base, int live, int* out, long long* shortfall)
{
    const long long v = (long long)recBalance + ((long long)live - (long long)base);
    if (v > 2147483647LL) return false;
    *shortfall = v < 0 ? -v : 0;
    *out = v < 0 ? 0 : (int)v; return true;
}
/* T-810 fold 3 (finding F2): a save whose ledger file says "none" for this store is loaded with its money record laid WHATEVER ITS AGE
   (the load rule's "all" for money): the record wins over the save's balance (owner 898: a player cannot go back to an older save), its
   ledger pairs with the balance it laid, and the next save takes a real ledger instead of inheriting "none" for ever. */
inline bool MoneyRecordAnyAge(int saveNoneWhy) { return saveNoneWhy != kNoneNo; }
/* T-810 fold 4 (finding M1): A SAVE MADE WHILE THE MONEY RECORD WAS HELD carries, in its "none (held)" ledger file, the hold's starting
   purse (base) and the held record's sequence number (seq), so the purse's own move during the hold survives that save's load: when the
   record laid at that load is the same record (same seq) the balance laid is the record's + (the save's balance - base); another record
   (a newer one: it already holds what followed) is laid alone. ok(): both known - a hold whose record or starting purse was not in hand
   writes no mark, and its save's load lays the record alone (as before). */
struct HeldMark { int base; unsigned long long seq; HeldMark() : base(-1), seq(0) {} bool ok() const { return base >= 0 && seq != 0; } };
enum HeldMarkUse { kMarkNone = 0, kMarkCarried = 1, kMarkNewer = 2 };
inline int HeldMarkApplies(const HeldMark& hm, unsigned long long recSeq)
{
    if (!hm.ok()) return (int)kMarkNone;
    return hm.seq == recSeq ? (int)kMarkCarried : (int)kMarkNewer;
}
/* multiplayer.ledger, beside a save: the header, then s <store>, w <world>, p <profile>, t <nextTransfer>, a <applied>, one per
   line in that order, then o <transfer> <receiver slot> <amount> per outbox row (tab-separated). A name with a control byte, or
   more rows than an outbox holds, is never written (""). */
const char* const kLedgerFileHeader = "SWLEDGER 1";
inline bool LedgerNameOk(const std::string& k)
{
    if (k.size() > 512) return false;
    for (size_t i = 0; i < k.size(); ++i) if ((unsigned char)k[i] < 0x20 || k[i] == 0x7F) return false;
    return true;
}
inline std::string SaveLedgerText(const std::string& store, const std::string& world, const std::string& prof, const Ledger& l)
{
    if (!LedgerNameOk(store) || !LedgerNameOk(world) || !LedgerNameOk(prof) || l.out.size() > kOutMax) return std::string();
    std::string t = std::string(kLedgerFileHeader) + "\n";
    t += "s\t" + store + "\n" + "w\t" + world + "\n" + "p\t" + prof + "\n";
    t += "t\t" + U64Text(l.nextTransfer) + "\n" + "a\t" + U64Text(l.applied) + "\n";
    for (size_t i = 0; i < l.out.size(); ++i)
    {
        if (l.out[i].amount <= 0) return std::string();
        t += "o\t" + U64Text(l.out[i].transfer) + "\t" + U64Text((unsigned long long)l.out[i].toSlot) + "\t" + U64Text((unsigned long long)l.out[i].amount) + "\n";
    }
    /* T-1167 piece 3 build 2: h <trade id> <transfer> <amount> per held row, after the outbox rows (none held: none written, so the
       file reads in a build without held rows as before) */
    if (l.held.size() > kHeldMax) return std::string();
    for (size_t i = 0; i < l.held.size(); ++i)
    {
        if (l.held[i].amount <= 0 || l.held[i].trade == 0 || l.held[i].transfer == 0) return std::string();
        t += "h\t" + U64Text(l.held[i].trade) + "\t" + U64Text(l.held[i].transfer) + "\t" + U64Text((unsigned long long)l.held[i].amount) + "\n";
    }
    return t;
}
/* false = not a whole ledger file of this version (nothing set) */
inline bool SaveLedgerParse(const std::string& text, std::string* store, std::string* world, std::string* prof, Ledger* l)
{
    std::vector<std::string> ln;
    size_t at = 0;
    while (at < text.size())
    {
        const size_t e = text.find('\n', at);
        if (e == std::string::npos) return false;   /* the last line ends with a line end: a cut file is refused */
        std::string s = text.substr(at, e - at);
        if (!s.empty() && s[s.size() - 1] == '\r') s.erase(s.size() - 1);
        ln.push_back(s);
        at = e + 1;
    }
    if (ln.size() < 6 || ln[0] != kLedgerFileHeader) return false;
    const char tags[5] = { 's', 'w', 'p', 't', 'a' };
    std::string names[3]; Ledger o;
    for (int i = 0; i < 5; ++i)
    {
        const std::string& s = ln[1 + (size_t)i];
        if (s.size() < 2 || s[0] != tags[i] || s[1] != '\t') return false;
        const std::string v = s.substr(2);
        if (i < 3) { if (!LedgerNameOk(v)) return false; names[i] = v; continue; }
        unsigned long long x = 0;
        if (!U64Of(v, &x)) return false;
        if (i == 3) o.nextTransfer = x; else o.applied = x;
    }
    for (size_t i = 6; i < ln.size(); ++i)
    {
        std::vector<std::string> f;
        size_t a = 0;
        for (;;) { const size_t tb = ln[i].find('\t', a); f.push_back(ln[i].substr(a, tb == std::string::npos ? std::string::npos : tb - a)); if (tb == std::string::npos) break; a = tb + 1; }
        unsigned long long tr = 0, sl = 0, am = 0;
        if (f.size() == 4 && f[0] == "h")
        {   /* T-1167 piece 3 build 2: a held row (they follow the outbox rows) */
            if (!U64Of(f[1], &tr) || !U64Of(f[2], &sl) || !U64Of(f[3], &am) || tr == 0 || sl == 0 || am == 0 || am > 2147483647ULL
                || o.held.size() >= kHeldMax || LedgerFindHold(o, tr) >= 0)
                return false;
            HoldRow h; h.trade = tr; h.transfer = sl; h.amount = (int)am;
            o.held.push_back(h);
            continue;
        }
        if (!o.held.empty()) return false;   /* an outbox row after a held row: not a file this header writes */
        if (f.size() != 4 || f[0] != "o" || !U64Of(f[1], &tr) || !U64Of(f[2], &sl) || !U64Of(f[3], &am) || sl > 0xFFFFFFFFULL || am == 0 || am > 2147483647ULL)
            return false;
        if (o.out.size() >= kOutMax) return false;
        OutRow r; r.transfer = tr; r.toSlot = (unsigned)sl; r.amount = (int)am;
        o.out.push_back(r);
    }
    *store = names[0]; *world = names[1]; *prof = names[2]; *l = o;
    return true;
}

/* ---- T-810 re-check fold: THE SAVE'S LEDGER IS NEVER MISSING (finding 1), NEVER LATE (finding 2), NEVER AN EARLIER SAVE'S (finding 4) ---- */
/* "no ledger was taken at this save", beside a save: the header, then s <store>, w <world>, p <profile>, n <reason> (tab-separated).
   Names that cannot be written are left empty (the file then names no store, and reads as no ledger file at all). */
const char* const kLedgerNoneHeader = "SWLEDGER 1 NONE";
inline const char* NoneWhyName(int w)
{
    switch (w)
    {
    case kNoneHeld:       return "held";
    case kNoneUnreadable: return "unreadable";
    case kNoneUndecided:  return "undecided";
    case kNoneUnwritable: return "unwritable";
    default:              return 0;
    }
}
/* T-810 fold 4 (M1): a held save's file then b <hold's starting purse>, q <held record's seq> (HeldMark; only when ok()) */
inline std::string SaveLedgerNoneText(const std::string& store, const std::string& world, const std::string& prof, int why, const HeldMark* hm = 0)
{
    const char* w = NoneWhyName(why);
    if (w == 0) return std::string();
    const bool ok = LedgerNameOk(store) && LedgerNameOk(world) && LedgerNameOk(prof);
    std::string t = std::string(kLedgerNoneHeader) + "\n" + "s\t" + (ok ? store : std::string()) + "\n" + "w\t" + (ok ? world : std::string()) + "\n"
         + "p\t" + (ok ? prof : std::string()) + "\n" + "n\t" + w + "\n";
    if (why == kNoneHeld && hm != 0 && hm->ok()) t += "b\t" + U64Text((unsigned long long)hm->base) + "\n" + "q\t" + U64Text(hm->seq) + "\n";
    return t;
}
/* false = not a whole "none" file (nothing set). *hm (when asked): the held save's mark, or none (not ok) for a file without one */
inline bool SaveLedgerNoneParse(const std::string& text, std::string* store, std::string* world, std::string* prof, int* why, HeldMark* hm = 0)
{
    std::vector<std::string> ln;
    size_t at = 0;
    while (at < text.size())
    {
        const size_t e = text.find('\n', at);
        if (e == std::string::npos) return false;   /* a cut file is refused */
        std::string s = text.substr(at, e - at);
        if (!s.empty() && s[s.size() - 1] == '\r') s.erase(s.size() - 1);
        ln.push_back(s);
        at = e + 1;
    }
    if ((ln.size() != 5 && ln.size() != 7) || ln[0] != kLedgerNoneHeader) return false;   /* T-810 fold 4: 7 = a held save's mark */
    const char tags[4] = { 's', 'w', 'p', 'n' };
    std::string v[4];
    for (int i = 0; i < 4; ++i)
    {
        const std::string& s = ln[1 + (size_t)i];
        if (s.size() < 2 || s[0] != tags[i] || s[1] != '\t') return false;
        v[i] = s.substr(2);
        if (!LedgerNameOk(v[i])) return false;
    }
    int w = kNoneNo;
    for (int k = kNoneHeld; k <= kNoneUnwritable; ++k) if (v[3] == NoneWhyName(k)) w = k;
    if (w == kNoneNo) return false;
    HeldMark h;
    if (ln.size() == 7)
    {   /* T-810 fold 4 (M1): only a held save carries a mark, whole (b then q), a starting purse in a purse's range, a record seq */
        unsigned long long b = 0, q = 0;
        if (w != kNoneHeld || ln[5].size() < 2 || ln[5][0] != 'b' || ln[5][1] != '\t' || ln[6].size() < 2 || ln[6][0] != 'q' || ln[6][1] != '\t'
            || !U64Of(ln[5].substr(2), &b) || !U64Of(ln[6].substr(2), &q) || b > 2147483647ULL || q == 0)
            return false;
        h.base = (int)b; h.seq = q;
    }
    *store = v[0]; *world = v[1]; *prof = v[2]; *why = w;
    if (hm != 0) *hm = h;
    return true;
}
/* WHAT A SAVE REQUEST'S LEDGER FILE HOLDS. loaded: this world's ledger is in memory - it is the one every pp.money write pairs with the
   balance from then on (kPickLive). Not loaded yet (no money has moved in this world - every move needs it): the ledger the world's
   balance came with, in LedgerFrom's order - the pp.money record this load's restore laid the balance from (kPickRecord), the loaded
   save's own ledger (kPickSave); a world that itself loaded a "none" save keeps that save's reason; the money record held after a
   refused restore has no ledger that pairs (kNoneHeld); else the store's own answer, base: 1 = read now from the newest pp.money
   (kPickLive), 0 = that record cannot be read (kNoneUnreadable), -1 = not yet (the records writer busy). restorePending: this load's
   restore has not run - its record may still lay the balance. Not decided yet -> kPickWait, asked again every frame while the save runs
   (no money moves meanwhile) until it lands (landed), then kNoneUndecided. */
enum SavePick { kPickLive = 0, kPickRecord = 1, kPickSave = 2, kPickWait = 3, kPickNone = 4 };
inline int SaveLedgerPick(bool loaded, bool restorePending, bool restored, bool saveMatches, int worldNoneWhy, bool held, int base, bool landed, int* noneWhy)
{
    *noneWhy = kNoneNo;
    if (loaded) return kPickLive;
    if (!restorePending)
    {
        if (restored) return kPickRecord;
        if (held) { *noneWhy = kNoneHeld; return kPickNone; }   /* T-810 fold 3 (F1): before the save's own ledger - a held world's balance is older than its record */
        if (saveMatches) return kPickSave;
        if (worldNoneWhy != kNoneNo && worldNoneWhy != kNoneUnreadable) { *noneWhy = worldNoneWhy; return kPickNone; }
        if (base == 1) return kPickLive;
        if (base == 0) { *noneWhy = kNoneUnreadable; return kPickNone; }
    }
    if (!landed) return kPickWait;
    *noneWhy = kNoneUndecided; return kPickNone;
}
/* the store asked only when its answer can decide (SaveLedgerPick reads base only past every other step) */
inline bool SaveLedgerAskBase(bool loaded, bool restorePending, bool restored, bool saveMatches, int worldNoneWhy, bool held)
{
    return !loaded && !restorePending && !restored && !saveMatches && (worldNoneWhy == kNoneNo || worldNoneWhy == kNoneUnreadable) && !held;
}
/* WHICH LEDGER FILE IS THE LOADED SAVE'S. The times are file write times (FILETIME, 100 ns; 0 = no such file). The file beside the save
   is written only once the save has landed, so it is the save's when it was written at or after the save's quick.save; an older one is
   an earlier save's, left behind (finding 4: a save whose name could not be read removed nothing) and is not read. Else the copy in the
   records store, written at the save's request before anything was removed (finding 2: a game that ended between the save landing and
   its ledger being written), when it was written before that quick.save and at most kPendingFitFt before it - one copy per save
   destination, replaced at each request and removed once the ledger beside the save is written. No quick.save time: the file beside
   the save, as before. */
enum SaveLedgerUse { kUseNone = 0, kUseFolder = 1, kUsePending = 2 };
const unsigned long long kPendingFitFt = 30ULL * 60ULL * 10000000ULL;   /* 30 minutes: a save lands well inside it */
inline int SaveLedgerChoose(unsigned long long folderFt, unsigned long long pendingFt, unsigned long long saveFt)
{
    if (saveFt == 0) return folderFt != 0 ? (int)kUseFolder : (int)kUseNone;
    if (folderFt != 0 && folderFt >= saveFt) return (int)kUseFolder;
    if (pendingFt != 0 && pendingFt <= saveFt && saveFt - pendingFt <= kPendingFitFt) return (int)kUsePending;
    return (int)kUseNone;
}

/* T-810 re-check fold (finding 8; owner 878: "The hint must fit inside the box"): THE HINT'S PLACE WITH THE ROOM THE SCREEN LEAVES.
   roomH / roomW = how much taller / wider the box may still grow inside its area. Right of the amount box when it fits there (PlaceHint);
   else on its own row under the amount box when the box can grow by that row and the row holds the widest line; else the box grows
   WIDER by what the hint lacks right of the amount box (widen); else the box widened as far as it may and the hint placed in it again -
   fits = 0 only when even that leaves the hint's row taller or wider than the room (an area smaller than the box with its hint). */
struct HintFit { HintSpot spot; int widen, fits; HintFit() : widen(0), fits(1) {} };
inline HintFit PlaceHintFit(int W, int textLeft, int editRight, int rowY, int lh, int need, int roomH, int roomW)
{
    HintFit f;
    if (roomH < 0) roomH = 0;
    if (roomW < 0) roomW = 0;
    f.spot = PlaceHint(W, textLeft, editRight, rowY, lh, need);
    if (!f.spot.below) return f;
    if (f.spot.grow <= roomH && need <= f.spot.w) return f;
    const int lack = need - (W - 8 - (editRight + 8));
    if (lack > 0 && lack <= roomW) { f.widen = lack; f.spot = PlaceHint(W + lack, textLeft, editRight, rowY, lh, need); return f; }
    f.widen = roomW;
    f.spot = PlaceHint(W + roomW, textLeft, editRight, rowY, lh, need);
    if (f.spot.below && (f.spot.grow > roomH || need > f.spot.w)) f.fits = 0;
    return f;
}

}   /* namespace moneyw */

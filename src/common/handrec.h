/* src/common/handrec.h - T-889 step 2 (owner decision 862, approved; owner decision 896 (b)): ONE DURABLE RECORD PER ITEM HAND-OVER.
 *
 * An item handed between two players (a TAKE from another player's character or box, a pickup off ground another game holds, a
 * GIVE onto another player's character or box) used to live only in memory on the game holding it while the hand-over was open,
 * and an edge (a save start, a load, a leave, the session end) handed an open escrow back to its owner (D6). A game that died in
 * the middle lost it (T1296, T-5) or the hand-back doubled it (T1289). Now each side writes ONE LINE per hand-over to its own
 * records folder (pp.handover), keyed by the TRANSFER ID (asker slot, request id, holder slot - request ids restart from a random
 * base each launch, so the id alone names nothing across launches):
 *
 *   the HOLDING side (role src - the owner of a TAKE, the giver of a GIVE) writes `held`, item bytes included, BEFORE the item can
 *   appear on the other game; the RECEIVING side (role dst - the taker, the owner a GIVE builds on) writes `in` with E, a records
 *   sequence number reserved at the placement, and the key of the squad record that holds it. A live answer settles the line
 *   (held -> closed / returned; the receiver's line is dropped on the holder's CLOSED). After either game came back, the holder asks
 *   (QUERY) and the receiver answers (VERDICT): 1 holds (its loaded own record is at or past E, or the save was asked for at or after
 *   E), 0 not placed (no `in` line with the records writer on and the file readable), 2 unknown. The first after-load answer is
 *   FROZEN into the receiver's line, so a later record cannot flip it.
 *
 * The line, in the outage journal's q1 shape (queuejournal.h; the ledger's pattern, ownrec.h LedgerLineFormat):
 *   q1 <TAB> 17 <TAB> p<other slot> <TAB> <request id> <TAB> <unix time> <TAB> <payload hex>
 * payload: x2|role|state|askerSlot|holderSlot|kind|where|section|x|y|squadKey|seqE|frozen|itemHex|bag|placed
 *   x3: the same, then |holdId - a line born of a HOLD (kind hold, or a commit's line served from one; HandHoldLine below). A line
 *   of no hold is still written x2, so the build before this one reads it.
 *   role src|dst; state held|in|closed|returned; kind take|give|ground|box; where c:S=<serial>;T=<type> (a character, by the engine's
 *   own handle serial and type - save-stable, the squad records' form; T-889 fold 3, F1) | c:? (a character whose id could not be
 *   read when the line was written: it never resolves - the line holds) | b:<box key> | g:<ground key> (T-1533 D1: a ground item's NAME - since
 *   game protocol 257 written with its id tail, g:<key>^<16 hex>, groundkey.h; a line written before keeps its text form and is matched
 *   to the item's id name by its key part, GroundNameSame); section the inventory
 *   section (a ground line: the position "x,y,z"); x,y the square; squadKey the receiver's squad record
 *   key ("" none); seqE the receiver's reserved sequence (0 on a holder line); frozen - (none) | 0 | 1 | 2; itemHex the item's
 *   bytes (an ITEM_CONFIRM body, net::EncodeItemConfirmBody), "" none - and never written once the line is settled (HandKeepsItem); bag the pack path the item sat in (T-889 fold 1, review 9):
 *   - (none) | <x>,<y>,<pack's section>. where / section / squadKey / the pack's section escape '%', '|' and control characters
 *   as %XX. Family 17 is neither an outage-queue family (0-2) nor the ledger's (16): each parser refuses the others.
 *   T-889 fold 1 (review 3): a HOLDER line carries E_h too - a sequence reserved when it was written, right after the lift - and the
 *   key of the holder's squad record (a character); after a reload they tell whether the holder's own loaded state still has the item.
 *   T-889 fold 3 (re-check 2 of fold 2): placed - (none: a holder line, or a receiver's placement not written down yet) | <pre>,<got>:
 *   the receiver's placement as it really ended - x,y then name the square it ended on (an add may merge onto a stack or move to the
 *   first free square), got the stack there after it, pre what that square held before (0 empty). A line of an earlier shape (x1, a
 *   u:<uid> where - a uid is minted fresh at every load and names nothing after one) does not parse: it is kept on file and held, never
 *   settled. T-1181: such a line is moved to the side file pp.handover.unread (HandTakeUnread / HandSideText) - kept there, never
 *   deleted, and no longer counted toward the caps.
 *
 * Pure: no engine, no file, no network. Tested offline (src/coop-test, t889_*).
 */
#pragma once
/* T-889 fold 1 (review 2026-10-17): the mark rule in the verdict, the holder's own state after a reload (E_h), the pack path, returned
   lines kept until acknowledged (ACK), CLOSED 3 / 4, the parked give / take, the settle retry. */

#include <string>
#include <vector>
#include <cstddef>

namespace hovrec {

const int          kHandFamily   = 17;
const unsigned int kHandCap      = 256;    /* lines the file keeps; only SETTLED lines (closed / returned) are dropped to fit */
/* lines born of a hold (holdId != 0) are kept apart from kHandCap: settled ones stay kHoldLineKeepS (300 s) for the asker's retries, so
   1024 holds a steady 3.4 holds a second for the whole 300 s; past it the OLDEST settled hold-born line goes first (an open one never) */
const unsigned int kHoldLineCap = 1024;
const unsigned int kHandPerOther = 64;     /* T-1181: OPEN lines (held / in) the file keeps with any one other player */
const unsigned int kHandPerOtherOff = 0xFFFFFFFFu;   /* T-1181 review: no per-player limit - a give's receiver line (its item is already built; only the cap) */
inline std::string HandFile() { return "pp.handover"; }
/* T-1181: lines this build cannot read, moved out of pp.handover (same records folder) - kept, never read back, never deleted */
inline std::string HandSideFile() { return "pp.handover.unread"; }
const unsigned int kGameProtocol = 269;    /* the game-to-game protocol of this build (net/session.cpp kProtocolVersion asserts it; 269: a PRISON IN ends with the character that did the caging (prisonwire.h captorUid); a talk's PROMPT names up to 128 replies (talkwire.h kTalkMaxReplies, was 10), which a game of 268 refuses as malformed. 268: an ACT_RESULT may answer TAKEN (talkwire.h kTalkActTaken: another mod on the talker's game took the line over - nothing of it runs and the conversation goes on), which a game of 267 reads as a refusal and ends the conversation, and a talk's END names the line it is about for every end, by which the talker's game tells other mods of it; 267 = 266 with a new number, 266: a TALK of kind 9 PART (talkwire.h) carries what a line does to a listener another game runs; SLAVE's state byte says when the owner is a squad (slavewire.h kSlaveOwnerSquadBit); COMBATMODE carries a change number and is said again while the fight lasts (fightwish.h), and a STATE whose ranged mode is on ends with whom the character aims at and what it shows of the attack (statewire.h RangedAim), and an ITEM_MOVE of op 3 on a ground item takes units off that stack (groundsync.h GsUnitsOff), which a game of 265 only counts, and a pick-up whose bag is not stored yet says so (groundsync.h GsGoneSlot); a game of 265 sends it without the number, which this one refuses, so the pair SHIPS TOGETHER; 265 (unreleased): the runner's announcement (MSG_SQUAD_LEAD) and a refill's message (MSG_KEEPER_RESTOCK) set the money of a squad with a shop record that is no trader (shoprec.h HomeMoneyStep); a game of 264 takes the same messages and leaves that squad's money alone, so the pair SHIPS TOGETHER; 264 (unreleased): F2629 - a LAND's how 6 (holdwire.h kHowGround): the writer drops a held item on its ground for the asker, which a game of 263 refuses as out of range, so the pair SHIPS TOGETHER; 263 (unreleased): T-1579 - an item's game-data id (and its maker's, material's and colour's ids) is carried up to gameid.h kGameIdMax (255) characters in HAND (was 47), the capture block (was 48), the limb block (was 63), a pack path (was 95) and a shop request's strings (shopwire.h kMaxStr, was 96) and a worn kit's colour ids (garmentdetail.h kGarmentMaxColor, was 96; a longer one goes empty, never cut) - a game of 262 refuses such a message as malformed, so the pair SHIPS TOGETHER. 262 (unreleased): TAKEN_REFUSED answers a refused TAKEN with the refuser's gen and whether a body is live there or is its player character, which a game of 261 would never send, so the pair SHIPS TOGETHER; 261 (unreleased): TAKEN tells a character's previous runner the taker has its body, which a game of 260 would not answer, so the pair SHIPS TOGETHER; 260: message 75 (town prices) retired; a game of 259 sends it and waits for prices that never come; 259 T-1575 F2495 the dialogue lock key's index in CONTEXT; 258 T-1557 MSG_PRISON kind 13 OWNER ASK (prisonwire.h kPrisonOwnerAsk); 257 T-1533 D1 ground item ids in every ground name; 256 T-1533 F2434 a take commit's rest block (holdwire.h kHowRestKeep); 255 T-1533 design B step 1 the commit's dir flag (holdwire.h kDirCommitFlag); 254 T-1533 the hand-over message's RETURN kinds 5 / 6 (itemreturn.h); 253 T-578 the INTENT's walk-end block; 252 T-1429 s14 lock keys in the s17 member list) */


const unsigned int kMsgHandover  = 79;     /* MSG_ITEM_HANDOVER (net/transport.h, liveenvelope.h kInnerItemHandover assert it) */

const int kRoleSrc = 0, kRoleDst = 1;
const int kStHeld = 0, kStIn = 1, kStClosed = 2, kStReturned = 3;
const int kStGrounded = 4;   /* a hold line only: the hold ended with its item on the ground by its container */
const int kKindTake = 0, kKindGive = 1, kKindGround = 2, kKindBox = 3;
const int kKindTrade = 4;   /* T-1167 piece 3 build 2: an object a player trade's LOCK lifted (HandTradeLine, below) */
const int kKindHold = 5;    /* the writer of a container another player lifted an item out of: one line per HOLD (HandHoldLine, below) */
const int kKindCount = 6;
const int kVNone = -1, kVNot = 0, kVHolds = 1, kVUnknown = 2;

struct HandLine
{
    int                role;
    int                state;
    int                kind;
    int                askerSlot, holderSlot;   /* with reqId: the transfer id */
    int                otherSlot;               /* the other player of this line (the one QUERY / VERDICT / CLOSED go to) */
    unsigned int       reqId;
    long long          atUnix;
    std::string        where;                   /* u:<uid> | b:<box key> | g:<ground key> */
    std::string        section;
    int                x, y;
    std::string        squadKey;
    unsigned long long seqE;
    int                frozen;                  /* kVNone, else the frozen verdict */
    std::string        item;                    /* raw bytes */
    int                bagHas;                  /* T-889 fold 1 (review 9 / 14): the item sat inside a pack - the pack's section and square */
    std::string        bagSection;
    int                bagX, bagY;
    int                plHas, plPre, plGot;     /* T-889 fold 3 (F2): a receiver's placement as it really ended - x,y its square, plGot the
                                                   stack there after it, plPre what that square held before (0 empty); plHas 0 = not known */
    unsigned int       holdId;                  /* the HOLD this line was born of (0 none): a hold line's own id, or the commit's line it became */
    HandLine() : role(kRoleSrc), state(kStHeld), kind(kKindTake), askerSlot(-1), holderSlot(-1), otherSlot(-1), reqId(0), atUnix(0),
                 x(0), y(0), seqE(0), frozen(kVNone), bagHas(0), bagX(0), bagY(0), plHas(0), plPre(0), plGot(0), holdId(0u) {}
};

/* ---- small text helpers ---- */
inline void HrPutU(std::string* s, unsigned long long v)
{
    char b[24];
    int n = 0;
    do { b[n++] = (char)('0' + (int)(v % 10ULL)); v /= 10ULL; } while (v != 0ULL && n < 24);
    while (n > 0) *s += b[--n];
}
inline void HrPutI(std::string* s, long long v)
{
    if (v < 0) { *s += '-'; HrPutU(s, (unsigned long long)(-(v + 1)) + 1ULL); }
    else HrPutU(s, (unsigned long long)v);
}
/* decimal digits only, no leading zero (except "0" itself), at most `mx` */
inline int HrGetU(const std::string& t, unsigned long long mx, unsigned long long* out)
{
    if (t.empty() || t.size() > 20 || (t.size() > 1 && t[0] == '0')) return 0;
    unsigned long long v = 0ULL;
    for (std::string::size_type i = 0; i < t.size(); ++i)
    {
        if (t[i] < '0' || t[i] > '9') return 0;
        const unsigned long long d = (unsigned long long)(t[i] - '0');
        if (v > (mx - d) / 10ULL) return 0;
        v = v * 10ULL + d;
    }
    *out = v;
    return 1;
}
inline int HrGetInt(const std::string& t, int* out)
{
    if (t.empty()) return 0;
    const bool neg = (t[0] == '-');
    unsigned long long m = 0ULL;
    if (HrGetU(neg ? t.substr(1) : t, neg ? 2147483648ULL : 2147483647ULL, &m) == 0) return 0;
    if (neg && m == 0ULL) return 0;   /* "-0" is not a number this file writes */
    *out = neg ? (int)(-(long long)m) : (int)m;
    return 1;
}
inline char HrHexDigit(int v) { return (char)(v < 10 ? '0' + v : 'a' + (v - 10)); }
inline int HrHexValue(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
inline std::string HrToHex(const std::string& b)
{
    std::string s;
    for (std::string::size_type i = 0; i < b.size(); ++i)
    {
        const int v = (int)(unsigned char)b[i];
        s += HrHexDigit((v >> 4) & 0x0F);
        s += HrHexDigit(v & 0x0F);
    }
    return s;
}
inline int HrFromHex(const std::string& h, std::string* out)
{
    if ((h.size() % 2) != 0) return 0;
    std::string b;
    for (std::string::size_type i = 0; i + 1 < h.size(); i += 2)
    {
        const int hi = HrHexValue(h[i]), lo = HrHexValue(h[i + 1]);
        if (hi < 0 || lo < 0) return 0;
        b += (char)((hi << 4) | lo);
    }
    *out = b;
    return 1;
}
inline std::string HrEsc(const std::string& t)
{
    std::string s;
    for (std::string::size_type i = 0; i < t.size(); ++i)
    {
        const int v = (int)(unsigned char)t[i];
        if (t[i] == '%' || t[i] == '|' || v < 0x20 || v == 0x7F) { s += '%'; s += HrHexDigit((v >> 4) & 0x0F); s += HrHexDigit(v & 0x0F); }
        else s += t[i];
    }
    return s;
}
/* 0 for a cut escape, a bad hex digit, or a raw character HrEsc would have escaped */
inline int HrUnesc(const std::string& t, std::string* out)
{
    std::string s;
    for (std::string::size_type i = 0; i < t.size(); ++i)
    {
        const int v = (int)(unsigned char)t[i];
        if (t[i] == '|' || v < 0x20 || v == 0x7F) return 0;
        if (t[i] != '%') { s += t[i]; continue; }
        if (i + 2 >= t.size()) return 0;   /* a cut escape */
        const int hi = HrHexValue(t[i + 1]), lo = HrHexValue(t[i + 2]);
        if (hi < 0 || lo < 0) return 0;
        s += (char)((hi << 4) | lo);
        i += 2;
    }
    *out = s;
    return 1;
}
inline const char* RoleName(int r) { return r == kRoleSrc ? "src" : (r == kRoleDst ? "dst" : 0); }
inline const char* StateName(int s) { return s == kStHeld ? "held" : s == kStIn ? "in" : s == kStClosed ? "closed" : s == kStReturned ? "returned" : s == kStGrounded ? "grounded" : 0; }
inline const char* KindName(int k) { return k == kKindTake ? "take" : k == kKindGive ? "give" : k == kKindGround ? "ground" : k == kKindBox ? "box" : k == kKindTrade ? "trade" : k == kKindHold ? "hold" : 0; }
inline int NameIndex(const std::string& t, const char* (*nameOf)(int), int n)
{
    for (int i = 0; i < n; ++i) { const char* s = nameOf(i); if (s != 0 && t == s) return i; }
    return -1;
}
/* a line's role and state agree: a holder's line is held / closed / returned, a receiver's is in */
inline int RoleStateOk(int role, int state)
{
    if (role == kRoleSrc) return (state == kStHeld || state == kStClosed || state == kStReturned) ? 1 : 0;
    if (role == kRoleDst) return (state == kStIn) ? 1 : 0;
    return 0;
}
/* T-889 fold 3 (F1): A CHARACTER IS NAMED BY ITS SAVE-STABLE ID - the engine's own handle serial and type, "c:S=<serial>;T=<type>" (the
   squad records' S=<serial>;T=<type>, ownrec.h HandId), never by a uid (minted fresh at every load and on a region reload). "c:?" = the
   id could not be read when the line was written: it never resolves, so every look answers "not loaded" and every rebuild waits. */
inline std::string CharWhere(int serial, int type)
{
    std::string s = "c:S=";
    HrPutI(&s, (long long)serial);
    s += ";T=";
    HrPutI(&s, (long long)type);
    return s;
}
inline std::string CharWhereUnknown() { return "c:?"; }
/* 1 = "c:S=<int>;T=<int>" (*serial, *type may be 0); 0 for anything else, "c:?" included */
inline int CharIdParse(const std::string& w, int* serial, int* type)
{
    if (w.size() < 9 || w.compare(0, 4, "c:S=") != 0) return 0;
    const std::string::size_type sc = w.find(";T=", 4);
    if (sc == std::string::npos) return 0;
    int s = 0, ty = 0;
    if (HrGetInt(w.substr(4, sc - 4), &s) == 0 || HrGetInt(w.substr(sc + 3), &ty) == 0) return 0;
    if (serial != 0) *serial = s;
    if (type != 0) *type = ty;
    return 1;
}
/* c: (a character id, or c:?), b: (a box key), g: (a ground key). An earlier u:<uid> is refused: such a line names nothing after a load. */
inline int WhereOk(const std::string& w)
{
    if (w.size() < 3 || w[1] != ':') return 0;
    if (w[0] == 'b' || w[0] == 'g') return 1;
    if (w[0] == 'c') return (w == CharWhereUnknown() || CharIdParse(w, 0, 0) != 0) ? 1 : 0;
    return 0;
}
/* F2: a placement written down - only on a receiver's line, a square that held 0 or more before and more after */
inline int PlacedOk(int role, int plHas, int pre, int got)
{
    if (plHas == 0) return 1;
    return (role == kRoleDst && pre >= 0 && got > pre) ? 1 : 0;
}
inline int IsOpen(int state) { return (state == kStHeld || state == kStIn) ? 1 : 0; }
/* a line's shape: a hold line is a holder's (src), held until it ends in / closed / returned / grounded; every other kind keeps
   RoleStateOk (never grounded) */
inline int HandShapeOk(int role, int state, int kind)
{
    if (kind == kKindHold) return (role == kRoleSrc && state >= kStHeld && state <= kStGrounded) ? 1 : 0;
    return (state != kStGrounded && RoleStateOk(role, state) != 0) ? 1 : 0;
}
/* open: a hold line only while held (its `in` is a settled put-back); every other line by its state */
inline int IsOpenLine(int state, int kind) { return (kind == kKindHold) ? ((state == kStHeld) ? 1 : 0) : IsOpen(state); }

/* The item's bytes are written only while the hand-over is open: a rebuild, a return and a removal read them, all of an open line. A
   settled line answers by its state alone, and a big pack's bytes in every one of them would fill the player's record space. */
inline int HandKeepsItem(int state, int kind) { return IsOpenLine(state, kind); }

/* 0 (and *out untouched) for a role / state / kind out of range or in disagreement, a slot below 0, a negative time, a bad frozen
   value or a `where` that is not u: / b: / g:. The newline IS included. */
inline int HandLineFormat(const HandLine& l, std::string* out)
{
    if (out == 0 || KindName(l.kind) == 0 || HandShapeOk(l.role, l.state, l.kind) == 0 || WhereOk(l.where) == 0) return 0;
    if (l.kind == kKindHold && l.holdId == 0u) return 0;   /* a hold line names its hold */
    if (l.askerSlot < 0 || l.holderSlot < 0 || l.otherSlot < 0 || l.atUnix < 0 || l.frozen < kVNone || l.frozen > kVUnknown) return 0;
    if (l.bagHas != 0 && l.bagSection.empty()) return 0;   /* a pack path names the pack's section */
    if (PlacedOk(l.role, l.plHas, l.plPre, l.plGot) == 0) return 0;
    std::string p = (l.holdId != 0u) ? "x3|" : "x2|";
    p += RoleName(l.role); p += '|';
    p += StateName(l.state); p += '|';
    HrPutU(&p, (unsigned long long)l.askerSlot); p += '|';
    HrPutU(&p, (unsigned long long)l.holderSlot); p += '|';
    p += KindName(l.kind); p += '|';
    p += HrEsc(l.where); p += '|';
    p += HrEsc(l.section); p += '|';
    HrPutI(&p, (long long)l.x); p += '|';
    HrPutI(&p, (long long)l.y); p += '|';
    p += HrEsc(l.squadKey); p += '|';
    HrPutU(&p, l.seqE); p += '|';
    if (l.frozen == kVNone) p += '-'; else HrPutU(&p, (unsigned long long)l.frozen);
    p += '|';
    if (HandKeepsItem(l.state, l.kind) != 0) p += HrToHex(l.item);
    p += '|';
    if (l.bagHas == 0) p += '-';
    else { HrPutI(&p, (long long)l.bagX); p += ','; HrPutI(&p, (long long)l.bagY); p += ','; p += HrEsc(l.bagSection); }
    p += '|';
    if (l.plHas == 0) p += '-';
    else { HrPutI(&p, (long long)l.plPre); p += ','; HrPutI(&p, (long long)l.plGot); }
    if (l.holdId != 0u) { p += '|'; HrPutU(&p, (unsigned long long)l.holdId); }
    std::string s = "q1\t";
    HrPutU(&s, (unsigned long long)kHandFamily);
    s += "\tp";
    HrPutU(&s, (unsigned long long)l.otherSlot);
    s += '\t';
    HrPutU(&s, (unsigned long long)l.reqId);
    s += '\t';
    HrPutU(&s, (unsigned long long)l.atUnix);
    s += '\t';
    s += HrToHex(p);
    s += '\n';
    *out = s;
    return 1;
}

/* 0 on ANY malformed field (never half-read). A trailing CR / LF is stripped. */
inline int HandLineParse(const std::string& line, HandLine* out)
{
    if (out == 0) return 0;
    std::vector<std::string> f;
    std::string::size_type at = 0;
    for (;;)
    {
        const std::string::size_type tb = line.find('\t', at);
        if (tb == std::string::npos) { f.push_back(line.substr(at)); break; }
        f.push_back(line.substr(at, tb - at));
        at = tb + 1;
    }
    if (f.size() != 6 || f[0] != "q1") return 0;
    std::string hx = f[5];
    while (!hx.empty() && (hx[hx.size() - 1] == '\r' || hx[hx.size() - 1] == '\n')) hx.erase(hx.size() - 1);
    unsigned long long fam = 0ULL, id = 0ULL, when = 0ULL, other = 0ULL;
    if (HrGetU(f[1], 1000ULL, &fam) == 0 || fam != (unsigned long long)kHandFamily) return 0;
    if (f[2].size() < 2 || f[2][0] != 'p' || HrGetU(f[2].substr(1), 2147483647ULL, &other) == 0) return 0;
    if (HrGetU(f[3], 0xFFFFFFFFULL, &id) == 0) return 0;
    if (HrGetU(f[4], 0x7FFFFFFFFFFFFFFFULL, &when) == 0) return 0;
    std::string p;
    if (hx.empty() || HrFromHex(hx, &p) == 0) return 0;
    std::vector<std::string> g;
    at = 0;
    for (;;)
    {
        const std::string::size_type b = p.find('|', at);
        if (b == std::string::npos) { g.push_back(p.substr(at)); break; }
        g.push_back(p.substr(at, b - at));
        at = b + 1;
    }
    const int x3 = (g.size() == 17 && g[0] == "x3") ? 1 : 0;   /* x3: a line born of a hold (holdId last) */
    if (x3 == 0 && (g.size() != 16 || g[0] != "x2")) return 0;   /* T-889 fold 3: an earlier shape (x1, 15 fields) is never half-read */
    HandLine l;
    l.role = NameIndex(g[1], RoleName, 2);
    l.state = NameIndex(g[2], StateName, 5);
    if (l.role < 0 || l.state < 0) return 0;
    unsigned long long a = 0ULL, h = 0ULL, e = 0ULL;
    if (HrGetU(g[3], 2147483647ULL, &a) == 0 || HrGetU(g[4], 2147483647ULL, &h) == 0) return 0;
    l.kind = NameIndex(g[5], KindName, kKindCount);   /* T-1167 piece 3: 5 kinds (trade); a build of 4 refuses a trade line (unread side file) */
    if (l.kind < 0 || HandShapeOk(l.role, l.state, l.kind) == 0) return 0;
    if (HrUnesc(g[6], &l.where) == 0 || WhereOk(l.where) == 0) return 0;
    if (HrUnesc(g[7], &l.section) == 0) return 0;
    if (HrGetInt(g[8], &l.x) == 0 || HrGetInt(g[9], &l.y) == 0) return 0;
    if (HrUnesc(g[10], &l.squadKey) == 0) return 0;
    if (HrGetU(g[11], 0xFFFFFFFFFFFFFFFFULL, &e) == 0) return 0;
    if (g[12] == "-") l.frozen = kVNone;
    else if (g[12] == "0") l.frozen = kVNot;
    else if (g[12] == "1") l.frozen = kVHolds;
    else if (g[12] == "2") l.frozen = kVUnknown;
    else return 0;
    if (HrFromHex(g[13], &l.item) == 0) return 0;
    if (g[14] != "-")
    {   /* <x>,<y>,<escaped section>: the section may hold commas (escaped text) - only the first two split */
        const std::string::size_type c1 = g[14].find(',');
        const std::string::size_type c2 = (c1 == std::string::npos) ? std::string::npos : g[14].find(',', c1 + 1);
        if (c2 == std::string::npos) return 0;
        if (HrGetInt(g[14].substr(0, c1), &l.bagX) == 0 || HrGetInt(g[14].substr(c1 + 1, c2 - c1 - 1), &l.bagY) == 0) return 0;
        if (HrUnesc(g[14].substr(c2 + 1), &l.bagSection) == 0 || l.bagSection.empty()) return 0;
        l.bagHas = 1;
    }
    if (g[15] != "-")
    {   /* T-889 fold 3 (F2): <pre>,<got> */
        const std::string::size_type c = g[15].find(',');
        if (c == std::string::npos) return 0;
        if (HrGetInt(g[15].substr(0, c), &l.plPre) == 0 || HrGetInt(g[15].substr(c + 1), &l.plGot) == 0) return 0;
        l.plHas = 1;
        if (PlacedOk(l.role, l.plHas, l.plPre, l.plGot) == 0) return 0;
    }
    if (x3 != 0)
    {
        unsigned long long hid = 0ULL;
        if (HrGetU(g[16], 0xFFFFFFFFULL, &hid) == 0 || hid == 0ULL) return 0;
        l.holdId = (unsigned int)hid;
    }
    if (l.kind == kKindHold && l.holdId == 0u) return 0;
    l.askerSlot = (int)a; l.holderSlot = (int)h; l.otherSlot = (int)other;
    l.reqId = (unsigned int)id; l.atUnix = (long long)when; l.seqE = e;
    *out = l;
    return 1;
}

inline int SameTransfer(const HandLine& l, int asker, unsigned int reqId, int holder)
{
    return (l.askerSlot == asker && l.reqId == reqId && l.holderSlot == holder) ? 1 : 0;
}

/* The file's text -> every non-empty line, KEPT AS IT IS (a line this build cannot parse may be a later format); *bad counts those. */
inline void HandSplit(const std::string& text, std::vector<std::string>* all, int* bad)
{
    if (bad != 0) *bad = 0;
    std::string cur;
    for (std::string::size_type i = 0; i <= text.size(); ++i)
    {
        if (i < text.size() && text[i] != '\n') { cur += text[i]; continue; }
        while (!cur.empty() && cur[cur.size() - 1] == '\r') cur.erase(cur.size() - 1);
        if (!cur.empty())
        {
            HandLine l;
            if (HandLineParse(cur, &l) == 0 && bad != 0) ++*bad;
            if (all != 0) all->push_back(cur);
        }
        cur.clear();
    }
}
/* the index of the line of that transfer and role, -1 none */
inline int HandFind(const std::vector<std::string>& lines, int asker, unsigned int reqId, int holder, int role, HandLine* out)
{
    for (size_t i = 0; i < lines.size(); ++i)
    {
        HandLine l;
        if (HandLineParse(lines[i], &l) == 0 || l.role != role || SameTransfer(l, asker, reqId, holder) == 0) continue;
        if (out != 0) *out = l;
        return (int)i;
    }
    return -1;
}
/* THE CAP: the oldest CLOSED lines go first; open lines, RETURNED lines (T-889 fold 1, review 10: kept until the receiver acknowledges
   their CLOSED 2 - a lost CLOSED 2 is asked about again) and lines this build cannot read are never dropped (T-1181: the loader
   moves those to the side file, HandTakeUnread). 1 = the file fits `cap`; 0 = it does not (only lines that are kept would be left
   over it). *dropped = lines removed. */
inline int CapDrops(int state) { return (state == kStClosed) ? 1 : 0; }
inline int HandFit(std::vector<std::string>* lines, unsigned int cap, int* dropped)
{
    if (dropped != 0) *dropped = 0;
    size_t plain = 0, born = 0;
    for (size_t i = 0; i < lines->size(); ++i) { HandLine l; if (HandLineParse((*lines)[i], &l) != 0 && l.holdId != 0u) ++born; else ++plain; }
    for (size_t i = 0; i < lines->size() && plain > (size_t)cap; )
    {   /* the ordinary lines: kHandCap, the oldest closed first */
        HandLine l;
        if (HandLineParse((*lines)[i], &l) != 0 && l.holdId == 0u && CapDrops(l.state) != 0)
        {
            lines->erase(lines->begin() + (std::vector<std::string>::difference_type)i);
            --plain;
            if (dropped != 0) ++*dropped;
            continue;
        }
        ++i;
    }
    for (size_t i = 0; i < lines->size() && born > (size_t)kHoldLineCap; )
    {   /* the lines born of a hold: their own room, the oldest settled first (a hold line not held, a commit's line closed) */
        HandLine l;
        if (HandLineParse((*lines)[i], &l) != 0 && l.holdId != 0u && (l.kind == kKindHold ? l.state != kStHeld : l.state == kStClosed))
        {
            lines->erase(lines->begin() + (std::vector<std::string>::difference_type)i);
            --born;
            if (dropped != 0) ++*dropped;
            continue;
        }
        ++i;
    }
    return (plain <= (size_t)cap && born <= (size_t)kHoldLineCap) ? 1 : 0;
}
/* T-1181: the OPEN lines (held / in) with other player `otherSlot`, the line at index `skip` not counted (-1 none) */
inline unsigned int HandOpenWith(const std::vector<std::string>& lines, int otherSlot, int skip)
{
    unsigned int n = 0;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        HandLine l;
        if ((int)i != skip && HandLineParse(lines[i], &l) != 0 && l.otherSlot == otherSlot && IsOpenLine(l.state, l.kind) != 0) ++n;
    }
    return n;
}
/* The line of the same transfer and role replaced, or appended; then the cap. 1 done; 0 the line would not format; -1 it does not
   fit (the vector is then as it was). T-1181: -2 = a NEW open line with a player who already has `perOther` open lines here (one
   player's lines that never end cannot fill the file for everyone; the vector is as it was). A line rewritten in place is new only
   when the line it replaces was not open - an open line already on file is always rewritten. */
inline int HandUpsert(std::vector<std::string>* lines, const HandLine& l, unsigned int cap, unsigned int perOther = kHandPerOther)
{
    std::string s;
    if (HandLineFormat(l, &s) == 0) return 0;
    while (!s.empty() && (s[s.size() - 1] == '\n' || s[s.size() - 1] == '\r')) s.erase(s.size() - 1);
    std::vector<std::string> v = *lines;
    HandLine was;
    const int at = HandFind(v, l.askerSlot, l.reqId, l.holderSlot, l.role, &was);
    if (IsOpenLine(l.state, l.kind) != 0 && (at < 0 || IsOpenLine(was.state, was.kind) == 0) && HandOpenWith(v, l.otherSlot, at) >= perOther) return -2;
    if (at >= 0) v[(size_t)at] = s; else v.push_back(s);
    if (HandFit(&v, cap, 0) == 0) return -1;
    lines->swap(v);
    return 1;
}
/* 1 removed, 0 there was none */
inline int HandRemove(std::vector<std::string>* lines, int asker, unsigned int reqId, int holder, int role)
{
    const int at = HandFind(*lines, asker, reqId, holder, role, 0);
    if (at < 0) return 0;
    lines->erase(lines->begin() + (std::vector<std::string>::difference_type)at);
    return 1;
}
/* ---- THE HOLD LINE: the writer of a container another player lifted an item out of (a HOLD, holdwire.h) writes ONE line per hold,
   kind hold, keyed by the hold's id (asker slot, hold id, holder slot), BEFORE its grant goes out, and settles it in the same step as
   every road that ends the hold: in (handed back into a container - its own square, another box of a land, the box at a save),
   grounded (on the ground at the feet or at the box), closed (a keep land: the asker's own copy is the item), returned (a commit's
   serve rolled back while the line was still the hold's). A commit SERVED from the whole hold turns the line into the commit's own
   `held` line (its request id, the hold id kept in holdId) in one write - one line, settled after by the hand-over's own roads
   (closed / returned). A commit's answer for a hold with no row is read from this line (HandHoldOutcome). No QUERY, VERDICT or CLOSED
   is ever sent for a hold line. ---- */
inline int HandIsHold(const HandLine& l) { return (l.kind == kKindHold) ? 1 : 0; }
inline HandLine HandHoldLine(int asker, unsigned int holdId, int holder, long long atUnix, const std::string& where, const std::string& section, int x, int y)
{
    HandLine l;
    l.role = kRoleSrc; l.state = kStHeld; l.kind = kKindHold;
    l.askerSlot = asker; l.holderSlot = holder; l.otherSlot = asker; l.reqId = holdId; l.holdId = holdId; l.atUnix = atUnix;
    l.where = where; l.section = section; l.x = x; l.y = y;
    return l;
}
/* the line of hold `holdId` (asker, holder): the commit's line it became first, else the hold line; its index, -1 none */
inline int HandFindHold(const std::vector<std::string>& lines, int asker, unsigned int holdId, int holder, HandLine* out)
{
    int hold = -1;
    HandLine hl;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        HandLine l;
        if (holdId == 0u || HandLineParse(lines[i], &l) == 0 || l.role != kRoleSrc || l.holdId != holdId || l.askerSlot != asker || l.holderSlot != holder) continue;
        if (HandIsHold(l) == 0) { if (out != 0) *out = l; return (int)i; }
        if (hold < 0) { hold = (int)i; hl = l; }
    }
    if (hold >= 0 && out != 0) *out = hl;
    return hold;
}
/* the hold line set to a settled `state` (in / closed / returned / grounded) at `atUnix` (the prune counts from it). 1 changed; 0 no
   hold line, or it is settled already (its first end is the one that happened - never rewritten); -1 it would not format */
inline int HandHoldSettle(std::vector<std::string>* lines, int asker, unsigned int holdId, int holder, int state, long long atUnix)
{
    for (size_t i = 0; i < lines->size(); ++i)
    {
        HandLine l;
        if (HandLineParse((*lines)[i], &l) == 0 || HandIsHold(l) == 0 || l.holdId != holdId || l.askerSlot != asker || l.holderSlot != holder) continue;
        if (l.state != kStHeld) return 0;
        if (state == kStHeld) return -1;
        l.state = state; l.atUnix = atUnix;
        std::string s;
        if (HandLineFormat(l, &s) == 0) return -1;
        while (!s.empty() && (s[s.size() - 1] == '\n' || s[s.size() - 1] == '\r')) s.erase(s.size() - 1);
        (*lines)[i] = s;
        return 1;
    }
    return 0;
}
/* A COMMIT SERVED FROM THE WHOLE HOLD: the hold line goes and the commit's line `c` (holdId set) is written in the same change of
   `lines` - one line. HandUpsert's answers (1, 0, -1, -2); on any but 1 `lines` is as it was. */
inline int HandHoldToCommit(std::vector<std::string>* lines, const HandLine& c, unsigned int cap, unsigned int perOther = kHandPerOther)
{
    std::vector<std::string> v = *lines;
    for (size_t i = 0; i < v.size(); ++i)
    {
        HandLine l;
        if (HandLineParse(v[i], &l) != 0 && HandIsHold(l) != 0 && l.holdId == c.holdId && l.askerSlot == c.askerSlot && l.holderSlot == c.holderSlot)
        { v.erase(v.begin() + (std::vector<std::string>::difference_type)i); break; }
    }
    const int u = HandUpsert(&v, c, cap, perOther);
    if (u == 1) lines->swap(v);
    return u;
}
/* THE PRUNE: a settled line born of a hold (a hold line not held; a commit's line closed) is kept `keepS` seconds from its time - the
   asker's retry window (holdwire.h kHoldLineKeepS) - then dropped; the cap never drops one sooner (HandFit). A hold line still held
   that was written before `openedBefore` (this process's start) belongs to a process that is gone with its row: every save that
   process wrote holds the item in its container (HdSaveBegin puts a held item back for the save), so it is settled in at `nowUnix`.
   Returns the lines changed. */
inline int HandHoldPrune(std::vector<std::string>* lines, long long nowUnix, long long keepS, long long openedBefore)
{
    int n = 0;
    for (size_t i = 0; i < lines->size(); )
    {
        HandLine l;
        if (HandLineParse((*lines)[i], &l) == 0 || l.holdId == 0u) { ++i; continue; }
        const int settled = (HandIsHold(l) != 0) ? ((l.state != kStHeld) ? 1 : 0) : ((l.state == kStClosed) ? 1 : 0);
        if (settled != 0 && nowUnix - l.atUnix >= keepS)
        {
            lines->erase(lines->begin() + (std::vector<std::string>::difference_type)i);
            ++n;
            continue;
        }
        if (HandIsHold(l) != 0 && l.state == kStHeld && l.atUnix < openedBefore)
        {
            l.state = kStIn; l.atUnix = nowUnix;
            std::string s;
            if (HandLineFormat(l, &s) != 0)
            {
                while (!s.empty() && (s[s.size() - 1] == '\n' || s[s.size() - 1] == '\r')) s.erase(s.size() - 1);
                (*lines)[i] = s;
                ++n;
            }
        }
        ++i;
    }
    return n;
}
/* what the line of a hold says about its end, for a commit's answer (holdwire.h CommitAnswerFromLine, the same values) */
const int kHoNone = 0, kHoOpen = 1, kHoServed = 2, kHoReturned = 3, kHoGrounded = 4;
inline int HandHoldOutcome(int found, const HandLine& l)
{
    if (found == 0) return kHoNone;
    if (HandIsHold(l) == 0) return (l.state == kStReturned) ? kHoReturned : kHoServed;   /* the commit's line: held / closed = served */
    if (l.state == kStHeld) return kHoOpen;
    if (l.state == kStGrounded) return kHoGrounded;
    if (l.state == kStClosed) return kHoServed;   /* a keep land: the asker's own copy is the item */
    return kHoReturned;   /* in / returned: the item is in its container here */
}
/* T-1181: THE LINES THIS BUILD CANNOT READ leave the file (an earlier shape, a later format, a damaged line): they never settle, so
   kept here they only count toward the caps. Moved, in their order, from *lines to *unread (appended); returns how many. */
inline int HandTakeUnread(std::vector<std::string>* lines, std::vector<std::string>* unread)
{
    int n = 0;
    for (size_t i = 0; i < lines->size(); )
    {
        HandLine l;
        if (HandLineParse((*lines)[i], &l) != 0) { ++i; continue; }
        unread->push_back((*lines)[i]);
        lines->erase(lines->begin() + (std::vector<std::string>::difference_type)i);
        ++n;
    }
    return n;
}
/* T-1181: the side file's new text - its text as read, then every moved line it does not hold yet (a move whose rewrite of
   pp.handover failed moves the same line again: it is written once). *added = lines appended. Nothing is ever taken out.
   T-1181 review: a moved line is matched only against the side file's lines as read, each of them at most once - two identical
   lines moved together are both kept (a line added during this move never stands for another). */
inline std::string HandSideText(const std::string& sideText, const std::vector<std::string>& unread, int* added)
{
    if (added != 0) *added = 0;
    std::vector<std::string> have;
    HandSplit(sideText, &have, 0);
    std::vector<char> matched(have.size(), 0);
    std::string s = sideText;
    if (!s.empty() && s[s.size() - 1] != '\n') s += '\n';
    for (size_t i = 0; i < unread.size(); ++i)
    {
        if (unread[i].empty()) continue;
        bool dup = false;
        for (size_t k = 0; k < have.size() && !dup; ++k) if (matched[k] == 0 && have[k] == unread[i]) { matched[k] = 1; dup = true; }
        if (dup) continue;
        s += unread[i]; s += '\n';
        if (added != 0) ++*added;
    }
    return s;
}
/* the largest seqE any line carries (the records sequence restarts from the index at open; a reserved E must stay below every later record) */
inline unsigned long long HandMaxSeq(const std::vector<std::string>& lines)
{
    unsigned long long m = 0ULL;
    for (size_t i = 0; i < lines.size(); ++i) { HandLine l; if (HandLineParse(lines[i], &l) != 0 && l.seqE > m) m = l.seqE; }
    return m;
}

/* ---- T-1181 `handtest` lever (TEST-ONLY, items.cpp HandTestCommand): a run cannot pre-fill a records file, so this lever puts
   pp.handover into the states the T-1181 limits act on, through HovPut (the caps apply) and the file helper ----
   THE LEVER'S LINES name the asker and holder slot kHandTestSlot, above every slot a game can hold (slotwire.h kSlotMax 1023). A
   real transfer id is (asker, request id, holder) with this game or the other player as asker and holder, and request ids start
   from a random 32-bit base each launch (reqserial.h) - so no request id range alone is safe, but this holder slot is: no real
   hand-over ever names it. Such a line stays OPEN while its other player is in the world: the settle loop's QUERY goes to that
   player, whose game answers nothing (a holder line's QUERY: only the holder the transfer names may ask; a receiver line's QUERY:
   no holder line there, and that game is not the holder named) - and a line naming a slot no player holds is never asked at all.
   It carries no item bytes, no squad record and no E, so nothing is ever rebuilt or looked up from it. Request ids 1, 2, ... */
const int kHandTestSlot = 7357;
inline int HandIsTest(const HandLine& l) { return (l.askerSlot == kHandTestSlot && l.holderSlot == kHandTestSlot) ? 1 : 0; }
/* role kRoleDst (an `in` line, the default) or kRoleSrc (a `held` line), open, with player `otherSlot` */
inline HandLine HandTestLine(int role, int otherSlot, unsigned int reqId, long long atUnix)
{
    HandLine l;
    l.role = (role == kRoleSrc) ? kRoleSrc : kRoleDst;
    l.state = (l.role == kRoleSrc) ? kStHeld : kStIn;
    l.kind = kKindBox;
    l.askerSlot = kHandTestSlot; l.holderSlot = kHandTestSlot; l.otherSlot = otherSlot;
    l.reqId = reqId; l.atUnix = atUnix;
    l.where = "b:handtest"; l.section = "handtest";
    return l;
}
/* THE LEVER'S UNREADABLE LINE: the q1 envelope of family 17 around an x1 payload - the earlier shape this format names as never read
   (HandLineParse refuses any payload but x2 with 16 fields) - marked "handtest" and numbered n */
inline std::string HandTestUnreadLine(unsigned int n, long long atUnix)
{
    std::string p = "x1|handtest|";
    HrPutU(&p, (unsigned long long)n);
    std::string s = "q1\t";
    HrPutU(&s, (unsigned long long)kHandFamily);
    s += "\tp";
    HrPutU(&s, (unsigned long long)kHandTestSlot);
    s += '\t';
    HrPutU(&s, (unsigned long long)n);
    s += '\t';
    HrPutU(&s, (unsigned long long)(atUnix < 0 ? 0 : atUnix));
    s += '\t';
    s += HrToHex(p);
    return s;
}
/* its number (>= 1), 0 = not a line HandTestUnreadLine made */
inline unsigned int HandTestUnreadNo(const std::string& line)
{
    std::string head = "q1\t";
    HrPutU(&head, (unsigned long long)kHandFamily);
    head += "\tp";
    HrPutU(&head, (unsigned long long)kHandTestSlot);
    head += '\t';
    if (line.compare(0, head.size(), head) != 0) return 0;
    const std::string::size_type tb = line.rfind('\t');
    std::string hx = line.substr(tb + 1), p;
    while (!hx.empty() && (hx[hx.size() - 1] == '\r' || hx[hx.size() - 1] == '\n')) hx.erase(hx.size() - 1);
    const std::string mark = "x1|handtest|";
    if (HrFromHex(hx, &p) == 0 || p.compare(0, mark.size(), mark) != 0) return 0;
    unsigned long long v = 0ULL;
    if (HrGetU(p.substr(mark.size()), 0xFFFFFFFFULL, &v) == 0 || v == 0ULL) return 0;
    return (unsigned int)v;
}
/* the next request id (fill) or unreadable line number (unread) - one past the largest of the lever's own in `lines` */
inline unsigned int HandTestNextId(const std::vector<std::string>& lines)
{
    unsigned int m = 0;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        HandLine l;
        if (HandLineParse(lines[i], &l) != 0) { if (HandIsTest(l) != 0 && l.reqId > m) m = l.reqId; }
        else { const unsigned int n = HandTestUnreadNo(lines[i]); if (n > m) m = n; }
    }
    return (m == 0xFFFFFFFFu) ? 0xFFFFFFFFu : m + 1u;
}
/* clear-test: the lever's own lines (readable and unreadable) taken out; every other line kept, in order. Returns how many. */
inline int HandTestStrip(std::vector<std::string>* lines)
{
    int n = 0;
    for (size_t i = 0; i < lines->size(); )
    {
        HandLine l;
        const int mine = (HandLineParse((*lines)[i], &l) != 0) ? HandIsTest(l) : (HandTestUnreadNo((*lines)[i]) != 0 ? 1 : 0);
        if (mine == 0) { ++i; continue; }
        lines->erase(lines->begin() + (std::vector<std::string>::difference_type)i);
        ++n;
    }
    return n;
}
/* count: the file's lines by role and state, the unreadable ones, the lever's, and the OPEN lines per other player (by slot) -
   "lines=.. src.held=.. src.closed=.. src.returned=.. dst.in=.. unreadable=.. lever=.. open=p<slot>:<n>,..." ("open=none") */
inline std::string HandTallyText(const std::vector<std::string>& lines)
{
    unsigned long long held = 0, closed = 0, ret = 0, in = 0, bad = 0, test = 0;
    std::vector<int> slot;
    std::vector<unsigned long long> open;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        HandLine l;
        if (HandLineParse(lines[i], &l) == 0) { ++bad; continue; }
        if (HandIsTest(l) != 0) ++test;
        if (l.role == kRoleDst) ++in; else if (l.state == kStHeld) ++held; else if (l.state == kStClosed) ++closed; else ++ret;
        if (IsOpenLine(l.state, l.kind) == 0) continue;
        size_t k = 0;
        while (k < slot.size() && slot[k] < l.otherSlot) ++k;
        if (k < slot.size() && slot[k] == l.otherSlot) { ++open[k]; continue; }
        slot.insert(slot.begin() + (std::vector<int>::difference_type)k, l.otherSlot);
        open.insert(open.begin() + (std::vector<unsigned long long>::difference_type)k, 1ULL);
    }
    std::string s = "lines=";
    HrPutU(&s, (unsigned long long)lines.size());
    s += " src.held="; HrPutU(&s, held);
    s += " src.closed="; HrPutU(&s, closed);
    s += " src.returned="; HrPutU(&s, ret);
    s += " dst.in="; HrPutU(&s, in);
    s += " unreadable="; HrPutU(&s, bad);
    s += " lever="; HrPutU(&s, test);
    s += " open=";
    if (slot.empty()) s += "none";
    for (size_t k = 0; k < slot.size(); ++k)
    {
        if (k != 0) s += ',';
        s += 'p'; HrPutI(&s, (long long)slot[k]); s += ':'; HrPutU(&s, open[k]);
    }
    return s;
}

/* ---- the decisions ---- */
/* AFTER A LOAD: does the receiver hold the item? Its loaded own squad record (appliedSeq: OwnOverlayAppliedSeq of the line's squad key)
   was written at or after E, or the save was ASKED FOR at or after E (markSeq: the save mark, g_ownSeq at the save request). E is
   reserved (++seq) at the placement, so a save asked for after the placement and before any record has mark == E: it counts. E 0 =
   none known: 0. The P14 fold 1 pattern (store.cpp OwnOverlayAppliedSeq; build.cpp BdMatsLedgerApply). */
/* T-1578 fold M3 (owner: the server always wins): a record applied at this load is what the loaded state is - it decides alone; the
   save's mark is read only when no record was applied (the save is the backup). */
inline int HoldsAfterLoad(unsigned long long appliedSeq, unsigned long long markSeq, unsigned long long E)
{
    if (E == 0ULL) return 0;
    if (appliedSeq != 0ULL) return appliedSeq >= E ? 1 : 0;
    return markSeq >= E ? 1 : 0;
}
/* the appliedSeq of one person: fromSave 1 = this load copied him into his squad from the save's file - he carries the save's items, so no
   record speaks for him (0: the save's mark decides) and his squad's record, squadSeq, never does */
inline unsigned long long AppliedSeqOf(int fromSave, unsigned long long squadSeq) { return fromSave != 0 ? 0ULL : squadSeq; }
/* THE RECEIVER'S ANSWER to a QUERY about one transfer.
   haveIn: an `in` line of that transfer; frozen: its frozen verdict (kVNone none); liveSinceLoad: the line was written in this process
   since its last load (a live placement); holdsAfterLoad: HoldsAfterLoad for it; squadKnown: the line names a squad record (a box has
   none - its record is not this game's); markRule: the last load ran under the MARK rule (T-889 fold 1, review 2: only then does a
   save mark below E mean the save predates the placement - a load by the quicksave-time rule or the all rule has no mark and skips
   records older than the save, so the save itself may hold the item: unknown); writerOn / fileReadable: the records writer is on and
   pp.handover could be read. */
inline int Verdict(int haveIn, int frozen, int liveSinceLoad, int holdsAfterLoad, int squadKnown, int markRule, int writerOn, int fileReadable)
{
    if (fileReadable == 0) return kVUnknown;
    if (haveIn != 0)
    {
        if (frozen == kVHolds || frozen == kVNot) return frozen;
        if (liveSinceLoad != 0) return kVHolds;
        if (squadKnown == 0) return kVUnknown;
        if (holdsAfterLoad != 0) return kVHolds;
        return (markRule != 0) ? kVNot : kVUnknown;
    }
    return (writerOn != 0) ? kVNot : kVUnknown;
}
/* a pickup from another game's ground writes no `in` line: while its PLACED waits for the bag to be stored (placedWaits), the answer is
   "unknown" - the holder keeps the item and its line, and asks again. verdict: the answer otherwise. */
inline int WaitingVerdict(int placedWaits, int verdict) { return placedWaits != 0 ? kVUnknown : verdict; }
/* T-889 fold 1 (review 7): an `in` line's unknown answer is settled by looking: live 1 = the item is at the line's place in the
   receiver's loaded character / box now (holds), 0 = that character / box is loaded and the item is not in it (not placed), -1 = not
   loaded here (still unknown - asked again). Any other answer, or no `in` line, is left as it is. */
inline int ResolveUnknownLive(int verdict, int haveIn, int live)
{
    if (verdict != kVUnknown || haveIn == 0) return verdict;
    if (live == 1) return kVHolds;
    if (live == 0) return kVNot;
    return kVUnknown;
}
/* T-889 fold 1 (review 6): a receiver with NO line because its records writer is off answers from memory: placed live in this process
   since its last load -> holds; otherwise it truly cannot know -> unknown. */
inline int VerdictNoLines(int placedLiveThisLoad) { return (placedLiveThisLoad != 0) ? kVHolds : kVUnknown; }
/* The first after-load look at an `in` line FREEZES a 0 / 1 into it: a record written later cannot flip it. A live answer (the line
   written since the last load) is not frozen - it is the placement itself. */
inline int VerdictFreezes(int haveIn, int frozen, int liveSinceLoad, int verdict)
{
    return (haveIn != 0 && frozen == kVNone && liveSinceLoad == 0 && (verdict == kVHolds || verdict == kVNot)) ? 1 : 0;
}
/* T-889 fold 1 (review 3): DOES THE HOLDER'S OWN STATE STILL HAVE THE ITEM? E_h was reserved right after the lift, so a record of the
   holder's squad at or past E_h was written after the lift (it lacks the item), and a save asked for at or after E_h too.
   lineLive: the line was written in this process since its last load (no reload since the lift: the live state lacks it).
   squadKnown: the line names the holder's squad record (a character; a box / the ground has no record of this game's here).
   Under the mark rule a record below E_h, or the save itself (mark below E_h), predates the lift: HAS. Under the other rules a
   record that was applied is newer than the save, so one below E_h HAS; with none applied the save decides, and it is unknown. */
const int kHsLacks = 0, kHsHas = 1, kHsUnknown = 2;
inline int HolderStateAfterLoad(int lineLive, unsigned long long eh, int squadKnown, unsigned long long appliedSeq, int markRule, unsigned long long markSeq)
{
    if (lineLive != 0) return kHsLacks;
    if (eh == 0ULL || squadKnown == 0) return kHsUnknown;
    if (appliedSeq != 0ULL) return appliedSeq >= eh ? kHsLacks : kHsHas;   /* T-1578 fold M3: an applied record decides alone */
    if (markRule != 0) return (markSeq >= eh) ? kHsLacks : kHsHas;       /* no record applied: the save (its mark) */
    return kHsUnknown;
}
/* THE HOLDER'S ACTION on a verdict for its `held` line. haveLiveObject: a row still keeps the object (in no inventory: no reload since);
   holderState: HolderStateAfterLoad; liveHere: -1 the line's place is not loaded here, 0 the item is not there, 1 it is (looked at
   only when it decides). Holds: close - after removing the holder's own reloaded copy when its state HAS it (wait while it is not
   loaded), or the copy found at the line's very square when its state is unknown (wait while not loaded). Not placed: restore the live object; the state
   HAS it - close with no rebuild; LACKS it - rebuild; unknown - rebuild only when it is not found at the line's place (wait while
   not loaded). Unknown verdict: keep. */
const int kActKeep = 0, kActClose = 1, kActRestoreLive = 2, kActRebuild = 3, kActRemoveThenClose = 4, kActCloseNoRebuild = 5;
inline int HolderAction(int lineState, int verdict, int haveLiveObject, int holderState, int liveHere)
{
    if (lineState != kStHeld || (verdict != kVHolds && verdict != kVNot)) return kActKeep;
    if (haveLiveObject != 0) return (verdict == kVHolds) ? kActClose : kActRestoreLive;
    if (verdict == kVHolds)
    {
        if (holderState == kHsLacks) return kActClose;
        if (liveHere < 0) return kActKeep;   /* its place is not loaded: removed (or found absent) when it is */
        return (liveHere != 0) ? kActRemoveThenClose : kActClose;
    }
    if (holderState == kHsHas) return kActCloseNoRebuild;
    if (holderState == kHsLacks) return kActRebuild;
    if (liveHere < 0) return kActKeep;
    return (liveHere != 0) ? kActCloseNoRebuild : kActRebuild;
}
/* ---- T-1167 piece 3 build 2: A PLAYER TRADE'S LIFTED OBJECTS ----
   A trade's LOCK lifts the offered units out of this game's character into no inventory and writes ONE `held` line per lifted object
   (role src, kind trade), its bytes (the ITEM_CONFIRM body every line carries) and E_h, before LOCKED goes. THE KEY: the transfer id
   of a trade line is (kHandTradeSlot, n, kHandTradeSlot) - asker and holder both kHandTradeSlot, above every slot a game can hold
   (slotwire.h kSlotMax 1023) and not the handtest lever's kHandTestSlot - so no live hand-over's (asker, request id, holder), whose
   slots are real slots, can ever equal it, whatever its request id; n is one past the largest n of the trade lines on file
   (HandTradeNextId), so two trade lines never share one either. The trade's own 64-bit id and the object's place in its LOCKED body
   list ride in the section field, "t:<trade id>:<index>" (TradeSection): the lines are found by the trade id, never by n. otherSlot
   is the other player of the trade. QUERY / VERDICT / CLOSED never go for a trade line: the world server's one decision replaces
   them (items.cpp HovTick and the handlers skip kKindTrade). Given back on ABORT: closed (droppable by the cap, never re-sent). */
const int kHandTradeSlot = 7358;
inline int HandIsTrade(const HandLine& l) { return (l.kind == kKindTrade) ? 1 : 0; }
inline std::string TradeSection(unsigned long long tradeId, unsigned int index)
{
    std::string s = "t:";
    HrPutU(&s, tradeId); s += ':'; HrPutU(&s, (unsigned long long)index);
    return s;
}
/* 1 = "t:<id>:<index>" with an id above 0 - T-1167 piece 3 fold 1: optionally followed by ":<before>:<after>:<section>" (TradeSectionAt) */
inline int TradeSectionParse(const std::string& t, unsigned long long* tradeId, unsigned int* index)
{
    if (t.size() < 5 || t.compare(0, 2, "t:") != 0) return 0;
    const std::string::size_type c = t.find(':', 2);
    if (c == std::string::npos) return 0;
    const std::string::size_type d = t.find(':', c + 1);
    if (d != std::string::npos && d + 1 >= t.size()) return 0;
    unsigned long long id = 0ULL, ix = 0ULL;
    if (HrGetU(t.substr(2, c - 2), 0xFFFFFFFFFFFFFFFFULL, &id) == 0 || id == 0ULL
        || HrGetU(d == std::string::npos ? t.substr(c + 1) : t.substr(c + 1, d - c - 1), 0xFFFFFFFFULL, &ix) == 0) return 0;
    if (tradeId != 0) *tradeId = id;
    if (index != 0) *index = (unsigned int)ix;
    return 1;
}
/* one lifted object's line: where = the character's save-stable id (CharWhere), squadKey its squad record, eh reserved right after the
   lift, item the object's bytes */
inline HandLine HandTradeLine(unsigned long long tradeId, unsigned int index, unsigned int n, int otherSlot, long long atUnix,
                              const std::string& where, const std::string& squadKey, unsigned long long eh, const std::string& item)
{
    HandLine l;
    l.role = kRoleSrc; l.state = kStHeld; l.kind = kKindTrade;
    l.askerSlot = kHandTradeSlot; l.holderSlot = kHandTradeSlot; l.otherSlot = otherSlot;
    l.reqId = n; l.atUnix = atUnix;
    l.where = where; l.section = TradeSection(tradeId, index); l.squadKey = squadKey; l.seqE = eh; l.item = item;
    return l;
}
/* the next n - one past the largest of the trade lines in `lines`; 0 = none left (the 32-bit range is used up) */
inline unsigned int HandTradeNextId(const std::vector<std::string>& lines)
{
    unsigned int m = 0;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        HandLine l;
        if (HandLineParse(lines[i], &l) != 0 && HandIsTrade(l) != 0 && l.askerSlot == kHandTradeSlot && l.reqId > m) m = l.reqId;
    }
    return (m == 0xFFFFFFFFu) ? 0u : m + 1u;
}
/* the indexes in `lines` of trade `tradeId`'s lines (open or not), in file order */
inline std::vector<size_t> HandTradeLinesOf(const std::vector<std::string>& lines, unsigned long long tradeId)
{
    std::vector<size_t> v;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        HandLine l; unsigned long long id = 0ULL;
        if (HandLineParse(lines[i], &l) != 0 && HandIsTrade(l) != 0 && TradeSectionParse(l.section, &id, 0) != 0 && id == tradeId) v.push_back(i);
    }
    return v;
}
/* ALL of one trade's lines added in one change of `lines` (the caller writes the file once): each a NEW open trade line - a line of
   that key already on file refuses the whole set (it never rewrites one); then the cap (open lines are never dropped). No per-player
   limit: the set is all or nothing, and the lock refuses when it does not fit. 1 added; 0 a line would not format or is not a new
   open trade line; -1 it does not fit the cap (the vector is then as it was). */
inline int HandTradeAddAll(std::vector<std::string>* lines, const std::vector<HandLine>& add, unsigned int cap)
{
    std::vector<std::string> v = *lines;
    for (size_t i = 0; i < add.size(); ++i)
    {
        const HandLine& l = add[i];
        std::string s;
        if (HandIsTrade(l) == 0 || l.state != kStHeld || l.askerSlot != kHandTradeSlot || HandLineFormat(l, &s) == 0) return 0;
        if (HandFind(v, l.askerSlot, l.reqId, l.holderSlot, l.role, 0) >= 0) return 0;
        while (!s.empty() && (s[s.size() - 1] == '\n' || s[s.size() - 1] == '\r')) s.erase(s.size() - 1);
        v.push_back(s);
    }
    if (HandFit(&v, cap, 0) == 0) return -1;
    lines->swap(v);
    return 1;
}
/* one trade's OPEN lines set closed in one change of `lines` (the give-back; fold 1: also the end of a COMMIT once this game's record
   holds it); returns how many changed (0: none open - a repeat). Fold 1: the trade's marks (role dst, HandTradeMarkLine - a placed or a
   give-back mark) are taken out with them: they only served the trade until its end. Fold 2 (re-check p3f1 HIGH): the receiving line
   of an applied COMMIT (closed with E) is marked DONE in this same write - frozen kVHolds - so a COMMIT sent again after a crash builds
   nothing (tradelock.h RecvObjAct recvDone); the flag sits on the receiving line itself, so it lasts as long as that line does. */
inline int HandTradeCloseAll(std::vector<std::string>* lines, unsigned long long tradeId)
{
    const std::vector<size_t> at = HandTradeLinesOf(*lines, tradeId);
    int n = 0;
    std::vector<size_t> marks;
    for (size_t k = 0; k < at.size(); ++k)
    {
        HandLine l;
        if (HandLineParse((*lines)[at[k]], &l) != 0 && l.role == kRoleDst) { marks.push_back(at[k]); ++n; continue; }
        unsigned int rix = 0;
        if (HandLineParse((*lines)[at[k]], &l) != 0 && l.state == kStClosed && l.seqE != 0ULL && l.item.empty() && l.frozen != kVHolds
            && TradeSectionParse(l.section, 0, &rix) != 0 && rix == 0xFFFFFFFFu)
        {   /* the applied COMMIT's receiving line (index kTradeRecvIndex, defined below): DONE */
            l.frozen = kVHolds;
            std::string d;
            if (HandLineFormat(l, &d) == 0) continue;
            while (!d.empty() && (d[d.size() - 1] == '\n' || d[d.size() - 1] == '\r')) d.erase(d.size() - 1);
            (*lines)[at[k]] = d;
            ++n;
            continue;
        }
        if (HandLineParse((*lines)[at[k]], &l) == 0 || IsOpen(l.state) == 0) continue;
        l.state = kStClosed;
        std::string s;
        if (HandLineFormat(l, &s) == 0) continue;
        while (!s.empty() && (s[s.size() - 1] == '\n' || s[s.size() - 1] == '\r')) s.erase(s.size() - 1);
        (*lines)[at[k]] = s;
        ++n;
    }
    for (size_t k = marks.size(); k > 0; --k) lines->erase(lines->begin() + (std::vector<std::string>::difference_type)marks[k - 1]);
    return n;
}
/* AFTER A RELOAD: a trade line's object. The world server's decision stands where the receiver's VERDICT stands for a hand-over:
   COMMITTED = the other side has it (kVHolds), ABORTED = it comes back here (kVNot), not decided yet = keep (the object stays out and
   the line held; nothing is looked at). Then HolderAction's own rule, with HolderStateAfterLoad for the reloaded state: COMMITTED -
   the reloaded state HAS the object: remove that copy, then close (wait while its place is not loaded); LACKS it: close; unknown:
   remove a copy found at the character, then close. ABORTED - HAS: close with no rebuild; LACKS: rebuild it into the character;
   unknown: rebuild only when it is not found at the character (wait while not loaded). A live object (no reload since the lift) is
   put back on ABORTED and closed on COMMITTED. Build 2 writes the rule; build 3 applies COMMIT and the reload. */
const int kTdUndecided = 0, kTdCommitted = 1, kTdAborted = 2;
inline int TradeVerdictOf(int decision) { return decision == kTdCommitted ? kVHolds : (decision == kTdAborted ? kVNot : kVUnknown); }
inline int TradeHolderAction(int lineState, int decision, int haveLiveObject, int holderState, int liveHere)
{
    return HolderAction(lineState, TradeVerdictOf(decision), haveLiveObject, holderState, liveHere);
}
/* ---- T-1167 piece 3 build 3: THE RECEIVING LINE - which character takes the other side's objects, and whether COMMIT was applied ----
   The LOCK writes, in the same one write as the held lines (and also when this side gives no object), ONE more trade line: role src,
   kind trade, state held, NO item bytes, section "t:<trade id>:<kTradeRecvIndex>", where = the trading character, E 0. It names the
   character the COMMIT builds into after a reload, and it is the durable "applied" mark:
     held                 COMMIT not applied yet (an ABORT closes it with E 0, as it closes the held lines)
     closed, E above 0    COMMIT applied: E was reserved BEFORE the other side's objects were built, so a record of the squad at or past
                          E carries them (the after-load check, tradelock.h RecvAfterLoad); frozen 1 (kVHolds) = DONE: the APPLIED
                          gate closed the trade's lines (fold 2, HandTradeCloseAll) - nothing is ever built for it again
     closed, E 0          given back (ABORTED)
   The held lines of the lifted objects carry index 0.. (TradeSection); this line's index is kTradeRecvIndex, never an object's. */
const unsigned int kTradeRecvIndex = 0xFFFFFFFFu;
inline int HandIsTradeRecv(const HandLine& l)
{
    unsigned int ix = 0;
    return (HandIsTrade(l) != 0 && l.item.empty() && TradeSectionParse(l.section, 0, &ix) != 0 && ix == kTradeRecvIndex) ? 1 : 0;
}
inline HandLine HandTradeRecvLine(unsigned long long tradeId, unsigned int n, int otherSlot, long long atUnix, const std::string& where, const std::string& squadKey)
{
    HandLine l;
    l.role = kRoleSrc; l.state = kStHeld; l.kind = kKindTrade;
    l.askerSlot = kHandTradeSlot; l.holderSlot = kHandTradeSlot; l.otherSlot = otherSlot;
    l.reqId = n; l.atUnix = atUnix;
    l.where = where; l.section = TradeSection(tradeId, kTradeRecvIndex); l.squadKey = squadKey; l.seqE = 0;
    return l;
}
/* the trade's receiving line: 1 found (*out), 0 none */
inline int HandTradeRecvOf(const std::vector<std::string>& lines, unsigned long long tradeId, HandLine* out, size_t* at)
{
    const std::vector<size_t> v = HandTradeLinesOf(lines, tradeId);
    for (size_t k = 0; k < v.size(); ++k)
    {
        HandLine l;
        if (HandLineParse(lines[v[k]], &l) != 0 && HandIsTradeRecv(l) != 0) { if (out != 0) *out = l; if (at != 0) *at = v[k]; return 1; }
    }
    return 0;
}
/* one line of `lines` rewritten (state / E / frozen); 1 done */
inline int HandRewriteAt(std::vector<std::string>* lines, size_t at, const HandLine& l)
{
    std::string s;
    if (at >= lines->size() || HandLineFormat(l, &s) == 0) return 0;
    while (!s.empty() && (s[s.size() - 1] == '\n' || s[s.size() - 1] == '\r')) s.erase(s.size() - 1);
    (*lines)[at] = s;
    return 1;
}
/* COMMIT BEING APPLIED (one change of `lines`, the caller writes once): the receiving line closed with E (reserved before the build).
   T-1167 piece 3 fold 1 (review A H1): the held lines are NOT closed here - they stay open until this game's own record holds the result
   (tradelock.h AppliedGate), then HandTradeCloseAll ends them; a crash before that leaves them for the after-reload rule. 1 changed;
   0 = a repeat (closed with E already); -1 the receiving line is not open (missing, or given back) - nothing changed. */
inline int HandTradeCommitAll(std::vector<std::string>* lines, unsigned long long tradeId, unsigned long long e)
{
    std::vector<std::string> v = *lines;
    HandLine r; size_t ra = 0;
    if (e == 0ULL || HandTradeRecvOf(v, tradeId, &r, &ra) == 0) return -1;
    if (r.state != kStHeld) return (r.state == kStClosed && r.seqE != 0ULL) ? 0 : -1;
    r.state = kStClosed; r.seqE = e;
    if (HandRewriteAt(&v, ra, r) == 0) return -1;
    lines->swap(v);
    return 1;
}
/* ---- T-1167 piece 3 fold 1 (reviews p3a M2 / H1): WHERE A TRADE'S OBJECT LANDED, AND THE MARKS THAT SAY WHEN ----
   THE LIFT'S SQUARE: the lock writes into each held line the square the object was lifted from - its section, x, y (the line's own x / y)
   and that square's stack before and after the lift (after 0: the whole stack left) - in the section field after the trade key:
   "t:<id>:<index>:<before>:<after>:<section>" (TradeSectionAt). THE MARKS: a trade line of role dst (state in - open, so the cap never
   drops it while the trade is unsettled; HandTradeCloseAll takes it out at the end), item = the object's bytes, E = the seq reserved
   just BEFORE an engine change of that object, written in the SAME main-thread call as the change: every record of this game handed to
   the writer after E (so built after the change) carries the change, and none can be on disk before the mark is.
     placed  (index kTradePlacedBase + i): object i of the other side BUILT here; its square (plPre / plGot: the square's stack before and
             after the add) when where the add ended could be told
     back    (index kTradeBackBase + i): this side's lifted object i PUT BACK (a give-back, or a rebuild after a reload) */
const unsigned int kTradePlacedBase = 0x40000000u, kTradeBackBase = 0x60000000u;
/* T-1167 (2026-11-17, pack fold): bagHas / bagSec / bagX / bagY - the object sat inside a pack the character carries: the pack's own
   section and square in the character (the line's bag path, HandLine bagHas / bagSection / bagX / bagY); sec / x / y are then the square
   inside the pack */
struct TradeSquare { int has; std::string sec; int x, y, before, after; int bagHas; std::string bagSec; int bagX, bagY;
                     TradeSquare() : has(0), x(0), y(0), before(0), after(0), bagHas(0), bagX(0), bagY(0) {} };
inline std::string TradeSectionAt(unsigned long long tradeId, unsigned int index, const TradeSquare& sq)
{
    std::string s = TradeSection(tradeId, index);
    if (sq.has == 0 || sq.sec.empty() || sq.before < 0 || sq.after < 0) return s;
    s += ':'; HrPutU(&s, (unsigned long long)sq.before); s += ':'; HrPutU(&s, (unsigned long long)sq.after); s += ':'; s += sq.sec;
    return s;
}
/* the square a trade line carries (its x / y and the section field's tail); 1 known */
inline int TradeSquareOf(const HandLine& l, TradeSquare* sq)
{
    *sq = TradeSquare();
    if (TradeSectionParse(l.section, 0, 0) == 0) return 0;
    const std::string::size_type c = l.section.find(':', 2), d = l.section.find(':', c + 1);
    if (d == std::string::npos) return 0;
    const std::string::size_type e = l.section.find(':', d + 1), f = e == std::string::npos ? e : l.section.find(':', e + 1);
    if (f == std::string::npos || f + 1 >= l.section.size()) return 0;
    unsigned long long b = 0ULL, a = 0ULL;
    if (HrGetU(l.section.substr(d + 1, e - d - 1), 0x7FFFFFFFULL, &b) == 0 || HrGetU(l.section.substr(e + 1, f - e - 1), 0x7FFFFFFFULL, &a) == 0) return 0;
    sq->has = 1; sq->before = (int)b; sq->after = (int)a; sq->sec = l.section.substr(f + 1); sq->x = l.x; sq->y = l.y;
    return 1;
}
inline unsigned int HandTradeIndexOf(const HandLine& l) { unsigned int ix = 0xFFFFFFFFu; TradeSectionParse(l.section, 0, &ix); return ix; }
/* a mark of `base` (kTradePlacedBase / kTradeBackBase) for object `obj`, E `e`; a placed mark carries where the add ended (sq) */
inline HandLine HandTradeMarkLine(unsigned long long tradeId, unsigned int base, unsigned int obj, int otherSlot, long long atUnix, const std::string& where,
                                  const std::string& squadKey, unsigned long long e, const std::string& item, const TradeSquare& sq)
{
    HandLine l;
    l.role = kRoleDst; l.state = kStIn; l.kind = kKindTrade;
    l.askerSlot = kHandTradeSlot; l.holderSlot = kHandTradeSlot; l.otherSlot = otherSlot;
    l.atUnix = atUnix; l.where = where; l.squadKey = squadKey; l.seqE = e; l.item = item;
    l.section = TradeSectionAt(tradeId, base + obj, sq);
    if (sq.has != 0 && sq.after > sq.before && sq.before >= 0) { l.x = sq.x; l.y = sq.y; l.plHas = 1; l.plPre = sq.before; l.plGot = sq.after; }
    return l;
}
/* object `obj`'s mark of `base` for the trade: 1 found (*out), 0 none */
inline int HandTradeMarkOf(const std::vector<std::string>& lines, unsigned long long tradeId, unsigned int base, unsigned int obj, HandLine* out)
{
    const std::vector<size_t> v = HandTradeLinesOf(lines, tradeId);
    for (size_t k = 0; k < v.size(); ++k)
    {
        HandLine l;
        if (HandLineParse(lines[v[k]], &l) != 0 && l.role == kRoleDst && HandTradeIndexOf(l) == base + obj) { if (out != 0) *out = l; return 1; }
    }
    return 0;
}
/* marks put in ONE change of `lines`: a mark of the same trade and index replaced (its key kept), else added with the next key; then the
   cap. 1 done; 0 a line would not format; -1 it does not fit the cap (the vector is then as it was) */
inline int HandTradeMarkPut(std::vector<std::string>* lines, const std::vector<HandLine>& marks, unsigned long long tradeId, unsigned int cap)
{
    std::vector<std::string> v = *lines;
    for (size_t i = 0; i < marks.size(); ++i)
    {
        HandLine m = marks[i];
        if (HandIsTrade(m) == 0 || m.role != kRoleDst) return 0;
        const std::vector<size_t> at = HandTradeLinesOf(v, tradeId);
        size_t found = v.size();
        for (size_t k = 0; k < at.size() && found == v.size(); ++k)
        {
            HandLine l;
            if (HandLineParse(v[at[k]], &l) != 0 && l.role == kRoleDst && HandTradeIndexOf(l) == HandTradeIndexOf(m)) { found = at[k]; m.reqId = l.reqId; }
        }
        if (found == v.size())
        {
            const unsigned int n = HandTradeNextId(v);
            if (n == 0) return 0;
            m.reqId = n;
            std::string s;
            if (HandLineFormat(m, &s) == 0) return 0;
            while (!s.empty() && (s[s.size() - 1] == '\n' || s[s.size() - 1] == '\r')) s.erase(s.size() - 1);
            v.push_back(s);
        }
        else if (HandRewriteAt(&v, found, m) == 0) return 0;
    }
    if (HandFit(&v, cap, 0) == 0) return -1;
    lines->swap(v);
    return 1;
}
/* THE LOOK AT THE LIFT'S SQUARE (the holder's own state, when its records cannot tell - kHsUnknown): the stack from before the lift -
   HAS (kHsHas); the stack after it, or - when the whole stack left - nothing / another item there: LACKS (kHsLacks); anything else, no
   square written down, not loaded or unreadable: unknown (the line WAITS and is logged - never a guess) */
inline int LiftLook(int loaded, int squareKnown, int squareRead, int itemThere, int kindRead, int sameKind, int haveQty, int before, int after)
{
    if (loaded == 0 || squareKnown == 0 || squareRead == 0 || before <= 0 || after < 0 || after >= before) return kHsUnknown;
    if (itemThere == 0) return after == 0 ? kHsLacks : kHsUnknown;
    if (kindRead == 0) return kHsUnknown;
    if (sameKind == 0) return after == 0 ? kHsLacks : kHsUnknown;
    if (haveQty == before) return kHsHas;
    if (haveQty == after) return kHsLacks;
    return kHsUnknown;
}
/* the holder's state after a reload, fold 1: a give-back mark (back) first - written since the last load (live), or a record / the save
   (under the mark rule) at or past its E: HAS (the object came back after the lift); then the records (HolderStateAfterLoad's answer, hs);
   then, only when those cannot tell, the lift's square (LiftLook) */
inline int HolderStateTrade(int hs, int haveBack, unsigned long long eb, int backLive, unsigned long long applied, int markRule, unsigned long long markSeq, int liftLook)
{
    if (haveBack != 0 && eb != 0ULL && (backLive != 0 || applied >= eb || (applied == 0ULL && markRule != 0 && markSeq >= eb))) return kHsHas;   /* T-1578 fold M3: the mark only with no record applied */
    if (hs != kHsUnknown) return hs;
    return (liftLook == kHsHas || liftLook == kHsLacks) ? liftLook : kHsUnknown;
}

/* CLOSED's value: 1 closed (the holder destroyed its copy); 2 returned (the holder has the item back); T-889 fold 1: 3 the holder keeps
   NO record lines (its records writer is off - review 6: the receiver's line has nothing to settle against); 4 unknown (the holder's
   writer is on but it has no such line and nothing in memory - review 10: never taken as "placed"). */
const int kClosedPlaced = 1, kClosedReturned = 2, kClosedNoLines = 3, kClosedUnknown = 4;
/* THE RECEIVER ON A CLOSED. liveCopy: the receiver's copy is placed (a live placement, or a frozen "holds"). A returned TAKE / ground
   / box with a copy here: the copy goes (it is provisional). A GIVE's builder never removes on CLOSED - the giver's REVOKE removes
   exactly the object built (and a give with a line returns only on a "not placed" or a live refusal: there is no copy). Unknown:
   the line is kept (asked again). */
const int kRcNone = 0, kRcDrop = 1, kRcRemoveCopy = 2, kRcKeep = 3;
inline int ReceiverOnClosed(int haveIn, int value, int liveCopy, int kind)
{
    if (haveIn == 0) return kRcNone;
    if (value == kClosedUnknown) return kind == kKindGive ? kRcDrop : kRcKeep;   /* owner 1365: a give's line ends - its giver has no line and cannot say; a double only if the giver's lost records file comes back */
    if (value == kClosedReturned && liveCopy != 0 && kind != kKindGive) return kRcRemoveCopy;
    return kRcDrop;
}
/* T-889 fold 5 (2026-10-17): A CLOSED 1 IS ACKNOWLEDGED ONLY ONCE THE ITEM IS IN A COMMITTED RECORD OF THIS GAME. The holder gives up its
   copy at PLACED ok=1 and lets its closed line go at our ACK; our own squad record holding the item is queued later (ItOwnHandOver ->
   OwnMarkCharDirtyNow -> OwnTick -> the writer thread). DURABLE: the squad's last committed record has a seq at or past E (E is reserved
   before the add, so every record handed to the writer after it - built after the add - has a larger seq), or a write of that squad at or
   after E was skipped as the same bytes as its reference record (the queued job, else the last committed one) and that reference has
   committed - it equals what is on disk. kDurNo not yet; kDurCommit by a commit; kDurSameBytes by a same-bytes skip. E 0: none known. */
const int kDurNo = 0, kDurCommit = 1, kDurSameBytes = 2;
inline int InRecordDurable(int haveCommit, unsigned long long committedSeq, unsigned long long E, int haveSkip, unsigned long long skipAtSeq,
                           unsigned long long skipRefSeq)
{
    if (E == 0ULL) return kDurNo;
    if (haveCommit != 0 && committedSeq >= E) return kDurCommit;
    if (haveSkip != 0 && skipAtSeq >= E && haveCommit != 0 && committedSeq >= skipRefSeq) return kDurSameBytes;
    return kDurNo;
}
/* THE RECEIVER ON CLOSED 1 WITH ITS IN LINE. live: placed in this process since its last load. A live line with no squad record to wait
   for (a box - its record is not this game's - or no E): dropped at once, as before (kCpDropNoRecord). A live line waits - no drop, no
   ACK - until durable (kCpWait). After a load (not live) a commit proves nothing - a record written after the reload lacks an item the
   crash lost - so the receiver's own after-load verdict decides: holds -> drop; not / unknown -> KEPT, no ACK (the holder keeps its
   closed line and answers the next QUERY with CLOSED 1 again). */
const int kCpDrop = 0, kCpWait = 1, kCpKeep = 2, kCpDropNoRecord = 3;
inline int ClosedPlacedRoad(int live, int squadKnown, unsigned long long E, int durable, int verdictAfterLoad)
{
    if (live != 0)
    {
        if (squadKnown == 0 || E == 0ULL) return kCpDropNoRecord;
        return (durable != kDurNo) ? kCpDrop : kCpWait;
    }
    return (verdictAfterLoad == kVHolds) ? kCpDrop : kCpKeep;
}
/* T-889 fold 5b (2026-10-17): THE TAKER'S CLOSED 1 AFTER A LOAD. The holder destroyed its copy at PLACED ok=1, so when the reloaded
   receiver lacks the item nothing else gives it back: the receiver rebuilds it from its own line's item bytes - only when it DEFINITELY
   lacks it. TakerLackLook: receiverLook - its own look at the line's square (HovLiveCopy wide 0, G3 when the square does not show the
   placement: 1 the stack its placement made, 0 not placed, -1 not loaded / unreadable / unknown); searchRead / exactFound - the exact
   search (record, quality, level, stack size) of its whole character / box, every pack in it. kTlkLacks only for a loaded, readable
   container where neither finds it. */
const int kTlkLacks = 0, kTlkFound = 1, kTlkUnknown = -1;
inline int TakerLackLook(int receiverLook, int searchRead, int exactFound)
{
    if (receiverLook > 0) return kTlkFound;
    if (receiverLook < 0 || searchRead == 0) return kTlkUnknown;
    return (exactFound != 0) ? kTlkFound : kTlkLacks;
}
/* THE DECISION: held -> drop and ACK; not held AND lacks -> rebuild (then the live road of fold 5: ACK once its own record holding the
   rebuilt item commits); not held but found here or not lookable, or unknown -> wait (kept, no ACK; owner 897 a). */
const int kTcDrop = 0, kTcRebuild = 1, kTcWait = 2;
inline int TakerClosedAfterLoad(int verdictAfterLoad, int lackLook)
{
    if (verdictAfterLoad == kVHolds) return kTcDrop;
    if (verdictAfterLoad == kVNot && lackLook == kTlkLacks) return kTcRebuild;
    return kTcWait;
}
/* AFTER THE REBUILD. rb: the rebuild's answer (1 rebuilt, 2 found on a character gone for good, 0 failed, -1 wait); toGround: it went on
   the ground at the feet of a character gone for good; rewritten: the line was rewritten (a new E reserved before the rebuild, its frozen
   verdict cleared, its placement where the rebuild ended). Ground -> drop and ACK now (no squad record of this game's holds a ground
   item); rewritten -> live: the fold-5 durable road decides (wait for the commit, then drop and ACK); rebuilt but not rewritten -> kept
   (the rewrite tried again, never a second rebuild in this load); anything else -> kept (wait). */
const int kTnKeep = 0, kTnLive = 1, kTnDropNow = 2;
inline int TakerRebuildNext(int rb, int toGround, int rewritten)
{
    if (rb != 1) return kTnKeep;
    if (toGround != 0) return kTnDropNow;
    return (rewritten != 0) ? kTnLive : kTnKeep;
}
/* THE HOLDER ON A RECEIVER'S QUERY. 0 = send nothing (its line is held, or a live row still settles it); else the CLOSED value.
   memValue: this process settled that transfer with no line on file (1 / 2, 0 none); rowLive: a row of that transfer is still open
   here; writerOn: this game keeps record lines. A missing line is never answered "closed" (review 10). */
inline int HolderAnswer(int haveLine, int lineState, int memValue, int rowLive, int writerOn)
{
    if (haveLine != 0)
    {
        if (lineState == kStHeld) return 0;
        return (lineState == kStReturned) ? kClosedReturned : kClosedPlaced;
    }
    if (memValue == kClosedPlaced || memValue == kClosedReturned) return memValue;
    if (rowLive != 0) return 0;
    return (writerOn != 0) ? kClosedUnknown : kClosedNoLines;
}
/* review 1: a holder line that could not be rewritten closed / returned is NOT announced; the rewrite and its CLOSED are tried again at
   every hand-over tick, at most kSettleTries times (then this process stops trying and never acts on that line again; the next launch
   asks again). */
const int kSettleTries = 24;
inline int SettleRetryDue(int tries) { return (tries < kSettleTries) ? 1 : 0; }
/* review 4: a GIVE with a held line does not refund at its 10 s lapse - it is PARKED (its item kept in no inventory) and settled by the
   owner's verdict (0 put back, 1 the escrow destroyed) or by a late answer. A priced give or a consume keeps the old lapse road. */
inline int GiveLapseParks(int hasLine, int trade, int takeOneConsume) { return (hasLine != 0 && trade == 0 && takeOneConsume == 0) ? 1 : 0; }
/* review 5: an escrowed TAKE / box / ground row with a held line whose asker is away is PARKED out of the 64 owner rows - the line, not
   the row, settles it - and no longer holds its character's / box's syncing. */
inline int ParkTakeRow(int dir, int escrow, int hasLine, int askerHere) { return (dir == 0 && escrow != 0 && hasLine != 0 && askerHere == 0) ? 1 : 0; }
/* re-asked every 60 s; the first ask waits kQueryFirstMs after the line was first seen in this process (a live answer comes first) */
const unsigned int kQueryEveryMs = 60000u, kQueryFirstMs = 10000u;
inline int QueryDue(unsigned int firstSeen, int sentOnce, unsigned int lastAt, unsigned int now)
{
    if ((unsigned int)(now - firstSeen) < kQueryFirstMs) return 0;
    return (sentOnce == 0 || (unsigned int)(now - lastAt) >= kQueryEveryMs) ? 1 : 0;
}

/* A2: THE WRITER HOLD. A character has an item move not yet published: the ring holds a move out of it (kKindChar) or an undrained
   pack move (kKindBag - pending for every character until the drain resolves it), or the split slot holds one of those (the first
   two tests of items.cpp InvNetCharPending). Its squad's record is not written then (a record caught mid-move is T1289's double). */
inline int CharUnpublished(int ringHasChar, int ringHasBag, int splitHasCharOrBag)
{
    return (ringHasChar != 0 || ringHasBag != 0 || splitHasCharOrBag != 0) ? 1 : 0;
}

/* CHANGE B (owner 896 (b)): an owner row holds its character's / box's syncing - except a GIVE row (dir 1, not escrow) whose giver
   is not here: a GIVE's build rang and published, so the row carries no unpublished move. */
inline int GiveRowHoldsSync(int dir, int escrow, int giverHere)
{
    return (dir == 1 && escrow == 0 && giverHere == 0) ? 0 : 1;
}
/* T-889 fold 1 (review 5): the same, and an escrowed TAKE row with a held line whose asker is away does not hold it either */
inline int OwnerRowHoldsSync(int dir, int escrow, int otherHere, int hasLine)
{
    if (GiveRowHoldsSync(dir, escrow, otherHere) == 0) return 0;
    return (ParkTakeRow(dir, escrow, hasLine, otherHere) != 0) ? 0 : 1;
}

/* ---- T-889 fold 2 (re-check 2026-10-17) ---- */
/* N1: IS THE ITEM AT A LINE'S PLACE THE LINE'S ITEM? Every field of the line's stored item bytes that tells one stack from another
   must be the same: the record (base sid), the stack size, the quality (within a thousandth, as givelate.h LateGiveQualitySame) and
   the level. Another item of the same record put there is NOT the line's item. allowLarger: a removal search over the whole
   inventory also takes a larger stack of the very same item (units stacked onto it); a look that decides a verdict never does.
   An unreadable quality or level never matches. */
inline int LineItemMatch(int sidSame, int haveQty, int wantQty, int qualityRead, float haveQ, float wantQ, int levelRead, int haveLevel,
                         int wantLevel, int allowLarger)
{
    if (sidSame == 0 || wantQty <= 0 || qualityRead == 0 || levelRead == 0) return 0;
    if (haveQty != wantQty && !(allowLarger != 0 && haveQty > wantQty)) return 0;
    const float d = haveQ - wantQ;
    if (!(d < 0.001f && d > -0.001f)) return 0;
    return (haveLevel == wantLevel) ? 1 : 0;
}
/* N1: THE LOOK AT A LINE'S OWN SQUARE (section, x, y - through its pack path). -1 unknown: the character / box is not loaded here, or
   the square could not be read; 1 the line's item is there (LineItemMatch); 0 the container is loaded and readable and the square holds
   nothing, or another item (another quality, stack size or level - or the item sits on another square): NOT this item. */
inline int SquareLook(int loaded, int squareRead, int itemThere, int itemMatches)
{
    if (loaded == 0 || squareRead == 0) return -1;
    return (itemThere != 0 && itemMatches != 0) ? 1 : 0;
}
/* (a): DOES THE HOLDER LOOK AT ITS OWN PLACE before acting on a verdict with no live object? Holds: unless its state surely lacks
   the item (no reload since the lift, or a record written after it) - a character, a box AND the ground alike (a reload of a save
   from before a ground pickup puts the item back on the ground). Not placed: when its state is unknown (found there: close with no
   rebuild). */
inline int HolderNeedsLook(int verdict, int holderState)
{
    if (verdict == kVHolds) return (holderState != kHsLacks) ? 1 : 0;
    if (verdict == kVNot) return (holderState == kHsUnknown) ? 1 : 0;
    return 0;
}
/* N2: verdict 1 and the holder's own copy was found - the removal's answer (1 removed, 0 not there any more, -1 not this game's to
   write now: the character is not ours / the box's or ground's patch of map is not held here, 2 the removal did not take). Only a
   removal that ran, or a copy that is really gone, closes the line; otherwise the line stays open and the next verdict tries again. */
const int kRmWait = 0, kRmClose = 1;
inline int HolderRemoveOutcome(int removal) { return (removal == 1 || removal == 0) ? kRmClose : kRmWait; }
/* N3: WHERE A CHARACTER LINE'S ITEM IS REBUILT on a verdict 0 with no live object. spawned: the line's character is loaded here;
   dead 1 / 0 / -1 unreadable; mine: this game runs it; factionRead; ownFaction: its faction is this game's player faction;
   otherPlayer: its faction is another player's. Gone for good (dead, dismissed - no longer in our faction - or now another player's):
   rebuilt on the ground at its feet. Ours and run here: into it. Not loaded, unreadable, or ours but run by another game for now:
   wait (asked again in 60 s). */
const int kRebWait = 0, kRebInto = 1, kRebGround = 2;
inline int CharRebuildRoute(int spawned, int dead, int mine, int factionRead, int ownFaction, int otherPlayer)
{
    if (spawned == 0 || dead < 0) return kRebWait;
    if (dead != 0) return kRebGround;
    if (factionRead == 0) return kRebWait;
    if (otherPlayer != 0) return kRebGround;
    if (ownFaction != 0) return (mine != 0) ? kRebInto : kRebWait;
    return kRebGround;
}
/* N5: A VERDICT ON A PARKED TAKE ROW always consumes it. None parked: nothing; parked before a load (its object went with that world):
   dropped; else back into the owner table when a row is free, or settled IN PLACE on the spare row when the table is full - never
   left parked beside a settle (a later PLACED ok=0 would put the parked object back as well). */
const int kPsNone = 0, kPsDrop = 1, kPsTable = 2, kPsSpare = 3;
inline int ParkedSettleRoad(int haveParked, int sameLoad, int rowFree)
{
    if (haveParked == 0) return kPsNone;
    if (sameLoad == 0) return kPsDrop;
    return (rowFree != 0) ? kPsTable : kPsSpare;
}

/* ---- T-889 fold 3 (re-check 2 of fold 2, 2026-10-17) ---- */
/* F1: A LINE WHOSE CHARACTER ID CANNOT BE READ AT ITS WRITE. canRefuse: nothing has moved yet (the holder before its ok CONFIRM, the
   taker before its add) - the hand-over is refused and the item stays where it is. Otherwise (the giver's request is already out, the
   owner already built the give) the line is written naming no character (c:?): it never resolves, so it is held - never settled by a
   look or a rebuild - and the item stays held off both characters until a live answer settles it. */
const int kCidWrite = 0, kCidRefuse = 1, kCidUnknown = 2;
inline int CharIdWriteRoad(int idRead, int canRefuse)
{
    if (idRead != 0) return kCidWrite;
    return (canRefuse != 0) ? kCidRefuse : kCidUnknown;
}
/* F1: the line's character NOW is the one loaded character whose own handle has the line's serial and type: none or more than one
   (an id two characters answer to) is "not loaded here" */
inline int CharMatchUse(int matches) { return (matches == 1) ? 1 : 0; }

/* F2: THE LOOK AT A RECEIVER LINE'S SQUARE, as its placement really ended (the add may merge onto a stack or move to the first free
   square). placedKnown: the line carries that end (its square, pre, got); itemThere: something is on the square; kindRead: its record
   (and, when it is the line's record, its quality, level and stack size) could be read; sameKind: the line's item's record, quality and
   level; haveQty: its stack size. 1 holds (the stack the placement made); 0 not placed (the square holds exactly what it held before, or
   nothing of this item); -1 unknown (not loaded, unreadable, a stack of this item of any other size). Before the placement was written
   down (a crash between the add and its rewrite) it is -1, never 0. */
inline int PlacedLook(int loaded, int squareRead, int placedKnown, int itemThere, int kindRead, int sameKind, int haveQty, int pre, int got)
{
    if (loaded == 0 || squareRead == 0 || placedKnown == 0) return -1;
    if (itemThere == 0) return 0;
    if (kindRead == 0) return -1;
    if (sameKind == 0) return 0;
    if (haveQty == got) return 1;
    if (pre > 0 && haveQty == pre) return 0;
    return -1;
}
/* F2: WHERE THE ADD ENDED - the section's stacks of the line's item (record, quality, level; any size) before and after the add: id (the
   object, compared only), square and size. Exactly one change, and nothing else: a new object of `qty` units (pre 0), or one object on
   its square grown by exactly `qty` (merged onto: pre its size before). 1 = *x, *y, *pre, *got set; 0 = it cannot be told (none, two,
   a stack gone or moved, any other size) - the line's look then stays unknown. */
struct PlStack { unsigned long long id; int x, y, qty; };
inline int PlacedWhere(const std::vector<PlStack>& before, const std::vector<PlStack>& after, int qty, int* x, int* y, int* pre, int* got)
{
    if (qty <= 0) return 0;
    int found = 0, bad = 0, fx = 0, fy = 0, fp = 0, fg = 0;
    for (size_t i = 0; i < after.size(); ++i)
    {
        const PlStack& a = after[i];
        const PlStack* b = 0;
        for (size_t j = 0; j < before.size(); ++j) if (before[j].id == a.id) { b = &before[j]; break; }
        if (b == 0)
        {
            if (a.qty == qty) { ++found; fx = a.x; fy = a.y; fp = 0; fg = a.qty; } else ++bad;
            continue;
        }
        if (b->x != a.x || b->y != a.y) { ++bad; continue; }
        if (a.qty == b->qty) continue;
        if (a.qty == b->qty + qty) { ++found; fx = a.x; fy = a.y; fp = b->qty; fg = a.qty; } else ++bad;
    }
    for (size_t j = 0; j < before.size(); ++j)
    {
        int still = 0;
        for (size_t i = 0; i < after.size(); ++i) if (after[i].id == before[j].id) { still = 1; break; }
        if (still == 0) ++bad;
    }
    if (found != 1 || bad != 0) return 0;
    *x = fx; *y = fy; *pre = fp; *got = fg;
    return 1;
}
/* T-1611 fold MED-1: does a taken item's add use the engine's merge? Only while a merge that fails part way can be taken back - the
   section's stacks of the item were read before the add (snapRead) - or it carries one unit (one unit merges whole or not at all,
   decomp_74bd70). Otherwise it is placed as one object, all or nothing (ItPlace), so a no can never leave units here. */
inline int MergeAdd(int mergeOnto, int qty, int snapRead)
{
    return (mergeOnto != 0 && (qty <= 1 || snapRead != 0)) ? 1 : 0;
}
/* T-1611 (3): WHAT AN ADD LEFT IN A SECTION, to take it off again after a merged add that failed part way (HovTakerAddTakeBack). The
   section's stacks of the item before and after the add: a new object - all its units; one grown on its square - its rise; one the same
   - nothing. A stack gone, moved or smaller is a change the add did not make, and more than `qty` units is more than it carried: -1,
   nothing is taken off. Otherwise the units left here, and *out names each stack with the units to take off it (qty = those units). */
inline int AddedSince(const std::vector<PlStack>& before, const std::vector<PlStack>& after, int qty, std::vector<PlStack>* out)
{
    out->clear();
    int sum = 0;
    for (size_t j = 0; j < before.size(); ++j)
    {
        const PlStack* a = 0;
        for (size_t i = 0; i < after.size(); ++i) if (after[i].id == before[j].id) { a = &after[i]; break; }
        if (a == 0 || a->x != before[j].x || a->y != before[j].y || a->qty < before[j].qty) { out->clear(); return -1; }
        if (a->qty > before[j].qty) { PlStack s = *a; s.qty = a->qty - before[j].qty; out->push_back(s); sum += s.qty; }
    }
    for (size_t i = 0; i < after.size(); ++i)
    {
        int had = 0;
        for (size_t j = 0; j < before.size(); ++j) if (before[j].id == after[i].id) { had = 1; break; }
        if (had != 0) continue;
        if (after[i].qty <= 0) { out->clear(); return -1; }
        out->push_back(after[i]); sum += after[i].qty;
    }
    if (sum > qty) { out->clear(); return -1; }
    return sum;
}

/* F3: A GROUND HOLDER'S REMOVAL of its reloaded copy - GrRemoveLocal's answer: 1 removed, 0 not removed (no key to claim, or not / not
   surely on the ground), -1 deferred (its claim is busy). GROUND GONE goes only after a removal that took (claim and remove first);
   anything else sends nothing and the look answers 2 (the removal did not take): the line stays open (holderRemoveWait). */
inline int GroundRemoveSendsGone(int removal) { return (removal == 1) ? 1 : 0; }
inline int GroundRemoveLook(int removal) { return (removal == 1) ? 1 : 2; }

/* F4: BEFORE A GROUND REBUILD for a loaded character (dead, dismissed, captured - its faction neither ours nor another player's - or now
   another player's): the exact search of its whole inventory, every pack in it, for the line's item. searchRead 0: unreadable - wait;
   found: its reloaded copy still carries it - closed with no rebuild (verdict 0: returned, this game has it); else the ground rebuild. */
const int kGrbRebuild = 0, kGrbHolds = 1, kGrbWait = 2;
inline int GroundRebuildCheck(int searchRead, int found)
{
    if (searchRead == 0) return kGrbWait;
    return (found != 0) ? kGrbHolds : kGrbRebuild;
}

/* ---- T-889 fold 4 (re-check 3, 2026-10-17) ---- */
/* G1: THE TAKER'S LINE AROUND ITS ADD. Every add of a taken item - the live confirm's and the late one's (a confirm that came after the
   taker's own 10 s) - goes through one road: the in line first (HovTakerIn: 0 refused, 1 no line kept - the records writer is off, 2
   written), then the add, only when the line was not refused; a written line then gets its placed step (or goes with an add that
   failed); with no line kept, a placement is remembered for this process. */
const int kTlNone = 0, kTlStep = 1, kTlMemory = 2;
inline int TakerMayAdd(int inAnswer) { return (inAnswer != 0) ? 1 : 0; }
inline int TakerLineStep(int inAnswer, int added)
{
    if (inAnswer == 2) return kTlStep;
    if (inAnswer == 1 && added != 0) return kTlMemory;
    return kTlNone;
}
/* G2: THE HOLDER'S LOOK BEFORE A REBUILD (verdict 0 with its own state unknown) at a character or box loaded here. pathResolved: the
   line's square was reached through its pack path; squareLook: SquareLook's answer there (1 / 0 / -1); searchRead: its whole inventory,
   every pack in it, could be read; foundElsewhere: the line's exact item (record, quality, level, stack size) is in it. 1 holds (closed
   with no rebuild); -1 unknown (wait: a square or a search that could not be read, or a pack path that no longer resolves - the pack
   moved or was taken off, and the copy may sit in it); 0 not there (rebuild) only for a readable square AND a readable search that found
   nothing. */
inline int HolderNotPlacedLook(int pathResolved, int squareLook, int searchRead, int foundElsewhere)
{
    if (pathResolved != 0 && squareLook != 0) return (squareLook > 0) ? 1 : -1;
    if (searchRead == 0) return -1;
    if (foundElsewhere != 0) return 1;
    return (pathResolved != 0) ? 0 : -1;
}
/* G3: A RECEIVER'S LOOK when its square does not show the stack its placement made (PlacedLook answered 0): the whole box / character
   inventory, every pack in it, is searched. gotElsewhere: a stack of the line's item of exactly the size the placement made (record,
   quality, level, size == got); kindAnywhere: any stack of the line's item in it. 0 (not placed) only when that search read and found no
   stack of size got AND either the square holds exactly the stack it held before, or no stack of this item is anywhere in the container;
   anything else is -1 (unknown: held, asked again) - never 0 on a guess. */
inline int PlacedLookWide(int squareLook, int preAtSquare, int searchRead, int gotElsewhere, int kindAnywhere)
{
    if (squareLook != 0) return squareLook;
    if (searchRead == 0 || gotElsewhere != 0) return -1;
    if (preAtSquare != 0) return 0;
    return (kindAnywhere == 0) ? 0 : -1;
}
/* G4: THE SEARCH BEFORE A GROUND REBUILD looks at the line's own square (through its pack path) first, then the whole inventory. A match
   found only elsewhere still counts as the character carrying it (an identical twin stack would be taken for it - the trade-off); it is
   counted (twinElsewhere). */
const int kGsNone = 0, kGsSquare = 1, kGsElsewhere = 2;
inline int GroundSearchHit(int squareHit, int treeHit)
{
    if (squareHit != 0) return kGsSquare;
    return (treeHit != 0) ? kGsElsewhere : kGsNone;
}

/* ---- the wire: MSG_ITEM_HANDOVER (79, RELIABLE, game to game by slot) ----
   u8 kind (1 QUERY, 2 VERDICT, 3 CLOSED, 4 ACK) | u32 askerSlot | u32 reqId | u32 holderSlot | u8 value - little-endian, 14 bytes.
   (Kinds 5 RETURN and 6 RETURN ANSWER, protocol 254, have their own longer bodies: src/common/itemreturn.h - DecodeMsg refuses them.)
   value: QUERY the asking line's role (0 the holder asks, 1 the receiver asks); VERDICT 0 / 1 / 2; CLOSED 1 closed / 2 returned /
   3 no lines / 4 unknown; ACK (T-889 fold 1, review 10: the receiver got that CLOSED - the holder may drop its settled line) the
   CLOSED value it acknowledges. */
const int kMsgQuery = 1, kMsgVerdict = 2, kMsgClosed = 3, kMsgAck = 4;
const size_t kMsgLen = 14;
struct HandMsg
{
    int kind;
    unsigned int asker, reqId, holder;
    int value;
    HandMsg() : kind(0), asker(0), reqId(0), holder(0), value(0) {}
};
inline int MsgValueOk(int kind, int value)
{
    if (kind == kMsgQuery) return (value == 0 || value == 1) ? 1 : 0;
    if (kind == kMsgVerdict) return (value >= 0 && value <= 2) ? 1 : 0;
    if (kind == kMsgClosed || kind == kMsgAck) return (value >= kClosedPlaced && value <= kClosedUnknown) ? 1 : 0;
    return 0;
}
inline void HrPutLe(std::vector<char>* b, unsigned int v)
{
    b->push_back((char)(v & 0xFF)); b->push_back((char)((v >> 8) & 0xFF));
    b->push_back((char)((v >> 16) & 0xFF)); b->push_back((char)((v >> 24) & 0xFF));
}
inline unsigned int HrGetLe(const char* p)
{
    return (unsigned int)(unsigned char)p[0] | ((unsigned int)(unsigned char)p[1] << 8)
         | ((unsigned int)(unsigned char)p[2] << 16) | ((unsigned int)(unsigned char)p[3] << 24);
}
/* 0 for a kind / value out of range (nothing written) */
inline int EncodeMsg(const HandMsg& m, std::vector<char>* out)
{
    if (out == 0 || MsgValueOk(m.kind, m.value) == 0) return 0;
    out->clear();
    out->push_back((char)(unsigned char)m.kind);
    HrPutLe(out, m.asker); HrPutLe(out, m.reqId); HrPutLe(out, m.holder);
    out->push_back((char)(unsigned char)m.value);
    return 1;
}
/* 0 for any length but 14, an unknown kind, a value out of range, or a slot above 2^31-1 */
inline int DecodeMsg(const char* p, size_t n, HandMsg* m)
{
    if (p == 0 || m == 0 || n != kMsgLen) return 0;
    HandMsg r;
    r.kind = (int)(unsigned char)p[0];
    r.asker = HrGetLe(p + 1); r.reqId = HrGetLe(p + 5); r.holder = HrGetLe(p + 9);
    r.value = (int)(unsigned char)p[13];
    if (MsgValueOk(r.kind, r.value) == 0 || r.asker > 0x7FFFFFFFu || r.holder > 0x7FFFFFFFu) return 0;
    *m = r;
    return 1;
}

}   /* namespace hovrec */

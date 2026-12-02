#pragma once
/* T-1533 (owner 1986, F2345 / F2349): THE RETURN OF A TAKE'S UNIT TO ITS BOX'S WRITER NOW.
   A game that granted a TAKE out of a box keeps the unit it split off in escrow (in no inventory) until the taker answers. When the
   taker finally answers 'not placed' after the box's area has moved to another game, the old holder (A) cannot put the unit back
   itself: only the box's writer writes the box. A sends a RETURN to the game that holds the box's area now (read live at each send);
   that game places the unit by the end order (endorder.h: the cell it left, a stack of the same item, any free cell, then the ground
   at the box when the box is full or gone), its writer writes the box (the one source), and it answers DONE / ALREADY IN / NOT HOLDER
   / WAIT. A ends the escrow row and the take's hand-over line only on DONE or ALREADY IN.

   ALREADY IN is decided from the box's own record: the placing writer records the return's id in the box's LEDGER (boxrec.h, every
   box record carries one - a town box's too: its line starts at the box's first write and every later write carries it), in the
   same write that carries the unit; the record lives in the world server, so it survives a reload of any game. The id is fixed by the
   take's transfer id (LedgerId), recorded under the transfer holder's ledger slot - so the taker's own end of the take (its lapse
   showing the units back in a box it writes) records the very same id, and a later RETURN of that unit reads ALREADY IN. A unit put
   on the ground at a box that is here (full) is recorded in that box's ledger the same way; a unit put on the ground where the box is
   gone is remembered by the placing game for its process only (no record is left to carry it).
   A RETURN's id leaving a full ledger slot never moves that slot's floor (boxrec.h BoxLedgerAdd).

   THE WIRE: two more kinds of MSG_ITEM_HANDOVER (79, RELIABLE, game to game by slot), game-to-game protocol 254. Little-endian.
     RETURN (5): u8 5 | u32 askerSlot | u32 reqId | u32 holderSlot | u64 ledger id | i32 x | i32 y | u8 bagHas | i32 bagX | i32 bagY |
                 u8 len + box key | u8 len + section | u8 len + pack section | u16 len + item bytes   (43 bytes + the texts and bytes)
     ANSWER (6): u8 6 | u32 askerSlot | u32 reqId | u32 holderSlot | u8 answer | u8 step | i32 writer hint   (19 bytes)
   askerSlot / reqId / holderSlot: the take's transfer id (handrec.h). answer: 1 DONE, 2 ALREADY IN, 3 NOT HOLDER, 4 WAIT. step: where a
   DONE put it (endorder.h kCell .. kGround; 255 none). writer hint: with NOT HOLDER, the slot the answering game reads as the box's
   writer (-1 not known).
   Header-only, no engine types; shared by items.cpp and the offline suite. C++03. */

#include <string>
#include <vector>

namespace coopret {

const unsigned int kGameProtocolReturn = 254u;   /* the game-to-game protocol these kinds came in (handrec.h kGameProtocol) */
const int kMsgReturn = 5, kMsgAnswer = 6;
const size_t kReturnFixed = 43u, kAnswerLen = 19u;
const size_t kTextMax = 255u, kItemMax = 65535u;
const int kAnsDone = 1, kAnsAlreadyIn = 2, kAnsNotHolder = 3, kAnsWait = 4;
const int kStepNone = 255;

struct ReturnMsg
{
    unsigned int asker, reqId, holder;
    unsigned long long ledgerId;
    int x, y;
    int bagHas, bagX, bagY;
    std::string boxKey, section, bagSection, item;
    ReturnMsg() : asker(0), reqId(0), holder(0), ledgerId(0ULL), x(0), y(0), bagHas(0), bagX(0), bagY(0) {}
};
struct AnswerMsg
{
    unsigned int asker, reqId, holder;
    int answer, step, hint;
    AnswerMsg() : asker(0), reqId(0), holder(0), answer(0), step(kStepNone), hint(-1) {}
};

/* THE RETURN'S LEDGER ID: fixed by the take's asker slot and request id (recorded under the transfer holder's slot), bit 62 set so it
   never meets an id a game minted from its clock (BoxChangeIdNext: ms << 16, below 2^62 until the year 4000); never the doubt bit */
inline unsigned long long LedgerId(int askerSlot, unsigned int reqId)
{
    return (1ULL << 62) | ((unsigned long long)((unsigned int)askerSlot & 0x3FFFFFFFu) << 32) | (unsigned long long)reqId;
}
inline int AnswerOk(int a) { return (a >= kAnsDone && a <= kAnsWait) ? 1 : 0; }
inline const char* AnswerName(int a)
{
    switch (a)
    {
    case kAnsDone: return "done";
    case kAnsAlreadyIn: return "already in";
    case kAnsNotHolder: return "refused - not the box's writer";
    case kAnsWait: return "wait - cannot place it now";
    default: return "?";
    }
}

/* ---- the wire ---- */
inline void RtPut32(std::vector<char>* b, unsigned int v)
{
    b->push_back((char)(v & 0xFF)); b->push_back((char)((v >> 8) & 0xFF)); b->push_back((char)((v >> 16) & 0xFF)); b->push_back((char)((v >> 24) & 0xFF));
}
inline unsigned int RtGet32(const char* p)
{
    return (unsigned int)(unsigned char)p[0] | ((unsigned int)(unsigned char)p[1] << 8) | ((unsigned int)(unsigned char)p[2] << 16)
         | ((unsigned int)(unsigned char)p[3] << 24);
}
inline int RtText(std::vector<char>* b, const std::string& s)
{
    if (s.size() > kTextMax) return 0;
    b->push_back((char)(unsigned char)s.size());
    b->insert(b->end(), s.begin(), s.end());
    return 1;
}
inline int RtGetText(const char* p, size_t n, size_t* at, std::string* out)
{
    if (*at >= n) return 0;
    const size_t len = (size_t)(unsigned char)p[*at];
    if (n - *at - 1 < len) return 0;
    out->assign(p + *at + 1, len);
    *at += 1 + len;
    return 1;
}
/* 0 = not encoded (a text over 255 bytes, item bytes empty or over 65535, a slot above 2^31-1, no ledger id) */
inline int EncodeReturn(const ReturnMsg& m, std::vector<char>* out)
{
    if (out == 0 || m.item.empty() || m.item.size() > kItemMax || m.boxKey.empty() || m.ledgerId == 0ULL
        || m.asker > 0x7FFFFFFFu || m.holder > 0x7FFFFFFFu || (m.bagHas != 0 && m.bagSection.empty())) return 0;
    std::vector<char> b;
    b.push_back((char)kMsgReturn);
    RtPut32(&b, m.asker); RtPut32(&b, m.reqId); RtPut32(&b, m.holder);
    RtPut32(&b, (unsigned int)(m.ledgerId & 0xFFFFFFFFULL)); RtPut32(&b, (unsigned int)(m.ledgerId >> 32));
    RtPut32(&b, (unsigned int)m.x); RtPut32(&b, (unsigned int)m.y);
    b.push_back((char)(m.bagHas != 0 ? 1 : 0));
    RtPut32(&b, (unsigned int)(m.bagHas != 0 ? m.bagX : 0)); RtPut32(&b, (unsigned int)(m.bagHas != 0 ? m.bagY : 0));
    if (RtText(&b, m.boxKey) == 0 || RtText(&b, m.section) == 0 || RtText(&b, m.bagHas != 0 ? m.bagSection : std::string()) == 0) return 0;
    b.push_back((char)(m.item.size() & 0xFF)); b.push_back((char)((m.item.size() >> 8) & 0xFF));
    b.insert(b.end(), m.item.begin(), m.item.end());
    out->swap(b);
    return 1;
}
/* 0 on any malformed field, a cut or a longer message (never half-read) */
inline int DecodeReturn(const char* p, size_t n, ReturnMsg* out)
{
    if (p == 0 || out == 0 || n < kReturnFixed || (int)(unsigned char)p[0] != kMsgReturn) return 0;
    ReturnMsg r;
    r.asker = RtGet32(p + 1); r.reqId = RtGet32(p + 5); r.holder = RtGet32(p + 9);
    r.ledgerId = (unsigned long long)RtGet32(p + 13) | ((unsigned long long)RtGet32(p + 17) << 32);
    r.x = (int)RtGet32(p + 21); r.y = (int)RtGet32(p + 25);
    const int bh = (int)(unsigned char)p[29];
    if (bh > 1) return 0;
    r.bagHas = bh; r.bagX = (int)RtGet32(p + 30); r.bagY = (int)RtGet32(p + 34);
    size_t at = 38;
    if (RtGetText(p, n, &at, &r.boxKey) == 0 || RtGetText(p, n, &at, &r.section) == 0 || RtGetText(p, n, &at, &r.bagSection) == 0) return 0;
    if (n - at < 2) return 0;
    const size_t il = (size_t)(unsigned char)p[at] | ((size_t)(unsigned char)p[at + 1] << 8);
    at += 2;
    if (n - at != il) return 0;
    r.item.assign(p + at, il);
    if (r.item.empty() || r.boxKey.empty() || r.ledgerId == 0ULL || r.asker > 0x7FFFFFFFu || r.holder > 0x7FFFFFFFu
        || (r.bagHas != 0) != !r.bagSection.empty()) return 0;
    if (r.bagHas == 0 && (r.bagX != 0 || r.bagY != 0)) return 0;
    *out = r;
    return 1;
}
inline int EncodeAnswer(const AnswerMsg& m, std::vector<char>* out)
{
    if (out == 0 || AnswerOk(m.answer) == 0 || m.asker > 0x7FFFFFFFu || m.holder > 0x7FFFFFFFu || m.step < 0 || m.step > 255) return 0;
    std::vector<char> b;
    b.push_back((char)kMsgAnswer);
    RtPut32(&b, m.asker); RtPut32(&b, m.reqId); RtPut32(&b, m.holder);
    b.push_back((char)(unsigned char)m.answer);
    b.push_back((char)(unsigned char)m.step);
    RtPut32(&b, (unsigned int)m.hint);
    out->swap(b);
    return 1;
}
inline int DecodeAnswer(const char* p, size_t n, AnswerMsg* out)
{
    if (p == 0 || out == 0 || n != kAnswerLen || (int)(unsigned char)p[0] != kMsgAnswer) return 0;
    AnswerMsg a;
    a.asker = RtGet32(p + 1); a.reqId = RtGet32(p + 5); a.holder = RtGet32(p + 9);
    a.answer = (int)(unsigned char)p[13]; a.step = (int)(unsigned char)p[14]; a.hint = (int)RtGet32(p + 15);
    if (AnswerOk(a.answer) == 0 || a.asker > 0x7FFFFFFFu || a.holder > 0x7FFFFFFFu || a.hint < -1) return 0;
    *out = a;
    return 1;
}
/* is this MSG_ITEM_HANDOVER body one of these two kinds (its first byte) */
inline int IsReturnKind(const char* p, size_t n)
{
    return (p != 0 && n > 0 && ((int)(unsigned char)p[0] == kMsgReturn || (int)(unsigned char)p[0] == kMsgAnswer)) ? 1 : 0;
}

/* ---- the pure decisions ---- */

/* WHERE A SENDS (A's side, read live at each send): A itself when A writes the box now (writesHere - A then runs the holder's decision
   itself); else the game holding the box's area now (areaHolder, -1 unknown: nobody to send to); that game's own NOT HOLDER answer may
   name the box's writer (hint, from hintFrom) - it is asked instead while the area's holder is still the game that named it. */
inline int Target(int writesHere, int me, int areaHolder, int hintFrom, int hint)
{
    if (writesHere != 0 && me >= 0) return me;
    if (areaHolder < 0) return -1;
    if (hint >= 0 && hintFrom == areaHolder && hint != areaHolder) return hint;
    return areaHolder;
}
/* WHEN A SENDS. Retries are covered by recurrence, never by a timer alone: each recurring check with the taker (its VERDICT 0 - the
   60 s QUERY's answer) sends again; between checks a send goes only when the target changed (an area-holder change, or a NOT
   HOLDER answer naming another writer) or a link came up since the last send. */
const int kTrCheck = 0, kTrScan = 1, kTrAnswer = 2;
inline int SendDue(int trigger, int target, int sentTo, int linkChanged)
{
    if (target < 0) return 0;
    if (trigger == kTrCheck) return 1;
    if (sentTo < 0 || target != sentTo) return 1;
    return (linkChanged != 0) ? 1 : 0;
}
/* THE HOLDER'S DECISION on a RETURN. fromHolder: the sender is the take's transfer holder (else nothing is answered: kHdIgnore);
   boxHere: the box resolves in this game's world; writes: this game is its writer now (the box's verdict 'mine'); groundMine: the box
   is not here, and this game holds the ground at the box's position (the key's position) - the box is gone; inLedger: the box's
   ledger (its kept record, this game's own writes waiting for their answer, or the entries its next write carries) holds the id,
   exact or as doubt, or the id is at or below its slot's floor - or this process put that unit on the ground already. */
const int kHdIgnore = 0, kHdNotHolder = 1, kHdAlreadyIn = 2, kHdPlaceBox = 3, kHdPlaceGround = 4;
inline int HolderDecide(int fromHolder, int boxHere, int writes, int groundMine, int inLedger)
{
    if (fromHolder == 0) return kHdIgnore;
    if (boxHere != 0)
    {
        if (writes == 0) return kHdNotHolder;
        return (inLedger != 0) ? kHdAlreadyIn : kHdPlaceBox;
    }
    if (groundMine == 0) return kHdNotHolder;
    return (inLedger != 0) ? kHdAlreadyIn : kHdPlaceGround;
}
/* the ledger's answer read as 'in': found (exact 1 / doubt 2 - it reached the box's line once; placing again risks a second unit), or
   the id is at or below its slot's floor (the ledger can no longer tell - read as in, never placed a second time) */
inline int LedgerSaysIn(int found, int belowFloor) { return (found != 0 || belowFloor != 0) ? 1 : 0; }
/* the holder's answer from its placing: put 1 / 2 (the cell it left / elsewhere in the box) DONE; -1 the engine faulted - the unit may be
   half-filed in the box, so DONE (never placed twice, the fault counted); 0 nothing in the box took it - the ground at the box next
   (groundEnded 1 DONE, else WAIT: the built unit is freed and the next RETURN tries again) */
inline int PlaceAnswer(int put, int groundTried, int groundEnded)
{
    if (put == 1 || put == 2 || put < 0) return kAnsDone;
    if (groundTried != 0 && groundEnded != 0) return kAnsDone;
    return kAnsWait;
}
/* THE HOLDER'S BOX READY FOR A RETURN: the box as this game writes it is past its stored record - else a unit put in now is dropped
   when that record is laid, while its ledger id stays. writeGo: the box write's own gate passes (boxrec.h BoxWriteGate kBwgGo);
   storedWait: a newer stored record a refusal named is waited for (BoxStoredWait); roleSeenWait: a change this game saw while the old
   holder wrote is waited for (BoxRoleSeenWait kBrsWait - the old holder's hand-over write). kPrReady places; any other answers WAIT. */
const int kPrReady = 0, kPrGate = 1, kPrStored = 2, kPrSeen = 3;
inline int PlaceReady(int writeGo, int storedWait, int roleSeenWait)
{
    if (writeGo == 0) return kPrGate;
    if (storedWait != 0) return kPrStored;
    if (roleSeenWait != 0) return kPrSeen;
    return kPrReady;
}
inline const char* PlaceReadyName(int r)
{
    switch (r)
    {
    case kPrReady: return "ready";
    case kPrGate: return "its stored record not laid yet";
    case kPrStored: return "a newer stored record is on its way";
    case kPrSeen: return "the old holder's write of a change seen here is on its way";
    default: return "?";
    }
}
/* A NOT HOLDER RE-READ sends again only once per check / scan trigger (left), and only to another game than the one that refused */
inline int RereadDue(int left, int target, int refuser) { return (left > 0 && target >= 0 && target != refuser) ? 1 : 0; }
/* A ON AN ANSWER: DONE / ALREADY IN end the escrow row and the line (returned); NOT HOLDER re-reads the holder and sends to the new
   one at once (SendDue with kTrAnswer: only when the target is now another game); WAIT keeps it open for the next trigger. An answer
   from a game this return was not last sent to is not an answer to it (stale) - except DONE / ALREADY IN, which say where the unit is. */
const int kAaEnd = 0, kAaReread = 1, kAaKeep = 2, kAaStale = 3;
inline int OnAnswer(int answer, int fromIsSentTo)
{
    if (answer == kAnsDone || answer == kAnsAlreadyIn) return kAaEnd;
    if (fromIsSentTo == 0) return kAaStale;
    return (answer == kAnsNotHolder) ? kAaReread : kAaKeep;
}
/* WHICH ESCROWED TAKE TAKES THE RETURN (A's put-back of a row): a box row with a hand-over line (its bytes are what the writer places)
   that this game no longer writes, or one whose return is open (the area came back to A meanwhile - A never puts the kept unit back
   itself while a return is open; A runs the holder's decision, ledger first, as any holder would). A character's escrowed take is not
   this road (its writer is the character's owner, not a box's) - its arm keeps it as before. */
inline int RowTakesReturn(int escrow, int isBox, int hasLine, int notOursNow, int returnOpen)
{
    return (escrow != 0 && isBox != 0 && hasLine != 0 && (notOursNow != 0 || returnOpen != 0)) ? 1 : 0;
}
/* THE TAKER'S OWN END: a lapsed / refused take whose units went back into the box on this game (the cell it left or any cell) while
   this game writes that box records the return's id in the box's ledger - its copy is the unit */
inline int TakerEndRecords(int isBox, int putBack, int writes, int holderSlot, int mySlot)
{
    return (isBox != 0 && putBack != 0 && writes != 0 && holderSlot >= 0 && mySlot >= 0) ? 1 : 0;
}

}   /* namespace coopret */

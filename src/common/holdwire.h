#pragma once
/* P105 build 2 (row P105; .modding/investigations/p105-boxmove-cursor-design-2026-10-02.md sections 3-5, 15.3-15.5): AN ITEM LIFTED
   OUT OF A CONTAINER ANOTHER GAME WRITES IS HELD THERE, AND PUT DOWN THERE.
     HOLD  (ITEM_REQUEST dir 2) "the item at square S of that container is on my cursor": the writer lifts it out of its own copy into
           a hold row (alive, in no inventory) - the other players see it gone and cannot take it.
     LAND  (ITEM_REQUEST dir 3) "the item I hold under hold H went down at square T of the same container, or of ANOTHER BOX the same
           game writes" (the taker box key names that box - T-159, protocol 138): the writer puts its kept object there (placed,
           merged onto the stack there, back onto the stack it came off, or swapped in).
     A move inside one container (piece A), or from one box to another box the same game writes, is a HOLD followed by a LAND. A
     drop anywhere else is a LAND back onto the item's own square, sent first, and then the road the drop always took (the link is
     ordered, so the writer has the item back in its square when that road's request arrives).
   Every publication the writer makes for a HOLD / LAND carries a request tag 'RQT1' {request id, the asker's slot}; the asker never
   applies a publication tagged with its own slot - it already shows that change (the absorb rule, design 3.4).

   THE WIRE (protocol 126; 138: a LAND's taker box key may name another box). Every block below is a fixed-size TRAILER, the last bytes of its message (an ITEM_REQUEST's
   'HLD1' sits just before the 'ASK1' trailer every request ends with, game protocol 180: boxrec.h AskTail), announced by the message's own
   leading byte so no reader ever has to guess whether it is there:
     ITEM_REQUEST  dir byte 2 (HOLD) / 3 (LAND)  ->  'HLD1' {u32 tag, u32 hold id, u8 how, u32 asker slot}         13 bytes
     ITEM_CONFIRM  ok byte 2 (= ok, with where)   ->  'LND1' {u32 tag, u8 where, u32 x, u32 y}                      13 bytes
     ITEM_MOVE     op byte | 0x80                 ->  'RQT1' {u32 tag, u32 request id, u32 asker slot}              12 bytes
   'HLD1' how: a LAND's kHow*; a HOLD's 1 = the whole item at that square (whatever count the writer's square holds - its answer says
   the count), 0 = exactly `quantity` units off the stack. The asker's slot is copied by the writer into every 'RQT1' it publishes.
   A refusal of a HOLD / LAND says why in the existing 'GND1' reason block (1 not the writer, 2 gone, 3 busy, 4 the access policy).
   Integers are little-endian, as everywhere on this wire.
   Header-only, no engine types; shared by items.cpp, session.cpp and the offline suite (coop-test). C++03. */

#include <cstddef>
#include <vector>

namespace coophold {

const int kDirHold = 2, kDirLand = 3;
const unsigned int kTagHold = 0x31444C48u;   /* "HLD1" */
const unsigned int kTagLand = 0x31444E4Cu;   /* "LND1" */
const unsigned int kTagReq  = 0x31545152u;   /* "RQT1" */
const size_t kHoldTailLen = 13, kLandTailLen = 13, kReqTagLen = 12;
const int kMoveTagFlag = 0x80;   /* ITEM_MOVE: the op byte's high bit = an 'RQT1' trailer */
const int kConfirmOkLand = 2;    /* ITEM_CONFIRM: the ok byte 2 = ok, with an 'LND1' trailer */

/* how the item went down (LAND) */
/* T-1533 design B step 1 (game protocol 255): kHowKeep - the hold's container is written by the ASKER now (its area moved to the asker
   while the item was on the cursor, read live at the drop): the asker keeps the item where it dropped it, and the old writer ends the
   hold with no put-back (its escrow object is destroyed, nothing published - the asker's copy is the one that counts). */
const int kHowPlaced = 0, kHowMerged = 1, kHowBack = 2, kHowSwap = 3, kHowKeep = 4, kHowCount = 5;
/* F2629 (game protocol 264): kHowGround - the asker's player let the held item go over open ground and the asker made NO ground item
   (its engine's spill of that item, or its body's drop, was not run): the writer drops the held item on the ground at its container (a
   box, or a body: at its feet) on the one drop road
   (announced to every game as the writer's own spill) and answers where kWhereGround. A ground LAND names no rest. A game of 263 refuses
   how 6 as out of range (TakeHoldTail), so the pair SHIPS TOGETHER. */
const int kHowGround = 6;
const unsigned int kGameProtocolGroundLand = 264u;
/* where the writer actually put it (LND1) */
const int kWhereExact = 0, kWhereOld = 1, kWhereFree = 2, kWhereGround = 3, kWhereKept = 4, kWhereCount = 5;
/* why a HOLD / LAND was refused (the GND1 reason values) */
const int kReasonNotWriter = 1, kReasonGone = 2, kReasonBusy = 3, kReasonPolicy = 4;

inline void PutU32Le(std::vector<char>* b, unsigned int v)
{
    b->push_back((char)(unsigned char)(v & 0xFFu)); b->push_back((char)(unsigned char)((v >> 8) & 0xFFu));
    b->push_back((char)(unsigned char)((v >> 16) & 0xFFu)); b->push_back((char)(unsigned char)((v >> 24) & 0xFFu));
}
inline unsigned int GetU32Le(const char* p)
{
    const unsigned char* u = (const unsigned char*)p;
    return (unsigned int)u[0] | ((unsigned int)u[1] << 8) | ((unsigned int)u[2] << 16) | ((unsigned int)u[3] << 24);
}

struct HoldTail { unsigned int holdId; int how; int slot; unsigned int restHold; int restUnits;   /* restHold / restUnits: a take commit's 'RST1' (F2434) */
                  HoldTail() : holdId(0u), how(0), slot(-1), restHold(0u), restUnits(0) {} };
struct LandTail { int where; int x, y; LandTail() : where(0), x(0), y(0) {} };
struct ReqTag { unsigned int reqId; int slot; ReqTag() : reqId(0u), slot(-1) {} };

inline void PutHoldTail(std::vector<char>* b, const HoldTail& t)
{
    PutU32Le(b, kTagHold); PutU32Le(b, t.holdId); b->push_back((char)(unsigned char)t.how); PutU32Le(b, (unsigned int)t.slot);
}
/* The last kHoldTailLen bytes of a message of n bytes. 1 = read; 0 = too short, another tag, or a `how` out of range. */
inline int TakeHoldTail(const char* p, size_t n, HoldTail* t)
{
    if (p == 0 || n < kHoldTailLen) return 0;
    const char* q = p + (n - kHoldTailLen);
    if (GetU32Le(q) != kTagHold) return 0;
    const int how = (int)(unsigned char)q[8];
    if (how < 0 || (how >= kHowCount && how != 5 && how != kHowGround && !((how & 8) != 0 && (how & ~8) < kHowCount))) return 0;   /* 5: a take commit's rest kept; 6: a ground LAND; bit 8: a LAND's (the reader checks HowOk) */
    t->holdId = GetU32Le(q + 4); t->how = how; t->slot = (int)GetU32Le(q + 9);
    return 1;
}
inline void PutLandTail(std::vector<char>* b, const LandTail& t)
{
    PutU32Le(b, kTagLand); b->push_back((char)(unsigned char)t.where); PutU32Le(b, (unsigned int)t.x); PutU32Le(b, (unsigned int)t.y);
}
inline int TakeLandTail(const char* p, size_t n, LandTail* t)
{
    if (p == 0 || n < kLandTailLen) return 0;
    const char* q = p + (n - kLandTailLen);
    if (GetU32Le(q) != kTagLand) return 0;
    const int w = (int)(unsigned char)q[4];
    if (w < 0 || w >= kWhereCount) return 0;
    t->where = w; t->x = (int)GetU32Le(q + 5); t->y = (int)GetU32Le(q + 9);
    return 1;
}
inline void PutReqTag(std::vector<char>* b, const ReqTag& t)
{
    PutU32Le(b, kTagReq); PutU32Le(b, t.reqId); PutU32Le(b, (unsigned int)t.slot);
}
inline int TakeReqTag(const char* p, size_t n, ReqTag* t)
{
    if (p == 0 || n < kReqTagLen) return 0;
    const char* q = p + (n - kReqTagLen);
    if (GetU32Le(q) != kTagReq) return 0;
    t->reqId = GetU32Le(q + 4); t->slot = (int)GetU32Le(q + 8);
    return 1;
}

/* THE ABSORB RULE (design 3.4): a publication tagged with THIS game's own slot is the writer's effect of a request this game made and
   already shows - never applied. Every other game applies it as ordinary truth. -1 (no notebook slot) is a slot like any other: two
   games with no slot are only ever the asker and the writer, and the writer never receives its own publication. */
inline int AbsorbTagged(int tagHas, int tagSlot, int mySlot)
{
    return (tagHas != 0 && tagSlot == mySlot) ? 1 : 0;
}

/* THE WRITER'S HOLD STEP, in order (design 4.2): a repeat of a hold it granted is answered again from its row (nothing moves); then
   authority, then the box's access policy, then a test lever's refusal, then room in the hold table. -1 = answer the repeat, 0 = take
   the item, else the refusal reason. */
const int kHsRepeat = -1, kHsTake = 0;
inline int HoldServeStep(int repeatRow, int isWriter, int accessOk, int refuseNext, int tableFull)
{
    if (repeatRow != 0) return kHsRepeat;
    if (isWriter == 0) return kReasonNotWriter;
    if (accessOk == 0) return kReasonPolicy;
    if (refuseNext == kReasonGone || refuseNext == kReasonBusy || refuseNext == kReasonPolicy) return refuseNext;
    if (tableFull != 0) return kReasonBusy;
    return kHsTake;
}

/* WHERE A LAND GOES on the writer (design 4.3 + 15.3), from live reads at the moment it is applied:
   cellFits  the target square is empty and the kept object fits there; mergeOk  the target holds a stack of the same record with room
   for the units (the stack limit read first); oldFits  the hold's own square takes it; freeFound  some other square of the section
   takes it. A placed / swapped item goes into the square asked for; merged / back units onto the stack there. Anything else is the
   writer's own player having changed the box meanwhile: its old square, then (units off a stack - mergeOldOk: the stack they came
   off is still there with room) back onto that stack, then any square, else it is KEPT (parked, placed when room appears; a
   character's kept item then tries its main section, and later the ground at its feet) - every one
   of those is answered where != exact, and the asker re-asks the box. freeTargetFirst (T-159, a LAND into another box whose free
   square is in that box - LandFreeFrom kLfTarget): the player chose that box, so a free square there comes before the way home. */
const int kLpPlaceExact = 0, kLpMergeExact = 1, kLpOld = 2, kLpFree = 3, kLpKeep = 4, kLpMergeOld = 5;
inline int LandPlan(int how, int cellFits, int mergeOk, int oldFits, int freeFound, int mergeOldOk = 0, int freeTargetFirst = 0)
{
    if ((how == kHowPlaced || how == kHowSwap) && cellFits != 0) return kLpPlaceExact;
    if ((how == kHowMerged || how == kHowBack) && mergeOk != 0) return kLpMergeExact;
    if (freeTargetFirst != 0 && freeFound != 0) return kLpFree;
    if (oldFits != 0) return kLpOld;
    if (mergeOldOk != 0) return kLpMergeOld;
    if (freeFound != 0) return kLpFree;
    return kLpKeep;
}
inline int LandWhereOf(int plan)
{
    if (plan == kLpPlaceExact || plan == kLpMergeExact) return kWhereExact;
    if (plan == kLpOld || plan == kLpMergeOld) return kWhereOld;
    if (plan == kLpFree) return kWhereFree;
    return kWhereKept;
}

/* WHAT THE ASKER DOES WITH AN ANSWER (design 5.3). kind 0 HOLD, 1 LAND. onCursor: the held object is still on this game's cursor. */
const int kAnNone = 0, kAnReaskBox = 1, kAnPutBackReaskBox = 2, kAnAskAgain = 3;
inline int AnswerAction(int kind, int ok, int reason, int where, int onCursor)
{
    if (ok != 0) return (kind == 1 && where != kWhereExact) ? kAnReaskBox : kAnNone;
    if (reason == kReasonNotWriter || reason == kReasonBusy) return kAnAskAgain;   /* never guessed: the same id, asked again */
    if (kind == 0 && onCursor != 0) return kAnPutBackReaskBox;                      /* gone / policy: the item goes back, the box is re-read */
    return kAnReaskBox;
}

/* HOW THE ASKER NAMES ITS DROP (design 5.2). sameContainer: the drop's square is in the container the hold came out of;
   mergedThere: the engine merged the item onto a stack at that square (that stack's own removal rang at the same square in the same
   drain); displacedThere: a different item was lifted off that square onto the cursor (a swap); backOnOwnStack: a split's units went
   back onto the stack they came off. -1 = not a LAND into the same container: the hold is landed BACK on its own square first. */
inline int HowAtDrop(int sameContainer, int mergedThere, int displacedThere, int backOnOwnStack)
{
    if (sameContainer == 0) return -1;
    if (backOnOwnStack != 0) return kHowBack;
    if (mergedThere != 0) return kHowMerged;
    if (displacedThere != 0) return kHowSwap;
    return kHowPlaced;
}

/* FOLD 1 (review HIGH-1 / MED-1, 2026-10-02): THE ASKER'S HOLD ROW AGAINST ITS LAND. A HOLD row is done once its LAND is answered
   for good, granted or not: a hold never granted (refused busy / not the writer and waiting, its send lost, or still on the way) has
   nothing left to wait for once the item is down - before, such a row stayed open and kept its box from every resync (HdBoxPending).
   A granted hold is done as soon as its LAND goes out (unchanged). */
inline int HoldRowDone(int granted, int landed, int landAnswered)
{
    return ((granted != 0 && landed != 0) || landAnswered != 0) ? 1 : 0;
}
/* An answer to a HOLD row already done. A GRANT for a hold never granted before, whose LAND was REFUSED, means the LAND overtook the
   HOLD (the road switched between the two sends, or a re-ask was granted after the drop): the writer now keeps the item for nobody -
   the LAND is sent again under a new id (the writer caches the old id's refusal). Anything else is swallowed. */
const int kLaSwallow = 0, kLaResendLand = 1;
inline int HoldLateAnswer(int ok, int wasGranted, int landAnswered, int landRefused)
{
    return (ok != 0 && wasGranted == 0 && landAnswered != 0 && landRefused != 0) ? kLaResendLand : kLaSwallow;
}
/* FOLD 1 (review LOW): a LAND is never refused for table space. A new HOLD is opened only while the rows free to take (unused or
   done) cover it, its own LAND and one LAND for every open hold not yet landed. */
inline int HoldRoomOk(int available, int openHolds)
{
    return (available >= openHolds + 2) ? 1 : 0;
}

/* FOLD 2 (H1 / H2, 2026-10-02): A HOLD'S ITEM ON THE GROUND AT ITS BOX. When this game stops writing a box with a hold open on it,
   or a zone write finds no room, the kept item is dropped at the box on the one drop road (announced to every game). d: the drop's
   answer - 1 on the ground: the hold ends; -1 FAULTED: the hold ends too (the item may be on the ground already - never added into
   the box again, T-164's rule); 0 not placed (no position read, no ground code, the engine did not place it): the put-back. */
const int kGdEnded = 0, kGdEndedFault = 1, kGdPutBack = 2;
inline int GroundDropNext(int d)
{
    if (d == 1) return kGdEnded;
    if (d < 0) return kGdEndedFault;
    return kGdPutBack;
}
/* F2629: THE WRITER'S GROUND LAND (HdServeLand, how kHowGround). next: GroundDropNext of the held item's drop at the box, or at the feet of
   the character the hold is out of (T-1224). kGlGround = on the ground, or a drop that faulted (it may be on the ground: never put back) - answered ok, where
   kWhereGround, the hold ends; kGlBack = not placed (no position read, no ground code) - it goes back into the
   hold's own container, so the item is never lost (a box: the asker re-asks it on the answer; a character: published to every game) */
const int kGlGround = 0, kGlBack = 1;
inline int GroundLandServe(int next) { return (next != kGdPutBack) ? kGlGround : kGlBack; }
/* T-1224: A BODY'S DROP OF AN ITEM LIFTED OUT OF IT (GrCharDrop on the main thread, before the engine's drop). srcMine: this game runs that
   character now; held: a HOLD of this game names the item (the held row, or the units off its stack) and heldUnits are its units; fresh: the
   item was lifted and dropped before a drain could open its HOLD, or none could be opened; units: the item's count now; partGiven: a give
   just before took units off it into another inventory and left this count. 1 = NOT run here: the game that runs the body drops the item
   (one ground LAND naming the units left, HdLandBack); 0 = the engine's drop, as always - also when units went some other way */
inline int BodyDropUnseen(int srcMine, int held, int heldUnits, int fresh, int units, int partGiven)
{
    if (srcMine != 0) return 0;
    if (held != 0) return (units > 0 && (units == heldUnits || (partGiven != 0 && units < heldUnits))) ? 1 : 0;
    return (fresh != 0) ? 1 : 0;
}
/* the writer's ground LAND: how many of the hold's units go down. asked: the units its HOLD named (0 = a rest's hold: all of it); named: the
   units the LAND names - fewer: a give took the difference into the asker's inventory, whose game published it */
inline int GroundUnitsLeft(int units, int asked, int named)
{
    const int taken = (asked > 0 ? asked : units) - named;
    return (named > 0 && taken > 0 && taken < units) ? units - taken : units;
}
/* FOLD 2 (H3): WHICH ANSWERS THE WRITER REMEMBERS (kind 0 HOLD, 1 LAND). A grant and a refusal "gone" are final, and for a HOLD the
   access policy's refusal too: a repeat of that id is answered from the record, nothing moved. "Not the writer" and "busy" are asked
   again under the same id and decided afresh - never remembered. */
inline int AnswerFinal(int kind, int ok, int reason)
{
    if (ok != 0 || reason == kReasonGone) return 1;
    return (kind == 0 && reason == kReasonPolicy) ? 1 : 0;
}
/* WHEN A REFUSED LAND IS FINAL on the writer. "Gone" is final (AnswerFinal). "Not the writer" is asked again under the same id (the
   asker's delay doubles from 1 s to 30 s), so the writer counts those refusals on its hold row: the kLandNotWriterFinal-th (about 4
   minutes of asking) is answered "gone" instead - remembered, so a repeat of that id gets the same answer; the asker re-reads the box
   and stops - and the row is PARKED, ending on its own road by the end order (endorder.h): a box this game no longer writes puts the
   item on the ground at the box once the box is loaded here; a character's item takes its put-back. So one writer is asked a LAND at
   most kLandNotWriterFinal times, never forever. The parked row itself waits while its box is neither written nor loaded here: no end
   exists for it without a new message, and a save or teardown before then loses the item (the saved-escrow stage). */
const int kLandNotWriterFinal = 12;
inline int LandRefusalFinal(int reason, int notWriterSeen)
{
    if (reason == kReasonGone) return 1;
    return (reason == kReasonNotWriter && notWriterSeen >= kLandNotWriterFinal) ? 1 : 0;
}
/* FOLD 2 (H3 / H4): THE WRITER'S FIRST LOOK AT A HOLD, before HoldServeStep. An open row for the id: the ordinary step (its repeat
   answer). No row but a remembered final answer for the id: that answer again, nothing moved (a duplicate HOLD after its hold ended).
   No row, no record, but a LAND for this hold id already refused "gone": the LAND overtook the HOLD (the road switched between the two
   sends, or the asker's edge sent a LAND back for a hold not answered yet) - the HOLD is refused "gone" and nothing is taken, so the
   item stays on its own square, where a hold landed back would put it. */
const int kHpStep = 0, kHpRecord = 1, kHpLandFirst = 2;
inline int HoldPreStep(int openRow, int recordFound, int landRefusedFound)
{
    if (openRow != 0) return kHpStep;
    if (recordFound != 0) return kHpRecord;
    if (landRefusedFound != 0) return kHpLandFirst;
    return kHpStep;
}

/* T-159: A DROP INTO ANOTHER BOX THE SAME GAME WRITES. An item lifted out of box X that another game writes (held, or a one-tick move)
   and put down in box Y is a LAND into Y when: X and Y are both boxes; Y is not inside a pack and not a shop facade's half; this game
   does not write Y but knows who does (the area verdict says another game holds it) and Y has a key; and the game that writes Y is the
   game that writes X - the slots this game's requests for the two boxes would go to are equal (-1 included: with no slot known for
   either, both requests go to the one linked game). 1 = a LAND into Y; 0 = the road a drop elsewhere always took (a LAND back onto
   X's own square first). */
inline int LandIntoOtherBox(int srcIsBox, int dstIsBox, int dstMine, int dstHeld, int dstKeyHas, int dstInBag, int dstFacade,
                            int srcWriterSlot, int dstWriterSlot)
{
    if (srcIsBox == 0 || dstIsBox == 0 || dstMine != 0 || dstHeld == 0 || dstKeyHas == 0 || dstInBag != 0 || dstFacade != 0) return 0;
    return (srcWriterSlot == dstWriterSlot) ? 1 : 0;
}
/* T-159: THE WRITER'S LOOK AT A LAND INTO ANOTHER BOX. The other box takes the item only when this game writes it too (read live),
   its access policy lets that player in, and it is not a registered shop piece (never held for, or filled by, another player's
   cursor). Otherwise the target is BARRED and the LAND is planned with no target square: the item goes back to its own square in
   its own box, then any square there, else it is kept and placed when room appears (on the ground at the box only when this game
   stops writing it or writes its zone) - never doubled; the answer says
   where (not exact), so the asker re-reads both boxes. A LAND inside one container is never barred here. */
inline int LandTargetOpen(int otherBox, int targetWriter, int targetAccess, int targetShopPiece)
{
    if (otherBox == 0) return 1;
    return (targetWriter != 0 && targetAccess != 0 && targetShopPiece == 0) ? 1 : 0;
}
/* T-159: WHICH CONTAINER A LAND'S "any free square" comes from. Inside one container: that container (1). Into another box: a free
   square of the target box first (1), else a free square of the item's own box (2) - a full target sends the item home, it never
   waits while its own box has room. 0 = none (the item is kept). */
const int kLfNone = 0, kLfTarget = 1, kLfOwn = 2;
inline int LandFreeFrom(int otherBox, int targetOpen, int freeInTarget, int freeInOwn)
{
    if (otherBox == 0) return (freeInTarget != 0) ? kLfTarget : kLfNone;
    if (targetOpen != 0 && freeInTarget != 0) return kLfTarget;
    return (freeInOwn != 0) ? kLfOwn : kLfNone;
}
/* T-159: HOW THE ASKER RE-READS THE TARGET BOX after a LAND into another box that it must re-read (reask: the answer was not exact,
   or the LAND was refused). The engine here already showed the item in that box at the drop. When this game does not write the box,
   the ordinary ask (its writer's copy replaces this one). When this game WRITES it now (that box's area was handed to this game while
   the LAND was in flight), its own copy - with the item shown at the drop - is what counts here and an ordinary ask is answered
   "not the holder"; the box is PULLED instead: the previous writer's copy (the one the LAND was served against) goes in over this
   one, so the item is in the box the writer put it in and nowhere else, however it was dropped (placed, merged, swapped or split). */
const int kRrNone = 0, kRrAsk = 1, kRrPull = 2;
inline int LandTargetReread(int reask, int otherBox, int targetMineNow)
{
    if (reask == 0 || otherBox == 0) return kRrNone;
    return (targetMineNow != 0) ? kRrPull : kRrAsk;
}

/* ============================================================================================================================== */
/* T-1533 design B step 1 (game protocol 255; .modding/investigations/t1533/hld1-spec-2026-12-04.md): HOLD = PREPARE, EVERY DROP = A
   COMMIT NAMING THE HOLD. A held item dropped into this game's own container is no longer a LAND back followed by an ordinary TAKE:
   it is ONE TAKE that names the hold - its dir byte carries kDirCommitFlag and the request ends with the 'HLD1' trailer (the hold id,
   how 0, the asker's slot) in the place the HOLD / LAND ones take (before STK1 and ASK1). The writer serves it from the hold's escrow
   (the kept object), never from the square; a refusal other than "gone" makes the asker land the item back (the abort), and so does
   every exit of the take road that sends nothing (an outage refusal, a full table, a failed send). */
const int kDirCommitFlag = 0x10;
const unsigned int kGameProtocolCommit = 255u;
/* the dir byte written: a HOLD / LAND as itself; a take / give 0 / 1, with kDirCommitFlag when it names a hold */
inline int DirByteOf(int dir, unsigned int holdId)
{
    if (dir == kDirHold || dir == kDirLand) return dir;
    const int d = (dir != 0) ? 1 : 0;
    return (holdId != 0u) ? (d | kDirCommitFlag) : d;
}
/* 1 = the request carries an 'HLD1' trailer (a HOLD, a LAND, or a commit) */
inline int HoldTailWritten(int dir, unsigned int holdId)
{
    return (dir == kDirHold || dir == kDirLand || holdId != 0u) ? 1 : 0;
}
/* the reader's look at the dir byte. 1 = known: *dir 0 / 1 / 2 / 3, *tail 1 = an 'HLD1' trailer follows. 0 = a byte this build does
   not know (the body's own check refuses it as an unknown direction). */
inline int DirByteRead(int b, int* dir, int* tail)
{
    if (b == kDirHold || b == kDirLand) { *dir = b; *tail = 1; return 1; }
    const int d = b & ~kDirCommitFlag;
    if (d != 0 && d != 1) return 0;
    *dir = d; *tail = ((b & kDirCommitFlag) != 0) ? 1 : 0;
    return 1;
}
/* the dir byte the body reader is handed once the trailer is off: a HOLD / LAND is read take-shaped (0), a commit keeps its 0 / 1 */
inline int BodyDirByte(int dir) { return (dir == kDirHold || dir == kDirLand) ? 0 : dir; }
/* a commit must name a hold: a dir 0 / 1 request whose 'HLD1' says hold 0 is malformed (refused) */
inline int CommitTailOk(int dir, unsigned int holdId) { return (dir == kDirHold || dir == kDirLand || holdId != 0u) ? 1 : 0; }

/* THE ASKER'S ROAD AT A HELD DROP. srcNowMine: the area re-read at the drop says this game writes the hold's container now; dstMine:
   the drop's container is this game's own; same: the drop is into the hold's own container (not in a pack); otherBox: another box
   the same game writes (LandIntoOtherBox); dstGround: the drop is on the ground.
     kDrLand / kDrLandOtherBox  a LAND there (the caller is done)
     kDrCommit                  ONE TAKE naming the hold, no LAND back first (the caller's take road carries the hold id)
     kDrKeep                    a LAND with kHowKeep (the asker keeps it; the old writer ends the hold), then the road it always took
     kDrBackFirst               a LAND back onto its own square, then the road it always took - a ground item this game already made
                                (the drain's drop) and a third game's container or character (stays an undo: manager decision Q3)
     kDrLandGround              F2629: the ground with groundUnmade set (the let-go over open ground, its spill not run here) - ONE LAND
                                kHowGround: the writer drops the held item on its ground (the caller is done) */
const int kDrLand = 0, kDrLandOtherBox = 1, kDrCommit = 2, kDrKeep = 3, kDrBackFirst = 4, kDrLandGround = 5;
inline int HeldDropRoad(int srcNowMine, int dstMine, int same, int otherBox, int dstGround, int groundUnmade = 0)
{
    if (srcNowMine != 0) return kDrKeep;
    if (dstGround != 0) return (groundUnmade != 0) ? kDrLandGround : kDrBackFirst;
    if (dstMine == 0 && same != 0) return kDrLand;
    if (dstMine == 0 && otherBox != 0) return kDrLandOtherBox;
    if (dstMine != 0) return kDrCommit;
    return kDrBackFirst;
}
/* HdHeldDrop's answer to its caller for a road: 1 = done (a LAND went); 2 = the commit (the caller's TAKE names the hold); 0 = the
   caller goes on with the road that drop always took (after a LAND back, or a keep LAND) */
inline int HeldDropCallerNext(int road)
{
    if (road == kDrLand || road == kDrLandOtherBox || road == kDrLandGround) return 1;
    return (road == kDrCommit) ? 2 : 0;
}
/* F2629: THE LET-GO OVER OPEN GROUND (items.cpp detour_mouseReleaseNoWindow, before the engine's release). holdId: the hold naming the
   item on the cursor (0 = none: not paired yet, not nameable, or this game's own container); isBox: that hold is a box's (a mine node, an
   NPC storage box); srcNowMine: the area re-read now says this game writes that box. 1 = ARM: if the engine's release spills THAT item
   through the box's own drop (the ground branch; a give to a portrait or a put-back into the window spill nothing), the spill is not run
   here and ONE ground LAND goes instead (HeldDropRoad kDrLandGround); 0 = the engine's release as it always ran. */
inline int GroundReleaseArm(unsigned int holdId, int isBox, int srcNowMine)
{
    if (holdId == 0u || isBox == 0) return 0;
    return (HeldDropRoad(srcNowMine, 0, 0, 0, 1, 1) == kDrLandGround) ? 1 : 0;
}
/* the building spill met while armed (items.cpp detour_grBuildingDrop): 1 = it is the armed item's own (outermost) spill - not run */
inline int GroundReleaseSkip(int armed, unsigned long long armedItem, unsigned long long item, int outer)
{
    return (armed != 0 && outer != 0 && item != 0ull && item == armedItem) ? 1 : 0;
}
/* after the engine's release: skipped = its spill was not run; landId = the ground LAND's id (0 = none went - the hold was not open).
   kGeNone: nothing to do (the engine's own road ran); kGeLanded: the LAND went, the held row closes; kGeReask: no LAND could go - the box is
   re-asked (the writer's copy replaces this one; no ground item anywhere) */
const int kGeNone = 0, kGeLanded = 1, kGeReask = 2;
inline int GroundReleaseAfter(int skipped, unsigned int landId)
{
    if (skipped == 0) return kGeNone;
    return (landId != 0u) ? kGeLanded : kGeReask;
}
/* F2629 review fold 1: a held box item's drop on the ground AT ITS BOX (the ground LAND, the end order's ground step). kGbSpill = the
   building's own spill (the plain game's point: the building's drop point, the ground's height) - the box loaded here and the spill hook
   installed; kGbAtBox = the drop at the box's own position (ItBoxBackDrop), also when the spill did not place it */
const int kGbSpill = 0, kGbAtBox = 1;
inline int GroundAtBoxRoad(int bldLoaded, int spillReady) { return (bldLoaded != 0 && spillReady != 0) ? kGbSpill : kGbAtBox; }
/* F2629 review fold 2: the let-go over open ground of an item NO hold names (not nameable, in a pack, no 'another game holds it' answer
   at the pick, the pickup and the let-go in one drain). named: a hold names it; isBox: its source window is a box's; heldByOther: that
   box's live verdict is 'another game writes it'; flag9: the window record's +9 flag (> 0 the engine drops it through the window's
   inventory; 0 the engine puts it back itself; -1 unread). 1 = put it back into its window (the engine's own return) - no ground item */
inline int NoHoldGroundReturn(int named, int isBox, int heldByOther, int flag9)
{
    return (named == 0 && isBox != 0 && heldByOther != 0 && flag9 > 0) ? 1 : 0;
}
/* re-check fold (d): room = a free square in the section the item came from (the put-back drops it through the box with none, so it is
   not called); off = the cursor no longer names the item after the put-back. kNhReturned = counted returned; kNhKept = left on the cursor
   (counted kept) - the engine's release is skipped either way, so no ground item is made */
const int kNhReturned = 0, kNhKept = 1;
inline int NoHoldReturnStep(int room, int off) { return (room != 0 && off != 0) ? kNhReturned : kNhKept; }
/* F2434: A HELD DROP THE ENGINE SPLIT (placed units down, the leftover kept on the cursor). road: HeldDropRoad's; keeps: the leftover's
   units on the cursor (0 = none); restRow: a rest hold row is open for it; held: the hold's units; placed: the units put down.
     kSsCommit      the caller's TAKE commit names the hold (and the rest)
     kSsBack        the ground or a third game's container: the whole hold lands back first (the land-back never names a rest - the
                    writer's count there is the whole hold), the leftover takes its own HOLD, the box is re-asked on the land-back's answer
     kSsLand        ONE LAND of the placed units under the hold, no rest on the cursor
     kSsLandRest    ONE LAND of the placed units under the hold, naming the rest's new hold and units (the writer keeps the rest held)
     kSsLandReturn  no rest row, or the counts do not add up to the hold: the leftover goes back here by the engine's own return
                    (nothing published), ONE LAND of the placed units, the boxes re-asked on its answer */
const int kSsCommit = 0, kSsBack = 1, kSsLand = 2, kSsLandRest = 3, kSsLandReturn = 4;
inline int SplitDropStep(int road, int keeps, int restRow, int held, int placed)
{
    if (road == kDrCommit) return kSsCommit;
    if (road != kDrLand && road != kDrLandOtherBox) return kSsBack;
    if (keeps <= 0) return kSsLand;
    return (restRow != 0 && placed > 0 && placed + keeps == held) ? kSsLandRest : kSsLandReturn;
}
/* the LAND re-asks its boxes on the answer when this game's copy and the writer's do not end alike by the LAND alone: the leftover
   returned here, or fewer units put down than the hold with no rest named (the writer puts its whole hold down) */
inline int SplitLandReask(int step, int held, int placed)
{
    return (step == kSsLandReturn || (step == kSsLand && placed != held)) ? 1 : 0;
}
/* the hold's units the asker's drop counts: what the writer GRANTED (its answer's count, kept on the hold row), else what was asked */
inline int HeldUnits(int asked, int granted) { return (granted > 0) ? granted : asked; }
/* After the take road ran for a commit: it sent nothing (any exit that sends no request) - the hold is ABORTED through a LAND back,
   game to game (not blocked by a world-server outage). 1 = land back. */
inline int CommitAbort(int armed, int sent) { return (armed != 0 && sent == 0) ? 1 : 0; }

/* THE WRITER'S LOOK AT A COMMIT, from live reads when it arrives. rowFound: a hold row of that asker under that id; parked: the row
   is parked (its LAND was served kept, or refused for good); inSave: the row's item is in the box for the game save just now; asked:
   the take's count; held: the units the hold lifted.
     kCsServe      the escrow is the item taken - no square read, nothing published (the removal went out at the HOLD)
     kCsServePart  fewer than held: the escrow is split, the asked units taken, the rest handed back by the end order
     kCsGone       no open row: refused "gone" (final - a parked row's item is handed back for good; the asker lands nothing)
     kCsBusy       mid-save: refused "busy" - the asker lands it back
     kCsShort      more units than the hold lifted (or none): refused "busy" - the asker lands it back */
const int kCsServe = 0, kCsServePart = 1, kCsGone = 2, kCsBusy = 3, kCsShort = 4;
inline int CommitServe(int rowFound, int parked, int inSave, int asked, int held)
{
    if (rowFound == 0 || parked != 0) return kCsGone;
    if (inSave != 0) return kCsBusy;
    if (asked <= 0 || asked > held) return kCsShort;
    return (asked < held) ? kCsServePart : kCsServe;
}
/* T-1533 re-check fold (X2, manager decision 3, 2026-12-04): A COMMIT'S ANSWER SAYS WHAT HAPPENED - never a bare "gone". The GND1
   reason of a refused commit (game protocol 255, unreleased - no new number): kReasonBusy = STILL HELD (B's row is open, it cannot
   serve now), kReasonReturned = the hold ended with the item back in its container (or kept there for room - B's end order), and
   kReasonGrounded = the hold ended with the item on the ground. A commit for a hold B has no row for is answered
   from the hold's line (CommitAnswerFromLine). 6 / 7 follow the ground reasons 1-5 (groundkey.h). */
const int kReasonReturned = 6, kReasonGrounded = 7;
/* the GND1 reason a refused commit carries. grounded: B's record says this hold's item went on the ground (read only for kCsGone) */
inline int CommitServeReason(int step, int grounded = 0)
{
    if (step == kCsGone) return (grounded != 0) ? kReasonGrounded : kReasonReturned;
    if (step == kCsBusy || step == kCsShort) return kReasonBusy;
    return 0;
}
/* B: a commit for a hold with no row here - answered from the hold's line (handrec.h HandFindHold / HandHoldOutcome, the same values:
   0 none, 1 open, 2 served, 3 returned, 4 grounded). fileRead 0 (the line file could not be read): busy - the asker keeps its copy and
   asks again. No line in a file that was read: the hold's settled line was pruned after the asker's retry window (kHoldLineKeepS) -
   the hold ended long ago with its item here: returned. Open (the line still held with no row - its settling write failed): busy.
   Served: 0 (answered served - the asker keeps its copy). Returned / grounded: that reason. */
const int kHlNone = 0, kHlOpen = 1, kHlServed = 2, kHlReturned = 3, kHlGrounded = 4;
inline int CommitAnswerFromLine(int fileRead, int outcome)
{
    if (fileRead == 0 || outcome == kHlOpen) return kReasonBusy;
    if (outcome == kHlServed) return 0;
    if (outcome == kHlGrounded) return kReasonGrounded;
    return kReasonReturned;
}
/* THE ASKER'S READ OF ITS COMMIT'S ANSWER (decision 3). Served: A keeps its copy (the only answer that does). Busy: B still holds
   the escrow - asked again within the cap (CommitBusyNext), else released. Returned / grounded: B says where the item is - A's copy is
   removed (rule 2) and no LAND goes (B has no row). Anything else (a reason-less refusal of the wire's own checks, an older reason):
   unknown - released with a LAND back (rule 2: B puts it back if it still holds it, else answers gone). */
const int kCaServed = 0, kCaBusy = 1, kCaReturned = 2, kCaGrounded = 3, kCaUnknown = 4;
inline int CommitAnswerKind(int ok, int reason)
{
    if (ok != 0) return kCaServed;
    if (reason == kReasonBusy) return kCaBusy;
    if (reason == kReasonReturned) return kCaReturned;
    if (reason == kReasonGrounded) return kCaGrounded;
    return kCaUnknown;
}
inline int CommitAnswerKeeps(int kind) { return (kind == kCaServed) ? 1 : 0; }
/* F2434: what a take commit's answer does to the rest hold it names. Served: attached (the writer keeps the rest under it). Busy: kept
   attached - every re-ask names it again (a re-ask without it would be put back while the rest is on the cursor). Any other (returned,
   grounded, unknown, and the release): ended as a refused HOLD is - the leftover back here, the box re-asked. */
const int kRaAttach = 0, kRaKeep = 1, kRaEnd = 2;
/* B AT ITS OWN EDGE (leave / exit / load / session end): a hold whose asker is in the world and still has the item on its cursor (the
   row open, not parked, no drop has named it) is put back TAGGED with the asker's slot - the other games apply it, the asker's copy
   (the item on its cursor, not in its box copy) does not; every other put-back stays untagged. 1 = tagged. */
inline int EdgePutBackTagged(int parked, int askerDropped, int askerInWorld) { return (parked == 0 && askerDropped == 0 && askerInWorld != 0) ? 1 : 0; }
/* B's FINAL refusal of a LAND or commit that names a rest hold (a split LAND gone, a parked row's LAND or commit gone, a commit refused
   after its serve): the asker settles its own copy - its leftover goes back there by the engine's return, a waiting leftover's copy is
   released - and re-asks the box, so B's put-back is TAGGED with the asker's slot while the asker is in the world: the other games
   apply it, the asker's copy does not count those units twice. 1 = tagged. */
inline int RestPutBackTagged(int restHold, int askerInWorld) { return (restHold != 0 && askerInWorld != 0) ? 1 : 0; }
inline int RestOnAnswer(int kind) { return (kind == kCaServed) ? kRaAttach : ((kind == kCaBusy) ? kRaKeep : kRaEnd); }
/* a split LAND's answer, read as a commit's (RestOnAnswer): ok - attached (the writer keeps the rest under the new hold); a refusal the
   asker sends again with the same id (AnswerAction: busy, not the writer) - kept, the re-sent LAND names the rest again; any other -
   ended (the leftover goes back here and the box is re-asked) */
inline int RestOnLand(int ok, int reason)
{
    return RestOnAnswer((ok != 0) ? kCaServed : ((reason == kReasonBusy || reason == kReasonNotWriter) ? kCaBusy : kCaUnknown));
}
/* A LAND for a rest hold whose parent (the split LAND or commit that names it) has no final answer yet: the writer has no row for the
   rest until that answer, so the LAND waits for it - not sent, no timer. restOf: the rest hold's parent (0 = answered). On the parent's
   answer (RestOnLand / RestOnAnswer): attached - sent; kept (asked again) - still waits; ended - the LAND ends unsent and its boxes are
   re-asked (the writer's truth replaces this copy). */
const int kLwSend = 0, kLwWait = 1, kLwEnd = 2;
inline int LandWaitsParent(unsigned int restOf) { return (restOf != 0u) ? 1 : 0; }
inline int WaitingLandOnParent(int ra) { return (ra == kRaAttach) ? kLwSend : ((ra == kRaKeep) ? kLwWait : kLwEnd); }
/* a rest hold's leftover dropped into this game's own container (road kDrCommit) while its parent has no final answer: its commit
   waits for that answer as the LAND does - not sent, no timer. On the answer (WaitingLandOnParent): sent; still waiting; or ended -
   this game's copy of the leftover released with nothing landed (the writer kept no rest) */
inline int CommitWaitsParent(int road, unsigned int restOf) { return (road == kDrCommit && restOf != 0u) ? 1 : 0; }

/* RULE 2 (manager decision 2): ONE RELEASE RULE FOR A, AT EVERY LAND-BACK - expiry, refusal, the busy cap, the edge, the abort. A's own
   inventory is read at that moment at the drop recorded in the hold row (the square and the item's sid; a merged drop: the stack's
   count above what it holds without the carried units). copyHere: A holds a copy there; removedOk: the engine's own removal of it
   succeeded. A copy is removed FIRST, then the LAND back; a removal that fails keeps the copy, counts it and lands nothing - A never
   lands back while it holds the item. copyHere -1: where A's copy is could not be read (its container not found, or the dropped object
   lives elsewhere) - UNKNOWN, never "no copy here": nothing is removed and nothing is landed back (KeptCopyCommits decides the rest). */
const int kRlLandBack = 0, kRlRemovedLandBack = 1, kRlKeepCounted = 2, kRlUnknown = 3;
inline int ReleaseStep(int copyHere, int removedOk)
{
    if (copyHere < 0) return kRlUnknown;
    if (copyHere == 0) return kRlLandBack;
    return (removedOk != 0) ? kRlRemovedLandBack : kRlKeepCounted;
}
/* whether a release sends the LAND (after a removal, or with no copy): not when B's answer already said where the item is */
inline int ReleaseLandsBack(int kind) { return (kind == kCaReturned || kind == kCaGrounded) ? 0 : 1; }
/* the read: a whole drop - an object of the recorded sid at the square; a merged drop (keepWithout >= 0) - that stack holding more; its count
   unread (countRead 0): -1, UNKNOWN - never "no copy here" */
inline int CopyHere(int sidMatches, int liveCount, int keepWithout, int countRead = 1)
{
    if (sidMatches == 0) return 0;
    if (keepWithout < 0) return 1;
    if (countRead == 0) return -1;
    return (liveCount > keepWithout) ? 1 : 0;
}
/* the dropped object's engine hand finds no object. An OWN commit (the item stood on A's side): -1, UNKNOWN - the object may live on
   under a new hand (moved to another container, or split), so nothing is landed back; the commit for the kept copy settles it. A ROAD
   commit: 0, gone - its lapse destroyed the copy it showed here. */
inline int StaleHandRead(int ownCommit) { return (ownCommit != 0) ? -1 : 0; }

/* DECISION 4 (X3): a "busy" answer is asked again - a NEW commit request (an ordinary take naming the hold, its own pending row) -
   while A still holds its copy or where it is is unknown (an ordinary commit's refusal road already put its shown move back: no copy,
   nothing to ask with - released, rule 2). No count or age releases it: B still holds the escrow, so a release on the count would
   leave two copies. Past kCommitBusyTries commits every next one waits the re-ask cadence (items.cpp, doubling to 30 s); only an
   answer that says where the item is releases it. kCommitBusyWindowMs stays the asker's 10 s expiry (checked in items.cpp). */
const int kCommitBusyTries = 4;
const unsigned int kCommitBusyWindowMs = 10000u;
/* how long a settled hold line is kept (handrec.h HandHoldPrune): the asker's commit retry window (kCommitBusyWindowMs - its expiry,
   after which it asks again) times kHoldLineKeepWindows - room for the re-ask cadence past the count (up to 30 s apart) and a restart */
const unsigned int kHoldLineKeepWindows = 30u;
const long long kHoldLineKeepS = (long long)(kCommitBusyWindowMs / 1000u) * (long long)kHoldLineKeepWindows;
const int kCbReask = 0, kCbRelease = 1;
inline int CommitBusyNext(int copyHere, int sent, unsigned int sinceFirstMs)
{
    (void)sent; (void)sinceFirstMs;
    return (copyHere == 0) ? kCbRelease : kCbReask;
}

/* DECISION 6: THE EDGE. A releases (rule 2) every open committed row - its commit's pending row is lapsed first (its own road puts
   back what showed, and a late "served" then takes the late-take road, decision 5). B puts back an open hold row; a take row born of
   a served commit always has B's `held` line (CommitNeedsLine), so the edge leaves it to that line's QUERY like every lined row. */

/* MANAGER DECISION Q1 (2026-12-04), review fold D4, fold 14: the writer's "no longer the writer" ground drop of a box's held item
   (rule 1964 (2)) WAITS while ALL hold, with no time limit: the asker's slot is known (slot < 0 never waits), the asker is in the world,
   the hold row is open (not parked), and the asker's last-known state here says the item is still on its cursor (no LAND and no commit
   from it has named this hold since - askerDropped 0). The wait ends on an event, never on a timer: the asker's drop names the hold (a
   commit, a keep LAND or a LAND back - askerDropped 1, or the row parked / settled by it), the asker leaves the world (the hold tick's
   put-back, checked first), or the link edge closes the row (decision 6). So the item is never both on the asker's side and on the
   ground at the box (the gap 1 double). A character's item keeps its put-back. 1 = wait. */
inline int NotWriterGroundWait(int isBox, int parked, int slot, int askerInWorld, int askerDropped)
{
    if (isBox == 0 || parked != 0 || slot < 0 || askerInWorld == 0 || askerDropped != 0) return 0;
    return 1;
}

/* T-1533 fold 13 / fold 14 (design 15.4, T3288 leg 4): DOES A ZONE WRITE END THIS HOLD. A saveLevelData outside a game save writes ONE
   zone (zx, zy); only the holds whose item belongs in that zone's file are put back for it. zoneRead 0: the written zone was not read -
   every hold ends (the fallback). holdZoneRead 0: the hold's own zone was not read (a box key that does not parse, a character not found
   or its position not read) - it ends. A hold in another zone is spared: that zone's file is not being written. A box hold in the written
   zone is LEFT to the hold tick's not-the-writer road (which waits while the asker still holds the item) only when ANOTHER game is known
   to write the box (boxVerdict == kZwOtherWrites, items.cpp kBoxHeld); this game writing it, or a writer not known (no answer, no area
   map, the box not found here, any other verdict) ENDS it - the item goes into the box before the zone's file is written, so it is never
   only in a held copy that the unloaded zone's tick no longer reaches (kZwEndUnknownWriter, counted apart). A character hold in the
   written zone ends (boxVerdict unread). */
const int kZwEnd = 0, kZwSpared = 1, kZwLeftNotWriter = 2, kZwEndUnknownWriter = 3;
const int kZwOtherWrites = 2, kZwMine = 1;   /* the box verdicts this reads (items.cpp kBoxHeld / kBoxMine, checked there) */
inline int ZoneWriteEndsHold(int zoneRead, int zx, int zy, int isBox, int holdZoneRead, int hx, int hy, int boxVerdict)
{
    if (zoneRead == 0 || holdZoneRead == 0) return kZwEnd;
    if (hx != zx || hy != zy) return kZwSpared;
    if (isBox == 0 || boxVerdict == kZwMine) return kZwEnd;
    if (boxVerdict == kZwOtherWrites) return kZwLeftNotWriter;
    return kZwEndUnknownWriter;
}

/* ============================================================================================================================== */
/* T-1533 design B step 1 - REVIEW FOLD (2026-12-04; A = the asker, B = the game that answered the HOLD, C = the box's writer now). */

/* D1: THE WRITER'S FIRST STEP ON A REQUEST. A commit (a take naming a hold) is decided by its hold row BEFORE the "is this box /
   character mine" and the access checks - B may have stopped writing the box since the HOLD, yet it holds the escrow; a refusal from
   those checks carried no reason, so A landed the item back to C while B kept the escrow. ownerMine / accessOk: those checks' results
   (read only for an ordinary request). */
const int kRfOrdinary = 0, kRfCommit = 1, kRfNotMine = 2, kRfPolicy = 3;
inline int ReqFirstStep(unsigned int holdId, int dir, int ownerMine, int accessOk)
{
    if (holdId != 0u && dir == 0) return kRfCommit;
    if (ownerMine == 0) return kRfNotMine;
    if (accessOk == 0) return kRfPolicy;
    return kRfOrdinary;
}
/* D1: a refused commit always carries a reason - one the serve did not name (a full owner table, a give naming a hold) is "busy"
   (the asker lands it back) */
inline int CommitRefusalReason(int reason) { return (reason != 0) ? reason : kReasonBusy; }

/* D2: WHERE A REQUEST UNDER A HOLD GOES. A LAND (the keep LAND and every land-back) and a commit go to B - the game that answered the
   HOLD and holds the escrow - while B is in the world, over the session or the relay alike; only a HOLD itself goes to the writer of
   its key. 1 = to the hold's answerer. */
inline int HoldAnswererRoutes(int dir, unsigned int holdId)
{
    if (holdId == 0u || dir == kDirHold) return 0;
    return 1;
}
/* D2: B SERVES A KEEP LAND only after reading from its own state that it no longer writes the hold's container (stillWriter 0): the
   escrow is destroyed only then. Still the writer: refused (busy) and the row stays open - A lands the item back (or commits it). */
const int kKsServe = 0, kKsRefuse = 1;
inline int KeepServe(int stillWriter) { return (stillWriter != 0) ? kKsRefuse : kKsServe; }
/* D2: A's answer to its keep LAND. Served, or refused "gone" (B has no row): nothing more. Any other refusal: B still writes the hold's
   container - the item was dropped into this game's own container meanwhile, so: dropped back INTO the hold's own container (A's copy
   of B's box - re-read from B) a LAND back; dropped into another container of this game (the item is on this game's side) a COMMIT
   naming the hold, so B hands its escrow over instead of putting it back (one place either way). */
const int kKrNone = 0, kKrLandBack = 1, kKrCommit = 2;
inline int KeepRefusedStep(int ok, int reason, int dropInHoldContainer)
{
    if (ok != 0 || reason == kReasonGone) return kKrNone;
    return (dropInHoldContainer != 0) ? kKrLandBack : kKrCommit;
}

/* D3: A's PENDING COMMIT EXPIRED (no answer in the asker-side 10 s): its own road puts back what showed here (the move is undone on
   this copy), and the item is LANDED BACK to B. 1 = land back (the hold row is open here and that commit is the one it waits for). */
inline int CommitLapseLandBack(unsigned int hdHold, int rowOpen, int commitMatches)
{
    return (hdHold != 0u && rowOpen != 0 && commitMatches != 0) ? 1 : 0;
}

/* ============================================================================================================================== */
/* THE OWN COMMIT ON THE HAND-OVER LINE (T-889): A = the asker (the item is on its side), B = the hold's game (it keeps the escrow).
   One owner at every moment: A records its `in` line before the commit goes out, the commit is repeated under the same id until it
   is answered, B answers a repeat from its record, and a timer only asks again - only a received answer moves the item. */

/* A writes its `in` line for the commit (keyed by the commit's request id, marked placed - the item already stands on A) BEFORE the
   commit goes out, so B's line QUERY is answered "holds" from A's disk whatever answer, PLACED or process is lost. inWrite: 2 written,
   1 no line kept here (A's records writer is off: this process's memory answers), 0 could not be written - the commit does not go,
   the release undoes the drop. */
const int kCiSend = 0, kCiRelease = 1;
inline int CommitInStep(int inWrite) { return (inWrite == 0) ? kCiRelease : kCiSend; }
/* A's commit LAPSED (no answer in the asker's 10 s). An own commit (nothing showed - the item stands on A): the SAME request id goes
   again, nothing is released (only a received refusal releases). A road commit (its own lapse undid the shown move): released with
   the LAND back, as D3 - B's `held` line, if B served it, is settled by A's verdict (no `in` line: not placed - B puts it back). */
const int kClNone = 0, kClResend = 1, kClRelease = 2;
inline int CommitLapseStep(unsigned int hdHold, int rowOpen, int commitMatches, int ownCommit)
{
    if (CommitLapseLandBack(hdHold, rowOpen, commitMatches) == 0) return kClNone;
    return (ownCommit != 0) ? kClResend : kClRelease;
}
/* B: a commit whose request id arrives again. ringHit: its answer is in B's answer record (ringServed: that answer is served);
   lineFound: B's line for that request id (the serve wrote it before its ok); lineReturned: that line ended returned. A served record
   whose line ended returned is answered returned: the ok confirm never went out and the take row's 10 s rollback put the item back
   into its container (a rollback turns the record returned at once - CommitAnsRolledBack - so this catches what the record missed).
   Otherwise answered from the record, else the line - never a second serve, and never "returned" for an item B
   handed over. kCrNew: no record and no line (HdCommitTake decides: its hold row, else CommitAnswerFromLine). */
const int kCrNew = 0, kCrRecord = 1, kCrServed = 2, kCrReturned = 3;
inline int CommitRepeatStep(int ringHit, int lineFound, int lineReturned, int ringServed = 0)
{
    if (ringHit != 0 && ringServed != 0 && lineFound != 0 && lineReturned != 0) return kCrReturned;
    if (ringHit != 0) return kCrRecord;
    if (lineFound != 0) return (lineReturned != 0) ? kCrReturned : kCrServed;
    return kCrNew;
}
/* A: a release that kept A's copy (its removal failed, or where it is could not be read). While B may still hold the escrow (the
   release lands back - no answer said where the item is): a COMMIT for the kept copy goes, so B gives its escrow up instead of keeping
   a second copy - with no cap on the count (past kCommitBusyTries each waits the re-ask cadence). Otherwise the copy is kept and
   counted. 1 = commit. */
inline int KeptCopyCommits(int landBack, int commitsSent) { (void)commitsSent; return (landBack != 0) ? 1 : 0; }
/* F2434 (game protocol 256): A TAKE COMMIT SAYS WHAT HAPPENS TO THE REST - the units of the hold the writer does not take (the
   asker's engine placed part of a held stack and kept the rest on its cursor). how kHowRestKeep on the commit's 'HLD1' = keep the rest
   held for the asker under ITS NEW HOLD, named with the rest's units in the 'RST1' block written just before 'HLD1'
   {u32 tag, u32 rest hold id, u32 rest units}: the writer serves the part and, in the same step, re-keys the rest in its escrow to that
   hold (its hold line written before the answer goes out, the old hold's line settled closed) - nothing is put back or published, so
   neither game's copy of the box changes, and the asker's ok answer means both. how 0 = put the rest back, published untagged so every
   copy applies it once: the asker sends it only when its cursor holds none of the rest (keep whenever it does). A rest the writer does
   not have (another count, or none) refuses the commit busy (PartServeRest). An older game refuses how 5 as out of range. */
const int kHowRestKeep = 5;
const unsigned int kTagRest = 0x31545352u;   /* "RST1" */
const size_t kRestTailLen = 12;
const unsigned int kGameProtocolRest = 256u;
/* a how byte the reader takes for this direction: a LAND's 0-4 (a HOLD's 0 / 1), and 5 only on a take commit (dir 0) */
/* A SPLIT LAND carries the same 'RST1' block (game protocol 256, unreleased - no build with 256 has shipped): its how byte keeps the
   placement how (0-4) with kLandRestBit set. The reader strips the bit (HowBase); the writer keeps the rest under the asker's new hold. */
const int kLandRestBit = 0x08;
/* a how byte the reader takes for this direction: a LAND's 0-4 (with kLandRestBit when it names a rest), a HOLD's 0 / 1, 5 only on a take commit */
inline int HowOk(int dir, int how)
{
    if (how == kHowRestKeep) return (dir == 0) ? 1 : 0;
    if (how == kHowGround) return (dir == kDirLand) ? 1 : 0;   /* F2629: a ground LAND only */
    if ((how & kLandRestBit) != 0) return (dir == kDirLand && (how & ~kLandRestBit) >= 0 && (how & ~kLandRestBit) < kHowCount) ? 1 : 0;
    return (how >= 0 && how < kHowCount) ? 1 : 0;
}
/* the writer of a request: 1 = an 'RST1' block goes before 'HLD1' (a take commit with how 5, a LAND naming a rest) */
inline int RestTailWritten(int dir, int how, unsigned int restHold) { return ((dir == 0 && how == kHowRestKeep) || (dir == kDirLand && restHold != 0u)) ? 1 : 0; }
inline int HowByteOf(int dir, int how, unsigned int restHold) { return (dir == kDirLand && restHold != 0u) ? (how | kLandRestBit) : how; }
/* the reader: 1 = an 'RST1' block sits before 'HLD1'; HowBase the how the body is served with */
inline int HowRestRead(int dir, int how) { return ((dir == 0 && how == kHowRestKeep) || (dir == kDirLand && (how & kLandRestBit) != 0)) ? 1 : 0; }
inline int HowBase(int dir, int how) { return (dir == kDirLand) ? (how & ~kLandRestBit) : how; }
inline void PutRestTail(std::vector<char>* b, unsigned int restHold, int restUnits)
{
    PutU32Le(b, kTagRest); PutU32Le(b, restHold); PutU32Le(b, (unsigned int)restUnits);
}
/* The last kRestTailLen bytes of n. 1 = read; 0 = too short, another tag, no hold or no units. */
inline int TakeRestTail(const char* p, size_t n, unsigned int* restHold, int* restUnits)
{
    if (p == 0 || n < kRestTailLen) return 0;
    const char* q = p + (n - kRestTailLen);
    if (GetU32Le(q) != kTagRest) return 0;
    const unsigned int h = GetU32Le(q + 4), u = GetU32Le(q + 8);
    if (h == 0u || u == 0u || u > 0x7FFFFFFFu) return 0;
    *restHold = h; *restUnits = (int)u;
    return 1;
}
/* the writer at a take commit that names a rest: asked 0 = none named; kept when the rest it would leave is exactly the asker's */
const int kPrNone = 0, kPrKeep = 1, kPrMismatch = 2;
inline int PartServeRest(int asked, int restUnits, int restLeft)
{
    if (asked == 0) return kPrNone;
    return (restUnits > 0 && restUnits == restLeft) ? kPrKeep : kPrMismatch;
}
/* THE WRITER AT A SPLIT LAND (a LAND naming a rest). held: the hold's units; asked: the LAND's units; restUnits: the rest it names;
   rowFree: a free hold row and none under the rest's id yet; lineOk: the rest's hold line written; splitOk: the escrow split in two.
   kSlKeep: `*down` units go down under this hold, `*restKept` stay in escrow under the rest's hold - nothing of the rest put back or
   published. kSlMismatch (the counts are not this hold's - no re-send can change them): refused for good, nothing split. Any other:
   refused busy, nothing moved. A refusal leaves *down = *restKept = 0. */
const int kSlKeep = 0, kSlMismatch = 1, kSlBusyNoRow = 2, kSlBusyNoLine = 3, kSlBusyNoSplit = 4;
inline int SplitLandServe(int held, int asked, int restUnits, int rowFree, int lineOk, int splitOk, int* down, int* restKept)
{
    *down = 0; *restKept = 0;
    if (asked <= 0 || PartServeRest(1, restUnits, held - asked) != kPrKeep) return kSlMismatch;
    if (rowFree == 0) return kSlBusyNoRow;
    if (lineOk == 0) return kSlBusyNoLine;
    if (splitOk == 0) return kSlBusyNoSplit;
    *down = asked; *restKept = restUnits;
    return kSlKeep;
}
/* a refusal after the rest's line was written takes that line back */
inline int SplitLandDropsLine(int step) { return (step == kSlBusyNoSplit) ? 1 : 0; }
/* the reason a refused split LAND carries: a mismatch "gone" - final (AnswerFinal: remembered, never asked again; the asker's rest
   hold ends - RestOnLand - its leftover goes back there once and the boxes are re-asked; the writer hands the hold's escrow back
   whole); every other refusal "busy" - asked again with the rest named */
inline int SplitLandReason(int step) { return (step == kSlMismatch) ? kReasonGone : kReasonBusy; }
inline const char* SplitLandWhy(int step)
{
    if (step == kSlMismatch) return "the rest the asker keeps is not this hold's rest";
    if (step == kSlBusyNoRow) return "no row for the rest";
    if (step == kSlBusyNoLine) return "the rest's new hold line could not be written";
    if (step == kSlBusyNoSplit) return "the escrow could not be split";
    return "kept";
}
/* a HOLD's lift: a whole item (how 1) takes what the writer's square holds but never more than the asker saw there - the rest stays in
   the box, published untagged (an absolute count every copy applies; the asker's lifted whole item left its square empty) */
inline int HoldLiftCount(int how, int q, int asked) { return (how == 1 && q > 0) ? ((q < asked) ? q : asked) : asked; }
inline int HoldLiftTagged(int how, int q, int want) { return (how == 1 && q > want) ? 0 : 1; }
/* A: a late ok to a take (coopesc::LateTakeAction's place) is placed only while no CLOSED 2 (returned) for that request reached this
   game first - the holder sent it when its row rolled the item back, before the ok went out (the link is ordered) */
inline int LateOkPlaces(int placeAction, int returnedSeen) { return (placeAction != 0 && returnedSeen == 0) ? 1 : 0; }
/* B: a HOLD is granted only with its hold line on disk (handrec.h HandHoldLine, written before the lift and the grant): the records
   writer off, or a line that could not be written (lineOk 0), refuses it as the access policy - the asker's drag springs back. */
inline int HoldServeWithLine(int step, int writerOn, int lineOk = 1) { return (step == kHsTake && (writerOn == 0 || lineOk == 0)) ? kReasonPolicy : step; }
/* B: a commit served with no `held` line written (B's records writer went off since the HOLD) is refused: its take row is rolled back
   (the item into its container) and the answer says returned. 1 = refuse. */
inline int CommitNeedsLine(unsigned int holdId, int dir, int lineWritten) { return (holdId != 0u && dir == 0 && lineWritten == 0) ? 1 : 0; }
/* B: A COMMIT'S TAKE ROW ROLLED BACK (HovRollback - the row ended with its item back in its container): its stored answer turns
   "returned" in that same step, before the line's rewrite - which may fail and wait for a retry, find the line file unreadable or
   find the records writer off - so a repeat is never answered "served" from the record for an item put back (the asker removes its
   copy). A stored refusal stays as it was. */
inline void CommitAnsRolledBack(int* ok, int* reason)
{
    if (*ok == 0) return;
    *ok = 0; *reason = kReasonReturned;
}
/* D3: B's answer to that land-back. Its row open (the commit never arrived, or was refused busy): put back onto the square. No row
   (B served the commit, or ended the hold itself): refused "gone" - a LAND's answer, which changes nothing on A (A's copy was handled
   by rule 2 before the LAND went). DECISION 5 (X4) - THE LATE "SERVED": A's commit lapsed after B served it; the late ok finds A's
   lapsed note and takes the late-take road (coopesc::LateTakeAction kLtPlace, items.cpp ItLateTakePlace): the item is PLACED on A and
   A answers PLACED ok, so B's take row ENDS AS SERVED (its escrow destroyed). A late ok A cannot place is answered PLACED no - B's
   take row puts the item back. One place either way. */
const int kLbPutBack = 0, kLbGone = 1;
inline int LandBackServe(int rowOpen) { return (rowOpen != 0) ? kLbPutBack : kLbGone; }

/* R1: AFTER THE TAKE ROAD RAN FOR A COMMIT. Sent: nothing more. Sent nothing, and the game's own inventory read at that moment shows
   the item STAYED on this game's side (the undo failed - "NOT undone" - or the merged drag left the carried units on our stack): a
   COMMIT naming the hold goes on its own (B hands the escrow over; never a land-back - that would double it). Sent nothing and the item
   is not on our side (undone, or filed back into their container): the abort - a LAND back (rule 2). Re-check fold (decision 1): that
   commit is an ORDINARY take request naming the hold, with its own pending row (expiry, late answers and the edge on that one road) -
   no stand-alone row. */
const int kCeNone = 0, kCeLandBack = 1, kCeCommit = 2;
inline int CommitStopStep(int armed, int sent, int stayedOurSide)
{
    if (armed == 0 || sent != 0) return kCeNone;
    return (stayedOurSide != 0) ? kCeCommit : kCeLandBack;
}
/* R1 reads: the merged drag - our stack's live count above what it keeps without the carried units; the cross transfer's failed undo -
   the drop square of our own container still holds the very object the engine put there */
inline int DragStayed(int ourNowLive, int keepWithout) { return (ourNowLive > keepWithout) ? 1 : 0; }
inline int CrossStayed(int dstSecRead, int objAtDropIsItem) { return (dstSecRead != 0 && objAtDropIsItem != 0) ? 1 : 0; }

/* R2: the asker's hold row keeps ONE row of the table for its LAND until the hold ends (done) or a LAND went (landed). A commit does
   not give it up (it is not a LAND): its refusal, its lapse or a refused keep may still need a land-back. */
inline int HoldRowReservesLand(int isHold, int done, int landed) { return (isHold != 0 && done == 0 && landed == 0) ? 1 : 0; }
/* R2: no HOLD re-ask for a row that is granted, landed or committed (its end went out) */
inline int HoldRowRestingNoReask(int granted, int landed, int committed) { return (granted != 0 || landed != 0 || committed != 0) ? 1 : 0; }

/* R3: a LAND's answer may clear this copy's character square only for an ordinary LAND - a keep LAND names the item's SOURCE square
   (the asker keeps it where it dropped it), so its answer never clears there; the square is read as it is now. 1 = may clear. */
inline int LandAnswerMayClear(int how) { return (how != kHowKeep) ? 1 : 0; }

}   /* namespace coophold */

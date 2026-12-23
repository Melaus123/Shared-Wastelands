#pragma once
/* T-1417 (F1812 / F1814 / F1815, design D1): A HELD STACK DROPPED WHERE FEWER FIT.
   The engine's drop (placeItemFromMouse, build/decomp_714990.txt:442-463) asks how many of the carried item the target square holds;
   when that is fewer than the stack it splits the excess off into a NEW item (takeCertainAmountFrom, the fifth hook's clamp exit) and
   puts that new item on the cursor (:631-634). The mod used to send the pick's count (put back x4, take x4) while the engine had placed
   only part of it - the joiner got x4 from the host's answer PLUS the excess the engine kept on the cursor.
   The rule here: the placed count is the engine's own numbers (the carried count before the split minus the units it split off, read
   back off the carried object), never a prediction; the leftover is the units split off. Pure - shared with the offline suite. */
namespace splitdrop
{
enum { kOk = 0, kNoClamp = 1, kBadNumbers = 2, kNotDone = 3, kHandedAway = 4, kBackToSource = 5, kGiveRestAway = 6 };

/* q0: the carried object's count before the engine's split (the fifth hook's read); excess: the units the engine split off (its
   howmany); q1: the carried object's count read back after the split. kOk fills *placed (q0 - excess) and *leftover (excess). */
inline int Decide(int q0, int excess, int q1, int* placed, int* leftover)
{
    *placed = 0; *leftover = 0;
    if (excess <= 0) return kNoClamp;
    if (q0 <= 0 || excess >= q0) return kBadNumbers;
    if (q1 != q0 - excess) return kNotDone;
    *placed = q0 - excess; *leftover = excess;
    return kOk;
}
/* A CLAMP-AND-SWAP DROP (decomp_714990 :602-608): the engine put the displaced item on the cursor and handed the leftover back into the
   cursor's source window (:607, :619 - decomp_70cc90 :21-48 puts it on its old square when it fits there, else adds it to that
   container). handedAway: the leftover is not on the cursor; stands: it was found by its pointer in the source's own section at the drop
   and still stands there, counted backUnits, at the road that takes the drop (BackRoad: a take into this game's own container, or a give
   of this game's own item). kBackToSource fills *placed (q0 - excess, the units the engine kept where it was dropped) and *leftover
   (excess, the units back in the source); a leftover not found there, or counted otherwise, is kHandedAway (today's road: the carried
   count is sent); a leftover on the cursor is Decide's. */
inline int DropDecide(int handedAway, int stands, int backUnits, int q0, int excess, int q1, int* placed, int* leftover)
{
    if (handedAway == 0) return Decide(q0, excess, q1, placed, leftover);
    *placed = 0; *leftover = 0;
    if (stands == 0) return kHandedAway;
    const int d = Decide(q0, excess, q1, placed, leftover);
    if (d != kOk) return d;
    if (backUnits != *leftover) { *placed = 0; *leftover = 0; return kHandedAway; }
    return kBackToSource;
}
/* A GIVE's drop (BackRoad's kBackRoadGive): the rest never belongs to the give - the engine hands a split rest back toward the cursor's
   own source (decomp_70cc90 :21-48), never into the give's destination, wherever it lands there (its old square, another square or
   section, merged onto a matching stack). So when the rest is not on the cursor and the drop's numbers check out (Decide's kOk), the give
   is the placed units wherever the rest went: a rest standing where it was found is kBackToSource (DropDecide's answer), any other is
   kGiveRestAway, both with *placed q0 - excess (the units the placed object holds, read back as q1) and *leftover excess. A rest on the
   cursor, a drop that fits and numbers that do not describe a split answer as DropDecide does (the last two send the carried count). */
inline int GiveDropDecide(int handedAway, int stands, int backUnits, int q0, int excess, int q1, int* placed, int* leftover)
{
    const int d = DropDecide(handedAway, stands, backUnits, q0, excess, q1, placed, leftover);
    if (handedAway == 0 || d != kHandedAway) return d;
    const int g = Decide(q0, excess, q1, placed, leftover);
    return (g == kOk) ? kGiveRestAway : g;
}
/* Which drop road takes a clamp-and-swap's rest the engine handed back into its source (ItClampFor's backSrc), from the source's area
   re-read at the drop (srcMine), the drop's side (dstMine), the pick's hold (hdHold, 0 = none) and whether that hold row is still open:
     kBackRoadTake  a take into this game's own container, with no hold or its hold row open (the writer's copy keeps or puts back the rest)
     kBackRoadGive  a give of this game's own item, with no hold, into a container another game writes: the rest stays this game's own where
                the engine put it, and the give sends, puts back and escrows only the placed units
     kBackRoadNone  any other drop: the rest is not taken (today's road)
   The drain's early pass (which consumes a take's handed-back ADD) and the drop's road ask this same question. */
enum { kBackRoadNone = 0, kBackRoadTake = 1, kBackRoadGive = 2 };
inline int BackRoad(int srcMine, int dstMine, unsigned int hdHold, int holdOpen)
{
    if (srcMine == 0 && dstMine != 0 && (hdHold == 0u || holdOpen != 0)) return kBackRoadTake;
    if (srcMine != 0 && dstMine == 0 && hdHold == 0u) return kBackRoadGive;
    return kBackRoadNone;
}
/* the rest must stand on the pick's own square only for a take with no hold (its put-back merges the placed units onto it) */
inline int BackSameSquare(int road, unsigned int hdHold) { return (road == kBackRoadTake && hdHold == 0u) ? 1 : 0; }
/* The count a TAKE (or a put-down) of the drop sends: the placed count when a split ran, else the carried count as before. */
inline int SendCount(int clampRan, int placed, int carried) { return (clampRan != 0 && placed > 0) ? placed : carried; }
/* The leftover's hold: units off the source stack (never the whole item at that square - after the put-back and the placed units'
   move the source square holds exactly the leftover's units on the writer, but a whole-item hold would lift whatever stands there). */
inline int LeftoverHoldWhole() { return 0; }
/* T-1417 fold 1: the leftover's held row keeps the pick's shape - units off a stack another game writes (the source half op 3) stay a
   split row off the original stack (that stack is still there); a whole item (op 1), or any leftover of this game's own stack (a give
   road: it stays ours), is a row of its own object. */
enum { kShapeWhole = 1, kShapeSplit = 3 };
inline int LeftoverShape(int mine, int srcOp) { return (mine == 0 && srcOp == 3) ? (int)kShapeSplit : (int)kShapeWhole; }
/* Totals check (the offline suite's): the writer's source after put-back whole, then the placed units moved, then the leftover held. */
inline int WriterSourceAfter(int sourceBefore, int carried, int placed, int leftover) { return sourceBefore + carried - placed - leftover; }
inline const char* ReasonName(int r)
{
    switch (r)
    {
    case kOk: return "ok";
    case kNoClamp: return "no split";
    case kBadNumbers: return "the engine's numbers do not describe a split (excess outside 0 < e < carried)";
    case kNotDone: return "the carried object's count read back is not carried minus excess";
    case kHandedAway: return "the engine handed the leftover away (a swap, decomp 607 / 619) - not on the cursor";
    case kBackToSource: return "the engine handed the leftover back into its source (a swap, decomp 607) - the placed units go, the rest stays there";
    case kGiveRestAway: return "a give: the engine handed the leftover back into this game's own side, not where it was found (a swap, decomp 607 / 619) - the placed units go, the rest stays ours";
    default: return "?";
    }
}
const long long kSayCap = 40;   /* one line per clamped drop, the first 40 */
inline int SayNth(long long n) { return (n >= 1 && n <= kSayCap) ? 1 : 0; }
}

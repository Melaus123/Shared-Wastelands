/* hbmath.h - E47-S2 (P8f re-prepared). THE HEARTBEAT'S ARITHMETIC, AS PURE FUNCTIONS.
 *
 * HEADER-ONLY (inline), so the plugin and the offline suite (src/coop-test/test_main.cpp, build.bat step 0 - a gate)
 * compile the same text with no build.bat change. No clock, no global, no engine memory, no OS header. C++03.
 */
#ifndef COOP_HBMATH_H
#define COOP_HBMATH_H

#include "savefault.h"   /* T-1573 in the write queue (t1575b): the fault retry's pick rule (coopsf::FaultPickDue) and its once-per-fault line */

namespace coophb {

const unsigned int kPeriodMs          = 30000;   /* 30 s per owned awake world group */
const unsigned int kDirtyGapMs        = 2000;    /* a group publishes at most once every 2 s */
const unsigned int kBudgetBytesPerSec = 65536;   /* 64 KB/s: THE byte budget - the write queue's bucket refills at this rate (BucketRefill) */
const unsigned int kGiantBytes        = 262144;  /* 256 KB serialised = a giant record */
const unsigned int kGiantMultiplier   = 5;       /* a giant heartbeats at 5x the period (an item event still uses the gap; a wake alone does not) */
const unsigned int kBigRecordBytes    = 2097152; /* 2 MB: a record over this size is named once in the log */
const unsigned int kWakeLoadedSkipMs  = 10000;   /* a wake's publish is skipped only when visited this soon after the wake applied the record */

/* MAY THIS GROUP PUBLISH NOW? `sinceLastMs` = now - its last visit.
 * THE CURSOR'S CYCLE IS THE PERIOD (F724): a turn publishes once past the 2 s floor. A per-group `>= 30000` test on top
 * of a ring whose own cycle is already <= 30 s delivers a 50 s heartbeat at fifty groups, silently. The one exception is
 * the giant rule: a record at or above giantBytes publishes on the FLOOR only every periodMs * giantMul. A dirty group
 * (an event fired) uses the gap whatever its size - the giant rule slows the floor, and an event is not the floor. The caller
 * passes dirty = false for a group marked only by a wake: waking is not a change to its record, so a giant waits as on the floor. */
inline bool DueOnTurn(bool dirty, unsigned int sinceLastMs, unsigned int lastBytes,
                      unsigned int periodMs, unsigned int minGapMs, unsigned int giantBytes, unsigned int giantMul)
{
    if (!dirty && giantBytes != 0 && lastBytes >= giantBytes && giantMul > 1)
    {
        const unsigned long long w = (unsigned long long)periodMs * (unsigned long long)giantMul;
        const unsigned int want = (w > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (unsigned int)w;
        return sinceLastMs >= want;
    }
    return sinceLastMs >= minGapMs;
}

/* T-1552 (after T3238): WHICH COUNTER A RECORD PUT ON THE WIRE PAYS. The heartbeat's byte budget and its peak-second count are the
 * squad records' (the heartbeat's own sends and the other squad roads); an area record (one save can be about 1 MB) is counted
 * on its own counter, so one area save neither reads as the heartbeat's peak nor holds the heartbeat's sends after it.
 * Returns 1 = the heartbeat budget, 0 = the area counter. What is sent is unchanged. */
inline int RecordPaysHeartbeatBudget(int isAreaRecord) { return isAreaRecord != 0 ? 0 : 1; }

/* What a window has spent after `bytes` more went out, saturating instead of wrapping (a 4 GB spend cannot read as small). */
inline unsigned int BudgetSpend(unsigned int spentInWindow, unsigned int bytes)
{
    const unsigned long long v = (unsigned long long)spentInWindow + (unsigned long long)bytes;
    return (v > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (unsigned int)v;
}

/* T-1552 (F2400, T3253 peak 164394): THE RE-CHECK ON THE RECORD'S REAL SIZE. The queue judges a squad by its LAST known size, and a
 * squad never sent counts as 0 - so a squad's first record, or a known squad's record that has GROWN since its last send, would go
 * whatever its size. Once the record is built its real size is known, and it is judged again by the same bucket test (BucketAllows:
 * a record over the bucket's size goes once the bucket is full). `before` is what the squad's marks were before the visit stamped
 * them. A refusal is a deferral, and it spends nothing - no bytes, and no place, since the queue has no count of places: */
struct VisitMarks
{
    unsigned int lastVisitMs, dirtyAt, owedAt, loadedMs, lastBytes;
    int dirty, dirtyItem, dirtyWriter, owed;
    long long loadedAt;
    int dirtyTrade;   /* T-1552 review fold F2: the mark includes an item move or money (a keeper's sale, its stock): TradeAhead */
};
/* ...the marks the visit cleared come back as they were (its change marks and its last-visit time, so its floor turn is not reset), it
 * is OWED (the time of its first deferral is kept; its deadline is unchanged, so it keeps its place in the queue), and its last known size is
 * the real one - so the queue's own test (QueueDecide) stops at it without another serialise until the bucket can take that size. */
inline VisitMarks DeferOnRealSize(const VisitMarks& before, unsigned int realBytes, unsigned int nowMs)
{
    VisitMarks m = before;
    m.lastBytes = realBytes;
    if (m.owed == 0) m.owedAt = nowMs;
    m.owed = 1;
    return m;
}

/* THE WAKE THAT APPLIED THE WORLD'S RECORD: is its publish skipped at this visit? Only when the group was marked by the wake
 * alone (no item move), the wake applied a record (`loadedAt` its writtenAt, 0 = none), that record is still both the world's
 * newest here (`recordWrittenAt`) and the one this copy last wrote or loaded (`localWrittenAt`; 0 = none known), and the visit
 * comes within `windowMs` of the wake. A later visit - a giant's long wait, a long budget deferral - publishes: by then the
 * squad has moved and changed since the load, and skipping would hold those changes back for another whole wait. */
inline bool WakeLoadedSkip(bool wakeOnly, long long loadedAt, long long recordWrittenAt, long long localWrittenAt,
                           unsigned int sinceLoadMs, unsigned int windowMs)
{
    if (!wakeOnly || loadedAt == 0) return false;
    if (recordWrittenAt != loadedAt || localWrittenAt != loadedAt) return false;
    return sinceLoadMs <= windowMs;
}

/* Bytes per second over a window, rounded; 0 for a zero-length window. */
inline unsigned int BytesPerSec(unsigned int bytesInWindow, unsigned int windowMs)
{
    if (windowMs == 0) return 0;
    const unsigned long long v = ((unsigned long long)bytesInWindow * 1000ULL + (unsigned long long)windowMs / 2ULL)
                                 / (unsigned long long)windowMs;
    return (v > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (unsigned int)v;
}

/* A visit that takes the 'another game writes this group' mark off (this game now runs most of its people, or holds its area and runs
 * some of them): the group is marked changed, so it is written within the dirty gap instead of at its next floor turn (up to a full
 * period), and the bytes this game last sent are forgotten, since another game's record has stood on the world server since. 1 = mark;
 * a group that stays this game's, stays another game's, or becomes another game's is not marked. */
inline int WriterLiftMarks(int wasForeign, int nowForeign)
{
    return (wasForeign != 0 && nowForeign == 0) ? 1 : 0;
}

/* ==== T-1552 (F2419 / F2420 design C step 2): THE WRITE QUEUE AND ITS CLOCK ===========================================================
 * THE PROMISE: a change to a squad this game writes is written within kDirtyGapMs (2 s) of its FIRST mark, and every squad at least once
 * per its floor period (30 s; a giant's or a slow squad's 5x) - 2 s while the changes fit the byte budget, oldest deadline first beyond
 * it, the delay counted (LateNote, Overloaded). Before (F2419): a frame-count step (~2 s), at most 3 records a step, a changed squad and
 * an owed one taking turns, and a 64 KB window that rolled only inside the step - so the promise could not be met by construction.
 *
 * ONE WAITING ENTRY PER SQUAD (the heartbeat's own map entry): its deadline is its first mark + kDirtyGapMs when it carries a change,
 * else its last write + its floor period. The send step runs by the WALL CLOCK (every kQueueStepMs, from every frame), sends the waiting
 * entries in deadline order while the BUCKET allows, and stops after kQueueTickLimitUs of main-thread time (the first serialise of a step
 * always runs, so a slow serialise cannot stall the queue). No protocol change: what is sent, and how, is unchanged. */
const unsigned int kBucketBytes       = kBudgetBytesPerSec;   /* the bucket holds one second of the budget; it refills at kBudgetBytesPerSec */
const unsigned int kQueueStepMs       = 100;                  /* the send step's wall-clock cadence (decided every frame) */
const unsigned int kQueueLeadMs       = kQueueStepMs;         /* an entry joins the queue this soon before it is due, so a step's cadence alone never makes it late */
const long long    kQueueTickLimitUs  = 4000;                 /* the 4 ms stop: one step's main-thread time */
const unsigned int kOverloadLineGapMs = 60000;                /* the overload line is written at most once a minute (every overloaded step is counted) */
/* T-1552 review fold F1: THE STALL IS BOUNDED, twice. Every squad road charges the bucket (HbChargeSent) and the sleep road and the others
 * are never refused, so one 2 MB record would hold every squad's write ~31 s and a 5.8 MB one ~89 s.
 * (1) THE DEBT IS CLAMPED at kDebtFloorBytes: the bucket never sits below minus one biggest record. The value is kBigRecordBytes (2 MB),
 *     the size the log already names as an exception: a record up to it is paid back in full (so every ordinary record keeps the
 *     64 KB/s rate), and 2 MB is 32 s of refill - about the 30 s bound below - so a debt kept deeper than that would only hold every
 *     squad longer than the overdue rule lets it be held anyway. What the clamp drops is counted (hbQueue debtClamped).
 * (2) AN ENTRY OVERDUE BY kDebtMaxWaitMs (30 s, the pre-queue bound) goes whatever the bucket (OverdueForced, QueueStepDecide),
 *     counted late and forced - at most one forced send every kForcedGapMs, so a lasting overload, where every entry is overdue, still
 *     sends no more than the budget plus one record a second. */
const unsigned int kDebtFloorBytes    = kBigRecordBytes;
const long long    kBucketFloor       = -(long long)kDebtFloorBytes;   /* the deepest the bucket's debt is held */
const unsigned int kDebtMaxWaitMs     = 30000;
const unsigned int kForcedGapMs       = 1000;

/* IS THE SEND STEP DUE? `sinceLastMs` = now - the last step; `never` = no step yet. */
inline bool StepDue(int never, unsigned int sinceLastMs, unsigned int stepMs)
{
    return never != 0 || sinceLastMs >= stepMs;
}

/* A MARK'S TIME: a repeat mark keeps the FIRST one (`alreadyMarked` and its time `firstAtMs`, 0 = none); a new mark takes `nowMs`
 * (never 0, since 0 means none). The deadline of a change is this time + kDirtyGapMs, so a squad hit again and again keeps its place. */
inline unsigned int FirstMarkAt(int alreadyMarked, unsigned int firstAtMs, unsigned int nowMs)
{
    if (alreadyMarked != 0 && firstAtMs != 0) return firstAtMs;
    return nowMs != 0 ? nowMs : 1u;
}

/* THE BUCKET, refilled by ELAPSED TIME (not by a step): `elapsedMs` of wall time add bytesPerSec * elapsed / 1000 bytes, up to
 * `capBytes`. A level below 0 is a debt (a record bigger than the bucket borrowed the rest, or another road's record was charged). The
 * fraction of a byte a refill rounds off is under one byte per step. bytesPerSec 0 = no budget: always full. */
inline long long BucketRefill(long long level, unsigned int elapsedMs, unsigned int bytesPerSec, unsigned int capBytes)
{
    if (bytesPerSec == 0) return (long long)capBytes;
    const long long add = (long long)((unsigned long long)bytesPerSec * (unsigned long long)elapsedMs / 1000ULL);
    long long v = level + add;
    if (v > (long long)capBytes) v = (long long)capBytes;
    return v;
}
/* MAY A RECORD OF `bytes` GO NOW? It needs its own size in the bucket; a record BIGGER than the bucket needs a full bucket and borrows
 * the rest, paid back by the refill before anything else goes. This replaces the empty-window rule. It does NOT bound the debt: the
 * other squad roads (the sleep road, the re-push) are charged without being asked, so a debt can be any size - BucketSpend clamps it
 * at kBucketFloor, and an entry overdue by kDebtMaxWaitMs goes regardless (QueueStepDecide). `bytes` 0 = the size is not known yet
 * (the real-size check judges it once built): it needs a bucket not in debt. */
inline bool BucketAllows(long long level, unsigned int bytes, unsigned int capBytes)
{
    if (capBytes == 0) return true;
    const unsigned int need = bytes < capBytes ? bytes : capBytes;
    return level >= (long long)need;
}
/* the bucket after `bytes` went (any road's squad record), held at kBucketFloor */
inline long long BucketSpend(long long level, unsigned int bytes)
{
    const long long v = level - (long long)bytes;
    return v < kBucketFloor ? kBucketFloor : v;
}

/* AN ENTRY'S FLOOR PERIOD: 30 s; a slow squad's (its last serialise took over 4 ms) `slowMul` x; a giant's kGiantMultiplier x */
inline unsigned int FloorPeriodMs(int slow, unsigned int lastBytes, unsigned int slowMul)
{
    unsigned long long p = kPeriodMs;
    if (slow != 0 && slowMul > 1) p *= slowMul;
    else if (lastBytes >= kGiantBytes && kGiantMultiplier > 1) p *= kGiantMultiplier;
    return p > 0xFFFFFFFFULL ? 0xFFFFFFFFu : (unsigned int)p;
}

/* ONE ENTRY'S PLACE IN THE QUEUE. `dirty` = marked since its last write; `dirtyRecord` = the mark includes a change to the record (an
 * item move, a squad event, a hurt, a step); `dirtyWriter` = this game became its writer; `markAgeMs` = now - its FIRST mark
 * (FirstMarkAt); `writeAgeMs` = now - its last visit. A mark CARRIES A CHANGE unless it is a wake alone on a giant (a wake does not change
 * the record, and a giant waits its giant floor - as DueForVisit). A changed entry: deadline = first mark + kDirtyGapMs; it may go once
 * kDirtyGapMs - leadMs has passed since its last write (a squad is still written at most about once every 2 s). Any other entry:
 * deadline = last write + its floor period, and it may go from leadMs before that. `slackMs` = deadline - now (below 0: late). */
struct QueueIn { int dirty, dirtyRecord, dirtyWriter, slow; unsigned int markAgeMs, writeAgeMs, lastBytes; };
struct QueueSlot { int eligible, changed; long long slackMs; };
inline QueueSlot QueueSlotOf(const QueueIn& in, unsigned int slowMul, unsigned int leadMs)
{
    QueueSlot s;
    const bool giant = in.lastBytes >= kGiantBytes;
    const bool wakeOnly = in.dirty != 0 && in.dirtyRecord == 0 && in.dirtyWriter == 0;
    s.changed = (in.dirty != 0 && !(wakeOnly && giant)) ? 1 : 0;
    if (s.changed != 0)
    {
        s.slackMs = (long long)kDirtyGapMs - (long long)in.markAgeMs;
        s.eligible = ((unsigned long long)in.writeAgeMs + (unsigned long long)leadMs >= (unsigned long long)kDirtyGapMs) ? 1 : 0;
    }
    else
    {
        s.slackMs = (long long)FloorPeriodMs(in.slow, in.lastBytes, slowMul) - (long long)in.writeAgeMs;
        s.eligible = s.slackMs <= (long long)leadMs ? 1 : 0;
    }
    return s;
}
/* THE SENDING ORDER: the eligible entries of `slots` (n), earliest deadline first (least slack); equals keep the order they came in.
 * `order` gets their places in `slots`; returns how many. No alternation and no count of places: the budget and the time limit stop. */
inline unsigned int QueueOrder(const QueueSlot* slots, unsigned int n, unsigned int* order)
{
    unsigned int m = 0;
    for (unsigned int i = 0; i < n; ++i)
    {
        if (slots[i].eligible == 0) continue;
        unsigned int at = m;
        while (at > 0 && slots[order[at - 1]].slackMs > slots[i].slackMs) { order[at] = order[at - 1]; --at; }
        order[at] = i; ++m;
    }
    return m;
}
/* THE NEXT ENTRY IN ORDER: send it, or stop the step. The time limit first (the step's first serialise always runs:
 * `serialisesThisStep` 0); then the bucket on its last known size. A bucket refusal stops the ordinary entries after it - they wait, so
 * the oldest deadline gets the next bytes and a big record is not starved by small ones going round it. The step itself decides with
 * QueueStepDecide, which adds the trade and overdue classes (only those go after a refusal); this is its time-and-bucket core. */
const int kQueueSend = 0, kQueueStopTime = 1, kQueueStopBudget = 2;
inline int QueueDecide(unsigned int serialisesThisStep, long long elapsedUs, long long limitUs, long long bucket, unsigned int knownBytes,
                       unsigned int capBytes)
{
    if (serialisesThisStep != 0 && elapsedUs >= limitUs) return kQueueStopTime;
    if (!BucketAllows(bucket, knownBytes, capBytes)) return kQueueStopBudget;
    return kQueueSend;
}
/* LATENESS: a record written with `slackMs` below 0 is late by -slackMs - counted, and the worst kept */
inline void LateNote(long long slackMs, long long* lateCount, unsigned int* worstLateMs)
{
    if (slackMs >= 0) return;
    ++*lateCount;
    const long long late = -slackMs;
    const unsigned int l = late > 0xFFFFFFFFLL ? 0xFFFFFFFFu : (unsigned int)late;
    if (l > *worstLateMs) *worstLateMs = l;
}
/* T-1552 review fold F4: THE AGE OF AN ENTRY'S FIRST PENDING MARK - the older of its first change (`changeAtMs`, dirtyAt; 0 = none) and
 * its first mark of any kind (`markAtMs`, markAt; 0 = none), so a change that follows a pending wake mark does not move the deadline
 * later. Ages are taken as now - mark (wrap-safe with GetTickCount); 0 when neither is set. */
inline unsigned int FirstMarkAgeMs(unsigned int nowMs, unsigned int changeAtMs, unsigned int markAtMs)
{
    const unsigned int a = changeAtMs != 0 ? nowMs - changeAtMs : 0u;
    const unsigned int b = markAtMs != 0 ? nowMs - markAtMs : 0u;
    return a > b ? a : b;
}

/* T-1552 review fold F2 (restores T-679, run T1236): THE TRADE CLASS. A squad marked by an item move or by money (a keeper's sale, its
 * stock, its money) whose record is under one bucket goes AHEAD OF THE BUCKET: charged, never refused - so a shopkeeper's squad is
 * written within about a second of a sale even while a big record's debt is paid, and a crash in that window cannot give the keeper
 * back an item the buyer also keeps. `bytes` 0 (never sent) counts as under; the real size is judged again once built (RealSizeGoes). */
inline int TradeAhead(int dirtyTrade, unsigned int bytes, unsigned int capBytes)
{
    return (dirtyTrade != 0 && (capBytes == 0 || bytes < capBytes)) ? 1 : 0;
}
/* F1: is the entry overdue by kDebtMaxWaitMs or more (its slack that far below 0)? */
inline int OverdueForced(long long slackMs) { return slackMs <= -(long long)kDebtMaxWaitMs ? 1 : 0; }

/* T-1552 review fold F7: THE SEND STEP'S DECISION FOR ONE ENTRY, in deadline order. In this order:
 *   waiting for its people (WakeWaitTick)  -> skipped this step, kept (the prune keeps it too; never counted as load)
 *   its squad is no longer awake (F5)      -> dropped from the queue (read from the same game state as the lazy prune)
 *   the step's 4 ms are spent              -> the step stops (its first serialise always runs)
 *   the trade class (TradeAhead)           -> sent, ahead of the bucket
 *   the bucket allows its known size, and no earlier entry in this step was refused -> sent
 *   overdue by 30 s and a forced send is free (`forcedRoom`) -> sent, forced
 *   else                                   -> refused by the budget: it and every later ordinary entry wait (oldest first); the
 *                                             step goes on only for entries that go ahead of the bucket. */
const int kQueueSkipWaiting = 3, kQueueDropAsleep = 4;   /* with kQueueSend / kQueueStopTime / kQueueStopBudget (QueueDecide) */
const int kAheadNone = 0, kAheadTrade = 1, kAheadOverdue = 2;
struct StepEntry { long long slackMs; unsigned int knownBytes; int trade, awake, waiting; };
struct StepVerdict { int act, ahead; };
inline StepVerdict QueueStepDecide(unsigned int serialisesThisStep, int budgetStopped, int forcedRoom, long long elapsedUs, long long limitUs,
                                   long long bucket, const StepEntry& e, unsigned int capBytes)
{
    StepVerdict v; v.act = kQueueSend; v.ahead = kAheadNone;
    if (e.waiting != 0) { v.act = kQueueSkipWaiting; return v; }
    if (e.awake == 0) { v.act = kQueueDropAsleep; return v; }
    if (serialisesThisStep != 0 && elapsedUs >= limitUs) { v.act = kQueueStopTime; return v; }
    if (TradeAhead(e.trade, e.knownBytes, capBytes) != 0) { v.ahead = kAheadTrade; return v; }
    if (budgetStopped == 0 && BucketAllows(bucket, e.knownBytes, capBytes)) return v;
    if (forcedRoom != 0 && OverdueForced(e.slackMs) != 0) { v.ahead = kAheadOverdue; return v; }
    v.act = kQueueStopBudget;
    return v;
}
/* THE REAL-SIZE RE-CHECK (HbPublishOne, once the record is built), with the class the step decided: a forced send goes; a trade record
 * goes while its real size is under one bucket; anything else needs the bucket (BucketAllows on the real size). */
inline bool RealSizeGoes(long long bucket, unsigned int realBytes, int ahead, unsigned int capBytes)
{
    if (ahead == kAheadOverdue) return true;
    if (ahead == kAheadTrade && TradeAhead(1, realBytes, capBytes) != 0) return true;
    return BucketAllows(bucket, realBytes, capBytes);
}

/* THE SEND STEP ITSELF (F7): HbSendTick runs THIS loop over the entries QueueOrder put in deadline order, and the tests run it with a
 * simulated road. `Road` supplies the game's side:
 *   int Entry(i, slackMs, StepEntry*)  - 0 = the entry is gone (skipped); else fills its known size, trade mark, awake, waiting
 *   long long ElapsedUs(), long long Bucket(), unsigned int Serialises() - the step's time, the bucket now, serialises this step
 *   int Publish(i, ahead)              - kRoadSent / kRoadNotSent / kRoadRealSize (refused on its real size) / kRoadStop (a fault)
 *   void Owe(i)                        - the first budget refusal of the step (marked owed and counted)
 *   void Deferred(i)                   - EVERY budget refusal of the step, the first included (t1575b: a faulted entry's retry deferral is
 *                                        counted for each faulted entry the budget passes over, not only the head - FaultDefer)
 *   void Drop(i)                       - its squad is no longer awake: out of the queue
 * Lateness goes to `late` / `worstLateMs` (LateNote); the rest to `t`. At most one forced send a step (`forcedRoom`). */
const int kRoadNotSent = 0, kRoadSent = 1, kRoadRealSize = 2, kRoadStop = -1;
struct StepTally { long long sent, forced, trade, dropped, waiting, budgetStops, realSizeStops; int timeStopped, roadStopped, budgetStopped; };
template <class Road>
inline void QueueRunStep(const QueueSlot* slots, const unsigned int* order, unsigned int m, Road& road, int forcedRoom, long long limitUs,
                         unsigned int capBytes, long long* late, unsigned int* worstLateMs, StepTally* t)
{
    t->sent = 0; t->forced = 0; t->trade = 0; t->dropped = 0; t->waiting = 0; t->budgetStops = 0; t->realSizeStops = 0;
    t->timeStopped = 0; t->roadStopped = 0; t->budgetStopped = 0;
    for (unsigned int k = 0; k < m; ++k)
    {
        const unsigned int i = order[k];
        StepEntry e;
        if (road.Entry(i, slots[i].slackMs, &e) == 0) continue;
        const StepVerdict v = QueueStepDecide(road.Serialises(), t->budgetStopped, forcedRoom, road.ElapsedUs(), limitUs, road.Bucket(), e, capBytes);
        if (v.act == kQueueDropAsleep) { road.Drop(i); ++t->dropped; continue; }
        if (v.act == kQueueSkipWaiting) { ++t->waiting; continue; }
        if (v.act == kQueueStopTime) { t->timeStopped = 1; return; }
        if (v.act == kQueueStopBudget)
        {
            if (t->budgetStopped == 0) { road.Owe(i); ++t->budgetStops; }
            road.Deferred(i);
            t->budgetStopped = 1;
            continue;
        }
        const int rc = road.Publish(i, v.ahead);
        if (rc == kRoadStop) { t->roadStopped = 1; return; }
        if (rc == kRoadRealSize) { t->budgetStopped = 1; ++t->realSizeStops; continue; }   /* it keeps its deadline and its place */
        if (rc != kRoadSent) continue;
        ++t->sent;
        LateNote(slots[i].slackMs, late, worstLateMs);
        if (v.ahead == kAheadTrade) ++t->trade;
        if (v.ahead == kAheadOverdue) { ++t->forced; forcedRoom = 0; }
    }
}

/* THE WAITING LOAD (F3): over the ordered entries, those not waiting for their people (`waiting`[i] != 0 is skipped): their known
 * bytes, the largest one, and the head's slack (the first counted entry's). Returns how many were counted. */
inline unsigned int QueueLoad(const QueueSlot* slots, const unsigned int* order, unsigned int m, const unsigned int* knownBytes, const int* waiting,
                              unsigned long long* queuedBytes, unsigned int* largestBytes, long long* headSlackMs)
{
    unsigned int c = 0; *queuedBytes = 0; *largestBytes = 0; *headSlackMs = 0;
    for (unsigned int k = 0; k < m; ++k)
    {
        const unsigned int i = order[k];
        if (waiting != 0 && waiting[i] != 0) continue;
        if (c == 0) *headSlackMs = slots[i].slackMs;
        *queuedBytes += knownBytes[i];
        if (knownBytes[i] > *largestBytes) *largestBytes = knownBytes[i];
        ++c;
    }
    return c;
}
/* OVERLOAD: the waiting entries' known bytes are more than the bucket can send before the oldest deadline (the head's slack; 0 if it is
 * already late) - the promise cannot be met for all of them, and the delay will be counted. F3: THE SAME BORROW RULE AS THE SEND
 * DECISION (BucketAllows) - a record bigger than the bucket needs only a full bucket, so the largest one's bytes over `capBytes` are not
 * needed in hand: one 90 KB squad going from a full bucket is not an overload. Budget 0 = never. */
inline bool Overloaded(unsigned long long queuedBytes, unsigned int largestBytes, long long bucket, long long headSlackMs, unsigned int bytesPerSec,
                       unsigned int capBytes)
{
    if (bytesPerSec == 0 || queuedBytes == 0) return false;
    const unsigned long long ahead = headSlackMs > 0 ? (unsigned long long)headSlackMs : 0ULL;
    const long long can = bucket + (long long)(ahead * (unsigned long long)bytesPerSec / 1000ULL);
    const unsigned long long borrow = (capBytes != 0 && largestBytes > capBytes) ? (unsigned long long)(largestBytes - capBytes) : 0ULL;
    const unsigned long long need = queuedBytes - (borrow < queuedBytes ? borrow : queuedBytes);
    return can < 0 ? need > 0 : need > (unsigned long long)can;
}
/* T-1573 IN THE WRITE QUEUE (t1575b; owner 2044 b). A group whose try faulted is retried at its turn, periodMs after the fault - a change
 * mark does not bring the retry forward (coopsf::FaultPickDue, the turn arm). FaultSlot: its queue slot - its deadline is that turn
 * (slack = period - time since the fault), eligible only from then; a group not faulted keeps its slot. */
inline QueueSlot FaultSlot(QueueSlot s, int faulted, unsigned int sinceFaultMs, unsigned int periodMs)
{
    if (faulted == 0) return s;
    s.slackMs = (long long)periodMs - (long long)sinceFaultMs;
    s.eligible = coopsf::FaultPickDue(true, false, s.eligible != 0, sinceFaultMs, periodMs, false) ? 1 : 0;
    return s;
}
/* the send budget refused a faulted group's retry (QueueRunStep's Deferred - every faulted group it passes over, once a step):
 * -1 not faulted (nothing counted); else its deferrals since the fault rise by one, and 1 = say the '[SAVEFAULT] retry .. waits' line
 * (the first deferral of this fault only - coopsf::RetryWaitLine), 0 = counted only. The count goes back to 0 at the group's next try */
inline int FaultDefer(int faulted, unsigned int* deferredSinceFault)
{
    if (faulted == 0) return -1;
    const int say = coopsf::RetryWaitLine(*deferredSinceFault) ? 1 : 0;
    ++*deferredSinceFault;
    return say;
}
/* what a heartbeat try is, for its FAULT line's trigger: a retry of a faulted try (faultedBefore - its 'needs saving' mark is the
 * fault's, kept so the retry happens), else a change mark, else its turn */
enum { kTryTurn = 0, kTryChange = 1, kTryFaultRetry = 2 };
inline int TryCause(int faultedBefore, int wasDirty) { return faultedBefore != 0 ? kTryFaultRetry : wasDirty != 0 ? kTryChange : kTryTurn; }
inline const char* TryCauseName(int c) { return c == kTryFaultRetry ? "heartbeat (a fault retry)" : c == kTryChange ? "heartbeat (a change mark)" : "heartbeat (its turn)"; }

}   /* namespace coophb */

#endif

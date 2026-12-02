/* src/common/seatworker.h - T-578 attempt 2 (F2179): A SEATED COPY IS PUT ON ITS SEAT AGAIN ON THE AI WORKER, INSIDE ITS OWN
 * Character::threadedUpdate, RIGHT BEFORE THE ENGINE'S MOVEMENT UPDATE - AS THE ENGINE'S SEAT JOB DOES FOR ITS OWN USER.
 *
 * ONE RULE, deadevent.h's: nothing in here reads engine memory, reads a global, calls the operating system or includes a header, so the
 * offline suite drives it directly (the interlocked operations are compiler intrinsics, declared below - not calls).
 *
 * WHY. The main-thread hold (spawn.cpp SeatHoldPod) puts the copy on the seat, and its teleport clears the movement's ground-probe
 * ready flag (decomp_65deb0:11-12); the physics results set it again before the AI worker runs the copy's threadedUpdate (0x5C71A0),
 * whose movement update (65f510) then drops the movement height to the probe's ground hit (65e6d0:102, :123-158) - ~6.6 under the seat
 * (T3103). On the owner's game the seat job's tick (decomp_35bc30:55-67) does the same steps INSIDE threadedUpdate before the movement
 * update, so the flag is clear at the check. The worker hold here repeats those steps at that same place for a held copy.
 *
 * SHAPE. kSeatWkSlots fixed slots, nothing allocated. Each slot: the copy's address (0 = empty), the seat's position and floor the main
 * thread read this frame, the uid (main thread only), and a sequence word `seq` (a seqlock: odd while the main thread writes the slot,
 * even and non-zero when it is ready; 0 = never written). The worker never dereferences the seat - only the values stored here.
 * `used` (slots holding an address) is the worker's fast path: 0 = no seated copy, nothing scanned. `high` bounds the scan (the highest
 * slot ever taken + 1; lowered only by SeatWkReset, after every slot is cleared).
 *
 * THREADING CONTRACT. ONE writer (the main thread: Set / ClearUid / ClearObj / Reset - in practice while the AI worker is idle, after
 * coop.cpp's TickWaitAi), any number of readers (the AI worker: Find). A reader that overlaps a write sees the sequence change and
 * reports "not found" (the main-thread hold still ran this frame), never a torn position.
 *
 * SIZE. kSeatWkSlots = 4096 = the mirror (coopuid::kMirrorRows, uidtable.h): a seat hold is per copy, and every copy has a mirror row,
 * so the holds can never outnumber the mirror. The hold has no cap of its own (g_poseWant is a map keyed by uid). The suite pins it.
 *
 * C++03 (VS2010 v100, x64): no auto, no nullptr, no range-for, no <atomic>.
 */
#ifndef COOP_COMMON_SEATWORKER_H
#define COOP_COMMON_SEATWORKER_H

#if defined(_MSC_VER)
extern "C" __int64 _InterlockedExchange64(__int64 volatile* Target, __int64 Value);
extern "C" long _InterlockedExchange(long volatile* Target, long Value);
extern "C" long _InterlockedIncrement(long volatile* Addend);
extern "C" long _InterlockedDecrement(long volatile* Addend);
extern "C" long _InterlockedCompareExchange(long volatile* Destination, long Exchange, long Comparand);
#pragma intrinsic(_InterlockedExchange64, _InterlockedExchange, _InterlockedIncrement, _InterlockedDecrement, _InterlockedCompareExchange)
#endif

namespace seatwk {

enum { kSeatWkSlots = 4096 };   /* = coopuid::kMirrorRows (the suite pins it) */
enum { kSeatWkFull = -1 };

/* The engine offsets the worker hold uses - the same as spawn.cpp's SeatHoldPod (1.0.65 decompiles; the suite pins both copies). */
const unsigned int kSwMovementOff   = 0x640;   /* Character : CharMovement* (spawn.cpp kSeatMovementOff) */
const unsigned int kSwClickHullOff  = 0x3B0;   /* CharMovement : the click hull (spawn.cpp kSeatClickHullOff) */
const unsigned int kSwSittingOff    = 0xB8;    /* StateBroadcastData : isSitting (spawn.cpp kSeatSittingOff) */
const unsigned int kSwProbeOff      = 0x328;   /* CharMovement : the ground probe (param_1[0x65], decomp_65deb0:11-12; 65e6d0 reads +0x328) */
const unsigned int kSwProbeReadyOff = 0x18;    /* ground probe : the ready byte the teleport clears (decomp_65deb0:12) */
/* T-578 review fold (LOW): the copy's IDENTITY - its own engine handle (RootObjectBase::getHandle = this+0x58, F099; game/hand.h:
   +0x14 index, +0x18 serial), the handle the mirror row keeps (spawn.cpp MirrorNoteHandle via identity.cpp CaptureObjId). Stored
   with the slot by the main thread and read again from `self` on the worker, so a different character later built at a destroyed
   copy's address is never put on the seat. Plain aligned loads in the object itself (no pointer followed). */
const unsigned int kSwHandIndexOff  = 0x6C;    /* Character : hand.index  (0x58 + 0x14) */
const unsigned int kSwHandSerialOff = 0x70;    /* Character : hand.serial (0x58 + 0x18) */

struct SeatWkSlot
{
    volatile __int64 ch;     /* the held copy's address (0 = empty); compared only, never dereferenced here */
    volatile long seq;       /* seqlock: odd = being written, even non-zero = ready, 0 = never written */
    volatile float p[3];     /* the seat's position the main thread read */
    volatile int floor;      /* the seat's floor the main thread read */
    unsigned int uid;        /* MAIN THREAD ONLY: the copy's uid (the slot is found by it on the main thread) */
    volatile __int64 id;     /* the copy's identity (index << 32 | serial, kSwHandIndexOff / kSwHandSerialOff) the main thread read */
};

struct SeatWkTable
{
    SeatWkSlot s[kSeatWkSlots];
    volatile long used;      /* slots holding an address now - the worker's fast path */
    volatile long high;      /* the highest slot ever taken + 1 - the worker's scan bound */
    volatile long full;      /* Sets that found no slot, all time */
};

/* MAIN THREAD. Empties slot i (its address first, so a reader stops matching it at once). 1 if it held an address. */
inline int SeatWkClearSlot(SeatWkTable* t, int i)
{
    if (t == 0 || i < 0 || i >= (int)kSeatWkSlots) return 0;
    SeatWkSlot& s = t->s[i];
    if (s.ch == 0) { s.uid = 0; return 0; }
    _InterlockedIncrement(&s.seq);                  /* odd: being written */
    _InterlockedExchange64(&s.ch, 0);
    s.uid = 0;
    _InterlockedIncrement(&s.seq);                  /* even again */
    _InterlockedDecrement(&t->used);
    return 1;
}

/* MAIN THREAD (the world teardown; the suite). Empties every slot; the all-time `full` is kept; `high` goes to 0 AFTER the clear. */
inline void SeatWkReset(SeatWkTable* t)
{
    if (t == 0) return;
    for (int i = 0; i < (int)kSeatWkSlots; ++i) SeatWkClearSlot(t, i);
    _InterlockedExchange(&t->used, 0);
    _InterlockedExchange(&t->high, 0);
}

/* MAIN THREAD. The copy `ch` of uid is held on a seat at p / floor this frame: its slot (found by uid, else the first empty one) is
   written under the sequence word, with the copy's identity `id` (SeatWkFind hands it back). Returns the slot, or kSeatWkFull
   (counted). A null address or a zero uid writes nothing (-2). */
inline int SeatWkSet(SeatWkTable* t, unsigned int uid, const void* ch, const float* p, int floor, __int64 id = 0)
{
    if (t == 0 || ch == 0 || uid == 0 || p == 0) return -2;
    int at = -1, empty = -1;
    const int hi = (int)t->high;
    for (int i = 0; i < hi && i < (int)kSeatWkSlots; ++i)
    {
        if (t->s[i].ch != 0 && t->s[i].uid == uid) { at = i; break; }
        if (empty < 0 && t->s[i].ch == 0) empty = i;
    }
    if (at < 0 && empty < 0 && hi < (int)kSeatWkSlots) empty = hi;
    if (at < 0 && empty < 0) { _InterlockedIncrement(&t->full); return kSeatWkFull; }
    const int i = (at >= 0) ? at : empty;
    SeatWkSlot& s = t->s[i];
    if (at < 0)
    {
        for (;;)   /* the scan bound is raised BEFORE the slot is published (both interlocked: full barriers) */
        {
            const long cur = t->high;
            if (cur >= (long)(i + 1)) break;
            if (_InterlockedCompareExchange(&t->high, (long)(i + 1), cur) == cur) break;
        }
    }
    _InterlockedIncrement(&s.seq);                  /* odd: being written */
    s.p[0] = p[0]; s.p[1] = p[1]; s.p[2] = p[2];
    s.floor = floor;
    s.uid = uid;
    s.id = id;
    const __int64 was = _InterlockedExchange64(&s.ch, (__int64)ch);
    _InterlockedIncrement(&s.seq);                  /* even again (writes come in pairs from 0, so even = ready, never 0 after one) */
    if (was == 0) _InterlockedIncrement(&t->used);
    return i;
}

/* MAIN THREAD. Every slot of this uid emptied. Returns the slots emptied. */
inline int SeatWkClearUid(SeatWkTable* t, unsigned int uid)
{
    if (t == 0 || uid == 0) return 0;
    int n = 0;
    const int hi = (int)t->high;
    for (int i = 0; i < hi && i < (int)kSeatWkSlots; ++i)
        if (t->s[i].ch != 0 && t->s[i].uid == uid) n += SeatWkClearSlot(t, i);
    return n;
}

/* MAIN THREAD. Every slot holding this ADDRESS emptied (a finished character: its mirror row went; the object is not touched). */
inline int SeatWkClearObj(SeatWkTable* t, const void* ch)
{
    if (t == 0 || ch == 0) return 0;
    int n = 0;
    const int hi = (int)t->high;
    for (int i = 0; i < hi && i < (int)kSeatWkSlots; ++i)
        if (t->s[i].ch == (__int64)ch) n += SeatWkClearSlot(t, i);
    return n;
}

/* AI WORKER (any thread). 1 = `self` is a held seated copy: *p / *floor receive the seat's stored position and floor, *idOut (when
   given) the identity stored with it; 0 = not (or its slot was being written - the reader never takes a torn value). Address
   compares and plain reads only: no allocation, lock or log. */
inline int SeatWkFind(const SeatWkTable* t, const void* self, float* p, int* floor, __int64* idOut = 0)
{
    if (t == 0 || self == 0 || t->used == 0) return 0;
    long hi = t->high;
    if (hi > (long)kSeatWkSlots) hi = (long)kSeatWkSlots;
    for (long i = 0; i < hi; ++i)
    {
        const SeatWkSlot& s = t->s[i];
        if (s.ch != (__int64)self) continue;
        const long q1 = s.seq;
        if (q1 == 0 || (q1 & 1) != 0) return 0;
        const float x = s.p[0], y = s.p[1], z = s.p[2];
        const int f = s.floor;
        const __int64 id = s.id;
        const __int64 c2 = s.ch;
        const long q2 = s.seq;
        if (q1 != q2 || c2 != (__int64)self) return 0;
        p[0] = x; p[1] = y; p[2] = z;
        *floor = f;
        if (idOut != 0) *idOut = id;
        return 1;
    }
    return 0;
}

}   /* namespace seatwk */

#endif /* COOP_COMMON_SEATWORKER_H */

#pragma once
/* navrefile.h - the walking-map filer's entry check (navlist.cpp detour_nlFile), pure so the offline suite runs it.

   THE ENGINE FLAW (05-findings F2580). The background add loop empties a waiting piece and unlists it before it queues a Stitch
   job for it. A Stitch result is then handed straight to the filer (1.0.65 0x3ACD20 / 1.0.68 0x3ACE60), with no empty-and-unlist
   step first - every other job type gets one (the emptier 1.0.65 0x3AB8A0 / 1.0.68 0x3AB9E0). When a Partial (type 1) result has
   filed the same piece again since the Stitch was queued, the piece is back on the waiting list with a map; the filer matches
   that list entry by id, frees it - the piece itself - and lists the freed object again, and the add loop's read of its map
   crashes (1.0.68 0x3AE88B).

   THE CHECK. A piece that arrives at the filer still holding a map (+0x28 != 0) was filed again since it was last emptied, so
   it is emptied first by the engine's own emptier: that unlists it by pointer, takes its map out of the world when it was
   added, deletes the old maps and marks the tile for rebuilding. The filer then builds one fresh map pair and lists the piece
   once. A piece with no map is filed as before.

   LineDue: the check's log line, one per piece id a minute at most, with the count of checks not written since. */

namespace navrefile {

/* 1 = empty the piece first (it still holds a map), 0 = file it as it is */
inline int EmptyFirst(const void* map) { return map != 0 ? 1 : 0; }

/* The DEV test switch's choice (navtest refile off|on; the release build is always on). kNotedOnly: the switch is off and the
   piece still holds a map - it is filed as it is, NOT emptied first, and only noted (the bench run that tries to reproduce the
   crash the check prevents). A piece with no map is filed as it is whichever way the switch stands. */
enum { kFileAsIs = 0, kEmptyFirst = 1, kNotedOnly = 2 };
inline int Choice(int switchOn, const void* map)
{
    if (EmptyFirst(map) == 0) return kFileAsIs;
    return switchOn != 0 ? kEmptyFirst : kNotedOnly;
}

/* The filer's entry: the emptier first when the piece still holds a map, then the filer. 1 = the emptier ran. */
typedef void (*PieceFn)(void* ctx, void* mgr, void* piece);
inline int FileEntry(void* mgr, void* piece, const void* map, PieceFn empty, PieceFn file, void* ctx)
{
    const int first = EmptyFirst(map);
    if (first != 0) empty(ctx, mgr, piece);
    file(ctx, mgr, piece);
    return first;
}

/* The DEV lever's hold (`navtest stitchrace loaded`, navlist.cpp), one piece at a time, every step on the walking-map thread.
   Staged when the engine queues a Stitch job for a piece and the lever queues a Partial job behind it (no second Stitch yet).
   The piece's 1st filing after that is the engine's Stitch result, its 2nd the Partial result (one worker, results filed in
   queue order). The forced second Stitch job is queued only once the piece is LOADED after the Partial result was filed (its map
   in the walking world, map +0x1A4 >= 0, read at the next Stitch-maker or filer call); its result's filing is noted; the piece's next
   emptying by a road that may free it (the row unloaded) ends the hold with the order met. Any such emptying before the forced
   Stitch was filed ends it unmet (the piece may be freed next: never touched again). Two roads keep the piece: the add loop's
   own empty-and-restitch, and the pass filing step's empty-the-owner (1.0.65 0x3C8B70, decomp_3c8b70:191-198): a non-Stitch
   result (the Partial) is filed onto the piece that owns its zone, emptied first when it holds a map - T3621's holds ended
   UNMET there, at the very moment the Partial result was being filed (runs/T3621.md). */
enum { kHoldIdle = 0, kHoldWaitPartial = 1, kHoldWaitLoad = 2, kHoldQueued = 3, kHoldFiled = 4 };
enum { kSayNothing = 0, kSayStitchOneFiled = 1, kSayPartialFiled = 2, kSayFiledOther = 3, kSayQueueStitch = 4, kSayStitchFiled = 5,
       kSayUnloaded = 6, kSayEndedUnmet = 7, kSayEmptiedWaiting = 8 };
struct Hold { const void* piece; int phase; int filings; };
inline void HoldStart(Hold* h, const void* piece) { h->piece = piece; h->phase = kHoldWaitPartial; h->filings = 0; }
inline void HoldClear(Hold* h) { h->piece = 0; h->phase = kHoldIdle; h->filings = 0; }
inline int HoldBusy(const Hold& h) { return h.phase != kHoldIdle ? 1 : 0; }
/* the filer got piece */
inline int HoldOnFile(Hold* h, const void* piece)
{
    if (h->phase == kHoldIdle || piece != h->piece) return kSayNothing;
    ++h->filings;
    if (h->phase == kHoldWaitPartial)
    {
        if (h->filings >= 2) { h->phase = kHoldWaitLoad; return kSayPartialFiled; }
        return kSayStitchOneFiled;
    }
    if (h->phase == kHoldQueued) { h->phase = kHoldFiled; return kSayStitchFiled; }
    return kSayFiledOther;   /* filed again while waiting for the load, or after the forced Stitch was filed: noted only */
}
/* a Stitch-maker call (the add loop's, no lock held): loaded = the held piece's map is in the walking world now */
inline int HoldPoll(Hold* h, int loaded)
{
    if (h->phase == kHoldWaitLoad && loaded != 0) { h->phase = kHoldQueued; return kSayQueueStitch; }
    return kSayNothing;
}
/* the emptier got piece; alive = its caller keeps the piece (the add loop's empty-and-restitch, or the pass filing step's
   empty-the-owner before it files a result onto it) */
inline int HoldOnEmpty(Hold* h, const void* piece, int alive)
{
    if (h->phase == kHoldIdle || piece != h->piece) return kSayNothing;
    if (alive != 0) return kSayEmptiedWaiting;
    const int met = h->phase == kHoldFiled ? 1 : 0;
    HoldClear(h);
    return met != 0 ? kSayUnloaded : kSayEndedUnmet;
}

/* one line per piece id a minute */
enum { kMinuteRows = 64 };
const unsigned kMinuteMs = 60000u;
struct MinuteRow { int used; int id; unsigned lastMs; unsigned held; };
struct MinuteTable { MinuteRow rows[kMinuteRows]; };

/* 1 = write this id's line now (its first, or a minute or more since its last written one); *held = the checks of this id not
   written since its last line (0 on its first). 0 = hold it (counted). A full table takes over the row written longest ago. */
inline int LineDue(MinuteTable* t, int id, unsigned nowMs, unsigned* held)
{
    *held = 0;
    MinuteRow* row = 0;
    MinuteRow* oldest = 0;
    for (int i = 0; i < kMinuteRows; ++i)
    {
        MinuteRow* r = &t->rows[i];
        if (r->used != 0 && r->id == id) { row = r; break; }
        if (r->used == 0) { if (oldest == 0 || oldest->used != 0) oldest = r; continue; }
        if (oldest == 0 || (oldest->used != 0 && nowMs - r->lastMs > nowMs - oldest->lastMs)) oldest = r;
    }
    if (row == 0)
    {
        row = oldest;
        row->used = 1; row->id = id; row->lastMs = nowMs; row->held = 0;
        return 1;
    }
    if (nowMs - row->lastMs < kMinuteMs) { ++row->held; return 0; }
    *held = row->held;
    row->held = 0;
    row->lastMs = nowMs;
    return 1;
}

}   /* namespace navrefile */

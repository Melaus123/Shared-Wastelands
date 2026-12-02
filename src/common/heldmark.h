#pragma once
/* T-1533 (F2369 / F2370): THE END OF THE 'SOMETHING IS HELD' MARKER (items.cpp g_itHeld.ready).
   The pickup sets the marker when the engine's own cursor field names an item. It used to be cleared only by a drop into a window
   that left the cursor empty, an empty pickup, hook install and world teardown - so every other road that ends a held item (the
   engine's let-go over no window: its put-back into the source window, a drop to the ground, a drop on the trade window; a give to a
   squad portrait; the hold's end and its hand-back) left it set with an empty cursor, and every 'something is on the cursor' check
   (a window close, a box record load) was refused for nothing (T3221: B's close refused at 368.8 with the cursor empty since 353.3).
   The rule here: after such a road runs, the engine's own cursor field is read again and the marker is cleared only when it reads
   empty - never on a stand-in (a timer, 'the road ran'). A road that leaves something on the cursor (a partial give, a refused drop)
   keeps the marker. Pure - shared with the offline suite. */
namespace heldmark
{
enum { kKeep = 0, kClear = 1 };

/* The roads that can end a held item, each counted on its own (items.cpp g_heldMarkCleared). */
enum { kRoadReleaseNoWindow = 0,   /* the engine's let-go over no window (0x712AD0): put-back, ground drop, trade window drop */
       kRoadGive = 1,              /* the give to a squad portrait (0x7118C0) */
       kRoadHoldEnd = 2,           /* the hold's end: the cursor stopped naming the held item (ItHeldRelease) */
       kRoadHandBack = 3,          /* the hand-back to the box's writer (HdCursorEnded) */
       kRoadCount = 4 };


/* T-1533 fold (coordinator, 'live reads at the moment of commitment'): 'is something on the cursor' (items.cpp ItParityCursorBusy -
   the window open / close refusals, the box record gate, the parity / shop rebuild waits) is answered from the engine's own cursor
   field read now, so a road that ends a hold without passing a settle (Escape / a window closed while carrying: 0x70D000 empties the
   cursor after the put-back hook returns) cannot leave it stale. liveState: 1 an item is on the cursor, 0 the cursor is empty (no
   cursor holder yet, or its item field is 0), -1 unread (the read faulted or named no plausible object) - only then is the marker,
   the last live read the pickup / drop hooks published, the answer. A pending hold or split is not this question: the box gates ask
   it separately (ItBoxHasPendingMoves names g_heldPend / g_splitPend / g_itSplit). */
enum { kLiveUnread = -1, kLiveEmpty = 0, kLiveItem = 1 };
/* markerSet: the marker's ready flag now; liveState: the engine's own cursor field read AFTER the road ran (ItCursorLiveState). Only an
   empty cursor clears it (review fold): an unreadable one keeps the marker. */
inline int AfterRoad(int markerSet, int liveState) { return (markerSet != 0 && liveState == kLiveEmpty) ? (int)kClear : (int)kKeep; }
inline int CursorBusy(int liveState, int markerSet)
{
    if (liveState == kLiveItem) return 1;
    if (liveState == kLiveEmpty) return 0;
    return (markerSet != 0) ? 1 : 0;
}

inline const char* RoadName(int r)
{
    switch (r)
    {
    case kRoadReleaseNoWindow: return "releaseNoWindow";
    case kRoadGive: return "give";
    case kRoadHoldEnd: return "holdEnd";
    case kRoadHandBack: return "handBack";
    default: return "?";
    }
}
}

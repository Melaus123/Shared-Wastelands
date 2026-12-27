/* src/common/windowbound.h - T-986 (drift bound): A COPY'S NATIVE COMBAT WINDOW IS BOUNDED BY DISTANCE.
 *
 * On the friend's game a copy in a native combat window is moved by that game's own AI, not by the drive, and until T-986 the
 * window ended only on the owner's combat-mode OFF edge. In run T1425 the owners stood in attack mode (no OFF edge was sent) while
 * the copies ran to their target and stayed 5,000-6,700 units from their owners until the game quit. The drive now closes the
 * window, through the OFF edge's own steps, once the copy is farther from its owner's reported spot than the far snap's distance
 * (replicate.cpp LostDistNow). The copy keeps its fight mode; the once-a-second check (fightwish.h) opens its window again once it is
 * well back inside that distance and its target stands near its owner's spot (TooFarToOpen).
 *
 * PURE C++03 (VS2010 v100), header-only. Swept by the offline suite (t986_window_drift_bound). */
#ifndef WINDOWBOUND_H_INCLUDED
#define WINDOWBOUND_H_INCLUDED

namespace winbound {

/* true = close the window: the copy is in one and its horizontal distance from its owner's reported spot is past `bound`. A
   distance that is not a number or is infinite never closes (an unread position is no evidence); nor does a bound of 0 or below. */
inline bool DriftClosesWindow(bool inWindow, float dist, float bound)
{
    if (!inWindow) return false;
    if (!(bound > 0.0f)) return false;
    if (!(dist - dist == 0.0f)) return false;   /* NaN or infinite */
    return dist > bound;
}

/* May a copy at `dist` from its owner's reported spot be released for a fight? Not past the bound that closes a window; a copy whose
   window that bound closed (`shut`) not before it is back within half of it AND the target here stands within kReopenTargetDist of the
   owner's spot (`targetDist`). Copies run off while their owner's character stands away from the one it wants to fight: it waits, the
   released copy runs. Measured on two games: with less than 100 between the two, 6 of 1,178 samples of a released copy were followed by a
   distance close within 10 s; with more, 11 of 155; five of six fighting pairs stand within 75. An unread distance (below 0, NaN) stops
   only a shut one. */
const float kReopenTargetDist = 75.0f;
inline bool TooFarToOpen(float dist, float bound, bool shut, float targetDist)
{
    if (!(dist >= 0.0f)) return shut;
    if (!shut) return dist > bound;
    return dist > bound * 0.5f || !(targetDist >= 0.0f && targetDist <= kReopenTargetDist);
}

/* T-986 fold 1: the two roads that close a window and what each undoes. Both gate the AI, wait out its pass and clear the
   attack order. Only the owner's OFF edge leaves combat mode and ends the copy's current action. A drift close does neither: the
   owner is still fighting (its swings play on a copy only in combat mode), and ending the action from the main thread is the
   F408 race the switch-off close refuses - combat mode and the action end with the owner's OFF edge. */
enum CloseKind { kCloseOwnerOff = 0, kCloseDrift = 1 };
inline bool CloseLeavesCombat(int kind) { return kind == kCloseOwnerOff; }
inline bool CloseEndsAction(int kind) { return kind == kCloseOwnerOff; }
inline const char* CloseReason(int kind) { return kind == kCloseDrift ? "drift" : (kind == kCloseOwnerOff ? "authority_off" : "unknown"); }

/* A COPY FAR OFF IN A FIGHT WINDOW WHILE ITS OWNER'S REPORTS HAVE STOPPED (a release log line, replicate.cpp DrivePuppet). The drift
   close waits for a fresh owner report, so a copy past `bound` with no fresh report keeps its window. FarStaleStep: true once per
   such stretch - the copy in a window, DriftClosesWindow true and `fresh` false; *open marks a stretch in progress (its line went
   out). The stretch ends (*open false) when any of the three no longer holds; an unread distance (NaN or infinite) inside a window
   leaves *open as it is. The caller also clears *open when a window opens. */
inline bool FarStaleStep(bool inWindow, float dist, float bound, bool fresh, bool* open)
{
    if (inWindow && !(dist - dist == 0.0f)) return false;
    if (!DriftClosesWindow(inWindow, dist, bound) || fresh) { *open = false; return false; }
    if (*open) return false;
    *open = true;
    return true;
}

}   /* namespace winbound */

#endif

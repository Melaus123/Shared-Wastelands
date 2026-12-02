/* src/common/busyread.h - T-1496 (F2188; bug class "a momentary operating-system refusal read as a permanent one"): IS A FILE THAT
 * COULD NOT BE READ WORTH ASKING AGAIN IN A MOMENT?
 *
 * Run T3107 (Confirmed): a program outside the game (the harness, standing in for a virus scanner or a cloud-sync program) held
 * pp.left.notes shut at HOST; the take read it once, found it unreadable and refused the load - a hold of a second or two ended a
 * HOST. This header holds the two pure decisions the take uses instead:
 *   BusyReadClass - one read's answer: read (readable or absent), TRY AGAIN (another program has it for now) or NEVER (no wait helps);
 *   BusyWaitDecide - the take's next step over every wanted file: go on, wait one more step, or refuse (at once or at the bound).
 * The bound is the one timed wait here, and it is justified: Windows tells no program when another lets go of a file, so the
 * only honest way to know is to look again, and an outside hold runs on real time, not on game frames.
 *
 * C++03, pure (no Windows call): the classifier takes the probe's own fields (fileprobe.h).
 */
#ifndef SW_BUSYREAD_H
#define SW_BUSYREAD_H

#include "fileprobe.h"   /* FileProbe, kProbeMaxBytes; storemeta.h: kFileAbsent / kFileUnreadable / kFileReadable */

namespace coopbusy {

const int kReadDone  = 0;   /* readable, or absent: the answer is known */
const int kReadAgain = 1;   /* held by another program for now: read it again next step */
const int kReadNever = 2;   /* a folder of that name, over the size cap, or another error: no wait helps */

const unsigned long long kBusyWaitMs = 10000ULL;   /* how long the take waits for a busy file, real time from its first busy read */

/* the Windows error numbers that say "someone else has it right now" */
const unsigned long kErrAccessDenied   = 5;    /* ERROR_ACCESS_DENIED - also a file being deleted by another program */
const unsigned long kErrSharing        = 32;   /* ERROR_SHARING_VIOLATION - opened by another program with no sharing */
const unsigned long kErrLock           = 33;   /* ERROR_LOCK_VIOLATION - a region of it locked by another program */

/* One read's answer. `err` 0 on an unreadable file means either the second, share-everything open of ProbeFile worked (so the
   first refusal was momentary) or the size cap refused it - the folder's own size (attrLen) tells the two apart. */
inline int BusyReadClass(int kind, unsigned long err, long long attrLen)
{
    if (kind != coopstore::kFileUnreadable) return kReadDone;
    if (err == kErrSharing || err == kErrLock || err == kErrAccessDenied) return kReadAgain;
    if (err == 0) return attrLen > coopstore::kProbeMaxBytes ? kReadNever : kReadAgain;
    return kReadNever;   /* 2 / 3 (not found - never unreadable, but never worth a wait), 267 (a folder), anything else */
}
inline int BusyReadClass(const coopstore::FileProbe& p) { return BusyReadClass(p.kind, p.err, p.attrLen); }

const int kBusyGo         = 0;   /* nothing busy: the take goes on (a file that never reads is refused there, as before) */
const int kBusyWait       = 1;   /* a file is busy and the bound has not passed: hold the take one more step */
const int kBusyRefuseLate = 2;   /* still busy at the bound: the take goes on and its existing refusal refuses the load */
const int kBusyRefuseNow  = 3;   /* a wanted file can never be read: no wait helps - the existing refusal at once */

/* the take's step over its wanted files: `again` files busy now, `never` files that will not read; `fromMs` the first busy read,
   `nowMs` now (both the take's 64-bit real-time clock, TakeNowMs). A clock read before `fromMs` counts as no time passed. */
inline int BusyWaitDecide(unsigned int again, unsigned int never, unsigned long long fromMs, unsigned long long nowMs)
{
    if (never != 0) return kBusyRefuseNow;
    if (again == 0) return kBusyGo;
    const unsigned long long waited = nowMs >= fromMs ? nowMs - fromMs : 0ULL;
    return waited >= kBusyWaitMs ? kBusyRefuseLate : kBusyWait;
}
inline bool BusyRefuses(int step) { return step == kBusyRefuseLate || step == kBusyRefuseNow; }

}   /* namespace coopbusy */

#endif

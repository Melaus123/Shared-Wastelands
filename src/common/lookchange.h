/* src/common/lookchange.h - AN OWNER'S LOOK THAT CHANGES AFTER ITS FIRST SEND REACHES EVERY OTHER GAME.
 *
 * ONE RULE, ownedmirror.h's: nothing in here reads engine memory, reads a global, calls the operating system or includes a
 * header, so the offline suite drives it directly.
 *
 * WHAT. The game that drives a character sends its look (its appearance record) at four points: the first send once its look
 * has settled, the catch-up to a game that comes to have the area, a brought-back character's own record, and the TEST-ONLY
 * looktest lever. Each send keeps a fingerprint of the record it sent, per character (LookPrint over the record's wire bytes).
 * A CHANGE CHECK runs when a player commits a look - the character editor closes (the new-game editor's Confirm, or an in-game
 * editor) - for each of this game's own player characters, and after the mod applies a record to a character this game drives:
 * the record is read live, once the character's look has settled, and sent when its fingerprint differs from the last one
 * sent (or none was sent). An unchanged look is not sent again (skipped-same). This is how multiplayer games replicate a
 * cosmetic change: the barber / editor screen previews on the player's own game and the change is sent once, at its commit.
 *
 * The fingerprint book holds one entry per PLAYER character this game drives that has had a look sent (a check for any other
 * character finds no entry and sends); an entry leaves it when an editor close or a change check finds the character gone or no
 * longer this game's (EditorCloseKeeps), and the book is emptied at world teardown. A change check, and a copy's re-attach after a
 * sex / race change, waits at most kLookWaitGiveUpMs for its character to settle and then gives up (LookWaitGivesUp).
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#ifndef COOP_COMMON_LOOKCHANGE_H
#define COOP_COMMON_LOOKCHANGE_H

namespace cooplookchg {

/* Why a look was sent - the [LOOKRES] REPORT line's lookSend[first,change,catchup,lever] */
enum { kCauseFirst = 0, kCauseChange = 1, kCauseCatchup = 2, kCauseLever = 3, kCauseCount = 4 };

/* Why a change check was asked for - the [LOOKRES] REPORT line's lookCheck[editorClose,ownApply] */
enum { kWhyEditorClose = 0, kWhyOwnApply = 1, kWhyCount = 2 };

enum { kLookSend = 0, kLookSkipSame = 1 };

/* FNV-1a, 64 bits, over a record's wire bytes. Equal records give equal prints; n = 0 gives the offset basis. */
inline unsigned long long LookPrint(const char* p, unsigned long n)
{
    unsigned long long h = 14695981039346656037ULL;
    for (unsigned long i = 0; i < n; ++i)
    {
        h ^= (unsigned long long)(unsigned char)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

/* The send decision at one send point. A first send, a catch-up and the lever always send: the games they reach may not hold this
   look. A change check sends only when the record differs from the last one sent (haveLast 0 = none recorded: it sends). */
inline int LookSendDecide(int cause, int haveLast, unsigned long long last, unsigned long long now)
{
    if (cause != kCauseChange) return kLookSend;
    if (haveLast == 0) return kLookSend;
    return (last == now) ? kLookSkipSame : kLookSend;
}

/* Which characters an editor close checks: one this game drives (mine 1) that is a player's character (player 1). An unread
   player flag (-1) is not checked - the editor only ever shows a player's character. */
inline bool EditorCloseChecks(int mine, int player)
{
    return mine == 1 && player == 1;
}

/* Whether a fingerprint entry stays: the character still exists here (found 1) and this game still drives it (mine 1). */
inline bool EditorCloseKeeps(int found, int mine)
{
    return found == 1 && mine == 1;
}

/* How long a change check, or a copy's re-attach after a sex / race change, waits for its character to settle before it gives up
   (counted on the [LOOKRES] REPORT line, with a capped log line): a look that never settles does not keep its entry for ever. */
enum { kLookWaitGiveUpMs = 60000 };

/* Whether a wait armed at armedAt gives up at now (both 32-bit millisecond ticks, GetTickCount): kLookWaitGiveUpMs or more have
   passed. The tick wraps every 49.7 days; the 32-bit difference counts across the wrap. */
inline bool LookWaitGivesUp(unsigned long armedAt, unsigned long now)
{
    return ((now - armedAt) & 0xFFFFFFFFUL) >= (unsigned long)kLookWaitGiveUpMs;
}

/* RECEIVER. A look applied to a copy whose body is built that changes its sex or race: the sex step frees every worn item's
   model (F1864), so the copy's items are re-attached once, after the rebuild the apply queued has run. */
inline bool ReattachAfterApply(int ok, int sexFlip, int raceFlip)
{
    return ok != 0 && (sexFlip != 0 || raceFlip != 0);
}

}   /* namespace cooplookchg */

#endif

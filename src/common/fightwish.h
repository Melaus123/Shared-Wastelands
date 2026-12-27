/* src/common/fightwish.h - A FIGHT IS A STATE: what a copy does about its owner's latest word on whether its character fights.
 *
 * The owner's game says a character's fight in COMBATMODE: at each change, again every kSayMs while it fights, and kStopSays times
 * after a stop. Each change raises a number (NextNumber), so a word that comes late never undoes a newer one (TakeWord). The receiver
 * keeps the latest word as a WISH - also while the copy, or the copy of the target, is not there - and compares it once a second with
 * what the copy's own engine does (Decide).
 *
 * The number and a hand-over: a game that takes a character over goes on from the highest number it knows for it, and a receiver
 * compares numbers only between words of ONE owner: the first word of another owner is always taken.
 *
 * The comparison alone starts nothing on a target that is down or dead here, and nothing once the owner has been silent for kWordOldMs:
 * a lost stop must not send a copy back at somebody already beaten.
 *
 * Pure: no engine, no clock, no allocation. Times are millisecond ticks; differences are unsigned. C++03 (VS2010 v100).
 */
#ifndef FIGHTWISH_H_INCLUDED
#define FIGHTWISH_H_INCLUDED

namespace fightwish {

const unsigned int kSayMs       = 2000;    /* how often the owner says a fight again */
const int          kStopSays    = 3;       /* how often it says a stop again, kSayMs apart */
const unsigned int kWordOldMs   = 5000;    /* an owner's word older than this (two repeats missed) starts nothing any more */
const unsigned int kCheckMs     = 1000;    /* how often a copy is compared with its wish */
const unsigned int kLastedMs    = 3000;    /* a copy that fought as wished for this long: the next correction is the first again */
const unsigned int kLostCopyMs  = 3000;    /* a copy not seen for this long is gone (it is seen at every check), and its wish with it */
const unsigned int kNoCopyMs    = 10000;   /* a wish whose own copy never came is kept this long after its last word */

/* The wish. kWishUnknown: the owner fights somebody it names to nobody (a character no other game has) - the copy is left as it is. */
enum { kWishNone = 0, kWishStop = 1, kWishFight = 2, kWishUnknown = 3 };

struct Wish
{
    int          state;     /* kWish* */
    unsigned int target;    /* kWishFight: whom */
    unsigned int number;    /* the change number of the word it came from */
    unsigned int owner;     /* the player who said it */
    int          fresh;     /* 1: not yet carried out on the copy that is here */
};

/* a is a later number than b (a wrap is harmless) */
inline bool NumberLater(unsigned int a, unsigned int b) { return a != b && (a - b) < 0x80000000u; }

/* The number of the owner's next change: past every number known here for the character, and never below the clock in seconds, so
   that a game started again goes on above the numbers it gave before. 0 is never given. */
inline unsigned int NextNumber(unsigned int known, unsigned int clockSeconds)
{
    unsigned int n = known + 1;
    if (known == 0 || NumberLater(clockSeconds, n)) n = clockSeconds;
    return n != 0 ? n : 1;
}

/* The owner says its word again now: a fight for as long as it lasts, a stop while says are left. */
inline bool SayAgain(int on, int stopSaysLeft, unsigned int sinceSaidMs)
{
    return sinceSaidMs >= kSayMs && (on != 0 || stopSaysLeft > 0);
}

/* A word arrived. kTakeOlder: a newer one of the same owner is held - ignored. kTakeSame: nothing changes for the copy.
   kTakeNew: the wish changed, and is fresh. */
enum { kTakeOlder = 0, kTakeSame = 1, kTakeNew = 2 };
inline int TakeWord(Wish* w, unsigned int owner, unsigned int number, bool on, unsigned int target)
{
    if (w->state != kWishNone && w->owner == owner)
    {
        if (number == w->number) return kTakeSame;
        if (!NumberLater(number, w->number)) return kTakeOlder;
    }
    const int state = !on ? kWishStop : (target != 0 ? kWishFight : kWishUnknown);
    const bool same = state == w->state && (state != kWishFight || target == w->target);
    w->owner = owner; w->number = number;
    if (same) return kTakeSame;
    w->state = state;
    w->target = state == kWishFight ? target : 0;
    w->fresh = 1;
    return kTakeNew;
}

/* Why a copy's body may not be started now. Each fact 1 / 0, -1 not read (kBodyUnread: not started either). held: in a cage, bed,
   seat or building slot. Shackles are no reason: a shackled man can fight, and his owner's game says that he does. */
enum { kBodyFree = 0, kBodyDead = 1, kBodyDown = 2, kBodyCarried = 3, kBodyHeld = 4, kBodyUnread = 5 };
inline int BodyOf(int dead, int down, int carried, int held)
{
    if (dead == 1) return kBodyDead;
    if (down == 1) return kBodyDown;
    if (carried > 0) return kBodyCarried;
    if (held > 0) return kBodyHeld;
    if (dead < 0 || down < 0 || carried < 0 || held < 0) return kBodyUnread;
    return kBodyFree;
}

/* The wished target: not here, here and up, here and down or dead (not read counts as down: nothing is started on him). */
enum { kTargetMissing = 0, kTargetUp = 1, kTargetDown = 2 };
inline int TargetOf(int here, int dead, int down)
{
    if (here == 0) return kTargetMissing;
    return dead == 0 && down == 0 ? kTargetUp : kTargetDown;
}

/* How long a copy whose own engine left the wish is left alone, counted from that moment. `acts`: the corrections already made in this
   run (kLastedMs of fighting as wished ends the run). 1 s first, because most copies that leave a fight are back in it by
   themselves within half a second; then 2 s. After kActsMax corrections that did not last (about 10 s of trying) the copy is left alone
   for kRestMs: an engine that leaves every time has a reason this game cannot see, and a copy put into its fight again and again would
   be seen to twitch. */
const unsigned int kActsMax = 6;
const unsigned int kRestMs  = 10000;
inline unsigned int WaitMs(unsigned int acts)
{
    if (acts >= kActsMax) return kRestMs;
    return acts <= 1 ? 1000 : 2000;
}
/* The count after one more correction: after a rest a new run begins. */
inline unsigned int NextActs(unsigned int acts) { return acts >= kActsMax ? 1 : acts + 1; }
const unsigned int kStopWaitMs = 1000;   /* a copy that fights by itself after the owner's stop: ended this long after it began */

struct Facts
{
    int          wish;        /* kWish* */
    int          fresh;       /* the wish is not yet carried out on this copy */
    int          word;        /* the owner's change arrived just now; 0 = the once-a-second comparison */
    int          copy;        /* the copy is here */
    int          mode;        /* its own fight mode */
    int          same;        /* mode: it fights the wished target */
    int          held;        /* mode: its AI is not released for the fight (the distance bound closed its window, or it was never opened) */
    int          target;      /* kTarget* */
    int          old;         /* the owner's last word is older than kWordOldMs */
    int          body;        /* kBody* */
    int          tooFar;      /* it, or after a distance close its target, is too far from its owner's spot (windowbound.h TooFarToOpen) */
    int          spent;       /* its window was closed by distance after it was already opened again once under this change number */
    int          busy;        /* this player's talk or trade window is open with the copy, or the copy carries somebody */
    int          player;      /* a player's own character, or not known yet */
    int          undo;        /* a stop has something to undo besides the mode (an open window, an order this mod gave) */
    unsigned int acts;        /* WaitMs: starts and reopenings */
    unsigned int turns;       /* WaitMs: changes of target, counted apart - a group fight must not make a later start wait */
    unsigned int sinceOwnMs;  /* since the copy left the wish in the way Differs says */
};

/* How the copy differs from its wish. */
enum { kDiffNone = 0, kDiffFights = 1, kDiffIdle = 2, kDiffTarget = 3, kDiffHeld = 4 };
inline int Differs(const Facts& f)
{
    if (f.copy == 0) return kDiffNone;
    if (f.wish == kWishStop) return f.mode != 0 ? kDiffFights : kDiffNone;
    if (f.wish != kWishFight) return kDiffNone;
    if (f.mode == 0) return kDiffIdle;
    if (f.same == 0) return kDiffTarget;
    return f.held != 0 ? kDiffHeld : kDiffNone;
}

enum
{
    kActKeep = 0, kActStart = 1, kActRetarget = 2, kActReopen = 3, kActStop = 4,
    kActOwedCopy = 5, kActOwedTarget = 6, kActOwedBody = 7, kActOwedFar = 8,   /* wanted, not possible yet: asked again at the next check */
    kActOwedDown = 9,                                                          /* the target is down or dead here */
    kActOwedOld = 10,                                                          /* the owner has gone silent */
    kActWait = 11,                                                             /* the copy left the wish by itself: WaitMs */
    kActPlayer = 12,                                                           /* a player's character left it: only the owner's next word starts it */
    kActOwedOnce = 13,                                                         /* it ran off again after one reopening: only a newer word opens it */
    kActOwedBusy = 14,                                                         /* talking or trading with this player, or carrying */
    kActCount = 15
};

inline int Decide(const Facts& f)
{
    if (f.wish != kWishStop && f.wish != kWishFight) return kActKeep;
    if (f.copy == 0) return f.wish == kWishFight ? kActOwedCopy : kActKeep;
    const int diff = Differs(f);
    if (f.wish == kWishStop)
    {
        if (f.fresh != 0) return (f.mode != 0 || f.undo != 0) ? kActStop : kActKeep;   /* the owner's stop, at once */
        if (diff == kDiffNone || f.player != 0) return kActKeep;
        return f.sinceOwnMs >= kStopWaitMs ? kActStop : kActWait;
    }
    if (diff == kDiffNone) return kActKeep;
    /* A window that this mod closed or never opened is not the player's doing: that copy is released again. */
    if (f.fresh == 0 && f.player != 0 && diff != kDiffHeld) return kActPlayer;
    if (f.target == kTargetMissing) return kActOwedTarget;
    if (f.body != kBodyFree) return kActOwedBody;
    if (f.tooFar != 0) return kActOwedFar;
    if (f.spent != 0) return kActOwedOnce;
    if (f.word == 0 && f.target != kTargetUp) return kActOwedDown;
    if (f.word == 0 && f.old != 0) return kActOwedOld;
    if (f.word == 0 && f.busy != 0) return kActOwedBusy;
    if (f.fresh == 0 && f.sinceOwnMs < WaitMs(diff == kDiffTarget ? f.turns : f.acts)) return kActWait;
    return diff == kDiffIdle ? kActStart : (diff == kDiffTarget ? kActRetarget : kActReopen);
}

inline const char* ActName(int a)
{
    switch (a)
    {
        case kActKeep: return "keep"; case kActStart: return "start"; case kActRetarget: return "retarget"; case kActReopen: return "reopen";
        case kActStop: return "stop"; case kActOwedCopy: return "noCopy"; case kActOwedTarget: return "noTarget"; case kActOwedBody: return "body";
        case kActOwedFar: return "tooFar"; case kActOwedDown: return "targetDown"; case kActOwedOld: return "ownerSilent"; case kActWait: return "wait";
        case kActPlayer: return "player"; case kActOwedOnce: return "ranOffTwice"; case kActOwedBusy: return "busy"; default: return "?";
    }
}

}   /* namespace fightwish */

#endif

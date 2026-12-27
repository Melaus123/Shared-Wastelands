/* src/common/rangedshow.h - A SHOOTER SHOWS WHOM HE AIMS AT: what a copy lets the characters around it see of its owner's ranged attack.
 *
 * The engine's characters react to an attacker by two things they read off him: whom he shows as his target (the ranged combat object's
 * stored target, when he is not in melee) and how much of an attack he shows (two numbers of his running action and goal, copied at each
 * AI update). A copy runs no action and stores no target, so the owner says both in its STATE (statewire.h RangedAim) while the ranged
 * mode is on, and the copy carries them.
 *
 * The owner says a changed word at once and kSays times more, kSayMs apart, so a lost message is made good without waiting for the
 * character's next periodic STATE; changes closer together than kMinGapMs go as one.
 *
 * The copy compares its stored target with the owner's word at every safe point (HandStep), so a target that is not here is only waited
 * for, and every way an attack ends takes the target away: nothing in the engine clears it on a copy.
 *
 * The engine's own step that stores a target also marks him as an enemy in the shooter's squad memory, at every step while it holds him.
 * Without the mark a character shot at finds no enemy to fight and can only run. The copy marks as the engine does (MarkDue), and as in
 * the engine the mark outlasts the attack.
 *
 * Pure: no engine, no clock, no allocation. Times are millisecond ticks; differences are unsigned. C++03 (VS2010 v100).
 */
#ifndef RANGEDSHOW_H_INCLUDED
#define RANGEDSHOW_H_INCLUDED

namespace rangedshow {

const int          kSays     = 2;      /* how often a change is said again */
const unsigned int kSayMs    = 2000;   /* and how far apart */
const unsigned int kMinGapMs = 250;    /* two changes of one character are said at least this far apart */

/* --- the owner's side --- */
struct Word
{
    int          on;       /* 1 the ranged mode is on; with 0 the rest means nothing */
    unsigned int target;   /* the uid aimed at, 0 = nobody the other games know */
    float        shown;    /* the shown attack */
    float        goal;     /* the goal's value */
};

inline bool Same(const Word& a, const Word& b)
{
    if ((a.on != 0) != (b.on != 0)) return false;
    if (a.on == 0) return true;
    return a.target == b.target && a.shown == b.shown && a.goal == b.goal;
}

struct Say
{
    Word         now;     /* what the character does */
    Word         said;    /* what the other games were told last */
    int          known;   /* 1: something was said */
    int          left;    /* how often it is still said again */
    unsigned int at;      /* when it was said last */
    int          seen;    /* the caller's mark of one pass */
};

inline void SayClear(Say* s)
{
    s->now.on = 0; s->now.target = 0u; s->now.shown = 0.0f; s->now.goal = 0.0f;
    s->said = s->now;
    s->known = 0; s->left = 0; s->at = 0u; s->seen = 0;
}

enum { kSayNothing = 0, kSayChange = 1, kSayAgain = 2 };

/* What the owner says now; carried out, it is noted by Said with this answer. */
inline int SayStep(const Say& s, unsigned int nowMs)
{
    if (s.known == 0) return kSayChange;
    if (!Same(s.said, s.now)) return (nowMs - s.at >= kMinGapMs) ? kSayChange : kSayNothing;
    return (s.left > 0 && nowMs - s.at >= kSayMs) ? kSayAgain : kSayNothing;
}
inline void Said(Say* s, int step, unsigned int nowMs)
{
    if (step == kSayNothing) return;
    s->said = s->now;
    s->known = 1;
    s->at = nowMs;
    s->left = (step == kSayChange) ? kSays : (s->left > 0 ? s->left - 1 : 0);
}
/* The attack is over and everybody was told as often as it is said: the entry may go. */
inline bool SayOver(const Say& s) { return s.now.on == 0 && s.known != 0 && Same(s.said, s.now) && s.left == 0; }

/* --- the engine's handle: five numbers, the first its type --- */
const int kHandNoneType = 0xB;   /* the type that names nothing */

inline void HandNone(int* n5) { n5[0] = kHandNoneType; for (int i = 1; i < 5; ++i) n5[i] = 0; }
inline bool HandIsNone(const int* n5) { return n5[0] == kHandNoneType; }
inline bool HandSame(const int* a, const int* b)
{
    if (HandIsNone(a) || HandIsNone(b)) return HandIsNone(a) && HandIsNone(b);
    for (int i = 0; i < 5; ++i) if (a[i] != b[i]) return false;
    return true;
}

/* --- the copy's side --- */
struct Facts
{
    int mine;     /* 1: this game runs the character now */
    int ours;     /* 1: the stored target is the one this mod wrote */
    int gone;     /* 1: its owner left */
    int want;     /* the owner's ranged mode, 1 on */
    int mode;     /* the copy's own ranged mode, 1 on, 0 off, -1 unreadable */
    int fit;      /* 1: conscious, on its feet, alive, not carried, not in a bed, cage or seat */
    int target;   /* 1: the character aimed at is here */
};

enum { kHandLeave = 0, kHandClear = 1, kHandTarget = 2 };

/* What the copy's stored target becomes. A character handed to this game keeps what its own engine stored; what this mod wrote goes.
   The shown attack goes with the target: it is shown exactly while the answer is kHandTarget. */
inline int HandStep(const Facts& f)
{
    if (f.mine != 0) return f.ours != 0 ? kHandClear : kHandLeave;
    if (f.gone != 0 || f.want != 1 || f.mode != 1 || f.fit != 1 || f.target != 1) return kHandClear;
    return kHandTarget;
}

/* 1: the copy marks the one it aims at as an enemy in this pass - at every pass while the target is held. player: 1 he is a player's
   character, 0 he is not, -1 not known here yet. A player's character is never marked: he also counts the marks others hold on him, so
   one by a copy could make an idle one fight on his own. Unknown waits. squad: 1 the copy has a squad, 0 none, -1 unreadable. The mark
   lives in the squad's memory: for a copy without one the engine takes another squad of its faction, or makes one, and the copy itself
   never reads that mark. */
inline int MarkDue(int step, int player, int squad) { return (step == kHandTarget && player == 0 && squad == 1) ? 1 : 0; }

/* Why it is not kHandTarget, for the log. */
inline const char* ClearWhy(const Facts& f)
{
    if (f.mine != 0) return "handed to this game";
    if (f.gone != 0) return "its owner left";
    if (f.want != 1) return "its owner's ranged mode is off";
    if (f.mode != 1) return "its own ranged mode is off";
    if (f.fit != 1) return "it is down, dead, carried or held by something";
    return "nobody here is aimed at";
}

}   /* namespace rangedshow */

#endif

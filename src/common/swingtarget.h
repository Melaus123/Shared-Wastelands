/* src/common/swingtarget.h - whom a swing of this game's own character is at, and whom that character fights, as the other games
 * are told.
 *
 * A swing is at the character its attack was STARTED with. The engine's attack start (AttackState::initialiseAttack, combat.cpp
 * detour_sgAttackStart, any thread) notes that character per own fighter; the frame sampler (CombatModeTick, main thread) sees the
 * fighter enter the attack state and takes the note (Take). The fight object's target handle, which CombatClass::currentTarget
 * answers from, is another field: the attack start does not write it, so it can still name somebody else then.
 *
 * WHICH SWING A NOTE BELONGS TO. Only a start the engine accepted is noted, before the engine writes the attack state, and a newer
 * start replaces an older one: at the moment the sampler sees the state, the note is the start that led there. Take ends the note, so
 * it never serves a second swing. A note is refused when it is of another fight object (a new body under the same uid), or more than
 * kEarlyMs older than the sampler's previous look at this fighter: that look saw no attack state, so its swing ended unseen.
 * Without a usable note the engine's current target is named.
 *
 * NEVER ITSELF. A swing whose target is its own attacker is not sent: a copy told to fight itself would aim at itself. The other games
 * then show no swing. For a fighter whose engine names itself, or nobody, as its target no word about a new fight is sent, so its copies
 * keep the last one until the fight ends - or, while a swing that was sent goes on, the character that swing is at is named
 * (FightTarget): a copy starts a swing only in fight mode.
 *
 * Pure: no engine memory, no Windows, no allocation; the plugin holds one Store under a lock and the offline suite runs the same
 * functions. A target is kept as a uid, never as a pointer; the fight object's address is only compared. Times are millisecond ticks;
 * differences are unsigned, so a wrap is harmless. C++03 (VS2010 v100).
 */
#pragma once

#include <cstring>

namespace swingtarget {

const int          kSlots   = 64;    /* starts waiting for the sampler at once; past that the oldest goes */
const unsigned int kEarlyMs = 250;   /* a start may be noted this long before a look that did not yet see its attack state */

struct Note
{
    unsigned int uid;       /* the attacker; 0 = free */
    const void*  fight;     /* its fight object; only compared */
    unsigned int target;    /* whom the attack was started with; 0 = a character no other game has */
    unsigned int at;
};
struct Store { Note n[kSlots]; };

inline void Clear(Store* st) { std::memset(st, 0, sizeof(*st)); }

/* The engine started an attack of uid at target. */
inline void Put(Store* st, unsigned int uid, const void* fight, unsigned int target, unsigned int now)
{
    if (uid == 0) return;
    Note* to = 0;
    for (int i = 0; i < kSlots; ++i)
    {
        Note* n = &st->n[i];
        if (n->uid == uid) { to = n; break; }
        if (to != 0 && to->uid == 0) continue;
        if (n->uid == 0 || to == 0 || (unsigned int)(now - n->at) > (unsigned int)(now - to->at)) to = n;
    }
    to->uid = uid; to->fight = fight; to->target = target; to->at = now;
}

/* uid's fighter was just seen entering the attack state; lookedAt: the sampler's previous look at it. True: *target is the character
   this swing was started with. The note is ended either way. */
inline bool Take(Store* st, unsigned int uid, const void* fight, unsigned int lookedAt, unsigned int* target)
{
    *target = 0;
    if (uid == 0) return false;
    for (int i = 0; i < kSlots; ++i)
    {
        if (st->n[i].uid != uid) continue;
        const Note n = st->n[i];
        std::memset(&st->n[i], 0, sizeof(st->n[i]));
        const unsigned int early = lookedAt - n.at;   /* 0x80000000 and more: noted after that look */
        if (n.fight != fight || (early < 0x80000000u && early > kEarlyMs)) return false;
        *target = n.target;
        return true;
    }
    return false;
}

/* What the sampler does with a swing: send it at *to, or count why not. */
enum { kSend = 0, kNobody = 1, kNotReplicated = 2, kItself = 3 };

/* noted / notedUid: Take's answer; notedHere: that character still has a body here. nowHave / nowUid: the engine's current target (its
   handle resolved, and its uid - 0 = a character no other game has). */
inline int SwingAt(unsigned int self, bool noted, unsigned int notedUid, bool notedHere, bool nowHave, unsigned int nowUid, unsigned int* to)
{
    *to = 0;
    const unsigned int uid = noted ? notedUid : nowUid;
    if (!noted && !nowHave) return kNobody;
    if (uid == 0) return kNotReplicated;
    if (uid == self) return kItself;
    if (noted && !notedHere) return kNobody;
    *to = uid;
    return kSend;
}

/* A word about uid that names uid itself as the target. */
inline bool NamesItself(unsigned int uid, unsigned int target) { return uid != 0 && uid == target; }

/* Whom a fighter in fight mode fights, as the other games are told; 0 = nobody they have. swingAt: the target of its running swing that
   was sent, 0 = none; swingHere: that character still has a body here. */
inline unsigned int FightTarget(unsigned int self, bool nowHave, unsigned int nowUid, unsigned int swingAt, bool swingHere)
{
    if (nowHave && nowUid != self) return nowUid;
    return (swingAt != self && swingHere) ? swingAt : 0;
}

}   /* namespace swingtarget */

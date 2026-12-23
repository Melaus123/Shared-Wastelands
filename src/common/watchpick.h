// Which player character this game watches (its area reports, the player sector and "where is my player" all start from him), and
// when it lets him go. The pure decisions only: no engine memory, no Windows, no logging. ai_spike.cpp (the pick in detour_update,
// WatchTick) and the offline suite include this one header. C++03.
//
// A held character the engine has freed answers nothing, and the pick runs only while nobody is held, so a watch left on him stops
// every area report of this world while no last known position is there to report around: no other game's people and no
// townspeople reach this game. Three rules keep that from lasting:
//   the destroy hook lets the watch go at the engine's accepted destroy (ai_spike.cpp TargetDestroyAccepted, no rule needed here);
//   PickDecide - the pick takes only a character the engine still knows, and a living one before a dead one;
//   NetLetsGo  - once a frame a held character the engine no longer knows is let go, whatever road took him.
#ifndef WATCHPICK_H
#define WATCHPICK_H
#include "livechar.h"
namespace watchpick {

// 'Has this game a living player character' is a walk of the engine's update list, so its answer is kept this long. The pick asks
// it only when it meets a dead player character with nobody held, and the tick only while a dead one is held. An answer up to this
// old does no harm: an old 'yes' leaves the watch empty a moment longer (the living one is taken at his own next update), an old
// 'no' takes a dead one, and the tick then moves the watch.
const unsigned long kLivingAskMs = 1000;
inline bool LivingAskDue(bool asked, unsigned long lastMs, unsigned long nowMs) { return !asked || nowMs - lastMs >= kLivingAskMs; }

enum Take { kTake = 0, kPassNotLive = 1, kPassDead = 2 };
// One candidate. usable: livechar::Usable of his verdict - false for one whose destroy the engine accepted (he waits on the kill
// list). playerPick: the pick looks for this game's player character (false: the test verb that watches any character). dead: the
// engine's hasDied, 1 dead, 0 alive (knocked out is alive), -1 the read faulted (taken, as a living one). haveLiving: this game has
// a living player character - then a dead one is passed over; with none a dead one is taken, so a player whose people are all dead
// still reports his areas.
inline int PickDecide(bool usable, bool playerPick, int dead, bool haveLiving)
{
    if (!usable) return kPassNotLive;
    if (playerPick && dead == 1 && haveLiving) return kPassDead;
    return kTake;
}

// A held character's verdict on the main thread, no load running: is he gone for good?
//   doomed, gone, otherObject, noObject - the engine accepted his destroy, knows neither his handle nor his address, or the memory
//     is another character's or no object at all: yes.
//   noHandle - an object of the game with no CHARACTER handle. The pick takes only a character whose handle was read (Usable), and
//     the engine never leaves a living character without one between two frames, so his memory was freed and holds something else now: yes.
//   retired  - the mod's registry withdrew him; the same character can come back (MirrorRestore): no.
//   notStored - he may be the same character under a new handle (NotStoredJudge undecided): no.
//   noWorld, live, unasked - nothing says he is gone: no.
inline bool NetLetsGo(int verdict)
{
    return verdict == livechar::kDoomed || verdict == livechar::kGone || verdict == livechar::kOtherObject
        || verdict == livechar::kNoObject || verdict == livechar::kNoHandle;
}

// A held one nothing can be read from now, though he is not known to be gone (retired, notStored): he may come back, or he may not.
inline bool Unsettled(int verdict) { return verdict == livechar::kRetired || verdict == livechar::kNotStored; }

// A held player character who is dead or unsettled gives way to a living one; with none he stays held. heldDead counts only for a
// usable one (hasDied of an unsettled one is not read).
inline bool MoveToLiving(int verdict, int heldDead, bool haveLiving)
{
    if (!haveLiving) return false;
    return Unsettled(verdict) || (livechar::Usable(verdict) && heldDead == 1);
}

}   // namespace watchpick
#endif

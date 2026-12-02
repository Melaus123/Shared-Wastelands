#ifndef SW_COMMON_SQUADLIVEKEEP_H
#define SW_COMMON_SQUADLIVEKEEP_H
/* T-1484 (owner 1894): THE GAME'S OWN KEEP RULE IN THE SQUAD HAND-OVER. Pure: no engine, no network - the offline suite tests every
   decision here.

   1. THE KEEP RULE. The 1 s squad pass (handoff.cpp SquadPassOne, the position road) hands a squad this game runs to another game once
      this game's engine would not keep the squad's STORED spot (ActivePlatoon +0xB4, EngineKeepsHere). The engine itself asks a second
      question before it puts a squad away (0x79BA60, F2068, Read): a squad whose member's LIVE position (the character's own position)
      is in an area it keeps stays awake - unless the squad is marked permanent (Platoon +0x115, the kept byte setPersistentSquad
      writes; 0x7EB9D0). A dead member's squad never moves its stored spot (the squad update averages members not dead, F2068), so a
      body carried away, or put down, is judged by the spot it died at (F2062). The mod asks that second question itself from its own
      reads - never by calling 0x79BA60, which changes squads.
      storedKeep: the stored spot's verdict - 1 kept here, 0 not, -1 unreadable. permanent: 1 the kept byte set, 0 clear, -1 unread.
      members[n]: each member this game runs, its live spot - kMemberKept, kMemberNot or kMemberUnread (its position or its area could
      not be read). *firstKept: the first kept member's index, -1 none.
        stored spot unreadable                      -> kSkipPass (the next pass decides - as before)
        stored spot kept                            -> kKeepStored (as before)
        permanent                                   -> kHandOver (the engine's permanent branch: the stored spot alone, as before)
        permanent unread                            -> kSkipPass
        any member's live spot kept                 -> kKeepMember (the squad stays - the engine keeps it awake)
        else any member unread                      -> kSkipPass (a squad is never handed over on a guess)
        else (no member kept, or no member at all)  -> kHandOver
      A kept member beats an unread one: one kept member is enough for the engine to keep the squad.

      permanent is the answer the game itself last got from 0x7EB9D0 - the mod's keep hook (store.cpp detour_isPersistent, recorded
      per squad; coop::StoreLastKeepAnswer) - when one is fresh, else the kept byte (review fold, MEDIUM 2: the hook answers 'kept' for
      more reasons than the byte, and 0x79BA60 asks the hook).

   1b. WHERE THE HAND-OVER IS OFFERED (review fold, MEDIUM 1). A squad handed over (the 1 s pass) or put away (the put-away offer) that
      is not permanent is offered by a member's LIVE spot when no member stands in its stored spot's area - a dead squad's stored spot is
      where it died (F2068), so the receiver is chosen where the bodies are. inArea[n]: each member's live spot - 1 in the stored spot's
      area, 0 elsewhere, -1 unread. Returns the first member read elsewhere (its spot decides), or -1 (the stored spot decides, as before):
        permanent (or unread)                       -> -1 (the stored spot alone, as the game's permanent branch - the old fault kept, F2068)
        any member in the stored spot's area        -> -1 (the stored spot is where the members are)
        else the first member read                  -> its index; none read (or no member) -> -1

   2. D1 (F2062): a body a carrier THIS game runs is carrying right now is left out of the squad pass (both roads). bodyCarried: the body's
      own being-carried byte (+0x3D4) read set (1), clear (0) or unreadable (-1). carrierFound: the carrier whose carry hand names the body
      was found here. carrierMine: this game runs that carrier. Only all three leave it out; anything else keeps today's roads. */

namespace squadlivekeep {

enum { kMemberUnread = -1, kMemberNot = 0, kMemberKept = 1 };
enum { kHandOver = 0, kKeepStored = 1, kKeepMember = 2, kSkipPass = 3 };

inline int KeepDecide(int storedKeep, int permanent, const int* members, int n, int* firstKept)
{
    if (firstKept != 0) *firstKept = -1;
    if (storedKeep < 0) return kSkipPass;
    if (storedKeep != 0) return kKeepStored;
    if (permanent == 1) return kHandOver;   /* known gap (review LOW 3): a permanent CORPSE squad is still handed over, and offered, by its stale stored spot (where it died) - kept as the game's own permanent branch */
    if (permanent != 0) return kSkipPass;
    int unread = 0;
    for (int i = 0; i < n && members != 0; ++i)
    {
        if (members[i] == kMemberKept) { if (firstKept != 0) *firstKept = i; return kKeepMember; }
        if (members[i] != kMemberNot) unread = 1;
    }
    return unread != 0 ? kSkipPass : kHandOver;
}

inline const char* KeepName(int verdict)
{
    switch (verdict)
    {
    case kHandOver:   return "handed over (no member's live spot is kept here)";
    case kKeepStored: return "kept (its stored spot is kept here)";
    case kKeepMember: return "kept (a member's live spot is kept here)";
    case kSkipPass:   return "not decided this pass (a read failed)";
    default:          return "unknown";
    }
}

inline int ReceiverSpotIndex(int permanent, const int* inArea, int n)
{
    if (permanent != 0) return -1;
    int first = -1;
    for (int i = 0; i < n && inArea != 0; ++i)
    {
        if (inArea[i] == 1) return -1;
        if (inArea[i] == 0 && first < 0) first = i;
    }
    return first;
}

inline int LeaveOutCarried(int bodyCarried, int carrierFound, int carrierMine)
{
    return (bodyCarried == 1 && carrierFound != 0 && carrierMine != 0) ? 1 : 0;
}

}   /* namespace squadlivekeep */

#endif

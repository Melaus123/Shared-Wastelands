/* src/common/removalreason.h - M7a3 (manager decision 2026-10-01 on T772): AN ENGINE UNLOAD IS NEVER SENT AS A DEATH.
 * The pure decision only: no engine memory, no Windows, no globals. The plugin (spawn.cpp NotifyDespawn, worldgen.cpp's destroy
 * detour) and the offline suite (coop-test) compile the same functions. C++03 (VS2010 v100).
 *
 * WHY. GameWorld::destroy 0x798F50 takes (object, justUnloaded, reason literal). The engine passes justUnloaded = FALSE on paths
 * that only put a character away - the squad walk 0x79BA60 ('wandered out of zone' / 'leader wandered out of zone',
 * build/decomp_79ba60.txt:146,157), ~ActivePlatoon 0x4FE4B0 ('platoon destructor', decomp_4fe4b0.txt:13-14), the corpse update
 * 0x5CC300 ('corpse unloaded', decomp_5cc300.txt:~99-101) - so T772's host sent 89 of them as deaths and the other game, which
 * still had the area loaded, deleted live characters. The REASON is read, not the flag alone:
 *   UNLOAD    - the reason's own test is "the zone is not loaded" (the character stays in the engine's world data);
 *   DEATH     - the character ends: eaten (decomp_64f8e0.txt:192), the corpse decayed (decomp_5cc300.txt:81), a squad member
 *               created and discarded before it ever stood in the world (decomp_582f80.txt:1430, decomp_79b620.txt:126);
 *               the plugin's own removal of a second living body of a named character (kDuplicateNamedRemoved, worldstate.cpp)
 *               is a DEATH too: that body ends for good and the other games remove their copies of it.
 *   AMBIGUOUS - every other reason, and an unknown one: a DEATH only when the engine's own Character::hasDied says dead.
 *
 * T-1262 (2026-11-06): ONE REASON IS READ BEFORE THE FLAG. The carrier's job 'feed corpse into machine' (1.0.65 0x140356740) ends by
 * making the carrier let go (0x5CD750) and removing the body with justUnloaded = TRUE and the reason 'incinerated or cooked'
 * (0x140356a76..a8a); the body and its inventory end for good. That reason is a FINAL end (kReasonFinal) whatever the flag: a DEATH
 * (DESPAWN to the other games), never "put away" - so the owner's own burn of its own body is a normal DESPAWN to the other games
 * (before, it was an UNLOAD and the body was offered for hand-over). For every other reason the flag still decides first: the only
 * other engine site that hard-codes it to 1 is 'ZoneMapContent::deactivate', a real unload.
 */
#ifndef COOP_COMMON_REMOVALREASON_H
#define COOP_COMMON_REMOVALREASON_H

namespace coopremoval {

enum { kReasonDeath = 0, kReasonUnload = 1, kReasonAmbiguous = 2, kReasonFinal = 3 };   /* kReasonFinal: T-1262 - an end under either flag */

/* the reason the plugin passes to GameWorld::destroy when it removes a second living body of a named character this game owns */
static const char* const kDuplicateNamedRemoved = "duplicate named character removed";
/* T-1262: the engine's reason when the carrier's job 'feed corpse into machine' burns the body (1.0.65 0x140356a76); the owner's game
   removes its own body with the same reason when another game's carrier burned its copy there (spawn.cpp BurnOwnBody) */
static const char* const kIncineratedOrCooked = "incinerated or cooked";

inline int ReasonIs(const char* r, const char* lit)
{
    if (r == 0 || lit == 0) return 0;
    for (int i = 0; ; ++i) { if (r[i] != lit[i]) return 0; if (lit[i] == 0) return 1; }
}

/* The engine's reason literal -> its class. A null reason is AMBIGUOUS. */
inline int EngineRemovalReasonClass(const char* r)
{
    if (r == 0) return kReasonAmbiguous;
    if (ReasonIs(r, kIncineratedOrCooked)) return kReasonFinal;   /* T-1262: read before anything else */
    if (ReasonIs(r, "corpse unloaded") || ReasonIs(r, "ZoneMapContent::deactivate") || ReasonIs(r, "delayedSpawningChecks")) return kReasonUnload;
    if (ReasonIs(r, "eaten") || ReasonIs(r, "corpse decayed") || ReasonIs(r, "createRandomSquad") || ReasonIs(r, "_putTheSpecialCharactersInNewSquads") || ReasonIs(r, kDuplicateNamedRemoved)) return kReasonDeath;
    return kReasonAmbiguous;
}

/* 1 = the peer is told UNLOAD (not a death), 0 = DESPAWN. T-1262: a FINAL reason is a DEATH whatever the flag; then justUnloaded
   (the engine's own flag) means UNLOAD; then the reason's class; an AMBIGUOUS reason is a DEATH only when deadState is 1
   (Character::hasDied read under SEH: 1 dead, 0 alive, -1 not read or faulted - not a confirmation). */
inline int RemovalIsUnload(int justUnloaded, int reasonClass, int deadState)
{
    if (reasonClass == kReasonFinal) return 0;   /* T-1262: the reason before the flag */
    if (justUnloaded != 0) return 1;
    if (reasonClass == kReasonUnload) return 1;
    if (reasonClass == kReasonDeath) return 0;
    return deadState == 1 ? 0 : 1;
}

/* T-1262: 1 = the engine burned the body in a corpse furnace ('incinerated or cooked'), 0 = any other reason or none. */
inline int RemovalIsBurn(const char* r) { return EngineRemovalReasonClass(r) == kReasonFinal ? 1 : 0; }

/* 1 = the removal ends the BODY itself for good: it rotted away ('corpse decayed'), was eaten up ('eaten') or was burned ('incinerated or
   cooked'). 0 = every other removal: the body, or the person, is only put away or removed for a reason of its own. */
inline int RemovalEndsBody(const char* r)
{
    return (ReasonIs(r, "corpse decayed") || ReasonIs(r, "eaten") || ReasonIs(r, kIncineratedOrCooked)) ? 1 : 0;
}

/* 1 = A DEAD PERSON'S BODY IS OVER, SO HIS SQUAD'S LIST MAY LET HIM GO (store.cpp StoreDeadBodyEnded: his uid goes on the squad's gone list, as
   a death seen live puts it there). Without it a person whose death this game did not see - he was dead already when his squad was loaded or
   taken over - stays listed with no body for good, and the world server sends the whole squad back after each of its writes.
   Only when all of these hold: the removal ends the body (RemovalEndsBody; the engine's unload flag only with the burn, which always sets
   it), Character::hasDied reads dead at that moment (deadState 1; a person eaten alive, 0, and an unread one, -1, stay listed), this game
   runs the person (a copy's end is its runner's to report), he is no player's character, and no other game runs the squad
   (asked for a body named by his handle; a person whose uid this game owns is its own to report, whoever writes the squad).
   The engine's removals of a character, one by one:
     'corpse decayed', 'eaten', 'incinerated or cooked'         the body ends: yes, when dead;
     'corpse unloaded'                                          a corpse in an area put to sleep: its squad's record keeps the body: no;
     'ZoneMapContent::deactivate', 'delayedSpawningChecks'      an area put to sleep, a spawn put off: the person stays: no;
     'wandered out of zone', 'leader wandered out of zone'      the squad walk; its deleted people have their own road (RemovalIsWanderGone): no;
     'platoon destructor'                                       a whole squad put away, its corpses with it: no;
     'createRandomSquad', '_putTheSpecialCharactersInNewSquads' never stood in the world: no;
     'duplicate named character removed'                        a second body; the person lives on: no;
     any other reason, or none                                  not known to end the body: no. */
inline int DeadBodyGone(const char* reason, int justUnloaded, int deadState, int runsPerson, int playersPerson, int otherRunsSquad)
{
    if (RemovalEndsBody(reason) == 0 || deadState != 1) return 0;
    if (justUnloaded != 0 && RemovalIsBurn(reason) == 0) return 0;
    return (runsPerson != 0 && playersPerson == 0 && otherRunsSquad == 0) ? 1 : 0;
}

/* The squad walk 0x79BA60's two reasons for a member it DELETES (decomp_79ba60.txt:146,157): the walk skips the removal for a squad the
   game keeps (:120-121), and for one it does not keep it ends the body for good - GameWorld::destroy 0x798F50 erases the handle from its
   per-type list (0x2ACC00) and puts the body on the free list; no world data keeps the person. While people of his squad stay awake here,
   such a person is settled GONE, as single player loses him - never held with his squad, never offered (handoff.cpp RelGoneSplit /
   RelGoneOffThread); a whole squad deleted keeps the put-away road. */
static const char* const kWanderedOutOfZone = "wandered out of zone";
static const char* const kLeaderWanderedOutOfZone = "leader wandered out of zone";

/* 1 = the engine deleted the person for wandering out of zone: its own flag says not unloaded (justUnloaded 0) and the reason is one of the
   squad walk's two; 0 = any other removal (the flag set, another reason, or none). The class and RemovalIsUnload above are unchanged: the
   other games are still told UNLOAD for it, not a death. */
inline int RemovalIsWanderGone(int justUnloaded, const char* r)
{
    if (justUnloaded != 0) return 0;
    return (ReasonIs(r, kWanderedOutOfZone) || ReasonIs(r, kLeaderWanderedOutOfZone)) ? 1 : 0;
}

}   /* namespace coopremoval */

#endif

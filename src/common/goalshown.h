/* goalshown.h - THE GOAL LINE OF A CHARACTER ANOTHER GAME RUNS: what the 'Goal:' line of the character panel is made from. Pure: no
 * engine types; the plugin (playerfaction.cpp GoalTextPanel, replicate.cpp TaskDataOfType) and the offline suite
 * (src/coop-test/suite_part8.cpp t_t1113_goal_rule) compile this.
 *
 * WHY IT EXISTS: the panel asks the engine's goal text routine, which reads the character's own task system. A copy decides nothing, so
 * its task system holds no goal ("Aimless") while the character works, guards or sleeps in the game that runs it. That game's INTENT
 * message names the goal's task type; the engine's own row of that type has the words, in this game's language.
 *
 * THE TASK TYPES: the engine's TaskType runs from 0 (no task) to 290 and 253 of the numbers have a row, the same ones in Kenshi 1.0.65
 * and 1.0.68. The engine's row lookup ADDS an empty row for a number that has none, to a table its AI threads read, and the number
 * comes from another game: only a number with a row may be looked up.
 */
#ifndef SW_GOALSHOWN_H
#define SW_GOALSHOWN_H

namespace goalshown {

const int kTaskTypeEnd = 291;   /* one past the last TaskType */

/* true = the engine has a row for this task type */
inline bool TaskTypeHasRow(int type)
{
    static const int kNoRow[] = { 0, 9, 10, 11, 18, 23, 27, 33, 46, 48, 49, 50, 54, 56, 63, 66, 70, 109, 111, 117, 120, 126, 145, 151, 154, 160,
                                  178, 179, 191, 193, 205, 206, 229, 251, 252, 265, 267, 271 };
    if (type <= 0 || type >= kTaskTypeEnd) return false;
    for (int i = 0; i < (int)(sizeof(kNoRow) / sizeof(kNoRow[0])); ++i) if (kNoRow[i] == type) return false;
    return true;
}

enum
{
    kShowOwn = 0,    /* the engine's own answer for this character's own task system */
    kShowNone = 1,   /* the engine's word for a character with no goal */
    kShowType = 2    /* the words of the received task type's row */
};

/* What the goal text routine answers. inBuild: a character panel is being built; sameCharacter: the routine is asked for the task
   system of the character that panel is of; isCopy: another game runs the character; received: that game has named a goal since this
   copy was made; type: the task type it named last (0 = it has no goal). */
inline int Decide(bool inBuild, bool sameCharacter, bool isCopy, bool received, int type)
{
    if (!inBuild || !sameCharacter || !isCopy || !received) return kShowOwn;
    if (type == 0) return kShowNone;
    return TaskTypeHasRow(type) ? kShowType : kShowOwn;
}

}   /* namespace goalshown */

#endif

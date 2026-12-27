/* src/common/freshserial.h - the serial of a new handle: 0 is drawn again.
 *
 * ONE RULE, the one twinsquad.h keeps: nothing in here reads engine memory, reads a global or calls the operating system.
 * A pure function of its arguments, so the offline suite drives every branch.
 *
 * WHY.  The engine names every new person, building and item, and every squad, map zone and town, by a handle whose serial is
 * rand() / 32768 times 4e9, cut to a whole number, with no check for 0. One draw in 32768 is 0, and 0 means "nobody" everywhere:
 * such a person's number is not stored in his squad's record and he is never announced to the other games. The rule is applied
 * to the drawn value before the engine makes the serial of it, so every other draw stays exactly as the engine drew it.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for, no lambdas.
 */
#ifndef FRESHSERIAL_H_INCLUDED
#define FRESHSERIAL_H_INCLUDED

#include <cstdlib>
#include <string>

namespace freshserial {

typedef float (*DrawFn)();   /* the engine's own draw: rand() / 32768, 0 up to but not 1 */

const int   kMaxAgain = 16;                 /* draws after a 0 before the smallest value is given */
const float kSmallest = 1.0f / 32768.0f;    /* the smallest value the engine's draw gives that is not 0 */
const float kFactor = 4.0e9f;
const int   kStageMax = 40;                 /* the most 0 draws `sbstage zeroserial next` takes */

/* the serial the engine makes of a drawn value */
inline unsigned int SerialOf(float v) { const float s = v * kFactor; return (unsigned int)(long long)s; }

/* the value handed to the engine for a drawn value: the value itself unless its serial is 0, else the next draw whose serial is not.
   *again = the draws made here (0 = none) */
inline float Settle(DrawFn draw, float first, int* again)
{
    float v = first;
    *again = 0;
    while (SerialOf(v) == 0 && *again < kMaxAgain) { v = draw(); ++*again; }
    return SerialOf(v) == 0 ? kSmallest : v;
}

/* TEST-ONLY `sbstage zeroserial ...`: the words after zeroserial. `next <n>` (0..kStageMax): *count = n, *rule = -1; `rule on|off`:
   *rule = 1 / 0, *count = -1. false = anything else (nothing written) */
inline bool ParseStage(const std::string& word, const std::string& value, const std::string& more, int* count, int* rule)
{
    if (!count || !rule || !more.empty() || value.empty()) return false;
    if (word == "rule")
    {
        if (value != "on" && value != "off") return false;
        *rule = value == "on" ? 1 : 0; *count = -1;
        return true;
    }
    if (word != "next" || value.size() > 2 || value.find_first_not_of("0123456789") != std::string::npos) return false;
    const int n = std::atoi(value.c_str());
    if (n > kStageMax) return false;
    *count = n; *rule = -1;
    return true;
}

}   /* namespace freshserial */

#endif

/* src/common/tickage.h - HOW LONG AGO A TICK-CLOCK STAMP WAS, AND NOTHING ELSE.
 *
 * A pass reads the tick clock (GetTickCount, ms) once and hands that reading down; work later in the same pass
 * can stamp a fresh reading, which is then LATER than the clock it is compared with. The plain unsigned
 * difference of such a pair wraps to about 4.29e9 ms and reads as very old, so a wait just begun would read as
 * over. TickAge treats a stamp up to kTickAheadMaxMs later than the clock as 0 ms old; every other stamp is as old
 * as the plain difference, so a stamp days old still reads as old on a PC that has run for weeks (a stamp of 0, never
 * set, too - except in the last kTickAheadMaxMs before the clock wraps, so callers guard unset stamps themselves), and
 * the clock's wrap at 0xFFFFFFFF (49.7 days) is crossed correctly.
 *
 * Pure: no globals, no operating-system call, no engine header. C++03.
 */
#ifndef SW_COMMON_TICKAGE_H
#define SW_COMMON_TICKAGE_H

namespace tickage {

/* how far a stamp can be later than the clock it is compared with and still be read as just made (a pass lasts
   milliseconds; this leaves a wide margin) */
const unsigned int kTickAheadMaxMs = 600000u;

/* ms from stamp to now on the tick clock; 0 when stamp is later than now by up to kTickAheadMaxMs */
inline unsigned int TickAge(unsigned int now, unsigned int stamp)
{
    const unsigned int ahead = stamp - now;
    if (ahead <= kTickAheadMaxMs) return 0u;
    return now - stamp;
}

}   /* namespace tickage */

#endif

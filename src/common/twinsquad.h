/* src/common/twinsquad.h - T-1575 TEST-ONLY lever `twinsquad nearest`: the "twins made" decision.
 *
 * ONE RULE, the one copysquadid.h keeps: nothing in here reads engine memory, reads a global or calls the operating system,
 * and it includes only <string>.  A pure function of its arguments, so the offline suite drives every branch.
 *
 * WHY.  F2495 / F2502: two people of one squad file who share an engine serial and type but differ in index ("twins") break
 * the identity the mod builds from serial and type alone.  The lever moves two people into a squad whose members already hold
 * their old indices, seeding the runtime's rand the same way before each move, so that both draw the same fresh serial.  These
 * functions judge, from the handles read before and after, whether twins were made and, if not, why.
 *
 * F2509 (Read, 1.0.68): the squad add-person routine 0x797240 draws a fresh serial only when the person is still listed in
 * another squad at the add (person+0x658 set and not the target); a setFaction move removes first, so it always keeps the serial
 * (T3373: NO TWINS).  The lever therefore calls the target squad's own add while the mover is still listed in its source.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for, no lambdas.
 */
#ifndef TWINSQUAD_H_INCLUDED
#define TWINSQUAD_H_INCLUDED

#include <string>

namespace twinsquad {

/* the engine seed whose next rand() value gives the serial T3357's twins shared (F2502: 25693 -> 3136352512) */
const unsigned int kTwinSeed = 0x645DB95Cu;

/* the serial kTwinSeed's next rand() gives at the fresh-serial step (F2502: rand 25693 -> 3136352512) */
const unsigned int kTwinSerial = 3136352512u;

/* F2509: the add draws a fresh serial only when the person is listed in a squad (person+0x658) and that squad is not the target */
inline bool AddDrawsFresh(const void* listedIn, const void* target)
{
    return listedIn != 0 && listedIn != target;
}

/* twins made by the lever: both movers drew the seeded serial (each new serial is kTwinSerial and differs from its old one),
   one type, two indices */
inline bool TwinsMade(unsigned int oldSerialA, unsigned int serialA, unsigned int typeA, unsigned int indexA,
                      unsigned int oldSerialB, unsigned int serialB, unsigned int typeB, unsigned int indexB)
{
    return serialA == kTwinSerial && serialB == kTwinSerial && oldSerialA != serialA && oldSerialB != serialB
        && typeA == typeB && indexA != indexB;
}

/* a mover kept its old handle when its serial and type did not change (the add-person routine's keep step) */
inline bool KeptHandle(unsigned int oldSerial, unsigned int oldType, unsigned int newSerial, unsigned int newType)
{
    return oldSerial == newSerial && oldType == newType;
}

/* is `index` among the n indices the target squad's members hold */
inline bool IndexTaken(unsigned int index, const unsigned int* taken, int n)
{
    for (int i = 0; i < n; ++i) if (taken[i] == index) return true;
    return false;
}

/* the reason text of a NO TWINS line: VACUOUS-SERIAL first when an old serial already was kTwinSerial (a kept serial would look
   drawn), then whether each mover kept its serial, then the first thing that failed */
inline std::string NoTwinsReason(unsigned int oldSerial1, unsigned int serial1, unsigned int oldSerial2, unsigned int serial2,
                                 bool sameType, bool sameIndex)
{
    std::string r;
    if (oldSerial1 == kTwinSerial || oldSerial2 == kTwinSerial) r = "VACUOUS-SERIAL (an old serial already was 3136352512); ";
    r += std::string("mover1 ") + (oldSerial1 == serial1 ? "kept its serial" : "drew a fresh serial")
       + ", mover2 " + (oldSerial2 == serial2 ? "kept its serial" : "drew a fresh serial");
    if (serial1 != kTwinSerial || serial2 != kTwinSerial) r += "; a new serial is not 3136352512";
    else if (oldSerial1 == serial1 || oldSerial2 == serial2) r += "; a serial did not change";
    else if (!sameType) r += "; the types differ";
    else if (sameIndex) r += "; the indices are the same";
    return r;
}

} // namespace twinsquad

#endif

/* src/common/modversion.h - THE MOD'S VERSION, in one place.
 * A version is major.minor.patch; the owner picks which number goes up for each release, and the first reaches 1 when the mod
 * leaves testing. It is shown in the first line of every game and world-server log, in every bug report and
 * on the title screen. The Steam Workshop upload tool takes a whole number: major x 10000 + minor x 100 + patch (0.3.0 -> 300), so
 * the number always goes up and reads back as the version. The game-to-game and world-server protocol numbers are separate: they say
 * which builds can play together. C++03 (VS2010 v100). */
#ifndef MODVERSION_H
#define MODVERSION_H

namespace modversion {

const int kMajor = 0;
const int kMinor = 5;
const int kPatch = 0;
const char* const kName = "0.5.0";   /* kMajor.kMinor.kPatch as text */

/* The Workshop upload tool's number for this version. */
inline int UploadNumber() { return kMajor * 10000 + kMinor * 100 + kPatch; }

/* T-1578 (owner decisions 2095 / 2099): A VERSION AS ONE WORD, for the world server's version refusal (storelink.h kRefuseModVersion carries
   the world's and the game's in its two number words). Ten bits each - major << 20 | minor << 10 | patch - so every part reads back
   whole; a part above 1023 is cut to 1023. 0 is never a real version's word unless the version is 0.0.0. */
inline unsigned Pack(unsigned major, unsigned minor, unsigned patch)
{
    if (major > 1023u) major = 1023u;
    if (minor > 1023u) minor = 1023u;
    if (patch > 1023u) patch = 1023u;
    return (major << 20) | (minor << 10) | patch;
}
inline unsigned Packed() { return Pack((unsigned)kMajor, (unsigned)kMinor, (unsigned)kPatch); }
inline unsigned PackedMajor(unsigned v) { return (v >> 20) & 1023u; }
inline unsigned PackedMinor(unsigned v) { return (v >> 10) & 1023u; }
inline unsigned PackedPatch(unsigned v) { return v & 1023u; }

}   // namespace modversion

#endif

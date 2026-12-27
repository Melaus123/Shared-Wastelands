/* src/common/woundlist.h - A CHARACTER'S OPEN WOUNDS, AS THE ENGINE KEEPS THEM.
 *
 * MedicalSystem holds a list of pointers, one per open wound; each wound says how much it still bleeds. The engine's own medical step
 * (bloodlossUpdate 0x6456B0) takes a wound whose amount is not above 0 off the list and frees it, so a wound is ended here by setting that
 * amount to 0 - never by touching the list. combat.cpp ends the one wound a look-only hit added; medical.cpp every wound of a character
 * with god mode. The callers guard the reads (SEH). C++03, no header.
 */
#ifndef KMP_COMMON_WOUNDLIST_H
#define KMP_COMMON_WOUNDLIST_H

namespace woundlist {

const unsigned kList = 0x178, kCount = 0x180;      /* MedicalSystem: the wounds (an array of pointers) and how many */
const unsigned kAmount = 0x14, kBolt = 0x28;       /* one wound: how much it still bleeds; the bolt that made it */
const long long kMost = 4096;                      /* a count above this is no wound list */

inline long long Count(const void* med) { return *(const long long*)((const char*)med + kCount); }

/* the wound at place i, or 0 when `ok` refuses the list or the wound */
template <class P>
inline char* At(void* med, long long i, P ok)
{
    char* const* const list = *(char* const* const*)((char*)med + kList);
    return (ok(list) && ok(list[i])) ? list[i] : 0;
}

inline void Stop(char* wound) { *(float*)(wound + kAmount) = 0.0f; }

/* every open wound stops bleeding; how many did */
template <class P>
inline int StopAll(void* med, P ok)
{
    const long long n = Count(med);
    if (n <= 0 || n > kMost) return 0;
    int stopped = 0;
    for (long long i = 0; i < n; ++i)
    {
        char* const w = At(med, i, ok);
        if (w == 0 || !(*(const float*)(w + kAmount) > 0.0f)) continue;
        Stop(w);
        ++stopped;
    }
    return stopped;
}

}   /* namespace woundlist */

#endif

/* src/common/godhold.h - GOD MODE: NO HEALTH VALUE EVER GETS WORSE.
 *
 * medical.cpp GodMedicalStep reads a character's blood and body parts before and after the engine's medical step and puts back what got
 * worse: blood or a part's flesh that fell, stun damage that rose. What got better stays. The bandage is not put back: the engine turns it
 * into flesh, so a lower bandage beside a higher flesh is healing; when the flesh fell all the same, it gets back what it had and what the
 * bandage gave. Pure: no engine memory, no header. C++03.
 */
#ifndef KMP_COMMON_GODHOLD_H
#define KMP_COMMON_GODHOLD_H

namespace godhold {

const int kParts = 32;   /* as partorder.h kMaxParts */

struct Part
{
    const void* part;    /* the engine's part.. */
    const void* limb;    /* ..the robotic limb on it (0 = its own).. */
    float base;          /* ..and its maximum when whole: another limb or maximum is another body part, never compared */
    float full;          /* its maximum now; no part is put back above it */
    float flesh, stun, bandage;
};
struct Body
{
    int n;               /* parts read; -1 = the body was not read (or is dead): nothing is put back */
    float blood;
    int shock;           /* the engine's blood-loss latch, set when the blood crosses 0 */
    Part part[kParts];
};

inline bool SamePart(const Part& a, const Part& b) { return a.part != 0 && a.part == b.part && a.limb == b.limb && a.base == b.base; }

/* *now is made no worse than `was`; 1 = it was worse */
inline int HoldPart(const Part& was, Part* now)
{
    if (!SamePart(was, *now)) return 0;
    int held = 0;
    if (now->flesh < was.flesh)
    {
        float to = was.flesh + (now->bandage < was.bandage ? was.bandage - now->bandage : 0.0f);
        if (to > now->full) to = now->full;
        if (to > now->flesh) { now->flesh = to; held = 1; }
    }
    if (now->stun > was.stun) { now->stun = was.stun; held = 1; }
    return held;
}

/* the whole body; how many of its values (the blood, each part) were put back */
inline int HoldBody(const Body& was, Body* now)
{
    if (was.n < 0 || now->n < 0) return 0;
    int held = 0;
    if (now->blood < was.blood) { now->blood = was.blood; ++held; }
    if (was.shock == 0 && now->shock != 0) { now->shock = 0; ++held; }
    for (int i = 0; i < now->n && i < was.n; ++i) held += HoldPart(was.part[i], &now->part[i]);
    return held;
}

}   /* namespace godhold */

#endif

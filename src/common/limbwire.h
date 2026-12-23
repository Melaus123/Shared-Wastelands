/* src/common/limbwire.h - THE LIMB BLOCK OF MSG_STATE: each character's four limbs as its owner's game sees them.
 *
 *   limbVer u8 (= kLimbBlockVer) | state[4] u8 | for each limb whose state is kLimbReplaced: sidLen u8 | sid bytes | quality f32
 *                                                                                                       | level i32 (version 2)
 *
 * Limb order is the engine's RobotLimbs::Limb: 0 left arm, 1 right arm, 2 left leg, 3 right leg. A state is the engine's
 * LimbState as RobotLimbs keeps it (+0x10, int[4]): 0 whole, 1 stump, 2 a robotic limb fitted, 3 crushed. For a fitted
 * limb the block names the limb item (its base sid, at most kLimbSidMax bytes, no NUL on the wire; 0 bytes = the owner
 * could not read it), the item's quality (Item +0x11C) and its level (the engine's getLevel; the engine builds a limb's
 * grade and stat effects from the level its item record holds when the item is made). Version 1 blocks (no level) still
 * read, with each level -1 = unknown. A fitted limb's damage is NOT here: while fitted it lives in
 * that limb's health part (flesh / stunDamage / limbWear / maxHealthBase), which every STATE already carries.
 *
 * Built and parsed here only, so the offline suite (src/coop-test/test_main.cpp) hits the same bytes net/session.cpp
 * sends and reads. PlanLimb is the copy's decision per limb, also tested offline.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#pragma once

#include <cstring>
#include <sstream>
#include <string>
#include <vector>
#include "gameid.h"   /* kLimbSidMax */

namespace cooplimb {

const unsigned int  kLimbCount    = 4;
const unsigned char kLimbOriginal = 0;   /* LimbState LIMB_ORIGINAL */
const unsigned char kLimbStump    = 1;   /* LIMB_STUMP */
const unsigned char kLimbReplaced = 2;   /* LIMB_REPLACED - a robotic limb is fitted */
const unsigned char kLimbCrushed  = 3;   /* LIMB_CRUSHED */
const unsigned char kLimbBlockVer  = 2;   /* the first byte of the block this build writes */
const unsigned char kLimbBlockVer1 = 1;   /* the older block, without levels: still read; any other value reads as no block */
const unsigned int  kLimbSidMax   = gameid::kGameIdMax;   /* a limb item's id: all its u8 length carries */
const int           kLimbLevelMax = 100000;   /* a level outside 0..this from the wire reads as -1 (unknown) */

/* true = a level the copy may build with: 0..kLimbLevelMax. -1 means unknown. */
inline bool LimbLevelPlausible(int level) { return level >= 0 && level <= kLimbLevelMax; }

struct LimbsWire
{
    unsigned char state[kLimbCount];
    char          sid[kLimbCount][kLimbSidMax + 1];   /* NUL-terminated; meaningful for kLimbReplaced only */
    float         quality[kLimbCount];
    int           level[kLimbCount];   /* -1 = unknown (a version 1 block, or the owner could not read it) */
};

inline void LimbsClear(LimbsWire* w)
{
    if (w == 0) return;
    for (unsigned int i = 0; i < kLimbCount; ++i) { w->state[i] = kLimbOriginal; w->sid[i][0] = 0; w->quality[i] = 0.0f; w->level[i] = -1; }
}

inline size_t LimbSidLen(const char* s)
{
    size_t n = 0;
    if (s == 0) return 0;
    while (n < kLimbSidMax && s[n] != 0) ++n;
    return n;
}

/* Copies `s` whole into limb i's sid. T-1579: a sid over kLimbSidMax is refused, never cut - limb i's sid is left empty and false
   is returned. */
inline bool LimbSetSid(LimbsWire* w, unsigned int i, const char* s)
{
    if (w == 0 || i >= kLimbCount) return false;
    const size_t n = LimbSidLen(s);
    if (n == kLimbSidMax && s[n] != 0) { w->sid[i][0] = 0; return false; }
    if (n > 0) std::memcpy(w->sid[i], s, n);
    w->sid[i][n] = 0;
    return true;
}

inline bool LimbsEqual(const LimbsWire& a, const LimbsWire& b)
{
    for (unsigned int i = 0; i < kLimbCount; ++i)
    {
        if (a.state[i] != b.state[i]) return false;
        if (a.state[i] == kLimbReplaced
            && (std::strcmp(a.sid[i], b.sid[i]) != 0 || a.quality[i] != b.quality[i] || a.level[i] != b.level[i])) return false;
    }
    return true;
}

/* Appends the block. A state above kLimbCrushed is written as kLimbOriginal (never a byte the decoder refuses). */
inline void EncodeLimbs(std::vector<char>* b, const LimbsWire& w)
{
    if (b == 0) return;
    b->push_back((char)kLimbBlockVer);
    for (unsigned int i = 0; i < kLimbCount; ++i) b->push_back((char)(w.state[i] <= kLimbCrushed ? w.state[i] : kLimbOriginal));
    for (unsigned int i = 0; i < kLimbCount; ++i)
    {
        if (w.state[i] != kLimbReplaced) continue;
        const size_t n = LimbSidLen(w.sid[i]);
        const size_t at = b->size();
        b->resize(at + 1 + n + 4 + 4);
        (*b)[at] = (char)(unsigned char)n;
        if (n > 0) std::memcpy(&(*b)[at + 1], w.sid[i], n);
        std::memcpy(&(*b)[at + 1 + n], &w.quality[i], 4);
        const int lv = LimbLevelPlausible(w.level[i]) ? w.level[i] : -1;
        std::memcpy(&(*b)[at + 1 + n + 4], &lv, 4);
    }
}

/* Reads the block at p[at], version 2 or version 1 (each level then -1). true = *w holds it and *end (when given) is the
   first byte after it; false = no block (a payload that ends before it, another version byte, a state above kLimbCrushed, a
   sid over kLimbSidMax or a cut block) and *w is cleared. A level outside 0..kLimbLevelMax reads as -1. Every test is
   `size - off < n` with `off` already bounded by `size`, so a hostile length cannot wrap. */
inline bool DecodeLimbs(const char* p, size_t size, size_t at, LimbsWire* w, size_t* end)
{
    if (w == 0) return false;
    LimbsClear(w);
    if (p == 0 || at > size || size - at < 1 + kLimbCount) return false;
    const unsigned char ver = (unsigned char)p[at];
    if (ver != kLimbBlockVer && ver != kLimbBlockVer1) return false;
    const size_t lvBytes = (ver == kLimbBlockVer) ? 4 : 0;
    size_t q = at + 1;
    LimbsWire r;
    LimbsClear(&r);
    for (unsigned int i = 0; i < kLimbCount; ++i)
    {
        const unsigned char s = (unsigned char)p[q + i];
        if (s > kLimbCrushed) return false;
        r.state[i] = s;
    }
    q += kLimbCount;
    for (unsigned int i = 0; i < kLimbCount; ++i)
    {
        if (r.state[i] != kLimbReplaced) continue;
        if (size - q < 1) return false;
        const size_t n = (unsigned char)p[q];
        if (n > kLimbSidMax || size - q - 1 < n + 4 + lvBytes) return false;
        if (n > 0) std::memcpy(r.sid[i], p + q + 1, n);
        r.sid[i][n] = 0;
        std::memcpy(&r.quality[i], p + q + 1 + n, 4);
        { unsigned int qb = 0; std::memcpy(&qb, &r.quality[i], 4); if ((qb & 0x7F800000u) == 0x7F800000u) r.quality[i] = -1.0f; }   /* a NaN or infinite quality is unreadable (-1): never a refit target */
        if (lvBytes != 0)
        {
            int lv = -1;
            std::memcpy(&lv, p + q + 1 + n + 4, 4);
            r.level[i] = LimbLevelPlausible(lv) ? lv : -1;
        }
        q += 1 + n + 4 + lvBytes;
    }
    *w = r;
    if (end != 0) *end = q;
    return true;
}

/* What the copy's game does to one limb, from its own limb and its owner's. */
const int kLimbStepNone          = 0;   /* already the same */
const int kLimbStepAmputate      = 1;   /* whole (or crushed) here, a stump on the owner: MedicalSystem::amputate, no severed item */
const int kLimbStepUnfit         = 2;   /* a robotic limb here, a stump on the owner: setRobotLimbItem(limb, 0), the old item destroyed */
const int kLimbStepFit           = 3;   /* the owner has a robotic limb fitted, none here: make the item, setRobotLimbItem(limb, item) */
const int kLimbStepRefit         = 4;   /* both fitted, different items: unfit then fit */
const int kLimbStepCannotRegrow  = 5;   /* whole on the owner, a robotic limb here: no road from a fitted limb straight to flesh - left, counted */
const int kLimbStepNoCrushRoad   = 6;   /* crushed on the owner: the engine's crushLimb is an empty function - left, counted */
const int kLimbStepUnnamed       = 7;   /* fitted on the owner, but its item has no name on the wire - left, counted */
const int kLimbStepRegrow        = 8;   /* whole on the owner, a stump or crushed here: RobotLimbs::setLimb(limb, whole, no item) - the
                                           call an admin's /restore makes on the owner (clothing.cpp LimbRegrowCall) */

inline int PlanLimb(unsigned char copyState, const char* copySid, unsigned char ownerState, const char* ownerSid)
{
    const bool ownerNamed = ownerSid != 0 && ownerSid[0] != 0;
    if (ownerState > kLimbCrushed) return kLimbStepNone;
    if (copyState == ownerState)
    {
        if (ownerState != kLimbReplaced || !ownerNamed) return kLimbStepNone;
        if (copySid != 0 && std::strcmp(copySid, ownerSid) == 0) return kLimbStepNone;
        return kLimbStepRefit;
    }
    if (ownerState == kLimbOriginal) return (copyState == kLimbReplaced) ? kLimbStepCannotRegrow : kLimbStepRegrow;
    if (ownerState == kLimbCrushed) return kLimbStepNoCrushRoad;
    if (ownerState == kLimbStump) return (copyState == kLimbReplaced) ? kLimbStepUnfit : kLimbStepAmputate;
    /* ownerState == kLimbReplaced */
    if (!ownerNamed) return kLimbStepUnnamed;
    return (copyState == kLimbReplaced) ? kLimbStepRefit : kLimbStepFit;
}

/* T-1205 review fold 8: STATE carries no sequence number, so an older STATE that arrives late can say "whole" about a limb its owner
   has lost since - and a copy would grow it back. A copy grows a limb back (kLimbStepRegrow) only when the owner said whole for it in
   two STATEs in a row: bit (1 << limb) of the answer. prevKnown false = no earlier STATE recorded for the character: none is sure. */
inline unsigned int LimbRegrowSure(bool prevKnown, const unsigned char prev[kLimbCount], const unsigned char now[kLimbCount])
{
    unsigned int m = 0;
    if (!prevKnown || prev == 0 || now == 0) return 0;
    for (unsigned int i = 0; i < kLimbCount; ++i) if (prev[i] == kLimbOriginal && now[i] == kLimbOriginal) m |= 1u << i;
    return m;
}

/* A same-item quality difference worth a refit: both qualities read (a number, 0 or more, under 100000) and more than
   0.001 apart. An unreadable quality on either side is no difference - the plan never refits on a guess. */
inline bool LimbQualityDiffers(float copyQuality, float ownerQuality)
{
    if (!(copyQuality == copyQuality) || copyQuality < 0.0f || copyQuality >= 100000.0f) return false;
    if (!(ownerQuality == ownerQuality) || ownerQuality < 0.0f || ownerQuality >= 100000.0f) return false;
    const float d = copyQuality - ownerQuality;
    return d > 0.001f || d < -0.001f;
}

/* PlanLimb, and a refit when both sides have the same named robotic limb fitted at different qualities (the copy's item is
   remade with the owner's quality). */
inline int PlanLimbQ(unsigned char copyState, const char* copySid, float copyQuality,
                     unsigned char ownerState, const char* ownerSid, float ownerQuality)
{
    const int step = PlanLimb(copyState, copySid, ownerState, ownerSid);
    if (step == kLimbStepNone && copyState == kLimbReplaced && ownerState == kLimbReplaced
        && ownerSid != 0 && ownerSid[0] != 0 && LimbQualityDiffers(copyQuality, ownerQuality))
        return kLimbStepRefit;
    return step;
}

/* A same-item level difference worth a refit: both levels known (0..kLimbLevelMax) and different. An unknown level on
   either side (-1: a version 1 owner, or a level that could not be read) is no difference. */
inline bool LimbLevelDiffers(int copyLevel, int ownerLevel)
{
    return LimbLevelPlausible(copyLevel) && LimbLevelPlausible(ownerLevel) && copyLevel != ownerLevel;
}

/* PlanLimbQ, and a refit when both sides have the same named robotic limb fitted at different levels (the copy's item is
   remade at the owner's level). */
inline int PlanLimbQL(unsigned char copyState, const char* copySid, float copyQuality, int copyLevel,
                      unsigned char ownerState, const char* ownerSid, float ownerQuality, int ownerLevel)
{
    const int step = PlanLimbQ(copyState, copySid, copyQuality, ownerState, ownerSid, ownerQuality);
    if (step == kLimbStepNone && copyState == kLimbReplaced && ownerState == kLimbReplaced
        && ownerSid != 0 && ownerSid[0] != 0 && LimbLevelDiffers(copyLevel, ownerLevel))
        return kLimbStepRefit;
    return step;
}

/* true = an RTTI type name (".?AV<Class>@@") names the engine's robotic limb item class. */
inline bool LimbIsRobotItemClass(const char* rttiName)
{
    return rttiName != 0 && std::strstr(rttiName, "RobotLimbItem") != 0;
}

/* The limbtest lever's arguments: `cut <uid> <limb 0-3>`, `fit <uid> <limb 0-3> <sid> [level=<n>]`, `show <uid>`. Anything
   else, a uid of 0, a limb out of range, a sid longer than kLimbSidMax or starting "level=", a level that is not 0..kLimbTestLevelMax
   in plain digits, or a trailing word is kLimbTestBad. level: fit's n, or -1 when level= is not given (the item is then made at the
   engine's default level, as the copy's limbs are made today). */
const int kLimbTestBad  = 0;
const int kLimbTestCut  = 1;
const int kLimbTestFit  = 2;
const int kLimbTestShow = 3;
const int kLimbTestLevelMax = 1000;

/* true = w is "level=<n>" with n plain digits, 0..kLimbTestLevelMax; *out = n. */
inline bool LimbTestLevelArg(const std::string& w, int* out)
{
    if (w.size() < 7 || w.compare(0, 6, "level=") != 0) return false;
    int n = 0;
    for (size_t k = 6; k < w.size(); ++k)
    {
        if (w[k] < '0' || w[k] > '9') return false;
        n = n * 10 + (w[k] - '0');
        if (n > kLimbTestLevelMax) return false;
    }
    *out = n;
    return true;
}

inline int LimbTestParse(const std::string& args, unsigned int* uid, int* limb, std::string* sid, int* level = 0)
{
    std::istringstream is(args);
    std::string what, extra, s;
    unsigned int u = 0;
    int l = -1, lv = -1;
    if (!(is >> what >> u) || u == 0) return kLimbTestBad;
    if (what == "show")
    {
        if (is >> extra) return kLimbTestBad;
        if (uid != 0) *uid = u;
        return kLimbTestShow;
    }
    if (what != "cut" && what != "fit") return kLimbTestBad;
    if (!(is >> l) || l < 0 || l >= (int)kLimbCount) return kLimbTestBad;
    if (what == "fit" && (!(is >> s) || s.empty() || s.size() > kLimbSidMax || s.compare(0, 6, "level=") == 0)) return kLimbTestBad;
    if (is >> extra)
    {
        if (what != "fit" || !LimbTestLevelArg(extra, &lv)) return kLimbTestBad;
        if (is >> extra) return kLimbTestBad;
    }
    if (uid != 0) *uid = u;
    if (limb != 0) *limb = l;
    if (sid != 0) *sid = s;
    if (level != 0) *level = lv;
    return (what == "cut") ? kLimbTestCut : kLimbTestFit;
}

inline const char* LimbStepName(int step)
{
    switch (step)
    {
    case kLimbStepNone:         return "none";
    case kLimbStepAmputate:     return "amputate";
    case kLimbStepUnfit:        return "unfit";
    case kLimbStepFit:          return "fit";
    case kLimbStepRefit:        return "refit";
    case kLimbStepCannotRegrow: return "cannotRegrow";
    case kLimbStepNoCrushRoad:  return "noCrushRoad";
    case kLimbStepUnnamed:      return "unnamed";
    case kLimbStepRegrow:       return "regrow";
    default:                    return "?";
    }
}

/* /restore on the owner, per limb from its state: a stump or a crushed limb grows back, a robotic limb is left on (never replaced) */
const int kRestoreNone = 0, kRestoreRegrow = 1, kRestoreRobotKept = 2;
inline int RestoreLimbStep(int state)
{
    if (state == (int)kLimbStump || state == (int)kLimbCrushed) return kRestoreRegrow;
    if (state == (int)kLimbReplaced) return kRestoreRobotKept;
    return kRestoreNone;
}
/* The limb (0 left arm .. 3 right leg) a health part is, from its kind (HealthPartStatus +0x08) and side (+0x20): the engine's own
   part-of-limb lookup (MedicalSystem 0x656B00 in Steam 1.0.65, build/decomp_656b00.txt - kind 2 an arm, kind 1 a leg, side 1 left;
   setRobotLimbItem calls it for the limb's part); -1 = not a limb (head, chest, stomach). */
inline int LimbOfPart(int kind, int side)
{
    if (kind == 2) return side == 1 ? 0 : 1;
    if (kind == 1) return side == 1 ? 2 : 3;
    return -1;
}
/* A regrown limb's part maximum (maxHealthBase): the one the character was made with, read from its parts that are never lost or
   fitted (head, chest, stomach) - HealthPartStatus::setup gives every part the same maximum (F143: all seven alike in every case
   measured). The largest such number, a number above 0; -1 = none (the part is left as it is). */
inline float RegrownLimbMax(const float* bodyMaxes, int n)
{
    float best = -1.0f;
    for (int i = 0; i < n; ++i) if (bodyMaxes[i] == bodyMaxes[i] && bodyMaxes[i] > 0.0f && bodyMaxes[i] < 1.0e6f && bodyMaxes[i] > best) best = bodyMaxes[i];
    return best;
}

inline const char* LimbName(unsigned int i)
{
    static const char* const k[kLimbCount] = { "leftArm", "rightArm", "leftLeg", "rightLeg" };
    return i < kLimbCount ? k[i] : "?";
}

}   /* namespace cooplimb */

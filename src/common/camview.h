/* src/common/camview.h - T-1481 (owner decision 1921 b; F2106 / F2158): EVERY PLAYER'S CAMERA - the CAM_VIEW message and the
 * engine's own camera rule asked for another player's camera.
 *
 * WHAT IT DOES. Each game sends where its camera is - the eye, the four screen-corner directions and its own NPC View Range option -
 * to every other game. The game that decides a fight then keeps a computer-run character fully running (as its own camera would)
 * when ANY player's camera sees it, so whatever any player looks at runs as it does in single player (owner 1921 b).
 *
 * THE ENGINE'S RULE (view pass 0x5C94D0, run for every character each pass, decomp_786e00:64-75; decomp_5c94d0:41-84): a character
 * is updated every frame when the squared 3D distance from the camera EYE (the camera node plus the scene's shifted origin) is at
 * most NPC View Range squared (the option DAT_142132478 = the GameOptions object +0x38, 1000-8000, F2106) AND a sphere around it
 * is inside the camera's view - tried at the feet, then raised by a height (decomp_6aef90), then at its predicted next position
 * (decomp_6aeef0), then near the four side edges within about one step (:64-84). THE REMOTE RULE (a faithful simplification): keep
 * a character when, for any fresh remote camera, the eye distance is at most that player's NPC View Range AND the feet or the feet
 * raised by kRaise are inside that camera's view widened by kMargin. The margin stands in for the predicted-position and edge steps,
 * the sphere's radius and the camera moving between two messages.
 *
 * THE MESSAGE: one inner type, cooplive::kInnerCamView (210, liverelay.h), through the world server's LIVE relay, route WORLD (every
 * other admitted game - hostile players too: owner 1921 b says ANY player's camera). 70 bytes: version (u8, kVersion), flags (u8:
 * bit 0 in the world), the sender's own count of its messages (u32), eye x, y, z, the four corner directions (top-left, top-right,
 * bottom-right, bottom-left; x, y, z each), the sender's NPC View Range (float; 0 = it could not be read - the receiver uses
 * kRangeFallback). All floats little-endian IEEE. The sender is the envelope's origin slot, stamped by the world server. Anything
 * else (another length or version, an unknown flag bit, a value that is not finite, a range outside 0..kRangeCap) is refused whole.
 * RATE: every kSendMinMs while the camera moves more than kMoveUnits or turns more than about 2 degrees, at least every kSendMaxMs
 * otherwise, at once on entering or leaving the world. A camera with no message for kStaleMs is dropped.
 *
 * Pure: no global, no OS call. C++03 (VS2010 v100).
 */
#ifndef COOP_COMMON_CAMVIEW_H
#define COOP_COMMON_CAMVIEW_H

#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

namespace camview {

const unsigned char kVersion = 1;
const size_t kBytes = 70;                    /* u8 version, u8 flags, u32 count, 16 floats (eye 3, corners 12, range 1) */
const unsigned char kFlagInWorld = 0x01;
const unsigned long kSendMinMs = 250;        /* the fastest rate, while the camera moves */
const unsigned long kSendMaxMs = 500;        /* the slowest rate, while it stands: a third of kStaleMs, so one late message never drops a still camera */
const unsigned long kStaleMs = 1500;         /* a camera with no message this long is dropped */
const float kMoveUnits = 5.0f;               /* "moved": the eye more than this (0.5 m) ... */
const float kTurnCos = 0.99939f;             /* ... or the view's centre turned more than 2 degrees (cos 2 deg) */
const float kRangeFallback = 1000.0f;        /* a sender's range unread: the option's lowest value (F2106: 1000-8000) */
const float kRangeCap = 100000.0f;           /* a range above this is refused (the option's own maximum is 8000) */
const float kMargin = 100.0f;                /* the view widened by 10 m on every side (see THE REMOTE RULE) */
const float kRaise = 20.0f;                  /* the second test point: the feet raised by 2 m (a character's height) */
const int kMaxCams = 64;                     /* the most cameras held - one per slot 0..63 */

struct Msg
{
    unsigned char flags;
    unsigned int count;
    float eye[3];
    float dir[12];   /* top-left, top-right, bottom-right, bottom-left */
    float range;
    Msg() : flags(0), count(0), range(0.0f) { for (int i = 0; i < 3; ++i) eye[i] = 0.0f; for (int i = 0; i < 12; ++i) dir[i] = 0.0f; }
};

inline bool Finite(float v) { return v == v && v - v == 0.0f; }

inline bool MsgValuesOk(const Msg& m)
{
    if ((m.flags & ~kFlagInWorld) != 0) return false;
    for (int i = 0; i < 3; ++i) if (!Finite(m.eye[i])) return false;
    for (int i = 0; i < 12; ++i) if (!Finite(m.dir[i])) return false;
    return Finite(m.range) && m.range >= 0.0f && m.range <= kRangeCap;
}

/* The message's bytes. false (nothing written) for a value Decode would refuse. */
inline bool Encode(const Msg& m, std::vector<char>* out)
{
    if (out == 0 || !MsgValuesOk(m)) return false;
    out->assign(kBytes, 0);
    char* p = &(*out)[0];
    p[0] = (char)kVersion;
    p[1] = (char)m.flags;
    std::memcpy(p + 2, &m.count, 4);
    std::memcpy(p + 6, m.eye, 12);
    std::memcpy(p + 18, m.dir, 48);
    std::memcpy(p + 66, &m.range, 4);
    return true;
}

inline bool Decode(const void* b, size_t n, Msg* out)
{
    if (b == 0 || out == 0 || n != kBytes) return false;
    const char* p = (const char*)b;
    if ((unsigned char)p[0] != kVersion) return false;
    Msg m;
    m.flags = (unsigned char)p[1];
    std::memcpy(&m.count, p + 2, 4);
    std::memcpy(m.eye, p + 6, 12);
    std::memcpy(m.dir, p + 18, 48);
    std::memcpy(&m.range, p + 66, 4);
    if (!MsgValuesOk(m)) return false;
    *out = m;
    return true;
}

/* The range a receiver uses for a sender's figure: 0 (unread) is the fallback. */
inline float RangeOf(float sent) { return sent > 0.0f ? sent : kRangeFallback; }

/* One camera as the hook tests it: the eye, the squared range, and five planes through the eye - the four side edges and the
   'in front' plane - each a unit normal pointing into the view; a point p is inside a plane when n . (p - eye) >= -margin. */
struct View
{
    float eye[3];
    float range2;
    float n[5][3];
};

inline float Dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

inline bool Unit3(float* v)
{
    const float l2 = Dot3(v, v);
    if (!(l2 > 1e-12f) || !Finite(l2)) return false;
    const float x = (float)std::sqrt((double)l2);
    if (!(x > 0.0f)) return false;
    v[0] /= x; v[1] /= x; v[2] /= x;
    return true;
}

/* The view from the eye and the four corner directions (in order round the screen) and the range the receiver uses. false when the
   corners do not make a view (a zero or non-finite direction, two corners the same, a corner behind the centre). */
inline bool PlanesFromCorners(const float* eye, const float* dir12, float range, View* v)
{
    if (eye == 0 || dir12 == 0 || v == 0 || !Finite(range) || !(range > 0.0f)) return false;
    for (int i = 0; i < 3; ++i) if (!Finite(eye[i])) return false;
    float d[4][3];
    for (int k = 0; k < 4; ++k)
    {
        for (int i = 0; i < 3; ++i) d[k][i] = dir12[3 * k + i];
        if (!Unit3(d[k])) return false;
    }
    float c[3] = { d[0][0] + d[1][0] + d[2][0] + d[3][0], d[0][1] + d[1][1] + d[2][1] + d[3][1], d[0][2] + d[1][2] + d[2][2] + d[3][2] };
    if (!Unit3(c)) return false;
    for (int k = 0; k < 4; ++k) if (!(Dot3(d[k], c) > 0.0f)) return false;
    for (int k = 0; k < 4; ++k)
    {
        const float* a = d[k];
        const float* b = d[(k + 1) & 3];
        float nn[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
        if (!Unit3(nn)) return false;
        if (Dot3(nn, c) < 0.0f) { nn[0] = -nn[0]; nn[1] = -nn[1]; nn[2] = -nn[2]; }
        v->n[k][0] = nn[0]; v->n[k][1] = nn[1]; v->n[k][2] = nn[2];
    }
    v->n[4][0] = c[0]; v->n[4][1] = c[1]; v->n[4][2] = c[2];
    v->eye[0] = eye[0]; v->eye[1] = eye[1]; v->eye[2] = eye[2];
    v->range2 = range * range;
    return true;
}

/* Is p inside the view widened by margin on every side (and not more than margin behind the eye)? */
inline bool InView(const View& v, const float* p, float margin)
{
    const float r[3] = { p[0] - v.eye[0], p[1] - v.eye[1], p[2] - v.eye[2] };
    for (int k = 0; k < 5; ++k)
        if (!(Dot3(v.n[k], r) >= -margin)) return false;   /* a NaN fails */
    return true;
}

/* THE REMOTE RULE for one camera: the feet within the range of the eye (the distance first), then the feet or the feet raised by
   `raise` inside the widened view. A non-finite position never keeps. */
inline bool CamKeeps(const View& v, const float* feet, float raise, float margin)
{
    if (feet == 0 || !Finite(feet[0]) || !Finite(feet[1]) || !Finite(feet[2])) return false;
    const float dx = feet[0] - v.eye[0], dy = feet[1] - v.eye[1], dz = feet[2] - v.eye[2];
    if (!(dx * dx + dy * dy + dz * dz <= v.range2)) return false;
    if (InView(v, feet, margin)) return true;
    const float up[3] = { feet[0], feet[1] + raise, feet[2] };
    return InView(v, up, margin);
}

/* Any of the n cameras keeps the character? (n clamped to 0..kMaxCams) */
inline bool AnyKeeps(const View* v, int n, const float* feet, float raise, float margin)
{
    if (v == 0 || n <= 0) return false;
    if (n > kMaxCams) n = kMaxCams;
    for (int i = 0; i < n; ++i) if (CamKeeps(v[i], feet, raise, margin)) return true;
    return false;
}

/* Is a camera whose last message arrived at lastMs still fresh at nowMs (millisecond ticks; wrap-safe)? */
inline bool Fresh(unsigned long lastMs, unsigned long nowMs)
{
    return (unsigned long)(nowMs - lastMs) <= kStaleMs;
}

/* Did the camera move enough to send at the fast rate: the eye more than kMoveUnits, the view's centre turned more than kTurnCos,
   the range or the in-world flag changed? */
inline bool Moved(const Msg& was, const Msg& now)
{
    if (was.flags != now.flags || was.range != now.range) return true;
    const float dx = now.eye[0] - was.eye[0], dy = now.eye[1] - was.eye[1], dz = now.eye[2] - was.eye[2];
    if (!(dx * dx + dy * dy + dz * dz <= kMoveUnits * kMoveUnits)) return true;
    float a[3] = { 0, 0, 0 }, b[3] = { 0, 0, 0 };
    for (int k = 0; k < 4; ++k) for (int i = 0; i < 3; ++i) { a[i] += was.dir[3 * k + i]; b[i] += now.dir[3 * k + i]; }
    if (!Unit3(a) || !Unit3(b)) return true;
    return !(Dot3(a, b) >= kTurnCos);
}

/* Is a send due now? never sent (or a new link) - at once; moved - after kSendMinMs; otherwise after kSendMaxMs. */
inline bool SendDue(bool everSent, unsigned long lastMs, unsigned long nowMs, bool moved)
{
    if (!everSent) return true;
    const unsigned long since = (unsigned long)(nowMs - lastMs);
    if (since >= kSendMaxMs) return true;
    return moved && since >= kSendMinMs;
}

/* THE DECISION at the keep-updated hook: the engine's own yes keeps; otherwise a remote camera's yes keeps only where the engine's
   own loaded-area test passes (zone 1; 0 = refused, -1 = not read - refused too). */
inline bool Keeps(bool engineKeeps, bool cameraKeeps, int zone)
{
    if (engineKeeps) return true;
    return cameraKeeps && zone == 1;
}

}   /* namespace camview */

#endif

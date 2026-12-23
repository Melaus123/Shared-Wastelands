/* T-1580 piece 9 (F2498; design (b), decided from the live values) - pp.settings: THE PLAYER'S OWN SETTINGS IN THE WORLD SERVER'S
 * RECORDS. Pure: no engine types; the plugin (store.cpp OwnSetWrite / OwnSetLayAtEdge), the world server (ownrecwire.h IsTravelKey /
 * ContentReadable) and the offline suite (test_main.cpp t1580_settings_rec) compile this.
 *
 * WHAT IT HOLDS (the engine's own save of each, F2498, Read on 1.0.65 and 1.0.68):
 *   ai        the eleven AI option bytes at PlayerInterface +0x110, in this order: heal 0, help 1, rescue 2, stay 3, feed 4,
 *             share 5, sleep 6, ditch 7, sit 8, eject 9, shootfirst 10 - each a bool (0 or 1);
 *   formation the player faction's data-record whole number "squad formation" (*(*(PI+0x2A0)+0x240) +0x178, the GameData's
 *             whole-number fields) - absent when the record has no such field;
 *   camera    the camera object (PI+0x30): its centre node (+0x58)'s position (x, y, z) and turn (a quaternion, Ogre's order
 *             w, x, y, z), and its lens node (+0x70)'s depth z (the zoom: negative, minus the distance) - absent when unread.
 * The record is opaque to the world server: it is stored for the player and laid back on that player's own game; the server
 * decides nothing from it.
 *
 * BYTES (version 1, exactly kRecBytes = 53, little-endian):
 *   "pset" | u8 version (1) | u8 flags (bit 0 formation present, bit 1 camera present; no other bit) | 11 x u8 ai (0 / 1) |
 *   i32 formation (0..kFormationMax; 0 when absent) | 8 x f32: pos x, y, z, rot w, x, y, z, zoom (every one 0 when absent).
 * LIMITS: a position coordinate within +-kPosMax, the turn's squared length within kRotLen2Min..kRotLen2Max (a unit quaternion
 * with float error), the zoom within +-kZoomMax; NaN and infinity never. Any other version is refused (an old or unknown one).
 * kPosMax is the engine's own: its camera load (0x7AD2C0 / 1.0.68 0x7ADE60) moves a saved centre whose x or z lies outside
 * -147456..147456 (the floats at 0x16C8F80 / 0x1692EFC, 1.0.68 0x16C9FB0 / 0x1693EFC - read in Ghidra on both, 2026-12-08) to the
 * player's area; the engine bounds no height, the same bound on y is our own. kFormationMax and kZoomMax are our own bounds
 * (Guess at what the engine ever holds), not engine limits.
 *
 * WHEN IT IS WRITTEN (store.cpp OwnSetTick): no engine event announces a change of any of these (none is hooked), so the own tick
 * compares the live values with the last written ones once a second (kCheckGapMs, a cheap compare); an AI option or the formation
 * changed is written at once (WriteNow). A camera-only change is never written by the tick: it is written at the game's save
 * request and at world teardown / quit (forced: any change is written then) - the teardown and quit flushes write the newest
 * values the tick read, never reading the engine there.
 *
 * WHEN IT IS LAID (store.cpp OwnSetRsArm / OwnSetLayAtEdge): LayDecision - only with the records writer on, a record there (whatever
 * the loaded save's age, T-1578 A1: the store passes newer = a record exists) and read and decoded; else the engine has
 * already laid the save's own values. The camera's move is skipped while the camera follows a character (MoveDecision). After
 * a lay the writer's baseline is the live values read then (SeedAfterLay); after any other outcome there is none, so the live state
 * is written once.
 * NO DIRTY LIST: pp.settings relies on its save-request write (store.cpp OwnSetSaveWrite), never on the om3 mark's dirty list, which
 * never names it - so the save-request write must always run when the live state differs from the stored record.
 */
#ifndef SETTINGSREC_H_T1580
#define SETTINGSREC_H_T1580

#include <string>
#include <vector>
#include <cstring>
#include <cstdio>

namespace setrec {

inline std::string RecKey() { return "pp.settings"; }
const char* const kFormationKey = "squad formation";   /* the player faction's data-record field (F2498) */
const unsigned int kVersion = 1;
const size_t kAiCount = 11;
const size_t kRecBytes = 4 + 1 + 1 + 11 + 4 + 8 * 4;   /* 53 */
const int kFormationMax = 255;
const float kPosMax = 147456.0f;     /* the engine camera load's own x / z bound (above); y: our own */
const float kZoomMax = 100000.0f;
const float kRotLen2Min = 0.81f, kRotLen2Max = 1.21f;
const unsigned int kFlagFormation = 1u, kFlagCamera = 2u, kFlagsKnown = 3u;
const unsigned int kChangedAi = 1u, kChangedFormation = 2u, kChangedCamera = 4u, kChangedAll = 7u;
const unsigned long kCheckGapMs = 1000UL;
const unsigned int kTrackNone = 11u;  /* the camera's tracking hand type RECORD_NONE: it follows nothing (camera +0x30) */
const int kLay = 0, kLayNoRecord = 1, kLayNotNewer = 2, kLayWriterOff = 3, kLayUnreadable = 4;

struct Settings
{
    unsigned char ai[kAiCount];
    int haveFormation, formation;
    int haveCamera;
    float pos[3], rot[4], zoom;
    Settings() : haveFormation(0), formation(0), haveCamera(0), zoom(0.0f)
    {
        for (size_t i = 0; i < kAiCount; ++i) ai[i] = 0;
        for (int i = 0; i < 3; ++i) pos[i] = 0.0f;
        for (int i = 0; i < 4; ++i) rot[i] = 0.0f;
    }
};

/* a finite value within +-lim (NaN fails both compares) */
inline bool FloatIn(float v, float lim) { return v >= -lim && v <= lim; }
inline bool FloatZero(float v) { unsigned int u = 0; std::memcpy(&u, &v, 4); return u == 0u; }
inline bool RotOk(const float* q)
{
    for (int i = 0; i < 4; ++i) if (!FloatIn(q[i], 2.0f)) return false;
    const float n2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    return n2 >= kRotLen2Min && n2 <= kRotLen2Max;
}
/* a centre position the engine's own camera load keeps where it is: every coordinate finite and within +-kPosMax */
inline bool PosOk(const float* p) { return FloatIn(p[0], kPosMax) && FloatIn(p[1], kPosMax) && FloatIn(p[2], kPosMax); }
/* every field within the record's limits; an absent part's values all zero */
inline bool Valid(const Settings& s)
{
    for (size_t i = 0; i < kAiCount; ++i) if (s.ai[i] > 1) return false;
    if (s.haveFormation != 0 && s.haveFormation != 1) return false;
    if (s.haveFormation == 1) { if (s.formation < 0 || s.formation > kFormationMax) return false; }
    else if (s.formation != 0) return false;
    if (s.haveCamera != 0 && s.haveCamera != 1) return false;
    if (s.haveCamera == 1)
    {
        if (!PosOk(s.pos) || !RotOk(s.rot) || !FloatIn(s.zoom, kZoomMax)) return false;
    }
    else
    {
        for (int i = 0; i < 3; ++i) if (!FloatZero(s.pos[i])) return false;
        for (int i = 0; i < 4; ++i) if (!FloatZero(s.rot[i])) return false;
        if (!FloatZero(s.zoom)) return false;
    }
    return true;
}

/* a live read's out-of-limit formation or camera dropped to absent (its values zeroed): the kChanged* bits of the parts dropped.
   The AI bytes are never tidied - a byte other than 0 / 1 leaves the read unwritable (Valid) */
inline unsigned int Tidy(Settings* s)
{
    unsigned int d = 0;
    if (s->haveFormation == 1 && (s->formation < 0 || s->formation > kFormationMax)) { s->haveFormation = 0; s->formation = 0; d |= kChangedFormation; }
    if (s->haveCamera == 1)
    {
        const bool ok = PosOk(s->pos) && RotOk(s->rot) && FloatIn(s->zoom, kZoomMax);
        if (!ok)
        {
            s->haveCamera = 0; s->zoom = 0.0f;
            for (int i = 0; i < 3; ++i) s->pos[i] = 0.0f;
            for (int i = 0; i < 4; ++i) s->rot[i] = 0.0f;
            d |= kChangedCamera;
        }
    }
    return d;
}
inline std::string ChangedText(unsigned int c)
{
    std::string t;
    if (c & kChangedAi) t += "ai";
    if (c & kChangedFormation) t += std::string(t.empty() ? "" : "+") + "formation";
    if (c & kChangedCamera) t += std::string(t.empty() ? "" : "+") + "camera";
    return t.empty() ? std::string("none") : t;
}

inline void PutU32(std::vector<char>* o, unsigned int v)
{
    o->push_back((char)(v & 0xFF)); o->push_back((char)((v >> 8) & 0xFF)); o->push_back((char)((v >> 16) & 0xFF)); o->push_back((char)((v >> 24) & 0xFF));
}
inline void PutF32(std::vector<char>* o, float f) { unsigned int u = 0; std::memcpy(&u, &f, 4); PutU32(o, u); }
inline unsigned int GetU32(const unsigned char* p) { return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24); }
inline float GetF32(const unsigned char* p) { const unsigned int u = GetU32(p); float f = 0.0f; std::memcpy(&f, &u, 4); return f; }

/* false (and *out cleared) when any field is past the limits: such a record is never written */
inline bool Encode(const Settings& s, std::vector<char>* out)
{
    out->clear();
    if (!Valid(s)) return false;
    out->push_back('p'); out->push_back('s'); out->push_back('e'); out->push_back('t');
    out->push_back((char)kVersion);
    out->push_back((char)((s.haveFormation ? kFlagFormation : 0u) | (s.haveCamera ? kFlagCamera : 0u)));
    for (size_t i = 0; i < kAiCount; ++i) out->push_back((char)s.ai[i]);
    PutU32(out, (unsigned int)s.formation);
    for (int i = 0; i < 3; ++i) PutF32(out, s.pos[i]);
    for (int i = 0; i < 4; ++i) PutF32(out, s.rot[i]);
    PutF32(out, s.zoom);
    return out->size() == kRecBytes;
}
/* false (and *out left as Settings()) on any bad byte: the length, the tag, a version other than kVersion, an unknown flag bit,
   a field past its limits, an absent part's values not zero */
inline bool Decode(const char* p, size_t n, Settings* out)
{
    *out = Settings();
    if (p == 0 || n != kRecBytes) return false;
    const unsigned char* b = (const unsigned char*)p;
    if (b[0] != 'p' || b[1] != 's' || b[2] != 'e' || b[3] != 't') return false;
    if ((unsigned int)b[4] != kVersion) return false;
    const unsigned int flags = (unsigned int)b[5];
    if ((flags & ~kFlagsKnown) != 0u) return false;
    Settings s;
    for (size_t i = 0; i < kAiCount; ++i) s.ai[i] = b[6 + i];
    size_t at = 6 + kAiCount;
    s.formation = (int)GetU32(b + at); at += 4;
    s.haveFormation = (flags & kFlagFormation) ? 1 : 0;
    s.haveCamera = (flags & kFlagCamera) ? 1 : 0;
    for (int i = 0; i < 3; ++i) { s.pos[i] = GetF32(b + at); at += 4; }
    for (int i = 0; i < 4; ++i) { s.rot[i] = GetF32(b + at); at += 4; }
    s.zoom = GetF32(b + at); at += 4;
    if (at != kRecBytes || !Valid(s)) return false;
    *out = s;
    return true;
}
inline bool Decode(const std::vector<char>& b, Settings* out) { return Decode(b.empty() ? 0 : &b[0], b.size(), out); }

inline bool FloatSame(float a, float b) { return std::memcmp(&a, &b, 4) == 0; }
/* which parts differ (kChanged* bits); floats by their bits, so a value read back unchanged is the same */
inline unsigned int Changed(const Settings& a, const Settings& b)
{
    unsigned int c = 0;
    if (std::memcmp(a.ai, b.ai, kAiCount) != 0) c |= kChangedAi;
    if (a.haveFormation != b.haveFormation || a.formation != b.formation) c |= kChangedFormation;
    bool cam = a.haveCamera != b.haveCamera || !FloatSame(a.zoom, b.zoom);
    for (int i = 0; i < 3 && !cam; ++i) if (!FloatSame(a.pos[i], b.pos[i])) cam = true;
    for (int i = 0; i < 4 && !cam; ++i) if (!FloatSame(a.rot[i], b.rot[i])) cam = true;
    if (cam) c |= kChangedCamera;
    return c;
}
/* 1 = write now: something changed and (the save, a teardown or a quit asked - forced - or an AI option / the formation changed).
   A camera-only change waits for a forced write */
inline int WriteNow(unsigned int changed, int forced)
{
    if ((changed & kChangedAll) == 0) return 0;
    if (forced) return 1;
    return (changed & (kChangedAi | kChangedFormation)) != 0 ? 1 : 0;
}
/* the lay or not, in this order: the records writer off, no record, newer 0 (since T-1578 A1 the store passes newer = a record
   exists, so a record is never kept back for the save's age), the record not read or not decoding; else kLay */
inline int LayDecision(int writerOn, int haveRecord, int newer, int readable)
{
    if (!writerOn) return kLayWriterOff;
    if (!haveRecord) return kLayNoRecord;
    if (!newer) return kLayNotNewer;
    if (!readable) return kLayUnreadable;
    return kLay;
}
/* 1 = move the camera to the record's centre (the engine's teleport, which also clears the tracking target); 0 = skip: the camera
   follows a character the save laid (its tracking hand's type is not RECORD_NONE), and that follow stands */
inline int MoveDecision(unsigned int trackType) { return trackType == kTrackNone ? 1 : 0; }
/* 1 = seed the writer's baseline from the live values read right after the lay: only after kLay (the store then holds what was laid)
   and a usable live read. Every other outcome (no record, the save newer, the writer off, unreadable, a refused or disarmed load)
   leaves no baseline, so the first compare writes the live state once (identical bytes are skipped by the CRC rule) - else the store
   would keep an older record the next load lays over a newer save: the om3 mark's dirty list never names pp.settings (ownrec.h
   MarkDirtyKeys lists squads and the four categories only), so under that rule the record always wins (review re-check, Read) */
inline int SeedAfterLay(int outcome, int liveUsable) { return (outcome == kLay && liveUsable != 0) ? 1 : 0; }
/* after a seeded lay: 1 = the camera part of the baseline is known (the record's camera was laid whole: turn and zoom set AND the
   move made); 0 = unknown - the move was skipped (the camera follows someone), the camera part failed, or the record had none - so only
   the AI bytes and the formation are seeded and the next forced write (save request, teardown, quit) writes the live camera: the
   record never keeps a camera position the player is not at */
inline int SeedCameraKnown(int cameraLaid) { return cameraLaid != 0 ? 1 : 0; }
/* Changed against a baseline whose camera part may be unknown (then the camera always counts as changed - written by the next forced
   write, never by the tick: WriteNow) */
inline unsigned int ChangedFromBase(const Settings& last, const Settings& now, int cameraUnknown)
{
    return Changed(last, now) | (cameraUnknown != 0 ? kChangedCamera : 0u);
}
/* the log's ai=<11 digits> */
inline std::string AiDigits(const Settings& s)
{
    std::string d;
    for (size_t i = 0; i < kAiCount; ++i) d += (char)('0' + (s.ai[i] <= 9 ? s.ai[i] : 9));
    return d;
}
inline std::string F2(float v) { char b[48]; _snprintf(b, sizeof(b) - 1, "%.2f", (double)v); b[sizeof(b) - 1] = 0; return std::string(b); }
inline std::string IntText(int v) { char b[24]; _snprintf(b, sizeof(b) - 1, "%d", v); b[sizeof(b) - 1] = 0; return std::string(b); }
/* the log's formation=<n> cam=<x,y,z> zoom=<z> ("none" for an absent part) */
inline std::string LayText(const Settings& s)
{
    return "ai=" + AiDigits(s) + " formation=" + (s.haveFormation ? IntText(s.formation) : std::string("none"))
         + " cam=" + (s.haveCamera ? F2(s.pos[0]) + "," + F2(s.pos[1]) + "," + F2(s.pos[2]) : std::string("none"))
         + " zoom=" + (s.haveCamera ? F2(s.zoom) : std::string("none"));
}

}  // namespace setrec

#endif
